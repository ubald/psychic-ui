// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/Div.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

// M7: Div::insertChild didn't detach the child from its old parent
TEST_CASE("M7: adding a child that has a parent moves it", "[div][children]") {
    auto             window = std::make_shared<TestWindow>();
    const FakeSystemWindow sys{window, 800, 600};
    auto            &parent1 = window->appContainer().add<Div>();
    auto            &parent2 = window->appContainer().add<Div>();
    auto             child   = std::make_shared<Div>();
    parent1.add(child);
    parent2.add(child);
    CHECK(parent1.childCount() == 0);
    CHECK(parent2.childCount() == 1);
    CHECK(child->parent() == &parent2);
}

TEST_CASE("A child added again to its parent moves among its siblings", "[div][children]") {
    auto  parent = std::make_shared<Div>();
    auto  a      = std::make_shared<Div>();
    auto  b      = std::make_shared<Div>();
    auto  child  = std::make_shared<Div>();
    parent->add(a);
    parent->add(b);
    parent->add(child);
    parent->add(a); // Last
    CHECK(parent->childIndex(a) == 2);
    parent->add(0, child); // First
    CHECK(parent->childIndex(child) == 0);
    CHECK(parent->childIndex(b) == 1);
    CHECK(parent->childCount() == 3);
    CHECK(a->parent() == parent.get());
    CHECK_THROWS_AS(parent->add(3, b), std::out_of_range); // Among the other two
    CHECK(b->parent() == parent.get());
}

TEST_CASE("Adding no child throws and leaves the parent as it was", "[div][children]") {
    auto        parent = std::make_shared<Div>();
    const auto &first  = parent->add<Div>();
    const auto &last   = parent->add<Div>();
    CHECK_THROWS_AS(parent->add(std::shared_ptr<Div>{}), std::invalid_argument);
    CHECK_THROWS_AS(parent->add(0, std::shared_ptr<Div>{}), std::invalid_argument);
    CHECK_THROWS_AS(parent->add(2, std::shared_ptr<Div>{}), std::invalid_argument);
    REQUIRE(parent->childCount() == 2);
    CHECK(parent->childIndex(&first) == 0);
    CHECK(parent->childIndex(&last) == 1);
}

namespace {
    /**
     * Takes a sibling out of their parent with it when it leaves, as a SidebarItem does with its nested items
     */
    class Leader: public Div {
    public:
        std::shared_ptr<Div> follower{std::make_shared<Div>()};

    protected:
        void removed() override {
            if (Div *container = follower->parent()) {
                container->remove(*follower);
            }
            Div::removed();
        }
    };
}

TEST_CASE("A child whose sibling leaves with it moves within its parent", "[div][children]") {
    auto  parent = std::make_shared<Div>();
    auto &first  = parent->add<Div>();
    auto  leader = std::make_shared<Leader>();
    parent->add(leader);
    parent->add(leader->follower);
    auto &last = parent->add<Div>();

    SECTION("last") {
        parent->add(leader);
        REQUIRE(parent->childCount() == 3);
        CHECK(parent->childIndex(&first) == 0);
        CHECK(parent->childIndex(&last) == 1);
        CHECK(parent->childIndex(leader) == 2);
    }

    SECTION("at an index among those that stay") {
        parent->add(2, leader);
        REQUIRE(parent->childCount() == 3);
        CHECK(parent->childIndex(&last) == 1);
        CHECK(parent->childIndex(leader) == 2);
    }

    SECTION("past the end of those that stay: it goes back where it was") {
        CHECK_THROWS_AS(parent->add(3, leader), std::out_of_range);
        REQUIRE(parent->childCount() == 3);
        CHECK(leader->parent() == parent.get());
        CHECK(parent->childIndex(&first) == 0);
        CHECK(parent->childIndex(leader) == 1);
        CHECK(parent->childIndex(&last) == 2);
    }

    SECTION("past the end from the start: nothing moves") {
        CHECK_THROWS_AS(parent->add(4, leader), std::out_of_range);
        REQUIRE(parent->childCount() == 4);
        CHECK(parent->childIndex(leader) == 1);
        CHECK(parent->childIndex(leader->follower) == 2);
    }
}

// M12: Div and Observer were polymorphic without a virtual destructor; only make_shared<Concrete> kept deleting
// through a base pointer safe
TEST_CASE("M12: Div has a virtual destructor", "[div]") {
    CHECK(std::has_virtual_destructor_v<Div>);
}
