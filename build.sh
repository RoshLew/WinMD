#!/bin/bash
# Builds WinMD with Cygwin's MinGW-w64 cross compiler; make is not needed.
#   ./build.sh          build/winmd.exe
#   ./build.sh test     also builds and runs the core tests
#   ./build.sh run      also starts the app
# Cygwin packages: mingw64-x86_64-gcc-g++, mingw64-x86_64-binutils
set -eu
export PATH="/usr/bin:$PATH"
cd "$(dirname "$0")"

host=x86_64-w64-mingw32
flags="-std=c++17 -O2 -Wall -Wextra -Wpedantic -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00"
libs="-lcomdlg32 -lcomctl32 -ldwmapi -luxtheme -lshell32 -lgdi32 -lole32"
app="main editor files darkmode printing"
core="markdown stats"
command=${1:-build}

case $command in build|test|run) ;; *) echo "usage: $0 [build|test|run]" >&2; exit 2 ;; esac
mkdir -p build

# Compile the files side by side, then check that every one succeeded.
pids=()
compile() { $host-g++ $flags -c "$1" -o "build/$2.o" & pids+=($!); }
for f in $app; do compile "src/app/$f.cpp" "$f"; done
for f in $core; do compile "src/core/$f.cpp" "$f"; done
if [ "$command" = test ]; then compile tests/test_core.cpp test_core; fi
$host-windres res/winmd.rc -o build/winmd.res.o & pids+=($!)
failed=0
for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
[ $failed = 0 ] || { echo "build failed" >&2; exit 1; }

objects() { for f in "$@"; do echo "build/$f.o"; done; }
$host-g++ -static -municode -mwindows $(objects $app $core winmd.res) -o build/winmd.exe $libs
echo "built build/winmd.exe"

case $command in
test)
    $host-g++ -static $(objects test_core $core) -o build/test_core.exe
    ./build/test_core.exe ;;
run)
    ./build/winmd.exe & ;;
esac
