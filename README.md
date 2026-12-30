# nodumi - real-time MIDI visualizer

<img align="left" src="https://user-images.githubusercontent.com/13582030/193442487-40aadaf9-0b11-4309-907b-e481856bcb1d.svg" width="130px">


For more information, see the [project page](https://iika.re/nodumi/ "nodumi website").

A usage guide is now [available](https://iika.re/nodumi/guide.pdf "nodumi usage guide").


`nodumi` — ನೋಡು (look/see) + [mi]di

<br>

# dependencies
This project requires several dependencies, many of which are submodules to this repository. Some of these modules are optional and/or platform specific.

* `midifile`  (supplied as a submodule)
* `rtmidi`    (supplied as a submodule)
* `SDL3` 3.4 or newer (supplied as a submodule, see below)
* `stb`       (supplied as a submodule)
* `libtorch`  (optional, see below)
* `clang++` with C++23 support
* `mold` (linker)
* `make`, `zsh`, `git`, `xxd` and `pkg-config` (used by the build scripts)
* XDG desktop portal or `zenity` (file dialogs on Linux)
* `ffmpeg` with `libx264` (optional, video export; `h264_nvenc` for export with an NVIDIA GPU)
* ALSA and JACK development files (MIDI I/O on Linux)

Linux builds link against the system `SDL3` library, found through `pkg-config`. The bundled `SDL` submodule is only used for cross-compilation to
Windows; `make arch=win` asks whether to build it, which is needed once.

The makefile calls `clang++` and links with `mold` directly. The code itself should be compiler-agnostic, so another compiler or linker
only needs the `CXX` and `LD` variables at the top of the makefile changed.

Hand splitting of live input and single-track files via a small neural network is supported via `libtorch` on Linux only. To enable this support, use `make torch=y` while building, and ensure LibTorch is available on your system (expected at `/opt/libtorch-cpu/`, although you may have to change it manually depending on your system configuration).

For cross-compilation to Windows, the following tools are required:

* `x86_64-w64-mingw32-g++`
* `x86_64-w64-mingw32-gcc`
* `cmake` and `ninja`

Keep in mind that Windows support is currently in an experimental stage, so expect weird quirks and bugs.

# build
Don't forget to `git clone --recurse-submodules` when obtaining the source code!

Currently, only Linux and to a lesser extent, Windows, are supported, however, the dependencies and codebase are
purposely OS-agnostic, and with some tweaking can run on MacOS as
well. Contributions to improve cross-platform interoperability are welcomed.

Simply run `make` in the project's root directory for a debug build, or `make rel=y` for an optimized release build. The resulting executable
will be formed at `./bin/nodumi`

Cross-compilation to Windows is done through `make arch=win`, and the following executable is formed at `./bin/nodumi.exe`

To compile the documentation, run `make doc`. This needs `xelatex` (run with `--shell-escape`), the `minted` package with `pygments`, and the `svg`
package with `inkscape`.

# usage
All arguments are optional and can be in any order:
```sh
./bin/nodumi [options] path/to/file.(mid|midi|mki) path/to/image.(png|jpg|jpeg)
```

Files can also be dropped onto the window. Otherwise, use the built-in graphical commands.

View settings, colors, and preferences can be set with options. `--help` lists them. To record a video without opening a window:
```sh
./bin/nodumi song.mid --mode tonnetz --sheet=off --size 1920x1080 --video song.mp4
```

Options can be kept in a script file, one per line:
```sh
# falling.txt
orientation = falling
piano
sheet = off
size = 1920x1080
background_color = #101820
note_off_colors = #2A9D8F,#E76F51
```

To record every song in a folder with it:
```sh
for song in *.mid; do ./bin/nodumi --script falling.txt "$song" --video "${song%.mid}.mp4"; done
```

# license
`nodumi` is licensed under GPLv3.
