#include "LiveEngine.h"

namespace amm
{
// ---------------------------------------------------------------------------------------------------------------
void LiveScope::configure (double sr) noexcept
{
    perColumn = juce::jmax (1, (int) std::lround (sr / 100.0));
    clear();
}

void LiveScope::clear() noexcept
{
    for (int i = 0; i < columns; ++i) { mins[(size_t) i] = 0.0f; maxs[(size_t) i] = 0.0f; }
    writeIndex = 0;
}

void LiveScope::push (float lo, float hi) noexcept
{
    const int w = writeIndex.load (std::memory_order_relaxed);
    mins[(size_t) w] = lo;
    maxs[(size_t) w] = hi;
    writeIndex.store ((w + 1) % columns, std::memory_order_release);
}

void LiveScope::snapshot (std::vector<std::pair<float, float>>& out) const
{
    out.resize ((size_t) columns);
    const int w = writeIndex.load (std::memory_order_acquire);
    for (int i = 0; i < columns; ++i)
    {
        const size_t src = (size_t) ((w + i) % columns);
        out[(size_t) i] = { mins[src].load(), maxs[src].load() };
    }
}

// ---------------------------------------------------------------------------------------------------------------
struct LiveEngine::Chain
{
    std::vector<std::unique_ptr<EffectProcessor>> stages;
    void process (float* d, int n)
    {
        for (auto& s : stages)
            s->process (d, n);
    }
};

/** Single-producer / single-consumer queue of raw pointers. */
struct LiveEngine::PtrQueue
{
    static constexpr unsigned capacity = 32;
    std::array<std::atomic<Chain*>, capacity> slots {};
    std::atomic<unsigned> head { 0 }, tail { 0 };

    bool push (Chain* c) noexcept
    {
        const auto h = head.load (std::memory_order_relaxed);
        if (h - tail.load (std::memory_order_acquire) >= capacity)
            return false;
        slots[h % capacity].store (c, std::memory_order_relaxed);
        head.store (h + 1, std::memory_order_release);
        return true;
    }
    Chain* pop() noexcept
    {
        const auto t = tail.load (std::memory_order_relaxed);
        if (t == head.load (std::memory_order_acquire))
            return nullptr;
        auto* c = slots[t % capacity].load (std::memory_order_relaxed);
        tail.store (t + 1, std::memory_order_release);
        return c;
    }
};

// ---------------------------------------------------------------------------------------------------------------
LiveEngine::LiveEngine()
    : incoming (std::make_unique<PtrQueue>()), graveyard (std::make_unique<PtrQueue>())
{
    current = new Chain();
    dryBuf.assign ((size_t) maxBlock, 0.0f);
    wetA.assign ((size_t) maxBlock, 0.0f);
    wetB.assign ((size_t) maxBlock, 0.0f);
    liveScope.configure (44100.0);
    writerThread.startThread();
}

LiveEngine::~LiveEngine()
{
    isRunning = false;
    finishRecording();
    writerThread.stopThread (2000);
    while (auto* c = incoming->pop()) delete c;
    while (auto* c = graveyard->pop()) delete c;
    delete current;
    delete fading;
}

void LiveEngine::prepareWithoutDevice (double sr, bool hasInputChannel)
{
    rate = sr;
    inputAvailable = hasInputChannel;
    liveScope.configure (sr);
    limiterGain = 1.0f;
    publish (stored);
}

void LiveEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
        prepareWithoutDevice (device->getCurrentSampleRate(), device->getActiveInputChannels().countNumberOfSetBits() > 0);
}

void LiveEngine::audioDeviceStopped()
{
    inputAvailable = false;
    if (recording.load())
    {
        interrupted = true;
        finishRecording();
    }
}

// ---- message thread -------------------------------------------------------------------------------------------
void LiveEngine::setSettings (const EffectsSettings& s) { publish (s); }

EffectsSettings LiveEngine::settings() const
{
    const juce::ScopedLock sl (publishLock);
    return stored;
}

void LiveEngine::publish (const EffectsSettings& s)
{
    const juce::ScopedLock sl (publishLock);
    stored = s;

    // free what the audio thread has returned
    while (auto* dead = graveyard->pop())
    {
        delete dead;
        --outstanding;
    }
    if (outstanding >= 12)          // the audio thread has not caught up (device stopped?): try again from service()
    {
        hasDeferred = true;
        return;
    }
    hasDeferred = false;

    const double sr = rate.load();
    auto* chain = new Chain();
    int latency = 0;
    skipped.clear();
    for (const auto id : s.order)
    {
        if (! s.isActive (id))
            continue;
        if (id == EffectId::noiseReduction)
        {
            skipped.add (infoFor (id).name);
            continue;
        }
        if (auto p = createProcessor (id, s.state (id), sr))
        {
            latency += p->latencySamples();
            chain->stages.push_back (std::move (p));
        }
    }
    latencySamples = latency;
    if (incoming->push (chain))
        ++outstanding;
    else
        delete chain;
}

