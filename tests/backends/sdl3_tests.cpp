#include <atomic>
#include <chrono>
#include <memory>
#include <cstddef>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <unicode/unistr.h>
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_pen.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_version.h>
#include <SDL3/SDL_video.h>
#include "include/core/SkImageInfo.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/WindowScale.hpp>
#include <psychic-ui/applications/SDL3Application.hpp>
#include <psychic-ui/applications/SDL3SystemWindow.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/ScrollBar.hpp>
#include <psychic-ui/components/Scroller.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/components/TitleBar.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/themes/Theme.hpp>
#include <psychic-ui/themes/one-dark.hpp>
#include <psychic-ui/themes/one-light.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include "fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    /**
     * Touch devices the dummy driver doesn't have: SDL can't make them up, so the adapter is told
     * that touch device 1 is a touch screen and 2 a trackpad
     */
    constexpr SDL_TouchID touchScreen = 1;
    constexpr SDL_TouchID trackpad    = 2;

    const std::string      family       = "👨‍👩‍👧"; // Three people, two joiners: five code points
    constexpr unsigned int familyLength = 8;       // In UTF-16 units

    struct TouchAdapter : SDL3SystemWindow {
        using SDL3SystemWindow::SDL3SystemWindow;

        /**
         * The system's light or dark mode, made up: the dummy driver doesn't have one
         */
        std::optional<ColorScheme> scheme{};

        [[nodiscard]] ColorScheme colorScheme() const override {
            return scheme ? *scheme : SDL3SystemWindow::colorScheme();
        }

        /**
         * The display scale, made up: the dummy driver's is 1
         */
        std::optional<WindowScale> scale{};

        [[nodiscard]] WindowScale windowScale() const override {
            return scale ? *scale : SDL3SystemWindow::windowScale();
        }

        [[nodiscard]] SDL_TouchDeviceType touchDeviceType(SDL_TouchID touchID) const override {
            if (touchID == touchScreen) {
                return SDL_TOUCH_DEVICE_DIRECT;
            }
            if (touchID == trackpad) {
                return SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE;
            }
            return SDL_TOUCH_DEVICE_INVALID;
        }
    };

    /**
     * SDL on its dummy video driver: real SDL windows, no display, no GL. Events are made up and
     * handed to the adapter, as a host or the runner would.
     */
    struct SDL3Fixture {
        SDL_Window                        *sdlWindow{nullptr};
        std::shared_ptr<TestWindow>       window{std::make_shared<TestWindow>()};
        std::unique_ptr<TouchAdapter>     adapter{};
        sk_sp<SkSurface>                  surface{SkSurfaces::Raster(SkImageInfo::MakeN32Premul(800, 600))};

        explicit SDL3Fixture(SDL_WindowFlags flags = 0) {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
            REQUIRE(SDL_Init(SDL_INIT_VIDEO));
            sdlWindow = SDL_CreateWindow("Test", 800, 600, flags);
            REQUIRE(sdlWindow != nullptr);
            adapter = std::make_unique<TouchAdapter>(window, sdlWindow, nullptr);
        }

        SDL3Fixture(const SDL3Fixture &) = delete;
        SDL3Fixture &operator=(const SDL3Fixture &) = delete;
        SDL3Fixture(SDL3Fixture &&) = delete;
        SDL3Fixture &operator=(SDL3Fixture &&) = delete;

        ~SDL3Fixture() {
            adapter.reset();
            window.reset();
            SDL_DestroyWindow(sdlWindow);
            SDL_Quit();
        }

        void layout() {
            window->layout(surface->getCanvas());
        }

        [[nodiscard]] SDL_Event event(SDL_EventType type) const {
            SDL_Event sdlEvent{};
            sdlEvent.type = type;
            // windowID is at the same place in every event that has one
            sdlEvent.window.windowID = SDL_GetWindowID(sdlWindow);
            return sdlEvent;
        }

        /**
         * A finger event, at window coordinates, timed in milliseconds
         */
        [[nodiscard]] bool finger(SDL_EventType type, float x, float y, Uint64 milliseconds, SDL_TouchID device = touchScreen, SDL_FingerID id = 1) const {
            SDL_Event sdlEvent{};
            sdlEvent.type              = type;
            sdlEvent.tfinger.timestamp = milliseconds * 1'000'000;
            sdlEvent.tfinger.windowID  = SDL_GetWindowID(sdlWindow);
            sdlEvent.tfinger.touchID   = device;
            sdlEvent.tfinger.fingerID  = id;
            sdlEvent.tfinger.x         = x / 800.0f;
            sdlEvent.tfinger.y         = y / 600.0f;
            return adapter->handleEvent(sdlEvent);
        }

        /**
         * The mouse events SDL makes of a touch (or of a pen, or a real mouse's, by `which`)
         */
        void mouse(SDL_EventType type, float x, float y, SDL_MouseID which) const {
            auto sdlEvent = event(type);
            if (type == SDL_EVENT_MOUSE_MOTION) {
                sdlEvent.motion.which = which;
                sdlEvent.motion.x     = x;
                sdlEvent.motion.y     = y;
            } else {
                sdlEvent.button.which  = which;
                sdlEvent.button.button = SDL_BUTTON_LEFT;
                sdlEvent.button.down   = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                sdlEvent.button.x      = x;
                sdlEvent.button.y      = y;
            }
            adapter->handleEvent(sdlEvent);
        }

        /**
         * A text event, as SDL makes one for a character typed or an input method's whole commit
         */
        void type(const char *text) const {
            auto sdlEvent = event(SDL_EVENT_TEXT_INPUT);
            sdlEvent.text.text = text;
            adapter->handleEvent(sdlEvent);
        }

        [[nodiscard]] bool button(SDL_EventType type, float x, float y) const {
            auto sdlEvent = event(type);
            sdlEvent.button.button = SDL_BUTTON_LEFT;
            sdlEvent.button.down   = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            sdlEvent.button.x      = x;
            sdlEvent.button.y      = y;
            return adapter->handleEvent(sdlEvent);
        }
    };
}

TEST_CASE("SDL3: refusing a null window leaves the application running with no windows", "[backend][sdl3]") {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL3Application app;
    CHECK_THROWS_AS(app.open(nullptr), std::invalid_argument);
    CHECK(SDL_WasInit(SDL_INIT_VIDEO) == SDL_INIT_VIDEO);
    int count = -1;
    SDL_free(SDL_GetWindows(&count));
    CHECK(count == 0);
    app.run();
}

TEST_CASE("SDL3: refusing a null window leaves the host window usable", "[backend][sdl3]") {
    SDL3Fixture fixture;
    fixture.adapter.reset();
    CHECK_THROWS_AS(SDL3SystemWindow(nullptr, fixture.sdlWindow, nullptr), std::invalid_argument);
    CHECK(fixture.window->systemWindow() == nullptr);
    const SDL3SystemWindow adapter(fixture.window, fixture.sdlWindow, nullptr);
    CHECK(fixture.window->systemWindow() == &adapter);
    CHECK(adapter.getWidth() == 800);
}

TEST_CASE("SDL3: the adapter reads the SDL window", "[backend][sdl3]") {
    SDL3Fixture sdl;
    CHECK(sdl.window->systemWindow() == sdl.adapter.get());
    CHECK(sdl.window->windowWidth() == 800);
    CHECK(sdl.window->windowHeight() == 600);
    CHECK(sdl.adapter->getFramebufferWidth() == 800);
}

