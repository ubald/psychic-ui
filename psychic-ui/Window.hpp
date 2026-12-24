#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <vector>
#include "include/core/SkCanvas.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "Div.hpp"
#include "DragAndDrop.hpp"
#include "DragAndDropManager.hpp"
#include "Overlay.hpp"
#include "style/StyleManager.hpp"
#include "style/Style.hpp"
#include "components/Menu.hpp"
#include "signals/Signal.hpp"
#include "signals/Slot.hpp"
#include "SystemWindow.hpp"

namespace psychic_ui {

    class Toast;
    struct ToastOptions;
    class ToastStack;
    class DragPreview;
    class Tooltip;

    class Window : public Div {
    public:
        explicit Window(std::string title);
        ~Window() override;
        Window(const Window &) = delete;
        Window &operator=(const Window &) = delete;
        Window(Window &&) = delete;
        Window &operator=(Window &&) = delete;

        Window *window() override;
        const Window *window() const override;

        std::string getTitle() const;
        void setTitle(const std::string &title);

        bool getResizable() const;
        void setResizable(bool resizable);

        bool getDecorated() const;
        void setDecorated(bool decorated);

        void toggleMinimized();
        bool minimized() const;
        void setMinimized(bool minimized);

        void toggleMaximized();
        bool maximized() const;
        void setMaximized(bool maximized);

        void toggleFullscreen();
        bool getFullscreen() const;
        void setFullscreen(bool fullscreen);

        /**
         * Whether the system window is shown. Not the `visible` style: the window's own visibility, which
         * `close()` turns off and the application follows.
         */
        bool windowVisible() const;
        void setWindowVisible(bool value);

        /**
         * Moves the window with the mouse until `stopDrag()`, for a custom title bar. Prefer `addDragArea`,
         * which also works where applications can't place their windows (Wayland).
         */
        void startDrag();
        void stopDrag();

        /**
         * Whether the window can be moved from inside it (custom title bars). False on Wayland when the
         * system window has no way to hand the move to the compositor: use system decorations there.
         */
        bool supportsDrag() const;

        /**
         * Marks a div as a part of the window that moves it when dragged, like a title bar. Pressing on its
         * interactive children (anything with mouse button or click handlers) still reaches them.
         * Held weakly: a div that goes away stops being one. With `when`, it is one only while `when` answers true
         * (asked for each press), for a part that moves the window in some states only.
         */
        void addDragArea(const std::shared_ptr<Div> &div, std::function<bool()> when = {});

        /**
         * Whether a press at this point (window coordinates) should move the window. The system window
         * asks it before the press is dispatched, so that the window manager or compositor moves the window.
         */
        bool isDragArea(int x, int y);

        int windowX() const;
        int windowY() const;
        void setWindowPosition(int x, int y);

        int windowWidth() const;
        int windowHeight() const;
        void setWindowSize(int width, int height);

        /**
         * Attaches the window to the system window that shows it, or detaches it with `nullptr`.
         * Skia is set up on the first frame drawn after, in the system window's GL context.
         */
        void open(SystemWindow *systemWindow);
        SystemWindow *systemWindow() const;
        void close();
        void drawAll();

        /**
         * The frame's work before painting, in order: compute the dirty styles (visible or not),
         * then lay out the tree if needed. Called by `drawAll`, needs no canvas.
         */
        void updateStylesAndLayout();

        /**
         * Paint the window into a canvas sized in pixels, as `drawAll` paints its GL surface: cleared, then the tree
         * scaled by the pixel ratio. For drawing elsewhere than the system window (an offscreen raster surface); the
         * styles and layout are the caller's to update first.
         */
        void paint(SkCanvas *canvas, float pixelRatio);

        /**
         * How many style passes a frame may run when `styleUpdated` callbacks keep invalidating styles
         */
        static constexpr int maxStylePasses = 4;

        /**
         * How many layouts a frame may run for what a layout or the popups' placement changes; one more lays out what
         * the last left, the rest waits for the next frame
         */
        static constexpr int maxLayoutPasses = 4;

        // region Frames

        /**
         * Whether the window has something new to draw: a frame was asked for (`requestFrame`, the first one, a
         * resize), a task was posted (`post`), styles or the layout are dirty, or something moves (`animating`). With
         * `nextFrameTime`, what a runner needs to sleep while nothing changes; input events are the runner's own
         * business (it draws after them).
         */
        bool needsFrame() const;

        /**
         * When the window has something to do next without input, on the system window's `gestureTime()` clock: a
         * tooltip's delay, a toast's timeout, a long press. nullopt when nothing waits.
         */
        std::optional<std::chrono::nanoseconds> nextFrameTime() const;

        /**
         * How long a runner may wait for input before drawing again, at `now` (`gestureTime()`): zero when the window
         * needs a frame, nullopt when nothing but input can change it
         */
        std::optional<std::chrono::nanoseconds> untilNextFrame(std::chrono::nanoseconds now) const;

        /**
         * Ask for a frame, for a change the window can't see: something a `draw` reads changing without input, a style
         * or layout change. Wakes the system window's loop (`SystemWindow::wake`) the first time after a frame. One of
         * the two calls that may come from another thread, with `post`.
         */
        void requestFrame();

