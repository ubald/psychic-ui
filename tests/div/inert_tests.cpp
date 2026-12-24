// What is inside a disabled or hidden container takes no input, whatever its own state (UB-87).
#include <chrono>
#include <memory>
#include <optional>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/DragPayload.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

namespace {
    /**
     * A 400 x 300 panel at (0, 0), holding a 100 x 40 button at (10, 10) in a group of its own
     */
    struct Shut {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        Div                         &outer{window->appContainer().add<Div>().size(800, 600)};
        Div                         &panel{outer.add<Div>().size(400, 300)};
        Div                         &group{panel.add<Div>().size(400, 300)};
        Button                      &button{group.add<Button>("Go")};
        int                         clicks{0};

        Shut() {
            place(button, 10, 10, 100, 40);
            button.onClick([this] { ++clicks; });
            sys.layout();
        }

        static void place(Div &div, float left, float top, float width, float height) {
            div.position(Position::Absolute).left(left).top(top).width(width).height(height);
        }

        void press(float x, float y, MouseButton mouseButton = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = mouseButton, .down = true});
        }

        void release(float x, float y, MouseButton mouseButton = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = mouseButton, .down = false});
        }

        void move(float x, float y) {
            window->handleMouseMove({.x = x, .y = y}, false);
        }

        void click(float x, float y) {
            press(x, y);
            release(x, y);
        }
    };

    void disable(Div &div) { div.enabled(false); }
    void hide(Div &div) { div.visible(false); }
    void undisplay(Div &div) { div.display(Display::None); }
}

TEST_CASE("inert says whether a div around it is disabled or hidden", "[div][inert]") {
    Shut p;
    CHECK_FALSE(p.button.inert());
    p.button.enabled(false);
    CHECK_FALSE(p.button.inert()); // Its own state is not what it says
    for (const auto shut: {disable, hide, undisplay}) {
        shut(p.panel);
        p.sys.layout();
        CHECK(p.group.inert());
        CHECK(p.button.inert());
        CHECK_FALSE(p.panel.inert());
        p.panel.enabled(true).visible(true).display(Display::Flex);
        p.sys.layout();
        CHECK_FALSE(p.button.inert());
    }
}

TEST_CASE("a control in a disabled container isn't pressed nor clicked", "[div][inert][mouse]") {
    Shut p;
    int   presses       = 0;
    int   releases      = 0;
    int   changes       = 0;
    int   doubleClicks  = 0;
    int   menus         = 0;
    int   zooms         = 0;
    int   outerPresses  = 0;
    int   outerClicks   = 0;
    p.button.onMousePress([&] { ++presses; })
            .onMouseRelease([&] { ++releases; })
            .onMouseButtonChange([&] { ++changes; })
            .onDoubleClick([&] { ++doubleClicks; })
            .onContextMenuRequest([&] { ++menus; })
            .onZoom([&] { ++zooms; });
    p.outer.onMousePress([&] { ++outerPresses; })
           .onClick([&] { ++outerClicks; });
    const auto all = [&] {
        p.press(50, 30);
        const bool pressed = p.button.pressed();
        p.release(50, 30);
        p.click(50, 30);
        p.press(50, 30, MouseButton::RIGHT);
        p.release(50, 30, MouseButton::RIGHT);
        p.window->handleZoom({.x = 50, .y = 30, .scale = 2.0f});
        return pressed;
    };

    p.panel.enabled(false);
    p.sys.layout();
    CHECK_FALSE(all());
    CHECK(p.clicks == 0);
    CHECK(presses == 0);
    CHECK(releases == 0);
    CHECK(changes == 0);
    CHECK(doubleClicks == 0);
    CHECK(menus == 0);
    CHECK(zooms == 0);
    CHECK_FALSE(p.button.hasFocus());
    CHECK(outerPresses == 0); // Nothing goes through to what is around the container either
    CHECK(outerClicks == 0);

    p.panel.enabled(true);
    p.sys.layout();
    CHECK(all());
    CHECK(p.clicks == 2);
    CHECK(presses == 3);
    CHECK(releases == 3);
    CHECK(changes == 6);
    CHECK(doubleClicks == 1);
    CHECK(menus == 1);
    CHECK(zooms == 1);
    CHECK(p.button.hasFocus());
    CHECK(outerPresses == 0);
}

