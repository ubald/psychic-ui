#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>
#include "Div.hpp"
#include "DragAndDrop.hpp"
#include "DragAndDropManager.hpp"
#include "DragEvent.hpp"
#include "DragPayload.hpp"
#include "DragPreview.hpp"
#include "HitPath.hpp"
#include "Overlay.hpp"
#include "Window.hpp"
#include "psychic-ui.hpp"
#include "style/Properties.hpp"
#include "style/Style.hpp"
#include "style/Values.hpp"

namespace psychic_ui {

    namespace {
        /**
         * Whether the div, or one around it, is leaving (`Div::exit`)
         */
        bool leaving(const Div &div) {
            for (const Div *around = &div; around; around = around->parent()) {
                if (around->exiting()) {
                    return true;
                }
            }
            return false;
        }

        /**
         * Whether the div itself isn't `display: none`. The inline display wins over any rule and applies at once, before
         * the next frame styles it.
         */
        bool displayed(const Div &div) {
            const Style &style = div.style().has(Property::display) ? div.style() : div.computedStyle();
            return style.display() != Display::None;
        }

        /**
         * Whether a drag can start from the div, or drop on it: it gets the mouse, and it isn't disabled, hidden, not
         * displayed or leaving, nor inside a div that is
         */
        bool takesDrags(const Div &div) {
            if (!div.visible() || !displayed(div) || !div.enabled() || !div.mouseEnabled() || div.inert() || leaving(div)) {
                return false;
            }
            for (const Div *around = div.parent(); around; around = around->parent()) {
                if (!around->mouseChildren()) {
                    return false;
                }
            }
            return true;
        }

        /**
         * Whether a live drag lost its source: out of the window, or on its way out. One that is disabled or ignores
         * the mouse meanwhile goes on: the window has the pointer by then.
         */
        bool sourceGone(const std::shared_ptr<Div> &source, const Window &window) {
            return !source || source->window() != &window || leaving(*source);
        }

        /**
         * The visible and enabled divs with a drop target, from `div` down, their ancestors up to it too. Those not
         * displayed are among them: `markTargets` marks them if they show while the drag lasts.
         */
        void dropTargets(Div &div, std::vector<std::shared_ptr<Div>> &targets) {
            if (!div.visible() || !div.enabled()) {
                return;
            }
            if (div.dropTarget()) {
                if (auto target = div.weak_from_this().lock()) {
                    targets.push_back(std::move(target));
                }
            }
            for (const auto &child: div.children()) {
                dropTargets(*child, targets);
            }
        }

        constexpr const char *draggingClass   = "dragging";
        constexpr const char *dropTargetClass = "drop-target";
        constexpr const char *dragOverClass   = "drag-over";
    }

    DragAndDropManager::DragAndDropManager(Window &window) : _window(window) {}

    void DragAndDropManager::cancel() {
        if (_session.active()) {
            end(false);
        } else {
            _session.cancel();
        }
    }

    bool DragAndDropManager::interrupt(const MouseEvent &press) {
        const bool another = !_session.heldBy(press.source);
        if (_session.active() && (another || press.button != MouseButton::LEFT)) {
            cancel();
            return true;
        }
        if (another) {
            _session.cancel(); // Only armed: an ordinary press
        }
        return false;
    }

    void DragAndDropManager::arm(const MouseEvent &press) {
        dragged(press.source) = false;
        if (_session.active()) {
            return;
        }
        std::vector<Div *> path{};
        hitPath(_window.overlay(), &_window, press.x, press.y, path);
        Div *source = deepest(path, [](const Div *div) { return div->dragSource() && takesDrags(*div); });
        // A control inside the source keeps its press
        if (source && std::any_of(std::next(std::ranges::find(path, source)), path.end(), [](const Div *div) {
                return takesPresses(*div);
            })) {
            source = nullptr;
        }
        if (!source) {
            _session.cancel();
            return;
        }
        int originX = 0;
        int originY = 0;
        source->localToGlobal(originX, originY);
        MouseEvent local = press;
        local.x          = press.windowX - static_cast<float>(originX);
        local.y          = press.windowY - static_cast<float>(originY);
        _session.press(source->weak_from_this(), local, source->dragSource());
    }

    bool DragAndDropManager::start(const float x, const float y) {
        if (!_session.start()) {
            _session.cancel();
            return false;
        }
        _session.move(x, y);
        begin();
        if (_session.active()) {
            over(x, y);
        }
        return true;
    }

    bool DragAndDropManager::move(const float x, const float y, const InputMode device) {
        if (!_session.heldBy(device)) {
            return _session.active();
        }
        if (sourceGone(_session.source(), _window)) {
            // A source gone from the window ends its drag, or starts none
            cancel();
            return false;
        }
        if (_session.active()) {
            _session.move(x, y);
            over(x, y);
            return true;
        }
        if (!takesDrags(*_session.source())) {
            cancel(); // It, or its container, was disabled, hidden or taken from the mouse since the press
            return false;
        }
        if (!_session.move(x, y)) {
            return false;
        }
        begin();
        if (_session.active()) {
            over(x, y);
        }
        return true;
    }

