#include <juce_gui_basics/juce_gui_basics.h>
#include <random>
#include "App/MainComponent.h"
#include "UI/AmmLookAndFeel.h"
#include "Speech/Script.h"
#include "Library/EffectsJson.h"

using namespace amm;

struct HardeningTests : public juce::UnitTest
{
    HardeningTests() : juce::UnitTest ("Hardening", "AllyMagicMic") {}
    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    // ---------------------------------------------------------------------------------------- UI audit
    static bool isInteractive (juce::Component* c)
    {
        return dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr
            || dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<juce::TextEditor*> (c) != nullptr
            || dynamic_cast<juce::ListBox*> (c) != nullptr;
    }

    static juce::String describe (juce::Component* c)
    {
        juce::String t = juce::String (typeid (*c).name()) + " \"" + c->getName() + "\"";
        if (auto* b = dynamic_cast<juce::Button*> (c)) t << " text=\"" << b->getButtonText() << "\"";
        return t + " at " + c->getBounds().toString();
    }

    static void collect (juce::Component* root, std::vector<juce::Component*>& out)
    {
        for (auto* child : root->getChildren())
        {
            if (! child->isVisible()) continue;
            if (isInteractive (child) && ! child->getBounds().isEmpty()) out.push_back (child);
            collect (child, out);
        }
    }

    static juce::String accessibleName (juce::Component* c)
    {
        juce::String n = c->getTitle();
        if (n.isEmpty())
            if (auto* h = c->getAccessibilityHandler()) n = h->getTitle();
        if (n.isEmpty())
            if (auto* b = dynamic_cast<juce::Button*> (c)) n = b->getButtonText();
        return n.trim();
    }

    void auditPages (int width, int height, bool strict, juce::StringArray& problems)
    {
        auto& laf = juce::LookAndFeel::getDefaultLookAndFeel();
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-audit-" + juce::Uuid().toString());
        AppSettings settings (root.getChildFile ("settings"));
        settings.setProjectsRoot (root.getChildFile ("Projects"));
        settings.setRecordingsDirectory (root.getChildFile ("Recordings"));
        AudioDeviceService audio (false);
        MainComponent main (settings, audio);
        main.setSize (width, height);
        for (const auto& info : allPages())
        {
            main.showPage (info.page);
            pump (150);
            std::vector<juce::Component*> found;
            collect (&main, found);
            for (auto* c : found)
            {
                const auto where = juce::String (info.title) + " @" + juce::String (width) + "x" + juce::String (height) + ": ";
                if (accessibleName (c).isEmpty())
                    problems.add (where + "no accessible name: " + describe (c));
                if (! strict)
                    continue;
                if (dynamic_cast<juce::ListBox*> (c) != nullptr || dynamic_cast<juce::TextEditor*> (c) != nullptr)
                    continue;
                if (c->getHeight() < 22 || c->getWidth() < 22)
                    problems.add (where + "too small to click: " + describe (c));
                if (auto* tb = dynamic_cast<juce::TextButton*> (c))
                {
                    const auto text = tb->getButtonText();
                    juce::GlyphArrangement glyphs;
                    glyphs.addLineOfText (laf.getTextButtonFont (*tb, tb->getHeight()), text, 0.0f, 0.0f);
                    const float w = glyphs.getBoundingBox (0, -1, true).getWidth();
                    if (text.isNotEmpty() && w + 8.0f > (float) tb->getWidth())
                        problems.add (where + "label is cut off (" + juce::String (w, 0) + " px of text in " + juce::String (tb->getWidth()) + " px): " + describe (c));
                }
            }
        }
        root.deleteRecursively();
    }

    // ---------------------------------------------------------------------------------------- fuzz helpers
    static juce::String randomText (std::mt19937& rng, int maxLen)
    {
        static const juce::juce_wchar pieces[] = { 'a', 'Z', '0', ' ', '\n', '\r', '\t', '.', '!', '?', '"', '\'', '\\', '/', ':', '*', '<', '>', '|', '{', '}', '[', ']', ',',
                                                   0x0627, 0x0644, 0x4e2d, 0x1F3A4, 0x00e9, 0x200f, 0x202e, 0x0301, 0x3000, 0xfffd, 0 };
        const int n = (int) (rng() % (unsigned) (maxLen + 1));
        juce::String s;
        for (int i = 0; i < n; ++i)
        {
            const auto ch = pieces[rng() % (sizeof (pieces) / sizeof (pieces[0]))];
            if (ch != 0) s += juce::String::charToString (ch);
        }
        return s;
    }

