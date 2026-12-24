// UB-181: a point beside a line is at a caret of that line: past its end, where the End key goes, never the start of the
// next line
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <unicode/unistr.h>
#include "include/core/SkRect.h"
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/text/TextEditing.hpp>
#include <psychic-ui/text/TextGeometry.hpp>
#include <psychic-ui/text/TextLayout.hpp>

using namespace psychic_ui;

namespace {
    using Move = TextEditing::Direction;
    using Unit = TextEditing::Unit;

    const std::string FONT        = "Ubuntu Regular";
    const float       LINE_HEIGHT = 20.0f;

    /**
     * A text on several lines and the model editing it, without a Div
     */
    class Lines final : public TextGeometry {
    public:
        Lines() {
            _styles->loadFont(FONT, PSYCHIC_UI_TEST_FONTS "Ubuntu-Regular.ttf");
            _layout.setMultiline(true);
            align(TextAlign::Start);
            editing.setMultiline(true);
        }

        [[nodiscard]] SkRect caretRect(unsigned int index) const override { return _layout.caretRect(index); }
        [[nodiscard]] unsigned int indexAt(float x, float y) const override { return _layout.indexAt(x, y); }

        void align(TextAlign align, float lineHeight = LINE_HEIGHT) {
            _layout.setStyle({
                .fonts      = _styles->fontCollection(),
                .fontFamily = FONT,
                .fontSize   = 14.0f,
                .lineHeight = lineHeight,
                .align      = align
            });
        }

        void direction(TextDirection direction) { _layout.setDirection(direction); }

        void set(const icu::UnicodeString &text, float width) {
            editing.setText(text);
            _layout.setText(text);
            _layout.layout(width);
        }

        /**
         * How wide a text is on one line
         */
        float widthOf(const icu::UnicodeString &text) {
            _layout.setText(text);
            return _layout.maxContentWidth();
        }

        [[nodiscard]] unsigned int length() const { return static_cast<unsigned int>(editing.text().length()); }
        [[nodiscard]] float x(unsigned int index) const { return caretRect(index).fLeft; }
        [[nodiscard]] unsigned int lineOf(unsigned int index) const { return static_cast<unsigned int>(caretRect(index).fTop / LINE_HEIGHT); }
        [[nodiscard]] unsigned int hit(float x, unsigned int line) const { return indexAt(x, (static_cast<float>(line) + 0.5f) * LINE_HEIGHT); }

        /**
         * The first index of each line
         */
        [[nodiscard]] std::vector<unsigned int> starts() const {
            std::vector<unsigned int> starts{0};
            for (unsigned int i = 1; i <= length(); ++i) {
                if (lineOf(i) != lineOf(i - 1)) {
                    starts.push_back(i);
                }
            }
            return starts;
        }

        /**
         * Where the End key goes from an index
         */
        unsigned int end(unsigned int index) {
            editing.select(index, index);
            editing.move(Move::Forward, Unit::LineEdge, false, *this);
            return editing.caret();
        }

        TextEditing editing{};

    private:
        std::shared_ptr<StyleManager> _styles{std::make_shared<StyleManager>()};
        mutable TextLayout            _layout{};
    };

    const icu::UnicodeString HEBREW{u"\u05D0\u05D1\u05D2\u05D3"}; // Four letters
}

