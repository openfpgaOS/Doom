Execution profile of Heretic

pgo/heretic-profile/ holds GCC 13.2 counter files (.gcda), one per source file. The build compiles every file with its
counters: GCC then knows which branches are taken, which functions are hot and which code hardly ever runs. The files
contain execution counts, no data from a WAD and no executable code.

Training: the app simulator (qsim) plays demo2 and demo3 of HERETIC.WAD with -timedemo. Test: demo1, which the training
did not use. Effect on demo1: 12.3% less CPU time (simulated).
All 877 pictures are the same.

The object names in the counter files start with /heretic-profile/, a made-up path. GCC mixes the object name into the
profile IDs of static functions; training and use both pass this name with -dumpdir, so a build gives the same code in
any folder. No such folder is needed.

After a change of the source: a changed function is compiled without its counters and GCC warns about it
(-Wcoverage-mismatch). The code stays correct, only this function loses the gain. Train again after larger changes or
with another compiler version:

  bash tools/pgo/train.sh heretic QSIM DATA_DIR

It builds with PGO_TRAIN=1 into .obj/heretic-train (shim/pgo_train.c prints the counters at the end), plays the demos,
merges the counters and prints the new folder. The simulator is openfpgaSDK/tools/qsim with a few more
system calls that are not in the SDK yet. "make PGO=0" builds without the profile.

The engine and the shim are shared with Doom (cdoom/ and shim/ are symlinks), but the profile is this game's own.
