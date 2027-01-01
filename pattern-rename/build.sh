#!/bin/sh
# Cross-compiles the program and its installer on Linux.
# Requires: g++-mingw-w64-x86-64-posix, nsis
#   ./build.sh         Program and installer in dist/
#   ./build.sh test    Logic tests in build/core_test.exe, Explorer tests in build/explorer_test.exe
# EXTRA_FLAGS adds compiler options.
set -e
cd "$(dirname "$0")"
CXX=x86_64-w64-mingw32-g++-posix
VERSION=$(cat VERSION)
FLAGS="-std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00"
mkdir -p build dist
if [ "$1" = test ]; then
    $CXX $FLAGS -static -o build/core_test.exe tests/core_test.cpp src/core.cpp src/blocks.cpp \
        src/release.cpp -lshlwapi
    $CXX $FLAGS -municode -static -o build/explorer_test.exe tests/explorer_test.cpp src/core.cpp \
        src/shell.cpp -lole32 -loleaut32 -lshell32 -lshlwapi -luuid -lgdi32
    exit
fi
x86_64-w64-mingw32-windres -I src "-DVERSION_NUMBERS=$(echo "$VERSION" | tr . ,),0" \
    "-DVERSION_TEXT=\\\"$VERSION\\\"" src/app.rc -O coff -o build/app.o
pids=""
objects="build/app.o"
for f in core blocks release shell update ui window picker main; do
    $CXX $FLAGS "-DAPP_VERSION=\"$VERSION\"" $EXTRA_FLAGS -c "src/$f.cpp" -o "build/$f.o" &
    pids="$pids $!"
    objects="$objects build/$f.o"
done
for p in $pids; do wait "$p"; done
$CXX -municode -mwindows -static -s -o dist/PatternRename.exe $objects \
    -ld2d1 -ldwrite -ldwmapi -limm32 -lole32 -loleaut32 -lshell32 -lshlwapi -luuid -ladvapi32 \
    -lwinhttp -lbcrypt
makensis -V2 "-DVERSION=$VERSION" installer/installer.nsi
