#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <juce_gui_basics/juce_gui_basics.h>

// LAPiZ's animations: springs that settle quickly with a little bounce, and a soft blur on things while they move.
// Everything here only runs while something is moving, so a still window costs no CPU. With Animations off (the
// settings menu, or Windows' own "Show animations" turned off) every change happens at once.
namespace Motion
{
    //==============================================================================
    // On or off, for the whole plugin.
    inline std::atomic<bool>& onFlag() { static std::atomic<bool> on { true }; return on; }
    inline bool isOn() { return onFlag().load(); }
    inline void setOn (bool on) { onFlag().store (on); }

    // Whether Windows' "Show animations in Windows" is on (always true elsewhere). Motion.cpp.
    bool systemAllowsAnimation();

    //==============================================================================
    // How a spring feels: stiffer is quicker, less damping is bouncier. Mass is 1.
    struct Tuning
    {
        float stiffness, damping;
        float dampingRatio() const { return damping / (2.0f * std::sqrt (stiffness)); }
    };

    inline constexpr Tuning quick   { 420.0f, 20.0f };  // the main feel: settles in about 0.4 s, overshoots about 17 %
    inline constexpr Tuning glide   { 300.0f, 24.0f };  // knobs and curves gliding to a new sound: smooth, a small overshoot
    inline constexpr Tuning slide   { 520.0f, 30.0f };  // pages: quick, overshoots about 6 %
    inline constexpr Tuning squish  { 700.0f, 18.0f };  // buttons springing back after a press: bouncy
    inline constexpr Tuning leading { 700.0f, 34.0f };  // the tab highlight's front edge
    inline constexpr Tuning trailing { 300.0f, 22.0f }; // and its back edge, a little behind, so it stretches

    // A spring pulling a value toward its target. Change the target any time: it carries on from where it is,
    // with the speed it has, so a new change never jumps.
    struct Spring
    {
        float value = 0.0f, velocity = 0.0f, target = 0.0f;

        void snap (float v) { value = target = v; velocity = 0.0f; }
        bool isMoving() const { return value != target || velocity != 0.0f; }

        // Moves on by dt seconds. Returns true while still moving. restDistance is how close counts as there.
        bool step (float dt, Tuning tuning, float restDistance = 0.0005f)
        {
            if (! isMoving())
                return false;
            dt = juce::jlimit (0.0f, 0.1f, dt);
            const int substeps = juce::jmax (1, (int) std::ceil (dt * 240.0f));
            const float h = dt / (float) substeps;
            for (int i = 0; i < substeps; ++i)
            {
                velocity += (-tuning.stiffness * (value - target) - tuning.damping * velocity) * h;
                value += velocity * h;
            }
            if (std::abs (value - target) < restDistance && std::abs (velocity) < restDistance * 20.0f)
                snap (target);
            return isMoving();
        }
    };

    // Where a spring that starts at 0 (still) and is let go toward 1 is, t seconds later. For things that pop in on
    // their own schedule (the chord roll's notes), so they need no state.
    inline float springIn (float t, Tuning tuning = quick)
    {
        if (t <= 0.0f)
            return 0.0f;
        const float w0 = std::sqrt (tuning.stiffness), zeta = juce::jmin (0.999f, tuning.dampingRatio());
        const float wd = w0 * std::sqrt (1.0f - zeta * zeta);
        return 1.0f - std::exp (-zeta * w0 * t) * (std::cos (wd * t) + zeta * w0 / wd * std::sin (wd * t));
    }

    // The tests step time by hand (Driver::advanceAll) to picture an animation partway through.
    inline double& testClock() { static double t = -1.0; return t; }
    inline double now() { return testClock() >= 0.0 ? testClock() : juce::Time::getMillisecondCounterHiRes() * 0.001; }

    // Whether `c` should animate: Animations on and the component on screen (or the tests pretending it is).
    inline bool& pretendShowing() { static bool pretend = false; return pretend; }
    inline bool canAnimate (const juce::Component& c) { return isOn() && (c.isShowing() || pretendShowing()); }

