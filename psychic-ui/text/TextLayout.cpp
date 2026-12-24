#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>
#include <unicode/uchar.h>
#include <unicode/unistr.h>
#include "TextLayout.hpp"
#include "psychic-ui/style/Values.hpp"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skparagraph/include/ParagraphPainter.h"
#include "modules/skparagraph/include/ParagraphStyle.h"
#include "modules/skparagraph/include/TextStyle.h"
#include "include/core/SkPathBuilder.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontTypes.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkScalar.h"
#include "include/core/SkTextBlob.h"
#include "modules/skparagraph/include/DartTypes.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Metrics.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skunicode/include/SkUnicode.h"

namespace psychic_ui {

    namespace tl = skia::textlayout;

    namespace {
        SkFont::Edging edging(FontSmoothing smoothing) {
            switch (smoothing) {
                case FontSmoothing::None:
                    return SkFont::Edging::kAlias;
                case FontSmoothing::Subpixel:
                    return SkFont::Edging::kSubpixelAntiAlias;
                case FontSmoothing::Grayscale:
                default:
                    return SkFont::Edging::kAntiAlias;
            }
        }

        /**
         * The paragraphs every TextLayout has built
         */
        std::size_t &built() {
            static std::size_t count = 0;
            return count;
        }

        /**
         * Paints a paragraph in one color, whatever the color it was built with: SkParagraph keeps the
         * paint of each run in its lines' text blobs once painted, so the color given at paint time
         * replaces it here rather than in the paragraph (`updateForegroundPaint` would need the
         * paragraph laid out again to reach those blobs). `shift` says how far the line painted there is moved,
         * from a run's baseline or a clip's top.
         */
        template<class Shift>
        class ColorPainter final : public tl::ParagraphPainter {
        public:
            ColorPainter(SkCanvas *canvas, SkColor color, Shift shift) : _canvas(canvas), _color(color), _shift(std::move(shift)) {}

            void drawTextBlob(const sk_sp<SkTextBlob> &blob, SkScalar x, SkScalar y, const SkPaintOrID &paint) override {
                SkPaint colored = std::get<SkPaint>(paint);
                colored.setColor(_color);
                _canvas->drawTextBlob(blob, x + _shift(y, true), y, colored);
            }

            // What follows only paints what this layout never builds (shadows, backgrounds, decorations)
            void drawTextShadow(const sk_sp<SkTextBlob> &blob, SkScalar x, SkScalar y, SkColor color, SkScalar /*blurSigma*/) override {
                SkPaint shadow;
                shadow.setColor(color);
                _canvas->drawTextBlob(blob, x, y, shadow);
            }

            void drawRect(const SkRect &rect, const SkPaintOrID &paint) override {
                _canvas->drawRect(rect, std::get<SkPaint>(paint));
            }

            void drawFilledRect(const SkRect &rect, const DecorationStyle &style) override {
                _canvas->drawRect(rect, style.skPaint());
            }

            void drawPath(const SkPath &path, const DecorationStyle &style) override {
                _canvas->drawPath(path, style.skPaint());
            }

            void drawLine(SkScalar startX, SkScalar startY, SkScalar endX, SkScalar endY, const DecorationStyle &style) override {
                _canvas->drawLine(startX, startY, endX, endY, style.skPaint());
            }

            void clipRect(const SkRect &rect) override { _canvas->clipRect(rect.makeOffset(_shift(rect.fTop, false), 0.0f)); }
            void translate(SkScalar dx, SkScalar dy) override { _canvas->translate(dx, dy); }
            void save() override { _canvas->save(); }
            void restore() override { _canvas->restore(); }

        private:
            SkCanvas *_canvas;
            SkColor   _color;
            Shift     _shift;
        };

        sk_sp<SkUnicode> unicode() {
            static const sk_sp<SkUnicode> unicode = SkUnicodes::ICU::Make();
            return unicode;
        }

