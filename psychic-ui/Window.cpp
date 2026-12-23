#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>
#include <iostream>
#include <iterator>
#include <ranges>
#include <utility>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <ratio>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <vector>
#include <unicode/unistr.h>
#include <yoga/YGEnums.h>
#include <yoga/YGNode.h>
// The null color space passed to WrapBackendRenderTarget is an sk_sp<SkColorSpace>, whose destructor needs the type
#include "include/core/SkColorSpace.h" // IWYU pragma: keep
#include "include/core/SkColorType.h"
#include "include/core/SkScalar.h"
#include "include/core/SkSurface.h"
#include "include/core/SkSurfaceProps.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrTypes.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLAssembleInterface.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "Div.hpp"
#include "DragAndDrop.hpp"
#include "DragEvent.hpp"
#include "DragPayload.hpp"
#include "DragPreview.hpp"
#include "Overlay.hpp"
#include "Popup.hpp"
#include "SystemWindow.hpp"
#include "Window.hpp"
#include "animation/Animation.hpp"
#include "components/Menu.hpp"
#include "components/MenuButton.hpp"
#include "components/Toast.hpp"
#include "components/Tooltip.hpp"
#include "psychic-ui.hpp"
#include "skins/SkinSet.hpp"
#include "style/Length.hpp"
#include "style/StyleManager.hpp"
#include "style/Values.hpp"
#include "themes/Theme.hpp"

namespace {
    // GL_RGBA8, the default framebuffer's format
    constexpr GrGLenum GL_RGBA8_FORMAT = 0x8058;
}


namespace psychic_ui {

    Window::Window(std::string title) :
        Div::Div(),
        _title(std::move(title)) {
        // NOTE: Each window could get its own style manager
        // A window starts in pointer mode. The style manager is shared: its density follows the window that changed
        // its input mode last.
        StyleManager::getInstance()->density(Density::Pointer);
        setStyleManager(StyleManager::getInstance());
        tag("Window");
        constexpr int initialWidth  = 1440;
        constexpr int initialHeight = 900;
        setWindowSize(initialWidth, initialHeight);

        _inlineStyle.position(Position::Absolute)
            .overflow(Overflow::Hidden);

        app = &add<Div>()
            .id("app")
            .position(Position::Absolute)
            .width(Full)
            .height(Full)
            .overflow(Overflow::Hidden);

        _overlay = &add<Overlay>();
        _overlay->id("overlay");
    }

    Window::~Window() {
        // Whatever is still queued goes without running (the caller stopped posting)
        _posted.clear();
        releaseSkia();
    }

    // region Hierarchy

    Window *Window::window() {
        return this;
    }

    const Window *Window::window() const {
        return this;
    }

    // endregion

    // region Lifecycle

    void Window::open(SystemWindow *systemWindow) {
        // Skia's GPU objects belong to the previous system window's GL context
        releaseSkia();
        {
            // Waits for other threads to be out of the previous one's `wake`: it may be going away
            const std::scoped_lock lock(_systemWindowMutex);
            _systemWindow = systemWindow;
        }
        if (_systemWindow) {
            handleColorSchemeChange(_systemWindow->colorScheme());
        }
        requestFrame();

        // Performance
        lastReport = std::chrono::high_resolution_clock::now();
    }

    SystemWindow *Window::systemWindow() const {
        return _systemWindow;
    }

    void Window::close() {
        // TODO: Find a better application-friendly close method
        setWindowVisible(false);
    }

    void Window::initSkia() {
        // The GL functions come from the system window's loader (SDL, GLFW), not from Skia's native
        // interface, which only knows GLX on Linux and fails in an EGL context (Wayland)
        auto interface = GrGLMakeAssembledInterface(
            _systemWindow,
            [](void *ctx, const char *name) -> GrGLFuncPtr {
                // Skia also asks for eglQueryString, only to list EGL extensions it can do without. A GLX
                // loader returns a stub for any name, which crashes when called, so it gets none.
                if (std::strncmp(name, "egl", 3) == 0) {
                    return nullptr;
                }
                return static_cast<SystemWindow *>(ctx)->glProcAddress(name);
            }
        );
        if (!interface) {
            throw std::runtime_error("Could not get the OpenGL functions Skia needs");
        }
        _sk_context = GrDirectContexts::MakeGL(interface);
        if (!_sk_context) {
            throw std::runtime_error("Could not create a Skia OpenGL context");
        }
        _surfaceStale = true;
    }

    void Window::releaseSkia() {
        // The surface before the context it was made with
        _sk_surface   = nullptr;
        _sk_canvas    = nullptr;
        _sk_context   = nullptr;
        _surfaceStale = true;
    }

    void Window::getSkiaSurface() {
        if (!_systemWindow) {
            throw std::runtime_error("Skia surface requested without a context");
        }

        _sk_surface   = nullptr;
        _sk_canvas    = nullptr;
        _surfaceStale = false;

        GrGLFramebufferInfo framebufferInfo{};
        framebufferInfo.fFBOID  = 0; // The default framebuffer
        framebufferInfo.fFormat = GL_RGBA8_FORMAT;

        // In pixels; `drawAll` scales the canvas to the window's units
        const GrBackendRenderTarget backendRenderTarget = GrBackendRenderTargets::MakeGL(
            _systemWindow->getFramebufferWidth(),
            _systemWindow->getFramebufferHeight(),
            _systemWindow->getSamples(),
            _systemWindow->getStencilBits(),
            framebufferInfo
        );

        // Horizontal RGB subpixels, for LCD text. Skia's default text gamma (sRGB, contrast 0.5) thickens light text on
        // dark and thins dark text on light, so the same font looked a weight heavier in a dark theme; Chrome's values
        // on Linux (contrast 0.2, gamma 1.2) keep the weight the same both ways, as Pivotal looks in a browser.
        constexpr SkScalar textContrast = 0.2f;
        constexpr SkScalar textGamma    = 1.2f;
        const SkSurfaceProps props(0, kRGB_H_SkPixelGeometry, textContrast, textGamma);

        _sk_surface = SkSurfaces::WrapBackendRenderTarget(
            _sk_context.get(),
            backendRenderTarget,
            kBottomLeft_GrSurfaceOrigin,
            kRGBA_8888_SkColorType,
            nullptr,
            &props
        );
        if (!_sk_surface) {
            std::cerr << "Psychic UI: Skia could not wrap the window's framebuffer\n";
            return;
        }
        _sk_canvas = _sk_surface->getCanvas();
    }

    // endregion

    // region Window Attributes

    std::string Window::getTitle() const {
        return _title;
    }

    void Window::setTitle(const std::string &title) {
        if (_title != title) {
            _title = title;
            if (_systemWindow) {
                _systemWindow->setTitle(title);
            }
        }
    }

    bool Window::getResizable() const {
        return _resizable;
    }

    void Window::setResizable(bool resizable) {
        // TODO: Actually do something with the value
        _resizable = resizable;
    }

    bool Window::getDecorated() const {
        return _decorated;
    }

    void Window::setDecorated(bool decorated) {
        // TODO: Actually do something with the value
        _decorated = decorated;
    }

    void Window::toggleFullscreen() {
        setFullscreen(!_fullscreen);
    }

    bool Window::getFullscreen() const {
        return _fullscreen;
    }

    void Window::setFullscreen(bool fullscreen) {
        if (_fullscreen != fullscreen) {
            _fullscreen = fullscreen;
            if (_systemWindow) {
                _systemWindow->setFullscreen(_fullscreen);
            }
        }
    }

    void Window::toggleMinimized() {
        setMinimized(!minimized());
    }

    bool Window::minimized() const {
        return _systemWindow && _systemWindow->getMinimized();
    }

    void Window::setMinimized(bool minimized) {
        if (_systemWindow) {
            _systemWindow->setMinimized(minimized);
        }
    }

    void Window::toggleMaximized() {
        setMaximized(!maximized());
    }

    bool Window::maximized() const {
        return _systemWindow && _systemWindow->getMaximized();
    }

    void Window::setMaximized(bool maximized) {
        if (_systemWindow) {
            _systemWindow->setMaximized(maximized);
        }
    }

    bool Window::windowVisible() const {
        return _windowVisible;
    }

    void Window::setWindowVisible(bool value) {
        if (_windowVisible != value) {
            _windowVisible = value;
            if (_windowVisible && _touchPhase != TouchPhase::None) {
                touchAbort(); // The finger may have lifted unseen while the window was hidden
            }
            if (_systemWindow) {
                _systemWindow->setVisible(_windowVisible);
            }
            requestFrame();
        }
    }

    void Window::setCursor(Cursor cursor) {
        if (_cursor != cursor) {
            _cursor = cursor;
            if (_systemWindow) {
                _systemWindow->setCursor(cursor);
            }
        }
    }

    void Window::startDrag() {
        if (_systemWindow) {
            _systemWindow->startDrag();
        }
    }

    void Window::stopDrag() {
        if (_systemWindow) {
            _systemWindow->stopDrag();
        }
    }

    bool Window::supportsDrag() const {
        return _systemWindow && _systemWindow->supportsDrag();
    }

    void Window::addDragArea(const std::shared_ptr<Div> &div, std::function<bool()> when) {
        std::erase_if(_dragAreas, [](const DragArea &area) { return area.div.expired(); });
        _dragAreas.push_back({.div = div, .when = std::move(when)});
    }

