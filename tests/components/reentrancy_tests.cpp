// Handlers that remove, close or restyle what is dispatching them, from the review's stress cases
// (review-2026-11.md): clean under AddressSanitizer, kept as regression tests. The cases that found
// bugs are the hidden [asan] tests in tests/asan/use_after_free_tests.cpp.
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/Dialog.hpp>
#include <psychic-ui/components/List.hpp>
#include <psychic-ui/components/Menu.hpp>
#include <psychic-ui/components/MenuButton.hpp>
#include <psychic-ui/components/Select.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/components/Toast.hpp> // IWYU pragma: keep: toast({...}), a ToastOptions, which include-cleaner misses
#include <psychic-ui/components/Tree.hpp>
#include <psychic-ui/components/DataGrid.hpp>
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/Chip.hpp>
#include <psychic-ui/components/SegmentedControl.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/MenuBar.hpp>
#include <psychic-ui/components/CheckBox.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/Sidebar.hpp>
#include <psychic-ui/skins/float/FloatSkins.hpp> // IWYU pragma: keep: skinSet<FloatSkins>(), which include-cleaner misses
#include <psychic-ui/themes/pivotal.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Popup.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/style/Values.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using namespace std::chrono_literals;

namespace {
    struct F {
        std::shared_ptr<TestWindow>       window{std::make_shared<TestWindow>()};
        std::unique_ptr<FakeSystemWindow> sys{std::make_unique<FakeSystemWindow>(window, 800, 600)};

        void layout() const { sys->layout(); }
        static std::pair<float, float> center(const Div &div) {
            int x = 0;
            int y = 0;
            div.localToGlobal(x, y, div.getWidth() / 2, div.getHeight() / 2);
            return {float(x), float(y)};
        }
        void press(float x, float y, MouseButton b = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = b, .down = true});
        }
        void release(float x, float y, MouseButton b = MouseButton::LEFT) {
            window->handleMouseButtonChange({.x = x, .y = y, .button = b, .down = false});
        }
        void click(const Div &div) {
            auto [x, y] = center(div);
            press(x, y);
            release(x, y);
            layout();
        }
        void move(float x, float y) { window->handleMouseMove({.x = x, .y = y}, false); }
        void key(Key k, Mod mod = Mod{}) { window->handleKeyPress(k, mod); layout(); }
    };
}

TEST_CASE("Reentrancy: remove a button from its own click", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    b.onClick([&parent, &b]() { parent.remove(b); });
    fixture.click(b);
    fixture.layout();
    CHECK(parent.children().empty());
}

TEST_CASE("Reentrancy: remove a button from its own mousePressed", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    b.onMousePress([&parent, &b]() { parent.remove(b); });
    fixture.click(b);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove a button from its own mouseReleased", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    b.onMouseRelease([&parent, &b]() { parent.remove(b); });
    b.onClick([]() {});
    fixture.click(b);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove the parent of a button from its click", "[reentrancy]") {
    F fixture;
    auto &grand  = fixture.window->appContainer().add<Div>();
    auto &parent = grand.add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    b.onClick([&grand, &parent]() { grand.removeAll(); (void) parent; });
    fixture.click(b);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove focused text input on key press", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &t      = parent.add<TextInput>("hello");
    fixture.layout();
    fixture.click(t);
    t.onKeyPress([&parent, &t]() { parent.remove(t); });
    fixture.key(Key::A);
    fixture.key(Key::TAB);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove focused div on blur", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &a      = parent.add<Button>("a");
    auto &b      = parent.add<Button>("b");
    (void) b;
    fixture.layout();
    fixture.key(Key::TAB);
    a.onBlur([&parent, &a]() { parent.remove(a); });
    fixture.key(Key::TAB);
    fixture.key(Key::TAB);
}

TEST_CASE("Reentrancy: close a popup from its closed handler", "[reentrancy]") {
    const F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, b);
    fixture.layout();
    menu.onClose([&menu]() { menu.close(); });
    menu.close();
    fixture.layout();
}

TEST_CASE("Reentrancy: open another menu from a menu's closed handler", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    Menu &menu = fixture.window->openMenu({Menu::item("One", []() {})}, b);
    fixture.layout();
    Window *w = fixture.window.get();
    menu.onClose([w, &b]() { w->openMenu({Menu::item("Two", []() {})}, b); });
    fixture.key(Key::ESCAPE);
    fixture.layout();
    fixture.key(Key::ESCAPE);
}

TEST_CASE("Reentrancy: a menu item callback removes the anchor and opens a menu", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("a");
    fixture.layout();
    Window *w = fixture.window.get();
    w->openMenu({Menu::item("One", [&parent, &b, w]() {
        parent.remove(b);
        w->openMenu({Menu::item("x", []() {})}, 10, 10);
    })}, b);
    fixture.layout();
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
    fixture.layout();
}

TEST_CASE("Reentrancy: a menu item callback closes the menu itself and the window menu", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    Window     *w    = fixture.window.get();
    const Menu &menu = w->openMenu({Menu::item("One", [w]() { w->closeMenu(); w->overlay().closeAll<Popup>(); })}, b);
    (void) menu;
    fixture.layout();
    auto *row = menu.rows().at(0); (void) row;
    fixture.click(*row);
    fixture.layout();
}

TEST_CASE("Reentrancy: submenu chosen item closes everything", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    Window *w = fixture.window.get();
    w->openMenu({Menu::item("Sub", {Menu::item("Leaf", [w]() { w->overlay().closeAll<Popup>(); })})}, b);
    fixture.layout();
    fixture.key(Key::DOWN);
    fixture.key(Key::RIGHT);
    fixture.key(Key::ENTER);
    fixture.layout();
}

