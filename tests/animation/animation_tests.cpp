#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <psychic-ui/Div.hpp>
#include <psychic-ui/Window.hpp>
#include <psychic-ui/animation/Animation.hpp>
#include <psychic-ui/animation/Interpolation.hpp>
#include <psychic-ui/animation/Timing.hpp>
#include <psychic-ui/animation/Tween.hpp>
#include <psychic-ui/components/Switch.hpp>
#include <psychic-ui/components/Toast.hpp>
#include <psychic-ui/style/Color.hpp>
#include <psychic-ui/style/Length.hpp>
#include <psychic-ui/style/Properties.hpp>
#include <psychic-ui/style/StyleManager.hpp>
#include <psychic-ui/themes/pivotal.hpp>
#include "../backends/fake_system_window.hpp"

using namespace psychic_ui;
using namespace std::chrono_literals;
using Catch::Approx;

namespace {
    using P = Property;

    /**
     * A window with its own style manager and no skin set, laid out at 400 × 300
     */
    struct MotionWindow : Window {
        explicit MotionWindow(std::shared_ptr<StyleManager> manager = std::make_shared<StyleManager>()) :
            Window("Motion") {
            setStyleManager(std::move(manager));
            setWindowSize(400, 300);
        }
    };

    /**
     * A div that says whether its Yoga node is dirty
     */
    struct Probe : Div {
        using Div::isValid;
    };

    struct Scene {
        std::shared_ptr<StyleManager> manager = std::make_shared<StyleManager>();
        std::shared_ptr<MotionWindow> window  = std::make_shared<MotionWindow>(manager);
        Probe                         *box{nullptr};

        Scene() {
            box = &window->appContainer().add<Probe>();
            box->addClassName("box");
        }

        StyleManager &styles() { return *window->styleManager(); }

        /**
         * A frame at `time`: what drawAll does before painting
         */
        void frame(std::chrono::nanoseconds time) {
            window->updateAnimations(time);
            window->updateStylesAndLayout();
        }
    };

    std::uint32_t argbOf(const Div &div) { return div.computedStyle().backgroundColor().argb(); }
}

// region Timing

TEST_CASE("Easing curves are CSS's cubic Béziers", "[animation][ease]") {
    CHECK(Ease::Linear.at(0.3f) == Approx(0.3f));
    CHECK(Ease::Standard.at(0.0f) == 0.0f);
    CHECK(Ease::Standard.at(1.0f) == 1.0f);
    CHECK(Ease::Standard.at(0.5f) == Approx(0.8024f).margin(1e-3));
    CHECK(Ease::In.at(0.5f) == Approx(0.3154f).margin(1e-3));
    CHECK(Ease::Out.at(0.5f) == Approx(0.6846f).margin(1e-3));
    CHECK(Ease::InOut.at(0.5f) == Approx(0.5f).margin(1e-3));
    CHECK(Ease::InOut.at(0.25f) == Approx(0.1292f).margin(1e-3));
    // Pivotal's --ease-out-quick
    CHECK(Ease{0.16f, 1.0f, 0.3f, 1.0f}.at(0.25f) == Approx(0.8256f).margin(1e-3));
    // Outside 0-1, the ends
    CHECK(Ease::Out.at(-1.0f) == 0.0f);
    CHECK(Ease::Out.at(2.0f) == 1.0f);
}

TEST_CASE("A timing is a duration with a curve, a spring, or instant", "[animation][timing]") {
    CHECK(Timing{}.instant());
    CHECK(Timing{0ms}.instant());
    CHECK_FALSE(Timing{100ms}.instant());
    CHECK(Timing{100ms}.ease() == Ease::Standard);
    CHECK(Timing{100ms, Ease::Out}.ease() == Ease::Out);
    CHECK(Timing{Spring::Snappy}.isSpring());
    CHECK_FALSE(Timing{Spring::Snappy}.instant());
    CHECK(Spring::Gentle.dampingRatio() == Approx(1.0f).margin(0.01));
    CHECK(Spring::Snappy.dampingRatio() < 1.0f);
}

