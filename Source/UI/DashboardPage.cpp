#include "DashboardPage.h"
#include "Icons.h"

namespace amm
{
//==============================================================================
namespace
{
struct CardData { juce::String title, value, detail; juce::Colour accent; };

juce::String formatRate (double hz)
{
    if (hz <= 0.0)
        return "-";
    const double khz = hz / 1000.0;
    const bool whole = std::abs (khz - std::round (khz)) < 0.0005;
    return juce::String (khz, whole ? 0 : 1) + " kHz";
}
}

class StatCard : public juce::Component
{
public:
    void set (const CardData& d) { data = d; setTitle (d.title); setDescription (d.value + ". " + d.detail); repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        auto r = getLocalBounds().toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (r, cornerRadius);
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), cornerRadius, 1.0f);
        g.setColour (data.accent);
        g.fillRoundedRectangle (r.getX() + 18.0f, r.getY() + 18.0f, 8.0f, 8.0f, 4.0f);

        auto in = r.reduced (18.0f, 14.0f);
        g.setColour (inkDim);
        g.setFont (font (12.0f, true));
        g.drawText (data.title.toUpperCase(), in.removeFromTop (22.0f).withTrimmedLeft (18.0f).toNearestInt(), juce::Justification::centredLeft);
        in.removeFromTop (6.0f);
        g.setColour (ink);
        g.setFont (font (19.0f, true));
        g.drawText (data.value, in.removeFromTop (28.0f).toNearestInt(), juce::Justification::centredLeft, true);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText (data.detail, in.removeFromTop (20.0f).toNearestInt(), juce::Justification::centredLeft, true);
    }

private:
    CardData data;
};

class StudioTile : public juce::Button
{
public:
    explicit StudioTile (Page p) : juce::Button (infoFor (p).title), page (p)
    {
        setTitle (infoFor (p).title);
        setDescription (infoFor (p).tagline + juce::String (isImplemented (p) ? "" : " (not available yet)"));
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus (true);
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        using namespace theme;
        const auto info = infoFor (page);
        auto r = getLocalBounds().toFloat();
        g.setColour (down ? panel.darker (0.15f) : hover ? panelRaised : panel);
        g.fillRoundedRectangle (r, cornerRadius);
        g.setColour (hasKeyboardFocus (true) ? accentSoft : hover ? accent.withAlpha (0.8f) : border);
        g.drawRoundedRectangle (r.reduced (0.5f), cornerRadius, hasKeyboardFocus (true) ? 1.8f : 1.0f);

        auto in = r.reduced (18.0f, 16.0f);
        icons::draw (g, page, in.removeFromTop (28.0f).withWidth (28.0f), hover ? accentSoft : accent);
        in.removeFromTop (10.0f);
        g.setColour (ink);
        g.setFont (font (16.0f, true));
        g.drawText (info.title, in.removeFromTop (22.0f).toNearestInt(), juce::Justification::centredLeft, true);
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawFittedText (info.tagline, in.removeFromTop (36.0f).toNearestInt(), juce::Justification::topLeft, 2);

        const bool ready = isImplemented (page);
        const auto badge = ready ? juce::String ("READY") : "MILESTONE " + juce::String (info.milestone);
        g.setColour (ready ? ok : accentSoft);
        g.setFont (font (10.5f, true));
        g.drawText (badge, r.reduced (18.0f, 12.0f).removeFromBottom (16.0f).toNearestInt(), juce::Justification::bottomLeft);
    }

    Page page;
};

//==============================================================================
class DashboardPage::Content : public juce::Component
{
public:
    Content()
    {
        for (auto* c : { &micCard, &outCard, &engineCard })
            addAndMakeVisible (*c);

        for (const auto& info : allPages())
        {
            if (info.page == Page::Dashboard)
                continue;
            auto t = std::make_unique<StudioTile> (info.page);
            const auto page = info.page;
            t->onClick = [this, page] { if (onOpenPage) onOpenPage (page); };
            addAndMakeVisible (*t);
            tiles.push_back (std::move (t));
        }
        setDeviceStatus ({});
    }

    std::function<void (Page)> onOpenPage;

    void setDeviceStatus (const DeviceStatus& s)
    {
        using namespace theme;
        if (! s.initialised)
        {
            const auto why = s.error.isNotEmpty() ? s.error : juce::String ("No audio device is open");
            micCard.set ({ "Microphone", "Not available", why, error });
            outCard.set ({ "Output", "Not available", why, error });
            engineCard.set ({ "Audio engine", "Stopped", "Connect a device in Settings (milestone 7)", error });
        }
        else
        {
            micCard.set (s.hasInput() ? CardData { "Microphone", s.inputName, juce::String (s.inputChannels) + " channel(s)  " + dot + "  "
                                                       + juce::String (s.inputDeviceCount) + " input device(s) found", ok }
                                      : CardData { "Microphone", "No microphone detected", "Connect a microphone to record", warn });
            outCard.set (s.hasOutput() ? CardData { "Output", s.outputName, juce::String (s.outputChannels) + " channel(s)  " + dot + "  "
                                                         + juce::String (s.outputDeviceCount) + " output device(s) found", ok }
                                       : CardData { "Output", "No output detected", "Connect speakers or headphones", warn });
            engineCard.set ({ "Audio engine", s.typeName + "  " + theme::dot + "  " + formatRate (s.sampleRate),
                              "Buffer " + juce::String (s.bufferSize) + " samples", accentSoft });
        }
    }