TEST_CASE("a tap on a control in a disabled container does nothing", "[div][inert][touch]") {
    Shut p;
    const auto tap = [&](const std::chrono::nanoseconds time) {
        p.window->handleTouchPress(50, 30, time);
        p.window->handleTouchRelease(50, 30, time + 50ms);
        p.sys.layout();
    };
    p.panel.enabled(false);
    p.sys.layout();
    tap(1s);
    CHECK(p.clicks == 0);
    CHECK_FALSE(p.button.hasFocus());

    p.panel.enabled(true);
    p.sys.layout();
    tap(3s);
    CHECK(p.clicks == 1);
    CHECK(p.button.hasFocus());
}

TEST_CASE("hit slop doesn't reach into a disabled container", "[div][inert][mouse]") {
    Shut p;
    p.button.hitSlop(20);
    p.panel.enabled(false);
    p.sys.layout();
    p.click(50, 60);
    CHECK(p.clicks == 0);
    p.panel.enabled(true);
    p.sys.layout();
    p.click(50, 60);
    CHECK(p.clicks == 1);
}

TEST_CASE("a pass-through div in a disabled container stays disabled under a menu", "[div][inert][popup][menu]") {
    Shut p;
    p.panel.enabled(false);
    p.sys.layout();
    Menu &menu = p.window->openMenu({Menu::item("One", [] {})}, 500, 400);
    menu.passThrough(p.button); // As a menu bar does: the overlay hands it the mouse itself
    p.sys.layout();
    p.click(50, 30);
    CHECK(p.clicks == 0);
}

// region Drag and drop

TEST_CASE("nothing drags from a disabled container, nor drops in one", "[div][inert][drag]") {
    Shut p;
    int   dragged = 0;
    int   dropped = 0;
    auto &chip    = p.group.add<Div>();
    auto &bin     = p.outer.add<Div>();
    auto &inner   = bin.add<Div>().size(100, 100);
    Shut::place(chip, 10, 100, 50, 50);
    Shut::place(bin, 500, 100, 100, 100);
    chip.dragSource([](const MouseEvent &) { return std::optional{DragPayload{.type = "chip", .label = "Chip"}}; })
        .onDragStart([&] { ++dragged; });
    inner.dropTarget([](const DragPayload &payload) { return payload.type == "chip"; })
         .onDrop([&] { ++dropped; });
    p.sys.layout();
    const auto drag = [&] {
        p.press(20, 110);
        p.move(100, 110);
        p.sys.layout();
        const bool shown = inner.classNames().contains("drop-target");
        p.move(550, 150);
        p.release(550, 150);
        p.sys.layout();
        return shown;
    };

    SECTION("enabled") {
        CHECK(drag());
        CHECK(dragged == 1);
        CHECK(dropped == 1);
    }

    SECTION("the source's container disabled") {
        p.panel.enabled(false);
        p.sys.layout();
        drag();
        CHECK(dragged == 0);
        CHECK(dropped == 0);

        // By a long press
        p.window->handleTouchPress(20, 110, 1s);
        p.window->updateGestures(2s);
        CHECK_FALSE(p.window->dragAndDrop().active());
        p.window->handleTouchRelease(20, 110, 2100ms);
        CHECK(dragged == 0);
    }

    SECTION("the source's container disabled between the press and the drag") {
        p.press(20, 110);
        p.panel.enabled(false);
        p.move(100, 110);
        CHECK(dragged == 0);
        CHECK_FALSE(p.window->dragAndDrop().active());
        p.release(100, 110);
    }

    SECTION("the target's container disabled") {
        bin.enabled(false);
        p.sys.layout();
        CHECK_FALSE(drag());
        CHECK(dragged == 1);
        CHECK(dropped == 0);
    }
}