TEST_CASE("A timing answers where a value is as an offset from its target", "[animation][timing]") {
    // A curve: the offset left along the ease, its exact velocity, settled once the duration is over
    const Timing linear{100ms, Ease::Linear};
    const Approach half = linear.approach(1.0f, 0.0f, 0.05f, 1e-3f);
    CHECK(half.offset == Approx(0.5f));
    CHECK(half.velocity == Approx(-10.0f));
    CHECK_FALSE(half.settled);
    const Approach end = linear.approach(1.0f, 0.0f, 0.1f, 1e-3f);
    CHECK(end.settled);
    CHECK(end.offset == 0.0f);

    // A curved ease's velocity is its Bézier's derivative: dy/dx by a finite difference of `at`
    const Timing   out{200ms, Ease::Out};
    const float    h        = 1e-3f;
    const float    dydx     = (Ease::Out.at(0.25f + h) - Ease::Out.at(0.25f - h)) / (2.0f * h);
    const Approach approach = out.approach(2.0f, 0.0f, 0.05f, 1e-3f);
    CHECK(approach.offset == Approx(2.0f * (1.0f - Ease::Out.at(0.25f))));
    CHECK(approach.velocity == Approx(-2.0f * dydx / 0.2f).epsilon(1e-2));

    // A spring settles within its tolerance, and keeps its velocity on a retarget where a curve starts from rest
    const Timing snappy{Spring::Snappy};
    CHECK_FALSE(snappy.approach(1.0f, 0.0f, 0.0f, 1e-3f).settled);
    CHECK(snappy.approach(1.0f, 0.0f, 0.05f, 1e-3f).velocity < 0.0f);
    CHECK(snappy.approach(1.0f, 0.0f, 2.0f, 1e-3f).settled);
    CHECK(snappy.approach(1.0f, 0.0f, std::chrono::duration<float>(Spring::maxTime).count(), 0.0f).settled);
    CHECK(snappy.keepsVelocity());
    CHECK_FALSE(linear.keepsVelocity());
    // A spring starting with a velocity away from its target moves away first; a curve ignores it
    CHECK(snappy.approach(0.0f, 10.0f, 0.01f, 1e-3f).offset > 0.0f);
    CHECK(linear.approach(0.0f, 10.0f, 0.01f, 1e-3f).offset == 0.0f);
}

// endregion

// region Tween

TEST_CASE("A tween follows its curve at explicit times, and retargets from where it is", "[animation][tween]") {
    Tween tween{{0.0f}, 1};
    tween.retarget({100.0f}, Timing{100ms, Ease::Linear}, 1000ms);
    CHECK(tween.running());

    CHECK(tween.advance(1000ms));
    CHECK(tween.value()[0] == Approx(0.0f));
    CHECK(tween.advance(1050ms));
    CHECK(tween.value()[0] == Approx(50.0f));

    // Mid-way, back to 0: from 50, over the whole duration again
    tween.retarget({0.0f}, Timing{100ms, Ease::Linear}, 1050ms);
    CHECK(tween.advance(1100ms));
    CHECK(tween.value()[0] == Approx(25.0f));
    CHECK_FALSE(tween.advance(1150ms));
    CHECK(tween.value()[0] == 0.0f);
    CHECK_FALSE(tween.running());
}

TEST_CASE("A tween started between frames starts with the next one", "[animation][tween]") {
    Tween tween{{0.0f}, 1};
    tween.retarget({10.0f}, Timing{100ms, Ease::Linear}, std::nullopt);
    CHECK(tween.advance(5000ms)); // Starts here
    CHECK(tween.value()[0] == 0.0f);
    tween.advance(5050ms);
    CHECK(tween.value()[0] == Approx(5.0f));
}

TEST_CASE("An instant timing jumps", "[animation][tween]") {
    Tween tween{{0.0f}, 1};
    tween.retarget({10.0f}, Timing{}, 0ms);
    CHECK_FALSE(tween.running());
    CHECK(tween.value()[0] == 10.0f);
}

