/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTRENDERWAVE_H
#define GOTESTRENDERWAVE_H

#include <string>
#include <vector>

/**
 * An interleaved floating-point audio clip of an offline render, with the
 * helpers to store it as a golden file and to compare two clips.
 */
struct GOTestRenderWave {
  unsigned m_NChannels = 2;
  unsigned m_SampleRate = 48000;
  /** Interleaved samples, m_NChannels per frame */
  std::vector<float> m_Samples;

  unsigned GetNFrames() const { return m_Samples.size() / m_NChannels; }

  /**
   * Writes the clip as a 32-bit IEEE float WAV file.
   * @param path the file to write
   * @return true on success
   */
  bool Write(const std::string &path) const;

  /**
   * Reads a clip written by Write(). Other WAV layouts are not supported.
   * @param path the file to read
   * @param outWave receives the clip
   * @return true on success
   */
  static bool read(const std::string &path, GOTestRenderWave &outWave);

  /**
   * @return the RMS of all samples in dBFS (1.0 = 0 dBFS); -999 for silence
   */
  double GetRmsDb() const;

  /**
   * @return the RMS of the frames [fromFrame, toFrame) over all channels in
   *   dBFS; -999 for silence or an empty range
   */
  double GetRmsDb(unsigned fromFrame, unsigned toFrame) const;

  /**
   * @return the largest absolute difference between two consecutive samples
   *   of one channel in the frames [fromFrame, toFrame): a click detector
   */
  float GetMaxStep(unsigned fromFrame, unsigned toFrame) const;

  /**
   * Compares two clips sample by sample.
   * @return the RMS of the difference in dBFS; +999 if the formats or the
   *   lengths differ, -999 if the clips are identical
   */
  static double residualDb(
    const GOTestRenderWave &a, const GOTestRenderWave &b);
};

#endif /* GOTESTRENDERWAVE_H */
