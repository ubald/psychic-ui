// A div that ignores the mouse (`mouseEnabled(false)`) is as if it weren't there, but for its children (UB-132).
#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/DragPayload.hpp>
#include <psychic-ui/HitPath.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/Tooltip.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

namespace {
    /**
     * What the mouse did to a div
     */
    struct Counts {
        int  changes{0};
        int  presses{0};
        int  releases{0};
        int  outside{0};
        int  clicks{0};
        int  doubleClicks{0};
        int  menus{0};
        int  wheels{0};
        int  zooms{0};
        int  enters{0};
        bool operator==(const Counts &) const = default;

        void count(Div &div) {
            div.onMouseButtonChange([this] { ++changes; })
               .onMousePress([this] { ++presses; })
               .onMouseRelease([this] { ++releases; })
               .onMouseReleaseOutside([this] { ++outside; })
               .onClick([this] { ++clicks; })
               .onDoubleClick([this] { ++doubleClicks; })
               .onContextMenuRequest([this] { ++menus; })
               .onMouseScroll([this] { ++wheels; })
               .onZoom([this] { ++zooms; })
               .onMouseEnter([this] { ++enters; });
        }
    };

    /**
     * In a 400 x 300 panel at (0, 0): a 200 x 200 div at its corner, and over the whole panel a cover that ignores the
     * mouse, whose 50 x 50 part at its corner doesn't
     */
    struct Covered {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        Div                         &panel{window->appContainer().add<Div>()};
        Div                         &behind{panel.add<Div>()};
        Div                         &cover{panel.add<Div>()};
        Div                         &part{cover.add<Div>()};

        Covered() {
            place(panel, 0, 0, 400, 300);
            place(behind, 0, 0, 200, 200);
            place(cover, 0, 0, 400, 300);
            place(part, 0, 0, 50, 50);
            cover.mouseEnabled(false);
            sys.layout();
        }

        static void place(Div &div, float left, float top, float width, float height) {
            div.position(Position::Absolute).left(left).top(top).width(width).height(height);
        }

        void press(float x, float y, MouseButton button = MouseButton::LEFT, unsigned count = 1) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = true, .clickCount = count});
        }

        void release(float x, float y, MouseButton button = MouseButton::LEFT, unsigned count = 1) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = false, .clickCount = count});
        }

        void click(float x, float y, MouseButton button = MouseButton::LEFT, unsigned count = 1) {
            press(x, y, button, count);
            release(x, y, button, count);
        }

        void wheel(float x, float y) {
            window->handleMouseScroll({.x = x, .y = y, .scrollY = -1});
        }

        /**
         * Everything the mouse does at a point: a move, a double click, a right click, the wheel and a zoom
         */
        void everything(float x, float y) {
            window->handleMouseMove({.x = x, .y = y}, false);
            click(x, y);
            click(x, y, MouseButton::LEFT, 2);
            click(x, y, MouseButton::RIGHT);
            wheel(x, y);
            window->handleZoom({.x = x, .y = y, .scale = 2});
        }

        /**
         * The deepest div on the hit path at this point
         */
        Div *hit(float x, float y) const {
            std::vector<Div *> path{};
            hitPath(window->overlay(), window.get(), x, y, path);
            return path.empty() ? nullptr : path.back();
        }
    };

    // What `everything` does to the div that takes it all
    constexpr Counts all{
        .changes = 6, .presses = 3, .releases = 3, .clicks = 2, .doubleClicks = 1, .menus = 1, .wheels = 1, .zooms = 1, .enters = 1
    };
}

TEST_CASE("the mouse goes through a div that ignores it to the sibling behind it", "[div][mouse][through]") {
    Covered c;
    Counts  behind;
    Counts  cover;
    behind.count(c.behind);
    cover.count(c.cover);

    SECTION("beside its child") {}
    SECTION("with its children ignoring the mouse too") {
        c.place(c.part, 0, 0, 200, 200);
        c.part.mouseEnabled(false);
    }
    SECTION("with mouseChildren off") {
        c.place(c.part, 0, 0, 200, 200);
        c.cover.mouseChildren(false);
    }
    SECTION("over a hidden child") {
        c.place(c.part, 0, 0, 200, 200);
        c.part.visible(false);
    }
    SECTION("disabled itself") {
        c.cover.enabled(false);
    }
    c.sys.layout();
    CHECK(c.hit(100, 100) == &c.behind);
    c.everything(100, 100);
    CHECK(behind == all);
    CHECK(cover == Counts{});
}

TEST_CASE("the mouse goes through a div that ignores it to its parent", "[div][mouse][through]") {
    Covered c;
    Counts  panel;
    Counts  cover;
    panel.count(c.panel);
    cover.count(c.cover);
    CHECK(c.hit(300, 250) == &c.panel);
    c.everything(300, 250); // Nothing behind it there
    CHECK(panel == all);
    CHECK(cover == Counts{});
}