TEST_CASE("Reentrancy: destroy window while popups are open", "[reentrancy]") {
    auto fixture = std::make_unique<F>();
    auto &b = fixture->window->appContainer().add<Button>("a").tooltip("tip");
    auto &s = fixture->window->appContainer().add<Select>(std::vector<std::string>{"A", "B"}, 0);
    fixture->layout();
    fixture->window->openMenu({Menu::item("Sub", {Menu::item("Leaf", []() {})})}, b);
    fixture->layout();
    fixture->key(Key::DOWN);
    fixture->key(Key::RIGHT);
    fixture->window->overlay().open<Dialog>("Hi").action("OK", []() {});
    fixture->window->toast({.title = "t"});
    fixture->layout();
    (void) s;
    fixture->sys.reset();
    fixture->window.reset();
    fixture.reset();
}

TEST_CASE("Reentrancy: destroy window (system window first kept) while popups open", "[reentrancy]") {
    auto window = std::make_shared<TestWindow>();
    auto sys    = std::make_unique<FakeSystemWindow>(window, 800, 600);
    auto &b     = window->appContainer().add<Button>("a");
    sys->layout();
    window->openMenu({Menu::item("One", []() {})}, b);
    window->toast({.title = "t"});
    sys->layout();
    window.reset();          // sys still holds a ref through testWindow
    sys.reset();
}

TEST_CASE("Reentrancy: remove the anchor of an open tooltip", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("a").tooltip("tip");
    fixture.layout();
    auto [x, y] = F::center(b);
    fixture.move(x, y);
    fixture.window->updatePopups(std::chrono::steady_clock::now().time_since_epoch());
    fixture.window->updatePopups(std::chrono::steady_clock::now().time_since_epoch() + 1s);
    fixture.layout();
    parent.remove(b);
    fixture.layout();
    fixture.window->updatePopups(std::chrono::steady_clock::now().time_since_epoch() + 2s);
    fixture.layout();
    fixture.move(x + 1, y);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove a tooltip's div before its delay ends", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("a").tooltip("tip");
    fixture.layout();
    auto [x, y] = F::center(b);
    fixture.move(x, y);
    auto start = std::chrono::steady_clock::now().time_since_epoch();
    fixture.window->updatePopups(start);
    parent.remove(b);
    fixture.window->updatePopups(start + 1s);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove the anchor of an open menu and select", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &s      = parent.add<Select>(std::vector<std::string>{"A", "B"}, 0);
    fixture.layout();
    fixture.click(s);
    fixture.layout();
    parent.remove(s);
    fixture.layout();
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
}

TEST_CASE("Reentrancy: select removes itself on change", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &s      = parent.add<Select>(std::vector<std::string>{"A", "B"}, 0);
    fixture.layout();
    s.onChange([&parent, &s]() { parent.remove(s); });
    fixture.click(s);
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
}

TEST_CASE("Reentrancy: remove a tree node holding the selection / collapse during change", "[reentrancy]") {
    F fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto &root = tree.node("root");
    auto &kid  = root.node("kid");
    kid.node("grandkid");
    root.expanded(true);
    kid.expanded(true);
    fixture.layout();
    tree.onExpansionChange([&kid](TreeNode *node, bool) {
        if (node == &kid && kid.parent()) {
            kid.parent()->remove(kid);
        }
    });
    tree.onSelectionChange([](TreeNode *) {});
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    fixture.key(Key::DOWN);
    fixture.key(Key::LEFT);
    fixture.key(Key::LEFT);
    fixture.key(Key::ENTER);
    fixture.layout();
}

TEST_CASE("Reentrancy: sort a data grid from its selection change and remove rows", "[reentrancy]") {
    F fixture;
    auto &grid = fixture.window->appContainer().add<DataGrid>();
    grid.columns({{"Name"}, {.title = "Size", .width = 80}});
    for (int i = 0; i < 6; ++i) {
        grid.row({"n" + std::to_string(i), std::to_string(10 - i)});
    }
    fixture.layout();
    grid.onSelectionChange([&grid](DataGridRow *) { grid.sort(1, SortOrder::Ascending); });
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    fixture.key(Key::DOWN);
    fixture.layout();
}

TEST_CASE("Reentrancy: change theme and skin set inside styleUpdated / mid event", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    auto &t = fixture.window->appContainer().add<TextInput>("hello");
    auto &toggle = fixture.window->appContainer().add<Switch>();
    (void) toggle;
    fixture.layout();
    Window *w = fixture.window.get();
    int     n = 0;
    b.onClick([w, &n]() {
        if (n++ % 2) {
            w->skinSet<FloatSkins>();
        } else {
            w->skinSet<PivotalSkins>();
        }
        w->theme(themes::pivotalLight);
    });
    fixture.click(b);
    fixture.click(b);
    fixture.click(t);
    t.onKeyPress([w]() { w->skinSet<FloatSkins>(); });
    fixture.key(Key::A);
    fixture.key(Key::BACKSPACE);
    fixture.layout();
}

namespace {
    struct ThemeFlipper : Div {
        Window *w;
        int     n{0};
        explicit ThemeFlipper(Window *w) : w(w) {}
        void styleUpdated() override {
            Div::styleUpdated();
            if (n++ < 3) {
                w->theme(n % 2 ? themes::pivotalLight : themes::pivotalDark);
            }
        }
    };
    struct SkinFlipper : Div {
        Window *w;
        int     n{0};
        explicit SkinFlipper(Window *w) : w(w) {}
        void styleUpdated() override {
            Div::styleUpdated();
            if (n++ < 3) {
                if (n % 2) {
                    w->skinSet<FloatSkins>();
                } else {
                    w->skinSet<PivotalSkins>();
                }
            }
        }
    };
}

