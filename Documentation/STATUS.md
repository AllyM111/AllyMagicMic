# Status (Milestone 2 + Phase 3 + Live Microphone + Text to Voice + Audio Editor + Voice Library + Projects + Settings + Windows packaging files + hardening pass)

Milestone 1 (shell, dashboard, navigation) and Milestone 2 (Voice Changer: record, import, play, six presets, WAV save/export) are intact
and their tests still pass. Phase 3 turns the Voice Changer into an effects studio. The Live Microphone studio (Milestone 4 page) runs that chain in real time. The Text to Voice page (Milestone 5) turns scripts into narration with eSpeak NG. The Audio Editor (the editing half of Milestone 6) lets you open, select, edit and save audio. The **Voice Library** and **My Projects** pages (the rest of Milestone 6) store your voices and projects in a local SQLite database. The **Settings** page (Milestone 7) holds the audio device choice, folders, start-up page, recovery copies, an audio-load meter and voice backup.

## Phase 3: implemented and tested (Linux, headless)

| Feature | Evidence |
|---|---|
| **Equalizer**: high-pass, low shelf, mid bell, presence bell, high shelf, low-pass; frequency, gain and Q where they apply; bypass; reset | Measured gain at probe frequencies for each band; flat/disabled/bypassed is bit-identical; extreme settings stay stable |
| **Compressor**: threshold, ratio, attack, release, soft knee, make-up; bypass; reset | Static curve matches the maths; reduces the loud/quiet difference; attack lets a transient through and release recovers; knee starts early; no pumping on steady noise; ratio 1 is a true no-op |
| **Reverb**: size, decay (RT60), damping, wet, dry; bypass; reset | Impulse tail decays; decay and size change its length; wet/dry independent and level-calibrated; damping darkens; extremes stay finite and limited |
| **Echo / Delay**: time, feedback, tone, wet, dry; bypass; reset | Echoes land at the set time and fall by the feedback amount; 90 % feedback stays bounded and decays |
| **Chorus**: rate, depth, wet, dry; bypass; reset | Smooth modulation measured; depth 0 does not modulate; extreme rate and depth finite |
| **Distortion / saturation**: drive, intensity, tone, wet, dry; bypass; reset | Creates harmonics, zero drive stays clean, level compensated |
| **Noise gate**: threshold, attack, hold, release, range; bypass; reset | Removes noise between phrases and leaves phrases alone; hold bridges short dips; closing is gradual |
| **Noise reduction**: intensity, sensitivity; bypass; reset (real STFT spectral subtraction, offline, see limits) | Reduces steady noise while keeping speech; intensity scales it; clean signals barely change; cancellable |
| **Pitch / formant** (Milestone 2 engine) is now stage 1 of the chain | Milestone 2 DSP tests unchanged and passing |
| **Effect chain** in the order pitch, EQ, noise reduction, gate, compressor, distortion, chorus, delay, reverb, then an output limiter at -1 dBFS | Order is real (same effects in another order give different audio); each effect has its own On / Bypass; whole-chain bypass is bit-exact |
| **Configurable order**: Earlier / Later buttons on every card. Pitch/formant is fixed first, the limiter fixed last | Moves are always permutations; bounds enforced |
| **Sixteen presets**: the six Milestone 2 presets plus Clean, Studio, Podcast, Warm, Broadcast, Echo, Dreamy, Cinematic, Distorted and Custom Effects, all configuring real parameters | Each preset changes audio measurably (except Natural/Custom, which are exact no-ops); intensity 0 is a bypass for all sixteen |
| **Effects UI**: nine cards, each with name, ACTIVE/BYPASSED/OFF state, On, Bypass, Solo, Reset, Earlier/Later and Settings (one slider per parameter, value and unit shown, tooltips, double-click resets) | Every parameter has a slider mapped to it (tested); panel buttons and sliders drive the real settings; snapshots at 1080 and 760 px |
| **Preview**: original / processed A/B, play, pause, stop, seek, waveform, progress; **Auto preview** re-renders about 0.3 s after a change; **Solo** hears one effect | Auto preview, stale-result protection (saving blocked while stale or in Solo), debounce, solo tested end to end |
| **Original protected**: processing works on a private copy; the original buffer is bit-identical afterwards; saves never overwrite | Tested at engine and page level |
| **Save / Export WAV** of the full chain (24-bit), unique names ("... - Studio Voice custom.wav"), error handling, cancel | Round trips; page output equals engine output exactly |
| **Thread safety**: each job gets a private copy of the settings; the UI never touches audio threads; no shared mutable state | Four concurrent jobs on one input give identical results |
| Hostile input: empty, 1 sample, NaN, infinity, 80x full scale, silence, 8-96 kHz; all parameters at minimum and at maximum | Output always finite and under the ceiling |
| Zero compiler warnings; app binary starts on the Voice Changer page and runs without crashing (10 s under Xvfb) | Clean build; launch test |

