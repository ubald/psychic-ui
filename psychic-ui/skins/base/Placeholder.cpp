#include "Placeholder.hpp"
#include "psychic-ui/Div.hpp"
#include "psychic-ui/components/Label.hpp"
#include "psychic-ui/style/Properties.hpp"
#include "psychic-ui/style/Style.hpp"
#include "psychic-ui/style/Values.hpp"

namespace psychic_ui {
    namespace {
        /**
         * The padding on one side: the most specific one set wins, side, then axis, then all, as in the layout
         */
        Length paddingOf(const Style &style, Property side, Length sidePadding) {
            const Length padding = style.has(side) ? sidePadding
                                   : style.has(Property::paddingHorizontal) ? style.paddingHorizontal()
                                   : style.padding();
            return padding.isAuto() ? Length{} : padding;
        }
    }

    Placeholder::Placeholder() {
        addClassName("placeholder")
            .mouseEnabled(false) // Its field takes the mouse
            .position(Position::Absolute)
            .visible(false);
    }

    void Placeholder::styleUpdated() {
        Label::styleUpdated();
        const Div *box = parent();
        if (!box) {
            return;
        }
        const Style &style = box->computedStyle();
        // Stretched, the text view spans its box's content. Otherwise it is as wide as its text, and the box's
        // alignment places it, and us too as long as we have no insets
        const bool stretched = (style.direction() == Direction::Column || style.direction() == Direction::ColumnReverse)
                               && style.alignItems() == Align::Stretch;
        // Insets are from the inside of the box's border, so its padding has to be in them (a percent one is then of
        // the width inside the border, a fraction of a pixel less than the padding's)
        left(stretched ? paddingOf(style, Property::paddingLeft, style.paddingLeft()) : Auto);
        right(stretched ? paddingOf(style, Property::paddingRight, style.paddingRight()) : Auto);
    }
}
