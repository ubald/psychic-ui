#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <unicode/unistr.h>
#include "include/core/SkRect.h"
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/DataContainer.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/MenuBar.hpp>
#include <psychic-ui/components/MenuButton.hpp>
#include <psychic-ui/components/Select.hpp>
#include <psychic-ui/components/Splitter.hpp>
#include <psychic-ui/components/Tabs.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/components/Toast.hpp>
#include <psychic-ui/components/Tooltip.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Overlay.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/signals/Slot.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

// region Placement

TEST_CASE("A popup goes on its side of the anchor, aligned and offset", "[popup][placement]") {
    const SkRect bounds = SkRect::MakeWH(800, 600);
    const SkRect anchor = SkRect::MakeXYWH(100, 100, 80, 20);

    auto below = placePopup(anchor, 200, 100, bounds, Side::Bottom, PopupAlign::Start, 6);
    CHECK(below.side == Side::Bottom);
    CHECK(below.x == 100);
    CHECK(below.y == 126);

    auto above = placePopup(SkRect::MakeXYWH(100, 300, 80, 20), 200, 100, bounds, Side::Top, PopupAlign::Center, 6);
    CHECK(above.side == Side::Top);
    CHECK(above.x == 40); // 140 - 100
    CHECK(above.y == 194); // 300 - 6 - 100

    auto end = placePopup(SkRect::MakeXYWH(300, 100, 80, 20), 200, 100, bounds, Side::Bottom, PopupAlign::End, 0, 10);
    CHECK(end.x == 170); // 380 - 200 - 10
}

TEST_CASE("A popup flips to the other side when it doesn't fit", "[popup][placement]") {
    const SkRect bounds = SkRect::MakeXYWH(12, 12, 776, 576);

    SECTION("below, at the bottom: above") {
        auto placement = placePopup(SkRect::MakeXYWH(100, 540, 80, 20), 200, 100, bounds, Side::Bottom, PopupAlign::Start, 6);
        CHECK(placement.side == Side::Top);
        CHECK(placement.y == 434); // 540 - 6 - 100
    }

    SECTION("above, at the top: below") {
        auto placement = placePopup(SkRect::MakeXYWH(100, 20, 80, 20), 200, 30, bounds, Side::Top, PopupAlign::Start, 6);
        CHECK(placement.side == Side::Bottom);
        CHECK(placement.y == 46);
    }

    SECTION("right, at the right edge: left (a submenu)") {
        auto placement = placePopup(SkRect::MakeXYWH(600, 100, 180, 32), 200, 100, bounds, Side::Right, PopupAlign::Start, 4, -5);
        CHECK(placement.side == Side::Left);
        CHECK(placement.x == 396); // 600 - 4 - 200
        CHECK(placement.y == 95);
    }

    SECTION("neither side fits: the one with more room, shifted inside") {
        auto placement = placePopup(SkRect::MakeXYWH(100, 200, 80, 20), 200, 500, bounds, Side::Bottom, PopupAlign::Start, 6);
        CHECK(placement.side == Side::Bottom); // 362 below, 182 above
        CHECK(placement.y == 88);               // 588 - 500
    }
}

TEST_CASE("A popup shifts along its side to stay inside", "[popup][placement]") {
    const SkRect bounds = SkRect::MakeXYWH(12, 12, 776, 576);

    auto right = placePopup(SkRect::MakeXYWH(700, 100, 80, 20), 200, 100, bounds, Side::Bottom, PopupAlign::Start, 6);
    CHECK(right.side == Side::Bottom);
    CHECK(right.x == 588); // 788 - 200

    auto left = placePopup(SkRect::MakeXYWH(0, 100, 20, 20), 200, 100, bounds, Side::Bottom, PopupAlign::Center, 6);
    CHECK(left.x == 12);

    auto wide = placePopup(SkRect::MakeXYWH(100, 100, 20, 20), 1000, 100, bounds, Side::Bottom, PopupAlign::Start, 6);
    CHECK(wide.x == 12); // Larger than the bounds: at their start
}

// endregion

namespace {
    /**
     * A window with a row of buttons at the top of the app container
     */
    struct Popups {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            systemWindow{window, 800, 600};
        Div                         &bar{window->appContainer().add<Div>()};
        Button                      &first{bar.add<Button>("First")};
        Button                      &second{bar.add<Button>("Second")};
        int                         firstClicks{0};
        int                         secondClicks{0};

        Popups() {
            bar.direction(Direction::Row).padding(20).gap(10);
            first.onClick([this]() { ++firstClicks; });
            second.onClick([this]() { ++secondClicks; });
            layout();
        }

        void layout() { systemWindow.layout(); }

        void press(int x, int y, MouseButton button = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = button, .down = true});
            layout();
        }

        void release(int x, int y, MouseButton button = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = button, .down = false});
            layout();
        }

        void clickAt(int x, int y) {
            press(x, y);
            release(x, y);
        }

        void click(const Div &div) {
            const auto [x, y] = center(div);
            clickAt(x, y);
        }

        void moveTo(int x, int y) {
            window->handleMouseMove({.x = static_cast<float>(x), .y = static_cast<float>(y)}, false);
            layout();
        }

        void hover(const Div &div) {
            const auto [x, y] = center(div);
            moveTo(x, y);
        }

        void key(Key key, Mod mod = Mod{}) {
            window->handleKeyPress(key, mod);
            layout();
        }

        static std::pair<int, int> origin(const Div &div) {
            int x = 0;
            int y = 0;
            div.localToGlobal(x, y);
            return {x - div.scrollX(), y - div.scrollY()};
        }

        static std::pair<int, int> center(const Div &div) {
            const auto [x, y] = origin(div);
            return {x + (div.getWidth() / 2), y + (div.getHeight() / 2)};
        }

        [[nodiscard]] std::size_t popupCount() const { return window->overlay().children().size(); }

        template<class T>
        [[nodiscard]] T *top() const { return window->overlay().top<T>(); }
    };

    bool hasClass(const Div &div, const std::string &name) {
        return div.classNames().contains(name);
    }
}

// region Overlay

TEST_CASE("A menu opens under its anchor, and above it at the window's bottom", "[popup][menu]") {
    Popups fixture{};
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {}), Menu::item("Two", []() {})}, fixture.first);
    fixture.layout();
    const auto [areaX, areaY] = Popups::origin(fixture.first);
    const auto [menuX, menuY] = Popups::origin(menu);
    CHECK(menuX == areaX);
    CHECK(menuY == areaY + fixture.first.getHeight() + 6);
    CHECK(menu.placedSide() == Side::Bottom);

    // An anchor at the bottom of the window
    fixture.bar.marginTop(560);
    fixture.layout();
    fixture.layout();
    CHECK(menu.placedSide() == Side::Top);
    const auto [firstX, firstY] = Popups::origin(fixture.first);
    CHECK(Popups::origin(menu).second == firstY - 6 - menu.getHeight());
}

namespace {
    /**
     * Counts its layouts
     */
    struct CountingWindow : TestWindow {
        int layouts{0};

    protected:
        void layoutUpdated() override {
            ++layouts;
            TestWindow::layoutUpdated();
        }
    };

    /**
     * Never satisfied with its layout: asks for another after each
     */
    struct Restless : Div {
        float wanted{10};

    protected:
        void layoutUpdated() override {
            Div::layoutUpdated();
            wanted = wanted == 10.0f ? 20.0f : 10.0f;
            width(wanted);
        }
    };

    /**
     * A splitter 600 wide with a button in its second pane, at least 150 wide, and a window that counts its layouts.
     * Frames are single here: what a frame leaves behind shows.
     */
    struct SplitPopups {
        std::shared_ptr<CountingWindow> window{std::make_shared<CountingWindow>()};
        FakeSystemWindow                systemWindow{window, 800, 600};
        Splitter                        &splitter{window->appContainer().add<Splitter>()};

        SplitPopups() {
            window->appContainer().alignItems(Align::Start);
            splitter.width(600).height(400).shrink(0).position(400).minimum(SplitterPane::Second, 150);
        }

        void settle() {
            systemWindow.layout();
            REQUIRE_FALSE(window->needsFrame());
        }

        void frame() {
            window->layouts = 0;
            window->updateStylesAndLayout();
        }

        /**
         * How far a div is from the splitter's start
         */
        [[nodiscard]] int along(const Div &div) const { return Popups::origin(div).first - Popups::origin(splitter).first; }

        void checkUnder(const Popup &popup, const Div &anchor) const {
            CHECK(Popups::origin(popup).first == Popups::origin(anchor).first);
            CHECK(Popups::origin(popup).second == Popups::origin(anchor).second + anchor.getHeight() + 6);
        }

        void checkAnchor(const Popup &popup, const Div &anchor) const {
            CHECK(popup.anchorRect().left() == Popups::origin(anchor).first - Popups::origin(window->overlay()).first);
        }

        void checkLastLayout(const Popup &popup, const Div &anchor) {
            CHECK(window->layouts == Window::maxLayoutPasses + 1);
            checkAnchor(popup, anchor);
            // Only run another frame if the window would get one.
            if (window->needsFrame()) {
                frame();
            }
            checkUnder(popup, anchor);
            CHECK_FALSE(window->needsFrame());
        }
    };
}

TEST_CASE("A menu follows its anchor when a splitter corrects its panes", "[popup][menu][splitter]") {
    SplitPopups fixture{};
    Button &button = fixture.splitter.second().add<Button>("Menu");
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
    fixture.settle();
    REQUIRE(fixture.along(button) == 400);
    fixture.checkUnder(menu, button);

    // The second pane's minimum applies: the splitter lays its panes out again, 180 px to the left
    fixture.splitter.width(370);
    fixture.frame();
    CHECK(fixture.along(button) == 220);
    fixture.checkUnder(menu, button);

    // Nothing is left for another frame, and one more lays nothing out
    CHECK_FALSE(fixture.window->needsFrame());
    fixture.frame();
    CHECK(fixture.window->layouts == 0);
    CHECK_FALSE(fixture.window->needsFrame());
}

TEST_CASE("A menu follows its anchor in nested splitters, in one frame", "[popup][menu][splitter]") {
    SplitPopups fixture{};
    fixture.splitter.minimum(SplitterPane::Second, 0).position(100);
    Splitter &inner = fixture.splitter.second().add<Splitter>();
    inner.grow(1).position(350).minimum(SplitterPane::Second, 100);
    Button &button = inner.second().add<Button>("Menu");
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
    fixture.settle();
    REQUIRE(fixture.along(button) == 450);

    fixture.splitter.minimum(SplitterPane::Second, 250);
    fixture.splitter.width(320);
    fixture.frame();
    CHECK(fixture.splitter.first().getWidth() == 70);
    CHECK(fixture.along(button) == 220);
    fixture.checkUnder(menu, button);
    CHECK_FALSE(fixture.window->needsFrame());
}

TEST_CASE("A menu follows nested splitters at the layout limit", "[popup][menu][splitter]") {
    SplitPopups fixture{};
    fixture.splitter.position(100).minimum(SplitterPane::Second, 240);
    const auto nest = [](Splitter &outer, float minimum) -> Splitter & {
        return outer.second().add<Splitter>().grow(1).position(100).minimum(SplitterPane::Second, minimum);
    };
    Splitter &third = nest(nest(fixture.splitter, 180), 120);

    SECTION("Three splitters leave the last layout for the menu alone") {
        Button &button = third.second().add<Button>("Menu");
        const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
        fixture.settle();
        REQUIRE(fixture.along(button) == 300);

        fixture.splitter.width(300);
        fixture.frame();
        REQUIRE(fixture.along(button) == 180);
        CHECK(fixture.window->layouts == Window::maxLayoutPasses + 1);
        fixture.checkUnder(menu, button);
        CHECK_FALSE(fixture.window->needsFrame());
    }

    SECTION("With four splitters the last layout still moves the anchor") {
        Splitter &fourth = nest(third, 60);
        Button &button = fourth.second().add<Button>("Menu");
        const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
        fixture.settle();
        REQUIRE(fixture.along(button) == 400);

        // Each second pane gets its minimum, one layout after the one around it.
        fixture.splitter.width(300);
        fixture.frame();
        REQUIRE(fixture.along(button) == 240);
        fixture.checkLastLayout(menu, button);
    }
}

TEST_CASE("A menu follows a splitter that regains room when its sibling exits", "[popup][menu][splitter]") {
    SplitPopups fixture{};
    Div &row = fixture.window->appContainer().direction(Direction::Row);
    fixture.splitter.shrink(1);
    Div &sibling = row.add<Div>().width(100).shrink(0);
    Button &button = fixture.splitter.second().add<Button>("Menu");
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
    fixture.settle();
    REQUIRE(fixture.along(button) == 400);

    fixture.window->reducedMotion(false);
    fixture.window->updateAnimations(0ms);
    sibling.transition(Property::opacity, Timing{100ms}).opacity(0);
    sibling.exit("leaving", [&]() { row.remove(sibling); });
    REQUIRE(sibling.exiting());

    // Fit the splitter and place the menu in the narrower space before settleExits gives the space back.
    sibling.width(430);
    fixture.window->updateAnimations(100ms);
    fixture.frame();
    REQUIRE(row.childCount() == 1);
    REQUIRE(fixture.along(button) == 400);
    fixture.checkLastLayout(menu, button);
}

TEST_CASE("Layouts that never settle are bounded in a frame, and go on in the next", "[popup][layout]") {
    SplitPopups fixture{};
    Div &row = fixture.splitter.second().direction(Direction::Row);
    Restless &restless = row.add<Restless>();
    Button &button = row.add<Button>("Menu");
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, button);
    fixture.frame();
    const int before = fixture.along(button);
    CHECK(fixture.window->layouts <= Window::maxLayoutPasses + 1);
    fixture.checkAnchor(menu, button);
    REQUIRE(fixture.window->needsFrame());

    fixture.frame();
    CHECK(fixture.along(button) != before);
    CHECK(fixture.window->layouts <= Window::maxLayoutPasses + 1);
    fixture.checkAnchor(menu, button);
    CHECK(fixture.window->needsFrame());

    row.remove(restless);
    fixture.frame();
    fixture.checkUnder(menu, button);
    CHECK_FALSE(fixture.window->needsFrame());
}

TEST_CASE("A popup whose anchor leaves the window closes", "[popup]") {
    Popups fixture{};
    fixture.window->openMenu({Menu::item("One", []() {})}, fixture.second);
    fixture.layout();
    REQUIRE(fixture.popupCount() == 1);
    fixture.bar.remove(fixture.second);
    fixture.layout();
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A press outside a menu closes it and goes no further", "[popup][menu][dismiss]") {
    Popups fixture{};
    int closed = 0;
    fixture.window->onMenuClose([&]() { ++closed; });
    fixture.window->openMenu({Menu::item("One", []() {})}, fixture.first);
    fixture.layout();

    // On the second button, under the modal menu's reach
    fixture.click(fixture.second);
    CHECK(fixture.popupCount() == 0);
    CHECK(closed == 1);
    CHECK(fixture.secondClicks == 0); // Swallowed with its release

    // The next press goes through
    fixture.click(fixture.second);
    CHECK(fixture.secondClicks == 1);
}

TEST_CASE("A menu kept and opened again tells the window once each time it closes", "[popup][menu]") {
    const Popups fixture{};
    const auto   menu   = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});
    int          opened = 0;
    int          closed = 0;
    int          own    = 0;
    fixture.window->onMenuOpen([&]() { ++opened; });
    fixture.window->onMenuClose([&]() { ++closed; });
    menu->onClose([&]() { ++own; }); // The app's: stays

    for (int i = 1; i <= 3; ++i) {
        fixture.window->openMenu(menu);
        fixture.window->closeMenu();
        CHECK(opened == i);
        CHECK(closed == i);
        CHECK(own == i);
    }

    // Opened while it is open: it closes first
    fixture.window->openMenu(menu);
    fixture.window->openMenu(menu);
    CHECK(opened == 5);
    CHECK(closed == 4);

    // Taken out without closing, then opened again
    fixture.window->overlay().remove(*menu);
    fixture.window->openMenu(menu);
    const int before = closed;
    fixture.window->closeMenu();
    CHECK(closed == before + 1);
    CHECK(own == 5);
}

TEST_CASE("A menu kept after its window is destroyed opens in another", "[popup][menu]") {
    const auto menu = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});

    {
        const Popups first{};
        first.window->openMenu(menu);
        first.window->closeMenu();
    }
    CHECK(menu->closed.subscriptionCount() == 0); // Nothing left to call the destroyed window

    const Popups second{};
    int          closed = 0;
    second.window->onMenuClose([&]() { ++closed; });
    second.window->openMenu(menu);
    second.window->closeMenu();
    CHECK(closed == 1);
}

