#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;
using namespace std::chrono_literals;

namespace {
    struct RenderWindow : Window {
        RenderWindow() : Window("borders") {}
        using Div::render;
    };

    // A window without stylesheets, rendered over white into a raster surface, with a 100 px box in its middle
    struct Scene {
        std::shared_ptr<RenderWindow> window = std::make_shared<RenderWindow>();
        sk_sp<SkSurface>              surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(200, 200));
        Div                           *box{nullptr};

        Scene() {
            window->setStyleManager(std::make_shared<StyleManager>());
            window->setWindowSize(200, 200);
            box = &window->appContainer().add<Div>().position(Position::Absolute).left(50).top(50).size(100, 100);
        }

        void render() {
            window->updateStylesAndLayout();
            surface->getCanvas()->clear(SK_ColorWHITE);
            window->render(surface->getCanvas());
        }

        // The rendered color at a point of the box, in its own coordinates
        [[nodiscard]] SkColor at(int x, int y) const {
            int globalX = 0;
            int globalY = 0;
            box->localToGlobal(globalX, globalY, x, y);
            SkPixmap pixmap;
            REQUIRE(surface->peekPixels(&pixmap));
            return pixmap.getColor(globalX, globalY);
        }
    };

    bool near(SkColor color, unsigned r, unsigned g, unsigned b) {
        auto close = [](unsigned a, unsigned b) { return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= 2; };
        return close(SkColorGetR(color), r) && close(SkColorGetG(color), g) && close(SkColorGetB(color), b);
    }

    bool white(SkColor color) { return near(color, 255, 255, 255); }
    bool red(SkColor color) { return near(color, 255, 0, 0); }
    bool green(SkColor color) { return near(color, 0, 255, 0); }
    bool blue(SkColor color) { return near(color, 0, 0, 255); }
}

TEST_CASE("a rounded div draws only the sides that have a border", "[div][border]") {
    Scene scene;
    scene.box->borderRadius(20).borderColor(argb(0xFFFF0000));

    SECTION("one side, without a background") {
        scene.box->borderLeft(4);
        scene.render();
        CHECK(red(scene.at(1, 50)));
        CHECK(red(scene.at(3, 50)));
        CHECK(white(scene.at(5, 50)));
        CHECK(white(scene.at(99, 50))); // No hairline on the other sides
        CHECK(white(scene.at(98, 50)));
        CHECK(white(scene.at(50, 0)));
        CHECK(white(scene.at(50, 99)));
    }

    SECTION("one side, over a background that reaches the other edges") {
        scene.box->borderRight(4).backgroundColor(argb(0xFF0000FF));
        scene.render();
        CHECK(red(scene.at(98, 50)));
        CHECK(blue(scene.at(94, 50)));
        CHECK(blue(scene.at(0, 50)));
        CHECK(blue(scene.at(50, 0)));
        CHECK(blue(scene.at(50, 99)));
    }

    SECTION("the side thins out along the rounded corner, as CSS's does") {
        scene.box->borderLeft(4);
        scene.render();
        // At 10 px from the top, the outer curve is 2.7 px in and the inner one (16 by 20) 6.1 px in
        CHECK(white(scene.at(1, 10)));
        CHECK(red(scene.at(4, 10)));
        CHECK(white(scene.at(8, 10)));
        CHECK(white(scene.at(10, 1))); // Nothing along the top
    }

    SECTION("equal sides set one by one") {
        scene.box->borderHorizontal(3).borderVertical(3);
        scene.render();
        CHECK(red(scene.at(1, 50)));
        CHECK(red(scene.at(98, 50)));
        CHECK(red(scene.at(50, 1)));
        CHECK(red(scene.at(50, 98)));
        CHECK(white(scene.at(50, 50)));
    }

    SECTION("sides of their own colors") {
        scene.box->borderLeft(4).borderTop(4).borderLeftColor(argb(0xFF00FF00));
        scene.render();
        CHECK(green(scene.at(1, 50)));
        CHECK(red(scene.at(50, 1)));
        CHECK(white(scene.at(98, 50)));
        CHECK(white(scene.at(50, 98)));
    }
}

TEST_CASE("a rounded div doesn't draw a side without a color", "[div][border]") {
    Scene scene;
    scene.box->borderRadius(20).borderLeft(4).borderLeftColor(argb(0xFF00FF00)).borderRight(4);
    scene.render();
    CHECK(green(scene.at(1, 50)));
    CHECK(white(scene.at(97, 50)));
    CHECK(white(scene.at(99, 50)));
}

