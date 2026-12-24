#pragma once

#include <memory>
#include <vector>

namespace psychic_ui {

    class Div;
    class Window;

    /**
     * @class FocusManager
     *
     * A window's keyboard focus: which divs have it, whether it shows, and where it goes next. It is the only one to
     * write this state. The window owns it, tells it when a frame or a key is coming, and keeps the public functions
     * (`Window::requestFocus`, `focusNext`...), which forward here.
     *
     * **The path.** The focus is on a div and everything around it, from the window down: `focusPath()`, all of which
     * `hasFocus()`. Its `focusEnabled` divs match `:focus`, and `:focus-visible` too while `focusVisible()`. The
     * deepest of these, or the focused div itself when there is none, holds the focus.
     *
     * **What can have it.** A disabled, hidden or `display: none` div doesn't take the focus, nor does anything inside
     * it: the path stops at its parent. What changes under the focus is settled before the next frame or key
     * (`settleFocus`): a container disabled or hidden, or the holder hidden, loses it to its parent. The holder only
     * disabled itself keeps it, and so does what is inside the holder, whatever its state. A div that is removed leaves
     * the focus to its parent at once (`releaseFocus`).
     *
     * **Where Tab goes on.** From the place of the focused div, in document order, whether Tab stops there or not. When
     * the path stopped at the parent of a disabled or hidden div, from the place of that div as long as the focus stays
     * there. A removed div has no place any more: from its parent's. While a popup traps the focus
     * (`Overlay::focusScope`), only among its divs.
     *
     * **When the ring shows.** Each request says: moved with the keyboard, it shows; with a press, it doesn't. What
     * moves the focus for another reason (settling it, a popup giving it back) keeps it as it was, but for a div that
     * is removed, which hides it. `focusVisible(bool)` changes it without moving the focus.
     *
     * **Requests from handlers.** What loses the focus emits `blurred`, then the new path `focused`, each outermost
     * first. A handler may ask for the focus in turn: it moves at once, before `requestFocus` returns to the handler,
     * and the move it was called for stops there. What that one hadn't focused yet emits nothing, what it had emits
     * `blurred` unless it is on the new path, and what keeps the focus isn't told again. So the last request wins; one
     * for the path the focus is moving to already only changes `focusVisible()`. Other handlers of the event being
     * emitted still run, after the events of the move that one of them asked for. Requests nest up to
     * `maxFocusRequests`, past which only those that go back along the path (a removed div's) are heard. A handler may
     * also remove or disable what is being focused: the path stops at its parent. What it hides is settled with the
     * next frame or key. It may drop the last reference to any div of the path, the window (and so this) included: all
     * are kept alive until the move is over.
     */
    class FocusManager {
    public:
        /**
         * How many requests may run inside one another (see `Window::maxFocusRequests`)
         */
        static constexpr int maxFocusRequests = 64;

        explicit FocusManager(Window &window);

        /**
         * The divs that have the focus, the window first
         */
        const std::vector<Div *> &focusPath() const { return _focusPath; }

        /**
         * The deepest div of the path, or nullptr
         */
        Div *focusedDiv() const { return _focusPath.empty() ? nullptr : _focusPath.back(); }

        /**
         * The deepest div of the path that takes the focus (`focusEnabled`), or nullptr
         */
        Div *focusHolder() const;

        bool focusVisible() const { return _focusVisible; }

        /**
         * Show the focus or not where it is, without moving it
         */
        void focusVisible(bool visible);

        /**
         * Whether a div is on the path of the focus, or on the one it is moving to
         */
        bool focusGoesTo(const Div &div) const;

        /**
         * Move the focus to a div, or as near as it can go, or nowhere (nullptr)
         */
        void requestFocus(Div *component, bool visible = false);

        /**
         * Move the focus to the next div Tab stops at, or the previous one, wrapping around
         * @return Whether there was one
         */
        bool focusNext(bool backwards = false);

        /**
         * A frame or a key is coming: take the focus from a div hidden since, or out of a container disabled or hidden
         * since. A div only disabled itself keeps it.
         */
        void settleFocus();

        /**
         * A div leaves its parent, maybe with the focus: it goes to the parent, or on to where it is moving
         */
        void releaseFocus(Div &removed);

        /**
         * The divs under `div` (it included) that Tab stops at, in document order
         */
        static void focusables(Div *div, std::vector<Div *> &list);

    private:
        Window             &_window; // It owns this
        std::vector<Div *> _focusPath{};
        bool               _focusVisible{false};

        /**
         * The disabled or hidden div the focus path stopped at the parent of, if it did: Tab goes on from its place
         */
        std::weak_ptr<Div> _focusLost{};

        /**
         * The path the focus is moving to, while its events are emitted; null once a handler moved it elsewhere
         */
        const std::vector<Div *> *_focusTarget{nullptr};
        int                       _focusMoves{0}; // The requests running inside one another

        /**
         * Tell these divs, those that have the focus and aren't on the path it is moving to, that they lost it
         * @return Whether the move goes on: false once a handler asked for another
         */
        bool blurLeaving(const std::vector<Div *> &leaving);
    };
}
