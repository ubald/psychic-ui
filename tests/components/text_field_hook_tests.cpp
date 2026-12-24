// UB-161: what a text field's hooks and handlers do to it (its skin swapped, itself removed, moved or disabled) while
// it handles a key or a press. The old skin is held, so that a field still asking the old view fails on what it answers
// rather than on freed memory.
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "include/core/SkRect.h"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/skins/base/TextAreaSkinBase.hpp>
#include <psychic-ui/skins/base/TextInputSkinBase.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    const std::string words{"one two three four five six seven eight nine ten"};

    /**
     * A field whose hooks run what the test gives them, once, then leave the key or the press to editing
     */
    template<class FieldT>
    struct Hooked : FieldT {
        using FieldT::FieldT;
        std::function<void()> keyHook{};
        std::function<void()> pressHook{};

        [[nodiscard]] bool dragging() const { return this->_onMouseMove.connected(); }

    protected:
        bool fieldKey(Key /*key*/, Mod /*mod*/) override { return run(keyHook); }
        bool fieldPress(const MouseEvent &/*event*/) override { return run(pressHook); }

    private:
        static bool run(std::function<void()> &hook) {
            if (const auto once = std::exchange(hook, {})) {
                once();
            }
            return false;
        }
    };

    /**
     * Records where the window says the caret is
     */
    struct CaretWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        int areas{0};

        void setTextInputArea(int /*x*/, int /*y*/, int /*width*/, int /*height*/, int /*cursor*/) override { ++areas; }
    };

    template<class FieldT, class SkinBase>
    struct Fixture {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        CaretWindow                 systemWindow{window, 800, 600};
        Div                         &group{window->appContainer().add<Div>()};
        Hooked<FieldT>              &field{group.add<Hooked<FieldT>>(words).width(400)};
        std::shared_ptr<Div>        held{group.children().front()}; // Outlives its removal
        std::shared_ptr<Div>        oldSkin{};
        int                         appKeys{0}; // Those that went up to the app

        Fixture() {
            window->appContainer().alignItems(Align::Start).padding(8);
            window->onKeyPress([this] { ++appKeys; });
            layout();
            oldSkin = field.skin();
        }

        void layout() { systemWindow.layout(); }

        [[nodiscard]] Text &view() const { return *field.skin()->textView(); }

        void focus() {
            window->requestFocus(&field, true);
            layout();
        }

        void swapSkin() { field.skin(std::make_shared<SkinBase>()); }

        /**
         * Another view, laid out already, where the text wraps elsewhere
         */
        void swapSkinLaidOut() {
            swapSkin();
            field.width(120);
            window->updateStylesAndLayout();
        }

        [[nodiscard]] std::pair<float, float> at(unsigned int index) const {
            const SkRect caret = view().caretRect(index);
            int          x     = 0;
            int          y     = 0;
            view().localToGlobal(x, y, static_cast<int>(caret.fLeft), static_cast<int>(caret.centerY()));
            return {static_cast<float>(x), static_cast<float>(y)};
        }

        void press(std::pair<float, float> point) {
            window->handleMouseButtonChange({.x = point.first, .y = point.second, .button = MouseButton::LEFT, .down = true, .clickCount = 1});
        }

        void move(std::pair<float, float> point) {
            window->handleMouseMove({.x = point.first, .y = point.second}, true);
        }
    };

    using Area  = Fixture<TextArea, TextAreaSkinBase>;
    using Input = Fixture<TextInput, TextInputSkinBase>;

    using Range = std::pair<unsigned int, unsigned int>;

    constexpr std::array lineKeys{Key::UP, Key::DOWN, Key::HOME, Key::END};
    constexpr unsigned int middle = 24; // At the start of "six"

    Mod ctrl() {
        Mod mod{};
        mod.ctrl = true;
        return mod;
    }
}

TEST_CASE("UB-161: a key moves the caret in the skin its fieldKey swapped in", "[components][text-field][skin]") {
    for (const Key key: lineKeys) {
        CAPTURE(static_cast<int>(key));
        // What the key does in a field that had the new view from the start, and in the old one
        Area narrow;
        narrow.field.width(120);
        narrow.focus();
        narrow.field.selection(middle, middle);
        narrow.window->handleKeyPress(key, Mod{});
        Area wide;
        wide.focus();
        wide.field.selection(middle, middle);
        wide.window->handleKeyPress(key, Mod{});
        REQUIRE(narrow.field.caret() != wide.field.caret());

        Area fixture;
        fixture.focus();
        fixture.field.selection(middle, middle);
        fixture.field.keyHook = [&fixture] { fixture.swapSkinLaidOut(); };
        CHECK(fixture.window->handleKeyPress(key, Mod{}));
        REQUIRE(fixture.field.skin() != fixture.oldSkin);
        CHECK(fixture.field.caret() == narrow.field.caret());
        CHECK(fixture.view().selection() == fixture.field.selection());
    }
}

