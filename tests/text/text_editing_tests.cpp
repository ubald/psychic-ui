// The editing model alone: no Div, a fake geometry
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <unicode/unistr.h>
#include "include/core/SkRect.h"
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/text/TextEditing.hpp>
#include <psychic-ui/text/TextGeometry.hpp>

using namespace psychic_ui;
using Edit      = TextEditing::Edit;
using Direction = TextEditing::Direction;
using Unit      = TextEditing::Unit;

namespace {
    const std::string grinning = "\xF0\x9F\x98\x80"; // U+1F600, two UTF-16 units
    const std::string family   = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"; // 👨‍👩‍👧, 8 units
    const std::string eAcute   = "e\xCC\x81"; // e and a combining acute accent, two units

    /**
     * A monospaced layout: every UTF-16 unit 10 wide, lines 20 high, broken at line returns only
     */
    class FakeGeometry final : public TextGeometry {
    public:
        explicit FakeGeometry(const TextEditing &editing) : _editing(&editing) {}

        [[nodiscard]] SkRect caretRect(unsigned int index) const override {
            const auto &text   = _editing->text();
            int         line   = 0;
            int         column = 0;
            for (int32_t i = 0; std::cmp_less(i, index) && i < text.length(); ++i) {
                if (text.charAt(i) == u'\n') {
                    ++line;
                    column = 0;
                } else {
                    ++column;
                }
            }
            return SkRect::MakeXYWH(static_cast<float>(column) * 10.0f, static_cast<float>(line) * 20.0f, 0.0f, 20.0f);
        }

        [[nodiscard]] unsigned int indexAt(float x, float y) const override {
            const auto &text   = _editing->text();
            const int   target = std::max(0, static_cast<int>(y / 20.0f));
            int         line   = 0;
            int32_t     i      = 0;
            while (line < target && i < text.length()) {
                if (text.charAt(i++) == u'\n') {
                    ++line;
                }
            }
            // Then along the line, to the nearest column, never past its line return
            const int column = std::max(0, static_cast<int>(std::lround(x / 10.0f)));
            for (int step = 0; step < column && i < text.length() && text.charAt(i) != u'\n'; ++step) {
                ++i;
            }
            return static_cast<unsigned int>(i);
        }

    private:
        const TextEditing *_editing;
    };

    class FakeClipboard final : public TextEditing::Clipboard {
    public:
        std::string text{};

        [[nodiscard]] std::string clipboardText() const override { return text; }
        void setClipboardText(const std::string &t) override { text = t; }
    };

    struct Model {
        TextEditing   editing{};
        FakeGeometry  geometry{editing};
        FakeClipboard clipboard{};

        explicit Model(const std::string &text = "", bool multiline = false) {
            editing.setMultiline(multiline);
            editing.setText(icu::UnicodeString::fromUTF8(text));
        }

        Edit key(Key k, Mod mod = Mod{}) {
            return editing.handleKey(k, mod, geometry, clipboard);
        }

        Edit type(const std::string &str) {
            return editing.insert(icu::UnicodeString::fromUTF8(str));
        }

        std::string text() const {
            return editing.utf8();
        }
    };

    const Mod shift{.shift = true};
    const Mod ctrl{.ctrl = true};
    const Mod ctrlShift{.shift = true, .ctrl = true};
}

TEST_CASE("TextEditing inserts at the caret and moves it by what was inserted", "[text][editing-model]") {
    Model model{};
    CHECK(model.type("a") == (Edit::Text | Edit::Caret));
    model.type(grinning);
    model.type("b");
    CHECK(model.text() == "a" + grinning + "b");
    CHECK(model.editing.caret() == 4);
    // A whole string at once
    model.editing.select(1, 1);
    model.type("xyz");
    CHECK(model.text() == "axyz" + grinning + "b");
    CHECK(model.editing.caret() == 4);
}