        bool isLineReturn(char16_t unit) {
            return unit == u'\n' || unit == u'\r' || unit == u'\u2028' || unit == u'\u2029' || unit == u'\v' || unit == u'\f' || unit == u'\u0085';
        }

        tl::TextAlign textAlign(TextAlign align) {
            switch (align) {
                case TextAlign::End:
                    return tl::TextAlign::kEnd;
                case TextAlign::Left:
                    return tl::TextAlign::kLeft;
                case TextAlign::Right:
                    return tl::TextAlign::kRight;
                case TextAlign::Center:
                    return tl::TextAlign::kCenter;
                case TextAlign::Justify:
                    return tl::TextAlign::kJustify;
                case TextAlign::Start:
                default:
                    return tl::TextAlign::kStart;
            }
        }

        /**
         * Where an empty line of a paragraph that wide starts, as SkParagraph shifts its lines: Start and Justify
         * are at the side the direction starts from
         */
        float emptyLineLeft(TextAlign align, TextDirection direction, float width) {
            const bool rtl = direction == TextDirection::Rtl;
            switch (align) {
                case TextAlign::Center:
                    return width / 2;
                case TextAlign::End:
                    return rtl ? 0.0f : width;
                case TextAlign::Right:
                    return width;
                case TextAlign::Left:
                    return 0.0f;
                case TextAlign::Start:
                case TextAlign::Justify:
                default:
                    return rtl ? width : 0.0f;
            }
        }
    }

    TextLayout::TextLayout() = default;

    std::size_t TextLayout::paragraphsBuilt() {
        return built();
    }

    void TextLayout::setText(const icu::UnicodeString &text) {
        _text.assign(text.getBuffer(), static_cast<size_t>(text.length()));
        changed();
    }

    bool TextLayout::setStyle(const TextLayoutStyle &style) {
        if (style == _style) {
            return false;
        }
        _style = style;
        changed();
        return true;
    }

    const TextLayoutStyle &TextLayout::style() const {
        return _style;
    }

    void TextLayout::setMultiline(bool multiline) {
        if (multiline != _multiline) {
            _multiline = multiline;
            changed();
        }
    }

    void TextLayout::setDirection(TextDirection direction) {
        if (direction != _direction) {
            _direction = direction;
            changed();
        }
    }

    TextDirection TextLayout::direction() const {
        return _direction;
    }

    void TextLayout::changed() {
        _paragraph      = nullptr;
        _paragraphWidth = -1.0f;
        _linesValid     = false;
    }