TEST_CASE("SDL3: every cursor has a system cursor of its own", "[backend][sdl3][drag]") {
    CHECK(SDL3SystemWindow::systemCursor(Cursor::Move) == SDL_SYSTEM_CURSOR_MOVE);
    CHECK(SDL3SystemWindow::systemCursor(Cursor::NotAllowed) == SDL_SYSTEM_CURSOR_NOT_ALLOWED);
    std::set<SDL_SystemCursor> systemCursors;
    for (std::size_t index = 0; index < cursorCount; ++index) {
        const SDL_SystemCursor systemCursor = SDL3SystemWindow::systemCursor(static_cast<Cursor>(index));
        CHECK(systemCursor < SDL_SYSTEM_CURSOR_COUNT);
        systemCursors.insert(systemCursor);
    }
    CHECK(systemCursors.size() == cursorCount);

    // The dummy driver has no system cursors to make: the adapter keeps none, and setting one changes nothing
    const SDL3Fixture sdl;
    for (std::size_t index = 0; index < cursorCount; ++index) {
        CAPTURE(index);
        CHECK(sdl.adapter->cursor(static_cast<Cursor>(index)) == nullptr);
        sdl.adapter->setCursor(static_cast<Cursor>(index));
    }
}

TEST_CASE("SDL3: the theme follows the system's light and dark mode", "[backend][sdl3][theme]") {
    SDL3Fixture sdl;
    auto &adapter = *sdl.adapter;
    auto &div     = sdl.window->appContainer().add<Div>().addClassName("probe");
    std::vector<ColorScheme> changes{};
    sdl.window->onColorSchemeChange([&](ColorScheme scheme) { changes.push_back(scheme); });

    const auto systemGoes = [&](ColorScheme scheme) {
        adapter.scheme = scheme;
        SDL_Event sdlEvent{};
        sdlEvent.type = SDL_EVENT_SYSTEM_THEME_CHANGED; // Names no window
        CHECK(sdl.adapter->handleEvent(sdlEvent));
        sdl.layout();
    };

    // The dummy driver doesn't say: dark
    sdl.layout();
    CHECK(sdl.window->followsSystemTheme());
    CHECK(sdl.window->theme().name == themes::pivotalDark.name);
    CHECK(div.computedStyle().color() == themes::pivotalDark.palette.text);

    systemGoes(ColorScheme::Light);
    CHECK(sdl.window->colorScheme() == ColorScheme::Light);
    CHECK(sdl.window->theme().name == themes::pivotalLight.name);
    CHECK(div.computedStyle().color() == themes::pivotalLight.palette.text); // Restyled live

    systemGoes(ColorScheme::Dark);
    CHECK(sdl.window->theme().name == themes::pivotalDark.name);

    systemGoes(ColorScheme::Unknown);
    CHECK(sdl.window->theme().name == themes::pivotalDark.name); // Dark when unknown
    CHECK(changes == std::vector{ColorScheme::Light, ColorScheme::Dark, ColorScheme::Unknown});

    // An explicit theme stops following
    sdl.window->theme(themes::oneLight);
    CHECK_FALSE(sdl.window->followsSystemTheme());
    systemGoes(ColorScheme::Dark);
    CHECK(sdl.window->theme().name == themes::oneLight.name);

    // Following again picks the system's at once, and a pair of themes replaces the set's
    sdl.window->followSystemTheme();
    CHECK(sdl.window->theme().name == themes::pivotalDark.name);
    sdl.window->followSystemTheme(themes::oneLight, themes::oneDark);
    CHECK(sdl.window->theme().name == themes::oneDark.name);
    systemGoes(ColorScheme::Light);
    CHECK(sdl.window->theme().name == themes::oneLight.name);
}

TEST_CASE("SDL3: a window opening on a light system starts light", "[backend][sdl3][theme]") {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window *sdlWindow = SDL_CreateWindow("Test", 800, 600, 0);
    auto       window     = std::make_shared<TestWindow>();
    CHECK(window->theme().name == themes::pivotalDark.name); // Before it opens, it doesn't know

    struct LightAdapter : SDL3SystemWindow {
        using SDL3SystemWindow::SDL3SystemWindow;
        [[nodiscard]] ColorScheme colorScheme() const override { return ColorScheme::Light; }
    };
    {
        LightAdapter adapter(window, sdlWindow, nullptr);
        window->open(&adapter); // As the base constructor did, through the adapter's override this time
        CHECK(window->theme().name == themes::pivotalLight.name);
    }
    window.reset();
    SDL_DestroyWindow(sdlWindow);
    SDL_Quit();
}

TEST_CASE("SDL3: events for another window are left alone", "[backend][sdl3]") {
    SDL3Fixture sdl;
    auto sdlEvent = sdl.event(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    sdlEvent.window.windowID += 1000;
    CHECK_FALSE(sdl.adapter->handleEvent(sdlEvent));
    CHECK(sdl.window->windowVisible());
}

TEST_CASE("SDL3: mouse events reach the div under the pointer", "[backend][sdl3]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();

    int downs  = 0;
    int clicks = 0;
    int downX  = -1;
    int downY  = -1;
    div.onMousePress([&](const MouseEvent &event) {
        ++downs;
        downX = static_cast<int>(event.x);
        downY = static_cast<int>(event.y);
        CHECK(event.button == MouseButton::LEFT);
    });
    div.onClick([&]() { ++clicks; });

    auto motion = sdl.event(SDL_EVENT_MOUSE_MOTION);
    motion.motion.x = 40.5f;
    motion.motion.y = 60.5f;
    CHECK(sdl.adapter->handleEvent(motion));
    CHECK(div.mouseOver());

    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, 40.5f, 60.5f));
    CHECK(downs == 1);
    // Float coordinates truncated, without the 2018 backends' (-1, -2) offset, in the div's coordinates
    int divX = 0;
    int divY = 0;
    div.localToGlobal(divX, divY);
    CHECK(downX == 40 - divX);
    CHECK(downY == 60 - divY);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, 40.5f, 60.5f));
    CHECK(clicks == 1);

    // Outside
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, 300.0f, 300.0f));
    CHECK(downs == 1);
}

TEST_CASE("SDL3: wheel events scroll at the pointer", "[backend][sdl3]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();

    double scrolledY = 0;
    div.onMouseScroll([&](const MouseEvent &event) { scrolledY = event.scrollY; });

    auto wheel = sdl.event(SDL_EVENT_MOUSE_WHEEL);
    wheel.wheel.mouse_x   = 50;
    wheel.wheel.mouse_y   = 50;
    wheel.wheel.y         = 2.0f;
    wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    sdl.adapter->handleEvent(wheel);
    CHECK(scrolledY == -2.0);
}

