#!/bin/sh
# Make the packages of a release in dist/. Their version is in the file VERSION.
#   Linux    hackcc_VERSION_ARCH.deb, which uses the Python of the system
#   macOS    hackcc-VERSION-macos-arm64.tar.gz
#   Windows  hackcc-VERSION-windows-x64.zip, in a shell of MSYS2 (UCRT64)
# The last two have Python in them, and need pyinstaller to be made. All have the same
# directory: bin/ with every program, and toolchain/ with the headers and the runtime.
set -eu
cd "$(dirname "$0")/.."
VERSION=$(cat VERSION)
COMMIT=$(echo "${GITHUB_SHA:-$(git rev-parse HEAD)}" | cut -c1-7)
WORK=build/package
EXE=
case $(uname -s) in
Linux)	SYSTEM=linux; ARCH=$(dpkg --print-architecture) ;;
Darwin)	SYSTEM=macos; ARCH=$(uname -m) ;;
MINGW*|UCRT*|MSYS*) SYSTEM=windows; ARCH=x64; EXE=.exe ;;
*)	echo "no package for $(uname -s)" >&2; exit 1 ;;
esac
NAME=hackcc-$VERSION-$SYSTEM-$ARCH
rm -rf $WORK
mkdir -p dist
export MACOSX_DEPLOYMENT_TARGET=11.0

# The programs in C. Linked statically where that is possible, they run on any version.
CC=gcc
STATIC=
case $SYSTEM in
linux)	STATIC=-static ;;
windows) STATIC=-static; CC="gcc -include $(pwd)/packaging/windows.h" ;;
esac
make clean
make -k -C compiler CC="$CC $STATIC"
make -k -C binutils CC="$CC $STATIC" hack-readelf hack-objdump hack-objcopy hack-nm

if [ $SYSTEM = linux ]; then
	TOP=$WORK/$NAME/usr/lib/hackcc
else
	TOP=$WORK/$NAME
fi
mkdir -p $TOP/bin $TOP/toolchain
for f in compiler/hack-cpp compiler/hack-ccom binutils/hack-readelf \
    binutils/hack-objdump binutils/hack-objcopy binutils/hack-nm; do
	cp $f$EXE $TOP/bin/
	strip $TOP/bin/$(basename $f)$EXE
done
# the same programs under other names; Windows has no links that a zip could hold
if [ $SYSTEM = windows ]; then LINK=cp; else LINK="ln -s"; fi
(cd $TOP/bin
$LINK hack-objcopy$EXE hack-strip$EXE
$LINK hack-nm$EXE hack-size$EXE
$LINK hack-nm$EXE hack-addr2line$EXE)

cp -R toolchain/include toolchain/runtime toolchain/docs $TOP/toolchain/
cp README.md $TOP/
cat LICENSE compiler/pcc/LICENSE.md > $TOP/LICENSE.txt
echo "$VERSION ($COMMIT)" > $TOP/VERSION

if [ $SYSTEM = linux ]; then
	cp scripts/hack-cc scripts/hackasm.py $TOP/bin/
	chmod 755 $TOP/bin/*
	ROOT=$WORK/$NAME
	mkdir -p $ROOT/usr/bin $ROOT/usr/share/doc/hackcc $ROOT/DEBIAN
	for f in $TOP/bin/hack-*; do
		case $f in *cpp|*ccom) continue ;; esac
		ln -s ../lib/hackcc/bin/$(basename $f) $ROOT/usr/bin/
	done
	ln -s ../lib/hackcc/bin/hackasm.py $ROOT/usr/bin/hackasm
	mv $TOP/LICENSE.txt $ROOT/usr/share/doc/hackcc/copyright
	cat > $ROOT/DEBIAN/control <<-END
	Package: hackcc
	Version: $VERSION
	Architecture: $ARCH
	Maintainer: meowFlute <https://github.com/meowFlute/hackcc/issues>
	Depends: python3 (>= 3.8)
	Installed-Size: $(du -sk $ROOT/usr | cut -f1)
	Section: devel
	Priority: optional
	Homepage: https://github.com/meowFlute/hackcc
	Description: C compiler for the Hack computer of nand2tetris
	 A C89 and C99 compiler, an assembler and binary utilities for the 16-bit
	 Hack computer. Programs also run in the nand2tetris web IDE.
	END
	chmod -R u=rwX,go=rX $ROOT
	dpkg-deb --root-owner-group --build $ROOT dist/hackcc_${VERSION}_$ARCH.deb
	ls -l dist
	exit
fi

mkdir -p $WORK/python
cp packaging/frozen.py scripts/hackasm.py $WORK/python/
cp scripts/hack-cc $WORK/python/hack_cc.py
${PYTHON:-python3} -m PyInstaller --noconfirm --clean --onedir --console --name hack-cc \
    --distpath $WORK/frozen --workpath $WORK/pyinstaller --specpath $WORK \
    --python-option "X utf8" $WORK/python/frozen.py
cp -R $WORK/frozen/hack-cc/. $TOP/bin/
cp $TOP/bin/hack-cc$EXE $TOP/bin/hackasm$EXE
{ echo; echo "hack-cc and hackasm contain Python, with this licence:"; echo
  ${PYTHON:-python3} - <<'END'
import os
import sys
library = os.path.dirname(os.__file__)
for place in (sys.base_prefix, library, os.path.dirname(library)):
    for name in ("LICENSE.txt", "LICENSE"):
        if os.path.isfile(os.path.join(place, name)):
            print(open(os.path.join(place, name), encoding="utf-8").read())
            sys.exit()
print("https://docs.python.org/3/license.html")
END
} >> $TOP/LICENSE.txt
rm -f dist/$NAME.*
if [ $SYSTEM = windows ]; then
	(cd $WORK && zip -qr ../../dist/$NAME.zip $NAME)
else
	tar -C $WORK -czf dist/$NAME.tar.gz $NAME
fi
ls -l dist