// endregion

// region Scrolling

TEST_CASE("a disabled container still scrolls, over its controls too", "[div][inert][scroll]") {
    Shut p;
    p.group.overflow(Overflow::Scroll);
    auto &content = p.group.add<Div>().size(400, 1000).shrink(0);
    auto &range   = content.add<Range<float>>(0.0f, 1.0f, 0.5f, nullptr);
    Shut::place(range, 10, 100, 200, 40);
    int wheels = 0;
    range.onMouseScroll([&] { ++wheels; });
    p.panel.enabled(false);
    p.sys.layout();

    p.window->handleMouseScroll({.x = 300, .y = 200, .scrollY = -1});
    const int once = p.group.scrollY();
    CHECK(once < 0);
    p.window->handleMouseScroll({.x = 50, .y = 60, .scrollY = -1}); // Over the range, scrolled by the first
    CHECK(p.group.scrollY() == 2 * once);
    CHECK(wheels == 0);
    CHECK(range.value() == 0.5f);

    // And pans by touch
    p.window->handleTouchPress(300, 200, 1s);
    p.window->handleTouchMove(300, 150, 1010ms);
    CHECK(p.group.scrollY() < 2 * once);
    p.window->handleTouchCancel(1020ms);
}

// endregion

// region Focus

TEST_CASE("nothing in a disabled or hidden container takes the focus", "[div][inert][focus]") {
    Shut p;
    for (const auto shut: {disable, hide, undisplay}) {
        p.window->requestFocus(&p.outer);
        shut(p.panel);
        p.sys.layout();
        p.window->requestFocus(&p.button, true);
        CHECK_FALSE(p.button.hasFocus());
        CHECK_FALSE(p.panel.hasFocus());
        CHECK(p.window->focusedDiv() == &p.outer); // The path stops at the container's parent
        p.window->handleKeyPress(Key::TAB, {});
        CHECK_FALSE(p.button.hasFocus());

        p.panel.enabled(true).visible(true).display(Display::Flex);
        p.sys.layout();
        p.window->requestFocus(&p.button, true);
        CHECK(p.button.hasFocus());
    }
    CHECK(p.clicks == 0);
}

TEST_CASE("a menu closing doesn't give the focus back into a container disabled or hidden meanwhile", "[div][inert][focus][menu]") {
    for (const auto shut: {disable, hide, undisplay}) {
        Shut p;
        p.window->requestFocus(&p.button, true);
        p.window->openMenu({Menu::item("One", [] {})}, p.button);
        p.sys.layout();
        shut(p.panel);
        p.sys.layout();
        p.window->handleKeyPress(Key::ESCAPE, {});
        p.sys.layout();
        CHECK_FALSE(p.button.hasFocus());
        CHECK(p.window->focusedDiv() == &p.outer);
        p.window->handleKeyPress(Key::ENTER, {});
        CHECK(p.clicks == 0);
    }
}

TEST_CASE("a container disabled or hidden while something in it has the focus loses it", "[div][inert][focus]") {
    for (const auto shut: {disable, hide, undisplay}) {
        Shut p;
        auto &field = p.group.add<TextInput>("text");
        int   blurs = 0;
        field.onBlur([&] { ++blurs; });
        p.sys.layout();
        p.window->requestFocus(&field, true);
        shut(p.panel);
        p.sys.layout();
        CHECK(blurs == 1);
        CHECK_FALSE(field.hasFocus());
        CHECK(p.window->focusedDiv() == &p.outer);
        p.window->handleType("x");
        CHECK(field.text() == "text");
    }
}

TEST_CASE("a key right after a container is disabled doesn't reach what had the focus in it", "[div][inert][focus]") {
    Shut p;
    int   keys = 0;
    p.outer.onKeyPress([&](Key, Mod) { ++keys; });
    p.window->requestFocus(&p.button, true);
    p.panel.enabled(false);
    p.window->handleKeyPress(Key::ENTER, {}); // Before the next frame
    CHECK(p.clicks == 0);
    CHECK(keys == 1); // It goes to what is around the container
}

