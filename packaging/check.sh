#!/bin/sh
# packaging/check.sh BIN OUTPUT [GAMES]: compile some programs with the hack-cc in the directory
# BIN and put the results in OUTPUT. They must be the same on every system, byte for byte.
# GAMES is the directory of hack-games: larger functions than the others here have.
set -eu
BIN=$1
OUT=$2
GAMES=${3:+$(cd "$3" && pwd)}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
export OUT
cp "$HERE"/check/*.c "$OUT"
${PYTHON:-python3} "$HERE/programs.py" "$OUT"
cd "$OUT"
for f in fuzz*.c; do
	echo "1 ${f%.c}"
	echo "s ${f%.c}"
done | xargs -P 4 -n 2 sh -c '"$0/hack-cc" -w -O$1 $2.c -o $2$1.hack' "$BIN"
if [ -n "$GAMES" ]; then
	(cd "$GAMES"
	for level in 0 1 s; do
		echo "$level invaders invaders.c"
		for g in pong hacktris snake 2048 robots; do
			echo "$level $g $g.c common.c"
		done
		echo "$level chess --std=c99 -Imcu-max-hack -Imcu-max/src chess.c common.c mcu-max/src/mcu-max.c"
	done) > games
	(cd "$GAMES" && xargs -P 4 -L 1 sh -c 'level=$1 name=$2; shift 2
	    "$0/hack-cc" -w -O$level "$@" -o "$OUT/$name$level.hack"' "$BIN") < games
	rm games
fi
for level in 0 1 s; do
	"$BIN/hack-cc" --std=c99 -O$level all.c other.c -o all$level.hack
	"$BIN/hack-cc" --std=c99 -O$level all.c other.c -o all$level.asm
	"$BIN/hack-cc" --std=c99 -O$level all.c other.c -o all$level.elf
	"$BIN/hack-objcopy" -O binary all$level.elf all$level.bin
	"$BIN/hack-objdump" -d all$level.elf | sed 1,3d > all$level.dis
	rm all$level.hack.map all$level.elf
done
"$BIN/hackasm" asm all0.asm -o again.hack
cmp again.hack all0.hack
"$BIN/hack-cc" all.c other.c --std=c99		# every format, to the current directory
"$BIN/hack-size" all.elf
"$BIN/hack-nm" all.elf | grep -q main
"$BIN/hack-addr2line" -e all.elf 100 > /dev/null
"$BIN/hack-readelf" -h all.elf > /dev/null
"$BIN/hack-strip" all.elf
"$BIN/hack-cc" --version
rm all.elf *.map *.c target.h
# Names of static symbols have a number made from the path of the source.
for f in *.asm *.dis; do
	sed -E 's/__hu[0-9a-f]{10}/__hu/g' $f > t && mv t $f
done
