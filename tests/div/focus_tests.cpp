// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

// C11: requestFocus emits focused on the whole new path even when it is the current one
TEST_CASE("C11: presses inside a focused field don't focus it again", "[div][focus][!shouldfail]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &input = window->appContainer().add<TextInput>("hello").position(Position::Absolute).left(10).top(10).width(200);
    int              inputFocused = 0;
    int              appFocused = 0;
    input.onFocus([&] { ++inputFocused; });
    window->appContainer().onFocus([&] { ++appFocused; });
    sys.layout();
    for (int i = 0; i < 3; ++i) {
        window->handleMouseButtonChange({.x = 30, .y = 20, .button = MouseButton::LEFT, .down = true});
        window->handleMouseButtonChange({.x = 30, .y = 20, .button = MouseButton::LEFT, .down = false});
    }
    CHECK(inputFocused == 1);
    CHECK(appFocused == 1);
}

TEST_CASE("A disabled or hidden div doesn't take the focus: the path stops at its parent", "[div][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &group  = window->appContainer().add<Div>();
    auto            &field  = group.add<Div>().focusEnabled(true).size(100, 20);
    auto            &inner  = field.add<Div>().size(50, 10); // Not focusEnabled: the field takes the focus for it
    sys.layout();

    field.enabled(false);
    window->requestFocus(&inner);
    CHECK_FALSE(field.hasFocus());
    CHECK_FALSE(inner.hasFocus());
    CHECK(window->focusedDiv() == &group);

    field.enabled(true);
    window->requestFocus(&inner);
    CHECK(field.hasFocus());
    CHECK(window->focusedDiv() == &inner);

    field.visible(false);
    sys.layout();
    window->requestFocus(&field);
    CHECK_FALSE(field.hasFocus());
    CHECK(window->focusedDiv() == &group);
}

namespace {
    /**
     * Stops in document order: first, then in a group before, field and after, then last. The field has the focus.
     */
    struct Stops {
        std::shared_ptr<TestWindow>   window{std::make_shared<TestWindow>()};
        FakeSystemWindow              sys{window, 800, 600};
        std::shared_ptr<StyleManager> styles{std::make_shared<StyleManager>()};
        Div                           &app{window->appContainer()};
        Div                           &first{app.add<Div>().focusEnabled(true)};
        Div                           &group{app.add<Div>().size(200, 100)};
        Div                           &before{group.add<Div>().focusEnabled(true)};
        Div                           &field{group.add<Div>().focusEnabled(true).size(100, 20)};
        Div                           &after{group.add<Div>().focusEnabled(true)};
        Div                           &last{app.add<Div>().focusEnabled(true)};

        Stops() {
            styles->style(".hidden").visible(false);
            styles->style(".gone").display(Display::None);
            window->setStyleManager(styles);
            sys.layout();
            window->requestFocus(&field);
        }

        Div *tab(const bool shift) {
            window->handleKeyPress(Key::TAB, Mod{.shift = shift});
            return window->focusedDiv();
        }
    };
}

TEST_CASE("UB-125: Tab goes on from the place of a div that no longer takes the focus", "[div][focus]") {
    const bool shift = GENERATE(false, true);
    CAPTURE(shift);
    Stops t;
    REQUIRE(t.field.hasFocus());

    SECTION("the div itself") {
        SECTION("not visible") { t.field.visible(false); }
        SECTION("not displayed") { t.field.display(Display::None); }
        SECTION("not visible by a rule") { t.field.addClassName("hidden"); }
        SECTION("not displayed by a rule") { t.field.addClassName("gone"); }
        SECTION("disabled") { t.field.enabled(false); }
        SECTION("not focusEnabled") { t.field.focusEnabled(false); }
        t.sys.layout();
        CHECK(t.tab(shift) == (shift ? &t.before : &t.after));
    }
    SECTION("before the next frame") {
        t.field.visible(false);
        CHECK(t.tab(shift) == (shift ? &t.before : &t.after));
    }
    SECTION("what is around it") {
        SECTION("not visible") { t.group.visible(false); }
        SECTION("not displayed") { t.group.display(Display::None); }
        SECTION("not displayed by a rule") { t.group.addClassName("gone"); }
        SECTION("disabled") { t.group.enabled(false); }
        t.sys.layout();
        REQUIRE(t.window->focusedDiv() == &t.app);
        CHECK(t.tab(shift) == (shift ? &t.first : &t.last));
    }
    CHECK(t.window->focusVisible());
}

