/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestRenderWave.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>

static constexpr double SILENCE_DB = -999.0;
static constexpr double MISMATCH_DB = 999.0;
static constexpr uint16_t WAVE_FORMAT_IEEE_FLOAT = 3;

static void put_u32(std::ofstream &out, uint32_t value) {
  const char bytes[4] = {
    (char)(value & 0xFF),
    (char)((value >> 8) & 0xFF),
    (char)((value >> 16) & 0xFF),
    (char)((value >> 24) & 0xFF)};

  out.write(bytes, 4);
}

static void put_u16(std::ofstream &out, uint16_t value) {
  const char bytes[2] = {(char)(value & 0xFF), (char)((value >> 8) & 0xFF)};

  out.write(bytes, 2);
}

static uint32_t get_u32(const unsigned char *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t get_u16(const unsigned char *p) { return p[0] | (p[1] << 8); }

static double to_db(double rms) {
  return rms > 0.0 ? 20.0 * std::log10(rms) : SILENCE_DB;
}

bool GOTestRenderWave::Write(const std::string &path) const {
  std::ofstream out(path, std::ios::binary);
  const uint32_t nDataBytes = m_Samples.size() * sizeof(float);

  out.write("RIFF", 4);
  put_u32(out, 36 + nDataBytes);
  out.write("WAVEfmt ", 8);
  put_u32(out, 16);
  put_u16(out, WAVE_FORMAT_IEEE_FLOAT);
  put_u16(out, m_NChannels);
  put_u32(out, m_SampleRate);
  put_u32(out, m_SampleRate * m_NChannels * sizeof(float));
  put_u16(out, m_NChannels * sizeof(float));
  put_u16(out, 32);
  out.write("data", 4);
  put_u32(out, nDataBytes);
  // The test platforms (x86-64, aarch64) are little-endian like WAV
  out.write((const char *)m_Samples.data(), nDataBytes);
  return out.good();
}

bool GOTestRenderWave::read(
  const std::string &path, GOTestRenderWave &outWave) {
  std::ifstream in(path, std::ios::binary);
  std::vector<unsigned char> bytes(
    (std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  bool isOk = bytes.size() >= 44 && !memcmp(bytes.data(), "RIFF", 4)
    && !memcmp(bytes.data() + 8, "WAVEfmt ", 8)
    && get_u16(bytes.data() + 20) == WAVE_FORMAT_IEEE_FLOAT
    && get_u16(bytes.data() + 34) == 32
    && !memcmp(bytes.data() + 36, "data", 4);

  if (isOk) {
    const uint32_t nDataBytes = get_u32(bytes.data() + 40);

    isOk = nDataBytes <= bytes.size() - 44 && nDataBytes % sizeof(float) == 0;
    if (isOk) {
      outWave.m_NChannels = get_u16(bytes.data() + 22);
      outWave.m_SampleRate = get_u32(bytes.data() + 24);
      outWave.m_Samples.resize(nDataBytes / sizeof(float));
      memcpy(outWave.m_Samples.data(), bytes.data() + 44, nDataBytes);
    }
  }
  return isOk;
}

double GOTestRenderWave::GetRmsDb() const { return GetRmsDb(0, GetNFrames()); }

double GOTestRenderWave::GetRmsDb(unsigned fromFrame, unsigned toFrame) const {
  double sumSq = 0.0;
  unsigned nSamples = 0;

  for (unsigned i = fromFrame * m_NChannels, n = toFrame * m_NChannels;
       i < n && i < m_Samples.size();
       ++i, ++nSamples)
    sumSq += (double)m_Samples[i] * m_Samples[i];
  return nSamples ? to_db(std::sqrt(sumSq / nSamples)) : SILENCE_DB;
}

float GOTestRenderWave::GetMaxStep(unsigned fromFrame, unsigned toFrame) const {
  float maxStep = 0.0f;
  const unsigned nFrames = GetNFrames();

  for (unsigned frameI = fromFrame + 1; frameI < toFrame && frameI < nFrames;
       ++frameI)
    for (unsigned channelI = 0; channelI < m_NChannels; ++channelI) {
      const float step = std::fabs(
        m_Samples[frameI * m_NChannels + channelI]
        - m_Samples[(frameI - 1) * m_NChannels + channelI]);

      maxStep = std::max(maxStep, step);
    }
  return maxStep;
}

double GOTestRenderWave::residualDb(
  const GOTestRenderWave &a, const GOTestRenderWave &b) {
  double res = MISMATCH_DB;

  if (
    a.m_NChannels == b.m_NChannels && a.m_SampleRate == b.m_SampleRate
    && a.m_Samples.size() == b.m_Samples.size()) {
    double sumSq = 0.0;

    for (unsigned n = a.m_Samples.size(), i = 0; i < n; ++i) {
      const double diff = (double)a.m_Samples[i] - b.m_Samples[i];

      sumSq += diff * diff;
    }
    res = a.m_Samples.empty() ? SILENCE_DB
                              : to_db(std::sqrt(sumSq / a.m_Samples.size()));
  }
  return res;
}
