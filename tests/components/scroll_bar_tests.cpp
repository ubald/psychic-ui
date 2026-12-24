#include <memory>
#include <vector>
#include "include/core/SkRect.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "../backends/fake_system_window.hpp"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/components/ScrollBar.hpp>
#include <psychic-ui/components/Scroller.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/skins/base/ScrollBarSkinBase.hpp>
#include <psychic-ui/skins/float/FloatSkins.hpp> // IWYU pragma: keep: skinSet<FloatSkins>(), which include-cleaner misses
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    /**
     * A 200 px viewport over 1000 px of content both ways, and a scroll bar along it, in a window once `attach`ed:
     * its divs are styled there and then, which gives the scroll bar its skin
     */
    struct Scrolled {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        std::shared_ptr<Div>        box{std::make_shared<Div>()};
        Div                        &viewport{
            box->add<Div>().position(Position::Absolute).left(0).top(0).size(200, 200).overflow(Overflow::Scroll)
        };
        Div                        &content{viewport.add<Div>().size(1000, 1000).shrink(0)};
        ScrollBar                  &bar;

        explicit Scrolled(const ScrollDirection direction = ScrollDirection::Vertical) :
            bar(box->add<ScrollBar>(viewport, direction)) {
            box->position(Position::Absolute).left(0).top(0).size(300, 300);
            bar.position(Position::Absolute);
            if (direction == ScrollDirection::Vertical) {
                bar.left(200).top(0).size(10, 200);
            } else {
                bar.left(0).top(200).size(200, 10);
            }
        }

        void attach() const { window->appContainer().add(box); }

        // One frame's styles and layout
        void frame() const { window->updateStylesAndLayout(); }

        // The frames the window asks for: a thumb of a new size is placed with the next one
        void settle() const {
            int frames = 0;
            do {
                frame();
            } while (window->needsFrame() && ++frames < 4);
            CHECK_FALSE(window->needsFrame());
        }

        // How far along its free length the thumb is
        [[nodiscard]] float thumbPosition() const {
            const SkRect track = bar.skin()->trackRect();
            const SkRect thumb = bar.skin()->thumbRect();
            return bar.scrollDirection() == ScrollDirection::Vertical
                   ? (thumb.top() - track.top()) / (track.height() - thumb.height())
                   : (thumb.left() - track.left()) / (track.width() - thumb.width());
        }
    };

    /**
     * Records what the scroll bar tells it
     */
    struct RecordingSkin : ScrollBarSkin {
        struct Update {
            bool  enabled;
            float position;
            float ratio;
        };
        std::vector<Update> updates{};

        void updateScrollBar(const bool enabled, const float position, const float ratio) override {
            updates.push_back({.enabled = enabled, .position = position, .ratio = ratio});
        }
        [[nodiscard]] SkRect trackRect() const override { return SkRect::MakeWH(10, 200); }
        [[nodiscard]] SkRect thumbRect() const override { return SkRect::MakeWH(10, 40); }
    };
}

// UB-111
TEST_CASE("content scrolled before the scroll bar has a skin", "[components][scrollbar]") {
    SECTION("a scroller outside of a window") {
        const auto scroller = std::make_shared<Scroller>(std::make_shared<Div>());
        scroller->viewport()->scrollY(-10);
        scroller->viewport()->scrollX(-10);
        CHECK(scroller->viewport()->scrollY() == -10); // Nothing says yet how far the content goes
        CHECK(scroller->viewport()->scrollX() == -10);
    }
    SECTION("before the first style pass: it stays scrolled, and the thumb follows") {
        const auto direction = GENERATE(ScrollDirection::Vertical, ScrollDirection::Horizontal);
        const Scrolled t{direction};
        t.viewport.scrollX(-400);
        t.viewport.scrollY(-400);
        REQUIRE_FALSE(t.bar.skin());
        t.attach();
        t.settle();
        REQUIRE(t.bar.skin());
        CHECK(t.viewport.scrollX() == -400);
        CHECK(t.viewport.scrollY() == -400);
        CHECK(t.bar.enabled());
        CHECK(t.thumbPosition() == Catch::Approx(0.5f).margin(0.01f));
    }
    SECTION("before the first style pass, further than the content goes: it stops at its end") {
        const Scrolled t;
        t.viewport.scrollY(-5000);
        t.attach();
        t.settle();
        CHECK(t.viewport.scrollY() == -800);
        CHECK(t.thumbPosition() == Catch::Approx(1.0f).margin(0.01f));
    }
    SECTION("before the first style pass, with nothing to scroll: it goes back") {
        const Scrolled t;
        t.content.size(100, 100);
        t.viewport.scrollY(-10);
        t.attach();
        t.settle();
        CHECK(t.viewport.scrollY() == 0);
        CHECK_FALSE(t.bar.enabled());
    }
}

