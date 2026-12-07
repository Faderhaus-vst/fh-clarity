#pragma once

// FH Clarity im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt "FH Clarity",
// mockups/quelle/Clarity.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   links   Spektrum (0..620): Eingang graue Linie/Fläche, Ausgang Akzentlinie, dazwischen Akzentfläche (was Clarity
//           hinzufügt); Wirkbereich mit zwei Chips (waagerecht ziehen), außerhalb abgedunkelt. Delta: nur die Fläche.
//   rechts  Panel (620..960): Hauptregler Amount als Iris (Lamellen, Kern wächst mit Amount), Max Boost und Focus als
//           Drehregler, Schienen Speed, Tone, Region Low, Region High
//   Fuß     Output, Level Match, Delta

#include "FhPro.h"
#include "ClarityDsp.h"
#include <array>

namespace clarityui
{
    namespace pro = pb::pro;

    //==============================================================================
    /** Spektrum mit Wirkbereich (links, 620 x 520). */
    class Spectrum : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        static constexpr int bands = ClarityDsp::numBands;
        static constexpr float W = 620.0f, HB = 480.0f;

        Spectrum (juce::AudioProcessorValueTreeState& p, ClarityDsp::Meter& m)
            : meter (m), lo (p, "lo"), hi (p, "hi"), delta (p, "delta")
        {
            in.fill (-120.0f);
            out.fill (-120.0f);
            pull (true);
        }

