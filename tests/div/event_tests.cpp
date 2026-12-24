#include <memory>
#include <type_traits>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/CheckBox.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/ScrollBar.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/skins/pivotal/PivotalSkins.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;

namespace {
    struct Tree {
        std::shared_ptr<Window> window = std::make_shared<Window>("events");
        Div                     *box{nullptr};

        Tree() {
            window->setStyleManager(std::make_shared<StyleManager>());
            window->setWindowSize(800, 600);
            box = &window->appContainer().add<Div>().size(100, 100);
            window->updateStylesAndLayout();
        }

        void press(float x, float y, MouseButton button = MouseButton::LEFT) const {
            window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = true});
            window->updateStylesAndLayout();
        }

        void release(float x, float y, MouseButton button = MouseButton::LEFT) const {
            window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = false});
            window->updateStylesAndLayout();
        }
    };
}

static_assert(std::is_same_v<decltype(std::declval<Button &>().onClick([] {})), Button &>);
static_assert(std::is_same_v<decltype(std::declval<Button &>().onChange([](bool) {}).toggle(true)), Button &>);
static_assert(std::is_same_v<decltype(std::declval<Range<int> &>().onChange([](int) {}).range(0, 1)), Range<int> &>);

TEST_CASE("mouse up fires once per release", "[div][events]") {
    const Tree t;
    int  ups     = 0;
    int  outside = 0;
    int  clicks  = 0;
    t.box->onMouseRelease([&]() { ++ups; })
          .onMouseReleaseOutside([&]() { ++outside; })
          .onClick([&] { ++clicks; });

    SECTION("pressed and released over the div") {
        t.press(50, 50);
        t.release(50, 50);
        REQUIRE(ups == 1);
        REQUIRE(outside == 0);
        REQUIRE(clicks == 1);
    }

    SECTION("pressed over the div, released outside: the press still ends there") {
        t.press(50, 50);
        t.release(500, 500);
        REQUIRE(ups == 1);
        REQUIRE(outside == 1);
        REQUIRE(clicks == 0);
    }

    SECTION("released over the div without a press there") {
        t.press(500, 500);
        t.release(50, 50);
        REQUIRE(ups == 1);
        REQUIRE(outside == 0);
        REQUIRE(clicks == 0);
    }

    SECTION("released elsewhere without a press") {
        t.press(500, 500);
        t.release(600, 500);
        REQUIRE(ups == 0);
        REQUIRE(outside == 0);
    }
}

TEST_CASE("a connector's callback lives as long as its div", "[div][events]") {
    auto marker = std::make_shared<int>(0);
    auto parent = std::make_shared<Div>();
    auto &child = parent->add<Div>().onClick([marker] { ++*marker; });
    REQUIRE(marker.use_count() == 2);

    child.clicked.emit(MouseEvent{});
    REQUIRE(*marker == 1);

    parent->removeAll();
    REQUIRE(marker.use_count() == 1);
}

TEST_CASE("components report changes the same way", "[div][events]") {
    auto root = std::make_shared<Div>();

    SECTION("Button") {
        std::vector<bool> changes;
        auto &button = root->add<Button>("b").toggle(true).onChange([&](bool selected) { changes.push_back(selected); });
        button.selected(true).selected(true).selected(false);
        REQUIRE(changes == std::vector<bool>{true, false});
        button.clicked.emit(MouseEvent{}); // A toggle button selects itself when clicked
        REQUIRE(changes == std::vector<bool>{true, false, true});
    }

    SECTION("Button, several listeners") {
        int a = 0;
        int b = 0;
        root->add<Button>("b").onChange([&](bool) { ++a; }).onChange([&](bool) { ++b; }).selected(true);
        REQUIRE(a == 1);
        REQUIRE(b == 1);
    }

    SECTION("CheckBox") {
        std::vector<bool> changes;
        root->add<CheckBox>("c").onChange([&](bool checked) { changes.push_back(checked); }).checked(true);
        REQUIRE(changes == std::vector<bool>{true});
    }

    SECTION("Range") {
        std::vector<int> changes;
        root->add<Range<int>>().range(0, 10).onChange([&](int value) { changes.push_back(value); }).value(4).value(40);
        REQUIRE(changes == std::vector<int>{4, 10});
    }

    SECTION("Button's constructor callback runs after the selection changed") {
        bool seen = false;
        auto &button = root->add<Button>("b", [&] { seen = true; }).toggle(true);
        bool selectedInCallback = false;
        button.onClick([&] { selectedInCallback = button.selected(); });
        button.clicked.emit(MouseEvent{});
        REQUIRE(seen);
        REQUIRE(selectedInCallback);
    }
}

