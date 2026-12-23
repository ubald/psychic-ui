// A key bubbles up the focus path until a handler uses it, up to the window (review-2026-11.md, C1)
#include <chrono>
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/MenuButton.hpp> // IWYU pragma: keep: a MenuButton passed as a Div
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/Splitter.hpp>
#include <psychic-ui/components/SplitterDivider.hpp> // NOLINT(misc-include-cleaner): complete, to convert to a Div *
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

TEST_CASE("C1: a key a focused Button doesn't use reaches the app's shortcut", "[keyboard][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &app       = window->appContainer();
    int              shortcuts = 0;
    app.onKeyPress([&](Key key, Mod mod) {
        if (key == Key::S && mod.ctrl) {
            ++shortcuts;
        }
    });
    auto &button = app.add<Button>("Save");
    sys.layout();
    window->requestFocus(&button);
    window->handleKeyPress(Key::S, Mod{.ctrl = true});
    CHECK(shortcuts == 1);
}

TEST_CASE("C1: a key a focused list row doesn't use reaches the app's shortcut", "[keyboard][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    int              shortcuts = 0;
    window->appContainer().onKeyPress([&](Key key, Mod) {
        if (key == Key::DELETE) {
            ++shortcuts;
        }
    });
    auto &list = window->appContainer().add<List>();
    auto &row  = list.row("One");
    sys.layout();
    window->requestFocus(&row, true);
    window->handleKeyPress(Key::DELETE, Mod{});
    CHECK(shortcuts == 1);
}

namespace {
    /**
     * A window counting the keys that reach its own handler, as an app's shortcuts would
     */
    struct Shortcuts {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        int                         keys{0};
        int                         typed{0};

        Shortcuts() {
            window->onKeyPress([this] { ++keys; });
            window->onType([this] { ++typed; });
        }
    };
}

TEST_CASE("A key reaches the window's handler with nothing focused", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->focusedDiv() == nullptr);
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key bubbles up the focus path until a handler uses it", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &panel = shortcuts.window->appContainer().add<Div>();
    auto     &inner = panel.add<Div>();
    int       panelKeys = 0;
    int       innerKeys = 0;
    panel.onKeyPress([&](Key key, Mod) {
        ++panelKeys;
        return key == Key::P;
    });
    inner.onKeyPress([&] { ++innerKeys; }); // Returns nothing: doesn't use it
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&inner);

    CHECK(shortcuts.window->handleKeyPress(Key::P, Mod{}));
    CHECK(innerKeys == 1);
    CHECK(panelKeys == 1);
    CHECK(shortcuts.keys == 0);

    shortcuts.window->handleKeyPress(Key::Q, Mod{});
    CHECK(innerKeys == 2);
    CHECK(panelKeys == 2);
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key a focused Button uses doesn't reach the window", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    int       clicks = 0;
    auto     &button = shortcuts.window->appContainer().add<Button>("Play");
    button.onClick([&] { ++clicks; });
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&button, true);
    shortcuts.window->handleKeyPress(Key::SPACE, Mod{});
    CHECK(clicks == 1);
    CHECK(shortcuts.keys == 0);
}

TEST_CASE("A focused Range keeps the keys it moves by and lets the shortcuts through", "[keyboard][focus][range]") {
    Shortcuts shortcuts{};
    auto     &range = shortcuts.window->appContainer().add<Range<float>>(0.0f, 1.0f, 0.5f, nullptr);
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&range, true);

    // The arrows, Home and End, bare, held or with Shift
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.window->handleKeyRepeat(Key::UP, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    shortcuts.window->handleKeyPress(Key::DOWN, Mod{});
    shortcuts.window->handleKeyPress(Key::END, Mod{});
    CHECK(range.value() == 1.0f);
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    CHECK(range.value() == 0.0f);
    CHECK(shortcuts.keys == 0);

    // Keys it has no use for, and the arrows with Ctrl or Alt, which don't move it
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::F5, Mod{});
    CHECK(shortcuts.keys == 4);
    CHECK(range.value() == 0.0f);

    // Disabled, it keeps none
    range.enabled(false);
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.keys == 5);
    CHECK(range.value() == 0.0f);
}

