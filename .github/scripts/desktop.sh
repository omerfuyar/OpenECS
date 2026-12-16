#!/bin/sh
# Adds a preset's tool to the system's launcher with the Debug executable's --install, checks what it wrote, then removes it with --uninstall and checks
# that it is gone (DESIGN 13.9): on Linux the desktop entry, and on Windows the Start menu's shortcut, the icon file and "Open with" in the registry.
# Then, on Linux, in a folder of its own that stands for the user's: --fresh leaves nothing, and --clean --yes removes OpenECS's folder and the
# entries, but not what a link in it points at (DESIGN 13.6).
set -eu

executable="$1"
folder="$PWD/build/desktop"
rm -rf "$folder"
mkdir -p "$folder"
cp examples/s17_notify/alerts/icon.png "$folder/icon.png"
cat > "$folder/preset.lua" << 'PRESET'
return {
  format = 3,
  name = "desktop-check",
  version = "0.1.0",
  app = { id = "openecs.check.desktop", name = "Desktop Check", icon = "icon.png", categories = { "Utility" }, mimeTypes = { "image/png" } },
  depends = {},
  workspaces = { { name = "Main", windows = { { panels = {} } } } },
}
PRESET

# reg is run with MSYS_NO_PATHCONV, so Git Bash leaves its /v as it is, not turning it into a path
fail() {
    echo "$1"
    cat build/desktop.log
    exit 1
}

"$executable" --preset "$folder/preset.lua" --install > build/desktop.log 2>&1 || fail "--install failed."

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*)
    shortcut="$(cygpath "$APPDATA")/Microsoft/Windows/Start Menu/Programs/Desktop Check.lnk"
    icon="$(cygpath "$LOCALAPPDATA")/OpenECS/icons/openecs.check.desktop.ico"
    [ -f "$shortcut" ] || fail "--install wrote no shortcut."
    [ -f "$icon" ] || fail "--install wrote no icon file."
    MSYS_NO_PATHCONV=1 reg query 'HKCU\Software\Classes\OpenECS.openecs.check.desktop\shell\open\command' > /dev/null || fail "--install registered no class."
    MSYS_NO_PATHCONV=1 reg query 'HKCU\Software\Classes\.png\OpenWithProgids' /v OpenECS.openecs.check.desktop > /dev/null || fail "--install added nothing to \"Open with\" of .png."
    ;;
*)
    entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/openecs.check.desktop.desktop"
    [ -f "$entry" ] || fail "--install wrote no desktop entry."
    grep -q "^MimeType=image/png;$" "$entry" || fail "The desktop entry has no MimeType."
    [ "$(head -n 1 "$entry")" = "[Desktop Entry]" ] || fail "The desktop entry does not start with its group, [Desktop Entry]."
    grep -qx "Type=Application" "$entry" || fail "The desktop entry has no Type."
    # desktop-file-utils' check, which launchers' readers follow, where it is installed
    if command -v desktop-file-validate > /dev/null; then
        desktop-file-validate "$entry" >> build/desktop.log 2>&1 || fail "desktop-file-validate refuses the desktop entry."
    fi
    ;;
esac

"$executable" --preset "$folder/preset.lua" --uninstall >> build/desktop.log 2>&1 || fail "--uninstall failed."

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*)
    [ ! -e "$shortcut" ] || fail "--uninstall left the shortcut."
    [ ! -e "$icon" ] || fail "--uninstall left the icon file."
    ! MSYS_NO_PATHCONV=1 reg query 'HKCU\Software\Classes\OpenECS.openecs.check.desktop' > /dev/null 2>&1 || fail "--uninstall left the class."
    ! MSYS_NO_PATHCONV=1 reg query 'HKCU\Software\Classes\.png\OpenWithProgids' /v OpenECS.openecs.check.desktop > /dev/null 2>&1 || fail "--uninstall left \"Open with\" of .png."
    ;;
*)
    [ ! -e "$entry" ] || fail "--uninstall left the desktop entry."
    ;;
esac

case "$(uname -s)" in
MINGW* | MSYS* | CYGWIN*) ;;
*)
    home="$folder/home"
    mkdir -p "$home/data" "$home/tmp" "$home/kept"
    XDG_DATA_HOME="$home/data" TMPDIR="$home/tmp" "$executable" --fresh --definitions "$home/definitions" >> build/desktop.log 2>&1 || fail "--fresh failed."
    [ -z "$(ls -A "$home/data")" ] || fail "--fresh wrote into OpenECS's folder."
    [ -z "$(ls -A "$home/tmp")" ] || fail "--fresh left its folder."

    mkdir -p "$home/data/OpenECS/presets" "$home/data/OpenECS/tools/openecs.check.desktop"
    cp "$folder/preset.lua" "$home/data/OpenECS/presets/desktop-check.lua"
    cp "$folder/icon.png" "$home/data/OpenECS/presets/"
    echo "kept" > "$home/kept/file"
    ln -s "$home/kept" "$home/data/OpenECS/plugins"
    XDG_DATA_HOME="$home/data" "$executable" --preset desktop-check --install >> build/desktop.log 2>&1 || fail "--install into the sandbox failed."
    [ -f "$home/data/applications/openecs.check.desktop.desktop" ] || fail "--install wrote no desktop entry into the sandbox."
    XDG_DATA_HOME="$home/data" "$executable" --clean --yes >> build/desktop.log 2>&1 || fail "--clean failed."
    [ ! -e "$home/data/OpenECS" ] || fail "--clean left OpenECS's folder."
    [ ! -e "$home/data/applications/openecs.check.desktop.desktop" ] || fail "--clean left the desktop entry."
    [ -f "$home/kept/file" ] || fail "--clean removed what a link pointed at."
    ;;
esac
