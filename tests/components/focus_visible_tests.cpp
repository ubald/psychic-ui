// The focus ring going without the focus moving: `focused` isn't emitted again, nor the text input started again
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/ColorSwatches.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    using Log = std::vector<std::string>;

    /**
     * Records when the window starts and stops the system's text input, with what else the test logs
     */
    struct LoggingSystemWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        Log log{};

        void startTextInput() override { log.emplace_back("start"); }
        void stopTextInput() override { log.emplace_back("stop"); }
    };

    /**
     * A window with a button and a text field, whose focus and text input are logged in order. A field's own handlers
     * run before the test's, so its "start" and "stop" come before its name.
     */
    struct FocusLog {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        LoggingSystemWindow         systemWindow{window};
        Overlay                     &overlay{window->overlay()};
        Button                      &button{window->appContainer().add<Button>("Open")};
        TextInput                   &field{window->appContainer().add<TextInput>("app").width(200)};

        FocusLog() {
            watch(button, "button");
            watch(field, "field");
            layout();
        }

        void layout() { systemWindow.layout(); }

        void watch(Div &div, const std::string &name) {
            div.onFocus([this, name]() { systemWindow.log.push_back(name + " focused"); });
            div.onBlur([this, name]() { systemWindow.log.push_back(name + " blurred"); });
        }

        /**
         * What was logged since the last time
         */
        Log log() { return std::exchange(systemWindow.log, {}); }

        void focus(Div &div, const bool visible = true) {
            window->requestFocus(&div, visible);
            layout();
        }

        void key(const Key key) {
            window->handleKeyPress(key, Mod{});
            layout();
        }

        /**
         * A click in the window's bottom left corner: a dialog's backdrop, outside any popup
         */
        void clickOutside() {
            for (const bool down: {true, false}) {
                window->handleMouseButtonChange({.x = 5, .y = 595, .button = MouseButton::LEFT, .down = down});
                layout();
            }
        }

        /**
         * A popup with a field in it, its focus logged, that isn't modal and is dismissed by a press outside
         */
        std::pair<Popup *, TextInput *> openPopup(const std::string &name) {
            auto &popup = overlay.open<Popup>();
            popup.position(Position::Absolute).left(300).top(300).size(200, 100);
            auto &input = popup.add<TextInput>(name).width(100);
            watch(input, name);
            layout();
            return {&popup, &input};
        }
    };
}

TEST_CASE("A press outside a dialog only blurs its text field: it isn't focused again first", "[popup][dialog][focus][focus-visible]") {
    for (const bool keyboard: {true, false}) {
        INFO((keyboard ? "opened with the keyboard" : "reached with Tab"));
        FocusLog  f;
        TextInput *name = nullptr;
        Dialog    *dialog = nullptr;
        f.button.onClick(
            [&]() {
                dialog = &f.overlay.open<Dialog>("Rename");
                name   = &dialog->body().add<TextInput>("Untitled").width(200);
                dialog->action("Rename");
                f.watch(*name, "name");
                f.watch(dialog->body(), "body");
            }
        );
        f.focus(f.button, keyboard);
        f.button.click();
        f.layout();
        REQUIRE(name != nullptr);
        REQUIRE(name->hasFocus());
        if (!keyboard) {
            f.key(Key::TAB);
            while (!name->hasFocus()) {
                f.key(Key::TAB);
            }
        }
        REQUIRE(f.window->focusVisible());
        f.log();

        f.clickOutside();
        CHECK(f.overlay.children().empty());
        // On the way out from the body to the field; then what had the focus before gets it back, without a ring
        CHECK(f.log() == Log{"body blurred", "stop", "name blurred", "button focused"});
        CHECK(f.button.hasFocus());
        CHECK_FALSE(f.window->focusVisible());
        CHECK(f.button.computedStyle().outlineWidth() == 0.0f);
    }
}

TEST_CASE("A text field given the focus back by a press outside starts its text input once", "[popup][dialog][focus][focus-visible]") {
    FocusLog f;
    f.focus(f.field);
    auto &dialog = f.overlay.open<Dialog>("Note");
    dialog.action("Close");
    SECTION("from a dialog without a field") {
        f.layout();
        REQUIRE(f.window->focusVisible());
        f.log();
        f.clickOutside();
        CHECK(f.log() == Log{"start", "field focused"});
    }
    SECTION("from a dialog's field") {
        auto &name = dialog.body().add<TextInput>("Untitled").width(200);
        f.watch(name, "name");
        f.layout();
        REQUIRE(name.hasFocus());
        REQUIRE(f.window->focusVisible());
        f.log();
        f.clickOutside();
        CHECK(f.log() == Log{"stop", "name blurred", "start", "field focused"});
    }
    CHECK(f.field.hasFocus());
    CHECK_FALSE(f.window->focusVisible());
}

