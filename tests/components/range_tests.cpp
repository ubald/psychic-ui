#include <chrono>
#include <format>
#include <memory>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/components/Label.hpp>
#include <psychic-ui/components/NumberStepper.hpp>
#include <psychic-ui/components/Range.hpp>
#include <psychic-ui/components/Scroller.hpp>
#include <psychic-ui/psychic-ui.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace psychic_ui_tests;
using Catch::Matchers::WithinAbs;

namespace {
    /**
     * The skin's `.value` label
     */
    const Label *valueLabel(const Div &skin) {
        for (const auto &child: skin.children()) {
            if (child->classNames().contains("value")) {
                return dynamic_cast<const Label *>(child.get());
            }
        }
        return nullptr;
    }

    struct RangeFixture {
        std::shared_ptr<TestWindow> window{std::make_shared<TestWindow>()};
        FakeSystemWindow            systemWindow{window, 800, 600};
        Range<float>               &range{window->appContainer().add<Range<float>>(0.0f, 1.0f, 0.25f, nullptr).width(300)};
        std::vector<float>          changes{};
        int                         starts{0};
        int                         ends{0};

        RangeFixture() {
            range.onChange([this](float value) { changes.push_back(value); })
                 .onDragStart([this] { ++starts; })
                 .onDragEnd([this] { ++ends; });
            systemWindow.layout();
        }

        /**
         * A point on the track, in window coordinates, at this fraction of its width
         */
        [[nodiscard]] std::pair<float, float> along(const float fraction) const {
            const Div *track = nullptr;
            for (const auto &child: range.skin()->children()) {
                if (child->classNames().contains("track")) {
                    track = child.get();
                }
            }
            REQUIRE(track);
            int x = 0;
            int y = 0;
            track->localToGlobal(x, y, static_cast<int>(static_cast<float>(track->getWidth()) * fraction), track->getHeight() / 2);
            return {static_cast<float>(x), static_cast<float>(y)};
        }

        void button(const float fraction, const bool down, const MouseButton button = MouseButton::LEFT) const {
            const auto [x, y] = along(fraction);
            window->handleMouseButtonChange({.x = x, .y = y, .button = button, .down = down});
        }

        void move(const float fraction) const {
            const auto [x, y] = along(fraction);
            window->handleMouseMove({.x = x, .y = y}, false);
        }
    };
}

TEST_CASE("Range: the value part shows the value through the format", "[components][inputs][range]") {
    RangeFixture fixture;
    const Label *label = valueLabel(*fixture.range.skin());
    REQUIRE(label);
    CHECK(label->text() == "0.250"); // Three decimals by default

    fixture.range.format([](const float value) { return std::format("{:.0f} %", value * 100.0f); });
    CHECK(label->text() == "25 %"); // At once
    CHECK(fixture.range.valueString() == "25 %");

    fixture.range.value(0.5f);
    CHECK(label->text() == "50 %");

    fixture.range.format(nullptr); // Back to the default
    CHECK(label->text() == "0.500");

    // An integer range shows its integer by default
    auto &integer = fixture.window->appContainer().add<Range<int>>(0, 100, 60, nullptr);
    fixture.systemWindow.layout();
    REQUIRE(integer.skin());
    REQUIRE(valueLabel(*integer.skin()));
    CHECK(valueLabel(*integer.skin())->text() == "60");
}

TEST_CASE("Range: sync sets the value without emitting changed while the user edits emit it", "[components][inputs][range]") {
    RangeFixture fixture;
    const Label *label = valueLabel(*fixture.range.skin());
    REQUIRE(label);

    fixture.range.sync(0.75f);
    CHECK(fixture.range.value() == 0.75f);
    CHECK(label->text() == "0.750"); // The skin follows
    fixture.range.sync(2.0f);
    CHECK(fixture.range.value() == 1.0f); // Clamped
    CHECK(fixture.changes.empty());

    // A drag emits
    fixture.button(0.5f, true);
    fixture.move(0.25f);
    fixture.button(0.25f, false);
    CHECK(fixture.changes.size() == 2);

    // So does a key step
    fixture.changes.clear();
    fixture.window->requestFocus(&fixture.range, true);
    fixture.window->handleKeyPress(Key::LEFT, Mod{});
    CHECK(fixture.changes.size() == 1);
    CHECK(fixture.starts == 1); // The keys don't drag
    CHECK(fixture.ends == 1);
}