    std::unique_ptr<tl::Paragraph> TextLayout::build() const {
        ++built();
        // Line heights are multiples of the font size; every line gets exactly the line height
        const float height = _style.fontSize > 0.0f ? _style.lineHeight / _style.fontSize : 1.0f;
        const std::vector<SkString> families{SkString(_style.fontFamily.c_str())};

        tl::TextStyle textStyle{};
        textStyle.setColor(SK_ColorBLACK); // Painted in the color given to `paint`
        textStyle.setFontFamilies(families);
        textStyle.setFontSize(_style.fontSize);
        textStyle.setLetterSpacing(_style.letterSpacing);
        textStyle.setHeight(height);
        textStyle.setHeightOverride(true);
        textStyle.setHalfLeading(true);
        textStyle.setFontEdging(edging(_style.smoothing));
        // Glyphs are always positioned to the subpixel, which wants their exact advances: slight hinting only snaps
        // vertically and keeps them linear (normal hinting rounds every advance to a whole pixel and crowds small text)
        textStyle.setSubpixel(true);
        textStyle.setFontHinting(SkFontHinting::kSlight);

        tl::StrutStyle strut{};
        strut.setStrutEnabled(true);
        strut.setForceStrutHeight(true); // Fallback fonts don't make their lines taller
        strut.setFontFamilies(families);
        strut.setFontSize(_style.fontSize);
        strut.setHeight(height);
        strut.setHeightOverride(true);
        strut.setHalfLeading(true);

        tl::ParagraphStyle paragraphStyle{};
        paragraphStyle.setTextStyle(textStyle);
        paragraphStyle.setStrutStyle(strut);
        paragraphStyle.setTextAlign(textAlign(_style.align));
        paragraphStyle.setTextDirection(_direction == TextDirection::Rtl ? tl::TextDirection::kRtl : tl::TextDirection::kLtr);
        paragraphStyle.setReplaceTabCharacters(true);
        paragraphStyle.setApplyRoundingHack(false); // Flutter's rounding of line widths, which can wrap a line early
        if (ellipsis()) {
            paragraphStyle.setEllipsis(std::u16string{u"\u2026"});
            paragraphStyle.setMaxLines(1);
        }

        auto fonts   = _style.fonts ? _style.fonts : sk_make_sp<tl::FontCollection>();
        auto builder = tl::ParagraphBuilder::make(paragraphStyle, fonts, unicode());
        if (_multiline && _direction == TextDirection::Rtl) {
            // A line return is at its line's left, where SkParagraph forgets that its glyph has a width: sharing a run
            // with what is before it, unless that is a space, the line's rectangles would be that far right of its
            // glyphs. A style of its own, with the same font (its family twice), gives it a run of its own.
            tl::TextStyle returnStyle = textStyle;
            returnStyle.setFontFamilies({families.front(), families.front()});
            for (auto begin = _text.begin(); begin != _text.end();) {
                const bool lineReturn = isLineReturn(*begin);
                const auto end        = std::find_if(begin, _text.end(), [&](char16_t unit) { return isLineReturn(unit) != lineReturn; });
                const bool apart      = lineReturn && begin != _text.begin() && !u_isWhitespace(*std::prev(begin));
                builder->pushStyle(apart ? returnStyle : textStyle);
                builder->addText(std::u16string{begin, end});
                builder->pop();
                begin = end;
            }
        } else if (_multiline) {
            builder->addText(_text);
        } else {
            // One line: line returns lay out as spaces (like Label), one for one so indices hold
            std::u16string oneLine = _text;
            for (auto &unit: oneLine) {
                if (isLineReturn(unit)) {
                    unit = u' ';
                }
            }
            builder->addText(oneLine);
        }
        return builder->Build();
    }

    tl::Paragraph *TextLayout::paragraphAt(float width) {
        if (!_paragraph) {
            _paragraph      = build();
            _paragraphWidth = -1.0f;
        }
        float w = std::isnan(width) ? 0.0f : std::max(0.0f, width);
        if (!_multiline && !ellipsis()) {
            // Never wrap: as wide as the text when it overflows. The intrinsic width comes from
            // any layout.
            if (_paragraphWidth < 0.0f) {
                _paragraph->layout(w);
                _paragraphWidth = w;
            }
            w = std::max(w, std::ceil(_paragraph->getMaxIntrinsicWidth()));
        }
        if (w != _paragraphWidth) {
            _paragraph->layout(w);
            _paragraphWidth = w;
        }
        return _paragraph.get();
    }

    bool TextLayout::ellipsis() const {
        return !_multiline && _style.overflow == TextOverflow::Ellipsis;
    }

    float TextLayout::left() const {
        const float overflow = _paragraphWidth - _width;
        return _direction == TextDirection::Rtl && !_multiline && !ellipsis() && overflow > 0.0f ? -overflow : 0.0f;
    }

