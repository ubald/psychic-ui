#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/themes/desk.hpp>
#include <psychic-ui/themes/float.hpp>
#include <psychic-ui/themes/one-dark.hpp>
#include <psychic-ui/themes/one-light.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include <psychic-ui/themes/psychic.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/StyleSheet.hpp>
#include <psychic-ui/themes/Theme.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/skins/float/FloatSkins.hpp>
#include <psychic-ui/skins/pivotal/PivotalSkins.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;

namespace {
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the style manager constructs the sheets that record here
    std::vector<std::string> loads{};

    /**
     * A look: every `.thing` gets the control color, and a padding from the metrics
     */
    struct LookSheet : StyleSheet {
        void load(StyleManager *manager) override {
            loads.emplace_back("look");
            manager->style(".thing")
                   .backgroundColor(manager->theme().palette.raised)
                   .color(manager->theme().palette.text)
                   .padding(manager->theme().metrics.gutter);
        }
    };

    /**
     * An app's sheet, loaded after the look: same selector, so it wins on what it sets
     */
    struct AppSheet : StyleSheet {
        void load(StyleManager *manager) override {
            loads.emplace_back("app");
            manager->style(".thing").backgroundColor(manager->theme().palette.accent);
        }
    };
}

TEST_CASE("a style manager starts with Pivotal Dark", "[style][theme]") {
    const StyleManager manager;
    REQUIRE(manager.theme().name == themes::pivotalDark.name);
    REQUIRE(manager.theme().palette.accent == themes::pivotalDark.palette.accent);
}

TEST_CASE("switching themes loads the stylesheets again, in order, with the new values", "[style][theme]") {
    loads.clear();
    auto div = std::make_shared<Div>();
    div->addClassName("thing");

    StyleManager manager;
    manager.loadStyleSheet<LookSheet>();
    manager.loadStyleSheet<AppSheet>();

    const Style dark = manager.computeStyle(div.get());
    REQUIRE(dark.backgroundColor() == themes::pivotalDark.palette.accent); // The app's rule wins
    REQUIRE(dark.color() == themes::pivotalDark.palette.text);

    const std::size_t generation = manager.rulesGeneration();
    manager.theme(themes::oneLight);
    REQUIRE(loads == std::vector<std::string>{"look", "app", "look", "app"});
    REQUIRE(manager.rulesGeneration() != generation);

    const Style light = manager.computeStyle(div.get());
    REQUIRE(light.backgroundColor() == themes::oneLight.palette.accent); // Still the app's rule
    REQUIRE(light.color() == themes::oneLight.palette.text);             // The look's, with the new values
    REQUIRE(light.padding() == Length{themes::oneLight.metrics.gutter});
}

TEST_CASE("a theme switch drops rules declared outside the stylesheets", "[style][theme]") {
    auto div = std::make_shared<Div>();
    div->addClassName("thing");

    StyleManager manager;
    manager.loadStyleSheet<LookSheet>();
    manager.style(".thing").margin(5.0f);
    REQUIRE(manager.computeStyle(div.get()).margin() == Length{5.0f});

    manager.theme(themes::oneLight);
    REQUIRE(manager.computeStyle(div.get()).margin() == Length{});
}

TEST_CASE("loading a stylesheet type again runs it in its place", "[style][theme]") {
    loads.clear();
    StyleManager manager;
    manager.loadStyleSheet<LookSheet>();
    manager.loadStyleSheet<AppSheet>();
    manager.loadStyleSheet<LookSheet>();
    REQUIRE(loads == std::vector<std::string>{"look", "app", "look"});

    loads.clear();
    manager.theme(themes::oneDark);
    REQUIRE(loads == std::vector<std::string>{"look", "app"});
}

TEST_CASE("theme groups mix", "[style][theme]") {
    constexpr Theme mixed{.name = "Mixed", .palette = themes::oneLight.palette, .metrics = {.border = 2}};
    StyleManager manager;
    manager.theme(mixed);
    REQUIRE(manager.theme().palette.accent == themes::oneLight.palette.accent);
    REQUIRE(manager.theme().metrics.border == 2.0f);
    REQUIRE(manager.theme().type.sm.size == 12.0f);
}