    /**
     * Whether the point, in `div`'s coordinates, is on a visible descendant that handles mouse buttons or clicks
     */
    namespace {
        /**
         * The deepest div of a path (the root first) that `accept`s, if one does
         */
        template<class Accept>
        Div *deepest(const std::vector<Div *> &path, Accept accept) {
            const auto reversed = std::views::reverse(path);
            const auto found    = std::ranges::find_if(reversed, accept);
            return found != reversed.end() ? *found : nullptr;
        }

        bool interactiveChildAt(const Div &div, const int x, const int y) {
            return std::ranges::any_of(div.children(), [x, y](const auto &child) {
                const int localX = x - child->x();
                const int localY = y - child->y();
                if (!child->visible() || !child->mouseEnabled()
                    || localX < 0 || localY < 0 || localX >= child->getWidth() || localY >= child->getHeight()) {
                    return false;
                }
                return child->mouseButtonChanged.hasSubscriptions() || child->mousePressed.hasSubscriptions()
                       || child->mouseReleased.hasSubscriptions() || child->clicked.hasSubscriptions()
                       || interactiveChildAt(*child, localX, localY);
            });
        }
    }

    bool Window::isDragArea(const int x, const int y) {
        // A modal popup takes every press, a popup the presses on it
        if (_overlay->modal() || _overlay->popupAt(x, y)) {
            return false;
        }

        for (const DragArea &entry : _dragAreas) {
            auto area = entry.div.lock();
            if (!area || !area->visible() || area->window() != this || (entry.when && !entry.when())) {
                continue;
            }

            int localX = 0;
            int localY = 0;
            area->globalToLocal(localX, localY, x, y);
            if (localX >= 0 && localY >= 0 && localX < area->getWidth() && localY < area->getHeight()) {
                return !interactiveChildAt(*area, localX, localY);
            }
        }
        return false;
    }

    int Window::windowX() const {
        return _systemWindow ? _systemWindow->getX() : 0;
    }

    int Window::windowY() const {
        return _systemWindow ? _systemWindow->getY() : 0;
    }

    void Window::setWindowPosition(const int x, const int y) {
        if (_systemWindow) {
            _systemWindow->setPosition(x, y);
        }
    }

    int Window::windowWidth() const {
        return _systemWindow ? _systemWindow->getWidth() : _windowWidth;
    }

    int Window::windowHeight() const {
        return _systemWindow ? _systemWindow->getHeight() : _windowHeight;
    }

    void Window::setWindowSize(const int width, const int height) {
        _windowWidth  = width;
        _windowHeight = height;
        if (_systemWindow) {
            _systemWindow->setSize(width, height);
        }
    }

    // endregion

    // region Draw

    void Window::updateStylesAndLayout() {
        updateDensity();
        if (_restoredGeneration != _styleManager->clearedGeneration()) {
            restoreRuntimeStyles(); // Another window switched themes, densities or skin sets
        }

        // This frame draws what was asked for, by the above too
        _frameRequested = false;

        // Styles first, since they are the layout's input. The rules' generation is read before the pass: one that a
        // callback declares during it, after some divs were styled, waits for the next frame.
        if (const std::size_t generation = _styleManager->rulesGeneration(); _appliedRules != generation) {
            _appliedRules = generation;
            updateStyleRecursive();
        }

        // `styleUpdated` callbacks can invalidate styles, so run the pass again until nothing is dirty,
        // but a bounded number of times so that a callback that always invalidates can't hang the frame:
        // what is left waits for the next frame.
        const auto styles = [this]() {
            for (int pass = 0; pass < maxStylePasses && styleDirty(); ++pass) {
                updateDirtyStyles();
            }
        };

        // Then the layout, at the window's current size: the root has no width or height of its own,
        // it fills the size given here
        const int  width  = windowWidth();
        const int  height = windowHeight();
        bool       laidOut = false;
        const auto layout  = [this, width, height, &laidOut](const bool force) {
            if (force || YGNodeIsDirty(_yogaNode) || width != _width || height != _height) {
                laidOut = true;
                #ifdef DEBUG_LAYOUT
                if (debugLayout) {
                    std::cout << "Layout dirty!\n";
                }
                #endif
                YGNodeCalculateLayout(_yogaNode, static_cast<float>(width), static_cast<float>(height), YGDirectionLTR);
                layoutUpdated();
            }
        };

        styles();
        // They say what is hidden now: it doesn't keep the focus
        settleFocus();
        styles();
        layout(false);

        // Popups go beside their anchors, which needs both laid out: then their new places (and sides) are styled
        // and laid out (the popups are absolute, so the rest of the tree is cached)
        const bool placed = _overlay->place();
        styles();

        // What has its starting class was styled and laid out with it, and placed: it lets it go, and transitions
        // from it, before its first paint
        if (releaseStartingClasses()) {
            styles();
        }

        // The exits whose transitions are over leave
        settleExits();

        layout(placed);

        // What moved slides from where it was painted (layout transitions), before the paint
        if (laidOut) {
            slideLayout();
            // What started or stopped sliding has its `sliding` class styled for this paint (paint only)
            styles();
        }
    }

    void Window::slideLayout() {
        const std::size_t generation = _styleManager->rulesGeneration();
        const bool        snap       = _slidePass == 0 || generation != _slideGeneration
                                       || _width != _slideWidth || _height != _slideHeight;
        _slideGeneration = generation;
        _slideWidth      = _width;
        _slideHeight     = _height;
        updateLayoutSlides({.pass = ++_slidePass, .snap = snap});
    }

    bool Window::releaseStartingClasses() {
        if (_startingDivs.empty()) {
            return false;
        }
        bool released = false;
        auto starting = std::move(_startingDivs);
        _startingDivs.clear();
        for (const auto &weak: starting) {
            if (auto div = weak.lock(); div && div->_startingApplied && div->window() == this) {
                div->releaseStartingClass();
                released = true;
            }
        }
        return released;
    }

    void Window::settleExits() {
        if (_exitingDivs.empty()) {
            return;
        }
        std::vector<std::shared_ptr<Div>> finished{};
        auto exiting = std::move(_exitingDivs);
        _exitingDivs.clear();
        for (const auto &weak: exiting) {
            auto div = weak.lock();
            if (!div || !div->_exit || div->window() != this) {
                continue; // Gone, stayed (`cancelExit`), or left another way
            }
            if (div->styleDirty() || div->subtreeTransitioning()) {
                _exitingDivs.push_back(weak); // Not styled with its exit yet, or still on its way
            } else {
                finished.push_back(std::move(div));
            }
        }
        for (const auto &div: finished) {
            div->finishExit();
        }
    }

