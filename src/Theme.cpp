// Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
#include "Theme.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace theme
{
    juce::Font label (float height, bool bold)
    {
        // Livrée avec Windows 10 et 11. Sinon, la police habituelle prend sa place.
        static const auto name = juce::Font::findAllTypefaceNames().contains ("Bahnschrift") ? juce::String ("Bahnschrift") : juce::Font::getDefaultSansSerifFontName();
        return juce::Font (juce::FontOptions (name, height, bold ? juce::Font::bold : juce::Font::plain));
    }

    juce::String inCapitals (const juce::String& words)
    {
        // toUpperCase() ne connaît pas toujours les accents.
        return words.toUpperCase().replaceCharacters (U ("àâäéèêëîïôöùûüç"), U ("ÀÂÄÉÈÊËÎÏÔÖÙÛÜÇ"));
    }

    void drawEngraved (juce::Graphics& g, const juce::String& words, juce::Rectangle<int> area, juce::Justification where, float height)
    {
        g.setFont (label (height, true).withExtraKerningFactor (0.08f));
        const auto capitals = inCapitals (words);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawText (capitals, area.translated (0, 1), where);
        g.setColour (dimText);
        g.drawText (capitals, area, where);
    }

    void drawPanel (juce::Graphics& g, juce::Rectangle<int> area)
    {
        const auto r = area.toFloat();
        g.setGradientFill (juce::ColourGradient::vertical (panel.brighter (0.06f), r.getY(), panel.darker (0.12f), r.getBottom()));
        g.fillRect (area);
        g.setColour (juce::Colours::white.withAlpha (0.055f));
        g.fillRect (area.withHeight (1));
    }

    void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float corner)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (r.reduced (0.5f).translated (0.0f, 1.0f), corner, 1.0f);
        g.setColour (groove);
        g.fillRoundedRectangle (r.withTrimmedBottom (1.0f), corner);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r.withTrimmedBottom (1.0f).reduced (0.5f), corner, 1.0f);
    }

    void drawKey (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, bool highlighted, bool down, bool lit, float corner)
    {
        const auto face = r.reduced (1.0f).withTrimmedBottom (1.0f);

        // L'ombre sous la touche, puis sa façade, puis l'arête éclairée du haut.
        g.setColour (juce::Colours::black.withAlpha (0.55f * colour.getFloatAlpha()));
        g.fillRoundedRectangle (r.reduced (0.5f), corner + 0.5f);

        if (lit)
        {
            g.setColour (colour.withMultipliedAlpha (0.28f));
            g.drawRoundedRectangle (r.reduced (0.5f), corner + 0.5f, 1.6f);
        }

        const auto base = highlighted && ! down ? colour.brighter (lit ? 0.12f : 0.16f) : colour;
        const auto top = down ? base.darker (0.28f) : base.brighter (lit ? 0.14f : 0.13f), bottom = down ? base.darker (0.08f) : base.darker (lit ? 0.08f : 0.16f);
        g.setGradientFill (juce::ColourGradient::vertical (top, face.getY(), bottom, face.getBottom()));
        g.fillRoundedRectangle (face, corner);

        if (! down)
        {
            g.setColour (juce::Colours::white.withAlpha ((lit ? 0.35f : 0.13f) * colour.getFloatAlpha()));
            g.fillRect (face.getX() + corner, face.getY(), juce::jmax (0.0f, face.getWidth() - corner * 2.0f), 1.0f);
        }
    }

    void drawLed (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour colour, bool on)
    {
        const auto r = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c);

        if (on)
        {
            g.setGradientFill ({ colour.withAlpha (0.45f), c, colour.withAlpha (0.0f), c.translated (radius * 2.6f, 0.0f), true });
            g.fillEllipse (r.expanded (radius * 1.6f));
        }

        g.setColour (groove);
        g.fillEllipse (r.expanded (1.0f));
        g.setColour (on ? colour : colour.withMultipliedSaturation (0.6f).withMultipliedBrightness (0.28f));
        g.fillEllipse (r);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.12f));
        g.fillEllipse (r.reduced (radius * 0.55f).translated (-radius * 0.2f, -radius * 0.25f));
    }

    void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, float proportion, float peak, bool clipped, bool enabled)
    {
        drawWell (g, r, 1.5f);
        const auto inside = r.reduced (1.5f).withTrimmedBottom (1.0f);
        const auto num = juce::jmax (8, (int) (inside.getWidth() / 4.0f));
        const auto step = inside.getWidth() / (float) num;
        const auto lit = juce::roundToInt (proportion * (float) num), top = juce::roundToInt (peak * (float) num) - 1;

        for (int i = 0; i < num; ++i)
        {
            const auto db = juce::jmap ((float) i / (float) num, -60.0f, 0.0f);
            const auto colour = db >= -3.5f ? record : db >= -12.0f ? solo : good;
            const bool on = enabled && (i < lit || (i == top && top > 0) || (clipped && i >= num - 2));
            g.setColour (on ? colour : colour.withMultipliedSaturation (0.5f).withMultipliedBrightness (0.2f));
            g.fillRect (inside.getX() + (float) i * step, inside.getY(), step - 1.0f, inside.getHeight());
        }
    }

    void darkenTitleBar (juce::Component& window)
    {
       #if JUCE_WINDOWS
        if (auto peer = window.getPeer())
        {
            // Cette fonction existe depuis Windows 10 2004. Avant, la barre reste claire, rien de plus.
            using SetAttribute = HRESULT (WINAPI*) (HWND, DWORD, LPCVOID, DWORD);
            static juce::DynamicLibrary library ("dwmapi.dll");

            if (const auto set = (SetAttribute) library.getFunction ("DwmSetWindowAttribute"))
            {
                const BOOL dark = TRUE;
                set ((HWND) peer->getNativeHandle(), 20, &dark, sizeof (dark));
                const COLORREF bar = RGB (panel.getRed(), panel.getGreen(), panel.getBlue());
                set ((HWND) peer->getNativeHandle(), 35, &bar, sizeof (bar));       // Windows 11 seulement
                SetWindowPos ((HWND) peer->getNativeHandle(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            }
        }
       #else
        juce::ignoreUnused (window);
       #endif
    }
}

//==============================================================================
StudioLookAndFeel::StudioLookAndFeel()
{
    setDefaultSansSerifTypefaceName ("Segoe UI");

    setColour (juce::ResizableWindow::backgroundColourId, theme::panel);
    setColour (juce::DocumentWindow::textColourId, theme::text);
    setColour (juce::TextButton::buttonColourId, theme::raised);
    setColour (juce::TextButton::buttonOnColourId, theme::accent);
    setColour (juce::TextButton::textColourOffId, theme::text);
    setColour (juce::TextButton::textColourOnId, theme::background);
    setColour (juce::ComboBox::backgroundColourId, theme::groove);
    setColour (juce::ComboBox::outlineColourId, theme::line);
    setColour (juce::ComboBox::textColourId, theme::text);
    setColour (juce::ComboBox::arrowColourId, theme::accent);
    setColour (juce::PopupMenu::backgroundColourId, theme::panel);
    setColour (juce::PopupMenu::textColourId, theme::text);
    setColour (juce::PopupMenu::headerTextColourId, theme::dimText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::background);
    setColour (juce::Label::textColourId, theme::text);
    setColour (juce::Label::backgroundWhenEditingColourId, theme::groove);
    setColour (juce::Label::textWhenEditingColourId, theme::text);
    setColour (juce::Label::outlineWhenEditingColourId, theme::accent);
    setColour (juce::TextEditor::backgroundColourId, theme::groove);
    setColour (juce::TextEditor::textColourId, theme::text);
    setColour (juce::TextEditor::outlineColourId, theme::line);
    setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    setColour (juce::TextEditor::highlightColourId, theme::accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, theme::text);
    setColour (juce::CaretComponent::caretColourId, theme::accent);
    setColour (juce::Slider::trackColourId, theme::accent);
    setColour (juce::Slider::thumbColourId, theme::text);
    setColour (juce::Slider::textBoxOutlineColourId, theme::line);
    setColour (juce::Slider::textBoxTextColourId, theme::text);
    setColour (juce::Slider::textBoxBackgroundColourId, theme::groove);
    setColour (juce::ToggleButton::textColourId, theme::text);
    setColour (juce::ToggleButton::tickColourId, theme::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, theme::dimText);
    setColour (juce::ScrollBar::thumbColourId, theme::raised.brighter (0.25f));
    setColour (juce::ScrollBar::backgroundColourId, theme::background);
    setColour (juce::AlertWindow::backgroundColourId, theme::panel);
    setColour (juce::AlertWindow::textColourId, theme::text);
    setColour (juce::AlertWindow::outlineColourId, theme::line);
    setColour (juce::TooltipWindow::backgroundColourId, theme::groove);
    setColour (juce::TooltipWindow::textColourId, theme::text);
    setColour (juce::TooltipWindow::outlineColourId, theme::accent.withAlpha (0.7f));
    setColour (juce::BubbleComponent::backgroundColourId, theme::groove);
    setColour (juce::BubbleComponent::outlineColourId, theme::accent.withAlpha (0.7f));
    setColour (juce::ProgressBar::backgroundColourId, theme::groove);
    setColour (juce::ProgressBar::foregroundColourId, theme::accent);
    setColour (juce::ListBox::backgroundColourId, theme::groove);
    setColour (juce::ListBox::textColourId, theme::text);
    setColour (juce::ListBox::outlineColourId, theme::line);
}

//==============================================================================
namespace
{
    /** Les boutons à un seul symbole sont dessinés : plus nets que les caractères de la police. */
    bool drawSymbol (juce::Graphics& g, juce::juce_wchar symbol, juce::Rectangle<float> area)
    {
        const auto c = area.getCentre();
        const auto s = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
        const juce::PathStrokeType stroke (juce::jmax (1.8f, s * 0.13f), juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);
        juce::Path p;

        switch (symbol)
        {
            case 0x25cf:        // enregistrer
                g.fillEllipse (juce::Rectangle<float> (s * 0.9f, s * 0.9f).withCentre (c));
                return true;

            case 0x25b6:        // écouter
                p.addTriangle (c.x - s * 0.3f, c.y - s * 0.42f, c.x - s * 0.3f, c.y + s * 0.42f, c.x + s * 0.45f, c.y);
                g.fillPath (p);
                return true;

            case 0x22ef:        // menu
                for (int i = -1; i <= 1; ++i)
                    g.fillEllipse (juce::Rectangle<float> (3.2f, 3.2f).withCentre (c.translated ((float) i * 6.0f, 0.0f)));

                return true;

            case 0x2039:        // avant, après
            case 0x203a:
            {
                const auto d = symbol == 0x2039 ? 1.0f : -1.0f;
                p.startNewSubPath (c.x + d * s * 0.22f, c.y - s * 0.42f);
                p.lineTo (c.x - d * s * 0.22f, c.y);
                p.lineTo (c.x + d * s * 0.22f, c.y + s * 0.42f);
                g.strokePath (p, stroke);
                return true;
            }

            case 0x21b6:        // annuler, rétablir
            case 0x21b7:
            {
                const auto d = symbol == 0x21b6 ? 1.0f : -1.0f;
                const auto r = s * 0.42f;
                p.startNewSubPath (c.x - d * s * 0.5f, c.y - r * 0.55f);
                p.lineTo (c.x + d * s * 0.12f, c.y - r * 0.55f);
                p.addCentredArc (c.x + d * s * 0.12f, c.y + r * 0.35f, r * 0.9f, r * 0.9f, 0.0f, 0.0f, d * juce::MathConstants<float>::pi);
                p.lineTo (c.x - d * s * 0.15f, c.y + r * 1.25f);
                g.strokePath (p, stroke);
                juce::Path head;
                head.addTriangle (c.x - d * s * 0.62f, c.y - r * 0.55f, c.x - d * s * 0.2f, c.y - r * 1.3f, c.x - d * s * 0.2f, c.y + r * 0.2f);
                g.fillPath (head);
                return true;
            }

            default:
                return false;
        }
    }
}

juce::Font StudioLookAndFeel::getTextButtonFont (juce::TextButton&, int height)
{
    return theme::label (juce::jmin (15.0f, (float) height * 0.58f), true);
}

void StudioLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool highlighted, bool down)
{
    // Un fond transparent reste un simple texte cliquable.
    if (! colour.isTransparent())
    {
        const auto isLit = b.getToggleState() || colour == theme::accent || colour == theme::record;
        theme::drawKey (g, b.getLocalBounds().toFloat(), colour.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f), highlighted, down, isLit && b.isEnabled());
    }

    if (b.hasKeyboardFocus (false))
    {
        g.setColour (theme::accent);
        g.drawRoundedRectangle (b.getLocalBounds().toFloat().reduced (1.0f), 3.5f, 1.5f);
    }
}

void StudioLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));

    if (b.getButtonText().length() == 1 && drawSymbol (g, b.getButtonText()[0], b.getLocalBounds().toFloat().translated (0.0f, down ? 0.5f : -0.5f)))
        return;

    const auto side = juce::jmin (6, b.getWidth() / 10);
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (side, 0).translated (0, down ? 1 : 0), juce::Justification::centred, 2, 0.8f);
}

void StudioLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat();
    const auto box = r.removeFromLeft (24.0f).withSizeKeepingCentre (18.0f, 18.0f);
    theme::drawWell (g, box, 3.0f);

    if (highlighted || b.hasKeyboardFocus (true))
    {
        g.setColour (theme::accent.withAlpha (0.6f));
        g.drawRoundedRectangle (box, 3.0f, 1.0f);
    }

    if (b.getToggleState())
    {
        g.setColour (theme::accent);
        g.fillRoundedRectangle (box.reduced (4.0f), 1.5f);
    }

    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.setFont (juce::FontOptions (16.0f));
    g.drawFittedText (b.getButtonText(), r.withTrimmedLeft (6.0f).toNearestInt(), juce::Justification::centredLeft, 4, 1.0f);
}

//==============================================================================
void StudioLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                          juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto alpha = s.isEnabled() ? 1.0f : 0.4f;
    const auto cy = (float) y + (float) h * 0.5f;
    const auto capHeight = juce::jmin (20.0f, (float) h - 2.0f);

    // Les graduations de la façade, tous les dixièmes de la course.
    if (h >= 22)
        for (int i = 0; i <= 10; ++i)
        {
            const auto tx = (float) x + (float) w * (float) i / 10.0f;
            g.setColour (theme::line.withMultipliedAlpha (alpha));
            g.fillRect (tx - 0.5f, cy - capHeight * 0.5f, 1.0f, 3.0f);
            g.fillRect (tx - 0.5f, cy + capHeight * 0.5f - 3.0f, 1.0f, 3.0f);
        }

    const juce::Rectangle<float> slot ((float) x - 2.0f, cy - 2.5f, (float) w + 4.0f, 5.0f);
    theme::drawWell (g, slot, 2.0f);

    const bool twoWay = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && juce::approximatelyEqual (s.getMinimum(), -s.getMaximum());
    const auto from = twoWay ? (float) x + (float) w * 0.5f : (float) x;
    g.setColour (s.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, pos), cy - 1.0f, juce::jmax (from, pos), cy + 0.5f));

    // Le bouton du curseur : un capuchon avec son trait blanc.
    const auto cap = juce::Rectangle<float> (11.0f, capHeight).withCentre ({ pos, cy });
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), 2.0f);
    const auto metal = juce::Colour (0xffc9c2b8).withMultipliedBrightness (s.isMouseOverOrDragging() ? 1.0f : 0.88f);
    g.setGradientFill (juce::ColourGradient (metal.brighter (0.25f), cap.getX(), 0.0f, metal.darker (0.55f), cap.getRight(), 0.0f, false));
    g.fillRoundedRectangle (cap, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.fillRect (pos - 0.75f, cap.getY() + 2.0f, 1.5f, cap.getHeight() - 4.0f);
}

void StudioLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float startAngle, float endAngle, juce::Slider& s)
{
    const auto r = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (1.0f);
    const auto centre = r.getCentre();
    const auto radius = juce::jmin (juce::jmin (r.getWidth(), r.getHeight()) * 0.5f, 31.0f);
    const auto angle = startAngle + pos * (endAngle - startAngle);
    const bool isSmall = radius < 18.0f;
    const auto alpha = s.isEnabled() ? 1.0f : 0.4f;

    // Un arc allumé jusqu'à la valeur, ou depuis le zéro si le réglage va dans les deux sens.
    const auto ring = radius - (isSmall ? 1.5f : 2.0f);
    const bool twoWay = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const auto from = startAngle + (twoWay ? (float) s.valueToProportionOfLength (0.0) : 0.0f) * (endAngle - startAngle);
    const juce::PathStrokeType stroke (isSmall ? 2.0f : 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt);

    juce::Path back, value;
    back.addCentredArc (centre.x, centre.y, ring, ring, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, ring, ring, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
    g.setColour (theme::groove);
    g.strokePath (back, stroke);
    g.setColour (s.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha));
    g.strokePath (value, stroke);

    if (! isSmall)
        for (int i = 0; i <= 10; ++i)
        {
            const auto a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
            g.setColour ((i == 0 || i == 5 || i == 10 ? theme::dimText : theme::line).withMultipliedAlpha (alpha));
            g.drawLine ({ centre.getPointOnCircumference (ring - 3.5f, a), centre.getPointOnCircumference (ring - 6.0f, a) }, 1.0f);
        }

    // Le bouton : son ombre, sa jupe, son dessus brossé et son repère.
    const auto body = isSmall ? ring - 2.5f : ring - 8.0f;
    const auto disc = [&] (float size) { return juce::Rectangle<float> (size * 2.0f, size * 2.0f).withCentre (centre); };
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (disc (body).translated (0.0f, isSmall ? 1.0f : 2.0f));
    const auto metal = theme::raised.brighter (s.isMouseOverOrDragging() ? 0.25f : 0.12f);
    g.setGradientFill (juce::ColourGradient::vertical (metal.brighter (0.35f), centre.y - body, metal.darker (0.55f), centre.y + body));
    g.fillEllipse (disc (body));
    g.setGradientFill (juce::ColourGradient::vertical (metal.darker (0.15f), centre.y - body, metal.brighter (0.05f), centre.y + body));
    g.fillEllipse (disc (body - (isSmall ? 1.0f : 2.5f)));
    g.setColour (theme::text.withMultipliedAlpha (alpha));
    g.drawLine ({ centre.getPointOnCircumference (body * (isSmall ? 0.1f : 0.42f), angle), centre.getPointOnCircumference (body - 1.0f, angle) }, isSmall ? 1.8f : 2.4f);
}

