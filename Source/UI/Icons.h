#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Motion.h"
#include "Theme.h"

// The die's roll: one full turn that overshoots and settles back, growing a little on the way, and landing on a
// new face. Also turns the gear an eighth of a turn when the settings open.
class Spinner
{
public:
    explicit Spinner (juce::Component& ownerToRepaint)
        : owner (ownerToRepaint),
          driver ([this] (float dt) { const bool moving = spring.step (dt, Motion::quick, 0.0008f); owner.repaint(); return moving; })
    {}

    void spin (bool newFace)
    {
        if (! Motion::isOn())
            return;
        if (newFace)
        {
            oldFace = shownFace();
            do face = juce::Random::getSystemRandom().nextInt ({ 1, 7 }); while (face == oldFace);
        }
        spring.snap (0.0f);
        spring.target = 1.0f;
        driver.start();
    }

    // How far round (0 to 1, a little past 1 at the bounce) and how big (1 at rest).
    float turn() const  { return spring.value; }
    float scale() const { return 1.0f + 0.22f * std::sin (juce::MathConstants<float>::pi * juce::jlimit (0.0f, 1.0f, spring.value)); }
    int shownFace() const { return spring.isMoving() && spring.value < 0.5f ? oldFace : face; }

    // Rotates and grows what's drawn after it, around `centre`, by `turns` of a full turn at the top of the spin.
    juce::AffineTransform transform (juce::Point<float> centre, float turns) const
    {
        return juce::AffineTransform::rotation (turn() * turns * juce::MathConstants<float>::twoPi, centre.x, centre.y)
                   .scaled (scale(), scale(), centre.x, centre.y);
    }

    // The pips of a die face (1 to 6) around `c`, `offset` from the middle.
    static void drawPips (juce::Graphics& g, juce::Point<float> c, float offset, float pip, int face)
    {
        static const std::vector<std::pair<int, int>> faces[] {
            {}, { { 0, 0 } }, { { -1, -1 }, { 1, 1 } }, { { -1, -1 }, { 0, 0 }, { 1, 1 } },
            { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } }, { { -1, -1 }, { 1, -1 }, { 0, 0 }, { -1, 1 }, { 1, 1 } },
            { { -1, -1 }, { -1, 0 }, { -1, 1 }, { 1, -1 }, { 1, 0 }, { 1, 1 } } };
        for (auto [dx, dy] : faces[juce::jlimit (1, 6, face)])
            g.fillEllipse (juce::Rectangle<float> (pip, pip).withCentre (c.translated ((float) dx * offset, (float) dy * offset)));
    }

private:
    juce::Component& owner;
    int face = 5, oldFace = 5; // the die shows five until its first roll
    Motion::Spring spring;
    Motion::Driver driver;
};

// LAPiZ's icons, all drawn the same way: one outline stroke in the text color, on a small square
// button with a rounded hairline border. Chevrons step through lists, the star marks a favorite
// (filled when on), the die makes a surprise sound, the gear opens the settings, the padlock keeps parts of a
// sound when you roll (closed when on), two overlapping rings mix two sounds and the box with an arrow shares one.
class IconButton : public juce::Button
{
public:
    enum class Icon { previous, next, star, die, gear, lock, mix, share };

    IconButton (const juce::String& name, Icon iconToDraw) : juce::Button (name), icon (iconToDraw)
    {
        setTitle (name); // what a screen reader says
    }

    // In the Sound color, border and icon, so it stands out (the die).
    void setAccent (bool on) { accent = on; repaint(); }