TEST_CASE("A menu open when its window is destroyed forgets it", "[popup][menu]") {
    const auto menu = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});
    {
        const Popups fixture{};
        fixture.window->openMenu(menu);
    }
    CHECK(menu->closed.subscriptionCount() == 0);
}

TEST_CASE("A menu opened in another window closes in the first one, then only in the other", "[popup][menu]") {
    const Popups first{};
    const Popups second{};
    const auto   menu         = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});
    int          firstClosed  = 0;
    int          secondClosed = 0;
    first.window->onMenuClose([&]() { ++firstClosed; });
    second.window->onMenuClose([&]() { ++secondClosed; });
    first.window->openMenu(menu);
    second.window->openMenu(menu);
    CHECK(firstClosed == 1);
    CHECK(secondClosed == 0);
    second.window->closeMenu();
    CHECK(firstClosed == 1);
    CHECK(secondClosed == 1);
}

TEST_CASE("A menu replaced by another closes before the other opens", "[popup][menu]") {
    const Popups             fixture{};
    std::vector<std::string> events{};
    fixture.window->onMenuOpen([&]() { events.emplace_back("open"); });
    fixture.window->onMenuClose([&]() { events.emplace_back("close"); });
    fixture.window->openMenu({Menu::item("One", []() {})}, fixture.first);
    fixture.window->openMenu({Menu::item("Two", []() {})}, fixture.second);
    CHECK(events == std::vector<std::string>{"open", "close", "open"});
    fixture.window->closeMenu();
    CHECK(events == std::vector<std::string>{"open", "close", "open", "close"});
}

TEST_CASE("A menu opened again as it closes tells the window of each closing", "[popup][menu]") {
    const Popups             fixture{};
    const auto               menu = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});
    std::vector<std::string> events{};
    bool                     again = true;
    const auto               reopen = [&]() {
        if (std::exchange(again, false)) {
            fixture.window->openMenu(menu);
        }
    };

    SECTION("from menuClosed") {
        fixture.window->onMenuOpen([&]() { events.emplace_back("open"); });
        fixture.window->onMenuClose([&]() {
            events.emplace_back("close");
            reopen();
        });
        fixture.window->openMenu(menu);
    }

    SECTION("from its own closed, before the window's") {
        fixture.window->onMenuOpen([&]() { events.emplace_back("open"); });
        fixture.window->onMenuClose([&]() { events.emplace_back("close"); });
        menu->onClose(reopen);
        fixture.window->openMenu(menu);
    }

    fixture.window->closeMenu();
    CHECK(menu->isOpen());
    CHECK(events == std::vector<std::string>{"open", "close", "open"});
    fixture.window->closeMenu();
    CHECK_FALSE(menu->isOpen());
    CHECK(events == std::vector<std::string>{"open", "close", "open", "close"});
}

TEST_CASE("Window menu events stay paired across callbacks", "[popup][menu]") {
    Popups                   fixture{};
    const auto               menu = std::make_shared<Menu>(MenuItems{Menu::item("One", []() {})});
    std::vector<std::string> events{};
    fixture.window->onMenuOpen([&]() { events.emplace_back("open"); });
    fixture.window->onMenuClose([&]() { events.emplace_back("close"); });

    SECTION("opening the same menu twice while a handler reopens it on every close") {
        ScopedSlot reopen{};
        SECTION("from the window's menuClosed") {
            reopen = fixture.window->menuClosed.subscribe([&]() { fixture.window->openMenu(menu); });
        }
        SECTION("from the menu's closed before the window hears of it") {
            reopen = menu->closed.subscribe([&]() { fixture.window->openMenu(menu); });
        }
        fixture.window->openMenu(menu);
        fixture.window->openMenu(menu);
        reopen.disconnect();
        CHECK(events == std::vector<std::string>{"open", "close", "open"});
        CHECK(menu->isOpen());
        CHECK(menu->closed.subscriptionCount() == 1);
        fixture.window->closeMenu();
        CHECK(events == std::vector<std::string>{"open", "close", "open", "close"});
    }

    SECTION("opening the same menu twice while a handler reopens it once") {
        bool       again = true;
        ScopedSlot reopen{};
        const auto once = [&]() {
            if (std::exchange(again, false)) {
                fixture.window->openMenu(menu);
            }
        };
        SECTION("from the window's menuClosed") { reopen = fixture.window->menuClosed.subscribe(once); }
        SECTION("from the menu's closed before the window hears of it") { reopen = menu->closed.subscribe(once); }
        fixture.window->openMenu(menu);
        fixture.window->openMenu(menu);
        fixture.window->closeMenu();
        reopen.disconnect();
        CHECK(events == std::vector<std::string>{"open", "close", "open", "close"});
    }

    SECTION("opening the same menu twice while a handler opens another one") {
        const auto other = std::make_shared<Menu>(MenuItems{Menu::item("Two", []() {})});
        ScopedSlot open{};
        open = fixture.window->menuClosed.subscribe([&]() { fixture.window->openMenu(other); });
        fixture.window->openMenu(menu);
        fixture.window->openMenu(menu); // Over the other one
        open.disconnect();
        CHECK(events == std::vector<std::string>{"open", "close", "open", "open"});
        fixture.window->closeMenu(); // Both
        CHECK(events == std::vector<std::string>{"open", "close", "open", "open", "close", "close"});
        CHECK(other->closed.subscriptionCount() == 0);
    }

    SECTION("open in another window that reopens it on every close") {
        const Popups             other{};
        std::vector<std::string> otherEvents{};
        other.window->onMenuOpen([&]() { otherEvents.emplace_back("open"); });
        other.window->onMenuClose([&]() { otherEvents.emplace_back("close"); });
        other.window->openMenu(menu);
        ScopedSlot reopen{};
        reopen = other.window->menuClosed.subscribe([&]() { other.window->openMenu(menu); });
        fixture.window->openMenu(menu); // Stays in the other one
        reopen.disconnect();
        CHECK(events.empty());
        CHECK(menu->window() == other.window.get());
        CHECK(otherEvents == std::vector<std::string>{"open", "close", "open"});
        fixture.window->openMenu(menu); // Moves here
        CHECK(menu->window() == fixture.window.get());
        CHECK(otherEvents == std::vector<std::string>{"open", "close", "open", "close"});
        fixture.window->closeMenu();
        CHECK(events == std::vector<std::string>{"open", "close"});
        CHECK(otherEvents.size() == 4);
    }

    SECTION("closed as it loses the focus to its own closing") {
        int closed = 0;
        {
            ScopedSlot count{};
            count = menu->closed.subscribe([&]() { ++closed; });
            menu->onBlur([&]() { menu->close(); });
            fixture.window->openMenu(menu);
            fixture.window->closeMenu();
        }
        CHECK(closed == 1);
        CHECK(events == std::vector<std::string>{"open", "close"});
    }

    SECTION("closed while taking focus") {
        SECTION("when the trigger loses focus") {
            fixture.window->requestFocus(&fixture.first);
            fixture.first.onBlur([&]() { menu->close(); });
        }
        SECTION("when the menu takes focus") {
            menu->onFocus([&]() { fixture.window->closeMenu(); });
        }
        fixture.window->openMenu(menu);
        CHECK(events.empty());
    }

    SECTION("reopened while taking focus") {
        ScopedSlot focus{};
        focus = menu->focused.subscribe([&]() {
            focus.disconnect();
            fixture.window->openMenu(menu);
        });
        fixture.window->openMenu(menu);
        CHECK(events == std::vector<std::string>{"open"});
        CHECK(menu->closed.subscriptionCount() == 1);
        fixture.window->closeMenu();
        CHECK(events == std::vector<std::string>{"open", "close"});
    }

    SECTION("moved to another window while taking focus") {
        const Popups other{};
        ScopedSlot   focus{};
        focus = menu->focused.subscribe([&]() {
            focus.disconnect();
            other.window->openMenu(menu);
        });
        fixture.window->openMenu(menu);
        CHECK(events.empty());
        CHECK(menu->closed.subscriptionCount() == 1);
        other.window->closeMenu();
        CHECK(events.empty());
    }

    SECTION("closed from menuOpened") {
        fixture.window->onMenuOpen([&]() { fixture.window->closeMenu(); });
        fixture.window->openMenu(menu);
        CHECK(events == std::vector<std::string>{"open", "close"});
    }

    SECTION("replaced from menuOpened") {
        const auto other = std::make_shared<Menu>(MenuItems{Menu::item("Two", []() {})});
        fixture.window->onMenuOpen([&]() {
            if (menu->isOpen()) {
                fixture.window->openMenu(other);
            }
        });
        fixture.window->openMenu(menu);
        CHECK(events == std::vector<std::string>{"open", "close", "open"});
        REQUIRE(other->isOpen());
        fixture.window->closeMenu();
        CHECK(events == std::vector<std::string>{"open", "close", "open", "close"});
        CHECK(other->closed.subscriptionCount() == 0);
    }

    SECTION("anchor removed from menuOpened") {
        menu->anchor(fixture.first);
        fixture.window->onMenuOpen([&]() { fixture.bar.remove(fixture.first); });
        fixture.window->openMenu(menu);
        fixture.layout();
        CHECK(events == std::vector<std::string>{"open", "close"});
    }

    CHECK_FALSE(menu->isOpen());
    CHECK(menu->closed.subscriptionCount() == 0);
}

TEST_CASE("A menu made as it opens and closed by a handler can still be used by its opener", "[popup][menu]") {
    Popups fixture{};

    SECTION("a context menu, which doesn't take the focus") {
        fixture.window->onMenuOpen([&]() { fixture.window->closeMenu(); });
        const Menu &menu = fixture.window->openContextMenu({Menu::item("One", []() {})}, 10, 10, true);
        CHECK_FALSE(menu.isOpen());
        CHECK(hasClass(menu, "context"));
        CHECK_FALSE(menu.hasFocus());
        CHECK(fixture.window->focusedDiv() != &menu);
    }

    SECTION("a menu bar's, whose trigger opens it again") {
        auto &bar = fixture.window->appContainer().add<MenuBar>(
            MenuItems{Menu::item("File", {Menu::item("New", []() {})})}
        );
        fixture.layout();
        auto &file = dynamic_cast<Button &>(*bar.children()[0]);
        {
            ScopedSlot close{};
            close = fixture.window->menuOpened.subscribe([&]() { fixture.window->closeMenu(); });
            fixture.click(file);
        }
        CHECK(fixture.popupCount() == 0);
        CHECK_FALSE(file.selected());
        fixture.click(file);
        CHECK(fixture.popupCount() == 1);
        CHECK(file.selected());
    }

    SECTION("a select's list") {
        auto &select = fixture.window->appContainer().add<Select>(std::vector<std::string>{"One", "Two"});
        fixture.layout();
        fixture.window->onMenuOpen([&]() { fixture.window->closeMenu(); });
        select.open();
        CHECK_FALSE(select.isOpen());
        CHECK_FALSE(hasClass(select, "open"));
    }
}

TEST_CASE("A menu opened from menuClosed while another replaces the first still tells the window it closes", "[popup][menu]") {
    const Popups fixture{};
    int          opened = 0;
    int          closed = 0;
    fixture.window->onMenuOpen([&]() { ++opened; });
    fixture.window->onMenuClose([&]() {
        if (++closed == 1) {
            fixture.window->openMenu({Menu::item("Nested", []() {})}, fixture.first);
        }
    });
    fixture.window->openMenu({Menu::item("One", []() {})}, fixture.first);
    fixture.window->openMenu({Menu::item("Two", []() {})}, fixture.second); // Over the nested one
    CHECK(opened == 3);
    CHECK(closed == 1);
    fixture.window->closeMenu(); // Both
    CHECK(closed == 3);
}

TEST_CASE("A press inside a menu doesn't close it, Escape does", "[popup][menu][dismiss]") {
    Popups fixture{};
    const Menu &menu = fixture.window->openMenu({Menu::check("Check", false)}, fixture.first);
    fixture.layout();
    fixture.click(*menu.rows()[0]); // A check item keeps the menu open
    CHECK(fixture.popupCount() == 1);
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A modal menu takes the mouse from the content, except its pass-through divs", "[popup][menu]") {
    Popups fixture{};
    Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, fixture.first);
    menu.passThrough(fixture.bar);
    fixture.layout();
    CHECK_FALSE(fixture.window->isDragArea(5, 5));
    fixture.hover(fixture.second);
    CHECK(fixture.second.mouseOver());
    fixture.click(fixture.second); // Not outside: it reaches the button
    CHECK(fixture.secondClicks == 1);
}

TEST_CASE("Non-modal popups let the mouse through around them", "[popup]") {
    Popups fixture{};
    auto &tooltip = fixture.window->overlay().open<Tooltip>("Tip");
    tooltip.anchor(fixture.second);
    fixture.layout();
    REQUIRE(fixture.popupCount() == 1);
    // A press anywhere closes a tooltip, and goes on
    fixture.click(fixture.first);
    CHECK(fixture.firstClicks == 1);
    CHECK(fixture.popupCount() == 0);
}

// endregion

// region Menus

TEST_CASE("The keyboard moves along a menu's rows and chooses one", "[popup][menu][keyboard]") {
    Popups fixture{};
    int  chosen = 0;
    auto disabled = Menu::item("Disabled", []() {});
    disabled->enabled = false;
    Menu &menu = fixture.window->openMenu(
        {
            Menu::group("Group"),
            Menu::item("One", [&]() { chosen = 1; }),
            disabled,
            Menu::separator(),
            Menu::item("Three", [&]() { chosen = 3; }),
        }, fixture.first
    );
    fixture.layout();
    REQUIRE(menu.rows().size() == 3); // Not the group label or the separator
    CHECK(fixture.window->focusedDiv() == &menu);
    CHECK(menu.highlighted() == -1); // Opened with the mouse

    fixture.key(Key::DOWN);
    CHECK(menu.highlighted() == 0);
    CHECK(menu.rows()[0]->selected());
    fixture.key(Key::DOWN); // Over the disabled one
    CHECK(menu.highlighted() == 2);
    fixture.key(Key::DOWN); // Wraps
    CHECK(menu.highlighted() == 0);
    fixture.key(Key::END);
    CHECK(menu.highlighted() == 2);
    fixture.key(Key::ENTER);
    CHECK(chosen == 3);
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A menu opened from the keyboard highlights its first row; closing gives the focus back", "[popup][menu][focus]") {
    Popups fixture{};
    fixture.first.onClick([&]() { fixture.window->openMenu({Menu::item("One", []() {}), Menu::item("Two", []() {})}, fixture.first); });
    fixture.key(Key::TAB); // The first button, from the keyboard
    REQUIRE(fixture.window->focusedDiv() == &fixture.first);
    fixture.key(Key::ENTER);
    auto *menu = fixture.top<Menu>();
    REQUIRE(menu != nullptr);
    CHECK(menu->highlighted() == 0);
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 0);
    CHECK(fixture.window->focusedDiv() == &fixture.first);
    CHECK(fixture.window->focusVisible());
}

