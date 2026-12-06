#include <juce_core/juce_core.h>
#include "Storage/Schema.h"
#include "Library/EffectsJson.h"
#include "Library/PresetStore.h"
#include "Projects/ProjectStore.h"
#include "Projects/Recovery.h"
#include "Effects/VoicePreset.h"

using namespace amm;

struct StorageTests : public juce::UnitTest
{
    StorageTests() : juce::UnitTest ("Storage", "AllyMagicMic") {}
    void expectAt (int line, bool c, const juce::String& m = {}) { expect (c, "line " + juce::String (line) + " " + m); }
#define expect(...) expectAt (__LINE__, __VA_ARGS__)

    static EffectsSettings randomSettings (juce::Random& rnd)
    {
        EffectsSettings fx;
        for (int i = 0; i < numEffects; ++i)
        {
            const auto id = (EffectId) i;
            fx.setEnabled (id, rnd.nextBool());
            fx.setBypassed (id, rnd.nextInt (4) == 0);
            const auto& info = infoFor (id);
            for (int p = 0; p < (int) info.params.size(); ++p)
                fx.set (id, p, info.params[(size_t) p].min + rnd.nextFloat() * (info.params[(size_t) p].max - info.params[(size_t) p].min));
        }
        for (int m = 0; m < 12; ++m)
            fx.move ((EffectId) (1 + rnd.nextInt (numEffects - 1)), rnd.nextBool() ? 1 : -1);
        return fx;
    }

    void runTest() override
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("amm-storage-" + juce::Uuid().toString());
        root.createDirectory();

        // ------------------------------------------------------------------------------------------------ database
        beginTest ("database: queries, bound parameters, unicode, nulls, big numbers");
        {
            Database db;
            expect (db.execute ("SELECT 1").isNotEmpty(), "not open yet");
            expect (db.openInMemory().isEmpty() && db.isOpen());
            expect (db.execute ("CREATE TABLE t (id INTEGER PRIMARY KEY, s TEXT, r REAL, n INTEGER)").isEmpty());
            const juce::String evil = "x'); DROP TABLE t;--";
            const juce::String arabic = juce::String (juce::CharPointer_UTF8 ("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 \xf0\x9f\x8e\xa4"));
            expect (db.execute ("INSERT INTO t (s, r, n) VALUES (?1, ?2, ?3)", { evil, 2.5, (juce::int64) 9007199254740993ll }).isEmpty());
            expect (db.execute ("INSERT INTO t (s, r, n) VALUES (?1, ?2, ?3)", { arabic, DbValue::null(), DbValue::null() }).isEmpty());
            juce::String err;
            auto rows = db.query ("SELECT s, r, n FROM t ORDER BY id", {}, &err);
            expect (err.isEmpty() && rows.size() == 2);
            if (rows.size() == 2)
            {
                expect (rows[0].text (0) == evil, "injection text is stored literally");
                expect (std::abs (rows[0].real (1) - 2.5) < 1e-12 && rows[0].integer (2) == 9007199254740993ll);
                expect (rows[1].text (0) == arabic && rows[1].isNull (1) && rows[1].isNull (2));
            }
            expect (db.query ("SELECT count(*) FROM t")[0].integer (0) == 2, "the table is still there");
            expect (db.lastInsertRowId() == 2);
            db.query ("SELEC nonsense", {}, &err);
            expect (err.isNotEmpty());
            expect (db.execute ("INSERT INTO t (id) VALUES (1)").isNotEmpty(), "constraint violations come back as messages");
            expect (db.execute ("INSERT INTO t (id) VALUES (?1, ?2)", { 1 }).isNotEmpty());
            db.close();
            expect (! db.isOpen() && db.query ("SELECT 1", {}, &err).empty() && err.isNotEmpty());
        }

