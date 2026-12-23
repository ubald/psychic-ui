#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <unicode/unistr.h>
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_version.h>
#include <SDL3/SDL_video.h>
#include "SDL3SystemWindow.hpp"
#include "../Window.hpp"
#include "../SystemWindow.hpp"
#include "../WindowScale.hpp"
#include "../psychic-ui.hpp"
#include "../style/Values.hpp"
#include "../themes/Theme.hpp"

namespace psychic_ui {

    SDL3SystemWindow::SDL3SystemWindow(std::shared_ptr<Window> window, SDL_Window *sdlWindow, SDL_GLContext glContext) :
        SystemWindow(std::move(window)),
        _sdlWindow(sdlWindow),
        _glContext(glContext) {

        if (!_sdlWindow) {
            throw std::invalid_argument("SDL3SystemWindow needs an SDL window");
        }

        // What `wake` needs, which other threads may call as soon as the window is open
        _windowID = SDL_GetWindowID(_sdlWindow);
        wakeEventType();

        // The host may draw with this context too
        _sharesContext = true;

        SDL_GetWindowPosition(_sdlWindow, &_x, &_y);
        readSize(readWindowScale(_sdlWindow));

        const SDL_WindowFlags flags = SDL_GetWindowFlags(_sdlWindow);
        _minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
        _maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
        _focused   = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;

        if (_glContext && SDL_GL_MakeCurrent(_sdlWindow, _glContext)) {
            readFramebufferFormat();
        }

        for (std::size_t index = 0; index < _cursors.size(); ++index) {
            _cursors.at(index) = SDL_CreateSystemCursor(systemCursor(static_cast<Cursor>(index)));
        }

        _window->open(this);
    }

    SDL3SystemWindow::~SDL3SystemWindow() {
        if (_glContext) {
            SDL_GL_MakeCurrent(_sdlWindow, _glContext);
        }
        detach();

        for (auto &cursor : _cursors) {
            if (cursor) {
                SDL_DestroyCursor(cursor);
            }
        }
    }

    SDL_Window *SDL3SystemWindow::sdlWindow() const {
        return _sdlWindow;
    }

    WindowScale SDL3SystemWindow::readWindowScale(SDL_Window *sdlWindow) {
        return WindowScale::fromDisplay(SDL_GetWindowPixelDensity(sdlWindow), SDL_GetWindowDisplayScale(sdlWindow));
    }

    WindowScale SDL3SystemWindow::windowScale() const {
        return readWindowScale(_sdlWindow);
    }

    void SDL3SystemWindow::readSize(const WindowScale scale) {
        _scale     = scale;
        int width  = 0;
        int height = 0;
        SDL_GetWindowSize(_sdlWindow, &width, &height);
        _width  = _scale.toLogical(width);
        _height = _scale.toLogical(height);
        if (!SDL_GetWindowSizeInPixels(_sdlWindow, &_fbWidth, &_fbHeight)) {
            _fbWidth  = width;
            _fbHeight = height;
        }
    }

    bool SDL3SystemWindow::render() {
        if (!_window->windowVisible()) {
            return false;
        }

        if (_glContext) {
            SDL_GL_MakeCurrent(_sdlWindow, _glContext);
        }

        _window->drawAll();

        return true;
    }

    SystemWindow::GLProc SDL3SystemWindow::glProcAddress(const char *name) const {
        return SDL_GL_GetProcAddress(name);
    }

    // region Window operations

    // SDL3 applies most of these asynchronously: the state is updated from the events that confirm them

    void SDL3SystemWindow::setSize(int width, int height) {
        SDL_SetWindowSize(_sdlWindow, _scale.toWindow(width), _scale.toWindow(height));
    }

    void SDL3SystemWindow::setPosition(int x, int y) {
        SDL_SetWindowPosition(_sdlWindow, x, y);
    }

    void SDL3SystemWindow::setTitle(const std::string &title) {
        SDL_SetWindowTitle(_sdlWindow, title.c_str());
    }

    void SDL3SystemWindow::setFullscreen(bool fullscreen) {
        SDL_SetWindowFullscreen(_sdlWindow, fullscreen);
    }

    bool SDL3SystemWindow::getMinimized() const {
        return _minimized;
    }

    void SDL3SystemWindow::setMinimized(bool minimized) {
        if (minimized) {
            SDL_MinimizeWindow(_sdlWindow);
        } else {
            SDL_RestoreWindow(_sdlWindow);
        }
    }