    void runTest() override
    {
        AmmLookAndFeel laf;
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-hardening-" + juce::Uuid().toString());
        root.createDirectory();

        beginTest ("every control on every page has a name a screen reader can announce");
        {
            juce::StringArray problems;
            auditPages (1280, 860, false, problems);
            for (auto& p : problems) logMessage (p);
            expect (problems.isEmpty(), juce::String (problems.size()) + " unnamed controls (listed in the log)");
        }

        beginTest ("at the default size no control is too small to click and no button label is cut off");
        {
            juce::StringArray problems;
            auditPages (1280, 860, true, problems);
            for (auto& p : problems) logMessage (p);
            expect (problems.isEmpty(), juce::String (problems.size()) + " layout problems (listed in the log)");
        }

        beginTest ("at a small window (900 x 640) labels are still readable and controls still clickable");
        {
            juce::StringArray problems;
            auditPages (900, 640, true, problems);
            for (auto& p : problems) logMessage (p);
            expect (problems.isEmpty(), juce::String (problems.size()) + " layout problems at 900x640 (listed in the log)");
        }

        // ------------------------------------------------------------------------------------------ fuzz
        beginTest ("fuzz: damaged audio files never crash and never produce a clip with impossible values");
        {
            juce::AudioBuffer<float> b (1, 4410);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.3f * (float) std::sin (i * 0.1));
            const auto good = root.getChildFile ("good.wav");
            clipio::writeWav (good, b, 44100.0, 24);
            juce::MemoryBlock bytes;
            good.loadFileAsData (bytes);
            std::mt19937 rng (1234);
            int loaded = 0, refused = 0;
            for (int i = 0; i < 300; ++i)
            {
                juce::MemoryBlock m (bytes);
                const int mode = i % 4;
                if (mode == 0) m.setSize (rng() % (m.getSize() + 1), false);                               // truncated anywhere
                else if (mode == 1) for (int k = 0; k < 1 + (int) (rng() % 8); ++k) static_cast<unsigned char*> (m.getData())[rng() % m.getSize()] = (unsigned char) rng();   // random bytes
                else if (mode == 2) for (size_t k = 0; k < 44; ++k) static_cast<unsigned char*> (m.getData())[k] = (unsigned char) rng();                            // ruined header
                else { for (size_t k = 0; k < m.getSize(); ++k) static_cast<unsigned char*> (m.getData())[k] = (unsigned char) rng(); }                           // pure noise
                const auto f = root.getChildFile ("fuzz" + juce::String (i) + ".wav");
                f.replaceWithData (m.getData(), m.getSize());
                const auto r = clipio::load (f);
                if (r.clip.has_value())
                {
                    ++loaded;
                    const auto& a = r.clip->audio;
                    bool sane = a.getNumChannels() == 1 && a.getNumSamples() >= 0 && r.clip->sampleRate > 0.0 && r.clip->sampleRate < 1.0e7;
                    for (int s = 0; s < a.getNumSamples() && sane; ++s)
                        sane = std::isfinite (a.getSample (0, s));
                    expect (sane, "a clip loaded from damaged file " + juce::String (i) + " has non-finite samples or a bad rate");
                }
                else
                {
                    ++refused;
                    expect (r.error.isNotEmpty(), "a refused file must say why");
                }
                f.deleteFile();
            }
            logMessage ("damaged audio files: " + juce::String (loaded) + " opened (partly or fully), " + juce::String (refused) + " refused");
            expect (loaded + refused == 300);
        }