TEST_CASE("the Pivotal themes are Pivotal's tokens", "[style][theme]") {
    // tokens.css, dark (its default) and light
    CHECK(themes::pivotalDark.scheme == ColorScheme::Dark);
    CHECK(themes::pivotalDark.palette.base == rgb(0x08090A));
    CHECK(themes::pivotalDark.palette.accent == rgb(0x5E6AD2));
    CHECK(themes::pivotalDark.palette.line == argb(0x12FFFFFF)); // rgb(255 255 255 / 7%)
    CHECK(themes::pivotalDark.palette.frame == themes::pivotalDark.palette.surface);
    CHECK(themes::pivotalDark.palette.page == themes::pivotalDark.palette.base);
    CHECK(themes::pivotalLight.scheme == ColorScheme::Light);
    CHECK(themes::pivotalLight.palette.base == rgb(0xFBFBFC));
    CHECK(themes::pivotalLight.palette.overlay == rgb(0xFFFFFF));
    // --shadow-overlay: 0 12px 32px -8px, then 0 2px 6px
    CHECK(themes::pivotalDark.elevation.overlay.spread == -8.0f);
    CHECK(themes::pivotalDark.elevation.overlayContact.blur == 6.0f);
    // The scales: body text 12/18, rows 32, pill buttons
    const Theme &theme = themes::pivotalDark;
    CHECK(theme.type.regular.name == "Inter");
    CHECK(theme.type.sm.size == 12.0f);
    CHECK(theme.type.sm.leading == 18.0f);
    CHECK(theme.metrics.pointer.rowSm == 32.0f);
    CHECK(theme.metrics.space(2.5f) == 10.0f);
    CHECK(theme.metrics.radius.button > theme.metrics.pointer.controlMd);
}

TEST_CASE("every named theme has a panel elevation, lower than its overlays'", "[style][theme]") {
    for (const Theme *named: {&themes::pivotalDark, &themes::pivotalLight, &themes::oneDark, &themes::oneLight,
                              &themes::psychic, &themes::floatLight, &themes::floatDark,
                              &themes::deskDark, &themes::deskLight}) {
        INFO(named->name);
        const Elevation &elevation = named->elevation;
        CHECK(elevation.panel.color.alpha() > 0);
        CHECK(elevation.panelContact.color.alpha() > 0);
        CHECK(elevation.panel.blur <= elevation.overlay.blur);
        CHECK(elevation.panel.offsetY <= elevation.overlay.offsetY);
    }
}

// region Windows sharing a style manager

namespace {
    /**
     * What a `.probe` shows of the theme and of the density
     */
    struct ProbeSheet : StyleSheet {
        void load(StyleManager *manager) override {
            manager->style(".probe")
                   .backgroundColor(manager->theme().palette.raised)
                   .hitSlop(manager->sizes().hitSlop);
        }
    };

    /**
     * Declares a rule of its own at run time
     */
    struct RuntimeDiv : Div {
        int declarations{0};

        explicit RuntimeDiv(std::string name) : _name(std::move(name)) {
            addClassName(_name);
        }

    protected:
        void createStyles() override {
            ++declarations;
            styleManager()->style("." + _name).margin(5.0f);
        }

    private:
        std::string _name;
    };

    /**
     * A window over a style manager it is given, with something to look at
     */
    struct SharingWindow {
        std::shared_ptr<psychic_ui_tests::TestWindow> window{std::make_shared<psychic_ui_tests::TestWindow>()};
        psychic_ui_tests::FakeSystemWindow            system{window};
        Div                                           *probe{nullptr};
        Button                                        *button{nullptr};
        RuntimeDiv                                    *runtime{nullptr};

        SharingWindow(const std::shared_ptr<StyleManager> &manager, const std::string &name) {
            window->setStyleManager(manager);
            probe   = &window->appContainer().add<Div>().addClassName("probe");
            button  = &window->appContainer().add<Button>("Button");
            runtime = &window->appContainer().add<RuntimeDiv>(name);
        }

        /**
         * A frame, if the window needs one
         */
        bool frame() const {
            if (!window->needsFrame()) {
                return false;
            }
            window->updateStylesAndLayout();
            return true;
        }
    };