void StudioLookAndFeel::drawBubble (juce::Graphics& g, juce::BubbleComponent& b, const juce::Point<float>& tip, const juce::Rectangle<float>& body)
{
    juce::Path p;
    p.addBubble (body.reduced (0.5f), body.getUnion ({ tip.x, tip.y, 1.0f, 1.0f }), tip, 3.0f, juce::jmin (12.0f, body.getWidth() * 0.2f, body.getHeight() * 0.2f));
    g.setColour (b.findColour (juce::BubbleComponent::backgroundColourId));
    g.fillPath (p);
    g.setColour (b.findColour (juce::BubbleComponent::outlineColourId));
    g.strokePath (p, juce::PathStrokeType (1.0f));
}

//==============================================================================
void StudioLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<int> (w, h).toFloat();
    theme::drawWell (g, r);

    if (box.isMouseOver (true) || box.hasKeyboardFocus (true))
    {
        g.setColour (theme::accent.withAlpha (box.isEnabled() ? 0.6f : 0.2f));
        g.drawRoundedRectangle (r.withTrimmedBottom (1.0f).reduced (0.5f), 3.0f, 1.0f);
    }

    const juce::Point<float> c ((float) w - 13.0f, (float) h * 0.5f - 0.5f);
    juce::Path arrow;
    arrow.addTriangle (c.x - 4.5f, c.y - 2.5f, c.x + 4.5f, c.y - 2.5f, c.x, c.y + 3.5f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.35f));
    g.fillPath (arrow);
}