TEST_CASE("a thick border leaves the opposite rounded corners to their adjacent sides", "[div][border]") {
    Scene scene;
    scene.box->antiAlias(false).borderRadius(40).border(2).borderColor(argb(0xFFFF0000));
    const Color thick    = argb(0xFF0000FF);
    const Color opposite = argb(0xFF00FF00);

    SECTION("thick top") {
        scene.box->borderTop(30).borderTopColor(thick).borderBottomColor(opposite);
        scene.render();
        CHECK(blue(scene.at(50, 29)));
        CHECK(green(scene.at(12, 88)));
        CHECK(red(scene.at(9, 84)));
        CHECK(green(scene.at(84, 90)));
        CHECK(red(scene.at(90, 84)));
    }
    SECTION("thick bottom") {
        scene.box->borderBottom(30).borderBottomColor(thick).borderTopColor(opposite);
        scene.render();
        CHECK(blue(scene.at(50, 70)));
        CHECK(green(scene.at(12, 11)));
        CHECK(red(scene.at(9, 15)));
        CHECK(green(scene.at(84, 9)));
        CHECK(red(scene.at(90, 15)));
    }
    SECTION("thick left") {
        scene.box->borderLeft(30).borderLeftColor(thick).borderRightColor(opposite);
        scene.render();
        CHECK(blue(scene.at(29, 50)));
        CHECK(green(scene.at(88, 12)));
        CHECK(red(scene.at(84, 9)));
        CHECK(green(scene.at(90, 84)));
        CHECK(red(scene.at(84, 90)));
    }
    SECTION("thick right") {
        scene.box->borderRight(30).borderRightColor(thick).borderLeftColor(opposite);
        scene.render();
        CHECK(blue(scene.at(70, 50)));
        CHECK(green(scene.at(11, 12)));
        CHECK(red(scene.at(15, 9)));
        CHECK(green(scene.at(9, 84)));
        CHECK(red(scene.at(15, 90)));
    }
}

TEST_CASE("a side beside a missing border owns the whole rounded corner", "[div][border]") {
    Scene scene;
    scene.box->size(132, 76).antiAlias(false).borderRadius(35).borderHorizontal(2).borderTop(24)
        .borderLeftColor(argb(0xFFFF0000)).borderRightColor(argb(0xFF00FF00)).borderTopColor(argb(0xFF0000FF));
    scene.render();
    CHECK(red(scene.at(9, 64)));
    CHECK(green(scene.at(122, 64)));
    CHECK(white(scene.at(66, 75)));
    // At the top left the join follows the ratio of the two widths (2 to 24).
    CHECK(blue(scene.at(2, 24)));
    CHECK(red(scene.at(2, 31)));
}

TEST_CASE("unequal sides of different colors cover the rounded band exactly once", "[div][border]") {
    const int top = GENERATE(13, 74); // At 74 the top and bottom meet.
    CAPTURE(top);
    Scene solid;
    Scene split;
    for (Scene *scene: {&solid, &split}) {
        scene->box->size(132, 76).antiAlias(false).borderRadiusTopRight(35).borderRadiusTopLeft(4)
            .borderLeft(10).borderTop(top).borderRight(3).borderBottom(2).borderColor(argb(0x80FF0000));
    }
    split.box->borderTopColor(argb(0x8000FF00)).borderRightColor(argb(0x80FFFF00)).borderBottomColor(argb(0x80000000));
    solid.render();
    split.render();

    // All four colors have the same alpha and no blue. Over white, a gap raises blue and a second coat lowers it.
    SkPixmap band;
    SkPixmap sides;
    REQUIRE(solid.surface->peekPixels(&band));
    REQUIRE(split.surface->peekPixels(&sides));
    int different = 0;
    for (int y = 0; y < band.height(); ++y) {
        for (int x = 0; x < band.width(); ++x) {
            different += SkColorGetB(band.getColor(x, y)) != SkColorGetB(sides.getColor(x, y)) ? 1 : 0;
        }
    }
    CHECK(different == 0);
}

// region Equal widths