TEST_CASE("Submenus open by hover, Right and Enter, and close by Left and Escape", "[popup][menu][keyboard]") {
    Popups fixture{};
    int  chosen = 0;
    Menu &menu = fixture.window->openMenu(
        {
            Menu::item("One", []() {}),
            Menu::item("More", {Menu::item("Deep", [&]() { chosen = 1; }), Menu::item("Deeper", []() {})}),
        }, fixture.first
    );
    fixture.layout();

    SECTION("hover") {
        fixture.hover(*menu.rows()[1]);
        const Menu *sub = menu.submenu();
        REQUIRE(sub != nullptr);
        CHECK(sub->owner() == &menu);
        CHECK(fixture.window->focusedDiv() == &menu); // Hovering leaves the focus
        CHECK(sub->placedSide() == Side::Right);
        // Level with its row: its first row's top on the row's top
        fixture.layout();
        CHECK(Popups::origin(*sub->rows()[0]).second == Popups::origin(*menu.rows()[1]).second);
        // Hovering another row closes it
        fixture.hover(*menu.rows()[0]);
        CHECK(menu.submenu() == nullptr);
        CHECK(fixture.popupCount() == 1);
    }

    SECTION("keyboard") {
        fixture.key(Key::DOWN);
        fixture.key(Key::DOWN);
        fixture.key(Key::RIGHT);
        const Menu *sub = menu.submenu();
        REQUIRE(sub != nullptr);
        CHECK(fixture.window->focusedDiv() == sub);
        CHECK(fixture.window->focusVisible());
        CHECK(sub->highlighted() == 0);
        fixture.key(Key::LEFT);
        CHECK(menu.submenu() == nullptr);
        CHECK(fixture.window->focusedDiv() == &menu);
        CHECK(fixture.popupCount() == 1);

        fixture.key(Key::ENTER); // On "More" still
        sub = menu.submenu();
        REQUIRE(sub != nullptr);
        fixture.key(Key::ESCAPE); // Only the submenu
        CHECK(fixture.popupCount() == 1);
        CHECK(fixture.window->focusedDiv() == &menu);

        fixture.key(Key::RIGHT);
        fixture.key(Key::ENTER); // "Deep"
        CHECK(chosen == 1);
        CHECK(fixture.popupCount() == 0);
    }

    SECTION("a press outside closes the whole chain") {
        fixture.hover(*menu.rows()[1]);
        REQUIRE(fixture.popupCount() == 2);
        fixture.clickAt(790, 590);
        CHECK(fixture.popupCount() == 0);
    }
}

TEST_CASE("A disabled submenu doesn't open", "[popup][menu][keyboard]") {
    Popups fixture{};
    int  chosen = 0;
    auto more = Menu::item("More", {Menu::item("Deep", [&]() { chosen = 1; })});

    SECTION("hovered, then Right and Enter") {
        more->enabled = false;
        const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {}), more}, fixture.first);
        fixture.layout();
        fixture.hover(*menu.rows()[1]);
        CHECK(menu.highlighted() == -1);
        CHECK_FALSE(menu.rows()[1]->selected());
        fixture.key(Key::RIGHT);
        CHECK(menu.submenu() == nullptr);
        fixture.key(Key::ENTER);
        CHECK(chosen == 0);
        CHECK(fixture.popupCount() == 1);
    }

    SECTION("disabled once highlighted") {
        const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {}), more}, fixture.first);
        fixture.layout();
        fixture.key(Key::END);
        REQUIRE(menu.highlighted() == 1);
        menu.rows()[1]->enabled(false);
        for (const Key key: {Key::RIGHT, Key::ENTER, Key::SPACE}) {
            CAPTURE(key);
            fixture.key(key);
            REQUIRE(fixture.top<Menu>() == &menu);
            CHECK(fixture.window->focusedDiv() == &menu);
            CHECK(chosen == 0);
        }
        CHECK(menu.submenu() == nullptr);
        CHECK(fixture.popupCount() == 1);
    }

    SECTION("disabled while open by hover") {
        const Menu &menu = fixture.window->openMenu({more}, fixture.first);
        fixture.layout();
        fixture.hover(*menu.rows()[0]);
        const Menu *sub = menu.submenu();
        REQUIRE(sub != nullptr);
        menu.rows()[0]->enabled(false);
        fixture.key(Key::RIGHT);
        CHECK(menu.submenu() == sub);
        CHECK(fixture.window->focusedDiv() == &menu);
    }
}

TEST_CASE("Hovering a disabled row closes another's submenu, and the arrows go on from it", "[popup][menu][keyboard]") {
    Popups fixture{};
    auto disabled = Menu::item("Disabled", []() {});
    disabled->enabled = false;
    const Menu &menu = fixture.window->openMenu(
        {
            Menu::item("One", []() {}),
            Menu::item("More", {Menu::item("Deep", []() {})}),
            disabled,
            Menu::item("Four", []() {}),
        }, fixture.first
    );
    fixture.layout();
    fixture.hover(*menu.rows()[1]);
    REQUIRE(menu.submenu() != nullptr);
    fixture.hover(*menu.rows()[2]);
    CHECK(menu.submenu() == nullptr);
    CHECK(fixture.popupCount() == 1);
    CHECK(menu.highlighted() == -1);
    CHECK_FALSE(menu.rows()[1]->selected());

    SECTION("down") {
        fixture.key(Key::DOWN);
        CHECK(menu.highlighted() == 3);
    }

    SECTION("up") {
        fixture.key(Key::UP);
        CHECK(menu.highlighted() == 1);
    }

    SECTION("from the first row once the mouse has left it") {
        fixture.moveTo(790, 590);
        fixture.key(Key::DOWN);
        CHECK(menu.highlighted() == 0);
    }
}

TEST_CASE("A submenu flips to the left at the window's right edge", "[popup][menu]") {
    Popups fixture{};
    fixture.bar.justify(Justify::End);
    fixture.layout();
    const Menu &menu = fixture.window->openMenu({Menu::item("More", {Menu::item("Deep", []() {})})}, fixture.second, Side::Bottom, PopupAlign::End);
    fixture.layout();
    fixture.hover(*menu.rows()[0]);
    const Menu *sub = menu.submenu();
    REQUIRE(sub != nullptr);
    fixture.layout();
    CHECK(sub->placedSide() == Side::Left);
    CHECK(Popups::origin(*sub).first + sub->getWidth() == Popups::origin(*menu.rows()[0]).first - 4);
}

TEST_CASE("Check and radio items keep their state and the menu open", "[popup][menu]") {
    Popups fixture{};
    std::vector<bool> toggles{};
    std::string       picked{};
    auto group = std::make_shared<MenuRadioGroup>("a", [&](const std::string &value) { picked = value; });
    const MenuItems items{
        Menu::check("Check", false, [&](bool checked) { toggles.push_back(checked); }),
        Menu::radio(group, "A", "a"),
        Menu::radio(group, "B", "b"),
        Menu::item("Plain", []() {}),
    };
    const Menu &menu = fixture.window->openMenu(items, fixture.first);
    fixture.layout();
    CHECK(menu.rows()[1]->checked());
    CHECK(hasClass(*menu.rows()[1], "checked"));

    fixture.click(*menu.rows()[0]);
    fixture.click(*menu.rows()[2]);
    CHECK(fixture.popupCount() == 1);
    CHECK(toggles == std::vector<bool>{true});
    CHECK(picked == "b");
    CHECK(group->value == "b");
    CHECK(menu.rows()[0]->checked());
    CHECK_FALSE(menu.rows()[1]->checked());
    CHECK(menu.rows()[2]->checked());

    // Every row keeps the check column
    for (const MenuButton *button: menu.rows()) {
        CHECK(button->checkColumn());
    }

    // The items remember, the next menu shows it
    fixture.key(Key::ESCAPE);
    const Menu &again = fixture.window->openMenu(items, fixture.first);
    fixture.layout();
    CHECK(again.rows()[0]->checked());
    CHECK(again.rows()[2]->checked());
}

TEST_CASE("Menu bars switch menus with Left and Right", "[popup][menu][keyboard]") {
    Popups fixture{};
    auto &bar = fixture.window->appContainer().add<MenuBar>(
        MenuItems{
            Menu::item("File", {Menu::item("New", []() {})}),
            Menu::item("Edit", {Menu::item("Copy", []() {})}),
        }
    );
    fixture.layout();
    auto *file = dynamic_cast<Button *>(bar.children()[0].get()); // The bar's first trigger
    REQUIRE(file);
    fixture.click(*file);
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "New");
    fixture.key(Key::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "Copy");
    fixture.key(Key::RIGHT); // Wraps
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "New");
    CHECK(fixture.popupCount() == 1);
}

TEST_CASE("Menu bar navigation past a submenu disabled after highlighting", "[popup][menu][keyboard]") {
    Popups fixture{};
    const auto more = Menu::item("More", {Menu::item("Empty", MenuItems{})});
    auto &bar = fixture.window->appContainer().add<MenuBar>(
        MenuItems{
            Menu::item("File", {Menu::item("New", []() {})}),
            Menu::item("Edit", {Menu::item("Copy", []() {}), more}),
            Menu::item("View", {Menu::item("Zoom", []() {})}),
        }
    );
    fixture.layout();
    fixture.click(*bar.children()[1]);
    const Menu *edit = fixture.top<Menu>();
    REQUIRE(edit != nullptr);
    fixture.key(Key::END);
    REQUIRE(edit->highlighted() == 1);

    const auto checkNeighbor = [&](const std::string &label) {
        const Menu *menu = fixture.top<Menu>();
        REQUIRE(menu != nullptr);
        REQUIRE_FALSE(menu->rows().empty());
        CHECK(menu->rows()[0]->menuItem()->label == label);
        CHECK(fixture.window->focusedDiv() == menu);
        CHECK(fixture.popupCount() == 1);
    };

    SECTION("Right opens the next menu") {
        edit->rows()[1]->enabled(false);
        fixture.key(Key::RIGHT);
        checkNeighbor("Zoom");
    }
    SECTION("Right also closes the submenu opened by hovering") {
        fixture.hover(*edit->rows()[1]);
        REQUIRE(edit->submenu() != nullptr);
        REQUIRE(fixture.window->focusedDiv() == edit);
        edit->rows()[1]->enabled(false);
        fixture.key(Key::RIGHT);
        checkNeighbor("Zoom");
    }
    SECTION("Left opens the previous menu") {
        edit->rows()[1]->enabled(false);
        fixture.key(Key::LEFT);
        checkNeighbor("New");
    }
    SECTION("Right enters an enabled submenu") {
        fixture.key(Key::RIGHT);
        const Menu *sub = fixture.top<Menu>();
        REQUIRE(sub != nullptr);
        REQUIRE(sub->owner() == edit);
        REQUIRE(fixture.window->focusedDiv() == sub);
        REQUIRE(sub->highlighted() == 0);

        SECTION("Right past its disabled row opens the next menu") {
            sub->rows()[0]->enabled(false);
            fixture.key(Key::RIGHT);
            checkNeighbor("Zoom");
        }
        SECTION("Right enters even an empty submenu") {
            fixture.key(Key::RIGHT);
            const Menu *empty = fixture.top<Menu>();
            REQUIRE(empty != nullptr);
            REQUIRE(empty->owner() == sub);
            CHECK(fixture.window->focusedDiv() == empty);
            CHECK(empty->highlighted() == -1);
        }
    }
}

TEST_CASE("A context menu opens at a point, inside the window", "[popup][menu]") {
    Popups fixture{};
    const Menu &menu = fixture.window->openContextMenu({Menu::item("One", []() {}), Menu::item("Two", []() {})}, 790, 590);
    fixture.layout();
    CHECK(hasClass(menu, "context"));
    const auto [x, y] = Popups::origin(menu);
    CHECK(x + menu.getWidth() <= 800 - 12);
    CHECK(y + menu.getHeight() <= 590); // Flipped above the point
}

// endregion

// region Data containers

namespace {
    /**
     * The menu bar's triggers' labels
     */
    std::vector<std::string> labels(const Div &bar) {
        std::vector<std::string> list{};
        for (const auto &child: bar.children()) {
            list.push_back(dynamic_cast<const Button &>(*child).label());
        }
        return list;
    }

    Button &triggerAt(const Div &bar, const std::size_t index) {
        return dynamic_cast<Button &>(*bar.children().at(index));
    }

    MenuItems barItems(const std::vector<std::string> &names) {
        MenuItems items{};
        for (const auto &name: names) {
            items.push_back(Menu::item(name, {Menu::item("In " + name, []() {})}));
        }
        return items;
    }

    using Labels = std::vector<std::string>;

    void checkBarMenu(const Popups &fixture, const MenuBar &bar, const std::size_t index) {
        const auto &trigger = triggerAt(bar, index);
        const auto *menu    = fixture.top<Menu>();
        CAPTURE(trigger.label());
        REQUIRE(menu);
        REQUIRE(menu->rows().size() == 1);
        CHECK(menu->rows()[0]->menuItem()->label == "In " + trigger.label());
        CHECK(menu->anchorDiv() == &trigger);
        CHECK(menu->side() == Side::Bottom);
        CHECK(fixture.popupCount() == 1);
        for (std::size_t i = 0; i < bar.children().size(); ++i) {
            CHECK(triggerAt(bar, i).selected() == (i == index));
        }
    }
}

TEST_CASE("Menu bar arrows follow the triggers even when some items make no button", "[popup][menu][keyboard][data]") {
    Popups fixture{};
    auto   items = barItems({"File", "Edit", "View"});
    SECTION("a separator between menus") { items.insert(items.begin() + 1, Menu::separator()); }
    SECTION("a leading separator") { items.insert(items.begin(), Menu::separator()); }
    SECTION("a trailing separator") { items.push_back(Menu::separator()); }
    SECTION("consecutive separators") { items.insert(items.begin() + 1, {Menu::separator(), Menu::separator()}); }
    SECTION("a group label, a check and a radio item") {
        items.insert(items.begin() + 1, {
            Menu::group("Options"), Menu::check("Show", true), Menu::radio(std::make_shared<MenuRadioGroup>(), "One", "1")
        });
    }

    auto &bar = fixture.window->appContainer().add<MenuBar>(items);
    fixture.layout();
    REQUIRE(labels(bar) == Labels{"File", "Edit", "View"});
    fixture.click(triggerAt(bar, 0));
    checkBarMenu(fixture, bar, 0);
    for (const auto index: {1u, 2u, 0u}) { // Right wraps from View to File
        fixture.key(Key::RIGHT);
        checkBarMenu(fixture, bar, index);
    }
    for (const auto index: {2u, 1u, 0u}) { // Left wraps from File to View
        fixture.key(Key::LEFT);
        checkBarMenu(fixture, bar, index);
    }
}

TEST_CASE("Menu bar arrows skip buttons that don't open menus", "[popup][menu][keyboard][data]") {
    Popups fixture{};
    int    calls = 0;
    auto   items = barItems({"File", "Edit"});
    auto   &bar  = fixture.window->appContainer().add<MenuBar>(items);
    fixture.layout();

    SECTION("a command between menus") {
        items.insert(items.begin() + 1, Menu::item("Reload", [&]() { ++calls; }));
        bar.data(items);
    }
    SECTION("a button the app inserted through Div") {
        static_cast<Div &>(bar).add(1, std::make_shared<Button>("Extra", [&]() { ++calls; }));
    }
    fixture.layout();
    fixture.click(triggerAt(bar, 0));
    fixture.key(Key::RIGHT);
    checkBarMenu(fixture, bar, 2);
    fixture.key(Key::LEFT);
    checkBarMenu(fixture, bar, 0);
    CHECK(calls == 0);
}

TEST_CASE("Menu bar arrows leave a lone menu open", "[popup][menu][keyboard][data]") {
    Popups fixture{};
    auto   items = barItems({"File"});
    items.push_back(Menu::separator());
    items.push_back(Menu::item("Reload", []() {}));
    auto &bar = fixture.window->appContainer().add<MenuBar>(items);
    fixture.layout();
    fixture.click(triggerAt(bar, 0));
    REQUIRE(fixture.top<Menu>());
    const auto menu = fixture.top<Menu>()->shared_from_this();
    for (const auto key: {Key::LEFT, Key::RIGHT}) {
        fixture.key(key);
        CHECK(fixture.top<Menu>() == menu.get());
        checkBarMenu(fixture, bar, 0);
    }
}

TEST_CASE("Menu bar arrows use the displayed triggers until replacement data is laid out", "[popup][menu][keyboard][data]") {
    Popups fixture{};
    auto   &bar = fixture.window->appContainer().add<MenuBar>(barItems({"File", "Edit"}));
    fixture.layout();
    fixture.click(triggerAt(bar, 0));

    auto items = barItems({"View", "Help"});
    items.insert(items.begin() + 1, Menu::separator());
    bar.data(items);
    fixture.window->handleKeyPress(Key::RIGHT, Mod{}); // Before the style pass rebuilds the bar
    checkBarMenu(fixture, bar, 1);
    fixture.layout();
    CHECK(fixture.popupCount() == 0);
    REQUIRE(labels(bar) == Labels{"View", "Help"});
    fixture.click(triggerAt(bar, 0));
    fixture.key(Key::RIGHT);
    checkBarMenu(fixture, bar, 1);
}

