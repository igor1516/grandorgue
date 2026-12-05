# Fork plan: Hauptwerk-style UX/sound on top of GrandOrgue (Windows first)

Status: **awaiting approval**. No code changed yet. See `ARCHITECTURE.md` for the
code map that this plan refers to (paths are relative to `src/grandorgue/`).

## 0. Findings that change the scope

Upstream already has more of this than the feature list assumes. The plan builds on what exists and does not duplicate it:

| Feature | Already upstream | Real gap |
|---|---|---|
| 1 GUI scaling | Fit-to-window with fixed aspect (`GOGUIPanelWidget::ComputeScale`, clamped 0.25–2×) | No DPI awareness on Windows, which causes blur. Upper limit 2× (too low for 4K). No fullscreen. No touch view. |
| 2 Damper | `ReleaseCrossfadeLength` (ODF) and `ReleaseTail` (CMB, per pipe/rank) for **looped** pipes | Percussive one-shots ignore key-up, so bells always ring out. No curve choice (linear only). |
| 3 Wind | Synth tremulant amplitude and pitch vibrato | No load-dependent wind at all |
| 4 Reverb | zita-convolver IR reverb, **global** settings | Not per organ. No real wet/dry (only wet gain and "direct" flag). |
| 5 Routing | Full audio-group → device-channel matrix | Hard to use: no presets |
| 6 Voicing | Per organ/windchest/rank/pipe gain, tuning, delay, tone balance in CMB (separate from ODF ✓), live-following samplers | Only a 1-knob "EQ". No compass-curve editing. No shareable sidecar. Dialog-based UX. |
| 7 Combinations | Generals, divisionals, 1000-frame sequencer, crescendo, per-object MIDI "Listen" | No global one-click MIDI-learn mode. No touch-friendly sequencer. No registration-set files. |

### Build facts
* Linux native build plus the full test suite run in this container. See the
  "Status of step 0" section at the end.
* Upstream ships Windows binaries **cross-compiled with MinGW-w64 GCC 16 (UCRT)
  from Ubuntu 26.10**, with wx 3.3 from MSYS2, ASIO (Steinberg SDK) and
  PortAudio WASAPI/WDM-KS/DS. A native MSYS2 build also exists
  (`build-scripts/for-win64/build-on-windows.cmd`). **MSVC is not supported
  upstream.** Proposal: stay on MinGW (cross plus MSYS2). An MSVC port would
  be a large change that upstream would not take.
* Real audio latency (ASIO/WASAPI round trip) cannot be measured in a Linux
  container. See §M.

## Cross-cutting infrastructure (done first, 2 small commits)

**I-1 Offline render harness** (S–M).
* Purpose: render a deterministic, scripted event list (note on/off, stop
  on/off, time in frames) through a headless `GOSoundOrganEngine`, with the
  scheduler single-threaded, into a float WAV.
* Built on `src/tests/testing/sound/GOTestSoundOrganEngine*` and
  `GOSoundRecorderTask`.
* Comparison against golden WAVs uses a tolerance (residual ≤ −100 dBFS RMS)
  rather than bit equality, because float summation order differs between
  GCC versions and between x86 and ARM.
* Goldens live in `src/tests/resources/render/`.
* The rule for every audio feature: when the feature is off, the render
  **must match the pre-feature golden**.

**I-2 Benchmark harness** (S–M).
* Extend `GrandOrguePerfTest` with a `--organ <odf> --tutti --buffer 128,256` mode.
* It loads an organ headless, draws all stops plus couplers, holds a 10-note
  chord on every manual plus pedal, and runs N seconds of callbacks.
* Output: per-callback CPU time p50/p99/max as % of the buffer period, the
  active voice count, and xrun-equivalents (callbacks over 100 %).
* Output: CSV in `perf-results/`.
* Large test set: a script
  (`build-scripts/tools/gen-synthetic-organ.py`) that generates a synthetic,
  redistributable "tutti organ": 40 ranks × 61 pipes, stereo 48 kHz 16-bit,
  with loops and releases, about 0.7 GB in RAM. It is reproducible on any
  machine, and you can also point it at a real large set.

## Feature 1: GUI auto-scaling, HiDPI, fullscreen, touch view

