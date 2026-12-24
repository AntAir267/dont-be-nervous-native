# Don't Be Nervous Talking To Girls: Native

A native Linux port of *Don't Be Nervous Talking To Girls* (Silver Dollar Games, 2009), an Xbox
Live Indie Game for the Xbox 360. It runs directly on SDL3 and Vulkan, with no emulator and no
.NET runtime, and plays exactly like the original: the same fixed 60 Hz update, the same timing,
scores and quirks.

**You need your own copy of the game.** This repository holds no game files: no program, pictures,
sounds, videos or dialogue. The port reads all of them from your copy when it starts. The only text
of the game's here is its short on-screen messages (menu rows, grades, the phone-number prompts),
which the rewritten code prints itself.

Status: the whole game plays start to finish. It matches the original frame for frame over a
13,500-frame four-stage test route (see "How it's checked"). It also runs on the Steam Deck. Not yet done:
an AppImage.

## What the port adds
- **Every controller works**, plugged in at any time and in any order, together with the keyboard.
- **An options screen** in the game's own style. Press **B** on the title menu. It holds your
  name (it stands in for the Xbox gamertag, which the dialogue uses), window or fullscreen, vsync,
  and music and effects volume.
- **Stand-ins for the Xbox's own screens**, drawn in the game's style: the sign-in, the message
  boxes, the storage device and the on-screen keyboard for her phone number.
- **A full game, not a trial.** The game plays as a bought copy does.

## Building
On Debian or Ubuntu:

    sudo apt install build-essential pkg-config libsdl3-dev libvulkan-dev glslang-tools \
        libavformat-dev libavcodec-dev libavutil-dev libswresample-dev
    make build/dbntg

The port is tested with SDL 3.4. It uses your system's SDL3 unless `third_party/SDL3-3.4.18.tar.gz`
is there, in which case `make` builds that SDL3 and puts it beside the program in `build/lib/`.
You also need a Vulkan driver (Mesa or NVIDIA).

## Your copy of the game
Put either of these in `~/.local/share/dontbenervous-native/`:
- `package/<the package file>`: the Xbox 360 package (an STFS `LIVE` file, content folder
  `584E07D1`), as it comes off the console, or
- `game/`: the same package unpacked, so that `game/584E07D1/Content/` is there.

You can also start the game with `--game PATH`, or set `DBNTG_GAME`.

## Playing
    build/dbntg [--fullscreen | --windowed] [--novsync] [--mute]

`tools/install.sh` copies the program to `~/.local/opt/dontbenervous-native` and adds it to your
apps menu.

| Action | Controller | Keyboard |
|---|---|---|
| A | A | Enter or Space |
| B | B | Backspace |
| X / Y | X / Y | X / Y |
| Start | Start | P or Tab |
| Back | Back | Escape |
| Music on/off (title) | LB | Q |
| Move | left stick or D-pad | arrows or WASD |
| Fullscreen | | F11 or Alt+Enter |

On the phone-number keypad you can also type the digits.

Settings are saved in `~/.config/dontbenervous-native/settings.ini` and saves in
`~/.local/share/dontbenervous-native/save`.

## How it's built
The original is a small XNA Game Studio 3.1 program (.NET bytecode). Its one game class is
rewritten by hand in C (`src/game.c`), method for method and with the same names, so it can be
checked line by line against the original. Around it, written for this port:
- `src/pkg.c`, `lzx.c`, `xnb.c`: the Xbox 360 package, XNB content and its LZX compression;
- `src/audio.c`, `out.c`, `video.c`: XACT sound banks (the XMA music through FFmpeg) and the WMV clips;
- `src/script.c`: reads the dialogue from your copy's program, so none of it lives here;
- `src/vk.c`: a Vulkan sprite renderer; the game draws at 1280x720, scaled to the window with bars;
- `src/input.c`, `guide.c`, `options.c`: merged controllers, the Xbox screen stand-ins, the options.

`NOTES.md` has the full notes: how the game works, the formats and what was checked.

## How it's checked
A reference build of the original game's own code serves as the oracle. It is made from your copy:
`ref/make-ref.sh` decompiles your copy's program with ILSpy and runs it on FNA, and it needs the
.NET SDK and the FNA sources (see the script). `tests/lockstep.sh ROUTE FRAMES` then runs the
reference and the port on the same scripted inputs and compares every frame: the game state, the
sound and video events, and every draw call, with floats compared bit for bit. The routes are in
`tests/routes/`. `build/dbntg-test` is the port alone, headless, for quick runs.

## Credits
- *Don't Be Nervous Talking To Girls* is by Silver Dollar Games. This project is not affiliated
  with or endorsed by Silver Dollar Games or Microsoft. Xbox and Xbox 360 are Microsoft trademarks.
- [SDL3](https://libsdl.org) (zlib licence) and [FFmpeg](https://ffmpeg.org) (LGPL, linked as
  shared libraries).
- [FNA](https://fna-xna.github.io), with FNA3D and FAudio, runs the reference build only, unchanged.
  It is not part of the port. FAudio's notes gave the XACT volume curve.
- [ILSpy](https://github.com/icsharpcode/ILSpy) decompiles your copy for the reference build.
- The LZX decoder is written from the format's description. `System.Random` is reimplemented
  from .NET's published algorithm, so the game's random choices match.

## Licence
This project's own code is released into the public domain under the Unlicense (`LICENSE`). The
game itself, and everything read from your copy, belongs to its owners.
