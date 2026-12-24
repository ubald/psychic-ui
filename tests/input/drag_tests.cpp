#include <algorithm>
#include <any>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "../backends/fake_system_window.hpp"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/DragAndDrop.hpp>
#include <psychic-ui/DragEvent.hpp>
#include <psychic-ui/DragPayload.hpp>
#include <psychic-ui/DragPreview.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

namespace {
    /**
     * A session with a source whose function counts its calls and gives a payload, or refuses
     */
    struct Session {
        DragAndDrop          session{};
        std::shared_ptr<Div> source{std::make_shared<Div>()};
        int                  calls{0};
        bool                 refuse{false};
        MouseEvent           seen{};

        DragSourceFn sourceFn() {
            return [this](const MouseEvent &press) -> std::optional<DragPayload> {
                ++calls;
                seen = press;
                if (refuse) {
                    return std::nullopt;
                }
                return DragPayload{.type = "test/chip", .data = std::any(42), .label = "Chip"};
            };
        }

        void press(float x, float y, InputMode mode = InputMode::Pointer) {
            MouseEvent event{.x = x - 5, .y = y - 5, .windowX = x, .windowY = y};
            event.button = MouseButton::LEFT;
            event.down   = true;
            event.source = mode;
            session.press(source, event, sourceFn());
        }
    };
}

TEST_CASE("a drag session is idle until a press on a source", "[drag]") {
    const DragAndDrop session;
    CHECK(session.state() == DragAndDrop::State::Idle);
    CHECK_FALSE(session.active());
    CHECK(session.payload() == nullptr);
    CHECK(session.source() == nullptr);
    CHECK(DragAndDrop::dragThreshold == 4.0f);
}

TEST_CASE("a press arms the session, which drags only past the threshold", "[drag]") {
    Session s;
    s.press(10, 10);
    CHECK(s.session.state() == DragAndDrop::State::Armed);
    CHECK_FALSE(s.session.active());
    CHECK(s.session.payload() == nullptr);
    CHECK(s.session.source() == s.source);

    // 4 px away is not past the threshold
    CHECK_FALSE(s.session.move(14, 10));
    CHECK_FALSE(s.session.move(10, 6));
    CHECK(s.session.state() == DragAndDrop::State::Armed);
    CHECK(s.calls == 0);

    // About 4.24 px away is
    CHECK(s.session.move(13, 13));
    CHECK(s.session.state() == DragAndDrop::State::Dragging);
    CHECK(s.session.active());
    CHECK(s.calls == 1);
    CHECK(s.seen.x == 5.0f); // The press as the source got it
    CHECK(s.seen.windowX == 10.0f);
    REQUIRE(s.session.payload() != nullptr);
    CHECK(s.session.payload()->type == "test/chip");
    CHECK(std::any_cast<int>(s.session.payload()->data) == 42);
    CHECK(s.session.payload()->label == "Chip");
    CHECK(s.session.windowX() == 13.0f);
    CHECK(s.session.windowY() == 13.0f);
    CHECK(s.session.inputMode() == InputMode::Pointer);

    // Moves while dragging are the drag's, and the source is asked once
    CHECK(s.session.move(11, 11));
    CHECK(s.session.windowX() == 11.0f);
    CHECK(s.calls == 1);
}

TEST_CASE("a release before the threshold leaves no drag", "[drag]") {
    Session s;
    s.press(10, 10);
    CHECK_FALSE(s.session.move(12, 11));
    CHECK_FALSE(s.session.release(12, 11)); // Not the drag's: the click happens
    CHECK(s.session.state() == DragAndDrop::State::Idle);
    CHECK(s.session.source() == nullptr);
    CHECK(s.calls == 0);

    // A move after the release starts nothing
    CHECK_FALSE(s.session.move(40, 40));
    CHECK(s.session.state() == DragAndDrop::State::Idle);
    CHECK(s.calls == 0);
}

TEST_CASE("a release while dragging ends the drag", "[drag]") {
    Session s;
    s.press(10, 10);
    REQUIRE(s.session.move(30, 10));
    CHECK(s.session.release(32, 10)); // The drag's: no click
    CHECK(s.session.state() == DragAndDrop::State::Idle);
    CHECK_FALSE(s.session.active());
    CHECK(s.session.payload() == nullptr);
    CHECK(s.session.source() == nullptr);
}

TEST_CASE("cancel returns the session to idle", "[drag]") {
    Session s;

    SECTION("armed") {
        s.press(10, 10);
        s.session.cancel();
        CHECK(s.session.state() == DragAndDrop::State::Idle);
        CHECK_FALSE(s.session.move(40, 40));
        CHECK(s.calls == 0);
    }

    SECTION("dragging") {
        s.press(10, 10);
        REQUIRE(s.session.move(40, 40));
        s.session.cancel();
        CHECK(s.session.state() == DragAndDrop::State::Idle);
        CHECK(s.session.payload() == nullptr);
        CHECK_FALSE(s.session.release(40, 40));
    }

    SECTION("idle") {
        s.session.cancel();
        CHECK(s.session.state() == DragAndDrop::State::Idle);
    }
}

TEST_CASE("a source that gives no payload refuses the drag", "[drag]") {
    Session s;
    s.refuse = true;
    s.press(10, 10);
    CHECK_FALSE(s.session.move(40, 40));
    CHECK(s.calls == 1);
    CHECK(s.session.state() == DragAndDrop::State::Idle);
    CHECK_FALSE(s.session.release(40, 40));
}

TEST_CASE("a drag session doesn't keep its source alive", "[drag]") {
    Session s;

    SECTION("removed while armed: no drag starts") {
        s.press(10, 10);
        s.source.reset();
        CHECK_FALSE(s.session.move(40, 40));
        CHECK(s.session.state() == DragAndDrop::State::Idle);
        CHECK(s.calls == 0);
    }

    SECTION("removed while dragging: the drag ends") {
        s.press(10, 10);
        REQUIRE(s.session.move(40, 40));
        s.source.reset();
        CHECK(s.session.source() == nullptr);
        CHECK_FALSE(s.session.move(50, 50));
        CHECK(s.session.state() == DragAndDrop::State::Idle);
        CHECK(s.session.payload() == nullptr);
    }
}

TEST_CASE("start drags an armed session at once, as a long press does", "[drag]") {
    Session s;
    CHECK_FALSE(s.session.start()); // Nothing armed
    s.press(10, 10, InputMode::Touch);
    CHECK(s.session.start());
    CHECK(s.session.active());
    CHECK(s.session.inputMode() == InputMode::Touch);
    CHECK(s.calls == 1);
    CHECK_FALSE(s.session.start()); // Already dragging
    CHECK(s.calls == 1);
}

TEST_CASE("a press while dragging doesn't restart the drag", "[drag]") {
    Session s;
    s.press(10, 10);
    REQUIRE(s.session.move(40, 40));
    s.press(60, 60);
    CHECK(s.session.active());
    CHECK(s.session.windowX() == 40.0f);
    CHECK(s.calls == 1);
}

TEST_CASE("a drag session holds its target weakly, while dragging only", "[drag]") {
    Session s;
    auto    target = std::make_shared<Div>();
    s.press(10, 10);
    s.session.setTarget(target); // Armed: not yet
    CHECK(s.session.target() == nullptr);
    REQUIRE(s.session.move(40, 40));
    s.session.setTarget(target);
    CHECK(s.session.target() == target);
    target.reset();
    CHECK(s.session.target() == nullptr);

    auto other = std::make_shared<Div>();
    s.session.setTarget(other);
    s.session.cancel();
    CHECK(s.session.target() == nullptr);
}

TEST_CASE("a drag event defaults to an unaccepted pointer event", "[drag]") {
    const DragEvent event{};
    CHECK(event.payload == nullptr);
    CHECK(event.source == InputMode::Pointer);
    CHECK_FALSE(event.accepted);
}

