# OpenECS

OpenECS (Editor Composition System, started it as an Entity Component System engine and somehow got here) is the empty shell of an editor style application, written in C. It may also be considered as an application development platform since it carries a lot of features.

It provides panels that can be split, grouped into tabs, docked, maximized, pop out to their own windows and workspaces that hold them. It also provides plugins in C and Lua, keybindings, settings, saving and restoring sessions, and operating-system features such as the clipboard, drag and drop, notifications, dialogs etc. It builds and runs on Linux & Windows, I don't have a Mac, so MacOS support will not be soon for sure.

OpenECS does nothing domain specific. `Plugins` decide what each panel shows and does. A `preset` names plugins to be used and arrangement of panels to define a tool. So the same executable becomes a text editor, a paint program, a log viewer etc.

Anyone who needs a frontend for their backend application (like a game engine) or wants to build cross platform tools (like a media player, 3D modeller or something) can use OpenECS.

The [standard plugins repo](https://github.com/omerfuyar/OpenECS-std) give plugins for UI, networking, maths, etc. So a preset starts with more than just a frame buffer.

The [examples repo](https://github.com/omerfuyar/OpenECS-examples) shows capabilities of OpenECS and its std plugins one by one while explaining how to use them as well.

The [template repo](https://github.com/omerfuyar/OpenECS-template) provides a blank preset + a guide to build your own application on top of OpenECS.

See the [guide file](docs/GUIDE.md) to learn more about how to use OpenECS editor (shipped as `GUIDE.md` at the root of release archives).

## Documents

- [docs/GUIDE.md](docs/GUIDE.md): how to use a tool made with OpenECS.
- [docs/DESIGN.md](https://github.com/omerfuyar/OpenECS/blob/dev/docs/DESIGN.md): what OpenECS is and how it is built.
- [docs/TODO.md](https://github.com/omerfuyar/OpenECS/blob/dev/docs/TODO.md): open questions and pending work.
- [AGENTS.md](https://github.com/omerfuyar/OpenECS/blob/dev/AGENTS.md): instructions for AI agents working in this repository.

## Starting up

Download the archive for your system from [Releases](https://github.com/omerfuyar/OpenECS/releases), unpack it and run `OpenECS` in it. The Linux build needs glibc 2.38 or later, such as Ubuntu 24.04 or Fedora 39. The Windows build needs Windows 10 or later.

### Command line

``` text
Usage: OpenECS [OPTION...] [FILE...]

Starts the launcher, which lists the presets of the presets folders,
or the tool of a preset or a session. The preset's open function opens each FILE.

Options:
  -p, --preset NAME|FILE  Start from a preset: a name from the presets folders, or a file
  -s, --session FILE      Open a session that a tool saved
  -f, --fresh             Run as on a new computer: OpenECS's folder starts empty, and goes at quit
  -t, --test FILE         Run a test
  -d, --definitions DIR   Write the plugin interface and every plugin's definitions into DIR, and exit
  -i, --install           Add the preset's tool to the system's launcher, and exit
  -u, --uninstall         Remove the preset's tool from the system's launcher, and exit
  -c, --clean             Remove everything OpenECS keeps on this computer, after asking, and exit
  -y, --yes               With --clean, do not ask first
  -v, --version           Print the version and exit
  -h, --help              Print this help and exit
```

### Writing plugins

The archive holds `include/`, all the interface + information needed to write a plugin, and formats needed to define one, like ecs.Manifest and ecs.Preset. These files are just interface files and do not carry any source:

Core gives `OpenECS.h` for plugins in C and `ecs.lua` for Lua. Which provides core's own functionalities.

Core generates interface files of plugins because plugins offer functions to each other as well. Both `plugin.h` and `plugin.lua` is generated from registered items automatically in a plugin. But you need to define it in your plugin's manifest under `depends`.

So this folder is regeneratable like this:

``` shell
./OpenECS --definitions path/to/dest/
```

## Development

### Dependencies

#### Linux

##### apt

Ubuntu 18.04, all available features enabled:

``` shell
sudo apt-get update
sudo apt-get install build-essential git make pkg-config cmake ninja-build gnome-desktop-testing libasound2-dev libpulse-dev libaudio-dev libfribidi-dev libjack-dev libsndio-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev libdbus-1-dev libibus-1.0-dev libudev-dev libthai-dev libusb-1.0-0-dev
```

Ubuntu 22.04+ can also add libpipewire-0.3-dev libwayland-dev libdecor-0-dev liburing-dev to that command line.

##### dnf

Fedora 35, all available features enabled:

``` shell
sudo dnf install gcc git-core make cmake alsa-lib-devel fribidi-devel pulseaudio-libs-devel pipewire-devel libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXfixes-devel libXi-devel libXScrnSaver-devel libXtst-devel dbus-devel ibus-devel systemd-devel mesa-libGL-devel libxkbcommon-devel mesa-libGLES-devel mesa-libEGL-devel vulkan-devel wayland-devel wayland-protocols-devel libdrm-devel mesa-libgbm-devel libusb1-devel libdecor-devel pipewire-jack-audio-connection-kit-devel libthai-devel
```

Fedora 39+ can also add liburing-devel to that command line.

Fedora 40+ needs zlib-ng-compat-static to be added to that command line.

The sndio audio target is unavailable on Fedora (but probably not what you should want to use anyhow).

##### zypper

``` shell
sudo zypper in git libunwind-devel libusb-1_0-devel Mesa-libGL-devel libxkbcommon-devel libdrm-devel libgbm-devel pipewire-devel libpulse-devel sndio-devel Mesa-libEGL-devel alsa-devel xwayland-devel wayland-devel wayland-protocols-devel libthai-devel fribidi-devel libXi-devel libXcursor-devel libXi-devel libX11-devel libXext-devel libXfixes-devel libXrandr-devel libXrender-devel libXss-devel libXtst-devel
```

##### pacman

``` shell
sudo pacman -S git alsa-lib cmake hidapi ibus jack libdecor libthai fribidi libgl libpulse libusb libx11 libxcursor libxext libxfixes libxi libxinerama libxkbcommon libxrandr libxrender libxss libxtst mesa ninja pipewire sndio vulkan-driver vulkan-headers wayland wayland-protocols
```

#### Windows

``` shell
winget install --exact --id Git.Git
winget install --exact --id MartinStorsjo.LLVM-MinGW.UCRT
winget install --exact --id Kitware.CMake
winget install --exact --id Ninja-build.Ninja
```

Open a new terminal afterwards, so the tools are on its PATH. Debug builds have no static analyzer or sanitizers on Windows, as MinGW has neither.

### Cloning

``` shell
git clone --recurse-submodules https://github.com/omerfuyar/OpenECS
cd OpenECS/
```

or

``` shell
git clone https://github.com/omerfuyar/OpenECS
git submodule update --init --recursive
cd OpenECS/
```

### Building

[Shuild](https://github.com/omerfuyar/shuild) builds the program. Compile the build script and rest will be handled by it on every platform:

``` shell
gcc shuild.c -o shuild.exe -O3
./shuild.exe -h
```

``` text
Usage: ./shuild.exe [FLAG...]

Flags:
  -b, --build TYPE         Build type:
                           Debug           the default, with the static analyzer and the sanitizers
                           Release         an optimized build
                           RelWithDebInfo  a release with debug information
                           MinSizeRel      a small release
  -n, --no-std             Do not build the standard plugins of std/
  -e, --examples           Also build the examples of examples/, into bin/examples/
  -t, --test [EXAMPLE...]  Build with the examples, then run the tests of the examples named, such as c12_sketch,
                           or of every example. Prints pass or FAIL for each, and fails when a test fails or its output has a sanitizer's report
  -j, --jobs N             How many tests run at once, up to 64; 0, the default, runs as many as the computer has processors.
                           The tests of one example run one after another
  -l, --limit SECONDS      How many seconds a test may run before it is stopped and fails: 300, the default, or 0 for no limit
  -o, --output FOLDER      Where the build goes, named from this folder: build/, the default, or another, such as ../out/.
                           Each build type has a folder in it, such as ../out/Debug/
  -c, --compiler CC        The compiler: gcc (default for linux), clang, or on Windows LLVM-MinGW's clang (default for windows).
                           A cross compiler, such as x86_64-w64-mingw32-gcc, builds for its system into TYPE-SYSTEM/ of the output folder
  -h, --help               Show this help
```

So we can build the program in release mode together with examples like this:

``` shell
./shuild.exe -e -b release
```

After that, build output files are written in `build/Release/bin/`. And interface files are in `build/Release/include/`.

Shuild builds dependencies only once. And compiles again only the files that changed in its source code. Everything is recompiled when the flags in `shuild.c` or the compiler change. To compile everything anyway, delete `.shu/` which holds all cache files.

Shuild also writes the editor helper files (`.luarc.json` & `compile_commands.json`) in its folder.

### Testing

The examples are the tests. Each example has tests, which any build runs with `--test`. You can run specific tests by giving a list of them.

### Checks

GitHub CI/CD checks every pull request. These commands run the same builds and tests on your computer:

``` shell
./shuild.exe -t
SDL_VIDEO_DRIVER=wayland ./shuild.exe -t
./shuild.exe -b release -e
```

The checks also format the C files with clang-format 18, as `.clang-format` says.
