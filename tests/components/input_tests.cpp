#include <cmath>
#include <memory>
#include <string>
#include <tuple>
#include <typeinfo>
#include <utility>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <unicode/umachine.h>
#include <unicode/unistr.h>
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Skin.hpp>
#include <psychic-ui/components/Button.hpp>
#include <psychic-ui/components/ColorSwatches.hpp>
#include <psychic-ui/components/Icon.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/SearchField.hpp>
#include <psychic-ui/components/SegmentedControl.hpp>
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/Text.hpp>
#include <psychic-ui/components/TextArea.hpp>
#include <psychic-ui/components/TextInput.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include <psychic-ui/skins/base/ColorSwatchesSkinBase.hpp>
#include <psychic-ui/skins/base/NumberStepperSkinBase.hpp>
#include <psychic-ui/skins/base/SearchFieldSkinBase.hpp>
#include <psychic-ui/skins/base/SegmentedControlSkinBase.hpp>
#include <psychic-ui/skins/base/SwitchSkinBase.hpp>
#include <psychic-ui/skins/desk/DeskSkins.hpp>
#include <psychic-ui/skins/float/FloatSkins.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Values.hpp>
#include <psychic-ui/themes/Theme.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;

namespace {
    /**
     * Whether the skin is a T, not a subclass of it
     */
    template<class T>
    bool is(const std::shared_ptr<internal::SkinBase> &skin) {
        if (!skin) {
            return false;
        }
        // Dereferenced outside typeid, which would otherwise evaluate a call in its operand
        const internal::SkinBase &base = *skin;
        return typeid(base) == typeid(T);
    }

    struct Inputs {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            systemWindow{window, 800, 600};
        const Theme                 &theme{themes::pivotalDark};
        Div                         &column{window->appContainer().add<Div>()};

        Inputs() {
            column.alignItems(Align::Start).gap(8).padding(8);
        }

        void layout() { systemWindow.layout(); }

        static std::pair<int, int> at(const Div &div, int x, int y) {
            int windowX = 0;
            int windowY = 0;
            div.localToGlobal(windowX, windowY, x, y);
            return {windowX, windowY};
        }

        static std::pair<int, int> center(const Div &div) {
            return at(div, div.getWidth() / 2, div.getHeight() / 2);
        }

        void press(int x, int y) {
            window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = MouseButton::LEFT, .down = true});
        }

        void move(int x, int y) {
            window->handleMouseMove({.x = static_cast<float>(x), .y = static_cast<float>(y)}, false);
        }

        void release(int x, int y) {
            window->handleMouseButtonChange({.x = static_cast<float>(x), .y = static_cast<float>(y), .button = MouseButton::LEFT, .down = false});
            layout();
        }

        void click(const Div &div) {
            const auto [x, y] = center(div);
            press(x, y);
            release(x, y);
        }

        void key(Key key, Mod mod = Mod{}) {
            window->handleKeyPress(key, mod);
            layout();
        }

        void type(const std::string &text) {
            for (const char character: text) {
                window->handleType(icu::UnicodeString(static_cast<UChar32>(character)));
            }
            layout();
        }

        void tab() { key(Key::TAB); }
    };

    template<class T>
    T *part(Div &root, const std::string &className) {
        for (const auto &child: root.children()) {
            if (child->classNames().contains(className)) {
                if (auto *found = dynamic_cast<T *>(child.get())) {
                    return found;
                }
            }
            // NOLINTNEXTLINE(misc-const-correctness): returned as a mutable pointer, which the check misses
            if (T *found = part<T>(*child, className)) {
                return found;
            }
        }
        return nullptr;
    }

    std::vector<Div *> parts(Div &root, const std::string &className) {
        std::vector<Div *> found{};
        for (const auto &child: root.children()) {
            if (child->classNames().contains(className)) {
                found.push_back(child.get());
            }
            auto deeper = parts(*child, className);
            found.insert(found.end(), deeper.begin(), deeper.end());
        }
        return found;
    }
}

// region Text fields

TEST_CASE("TextInput: Tab focuses the field itself, so one can type", "[components][inputs][focus]") {
    Inputs fixture;
    auto &input = fixture.column.add<TextInput>();
    fixture.layout();

    fixture.tab();
    CHECK(input.hasFocus());
    CHECK(fixture.window->focusedDiv() == &input); // The field itself takes the keys
    fixture.type("abc");
    CHECK(input.text() == "abc");

    // Tab goes on from the field, not into its text
    auto &other = fixture.column.add<TextInput>();
    fixture.layout();
    fixture.tab();
    CHECK(fixture.window->focusedDiv() == &other);
    CHECK_FALSE(input.hasFocus());
}

// The layout's direction (TextDirection) doesn't reach the text, which Skia always lays out left to right: Start is the
// left in both, for the caret as for what one types
TEST_CASE("UB-128: an empty field's caret is where its alignment starts the text", "[components][inputs][text]") {
    /**
     * Records where the window says the caret is
     */
    struct CaretWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        int x{-1};
        int y{-1};
        int width{-1};
        int height{-1};
        int cursor{-1};

        void setTextInputArea(int areaX, int areaY, int areaWidth, int areaHeight, int areaCursor) override {
            x      = areaX;
            y      = areaY;
            width  = areaWidth;
            height = areaHeight;
            cursor = areaCursor;
        }
    };

    const auto  window = std::make_shared<TestWindow>();
    CaretWindow system{window};
    Div         &column = window->appContainer().add<Div>().alignItems(Align::Start).padding(8);
    constexpr int width = 180; // The room for the text
    // Start, Justify and End are at the other side right to left
    const std::vector<std::pair<TextAlign, std::pair<int, int>>> places{
        {TextAlign::Start, {0, width}}, {TextAlign::Left, {0, 0}}, {TextAlign::Justify, {0, width}},
        {TextAlign::Center, {width / 2, width / 2}}, {TextAlign::End, {width, 0}}, {TextAlign::Right, {width, width}}
    };

    // `beside` is what the field's skin puts at the end of its text
    auto check = [&](auto &field, float beside = 0.0f) {
        field.width(static_cast<float>(width) + 20 + beside).border(0).paddingHorizontal(10).lineHeight(20);
        for (const auto direction: {TextDirection::Ltr, TextDirection::Rtl}) {
            for (const auto &[align, sides]: places) {
                const int place = direction == TextDirection::Rtl ? sides.second : sides.first;
                CAPTURE(static_cast<int>(direction), static_cast<int>(align));
                field.textDirection(direction).textAlign(align).text("old");
                window->requestFocus(&field);
                system.layout();
                field.text("");
                system.layout();
                const Text &view = *field.skin()->textView();
                CAPTURE(view.multiline());
                REQUIRE(view.getWidth() == width); // As wide as the field's room, though empty
                REQUIRE(view.caretVisible());
                CHECK(view.offsetX() == 0.0f);

                auto checkLine = [&](unsigned int index, int line) {
                    CAPTURE(index, line);
                    const int top = line * 20;
                    CHECK(view.caretRect(index).fLeft == static_cast<float>(place));
                    CHECK(view.caretRect(index).fTop == static_cast<float>(top));
                    CHECK(view.indexAt(0.0f, static_cast<float>(top + 10)) == index);
                    CHECK(view.indexAt(static_cast<float>(width), static_cast<float>(top + 10)) == index);
                    // What the system is told: the line across the view, and the caret in it
                    CHECK(std::pair{system.x, system.y} == Inputs::at(view, 0, top));
                    CHECK(system.width == width);
                    CHECK(system.height == 20);
                    CHECK(system.cursor == place);
                };
                checkLine(0, 0);

                window->handleType(icu::UnicodeString(u"W"));
                system.layout();
                REQUIRE(field.caret() == 1);
                CHECK(view.caretRect(0).fLeft <= static_cast<float>(place) + 0.01f);
                CHECK(view.caretRect(1).fLeft >= static_cast<float>(place) - 0.01f);

                if (view.multiline()) {
                    field.text("a\n\nb\n").selection(2, 2);
                    system.layout();
                    checkLine(2, 1);
                    field.selection(5, 5);
                    system.layout();
                    checkLine(5, 3);
                }
            }
        }
    };

    SECTION("on one line") { check(column.add<TextInput>()); }
    SECTION("over a placeholder") { check(column.add<TextInput>().placeholder("Name")); }
    SECTION("on several lines") { check(column.add<TextArea>().height(120), themes::pivotalDark.metrics.scrollBar); }
}