TEST_CASE("Reentrancy: theme switched inside styleUpdated", "[reentrancy]") {
    const F fixture;
    fixture.window->appContainer().add<Button>("a");
    fixture.window->appContainer().add<ThemeFlipper>(fixture.window.get());
    fixture.window->appContainer().add<TextInput>("t");
    fixture.layout();
    fixture.layout();
}

TEST_CASE("Reentrancy: skin set switched inside styleUpdated", "[reentrancy]") {
    const F fixture;
    fixture.window->appContainer().add<Button>("a");
    fixture.window->appContainer().add<SkinFlipper>(fixture.window.get());
    fixture.window->appContainer().add<TextInput>("t");
    fixture.window->appContainer().add<Switch>();
    fixture.layout();
    fixture.layout();
}

TEST_CASE("Reentrancy: re-hatch a button's skin from its own press", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    b.onMousePress([&b]() { b.skin("primary"); });
    b.onClick([&b]() { b.skin(""); });
    fixture.click(b);
    fixture.layout();
    fixture.click(b);
    fixture.layout();
}

TEST_CASE("Reentrancy: toast action removes all toasts and opens a dialog", "[reentrancy]") {
    F fixture;
    Window *w = fixture.window.get();
    auto &t   = w->toast({.title = "t", .actions = {{.label = "Go", .callback = [w]() {
        w->overlay().closeAll<Popup>();
        w->overlay().open<Dialog>("x");
    }}}});
    w->toast({.title = "u"});
    fixture.layout();
    Div *btn = nullptr;
    std::function<void(Div &)> find = [&](Div &div) {
        for (const auto &child: div.children()) {
            if (auto *button = dynamic_cast<Button *>(child.get()); button && !btn) {
                btn = button;
            }
            find(*child);
        }
    };
    find(t);
    REQUIRE(btn);
    fixture.click(*btn);
    fixture.layout();
    fixture.key(Key::ESCAPE);
}

TEST_CASE("Reentrancy: toasts time out while one is being clicked away; more than the limit", "[reentrancy]") {
    const F fixture;
    Window *w = fixture.window.get();
    for (int i = 0; i < 8; ++i) {
        w->toast({.title = "t" + std::to_string(i), .timeout = 1ms});
        fixture.layout();
    }
    auto start = std::chrono::steady_clock::now().time_since_epoch();
    w->updatePopups(start);
    w->updatePopups(start + 1s);
    fixture.layout();
    w->toast({.title = "z"});
    w->updatePopups(start + 2s);
    w->updatePopups(start + 10s);
    fixture.layout();
}

TEST_CASE("Reentrancy: dialog action closes and removes the opener", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("open");
    fixture.layout();
    fixture.key(Key::TAB);
    const Window *w = fixture.window.get();
    auto   &dialog = w->overlay().open<Dialog>("Hi");
    dialog.action("OK", [&parent, &b]() { parent.remove(b); });
    dialog.body().add<TextInput>("x");
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::TAB);
    fixture.key(Key::TAB);
    fixture.key(Key::ENTER);
    fixture.layout();
    fixture.key(Key::TAB);
}

TEST_CASE("Reentrancy: chip dismissed removes itself", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &chip   = parent.add<Chip>("x").removable(true);
    fixture.layout();
    chip.onDismiss([&parent, &chip]() { parent.remove(chip); });
    fixture.key(Key::TAB);
    fixture.key(Key::BACKSPACE);
    fixture.layout();
    fixture.key(Key::TAB);
}

TEST_CASE("Reentrancy: search field clears and removes itself on submit", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &s      = parent.add<SearchField>();
    fixture.layout();
    fixture.click(s);
    fixture.window->handleType("abc");
    fixture.layout();
    s.onSubmit([&parent, &s]() { parent.remove(s); });
    fixture.key(Key::ENTER);
    fixture.layout();
    fixture.key(Key::ESCAPE);
}

TEST_CASE("Reentrancy: context menu whose item removes the div with the context menu", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &div    = parent.add<Div>().size(100, 100);
    div.contextMenu({Menu::item("Delete", [&parent, &div]() { parent.remove(div); })});
    fixture.layout();
    auto [x, y] = F::center(div);
    fixture.press(x, y, MouseButton::RIGHT);
    fixture.release(x, y, MouseButton::RIGHT);
    fixture.layout();
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
    fixture.press(x, y, MouseButton::RIGHT);
    fixture.release(x, y, MouseButton::RIGHT);
    fixture.layout();
}

TEST_CASE("Reentrancy: touch long press then remove target before release", "[reentrancy]") {
    const F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x").tooltip("tip");
    fixture.layout();
    auto [x, y] = F::center(b);
    auto start  = std::chrono::steady_clock::now().time_since_epoch();
    fixture.window->handleTouchPress(x, y, start);
    fixture.window->updateGestures(start + 600ms);
    fixture.window->updatePopups(start + 600ms);
    fixture.layout();
    parent.remove(b);
    fixture.window->handleTouchMove(x + 30, y, start + 700ms);
    fixture.window->handleTouchRelease(x + 30, y, start + 800ms);
    fixture.layout();
}

TEST_CASE("Reentrancy: touch pan a scroller and remove it mid-fling", "[reentrancy]") {
    const F fixture;
    auto &parent   = fixture.window->appContainer().add<Div>();
    auto &scroller = parent.add<Div>().size(200, 200).overflow(Overflow::Scroll);
    for (int i = 0; i < 30; ++i) {
        scroller.add<Div>().height(40);
    }
    fixture.layout();
    auto [x, y] = F::center(scroller);
    auto start  = std::chrono::steady_clock::now().time_since_epoch();
    fixture.window->handleTouchPress(x, y, start);
    fixture.window->handleTouchMove(x, y - 20, start + 10ms);
    fixture.window->handleTouchMove(x, y - 60, start + 20ms);
    fixture.window->handleTouchRelease(x, y - 80, start + 30ms);
    fixture.window->updateGestures(start + 40ms);
    parent.remove(scroller);
    fixture.window->updateGestures(start + 60ms);
    fixture.window->updateGestures(start + 200ms);
    fixture.layout();
}

