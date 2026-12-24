// TextInput on TextField: the field takes the focus, the keys, typing and the mouse, and drives its skin's view
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <unicode/umachine.h>
#include <unicode/unistr.h>
#include "include/core/SkRect.h"
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/skins/base/TextInputSkinBase.hpp>
#include <psychic-ui/skins/desk/DeskSkins.hpp>
#include <psychic-ui/skins/pivotal/PivotalSkins.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/themes/Theme.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    struct Field {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            systemWindow{window, 800, 600};
        const Theme                 &theme{themes::pivotalDark};
        TextInput                   &input{window->appContainer().add<TextInput>("Hello world").width(200)};
        std::vector<std::string>    changes{};

        Field() {
            window->appContainer().alignItems(Align::Start).padding(8);
            input.onChange([this](const std::string &text) { changes.push_back(text); });
            layout();
        }

        void layout() { systemWindow.layout(); }

        [[nodiscard]] Text &view() const { return *input.skin()->textView(); }

        /**
         * Where the caret before the index is, in window coordinates, halfway down its line
         */
        [[nodiscard]] std::pair<float, float> at(unsigned int index) const {
            const SkRect caret = view().caretRect(index);
            int          x     = 0;
            int          y     = 0;
            view().localToGlobal(x, y, static_cast<int>(caret.fLeft), static_cast<int>(caret.centerY()));
            return {static_cast<float>(x), static_cast<float>(y)};
        }

        void press(std::pair<float, float> point, unsigned int clickCount = 0, Mod mod = Mod{}) {
            window->handleMouseButtonChange({.x = point.first, .y = point.second, .button = MouseButton::LEFT, .down = true, .modifiers = mod, .clickCount = clickCount});
        }

        void move(std::pair<float, float> point) {
            window->handleMouseMove({.x = point.first, .y = point.second}, true);
        }

        void release(std::pair<float, float> point) {
            window->handleMouseButtonChange({.x = point.first, .y = point.second, .button = MouseButton::LEFT, .down = false});
            layout();
        }

        void key(Key key, Mod mod = Mod{}) {
            window->handleKeyPress(key, mod);
            layout();
        }

        void type(const std::string &text) {
            for (const char character: text) {
                window->handleType(icu::UnicodeString(static_cast<UChar32>(character)));
            }
            layout();
        }

        void focus() {
            window->requestFocus(&input, true);
            layout();
        }
    };

    Mod shift() {
        Mod mod{};
        mod.shift = true;
        return mod;
    }

    Mod ctrl() {
        Mod mod{};
        mod.ctrl = true;
        return mod;
    }

    /**
     * Records when the window starts and stops the system's text input
     */
    struct TextInputWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        std::vector<std::string> calls{};
        int                      areas{0};
        int                      top{0};
        int                      width{0};
        int                      cursor{0};

        void startTextInput() override { calls.emplace_back("start"); }
        void stopTextInput() override { calls.emplace_back("stop"); }
        void setTextInputArea(int, int y, int w, int, int offset) override {
            ++areas;
            top    = y;
            width  = w;
            cursor = offset;
        }
    };

    using Calls = std::vector<std::string>;

    /**
     * Two fields and a div that takes the focus, in a window that records its text input
     */
    struct TextInputFixture {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        TextInputWindow             systemWindow{window};
        Div                         &group{window->appContainer().add<Div>()};
        TextInput                   &first{group.add<TextInput>("first").width(200)};
        TextInput                   &second{window->appContainer().add<TextInput>("second").width(200)};
        Div                         &other{window->appContainer().add<Div>().focusEnabled(true).size(100, 20)};

        TextInputFixture() { systemWindow.layout(); }

        /**
         * The calls since the last time
         */
        Calls calls() { return std::exchange(systemWindow.calls, {}); }

        void focus(Div &div) {
            window->requestFocus(&div);
            systemWindow.layout();
        }
    };
}

