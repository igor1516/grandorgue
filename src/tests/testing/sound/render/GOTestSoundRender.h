/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTSOUNDRENDER_H
#define GOTESTSOUNDRENDER_H

#include <string>

#include "GOTest.h"

struct GOTestRenderWave;

/**
 * Offline render regression tests of the sound engine: scripted notes on
 * synthetic pipes are rendered through GOSoundOrganEngine and compared with
 * golden WAV files in src/tests/testing/resources/render.
 *
 * The goldens pin the behaviour of the engine before a change; a change that
 * is off by default must keep every render within MAX_RESIDUAL_DB of them.
 * Regenerate them deliberately with GO_UPDATE_RENDER_GOLDENS=1.
 */
class GOTestSoundRender : public GOCommonControllerTest {
private:
  static const std::string TEST_NAME;

  /** Asserts that the render matches its golden file */
  void AssertMatchesGolden(
    const std::string &name, const GOTestRenderWave &wave);

  /** A looped pipe held for 0.5 s, then released: attack, loop, release */
  void TestSustainedNoteWithRelease();

  /** A percussive one-shot pipe rings out regardless of the key-up */
  void TestPercussiveOneShotRingsOut();

  /** Six pipes started and stopped at different times on two windchests */
  void TestStaggeredChord();

  /** Two renders of one script are bit-identical */
  void TestRenderIsDeterministic();

public:
  std::string GetName() override { return TEST_NAME; }
  void run() override;
};

#endif /* GOTESTSOUNDRENDER_H */