TEST_CASE("UB-128: a number stepper emptied keeps its caret in the middle", "[components][inputs][text]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>().width(200);
    fixture.layout();
    fixture.window->requestFocus(&stepper);
    Mod ctrl{};
    ctrl.ctrl = true;
    fixture.key(Key::A, ctrl);
    fixture.key(Key::BACKSPACE);
    REQUIRE(stepper.text().empty());
    // Its value is centered by the default set's rules
    const Text &view = *stepper.skin()->textView();
    REQUIRE(view.computedStyle().textAlign() == TextAlign::Center);
    REQUIRE(view.getWidth() > 0);
    CHECK(view.caretRect(0).fLeft == static_cast<float>(view.getWidth()) / 2);
}

TEST_CASE("UB-176: spaces typed at the end of an aligned field keep its caret in it", "[components][inputs][text]") {
    /**
     * Records the caret's place told to the system, in the line's area
     */
    struct CaretWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        int width{-1};
        int cursor{-1};

        void setTextInputArea(int /*x*/, int /*y*/, int areaWidth, int /*height*/, int areaCursor) override {
            width  = areaWidth;
            cursor = areaCursor;
        }
    };

    const auto  window = std::make_shared<TestWindow>();
    CaretWindow system{window};
    Div         &column = window->appContainer().add<Div>().alignItems(Align::Start).padding(8);

    auto type = [&](const char16_t *text) {
        window->handleType(icu::UnicodeString(text));
        system.layout();
    };
    // Types a word then spaces, then a word again, past the field's width
    auto check = [&](auto &field) {
        system.layout();
        window->requestFocus(&field);
        const Text &view = *field.skin()->textView();
        for (const auto align: {TextAlign::Center, TextAlign::End}) {
            field.textAlign(align).text("");
            system.layout();
            type(u"word");
            for (int typed = 0; typed < 60; ++typed) {
                const auto width  = static_cast<float>(view.getWidth());
                const auto before = view.caretRect(field.caret()).fLeft;
                type(u" ");
                const auto after = view.caretRect(field.caret()).fLeft;
                CAPTURE(static_cast<int>(align), typed, width, before, after);
                REQUIRE(after >= before - 1.02f); // It never goes back, but for the pixel its bar keeps once scrolled
                REQUIRE(after <= width + 0.02f);
                REQUIRE(system.width == view.getWidth());
                REQUIRE(system.cursor == static_cast<int>(after));
            }
            type(u"i");
            CHECK(view.caretRect(field.caret()).fLeft <= static_cast<float>(view.getWidth()) + 0.02f);
        }
    };

    SECTION("on one line, scrolled to its caret once full") {
        auto &input = column.add<TextInput>().width(120);
        check(input);
        CHECK(input.skin()->textView()->offsetX() > 0.0f);
        input.text("");
        system.layout();
        CHECK(input.skin()->textView()->offsetX() == 0.0f);
    }
    SECTION("on several lines") { check(column.add<TextArea>().width(120).height(120)); }
}

TEST_CASE("UB-176: a space typed after a number stepper's value moves its caret by half of it", "[components][inputs][text]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>().width(200).value(5);
    fixture.layout();
    fixture.window->requestFocus(&stepper);
    fixture.key(Key::END);
    const Text &view = *stepper.skin()->textView();
    REQUIRE(view.computedStyle().textAlign() == TextAlign::Center);
    const float start = view.caretRect(0).fLeft;
    const float end   = view.caretRect(stepper.caret()).fLeft;
    fixture.type(" ");
    const float after = view.caretRect(stepper.caret()).fLeft;
    CHECK(after > end + 0.5f);
    // Centered with its space: as much room on both sides
    CHECK(after - end == Catch::Approx(start - view.caretRect(0).fLeft).margin(0.02));
}

TEST_CASE("TextInput: a placeholder while it is empty", "[components][inputs]") {
    Inputs fixture;
    auto &input = fixture.column.add<TextInput>().placeholder("Name");
    fixture.layout();
    const Label *placeholder = part<Label>(input, "placeholder");
    REQUIRE(placeholder);
    CHECK(placeholder->text() == "Name");
    CHECK(placeholder->visible());
    CHECK(placeholder->computedStyle().color() == fixture.theme.palette.textMuted);

    input.text("Ada");
    fixture.layout();
    CHECK_FALSE(placeholder->visible());

    fixture.tab();
    fixture.key(Key::END);
    fixture.key(Key::BACKSPACE);
    fixture.key(Key::BACKSPACE);
    fixture.key(Key::BACKSPACE);
    CHECK(input.text().empty());
    CHECK(placeholder->visible());

    // None by default
    auto &bare = fixture.column.add<TextInput>();
    fixture.layout();
    CHECK_FALSE(part<Label>(bare, "placeholder")->visible());
}

