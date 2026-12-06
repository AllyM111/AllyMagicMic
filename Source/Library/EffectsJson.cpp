#include "EffectsJson.h"

namespace amm::effectsjson
{
const char* keyFor (EffectId id)
{
    switch (id)
    {
        case EffectId::pitch:          return "pitch";
        case EffectId::eq:             return "eq";
        case EffectId::noiseReduction: return "noiseReduction";
        case EffectId::gate:           return "gate";
        case EffectId::compressor:     return "compressor";
        case EffectId::distortion:     return "distortion";
        case EffectId::chorus:         return "chorus";
        case EffectId::delay:          return "delay";
        case EffectId::reverb:         return "reverb";
    }
    return "unknown";
}

static std::optional<EffectId> idForKey (const juce::String& k)
{
    for (int i = 0; i < numEffects; ++i)
        if (k == keyFor ((EffectId) i))
            return (EffectId) i;
    return std::nullopt;
}

juce::var toVar (const EffectsSettings& fx)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    juce::Array<juce::var> order;
    for (auto id : fx.order)
        order.add (keyFor (id));
    root->setProperty ("order", order);
    auto* effects = new juce::DynamicObject();
    for (int i = 0; i < numEffects; ++i)
    {
        const auto id = (EffectId) i;
        const auto& st = fx.state (id);
        auto* e = new juce::DynamicObject();
        e->setProperty ("enabled", st.enabled);
        e->setProperty ("bypassed", st.bypassed);
        juce::Array<juce::var> values;
        for (float v : st.values)
            values.add ((double) v);
        e->setProperty ("values", values);
        effects->setProperty (keyFor (id), juce::var (e));
    }
    root->setProperty ("effects", juce::var (effects));
    return juce::var (root);
}

juce::String toJson (const EffectsSettings& fx) { return juce::JSON::toString (toVar (fx), true); }

std::optional<EffectsSettings> fromVar (const juce::var& v, juce::String* error)
{
    if (error != nullptr) error->clear();
    auto* root = v.getDynamicObject();
    if (root == nullptr)
    {
        if (error != nullptr) *error = "This is not an effects configuration.";
        return std::nullopt;
    }
    EffectsSettings fx;
    if (auto* effects = root->getProperty ("effects").getDynamicObject())
    {
        for (const auto& prop : effects->getProperties())
        {
            const auto id = idForKey (prop.name.toString());
            auto* e = prop.value.getDynamicObject();
            if (! id.has_value() || e == nullptr)
                continue;
            fx.setEnabled (*id, (bool) e->getProperty ("enabled"));
            fx.setBypassed (*id, (bool) e->getProperty ("bypassed"));
            if (auto* values = e->getProperty ("values").getArray())
                for (int p = 0; p < values->size() && p < (int) fx.state (*id).values.size(); ++p)
                {
                    const auto& item = (*values)[p];
                    if (item.isDouble() || item.isInt() || item.isInt64())
                    {
                        const double d = (double) item;
                        if (std::isfinite (d))
                            fx.set (*id, p, (float) d);
                    }
                }
        }
    }
    // order: must name every effect exactly once with pitch first; otherwise keep the default
    if (auto* order = root->getProperty ("order").getArray())
    {
        std::vector<EffectId> wanted;
        bool valid = order->size() == numEffects;
        for (int i = 0; i < order->size() && valid; ++i)
        {
            const auto id = idForKey ((*order)[i].toString());
            valid = id.has_value() && std::find (wanted.begin(), wanted.end(), *id) == wanted.end();
            if (valid) wanted.push_back (*id);
        }
        if (valid && wanted.front() == EffectId::pitch)
            for (size_t i = 0; i < wanted.size(); ++i)
                fx.order[i] = wanted[i];
    }
    return fx;
}

std::optional<EffectsSettings> fromJson (const juce::String& text, juce::String* error)
{
    juce::var parsed;
    const auto r = juce::JSON::parse (text, parsed);
    if (r.failed())
    {
        if (error != nullptr) *error = "The configuration could not be read: " + r.getErrorMessage();
        return std::nullopt;
    }
    return fromVar (parsed, error);
}
}
