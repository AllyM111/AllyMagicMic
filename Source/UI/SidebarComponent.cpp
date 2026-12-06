#include "SidebarComponent.h"
#include "Icons.h"
#include "SocialConfig.h"

namespace amm
{
namespace { constexpr int itemHeight = 44, itemGap = 4, topPad = 16; }

class SidebarComponent::NavButton : public juce::Button
{
public:
    explicit NavButton (Page p) : juce::Button (infoFor (p).title), page (p)
    {
        setClickingTogglesState (true);
        setRadioGroupId (1001);
        setTooltip (infoFor (p).title);
        setTitle (infoFor (p).title);
        setDescription (infoFor (p).tagline);
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    Page page;
    bool compact = false;

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        using namespace theme;
        const auto r = getLocalBounds().toFloat().reduced (6.0f, 0.0f);
        const bool on = getToggleState();

        if (on)
        {
            g.setColour (accent.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 10.0f);
        }
        else if (hover || down)
        {
            g.setColour (panelRaised.withAlpha (down ? 0.9f : 0.6f));
            g.fillRoundedRectangle (r, 10.0f);
        }

        if (hasKeyboardFocus (true))
        {
            g.setColour (accentSoft);
            g.drawRoundedRectangle (r.reduced (0.75f), 10.0f, 1.5f);
        }

        const auto colour = on ? ink : (hover ? ink : inkDim);
        const float iconSize = 22.0f;
        const auto iconArea = juce::Rectangle<float> (r.getX() + 16.0f, r.getCentreY() - iconSize / 2, iconSize, iconSize);
        icons::draw (g, page, compact ? iconArea.withCentre (r.getCentre()) : iconArea, on ? accentSoft : colour);

        if (! compact)
        {
            g.setColour (colour);
            g.setFont (font (15.0f, on));
            g.drawText (infoFor (page).title, (int) (iconArea.getRight() + 14.0f), 0,
                        getWidth() - (int) (iconArea.getRight() + 24.0f), getHeight(),
                        juce::Justification::centredLeft, true);
        }
    }
};


/** A round icon button that opens one of the author's channels in the default browser. */
class SidebarComponent::SocialButton : public juce::Button
{
public:
    enum class Kind { youtube, instagram, website };

