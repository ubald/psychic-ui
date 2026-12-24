// Handlers of `focused` and `blurred` that move the focus, or change what it moves to or from (M2 in
// review-2026-11.md, UB-172). They crashed or recursed until the stack overflowed, sanitizer or not.
#include <algorithm>
#include <chrono>
#include <map>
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
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/Style.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    /**
     * A system window that knows whether text input is on
     */
    struct TextSystemWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        bool textInput{false};
        void startTextInput() override { textInput = true; }
        void stopTextInput() override { textInput = false; }
    };

    struct F {
        std::shared_ptr<TestWindow>       window{std::make_shared<TestWindow>()};
        std::unique_ptr<TextSystemWindow> sys{std::make_unique<TextSystemWindow>(window, 800, 600)};
        std::vector<std::string>          events{};
        std::map<std::string, bool>       told{}; // Whether each was told it has the focus

        Div &app() const { return window->appContainer(); }
        void layout() const { sys->layout(); }
        void focus(Div &div, const bool visible = false) const { window->requestFocus(&div, visible); }

        /**
         * Record what a div is told, `+name` and `-name`; before the handlers under test subscribe. It is never told it
         * lost a focus it wasn't told it has.
         */
        template<class T>
        T &record(T &div, const std::string &name) {
            div.onFocus([this, name] {
                events.push_back("+" + name);
                told[name] = true;
            });
            div.onBlur([this, name] {
                events.push_back("-" + name);
                CHECK(told[name]);
                told[name] = false;
            });
            return div;
        }

        /**
         * A recorded div under a parent, that takes the focus or not
         */
        Div &div(Div &parent, const std::string &name, const bool takesFocus = true) {
            return record(parent.add<Div>().size(50, 20).focusEnabled(takesFocus), name);
        }

        std::vector<std::string> take() { return std::exchange(events, {}); }

        /**
         * The divs that have the focus are those from the window to `focused`, and no others
         */
        void checkFocus(const Div *focused) const {
            CHECK(window->focusedDiv() == focused);
            std::vector<const Div *> path{};
            for (const Div *div = focused; div; div = div->parent()) {
                path.push_back(div);
            }
            checkFlags(*window, path);
        }

        static void checkFlags(const Div &div, const std::vector<const Div *> &path) {
            CHECK(div.hasFocus() == (std::ranges::find(path, &div) != path.end()));
            for (const auto &child: div.children()) {
                checkFlags(*child, path);
            }
        }
    };

    using Events = std::vector<std::string>;
}

TEST_CASE("Focus events go outermost first, what loses the focus before what gets it", "[div][focus]") {
    F    fixture;
    Div &groupA = fixture.div(fixture.app(), "groupA", false);
    Div &divA   = fixture.div(groupA, "a");
    Div &groupB = fixture.div(fixture.app(), "groupB", false);
    Div &divB   = fixture.div(groupB, "b");
    fixture.layout();

    fixture.focus(divA);
    CHECK(fixture.take() == Events{"+groupA", "+a"});
    fixture.checkFocus(&divA);

    // Until everything that loses it was told, the focus is where it was
    groupA.onBlur([&] {
        CHECK_FALSE(groupA.hasFocus());
        CHECK(divA.hasFocus());
        CHECK(fixture.window->focusedDiv() == &divA);
    });
    groupB.onFocus([&] {
        CHECK_FALSE(divB.hasFocus());
        CHECK(fixture.window->focusedDiv() == &divB);
    });
    fixture.focus(divB);
    CHECK(fixture.take() == Events{"-groupA", "-a", "+groupB", "+b"});
    fixture.checkFocus(&divB);

    fixture.window->requestFocus(nullptr);
    CHECK(fixture.take() == Events{"-groupB", "-b"});
    fixture.checkFocus(nullptr);
}