    bool DragAndDropManager::release(const float x, const float y, const InputMode device) {
        if (!_session.heldBy(device)) {
            // Another device's, or none: only its click is ours to tell
        } else if (!_session.active()) {
            _session.release(x, y); // Disarms
        } else if (sourceGone(_session.source(), _window)) {
            cancel();
        } else {
            _session.move(x, y);
            over(x, y);
            if (_session.active()) {
                end(true);
            }
        }
        return std::exchange(dragged(device), false);
    }

    void DragAndDropManager::begin() {
        const auto source = _session.source();
        _payload           = std::make_shared<const DragPayload>(*_session.payload());
        const auto payload = _payload;
        _cursorBefore      = _window.currentCursor();
        dragged(_session.inputMode()) = true;
        source->addClassName(draggingClass);

        // Every target that takes the payload shows it while the drag lasts
        std::vector<std::shared_ptr<Div>> targets{};
        dropTargets(_window, targets);
        for (const auto &target: targets) {
            if (target->dropTarget()(*payload)) {
                _targets.push_back(target);
            }
        }
        markTargets();

        // What it carries shows at the pointer
        _preview = std::make_shared<DragPreview>(*payload);
        _preview->pointer(_session.windowX(), _session.windowY(), _session.inputMode());
        _window.overlay().open(_preview);

        source->dragStarted.emit(event(*source, *payload));
    }

    void DragAndDropManager::markTargets() {
        for (const auto &weak: _targets) {
            if (const auto target = weak.lock()) {
                if (takesDrags(*target)) {
                    target->addClassName(dropTargetClass);
                } else {
                    target->removeClassName(dropTargetClass);
                }
            }
        }
    }

    void DragAndDropManager::over(const float x, const float y) {
        markTargets(); // Some may have started or stopped taking the mouse, or be leaving
        if (_preview) {
            _preview->pointer(x, y, _session.inputMode());
            _window.requestFrame();
        }
        const auto         payload = _payload;
        std::vector<Div *> path{};
        hitPath(_window.overlay(), &_window, x, y, path, true);
        Div *deepestTarget = deepest(path, [&payload](const Div *div) {
            return div->dropTarget() && takesDrags(*div) && div->dropTarget()(*payload);
        });
        const auto found   = deepestTarget ? deepestTarget->weak_from_this().lock() : nullptr;
        const auto current = _session.target();
        _window.setCursor(found ? Cursor::Move : Cursor::NotAllowed);

        if (found != current) {
            // Forgotten first: a handler that ends the drag doesn't tell it again
            _session.setTarget({});
            if (current) {
                current->removeClassName(dragOverClass);
                if (current->window() == &_window) { // A target removed from the window hears no more
                    current->dragExited.emit(event(*current, *payload));
                }
            }
            if (!_session.active()) {
                return;
            }
            _session.setTarget(found);
            if (found) {
                found->addClassName(dragOverClass);
                found->dragEntered.emit(event(*found, *payload));
            }
        }
        if (found && _session.active() && _session.target() == found) {
            found->dragMoved.emit(event(*found, *payload));
        }
    }

    void DragAndDropManager::end(const bool drop) {
        // The session is idle before any handler runs: one that starts or cancels another drag changes nothing here
        const auto payload = std::move(_payload);
        const auto source  = _session.source();
        const auto target  = _session.target();
        if (drop) {
            _session.release(_session.windowX(), _session.windowY());
        } else {
            _session.cancel();
        }
        for (const auto &weak: std::exchange(_targets, {})) {
            if (const auto marked = weak.lock()) {
                marked->removeClassName(dropTargetClass);
            }
        }
        if (source) {
            source->removeClassName(draggingClass);
        }
        _window.setCursor(_cursorBefore);
        if (const auto preview = std::exchange(_preview, nullptr)) {
            preview->close();
        }

        bool accepted = false;
        if (target) {
            target->removeClassName(dragOverClass);
            if (target->window() == &_window) {
                if (drop && takesDrags(*target)) { // Its last `dragMoved` may have changed that
                    accepted = true;
                    target->dropped.emit(event(*target, *payload));
                } else {
                    target->dragExited.emit(event(*target, *payload));
                }
            }
        }
        if (source) {
            source->dragEnded.emit(event(*source, *payload, accepted));
        }
    }

    DragEvent DragAndDropManager::event(const Div &div, const DragPayload &payload, const bool accepted) const {
        int originX = 0;
        int originY = 0;
        div.localToGlobal(originX, originY);
        const float windowX = _session.windowX();
        const float windowY = _session.windowY();
        return DragEvent{
            .x = windowX - static_cast<float>(originX), .y = windowY - static_cast<float>(originY),
            .windowX = windowX, .windowY = windowY, .payload = &payload, .source = _session.inputMode(),
            .accepted = accepted
        };
    }
}