TEST_CASE("sides of the same width are drawn in their own colors", "[div][border]") {
    const float radius = GENERATE(0.0f, 20.0f);
    CAPTURE(radius);
    Scene scene;
    scene.box->border(4).borderRadius(radius);

    // In the middle of the sides
    const auto left   = [&] { return scene.at(2, 50); };
    const auto top    = [&] { return scene.at(50, 2); };
    const auto right  = [&] { return scene.at(98, 50); };
    const auto bottom = [&] { return scene.at(50, 98); };

    SECTION("one side's color") {
        scene.box->borderColor(argb(0xFF00FF00)).borderLeftColor(argb(0xFFFF0000));
        scene.render();
        CHECK(red(left()));
        CHECK(green(top()));
        CHECK(green(right()));
        CHECK(green(bottom()));
        CHECK(white(scene.at(50, 50)));
        CHECK(white(scene.at(5, 50))); // As wide as the layout's
        CHECK(white(scene.at(94, 50)));
    }

    SECTION("a side's color wins over its axis'") {
        scene.box->borderHorizontalColor(argb(0xFF0000FF)).borderVerticalColor(argb(0xFFFF0000)).borderTopColor(argb(0xFF00FF00));
        scene.render();
        CHECK(blue(left()));
        CHECK(green(top()));
        CHECK(blue(right()));
        CHECK(red(bottom()));
    }

    SECTION("only side colors: the sides without one aren't drawn") {
        scene.box->borderLeftColor(argb(0xFFFF0000)).borderTopColor(argb(0xFF00FF00));
        scene.render();
        CHECK(red(left()));
        CHECK(green(top()));
        CHECK(white(right()));
        CHECK(white(bottom()));
    }

    SECTION("a transparent side shows the background") {
        scene.box->backgroundColor(argb(0xFF0000FF)).borderColor(argb(0xFF00FF00)).borderRightColor(argb(0x00000000));
        scene.render();
        CHECK(green(left()));
        CHECK(green(top()));
        CHECK(blue(right()));
        CHECK(blue(scene.at(99, 50))); // To the border box's edge
        CHECK(green(bottom()));
    }

    SECTION("nothing is drawn outside the border box") {
        scene.box->borderColor(argb(0xFF00FF00)).borderLeftColor(argb(0xFFFF0000));
        scene.render();
        int outside = 0;
        for (int i = -2; i < 102; ++i) {
            for (const SkColor color: {scene.at(i, -1), scene.at(i, 100), scene.at(-1, i), scene.at(100, i)}) {
                outside += white(color) ? 0 : 1;
            }
        }
        CHECK(outside == 0);
    }
}

TEST_CASE("sides of their own colors meet on a corner's diagonal", "[div][border]") {
    const bool antiAlias = GENERATE(false, true);
    CAPTURE(antiAlias);
    Scene scene;
    scene.box->antiAlias(antiAlias).borderColor(argb(0xFF00FF00)).borderLeftColor(argb(0xFFFF0000));

    SECTION("square") {
        scene.box->border(4);
        scene.render();
        CHECK(red(scene.at(0, 2)));
        CHECK(green(scene.at(2, 0)));
        CHECK(red(scene.at(0, 97)));
        CHECK(green(scene.at(2, 99)));
        CHECK(green(scene.at(98, 1))); // No seam between two sides of one color
        CHECK(green(scene.at(98, 98)));
    }

    // Halfway along a 20 px corner, the 4 px band crosses the diagonal from 5.9 to 8.7 px in

    SECTION("rounded") {
        scene.box->borderRadius(20).border(4);
        scene.render();
        CHECK(red(scene.at(5, 9)));
        CHECK(green(scene.at(9, 5)));
        CHECK(red(scene.at(5, 90)));
        CHECK(green(scene.at(9, 94)));
        CHECK(green(scene.at(92, 7))); // No seam between two sides of one color
        CHECK(green(scene.at(92, 92)));
    }

    SECTION("rounded, beside a side without a width") {
        scene.box->borderRadius(20).borderHorizontal(4).borderTop(4);
        scene.render();
        CHECK(red(scene.at(5, 9)));
        CHECK(green(scene.at(9, 5)));
        CHECK(green(scene.at(92, 7)));
        CHECK(white(scene.at(50, 98)));
    }

    SECTION("a pill, whose ends are all corner") {
        scene.box->height(28).borderRadius(14).border(4);
        scene.render();
        CHECK(red(scene.at(1, 14)));
        CHECK(red(scene.at(3, 9)));
        CHECK(green(scene.at(9, 3)));
        CHECK(red(scene.at(3, 18)));
        CHECK(green(scene.at(9, 24)));
        CHECK(green(scene.at(98, 14)));
        CHECK(green(scene.at(50, 1)));
        CHECK(green(scene.at(50, 26)));
        CHECK(white(scene.at(50, 14)));
    }
}