TEST_CASE("Reentrancy: press on a button, remove it, release elsewhere", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    auto [x, y] = F::center(b);
    fixture.press(x, y);
    parent.remove(b);
    fixture.move(x + 50, y + 50);
    fixture.release(x + 50, y + 50);
    fixture.layout();
}

TEST_CASE("Reentrancy: hovered div removed then mouse moves", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    auto [x, y] = F::center(b);
    fixture.move(x, y);
    b.onMouseExit([]() {});
    parent.remove(b);
    fixture.move(x + 1, y);
    fixture.move(500, 500);
    fixture.layout();
}

TEST_CASE("Reentrancy: mouseExited removes the div being exited", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &b      = parent.add<Button>("x");
    fixture.layout();
    auto [x, y] = F::center(b);
    fixture.move(x, y);
    b.onMouseExit([&parent, &b]() { parent.remove(b); });
    fixture.move(700, 500);
    fixture.layout();
}

TEST_CASE("Reentrancy: mouseEntered removes siblings on the path", "[reentrancy]") {
    F fixture;
    auto &outer = fixture.window->appContainer().add<Div>();
    auto &inner = outer.add<Div>().size(100, 100);
    auto &b     = inner.add<Button>("x");
    fixture.layout();
    inner.onMouseEnter([&outer]() { outer.removeAll(); });
    auto [x, y] = F::center(b);
    fixture.move(x, y);
    fixture.layout();
}

namespace {
    /**
     * A box in a bigger parent, each with its own cursor, the mouse over the parent beside the box
     */
    struct HoverFixture : F {
        Div               &parent{window->appContainer().add<Div>().size(200, 200).cursor(Cursor::Move)};
        Div               &box{parent.add<Div>().size(100, 100).cursor(Cursor::Hand)};
        std::weak_ptr<Div> alive{box.weak_from_this()};

        HoverFixture() {
            layout();
            int x = 0;
            int y = 0;
            parent.localToGlobal(x, y, 150, 150);
            move(static_cast<float>(x), static_cast<float>(y));
            REQUIRE(sys->cursor == Cursor::Move);
        }

        /**
         * Moves onto the box, whose handler removes it, then again: the cursor stays the parent's
         */
        void moveOntoBox() {
            auto [x, y] = center(box);
            move(x, y);
            CHECK(alive.expired()); // Nothing but the dispatch kept it
            CHECK(sys->cursor == Cursor::Move);
            move(x + 1, y);
            CHECK(sys->cursor == Cursor::Move);
            layout();
        }
    };
}

TEST_CASE("Reentrancy: remove a div from its own mouseEntered", "[reentrancy]") {
    HoverFixture fixture;
    int          entered = 0;
    fixture.box.onMouseEnter([&fixture, &entered]() {
        ++entered;
        fixture.parent.remove(fixture.box);
        CHECK_FALSE(fixture.alive.expired()); // The dispatch still uses it
    });
    fixture.moveOntoBox();
    CHECK(entered == 1);
    CHECK(fixture.parent.children().empty());
}

TEST_CASE("Reentrancy: remove a div from its own mouseMoved", "[reentrancy]") {
    HoverFixture fixture;
    int          moved = 0;
    fixture.box.onMouseMove([&fixture, &moved]() {
        ++moved;
        fixture.parent.remove(fixture.box);
        CHECK_FALSE(fixture.alive.expired()); // The dispatch still uses it
    });
    fixture.moveOntoBox();
    CHECK(moved == 1);
    CHECK(fixture.parent.children().empty());
}

TEST_CASE("Reentrancy: remove the parent of a div from its mouseEntered", "[reentrancy]") {
    F     fixture;
    auto &grand  = fixture.window->appContainer().add<Div>();
    auto &parent = grand.add<Div>().size(200, 200);
    auto &box    = parent.add<Div>().size(100, 100).cursor(Cursor::Hand);
    fixture.layout();
    box.onMouseEnter([&grand]() { grand.removeAll(); });
    auto [x, y] = F::center(box);
    fixture.move(x, y);
    CHECK(fixture.sys->cursor != Cursor::Hand);
    CHECK(grand.children().empty());
    fixture.move(x + 1, y);
    fixture.layout();
}

TEST_CASE("Reentrancy: menu radio callback closes the overlay and switches skin set", "[reentrancy]") {
    F fixture;
    auto &b = fixture.window->appContainer().add<Button>("a");
    fixture.layout();
    Window *w     = fixture.window.get();
    auto    group = std::make_shared<MenuRadioGroup>("0", [w](const std::string &) {
        w->skinSet<FloatSkins>();
        w->overlay().closeAll<Popup>();
    });
    w->openMenu({Menu::radio(group, "A", "0"), Menu::radio(group, "B", "1")}, b);
    fixture.layout();
    fixture.key(Key::DOWN);
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
}

TEST_CASE("Reentrancy: data grid removes the selected row on selection change (keys)", "[reentrancy]") {
    F fixture;
    auto &grid = fixture.window->appContainer().add<DataGrid>();
    grid.columns({{"Name"}});
    for (int i = 0; i < 5; ++i) {
        grid.row({"n" + std::to_string(i)});
    }
    fixture.layout();
    grid.onSelectionChange([](DataGridRow *r) {
        if (r && r->parent()) {
            r->parent()->remove(*r);
        }
    });
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    fixture.key(Key::DOWN);
    fixture.layout();
}