TEST_CASE("UB-174: the placeholder aligns where the same text will appear", "[components][inputs][text]") {
    Inputs fixture;
    auto check = [&](auto &field) {
        field.placeholder("Name");
        fixture.layout();
        const auto *hint = part<Label>(field, "placeholder");
        REQUIRE(hint);
        const Text &view = *field.skin()->textView();
        REQUIRE(view.getWidth() > 100);
        CHECK(Inputs::at(*hint, 0, 0) == Inputs::at(view, 0, 0));
        CHECK(hint->caretRect(0).fLeft == 0.0f); // Default alignment

        for (const auto align: {TextAlign::Left, TextAlign::Center, TextAlign::End, TextAlign::Right}) {
            CAPTURE(static_cast<int>(align));
            field.textAlign(align);
            fixture.layout();
            REQUIRE(hint->visible());
            CHECK(Inputs::at(*hint, 0, 0) == Inputs::at(view, 0, 0));
            CHECK(hint->getWidth() == view.getWidth());
            const float first = hint->caretRect(0).fLeft;
            const float last  = hint->caretRect(4).fLeft;
            if (align == TextAlign::Left) {
                CHECK(first == 0.0f);
            }
            // The empty field's caret is beside it, or in its middle
            const float caret = view.caretRect(0).fLeft;
            CHECK(std::abs(caret - (align == TextAlign::Left ? first : align == TextAlign::Center ? (first + last) / 2 : last)) < 0.01f);
            field.text("Name");
            fixture.layout();
            CHECK_FALSE(hint->visible());
            CHECK(view.caretRect(0).fLeft == first);
            CHECK(view.caretRect(4).fLeft == last);
            field.text("");
            fixture.layout();
        }

        field.placeholder("A").width(180);
        fixture.layout();
        CHECK(hint->text() == "A");
        CHECK(std::abs(hint->caretRect(1).fLeft - static_cast<float>(view.getWidth())) < 0.01f);
    };

    SECTION("Default") { /* The fixture's */ }
    SECTION("Desk") { fixture.window->skinSet<DeskSkins>(); }
    SECTION("Float") { fixture.window->skinSet<FloatSkins>(); }
    auto &input = fixture.column.add<TextInput>().width(231).border(2).paddingLeft(17).paddingRight(8);
    check(input);
    CHECK(input.skin()->textView()->x() == 19);
    auto &bare = fixture.column.add<TextInput>().skin("bare").alignSelf(Align::Stretch);
    check(bare);
    auto &search = fixture.column.add<SearchField>().width(240);
    check(search);
    const Div &box   = *part<Div>(search, "field");
    const Div &icon  = *part<Icon>(search, "icon");
    const Div &clear = *part<Div>(search, "clear");
    CHECK(icon.x() + icon.getWidth() <= box.x());
    CHECK(box.x() + box.getWidth() <= clear.x());
}

TEST_CASE("UB-174: a long placeholder neither sizes its field nor paints into its padding", "[components][inputs][text]") {
    Inputs fixture;
    auto check = [&](auto &field) {
        field.placeholder("");
        fixture.layout();
        const int width = field.getWidth();
        field.placeholder(std::string(80, 'W'));
        fixture.layout();
        CHECK(field.getWidth() == width);
    };
    auto &input = fixture.column.add<TextInput>();
    check(input);
    check(fixture.column.add<SearchField>());

    input.width(120).paddingHorizontal(20).textAlign(TextAlign::End);
    fixture.layout();
    const Text &view = *input.skin()->textView();
    const auto [x, y] = Inputs::at(view, 0, 0);
    SkPixmap pixels;
    REQUIRE(fixture.systemWindow.surface->peekPixels(&pixels));
    const auto background = pixels.getColor(x - 1, y);
    bool ink = false;
    bool overflow = false;
    for (int row = y; row < y + view.getHeight(); ++row) {
        for (int col = x - 10; col < x + view.getWidth() + 10; ++col) {
            if (pixels.getColor(col, row) != background) {
                overflow |= col < x || col >= x + view.getWidth();
                ink = true;
            }
        }
    }
    CHECK(ink);
    CHECK_FALSE(overflow);
}

TEST_CASE("UB-174: a placeholder follows its field's padding and the way its text is laid out", "[components][inputs][text]") {
    Inputs fixture;
    auto &input = fixture.column.add<TextInput>().placeholder("Name").width(200).textAlign(TextAlign::End);
    const auto hint = [&]() -> const Label & { return *part<Label>(input, "placeholder"); };
    const auto view = [&]() -> const Text & { return *input.skin()->textView(); };
    const auto matches = [&] {
        fixture.layout();
        CHECK(hint().x() == view().x());
        CHECK(hint().getWidth() == view().getWidth());
        CHECK(hint().y() + (hint().getHeight() / 2) == view().y() + (view().getHeight() / 2));
    };
    matches();
    // The side, else its axis, else all, as for the text; and a new padding while it shows
    input.padding(3);
    matches();
    input.paddingHorizontal(12);
    matches();
    input.paddingRight(30);
    matches();
    input.paddingLeft(10_pct); // Of the field's width for the text, less its border for the placeholder
    fixture.layout();
    CHECK(hint().x() == view().x());
    CHECK(std::abs(hint().getWidth() - view().getWidth()) <= 1);
    input.paddingLeft(10);
    matches();
    input.width(260);
    matches();
    input.skin("bare");
    matches();

    // A field that places its text itself, at its own width, places its placeholder too
    auto &centered = fixture.column.add<TextInput>().placeholder("Name").width(200).alignItems(Align::Center);
    fixture.layout();
    const Label &middle = *part<Label>(centered, "placeholder");
    CHECK(middle.getWidth() < 100);
    CHECK(std::abs((2 * middle.x()) + middle.getWidth() - 200) <= 2);
}

TEST_CASE("UB-174: a search field's placeholder keeps to the padding of its box", "[components][inputs][search][text]") {
    Inputs fixture;
    fixture.window->styleManager()->style("SearchField .field").paddingLeft(6).paddingRight(14);
    auto &search = fixture.column.add<SearchField>().width(240).textAlign(TextAlign::Center);
    fixture.layout();
    const Label &hint = *part<Label>(search, "placeholder");
    const Text  &view = *search.skin()->textView();
    CHECK(view.x() == 6);
    CHECK(hint.x() == view.x());
    CHECK(hint.getWidth() == view.getWidth());
}

// endregion

// region Search field