namespace {
    /**
     * A window with a list of two drag sources (`item0`, `item1`) on the left, and two drop targets: `warm` takes
     * the sources' payload type and holds a child that takes nothing (`inner`), `cold` takes another type only.
     * Every drag signal, and every click on the sources, is logged.
     */
    struct Dragging {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        Div                        *list{nullptr};
        Div                        *item0{nullptr};
        Div                        *item1{nullptr};
        Div                        *warm{nullptr};
        Div                        *inner{nullptr};
        Div                        *cold{nullptr};
        std::vector<std::string>    log{};
        std::vector<DragEvent>      events{};   // Their payloads are only valid during the call: see `carried`
        std::vector<std::string>    carried{};  // Each event's payload's data
        int                         sourceCalls{0};
        int                         clicks{0};
        std::shared_ptr<Div>        previewDiv{}; // The sources' payloads' preview, when set

        static Div &box(Div &parent, float left, float top, float width, float height) {
            return parent.add<Div>().position(Position::Absolute).left(left).top(top).width(width).height(height);
        }

        Div &source(const std::string &name) {
            auto &item = list->add<Div>().height(40).shrink(0);
            item.dragSource([this, name](const MouseEvent &) -> std::optional<DragPayload> {
                ++sourceCalls;
                return DragPayload{.type = "test/chip", .data = std::any(name), .label = name, .preview = previewDiv};
            });
            item.onClick([this] { ++clicks; });
            listen(item, name);
            return item;
        }

        void listen(Div &div, const std::string &name) {
            const auto logged = [this, name](const std::string &what) {
                return [this, name, what](const DragEvent &event) {
                    log.push_back(name + " " + what + (what == "end" && event.accepted ? " accepted" : ""));
                    events.push_back(event);
                    carried.push_back(event.payload ? std::any_cast<std::string>(event.payload->data) : "");
                };
            };
            div.onDragStart(logged("start"))
                .onDragEnd(logged("end"))
                .onDragEnter(logged("enter"))
                .onDragMove(logged("move"))
                .onDragExit(logged("exit"))
                .onDrop(logged("drop"));
        }

        Dragging() {
            auto &app = window->appContainer();
            list      = &box(app, 0, 0, 100, 200).column();
            item0     = &source("item0");
            item1     = &source("item1");
            warm      = &box(app, 200, 0, 100, 100).dropTarget([](const DragPayload &payload) {
                return payload.type == "test/chip";
            });
            inner     = &box(*warm, 50, 50, 40, 40).dropTarget([](const DragPayload &) { return false; });
            cold      = &box(app, 400, 0, 100, 100).dropTarget([](const DragPayload &payload) {
                return payload.type == "other";
            });
            listen(*warm, "warm");
            listen(*inner, "inner");
            listen(*cold, "cold");
            sys.layout();
        }

        void press(float x, float y) const {
            window->handleMouseButtonChange({.x = x, .y = y, .button = MouseButton::LEFT, .down = true});
        }

        void move(float x, float y) const {
            window->handleMouseMove({.x = x, .y = y}, false);
        }

        void release(float x, float y) const {
            window->handleMouseButtonChange({.x = x, .y = y, .button = MouseButton::LEFT, .down = false});
        }

        /**
         * Presses on the first item and drags past the threshold
         */
        void startDrag() {
            press(50, 20);
            move(60, 20);
            REQUIRE(window->dragAndDrop().active());
        }

        /**
         * Where the div's content starts, in window coordinates
         */
        static std::pair<float, float> origin(const Div &div) {
            int x = 0;
            int y = 0;
            div.localToGlobal(x, y);
            return {static_cast<float>(x), static_cast<float>(y)};
        }

        static bool has(const Div &div, const std::string &className) {
            return div.classNames().contains(className);
        }
    };
}

TEST_CASE("dragging past the threshold starts a drag and marks the source", "[drag]") {
    Dragging drag;
    drag.press(50, 20);
    drag.move(53, 20); // Not past the threshold
    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK_FALSE(Dragging::has(*drag.item0, "dragging"));
    CHECK(drag.sourceCalls == 0);

    drag.move(60, 22);
    CHECK(drag.window->dragAndDrop().active());
    CHECK(drag.sourceCalls == 1);
    CHECK(Dragging::has(*drag.item0, "dragging"));
    CHECK_FALSE(Dragging::has(*drag.item1, "dragging"));
    REQUIRE(drag.log == std::vector<std::string>{"item0 start"});
    const DragEvent &started = drag.events.back();
    const auto [item0X, item0Y] = Dragging::origin(*drag.item0);
    CHECK(started.x == 60.0f - item0X);
    CHECK(started.y == 22.0f - item0Y);
    CHECK(started.windowX == 60.0f);
    CHECK(drag.carried.back() == "item0");
    CHECK(drag.window->dragAndDrop().source().get() == drag.item0);

    drag.release(60, 22);
    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK_FALSE(Dragging::has(*drag.item0, "dragging"));
    CHECK(drag.log == std::vector<std::string>{"item0 start", "item0 end"});
    CHECK(drag.clicks == 0); // The press's click is the drag's

    // A drag from the second item: its coordinates are its own
    drag.events.clear();
    drag.press(50, 60);
    drag.move(50, 70);
    REQUIRE(drag.window->dragAndDrop().active());
    CHECK(drag.window->dragAndDrop().source().get() == drag.item1);
    CHECK(drag.events.back().y == 70.0f - Dragging::origin(*drag.item1).second);
    CHECK(drag.events.back().windowY == 70.0f);
    CHECK(drag.carried.back() == "item1");
}

TEST_CASE("a press that doesn't move is still a click", "[drag]") {
    const Dragging drag;
    drag.press(50, 20);
    drag.move(52, 21);
    drag.release(52, 21);
    CHECK(drag.clicks == 1);
    CHECK(drag.sourceCalls == 0);
    CHECK(drag.log.empty());
    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK(drag.window->dragAndDrop().state() == DragAndDrop::State::Idle);
}

TEST_CASE("only accepting targets enter, move, exit and drop", "[drag]") {
    Dragging drag;
    drag.startDrag();
    drag.log.clear();

    drag.move(450, 50); // Over the target that refuses
    CHECK(drag.log.empty());

    drag.move(220, 30); // Over the one that accepts
    CHECK(drag.log == std::vector<std::string>{"warm enter", "warm move"});
    const auto [warmX, warmY] = Dragging::origin(*drag.warm);
    CHECK(drag.events.back().x == 220.0f - warmX);
    CHECK(drag.events.back().y == 30.0f - warmY);
    CHECK(Dragging::has(*drag.warm, "drag-over"));

    drag.move(230, 30);
    drag.move(260, 60); // Over its child, which refuses: still the accepting one
    CHECK(drag.log == std::vector<std::string>{"warm enter", "warm move", "warm move", "warm move"});
    CHECK_FALSE(Dragging::has(*drag.inner, "drag-over"));

    drag.move(450, 50);
    CHECK(drag.log.back() == "warm exit");
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));

    drag.log.clear();
    drag.move(220, 30);
    drag.release(222, 30);
    CHECK(drag.log == std::vector<std::string>{
        "warm enter", "warm move", "warm move", "warm drop", "item0 end accepted"
    });
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
    const DragEvent &drop = drag.events[drag.events.size() - 2];
    CHECK(drop.x == 222.0f - warmX);
    CHECK(drag.carried[drag.carried.size() - 2] == "item0");
    CHECK(drag.events.back().accepted);
    CHECK(drag.clicks == 0);
}

TEST_CASE("accepting targets show drop-target while the drag lasts", "[drag]") {
    Dragging drag;
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
    drag.startDrag();
    CHECK(Dragging::has(*drag.warm, "drop-target"));
    CHECK_FALSE(Dragging::has(*drag.inner, "drop-target"));
    CHECK_FALSE(Dragging::has(*drag.cold, "drop-target"));
    drag.move(220, 30);
    CHECK(Dragging::has(*drag.warm, "drop-target"));
    drag.release(600, 300);
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
}

