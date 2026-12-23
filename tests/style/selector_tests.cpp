// Known bugs from review-2026-11.md, tagged [!shouldfail]: remove the tag in the commit that fixes one.
#include <cstddef>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/style/StyleSelector.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    int weight(const std::string &selector) {
        auto parsed = StyleSelector::fromSelector(selector);
        REQUIRE(parsed);
        return parsed->weight();
    }
}

// S1: StyleSelector::weight() adds 15 per id and 10 per tag and class, so classes and tags add up past an id
TEST_CASE("S1: an id outweighs any number of classes, as in CSS", "[style][selector][!shouldfail]") {
    CHECK(weight("#save") > weight(".a.b"));
    CHECK(weight("#save") > weight("div .a"));
}

TEST_CASE("S1: a pseudo-class weighs as much as a class, more than a tag", "[style][selector][!shouldfail]") {
    // (0,2,0) against (0,1,1)
    CHECK(weight(".a:hover") > weight("div .a"));
}

TEST_CASE("S1: pseudo-classes weigh the same, so the one declared last wins", "[style][selector][!shouldfail]") {
    CHECK(weight("button:disabled") == weight("button:hover"));
    CHECK(weight("button:focus") == weight("button:active"));
}

// S2: :focus-visible was missing from weight()'s switch
TEST_CASE("S2: :focus-visible weighs like any pseudo-class", "[style][selector]") {
    CHECK(weight("button:focus-visible") > weight("button"));
    CHECK(weight("button:focus-visible") == weight("button:focus"));
}

// S3: an unknown pseudo-class is dropped, so the rule matches what the selector without it matches
TEST_CASE("S3: an unknown pseudo-class is an invalid selector", "[style][selector][!shouldfail]") {
    auto window = std::make_shared<TestWindow>();
    CHECK_THROWS_AS(window->styleManager()->style(".probe:checked"), std::invalid_argument);
    CHECK_THROWS_AS(window->styleManager()->style(".probe:no-such-state"), std::invalid_argument);
}

// S3: :focus-within is the useful one to support, so that a group can show that one of its children has the focus
TEST_CASE("S3: :focus-within matches while a descendant has the focus", "[style][selector][!shouldfail]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &group  = window->appContainer().add<Div>().addClassName("group");
    auto            &button = group.add<Button>("Save");
    window->styleManager()->style(".group:focus-within").paddingLeft(5);
    window->styleManager()->invalidate();
    sys.layout();
    REQUIRE(group.computedStyle().paddingLeft() != Length{5});
    window->requestFocus(&button);
    sys.layout();
    CHECK(group.computedStyle().paddingLeft() == Length{5});
    window->requestFocus(&window->appContainer());
    sys.layout();
    CHECK(group.computedStyle().paddingLeft() != Length{5});
}

// S4: child combinators and selector lists parse as tags
TEST_CASE("S4: combinators and selector lists that aren't supported are invalid selectors", "[style][selector][!shouldfail]") {
    auto window = std::make_shared<TestWindow>();
    CHECK_THROWS_AS(window->styleManager()->style("list>row"), std::invalid_argument);
    CHECK_THROWS_AS(window->styleManager()->style("list > row"), std::invalid_argument);
    CHECK_THROWS_AS(window->styleManager()->style("a, b"), std::invalid_argument);
}

// S5: adding the first child or removing the last doesn't restyle the parent
TEST_CASE("S5: :empty stops matching once a child is added", "[style][selector][!shouldfail]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &box = window->appContainer().add<Div>().addClassName("box");
    window->styleManager()->style(".box:empty").paddingLeft(5);
    window->styleManager()->invalidate();
    sys.layout();
    REQUIRE(box.computedStyle().paddingLeft() == Length{5});
    box.add<Div>();
    sys.layout();
    CHECK(box.computedStyle().paddingLeft() != Length{5});
}