    //==============================================================================
    // Calls tick(dt) about 60 times a second while it returns true, then stops. The time between calls is measured,
    // so the movement keeps the same speed however busy the computer is (FL Studio's window repaints at the
    // screen's own pace, and catches up).
    class Driver : private juce::Timer
    {
    public:
        explicit Driver (std::function<bool (float)> tickFunction) : tick (std::move (tickFunction)) {}
        ~Driver() override { stop(); }

        void start()
        {
            if (! isTimerRunning())
            {
                last = now();
                startTimerHz (60);
                running().push_back (this);
            }
        }
        void stop()
        {
            stopTimer();
            auto& all = running();
            all.erase (std::remove (all.begin(), all.end(), this), all.end());
        }
        bool isRunning() const { return isTimerRunning(); }

        // For the tests: moves the clock on by `seconds`, a frame at a time, running every animation.
        static void advanceAll (double seconds)
        {
            if (testClock() < 0.0)
                testClock() = juce::Time::getMillisecondCounterHiRes() * 0.001;
            for (double done = 0.0; done < seconds - 1.0e-9; done += 1.0 / 60.0)
            {
                testClock() += juce::jmin (1.0 / 60.0, seconds - done);
                const auto drivers = running();
                for (auto* d : drivers)
                    if (std::find (running().begin(), running().end(), d) != running().end())
                        d->timerCallback();
            }
        }

    private:
        static std::vector<Driver*>& running() { static std::vector<Driver*> all; return all; }

        void timerCallback() override
        {
            const double t = now();
            const float dt = (float) juce::jlimit (0.0, 0.05, t - last);
            last = t;
            if (! tick (dt))
                stop();
        }

        std::function<bool (float)> tick;
        double last = 0.0;
    };

    //==============================================================================
    // Blur: the picture shrunk to a quarter, softened, and drawn back at full size (smoothly stretched).
    // Cheap enough to make once when something starts moving, then just drawn each frame.
    inline void boxBlur (juce::Image& image, int passes)
    {
        juce::Image::BitmapData data (image, juce::Image::BitmapData::readWrite);
        const int w = data.width, h = data.height, ps = data.pixelStride;
        std::vector<juce::uint8> line ((size_t) juce::jmax (w, h) * (size_t) ps);
        for (int pass = 0; pass < passes; ++pass)
        {
            for (int y = 0; y < h; ++y) // across
            {
                auto* row = data.getLinePointer (y);
                std::copy (row, row + w * ps, line.begin());
                for (int x = 0; x < w; ++x)
                    for (int c = 0; c < ps; ++c)
                    {
                        const int l = juce::jmax (0, x - 1), r = juce::jmin (w - 1, x + 1);
                        row[x * ps + c] = (juce::uint8) ((line[(size_t) (l * ps + c)] + line[(size_t) (x * ps + c)] + line[(size_t) (r * ps + c)]) / 3);
                    }
            }
            for (int x = 0; x < w; ++x) // and down
            {
                for (int y = 0; y < h; ++y)
                    for (int c = 0; c < ps; ++c)
                        line[(size_t) (y * ps + c)] = data.getLinePointer (y)[x * ps + c];
                for (int y = 0; y < h; ++y)
                    for (int c = 0; c < ps; ++c)
                    {
                        const int u = juce::jmax (0, y - 1), d = juce::jmin (h - 1, y + 1);
                        data.getLinePointer (y)[x * ps + c] = (juce::uint8) ((line[(size_t) (u * ps + c)] + line[(size_t) (y * ps + c)] + line[(size_t) (d * ps + c)]) / 3);
                    }
            }
        }
    }