        /**
         * Hand a task to the UI thread, from any thread: it runs at the start of the next frame (`runPosted`, first in
         * `drawAll`), after the tasks posted before it, and asks for that frame (`requestFrame`). The UI stays
         * single-threaded: another thread changes the window and its divs only through a task. A hidden window
         * (`windowVisible()` false) runs its tasks once it draws again, so stop or coalesce posts to one. A task must
         * not capture a `shared_ptr` to the window (the queue would keep it alive: a cycle); capture a `weak_ptr`, or a
         * raw pointer whose lifetime the caller guarantees. Tasks still queued when the window is destroyed are
         * destroyed without running; the caller must stop posting before that.
         */
        void post(std::function<void()> task);

        /**
         * Run the posted tasks, in posting order; UI thread only. `drawAll` calls it first; tests call it themselves.
         * A task posted while they run waits for the next call. When a task throws, the rest of its batch goes back to
         * the front of the queue and the exception propagates.
         */
        void runPosted();

        // endregion

        // region Animation

        /**
         * Advance what moves with time: tweens (`Animated`, `Div::animate`) and style transitions. `drawAll` calls it
         * every frame with the system window's `gestureTime()`, after `updateGestures` and `updatePopups` and before
         * the styles and the layout; tests call it with their own times. A tween started after it, until the frame
         * ends, starts at its time (`animationClock`); one started between frames starts with the next one.
         */
        void updateAnimations(std::chrono::nanoseconds now);

        /**
         * The time of the frame being made: what `updateAnimations` was last given, until `drawAll` ends. nullopt
         * between frames.
         */
        std::optional<std::chrono::nanoseconds> animationClock() const;

        /**
         * Tick an animation in `updateAnimations` until it ends; held weakly, so it ends with its owner too
         */
        void startAnimation(const std::shared_ptr<Animation> &animation);

        /**
         * Whether something moves: a tween, a style transition, kinetic scrolling
         */
        bool animating() const;

        /**
         * Whether motion is reduced: every duration is 0, values jump to their end (style transitions, `Animated`,
         * `Div::animate`). Kinetic scrolling, which follows the finger, stays. Off by default: SDL doesn't say what
         * the system prefers.
         */
        bool reducedMotion() const { return _reducedMotion; }

        /**
         * Reduce motion or not; reducing it ends what moves now
         */
        template<class Self>
        Self &reducedMotion(this Self &self, detail::BoolArg reduced) {
            static_cast<Window &>(self).updateReducedMotion(reduced.value);
            return self;
        }

        /**
         * How fast animations play (1, the default): 0.1 plays them ten times slower, to look at them. The animation
         * clock advances by the time between `updateAnimations` calls times this; the timers (tooltip delays, toast
         * timeouts, a long press) and kinetic scrolling keep the real time.
         */
        float animationSpeed() const { return _animationSpeed; }

        template<class Self>
        Self &animationSpeed(this Self &self, detail::FloatArg speed) {
            static_cast<Window &>(self)._animationSpeed = std::max(speed.value, 0.0f);
            return self;
        }

        // endregion

        // region Popups

        /**
         * Where the application's content goes, filling the window
         */
        Div &appContainer() const {
            return *app;
        };

        /**
         * The layer above the content where popups go (menus, select lists, tooltips, dialogs, toasts): see `Popup`
         */
        Overlay &overlay() const {
            return *_overlay;
        }

        /**
         * Open a menu (closing the open one), at a point in window coordinates: below it and to its right, flipped and
         * shifted to stay inside the window
         * @throws std::invalid_argument for a null item, before closing the open menu
         */
        Menu &openMenu(const MenuItems &items, int x, int y);

        /**
         * Open a menu beside a div, on a side of it (below by default), lined up with its start
         * @throws std::invalid_argument for a null item, before closing the open menu
         */
        Menu &openMenu(const MenuItems &items, Div &anchor, Side side = Side::Bottom, PopupAlign align = PopupAlign::Start);

        /**
         * Open a menu made by hand (closing the open one), std::invalid_argument for no menu
         *
         * Each menuOpened is followed by one menuClosed for that menu, whatever their handlers do. A handler that
         * opens this menu again as it closes to be reopened has opened it: it isn't closed again. One that closes it
         * while it takes the focus, before menuOpened, leaves it closed and neither is emitted; the menu returned may
         * so be closed already (`isOpen()`).
         */
        Menu &openMenu(const std::shared_ptr<Menu> &menu);

        /**
         * Open a context menu at a point (window coordinates), like `openMenu` there, with the `context` class.
         * `Div::contextMenu(items)` calls it when a context menu is asked for on the div; `fromKeyboard` (the Menu
         * key, Shift+F10) gives the menu the focus with its first item highlighted.
         * @throws std::invalid_argument for a null item, before closing the open menu
         */
        Menu &openContextMenu(const MenuItems &items, float x, float y, bool fromKeyboard = false);

        /**
         * Close the open menu, with its submenus
         */
        void closeMenu();

        /**
         * Show a toast in the bottom right corner, over the ones already there (see `ToastOptions`)
         */
        Toast &toast(const ToastOptions &options);

        /**
         * The toasts' stack, made on the first toast
         */
        ToastStack &toasts();

        /**
         * The tooltip showing now, or nullptr
         */
        Tooltip *tooltip() const { return _tooltip.get(); }

