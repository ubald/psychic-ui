#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>
#include "DragAndDrop.hpp"
#include "DragEvent.hpp"
#include "DragPayload.hpp"
#include "psychic-ui.hpp"
#include "style/Values.hpp"

namespace psychic_ui {

    class Div;
    class DragPreview;
    class Window;

    /**
     * @class DragAndDropManager
     *
     * A window's drag and drop: what happens around its session (`DragAndDrop`, which only says where the drag is at).
     * It finds the drag source under a press and the drop target under the pointer, gives them their classes
     * (`dragging`, `drop-target`, `drag-over`) and their signals, sets the cursor and shows the `DragPreview`.
     *
     * The window owns it and passes it the pointer's presses, moves and releases before the divs get them; the answers
     * say what is left for the divs. What is the window's stays there: the touch gestures, the clicks, the hover.
     *
     * Only the device that started a drag (the mouse, a pen or a finger) moves, drops or releases it. A div that
     * doesn't get the mouse (`mouseEnabled`, its ancestors' `mouseChildren`) or is leaving (`Div::exit`) is neither a
     * source nor a target; a source that starts leaving cancels its drag.
     */
    class DragAndDropManager {
    public:
        explicit DragAndDropManager(Window &window);

        const DragAndDrop &session() const { return _session; }

        /**
         * What the live drag shows under the pointer (in the overlay), or nullptr
         */
        DragPreview *preview() const { return _preview.get(); }

        /**
         * A press about to go to the divs: during a drag, another button's or device's cancels it. A drag only armed is
         * disarmed by another device's, which stays an ordinary press.
         * @return Whether it cancelled a live drag, so that the press goes nowhere
         */
        bool interrupt(const MouseEvent &press);

        /**
         * Arms the session for a left press on the deepest drag source under it
         */
        void arm(const MouseEvent &press);

        /**
         * Starts the armed drag now, however far the pointer moved, with the pointer at this point (a long press)
         * @return Whether it started (the source may refuse)
         */
        bool start(float x, float y);

        /**
         * Moves an armed or live drag, when the device that moves is its own
         * @return Whether a drag takes the move (another device's too, which does nothing), so that the divs don't
         */
        bool move(float x, float y, InputMode device);

        /**
         * Ends the left press of a device: drops its live drag where it is released
         * @return Whether the press started a drag, so that it doesn't click
         */
        bool release(float x, float y, InputMode device);

        /**
         * Ends the drag without a drop (the target under the pointer gets `dragExited`, the source `dragEnded`), or
         * disarms the press
         */
        void cancel();

    private:
        Window                             &_window; // It owns this
        DragAndDrop                        _session{};
        std::shared_ptr<const DragPayload> _payload{}; // The live drag's, kept alive through its signals
        std::vector<std::weak_ptr<Div>>    _targets{}; // Those that accept its payload
        Cursor                             _cursorBefore{Cursor::Arrow};
        std::shared_ptr<DragPreview>       _preview{};  // Open while a drag lasts
        std::array<bool, 3>                _dragged{};  // By device: its left press, still held, started a drag

        bool &dragged(const InputMode device) { return _dragged[static_cast<std::size_t>(device)]; }

        /**
         * The drag just started: marks the source and the targets, then tells the source
         */
        void begin();

        /**
         * Marks the targets that accept the payload, those that can take a drop now
         */
        void markTargets();

        /**
         * Finds the target under the pointer, and tells the one left and the one reached
         */
        void over(float x, float y);

        /**
         * Ends the live drag, with a drop on the target under the pointer or cancelled
         */
        void end(bool drop);

        /**
         * The drag at the pointer, in `div`'s content coordinates
         */
        DragEvent event(const Div &div, const DragPayload &payload, bool accepted = false) const;
    };
}
