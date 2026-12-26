# qsim app profile: Heretic (openfpgaOS port), used to train profile-guided builds
name         = Heretic
elf_name     = heretic.elf
default_args = -iwad HERETIC.WAD -noautoload -config Heretic.cfg -extraconfig Heretic.cfg -saveprefix Heretic -timedemo demo1
result_line  = timed ([0-9]+) gametics
error_line   = Z_Malloc
slot = 1  os.bin      stub:135400
slot = 2  heretic.ini   config:heretic.ini.in
slot = 3  heretic.elf    stub:876096
slot = 4  HERETIC.WAD   data:heretic.wad
slot = 7  bank.ofsf   data:bank.ofsf
slot = 8  Heretic.cfg   nv
