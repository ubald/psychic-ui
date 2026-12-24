// A key bubbles up the focus path until a handler uses it, up to the window (review-2026-11.md, C1)
#include <chrono>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/CheckBox.hpp>
#include <psychic-ui/components/Chip.hpp>
#include <psychic-ui/components/ColorSwatches.hpp>
#include <psychic-ui/components/DataGrid.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/MenuButton.hpp> // IWYU pragma: keep: a MenuButton passed as a Div
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/Rows.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/SegmentedControl.hpp>
#include <psychic-ui/components/Select.hpp>
#include <psychic-ui/components/Sidebar.hpp>
#include <psychic-ui/components/Splitter.hpp>
#include <psychic-ui/components/SplitterDivider.hpp> // NOLINT(misc-include-cleaner): complete, to convert to a Div *
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextField.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/components/Tree.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

TEST_CASE("C1: a key a focused Button doesn't use reaches the app's shortcut", "[keyboard][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &app       = window->appContainer();
    int              shortcuts = 0;
    app.onKeyPress([&](Key key, Mod mod) {
        if (key == Key::S && mod.ctrl) {
            ++shortcuts;
        }
    });
    auto &button = app.add<Button>("Save");
    sys.layout();
    window->requestFocus(&button);
    window->handleKeyPress(Key::S, Mod{.ctrl = true});
    CHECK(shortcuts == 1);
}

TEST_CASE("C1: a key a focused list row doesn't use reaches the app's shortcut", "[keyboard][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    int              shortcuts = 0;
    window->appContainer().onKeyPress([&](Key key, Mod) {
        if (key == Key::DELETE) {
            ++shortcuts;
        }
    });
    auto &list = window->appContainer().add<List>();
    auto &row  = list.row("One");
    sys.layout();
    window->requestFocus(&row, true);
    window->handleKeyPress(Key::DELETE, Mod{});
    CHECK(shortcuts == 1);
}

namespace {
    /**
     * A window counting the keys that reach its own handler, as an app's shortcuts would
     */
    struct Shortcuts {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        int                         keys{0};
        int                         typed{0};

        Shortcuts() {
            window->onKeyPress([this] { ++keys; });
            window->onType([this] { ++typed; });
        }
    };
}

TEST_CASE("A key reaches the window's handler with nothing focused", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->focusedDiv() == nullptr);
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key bubbles up the focus path until a handler uses it", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &panel = shortcuts.window->appContainer().add<Div>();
    auto     &inner = panel.add<Div>();
    int       panelKeys = 0;
    int       innerKeys = 0;
    panel.onKeyPress([&](Key key, Mod) {
        ++panelKeys;
        return key == Key::P;
    });
    inner.onKeyPress([&] { ++innerKeys; }); // Returns nothing: doesn't use it
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&inner);

    CHECK(shortcuts.window->handleKeyPress(Key::P, Mod{}));
    CHECK(innerKeys == 1);
    CHECK(panelKeys == 1);
    CHECK(shortcuts.keys == 0);

    shortcuts.window->handleKeyPress(Key::Q, Mod{});
    CHECK(innerKeys == 2);
    CHECK(panelKeys == 2);
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key a focused Button uses doesn't reach the window", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    int       clicks = 0;
    auto     &button = shortcuts.window->appContainer().add<Button>("Play");
    button.onClick([&] { ++clicks; });
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&button, true);
    shortcuts.window->handleKeyPress(Key::SPACE, Mod{});
    CHECK(clicks == 1);
    CHECK(shortcuts.keys == 0);
}

TEST_CASE("A focused Range keeps the keys it moves by and lets the shortcuts through", "[keyboard][focus][range]") {
    Shortcuts shortcuts{};
    auto     &range = shortcuts.window->appContainer().add<Range<float>>(0.0f, 1.0f, 0.5f, nullptr);
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&range, true);

    // The arrows, Home and End, bare, held or with Shift
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.window->handleKeyRepeat(Key::UP, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    shortcuts.window->handleKeyPress(Key::DOWN, Mod{});
    shortcuts.window->handleKeyPress(Key::END, Mod{});
    CHECK(range.value() == 1.0f);
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    CHECK(range.value() == 0.0f);
    CHECK(shortcuts.keys == 0);

    // Keys it has no use for, and the arrows with Ctrl or Alt, which don't move it
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::F5, Mod{});
    CHECK(shortcuts.keys == 4);
    CHECK(range.value() == 0.0f);

    // Disabled, it keeps none
    range.enabled(false);
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.keys == 5);
    CHECK(range.value() == 0.0f);
}

TEST_CASE("A focused Splitter divider keeps the arrows it moves by and lets the rest through", "[keyboard][focus][splitter]") {
    Shortcuts shortcuts{};
    auto     &splitter = shortcuts.window->appContainer().add<Splitter>();
    splitter.width(600).height(400).defaultPosition(200);
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&splitter.divider(), true);

    // The arrows along it, pressed, held or with Shift
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(shortcuts.window->handleKeyRepeat(Key::RIGHT, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    CHECK(splitter.position() == 200 + (2 * Splitter::keyStep) - (Splitter::shiftSteps * Splitter::keyStep));
    CHECK(shortcuts.keys == 0);

    // The arrows across it, the arrows with Ctrl or Alt, and keys it has no use for
    const float position = splitter.position();
    shortcuts.window->handleKeyPress(Key::UP, Mod{});
    CHECK_FALSE(shortcuts.window->handleKeyRepeat(Key::DOWN, Mod{}));
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::RIGHT, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 5);
    CHECK(splitter.position() == position);
}