TEST_CASE("dropping outside a target ends without a drop", "[drag]") {
    Dragging drag;
    drag.startDrag();
    drag.move(220, 30);
    drag.log.clear();
    drag.move(600, 300);
    drag.release(600, 300);
    CHECK(drag.log == std::vector<std::string>{"warm exit", "item0 end"});
    CHECK_FALSE(drag.events.back().accepted);
    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK(drag.clicks == 0);

    // Dropped on the target that refuses: no drop either
    drag.log.clear();
    drag.startDrag();
    drag.move(450, 50);
    drag.release(450, 50);
    CHECK(drag.log == std::vector<std::string>{"item0 start", "item0 end"});
}

TEST_CASE("escape cancels a drag", "[drag]") {
    Dragging drag;
    drag.startDrag();
    drag.move(220, 30);
    drag.log.clear();

    SECTION("escape") {
        CHECK(drag.window->handleKeyPress(Key::ESCAPE, Mod{}));
    }

    SECTION("the window losing the focus") {
        drag.window->windowDeactivated();
    }

    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK(drag.log == std::vector<std::string>{"warm exit", "item0 end"});
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
    CHECK_FALSE(Dragging::has(*drag.item0, "dragging"));

    // The rest of the press drags nothing and clicks nothing
    drag.move(230, 30);
    drag.release(230, 30);
    drag.move(52, 20);
    drag.release(52, 20);
    CHECK(drag.log.size() == 2);
    CHECK(drag.clicks == 0);
}

TEST_CASE("the cursor shows whether a drop is possible", "[drag]") {
    Dragging drag;
    drag.move(50, 20);
    const Cursor before = drag.sys.cursor;
    drag.startDrag();
    CHECK(drag.sys.cursor == Cursor::NotAllowed);
    drag.move(220, 30);
    CHECK(drag.sys.cursor == Cursor::Move);
    drag.move(450, 50);
    CHECK(drag.sys.cursor == Cursor::NotAllowed);
    drag.move(220, 30);
    drag.release(220, 30);
    CHECK(drag.sys.cursor == before);
}

TEST_CASE("a target removed mid-drag stops receiving", "[drag]") {
    Dragging drag;
    const auto keep = drag.warm->shared_from_this(); // Still alive, out of the window
    drag.startDrag();
    drag.move(220, 30);
    drag.log.clear();
    drag.window->appContainer().remove(*drag.warm);
    drag.sys.layout();

    drag.move(230, 30);
    drag.move(240, 30);
    drag.release(240, 30);
    CHECK(drag.log == std::vector<std::string>{"item0 end"});
    CHECK_FALSE(drag.events.back().accepted);
    CHECK_FALSE(Dragging::has(*keep, "drag-over"));
    CHECK_FALSE(Dragging::has(*keep, "drop-target"));
}

TEST_CASE("the source removed mid-drag cancels the drag", "[drag]") {
    Dragging drag;
    drag.startDrag();
    drag.move(220, 30);
    drag.log.clear();
    drag.list->remove(*drag.item0); // Gone: nothing else holds it
    drag.sys.layout();

    drag.move(230, 30);
    CHECK_FALSE(drag.window->dragAndDrop().active());
    CHECK(drag.log == std::vector<std::string>{"warm exit"});
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
    drag.release(230, 30);
    CHECK(drag.log == std::vector<std::string>{"warm exit"});
}

TEST_CASE("targets under a modal popup aren't reachable", "[drag][modal]") {
    Dragging drag;
    drag.startDrag();
    drag.window->overlay().open<Dialog>("Modal");
    drag.sys.layout();
    REQUIRE(drag.window->overlay().modal());
    drag.log.clear();

    drag.move(220, 30);
    CHECK(drag.log.empty());
    CHECK(drag.sys.cursor == Cursor::NotAllowed);
    drag.release(220, 30);
    CHECK(drag.log == std::vector<std::string>{"item0 end"});
}

TEST_CASE("hover doesn't change under a drag", "[drag]") {
    Dragging drag;
    int coldEntered = 0;
    int coldMoved   = 0;
    drag.cold->onMouseEnter([&] { ++coldEntered; }).onMouseMove([&] { ++coldMoved; });
    drag.move(50, 20);
    CHECK(drag.item0->mouseOver());
    drag.startDrag();

    drag.move(450, 50);
    drag.move(460, 50);
    CHECK_FALSE(drag.cold->mouseOver());
    CHECK(coldEntered == 0);
    CHECK(coldMoved == 0);
    CHECK(drag.item0->mouseOver());

    // Once it ends, the next move hovers again
    drag.release(460, 50);
    drag.move(461, 50);
    CHECK(drag.cold->mouseOver());
    CHECK_FALSE(drag.item0->mouseOver());
    CHECK(coldEntered == 1);
}

namespace {
    /**
     * The drag previews in the window's overlay, open or leaving
     */
    std::size_t previews(const TestWindow &window) {
        return static_cast<std::size_t>(std::ranges::count_if(window.overlay().allPopups(), [](const auto &popup) {
            return dynamic_cast<const DragPreview *>(popup.get()) != nullptr;
        }));
    }

    /**
     * Where the popup is, in window coordinates
     */
    std::pair<float, float> placed(const TestWindow &window, const Popup &popup) {
        int x = 0;
        int y = 0;
        window.overlay().localToGlobal(x, y);
        return {static_cast<float>(x + popup.x()), static_cast<float>(y + popup.y())};
    }
}

TEST_CASE("the preview follows the pointer and closes at the end", "[drag]") {
    Dragging drag;
    CHECK(drag.window->dragPreview() == nullptr);
    drag.startDrag();
    drag.sys.layout();

    const DragPreview *preview = drag.window->dragPreview();
    REQUIRE(preview != nullptr);
    CHECK(preview->isOpen());
    CHECK(previews(*drag.window) == 1);
    CHECK_FALSE(preview->mouseEnabled());
    CHECK_FALSE(preview->mouseChildren());
    // The payload's label, beside the pointer
    REQUIRE(preview->label() != nullptr);
    CHECK(preview->label()->text() == "item0");
    CHECK(preview->content() == preview->label());
    CHECK(placed(*drag.window, *preview) == std::pair{60.0f + DragPreview::pointerOffset, 20.0f + DragPreview::pointerOffset});

    drag.move(300, 200);
    drag.sys.layout();
    CHECK(drag.window->dragPreview() == preview);
    CHECK(placed(*drag.window, *preview) == std::pair{300.0f + DragPreview::pointerOffset, 200.0f + DragPreview::pointerOffset});

    drag.release(300, 200);
    drag.sys.layout();
    CHECK(drag.window->dragPreview() == nullptr);
    CHECK(previews(*drag.window) == 0);

    // A cancelled drag closes it too
    drag.startDrag();
    drag.sys.layout();
    CHECK(previews(*drag.window) == 1);
    drag.window->cancelDrag();
    drag.sys.layout();
    CHECK(drag.window->dragPreview() == nullptr);
    CHECK(previews(*drag.window) == 0);
}

TEST_CASE("the preview shows the payload's own div when given", "[drag]") {
    Dragging drag;
    drag.previewDiv = std::make_shared<Div>();
    drag.previewDiv->size(30, 20);
    drag.startDrag();
    drag.sys.layout();

    const DragPreview *preview = drag.window->dragPreview();
    REQUIRE(preview != nullptr);
    CHECK(preview->label() == nullptr);
    CHECK(preview->content() == drag.previewDiv.get());
    CHECK(drag.previewDiv->parent() == preview);
    CHECK(preview->children().size() == 1);

    drag.release(60, 20);
    drag.sys.layout();
    CHECK(previews(*drag.window) == 0);
}

TEST_CASE("a pen drags like a mouse", "[drag]") {
    Dragging drag;
    const auto pen = [&drag](float x, float y, std::optional<bool> down) {
        MouseEvent event{.x = x, .y = y};
        event.source = InputMode::Pen;
        if (down) {
            event.button = MouseButton::LEFT;
            event.down   = *down;
            drag.window->handleMouseButtonChange(event);
        } else {
            drag.window->handleMouseMove(event, false);
        }
    };
    pen(50, 20, true);
    pen(53, 20, std::nullopt); // Not past the threshold
    CHECK_FALSE(drag.window->dragAndDrop().active());
    pen(60, 20, std::nullopt);
    REQUIRE(drag.window->dragAndDrop().active());
    CHECK(drag.window->dragAndDrop().inputMode() == InputMode::Pen);
    drag.sys.layout();
    REQUIRE(drag.window->dragPreview() != nullptr);
    CHECK(placed(*drag.window, *drag.window->dragPreview())
          == std::pair{60.0f + DragPreview::pointerOffset, 20.0f + DragPreview::pointerOffset});

    pen(220, 30, std::nullopt);
    pen(220, 30, false);
    CHECK(drag.log == std::vector<std::string>{
        "item0 start", "warm enter", "warm move", "warm move", "warm drop", "item0 end accepted"
    });
    CHECK(drag.events.back().source == InputMode::Pen);
    CHECK(drag.clicks == 0);
}