## Live Microphone studio: implemented and tested (Linux, headless)

| Feature | Evidence |
|---|---|
| Real-time effects on the microphone using the same processors, presets and cards as the Voice Changer | Live output equals the offline render of the same input (tolerance 1e-5); identical for block sizes 32 to 5000 |
| Mic gain (-24..+36 dB), monitor volume, mute, input/output meters, ~6 s scrolling scope, clip warning | Engine tests (levels, mute, clip, meters, scope) and page tests |
| Safety: microphone only open after Start live; monitoring starts OFF and needs an output device; leaving the page switches monitoring off and closes the microphone (not while recording); output protected by a -1 dBFS limiter | Page and engine tests |
| Feedback guard: sustained steady loud signal while monitoring switches the monitor off and shows a banner | Loop simulation plus negative cases (speech-like, silence, monitor off) |
| Recording the processed voice and, optionally, the unprocessed microphone, as WAV; status reports dropped samples or an interrupted device | Exact file contents, mute, errors, device loss, destruction mid-take |
| Click-free chain changes (about 10 ms crossfade), no allocation or locking in the audio callback, bounded hand-off to the UI under 3000 rapid edits | Allocation counter (with a self-check), hammer test |
| Fix to Milestone 2: stopping a recording while the audio thread was writing could race; now a handshake waits for the callback | Covered by the live recording tests (stop and destruction mid-take); the race itself is timing-dependent and was fixed by design, not reproduced on demand |

## Text to Voice: implemented and tested (Linux, headless, against the real eSpeak NG 1.51)

| Feature | Evidence |
|---|---|
| Script editor with word / sentence / paragraph / character counts; sentences and paragraphs split correctly (abbreviations, decimals, quotes, ellipses, Arabic question mark; non-Latin scripts count as words) | Script tests, including a 5000-sentence script |
| Offline voices from eSpeak NG (about 100 languages), run as a separate program; male/female-sounding styles | Real voice list parsed; the parser had a bug that a real-engine test caught |
| Speed, pitch, volume, sentence pause and paragraph pause genuinely change the audio | Real engine: slow is more than 2x longer than fast, loud is more than 1.8x the peak of quiet, high pitch is more than 1.3x the measured fundamental; pauses measured to 10 ms |
| Per-paragraph voices | The engine receives the paragraph's voice (fake engine); a real end-to-end script runs |
| Speak one sentence to try a voice; Generate for the whole script in the background with progress and Cancel | Cancel stops a long real job in under 4 s and leaves no temporary files; closing the page mid-job is safe |
| Re-generating only re-speaks sentences that changed (pause changes speak nothing) | Counted per run |
| Waveform, playback, Save to Recordings, Export WAV (24-bit) | Files re-read and measured; stale narration (script or settings changed) cannot be saved |
| No engine installed: every speaking control disabled with the reason; nothing faked | Test with a missing engine |

## Audio Editor: implemented and tested (Linux, headless)

