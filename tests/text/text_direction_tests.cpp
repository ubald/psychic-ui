// UB-175: `textDirection` is the base direction of the text too, not only of the layout. Only relations between carets
// and the box: without a font that has Hebrew the letters are missing glyphs, as wide as any other.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <unicode/unistr.h>
#include "include/core/SkColor.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRect.h"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/text/TextLayout.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using Catch::Approx;

namespace {
    const std::string LETTERS = "\u05D0\u05D1\u05D2"; // Three Hebrew letters

    /**
     * Records where the window says text is being typed
     */
    struct AreaWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        int cursor{-1};

        void setTextInputArea(int /*x*/, int /*y*/, int /*width*/, int /*height*/, int at) override { cursor = at; }
    };

    struct Page {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        AreaWindow                  systemWindow{window, 800, 600};
        Div                         &box{window->appContainer().add<Div>()};

        Page() { window->appContainer().alignItems(Align::Start).padding(20); }

        void layout() { systemWindow.layout(); }

        void key(Key key, Mod mod = Mod{}) {
            window->handleKeyPress(key, mod);
            layout();
        }

        void type(const std::string &text) {
            window->handleType(icu::UnicodeString::fromUTF8(text));
            layout();
        }

        /**
         * A pixel on a row of the div, in its coordinates
         */
        [[nodiscard]] SkColor at(const Div &div, int x, int y) const {
            int globalX = 0;
            int globalY = 0;
            div.localToGlobal(globalX, globalY, x, y);
            SkPixmap pixmap;
            REQUIRE(systemWindow.surface->peekPixels(&pixmap));
            return pixmap.getColor(globalX, globalY);
        }
    };

    float x(const Text &text, unsigned int index) {
        return text.caretRect(index).fLeft;
    }

    /**
     * The leftmost and the rightmost carets of a text
     */
    std::pair<float, float> extent(const Text &text, unsigned int length) {
        float left  = x(text, 0);
        float right = left;
        for (unsigned int i = 1; i <= length; ++i) {
            left  = std::min(left, x(text, i));
            right = std::max(right, x(text, i));
        }
        return {left, right};
    }

    Mod ctrl() {
        Mod mod{};
        mod.ctrl = true;
        return mod;
    }
}

TEST_CASE("UB-175: a text starts from the side its direction says", "[text][rtl]") {
    Page        page;
    auto        &text = page.box.add<Text>().width(300);
    const float width = 300.0f;

    // The side the text is on in each direction: -1 the left, 0 the middle, 1 the right
    struct Case {
        TextAlign align;
        int       ltr;
        int       rtl;
    };
    const std::vector<Case> cases{
        {TextAlign::Start, -1, 1}, {TextAlign::End, 1, -1}, {TextAlign::Left, -1, -1},
        {TextAlign::Right, 1, 1}, {TextAlign::Center, 0, 0}, {TextAlign::Justify, -1, 1}
    };
    for (const std::string &str: {std::string{"abc"}, LETTERS}) {
        for (const bool multiline: {false, true}) {
            for (const auto overflow: {TextOverflow::Clip, TextOverflow::Ellipsis}) {
                for (const auto &[align, ltr, rtl]: cases) {
                    CAPTURE(str, multiline, static_cast<int>(overflow), static_cast<int>(align));
                    text.text(str).multiline(multiline).textOverflow(overflow).textAlign(align);
                    auto check = [&](TextDirection direction, int side) {
                        CAPTURE(static_cast<int>(direction));
                        text.textDirection(direction);
                        page.layout();
                        const auto [left, right] = extent(text, 3);
                        REQUIRE(right - left > 5.0f);
                        if (side < 0) {
                            CHECK(left == Approx(0.0f).margin(0.5));
                        } else if (side > 0) {
                            CHECK(right == Approx(width).margin(0.5));
                        } else {
                            CHECK((left + right) / 2 == Approx(width / 2).margin(0.5));
                        }
                    };
                    check(TextDirection::Inherit, ltr); // Left to right at the root
                    check(TextDirection::Rtl, rtl);
                    check(TextDirection::Ltr, ltr);
                }
            }
        }
    }
}