namespace {
    /**
     * A source row, 300 x 40, holding a Range on its right half: its left half is plain
     */
    struct ControlInSource {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            sys{window, 800, 600};
        Div                        &row{window->appContainer().add<Div>()};
        Div                        &plain{row.add<Div>().width(150).height(40)};
        Range<float>               &range{row.add<Range<float>>(0.0f, 1.0f, 0.5f, nullptr).width(150)};
        int                         sourceCalls{0};
        int                         starts{0};

        ControlInSource() {
            row.direction(Direction::Row).width(300).height(40).alignItems(Align::Center);
            row.dragSource([this](const MouseEvent &) -> std::optional<DragPayload> {
                ++sourceCalls;
                return DragPayload{.type = "test/row", .label = "row"};
            });
            row.onDragStart([this] { ++starts; });
            sys.layout();
        }

        /**
         * The range's center, in window coordinates
         */
        [[nodiscard]] std::pair<float, float> rangeCenter() const {
            int x = 0;
            int y = 0;
            range.localToGlobal(x, y, range.getWidth() / 2, range.getHeight() / 2);
            return {static_cast<float>(x), static_cast<float>(y)};
        }
    };
}

TEST_CASE("a control inside a source keeps its press: no drag starts", "[drag]") {
    ControlInSource fixture;
    const auto [x, y] = fixture.rangeCenter();
    fixture.window->handleMouseButtonChange({.x = x, .y = y, .button = MouseButton::LEFT, .down = true});
    CHECK(fixture.window->dragAndDrop().state() == DragAndDrop::State::Idle);
    fixture.window->handleMouseMove({.x = x + 10, .y = y}, false);
    const float before = fixture.range.value();
    fixture.window->handleMouseMove({.x = x + 30, .y = y}, false);
    CHECK_FALSE(fixture.window->dragAndDrop().active());
    CHECK(fixture.sourceCalls == 0);
    CHECK(fixture.starts == 0);
    CHECK_FALSE(fixture.row.classNames().contains("dragging"));
    CHECK(fixture.range.value() > before); // The range followed the pointer
    fixture.window->handleMouseButtonChange({.x = x + 30, .y = y, .button = MouseButton::LEFT, .down = false});

    // A press on the row's plain part still drags
    fixture.window->handleMouseButtonChange({.x = 20, .y = 20, .button = MouseButton::LEFT, .down = true});
    fixture.window->handleMouseMove({.x = 30, .y = 20}, false);
    CHECK(fixture.window->dragAndDrop().active());
    CHECK(fixture.starts == 1);
    CHECK(fixture.row.classNames().contains("dragging"));
    fixture.window->handleMouseButtonChange({.x = 30, .y = 20, .button = MouseButton::LEFT, .down = false});
    CHECK_FALSE(fixture.window->dragAndDrop().active());
}

TEST_CASE("another button's press during a drag cancels it and goes nowhere", "[drag]") {
    Dragging drag;
    int contextRequests = 0;
    std::vector<MouseButton> buttons{};
    drag.item0->onContextMenuRequest([&contextRequests] { ++contextRequests; });
    drag.warm->onContextMenuRequest([&contextRequests] { ++contextRequests; });
    drag.warm->onMouseButtonChange([&buttons](const MouseEvent &event) { buttons.push_back(event.button); });

    for (const MouseButton other: {MouseButton::RIGHT, MouseButton::MIDDLE}) {
        drag.log.clear();
        drag.startDrag();
        drag.move(220, 30);
        drag.window->handleMouseButtonChange({.x = 220, .y = 30, .button = other, .down = true});
        CHECK_FALSE(drag.window->dragAndDrop().active());
        CHECK(drag.log == std::vector<std::string>{"item0 start", "warm enter", "warm move", "warm exit", "item0 end"});
        drag.window->handleMouseButtonChange({.x = 220, .y = 30, .button = other, .down = false});
        drag.release(220, 30); // The left button's release, after: no drop, no click
        CHECK(drag.log.size() == 5);
        CHECK(contextRequests == 0);
        CHECK(buttons.empty());
        CHECK(drag.clicks == 0);
    }
}

// region Divs that ignore the mouse or are leaving

namespace {
    /**
     * Drags in the `Dragging` window with the mouse, or with a finger held until it drags
     */
    struct Hand {
        Dragging                 &drag;
        bool                      finger;
        std::chrono::milliseconds time{1000};

        /**
         * Presses there and drags: past the threshold, or by a long press
         * @return whether a drag started
         */
        bool start(float x = 50, float y = 20) {
            if (finger) {
                drag.window->handleTouchPress(x, y, time);
                time += 500ms;
                drag.window->updateGestures(time);
            } else {
                drag.press(x, y);
                drag.move(x + 10, y);
            }
            return drag.window->dragAndDrop().active();
        }

        void move(float x, float y) {
            time += 20ms;
            if (finger) {
                drag.window->handleTouchMove(x, y, time);
            } else {
                drag.move(x, y);
            }
        }

        void release(float x, float y) {
            time += 20ms;
            if (finger) {
                drag.window->handleTouchRelease(x, y, time);
            } else {
                drag.release(x, y);
            }
        }
    };

    /**
     * Makes the div leave, fading out: it is still in the window
     */
    void leave(Dragging &drag, Div &div) {
        drag.window->reducedMotion(false);
        drag.sys.layout(); // The first touch changed the density: nothing transitions until that is styled
        div.transition(Property::opacity, Timing{10s}).opacity(0);
        div.exit("leaving", nullptr);
        REQUIRE(div.exiting());
    }

    using Log = std::vector<std::string>;
}

TEST_CASE("a source that ignores the mouse or is leaving doesn't drag", "[drag][mouse]") {
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};

    SECTION("the source ignores the mouse") {
        drag.item0->mouseEnabled(false);
        CHECK_FALSE(hand.start());
        CHECK(drag.sourceCalls == 0);
        CHECK(drag.log.empty());
    }

    SECTION("a source around it drags instead") {
        drag.item0->mouseEnabled(false);
        drag.list->dragSource(drag.item1->dragSource());
        CHECK(hand.start());
        CHECK(drag.window->dragAndDrop().source().get() == drag.list);
    }

    SECTION("its container ignores the mouse, not its children") {
        drag.list->mouseEnabled(false);
        CHECK(hand.start());
        CHECK(drag.log == Log{"item0 start"});
    }

    SECTION("its container's children ignore the mouse") {
        drag.list->mouseChildren(false);
        CHECK_FALSE(hand.start());
        CHECK(drag.sourceCalls == 0);
    }

    SECTION("the source is leaving") {
        leave(drag, *drag.item0);
        CHECK_FALSE(hand.start());
        CHECK(drag.sourceCalls == 0);
    }

    SECTION("its container is leaving") {
        leave(drag, *drag.list);
        CHECK_FALSE(hand.start());
        CHECK(drag.sourceCalls == 0);
    }
}

TEST_CASE("a source that ignores the mouse or leaves after the press doesn't drag", "[drag][mouse]") {
    Dragging drag;
    drag.press(50, 20);
    REQUIRE(drag.window->dragAndDrop().state() == DragAndDrop::State::Armed);

    SECTION("it ignores the mouse") {
        drag.item0->mouseEnabled(false);
    }

    SECTION("its container's children ignore the mouse") {
        drag.list->mouseChildren(false);
    }

    SECTION("it is leaving") {
        leave(drag, *drag.item0);
    }

    SECTION("its container is leaving") {
        leave(drag, *drag.list);
    }

    drag.move(60, 20);
    CHECK(drag.window->dragAndDrop().state() == DragAndDrop::State::Idle);
    CHECK(drag.sourceCalls == 0);
    CHECK(drag.log.empty());
}

