/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestRenderer.h"

#include <cstdlib>
#include <format>
#include <set>

#include "sound/GOSoundOrganEngine.h"
#include "sound/buffer/GOSoundBufferPlanarMutable.h"

#include "GOOrganController.h"

static constexpr unsigned N_CHANNELS = 2;

GOTestRenderer::GOTestRenderer(
  GOOrganController &controller,
  unsigned sampleRate,
  unsigned nSamplesPerBuffer)
  : r_controller(controller),
    r_engine(controller.GetSoundEngine()),
    m_SampleRate(sampleRate),
    m_NSamplesPerBuffer(nSamplesPerBuffer),
    m_IsStarted(false) {}

GOTestRenderer::~GOTestRenderer() {
  if (m_IsStarted) {
    r_engine.SetStreaming(false);
    r_engine.SetUsed(false);
    r_engine.StopEngine();
    r_engine.DestroyEngine();
  }
}

void GOTestRenderer::Start(const std::vector<unsigned> &windchestNs) {
  // Everything that could make two renders of one script differ is off
  r_engine.SetNAudioGroups(1);
  r_engine.SetNAuxThreads(0);
  r_engine.SetRandomizeSpeaking(false);

  const auto configs = GOSoundOrganEngine::createDefaultOutputConfigs(1);

  r_engine.BuildEngine({configs[0]}, m_NSamplesPerBuffer, m_SampleRate);

  std::set<std::pair<unsigned, unsigned>> routes;

  for (unsigned windchestN : windchestNs)
    routes.insert({windchestN, 0});

  GOSoundOrganEngine::AudioGroupRoutingChange routingChange
    = r_engine.PrepareSoundRoutingFor(routes);

  r_engine.CommitSoundRoutingFor(std::move(routingChange));
  r_engine.StartEngine();
  r_engine.SetUsed(true);
  r_engine.SetStreaming(true);
  m_IsStarted = true;
}

void GOTestRenderer::At(unsigned frame, Action fAction) {
  m_Actions.emplace(frame, std::move(fAction));
}

GOTestRenderWave GOTestRenderer::Render(unsigned nFrames) {
  GOTestRenderWave wave;
  const unsigned nPeriods
    = (nFrames + m_NSamplesPerBuffer - 1) / m_NSamplesPerBuffer;

  wave.m_NChannels = N_CHANNELS;
  wave.m_SampleRate = m_SampleRate;
  wave.m_Samples.reserve(nPeriods * m_NSamplesPerBuffer * N_CHANNELS);

  auto actionIt = m_Actions.begin();

  for (unsigned periodI = 0; periodI < nPeriods; ++periodI) {
    const unsigned periodEnd = (periodI + 1) * m_NSamplesPerBuffer;

    for (; actionIt != m_Actions.end() && actionIt->first < periodEnd;
         ++actionIt)
      actionIt->second(r_engine);

    GO_DECLARE_LOCAL_SOUND_BUFFER_PLANAR(
      buffer, N_CHANNELS, m_NSamplesPerBuffer);

    r_engine.ProcessAudioCallback(0, buffer);

    const float *pLeft = buffer.GetChannelBuffer(0).GetData();
    const float *pRight = buffer.GetChannelBuffer(1).GetData();

    for (unsigned frameI = 0; frameI < m_NSamplesPerBuffer; ++frameI) {
      wave.m_Samples.push_back(pLeft[frameI]);
      wave.m_Samples.push_back(pRight[frameI]);
    }
  }
  return wave;
}

/** @return the value of the environment variable, or "" */
static std::string get_env(const char *name) {
  const char *value = std::getenv(name);

  return value ? value : "";
}

bool go_test_render_matches_golden(
  const std::string &name,
  const GOTestRenderWave &wave,
  double maxResidualDb,
  std::string &outMessage) {
  const std::string goldenPath
    = std::string(GO_TEST_RESOURCES_DIR) + "/render/" + name + ".wav";
  const std::string outDir = get_env("GO_RENDER_OUT_DIR");
  bool isMatching = false;

  if (!outDir.empty())
    wave.Write(outDir + "/" + name + ".wav");

  if (get_env("GO_UPDATE_RENDER_GOLDENS") == "1") {
    isMatching = wave.Write(goldenPath);
    outMessage = isMatching ? "" : "cannot write " + goldenPath;
  } else {
    GOTestRenderWave golden;

    if (!GOTestRenderWave::read(goldenPath, golden))
      outMessage = "cannot read the golden file " + goldenPath
        + " (run with GO_UPDATE_RENDER_GOLDENS=1 to create it)";
    else {
      const double residualDb = GOTestRenderWave::residualDb(wave, golden);

      isMatching = residualDb <= maxResidualDb;
      outMessage = std::format(
        "render {} differs from its golden file: residual {:.1f} dBFS, "
        "accepted {:.1f} dBFS",
        name,
        residualDb,
        maxResidualDb);
    }
  }
  return isMatching;
}