TEST_CASE("A focused Splitter divider keeps the arrows it moves by and lets the rest through", "[keyboard][focus][splitter]") {
    Shortcuts shortcuts{};
    auto     &splitter = shortcuts.window->appContainer().add<Splitter>();
    splitter.width(600).height(400).defaultPosition(200);
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&splitter.divider(), true);

    // The arrows along it, pressed, held or with Shift
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.window->handleKeyRepeat(Key::RIGHT, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    CHECK(splitter.position() == 200 + (2 * Splitter::keyStep) - (Splitter::shiftSteps * Splitter::keyStep));
    CHECK(shortcuts.keys == 0);

    // The arrows across it, the arrows with Ctrl or Alt, and keys it has no use for
    const float position = splitter.position();
    shortcuts.window->handleKeyPress(Key::UP, Mod{});
    CHECK_FALSE(shortcuts.window->handleKeyRepeat(Key::DOWN, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 5);
    CHECK(splitter.position() == position);
}

TEST_CASE("A text field keeps the keys it types and lets the shortcuts through", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &field = shortcuts.window->appContainer().add<TextInput>();
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&field, true);

    // A bare letter and its character, Space, Backspace with nothing to erase, Ctrl+A
    shortcuts.window->handleKeyPress(Key::S, Mod{});
    shortcuts.window->handleType("s");
    shortcuts.window->handleKeyPress(Key::S, Mod{.shift = true});
    shortcuts.window->handleType("S");
    shortcuts.window->handleKeyPress(Key::SPACE, Mod{});
    shortcuts.window->handleType(" ");
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    shortcuts.window->handleKeyPress(Key::BACKSPACE, Mod{});
    shortcuts.window->handleKeyPress(Key::A, Mod{.ctrl = true});
    CHECK(field.text() == "sS ");
    CHECK(shortcuts.keys == 0);
    CHECK(shortcuts.typed == 0);

    // Shortcuts it has no use for, and the function keys
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::F5, Mod{});
    CHECK(shortcuts.keys == 3);
    CHECK(field.text() == "sS ");
}

TEST_CASE("A disabled text field keeps no key", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &panel = shortcuts.window->appContainer().add<Div>();
    auto     &field = panel.add<TextInput>();
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&field, true);
    field.enabled(false);
    shortcuts.window->handleKeyPress(Key::S, Mod{});
    shortcuts.window->handleType("s");
    CHECK(shortcuts.keys == 1);
    CHECK(shortcuts.typed == 1);
}

TEST_CASE("Escape closes the topmost popup before the window's handler sees it", "[keyboard][focus][popup]") {
    Shortcuts shortcuts{};
    auto     &button = shortcuts.window->appContainer().add<Button>("Open");
    shortcuts.sys.layout();
    shortcuts.window->openMenu({Menu::item("One", [] {})}, button);
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->overlay().popups().size() == 1);
    CHECK(shortcuts.window->handleKeyPress(Key::ESCAPE, Mod{}));
    shortcuts.sys.layout();
    CHECK(shortcuts.window->overlay().popups().empty());
    CHECK(shortcuts.keys == 0);

    // With no popup left, Escape is the app's
    shortcuts.window->handleKeyPress(Key::ESCAPE, Mod{});
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key doesn't leave a popup that traps the focus", "[keyboard][focus][popup]") {
    Shortcuts shortcuts{};
    auto     &button = shortcuts.window->appContainer().add<Button>("Open");
    shortcuts.sys.layout();
    const Menu &menu = shortcuts.window->openMenu({Menu::item("One", [] {})}, button);
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->focusedDiv() == &menu);
    shortcuts.window->handleKeyPress(Key::S, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 0);
}

namespace {
    /**
     * A window with a menu open from a button, whose "More" row has a submenu, whose "Deeper" row has another
     */
    struct Submenus : Shortcuts {
        Button &button{window->appContainer().add<Button>("Open")};
        int     repeats{0};
        int     releases{0};

        Submenus() {
            window->onKeyRepeat([this] { ++repeats; });
            window->onKeyRelease([this] { ++releases; });
            sys.layout();
        }

        Menu &open(Div &anchor) {
            Menu &menu = window->openMenu(
                {
                    Menu::item("One", [] {}),
                    Menu::item("More", {Menu::item("Two", [] {}), Menu::item("Deeper", {Menu::item("Three", [] {})})}),
                }, anchor
            );
            sys.layout();
            return menu;
        }