TEST_CASE("TextEditing steps over whole graphemes", "[text][editing-model]") {
    SECTION("a character outside the BMP") {
        Model model{"x" + grinning + "y"};
        model.key(Key::END);
        CHECK(model.editing.caret() == 4);
        model.key(Key::LEFT);
        CHECK(model.editing.caret() == 3);
        model.key(Key::LEFT);
        CHECK(model.editing.caret() == 1);
        model.key(Key::RIGHT);
        CHECK(model.editing.caret() == 3);
        model.key(Key::BACKSPACE);
        CHECK(model.text() == "xy");
        CHECK(model.editing.caret() == 1);
    }

    SECTION("an emoji sequence joined by zero-width joiners") {
        Model model{family + "!"};
        model.key(Key::RIGHT);
        CHECK(model.editing.caret() == 8);
        model.key(Key::DELETE);
        CHECK(model.text() == family);
        model.key(Key::BACKSPACE);
        CHECK(model.text().empty());
    }

    SECTION("a letter and its combining mark") {
        Model model{eAcute + "t"};
        model.key(Key::RIGHT);
        CHECK(model.editing.caret() == 2);
        model.key(Key::LEFT);
        model.key(Key::DELETE);
        CHECK(model.text() == "t");
    }

    SECTION("the edges stay put") {
        Model model{"ab"};
        CHECK(model.key(Key::LEFT) == Edit::None);
        CHECK(model.key(Key::BACKSPACE) == Edit::None);
        model.key(Key::END);
        CHECK(model.key(Key::RIGHT) == Edit::None);
        CHECK(model.key(Key::DELETE) == Edit::None);
        CHECK(model.text() == "ab");
    }
}

TEST_CASE("TextEditing moves and erases by words", "[text][editing-model]") {
    Model model{"Hello brave  world"};

    SECTION("Ctrl+Right goes to the next word's end, past whitespace") {
        model.key(Key::RIGHT, ctrl);
        CHECK(model.editing.caret() == 5);
        model.key(Key::RIGHT, ctrl);
        CHECK(model.editing.caret() == 11);
        model.key(Key::RIGHT, ctrl);
        CHECK(model.editing.caret() == 18);
        CHECK(model.key(Key::RIGHT, ctrl) == Edit::None);
    }

    SECTION("Ctrl+Left goes to the previous word's start, past whitespace") {
        model.key(Key::END);
        model.key(Key::LEFT, ctrl);
        CHECK(model.editing.caret() == 13);
        model.key(Key::LEFT, ctrl);
        CHECK(model.editing.caret() == 6);
        // From inside a word, its own start
        model.editing.select(8, 8);
        model.key(Key::LEFT, ctrl);
        CHECK(model.editing.caret() == 6);
        model.key(Key::LEFT, ctrl);
        CHECK(model.editing.caret() == 0);
    }

    SECTION("Ctrl+Backspace and Ctrl+Delete erase as far") {
        model.editing.select(11, 11);
        model.key(Key::BACKSPACE, ctrl);
        CHECK(model.text() == "Hello   world");
        model.key(Key::DELETE, ctrl);
        CHECK(model.text() == "Hello ");
    }

    SECTION("a double click selects the word it lands on, not the space before it") {
        model.editing.selectAt(6, 2, false);
        CHECK(model.editing.selection() == std::make_pair(6u, 11u));
        model.editing.selectAt(8, 2, false);
        CHECK(model.editing.selection() == std::make_pair(6u, 11u));
        // Past the end, the last word
        model.editing.selectAt(18, 2, false);
        CHECK(model.editing.selection() == std::make_pair(13u, 18u));
    }
}

TEST_CASE("TextEditing selects with the mouse", "[text][editing-model]") {
    Model model{"Hello brave world. Second one."};

    SECTION("a press puts the caret, a drag selects from it") {
        CHECK(model.editing.selectAt(3, 1, false) == Edit::Caret);
        CHECK(model.editing.selection() == std::make_pair(3u, 3u));
        model.editing.dragTo(8);
        CHECK(model.editing.anchor() == 3);
        CHECK(model.editing.caret() == 8);
        model.editing.dragTo(1);
        CHECK(model.editing.selection() == std::make_pair(1u, 3u));
    }

    SECTION("Shift extends from the anchor") {
        model.editing.selectAt(3, 1, false);
        model.editing.selectAt(9, 1, true);
        CHECK(model.editing.anchor() == 3);
        CHECK(model.editing.caret() == 9);
    }

    SECTION("dragging after a double click keeps the word") {
        model.editing.selectAt(8, 2, false);
        model.editing.dragTo(14);
        CHECK(model.editing.selection() == std::make_pair(6u, 14u));
        model.editing.dragTo(2);
        CHECK(model.editing.selection() == std::make_pair(2u, 11u));
        CHECK(model.editing.caret() == 2);
    }

    SECTION("three clicks select the sentence, four everything") {
        model.editing.selectAt(3, 3, false);
        CHECK(model.editing.selection() == std::make_pair(0u, 19u));
        model.editing.selectAt(3, 4, false);
        CHECK(model.editing.selection() == std::make_pair(0u, 30u));
    }
}

