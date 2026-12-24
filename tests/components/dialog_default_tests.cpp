// In a dialog, Enter clicks the default button and Space the focused one (UB-116)
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/CheckBox.hpp>
#include <psychic-ui/components/DataGrid.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/Select.hpp>
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/components/Tree.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    /**
     * A dialog with a Cancel and a primary OK action, which counts its runs and leaves it open
     */
    struct Default {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        int                         outside{0}; // Keys that reached the app
        int                         cancelled{0};
        int                         accepted{0};
        Dialog                      &dialog{window->overlay().open<Dialog>("Dialog")};
        Button                      &cancel{dialog.action("Cancel", [this] { ++cancelled; }, "secondary", false)};
        Button                      &ok{dialog.action("OK", [this] { ++accepted; }, "primary", false)};

        Default() {
            window->onKeyPress([this] { ++outside; });
            sys.layout();
        }

        void focus(Div &div) {
            sys.layout();
            window->requestFocus(&div, true);
            sys.layout();
            REQUIRE(window->focusedDiv() == &div);
        }

        bool key(const Key key, const Mod mod = Mod{}) {
            const bool used = window->handleKeyPress(key, mod);
            sys.layout();
            return used;
        }
    };

    /**
     * The dialog's close button: the header's
     */
    Button &closeButton(const Dialog &dialog) {
        for (const auto &child: dialog.panel().children().front()->children()) {
            if (auto *button = dynamic_cast<Button *>(child.get())) {
                return *button;
            }
        }
        FAIL("no close button");
        throw std::logic_error("unreachable");
    }
}

// region Which button

TEST_CASE("UB-116: Enter clicks a dialog's primary action, Space the focused button", "[dialog][default-button][keyboard]") {
    Default fixture{};
    fixture.focus(fixture.cancel);
    CHECK(fixture.dialog.defaultButton() == &fixture.ok);

    CHECK(fixture.key(Key::ENTER));
    CHECK(fixture.accepted == 1);
    CHECK(fixture.cancelled == 0);
    CHECK(fixture.key(Key::KP_ENTER));
    CHECK(fixture.accepted == 2);
    CHECK(fixture.cancelled == 0);

    CHECK(fixture.key(Key::SPACE));
    CHECK(fixture.accepted == 2);
    CHECK(fixture.cancelled == 1);

    // Once when it is the focused one
    fixture.focus(fixture.ok);
    fixture.key(Key::ENTER);
    CHECK(fixture.accepted == 3);
    fixture.key(Key::SPACE);
    CHECK(fixture.accepted == 4);
}

TEST_CASE("UB-116: outside dialogs, Enter clicks the focused button", "[dialog][default-button][keyboard]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &bar    = window->appContainer().add<Div>();
    int              plain  = 0;
    int              accent = 0;
    auto            &button = bar.add<Button>("Plain").onClick([&] { ++plain; });
    bar.add<Button>("Primary").skin("primary").onClick([&] { ++accent; });
    sys.layout();
    window->requestFocus(&button, true);
    window->handleKeyPress(Key::ENTER, Mod{});
    window->handleKeyPress(Key::KP_ENTER, Mod{});
    CHECK(plain == 2);
    CHECK(accent == 0);
}

TEST_CASE("UB-116: the last of a dialog's primary actions is its default", "[dialog][default-button]") {
    Default fixture{};
    auto   &last = fixture.dialog.action("Save", nullptr, "primary", false);
    fixture.dialog.action("Help", nullptr, "secondary", false);
    fixture.sys.layout();
    CHECK(fixture.dialog.defaultButton() == &last);

    SECTION("disabled, no other takes its place") {
        last.enabled(false);
        CHECK(fixture.dialog.defaultButton() == nullptr);
    }
    SECTION("made a danger one, the primary one left is") {
        last.skin("danger");
        CHECK(fixture.dialog.defaultButton() == &fixture.ok);
    }
}

TEST_CASE("UB-144: a danger action made primary takes Enter before the next style pass", "[dialog][default-button][keyboard]") {
    Default fixture{};
    fixture.ok.skin("danger");
    fixture.focus(fixture.ok);
    REQUIRE(fixture.ok.computedStyle().skin() == "danger");

    fixture.ok.skin("primary");
    CHECK_FALSE(fixture.ok.danger());
    CHECK(fixture.dialog.defaultButton() == &fixture.ok);
    CHECK(fixture.key(Key::ENTER));
    CHECK(fixture.accepted == 1);
}

