#include <chrono>
#include <cstdlib>
#include <functional>
#include <memory>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/Window.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/text/TextLayout.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace std::chrono_literals;

namespace {
    struct RenderWindow : Window {
        RenderWindow() : Window("text style") {}
        using Div::render;
    };

    // A window without stylesheets, rendered over white into a raster surface
    struct Scene {
        std::shared_ptr<RenderWindow> window  = std::make_shared<RenderWindow>();
        sk_sp<SkSurface>              surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(200, 100));

        Scene() {
            window->setStyleManager(std::make_shared<StyleManager>());
            window->setWindowSize(200, 100);
        }

        void render() {
            window->updateStylesAndLayout();
            surface->getCanvas()->clear(SK_ColorWHITE);
            window->render(surface->getCanvas());
        }

        [[nodiscard]] SkColor at(const Div &div, int x, int y) const {
            int globalX = 0;
            int globalY = 0;
            div.localToGlobal(globalX, globalY, x, y);
            SkPixmap pixmap;
            REQUIRE(surface->peekPixels(&pixmap));
            return pixmap.getColor(globalX, globalY);
        }
    };
}

TEST_CASE("Font smoothing is an inherited style property, grayscale by default", "[text][style]") {
    CHECK(Style{}.fontSmoothing() == FontSmoothing::Grayscale);
    CHECK(inheritedProperties.test(static_cast<size_t>(Property::fontSmoothing)));

    Scene s;
    auto &box   = s.window->appContainer().add<Div>();
    auto &label = box.add<Label>("Text");
    s.render();
    CHECK(label.computedStyle().fontSmoothing() == FontSmoothing::Grayscale);

    box.fontSmoothing(FontSmoothing::Subpixel);
    s.render();
    CHECK(label.computedStyle().fontSmoothing() == FontSmoothing::Subpixel);

    label.fontSmoothing(FontSmoothing::None);
    s.render();
    CHECK(label.computedStyle().fontSmoothing() == FontSmoothing::None);
}

TEST_CASE("Selection and caret colors are inherited, so a field's parts take its own", "[text][style]") {
    for (auto property: {Property::selectionColor, Property::selectionBackgroundColor, Property::caretColor}) {
        CHECK(inheritedProperties.test(static_cast<size_t>(property)));
        CHECK(animatableProperties.test(static_cast<size_t>(property)));
    }

    Scene s;
    auto &box  = s.window->appContainer().add<Div>();
    auto &text = box.add<Text>("Text");
    box.selectionColor(rgb(0x112233)).selectionBackgroundColor(rgb(0x445566)).caretColor(rgb(0x778899));
    s.render();
    CHECK(text.computedStyle().selectionColor() == rgb(0x112233));
    CHECK(text.computedStyle().selectionBackgroundColor() == rgb(0x445566));
    CHECK(text.computedStyle().caretColor() == rgb(0x778899));
}

TEST_CASE("The caret is painted in caretColor, else in the text's color", "[text][style]") {
    Scene s;
    auto &text = s.window->appContainer().add<Text>("");
    text.caretVisible(true) // As a field shows it while it has the focus
        .color(rgb(0x0000FF))
        .position(Position::Absolute)
        .left(20)
        .top(20)
        .width(100);
    s.render();
    const int middle = text.getHeight() / 2;
    CHECK(s.at(text, 0, middle) == SkColorSetRGB(0x00, 0x00, 0xFF));

    text.caretColor(rgb(0xFF0000));
    s.render();
    CHECK(s.at(text, 0, middle) == SkColorSetRGB(0xFF, 0x00, 0x00));
}

TEST_CASE("UB-128: an empty text's caret is painted where its alignment starts the text", "[text][style]") {
    Scene s;
    auto &text = s.window->appContainer().add<Text>("");
    text.caretVisible(true)
        .color(rgb(0xFF0000))
        .position(Position::Absolute)
        .left(20)
        .top(20)
        .width(100);
    // A 2 px bar centered on the caret's place, so a pixel past the box at either edge, as with text there
    const std::vector<std::pair<TextAlign, int>> places{{TextAlign::Start, 0}, {TextAlign::Center, 50}, {TextAlign::End, 100}};
    for (const auto &[align, place]: places) {
        CAPTURE(static_cast<int>(align));
        text.textAlign(align);
        s.render();
        const int middle = text.getHeight() / 2;
        for (int x = -4; x < 104; ++x) {
            CAPTURE(x);
            CHECK((s.at(text, x, middle) == SK_ColorRED) == (x == place - 1 || x == place));
        }
    }
}

TEST_CASE("A hovered button's label blends its color without building a paragraph", "[text][style][animation]") {
    auto window = std::make_shared<psychic_ui_tests::TestWindow>();
    window->reducedMotion(false);
    psychic_ui_tests::FakeSystemWindow system{window};
    auto &button = window->appContainer().add<Button>("Quiet").skin("quiet");
    system.layout();
    const Label *label = nullptr;
    std::function<void(const Div &)> find = [&](const Div &div) {
        for (const auto &child: div.children()) {
            if (const auto *found = dynamic_cast<const Label *>(child.get()); found && found->classNames().contains("label")) {
                label = found;
            }
            find(*child);
        }
    };
    find(button);
    REQUIRE(label != nullptr);
    const Color rest = label->computedStyle().color();

    const auto built = TextLayout::paragraphsBuilt();
    window->updateAnimations(1000ms);
    int x = 0;
    int y = 0;
    button.localToGlobal(x, y, button.getWidth() / 2, button.getHeight() / 2);
    window->handleMouseMove({.x = static_cast<float>(x), .y = static_cast<float>(y)}, false);
    system.layout();
    std::vector<Color> colors{};
    for (auto time = 1016ms; time < 2s && window->animating(); time += 16ms) {
        window->updateAnimations(time);
        system.layout();
        colors.push_back(label->computedStyle().color());
    }
    REQUIRE(colors.size() > 2);
    const Color hovered = colors.back();
    CHECK(hovered != rest);
    // Colors between the two, a frame each
    CHECK(colors.front() != rest);
    CHECK(colors.front() != hovered);
    CHECK(TextLayout::paragraphsBuilt() == built);
}