TEST_CASE("Range: the arrows move an integer range by its step", "[components][inputs][range][keyboard]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    auto            &range = window->appContainer().add<Range<int>>().range(0, 10).step(1).value(5);
    systemWindow.layout();
    window->requestFocus(&range, true);

    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(range.value() == 6);
    window->handleKeyPress(Key::UP, Mod{});
    CHECK(range.value() == 7);
    window->handleKeyPress(Key::LEFT, Mod{});
    window->handleKeyPress(Key::DOWN, Mod{});
    CHECK(range.value() == 5);

    range.step(2);
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(range.value() == 7);

    range.step(0); // Still moves, by one
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(range.value() == 8);

    range.range(0, 1000).step(5).value(500);
    window->handleKeyPress(Key::RIGHT, Mod{.shift = true}); // Ten steps
    CHECK(range.value() == 550);
    range.value(998);
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(range.value() == 1000); // Clamped
}

TEST_CASE("Range: the arrows don't wrap an unsigned range around", "[components][inputs][range][keyboard]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    auto            &range = window->appContainer().add<Range<unsigned int>>(0u, 10u, 1u, nullptr);
    systemWindow.layout();
    window->requestFocus(&range, true);
    window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    CHECK(range.value() == 0u);
    window->handleKeyPress(Key::LEFT, Mod{});
    CHECK(range.value() == 0u);
}

TEST_CASE("Range: the arrows move a floating point range by its step, else by a hundredth of it", "[components][inputs][range][keyboard]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    auto            &range = window->appContainer().add<Range<float>>(0.0f, 200.0f, 100.0f, nullptr);
    systemWindow.layout();
    window->requestFocus(&range, true);

    window->handleKeyPress(Key::RIGHT, Mod{}); // No step was set
    CHECK_THAT(range.value(), WithinAbs(102.0, 0.001));
    window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    CHECK_THAT(range.value(), WithinAbs(82.0, 0.001));

    range.step(0.5f).value(100.0f);
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK_THAT(range.value(), WithinAbs(100.5, 0.001));
    window->handleKeyPress(Key::LEFT, Mod{.shift = true});
    CHECK_THAT(range.value(), WithinAbs(95.5, 0.001));
}

TEST_CASE("Range: the arrows move a logarithmic range in proportion, whatever its step", "[components][inputs][range][keyboard]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    auto            &range = window->appContainer().add<Range<float>>(20.0f, 20000.0f, 1000.0f, nullptr)
                                  .mode(RangeMode::Logarithmic).step(1.0f);
    systemWindow.layout();
    window->requestFocus(&range, true);
    const float before = range.getLinearPercentage();
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK_THAT(range.getLinearPercentage(), WithinAbs(before + 0.01, 0.0001));

    // An integer one moves by one where a hundredth rounds back to the same value
    auto &integer = window->appContainer().add<Range<int>>(0, 10, 5, nullptr).mode(RangeMode::Logarithmic);
    systemWindow.layout();
    window->requestFocus(&integer, true);
    window->handleKeyPress(Key::RIGHT, Mod{});
    CHECK(integer.value() == 6);
    window->handleKeyPress(Key::LEFT, Mod{});
    CHECK(integer.value() == 5);
}

TEST_CASE("Range: the wheel over a disabled range scrolls its viewport", "[components][range][disabled]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    auto             content = std::make_shared<Div>();
    content->size(300, 1000).shrink(0);
    auto &range    = content->add<Range<int>>(0, 10, 5, nullptr).size(200, 40);
    auto &scroller = window->appContainer().add<Scroller>(content).size(300, 200);
    int wheels = 0, changes = 0;
    range.onMouseScroll([&] { ++wheels; }).onChange([&] { ++changes; });
    systemWindow.layout();
    const MouseEvent wheel{.x = 50, .y = 20, .scrollY = -1};
    window->handleMouseScroll(wheel);
    REQUIRE(range.value() == 4);
    REQUIRE(scroller.viewport()->scrollY() == 0);

    range.enabled(false);
    window->handleMouseScroll(wheel);
    CHECK(range.value() == 4);
    CHECK(changes == 1);
    CHECK(wheels == 1);
    CHECK(scroller.viewport()->scrollY() < 0);

    // Even when the signal is emitted directly, the range itself must ignore it.
    range.mouseScrolled.emit(wheel);
    CHECK(range.value() == 4);
    CHECK(changes == 1);
}

