#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <yoga/YGEnums.h>
#include <yoga/YGNode.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <unicode/unistr.h>
#include "include/core/SkColor.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/text/TextEditing.hpp>
#include <psychic-ui/text/TextGeometry.hpp>
#include <psychic-ui/text/TextLayout.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;
using Catch::Approx;

namespace {

    const std::string FONT      = "Ubuntu Regular";
    const std::string BOLD_FONT = "Ubuntu Bold";
    const float       LINE_HEIGHT = 20.0f;

    /**
     * Root of a headless tree: what Window::drawAll does, without a window or a canvas
     */
    class Root : public Div {
    public:
        explicit Root(std::shared_ptr<StyleManager> styleManager) {
            setStyleManager(std::move(styleManager));
        }

        void layout(float width, float height) {
            updateStyleRecursive();
            YGNodeCalculateLayout(_yogaNode, width, height, YGDirectionLTR);
            layoutUpdated();
        }

        using Div::invalidate;
    };

    std::shared_ptr<StyleManager> makeStyleManager() {
        auto styleManager = std::make_shared<StyleManager>();
        styleManager->loadFont(FONT, PSYCHIC_UI_TEST_FONTS "Ubuntu-Regular.ttf");
        styleManager->loadFont(BOLD_FONT, PSYCHIC_UI_TEST_FONTS "Ubuntu-Bold.ttf");
        return styleManager;
    }

    template<typename T>
    T &addText(Root &root, const std::string &text, float size = 14.0f, const std::string &font = FONT) {
        auto &node = root.add<T>(text);
        node.fontFamily(font)
            .fontSize(size)
            .lineHeight(LINE_HEIGHT);
        return node;
    }

    TextLayoutStyle layoutStyle(const std::shared_ptr<StyleManager> &styleManager, float size = 14.0f, const std::string &font = FONT) {
        return TextLayoutStyle{
            .fonts         = styleManager->fontCollection(),
            .fontFamily    = font,
            .fontSize      = size,
            .lineHeight    = LINE_HEIGHT,
            .letterSpacing = 0.0f,
            .smoothing     = FontSmoothing::Grayscale,
            .align         = TextAlign::Start
        };
    }

    /**
     * Width of the widest line, laid out with the same settings as Text
     */
    float textWidth(const std::shared_ptr<StyleManager> &styleManager, const std::string &text, float size = 14.0f, const std::string &font = FONT) {
        TextLayout layout{};
        layout.setText(icu::UnicodeString::fromUTF8(text));
        layout.setStyle(layoutStyle(styleManager, size, font));
        layout.setMultiline(true);
        return std::ceil(layout.maxContentWidth());
    }

}

TEST_CASE("Text and Label are measured to their content", "[text]") {
    auto styleManager = makeStyleManager();
    REQUIRE(styleManager->font(FONT));

    Root root{styleManager};
    root.width(400.0f)
        .height(300.0f);

    const std::string str = "Hello, measured world";
    const float       expected = textWidth(styleManager, str);
    REQUIRE(expected > 0);

    SECTION("in a row") {
        root.direction(Direction::Row);
        auto &text  = addText<Text>(root, str);
        auto &label = addText<Label>(root, str);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(expected).margin(1));
        REQUIRE(label.getWidth() == Approx(expected).margin(1));
    }

    SECTION("in a column aligned to the start") {
        root.alignItems(Align::Start);
        auto &text  = addText<Text>(root, str);
        auto &label = addText<Label>(root, str);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(expected).margin(1));
        REQUIRE(text.getHeight() == LINE_HEIGHT);
        REQUIRE(label.getWidth() == Approx(expected).margin(1));
        REQUIRE(label.getHeight() == LINE_HEIGHT);
    }

    SECTION("in a stretched column") {
        auto &text  = addText<Text>(root, str);
        auto &label = addText<Label>(root, str);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == 400);
        REQUIRE(text.getHeight() == LINE_HEIGHT);
        REQUIRE(label.getWidth() == 400);
        REQUIRE(label.getHeight() == LINE_HEIGHT);
    }

    SECTION("empty text still gets a line") {
        root.alignItems(Align::Start);
        auto &text  = addText<Text>(root, "");
        auto &label = addText<Label>(root, "");
        root.layout(400, 300);

        REQUIRE(text.getWidth() == 0);
        REQUIRE(text.getHeight() == LINE_HEIGHT);
        REQUIRE(label.getWidth() == 0);
        REQUIRE(label.getHeight() == LINE_HEIGHT);
    }

    SECTION("multiline text is as wide as its widest line") {
        root.alignItems(Align::Start);
        const std::string lines = "short\na much longer line\nmid line";
        auto              &text  = addText<Text>(root, lines);
        text.multiline(true);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(textWidth(styleManager, lines)).margin(1));
        REQUIRE(text.getHeight() == 3 * LINE_HEIGHT);
    }

    SECTION("multiline text wraps in a narrow column") {
        root.width(60.0f);
        auto &text = addText<Text>(root, str);
        text.multiline(true);
        root.layout(60, 300);

        REQUIRE(text.getWidth() == 60);
        REQUIRE(text.getHeight() >= 2 * LINE_HEIGHT);
        REQUIRE(std::fmod(text.getHeight(), LINE_HEIGHT) == 0);
    }
}

