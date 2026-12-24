#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <unicode/unistr.h>
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkFont.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {

    /**
     * What a TextLayout lays its text out with, from a Text's computed style
     */
    struct TextLayoutStyle {
        sk_sp<skia::textlayout::FontCollection> fonts{nullptr};
        std::string                             fontFamily{};
        float                                   fontSize{0.0f};
        float                                   lineHeight{0.0f};
        float                                   letterSpacing{0.0f};
        FontSmoothing                           smoothing{FontSmoothing::Grayscale};
        TextAlign                               align{TextAlign::Start};
        TextOverflow                            overflow{TextOverflow::Clip};

        bool operator==(const TextLayoutStyle &) const = default;
    };

    /**
     * Lays out text with SkParagraph: shaping, font fallback, line breaking and alignment, and
     * the geometry editing needs (caret rectangles and hit testing; TextEditing has the rest).
     * Every index is in UTF-16 code units, like icu::UnicodeString's.
     *
     * Every line is `lineHeight` tall, its glyphs centred in it (CSS's half-leading). One-line
     * layouts never wrap: their text overflows the width instead, or ends in an ellipsis that fits
     * (`TextOverflow::Ellipsis`), and line returns lay out as spaces.
     *
     * A line that ends the text or before a line return is aligned with its trailing spaces, as far as they fit, so
     * the text makes room for what is typed (SkParagraph leaves them out of the width it aligns by). Those that don't
     * fit, and those where a line wraps, hang past the edge, as CSS's `pre-wrap` has it: the caret among them and
     * their selection stop at it, except on a line aligned to its start, left as SkParagraph lays it out.
     *
     * Colors are given when painting, so a color change (a transition) never builds or lays out the
     * paragraph again.
     */
    class TextLayout {
    public:
        TextLayout();

        /**
         * Set the text, copied (call again after changing it)
         */
        void setText(const icu::UnicodeString &text);

        /**
         * Set what the text is laid out with
         * @return Whether that changes it (then its size may have changed too)
         */
        bool setStyle(const TextLayoutStyle &style);

        [[nodiscard]] const TextLayoutStyle &style() const;

        /**
         * Whether the text wraps at the width (or stays on one line, past it)
         */
        void setMultiline(bool multiline);

        /**
         * The base direction: the side lines start from (`TextAlign::Start`) and overflow away from, and the order
         * of runs of different directions. Left to right unless it is `Rtl`.
         */
        void setDirection(TextDirection direction);

        [[nodiscard]] TextDirection direction() const;

        /**
         * The width of the widest line when nothing wraps
         */
        float maxContentWidth();

        /**
         * How many lines the text takes at that width, without changing the layout used for
         * painting and the queries below
         */
        size_t lineCountAt(float width);

        /**
         * Lay the text out at the width of its box
         */
        void layout(float width);

        /**
         * Paint the text in a color with its top left at (x, y)
         */
        void paint(SkCanvas *canvas, float x, float y, SkColor color);

        /**
         * Paint the selection from `begin` to `end` over the text painted at (x, y): its rectangles
         * (a line's height each, in visual order, so bidirectional text gets several) in `background`,
         * and the text inside them again in `foreground`
         */
        void paintSelection(SkCanvas *canvas, float x, float y, unsigned int begin, unsigned int end, SkColor background, SkColor foreground);

        /**
         * The caret before the character at the index: a zero-width rectangle across its line, on an empty line where
         * its alignment starts the text
         */
        SkRect caretRect(unsigned int index);

        /**
         * The caret index closest to a point, on the line at its height: past the line's end, the last one on it
         */
        unsigned int indexAt(float x, float y);

        /**
         * How wide the visible text is, from the side it starts from, when it's cut at the width: up to the end
         * of the last glyph cluster that fits whole
         */
        float fittingWidth(float width);

        /**
         * How many paragraphs every TextLayout has built so far, for tests of what rebuilds them
         */
        static std::size_t paragraphsBuilt();

    private:
        std::u16string                             _text{}; // The only copy
        TextLayoutStyle                            _style{};
        bool                                       _multiline{false};
        TextDirection                              _direction{TextDirection::Ltr};
        float                                      _width{0.0f};
        float                                      _paragraphWidth{-1.0f}; // What _paragraph is laid out at
        bool                                       _linesValid{false};
        std::unique_ptr<skia::textlayout::Paragraph> _paragraph{nullptr};
        std::vector<skia::textlayout::LineMetrics>  _lines{};

        /**
         * What a line's trailing spaces do to its place
         */
        struct LinePlace {
            float shift{0.0f};  // How far right of where SkParagraph puts it
            bool  hangs{false}; // Some are past the edge, where the caret and the selection stop
        };

        std::vector<LinePlace> _places{}; // One per line of _lines

        [[nodiscard]] std::unique_ptr<skia::textlayout::Paragraph> build() const;

        /**
         * The paragraph, built if needed and laid out at `width` (another width than the
         * painting one only to measure)
         */
        skia::textlayout::Paragraph *paragraphAt(float width);

        /**
         * The paragraph laid out at the box width, with its line metrics
         */
        skia::textlayout::Paragraph *laidOut();

        /**
         * Find each line's place from its trailing spaces, once its metrics are known
         */
        void placeLines(skia::textlayout::Paragraph &paragraph);

        /**
         * Where a line ends, its line return left out (on one line they are spaces)
         */
        [[nodiscard]] size_t endBeforeReturn(const skia::textlayout::LineMetrics &line) const;

        /**
         * The last index whose caret is on a line, where the End key goes: before its line return, or before the
         * grapheme it wraps after (a space, or a letter of a word broken there), as after them is the next line
         */
        [[nodiscard]] size_t lastIndexOn(skia::textlayout::Paragraph &paragraph, size_t number) const;

        /**
         * The line at that height, where SkParagraph paints it, the nearest above or below them all
         */
        [[nodiscard]] size_t lineNumberAt(float y) const;

        /**
         * Paint the paragraph in a color, each line in its place
         */
        void paintLines(skia::textlayout::Paragraph &paragraph, SkCanvas *canvas, float x, float y, SkColor color) const;

        void changed();

        /**
         * Whether one line too long ends in an ellipsis: laid out at the box's width, then
         */
        [[nodiscard]] bool ellipsis() const;

        /**
         * Where the paragraph's left is in the box, once laid out: before the box when one right-to-left line
         * doesn't fit, as it starts at the box's right
         */
        [[nodiscard]] float left() const;

        /**
         * The line holding the caret before the character at the index (a wrapped line's end is the next line's start)
         */
        [[nodiscard]] const skia::textlayout::LineMetrics &lineAt(unsigned int index) const;
    };
}
