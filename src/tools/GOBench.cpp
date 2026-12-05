/*
 * Copyright 2006 Milan Digital Audio LLC
 * Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

/*
 * GrandOrgueBench: loads an organ headless, draws all stops (optionally the
 * couplers), holds a chord on every manual and measures how long each audio
 * callback takes, as a percentage of the buffer period. Used to compare the
 * CPU load of the sound engine before and after a change, at the buffer sizes
 * that matter for live playing (128 and 256 frames).
 *
 * The engine is driven exactly as by GrandOrgue itself
 * (GOOrganController::StartOrgan()), but the callbacks are issued back to back
 * by this tool instead of an audio device, so no device is needed and the
 * device latency is not included: see --help.
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

#include <wx/app.h>
#include <wx/cmdline.h>
#include <wx/filename.h>
#include <wx/frame.h>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/thread.h>
#include <wx/tokenzr.h>

#include "config/GOConfig.h"
#include "loader/GOProgressMonitor.h"
#include "midi/GOMidiSystem.h"
#include "model/GOCoupler.h"
#include "model/GOManual.h"
#include "model/GOStop.h"
#include "sound/GOSoundOrganEngine.h"
#include "sound/GOSoundSystem.h"
#include "sound/buffer/GOSoundBufferPlanarMutable.h"

#include "GOOrgan.h"
#include "GOOrganController.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace {

/** The CPU time of the whole process (all threads), in seconds */
double get_process_cpu_seconds() {
  double seconds = 0.0;
#ifdef _WIN32
  FILETIME creation, exit, kernel, user;

  if (GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
    const auto toSeconds = [](const FILETIME &time) {
      return (((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime)
        * 1e-7;
    };

    seconds = toSeconds(kernel) + toSeconds(user);
  }
#else
  struct rusage usage;

  if (!getrusage(RUSAGE_SELF, &usage))
    seconds = usage.ru_utime.tv_sec + usage.ru_utime.tv_usec * 1e-6
      + usage.ru_stime.tv_sec + usage.ru_stime.tv_usec * 1e-6;
#endif
  return seconds;
}

class GOBenchProgressMonitor : public GOProgressMonitor {
public:
  void Setup(long max, const wxString &title, const wxString &msg) override {}
  void Reset(long max, const wxString &msg) override {}
  bool Update(unsigned value, const wxString &msg) override { return true; }
};

/** The results of one measured configuration */
struct BenchResult {
  unsigned nSamplesPerBuffer;
  unsigned nCallbacks;
  double p50Percent;
  double p99Percent;
  double maxPercent;
  unsigned nOverruns;
  double cpuPercent;
  unsigned avgVoices;
  unsigned maxVoices;
};

/** @return the q-quantile (0..1) of sorted values */
double quantile(const std::vector<double> &sorted, double q) {
  return sorted.empty()
    ? 0.0
    : sorted[std::min<size_t>(sorted.size() - 1, (size_t)(q * sorted.size()))];
}

/** Writes interleaved float stereo as a 32-bit float WAV file */
void write_float_wav(
  const wxString &path, const std::vector<float> &samples, unsigned rate) {
  std::ofstream out(path.ToStdString(), std::ios::binary);
  const auto put = [&out](uint32_t value, unsigned nBytes) {
    for (unsigned byteI = 0; byteI < nBytes; ++byteI)
      out.put((char)((value >> (8 * byteI)) & 0xFF));
  };
  const uint32_t nDataBytes = samples.size() * sizeof(float);

  out.write("RIFF", 4);
  put(36 + nDataBytes, 4);
  out.write("WAVEfmt ", 8);
  put(16, 4);
  put(3, 2); // IEEE float
  put(2, 2);
  put(rate, 4);
  put(rate * 2 * sizeof(float), 4);
  put(2 * sizeof(float), 2);
  put(32, 2);
  out.write("data", 4);
  put(nDataBytes, 4);
  out.write((const char *)samples.data(), nDataBytes);
}

} // namespace

class GOBenchApp : public wxApp {
private:
  static const wxCmdLineEntryDesc CMD_LINE_DESC[];

  wxString m_OdfPath;
  wxString m_CsvPath;
  wxString m_RenderPath;
  wxString m_Label;
  std::vector<unsigned> m_BufferSizes;
  std::vector<unsigned> m_ChordNotes;
  unsigned m_SampleRate = 48000;
  unsigned m_Interpolation = 1;
  /** 0 means the GrandOrgue default: the number of CPUs */
  unsigned m_NThreads = 0;
  unsigned m_Seconds = 10;
  unsigned m_RestrikeMs = 0;
  bool m_IsWithCouplers = false;

  /** Draws all stops (and couplers) and presses the chord on every manual */
  void PressTutti(GOOrganController &controller, bool isOn);

  /**
   * Holds the tutti and issues the audio callbacks through the sound system,
   * as an audio device does, timing each of them.
   */
  BenchResult Measure(
    GOOrganController &controller,
    GOSoundSystem &soundSystem,
    unsigned nSamplesPerBuffer,
    std::vector<float> *pRender);

public:
  void OnInitCmdLine(wxCmdLineParser &parser) override;
  bool OnCmdLineParsed(wxCmdLineParser &parser) override;
  bool OnInit() override;
  int OnRun() override;
};

IMPLEMENT_APP_CONSOLE(GOBenchApp)

const wxCmdLineEntryDesc GOBenchApp::CMD_LINE_DESC[] = {
  {wxCMD_LINE_SWITCH,
   "h",
   "help",
   "show this help. The measured time is the time of the callbacks only; the "
   "real output latency adds the device buffering (see the audio settings)",
   wxCMD_LINE_VAL_NONE,
   wxCMD_LINE_OPTION_HELP},
  {wxCMD_LINE_OPTION,
   "b",
   "buffers",
   "comma separated buffer sizes in frames (default 128,256)",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "r",
   "rate",
   "sample rate (default 48000)",
   wxCMD_LINE_VAL_NUMBER,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "i",
   "interpolation",
   "linear, polyphase (default) or sinc",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "t",
   "threads",
   "auxiliary audio threads (default: the number of CPUs, as GrandOrgue)",
   wxCMD_LINE_VAL_NUMBER,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "s",
   "seconds",
   "measured audio seconds per buffer size (default 10)",
   wxCMD_LINE_VAL_NUMBER,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "n",
   "notes",
   "comma separated MIDI notes of the chord (default a 10-note chord)",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "",
   "restrike-ms",
   "release and press the chord again every this many ms (default 0 = hold)",
   wxCMD_LINE_VAL_NUMBER,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_SWITCH,
   "c",
   "couplers",
   "also draw all couplers",
   wxCMD_LINE_VAL_NONE,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "",
   "csv",
   "append the results to this CSV file",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "",
   "render",
   "write the output of the first buffer size to this float WAV file",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_OPTION,
   "l",
   "label",
   "a label for the CSV rows, e.g. a commit id",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_PARAM,
   nullptr,
   nullptr,
   "organ definition file (.organ)",
   wxCMD_LINE_VAL_STRING,
   wxCMD_LINE_PARAM_OPTIONAL},
  {wxCMD_LINE_NONE}};

/** Parses "1,2,3" into numbers */
static std::vector<unsigned> parse_list(const wxString &text) {
  std::vector<unsigned> values;
  wxStringTokenizer tokens(text, ",");

  while (tokens.HasMoreTokens()) {
    unsigned long value;

    if (tokens.GetNextToken().ToULong(&value))
      values.push_back((unsigned)value);
  }
  return values;
}

void GOBenchApp::OnInitCmdLine(wxCmdLineParser &parser) {
  parser.SetDesc(CMD_LINE_DESC);
  parser.SetSwitchChars("-");
}

bool GOBenchApp::OnCmdLineParsed(wxCmdLineParser &parser) {
  wxString text;
  long number;
  bool isOk = parser.GetParamCount() == 1;

  if (isOk)
    m_OdfPath = parser.GetParam(0);
  m_BufferSizes = parse_list(parser.Found("b", &text) ? text : "128,256");
  m_ChordNotes = parse_list(
    parser.Found("n", &text) ? text : "36,43,48,52,55,60,64,67,72,79");
  if (parser.Found("r", &number))
    m_SampleRate = number;
  if (parser.Found("i", &text))
    m_Interpolation = text == "linear" ? 0 : text == "sinc" ? 2 : 1;
  if (parser.Found("t", &number))
    m_NThreads = number;
  if (parser.Found("s", &number))
    m_Seconds = std::max(1L, number);
  if (parser.Found("restrike-ms", &number))
    m_RestrikeMs = number;
  m_IsWithCouplers = parser.Found("c");
  parser.Found("csv", &m_CsvPath);
  parser.Found("render", &m_RenderPath);
  parser.Found("l", &m_Label);
  if (!isOk)
    parser.Usage();
  return isOk && !m_BufferSizes.empty();
}

bool GOBenchApp::OnInit() {
  wxLog::SetActiveTarget(new wxLogStream(&std::cerr));
  wxLog::SetLogLevel(wxLOG_Warning);
  wxImage::AddHandler(new wxPNGHandler);
  wxImage::AddHandler(new wxJPEGHandler);
  wxImage::AddHandler(new wxBMPHandler);
  wxImage::AddHandler(new wxGIFHandler);

  const bool isOk = wxApp::OnInit();

  // GrandOrgue posts some display updates to the top window (e.g.
  // GOSetter::PreparePlayback()), so a hidden one must exist
  if (isOk)
    SetTopWindow(new wxFrame(nullptr, wxID_ANY, "GrandOrgueBench"));
  return isOk;
}

void GOBenchApp::PressTutti(GOOrganController &controller, bool isOn) {
  for (unsigned manualI = controller.GetFirstManualIndex(),
                nManuals = controller.GetManualAndPedalCount();
       manualI <= nManuals;
       ++manualI) {
    GOManual *pManual = controller.GetManual(manualI);

    if (pManual) {
      for (unsigned n = pManual->GetStopCount(), i = 0; i < n; ++i)
        pManual->GetStop(i)->SetButtonState(true);
      if (m_IsWithCouplers)
        for (unsigned n = pManual->GetCouplerCount(), i = 0; i < n; ++i)
          pManual->GetCoupler(i)->SetButtonState(true);
      for (unsigned note : m_ChordNotes)
        pManual->SetMidiNoteState(note, isOn ? 127 : 0);
    }
  }
}

BenchResult GOBenchApp::Measure(
  GOOrganController &controller,
  GOSoundSystem &soundSystem,
  unsigned nSamplesPerBuffer,
  std::vector<float> *pRender) {
  using Clock = std::chrono::steady_clock;

  GOSoundOrganEngine &engine = controller.GetSoundEngine();
  const double periodSeconds = (double)nSamplesPerBuffer / m_SampleRate;
  const unsigned nWarmup = (unsigned)(1.0 / periodSeconds);
  const unsigned nMeasured = (unsigned)(m_Seconds / periodSeconds);
  const unsigned restrikeEvery = m_RestrikeMs
    ? std::max(1u, (unsigned)(m_RestrikeMs / 1000.0 / periodSeconds))
    : 0;
  std::vector<double> percents;
  BenchResult result{};
  uint64_t sumVoices = 0;

  percents.reserve(nMeasured);
  PressTutti(controller, true);

  double cpuStart = 0.0;

  for (unsigned callbackI = 0; callbackI < nWarmup + nMeasured; ++callbackI) {
    if (callbackI == nWarmup)
      cpuStart = get_process_cpu_seconds();
    if (restrikeEvery && callbackI % restrikeEvery == restrikeEvery / 2) {
      PressTutti(controller, false);
      PressTutti(controller, true);
    }

    GO_DECLARE_LOCAL_SOUND_BUFFER_PLANAR(buffer, 2, nSamplesPerBuffer);
    const auto start = Clock::now();

    soundSystem.AudioCallback(0, buffer);

    const double seconds
      = std::chrono::duration<double>(Clock::now() - start).count();

    if (callbackI >= nWarmup) {
      const double percent = 100.0 * seconds / periodSeconds;
      const unsigned nVoices = engine.GetUsedSamplerCount();

      percents.push_back(percent);
      result.nOverruns += percent > 100.0 ? 1 : 0;
      result.maxVoices = std::max(result.maxVoices, nVoices);
      sumVoices += nVoices;
    }
    if (pRender) {
      const float *pLeft = buffer.GetChannelBuffer(0).GetData();
      const float *pRight = buffer.GetChannelBuffer(1).GetData();

      for (unsigned frameI = 0; frameI < nSamplesPerBuffer; ++frameI) {
        pRender->push_back(pLeft[frameI]);
        pRender->push_back(pRight[frameI]);
      }
    }
  }

  const double cpuSeconds = get_process_cpu_seconds() - cpuStart;

  PressTutti(controller, false);
  std::sort(percents.begin(), percents.end());
  result.nSamplesPerBuffer = nSamplesPerBuffer;
  result.nCallbacks = nMeasured;
  result.p50Percent = quantile(percents, 0.5);
  result.p99Percent = quantile(percents, 0.99);
  result.maxPercent = percents.empty() ? 0.0 : percents.back();
  result.cpuPercent = 100.0 * cpuSeconds / (nMeasured * periodSeconds);
  result.avgVoices = nMeasured ? sumVoices / nMeasured : 0;
  return result;
}

int GOBenchApp::OnRun() {
  static const char *const INTERPOLATION_NAMES[]
    = {"linear", "polyphase", "sinc"};
  int exitCode = 0;
  // A private config: the user's GrandOrgue settings are neither read nor
  // changed, and no cache is written
  const wxString confPath = wxFileName::CreateTempFileName("gobench");
  GOConfig config("gobench", confPath.ToStdString());

  const unsigned nCpus = std::max(1, wxThread::GetCPUCount());

  // Load() of the empty private file sets the defaults and the resource
  // directory (the metronome sounds); the bench settings override them
  config.Load();
  config.ManageCache(false);
  config.Concurrency(m_NThreads ? m_NThreads : nCpus);
  config.ReleaseConcurrency(nCpus);
  config.LoadConcurrency(nCpus);
  config.m_InterpolationType(m_Interpolation);
  config.ManagePolyphony(false);
  config.PolyphonyLimit(100000);
  config.RandomizeSpeaking(false);

  GOOrganController *pController = new GOOrganController(config);
  GOBenchProgressMonitor monitor;
  const auto loadStart = std::chrono::steady_clock::now();
  const wxString error
    = pController->Load(GOOrgan(m_OdfPath), wxEmptyString, false, monitor);
  const double loadSeconds = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - loadStart)
                               .count();

  if (!error.IsEmpty()) {
    std::cerr << "Cannot load " << m_OdfPath << ": " << error << std::endl;
    exitCode = 1;
  } else {
    GOSoundSystem soundSystem(config);
    GOMidiSystem midi(config);
    const bool isNewCsv = !m_CsvPath.IsEmpty() && !wxFileExists(m_CsvPath);
    std::ofstream csv;

    if (!m_CsvPath.IsEmpty())
      csv.open(m_CsvPath.ToStdString(), std::ios::app);
    if (isNewCsv)
      csv << "label,organ,rate,interpolation,threads,buffer,latency_ms,"
             "callbacks,p50_pct,p99_pct,max_pct,overruns,cpu_pct,"
             "avg_voices,max_voices\n";
    printf(
      "%s: loaded in %.1f s, %s interpolation, %u Hz\n",
      (const char *)m_OdfPath.utf8_str(),
      loadSeconds,
      INTERPOLATION_NAMES[m_Interpolation],
      m_SampleRate);
    printf(
      "%7s %9s %8s %8s %8s %9s %8s %7s %7s\n",
      "buffer",
      "latency",
      "p50 %",
      "p99 %",
      "max %",
      "overruns",
      "cpu %",
      "voices",
      "max");
    for (unsigned bufferI = 0; bufferI < m_BufferSizes.size(); ++bufferI) {
      const unsigned nSamplesPerBuffer = m_BufferSizes[bufferI];
      std::vector<float> render;
      const bool isRendering = bufferI == 0 && !m_RenderPath.IsEmpty();

      soundSystem.SetSampleRate(m_SampleRate);
      soundSystem.SetSamplesPerBuffer(nSamplesPerBuffer);
      pController->StartOrgan(soundSystem, midi);

      const BenchResult res = Measure(
        *pController,
        soundSystem,
        nSamplesPerBuffer,
        isRendering ? &render : nullptr);

      // A device keeps calling back while the organ stops, and the stop
      // waits for a period boundary: emulate it
      std::atomic<bool> isStopping(true);
      std::thread feeder([&soundSystem, &isStopping, nSamplesPerBuffer]() {
        while (isStopping.load()) {
          GO_DECLARE_LOCAL_SOUND_BUFFER_PLANAR(buffer, 2, nSamplesPerBuffer);

          soundSystem.AudioCallback(0, buffer);
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      });

      pController->StopOrgan(soundSystem);
      isStopping.store(false);
      feeder.join();
      if (isRendering)
        write_float_wav(m_RenderPath, render, m_SampleRate);

      // The latency of the buffer alone; the device adds its own
      const double latencyMs = 1000.0 * nSamplesPerBuffer / m_SampleRate;

      printf(
        "%7u %7.2fms %8.1f %8.1f %8.1f %9u %8.1f %7u %7u\n",
        nSamplesPerBuffer,
        latencyMs,
        res.p50Percent,
        res.p99Percent,
        res.maxPercent,
        res.nOverruns,
        res.cpuPercent,
        res.avgVoices,
        res.maxVoices);
      if (csv.is_open())
        csv << m_Label << ',' << wxFileName(m_OdfPath).GetName() << ','
            << m_SampleRate << ',' << INTERPOLATION_NAMES[m_Interpolation]
            << ',' << config.Concurrency() << ',' << nSamplesPerBuffer << ','
            << latencyMs << ',' << res.nCallbacks << ',' << res.p50Percent
            << ',' << res.p99Percent << ',' << res.maxPercent << ','
            << res.nOverruns << ',' << res.cpuPercent << ',' << res.avgVoices
            << ',' << res.maxVoices << '\n';
    }
  }
  pController->Clear();
  delete pController;
  wxRemoveFile(confPath);
  GetTopWindow()->Destroy();
  return exitCode;
}