TEST_CASE("UB-144: a primary action made dangerous blocks Enter before the next style pass", "[dialog][default-button][keyboard]") {
    Default fixture{};
    fixture.focus(fixture.ok);
    REQUIRE(fixture.ok.computedStyle().skin() == "primary");

    fixture.ok.skin("danger");
    CHECK(fixture.ok.danger());
    CHECK(fixture.dialog.defaultButton() == nullptr);
    CHECK(fixture.key(Key::ENTER));
    CHECK(fixture.accepted == 0);
}

TEST_CASE("UB-144: a stylesheet can make a footer button the default", "[dialog][default-button][keyboard]") {
    Default fixture{};
    fixture.window->styleManager()->style(".save").skin("primary");
    int   saved = 0;
    auto &save  = fixture.dialog.footer().add<Button>("Save").addClassName("save").onClick([&] { ++saved; });
    fixture.focus(fixture.cancel);
    REQUIRE(save.computedStyle().skin() == "primary");

    CHECK(fixture.dialog.defaultButton() == &save);
    CHECK(fixture.key(Key::ENTER));
    CHECK(saved == 1);
    CHECK(fixture.accepted == 0);
}

TEST_CASE("UB-144: even an empty inline skin overrides a danger rule until unset", "[dialog][default-button]") {
    struct Action : Button {
        void unsetSkin() { _inlineStyle.unset(Property::skin); }
    };
    Default fixture{};
    fixture.window->styleManager()->style(".remove").skin("danger");
    auto &action = fixture.dialog.footer().add<Action>().addClassName("remove");
    fixture.sys.layout();
    REQUIRE(action.danger());

    action.skin(GENERATE("", "primary"));
    CHECK_FALSE(action.danger());
    fixture.sys.layout();
    CHECK_FALSE(action.danger());

    action.unsetSkin();
    fixture.sys.layout();
    CHECK(action.danger());
}

TEST_CASE("UB-116: a danger action is never a dialog's default", "[dialog][default-button][keyboard]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &dialog    = window->overlay().open<Dialog>("Delete?");
    int              cancelled = 0;
    int              deleted   = 0;
    auto            &cancel    = dialog.action("Cancel", [&] { ++cancelled; }, "secondary", false);
    auto            &remove    = dialog.action("Delete", [&] { ++deleted; }, "danger", false);
    sys.layout();
    REQUIRE(window->focusedDiv() == &cancel);
    CHECK(dialog.defaultButton() == nullptr);
    CHECK(window->handleKeyPress(Key::ENTER, Mod{}));
    CHECK(cancelled == 1);
    CHECK(deleted == 0);

    // Named or focused, Enter doesn't click it
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    dialog.defaultButton(remove);
    CHECK(dialog.defaultButton() == nullptr);
    CHECK(window->handleKeyPress(enter, Mod{}));
    CHECK(cancelled == 2);
    window->requestFocus(&remove, true);
    REQUIRE(window->focusedDiv() == &remove);
    window->handleKeyPress(enter, Mod{});
    window->requestFocus(&dialog.panel(), true);
    window->handleKeyPress(enter, Mod{});
    CHECK(cancelled == 2);
    CHECK(deleted == 0);

    // Space on it does
    window->requestFocus(&remove, true);
    CHECK(window->handleKeyPress(Key::SPACE, Mod{}));
    CHECK(deleted == 1);
}

TEST_CASE("UB-116: a dialog doesn't focus a danger action by itself", "[dialog][default-button][focus]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &dialog = window->overlay().open<Dialog>("Delete?");
    auto            &remove = dialog.action("Delete", [] { FAIL_CHECK("deleted"); }, "danger", false);

    SECTION("the next button gets it") {
        auto &cancel = dialog.action("Cancel", nullptr, "secondary", false);
        sys.layout();
        CHECK(window->focusedDiv() == &cancel);
    }
    SECTION("or its panel, without another") {
        sys.layout();
        CHECK(window->focusedDiv() == &dialog.panel());
        window->handleKeyPress(Key::ENTER, Mod{});
        window->handleKeyPress(Key::SPACE, Mod{});
    }
    SECTION("unless told to") {
        dialog.initialFocus(remove);
        sys.layout();
        CHECK(window->focusedDiv() == &remove);
        window->handleKeyPress(Key::ENTER, Mod{});
    }
}