TEST_CASE("A text field keeps the keys it types and lets the shortcuts through", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &field = shortcuts.window->appContainer().add<TextInput>();
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&field, true);

    // A bare letter and its character, Space, Backspace with nothing to erase, Ctrl+A
    shortcuts.window->handleKeyPress(Key::S, Mod{});
    shortcuts.window->handleType("s");
    shortcuts.window->handleKeyPress(Key::S, Mod{.shift = true});
    shortcuts.window->handleType("S");
    shortcuts.window->handleKeyPress(Key::SPACE, Mod{});
    shortcuts.window->handleType(" ");
    shortcuts.window->handleKeyPress(Key::HOME, Mod{});
    shortcuts.window->handleKeyPress(Key::BACKSPACE, Mod{});
    shortcuts.window->handleKeyPress(Key::A, Mod{.ctrl = true});
    CHECK(field.text() == "sS ");
    CHECK(shortcuts.keys == 0);
    CHECK(shortcuts.typed == 0);

    // Shortcuts it has no use for, and the function keys
    shortcuts.window->handleKeyPress(Key::I, Mod{.ctrl = true});
    shortcuts.window->handleKeyPress(Key::LEFT, Mod{.alt = true});
    shortcuts.window->handleKeyPress(Key::F5, Mod{});
    CHECK(shortcuts.keys == 3);
    CHECK(field.text() == "sS ");
}

namespace {
    /**
     * The shortcuts of an app, pressed and held, with Ctrl, Alt or Super and any of its controls focused
     */
    struct Modified : Shortcuts {
        Div &app{window->appContainer()};
        int  repeats{0};
        int  acted{0}; // Counted by the tests, when the control does something

        Modified() {
            window->onKeyRepeat([this] { ++repeats; });
        }

        void focus(Div &div) {
            sys.layout();
            window->requestFocus(&div, true);
            REQUIRE(window->focusedDiv() == &div);
        }

        /**
         * Presses and holds each key with these modifiers: the window's own handlers get them all, the control does
         * nothing and keeps the focus
         */
        void letsThrough(const std::initializer_list<Key> list, const std::vector<Mod> &mods = modifiers()) {
            const Div *focused = window->focusedDiv();
            for (const Key key: list) {
                for (const Mod &mod: mods) {
                    CAPTURE(static_cast<int>(key), mod.shift, mod.ctrl, mod.alt, mod.super);
                    keys    = 0;
                    repeats = 0;
                    acted   = 0;
                    window->handleKeyPress(key, mod);
                    window->handleKeyRepeat(key, mod);
                    CHECK(keys == 1);
                    CHECK(repeats == 1);
                    CHECK(acted == 0);
                    CHECK(window->focusedDiv() == focused);
                }
            }
            keys  = 0;
            acted = 0;
        }

        static std::vector<Mod> modifiers() {
            return {{.ctrl = true}, {.alt = true}, {.super = true}, {.shift = true, .ctrl = true}, {.ctrl = true, .alt = true}};
        }

        /**
         * Presses a plain key, which the control uses
         */
        void uses(const Key key) {
            CAPTURE(static_cast<int>(key));
            acted = 0;
            CHECK(window->handleKeyPress(key, Mod{}));
            CHECK(acted == 1);
            CHECK(keys == 0);
        }
    };
}

TEST_CASE("Mod: Ctrl, Alt or Super makes a shortcut, Shift alone doesn't", "[keyboard]") {
    CHECK_FALSE(Mod{}.shortcut());
    CHECK_FALSE(Mod{.shift = true}.shortcut());
    for (const Mod &mod: Modified::modifiers()) {
        CHECK(mod.shortcut());
    }
}

TEST_CASE("UB-88: a focused button, box, switch or chip lets Ctrl, Alt and Super through", "[keyboard][focus]") {
    Modified   app{};
    const auto act = [&app] { ++app.acted; };

    SECTION("Button") {
        app.focus(app.app.add<Button>("Send").onClick(act));
        app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE});
        app.uses(Key::ENTER);
        app.uses(Key::SPACE);
    }
    SECTION("CheckBox") {
        app.focus(app.app.add<CheckBox>("Loop").onChange(act));
        app.letsThrough({Key::SPACE});
        app.uses(Key::SPACE);
    }
    SECTION("Switch") {
        app.focus(app.app.add<Switch>("Loop").onChange(act));
        app.letsThrough({Key::SPACE, Key::ENTER});
        app.uses(Key::SPACE);
        app.uses(Key::ENTER);
    }
    SECTION("Chip") {
        app.focus(app.app.add<Chip>("Open").removable(true).onClick(act).onDismiss(act));
        app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::BACKSPACE, Key::DELETE});
        app.uses(Key::ENTER);
        app.uses(Key::BACKSPACE);
    }
}

TEST_CASE("UB-88: a focused group of choices lets Ctrl, Alt and Super through", "[keyboard][focus]") {
    Modified   app{};
    const auto act = [&app] { ++app.acted; };

    SECTION("SegmentedControl") {
        auto &segments = app.app.add<SegmentedControl>(std::vector<Segment>{{"Day"}, {"Week"}, {"Month"}});
        segments.selected(1).onChange(act);
        app.focus(segments);
        app.letsThrough({Key::LEFT, Key::RIGHT, Key::UP, Key::DOWN, Key::HOME, Key::END});
        app.uses(Key::RIGHT);
    }
    SECTION("ColorSwatches") {
        auto &swatches = app.app.add<ColorSwatches>();
        swatches.selected(2).onChange(act);
        app.focus(swatches);
        REQUIRE(swatches.focusedSwatch() == 2);
        app.letsThrough({Key::LEFT, Key::RIGHT, Key::UP, Key::DOWN, Key::HOME, Key::END, Key::SPACE, Key::ENTER});
        CHECK(swatches.focusedSwatch() == 2);
        CHECK(app.window->handleKeyPress(Key::RIGHT, Mod{}));
        CHECK(swatches.focusedSwatch() == 3);
        app.uses(Key::SPACE);
    }
}