    tl::Paragraph *TextLayout::laidOut() {
        auto *paragraph = paragraphAt(_width);
        if (!_linesValid) {
            _lines.clear();
            paragraph->getLineMetrics(_lines);
            if (_lines.empty()) {
                // Empty text has no line in SkParagraph, but still one for the caret, where the first character goes
                _lines.emplace_back().fLeft = emptyLineLeft(_style.align, _direction, _paragraphWidth);
            }
            // A line starts where the one before it ends: SkParagraph gives the empty line after
            // a final line return the start of the line before
            for (size_t i = 1; i < _lines.size(); ++i) {
                _lines[i].fStartIndex = _lines[i - 1].fEndIncludingNewline;
            }
            placeLines(*paragraph);
            _linesValid = true;
        }
        return paragraph;
    }

    void TextLayout::placeLines(tl::Paragraph &paragraph) {
        _places.assign(_lines.size(), LinePlace{});
        // How much of the room a line leaves goes at its left
        const float before = emptyLineLeft(_style.align, _direction, 1.0f);
        for (size_t i = 0; i < _lines.size(); ++i) {
            const tl::LineMetrics &line = _lines[i];
            const size_t end = endBeforeReturn(line); // A line return's glyph may have a width, which isn't seen
            if (line.fEndExcludingWhitespaces >= end) {
                continue;
            }
            // From the first to the last of them
            const auto textLeft  = static_cast<float>(line.fLeft);
            const auto textRight = textLeft + static_cast<float>(line.fWidth);
            float      left      = textLeft;
            float      right     = textRight;
            for (const size_t index: {line.fEndExcludingWhitespaces, end - 1}) {
                tl::Paragraph::GlyphInfo space{};
                if (paragraph.getGlyphInfoAtUTF16Offset(index, &space) && space.fGraphemeClusterTextRange.width() > 0) {
                    left  = std::min(left, space.fGraphemeLayoutBounds.fLeft);
                    right = std::max(right, space.fGraphemeLayoutBounds.fRight);
                }
            }
            if (left == textLeft && right == textRight) {
                continue;
            }
            const bool leftwards = left < textLeft; // They follow right-to-left text
            LinePlace &place     = _places[i];
            if (line.fHardBreak || line.fEndIncludingNewline >= _text.size()) {
                // Aligned with its spaces; those that don't fit hang past the edge the text goes toward
                const float room = std::max(0.0f, _paragraphWidth - (right - left));
                place.shift = leftwards ? _paragraphWidth - ((1.0f - before) * room) - right : (before * room) - left;
            }
            const bool fromStart = _style.align != TextAlign::Justify && before == (leftwards ? 1.0f : 0.0f);
            place.hangs = !fromStart && (left + place.shift < 0.0f || right + place.shift > _paragraphWidth);
        }
    }

    size_t TextLayout::endBeforeReturn(const tl::LineMetrics &line) const {
        size_t end = line.fEndIncludingNewline;
        while (_multiline && end > line.fStartIndex && isLineReturn(_text[end - 1])) {
            --end;
        }
        return end;
    }

    size_t TextLayout::lastIndexOn(tl::Paragraph &paragraph, size_t number) const {
        const tl::LineMetrics &line = _lines[number];
        if (number + 1 == _lines.size()) {
            return line.fEndIncludingNewline;
        }
        const size_t end = endBeforeReturn(line);
        if (end < line.fEndIncludingNewline) {
            return end;
        }
        tl::Paragraph::GlyphInfo glyph{};
        const bool found = paragraph.getGlyphInfoAtUTF16Offset(end - 1, &glyph) && glyph.fGraphemeClusterTextRange.width() > 0;
        // A grapheme no font has whole may itself be broken over lines, and start on one before
        return found ? std::max(glyph.fGraphemeClusterTextRange.start, line.fStartIndex) : end - 1;
    }

    size_t TextLayout::lineNumberAt(float y) const {
        // SkParagraph rounds the line height to whole pixels
        const auto height = static_cast<float>(_lines.front().fHeight);
        if (!(height > 0.0f)) {
            return 0;
        }
        return static_cast<size_t>(std::clamp(std::floor(y / height), 0.0f, static_cast<float>(_lines.size() - 1)));
    }