TEST_CASE("UB-116: outside dialogs, Enter still clicks a focused danger button", "[dialog][default-button][keyboard]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    int              deleted = 0;
    auto            &remove  = window->appContainer().add<Button>("Delete").skin("danger").onClick([&] { ++deleted; });
    sys.layout();
    window->requestFocus(&remove, true);
    CHECK(window->handleKeyPress(Key::ENTER, Mod{}));
    CHECK(deleted == 1);
}

TEST_CASE("UB-116: a dialog's default button is named or turned off, chained", "[dialog][default-button][keyboard]") {
    Default fixture{};

    SECTION("another action than the primary one") {
        const Dialog &chained = fixture.dialog.defaultButton(fixture.cancel).title("Other");
        CHECK(&chained == &fixture.dialog);
        fixture.focus(fixture.ok);
        fixture.key(Key::ENTER);
        CHECK(fixture.cancelled == 1);
        CHECK(fixture.accepted == 0);
    }
    SECTION("a button of the body") {
        int   applied = 0;
        auto &apply   = fixture.dialog.body().add<Button>("Apply").onClick([&] { ++applied; });
        fixture.dialog.defaultButton(apply);
        fixture.focus(fixture.cancel);
        fixture.key(Key::ENTER);
        CHECK(applied == 1);
        CHECK(fixture.accepted + fixture.cancelled == 0);
    }
    SECTION("none") {
        fixture.dialog.defaultButton(nullptr).title("None");
        CHECK(fixture.dialog.defaultButton() == nullptr);
        fixture.focus(fixture.cancel);
        fixture.key(Key::ENTER);
        CHECK(fixture.cancelled == 1);
        fixture.focus(fixture.dialog.panel());
        CHECK_FALSE(fixture.key(Key::ENTER));
        CHECK(fixture.accepted == 0);
        CHECK(fixture.outside == 0);
    }
}

TEST_CASE("UB-116: with its default button unusable, Enter clicks the focused button", "[dialog][default-button][keyboard]") {
    Default fixture{};
    const bool named = GENERATE(true, false);
    CAPTURE(named);
    if (named) {
        fixture.dialog.defaultButton(fixture.ok);
        // Named, no primary action stands in for it
        fixture.dialog.footer().add<Button>("Other").skin("primary").onClick([] { FAIL_CHECK("not the default"); });
    }
    fixture.focus(fixture.cancel);

    SECTION("disabled") { fixture.ok.enabled(false); }
    SECTION("hidden") { fixture.ok.visible(false); }
    SECTION("not displayed") { fixture.ok.display(Display::None); }
    SECTION("removed") { fixture.dialog.footer().remove(fixture.ok); }

    fixture.sys.layout();
    CHECK(fixture.dialog.defaultButton() == nullptr);
    CHECK(fixture.key(Key::ENTER));
    CHECK(fixture.cancelled == 1);
    CHECK(fixture.accepted == 0);
    // Nor from elsewhere in the dialog
    fixture.focus(fixture.dialog.panel());
    CHECK_FALSE(fixture.key(Key::ENTER));
    CHECK(fixture.accepted == 0);
}

TEST_CASE("UB-116: a default button in a disabled container, or in another place, isn't clicked", "[dialog][default-button][keyboard]") {
    Default fixture{};
    int     applied = 0;
    auto   &group   = fixture.dialog.body().add<Div>();
    auto   &apply   = group.add<Button>("Apply").onClick([&] { ++applied; });
    fixture.dialog.defaultButton(apply);
    fixture.focus(fixture.cancel);

    SECTION("disabled container") { group.enabled(false); }
    SECTION("moved out of the dialog") { fixture.window->appContainer().add(apply.shared_from_this()); }

    fixture.sys.layout();
    fixture.key(Key::ENTER);
    CHECK(applied == 0);
    CHECK(fixture.cancelled == 1);
}

// endregion

// region From where