TEST_CASE("a div disabled itself keeps the focus it has", "[div][inert][focus]") {
    Shut p;
    p.press(50, 30); // On the button's skin, which is on the focus path
    p.release(50, 30);
    REQUIRE(p.button.hasFocus());
    p.button.enabled(false);
    p.sys.layout();
    CHECK(p.button.hasFocus());
}

TEST_CASE("a field in a container just shown takes the focus at once", "[div][inert][focus]") {
    Shut p;
    auto &field = p.group.add<TextInput>("");
    SECTION("visible") {
        p.panel.visible(false);
        p.sys.layout();
        p.panel.visible(true);
    }
    SECTION("displayed") {
        p.panel.display(Display::None);
        p.sys.layout();
        p.panel.display(Display::Flex);
    }
    p.window->requestFocus(&field, true); // Before the styles say so
    CHECK(field.hasFocus());
    p.window->handleType("x");
    p.sys.layout();
    CHECK(field.hasFocus());
    CHECK(field.text() == "x");
}

TEST_CASE("an unrelated style change on a hidden container doesn't let focus or keys back in", "[div][inert][focus]") {
    for (const auto shut: {hide, undisplay}) {
        Shut p;
        auto &field = p.group.add<TextInput>("text");
        p.sys.layout();

        // Direct requestFocus after an unrelated class change on the hidden container or its child
        shut(p.panel);
        p.sys.layout();
        p.panel.addClassName("x");
        REQUIRE(p.panel.styleDirty());
        p.window->requestFocus(&field, true);
        CHECK_FALSE(field.hasFocus());
        CHECK(p.window->focusedDiv() == &p.outer);
        p.window->handleKeyPress(Key::TAB, {});
        CHECK_FALSE(p.button.hasFocus());
        CHECK_FALSE(field.hasFocus());
        p.window->handleType("y");
        CHECK(field.text() == "text");

        // Popup focus restore when an unrelated style change dirtied the hidden container
        p.panel.visible(true).display(Display::Flex);
        p.sys.layout();
        p.window->requestFocus(&p.button, true);
        p.window->openMenu({Menu::item("One", [] {})}, p.button);
        p.sys.layout();
        shut(p.panel);
        p.sys.layout();
        p.group.addClassName("dirty-child"); // Marks ancestor _descendantStyleDirty too
        REQUIRE(p.panel.styleDirty());
        p.window->handleKeyPress(Key::ESCAPE, {});
        CHECK_FALSE(p.button.hasFocus());
        CHECK(p.window->focusedDiv() == &p.outer);
        p.window->handleKeyPress(Key::ENTER, {});
        CHECK(p.clicks == 0);
    }

    // Stylesheet-hidden container with an unrelated style change
    Shut p;
    auto styles = std::make_shared<StyleManager>();
    styles->style(".hidden-panel").visible(false);
    p.window->setStyleManager(styles);
    p.panel.addClassName("hidden-panel");
    p.sys.layout();
    p.panel.addClassName("x");
    REQUIRE(p.panel.styleDirty());
    p.window->requestFocus(&p.button, true);
    CHECK_FALSE(p.button.hasFocus());
    CHECK(p.window->focusedDiv() == &p.outer);
}