TEST_CASE("a scroll bar in a window without a skin set", "[components][scrollbar]") {
    // Not a TestWindow's, which has the default set
    struct BareWindow : Window {
        BareWindow() : Window("Bare") {}
    };
    const auto window = std::make_shared<BareWindow>();
    // Nor the style manager the other windows share
    window->setStyleManager(std::make_shared<StyleManager>());
    auto &viewport = window->appContainer().add<Div>().position(Position::Absolute).left(0).top(0).size(200, 200).overflow(Overflow::Scroll);
    viewport.add<Div>().size(1000, 1000).shrink(0);
    auto &bar = window->appContainer().add<ScrollBar>(viewport).position(Position::Absolute).left(200).top(0).size(10, 200);
    window->updateStylesAndLayout();
    REQUIRE_FALSE(bar.skin());

    // Scrolled and resized, it still bounds the content
    viewport.scrollY(-5000);
    CHECK(viewport.scrollY() == -800);
    viewport.height(400);
    window->updateStylesAndLayout();
    CHECK(viewport.scrollY() == -600);

    // The mouse on it: no thumb to drag, the wheel scrolls
    window->handleMouseMove({.x = 205, .y = 100}, false);
    window->handleMouseButtonChange({.x = 205, .y = 100, .button = MouseButton::LEFT, .down = true});
    window->handleMouseMove({.x = 205, .y = 20}, false);
    window->handleMouseButtonChange({.x = 205, .y = 20, .button = MouseButton::LEFT, .down = false});
    CHECK(viewport.scrollY() == -600);
    window->handleMouseScroll({.x = 205, .y = 100, .scrollY = 1});
    CHECK(viewport.scrollY() == -552);
}

TEST_CASE("a new scroll bar skin starts where the content is scrolled", "[components][scrollbar]") {
    const auto direction = GENERATE(ScrollDirection::Vertical, ScrollDirection::Horizontal);
    const Scrolled t{direction};
    t.attach();
    t.settle();
    t.viewport.scrollX(-400);
    t.viewport.scrollY(-400);
    t.settle();
    REQUIRE(t.thumbPosition() == Catch::Approx(0.5f).margin(0.01f));
    const auto previous = t.bar.skin();

    SECTION("from another skin set") {
        t.window->skinSet<FloatSkins>();
        t.frame();
        REQUIRE(t.bar.skin() != previous);
        CHECK(t.thumbPosition() == Catch::Approx(0.5f).margin(0.01f));
    }
    SECTION("set by hand") {
        t.bar.skin(std::make_shared<ScrollBarSkinBase>());
        t.frame();
        REQUIRE(t.bar.skin() != previous);
        CHECK(t.thumbPosition() == Catch::Approx(0.5f).margin(0.01f));
    }
    SECTION("set by hand, any skin") {
        const auto skin = std::make_shared<RecordingSkin>();
        t.bar.skin(skin);
        REQUIRE_FALSE(skin->updates.empty());
        CHECK(skin->updates.back().enabled);
        CHECK(skin->updates.back().position == Catch::Approx(0.5f));
        CHECK(skin->updates.back().ratio == Catch::Approx(0.2f));
    }
    CHECK(t.viewport.scrollX() == -400);
    CHECK(t.viewport.scrollY() == -400);
}

TEST_CASE("a scroll bar whose skin is replaced while its thumb is dragged", "[components][scrollbar]") {
    const Scrolled t;
    t.attach();
    t.settle();
    t.viewport.scrollY(-400);
    t.settle();
    // On the thumb, in its middle
    t.window->handleMouseMove({.x = 205, .y = 100}, false);
    t.window->handleMouseButtonChange({.x = 205, .y = 100, .button = MouseButton::LEFT, .down = true});
    t.window->handleMouseMove({.x = 205, .y = 110}, false);
    const int dragged = t.viewport.scrollY();
    REQUIRE(dragged == Catch::Approx(-450).margin(5));

    // Not laid out yet, the new skin can't say where the mouse is along its track
    t.bar.skin(std::make_shared<ScrollBarSkinBase>());
    t.window->handleMouseMove({.x = 205, .y = 112}, false);
    CHECK(t.viewport.scrollY() == dragged);

    // Laid out, the drag goes on
    t.frame();
    t.window->handleMouseMove({.x = 205, .y = 120}, false);
    CHECK(t.viewport.scrollY() == Catch::Approx(-500).margin(5));

    SECTION("by none") {
        t.bar.skin(std::shared_ptr<ScrollBarSkin>{});
        t.window->handleMouseMove({.x = 205, .y = 50}, false);
        CHECK(t.viewport.scrollY() == Catch::Approx(-500).margin(5));
        t.viewport.scrollY(-100);
        CHECK(t.viewport.scrollY() == -100);
    }
    t.window->handleMouseButtonChange({.x = 205, .y = 120, .button = MouseButton::LEFT, .down = false});
}

// UB-129
TEST_CASE("the scroll bar goes from the scroller's origin to its content's end", "[components][scrollbar]") {
    const auto     direction = GENERATE(ScrollDirection::Vertical, ScrollDirection::Horizontal);
    const bool     vertical  = direction == ScrollDirection::Vertical;
    const Scrolled t{direction};
    t.content.position(Position::Absolute).left(0).top(0);
    t.attach();
    t.settle();
    const auto scrolled = [&] { return vertical ? t.viewport.scrollY() : t.viewport.scrollX(); };
    const auto end      = [&] { vertical ? t.bar.scrollPercentY(1.0f) : t.bar.scrollPercentX(1.0f); };
    end();
    REQUIRE(scrolled() == -800);

    // 300 px of the content go before the origin: scrolled too far then, it comes back to the end
    t.content.left(-300).top(-300);
    t.settle();
    CHECK(scrolled() == -500);
    CHECK(t.thumbPosition() == Catch::Approx(1.0f).margin(0.01f));
    end();
    CHECK(scrolled() == -500);

    // As much of it in view as fits: nothing to scroll
    t.content.left(-800).top(-800);
    t.settle();
    CHECK(scrolled() == 0);
    CHECK_FALSE(t.bar.enabled());
}