TEST_CASE("UB-181: past a line's end is where the End key goes", "[text][rtl]") {
    Lines lines{};
    // Lines whose text all goes the way of the base direction, so that their end is on one side
    const bool               rtl  = GENERATE(false, true);
    const icu::UnicodeString word = rtl ? HEBREW : icu::UnicodeString{u"abcd"};
    const float              one  = lines.widthOf(word); // One word a line
    const float              past = rtl ? -50.0f : (one * 1.5f) + 50.0f;
    const float              before = rtl ? (one * 1.5f) + 50.0f : -50.0f; // Beside its start
    const auto               align = GENERATE(TextAlign::Start, TextAlign::Center, TextAlign::End, TextAlign::Left, TextAlign::Right, TextAlign::Justify);
    lines.direction(rtl ? TextDirection::Rtl : TextDirection::Ltr);
    lines.align(align);
    CAPTURE(rtl, static_cast<int>(align));

    auto check = [&](const icu::UnicodeString &text, const std::vector<unsigned int> &ends) {
        lines.set(text, one * 1.5f);
        const auto starts = lines.starts();
        REQUIRE(starts.size() == ends.size());
        for (unsigned int line = 0; line < ends.size(); ++line) {
            CAPTURE(line);
            CHECK(lines.hit(past, line) == ends[line]);
            CHECK(lines.hit(before, line) == starts[line]);
            CHECK(lines.end(starts[line]) == ends[line]);
        }
    };

    SECTION("wrapped at a space") { check(word + u" " + word + u" " + word, {4, 9, 14}); }
    SECTION("wrapped at several, before the last") { check(word + u"   " + word, {6, 11}); }
    SECTION("before a line return") {
        check(word + u"\n" + word, {4, 9});
        check(word + u"\r\n" + word, {4, 10});
        check(word + u" \n" + word, {5, 10});
        check(word + u" " + word + u"\r\n" + word, {4, 9, 15});
    }
    SECTION("empty lines") {
        check(word + u"\n\n" + word, {4, 5, 10});
        check(word + u"\r\n\r\n" + word, {4, 6, 12});
        check(word + u" " + word + u"\n", {4, 9, 10});
    }
}

TEST_CASE("UB-181: past the end of a line a word is broken at, before its last grapheme", "[text][rtl]") {
    Lines lines{};
    auto check = [&](const icu::UnicodeString &grapheme, bool rtl) {
        const auto  units = static_cast<unsigned int>(grapheme.length());
        const float width = lines.widthOf(grapheme + grapheme + grapheme) + 1.0f;
        lines.direction(rtl ? TextDirection::Rtl : TextDirection::Ltr);
        icu::UnicodeString text{};
        for (int i = 0; i < 7; ++i) {
            text += grapheme;
        }
        lines.set(text, width);
        REQUIRE(lines.starts() == std::vector<unsigned int>{0, 3 * units, 6 * units});
        const float past = rtl ? -50.0f : width + 50.0f;
        for (const unsigned int line: {0u, 1u}) {
            CAPTURE(line);
            const unsigned int start = 3 * line * units;
            const unsigned int last  = start + (2 * units);
            CHECK(lines.end(start) == last);
            CHECK(lines.hit(past, line) == last);
            // The half of the last grapheme toward the line's end too: the caret after it is on the next line
            CHECK(lines.hit(rtl ? 1.5f : width - 1.5f, line) == last);
        }
        // The last line has nothing after it. (Right to left, SkParagraph's index is one unit after the letter's
        // start, inside a grapheme of several, wherever it is.)
        if (!rtl || units == 1) {
            CHECK(lines.hit(past, 2) == 7 * units);
        }
    };

    SECTION("a letter") { check(u"m", false); }
    SECTION("an emoji") { check(u"\U0001F600", false); }
    SECTION("a letter and its combining mark") { check(u"m\u0301", false); }
    SECTION("a right-to-left letter") { check(u"\u05D0", true); }
    SECTION("a right-to-left letter and its combining mark") { check(u"\u05D0\u05B8", true); }
}

TEST_CASE("UB-181: a point is at a caret of its line, wherever it is along it", "[text][rtl]") {
    Lines      lines{};
    const auto align = GENERATE(TextAlign::Start, TextAlign::Center, TextAlign::End, TextAlign::Justify);
    const auto direction = GENERATE(TextDirection::Ltr, TextDirection::Rtl);
    lines.align(align);
    lines.direction(direction);
    CAPTURE(static_cast<int>(align), static_cast<int>(direction));
    const icu::UnicodeString text = icu::UnicodeString{u"abcd "} + HEBREW + u" abcd   " + HEBREW + u"\r\n\r\n12 " + HEBREW
                                    + u"abcdabcdabcdabcd\n\U0001F600\U0001F600\U0001F600\U0001F600\U0001F600\U0001F600 e\u0301 \n";
    for (const float width: {1.0f, 30.0f, 47.0f, 80.0f, 120.0f, 300.0f}) {
        lines.set(text, width);
        const auto count = static_cast<unsigned int>(lines.starts().size());
        for (unsigned int line = 0; line < count; ++line) {
            for (float x = -20.0f; x <= width + 20.0f; x += 1.5f) {
                const unsigned int index = lines.hit(x, line);
                if (lines.lineOf(index) != line) {
                    CAPTURE(width, line, x, index);
                    CHECK(lines.lineOf(index) == line);
                }
            }
        }
    }
}