        beginTest ("database: transactions commit, roll back and nest");
        {
            Database db;
            db.openInMemory();
            db.execute ("CREATE TABLE t (v INTEGER)");
            auto count = [&] { return (int) db.query ("SELECT count(*) FROM t")[0].integer (0); };
            expect (db.transaction ([&] { return db.execute ("INSERT INTO t VALUES (1)"); }).isEmpty() && count() == 1);
            expect (db.transaction ([&] { db.execute ("INSERT INTO t VALUES (2)"); return juce::String ("stop"); }) == "stop" && count() == 1, "rolled back");
            expect (db.transaction ([&]
            {
                db.execute ("INSERT INTO t VALUES (3)");
                const auto inner = db.transaction ([&] { db.execute ("INSERT INTO t VALUES (4)"); return juce::String ("inner failed"); });
                expect (inner == "inner failed");
                return juce::String();
            }).isEmpty());
            expect (count() == 2, "only the inner part was undone: " + juce::String (count()));
            expect (db.transaction ([&] { db.execute ("INSERT INTO t VALUES (5)"); return db.execute ("INSERT INTO nope VALUES (1)"); }).isNotEmpty() && count() == 2);
        }

        beginTest ("database: migrations are ordered, repeatable, atomic and refuse newer data");
        {
            Database db;
            db.openInMemory();
            const std::vector<juce::String> m1 = { "CREATE TABLE a (x INTEGER)" };
            expect (db.migrate (m1).isEmpty() && db.userVersion() == 1);
            expect (db.migrate (m1).isEmpty() && db.userVersion() == 1, "running again does nothing");
            const std::vector<juce::String> m2 = { m1[0], "ALTER TABLE a ADD COLUMN y TEXT; CREATE TABLE b (z INTEGER)" };
            expect (db.migrate (m2).isEmpty() && db.userVersion() == 2);
            expect (db.execute ("INSERT INTO a (x, y) VALUES (1, 'ok')").isEmpty() && db.execute ("INSERT INTO b VALUES (1)").isEmpty());
            const std::vector<juce::String> m3 = { m1[0], m2[1], "CREATE TABLE c (q INTEGER); CREATE TABLE a (dup INTEGER)" };
            const auto err = db.migrate (m3);
            expect (err.contains ("version 3"), err);
            expect (db.userVersion() == 2 && db.query ("SELECT count(*) FROM sqlite_master WHERE name = 'c'")[0].integer (0) == 0, "a failed migration leaves no trace");
            expect (db.migrate ({ m1[0] }).contains ("newer version"), "data from a newer app is refused");
        }

        beginTest ("database: files persist; damaged and unwritable locations are reported");
        {
            const auto f = root.getChildFile ("db/app.db");
            {
                Database db;
                expect (openAppDatabase (db, f).isEmpty() && db.userVersion() == (int) schemaMigrations().size());
                db.execute ("INSERT INTO favourites VALUES ('x')");
            }
            {
                Database db;
                expect (openAppDatabase (db, f).isEmpty());
                expect (db.query ("SELECT count(*) FROM favourites")[0].integer (0) == 1, "the data survived a restart");
            }
            const auto junk = root.getChildFile ("junk.db");
            junk.replaceWithText (juce::String::repeatedString ("this is definitely not a database file. ", 100));
            Database bad;
            const auto e1 = openAppDatabase (bad, junk);
            expect (e1.isNotEmpty() && ! bad.isOpen(), e1);
            expect (junk.loadFileAsString().startsWith ("this is definitely"), "a damaged file is never overwritten");
            Database nowhere;
            expect (openAppDatabase (nowhere, juce::File ("/proc/nope/app.db")).isNotEmpty());
        }

        // ------------------------------------------------------------------------------------------ effects json
        beginTest ("effects json: round trip is exact for random chains and every built-in preset");
        {
            juce::Random rnd (42);
            for (int i = 0; i < 200; ++i)
            {
                const auto fx = randomSettings (rnd);
                const auto back = effectsjson::fromJson (effectsjson::toJson (fx));
                expect (back.has_value() && *back == fx, "round " + juce::String (i));
            }
            for (auto& p : presets::all())
            {
                const auto fx = p.toEffects();
                const auto back = effectsjson::fromJson (effectsjson::toJson (fx));
                expect (back.has_value() && *back == fx, p.name);
            }
        }