    void TextLayout::paintLines(tl::Paragraph &paragraph, SkCanvas *canvas, float x, float y, SkColor color) const {
        // Every line is as high, so they all have their baseline as far down: half a line before it is in the line
        // whatever its rounding
        const float  baseline = static_cast<float>(_lines.front().fBaseline) - (_style.lineHeight / 2);
        ColorPainter painter{canvas, color, [&](float at, bool onBaseline) {
            return _places[lineNumberAt(at - y - (onBaseline ? baseline : -_style.lineHeight / 2))].shift;
        }};
        paragraph.paint(&painter, x, y);
    }

    float TextLayout::maxContentWidth() {
        return paragraphAt(_paragraphWidth >= 0.0f ? _paragraphWidth : _width)->getMaxIntrinsicWidth();
    }

    size_t TextLayout::lineCountAt(float width) {
        if (_text.empty() || !(width > 0.0f)) {
            return 0;
        }
        if (!_multiline) {
            return 1;
        }
        return paragraphAt(width)->lineNumber();
    }

    void TextLayout::layout(float width) {
        if (width != _width) {
            _width      = width;
            _linesValid = false;
        }
    }

    void TextLayout::paint(SkCanvas *canvas, float x, float y, SkColor color) {
        if (_text.empty() || !(_width > 0.0f)) {
            return;
        }
        auto *paragraph = laidOut();
        paintLines(*paragraph, canvas, x + left(), y, color);
    }

    void TextLayout::paintSelection(SkCanvas *canvas, float x, float y, unsigned int begin, unsigned int end, SkColor background, SkColor foreground) {
        if (begin > end) {
            std::swap(begin, end);
        }
        if (begin == end || _text.empty() || !(_width > 0.0f)) {
            return;
        }
        auto *paragraph = laidOut();
        x += left();
        // Every line is the strut's height, so its rectangles are too; a line's line return selects nothing
        auto boxes = paragraph->getRectsForRange(begin, end, tl::RectHeightStyle::kStrut, tl::RectWidthStyle::kTight);
        if (boxes.empty()) {
            return;
        }
        SkPathBuilder builder{};
        for (const auto &box: boxes) {
            const LinePlace &place = _places[lineNumberAt(box.rect.centerY())];
            SkRect           rect  = box.rect.makeOffset(place.shift, 0.0f);
            if (place.hangs) {
                rect.fLeft  = std::clamp(rect.fLeft, 0.0f, _paragraphWidth);
                rect.fRight = std::clamp(rect.fRight, 0.0f, _paragraphWidth);
            }
            builder.addRect(rect.makeOffset(x, y));
        }
        const SkPath path = builder.detach();

        SkPaint paint{};
        paint.setAntiAlias(true);
        paint.setColor(background);
        canvas->drawPath(path, paint);
        canvas->save();
        canvas->clipPath(path, true);
        paintLines(*paragraph, canvas, x, y, foreground);
        canvas->restore();
    }

    const tl::LineMetrics &TextLayout::lineAt(unsigned int index) const {
        // The last line starting at or before the index
        auto line = std::ranges::upper_bound(_lines, std::size_t{index}, std::ranges::less{}, &tl::LineMetrics::fStartIndex);
        return line == _lines.begin() ? _lines.front() : *std::prev(line);
    }

