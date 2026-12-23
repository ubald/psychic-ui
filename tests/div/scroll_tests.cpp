// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <memory>
#include "include/core/SkColor.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include <catch2/catch_test_macros.hpp>
#include "../backends/fake_system_window.hpp"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    struct Scrolling {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};

        Div &viewport() {
            return window->appContainer().add<Div>().position(Position::Absolute).left(0).top(0).width(200).height(200).overflow(Overflow::Scroll);
        }

        void wheel(double scrollY) {
            window->handleMouseScroll({.x = 50, .y = 50, .scrollY = scrollY});
        }
    };
}

// C5: Div.cpp doesn't correct the scroll offset when the content shrinks
TEST_CASE("C5: the scroll offset follows content that shrinks", "[div][scroll][!shouldfail]") {
    Scrolling fixture;
    auto     &viewport = fixture.viewport();
    auto     &content  = viewport.add<Div>().width(200).height(1000).shrink(0);
    fixture.sys.layout();
    viewport.scrollBy(0, -800);
    REQUIRE(viewport.scrollY() == -800);
    content.height(100);
    fixture.sys.layout();
    CHECK(viewport.scrollY() == 0);
    fixture.wheel(3);
    CHECK(viewport.scrollY() == 0);
}

// C6: a wheel delta is `Div::wheelStep` window units per step, its fractions kept
TEST_CASE("C6: fractional wheel deltas scroll both ways alike", "[div][scroll]") {
    Scrolling fixture;
    auto     &viewport = fixture.viewport();
    viewport.add<Div>().width(200).height(1000).shrink(0);
    fixture.sys.layout();
    viewport.scrollBy(0, -400);
    fixture.wheel(-0.5);
    const int down = -400 - viewport.scrollY();
    CHECK(down > 0);
    fixture.wheel(0.5);
    CHECK(viewport.scrollY() == -400);
}

TEST_CASE("C6: a wheel notch scrolls three lines", "[div][scroll]") {
    // 48 window units: three 16 px lines
    Scrolling fixture;
    auto     &viewport = fixture.viewport();
    viewport.add<Div>().width(200).height(1000).shrink(0);
    fixture.sys.layout();
    fixture.wheel(-1);
    CHECK(viewport.scrollY() == -48);
    fixture.wheel(1);
    CHECK(viewport.scrollY() == 0);
    // A trackpad's small deltas add up
    for (int i = 0; i < 10; ++i) {
        fixture.wheel(-0.05);
    }
    CHECK(viewport.scrollY() == -24);
}

// C7: every scroller on the path takes the wheel event
TEST_CASE("C7: a wheel event scrolls the innermost scroller only", "[div][scroll][!shouldfail]") {
    Scrolling fixture;
    auto     &outer = fixture.viewport();
    auto     &inner = outer.add<Div>().width(200).height(100).shrink(0).overflow(Overflow::Scroll);
    inner.add<Div>().width(200).height(1000).shrink(0);
    outer.add<Div>().width(200).height(1000).shrink(0);
    fixture.sys.layout();
    fixture.wheel(-3);
    CHECK(inner.scrollY() < 0);
    CHECK(outer.scrollY() == 0);
}

TEST_CASE("a scroller's content draws where it is scrolled to, past the box it was laid out in", "[div][scroll]") {
    // The content shrinks to the viewport's height (no minimum height), its rows overflowing it: what overflows is
    // drawn too
    Scrolling fixture;
    auto     &viewport = fixture.viewport();
    auto     &content  = viewport.add<Div>().width(200);
    constexpr int rows = 10;
    for (int i = 0; i < rows; ++i) {
        content.add<Div>().width(200).height(100).shrink(0).backgroundColor(Color::fromARGB(i % 2 == 0 ? 0xFFFF0000u : 0xFF0000FFu));
    }
    fixture.sys.layout();
    REQUIRE(content.getHeight() < rows * 100);
    REQUIRE(viewport.contentHeight() == rows * 100);

    const auto colorAt = [&fixture](int x, int y) {
        fixture.sys.surface->getCanvas()->clear(SK_ColorBLACK);
        fixture.sys.layout();
        SkPixmap pixmap;
        REQUIRE(fixture.sys.surface->peekPixels(&pixmap));
        return pixmap.getColor(x, y);
    };
    CHECK(colorAt(100, 50) == SK_ColorRED);
    // Rows 7 and 8 in view, far past the content's own box
    viewport.scrollBy(0, -750);
    REQUIRE(viewport.scrollY() == -750);
    CHECK(colorAt(100, 10) == SK_ColorBLUE);  // Row 7, from 700
    CHECK(colorAt(100, 100) == SK_ColorRED);  // Row 8, from 800
    viewport.scrollBy(0, -10000);
    CHECK(colorAt(100, 190) == SK_ColorBLUE); // The last row, at the end
}
