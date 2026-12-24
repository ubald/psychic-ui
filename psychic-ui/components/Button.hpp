#pragma once

#include <functional>
#include <utility>
#include "psychic-ui/psychic-ui.hpp"
#include "psychic-ui/Component.hpp"
#include "psychic-ui/Skin.hpp"
#include "Label.hpp"

namespace psychic_ui {
    class Button;

    class ButtonSkin : public Skin<Button> {
    public:
        ButtonSkin() : Skin<Button>() {
            tag("ButtonSkin");
        }

        virtual void setLabel(const std::string &/*label*/) {};

        /**
         * The button's icon, by its registered name ("" for none)
         */
        virtual void setIcon(const std::string &/*icon*/) {};
    };

    class Button : public Component<ButtonSkin> {
    public:
        /**
         * @param onClick Connected to `clicked`, after the button updates its selection
         */
        Button(std::string label, ClickCallback onClick);

        explicit Button(std::string label = "") : Button(std::move(label), nullptr) {}

        explicit Button(ClickCallback onClick) : Button("", std::move(onClick)) {}

        const std::string &label() const;

        template<class Self>
        Self &label(this Self &self, const std::string &label) {
            static_cast<Button &>(self).updateLabel(label);
            return self;
        }

        /**
         * The icon before the label, by its registered name (IconRegistry); "" for none
         */
        const std::string &icon() const { return _icon; }

        template<class Self>
        Self &icon(this Self &self, detail::StringArg icon) {
            static_cast<Button &>(self).updateIcon(std::string{icon.value});
            return self;
        }

        /**
         * Whether a click toggles the selection (instead of selecting while pressed)
         */
        bool toggle() const { return _toggle; }

        template<class Self>
        Self &toggle(this Self &self, detail::BoolArg toggle) {
            static_cast<Button &>(self).updateToggle(toggle.value);
            return self;
        }

        /**
         * Whether a toggle button changes its selection itself when clicked
         */
        bool autoToggle() const { return _autoToggle; }

        template<class Self>
        Self &autoToggle(this Self &self, detail::BoolArg autoToggle) {
            static_cast<Button &>(self)._autoToggle = autoToggle.value;
            return self;
        }

        bool selected() const;

        template<class Self>
        Self &selected(this Self &self, detail::BoolArg selected) {
            static_cast<Button &>(self).updateSelected(selected.value);
            return self;
        }

        bool active() const override;

        /**
         * The inline skin variant (even "" for the default), or the computed one from the last style pass
         */
        Atom skinVariant() const;

        /**
         * Whether it is an action that destroys, by its skin variant: "danger"
         */
        bool danger() const;

        /**
         * Click it without the mouse, as Space and Enter do: `clicked`, at its center. A disabled one isn't.
         * @return Whether it was clicked
         */
        bool click();

        /**
         * The selection changed, with the new state
         */
        Signal<bool> changed{};
        PSYCHIC_UI_EVENT(onChange, changed)

    protected:
        std::string               _label{};
        std::string               _icon{};
        bool                      _toggle{false};
        bool                      _autoToggle{true};
        bool                      _selected{false};

        void updateLabel(const std::string &label);
        void updateIcon(const std::string &icon);
        void updateSelected(bool selected);
        void updateToggle(bool toggle);
        void skinChanged() override;

    private:
        void updateSelectedClass();
    };
}

