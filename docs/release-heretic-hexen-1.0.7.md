# Heretic 1.0.7 and Hexen 1.0.7 for Analogue Pocket

2026-12-02. Pocket only; the MiSTer packages stay at 1.0.4.

## Changes

- New os25 core (openfpgaOS 9413095). The CPU goes first at the SDRAM while
  the GPU's command queue is short, but never twice in a row while something
  else waits. In a simulated os25 system running Doom II with the released
  Doom 1.2.3 executable, demo1 takes 2.7% and demo3 4.1% fewer cycles per
  frame, with identical pictures. It was not measured in these two games.

The executables and `os.bin` are unchanged from 1.0.6.

## Verification

Both games were played on a Pocket with this core and kernel, using the
1.0.5 executables. The 1.0.6 executables in this package have not been run
on a Pocket with it. If this version is less stable than 1.0.6 on your
Pocket, reinstall 1.0.6 and report it.

## Install

Extract the ZIP at the SD-card root and merge its folders. Put your WADs in
`Assets/heretic/common/` or `Assets/hexen/common/`. Install the whole ZIP:
the executable, `os25.rbf_r` and `os.bin` belong together.

The bundled os25 core is configured at 100 MHz and does not close main-clock
setup timing: seed 15 (best of seeds 13-40) has setup slack -0.381 ns and
worst hold +0.024 ns. This remains an overclocked build.

## Executable and runtime identity

| Artifact | SHA-256 |
| --- | --- |
| heretic.elf | `dbd87b842f5e25ed35504a7a44bcb91c5c9403cfb00b4dacddc0d99697647a33` |
| hexen.elf | `9a6c0bd58c56542dab14d0b668fd6a824d31885f52b4cce12d063fc22ed603e0` |
| os25.rbf_r | `0c08952d49284f0a123c13223f50372ff7f8f5b627110724ca6c3c79d7a420ae` |
| os.bin | `103c8c0ac122c8b9a21b1c4f6da3075ed3ec0f1fb20ee30948e0bce65a5d8b57` |