TEST_CASE("A press outside a popup without the focus leaves it where it is, without a ring", "[popup][focus][focus-visible]") {
    FocusLog f;
    f.openPopup("popup");
    f.focus(f.field);
    f.log();

    CHECK_FALSE(f.overlay.pressOutside(5, 595)); // Not modal: the press would go on
    f.layout();
    CHECK(f.overlay.children().empty());
    CHECK(f.log().empty());
    CHECK(f.field.hasFocus());
    CHECK_FALSE(f.window->focusVisible());
}

TEST_CASE("A press outside several popups moves the focus once for each", "[popup][focus][focus-visible]") {
    FocusLog f;
    f.focus(f.button);
    const auto outer = f.openPopup("outer");
    f.focus(*outer.second);
    const auto inner = f.openPopup("inner"); // The outer field had the focus as it opened
    f.focus(*inner.second);
    f.log();

    CHECK_FALSE(f.overlay.pressOutside(5, 595));
    f.layout();
    CHECK(f.overlay.children().empty());
    CHECK(f.log() == Log{"stop", "inner blurred", "start", "outer focused", "stop", "outer blurred", "button focused"});
    CHECK_FALSE(f.window->focusVisible());
}

TEST_CASE("A press that closes no popup leaves the ring to where it lands", "[popup][focus][focus-visible]") {
    FocusLog   f;
    const auto [popup, input] = f.openPopup("popup");
    f.focus(*input);
    f.log();

    SECTION("inside it") {
        CHECK_FALSE(f.overlay.pressOutside(400, 350));
    }
    SECTION("outside one that isn't dismissed by it") {
        popup->dismissOnOutsidePress(false);
        CHECK_FALSE(f.overlay.pressOutside(5, 595));
    }
    f.layout();
    CHECK(popup->isOpen());
    CHECK(f.log().empty());
    CHECK(input->hasFocus());
    CHECK(f.window->focusVisible());
}

TEST_CASE("A press outside a popup while nothing has the focus", "[popup][focus][focus-visible]") {
    FocusLog f;
    f.openPopup("popup");
    f.window->requestFocus(nullptr, true);
    REQUIRE(f.window->focusedDiv() == nullptr);
    REQUIRE(f.window->focusVisible());
    f.log();

    CHECK_FALSE(f.overlay.pressOutside(5, 595));
    f.layout();
    CHECK(f.overlay.children().empty());
    CHECK(f.log().empty());
    CHECK(f.window->focusedDiv() == nullptr);
    CHECK_FALSE(f.window->focusVisible());
}

TEST_CASE("Showing the focus or not restyles the whole focus path, and only when it changes", "[focus][focus-visible]") {
    FocusLog f;
    f.window->styleManager()->style(".probe:focus-visible").opacity(0.5f);
    auto &outer = f.window->appContainer().add<Div>().focusEnabled(true).addClassName("probe");
    auto &inner = outer.add<Div>().focusEnabled(true).addClassName("probe");
    f.watch(outer, "outer");
    f.watch(inner, "inner");
    f.focus(inner);
    REQUIRE(outer.computedStyle().opacity() == 0.5f);
    REQUIRE(inner.computedStyle().opacity() == 0.5f);
    REQUIRE_FALSE(f.window->needsFrame());
    f.log();

    f.window->focusVisible(true); // Already
    CHECK_FALSE(f.window->needsFrame());

    f.window->focusVisible(false);
    CHECK_FALSE(f.window->focusVisible());
    CHECK(f.window->needsFrame());
    f.layout();
    CHECK(outer.computedStyle().opacity() == 1.0f);
    CHECK(inner.computedStyle().opacity() == 1.0f);

    REQUIRE_FALSE(f.window->needsFrame());
    f.window->focusVisible(false); // Already
    CHECK_FALSE(f.window->needsFrame());

    f.window->focusVisible(true);
    CHECK(f.window->needsFrame());
    f.layout();
    CHECK(outer.computedStyle().opacity() == 0.5f);
    CHECK(inner.computedStyle().opacity() == 0.5f);

    CHECK(f.window->focusedDiv() == &inner);
    CHECK(f.log().empty());
}

TEST_CASE("ColorSwatches: a key after a click shows the ring without focusing it again", "[components][swatches][focus][focus-visible]") {
    FocusLog f;
    auto     &group    = f.window->appContainer().add<Div>();
    auto     &swatches = group.add<ColorSwatches>();
    f.watch(group, "group");
    f.watch(swatches, "swatches");
    f.focus(swatches, false);
    f.log();

    f.key(Key::RIGHT);
    CHECK(f.window->focusVisible());
    CHECK(swatches.focusedSwatch() == 1);
    CHECK(f.log().empty());
}