    bool SDL3SystemWindow::getMaximized() const {
        return _maximized;
    }

    void SDL3SystemWindow::setMaximized(bool maximized) {
        if (maximized) {
            SDL_MaximizeWindow(_sdlWindow);
        } else {
            SDL_RestoreWindow(_sdlWindow);
        }
    }

    void SDL3SystemWindow::setVisible(bool visible) {
        if (visible) {
            SDL_ShowWindow(_sdlWindow);
        } else {
            SDL_HideWindow(_sdlWindow);
        }
    }

    void SDL3SystemWindow::setCursor(Cursor cursor) {
        if (SDL_Cursor *sdlCursor = this->cursor(cursor)) {
            SDL_SetCursor(sdlCursor);
        }
    }

    SDL_Cursor *SDL3SystemWindow::cursor(Cursor cursor) const {
        const auto index = static_cast<std::size_t>(cursor);
        return index < _cursors.size() ? _cursors.at(index) : nullptr;
    }

    SDL_SystemCursor SDL3SystemWindow::systemCursor(Cursor cursor) {
        switch (cursor) {
            case Cursor::Arrow:
                return SDL_SYSTEM_CURSOR_DEFAULT;
            case Cursor::IBeam:
                return SDL_SYSTEM_CURSOR_TEXT;
            case Cursor::Crosshair:
                return SDL_SYSTEM_CURSOR_CROSSHAIR;
            case Cursor::Hand:
                return SDL_SYSTEM_CURSOR_POINTER;
            case Cursor::HResize:
                return SDL_SYSTEM_CURSOR_EW_RESIZE;
            case Cursor::VResize:
                return SDL_SYSTEM_CURSOR_NS_RESIZE;
            case Cursor::Move:
                return SDL_SYSTEM_CURSOR_MOVE;
            case Cursor::NotAllowed:
                return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
        }
        return SDL_SYSTEM_CURSOR_DEFAULT;
    }

    void SDL3SystemWindow::startDrag() {
        // Moves the window from the global mouse position, which the window's own moves don't affect
        float mouseX = 0;
        float mouseY = 0;
        SDL_GetGlobalMouseState(&mouseX, &mouseY);
        int x = 0;
        int y = 0;
        SDL_GetWindowPosition(_sdlWindow, &x, &y);
        _dragOffsetX = mouseX - static_cast<float>(x);
        _dragOffsetY = mouseY - static_cast<float>(y);
        _dragging    = true;
    }

    void SDL3SystemWindow::stopDrag() {
        _dragging = false;
    }

    bool SDL3SystemWindow::supportsDrag() const {
        // Without a hit test, `startDrag` places the window itself, which Wayland doesn't allow
        const char *driver = SDL_GetCurrentVideoDriver();
        return _hitTestInstalled || !driver || std::strcmp(driver, "wayland") != 0;
    }

    bool SDL3SystemWindow::installHitTest() {
        _hitTestInstalled = SDL_SetWindowHitTest(
            _sdlWindow,
            [](SDL_Window * /*window*/, const SDL_Point *point, void *data) {
                return static_cast<SDL3SystemWindow *>(data)->hitTest(point->x, point->y);
            },
            this
        );
        return _hitTestInstalled;
    }

    SDL_HitTestResult SDL3SystemWindow::hitTest(const int windowX, const int windowY) {
        const int x = _scale.toLogical(windowX);
        const int y = _scale.toLogical(windowY);

        // An undecorated window has no borders to resize it by but these
        const SDL_WindowFlags flags = SDL_GetWindowFlags(_sdlWindow);
        if ((flags & SDL_WINDOW_BORDERLESS) && (flags & SDL_WINDOW_RESIZABLE)
            && !(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN))) {
            constexpr int border = 4;
            const bool left   = x < border;
            const bool right  = x >= _width - border;
            const bool top    = y < border;
            const bool bottom = y >= _height - border;
            if (top && left) { return SDL_HITTEST_RESIZE_TOPLEFT; }
            if (top && right) { return SDL_HITTEST_RESIZE_TOPRIGHT; }
            if (bottom && left) { return SDL_HITTEST_RESIZE_BOTTOMLEFT; }
            if (bottom && right) { return SDL_HITTEST_RESIZE_BOTTOMRIGHT; }
            if (top) { return SDL_HITTEST_RESIZE_TOP; }
            if (bottom) { return SDL_HITTEST_RESIZE_BOTTOM; }
            if (left) { return SDL_HITTEST_RESIZE_LEFT; }
            if (right) { return SDL_HITTEST_RESIZE_RIGHT; }
        }