TEST_CASE("UB-116: Enter reaches the default from what doesn't use it", "[dialog][default-button][keyboard]") {
    Default   fixture{};
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    Div      *from  = nullptr;

    SECTION("the close button") { from = &closeButton(fixture.dialog); }
    SECTION("a button in the body") {
        from = &fixture.dialog.body().add<Button>("Help").onClick([] { FAIL_CHECK("clicked"); });
    }
    SECTION("a disabled button that has the focus") {
        auto &help = fixture.dialog.body().add<Button>("Help");
        fixture.focus(help);
        help.enabled(false);
        from = &help;
    }
    SECTION("a button in a tree, which uses Enter itself") {
        auto &tree = fixture.dialog.body().add<Tree>();
        auto &node = tree.node("Parent");
        node.node("Child");
        from = &node.row().add<Button>("Edit").onClick([] { FAIL_CHECK("clicked"); });
    }
    SECTION("a text input") { from = &fixture.dialog.body().add<TextInput>("Name"); }
    SECTION("a read-only text area") { from = &fixture.dialog.body().add<TextArea>("Notes").readOnly(true); }
    SECTION("a check box") { from = &fixture.dialog.body().add<CheckBox>("Again"); }
    SECTION("a list's row") { from = &fixture.dialog.body().add<List>().row("Row"); }
    SECTION("a number nothing was typed in") { from = &fixture.dialog.body().add<NumberStepper>(5); }
    SECTION("the panel") { from = &fixture.dialog.panel(); }

    REQUIRE(from != nullptr);
    if (fixture.window->focusedDiv() != from) {
        fixture.focus(*from);
    }
    CHECK(fixture.key(enter));
    CHECK(fixture.accepted == 1);
    CHECK(fixture.dialog.isOpen());
    CHECK(fixture.outside == 0);
}

TEST_CASE("UB-116: a control in a dialog keeps the Enter it uses", "[dialog][default-button][keyboard]") {
    Default   fixture{};
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    auto     &body  = fixture.dialog.body();

    SECTION("a select, opening, then choosing") {
        auto &select = body.add<Select>();
        select.options({"One", "Two"});
        fixture.focus(select);
        CHECK(fixture.key(enter));
        CHECK(select.isOpen());
        fixture.key(Key::DOWN);
        CHECK(fixture.key(enter));
        CHECK_FALSE(select.isOpen());
        CHECK(select.selectedIndex() >= 0);
    }
    SECTION("a tree, expanding") {
        auto &tree = body.add<Tree>();
        auto &node = tree.node("Parent");
        node.node("Child");
        const bool expanded = node.expanded();
        fixture.focus(node.row());
        CHECK(fixture.key(enter));
        CHECK(node.expanded() != expanded);
    }
    SECTION("a sort header") {
        auto &grid = body.add<DataGrid>();
        grid.columns({{"Name"}});
        grid.row({"b"});
        std::vector<Div *> stops{};
        fixture.sys.layout();
        Window::focusables(&grid, stops);
        REQUIRE_FALSE(stops.empty());
        fixture.focus(*stops.front());
        int sorts = 0;
        grid.onSortChange([&] { ++sorts; });
        CHECK(fixture.key(enter));
        CHECK(sorts == 1);
    }
    SECTION("an app's own handler") {
        auto &input = body.add<TextInput>("Name");
        int   used  = 0;
        body.onKeyPress([&](const Key key, Mod) {
            used += key == enter ? 1 : 0;
            return key == enter;
        });
        fixture.focus(input);
        CHECK(fixture.key(enter));
        CHECK(used == 1);
    }

    CHECK(fixture.accepted == 0);
    CHECK(fixture.dialog.isOpen());
}