TEST_CASE("keys right after a container is hidden don't reach what had the focus in it", "[div][inert][focus]") {
    for (const auto shut: {hide, undisplay}) {
        SECTION("button Enter before the next frame") {
            Shut p;
            int   keys = 0;
            p.outer.onKeyPress([&](Key, Mod) { ++keys; });
            p.window->requestFocus(&p.button, true);
            shut(p.panel);
            p.window->handleKeyPress(Key::ENTER, {}); // Before the next frame
            CHECK(p.clicks == 0);
            CHECK(keys == 1);
            CHECK_FALSE(p.button.hasFocus());
            CHECK(p.window->focusedDiv() == &p.outer);
        }

        SECTION("field typing before the next frame") {
            Shut p;
            auto &field = p.group.add<TextInput>("text");
            p.sys.layout();
            p.window->requestFocus(&field, true);
            shut(p.panel);
            p.window->handleType("x"); // Before the next frame
            CHECK(field.text() == "text");
            CHECK_FALSE(field.hasFocus());
            CHECK(p.window->focusedDiv() == &p.outer);
        }

        SECTION("Tab skips the container before the next frame") {
            Shut p;
            auto &after = p.outer.add<Button>("After");
            p.sys.layout();
            shut(p.panel);
            p.window->handleKeyPress(Key::TAB, {});
            CHECK_FALSE(p.button.hasFocus());
            CHECK(after.hasFocus());
        }
    }
}

TEST_CASE("newly created divs before their first layout follow inline visibility for focus", "[div][inert][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &outer  = window->appContainer().add<Div>().size(800, 600);

    // Visible newly created container and field (even with dirty style before any layout pass)
    auto &shownPanel = outer.add<Div>();
    auto &shownField = shownPanel.add<TextInput>("");
    shownPanel.addClassName("fresh");
    window->requestFocus(&shownField, true);
    CHECK(shownField.hasFocus());
    window->handleType("a");
    CHECK(shownField.text() == "a");

    // Newly created hidden container refuses focus before first layout
    auto &hiddenPanel = outer.add<Div>().visible(false);
    auto &hiddenBtn   = hiddenPanel.add<Button>("Hidden");
    window->requestFocus(&hiddenBtn, true);
    CHECK_FALSE(hiddenBtn.hasFocus());
    CHECK(window->focusedDiv() == &outer);

    auto &nonePanel = outer.add<Div>().display(Display::None);
    auto &noneBtn   = nonePanel.add<Button>("None");
    window->requestFocus(&noneBtn, true);
    CHECK_FALSE(noneBtn.hasFocus());
    CHECK(window->focusedDiv() == &outer);

    // A focusable control itself just shown or hidden before the next style pass
    sys.layout();
    shownField.visible(false);
    window->requestFocus(&shownField, true);
    CHECK_FALSE(shownField.hasFocus());
    shownField.visible(true);
    window->requestFocus(&shownField, true);
    CHECK(shownField.hasFocus());
}

// endregion

// region Shut while pressed

TEST_CASE("a container disabled or hidden mid-press: the press ends without a click", "[div][inert][mouse]") {
    for (const auto shut: {disable, hide, undisplay}) {
        Shut p;
        int   releases = 0;
        p.button.onMouseRelease([&] { ++releases; });
        p.press(50, 30);
        REQUIRE(p.button.pressed());
        shut(p.panel);
        p.sys.layout();
        p.release(50, 30);
        CHECK(p.clicks == 0);
        CHECK(releases == 1);
        CHECK_FALSE(p.button.pressed());
        CHECK_FALSE(p.panel.getMouseDown());

        // Nor does the next release there tell it anything
        p.click(50, 30);
        CHECK(releases == 1);
    }
}

TEST_CASE("a container disabled or hidden mid-drag ends the drag of a range in it", "[div][inert][mouse]") {
    for (const auto shut: {disable, hide, undisplay}) {
        Shut p;
        auto &range = p.group.add<Range<float>>(0.0f, 1.0f, 0.0f, nullptr);
        int   ended = 0;
        Shut::place(range, 10, 100, 200, 40);
        range.onDragEnd([&] { ++ended; });
        p.sys.layout();
        p.press(60, 120);
        p.move(100, 120);
        const float value = range.value();
        REQUIRE(value > 0.0f);

        shut(p.panel);
        p.sys.layout();
        p.move(150, 120);
        CHECK(range.value() == value);
        CHECK(ended == 1);
        CHECK_FALSE(range.pressed());
        p.move(20, 120);
        p.release(20, 120);
        CHECK(range.value() == value);
        CHECK(ended == 1);
    }
}

// endregion