    SocialButton (Kind k, const juce::String& name, const juce::String& address)
        : juce::Button (name), kind (k), link (address)
    {
        const auto label = k == Kind::website ? juce::String ("Visit my website") : "Follow on " + name;
        setTooltip (label);
        setTitle (label);
        setDescription ("Opens " + name + " in your web browser");
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        onClick = [this]
        {
            if (link.startsWith ("https://"))          // never launch anything but a web address
                juce::URL (link).launchInDefaultBrowser();
        };
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        using namespace theme;
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (down ? accent.withAlpha (0.30f) : (hover ? accent.withAlpha (0.18f) : panelRaised.withAlpha (0.55f)));
        g.fillEllipse (r);
        g.setColour (hover || down ? accent.withAlpha (0.8f) : border);
        g.drawEllipse (r, 1.0f);
        if (hasKeyboardFocus (true))
        {
            g.setColour (accentSoft);
            g.drawEllipse (r.expanded (1.0f), 1.5f);
        }

        const auto colour = hover || down ? accentSoft : inkDim;
        const auto c = r.getCentre();
        const float u = juce::jmin (r.getWidth(), r.getHeight()) / 32.0f;     // artwork is drawn on a 32-unit grid
        g.setColour (colour);
        if (kind == Kind::youtube)
        {
            const auto body = juce::Rectangle<float> (c.x - 8.5f * u, c.y - 6.0f * u, 17.0f * u, 12.0f * u);
            g.drawRoundedRectangle (body, 3.6f * u, 1.7f);
            juce::Path play;
            play.addTriangle (c.x - 2.2f * u, c.y - 3.2f * u, c.x - 2.2f * u, c.y + 3.2f * u, c.x + 3.4f * u, c.y);
            g.fillPath (play);
        }
        else if (kind == Kind::website)
        {
            const auto globe = juce::Rectangle<float> (15.0f * u, 15.0f * u).withCentre (c);
            g.drawEllipse (globe, 1.7f);
            g.drawEllipse (juce::Rectangle<float> (7.0f * u, 15.0f * u).withCentre (c), 1.4f);
            g.drawLine (globe.getX(), c.y, globe.getRight(), c.y, 1.4f);
        }
        else
        {
            const auto sq = juce::Rectangle<float> (c.x - 7.5f * u, c.y - 7.5f * u, 15.0f * u, 15.0f * u);
            g.drawRoundedRectangle (sq, 4.4f * u, 1.7f);
            g.drawEllipse (juce::Rectangle<float> (7.4f * u, 7.4f * u).withCentre (c), 1.7f);
            g.fillEllipse (juce::Rectangle<float> (2.0f * u, 2.0f * u).withCentre ({ c.x + 4.4f * u, c.y - 4.4f * u }));
        }
    }

private:
    Kind kind;
    juce::String link;
};

SidebarComponent::SidebarComponent()
{
    setTitle ("Navigation");
    for (const auto& info : allPages())
    {
        auto b = std::make_unique<NavButton> (info.page);
        const auto page = info.page;
        b->onClick = [this, page]
        {
            if (selected != page)
                setSelectedPage (page, true);
        };
        addAndMakeVisible (*b);
        buttons.push_back (std::move (b));
    }
    youtubeButton = std::make_unique<SocialButton> (SocialButton::Kind::youtube, "YouTube", social::youtubeUrl);
    instagramButton = std::make_unique<SocialButton> (SocialButton::Kind::instagram, "Instagram", social::instagramUrl);
    addAndMakeVisible (*youtubeButton);
    websiteButton = std::make_unique<SocialButton> (SocialButton::Kind::website, "Website", social::websiteUrl);
    addAndMakeVisible (*instagramButton);
    addAndMakeVisible (*websiteButton);
    setSelectedPage (Page::Dashboard, false);
}

SidebarComponent::~SidebarComponent() { stopTimer(); }

juce::Rectangle<int> SidebarComponent::buttonBoundsFor (Page p) const
{
    // Settings is pinned to the bottom, everything else flows from the top.
    const int idx = (int) p;
    if (p == Page::Settings)
        return { 0, getHeight() - 56 - itemHeight, getWidth(), itemHeight };
    return { 0, topPad + idx * (itemHeight + itemGap), getWidth(), itemHeight };
}

void SidebarComponent::setSelectedPage (Page p, bool notify)
{
    selected = p;
    for (auto& b : buttons)
        b->setToggleState (b->page == p, juce::dontSendNotification);

    const auto target = buttonBoundsFor (p);
    indicatorTargetY = (float) target.getY();
    indicatorH = (float) target.getHeight();
    if (! indicatorPlaced)            // first placement: jump, do not slide in from the top
    {
        indicatorY = indicatorTargetY;
        indicatorPlaced = true;
    }
    startTimerHz (60);
    repaint();

    if (notify && onPageSelected)
        onPageSelected (p);
}

void SidebarComponent::setCollapsed (bool c)
{
    if (collapsed == c)
        return;
    collapsed = c;
    for (auto& b : buttons)
        b->compact = c;
    resized();
    repaint();
}

void SidebarComponent::resized()
{
    for (auto& b : buttons)
        b->setBounds (buttonBoundsFor (b->page));

    // Follow buttons sit just above Settings: side by side when expanded, stacked when the sidebar is collapsed.
    constexpr int sz = 32;
    const int top = getHeight() - 56 - itemHeight - 12 - sz;
    if (collapsed)
    {
        const int x = (getWidth() - sz) / 2;
        websiteButton->setBounds (x, top, sz, sz);
        instagramButton->setBounds (x, top - sz - 6, sz, sz);
        youtubeButton->setBounds (x, top - 2 * (sz + 6), sz, sz);
    }
    else
    {
        youtubeButton->setBounds (16, top, sz, sz);
        instagramButton->setBounds (16 + (sz + 8), top, sz, sz);
        websiteButton->setBounds (16 + 2 * (sz + 8), top, sz, sz);
    }

    indicatorTargetY = (float) buttonBoundsFor (selected).getY();
    indicatorY = indicatorTargetY;
}

void SidebarComponent::timerCallback()
{
    // Critically-damped-looking ease toward the target; stops itself when settled.
    indicatorY += (indicatorTargetY - indicatorY) * 0.28f;
    if (std::abs (indicatorTargetY - indicatorY) < 0.4f)
    {
        indicatorY = indicatorTargetY;
        stopTimer();
    }
    repaint (0, 0, 8, getHeight());
}

void SidebarComponent::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (charcoal);
    g.setColour (border);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());

    // Accent indicator bar on the left edge of the selected item.
    const auto bar = juce::Rectangle<float> (0.0f, indicatorY + 9.0f, 4.0f, indicatorH - 18.0f);
    g.setGradientFill (juce::ColourGradient (accent, 0.0f, bar.getY(), accentSoft, 0.0f, bar.getBottom(), false));
    g.fillRoundedRectangle (bar, 2.0f);

    // Label next to the follow buttons
    if (! collapsed && youtubeButton != nullptr)
    {
        g.setColour (inkDim);
        g.setFont (font (12.5f));
        g.drawText ("Follow me", websiteButton->getRight() + 10, websiteButton->getY(), getWidth() - websiteButton->getRight() - 12, websiteButton->getHeight(),
                    juce::Justification::centredLeft);
    }

    // Footer
    if (! collapsed)
    {
        g.setColour (inkDim.withAlpha (0.7f));
        g.setFont (font (11.5f));
        g.drawText (juce::String ("v" JUCE_APPLICATION_VERSION_STRING "  ") + dot + "  100% offline",
                    juce::Rectangle<int> (16, getHeight() - 40, getWidth() - 24, 24),
                    juce::Justification::centredLeft);
    }
}
}
