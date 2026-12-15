#!/bin/sh
# Claude Code and Antigravity run this after each edit of a file (.claude/settings.json, .agents/hooks.json): it formats a C file of OpenECS with clang-format.
# CLANG_FORMAT names clang-format, as format.sh's does. It prints nothing, so it costs no context; without clang-format it does nothing.
file=$(sed -n -E 's/.*"(file_path|Path)" *: *"([^"]*)".*/\2/p')

case "$file" in
*/dependencies/*) exit 0 ;;
*.c | *.h) command -v "${CLANG_FORMAT:-clang-format}" > /dev/null && "${CLANG_FORMAT:-clang-format}" -i "$file" ;;
esac

exit 0
