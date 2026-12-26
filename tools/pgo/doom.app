# qsim app profile: Doom (openfpgaOS port), used to train profile-guided builds
name         = Doom
elf_name     = doom.elf
default_args = -iwad DOOM2.WAD -noautoload -config Doom2.cfg -extraconfig Doom2.cfg -saveprefix Doom2 -timedemo demo1
result_line  = timed ([0-9]+) gametics
error_line   = Z_Malloc
slot = 1  os.bin      stub:135400
slot = 2  doom2.ini   config:doom2.ini.in
slot = 3  doom.elf    stub:876096
slot = 4  DOOM2.WAD   data:doom2.wad
slot = 7  bank.ofsf   data:bank.ofsf
slot = 8  Doom2.cfg   nv