// A row removed by the handler its own selection called. The first ones keep the row, to see what is done to it once
// it left; freed, it would only show under AddressSanitizer (the [asan] M4 tests).

TEST_CASE("Reentrancy: a list row removed as the keys select it doesn't take the focus", "[reentrancy]") {
    F     fixture;
    auto &list   = fixture.window->appContainer().add<List>();
    auto &after  = fixture.window->appContainer().add<Button>("After");
    auto &first  = list.row("a");
    auto &second = list.row("b");
    auto &third  = list.row("c");
    list.row("d");
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    REQUIRE(second.hasFocus());

    const auto removed = third.shared_from_this();
    list.onSelectionChange([&](const ListRow *row) {
        if (row == &third) {
            list.remove(third);
        }
    });
    fixture.key(Key::DOWN);
    CHECK_FALSE(third.hasFocus());
    CHECK(list.selection() == nullptr);
    // The focus stays where it was, and Tab goes on from there and comes back to the list: at its first row, as
    // nothing is selected
    CHECK(fixture.window->focusedDiv() == &second);
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &after);
    fixture.key(Key::TAB, Mod{.shift = true});
    CHECK(fixture.window->focusedDiv() == &first);
    fixture.key(Key::DOWN);
    CHECK(list.selection() == &second);
}

TEST_CASE("Reentrancy: a data grid row freed as the keys select it leaves the grid reachable by Tab", "[reentrancy]") {
    F     fixture;
    auto &grid = fixture.window->appContainer().add<DataGrid>();
    grid.columns({{"Name"}});
    auto &first = grid.row({"a"});
    grid.row({"b"});
    grid.row({"c"});
    fixture.layout();
    fixture.key(Key::TAB); // The column's sort button
    fixture.key(Key::TAB);
    REQUIRE(first.hasFocus());

    std::weak_ptr<Div> removed{};
    grid.onSelectionChange([&removed](DataGridRow *row) {
        if (row && removed.expired()) {
            removed = row->weak_from_this();
            row->parent()->remove(*row);
        }
    });
    fixture.key(Key::DOWN);
    CHECK(removed.expired());
    CHECK(grid.selection() == nullptr);
    CHECK(fixture.window->focusedDiv() == &first);
    CHECK(first.focusEnabled());
}

TEST_CASE("Reentrancy: a list row removed by its own click leaves the list reachable by Tab", "[reentrancy]") {
    F     fixture;
    auto &list   = fixture.window->appContainer().add<List>();
    auto &first  = list.row("a");
    auto &second = list.row("b");
    fixture.layout();
    list.onSelectionChange([&](const ListRow *row) {
        if (row == &second) {
            list.remove(second);
        }
    });
    fixture.click(second);
    CHECK(list.selection() == nullptr);
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &first);
}

TEST_CASE("Reentrancy: a list row moved to another list by its own click doesn't take the focus there", "[reentrancy]") {
    F     fixture;
    auto &list  = fixture.window->appContainer().add<List>();
    auto &other = fixture.window->appContainer().add<List>();
    auto &row   = list.row("a");
    list.row("b");
    fixture.layout();
    list.onSelectionChange([&](const ListRow *selected) {
        if (selected == &row) {
            other.add(row.shared_from_this());
        }
    });
    fixture.click(row);
    CHECK(row.parent() == &other);
    CHECK_FALSE(row.hasFocus());
    CHECK(list.selection() == nullptr);
}

TEST_CASE("Reentrancy: a tree node removed as the keys select it doesn't take the focus", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto &a    = tree.node("a");
    auto &kid  = a.node("a1");
    a.expanded(true);
    fixture.layout();
    fixture.key(Key::TAB);
    REQUIRE(a.row().hasFocus());

    const auto removed = kid.shared_from_this();
    tree.onSelectionChange([&kid](const TreeNode *node) {
        if (node == &kid && kid.parent()) {
            kid.parent()->remove(kid);
        }
    });
    fixture.key(Key::RIGHT);
    CHECK_FALSE(kid.row().hasFocus());
    CHECK(tree.selection() == nullptr);
    CHECK(fixture.window->focusedDiv() == &a.row());
    CHECK(a.row().focusEnabled());
}

TEST_CASE("Reentrancy: tree nodes removed as the selection moves to one and then to none", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    tree.node("a");
    auto &b = tree.node("b");
    tree.node("c");
    fixture.layout();
    fixture.key(Key::TAB);
    const auto removed = b.shared_from_this(); // Its row learns only after the handler that the node left
    tree.onSelectionChange([&](const TreeNode *node) {
        if (node == &b) {
            tree.remove(b);
        } else if (!node) {
            tree.removeAll();
        }
    });
    fixture.key(Key::DOWN);
    CHECK(tree.selection() == nullptr);
    CHECK_FALSE(b.row().hasFocus());
    CHECK(tree.nodes().empty());
}

TEST_CASE("Reentrancy: a tree node removed as its collapse selects it doesn't take the focus", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto &a    = tree.node("a");
    auto &kid  = a.node("a1");
    auto &b    = tree.node("b");
    a.expanded(true);
    fixture.layout();
    tree.select(&kid.row());
    fixture.window->requestFocus(&kid.row(), true);

    const auto removed   = a.shared_from_this();
    bool       collapsed = false;
    tree.onSelectionChange([&](const TreeNode *node) {
        if (node == &a && a.parent()) {
            tree.remove(a);
        }
    });
    tree.onExpansionChange([&collapsed](TreeNode *, bool) { collapsed = true; });
    a.expanded(false);
    CHECK_FALSE(a.row().hasFocus());
    CHECK_FALSE(collapsed); // It isn't the tree's any more
    CHECK(tree.selection() == nullptr);
    CHECK(b.row().focusEnabled());
}