TEST_CASE("SearchField: icon, text, and a clear button while not empty", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>().width(240);
    std::vector<std::string> changes{};
    std::vector<std::string> submits{};
    search.onChange([&](const std::string &text) { changes.push_back(text); });
    search.onSubmit([&](const std::string &text) { submits.push_back(text); });
    fixture.layout();

    REQUIRE(is<SearchFieldSkinBase>(search.skin()));
    const Div  *icon        = part<Icon>(search, "icon");
    Text       *text        = part<Text>(search, "text");
    const Div  *clear       = part<Div>(search, "clear");
    const auto *placeholder = part<Label>(search, "placeholder");
    REQUIRE(icon);
    REQUIRE(text);
    REQUIRE(clear);
    REQUIRE(placeholder);
    CHECK(text == search.skin()->textView());
    CHECK(search.placeholder() == "Search");
    CHECK(placeholder->text() == "Search");
    CHECK(placeholder->visible());
    CHECK(placeholder->computedStyle().color() == fixture.theme.palette.textMuted);
    CHECK(search.getHeight() == fixture.theme.metrics.pointer.controlMd);
    CHECK(search.computedStyle().backgroundColor() == fixture.theme.palette.raised);
    CHECK(text->computedStyle().border() == 0.0f);
    CHECK(icon->x() < text->parent()->x()); // Before the text, in the skin
    CHECK(text->x() == placeholder->x());    // The placeholder where the text starts
    CHECK_FALSE(clear->visible());
    CHECK(clear->computedStyle().cursor() == Cursor::Arrow);

    // Tab: the field is focused (its accent border) and typing goes to its text
    fixture.tab();
    CHECK(fixture.window->focusedDiv() == &search); // The field itself takes the keys
    CHECK(search.computedStyle().borderColor() == fixture.theme.palette.accent);
    fixture.type("cue");
    CHECK(search.text() == "cue");
    CHECK(text->text() == "cue");
    CHECK(changes == std::vector<std::string>{"c", "cu", "cue"});
    CHECK(clear->visible());
    CHECK_FALSE(placeholder->visible());

    fixture.key(Key::ENTER);
    CHECK(submits == std::vector<std::string>{"cue"});
    CHECK(search.text() == "cue");
}

