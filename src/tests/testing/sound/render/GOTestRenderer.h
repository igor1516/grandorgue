/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTRENDERER_H
#define GOTESTRENDERER_H

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "GOTestRenderWave.h"

class GOOrganController;
class GOSoundOrganEngine;

/**
 * Renders scripted events through a real GOSoundOrganEngine offline, for
 * regression tests of the sound engine that compare whole WAV clips.
 *
 * The engine runs without auxiliary threads, without randomized speaking and
 * with one stereo output, so a render depends only on the script, the sample
 * rate and the buffer size. An action scheduled at a frame runs before the
 * period that contains this frame, as events from MIDI or the GUI do.
 *
 * Usage: construct, Start() with the windchests to route, schedule actions
 * with At(), then Render(). The destructor stops and destroys the engine.
 */
class GOTestRenderer {
public:
  /** An action on the engine, e.g. starting or stopping a sample */
  using Action = std::function<void(GOSoundOrganEngine &)>;

private:
  GOOrganController &r_controller;
  GOSoundOrganEngine &r_engine;
  const unsigned m_SampleRate;
  const unsigned m_NSamplesPerBuffer;
  bool m_IsStarted;
  /** The scheduled actions: the frame -> the actions in the order of At() */
  std::multimap<unsigned, Action> m_Actions;

public:
  /**
   * @param controller the organ controller owning the engine
   * @param sampleRate the sample rate of the render
   * @param nSamplesPerBuffer the period size
   */
  GOTestRenderer(
    GOOrganController &controller,
    unsigned sampleRate,
    unsigned nSamplesPerBuffer);
  ~GOTestRenderer();

  /**
   * Builds and starts the engine and routes the windchests to audio group 0.
   * @param windchestNs the 1-based windchest numbers the actions play on
   */
  void Start(const std::vector<unsigned> &windchestNs);

  /** @return the engine, valid after Start() */
  GOSoundOrganEngine &GetEngine() { return r_engine; }

  /**
   * Schedules an action.
   * @param frame the frame before the period of which the action runs
   * @param fAction the action
   */
  void At(unsigned frame, Action fAction);

  /**
   * Runs the engine and collects its output, running the scheduled actions
   * on the way.
   * @param nFrames the length of the render; rounded up to whole periods
   * @return the stereo output
   */
  GOTestRenderWave Render(unsigned nFrames);
};

/**
 * Compares a render with its golden file in
 * GO_TEST_RESOURCES_DIR/render/<name>.wav.
 *
 * With the environment variable GO_UPDATE_RENDER_GOLDENS=1 the golden file is
 * (re)written from the render instead, and the comparison passes. With
 * GO_RENDER_OUT_DIR set, every render is also written there, for listening.
 *
 * @param name the name of the golden file without the extension
 * @param wave the render
 * @param maxResidualDb the largest accepted RMS of the difference, in dBFS
 * @param outMessage receives a description of a failure
 * @return true if the render matches the golden file
 */
bool go_test_render_matches_golden(
  const std::string &name,
  const GOTestRenderWave &wave,
  double maxResidualDb,
  std::string &outMessage);

#endif /* GOTESTRENDERER_H */
