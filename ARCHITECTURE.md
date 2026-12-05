# GrandOrgue: architecture map (fork analysis)

Based on upstream `master` @ `72f7c617` (2026-12-04). Paths are relative to
`src/grandorgue/` unless noted otherwise. This complements the overview in
`CLAUDE.md`, and focuses on the subsystems that the fork's features touch.

## 1. Layers and threads

```
 GUI thread (wx)            loader threads             audio callback + worker pool
 ───────────────            ──────────────             ───────────────────────────
 gui/frames, gui/panels     loader/GOLoadThread        sound/ports/GOSound*Port
 gui/dialogs/*              loader/GOLoadWorker          → GOSoundSystem
 GOOrganController ────────►model/* (ODF + CMB)          → GOSoundOrganEngine
   │  (events, MIDI)          sample decode → RAM          → GOSoundScheduler tasks
   ▼                          (+ cache files)              (GOSoundThread pool)
 model/GOSoundingPipe::SetOn/Off ──► GOSoundOrganEngine::StartPipeSample / StopSample
```

* **GUI thread**: owns the wx windows. Model state changes (stops, couplers,
  combinations) happen on it, or on the MIDI thread through `GOEventDistributor`.
* **Audio callback**: `GOSoundPort` (PortAudio: WASAPI/WDM-KS/DirectSound/ASIO,
  RtAudio: ASIO/WASAPI/DS, or JACK) → `GOSoundSystem::AudioCallback` →
  `GOSoundOrganEngine::ProcessAudioCallback`.
* **Worker threads**: `GOSoundThread`s pull tasks from `GOSoundScheduler`
  (`scheduler/`). The callback thread works on tasks too, so it does not just
  wait for the workers.
* Pipe on/off: `GOSoundingPipe::SetOn()` (model) puts a sampler into the
  engine **lock-free** (`GOSoundSamplerPool`, the per-task `GOSoundSamplerList`s).

## 2. Sound engine (`sound/`)

