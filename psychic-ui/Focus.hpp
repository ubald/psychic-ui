#pragma once

#include "Div.hpp"
#include "style/Properties.hpp"
#include "style/Style.hpp"
#include "style/Values.hpp"

namespace psychic_ui::detail {
    /**
     * Whether the focus can pass through this div. Inline changes take effect before the next style pass.
     * Only the div that takes the focus also needs focusEnabled().
     */
    inline bool allowsFocus(const Div &div) {
        const Style  &style   = div.style();
        const bool    visible = style.has(Property::visible) ? style.visible() : div.visible();
        const Display display = style.has(Property::display) ? style.display() : div.computedStyle().display();
        return div.enabled() && visible && display != Display::None;
    }
}