| Feature | Evidence |
|---|---|
| Open WAV/FLAC/AIFF/OGG (button, Recordings list, or drag and drop); bad files give a message and leave the open clip alone | Missing, garbage, empty files |
| Zoomable waveform with time ruler, scrollbar, cursor, mouse selection (drag, shift-click, double-click), Ctrl+wheel zoom, down to single samples | Mouse events driven in tests; a 10-minute clip draws at every zoom level |
| Delete, cut, copy, paste, trim to selection, silence, insert silence, fade in/out (smooth or straight), volume, normalise, reverse | Exact sample checks on every operation; join points never click, and smooth waveforms are not altered |
| Undo/redo of every step (history limited by memory, not by count) | 20 random 25-step edit sequences, undo everything, bit-exact original |
| Voice effect (any preset, with strength) applied to just the selection in the background, with Cancel | Audio outside the selection bit-identical; selection really changed; undo restores exactly |
| Save to Recordings (always a new file), Export WAV, Export selection, Split at cursor into two files | Files read back; the opened file is byte-for-byte unchanged |
| Playback from the cursor, play selection, space/Delete/Ctrl+Z/Y/X/C/V/A shortcuts, leaving the page pauses | Driven through the player |
| Warns when volume changes push the audio above 0 dB (it will clip when saved) | Status and peak readout tested |

## Voice Library and My Projects: implemented and tested (Linux, headless)

| Feature | Evidence |
|---|---|
| Voice Library lists the 16 built-in voices and your own, with search, All / Favourites / My voices, stars | Filters, search, selection kept or cleared correctly |
| Preview: hear the voice on a spoken sentence (eSpeak NG) or on the first 20 s of a file you choose, processed in the background; a new preview replaces an old one; leaving the page stops it | Processed clip length and peak measured at the player; stale results ignored |
| Use a voice in the Voice Changer or the Live Microphone (the page opens with that chain) | Chains compared exactly; noise reduction switched off live |
| Save the Voice Changer's current chain as your own voice; duplicate any voice; rename, describe, delete your own | Built-ins refuse changes; names unique; limits |
| Back up your voices to a JSON file and restore (adds, never replaces) | Round trip; garbage files refused; 500-voice limit |
| Projects: create, open, close, rename, notes, trash/restore, delete permanently; add audio, remove audio, open in the Audio Editor | Folders never reused; path-escape attempts refused; trashing an open project closes it |
| While a project is open, **every studio saves into its folder**; the open project is remembered between launches (and closed if it was trashed or vanished) | Editor save lands in the project folder; restart tests |
| Crash recovery: the Audio Editor writes a recovery copy in the background while there are unsaved edits; after an abrupt exit My Projects offers to restore or discard it | Copy appears, is cleared by a save, offered after a simulated crash, audio matches to 16-bit accuracy; a half-written copy is never offered; an older waiting session is never overwritten |

## Settings: implemented and tested (Linux, headless; device switching not on real hardware)

| Feature | Evidence |
|---|---|
| Choose audio driver, microphone, speakers, sample rate and buffer size; the choice is remembered and restored at the next start; a setup that fails is rolled back | Rollback and "all or nothing" tested; restoring a damaged or stale saved state falls back like a normal start. **Switching between real devices was not tested.** |
| The device cannot be changed while the Live Microphone is on or a take is recording | Refusal tested with a stand-in busy check; the real checks are wired to the Live Microphone engine and Voice Changer recorder |
| Recordings folder and projects folder: choose, validate that a file can really be written there, reset to the default; existing projects stay where they are; an open project still decides where saves go (the page says so) | Bad folders (a file, unwritable, relative) refused and nothing changes |
| Start-up page: open where I was, or always the Dashboard | New window honours it |
| Recovery copies: off / 5 / 10 / 30 / 60 s, applied at once to the Audio Editor | Off writes no copy, on writes one; switching off shows a warning |
| Audio-load meter and dropout counter (updates 4 times a second while the page is open); a warning suggests a larger buffer after a dropout | Shown as "no audio device" when none is open; **the real load and dropouts were never observed** |
| Voice backup and restore (the same as in the Voice Library) | Round trip, bad files |
| About: version, SQLite and JUCE versions, whether the offline voice is installed | Text checked |