| Part | Files | Effort |
|---|---|---|
| 1a Per-monitor-v2 DPI awareness | `resources/GrandOrgue.manifest` (`dpiAware`/`dpiAwareness` PerMonitorV2), check wx 3.3 handling | S |
| 1b Physical-pixel rendering | `gui/panels/GOGUIPanelWidget.{h,cpp}`, `GOGUIPanelView.cpp`, `GOGUIPanel::PrepareDraw`, `GOGUIImageCache`: render the backing bitmap at `scale × GetDPIScaleFactor()` and blit with `SetScaleFactor`. Fonts go through `m_FontScale` × DPI. Raise the 2× clamp (configurable, default 4×). | M |
| 1c Fullscreen console | `gui/frames/GOAppWindow`, panel frame: `ShowFullScreen()`, F11 / menu, Esc to exit, black letterbox, remembered per organ (`GOSizeKeeper`), optional "all panels on monitor N" | S–M |
| 1d Touch stop/combination view | new `gui/frames/GOTouchConsoleWindow.{h,cpp}`: large toggle tiles per division (stops, couplers, tremulants) built from `GOOrganModel`, plus a sequencer bar (Prev/Next/frame number, generals, divisionals). Driven by existing `GOButtonControl` / `GOCombinationController`, with no model changes. Long-press opens MIDI-learn (F7). `wxEVT_GESTURE_*` for swipe-to-next-division. | M–L |

* **Risks**
  * wx 3.3 per-monitor DPI with windows dragged between monitors.
  * Image cache memory at 4K.
  * The ODF background images are low-res, so they will look soft. That is
    expected; there is no upscaling magic.
  * Touch events on Win10 vs Win11.
* **Tests**
  * Unit test for the scale math (extract `ComputeScale` into a pure helper:
    aspect ratio kept, clamps, DPI factor).
  * Linux screenshot test with `GDK_SCALE=2` via Xvfb.
  * Manual Windows matrix: 100 / 150 / 200 % DPI, two monitors with
    different DPI, fullscreen enter/exit, touch tablet.
* **Upstream**: 1a, 1b and 1c are good PR candidates.

## Feature 2: release/damper crossfade (bells)

* **Model**
  * New optional ODF keys, readable at the `[Rank]`, `[Stop]` (rank-in-stop)
    and pipe (`PipeNNNDamper…`) levels, inherited down like other pipe
    settings:
    * `DamperTime=<ms 0–10000>` (absent = current behaviour, so it is backward-compatible)
    * `DamperCurve=Linear|Exponential` (default Exponential)
  * GUI override: a new `DamperTime` setting in the CMB `GOPipeConfig`
    (`-1` = from ODF), shown in the Organ Settings → Pipes tab and inherited
    via `GOPipeConfigNode::GetEffective…`.
* **Engine**
  * `model/GOSoundingPipe::SetOn()`: when the damper is set, track one-shot
    samplers too, and on key-up call a new `GOSoundOrganEngine::DampSample()`.
  * `playing/GOSoundSamplerPlayer`: the damp sets `fader` decreasing over N ms
    and starts no release sampler.
  * `playing/GOSoundPlayingFader` plus a new kernel
    `dsp-kernels/GOSoundExpFaderCore.h`: an exponential (−60 dB over N ms)
    per-frame multiplier with a short linear tail to 0. No allocation.
  * Looped pipes without a release sample also use `DamperTime` instead of
    the short attack-switch crossfade.
* **Safety fix (separate commit, upstreamable)**
  * `StopSample` only checks `pipe == handle->p_SoundProvider`, so a sampler
    that was reused by **the same pipe** (fast re-press) can be stopped wrongly.
  * Add a generation counter to `GOSoundSampler`, copied into the pipe's
    handle, and verify it in Stop/Switch/Damp.
* **Docs**: `help/grandorgue.xml` (new keys).
* **Risk**
  * Sampler lifetime races (fixed by the generation counter).
  * Repeated strikes of the same bell: each strike is its own instance, so
    key-up damps all instances of that pipe. That is the real bell-damper
    behaviour; this needs confirming.
* **Effort**: M.
* **Tests**
  * Unit tests for the exp fader: curve points, reaching zero, `IsSilent`,
    and the interaction with a still-running fade-in.
  * Generation-counter unit test.
  * Offline render: a percussive pipe held for 200 ms, then key-up. Check the
    envelope reaches ≤ −60 dB at `DamperTime`, with no click (max |Δsample|
    below a bound). With no key, the output matches the old golden.