TEST_CASE("TextInput: a press on its text focuses the field, which matches :focus", "[components][text-input][focus]") {
    Field fixture;
    REQUIRE_FALSE(fixture.input.hasFocus());
    CHECK_FALSE(fixture.view().caretVisible());

    const auto end = fixture.at(11);
    fixture.press(end);
    fixture.release(end);
    CHECK(fixture.input.hasFocus());
    CHECK(fixture.input.computedStyle().borderColor() == fixture.theme.palette.accent); // `TextInput:focus`
    CHECK(fixture.view().caretVisible());
    CHECK(fixture.input.caret() == 11);

    // The keys reach the field, whatever div under it took the press
    fixture.type("!");
    CHECK(fixture.input.text() == "Hello world!");
}

TEST_CASE("TextInput: typing inserts at the caret and emits changed once per edit", "[components][text-input]") {
    Field fixture;
    fixture.focus();
    fixture.key(Key::END);
    CHECK(fixture.changes.empty()); // Moving the caret changes no text

    fixture.type("!?");
    CHECK(fixture.input.text() == "Hello world!?");
    CHECK(fixture.changes == std::vector<std::string>{"Hello world!", "Hello world!?"});
    CHECK(fixture.view().text() == "Hello world!?");
    CHECK(fixture.view().selection() == std::pair{13u, 13u});

    // Select all then Backspace: one edit
    fixture.key(Key::A, ctrl());
    fixture.key(Key::BACKSPACE);
    CHECK(fixture.input.text().empty());
    CHECK(fixture.changes.size() == 3);

    // Paste is one edit too
    fixture.window->setClipboardText("pasted");
    fixture.key(Key::V, ctrl());
    CHECK(fixture.input.text() == "pasted");
    CHECK(fixture.changes.size() == 4);

    // Setting the text isn't an edit
    fixture.input.text("set");
    fixture.layout();
    CHECK(fixture.changes.size() == 4);
    CHECK(fixture.view().text() == "set");
}

TEST_CASE("TextInput: pasting an empty clipboard changes nothing, and the key isn't the app's", "[components][text-input]") {
    Field fixture;
    int   shortcuts = 0;
    fixture.window->onKeyPress([&shortcuts](Key, Mod) { ++shortcuts; });
    fixture.focus();
    fixture.input.selection(6, 11);
    fixture.window->setClipboardText("");
    fixture.key(Key::V, ctrl());
    CHECK(fixture.input.text() == "Hello world");
    CHECK(fixture.input.selection() == std::pair{6u, 11u});
    CHECK(fixture.changes.empty());
    CHECK(shortcuts == 0);
}

TEST_CASE("TextInput: Shift+arrows extend the selection from the anchor", "[components][text-input]") {
    Field fixture;
    fixture.focus();
    fixture.key(Key::HOME);
    fixture.key(Key::RIGHT, shift());
    fixture.key(Key::RIGHT, shift());
    CHECK(fixture.input.selection() == std::pair{0u, 2u});
    CHECK(fixture.view().selection() == std::pair{0u, 2u});

    // Word by word with Ctrl
    Mod both = shift();
    both.ctrl = true;
    fixture.key(Key::RIGHT, both);
    CHECK(fixture.input.selection() == std::pair{0u, 5u});

    // Back over the anchor
    fixture.key(Key::HOME, shift());
    CHECK(fixture.input.selection() == std::pair{0u, 0u});
    fixture.key(Key::END, shift());
    fixture.type("x");
    CHECK(fixture.input.text() == "x");
}

TEST_CASE("TextInput: the mouse selects by dragging, a word by a double click", "[components][text-input][mouse]") {
    Field fixture;
    fixture.press(fixture.at(0));
    fixture.move(fixture.at(5));
    fixture.release(fixture.at(5));
    CHECK(fixture.input.selection() == std::pair{0u, 5u});

    // The drag ended with the release
    fixture.move(fixture.at(11));
    CHECK(fixture.input.selection() == std::pair{0u, 5u});

    // Shift extends from the anchor
    fixture.press(fixture.at(8), 1, shift());
    fixture.release(fixture.at(8));
    CHECK(fixture.input.selection() == std::pair{0u, 8u});

    // Two clicks: the word under the press
    fixture.press(fixture.at(7), 2);
    fixture.release(fixture.at(7));
    CHECK(fixture.input.selection() == std::pair{6u, 11u});
}