TEST_CASE("UB-135: controls use either Enter with or without a dialog's default button", "[dialog][default-button][keyboard]") {
    enum class Where { Outside, Enabled, Disabled, NoDefault };
    const auto where = GENERATE(Where::Outside, Where::Enabled, Where::Disabled, Where::NoDefault);
    const Key  enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    CAPTURE(where, enter);
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    Div             *body  = &window->appContainer();
    int              saved = 0;
    if (where != Where::Outside) {
        auto &dialog = window->overlay().open<Dialog>("Dialog");
        auto &save   = dialog.action("Save", [&] { ++saved; }, "primary", false);
        if (where == Where::Disabled) {
            save.enabled(false);
        } else if (where == Where::NoDefault) {
            dialog.defaultButton(nullptr);
        }
        body = &dialog.body();
    }
    int bubbled = 0;
    body->onKeyPress([&] { ++bubbled; });
    const auto focus = [&](Div &control) {
        sys.layout();
        window->requestFocus(&control, true);
        REQUIRE(window->focusedDiv() == &control);
    };
    const auto press = [&] {
        CHECK(window->handleKeyPress(enter, Mod{}));
        CHECK(bubbled == 0);
        CHECK(saved == 0);
    };

    SECTION("a text area inserts a line break") {
        auto &area = body->add<TextArea>("ab");
        focus(area);
        area.selection(1, 1);
        press();
        CHECK(area.text() == "a\nb");
    }
    SECTION("a search field submits once") {
        std::vector<std::string> submitted{};
        auto                    &search = body->add<SearchField>("cue");
        search.onSubmit([&](const std::string &text) { submitted.push_back(text); });
        focus(search);
        press();
        CHECK(submitted == std::vector<std::string>{"cue"});
    }
    SECTION("a number stepper commits the typed number, then lets the next Enter through") {
        auto &stepper = body->add<NumberStepper>(5);
        focus(stepper);
        stepper.text("13");
        press();
        CHECK(stepper.value() == 13);
        CHECK(window->handleKeyPress(enter, Mod{}) == (where == Where::Enabled));
        CHECK(bubbled == 1);
        CHECK(saved == (where == Where::Enabled ? 1 : 0));
    }
    SECTION("a switch toggles") {
        auto &toggle = body->add<Switch>("On");
        focus(toggle);
        press();
        CHECK(toggle.checked());
    }
}

TEST_CASE("UB-145: keypad Enter reaches a closing dialog's handler once", "[dialog][default-button][keyboard]") {
    Default          fixture{};
    std::vector<Key> keys{};
    int              saved = 0;
    auto            &input = fixture.dialog.body().add<TextInput>("Name");
    fixture.dialog.action("Save", [&] { ++saved; }, "primary");
    fixture.dialog.onKeyPress([&](Key key, Mod) { keys.push_back(key); });
    fixture.focus(input);
    CHECK(fixture.key(Key::KP_ENTER));
    CHECK(saved == 1);
    CHECK(fixture.window->overlay().children().empty());
    CHECK(keys == std::vector<Key>{Key::KP_ENTER});
}

// endregion

// region Which presses

TEST_CASE("UB-116: Enter with Ctrl, Alt or Super isn't the default button's", "[dialog][default-button][keyboard]") {
    Default   fixture{};
    const Mod mod  = GENERATE(Mod{.ctrl = true}, Mod{.alt = true}, Mod{.super = true});
    int       keys = 0;
    fixture.dialog.onKeyPress([&] { ++keys; }); // As far as a key goes in a dialog
    for (Div *from: {static_cast<Div *>(&fixture.cancel), &fixture.dialog.panel()}) {
        fixture.focus(*from);
        CHECK_FALSE(fixture.key(Key::ENTER, mod));
        CHECK_FALSE(fixture.key(Key::KP_ENTER, mod));
    }
    CHECK(keys == 4);
    CHECK(fixture.accepted + fixture.cancelled == 0);
}

TEST_CASE("UB-116: Enter held clicks the default button once", "[dialog][default-button][keyboard]") {
    Default   fixture{};
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    for (Div *from: {static_cast<Div *>(&fixture.cancel), &fixture.dialog.panel()}) {
        fixture.focus(*from);
        fixture.accepted = 0;
        fixture.key(enter);
        for (int i = 0; i < 3; ++i) {
            fixture.window->handleKeyRepeat(enter, Mod{});
            fixture.sys.layout();
        }
        fixture.window->handleKeyRelease(enter, Mod{});
        CHECK(fixture.accepted == 1);
    }
}

TEST_CASE("UB-116: the Enter that opened a dialog doesn't click its default button", "[dialog][default-button][keyboard]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    const Key        enter    = GENERATE(Key::ENTER, Key::KP_ENTER);
    int              accepted = 0;
    const auto       open     = [&] {
        window->overlay().open<Dialog>("Sure?").action("OK", [&] { ++accepted; }, "primary");
    };
    Div *from = nullptr;

    SECTION("from a button") { from = &window->appContainer().add<Button>("Open").onClick(open); }
    SECTION("from a handler that doesn't say it used the key") {
        from = &window->appContainer().add<TextInput>().onKeyPress(open);
    }
    SECTION("from a handler in another dialog that doesn't say it used the key") {
        auto &first = window->overlay().open<Dialog>("First");
        first.action("First", [] { FAIL_CHECK("covered"); }, "primary");
        from = &first.body().add<TextInput>().onKeyPress(open);
    }

    sys.layout();
    window->requestFocus(from, true);
    window->handleKeyPress(enter, Mod{});
    auto *dialog = window->overlay().top<Dialog>();
    REQUIRE(dialog != nullptr);
    REQUIRE(dialog->title() == "Sure?");
    window->handleKeyRepeat(enter, Mod{}); // Before its first frame, then after
    sys.layout();
    window->handleKeyRepeat(enter, Mod{});
    window->handleKeyRelease(enter, Mod{});
    sys.layout();
    CHECK(accepted == 0);
    CHECK(dialog->isOpen());

    // The next one does
    window->handleKeyPress(enter, Mod{});
    CHECK(accepted == 1);
}