    inline juce::Image softened (const juce::Image& source, int shrink = 4, int passes = 2)
    {
        if (! source.isValid())
            return {};
        const int w = juce::jmax (1, source.getWidth() / shrink), h = juce::jmax (1, source.getHeight() / shrink);
        juce::Image shrunk (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Graphics g (shrunk);
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImage (source, juce::Rectangle<float> ((float) w, (float) h), juce::RectanglePlacement::stretchToFit);
        }
        boxBlur (shrunk, passes);
        return shrunk;
    }

    // Draws a picture at `area`, blurred by `blur` (0 sharp, 1 fully soft) and faded to `alpha`.
    inline void drawBlurred (juce::Graphics& g, const juce::Image& sharp, const juce::Image& soft,
                             juce::Rectangle<float> area, float alpha, float blur)
    {
        alpha = juce::jlimit (0.0f, 1.0f, alpha);
        blur = juce::jlimit (0.0f, 1.0f, blur);
        if (alpha <= 0.002f)
            return;
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        if (blur < 0.999f && sharp.isValid())
        {
            g.setOpacity (alpha * (1.0f - blur));
            g.drawImage (sharp, area, juce::RectanglePlacement::stretchToFit);
        }
        if (blur > 0.001f && soft.isValid())
        {
            g.setOpacity (alpha * juce::jmin (1.0f, blur * 1.3f));
            g.drawImage (soft, area, juce::RectanglePlacement::stretchToFit);
        }
        g.setOpacity (1.0f);
    }