TEST_CASE("A menu bar has its triggers for the frame that shows its data", "[menu][data][frames]") {
    Popups fixture{};
    auto   &app = fixture.window->appContainer();

    // One frame's styles and layout, before its paint
    const auto frame = [&fixture]() { fixture.window->updateStylesAndLayout(); };
    const auto shows = [](const Div &bar, const Labels &expected) {
        REQUIRE(labels(bar) == expected);
        for (const auto &child: bar.children()) {
            CHECK(child->getWidth() > 0);
            CHECK(child->getHeight() > 0);
        }
    };

    SECTION("added to a window") {
        auto &bar = app.add<MenuBar>(barItems({"File", "Edit"}));
        frame();
        shows(bar, {"File", "Edit"});
    }

    SECTION("given data before it is in a window") {
        auto parent = std::make_shared<Div>();
        auto &bar   = parent->add<MenuBar>(barItems({"File"}));
        bar.data(barItems({"File", "Edit"}));
        app.add(parent);
        frame();
        shows(bar, {"File", "Edit"});
    }

    SECTION("given data out of the window it was in") {
        auto bar = std::make_shared<MenuBar>(barItems({"File"}));
        app.add(bar);
        frame();
        app.remove(bar);
        bar->data(barItems({"Edit", "View"}));
        frame();
        app.add(bar);
        frame();
        shows(*bar, {"Edit", "View"});
    }

    SECTION("given data in an idle window, which then idles again") {
        auto &bar = app.add<MenuBar>(barItems({"File"}));
        fixture.layout();
        REQUIRE_FALSE(fixture.window->needsFrame());
        bar.data(barItems({"Edit", "View"}));
        CHECK(fixture.window->needsFrame());
        frame();
        shows(bar, {"Edit", "View"});
        CHECK_FALSE(fixture.window->needsFrame());

        bar.data(MenuItems{});
        CHECK(fixture.window->needsFrame());
        frame();
        CHECK(bar.children().empty());
        CHECK_FALSE(fixture.window->needsFrame());
    }

    SECTION("given data by the frame's own callbacks") {
        auto &bar = app.add<MenuBar>(barItems({"File"}));
        fixture.layout();
        app.onResize([&bar]() { bar.data(barItems({"Edit", "View"})); });
        app.width(700); // Laid out, and so told, in the frame
        frame();
        if (fixture.window->needsFrame()) {
            frame(); // Set too late in that one
        }
        shows(bar, {"Edit", "View"});
        CHECK_FALSE(fixture.window->needsFrame());
    }
}

TEST_CASE("A data container builds its children once for the data set since the last frame", "[data][frames]") {
    Popups      fixture{};
    int         built = 0;
    std::string made{};
    auto container = std::make_shared<DataContainer<std::string>>(
        std::vector<std::string>{"a"},
        [&](const std::string &item) {
            ++built;
            made += item;
            return std::make_shared<Div>();
        }
    );
    CHECK(built == 0); // A subclass may not be constructed yet
    fixture.window->appContainer().add(container);
    fixture.layout();
    CHECK(made == "a");

    container->data({"b"});
    container->data({"c", "d"});
    fixture.layout();
    CHECK(made == "acd");
    CHECK(built == 3);

    container->data({"c", "d"}); // The same: nothing to build
    CHECK_FALSE(fixture.window->needsFrame());
    fixture.layout();
    CHECK(built == 3);
}

TEST_CASE("Removing a menu bar closes its menu before the next layout", "[popup][menu]") {
    Popups fixture{};
    auto   &app   = fixture.window->appContainer();
    auto   parent = std::make_shared<Div>();
    auto   bar    = std::make_shared<MenuBar>(barItems({"File", "Edit"}));
    app.add(parent);
    parent->add(bar);
    fixture.layout();
    int closed = 0;
    fixture.window->onMenuClose([&]() { ++closed; });
    fixture.click(triggerAt(*bar, 0));
    REQUIRE(triggerAt(*bar, 0).selected());
    REQUIRE(fixture.top<Menu>());
    const auto menu = std::static_pointer_cast<Menu>(fixture.top<Menu>()->shared_from_this());

    const auto checkClosed = [&]() {
        CHECK_FALSE(menu->isOpen());
        CHECK_FALSE(menu->navigatedOut);
        CHECK(closed == 1);
        CHECK_FALSE(triggerAt(*bar, 0).selected());
        CHECK_FALSE(triggerAt(*bar, 1).selected());
    };
    const auto checkReattached = [&](Popups &destination) {
        destination.layout();
        destination.hover(triggerAt(*bar, 1));
        CHECK_FALSE(destination.top<Menu>());
        destination.click(triggerAt(*bar, 0));
        REQUIRE(destination.top<Menu>());
        CHECK(destination.top<Menu>()->anchorDiv() == &triggerAt(*bar, 0));
        CHECK(triggerAt(*bar, 0).selected());
    };

    SECTION("reattached after the overlay has checked the anchor") {
        parent->remove(bar);
        checkClosed();
        fixture.layout();
        parent->add(bar);
        fixture.layout();
        fixture.click(triggerAt(*bar, 0)); // The first click on the same trigger opens it
        REQUIRE(fixture.top<Menu>());
        CHECK(triggerAt(*bar, 0).selected());
    }
    SECTION("reattached in the same frame") {
        parent->remove(bar);
        checkClosed();
        parent->add(bar);
        checkReattached(fixture);
    }
    SECTION("its ancestor leaves") {
        app.remove(parent);
        checkClosed();
        fixture.layout();
        app.add(parent);
        checkReattached(fixture);
    }
    SECTION("moved to another window") {
        Popups other{};
        other.window->appContainer().add(bar);
        checkClosed();
        checkReattached(other);
        fixture.layout();
        CHECK(triggerAt(*bar, 0).selected());
    }
    SECTION("destroyed while the old menu is still held") {
        std::weak_ptr<MenuBar> weak = bar;
        parent->remove(bar);
        checkClosed();
        bar.reset();
        CHECK(weak.expired());
        fixture.click(fixture.first);
        CHECK(fixture.firstClicks == 1);
    }
    SECTION("a separate menu is open on the overlay") {
        auto &other = fixture.window->overlay().open<Menu>(barItems({"Other"}));
        parent->remove(bar);
        checkClosed();
        CHECK(fixture.top<Menu>() == &other);
    }
    fixture.layout();
    CHECK(closed == 1);
}

TEST_CASE("Removing a menu bar from menuOpened leaves it closed", "[popup][menu]") {
    Popups fixture{};
    auto   &app = fixture.window->appContainer();
    auto   bar  = std::make_shared<MenuBar>(barItems({"File", "Edit"}));
    app.add(bar);
    fixture.layout();
    int closed = 0;
    fixture.window->onMenuClose([&]() { ++closed; });
    fixture.window->onMenuOpen([&]() { app.remove(bar); });
    triggerAt(*bar, 0).click(); // No layout to notice a missing anchor
    CHECK_FALSE(fixture.top<Menu>());
    CHECK(closed == 1);
    CHECK_FALSE(triggerAt(*bar, 0).selected());
    app.add(bar);
    fixture.layout();
    fixture.hover(triggerAt(*bar, 1));
    CHECK_FALSE(fixture.top<Menu>());
    CHECK(closed == 1);
}

TEST_CASE("A menu bar given data by its open menu closes it and starts over", "[popup][menu][data]") {
    Popups  fixture{};
    MenuBar *bar  = nullptr;
    int     calls = 0;
    // A check item leaves its menu open
    const auto toggled = [&](const bool /*checked*/) {
        bar->data(barItems({"Edit", "View"}));
        ++calls;
    };
    bar = &fixture.window->appContainer().add<MenuBar>(
        MenuItems{Menu::item("File", {Menu::check("Advanced", false, toggled)}), Menu::item("Help", []() {})}
    );
    fixture.layout();
    fixture.click(triggerAt(*bar, 0));
    REQUIRE(fixture.top<Menu>() != nullptr);

    SECTION("chosen with the mouse") { fixture.click(*fixture.top<Menu>()->rows()[0]); }

    SECTION("chosen with the keyboard") {
        fixture.key(Key::DOWN);
        fixture.key(Key::ENTER);
    }

    CHECK(calls == 1);
    CHECK(fixture.popupCount() == 0); // Its trigger is gone
    REQUIRE(labels(*bar) == Labels{"Edit", "View"});
    CHECK_FALSE(triggerAt(*bar, 0).selected());

    // No menu is open for the bar: hovering doesn't open one, a click does, then hovering switches
    fixture.hover(triggerAt(*bar, 1));
    CHECK(fixture.popupCount() == 0);
    fixture.click(triggerAt(*bar, 0));
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "In Edit");
    fixture.key(Key::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "In View");
}

TEST_CASE("A menu bar's focused trigger passes the focus to the one that takes its place", "[menu][data][focus]") {
    Popups  fixture{};
    MenuBar *bar = nullptr;
    bar = &fixture.window->appContainer().add<MenuBar>(MenuItems{
        Menu::item("File", {Menu::item("New", []() {})}),
        Menu::item("Reload", [&bar]() { bar->data(barItems({"Edit", "View", "Help"})); }),
    });
    fixture.layout();
    fixture.window->requestFocus(&triggerAt(*bar, 1), true);

    SECTION("from its own click, with its ring") {
        fixture.key(Key::ENTER);
        REQUIRE(labels(*bar) == Labels{"Edit", "View", "Help"});
        CHECK(fixture.window->focusedDiv() == &triggerAt(*bar, 1));
        CHECK(triggerAt(*bar, 1).hasFocus());
        CHECK(fixture.window->focusVisible());
        fixture.key(Key::TAB); // On from there
        CHECK(triggerAt(*bar, 2).hasFocus());
    }

    SECTION("none does: the bar keeps it") {
        bar->data(barItems({"Edit"}));
        fixture.layout();
        CHECK(fixture.window->focusedDiv() == bar);
    }
}

TEST_CASE("Tabs are built before one is selected", "[data][tabs]") {
    Popups fixture{};
    auto   &tabs = fixture.window->appContainer().add<Tabs<>>(
        std::vector<std::string>{"One", "Two"}, [](const std::string &name) { return name; }
    );
    fixture.window->updateStylesAndLayout();
    REQUIRE(labels(tabs) == Labels{"One", "Two"});
    CHECK_FALSE(triggerAt(tabs, 0).selected());
    CHECK_FALSE(triggerAt(tabs, 1).selected());
    tabs.select("Two");
    CHECK_FALSE(triggerAt(tabs, 0).selected());
    CHECK(triggerAt(tabs, 1).selected());
}

namespace {
    std::shared_ptr<Tabs<>> makeTabs(const Labels &names, Tabs<>::TabChanged changed = nullptr) {
        return std::make_shared<Tabs<>>(names, [](const std::string &name) { return name; }, std::move(changed));
    }

    /**
     * The labels of the tabs that show as selected
     */
    Labels selectedTabs(const Tabs<> &tabs) {
        Labels selected{};
        for (std::size_t i = 0; i < tabs.children().size(); ++i) {
            if (const auto &tab = triggerAt(tabs, i); tab.selected()) {
                selected.push_back(tab.label());
            }
        }
        return selected;
    }
}

TEST_CASE("Tabs given the data they have keep their selection and show the next", "[data][tabs]") {
    Popups       fixture{};
    const Labels names{"One", "Two", "Three"};
    const auto   tabs = makeTabs(names);

    SECTION("once built") {
        fixture.window->appContainer().add(tabs);
        fixture.layout();
        tabs->select("Two");
        const auto *second = &triggerAt(*tabs, 1);

        tabs->data(names);
        CHECK(selectedTabs(*tabs) == Labels{"Two"});
        tabs->select("Three");
        CHECK(selectedTabs(*tabs) == Labels{"Three"});
        fixture.layout();
        CHECK(selectedTabs(*tabs) == Labels{"Three"});
        CHECK(&triggerAt(*tabs, 1) == second); // Not built again

        fixture.click(triggerAt(*tabs, 0));
        CHECK(selectedTabs(*tabs) == Labels{"One"});
    }

    SECTION("before they are built") {
        tabs->select("Two");
        tabs->data(names);
        fixture.window->appContainer().add(tabs);
        fixture.layout();
        CHECK(selectedTabs(*tabs) == Labels{"Two"});
        tabs->select("Three");
        CHECK(selectedTabs(*tabs) == Labels{"Three"});
    }

    SECTION("while other data waits to be built") {
        fixture.window->appContainer().add(tabs);
        fixture.layout();
        tabs->data({"Four", "Five"}).select("Five");
        tabs->data({"Four", "Five"});
        fixture.layout();
        REQUIRE(labels(*tabs) == Labels{"Four", "Five"});
        CHECK(selectedTabs(*tabs) == Labels{"Five"});
    }
}

TEST_CASE("Tabs given other data start over with nothing selected", "[data][tabs]") {
    Popups       fixture{};
    const Labels names{"One", "Two"};
    const auto   tabs = makeTabs(names);
    fixture.window->appContainer().add(tabs);
    fixture.layout();
    tabs->select("Two");

    SECTION("other data") {
        tabs->data({"Two", "Three", "Four"});
        fixture.layout();
        REQUIRE(labels(*tabs) == Labels{"Two", "Three", "Four"});
        CHECK(selectedTabs(*tabs).empty());
        tabs->select("Three");
        CHECK(selectedTabs(*tabs) == Labels{"Three"});
    }

    SECTION("other data, then what they had, before the next frame") {
        tabs->data({"Three"});
        tabs->data(names);

        SECTION("selected after the frame") {
            fixture.layout();
            CHECK(selectedTabs(*tabs).empty());
            tabs->select("One");
        }

        SECTION("selected before the frame") {
            tabs->select("One");
            fixture.layout();
        }

        REQUIRE(labels(*tabs) == Labels{"One", "Two"});
        CHECK(selectedTabs(*tabs) == Labels{"One"});
        fixture.click(triggerAt(*tabs, 1));
        CHECK(selectedTabs(*tabs) == Labels{"Two"});
    }
}

TEST_CASE("Tabs can be given data by a tab's own callback", "[data][tabs]") {
    Popups     fixture{};
    Labels     next{};
    int        calls   = 0;
    Tabs<>     *target = nullptr;
    const auto tabs    = makeTabs({"One", "Two", "Three"}, [&](const std::string & /*name*/) {
        ++calls;
        target->data(next);
    });
    target = tabs.get();
    fixture.window->appContainer().add(tabs);
    fixture.layout();

    SECTION("the data they have") {
        next = {"One", "Two", "Three"};
        fixture.click(triggerAt(*tabs, 1));
        CHECK(selectedTabs(*tabs) == Labels{"Two"});
        fixture.click(triggerAt(*tabs, 2));
        CHECK(selectedTabs(*tabs) == Labels{"Three"});
        CHECK(calls == 2);
        fixture.click(triggerAt(*tabs, 2)); // Selected already
        CHECK(calls == 2);
    }

    SECTION("other data") {
        next = {"Four", "Five"};
        fixture.click(triggerAt(*tabs, 1));
        fixture.layout();
        REQUIRE(labels(*tabs) == Labels{"Four", "Five"});
        CHECK(selectedTabs(*tabs).empty());
        fixture.click(triggerAt(*tabs, 1)); // The data they have, now
        CHECK(selectedTabs(*tabs) == Labels{"Five"});
        CHECK(calls == 2);
    }
}

// endregion

// region Context menus

namespace {
    /**
     * An area with a context menu of three items (the first disabled), holding a button with one of its own
     */
    struct ContextMenus : Popups {
        Div    &area{window->appContainer().add<Div>()};
        Button &inner{area.add<Button>("Inner")};
        int    chosen{0};

        ContextMenus() {
            auto disabled = Menu::item("Undo", []() {});
            disabled->enabled = false;
            area.size(300, 200).padding(20).focusEnabled(true);
            area.contextMenu({disabled, Menu::item("Copy", [this]() { ++chosen; }), Menu::item("Paste", []() {})});
            layout();
        }

        [[nodiscard]] Menu *menu() const { return top<Menu>(); }
    };
}