        /**
         * How long the mouse rests on a div with a `tooltip` before it shows, and how soon after one hides the next
         * one shows at once (Pivotal's)
         */
        static constexpr std::chrono::nanoseconds tooltipDelay    = std::chrono::milliseconds(300);
        static constexpr std::chrono::nanoseconds tooltipWarmTime = std::chrono::milliseconds(400);

        /**
         * Advance the popups with time: a tooltip's delay, the toasts' timers. `drawAll` calls it every frame with the
         * system window's `gestureTime()`; tests call it with theirs.
         */
        void updatePopups(std::chrono::nanoseconds now);

        // endregion

        /**
         * The cursor the mouse shows now (`cursor` is the style property)
         */
        Cursor currentCursor() const { return _cursor; }
        void setCursor(Cursor cursor);

        // region Signals

        Signal<> menuOpened{};
        Signal<> menuClosed{};

        PSYCHIC_UI_EVENT(onMenuOpen, menuOpened)
        PSYCHIC_UI_EVENT(onMenuClose, menuClosed)

        // endregion

        // region Input Mode

        /**
         * What the user points with, as last seen: `Pointer` until a backend reports a finger on a touch screen
         * (`Touch`, until the next real mouse motion) or a pen (`Pen`). In touch mode the `:touch` pseudo-class
         * matches every div of the window.
         */
        InputMode inputMode() const { return _inputMode; }

        /**
         * Set the input mode, as the backends do: see `handleInputModeChange`
         */
        template<class Self>
        Self &inputMode(this Self &self, InputMode mode) {
            static_cast<Window &>(self).handleInputModeChange(mode);
            return self;
        }

        /**
         * Emitted with the new mode when the input mode changes
         */
        Signal<InputMode> inputModeChanged{};

        PSYCHIC_UI_EVENT(onInputModeChange, inputModeChanged)

        /**
         * Called by the backends with the device each input event came from: a change restyles the window
         * (`:touch`) and emits `inputModeChanged`, the same mode again does nothing. The style manager's density
         * follows with the next frame that has no finger down, no button held and no drag, so that a gesture ends on
         * the layout it started on. A window given a style manager at another density than its input mode's (shared
         * with a window in touch mode) leaves it so until its first input, which the density follows even in the same
         * mode.
         */
        virtual void handleInputModeChange(InputMode mode);

        // endregion

        // region Touch

        /**
         * When a touch event happened: a monotonic clock's reading (the backend's event timestamps, the
         * system window's `gestureTime()` for frames). Only differences matter.
         */
        using GestureTime = std::chrono::nanoseconds;

        /**
         * How far a finger moves (window units) before a press becomes a drag or a pan
         */
        static constexpr float touchSlop = 8.0f;

        /**
         * How long a finger stays down, within the slop, to start a drag from a drag source, or elsewhere to raise a
         * context press (a right button press)
         */
        static constexpr GestureTime longPressDelay = std::chrono::milliseconds(500);

        /**
         * Kinetic scrolling: the speed (window units per second) a pan must have when the finger lifts to keep
         * scrolling, the share of its speed it keeps every millisecond, and the speed where it stops
         */
        static constexpr float flingMinVelocity  = 50.0f;
        static constexpr float flingDecay        = 0.998f;
        static constexpr float flingStopVelocity = 10.0f;

        /**
         * A pan that rests this long before the finger lifts doesn't fling
         */
        static constexpr GestureTime flingRestDelay = std::chrono::milliseconds(100);

        /**
         * The fingers of a direct touch screen, from the backends (window coordinates, and the finger's id
         * among those down), which turn the input mode to touch. The window follows up to two fingers.
         * It makes mouse events of the first: a tap clicks where the finger landed; past `touchSlop` it pans
         * the scrollable div under the finger when it can scroll along the drag's main axis (with kinetic
         * scrolling after), otherwise it presses where the finger landed and drags; held `longPressDelay`
         * without moving, it starts a drag from the drag source where it landed (see `dragAndDrop`), which then
         * follows the finger and drops where it lifts, or elsewhere it is a right button press, released when
         * the finger lifts. A finger landing while kinetic scrolling runs only stops it.
         * A second finger ends the first one's gesture without a click, a tap or a fling (except a drag, which
         * ignores it), and both pinch: the next `updateGestures` after they moved emits a `ZoomEvent` around their
         * center (`scale` their distance's change, `pan` their center's move), one for all the moves in between.
         * Lifting either ends the pinch. Other fingers are ignored. Once a gesture is over, the fingers still down, and
         * those landing beside them, do nothing until all have lifted.
         */
        void handleTouchPress(float x, float y, GestureTime time, std::uint64_t finger = 0);
        void handleTouchMove(float x, float y, GestureTime time, std::uint64_t finger = 0);
        void handleTouchRelease(float x, float y, GestureTime time, std::uint64_t finger = 0);

        /**
         * The system took a finger away: a press in progress is released without a click, no fling; a pinch
         * ends as if the finger lifted
         */
        void handleTouchCancel(GestureTime time, std::uint64_t finger = 0);

        /**
         * Advance what goes on without events: a long press fires, a pinch's moves zoom, kinetic scrolling
         * moves and slows down.
         * `drawAll` calls it every frame with the system window's `gestureTime()`; tests call it with theirs.
         */
        void updateGestures(GestureTime now);