TEST_CASE("Reentrancy: a tree node freed as its collapse selects it", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto &a    = tree.node("a");
    auto &kid  = a.node("a1");
    auto &b    = tree.node("b");
    a.expanded(true);
    fixture.layout();
    tree.select(&kid.row());
    const std::weak_ptr<Div> removed = a.weak_from_this();
    tree.onSelectionChange([&tree, &a](const TreeNode *node) {
        if (node == &a) {
            tree.remove(a);
        }
    });
    a.expanded(false);
    CHECK(removed.expired());
    CHECK(tree.selection() == nullptr);
    CHECK(b.row().focusEnabled());
}

TEST_CASE("Reentrancy: a tree node removed as its collapse focuses it doesn't take the Tab stop", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto &a    = tree.node("a");
    auto &kid  = a.node("a1");
    auto &b    = tree.node("b");
    a.expanded(true);
    a.row().enabled(false);
    fixture.layout();
    fixture.key(Key::TAB); // Skips disabled a.row(), making kid.row() the focused Tab stop with no selection
    REQUIRE(kid.row().hasFocus());
    REQUIRE(tree.selection() == nullptr);
    a.row().enabled(true);
    REQUIRE_FALSE(a.row().focusEnabled());

    const auto removed   = a.shared_from_this();
    bool       collapsed = false;
    a.row().onFocus([&tree, &a]() {
        if (a.parent()) {
            tree.remove(a);
        }
    });
    tree.onExpansionChange([&collapsed](TreeNode *, bool) { collapsed = true; });
    a.expanded(false);
    CHECK_FALSE(a.row().hasFocus());
    CHECK_FALSE(a.row().focusEnabled());
    CHECK_FALSE(collapsed);
    CHECK(b.row().focusEnabled());
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &b.row());
}

TEST_CASE("Reentrancy: a tree node freed as its collapse focuses it", "[reentrancy]") {
    F     fixture;
    auto &tree = fixture.window->appContainer().add<Tree>();
    auto  node = std::shared_ptr<TreeNode>(std::make_unique<TreeNode>("a")); // Apart from its control block
    auto &a    = tree.add(node);
    auto &kid  = a.node("a1");
    auto &b    = tree.node("b");
    a.expanded(true);
    fixture.layout();
    SECTION("child selected") {
        tree.select(&kid.row());
    }
    SECTION("sibling selected") {
        tree.select(&b.row());
    }
    fixture.window->requestFocus(&kid.row(), true);
    const std::weak_ptr<Div> removed = a.weak_from_this();
    node.reset();

    bool collapsed = false;
    a.row().onFocus([&tree, &a]() {
        if (a.parent()) {
            tree.remove(a);
        }
    });
    tree.onExpansionChange([&collapsed](TreeNode *, bool) { collapsed = true; });
    a.expanded(false);
    CHECK(removed.expired());
    CHECK_FALSE(collapsed);
    CHECK(b.row().focusEnabled());
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &b.row());
}

TEST_CASE("Reentrancy: a tree removed as collapsing a node focuses it", "[reentrancy]") {
    F     fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto  owned  = std::shared_ptr<Tree>(std::make_unique<Tree>()); // Apart from its control block
    auto &tree   = parent.add(owned);
    auto &a      = tree.node("a");
    auto &kid    = a.node("a1");
    a.expanded(true);
    fixture.layout();
    fixture.window->requestFocus(&kid.row(), true);
    const std::weak_ptr<Div> removed = tree.weak_from_this();
    owned.reset();

    a.row().onFocus([&parent, &tree]() {
        if (tree.parent()) {
            parent.remove(tree);
        }
    });
    a.expanded(false);
    CHECK(removed.expired());
    CHECK(parent.children().empty());
}

TEST_CASE("Reentrancy: a sidebar item removed as its collapse focuses it doesn't take the Tab stop", "[reentrancy]") {
    F     fixture;
    auto &sidebar = fixture.window->appContainer().add<Sidebar>();
    auto &section = sidebar.section("S");
    auto &a       = section.item("a");
    auto &kid     = a.item("a1");
    auto &b       = section.item("b");
    a.expanded(true);
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    REQUIRE(kid.hasFocus());
    REQUIRE_FALSE(a.focusEnabled());

    const auto removed = a.shared_from_this();
    a.onFocus([&section, &a]() {
        if (a.parent()) {
            section.remove(a);
        }
    });
    a.expanded(false);
    CHECK_FALSE(a.hasFocus());
    CHECK_FALSE(a.focusEnabled());
    CHECK(b.focusEnabled());
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &b);
}

TEST_CASE("Reentrancy: a sidebar item freed as its collapse focuses it", "[reentrancy]") {
    F     fixture;
    auto &sidebar = fixture.window->appContainer().add<Sidebar>();
    auto &section = sidebar.section("S");
    auto  owned   = std::shared_ptr<SidebarItem>(std::make_unique<SidebarItem>("a")); // Apart from its control block
    auto &a       = section.add(owned);
    auto &kid     = a.item("a1");
    auto &b       = section.item("b");
    a.expanded(true);
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    REQUIRE(kid.hasFocus());
    const std::weak_ptr<Div> removed = a.weak_from_this();
    owned.reset();

    a.onFocus([&section, &a]() {
        if (a.parent()) {
            section.remove(a);
        }
    });
    a.expanded(false);
    CHECK(removed.expired());
    CHECK(b.focusEnabled());
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &b);
}