        beginTest ("effects json: tolerant of old, partial, hostile and malformed input");
        {
            juce::String err;
            expect (! effectsjson::fromJson ("not json at all {", &err).has_value() && err.isNotEmpty());
            expect (! effectsjson::fromJson ("[1,2,3]", &err).has_value() && err.isNotEmpty());
            expect (! effectsjson::fromJson ("42", &err).has_value());
            auto r = effectsjson::fromJson ("{}");
            expect (r.has_value() && *r == EffectsSettings(), "an empty object is the default chain");
            r = effectsjson::fromJson ("{\"effects\":{\"reverb\":{\"enabled\":true,\"values\":[99999,-5,\"x\",null,1e400]},\"hologram\":{\"enabled\":true},\"eq\":5}}");
            expect (r.has_value() && r->state (EffectId::reverb).enabled && ! r->state (EffectId::eq).enabled);
            if (r.has_value())
            {
                const auto& info = infoFor (EffectId::reverb);
                for (int p = 0; p < (int) info.params.size(); ++p)
                    expect (r->get (EffectId::reverb, p) >= info.params[(size_t) p].min && r->get (EffectId::reverb, p) <= info.params[(size_t) p].max, "clamped " + juce::String (p));
                expect (std::abs (r->get (EffectId::reverb, fxp::revSize) - infoFor (EffectId::reverb).params[0].max) < 1e-3f, "huge values clamp to the maximum");
                expect (std::abs (r->get (EffectId::reverb, fxp::revDecay) - infoFor (EffectId::reverb).params[1].min) < 1e-3f);
                expect (juce::approximatelyEqual (r->get (EffectId::reverb, fxp::revDamping), infoFor (EffectId::reverb).params[2].def), "text and null leave the default");
            }
            const auto good = effectsjson::toJson (EffectsSettings());
            auto def = effectsjson::fromJson (good);
            auto order = [] (const juce::String& list) { return "{\"order\":" + list + "}"; };
            for (auto bad : { order ("[\"eq\",\"pitch\",\"noiseReduction\",\"gate\",\"compressor\",\"distortion\",\"chorus\",\"delay\",\"reverb\"]"),
                              order ("[\"pitch\",\"pitch\",\"gate\",\"compressor\",\"distortion\",\"chorus\",\"delay\",\"reverb\",\"eq\"]"),
                              order ("[\"pitch\",\"eq\"]"), order ("\"pitch\""), order ("[1,2,3,4,5,6,7,8,9]") })
            {
                auto x = effectsjson::fromJson (bad);
                expect (x.has_value() && x->order == def->order, "invalid order falls back: " + bad.substring (0, 40));
            }
            auto swapped = effectsjson::fromJson (order ("[\"pitch\",\"reverb\",\"eq\",\"noiseReduction\",\"gate\",\"compressor\",\"distortion\",\"chorus\",\"delay\"]"));
            expect (swapped.has_value() && swapped->order[1] == EffectId::reverb, "a valid order is honoured");
        }

        // -------------------------------------------------------------------------------------------- presets
        beginTest ("presets: built-ins first, create/read/update, validation");
        {
            Database db;
            openAppDatabase (db, root.getChildFile ("p1.db"));
            PresetStore s (db);
            auto all = s.all();
            expect (all.size() == presets::all().size() && all.front().builtIn && all.front().id == presets::all().front().id);
            juce::Random rnd (7);
            const auto fx = randomSettings (rnd);
            juce::String id;
            expect (s.create ("  My Voice  ", "  a note ", fx, &id).wasOk() && id.isNotEmpty());
            auto e = s.find (id);
            expect (e.has_value() && ! e->builtIn && e->name == "My Voice" && e->description == "a note" && e->fx == fx, "stored exactly, text trimmed");
            expect (s.all().back().id == id && s.userPresetCount() == 1);
            const auto fx2 = randomSettings (rnd);
            expect (s.updateEffects (id, fx2).wasOk() && s.find (id)->fx == fx2);
            expect (s.setDescription (id, "new").wasOk() && s.find (id)->description == "new");
            expect (s.setDescription (id, juce::String::repeatedString ("x", 301)).failed());
            expect (s.updateEffects ("no-such-id", fx).failed() && s.setDescription ("no-such-id", "x").failed());
            for (auto bad : { juce::String(), juce::String ("   "), juce::String::repeatedString ("n", 61), juce::String ("a\nb"), juce::String ("my voice"), juce::String ("MY VOICE"), juce::String ("natural"), juce::String ("Natural") })
                expect (s.create (bad, "", fx).failed(), "refused: \"" + bad.substring (0, 12) + "\"");
            expect (s.userPresetCount() == 1, "refused creates leave nothing");
            expect (s.create (juce::String (juce::CharPointer_UTF8 ("\xd8\xb5\xd9\x88\xd8\xaa\xd9\x8a")), "", fx).wasOk(), "any language works");
        }