TEST_CASE("A right press opens a div's context menu where it pressed", "[popup][menu][context]") {
    ContextMenus fixture{};
    const auto [areaX, areaY] = Popups::origin(fixture.area);
    const int x = areaX + 250;
    const int y = areaY + 150;
    fixture.press(x, y, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    CHECK(hasClass(*fixture.menu(), "context"));
    CHECK(fixture.menu()->rows().size() == 3);
    CHECK(fixture.menu()->highlighted() == -1); // From the mouse: nothing highlighted
    const auto [menuX, menuY] = Popups::origin(*fixture.menu());
    CHECK(menuX == x);
    CHECK(menuY == y);
    fixture.release(x, y, MouseButton::RIGHT);
    CHECK(fixture.menu() != nullptr); // The release doesn't choose or close

    // A left press does nothing of the kind, and no right press outside opens one
    fixture.key(Key::ESCAPE);
    REQUIRE(fixture.menu() == nullptr);
    fixture.clickAt(x, y);
    CHECK(fixture.menu() == nullptr);
    const auto [firstX, firstY] = Popups::center(fixture.first);
    fixture.press(firstX, firstY, MouseButton::RIGHT);
    CHECK(fixture.menu() == nullptr);
}

TEST_CASE("The deepest div with a context menu opens its own", "[popup][menu][context]") {
    ContextMenus fixture{};
    fixture.inner.contextMenu({Menu::item("Rename", []() {})});
    const auto [x, y] = Popups::center(fixture.inner);
    fixture.press(x, y, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    REQUIRE(fixture.menu()->rows().size() == 1);
    CHECK(fixture.menu()->rows()[0]->menuItem()->label == "Rename");
}

TEST_CASE("A disabled div with a context menu opens neither its menu nor its parent's", "[popup][menu][context][disabled]") {
    ContextMenus fixture{};
    fixture.inner.contextMenu({Menu::item("Rename", [] {})});
    fixture.window->requestFocus(&fixture.inner, true);
    fixture.inner.enabled(false);
    fixture.layout();
    REQUIRE(fixture.inner.hasFocus()); // Disabled after it took the focus
    const auto [x, y] = Popups::center(fixture.inner);

    SECTION("right press") {
        fixture.press(x, y, MouseButton::RIGHT);
    }
    SECTION("right release") {
        fixture.window->contextMenuOnRelease(true);
        fixture.press(x, y, MouseButton::RIGHT);
        fixture.release(x, y, MouseButton::RIGHT);
    }
    SECTION("long press") {
        fixture.window->handleTouchPress(x, y, 0ms);
        fixture.window->updateGestures(Window::longPressDelay);
        fixture.layout();
        fixture.window->handleTouchRelease(x, y, Window::longPressDelay + 100ms);
    }
    SECTION("Menu key") {
        fixture.key(Key::MENU);
    }
    SECTION("Shift+F10") {
        fixture.key(Key::F10, Mod{.shift = true});
    }
    CHECK(fixture.menu() == nullptr);
}

TEST_CASE("A right press elsewhere while a context menu is open opens it there", "[popup][menu][context]") {
    ContextMenus fixture{};
    fixture.inner.contextMenu({Menu::item("Rename", []() {})});
    const auto [areaX, areaY] = Popups::origin(fixture.area);
    fixture.press(areaX + 250, areaY + 150, MouseButton::RIGHT);
    fixture.release(areaX + 250, areaY + 150, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);

    // Elsewhere in the same div: closed, and open again at the new point
    fixture.press(areaX + 150, areaY + 170, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    CHECK(fixture.window->overlay().popups().size() == 1);
    const auto [menuX, menuY] = Popups::origin(*fixture.menu());
    CHECK(menuX == areaX + 150);
    CHECK(menuY == areaY + 170);
    fixture.release(areaX + 150, areaY + 170, MouseButton::RIGHT);
    CHECK(fixture.menu() != nullptr); // Its release doesn't close it

    // On another div with a menu of its own: that one opens
    const auto [innerX, innerY] = Popups::center(fixture.inner);
    fixture.press(innerX, innerY, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    REQUIRE(fixture.menu()->rows().size() == 1);
    CHECK(fixture.menu()->rows()[0]->menuItem()->label == "Rename");
    fixture.release(innerX, innerY, MouseButton::RIGHT);

    // Where nothing has one: only closed, and the press reaches what is there
    const auto [firstX, firstY] = Popups::center(fixture.first);
    int pressed = 0;
    fixture.first.onMousePress([&]() { ++pressed; });
    fixture.press(firstX, firstY, MouseButton::RIGHT);
    CHECK(fixture.menu() == nullptr);
    CHECK(pressed == 1);
    fixture.release(firstX, firstY, MouseButton::RIGHT);

    // A left press outside still only closes it
    fixture.press(areaX + 250, areaY + 150, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    fixture.clickAt(firstX, firstY);
    CHECK(fixture.menu() == nullptr);
    CHECK(fixture.firstClicks == 0);
}

TEST_CASE("The window can answer a context press when no modal popup remains", "[popup][menu][context]") {
    const bool onRelease = GENERATE(false, true);
    CAPTURE(onRelease);
    Popups fixture{};
    auto  &window = *fixture.window;
    window.contextMenuOnRelease(onRelease).contextMenu({Menu::item("Window", [] {})});
    const auto checkWindowMenu = [&](const Div &target) {
        const auto [x, y] = Popups::center(target);
        fixture.press(x, y, MouseButton::RIGHT);
        CHECK((fixture.top<Menu>() == nullptr) == onRelease);
        fixture.release(x, y, MouseButton::RIGHT);
        REQUIRE(fixture.top<Menu>() != nullptr);
        CHECK(fixture.top<Menu>()->rows().at(0)->menuItem()->label == "Window");
    };
    SECTION("no popup") {
        checkWindowMenu(fixture.first);
    }
    SECTION("over a non-modal toast") {
        auto &toast = window.toast({.title = "Saved"});
        fixture.layout();
        checkWindowMenu(toast);
    }
    SECTION("through a tooltip") {
        auto &tip = window.overlay().open<Tooltip>("Tip").anchor(400, 300).dismissOnOutsidePress(false);
        fixture.layout();
        checkWindowMenu(tip);
    }
    SECTION("outside a menu that passes the right press on") {
        window.openMenu({Menu::item("Old", [] {})}, 400, 300);
        fixture.layout();
        checkWindowMenu(fixture.first);
    }
}

TEST_CASE("A menu keeps unanswered context presses from the window", "[popup][menu][context]") {
    Popups fixture{};
    fixture.window->contextMenu({Menu::item("Window", [] {})});
    auto &bar = fixture.window->appContainer().add<MenuBar>(MenuItems{
        Menu::item("File", {Menu::item("New", {Menu::item("Document", [] {})})})
    });
    fixture.layout();
    auto &trigger = triggerAt(bar, 0);
    fixture.click(trigger);
    const auto *menu = fixture.top<Menu>();
    REQUIRE(menu != nullptr);
    const auto press = [&](const Div &target) {
        const auto [x, y] = Popups::center(target);
        fixture.press(x, y, MouseButton::RIGHT);
    };
    const auto staysOpen = [&](const Div &target) {
        const auto original = fixture.top<Menu>()->shared_from_this();
        press(target);
        CHECK(fixture.top<Menu>() == original.get());
    };
    SECTION("on the menu") {
        staysOpen(*menu->rows().at(0));
    }
    SECTION("on its non-modal submenu") {
        fixture.hover(*menu->rows().at(0));
        REQUIRE(menu->submenu() != nullptr);
        staysOpen(*menu->submenu()->rows().at(0));
    }
    SECTION("on the pass-through trigger") {
        staysOpen(trigger);
    }
    SECTION("the trigger can still answer") {
        trigger.contextMenu({Menu::item("Trigger", [] {})});
        press(trigger);
        REQUIRE(fixture.top<Menu>() != nullptr);
        CHECK(fixture.top<Menu>()->rows().at(0)->menuItem()->label == "Trigger");
    }
}

TEST_CASE("On the right button's press by default, on its release as on Windows", "[popup][menu][context]") {
    #ifdef _WIN32
    CHECK(std::make_shared<Window>("default")->contextMenuOnRelease());
    #else
    CHECK_FALSE(std::make_shared<Window>("default")->contextMenuOnRelease());
    #endif
    ContextMenus fixture{};
    fixture.window->contextMenuOnRelease(true);
    const auto [areaX, areaY] = Popups::origin(fixture.area);
    int requests = 0;
    int released = 0;
    fixture.area.onMouseRelease([&]() { ++released; });
    fixture.area.onContextMenuRequest([&]() {
        ++requests;
        if (requests == 1) {
            CHECK(released == 1); // After the release's signals
        }
    });
    fixture.press(areaX + 250, areaY + 150, MouseButton::RIGHT);
    CHECK(fixture.menu() == nullptr);
    fixture.release(areaX + 260, areaY + 160, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    CHECK(requests == 1);
    const auto [menuX, menuY] = Popups::origin(*fixture.menu());
    CHECK(menuX == areaX + 260); // Where it was released
    CHECK(menuY == areaY + 160);

    // Elsewhere: the press closes it, the release opens it again there
    fixture.press(areaX + 150, areaY + 170, MouseButton::RIGHT);
    CHECK(fixture.menu() == nullptr);
    fixture.release(areaX + 150, areaY + 170, MouseButton::RIGHT);
    REQUIRE(fixture.menu() != nullptr);
    CHECK(requests == 2);
    fixture.key(Key::ESCAPE);

    // A touch long press still opens it while held, the keyboard on its key
    fixture.window->handleTouchPress(static_cast<float>(areaX + 250), static_cast<float>(areaY + 150), 0ms);
    fixture.window->updateGestures(Window::longPressDelay);
    fixture.layout();
    CHECK(fixture.menu() != nullptr);
    fixture.window->handleTouchRelease(static_cast<float>(areaX + 250), static_cast<float>(areaY + 150), Window::longPressDelay + 100ms);
    fixture.layout();
    CHECK(fixture.menu() != nullptr);
    CHECK(requests == 3);
    fixture.key(Key::ESCAPE);
    fixture.window->requestFocus(&fixture.area, true);
    fixture.key(Key::MENU);
    CHECK(fixture.menu() != nullptr);
    CHECK(requests == 4);
}

TEST_CASE("Control and the left button is the right one on macOS", "[popup][menu][context]") {
    ContextMenus fixture{};
    #ifdef __APPLE__
    CHECK(fixture.window->ctrlClickIsRightClick());
    #else
    CHECK_FALSE(fixture.window->ctrlClickIsRightClick());
    #endif
    const auto [areaX, areaY]   = Popups::origin(fixture.area);
    const auto [firstX, firstY] = Popups::center(fixture.first);
    std::vector<MouseButton> buttons{};
    fixture.first.onMouseButtonChange([&](const MouseEvent &event) { buttons.push_back(event.button); });
    const auto ctrlClick = [&](int x, int y, Mod mod) {
        fixture.window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = MouseButton::LEFT, .down = true, .modifiers = mod});
        fixture.layout();
        // Control may go up first: the release is still the right button's
        fixture.window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = MouseButton::LEFT, .down = false});
        fixture.layout();
    };

    // Off: a left click with Control
    fixture.window->ctrlClickIsRightClick(false);
    ctrlClick(firstX, firstY, Mod{.ctrl = true});
    CHECK(fixture.firstClicks == 1);
    CHECK(buttons == std::vector{MouseButton::LEFT, MouseButton::LEFT});

    // On: a right press and release, no click, the context menu
    fixture.window->ctrlClickIsRightClick(true);
    buttons.clear();
    ctrlClick(firstX, firstY, Mod{.ctrl = true});
    CHECK(fixture.firstClicks == 1);
    CHECK(buttons == std::vector{MouseButton::RIGHT, MouseButton::RIGHT});
    ctrlClick(areaX + 250, areaY + 150, Mod{.ctrl = true});
    REQUIRE(fixture.menu() != nullptr);
    const auto [menuX, menuY] = Popups::origin(*fixture.menu());
    CHECK(menuX == areaX + 250);
    CHECK(menuY == areaY + 150);
    fixture.key(Key::ESCAPE);

    // With another modifier, it stays the left button
    buttons.clear();
    ctrlClick(firstX, firstY, Mod{.shift = true, .ctrl = true});
    CHECK(fixture.firstClicks == 2);
    CHECK(buttons == std::vector{MouseButton::LEFT, MouseButton::LEFT});
    CHECK(fixture.menu() == nullptr);
}

TEST_CASE("An empty context menu removes it", "[popup][menu][context]") {
    ContextMenus fixture{};
    fixture.area.contextMenu({});
    CHECK(!fixture.area.contextMenuRequested.hasSubscriptions());
    const auto [x, y] = Popups::center(fixture.area);
    fixture.press(x + 100, y, MouseButton::RIGHT);
    CHECK(fixture.menu() == nullptr);
}

TEST_CASE("The Menu key and Shift+F10 open the focused div's context menu at its first item", "[popup][menu][context][keyboard]") {
    ContextMenus fixture{};
    fixture.window->requestFocus(&fixture.area, false); // Even after a click: the keyboard asked for it
    fixture.key(Key::MENU);
    REQUIRE(fixture.menu() != nullptr);
    CHECK(fixture.menu()->highlighted() == 1); // The first that can be chosen: Undo is disabled
    CHECK(fixture.menu()->hasFocus());
    CHECK(fixture.window->focusVisible());
    const auto [menuX, menuY]     = Popups::origin(*fixture.menu());
    const auto [centerX, centerY] = Popups::center(fixture.area);
    CHECK(menuX == centerX);
    CHECK(menuY == centerY);

    fixture.key(Key::ENTER);
    CHECK(fixture.chosen == 1);
    CHECK(fixture.menu() == nullptr);
    CHECK(fixture.area.hasFocus()); // The focus came back

    fixture.key(Key::F10, Mod{.shift = true});
    CHECK(fixture.menu() != nullptr);
}

TEST_CASE("Keyboard context menu requests stay in the popup that traps the focus", "[popup][menu][context][keyboard]") {
    const Key key = GENERATE(Key::MENU, Key::F10);
    const Mod mod{.shift = key == Key::F10};
    INFO((key == Key::MENU ? "Menu" : "Shift+F10"));
    Popups fixture{};
    int    appKeys = 0;
    fixture.window->contextMenu({Menu::item("Window", [] {})});
    fixture.window->onKeyPress([&] { ++appKeys; });

    SECTION("a dialog still gets the keys when nothing in it has a context menu") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Dialog");
        int   dialogKeys = 0;
        dialog.onKeyPress([&] { ++dialogKeys; });
        fixture.layout();
        REQUIRE(dialog.hasFocus());

        fixture.key(key, mod);
        CHECK(fixture.top<Menu>() == nullptr);
        CHECK(dialogKeys == 1);
    }

    SECTION("the overlay doesn't get the request either") {
        fixture.window->overlay().contextMenu({Menu::item("Overlay", [] {})});
        fixture.window->overlay().open<Dialog>("Dialog");
        fixture.layout();
        fixture.key(key, mod);
        CHECK(fixture.top<Menu>() == nullptr);
    }

    SECTION("a menu") {
        auto &menu = fixture.window->openMenu({Menu::item("More", {Menu::item("One", [] {})})}, fixture.first);
        fixture.layout();
        const bool hover = GENERATE(false, true);
        CAPTURE(hover);
        if (hover) {
            fixture.hover(*menu.rows()[0]);
            REQUIRE(menu.submenu() != nullptr);
        }
        REQUIRE(fixture.window->focusedDiv() == &menu);
        const auto top = fixture.top<Menu>()->shared_from_this();

        fixture.key(key, mod);
        CHECK(fixture.top<Menu>() == top.get());
    }
    CHECK(appKeys == 0);
}

TEST_CASE("Keyboard context menus include the dialog itself and prefer its contents", "[popup][menu][context][keyboard]") {
    Popups fixture{};
    auto  &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto  &button = dialog.action("Save");
    dialog.contextMenu({Menu::item("Dialog", [] {})});
    fixture.layout();
    REQUIRE(fixture.window->focusedDiv() == &button);

    fixture.key(Key::MENU);
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows().at(0)->menuItem()->label == "Dialog");
    fixture.key(Key::ESCAPE);
    REQUIRE(fixture.window->focusedDiv() == &button);

    button.contextMenu({Menu::item("Button", [] {})});
    fixture.key(Key::F10, {.shift = true});
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows().at(0)->menuItem()->label == "Button");
}

TEST_CASE("The window's keyboard context menu needs focus but can open from a non-trapping popup", "[popup][menu][context][keyboard]") {
    Popups fixture{};
    int    appKeys = 0;
    fixture.window->contextMenu({Menu::item("Window", [] {})});
    fixture.window->onKeyPress([&] { ++appKeys; });
    REQUIRE(fixture.window->focusedDiv() == nullptr);
    fixture.key(Key::MENU);
    CHECK(fixture.top<Menu>() == nullptr);
    CHECK(appKeys == 1);

    auto &popup  = fixture.window->overlay().open<Popup>();
    auto &button = popup.add<Button>("Open");
    fixture.layout();
    fixture.window->requestFocus(&button);
    REQUIRE(fixture.window->focusedDiv() == &button);
    fixture.key(Key::MENU);
    CHECK(fixture.top<Menu>() != nullptr);
    CHECK(appKeys == 1);
}

