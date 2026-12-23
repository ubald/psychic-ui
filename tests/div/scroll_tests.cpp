// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <memory>
#include "include/core/SkColor.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRect.h"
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

// UB-102: what a div clips is no part of its ancestors' content, only its own box is
TEST_CASE("content a child clips adds nothing to a scroller around it", "[div][scroll][bounds]") {
    Scrolling fixture;
    auto     &viewport = fixture.viewport().column();
    // Neither directly nor through a div that doesn't clip
    auto     &wrapper  = viewport.add<Div>().column().width(200).shrink(0);
    auto     &clipping = wrapper.add<Div>().width(200).height(80).shrink(0);

    SECTION("hidden, taller and wider") {
        clipping.overflow(Overflow::Hidden).add<Div>().width(900).height(800).shrink(0);
        fixture.sys.layout();
        CHECK(clipping.contentWidth() == 900);
        CHECK(clipping.contentHeight() == 800);
    }
    SECTION("scrolled, taller and wider") {
        clipping.overflow(Overflow::Scroll).add<Div>().width(900).height(800).shrink(0);
        fixture.sys.layout();
        CHECK(clipping.contentWidth() == 900);
        CHECK(clipping.contentHeight() == 800);
    }
    SECTION("hidden, sticking out above and to the left") {
        clipping.overflow(Overflow::Hidden).add<Div>().position(Position::Absolute).left(-300).top(-400).width(350).height(450);
        fixture.sys.layout();
        CHECK(clipping.boundsLeft() == -300);
        CHECK(clipping.boundsTop() == -400);
    }
    SECTION("hidden, clipped twice") {
        clipping.overflow(Overflow::Hidden).column()
                .add<Div>().width(200).height(60).shrink(0).overflow(Overflow::Scroll)
                .add<Div>().width(900).height(800).shrink(0);
        fixture.sys.layout();
        CHECK(clipping.contentHeight() == 80);
    }

    CHECK(wrapper.contentWidth() == 200);
    CHECK(wrapper.contentHeight() == 80);
    CHECK(viewport.contentWidth() == 200);
    CHECK(viewport.contentHeight() == 200);
    CHECK_FALSE(viewport.scrollBy(-100, -100));
    CHECK(viewport.scrollX() == 0);
    CHECK(viewport.scrollY() == 0);
}

TEST_CASE("a scroller in a scrolling page: each scrolls its own content", "[div][scroll][bounds]") {
    Scrolling fixture;
    auto     &page  = fixture.viewport().column();
    page.add<Div>().width(200).height(150).shrink(0).backgroundColor(Color::fromARGB(0xFF00FF00u));
    auto     &inner = page.add<Div>().column().width(200).height(100).shrink(0).overflow(Overflow::Scroll);
    page.add<Div>().width(200).height(100).shrink(0).backgroundColor(Color::fromARGB(0xFFFFFFFFu));
    // The rows overflow their content, which shrinks to the inner scroller's height
    auto     &rows    = inner.add<Div>().column().width(200);
    int       clicked = -1;
    constexpr int count = 10;
    for (int i = 0; i < count; ++i) {
        rows.add<Div>().width(200).height(50).shrink(0)
            .backgroundColor(Color::fromARGB(i % 2 == 0 ? 0xFFFF0000u : 0xFF0000FFu))
            .onClick([&clicked, i] { clicked = i; });
    }
    fixture.sys.layout();
    REQUIRE(inner.contentHeight() == count * 50);
    CHECK(page.contentHeight() == 350);

    const auto colorAt = [&fixture](int x, int y) {
        fixture.sys.surface->getCanvas()->clear(SK_ColorBLACK);
        fixture.sys.layout();
        SkPixmap pixmap;
        REQUIRE(fixture.sys.surface->peekPixels(&pixmap));
        return pixmap.getColor(x, y);
    };
    const auto click = [&fixture](float x, float y) {
        fixture.window->handleMouseButtonChange({.x = x, .y = y, .button = MouseButton::LEFT, .down = true});
        fixture.window->handleMouseButtonChange({.x = x, .y = y, .button = MouseButton::LEFT, .down = false});
    };

    // The page ends with its last child: the inner scroller is at 0 to 100 then, the last child under it
    page.scrollBy(0, -10000);
    CHECK(page.scrollY() == -150);
    CHECK(colorAt(100, 25) == SK_ColorRED);
    CHECK(colorAt(100, 75) == SK_ColorBLUE);
    CHECK(colorAt(100, 101) == SK_ColorWHITE);
    CHECK(colorAt(100, 199) == SK_ColorWHITE);
    click(100, 75);
    CHECK(clicked == 1);

    // The inner scroller reaches the end of its own content, painted and hit where it is
    rows.children().back()->scrollIntoView(SkRect::MakeWH(200, 50));
    CHECK(inner.scrollY() == -400);
    CHECK(page.scrollY() == -150);
    CHECK_FALSE(inner.scrollBy(0, -100));
    CHECK(colorAt(100, 25) == SK_ColorRED);  // Row 8
    CHECK(colorAt(100, 75) == SK_ColorBLUE); // Row 9
    click(100, 75);
    CHECK(clicked == 9);

    // Out of the inner scroller, its rows aren't hit
    clicked = -1;
    click(100, 125);
    CHECK(clicked == -1);
}

