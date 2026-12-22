#!/bin/sh
# Formats OpenECS's C files with clang-format and checks them with clang-tidy (.clang-format, .clang-tidy), and checks its Lua files with the Lua
# language server when it is installed, for agents before they commit.
# With no files named, it takes the C files of src/ and include/ and the Lua files that differ from dev, committed or not.
# Of the files named, it takes only C files and Lua files, so a document named with them is left as it is.
# CLANG_FORMAT names clang-format, as format.sh's does, clang-format if it is not set.
# It also checks that each module of the core includes only the modules before it in DESIGN.md, section 2.1.
# It prints only the problems, and fails when clang-tidy, the Lua language server or the order of the includes finds one.
# clang-tidy reads each file's compile command from the compilation database that shuild writes, so it needs a Debug build first (build.sh D).
set -u
cd "$(dirname "$0")/../.." || exit 2

if [ $# -eq 0 ]; then
    base=$(git merge-base HEAD origin/dev 2> /dev/null || echo HEAD)
    # shellcheck disable=SC2046
    set -- $({
        git diff --name-only "$base"
        git ls-files --others --exclude-standard
    } | grep -E '^((src|include)/.*\.[ch]|.*\.lua)$' | sort -u)
fi

files=
lua=
for file in "$@"; do
    case "$file" in
    *.lua) [ -f "$file" ] && lua="$lua $file" ;;
    *.c | *.h) [ -f "$file" ] && files="$files $file" ;;
    esac
done

failed=0

# LuaLS checks the whole folder with .github/luarc.json, as the check Lua (LuaLS) does, and every problem is printed, since a change to one file
# can break another; its lines name a problem's file first, such as plugins/ui/init.lua:2:11 [Warning] ..., and the lines after show where
if [ -n "$lua" ] && command -v lua-language-server > /dev/null; then
    mkdir -p build
    lua-language-server --check="$PWD" --checklevel=Warning --check_format=pretty --configpath="$PWD/.github/luarc.json" --logpath=build/luals > build/luals.log 2>&1
    if tr '\r' '\n' < build/luals.log | sed 's/\x1b\[[0-9;]*m//g' | awk '
        /:[0-9]+:[0-9]+ \[/ { found = 1; show = 1; print; next }
        /^ +[^ ]/ && show { print; next }
        { show = 0 }
        END { exit !found }'; then
        failed=1
    fi
fi

# a module of the core includes only the modules before it in DESIGN.md's table of modules (section 2.1), so no two depend on each other in a cycle;
# every include is checked, as a change to one file can break the order of another
order=$(awk '/^### 2\.1 /{on=1; next} /^### /{on=0} on && /^\| *[a-z]* *\| *[A-Z][A-Za-z]* *\|/ {
    split($0, cell, "|"); gsub(/ /, "", cell[2]); gsub(/ /, "", cell[3])
    if (cell[2] != "") group = cell[2]
    print group "/" cell[3] }' docs/design/01-conventions-and-structure.md)
for file in include/*/*.h src/*/*.c; do
    module=$(echo "$file" | sed -E 's#^(include|src)/##; s#\.[ch]$##')
    grep -oE '^#include "(base|runtime|interface|app)/[A-Za-z]+\.h"' "$file" | sed -E 's/^#include "//; s/\.h"$//' | while read -r included; do
        echo "$order" | awk -v file="$file" -v module="$module" -v included="$included" '
            $0 == module { at = NR } $0 == included { other = NR }
            END {
                if (!at) print file ": " module " is not in the modules of DESIGN.md, 2.1"
                else if (!other) print file ": " included " is not in the modules of DESIGN.md, 2.1"
                else if (other > at && included != module) print file ": " module " includes " included ", which comes after it in DESIGN.md, 2.1"
            }'
    done
done > build/includes.log
if [ -s build/includes.log ]; then
    cat build/includes.log
    failed=1
fi

[ -z "$files" ] && exit $failed

# shellcheck disable=SC2086
"${CLANG_FORMAT:-clang-format}" -i $files || exit 2

# shuild writes the compile command of each C file into compile_commands.json; clang has no -fanalyzer, gcc's static analyzer, so clang-tidy reads a copy without it
if [ ! -f compile_commands.json ]; then
    echo "clang-tidy needs the compilation database of a Debug build first: .github/scripts/build.sh D"
    exit 2
fi
mkdir -p build/tidy
sed 's/"-f\(no-\)\{0,1\}analyzer", //g' compile_commands.json > build/tidy/compile_commands.json

for file in $files; do
    # Sanitizers.c includes gcc's sanitizer headers, which clang does not have
    case "$file" in
    */Sanitizers.c) continue ;;
    *.c) ;;
    *) continue ;;
    esac

    if ! clang-tidy --quiet -p build/tidy "$file" > build/tidy.log 2>&1; then
        grep -E "(warning|error):" -A3 build/tidy.log | grep -v -E "^[0-9]+ warnings? generated"
        failed=1
    fi
done

exit $failed