TEST_CASE("A spring settles on its target, overshooting when underdamped", "[animation][spring]") {
    Tween tween{{0.0f}, 1};
    tween.retarget({100.0f}, Timing{Spring::Snappy}, 0ms);
    float most = 0.0f;
    auto  time = 0ms;
    while (tween.advance(time) && time < 5s) {
        most = std::max(most, tween.value()[0]);
        time += 16ms;
    }
    CHECK_FALSE(tween.running());
    CHECK(time < 1s);
    CHECK(tween.value()[0] == 100.0f);
    CHECK(most > 100.0f); // Snappy overshoots a little

    // Critically damped, it doesn't
    Tween gentle{{0.0f}, 1};
    gentle.retarget({100.0f}, Timing{Spring::Gentle}, 0ms);
    most = 0.0f;
    for (auto tick = 0ms; tick < 3s && gentle.advance(tick); tick += 16ms) {
        most = std::max(most, gentle.value()[0]);
    }
    CHECK_FALSE(gentle.running());
    CHECK(most <= 100.0f + 0.1f);
}

TEST_CASE("A spring is the same whatever the frame rate", "[animation][spring]") {
    Tween a{{0.0f}, 1};
    Tween b{{0.0f}, 1};
    a.retarget({100.0f}, Timing{Spring::Bouncy}, 0ms);
    b.retarget({100.0f}, Timing{Spring::Bouncy}, 0ms);
    for (auto time = 0ms; time <= 120ms; time += 8ms) {
        a.advance(time);
    }
    b.advance(120ms);
    CHECK(a.value()[0] == Approx(b.value()[0]).margin(1e-3));
}

TEST_CASE("A spring keeps its velocity when retargeted; a curve starts from rest", "[animation][spring]") {
    Tween spring{{0.0f}, 1};
    spring.retarget({100.0f}, Timing{Spring::Snappy}, 0ms);
    spring.advance(50ms);
    const float value = spring.value()[0];
    CHECK(spring.velocity()[0] > 0.0f);

    // Sent back: it still moves forward for a moment, then turns
    spring.retarget({0.0f}, Timing{Spring::Snappy}, 50ms);
    spring.advance(55ms);
    CHECK(spring.value()[0] > value);
    for (auto time = 60ms; time < 3s && spring.advance(time); time += 16ms) {}
    CHECK(spring.value()[0] == 0.0f);

    Tween curve{{0.0f}, 1};
    curve.retarget({100.0f}, Timing{100ms, Ease::Linear}, 0ms);
    curve.advance(50ms);
    curve.retarget({0.0f}, Timing{100ms, Ease::Linear}, 50ms);
    curve.advance(55ms);
    CHECK(curve.value()[0] < 50.0f);
}

TEST_CASE("Colors interpolate premultiplied", "[animation][color]") {
    const Channels red = Interpolation<Color>::channels(rgb(0xFF0000));
    const Channels none{};
    // Half-way from transparent: half the alpha, the same red
    Channels half{};
    std::ranges::transform(red, none, half.begin(), [](float a, float b) { return (a + b) / 2.0f; });
    CHECK(Interpolation<Color>::value(half, {}).argb() == 0x80FF0000u);
    CHECK(Interpolation<Color>::value(Interpolation<Color>::channels(argb(0x40123456)), {}).argb() == 0x40123456u);
    // A length changes unit at once, but zero is zero in any unit
    CHECK(Interpolation<Length>::target(Length{10}, Length{20}) == Length{20});
    CHECK_FALSE(Interpolation<Length>::target(Length{10}, 50_pct));
    CHECK_FALSE(Interpolation<Length>::target(Length{10}, Auto));
    CHECK(Interpolation<Length>::target(50_pct, Length{0}) == 0_pct);
    CHECK(Interpolation<Length>::target(Length{0}, 50_pct) == 50_pct);
}

// endregion

// region Animated and animate

TEST_CASE("Animated moves with its owner's window, and jumps without one", "[animation][animated]") {
    const Scene scene;
    Animated<float> value{scene.box, 0.0f, Timing{100ms, Ease::Linear}};

    scene.window->updateAnimations(1000ms);
    value.to(10.0f); // In a frame: starts at its time
    CHECK(value.animating());
    CHECK(value.target() == 10.0f);
    CHECK(scene.window->animating());
    scene.window->updateAnimations(1050ms);
    CHECK(value.value() == Approx(5.0f));
    scene.window->updateAnimations(1100ms);
    CHECK(value.value() == 10.0f);
    CHECK_FALSE(value.animating());
    CHECK_FALSE(scene.window->animating());

    Div detached;
    Animated<Color> color{&detached, rgb(0x000000), Timing{100ms}};
    color.to(rgb(0xFFFFFF));
    CHECK(color.value() == rgb(0xFFFFFF));
    CHECK_FALSE(color.animating());
}

