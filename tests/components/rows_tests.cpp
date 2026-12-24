// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <memory>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/DataGrid.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Rows.hpp>
#include <psychic-ui/components/Sidebar.hpp>
#include <psychic-ui/components/Tree.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

// C4: DataGrid.cpp compares cells with strtod, which reads "Nancy" as NaN and "Infra" as infinity
TEST_CASE("C4: DataGrid sorts words that start like nan or inf as text", "[components][datagrid][!shouldfail]") {
    auto             window = std::make_shared<TestWindow>();
    const FakeSystemWindow sys{window, 800, 600};
    auto            &grid = window->appContainer().add<DataGrid>().columns({{"Name"}});
    grid.row({"Nancy"});
    grid.row({"Infra"});
    grid.row({"Bob"});
    grid.sort(0, SortOrder::Ascending);
    std::vector<std::string> order{};
    for (const DataGridRow *row: grid.dataRows()) {
        order.push_back(row->value(0));
    }
    CHECK(order == std::vector<std::string>{"Bob", "Infra", "Nancy"});
}

TEST_CASE("C8: removing the row that holds the list's Tab stop leaves the list reachable by Tab", "[components][list][focus]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &before = window->appContainer().add<Button>("Before");
    auto            &list   = window->appContainer().add<List>();
    auto            &first  = list.row("One");
    auto            &second = list.row("Two");
    list.row("Three");
    window->appContainer().add<Button>("After");
    sys.layout();
    list.remove(first);
    sys.layout();
    window->requestFocus(&before, true);
    window->focusNext(false);
    CHECK(window->focusedDiv() == &second);
}

namespace {
    /**
     * Rows between two buttons: where Tab goes from the first one, and the keys, with a frame after each
     */
    struct Keyboard {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        Button                      &before{window->appContainer().add<Button>("Before")};

        void key(Key key) {
            window->handleKeyPress(key, Mod{});
            sys.layout();
        }

        Div *tabFromBefore() {
            window->requestFocus(&before, true);
            key(Key::TAB);
            return window->focusedDiv();
        }

        void hideAfterTab(SelectableRow &first, SelectableRow &row) {
            first.enabled(false); // Tab to the second row without selecting it, then let Up reach the first
            sys.layout();
            REQUIRE(tabFromBefore() == &row);
            first.enabled(true);
            SECTION("Display::None") { row.display(Display::None); }
            SECTION("not visible") { row.visible(false); }
            sys.layout();
            REQUIRE_FALSE(row.hasFocus());
        }
    };

    struct ThreeRows : Keyboard {
        List    &list{window->appContainer().add<List>()};
        ListRow &first{list.row("One")};
        ListRow &second{list.row("Two")};
        ListRow &third{list.row("Three")};

        ThreeRows() {
            window->appContainer().add<Button>("After");
            sys.layout();
        }
    };
}

TEST_CASE("List: the arrows skip a row that isn't displayed", "[components][list][focus]") {
    ThreeRows t;
    SECTION("Display::None") { t.second.display(Display::None); }
    SECTION("not visible") { t.second.visible(false); }
    SECTION("disabled") { t.second.enabled(false); }
    t.sys.layout();
    t.window->requestFocus(&t.first, true);
    t.key(Key::DOWN);
    CHECK(t.list.selection() == &t.third);
    CHECK(t.window->focusedDiv() == &t.third);
    t.key(Key::UP);
    CHECK(t.list.selection() == &t.first);
    CHECK(t.tabFromBefore() == &t.first);
}

TEST_CASE("List: the row the keyboard is on can be hidden", "[components][list][focus]") {
    ThreeRows t;
    t.window->requestFocus(&t.first, true);
    t.key(Key::SPACE);
    REQUIRE(t.list.selection() == &t.first);
    t.first.display(Display::None);
    t.sys.layout();

    SECTION("Down goes on from its place") { t.key(Key::DOWN); }
    SECTION("Home goes to the first row that shows") { t.key(Key::HOME); }
    CHECK(t.list.selection() == &t.second);
    CHECK(t.window->focusedDiv() == &t.second);
}