TEST_CASE("A touch long press opens the context menu instead of the tooltip", "[popup][menu][context][touch]") {
    ContextMenus fixture{};
    fixture.area.tooltip("Tip");
    const auto [areaX, areaY] = Popups::origin(fixture.area);
    const auto x = static_cast<float>(areaX + 250);
    const auto y = static_cast<float>(areaY + 150);
    fixture.window->handleTouchPress(x, y, 0ms);
    fixture.window->updateGestures(Window::longPressDelay);
    fixture.layout();
    REQUIRE(fixture.menu() != nullptr);
    CHECK(fixture.window->tooltip() == nullptr);
    fixture.window->handleTouchRelease(x, y, Window::longPressDelay + 100ms);
    fixture.layout();
    CHECK(fixture.menu() != nullptr); // Lifting the finger leaves it open
    CHECK(fixture.chosen == 0);
}

// endregion

// region Select

TEST_CASE("A select opens its options under it and changes by the keyboard", "[popup][select]") {
    Popups fixture{};
    auto &select = fixture.window->appContainer().add<Select>(std::vector<std::string>{"Low", "Medium", "High"}, 1);
    select.width(160);
    std::vector<int> changes{};
    select.onChange([&](int index) { changes.push_back(index); });
    fixture.layout();
    CHECK(select.value() == "Medium");

    fixture.click(select);
    const Menu *list = select.menu();
    REQUIRE(list != nullptr);
    CHECK(hasClass(select, "open"));
    CHECK(hasClass(*list, "listbox"));
    CHECK(list->highlighted() == 1);
    CHECK(list->getWidth() >= select.getWidth());
    CHECK(list->rows()[1]->checked());
    CHECK(list->rows()[1]->checkTrailing());

    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    CHECK_FALSE(select.isOpen());
    CHECK_FALSE(hasClass(select, "open"));
    CHECK(select.selectedIndex() == 2);
    CHECK(changes == std::vector<int>{2});
    CHECK(fixture.window->focusedDiv() == &select);

    // From the keyboard, then Escape changes nothing
    fixture.key(Key::UP);
    REQUIRE(select.isOpen());
    fixture.key(Key::UP);
    fixture.key(Key::ESCAPE);
    CHECK_FALSE(select.isOpen());
    CHECK(select.selectedIndex() == 2);

    // Pressing the field again closes it
    fixture.click(select);
    REQUIRE(select.isOpen());
    fixture.click(select);
    CHECK_FALSE(select.isOpen());
    CHECK(changes.size() == 1);
}

TEST_CASE("A select shows its placeholder until something is chosen", "[popup][select]") {
    Popups fixture{};
    auto &select = fixture.window->appContainer().add<Select>(std::vector<std::string>{"A", "B"});
    select.placeholder("Pick one");
    fixture.layout();
    CHECK(select.selectedIndex() == -1);
    CHECK(select.value().empty());
    select.selectedIndex(0);
    CHECK(select.value() == "A");
}

// endregion

// region Tooltips

TEST_CASE("A tooltip shows after the mouse rests, at once for the next one", "[popup][tooltip]") {
    Popups fixture{};
    fixture.first.tooltip("First");
    fixture.second.tooltip("Second");
    fixture.layout();

    fixture.hover(fixture.first);
    fixture.window->updatePopups(1000ms);
    CHECK(fixture.window->tooltip() == nullptr);
    fixture.window->updatePopups(1000ms + Window::tooltipDelay - 1ms);
    CHECK(fixture.window->tooltip() == nullptr);
    fixture.window->updatePopups(1000ms + Window::tooltipDelay);
    REQUIRE(fixture.window->tooltip() != nullptr);
    CHECK(fixture.window->tooltip()->text() == "First");
    fixture.layout();
    // Above its anchor, unless there is no room: the buttons are at the top, so below
    CHECK(fixture.window->tooltip()->placedSide() == Side::Bottom);

    // The next one, at once
    fixture.hover(fixture.second);
    CHECK(fixture.window->tooltip() == nullptr);
    fixture.window->updatePopups(1400ms);
    REQUIRE(fixture.window->tooltip() != nullptr);
    CHECK(fixture.window->tooltip()->text() == "Second");

    // A press hides it, and it doesn't come back until the mouse moves to another
    fixture.click(fixture.second);
    CHECK(fixture.window->tooltip() == nullptr);
    fixture.window->updatePopups(5000ms);
    CHECK(fixture.window->tooltip() == nullptr);

    // Away, then long enough for the warmth to pass
    fixture.moveTo(400, 500);
    fixture.window->updatePopups(6000ms);
    fixture.window->updatePopups(6000ms + Window::tooltipWarmTime);
    fixture.hover(fixture.first);
    fixture.window->updatePopups(7000ms);
    CHECK(fixture.window->tooltip() == nullptr);
}

TEST_CASE("A tooltip sits above its anchor when there is room", "[popup][tooltip]") {
    Popups fixture{};
    fixture.bar.marginTop(200);
    fixture.first.tooltip("Tip");
    fixture.layout();
    fixture.hover(fixture.first);
    fixture.window->updatePopups(0ms);
    fixture.window->updatePopups(Window::tooltipDelay);
    REQUIRE(fixture.window->tooltip() != nullptr);
    fixture.layout();
    const Tooltip &tooltip = *fixture.window->tooltip();
    CHECK(tooltip.placedSide() == Side::Top);
    CHECK(Popups::origin(tooltip).second + tooltip.getHeight() == Popups::origin(fixture.first).second - 6);
    // It takes no mouse
    CHECK(fixture.window->overlay().popupAt(Popups::center(tooltip).first, Popups::center(tooltip).second) == nullptr);
}

TEST_CASE("A touch long press shows the tooltip when it opens nothing", "[popup][tooltip][touch]") {
    Popups fixture{};
    fixture.first.tooltip("Tip");
    fixture.layout();
    const auto [x, y] = Popups::center(fixture.first);
    fixture.window->handleTouchPress(static_cast<float>(x), static_cast<float>(y), 0ms);
    fixture.window->updateGestures(Window::longPressDelay);
    REQUIRE(fixture.window->tooltip() != nullptr);
    CHECK(fixture.window->tooltip()->text() == "Tip");
    fixture.window->handleTouchRelease(static_cast<float>(x), static_cast<float>(y), Window::longPressDelay + 100ms);
    CHECK(fixture.window->tooltip() == nullptr);
    CHECK(fixture.firstClicks == 0); // A long press never clicks
}

// endregion

// region With the lists and inputs

TEST_CASE("In a dialog, Tab goes through the text fields and stays inside", "[popup][dialog][focus][inputs]") {
    Popups fixture{};
    fixture.key(Key::TAB);
    REQUIRE(fixture.window->focusedDiv() == &fixture.first);

    auto &dialog  = fixture.window->overlay().open<Dialog>("Find");
    auto &search  = dialog.body().add<SearchField>();
    auto &stepper = dialog.body().add<NumberStepper>(4);
    auto &cancel  = dialog.action("Cancel");
    fixture.layout();
    CHECK(fixture.window->focusedDiv() == &search); // Its first field

    std::vector<Div *> visited{};
    for (int i = 0; i < 4; ++i) {
        fixture.key(Key::TAB);
        visited.push_back(fixture.window->focusedDiv());
    }
    // The stepper, Cancel, the close button, the search field's text again
    CHECK(visited[0] == &stepper);
    CHECK(visited[1] == &cancel);
    CHECK(visited[3] == &search);

    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 0);
    CHECK(fixture.window->focusedDiv() == &fixture.first);
}

TEST_CASE("In a dialog, Escape goes to a field that has a use for it before closing", "[popup][dialog][inputs]") {
    Popups fixture{};
    auto &dialog  = fixture.window->overlay().open<Dialog>("Find");
    auto &search  = dialog.body().add<SearchField>();
    auto &stepper = dialog.body().add<NumberStepper>(4);
    dialog.action("Cancel");
    fixture.layout();
    REQUIRE(fixture.window->focusedDiv() == &search);

    // With text, Escape clears the search field; empty, it closes the dialog
    search.text("cue");
    fixture.key(Key::ESCAPE);
    CHECK(search.text().empty());
    CHECK(fixture.popupCount() == 1);

    // A number being typed reverts; as typed, Escape closes
    fixture.key(Key::TAB);
    REQUIRE(fixture.window->focusedDiv() == &stepper);
    CHECK_FALSE(stepper.takesEscape());
    fixture.window->handleType(icu::UnicodeString("2"));
    fixture.layout();
    CHECK(stepper.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 1);
    CHECK(stepper.value() == 4);
    CHECK_FALSE(stepper.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A select in a dialog closes first, and gives the focus back to itself", "[popup][dialog][select][focus]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Curve");
    auto &select = dialog.body().add<Select>(std::vector<std::string>{"Linear", "Snap"}, 0);
    fixture.layout();
    fixture.click(select);
    REQUIRE(select.isOpen());
    fixture.key(Key::ESCAPE);
    CHECK(!select.isOpen());
    CHECK(fixture.popupCount() == 1); // The dialog stays
    CHECK(select.hasFocus());
}

TEST_CASE("A list scrolling in a dialog ends with its padding after the last row", "[popup][dialog][lists]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("People");
    auto &list   = dialog.body().add<List>();
    list.height(120.0f).padding(8.0f).overflow(Overflow::Scroll);
    const ListRow *last = nullptr;
    for (int i = 0; i < 12; ++i) {
        last = &list.row("Row " + std::to_string(i));
    }
    fixture.layout();
    REQUIRE(list.contentHeight() > list.getHeight());
    list.scrollBy(0, -100000);
    fixture.layout();
    // Scrolled to the end, the last row's bottom sits the padding above the list's
    CHECK(last->y() + last->getHeight() + list.scrollY() == list.getHeight() - 8);
}

TEST_CASE("Tooltips show on the new controls", "[popup][tooltip][inputs]") {
    Popups fixture{};
    auto &toggle = fixture.window->appContainer().add<Switch>("Blackout");
    toggle.tooltip("Blackout on start");
    fixture.layout();
    fixture.hover(toggle);
    fixture.window->updatePopups(1000ms);
    fixture.window->updatePopups(1000ms + Window::tooltipDelay);
    REQUIRE(fixture.window->tooltip() != nullptr);
    CHECK(fixture.window->tooltip()->text() == "Blackout on start");
}

// endregion

// region Dialogs

TEST_CASE("UB-125: Tab continues inside a dialog after its focused control is hidden", "[popup][dialog][focus]") {
    for (bool shift: {false, true}) {
        CAPTURE(shift);
        Popups fixture{};
        auto &dialog = fixture.window->overlay().open<Dialog>("Rename");
        auto &before = dialog.action("Before");
        auto &middle = dialog.action("Middle");
        auto &after  = dialog.action("After");
        fixture.layout();
        fixture.window->requestFocus(&middle, true);
        REQUIRE(middle.hasFocus());
        middle.visible(false);
        fixture.layout();
        fixture.key(Key::TAB, Mod{.shift = shift});
        CHECK(fixture.window->focusedDiv() == (shift ? &before : &after));
    }
}

TEST_CASE("A dialog traps the focus and gives it back", "[popup][dialog][focus]") {
    Popups fixture{};
    fixture.key(Key::TAB);
    REQUIRE(fixture.window->focusedDiv() == &fixture.first);

    int  renamed = 0;
    auto &dialog = fixture.window->overlay().open<Dialog>("Rename");
    dialog.description("Something");
    auto &cancel = dialog.action("Cancel");
    auto &ok     = dialog.action("Rename", [&]() { ++renamed; }, "primary");
    CHECK(fixture.window->focusedDiv() == &dialog.panel()); // Until it is laid out
    fixture.layout();
    CHECK(dialog.modal());
    CHECK(fixture.window->focusedDiv() == &cancel); // No field: the first button, ringed since Tab opened it
    CHECK(fixture.window->focusVisible());

    // Tab goes round the actions and the close button, never out
    std::vector<Div *> visited{};
    for (int i = 0; i < 3; ++i) {
        fixture.key(Key::TAB);
        visited.push_back(fixture.window->focusedDiv());
    }
    CHECK(visited[0] == &ok);
    CHECK(visited[2] == &cancel); // After the close button
    fixture.key(Key::TAB, Mod{.shift = true});
    CHECK(fixture.window->focusedDiv() == visited[1]); // The close button
    fixture.key(Key::TAB, Mod{.shift = true});
    CHECK(fixture.window->focusedDiv() == &ok);

    fixture.key(Key::ENTER);
    CHECK(renamed == 1);
    CHECK(fixture.popupCount() == 0);
    CHECK(fixture.window->focusedDiv() == &fixture.first);
}

TEST_CASE("A dialog focuses its first field, else its first button, else its panel, or what it is told", "[popup][dialog][focus]") {
    Popups fixture{};

    SECTION("a field, after buttons in the body") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Rename");
        auto &help   = dialog.body().add<Button>("Help");
        auto &name   = dialog.body().add<TextInput>();
        dialog.action("Cancel");
        fixture.layout();
        CHECK(dialog.initialFocus() == &name);
        CHECK(fixture.window->focusedDiv() == &name); // The field itself
        CHECK_FALSE(help.hasFocus());
        fixture.layout();
        CHECK(name.computedStyle().borderColor() == themes::pivotalDark.palette.accent);
    }

    SECTION("a button in the body, before the footer's") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Pick");
        auto &help   = dialog.body().add<Button>("Help");
        dialog.action("Cancel");
        fixture.layout();
        CHECK(fixture.window->focusedDiv() == &help);
        CHECK_FALSE(fixture.window->focusVisible()); // Not opened from the keyboard: no ring
    }

    SECTION("nothing but the close button: the panel keeps it") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Note").description("Read me");
        fixture.layout();
        CHECK(dialog.initialFocus() == nullptr);
        CHECK(fixture.window->focusedDiv() == &dialog.panel());
    }

    SECTION("initialFocus picks another") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Delete");
        dialog.body().add<TextInput>();
        dialog.action("Cancel");
        auto &remove = dialog.action("Delete", nullptr, "danger");
        dialog.initialFocus(remove);
        fixture.layout();
        CHECK(fixture.window->focusedDiv() == &remove);
    }

    SECTION("only once: a focus moved after it stays") {
        auto &dialog = fixture.window->overlay().open<Dialog>("Twice");
        auto &name   = dialog.body().add<TextInput>();
        auto &cancel = dialog.action("Cancel");
        fixture.layout();
        REQUIRE(name.hasFocus());
        fixture.window->requestFocus(&cancel, true);
        fixture.layout();
        CHECK(cancel.hasFocus());
    }
}

TEST_CASE("A dialog closes by Escape and the backdrop, unless it isn't dismissible", "[popup][dialog][dismiss]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("One");
    fixture.layout();
    // A press on the panel doesn't close it
    fixture.click(dialog.panel());
    CHECK(fixture.popupCount() == 1);
    fixture.clickAt(5, 5); // The backdrop
    CHECK(fixture.popupCount() == 0);
    CHECK(fixture.firstClicks == 0);

    fixture.window->overlay().open<Dialog>("Two").dismissible(false);
    fixture.layout();
    fixture.clickAt(5, 5);
    CHECK(fixture.popupCount() == 1);
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A dialog's disabled action does nothing when clicked", "[popup][dialog][disabled]") {
    Popups fixture{};
    auto  &dialog = fixture.window->overlay().open<Dialog>("Delete?");
    int    calls  = 0;
    auto  &remove = dialog.action("Delete", [&] { ++calls; }, "danger");
    remove.enabled(false);
    fixture.layout();
    fixture.click(remove);
    CHECK(calls == 0);
    REQUIRE(fixture.popupCount() == 1);

    remove.enabled(true);
    fixture.layout();
    fixture.click(remove);
    CHECK(calls == 1);
    CHECK(fixture.popupCount() == 0);
}

TEST_CASE("A menu over a dialog closes first", "[popup][dialog][menu]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto &button = dialog.action("Menu", nullptr, "secondary", false);
    fixture.layout();
    fixture.window->openMenu({Menu::item("One", []() {})}, button);
    fixture.layout();
    REQUIRE(fixture.popupCount() == 2);
    fixture.key(Key::ESCAPE);
    CHECK(fixture.popupCount() == 1);
    CHECK(fixture.top<Dialog>() == &dialog);
}