juce::Font StudioLookAndFeel::getComboBoxFont (juce::ComboBox& box)     { return juce::Font (juce::FontOptions (juce::jmin (16.0f, (float) box.getHeight() * 0.62f))); }

void StudioLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& text)
{
    text.setBounds (3, 0, box.getWidth() - 25, box.getHeight() - 1);
    text.setFont (getComboBoxFont (box));
    text.setMinimumHorizontalScale (0.9f);       // un nom trop long finit par des points, sans se tasser
}

//==============================================================================
void StudioLookAndFeel::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&)
{
    theme::drawPanel (g, { w, h });
    g.setColour (juce::Colours::black);
    g.drawRect (0, 0, w, h);
    g.setColour (theme::line);
    g.drawRect (1, 1, w - 2, h - 2);
}

void StudioLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool separator, bool active, bool highlighted, bool ticked,
                                           bool hasSubMenu, const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour* textColour)
{
    if (separator)
    {
        const auto y = area.getCentreY();
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillRect (area.getX() + 8, y, area.getWidth() - 16, 1);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (area.getX() + 8, y + 1, area.getWidth() - 16, 1);
        return;
    }

    auto r = area.reduced (2, 1);
    auto colour = textColour != nullptr ? *textColour : findColour (juce::PopupMenu::textColourId);

    if (highlighted && active)
    {
        g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle (r.toFloat(), 2.5f);
        colour = findColour (juce::PopupMenu::highlightedTextColourId);
    }

    if (ticked)
        theme::drawLed (g, { (float) r.getX() + 13.0f, (float) r.getCentreY() }, 3.5f, highlighted ? theme::background : theme::accent, true);

    g.setColour (colour.withMultipliedAlpha (active ? 1.0f : 0.4f));
    g.setFont (getPopupMenuFont());
    r = r.withTrimmedLeft (26).withTrimmedRight (hasSubMenu ? 20 : 10);

    // « Copier   (Ctrl+C) » : la touche se range à droite, comme dans les autres logiciels.
    auto words = text, keys = shortcut;

    if (keys.isEmpty() && text.endsWithChar (')') && text.contains ("   ("))
    {
        words = text.upToLastOccurrenceOf ("   (", false, false);
        keys = text.fromLastOccurrenceOf ("   (", false, false).dropLastCharacters (1);
    }

    g.drawFittedText (words, r, juce::Justification::centredLeft, 1);

    if (keys.isNotEmpty())
    {
        g.setFont (theme::label (13.0f));
        g.setColour (highlighted && active ? colour : theme::dimText.withMultipliedAlpha (active ? 1.0f : 0.5f));
        g.drawText (keys, r, juce::Justification::centredRight);
    }

    if (hasSubMenu)
    {
        const auto cy = (float) r.getCentreY(), x = (float) area.getRight() - 14.0f;
        juce::Path arrow;
        arrow.addTriangle (x, cy - 4.0f, x, cy + 4.0f, x + 5.0f, cy);
        g.fillPath (arrow);
    }
}

void StudioLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    theme::drawEngraved (g, name, area.reduced (12, 0).withTrimmedTop (4));
}

void StudioLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool separator, int standardHeight, int& w, int& h)
{
    if (separator)
    {
        w = 60;
        h = 9;
        return;
    }

    h = standardHeight > 0 ? standardHeight : 28;
    w = juce::GlyphArrangement::getStringWidthInt (getPopupMenuFont(), text) + 58;
}

//==============================================================================
void StudioLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<int> (w, h).toFloat(), 3.0f);
}

void StudioLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    const bool focused = e.hasKeyboardFocus (true) && ! e.isReadOnly();
    g.setColour (e.findColour (focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (juce::Rectangle<int> (w, h).toFloat().reduced (0.5f), 3.0f, focused ? 1.5f : 1.0f);
}

void StudioLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize,
                                       bool over, bool down)
{
    g.setColour (bar.findColour (juce::ScrollBar::backgroundColourId));
    g.fillRect (x, y, w, h);

    if (thumbSize <= 0)
        return;

    const auto thumb = (vertical ? juce::Rectangle<int> (x, thumbStart, w, thumbSize) : juce::Rectangle<int> (thumbStart, y, thumbSize, h)).toFloat().reduced (vertical ? 2.5f : 1.0f, vertical ? 1.0f : 2.5f);
    g.setColour (bar.findColour (juce::ScrollBar::thumbColourId).brighter (down ? 0.35f : over ? 0.2f : 0.0f));
    g.fillRoundedRectangle (thumb, 2.5f);
}

