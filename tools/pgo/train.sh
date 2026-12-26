#!/bin/bash
# tools/pgo/train.sh GAME QSIM DATA_DIR : make the counter files in src/GAME/pgo again (see README.txt there).
#   GAME      doom, heretic or hexen
#   QSIM      app simulator (openfpgaSDK/tools/qsim with additions, see README.txt)
#   DATA_DIR  folder with doom2.wad, heretic.wad or hexen.wad, and bank.ofsf
set -euo pipefail
GAME=$1 QSIM=$(realpath "$2") DATA=$(realpath "$3")
case $GAME in
    doom)    IWAD=DOOM2.WAD NAME=Doom2;;
    heretic) IWAD=HERETIC.WAD NAME=Heretic;;
    hexen)   IWAD=HEXEN.WAD NAME=Hexen;;
    *) echo "unknown game: $GAME" >&2; exit 1;;
esac
cd "$(dirname "$0")/../.."
APP=$PWD/tools/pgo/$GAME.app OUT=$PWD/.obj/$GAME-train NEW=$PWD/.obj/$GAME-profile.$$ JOBS=${JOBS:-4}
DEMOS=${DEMOS:-"demo2 demo3"}

make -C "src/$GAME" -j"$JOBS" PGO_TRAIN=1 "$OUT/app.elf"
play() {
    "$QSIM" "$OUT/app.elf" --app "$APP" --data-dir "$DATA" --out "$OUT/run-$1" --quiet --max-insns 60e9 \
        --args "-iwad $IWAD -noautoload -config $NAME.cfg -extraconfig $NAME.cfg -saveprefix $NAME -timedemo $1" \
        > "$OUT/run-$1.txt" 2>&1
    python3 tools/pgo/gcda.py stream "$OUT/run-$1/console.log" "$OUT/$1.stream" "$NEW" > "$OUT/$1.units"
}
export -f play; export QSIM APP DATA OUT NEW IWAD NAME
printf '%s\n' $DEMOS | xargs -P "$JOBS" -I{} bash -c 'play {}'
for d in $DEMOS; do
    bash tools/sdk-container.sh riscv64-unknown-elf-gcov-tool merge-stream "$OUT/$d.stream"
done
read -r units < "$OUT/${DEMOS%% *}.units"
python3 tools/pgo/gcda.py finish "$NEW" "$(wc -w <<< "$DEMOS")" "$units"
echo "New counter files: $NEW"
echo "Replace src/$GAME/pgo/$GAME-profile by this folder, then: make -C src/$GAME"
