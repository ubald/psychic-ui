#pragma once

#include "psychic-ui/components/Label.hpp"

namespace psychic_ui {
    /**
     * The `.placeholder` part of a text field's skin: under the text view beside it, out of the layout so that it
     * never sizes the field, and as wide as the view, so that `textAlign` puts it where the text will be.
     */
    class Placeholder : public Label {
    public:
        Placeholder();

    protected:
        void styleUpdated() override;
    };
}