TEST_CASE("UB-175: the direction orders mixed text and places neutral characters", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>().width(300);

    SECTION("Latin then Hebrew") {
        text.text("ab " + LETTERS);
        page.layout();
        CHECK(x(text, 0) < x(text, 4)); // The Latin letters first, at the left
        text.textDirection(TextDirection::Rtl);
        page.layout();
        CHECK(x(text, 0) > x(text, 4));
        CHECK(x(text, 1) > x(text, 0)); // Each run keeps its own order
        CHECK(x(text, 2) > x(text, 1));
        CHECK(x(text, 2) == Approx(300.0f).margin(0.5));
        CHECK(x(text, 5) < x(text, 4));
        CHECK(x(text, 6) < x(text, 5));
    }

    SECTION("Hebrew then Latin") {
        text.text(LETTERS + " ab");
        page.layout();
        CHECK(x(text, 0) < x(text, 5));
        text.textDirection(TextDirection::Rtl);
        page.layout();
        CHECK(x(text, 0) == Approx(300.0f).margin(0.5));
        CHECK(x(text, 5) < x(text, 3));
        CHECK(x(text, 6) > x(text, 5));
    }

    SECTION("punctuation at the end goes where the line ends") {
        for (const std::string &str: {std::string{"abc!"}, LETTERS + "!"}) {
            CAPTURE(str);
            text.text(str).textDirection(TextDirection::Ltr);
            page.layout();
            CHECK(x(text, 4) == extent(text, 4).second);
            text.textDirection(TextDirection::Rtl);
            page.layout();
            CHECK(x(text, 4) == extent(text, 4).first);
            CHECK(extent(text, 4).second == Approx(300.0f).margin(0.5));
        }
    }

    SECTION("punctuation at the start too") {
        text.text("!abc").textDirection(TextDirection::Rtl);
        page.layout();
        CHECK(x(text, 0) == Approx(300.0f).margin(0.5));
        CHECK(x(text, 1) < x(text, 0));
        CHECK(x(text, 3) < x(text, 1));
    }
}

TEST_CASE("UB-175: a text takes the direction of what it is in", "[text][rtl]") {
    Page page;
    auto &inner = page.box.add<Div>();
    auto &text  = inner.add<Text>("abc").width(300);
    auto &label = inner.add<Label>("abc").width(300);
    auto starts = [&](const Text &of) { return x(of, 0) < 1.0f ? TextDirection::Ltr : TextDirection::Rtl; };

    page.layout();
    CHECK(starts(text) == TextDirection::Ltr);
    CHECK(starts(label) == TextDirection::Ltr);

    // Two levels up
    page.box.textDirection(TextDirection::Rtl);
    page.layout();
    CHECK(starts(text) == TextDirection::Rtl);
    CHECK(starts(label) == TextDirection::Rtl);
    CHECK(text.resolvedTextDirection() == TextDirection::Rtl);
    // As before, the property itself isn't inherited: the layout resolves it
    CHECK(text.computedStyle().textDirection() == TextDirection::Inherit);

    // The nearest that says wins
    inner.textDirection(TextDirection::Ltr);
    label.textDirection(TextDirection::Rtl);
    page.layout();
    CHECK(starts(text) == TextDirection::Ltr);
    CHECK(starts(label) == TextDirection::Rtl);

    // Moved to another parent
    auto &other = page.window->appContainer().add<Div>().textDirection(TextDirection::Rtl);
    other.add(text.shared_from_this());
    page.layout();
    CHECK(starts(text) == TextDirection::Rtl);

    // The root, for everything that says nothing
    page.box.textDirection(TextDirection::Inherit);
    inner.textDirection(TextDirection::Inherit);
    label.textDirection(TextDirection::Inherit);
    page.window->textDirection(TextDirection::Rtl);
    page.layout();
    CHECK(starts(label) == TextDirection::Rtl);
}