// endregion

// region Under another popup

TEST_CASE("UB-116: a menu or a dialog over a dialog takes Enter", "[dialog][default-button][menu][keyboard]") {
    Default   fixture{};
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);

    SECTION("a menu, choosing its row") {
        int chosen = 0;
        fixture.window->requestFocus(&fixture.cancel, false); // By the mouse: the menu highlights no row at first
        fixture.window->openMenu({Menu::item("One", [&] { ++chosen; })}, fixture.cancel);
        fixture.sys.layout();
        fixture.key(enter);
        CHECK(chosen == 0);
        CHECK(fixture.accepted == 0);
        fixture.key(Key::DOWN);
        fixture.key(enter);
        CHECK(chosen == 1);
        CHECK(fixture.accepted == 0);
        fixture.key(enter); // Closed: the dialog's again
        CHECK(fixture.accepted == 1);
    }
    SECTION("a dialog, with its own default button") {
        int second = 0;
        fixture.window->overlay().open<Dialog>("Second").action("Yes", [&] { ++second; }, "primary");
        fixture.sys.layout();
        fixture.key(enter);
        CHECK(second == 1);
        CHECK(fixture.accepted == 0);
        fixture.key(enter);
        CHECK(fixture.accepted == 1);
    }
    SECTION("a dialog without one") {
        fixture.window->overlay().open<Dialog>("Second");
        fixture.sys.layout();
        CHECK_FALSE(fixture.key(enter));
        CHECK(fixture.accepted == 0);
        CHECK(fixture.outside == 0);
    }
}

// endregion

// region The click

TEST_CASE("UB-116: Enter on the default button closes the dialog and calls back, as a click does", "[dialog][default-button][keyboard]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &opener = window->appContainer().add<Button>("Open");
    sys.layout();
    window->requestFocus(&opener, true);
    std::vector<std::string> events{};
    auto                    &dialog = window->overlay().open<Dialog>("Rename");
    dialog.onClose([&] { events.emplace_back("closed"); });
    dialog.body().add<TextInput>("Name");
    dialog.action("Rename", [&] { events.emplace_back("renamed"); }, "primary")
          .onClick([&](const MouseEvent &event) {
              events.emplace_back(event.button == MouseButton::LEFT ? "left" : "other");
          });
    sys.layout();
    CHECK(window->handleKeyPress(Key::ENTER, Mod{}));
    sys.layout();
    CHECK(events == std::vector<std::string>{"closed", "renamed", "left"});
    CHECK(window->overlay().children().empty());
    CHECK(window->focusedDiv() == &opener);
}

TEST_CASE("UB-116: a default button's callback may remove the dialog, or the button", "[dialog][default-button][reentrancy]") {
    const auto       window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    const Key        enter     = GENERATE(Key::ENTER, Key::KP_ENTER);
    const bool       fromField = GENERATE(true, false);
    auto            &dialog    = window->overlay().open<Dialog>("Dialog");
    auto            &field     = dialog.body().add<TextInput>("Name");
    auto            &cancel    = dialog.action("Cancel");
    int              calls     = 0;
    std::function<void()> remove{};
    dialog.action("OK", [&] { ++calls; remove(); }, "primary", false);

    SECTION("the dialog") { remove = [&] { window->overlay().removeAll(); }; }
    SECTION("what is in the footer") { remove = [&] { dialog.footer().removeAll(); }; }

    sys.layout();
    window->requestFocus(fromField ? static_cast<Div *>(&field) : &cancel, true);
    CHECK(window->handleKeyPress(enter, Mod{}));
    sys.layout();
    CHECK(calls == 1);
}

// endregion