TEST_CASE("Text and Label are re-measured when their font changes through style", "[text]") {
    auto styleManager = makeStyleManager();

    Root root{styleManager};
    root.width(400.0f)
        .height(300.0f)
        .alignItems(Align::Start);

    const std::string str   = "Hello, measured world";
    auto              &text  = addText<Text>(root, str);
    auto              &label = addText<Label>(root, str);
    // Twice, so that anything settling over a second pass is done before the change
    root.layout(400, 300);
    root.layout(400, 300);
    REQUIRE(text.getWidth() == Approx(textWidth(styleManager, str)).margin(1));
    REQUIRE(label.getWidth() == Approx(textWidth(styleManager, str)).margin(1));

    SECTION("font size") {
        text.fontSize(16.0f);
        label.fontSize(16.0f);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(textWidth(styleManager, str, 16.0f)).margin(1));
        REQUIRE(label.getWidth() == Approx(textWidth(styleManager, str, 16.0f)).margin(1));
    }

    SECTION("font family") {
        const float bold = textWidth(styleManager, str, 14.0f, BOLD_FONT);
        REQUIRE(bold != Approx(textWidth(styleManager, str)).margin(1));

        text.fontFamily(BOLD_FONT);
        label.fontFamily(BOLD_FONT);
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(bold).margin(1));
        REQUIRE(label.getWidth() == Approx(bold).margin(1));
    }

    SECTION("line height") {
        text.lineHeight(32.0f);
        label.lineHeight(32.0f);
        root.layout(400, 300);

        REQUIRE(text.getHeight() == 32);
        REQUIRE(label.getHeight() == 32);
    }

    SECTION("text") {
        text.text("Hi");
        label.text("Hi");
        root.layout(400, 300);

        REQUIRE(text.getWidth() == Approx(textWidth(styleManager, "Hi")).margin(1));
        REQUIRE(label.getWidth() == Approx(textWidth(styleManager, "Hi")).margin(1));
    }

    SECTION("invalidating a Div without a measure function is harmless") {
        root.invalidate();
        root.layout(400, 300);
        REQUIRE(text.getWidth() == Approx(textWidth(styleManager, str)).margin(1));
    }
}