namespace {
    // Divs each the only child of the one before, with the classes given (several separated by spaces), the last of
    // which is matched
    struct Chain {
        explicit Chain(const std::vector<std::string> &classes) {
            for (const auto &names: classes) {
                Div *div = divs.empty() ? root.get() : &divs.back()->add<Div>();
                std::istringstream stream{names};
                for (std::string name; stream >> name;) {
                    div->addClassName(name);
                }
                divs.push_back(div);
            }
        }

        bool matches(const std::string &selector) const {
            auto parsed = StyleSelector::fromSelector(selector);
            REQUIRE(parsed);
            return parsed->matches(divs.back());
        }

        std::shared_ptr<Div> root{std::make_shared<Div>()};
        std::vector<Div *>   divs{};
    };

    bool matches(const std::string &selector, const std::vector<std::string> &classes) {
        return Chain{classes}.matches(selector);
    }
}

TEST_CASE("A child combinator that fails on the nearest ancestor is tried on the next ones", "[style][selector]") {
    SECTION("A > B C") {
        CHECK(matches(".a > .b .c", {"a", "b", "c"}));
        CHECK(matches(".a > .b .c", {"a", "b", "b", "c"}));
        CHECK(matches(".a > .b .c", {"a", "b", "x", "b", "x", "c"}));
        CHECK_FALSE(matches(".a > .b .c", {"a", "x", "b", "b", "c"}));
        CHECK_FALSE(matches(".a > .b .c", {"a", "c"}));
        CHECK_FALSE(matches(".a > .b .c", {"b", "a", "c"}));
        CHECK_FALSE(matches(".a > .b .c", {"b", "b", "c"}));
    }

    SECTION("A B > C") {
        CHECK(matches(".a .b > .c", {"a", "b", "c"}));
        CHECK(matches(".a .b > .c", {"a", "x", "b", "c"}));
        CHECK_FALSE(matches(".a .b > .c", {"a", "b", "x", "c"}));
        CHECK_FALSE(matches(".a .b > .c", {"a", "b", "c", "c"})); // The div itself never moves up
        CHECK_FALSE(matches(".a .b > .c", {"x", "b", "c"}));
    }

    SECTION("A > B > C") {
        CHECK(matches(".a > .b > .c", {"a", "b", "c"}));
        CHECK_FALSE(matches(".a > .b > .c", {"a", "b", "b", "c"}));
        CHECK_FALSE(matches(".a > .b > .c", {"a", "x", "b", "c"}));
        CHECK_FALSE(matches(".a > .b > .c", {"a", "b", "x", "c"}));
    }

    SECTION("A > B C > D") {
        CHECK(matches(".a > .b .c > .d", {"a", "b", "c", "d"}));
        CHECK(matches(".a > .b .c > .d", {"a", "b", "b", "x", "c", "d"}));
        CHECK_FALSE(matches(".a > .b .c > .d", {"a", "b", "b", "c", "x", "d"}));
        CHECK_FALSE(matches(".a > .b .c > .d", {"a", "x", "b", "c", "d"}));
    }

    SECTION("A > B > C D: the parts joined by > move up together") {
        CHECK(matches(".a > .b > .c .d", {"a", "b", "c", "b", "c", "d"}));
        CHECK(matches(".a > .b > .c .d", {"a", "b", "b c", "c", "d"})); // The places tried overlap
        CHECK_FALSE(matches(".a > .b > .c .d", {"a", "b", "x", "b", "c", "d"}));
    }

    SECTION("one div doesn't stand for two parts") {
        CHECK_FALSE(matches(".a > .b .c", {"a b", "c"}));
        CHECK_FALSE(matches(".a .b .c", {"a b", "c"}));
    }
}