TEST_CASE("UB-88: a focused row lets Ctrl, Alt and Super through", "[keyboard][focus]") {
    Modified   app{};
    const auto act = [&app] { ++app.acted; };

    SECTION("List") {
        auto &list = app.app.add<List>().onSelectionChange(act);
        list.row("One");
        auto &two = list.row("Two");
        list.row("Three");
        app.focus(two);
        app.letsThrough({Key::UP, Key::DOWN, Key::HOME, Key::END, Key::SPACE});
        app.uses(Key::SPACE);
        app.uses(Key::DOWN);
    }
    SECTION("Tree") {
        auto &tree   = app.app.add<Tree>().onSelectionChange(act);
        auto &parent = tree.node("Parent");
        parent.node("Child");
        auto &open = tree.node("Open");
        open.node("Child");
        open.expanded(true);
        tree.onExpansionChange(act);
        app.focus(parent.row());
        app.letsThrough({Key::RIGHT, Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::DOWN, Key::END});
        app.uses(Key::RIGHT);
        app.focus(open.row());
        app.letsThrough({Key::LEFT, Key::ENTER, Key::UP, Key::HOME});
        app.uses(Key::LEFT);
    }
    SECTION("DataGrid") {
        auto &grid = app.app.add<DataGrid>().height(300).columns({{"Name"}});
        grid.row({"Beta"});
        auto &row = grid.row({"Alpha"});
        grid.onSelectionChange(act).onSortChange(act);
        app.focus(row);
        app.letsThrough({Key::UP, Key::HOME, Key::SPACE});
        app.uses(Key::UP);
        app.focus(*grid.header().children()[0]->children()[0]); // Its sort button
        app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::DOWN});
        app.uses(Key::ENTER);
        app.uses(Key::SPACE);
    }
    SECTION("Sidebar") {
        auto &sidebar = app.app.add<Sidebar>();
        auto &section = sidebar.section("Library");
        section.item("Inbox");
        auto &cues   = section.item("Cues");
        auto &nested = cues.item("Intro");
        cues.onClick(act);
        app.focus(cues);
        app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::RIGHT, Key::UP, Key::HOME});
        CHECK_FALSE(cues.expanded());
        app.uses(Key::ENTER);
        CHECK(app.window->handleKeyPress(Key::RIGHT, Mod{}));
        CHECK(cues.expanded());
        app.focus(nested);
        app.letsThrough({Key::LEFT});
        app.focus(cues);
        app.letsThrough({Key::LEFT});
        CHECK(cues.expanded());
    }
}

TEST_CASE("UB-134: a disabled focused sidebar item lets Enter and Space through", "[keyboard][focus][sidebar]") {
    Modified   app{};
    auto      &sidebar = app.app.add<Sidebar>();
    auto      &parent  = sidebar.section("Library").item("Cues");
    auto      &child   = parent.item("Intro");
    const auto keys    = {Key::ENTER, Key::KP_ENTER, Key::SPACE};
    const auto disable = [&](SidebarItem &item) {
        item.onClick([&] { ++app.acted; });
        app.focus(item);
        item.enabled(false);
        app.letsThrough(keys, {Mod{}});
        app.letsThrough(keys);
    };

    disable(parent);
    CHECK(sidebar.current() == nullptr);
    CHECK_FALSE(parent.expanded());

    parent.enabled(true);
    sidebar.select(&child);
    disable(child);
    CHECK(sidebar.current() == &child);
}

TEST_CASE("UB-134: navigation can leave a disabled focused sidebar item", "[keyboard][focus][sidebar]") {
    Modified app{};
    auto    &sidebar = app.app.add<Sidebar>();
    auto    &section = sidebar.section("Library");
    auto    &first   = section.item("Inbox");
    auto    &before  = section.item("Scenes");
    auto    &item    = section.item("Cues");
    auto    &after   = section.item("Fixtures");
    auto    &last    = section.item("Archive");
    app.focus(item);
    item.enabled(false);

    const auto move = [&](Key key, SidebarItem &to) {
        CHECK(app.window->handleKeyPress(key, {}));
        CHECK(to.hasFocus());
        CHECK(app.keys == 0);
        CHECK(sidebar.current() == nullptr);
    };
    SECTION("Up") { move(Key::UP, before); }
    SECTION("Down") { move(Key::DOWN, after); }
    SECTION("Home") { move(Key::HOME, first); }
    SECTION("End") { move(Key::END, last); }
}

TEST_CASE("UB-134: a sidebar uses Enter and Space only for a click", "[keyboard][focus][sidebar]") {
    Modified app{};
    auto    &section = app.app.add<Sidebar>().section("Library");
    auto    &item    = section.item("Inbox");
    item.onClick([&] { ++app.acted; });
    app.focus(item);

    SECTION("Enabled") {
        app.uses(Key::ENTER);
        app.uses(Key::KP_ENTER);
        app.uses(Key::SPACE);
        app.window->handleKeyRepeat(Key::SPACE, {});
        CHECK(app.acted == 1);
        CHECK(app.repeats == 1);
    }
    SECTION("Current but the focus is elsewhere in the sidebar") {
        app.uses(Key::ENTER);
        REQUIRE(item.current());
        app.focus(section);
        app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE}, {Mod{}});
    }
    SECTION("Disabled on click") {
        item.onClick([&] { item.enabled(false); });
        app.uses(Key::ENTER);
        CHECK_FALSE(item.enabled());
        app.letsThrough({Key::ENTER}, {Mod{}});
    }
    SECTION("Removed on click") {
        const auto removed = item.weak_from_this();
        item.onClick([&] { section.remove(item); });
        app.uses(Key::SPACE);
        CHECK(removed.expired());
    }
}

namespace {
    /**
     * Three rows of a List, a DataGrid or a Tree, the second one with the focus and nothing selected
     */
    struct FocusedRow : Modified {
        RowGroup      *group{nullptr};
        SelectableRow *first{nullptr};
        SelectableRow *row{nullptr};
        SelectableRow *last{nullptr};

        void list() {
            auto &list = app.add<List>();
            first = &list.row("One");
            row   = &list.row("Two");
            last  = &list.row("Three");
            list.onSelectionChange([this] { selectionUpdated(); });
            start(list);
        }

        void grid() {
            auto &grid = app.add<DataGrid>().height(300).columns({{"Name"}});
            first = &grid.row({"One"});
            row   = &grid.row({"Two"});
            last  = &grid.row({"Three"});
            grid.onSelectionChange([this] { selectionUpdated(); });
            start(grid);
        }

        void tree() {
            auto &tree = app.add<Tree>();
            first = &tree.node("One").row();
            row   = &tree.node("Two").row();
            last  = &tree.node("Three").row();
            tree.onSelectionChange([this] { selectionUpdated(); });
            start(tree);
        }