TEST_CASE("a target that ignores the mouse or is leaving takes no drop", "[drag][mouse]") {
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};
    // `inner`, in `warm`, takes the payload too
    drag.inner->dropTarget(drag.warm->dropTarget());

    // Which of the two shows it takes the drop, then what a drop on `inner`, then beside it, tells
    const auto check = [&](const bool warm, const bool inner) {
        REQUIRE(hand.start());
        CHECK(Dragging::has(*drag.warm, "drop-target") == warm);
        CHECK(Dragging::has(*drag.inner, "drop-target") == inner);
        drag.log.clear();
        hand.move(270, 70);
        CHECK(Dragging::has(*drag.inner, "drag-over") == inner);
        CHECK(Dragging::has(*drag.warm, "drag-over") == (warm && !inner));
        CHECK((drag.sys.cursor == Cursor::Move) == (warm || inner));
        hand.release(270, 70);
        const std::string over = inner ? "inner" : "warm";
        CHECK(drag.log == (warm || inner
            ? Log{over + " enter", over + " move", over + " move", over + " drop", "item0 end accepted"}
            : Log{"item0 end"}));

        REQUIRE(hand.start());
        drag.log.clear();
        hand.move(220, 30);
        CHECK(Dragging::has(*drag.warm, "drag-over") == warm);
        hand.release(220, 30);
        CHECK(drag.log == (warm ? Log{"warm enter", "warm move", "warm move", "warm drop", "item0 end accepted"} : Log{"item0 end"}));
    };

    SECTION("both take it") {
        check(true, true);
    }

    SECTION("the outer one ignores the mouse, not its children") {
        drag.warm->mouseEnabled(false);
        check(false, true);
    }

    SECTION("the inner one ignores the mouse") {
        drag.inner->mouseEnabled(false);
        check(true, false);
    }

    SECTION("the outer one's children ignore the mouse") {
        drag.warm->mouseChildren(false);
        check(true, false);
    }

    SECTION("the inner one is leaving") {
        leave(drag, *drag.inner);
        check(true, false);
    }

    SECTION("the outer one is leaving, with what is inside it") {
        leave(drag, *drag.warm);
        check(false, false);
    }
}

TEST_CASE("a div in front of a target blocks it only while it takes the mouse", "[drag][mouse]") {
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};
    auto &cover = Dragging::box(drag.window->appContainer(), 200, 0, 100, 100);
    auto &part  = Dragging::box(cover, 0, 0, 40, 40);
    drag.sys.layout();
    bool reached     = true;  // Beside the part
    bool reachedPart = false; // Under it

    SECTION("it takes the mouse") {
        reached = false;
    }

    SECTION("it ignores the mouse, its child doesn't") {
        cover.mouseEnabled(false);
    }

    SECTION("it and its child ignore the mouse") {
        cover.mouseEnabled(false);
        part.mouseEnabled(false);
        reachedPart = true;
    }

    SECTION("it ignores the mouse, and so do its children") {
        cover.mouseEnabled(false).mouseChildren(false);
        reachedPart = true;
    }

    SECTION("it is leaving") {
        leave(drag, cover);
        reachedPart = true;
    }

    REQUIRE(hand.start());
    hand.move(280, 20);
    CHECK(Dragging::has(*drag.warm, "drag-over") == reached);
    hand.move(220, 20);
    CHECK(Dragging::has(*drag.warm, "drag-over") == reachedPart);
    drag.log.clear();
    hand.release(280, 20);
    CHECK(drag.log.back() == (reached ? "item0 end accepted" : "item0 end"));
}

TEST_CASE("a target that ignores the mouse or leaves mid-drag loses the drag", "[drag][mouse]") {
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};
    REQUIRE(hand.start());
    hand.move(220, 30);
    REQUIRE(Dragging::has(*drag.warm, "drag-over"));
    REQUIRE(Dragging::has(*drag.warm, "drop-target"));
    drag.log.clear();

    SECTION("it ignores the mouse, then takes it again") {
        drag.warm->mouseEnabled(false);
        hand.move(222, 30);
        CHECK(drag.log == Log{"warm exit"});
        CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
        CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
        CHECK(drag.sys.cursor == Cursor::NotAllowed);

        drag.warm->mouseEnabled(true);
        hand.move(224, 30);
        CHECK(Dragging::has(*drag.warm, "drag-over"));
        CHECK(Dragging::has(*drag.warm, "drop-target"));
        hand.release(224, 30);
        CHECK(drag.log.back() == "item0 end accepted");
    }

    SECTION("it leaves") {
        leave(drag, *drag.warm);
        hand.move(222, 30);
        CHECK(drag.log == Log{"warm exit"});
        CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
        CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
        hand.release(222, 30);
        CHECK(drag.log == Log{"warm exit", "item0 end"});
    }

    SECTION("it leaves, and the drop comes without a move") {
        leave(drag, *drag.warm);
        hand.release(220, 30);
        CHECK(drag.log == Log{"warm exit", "item0 end"});
    }

    SECTION("it leaves as the release's move reaches it") {
        const ScopedSlot leaving{drag.warm->dragMoved.subscribe([&] {
            if (!drag.warm->exiting()) {
                leave(drag, *drag.warm);
            }
        })};
        hand.release(220, 30);
        CHECK(drag.log == Log{"warm move", "warm exit", "item0 end"});
    }

    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
    CHECK_FALSE(drag.window->dragAndDrop().active());
}

TEST_CASE("a source that leaves mid-drag cancels the drag", "[drag][mouse]") {
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};
    REQUIRE(hand.start());
    hand.move(220, 30);
    drag.log.clear();

    SECTION("it leaves") {
        leave(drag, *drag.item0);
        hand.move(222, 30);
        CHECK_FALSE(drag.window->dragAndDrop().active());
        CHECK(drag.log == Log{"warm exit", "item0 end"});
        hand.release(222, 30);
    }

    SECTION("its container leaves, and the drop comes without a move") {
        leave(drag, *drag.list);
        hand.release(220, 30);
    }

    CHECK(drag.log == Log{"warm exit", "item0 end"});
    CHECK_FALSE(Dragging::has(*drag.item0, "dragging"));
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));
    CHECK_FALSE(Dragging::has(*drag.warm, "drop-target"));
    CHECK(drag.clicks == 0);
}

TEST_CASE("a source that ignores the mouse mid-drag goes on dragging", "[drag][mouse]") {
    // The window has the pointer by then: a source may let it through to the targets under it
    Dragging   drag;
    const bool finger = GENERATE(false, true);
    CAPTURE(finger);
    Hand hand{drag, finger};
    REQUIRE(hand.start());
    drag.item0->mouseEnabled(false);
    hand.move(220, 30);
    hand.release(220, 30);
    CHECK(drag.log == Log{"item0 start", "warm enter", "warm move", "warm move", "warm drop", "item0 end accepted"});
}

// endregion

// region Several devices at once

namespace {
    /**
     * The mouse, a pen and a finger in the `Dragging` window, each telling its input mode first as the backends do.
     * Counts what the divs get beside the drag's signals.
     */
    struct Devices {
        Dragging                  drag{};
        std::chrono::milliseconds time{1000};
        int                       presses{0};
        int                       clicks{0};
        int                       contextRequests{0};

        Devices() {
            for (Div *div: {drag.item0, drag.item1, drag.warm, drag.cold}) {
                div->onMousePress([this] { ++presses; })
                    .onClick([this] { ++clicks; })
                    .onContextMenuRequest([this] { ++contextRequests; });
            }
        }