TEST_CASE("TextEditing removes a selection first", "[text][editing-model]") {
    SECTION("select all then Delete with the caret at the end") {
        Model model{"hello"};
        model.key(Key::END);
        model.key(Key::A, ctrl);
        CHECK(model.editing.selection() == std::make_pair(0u, 5u));
        CHECK(model.key(Key::DELETE) == (Edit::Text | Edit::Caret));
        CHECK(model.text().empty());
    }

    SECTION("select all then Backspace with the caret at the start") {
        Model model{"hello"};
        model.key(Key::A, ctrl);
        model.key(Key::BACKSPACE);
        CHECK(model.text().empty());
    }

    SECTION("typing replaces it") {
        Model model{"hello"};
        model.editing.select(1, 4);
        model.type("ipp");
        CHECK(model.text() == "hippo");
        CHECK(model.editing.caret() == 4);
    }
}

TEST_CASE("TextEditing extends the selection with Shift", "[text][editing-model]") {
    Model model{"Hello world"};
    model.key(Key::RIGHT, shift);
    model.key(Key::RIGHT, shift);
    CHECK(model.editing.anchor() == 0);
    CHECK(model.editing.selection() == std::make_pair(0u, 2u));
    model.key(Key::RIGHT, ctrlShift);
    CHECK(model.editing.selection() == std::make_pair(0u, 5u));
    model.key(Key::END, shift);
    CHECK(model.editing.selection() == std::make_pair(0u, 11u));
    model.key(Key::LEFT, shift);
    CHECK(model.editing.selection() == std::make_pair(0u, 10u));
    // Back past the anchor, the other way
    model.key(Key::HOME);
    model.editing.select(5, 5);
    model.key(Key::LEFT, shift);
    model.key(Key::LEFT, shift);
    CHECK(model.editing.anchor() == 5);
    CHECK(model.editing.caret() == 3);
    CHECK(model.editing.selection() == std::make_pair(3u, 5u));
    // An arrow without Shift collapses it to its side
    model.key(Key::RIGHT);
    CHECK(model.editing.selection() == std::make_pair(5u, 5u));
    model.editing.select(2, 7);
    model.key(Key::LEFT);
    CHECK(model.editing.selection() == std::make_pair(2u, 2u));
}

TEST_CASE("TextEditing keeps one line on one line", "[text][editing-model]") {
    Model model{"Hello "};
    model.key(Key::END);
    model.clipboard.text = "big\nwide\r\nworld";
    model.key(Key::V, ctrl);
    CHECK(model.text() == "Hello big wide world");
    CHECK(model.editing.caret() == 20);
    CHECK(model.key(Key::ENTER) == Edit::None);

    SECTION("but not several") {
        Model lines{"", true};
        lines.clipboard.text = "a\nb";
        lines.key(Key::V, ctrl);
        lines.key(Key::ENTER);
        CHECK(lines.text() == "a\nb\n");
    }
}

TEST_CASE("UB-143: TextEditing ignores Enter with Ctrl, Alt or Super even on several lines", "[text][editing-model]") {
    Model     model{"draft", true};
    const Key enter = GENERATE(Key::ENTER, Key::KP_ENTER);
    CHECK(model.key(enter, ctrl) == Edit::None);
    CHECK(model.key(enter, Mod{.alt = true}) == Edit::None);
    CHECK(model.key(enter, Mod{.super = true}) == Edit::None);
    CHECK(model.text() == "draft");
}