        /**
         * Whether kinetic scrolling is moving a div
         */
        bool flinging() const { return _flinging; }

        // endregion

        // region Drag and drop

        /**
         * The drag session: a left press on a div with a `dragSource` (or on a descendant that doesn't take presses
         * itself) arms it, a move past `DragAndDrop::dragThreshold` starts the drag; a finger starts it by a long
         * press instead (`longPressDelay`), and drops where it lifts (a touch cancel cancels; a second finger is
         * ignored). Only the device that started it (the mouse, a pen or that finger) moves, drops or releases it. A
         * `DragPreview` shows the payload at the pointer while it lasts (`dragPreview`). While it lasts, the session
         * takes every move and the release before the divs do (no hover changes, no `mouseMoved`, no click from the
         * press): the deepest div under the pointer whose `dropTarget` accepts the payload gets `dragEntered`,
         * `dragMoved` and `dragExited`, and `dropped` on the release, then the source gets `dragEnded`. Escape and the
         * window losing the focus cancel it, and so does the press of another button or device, which goes nowhere.
         * `DragAndDropManager` does all this, and says which divs can be a source or a target.
         */
        const DragAndDrop &dragAndDrop() const { return _drags.session(); }

        /**
         * What the live drag shows under the pointer (in the overlay), or nullptr
         */
        DragPreview *dragPreview() const { return _drags.preview(); }

        /**
         * Ends the drag without a drop (the target under the pointer gets `dragExited`, the source `dragEnded`), or
         * disarms the press
         */
        void cancelDrag() { _drags.cancel(); }

        // endregion

        // region Style

        /**
         * Helper to forward the stylesheet loading to the style manager
         * and refresh our children's runtime styles
         * @tparam T :StyleSheet
         */
        template<typename T>
        void loadStyleSheet(bool reset = false) {
            styleManager()->loadStyleSheet<T>(reset);
            restoreRuntimeStyles();
        }

        /**
         * Use a skin set for the style manager: every component hatches a new skin. The theme: a theme picked with
         * `theme(t)` stays picked, itself if it is one of the set's (`SkinSet::themes()`), else the set's theme of
         * the same scheme (its light or dark theme); a window following the system keeps following it, with the
         * pair given to `followSystemTheme` if both are the set's, else the set's own (`SkinSet::theme(scheme)`).
         */
        template<class S, class Self>
        Self &skinSet(this Self &self) {
            static_assert(std::is_base_of_v<SkinSet, S>, "S must extend SkinSet");
            static_cast<Window &>(self).updateSkinSet(std::make_unique<S>());
            return self;
        }

        /**
         * Use a skin set made elsewhere, std::invalid_argument for no set
         */
        template<class Self>
        Self &skinSet(this Self &self, std::unique_ptr<SkinSet> skinSet) {
            static_cast<Window &>(self).updateSkinSet(std::move(skinSet));
            return self;
        }

        /**
         * The style manager's theme
         */
        const Theme &theme() const { return styleManager()->theme(); }

        /**
         * Switch the style manager's theme: its stylesheets load again with the new values.
         * The window stops following the system's light or dark mode.
         */
        template<class Self>
        Self &theme(this Self &self, const Theme &theme) {
            static_cast<Window &>(self).updateTheme(theme);
            return self;
        }

        /**
         * Follow the system's light or dark mode (what a new window does): the skin set's light theme while the
         * system is light, its default theme (dark) while it is dark or doesn't say; switched live as the system
         * changes (`handleColorSchemeChange`). With a pair, those two themes instead.
         */
        template<class Self>
        Self &followSystemTheme(this Self &self) {
            static_cast<Window &>(self).updateFollowSystemTheme(nullptr, nullptr);
            return self;
        }

        template<class Self>
        Self &followSystemTheme(this Self &self, const Theme &light, const Theme &dark) {
            static_cast<Window &>(self).updateFollowSystemTheme(&light, &dark);
            return self;
        }

        /**
         * Whether the theme follows the system (until `theme(t)` picks one)
         */
        bool followsSystemTheme() const { return _followSystemTheme; }

        /**
         * The system's light or dark mode, as its system window last reported it (`Unknown` before, or when the
         * platform doesn't say)
         */
        ColorScheme colorScheme() const { return _colorScheme; }

        /**
         * The theme following the system picks now
         */
        const Theme &systemTheme() const;

        /**
         * Called by the system window when the system goes light or dark (and when it attaches): a window
         * following the system switches themes, then `colorSchemeChanged` is emitted. The same scheme again
         * does nothing.
         */
        virtual void handleColorSchemeChange(ColorScheme scheme);

        Signal<ColorScheme> colorSchemeChanged{};

        PSYCHIC_UI_EVENT(onColorSchemeChange, colorSchemeChanged)

        // endregion

        // region Focus

        /**
         * The deepest div of the focus path, or nullptr
         */
        Div *focusedDiv() const { return _focusPath.empty() ? nullptr : _focusPath.back(); }

        /**
         * The divs under `div` (it included) that Tab stops at, in document order: focusEnabled, enabled, visible
         * and displayed, their ancestors up to `div` too
         */
        static void focusables(Div *div, std::vector<Div *> &list);

