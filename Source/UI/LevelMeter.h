#pragma once
#include "Theme.h"

namespace amm
{
/** Horizontal peak meter, -60 dB .. 0 dB. Call setPeak() with the latest linear peak; the bar falls smoothly. */
class LevelMeter : public juce::Component
{
public:
    LevelMeter() { setInterceptsMouseClicks (false, false); }

    /** @param linearPeak 0..1+ ; a value above ~0.99 marks the clip indicator, which stays lit until reset(). */
    void setPeak (float linearPeak);
    void reset();
    float displayedDb() const noexcept { return shownDb; }
    bool clipped() const noexcept { return clipLatched; }

    void paint (juce::Graphics&) override;

private:
    float shownDb = -60.0f;
    bool clipLatched = false;
};
}