TEST_CASE("the children of a div that ignores the mouse keep it", "[div][mouse][through]") {
    Covered c;
    Counts  behind;
    Counts  part;
    Counts  panel;
    behind.count(c.behind);
    c.sys.layout();
    CHECK(c.hit(20, 20) == &c.part);

    SECTION("one that listens") {
        part.count(c.part);
        panel.count(c.panel);
        c.everything(20, 20);
        CHECK(part == all);
        CHECK(panel.clicks == 0);
    }
    SECTION("one that doesn't: its container's parent hears it, not what is behind") {
        panel.count(c.panel);
        c.everything(20, 20);
        CHECK(panel.clicks == 2);
        CHECK(panel.presses == 3);
        CHECK(panel.menus == 1);
    }
    SECTION("a disabled one") {
        part.count(c.part);
        panel.count(c.panel);
        c.part.enabled(false);
        c.everything(20, 20);
        CHECK(part.clicks == 0);
        CHECK(panel.clicks == 0);
        CHECK(panel.presses == 0);
    }
    SECTION("one in a disabled container (UB-163)") {
        part.count(c.part);
        panel.count(c.panel);
        c.cover.enabled(false);
        c.everything(20, 20);
        CHECK(part.clicks == 0);
        CHECK(panel.clicks == 0);
        CHECK(panel.presses == 0);
    }
    CHECK(behind.presses == 0);
    CHECK(behind.clicks == 0);
    CHECK(behind.doubleClicks == 0);
    CHECK(behind.menus == 0);
    CHECK(behind.wheels == 0);
    CHECK(behind.zooms == 0);
    CHECK(behind.enters == 0);
}

TEST_CASE("a click subscriber on a div that ignores the mouse swallows no press", "[div][mouse][through]") {
    Covered c;
    int     presses = 0;
    c.cover.onClick([] {});
    c.panel.onMousePress([&] { ++presses; });
    c.click(20, 20); // Its child takes it without listening
    c.click(300, 250);
    CHECK(presses == 2);
}

TEST_CASE("a press through a div that ignores the mouse presses and focuses what is behind", "[div][mouse][through][focus]") {
    Covered c;
    c.behind.focusEnabled(true);
    c.cover.focusEnabled(true);
    c.sys.layout();
    c.press(100, 100);
    CHECK(c.behind.pressed());
    CHECK_FALSE(c.cover.pressed());
    CHECK(c.behind.hasFocus());
    CHECK_FALSE(c.cover.hasFocus());
    c.release(100, 100);
    CHECK_FALSE(c.behind.pressed());

    // On its child it is on the way: the press goes through it, as hovering does
    c.press(20, 20);
    CHECK(c.cover.pressed());
    CHECK(c.cover.hasFocus());

    // Another button through it leaves the first one's press alone
    c.press(100, 100, MouseButton::RIGHT);
    CHECK(c.cover.pressed());
    CHECK(c.part.pressed());
    CHECK(c.behind.pressed());
}

TEST_CASE("a press behind a div that ignores the mouse ends there", "[div][mouse][through]") {
    Covered c;
    Counts  behind;
    Counts  part;
    behind.count(c.behind);
    part.count(c.part);
    c.press(100, 100);

    SECTION("released on the child in front") {
        c.release(20, 20);
        CHECK(behind.outside == 0);
        CHECK(part.clicks == 0);
    }
    SECTION("released outside") {
        c.release(300, 250);
        CHECK(behind.outside == 1);
    }
    CHECK(behind.presses == 1);
    CHECK(behind.releases == 1);
    CHECK(behind.clicks == 0);
    CHECK_FALSE(c.behind.pressed());

    // The next one clicks
    c.click(100, 100);
    CHECK(behind.clicks == 1);
}

TEST_CASE("a drag starts from the source behind a div that ignores the mouse", "[div][mouse][through][drag]") {
    Covered c;
    int     started = 0;
    int     clicks  = 0;
    c.behind.dragSource([](const MouseEvent &) { return std::optional{DragPayload{.type = "chip", .label = "Chip"}}; })
            .onDragStart([&] { ++started; })
            .onClick([&] { ++clicks; });
    c.sys.layout();

    SECTION("with the mouse") {
        c.press(100, 100);
        c.window->handleMouseMove({.x = 130, .y = 100}, false);
        c.release(130, 100);
    }
    SECTION("with a finger") {
        c.window->handleTouchPress(100, 100, 1s);
        c.window->updateGestures(1600ms);
        c.window->handleTouchMove(130, 100, 1700ms);
        c.window->handleTouchRelease(130, 100, 1800ms);
    }
    CHECK(started == 1);
    CHECK(clicks == 0);
}

TEST_CASE("a tap goes through a div that ignores the mouse", "[div][mouse][through][touch]") {
    Covered c;
    Counts  behind;
    behind.count(c.behind);
    c.window->handleTouchPress(100, 100, 1s);
    c.window->handleTouchRelease(100, 100, 1050ms);
    CHECK(behind.clicks == 1);
}