TEST_CASE("Selectors match as if every ancestor were tried", "[style][selector]") {
    // The definition, trying everything: the first parts up to `part` match, that one on classes[div]
    struct Oracle {
        const std::vector<std::string> &classes;
        const std::vector<std::string> &parts;
        const std::vector<bool>        &child; // child[i]: parts[i] > parts[i + 1]

        bool matches(std::size_t part, std::size_t div) const {
            if (classes[div] != parts[part]) {
                return false;
            }
            if (part == 0) {
                return true;
            }
            for (std::size_t up = div; up-- > 0;) {
                if (matches(part - 1, up)) {
                    return true;
                }
                if (child[part - 1]) {
                    return false;
                }
            }
            return false;
        }
    };

    // Every selector of four parts on every chain of six divs, of two classes
    constexpr std::size_t partCount = 4;
    constexpr std::size_t divCount  = 6;

    std::vector<std::vector<std::string>> trees;
    std::vector<Chain>                    chains;
    for (unsigned int bits = 0; bits < (1u << divCount); ++bits) {
        auto &classes = trees.emplace_back();
        for (std::size_t i = 0; i < divCount; ++i) {
            classes.emplace_back((bits >> i) & 1u ? "a" : "b");
        }
        chains.emplace_back(classes);
    }

    int         matched = 0;
    std::string wrong;
    for (unsigned int bits = 0; bits < (1u << (2 * partCount - 1)); ++bits) {
        std::vector<std::string> parts;
        std::vector<bool>        child;
        std::string              selector;
        for (std::size_t i = 0; i < partCount; ++i) {
            parts.emplace_back((bits >> i) & 1u ? "a" : "b");
            selector += "." + parts.back();
            if (i + 1 < partCount) {
                child.push_back((bits >> (partCount + i)) & 1u);
                selector += child.back() ? " > " : " ";
            }
        }
        const auto parsed = StyleSelector::fromSelector(selector);
        for (std::size_t t = 0; t < trees.size(); ++t) {
            const bool expected = Oracle{trees[t], parts, child}.matches(partCount - 1, divCount - 1);
            matched += expected ? 1 : 0;
            if (parsed->matches(chains[t].divs.back()) != expected) {
                wrong += selector + (expected ? " misses" : " wrongly matches");
                for (const auto &name: trees[t]) {
                    wrong += " " + name;
                }
                wrong += "\n";
            }
        }
    }
    CHECK(matched > 0);
    CHECK(wrong == "");
}

// Trying every combination of ancestors would never end
TEST_CASE("A long selector that fails on a deep tree doesn't try every combination of ancestors", "[style][selector]") {
    const Chain chain{std::vector<std::string>(100, "a")};
    std::string descendants = ".b";
    std::string runs        = ".b";
    for (int i = 0; i < 20; ++i) {
        descendants += " .a";
        runs += " > .a .a";
    }
    CHECK_FALSE(chain.matches(descendants));
    CHECK_FALSE(chain.matches(runs));
}

TEST_CASE("The state of an ancestor past the nearest match restyles what its rule reaches", "[style][selector]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow sys{window, 800, 600};
    auto            &a     = window->appContainer().add<Div>().addClassName("a");
    auto            &inner = a.add<Div>().addClassName("b").add<Div>().addClassName("b");
    auto            &c     = inner.add<Div>().addClassName("c");
    window->styleManager()->style(".a:hover > .b .c").paddingLeft(5);
    window->styleManager()->style(".a.on > .b .c").paddingRight(6);
    window->styleManager()->invalidate();
    sys.layout();
    REQUIRE(c.computedStyle().paddingLeft() != Length{5});
    REQUIRE(c.computedStyle().paddingRight() != Length{6});

    a.setMouseOver(true);
    a.addClassName("on");
    sys.layout();
    CHECK(c.computedStyle().paddingLeft() == Length{5});
    CHECK(c.computedStyle().paddingRight() == Length{6});

    a.setMouseOver(false);
    a.removeClassName("on");
    sys.layout();
    CHECK(c.computedStyle().paddingLeft() != Length{5});
    CHECK(c.computedStyle().paddingRight() != Length{6});

    // Only the state of the ancestor the selector names
    inner.setMouseOver(true);
    sys.layout();
    CHECK(c.computedStyle().paddingLeft() != Length{5});
}