        void hover(const Div &div) {
            int x = 0;
            int y = 0;
            div.localToGlobal(x, y);
            window->handleMouseMove(
                {
                    .x = static_cast<float>(x) + (static_cast<float>(div.getWidth()) / 2),
                    .y = static_cast<float>(y) + (static_cast<float>(div.getHeight()) / 2),
                }, false
            );
            sys.layout();
        }

        /**
         * Sends one key event of each kind that bubbles
         */
        void send() {
            window->handleKeyPress(Key::S, Mod{.ctrl = true});
            window->handleKeyRepeat(Key::S, Mod{.ctrl = true});
            window->handleKeyRelease(Key::S, Mod{.ctrl = true});
            window->handleType("s");
        }

        void checkReached(const int times) const {
            CHECK(keys == times);
            CHECK(repeats == times);
            CHECK(releases == times);
            CHECK(typed == times);
        }
    };
}

TEST_CASE("A key doesn't leave a menu whose submenu is open by hovering", "[keyboard][focus][popup][menu]") {
    Submenus fixture{};
    Menu    &menu = fixture.open(fixture.button);
    fixture.hover(*menu.rows()[1]);
    Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);
    REQUIRE(fixture.window->focusedDiv() == &menu); // Hovering leaves the focus

    SECTION("one level") {
        fixture.send();
        fixture.checkReached(0);
        // The menu still gets its own
        CHECK(fixture.window->handleKeyPress(Key::UP, Mod{}));
        CHECK(menu.highlighted() == 0);
    }

    SECTION("two levels, the focus in the first menu") {
        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        REQUIRE(fixture.window->focusedDiv() == &menu);
        fixture.send();
        fixture.checkReached(0);
    }

    SECTION("two levels, the focus in the submenu") {
        fixture.window->handleKeyPress(Key::RIGHT, Mod{});
        fixture.sys.layout();
        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        REQUIRE(fixture.window->focusedDiv() == sub);
        fixture.send();
        fixture.checkReached(0);
    }

    SECTION("once it is closed, they are the app's again") {
        menu.close();
        fixture.sys.layout();
        fixture.send();
        fixture.checkReached(1);
    }
}

TEST_CASE("A key doesn't leave a menu over a dialog, nor then the dialog", "[keyboard][focus][popup][menu][dialog]") {
    Submenus fixture{};
    auto    &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto    &button = dialog.action("Menu", nullptr, "secondary", false);
    int      dialogKeys = 0;
    dialog.onKeyPress([&] { ++dialogKeys; });
    fixture.sys.layout();
    Menu &menu = fixture.open(button);
    fixture.hover(*menu.rows()[1]);
    REQUIRE(menu.submenu() != nullptr);
    REQUIRE(fixture.window->focusedDiv() == &menu);
    fixture.send();
    CHECK(dialogKeys == 0);
    fixture.checkReached(0);

    menu.close();
    fixture.sys.layout();
    REQUIRE(dialog.hasFocus());
    fixture.send();
    CHECK(dialogKeys == 1);
    fixture.checkReached(0);
}

TEST_CASE("A popup that is leaving keeps no key", "[keyboard][focus][popup][menu]") {
    Submenus fixture{};
    fixture.window->reducedMotion(false); // So that it takes time to leave
    const auto frame = [&](const std::chrono::milliseconds time) {
        fixture.window->updatePopups(time);
        fixture.window->updateAnimations(time);
        fixture.sys.layout();
    };
    Menu &menu = fixture.open(fixture.button);
    frame(std::chrono::milliseconds{0});
    frame(std::chrono::milliseconds{1000});
    fixture.hover(*menu.rows()[1]);
    frame(std::chrono::milliseconds{2000});
    frame(std::chrono::milliseconds{3000});
    const Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);

    // The submenu leaves: its menu, which has the focus, still keeps them
    fixture.hover(*menu.rows()[0]);
    REQUIRE(sub->exiting());
    REQUIRE(fixture.window->focusedDiv() == &menu);
    fixture.send();
    fixture.checkReached(0);

    // The menu leaves too: they are the app's, even with the focus put back in what is leaving
    menu.close();
    REQUIRE(menu.exiting());
    fixture.send();
    fixture.checkReached(1);
    fixture.window->requestFocus(&menu);
    REQUIRE(menu.hasFocus());
    fixture.send();
    fixture.checkReached(2);
}