    // The scale of the pixels a component is drawn with (the window size times the screen's own scale), capped at 2.
    inline float pixelScale (const juce::Component& c)
    {
        return juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (&c));
    }

    //==============================================================================
    // A line of text that changes by rising away into a blur while the new words rise in and sharpen, like the
    // timer on iOS. paint() takes the function that draws the words normally, so each place keeps its own fonts.
    class TextSwap
    {
    public:
        using Draw = std::function<void (juce::Graphics&, const juce::String&, juce::Rectangle<float>)>;

        explicit TextSwap (std::function<void()> repaintFunction)
            : repaintOwner (std::move (repaintFunction)),
              driver ([this] (float dt) { const bool moving = progress.step (dt, quick, 0.002f); repaintOwner(); if (! moving) clear(); return moving; })
        {}

        const juce::String& getText() const { return current; }

        void setText (const juce::String& text)
        {
            if (text == current)
                return;
            const bool animate = isOn() && primed;
            primed = true;
            if (animate)
            {
                // Mid-change, the old words are whatever was arriving.
                previous = current;
                progress.snap (0.0f);
                progress.target = 1.0f;
                previousImages = {};
                currentImages = {};
                driver.start();
            }
            current = text;
            repaintOwner();
        }

        void paint (juce::Graphics& g, juce::Rectangle<float> area, const Draw& draw)
        {
            if (! progress.isMoving() || area.isEmpty())
            {
                draw (g, current, area);
                return;
            }
            const float scale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
            render (previousImages, previous, area, scale, draw);
            render (currentImages, current, area, scale, draw);

            const float t = progress.value, c = juce::jlimit (0.0f, 1.0f, t);
            const float rise = area.getHeight() * 0.55f;
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (area.expanded (2.0f, 1.0f).getSmallestIntegerContainer());
            drawBlurred (g, previousImages.sharp, previousImages.soft, area.translated (0.0f, -rise * t), 1.0f - c, c);
            drawBlurred (g, currentImages.sharp, currentImages.soft, area.translated (0.0f, rise * (1.0f - t)), c, 1.0f - c);
        }

    private:
        struct Images { juce::Image sharp, soft; juce::Rectangle<float> area; float scale = 0.0f; };

        static void render (Images& images, const juce::String& text, juce::Rectangle<float> area, float scale, const Draw& draw)
        {
            if (images.sharp.isValid() && images.area == area && images.scale == scale)
                return;
            images.area = area;
            images.scale = scale;
            images.sharp = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (area.getWidth() * scale)),
                                        juce::jmax (1, juce::roundToInt (area.getHeight() * scale)), true, juce::SoftwareImageType());
            {
                juce::Graphics g (images.sharp);
                g.addTransform (juce::AffineTransform::scale (scale));
                draw (g, text, area.withPosition (0.0f, 0.0f));
            }
            images.soft = softened (images.sharp, 3, 2);
        }

        void clear()
        {
            previous = {};
            previousImages = {};
            currentImages = {};
        }

        std::function<void()> repaintOwner;
        juce::String current, previous;
        bool primed = false; // the first text appears without a change
        Spring progress;
        Images previousImages, currentImages;
        Driver driver;
    };

    //==============================================================================
    // Several values that glide to new ones (the envelope's shape, the filter's curve): call setTargets whenever
    // the real values may have changed, and read the gliding ones back with operator[].
    template <size_t N>
    class Glide
    {
    public:
        explicit Glide (std::function<void()> repaintFunction, Tuning tuningToUse = glide)
            : repaintOwner (std::move (repaintFunction)), tuning (tuningToUse),
              driver ([this] (float dt)
              {
                  bool moving = false;
                  for (auto& s : springs)
                      moving = s.step (dt, tuning, 0.0005f) || moving;
                  repaintOwner();
                  return moving;
              })
        {}

        // Returns true if anything changed.
        bool setTargets (const std::array<float, N>& targets)
        {
            bool changed = false;
            for (size_t i = 0; i < N; ++i)
            {
                if (springs[i].target == targets[i] && primed)
                    continue;
                changed = true;
                if (! primed || ! isOn())
                    springs[i].snap (targets[i]);
                else
                    springs[i].target = targets[i];
            }
            primed = true;
            if (changed)
            {
                if (isOn())
                    driver.start();
                repaintOwner();
            }
            return changed;
        }

        float operator[] (size_t i) const { return springs[i].value; }

    private:
        std::function<void()> repaintOwner;
        Tuning tuning;
        std::array<Spring, N> springs {};
        bool primed = false;
        Driver driver;
    };

    //==============================================================================
    // Knobs and sliders glide to their new place when something other than your mouse moves them (a new sound, a
    // preset, the die), and the number under the knob counts along. While you drag one, it follows you exactly.
    // The look and feel draws the gliding position from the slider's "motionShown" property.
    class SliderGlide : private juce::Slider::Listener
    {
    public:
        SliderGlide() : driver ([this] (float dt) { return tick (dt); }) {}
        ~SliderGlide() override
        {
            for (auto& [slider, state] : sliders)
                if (state.safe != nullptr)
                    slider->removeListener (this);
        }

        // Finds every slider inside `root` (call it once the pages are built).
        void attachTo (juce::Component& root)
        {
            if (auto* slider = dynamic_cast<juce::Slider*> (&root))
                if (sliders.find (slider) == sliders.end())
                {
                    slider->addListener (this);
                    auto& state = sliders[slider];
                    state.safe = slider;
                    state.known = proportion (*slider);
                }
            for (auto* child : root.getChildren())
                attachTo (*child);
        }

        static float proportion (juce::Slider& s) { return (float) s.valueToProportionOfLength (s.getValue()); }

        // What the look and feel and the knob's number show: the gliding place, or the real one.
        static float shownProportion (const juce::Slider& s, float real)
        {
            const auto* v = s.getProperties().getVarPointer ("motionShown");
            return v != nullptr ? juce::jlimit (0.0f, 1.0f, (float) (double) *v) : real;
        }
        static double shownValue (juce::Slider& s)
        {
            const auto* v = s.getProperties().getVarPointer ("motionShown");
            return v != nullptr ? s.proportionOfLengthToValue (juce::jlimit (0.0, 1.0, (double) *v)) : s.getValue();
        }

    private:
        struct State
        {
            juce::Component::SafePointer<juce::Slider> safe;
            float known = 0.0f;
            Spring spring;
            bool moving = false;
        };

        void sliderValueChanged (juce::Slider* slider) override
        {
            auto found = sliders.find (slider);
            if (found == sliders.end())
                return;
            auto& state = found->second;
            const float target = proportion (*slider);
            const float from = state.moving ? state.spring.value : state.known;
            state.known = target;

            // Your own drags (and the keyboard) move it at once; so does everything with Animations off.
            if (! isOn() || slider->isMouseButtonDown() || slider->getThumbBeingDragged() >= 0 || std::abs (target - from) < 0.004f)
            {
                finish (*slider, state);
                return;
            }
            if (! state.moving)
            {
                state.spring.snap (from);
                state.moving = true;
            }
            state.spring.target = target;
            slider->getProperties().set ("motionShown", (double) state.spring.value);
            driver.start();
        }

        void finish (juce::Slider& slider, State& state)
        {
            if (state.moving || slider.getProperties().contains ("motionShown"))
            {
                state.moving = false;
                slider.getProperties().remove ("motionShown");
                repaintSlider (slider);
            }
        }

        static void repaintSlider (juce::Slider& slider)
        {
            // A knob's number is drawn by the knob around it, so that repaints too.
            if (auto* parent = slider.getParentComponent(); parent != nullptr && parent->getWidth() < 260 && parent->getHeight() < 260)
                parent->repaint();
            else
                slider.repaint();
        }

        bool tick (float dt)
        {
            bool any = false;
            for (auto& [slider, state] : sliders)
            {
                if (! state.moving || state.safe == nullptr)
                    continue;
                if (state.spring.step (dt, glide, 0.0008f))
                {
                    slider->getProperties().set ("motionShown", (double) state.spring.value);
                    repaintSlider (*slider);
                    any = true;
                }
                else
                    finish (*slider, state);
            }
            return any;
        }

        std::map<juce::Slider*, State> sliders;
        Driver driver;
    };

    //==============================================================================
    // Press feedback for every button and knob: a button squishes in while held and springs back when you let go;
    // a knob grows a touch while you turn it. Done by scaling the control itself, so it works for every kind.
    class Presses : public juce::MouseListener
    {
    public:
        Presses() : driver ([this] (float dt) { return tick (dt); }) {}

        void mouseDown (const juce::MouseEvent& e) override { press (e.eventComponent, true); }
        void mouseUp (const juce::MouseEvent& e) override   { press (e.eventComponent, false); }

    private:
        struct State { juce::Component::SafePointer<juce::Component> safe; Spring spring; };

        static juce::Component* pressable (juce::Component* c, float& pressedScale)
        {
            for (int depth = 0; c != nullptr && depth < 3; ++depth, c = c->getParentComponent())
            {
                if (auto* b = dynamic_cast<juce::Button*> (c))
                {
                    if (! b->isEnabled())
                        return nullptr;
                    // Wide buttons squish less, so their edges don't move far.
                    pressedScale = b->getWidth() > 150 ? 0.96f : 0.9f;
                    return c;
                }
                if (auto* s = dynamic_cast<juce::Slider*> (c))
                {
                    const auto style = s->getSliderStyle();
                    if (style == juce::Slider::Rotary || style == juce::Slider::RotaryHorizontalDrag || style == juce::Slider::RotaryVerticalDrag
                        || style == juce::Slider::RotaryHorizontalVerticalDrag)
                    {
                        pressedScale = 1.08f;
                        return c;
                    }
                    return nullptr; // a slider's handle stays under your finger
                }
            }
            return nullptr;
        }

        void press (juce::Component* origin, bool down)
        {
            if (! isOn())
                return;
            float pressedScale = 1.0f;
            auto* c = pressable (origin, pressedScale);
            if (c == nullptr)
                return;
            auto& state = states[c];
            if (state.safe == nullptr)
            {
                state.safe = c;
                state.spring.snap (1.0f);
            }
            state.spring.target = down ? pressedScale : 1.0f;
            driver.start();
        }

        bool tick (float dt)
        {
            bool any = false;
            for (auto it = states.begin(); it != states.end();)
            {
                auto& state = it->second;
                if (state.safe == nullptr)
                {
                    it = states.erase (it);
                    continue;
                }
                const bool moving = state.spring.step (dt, squish, 0.0005f);
                const auto b = state.safe->getBounds().toFloat();
                const float s = state.spring.value;
                state.safe->setTransform (s == 1.0f ? juce::AffineTransform()
                                                    : juce::AffineTransform::scale (s, s, b.getCentreX(), b.getCentreY()));
                if (! moving && state.spring.target == 1.0f)
                {
                    it = states.erase (it);
                    continue;
                }
                any = any || moving;
                ++it;
            }
            return any;
        }

        std::map<juce::Component*, State> states;
        Driver driver;
    };

    //==============================================================================
    // The highlight under the chosen tab: slides to the new tab with its front edge leading and its back edge
    // catching up, so it stretches as it goes. The tabs draw their text from how much of them it covers
    // (the "motionCover" property), so the words change color as it passes.
    class Highlight : public juce::Component
    {
    public:
        Highlight() : driver ([this] (float dt) { return tick (dt); })
        {
            setInterceptsMouseClicks (false, false);
        }

        std::function<juce::Colour()> colour;

        void setButtons (std::vector<juce::Button*> newButtons)
        {
            buttons = std::move (newButtons);
            for (auto* b : buttons)
                b->getProperties().set ("motionHighlight", true);
        }

        // Moves to the chosen button (in the parent's coordinates).
        void moveTo (juce::Button* chosen, bool animate)
        {
            target = chosen;
            if (chosen == nullptr)
                return;
            const auto r = chosen->getBounds().toFloat();
            animate = animate && canAnimate (*this) && left.target != right.target;
            if (! animate)
            {
                left.snap (r.getX());
                right.snap (r.getRight());
                update();
                return;
            }
            movingRight = r.getX() > left.value;
            left.target = r.getX();
            right.target = r.getRight();
            driver.start();
        }

        // After the buttons move (resized), jump to the chosen one.
        void refresh() { moveTo (target, false); }

        void paint (juce::Graphics& g) override
        {
            if (right.value <= left.value || target == nullptr)
                return;
            const auto r = target->getBounds().toFloat();
            const auto pill = juce::Rectangle<float> (left.value, r.getY(), right.value - left.value, r.getHeight())
                                  .translated ((float) -getX(), (float) -getY()).reduced (0.5f);
            g.setColour (colour ? colour() : juce::Colours::white);
            g.fillPath (squirclePath (pill, 6.0f));
        }

        std::function<juce::Path (juce::Rectangle<float>, float)> squirclePath = [] (juce::Rectangle<float> r, float radius)
        {
            juce::Path p;
            p.addRoundedRectangle (r, radius);
            return p;
        };

    private:
        bool tick (float dt)
        {
            // The edge in front leads; the one behind follows a little later.
            const bool a = left.step (dt, movingRight ? trailing : leading, 0.05f);
            const bool b = right.step (dt, movingRight ? leading : trailing, 0.05f);
            update();
            return a || b;
        }

        void update()
        {
            for (auto* b : buttons)
            {
                const auto r = b->getBounds().toFloat();
                const float overlap = juce::jmax (0.0f, juce::jmin (right.value, r.getRight()) - juce::jmax (left.value, r.getX()));
                const float cover = r.getWidth() > 0.0f ? juce::jlimit (0.0f, 1.0f, overlap / r.getWidth()) : 0.0f;
                const auto* old = b->getProperties().getVarPointer ("motionCover");
                if (old == nullptr || std::abs ((float) (double) *old - cover) > 0.001f || cover > 0.0f)
                {
                    b->getProperties().set ("motionCover", (double) cover);
                    // Where the highlight is, across the button (its own x), so its outline isn't drawn over it.
                    b->getProperties().set ("motionPillFrom", (double) (left.value - r.getX()));
                    b->getProperties().set ("motionPillTo", (double) (right.value - r.getX()));
                    b->repaint();
                }
            }
            repaint();
        }

        std::vector<juce::Button*> buttons;
        juce::Button* target = nullptr;
        Spring left, right;
        bool movingRight = true;
        Driver driver;
    };

    //==============================================================================
    // Switching pages: the old page slides away and blurs out while the new one slides in from the other side,
    // sharpening as it settles. Works from two pictures, taken just before and just after the switch, so the
    // pages themselves don't need to know about it.
    class Transition : public juce::Component
    {
    public:
        Transition() : driver ([this] (float dt) { return tick (dt); })
        {
            setInterceptsMouseClicks (false, false);
            setOpaque (true);
        }

        std::function<juce::Colour()> background;

        // Runs `doSwitch`, animating `area` of `owner` (this component's parent) from how it looks now to how it
        // looks after. direction: 1 when the new page is to the right of the old one, -1 to the left.
        void run (juce::Component& owner, juce::Rectangle<int> area, int direction, const std::function<void()>& doSwitch)
        {
            if (! canAnimate (owner) || area.isEmpty())
            {
                setVisible (false);
                doSwitch();
                return;
            }
            const float scale = pixelScale (owner);
            // The picture before includes this overlay if a switch is already under way, so it carries on smoothly.
            auto before = owner.createComponentSnapshot (area, true, scale);
            doSwitch();
            setVisible (false);
            auto after = owner.createComponentSnapshot (area, true, scale);

            from = before;
            to = after;
            fromSoft = softened (from);
            toSoft = softened (to);
            dir = (float) (direction >= 0 ? 1 : -1);
            setBounds (area);
            progress.snap (0.0f);
            progress.target = 1.0f;
            setVisible (true);
            toFront (false);
            driver.start();
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (background ? background() : juce::Colours::black);
            const auto bounds = getLocalBounds().toFloat();
            const float t = progress.value, c = juce::jlimit (0.0f, 1.0f, t);
            const float distance = juce::jmin (90.0f, bounds.getWidth() * 0.1f) * dir;
            drawBlurred (g, from, fromSoft, bounds.translated (-distance * t, 0.0f), 1.0f - c, juce::jmin (1.0f, c * 1.4f));
            drawBlurred (g, to, toSoft, bounds.translated (distance * (1.0f - t), 0.0f), c, juce::jmax (0.0f, 1.0f - c * 1.5f));
        }

    private:
        bool tick (float dt)
        {
            const bool moving = progress.step (dt, slide, 0.002f);
            if (! moving)
            {
                setVisible (false);
                from = to = fromSoft = toSoft = {};
                return false;
            }
            repaint();
            return true;
        }

        juce::Image from, to, fromSoft, toSoft;
        float dir = 1.0f;
        Spring progress;
        Driver driver;
    };

    //==============================================================================
    // Fades a window in (the popup menus), quickly. Deletes itself when done or when the window goes away.
    inline void fadeIn (juce::Component& window, double seconds = 0.12)
    {
        if (! isOn())
            return;
        struct Fader : private juce::Timer
        {
            Fader (juce::Component& c, double length) : target (&c), start (now()), duration (length)
            {
                c.setAlpha (0.0f);
                startTimerHz (60);
            }
            void timerCallback() override
            {
                const float t = (float) juce::jlimit (0.0, 1.0, (now() - start) / duration);
                if (target == nullptr || t >= 1.0f)
                {
                    if (target != nullptr)
                        target->setAlpha (1.0f);
                    stopTimer();
                    delete this;
                    return;
                }
                target->setAlpha (1.0f - (1.0f - t) * (1.0f - t)); // eases out
            }
            juce::Component::SafePointer<juce::Component> target;
            double start, duration;
        };
        new Fader (window, seconds);
    }
}
