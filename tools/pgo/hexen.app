# qsim app profile: Hexen (openfpgaOS port), used to train profile-guided builds
name         = Hexen
elf_name     = hexen.elf
default_args = -iwad HEXEN.WAD -noautoload -config Hexen.cfg -extraconfig Hexen.cfg -saveprefix Hexen -timedemo demo1
result_line  = timed ([0-9]+) gametics
error_line   = Z_Malloc
slot = 1  os.bin      stub:135400
slot = 2  hexen.ini   config:hexen.ini.in
slot = 3  hexen.elf    stub:876096
slot = 4  HEXEN.WAD   data:hexen.wad
slot = 7  bank.ofsf   data:bank.ofsf
slot = 8  Hexen.cfg   nv