## Feature 3: wind model (off by default)

* **Model**: `model/GOWindchest`
  * Optional ODF keys on `[WindchestGroupNNN]`, all absent = off:
    * `WindModel=Y`
    * `WindCapacity=<pipe-units for full sag>`
    * `WindSagAmplitude=<dB at full load, e.g. −1.5>`
    * `WindSagPitch=<cents at full load, e.g. −4>`
    * `WindAttackTime` / `WindRecoveryTime=<ms>`
  * Optional `[Rank] WindConsumption=<float, default 1>`, so large bass pipes
    weigh more.
  * CMB overrides for every key, a global "Enable wind model" setting in
    `GOConfig` (default **off**), and a UI in Organ Settings → new "Wind" tab.
* **Load counting**
  * `GOWindchest` holds a `std::atomic<float> m_Load`, updated in
    `GOSoundingPipe::SetOn()` on the pipe's 0↔1 instance transitions (± consumption).
  * Lock-free, on the model/MIDI thread, with no audio-thread writes.
* **DSP**: `sound/tasks/GOSoundWindchestTask::DoRun()` runs once per period
  * It reads the load and applies a one-pole smoothing with separate attack
    and recovery constants; the state lives in the task.
  * The pressure is `p = 1 − sagCurve(load/capacity)`, a soft-knee
    saturating curve kept in `dsp-kernels/GOSoundWindSag.h` (pure,
    testable).
  * Amplitude: multiply into `m_amplitude`. The fader already ramps the
    external volume over the period, so there is no zipper noise.
  * Pitch: a new `GOSoundWindchestTask::GetPitchFactor()`.
    `GOSoundSamplerPlayer` (around line 167) calls
    `EnsureTuningFactor(provider->GetTuning() * pitchFactor)`. Per-period steps
    of a fraction of a cent are inaudible, and the change adds **zero
    latency** (unlike the vibrato delay line).
  * Release samplers on the detached windchest are not modulated (by design).
* **Risk**
  * Interaction with release alignment and tremulant pitch.
  * Phasiness between ranks if the sag is too strong; mitigated by small
    defaults.
  * Must be bit-identical when off: the code path is skipped entirely, not
    multiplied by 1.0.
* **Effort**: M.
* **Tests**
  * Unit tests for the sag curve and smoothing (step response, time constants).
  * Offline render: one sustained reference pipe, then 40 more pipes added.
    Measure the reference pipe's pitch shift (FFT peak or zero-crossing) and
    level drop against the configured values.
  * The off-state render equals the golden.
  * Perf delta measured at 128/256.

## Feature 4: per-organ convolution reverb preset

* **Settings**
  * A new CMB group `[Reverb]` (organ settings file) with
    `Override=Y/N`, `Enabled`, `File`, `Gain`, `Delay`, `StartOffset`, `Len`,
    `Channel`, `Direct`, and a new `WetDry=0..100`.
  * The IR path is stored relative to the organ package directory when it
    lies inside it.
  * Optional ODF default: `[Organ] ReverbImpulseFile=`, `ReverbWetDry=`, so
    sample-set makers can ship an IR.
* **Code**
  * `config/GOConfig` (global defaults stay).
  * New `config/GOReverbConfig` (one struct, read/write for both the global
    config and the CMB).
  * `GOOrganController` (load/save, and choosing the effective config).
  * `sound/GOSoundSystem` / `GOSoundOrganEngine::BuildEngine` (pass the
    effective config).
  * `reverb/GOSoundReverb` (dry/wet gains).
  * The IR is loaded when the engine is built, off the audio thread, as today.
* **UI**: Organ Settings → new "Reverb" tab, with the widgets factored out of
  `GOSettingsReverb` into a reusable panel. Includes "Use global settings" and
  "Preview" (rebuilds the engine).
* **Risk**
  * Engine rebuild on change (a short audio drop, as today).
  * Old CMBs have no group, which falls back to global (compatible).
* **Effort**: M.
* **Tests**
  * Config round-trip unit test.
  * Offline render with a Dirac IR: the output equals `dry·x + wet·delay(x)`.
  * `WetDry=0` matches the no-reverb golden.