        /**
         * Focus a div (and the path to it), or nothing. `visible` is whether the focus should show (`:focus-visible`):
         * true when it moved with the keyboard, false for a press.
         *
         * The divs that lose the focus emit `blurred`, then those of the new path `focused`, each outermost first. Their
         * handlers may ask for the focus too: it moves at once, before `requestFocus` returns to them, and the move
         * they were called for stops there. What it hadn't focused yet emits nothing, what it had emits `blurred` if
         * it isn't on the new path, and what keeps the focus isn't told again. Asking for the div being focused
         * already only changes `visible`. The last request wins, up to `maxFocusRequests` inside one another. (Other
         * handlers of the event being emitted still run, after the events of the move that one of them asked for.)
         *
         * They may also remove or disable what is being focused: the path stops at the parent of what they did it to.
         */
        void requestFocus(Div *component, bool visible = false);

        /**
         * How many focus requests may run inside one another, each from a focus or blur handler of the one before: two
         * divs that send the focus to each other would never stop. The next ones are ignored, so the focus stays on
         * the div focused last.
         */
        static constexpr int maxFocusRequests = 64;

        /**
         * Whether the focus moved with the keyboard, so that the focused div shows a focus ring (`:focus-visible`)
         */
        bool focusVisible() const { return _focusVisible; }

        /**
         * Show the focus or not where it is (`:focus-visible`), without moving it: unlike `requestFocus` on what
         * already has it, nothing is focused again (no `focused`, no text input started)
         */
        void focusVisible(bool visible);

        /**
         * Move the focus to the next div that takes it (focusEnabled, enabled, visible), in document order,
         * or the previous one with `backwards`; wraps around. It goes on from the focused div's place, even if that
         * one doesn't take the focus or was hidden since. Tab and Shift+Tab do it. While a popup that traps the focus
         * is open (a menu, a dialog), only among its divs.
         * @return Whether a div took the focus
         */
        bool focusNext(bool backwards = false);

        // endregion

        // region Window Delegate

        virtual void windowMoved(int x, int y);
        virtual void windowResized(int width, int height);
        virtual void windowActivated();
        virtual void windowDeactivated();
        virtual void windowMinimized();
        virtual void windowRestored();
        virtual bool windowShouldClose();


        virtual bool dropEvent(const std::vector<std::string> & /* filenames */) { return false; /* To be overridden */ }

        // endregion

        // region Mouse

        // The backends call these with the event in window coordinates. The window fills in `windowX` and
        // `windowY`, `buttons` (from the presses and releases it saw) and, on a press, `clickCount` when the
        // backend left it 0. A press goes through mouseButtonChanged, mousePressed, then contextMenuRequested for
        // the right button (unless `contextMenuOnRelease`); a release through mouseButtonChanged, clicked (left
        // button), doubleClicked (from the second press in a row), mouseReleased, then contextMenuRequested for the
        // right button with `contextMenuOnRelease`.

        /**
         * Also follows the div under the mouse with a `tooltip`, to show it after `tooltipDelay`
         */
        MouseEventStatus handleMouseMove(const MouseEvent &event, bool handled) override;
        /**
         * With Ctrl (or Cmd on macOS), the wheel is a zoom (`handleZoom`, `wheelZoomStep` per step) and never a scroll:
         * `mouseScrolled` doesn't get it and no div scrolls, even when nothing takes the zoom or the wheel only moved
         * sideways (then nothing happens)
         */
        MouseEventStatus handleMouseScroll(const MouseEvent &event) override;

        /**
         * A zoom around a point in window coordinates (a trackpad pinch from the backends, or two fingers on a touch
         * screen), for the deepest div under it with a `zoomed` subscriber
         */
        MouseEventStatus handleZoom(const ZoomEvent &event) override;

        /**
         * The zoom of one wheel step with Ctrl (or Cmd on macOS)
         */
        static constexpr float wheelZoomStep = 1.1f;

        /**
         * A press first closes the popups it is outside of (`Overlay::pressOutside`); one that closed a modal popup
         * goes no further, and neither does its release. During a drag, a press of another button than the left one,
         * or from another device than the drag's, cancels the drag and goes no further either, nor does its release.
         * A press on nothing that takes presses goes to the nearest div whose `hitSlop` reaches it, as if it
         * landed on its edge, and so does its release while still within that slop
         */
        MouseEventStatus handleMouseButtonChange(const MouseEvent &event) override;

        /**
         * Whether the right button asks for a context menu on its release, as on Windows (the default there), rather
         * than on its press, as on macOS and Linux (the default elsewhere). A touch long press always asks on the
         * press (it is held), the keyboard when its key goes down.
         */
        /**
         * Whether a left press with Control (and no other modifier) is a right press, for the whole press and its
         * release (the right button, a context menu, no click), as Cocoa applications do on macOS (the default
         * there; AppKit delivers it as a left press with Control, and SDL leaves it so by default). Not for touches.
         */
        bool ctrlClickIsRightClick() const { return _ctrlClickIsRightClick; }

        template<class Self>
        Self &ctrlClickIsRightClick(this Self &self, detail::BoolArg rightClick) {
            static_cast<Window &>(self)._ctrlClickIsRightClick = rightClick.value;
            return self;
        }

        bool contextMenuOnRelease() const { return _contextMenuOnRelease; }