TEST_CASE("equal sides of one color are a single stroke", "[div][border]") {
    const float radius = GENERATE(0.0f, 20.0f);
    CAPTURE(radius);
    Scene scene;
    scene.box->border(3).borderRadius(radius).antiAlias(true).backgroundColor(argb(0xFF0000FF));

    // Translucent, so that drawing any of it twice would show
    const Color color = argb(0x80FF0000);

    SECTION("the border's") {
        scene.box->borderColor(color);
    }
    SECTION("the sides'") {
        scene.box->borderLeftColor(color).borderRightColor(color).borderTopColor(color).borderBottomColor(color);
    }
    SECTION("the axes', over the border's") {
        scene.box->borderColor(argb(0xFF00FF00)).borderHorizontalColor(color).borderVerticalColor(color);
    }
    scene.render();

    // The background, then a stroke centered on the border
    const auto   expected = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(200, 200));
    SkCanvas    *canvas   = expected->getCanvas();
    const SkRect line     = SkRect::MakeXYWH(50, 50, 100, 100).makeInset(1.5f, 1.5f);
    SkPaint      paint;
    paint.setAntiAlias(true);
    paint.setColor(0xFF0000FF);
    canvas->clear(SK_ColorWHITE);
    if (radius > 0) {
        canvas->drawRoundRect(line, radius, radius, paint);
    } else {
        canvas->drawRect(SkRect::MakeXYWH(50, 50, 100, 100), paint);
    }
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(3);
    paint.setColor(color.argb());
    if (radius > 0) {
        canvas->drawRoundRect(line, radius, radius, paint);
    } else {
        canvas->drawRect(line, paint);
    }

    SkPixmap painted;
    SkPixmap wanted;
    REQUIRE(scene.surface->peekPixels(&painted));
    REQUIRE(expected->peekPixels(&wanted));
    int different = 0;
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            different += painted.getColor(x, y) != wanted.getColor(x, y) ? 1 : 0;
        }
    }
    CHECK(different == 0);
}

TEST_CASE("a side's color is painted as it transitions", "[div][border][animation]") {
    const float radius = GENERATE(0.0f, 20.0f);
    CAPTURE(radius);
    Scene       scene;
    const Color from = argb(0xFF00FF00);
    const Color to   = argb(0xFFFF0000);
    scene.box->border(4).borderRadius(radius).borderColor(from).borderLeftColor(from);
    scene.render();
    CHECK(green(scene.at(2, 50)));
    scene.box->transition(Property::borderLeftColor, Timing{100ms, Ease::Linear}); // Once it is there, not as it appears
    scene.window->updateAnimations(0ms);

    // Away from the others' color, then back to it
    auto start = 0ms;
    for (const Color target: {to, from}) {
        scene.box->borderLeftColor(target);
        scene.render();
        SkColor previous = scene.at(2, 50);
        for (const auto elapsed: {25ms, 50ms, 75ms}) {
            CAPTURE(elapsed.count());
            scene.window->updateAnimations(start + elapsed);
            scene.render();
            const SkColor painted = scene.at(2, 50);
            const SkColor blend   = scene.box->computedStyle().borderLeftColor().argb();
            CHECK(near(painted, SkColorGetR(blend), SkColorGetG(blend), SkColorGetB(blend)));
            CHECK(painted != previous);
            CHECK_FALSE(red(painted));
            CHECK_FALSE(green(painted));
            CHECK(green(scene.at(98, 50)));
            CHECK(green(scene.at(50, 2)));
            previous = painted;
        }
        start += 100ms;
        scene.window->updateAnimations(start);
        scene.render();
        CHECK(scene.at(2, 50) == target.argb());
        CHECK_FALSE(scene.box->transitioning());
    }
}

// endregion

// region Unequal widths on a square div

namespace {
    struct Line {
        float   width{0};
        SkColor color{SK_ColorRED};
    };

    // Left, right, top, bottom: the order they are painted in, so the last one over a corner owns it
    using Sides = std::array<Line, 4>;

    void setSides(Div &div, const Sides &sides) {
        const auto &[left, right, top, bottom] = sides;
        div.borderLeft(left.width).borderRight(right.width).borderTop(top.width).borderBottom(bottom.width)
            .borderLeftColor(argb(left.color)).borderRightColor(argb(right.color))
            .borderTopColor(argb(top.color)).borderBottomColor(argb(bottom.color));
    }