        beginTest ("presets: rename, duplicate, delete, favourites; built-ins are protected");
        {
            Database db;
            openAppDatabase (db, root.getChildFile ("p2.db"));
            PresetStore s (db);
            const auto builtIn = presets::all().front();
            expect (s.rename (builtIn.id, "Mine").failed() && s.remove (builtIn.id).failed() && s.setDescription (builtIn.id, "x").failed() && s.updateEffects (builtIn.id, {}).failed());
            juce::String dup, dup2;
            expect (s.duplicate (builtIn.id, &dup).wasOk() && s.duplicate (builtIn.id, &dup2).wasOk());
            expect (s.find (dup)->name == builtIn.name + " copy" && s.find (dup2)->name == builtIn.name + " copy 2", s.find (dup2)->name);
            expect (s.find (dup)->fx == builtIn.toEffects() && ! s.find (dup)->builtIn);
            expect (s.rename (dup, "Narrator").wasOk() && s.find (dup)->name == "Narrator");
            expect (s.rename (dup, "NARRATOR").wasOk(), "renaming to the same name in another case is allowed");
            expect (s.rename (dup2, "narrator").failed(), "but not to another preset's name");
            expect (s.rename (dup2, builtIn.name).failed() && s.rename ("nope", "Whatever").failed());
            expect (s.setFavourite (builtIn.id, true).wasOk() && s.setFavourite (dup, true).wasOk());
            expect (s.find (builtIn.id)->favourite && s.find (dup)->favourite && ! s.find (dup2)->favourite);
            expect (s.setFavourite (dup, true).wasOk(), "favouriting twice is harmless");
            expect (s.setFavourite ("nope", true).failed());
            expect (s.remove (dup).wasOk() && ! s.find (dup).has_value());
            expect (db.query ("SELECT count(*) FROM favourites")[0].integer (0) == 1, "deleting a preset removes its favourite");
            expect (s.remove (dup).failed(), "deleting twice is an error, not a crash");
            expect (s.setFavourite (builtIn.id, false).wasOk() && ! s.find (builtIn.id)->favourite);
        }

        beginTest ("presets: survive a restart; the 500 limit; backup and restore");
        {
            const auto f = root.getChildFile ("p3.db");
            juce::Random rnd (9);
            const auto fx = randomSettings (rnd);
            juce::String id;
            {
                Database db; openAppDatabase (db, f);
                PresetStore s (db);
                s.create ("Persisted", "d", fx, &id);
                s.setFavourite (id, true);
            }
            Database db; openAppDatabase (db, f);
            PresetStore s (db);
            auto e = s.find (id);
            expect (e.has_value() && e->fx == fx && e->favourite && e->description == "d", "after reopening");

            const auto backup = root.getChildFile ("backup/presets.json");
            expect (s.exportToFile (backup).wasOk() && backup.existsAsFile());
            Database db2; db2.openInMemory(); db2.migrate (schemaMigrations());
            PresetStore s2 (db2);
            int n = 0;
            expect (s2.importFromFile (backup, &n).wasOk() && n == 1);
            auto imported = s2.all().back();
            expect (imported.name == "Persisted" && imported.fx == fx && imported.description == "d");
            expect (s2.importFromFile (backup, &n).wasOk() && s2.userPresetCount() == 2 && s2.all().back().name == "Persisted copy", "importing never overwrites");

            const auto notBackup = root.getChildFile ("other.json");
            for (auto text : { juce::String ("garbage {"), juce::String ("{\"format\":\"something else\",\"presets\":[]}"), juce::String ("{\"format\":\"AllyMagicMic.presets\",\"presets\":[]}"),
                               juce::String ("{\"format\":\"AllyMagicMic.presets\",\"presets\":[1,2,\"x\"]}") })
            {
                notBackup.replaceWithText (text);
                expect (s2.importFromFile (notBackup, &n).failed() && n == 0 && s2.userPresetCount() == 2, text.substring (0, 30));
            }
            expect (s2.importFromFile (root.getChildFile ("missing.json")).failed());

            Database big; big.openInMemory(); big.migrate (schemaMigrations());
            PresetStore s3 (big);
            expect (big.transaction ([&] { for (int i = 0; i < PresetStore::maxUserPresets; ++i) if (s3.create ("Preset " + juce::String (i), "", fx).failed()) return juce::String ("failed"); return juce::String(); }).isEmpty());
            expect (s3.userPresetCount() == 500 && s3.create ("One too many", "", fx).failed(), "limit enforced");
            expect (s3.importFromFile (backup).failed() && s3.userPresetCount() == 500, "an import over the limit adds nothing");
            expect (s3.all().size() == presets::all().size() + 500);
        }

