#include <chrono>
#include <memory>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/components/Avatar.hpp>
#include <psychic-ui/components/CheckBox.hpp>
#include <psychic-ui/components/Tone.hpp>
#include <psychic-ui/paint/Box.hpp>
#include <psychic-ui/skins/base/AvatarSkinBase.hpp>
#include <psychic-ui/skins/base/CheckBoxSkinBase.hpp>
#include <psychic-ui/skins/desk/DeskSkins.hpp>
#include <psychic-ui/skins/float/FloatSkins.hpp>
#include <psychic-ui/skins/pivotal/PivotalAvatarSkin.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

namespace {
    struct Scene {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            system{window};

        SkColor at(const Div &part, int x, int y) const {
            int left = 0;
            int top = 0;
            part.localToGlobal(left, top);
            SkPixmap pixels;
            if (!system.surface->peekPixels(&pixels)) {
                FAIL("Cannot read the raster surface");
            }
            return pixels.getColor(left + x, top + y);
        }
    };

    Div &box(CheckBox &check) {
        for (const auto &child: check.skin()->children()) {
            if (child->classNames().contains("box")) {
                return *child;
            }
        }
        FAIL("CheckBox has no .box");
    }
}

TEST_CASE("uniform skin borders keep the original fill and inset stroke", "[skins][border]") {
    Scene scene;
    SECTION("Pivotal") {}
    SECTION("Desk") { scene.window->skinSet<DeskSkins>(); }
    SECTION("Float") { scene.window->skinSet<FloatSkins>(); }
    auto &app = scene.window->appContainer().add<Div>().size(160, 160).padding(16).backgroundColor(argb(SK_ColorWHITE));
    auto &check = app.add<CheckBox>();
    auto &avatar = app.add<Avatar>();
    scene.system.layout();

    for (Div *part: {&box(check), static_cast<Div *>(avatar.skin().get())}) {
        const auto shape = paint::Box::of(*part);
        const auto &style = part->computedStyle();
        int left = 0;
        int top = 0;
        part->localToGlobal(left, top);
        const auto expected = SkSurfaces::Raster(scene.system.surface->imageInfo());
        auto *canvas = expected->getCanvas();
        canvas->clear(SK_ColorWHITE);
        canvas->translate(static_cast<float>(left), static_cast<float>(top));
        paint::fill(canvas, shape.outer, style.backgroundColor(), style.antiAlias());
        paint::stroke(canvas, shape.strokeLine(), style.borderColor(), shape.border, style.antiAlias());
        SkPixmap pixels;
        REQUIRE(expected->peekPixels(&pixels));
        const auto compare = [&] {
            int different = 0;
            for (int y = 0; y < part->getHeight(); ++y) {
                for (int x = 0; x < part->getWidth(); ++x) {
                    different += scene.at(*part, x, y) != pixels.getColor(left + x, top + y) ? 1 : 0;
                }
            }
            CHECK(different == 0);
        };
        compare();
        // Equal axis colors take precedence even when the general border color differs.
        const auto color = style.borderColor();
        part->borderHorizontalColor(color).borderVerticalColor(color).borderColor(argb(SK_ColorRED));
        scene.system.layout();
        compare();
    }
}

TEST_CASE("a colored side leaves the check mark, initials and status dot in place", "[skins][border]") {
    Scene scene;
    auto &app = scene.window->appContainer();
    auto &check = app.add<CheckBox>().checked(true).height(40);
    // Sample inside the circle's antialiased edge.
    auto &face = app.add<Avatar>("Ada Lovelace").size(AvatarSize::Large).status(Tone::Success).border(3);
    scene.system.layout();
    auto &mark = box(check);
    auto &dot = *face.skin()->children().back();
    REQUIRE(dot.classNames().contains("status"));
    REQUIRE(dot.getWidth() > 4);
    CHECK(scene.at(dot, dot.getWidth() / 2, dot.getHeight() / 2) == dot.computedStyle().backgroundColor().argb());
    const auto contents = [&] {
        std::vector<SkColor> pixels;
        for (const Div *part: {&mark, static_cast<Div *>(&face), &dot}) {
            const int inset = part == &face ? 8 : 2;
            bool ink = false;
            for (int y = inset; y < part->getHeight() - inset; ++y) {
                for (int x = inset; x < part->getWidth() - inset; ++x) {
                    pixels.push_back(scene.at(*part, x, y));
                    ink |= pixels.back() != part->computedStyle().backgroundColor().argb();
                }
            }
            if (part != &dot) {
                CHECK(ink); // The mark and initials are visible.
            }
        }
        return pixels;
    };
    const auto before = contents();
    mark.borderTopColor(argb(SK_ColorRED));
    face.borderTopColor(argb(SK_ColorRED));
    scene.system.layout();
    CHECK(scene.at(mark, mark.getWidth() / 2, 0) == SK_ColorRED);
    CHECK(scene.at(face, face.getWidth() / 2, 1) == SK_ColorRED);
    CHECK((contents() == before));

    face.colorful(true);
    scene.system.layout();
    // The colorful avatar intentionally fills over its hairline.
    CHECK(scene.at(face, face.getWidth() / 2, 1) == PivotalAvatarSkin::tint(face.name()).argb());
}

