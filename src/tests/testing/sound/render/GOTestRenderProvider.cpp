/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestRenderProvider.h"

#include <cmath>
#include <numbers>
#include <vector>

#include "sound/playing/GOSoundAudioSection.h"

#include "GOBuffer.h"
#include "GOWaveLoop.h"

/** The 16-bit full scale, with some headroom like the engine tests use */
static constexpr double FULL_SCALE = 0x7FF0;
/** The decay reaches -60 dB at the end of the decaying section */
static constexpr double DECAY_DB = -60.0;

/**
 * Fills pData with a sine that decays exponentially from amplitude to
 * DECAY_DB over nFrames
 */
static void fill_decaying_sine(
  int16_t *pData, unsigned nFrames, unsigned nPeriodFrames, double amplitude) {
  const double radsPerFrame = 2.0 * std::numbers::pi / nPeriodFrames;
  const double decayPerFrame
    = nFrames ? std::pow(10.0, DECAY_DB / 20.0 / nFrames) : 1.0;
  double envelope = amplitude;

  for (unsigned frameI = 0; frameI < nFrames; ++frameI) {
    pData[frameI]
      = (int16_t)std::lround(envelope * std::sin(radsPerFrame * frameI));
    envelope *= decayPerFrame;
  }
}

GOTestRenderProvider::GOTestRenderProvider() { m_Gain = 1.0f; }

void GOTestRenderProvider::Create(GOMemoryPool &pool, const Spec &spec) {
  ClearData();

  const double amplitude = FULL_SCALE * spec.amplitude;
  const unsigned nDecayFrames = spec.sampleRate * spec.decayMs / 1000;
  AttackSelector attackInfo;

  attackInfo.m_WaveTremulantStateFor = BOOL3_DEFAULT;
  attackInfo.min_attack_velocity = 0;
  attackInfo.max_released_time = -1;
  m_AttackInfo.push_back(attackInfo);
  m_Attack.push_back(new GOSoundAudioSection(pool));

  if (spec.isPercussive) {
    GOBuffer<int16_t> data(nDecayFrames);

    fill_decaying_sine(data.get(), nDecayFrames, spec.nPeriodFrames, amplitude);
    m_Attack[0]->Setup(
      nullptr,
      nullptr,
      data.get(),
      GOWave::SF_SIGNEDSHORT_16,
      1,
      spec.sampleRate,
      nDecayFrames,
      nullptr,
      BOOL3_DEFAULT,
      false,
      0,
      0);
  } else {
    // The attack is one period of the sine, looped; the release continues
    // the sine from phase 0 with an exponential decay
    const unsigned nPeriodFrames = spec.nPeriodFrames;
    GOBuffer<int16_t> data(nPeriodFrames + nDecayFrames);
    const double radsPerFrame = 2.0 * std::numbers::pi / nPeriodFrames;
    GOWaveLoop loop;

    for (unsigned frameI = 0; frameI < nPeriodFrames; ++frameI)
      data.get()[frameI]
        = (int16_t)std::lround(amplitude * std::sin(radsPerFrame * frameI));
    fill_decaying_sine(
      data.get() + nPeriodFrames, nDecayFrames, nPeriodFrames, amplitude);

    loop.m_StartPosition = 0;
    loop.m_EndPosition = nPeriodFrames - 1;

    const std::vector<GOWaveLoop> loops{loop};

    m_Attack[0]->Setup(
      nullptr,
      nullptr,
      data.get(),
      GOWave::SF_SIGNEDSHORT_16,
      1,
      spec.sampleRate,
      nPeriodFrames,
      &loops,
      BOOL3_DEFAULT,
      false,
      0,
      0);

    ReleaseSelector releaseInfo;

    releaseInfo.m_WaveTremulantStateFor = BOOL3_DEFAULT;
    releaseInfo.max_playback_time = -1;
    m_ReleaseInfo.push_back(releaseInfo);
    m_Release.push_back(new GOSoundAudioSection(pool));
    m_Release[0]->Setup(
      nullptr,
      nullptr,
      data.get() + nPeriodFrames,
      GOWave::SF_SIGNEDSHORT_16,
      1,
      spec.sampleRate,
      nDecayFrames,
      nullptr,
      BOOL3_DEFAULT,
      false,
      0,
      0);
  }
  ComputeReleaseAlignmentInfo();
}