TEST_CASE("a scrolling div that ignores the mouse scrolls only from its children", "[div][mouse][through][scroll]") {
    Covered c;
    c.behind.overflow(Overflow::Scroll);
    c.place(c.behind.add<Div>(), 0, 0, 200, 1000);
    c.cover.overflow(Overflow::Scroll);
    auto &tall = c.cover.add<Div>().mouseEnabled(false);
    c.place(tall, 0, 0, 400, 1000);
    c.sys.layout();
    const bool touch = GENERATE(false, true);
    CAPTURE(touch);
    const auto scroll = [&](float x, float y) {
        if (touch) {
            c.window->handleTouchPress(x, y, 1s);
            c.window->handleTouchMove(x, y - 15, 1050ms);
            c.window->handleTouchMove(x, y - 30, 1100ms);
            c.window->handleTouchCancel(1150ms);
        } else {
            c.wheel(x, y);
        }
    };

    scroll(100, 100);
    CHECK(c.behind.scrollY() < 0);
    CHECK(c.cover.scrollY() == 0);

    const int before = c.behind.scrollY();
    scroll(20, 40);
    CHECK(c.behind.scrollY() == before);
    CHECK(c.cover.scrollY() < 0);
}

TEST_CASE("the tooltip is that of what is behind a div that ignores the mouse", "[div][mouse][through][tooltip]") {
    Covered c;
    c.behind.tooltip("behind");
    c.cover.tooltip("cover");
    c.sys.layout();
    c.window->handleMouseMove({.x = 100, .y = 100}, false);
    c.window->updatePopups(1s);
    c.window->updatePopups(2s);
    REQUIRE(c.window->tooltip() != nullptr);
    CHECK(c.window->tooltip()->text() == "behind");
}

TEST_CASE("what is behind a div that ignores the mouse keeps its press from hit slop", "[div][mouse][through][slop]") {
    Covered c;
    int     behind = 0;
    int     beside = 0;
    auto    &other = c.panel.add<Div>();
    c.place(other, 210, 90, 20, 20);
    other.hitSlop(15).onClick([&] { ++beside; });

    SECTION("it takes presses") {
        c.behind.onClick([&] { ++behind; });
        c.sys.layout();
        c.click(197, 100);
        CHECK(behind == 1);
        CHECK(beside == 0);
    }
    SECTION("nothing there does, whatever the div in front listens to") {
        c.cover.onClick([] {});
        c.sys.layout();
        c.click(197, 100);
        CHECK(beside == 1);
    }
}

TEST_CASE("a button that ignores the mouse lets clicks through", "[div][mouse][through]") {
    Covered c;
    int     behind = 0;
    int     clicks = 0;
    auto    &button = c.panel.add<Button>("Go").mouseEnabled(false).onClick([&] { ++clicks; });
    c.place(button, 60, 60, 100, 40);
    c.behind.onClick([&] { ++behind; });
    c.sys.layout();
    c.click(100, 80);
    CHECK(clicks == 0);
    CHECK(behind == 1);
}

TEST_CASE("a leaving div lets clicks through, as it does moves", "[div][mouse][through][exit]") {
    Covered c;
    Counts  behind;
    behind.count(c.behind);
    c.window->reducedMotion(false);
    c.cover.mouseEnabled(true).transition(Property::opacity, Timing{10s});
    c.sys.layout();
    c.click(100, 100);
    CHECK(behind.clicks == 0);

    c.cover.opacity(0);
    c.cover.exit("leaving", nullptr);
    REQUIRE(c.cover.exiting());
    c.click(100, 100);
    CHECK(behind.clicks == 1);
}

TEST_CASE("the wheel doesn't step a focused number stepper that ignores the mouse", "[div][mouse][through][stepper]") {
    Covered c;
    auto    &stepper = c.panel.add<NumberStepper>().value(5);
    c.place(stepper, 60, 60, 100, 30);
    c.sys.layout();
    c.window->requestFocus(&stepper);
    REQUIRE(stepper.hasFocus());
    c.wheel(110, 75);
    REQUIRE(stepper.value() == 4);
    stepper.mouseEnabled(false);
    c.wheel(110, 75);
    CHECK(stepper.value() == 4);
}

TEST_CASE("a popup that ignores the mouse lets it through beside its children", "[div][mouse][through][popup]") {
    Covered c;
    Counts  behind;
    Counts  child;
    behind.count(c.behind);
    auto &popup = c.window->overlay().open<Popup>().mouseEnabled(false).dismissOnOutsidePress(false);
    c.place(popup, 0, 0, 400, 300);
    auto &control = popup.add<Div>();
    c.place(control, 0, 0, 50, 50);
    child.count(control);

    SECTION("to the content") {
        c.sys.layout();
        c.everything(100, 100);
        CHECK(behind == all);
        CHECK(child == Counts{});
        behind = {};
        c.everything(20, 20);
        CHECK(behind.clicks == 0);
        CHECK(child == all);
    }
    SECTION("not when it is modal") {
        popup.modal(true);
        c.sys.layout();
        c.everything(100, 100);
        behind.releases = 0; // Every div under a release hears it, covered or not
        CHECK(behind == Counts{});
        c.everything(20, 20);
        CHECK(child == all);
    }
}