void LiveEngine::service()
{
    const juce::ScopedLock sl (publishLock);
    while (auto* dead = graveyard->pop())
    {
        delete dead;
        --outstanding;
    }
    if (hasDeferred)
    {
        const auto s = stored;
        publish (s);
    }
}

int LiveEngine::chainsInFlight() const
{
    const juce::ScopedLock sl (publishLock);
    return outstanding;
}

juce::StringArray LiveEngine::skippedEffects() const
{
    const juce::ScopedLock sl (publishLock);
    return skipped;
}

double LiveEngine::chainLatencyMs() const noexcept { return 1000.0 * latencySamples.load() / juce::jmax (1.0, rate.load()); }

void LiveEngine::setRunning (bool r)
{
    isRunning = r;
    if (! r)
        monitor = false;
}

void LiveEngine::setInputGainDb (float db) { gainDb = juce::jlimit (-24.0f, 36.0f, std::isfinite (db) ? db : 0.0f); }
void LiveEngine::setMonitorVolume (float v) { volume = juce::jlimit (0.0f, 1.0f, std::isfinite (v) ? v : 0.0f); }
void LiveEngine::setMonitorEnabled (bool on) { monitor = on; if (on) feedback = false; }
void LiveEngine::setMuted (bool m) { micMuted = m; }

// ---- recording ------------------------------------------------------------------------------------------------
juce::String LiveEngine::startRecording (const juce::File& processedFile, const juce::File& dry)
{
    if (recording.load())
        return "Already recording.";
    if (! isRunning.load())
        return "Start the live microphone first.";
    if (! inputAvailable.load())
        return "No microphone is available.";

    auto makeWriter = [this] (const juce::File& f, juce::String& err) -> std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>
    {
        const auto dir = f.getParentDirectory();
        if (! dir.exists() && ! dir.createDirectory().wasOk())
        {
            err = "The recordings folder could not be created: " + dir.getFullPathName();
            return nullptr;
        }
        f.deleteFile();
        auto stream = f.createOutputStream();
        if (stream == nullptr)
        {
            err = "Cannot write to " + f.getFullPathName() + ". Check the folder permissions and free disk space.";
            return nullptr;
        }
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), rate.load(), 1, 24, {}, 0));
        if (w == nullptr)
        {
            err = "The WAV writer could not be created.";
            return nullptr;
        }
        stream.release();
        return std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), writerThread, (int) (rate.load() * 10.0));
    };

    juce::String err;
    auto p = makeWriter (processedFile, err);
    if (p == nullptr)
        return err;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> d;
    if (dry != juce::File())
    {
        d = makeWriter (dry, err);
        if (d == nullptr)
        {
            p.reset();
            processedFile.deleteFile();
            return err;
        }
    }

    interrupted = false;
    recorded = 0;
    dropped = 0;
    procFile = processedFile;
    dryFile = dry;
    {
        const juce::ScopedLock sl (recordLock);
        procWriter = std::move (p);
        dryWriter = std::move (d);
        activeProc = procWriter.get();
        activeDry = dryWriter.get();
    }
    recording = true;
    return {};
}

void LiveEngine::waitForCallbackBoundary()
{
    // After the audio thread can no longer see a writer, make sure a callback that was already running has finished.
    const auto end = juce::Time::getMillisecondCounter() + 100;
    while (inCallback.load() && juce::Time::getMillisecondCounter() < end)
        juce::Thread::sleep (1);
}

void LiveEngine::finishRecording()
{
    if (! recording.exchange (false))
        return;
    activeProc = nullptr;
    activeDry = nullptr;
    waitForCallbackBoundary();
    const juce::ScopedLock sl (recordLock);
    procWriter.reset();     // flushes and closes
    dryWriter.reset();
}

LiveEngine::Take LiveEngine::stopRecording()
{
    Take t;
    if (! recording.load())
        return t;
    t.processed = procFile;
    t.dry = dryFile;
    t.seconds = recordedSeconds();
    t.droppedSamples = dropped.load();
    t.interrupted = interrupted.load();
    finishRecording();
    return t;
}

double LiveEngine::recordedSeconds() const noexcept { return (double) recorded.load() / juce::jmax (1.0, rate.load()); }