#if SDL_VERSION_ATLEAST(3, 4, 0)
TEST_CASE("SDL3: pinch events zoom around the pointer", "[backend][sdl3][zoom]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();

    std::vector<ZoomEvent> zooms{};
    div.onZoom([&](const ZoomEvent &event) { zooms.push_back(event); });

    auto motion = sdl.event(SDL_EVENT_MOUSE_MOTION);
    motion.motion.x = 40;
    motion.motion.y = 30;
    sdl.adapter->handleEvent(motion);

    auto pinch = [&](SDL_EventType type, float scale) {
        auto event           = sdl.event(type);
        event.pinch.scale    = scale;
        event.pinch.windowID = SDL_GetWindowID(sdl.sdlWindow);
        sdl.adapter->handleEvent(event);
    };
    pinch(SDL_EVENT_PINCH_BEGIN, 0.0f);
    #ifdef __APPLE__
    // macOS reports each update's change
    pinch(SDL_EVENT_PINCH_UPDATE, 1.2f);
    pinch(SDL_EVENT_PINCH_UPDATE, 1.1f);
    #else
    // Wayland and X11 report the scale since the gesture began
    pinch(SDL_EVENT_PINCH_UPDATE, 1.2f);
    pinch(SDL_EVENT_PINCH_UPDATE, 1.32f);
    #endif
    pinch(SDL_EVENT_PINCH_END, 0.0f);

    REQUIRE(zooms.size() == 2);
    CHECK(zooms[0].scale == Catch::Approx(1.2f));
    CHECK(zooms[1].scale == Catch::Approx(1.1f));
    CHECK(zooms[0].windowX == 40);
    CHECK(zooms[0].windowY == 30);
    int originX = 0;
    int originY = 0;
    div.localToGlobal(originX, originY);
    CHECK(zooms[0].x == static_cast<float>(40 - originX));
    CHECK(zooms[0].y == static_cast<float>(30 - originY));
    CHECK(zooms[0].source == InputMode::Pointer);
    CHECK(zooms[1].panX == 0);
    CHECK(zooms[1].panY == 0);
}

TEST_CASE("SDL3: after a scale change, a pinch zooms around a still mouse where it is", "[backend][sdl3][scale][zoom]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();

    std::vector<ZoomEvent> zooms{};
    div.onZoom([&](const ZoomEvent &event) { zooms.push_back(event); });

    auto pinch = [&](SDL_EventType type, float scale) {
        auto event           = sdl.event(type);
        event.pinch.scale    = scale;
        event.pinch.windowID = SDL_GetWindowID(sdl.sdlWindow);
        sdl.adapter->handleEvent(event);
    };
    sdl.mouse(SDL_EVENT_MOUSE_MOTION, 80.0f, 60.0f, 0);
    pinch(SDL_EVENT_PINCH_BEGIN, 0.0f);

    // As on X11, where window units are pixels: a pinch event has no position of its own
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    sdl.layout();
    pinch(SDL_EVENT_PINCH_UPDATE, 1.2f);
    REQUIRE(zooms.size() == 1);
    CHECK(zooms[0].windowX == 40);
    CHECK(zooms[0].windowY == 30);
    CHECK(zooms[0].panX == 0);
    CHECK(zooms[0].panY == 0);

    // The scale changing isn't the mouse moving; the mouse moving still pans
    sdl.adapter->scale = WindowScale{};
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    sdl.layout();
    sdl.mouse(SDL_EVENT_MOUSE_MOTION, 84.0f, 58.0f, 0);
    pinch(SDL_EVENT_PINCH_UPDATE, 1.3f);
    REQUIRE(zooms.size() == 2);
    CHECK(zooms[1].windowX == 84);
    CHECK(zooms[1].windowY == 58);
    CHECK(zooms[1].panX == 4);
    CHECK(zooms[1].panY == -2);
}

TEST_CASE("SDL3: a pinch that names no window goes to the one under the mouse", "[backend][sdl3][zoom]") {
    SDL3Fixture sdl;
    auto        pinch = sdl.event(SDL_EVENT_PINCH_UPDATE);
    pinch.pinch.scale    = 1.1f;
    pinch.pinch.windowID = SDL_GetWindowID(sdl.sdlWindow);
    CHECK(SDL3SystemWindow::eventWindow(pinch) == sdl.sdlWindow);

    // As macOS sends them: the window with the mouse focus (none under the dummy driver)
    pinch.pinch.windowID = 0;
    CHECK(SDL3SystemWindow::eventWindow(pinch) == SDL_GetMouseFocus());

    // Other events keep SDL's window
    auto motion = sdl.event(SDL_EVENT_MOUSE_MOTION);
    CHECK(SDL3SystemWindow::eventWindow(motion) == sdl.sdlWindow);
}
#endif

TEST_CASE("SDL3: keys and text reach the focused div", "[backend][sdl3]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    sdl.layout();
    sdl.window->requestFocus(&div);

    std::vector<Key>   downs{};
    int                repeats = 0;
    int                ups     = 0;
    Mod                lastMod{};
    icu::UnicodeString typed{};
    int                commits = 0;
    div.onKeyPress([&](Key key, Mod mod) { downs.push_back(key); lastMod = mod; });
    div.onKeyRepeat([&](Key, Mod) { ++repeats; });
    div.onKeyRelease([&](Key, Mod) { ++ups; });
    div.onType([&](const icu::UnicodeString &text) { typed += text; ++commits; });

    auto key = sdl.event(SDL_EVENT_KEY_DOWN);
    key.key.key = SDLK_A;
    key.key.mod = SDL_KMOD_LCTRL;
    sdl.adapter->handleEvent(key);
    key.key.repeat = true;
    sdl.adapter->handleEvent(key);
    auto keyUp = sdl.event(SDL_EVENT_KEY_UP);
    keyUp.key.key = SDLK_A;
    sdl.adapter->handleEvent(keyUp);

    REQUIRE(downs.size() == 1);
    CHECK(downs[0] == Key::A);
    CHECK(lastMod.ctrl);
    CHECK(repeats == 1);
    CHECK(ups == 1);

    // An input method commits several characters at once: they arrive together
    sdl.type("é日本");
    CHECK(commits == 1);
    CHECK(typed == icu::UnicodeString::fromUTF8("é日本"));

    // An event without text types nothing
    sdl.type("");
    sdl.type(nullptr);
    CHECK(commits == 1);
}