    void clicked() override
    {
        if (icon == Icon::die || icon == Icon::gear)
            spinner.spin (icon == Icon::die);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto& p = Theme::get();
        const auto r = getLocalBounds().toFloat().reduced (accent ? 0.75f : 0.5f);
        const float alpha = isEnabled() ? 1.0f : 0.35f;

        if (accent)
        {
            g.setColour (p.sound.withAlpha (highlighted || down ? 0.28f : 0.14f));
            Theme::fillSquircle (g, r, 6.0f);
        }
        else if ((highlighted || down) && isEnabled())
        {
            g.setColour (p.well);
            Theme::fillSquircle (g, r, 6.0f);
        }
        g.setColour (accent ? p.sound : p.edge);
        Theme::strokeSquircle (g, r, 6.0f, accent ? 1.5f : 1.0f);

        const auto c = r.getCentre();
        const float size = juce::jmin (r.getWidth(), r.getHeight()) * 0.3f; // half the icon's height
        const auto ink = (accent ? (highlighted || down ? p.sound.brighter (0.3f) : p.sound)
                                 : (highlighted || down ? p.ink : p.soft)).withMultipliedAlpha (alpha);
        const juce::PathStrokeType stroke (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (ink);

        switch (icon)
        {
            case Icon::previous:
            case Icon::next:
            {
                const float dir = icon == Icon::next ? 1.0f : -1.0f;
                juce::Path chevron;
                chevron.startNewSubPath (c.x - dir * size * 0.35f, c.y - size * 0.7f);
                chevron.lineTo (c.x + dir * size * 0.35f, c.y);
                chevron.lineTo (c.x - dir * size * 0.35f, c.y + size * 0.7f);
                g.strokePath (chevron, stroke);
                break;
            }

            case Icon::star:
            {
                juce::Path star;
                star.addStar (c, 5, size * 0.42f, size, 0.0f);
                if (getToggleState())
                {
                    g.setColour (p.ink.withMultipliedAlpha (alpha));
                    g.fillPath (star);
                }
                g.strokePath (star, stroke);
                break;
            }

            case Icon::die:
            {
                // A die, showing five until it's rolled.
                juce::Graphics::ScopedSaveState save (g);
                g.addTransform (spinner.transform (c, 1.0f));
                const auto face = juce::Rectangle<float> (size * 1.9f, size * 1.9f).withCentre (c);
                Theme::strokeSquircle (g, face, 3.0f, 1.5f);
                Spinner::drawPips (g, c, face.getWidth() * 0.26f, size * 0.3f, spinner.shownFace());
                break;
            }

            case Icon::lock:
            {
                // A padlock: the body, and the shackle over it, swung open when nothing is locked.
                const bool closed = getToggleState();
                const auto body = juce::Rectangle<float> (size * 1.5f, size * 1.15f).withCentre (c.translated (0.0f, size * 0.42f));
                if (closed)
                    g.fillRoundedRectangle (body, 2.0f);
                else
                    g.drawRoundedRectangle (body, 2.0f, 1.5f);
                const float shackleWidth = size * 0.95f, lift = closed ? 0.0f : size * 0.3f;
                const float left = c.x - shackleWidth * 0.5f, top = body.getY() - size * 0.95f - lift;
                juce::Path shackle;
                shackle.startNewSubPath (left, body.getY() - (closed ? 0.0f : lift));
                shackle.lineTo (left, top + shackleWidth * 0.5f);
                shackle.addCentredArc (c.x, top + shackleWidth * 0.5f, shackleWidth * 0.5f, shackleWidth * 0.5f, 0.0f,
                                       -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
                shackle.lineTo (left + shackleWidth, closed ? body.getY() : top + shackleWidth * 0.9f);
                g.strokePath (shackle, stroke);
                break;
            }

            case Icon::mix:
            {
                // Two rings overlapping: two sounds, and the new one where they meet.
                const float radius = size * 0.62f, apart = size * 0.42f;
                const auto left = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c.translated (-apart, 0.0f));
                const auto right = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c.translated (apart, 0.0f));
                g.drawEllipse (left, 1.5f);
                g.drawEllipse (right, 1.5f);
                juce::Path overlap, rightDisc;
                overlap.addEllipse (left);
                rightDisc.addEllipse (right);
                juce::Graphics::ScopedSaveState save (g);
                g.reduceClipRegion (rightDisc);
                g.setColour (ink.withMultipliedAlpha (0.45f));
                g.fillPath (overlap);
                break;
            }

            case Icon::share:
            {
                // A box open at the top, with an arrow rising out of it.
                juce::Path box;
                const float w = size * 0.8f, top = c.y - size * 0.15f, bottom = c.y + size * 0.95f;
                box.startNewSubPath (c.x - w * 0.45f, top);
                box.lineTo (c.x - w, top);
                box.lineTo (c.x - w, bottom);
                box.lineTo (c.x + w, bottom);
                box.lineTo (c.x + w, top);
                box.lineTo (c.x + w * 0.45f, top);
                g.strokePath (box, stroke);
                juce::Path arrow;
                arrow.startNewSubPath (c.x, c.y + size * 0.35f);
                arrow.lineTo (c.x, c.y - size * 1.05f);
                arrow.startNewSubPath (c.x - size * 0.4f, c.y - size * 0.65f);
                arrow.lineTo (c.x, c.y - size * 1.05f);
                arrow.lineTo (c.x + size * 0.4f, c.y - size * 0.65f);
                g.strokePath (arrow, stroke);
                break;
            }

            case Icon::gear:
            {
                // Eight teeth around a ring, drawn as one outline, with a hole in the middle.
                juce::Graphics::ScopedSaveState save (g);
                g.addTransform (spinner.transform (c, 0.125f));
                const float outer = size * 1.05f, inner = size * 0.78f;
                juce::Path gear;
                for (int i = 0; i < 8; ++i)
                {
                    const float mid = (float) i * juce::MathConstants<float>::twoPi / 8.0f;
                    const float base = 0.24f, top = 0.15f; // half-widths in radians
                    auto at = [&c] (float radius, float angle)
                    {
                        return juce::Point<float> (c.x + radius * std::sin (angle), c.y - radius * std::cos (angle));
                    };
                    const auto p0 = at (inner, mid - base), p1 = at (outer, mid - top), p2 = at (outer, mid + top), p3 = at (inner, mid + base);
                    if (i == 0) gear.startNewSubPath (p0); else gear.lineTo (p0);
                    gear.lineTo (p1); gear.lineTo (p2); gear.lineTo (p3);
                }
                gear.closeSubPath();
                g.strokePath (gear, stroke);
                g.drawEllipse (juce::Rectangle<float> (size * 0.7f, size * 0.7f).withCentre (c), 1.5f);
                break;
            }
        }
    }

private:
    Icon icon;
    bool accent = false;
    Spinner spinner { *this };
};