TEST_CASE("UB-175: only a direction changed builds the paragraph again", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>("abc").width(300);
    page.layout();
    auto builds = [&] {
        const std::size_t before = TextLayout::paragraphsBuilt();
        page.layout();
        return TextLayout::paragraphsBuilt() - before;
    };
    CHECK(builds() == 0);
    text.textDirection(TextDirection::Ltr); // What it was
    CHECK(builds() == 0);
    page.box.textDirection(TextDirection::Rtl); // The text has its own
    CHECK(builds() == 0);
    text.textDirection(TextDirection::Inherit);
    CHECK(builds() == 1);
    CHECK(x(text, 3) == Approx(300.0f).margin(0.5));
    page.box.textDirection(TextDirection::Inherit);
    CHECK(builds() == 1);
    CHECK(x(text, 0) == Approx(0.0f).margin(0.5));
}

TEST_CASE("UB-175: an empty right-to-left text's caret is where its first letter goes", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>("").width(300);
    for (const bool multiline: {false, true}) {
        for (const auto align: {TextAlign::Start, TextAlign::Justify}) {
            CAPTURE(multiline, static_cast<int>(align));
            text.multiline(multiline).textAlign(align).textDirection(TextDirection::Rtl);
            page.layout();
            CHECK(x(text, 0) == Approx(300.0f).margin(0.5));
            CHECK(text.indexAt(10.0f, 5.0f) == 0);
            text.textDirection(TextDirection::Ltr);
            page.layout();
            CHECK(x(text, 0) == 0.0f);
        }
    }
    for (const auto &[align, place]: std::vector<std::pair<TextAlign, float>>{{TextAlign::End, 0.0f}, {TextAlign::Left, 0.0f}, {TextAlign::Right, 300.0f}, {TextAlign::Center, 150.0f}}) {
        CAPTURE(static_cast<int>(align));
        text.textAlign(align).textDirection(TextDirection::Rtl);
        page.layout();
        CHECK(x(text, 0) == Approx(place).margin(0.5));
    }

    // Empty lines, among others and after the last line return
    text.multiline(true).textAlign(TextAlign::Start).text("a\n\nb\n");
    page.layout();
    CHECK(x(text, 2) == Approx(300.0f).margin(0.5));
    CHECK(x(text, 5) == Approx(300.0f).margin(0.5));
}

TEST_CASE("UB-175: carets and hit testing agree on right-to-left lines", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>().width(300).textDirection(TextDirection::Rtl);
    auto hit   = [&](unsigned int index, float side) {
        const SkRect caret = text.caretRect(index);
        return text.indexAt(caret.fLeft + side, caret.centerY());
    };

    SECTION("a line of right-to-left letters") {
        text.text(LETTERS);
        page.layout();
        for (unsigned int i = 0; i <= 3; ++i) {
            CAPTURE(i);
            CHECK(hit(i, i == 3 ? 0.5f : -0.5f) == i);
        }
        const float middle = text.caretRect(0).centerY();
        CHECK(text.indexAt(299.0f, middle) == 0);
        CHECK(text.indexAt(1000.0f, middle) == 0); // Beside the text too
        CHECK(text.indexAt(1.0f, middle) == 3);
    }

    SECTION("a line of left-to-right letters") {
        text.text("abc");
        page.layout();
        for (unsigned int i = 0; i <= 3; ++i) {
            CAPTURE(i);
            CHECK(hit(i, i == 3 ? -0.5f : 0.5f) == i);
        }
    }

    SECTION("a space typed at the end") {
        text.text(LETTERS + " ");
        page.layout();
        CHECK(x(text, 0) == Approx(300.0f).margin(0.5));
        CHECK(x(text, 4) < x(text, 3));
        text.text("abc ");
        page.layout();
        CHECK(x(text, 4) < x(text, 0)); // The line's end is at its left
    }

    SECTION("lines returned and wrapped") {
        text.multiline(true).text(LETTERS + " " + LETTERS + "\n" + LETTERS);
        page.layout();
        const auto [left, right] = extent(text, 3);
        text.width(static_cast<float>(std::ceil((right - left) * 1.5f))); // One word a line
        page.layout();
        const float width = static_cast<float>(text.getWidth());
        for (const unsigned int start: {0u, 4u, 8u}) {
            CAPTURE(start);
            CHECK(text.caretRect(start).fTop == Approx(static_cast<float>(start / 4) * text.caretRect(0).height()));
            CHECK(x(text, start) == Approx(width).margin(0.5));
            CHECK(x(text, start + 3) < x(text, start));
            CHECK(hit(start, -0.5f) == start);
        }
    }
}

