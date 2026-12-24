#include <algorithm>
#include <functional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "psychic-ui/Window.hpp"
#include "Dialog.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/Overlay.hpp"
#include "psychic-ui/Popup.hpp"
#include "Button.hpp"
#include "Icon.hpp"
#include "Label.hpp"
#include "Text.hpp"
#include "psychic-ui/style/Length.hpp"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {

    Dialog::Dialog(const std::string &title) :
        Popup() {
        tag("Dialog");
        modal(true);
        trapFocus(true);
        // The backdrop: the whole overlay, the panel in its middle
        _defaultStyle.left(0)
            .top(0)
            .width(Full)
            .height(Full)
            .alignItems(Align::Center)
            .justify(Justify::Center);

        _panel = &add<Div>();
        _panel->addClassName("panel")
              .direction(Direction::Column)
              .shrink(1);
        _surface = _panel;

        _header = &_panel->add<Div>();
        _header->addClassName("header")
               .direction(Direction::Row)
               .alignItems(Align::Center);

        _icon = &_header->add<Icon>();
        _icon->addClassName("icon")
             .display(Display::None);

        _title = &_header->add<Label>(title);
        _title->addClassName("title")
              .grow(1)
              .shrink(1);

        _close = &_header->add<Button>();
        _close->icon("x")
              .addClassName("icon-button")
              .addClassName("close")
              .shrink(0);
        _close->onClick([this]() { close(); });

        _body = &_panel->add<Div>();
        _body->addClassName("body")
             .direction(Direction::Column)
             .shrink(1);

        _description = &_body->add<Text>();
        _description->multiline(true)
                    .addClassName("description")
                    .display(Display::None);

        _footer = &_panel->add<Div>();
        _footer->addClassName("footer")
               .direction(Direction::Row)
               .alignItems(Align::Center)
               .justify(Justify::End)
               .display(Display::None);

        keyPressed.subscribe([this](const Key key, const Mod modifiers) { return handleEnter(key, modifiers); });
    }

    void Dialog::updateIcon(const std::string_view icon) {
        _icon->name(icon)
             .display(icon.empty() ? Display::None : Display::Flex);
    }

    void Dialog::updateDescription(const std::string &description) {
        _description->text(description)
                    .display(description.empty() ? Display::None : Display::Flex);
    }

    Button &Dialog::action(const std::string &label, std::function<void()> callback, const std::string &variant, const bool closes) {
        _footer->display(Display::Flex);
        auto &button = _footer->add<Button>(label);
        button.skin(variant);
        // The dialog owns the button: a raw pointer to it. Closing frees the dialog, so nothing of it is used after.
        button.onClick(
            [this, callback = std::move(callback), closes]() {
                auto call = callback;
                if (closes) {
                    close();
                }
                if (call) {
                    call();
                }
            }
        );
        return button;
    }

    Button *Dialog::defaultButton() const {
        Button *button = nullptr;
        if (_defaultButton) {
            button = dynamic_cast<Button *>(_defaultButton->lock().get());
        } else {
            for (const auto &child: std::views::reverse(_footer->children())) {
                if (auto *action = dynamic_cast<Button *>(child.get()); action && action->style().skin() == "primary") {
                    button = action;
                    break;
                }
            }
        }
        if (!button || button->danger() || !button->enabled() || !button->visible() || button->computedStyle().display() == Display::None
            || button->inert()) {
            return nullptr;
        }
        const Div *around = button->parent();
        while (around && around != this) {
            around = around->parent();
        }
        return around ? button : nullptr;
    }

    bool Dialog::takesEnter(const Key key, const Mod modifiers) const {
        const Window *w = window();
        if (!w || !isOpen() || modifiers.shortcut() || (key != Key::ENTER && key != Key::KP_ENTER)) {
            return false;
        }
        for (const Popup *popup: std::views::reverse(w->overlay().popups())) {
            if (popup == this) {
                return true;
            }
            if (popup->trapFocus()) {
                return false;
            }
        }
        return false;
    }

    bool Dialog::captureKey(const Key key, const Mod mod) {
        if (!takesEnter(key, mod)) {
            return false;
        }
        const Button *focused = nullptr;
        for (const Div *div = window()->focusedDiv(); div && div != this && !focused; div = div->parent()) {
            focused = dynamic_cast<const Button *>(div);
        }
        if (!focused) {
            return false; // A control may use it; it comes back to `handleEnter` when none does
        }
        if (Button *button = defaultButton()) {
            return button->click();
        }
        return focused->danger(); // Only Space clicks it
    }

    bool Dialog::handleEnter(const Key key, const Mod modifiers) {
        // Asked again: what saw the key before may have closed the dialog, or opened another over it
        Button *button = takesEnter(key, modifiers) ? defaultButton() : nullptr;
        if (!button) {
            return false;
        }
        // The keypad's, which some controls don't know (a text area's new line): again as Enter, for the focused one to
        // use or to come back here
        if (key == Key::KP_ENTER && hasFocus()) {
            return window()->handleKeyPress(Key::ENTER, modifiers);
        }
        return button->click();
    }

    void Dialog::opened() {
        // The panel holds the focus until it is laid out with what was added to it. It isn't focusEnabled, so it shows
        // no ring; whether the focus is visible stays as it was, for what gets it next.
        if (Window *w = window()) {
            w->requestFocus(_panel, w->focusVisible());
        }
    }

    Div *Dialog::initialFocus() const {
        if (auto div = _initialFocus.lock()) {
            return div.get();
        }
        std::vector<Div *> body{};
        Window::focusables(_body, body);
        const auto isButton = [](const Div *div) { return dynamic_cast<const Button *>(div) != nullptr; };
        if (const auto field = std::ranges::find_if_not(body, isButton); field != body.end()) {
            return *field;
        }
        Window::focusables(_footer, body);
        const auto button = std::ranges::find_if(
            body, [](const Div *div) {
                const auto *action = dynamic_cast<const Button *>(div);
                return action && !action->danger(); // Or Space would destroy as soon as the dialog opens
            }
        );
        return button != body.end() ? *button : nullptr;
    }

    void Dialog::laidOut() {
        Window *w = window();
        if (!w || w->focusedDiv() != _panel) {
            return; // The focus went elsewhere already
        }
        if (Div *div = initialFocus()) {
            // A field shows it has the focus anyway; a button's ring shows when the dialog came from the keyboard
            w->requestFocus(div, w->focusVisible());
        }
    }
}