    SkRect TextLayout::caretRect(unsigned int index) {
        auto                  *paragraph = laidOut();
        const tl::LineMetrics &line      = lineAt(index);
        auto                   x         = static_cast<float>(line.fLeft);
        tl::Paragraph::GlyphInfo glyph{};
        if (index > line.fStartIndex) {
            // After the grapheme before the caret
            if (paragraph->getGlyphInfoAtUTF16Offset(index - 1, &glyph)) {
                x = glyph.fDirection == tl::TextDirection::kRtl ? glyph.fGraphemeLayoutBounds.fLeft : glyph.fGraphemeLayoutBounds.fRight;
            }
        } else if (paragraph->getGlyphInfoAtUTF16Offset(index, &glyph) && glyph.fGraphemeClusterTextRange.width() > 0) {
            // Before the line's first grapheme, which isn't at its left when it is right-to-left, or a number before
            // right-to-left letters. Skia fills nothing in for one without a box (an empty line's line return).
            x = glyph.fDirection == tl::TextDirection::kRtl ? glyph.fGraphemeLayoutBounds.fRight : glyph.fGraphemeLayoutBounds.fLeft;
        }
        const auto       number = &line - _lines.data();
        const LinePlace &place  = _places[static_cast<size_t>(number)];
        x += place.shift;
        if (place.hangs) {
            x = std::clamp(x, 0.0f, _paragraphWidth);
        }
        x += left();
        const float top = static_cast<float>(number) * _style.lineHeight;
        return SkRect::MakeLTRB(x, top, x, top + _style.lineHeight);
    }

    float TextLayout::fittingWidth(float width) {
        auto *paragraph = laidOut();
        if (paragraph->getMaxIntrinsicWidth() <= width) {
            return width;
        }
        const float                     shift = _places.front().shift;
        tl::Paragraph::GlyphClusterInfo cluster{};
        const bool  rtl = _direction == TextDirection::Rtl;
        const float cut = rtl ? _paragraphWidth - width : width; // In the paragraph
        if (!paragraph->getClosestGlyphClusterAt(cut - shift, _style.lineHeight / 2, &cluster)) {
            return width;
        }
        const SkRect bounds = cluster.fBounds.makeOffset(shift, 0.0f);
        if (rtl) {
            return _paragraphWidth - (bounds.fLeft >= cut ? bounds.fLeft : bounds.fRight);
        }
        return bounds.fRight <= width ? bounds.fRight : bounds.fLeft;
    }

    unsigned int TextLayout::indexAt(float x, float y) {
        if (_text.empty()) {
            return 0;
        }
        auto                  *paragraph = laidOut();
        const size_t           number    = lineNumberAt(y);
        const tl::LineMetrics &line      = _lines[number];
        const LinePlace       &place     = _places[number];
        x -= left();
        const auto last = static_cast<unsigned int>(lastIndexOn(*paragraph, number));
        if (place.hangs) {
            // The carets among the hanging spaces are all at the edge: there and past it, the line's last one
            const float edge = caretRect(last).fLeft - left();
            if ((edge <= 0.0f && x <= 0.0f) || (edge >= _paragraphWidth && x >= _paragraphWidth)) {
                return last;
            }
        }
        x -= place.shift;
        if (_direction == TextDirection::Rtl) {
            // Left of a line is its line return, after which the next line starts: the closest is the line's leftmost
            const auto boxes = paragraph->getRectsForRange(
                static_cast<unsigned int>(line.fStartIndex), static_cast<unsigned int>(endBeforeReturn(line)),
                tl::RectHeightStyle::kStrut, tl::RectWidthStyle::kTight
            );
            if (!boxes.empty()) {
                const auto leftmost = std::ranges::min(boxes, std::ranges::less{}, [](const tl::TextBox &box) { return box.rect.fLeft; });
                x = std::max(x, leftmost.rect.fLeft + 0.1f); // Just inside it
            }
        }
        // On this line: SkParagraph goes past what ends it, to the next line's start, and right of a right-to-left line
        // that wraps from another, back to that one's end. Asked halfway down it: where two lines meet, it may find the
        // other.
        const float middle   = (static_cast<float>(number) + 0.5f) * static_cast<float>(line.fHeight);
        const auto  position = static_cast<unsigned int>(std::max<int32_t>(paragraph->getGlyphPositionAtCoordinate(x, middle).position, 0));
        return std::clamp(position, static_cast<unsigned int>(line.fStartIndex), last);
    }
}