//==============================================================================
void StudioLookAndFeel::drawAlertBox (juce::Graphics& g, juce::AlertWindow& w, const juce::Rectangle<int>& textArea, juce::TextLayout& layout)
{
    const auto r = w.getLocalBounds();
    theme::drawPanel (g, r);
    g.setColour (theme::accent);
    g.fillRect (r.withHeight (3));
    g.setColour (juce::Colours::black);
    g.drawRect (r);

    // JUCE a réservé 80 pixels à gauche pour l'icône.
    const bool hasIcon = w.getAlertType() != juce::MessageBoxIconType::NoIcon;
    const auto area = juce::Rectangle<int> (hasIcon ? 80 : textArea.getX(), textArea.getY() + 6, r.getWidth(), r.getHeight()).toFloat();

    if (w.getAlertType() != juce::MessageBoxIconType::NoIcon)
    {
        const bool warning = w.getAlertType() == juce::MessageBoxIconType::WarningIcon;
        const auto c = juce::Point<float> (40.0f, (float) textArea.getY() + 24.0f);
        g.setColour (warning ? theme::record : theme::accent);
        g.drawEllipse (juce::Rectangle<float> (38.0f, 38.0f).withCentre (c), 2.5f);
        g.setFont (theme::label (26.0f, true));
        g.drawText (warning ? "!" : w.getAlertType() == juce::MessageBoxIconType::QuestionIcon ? "?" : "i", juce::Rectangle<float> (38.0f, 38.0f).withCentre (c), juce::Justification::centred);
    }

    g.setColour (w.findColour (juce::AlertWindow::textColourId));
    layout.draw (g, area);
}

void StudioLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto r = juce::Rectangle<int> (w, h);
    g.fillAll (findColour (juce::TooltipWindow::backgroundColourId));
    g.setColour (theme::line);
    g.drawRect (r);
    g.setColour (findColour (juce::TooltipWindow::outlineColourId));
    g.fillRect (r.withWidth (3));

    juce::AttributedString s;
    s.setJustification (juce::Justification::centredLeft);
    s.append (text, juce::FontOptions (15.5f), findColour (juce::TooltipWindow::textColourId));
    juce::TextLayout layout;
    layout.createLayout (s, 320.0f);
    layout.draw (g, r.toFloat().withTrimmedLeft (12.0f).withTrimmedRight (8.0f));
}

juce::Rectangle<int> StudioLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> mouse, juce::Rectangle<int> parent)
{
    juce::AttributedString s;
    s.append (text, juce::FontOptions (15.5f), juce::Colours::black);
    juce::TextLayout layout;
    layout.createLayout (s, 320.0f);
    const auto w = (int) std::ceil (layout.getWidth()) + 24, h = (int) std::ceil (layout.getHeight()) + 12;

    return juce::Rectangle<int> (mouse.x > parent.getCentreX() ? mouse.x - (w + 12) : mouse.x + 20,
                                 mouse.y > parent.getCentreY() ? mouse.y - (h + 6) : mouse.y + 14, w, h).constrainedWithin (parent);
}

void StudioLookAndFeel::drawLevelMeter (juce::Graphics& g, int w, int h, float level)
{
    theme::drawMeter (g, juce::Rectangle<int> (w, h).toFloat().reduced (0.0f, 4.0f), level, 0.0f, false);
}

void StudioLookAndFeel::drawProgressBar (juce::Graphics& g, juce::ProgressBar&, int w, int h, double progress, const juce::String& text)
{
    const auto r = juce::Rectangle<int> (w, h).toFloat();
    theme::drawWell (g, r);
    const auto inside = r.reduced (3.0f).withTrimmedBottom (1.0f);
    const auto num = juce::jmax (4, (int) (inside.getWidth() / 9.0f));
    const auto step = inside.getWidth() / (float) num;

    for (int i = 0; i < num; ++i)
    {
        const bool on = progress >= 0.0 && progress <= 1.0 ? i < progress * num
                                                           : (i + (int) (juce::Time::getMillisecondCounter() / 60)) % 10 < 4;     // durée inconnue
        g.setColour (on ? theme::accent : theme::accent.withMultipliedBrightness (0.22f));
        g.fillRect (inside.getX() + (float) i * step, inside.getY(), step - 2.0f, inside.getHeight());
    }

    if (text.isNotEmpty())
    {
        g.setColour (theme::text);
        g.setFont (theme::label (14.0f, true));
        g.drawText (text, r, juce::Justification::centred);
    }
}

void StudioLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 10, { 0, 3 }).drawForPath (g, path);
    g.setColour (theme::panel);
    g.fillPath (path);
    g.setColour (theme::line);
    g.strokePath (path, juce::PathStrokeType (1.0f));
}
