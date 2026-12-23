// Fixed bugs, kept as regression tests: C13 and C14 from review-2026-11.md, UB-97, then the scroll a wider value kept.
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>
#include "include/core/SkPixmap.h"
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

// C13: the typed value was kept unrounded while the field showed it rounded
TEST_CASE("C13: NumberStepper keeps the value it shows, rounded to its decimals", "[components][inputs][stepper]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    double           last    = 0;
    auto            &stepper = window->appContainer().add<NumberStepper>(0, [&](double value) { last = value; });
    stepper.decimals(0);
    sys.layout();
    window->requestFocus(&stepper, true);
    stepper.text("1.75");
    window->handleKeyPress(Key::ENTER, Mod{});
    sys.layout();
    CHECK(stepper.text() == "2");
    CHECK(stepper.value() == 2);
    CHECK(last == 2);
}

// C14: a step finer than the decimals rounded back to where it started
TEST_CASE("C14: NumberStepper steps down with a step finer than its decimals", "[components][inputs][stepper]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &stepper = window->appContainer().add<NumberStepper>(1);
    stepper.step(0.5).decimals(0);
    sys.layout();
    window->requestFocus(&stepper, true);
    window->handleKeyPress(Key::DOWN, Mod{});
    CHECK(stepper.value() == 0);
    window->handleKeyPress(Key::UP, Mod{});
    CHECK(stepper.value() == 1);
}

// UB-97: leaving the field, or Enter, committed the text shown even when nobody had edited it, rounding the value
TEST_CASE("UB-97: NumberStepper keeps the value of a text nobody edited", "[components][inputs][stepper]") {
    auto                window = std::make_shared<TestWindow>();
    FakeSystemWindow    sys{window, 800, 600};
    std::vector<double> changes;
    auto &stepper = window->appContainer().add<NumberStepper>(0, [&](double value) { changes.push_back(value); });
    auto &next    = window->appContainer().add<NumberStepper>(); // Somewhere for Tab to go
    stepper.decimals(2).sync(12.3456);
    sys.layout();
    window->requestFocus(&stepper, true);
    REQUIRE(stepper.text() == "12.35");

    SECTION("Tab") {
        window->handleKeyPress(Key::TAB, Mod{});
        REQUIRE(next.hasFocus());
        CHECK(stepper.value() == 12.3456);
        CHECK(changes.empty());
    }
    SECTION("Enter") {
        window->handleKeyPress(Key::ENTER, Mod{});
        CHECK(stepper.value() == 12.3456);
        CHECK(changes.empty());
    }
    SECTION("Edited, then put back") {
        window->handleKeyPress(Key::BACKSPACE, Mod{});
        REQUIRE(stepper.text() == "12.3");
        window->handleType("5");
        REQUIRE(stepper.text() == "12.35");
        window->handleKeyPress(Key::TAB, Mod{});
        CHECK(stepper.value() == 12.3456);
        CHECK(changes.empty());
    }
    SECTION("Edited") {
        window->handleKeyPress(Key::BACKSPACE, Mod{});
        window->handleKeyPress(Key::TAB, Mod{});
        CHECK(stepper.value() == 12.3);
        CHECK(changes == std::vector<double>{12.3});
    }
    SECTION("A step emits once") {
        window->handleKeyPress(Key::UP, Mod{});
        CHECK(stepper.value() == 13.35);
        CHECK(changes == std::vector<double>{13.35});
    }
}

// Halfway between two values it can show, 2.5 is shown as 2: a step goes from there
TEST_CASE("NumberStepper steps from the value it shows", "[components][inputs][stepper]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &stepper = window->appContainer().add<NumberStepper>(2.5);
    stepper.decimals(0);
    sys.layout();
    window->requestFocus(&stepper, true);
    REQUIRE(stepper.text() == "2");
    window->handleKeyPress(Key::UP, Mod{});
    CHECK(stepper.value() == 3);
    stepper.value(2.5);
    window->handleKeyPress(Key::DOWN, Mod{});
    CHECK(stepper.value() == 1);
}