    int layoutFor (int width)
    {
        const int pad = width < 700 ? 20 : 32;
        const int gap = 16;
        int y = pad;
        headerArea = { pad, y, width - 2 * pad, 64 };
        y += 64 + 24;

        // stat cards: 3 across when wide, stacked otherwise
        const bool wide = width >= 860;
        const int cardH = 96;
        if (wide)
        {
            const int w = (width - 2 * pad - 2 * gap) / 3;
            int x = pad;
            for (auto* c : { &micCard, &outCard, &engineCard }) { c->setBounds (x, y, w, cardH); x += w + gap; }
            y += cardH;
        }
        else
        {
            for (auto* c : { &micCard, &outCard, &engineCard }) { c->setBounds (pad, y, width - 2 * pad, cardH); y += cardH + gap; }
            y -= gap;
        }
        y += 28;

        // Warrior Narrator banner (informational: milestone 4)
        bannerArea = { pad, y, width - 2 * pad, 92 };
        y += 92 + 28;

        sectionStudios = { pad, y, width - 2 * pad, 26 };
        y += 26 + 12;

        const int cols = width >= 1100 ? 4 : width >= 760 ? 3 : 2;
        const int tileW = (width - 2 * pad - (cols - 1) * gap) / cols;
        const int tileH = 132;
        int i = 0;
        for (auto& t : tiles)
        {
            const int col = i % cols, row = i / cols;
            t->setBounds (pad + col * (tileW + gap), y + row * (tileH + gap), tileW, tileH);
            ++i;
        }
        const int rows = ((int) tiles.size() + cols - 1) / cols;
        y += rows * (tileH + gap) + 12;

        sectionRecent = { pad, y, width - 2 * pad, 26 };
        y += 26 + 12;
        recentArea = { pad, y, width - 2 * pad, 120 };
        y += 120 + pad;
        return y;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace theme;
        g.setColour (ink);
        g.setFont (font (26.0f, true));
        g.drawText ("Welcome to Ally Magic Mic", headerArea.withHeight (36), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (14.0f));
        g.drawText ("Offline voice production studio. No cloud, no AI services.",
                    headerArea.withTrimmedTop (38).withHeight (24), juce::Justification::centredLeft);

        // Warrior Narrator banner
        const auto b = bannerArea.toFloat();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.28f), b.getX(), b.getY(),
                                                 accentSoft.withAlpha (0.14f), b.getRight(), b.getBottom(), false));
        g.fillRoundedRectangle (b, cornerRadius);
        g.setColour (accentSoft.withAlpha (0.45f));
        g.drawRoundedRectangle (b.reduced (0.5f), cornerRadius, 1.0f);
        auto in = b.reduced (24.0f, 18.0f);
        g.setColour (accentSoft);
        g.setFont (font (11.5f, true));
        g.drawText ("SIGNATURE VOICE  " + dot + "  MILESTONE 4", in.removeFromTop (18.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (ink);
        g.setFont (font (20.0f, true));
        g.drawText ("Warrior Narrator", in.removeFromTop (28.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (13.0f));
        g.drawFittedText ("Deep cinematic narration built from a real processing chain: pitch and formant shift, EQ, "
                          "compression, de-esser, saturation, reverb and limiting. Not available yet.",
                          in.toNearestInt(), juce::Justification::topLeft, 2);

        auto section = [&] (juce::Rectangle<int> r, const juce::String& s)
        {
            g.setColour (ink);
            g.setFont (font (17.0f, true));
            g.drawText (s, r, juce::Justification::centredLeft);
        };
        section (sectionStudios, "Studios");
        section (sectionRecent, "Recent projects");

        const auto rp = recentArea.toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (rp, cornerRadius);
        g.setColour (border);
        g.drawRoundedRectangle (rp.reduced (0.5f), cornerRadius, 1.0f);
        g.setColour (ink);
        g.setFont (font (15.0f, true));
        g.drawText ("No projects yet", rp.reduced (24.0f, 0.0f).withTrimmedBottom (14.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (inkDim);
        g.setFont (font (13.0f));
        g.drawText ("Projects and recent-project recovery arrive in milestone 6.",
                    rp.reduced (24.0f, 0.0f).withTrimmedTop (28.0f).toNearestInt(), juce::Justification::centredLeft);
    }

private:
    StatCard micCard, outCard, engineCard;
    std::vector<std::unique_ptr<StudioTile>> tiles;
    juce::Rectangle<int> headerArea, bannerArea, sectionStudios, sectionRecent, recentArea;
};

//==============================================================================
DashboardPage::DashboardPage()
{
    setTitle ("Dashboard");
    content = std::make_unique<Content>();
    content->onOpenPage = [this] (Page p) { if (onOpenPage) onOpenPage (p); };
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);
}

DashboardPage::~DashboardPage() { viewport.setViewedComponent (nullptr, false); }

void DashboardPage::setDeviceStatus (const DeviceStatus& s) { content->setDeviceStatus (s); }

void DashboardPage::resized()
{
    viewport.setBounds (getLocalBounds());
    const int w = viewport.getMaximumVisibleWidth();
    content->setSize (w, content->layoutFor (w));
}

void DashboardPage::paint (juce::Graphics& g) { g.fillAll (theme::background); }
}