TEST_CASE("UB-161: a key that needs lines does nothing in a view without a layout yet", "[components][text-field][skin]") {
    Area fixture;
    fixture.focus();
    fixture.field.selection(middle, middle);
    fixture.field.keyHook = [&fixture] { fixture.swapSkin(); };

    SECTION("the line moves wait for the layout, and aren't the app's") {
        for (const Key key: lineKeys) {
            CAPTURE(static_cast<int>(key));
            fixture.field.selection(middle, middle);
            fixture.field.keyHook = [&fixture] { fixture.swapSkin(); };
            CHECK(fixture.window->handleKeyPress(key, Mod{}));
            CHECK(fixture.field.caret() == middle);
            fixture.layout();
            CHECK(fixture.window->handleKeyPress(key, Mod{}));
            CHECK(fixture.field.caret() != middle);
        }
        CHECK(fixture.appKeys == 0);
    }
    SECTION("the others don't") {
        CHECK(fixture.window->handleKeyPress(Key::RIGHT, Mod{}));
        CHECK(fixture.field.caret() == middle + 1);
    }
    SECTION("nor do the whole text's ends") {
        CHECK(fixture.window->handleKeyPress(Key::END, ctrl()));
        CHECK(fixture.field.caret() == words.size());
    }
    SECTION("nor edits") {
        CHECK(fixture.window->handleKeyPress(Key::BACKSPACE, Mod{}));
        CHECK(fixture.field.text().size() == words.size() - 1);
        CHECK(fixture.view().text() == fixture.field.text());
    }
}

TEST_CASE("UB-161: one line needs no layout for its ends", "[components][text-field][skin]") {
    for (const Key key: lineKeys) {
        CAPTURE(static_cast<int>(key));
        Input fixture;
        fixture.focus();
        fixture.field.selection(middle, middle);
        fixture.field.keyHook = [&fixture] { fixture.swapSkin(); };
        CHECK(fixture.window->handleKeyPress(key, Mod{}));
        CHECK(fixture.field.caret() == (key == Key::UP || key == Key::HOME ? 0 : words.size()));
        CHECK(fixture.view().selection() == fixture.field.selection());
    }
}

TEST_CASE("UB-161: a key goes to the app when its fieldKey leaves nothing to edit", "[components][text-field]") {
    Area fixture;
    fixture.focus();
    fixture.field.selection(middle, middle);

    SECTION("removed") {
        fixture.field.keyHook = [&fixture] { fixture.group.remove(fixture.held); };
        CHECK_FALSE(fixture.window->handleKeyPress(Key::BACKSPACE, Mod{}));
    }
    SECTION("moved to another window, whose clipboard isn't the key's") {
        Area another;
        another.window->setClipboardText("pasted");
        fixture.field.keyHook = [&fixture, &another] { another.group.add(fixture.held); };
        CHECK_FALSE(fixture.window->handleKeyPress(Key::V, ctrl()));
        CHECK(fixture.field.text() == words);
        another.group.remove(fixture.held);
    }
    SECTION("disabled") {
        fixture.field.keyHook = [&fixture] { fixture.field.enabled(false); };
        CHECK_FALSE(fixture.window->handleKeyPress(Key::BACKSPACE, Mod{}));
    }
    SECTION("read-only") {
        fixture.field.keyHook = [&fixture] { fixture.field.readOnly(true); };
        CHECK_FALSE(fixture.window->handleKeyPress(Key::BACKSPACE, Mod{}));
    }
    SECTION("without a skin") {
        fixture.field.keyHook = [&fixture] { fixture.field.skin(std::shared_ptr<TextAreaSkin>{}); };
        CHECK_FALSE(fixture.window->handleKeyPress(Key::END, Mod{}));
    }
    CHECK(fixture.field.text() == words);
    CHECK(fixture.field.selection() == Range{middle, middle});
    CHECK(fixture.appKeys == 1);
}

TEST_CASE("UB-161: a field made read-only by its fieldKey still moves its caret", "[components][text-field][read-only]") {
    Area fixture;
    fixture.focus();
    fixture.field.selection(middle, middle);
    fixture.field.keyHook = [&fixture] { fixture.field.readOnly(true); };
    CHECK(fixture.window->handleKeyPress(Key::LEFT, Mod{}));
    CHECK(fixture.field.caret() == middle - 1);
}