## Feature 5: audio routing wizard

* **Code**
  * Pure generator `config/GOAudioRoutingPresets.{h,cpp}`. It takes the
    device channel count and the audio groups, and returns a
    `GOAudioDeviceConfig` mapping.
  * Presets:
    * Stereo (all groups → 1/2)
    * Stereo + rear (2 devices or 4 ch)
    * One stereo pair per audio group (multichannel interface)
    * One output per windchest group (creates audio groups)
  * New `gui/dialogs/settings/GOAudioRoutingWizard` (a wxWizard with these
    steps: choose API, ASIO or WASAPI exclusive recommended on Windows →
    device → preset → buffer size with an estimated latency → test tone).
  * A button in `GOSettingsAudio`.
* **Risk**: low. It writes the same config the manual dialog does.
* **Effort**: M.
* **Tests**
  * Unit tests of the generator: each preset and each channel count, plus
    edge cases such as an odd channel count or more groups than pairs.
  * Manual check on Windows ASIO and WASAPI.

## Feature 6: voicing panel

* **6a Voicing window**: new `gui/frames/GOVoicingWindow`, non-modal.
  * Rank selector, then a compass view with one bar per pipe for gain (dB),
    tuning (cents) and EQ.
  * You can drag a bar, or draw/interpolate a regulation curve across a
    range.
  * "Follow key" selects the last played note, and it supports MIDI-knob
    fine adjust.
  * It uses the existing `GOPipeConfigNode` and `GOPipeVoicing` (values
    apply live; samplers already follow them).
* **6b EQ**: extend the per-pipe `ToneBalance` with an optional low shelf and
  high shelf, as separate CMB keys `EqLowGain`/`EqHighGain`/`EqLowFreq`/`EqHighFreq`
  at the rank and pipe levels.
  * This needs 2 more biquad-equivalent one-pole shelves per voice. The DSP
    runs per sampler, so the **CPU cost must be measured**.
  * An alternative: apply the EQ once per rank on a rank bus. That is cheaper
    but needs new mixing topology. Decision after the I-2 benchmark.
* **6c Sidecar**: `<organ>.voicing.yaml` export/import (`yaml/`), so a voicing
  is shareable and independent of the CMB. The CMB stays the live store.
* **Risk**
  * CPU (6b).
  * UI complexity.
  * Keeping the existing Pipes tab and the new window consistent: both edit
    the same nodes.
* **Effort**: L.
* **Tests**
  * YAML round-trip.
  * Curve-interpolation unit tests.
  * Offline render: a gain/tuning change on a pipe changes only that pipe
    (diff against the golden).
  * Perf delta for 6b.

## Feature 7: combination system UX

* **7a Global MIDI-learn mode**
  * Menu, toolbar or hotkey: while it is active, clicking any panel control
    (or a touch tile) arms it. The next incoming MIDI event is bound to it
    (using the same matching rules as `GOMidiEventRecvTab` "Listen simple").
  * The armed control is highlighted, Esc cancels, and you can clear a
    binding with a modifier-click.
  * Files: `midi/` (a new `GOMidiLearnController`), `gui/panels/GOGUIControl`
    / `GOGUIPanel` (click interception, highlight),
    `midi/objects/*` (assign receiver).
* **7b Sequencer and pistons UX**
  * A frame list window with names and notes per frame (stored in the CMB),
    jump-to-frame, and copy/insert/delete ranges (the setter already has
    Insert/Delete).
  * Large Prev/Next on the touch view (F1d).
  * Default MIDI-learnable "Next/Prev" pistons, so page-turn pedals and toe
    studs work.
* **7c Registration files**
  * Save and load a range of frames as a named file per piece, using the
    existing YAML combination export.
* **Risk**
  * Clashes with existing listen state and shortcut receivers.
  * Double-binding.
  * The CMB format for frame names needs a new optional key only.
* **Effort**: L.
* **Tests**
  * Unit tests for the learn controller with synthetic MIDI events (binding,
    cancel, replacing an existing binding).
  * Setter frame-name persistence round-trip.
  * Existing `src/tests/testing/combinations` must keep passing.

## §M Measurement protocol (every audio change)

