#!/bin/sh
# Builds OpenECS with shuild and the examples: D for Debug, R for Release.
# This fails when shuild fails, on a compiler warning in OpenECS's own files, when there is no executable, or when a plugin calls a library of the executable's.
# On Windows, in Git Bash, it builds with LLVM-MinGW's clang, and the executable is OpenECS.exe.
set -eu

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*) compiler=clang extension=.exe ;;
*) compiler=gcc extension= ;;
esac

type="$1"
case "$type" in
D) folder=Debug flags="-b debug -e" ;;
R) folder=Release flags="-b release -e" ;;
*) echo "Usage: build.sh D|R" && exit 2 ;;
esac

executable="build/$folder/bin/OpenECS$extension"
rm -f "$executable"

mkdir -p build
# the flags are shuild's SHUILD_BUILD, which shuild uses when it builds itself again
"$compiler" shuild.c -o "shuild.ignore$extension" -O3 -Wno-format-truncation
# shuild stops with exit code 1 when a command fails
# shellcheck disable=SC2086
if ! "./shuild.ignore$extension" $flags -c "$compiler" > build/shuild.log 2>&1; then
    tail -n 40 build/shuild.log
    echo "The build failed; build/shuild.log has the details."
    exit 1
fi

# dependencies are compiled without OpenECS's warnings, so only the problems in the files of OpenECS, OpenECS-std and OpenECS-examples count;
# std and examples are built in their own folders, so a file may be named from there or by its full path;
# a warning in a system header, such as glibc's memcpy in Lua's code, is left out too, as the dependencies' code is what gets inlined there
if grep -E "^[^ :]+:[0-9]+:[0-9]+: (fatal error|error|warning):" build/shuild.log | grep -v -E "^(([^ :]*/)?dependencies/|/usr/)" ||
    grep -E "^(gcc|clang): (fatal )?error|shuild\.(c|h):[0-9]+:.*ERROR" build/shuild.log; then
    echo "The build has errors or warnings; build/shuild.log has the details."
    exit 1
fi

if [ ! -f "$executable" ]; then
    tail -n 40 build/shuild.log
    echo "The build made no executable."
    exit 1
fi

# a plugin calls OpenECS and the system alone (DESIGN 17.2). On Linux, a call of a library that the executable loaded, such as SDL, would find it there, and break when OpenECS
# changes its libraries, so no plugin may ask for one; a DLL on Windows cannot be linked with such a call
if [ -z "$extension" ]; then
    find "build/$folder/bin/plugins" "build/$folder/bin/examples" -name '*.so' | sort | while read -r library; do
        nm -D --undefined-only "$library" | sed -n -E "s#^ *U ((SDL|TTF|Clay|lua|luaL|ffi)_[A-Za-z0-9_]*).*#$library calls \1, which OpenECS's own libraries have#p"
    done > build/calls.log
    if [ -s build/calls.log ]; then
        cat build/calls.log
        exit 1
    fi
fi
