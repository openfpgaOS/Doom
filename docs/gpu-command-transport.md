# GPU command submission and startup ordering

The subsequent [Pocket upload/fence follow-up](../../openfpgaOS/docs/POCKET_UPLOAD_FOLLOWUP_20260914.md)
adds grouped uploads and starts fence tokens beyond the GPU's retained completed
value after initialization. This fixes early fence completion on soft reset and
applies to Doom's custom initializer as well as the shared SDK. New Pocket
simulation timings and packages are recorded in that report; the earlier SS1
measurements below describe their original builds.

The September 14, 2026 change enables the SDK's optional CPU command-ring
transport in Doom's custom GPU initialization. Commands are still constructed
in the same cached staging buffers. Supporting MiSTer cores accept those words
directly into ring BRAM, avoiding the SDRAM publication and DMA readback.
Capability detection and confirmation of the selected mode preserve DMA on
Pocket and older MiSTer cores. Initialization also invalidates the SDK's cached
transport and resident span header, so a GPU reset cannot reuse stale state.

The SS1 measurements also exposed a separate startup bug. `-warp`, other
autostart options and network starts called `G_InitNew` before
`I_InitGraphics`. Level precaching therefore ran before the GPU texture store
was available. The GPU probes subsequently succeeded, but the first level's
unregistered textures forced CPU rendering. Starting a level from the menu or
loading a save after graphics initialization did not have that problem.

Initial level creation now runs after graphics initialization and before the
first tic. It still calls `G_InitNew` with the original skill, episode, map and
gameplay flags. Demo recording writes its header after this initialization.
This ordering fix applies to both MiSTer and Pocket.

## Validation

- The initialization fixture uses the production Doom initializer and SDK
  transport selector. It covers older cores, direct submission, rejected mode
  selection, repeated initialization and staged/in-flight commands.
- A real host build starts an IWAD with `-warp`, with and without recording.
  Link wrappers verify graphics initialization precedes level creation and
  recording, and check that skill, fast-monster, respawn and no-monster flags
  survive unchanged.
- The existing sanitized smoothness/audio suite passes all 24 cases.
- 19,496 SDK command cases produce identical bytes, including Doom's validated
  span emitter.
- GPU RTL tests exercise Doom columns, parametric rows/columns, Q29 floors,
  masking and multi-chunk regression cases through direct submission, alongside
  the shared protocol/rendering suite. The additional direct-path run passes
  56 checks and 3,000 wrapping batches with ordinary and delayed memory replies.
- The SIGIL demo retains identical gameplay and software framebuffer results
  across 1,766 tics in the host comparison. Host runtime is not an FPGA speed
  measurement.

Run the new checks with a locally supplied IWAD:

```sh
python3 tools/check_gpu_init.py --output build/check-gpu-init
python3 tools/check_startup.py --output build/check-startup --iwad /path/to/DOOM.WAD
```

## Compiler scheduling

`-mtune=sifive-7-series` was also evaluated on MiSTer. With direct submission
already enabled, the SIGIL rotation fell from 55.42 to 55.08 completed FPS and
its minimum one-second count fell from 51 to 50. The experiment is not enabled
in the final Makefile. Compiler tuning that helped SM64 did not show a gain
in this Doom workload.

## Pocket

The startup and GPU state-reset fixes apply to Pocket. Its existing core does
not advertise the CPU-ring port, so it continues using DMA. MiSTer's compiler
scheduling settings are not enabled for Pocket: replaying captured SIGIL
renderer work on the Pocket CPU and SDRAM RTL took 7,630,463 cycles with the
existing settings and 7,636,005 with `-mtune=sifive-7-series`. Output hashes
matched, but the candidate used 0.07% more cycles. This fixture includes
approximate scanout contention and excludes full-frame GPU and audio timing.
There is no new measured Pocket gameplay FPS claim.

## Measurement scope

SS1 comparisons use the same existing 100 MHz core
(`090734818ed4a57ba6dd5eeda8c40eea4b2022ab04eb243476fe0e02d0f9772d`),
320×168 viewport, music enabled, and 30-second stationary rotations after a
five-second warmup. SIGIL starts omit monsters to keep the scene repeatable.
They do not represent every map or combat encounter.

The initial broken-startup SIGIL run achieved about 14.7 completed FPS. Fixing
startup alone restored about 54.3. This is recovery from an initialization bug,
not a general speedup over an already accelerated level. Transport comparisons
include the startup fix in every variant.

The firmware's last-present timestamp sometimes repeats across successive
present counters during these busy scenes. Comparisons therefore use the
timestamps at which completed frames are observed. The reported rates and
one-second minima are internal throughput measurements, not an external
measurement of physical display presentations. Samples stay in RAM during
capture; diagnostic save slots are written only after the timed interval.
The original save disk and reference slot are preserved.

Compact results are stored in
[`measurements/gpu-command-transport-20260914`](measurements/gpu-command-transport-20260914).


| Scene | DMA completed FPS | Direct completed FPS | Change | Lowest one-second counts, DMA → direct |
|---|---:|---:|---:|---:|
| SIGIL E3M1, one run per variant | 54.29 | 55.42 | +2.08% | 49 → 51 |
| SIGIL II E6M1, mean of two runs per variant | 39.88 | 42.80 | +7.31% | 34–35 → 37 |

SIGIL II used DMA/direct/direct/DMA order. Both direct runs measured 42.80
completed FPS; both DMA runs rounded to 39.9. All these runs recorded zero
MIDI catch-up budget overruns. This counter check does not replace listening
for audible artifacts.

The E1M1 reference-save rotation remains at 60.01 completed FPS, with no
observed frame interval over 25 ms and no MIDI catch-up overruns. Its worst
observed completion interval was 17.12 ms.

Normal MiSTer and Pocket ELF builds are in `build/optimization-20260914`.
Both fit the existing application BRAM allocation (14,152 of 14,336 bytes).
No new FPGA bitstream or clock change is required by these software changes;
direct submission activates only when the running core supports it.

The normal build is installed on the SS1 at `192.168.1.245` under
**Doom - GPU test**, **SIGIL - GPU test** and **SIGIL II - GPU test**. These use
the same tested 100 MHz core and the existing game/save volumes. The Doom
launcher loads reference slot 0; its contents were verified unchanged. The
benchmark used a separate save-volume copy. No release was published.