TEST_CASE("check box and avatar borders follow the sides of the styled box", "[skins][border]") {
    const bool avatar = GENERATE(false, true);
    CAPTURE(avatar);
    Scene scene;
    // No theme borderColor to fall back to. Offset the shape within its skin as well as the component.
    scene.window->setStyleManager(std::make_shared<StyleManager>());
    auto &app = scene.window->appContainer().backgroundColor(argb(SK_ColorCYAN));
    auto &face = app.add<Avatar>().skin(std::make_shared<AvatarSkinBase>()).size(40, 40);
    auto &check = app.add<CheckBox>().skin(std::make_shared<CheckBoxSkinBase>()).size(60, 60);
    box(check).position(Position::Absolute).left(7).top(9).size(40, 40);
    Div &styled = avatar ? static_cast<Div &>(face) : box(check);
    Div &part = avatar ? *face.skin() : box(check);
    styled.backgroundColor(argb(SK_ColorWHITE)).border(4).borderRadius(avatar ? 20 : 8).antiAlias(false);
    const auto at = [&](int x, int y) { return scene.at(part, x, y); };

    SECTION("only the top has a color") {
        styled.borderTopColor(argb(SK_ColorRED));
        scene.system.layout();
        CHECK(at(20, 1) == SK_ColorRED);
        CHECK(at(1, 20) == SK_ColorWHITE);
        CHECK(at(20, 38) == SK_ColorWHITE);
        CHECK(at(38, 20) == SK_ColorWHITE);
    }
    SECTION("four colors around the curve") {
        styled.borderLeftColor(argb(SK_ColorRED)).borderRightColor(argb(SK_ColorGREEN))
              .borderTopColor(argb(SK_ColorBLUE)).borderBottomColor(argb(SK_ColorYELLOW));
        scene.system.layout();
        CHECK(at(1, 20) == SK_ColorRED);
        CHECK(at(38, 20) == SK_ColorGREEN);
        CHECK(at(20, 1) == SK_ColorBLUE);
        CHECK(at(20, 38) == SK_ColorYELLOW);
        CHECK(at(0, 0) == SK_ColorCYAN);
        CHECK(at(avatar ? 5 : 2, avatar ? 9 : 4) == SK_ColorRED);
        CHECK(at(avatar ? 9 : 4, avatar ? 5 : 2) == SK_ColorBLUE);
    }
    SECTION("unequal widths, one missing, with axis and border fallbacks") {
        const bool square = GENERATE(false, true);
        if (square) {
            styled.borderRadius(0);
        }
        styled.borderColor(argb(SK_ColorRED)).borderVerticalColor(argb(SK_ColorBLUE))
              .borderBottomColor(argb(SK_ColorGREEN)).borderLeft(0).borderTop(6).borderBottom(2);
        scene.system.layout();
        CHECK(at(0, 20) == SK_ColorWHITE);
        CHECK(at(20, 5) == SK_ColorBLUE);
        CHECK(at(20, 6) == SK_ColorWHITE);
        CHECK(at(20, 37) == SK_ColorWHITE);
        CHECK(at(20, 38) == SK_ColorGREEN);
        CHECK(at(36, 20) == SK_ColorRED);
    }
    SECTION("a single side transitions away from the uniform border") {
        scene.window->reducedMotion(false);
        styled.borderColor(argb(SK_ColorGREEN)).borderTopColor(argb(SK_ColorGREEN));
        scene.system.layout();
        scene.window->updateAnimations(0ms);
        styled.transition(Property::borderTopColor, Timing{100ms, Ease::Linear}).borderTopColor(argb(SK_ColorRED));
        scene.system.layout();
        scene.window->updateAnimations(50ms);
        scene.system.layout();
        CHECK(at(20, 1) == styled.computedStyle().borderTopColor().argb());
        CHECK(at(20, 1) != SK_ColorGREEN);
        CHECK(at(20, 1) != SK_ColorRED);
        CHECK(at(20, 38) == SK_ColorGREEN);
        scene.window->updateAnimations(100ms);
        scene.system.layout();
        CHECK(at(20, 1) == SK_ColorRED);
    }
}
