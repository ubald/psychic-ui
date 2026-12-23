// Fixed bugs, kept as regression tests: C13 and C14 from review-2026-11.md, then the scroll a wider value kept.
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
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