// UB-115: the adapter split each text event into code points, each an edit with its own `onChange`
TEST_CASE("UB-115: one SDL text event is one edit in every text field", "[backend][sdl3][text-input]") {
    SDL3Fixture              sdl;
    auto                     &content = sdl.window->appContainer();
    std::vector<std::string> changes{};

    // The caret is after the whole text by the time the field tells
    const auto check = [&](auto &field) {
        std::vector<unsigned int> carets{};
        field.onChange([&changes, &carets, &field](const std::string &text) {
            changes.push_back(text);
            carets.push_back(field.caret());
        });
        sdl.layout();
        sdl.window->requestFocus(&field);
        sdl.layout();

        sdl.type(family.c_str());
        CHECK(changes == std::vector{family});
        CHECK(carets == std::vector{familyLength});

        // Over a selection
        field.text("Hello world").selection(6, 11);
        sdl.type("日本語");
        CHECK(field.text() == "Hello 日本語");
        CHECK(changes == std::vector<std::string>{family, "Hello 日本語"});
        CHECK(carets == std::vector{familyLength, 9u});
        CHECK(field.selection() == std::pair{9u, 9u});

        // However long
        const std::string text(20'000, 'a');
        field.text("");
        sdl.type(text.c_str());
        REQUIRE(changes.size() == 3);
        CHECK(changes.back() == text);
        CHECK(carets.back() == 20'000);

        // An event without text doesn't erase the selection
        field.text("Hello world").selection(6, 11);
        sdl.type("");
        CHECK(field.text() == "Hello world");
        CHECK(field.selection() == std::pair{6u, 11u});
        CHECK(changes.size() == 3);
    };

    SECTION("TextInput") {
        check(content.add<TextInput>(""));
    }
    SECTION("TextArea") {
        check(content.add<TextArea>(""));
    }
    SECTION("SearchField") {
        check(content.add<SearchField>());
    }
}

TEST_CASE("UB-115: a NumberStepper tells its value once an SDL text event is set, not as it is typed", "[backend][sdl3][text-input]") {
    SDL3Fixture         sdl;
    std::vector<double> changes{};
    auto                &stepper = sdl.window->appContainer().add<NumberStepper>(5.0).range(0, 1000);
    stepper.onChange([&](const double value) { changes.push_back(value); });
    sdl.layout();
    sdl.window->requestFocus(&stepper);
    stepper.selection(0, 1);

    sdl.type("123");
    CHECK(stepper.text() == "123");
    CHECK(stepper.caret() == 3);
    CHECK(changes.empty());
    sdl.window->handleKeyPress(Key::ENTER, Mod{});
    CHECK(changes == std::vector{123.0});
}

TEST_CASE("UB-115: line returns in an SDL text event are kept on several lines, spaces on one", "[backend][sdl3][text-input]") {
    SDL3Fixture sdl;
    auto        &input = sdl.window->appContainer().add<TextInput>("");
    auto        &area  = sdl.window->appContainer().add<TextArea>("");
    sdl.layout();

    sdl.window->requestFocus(&input);
    sdl.type("a\r\nb\nc");
    CHECK(input.text() == "a b c"); // As pasted: "\r\n" is one line return

    sdl.window->requestFocus(&area);
    sdl.type("a\nb\nc");
    CHECK(area.text() == "a\nb\nc");
}

TEST_CASE("UB-115: an onChange that upper-cases gets a whole SDL text event", "[backend][sdl3][text-input]") {
    SDL3Fixture sdl;
    auto        &input = sdl.window->appContainer().add<TextInput>("ad");
    int         changes = 0;
    input.onChange([&](std::string text) {
        ++changes;
        for (char &character: text) {
            character = character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
        }
        input.text(text);
    });
    sdl.layout();
    sdl.window->requestFocus(&input);
    input.selection(1, 1);

    sdl.type("bc");
    CHECK(changes == 1);
    CHECK(input.text() == "ABCD");
    CHECK(input.caret() == 3);
    sdl.type("xy");
    CHECK(changes == 2);
    CHECK(input.text() == "ABCXYD");
    CHECK(input.caret() == 5);
}

TEST_CASE("UB-115: invalid UTF-8 in an SDL text event is replaced", "[backend][sdl3][text-input]") {
    SDL3Fixture sdl;
    auto        &input = sdl.window->appContainer().add<TextInput>("");
    int         changes = 0;
    input.onChange([&] { ++changes; });
    sdl.layout();
    sdl.window->requestFocus(&input);

    sdl.type("a\xFF" "b\xE6\x97"); // Never a byte of UTF-8, then a character cut short
    CHECK(changes == 1);
    CHECK(input.text() == "a\uFFFD" "b\uFFFD");
    CHECK(input.caret() == 4);
}

TEST_CASE("SDL3: the focused control works with Caps Lock and Num Lock on", "[backend][sdl3][keyboard]") {
    SDL3Fixture sdl;
    int         clicks = 0;
    int         keys   = 0;
    auto       &button = sdl.window->appContainer().add<Button>("Send").onClick([&] { ++clicks; });
    sdl.window->onKeyPress([&] { ++keys; });
    sdl.layout();
    sdl.window->requestFocus(&button, true);

    auto key    = sdl.event(SDL_EVENT_KEY_DOWN);
    key.key.key = SDLK_RETURN;
    key.key.mod = SDL_KMOD_CAPS | SDL_KMOD_NUM;
    sdl.adapter->handleEvent(key);
    CHECK(clicks == 1);
    CHECK(keys == 0);

    // The app's shortcut stays one
    key.key.mod = SDL_KMOD_CAPS | SDL_KMOD_NUM | SDL_KMOD_LCTRL;
    sdl.adapter->handleEvent(key);
    CHECK(clicks == 1);
    CHECK(keys == 1);
}

TEST_CASE("SDL3: resizing changes the size the window is laid out at", "[backend][sdl3]") {
    SDL3Fixture sdl;
    auto resized = sdl.event(SDL_EVENT_WINDOW_RESIZED);
    resized.window.data1 = 1024;
    resized.window.data2 = 768;
    sdl.adapter->handleEvent(resized);
    CHECK(sdl.window->windowWidth() == 1024);
    CHECK(sdl.window->windowHeight() == 768);

    auto pixels = sdl.event(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED);
    pixels.window.data1 = 2048;
    pixels.window.data2 = 1536;
    sdl.adapter->handleEvent(pixels);
    CHECK(sdl.window->windowWidth() == 1024);
    CHECK(sdl.adapter->getFramebufferWidth() == 2048);
    CHECK(sdl.adapter->getPixelRatio() == 2.0f);

    sdl.layout();
    CHECK(sdl.window->getWidth() == 1024);
}

TEST_CASE("SDL3: at Windows' 200 %, the window is laid out in logical units, painted at 2 pixels per unit", "[backend][sdl3][scale]") {
    // Window units are pixels (density 1) and the user's scale is in the display scale, as on Windows and X11
    SDL3Fixture sdl;
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    CHECK(sdl.window->windowWidth() == 400);
    CHECK(sdl.window->windowHeight() == 300);
    CHECK(sdl.adapter->getFramebufferWidth() == 800);
    CHECK(sdl.adapter->getPixelRatio() == 2.0f);
    sdl.layout();
    CHECK(sdl.window->getWidth() == 400);

    // Resized to 1600×1200 pixels
    auto resized = sdl.event(SDL_EVENT_WINDOW_RESIZED);
    resized.window.data1 = 1600;
    resized.window.data2 = 1200;
    sdl.adapter->handleEvent(resized);
    CHECK(sdl.window->windowWidth() == 800);
    CHECK(sdl.window->windowHeight() == 600);
    CHECK(sdl.adapter->getFramebufferWidth() == 1600);
    CHECK(sdl.adapter->getPixelRatio() == 2.0f);

    // Back on a 100 % display
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 1.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    CHECK(sdl.window->windowWidth() == 800);
    CHECK(sdl.adapter->getPixelRatio() == 1.0f);
}

TEST_CASE("SDL3: at Windows' 200 %, the mouse, the wheel and the pen are in logical units", "[backend][sdl3][scale]") {
    SDL3Fixture sdl;
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    int divX = 0;
    int divY = 0;
    div.localToGlobal(divX, divY);

    float pressX = -1;
    float pressY = -1;
    div.onMousePress([&](const MouseEvent &event) {
        pressX = event.x;
        pressY = event.y;
    });
    double scrolledY = 0;
    div.onMouseScroll([&](const MouseEvent &event) { scrolledY = event.scrollY; });

    // 81 × 121 pixels is 40.5 × 60.5 units, inside the 100 units square
    auto motion = sdl.event(SDL_EVENT_MOUSE_MOTION);
    motion.motion.x = 81.0f;
    motion.motion.y = 121.0f;
    sdl.adapter->handleEvent(motion);
    CHECK(div.mouseOver());
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, 81.0f, 121.0f));
    CHECK(pressX == Catch::Approx(40.5f - static_cast<float>(divX)));
    CHECK(pressY == Catch::Approx(60.5f - static_cast<float>(divY)));
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, 81.0f, 121.0f));

    // 300 pixels is 150 units, outside the square
    auto away = sdl.event(SDL_EVENT_MOUSE_MOTION);
    away.motion.x = 300.0f;
    away.motion.y = 300.0f;
    sdl.adapter->handleEvent(away);
    CHECK_FALSE(div.mouseOver());

    auto wheel = sdl.event(SDL_EVENT_MOUSE_WHEEL);
    wheel.wheel.mouse_x = 150; // 75 units: in the square
    wheel.wheel.mouse_y = 150;
    wheel.wheel.y       = 1.0f;
    sdl.adapter->handleEvent(wheel);
    CHECK(scrolledY == 1.0);

    // A pen's tip, mouse style
    pressX = -1;
    auto pen = sdl.event(SDL_EVENT_PEN_DOWN);
    pen.ptouch.x    = 40.0f;
    pen.ptouch.y    = 40.0f;
    pen.ptouch.down = true;
    sdl.adapter->handleEvent(pen);
    CHECK(pressX == Catch::Approx(20.0f - static_cast<float>(divX)));
}