TEST_CASE("Text layout lines, carets and hit testing", "[text]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    layout.setStyle(layoutStyle(styleManager));
    layout.setMultiline(true);

    // The line a caret is on, from its rectangle
    auto lineOf = [&](unsigned int index) {
        return static_cast<unsigned int>(layout.caretRect(index).fTop / LINE_HEIGHT);
    };

    SECTION("hard line breaks") {
        layout.setText(icu::UnicodeString::fromUTF8("ab\ncd\n"));
        layout.layout(400.0f);
        REQUIRE(layout.lineCountAt(400.0f) == 3);
        REQUIRE(lineOf(2) == 0);
        REQUIRE(lineOf(3) == 1);
        REQUIRE(lineOf(5) == 1);
        REQUIRE(lineOf(6) == 2);
        REQUIRE(layout.caretRect(0).fLeft == 0.0f);
        REQUIRE(layout.caretRect(3).fLeft == 0.0f);
        REQUIRE(layout.caretRect(6).fLeft == 0.0f);
        // Past a line's end, before its line return
        REQUIRE(layout.indexAt(1000.0f, LINE_HEIGHT / 2) == 2);
        REQUIRE(layout.indexAt(-1000.0f, LINE_HEIGHT * 1.5f) == 3);
    }

    SECTION("carets advance along a line and hit testing finds them back") {
        layout.setText(icu::UnicodeString::fromUTF8("Hello world"));
        layout.layout(400.0f);
        float previous = -1.0f;
        for (unsigned int i = 0; i <= 11; ++i) {
            const SkRect caret = layout.caretRect(i);
            REQUIRE(caret.fTop == 0.0f);
            REQUIRE(caret.fLeft > previous);
            previous = caret.fLeft;
            REQUIRE(layout.indexAt(caret.fLeft + 0.5f, LINE_HEIGHT / 2) == i);
        }
        REQUIRE(previous == Approx(layout.maxContentWidth()).margin(0.5));
        // Past the end, below the last line
        REQUIRE(layout.indexAt(1000.0f, 1000.0f) == 11);
    }

    SECTION("wrapping keeps whole words and lines a line height apart") {
        const std::string str = "one two three four five six";
        layout.setText(icu::UnicodeString::fromUTF8(str));
        const float width = layout.maxContentWidth();
        REQUIRE(layout.lineCountAt(width + 1.0f) == 1);
        layout.layout(width / 2.0f);
        const auto lines = layout.lineCountAt(width / 2.0f);
        REQUIRE(lines >= 2);
        // Lines start on words
        for (unsigned int line = 1; line < lines; ++line) {
            const unsigned int start = layout.indexAt(0.0f, (static_cast<float>(line) + 0.5f) * LINE_HEIGHT);
            REQUIRE(start > 0);
            REQUIRE(str[start - 1] == ' ');
            REQUIRE(lineOf(start) == line);
            REQUIRE(layout.caretRect(start).fLeft == 0.0f);
        }
    }

    SECTION("one line never wraps") {
        layout.setMultiline(false);
        layout.setText(icu::UnicodeString::fromUTF8("one two three four five six"));
        layout.layout(20.0f);
        REQUIRE(layout.lineCountAt(20.0f) == 1);
        REQUIRE(lineOf(27) == 0);
        const float fits = layout.fittingWidth(20.0f);
        REQUIRE(fits <= 20.0f);
        REQUIRE(fits > 0.0f);
    }

    SECTION("one line lays line returns out as spaces") {
        layout.setMultiline(false);
        layout.setText(icu::UnicodeString::fromUTF8("ab\ncd"));
        layout.layout(400.0f);
        REQUIRE(lineOf(4) == 0);
        REQUIRE(layout.caretRect(3).fLeft > layout.caretRect(2).fLeft);
    }

    SECTION("empty text has one line for the caret") {
        layout.setText(icu::UnicodeString{});
        layout.layout(400.0f);
        REQUIRE(layout.caretRect(0) == SkRect::MakeLTRB(0.0f, 0.0f, 0.0f, LINE_HEIGHT));
        REQUIRE(layout.indexAt(10.0f, 10.0f) == 0);
    }
}

