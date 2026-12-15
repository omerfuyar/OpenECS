#!/bin/sh
# Antigravity runs this before each edit of a file (.agents/hooks.json): it refuses an edit under dependencies/, as the deny rule of
# .claude/settings.json does for Claude Code. It answers in JSON on stdout; any other answer lets the edit through.
file=$(sed -n -E 's/.*"Path" *: *"([^"]*)".*/\1/p')

case "$file" in
*/dependencies/*) echo '{"decision": "deny", "reason": "dependencies/ holds third-party submodules, which are never edited (AGENTS.md)."}' ;;
*) echo '{}' ;;
esac

exit 0