        std::function<void()> onSelection{}; // Once

    private:
        void selectionUpdated() {
            ++acted;
            if (const auto callback = std::exchange(onSelection, nullptr)) {
                callback();
            }
        }

        void start(RowGroup &rows) {
            group = &rows;
            focus(*row);
            REQUIRE(group->selection() == nullptr);
        }
    };

    /**
     * Runs a test in a section per component
     */
    template<class Test>
    void inEveryRowGroup(Test test) {
        FocusedRow rows{};
        SECTION("List") {
            rows.list();
            test(rows);
        }
        SECTION("DataGrid") {
            rows.grid();
            test(rows);
        }
        SECTION("Tree") {
            rows.tree();
            test(rows);
        }
    }
}

TEST_CASE("UB-177: a disabled focused row lets Space through", "[keyboard][focus][rows]") {
    inEveryRowGroup([](FocusedRow &rows) {
        rows.row->enabled(false);
        rows.letsThrough({Key::SPACE}, {Mod{}});
        rows.letsThrough({Key::SPACE});
        CHECK(rows.group->selection() == nullptr);

        // Another row selected, then itself
        rows.group->select(rows.last);
        rows.letsThrough({Key::SPACE}, {Mod{}});
        CHECK(rows.group->selection() == rows.last);
        rows.group->select(rows.row);
        rows.letsThrough({Key::SPACE}, {Mod{}});
        CHECK(rows.group->selection() == rows.row);

        // The only row the keyboard could go to
        rows.first->enabled(false);
        rows.last->visible(false);
        rows.sys.layout();
        rows.letsThrough({Key::SPACE}, {Mod{}});

        rows.row->enabled(true);
        rows.group->select(nullptr);
        rows.acted = 0;
        rows.uses(Key::SPACE);
        CHECK(rows.group->selection() == rows.row);
    });
}

TEST_CASE("UB-177: Space on an enabled focused row is used, selected already or not", "[keyboard][focus][rows]") {
    inEveryRowGroup([](FocusedRow &rows) {
        rows.uses(Key::SPACE);
        CHECK(rows.group->selection() == rows.row);

        rows.acted = 0;
        CHECK(rows.window->handleKeyPress(Key::SPACE, Mod{}));
        CHECK(rows.keys == 0);
        CHECK(rows.acted == 0);
        CHECK(rows.group->selection() == rows.row);

        rows.window->handleKeyRepeat(Key::SPACE, Mod{});
        CHECK(rows.repeats == 1);
    });
}

TEST_CASE("UB-177: Up, Down, Home and End leave a disabled focused row", "[keyboard][focus][rows]") {
    inEveryRowGroup([](FocusedRow &rows) {
        const auto leaves = [&](const Key key, SelectableRow *to) {
            CAPTURE(static_cast<int>(key));
            rows.row->enabled(true);
            rows.focus(*rows.row);
            rows.row->enabled(false);
            CHECK(rows.window->handleKeyPress(key, Mod{}));
            CHECK(rows.keys == 0);
            CHECK(to->hasFocus());
            CHECK(rows.group->selection() == to);
        };
        leaves(Key::UP, rows.first);
        leaves(Key::DOWN, rows.last);
        leaves(Key::HOME, rows.first);
        leaves(Key::END, rows.last);
    });
}

TEST_CASE("UB-177: Space is used when the selection's handler disables or removes the row, or the group", "[keyboard][focus][rows]") {
    inEveryRowGroup([](FocusedRow &rows) {
        const std::weak_ptr<Div> row   = rows.row->weak_from_this();
        const std::weak_ptr<Div> group = rows.group->weak_from_this();
        const auto               space = [&rows](std::function<void()> callback) {
            rows.onSelection = std::move(callback);
            CHECK(rows.window->handleKeyPress(Key::SPACE, Mod{}));
            CHECK(rows.keys == 0);
        };
        SECTION("Disables the row") {
            space([&rows] { rows.row->enabled(false); });
            CHECK(rows.group->selection() == rows.row);
            rows.window->handleKeyPress(Key::SPACE, Mod{});
            CHECK(rows.keys == 1);
        }
        SECTION("Disables the group") {
            space([&rows] { rows.group->enabled(false); });
            rows.window->handleKeyPress(Key::SPACE, Mod{});
            CHECK(rows.keys == 1);
        }
        SECTION("Removes the row") {
            space([&rows] {
                Div *removed = rows.row; // A tree's row goes with its node
                if (dynamic_cast<Tree *>(rows.group)) {
                    removed = removed->parent();
                }
                removed->parent()->remove(*removed);
            });
            CHECK(row.expired());
            CHECK(rows.group->selection() == nullptr);
        }
        SECTION("Removes the group") {
            space([&rows] { rows.app.remove(*rows.group); });
            CHECK(row.expired());
            CHECK(group.expired());
        }
    });
}

TEST_CASE("UB-177: a focused row lets Space through once what holds it is disabled or hidden", "[keyboard][focus][rows]") {
    Modified app{};
    auto    &list   = app.app.add<List>().onSelectionChange([&app] { ++app.acted; });
    auto    &holder = list.add<Div>();
    auto    &row    = holder.add<ListRow>("One");
    list.row("Two");
    app.focus(row);

    SECTION("Disabled") { holder.enabled(false); }
    SECTION("Hidden") { holder.visible(false); }
    SECTION("Not displayed") { holder.display(Display::None); }
    app.sys.layout();
    CHECK(app.window->focusedDiv() == &list); // The holder's parent
    app.letsThrough({Key::SPACE}, {Mod{}});
    CHECK(list.selection() == nullptr);
}

TEST_CASE("UB-88: a focused Select lets Ctrl, Alt and Super through, but Alt+Down and Alt+Up open it", "[keyboard][focus][select]") {
    Modified app{};
    auto    &select = app.app.add<Select>(std::vector<std::string>{"A", "B"});
    app.focus(select);
    app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE});
    app.letsThrough({Key::DOWN, Key::UP}, {{.ctrl = true}, {.super = true}, {.ctrl = true, .alt = true}});
    CHECK_FALSE(select.isOpen());

    Mod mod{};
    Key key = Key::DOWN;
    SECTION("Alt+Down") { mod.alt = true; }
    SECTION("Alt+Up") {
        mod.alt = true;
        key     = Key::UP;
    }
    SECTION("Down") {}
    SECTION("Enter") { key = Key::ENTER; }
    CHECK(app.window->handleKeyPress(key, mod));
    CHECK(select.isOpen());
    CHECK(app.keys == 0);
}