TEST_CASE("UB-161: a press places no caret and starts no drag when its fieldPress leaves no text to select", "[components][text-field][mouse]") {
    Area       fixture;
    Area       another;
    const auto point  = fixture.at(4);
    const auto before = fixture.window->mouseMoved.subscriptionCount();
    const auto there  = another.window->mouseMoved.subscriptionCount();
    fixture.field.selection(middle, middle);

    SECTION("removed") {
        fixture.field.pressHook = [&fixture] { fixture.group.remove(fixture.held); };
    }
    SECTION("removed with its container") {
        fixture.field.pressHook = [&fixture] { fixture.window->appContainer().remove(fixture.group); };
    }
    SECTION("moved to another window") {
        fixture.field.pressHook = [&fixture, &another] { another.group.add(fixture.held); };
    }
    SECTION("removed and added back") {
        fixture.field.pressHook = [&fixture] {
            fixture.group.remove(fixture.held);
            fixture.group.add(fixture.held);
        };
    }
    SECTION("disabled") {
        fixture.field.pressHook = [&fixture] { fixture.field.enabled(false); };
    }
    SECTION("disabled and enabled again") {
        fixture.field.pressHook = [&fixture] { fixture.field.enabled(false).enabled(true); };
    }
    SECTION("without a skin") {
        fixture.field.pressHook = [&fixture] { fixture.field.skin(std::shared_ptr<TextAreaSkin>{}); };
    }
    SECTION("in a skin without a layout yet") {
        fixture.field.pressHook = [&fixture] { fixture.swapSkin(); };
    }
    fixture.press(point);
    CHECK_FALSE(fixture.field.pressHook);
    CHECK_FALSE(fixture.field.dragging());
    CHECK(fixture.window->mouseMoved.subscriptionCount() == before);
    CHECK(another.window->mouseMoved.subscriptionCount() == there);
    fixture.layout();
    another.layout();
    fixture.move({point.first + 60, point.second});
    another.move({point.first + 60, point.second});
    CHECK(fixture.field.selection() == Range{middle, middle});
    if (fixture.field.parent() == &another.group) {
        another.group.remove(fixture.held); // Before its window goes
    }
}

TEST_CASE("UB-161: a press selects in the skin its fieldPress swapped in, once laid out", "[components][text-field][mouse][skin]") {
    Area fixture;
    fixture.field.pressHook = [&fixture] { fixture.swapSkinLaidOut(); };
    const auto point = fixture.at(3);
    const auto to    = fixture.at(6);
    fixture.press(point);
    REQUIRE(fixture.field.skin() != fixture.oldSkin);
    CHECK(fixture.field.selection() == Range{3u, 3u});
    CHECK(fixture.field.dragging());
    fixture.move(to);
    CHECK(fixture.field.selection() == Range{3u, 6u});
}

TEST_CASE("UB-161: a field made read-only by its fieldPress still selects", "[components][text-field][mouse][read-only]") {
    Area fixture;
    fixture.field.pressHook = [&fixture] { fixture.field.readOnly(true); };
    fixture.press(fixture.at(3));
    fixture.move(fixture.at(6));
    CHECK(fixture.field.selection() == Range{3u, 6u});
}

TEST_CASE("UB-161: a press whose focus handler takes the field away selects nothing", "[components][text-field][mouse][focus]") {
    // The view is the last of the focus path, so nothing gets the focus after it
    Area       fixture;
    Area       another;
    const auto point = fixture.at(4);
    const auto there = another.window->mouseMoved.subscriptionCount();
    fixture.field.selection(middle, middle);

    SECTION("removed") {
        fixture.view().onFocus([&fixture] { fixture.group.remove(fixture.held); });
    }
    SECTION("moved to another window") {
        fixture.view().onFocus([&fixture, &another] { another.group.add(fixture.held); });
    }
    SECTION("in a skin without a layout yet") {
        fixture.view().onFocus([&fixture] { fixture.swapSkin(); });
    }
    fixture.press(point);
    CHECK_FALSE(fixture.field.dragging());
    CHECK(another.window->mouseMoved.subscriptionCount() == there);
    CHECK(fixture.field.selection() == Range{middle, middle});
    if (fixture.field.parent() == &another.group) {
        another.group.remove(fixture.held);
    }
}

namespace {
    std::string lines() {
        std::string text{"line"};
        for (int i = 0; i < 20; ++i) {
            text += "\nline";
        }
        return text;
    }
}

TEST_CASE("UB-161: revealing the caret stops at a skin its scroll handler swapped", "[components][text-field][skin]") {
    Area fixture;
    fixture.field.height(80).text(lines());
    fixture.focus();
    fixture.view().parent()->onScroll([&fixture] { fixture.swapSkin(); });
    fixture.systemWindow.areas = 0;

    fixture.window->handleKeyPress(Key::END, ctrl());
    REQUIRE(fixture.field.skin() != fixture.oldSkin);
    CHECK(fixture.systemWindow.areas == 0); // The old view can't say where the caret is any more
    fixture.layout();
    CHECK(fixture.systemWindow.areas > 0);
}

TEST_CASE("UB-161: a field removed by its scroll handler while dragging lives until the move is over", "[components][text-field][mouse]") {
    Area fixture;
    fixture.field.height(80).text(lines());
    fixture.layout();
    fixture.press(fixture.at(0));
    REQUIRE(fixture.field.dragging());

    const std::weak_ptr<Div> field = fixture.held;
    bool                     alive = false;
    fixture.view().parent()->onScroll([&] {
        fixture.group.remove(fixture.held);
        fixture.held.reset();
        alive = !field.expired();
    });
    fixture.move({20.0f, 300.0f}); // Past the bottom: scrolls
    CHECK(alive);
    CHECK(field.expired());
}
