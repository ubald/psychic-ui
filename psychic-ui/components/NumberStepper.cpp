#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include "NumberStepper.hpp"
#include "TextField.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/Overlay.hpp"
#include "psychic-ui/Window.hpp"
#include "psychic-ui/psychic-ui.hpp"

namespace psychic_ui {

    namespace {
        /**
         * The decimals a step needs to show exactly, up to 6
         */
        int decimalsOf(const double step) {
            int    decimals = 0;
            double scaled   = std::abs(step);
            while (decimals < 6 && std::abs(scaled - std::round(scaled)) > 1e-9 * std::max(1.0, scaled)) {
                scaled *= 10;
                ++decimals;
            }
            return decimals;
        }
    }

    NumberStepper::NumberStepper(const double value, std::function<void(double)> onChangeCallback) :
        TextField<NumberStepperSkin>("", false),
        _value(value) {
        tag("NumberStepper");

        if (onChangeCallback) {
            changed.subscribe(std::move(onChangeCallback));
        }

        // Leaving the field sets what was typed
        blurred.subscribe([this]() { commit(); });

        refresh();
    }

    double NumberStepper::value() const {
        return _value;
    }

    void NumberStepper::updateValue(const double value, const bool emit) {
        const double clamped = std::clamp(value, _min, _max);
        if (clamped != _value) {
            _value = clamped;
            refresh();
            if (!emit) {
                return;
            }
            const auto keepAlive = weak_from_this().lock(); // A handler may remove this stepper from its parent
            changed.emit(_value);
        } else {
            refresh(); // What was typed may differ from the value it gave
        }
    }

    double NumberStepper::min() const {
        return _min;
    }

    double NumberStepper::max() const {
        return _max;
    }

    void NumberStepper::updateRange(const double min, const double max) {
        _min = std::min(min, max);
        _max = std::max(min, max);
        updateValue(_value);
    }

    double NumberStepper::step() const {
        return _step;
    }

    void NumberStepper::updateStep(const double step) {
        _step = std::abs(step) > 0 ? std::abs(step) : 1;
        refresh();
    }

    int NumberStepper::decimals() const {
        return _decimals;
    }

    void NumberStepper::updateDecimals(const int decimals) {
        _decimals = decimals;
        refresh();
    }

    double NumberStepper::scale() const {
        return std::pow(10.0, _decimals >= 0 ? _decimals : decimalsOf(_step));
    }

    std::pair<double, double> NumberStepper::shownBounds() const {
        // A bound the decimals show stays itself, whatever its binary fraction (0.29 * 100 is a little less than 29)
        constexpr double tolerance = 1e-6;
        const double     scale     = this->scale();
        const double     min       = std::max(std::ceil(_min * scale - tolerance) / scale, _min);
        const double     max       = std::min(std::floor(_max * scale + tolerance) / scale, _max);
        return min <= max ? std::pair{min, max} : std::pair{_min, _max};
    }

    double NumberStepper::toShown(const double value) const {
        const double scale    = this->scale();
        const auto [min, max] = shownBounds();
        return std::clamp(std::round(value * scale) / scale, min, max);
    }

    void NumberStepper::stepBy(const int count) {
        if (!editable()) {
            return;
        }
        // From the value shown, which may be rounded
        const std::string shown = valueString();
        double            from  = _value;
        std::from_chars(shown.data(), shown.data() + shown.size(), from);
        // Rounded to the decimals shown, so that steps of 0.1 don't drift; a step they can't show (0.5 with no
        // decimals) would round back to where it started, so it is one of their units at least
        const double step = std::max(_step, 1.0 / scale());
        const double next = toShown(from + count * step);
        // A value past the bounds that can be shown (set by code) doesn't go down with a step up, nor up with one down
        updateValue((next - _value) * count < 0 ? _value : next);
    }

    std::string NumberStepper::valueString() const {
        return std::format("{:.{}f}", _value, _decimals >= 0 ? _decimals : decimalsOf(_step));
    }

