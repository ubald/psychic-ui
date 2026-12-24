#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <vector>
#include "Div.hpp"
#include "Focus.hpp"
#include "FocusManager.hpp"
#include "HitPath.hpp"
#include "Overlay.hpp"
#include "Popup.hpp"
#include "Window.hpp"
#include "style/Properties.hpp"
#include "style/Style.hpp"
#include "style/Values.hpp"

namespace psychic_ui {

    FocusManager::FocusManager(Window &window) :
        _window(window) {}

    namespace {
        /**
         * Whether a div is hidden or not displayed itself. Its inline style, which wins over any rule, counts before
         * the next style pass.
         */
        bool hidden(const Div &div) {
            const Style  &style   = div.style();
            const bool    visible = style.has(Property::visible) ? style.visible() : div.visible();
            const Display display = style.has(Property::display) ? style.display() : div.computedStyle().display();
            return !visible || display == Display::None;
        }

        /**
         * Whether a div (and anything inside it) cannot take the focus: disabled, hidden or not displayed, what its
         * inline style says counting before the next style pass (a container just shown or hidden)
         */
        bool shut(const Div &div) {
            return !detail::allowsFocus(div);
        }
    }

    void FocusManager::settleFocus() {
        Div *holder = deepest(_focusPath, [](const Div *div) { return div->focusEnabled(); });
        if (!holder) {
            holder = focusedDiv();
        }
        for (const Div *div: _focusPath) {
            if (div == holder) {
                if (hidden(*holder)) {
                    const auto lost = holder->weak_from_this();
                    requestFocus(holder->parent(), _focusVisible); // Not itself: its computed style may not say so yet
                    _focusLost = lost; // Tab goes on from its place
                }
                return;
            }
            if (shut(*div)) {
                requestFocus(focusedDiv(), _focusVisible);
                return;
            }
        }
    }

    void FocusManager::requestFocus(Div *component, const bool visible) {
        // Build the path
        std::vector<Div *> path{};
        for (Div *ancestor = component; ancestor != nullptr; ancestor = ancestor->parent()) {
            path.insert(path.begin(), ancestor);
        }
        // What is being removed goes away with the focus, even if its blur handler asks for it back
        path.erase(
            std::ranges::find_if(path, [](const Div *div) { return div->parent() && div->parent()->childIndex(div) < 0; }),
            path.end()
        );
        // When handlers keep asking, the focus only goes back along its path (a div removed from it)
        if (_focusMoves > maxFocusRequests && std::ranges::mismatch(path, _focusPath).in1 != path.end()) {
            return;
        }

        // Neither a disabled or hidden div nor anything inside one takes the focus (a press on a disabled field, a
        // popup giving it back to a trigger disabled or hidden meanwhile): the path stops at its parent
        path.erase(std::ranges::find_if(path, [](const Div *div) { return shut(*div); }), path.end());

        // Tab goes on from the first div the path leaves out, if any
        Div *last = path.empty() ? nullptr : path.back();
        Div *lost = component == last ? nullptr : component;
        while (lost && lost->parent() != last) {
            lost = lost->parent();
        }
        _focusLost = lost ? lost->weak_from_this() : std::weak_ptr<Div>{};

        focusVisible(visible);
        // A handler of a move going on may be asking: this one replaces it, unless it goes there already
        if (_focusTarget && path == *_focusTarget) {
            return;
        }
        const bool nested = _focusMoves > 0;

        // Handlers may remove any of these, the window too, and ask for the focus: each leaves `_focusTarget` pointing
        // elsewhere if it did, and this move stops there. A div `hasFocus()` from when it is told it has it until it is
        // told it lost it, so the move that replaces this one knows what is left to tell.
        const std::vector<Div *> leaving     = _focusPath;
        const auto               heldLeaving = keepAlive(leaving);
        const auto               heldPath    = keepAlive(path);
        struct Move {
            FocusManager             &focus;
            const std::vector<Div *> &path;

            Move(FocusManager &moving, const std::vector<Div *> &target) : focus(moving), path(target) {
                ++focus._focusMoves;
                focus._focusTarget = &path;
            }

            Move(const Move &) = delete;
            Move &operator=(const Move &) = delete;
            Move(Move &&) = delete;
            Move &operator=(Move &&) = delete;

            ~Move() {
                --focus._focusMoves;
                if (focus._focusTarget == &path) {
                    focus._focusTarget = nullptr;
                }
            }
        };
        const Move move{*this, path};

        // Compare with current and unfocus
        if (!blurLeaving(leaving)) {
            return;
        }

        // Set new focus path
        _focusPath = path;
        const Div *holder = deepest(path, [](const Div *div) { return div->focusEnabled(); });
        bool       held   = false; // Whether we're past the holder: disabled now, it keeps the focus
        Div       *parent = nullptr;
        for (auto it = path.begin(); it != path.end(); ++it) {
            Div *div = *it;
            // Removed or disabled by a handler since, with what is around it or not: the path stops before it, and Tab
            // goes on from what was disabled
            if (div->parent() != parent
                || (!held && std::any_of(path.begin(), std::next(it), [](const Div *on) { return !on->enabled(); }))) {
                requestFocus(div->parent() == parent ? div : parent, _focusVisible);
                return;
            }
            // Focused again when it was already, but only once whatever its handlers ask
            if (!nested || !div->hasFocus()) {
                div->setFocused(true);
                div->focused.emit();
                if (_focusTarget != &path) {
                    return;
                }
            }
            held   = held || div == holder;
            parent = div;
        }
    }