        // -------------------------------------------------------------------------------------------- projects
        beginTest ("projects: create, validate names, folders are never shared");
        {
            Database db; openAppDatabase (db, root.getChildFile ("pr1.db"));
            const auto projects = root.getChildFile ("Projects");
            ProjectStore s (db, projects);
            juce::String a, b, c;
            expect (s.create ("My Podcast", &a).wasOk());
            const auto pa = s.find (a);
            expect (pa.has_value() && pa->folder.isDirectory() && pa->folder.getParentDirectory() == projects && pa->name == "My Podcast" && ! pa->trashed);
            for (auto bad : { juce::String(), juce::String ("   "), juce::String ("!!!"), juce::String::repeatedString ("n", 81), juce::String ("two\nlines"), juce::String ("my podcast") })
                expect (s.create (bad).failed(), "refused: \"" + bad.substring (0, 12) + "\"");
            expect (s.list().size() == 1);
            expect (s.create (juce::String (juce::CharPointer_UTF8 ("\xd9\x85\xd8\xb4\xd8\xb1\xd9\x88\xd8\xb9")), &b).wasOk() && s.find (b)->folder.isDirectory(), "a name in another script works");
            auto existing = projects.getChildFile ("Taken");
            existing.createDirectory();
            existing.getChildFile ("precious.wav").replaceWithText ("keep me");
            expect (s.create ("Taken", &c).wasOk());
            expect (s.find (c)->folder != existing && existing.getChildFile ("precious.wav").loadFileAsString() == "keep me", "an existing folder is never reused");
            expect (s.create ("A/B:C", nullptr).wasOk() && s.create ("A_B_C", nullptr).wasOk(), "names that sanitise alike still get separate folders");
            std::set<juce::String> folders;
            for (auto& p : s.list()) folders.insert (p.folder.getFullPathName());
            expect (folders.size() == s.list().size());
        }

        beginTest ("projects: recent order, open, rename, notes, missing folder");
        {
            Database db; openAppDatabase (db, root.getChildFile ("pr2.db"));
            ProjectStore s (db, root.getChildFile ("Projects2"));
            juce::String a, b;
            s.create ("First", &a); juce::Thread::sleep (5); s.create ("Second", &b);
            expect (s.list()[0].id == b, "newest first");
            juce::Thread::sleep (5);
            Project opened;
            expect (s.open (a, &opened).wasOk() && opened.id == a && s.list()[0].id == a, "opening moves a project to the top");
            expect (s.rename (a, "Second").failed() && s.rename (a, "First renamed").wasOk() && s.find (a)->name == "First renamed");
            expect (s.rename (a, "FIRST RENAMED").wasOk(), "renaming to its own name in another case");
            expect (s.rename ("nope", "X").failed());
            expect (s.setNotes (a, "some notes").wasOk() && s.find (a)->notes == "some notes");
            expect (s.setNotes (a, juce::String::repeatedString ("x", 2001)).failed());
            s.find (a)->folder.deleteRecursively();
            expect (s.open (a).wasOk() && s.find (a)->folder.isDirectory(), "a deleted folder is recreated on open");
            expect (s.open ("nope").failed());
        }