TEST_CASE("SDL3: at Windows' 200 %, sizes asked for, hit tests and the text input area are in logical units", "[backend][sdl3][scale]") {
    SDL3Fixture sdl(SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE);
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));

    // A 320×240 window is 640×480 pixels
    sdl.adapter->setSize(320, 240);
    int width  = 0;
    int height = 0;
    SDL_GetWindowSize(sdl.sdlWindow, &width, &height);
    CHECK(width == 640);
    CHECK(height == 480);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    CHECK(sdl.window->windowWidth() == 320);

    // SDL asks the hit test in pixels: the right border is 4 units wide, 8 pixels
    CHECK(sdl.adapter->hitTest(639, 200) == SDL_HITTEST_RESIZE_RIGHT);
    CHECK(sdl.adapter->hitTest(633, 200) == SDL_HITTEST_RESIZE_RIGHT);
    CHECK(sdl.adapter->hitTest(600, 200) == SDL_HITTEST_NORMAL);

    // SDL takes the text input area in pixels
    sdl.adapter->setTextInputArea(10, 20, 30, 40, 5);
    SDL_Rect area{};
    int      cursor = -1;
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.x == 20);
    CHECK(area.y == 40);
    CHECK(area.w == 60);
    CHECK(area.h == 80);
    CHECK(cursor == 10);
}

TEST_CASE("SDL3: the text input area's caret is in window units, from the area's left edge", "[backend][sdl3][scale]") {
    SDL3Fixture sdl;
    SDL_Rect    area{};
    int         cursor = -1;

    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 1.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    sdl.adapter->setTextInputArea(10, 20, 30, 40, 5);
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.x == 10);
    CHECK(cursor == 5);

    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    sdl.adapter->setTextInputArea(10, 20, 30, 40, 5);
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.x == 20);
    CHECK(cursor == 10);

    // At 150 %, the left edge (16.5) rounds up: the caret (at 24) is 7 from it, not 5 * 1.5 rounded
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 1.5f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    sdl.adapter->setTextInputArea(11, 20, 30, 40, 5);
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.x == 17);
    CHECK(area.x + cursor == 24);
}

TEST_CASE("UB-126: SDL gets the focused caret after a scale change or resize without an edit", "[backend][sdl3][scale]") {
    SDL3Fixture sdl;
    auto &input = sdl.window->appContainer().alignItems(Align::End).add<TextInput>("Hello").width(200);
    sdl.layout();
    sdl.window->requestFocus(&input);
    input.selection(3, 3);
    sdl.layout();

    SDL_Rect before{};
    int      cursor = 0;
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &before, &cursor));
    REQUIRE(cursor > 0);
    REQUIRE(before.x > 400);

    int scale = 2;
    int shift = 0;
    sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 2.0f);
    SECTION("the logical size stays the same") {
        REQUIRE(SDL_SetWindowSize(sdl.sdlWindow, 1600, 1200));
        sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    }
    SECTION("the new scale arrives with a resize, also at the same logical size") {
        auto resize = sdl.event(SDL_EVENT_WINDOW_RESIZED);
        resize.window.data1 = 1600;
        resize.window.data2 = 1200;
        sdl.adapter->handleEvent(resize);
    }
    SECTION("the logical width halves and the field moves with the right edge") {
        sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
        shift = 400;
    }
    SECTION("only the window size changes") {
        scale = 1;
        shift = 200;
        sdl.adapter->scale = WindowScale::fromDisplay(1.0f, 1.0f);
        auto resize = sdl.event(SDL_EVENT_WINDOW_RESIZED);
        resize.window.data1 = 600;
        resize.window.data2 = 600;
        sdl.adapter->handleEvent(resize);
    }
    sdl.layout();
    REQUIRE(sdl.window->windowWidth() == 800 - shift);
    SDL_Rect after{};
    int      offset = 0;
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &after, &offset));
    CHECK(after.x == scale * (before.x - shift));
    CHECK(after.y == scale * before.y);
    CHECK(after.w == scale * before.w);
    CHECK(after.h == scale * before.h);
    CHECK(offset == scale * cursor);
}

TEST_CASE("SDL3: on macOS and Wayland, the scale is the density's and window units are logical", "[backend][sdl3][scale]") {
    SDL3Fixture sdl;
    sdl.adapter->scale = WindowScale::fromDisplay(2.0f, 2.0f);
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED));
    CHECK(sdl.window->windowWidth() == 800);
    sdl.adapter->setSize(640, 480);
    int width = 0;
    SDL_GetWindowSize(sdl.sdlWindow, &width, nullptr);
    CHECK(width == 640);
    CHECK(sdl.adapter->hitTest(400, 300) == SDL_HITTEST_NORMAL);
}

TEST_CASE("SDL3: dropped files arrive together", "[backend][sdl3]") {
    SDL3Fixture sdl;
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_DROP_BEGIN));
    for (const char *file : {"/tmp/a.txt", "/tmp/b.png"}) {
        auto drop = sdl.event(SDL_EVENT_DROP_FILE);
        drop.drop.data = file;
        sdl.adapter->handleEvent(drop);
        CHECK(sdl.window->dropped.empty());
    }
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_DROP_COMPLETE));
    CHECK(sdl.window->dropped == std::vector<std::string>{"/tmp/a.txt", "/tmp/b.png"});
}

TEST_CASE("SDL3: a close request closes a window that agrees", "[backend][sdl3]") {
    SDL3Fixture sdl;
    sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_CLOSE_REQUESTED));
    CHECK_FALSE(sdl.window->windowVisible());
    CHECK_FALSE(sdl.adapter->render());
}

TEST_CASE("SDL3: hit testing", "[backend][sdl3][drag]") {
    SDL3Fixture sdl(SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE);
    auto &titleBar = sdl.window->appContainer().add<TitleBar>();
    sdl.layout();

    // The title bar's empty part moves the window, its buttons don't
    CHECK(sdl.adapter->hitTest(700, titleBar.getHeight() / 2) == SDL_HITTEST_DRAGGABLE);
    const Button &close = titleBar.controls().closeButton();
    int closeX = 0;
    int closeY = 0;
    close.localToGlobal(closeX, closeY, close.getWidth() / 2, close.getHeight() / 2);
    CHECK(sdl.adapter->hitTest(closeX, closeY) == SDL_HITTEST_NORMAL);
    CHECK(sdl.adapter->hitTest(400, 300) == SDL_HITTEST_NORMAL);

    // An undecorated resizable window resizes from its edges
    CHECK(sdl.adapter->hitTest(0, 0) == SDL_HITTEST_RESIZE_TOPLEFT);
    CHECK(sdl.adapter->hitTest(799, 300) == SDL_HITTEST_RESIZE_RIGHT);
    CHECK(sdl.adapter->hitTest(400, 599) == SDL_HITTEST_RESIZE_BOTTOM);

    // The dummy driver has no hit testing (X11 and Wayland do): the window moves itself, which only
    // Wayland forbids
    CHECK_FALSE(sdl.adapter->installHitTest());
    CHECK(sdl.window->supportsDrag());
}