TEST_CASE("TextEditing copies and cuts the selection", "[text][editing-model]") {
    Model model{"Hello wörld"};
    model.editing.select(6, 11);
    CHECK(model.key(Key::C, ctrl) == Edit::None);
    CHECK(model.clipboard.text == "wörld");
    model.key(Key::X, ctrl);
    CHECK(model.text() == "Hello ");
    // Without the modifier, nothing
    model.clipboard.text = "x";
    CHECK(model.key(Key::V) == Edit::None);
    CHECK(model.text() == "Hello ");
}

TEST_CASE("TextEditing keeps the selection when the clipboard has no text to paste", "[text][editing-model]") {
    Model model{"Hello world"};
    model.editing.select(6, 11);
    CHECK(model.key(Key::V, ctrl) == Edit::None);
    CHECK(model.text() == "Hello world");
    CHECK(model.editing.selection() == std::pair{6u, 11u});
    CHECK(model.editing.keeps(Key::V, ctrl)); // Still the field's key

    SECTION("a line return is text: on one line, a space replaces the selection") {
        model.clipboard.text = "\r\n";
        CHECK(model.key(Key::V, ctrl) == Edit::TextAndCaret);
        CHECK(model.text() == "Hello  ");
        CHECK(model.editing.selection() == std::pair{7u, 7u});
    }
}

TEST_CASE("TextEditing moves between lines in the column it keeps", "[text][editing-model]") {
    // Columns: 6, 2, 8
    Model model{"abcdef\nab\nabcdefgh", true};
    model.editing.select(5, 5); // Column 5 on the first line

    model.key(Key::DOWN);
    CHECK(model.editing.caret() == 9); // The second line is shorter: its end
    model.key(Key::DOWN);
    CHECK(model.editing.caret() == 15); // Back in column 5
    model.key(Key::UP);
    model.key(Key::UP);
    CHECK(model.editing.caret() == 5);

    SECTION("past the first and last lines, the text's edges") {
        model.key(Key::UP);
        CHECK(model.editing.caret() == 0);
        model.key(Key::END, ctrl);
        model.key(Key::DOWN);
        CHECK(model.editing.caret() == 18);
    }

    SECTION("a horizontal move forgets the column") {
        model.key(Key::DOWN);
        model.key(Key::LEFT);
        model.key(Key::DOWN);
        CHECK(model.editing.caret() == 11);
    }

    SECTION("Home and End go to the line's edges, Ctrl to the text's") {
        model.key(Key::DOWN);
        model.key(Key::HOME);
        CHECK(model.editing.caret() == 7);
        model.key(Key::END);
        CHECK(model.editing.caret() == 9);
        model.key(Key::HOME, ctrl);
        CHECK(model.editing.caret() == 0);
    }

    SECTION("Shift+Down selects to the line below") {
        model.key(Key::DOWN, shift);
        CHECK(model.editing.selection() == std::make_pair(5u, 9u));
    }
}

TEST_CASE("Read-only TextEditing refuses edits but selects, moves and copies", "[text][editing-model]") {
    Model model{"Hello world"};
    model.editing.setReadOnly(true);
    CHECK(model.type("x") == Edit::None);
    CHECK(model.key(Key::DELETE) == Edit::None);
    CHECK(model.key(Key::RIGHT, shift) == Edit::Caret);
    CHECK(model.key(Key::BACKSPACE) == Edit::None);
    model.key(Key::A, ctrl);
    model.key(Key::C, ctrl);
    CHECK(model.clipboard.text == "Hello world");
    CHECK(model.key(Key::X, ctrl) == Edit::None);
    model.clipboard.text = "pasted";
    CHECK(model.key(Key::V, ctrl) == Edit::None);
    CHECK(model.text() == "Hello world");
    CHECK(model.editing.selection() == std::make_pair(0u, 11u));
}

TEST_CASE("TextEditing set to the text it has changes nothing", "[text][editing-model]") {
    Model model{"Hello world"};
    model.editing.select(7, 2);
    CHECK(model.editing.setText(icu::UnicodeString::fromUTF8("Hello world")) == Edit::None);
    CHECK(model.editing.anchor() == 7);
    CHECK(model.editing.caret() == 2);
    // Another text starts over
    CHECK(model.editing.setText(icu::UnicodeString::fromUTF8("Hello")) == (Edit::Text | Edit::Caret));
    CHECK(model.editing.selection() == std::make_pair(0u, 0u));
}

