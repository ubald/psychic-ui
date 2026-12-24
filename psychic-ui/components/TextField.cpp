#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <unicode/unistr.h>
#include "include/core/SkRect.h"
#include "psychic-ui/Window.hpp"
#include "TextField.hpp"
#include "psychic-ui/Div.hpp"
#include "Text.hpp"
#include "psychic-ui/psychic-ui.hpp"
#include "psychic-ui/text/TextEditing.hpp"

namespace psychic_ui {

    namespace {
        /**
         * A window's clipboard, for the editing model; none without a window
         */
        class WindowClipboard final : public TextEditing::Clipboard {
        public:
            explicit WindowClipboard(Window *window) : _window(window) {}

            [[nodiscard]] std::string clipboardText() const override {
                return _window ? _window->clipboardText() : std::string{};
            }

            void setClipboardText(const std::string &text) override {
                if (_window) {
                    _window->setClipboardText(text);
                }
            }

        private:
            Window *_window;
        };

        /**
         * Sets a flag for its lifetime, whatever the handlers throw, then gives it back its value (edits nest)
         */
        class Telling final {
        public:
            explicit Telling(bool &flag) : _flag(flag), _before(std::exchange(flag, true)) {}
            ~Telling() { _flag = _before; }
            Telling(const Telling &) = delete;
            Telling &operator=(const Telling &) = delete;
            Telling(Telling &&) = delete;
            Telling &operator=(Telling &&) = delete;

        private:
            bool &_flag;
            bool _before;
        };

        /**
         * The index nearest to the mouse, in the view's coordinates: beside the text too
         */
        unsigned int indexAt(const Text &view, const MouseEvent &event) {
            int x = 0;
            int y = 0;
            view.globalToLocal(x, y, static_cast<int>(event.windowX), static_cast<int>(event.windowY));
            return view.indexAt(static_cast<float>(x), static_cast<float>(y));
        }

        /**
         * Whether a key moves the caret by where the lines are, in a text on several lines
         */
        bool movesByLines(const Key key, const Mod mod) {
            return key == Key::UP || key == Key::DOWN || ((key == Key::HOME || key == Key::END) && !mod.ctrl);
        }
    }

    TextFieldBase::TextFieldBase() {
        _focusEnabled = true;

        keyPressed.subscribe([this](const Key key, const Mod mod) { return handleKey(key, mod); });
        keyRepeated.subscribe([this](const Key key, const Mod mod) { return handleKey(key, mod); });
        typed.subscribe(
            [this](const icu::UnicodeString &str) {
                if (!editable()) {
                    return false;
                }
                apply(_editing.insert(str));
                return true;
            }
        );
        focused.subscribe(
            [this] {
                // Focused again while it is on (a press on the field), ask again: the on-screen keyboard may have been
                // dismissed
                _textInput   = false;
                _revealCaret = true; // Send the area after revealing it below, once the view is laid out
                updateTextInput();
                show();
                revealCaret();
            }
        );
        blurred.subscribe(
            [this] {
                _onMouseMove.disconnect();
                updateTextInput();
                show();
            }
        );
        mousePressed.subscribe([this](const MouseEvent &event) { handlePress(event); });
        mouseReleased.subscribe([this] { _onMouseMove.disconnect(); });
    }

    bool TextFieldBase::editable() const {
        return _enabled && !_editing.readOnly();
    }

    void TextFieldBase::updateText(const std::string &text) {
        const icu::UnicodeString str = icu::UnicodeString::fromUTF8(text);
        if (has(_telling ? _editing.reviseText(str) : _editing.setText(str), TextEditing::Edit::Text)) {
            show();
            textChanged();
            _revealCaret = true;
        }
    }

    void TextFieldBase::updateReadOnly(const bool readOnly) {
        if (_editing.readOnly() != readOnly) {
            _editing.setReadOnly(readOnly);
            updateTextInput();
            show();
            readOnlyChanged();
        }
    }

    bool TextFieldBase::handleKey(const Key key, const Mod mod) {
        if (!_enabled || !this->view()) {
            return false;
        }
        const auto    keepAlive = weak_from_this().lock(); // What a key does may remove this field from its parent
        const Window *before    = window();
        if (fieldKey(key, mod)) {
            return true;
        }
        // Asked for after `fieldKey`, which may have replaced the skin, disabled the field or taken it out of the window
        const Text *view = this->view();
        if (!_enabled || !view || window() != before || !keepsKey(key, mod)) {
            return false;
        }
        if (!view->laidOut() && _editing.multiline() && movesByLines(key, mod)) {
            return true; // A new view doesn't know its lines before its first layout: the caret stays
        }
        WindowClipboard clipboard{window()};
        apply(_editing.handleKey(key, mod, *view, clipboard));
        return true;
    }