        beginTest ("projects: trash, restore with a name clash, permanent delete is guarded");
        {
            Database db; openAppDatabase (db, root.getChildFile ("pr3.db"));
            ProjectStore s (db, root.getChildFile ("Projects3"));
            juce::String a;
            s.create ("Show", &a);
            const auto folder = s.find (a)->folder;
            folder.getChildFile ("take.wav").replaceWithText ("x");
            expect (s.deletePermanently (a).failed(), "must be in the trash first");
            expect (s.moveToTrash (a).wasOk() && s.list().empty() && s.list (true).size() == 1 && folder.isDirectory(), "trashing keeps the files");
            expect (s.moveToTrash (a).failed() && s.open (a).failed());
            juce::String b;
            expect (s.create ("Show", &b).wasOk(), "the name is free again while the first is in the trash");
            expect (s.restore (a).wasOk() && s.find (a)->name != "Show" && s.find (a)->name.contains ("restored") && ! s.find (a)->trashed, s.find (a)->name);
            expect (s.restore (a).failed());
            s.moveToTrash (a);
            const auto r = s.deletePermanently (a);
            if (r.wasOk())
                expect (! s.find (a).has_value() && ! folder.exists(), "gone from the list and the disk");
            else
                expect (s.find (a).has_value() && folder.isDirectory(), "if the recycle bin is unavailable, nothing is half-deleted: " + r.getErrorMessage());
            logMessage ("deletePermanently on this machine: " + (r.wasOk() ? juce::String ("moved to the recycle bin") : r.getErrorMessage()));
        }