TEST_CASE("SDL3: the clipboard", "[backend][sdl3][clipboard]") {
    const SDL3Fixture sdl;
    sdl.window->setClipboardText("from Psychic UI ✓");
    CHECK(sdl.window->clipboardText() == "from Psychic UI ✓");
    CHECK(SDL_HasClipboardText());
}

namespace {
    bool moveTo(SDL3Fixture &sdl, float x, float y) {
        auto motion = sdl.event(SDL_EVENT_MOUSE_MOTION);
        motion.motion.x = x;
        motion.motion.y = y;
        return sdl.adapter->handleEvent(motion);
    }

    /**
     * Where a skin's point is in the window
     */
    SkPoint inWindow(const Div &skin, float x, float y) {
        int windowX = 0;
        int windowY = 0;
        skin.localToGlobal(windowX, windowY, static_cast<int>(x), static_cast<int>(y));
        return SkPoint::Make(static_cast<float>(windowX), static_cast<float>(windowY));
    }

    /**
     * A range drawn as a dial: its values go down its height, whatever the mouse's x
     */
    class DialSkin : public RangeSkin {
    public:
        void setValue(float /*value*/) override {}

        float valueAt(int /*x*/, int y) const override {
            return static_cast<float>(y) / static_cast<float>(_height);
        }
    };
}

TEST_CASE("SDL3: dragging a range follows the mouse, through its skin's geometry", "[backend][sdl3][drag]") {
    SDL3Fixture sdl;
    auto &range = sdl.window->appContainer().add<Range<float>>();
    sdl.layout();
    auto skin = range.skin();
    REQUIRE(skin);
    // The default slider's values are along its `.track` part, its first child
    const Div  &track  = *skin->children().front();
    REQUIRE(track.classNames().contains("track"));
    const auto  trackX = static_cast<float>(track.x());
    const auto  width  = static_cast<float>(track.getWidth());
    REQUIRE(width > 100.0f);
    const SkPoint quarter = inWindow(*skin, trackX + (width * 0.25f), 10.0f);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, quarter.x(), quarter.y()));
    CHECK(range.value() == Catch::Approx(0.25f).margin(0.01f));
    CHECK(range.active());

    // Dragging, even off the range, keeps following the mouse
    const SkPoint threeQuarters = inWindow(*skin, trackX + (width * 0.75f), 300.0f);
    moveTo(sdl, threeQuarters.x(), threeQuarters.y());
    CHECK(range.value() == Catch::Approx(0.75f).margin(0.01f));
    moveTo(sdl, quarter.x() - 500.0f, quarter.y());
    CHECK(range.value() == 0.0f); // Clamped

    // Released, it stops
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, quarter.x() - 500.0f, quarter.y()));
    moveTo(sdl, threeQuarters.x(), threeQuarters.y());
    CHECK(range.value() == 0.0f);

    // A skin with another geometry: the range asks it where values are
    range.skin(std::make_shared<DialSkin>()).height(100.0f);
    sdl.layout();
    const SkPoint middle = inWindow(*range.skin(), 10.0f, 50.0f);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, middle.x(), middle.y()));
    CHECK(range.value() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, middle.x(), middle.y()));

    // Disabled, it doesn't move
    range.enabled(false);
    sdl.layout();
    const SkPoint low = inWindow(*range.skin(), 10.0f, 90.0f);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, low.x(), low.y()));
    CHECK(range.value() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, low.x(), low.y()));
}

TEST_CASE("SDL3: dragging a scroll bar's thumb scrolls its viewport", "[backend][sdl3][drag]") {
    SDL3Fixture sdl;
    auto content = std::make_shared<Div>();
    content->size(100, 1000).shrink(0);
    auto &scroller = sdl.window->appContainer().add<Scroller>(content);
    scroller.size(200, 200);
    sdl.layout();
    sdl.layout(); // The thumb is sized from the first layout

    const ScrollBar *scrollBar = nullptr;
    for (const auto &child: scroller.children()) {
        for (const auto &grandChild: child->children()) { // Beside the viewport, in a row
            auto bar = std::dynamic_pointer_cast<ScrollBar>(grandChild);
            if (bar && bar->scrollDirection() == ScrollDirection::Vertical) {
                scrollBar = bar.get();
            }
        }
    }
    REQUIRE(scrollBar);
    auto skin = scrollBar->skin();
    REQUIRE(skin);
    const SkRect track = skin->trackRect();
    const SkRect thumb = skin->thumbRect();
    REQUIRE(thumb.height() < track.height());
    REQUIRE(scroller.viewport()->scrollY() == 0);

    // A press on the track, below the thumb, doesn't drag
    const SkPoint below = inWindow(*skin, thumb.centerX(), thumb.bottom() + 20.0f);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, below.x(), below.y()));
    moveTo(sdl, below.x(), below.y() + 50.0f);
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, below.x(), below.y() + 50.0f));
    CHECK(scroller.viewport()->scrollY() == 0);

    // Pressed in its middle, the thumb follows the mouse: halfway down its free length is halfway down the content
    const SkPoint grab = inWindow(*skin, thumb.centerX(), thumb.centerY());
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_DOWN, grab.x(), grab.y()));
    const float free          = track.height() - thumb.height();
    const int   contentScroll = scroller.viewport()->contentHeight() - scroller.viewport()->getHeight();
    REQUIRE(contentScroll > 0);
    moveTo(sdl, grab.x() + 300.0f, grab.y() + (free / 2.0f)); // Off the bar sideways too
    CHECK(scroller.viewport()->scrollY() == Catch::Approx(-contentScroll / 2.0).margin((contentScroll / free) + 1.0));
    moveTo(sdl, grab.x(), grab.y() + (10 * free)); // Past the end
    CHECK(scroller.viewport()->scrollY() == -contentScroll);

    // Released, it stops
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, grab.x(), grab.y() + (10 * free)));
    moveTo(sdl, grab.x(), grab.y());
    CHECK(scroller.viewport()->scrollY() == -contentScroll);
}

TEST_CASE("SDL3: a tap on a touch screen clicks once, without SDL's mouse events", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    int presses = 0;
    int clicks  = 0;
    div.onMousePress([&]() { ++presses; });
    div.onClick([&]() { ++clicks; });

    // What SDL sends for a tap: the finger, and the mouse events it makes of it
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 40.0f, 40.0f, 1000));
    sdl.mouse(SDL_EVENT_MOUSE_MOTION, 40.0f, 40.0f, SDL_TOUCH_MOUSEID);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 40.0f, 40.0f, SDL_TOUCH_MOUSEID);
    CHECK(sdl.window->inputMode() == InputMode::Touch);
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 40.0f, 40.0f, 1080));
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_UP, 40.0f, 40.0f, SDL_TOUCH_MOUSEID);

    CHECK(presses == 1);
    CHECK(clicks == 1);
    CHECK(sdl.window->inputMode() == InputMode::Touch); // SDL's mouse events don't switch back

    // A real mouse does
    sdl.mouse(SDL_EVENT_MOUSE_MOTION, 300.0f, 300.0f, 1);
    CHECK(sdl.window->inputMode() == InputMode::Pointer);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 40.0f, 40.0f, 1);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_UP, 40.0f, 40.0f, 1);
    CHECK(clicks == 2);
}