TEST_CASE("Text layout caret rectangles, hit testing and selections", "[text]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    layout.setStyle(layoutStyle(styleManager));
    layout.setMultiline(true);
    layout.setText(icu::UnicodeString::fromUTF8("ab\ncdef\ngh"));
    layout.layout(400.0f);

    SECTION("a caret is a line high, at the x of its index") {
        const SkRect first = layout.caretRect(0);
        CHECK(first.fLeft == 0.0f);
        CHECK(first.width() == 0.0f);
        CHECK(first.fTop == 0.0f);
        CHECK(first.height() == LINE_HEIGHT);

        const SkRect middle = layout.caretRect(5); // After "cd"
        CHECK(middle.fTop == LINE_HEIGHT);
        CHECK(middle.fLeft > layout.caretRect(3).fLeft);
        CHECK(layout.indexAt(middle.fLeft, middle.centerY()) == 5);
        CHECK(layout.caretRect(10).fTop == 2 * LINE_HEIGHT);
    }

    SECTION("a selection is painted over its text only, ending where its line's text ends") {
        auto  surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(400, 100));
        auto *canvas  = surface->getCanvas();
        canvas->clear(SK_ColorWHITE);
        // From "b" to "g": all of the middle line
        layout.paintSelection(canvas, 10.0f, 10.0f, 1, 9, SK_ColorRED, SK_ColorBLACK);
        SkPixmap pixmap;
        REQUIRE(surface->peekPixels(&pixmap));
        const int   middleY = static_cast<int>(10.0f + LINE_HEIGHT) + 1; // Its top row, in the half-leading over the glyphs
        const float lineEnd = 10.0f + layout.caretRect(7).fLeft;
        CHECK(pixmap.getColor(11, middleY) == SK_ColorRED);
        CHECK(pixmap.getColor(static_cast<int>(lineEnd) - 1, middleY) == SK_ColorRED);
        // Not past the line's text (B7: middle lines went to the box's width plus its left inset)
        CHECK(pixmap.getColor(static_cast<int>(lineEnd) + 4, middleY) == SK_ColorWHITE);
        // Before "b" on the first line, nothing
        CHECK(pixmap.getColor(11, 11) == SK_ColorWHITE);
        // An empty selection paints nothing
        canvas->clear(SK_ColorWHITE);
        layout.paintSelection(canvas, 10.0f, 10.0f, 4, 4, SK_ColorRED, SK_ColorBLACK);
        CHECK(pixmap.getColor(11, middleY) == SK_ColorWHITE);
    }
}

TEST_CASE("UB-128: the caret of an empty line is where its alignment starts the text", "[text]") {
    auto styleManager = makeStyleManager();
    // An odd width, whose middle is half a pixel in
    constexpr float width = 181.0f;
    const std::vector<std::pair<TextAlign, float>> places{
        {TextAlign::Start, 0.0f}, {TextAlign::Left, 0.0f}, {TextAlign::Justify, 0.0f},
        {TextAlign::Center, width / 2}, {TextAlign::End, width}, {TextAlign::Right, width}
    };
    for (const auto &[align, place]: places) {
        CAPTURE(static_cast<int>(align));
        TextLayout layout{};
        TextLayoutStyle style = layoutStyle(styleManager);
        style.align = align;
        layout.setStyle(style);

        auto check = [&](unsigned int index, int line) {
            CAPTURE(index, line);
            const SkRect caret = layout.caretRect(index);
            CHECK(caret.fLeft == Approx(place).margin(0.01));
            CHECK(caret.width() == 0.0f);
            CHECK(caret.fTop == static_cast<float>(line) * LINE_HEIGHT);
            CHECK(caret.height() == LINE_HEIGHT);
            for (const float x: {-10.0f, 0.0f, width / 2, width, width + 10.0f}) {
                CHECK(layout.indexAt(x, caret.centerY()) == index);
            }
        };

        for (const bool multiline: {false, true}) {
            for (const auto overflow: {TextOverflow::Clip, TextOverflow::Ellipsis}) {
                CAPTURE(multiline, static_cast<int>(overflow));
                style.overflow = overflow;
                layout.setStyle(style);
                layout.setMultiline(multiline);
                layout.setText(icu::UnicodeString{});
                layout.layout(width);
                check(0, 0);

                // The first character only moves the caret within its own width
                layout.setText(icu::UnicodeString(u"W"));
                const float before = layout.caretRect(0).fLeft;
                const float after  = layout.caretRect(1).fLeft;
                REQUIRE(after > before);
                CHECK(place >= before - 0.01f);
                CHECK(place <= after + 0.01f);

                // Emptied again
                layout.setText(icu::UnicodeString{});
                check(0, 0);
            }
        }

        // A new width moves it
        layout.layout(2 * width);
        CHECK(layout.caretRect(0).fLeft == Approx(2 * place).margin(0.01));
        layout.layout(0.0f);
        CHECK(layout.caretRect(0).fLeft == 0.0f);
        layout.layout(width);

        // Empty lines between others, and after a final line return
        layout.setText(icu::UnicodeString(u"a\n\nb\n"));
        check(2, 1);
        check(5, 3);
        layout.setText(icu::UnicodeString(u"\n"));
        check(0, 0);
        check(1, 1);
    }
}