TEST_CASE("UB-119: a hidden focused row loses the focus, the arrows go on from its place", "[components][list][focus]") {
    const bool displayed = GENERATE(false, true);
    CAPTURE(displayed);
    ThreeRows t;
    t.first.enabled(false); // Tab to the second row, which doesn't select it
    t.sys.layout();
    REQUIRE(t.tabFromBefore() == &t.second);
    t.first.enabled(true);
    if (displayed) {
        t.second.visible(false);
    } else {
        t.second.display(Display::None);
    }
    t.sys.layout();
    CHECK_FALSE(t.second.hasFocus());
    CHECK(t.window->focusedDiv() == &t.list);

    SECTION("Down") {
        t.key(Key::DOWN);
        CHECK(t.window->focusedDiv() == &t.third);
        CHECK(t.list.selection() == &t.third);
    }
    SECTION("Up") {
        t.key(Key::UP);
        CHECK(t.window->focusedDiv() == &t.first);
        CHECK(t.list.selection() == &t.first);
    }
    SECTION("Space selects nothing") {
        t.key(Key::SPACE);
        CHECK(t.list.selection() == nullptr);
    }
    SECTION("Tab goes to a row that shows") { CHECK(t.tabFromBefore() == &t.first); }
}

TEST_CASE("UB-119: a hidden focused sidebar item loses the focus, the arrows go on from its place", "[components][sidebar][focus]") {
    Keyboard k;
    auto     &section = k.window->appContainer().add<Sidebar>().section("Section");
    auto     &first   = section.item("First");
    auto     &second  = section.item("Second");
    auto     &third   = section.item("Third");
    int      clicks   = 0;
    second.onClick([&] { ++clicks; });
    k.sys.layout();
    REQUIRE(k.tabFromBefore() == &first);
    k.key(Key::DOWN); // Moves the focus only
    REQUIRE(second.hasFocus());
    second.display(Display::None);
    k.sys.layout();
    CHECK_FALSE(second.hasFocus());

    SECTION("Down") {
        k.key(Key::DOWN);
        CHECK(k.window->focusedDiv() == &third);
    }
    SECTION("Up") {
        k.key(Key::UP);
        CHECK(k.window->focusedDiv() == &first);
    }
    SECTION("Enter clicks nothing") { k.key(Key::ENTER); }
    CHECK(clicks == 0);
}

TEST_CASE("List: hiding the Tab stop gives it to a row that shows", "[components][list][focus]") {
    ThreeRows t;
    SECTION("the first row, nothing selected") {
        t.first.display(Display::None);
        t.sys.layout();
        CHECK(t.tabFromBefore() == &t.second);
    }
    SECTION("the selection, which gets it back when it shows again") {
        t.list.select(&t.third);
        t.third.display(Display::None);
        t.sys.layout();
        CHECK(t.tabFromBefore() == &t.first);
        CHECK(t.list.selection() == &t.third);
        t.third.display(Display::Flex);
        t.sys.layout();
        CHECK(t.tabFromBefore() == &t.third);
    }
    SECTION("the selection, disabled") {
        t.list.select(&t.third);
        t.third.enabled(false);
        t.sys.layout();
        CHECK(t.tabFromBefore() == &t.first);
    }
}

TEST_CASE("List: Tab follows inline changes before the next style pass", "[components][list][focus]") {
    const bool shift      = GENERATE(false, true);
    const bool show       = GENERATE(true, false);
    const bool useDisplay = GENERATE(true, false);
    CAPTURE(shift, show, useDisplay);
    Keyboard k;
    auto     &list   = k.window->appContainer().add<List>();
    auto     &group  = list.add<Div>();
    auto     &first  = group.add<ListRow>("One");
    auto     &second = list.row("Two");
    auto     &after  = k.window->appContainer().add<Button>("After");

    auto setShown = [&](Div &target, bool shown) {
        if (useDisplay) {
            target.display(shown ? Display::Flex : Display::None);
        } else {
            target.visible(shown);
        }
    };
    auto checkTab = [&](Div &target) {
        setShown(target, !show);
        k.sys.layout();
        if (show && &target != &list) {
            REQUIRE(k.tabFromBefore() == &second); // The second row holds the Tab stop until the first shows
        }
        k.window->requestFocus(shift ? &after : &k.before, true);
        setShown(target, show);
        k.window->handleKeyPress(Key::TAB, Mod{.shift = shift});
        if (!show && &target == &list) {
            CHECK(k.window->focusedDiv() == (shift ? &k.before : &after));
        } else {
            CHECK(k.window->focusedDiv() == (show ? &first : &second));
            CHECK(first.focusEnabled() == show);
            CHECK(second.focusEnabled() == !show);
        }
    };
    SECTION("the first row") { checkTab(first); }
    SECTION("the first row's container") { checkTab(group); }
    SECTION("the whole list") { checkTab(list); }
}