TEST_CASE("UB-181: a point is on one line even where two meet", "[text]") {
    Lines      lines{};
    const auto height = GENERATE(11.3f, 16.9f, 17.5f, 20.0f);
    CAPTURE(height);
    lines.align(TextAlign::Start, height);
    icu::UnicodeString text{u"abcd"};
    for (int i = 1; i < 200; ++i) {
        text += u" abcd";
    }
    lines.set(text, lines.widthOf(u"abcd") * 1.5f);
    // Where each line starts, and just around it
    for (unsigned int line = 1; line < 200; ++line) {
        const float top = lines.caretRect(line * 5).fTop;
        for (const float y: {std::nextafter(top, 0.0f), top, std::nextafter(top, top + 1.0f)}) {
            const unsigned int left  = lines.indexAt(-20.0f, y);
            const unsigned int right = lines.indexAt(500.0f, y);
            if (left % 5 != 0 || right != left + 4) {
                CAPTURE(line, y - top, left, right);
                CHECK(left % 5 == 0);
                CHECK(right == left + 4);
            }
        }
    }
}

TEST_CASE("UB-181: a grapheme broken over lines keeps a point on its line", "[text]") {
    Lines lines{};
    icu::UnicodeString marks{u"e"};
    for (int i = 0; i < 6; ++i) {
        marks += u"\u0301";
    }
    const icu::UnicodeString family{u"\U0001F468\u200D\U0001F469\u200D\U0001F467"};
    for (const icu::UnicodeString &text: {marks + marks, family + family, family + u" " + marks}) {
        for (const float width: {1.0f, 10.0f, 20.0f, 30.0f}) {
            lines.set(text, width);
            const auto starts = lines.starts();
            CAPTURE(width, starts);
            for (unsigned int line = 0; line < starts.size(); ++line) {
                CAPTURE(line);
                CHECK(lines.lineOf(lines.hit(-50.0f, line)) == line);
                CHECK(lines.lineOf(lines.hit(200.0f, line)) == line);
            }
        }
    }
}

TEST_CASE("UB-181: inside a wrapped line a point is at the nearest caret", "[text]") {
    Lines       lines{};
    const float width = lines.widthOf(u"abcd") * 1.5f;
    lines.align(GENERATE(TextAlign::Start, TextAlign::Center, TextAlign::End));
    lines.set(u"abcd  abcd", width);
    REQUIRE(lines.starts() == std::vector<unsigned int>{0, 6});
    for (const unsigned int start: {0u, 6u}) {
        for (unsigned int i = start; i < start + 4; ++i) {
            CAPTURE(i);
            const float left  = lines.x(i);
            const float right = lines.x(i + 1);
            CHECK(lines.hit(left + ((right - left) * 0.4f), start / 6) == i);
            CHECK(lines.hit(left + ((right - left) * 0.6f), start / 6) == i + 1); // After the last letter too
        }
    }
}

TEST_CASE("UB-181: Up and Down stop on a shorter wrapped line, in the column they keep", "[text][editing-model]") {
    Lines       lines{};
    const float width = lines.widthOf(u"aaaaaaaa") + 1.0f;
    lines.set(u"aaaaaaaa bb aaaaaaaa", width);
    REQUIRE(lines.starts() == std::vector<unsigned int>{0, 9, 12});

    auto move = [&](Move direction) {
        lines.editing.move(direction, Unit::Line, false, lines);
        return lines.editing.caret();
    };
    lines.editing.select(6, 6);
    CHECK(move(Move::Forward) == 11); // The short line's end
    CHECK(move(Move::Forward) == 18); // Back in the column
    CHECK(move(Move::Backward) == 11);
    CHECK(move(Move::Backward) == 6);
}
