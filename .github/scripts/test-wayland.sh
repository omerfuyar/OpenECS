#!/bin/sh
# Runs the examples' tests on Wayland, in headless sways: test.sh, with shuild's --test, inside them, in place of SDL's offscreen driver.
# There, popups and pop-out windows are windows of their own, which the offscreen driver does not have.
# Sway tiles the windows, as Hyprland and other tiling compositors do, so a window gets the size sway gives it.
# Tests in one sway would share its screen and its focus, and their windows get other sizes, so each test that runs at once has a sway of its own:
# as many as TEST_JOBS says, or as the computer has processors.
set -u

jobs=${TEST_JOBS:-$(nproc)}
runtime=$(mktemp -d)
chmod 700 "$runtime"
printf 'output HEADLESS-1 resolution 1920x1080\n' > "$runtime/sway.conf"

mkdir -p build
: > build/sway.log
sways=
trap 'kill $sways 2> /dev/null; wait $sways 2> /dev/null; rm -rf "$runtime"' EXIT

for job in $(seq "$jobs"); do
    mkdir -m 700 "$runtime/$job"
    XDG_RUNTIME_DIR="$runtime/$job" WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
        sway -c "$runtime/sway.conf" >> build/sway.log 2>&1 &
    sways="$sways $!"
done

# each sway makes its socket once it is ready, up to ten seconds later
displays=
for job in $(seq "$jobs"); do
    display=
    for _ in $(seq 100); do
        display=$(find "$runtime/$job" -maxdepth 1 -type s -name 'wayland-*' | head -n 1)
        [ -n "$display" ] && break
        sleep 0.1
    done

    if [ -z "$display" ]; then
        cat build/sway.log
        echo "Sway did not start; build/sway.log has its output."
        exit 1
    fi

    displays="$displays${displays:+ }$display"
done

XDG_RUNTIME_DIR="$runtime" TEST_DISPLAYS="$displays" SDL_VIDEO_DRIVER=wayland TEST_JOBS="$jobs" "$(dirname "$0")/test.sh" "$@"