TEST_CASE("Range: disabling it mid-drag ends the drag on the next move", "[components][range][disabled]") {
    RangeFixture fixture;
    fixture.button(0.5f, true);
    REQUIRE(fixture.starts == 1);
    fixture.range.enabled(false);
    fixture.move(0.7f);
    CHECK(fixture.ends == 1);
    CHECK_FALSE(fixture.range.getMouseDown());
    fixture.button(0.7f, false);
    CHECK(fixture.ends == 1);
    CHECK(fixture.changes.size() == 1);
}

TEST_CASE("Range: a drag emits its start and its end once", "[components][inputs][range]") {
    RangeFixture fixture;

    fixture.button(0.5f, true);
    CHECK(fixture.starts == 1);
    CHECK(fixture.ends == 0);
    CHECK(fixture.changes.size() == 1); // After the start: the press's value is the drag's first
    fixture.move(0.6f);
    fixture.move(0.7f);
    CHECK(fixture.starts == 1);
    fixture.window->handleMouseButtonChange({.x = 2000, .y = 2000, .button = MouseButton::LEFT, .down = false}); // Outside
    CHECK(fixture.ends == 1);
    fixture.move(0.2f); // Over: no drag any more
    CHECK(fixture.ends == 1);
    CHECK(fixture.changes.size() == 3);

    // Another button doesn't drag
    fixture.button(0.5f, true, MouseButton::RIGHT);
    fixture.button(0.5f, false, MouseButton::RIGHT);
    CHECK(fixture.starts == 1);
    CHECK(fixture.ends == 1);

    // Disabled, nothing
    fixture.range.enabled(false);
    fixture.button(0.5f, true);
    fixture.button(0.5f, false);
    CHECK(fixture.starts == 1);
    CHECK(fixture.ends == 1);
}

TEST_CASE("Range: a touch drag emits its start and its end once", "[components][inputs][range][touch]") {
    using ms = std::chrono::milliseconds;
    const RangeFixture fixture;
    const auto [x, y] = fixture.along(0.2f);
    fixture.window->handleTouchPress(x, y, ms(1000));
    fixture.window->handleTouchMove(x + 40.0f, y, ms(1010)); // Past the slop: a press, then a drag
    fixture.window->handleTouchMove(x + 80.0f, y, ms(1020));
    CHECK(fixture.starts == 1);
    CHECK(fixture.ends == 0);
    fixture.window->handleTouchRelease(x + 80.0f, y, ms(1030));
    CHECK(fixture.starts == 1);
    CHECK(fixture.ends == 1);
    CHECK_FALSE(fixture.changes.empty());

    // A cancelled touch ends its drag too
    fixture.window->handleTouchPress(x, y, ms(2000));
    fixture.window->handleTouchMove(x + 40.0f, y, ms(2010));
    fixture.window->handleTouchCancel(ms(2020));
    CHECK(fixture.starts == 2);
    CHECK(fixture.ends == 2);
}

TEST_CASE("Range: removed mid-drag ends the drag", "[components][inputs][range]") {
    RangeFixture fixture;
    fixture.button(0.5f, true);
    CHECK(fixture.starts == 1);
    const auto keep = fixture.range.shared_from_this();
    fixture.window->appContainer().remove(fixture.range);
    CHECK(fixture.ends == 1);
}

TEST_CASE("Range<double> keeps a double's precision", "[components][inputs][range]") {
    auto                   window = std::make_shared<TestWindow>();
    const FakeSystemWindow systemWindow{window, 800, 600};
    auto                  &range  = window->appContainer().add<Range<double>>(0.0, 1.0, 0.0, nullptr);
    range.value(0.1234567890123);
    CHECK(range.value() == 0.1234567890123);
    range.sync(0.9876543210987);
    CHECK(range.value() == 0.9876543210987);
}

TEST_CASE("NumberStepper: sync sets the value without emitting changed", "[components][inputs][stepper]") {
    auto             window = std::make_shared<TestWindow>();
    FakeSystemWindow systemWindow{window, 800, 600};
    std::vector<double> changes;
    auto &stepper = window->appContainer().add<NumberStepper>(0, [&](const double value) { changes.push_back(value); });
    stepper.range(0, 10);
    systemWindow.layout();
    stepper.sync(4);
    CHECK(stepper.value() == 4);
    CHECK(stepper.text() == "4");
    stepper.sync(40);
    CHECK(stepper.value() == 10);
    CHECK(changes.empty());

    window->requestFocus(&stepper, true);
    window->handleKeyPress(Key::DOWN, Mod{});
    CHECK(changes == std::vector<double>{9});
}