    /**
     * Two windows, as a runner draws them: each when it needs a frame
     */
    struct TwoWindows {
        std::shared_ptr<StyleManager> manager{std::make_shared<StyleManager>()};
        SharingWindow                 a;
        SharingWindow                 b;

        TwoWindows() : a(prepared(manager), "in-a"), b(manager, "in-b") {
            REQUIRE(settle());
            a.system.wakes = 0;
            b.system.wakes = 0;
        }

        static const std::shared_ptr<StyleManager> &prepared(const std::shared_ptr<StyleManager> &manager) {
            manager->skinSet<PivotalSkins>();
            manager->loadStyleSheet<ProbeSheet>();
            return manager;
        }

        /**
         * Whether both idle after a few frames
         */
        [[nodiscard]] bool settle() const {
            constexpr int enough = 6;
            for (int i = 0; i < enough; ++i) {
                const bool drewA = a.frame();
                const bool drewB = b.frame();
                if (!drewA && !drewB) {
                    return true;
                }
            }
            return false;
        }
    };
}

TEST_CASE("Two windows: a theme one switches reaches the other, which is woken for it", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;

    a.window->theme(themes::oneLight);
    CHECK(b.system.wakes == 1);
    REQUIRE(a.frame());
    CHECK(a.probe->computedStyle().backgroundColor() == themes::oneLight.palette.raised);

    // The first window's style pass leaves the other one's to do
    REQUIRE(b.frame());
    CHECK(b.probe->computedStyle().backgroundColor() == themes::oneLight.palette.raised);
    CHECK(windows.settle());
}

TEST_CASE("Two windows: a density one switches reaches the other", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    REQUIRE(b.probe->computedStyle().hitSlop() == 0.0f);

    a.window->handleInputModeChange(InputMode::Touch);
    REQUIRE(a.frame()); // The density follows the input mode in the frame
    REQUIRE(manager->density() == Density::Touch);
    CHECK(b.system.wakes == 1);
    REQUIRE(b.frame());
    CHECK(b.probe->computedStyle().hitSlop() == manager->theme().metrics.touch.hitSlop);
    CHECK(windows.settle());
}

TEST_CASE("Two windows: a skin set one switches gives the other its skins", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    const std::weak_ptr<Div> skinA = a.button->children().front();
    const std::weak_ptr<Div> skinB = b.button->children().front();

    a.window->skinSet<FloatSkins>();
    CHECK(b.system.wakes == 1);
    REQUIRE(a.frame());
    CHECK(skinA.expired());
    REQUIRE(b.frame());
    CHECK(skinB.expired());
    CHECK(b.probe->computedStyle().backgroundColor() == manager->theme().palette.raised);
    CHECK(windows.settle());
}

TEST_CASE("Two windows: a rule declared or changed at run time reaches both", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;

    Style &rule = manager->style(".probe");
    rule.padding(3.0f);
    CHECK(a.system.wakes == 1);
    CHECK(b.system.wakes == 1);
    REQUIRE(a.frame());
    REQUIRE(b.frame());
    CHECK(a.probe->computedStyle().padding() == Length{3.0f});
    CHECK(b.probe->computedStyle().padding() == Length{3.0f});
    CHECK(windows.settle());

    rule.padding(3.0f); // No change
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
}

TEST_CASE("C18: a theme or density switch keeps the other windows' runtime rules", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    REQUIRE(b.runtime->computedStyle().margin() == Length{5.0f});

    SECTION("a theme") {
        a.window->theme(themes::oneLight);
    }
    SECTION("a density") {
        a.window->handleInputModeChange(InputMode::Touch);
    }
    SECTION("a skin set") {
        a.window->skinSet<FloatSkins>();
    }
    CHECK(windows.settle());
    CHECK(a.runtime->computedStyle().margin() == Length{5.0f});
    CHECK(b.runtime->computedStyle().margin() == Length{5.0f});
    CHECK(manager->computeStyle(b.runtime).margin() == Length{5.0f}); // The rule is there, not only its last effect
}

TEST_CASE("Two windows: one that opens after a switch has the new look, and leaves the others idle", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    a.window->theme(themes::oneLight);
    REQUIRE(windows.settle());

    const SharingWindow late(manager, "in-a"); // The same runtime rule as the first window's: nothing new
    REQUIRE(late.runtime->declarations == 1);
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
    REQUIRE(late.frame());
    CHECK(late.runtime->declarations == 1);
    CHECK(late.probe->computedStyle().backgroundColor() == themes::oneLight.palette.raised);
    CHECK_FALSE(late.window->needsFrame());
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
}