        void button(InputMode device, float x, float y, MouseButton button, bool down) {
            drag.window->handleInputModeChange(device);
            drag.window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = down, .source = device});
        }

        void press(InputMode device, float x, float y, MouseButton which = MouseButton::LEFT) {
            time += 20ms;
            if (device == InputMode::Touch) {
                drag.window->handleTouchPress(x, y, time);
            } else {
                button(device, x, y, which, true);
            }
        }

        void move(InputMode device, float x, float y) {
            time += 20ms;
            if (device == InputMode::Touch) {
                drag.window->handleTouchMove(x, y, time);
            } else {
                drag.window->handleInputModeChange(device);
                drag.window->handleMouseMove({.x = x, .y = y, .source = device}, false);
            }
        }

        void release(InputMode device, float x, float y, MouseButton which = MouseButton::LEFT) {
            time += 20ms;
            if (device == InputMode::Touch) {
                drag.window->handleTouchRelease(x, y, time);
            } else {
                button(device, x, y, which, false);
            }
        }

        /**
         * Holds what is down long enough for a finger's long press
         */
        void hold() {
            time += 600ms;
            drag.window->updateGestures(time);
        }

        /**
         * Drags from there, past the threshold or by a long press, over the warm target
         */
        void dragOverWarm(InputMode device, float x = 50, float y = 20) {
            press(device, x, y);
            if (device == InputMode::Touch) {
                hold();
            }
            move(device, x + 10, y);
            REQUIRE(active(device));
            move(device, 220, 30);
            REQUIRE(Dragging::has(*drag.warm, "drag-over"));
            forget();
        }

        /**
         * Forgets what was logged and counted
         */
        void forget() {
            drag.log.clear();
            presses = clicks = contextRequests = 0;
        }

        [[nodiscard]] bool active() const {
            return drag.window->dragAndDrop().active();
        }

        [[nodiscard]] bool active(InputMode device) const {
            return active() && drag.window->dragAndDrop().inputMode() == device;
        }

        /**
         * Whether the divs got no press, click or context menu request
         */
        [[nodiscard]] bool untouched() const {
            return presses == 0 && clicks == 0 && contextRequests == 0;
        }

        /**
         * Whether that device, with nothing held, clicks and drags as ever
         */
        void checkOrdinary(InputMode device) {
            CAPTURE(device);
            time += 1s; // Not a double tap
            forget();
            press(device, 50, 60);
            release(device, 50, 60);
            CHECK(clicks == 1);
            CHECK(drag.log.empty());
            time += 1s;
            dragOverWarm(device);
            release(device, 220, 30);
            CHECK(drag.log == Log{"warm move", "warm drop", "item0 end accepted"});
            CHECK_FALSE(active());
            CHECK(clicks == 0);
        }
    };

    struct Pair {
        InputMode holder;
        InputMode other;
    };
}

TEST_CASE("another device's moves leave a drag alone", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Touch, InputMode::Pointer}, Pair{InputMode::Touch, InputMode::Pen},
        Pair{InputMode::Pointer, InputMode::Pen}, Pair{InputMode::Pen, InputMode::Pointer}
    );
    CAPTURE(holder, other);
    Devices devices;
    auto   &drag = devices.drag;
    devices.dragOverWarm(holder);

    devices.move(other, 450, 50);
    devices.move(other, 460, 50);
    CHECK(devices.active(holder));
    CHECK(drag.log.empty());
    CHECK(drag.window->dragAndDrop().windowX() == 220.0f);
    CHECK(Dragging::has(*drag.warm, "drag-over"));
    CHECK_FALSE(drag.cold->mouseOver());
    CHECK(drag.sys.cursor == Cursor::Move);

    devices.release(holder, 220, 30);
    CHECK(drag.log == Log{"warm move", "warm drop", "item0 end accepted"});
    CHECK(devices.untouched());

    // Once it ends, they hover again
    devices.move(other, 461, 50);
    CHECK(drag.cold->mouseOver());
    devices.checkOrdinary(holder);
    devices.checkOrdinary(other);
}

TEST_CASE("another device's press cancels a drag and goes nowhere", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Touch, InputMode::Pointer}, Pair{InputMode::Touch, InputMode::Pen},
        Pair{InputMode::Pointer, InputMode::Touch}, Pair{InputMode::Pen, InputMode::Touch},
        Pair{InputMode::Pointer, InputMode::Pen}, Pair{InputMode::Pen, InputMode::Pointer}
    );
    const auto button    = GENERATE(MouseButton::LEFT, MouseButton::RIGHT);
    const bool onRelease = GENERATE(false, true);
    CAPTURE(holder, other, button, onRelease);
    Devices devices;
    auto   &drag = devices.drag;
    drag.window->contextMenuOnRelease(onRelease);
    devices.dragOverWarm(holder);

    devices.press(other, 220, 30, button);
    CHECK_FALSE(devices.active());
    CHECK(drag.window->dragAndDrop().state() == DragAndDrop::State::Idle);
    CHECK(drag.log == Log{"warm exit", "item0 end"});
    CHECK_FALSE(Dragging::has(*drag.warm, "drag-over"));

    SECTION("the press is released first") {
        devices.release(other, 220, 30, button);
        devices.move(holder, 230, 30);
        devices.release(holder, 230, 30);
    }

    SECTION("the drag's device is released first") {
        devices.move(holder, 230, 30);
        devices.release(holder, 230, 30);
        devices.release(other, 220, 30, button);
    }

    SECTION("the press is held, then released") {
        devices.hold();
        devices.move(other, 250, 30);
        devices.release(other, 250, 30, button);
        devices.release(holder, 220, 30);
    }

    SECTION("back over the source") {
        devices.move(holder, 50, 20);
        devices.release(holder, 50, 20);
        devices.release(other, 50, 20, button);
    }

    CHECK_FALSE(devices.active());
    CHECK(drag.log == Log{"warm exit", "item0 end"});
    CHECK(devices.untouched());
    devices.checkOrdinary(other);
    devices.checkOrdinary(holder);
}

TEST_CASE("a finger cancelled after another device's press cancelled its drag does nothing more", "[drag][devices]") {
    const auto other = GENERATE(InputMode::Pointer, InputMode::Pen);
    CAPTURE(other);
    Devices devices;
    devices.dragOverWarm(InputMode::Touch);
    devices.press(other, 220, 30);
    devices.drag.window->handleTouchCancel(devices.time);
    devices.release(other, 220, 30);
    CHECK(devices.drag.log == Log{"warm exit", "item0 end"});
    CHECK(devices.untouched());
    devices.checkOrdinary(other);
    devices.checkOrdinary(InputMode::Touch);
}

TEST_CASE("a finger whose drag was cancelled leaves the next device's drag alone", "[drag][devices]") {
    const auto other = GENERATE(InputMode::Pointer, InputMode::Pen);
    CAPTURE(other);
    Devices devices;
    auto   &drag = devices.drag;
    devices.dragOverWarm(InputMode::Touch);
    devices.press(other, 50, 60);
    devices.release(other, 50, 60);
    CHECK(devices.untouched());

    // The finger is still down
    devices.dragOverWarm(other, 50, 60);
    CHECK(drag.window->dragAndDrop().source().get() == drag.item1);
    SECTION("it moves and lifts") {
        devices.move(InputMode::Touch, 450, 50);
        devices.release(InputMode::Touch, 450, 50);
    }
    SECTION("it is cancelled") {
        drag.window->handleTouchCancel(devices.time);
    }
    CHECK(devices.active(other));
    CHECK(drag.log.empty());
    devices.release(other, 220, 30);
    CHECK(drag.log == Log{"warm move", "warm drop", "item1 end accepted"});
    CHECK(devices.clicks == 0);
}