TEST_CASE("UB-88: a disabled Select keeps no key", "[keyboard][focus][select]") {
    Modified app{};
    auto    &select = app.app.add<Select>(std::vector<std::string>{"A", "B"});
    app.focus(select);
    select.enabled(false); // It keeps the focus
    app.letsThrough({Key::ENTER, Key::SPACE, Key::DOWN}, {Mod{}});
    CHECK_FALSE(select.isOpen());
}

TEST_CASE("UB-88: a Chip that can't be removed doesn't keep Backspace and Delete", "[keyboard][focus]") {
    Modified app{};
    auto    &chip = app.app.add<Chip>("Open").onDismiss([&app] { ++app.acted; });
    app.focus(chip);
    app.letsThrough({Key::BACKSPACE, Key::DELETE}, {Mod{}});
    chip.removable(true);
    app.uses(Key::DELETE);
}

TEST_CASE("UB-88: a disabled DataGrid header doesn't sort", "[keyboard][focus][datagrid]") {
    Modified app{};
    auto    &grid = app.app.add<DataGrid>().height(300).columns({{"Name"}});
    grid.row({"Beta"});
    grid.row({"Alpha"});
    grid.onSortChange([&app] { ++app.acted; });
    Div &sort = *grid.header().children()[0]->children()[0];
    app.focus(sort);
    sort.enabled(false); // It keeps the focus
    app.letsThrough({Key::ENTER, Key::KP_ENTER, Key::SPACE}, {Mod{}});
    grid.select(1); // Space isn't the selected row's either: the focus isn't on it
    app.letsThrough({Key::SPACE}, {Mod{}});
    CHECK(grid.sortColumn() == -1);
    sort.enabled(true);
    app.uses(Key::ENTER);
}

TEST_CASE("UB-143: a focused TextArea keeps Enter and Shift+Enter and lets shortcuts through", "[keyboard][focus]") {
    Modified app{};
    auto    &area = app.app.add<TextArea>();
    area.onChange([&app] { ++app.acted; });
    app.focus(area);

    SECTION("Ctrl, Alt or Super") {
        app.letsThrough({Key::ENTER, Key::KP_ENTER});
        CHECK(area.text().empty());
    }
    SECTION("Enter") {
        app.uses(Key::ENTER);
        CHECK(area.text() == "\n");
    }
    SECTION("Shift+Enter") {
        CHECK(app.window->handleKeyPress(Key::ENTER, Mod{.shift = true}));
        CHECK(app.keys == 0);
        CHECK(area.text() == "\n");
    }
}

TEST_CASE("UB-88: a focused SearchField lets modified Enter and Escape through", "[keyboard][focus][search]") {
    Modified app{};
    auto    &search = app.app.add<SearchField>("cue");
    search.onSubmit([&app] { ++app.acted; }).onChange([&app] { ++app.acted; });
    app.focus(search);
    app.letsThrough({Key::ENTER, Key::ESCAPE});
    CHECK(search.text() == "cue");
    app.uses(Key::ENTER);
    app.uses(Key::ESCAPE);
    CHECK(search.text().empty());
}

TEST_CASE("UB-88: a focused NumberStepper lets modified arrows, Enter and Escape through", "[keyboard][focus][stepper]") {
    Modified app{};
    auto    &stepper = app.app.add<NumberStepper>(5);
    stepper.onChange([&app] { ++app.acted; });
    app.focus(stepper);
    const auto caret = stepper.caret();
    app.letsThrough({Key::UP, Key::DOWN, Key::ENTER, Key::ESCAPE});
    CHECK(stepper.caret() == caret); // Editing doesn't take them for the caret's either
    stepper.text("12"); // Typed, not set yet
    app.letsThrough({Key::UP, Key::DOWN, Key::ENTER, Key::ESCAPE});
    CHECK(stepper.text() == "12");
    app.uses(Key::ENTER);
    CHECK(stepper.value() == 12);
    app.letsThrough({Key::ENTER}, {Mod{}}); // Nothing typed to set any more
    app.uses(Key::UP);

    // The combinations that edit text stay its own
    CHECK(app.window->handleKeyPress(Key::A, Mod{.ctrl = true}));
    CHECK(stepper.selection().second == 2);
    CHECK(app.window->handleKeyPress(Key::HOME, Mod{.ctrl = true}));
    CHECK(stepper.caret() == 0);
    CHECK(app.window->handleKeyPress(Key::RIGHT, Mod{.ctrl = true}));
    CHECK(stepper.caret() == 2);
    CHECK(app.keys == 0);

    // Read-only, the plain ones move the caret
    stepper.readOnly(true);
    app.letsThrough({Key::UP, Key::DOWN});
    CHECK(app.window->handleKeyPress(Key::UP, Mod{}));
    CHECK(app.keys == 0);
}

TEST_CASE("UB-88: a NumberStepper keeps Escape only while it has something to revert", "[keyboard][focus][stepper][dialog]") {
    Modified app{};
    SECTION("in a page") {
        auto &stepper = app.app.add<NumberStepper>(5);
        app.focus(stepper);
        app.letsThrough({Key::ESCAPE}, {Mod{}});
        stepper.text("12");
        CHECK(app.window->handleKeyPress(Key::ESCAPE, Mod{}));
        CHECK(stepper.text() == "5");
        CHECK(app.keys == 0);
        app.window->handleKeyPress(Key::ESCAPE, Mod{});
        CHECK(app.keys == 1);
    }
    SECTION("in a dialog, which it closes next") {
        const auto dialog = std::make_shared<Dialog>("Tempo");
        app.window->overlay().open(dialog);
        auto &stepper = dialog->body().add<NumberStepper>(5);
        app.focus(stepper);
        stepper.text("12");
        CHECK(app.window->handleKeyPress(Key::ESCAPE, Mod{}));
        CHECK(stepper.text() == "5");
        CHECK(dialog->isOpen());
        CHECK(app.window->handleKeyPress(Key::ESCAPE, Mod{}));
        CHECK_FALSE(dialog->isOpen());
        CHECK(app.keys == 0);
    }
}