TEST_CASE("SearchField: Escape clears it, once, then leaves the key alone", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>("cue").width(240);
    std::vector<std::string> changes{};
    search.onChange([&](const std::string &text) { changes.push_back(text); });
    fixture.layout();
    const Div *clear = part<Div>(search, "clear");
    CHECK(clear->visible());

    fixture.tab();
    CHECK(search.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(search.text().empty());
    CHECK(changes == std::vector<std::string>{""});
    CHECK_FALSE(clear->visible());
    CHECK(part<Label>(search, "placeholder")->visible());
    CHECK_FALSE(search.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(changes.size() == 1);
}

TEST_CASE("SearchField: a press on the clear button clears it, and the field keeps the focus", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>().width(240);
    std::vector<std::string> changes{};
    search.onChange([&](const std::string &text) { changes.push_back(text); });
    fixture.layout();
    fixture.tab();
    fixture.type("fixtures");
    changes.clear();

    const Div *clear = part<Div>(search, "clear");
    REQUIRE(clear->visible());
    const auto [clearX, clearY] = Inputs::center(*clear);
    int x = 0;
    int y = 0;
    search.skin()->globalToLocal(x, y, clearX, clearY);
    CHECK(search.skin()->clearAt(static_cast<float>(x), static_cast<float>(y)));
    CHECK_FALSE(search.skin()->clearAt(0, 0));

    fixture.click(*clear);
    CHECK(search.text().empty());
    CHECK(changes == std::vector<std::string>{""});
    CHECK(search.hasFocus());
    CHECK_FALSE(clear->visible());
    CHECK_FALSE(search.skin()->clearAt(static_cast<float>(x), static_cast<float>(y))); // Hidden: nothing to clear

    // A press elsewhere on the text places the caret, and clears nothing
    search.text("cue");
    fixture.layout();
    fixture.click(*part<Text>(search, "text"));
    CHECK(search.text() == "cue");
}

TEST_CASE("SearchField: a press anywhere on it lets one type", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>().width(240);
    fixture.layout();
    const Div *icon = part<Icon>(search, "icon");
    fixture.click(*icon);
    CHECK(search.hasFocus());
    CHECK_FALSE(fixture.window->focusVisible());
    fixture.type("x");
    CHECK(search.text() == "x");
}

// UB-160: the clear button stayed visible and took presses even when the field couldn't be cleared
TEST_CASE("SearchField: read-only before its first skin and across a skin change", "[components][inputs][search]") {
    Inputs fixture;
    auto field = std::make_shared<SearchField>("abc");
    field->readOnly(true);
    REQUIRE_FALSE(field->skin());
    auto &search = fixture.column.add(field);
    fixture.layout();
    CHECK_FALSE(part<Div>(search, "clear")->visible());

    search.text("");
    fixture.layout();
    CHECK(part<Label>(search, "placeholder")->visible());
    search.text("cue");
    fixture.layout();
    CHECK_FALSE(part<Label>(search, "placeholder")->visible());
    CHECK_FALSE(part<Div>(search, "clear")->visible());

    auto skin = std::make_shared<SearchFieldSkinBase>();
    skin->setClearable(true);
    search.skin(skin);
    fixture.layout();
    CHECK(skin->textView()->text() == "cue");
    CHECK_FALSE(part<Div>(*skin, "clear")->visible());
    search.readOnly(false);
    fixture.layout();
    CHECK(part<Div>(*skin, "clear")->visible());
}

TEST_CASE("SearchField: read-only, pressing the former clear button position moves the caret", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>("abc").width(240);
    std::vector<Key> bubbled{};
    fixture.window->onKeyPress([&](Key key, Mod) { bubbled.push_back(key); });
    fixture.layout();
    const Div &clear = *part<Div>(search, "clear");
    REQUIRE(clear.visible());
    const auto [x, y] = Inputs::center(clear);

    search.readOnly(true);
    REQUIRE(search.caret() == 0);
    SECTION("Before the next style pass") {
        fixture.press(x, y);
    }
    SECTION("After the next style pass") {
        fixture.layout();
        CHECK_FALSE(clear.visible());
        fixture.move(x, y);
        CHECK_FALSE(clear.mouseOver());
        fixture.press(x, y);
    }
    fixture.release(x, y);
    CHECK(search.hasFocus());
    CHECK(search.caret() == 3);
    CHECK_FALSE(search.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(bubbled == std::vector<Key>{Key::ESCAPE});
    CHECK(search.text() == "abc");
}

TEST_CASE("SearchField: the clear button, caret and text input follow editability", "[components][inputs][search]") {
    struct InputWindow : FakeSystemWindow {
        using FakeSystemWindow::FakeSystemWindow;
        bool typing{false};
        void startTextInput() override { typing = true; }
        void stopTextInput() override { typing = false; }
    };
    auto window = std::make_shared<TestWindow>();
    InputWindow systemWindow{window};
    auto &search = window->appContainer().add<SearchField>();
    systemWindow.layout();
    window->requestFocus(&search, true);
    const Div  &clear = *part<Div>(search, "clear");
    const Text &view  = *search.skin()->textView();
    REQUIRE(systemWindow.typing);
    REQUIRE(view.caretVisible());

    search.readOnly(true).text("abc");
    systemWindow.layout();
    CHECK_FALSE(clear.visible());
    CHECK_FALSE(systemWindow.typing);
    CHECK_FALSE(view.caretVisible());
    search.readOnly(false);
    systemWindow.layout();
    CHECK(clear.visible());
    CHECK(systemWindow.typing);
    CHECK(view.caretVisible());

    search.enabled(false);
    systemWindow.layout();
    CHECK_FALSE(clear.visible());
    CHECK_FALSE(systemWindow.typing);
    CHECK_FALSE(view.caretVisible());
    search.enabled(true);
    systemWindow.layout();
    CHECK(clear.visible());
    search.readOnly(true).enabled(false).enabled(true);
    systemWindow.layout();
    CHECK_FALSE(clear.visible());
}

TEST_CASE("SearchField: disabled, it refuses input", "[components][inputs][search]") {
    Inputs fixture;
    auto &search = fixture.column.add<SearchField>("cue").width(240).enabled(false);
    std::vector<std::string> changes{};
    std::vector<std::string> submits{};
    search.onChange([&](const std::string &text) { changes.push_back(text); });
    search.onSubmit([&](const std::string &text) { submits.push_back(text); });
    fixture.layout();

    // A press focuses nothing that takes typing, nor clears it
    fixture.click(*part<Div>(search, "clear"));
    fixture.click(search);
    fixture.type("x");
    CHECK(search.text() == "cue");

    // Even given the focus, the keys do nothing
    fixture.window->requestFocus(&search, true);
    fixture.type("x");
    fixture.key(Key::BACKSPACE);
    fixture.key(Key::ENTER);
    CHECK_FALSE(search.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(search.text() == "cue");
    CHECK(changes.empty());
    CHECK(submits.empty());
}

// endregion

// region Switch

TEST_CASE("Switch: a click, Space or Enter flips it", "[components][inputs][switch]") {
    Inputs fixture;
    auto &toggle = fixture.column.add<Switch>("Follow system");
    std::vector<bool> changes{};
    toggle.onChange([&](bool checked) { changes.push_back(checked); });
    fixture.layout();

    REQUIRE(is<SwitchSkinBase>(toggle.skin()));
    const Div *track = part<Div>(toggle, "track");
    const Div *thumb = part<Div>(toggle, "thumb");
    REQUIRE(track);
    REQUIRE(thumb);
    CHECK(track->getWidth() == 30);
    CHECK(track->getHeight() == 18);
    CHECK(thumb->getWidth() == 12);
    CHECK(track->computedStyle().backgroundColor() == fixture.theme.palette.switchOff);
    CHECK(thumb->x() == 3); // The border and 2 px in

    fixture.click(toggle);
    CHECK(toggle.checked());
    CHECK(toggle.classNames().contains("checked"));
    CHECK(track->computedStyle().backgroundColor() == fixture.theme.palette.accent);
    CHECK(thumb->x() == 15); // 12 px along: the end of the travel

    fixture.tab();
    CHECK(toggle.hasFocus());
    CHECK(track->computedStyle().outlineColor() == fixture.theme.palette.accent);
    fixture.key(Key::SPACE);
    CHECK_FALSE(toggle.checked());
    fixture.key(Key::ENTER);
    CHECK(toggle.checked());
    CHECK(changes == std::vector{true, false, true});

    toggle.enabled(false);
    fixture.click(toggle);
    fixture.key(Key::SPACE);
    CHECK(toggle.checked());
}

TEST_CASE("Switch: the thumb drags, and lands on the nearer side", "[components][inputs][switch]") {
    Inputs fixture;
    auto &toggle = fixture.column.add<Switch>();
    std::vector<bool> changes{};
    toggle.onChange([&](bool checked) { changes.push_back(checked); });
    fixture.layout();
    const Div *thumb = part<Div>(toggle, "thumb");
    auto [x, y] = Inputs::center(*thumb);

    // A little way: back off, no change and no click
    fixture.press(x, y);
    fixture.move(x + 4, y);
    CHECK(toggle.dragging());
    CHECK(toggle.thumbPosition() > 0.0f);
    CHECK(toggle.thumbPosition() < 0.5f);
    fixture.release(x + 4, y);
    CHECK_FALSE(toggle.checked());
    CHECK(changes.empty());
    CHECK(thumb->x() == 3);

    // Past the middle, released outside: on
    fixture.press(x, y);
    fixture.move(x + 9, y);
    fixture.layout();
    CHECK(thumb->x() > 3);
    CHECK(thumb->x() < 15);
    fixture.move(x + 40, y + 30);
    CHECK(toggle.thumbPosition() == 1.0f); // Clamped
    fixture.release(x + 40, y + 30);
    CHECK(toggle.checked());
    CHECK(changes == std::vector{true});
    CHECK(thumb->x() == 15);

    // And back from on
    std::tie(x, y) = Inputs::center(*thumb);
    fixture.press(x, y);
    fixture.move(x - 12, y);
    fixture.release(x - 12, y);
    CHECK_FALSE(toggle.checked());
    CHECK(changes == std::vector{true, false});
}

// endregion

// region Segmented control

TEST_CASE("SegmentedControl: one segment selected, by click or arrow", "[components][inputs][segmented]") {
    Inputs fixture;
    auto &control = fixture.column.add<SegmentedControl>(
        std::vector<Segment>{{"Day"}, {"Week", "calendar"}, {"", "list"}}
    );
    std::vector<int> changes{};
    control.onChange([&](int index) { changes.push_back(index); });
    fixture.layout();

    REQUIRE(is<SegmentedControlSkinBase>(control.skin()));
    const auto segments = parts(control, "segment");
    REQUIRE(segments.size() == 3);
    CHECK(control.selected() == 0);
    CHECK(segments[0]->classNames().contains("selected"));
    CHECK(control.getHeight() == fixture.theme.metrics.pointer.controlMd);
    CHECK(segments[0]->getHeight() == control.getHeight() - 4); // In its border and 1 px padding
    CHECK(segments[0]->computedStyle().backgroundColor() == fixture.theme.palette.raised);
    CHECK(segments[1]->computedStyle().color() == fixture.theme.palette.textMuted);
    // Label, icon and label, icon alone
    CHECK(parts(*segments[0], "icon").empty());
    CHECK(parts(*segments[1], "icon").size() == 1);
    CHECK(parts(*segments[2], "label").empty());

    fixture.click(*segments[1]);
    CHECK(control.selected() == 1);
    CHECK(segments[1]->classNames().contains("selected"));
    CHECK_FALSE(segments[0]->classNames().contains("selected"));
    CHECK(segments[1]->computedStyle().color() == fixture.theme.palette.text);

    fixture.tab();
    CHECK(control.hasFocus());
    CHECK(segments[1]->computedStyle().outlineColor() == fixture.theme.palette.accent);
    fixture.key(Key::RIGHT);
    CHECK(control.selected() == 2);
    fixture.key(Key::RIGHT); // At the end
    CHECK(control.selected() == 2);
    fixture.key(Key::HOME);
    CHECK(control.selected() == 0);
    fixture.key(Key::LEFT);
    CHECK(control.selected() == 0);
    fixture.key(Key::END);
    CHECK(changes == std::vector{1, 2, 0, 2});

    control.selected(7);
    CHECK(control.selected() == 2);
    control.segments({{"A"}, {"B"}});
    fixture.layout();
    CHECK(control.selected() == 0); // 2 is gone
    CHECK(parts(control, "segment").size() == 2);
}

// endregion

// region Number stepper

TEST_CASE("NumberStepper: the buttons step it within its range", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(2).range(0, 3);
    std::vector<double> changes{};
    stepper.onChange([&](double value) { changes.push_back(value); });
    fixture.layout();

    REQUIRE(is<NumberStepperSkinBase>(stepper.skin()));
    const Div &minus = *part<Div>(stepper, "decrement");
    const Div &plus  = *part<Div>(stepper, "increment");
    Text &value = *part<Text>(stepper, "value");
    CHECK(&value == stepper.skin()->textView());
    CHECK(stepper.getWidth() == fixture.theme.metrics.pointer.controlMd * 4);
    CHECK(stepper.getHeight() == fixture.theme.metrics.pointer.controlMd);
    CHECK(minus.x() < value.x());
    CHECK(value.x() < plus.x());
    CHECK(value.text() == "2");
    CHECK(stepper.text() == "2");
    CHECK(minus.computedStyle().cursor() == Cursor::Arrow);
    CHECK(value.computedStyle().cursor() == Cursor::IBeam);

    // The skin says which button a point is on
    const auto skinPoint = [&](const Div &div) {
        const auto [windowX, windowY] = Inputs::center(div);
        int x = 0;
        int y = 0;
        stepper.skin()->globalToLocal(x, y, windowX, windowY);
        return std::pair{static_cast<float>(x), static_cast<float>(y)};
    };
    CHECK(stepper.skin()->partAt(skinPoint(minus).first, skinPoint(minus).second) == NumberStepperSkin::Part::Decrement);
    CHECK(stepper.skin()->partAt(skinPoint(plus).first, skinPoint(plus).second) == NumberStepperSkin::Part::Increment);
    CHECK(stepper.skin()->partAt(skinPoint(value).first, skinPoint(value).second) == NumberStepperSkin::Part::None);

    // Hovered and pressed, through rules
    const auto [plusX, plusY] = Inputs::center(plus);
    fixture.move(plusX, plusY);
    fixture.layout();
    CHECK(plus.computedStyle().backgroundColor() == fixture.theme.palette.line);

    fixture.click(plus);
    CHECK(stepper.value() == 3);
    CHECK_FALSE(plus.enabled()); // At the maximum: `:disabled`
    CHECK(plus.computedStyle().color() == fixture.theme.palette.textMuted);
    fixture.click(plus);
    CHECK(stepper.value() == 3);
    fixture.click(minus);
    fixture.click(minus);
    fixture.click(minus);
    CHECK(stepper.value() == 0);
    CHECK_FALSE(minus.enabled());
    CHECK(plus.enabled());
    CHECK(changes == std::vector<double>{3, 2, 1, 0});
    CHECK(value.text() == "0");
    CHECK(stepper.hasFocus()); // A press on a button focuses the stepper

    stepper.value(-5);
    CHECK(stepper.value() == 0);
    stepper.max(10).value(12);
    CHECK(stepper.value() == 10);

    // Disabled: both buttons are, and presses do nothing
    stepper.value(5).enabled(false);
    fixture.layout();
    CHECK_FALSE(minus.enabled());
    CHECK_FALSE(plus.enabled());
    fixture.click(plus);
    CHECK(stepper.value() == 5);
}

TEST_CASE("NumberStepper: typed, and stepped by the keys", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(1.5).range(0, 100).step(0.5);
    fixture.column.add<Switch>(); // Somewhere for Tab to go next
    fixture.layout();
    CHECK(stepper.text() == "1.5");

    fixture.tab();
    CHECK(fixture.window->focusedDiv() == &stepper); // The stepper itself takes the keys
    CHECK(stepper.computedStyle().borderColor() == fixture.theme.palette.accent);

    fixture.key(Key::UP);
    CHECK(stepper.value() == 2.0);
    CHECK(stepper.text() == "2.0");
    CHECK(stepper.caret() == 3); // At the end
    fixture.key(Key::DOWN, Mod{.shift = true});
    CHECK(stepper.value() == 0.0); // Ten steps down, clamped

    // Typing: Enter sets it, clamped, and rounded to the decimals shown
    stepper.text("");
    fixture.type("42.25");
    CHECK(stepper.value() == 0.0); // Not yet
    fixture.key(Key::ENTER);
    CHECK(stepper.value() == 42.3);
    CHECK(stepper.text() == "42.3");

    stepper.text("");
    fixture.type("500");
    fixture.key(Key::ENTER);
    CHECK(stepper.value() == 100);

    // Not a number: back to the value; Escape gives the typing up
    stepper.text("");
    fixture.type("abc");
    fixture.key(Key::ENTER);
    CHECK(stepper.value() == 100);
    CHECK(stepper.text() == "100.0");
    stepper.text("");
    fixture.type("7");
    CHECK(stepper.takesEscape());
    fixture.key(Key::ESCAPE);
    CHECK(stepper.text() == "100.0");
    CHECK_FALSE(stepper.takesEscape());

    // The text is edited as any field's: the caret moves, Backspace erases
    fixture.key(Key::HOME);
    fixture.key(Key::DELETE);
    CHECK(stepper.text() == "00.0");
    fixture.key(Key::ESCAPE);

    // Leaving the field sets what was typed
    stepper.text("");
    fixture.type("8");
    fixture.tab();
    CHECK(stepper.value() == 8);
    CHECK_FALSE(stepper.hasFocus());
}

TEST_CASE("NumberStepper: the wheel steps it while it has the focus", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(5).range(0, 10);
    fixture.layout();
    const auto [x, y] = Inputs::center(stepper);
    const auto scroll = [&](float dy) {
        fixture.window->handleMouseScroll({.x = static_cast<float>(x), .y = static_cast<float>(y), .scrollY = dy});
        fixture.layout();
    };
    scroll(1);
    CHECK(stepper.value() == 5); // Not focused: it scrolls what is around it
    fixture.tab();
    scroll(1);
    CHECK(stepper.value() == 6);
    scroll(-1);
    scroll(-1);
    CHECK(stepper.value() == 4);
}

TEST_CASE("NumberStepper: disabled, it refuses input", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(5).enabled(false);
    std::vector<double> changes{};
    stepper.onChange([&](double value) { changes.push_back(value); });
    fixture.layout();
    fixture.window->requestFocus(&stepper, true);
    fixture.type("9");
    fixture.key(Key::UP);
    fixture.key(Key::ENTER);
    CHECK(stepper.text() == "5");
    CHECK(stepper.value() == 5);
    CHECK(changes.empty());
}

// UB-84: the keys, the wheel, the buttons and leaving the field changed a read-only stepper
TEST_CASE("NumberStepper: read-only, only code changes it", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(1.75).range(0, 10).decimals(0).readOnly(true);
    std::vector<double> changes{};
    stepper.onChange([&](double value) { changes.push_back(value); });
    std::vector<Key> bubbled{};
    fixture.window->onKeyPress([&](Key key, Mod) { bubbled.push_back(key); });
    fixture.layout();
    const Div &minus = *part<Div>(stepper, "decrement");
    const Div &plus  = *part<Div>(stepper, "increment");
    CHECK_FALSE(minus.enabled());
    CHECK_FALSE(plus.enabled());

    fixture.tab();
    REQUIRE(stepper.hasFocus()); // To select and copy its text
    fixture.key(Key::UP);
    fixture.key(Key::DOWN, Mod{.shift = true});
    fixture.key(Key::ENTER);
    fixture.key(Key::ESCAPE);
    fixture.type("9");
    CHECK(bubbled == std::vector<Key>{Key::ENTER, Key::ESCAPE}); // Of no use to it, as in any read-only field
    fixture.click(plus);
    fixture.click(minus);
    CHECK(stepper.hasFocus());
    stepper.stepBy(1); // A step is the user's, as when disabled
    CHECK(stepper.value() == 1.75);
    CHECK(stepper.text() == "2");
    CHECK(changes.empty());

    // From code, it changes
    stepper.value(4);
    CHECK(stepper.value() == 4);
    CHECK(stepper.text() == "4");
    CHECK(changes == std::vector<double>{4});
    stepper.sync(6);
    CHECK(stepper.value() == 6);
    CHECK(stepper.text() == "6");
    CHECK(changes == std::vector<double>{4});
    CHECK_FALSE(minus.enabled());
    CHECK_FALSE(plus.enabled());
}

TEST_CASE("NumberStepper: read-only, leaving it doesn't round its value to the decimals shown", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(1.75).decimals(0).readOnly(true);
    fixture.column.add<Switch>(); // Somewhere for Tab to go next
    int changes = 0;
    stepper.onChange([&] { ++changes; });
    fixture.layout();
    fixture.tab();
    REQUIRE(stepper.hasFocus());
    fixture.tab();
    REQUIRE_FALSE(stepper.hasFocus());
    CHECK(stepper.value() == 1.75);
    CHECK(stepper.text() == "2");
    CHECK(changes == 0);
}

TEST_CASE("NumberStepper: read-only, the wheel scrolls what is around it", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &viewport = fixture.column.add<Div>().size(200, 60).overflow(Overflow::Scroll);
    auto &stepper  = viewport.add<NumberStepper>(5).readOnly(true).shrink(0);
    viewport.add<Div>().size(100, 400).shrink(0);
    int scrolls = 0;
    viewport.onScroll([&] { ++scrolls; });
    fixture.layout();
    fixture.window->requestFocus(&stepper, true);
    REQUIRE(stepper.hasFocus());
    const auto [x, y] = Inputs::center(stepper);
    fixture.window->handleMouseScroll({.x = static_cast<float>(x), .y = static_cast<float>(y), .scrollY = -1});
    fixture.layout();
    CHECK(stepper.value() == 5);
    CHECK(scrolls == 1);
}

TEST_CASE("NumberStepper: turning read-only on and off", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>(0).range(0, 2);
    fixture.layout();
    const Div &minus = *part<Div>(stepper, "decrement");
    const Div &plus  = *part<Div>(stepper, "increment");
    CHECK_FALSE(minus.enabled()); // At the minimum
    CHECK(plus.enabled());

    stepper.readOnly(true);
    CHECK_FALSE(minus.enabled());
    CHECK_FALSE(plus.enabled());
    stepper.value(2);
    stepper.readOnly(false); // At the maximum now
    CHECK(minus.enabled());
    CHECK_FALSE(plus.enabled());

    fixture.tab();
    REQUIRE(stepper.hasFocus());
    fixture.key(Key::DOWN);
    CHECK(stepper.value() == 1);
    CHECK(minus.enabled());
    CHECK(plus.enabled());

    // What was being typed is given up, as it is when the stepper is disabled
    stepper.text("");
    fixture.type("2");
    REQUIRE(stepper.takesEscape());
    stepper.readOnly(true);
    CHECK(stepper.text() == "1");
    CHECK_FALSE(stepper.takesEscape());
    CHECK(stepper.value() == 1);

    // Enabled again, it is still read-only
    stepper.enabled(false).enabled(true);
    CHECK_FALSE(minus.enabled());
    CHECK_FALSE(plus.enabled());

    stepper.readOnly(false);
    fixture.layout();
    fixture.click(plus);
    CHECK(stepper.value() == 2);
}

TEST_CASE("NumberStepper: decimal steps don't drift", "[components][inputs][stepper]") {
    Inputs fixture;
    auto &stepper = fixture.column.add<NumberStepper>().step(0.1);
    fixture.layout();
    for (int i = 0; i < 3; ++i) {
        stepper.stepBy(1);
    }
    CHECK(stepper.value() == 0.3);
    CHECK(stepper.valueString() == "0.3");
    stepper.decimals(2);
    CHECK(stepper.valueString() == "0.30");
}

// endregion

// region Color swatches

TEST_CASE("ColorSwatches: a chip picked by a press, or by the keyboard's own focus", "[components][inputs][swatches]") {
    Inputs fixture;
    auto &swatches = fixture.column.add<ColorSwatches>(std::vector{rgb(0xE5484D), rgb(0x4CB782), rgb(0x4B8BF5)});
    std::vector<Color> changes{};
    swatches.onChange([&](Color color) { changes.push_back(color); });
    fixture.layout();

    REQUIRE(is<ColorSwatchesSkinBase>(swatches.skin()));
    const auto chips = parts(swatches, "swatch");
    REQUIRE(chips.size() == 3);
    CHECK(swatches.selected() == -1);
    CHECK(swatches.value() == Color{});
    CHECK(chips[0]->getWidth() == fixture.theme.metrics.pointer.controlXs);
    CHECK(chips[1]->x() - chips[0]->x() == fixture.theme.metrics.pointer.controlXs + 4);
    CHECK(chips[2]->computedStyle().backgroundColor() == rgb(0x4B8BF5));
    CHECK(chips[0]->computedStyle().outlineWidth() == 0.0f);

    // Tab: the keyboard's focus on the first chip (none is selected), ringed in grey; nothing selected
    fixture.tab();
    REQUIRE(swatches.hasFocus());
    CHECK(swatches.focusedSwatch() == 0);
    CHECK(chips[0]->classNames().contains("focused"));
    CHECK(chips[0]->computedStyle().outlineColor() == fixture.theme.palette.textMuted);
    CHECK(chips[0]->computedStyle().outlineWidth() == fixture.theme.metrics.focusRing);
    CHECK(swatches.selected() == -1);

    // The arrows move the focus, not the selection; Space or Enter selects
    fixture.key(Key::RIGHT);
    CHECK(swatches.focusedSwatch() == 1);
    CHECK(swatches.selected() == -1);
    CHECK_FALSE(chips[0]->classNames().contains("focused"));
    CHECK(chips[0]->computedStyle().outlineWidth() == 0.0f);
    CHECK(chips[1]->computedStyle().outlineColor() == fixture.theme.palette.textMuted);
    fixture.key(Key::SPACE);
    CHECK(swatches.selected() == 1);
    CHECK(chips[1]->computedStyle().outlineColor() == fixture.theme.palette.accent); // Focused and selected: the accent
    fixture.key(Key::END);
    CHECK(swatches.focusedSwatch() == 2);
    CHECK(swatches.selected() == 1);
    // The selected chip keeps its accent ring, the focused one its grey one
    CHECK(chips[1]->computedStyle().outlineColor() == fixture.theme.palette.accent);
    CHECK(chips[1]->computedStyle().outlineWidth() == 2.0f);
    CHECK(chips[2]->computedStyle().outlineColor() == fixture.theme.palette.textMuted);
    fixture.key(Key::ENTER);
    CHECK(swatches.selected() == 2);
    fixture.key(Key::HOME);
    fixture.key(Key::UP);
    CHECK(swatches.focusedSwatch() == 0);
    CHECK(swatches.selected() == 2);

    // Leaving and coming back: the focus starts on the selection again
    fixture.column.add<Button>("After");
    fixture.layout();
    fixture.tab();
    CHECK_FALSE(swatches.hasFocus());
    CHECK(chips[0]->computedStyle().outlineWidth() == 0.0f); // No ring without the focus
    CHECK(chips[2]->computedStyle().outlineColor() == fixture.theme.palette.accent);
    fixture.key(Key::TAB, Mod{.shift = true});
    REQUIRE(swatches.hasFocus());
    CHECK(swatches.focusedSwatch() == 2);

    // A press selects at once, and the keyboard goes on from there
    fixture.click(*chips[1]);
    CHECK(swatches.selected() == 1);
    CHECK(swatches.value() == rgb(0x4CB782));
    CHECK(chips[1]->classNames().contains("selected"));
    CHECK(swatches.focusedSwatch() == 1);
    CHECK(chips[1]->computedStyle().outlineColor() == fixture.theme.palette.accent);
    CHECK(chips[1]->computedStyle().outlineWidth() == 2.0f);

    // Between two chips: the nearest
    const auto [x, y] = Inputs::at(*chips[2], -1, chips[2]->getHeight() / 2);
    fixture.press(x, y);
    fixture.release(x, y);
    CHECK(swatches.selected() == 2);
    CHECK(changes == std::vector{rgb(0x4CB782), rgb(0x4B8BF5), rgb(0x4CB782), rgb(0x4B8BF5)});

    swatches.value(rgb(0x123456));
    CHECK(swatches.selected() == -1);
    swatches.value(rgb(0x4CB782));
    CHECK(swatches.selected() == 1);
    swatches.colors({rgb(0x4CB782)});
    fixture.layout();
    CHECK(swatches.selected() == 0); // Still there
    swatches.colors({rgb(0x000000)});
    CHECK(swatches.selected() == -1);

    CHECK(ColorSwatches{}.colors().size() == ColorSwatches::pivotalPalette().size());
}

// endregion

TEST_CASE("Inputs: by touch, they look the same and take presses from around them", "[components][inputs][touch]") {
    Inputs fixture;
    auto                    &search = fixture.column.add<SearchField>();
    auto                    &toggle = fixture.column.add<Switch>("On");
    const std::vector<Div *> controls{
        &search,
        &toggle,
        &fixture.column.add<SegmentedControl>(std::vector<Segment>{{"A"}, {"B"}}),
        &fixture.column.add<NumberStepper>(),
        &fixture.column.add<ColorSwatches>(),
    };
    fixture.layout();
    std::vector<int> sizes{};
    for (const Div *control: controls) {
        CHECK(control->computedStyle().hitSlop() == 0.0f);
        sizes.push_back(control->getWidth());
        sizes.push_back(control->getHeight());
    }

    fixture.window->handleInputModeChange(InputMode::Touch);
    fixture.layout();
    std::vector<int> touchSizes{};
    for (const Div *control: controls) {
        CHECK(control->computedStyle().hitSlop() == fixture.theme.metrics.touch.hitSlop);
        touchSizes.push_back(control->getWidth());
        touchSizes.push_back(control->getHeight());
    }
    CHECK(touchSizes == sizes);

    // A press just outside the switch reaches it
    const auto [x, y] = Inputs::at(toggle, toggle.getWidth() / 2, toggle.getHeight() + 4);
    fixture.press(x, y);
    fixture.release(x, y);
    CHECK(toggle.checked());
}