        return _window->isDragArea(x, y) ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    }

    std::string SDL3SystemWindow::getClipboardText() const {
        char *text = SDL_GetClipboardText();
        std::string result = text ? text : "";
        SDL_free(text);
        return result;
    }

    void SDL3SystemWindow::setClipboardText(const std::string &text) {
        SDL_SetClipboardText(text.c_str());
    }

    void SDL3SystemWindow::startTextInput() {
        SDL_StartTextInput(_sdlWindow);
    }

    void SDL3SystemWindow::stopTextInput() {
        SDL_StopTextInput(_sdlWindow);
    }

    void SDL3SystemWindow::setTextInputArea(const int x, const int y, const int width, const int height, const int cursor) {
        const SDL_Rect rect{_scale.toWindow(x), _scale.toWindow(y), _scale.toWindow(width), _scale.toWindow(height)};
        // From the area's rounded left edge, so that the caret itself is to the nearest unit
        SDL_SetTextInputArea(_sdlWindow, &rect, _scale.toWindow(x + cursor) - rect.x);
    }

    std::chrono::nanoseconds SDL3SystemWindow::gestureTime() const {
        return std::chrono::nanoseconds{SDL_GetTicksNS()};
    }

    Uint32 SDL3SystemWindow::wakeEventType() {
        static const Uint32 type = SDL_RegisterEvents(1);
        return type;
    }

    SDL_Window *SDL3SystemWindow::eventWindow(const SDL_Event &event) {
        #if SDL_VERSION_ATLEAST(3, 4, 0)
        if (event.type >= SDL_EVENT_PINCH_BEGIN && event.type <= SDL_EVENT_PINCH_END && event.pinch.windowID == 0) {
            return SDL_GetMouseFocus();
        }
        #endif
        return SDL_GetWindowFromEvent(&event);
    }

    void SDL3SystemWindow::wake() {
        SDL_Event event{};
        event.type           = wakeEventType();
        event.user.timestamp = SDL_GetTicksNS();
        event.user.windowID  = _windowID;
        // Not SDL_PushEvent, which runs the host's event watches on this thread, under a lock that the UI thread holds
        // while it draws from one (a live resize): it could wait for us there while we wait for it here
        SDL_PeepEvents(&event, 1, SDL_ADDEVENT, 0, 0);
    }

    // endregion

    // region Events

    namespace {
        MouseButton mapButton(Uint8 button) {
            switch (button) {
                case SDL_BUTTON_LEFT: return MouseButton::LEFT;
                case SDL_BUTTON_MIDDLE: return MouseButton::MIDDLE;
                case SDL_BUTTON_RIGHT: return MouseButton::RIGHT;
                default: return MouseButton::NONE;
            }
        }

        /**
         * A pen's barrel buttons: the first one is the right button, the second the middle one
         */
        MouseButton mapPenButton(Uint8 button) {
            switch (button) {
                case 1: return MouseButton::RIGHT;
                case 2: return MouseButton::MIDDLE;
                default: return MouseButton::NONE;
            }
        }

        /**
         * Where a mouse event came from: SDL makes mouse events of touches and pens too, which we make our own
         */
        bool fromMouse(const SDL_MouseID which) {
            return which != SDL_TOUCH_MOUSEID && which != SDL_PEN_MOUSEID;
        }
    }

    SDL_TouchDeviceType SDL3SystemWindow::touchDeviceType(const SDL_TouchID touchID) const {
        return SDL_GetTouchDeviceType(touchID);
    }

    #if SDL_VERSION_ATLEAST(3, 4, 0)
    void SDL3SystemWindow::handlePinch(const SDL_PinchFingerEvent &pinch) {
        if (pinch.type != SDL_EVENT_PINCH_UPDATE) {
            // Begun or ended: the next update starts from here
            _pinchScale = 1.0f;
            _pinchX     = _mouseX;
            _pinchY     = _mouseY;
            return;
        }
        #ifdef __APPLE__
        // Each update's change
        const float scale = pinch.scale;
        #else
        // The scale since the gesture began (Wayland, X11)
        const float scale = _pinchScale > 0 ? pinch.scale / _pinchScale : 1.0f;
        _pinchScale       = pinch.scale;
        #endif
        const float panX = _scale.toLogical(_mouseX - _pinchX);
        const float panY = _scale.toLogical(_mouseY - _pinchY);
        _pinchX          = _mouseX;
        _pinchY          = _mouseY;
        if (scale > 0) {
            // Around the mouse
            _window->handleZoom({
                .x = _scale.toLogical(_mouseX), .y = _scale.toLogical(_mouseY), .scale = scale, .panX = panX, .panY = panY,
                .source = InputMode::Pointer, .modifiers = mapMods(SDL_GetModState())
            });
        }
    }
    #endif

    void SDL3SystemWindow::handleFingerEvent(const SDL_TouchFingerEvent &finger) {
        // Trackpads move the mouse too, a pen's touches come as pen events and the mouse's (SDL's hint) as mouse events
        if (finger.touchID == SDL_PEN_TOUCHID || finger.touchID == SDL_MOUSE_TOUCHID
            || touchDeviceType(finger.touchID) != SDL_TOUCH_DEVICE_DIRECT) {
            return;
        }

        const auto  time = std::chrono::nanoseconds{finger.timestamp};
        const float x    = finger.x * static_cast<float>(_width);
        const float y    = finger.y * static_cast<float>(_height);

        // The window follows the fingers by their ids
        switch (finger.type) {
            case SDL_EVENT_FINGER_DOWN:
                _window->handleTouchPress(x, y, time, finger.fingerID);
                break;
            case SDL_EVENT_FINGER_MOTION:
                _window->handleTouchMove(x, y, time, finger.fingerID);
                break;
            case SDL_EVENT_FINGER_UP:
                _window->handleTouchRelease(x, y, time, finger.fingerID);
                break;
            case SDL_EVENT_FINGER_CANCELED:
                _window->handleTouchCancel(time, finger.fingerID);
                break;
            default:
                break;
        }
    }

    void SDL3SystemWindow::handlePenButton(const MouseButton button, const bool down, const float x, const float y) {
        _window->handleInputModeChange(InputMode::Pen);
        const auto bit = static_cast<unsigned>(button);
        if (button == MouseButton::NONE || ((_penButtons & bit) != 0) == down) {
            return;
        }
        _penButtons = down ? (_penButtons | bit) : (_penButtons & ~bit);
        _mouseX     = x;
        _mouseY     = y;
        _window->handleMouseButtonChange({
            .x = _scale.toLogical(_mouseX), .y = _scale.toLogical(_mouseY), .button = button, .down = down,
            .modifiers = mapMods(SDL_GetModState()), .source = InputMode::Pen
        });
    }

    ColorScheme SDL3SystemWindow::colorScheme() const {
        switch (SDL_GetSystemTheme()) {
            case SDL_SYSTEM_THEME_LIGHT:
                return ColorScheme::Light;
            case SDL_SYSTEM_THEME_DARK:
                return ColorScheme::Dark;
            default:
                return ColorScheme::Unknown;
        }
    }

    bool SDL3SystemWindow::handleEvent(const SDL_Event &event) {
        if (event.type == SDL_EVENT_SYSTEM_THEME_CHANGED) {
            // For every window: it names none
            _window->handleColorSchemeChange(colorScheme());
            return true;
        }

        if (eventWindow(event) != _sdlWindow) {
            return false;
        }

        switch (event.type) {
            case SDL_EVENT_WINDOW_MOVED:
                _x = event.window.data1;
                _y = event.window.data2;
                _window->windowMoved(_x, _y);
                break;

            case SDL_EVENT_WINDOW_RESIZED: {
                _scale  = windowScale();
                _width  = _scale.toLogical(event.window.data1);
                _height = _scale.toLogical(event.window.data2);
                // SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED follows when the pixel size changed too
                const float density = SDL_GetWindowPixelDensity(_sdlWindow);
                _fbWidth  = static_cast<int>(std::lround(static_cast<float>(event.window.data1) * (density > 0 ? density : 1.0f)));
                _fbHeight = static_cast<int>(std::lround(static_cast<float>(event.window.data2) * (density > 0 ? density : 1.0f)));
                _window->windowResized(_width, _height);
                break;
            }

            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                // Moved to a display of another scale, or the user changed it: laid out again at the new scale
                readSize(windowScale());
                _window->windowResized(_width, _height);
                break;

            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                _fbWidth  = event.window.data1;
                _fbHeight = event.window.data2;
                _window->windowResized(_width, _height);
                break;

            case SDL_EVENT_WINDOW_MINIMIZED:
                _minimized = true;
                _window->windowMinimized();
                break;

            case SDL_EVENT_WINDOW_MAXIMIZED:
                _maximized = true;
                break;

            case SDL_EVENT_WINDOW_RESTORED:
                _minimized = false;
                _maximized = false;
                _window->windowRestored();
                break;

            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                _focused = true;
                _window->windowActivated();
                break;

            case SDL_EVENT_WINDOW_FOCUS_LOST:
                _focused = false;
                _window->windowDeactivated();
                break;

            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (_window->windowShouldClose()) {
                    _window->close();
                }
                break;

            case SDL_EVENT_KEY_DOWN:
                if (event.key.repeat) {
                    _window->handleKeyRepeat(mapKey(event.key.key), mapMods(event.key.mod));
                } else {
                    _window->handleKeyPress(mapKey(event.key.key), mapMods(event.key.mod));
                }
                break;

            case SDL_EVENT_KEY_UP:
                _window->handleKeyRelease(mapKey(event.key.key), mapMods(event.key.mod));
                break;

            case SDL_EVENT_TEXT_INPUT: {
                // One code point at a time, like typed characters, even when an input method commits several
                const icu::UnicodeString text = icu::UnicodeString::fromUTF8(event.text.text);
                for (int32_t i = 0; i < text.length(); i = text.moveIndex32(i, 1)) {
                    _window->handleType(icu::UnicodeString(text.char32At(i)));
                }
                break;
            }

            case SDL_EVENT_MOUSE_MOTION:
                if (!fromMouse(event.motion.which)) {
                    break; // Made of a touch or a pen, which we follow ourselves
                }
                // A real mouse moved: back to the pointer density
                _window->handleInputModeChange(InputMode::Pointer);
                _mouseX = event.motion.x;
                _mouseY = event.motion.y;

                if (_dragging) {
                    float mouseX = 0;
                    float mouseY = 0;
                    SDL_GetGlobalMouseState(&mouseX, &mouseY);
                    SDL_SetWindowPosition(
                        _sdlWindow,
                        static_cast<int>(mouseX - _dragOffsetX),
                        static_cast<int>(mouseY - _dragOffsetY)
                    );
                }

                _window->handleMouseMove({
                    .x = _scale.toLogical(_mouseX), .y = _scale.toLogical(_mouseY), .modifiers = mapMods(SDL_GetModState())
                }, false);
                break;

            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                const MouseButton button = mapButton(event.button.button);
                if (button == MouseButton::NONE || !fromMouse(event.button.which)) {
                    break;
                }
                _window->handleInputModeChange(InputMode::Pointer);
                const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                _mouseX = event.button.x;
                _mouseY = event.button.y;
                // SDL counts the clicks with the system's double click time and distance
                _window->handleMouseButtonChange({
                    .x = _scale.toLogical(_mouseX), .y = _scale.toLogical(_mouseY), .button = button, .down = down,
                    .modifiers = mapMods(SDL_GetModState()), .clickCount = event.button.clicks
                });
                break;
            }

            case SDL_EVENT_DROP_BEGIN:
                _droppedFiles.clear();
                break;

            case SDL_EVENT_DROP_FILE:
                if (event.drop.data) {
                    _droppedFiles.emplace_back(event.drop.data);
                }
                break;

            case SDL_EVENT_DROP_COMPLETE:
                if (!_droppedFiles.empty()) {
                    _window->dropEvent(_droppedFiles);
                    _droppedFiles.clear();
                }
                break;

            case SDL_EVENT_MOUSE_WHEEL: {
                if (event.wheel.which == SDL_TOUCH_MOUSEID) {
                    break;
                }
                const float direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                _window->handleMouseScroll({
                    .x = _scale.toLogical(event.wheel.mouse_x), .y = _scale.toLogical(event.wheel.mouse_y), .modifiers = mapMods(SDL_GetModState()),
                    .scrollX = event.wheel.x * direction, .scrollY = event.wheel.y * direction
                });
                break;
            }

            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED:
                handleFingerEvent(event.tfinger);
                break;

            #if SDL_VERSION_ATLEAST(3, 4, 0)
            case SDL_EVENT_PINCH_BEGIN:
            case SDL_EVENT_PINCH_UPDATE:
            case SDL_EVENT_PINCH_END:
                handlePinch(event.pinch);
                break;
            #endif

            // A pen works like a mouse, its tip being the left button, but reports the pen mode
            case SDL_EVENT_PEN_PROXIMITY_IN:
            case SDL_EVENT_PEN_PROXIMITY_OUT:
            case SDL_EVENT_PEN_AXIS:
                _window->handleInputModeChange(InputMode::Pen);
                break;

            case SDL_EVENT_PEN_DOWN:
            case SDL_EVENT_PEN_UP:
                handlePenButton(MouseButton::LEFT, event.ptouch.down, event.ptouch.x, event.ptouch.y);
                break;

            case SDL_EVENT_PEN_BUTTON_DOWN:
            case SDL_EVENT_PEN_BUTTON_UP:
                handlePenButton(
                    mapPenButton(event.pbutton.button),
                    event.pbutton.down, event.pbutton.x, event.pbutton.y
                );
                break;

            case SDL_EVENT_PEN_MOTION:
                _window->handleInputModeChange(InputMode::Pen);
                _mouseX = event.pmotion.x;
                _mouseY = event.pmotion.y;
                _window->handleMouseMove({
                    .x = _scale.toLogical(_mouseX), .y = _scale.toLogical(_mouseY), .modifiers = mapMods(SDL_GetModState()),
                    .source = InputMode::Pen
                }, false);
                break;

            default:
                break;
        }

        return true;
    }

    // endregion

    // region Mapping

    Mod SDL3SystemWindow::mapMods(SDL_Keymod mods) {
        Mod mod{};
        mod.shift = (mods & SDL_KMOD_SHIFT) != 0;
        mod.ctrl  = (mods & SDL_KMOD_CTRL) != 0;
        mod.alt   = (mods & SDL_KMOD_ALT) != 0;
        mod.super = (mods & SDL_KMOD_GUI) != 0;
        return mod;
    }

    Key SDL3SystemWindow::mapKey(SDL_Keycode keycode) {
        switch (keycode) {
            case SDLK_SPACE: return Key::SPACE;
            case SDLK_APOSTROPHE: return Key::APOSTROPHE;
            case SDLK_COMMA: return Key::COMMA;
            case SDLK_MINUS: return Key::MINUS;
            case SDLK_PERIOD: return Key::PERIOD;
            case SDLK_SLASH: return Key::SLASH;
            case SDLK_0: return Key::ZERO;
            case SDLK_1: return Key::ONE;
            case SDLK_2: return Key::TWO;
            case SDLK_3: return Key::THREE;
            case SDLK_4: return Key::FOUR;
            case SDLK_5: return Key::FIVE;
            case SDLK_6: return Key::SIX;
            case SDLK_7: return Key::SEVEN;
            case SDLK_8: return Key::EIGHT;
            case SDLK_9: return Key::NINE;
            case SDLK_SEMICOLON: return Key::SEMICOLON;
            case SDLK_EQUALS: return Key::EQUAL;
            case SDLK_A: return Key::A;
            case SDLK_B: return Key::B;
            case SDLK_C: return Key::C;
            case SDLK_D: return Key::D;
            case SDLK_E: return Key::E;
            case SDLK_F: return Key::F;
            case SDLK_G: return Key::G;
            case SDLK_H: return Key::H;
            case SDLK_I: return Key::I;
            case SDLK_J: return Key::J;
            case SDLK_K: return Key::K;
            case SDLK_L: return Key::L;
            case SDLK_M: return Key::M;
            case SDLK_N: return Key::N;
            case SDLK_O: return Key::O;
            case SDLK_P: return Key::P;
            case SDLK_Q: return Key::Q;
            case SDLK_R: return Key::R;
            case SDLK_S: return Key::S;
            case SDLK_T: return Key::T;
            case SDLK_U: return Key::U;
            case SDLK_V: return Key::V;
            case SDLK_W: return Key::W;
            case SDLK_X: return Key::X;
            case SDLK_Y: return Key::Y;
            case SDLK_Z: return Key::Z;
            case SDLK_LEFTBRACKET: return Key::LEFT_BRACKET;
            case SDLK_BACKSLASH: return Key::BACKSLASH;
            case SDLK_RIGHTBRACKET: return Key::RIGHT_BRACKET;
            case SDLK_GRAVE: return Key::GRAVE_ACCENT;
            case SDLK_ESCAPE: return Key::ESCAPE;
            case SDLK_RETURN: return Key::ENTER;
            case SDLK_TAB: return Key::TAB;
            case SDLK_BACKSPACE: return Key::BACKSPACE;
            case SDLK_INSERT: return Key::INSERT;
            case SDLK_DELETE: return Key::DELETE;
            case SDLK_RIGHT: return Key::RIGHT;
            case SDLK_LEFT: return Key::LEFT;
            case SDLK_DOWN: return Key::DOWN;
            case SDLK_UP: return Key::UP;
            case SDLK_PAGEUP: return Key::PAGE_UP;
            case SDLK_PAGEDOWN: return Key::PAGE_DOWN;
            case SDLK_HOME: return Key::HOME;
            case SDLK_END: return Key::END;
            case SDLK_CAPSLOCK: return Key::CAPS_LOCK;
            case SDLK_SCROLLLOCK: return Key::SCROLL_LOCK;
            case SDLK_NUMLOCKCLEAR: return Key::NUM_LOCK;
            case SDLK_PRINTSCREEN: return Key::PRINT_SCREEN;
            case SDLK_PAUSE: return Key::PAUSE;
            case SDLK_F1: return Key::F1;
            case SDLK_F2: return Key::F2;
            case SDLK_F3: return Key::F3;
            case SDLK_F4: return Key::F4;
            case SDLK_F5: return Key::F5;
            case SDLK_F6: return Key::F6;
            case SDLK_F7: return Key::F7;
            case SDLK_F8: return Key::F8;
            case SDLK_F9: return Key::F9;
            case SDLK_F10: return Key::F10;
            case SDLK_F11: return Key::F11;
            case SDLK_F12: return Key::F12;
            case SDLK_F13: return Key::F13;
            case SDLK_F14: return Key::F14;
            case SDLK_F15: return Key::F15;
            case SDLK_F16: return Key::F16;
            case SDLK_F17: return Key::F17;
            case SDLK_F18: return Key::F18;
            case SDLK_F19: return Key::F19;
            case SDLK_F20: return Key::F20;
            case SDLK_F21: return Key::F21;
            case SDLK_F22: return Key::F22;
            case SDLK_F23: return Key::F23;
            case SDLK_F24: return Key::F24;
            case SDLK_KP_0: return Key::KP_0;
            case SDLK_KP_1: return Key::KP_1;
            case SDLK_KP_2: return Key::KP_2;
            case SDLK_KP_3: return Key::KP_3;
            case SDLK_KP_4: return Key::KP_4;
            case SDLK_KP_5: return Key::KP_5;
            case SDLK_KP_6: return Key::KP_6;
            case SDLK_KP_7: return Key::KP_7;
            case SDLK_KP_8: return Key::KP_8;
            case SDLK_KP_9: return Key::KP_9;
            case SDLK_KP_DECIMAL: return Key::KP_DECIMAL;
            case SDLK_KP_DIVIDE: return Key::KP_DIVIDE;
            case SDLK_KP_MULTIPLY: return Key::KP_MULTIPLY;
            case SDLK_KP_MINUS: return Key::KP_SUBTRACT;
            case SDLK_KP_PLUS: return Key::KP_ADD;
            case SDLK_KP_ENTER: return Key::KP_ENTER;
            case SDLK_KP_EQUALS: return Key::KP_EQUAL;
            case SDLK_LSHIFT: return Key::LEFT_SHIFT;
            case SDLK_LCTRL: return Key::LEFT_CONTROL;
            case SDLK_LALT: return Key::LEFT_ALT;
            case SDLK_LGUI: return Key::LEFT_SUPER;
            case SDLK_RSHIFT: return Key::RIGHT_SHIFT;
            case SDLK_RCTRL: return Key::RIGHT_CONTROL;
            case SDLK_RALT: return Key::RIGHT_ALT;
            case SDLK_RGUI: return Key::RIGHT_SUPER;
            case SDLK_MENU:
            case SDLK_APPLICATION: return Key::MENU;
            default: return Key::UNKNOWN;
        }
    }

    // endregion
}