## Windows packaging: written, NOT built or run

| Piece | What exists | Evidence |
|---|---|---|
| Installer | `Installer/AllyMagicMic.iss` (Inno Setup 6.3+): 64-bit, Windows 10+, app + `espeak-ng` folder + notices, Start-menu and optional desktop shortcut, uninstaller that asks before deleting settings (default No) and never touches recordings or projects | Cross-checked against the code by `check_packaging.py` only |
| Release script | `Installer/build-release.ps1`: build with warnings as errors, tests, stage, verify the staged speech engine lists voices, package, optional signing, SHA-256 | Never run |
| Static runtime | `AMM_STATIC_MSVC_RUNTIME` (/MT) so no Visual C++ Redistributable is needed | Never built |
| Notices and checklist | `Installer/THIRD-PARTY-NOTICES.txt`, `Documentation/RELEASE.md` (decisions, clean-machine test list) | Open release markers remain: JUCE licence choice, eSpeak NG version and source link |
| Consistency checks | `Installer/check_packaging.py` (ctest: `PackagingChecks`, `PackagingChecksSelfTest`): version agreement, engine folder matches where the app searches, uninstaller data folder matches the app's, script safety, notices complete; the self-test breaks nine things and confirms each is caught | Runs and passes on Linux |

## Hardening pass (Linux)

| Check | Result |
|---|---|
| AddressSanitizer + UndefinedBehaviorSanitizer over the whole suite | No reports |
| ThreadSanitizer over the whole suite (preview, autosave, effect, speech and live workers) | No reports |
| Accessible names on every control of every page | Found and fixed 3 unnamed drop-downs (voice style, recent recordings, fade shape) |
| Button labels and click targets at 1280x860 and 900x640 | Found and fixed 8 cut-off labels at 900x640 (Voice Library and My Projects buttons shortened); none remain |
| Fuzzing: damaged audio, mutated backups, hostile names, random scripts | No crash; no bad data accepted; a refused import changes nothing |

Second pass (after Voice Library, Projects, Settings and packaging were added):

| Check | Result |
|---|---|
| AddressSanitizer + UndefinedBehaviorSanitizer, and ThreadSanitizer, over the whole suite, now including the new pages and the stress tests (closing the app while a preview, effect, speech job and autosave run) | No reports from either |
| Recovery copy: a failed write used to delete the previous copy first | **Found and fixed.** The new audio is written beside the old copy and swapped in only when complete; a failed write keeps the old copy (tested) |
| Automatic backup failing (disk full, unusable folder) was silent | **Found and fixed.** The Audio Editor now says that backup failed and that a crash would lose unsaved edits, retries, and says when it works again (tested) |
| Database locked by another connection | Tested: an error within the 2 s busy timeout, no hang, works after the lock is released |
| Page switching (300 random switches and resizes), control overlap on every page at two sizes | No problems found |

Not covered: the sanitizers only see what the tests run (no real audio device, no Windows, no hour-long sessions); the screen-reader check confirms names exist, not that a screen reader announces them well; keyboard-only use was checked through names and focus rules, not by tabbing through every page; no long soak run was done.

## Not implemented / deliberate limits

- **"Preview" is a background re-render of the whole clip, not live DSP on the playing stream.** Editing a slider while playing re-renders after a short
  pause and then swaps the audio, which can cause a brief gap in playback. Real-time effects live on the Live Microphone page (see below).
- **Noise reduction** is spectral subtraction learned from the quietest 20 % of the clip. It needs the whole clip (offline only). A steady tone or hum that fills most of
  the clip looks like noise and is reduced too. Heavy settings can leave "musical noise" or a slightly watery sound. It is not a machine-learning denoiser.
- **Distortion is not oversampled.** High Drive with high Intensity can produce aliasing (harsh, inharmonic overtones); the Tone control and moderate
  drive reduce it. Oversampling is a candidate improvement.