TEST_CASE("Successive backdrop presses close the menu and then the dialog", "[popup][dialog][menu][dismiss]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Dialog");

    SECTION("a menu with a submenu") {
        auto &trigger = dialog.action("Menu", nullptr, "secondary", false);
        fixture.layout();
        auto &menu = fixture.window->openMenu({Menu::item("More", {Menu::item("One", []() {})})}, trigger);
        fixture.layout();
        fixture.hover(*menu.rows()[0]);
        REQUIRE(fixture.popupCount() == 3);
    }

    SECTION("a select's list") {
        auto &select = dialog.body().add<Select>(std::vector<std::string>{"One", "Two"});
        fixture.layout();
        fixture.click(select);
        REQUIRE(select.isOpen());
    }

    int changes = 0;
    dialog.onMouseButtonChange([&]() { ++changes; });
    fixture.first.onMouseButtonChange([&]() { ++changes; });
    const auto [x, y] = Popups::center(fixture.first); // On the backdrop, clear of the panel and menu
    fixture.press(x, y);
    CHECK(fixture.top<Menu>() == nullptr);
    REQUIRE(fixture.top<Dialog>() != nullptr);
    fixture.release(x, y);
    CHECK(fixture.popupCount() == 1);
    CHECK(changes == 0); // Neither press nor release reached the dialog

    fixture.clickAt(x, y);
    CHECK(fixture.popupCount() == 0);
    CHECK(changes == 0); // Neither reached the button under the dialog
    fixture.clickAt(x, y);
    CHECK(changes == 2);
    CHECK(fixture.firstClicks == 1);
}

TEST_CASE("A dialog that stays on a backdrop press protects the popup under it", "[popup][dialog][dismiss]") {
    Popups fixture{};
    fixture.window->overlay().open<Dialog>("Under");
    auto &dialog = fixture.window->overlay().open<Dialog>("Over").dismissible(false);
    int changes = 0;
    dialog.onMouseButtonChange([&]() { ++changes; });
    fixture.layout();

    fixture.clickAt(5, 5);
    CHECK(fixture.popupCount() == 2);
    CHECK(changes == 2); // The dialog itself still gets the press and release
}

TEST_CASE("A right press on the backdrop can open the dialog's context menu", "[popup][dialog][menu][context]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    dialog.contextMenu({Menu::item("Backdrop", []() {})});
    fixture.layout();
    fixture.window->openMenu({Menu::item("One", []() {})}, dialog.panel());
    fixture.layout();

    SECTION("on press") { fixture.window->contextMenuOnRelease(false); }
    SECTION("on release") { fixture.window->contextMenuOnRelease(true); }

    fixture.press(5, 5, MouseButton::RIGHT);
    REQUIRE(fixture.top<Dialog>() != nullptr);
    CHECK(fixture.popupCount() == (fixture.window->contextMenuOnRelease() ? 1 : 2));
    fixture.release(5, 5, MouseButton::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);
    REQUIRE(fixture.top<Menu>()->rows().size() == 1);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "Backdrop");
    CHECK(fixture.popupCount() == 2);
}

TEST_CASE("A press on a dialog under an open menu only closes the menu", "[popup][dialog][menu][dismiss]") {
    Popups fixture{};
    int   deleted = 0;
    auto &dialog  = fixture.window->overlay().open<Dialog>("Dialog");
    auto &trigger = dialog.action("Menu", nullptr, "secondary", false);
    auto &button  = dialog.action("Delete", [&]() { ++deleted; }, "danger", false);
    fixture.layout();
    fixture.window->openMenu({Menu::item("One", []() {})}, trigger);
    fixture.layout();
    REQUIRE(fixture.top<Menu>() != nullptr);

    fixture.click(button);
    CHECK(fixture.top<Menu>() == nullptr);
    CHECK(fixture.top<Dialog>() == &dialog); // The dialog stays
    CHECK(deleted == 0);

    // The next press goes through
    fixture.click(button);
    CHECK(deleted == 1);
}

TEST_CASE("A press on an open select in a dialog closes it without reopening it", "[popup][dialog][select][dismiss]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Curve");
    auto &select = dialog.body().add<Select>(std::vector<std::string>{"Linear", "Snap"}, 0);
    fixture.layout();
    fixture.click(select);
    REQUIRE(select.isOpen());
    fixture.click(select);
    CHECK(!select.isOpen());
    CHECK(fixture.top<Dialog>() == &dialog);
    fixture.click(select);
    CHECK(select.isOpen());
}

TEST_CASE("A dialog keeps context presses from the window", "[popup][dialog][menu][context]") {
    const bool onRelease = GENERATE(false, true);
    CAPTURE(onRelease);
    Popups fixture{};
    auto  &window = *fixture.window;
    window.contextMenuOnRelease(onRelease).contextMenu({Menu::item("Window", [] {})});
    int overlayRequests = 0;
    window.overlay().onContextMenuRequest([&] { ++overlayRequests; });
    auto &dialog = window.overlay().open<Dialog>("Dialog");
    fixture.layout();
    const auto rightClick = [&](int x, int y) {
        fixture.press(x, y, MouseButton::RIGHT);
        fixture.release(x, y, MouseButton::RIGHT);
    };

    SECTION("the panel") {
        const auto [x, y] = Popups::center(dialog.panel());
        rightClick(x, y);
        CHECK(fixture.top<Dialog>() == &dialog);
    }
    SECTION("Control and the left button") {
        window.ctrlClickIsRightClick(true);
        const auto [x, y] = Popups::center(dialog.panel());
        window.handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y),
                                        .button = MouseButton::LEFT, .down = true, .modifiers = {.ctrl = true}});
        fixture.release(x, y);
    }
    SECTION("a backdrop press that dismisses the dialog also consumes the release") {
        rightClick(5, 5);
        CHECK(fixture.top<Dialog>() == nullptr);
    }
    SECTION("a backdrop that stays") {
        dialog.dismissible(false);
        rightClick(5, 5);
        CHECK(fixture.top<Dialog>() == &dialog);
    }
    SECTION("a second dialog also keeps the request from the first") {
        dialog.contextMenu({Menu::item("First", [] {})});
        auto &second = window.overlay().open<Dialog>("Second");
        fixture.layout();
        const auto [x, y] = Popups::center(second.panel());
        rightClick(x, y);
        CHECK(fixture.top<Dialog>() == &second);
    }
    CHECK(fixture.top<Menu>() == nullptr);
    CHECK(overlayRequests == 0);
}

TEST_CASE("A context press can open the dialog's own menu or a child's", "[popup][dialog][menu][context]") {
    Popups fixture{};
    auto  &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto  &child  = dialog.body().add<Div>().height(60);
    dialog.contextMenu({Menu::item("Dialog", [] {})});
    const bool inner = GENERATE(false, true);
    if (inner) {
        child.contextMenu({Menu::item("Child", [] {})});
    }
    fixture.layout();
    const auto [x, y] = Popups::center(child);
    fixture.press(x, y, MouseButton::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);
    CHECK(fixture.top<Menu>()->rows().at(0)->menuItem()->label == (inner ? "Child" : "Dialog"));
}

TEST_CASE("A long press in a dialog shows the tooltip when it opens no menu", "[popup][dialog][context][touch]") {
    Popups fixture{};
    auto  &window = *fixture.window;
    window.contextMenuOnRelease(true).contextMenu({Menu::item("Window", [] {})});
    auto &button = window.overlay().open<Dialog>("Dialog").action("Save");
    button.tooltip("Save changes");
    fixture.layout();
    const auto [x, y] = Popups::center(button);
    window.handleTouchPress(static_cast<float>(x), static_cast<float>(y), 0ms);
    window.updateGestures(Window::longPressDelay);
    fixture.layout();
    CHECK(fixture.top<Menu>() == nullptr);
    REQUIRE(window.tooltip() != nullptr);
    CHECK(window.tooltip()->text() == "Save changes");
    window.handleTouchRelease(static_cast<float>(x), static_cast<float>(y), Window::longPressDelay + 100ms);
    CHECK(window.tooltip() == nullptr);
    CHECK(fixture.top<Menu>() == nullptr);
}

TEST_CASE("A right press on a dialog under an open context menu goes on", "[popup][dialog][menu][context]") {
    Popups fixture{};
    auto &dialog = fixture.window->overlay().open<Dialog>("Dialog");
    auto &one    = dialog.body().add<Div>();
    auto &two    = dialog.body().add<Div>();
    one.height(60).contextMenu({Menu::item("One", []() {})});
    two.height(60).contextMenu({Menu::item("Two", []() {})});
    fixture.layout();
    // Two's first, which opens down from its middle, clear of the other div
    const auto [twoX, twoY] = Popups::center(two);
    fixture.press(twoX, twoY, MouseButton::RIGHT);
    fixture.release(twoX, twoY, MouseButton::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);

    const auto [oneX, oneY] = Popups::center(one);
    fixture.press(oneX, oneY, MouseButton::RIGHT);
    fixture.release(oneX, oneY, MouseButton::RIGHT);
    REQUIRE(fixture.top<Menu>() != nullptr);
    REQUIRE(fixture.top<Menu>()->rows().size() == 1);
    CHECK(fixture.top<Menu>()->rows()[0]->menuItem()->label == "One");
    CHECK(fixture.window->overlay().popups().size() == 2); // The dialog and one menu
}

TEST_CASE("A press on a menu bar's trigger switches menus, unless a dialog is over them", "[popup][dialog][menu][dismiss]") {
    Popups fixture{};
    const MenuItems items{
        Menu::item("File", {Menu::item("New", {Menu::item("Window", []() {})})}),
        Menu::item("Edit", {Menu::item("Copy", []() {})}),
    };
    const auto trigger = [](const MenuBar &bar, const std::size_t index) -> Button & {
        return dynamic_cast<Button &>(*bar.children()[index]);
    };
    const auto shown = [&fixture]() {
        const auto *menu = fixture.top<Menu>();
        return menu ? menu->rows()[0]->menuItem()->label : std::string{};
    };

    SECTION("in the window, with a submenu open") {
        auto &bar = fixture.window->appContainer().add<MenuBar>(items);
        fixture.layout();
        fixture.click(trigger(bar, 0));
        fixture.hover(*fixture.top<Menu>()->rows()[0]);
        REQUIRE(shown() == "Window");
        fixture.click(trigger(bar, 1));
        CHECK(shown() == "Copy");
        CHECK(fixture.popupCount() == 1);
    }

    SECTION("in a dialog") {
        auto &bar = fixture.window->overlay().open<Dialog>("Dialog").body().add<MenuBar>(items);
        fixture.layout();
        fixture.click(trigger(bar, 0));
        REQUIRE(shown() == "New");
        fixture.click(trigger(bar, 1));
        CHECK(shown() == "Copy");
        CHECK(fixture.popupCount() == 2);
    }

    SECTION("under a dialog, which covers the bar too") {
        auto &bar = fixture.window->appContainer().add<MenuBar>(items);
        fixture.layout();
        fixture.click(trigger(bar, 0));
        REQUIRE(shown() == "New");
        fixture.window->overlay().open<Dialog>("Dialog");
        fixture.layout();
        fixture.click(trigger(bar, 1)); // The dialog's backdrop
        CHECK(fixture.top<Dialog>() == nullptr);
        CHECK(shown() == "New");
    }
}

// endregion

// region Typed children

namespace {
    /**
     * A popup whose removed() doesn't call the base: the overlay tracks it all the same
     */
    class SelfishPopup : public Popup {
    public:
        int removals{0};

    protected:
        void removed() override { ++removals; }
    };

    /**
     * A toast whose removed() doesn't call the base: the stack tracks it all the same
     */
    class SelfishToast : public Toast {
    public:
        explicit SelfishToast(const ToastOptions &options) : Toast(options) {}

        int removals{0};

    protected:
        void removed() override { ++removals; }
    };

    bool tracked(const Overlay &overlay, const Popup &popup) {
        return std::ranges::any_of(overlay.allPopups(), [&popup](const auto &other) { return other.get() == &popup; });
    }
}

TEST_CASE("Opening no popup throws and leaves the open ones", "[popup][overlay]") {
    Popups      fixture{};
    const Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, fixture.first);
    fixture.layout();

    SECTION("in the overlay") {
        CHECK_THROWS_AS(fixture.window->overlay().open(std::shared_ptr<Popup>{}), std::invalid_argument);
    }

    SECTION("as the window's menu") {
        CHECK_THROWS_AS(fixture.window->openMenu(std::shared_ptr<Menu>{}), std::invalid_argument);
    }

    fixture.layout();
    CHECK(fixture.popupCount() == 1);
    CHECK(fixture.top<Menu>() == &menu);
}

TEST_CASE("A null menu item leaves the open menu and its events alone", "[popup][menu]") {
    Popups fixture{};
    int opened = 0;
    int closed = 0;
    fixture.window->onMenuOpen([&]() { ++opened; });
    fixture.window->onMenuClose([&]() { ++closed; });
    const auto item = Menu::item("One", []() {});
    const Menu &menu = fixture.window->openMenu({Menu::check("Keep", false)}, fixture.first);
    fixture.layout();

    SECTION("first, at a point") {
        CHECK_THROWS_AS(fixture.window->openMenu({nullptr, item}, 10, 20), std::invalid_argument);
    }
    SECTION("in the middle, at an anchor") {
        CHECK_THROWS_AS(fixture.window->openMenu({item, nullptr, item}, fixture.second), std::invalid_argument);
    }
    SECTION("last, after the icon column has been found") {
        item->icon = "search";
        CHECK_THROWS_AS(fixture.window->openContextMenu({item, nullptr}, 10, 20, true), std::invalid_argument);
    }

    CHECK(fixture.top<Menu>() == &menu);
    CHECK(fixture.window->focusedDiv() == &menu);
    CHECK(opened == 1);
    CHECK(closed == 0);
    fixture.window->closeMenu();
    CHECK(closed == 1);
}

TEST_CASE("A null context menu item leaves the div's menu in place", "[popup][menu]") {
    Popups fixture{};
    const MenuItems items{Menu::item("Copy", []() {})};
    fixture.first.contextMenu(items);
    CHECK_THROWS_AS(fixture.first.contextMenu({nullptr}), std::invalid_argument);
    CHECK(fixture.first.contextMenu() == items);
    fixture.first.contextMenuRequested.emit(MouseEvent{});
    REQUIRE(fixture.top<Menu>());
    CHECK(fixture.top<Menu>()->rows().at(0)->menuItem() == items.front().get());
}

TEST_CASE("A null submenu item is refused on opening without closing its sibling", "[popup][menu]") {
    Popups fixture{};
    const auto good = Menu::item("Good", MenuItems{Menu::check("Check", false)});
    const auto bad = Menu::item("Bad", MenuItems{nullptr});
    Menu &menu = fixture.window->openMenu({good, bad}, fixture.first);
    menu.highlight(0, true);
    const auto *sibling = menu.submenu();
    REQUIRE(sibling);

    SECTION("on hover") {
        CHECK_THROWS_AS(menu.highlight(1, true), std::invalid_argument);
    }
    SECTION("when chosen") {
        CHECK_THROWS_AS(menu.choose(1), std::invalid_argument);
    }
    CHECK(menu.submenu() == sibling);
    CHECK(menu.highlighted() == 0);
    CHECK(fixture.window->focusedDiv() == &menu);
}

TEST_CASE("A menu bar refuses a null item when opening its menu", "[popup][menu]") {
    Popups fixture{};
    auto edit = Menu::item("Edit", MenuItems{Menu::check("Copy", false)});
    auto &bar = fixture.window->appContainer().add<MenuBar>(MenuItems{Menu::item("File", MenuItems{}), edit});
    fixture.layout();
    triggerAt(bar, 0).click();
    const auto *open = fixture.top<Menu>();
    REQUIRE(open);
    // The menu data can change after the bar has built its triggers.
    edit->items.push_back(nullptr);
    CHECK_THROWS_AS(triggerAt(bar, 1).click(), std::invalid_argument);
    CHECK(fixture.top<Menu>() == open);
    CHECK(triggerAt(bar, 0).selected());
    CHECK_FALSE(triggerAt(bar, 1).selected());
}