TEST_CASE("A focus handler moves the focus elsewhere while it is on its way", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();

    group.onFocus([&] {
        fixture.focus(other);
        fixture.checkFocus(&other); // Moved already
    });
    fixture.focus(inner);
    CHECK(fixture.take() == Events{"+group", "-group", "+other"}); // `inner` never had it
    fixture.checkFocus(&other);

    // To a sibling of the div it was going to, each time
    Div &groupB = fixture.div(fixture.app(), "groupB", false);
    Div &divA   = fixture.div(groupB, "a");
    Div &divB   = fixture.div(groupB, "b");
    fixture.layout();
    groupB.onFocus([&] { fixture.focus(divB); });
    fixture.focus(divA);
    CHECK(fixture.take() == Events{"-other", "+groupB", "+b"});
    fixture.checkFocus(&divB);
}

TEST_CASE("A blur handler moves the focus to a third div", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &divA  = fixture.div(group, "a");
    Div &divB  = fixture.div(fixture.app(), "b");
    Div &divC  = fixture.div(fixture.app(), "c");
    fixture.layout();

    fixture.focus(divA);
    fixture.take();
    group.onBlur([&] { fixture.focus(divC); });
    fixture.focus(divB);
    CHECK(fixture.take() == Events{"-group", "-a", "+c"}); // `b` never had it
    fixture.checkFocus(&divC);
}

TEST_CASE("A handler that asks for the div being focused changes nothing", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(other);
    fixture.take();

    SECTION("The group around it, each time it is focused") {
        group.onFocus([&] { fixture.focus(inner); });
    }
    SECTION("The div itself") {
        inner.onFocus([&] { fixture.focus(inner); });
    }
    SECTION("The div that loses it") {
        other.onBlur([&] { fixture.focus(inner); });
    }
    fixture.focus(inner);
    CHECK(fixture.take() == Events{"-other", "+group", "+inner"});
    fixture.checkFocus(&inner);
}