TEST_CASE("TextInput: read-only, it selects and copies but refuses edits", "[components][text-input][read-only]") {
    Field fixture;
    fixture.input.readOnly(true);
    fixture.focus();
    CHECK(fixture.input.readOnly());
    CHECK_FALSE(fixture.view().caretVisible()); // No caret: nothing to type at

    fixture.type("x");
    fixture.key(Key::BACKSPACE);
    CHECK(fixture.input.text() == "Hello world");

    fixture.key(Key::A, ctrl());
    CHECK(fixture.input.selection() == std::pair{0u, 11u});
    fixture.key(Key::C, ctrl());
    CHECK(fixture.window->clipboardText() == "Hello world");
    fixture.key(Key::X, ctrl());
    CHECK(fixture.input.text() == "Hello world");
    fixture.key(Key::V, ctrl());
    CHECK(fixture.input.text() == "Hello world");
    CHECK(fixture.changes.empty());

    // Editable again
    fixture.input.readOnly(false);
    CHECK(fixture.view().caretVisible());
    fixture.type("x");
    CHECK(fixture.input.text() == "x");
}

TEST_CASE("TextInput: disabled, it ignores typing, keys and presses", "[components][text-input][disabled]") {
    Field fixture;
    fixture.input.enabled(false);
    fixture.layout();
    fixture.press(fixture.at(11));
    fixture.release(fixture.at(11));
    fixture.type("x");
    fixture.key(Key::BACKSPACE);
    fixture.key(Key::A, ctrl());
    CHECK(fixture.input.text() == "Hello world");
    CHECK(fixture.input.selection() == std::pair{0u, 0u});
    CHECK_FALSE(fixture.view().caretVisible());
    CHECK(fixture.changes.empty());

    fixture.input.enabled(true);
    fixture.focus();
    fixture.type("x");
    CHECK(fixture.input.text() == "xHello world");
}

TEST_CASE("TextInput: disabled, a press doesn't focus it and :focus doesn't match", "[components][text-input][disabled][focus]") {
    Field fixture;
    fixture.focus();
    REQUIRE(fixture.input.hasFocus());
    fixture.press(fixture.at(0)); // Its own press keeps the focus
    fixture.release(fixture.at(0));
    REQUIRE(fixture.input.hasFocus());

    fixture.input.enabled(false);
    fixture.layout();
    fixture.press(fixture.at(11));
    fixture.release(fixture.at(11));
    CHECK_FALSE(fixture.input.hasFocus()); // The press focused what is around it
    CHECK(fixture.window->appContainer().hasFocus());
    CHECK(fixture.input.computedStyle().borderColor() != fixture.theme.palette.accent); // Not `TextInput:focus`
    CHECK_FALSE(fixture.view().caretVisible());
}

TEST_CASE("TextInput: a new skin shows the text and the selection", "[components][text-input][skin]") {
    Field fixture;
    fixture.focus();
    fixture.input.selection(6, 11);
    const Text *before = &fixture.view();

    fixture.input.skin("bare");
    fixture.layout();
    REQUIRE(&fixture.view() != before);
    CHECK(fixture.input.skin()->classNames().contains("bare"));
    CHECK(fixture.view().text() == "Hello world");
    CHECK(fixture.view().selection() == std::pair{6u, 11u});
    CHECK(fixture.view().caretVisible());

    // Bare: no chrome, no padding
    CHECK(fixture.input.skin()->computedStyle().paddingLeft() == Length{0});
    CHECK(fixture.input.skin()->computedStyle().borderLeft() == 0.0f);
    CHECK(fixture.input.skin()->computedStyle().backgroundColor().alpha() == 0);

    fixture.type("there");
    CHECK(fixture.input.text() == "Hello there");
}

namespace {
    /**
     * A press before the first character, dragged to the fifth. The field is away from the window's edge and the old skin
     * is held, so that a drag still asking the old view selects the wrong characters rather than reading freed memory.
     */
    std::shared_ptr<TextInputSkin> startDrag(Field &fixture) {
        fixture.input.marginLeft(60);
        fixture.layout();
        fixture.press(fixture.at(0));
        fixture.move(fixture.at(5));
        REQUIRE(fixture.input.selection() == std::pair{0u, 5u});
        return fixture.input.skin();
    }

