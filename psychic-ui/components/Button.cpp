#include <string>
#include <utility>
#include "Button.hpp"
#include "psychic-ui/Component.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/psychic-ui.hpp"

namespace psychic_ui {

    Button::Button(std::string label, ClickCallback onClickCallback) :
        Component(),
        _label(std::move(label)) {
        tag("Button");

        _mouseChildren = false; // !important
        _focusEnabled  = true;  // Tab reaches it; Space or Enter clicks it

        keyPressed.subscribe(
            [this](const Key key, const Mod modifiers) {
                if (modifiers.shortcut() || (key != Key::SPACE && key != Key::ENTER && key != Key::KP_ENTER)) {
                    return false;
                }
                return click();
            }
        );

        mouseReleased.subscribe(
            [this] {
                if (_enabled && !_toggle) {
                    updateSelected(false);
                }
            }
        );

        mousePressed.subscribe(
            [this](const MouseEvent &event) {
                if (_enabled && !_toggle && event.button == MouseButton::LEFT) { // Only the left button clicks
                    updateSelected(true);
                }
            }
        );

        clicked.subscribe(
            [this]() {
                if (_enabled && _toggle && _autoToggle) {
                    updateSelected(!_selected);
                }
            }
        );

        // After the toggle above, so that the callback sees the new `selected()`
        if (onClickCallback) {
            clicked.subscribe(std::move(onClickCallback));
        }
    }

    Atom Button::skinVariant() const {
        return style().has(Property::skin) ? style().skin() : computedStyle().skin();
    }

    bool Button::danger() const {
        return skinVariant() == "danger";
    }

    bool Button::click() {
        if (!_enabled) {
            return false;
        }
        const auto keepAlive = weak_from_this().lock(); // What a click does may remove this button from its parent
        MouseEvent event     = mouseEventAtCenter();
        event.button         = MouseButton::LEFT;
        clicked.emit(event);
        return true;
    }

    const std::string &Button::label() const {
        return _label;
    }

    void Button::updateLabel(const std::string &label) {
        _label = label;
        if (_skin) {
            _skin->setLabel(_label);
        }
    }

    void Button::updateIcon(const std::string &icon) {
        _icon = icon;
        if (_skin) {
            _skin->setIcon(_icon);
        }
    }

    bool Button::selected() const {
        return _selected;
    }

    void Button::updateSelected(const bool selected) {
        if (_selected != selected) {
            _selected = selected;
            invalidateStyle();
            updateSelectedClass();
            changed.emit(_selected);
        }
    }

    void Button::updateToggle(const bool toggle) {
        _toggle = toggle;
        updateSelectedClass();
    }

    // A toggle button that is on has the `selected` class, as rows do; a plain button's selection is only its press
    void Button::updateSelectedClass() {
        updateClassName("selected", _toggle && _selected);
    }

    bool Button::active() const {
        return Component::active() || _selected;
    }

    void Button::skinChanged() {
        if (_skin) {
            _skin->setIcon(_icon);
            _skin->setLabel(_label);
        }
    }


}