        template<class Self>
        Self &contextMenuOnRelease(this Self &self, detail::BoolArg onRelease) {
            static_cast<Window &>(self)._contextMenuOnRelease = onRelease.value;
            return self;
        }

        /**
         * The div a press here goes to through its `hitSlop`, and the point on it the press moves to; nullptr
         * when the press lands on something that takes presses (a subscriber to a press, click or context signal, or
         * a drag source), or no slop reaches it
         */
        Div *hitSlopTarget(float x, float y, float &targetX, float &targetY);

        /**
         * The deepest div with a tooltip under a point (window coordinates), as a press would find it
         */
        Div *tooltipTargetAt(float x, float y);

        /**
         * Presses of the same button in a row count as one more click when this close in time and space
         */
        static constexpr std::chrono::milliseconds multiClickDelay{500};
        static constexpr float                     multiClickDistance = 4.0f;

        // endregion

        // region Clipboard

        /**
         * The system clipboard's text, in UTF-8
         */
        std::string clipboardText() const;
        void setClipboardText(const std::string &text);

        // endregion

        // region Keyboard

        void startTextInput();
        void stopTextInput();

        /**
         * Where text is being typed, for the on-screen keyboard and an input method's candidates
         */
        void setTextInputArea(int x, int y, int width, int height, int cursor);

        /**
         * A key or typed text from the system window. Escape closes the topmost popup and Tab moves the focus
         * first, unless Ctrl, Alt or Super makes it a shortcut; otherwise it bubbles up the focus path, deepest
         * first, until a handler returns true (it used it), not past an open popup that traps the focus: up to the
         * window's own handlers, which also get it when nothing has the focus, so that the app's shortcuts work
         * wherever the focus is. A key pressed is offered to the divs around the focused one first, outermost first
         * (`Div::captureKey`).
         * @return Whether something used it
         */
        bool handleKeyPress(Key key, Mod mod);
        bool handleKeyRepeat(Key key, Mod mod);
        bool handleKeyRelease(Key key, Mod mod);

        /**
         * The text of one input event, whole: a text field makes one edit of it. Empty, it does nothing.
         */
        bool handleType(const icu::UnicodeString &text);

        // endregion


    protected:

        void updateReducedMotion(bool reduced);
        void finishAnimations(const std::vector<std::weak_ptr<Animation>> &scheduled);
        void updateTheme(const Theme &theme);
        void applyTheme(const Theme &theme);
        void updateSkinSet(std::unique_ptr<SkinSet> skinSet);
        void updateFollowSystemTheme(const Theme *light, const Theme *dark);
        void applySystemTheme();
        void styleManagerChanged() override;

        /**
         * Declare the divs' runtime rules (`createStyles`) again, which the style manager drops with the others
         */
        void restoreRuntimeStyles();

        // region Default DIVs

        // Children of the window, which owns them
        Div     *app{nullptr};
        Overlay *_overlay{nullptr};

        // endregion

        // region Popups

        /**
         * Open a menu only the overlay keeps: when a handler closes it as it opens, the reference returned stays valid
         * until the next frame
         */
        Menu &openOwnMenu(const std::shared_ptr<Menu> &menu);

        /**
         * The menu closed: emit menuClosed, once for each time it was opened
         */
        void handleMenuClosed(const Menu *menu);

        // On the menus opened here, until they close: apps keep menus, to open them again or in another window. By
        // menu, since a handler of menuClosed can open one while another is opening.
        std::unordered_map<const Menu *, ScopedSlot> _menuSlots{};

        std::shared_ptr<ToastStack> _toasts{};
        std::shared_ptr<Tooltip>    _tooltip{};     // Open, or nullptr
        std::weak_ptr<Tooltip>      _hidTooltip{};  // The last one hidden, while it fades out
        std::weak_ptr<Div>          _tooltipTarget{}; // The div under the mouse with a tooltip
        std::optional<std::chrono::nanoseconds> _tooltipSince{}; // When the mouse came to rest on it (the next frame)
        bool                        _tooltipSuppressed{false}; // Pressed or typed: none until the mouse moves to another
        bool                        _tooltipWarm{false};       // One just hid: the next one shows at once
        std::optional<std::chrono::nanoseconds> _warmSince{};
        bool                        _touchTooltip{false};      // Shown by a long press, until the finger lifts
        #ifdef __APPLE__
        bool                        _ctrlClickIsRightClick{true};
        #else
        bool                        _ctrlClickIsRightClick{false};
        #endif
        bool                        _ctrlClickHeld{false}; // The left button is down as a right one
        #ifdef _WIN32
        bool                        _contextMenuOnRelease{true};
        #else
        bool                        _contextMenuOnRelease{false};
        #endif

        void showTooltip(Div &target);
        void hideTooltip(bool warm);

        // endregion

        // region Animation and frames

        std::vector<std::weak_ptr<Animation>> _scheduledAnimations{};
        std::chrono::nanoseconds              _animationTime{};
        std::optional<std::chrono::nanoseconds> _animationRealTime{}; // What updateAnimations was last given
        float                                 _animationSpeed{1.0f};
        bool                                  _animationClockFresh{false}; // From updateAnimations to the end of drawAll
        bool                                  _reducedMotion{false};
        std::uint64_t                         _motionReductions{0}; // Even if a callback turns motion back on
        std::atomic<bool>                     _frameRequested{true}; // Until the first frame
        std::mutex                            _postedMutex{};
        std::vector<std::function<void()>>    _posted{};          // `post`'s queue, under `_postedMutex`
        std::atomic<bool>                     _hasPosted{false};  // `_posted` isn't empty, read by `needsFrame`
        std::vector<std::weak_ptr<Div>>       _startingDivs{};       // With their starting class (`Div::startingClass`)
        std::vector<std::weak_ptr<Div>>       _exitingDivs{};        // Leaving (`Div::exit`)