- The effect order is configurable, but pitch/formant is always first and the limiter always last.
- Intensity scales the whole chain (every parameter from neutral to its value); it is not a per-effect wet/dry.
- Processing is mono. Stereo imports are mixed down. Everything is processed in memory (30-minute import cap).
- **Live limits:** noise reduction is offline-only and is skipped live (the page says so). The gate adds about 10 ms and pitch shifting about 35 ms of delay, shown on the page, on top of your sound card's buffer; large pitch shifts can feel odd to speak through. Changing a setting crossfades to a new chain, which restarts reverb/delay tails. The feedback guard is a heuristic: a loud sustained whistle or held note with monitoring on can trip it (false alarm), and a slow howl at low level may not. It uses the default input and output devices only (no device picker yet), mono input channel 1, and does not persist its settings between launches.
- **Text to Voice limits:**
  - **eSpeak NG sounds robotic.** It is a formant synthesiser, not a neural voice. The male/female styles are variations of the same voice, not different speakers.
  - **Windows speech voices (SAPI/OneCore) are not implemented.** The engine interface (`SpeechEngine`) is ready for one, but it cannot be built or tested on Linux, so it is not there.
  - The installer must ship `espeak-ng.exe` and its `espeak-ng-data` folder in an `espeak-ng` folder next to the app. That packaging has not been built. Without it the page says the engine is missing.
  - Paragraph voices are tied to the paragraph number, so inserting a paragraph above shifts them. Scripts are not saved between launches (projects come later). No section-by-section regenerate button: unchanged sentences are simply reused when you generate again.
  - Speaking numbers, abbreviations and non-English text is only as good as eSpeak's rules; no pronunciation dictionary.
  - Speech is generated in memory (30-minute cap). No SSML.
- **Audio Editor limits:**
  - Mono only: stereo files are mixed down to mono when opened (the whole app works in mono).
  - The editor works on one clip. There is no multi-track mixing, no crossfade between clips, and "split" saves two files rather than creating two clips on a timeline.
  - Undo history is limited by memory (512 MB); older steps are forgotten and the page does not yet tell you when that happens (the model reports it).
  - The clipboard is internal to the app, not the system clipboard.
  - Applying an effect to a selection cuts echo and reverb tails at the end of the selection, and the effect chain's limiter is applied to that part.
  - Selection edges are sample accurate; "play selection" stops within about 30 ms of the end.
  - The history is not saved with a project (projects come later); closing the app loses it, and opening another file asks first if there are unsaved edits (that prompt was not exercised by tests).
  - Peak display and zoom are drawn from the clip in memory: a 30-minute clip uses about 330 MB per undo step.
- **Voice Library and Projects limits:**
  - Preview of the spoken sentence needs eSpeak NG (robotic voice); without it, choose a file. Previews use the voice's chain at full strength; the Voice Changer's intensity slider is not part of a saved voice.
  - A saved voice is the effects chain only. It does not remember the intensity, and the Voice Changer's own presets list is unchanged: library voices are loaded *into* the chain.
  - Projects are folders. There is no project file that remembers a Text to Voice script, the Voice Changer's settings or the Audio Editor's undo history; only the audio files are kept together.
  - **Recovery covers the Audio Editor only.** A Voice Changer clip that was processed but not saved, or a Text to Voice script, is still lost if the app closes. Recovery is written every 10 seconds while there are unsaved edits, so up to 10 s of edits can be lost. The recovery copy is 16-bit mono, so a recovered clip differs from the edited one by 16-bit rounding (the test measured this).
  - "Remove" and "Delete permanently" use the system recycle bin. On this Linux build machine the bin is not available, so the tests only prove "all or nothing" (nothing is deleted when the bin fails). **The Windows recycle-bin path was not run.**
  - The top bar's Save button stays disabled: each studio has its own Save; it shows the open project's name.
  - There is no project export/import or zip, no cloud or sync, no search inside notes, and no rename of a project's folder.
  - Backup files have a version number, but there is only version 1, so the upgrade path from an older backup was never exercised.