    MouseEventStatus NumberStepper::handleMouseScroll(const MouseEvent &event) {
        if (editable() && hasFocus() && event.scrollY != 0 && boundsContains(event.x, event.y)) {
            const auto keepAlive = weak_from_this().lock(); // A handler may remove this stepper from its parent
            commit();
            stepBy(event.scrollY > 0 ? 1 : -1);
            return MouseEventStatus::Handled;
        }
        return TextField::handleMouseScroll(event);
    }

    void NumberStepper::commit() {
        std::string typed = text();
        if (!editable() || typed == valueString()) {
            return; // Nothing was typed: the value stays, even one with more decimals than are shown
        }
        // A typographic minus, as the field may show it, is a minus
        for (std::size_t at = typed.find("−"); at != std::string::npos; at = typed.find("−")) {
            typed.replace(at, 3, "-");
        }
        const auto first = typed.find_first_not_of(" \t");
        const auto last  = typed.find_last_not_of(" \t");
        if (first == std::string::npos) {
            refresh();
            return;
        }
        double           value = 0;
        std::string_view number{typed};
        number = number.substr(first, last + 1 - first);
        if (number.starts_with('+')) {
            number.remove_prefix(1);
        }
        const char *end = std::to_address(number.end());
        const auto [ptr, error] = std::from_chars(std::to_address(number.begin()), end, value);
        if (error != std::errc{} || ptr != end || !std::isfinite(value)) {
            refresh();
            return;
        }
        updateValue(toShown(value)); // The value is what the field shows
    }

    void NumberStepper::refresh() {
        const std::string shown = valueString();
        if (text() != shown) {
            updateText(shown);
            const auto end = static_cast<unsigned int>(shown.size()); // Digits: one UTF-16 unit each
            apply(_editing.select(end, end));
        }
        if (_skin) {
            const auto [min, max] = shownBounds();
            _skin->setBounds(editable() && _value > min, editable() && _value < max);
        }
    }

    bool NumberStepper::fieldKey(const Key key, const Mod mod) {
        if (!editable() || mod.shortcut()) {
            return false; // Editing keeps those that move the caret or copy, the others go to the app
        }
        const int steps = mod.shift ? 10 : 1;
        switch (key) {
            case Key::UP:
                commit();
                stepBy(steps);
                return true;
            case Key::DOWN:
                commit();
                stepBy(-steps);
                return true;
            case Key::ENTER:
                // With nothing typed to set, it is for the default button of the dialog around it, if there is one
                if (const Window *win = window(); win && !takesEscape() && win->overlay().defaultButton(*this)) {
                    return false;
                }
                commit();
                return true;
            case Key::ESCAPE:
                if (!takesEscape()) {
                    return false;
                }
                refresh();
                return true;
            default:
                return false;
        }
    }

    bool NumberStepper::keepsKey(const Key key, const Mod mod) const {
        // Up and Down are its steps rather than the caret's moves: modified, they are the app's as with any control
        if (mod.shortcut() && (key == Key::UP || key == Key::DOWN)) {
            return false;
        }
        return TextField::keepsKey(key, mod);
    }

    bool NumberStepper::fieldPress(const MouseEvent &event) {
        if (!_skin) {
            return false;
        }
        int x = 0;
        int y = 0;
        _skin->globalToLocal(x, y, static_cast<int>(event.windowX), static_cast<int>(event.windowY));
        const NumberStepperSkin::Part part = _skin->partAt(static_cast<float>(x), static_cast<float>(y));
        if (part == NumberStepperSkin::Part::None) {
            return false;
        }
        commit();
        stepBy(part == NumberStepperSkin::Part::Increment ? 1 : -1);
        return true; // Read-only too: a press on a button isn't one on the text
    }

    void NumberStepper::skinChanged() {
        TextField::skinChanged();
        refresh();
    }

    void NumberStepper::enabledChanged() {
        TextField::enabledChanged();
        refresh();
    }

    void NumberStepper::readOnlyChanged() {
        TextField::readOnlyChanged();
        refresh();
    }

    bool NumberStepper::takesEscape() const {
        return editable() && text() != valueString();
    }
}