* Run `GrandOrguePerfTest --organ synthetic-tutti --buffer 128,256` before and
  after the change, with sinc and polyphase interpolation at 48 kHz.
* Report the per-callback CPU p50/p99/max (% of the period) and the voice
  count in the feature report.
* In-container numbers are Linux x86 numbers and are useful **relative**
  (before/after). The absolute Windows numbers and the real latency
  (ASIO/WASAPI loopback, or the backend-reported
  `GOSoundPort::m_ActualLatency`) need a run on your Windows machine. I'll
  provide a script for that.

## Commit / PR strategy

* Branch `hw-fork/main` on your fork. One topic branch per feature, with
  several small commits each: infra, then model/ODF key, then engine, then UI,
  then docs/tests.
* Follow upstream conventions (`CLAUDE.md`): commit subject in the past tense,
  a CHANGELOG line, and help docs for each new ODF key.
* Fork-only files: `ARCHITECTURE.md`, `PLAN.md`, the Polish README section
  (or `README.pl.md`). Upstream attribution, `AUTHORS` and GPL headers stay
  untouched.

## Order and rough size

I-1, I-2 → F1 (a,b,c → d) → F2 (generation fix → damper) → F3 → F4 → F5 → F6 → F7.
Estimates: F1 M–L, F2 M, F3 M, F4 M, F5 M, F6 L, F7 L.

## Questions for approval
1. **Toolchain**: OK to stay on MinGW (cross plus MSYS2) instead of MSVC?
2. **Repo**: which GitHub fork/branch should I push to? This container is
   ephemeral, so nothing persists until it is pushed.
3. **Bells**: should key-up damp *all* sounding strikes of that pipe (real
   damper) or only the most recent one?
4. **Large set for benchmarks**: is the synthetic generated set OK, or do you
   want a specific free sample set used as well?
5. **6b EQ**: per-voice (simple, costs CPU per voice) or per-rank bus (cheaper,
   more invasive)? I propose to decide after measuring.

6. **Windows build in this cloud session**: allow the hosts `mirror.msys2.org`,
   `www.steinberg.net` and the GitHub release-asset hosts for this
   environment? See the status below.

## Status of step 0

| Step | Result |
|---|---|
| Clone | upstream `master` @ `72f7c617`, all submodules |
| Linux build (GCC 13.3, Ubuntu 24.04, Release, `GO_BUILD_TESTING=ON`) | ✅ `GrandOrgue`, `GOTestExe`, `GrandOrguePerfTest`, `GrandOrgueTool`. It needed `librsvg2-bin` for the icon, which `prepare-debian-based.sh` installs. |
| App start | ✅ It starts under Xvfb and shows the first-run settings dialog. There is no audio device in the container, which is expected. |
| Functional tests | ✅ All pass **except 1**: `GOTestSoundVibratoPitchRateCurve` fails with "applyAffineTransform must round to nearest and clamp". The **test oracle** is wrong, not the engine. Release builds use `-ffast-math`, under which the test's `floor(exact + 0.5L)` reference gives 15035 for an exact 15035.5. The engine's integer rounding (15036) is correct, and the test passes at `-O2` without fast-math. Fix: compute the expected value with exact integer arithmetic. It's a small upstreamable PR and will be the fork's first commit. |
| Perf tests | ⚠️ 3 throughput thresholds were missed (`LinearFaderCore` 0.71×/0.91×, `TaskBase` 8-thread). The VM has 4 vCPUs and was running the Windows Docker build at the same time. Not a regression signal; they will be rerun on an idle machine for the baselines. |
| Windows cross-build (upstream method, `ubuntu:26.10` container, MinGW GCC 16 UCRT) | ⛔ **Blocked by this session's network policy.** The proxy refuses `mirror.msys2.org` (403), which provides wx 3.3 and the libs for MinGW. The ASIO SDK (`www.steinberg.net`) and the cv2pdb/VC-for-wine archives (GitHub release assets) will be needed next. The toolchain itself installed fine. Options: (a) allow those hosts for this environment, then I rerun the same script; (b) build on your Windows PC with `build-scripts\for-win64\prepare-windows.cmd` + `build-on-windows.cmd` (MSYS2); (c) rely on the fork's GitHub Actions (`build.yml` already builds win64). |