| Component | File | Role |
|---|---|---|
| Engine | `GOSoundOrganEngine.{h,cpp}` | Builds tasks per windchest, audio group and output. Owns `GOSoundSamplerPlayer`. Entry point for start and stop sample calls. |
| Task grid | `GOSoundWindchestGroupTaskGrid`, `tasks/GOSoundWindchestGroupTask` | One cell per (windchest × audio group). It mixes its samplers and then runs the **windchest processing chain** on the mix. |
| Windchest task | `tasks/GOSoundWindchestTask` | Computes the windchest amplitude once per period: engine gain × windchest (enclosures) × tremulant amplitudes. Owns the `GOSoundProcessingChain` (enclosure shelf EQ). |
| Tremulant task | `tasks/GOSoundTremulantTask` | Runs a synth-trem sampler (`providers/GOSoundProviderSynthedTrem`) and exposes its amplitude. Pitch vibrato is `effects/GOSoundVibratoProcessor` with `GOSoundVibratoPitchRateCurve` (upstream issue #709, recently added). |
| Group / output | `tasks/GOSoundGroupTask`, `tasks/GOSoundOutputTask` | Audio group sums, then the device channel matrix (`config/GOAudioDeviceConfig`). The **convolution reverb** runs per output (`reverb/GOSoundReverb*`, zita-convolver). |
| Release task | `tasks/GOSoundReleaseTask` | Creates release samplers outside the critical path (priority 160). |
| Touch task | `tasks/GOSoundTouchTask` | Touches memory pages of the samples that will be needed (prefetch). |
| Recorder | `tasks/GOSoundRecorderTask`, `GOAudioRecorder` | Records the output to WAV. Useful for **offline render tests**. |

Processing framework (`processing/`, `effects/`, `mappers/`, `dsp-kernels/`):
a chain is a list of `GOSoundProcessor`s. Each chain holds per-instance
`GOSoundProcessorState`s, and `GOSoundProcessingPrmMapper`s that copy model
parameters (for example the enclosure position) into processors at period
start (`EnsureParametersUpToDate`). This is the intended extension point for
new per-windchest DSP. The placement rules are in `CLAUDE.md`.

### 2.1 Voices: sampler and stream
* `playing/GOSoundSampler`: per-voice POD from a fixed pool. It holds a
  `GOSoundStream` (decode, loop and resample), a `GOSoundPlayingFader`
  (target × velocity × external volume, with linear in/out ramps), the
  tone-balance filter state, and the **live-following** gain and tuning
  (`EnsureVolumeFactor`, `EnsureTuningFactor`, called once per period). Voicing
  changes are therefore already heard immediately, without a restart.
* `playing/GOSoundSamplerPlayer`: the per-period sampler loop
  (`ProcessSampler`, around line 160), attack-switch crossfades and
  `CreateReleaseSampler()`.
* `playing/GOSoundStream`, `dsp-kernels/GOSoundResample`: linear, polyphase and
  sinc interpolation. Loop crossfade and compressed blocks.

### 2.2 Sample loading
* There is **no disk streaming**: every sample is loaded into RAM
  (`playing/GOSoundAudioSection`, `core/GOMemoryPool`). Options are bit
  depth, mono/stereo, loop-only loading and lossless in-memory compression
  (`GOSoundCompressionCache`).
* `loader/GOLoadThread` and `GOLoadWorker` decode in parallel. `core/GOWave` and
  `GOWavPack` read the files. `loader/cache/` holds per-organ binary cache files
  (hash: `GOSoundingPipe` around line 340).
* Providers: `providers/GOSoundProviderWave` (attacks, loops, releases; release
  selection by key-press time, `MaxKeyPressTime`) and `GOSoundProviderSynthedTrem`.

### 2.3 Release handling (key-up)
`model/GOSoundingPipe::SetOn()` (around line 500):
* **Looped pipe**: `StopSample()` → `GOSoundSamplerPlayer::CreateReleaseSampler()`.
  The sustaining sampler fades out over `ReleaseCrossfadeLength` (ODF, 0–3000 ms,
  per attack or release), or over the attack-switch crossfade if there is no
  release. A new sampler plays the release section. That sampler uses
  scaled-release gain/decay heuristics ("time to full reverb") and optional
  **release alignment** (`GOSoundReleaseAlignTable`, phase-matched start).
  `ReleaseTail` (CMB setting, per pipe/rank/…, 0–3000 ms) truncates the release
  with a linear fade. Releases may run on the **detached-release windchest**,
  which keeps them away from tremulant modulation.
* **Percussive pipe** (`Percussive=Y`, no loops, `IsOneshot()`): the sampler is
  **not tracked** (`p_CurrentLoopSampler` stays null). Key-up therefore does
  nothing and the one-shot rings to its end. The exception is
  `HasIndependentRelease=Y`, where a separate release sample starts. **No damper
  exists.** This is the gap that feature 2 fills.

### 2.4 Wind / windchest / tremulant
* `model/GOWindchest`: a list of enclosures and tremulants, and the
  pipes/ranks that belong to it. Its amplitude is the product of the enclosure
  attenuations. It has **no notion of load (active pipe count)**.
* `model/GOTremulant`: `GOSynthTrem` (period, start/stop rate, amp-mod depth,
  pitch vibrato depth) or `GOWavTrem` (switches to sampled tremulant loops,
  `m_WaveTremulantStateFor`).

## 3. Organ model, settings and persistence
* `model/GOOrganModel`: the manuals, stops, couplers, switches, tremulants,
  enclosures, windchests, ranks and pipes.
* **ODF** (`.organ`, INI-like): read through `config/GOConfigReader` with the
  `ODFSetting` source. Unknown keys are ignored and reported as warnings, so
  new **optional keys are backward-compatible** with upstream GO. Each key
  must be documented in `help/grandorgue.xml`.
* **CMB** (per-organ user settings, `GOOrganController::GetSettingFilename()`):
  the same reader with `CMBSetting`. It stores combinations, MIDI mappings and
  the **pipe config tree**.
* **Pipe config tree** (`model/pipe-config/`): organ → windchest → rank/stop
  → pipe. `GOPipeConfig` holds Amplitude, UserGain (dB), ManualTuning,
  AutoTuningCorrection (cents), Delay, AudioGroup, ToneBalance (−100..100),
  ReleaseTail, BitsPerSample, Compress, Channels, LoopLoad, Attack/ReleaseLoad
  and IgnorePitch. Effective values are inherited down the tree
  (`GOPipeConfigNode::GetEffective*`).
  `GOPipeVoicing` is a per-key voicing helper for gain, tuning and tone balance.
  The UI is the **Organ Settings dialog** (`gui/dialogs/organ-settings/`: Pipes
  and Enclosures tabs).
* **Global settings**: `config/GOConfig` (YAML/INI in the user profile). It
  holds audio devices, audio groups, sample rate, buffer size, interpolation
  and **reverb (global, not per organ)**: `ReverbEnabled`, `ReverbFile`,
  `ReverbGain`, `ReverbDelay`, `ReverbStartOffset`, `ReverbLen` and
  `ReverbDirect`. Edited in `gui/dialogs/settings/GOSettingsReverb`.
* `updater/`: ODF and CMB version migration.

## 4. GUI and panel rendering (`gui/`)
* `frames/GOAppWindow`: the main frame (menus, meters). `frames/GOStopsWindow`
  is a plain list of stops/couplers with checkboxes.
* `panels/GOGUIPanel` holds the panel model. Controls are `GOGUIButton`,
  `GOGUIManual`, `GOGUIEnclosure`, `GOGUILabel`, `GOGUIImage`, …; layout comes
  from `GOGUILayoutEngine` and `GOGUIDisplayMetrics` (ODF or HW1 metrics).
  Built-in panels are Master, Coupler, Divisionals, Crescendo, Sequencer
  (setter), BankedGenerals, Metronome and Recorder.
* `panels/GOGUIPanelView` (a scrolled window) holds a `GOGUIPanelWidget`.
  `ComputeScale()` already **fits the panel to the client size, keeping the
  aspect ratio**, clamped to 0.25–2.0. Rendering draws into a backing bitmap
  at the given scale (`PrepareDraw(scale)`, `GOGUIImageCache`). A cheap
  bilinear preview is shown during a resize drag, then a sharp re-render.
* **HiDPI**: on Windows, `resources/GrandOrgue.manifest` declares **no DPI
  awareness**. Windows therefore bitmap-stretches the whole app on 150/200 %
  displays, which blurs it. Nothing in the code uses `FromDIP`,
  `GetContentScaleFactor` or `GetDPIScaleFactor`. The panel scale works in
  logical pixels.
* **No fullscreen mode exists.** Touch: panels react to mouse events.
  Multi-touch, gestures and a touch-optimised layout are absent.
* `gui/size/GOSizeKeeper` saves window geometry per organ.

## 5. Combinations (`combinations/`)
* `GOSetter`: the setter. It holds generals, 1000 frame generals (the
  **sequencer** with bank display, Prev/Next/Current/N-entry), the crescendo
  (4 banks, override mode), Set/Regular/Scope/Scoped/Full, Insert/Delete and
  transposition.
* `GODivisionalSetter`: divisional combinations per manual with banks.
* `model/GOGeneralCombination`, `GODivisionalCombination`,
  `GOCombinationDefinition`: storage in the CMB, and YAML export/import
  (`yaml/`).
* Panels: `GOGUISequencerPanel`, `GOGUIDivisionalsPanel`,
  `GOGUIBankedGeneralsPanel` and `GOGUICrescendoPanel`.

## 6. MIDI (`midi/`)
* `GOMidiSystem` handles device I/O through RtMidi (WinMM on Windows) and
  merges inputs (`GOMidiInputMerger`).
* `midi/objects` and `midi/elements`: each controllable object has a
  `GOMidiReceiver`, `GOMidiSender` and `GOMidiShortcutReceiver`, configured in
  `gui/dialogs/midi-event/GOMidiEventDialog`. The **Recv tab already has
  "Listen" (simple and advanced) learning**, but you reach it per object with a
  right-click and then a dialog.
* `GOMidiObjectsDialog` lists all MIDI objects. `GOMidiRecorder` and
  `GOMidiPlayer` record and play MIDI.

## 7. Build, tests and measurement
* CMake. Windows release binaries are **cross-compiled with MinGW-w64 (UCRT,
  GCC 16) from Ubuntu 26.10** (`build-scripts/for-win64/`). wxWidgets 3.3 and
  the libs come from MSYS2 packages. ASIO uses the Steinberg SDK
  (downloaded). A native MSYS2 build is also supported
  (`build-on-windows.cmd`). **MSVC is not supported upstream.**
* Tests: `-DGO_BUILD_TESTING=ON`, then `ctest` / `bin/GOTestExe`
  (`src/tests/testing/**`). This includes headless engine tests
  (`sound/GOTestSoundOrganEngine*`), which are the base for offline render
  tests.
* `GrandOrguePerfTest` (`src/tools/GOPerfTest.cpp`): a headless engine
  benchmark (polyphony × interpolation × buffer size), using
  `perftests/*.wav`. This is the base for the 128/256-frame CPU measurements.