        beginTest ("projects: files in a project, import, remove, path guards");
        {
            Database db; openAppDatabase (db, root.getChildFile ("pr4.db"));
            ProjectStore s (db, root.getChildFile ("Projects4"));
            juce::String a, b;
            s.create ("One", &a); s.create ("Two", &b);
            const auto folder = s.find (a)->folder;
            const auto older = folder.getChildFile ("older.wav"), newer = folder.getChildFile ("newer.flac");
            older.replaceWithText ("1"); older.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::hours (3));
            newer.replaceWithText ("22");
            folder.getChildFile ("notes.txt").replaceWithText ("not audio");
            folder.getChildFile (".hidden.wav").replaceWithText ("hidden");
            auto items = s.items (a);
            expect (items.size() == 2 && items[0].file == newer && items[1].file == older && items[0].bytes == 2, "audio only, newest first");
            const auto outside = root.getChildFile ("outside.wav");
            outside.replaceWithText ("outside");
            juce::File copy;
            expect (s.importFile (a, outside, &copy).wasOk() && copy.getParentDirectory() == folder && copy.loadFileAsString() == "outside" && outside.existsAsFile(), "a copy, the source stays");
            expect (s.importFile (a, outside, &copy).wasOk() && copy.getFileName() != "outside.wav" && s.items (a).size() == 4, "no overwrite");
            expect (s.importFile (a, root.getChildFile ("missing.wav")).failed());
            const auto txt = root.getChildFile ("a.txt"); txt.replaceWithText ("x");
            expect (s.importFile (a, txt).failed() && s.importFile ("nope", outside).failed());
            const auto other = s.find (b)->folder.getChildFile ("theirs.wav"); other.replaceWithText ("theirs");
            expect (s.removeItem (a, other).failed() && other.existsAsFile(), "a file of another project is protected");
            expect (s.removeItem (a, outside).failed() && outside.existsAsFile());
            expect (s.removeItem (a, folder.getChildFile ("../Two/theirs.wav")).failed() && other.existsAsFile(), "path tricks are refused");
            expect (s.removeItem (a, folder.getChildFile ("notes.txt")).failed(), "only audio files");
            const auto rr = s.removeItem (a, older);
            expect (rr.wasOk() ? ! older.exists() : older.existsAsFile(), "removed to the recycle bin, or not at all");
            expect (s.projectContaining (folder.getChildFile ("newer.flac")).has_value() && s.projectContaining (folder.getChildFile ("newer.flac"))->id == a);
            expect (! s.projectContaining (outside).has_value());
        }

        beginTest ("projects: survive a restart; a closed database fails politely");
        {
            const auto f = root.getChildFile ("pr5.db");
            juce::String id;
            {
                Database db; openAppDatabase (db, f);
                ProjectStore s (db, root.getChildFile ("Projects5"));
                s.create ("Persisted project", &id);
                s.setNotes (id, "kept");
            }
            Database db; openAppDatabase (db, f);
            ProjectStore s (db, root.getChildFile ("Projects5"));
            expect (s.find (id).has_value() && s.find (id)->notes == "kept" && s.find (id)->folder.isDirectory());
            db.close();
            expect (s.create ("After close").failed() && s.list().empty() && ! s.find (id).has_value() && s.open (id).failed());
            PresetStore ps (db);
            expect (ps.create ("x", "", EffectsSettings()).failed() && ps.setFavourite ("natural", true).failed());
        }

        // -------------------------------------------------------------------------------------------- recovery
        beginTest ("recovery: a complete copy is offered back; partial or damaged copies never are");
        {
            RecoveryStore r (root.getChildFile ("recovery"));
            expect (! r.pending().has_value() && ! r.loadAudio().has_value());
            juce::AudioBuffer<float> b (1, 44100);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (i * 0.05));
            expect (r.save (b, 44100.0, "My take", "/some/where.wav").isEmpty());
            auto info = r.pending();
            expect (info.has_value() && info->name == "My take" && info->sourcePath == "/some/where.wav" && std::abs (info->seconds - 1.0) < 1e-3 && std::abs (info->sampleRate - 44100.0) < 0.5);
            expect (info.has_value() && std::abs ((juce::Time::getCurrentTime() - info->saved).inSeconds()) < 60.0);
            auto audio = r.loadAudio();
            expect (audio.has_value() && audio->getNumSamples() == b.getNumSamples());
            if (audio.has_value())
            {
                float worst = 0.0f;
                for (int i = 0; i < b.getNumSamples(); ++i) worst = juce::jmax (worst, std::abs (audio->getSample (0, i) - b.getSample (0, i)));
                expect (worst < 2.0e-4f, "16-bit accuracy: " + juce::String (worst));
            }
            juce::AudioBuffer<float> b2 (1, 22050);
            b2.clear();
            expect (r.save (b2, 22050.0, "Newer", "").isEmpty() && r.pending()->name == "Newer" && r.loadAudio()->getNumSamples() == 22050, "a newer save replaces the older");
            expect (! r.save (juce::AudioBuffer<float>(), 44100.0, "x", "").isEmpty() && r.pending()->name == "Newer", "an empty buffer is refused and keeps the last copy");

            const auto dir = root.getChildFile ("recovery");
            const auto wav = dir.getChildFile ("editor-session.wav"), json = dir.getChildFile ("editor-session.json");
            r.save (b, 44100.0, "Full", "");
            const auto full = wav.getSize();
            { juce::FileOutputStream t (wav); t.setPosition (0); t.truncate(); juce::MemoryBlock half ((size_t) full / 2); t.write (half.getData(), half.getSize()); }
            expect (! r.pending().has_value(), "a truncated audio file is not offered");
            r.save (b, 44100.0, "Full", "");
            json.replaceWithText ("{ broken");
            expect (! r.pending().has_value(), "a damaged description is not offered");
            r.save (b, 44100.0, "Full", "");
            wav.deleteFile();
            expect (! r.pending().has_value(), "description without audio is not offered");
            r.save (b, 44100.0, "Full", "");
            json.deleteFile();
            expect (! r.pending().has_value(), "audio without description (a crash mid-save) is not offered");
            r.save (b, 44100.0, "Full", "");
            r.clear();
            expect (! r.pending().has_value() && ! wav.existsAsFile() && ! json.existsAsFile());
            r.clear();      // clearing nothing is fine
            expect (RecoveryStore (juce::File ("/proc/nope")).save (b, 44100.0, "x", "").isNotEmpty(), "an unwritable folder is reported");
        }

        root.deleteRecursively();
    }
};
static StorageTests storageTests;
