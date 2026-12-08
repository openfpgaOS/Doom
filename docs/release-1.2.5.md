# Doom 1.2.5 for Analogue Pocket

2026-12-06. Pocket only; the MiSTer package stays at 1.2.0.

## Changes

- The os25 core now runs its CPU and memory at 95 MHz instead of 100 MHz,
  and meets timing. The design is the same as in 1.2.4 (openfpgaOS 9413095);
  only the clock changes. 1.2.4's 100 MHz core missed setup timing by
  0.381 ns. Some Pockets have less timing margin than others, and on those
  the overclocked core can corrupt memory and crash a few seconds into play
  with a red "CPU trap" screen (openfpgaOS/Doom#16).
- Frame rate can be up to 5% lower. Game speed, timers and music tempo follow
  the clock the core reports, so they are unchanged.

The executable and `os.bin` are unchanged from 1.2.4. The core carries the
same boot ROM as 1.2.4, the one `os.bin` was linked with; rebuilding the
1.2.4 core the same way at 100 MHz reproduces it bit for bit.

## Timing

Seed 32, the best of seeds 13-36 at 95 MHz, passes every timing check at
every corner: worst setup slack +0.146 ns, worst hold slack +0.061 ns. No
seed of 13-36 closes at 96 MHz; the best there is -0.032 ns.

The PLL runs a 950 MHz fractional VCO for an exact 95.0 MHz, with the SDRAM
chip clock at 216 degrees as at 100 MHz. SDRAM refresh is rescaled to 700
cycles (7.37 us).

## Verification

Timing is verified by static analysis only. This package has not yet been
played on a Pocket. Before a wider release it should be played on a known
good Pocket and on one that crashes with 1.2.4.

## Install

Extract the ZIP at the SD-card root and merge its folders. Put your WADs in
`Assets/doom/common/`. Install the whole ZIP: `doom.elf`, `os25.rbf_r` and
`os.bin` belong together. While Doom boots, the console shows
`Clock.............  95 MHz`.

## Executable and runtime identity

| Artifact | SHA-256 |
| --- | --- |
| doom.elf | `8c45b965e014483db8157f72546737289b1e19275b0b8d9d648ba240e25cafc7` |
| os25.rbf_r | `ef4d0ca950ce7c7ff1c4d0710bf6fce9eb9a334a9b1fa516fb24f9f70fe4a2b6` |
| os.bin | `103c8c0ac122c8b9a21b1c4f6da3075ed3ec0f1fb20ee30948e0bce65a5d8b57` |
