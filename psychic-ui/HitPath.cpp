#include <cstddef>
#include <ranges>
#include <vector>
#include "Div.hpp"
#include "HitPath.hpp"
#include "Overlay.hpp"
#include "Popup.hpp"

namespace psychic_ui {

    bool hitPath(
        const Overlay &overlay, Div *div, const float x, const float y, std::vector<Div *> &path
    ) {
        if (!div->takesMouseAt(x, y)) {
            return false;
        }
        const float localX = x - static_cast<float>(div->x() + div->scrollX());
        const float localY = y - static_cast<float>(div->y() + div->scrollY());
        if (div == &overlay) {
            // Only where a popup takes the mouse, or under a modal popup
            const std::size_t size = path.size();
            path.push_back(div);
            for (const auto &popup: std::views::reverse(overlay.allPopups())) {
                if ((popup->mouseEnabled() || popup->mouseChildren())
                    && hitPath(overlay, popup.get(), localX, localY, path)) {
                    return true;
                }
                if (popup->modal()) {
                    return true;
                }
            }
            path.resize(size);
            return false;
        }
        path.push_back(div);
        if (div->mouseChildren()) {
            const auto &children = div->children();
            for (const auto &child: std::views::reverse(children)) {
                if (hitPath(overlay, child.get(), localX, localY, path)) {
                    break;
                }
            }
        }
        return true;
    }

    bool takesPresses(const Div &div) {
        return div.mouseEnabled()
               && (div.mouseButtonChanged.hasSubscriptions() || div.mousePressed.hasSubscriptions()
                   || div.mouseReleased.hasSubscriptions() || div.clicked.hasSubscriptions()
                   || div.contextMenuRequested.hasSubscriptions() || static_cast<bool>(div.dragSource()));
    }
}