TEST_CASE("Text typed with AltGr goes in the field", "[keyboard][focus]") {
    Modified app{};
    auto    &field = app.app.add<TextInput>();
    app.focus(field);
    // Its key comes with Ctrl and Alt on Windows, then what it types
    app.letsThrough({Key::Q}, {{.ctrl = true, .alt = true}});
    app.window->handleType("@");
    CHECK(field.text() == "@");
    CHECK(app.typed == 0);
}

TEST_CASE("A disabled text field keeps no key", "[keyboard][focus]") {
    Shortcuts shortcuts{};
    auto     &panel = shortcuts.window->appContainer().add<Div>();
    auto     &field = panel.add<TextInput>();
    shortcuts.sys.layout();
    shortcuts.window->requestFocus(&field, true);
    field.enabled(false);
    shortcuts.window->handleKeyPress(Key::S, Mod{});
    shortcuts.window->handleType("s");
    CHECK(shortcuts.keys == 1);
    CHECK(shortcuts.typed == 1);
}

TEST_CASE("Escape closes the topmost popup before the window's handler sees it", "[keyboard][focus][popup]") {
    Shortcuts shortcuts{};
    auto     &button = shortcuts.window->appContainer().add<Button>("Open");
    shortcuts.sys.layout();
    shortcuts.window->openMenu({Menu::item("One", [] {})}, button);
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->overlay().popups().size() == 1);
    CHECK(shortcuts.window->handleKeyPress(Key::ESCAPE, Mod{}));
    shortcuts.sys.layout();
    CHECK(shortcuts.window->overlay().popups().empty());
    CHECK(shortcuts.keys == 0);

    // With no popup left, Escape is the app's
    shortcuts.window->handleKeyPress(Key::ESCAPE, Mod{});
    CHECK(shortcuts.keys == 1);
}

TEST_CASE("A key doesn't leave a popup that traps the focus", "[keyboard][focus][popup]") {
    Shortcuts shortcuts{};
    auto     &button = shortcuts.window->appContainer().add<Button>("Open");
    shortcuts.sys.layout();
    const Menu &menu = shortcuts.window->openMenu({Menu::item("One", [] {})}, button);
    shortcuts.sys.layout();
    REQUIRE(shortcuts.window->focusedDiv() == &menu);
    shortcuts.window->handleKeyPress(Key::S, Mod{.ctrl = true});
    CHECK(shortcuts.keys == 0);
}

namespace {
    /**
     * A window with a menu open from a button, whose "More" row has a submenu, whose "Deeper" row has another
     */
    struct Submenus : Shortcuts {
        Button &button{window->appContainer().add<Button>("Open")};
        int     repeats{0};
        int     releases{0};

        Submenus() {
            window->onKeyRepeat([this] { ++repeats; });
            window->onKeyRelease([this] { ++releases; });
            sys.layout();
        }

        Menu &open(Div &anchor) {
            Menu &menu = window->openMenu(
                {
                    Menu::item("One", [] {}),
                    Menu::item("More", {Menu::item("Two", [] {}), Menu::item("Deeper", {Menu::item("Three", [] {})})}),
                }, anchor
            );
            sys.layout();
            return menu;
        }

        void hover(const Div &div) {
            int x = 0;
            int y = 0;
            div.localToGlobal(x, y);
            window->handleMouseMove(
                {
                    .x = static_cast<float>(x) + (static_cast<float>(div.getWidth()) / 2),
                    .y = static_cast<float>(y) + (static_cast<float>(div.getHeight()) / 2),
                }, false
            );
            sys.layout();
        }

        /**
         * Sends one key event of each kind that bubbles
         */
        void send() {
            window->handleKeyPress(Key::S, Mod{.ctrl = true});
            window->handleKeyRepeat(Key::S, Mod{.ctrl = true});
            window->handleKeyRelease(Key::S, Mod{.ctrl = true});
            window->handleType("s");
        }

        void checkReached(const int times) const {
            CHECK(keys == times);
            CHECK(repeats == times);
            CHECK(releases == times);
            CHECK(typed == times);
        }
    };
}

TEST_CASE("A key doesn't leave a menu whose submenu is open by hovering", "[keyboard][focus][popup][menu]") {
    Submenus fixture{};
    Menu    &menu = fixture.open(fixture.button);
    fixture.hover(*menu.rows()[1]);
    Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);
    REQUIRE(fixture.window->focusedDiv() == &menu); // Hovering leaves the focus

    SECTION("one level") {
        fixture.send();
        fixture.checkReached(0);
        // The menu still gets its own
        CHECK(fixture.window->handleKeyPress(Key::UP, Mod{}));
        CHECK(menu.highlighted() == 0);
    }

    SECTION("two levels, the focus in the first menu") {
        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        REQUIRE(fixture.window->focusedDiv() == &menu);
        fixture.send();
        fixture.checkReached(0);
    }

    SECTION("two levels, the focus in the submenu") {
        fixture.window->handleKeyPress(Key::RIGHT, Mod{});
        fixture.sys.layout();
        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        REQUIRE(fixture.window->focusedDiv() == sub);
        fixture.send();
        fixture.checkReached(0);
    }

    SECTION("once it is closed, they are the app's again") {
        menu.close();
        fixture.sys.layout();
        fixture.send();
        fixture.checkReached(1);
    }
}