        /**
         * Let the divs with their starting class go (they restyle from it)
         * @return Whether there was one
         */
        bool releaseStartingClasses();

        /**
         * Finish the exits that are over: styled since they started, nothing of them transitioning
         */
        void settleExits();

        // The style manager's generations this window is at: it is shared, so another window may have changed the rules
        std::optional<std::size_t> _appliedRules{};      // `rulesGeneration` of the last whole style pass, if any
        std::size_t                _restoredGeneration{0}; // `clearedGeneration` its runtime rules were declared for

        std::uint64_t _slidePass{0};       // Layout transitions: the passes after a layout (`Div::layoutOffsetX`)
        std::size_t   _slideGeneration{0}; // The rules, and the window size, of the last one
        int           _slideWidth{0};
        int           _slideHeight{0};

        /**
         * After a layout: the layout transitions slide what moved, or snap with new rules or a new window size
         */
        void slideLayout();

        friend class Div;
        friend class Overlay;

        // endregion

        // region Rendering

        // Set by `open` on the UI thread only, which reads it without the lock. `requestFrame`, from any thread, holds
        // the lock shared around `wake`, so that `open` (a system window detaching) waits for the wakes in progress.
        SystemWindow           *_systemWindow{nullptr};
        std::shared_mutex      _systemWindowMutex{};
        sk_sp<GrDirectContext> _sk_context{nullptr};
        sk_sp<SkSurface>       _sk_surface{nullptr};
        SkCanvas               *_sk_canvas{nullptr};

        // Asks for a frame when the style manager's rules change. After what `requestFrame` uses, so that it ends first
        ScopedSlot _onRulesInvalidated{};

        // endregion

        // region Window

        std::string _title;
        bool        _windowVisible{true};
        bool        _fullscreen{false};
        bool        _resizable{true};
        bool        _decorated{true};


        // endregion

        // region Mouse

        /**
         * Cursor to use when this component has the mouse focus
         */
        Cursor _cursor{Cursor::Arrow};

        InputMode _inputMode{InputMode::Pointer};
        bool      _densityStale{false}; // The input mode changed since the density last followed it
        bool      _densityInherited{false}; // Its style manager came at another density, and no input since

        /**
         * The density for the input mode
         */
        [[nodiscard]] Density inputDensity() const;

        /**
         * Whether the density has to follow the input mode, and nothing is held that it would move the layout under
         */
        bool densityDue() const;

        /**
         * Before the frame's styles: the density follows the input mode, when it's due
         */
        void updateDensity();

        bool _focusVisible{false};

        ColorScheme          _colorScheme{ColorScheme::Unknown};
        bool                 _followSystemTheme{true};
        std::optional<Theme> _lightTheme{}; // The pair followSystemTheme was given, else the skin set's
        std::optional<Theme> _darkTheme{};

        /**
         * The div the last press went to through its hit slop, for its release
         */
        std::weak_ptr<Div> _slopTarget{};

        // The buttons held, and the last press, for counting clicks
        unsigned                                           _buttons{0};
        std::chrono::time_point<std::chrono::steady_clock> _lastPress{};
        MouseButton                                        _lastPressButton{MouseButton::NONE};
        InputMode                                          _lastPressSource{InputMode::Pointer};
        float                                              _lastPressX{0};
        float                                              _lastPressY{0};
        unsigned                                           _clickCount{0};
        GestureTime                                        _lastTap{}; // On the touch clock

        /**
         * The buttons whose press closed a modal popup, cancelled a drag or was cancelled by the window: their
         * release goes nowhere. By device (input mode), since another's release may come in between.
         */
        std::array<unsigned, 3> _swallowed{};

        // End input whose release the window may never see, without a click or a drop.
        void cancelPresses();

        /**
         * The window's touch gestures as mouse events, from a finger at x, y
         */
        MouseEvent touchEvent(float x, float y, MouseButton button = MouseButton::NONE, bool down = false) const;

        /**
         * The Menu key or Shift+F10: a context menu request on the focused div, at its center
         */
        bool requestContextMenuFromKeyboard();

        // endregion

        // region Touch

        enum class TouchPhase : std::uint8_t {
            None,     // No finger down
            Pending,  // Down, within the slop: a tap, a long press, a drag or a pan
            Pressing, // Pressing a mouse button (_touchButton): a drag or a long press
            Panning,  // Scrolling _panTarget
            Pinching, // Two fingers down: zooming
            Dragging, // Dragging from a drag source, since a long press on it
            Ignored   // The gesture is over, or was none (it stopped kinetic scrolling): nothing until all have lifted
        };