TEST_CASE("Reentrancy: a sidebar removed as collapsing an item focuses it", "[reentrancy]") {
    F     fixture;
    auto &parent  = fixture.window->appContainer().add<Div>();
    auto  owned   = std::shared_ptr<Sidebar>(std::make_unique<Sidebar>()); // Apart from its control block
    auto &sidebar = parent.add(owned);
    auto &section = sidebar.section("S");
    auto &a       = section.item("a");
    auto &kid     = a.item("a1");
    a.expanded(true);
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    REQUIRE(kid.hasFocus());
    const std::weak_ptr<Div> removed = sidebar.weak_from_this();
    owned.reset();

    a.onFocus([&parent, &sidebar]() {
        if (sidebar.parent()) {
            parent.remove(sidebar);
        }
    });
    a.expanded(false);
    CHECK(removed.expired());
    CHECK(parent.children().empty());
}

TEST_CASE("Reentrancy: detached row removed in selection handler clears its owner", "[reentrancy]") {
    struct ProbeRow : SelectableRow {
        bool hasOwner() const { return owner() != nullptr; }
    };

    std::shared_ptr<Div> held{};
    ProbeRow            *detached{nullptr};
    ProbeRow            *sibling{nullptr};
    {
        F    fixture;
        auto list = std::shared_ptr<List>(std::make_unique<List>());
        fixture.window->appContainer().add(list);
        auto &first   = list->add<Div>().add<ProbeRow>();
        auto &wrapper = list->add<Div>();
        auto &second  = wrapper.add<ProbeRow>();
        auto &nested  = wrapper.add<ProbeRow>();
        fixture.layout();
        REQUIRE(first.hasOwner());
        REQUIRE(second.hasOwner());
        REQUIRE(nested.hasOwner());

        held     = wrapper.shared_from_this();
        detached = &second;
        sibling  = &nested;
        list->onSelectionChange([&](const ListRow *) {
            if (wrapper.parent()) {
                list->remove(wrapper);
            }
        });
        fixture.key(Key::TAB);
        fixture.key(Key::DOWN);
        CHECK(list->selection() == nullptr);
        // stillIn() -> forget() clears the selected detached row's owner right away
        CHECK_FALSE(second.hasOwner());
    }
    // Once the RowGroup is gone, any other row still inside the detached subtree also has no live owner
    CHECK_FALSE(detached->hasOwner());
    CHECK_FALSE(sibling->hasOwner());
    held.reset();
}

TEST_CASE("Reentrancy: a detached tree node removed in onSelectionChange can outlive its tree", "[reentrancy]") {
    std::shared_ptr<TreeNode> held{};
    {
        F    fixture;
        auto tree = std::shared_ptr<Tree>(std::make_unique<Tree>()); // Apart from its control block, for ASan
        fixture.window->appContainer().add(tree);
        auto &a = tree->node("a");
        auto &b = tree->node("b");
        auto &c = b.node("b1");
        b.expanded(true);
        fixture.layout();

        SECTION("removed on keyboard selection") {
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->onSelectionChange([&](const TreeNode *node) {
                if (node == &b && b.parent()) {
                    tree->remove(b);
                }
            });
            fixture.key(Key::TAB);
            fixture.key(Key::DOWN);
            CHECK(tree->selection() == nullptr);
            CHECK(a.row().focusEnabled());
        }
        SECTION("removed on click selection") {
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->onSelectionChange([&](const TreeNode *node) {
                if (node == &b && b.parent()) {
                    tree->remove(b);
                }
            });
            fixture.click(b.row());
            CHECK(tree->selection() == nullptr);
        }
        SECTION("removed on collapse selection") {
            tree->select(&c.row());
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->onSelectionChange([&](const TreeNode *node) {
                if (node == &b && b.parent()) {
                    tree->remove(b);
                }
            });
            b.expanded(false);
            CHECK(tree->selection() == nullptr);
            CHECK(a.row().focusEnabled());
        }
        SECTION("removed together with the tree in onSelectionChange") {
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->onSelectionChange([&](const TreeNode *node) {
                if (node == &b && b.parent()) {
                    tree->remove(b);
                    fixture.window->appContainer().remove(*tree);
                }
            });
            fixture.key(Key::TAB);
            fixture.key(Key::DOWN);
            tree.reset();
        }
        SECTION("parent removed when child is selected") {
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->onSelectionChange([&](const TreeNode *node) {
                if (node == &c && b.parent()) {
                    tree->remove(b);
                }
            });
            fixture.click(c.row());
            CHECK(tree->selection() == nullptr);
        }
        SECTION("removed directly with nested children") {
            held = std::static_pointer_cast<TreeNode>(b.shared_from_this());
            tree->remove(b);
        }
    }
    // Tree is destroyed above; destroying held must not dereference the freed Tree
    held.reset();
}

TEST_CASE("Reentrancy: a tree node moved to another tree in onSelectionChange keeps its new owner", "[reentrancy]") {
    F    fixture;
    auto tree1 = std::shared_ptr<Tree>(std::make_unique<Tree>());
    auto tree2 = std::shared_ptr<Tree>(std::make_unique<Tree>());
    fixture.window->appContainer().add(tree1);
    fixture.window->appContainer().add(tree2);
    auto &a = tree1->node("a");
    auto &b = tree1->node("b");
    fixture.layout();

    tree1->onSelectionChange([&](const TreeNode *node) {
        if (node == &b && b.parent() == tree1.get()) {
            tree2->add(b.shared_from_this());
        }
    });
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    CHECK(tree1->selection() == nullptr);
    CHECK(a.row().focusEnabled());
    CHECK(tree2->selectedNode() == &b);

    // Destroy tree1 first, then destroy b while tree2 is still alive: tree2 must still forget b
    fixture.window->appContainer().remove(*tree1);
    tree1.reset();
    tree2->remove(b);
    CHECK(tree2->selection() == nullptr);
}