TEST_CASE("Tab stays in the focused menu when hovering opens a submenu", "[keyboard][focus][popup][menu]") {
    const bool shift = GENERATE(false, true);
    CAPTURE(shift);
    Submenus fixture{};
    Menu    &menu = fixture.open(fixture.button);
    fixture.hover(*menu.rows()[1]);
    Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);
    REQUIRE(fixture.window->focusedDiv() == &menu);
    REQUIRE(sub->highlighted() == -1);

    SECTION("one level") {
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{.shift = shift}));
        CHECK(fixture.window->focusedDiv() == &menu);
        CHECK(menu.highlighted() == 1);
        CHECK(sub->highlighted() == -1);
    }

    SECTION("two levels") {
        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{.shift = shift}));
        CHECK(fixture.window->focusedDiv() == &menu);
    }

    SECTION("Right moved the focus into the submenu") {
        fixture.window->handleKeyPress(Key::RIGHT, Mod{});
        REQUIRE(fixture.window->focusedDiv() == sub);
        REQUIRE(sub->highlighted() == 0);
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{.shift = shift}));
        CHECK(fixture.window->focusedDiv() == sub);
        CHECK(sub->highlighted() == 0);

        fixture.hover(*sub->rows()[1]);
        REQUIRE(sub->submenu() != nullptr);
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{.shift = shift}));
        CHECK(fixture.window->focusedDiv() == sub);
        CHECK(sub->highlighted() == 1);
    }
}

TEST_CASE("Tab cannot return to a dialog under another popup", "[keyboard][focus][popup][dialog]") {
    Submenus fixture{};
    auto    &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto    &button = dialog.action("Menu", nullptr, "secondary", false);
    fixture.sys.layout();

    SECTION("a menu over the dialog") {
        Menu &menu = fixture.open(button);
        fixture.hover(*menu.rows()[1]);
        REQUIRE(menu.submenu() != nullptr);
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{}));
        CHECK(fixture.window->focusedDiv() == &menu);
    }

    SECTION("another dialog on top") {
        auto &top = fixture.window->overlay().open<Dialog>("On top");
        top.owner(dialog);
        top.action("Done");
        fixture.sys.layout();
        fixture.window->requestFocus(&button);
        REQUIRE(dialog.hasFocus());
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{}));
        CHECK(top.hasFocus());

        fixture.window->requestFocus(nullptr);
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{.shift = true}));
        CHECK(top.hasFocus());
    }

    SECTION("an unrelated non-modal popup that traps focus") {
        auto &top = fixture.window->overlay().open<Popup>();
        top.trapFocus(true);
        auto &inside = top.add<Button>("Inside");
        fixture.sys.layout();
        REQUIRE(dialog.hasFocus());
        CHECK(fixture.window->handleKeyPress(Key::TAB, Mod{}));
        CHECK(inside.hasFocus());
    }
}

TEST_CASE("A key doesn't leave a menu over a dialog, nor then the dialog", "[keyboard][focus][popup][menu][dialog]") {
    Submenus fixture{};
    auto    &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto    &button = dialog.action("Menu", nullptr, "secondary", false);
    int      dialogKeys = 0;
    dialog.onKeyPress([&] { ++dialogKeys; });
    fixture.sys.layout();
    Menu &menu = fixture.open(button);
    fixture.hover(*menu.rows()[1]);
    REQUIRE(menu.submenu() != nullptr);
    REQUIRE(fixture.window->focusedDiv() == &menu);
    fixture.send();
    CHECK(dialogKeys == 0);
    fixture.checkReached(0);

    menu.close();
    fixture.sys.layout();
    REQUIRE(dialog.hasFocus());
    fixture.send();
    CHECK(dialogKeys == 1);
    fixture.checkReached(0);
}

TEST_CASE("UB-166: Escape with Ctrl, Alt or Super reaches the app rather than close a popup", "[keyboard][focus][popup]") {
    Modified app{};
    auto    &button = app.app.add<Button>("Send");
    app.sys.layout();
    auto popup = std::make_shared<Popup>(); // Traps nothing, as a popover beside what one works on
    popup->width(200).height(100);
    app.window->overlay().open(popup);
    auto &inside = popup->add<Button>("Inside");

    SECTION("from a control of the page") {
        app.focus(button);
    }
    SECTION("from a control of the popup") {
        app.focus(inside);
    }
    app.letsThrough({Key::ESCAPE});
    CHECK(popup->isOpen());

    // Alone or with Shift, which makes no shortcut, it closes it
    const Mod mod{.shift = GENERATE(false, true)};
    CHECK(app.window->handleKeyPress(Key::ESCAPE, mod));
    CHECK_FALSE(popup->isOpen());
    CHECK(app.keys == 0);
}

TEST_CASE("UB-166: Escape with Ctrl, Alt or Super leaves a dialog open, its field edited or not", "[keyboard][focus][popup][dialog]") {
    Modified   app{};
    const auto dialog     = std::make_shared<Dialog>("Tempo");
    int        dialogKeys = 0;
    dialog->onKeyPress([&] { ++dialogKeys; });
    app.window->overlay().open(dialog);

    TextFieldBase *field = nullptr;
    std::string    text{};
    bool           edited = false;
    SECTION("an empty SearchField") {
        field = &dialog->body().add<SearchField>();
    }
    SECTION("a SearchField with text") {
        text   = "cue";
        edited = true;
        field  = &dialog->body().add<SearchField>(text);
    }
    SECTION("an unedited NumberStepper") {
        text  = "5";
        field = &dialog->body().add<NumberStepper>(5);
    }
    SECTION("an edited NumberStepper") {
        text   = "12";
        edited = true;
        field  = &dialog->body().add<NumberStepper>(5);
        field->text(text);
    }
    app.focus(*field);
    REQUIRE(field->takesEscape() == edited);

    for (const Mod &mod: Modified::modifiers()) {
        CAPTURE(mod.shift, mod.ctrl, mod.alt, mod.super);
        dialogKeys = 0;
        app.window->handleKeyPress(Key::ESCAPE, mod);
        CHECK(dialog->isOpen());
        CHECK(field->text() == text);
        CHECK(dialogKeys == 1);
        CHECK(app.keys == 0); // It doesn't leave the dialog, as any key
    }

    // Alone, the field's first when it has a use for it, then the dialog's
    CHECK(app.window->handleKeyPress(Key::ESCAPE, Mod{}));
    CHECK(dialog->isOpen() == edited);
    if (edited) {
        CHECK(app.window->handleKeyPress(Key::ESCAPE, Mod{}));
        CHECK_FALSE(dialog->isOpen());
    }
    CHECK(app.keys == 0);
}