    void TextFieldBase::handlePress(const MouseEvent &event) {
        // The press gave the field the focus; a handler of `focused` may have taken it out of the window since
        Window *window = this->window();
        if (!_enabled || !_focused || !window || !this->view() || event.button != MouseButton::LEFT) {
            return;
        }
        const auto keepAlive = weak_from_this().lock(); // What a press does may remove this field from its parent
        // Before `fieldPress`, so that what ends a drag ends it there too: the field disabled, blurred or removed from
        // the window, even if it is back since
        _onMouseMove = window->mouseMoved.subscribe(
            [this](const MouseEvent &move) {
                // Asked for on each move: a new skin replaces the view, which can't say where the mouse is in its text
                // until it is laid out
                if (const Text *view = this->view(); view && isValid()) {
                    apply(_editing.dragTo(indexAt(*view, move)));
                }
            }
        );
        const bool  used = fieldPress(event);
        const Text *view = this->view(); // After `fieldPress`, which may have replaced the skin
        if (used || !view || !view->laidOut()) {
            _onMouseMove.disconnect(); // Nothing to select from
        }
        if (!_onMouseMove.connected()) {
            return;
        }
        // 1 click: the caret, 2: the word, 3: the sentence, 4: everything
        apply(_editing.selectAt(indexAt(*view, event), std::max(1u, event.clickCount), event.modifiers.shift));
    }

    void TextFieldBase::apply(const TextEditing::Edit edit) {
        if (edit == TextEditing::Edit::None) {
            return;
        }
        const auto keepAlive = weak_from_this().lock(); // A handler (of the scroll too) may remove this field from its parent
        show();
        const bool edited = has(edit, TextEditing::Edit::Text);
        if (!edited && isValid()) {
            revealCaret(); // Laid out already: the text is the same
        } else {
            _revealCaret = true;
        }
        if (edited) {
            textChanged();
            const Telling telling{_telling};
            textEdited();
        }
    }

    void TextFieldBase::show() {
        Text *view = this->view();
        if (!view) {
            return;
        }
        view->text(_editing.utf8()); // Laid out again only when it changed
        view->selection(_editing.anchor(), _editing.caret());
        view->caretVisible(_focused && editable());
    }

    void TextFieldBase::viewChanged() {
        if (Text *view = this->view()) {
            view->multiline(_editing.multiline());
        }
        show();
        textChanged();
        _revealCaret = true; // The new view is laid out with the next layout
    }

    void TextFieldBase::revealCaret() {
        if (!layoutReady || !isValid()) {
            _revealCaret = true;
            return;
        }
        _revealCaret = false;
        Text *view = this->view();
        if (!view) {
            return;
        }
        // One line scrolls itself; several lines scroll the view's viewport (the skin's, the nearest scrolling ancestor)
        view->reveal(_editing.caret());
        if (_editing.multiline()) {
            const SkRect caret = view->caretRect(_editing.caret());
            view->scrollIntoView(caret);
            if (view != this->view()) {
                return; // A handler of the scroll replaced the skin: the new view reveals it once laid out
            }
        }
        updateTextInputArea();
    }

    void TextFieldBase::updateTextInputArea() {
        // Where the caret's line is, across the view, in window coordinates
        if (!_textInput || _revealCaret || !layoutReady || !isValid()) {
            return;
        }
        const Text *view   = this->view();
        Window     *window = this->window();
        if (!window || !view) {
            return;
        }
        const SkRect caret = view->caretRect(_editing.caret());
        int          x     = 0;
        int          y     = 0;
        view->localToGlobal(x, y, 0, static_cast<int>(caret.fTop));
        window->setTextInputArea(
            x, y,
            view->getWidth(),
            static_cast<int>(std::ceil(caret.height())),
            static_cast<int>(caret.fLeft)
        );
    }

    void TextFieldBase::updateTextInput() {
        Window    *window = this->window();
        const bool on     = window && _focused && editable();
        if (on == _textInput) {
            return;
        }
        _textInput = on;
        if (on) {
            window->startTextInput();
            updateTextInputArea();
        } else if (window) {
            window->stopTextInput();
        }
    }

    void TextFieldBase::enabledChanged() {
        Div::enabledChanged();
        updateTextInput();
        if (!_enabled) {
            _onMouseMove.disconnect();
        }
        show();
    }

    void TextFieldBase::layoutUpdated() {
        Div::layoutUpdated(); // The view first
        if (const Text *view = this->view()) {
            // The other way around, the caret isn't where it was
            const TextDirection direction = view->resolvedTextDirection();
            if (std::exchange(_direction, direction) != direction && _focused) {
                _revealCaret = true;
            }
        }
        if (_revealCaret) {
            revealCaret();
        }
    }

    void TextFieldBase::removedFromRender() {
        Div::removedFromRender();
        _onMouseMove.disconnect(); // Removed mid-selection: the mouse up won't reach us
    }
}