TEST_CASE("the bounds follow overflow changed at run time", "[div][scroll][bounds]") {
    Scrolling fixture;
    auto     &viewport = fixture.viewport().column();
    auto     &wrapper  = viewport.add<Div>().column().width(200).shrink(0);
    auto     &box      = wrapper.add<Div>().column().width(200).height(80).shrink(0);
    int       clicks   = 0;
    auto     &content  = box.add<Div>().width(200).height(800).shrink(0)
                            .backgroundColor(Color::fromARGB(0xFFFF0000u))
                            .onClick([&clicks] { ++clicks; });

    // Nothing moves and no size changes, only what shows of the content, is hit and is scrolled to
    const auto check = [&](const bool clips) {
        fixture.sys.surface->getCanvas()->clear(SK_ColorBLACK);
        fixture.sys.layout();
        CHECK(box.getHeight() == 80);
        CHECK(content.getHeight() == 800);
        CHECK(box.contentHeight() == 800);
        CHECK(wrapper.contentHeight() == (clips ? 80 : 800));
        CHECK(viewport.contentHeight() == (clips ? 200 : 800));

        SkPixmap pixmap;
        REQUIRE(fixture.sys.surface->peekPixels(&pixmap));
        CHECK(pixmap.getColor(100, 40) == SK_ColorRED);
        CHECK((pixmap.getColor(100, 120) == SK_ColorRED) == !clips);

        clicks = 0;
        fixture.window->handleMouseButtonChange({.x = 100, .y = 120, .button = MouseButton::LEFT, .down = true});
        fixture.window->handleMouseButtonChange({.x = 100, .y = 120, .button = MouseButton::LEFT, .down = false});
        CHECK(clicks == (clips ? 0 : 1));
    };

    check(false);
    box.overflow(Overflow::Hidden);
    check(true);
    box.overflow(Overflow::Visible);
    check(false);
    box.overflow(Overflow::Scroll);
    check(true);
    box.overflow(Overflow::Hidden);
    check(true);
}

TEST_CASE("a clipping div out of its parent's box draws, and what it clips doesn't", "[div][scroll][bounds]") {
    // The parent is culled by its bounds, which take in the clipping child's box
    Scrolling fixture;
    auto     &viewport = fixture.viewport().column();
    auto     &parent   = viewport.add<Div>().width(200).height(10).shrink(0);
    auto     &clipping = parent.add<Div>().position(Position::Absolute).left(0).top(500).width(200).height(100).overflow(Overflow::Hidden);
    clipping.add<Div>().position(Position::Absolute).left(0).top(-300).width(200).height(1000).backgroundColor(Color::fromARGB(0xFFFF0000u));
    fixture.sys.layout();
    CHECK(viewport.contentHeight() == 600);

    viewport.scrollBy(0, -10000);
    CHECK(viewport.scrollY() == -400);
    fixture.sys.surface->getCanvas()->clear(SK_ColorBLACK);
    fixture.sys.layout();
    SkPixmap pixmap;
    REQUIRE(fixture.sys.surface->peekPixels(&pixmap));
    CHECK(pixmap.getColor(100, 50) != SK_ColorRED);
    CHECK(pixmap.getColor(100, 101) == SK_ColorRED);
    CHECK(pixmap.getColor(100, 199) == SK_ColorRED);
}
