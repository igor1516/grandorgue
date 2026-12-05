/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTRENDERPROVIDER_H
#define GOTESTRENDERPROVIDER_H

#include "sound/providers/GOSoundProvider.h"

class GOMemoryPool;

/**
 * A synthetic pipe for offline render tests: a sine tone generated in memory,
 * so the renders need no sample files and are exactly reproducible.
 *
 * Two shapes are supported:
 * - a sustained (flue-like) pipe: an attack that is one whole-period loop of
 *   the sine and a release section that continues the sine with an exponential
 *   decay;
 * - a percussive one-shot (bell-like) pipe: a single decaying sine without
 *   loops and without a release, as a Percussive=Y rank provides.
 */
class GOTestRenderProvider : public GOSoundProvider {
public:
  /** The parameters of a synthetic pipe */
  struct Spec {
    /** The sample rate of the generated sections */
    unsigned sampleRate = 48000;
    /** The period of the tone in frames; the frequency is
     * sampleRate / nPeriodFrames. An integer period keeps the loop seamless. */
    unsigned nPeriodFrames = 100;
    /** The peak amplitude, 0..1 of the 16-bit full scale */
    float amplitude = 0.5f;
    /** true for a one-shot decaying tone (no loop, no release) */
    bool isPercussive = false;
    /** The length of the release section (sustained) or of the whole one-shot
     * (percussive), in ms */
    unsigned decayMs = 200;
  };

  GOTestRenderProvider();

  /**
   * Generates the sections. May be called again to replace them.
   * @param pool the memory pool the sections are allocated in
   * @param spec the shape of the pipe
   */
  void Create(GOMemoryPool &pool, const Spec &spec);
};

#endif /* GOTESTRENDERPROVIDER_H */