TEST_CASE("List: rows in a container that isn't displayed are skipped", "[components][list][focus]") {
    Keyboard k;
    auto     &list   = k.window->appContainer().add<List>();
    auto     &hidden = list.add<Div>();
    hidden.add<ListRow>("One");
    auto &second = list.row("Two");
    auto &group  = list.add<Div>();
    group.add<ListRow>("Three");
    auto &fourth = list.row("Four");
    hidden.display(Display::None);
    group.display(Display::None);
    k.sys.layout();

    CHECK(k.tabFromBefore() == &second);
    k.key(Key::DOWN);
    CHECK(list.selection() == &fourth);
    k.key(Key::HOME);
    CHECK(list.selection() == &second);
}

TEST_CASE("UB-125: Tab uses the hidden row's place when the list's Tab stop moves", "[components][list][focus]") {
    for (bool shift: {false, true}) {
        CAPTURE(shift);
        Keyboard k;
        auto &list   = k.window->appContainer().add<List>();
        Div  &first  = list.row("One");
        auto &second = list.row("Two");
        auto &after  = k.window->appContainer().add<Button>("After");
        list.select(&second);
        k.sys.layout();
        REQUIRE(k.tabFromBefore() == &second);
        second.display(Display::None);
        k.sys.layout();
        REQUIRE(k.window->handleKeyPress(Key::TAB, Mod{.shift = shift}));
        CHECK(k.window->focusedDiv() == (shift ? &first : &after));
        CHECK(list.selection() == &second);
    }
}

TEST_CASE("Tree: the keyboard skips nodes that aren't displayed", "[components][tree][focus]") {
    Keyboard k;
    auto     &tree   = k.window->appContainer().add<Tree>();
    auto     &parent = tree.node("Parent");
    auto     &hidden = parent.node("Hidden");
    hidden.node("Inside").expanded(true);
    auto &shown = parent.node("Shown");
    auto &last  = tree.node("Last");
    hidden.expanded(true).display(Display::None);
    k.sys.layout();

    REQUIRE(k.tabFromBefore() == &parent.row());
    k.key(Key::RIGHT); // Expands
    k.key(Key::RIGHT); // To the first child that shows
    CHECK(tree.selectedNode() == &shown);
    k.key(Key::UP);
    CHECK(tree.selectedNode() == &parent);
    k.key(Key::DOWN);
    CHECK(tree.selectedNode() == &shown);

    // Its parent can't be selected: Left stays
    parent.row().enabled(false);
    k.sys.layout();
    k.key(Key::LEFT);
    CHECK(tree.selectedNode() == &shown);

    // The whole branch goes, the Tab stop with it
    parent.display(Display::None);
    k.sys.layout();
    CHECK(k.tabFromBefore() == &last.row());
}

TEST_CASE("Tree: keys leave a hidden focused row alone", "[components][tree][focus]") {
    const Key  key      = GENERATE(Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::RIGHT, Key::LEFT);
    const bool expanded = GENERATE(false, true);
    CAPTURE(key, expanded);
    Keyboard k;
    auto     &tree   = k.window->appContainer().add<Tree>();
    auto     &first  = tree.node("First");
    auto     &parent = tree.node("Parent").expanded(expanded);
    parent.node("Child");
    auto &last = tree.node("Last");
    k.hideAfterTab(first.row(), parent.row());

    parent.row().onClick([]() { FAIL_CHECK("Clicked the hidden row"); });
    k.key(key);
    CHECK(tree.selectedNode() == nullptr);
    CHECK(parent.expanded() == expanded);
    CHECK_FALSE(parent.row().hasFocus());

    k.key(expanded ? Key::UP : Key::DOWN);
    auto &next = expanded ? first : last;
    CHECK(k.window->focusedDiv() == &next.row());
    CHECK(tree.selectedNode() == &next);
}