// Only relations between carets: without a font that has Hebrew the letters are missing glyphs, as wide as any other
TEST_CASE("Text layout carets in right-to-left text", "[text][rtl]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    layout.setStyle(layoutStyle(styleManager));
    layout.setMultiline(true);

    auto setText = [&](const char16_t *text, float width = 400.0f) {
        layout.setText(icu::UnicodeString(text));
        layout.layout(width);
    };
    auto x      = [&](unsigned int index) { return layout.caretRect(index).fLeft; };
    auto lineOf = [&](unsigned int index) { return static_cast<unsigned int>(layout.caretRect(index).fTop / LINE_HEIGHT); };
    // Hit testing just inside the glyph on that side of a caret finds the caret back
    auto hit = [&](unsigned int index, float side) {
        const SkRect caret = layout.caretRect(index);
        return layout.indexAt(caret.fLeft + side, caret.centerY());
    };

    SECTION("the first caret is at the right edge, the last at the left one") {
        for (const bool multiline: {true, false}) {
            layout.setMultiline(multiline);
            setText(u"\u05D0\u05D1\u05D2");
            CHECK(x(0) == Approx(layout.maxContentWidth()).margin(0.5));
            CHECK(x(3) == Approx(0.0f).margin(0.5));
            for (unsigned int i = 0; i <= 3; ++i) {
                CAPTURE(multiline, i);
                if (i > 0) {
                    CHECK(x(i) < x(i - 1));
                }
                CHECK(hit(i, 0.0f) == i);
                CHECK(hit(i, i == 3 ? 0.5f : -0.5f) == i);
            }
        }
    }

    SECTION("mixed text starting left to right") {
        setText(u"ab\u05D0\u05D1\u05D2");
        CHECK(x(0) == 0.0f);
        CHECK(x(1) > x(0));
        CHECK(x(2) > x(1));
        // The letters go right to left from the line's end, the last caret back beside the "b"
        CHECK(x(3) > x(4));
        CHECK(x(4) > x(5));
        CHECK(x(5) == Approx(x(2)).margin(0.5));
        CHECK(hit(0, 0.5f) == 0);
        CHECK(hit(1, 0.5f) == 1);
        CHECK(hit(3, 0.5f) == 3);
        CHECK(hit(4, 0.5f) == 4);
        CHECK(hit(5, 0.5f) == 5);
    }

    SECTION("mixed text starting right to left") {
        setText(u"\u05D0\u05D1\u05D2ab");
        // The line's left edge is the end of the letters, their start is beside the "a"
        CHECK(x(0) > x(1));
        CHECK(x(1) > x(2));
        CHECK(x(2) > x(3));
        CHECK(x(3) == Approx(0.0f).margin(0.5));
        CHECK(x(4) > x(0));
        CHECK(x(5) > x(4));
        CHECK(x(5) == Approx(layout.maxContentWidth()).margin(0.5));
        CHECK(hit(0, -0.5f) == 0);
        CHECK(hit(1, -0.5f) == 1);
        CHECK(hit(2, -0.5f) == 2);
        CHECK(hit(3, 0.5f) == 3);
        CHECK(hit(4, 0.5f) == 4);
        CHECK(hit(5, 0.5f) == 5);
    }

    SECTION("the start of a line after a line return") {
        setText(u"ab\n\u05D0\u05D1\u05D2\ncd");
        CHECK(lineOf(3) == 1);
        CHECK(x(3) > x(4));
        CHECK(x(4) > x(5));
        CHECK(x(5) > x(6));
        CHECK(x(6) == Approx(0.0f).margin(0.5));
        CHECK(hit(3, -0.5f) == 3);
        CHECK(lineOf(7) == 2);
        CHECK(x(7) == 0.0f);
    }

    SECTION("the start of a line after a soft wrap") {
        const icu::UnicodeString word{u"\u05D0\u05D1\u05D2\u05D3"};
        layout.setText(word);
        const float width = layout.maxContentWidth();
        layout.setText(word + u" " + word);
        layout.layout(width * 1.5f);
        REQUIRE(layout.lineCountAt(width * 1.5f) == 2);
        for (const unsigned int start: {0u, 5u}) {
            CAPTURE(start);
            CHECK(lineOf(start) == (start == 0 ? 0 : 1));
            CHECK(x(start) == Approx(width).margin(1));
            CHECK(x(start + 4) == Approx(0.0f).margin(0.5));
            CHECK(hit(start, -0.5f) == start);
        }
    }

    SECTION("a line starting with a number among right-to-left letters") {
        const icu::UnicodeString letters{u"\u05D0\u05D1\u05D2\u05D3\u05D4\u05D5"};
        const icu::UnicodeString first = letters + u"\u05D0\u05D1"; // Longer, so the number doesn't fit after it
        const icu::UnicodeString second = icu::UnicodeString{u"12 "} + letters;
        layout.setText(first);
        const float firstWidth = layout.maxContentWidth();
        layout.setText(second);
        const float width = std::max(firstWidth, layout.maxContentWidth()) + 1.0f;
        layout.setText(first + u" " + second);
        layout.layout(width);
        REQUIRE(layout.lineCountAt(width) == 2);
        REQUIRE(lineOf(9) == 1);
        // The number reads left to right, at the right of the letters after it
        CHECK(x(9) > x(13));
        CHECK(x(9) < x(10));
        CHECK(x(10) < x(11));
        CHECK(hit(9, 0.5f) == 9);
    }

    SECTION("an empty line has its caret at its start, whatever is around it") {
        setText(u"\u05D0\u05D1\n\n\u05D2\u05D3\n");
        CHECK(lineOf(3) == 1);
        CHECK(x(3) == 0.0f);
        CHECK(hit(3, 0.0f) == 3);
        CHECK(lineOf(4) == 2);
        CHECK(x(4) > x(5));
        CHECK(lineOf(7) == 3);
        CHECK(x(7) == 0.0f);
    }

    SECTION("aligned to the right") {
        auto style = layoutStyle(styleManager);
        style.align = TextAlign::Right;
        layout.setStyle(style);
        setText(u"\u05D0\u05D1\u05D2");
        CHECK(x(0) == Approx(400.0f).margin(0.5));
        CHECK(x(3) == Approx(400.0f - layout.maxContentWidth()).margin(1));
    }
}