// UB-97: what was typed was rounded, then clamped to a bound the decimals can't show: 1.75 was kept, shown as 2
TEST_CASE("UB-97: NumberStepper keeps what is typed or stepped within the bounds it can show",
          "[components][inputs][stepper]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &stepper = window->appContainer().add<NumberStepper>(0);
    const auto       enter   = [&](const char *typed) {
        stepper.text(typed);
        window->handleKeyPress(Key::ENTER, Mod{});
    };
    sys.layout();
    window->requestFocus(&stepper, true);

    SECTION("Typed past them") {
        stepper.decimals(0).range(-1.75, 1.75);
        enter("3");
        CHECK(stepper.value() == 1);
        CHECK(stepper.text() == "1");
        enter("-3");
        CHECK(stepper.value() == -1);
        CHECK(stepper.text() == "-1");
    }
    SECTION("Stepped to them, the button at its bound is disabled") {
        stepper.decimals(0).range(0, 1.75);
        const Div &plus = *stepper.skin()->children().back(); // `.increment`
        CHECK(plus.enabled());
        window->handleKeyPress(Key::UP, Mod{});
        CHECK(stepper.value() == 1);
        CHECK_FALSE(plus.enabled());
        window->handleKeyPress(Key::UP, Mod{});
        CHECK(stepper.value() == 1);
    }
    SECTION("A value set past them by code doesn't go down with a step up") {
        stepper.decimals(0).range(0, 1.75).value(1.75);
        window->handleKeyPress(Key::UP, Mod{});
        CHECK(stepper.value() == 1.75);
        window->handleKeyPress(Key::DOWN, Mod{});
        CHECK(stepper.value() == 1);
    }
    SECTION("Bounds the decimals show are reached, whatever their binary fractions") {
        stepper.decimals(2).range(-0.29, 0.29);
        enter("5");
        CHECK(stepper.value() == 0.29);
        enter("-5");
        CHECK(stepper.value() == -0.29);
        const double tenth = 1 - 0.9; // A little less than 0.1
        stepper.decimals(1).range(0, tenth);
        enter("5");
        CHECK(stepper.value() == tenth);
        CHECK(stepper.text() == "0.1");
    }
    SECTION("With nothing to show between them, they are the bounds") {
        stepper.decimals(0).range(0.2, 0.8);
        enter("5");
        CHECK(stepper.value() == 0.8);
    }
}

namespace {
    /**
     * Where the stepper's value is drawn: the first and last columns of its view whose pixels differ from the view's
     * background, in the window
     */
    std::pair<int, int> inkOf(FakeSystemWindow &sys, NumberStepper &stepper) {
        const Text &view = *stepper.skin()->textView();
        int         left = 0;
        int         top  = 0;
        view.localToGlobal(left, top);
        SkPixmap pixels;
        REQUIRE(sys.surface->peekPixels(&pixels));
        const uint32_t background = *pixels.addr32(left, top);
        int            first      = -1;
        int            last       = -1;
        for (int column = left; column < left + view.getWidth(); ++column) {
            for (int row = top; row < top + view.getHeight(); ++row) {
                if (*pixels.addr32(column, row) != background) {
                    first = first < 0 ? column : first;
                    last  = column;
                    break;
                }
            }
        }
        return {first, last};
    }
}

// A stepper laid out narrow, its value scrolled to show its caret, kept that scroll once it was wide enough: its
// value sat left of its middle, further as it was longer
TEST_CASE("NumberStepper centres its value once it is wide enough, whatever it was laid out at before",
          "[components][inputs][stepper]") {
    for (const double value: {0.0, 180.0, 540.0}) {
        auto             window = std::make_shared<TestWindow>();
        FakeSystemWindow sys{window, 800, 600};
        window->appContainer().alignItems(Align::Start).padding(8);
        auto &row     = window->appContainer().add<Div>().direction(Direction::Row).width(72);
        auto &stepper = row.add<NumberStepper>(value);
        stepper.step(0.1).decimals(1).grow(1);
        sys.layout();
        const Text &view = *stepper.skin()->textView();
        REQUIRE(view.offsetX() > 0.0f); // Narrower than the value, scrolled to its caret at the end

        row.width(360);
        sys.layout();
        CHECK(view.offsetX() == 0.0f);
        const auto [first, last] = inkOf(sys, stepper);
        REQUIRE(first >= 0);
        int left = 0;
        int top  = 0;
        view.localToGlobal(left, top);
        const float middle = static_cast<float>(left) + (static_cast<float>(view.getWidth()) / 2.0f);
        CHECK(std::abs((static_cast<float>(first + last + 1) / 2.0f) - middle) <= 1.0f);
    }
}