TEST_CASE("UB-166: Escape closes the topmost menu whatever the modifiers", "[keyboard][focus][popup][menu]") {
    // As its other keys do (Ctrl+Enter chooses): a menu traps every key, so it is no shortcut of the app's there
    for (const Mod &mod: Modified::modifiers()) {
        CAPTURE(mod.shift, mod.ctrl, mod.alt, mod.super);
        Submenus    fixture{};
        const auto  menu = fixture.open(fixture.button).shared_from_this();
        const auto &top  = static_cast<Menu &>(*menu);
        fixture.hover(*top.rows()[1]);
        const auto sub = top.submenu()->shared_from_this();
        REQUIRE(fixture.window->focusedDiv() == menu.get()); // Hovering leaves the focus

        CHECK(fixture.window->handleKeyPress(Key::ESCAPE, mod));
        CHECK_FALSE(static_cast<Menu &>(*sub).isOpen());
        CHECK(top.isOpen());
        CHECK(fixture.window->handleKeyPress(Key::ESCAPE, mod));
        CHECK_FALSE(top.isOpen());
        CHECK(fixture.keys == 0);

        // With no menu left, it is the app's
        fixture.window->handleKeyPress(Key::ESCAPE, mod);
        CHECK(fixture.keys == 1);
    }
}

TEST_CASE("UB-166: Escape with a modifier hides a tooltip and reaches the app", "[keyboard][focus][popup][tooltip]") {
    using namespace std::chrono_literals;
    for (const Mod &mod: Modified::modifiers()) {
        CAPTURE(mod.shift, mod.ctrl, mod.alt, mod.super);
        Submenus fixture{};
        fixture.button.tooltip("Tip");
        fixture.hover(fixture.button);
        fixture.window->updatePopups(1000ms);
        fixture.window->updatePopups(1000ms + Window::tooltipDelay);
        REQUIRE(fixture.window->tooltip() != nullptr);
        fixture.window->handleKeyPress(Key::ESCAPE, mod);
        CHECK(fixture.window->tooltip() == nullptr);
        CHECK(fixture.keys == 1);
    }
}

TEST_CASE("A popup that is leaving keeps no key", "[keyboard][focus][popup][menu]") {
    Submenus fixture{};
    fixture.window->reducedMotion(false); // So that it takes time to leave
    const auto frame = [&](const std::chrono::milliseconds time) {
        fixture.window->updatePopups(time);
        fixture.window->updateAnimations(time);
        fixture.sys.layout();
    };
    Menu &menu = fixture.open(fixture.button);
    frame(std::chrono::milliseconds{0});
    frame(std::chrono::milliseconds{1000});
    fixture.hover(*menu.rows()[1]);
    frame(std::chrono::milliseconds{2000});
    frame(std::chrono::milliseconds{3000});
    const Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);

    // The submenu leaves: its menu, which has the focus, still keeps them
    fixture.hover(*menu.rows()[0]);
    REQUIRE(sub->exiting());
    REQUIRE(fixture.window->focusedDiv() == &menu);
    fixture.send();
    fixture.checkReached(0);

    // The menu leaves too: they are the app's, even with the focus put back in what is leaving
    menu.close();
    REQUIRE(menu.exiting());
    fixture.send();
    fixture.checkReached(1);
    fixture.window->requestFocus(&menu);
    REQUIRE(menu.hasFocus());
    fixture.send();
    fixture.checkReached(2);
}

namespace {
    /**
     * A container that sees the keys before what is in it, and takes one of them
     */
    class Capturing : public Div {
    public:
        Capturing(std::vector<std::string> &log, std::string name, const Key taken = Key::UNKNOWN) :
            _log(log),
            _name(std::move(name)),
            _taken(taken) {
            focusEnabled(true);
            onKeyPress([this] { _log.push_back(_name); });
        }

        bool captureKey(const Key key, const Mod /*mod*/) override {
            _log.push_back("capture " + _name);
            return key == _taken;
        }

    private:
        std::vector<std::string> &_log;
        std::string               _name;
        Key                       _taken;
    };
}

TEST_CASE("UB-116: a key is offered to what is around the focused div first, outermost first", "[keyboard][focus]") {
    const auto               window = std::make_shared<TestWindow>();
    FakeSystemWindow         sys{window, 800, 600};
    std::vector<std::string> log{};
    auto &outer   = window->appContainer().add<Capturing>(log, "outer");
    auto &inner   = outer.add<Capturing>(log, "inner", Key::ENTER);
    auto &focused = inner.add<Capturing>(log, "focused", Key::SPACE);
    sys.layout();
    window->requestFocus(&focused, true);

    window->handleKeyPress(Key::A, Mod{});
    CHECK(log == std::vector<std::string>{"capture outer", "capture inner", "focused", "inner", "outer"});

    log.clear();
    CHECK(window->handleKeyPress(Key::ENTER, Mod{}));
    CHECK(log == std::vector<std::string>{"capture outer", "capture inner"});

    // Not the focused div itself: its own handlers get the key
    log.clear();
    CHECK_FALSE(window->handleKeyPress(Key::SPACE, Mod{}));
    CHECK(log == std::vector<std::string>{"capture outer", "capture inner", "focused", "inner", "outer"});
}

TEST_CASE("UB-116: a popup that traps the focus keeps its keys from what is around it", "[keyboard][focus][popup]") {
    const auto               window = std::make_shared<TestWindow>();
    FakeSystemWindow         sys{window, 800, 600};
    std::vector<std::string> log{};
    auto &page = window->appContainer().add<Capturing>(log, "page", Key::ENTER);
    auto &popup = window->overlay().open<Popup>();
    popup.trapFocus(true);
    auto &around  = popup.add<Capturing>(log, "around");
    auto &focused = around.add<Capturing>(log, "focused");
    sys.layout();
    window->requestFocus(&page, false);
    window->requestFocus(&focused, true);
    CHECK_FALSE(window->handleKeyPress(Key::ENTER, Mod{}));
    CHECK(log == std::vector<std::string>{"capture around", "focused", "around"});
}