TEST_CASE("Tree: a child is reached in the frame its parent expands", "[components][tree][focus]") {
    Keyboard k;
    auto     &tree   = k.window->appContainer().add<Tree>();
    auto     &parent = tree.node("Parent");
    auto     &child  = parent.node("Child");
    k.sys.layout();
    k.window->requestFocus(&parent.row(), true);
    k.window->handleKeyPress(Key::RIGHT, Mod{}); // No frame between the keys
    k.window->handleKeyPress(Key::DOWN, Mod{});
    CHECK(tree.selectedNode() == &child);
}

TEST_CASE("Sidebar: the keyboard skips a section that isn't displayed", "[components][sidebar][focus]") {
    Keyboard k;
    auto     &sidebar = k.window->appContainer().add<Sidebar>();
    auto     &top     = sidebar.section("Top");
    auto     &inbox   = top.item("Inbox");
    auto     &middle  = sidebar.section("Middle");
    auto     &cues    = middle.item("Cues");
    auto     &patch   = sidebar.section("Bottom").item("Patch");
    k.sys.layout();
    sidebar.select(&cues);
    middle.display(Display::None);
    k.sys.layout();

    CHECK(k.tabFromBefore() == &inbox); // Not the current item, hidden with its section
    CHECK(sidebar.current() == &cues);
    k.key(Key::DOWN);
    CHECK(k.window->focusedDiv() == &patch);
    k.key(Key::UP);
    CHECK(k.window->focusedDiv() == &inbox);

    middle.display(Display::Flex);
    k.sys.layout();
    CHECK(k.tabFromBefore() == &cues);
}

TEST_CASE("Sidebar: keys leave a hidden focused row alone", "[components][sidebar][focus]") {
    const Key  key      = GENERATE(Key::ENTER, Key::KP_ENTER, Key::SPACE, Key::RIGHT, Key::LEFT);
    const bool expanded = GENERATE(false, true);
    CAPTURE(key, expanded);
    Keyboard k;
    auto     &sidebar = k.window->appContainer().add<Sidebar>();
    auto     &section = sidebar.section("Section");
    auto     &first   = section.item("First");
    auto     &parent  = section.item("Parent").expanded(expanded);
    parent.item("Child");
    auto &last = section.item("Last");
    k.hideAfterTab(first, parent);

    parent.onClick([]() { FAIL_CHECK("Clicked the hidden item"); });
    sidebar.onChange([](SidebarItem *) { FAIL_CHECK("Changed the current item"); });
    k.key(key);
    CHECK(sidebar.current() == nullptr);
    CHECK(parent.expanded() == expanded);
    CHECK_FALSE(parent.hasFocus());

    k.key(expanded ? Key::UP : Key::DOWN);
    CHECK(k.window->focusedDiv() == (expanded ? &first : &last));
    CHECK(sidebar.current() == nullptr);
}

// M8: removed() fires only on the root of a removed subtree, so a TreeNode's row never tells its tree it left
TEST_CASE("M8: a selected tree node moved to another tree stops being the first tree's selection", "[components][tree][!shouldfail]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &tree1 = window->appContainer().add<Tree>();
    auto            &tree2 = window->appContainer().add<Tree>();
    auto            &node  = tree1.node("a");
    sys.layout();
    tree1.select(0);
    REQUIRE(tree1.selection() != nullptr);
    auto keep = node.shared_from_this();
    node.parent()->remove(node);
    tree2.add(keep);
    sys.layout();
    CHECK(tree1.selection() == nullptr);
    // Free the row while tree1 lives: its destructor tells the group that still holds it (the hidden asan test
    // lets tree1 die first)
    tree2.removeAll();
    keep.reset();
}