    /**
     * The drag goes on in the field's current view, both ways, until the release
     */
    void checkDragGoesOn(Field &fixture) {
        fixture.move(fixture.at(8));
        CHECK(fixture.input.selection() == std::pair{0u, 8u});
        CHECK(fixture.view().selection() == std::pair{0u, 8u});
        fixture.move(fixture.at(3));
        CHECK(fixture.input.selection() == std::pair{0u, 3u});
        fixture.release(fixture.at(3));
        fixture.move(fixture.at(11));
        CHECK(fixture.input.selection() == std::pair{0u, 3u});
    }
}

TEST_CASE("TextInput: a drag selection goes on in a skin set by hand, once it is laid out", "[components][text-input][mouse][skin]") {
    Field      fixture;
    const auto before = startDrag(fixture);
    const auto point  = fixture.at(8);

    fixture.input.skin(std::make_shared<TextInputSkinBase>());
    REQUIRE(fixture.input.skin() != before);
    fixture.move(point); // The new view has no geometry yet: nothing to ask it
    CHECK(fixture.input.selection() == std::pair{0u, 5u});
    CHECK(fixture.view().selection() == std::pair{0u, 5u});

    fixture.layout();
    checkDragGoesOn(fixture);
}

TEST_CASE("TextInput: a drag selection waits while the field has no skin", "[components][text-input][mouse][skin]") {
    Field      fixture;
    const auto before = startDrag(fixture);
    const auto point  = fixture.at(8);

    fixture.input.skin(std::shared_ptr<TextInputSkin>{});
    fixture.move(point);
    CHECK(fixture.input.selection() == std::pair{0u, 5u});
    fixture.layout();
    fixture.move(point);
    CHECK(fixture.input.selection() == std::pair{0u, 5u});

    fixture.input.skin(std::make_shared<TextInputSkinBase>());
    fixture.layout();
    checkDragGoesOn(fixture);
}

TEST_CASE("TextInput: a drag selection goes on in the skin of another variant or skin set", "[components][text-input][mouse][skin]") {
    Field      fixture;
    const auto before = startDrag(fixture);

    SECTION("variant") {
        fixture.input.skin("bare");
    }
    SECTION("skin set") {
        fixture.window->skinSet<DeskSkins>();
    }
    fixture.layout();
    REQUIRE(fixture.input.skin() != before);
    CHECK(fixture.input.selection() == std::pair{0u, 5u});
    checkDragGoesOn(fixture);
}

TEST_CASE("TextInput: the selection shows only while the field has the focus", "[components][text-input][skins]") {
    Field fixture;
    fixture.input.selection(0, 5);
    fixture.layout();
    CHECK(fixture.view().selection() == std::pair{0u, 5u});
    CHECK(fixture.view().computedStyle().selectionBackgroundColor().alpha() == 0); // Pivotal hides it

    fixture.focus();
    CHECK(fixture.view().computedStyle().selectionBackgroundColor() == fixture.theme.palette.accentSoft);
}

TEST_CASE("TextInput: one line scrolls to show its caret", "[components][text-input]") {
    Field fixture;
    fixture.input.text(std::string(80, 'w'));
    fixture.focus();
    CHECK(fixture.view().offsetX() == 0.0f);

    fixture.key(Key::END);
    CHECK(fixture.view().offsetX() > 0.0f);
    const SkRect caret = fixture.view().caretRect(80);
    CHECK(caret.fLeft <= static_cast<float>(fixture.view().getWidth()));
    CHECK(caret.fLeft >= 0.0f);

    fixture.key(Key::HOME);
    CHECK(fixture.view().offsetX() == 0.0f);

    // Deleting at the end scrolls back
    fixture.key(Key::END);
    fixture.key(Key::A, ctrl());
    fixture.key(Key::BACKSPACE);
    CHECK(fixture.view().offsetX() == 0.0f);
}

TEST_CASE("TextInput: text input stops when the focused field is disabled, and starts when it is enabled again", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    fixture.focus(fixture.first);
    CHECK(fixture.calls() == Calls{"start"});

    fixture.first.enabled(false);
    CHECK(fixture.calls() == Calls{"stop"});
    fixture.first.enabled(true); // It kept the focus
    CHECK(fixture.calls() == Calls{"start"});

    fixture.first.enabled(false);
    fixture.focus(fixture.other);
    CHECK(fixture.calls() == Calls{"stop"}); // Once: not again on the blur
    fixture.first.enabled(true); // Without the focus
    CHECK(fixture.calls().empty());
}