TEST_CASE("SDL3: a trackpad's fingers don't switch to touch", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    int presses = 0;
    div.onMousePress([&]() { ++presses; });

    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 40.0f, 40.0f, 1000, trackpad));
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 40.0f, 40.0f, 1080, trackpad));
    CHECK(sdl.window->inputMode() == InputMode::Pointer);
    CHECK(presses == 0); // The mouse it moves does the clicking

    // Nor do two of them pinch: the trackpad's own pinch events do
    std::vector<ZoomEvent> zooms{};
    sdl.window->onZoom([&](const ZoomEvent &event) { zooms.push_back(event); });
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 20.0f, 20.0f, 2000, trackpad, 1));
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 60.0f, 20.0f, 2010, trackpad, 2));
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 90.0f, 20.0f, 2020, trackpad, 2));
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 20.0f, 20.0f, 2030, trackpad, 1));
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 90.0f, 20.0f, 2030, trackpad, 2));
    CHECK(zooms.empty());
    CHECK(sdl.window->inputMode() == InputMode::Pointer);
}

TEST_CASE("SDL3: a second finger on a touch screen pinches", "[backend][sdl3][touch][zoom]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(300.0f).height(300.0f);
    sdl.layout();
    int                    presses  = 0;
    int                    releases = 0;
    int                    clicks   = 0;
    std::vector<ZoomEvent> zooms{};
    div.onMousePress([&]() { ++presses; });
    div.onMouseRelease([&]() { ++releases; });
    div.onClick([&]() { ++clicks; });
    div.onZoom([&](const ZoomEvent &event) { zooms.push_back(event); });

    // A drag, which the second finger ends without a click
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 100.0f, 50.0f, 1000));
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 120.0f, 50.0f, 1010));
    CHECK(presses == 1);
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 220.0f, 50.0f, 1020, touchScreen, 2));
    CHECK(releases == 1);
    CHECK(zooms.empty());

    // Spread apart, twice as far, then lifted
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 70.0f, 50.0f, 1030));
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 270.0f, 50.0f, 1030, touchScreen, 2));
    sdl.window->updateGestures(std::chrono::milliseconds(1035));
    REQUIRE(zooms.size() == 1);
    CHECK(zooms[0].scale == Catch::Approx(2.0f));
    CHECK(zooms[0].windowX == Catch::Approx(170.0f));
    CHECK(zooms[0].source == InputMode::Touch);
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 270.0f, 50.0f, 1040, touchScreen, 2));
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 70.0f, 50.0f, 1050));
    CHECK(zooms.size() == 1);
    CHECK(presses == 1);
    CHECK(clicks == 0);
}

TEST_CASE("SDL3: touch drags and long presses", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    std::vector<MouseButton> presses{};
    int                      moves = 0;
    div.onMousePress([&](const MouseEvent &event) { presses.push_back(event.button); });
    sdl.window->onMouseMove([&]() { ++moves; });

    // Past the slop, a drag
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 20.0f, 20.0f, 1000));
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 24.0f, 20.0f, 1010));
    CHECK(presses.empty());
    CHECK(sdl.finger(SDL_EVENT_FINGER_MOTION, 60.0f, 20.0f, 1020));
    CHECK(presses == std::vector{MouseButton::LEFT});
    CHECK(moves > 0);
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, 60.0f, 20.0f, 1040));

    // Held, a right button press, timed by SDL's timestamps
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, 20.0f, 20.0f, 2000));
    sdl.window->updateGestures(std::chrono::milliseconds(2400));
    CHECK(presses.size() == 1);
    sdl.window->updateGestures(std::chrono::milliseconds(2500));
    CHECK(presses == std::vector{MouseButton::LEFT, MouseButton::RIGHT});
    CHECK(sdl.finger(SDL_EVENT_FINGER_CANCELED, 20.0f, 20.0f, 2600));
    CHECK(presses.size() == 2);
}

TEST_CASE("SDL3: a lost pen press doesn't swallow the next tip down", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    int presses = 0;
    int clicks = 0;
    auto &div = sdl.window->appContainer().add<Div>().size(100, 100);
    div.onMousePress([&] { ++presses; }).onClick([&] { ++clicks; });
    sdl.layout();
    auto tip = sdl.event(SDL_EVENT_PEN_DOWN);
    tip.ptouch.x    = 40.0f;
    tip.ptouch.y    = 40.0f;
    tip.ptouch.down = true;
    sdl.adapter->handleEvent(tip);
    REQUIRE(div.pressed());

    SECTION("focus lost") {
        sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_FOCUS_LOST));
        sdl.adapter->handleEvent(sdl.event(SDL_EVENT_WINDOW_FOCUS_GAINED));
    }
    SECTION("hidden") {
        sdl.window->setWindowVisible(false);
        sdl.window->setWindowVisible(true);
    }

    CHECK_FALSE(div.pressed());
    CHECK(clicks == 0);
    sdl.adapter->handleEvent(tip);
    CHECK(presses == 2);
    CHECK(div.pressed());
    tip.type        = SDL_EVENT_PEN_UP;
    tip.ptouch.down = false;
    sdl.adapter->handleEvent(tip);
    CHECK(clicks == 1);
}

TEST_CASE("SDL3: a pen works like a mouse, in pen mode", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    std::vector<MouseButton> presses{};
    int                      clicks = 0;
    div.onMousePress([&](const MouseEvent &event) { presses.push_back(event.button); });
    div.onClick([&]() { ++clicks; });

    auto motion = sdl.event(SDL_EVENT_PEN_MOTION);
    motion.pmotion.windowID = SDL_GetWindowID(sdl.sdlWindow);
    motion.pmotion.x        = 40.0f;
    motion.pmotion.y        = 40.0f;
    sdl.adapter->handleEvent(motion);
    CHECK(sdl.window->inputMode() == InputMode::Pen);
    CHECK(div.mouseOver());

    auto tip = sdl.event(SDL_EVENT_PEN_DOWN);
    tip.ptouch.windowID = SDL_GetWindowID(sdl.sdlWindow);
    tip.ptouch.x        = 40.0f;
    tip.ptouch.y        = 40.0f;
    tip.ptouch.down     = true;
    sdl.adapter->handleEvent(tip);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 40.0f, 40.0f, SDL_PEN_MOUSEID); // SDL's copy, ignored
    tip.type        = SDL_EVENT_PEN_UP;
    tip.ptouch.down = false;
    sdl.adapter->handleEvent(tip);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_UP, 40.0f, 40.0f, SDL_PEN_MOUSEID);
    CHECK(presses == std::vector{MouseButton::LEFT});
    CHECK(clicks == 1);

    // The barrel button is the right button
    auto barrel = sdl.event(SDL_EVENT_PEN_BUTTON_DOWN);
    barrel.pbutton.windowID = SDL_GetWindowID(sdl.sdlWindow);
    barrel.pbutton.button   = 1;
    barrel.pbutton.down     = true;
    barrel.pbutton.x        = 40.0f;
    barrel.pbutton.y        = 40.0f;
    sdl.adapter->handleEvent(barrel);
    CHECK(presses == std::vector{MouseButton::LEFT, MouseButton::RIGHT});
    CHECK(sdl.window->inputMode() == InputMode::Pen);
    barrel.type         = SDL_EVENT_PEN_BUTTON_UP;
    barrel.pbutton.down = false;
    sdl.adapter->handleEvent(barrel);
    CHECK(clicks == 1); // Only the tip clicks
}