TEST_CASE("UB-125: Tab wraps around from a hidden div, or finds no stop", "[div][focus]") {
    Stops t;
    SECTION("the first one") {
        t.window->requestFocus(&t.first);
        t.first.visible(false);
        t.sys.layout();
        CHECK(t.tab(true) == &t.last);
    }
    SECTION("the last one") {
        t.window->requestFocus(&t.last);
        t.last.visible(false);
        t.sys.layout();
        CHECK(t.tab(false) == &t.first);
    }
    SECTION("everything hidden") {
        for (Div *div: {&t.first, &t.before, &t.field, &t.after, &t.last}) {
            div->visible(false);
        }
        t.sys.layout();
        CHECK_FALSE(t.window->focusNext(false));
        CHECK_FALSE(t.window->focusNext(true));
    }
}

TEST_CASE("UB-125: Tab goes on from the parent of a removed div", "[div][focus]") {
    const bool shift = GENERATE(false, true);
    CAPTURE(shift);
    Stops t;
    SECTION("removed") {
        const auto weak = t.field.weak_from_this();
        t.group.remove(t.field);
        REQUIRE(weak.expired());
        CHECK(t.window->focusedDiv() == &t.group);
        CHECK(t.tab(shift) == (shift ? &t.first : &t.before));
    }
    SECTION("hidden, then removed with what held it") {
        t.group.visible(false);
        t.sys.layout();
        REQUIRE(t.window->focusedDiv() == &t.app);
        const auto weak = t.group.weak_from_this();
        t.app.remove(t.group);
        REQUIRE(weak.expired());
        CHECK(t.tab(shift) == (shift ? &t.last : &t.first));
    }
}

TEST_CASE("UB-125: Tab goes on from what is pressed, whether or not it takes the focus", "[div][focus]") {
    const bool shift = GENERATE(false, true);
    CAPTURE(shift);
    Stops t;
    SECTION("a label") {
        auto &label = t.group.add<Div>().size(50, 20);
        t.window->requestFocus(&label);
        REQUIRE(t.window->focusedDiv() == &label);
        CHECK(t.tab(shift) == (shift ? &t.after : &t.last));
    }
    SECTION("a disabled field") {
        t.field.enabled(false);
        t.window->requestFocus(&t.field);
        REQUIRE(t.window->focusedDiv() == &t.group);
        CHECK(t.tab(shift) == (shift ? &t.before : &t.after));
    }
    SECTION("inside a control: Shift+Tab leaves it") {
        auto &inner = t.field.add<Div>().size(50, 10);
        t.window->requestFocus(&inner);
        REQUIRE(t.window->focusedDiv() == &inner);
        CHECK(t.tab(shift) == (shift ? &t.before : &t.after));
    }
    SECTION("the group, after something in it was hidden") {
        t.group.visible(false);
        t.sys.layout();
        t.group.visible(true);
        t.sys.layout();
        t.window->requestFocus(&t.group);
        CHECK(t.tab(shift) == (shift ? &t.first : &t.before));
    }
}

TEST_CASE("UB-125: Tab goes on from a trigger hidden while its menu was open", "[div][focus][menu]") {
    const bool shift = GENERATE(false, true);
    CAPTURE(shift);
    Stops t;
    t.window->openMenu({Menu::item("One", [] {})}, t.field);
    t.sys.layout();
    REQUIRE_FALSE(t.field.hasFocus());
    t.field.visible(false);
    t.sys.layout();
    t.window->closeMenu();
    REQUIRE(t.window->focusedDiv() == &t.group);
    CHECK(t.tab(shift) == (shift ? &t.before : &t.after));
}