        static float X (float hz)    { return std::log (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f) * W; }
        static float F (float x)     { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, x / W)); }
        static float Y (float db)    { return 30.0f + (-db / 66.0f) * (HB - 40.0f); }

        /** Pegel aus dem DSP holen und glätten (schneller Anstieg, langsamer Abfall). Ohne neue Rahmen: ausblenden. */
        void pull (bool immediate)
        {
            const unsigned frames = meter.frames.load();
            const bool fresh = frames != lastFrames;
            lastFrames = frames;
            for (int b = 0; b < bands; ++b)
            {
                const auto follow = [&] (float& shown, float v)
                {
                    if (! fresh && ! immediate)
                        v = juce::jmax (-130.0f, shown - 3.0f);
                    shown = immediate ? v : shown + (v - shown) * (v > shown ? 0.8f : 0.25f);
                };
                follow (in[(size_t) b], meter.input[(size_t) b].load());
                follow (out[(size_t) b], meter.output[(size_t) b].load());
            }
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const bool dl = delta.value01() > 0.5f;

            //--- Raster ----------------------------------------------------------------
            const std::pair<float, const char*> freqs[] = { { 50.0f, "50" }, { 100.0f, "100" }, { 200.0f, "200" }, { 500.0f, "500" },
                                                            { 1000.0f, "1k" }, { 2000.0f, "2k" }, { 5000.0f, "5k" }, { 10000.0f, "10k" } };
            const auto lf = pro::font (10.0f, pro::Weight::semiBold, 0.0f, true);
            for (auto& [fr, l] : freqs)
            {
                const float x = X (fr);
                g.setColour (fr == 100.0f || fr == 1000.0f || fr == 10000.0f ? T.grid2 : T.grid);
                g.fillRect (juce::Rectangle<float> (x - 0.5f, 0.0f, 1.0f, HB));
                pro::drawText (g, l, { x + 4.0f, HB + 6.0f, 40.0f, pro::lineHeight (10.0f) }, lf, T.faint, juce::Justification::centredLeft);
            }
            for (float d : { -12.0f, -24.0f, -36.0f, -48.0f, -60.0f })
            {
                g.setColour (T.grid);
                g.fillRect (juce::Rectangle<float> (0.0f, Y (d) - 0.5f, W, 1.0f));
                pro::drawText (g, pro::fmt::realMinus (juce::String ((int) d)), { W - 48.0f, Y (d) - 14.0f, 40.0f, pro::lineHeight (10.0f) },
                               lf, T.faint, juce::Justification::centredRight);
            }

            //--- Kurven: Bandmitten (ERB) als glatte Linie --------------------------------
            std::vector<juce::Point<float>> inP, outP;
            inP.reserve (bands + 2);
            outP.reserve (bands + 2);
            const auto add = [&] (float x, float i, float o)
            {
                inP.push_back ({ x, Y (i) });
                outP.push_back ({ x, Y (juce::jmax (i, o)) });
            };
            add (0.0f, in[0], out[0]);
            for (int b = 0; b < bands; ++b)
                add (X (ClarityDsp::bandCentreHz (b)), in[(size_t) b], out[(size_t) b]);
            add (W, in[(size_t) bands - 1], out[(size_t) bands - 1]);

            const auto inD = smooth (inP), outD = smooth (outP);

            {
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (juce::Rectangle<int> (0, 0, (int) W, (int) HB));

                if (! dl)
                {
                    auto area = inD;
                    area.lineTo (W, HB);
                    area.lineTo (0.0f, HB);
                    area.closeSubPath();
                    g.setColour (look.dark ? juce::Colour (154, 163, 174).withAlpha (0.10f) : juce::Colour (90, 98, 110).withAlpha (0.08f));
                    g.fillPath (area);
                    g.setColour (look.dark ? juce::Colour (200, 206, 214).withAlpha (0.45f) : juce::Colour (60, 66, 74).withAlpha (0.40f));
                    g.strokePath (inD, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }

                // Fläche zwischen Ein und Aus (Ausgang vorwärts, Eingang rückwärts)
                std::vector<juce::Point<float>> rev (inP.rbegin(), inP.rend());
                auto gain = smooth (outP);
                appendSmooth (gain, rev);
                gain.closeSubPath();
                g.setColour (acc.withAlpha (dl ? 0.65f : (look.dark ? 0.45f : 0.34f)));
                g.fillPath (gain);

                if (! dl)
                {
                    g.setColour (acc.withAlpha (look.dark ? 0.14f : 0.10f));
                    g.strokePath (outD, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    g.setColour (look.dark ? pro::mix (juce::Colours::white, acc, 0.55f) : acc);
                    g.strokePath (outD, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
            }

            //--- Wirkbereich -------------------------------------------------------------
            const float xl = X (juce::jmin (lo.plain(), hi.plain())), xh = X (juce::jmax (lo.plain(), hi.plain()));
            g.setColour (look.dark ? juce::Colours::black.withAlpha (0.38f) : juce::Colours::white.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (0.0f, 0.0f, xl, HB));
            g.fillRect (juce::Rectangle<float> (xh, 0.0f, W - xh, HB));
            g.setColour (acc);
            g.fillRect (juce::Rectangle<float> (X (lo.plain()) - 0.75f, 0.0f, 1.5f, HB));
            g.fillRect (juce::Rectangle<float> (X (hi.plain()) - 0.75f, 0.0f, 1.5f, HB));

            for (auto* r : { &lo, &hi })
            {
                const auto b = handle (*r);
                juce::Path p;
                p.addRoundedRectangle (b.reduced (0.5f), b.getHeight() * 0.5f);
                juce::DropShadow (look.A (hot == r || dragging == r ? 0.45f : 0.25f), 10, {}).drawForPath (g, p);
                g.setColour (look.dark ? juce::Colour (0xff16181b) : juce::Colours::white);
                g.fillPath (p);
                g.setColour (acc);
                g.strokePath (p, juce::PathStrokeType (hot == r || dragging == r ? 1.5f : 1.0f));
                pro::drawText (g, r->text(), b, chipFont(), T.text);
            }

            //--- Legende und Hinweis -----------------------------------------------------
            const auto legF = pro::font (11.0f, pro::Weight::bold, 0.06f);
            const float ly = 12.0f, lh = pro::lineHeight (11.0f);
            float x = 14.0f;
            const auto legend = [&] (juce::Colour c, const juce::String& text)
            {
                g.setColour (c);
                g.fillRoundedRectangle ({ x, ly + lh * 0.5f - 1.5f, 14.0f, 3.0f }, 1.5f);
                x += 14.0f + 6.0f;
                const float tw = pro::textWidth (legF, text);
                pro::drawText (g, text, { x, ly, tw + 1.0f, lh }, legF, T.muted, juce::Justification::centredLeft);
                x += tw + 6.0f + 8.0f;
            };
            legend (look.dark ? juce::Colour (200, 206, 214).withAlpha (0.5f) : juce::Colour (60, 66, 74).withAlpha (0.45f), pb::tr ("label.input"));
            legend (acc, pb::tr ("label.output"));

            pro::drawChip (g, { 250.0f, 12.0f }, pb::tr (dl ? "label.deltaHint" : "label.regionHint"), look, pro::ChipStyle::plain);
        }

        //--- Maus: Wirkbereich waagerecht ziehen (Chip oder Linie) -------------------------
        void mouseMove (const juce::MouseEvent& e) override
        {
            auto* h = handleAt (e.position);
            if (h != hot)
            {
                hot = h;
                setMouseCursor (h != nullptr ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
                repaint();
            }
        }

        void mouseExit (const juce::MouseEvent&) override   { hot = nullptr; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = handleAt (e.position);
            if (dragging != nullptr)
            {
                startX = X (dragging->plain());
                dragging->begin();
            }
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging == nullptr)
                return;
            const float fine = e.mods.isShiftDown() ? pro::interact::fineFactor : 1.0f;
            dragging->setPlain (F (startX + (float) e.getDistanceFromDragStartX() * fine));
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging != nullptr)
                dragging->end();
            dragging = nullptr;
            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (auto* h = handleAt (e.position))
                h->reset();
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            return handleAt (p) != nullptr ? pb::tr ("tip.region") : pb::tr ("tip.display");
        }

    private:
        static juce::Font chipFont()   { return pro::font (11.5f, pro::Weight::bold, 0.0f, true); }

        /** Chip eines Bereichsgriffs: 22 hoch, mittig auf der Linie bei y = 42. */
        juce::Rectangle<float> handle (const pro::ParamRef& r) const
        {
            const float w = std::ceil (pro::textWidth (chipFont(), r.text()) + 22.0f);
            const float x = juce::jlimit (40.0f, W - 44.0f, X (r.plain()));
            return { x - w * 0.5f, 31.0f, w, 22.0f };
        }

        pro::ParamRef* handleAt (juce::Point<float> p)
        {
            for (auto* r : { &hi, &lo })
                if (handle (*r).expanded (2.0f).contains (p))
                    return r;
            if (p.y < HB)
                for (auto* r : { &hi, &lo })
                    if (std::abs (p.x - X (r->plain())) < 5.0f)
                        return r;
            return nullptr;
        }

        /** Catmull-Rom wie sm() im Mockup. */
        static void appendSmooth (juce::Path& d, const std::vector<juce::Point<float>>& pts)
        {
            d.lineTo (pts[0]);
            for (size_t i = 0; i + 1 < pts.size(); ++i)
            {
                const auto p0 = pts[i > 0 ? i - 1 : 0], p1 = pts[i], p2 = pts[i + 1], p3 = pts[juce::jmin (pts.size() - 1, i + 2)];
                d.cubicTo (p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
            }
        }

        static juce::Path smooth (const std::vector<juce::Point<float>>& pts)
        {
            juce::Path d;
            d.startNewSubPath (pts[0]);
            for (size_t i = 0; i + 1 < pts.size(); ++i)
            {
                const auto p0 = pts[i > 0 ? i - 1 : 0], p1 = pts[i], p2 = pts[i + 1], p3 = pts[juce::jmin (pts.size() - 1, i + 2)];
                d.cubicTo (p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
            }
            return d;
        }

        ClarityDsp::Meter& meter;
        pro::ParamRef lo, hi, delta;
        std::array<float, bands> in {}, out {};
        unsigned lastFrames = 0;
        pro::ParamRef* hot = nullptr;
        pro::ParamRef* dragging = nullptr;
        float startX = 0.0f;
    };

    //==============================================================================
    /** Hauptregler Amount als Iris (220 x 220, darunter Name und Wert): Blende aus 7 Lamellen, der Kern in Akzent wird mit
        Amount größer und heller; außen Ring mit Strichskala. Senkrecht ziehen (220 px = voller Weg). */
    class Iris : public pro::Control
    {
    public:
        Iris (juce::AudioProcessorValueTreeState& p, const juce::String& id) : pro::Control (p, id)
        {
            setDragAxis (Axis::vertical, 220.0f);
        }

        juce::Point<int> preferredSize() const override
        {
            return { 260, (int) std::ceil (220.0f + 2.0f + pro::lineHeight (12.0f) + 30.0f) };
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const bool dark = look.dark;
            const auto acc = look.acc();
            const float a = juce::jlimit (0.0f, 1.0f, ref().value01());
            const float ox = ((float) getWidth() - 220.0f) * 0.5f;
            const juce::Point<float> c (ox + 110.0f, 110.0f);
            constexpr float R = 84.0f, RR = 100.0f;
            constexpr int N = 7;
            const float r = R * (0.16f + 0.64f * a), rot = -0.4f + a * 1.1f;
            const auto pt = [&] (float rad, float an) { return c + juce::Point<float> (rad * std::cos (an), rad * std::sin (an)); };

            // Schein
            {
                const float haloOp = (dark ? 0.30f : 0.22f) * (0.4f + a);
                juce::ColourGradient halo (acc.withAlpha (haloOp), c, acc.withAlpha (0.0f), c.translated (118.0f, 0.0f), true);
                halo.addColour (0.5, acc.withAlpha (haloOp));
                g.setGradientFill (halo);
                g.fillEllipse (juce::Rectangle<float> (236.0f, 236.0f).withCentre (c));
            }

            // Strichskala, Spur, Wertebogen
            constexpr float a0 = juce::MathConstants<float>::pi * 0.75f, sweep = juce::MathConstants<float>::pi * 1.5f;
            for (int i = 0; i <= 20; ++i)
            {
                const float an = a0 + sweep * (float) i / 20.0f, r2 = i % 5 == 0 ? 114.0f : 110.0f;
                juce::Path t;
                t.startNewSubPath (pt (107.0f, an));
                t.lineTo (pt (r2, an));
                g.setColour ((float) i / 20.0f <= a + 0.001f ? acc : T.faint);
                g.strokePath (t, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            const float av = a0 + sweep * juce::jmax (0.001f, a);
            const auto ring = [&] (float to)
            {
                juce::Path p;
                const int n = 96;
                for (int i = 0; i <= n; ++i)
                {
                    const auto q = pt (RR, a0 + (to - a0) * (float) i / (float) n);
                    if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
                }
                return p;
            };
            const juce::PathStrokeType::EndCapStyle round = juce::PathStrokeType::rounded;
            g.setColour (T.track);
            g.strokePath (ring (a0 + sweep), juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, round));
            const auto val = ring (av);
            g.setColour (acc.withAlpha (isDragging() ? 0.38f : 0.22f));
            g.strokePath (val, juce::PathStrokeType (10.0f, juce::PathStrokeType::curved, round));
            g.setColour (acc);
            g.strokePath (val, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, round));

            // Fassung
            const auto disk = juce::Rectangle<float> (2.0f * R, 2.0f * R).withCentre (c);
            g.setColour (dark ? juce::Colour (0xff0b0c0e) : juce::Colour (0xff8e939b));
            g.fillEllipse (disk);
            g.setColour (dark ? juce::Colours::white.withAlpha (0.08f) : juce::Colours::black.withAlpha (0.15f));
            g.drawEllipse (disk.reduced (0.5f), 1.0f);

            // Öffnung (Kern) und Lamellen
            std::array<juce::Point<float>, N> V;
            for (int i = 0; i < N; ++i)
                V[(size_t) i] = pt (r, rot + (float) i * juce::MathConstants<float>::twoPi / (float) N);
            juce::Path poly;
            poly.startNewSubPath (V[0]);
            for (int i = 1; i < N; ++i)
                poly.lineTo (V[(size_t) i]);
            poly.closeSubPath();

            {
                const auto bb = poly.getBounds();
                const float rad = juce::jmax (bb.getWidth(), bb.getHeight()) * 0.5f;
                juce::ColourGradient open (pro::mix (acc, juce::Colours::white, 0.7f), bb.getCentre(),
                                           pro::mix (acc, juce::Colours::black, dark ? 0.35f : 0.15f), bb.getCentre().translated (rad, 0.0f), true);
                open.addColour (0.55, acc);
                g.setGradientFill (open);
                g.fillPath (poly);
            }

            juce::Path blades;
            blades.addEllipse (disk);
            blades.addPath (poly);
            blades.setUsingNonZeroWinding (false);
            {
                const float br = 0.8f * 2.0f * R;
                const juce::Point<float> gc (disk.getX() + 0.4f * disk.getWidth(), disk.getY() + 0.3f * disk.getHeight());
                g.setGradientFill (juce::ColourGradient (dark ? juce::Colour (0xff4a4f57) : juce::Colour (0xffd9dce1), gc,
                                                         dark ? juce::Colour (0xff1c1e22) : juce::Colour (0xffa9aeb6), gc.translated (br, 0.0f), true));
                g.fillPath (blades);
            }

            juce::Path lines, shine;
            for (int i = 0; i < N; ++i)
            {
                const auto p = V[(size_t) i], q = V[(size_t) ((i + 1) % N)];
                auto d = p - q;
                d /= std::hypot (d.x, d.y);
                const auto pc = p - c;
                const float pd = pc.x * d.x + pc.y * d.y;
                const float tt = -pd + std::sqrt (pd * pd - (pc.x * pc.x + pc.y * pc.y - R * R));
                const auto e = p + d * tt;
                lines.startNewSubPath (p);
                lines.lineTo (e);
                const juce::Point<float> o (-d.y * 2.2f, d.x * 2.2f);
                shine.startNewSubPath (p + o + d * 6.0f);
                shine.lineTo (e + o - d * 4.0f);
            }
            g.setColour (dark ? juce::Colours::black.withAlpha (0.65f) : juce::Colour (40, 44, 50).withAlpha (0.45f));
            g.strokePath (lines, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, round));
            g.setColour (dark ? juce::Colours::white.withAlpha (0.10f) : juce::Colours::white.withAlpha (0.7f));
            g.strokePath (shine, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, round));
            g.setColour (pro::mix (acc, juce::Colours::white, 0.4f));
            g.strokePath (poly, juce::PathStrokeType (1.2f, juce::PathStrokeType::mitered, round));

            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillEllipse (juce::Rectangle<float> (2.0f * juce::jmax (2.0f, r * 0.22f), 2.0f * juce::jmax (1.2f, r * 0.12f))
                               .withCentre (c - juce::Point<float> (r * 0.32f, r * 0.38f)));

            // Griffpunkt am Wertebogen
            const float dd = isHovered() || isDragging() ? 10.0f * pro::interact::hoverGrow : 10.0f;
            const auto dr = juce::Rectangle<float> (dd, dd).withCentre (pt (RR, av));
            g.setColour (juce::Colours::white);
            g.fillEllipse (dr);
            g.setColour (acc);
            g.drawEllipse (dr, 2.0f);

            // Name und Wert
            float y = 222.0f;
            const auto w = (float) getWidth();
            pro::drawText (g, pro::upper (caption()), { 0.0f, y, w, pro::lineHeight (12.0f) }, pro::font (12.0f, pro::Weight::bold, 0.18f), T.text);
            y += pro::lineHeight (12.0f);
            pro::drawText (g, valueText(), { 0.0f, y, w, 30.0f }, pro::font (26.0f, pro::Weight::bold, 0.0f, true),
                           dark ? acc : pro::mix (acc, juce::Colours::black, 0.2f));
        }

    private:
        bool hitsHandle (juce::Point<float> p) const override
        {
            return p.getDistanceFrom ({ (float) getWidth() * 0.5f, 110.0f }) < 118.0f;
        }
    };

    //==============================================================================
    /** Rechtes Panel: Hintergrund-Verlauf, Linie links, Trennlinie über den Schienen. */
    class PanelBack : public juce::Component
    {
    public:
        PanelBack()   { setInterceptsMouseClicks (false, false); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto b = getLocalBounds().toFloat();
            g.setGradientFill (look.dark ? juce::ColourGradient::vertical (juce::Colour (26, 28, 32).withAlpha (0.95f), 0.0f,
                                                                            juce::Colour (15, 17, 19).withAlpha (0.98f), b.getHeight())
                                         : juce::ColourGradient::vertical (juce::Colour (246, 247, 249).withAlpha (0.98f), 0.0f,
                                                                            juce::Colour (234, 236, 240).withAlpha (0.98f), b.getHeight()));
            g.fillRect (b);
            g.setColour (T.line);
            g.fillRect (0.0f, 0.0f, 1.0f, b.getHeight());
            g.fillRect ((b.getWidth() - 288.0f) * 0.5f, dividerY, 288.0f, 1.0f);
        }

        float dividerY = 400.0f;
    };

    //==============================================================================
    class Editor : public pro::Editor
    {
    public:
        Editor (pb::Processor& p, ClarityDsp::Meter& m)
            : pro::Editor (p, pro::accentFor ("Clarity")),
              spectrum (p.params, m), amount (p.params, "amount"),
              maxBoost (p.params, "maxBoost", 62), focus (p.params, "focus", 62),
              speed (p.params, "speed", 104, 100), tone (p.params, "tone", 104, 100),
              lo (p.params, "lo", 104, 100), hi (p.params, "hi", 104, 100)
        {
            auto& c = content();
            c.addAndMakeVisible (spectrum);
            c.addAndMakeVisible (panel);
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &amount, &maxBoost, &focus, &speed, &tone, &lo, &hi })
                c.addAndMakeVisible (comp);

            // Tone: Vorzeichen wie im Mockup ("+25 %", "−20 %", "0 %")
            tone.setFormatter ([] (float v)
            {
                const auto mag = pro::fmt::percent (std::abs (v));
                return std::abs (v) < 0.5f ? mag : (v > 0.0f ? "+" : pro::fmt::realMinus ("-")) + mag;
            });
            amount.setTooltipKey ("tip.amount");
            maxBoost.setTooltipKey ("tip.maxBoost");
            focus.setTooltipKey ("tip.focus");
            speed.setTooltipKey ("tip.speed");
            tone.setTooltipKey ("tip.tone");

            setFooterItems ({ { "output", {}, false }, { "levelMatch", {}, true }, { "delta", {}, true } });
            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            // Spektrum 620 breit, rechts Panel 340 (Mitte 790), Maße aus Clarity.dc.html
            spectrum.setBounds (0, 0, 620, contentH);
            panel.setBounds (620, 0, 340, contentH);
            panel.dividerY = 400.0f;

            constexpr int cx = 790;
            amount.setTopCentre (cx, 16);
            maxBoost.setTopCentre (cx - 51, 291);
            focus.setTopCentre (cx + 51, 291);
            int y = 408;
            for (auto* r : { &speed, &tone, &lo, &hi })
            {
                r->setTopCentre (cx, y);
                y += 26;
            }
        }

        void tick() override
        {
            spectrum.pull (false);
            spectrum.repaint();
        }

    private:
        Spectrum spectrum;
        PanelBack panel;
        Iris amount;
        pro::Knob maxBoost, focus;
        pro::Rail speed, tone, lo, hi;
    };
}