// SkParagraph lays a right-to-left line's return out at its left
TEST_CASE("UB-175: a right-to-left line's return doesn't move its carets or take its hits", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>().width(300).multiline(true).textDirection(TextDirection::Rtl);
    text.textAlign(GENERATE(TextAlign::Start, TextAlign::Center, TextAlign::End));
    CAPTURE(static_cast<int>(text.style().textAlign()));
    for (const std::string &line: {std::string{"abc"}, std::string{"abc!"}, std::string{"abc! "}, std::string{"!!!"}, LETTERS, LETTERS + "!", LETTERS + " "}) {
        const auto length = static_cast<unsigned int>(icu::UnicodeString::fromUTF8(line).length());
        text.text(line);
        page.layout();
        std::vector<float> alone{};
        for (unsigned int i = 0; i <= length; ++i) {
            alone.push_back(x(text, i));
        }
        const float        middle = text.caretRect(0).centerY();
        const unsigned int beside = text.indexAt(-50.0f, middle);
        CHECK(x(text, beside) == extent(text, length).first);

        for (const std::string &end: {std::string{"\n"}, std::string{"\r\n"}, std::string{"\n\n"}}) {
            CAPTURE(line, end);
            text.text(line + end + line);
            page.layout();
            const auto next = length + static_cast<unsigned int>(end.size());
            for (unsigned int i = 0; i <= length; ++i) {
                CAPTURE(i);
                CHECK(x(text, i) == Approx(alone[i]).margin(0.1));
                CHECK(x(text, next + i) == Approx(alone[i]).margin(0.1));
            }
            CHECK(text.indexAt(-50.0f, middle) == beside);
            CHECK(text.indexAt(-50.0f, text.caretRect(next).centerY()) == next + beside);
        }
    }

    // Left to right, a line aligned to its end doesn't make room for the carriage return either
    text.textDirection(TextDirection::Ltr).textAlign(TextAlign::End).text("abc\r\nabc");
    page.layout();
    CHECK(x(text, 3) == Approx(300.0f).margin(0.1));
}