TEST_CASE("TextEditing revised keeps the caret where one types", "[text][editing-model]") {
    // The caret after a revision of the text, from a caret in it
    const auto revised = [](const std::string &text, const unsigned int caret, const std::string &revision) {
        Model model{text};
        model.editing.select(caret, caret);
        CHECK(has(model.editing.reviseText(icu::UnicodeString::fromUTF8(revision)), Edit::Text));
        CHECK(model.text() == revision);
        CHECK_FALSE(model.editing.hasSelection());
        return model.editing.caret();
    };
    CHECK(revised("abc", 3, "ABC") == 3);      // Upper-cased, at the end
    CHECK(revised("abc", 1, "ABC") == 1);      // In the middle
    CHECK(revised("1a2", 2, "12") == 1);       // Filtered: before what follows
    CHECK(revised("xa1b", 3, "XAB") == 2);     // Both
    CHECK(revised("1234", 4, "1,234") == 5);   // Formatted: after what was typed
    CHECK(revised("stra\u00DFe", 5, "STRASSE") == 6);
    CHECK(revised("abcx", 2, "ABY") == 2);     // What follows changed: the same index
    CHECK(revised("abcx", 3, "z") == 1);       // Clamped
    CHECK(revised("abc", 2, "") == 0);
    CHECK(revised("abc", 1, grinning) == 0);   // Not inside a grapheme

    SECTION("UB-157: the same suffix can change length with case") {
        CHECK(revised("1\u00DF", 1, "SS") == 0);
        CHECK(revised("1\u0149", 1, "\u02BCN") == 0);
        CHECK(revised("a1\uFB01", 2, "AFI") == 1);
        CHECK(revised("A12\u0130", 3, "ai\u0307") == 1);
        CHECK(revised("a1SS", 2, "A\u00DF") == 1);
        CHECK(revised("1FI", 1, "\uFB01") == 0); // Shorter than the original suffix
        CHECK(revised("\u00DF\uFB01", 1, "SSFI") == 2); // Both sides grow
        CHECK(revised("SS\uFB01", 2, "\u00DFFI") == 1); // Same total length
        CHECK(revised("\u00DF", 0, "SS") == 0);
        CHECK(revised("\u00DF", 1, "SS") == 2);
    }

    SECTION("UB-157: match the entire suffix at the end, in whole code points") {
        CHECK(revised("1\u00DF", 1, "SSSS") == 2);
        CHECK(revised("12s", 2, "X\u00DF") == 2); // No split inside a folded sharp s
        CHECK(revised("1\u00DFx", 1, "SSY") == 1);
        CHECK(revised("1abc", 1, "BC") == 1);
        CHECK(revised("1\u00DF" + grinning, 1, "SS" + grinning) == 0);
        CHECK(revised("1\u00DF", 1, family + "SS") == 8);
        CHECK(revised("\n\u0301\u00DF", 1, "a\u0301SS") == 0); // The accent now joins the prefix
        CHECK(revised("1\u00DF", 1, grinning + "SS") == 2);
        CHECK(revised("1x", 1, eAcute) == 0);

        std::string suffix;
        for (int i = 0; i < 4096; ++i) {
            suffix += "\u00DF";
        }
        CHECK(revised("1" + suffix, 1, std::string(8192, 'S')) == 0);
    }

    SECTION("the text it has changes nothing") {
        Model model{"Hello"};
        model.editing.select(4, 1);
        CHECK(model.editing.reviseText(icu::UnicodeString::fromUTF8("Hello")) == Edit::None);
        CHECK(model.editing.anchor() == 4);
        CHECK(model.editing.caret() == 1);
    }
}

TEST_CASE("TextEditing survives a move", "[text][editing-model]") {
    std::vector<TextEditing> models{};
    models.emplace_back().setText(icu::UnicodeString::fromUTF8("one two"));
    models.front().wordAt(1); // Its iterators made, on the first model's text
    models.emplace_back();      // Moves the first
    CHECK(models.front().wordAt(5) == std::make_pair(4u, 7u));
}