TEST_CASE("The overlay tracks its popups however they come and go", "[popup][overlay]") {
    Popups  fixture{};
    Overlay &overlay = fixture.window->overlay();

    SECTION("removed by Div::remove") {
        auto &popup = overlay.open<Popup>();
        REQUIRE(tracked(overlay, popup));
        REQUIRE(popup.isOpen());
        overlay.remove(popup);
        CHECK_FALSE(tracked(overlay, popup));
    }

    SECTION("removed by removeAll") {
        const auto popup = std::make_shared<Popup>();
        overlay.open(popup);
        overlay.removeAll();
        CHECK(overlay.allPopups().empty());
        CHECK_FALSE(popup->isOpen());
    }

    SECTION("a subclass's removed() that doesn't call the base") {
        const auto popup = std::make_shared<SelfishPopup>();
        overlay.open(popup);
        REQUIRE(tracked(overlay, *popup));
        overlay.remove(popup);
        CHECK(popup->removals == 1);
        CHECK_FALSE(tracked(overlay, *popup));
        CHECK_FALSE(popup->isOpen());
    }

    SECTION("added with Div::add, then moved to another div") {
        const auto popup = std::make_shared<Popup>();
        overlay.add(popup);
        CHECK(tracked(overlay, *popup));
        CHECK(popup->isOpen());
        fixture.bar.add(popup);
        CHECK(popup->parent() == &fixture.bar);
        CHECK_FALSE(tracked(overlay, *popup));
        CHECK_FALSE(popup->isOpen());
    }

    SECTION("in the children's order") {
        auto &bottom = overlay.open<Popup>();
        auto &top    = overlay.open<Popup>();
        const auto middle = std::make_shared<Popup>();
        overlay.add(overlay.childIndex(&top), middle);
        std::vector<Popup *> order{};
        for (const auto &child: overlay.children()) {
            if (auto *popup = dynamic_cast<Popup *>(child.get())) {
                order.push_back(popup);
            }
        }
        std::vector<Popup *> popups{};
        for (const auto &popup: overlay.allPopups()) {
            popups.push_back(popup.get());
        }
        CHECK(popups == order);
        CHECK(std::ranges::find(popups, &bottom) < std::ranges::find(popups, middle.get()));
        CHECK(std::ranges::find(popups, middle.get()) < std::ranges::find(popups, &top));
    }
}

TEST_CASE("The toast stack tracks its toasts however they come and go", "[popup][toast]") {
    const Popups fixture{};
    ToastStack   &stack = fixture.window->toasts();
    Div          &asDiv = stack; // Its own add makes a toast from options

    SECTION("removed by Div::remove") {
        auto &toast = fixture.window->toast({.title = "One", .timeout = 0s});
        REQUIRE(stack.toasts().size() == 1);
        stack.remove(toast);
        CHECK(stack.toasts().empty());
    }

    SECTION("a subclass's removed() that doesn't call the base") {
        const auto toast = std::make_shared<SelfishToast>(ToastOptions{.title = "Two", .timeout = 0s});
        asDiv.add(toast);
        REQUIRE(stack.toasts() == std::vector<Toast *>{toast.get()});
        stack.removeAll();
        CHECK(toast->removals == 1);
        CHECK(stack.toasts().empty());
    }
}

// endregion

// region The ring after a popup closes

namespace {
    enum class With { Mouse, Keyboard };

    constexpr With hands[]{With::Mouse, With::Keyboard};

    const char *name(const With with) {
        return with == With::Keyboard ? "the keyboard" : "the mouse";
    }

    /**
     * What the first button opens, opened from it with the mouse or the keyboard
     */
    struct Rings : Popups {
        explicit Rings(const std::function<void()> &open) {
            first.onClick(open);
        }

        void open(const With with) {
            if (with == With::Keyboard) {
                key(Key::TAB);
                REQUIRE(first.hasFocus());
                key(Key::SPACE);
            } else {
                click(first);
            }
            REQUIRE(popupCount() == 1);
        }

        void dismiss(const With with) {
            if (with == With::Keyboard) {
                key(Key::ESCAPE);
            } else {
                clickAt(5, 595); // The backdrop, or outside a menu
            }
        }

        static bool ring(const Div &div) { return div.computedStyle().outlineWidth() > 0.0f; }

        void checkRing(const bool visible) const {
            CHECK(popupCount() == 0);
            CHECK(window->focusedDiv() == &first);
            CHECK(ring(first) == visible);
        }
    };
}

TEST_CASE("After a dialog closes, the ring shows only while the keyboard moves the focus", "[popup][dialog][focus][ring]") {
    for (const bool buttons: {false, true}) {
        for (const With opened: hands) {
            const auto withDialog = [&](const std::function<void(Rings &, Dialog &)> &close, const bool visible) {
                Dialog *dialog = nullptr;
                Rings  *rings  = nullptr;
                Rings  fixture{
                    [&]() {
                        dialog = &rings->window->overlay().open<Dialog>("Note").description("Read me");
                        if (buttons) {
                            dialog->action("Close");
                        }
                    }
                };
                rings = &fixture;
                fixture.open(opened);
                // Its panel never shows a ring, its first button does from the keyboard
                CHECK_FALSE(Rings::ring(dialog->panel()));
                if (buttons) {
                    CHECK(Rings::ring(*dialog->initialFocus()) == (opened == With::Keyboard));
                } else {
                    CHECK(fixture.window->focusedDiv() == &dialog->panel());
                }
                close(fixture, *dialog);
                fixture.checkRing(visible);
            };

            for (const With closed: hands) {
                INFO((buttons ? "with" : "without") << " a button, opened with " << name(opened) << ", closed with " << name(closed));
                withDialog([&](Rings &fixture, Dialog &) { fixture.dismiss(closed); }, opened == With::Keyboard && closed == With::Keyboard);
            }
            INFO((buttons ? "with" : "without") << " a button, opened with " << name(opened));
            {
                INFO("Tab, then Escape");
                withDialog([](Rings &fixture, Dialog &) { fixture.key(Key::TAB); fixture.dismiss(With::Keyboard); }, true);
            }
            {
                INFO("Tab, then a press on the backdrop");
                withDialog([](Rings &fixture, Dialog &) { fixture.key(Key::TAB); fixture.dismiss(With::Mouse); }, false);
            }
            {
                INFO("a press on the panel, then Escape");
                withDialog([](Rings &fixture, Dialog &dialog) { fixture.click(dialog.panel()); fixture.dismiss(With::Keyboard); }, false);
            }
            {
                INFO("closed by code, nothing pressed since it opened");
                withDialog([](Rings &fixture, Dialog &dialog) { dialog.close(); fixture.layout(); }, opened == With::Keyboard);
            }
        }
    }
}

TEST_CASE("After a menu closes, the ring shows only while the keyboard moves the focus", "[popup][menu][focus][ring]") {
    for (const bool submenu: {false, true}) {
        for (const With opened: hands) {
            for (const With closed: hands) {
                for (const bool choose: {false, true}) {
                    INFO((submenu ? "from its submenu" : "from it") << ", opened with " << name(opened) << ", "
                         << (choose ? "a row chosen" : "closed") << " with " << name(closed));
                    Rings *rings  = nullptr;
                    int   chosen  = 0;
                    Rings fixture{
                        [&]() {
                            rings->window->openMenu(
                                {
                                    Menu::item("More", {Menu::item("Deep", [&]() { ++chosen; })}),
                                    Menu::item("One", [&]() { ++chosen; }),
                                }, rings->first
                            );
                        }
                    };
                    rings = &fixture;
                    fixture.open(opened);
                    Menu *menu = fixture.top<Menu>();
                    int  row   = 1;
                    if (submenu) {
                        if (opened == With::Keyboard) {
                            fixture.key(Key::RIGHT);
                        } else {
                            fixture.click(*menu->rows()[0]);
                        }
                        menu = menu->submenu();
                        REQUIRE(menu != nullptr);
                        REQUIRE(menu->hasFocus());
                        row = 0;
                    }
                    if (choose && closed == With::Keyboard) {
                        fixture.key(Key::END);
                        fixture.key(Key::ENTER);
                    } else if (choose) {
                        fixture.click(*menu->rows()[static_cast<std::size_t>(row)]);
                    } else {
                        fixture.dismiss(closed);
                        if (submenu && closed == With::Keyboard) {
                            fixture.dismiss(closed); // The first one closed the submenu
                        }
                    }
                    CHECK(chosen == (choose ? 1 : 0));
                    fixture.checkRing(opened == With::Keyboard && closed == With::Keyboard);
                }
            }
        }
    }
}

TEST_CASE("Entering a hovered submenu shows the ring only for the keyboard", "[popup][menu][focus][ring]") {
    Rings fixture{
        [&]() { fixture.window->openMenu({Menu::item("More", {Menu::item("Deep", []() {})})}, fixture.first); }
    };
    const With opened = GENERATE(With::Mouse, With::Keyboard);
    INFO("opened with " << name(opened));
    fixture.open(opened);
    Menu *menu = fixture.top<Menu>();
    REQUIRE(menu != nullptr);
    auto &row = *menu->rows()[0];
    fixture.hover(row);
    REQUIRE(menu->submenu() != nullptr);
    REQUIRE(fixture.window->focusedDiv() == menu);
    CHECK(fixture.window->focusVisible() == (opened == With::Keyboard));

    const auto checkFocus = [&](const bool visible) {
        REQUIRE(menu->submenu() != nullptr);
        CHECK(fixture.window->focusedDiv() == menu->submenu());
        CHECK(fixture.window->focusVisible() == visible);
        fixture.key(Key::ESCAPE);
        REQUIRE(fixture.top<Menu>() == menu);
        CHECK(menu->hasFocus());
        CHECK(fixture.window->focusVisible() == visible);
        fixture.key(Key::ESCAPE);
        fixture.checkRing(visible);
    };
    SECTION("click") {
        fixture.click(row);
        checkFocus(false);
    }
    SECTION("click while the submenu stays open") {
        // Otherwise the press outside the submenu can close it before the row gets the click.
        menu->submenu()->passThrough(row);
        fixture.click(row);
        checkFocus(false);
    }
    SECTION("keyboard") {
        fixture.key(GENERATE(Key::RIGHT, Key::ENTER, Key::KP_ENTER, Key::SPACE));
        checkFocus(true);
    }
}

TEST_CASE("After a select closes, its ring shows only while the keyboard moves the focus", "[popup][select][focus][ring]") {
    for (const With opened: hands) {
        for (const With closed: hands) {
            for (const bool choose: {false, true}) {
                INFO("opened with " << name(opened) << ", " << (choose ? "an option chosen" : "closed") << " with " << name(closed));
                Popups fixture{};
                auto   &select = fixture.window->appContainer().add<Select>(std::vector<std::string>{"Low", "High"}, 0);
                fixture.layout();
                if (opened == With::Keyboard) {
                    fixture.window->requestFocus(&select, true);
                    fixture.key(Key::DOWN);
                } else {
                    fixture.click(select);
                }
                REQUIRE(select.isOpen());
                if (closed == With::Keyboard) {
                    fixture.key(choose ? Key::ENTER : Key::ESCAPE);
                } else if (choose) {
                    fixture.click(*select.menu()->rows()[1]);
                } else {
                    fixture.clickAt(5, 595);
                }
                CHECK_FALSE(select.isOpen());
                CHECK(fixture.window->focusedDiv() == &select);
                CHECK(fixture.window->focusVisible() == (opened == With::Keyboard && closed == With::Keyboard));
            }
        }
    }
}

TEST_CASE("A dialog opened from another gives the ring back to it, then to what opened the first", "[popup][dialog][focus][ring]") {
    for (const With closed: hands) {
        INFO("closed with " << name(closed));

        SECTION(std::string("from a dialog without buttons, closed with ") + name(closed)) {
            Rings  *rings  = nullptr;
            Dialog *outer  = nullptr;
            Rings  fixture{
                [&]() {
                    outer = &rings->window->overlay().open<Dialog>("Outer");
                    outer->onKeyPress(
                        [&](const Key key, Mod) {
                            if (key != Key::F2) {
                                return false;
                            }
                            rings->window->overlay().open<Dialog>("Inner").action("Close");
                            return true;
                        }
                    );
                }
            };
            rings = &fixture;
            fixture.open(With::Keyboard);
            fixture.key(Key::F2);
            REQUIRE(fixture.popupCount() == 2);
            CHECK(Rings::ring(*fixture.top<Dialog>()->initialFocus())); // The keyboard opened it too
            fixture.dismiss(closed);
            REQUIRE(fixture.popupCount() == 1);
            CHECK(fixture.window->focusedDiv() == &outer->panel());
            CHECK_FALSE(Rings::ring(outer->panel()));
            fixture.dismiss(closed);
            fixture.checkRing(closed == With::Keyboard);
        }

        SECTION(std::string("from a dialog's button, closed with ") + name(closed)) {
            Rings  *rings = nullptr;
            Button *more  = nullptr;
            Rings  fixture{
                [&]() {
                    more = &rings->window->overlay().open<Dialog>("Outer").action(
                        "More", [&]() { rings->window->overlay().open<Dialog>("Inner").action("Close"); }, "secondary", false
                    );
                }
            };
            rings = &fixture;
            fixture.open(With::Mouse);
            fixture.click(*more);
            REQUIRE(fixture.popupCount() == 2);
            if (closed == With::Keyboard) {
                fixture.key(Key::ESCAPE);
            } else {
                fixture.click(*fixture.top<Dialog>()->initialFocus());
            }
            REQUIRE(fixture.popupCount() == 1);
            CHECK(fixture.window->focusedDiv() == more);
            CHECK_FALSE(Rings::ring(*more)); // Opened with the mouse: Escape alone doesn't show it
            fixture.dismiss(With::Mouse);
            fixture.checkRing(false);
        }
    }
}

// endregion

// region Toasts

TEST_CASE("Toasts time out, held while the mouse is over them", "[popup][toast]") {
    Popups fixture{};
    const ToastOptions options{.title = "Saved", .timeout = 5s};
    const Toast &toast = fixture.window->toast(options);
    fixture.layout();
    const ToastStack &stack = fixture.window->toasts();
    CHECK(hasClass(toast, "info"));
    // In the bottom right corner, inside the window's 1 px border
    const auto [x, y] = Popups::origin(toast);
    CHECK(x + toast.getWidth() == 800 - 1 - 16);
    CHECK(y + toast.getHeight() == 600 - 1 - 16);

    fixture.window->updatePopups(10s); // Shown from this frame
    fixture.window->updatePopups(12s);
    CHECK(toast.elapsed() == 2s);

    // Held while the mouse is over the stack
    fixture.hover(toast);
    fixture.window->updatePopups(20s);
    CHECK(toast.elapsed() == 2s);
    // Frames stop while nothing changes: the mouse leaving brings the next one, and the time until it didn't count
    fixture.window->updatePopups(40s);
    CHECK(toast.elapsed() == 2s);
    fixture.moveTo(10, 300);
    fixture.window->updatePopups(40s);
    CHECK(toast.elapsed() == 2s);
    fixture.window->updatePopups(42s);
    CHECK(toast.elapsed() == 4s);
    CHECK(stack.toasts().size() == 1);
    fixture.window->updatePopups(43s);
    CHECK(stack.toasts().empty());
}

TEST_CASE("A toast's actions and close button dismiss it; the stack keeps a few", "[popup][toast]") {
    Popups fixture{};
    int  retried = 0;
    auto &toast  = fixture.window->toast({.title = "Offline", .variant = ToastVariant::Warning, .timeout = 0s,
                                    .actions = {{"Retry", [&]() { ++retried; }, true}}});
    fixture.layout();
    CHECK(hasClass(toast, "warning"));
    fixture.window->updatePopups(0s);
    fixture.window->updatePopups(1000s);
    CHECK(fixture.window->toasts().toasts().size() == 1); // No timeout

    Button *retry = nullptr;
    std::function<void(Div &)> find = [&](Div &div) {
        for (const auto &child: div.children()) {
            if (auto *button = dynamic_cast<Button *>(child.get()); button && button->label() == "Retry") {
                retry = button;
            }
            find(*child);
        }
    };
    find(toast);
    REQUIRE(retry != nullptr);
    fixture.click(*retry);
    CHECK(retried == 1);
    CHECK(fixture.window->toasts().toasts().empty());

    for (int i = 0; i < 5; ++i) {
        fixture.window->toast({.title = "Toast " + std::to_string(i)});
    }
    fixture.layout();
    auto toasts = fixture.window->toasts().toasts();
    REQUIRE(toasts.size() == ToastStack::limit);
    CHECK(toasts.front()->options().title == "Toast 2");
    CHECK(toasts.back()->options().title == "Toast 4");
    // Toasts don't take the focus from the page, nor Escape
    CHECK_FALSE(fixture.window->overlay().dismissTop());
}

// endregion