    // A box of 100 by 60 px at (50, 50), painted over white through a matrix
    struct SquareScene {
        static constexpr int size = 420;

        Scene            scene;
        sk_sp<SkSurface> surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(size, size));
        SkRect           rect    = SkRect::MakeXYWH(50, 50, 100, 60);

        SquareScene() {
            scene.box->size(100, 60);
        }

        void render(const SkMatrix &matrix = SkMatrix::I()) {
            scene.window->updateStylesAndLayout();
            SkCanvas *canvas = surface->getCanvas();
            canvas->clear(SK_ColorWHITE);
            canvas->save();
            canvas->concat(matrix);
            scene.window->render(canvas);
            canvas->restore();
        }

        [[nodiscard]] SkColor pixel(int x, int y) const {
            SkPixmap pixmap;
            REQUIRE(surface->peekPixels(&pixmap));
            return pixmap.getColor(x, y);
        }
    };

    // The pixels whose centers a rectangle holds (one on its left or top edge is out, on its right or bottom edge in)
    SkIRect pixels(const SkMatrix &matrix, const SkRect &rect) {
        const auto   edge   = [](float value) { return static_cast<int>(std::floor(value + 0.5f)); };
        const SkRect mapped = matrix.mapRect(rect);
        return SkIRect::MakeLTRB(edge(mapped.left()), edge(mapped.top()), edge(mapped.right()), edge(mapped.bottom()));
    }

    struct Wrong {
        int inside{0};
        int outside{0};
    };

    // How many pixels differ from the sides painted as whole bands of the box, up to its corners and no further
    Wrong wrongPixels(const SquareScene &square, const Sides &sides, const SkMatrix &matrix) {
        const SkRect                &rect = square.rect;
        const std::array<SkIRect, 4> bands{
            pixels(matrix, SkRect::MakeLTRB(rect.left(), rect.top(), rect.left() + sides[0].width, rect.bottom())),
            pixels(matrix, SkRect::MakeLTRB(rect.right() - sides[1].width, rect.top(), rect.right(), rect.bottom())),
            pixels(matrix, SkRect::MakeLTRB(rect.left(), rect.top(), rect.right(), rect.top() + sides[2].width)),
            pixels(matrix, SkRect::MakeLTRB(rect.left(), rect.bottom() - sides[3].width, rect.right(), rect.bottom()))
        };
        const SkIRect box = pixels(matrix, rect);
        SkPixmap      pixmap;
        REQUIRE(square.surface->peekPixels(&pixmap));
        Wrong wrong;
        for (int y = 0; y < SquareScene::size; ++y) {
            for (int x = 0; x < SquareScene::size; ++x) {
                SkColor expected = SK_ColorWHITE;
                for (std::size_t i = 0; i < bands.size(); ++i) {
                    if (sides.at(i).width > 0 && bands.at(i).contains(x, y)) {
                        expected = sides.at(i).color;
                    }
                }
                if (pixmap.getColor(x, y) != expected) {
                    ++(box.contains(x, y) ? wrong.inside : wrong.outside);
                }
            }
        }
        return wrong;
    }

    constexpr Line none{};

    // One side, two adjacent, two opposite, three and four unequal ones; of one color and of their own
    const std::vector<Sides> sideCases{
        Sides{Line{1}, none, none, none},
        Sides{none, Line{1}, none, none},
        Sides{none, none, Line{1}, none},
        Sides{none, none, none, Line{1}},
        Sides{none, none, none, Line{12}},
        Sides{Line{1}, none, Line{1}, none},
        Sides{none, Line{9, SK_ColorGREEN}, none, Line{4, SK_ColorBLUE}},
        Sides{Line{1}, Line{1}, none, none},
        Sides{none, none, Line{1, SK_ColorGREEN}, Line{7, SK_ColorBLUE}},
        Sides{Line{3}, Line{3}, Line{3}, none},
        Sides{Line{1}, Line{2}, Line{3}, Line{4}},
        Sides{Line{1, SK_ColorRED}, Line{12, SK_ColorGREEN}, Line{5, SK_ColorBLUE}, Line{20, SK_ColorBLACK}},
        Sides{Line{1.5f, SK_ColorRED}, Line{2.5f, SK_ColorGREEN}, Line{0.75f, SK_ColorBLUE}, Line{1, SK_ColorBLACK}}
    };
}