// ---- audio thread ---------------------------------------------------------------------------------------------
void LiveEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    struct Guard { std::atomic<bool>& f; explicit Guard (std::atomic<bool>& x) : f (x) { f = true; } ~Guard() { f = false; } } guard (inCallback);

    for (int c = 0; c < numOut; ++c)
        if (out[c] != nullptr)
            juce::FloatVectorOperations::clear (out[c], numSamples);   // outputs are summed with other callbacks

    if (! isRunning.load() || numIn < 1 || in[0] == nullptr || numSamples <= 0)
        return;

    // new chain from the UI? keep only the newest, return the others
    Chain* newest = nullptr;
    while (auto* c = incoming->pop())
    {
        if (newest != nullptr)
            graveyard->push (newest);
        newest = c;
    }
    if (newest != nullptr)
    {
        if (fading != nullptr)
        {
            graveyard->push (fading);     // an earlier crossfade is cut short
            fading = nullptr;
        }
        if (current->stages.empty() && newest->stages.empty())
        {
            graveyard->push (current);    // nothing to crossfade between: stay a bit-exact pass-through
            current = newest;
        }
        else
        {
            fading = current;
            current = newest;
            fadeLeft = juce::jmax (64, (int) (rate.load() * 0.010));
        }
    }

    const float gain = micMuted.load() ? 0.0f : juce::Decibels::decibelsToGain (gainDb.load());
    const float rawGain = juce::Decibels::decibelsToGain (gainDb.load());
    const bool mon = monitor.load();
    const float vol = volume.load();
    const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);
    const float relCoef = 1.0f - std::exp (-1.0f / (float) (0.1 * rate.load()));
    const int fbWindow = juce::jmax (1, (int) (rate.load() * 0.1));
    auto* pw = activeProc.load();
    auto* dw = activeDry.load();
    const int spc = liveScope.samplesPerColumn();

    for (int pos = 0; pos < numSamples; pos += maxBlock)
    {
        const int n = juce::jmin (maxBlock, numSamples - pos);
        const float* src = in[0] + pos;
        float* dry = dryBuf.data();
        float* a = wetA.data();

        float pk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = std::isfinite (src[i]) ? src[i] : 0.0f;
            const float g = x * rawGain;
            pk = juce::jmax (pk, std::abs (g));
            dry[i] = x * gain;
        }
        // input meter (before mute, so the user sees the microphone is alive)
        float prev = inPeak.load (std::memory_order_relaxed);
        while (pk > prev && ! inPeak.compare_exchange_weak (prev, pk)) {}
        if (pk >= 0.99f)
            clipped = true;

        // feedback guard works on the level that would be heard
        if (mon)
        {
            for (int i = 0; i < n; ++i)
            {
                fbSumSq += (double) dry[i] * dry[i];
                fbPeak = juce::jmax (fbPeak, std::abs (dry[i]));
                if (++fbCount >= fbWindow)
                {
                    const float rms = (float) std::sqrt (fbSumSq / fbCount);
                    const bool toneLike = rms > 0.12f && fbPeak < 2.0f * rms;
                    fbRun = toneLike ? fbRun + 1 : 0;
                    fbSumSq = 0.0; fbPeak = 0.0f; fbCount = 0;
                    if (fbRun >= 8)
                    {
                        feedback = true;
                        monitor = false;
                    }
                }
            }
        }
        else
        {
            fbSumSq = 0.0; fbPeak = 0.0f; fbCount = 0; fbRun = 0;
        }

        if (dw != nullptr)
        {
            const float* chans[1] = { dry };
            if (! dw->write (chans, n))
                dropped += n;
        }

        // effects chain, crossfading from the previous chain after an update
        juce::FloatVectorOperations::copy (a, dry, n);
        current->process (a, n);
        if (fading != nullptr)
        {
            float* b = wetB.data();
            juce::FloatVectorOperations::copy (b, dry, n);
            fading->process (b, n);
            const int total = juce::jmax (64, (int) (rate.load() * 0.010));
            for (int i = 0; i < n; ++i)
            {
                const float t = fadeLeft > 0 ? juce::jlimit (0.0f, 1.0f, 1.0f - (float) fadeLeft / (float) total) : 1.0f;
                a[i] = b[i] * (1.0f - t) + a[i] * t;
                if (fadeLeft > 0) --fadeLeft;
            }
            if (fadeLeft <= 0)
            {
                graveyard->push (fading);
                fading = nullptr;
            }
        }

        // output protection: instant-attack peak limiter, never above the ceiling; exact no-op below it
        float outPk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float x = std::isfinite (a[i]) ? a[i] : 0.0f;
            const float mag = std::abs (x);
            const float need = mag > ceiling ? ceiling / mag : 1.0f;
            limiterGain = need < limiterGain ? need : limiterGain + (1.0f - limiterGain) * relCoef;
            limiterGain = juce::jmin (limiterGain, need < 1.0f ? need : 1.0f);
            x *= limiterGain;
            a[i] = x;
            outPk = juce::jmax (outPk, std::abs (x));

            scopeLo = juce::jmin (scopeLo, x);
            scopeHi = juce::jmax (scopeHi, x);
            if (++scopeCount >= spc)
            {
                liveScope.push (scopeLo, scopeHi);
                scopeLo = scopeHi = 0.0f;
                scopeCount = 0;
            }
        }
        prev = outPeak.load (std::memory_order_relaxed);
        while (outPk > prev && ! outPeak.compare_exchange_weak (prev, outPk)) {}

        if (pw != nullptr)
        {
            const float* chans[1] = { a };
            if (pw->write (chans, n))
                recorded += n;
            else
                dropped += n;
        }

        if (mon)
            for (int c = 0; c < numOut; ++c)
                if (out[c] != nullptr)
                    for (int i = 0; i < n; ++i)
                        out[c][pos + i] = a[i] * vol;
    }
}
}