    void Window::drawAll() {
        if (!_windowVisible || !_systemWindow) {
            return;
        }

        // What other threads handed over first, so that the frame shows it
        runPosted();

        const std::chrono::nanoseconds now = _systemWindow->gestureTime();
        updateGestures(now);
        updatePopups(now);
        updateAnimations(now);

        updateStylesAndLayout();

        // Skia is set up here rather than in `open` because a GL context is only known to be current
        // while drawing (an embedding host makes it current for its own frame)
        if (!_sk_context) {
            initSkia();
        } else if (_systemWindow->sharesContext()) {
            // The host drew with the same context since our last frame
            _sk_context->resetContext();
        }
        if (_surfaceStale) {
            getSkiaSurface();
        }
        if (!_sk_canvas) {
            return;
        }

        paint(_sk_canvas, _systemWindow->getPixelRatio());
        _sk_context->flushAndSubmit();
        _animationClockFresh = false; // Tweens started from now on start with the next frame

        // Performance
        constexpr double reportEvery = 500;     // Milliseconds between two counts
        constexpr float  perSecond   = 1000.0f; // Milliseconds in a second
        ++frames;
        const double delta = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - lastReport).count();
        if (delta >= reportEvery) {
            lastReport = std::chrono::high_resolution_clock::now();
            fps        = frames / (delta / perSecond);
            frames     = 0;
        }
    }

    void Window::paint(SkCanvas *canvas, const float pixelRatio) {
        canvas->clear(0x00000000);
        // Layout is in window units, the surface in pixels
        canvas->save();
        canvas->scale(pixelRatio, pixelRatio);
        render(canvas);
        canvas->restore();
    }

    // endregion

    // region Frames

    bool Window::needsFrame() const {
        return _frameRequested
               // Not left to `_frameRequested`: the layout clears it after `runPosted`, so a post in between
               // would go unseen
               || _hasPosted
               || animating()
               || densityDue()
               || _appliedRules != _styleManager->rulesGeneration()
               || styleDirty()
               || YGNodeIsDirty(_yogaNode)
               || windowWidth() != _width
               || windowHeight() != _height;
    }

    std::optional<std::chrono::nanoseconds> Window::nextFrameTime() const {
        std::optional<std::chrono::nanoseconds> next{};
        const auto soonest = [&next](const std::chrono::nanoseconds time) {
            if (!next || time < *next) {
                next = time;
            }
        };
        constexpr std::chrono::nanoseconds now{0}; // Whatever the time: the next frame

        // A finger held still becomes a long press
        if (_touchPhase == TouchPhase::Pending) {
            soonest(_touchStart + longPressDelay);
        }

        // A tooltip waiting for its delay (counted from the next frame), or the warm time running out
        const auto target = _tooltipTarget.lock();
        if (target && !_tooltip && !_tooltipSuppressed) {
            soonest(_tooltipWarm || !_tooltipSince ? now : *_tooltipSince + tooltipDelay);
        } else if (!target && _tooltipWarm) {
            soonest(_warmSince ? *_warmSince + tooltipWarmTime : now);
        }

        // The toasts' timers
        if (const auto popups = _overlay->nextUpdate()) {
            soonest(*popups);
        }
        return next;
    }

    std::optional<std::chrono::nanoseconds> Window::untilNextFrame(const std::chrono::nanoseconds now) const {
        if (needsFrame()) {
            return std::chrono::nanoseconds::zero();
        }
        const auto next = nextFrameTime();
        if (!next) {
            return std::nullopt;
        }
        return std::max(*next - now, std::chrono::nanoseconds::zero());
    }

    void Window::requestFrame() {
        if (_frameRequested.exchange(true)) {
            return;
        }
        // Held until `wake` returns, so that the system window isn't destroyed meanwhile; shared, so that the UI thread
        // asking for a frame doesn't wait for another thread's wake
        const std::shared_lock lock(_systemWindowMutex);
        if (_systemWindow) {
            _systemWindow->wake();
        }
    }

    void Window::post(std::function<void()> task) {
        {
            const std::scoped_lock lock(_postedMutex);
            _posted.push_back(std::move(task));
            _hasPosted = true;
        }
        requestFrame();
    }

    void Window::runPosted() {
        // Nothing posted: no lock for most frames
        if (!_hasPosted) {
            return;
        }
        std::vector<std::function<void()>> batch{};
        {
            const std::scoped_lock lock(_postedMutex);
            batch.swap(_posted);
            _hasPosted = false;
        }
        // Run outside the lock, so that a task may post
        for (auto task = batch.begin(); task != batch.end(); ++task) {
            try {
                (*task)();
            } catch (...) {
                // The rest of the batch goes back in front of what was posted meanwhile
                const std::scoped_lock lock(_postedMutex);
                _posted.insert(_posted.begin(), std::make_move_iterator(task + 1), std::make_move_iterator(batch.end()));
                _hasPosted = !_posted.empty();
                throw;
            }
        }
    }

    // endregion

    // region Animation

    void Window::updateAnimations(std::chrono::nanoseconds now) {
        // The animation clock: the real time, slowed down (or sped up) by `animationSpeed` since the last call
        const auto elapsed = _animationRealTime ? now - *_animationRealTime : now;
        _animationRealTime = now;
        _animationTime += _animationSpeed == 1.0f
                              ? elapsed
                              : std::chrono::nanoseconds{static_cast<std::int64_t>(static_cast<double>(elapsed.count()) * _animationSpeed)};
        now = _animationTime;
        _animationClockFresh = true;

        // A callback may start animations: they land in the emptied list, and keep going after these
        const std::vector<std::weak_ptr<Animation>> scheduled = std::move(_scheduledAnimations);
        _scheduledAnimations.clear();
        std::vector<std::weak_ptr<Animation>> kept{};
        for (const auto &weak: scheduled) {
            const auto animation = weak.lock();
            if (!animation || animation->_scheduledIn != this) {
                continue; // Its owner let it go, or it moved to another window
            }
            if (animation->advance(now)) {
                kept.push_back(weak);
            } else {
                animation->_scheduledIn = nullptr;
            }
        }
        kept.insert(kept.end(), _scheduledAnimations.begin(), _scheduledAnimations.end());
        _scheduledAnimations = std::move(kept);
    }

    std::optional<std::chrono::nanoseconds> Window::animationClock() const {
        return _animationClockFresh ? std::optional{_animationTime} : std::nullopt;
    }

    void Window::startAnimation(const std::shared_ptr<Animation> &animation) {
        if (animation && animation->_scheduledIn != this) {
            animation->_scheduledIn = this;
            _scheduledAnimations.push_back(animation);
        }
    }

    bool Window::animating() const {
        if (_flinging) {
            return true;
        }
        return std::ranges::any_of(
            _scheduledAnimations,
            [this](const auto &weak) {
                const auto animation = weak.lock();
                return animation && animation->_scheduledIn == this;
            }
        );
    }

    void Window::updateReducedMotion(const bool reduced) {
        _reducedMotion = reduced;
        if (!reduced) {
            return;
        }
        // What moves gets there now
        const std::vector<std::weak_ptr<Animation>> scheduled = std::move(_scheduledAnimations);
        _scheduledAnimations.clear();
        for (const auto &weak: scheduled) {
            if (const auto animation = weak.lock(); animation && animation->_scheduledIn == this) {
                animation->_scheduledIn = nullptr;
                animation->finish();
            }
        }
    }

    // endregion

    // region Popups

    Menu &Window::openMenu(const MenuItems &items, const int x, const int y) {
        auto menu = std::make_shared<Menu>(items);
        menu->anchor(x, y);
        return openMenu(menu);
    }

    Menu &Window::openMenu(const MenuItems &items, Div &anchor, const Side side, const PopupAlign align) {
        auto menu = std::make_shared<Menu>(items);
        menu->anchor(anchor)
            .side(side)
            .alignment(align)
            .sideOffset(6);
        return openMenu(menu);
    }

    Menu &Window::openMenu(const std::shared_ptr<Menu> &menu) {
        closeMenu();
        std::erase_if(_menuSlots, [](const auto &entry) { return !entry.second.connected(); }); // Menus destroyed open
        if (!menu->isOpen()) {
            handleMenuClosed(menu.get()); // Opened again by a handler of its `closed` that ran before ours
        }
        hideTooltip(false);
        _overlay->open(menu);
        _menuSlots[menu.get()] = menu->closed.subscribe([this, closed = menu.get()]() { handleMenuClosed(closed); });
        menuOpened.emit();
        return *menu;
    }

    void Window::handleMenuClosed(const Menu *menu) {
        // Forgotten first: a handler may open it again
        if (_menuSlots.erase(menu) > 0) {
            menuClosed.emit();
        }
    }

    Menu &Window::openContextMenu(const MenuItems &items, const float x, const float y, const bool fromKeyboard) {
        Menu &menu = openMenu(items, static_cast<int>(x), static_cast<int>(y));
        menu.addClassName("context");
        if (fromKeyboard) {
            // As from the keyboard: the focus ring on the menu, at its first item that can be chosen
            requestFocus(&menu, true);
            const auto &rows = menu.rows();
            for (std::size_t i = 0; i < rows.size() && menu.highlighted() < 0; ++i) {
                if (rows[i]->enabled()) {
                    menu.highlight(static_cast<int>(i));
                }
            }
        }
        return menu;
    }

    void Window::closeMenu() {
        _overlay->closeAll<Menu>();
    }

    ToastStack &Window::toasts() {
        if (!_toasts) {
            _toasts = std::make_shared<ToastStack>();
        }
        if (!_toasts->isOpen()) {
            _overlay->open(_toasts);
        }
        return *_toasts;
    }

    Toast &Window::toast(const ToastOptions &options) {
        return toasts().add(options);
    }

    namespace {
        /**
         * The divs a press at this point (in `div`'s parent's coordinates) goes through, outermost first,
         * found the way the mouse events are dispatched. The overlay is only on the path where a popup takes the
         * mouse, or everywhere under a modal popup.
         */
        bool hitPath(const Overlay &overlay, Div *div, float x, float y, std::vector<Div *> &path, bool hover = false);
    }

    Div *Window::tooltipTargetAt(const float x, const float y) {
        std::vector<Div *> path{};
        hitPath(*_overlay, this, x, y, path);
        return deepest(path, [](const Div *div) { return !div->tooltip().empty(); });
    }

    MouseEventStatus Window::handleMouseMove(const MouseEvent &event, const bool handled) {
        if (dragMove(event.x, event.y, event.source)) {
            return MouseEventStatus::Handled; // The drag's: nothing under it hovers, nor under another device
        }
        MouseEvent windowEvent = event;
        windowEvent.windowX    = event.x;
        windowEvent.windowY    = event.y;
        windowEvent.buttons    = _buttons;
        if (_buttons != 0) {
            // A drag in a container disabled or hidden since its press ends here
            MouseEvent release = windowEvent;
            release.button     = _lastPressButton;
            releaseInert(release);
        }
        auto res = Div::handleMouseMove(windowEvent, handled);
        if (_inputMode == InputMode::Touch) {
            return res; // A finger shows tooltips by a long press
        }
        Div *target  = _buttons == 0 ? tooltipTargetAt(event.x, event.y) : nullptr; // Not while dragging
        auto current = _tooltipTarget.lock();
        if (target != current.get()) {
            if (_tooltip) {
                hideTooltip(true);
            }
            _tooltipTarget     = target ? target->weak_from_this() : std::weak_ptr<Div>{};
            _tooltipSince      = std::nullopt;
            _tooltipSuppressed = false;
        }
        return res;
    }

    void Window::showTooltip(Div &target) {
        hideTooltip(false);
        // The one just hidden, still fading out, comes back from where it is when it says the same about the same div
        auto hid = _hidTooltip.lock();
        if (hid && hid->exiting() && hid->anchorDiv() == &target && hid->text() == target.tooltip()) {
            _tooltip = std::move(hid);
        } else {
            _tooltip = std::make_shared<Tooltip>(target.tooltip());
            _tooltip->anchor(target);
        }
        _overlay->open(_tooltip);
    }

    void Window::hideTooltip(const bool warm) {
        if (_tooltip) {
            auto tooltip = std::move(_tooltip);
            tooltip->close();
            _hidTooltip = tooltip;
            _tooltipWarm = warm;
            _warmSince   = std::nullopt;
        }
        _touchTooltip = false;
    }

    void Window::updatePopups(const std::chrono::nanoseconds now) {
        auto target = _tooltipTarget.lock();
        if (target && (target->window() != this || target->tooltip().empty() || !target->visible())) {
            hideTooltip(false);
            _tooltipTarget.reset();
            target = nullptr;
        }
        if (_tooltip && !_tooltip->isOpen()) {
            _tooltip = nullptr; // Closed by a press or with its anchor
        }
        if (target && !_tooltip && !_tooltipSuppressed) {
            if (!_tooltipSince) {
                _tooltipSince = now;
            }
            if (_tooltipWarm || now - *_tooltipSince >= tooltipDelay) {
                showTooltip(*target);
            }
        } else if (!target && _tooltipWarm) {
            if (!_warmSince) {
                _warmSince = now;
            } else if (now - *_warmSince >= tooltipWarmTime) {
                _tooltipWarm = false;
                _warmSince   = std::nullopt;
            }
        }

        _overlay->update(now);
    }

    void Window::updateTheme(const Theme &theme) {
        _followSystemTheme = false;
        applyTheme(theme);
    }

    void Window::applyTheme(const Theme &theme) {
        styleManager()->theme(theme);
        restoreRuntimeStyles();
    }

    void Window::styleManagerChanged() {
        // Its generations are its own
        _appliedRules       = std::nullopt;
        _restoredGeneration = _styleManager ? _styleManager->clearedGeneration() : 0;
        _onRulesInvalidated = _styleManager
                                  ? ScopedSlot{_styleManager->invalidated.subscribe([this] { requestFrame(); })}
                                  : ScopedSlot{};
    }

    void Window::restoreRuntimeStyles() {
        _restoredGeneration = styleManager()->clearedGeneration();
        updateRuntimeStyles();
    }

    void Window::updateSkinSet(std::unique_ptr<SkinSet> skinSet) {
        // Which theme a skin set switch picks. A theme picked with `theme(t)` stays picked: itself if it is one of
        // the new set's themes, else the new set's theme of the same scheme (its light theme for a light one, its
        // dark theme for a dark one). A window following the system keeps following it: with the pair given to
        // `followSystemTheme` if both are the new set's, else with the new set's own light and dark themes.
        if (!_followSystemTheme) {
            const Theme &picked = styleManager()->theme();
            const Theme  theme  = skinSet->hasTheme(picked)
                                      ? picked
                                      : skinSet->theme(picked.scheme == ColorScheme::Light ? ColorScheme::Light : ColorScheme::Dark);
            styleManager()->skinSet(std::move(skinSet), theme);
            restoreRuntimeStyles();
            return;
        }
        if ((_lightTheme && !skinSet->hasTheme(*_lightTheme)) || (_darkTheme && !skinSet->hasTheme(*_darkTheme))) {
            _lightTheme = std::nullopt;
            _darkTheme  = std::nullopt;
        }
        styleManager()->skinSet(std::move(skinSet), _colorScheme);
        restoreRuntimeStyles();
        if (_lightTheme || _darkTheme) {
            applySystemTheme(); // The window's own pair rather than the set's
        }
    }

    void Window::updateFollowSystemTheme(const Theme *light, const Theme *dark) {
        _followSystemTheme = true;
        _lightTheme        = light ? std::optional<Theme>{*light} : std::nullopt;
        _darkTheme         = dark ? std::optional<Theme>{*dark} : std::nullopt;
        applySystemTheme();
    }

    const Theme &Window::systemTheme() const {
        if (_colorScheme == ColorScheme::Light) {
            if (_lightTheme) {
                return *_lightTheme;
            }
        } else if (_darkTheme) {
            return *_darkTheme;
        }
        const SkinSet *set = styleManager()->skinSet();
        return set ? set->theme(_colorScheme) : styleManager()->theme();
    }

    void Window::applySystemTheme() {
        const Theme &theme = systemTheme();
        if (theme.name != styleManager()->theme().name || theme.scheme != styleManager()->theme().scheme) {
            applyTheme(Theme{theme}); // A copy: `theme` may be the style manager's own
        }
    }

    void Window::handleColorSchemeChange(const ColorScheme scheme) {
        if (scheme == _colorScheme) {
            return;
        }
        _colorScheme = scheme;
        if (_followSystemTheme) {
            applySystemTheme();
        }
        colorSchemeChanged.emit(_colorScheme);
    }

    // region Input Mode

    void Window::handleInputModeChange(const InputMode mode) {
        if (mode == _inputMode) {
            return;
        }
        const bool touchChanged = (mode == InputMode::Touch) != (_inputMode == InputMode::Touch);
        _inputMode = mode;
        if (touchChanged) {
            // `:touch` matches differently, and the stylesheets size controls for fingers or for a pointer: that waits
            // for a frame with nothing held
            _densityStale = true;
            styleManager()->invalidate();
        }
        inputModeChanged.emit(_inputMode);
    }

    bool Window::densityDue() const {
        // New sizes move the layout: not under a finger, a held button or a drag (another device's release may have
        // cleared its button), whose release would land on something else
        return _densityStale && _touchPhase == TouchPhase::None && _buttons == 0
               && _dragAndDrop.state() == DragAndDrop::State::Idle;
    }

    void Window::updateDensity() {
        if (!densityDue()) {
            return;
        }
        _densityStale = false;
        if (styleManager()->density(_inputMode == InputMode::Touch ? Density::Touch : Density::Pointer)) {
            restoreRuntimeStyles();
        }
    }

    // endregion

    // region Touch

    namespace {
        float seconds(const Window::GestureTime time) {
            return std::chrono::duration<float>(time).count();
        }

        /**
         * The divs a press at this point (in `div`'s parent's coordinates) goes through, outermost first,
         * found the way the mouse events are dispatched. With `hover`, as moves are rather than presses: a div that
         * ignores the mouse, with nothing under the point in it that takes it, lets what is behind it have it.
         */
        bool hitPath(
            const Overlay &overlay, Div *div, const float x, const float y, std::vector<Div *> &path, const bool hover
        ) {
            if (!div->visible() || !div->boundsContains(x, y)) {
                return false;
            }
            const float localX = x - static_cast<float>(div->x() + div->scrollX());
            const float localY = y - static_cast<float>(div->y() + div->scrollY());
            if (div == &overlay) {
                // Only where a popup takes the mouse, or under a modal popup
                const std::size_t size = path.size();
                path.push_back(div);
                for (const auto &popup: std::views::reverse(overlay.allPopups())) {
                    if ((popup->mouseEnabled() || popup->mouseChildren())
                        && hitPath(overlay, popup.get(), localX, localY, path, hover)) {
                        return true;
                    }
                    if (popup->modal()) {
                        return true;
                    }
                }
                path.resize(size);
                return false;
            }
            path.push_back(div);
            bool hit = !hover || div->mouseEnabled();
            if (div->mouseChildren()) {
                const auto &children = div->children();
                for (const auto &child: std::views::reverse(children)) {
                    if (hitPath(overlay, child.get(), localX, localY, path, hover)) {
                        hit = true;
                        break;
                    }
                }
            }
            if (!hit) {
                path.pop_back();
            }
            return hit;
        }
    }

    namespace {
        /**
         * Whether a div handles presses itself: what a press lands on keeps it, from hit slop and from a drag source
         * around it
         */
        bool takesPresses(const Div &div) {
            return div.mouseEnabled()
                   && (div.mouseButtonChanged.hasSubscriptions() || div.mousePressed.hasSubscriptions()
                       || div.mouseReleased.hasSubscriptions() || div.clicked.hasSubscriptions()
                       || div.contextMenuRequested.hasSubscriptions() || static_cast<bool>(div.dragSource()));
        }
    }

    Div *Window::scrollTargetAt(const float x, const float y, const bool horizontal) {
        std::vector<Div *> path{};
        hitPath(*_overlay, this, x, y, path);
        return deepest(path, [horizontal](const Div *div) {
            return div->computedStyle().overflow() == Overflow::Scroll
                   && (horizontal ? div->getWidth() < div->contentWidth() : div->getHeight() < div->contentHeight());
        });
    }

    void Window::handleTouchPress(const float x, const float y, const GestureTime time, const std::uint64_t finger) {
        handleInputModeChange(InputMode::Touch);
        // As another button's, a finger's press cancels the mouse's or a pen's drag and does nothing else
        const bool cancels = _dragAndDrop.active() && !_dragAndDrop.heldBy(InputMode::Touch);
        if (cancels) {
            cancelDrag();
        }
        switch (_touchPhase) {
            case TouchPhase::None:
                break;

            case TouchPhase::Pending:
            case TouchPhase::Pressing:
            case TouchPhase::Panning:
                if (finger == _touchFinger) {
                    return;
                }
                // A second finger: the first one's gesture ends, and both pinch
                touchAbort();
                pinchStart(finger, x, y);
                return;

            default:
                return; // A third finger, or one beside a finger that does nothing
        }
        _touchFinger = finger;
        _touchStartX = _touchX = x;
        _touchStartY = _touchY = y;
        _touchStart  = _touchTime = time;
        if (_flinging) {
            // A finger stops kinetic scrolling, and does nothing else
            _flinging   = false;
            _touchPhase = TouchPhase::Ignored;
            return;
        }
        _touchPhase = cancels ? TouchPhase::Ignored : TouchPhase::Pending;
    }

    MouseEvent Window::touchEvent(const float x, const float y, const MouseButton button, const bool down) const {
        MouseEvent event{};
        event.x       = x;
        event.y       = y;
        event.windowX = x;
        event.windowY = y;
        event.button  = button;
        event.down    = down;
        event.buttons = _buttons;
        event.source  = InputMode::Touch;
        return event;
    }

    void Window::touchPressButton(const MouseButton button) {
        // Where the finger landed, getting there first as a mouse would
        handleMouseMove(touchEvent(_touchStartX, _touchStartY), false);
        _touchPhase  = TouchPhase::Pressing;
        _touchButton = button;
        const auto        &stack  = _overlay->allPopups();
        const std::size_t popups = stack.size();
        const Popup       *top    = stack.empty() ? nullptr : stack.back().get();

        // Taps in a row count on the touch clock, with a finger's precision
        MouseEvent press = touchEvent(_touchStartX, _touchStartY, button, true);
        const bool again = button == _lastPressButton && _touchStart - _lastTap <= multiClickDelay
                           && std::hypot(_touchStartX - _lastPressX, _touchStartY - _lastPressY) <= 2.0f * touchSlop;
        press.clickCount = again ? _clickCount + 1 : 1;
        _lastTap         = _touchStart;
        handleMouseButtonChange(press);

        // A long press is the context press first: when it opened nothing (no new popup on top), the tooltip of what
        // is under the finger shows instead, until the finger lifts
        const bool opened = stack.size() > popups || (!stack.empty() && stack.back().get() != top);
        if (button == MouseButton::RIGHT && !opened) {
            if (Div *target = tooltipTargetAt(_touchStartX, _touchStartY)) {
                showTooltip(*target);
                _tooltipTarget = target->weak_from_this();
                _touchTooltip  = true;
            }
        }
    }

    bool Window::touchDragStart() {
        // Where the finger landed, through hit slop as a press would be
        float x = _touchStartX;
        float y = _touchStartY;
        hitSlopTarget(_touchStartX, _touchStartY, x, y);
        dragArm(touchEvent(x, y, MouseButton::LEFT, true));
        if (_dragAndDrop.state() != DragAndDrop::State::Armed) {
            return false;
        }
        if (!_dragAndDrop.start()) {
            _dragAndDrop.cancel();
            return false; // The source refused: the long press is the context press
        }
        _touchPhase = TouchPhase::Dragging;
        _dragAndDrop.move(_touchX, _touchY);
        dragBegin();
        if (_dragAndDrop.active()) {
            dragOver(_touchX, _touchY);
        }
        return true;
    }

    void Window::touchAbort() {
        // A finger's drag ends with its gesture, without a drop
        if (_dragAndDrop.heldBy(InputMode::Touch)) {
            cancelDrag();
        }
        if (_touchPhase == TouchPhase::Pressing) {
            // Released, without a click
            _buttons &= ~static_cast<unsigned>(_touchButton);
            Div::handleMouseRelease(touchEvent(_touchX, _touchY, _touchButton, false));
        }
        // A pan stops without a fling, which only starts when its finger lifts
        touchEnd();
    }

    void Window::pinchStart(const std::uint64_t finger, const float x, const float y) {
        _touchPhase    = TouchPhase::Pinching;
        _pinchFinger   = finger;
        _pinchX        = x;
        _pinchY        = y;
        _pinchCenterX  = (_touchX + _pinchX) / 2.0f;
        _pinchCenterY  = (_touchY + _pinchY) / 2.0f;
        _pinchDistance = std::hypot(_pinchX - _touchX, _pinchY - _touchY);
    }

    void Window::pinchZoom() {
        const float centerX  = (_touchX + _pinchX) / 2.0f;
        const float centerY  = (_touchY + _pinchY) / 2.0f;
        const float distance = std::hypot(_pinchX - _touchX, _pinchY - _touchY);
        if (centerX == _pinchCenterX && centerY == _pinchCenterY && distance == _pinchDistance) {
            return;
        }
        const ZoomEvent zoom{
            .x = centerX, .y = centerY, .scale = _pinchDistance > 0 && distance > 0 ? distance / _pinchDistance : 1.0f,
            .panX = centerX - _pinchCenterX, .panY = centerY - _pinchCenterY, .source = InputMode::Touch
        };
        _pinchCenterX  = centerX;
        _pinchCenterY  = centerY;
        _pinchDistance = distance;
        handleZoom(zoom);
    }

    void Window::pinchEnd(const std::uint64_t finger) {
        pinchZoom();
        if (finger == _touchFinger) {
            // The second finger is the one left
            _touchFinger = _pinchFinger;
            _touchX      = _pinchX;
            _touchY      = _pinchY;
        }
        _touchPhase = TouchPhase::Ignored;
    }

    void Window::touchEnd() {
        // Nothing stays under the mouse once the finger is gone, but the hover doesn't change under another device's drag
        if (!_dragAndDrop.active()) {
            handleMouseExit(touchEvent(_touchX, _touchY));
        }
        _touchPhase = TouchPhase::None;
        if (_touchTooltip) {
            hideTooltip(false);
            _tooltipTarget.reset();
        }
    }

    bool Window::panBy(const float dx, const float dy) {
        auto target = _panTarget.lock();
        if (!target) {
            return true;
        }
        _panRemainderX += dx;
        _panRemainderY += dy;
        const float stepX = std::trunc(_panRemainderX);
        const float stepY = std::trunc(_panRemainderY);
        _panRemainderX -= stepX;
        _panRemainderY -= stepY;
        if (stepX == 0 && stepY == 0) {
            return false;
        }
        // The content follows the finger
        return !target->scrollBy(static_cast<int>(stepX), static_cast<int>(stepY));
    }

    void Window::handleTouchMove(const float x, const float y, const GestureTime time, const std::uint64_t finger) {
        if (_touchPhase == TouchPhase::Pinching) {
            // The next frame zooms, once for both fingers' moves
            if (finger == _touchFinger) {
                _touchX = x;
                _touchY = y;
                requestFrame();
            } else if (finger == _pinchFinger) {
                _pinchX = x;
                _pinchY = y;
                requestFrame();
            }
            return;
        }
        if (_touchPhase == TouchPhase::None || _touchPhase == TouchPhase::Ignored || finger != _touchFinger) {
            return;
        }
        updateGestures(time); // A long press may be due first

        const float dx      = x - _touchX;
        const float dy      = y - _touchY;
        const float elapsed = seconds(time - _touchTime);
        _touchX    = x;
        _touchY    = y;
        _touchTime = time;

        switch (_touchPhase) {
            case TouchPhase::Pending: {
                const float fromStartX = x - _touchStartX;
                const float fromStartY = y - _touchStartY;
                if (std::hypot(fromStartX, fromStartY) < touchSlop) {
                    break;
                }
                const bool horizontal = std::abs(fromStartX) > std::abs(fromStartY);
                if (Div *target = scrollTargetAt(_touchStartX, _touchStartY, horizontal)) {
                    _touchPhase    = TouchPhase::Panning;
                    _panTarget     = target->weak_from_this();
                    _panVelocityX  = 0;
                    _panVelocityY  = 0;
                    _panRemainderX = 0;
                    _panRemainderY = 0;
                    panBy(fromStartX, fromStartY);
                } else {
                    touchPressButton(MouseButton::LEFT);
                    handleMouseMove(touchEvent(x, y), false);
                }
                break;
            }

            case TouchPhase::Pressing:
                handleMouseMove(touchEvent(x, y), false);
                break;

            case TouchPhase::Dragging:
                if (!dragMove(x, y, InputMode::Touch)) {
                    _touchPhase = TouchPhase::Ignored; // Cancelled meanwhile: nothing more until it lifts
                }
                break;

            case TouchPhase::Panning:
                panBy(dx, dy);
                if (elapsed > 0) {
                    // Mostly the latest movement's speed, smoothed a little
                    constexpr float latest   = 0.6f;
                    constexpr float smoothed = 0.4f;
                    _panVelocityX = (latest * dx / elapsed) + (smoothed * _panVelocityX);
                    _panVelocityY = (latest * dy / elapsed) + (smoothed * _panVelocityY);
                }
                break;

            default:
                break;
        }
    }

    void Window::handleTouchRelease(const float x, const float y, const GestureTime time, const std::uint64_t finger) {
        if (_touchPhase == TouchPhase::Pinching) {
            if (finger == _touchFinger || finger == _pinchFinger) {
                handleTouchMove(x, y, time, finger); // Where it lifted
                pinchEnd(finger);
            }
            return;
        }
        if (_touchPhase == TouchPhase::None || finger != _touchFinger) {
            return;
        }
        if (x != _touchX || y != _touchY) {
            handleTouchMove(x, y, time, finger);
        }
        updateGestures(time); // A long press may be due first

        switch (_touchPhase) {
            case TouchPhase::Pending:
                // A tap: a click where the finger landed
                touchPressButton(MouseButton::LEFT);
                handleMouseButtonChange(touchEvent(_touchStartX, _touchStartY, MouseButton::LEFT, false));
                break;

            case TouchPhase::Pressing:
                handleMouseButtonChange(touchEvent(_touchX, _touchY, _touchButton, false));
                break;

            case TouchPhase::Dragging:
                dragRelease(_touchX, _touchY, InputMode::Touch); // Drops where it lifts
                break;

            case TouchPhase::Panning:
                if (time - _touchTime <= flingRestDelay
                    && std::hypot(_panVelocityX, _panVelocityY) >= flingMinVelocity) {
                    _flinging  = true;
                    _flingTime = time;
                }
                break;

            default:
                break;
        }
        touchEnd();
    }

    void Window::handleTouchCancel(const GestureTime /*time*/, const std::uint64_t finger) {
        if (_touchPhase == TouchPhase::Pinching) {
            if (finger == _touchFinger || finger == _pinchFinger) {
                pinchEnd(finger);
            }
            return;
        }
        if (_touchPhase != TouchPhase::None && finger == _touchFinger) {
            touchAbort();
        }
    }

    void Window::updateGestures(const GestureTime now) {
        if (_touchPhase == TouchPhase::Pending && now - _touchStart >= longPressDelay && !touchDragStart()) {
            // A long press elsewhere than on a drag source: the context press, a right button press, released when
            // the finger lifts
            touchPressButton(MouseButton::RIGHT);
        }
        if (_touchPhase == TouchPhase::Pinching) {
            pinchZoom();
        }

        if (!_flinging) {
            return;
        }
        const float elapsed = seconds(now - _flingTime);
        if (elapsed <= 0) {
            return;
        }
        _flingTime = now;
        // The velocity decays exponentially, v(t) = v0 * flingDecay^(t in ms), so the distance is its integral
        const float rate     = -std::log(flingDecay) * 1000.0f; // Per second
        const float kept     = std::exp(-rate * elapsed);
        const float distance = (1.0f - kept) / rate;
        const bool  blocked  = panBy(_panVelocityX * distance, _panVelocityY * distance);
        _panVelocityX *= kept;
        _panVelocityY *= kept;
        if (blocked || std::hypot(_panVelocityX, _panVelocityY) < flingStopVelocity) {
            _flinging = false;
        }
    }

    // endregion

    // region Drag and drop

    namespace {
        /**
         * Whether the div, or one around it, is leaving (`Div::exit`)
         */
        bool leaving(const Div &div) {
            for (const Div *around = &div; around; around = around->parent()) {
                if (around->exiting()) {
                    return true;
                }
            }
            return false;
        }

        /**
         * Whether a drag can start from the div, or drop on it: it gets the mouse, and it isn't disabled, hidden or
         * leaving, nor inside a div that is
         */
        bool takesDrags(const Div &div) {
            if (!div.visible() || !div.enabled() || !div.mouseEnabled() || div.inert() || leaving(div)) {
                return false;
            }
            for (const Div *around = div.parent(); around; around = around->parent()) {
                if (!around->mouseChildren()) {
                    return false;
                }
            }
            return true;
        }

        /**
         * Whether a live drag lost its source: out of the window, or on its way out. One that is disabled or ignores
         * the mouse meanwhile goes on: the window has the pointer by then.
         */
        bool sourceGone(const std::shared_ptr<Div> &source, const Window *window) {
            return !source || source->window() != window || leaving(*source);
        }

        /**
         * The visible and enabled divs with a drop target, from `div` down, their ancestors up to it too
         */
        void dropTargets(Div &div, std::vector<std::shared_ptr<Div>> &targets) {
            if (!div.visible() || !div.enabled()) {
                return;
            }
            if (div.dropTarget()) {
                if (auto target = div.weak_from_this().lock()) {
                    targets.push_back(std::move(target));
                }
            }
            for (const auto &child: div.children()) {
                dropTargets(*child, targets);
            }
        }

        constexpr const char *draggingClass   = "dragging";
        constexpr const char *dropTargetClass = "drop-target";
        constexpr const char *dragOverClass   = "drag-over";
    }

    void Window::cancelDrag() {
        if (_dragAndDrop.active()) {
            dragEnd(false);
        } else {
            _dragAndDrop.cancel();
        }
    }

    void Window::dragArm(const MouseEvent &press) {
        presses(press.source).dragged = false;
        if (_dragAndDrop.active()) {
            return;
        }
        std::vector<Div *> path{};
        hitPath(*_overlay, this, press.x, press.y, path);
        Div *source = deepest(path, [](const Div *div) { return div->dragSource() && takesDrags(*div); });
        // A control inside the source keeps its press
        if (source && std::any_of(std::next(std::ranges::find(path, source)), path.end(), [](const Div *div) {
                return takesPresses(*div);
            })) {
            source = nullptr;
        }
        if (!source) {
            _dragAndDrop.cancel();
            return;
        }
        int originX = 0;
        int originY = 0;
        source->localToGlobal(originX, originY);
        MouseEvent local = press;
        local.x          = press.windowX - static_cast<float>(originX);
        local.y          = press.windowY - static_cast<float>(originY);
        _dragAndDrop.press(source->weak_from_this(), local, source->dragSource());
    }

    bool Window::dragMove(const float x, const float y, const InputMode device) {
        if (!_dragAndDrop.heldBy(device)) {
            return _dragAndDrop.active();
        }
        if (sourceGone(_dragAndDrop.source(), this)) {
            // A source gone from the window ends its drag, or starts none
            cancelDrag();
            return false;
        }
        if (_dragAndDrop.active()) {
            _dragAndDrop.move(x, y);
            dragOver(x, y);
            return true;
        }
        if (!takesDrags(*_dragAndDrop.source())) {
            cancelDrag(); // It, or its container, was disabled, hidden or taken from the mouse since the press
            return false;
        }
        if (!_dragAndDrop.move(x, y)) {
            return false;
        }
        dragBegin();
        if (_touchPhase != TouchPhase::None) {
            touchAbort(); // A finger already down beside the mouse or the pen does nothing more until it lifts
            _touchPhase = TouchPhase::Ignored;
        }
        if (_dragAndDrop.active()) {
            dragOver(x, y);
        }
        return true;
    }

    bool Window::dragRelease(const float x, const float y, const InputMode device) {
        if (!_dragAndDrop.heldBy(device)) {
            // Another device's, or none: only its click is ours to tell
        } else if (!_dragAndDrop.active()) {
            _dragAndDrop.release(x, y); // Disarms
        } else if (sourceGone(_dragAndDrop.source(), this)) {
            cancelDrag();
        } else {
            _dragAndDrop.move(x, y);
            dragOver(x, y);
            if (_dragAndDrop.active()) {
                dragEnd(true);
            }
        }
        return std::exchange(presses(device).dragged, false);
    }

    void Window::dragBegin() {
        const auto source = _dragAndDrop.source();
        _dragPayload       = std::make_shared<const DragPayload>(*_dragAndDrop.payload());
        const auto payload = _dragPayload;
        _cursorBeforeDrag  = _cursor;
        presses(_dragAndDrop.inputMode()).dragged = true;
        hideTooltip(false);
        source->addClassName(draggingClass);

        // Every target that takes the payload shows it while the drag lasts
        std::vector<std::shared_ptr<Div>> targets{};
        dropTargets(*this, targets);
        for (const auto &target: targets) {
            if (target->dropTarget()(*payload)) {
                _dropTargets.push_back(target);
            }
        }
        markDropTargets();

        // What it carries shows at the pointer
        _dragPreview = std::make_shared<DragPreview>(*payload);
        _dragPreview->pointer(_dragAndDrop.windowX(), _dragAndDrop.windowY(), _dragAndDrop.inputMode());
        _overlay->open(_dragPreview);

        source->dragStarted.emit(dragEvent(*source, *payload));
    }

    void Window::markDropTargets() {
        for (const auto &weak: _dropTargets) {
            if (const auto target = weak.lock()) {
                if (takesDrags(*target)) {
                    target->addClassName(dropTargetClass);
                } else {
                    target->removeClassName(dropTargetClass);
                }
            }
        }
    }

    void Window::dragOver(const float x, const float y) {
        markDropTargets(); // Some may have started or stopped taking the mouse, or be leaving
        if (_dragPreview) {
            _dragPreview->pointer(x, y, _dragAndDrop.inputMode());
            requestFrame();
        }
        const auto         payload = _dragPayload;
        std::vector<Div *> path{};
        hitPath(*_overlay, this, x, y, path, true);
        Div *deepestTarget = deepest(path, [&payload](const Div *div) {
            return div->dropTarget() && takesDrags(*div) && div->dropTarget()(*payload);
        });
        const auto found   = deepestTarget ? deepestTarget->weak_from_this().lock() : nullptr;
        const auto current = _dragAndDrop.target();
        setCursor(found ? Cursor::Move : Cursor::NotAllowed);

        if (found != current) {
            // Forgotten first: a handler that ends the drag doesn't tell it again
            _dragAndDrop.setTarget({});
            if (current) {
                current->removeClassName(dragOverClass);
                if (current->window() == this) { // A target removed from the window hears no more
                    current->dragExited.emit(dragEvent(*current, *payload));
                }
            }
            if (!_dragAndDrop.active()) {
                return;
            }
            _dragAndDrop.setTarget(found);
            if (found) {
                found->addClassName(dragOverClass);
                found->dragEntered.emit(dragEvent(*found, *payload));
            }
        }
        if (found && _dragAndDrop.active() && _dragAndDrop.target() == found) {
            found->dragMoved.emit(dragEvent(*found, *payload));
        }
    }

    void Window::dragEnd(const bool drop) {
        // The session is idle before any handler runs: one that starts or cancels another drag changes nothing here
        const auto payload = std::move(_dragPayload);
        const auto source  = _dragAndDrop.source();
        const auto target  = _dragAndDrop.target();
        if (drop) {
            _dragAndDrop.release(_dragAndDrop.windowX(), _dragAndDrop.windowY());
        } else {
            _dragAndDrop.cancel();
        }
        for (const auto &weak: std::exchange(_dropTargets, {})) {
            if (const auto marked = weak.lock()) {
                marked->removeClassName(dropTargetClass);
            }
        }
        if (source) {
            source->removeClassName(draggingClass);
        }
        setCursor(_cursorBeforeDrag);
        if (const auto preview = std::exchange(_dragPreview, nullptr)) {
            preview->close();
        }

        bool accepted = false;
        if (target) {
            target->removeClassName(dragOverClass);
            if (target->window() == this) {
                if (drop && takesDrags(*target)) { // Its last `dragMoved` may have changed that
                    accepted = true;
                    target->dropped.emit(dragEvent(*target, *payload));
                } else {
                    target->dragExited.emit(dragEvent(*target, *payload));
                }
            }
        }
        if (source) {
            source->dragEnded.emit(dragEvent(*source, *payload, accepted));
        }
    }

    DragEvent Window::dragEvent(const Div &div, const DragPayload &payload, const bool accepted) const {
        int originX = 0;
        int originY = 0;
        div.localToGlobal(originX, originY);
        const float windowX = _dragAndDrop.windowX();
        const float windowY = _dragAndDrop.windowY();
        return DragEvent{
            .x = windowX - static_cast<float>(originX), .y = windowY - static_cast<float>(originY),
            .windowX = windowX, .windowY = windowY, .payload = &payload, .source = _dragAndDrop.inputMode(),
            .accepted = accepted
        };
    }

    // endregion


    // region Focus

    namespace {
        /**
         * Whether nothing inside a div takes the focus. Hidden with a style that is due, it may be about to show (a
         * page just switched to): the next frame says.
         */
        bool shut(const Div &div) {
            return !div.enabled()
                   || (!div.styleDirty() && (!div.visible() || div.computedStyle().display() == Display::None));
        }
    }

    void Window::settleFocus() {
        const Div *holder = deepest(_focusPath, [](const Div *div) { return div->focusEnabled(); });
        if (!holder) {
            holder = focusedDiv();
        }
        for (const Div *div: _focusPath) {
            if (div == holder) {
                return;
            }
            if (shut(*div)) {
                requestFocus(focusedDiv(), _focusVisible);
                return;
            }
        }
    }

    void Window::requestFocus(Div *component, const bool visible) {
        // Build the path
        std::vector<Div *> path{};
        for (Div *ancestor = component; ancestor != nullptr; ancestor = ancestor->parent()) {
            path.insert(path.begin(), ancestor);
        }

        // A disabled or hidden div doesn't take the focus (a press on a disabled field, a popup giving it back to a
        // trigger disabled meanwhile): when the deepest div that would is one, the path stops at its parent
        const auto reversed = std::views::reverse(path);
        const auto taker    = std::ranges::find_if(reversed, [](const Div *div) { return div->focusEnabled(); });
        if (taker != reversed.end()
            && (!(*taker)->enabled() || !(*taker)->visible() || (*taker)->computedStyle().display() == Display::None)) {
            path.erase(std::prev(taker.base()), path.end());
        }
        // Nor does anything in a disabled or hidden container: the path stops at the container's parent (asked before
        // the focus moves, which makes styles due)
        path.erase(std::ranges::find_if(path, [](const Div *div) { return shut(*div); }), path.end());

        if (visible != _focusVisible) {
            _focusVisible = visible;
            for (Div *div: _focusPath) {
                div->setFocused(false); // Restyled as it is focused again below: `:focus-visible` changed
            }
        }

        // Compare with current and unfocus
        for (Div *div: _focusPath) {
            auto it = std::ranges::find(path, div);
            if (it == path.cend()) {
                div->setFocused(false);
                div->blurred.emit();
            }
        }

        // Set new focus path
        _focusPath = std::move(path);
        for (Div *div: _focusPath) {
            div->setFocused(true);
            div->focused.emit();
        }
    }

    // endregion

    // region MouseEvents

    namespace {
        struct SlopSearch {
            float x{0};
            float y{0};
            Div   *target{nullptr};
            float distance{0};
            // The target's visible part (window coordinates), where the press moves to
            int   left{0};
            int   top{0};
            int   right{0};
            int   bottom{0};
        };

        /**
         * Find the div with a hit slop reaching the point whose center is nearest, among `div` (whose parent's
         * content starts at originX, originY in window coordinates) and its descendants, within the clip of the
         * divs that clip their children
         */
        void findSlopTarget(Div *div, int originX, int originY, int clipLeft, int clipTop, int clipRight, int clipBottom, SlopSearch &search) {
            if (!div->visible()) {
                return;
            }
            const int left   = originX + div->x();
            const int top    = originY + div->y();
            const int right  = left + div->getWidth();
            const int bottom = top + div->getHeight();

            const float slop = div->computedStyle().hitSlop();
            if (slop > 0 && div->mouseEnabled() && div->enabled()) {
                const int visibleLeft   = std::max(left, clipLeft);
                const int visibleTop    = std::max(top, clipTop);
                const int visibleRight  = std::min(right, clipRight);
                const int visibleBottom = std::min(bottom, clipBottom);
                const auto reach = static_cast<int>(std::ceil(slop));
                if (visibleLeft < visibleRight && visibleTop < visibleBottom
                    && search.x >= static_cast<float>(std::max(left - reach, clipLeft))
                    && search.x < static_cast<float>(std::min(right + reach, clipRight))
                    && search.y >= static_cast<float>(std::max(top - reach, clipTop))
                    && search.y < static_cast<float>(std::min(bottom + reach, clipBottom))) {
                    const float distance = std::hypot(
                        search.x - (static_cast<float>(left + right) / 2.0f),
                        search.y - (static_cast<float>(top + bottom) / 2.0f)
                    );
                    // On equal distances, the one on top (later in the tree)
                    if (!search.target || distance <= search.distance) {
                        search.target   = div;
                        search.distance = distance;
                        search.left     = visibleLeft;
                        search.top      = visibleTop;
                        search.right    = visibleRight;
                        search.bottom   = visibleBottom;
                    }
                }
            }

            if (div->mouseChildren() && div->enabled()) {
                if (div->computedStyle().overflow() != Overflow::Visible) {
                    clipLeft   = std::max(clipLeft, left);
                    clipTop    = std::max(clipTop, top);
                    clipRight  = std::min(clipRight, right);
                    clipBottom = std::min(clipBottom, bottom);
                }
                for (const auto &child : div->children()) {
                    findSlopTarget(child.get(), left + div->scrollX(), top + div->scrollY(), clipLeft, clipTop, clipRight, clipBottom, search);
                }
            }
        }
    }

    Div *Window::hitSlopTarget(const float x, const float y, float &targetX, float &targetY) {
        // What the press lands on keeps it, if anything there takes presses
        std::vector<Div *> path{};
        hitPath(*_overlay, this, x, y, path);
        if (std::ranges::any_of(path, [](const Div *div) { return takesPresses(*div); })) {
            return nullptr;
        }

        SlopSearch search{.x = x, .y = y};
        constexpr int unbounded = std::numeric_limits<int>::max() / 2;
        findSlopTarget(this, 0, 0, -unbounded, -unbounded, unbounded, unbounded, search);
        if (!search.target) {
            return nullptr;
        }
        targetX = std::clamp(x, static_cast<float>(search.left), static_cast<float>(search.right - 1));
        targetY = std::clamp(y, static_cast<float>(search.top), static_cast<float>(search.bottom - 1));
        return search.target;
    }

    MouseEventStatus Window::handleMouseScroll(const MouseEvent &event) {
        const Mod &mod = event.modifiers;
        #ifdef __APPLE__
        const bool zooms = mod.ctrl || mod.super;
        #else
        const bool zooms = mod.ctrl;
        #endif
        if (zooms) {
            // Not a scroll, even when nothing takes the zoom
            if (event.scrollY == 0) {
                return MouseEventStatus::Over;
            }
            return handleZoom({
                .x = event.x, .y = event.y, .scale = std::pow(wheelZoomStep, static_cast<float>(event.scrollY)),
                .source = event.source, .modifiers = event.modifiers
            });
        }

        MouseEvent windowEvent = event;
        windowEvent.windowX    = event.x;
        windowEvent.windowY    = event.y;
        windowEvent.buttons    = _buttons;
        return Div::handleMouseScroll(windowEvent);
    }

    MouseEventStatus Window::handleZoom(const ZoomEvent &event) {
        ZoomEvent windowEvent = event;
        windowEvent.windowX   = event.x;
        windowEvent.windowY   = event.y;
        return Div::handleZoom(windowEvent);
    }

    MouseEventStatus Window::handleMouseButtonChange(const MouseEvent &event) {
        MouseEvent changed = event;

        // Control and the left button is the right one, from its press to its release (macOS)
        if (changed.button == MouseButton::LEFT) {
            const Mod &mod = changed.modifiers;
            if (changed.down && _ctrlClickIsRightClick && changed.source != InputMode::Touch && mod.ctrl && !mod.shift && !mod.alt
                && !mod.super) {
                changed.button = MouseButton::RIGHT;
                _ctrlClickHeld = true;
            } else if (!changed.down && _ctrlClickHeld) {
                changed.button = MouseButton::RIGHT;
                _ctrlClickHeld = false;
            }
        }

        const auto bit       = static_cast<unsigned>(changed.button);
        unsigned  &swallowed = presses(changed.source).swallowed;
        if (changed.down) {
            swallowed &= ~bit; // The release of an earlier one may never have come
            // During a drag, the press of another button or device cancels it, and that press and its release go
            // nowhere. A drag only armed is disarmed by another device's press, an ordinary one
            const bool another = !_dragAndDrop.heldBy(changed.source);
            if (_dragAndDrop.active() && (another || changed.button != MouseButton::LEFT)) {
                cancelDrag();
                swallowed |= bit;
                return MouseEventStatus::Handled;
            }
            if (another) {
                _dragAndDrop.cancel();
            }
        }

        // A press hides the tooltip (a touch long press shows it after this) and closes the popups it is outside of:
        // when that closed a modal one, the press (and its release) went to it
        if (changed.down) {
            hideTooltip(false);
            _tooltipSuppressed = true;
            if (_overlay->pressOutside(static_cast<int>(changed.x), static_cast<int>(changed.y), changed.button == MouseButton::RIGHT)) {
                swallowed |= bit;
                return MouseEventStatus::Handled;
            }
        } else if ((swallowed & bit) != 0) {
            swallowed &= ~bit;
            return MouseEventStatus::Handled;
        }

        // Through hit slop, the press and its release land on the target's edge
        if (changed.down) {
            float targetX = changed.x;
            float targetY = changed.y;
            Div  *target  = hitSlopTarget(changed.x, changed.y, targetX, targetY);
            _slopTarget   = target ? target->weak_from_this() : std::weak_ptr<Div>{};
            changed.x     = targetX;
            changed.y     = targetY;
        } else if (auto target = _slopTarget.lock()) {
            _slopTarget   = {};
            float targetX = changed.x;
            float targetY = changed.y;
            if (hitSlopTarget(changed.x, changed.y, targetX, targetY) == target.get()) {
                changed.x = targetX;
                changed.y = targetY;
            }
        }
        changed.windowX = changed.x;
        changed.windowY = changed.y;

        if (changed.down) {
            _buttons |= static_cast<unsigned>(changed.button);
            // Count the presses in a row, unless the backend did (SDL does, with the system's settings) or the touch
            // gestures
            if (changed.clickCount == 0) {
                const auto now   = std::chrono::steady_clock::now();
                const bool again = changed.button == _lastPressButton && now - _lastPress <= multiClickDelay
                                   && std::hypot(event.x - _lastPressX, event.y - _lastPressY) <= multiClickDistance;
                _clickCount = again ? _clickCount + 1 : 1;
                _lastPress  = now;
            } else {
                _clickCount = changed.clickCount;
            }
            _lastPressButton   = changed.button;
            _lastPressX        = event.x;
            _lastPressY        = event.y;
            changed.clickCount = _clickCount;
        } else {
            _buttons &= ~static_cast<unsigned>(changed.button);
            // The release and its click count as their press did
            changed.clickCount = changed.button == _lastPressButton ? _clickCount : 1;
        }
        changed.buttons = _buttons;

        // Pressed before another device's drag started: only released, without a click or a context menu
        if (!changed.down && _dragAndDrop.active() && !_dragAndDrop.heldBy(changed.source)) {
            handleMouseRelease(changed);
            return MouseEventStatus::Handled;
        }

        // A left press on a drag source arms a drag; a release ends it, and its press doesn't click (fingers drag
        // by a long press)
        if (changed.button == MouseButton::LEFT && changed.source != InputMode::Touch) {
            if (changed.down) {
                dragArm(changed);
            } else if (dragRelease(event.x, event.y, changed.source)) {
                handleMouseRelease(changed);
                return MouseEventStatus::Handled;
            }
        }

        auto res = Div::handleMouseButtonChange(changed);

        // The context menu on the right button's press, as on macOS and Linux, or its release, as on Windows; a touch
        // long press is a right press, held: on the press
        const bool contextOnRelease = _contextMenuOnRelease && changed.source != InputMode::Touch;
        if (changed.down) {
            handleMousePress(changed);
            if (changed.button == MouseButton::RIGHT && !contextOnRelease) {
                handleContextMenuRequest(changed);
            }
        } else {
            handleClick(changed);
            if (changed.button == MouseButton::LEFT && changed.clickCount >= 2) {
                handleDoubleClick(changed);
            }
            handleMouseRelease(changed);
            if (changed.button == MouseButton::RIGHT && contextOnRelease) {
                handleContextMenuRequest(changed);
            }
        }

        return res;
    }

    bool Window::requestContextMenuFromKeyboard() {
        if (_focusPath.empty()) {
            return false;
        }
        // At the focused div's center, for the deepest div of the focus path that asks for it
        const MouseEvent center = _focusPath.back()->mouseEventAtCenter();
        for (Div *div: std::views::reverse(_focusPath)) {
            if (!div->mouseEnabled() || !div->contextMenuRequested.hasSubscriptions()) {
                continue;
            }
            int originX = 0;
            int originY = 0;
            div->localToGlobal(originX, originY);
            MouseEvent local = center;
            local.x = center.windowX - static_cast<float>(originX);
            local.y = center.windowY - static_cast<float>(originY);
            div->contextMenuRequested.emit(local);
            return true;
        }
        return false;
    }

    // endregion

    // region Clipboard

    std::string Window::clipboardText() const {
        return _systemWindow ? _systemWindow->getClipboardText() : std::string{};
    }

    void Window::setClipboardText(const std::string &text) {
        if (_systemWindow) {
            _systemWindow->setClipboardText(text);
        }
    }

    // endregion

    // region Keyboard Events

    void Window::startTextInput() {
        if (_systemWindow) {
            _systemWindow->startTextInput();
        }
    }

    void Window::stopTextInput() {
        if (_systemWindow) {
            _systemWindow->stopTextInput();
        }
    }

    void Window::setTextInputArea(const int x, const int y, const int width, const int height, const int cursor) {
        if (_systemWindow) {
            _systemWindow->setTextInputArea(x, y, width, height, cursor);
        }
    }

    void Window::focusables(Div *div, std::vector<Div *> &list) {
        if (!div->enabled() || !div->visible() || div->computedStyle().display() == Display::None) {
            return;
        }
        div->updateTabStops();
        if (div->focusEnabled()) {
            list.push_back(div);
        }
        for (const auto &child: div->children()) {
            focusables(child.get(), list);
        }
    }

    bool Window::focusNext(const bool backwards) {
        std::vector<Div *> list{};
        // Within the topmost popup that traps the focus (a menu, a dialog), otherwise the app
        if (Popup *scope = _overlay->focusScope()) {
            focusables(scope, list);
        } else {
            focusables(app, list);
        }
        if (list.empty()) {
            return false;
        }
        const Div *current = deepest(_focusPath, [](const Div *div) { return div->focusEnabled(); });
        auto       found = std::ranges::find(list, current);
        const auto count = static_cast<std::ptrdiff_t>(list.size());
        std::ptrdiff_t index = backwards ? count - 1 : 0;
        if (found != list.end()) {
            index = (std::distance(list.begin(), found) + (backwards ? count - 1 : 1)) % count;
        }
        requestFocus(list[static_cast<std::size_t>(index)], true);
        return true;
    }

    template<class... T>
    bool Window::bubble(Signal<T...> Div::*signal, const T &...args) {
        settleFocus();
        // Decided before any handler runs (one may move the focus), each div kept alive meanwhile (one may remove it)
        std::vector<Div *> path{};
        for (Div *div: std::views::reverse(_focusPath)) {
            path.push_back(div);
            if (_overlay->trapsFocus(*div)) {
                break; // A key doesn't leave a menu or a dialog, on top or not: hovering opens a submenu over its menu
            }
        }
        if (path.empty()) {
            path.push_back(this);
        }
        std::vector<std::shared_ptr<Div>> keepAlive{};
        keepAlive.reserve(path.size());
        for (Div *div: path) {
            keepAlive.push_back(div->weak_from_this().lock());
        }
        return std::ranges::any_of(path, [&](Div *div) { return (div->*signal).emit(args...); });
    }

    bool Window::handleKeyPress(Key key, Mod mod) {
        hideTooltip(false);
        _tooltipSuppressed = true;
        settleFocus(); // A container disabled since the last frame doesn't get the key
        // Escape cancels a drag before anything else
        if (key == Key::ESCAPE && _dragAndDrop.active()) {
            cancelDrag();
            return true;
        }
        // Escape closes the topmost popup before anyone else sees it, unless the focus is in a field that has a use
        // for it (a search field with text, a number being typed), as browsers do
        if (key == Key::ESCAPE
            && std::ranges::none_of(_focusPath, [](const Div *div) { return div->takesEscape(); })
            && _overlay->dismissTop()) {
            return true;
        }
        // Tab moves the focus, before anyone else sees it
        if (key == Key::TAB && !mod.ctrl && !mod.alt && !mod.super) {
            return focusNext(mod.shift);
        }
        // So do the Menu key and Shift+F10, when something asks for a context menu
        const bool noOtherMod = !mod.ctrl && !mod.alt && !mod.super;
        if (((key == Key::MENU && !mod.shift) || (key == Key::F10 && mod.shift)) && noOtherMod
            && requestContextMenuFromKeyboard()) {
            return true;
        }
        return bubble(&Div::keyPressed, key, mod);
    }

    bool Window::handleKeyRepeat(Key key, Mod mod) {
        return bubble(&Div::keyRepeated, key, mod);
    }

    bool Window::handleKeyRelease(Key key, Mod mod) {
        return bubble(&Div::keyReleased, key, mod);
    }

    bool Window::handleType(const icu::UnicodeString &character) {
        return bubble(&Div::typed, character);
    }

    // endregion

    // region Callback Delegates

    void Window::windowMoved(const int /*x*/, const int /*y*/) {
        // std::cout << "Moved" << std::endl;
    }

    void Window::windowResized(const int width, const int height) {
        // The system window already holds the new size, the next frame lays out the root at it
        _windowWidth  = width;
        _windowHeight = height;

        // The next frame gets a new surface, at the new framebuffer size
        _surfaceStale = true;
        requestFrame();
    }

    void Window::windowActivated() {
        // std::cout << "Activated" << std::endl;
    }

    void Window::windowDeactivated() {
        // The pointer's release may never come back to this window
        cancelDrag();
    }

    void Window::windowMinimized() {
        // std::cout << "Minimized" << std::endl;
    }

    void Window::windowRestored() {
        // std::cout << "Restored" << std::endl;
    }

    bool Window::windowShouldClose() {
        return true;
    }

    // endregion

}