TEST_CASE("Two windows: a hidden one catches up when it is shown", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    b.window->setWindowVisible(false);

    a.window->theme(themes::oneLight);
    REQUIRE(a.frame());
    CHECK_FALSE(a.window->needsFrame());

    b.window->setWindowVisible(true);
    REQUIRE(b.frame());
    CHECK(b.probe->computedStyle().backgroundColor() == themes::oneLight.palette.raised);
    CHECK(windows.settle());
}

TEST_CASE("Two windows: with different input modes, the last to switch decides and both idle", "[style][theme][windows]") {
    TwoWindows windows{};
    auto       &[manager, a, b] = windows;

    a.window->handleInputModeChange(InputMode::Touch);
    CHECK(windows.settle());
    CHECK(manager->density() == Density::Touch); // The other one, in pointer mode, doesn't take it back

    b.window->handleInputModeChange(InputMode::Touch);
    CHECK(windows.settle());
    b.window->handleInputModeChange(InputMode::Pointer);
    CHECK(windows.settle());
    CHECK(manager->density() == Density::Pointer);
    CHECK(a.probe->computedStyle().hitSlop() == 0.0f);
    CHECK(b.probe->computedStyle().hitSlop() == 0.0f);

    // Drawing one that is up to date (input came) asks nothing of the other
    a.system.wakes = 0;
    b.system.wakes = 0;
    a.window->updateStylesAndLayout();
    b.window->updateStylesAndLayout();
    CHECK(a.system.wakes == 0);
    CHECK(b.system.wakes == 0);
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
}

TEST_CASE("Two windows: one destroyed leaves nothing behind in the style manager", "[style][theme][windows]") {
    auto manager = std::make_shared<StyleManager>();
    const SharingWindow a(TwoWindows::prepared(manager), "in-a");
    std::weak_ptr<psychic_ui_tests::TestWindow> gone{};
    {
        const SharingWindow b(manager, "in-b");
        gone = b.window;
        b.frame();
    }
    CHECK(gone.expired());

    a.window->theme(themes::oneLight);
    REQUIRE(a.frame());
    CHECK(a.probe->computedStyle().backgroundColor() == themes::oneLight.palette.raised);
}

TEST_CASE("A window given another style manager follows that one only", "[style][theme][windows]") {
    TwoWindows windows{};
    auto       &[manager, a, b] = windows;

    const auto own = std::make_shared<StyleManager>();
    b.window->setStyleManager(TwoWindows::prepared(own));
    REQUIRE(b.frame());
    CHECK(b.runtime->computedStyle().margin() == Length{5.0f});
    CHECK(own->computeStyle(b.runtime).margin() == Length{5.0f});
    CHECK(b.runtime->declarations == 2);
    CHECK_FALSE(b.window->needsFrame());
    b.system.wakes = 0;

    a.window->theme(themes::oneLight);
    CHECK(b.system.wakes == 0);
    CHECK_FALSE(b.window->needsFrame());

    own->theme(themes::oneDark);
    CHECK(b.system.wakes == 1);
    REQUIRE(b.frame());
    CHECK(b.probe->computedStyle().backgroundColor() == themes::oneDark.palette.raised);
    CHECK(b.runtime->computedStyle().margin() == Length{5.0f});
    CHECK(b.runtime->declarations == 3);
}

TEST_CASE("A window joining a shared manager brings its runtime rules to both windows", "[style][theme][windows]") {
    const auto          manager = std::make_shared<StyleManager>();
    const SharingWindow a(TwoWindows::prepared(manager), "in-a");
    const SharingWindow b(TwoWindows::prepared(std::make_shared<StyleManager>()), "in-b");
    a.probe->addClassName("in-b");
    REQUIRE(a.frame());
    REQUIRE(b.frame());
    REQUIRE_FALSE(a.window->needsFrame());

    b.window->setStyleManager(manager);
    REQUIRE(b.frame());
    CHECK(b.runtime->computedStyle().margin() == Length{5.0f});
    REQUIRE(a.frame());
    CHECK(a.probe->computedStyle().margin() == Length{5.0f});
    CHECK(a.runtime->declarations == 1);
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
}