TEST_CASE("only the left button clicks", "[div][events]") {
    const Tree               t;
    int                      clicks       = 0;
    int                      doubleClicks = 0;
    std::vector<MouseButton> pressed{};
    std::vector<MouseButton> released{};
    std::vector<MouseButton> changed{};
    t.box->onClick([&] { ++clicks; })
          .onDoubleClick([&] { ++doubleClicks; })
          .onMousePress([&](const MouseEvent &event) { pressed.push_back(event.button); })
          .onMouseRelease([&](const MouseEvent &event) { released.push_back(event.button); })
          .onMouseButtonChange([&](const MouseEvent &event) { changed.push_back(event.button); });

    t.press(50, 50, MouseButton::RIGHT);
    t.release(50, 50, MouseButton::RIGHT);
    t.press(50, 50, MouseButton::MIDDLE);
    t.release(50, 50, MouseButton::MIDDLE);
    t.press(50, 50, MouseButton::RIGHT); // Quickly again: still no double click
    t.release(50, 50, MouseButton::RIGHT);
    CHECK(clicks == 0);
    CHECK(doubleClicks == 0);
    // Every button still presses, releases and changes
    CHECK(pressed == std::vector{MouseButton::RIGHT, MouseButton::MIDDLE, MouseButton::RIGHT});
    CHECK(released == pressed);
    CHECK(changed.size() == 6);

    t.press(50, 50);
    t.release(50, 50);
    CHECK(clicks == 1);
    t.press(50, 50);
    t.release(50, 50);
    CHECK(clicks == 2);
    CHECK(doubleClicks == 1);
}

TEST_CASE("a right press on a clicked div reaches its parent", "[div][events]") {
    Tree t;
    t.box->add<Div>().size(50, 50).onClick([] {});
    t.window->updateStylesAndLayout();
    std::vector<MouseButton> parentPresses{};
    t.box->onMousePress([&](const MouseEvent &event) { parentPresses.push_back(event.button); });

    t.press(10, 10);
    t.release(10, 10);
    t.press(10, 10, MouseButton::RIGHT);
    t.release(10, 10, MouseButton::RIGHT);
    CHECK(parentPresses == std::vector{MouseButton::RIGHT}); // The left one is the child's click
}

TEST_CASE("a button looks pressed and clicks for the left button only", "[div][events]") {
    const Tree t;
    int  clicks = 0;
    auto &button = t.window->appContainer().add<Button>("Go").size(100, 40).onClick([&] { ++clicks; });
    t.window->updateStylesAndLayout();
    int x = 0;
    int y = 0;
    button.localToGlobal(x, y);
    const auto inX = static_cast<float>(x + 10);
    const auto inY = static_cast<float>(y + 10);

    t.press(inX, inY, MouseButton::RIGHT);
    CHECK_FALSE(button.selected());
    t.release(inX, inY, MouseButton::RIGHT);
    CHECK(clicks == 0);

    t.press(inX, inY);
    CHECK(button.selected());
    t.release(inX, inY);
    CHECK_FALSE(button.selected());
    CHECK(clicks == 1);
}

TEST_CASE("a disabled div keeps presses and zooms without reacting", "[div][events][disabled]") {
    const Tree t;
    auto &child = t.box->add<Div>().size(50, 50).enabled(false);
    int presses = 0, releases = 0, changes = 0, zooms = 0, outside = 0, parent = 0;
    child.onMousePress([&] { ++presses; })
         .onMouseRelease([&] { ++releases; })
         .onMouseReleaseOutside([&] { ++outside; })
         .onMouseButtonChange([&] { ++changes; })
         .onZoom([&] { ++zooms; });
    t.box->onMousePress([&] { ++parent; })
          .onMouseButtonChange([&] { ++parent; })
          .onZoom([&] { ++parent; });
    t.window->updateStylesAndLayout();

    t.press(10, 10);
    CHECK_FALSE(child.getMouseDown());
    t.release(10, 10);
    t.window->handleZoom({.x = 10, .y = 10, .scale = 2});
    CHECK(parent == 0);
    t.press(10, 10, MouseButton::RIGHT);
    t.release(80, 80, MouseButton::RIGHT);
    CHECK(presses == 0);
    CHECK(releases == 0);
    CHECK(outside == 0);
    CHECK(changes == 0);
    CHECK(zooms == 0);
    CHECK(parent == 1); // Only the button change outside the child

    child.enabled(true);
    t.press(10, 10);
    t.release(10, 10);
    t.window->handleZoom({.x = 10, .y = 10, .scale = 2});
    CHECK(presses == 1);
    CHECK(releases == 1);
    CHECK(changes == 2);
    CHECK(zooms == 1);
}