TEST_CASE("UB-119: a focused field that gets hidden loses the focus and takes no typing", "[components][text-input][text-input-state][focus]") {
    TextInputFixture fixture;
    const auto       styles = std::make_shared<StyleManager>();
    fixture.window->setStyleManager(styles);
    fixture.window->skinSet<PivotalSkins>();
    styles->style(".invisible").visible(false);
    styles->style(".gone").display(Display::None);
    fixture.systemWindow.layout();
    int blurs = 0;
    fixture.first.onBlur([&] { ++blurs; });
    fixture.focus(fixture.first);
    REQUIRE(fixture.first.hasFocus());
    REQUIRE(fixture.calls() == Calls{"start"});

    SECTION("not visible, at the next frame") {
        fixture.first.visible(false);
        fixture.systemWindow.layout();
    }
    SECTION("not displayed, at the next frame") {
        fixture.first.display(Display::None);
        fixture.systemWindow.layout();
    }
    SECTION("not visible, at the next key") {
        fixture.first.visible(false);
        fixture.window->handleType("x");
    }
    SECTION("not displayed, at the next key") {
        fixture.first.display(Display::None);
        fixture.window->handleKeyPress(Key::DELETE, Mod{});
    }
    SECTION("not visible by a rule") {
        fixture.first.addClassName("invisible");
        fixture.systemWindow.layout();
    }
    SECTION("not displayed by a rule") {
        fixture.first.addClassName("gone");
        fixture.systemWindow.layout();
    }
    CHECK(blurs == 1);
    CHECK_FALSE(fixture.first.hasFocus());
    CHECK(fixture.window->focusedDiv() == &fixture.group); // What is around it
    CHECK(fixture.calls() == Calls{"stop"});

    fixture.window->handleType("x");
    fixture.window->handleKeyPress(Key::DELETE, Mod{});
    fixture.systemWindow.layout();
    CHECK(fixture.first.text() == "first");
    CHECK(blurs == 1);
    CHECK(fixture.calls().empty());

    // Shown again, it doesn't take the focus back by itself, but it can
    fixture.first.removeClassName("invisible").removeClassName("gone").visible(true).display(Display::Flex);
    fixture.systemWindow.layout();
    CHECK_FALSE(fixture.first.hasFocus());
    fixture.focus(fixture.first);
    CHECK(fixture.first.hasFocus());
    CHECK(fixture.calls() == Calls{"start"});
}

TEST_CASE("TextInput: text input stops when the focused field turns read-only, and starts when it is editable again", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    fixture.focus(fixture.first);
    fixture.calls();

    fixture.first.readOnly(true);
    CHECK(fixture.calls() == Calls{"stop"});
    fixture.first.readOnly(false);
    CHECK(fixture.calls() == Calls{"start"});

    // Both in the way: it starts once neither is
    fixture.first.readOnly(true);
    fixture.first.enabled(false);
    CHECK(fixture.calls() == Calls{"stop"});
    fixture.first.readOnly(false);
    CHECK(fixture.calls().empty());
    fixture.first.enabled(true);
    CHECK(fixture.calls() == Calls{"start"});

    fixture.first.readOnly(true);
    fixture.focus(fixture.other);
    CHECK(fixture.calls() == Calls{"stop"});
    fixture.focus(fixture.first); // Read-only, it doesn't start
    CHECK(fixture.calls().empty());
}

TEST_CASE("UB-126: starting text input supplies the current caret even without a new edit", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    auto             &system = fixture.systemWindow;
    fixture.first.readOnly(true);
    fixture.focus(fixture.first);
    fixture.first.selection(3, 3);
    CHECK(system.areas == 0);
    fixture.first.readOnly(false);
    CHECK(fixture.calls() == Calls{"start"});
    CHECK(system.areas == 1);
    CHECK(system.cursor > 0);

    system.areas = 0;
    fixture.first.enabled(false);
    system.layout();
    CHECK(system.areas == 0);
    fixture.first.enabled(true);
    CHECK(system.areas == 1);
    system.layout();
    system.layout();
    CHECK(system.areas == 1);

    fixture.first.readOnly(true);
    fixture.window->windowResized(800, 600);
    system.layout();
    CHECK(fixture.calls() == Calls{"stop", "start", "stop"});
    CHECK(system.areas == 1);
    fixture.focus(fixture.other);
    fixture.first.readOnly(false);
    fixture.window->windowResized(800, 600);
    system.layout();
    CHECK(system.areas == 1);
}