// The mirror of what UB-176 does to a left-to-right line, whose trailing spaces are at the right
TEST_CASE("UB-175: a right-to-left line is aligned with its trailing spaces, at its left", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>(LETTERS + " ").width(300).textDirection(TextDirection::Rtl);
    page.layout();
    const float word  = x(text, 0) - x(text, 3);
    const float space = x(text, 3) - x(text, 4);
    REQUIRE(space > 1.0f);
    auto spaced = [](unsigned int spaces) { return LETTERS + std::string(spaces, ' '); };
    // Hit testing a caret's place finds a caret there
    auto checkHits = [&](unsigned int length) {
        for (unsigned int i = 0; i <= length; ++i) {
            CAPTURE(i);
            const SkRect       caret = text.caretRect(i);
            const unsigned int found = text.indexAt(caret.fLeft, caret.centerY());
            CHECK(x(text, found) == Approx(caret.fLeft).margin(0.2));
            CHECK(text.caretRect(found).fTop == caret.fTop);
        }
    };

    SECTION("the text makes room for the spaces that fit") {
        for (const bool multiline: {false, true}) {
            for (const auto align: {TextAlign::Start, TextAlign::Center, TextAlign::End, TextAlign::Left, TextAlign::Right}) {
                for (unsigned int spaces = 0; spaces <= 6; ++spaces) {
                    CAPTURE(multiline, static_cast<int>(align), spaces);
                    text.multiline(multiline).textAlign(align).text(spaced(spaces));
                    page.layout();
                    const float room  = 300.0f - word - (static_cast<float>(spaces) * space);
                    const float after = align == TextAlign::Center ? room / 2 : align == TextAlign::End || align == TextAlign::Left ? room : 0.0f;
                    CHECK(x(text, 0) == Approx(300.0f - after).margin(0.05));
                    for (unsigned int i = 0; i <= spaces; ++i) {
                        CHECK(x(text, 3 + i) == Approx(300.0f - after - word - (static_cast<float>(i) * space)).margin(0.05));
                    }
                    checkHits(3 + spaces);
                }
            }
        }
    }

    SECTION("those that don't fit hang past the left edge, the caret at it") {
        const float width = std::ceil(word + (2 * space));
        for (const auto align: {TextAlign::Center, TextAlign::End}) {
            CAPTURE(static_cast<int>(align));
            text.width(width).multiline(true).textAlign(align).text(spaced(7));
            page.layout();
            CHECK(x(text, 0) == Approx(width).margin(0.05));
            CHECK(x(text, 4) == Approx(width - word - space).margin(0.05));
            for (unsigned int i = 6; i <= 10; ++i) {
                CHECK(x(text, i) == 0.0f);
            }
            checkHits(10);
            CHECK(text.indexAt(0.0f, 5.0f) == 10);
            CHECK(text.indexAt(-50.0f, 5.0f) == 10);
            // Not past a line return
            text.text(spaced(7) + "\n" + LETTERS);
            page.layout();
            CHECK(text.indexAt(0.0f, 5.0f) == 10);
            CHECK(text.indexAt(-50.0f, 5.0f) == 10);
            CHECK(text.indexAt(-50.0f, text.caretRect(11).centerY()) == 14);
            checkHits(14);
        }
    }

    SECTION("where a line wraps") {
        const float width = std::ceil(word) + 1.0f;
        for (const auto align: {TextAlign::Center, TextAlign::End, TextAlign::Justify}) {
            CAPTURE(static_cast<int>(align));
            text.width(width).multiline(true).textAlign(align).text(spaced(1) + LETTERS);
            page.layout();
            const float right = x(text, 0);
            text.text(spaced(4) + LETTERS);
            page.layout();
            CHECK(x(text, 0) == right);
            CHECK(x(text, 4) == 0.0f);
            CHECK(x(text, 6) == 0.0f);
            CHECK(text.caretRect(6).fTop == 0.0f);
            CHECK(text.caretRect(7).fTop == text.caretRect(0).height());
            CHECK(x(text, 7) == Approx(right).margin(0.05));
            CHECK(text.indexAt(0.0f, 5.0f) == 6); // Before the space it wraps at, still on its line
            checkHits(10);
        }
    }

    SECTION("one line wider than its box, painted where its carets are") {
        text.width(std::floor(word)).text(spaced(3)).selectionBackgroundColor(rgb(0xFF0000)).selection(3, 6);
        for (const auto align: {TextAlign::Start, TextAlign::Center, TextAlign::End}) {
            CAPTURE(static_cast<int>(align));
            text.textAlign(align);
            page.layout();
            // It starts at the box's right, whatever its alignment
            CHECK(x(text, 0) == Approx(std::floor(word)).margin(1));
            CHECK(x(text, 6) == Approx(x(text, 0) - word - (3 * space)).margin(0.05));
            checkHits(6);
        }
    }

    SECTION("painted where its carets are") {
        for (const auto align: {TextAlign::Start, TextAlign::Center, TextAlign::End}) {
            CAPTURE(static_cast<int>(align));
            text.textAlign(align).text(spaced(5)).color(rgb(0xFF0000)).selectionBackgroundColor(rgb(0x00FF00)).selectionColor(rgb(0xFF0000));
            text.selection(3, 8);
            page.layout();
            int  left      = 1000;
            int  right     = -1000;
            const int line = static_cast<int>(text.caretRect(0).height());
            for (int px = 0; px < 300; ++px) {
                for (int y = 0; y < line; ++y) {
                    const SkColor color = page.at(text, px, y);
                    if (SkColorGetB(color) < 60 && SkColorGetG(color) < 60 && SkColorGetR(color) > 150) {
                        left  = std::min(left, px);
                        right = std::max(right, px + 1);
                    }
                }
            }
            // The letters between their carets, the selected spaces between theirs
            CHECK(static_cast<float>(left) >= x(text, 3) - 1.0f);
            CHECK(static_cast<float>(left) <= x(text, 3) + 3.0f);
            CHECK(static_cast<float>(right) <= x(text, 0) + 1.0f);
            CHECK(static_cast<float>(right) >= x(text, 0) - 3.0f);
            CHECK(page.at(text, static_cast<int>(x(text, 8)) + 1, 0) == SK_ColorGREEN);
            CHECK(page.at(text, static_cast<int>(x(text, 3)) - 2, 0) == SK_ColorGREEN);
            CHECK(page.at(text, static_cast<int>(x(text, 3)) + 3, 0) != SK_ColorGREEN);
        }
    }
}

