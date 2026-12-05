# Performance measurements

Every audio change of this fork is measured before and after with
`GrandOrgueBench` and the results are appended to the CSV files here.

## Tools

* `build-scripts/tools/gen-synthetic-organ.py` generates a freely
  redistributable "tutti organ". By default it has 40 sustained ranks and 1
  bell rank, 61 keys, 4 windchests and 2501 stereo 48 kHz pipes with attacks,
  loops and releases (about 600 MB). It needs Python 3 with numpy.
* `GrandOrgueBench` (built with GrandOrgue) loads any organ headless, draws
  all stops, holds a chord on every manual and times every audio callback.
  It uses a private temporary config, so your GrandOrgue settings and caches
  are neither read nor changed.

```
python3 build-scripts/tools/gen-synthetic-organ.py --out <dir>
GrandOrgueBench --buffers 128,256 -i polyphase --csv results.csv -l <label> <dir>/synthetic.organ
GrandOrgueBench --restrike-ms 250 ... # re-press the chord every 250 ms (release load)
GrandOrgueBench --couplers ...        # draw the couplers too
GrandOrgueBench --render out.wav ...  # save the output of the first buffer size
```

On Linux it needs a display (`xvfb-run -a GrandOrgueBench ...`), because the
organ loader builds the panel bitmaps too. On Windows run it from a console
next to `GrandOrgue.exe`. You can also point it at any of your own large
sample sets (`.organ` files).

## Columns

| Column | Meaning |
|---|---|
| `buffer`, `latency_ms` | buffer size and its own latency (`buffer / rate`); the device adds its own buffering, so the real output latency is higher |
| `p50_pct`, `p99_pct`, `max_pct` | time spent in one audio callback, in % of the buffer period. Over 100 % is a dropout. |
| `overruns` | callbacks over 100 % |
| `cpu_pct` | CPU time of all threads per audio second, in % of one core |
| `avg_voices`, `max_voices` | active samplers |

The callbacks are issued back to back, without waiting for a device. The
numbers therefore show the engine cost only: compare them **before/after on the
same machine**. For absolute numbers and the real round-trip latency, run
GrandOrgue itself on the target PC with ASIO or WASAPI (exclusive) and look at
the latency reported in the audio settings.

## Baseline (`baseline.csv`)

Upstream engine at fork start, 4 vCPU Intel Xeon @ 2.3 GHz VM (Linux, GCC 13,
Release), synthetic organ, 10-note chord × 41 ranks:

| Run | Buffer | p50 % | p99 % | max % | overruns | voices |
|---|---|---|---|---|---|---|
| tutti, polyphase | 128 | 6.6 | 16.2 | 41.3 | 0 | 401 |
| tutti, polyphase | 256 | 4.9 | 11.9 | 51.2 | 0 | 401 |
| tutti, sinc | 128 | 7.6 | 18.0 | 66.5 | 0 | 401 |
| tutti, sinc | 256 | 4.8 | 11.9 | 49.9 | 0 | 401 |
| tutti + restrike 250 ms, polyphase | 128 | 19.0 | 49.4 | 100.9 | 1 | 1628 (max 2130) |
| tutti + restrike 250 ms, polyphase | 256 | 12.2 | 32.2 | 48.0 | 0 | 1657 (max 2130) |

The maxima on a shared VM are noisy; p50/p99 are the comparable values.