TEST_CASE("A handler takes the focus from everything", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(other);
    fixture.take();

    SECTION("As it is focused") {
        group.onFocus([&] { fixture.window->requestFocus(nullptr); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "-group"});
    }
    SECTION("As it is blurred") {
        other.onBlur([&] { fixture.window->requestFocus(nullptr); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other"});
    }
    fixture.checkFocus(nullptr);
}

TEST_CASE("A div asks for the focus back as it loses it", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &divA  = fixture.div(group, "a");
    Div &divB  = fixture.div(fixture.app(), "b");
    fixture.layout();
    fixture.focus(divA);
    fixture.take();

    SECTION("The div") {
        divA.onBlur([&] { fixture.focus(divA); });
        fixture.focus(divB);
        CHECK(fixture.take() == Events{"-group", "-a", "+group", "+a"});
    }
    SECTION("The group around it, before the div was told: it keeps it") {
        group.onBlur([&] { fixture.focus(divA); });
        fixture.focus(divB);
        CHECK(fixture.take() == Events{"-group", "+group"});
    }
    fixture.checkFocus(&divA);
}

TEST_CASE("A focused div is removed, and its blur handler moves the focus", "[div][focus]") {
    F          fixture;
    Div       &group = fixture.div(fixture.app(), "group", false);
    const auto held  = std::make_shared<Div>();
    Div       &inner = fixture.record(group.add(held), "inner").focusEnabled(true);
    Div       &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(inner);
    fixture.take();

    SECTION("Elsewhere") {
        inner.onBlur([&] { fixture.focus(other); });
        group.remove(inner);
        CHECK(fixture.take() == Events{"-inner", "-group", "+other"});
        fixture.checkFocus(&other);
    }
    SECTION("Back to itself, which it can't get any more") {
        inner.onBlur([&] { fixture.focus(inner); });
        SECTION("Removed alone") { group.remove(inner); }
        SECTION("With everything around it") { group.removeAll(); }
        CHECK(fixture.take().front() == "-inner");
        fixture.checkFocus(&group);
    }
    CHECK_FALSE(inner.hasFocus());
    fixture.window->handleKeyPress(Key::A, Mod{});
}

TEST_CASE("Two divs that send the focus to each other stop", "[div][focus]") {
    F    fixture;
    Div &divA = fixture.div(fixture.app(), "a");
    Div &divB = fixture.div(fixture.app(), "b");
    fixture.layout();
    divA.onFocus([&] { fixture.focus(divB); });

    SECTION("As they are focused") {
        divB.onFocus([&] { fixture.focus(divA); });
    }
    SECTION("As one is focused and blurred") {
        divA.onBlur([&] { fixture.focus(divA); });
    }
    fixture.focus(divA);
    CHECK(fixture.events.size() > 2);
    CHECK(fixture.events.size() <= 2 * (Window::maxFocusRequests + 1));
    Div *holder = fixture.window->focusedDiv();
    CHECK((holder == &divA || holder == &divB));
    fixture.checkFocus(holder);

    // The next move starts afresh: its handlers are heard again
    fixture.take();
    fixture.focus(divA);
    CHECK(fixture.events.size() > 2);
    fixture.checkFocus(fixture.window->focusedDiv());
}

TEST_CASE("Divs that keep sending the focus to each other are removed", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &divA  = fixture.div(group, "a");
    Div &divB  = fixture.div(group, "b");
    fixture.layout();
    divB.onFocus([&] { fixture.focus(divA); });
    int count = 0;
    divA.onFocus([&] {
        fixture.focus(divB);
        // The innermost request was ignored, so one of the two has the focus: removed, it doesn't keep it
        if (++count == 1) {
            group.removeAll();
        }
    });
    fixture.focus(divA);
    fixture.checkFocus(&group);
    fixture.window->handleKeyPress(Key::A, Mod{});
}

TEST_CASE("A long chain of divs that each pass the focus on reaches its end", "[div][focus]") {
    F                  fixture;
    std::vector<Div *> chain{};
    for (int i = 0; i < 20; ++i) {
        chain.push_back(&fixture.div(fixture.app(), std::to_string(i)));
    }
    for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
        chain[i]->onFocus([&, i] { fixture.focus(*chain[i + 1]); });
    }
    fixture.layout();
    fixture.focus(*chain.front());
    fixture.checkFocus(chain.back());
}

TEST_CASE("A handler removes what is being focused", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    fixture.div(group, "sibling");
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(other);
    fixture.take();

    SECTION("As the focus leaves elsewhere: it stops at what is left") {
        other.onBlur([&] { group.removeAll(); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group"});
        fixture.checkFocus(&group);
    }
    SECTION("With what is around it") {
        other.onBlur([&] { fixture.app().remove(group); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other"});
        fixture.checkFocus(&fixture.app());
    }
    SECTION("As what is around it is focused") {
        group.onFocus([&] { group.removeAll(); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group"});
        fixture.checkFocus(&group);
    }
    SECTION("With what is around it, as that is focused") {
        group.onFocus([&] { fixture.app().remove(group); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "-group"});
        fixture.checkFocus(&fixture.app());
    }
    SECTION("Itself, as it is focused") {
        inner.onFocus([&] { group.remove(inner); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "+inner", "-inner"});
        fixture.checkFocus(&group);
    }
    SECTION("A sibling, which changes nothing") {
        other.onBlur([&] { group.remove(0U); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "+inner"});
        fixture.checkFocus(&inner);
    }
    fixture.window->handleKeyPress(Key::A, Mod{}); // Along the focus path
    fixture.layout();
}

TEST_CASE("A blur handler removes what loses the focus: it still goes where it was asked to", "[div][focus]") {
    F     fixture;
    Div  &group = fixture.div(fixture.app(), "group", false);
    auto &field = fixture.record(group.add<TextInput>("text"), "field");
    Div  &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(field);
    CHECK(fixture.sys->textInput);
    fixture.take();

    SECTION("The group, as it is told") {
        group.onBlur([&] { fixture.app().remove(group); });
    }
    SECTION("What is in it, before that was told") {
        group.onBlur([&] { group.removeAll(); });
    }
    SECTION("The field, as it is told") {
        field.onBlur([&] { group.remove(field); });
    }
    fixture.focus(other);
    CHECK(fixture.take() == Events{"-group", "-field", "+other"});
    fixture.checkFocus(&other);
    CHECK_FALSE(fixture.sys->textInput);
}

TEST_CASE("A blur handler removes what holds both the old focus and the new one", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &divA  = fixture.div(group, "a");
    Div &divB  = fixture.div(group, "b");
    fixture.layout();
    fixture.focus(divA);
    fixture.take();
    divA.onBlur([&] { fixture.app().remove(group); });
    fixture.focus(divB);
    CHECK(fixture.take() == Events{"-a", "-group"});
    fixture.checkFocus(&fixture.app());
}

TEST_CASE("A handler disables what is being focused", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    fixture.div(group, "before");
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(other);
    fixture.take();

    SECTION("The div: it doesn't take the focus") {
        other.onBlur([&] { inner.enabled(false); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group"});
        fixture.checkFocus(&group);
        // Tab goes on from its place, as from any div that doesn't take the focus
        Div &after = fixture.div(group, "after");
        fixture.layout();
        fixture.window->focusNext();
        fixture.checkFocus(&after);
    }
    SECTION("What is around it") {
        other.onBlur([&] { group.enabled(false); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other"});
        fixture.checkFocus(&fixture.app());
    }
    SECTION("What is around it, as that is focused") {
        group.onFocus([&] { group.enabled(false); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "-group"});
        fixture.checkFocus(&fixture.app());
    }
    SECTION("The div, once it has it: it keeps it, as any div only disabled itself") {
        inner.onFocus([&] { inner.enabled(false); });
        fixture.focus(inner);
        CHECK(fixture.take() == Events{"-other", "+group", "+inner"});
        fixture.checkFocus(&inner);
    }
}

TEST_CASE("A handler hides what is around the div being focused: the next frame takes the focus out", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(other);
    fixture.take();

    SECTION("Before") { other.onBlur([&] { group.visible(false); }); }
    SECTION("Meanwhile") { group.onFocus([&] { group.display(Display::None); }); }
    fixture.focus(inner);
    fixture.layout();
    CHECK(fixture.take() == Events{"-other", "+group", "+inner", "-group", "-inner"});
    fixture.checkFocus(&fixture.app());
}

TEST_CASE("Tab goes on from a div hidden while it had the focus, whatever its handler asks", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    fixture.div(group, "before");
    Div &field = fixture.div(group, "field");
    Div &after = fixture.div(group, "after");
    fixture.layout();
    fixture.focus(field);

    SECTION("nothing") {}
    SECTION("what is around it") { field.onBlur([&] { fixture.focus(group); }); }
    field.visible(false);
    fixture.layout();
    fixture.checkFocus(&group);
    CHECK(fixture.window->focusNext());
    fixture.checkFocus(&after);
}

TEST_CASE("A handler closes a popup while the focus moves", "[div][focus][popup]") {
    F     fixture;
    Div  &before = fixture.div(fixture.app(), "before");
    Div  &other  = fixture.div(fixture.app(), "other");
    fixture.layout();
    fixture.focus(before);
    Popup &popup = fixture.record(fixture.window->overlay().open<Popup>(), "popup");
    Div   &fieldA = fixture.div(popup, "a");
    Div   &fieldB = fixture.div(popup, "b");
    fixture.layout();

    // Removed at once, or still there to fade out
    const bool reduced = GENERATE(true, false);
    if (!reduced) {
        fixture.window->styleManager()->style("Popup.exiting").opacity(0.0f);
        popup.style(Style{}.transition(Property::opacity, Timing{std::chrono::milliseconds{100}}));
        fixture.layout();
    }
    fixture.window->reducedMotion(reduced);

    SECTION("As the focus leaves it: it goes where it was asked to") {
        fixture.focus(fieldA);
        fixture.take();
        popup.onBlur([&] { popup.close(); });
        fixture.focus(other);
        CHECK(fixture.take() == Events{"-popup", "-a", "+other"});
        if (!reduced) {
            CHECK(popup.exiting()); // Still there
        }
        fixture.checkFocus(&other);
    }
    SECTION("As the focus moves inside it: it goes back to what had it") {
        fixture.focus(fieldA);
        fixture.take();
        fieldA.onBlur([&] { popup.close(); });
        fixture.focus(fieldB);
        CHECK(fixture.take() == Events{"-a", "-popup", "+before"});
        fixture.checkFocus(&before);
    }
    SECTION("As it gets the focus") {
        fixture.take();
        popup.onFocus([&] { popup.close(); });
        fixture.focus(fieldA);
        CHECK(fixture.take() == Events{"-before", "+popup", "-popup", "+before"});
        fixture.checkFocus(&before);
    }
    SECTION("Before the focus gets to it") {
        fixture.take();
        before.onBlur([&] { popup.close(); });
        fixture.focus(fieldA);
        CHECK(fixture.take() == Events{"-before", "+before"});
        fixture.checkFocus(&before);
    }
}

TEST_CASE("A handler changes whether the focus shows", "[div][focus]") {
    F    fixture;
    Div &group = fixture.div(fixture.app(), "group", false);
    Div &inner = fixture.div(group, "inner");
    Div &other = fixture.div(fixture.app(), "other");
    fixture.window->styleManager()->style("Div:focus-visible").opacity(0.5f);
    fixture.layout();
    const auto rings = [&](const Div &div) { return div.computedStyle().opacity() == 0.5f; };

    SECTION("Going elsewhere, without a ring") {
        group.onFocus([&] { fixture.focus(other); });
        fixture.focus(inner, true);
        fixture.layout();
        CHECK_FALSE(fixture.window->focusVisible());
        CHECK_FALSE(rings(other));
        fixture.checkFocus(&other);
    }
    SECTION("Going elsewhere, with one") {
        group.onFocus([&] { fixture.focus(other, true); });
        fixture.focus(inner);
        fixture.layout();
        CHECK(fixture.window->focusVisible());
        CHECK(rings(other));
        CHECK_FALSE(rings(inner));
        fixture.checkFocus(&other);
    }
    SECTION("Of the div being focused, before it is") {
        group.onFocus([&] { fixture.focus(inner, true); });
        fixture.focus(inner);
        fixture.layout();
        CHECK(fixture.window->focusVisible());
        CHECK(rings(inner));
        CHECK(fixture.take() == Events{"+group", "+inner"});
    }
    SECTION("Of the div being focused, once it is") {
        inner.onFocus([&] { fixture.focus(inner, false); });
        fixture.focus(inner, true);
        fixture.layout();
        CHECK_FALSE(fixture.window->focusVisible());
        CHECK_FALSE(rings(inner));
        CHECK(fixture.take() == Events{"+group", "+inner"});
    }
}

TEST_CASE("Text input follows the focus that handlers move", "[div][focus][text]") {
    F     fixture;
    auto &fieldA = fixture.record(fixture.app().add<TextInput>("a"), "a");
    Div  &group  = fixture.div(fixture.app(), "group", false);
    auto &fieldB = fixture.record(group.add<TextInput>("b"), "b");
    Div  &plain  = fixture.div(fixture.app(), "plain");
    fixture.layout();
    fixture.focus(fieldA);
    CHECK(fixture.sys->textInput);
    fixture.take();

    SECTION("From a field to another, sent back to the first") {
        group.onFocus([&] { fixture.focus(fieldA); });
        fixture.focus(fieldB);
        fixture.checkFocus(&fieldA);
        CHECK(fixture.sys->textInput);
    }
    SECTION("From a field to another, sent to a div that takes no text") {
        fieldB.onFocus([&] { fixture.focus(plain); });
        fixture.focus(fieldB);
        fixture.checkFocus(&plain);
        CHECK_FALSE(fixture.sys->textInput);
    }
    SECTION("From a field to a div, sent to another field") {
        fieldA.onBlur([&] { fixture.focus(fieldB); });
        fixture.focus(plain);
        fixture.checkFocus(&fieldB);
        CHECK(fixture.sys->textInput);
        fixture.window->handleType("x");
        CHECK(fieldB.text() == "xb");
        CHECK(fieldA.text() == "a");
    }
    SECTION("A field focused again tells the system again, whatever is around it asks") {
        fixture.focus(fieldB);
        group.onFocus([&] { fixture.focus(fieldB); });
        fixture.sys->textInput = false; // The on-screen keyboard dismissed
        fixture.focus(fieldB);
        fixture.checkFocus(&fieldB);
        CHECK(fixture.sys->textInput);
    }
}