TEST_CASE("Home and End go to the start and the end of a line of right-to-left text", "[text][rtl][editing-model]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    layout.setStyle(layoutStyle(styleManager));
    layout.setMultiline(true);

    struct Geometry final : TextGeometry {
        explicit Geometry(TextLayout &layout) : layout(&layout) {}

        [[nodiscard]] SkRect caretRect(unsigned int index) const override { return layout->caretRect(index); }
        [[nodiscard]] unsigned int indexAt(float x, float y) const override { return layout->indexAt(x, y); }

        TextLayout *layout;
    };
    const Geometry geometry{layout};
    TextEditing    editing{};
    editing.setMultiline(true);

    // From every index of a line, Home goes to its start and End to its end
    auto checkLine = [&](unsigned int start, unsigned int end) {
        for (unsigned int i = start; i <= end; ++i) {
            CAPTURE(start, end, i);
            editing.select(i, i);
            editing.move(TextEditing::Direction::Backward, TextEditing::Unit::LineEdge, false, geometry);
            CHECK(editing.caret() == start);
            editing.select(i, i);
            editing.move(TextEditing::Direction::Forward, TextEditing::Unit::LineEdge, false, geometry);
            CHECK(editing.caret() == end);
        }
    };
    auto setText = [&](const icu::UnicodeString &text, float width = 400.0f) {
        editing.setText(text);
        layout.setText(text);
        layout.layout(width);
    };

    SECTION("right to left") {
        setText(u"\u05D0\u05D1\u05D2");
        checkLine(0, 3);
    }

    SECTION("mixed") {
        setText(u"ab\u05D0\u05D1\u05D2");
        checkLine(0, 5);
        setText(u"\u05D0\u05D1\u05D2ab");
        checkLine(0, 5);
    }

    SECTION("lines ended by line returns, some empty") {
        setText(u"ab\n\u05D0\u05D1\u05D2\n\ncd");
        checkLine(0, 2);
        checkLine(3, 6);
        checkLine(7, 7);
        checkLine(8, 10);
    }

    SECTION("wrapped lines, the first one's end before the space it wrapped at") {
        for (const char16_t *letters: {u"\u05D0\u05D1\u05D2\u05D3", u"abcd"}) {
            const icu::UnicodeString word{letters};
            setText(word);
            const float width = layout.maxContentWidth() * 1.5f;
            setText(word + u" " + word, width);
            REQUIRE(layout.lineCountAt(width) == 2);
            checkLine(0, 4);
            checkLine(5, 9);
        }
    }

    SECTION("a line return of two characters isn't split") {
        setText(u"\u05D0\u05D1\r\ncd");
        checkLine(0, 2);
        checkLine(4, 6);
    }

    SECTION("no text") {
        setText(u"");
        checkLine(0, 0);
    }
}