TEST_CASE("each device's swallowed press waits for its own release", "[drag][devices]") {
    Devices devices;
    auto   &drag = devices.drag;

    SECTION("a tap while the mouse holds the press that cancelled the finger's drag") {
        devices.dragOverWarm(InputMode::Touch);
        devices.press(InputMode::Pointer, 220, 30);
        devices.release(InputMode::Touch, 220, 30);
        devices.time += 1s;
        devices.press(InputMode::Touch, 50, 60);
        devices.release(InputMode::Touch, 50, 60);
        CHECK(devices.clicks == 1);
        devices.release(InputMode::Pointer, 220, 30);
        CHECK(devices.clicks == 1);
    }

    SECTION("the pen that cancelled the mouse's drag drags, the mouse's button still held") {
        devices.dragOverWarm(InputMode::Pointer);
        devices.press(InputMode::Pen, 50, 60);
        devices.release(InputMode::Pen, 50, 60);
        devices.dragOverWarm(InputMode::Pen, 50, 60);
        SECTION("released during the drag") {
            devices.release(InputMode::Pointer, 220, 30);
            CHECK(devices.active(InputMode::Pen));
            CHECK(drag.log.empty());
            devices.release(InputMode::Pen, 220, 30);
        }
        SECTION("released after it") {
            devices.release(InputMode::Pen, 220, 30);
            devices.release(InputMode::Pointer, 220, 30);
        }
        CHECK(drag.log == Log{"warm move", "warm drop", "item1 end accepted"});
        CHECK(devices.clicks == 0);
    }

    CHECK_FALSE(devices.active());
    devices.checkOrdinary(InputMode::Pointer);
    devices.checkOrdinary(InputMode::Pen);
}

TEST_CASE("only the device that armed a drag starts it", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Pointer, InputMode::Pen}, Pair{InputMode::Pen, InputMode::Pointer},
        Pair{InputMode::Pointer, InputMode::Touch}, Pair{InputMode::Pen, InputMode::Touch}
    );
    CAPTURE(holder, other);
    Devices devices;
    auto   &drag = devices.drag;
    devices.press(holder, 50, 20);
    REQUIRE(drag.window->dragAndDrop().state() == DragAndDrop::State::Armed);
    devices.forget();

    SECTION("another device's move doesn't") {
        if (other == InputMode::Touch) {
            devices.press(other, 450, 50);
        }
        devices.move(other, 452, 50);
        CHECK(drag.window->dragAndDrop().state() == DragAndDrop::State::Armed);
        devices.move(holder, 60, 20);
        CHECK(devices.active(holder));
        CHECK(drag.log == Log{"item0 start"});
        devices.release(holder, 60, 20);
        devices.release(other, 452, 50);
        CHECK(devices.untouched());
    }

    SECTION("another device's press disarms it, and is an ordinary one") {
        devices.press(other, 450, 50);
        devices.release(other, 450, 50);
        CHECK(devices.clicks == 1);
        CHECK(drag.window->dragAndDrop().state() == DragAndDrop::State::Idle);
        devices.move(holder, 60, 20);
        devices.release(holder, 60, 20);
        CHECK(drag.log.empty());
    }

    SECTION("another device's drag takes over") {
        devices.dragOverWarm(other, 50, 60);
        CHECK(drag.window->dragAndDrop().source().get() == drag.item1);
        devices.move(holder, 450, 50);
        devices.release(holder, 50, 20); // Where it pressed: no click
        CHECK(devices.active(other));
        CHECK(drag.log.empty());
        devices.release(other, 220, 30);
        CHECK(drag.log == Log{"warm move", "warm drop", "item1 end accepted"});
        CHECK(devices.untouched());
    }

    CHECK_FALSE(devices.active());
    devices.checkOrdinary(holder);
    devices.checkOrdinary(other);
}

TEST_CASE("a button held since before a finger's drag asks for no context menu", "[drag][devices]") {
    Devices devices;
    devices.drag.window->contextMenuOnRelease(true);
    devices.press(InputMode::Pointer, 220, 30, MouseButton::RIGHT);
    devices.dragOverWarm(InputMode::Touch);
    devices.release(InputMode::Pointer, 220, 30, MouseButton::RIGHT);
    CHECK(devices.active(InputMode::Touch));
    CHECK(devices.untouched());
    devices.release(InputMode::Touch, 220, 30);
    CHECK(devices.drag.log == Log{"warm move", "warm drop", "item0 end accepted"});
}

TEST_CASE("a finger down before another device's drag does nothing until it lifts", "[drag][devices]") {
    const auto holder  = GENERATE(InputMode::Pointer, InputMode::Pen);
    const bool pressed = GENERATE(false, true); // Whether the finger already pressed something, or only landed
    CAPTURE(holder, pressed);
    Devices devices;
    auto   &drag = devices.drag;
    devices.press(InputMode::Touch, 450, 50);
    if (pressed) {
        devices.move(InputMode::Touch, 470, 50);
    }
    devices.move(holder, 50, 20);
    devices.dragOverWarm(holder);
    const bool hovered = drag.item0->mouseOver();

    SECTION("it moves") {
        devices.move(InputMode::Touch, 450, 80);
        CHECK(devices.active(holder));
        devices.release(InputMode::Touch, 450, 80);
    }
    SECTION("it is held") {
        devices.hold();
        CHECK(devices.active(holder));
        devices.release(InputMode::Touch, 450, 50);
    }
    SECTION("it lifts") {
        devices.release(InputMode::Touch, 450, 50);
    }
    CHECK(devices.active(holder));
    CHECK(drag.log.empty());
    CHECK(drag.item0->mouseOver() == hovered);

    devices.release(holder, 220, 30);
    CHECK(drag.log == Log{"warm move", "warm drop", "item0 end accepted"});
    CHECK(devices.untouched());
    devices.checkOrdinary(InputMode::Touch);
    devices.checkOrdinary(holder);
}

TEST_CASE("ending another device's press leaves the drag source pressed", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Pointer, InputMode::Touch}, Pair{InputMode::Pointer, InputMode::Pen},
        Pair{InputMode::Pen, InputMode::Pointer}
    );
    CAPTURE(holder, other);
    Devices devices;
    auto   &drag = devices.drag;
    std::vector<InputMode> releases, outside, otherReleases;
    drag.item0->onMouseRelease([&](const MouseEvent &e) { releases.push_back(e.source); })
        .onMouseReleaseOutside([&](const MouseEvent &e) { outside.push_back(e.source); });
    drag.cold->onMouseRelease([&](const MouseEvent &e) { otherReleases.push_back(e.source); });

    devices.press(other, 450, 50);
    if (other == InputMode::Touch) {
        devices.move(other, 470, 50); // Past touchSlop, so starting the drag aborts a press
    }
    REQUIRE(drag.cold->pressed());
    devices.dragOverWarm(holder);
    if (other == InputMode::Touch) {
        CHECK(otherReleases == std::vector{other});
    } else {
        CHECK(otherReleases.empty());
    }
    devices.release(other, 470, 50);
    CHECK(devices.active(holder));
    CHECK(otherReleases == std::vector{other});
    CHECK_FALSE(drag.cold->pressed());
    CHECK(drag.item0->pressed());
    CHECK(releases.empty());
    CHECK(outside.empty());

    devices.release(holder, 220, 30);
    CHECK_FALSE(devices.active());
    CHECK_FALSE(drag.item0->pressed());
    CHECK(releases == std::vector{holder});
    CHECK(outside == std::vector{holder});
    CHECK(otherReleases == std::vector{other});
}

TEST_CASE("releasing the mouse over a pen or finger's press leaves it alone", "[drag][devices]") {
    const auto holder = GENERATE(InputMode::Pen, InputMode::Touch);
    CAPTURE(holder);
    Devices devices;
    auto   &drag = devices.drag;
    std::vector<InputMode> releases;
    drag.cold->onMouseRelease([&](const MouseEvent &e) { releases.push_back(e.source); });

    devices.press(holder, 450, 50);
    if (holder == InputMode::Touch) {
        devices.move(holder, 470, 50);
    }
    REQUIRE(drag.cold->pressed());
    devices.press(InputMode::Pointer, 220, 30);
    devices.release(InputMode::Pointer, 470, 50);
    CHECK(drag.cold->pressed());
    CHECK(releases.empty());
    CHECK(devices.clicks == 0);

    devices.release(holder, 470, 50);
    CHECK_FALSE(drag.cold->pressed());
    CHECK(releases == std::vector{holder});
    CHECK(devices.clicks == 1);
}