TEST_CASE("unequal sides of a square div fill its corners and nothing outside it", "[div][border]") {
    const auto  index = GENERATE(range(std::size_t{0}, sideCases.size()));
    const Sides sides = sideCases.at(index);
    const float ratio = GENERATE(1.0f, 1.5f, 2.0f);
    CAPTURE(index, ratio);
    SquareScene square;
    setSides(*square.scene.box, sides);
    SkMatrix matrix = SkMatrix::Scale(ratio, ratio);

    SECTION("in place") {}
    SECTION("of a fractional size, which the layout rounds up") {
        square.scene.box->size(99.25f, 59.5f);
    }
    SECTION("at a fractional position, which the layout rounds up") {
        square.scene.box->left(49.25f).top(49.5f);
    }
    SECTION("between two pixels") {
        square.scene.box->translateX(0.5f).translateY(-0.25f);
        matrix.preTranslate(0.5f, -0.25f);
    }
    SECTION("scaled down, as a popup entering") {
        square.scene.box->scale(0.97f);
        matrix.preTranslate(100, 80).preScale(0.97f, 0.97f).preTranslate(-100, -80);
    }
    SECTION("scaled up unevenly") {
        square.scene.box->scaleX(1.3f).scaleY(1.1f);
        matrix.preTranslate(100, 80).preScale(1.3f, 1.1f).preTranslate(-100, -80);
    }

    square.render(SkMatrix::Scale(ratio, ratio));
    const auto [inside, outside] = wrongPixels(square, sides, matrix);
    CHECK(inside == 0);
    CHECK(outside == 0);
}

TEST_CASE("a hairline under a row is as long as the row", "[div][border]") {
    struct Expected {
        float ratio;
        int   top;
        int   bottom;
    };
    // The row's bottom edge is at 110: at 1.5, 163.5 to 165 holds one pixel's center past its top edge
    const auto [ratio, top, bottom] = GENERATE(Expected{1, 109, 110}, Expected{1.5f, 164, 165}, Expected{2, 218, 220});
    CAPTURE(ratio);
    SquareScene square;
    square.scene.box->borderBottom(1).borderColor(argb(SK_ColorRED));
    square.render(SkMatrix::Scale(ratio, ratio));

    const int left  = static_cast<int>(50 * ratio);
    const int right = static_cast<int>(150 * ratio);
    for (int y = top; y < bottom; ++y) {
        CAPTURE(y);
        CHECK(red(square.pixel(left, y)));
        CHECK(red(square.pixel(right - 1, y)));
        CHECK(white(square.pixel(left - 1, y)));
        CHECK(white(square.pixel(right, y)));
    }
    CHECK(white(square.pixel(left, top - 1)));
    CHECK(white(square.pixel(left, bottom)));
}

TEST_CASE("a side line on the edge of its parent's clip is whole", "[div][border]") {
    const bool  antiAlias = GENERATE(false, true);
    const float ratio     = GENERATE(1.0f, 1.5f, 2.0f);
    CAPTURE(antiAlias, ratio);
    const Sides sides{Line{2, SK_ColorRED}, none, none, Line{1, SK_ColorBLUE}};
    SquareScene square;
    square.scene.box->overflow(Overflow::Hidden).antiAlias(antiAlias);
    setSides(square.scene.box->add<Div>().grow(1), sides);

    const SkMatrix matrix = SkMatrix::Scale(ratio, ratio);
    square.render(matrix);
    const auto [inside, outside] = wrongPixels(square, sides, matrix);
    CHECK(inside == 0);
    CHECK(outside == 0);
}

TEST_CASE("the side painted last owns a square corner", "[div][border]") {
    SquareScene square;
    const Sides sides{Line{8, SK_ColorRED}, Line{6, SK_ColorGREEN}, Line{4, SK_ColorBLUE}, Line{2, SK_ColorBLACK}};
    setSides(*square.scene.box, sides);
    square.render();
    CHECK(blue(square.pixel(50, 50)));
    CHECK(blue(square.pixel(149, 50)));
    CHECK(red(square.pixel(50, 54)));
    CHECK(green(square.pixel(149, 54)));
    CHECK(near(square.pixel(50, 109), 0, 0, 0));
    CHECK(near(square.pixel(149, 109), 0, 0, 0));
    CHECK(red(square.pixel(50, 107)));
    CHECK(green(square.pixel(149, 107)));
}

// endregion