        beginTest ("fuzz: damaged voice backups and effect JSON are refused or cleaned, never crash, never store garbage");
        {
            Database db; openAppDatabase (db, root.getChildFile ("fuzz.db"));
            PresetStore store (db);
            store.create ("Seed", "d", EffectsSettings(), nullptr);
            const auto backup = root.getChildFile ("seed-backup.json");
            store.exportToFile (backup);
            const auto text = backup.loadFileAsString();
            std::mt19937 rng (99);
            int accepted = 0;
            for (int i = 0; i < 400; ++i)
            {
                auto s = text;
                const int edits = 1 + (int) (rng() % 6);
                for (int k = 0; k < edits; ++k)
                {
                    const int pos = (int) (rng() % (unsigned) juce::jmax (1, s.length()));
                    switch (rng() % 4)
                    {
                        case 0: s = s.substring (0, pos); break;
                        case 1: s = s.replaceSection (pos, 1, randomText (rng, 3)); break;
                        case 2: s = s.substring (0, pos) + s.substring (juce::jmin (s.length(), pos + 1 + (int) (rng() % 20))); break;
                        default: s = s.replaceSection (pos, 0, juce::String ((int) (rng() % 100000)) + ","); break;
                    }
                }
                const auto f = root.getChildFile ("fuzz-backup.json");
                f.replaceWithText (s);
                int n = 0;
                const auto before = store.userPresetCount();
                const auto r = store.importFromFile (f, &n);
                if (r.wasOk()) ++accepted;
                else expect (n == 0 && store.userPresetCount() == before, "a refused backup changed the library");
                (void) effectsjson::fromJson (s);
                for (const auto& e : store.all())
                {
                    expect (validateOk (e), "stored preset is valid: " + e.name);
                    if (! validateOk (e)) return;
                }
                if (store.userPresetCount() > 60) break;
            }
            logMessage ("mutated backups accepted: " + juce::String (accepted));
        }

        beginTest ("fuzz: odd project and voice names (right-to-left marks, emoji, path characters, line breaks) cannot escape the folder or crash");
        {
            Database db; openAppDatabase (db, root.getChildFile ("fuzz2.db"));
            const auto projectsRoot = root.getChildFile ("FuzzProjects");
            ProjectStore store (db, projectsRoot);
            PresetStore presets (db);
            std::mt19937 rng (7);
            int made = 0;
            for (int i = 0; i < 400; ++i)
            {
                auto projectName = randomText (rng, 90);
                juce::String id;
                if (store.create (projectName, &id).wasOk())
                {
                    ++made;
                    const auto folder = store.find (id)->folder;
                    expect (folder.getParentDirectory() == projectsRoot && folder.isDirectory(), "project folder escaped: " + folder.getFullPathName());
                    expect (store.find (id)->name == projectName.trim(), "name stored as given");
                }
                presets.create (randomText (rng, 70), randomText (rng, 400), EffectsSettings(), nullptr);
            }
            logMessage ("random project names accepted: " + juce::String (made) + " of 400");
            for (auto& child : projectsRoot.findChildFiles (juce::File::findFilesAndDirectories, false))
                expect (child.getParentDirectory() == projectsRoot);
            expect (projectsRoot.getParentDirectory().findChildFiles (juce::File::findFilesAndDirectories, false).size() >= 1);
        }

        beginTest ("fuzz: scripts of random text split without crashing and with consistent counts and ranges");
        {
            std::mt19937 rng (5);
            for (int i = 0; i < 600; ++i)
            {
                const auto text = randomText (rng, 400);
                const auto s = Script::parse (text);
                int lastEnd = 0;
                for (const auto& sentence : s.sentences)
                {
                    expect (sentence.begin >= 0 && sentence.end <= text.length() && sentence.begin <= sentence.end && sentence.begin >= lastEnd - 0, "sentence range inside the text and in order");
                    expect (sentence.text.trim().isNotEmpty(), "no empty sentences");
                    lastEnd = sentence.end;
                }
                expect (s.counts.sentences == (int) s.sentences.size() && s.counts.characters == text.length());
                for (int pos : { -5, 0, text.length() / 2, text.length(), text.length() + 99 })
                {
                    const auto idx = s.sentenceAt (pos);
                    expect (idx >= -1 && idx < (int) s.sentences.size());
                    (void) s.paragraphAt (pos);
                }
            }
        }

        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        root.deleteRecursively();
    }

    static bool validateOk (const PresetEntry& e)
    {
        return e.id.isNotEmpty() && e.name.isNotEmpty() && e.name.length() <= 60 && ! e.name.containsAnyOf ("\n\r");
    }
};
static HardeningTests hardeningTests;
