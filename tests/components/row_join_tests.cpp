// Rows already selected as they join a group, which selects them: the selection's handler may remove, move or free
// the row, or its group, before `add` returns (UB-118).
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/components/DataGrid.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Sidebar.hpp>
#include <psychic-ui/components/Tree.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    struct Fixture {
        std::shared_ptr<TestWindow>       window{std::make_shared<TestWindow>()};
        std::unique_ptr<FakeSystemWindow> system{std::make_unique<FakeSystemWindow>(window, 800, 600)};

        Div &content() const { return window->appContainer(); }
        void layout() const { system->layout(); }
        void tab() const {
            window->handleKeyPress(Key::TAB, Mod{});
            layout();
        }
    };

    /**
     * A list that counts its children as `childAdded` and `childRemoved` tell it
     */
    struct CountingList : List {
        int childrenAdded{0};
        int childrenRemoved{0};

    protected:
        void childAdded(Div &child) override {
            List::childAdded(child);
            ++childrenAdded;
        }
        void childRemoved(Div &child) override {
            List::childRemoved(child);
            ++childrenRemoved;
        }
    };
}

TEST_CASE("Row join: a selected list row removed by the selection handler as it is added", "[row-join]") {
    const Fixture fixture;
    auto &        list  = fixture.content().add<CountingList>();
    auto &        first = list.row("First");
    fixture.layout();

    std::vector<bool> selections{};
    list.onSelectionChange(
        [&](ListRow *row) {
            selections.push_back(row != nullptr);
            if (row) {
                list.remove(*row);
            }
        }
    );
    auto row = std::make_shared<ListRow>("Selected");
    row->selected(true);

    SECTION("held by the app") {
        CHECK(&list.add(row) == row.get());
        CHECK(row->parent() == nullptr);
        CHECK(row->window() == nullptr);
    }
    SECTION("freed") {
        const std::weak_ptr<ListRow> weak = row;
        list.add(std::move(row));
        CHECK(weak.expired());
    }
    CHECK(selections == std::vector<bool>{true, false});
    CHECK(list.selection() == nullptr);
    CHECK(list.childCount() == 1);
    CHECK(list.childrenAdded == 2); // Told of each child once, and of the one that left after it had joined
    CHECK(list.childrenRemoved == 1);
    fixture.layout();
    fixture.tab();
    CHECK(first.hasFocus());
}

TEST_CASE("Row join: the selection handler gets a row that is all the way in", "[row-join]") {
    const Fixture fixture;
    auto &        list = fixture.content().add<CountingList>();
    auto &        old  = list.row("Old");
    list.select(&old);
    fixture.layout();

    int calls = 0;
    list.onSelectionChange(
        [&](const ListRow *row) {
            ++calls;
            REQUIRE(row);
            CHECK(row->window() == fixture.window.get());
            CHECK(list.childrenAdded == 2);
            CHECK(list.selection() == row);
            CHECK_FALSE(old.selected());
        }
    );
    auto row = std::make_shared<ListRow>("New");
    row->selected(true);
    list.add(row);
    CHECK(calls == 1);
    CHECK(row->selected());
    CHECK(row->focusEnabled());
    CHECK_FALSE(old.focusEnabled());
}

TEST_CASE("Row join: a selected list row moved to another list by the selection handler as it is added", "[row-join]") {
    const Fixture fixture;
    auto &        list  = fixture.content().add<CountingList>();
    auto &        other = fixture.content().add<CountingList>();
    fixture.layout();
    list.onSelectionChange(
        [&](ListRow *row) {
            if (row) {
                other.add(row->shared_from_this());
            }
        }
    );
    auto row = std::make_shared<ListRow>("Selected");
    row->selected(true);
    list.add(row);

    CHECK(row->parent() == &other);
    CHECK(list.childCount() == 0);
    CHECK(list.selection() == nullptr);
    CHECK(list.childrenAdded == 1);
    CHECK(list.childrenRemoved == 1);
    CHECK(other.childCount() == 1);
    CHECK(other.selection() == row.get());
    CHECK(other.childrenAdded == 1);
    CHECK(other.childrenRemoved == 0);
    fixture.layout();
    fixture.tab();
    CHECK(row->hasFocus());
}

TEST_CASE("Row join: a list freed with what holds it as a selected row is added", "[row-join]") {
    const Fixture             fixture;
    auto &                    panel = fixture.content().add<Div>();
    auto &                    list  = panel.add<Div>().add<List>();
    const std::weak_ptr<Div> weak  = list.weak_from_this();
    fixture.layout();
    list.onSelectionChange(
        [&](const ListRow *row) {
            if (row) {
                fixture.content().remove(panel);
            }
        }
    );
    auto row = std::make_shared<ListRow>("Selected");
    row->selected(true);
    SECTION("the row held by the app") {
        list.add(row);
    }
    SECTION("the row freed too") {
        const std::weak_ptr<ListRow> weakRow = row;
        list.add(std::move(row));
        CHECK(weakRow.expired());
    }
    CHECK(weak.expired());
    CHECK(fixture.content().childCount() == 0);
    fixture.layout();
}

