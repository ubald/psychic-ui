#pragma once

#include <algorithm>
#include <memory>
#include <ranges>
#include <vector>

namespace psychic_ui {

    class Div;
    class Overlay;

    // Finding the divs under a point, the way the mouse events are dispatched

    /**
     * The divs a press at this point (in `div`'s parent's coordinates) goes through, outermost first. The overlay is
     * only on the path where a popup takes the mouse, or everywhere under a modal popup. With `hover`, as moves are
     * rather than presses: a div that ignores the mouse, with nothing under the point in it that takes it, lets what is
     * behind it have it.
     */
    bool hitPath(const Overlay &overlay, Div *div, float x, float y, std::vector<Div *> &path, bool hover = false);

    /**
     * Whether a div handles presses itself: what a press lands on keeps it, from hit slop and from a drag source
     * around it
     */
    bool takesPresses(const Div &div);

    /**
     * The deepest div of a path (the root first) that `accept`s, if one does
     */
    template<class Accept>
    Div *deepest(const std::vector<Div *> &path, Accept accept) {
        const auto reversed = std::views::reverse(path);
        const auto found    = std::ranges::find_if(reversed, accept);
        return found != reversed.end() ? *found : nullptr;
    }

    /**
     * Owns these divs while handlers run: one may remove another
     */
    std::vector<std::shared_ptr<Div>> keepAlive(const std::vector<Div *> &divs);
}