TEST_CASE("UB-126: a field focused before its first layout waits for its view", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    auto             &input = fixture.group.add<TextInput>("Hello").width(200);
    fixture.window->requestFocus(&input);
    CHECK(fixture.systemWindow.areas == 0);
    fixture.systemWindow.layout();
    CHECK(fixture.systemWindow.areas == 1);
    CHECK(fixture.systemWindow.width > 0);
}

TEST_CASE("UB-126: the text input area follows its field without moving the caret", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    auto             &system = fixture.systemWindow;
    fixture.focus(fixture.first);
    const int top = system.top;
    system.areas = 0;
    fixture.group.paddingTop(20);
    system.layout();
    CHECK(system.top == top + 20);
    fixture.group.scrollY(-8);
    system.layout();
    CHECK(system.top == top + 12);
    fixture.second.width(100); // An unrelated layout
    system.layout();
    CHECK(system.areas == 2);

    fixture.window->windowResized(800, 600); // A scale change can leave the logical size alone
    system.layout();
    system.layout();
    CHECK(system.areas == 3);
}

TEST_CASE("TextInput: text input stops once when the focused field leaves its window", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    fixture.focus(fixture.first);
    fixture.calls();

    SECTION("removed") {
        fixture.group.remove(fixture.first);
        CHECK(fixture.calls() == Calls{"stop"});
    }
    SECTION("removed with its container") {
        fixture.window->appContainer().remove(fixture.group);
        CHECK(fixture.calls() == Calls{"stop"});
    }
    SECTION("removed while disabled") {
        fixture.first.enabled(false);
        fixture.group.remove(fixture.first);
        CHECK(fixture.calls() == Calls{"stop"});
    }
    SECTION("moved to another window") {
        TextInputFixture another;
        const auto       field = fixture.group.children().front();
        another.group.add(field);
        another.systemWindow.layout();
        CHECK(fixture.calls() == Calls{"stop"});
        CHECK(another.calls().empty()); // The focus stayed behind

        another.focus(*field);
        CHECK(another.calls() == Calls{"start"});
        another.focus(another.other);
        CHECK(another.calls() == Calls{"stop"});
        CHECK(fixture.calls().empty());
    }
}

TEST_CASE("TextInput: text input stays on when the focus goes from one field to another", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    fixture.focus(fixture.first);
    CHECK(fixture.calls() == Calls{"start"});
    fixture.focus(fixture.second);
    CHECK(fixture.calls() == Calls{"stop", "start"});
    fixture.focus(fixture.first); // Backwards in document order
    CHECK(fixture.calls() == Calls{"stop", "start"});

    // From a field disabled meanwhile
    fixture.first.enabled(false);
    fixture.focus(fixture.second);
    CHECK(fixture.calls() == Calls{"stop", "start"});
}

TEST_CASE("TextInput: edits and caret moves leave text input as it is", "[components][text-input][text-input-state]") {
    TextInputFixture fixture;
    fixture.focus(fixture.first);
    fixture.calls();
    fixture.window->handleType(icu::UnicodeString("x"));
    fixture.window->handleKeyPress(Key::RIGHT, Mod{});
    fixture.first.text("set");
    fixture.systemWindow.layout();
    CHECK(fixture.calls().empty());

    // Focused again (a press on it), it asks again: the on-screen keyboard may have been dismissed
    fixture.focus(fixture.first);
    CHECK(fixture.calls() == Calls{"start"});
}

TEST_CASE("TextInput: setting its own text from onChange keeps typing in order", "[components][text-input]") {
    Field fixture;
    fixture.input.text("abc");
    fixture.input.onChange([&fixture](const std::string &text) { fixture.input.text(text); });
    fixture.focus();
    fixture.key(Key::END);
    fixture.type("de");
    CHECK(fixture.input.text() == "abcde");
    CHECK(fixture.input.caret() == 5);
    CHECK(fixture.view().selection() == std::pair{5u, 5u});

    fixture.key(Key::HOME);
    fixture.key(Key::RIGHT);
    fixture.type("12");
    CHECK(fixture.input.text() == "a12bcde");
    CHECK(fixture.input.caret() == 3);
    CHECK(fixture.view().selection() == std::pair{3u, 3u});
}