- **Settings limits:**
  - **No theme or language setting.** The app has one dark theme and English text only. They are not shown as controls because they would do nothing.
  - The microphone is always used as one mono channel (the first input); there is no input channel picker and no ASIO control-panel button.
  - The load figure is the audio callback's share of its time budget as JUCE reports it; it is not the computer's total CPU use. Offline processing (effects, speech) is not included.
  - Changing the projects folder does not move existing projects; changing the recordings folder does not move existing recordings.
  - Settings are applied at once and there is no "reset all settings" button.
- **Packaging limits:** no installer icon (there are no assets yet); English only; per-machine install by default (a per-user choice is offered by Inno Setup's dialog); no MSIX/Microsoft Store package; no automatic update; no licence agreement page (none was written for you).
- **Release prep limits:** six `TODO-RELEASE` markers are open (JUCE licence confirmation, eSpeak NG and LAME versions and licence files, EULA seller name and governing law). The EULA is an unreviewed draft. The release is unsigned, so SmartScreen will warn. No MSIX/Store package.
- **MP3 limits:**
  - MP3 is constant bit rate only (96-320 kbps chosen in Settings), mono, no tags (title, artist, cover art), no variable bit rate.
  - The encoder library (LAME) is not part of the app. On Windows you must supply `libmp3lame.dll` to the release script; this repo does not contain it.
  - A saved MP3 starts with about 1105 samples of encoder delay (about 25 ms at 44.1 kHz, 140 ms at 8 kHz) and ends with a padded frame, because no Xing/LAME info header is written. Most players hide this; the exact length can differ slightly from the WAV.
  - Live Microphone recordings, recovery copies and project audio stay WAV. MP3 is only for the export buttons of Voice Changer, Text to Voice and Audio Editor. Saving an MP3 does not count as saving the edit in the Audio Editor.
  - Import of .mp3 was already possible only where JUCE's decoder allows it; this stage did not change import.

## Not verified. Read this before trusting it

- **Everything Windows.** The MSVC build, the static runtime, the PowerShell script, the Inno Setup script and the installed app have never been run. The checks only prove the files agree with each other and with the code. See `Documentation/RELEASE.md`.
- Whether a Windows build of eSpeak NG works from Program Files with the folder layout the installer creates (the script checks that the staged copy lists voices, but only on Windows).

- **Audio device switching** was never run on real hardware or with more than one device: no real driver change (WASAPI / ASIO / ALSA), sample-rate or buffer change, unplugging a device while the page is open, or a saved device that has since been removed (only a damaged or unknown saved state was tested).
- The folder pickers and backup/restore file dialogs were not driven.

- **The Windows SQLite build.** On Linux the app links the system SQLite (3.45). For Windows, CMake expects the official amalgamation (`sqlite3.c`, `sqlite3.h`) in `ThirdParty/sqlite3/`; that branch was written but never compiled.
- Native file dialogs for backup, restore and "add audio" were not driven; the confirmation dialogs (delete, trash, discard) were not clicked in tests, only the actions behind them.
- Behaviour with a database on a network drive or a read-only folder, and two copies of the app open at once, was not tested.

- **Nobody has listened to any of it.** Tests measure levels, frequencies, timing and stability on synthetic signals. Whether the presets
  *sound good* (especially Distorted, Dreamy and any large pitch shift, or noise reduction on real recordings) needs your ears.
- **No Windows build** (never compiled with MSVC), **no real audio hardware** (recording and playback were driven through the same callbacks
  with simulated devices), native file dialogs and Open recordings folder were not exercised.
- CPU cost on a slow PC and long clips with the full chain was not benchmarked.
- **Nobody has listened to the Text to Voice output**, and Windows packaging of eSpeak NG was not tested. Tests use the Linux build of eSpeak NG 1.51.
- **Live audio was never heard or run on a real device**: no latency measurement on real hardware, no real feedback loop with speakers, no headset or USB mic, no Windows audio drivers (WASAPI/ASIO).
- Keyboard navigation of the effect cards and screen-reader behaviour were not tested.