TEST_CASE("An Animated that goes stops being ticked", "[animation][animated]") {
    const Scene scene;
    {
        Animated<float> value{scene.box, 0.0f, Timing{100ms}};
        scene.window->updateAnimations(0ms);
        value.to(1.0f);
        CHECK(scene.window->animating());
    }
    scene.window->updateAnimations(10ms);
    CHECK_FALSE(scene.window->animating());
}

TEST_CASE("Div::animate calls back each frame and ends with its div", "[animation][animate]") {
    Scene scene;
    std::vector<float> seen{};
    scene.window->updateAnimations(0ms);
    scene.box->animate(0.0f, 1.0f, Timing{100ms, Ease::Linear}, [&seen](float t) { seen.push_back(t); });
    REQUIRE(seen.size() == 1);
    CHECK(seen.back() == 0.0f);
    scene.window->updateAnimations(50ms);
    CHECK(seen.back() == Approx(0.5f));
    scene.window->updateAnimations(100ms);
    CHECK(seen.back() == 1.0f);
    CHECK_FALSE(scene.window->animating());

    // Removed and destroyed mid-way: no more calls
    seen.clear();
    scene.box->animate(0.0f, 1.0f, Timing{100ms}, [&seen](float t) { seen.push_back(t); });
    scene.window->appContainer().removeAll();
    scene.box = nullptr;
    scene.window->updateAnimations(150ms);
    CHECK(seen.size() == 1);
    CHECK_FALSE(scene.window->animating());
}

TEST_CASE("Animated and Div::animate go to their end once their div has left the window", "[animation][animated][animate]") {
    Scene scene;
    const auto         other = std::make_shared<MotionWindow>();
    const auto         keep = scene.box->shared_from_this();
    std::vector<float> seen{};
    Animated<float>    value{scene.box, 0.0f, Timing{100ms, Ease::Linear}};
    scene.window->updateAnimations(0ms);
    value.to(10.0f);
    scene.box->animate(0.0f, 1.0f, Timing{100ms, Ease::Linear}, [&seen](float t) { seen.push_back(t); });
    scene.window->updateAnimations(20ms);
    REQUIRE(seen.back() == Approx(0.2f));

    // Removed and added back between two frames (rows sorted): they go on
    scene.window->appContainer().remove(*scene.box);
    scene.window->appContainer().add(keep);
    scene.window->updateAnimations(50ms);
    CHECK(value.value() == Approx(5.0f));
    CHECK(seen.back() == Approx(0.5f));

    SECTION("Removed") {
        scene.window->appContainer().remove(*scene.box);
    }
    SECTION("Moved to another window") {
        other->appContainer().add(keep);
    }
    const std::size_t calls = seen.size();
    CHECK(seen.back() == Approx(0.5f)); // Not called while it is being removed
    scene.window->updateAnimations(60ms);
    CHECK(value.value() == 10.0f);
    CHECK_FALSE(value.animating());
    CHECK(seen.size() == calls + 1);
    CHECK(seen.back() == 1.0f);
    CHECK_FALSE(scene.window->animating());
    scene.window->updateAnimations(70ms);
    CHECK(seen.size() == calls + 1);
}

// endregion

// region Style transitions