TEST_CASE("Row join: a selected data grid row removed by the selection handler as it is added", "[row-join]") {
    const Fixture fixture;
    auto &        grid = fixture.content().add<DataGrid>();
    grid.columns({{"Name"}, {"Size"}});
    auto &first = grid.row({"First", "1"});
    fixture.layout();
    grid.onSelectionChange(
        [&](const DataGridRow *row) {
            if (row) {
                grid.body().remove(*row);
            }
        }
    );
    auto row = std::make_shared<DataGridRow>(std::vector<std::string>{"Selected", "2"});
    row->selected(true);
    const std::weak_ptr<DataGridRow> weak = row;
    SECTION("held by the app") {
        grid.body().add(row);
        CHECK(row->parent() == nullptr);
    }
    SECTION("freed") {
        grid.body().add(std::move(row));
        CHECK(weak.expired());
    }
    CHECK(grid.selection() == nullptr);
    CHECK(grid.rows().size() == 1);
    fixture.layout();
    fixture.tab(); // The sort headers come first
    fixture.tab();
    fixture.tab();
    CHECK(first.hasFocus());
}

TEST_CASE("Row join: a selected tree node removed by the selection handler as it is added", "[row-join]") {
    const Fixture fixture;
    auto &        tree  = fixture.content().add<Tree>();
    auto &        first = tree.node("First");
    fixture.layout();

    auto                          node  = std::make_shared<TreeNode>("Added");
    auto &                        inner = node->node("Inner");
    auto &                        last  = node->node("Last");
    const std::weak_ptr<TreeNode> weak  = node;

    SECTION("held by the app") {
        node->row().selected(true);
        tree.onSelectionChange([&](TreeNode *selected) { if (selected) { selected->parent()->remove(*selected); } });
        tree.add(node);
        CHECK(node->parent() == nullptr);
        CHECK(tree.nodes().size() == 1);
    }
    SECTION("freed") {
        node->row().selected(true);
        tree.onSelectionChange([&](TreeNode *selected) { if (selected) { selected->parent()->remove(*selected); } });
        tree.add(std::move(node));
        CHECK(weak.expired());
        CHECK(tree.nodes().size() == 1);
    }
    SECTION("a node nested in it, before others") {
        inner.row().selected(true);
        tree.onSelectionChange([&](TreeNode *selected) { if (selected) { selected->parent()->remove(*selected); } });
        tree.add(node);
        CHECK(node->nodes() == std::vector<TreeNode *>{&last});
        CHECK(tree.nodes().size() == 2);
    }
    SECTION("the node around the selected one") {
        inner.row().selected(true);
        tree.onSelectionChange([&](const TreeNode *selected) { if (selected) { tree.remove(*weak.lock()); } });
        tree.add(std::move(node));
        CHECK(weak.expired());
        CHECK(tree.nodes().size() == 1);
    }
    CHECK(tree.selection() == nullptr);
    CHECK(first.row().focusEnabled());
    fixture.layout();
    fixture.tab();
    CHECK(first.row().hasFocus());
}

TEST_CASE("Row join: a tree node added with several selected rows selects the last", "[row-join]") {
    const Fixture fixture;
    auto &        tree = fixture.content().add<Tree>();
    auto          node = std::make_shared<TreeNode>("Added");
    auto &        one  = node->node("One");
    auto &        two  = node->node("Two");
    node->row().selected(true);
    one.row().selected(true);
    two.row().selected(true);

    std::vector<TreeNode *> selections{};
    tree.onSelectionChange([&](TreeNode *selected) { selections.push_back(selected); });
    tree.add(node);
    CHECK(selections == std::vector<TreeNode *>{&two});
    CHECK(tree.selectedNode() == &two);
    CHECK(two.row().selected());
    CHECK_FALSE(node->row().selected());
    CHECK_FALSE(one.row().selected());
    CHECK_FALSE(one.row().classNames().contains("selected"));
}

TEST_CASE("Row join: a current sidebar item removed by the change handler as it is added", "[row-join]") {
    const Fixture fixture;
    auto &        sidebar = fixture.content().add<Sidebar>();
    auto &        section = sidebar.section("Section");
    auto &        first   = section.item("First");
    fixture.layout();
    sidebar.onChange(
        [&](const SidebarItem *item) {
            if (item) {
                section.remove(*item);
            }
        }
    );
    auto item = std::make_shared<SidebarItem>("Current");
    item->item("Nested");
    item->selected(true);
    const std::weak_ptr<SidebarItem> weak   = item;
    const unsigned int               before = section.childCount();
    SECTION("held by the app") {
        section.add(item);
        CHECK(item->parent() == nullptr);
        CHECK(item->items().size() == 1);
    }
    SECTION("freed") {
        section.add(std::move(item));
        CHECK(weak.expired());
    }
    CHECK(sidebar.current() == nullptr);
    CHECK(section.childCount() == before); // Its nested items went with it
    CHECK(sidebar.items() == std::vector<SidebarItem *>{&first});
    fixture.layout();
    fixture.tab();
    CHECK(first.hasFocus());
}

TEST_CASE("Row join: a child that leaves from its own added() hasn't joined its parent", "[row-join]") {
    struct Leaver : Div {
    protected:
        void added() override { parent()->remove(*this); }
    };
    const Fixture fixture;
    auto &        list = fixture.content().add<CountingList>();
    const auto    held = std::make_shared<Leaver>();
    list.add(held);
    CHECK(held->parent() == nullptr);
    CHECK(list.childCount() == 0);
    CHECK(list.childrenAdded == 0);
}