TEST_CASE("UB-175: a right-to-left selection is painted over its letters", "[text][rtl]") {
    Page page;
    auto &text = page.box.add<Text>(LETTERS)
        .width(300)
        .textDirection(TextDirection::Rtl)
        .selectionBackgroundColor(rgb(0xFF0000));
    text.selection(0, 2);
    page.layout();
    const int first = static_cast<int>(x(text, 0));
    const int last  = static_cast<int>(x(text, 2));
    CHECK(x(text, 0) == Approx(300.0f).margin(0.5));
    REQUIRE(last < first - 4);
    CHECK(page.at(text, first - 2, 0) == SK_ColorRED);
    CHECK(page.at(text, last + 2, 0) == SK_ColorRED);
    CHECK(page.at(text, last - 3, 0) != SK_ColorRED);
    CHECK(page.at(text, 2, 0) != SK_ColorRED);
}

TEST_CASE("UB-175: a right-to-left line that doesn't fit shows its start", "[text][rtl]") {
    Page page;
    std::string str{};
    for (int i = 0; i < 10; ++i) {
        str += LETTERS;
    }
    auto &text = page.box.add<Text>(str).width(60).textDirection(TextDirection::Rtl);

    SECTION("cut before the first letter that doesn't fit whole") {
        text.color(rgb(0xFF0000)).selectionBackgroundColor(rgb(0x00FF00)).selectionColor(rgb(0x00FF00));
        text.selection(0, 30); // Everything in green, so that what shows is known to the pixel
        page.layout();
        CHECK(x(text, 0) == Approx(60.0f).margin(1));
        CHECK(x(text, 30) < 0.0f);
        // The caret of the last letter that shows whole
        unsigned int whole = 0;
        while (whole < 30 && x(text, whole + 1) >= 0.0f) {
            ++whole;
        }
        REQUIRE(whole > 1);
        REQUIRE(whole < 30);
        const int edge = static_cast<int>(std::floor(x(text, whole)));
        CHECK(page.at(text, 57, 0) == SK_ColorGREEN);
        CHECK(page.at(text, edge + 2, 0) == SK_ColorGREEN);
        if (edge > 1) {
            CHECK(page.at(text, edge - 1, 0) != SK_ColorGREEN);
        }
        CHECK(page.at(text, -3, 0) != SK_ColorGREEN);
        CHECK(page.at(text, 63, 0) != SK_ColorGREEN);
    }

    SECTION("ending in an ellipsis") {
        text.textOverflow(TextOverflow::Ellipsis);
        page.layout();
        CHECK(x(text, 0) == Approx(60.0f).margin(0.5));
        CHECK(x(text, 1) < x(text, 0));
        CHECK(x(text, 1) > 0.0f);
    }
}