TEST_CASE("A paint-only property transitions without touching the layout", "[animation][transition]") {
    Scene scene;
    scene.styles().style(".box").backgroundColor(rgb(0x000000)).width(100).height(100)
         .transition(P::backgroundColor, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.on").backgroundColor(rgb(0xFF0000));

    // The first style doesn't transition
    scene.frame(0ms);
    CHECK(argbOf(*scene.box) == 0xFF000000u);
    CHECK_FALSE(scene.box->transitioning());

    scene.box->addClassName("on");
    scene.frame(1000ms);
    CHECK(scene.box->transitioning(P::backgroundColor));
    CHECK(argbOf(*scene.box) == 0xFF000000u); // Starts where it was
    CHECK(scene.box->targetStyle().backgroundColor() == rgb(0xFF0000));
    CHECK(scene.box->isValid()); // Yoga never saw it
    CHECK(scene.window->animating());
    CHECK(scene.window->needsFrame());

    scene.frame(1050ms);
    CHECK(argbOf(*scene.box) == 0xFF800000u);
    CHECK(scene.box->isValid());

    scene.frame(1100ms);
    CHECK(argbOf(*scene.box) == 0xFFFF0000u);
    CHECK_FALSE(scene.box->transitioning());
    CHECK_FALSE(scene.window->animating());
    CHECK_FALSE(scene.window->needsFrame());
}

TEST_CASE("The animation speed slows the animation clock down", "[animation][transition]") {
    Scene scene;
    scene.styles().style(".box").backgroundColor(rgb(0x000000)).width(100).height(100)
         .transition(P::backgroundColor, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.on").backgroundColor(rgb(0xFF0000));
    scene.frame(0ms);
    scene.window->animationSpeed(0.5f);
    scene.box->addClassName("on");
    scene.frame(1000ms);
    scene.frame(1100ms); // 50 ms of animation
    CHECK(argbOf(*scene.box) == 0xFF800000u);
    scene.window->animationSpeed(1.0f);
    scene.frame(1150ms); // 50 more, at full speed
    CHECK(argbOf(*scene.box) == 0xFFFF0000u);
    CHECK_FALSE(scene.box->transitioning());
}

TEST_CASE("A layout property transitions through Yoga, and retargets mid-way", "[animation][transition][layout]") {
    Scene scene;
    scene.styles().style(".box").width(100).height(20).transition(P::width, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.wide").width(200);
    scene.frame(0ms);
    CHECK(scene.box->getWidth() == 100);

    scene.box->addClassName("wide");
    scene.frame(1000ms);
    CHECK(scene.box->getWidth() == 100);
    scene.frame(1050ms);
    CHECK(scene.box->getWidth() == 150);

    // Back, from 150, over the whole duration
    scene.box->removeClassName("wide");
    scene.frame(1050ms);
    scene.frame(1100ms);
    CHECK(scene.box->getWidth() == 125);
    scene.frame(1150ms);
    CHECK(scene.box->getWidth() == 100);
    CHECK_FALSE(scene.box->transitioning());
}

TEST_CASE("Only the winning rule's transition applies; others change at once", "[animation][transition]") {
    Scene scene;
    scene.styles().style(".box").opacity(1.0f).borderRadius(0)
         .transition(P::opacity, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.faded").opacity(0.0f).borderRadius(10);
    scene.styles().style(".box.faded.still").transition(Transition{});
    scene.frame(0ms);
    scene.box->addClassName("faded");
    scene.frame(0ms);
    scene.frame(50ms);
    CHECK(scene.box->computedStyle().opacity() == Approx(0.5f));
    CHECK(scene.box->computedStyle().borderRadius() == 10.0f); // Not in the transition

    // A rule that wins with no transition stops it where the new style says
    scene.box->addClassName("still");
    scene.frame(60ms);
    CHECK(scene.box->computedStyle().opacity() == 0.0f);
    CHECK_FALSE(scene.box->transitioning());
}

TEST_CASE("A color appearing fades in from transparent, and goes at the end", "[animation][transition]") {
    Scene scene;
    scene.styles().style(".box").width(10).height(10).transition(P::outlineColor, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.ring").outlineColor(rgb(0x0000FF)).outlineWidth(2);
    scene.frame(0ms);
    CHECK_FALSE(scene.box->computedStyle().has(P::outlineColor));

    scene.box->addClassName("ring");
    scene.frame(0ms);
    CHECK(scene.box->computedStyle().outlineWidth() == 2.0f); // Snaps, not in the transition
    scene.frame(50ms);
    CHECK(scene.box->computedStyle().outlineColor().argb() == 0x800000FFu);

    scene.box->removeClassName("ring");
    scene.frame(50ms);
    CHECK(scene.box->computedStyle().has(P::outlineColor)); // Fading out
    scene.frame(200ms);
    CHECK_FALSE(scene.box->computedStyle().has(P::outlineColor));
    CHECK_FALSE(scene.box->transitioning());
}

TEST_CASE("Children inherit the blend", "[animation][transition]") {
    Scene scene;
    const Div &child = scene.box->add<Div>();
    scene.styles().style(".box").color(rgb(0x000000)).transition(P::color, Timing{100ms, Ease::Linear});
    scene.styles().style(".box.on").color(rgb(0xFFFFFF));
    scene.frame(0ms);
    scene.box->addClassName("on");
    scene.frame(0ms);
    scene.frame(50ms);
    CHECK(child.computedStyle().color().argb() == 0xFF808080u);
    scene.frame(100ms);
    CHECK(child.computedStyle().color().argb() == 0xFFFFFFFFu);
}

TEST_CASE("New rules, reduced motion and a div's first style in a window don't transition", "[animation][transition]") {
    Scene scene;
    scene.styles().style(".box").backgroundColor(rgb(0x000000)).transition(P::backgroundColor, Timing{100ms});
    scene.frame(0ms);

    // A theme switch reloads the rules: everything changes at once
    scene.styles().theme(themes::pivotalLight);
    scene.styles().style(".box").backgroundColor(rgb(0xFFFFFF)).transition(P::backgroundColor, Timing{100ms});
    scene.frame(10ms);
    CHECK(argbOf(*scene.box) == 0xFFFFFFFFu);
    CHECK_FALSE(scene.box->transitioning());

    // Moved to another window: its first style there doesn't blend either
    scene.styles().style(".box.on").backgroundColor(rgb(0xFF0000));
    auto other = std::make_shared<MotionWindow>(scene.manager);
    auto moved = scene.window->appContainer().children().front();
    scene.window->appContainer().remove(moved);
    moved->addClassName("on");
    other->appContainer().add(moved);
    other->updateAnimations(20ms);
    other->updateStylesAndLayout();
    CHECK(argbOf(*moved) == 0xFFFF0000u);

    // Reduced motion: at once, and what moved ends
    moved->removeClassName("on");
    other->updateAnimations(30ms);
    other->updateStylesAndLayout();
    CHECK(moved->transitioning());
    other->reducedMotion(true);
    CHECK_FALSE(moved->transitioning());
    CHECK(argbOf(*moved) == 0xFFFFFFFFu);
    moved->addClassName("on");
    other->updateAnimations(40ms);
    other->updateStylesAndLayout();
    CHECK(argbOf(*moved) == 0xFFFF0000u);
    CHECK_FALSE(other->animating());
}

TEST_CASE("Transitions declared inline, a few timings", "[animation][transition]") {
    Transition transition{};
    transition.add(mask({P::color, P::opacity}), Timing{100ms});
    transition.add(mask({P::opacity}), Timing{Spring::Snappy});
    CHECK(*transition.timing(P::color) == Timing{100ms});
    CHECK(transition.timing(P::opacity)->isSpring());
    CHECK(transition.timing(P::width) == nullptr);
    CHECK(transition.properties() == mask({P::color, P::opacity}));

    Scene scene;
    scene.box->size(10, 10).opacity(1.0f).transition(P::opacity, Timing{100ms, Ease::Linear});
    scene.frame(0ms);
    scene.box->opacity(0.0f);
    scene.frame(0ms);
    scene.frame(25ms);
    CHECK(scene.box->computedStyle().opacity() == Approx(0.75f));
}

// endregion

// region Frames

TEST_CASE("The window says when it needs a frame, and how long it may sleep", "[animation][frames]") {
    auto window = std::make_shared<psychic_ui_tests::TestWindow>();
    psychic_ui_tests::FakeSystemWindow system{window};
    system.layout();
    CHECK_FALSE(window->needsFrame());
    CHECK(window->untilNextFrame(0ms) == std::nullopt);

    // Asked for
    window->requestFrame();
    CHECK(window->needsFrame());
    CHECK(window->untilNextFrame(0ms) == 0ns);
    system.layout();
    CHECK_FALSE(window->needsFrame());

    // A style change
    window->appContainer().add<Div>();
    CHECK(window->needsFrame());
    system.layout();
    CHECK_FALSE(window->needsFrame());

    // A toast: its timer, from the frame that shows it
    window->toast({.title = "Saved", .timeout = 5s});
    system.layout();
    window->updatePopups(10s);
    system.layout();
    CHECK_FALSE(window->needsFrame());
    CHECK(window->nextFrameTime() == 15s);
    CHECK(window->untilNextFrame(12s) == 3s);
    window->updatePopups(15s);
    CHECK(window->toasts().toasts().empty());
    system.layout();
    CHECK(window->untilNextFrame(15s) == std::nullopt);
}

TEST_CASE("Turning on reduced motion asks for the frame that shows where what moved ended", "[animation][frames][reduced-motion]") {
    struct Mover : Div {
        Animated<float> offset{this, 0.0f, Timing{100ms}};
    };

    auto window = std::make_shared<psychic_ui_tests::TestWindow>();
    window->reducedMotion(false);
    psychic_ui_tests::FakeSystemWindow system{window};
    auto &mover = window->appContainer().add<Mover>();
    mover.size(10, 10).opacity(1.0f).transition({P::opacity, P::backgroundColor}, Timing{100ms});
    window->styleManager()->style(".leaving").backgroundColor(rgb(0xFF0000));
    const auto frame = [&](const std::chrono::nanoseconds time) {
        window->updateAnimations(time);
        window->updateStylesAndLayout();
    };
    frame(0ms);
    frame(1000ms);
    REQUIRE(window->untilNextFrame(1000ms) == std::nullopt);
    system.wakes = 0;

    // It wakes the loop, and one frame is enough: the window idles after it
    const auto reduce = [&]() {
        frame(1050ms);
        REQUIRE(window->animating());
        REQUIRE(system.wakes == 0);
        window->reducedMotion(true);
        CHECK_FALSE(window->animating());
        CHECK(system.wakes == 1);
        CHECK(window->untilNextFrame(1050ms) == 0ns);
        frame(1050ms);
        CHECK(window->untilNextFrame(1050ms) == std::nullopt);
        CHECK(system.wakes == 1);
    };

    SECTION("An Animated") {
        mover.offset.to(10.0f);
        reduce();
        CHECK(mover.offset.value() == 10.0f);
    }

    SECTION("A style transition") {
        mover.opacity(0.5f);
        reduce();
        CHECK(mover.computedStyle().opacity() == 0.5f);
    }

    SECTION("A div leaving") {
        const auto keep = mover.shared_from_this();
        mover.exit("leaving", [&]() { window->appContainer().remove(mover); });
        REQUIRE(mover.exiting());
        reduce();
        CHECK_FALSE(mover.exiting());
        CHECK(mover.parent() == nullptr);
    }

    SECTION("Nothing moved: an idle window stays idle") {
        window->reducedMotion(true);
        window->reducedMotion(true); // Again
        window->reducedMotion(false);
        CHECK(system.wakes == 0);
        CHECK(window->untilNextFrame(1000ms) == std::nullopt);
    }
}

TEST_CASE("Reducing motion in a callback ends the whole frame's animations once", "[animation][reduced-motion]") {
    Scene scene;
    scene.frame(0ms);
    REQUIRE_FALSE(scene.window->needsFrame());
    constexpr Timing timing{100ms, Ease::Linear};
    Animated<float> offset{scene.box, 0, timing};
    offset.to(10);
    std::vector<float> before, caller, after;
    scene.box->animate(0, 1, timing, [&](float t) { before.push_back(t); });
    const bool midway = GENERATE(true, false);
    scene.box->animate(0, 1, Timing{midway ? 100ms : 50ms, Ease::Linear}, [&](float t) {
        caller.push_back(t);
        if (t > 0) {
            scene.window->reducedMotion(true); // Again at the end if called midway
        }
    });
    scene.box->animate(0, 1, timing, [&](float t) { after.push_back(t); });

    scene.window->updateAnimations(50ms);
    CHECK_FALSE(scene.window->animating());
    CHECK(scene.window->needsFrame());
    CHECK(offset.value() == 10);
    CHECK_FALSE(offset.animating());
    scene.window->updateStylesAndLayout();
    CHECK_FALSE(scene.window->needsFrame());
    scene.frame(75ms);
    CHECK(before == std::vector<float>{0, 0.5f, 1});
    CHECK(caller == (midway ? std::vector<float>{0, 0.5f, 1} : std::vector<float>{0, 1}));
    CHECK(after == std::vector<float>{0, 1});
}

TEST_CASE("Turning motion back on in the same callback only affects new animations", "[animation][reduced-motion]") {
    Scene scene;
    const auto detached = scene.window->appContainer().add<Div>().shared_from_this();
    constexpr Timing timing{100ms, Ease::Linear};
    std::vector<float> seen;
    Animated<float> next{scene.box, 0, Timing{50ms}};
    scene.frame(0ms);
    next.to(5); // Finishes this frame, then starts again in the callback
    detached->animate(0, 1, timing, [&](float t) { seen.push_back(t); });
    scene.box->animate(0, 1, Timing{50ms}, [&](float t) {
        if (t == 1) {
            scene.window->appContainer().remove(detached);
            scene.window->reducedMotion(true).reducedMotion(false);
            next.timing(timing).to(10);
        }
    });
    scene.window->updateAnimations(50ms);
    CHECK(seen == std::vector<float>{0, 0.5f, 1});
    CHECK(next.value() == 5);
    CHECK(next.animating());
    scene.window->updateAnimations(150ms);
    CHECK(next.value() == 10);
    CHECK_FALSE(scene.window->animating());
}

TEST_CASE("A finish callback can change the tree, start animations and change motion again", "[animation][reduced-motion]") {
    Scene scene;
    const auto other = std::make_shared<MotionWindow>();
    auto &removed = scene.window->appContainer().add<Div>();
    auto &moved = scene.window->appContainer().add<Div>();
    constexpr Timing timing{100ms, Ease::Linear};
    Animated<float> value{&moved, 0, timing};
    std::vector<float> gone, instant, next, last;
    scene.frame(0ms);
    other->updateAnimations(0ms);
    const bool reduceAgain = GENERATE(false, true);
    scene.box->animate(0, 1, timing, [&](float t) {
        if (t > 0 && t < 1) {
            scene.window->reducedMotion(true);
        } else if (t == 1) {
            scene.window->appContainer().remove(removed);
            other->appContainer().add(moved.shared_from_this());
            value.to(2);
            scene.box->animate(0, 1, timing, [&](float v) { instant.push_back(v); });
            scene.window->reducedMotion(false);
            scene.box->animate(0, 1, timing, [&](float v) { next.push_back(v); });
            if (reduceAgain) {
                scene.window->reducedMotion(true);
            }
        }
    });
    removed.animate(0, 1, timing, [&](float t) { gone.push_back(t); });
    value.to(1);
    scene.box->animate(0, 1, timing, [&](float t) { last.push_back(t); });

    scene.window->updateAnimations(50ms);
    CHECK(gone == std::vector<float>{0});
    CHECK(instant == std::vector<float>{0, 1});
    CHECK(last == std::vector<float>{0, 1});
    CHECK(scene.window->reducedMotion() == reduceAgain);
    CHECK(scene.window->animating() == !reduceAgain);
    CHECK(next.size() == (reduceAgain ? 2 : 1));
    scene.window->updateAnimations(150ms);
    CHECK(next == std::vector<float>{0, 1});
    CHECK_FALSE(scene.window->animating());
    CHECK(value.animating());
    other->updateAnimations(100ms);
    CHECK(value.value() == 2);
    CHECK_FALSE(other->animating());
}

TEST_CASE("A switch's thumb springs to its side", "[animation][switch]") {
    auto window = std::make_shared<psychic_ui_tests::TestWindow>();
    window->reducedMotion(false);
    psychic_ui_tests::FakeSystemWindow system{window};
    auto &toggle = window->appContainer().add<Switch>("Wi-Fi");
    system.layout();
    const Div *thumb = nullptr;
    std::function<void(const Div &)> find = [&](const Div &div) {
        for (const auto &child: div.children()) {
            if (child->classNames().contains("thumb")) {
                thumb = child.get();
            }
            find(*child);
        }
    };
    find(toggle);
    REQUIRE(thumb != nullptr);
    const int off = thumb->x();

    window->updateAnimations(1000ms);
    toggle.checked(true);
    window->updateStylesAndLayout();
    CHECK(thumb->x() == off);
    window->updateAnimations(1040ms);
    window->updateStylesAndLayout();
    const int between = thumb->x();
    CHECK(between > off);
    for (auto time = 1056ms; time < 3s && window->animating(); time += 16ms) {
        window->updateAnimations(time);
        window->updateStylesAndLayout();
    }
    CHECK_FALSE(window->animating());
    CHECK(thumb->x() > between);
    CHECK_FALSE(window->needsFrame());
}

// endregion