        TouchPhase                _touchPhase{TouchPhase::None};
        std::vector<std::uint64_t> _fingers{};       // The ids of all the fingers down, followed or not
        std::uint64_t             _touchFinger{0};   // The first finger's id
        std::uint64_t             _pinchFinger{0};   // The second finger's id, while pinching
        float                     _pinchX{0};        // And where it is
        float                     _pinchY{0};
        float                     _pinchCenterX{0};  // The fingers' center and distance at the last zoom
        float                     _pinchCenterY{0};
        float                     _pinchDistance{0};
        MouseButton               _touchButton{MouseButton::LEFT};
        float                     _touchStartX{0};
        float                     _touchStartY{0};
        float                     _touchX{0};
        float                     _touchY{0};
        GestureTime               _touchStart{};
        GestureTime               _touchTime{};
        std::weak_ptr<Div>        _panTarget{};
        float                     _panVelocityX{0};
        float                     _panVelocityY{0};
        float                     _panRemainderX{0};
        float                     _panRemainderY{0};
        bool                      _flinging{false};
        GestureTime               _flingTime{};

        void touchPressButton(MouseButton button);
        void touchEnd();

        /**
         * What a gesture leaves: fingers still down do nothing until they have all lifted
         */
        [[nodiscard]] TouchPhase phaseAfterGesture() const;

        /**
         * A long press: starts a drag from the drag source where the finger landed
         * @return whether a drag started, which then takes the finger's moves and its lifting
         */
        bool touchDragStart();

        /**
         * End the first finger's gesture without a click, a tap or a fling, whether or not it is still down: a press is
         * released without clicking, a pan stops, a pending tap or long press is dropped
         */
        void touchAbort();

        /**
         * Two fingers pinch, from where they are
         */
        void pinchStart(std::uint64_t finger, float x, float y);

        /**
         * Zoom by the fingers' moves since the last zoom, if they moved
         */
        void pinchZoom();

        /**
         * A pinch's finger lifted: its last moves zoom, and the other finger does nothing more until it lifts
         */
        void pinchEnd();

        /**
         * Scroll the pan target, keeping the fractions for the next move
         * @return Whether it couldn't move at all (at the end of its content)
         */
        bool panBy(float dx, float dy);

        /**
         * The deepest div under a point that can scroll along that axis, the way a press would find it
         */
        Div *scrollTargetAt(float x, float y, bool horizontal);

        //int _mouseX{0};
        //int _mouseY{0};

        // endregion

        // region Drag and drop

        DragAndDropManager _drags{*this};

        /**
         * Gives the drag a move of the mouse or a pen; when it starts one, the tooltip and a finger's gesture end
         * @return Whether a drag takes the move, so that the divs don't
         */
        bool dragMove(float x, float y, InputMode device);

        // endregion

        // region Initialization

        void initSkia();
        void getSkiaSurface();
        void releaseSkia();

        /**
         * The Skia surface no longer matches the framebuffer (it was resized): the next frame makes a new one
         */
        bool _surfaceStale{true};

        // endregion

        // region Focus

        /**
         * The path the focus is moving to, while its events are emitted; null once a handler moved it elsewhere
         */
        const std::vector<Div *> *_focusTarget{nullptr};
        int                       _focusMoves{0}; // The requests running inside one another

        /**
         * Tell these divs, those that have the focus and aren't on the path it is moving to, that they lost it
         * @return Whether the move goes on: false once a handler asked for another
         */
        bool blurLeaving(const std::vector<Div *> &leaving);

        /**
         * Whether a div is on the path of the focus, or on the one it is moving to
         */
        bool focusGoesTo(const Div &div) const;

        /**
         * A div leaves its parent, maybe with the focus: it goes to the parent, or on to where it is moving
         */
        void releaseFocus(Div &removed);

        std::vector<Div *> _focusPath{};

        // A scroll or a display scale change can move the caret without a layout.
        bool                              _textInputAreaDirty{false};
        std::optional<std::array<int, 5>> _sentTextInputArea{};

        /**
         * Take the focus from a div hidden since, or out of a container disabled or hidden since. A div only
         * disabled itself keeps it.
         */
        void settleFocus();

        /**
         * The disabled or hidden div the focus path stopped at the parent of, if it did: Tab goes on from its place
         */
        std::weak_ptr<Div> _focusLost{};

        /**
         * A div that moves the window, while `when` answers true if it is set
         */
        struct DragArea {
            std::weak_ptr<Div>    div;
            std::function<bool()> when;
        };

        std::vector<DragArea> _dragAreas{};

        // endregion

        // region Events

        // endregion

        // Performances
        double fps{0.0f};

        /**
         * Window size, read through `windowWidth()`/`windowHeight()` (the system window's once opened):
         * the size the root is laid out at
         */
        int _windowWidth{0};
        int _windowHeight{0};

    private:
        /**
         * The divs a key goes to, deepest first: the focus path, up to an open popup that traps the focus, or the
         * window when nothing has the focus
         */
        std::vector<Div *> keyPath();

        /**
         * Emit a key signal up the focus path until a handler uses it (see `handleKeyPress`)
         */
        template<class... T>
        bool bubble(Signal<T...> Div::*signal, const T &...args);

        // Dont allow direct manipulation by others than the window itself
        using Div::add;
        using Div::remove;
        using Div::removeAll;

        // Performance
        std::chrono::time_point<std::chrono::high_resolution_clock> lastReport;
        int                                                         frames = 0;
    };
}