TEST_CASE("TextInput: setting the text it has keeps the selection", "[components][text-input]") {
    Field fixture;
    fixture.focus();
    fixture.input.selection(2, 7);
    fixture.input.text("Hello world");
    CHECK(fixture.input.selection() == std::pair{2u, 7u});
    CHECK(fixture.view().selection() == std::pair{2u, 7u});
    fixture.type("x");
    CHECK(fixture.input.text() == "Hexorld");
}

TEST_CASE("TextInput: an onChange that sets another text keeps the caret where one types", "[components][text-input]") {
    Field fixture;

    // What is typed is what the model does next: the caret shown and the one typed at agree
    const auto agree = [&fixture] {
        CHECK(fixture.view().text() == fixture.input.text());
        CHECK(fixture.view().selection() == std::pair{fixture.input.caret(), fixture.input.caret()});
    };

    SECTION("upper-cased") {
        fixture.input.text("ad");
        fixture.input.onChange(
            [&fixture](std::string text) {
                for (char &character: text) {
                    character = character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
                }
                fixture.input.text(text);
            }
        );
        fixture.focus();
        fixture.input.selection(1, 1);
        fixture.type("bc");
        CHECK(fixture.input.text() == "ABCD");
        CHECK(fixture.input.caret() == 3);
        agree();
        fixture.key(Key::BACKSPACE);
        CHECK(fixture.input.text() == "ABD");
        CHECK(fixture.input.caret() == 2);
        agree();
    }

    SECTION("filtered") {
        fixture.input.text("14");
        fixture.input.onChange(
            [&fixture](std::string text) {
                std::erase_if(text, [](const char character) { return character < '0' || character > '9'; });
                fixture.input.text(text);
            }
        );
        fixture.focus();
        fixture.input.selection(1, 1);
        fixture.type("a2b3c"); // The refused characters don't push the caret over what follows
        CHECK(fixture.input.text() == "1234");
        CHECK(fixture.input.caret() == 3);
        agree();
    }

    SECTION("UB-157: filtering a digit before a sharp s that expands to SS") {
        fixture.input.text("\u00DF");
        fixture.input.onChange([&fixture](std::string text) {
            std::erase_if(text, [](char c) { return c >= '0' && c <= '9'; });
            std::string upper;
            icu::UnicodeString::fromUTF8(text).toUpper().toUTF8String(upper);
            fixture.input.text(upper);
        });
        fixture.focus();
        fixture.input.selection(0, 0);
        fixture.type("1");
        CHECK(fixture.input.text() == "SS");
        CHECK(fixture.input.caret() == 0);
        agree();
        fixture.type("b");
        CHECK(fixture.input.text() == "BSS");
        agree();
    }

    SECTION("a selection the handler sets stays") {
        fixture.input.text("");
        fixture.input.onChange([&fixture](const std::string &) { fixture.input.text("apple").selection(5, 1); });
        fixture.focus();
        fixture.type("a");
        CHECK(fixture.input.caret() == 1);
        CHECK(fixture.input.selection() == std::pair{1u, 5u});
        CHECK(fixture.view().selection() == std::pair{1u, 5u});
    }

    SECTION("set from elsewhere, the caret is at the start") {
        fixture.focus();
        fixture.key(Key::END);
        fixture.type("!"); // Telling is over
        fixture.input.text("another");
        CHECK(fixture.input.caret() == 0);
        agree();
    }
}

// UB-115: typing nothing replaced the selection with it
TEST_CASE("UB-115: typing an empty string changes nothing", "[components][text-input]") {
    Field fixture;
    int   typed = 0;
    fixture.window->onType([&typed] { ++typed; });
    fixture.focus();
    fixture.input.selection(6, 11);
    CHECK_FALSE(fixture.window->handleType(icu::UnicodeString{}));
    fixture.layout();
    CHECK(fixture.input.text() == "Hello world");
    CHECK(fixture.input.selection() == std::pair{6u, 11u});
    CHECK(fixture.changes.empty());
    CHECK(typed == 0); // Nor does it reach the app
}