    bool FocusManager::blurLeaving(const std::vector<Div *> &leaving) {
        const std::vector<Div *> *target = _focusTarget;
        for (Div *div: leaving) {
            if (div->hasFocus() && std::ranges::find(*target, div) == target->end()) {
                div->setFocused(false);
                div->blurred.emit();
                if (_focusTarget != target) {
                    return false;
                }
            }
        }
        return true;
    }

    bool FocusManager::focusGoesTo(const Div &div) const {
        const std::vector<Div *> &path = _focusTarget ? *_focusTarget : _focusPath;
        return std::ranges::find(path, &div) != path.end();
    }

    void FocusManager::releaseFocus(Div &removed) {
        const auto from = std::ranges::find(_focusPath, &removed);
        if (from == _focusPath.end()) {
            return;
        }
        if (_focusTarget && !focusGoesTo(removed)) {
            blurLeaving({from, _focusPath.end()}); // Told while it is still in the window; the move goes on
        } else {
            requestFocus(removed.parent());
        }
    }

    void FocusManager::focusVisible(const bool visible) {
        if (visible == _focusVisible) {
            return;
        }
        _focusVisible = visible;
        for (Div *div: _focusPath) {
            div->invalidateStyle(); // `:focus-visible` changed
        }
    }

    void FocusManager::focusables(Div *div, std::vector<Div *> &list) {
        if (shut(*div)) {
            return;
        }
        div->updateTabStops();
        if (div->focusEnabled()) {
            list.push_back(div);
        }
        for (const auto &child: div->children()) {
            focusables(child.get(), list);
        }
    }

    namespace {
        /**
         * Whether `div` comes before `other` in document order (a div comes before what is inside it)
         */
        bool precedes(const Div *div, const Div *other) {
            const auto pathTo = [](const Div *end) {
                std::vector<const Div *> path{};
                for (; end; end = end->parent()) {
                    path.push_back(end);
                }
                std::ranges::reverse(path);
                return path;
            };
            const auto path      = pathTo(div);
            const auto otherPath = pathTo(other);
            const auto [at, otherAt] = std::ranges::mismatch(path, otherPath);
            if (at == path.end() || otherAt == otherPath.end()) {
                return path.size() < otherPath.size(); // One is inside the other
            }
            const Div *parent = (*at)->parent();
            return parent && parent->childIndex(*at) < parent->childIndex(*otherAt);
        }
    }

    bool FocusManager::focusNext(const bool backwards) {
        // From where the focus is, whether Tab stops there or not, or from what lost it to its parent. Looked for
        // before the stops, which a row group may change as they are listed.
        const Div *holder = deepest(_focusPath, [](const Div *div) { return div->focusEnabled(); });
        const auto lost   = _focusLost.lock();
        const Div *origin = lost && lost->parent() == focusedDiv() ? lost.get() : focusedDiv();
        std::vector<Div *> list{};
        // Within the popup that traps the focus (a menu, a dialog), otherwise the app
        if (Popup *scope = _window.overlay().focusScope()) {
            focusables(scope, list);
        } else {
            focusables(&_window.appContainer(), list);
        }
        if (list.empty()) {
            return false;
        }
        // The stops before the origin, then the origin if it is one, then those after
        const auto count  = list.size();
        const auto before = std::ranges::partition_point(list, [origin](const Div *stop) { return precedes(stop, origin); });
        auto       index  = static_cast<std::size_t>(std::distance(list.begin(), before));
        if (!backwards) {
            index += index < count && list[index] == origin ? 1 : 0;
        } else {
            // The focus may be deeper than what holds it (on a button's skin): that one isn't the previous stop
            index -= index > 0 && list[index - 1] == holder ? 1 : 0;
            index += count - 1;
        }
        requestFocus(list[index % count], true);
        return true;
    }
}