TEST_CASE("Returning to a style manager keeps runtime rules in their original order", "[style][theme][windows]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    b.runtime->addClassName("later");
    manager->style(".later").margin(9.0f); // Equal specificity, declared after .in-b
    REQUIRE(windows.settle());
    REQUIRE(b.runtime->computedStyle().margin() == Length{9.0f});
    const auto selectors = manager->matchedSelectors(b.runtime);
    const auto generation = manager->rulesGeneration();

    b.window->setStyleManager(TwoWindows::prepared(std::make_shared<StyleManager>()));
    REQUIRE(b.frame());
    CHECK(b.runtime->computedStyle().margin() == Length{5.0f});

    b.window->setStyleManager(manager);
    REQUIRE(b.frame());
    CHECK(manager->matchedSelectors(b.runtime) == selectors);
    CHECK(manager->rulesGeneration() == generation);
    CHECK(b.runtime->computedStyle().margin() == Length{9.0f});
    CHECK_FALSE(a.window->needsFrame());
    CHECK_FALSE(b.window->needsFrame());
}

TEST_CASE("A rule declared during a window's style pass reaches the divs already styled, in the next frame", "[style][theme][windows]") {
    struct Declaring : Div {
        bool declares{false};

        void styleUpdated() override {
            Div::styleUpdated();
            if (declares) {
                styleManager()->style(".probe").padding(7.0f);
            }
        }
    };
    const auto          manager = std::make_shared<StyleManager>();
    const SharingWindow a(TwoWindows::prepared(manager), "in-a");
    auto                &declaring = a.window->appContainer().add<Declaring>(); // After the probe
    REQUIRE(a.frame());
    REQUIRE_FALSE(a.window->needsFrame());

    declaring.declares = true; // From the next pass on: adding it already styled it
    manager->invalidate();
    REQUIRE(a.frame());
    REQUIRE(a.frame());
    CHECK(a.probe->computedStyle().padding() == Length{7.0f});
    CHECK_FALSE(a.window->needsFrame());
}

TEST_CASE("Two windows: constructing one leaves the shared style manager as it is", "[style][theme][windows][density]") {
    // The first one uses the shared style manager, which `TestWindow` puts back
    const auto                         a = std::make_shared<psychic_ui_tests::TestWindow>();
    psychic_ui_tests::FakeSystemWindow system(a);
    const auto                         manager = StyleManager::getInstance();
    REQUIRE(a->styleManager() == manager.get());
    const auto &button = a->appContainer().add<Button>("Button");
    a->handleInputModeChange(InputMode::Touch);
    system.layout();
    REQUIRE(manager->density() == Density::Touch);
    const float touchSlop = manager->sizes().hitSlop;
    REQUIRE(touchSlop > 0.0f);
    REQUIRE(button.computedStyle().hitSlop() == touchSlop);
    REQUIRE_FALSE(a->needsFrame());
    const auto rules   = manager->rulesGeneration();
    const auto cleared = manager->clearedGeneration();
    system.wakes       = 0;

    // A plain window: a `TestWindow` installs its skin set
    const auto b = std::make_shared<Window>("Second");
    SECTION("sharing it") {
        b->updateStylesAndLayout();
    }
    SECTION("with its own") {
        const auto own = std::make_shared<StyleManager>();
        b->setStyleManager(own);
        b->updateStylesAndLayout();
        CHECK(own->density() == Density::Pointer);
    }

    CHECK(manager->density() == Density::Touch);
    CHECK(manager->rulesGeneration() == rules);
    CHECK(manager->clearedGeneration() == cleared);
    CHECK(system.wakes == 0);
    CHECK_FALSE(a->needsFrame());
    a->updateStylesAndLayout();
    CHECK(button.computedStyle().hitSlop() == touchSlop);
}