TEST_CASE("UB-175: a text field gives its view the direction", "[components][text-input][rtl]") {
    Page page;
    auto &input = page.box.add<TextInput>("").width(120);
    page.layout();
    auto view    = [&]() -> Text & { return *input.skin()->textView(); };
    auto width   = [&] { return static_cast<float>(view().getWidth()); };
    auto visible = [&](unsigned int index) { return x(view(), index) >= -0.5f && x(view(), index) <= width() + 0.5f; };

    SECTION("its own, or its container's") {
        Div &holder = GENERATE(false, true) ? static_cast<Div &>(input) : page.box;
        holder.textDirection(TextDirection::Rtl);
        page.layout();
        page.window->requestFocus(&input, true);
        page.layout();
        CHECK(x(view(), 0) == Approx(width()).margin(0.5)); // Empty
        page.type(LETTERS);
        CHECK(input.caret() == 3);
        CHECK(x(view(), 0) == Approx(width()).margin(0.5));
        CHECK(x(view(), 3) < x(view(), 0));
        page.key(Key::HOME);
        CHECK(input.caret() == 0);
        page.key(Key::RIGHT); // In the text's order, as in any field
        CHECK(input.caret() == 1);
        page.key(Key::LEFT);
        CHECK(input.caret() == 0);
        page.key(Key::END);
        CHECK(input.caret() == 3);
    }

    SECTION("scrolls from its start") {
        input.textDirection(TextDirection::Rtl);
        std::string str{};
        for (int i = 0; i < 20; ++i) {
            str += LETTERS;
        }
        input.text(str);
        page.layout();
        CHECK(view().offsetX() == 0.0f);
        CHECK(visible(0));
        CHECK_FALSE(visible(60));

        page.window->requestFocus(&input, true);
        page.key(Key::END);
        CHECK(view().offsetX() < 0.0f);
        CHECK(visible(60));
        CHECK_FALSE(visible(0));
        // Pressed where the end shows
        const SkRect caret = view().caretRect(60);
        CHECK(view().indexAt(caret.fLeft + 0.5f, caret.centerY()) == 60);

        page.key(Key::HOME);
        CHECK(view().offsetX() == 0.0f);
        CHECK(visible(0));

        // Emptied, nothing stays scrolled
        page.key(Key::END);
        page.key(Key::A, ctrl());
        page.key(Key::BACKSPACE);
        CHECK(view().offsetX() == 0.0f);
        CHECK(x(view(), 0) == Approx(width()).margin(0.5));
    }

    SECTION("turned around while one types") {
        std::string str{};
        for (int i = 0; i < 20; ++i) {
            str += "abc";
        }
        input.text(str);
        page.layout();
        page.window->requestFocus(&input, true);
        page.key(Key::END);
        REQUIRE(view().offsetX() > 0.0f);
        REQUIRE(visible(60));
        for (const auto direction: {TextDirection::Rtl, TextDirection::Ltr}) {
            CAPTURE(static_cast<int>(direction));
            page.box.textDirection(direction);
            page.layout();
            CHECK(visible(60));
            CHECK(page.systemWindow.cursor == static_cast<int>(x(view(), 60)));
        }
        // A short one moves to the other side, and the system is told
        page.key(Key::A, ctrl());
        page.type("abc");
        CHECK(x(view(), 0) == Approx(0.0f).margin(0.5));
        page.box.textDirection(TextDirection::Rtl);
        page.layout();
        CHECK(x(view(), 3) == Approx(width()).margin(0.5));
        CHECK(page.systemWindow.cursor == static_cast<int>(x(view(), 3)));
    }
}

TEST_CASE("UB-175: the other fields and their placeholders follow the direction", "[components][text-area][rtl]") {
    Page page;
    page.box.textDirection(TextDirection::Rtl);
    auto &area   = page.box.add<TextArea>(LETTERS + "\n" + LETTERS).size(200, 100);
    auto &search = page.box.add<SearchField>().width(200);
    page.layout();

    const Text &lines = *area.skin()->textView();
    const auto  width = static_cast<float>(lines.getWidth());
    CHECK(x(lines, 0) == Approx(width).margin(0.5));
    CHECK(x(lines, 4) == Approx(width).margin(0.5));

    page.window->requestFocus(&area, true);
    page.key(Key::DOWN);
    CHECK(area.caret() == 4);
    page.key(Key::END);
    CHECK(area.caret() == 7);
    page.key(Key::UP);
    CHECK(area.caret() == 3);
    page.key(Key::HOME);
    CHECK(area.caret() == 0);

    const Text &query = *search.skin()->textView();
    CHECK(x(query, 0) == Approx(static_cast<float>(query.getWidth())).margin(0.5));

    // The placeholder where the text will be
    const auto  siblings = query.parent()->children();
    const auto  found    = std::ranges::find_if(siblings, [](const auto &child) { return child->classNames().contains("placeholder"); });
    REQUIRE(found != siblings.end());
    const auto &placeholder = dynamic_cast<const Text &>(**found);
    REQUIRE(placeholder.text() == "Search");
    CHECK(placeholder.x() + extent(placeholder, 6).second == Approx(static_cast<float>(query.x() + query.getWidth())).margin(1.0));
}
