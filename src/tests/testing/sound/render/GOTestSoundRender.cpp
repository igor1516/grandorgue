/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestSoundRender.h"

#include <format>
#include <memory>
#include <vector>

#include "model/GOWindchest.h"
#include "sound/GOSoundOrganEngine.h"

#include "GOOrganController.h"
#include "GOTestRenderProvider.h"
#include "GOTestRenderer.h"
#include "GOTestScope.h"

const std::string GOTestSoundRender::TEST_NAME = "GOTestSoundRender";

static constexpr unsigned SAMPLE_RATE = 48000;
static constexpr unsigned N_SAMPLES_PER_BUFFER = 128;
static constexpr unsigned VELOCITY = 127;
/** The accepted difference from a golden render: far below audibility, but
 * above the float rounding differences between compilers */
static constexpr double MAX_RESIDUAL_DB = -100.0;

/** @return the frame number of a time in ms */
static constexpr unsigned ms(unsigned milliseconds) {
  return SAMPLE_RATE * milliseconds / 1000;
}

/** A pipe being played by a script: the provider and its sampler */
struct ScriptPipe {
  GOTestRenderProvider provider;
  unsigned windchestN = 0;
  GOSoundSampler *pSampler = nullptr;
};

/** Schedules the start and the stop of a pipe; stopAt 0 means never */
static void schedule_note(
  GOTestRenderer &renderer,
  ScriptPipe &pipe,
  unsigned startAt,
  unsigned stopAt) {
  renderer.At(startAt, [&pipe](GOSoundOrganEngine &engine) {
    pipe.pSampler = engine.GetSamplerPlayer().StartPipeSample(
      &pipe.provider, pipe.windchestN, 0, VELOCITY, 0, 0);
  });
  if (stopAt)
    renderer.At(stopAt, [&pipe](GOSoundOrganEngine &engine) {
      if (pipe.pSampler)
        engine.GetSamplerPlayer().StopSample(&pipe.provider, pipe.pSampler);
      pipe.pSampler = nullptr;
    });
}

/** @return a sustained pipe spec with the given period */
static GOTestRenderProvider::Spec sustained(unsigned nPeriodFrames) {
  GOTestRenderProvider::Spec spec;

  spec.sampleRate = SAMPLE_RATE;
  spec.nPeriodFrames = nPeriodFrames;
  spec.amplitude = 0.25f;
  spec.decayMs = 300;
  return spec;
}

void GOTestSoundRender::AssertMatchesGolden(
  const std::string &name, const GOTestRenderWave &wave) {
  std::string message;

  GOAssert(
    go_test_render_matches_golden(name, wave, MAX_RESIDUAL_DB, message),
    message);
}

void GOTestSoundRender::TestSustainedNoteWithRelease() {
  ScriptPipe pipe;

  pipe.windchestN
    = controller->AddWindchest(std::make_unique<GOWindchest>(*controller));
  pipe.provider.Create(controller->GetMemoryPool(), sustained(480));

  GOTestRenderer renderer(*controller, SAMPLE_RATE, N_SAMPLES_PER_BUFFER);

  renderer.Start({pipe.windchestN});
  schedule_note(renderer, pipe, 0, ms(500));

  const GOTestRenderWave wave = renderer.Render(ms(1000));

  GOAssert(
    wave.GetRmsDb(ms(100), ms(450)) > -50.0,
    std::format(
      "the note must sound, rms {:.1f} dBFS", wave.GetRmsDb(ms(100), ms(450))));
  GOAssert(
    wave.GetRmsDb(ms(900), ms(1000)) < -90.0,
    "the release must have decayed 400 ms after the key-up");
  AssertMatchesGolden("sustained_release", wave);
}

void GOTestSoundRender::TestPercussiveOneShotRingsOut() {
  ScriptPipe pipe;
  GOTestRenderProvider::Spec spec;

  spec.sampleRate = SAMPLE_RATE;
  spec.nPeriodFrames = 120;
  spec.amplitude = 0.5f;
  spec.isPercussive = true;
  spec.decayMs = 600;
  pipe.windchestN
    = controller->AddWindchest(std::make_unique<GOWindchest>(*controller));
  pipe.provider.Create(controller->GetMemoryPool(), spec);

  GOTestRenderer renderer(*controller, SAMPLE_RATE, N_SAMPLES_PER_BUFFER);

  renderer.Start({pipe.windchestN});
  // GOSoundingPipe does not keep the sampler of a one-shot, so the key-up
  // reaches no sampler: the bell rings on, like an unstopped one
  schedule_note(renderer, pipe, 0, 0);

  const GOTestRenderWave wave = renderer.Render(ms(800));

  GOAssert(
    wave.GetRmsDb(ms(200), ms(300)) > -50.0,
    "a percussive one-shot must ring on after the key-up");
  GOAssert(
    wave.GetRmsDb(ms(650), ms(800)) < -90.0,
    "the one-shot must end with its sample");
  AssertMatchesGolden("percussive_oneshot", wave);
}

/** Renders the chord of TestStaggeredChord() on a fresh engine */
static GOTestRenderWave render_staggered_chord(GOOrganController &controller) {
  static const unsigned PERIODS[] = {480, 360, 320, 240, 180, 160};
  const unsigned windchestNs[2] = {
    controller.AddWindchest(std::make_unique<GOWindchest>(controller)),
    controller.AddWindchest(std::make_unique<GOWindchest>(controller))};
  std::vector<std::unique_ptr<ScriptPipe>> moPipes;
  GOTestRenderer renderer(controller, SAMPLE_RATE, N_SAMPLES_PER_BUFFER);

  renderer.Start({windchestNs[0], windchestNs[1]});
  for (unsigned pipeI = 0; pipeI < std::size(PERIODS); ++pipeI) {
    auto &oPipe = moPipes.emplace_back(std::make_unique<ScriptPipe>());

    oPipe->windchestN = windchestNs[pipeI % 2];
    oPipe->provider.Create(
      controller.GetMemoryPool(), sustained(PERIODS[pipeI]));
    // Start every 50 ms, stop in reverse order, not on period boundaries
    schedule_note(
      renderer, *oPipe, ms(50 * pipeI) + 37, ms(700 - 60 * pipeI) + 91);
  }
  return renderer.Render(ms(1200));
}

void GOTestSoundRender::TestStaggeredChord() {
  const GOTestRenderWave wave = render_staggered_chord(*controller);

  GOAssert(wave.GetRmsDb(ms(300), ms(350)) > -50.0, "the chord must sound");
  AssertMatchesGolden("staggered_chord", wave);
}

void GOTestSoundRender::TestRenderIsDeterministic() {
  const GOTestRenderWave first = render_staggered_chord(*controller);
  const GOTestRenderWave second = render_staggered_chord(*controller);
  const double residualDb = GOTestRenderWave::residualDb(first, second);

  GOAssert(
    residualDb <= -999.0,
    std::format(
      "two renders of one script must be identical, residual {:.1f} dBFS",
      residualDb));
}

void GOTestSoundRender::run() {
  GO_RUN_TEST(TestSustainedNoteWithRelease())
  GO_RUN_TEST(TestPercussiveOneShotRingsOut())
  GO_RUN_TEST(TestStaggeredChord())
  GO_RUN_TEST(TestRenderIsDeterministic())
}