TEST_CASE("Two windows: the first input of one that opens in the other's density decides", "[style][theme][windows][density]") {
    const TwoWindows windows{};
    const auto       &[manager, a, b] = windows;
    a.window->handleInputModeChange(InputMode::Touch);
    REQUIRE(windows.settle());
    const float touchSlop = manager->theme().metrics.touch.hitSlop;

    // It opens in the density it finds, whatever its own input mode
    const SharingWindow late(manager, "in-a");
    REQUIRE(late.frame());
    CHECK(late.window->inputMode() == InputMode::Pointer);
    CHECK(manager->density() == Density::Touch);
    CHECK(late.probe->computedStyle().hitSlop() == touchSlop);
    CHECK_FALSE(late.window->needsFrame());
    CHECK_FALSE(a.window->needsFrame());

    SECTION("a mouse or a pen takes it to the pointer density") {
        SECTION("a mouse") {
            late.window->handleInputModeChange(InputMode::Pointer);
        }
        SECTION("a pen") {
            late.window->handleInputModeChange(InputMode::Pen);
        }
        REQUIRE(late.frame());
        CHECK(manager->density() == Density::Pointer);
        CHECK(late.probe->computedStyle().hitSlop() == 0.0f);
        CHECK(windows.settle());
        CHECK(a.probe->computedStyle().hitSlop() == 0.0f);
        late.frame(); // The others declared their runtime rules again
        CHECK_FALSE(late.window->needsFrame());

        // From then on the last to switch decides
        b.window->handleInputModeChange(InputMode::Touch);
        CHECK(windows.settle());
        CHECK(manager->density() == Density::Touch);
        late.frame();
        late.window->handleInputModeChange(InputMode::Pointer);
        late.frame();
        CHECK(manager->density() == Density::Touch);
        late.window->handleInputModeChange(InputMode::Touch);
        late.frame();
        late.window->handleInputModeChange(InputMode::Pointer);
        late.frame();
        CHECK(manager->density() == Density::Pointer);
        a.window->handleInputModeChange(InputMode::Pointer);
        a.window->handleInputModeChange(InputMode::Touch);
        CHECK(windows.settle());
        CHECK(manager->density() == Density::Touch);
    }

    SECTION("a finger keeps it, without loading the rules again") {
        const auto cleared = manager->clearedGeneration();
        late.window->handleInputModeChange(InputMode::Touch);
        REQUIRE(late.frame());
        CHECK(manager->density() == Density::Touch);
        CHECK(manager->clearedGeneration() == cleared);
        CHECK(late.probe->computedStyle().hitSlop() == touchSlop);
    }

    SECTION("a mouse press waits for its release") {
        late.window->handleInputModeChange(InputMode::Pointer);
        late.window->handleMouseButtonChange({.x = 5, .y = 5, .button = MouseButton::LEFT, .down = true});
        late.window->updateStylesAndLayout();
        CHECK(manager->density() == Density::Touch);
        CHECK_FALSE(late.window->needsFrame());
        late.window->handleMouseButtonChange({.x = 5, .y = 5, .button = MouseButton::LEFT, .down = false});
        REQUIRE(late.frame());
        CHECK(manager->density() == Density::Pointer);
    }
}

TEST_CASE("A window that opens after one in touch mode is gone goes to the pointer density with the mouse", "[style][theme][windows][density]") {
    const auto manager = std::make_shared<StyleManager>();
    {
        const SharingWindow gone(TwoWindows::prepared(manager), "in-a");
        CHECK(manager->density() == Density::Pointer); // The first one of a new style manager
        gone.window->handleInputModeChange(InputMode::Touch);
        REQUIRE(gone.frame());
    }
    REQUIRE(manager->density() == Density::Touch);

    const SharingWindow next(manager, "in-a");
    REQUIRE(next.frame());
    CHECK(manager->density() == Density::Touch);
    next.window->handleInputModeChange(InputMode::Pointer);
    REQUIRE(next.frame());
    CHECK(manager->density() == Density::Pointer);
    CHECK(next.probe->computedStyle().hitSlop() == 0.0f);
}

TEST_CASE("A density the app sets stays while its window's input mode does", "[style][theme][windows][density]") {
    const auto          manager = std::make_shared<StyleManager>();
    const SharingWindow a(TwoWindows::prepared(manager), "in-a");
    REQUIRE(a.frame());

    manager->density(Density::Touch);
    a.window->handleInputModeChange(InputMode::Pointer);
    REQUIRE(a.frame());
    CHECK(manager->density() == Density::Touch);
}

// endregion
