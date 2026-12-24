#pragma once

#include "Div.hpp"
#include "style/Properties.hpp"
#include "style/Style.hpp"
#include "style/Values.hpp"

namespace psychic_ui::detail {
    /**
     * Whether a div is hidden or not displayed itself. Its inline style, which wins over any rule, counts before the
     * next style pass.
     */
    inline bool hidden(const Div &div) {
        const Style  &style   = div.style();
        const bool    visible = style.has(Property::visible) ? style.visible() : div.visible();
        const Display display = style.has(Property::display) ? style.display() : div.computedStyle().display();
        return !visible || display == Display::None;
    }

    /**
     * Whether the focus can pass through this div: enabled and not `hidden`.
     * Only the div that takes the focus also needs focusEnabled().
     */
    inline bool allowsFocus(const Div &div) {
        return div.enabled() && !hidden(div);
    }
}