TEST_CASE("a disabled div still gets hover and scrolls without firing its wheel handler", "[div][events][disabled]") {
    const Tree t;
    int enters = 0, exits = 0, wheels = 0;
    t.box->enabled(false).overflow(Overflow::Scroll)
         .onMouseEnter([&] { ++enters; })
         .onMouseExit([&] { ++exits; })
         .onMouseScroll([&] { ++wheels; });
    t.box->add<Div>().size(100, 500).shrink(0).mouseEnabled(false);
    t.window->updateStylesAndLayout();
    t.window->handleMouseMove({.x = 10, .y = 10}, false);
    t.window->handleMouseScroll({.x = 10, .y = 10, .scrollY = -1});
    t.window->handleMouseMove({.x = 200, .y = 200}, false);
    CHECK(enters == 1);
    CHECK(exits == 1);
    CHECK(wheels == 0);
    CHECK(t.box->scrollY() < 0);
}

TEST_CASE("disabling a pressed button still ends its press once", "[div][events][disabled]") {
    const Tree t;
    auto &button = t.box->add<Button>("Go").size(50, 50);
    int releases = 0, clicks = 0;
    button.onMouseRelease([&] { ++releases; }).onClick([&] { ++clicks; });
    t.window->updateStylesAndLayout();
    t.press(10, 10);
    REQUIRE(button.selected());
    button.enabled(false);
    t.release(10, 10);
    CHECK_FALSE(button.getMouseDown());
    CHECK_FALSE(button.selected());
    CHECK(releases == 1);
    CHECK(clicks == 0);
    t.release(10, 10);
    CHECK(releases == 1);
}

// A disabled div's clicks go nowhere: not to its callbacks, nor to what is underneath
TEST_CASE("a disabled div takes its clicks without emitting them", "[div][events][disabled]") {
    const Tree t;
    int        underneath       = 0;
    int        underneathDouble = 0;
    t.box->onClick([&] { ++underneath; })
          .onDoubleClick([&] { ++underneathDouble; });
    int   clicks       = 0;
    int   doubleClicks = 0;
    auto &child        = t.box->add<Div>().size(50, 50);
    auto  doubleClick  = [&] {
        for (int i = 0; i < 2; ++i) {
            t.press(10, 10);
            t.release(10, 10);
        }
    };

    SECTION("with callbacks") {
        child.onClick([&] { ++clicks; })
             .onDoubleClick([&] { ++doubleClicks; })
             .enabled(false);
        t.window->updateStylesAndLayout();
        doubleClick();
        CHECK(clicks == 0);
        CHECK(doubleClicks == 0);
        CHECK(underneath == 0);
        CHECK(underneathDouble == 0);

        child.enabled(true);
        doubleClick();
        CHECK(clicks == 2);
        CHECK(doubleClicks >= 1);
        CHECK(underneath == 0);
        CHECK(underneathDouble == 0);
    }

    SECTION("without any") {
        int presses = 0;
        t.box->onMousePress([&] { ++presses; });
        child.enabled(false);
        t.window->updateStylesAndLayout();
        doubleClick();
        CHECK(presses == 0);
        CHECK(underneath == 0);
        CHECK(underneathDouble == 0);
    }

    SECTION("unless the mouse passes through it") {
        child.enabled(false).mouseEnabled(false);
        t.window->updateStylesAndLayout();
        doubleClick();
        CHECK(underneath == 2);
        CHECK(underneathDouble == 1);
    }

    SECTION("disabled between the press and the release") {
        child.onClick([&] { ++clicks; });
        t.window->updateStylesAndLayout();
        t.press(10, 10);
        child.enabled(false);
        t.release(10, 10);
        CHECK(clicks == 0);
        CHECK(underneath == 0);
    }
}

// The library disables a scroll bar with nothing to scroll, which isn't shown: it must not take its box's clicks
TEST_CASE("a scroll bar with nothing to scroll lets clicks through", "[div][events][disabled]") {
    const Tree t;
    t.window->skinSet<PivotalSkins>();
    int        clicks       = 0;
    int        doubleClicks = 0;
    t.box->onClick([&] { ++clicks; })
          .onDoubleClick([&] { ++doubleClicks; });
    auto &viewport = t.box->add<Div>().size(50, 50);
    auto &bar      = t.box->add<ScrollBar>(viewport).position(Position::Absolute).left(80).top(0).width(20).height(100);
    t.window->updateStylesAndLayout();
    REQUIRE_FALSE(bar.enabled());

    int x = 0;
    int y = 0;
    bar.localToGlobal(x, y);
    const auto inX = static_cast<float>(x + 10);
    const auto inY = static_cast<float>(y + 50);
    for (int i = 0; i < 2; ++i) {
        t.press(inX, inY);
        t.release(inX, inY);
    }
    CHECK(clicks == 2);
    CHECK(doubleClicks == 1);
}