TEST_CASE("Text is painted in the color given then, without building its paragraph again", "[text]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    layout.setStyle(layoutStyle(styleManager));
    layout.setText(icu::UnicodeString::fromUTF8("Hello"));
    layout.layout(200.0f);

    auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(200, 40));
    // The darkest pixel painted over white: a glyph's core, in the text's color
    auto inkOf = [&](SkColor color) {
        surface->getCanvas()->clear(SK_ColorWHITE);
        layout.paint(surface->getCanvas(), 0.0f, 0.0f, color);
        SkPixmap pixmap;
        REQUIRE(surface->peekPixels(&pixmap));
        SkColor darkest = SK_ColorWHITE;
        int     least   = 3 * 255;
        for (int row = 0; row < pixmap.height(); ++row) {
            for (int column = 0; column < pixmap.width(); ++column) {
                const SkColor pixel = pixmap.getColor(column, row);
                const int     sum   = static_cast<int>(SkColorGetR(pixel) + SkColorGetG(pixel) + SkColorGetB(pixel));
                if (sum < least) {
                    least   = sum;
                    darkest = pixel;
                }
            }
        }
        return darkest;
    };

    CHECK(inkOf(SK_ColorBLUE) == SK_ColorBLUE);
    const auto built = TextLayout::paragraphsBuilt();
    CHECK(inkOf(SK_ColorRED) == SK_ColorRED);
    CHECK(inkOf(SK_ColorBLUE) == SK_ColorBLUE);
    CHECK(TextLayout::paragraphsBuilt() == built);
}

TEST_CASE("One line too long ends in an ellipsis that fits, or overflows", "[text]") {
    auto       styleManager = makeStyleManager();
    TextLayout layout{};
    auto       style = layoutStyle(styleManager);
    layout.setText(icu::UnicodeString::fromUTF8("one two three four five six"));
    layout.setStyle(style);
    const float whole = layout.maxContentWidth();
    layout.layout(60.0f);

    auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(400, 40));
    // The rightmost column with ink
    auto inkEnd = [&] {
        surface->getCanvas()->clear(SK_ColorWHITE);
        layout.paint(surface->getCanvas(), 0.0f, 0.0f, SK_ColorBLACK);
        SkPixmap pixmap;
        REQUIRE(surface->peekPixels(&pixmap));
        int end = -1;
        for (int row = 0; row < pixmap.height(); ++row) {
            for (int column = 0; column < pixmap.width(); ++column) {
                if (pixmap.getColor(column, row) != SK_ColorWHITE) {
                    end = std::max(end, column);
                }
            }
        }
        return end;
    };

    SECTION("clipped, it runs past the width") {
        CHECK(inkEnd() > 60);
    }

    SECTION("with an ellipsis, it stops within the width and still measures as a whole") {
        style.overflow = TextOverflow::Ellipsis;
        CHECK(layout.setStyle(style));
        const int end = inkEnd();
        CHECK(end > 30);
        CHECK(end < 60);
        CHECK(layout.lineCountAt(60.0f) == 1);
        CHECK(layout.maxContentWidth() == Approx(whole));
    }

    SECTION("several lines wrap instead") {
        style.overflow = TextOverflow::Ellipsis;
        layout.setStyle(style);
        layout.setMultiline(true);
        CHECK(layout.lineCountAt(60.0f) > 1);
    }
}

TEST_CASE("A Label keeps its text as set and is as tall as its line height", "[text]") {
    auto styleManager = makeStyleManager();
    Root root{styleManager};
    root.alignItems(Align::Start);

    auto &label = root.add<Label>("two\nlines");
    label.fontFamily(FONT)
        .fontSize(14.0f)
        .lineHeight(8.0f); // Less than the font's spacing: the glyphs overflow it, as in CSS
    root.layout(400, 300);

    CHECK(label.text() == "two\nlines");
    CHECK(label.getHeight() == 8.0f);
    CHECK_FALSE(label.multiline());
    CHECK(label.tags().back() == "label");
}
