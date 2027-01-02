#!/bin/sh
# Builds the trial installer and the test of the sort column. Requirements: see ../build.sh
set -e
cd "$(dirname "$0")"
mkdir -p ../dist ../build
CXX="x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -static -s"
LIBS="-lole32 -lpropsys -lshell32 -ladvapi32 -luuid"
$CXX -shared -ffunction-sections -Wl,--gc-sections -o ../dist/SortColumns.dll \
    handler.cpp register.cpp registry.cpp menu.cpp blocks.cpp ../src/core.cpp handler.def $LIBS
$CXX -o ../build/columns_test.exe columns_test.cpp blocks.cpp ../src/core.cpp $LIBS
makensis -V2 installer.nsi