TEST_CASE("buttons follow their device and density waits for the last release", "[drag][devices]") {
    Devices     devices;
    auto       &drag    = devices.drag;
    const auto &manager = drag.window->styleManager();
    drag.window->handleInputModeChange(InputMode::Touch);
    drag.sys.layout();
    REQUIRE(manager->density() == Density::Touch);

    std::vector<unsigned> moves;
    std::vector<InputMode> releases;
    drag.cold->onMouseMove([&](const MouseEvent &e) { moves.push_back(e.buttons); });
    drag.cold->onMouseRelease([&](const MouseEvent &e) {
        releases.push_back(e.source);
        CHECK(e.buttons == 0);
        CHECK(e.clickCount == 1);
    });
    devices.press(InputMode::Pen, 450, 50);
    devices.press(InputMode::Pointer, 450, 50);
    devices.release(InputMode::Pointer, 450, 50);
    CHECK(drag.cold->pressed());
    CHECK(releases == std::vector{InputMode::Pointer});
    devices.move(InputMode::Pointer, 450, 50);
    devices.move(InputMode::Pen, 450, 50);
    CHECK(moves == std::vector<unsigned>{0, static_cast<unsigned>(MouseButton::LEFT)});
    drag.sys.layout();
    CHECK(manager->density() == Density::Touch);

    devices.release(InputMode::Pen, 450, 50);
    CHECK_FALSE(drag.cold->pressed());
    CHECK(releases == std::vector{InputMode::Pointer, InputMode::Pen});
    drag.sys.layout();
    CHECK(manager->density() == Density::Pointer);
}

TEST_CASE("an inert container ends the press of the device that held it", "[drag][devices]") {
    Devices devices;
    auto   &drag = devices.drag;
    std::vector<InputMode> releases;
    drag.item0->onMouseRelease([&](const MouseEvent &e) {
        releases.push_back(e.source);
        CHECK(e.button == MouseButton::LEFT);
    });
    devices.press(InputMode::Pen, 50, 20);
    devices.press(InputMode::Pointer, 450, 50, MouseButton::RIGHT);
    drag.list->enabled(false);
    drag.sys.layout();
    devices.move(InputMode::Pointer, 460, 50);
    CHECK(releases == std::vector{InputMode::Pen});
    CHECK_FALSE(drag.item0->pressed());
    CHECK(drag.cold->pressed());
    devices.release(InputMode::Pointer, 460, 50, MouseButton::RIGHT);
    devices.release(InputMode::Pen, 50, 20);
    CHECK(releases == std::vector{InputMode::Pen});
}

TEST_CASE("a device releasing over another's drag source doesn't release it", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Pointer, InputMode::Pen}, Pair{InputMode::Pen, InputMode::Pointer}
    );
    CAPTURE(holder, other);
    Devices devices;
    auto   &drag = devices.drag;
    std::vector<InputMode> releases, otherReleases;
    drag.item0->onMouseRelease([&](const MouseEvent &e) { releases.push_back(e.source); });
    drag.cold->onMouseRelease([&](const MouseEvent &e) { otherReleases.push_back(e.source); });

    devices.press(other, 450, 50);
    devices.dragOverWarm(holder);
    devices.release(other, 50, 20);
    CHECK(devices.active(holder));
    CHECK(drag.item0->pressed());
    CHECK(releases.empty());
    CHECK(otherReleases == std::vector{other});

    devices.release(holder, 50, 20);
    CHECK_FALSE(drag.item0->pressed());
    CHECK(releases == std::vector{holder});
    CHECK(otherReleases == std::vector{other});
    CHECK(devices.clicks == 0);
}

TEST_CASE("a press held while another device clicks elsewhere still clicks, once", "[drag][devices]") {
    const auto [holder, other] = GENERATE(
        Pair{InputMode::Pointer, InputMode::Touch}, Pair{InputMode::Pen, InputMode::Touch},
        Pair{InputMode::Pointer, InputMode::Pen}, Pair{InputMode::Pen, InputMode::Pointer}
    );
    const int count = GENERATE(1, 2);
    CAPTURE(holder, other, count);
    Devices devices;
    auto   &drag = devices.drag;
    std::vector<unsigned>  clickCounts;
    std::vector<InputMode> releases;
    int                    doubleClicks = 0;
    drag.item0->onClick([&](const MouseEvent &e) { clickCounts.push_back(e.clickCount); })
        .onDoubleClick([&] { ++doubleClicks; })
        .onMouseRelease([&](const MouseEvent &e) { releases.push_back(e.source); });

    devices.press(holder, 50, 20);
    for (int i = 0; i < count; ++i) {
        devices.press(other, 450, 50);
        devices.release(other, 450, 50);
    }
    CHECK(devices.clicks == count);
    CHECK(drag.item0->pressed());
    CHECK(releases.empty());

    devices.release(holder, 50, 20);
    CHECK(clickCounts == std::vector{1u});
    CHECK(doubleClicks == 0);
    CHECK(releases == std::vector{holder});
    CHECK_FALSE(drag.item0->pressed());
}

TEST_CASE("a press through hit slop still clicks after another device's", "[drag][devices]") {
    Devices devices;
    auto   &drag  = devices.drag;
    auto   &small = Dragging::box(drag.window->appContainer(), 300, 200, 20, 20).hitSlop(10);
    int     clicks = 0;
    small.onClick([&clicks] { ++clicks; });
    drag.sys.layout();

    devices.press(InputMode::Pen, 295, 210); // Beside it, within its slop
    REQUIRE(small.pressed());
    devices.press(InputMode::Pointer, 450, 50);
    devices.release(InputMode::Pointer, 450, 50);
    devices.release(InputMode::Pen, 295, 210);
    CHECK(clicks == 1);
}

TEST_CASE("Control and a click stay the right button of the device that pressed them", "[drag][devices]") {
    Devices devices;
    auto   &drag = devices.drag;
    drag.window->ctrlClickIsRightClick(true);
    std::vector<MouseButton> warm, cold;
    drag.warm->onMouseRelease([&](const MouseEvent &e) { warm.push_back(e.button); CHECK(e.buttons == 0); });
    drag.cold->onMouseRelease([&](const MouseEvent &e) { cold.push_back(e.button); CHECK(e.buttons == 0); });

    devices.press(InputMode::Pen, 450, 50);
    drag.window->handleMouseButtonChange(
        {.x = 220, .y = 30, .button = MouseButton::LEFT, .down = true, .modifiers = {.ctrl = true}}
    );
    devices.release(InputMode::Pen, 450, 50);
    CHECK(cold == std::vector{MouseButton::LEFT});
    CHECK(warm.empty());
    devices.release(InputMode::Pointer, 220, 30);
    CHECK(warm == std::vector{MouseButton::RIGHT});
    CHECK(devices.clicks == 1);
}

TEST_CASE("another device doesn't change the density under a drag", "[drag][devices]") {
    Devices     devices;
    const auto &manager = devices.drag.window->styleManager();
    devices.press(InputMode::Touch, 450, 50);
    devices.release(InputMode::Touch, 450, 50);
    devices.drag.sys.layout();
    REQUIRE(manager->density() == Density::Touch);

    SECTION("the mouse moves under a finger's drag") {
        devices.dragOverWarm(InputMode::Touch);
        devices.move(InputMode::Pointer, 450, 50);
        CHECK(devices.drag.window->inputMode() == InputMode::Pointer);
        devices.drag.sys.layout();
        CHECK(manager->density() == Density::Touch);
        CHECK(devices.active(InputMode::Touch));
        devices.release(InputMode::Touch, 220, 30);
    }

    SECTION("a finger's press ends under the mouse's drag") {
        devices.press(InputMode::Touch, 450, 50);
        devices.move(InputMode::Touch, 470, 50);
        devices.dragOverWarm(InputMode::Pointer);
        devices.release(InputMode::Touch, 470, 50);
        devices.drag.sys.layout();
        CHECK(manager->density() == Density::Touch);
        CHECK(devices.active(InputMode::Pointer));
        devices.release(InputMode::Pointer, 220, 30);
    }

    CHECK(devices.drag.log == Log{"warm move", "warm drop", "item0 end accepted"});
    devices.drag.sys.layout();
    CHECK(manager->density() == Density::Pointer);
    manager->density(Density::Pointer); // The style manager is shared
}

// endregion