TEST_CASE("Reentrancy: detached nested sidebar items outlive their sidebar and don't mutate it", "[reentrancy]") {
    std::shared_ptr<SidebarItem> held{};
    {
        F    fixture;
        auto sidebar = std::shared_ptr<Sidebar>(std::make_unique<Sidebar>());
        auto &plain  = fixture.window->appContainer().add<Div>();
        fixture.window->appContainer().add(sidebar);
        auto &section = sidebar->section("S");
        auto &first   = section.item("First");
        auto &parent  = section.item("Parent");
        auto &child   = parent.item("Child").selectable(false);
        parent.expanded(true);
        fixture.layout();
        REQUIRE(first.focusEnabled());

        held = std::static_pointer_cast<SidebarItem>(parent.shared_from_this());
        section.remove(parent);

        // Moving the detached parent (with its nested child) into a plain Div and clicking the child must not
        // steal the sidebar's Tab stop
        plain.add(parent.shared_from_this());
        fixture.layout();
        fixture.click(child);
        CHECK(first.focusEnabled());
        CHECK_FALSE(child.focusEnabled());
    }
    held.reset();
}

TEST_CASE("Reentrancy: a sidebar item removed as a key makes it current leaves the sidebar reachable by Tab", "[reentrancy]") {
    F     fixture;
    auto &sidebar = fixture.window->appContainer().add<Sidebar>();
    auto &section = sidebar.section("S");
    auto &first   = section.item("a");
    auto &second  = section.item("b");
    fixture.layout();
    fixture.key(Key::TAB);
    fixture.key(Key::DOWN);
    REQUIRE(second.hasFocus());
    sidebar.onChange([&](const SidebarItem *item) {
        if (item == &second) {
            section.remove(second);
        }
    });
    fixture.key(Key::ENTER);
    CHECK(sidebar.current() == nullptr);
    fixture.key(Key::TAB);
    CHECK(fixture.window->focusedDiv() == &first);
}

TEST_CASE("Reentrancy: list removes itself on selection change (keys)", "[reentrancy]") {
    F     fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &list   = parent.add<List>();
    list.row("a");
    list.row("b");
    fixture.layout();
    fixture.key(Key::TAB);
    const std::weak_ptr<Div> removed = list.weak_from_this();
    list.onSelectionChange([&parent, &list](ListRow *) { parent.remove(list); });
    fixture.key(Key::DOWN);
    CHECK(removed.expired());
}

TEST_CASE("Reentrancy: list removes itself on selection change (click)", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    auto &list   = parent.add<List>();
    auto &a      = list.row("a");
    list.row("b");
    fixture.layout();
    list.onSelectionChange([&parent, &list](ListRow *) {
        if (list.parent()) {
            parent.remove(list);
        }
    });
    fixture.click(a);
    fixture.layout();
}

TEST_CASE("Reentrancy: menu bar removed by its own item", "[reentrancy]") {
    F fixture;
    auto &parent = fixture.window->appContainer().add<Div>();
    MenuBar *bar = nullptr;
    bar = &parent.add<MenuBar>(std::vector<std::shared_ptr<MenuItem>>{
        Menu::item("File", {Menu::item("Quit", [&parent, &bar]() { parent.remove(*bar); })}),
        Menu::item("Edit", {Menu::item("Copy", []() {})})});
    fixture.layout();
    const Div *trigger = bar->children().size() > 1 ? bar->children()[1].get() : bar->children()[0].get();
    fixture.click(*trigger);
    fixture.key(Key::DOWN);
    fixture.key(Key::ENTER);
    fixture.layout();
    fixture.layout();
}

TEST_CASE("Reentrancy: window destroyed with focus and hover inside", "[reentrancy]") {
    auto fixture = std::make_unique<F>();
    auto &t = fixture->window->appContainer().add<TextInput>("x");
    auto &b = fixture->window->appContainer().add<Button>("b").tooltip("tip");
    fixture->layout();
    fixture->click(t);
    auto [x, y] = F::center(b);
    fixture->move(x, y);
    fixture->press(x, y);
    fixture.reset();
}

namespace {
    /**
     * A component that removes itself from its parent when it changes, then the keys that change it
     */
    template<class T, class... Args>
    void removeItselfOnChange(const std::vector<Key> &keys, Args &&...args) {
        F fixture;
        auto &parent = fixture.window->appContainer().add<Div>();
        auto &w      = parent.add<T>(std::forward<Args>(args)...);
        fixture.layout();
        w.onChange([&parent, &w]() {
            if (w.parent()) {
                parent.remove(w);
            }
        });
        fixture.key(Key::TAB);
        for (const Key k: keys) {
            fixture.key(k);
        }
        fixture.layout();
        fixture.key(Key::TAB);
    }
}

TEST_CASE("Reentrancy: switch removes itself on change", "[reentrancy]") {
    removeItselfOnChange<Switch>({Key::SPACE, Key::ENTER}, std::string{"s"});
}

TEST_CASE("Reentrancy: checkbox removes itself on change", "[reentrancy]") {
    removeItselfOnChange<CheckBox>({Key::SPACE, Key::SPACE}, std::string{"c"});
}

TEST_CASE("Reentrancy: segmented control removes itself on change", "[reentrancy]") {
    removeItselfOnChange<SegmentedControl>({Key::RIGHT, Key::RIGHT, Key::END}, std::vector<Segment>{{"A"}, {"B"}, {"C"}});
}

TEST_CASE("Reentrancy: number stepper removes itself on change", "[reentrancy]") {
    removeItselfOnChange<NumberStepper>({Key::UP, Key::UP, Key::DOWN}, 1.0);
}