TEST_CASE("SDL3: a focused text field tells SDL where its caret is, by mouse or by touch", "[backend][sdl3][touch]") {
    SDL3Fixture sdl;
    auto &input = sdl.window->appContainer().add<TextInput>("Hello");
    input.width(200.0f);
    sdl.layout();
    int left = 0;
    int top  = 0;
    input.localToGlobal(left, top);
    const auto  x = static_cast<float>(left + 100);
    const float y = static_cast<float>(top) + (static_cast<float>(input.getHeight()) / 2.0f);

    // With a mouse, for an input method's candidates
    sdl.mouse(SDL_EVENT_MOUSE_MOTION, x, y, 1);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y, 1);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_UP, x, y, 1);
    SDL_Rect area{};
    int      cursor = -1;
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.w > 0);
    CHECK(area.y >= top);

    // Blurred, then focused again by a tap, for the on-screen keyboard
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 700.0f, 500.0f, 1);
    sdl.mouse(SDL_EVENT_MOUSE_BUTTON_UP, 700.0f, 500.0f, 1);
    SDL_SetTextInputArea(sdl.sdlWindow, nullptr, 0);
    CHECK(sdl.finger(SDL_EVENT_FINGER_DOWN, x, y, 1000));
    CHECK(sdl.finger(SDL_EVENT_FINGER_UP, x, y, 1050));
    REQUIRE(SDL_GetTextInputArea(sdl.sdlWindow, &area, &cursor));
    CHECK(area.w > 0);
    CHECK(area.h > 0);
    CHECK(area.x >= left);
    CHECK(area.y >= top);
    CHECK(area.y + area.h <= top + input.getHeight());
    CHECK(cursor > 0); // After "Hello"
}

TEST_CASE("SDL3: mouse events say what made them, with SDL's click count and the modifiers", "[backend][sdl3][mouse]") {
    SDL3Fixture sdl;
    auto &div = sdl.window->appContainer().add<Div>();
    div.width(100.0f).height(100.0f);
    sdl.layout();
    std::vector<MouseEvent> presses{};
    std::vector<MouseEvent> scrolls{};
    div.onMousePress([&](const MouseEvent &event) { presses.push_back(event); });
    div.onMouseScroll([&](const MouseEvent &event) { scrolls.push_back(event); });

    // SDL counts the clicks itself
    auto press = sdl.event(SDL_EVENT_MOUSE_BUTTON_DOWN);
    press.button.button = SDL_BUTTON_LEFT;
    press.button.down   = true;
    press.button.clicks = 2;
    press.button.x      = 40.5f;
    press.button.y      = 20.0f;
    sdl.adapter->handleEvent(press);
    REQUIRE(presses.size() == 1);
    CHECK(presses[0].clickCount == 2);
    CHECK(presses[0].source == InputMode::Pointer);
    CHECK(presses[0].windowX == 40.5f); // Not rounded
    CHECK(sdl.button(SDL_EVENT_MOUSE_BUTTON_UP, 40.5f, 20.0f));

    // The wheel, with the keyboard's modifiers
    SDL_SetModState(SDL_KMOD_LSHIFT);
    auto wheel = sdl.event(SDL_EVENT_MOUSE_WHEEL);
    wheel.wheel.mouse_x = 50;
    wheel.wheel.mouse_y = 50;
    wheel.wheel.y       = 1.0f;
    sdl.adapter->handleEvent(wheel);
    SDL_SetModState(SDL_KMOD_NONE);
    REQUIRE(scrolls.size() == 1);
    CHECK(scrolls[0].modifiers.shift);
    CHECK(scrolls[0].scrollY == 1.0);

    // A pen's tip
    auto tip = sdl.event(SDL_EVENT_PEN_DOWN);
    tip.ptouch.windowID = SDL_GetWindowID(sdl.sdlWindow);
    tip.ptouch.x        = 30.0f;
    tip.ptouch.y        = 30.0f;
    tip.ptouch.down     = true;
    sdl.adapter->handleEvent(tip);
    REQUIRE(presses.size() == 2);
    CHECK(presses[1].source == InputMode::Pen);
    CHECK(presses[1].button == MouseButton::LEFT);
    CHECK(presses[1].clickCount == 1); // Counted by the window
    tip.type        = SDL_EVENT_PEN_UP;
    tip.ptouch.down = false;
    sdl.adapter->handleEvent(tip);
}

TEST_CASE("SDL3: a frame asked for wakes a loop waiting for events, once until the next frame", "[backend][sdl3][frames]") {
    SDL3Fixture sdl;
    sdl.layout();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    CHECK_FALSE(sdl.window->needsFrame());

    sdl.window->requestFrame();
    sdl.window->requestFrame(); // Already asked: no second event
    SDL_Event event{};
    REQUIRE(SDL_WaitEventTimeout(&event, 100));
    CHECK(event.type == SDL3SystemWindow::wakeEventType());
    sdl.adapter->handleEvent(event); // Nothing for the adapter to do
    CHECK_FALSE(SDL_PollEvent(&event));
    CHECK(sdl.window->needsFrame());
    CHECK(sdl.window->untilNextFrame(sdl.adapter->gestureTime()) == std::chrono::nanoseconds::zero());

    // The frame draws it; the next request wakes again
    sdl.layout();
    CHECK_FALSE(sdl.window->needsFrame());
    CHECK(sdl.window->untilNextFrame(sdl.adapter->gestureTime()) == std::nullopt);
    sdl.window->requestFrame();
    CHECK(SDL_PollEvent(&event));
    CHECK(event.type == SDL3SystemWindow::wakeEventType());
}

TEST_CASE("SDL3: a post from another thread wakes a loop waiting for events", "[backend][sdl3][frames][post]") {
    SDL3Fixture sdl;
    sdl.layout();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

    std::thread([&] { sdl.window->post([] {}); }).join();
    SDL_Event event{};
    REQUIRE(SDL_WaitEventTimeout(&event, 1000));
    CHECK(event.type == SDL3SystemWindow::wakeEventType());
    CHECK(event.user.windowID == SDL_GetWindowID(sdl.sdlWindow));
    CHECK(event.user.timestamp != 0);
}

TEST_CASE("SDL3: waking doesn't run the host's event watches on the posting thread", "[backend][sdl3][frames][post]") {
    SDL3Fixture sdl;
    sdl.layout();

    // SDL calls them on the thread that pushes, holding a lock that the UI thread holds while it draws from one
    int        watched = 0;
    const auto watch   = [](void *count, SDL_Event *event) {
        if (event->type == SDL3SystemWindow::wakeEventType()) {
            ++*static_cast<int *>(count);
        }
        return true;
    };
    REQUIRE(SDL_AddEventWatch(watch, &watched));
    std::thread([&] { sdl.window->post([] {}); }).join();
    SDL_RemoveEventWatch(watch, &watched);
    CHECK(watched == 0);
    CHECK(SDL_HasEvent(SDL3SystemWindow::wakeEventType()));
}

TEST_CASE("SDL3: threads post while the system window is opened and destroyed", "[backend][sdl3][frames][post]") {
    SDL3Fixture sdl;
    sdl.adapter.reset();

    int                      ran = 0; // On this thread
    std::atomic<int>         posted{0};
    std::atomic<bool>        stop{false};
    std::vector<std::thread> threads{};
    threads.reserve(4);
    for (int thread = 0; thread < 4; ++thread) {
        threads.emplace_back([&] {
            while (!stop) {
                sdl.window->post([&ran] { ++ran; });
                ++posted;
                sdl.window->requestFrame();
                std::this_thread::yield();
            }
        });
    }
    while (posted == 0) {
        std::this_thread::yield();
    }
    for (int round = 0; round < 1000; ++round) {
        const SDL3SystemWindow adapter(sdl.window, sdl.sdlWindow, nullptr);
        for (int frame = 0; frame < 5; ++frame) {
            sdl.window->runPosted();
            sdl.window->updateStylesAndLayout(); // The next request wakes again
        }
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    }
    stop = true;
    for (auto &thread: threads) {
        thread.join();
    }
    sdl.window->runPosted();
    CHECK(ran == posted);
}
