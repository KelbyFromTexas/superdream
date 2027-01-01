# superdream on the desktop

A native desktop console built on the same emulator driver, library layout and pack format as the iOS app. It has been built and run on Windows 11. Linux should work with the same steps and has not been tried yet.

## What works

- **Classic** for Game Boy, Game Boy Color and Game Boy Advance games. Your ROM and saves stay in one folder on your computer. Closing a game keeps your place, and it resumes there next time.
- **The library shelf.** Add games with **Add game** or by dropping files on the window. Rename, start over or remove a game from **More**.
- **Enhanced graphics for Grove.** The Sunseed sample cartridge runs in the emulator while the garden is drawn in 3D, as on iOS. The Meadow surface, normals and shadow passes are ported to OpenGL.
- **Graphics packs.** Import a plain `.prismpack` base or a personal overlay from **Graphics**, switch between Classic and enhanced, or remove them. Every file is checked against the pack's digests before it is used.
- Keyboard and gamepad controls, remappable keys, fast-forward, full screen and volume.

## What is not here yet

- **Emerald's 3D presentation.** `ios/Packages/Emerald` is about 335,000 lines of Swift and Metal written against iOS frameworks. None of it is ported. Emerald plays in Classic.
- Meadow's outdoor materials 41 to 47 from `NatureSurface.metal`, and the sky, lens and focus passes. Grove does not use them.
- Compact `SDREAM02` packs, automatic downloads from GitHub, graphics updates and rollback to the previous version.
- Importing your own GLB models, save backup and export, and the photographed handheld shell with on-screen controls.

## Build on Windows

You need Python 3.12 or later, CMake 3.21 or later, and a MinGW-w64 compiler on your `PATH`, for example [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) or MSYS2. Ninja is used when present. Your graphics driver must offer OpenGL 4.5.

```sh
python desktop/setup.py
```

The script downloads mGBA 0.10.5, SDL 3.4.22, Dear ImGui 1.93.1 and nlohmann/json 3.12.0 into `.local/`, checks each against a pinned SHA-256, builds the emulator core and then the console. The result is `.local/desktop/build/superdream.exe` with `SDL3.dll` beside it. Nothing is installed outside the checkout.

Keep the checkout at a short path such as `C:\dev\superdream`. Windows limits a path to 260 characters and the build tools do not lift that limit.

On Linux, install SDL 3 and its development files with your package manager first. The script then skips the SDL download.

## Try it with the sample cartridge

```sh
python desktop/setup.py sample
```

This needs a `clang` that can assemble for ARM, which llvm-mingw and the usual Linux packages can. It writes `Sunseed.gba` and `Garden.prismpack` to `.local/desktop/sample/`. Drop both files on the window, then choose **Play Enhanced**. Click or drag to guide the bee, or steer with the arrow keys. **Normals** shows the surface normals of the same meshes.

## Play

| Button | Key | Gamepad |
| --- | --- | --- |
| Directions | Arrow keys | D-pad or left stick |
| A, B | X, Z | Right and bottom face buttons |
| L, R | A, S | Shoulder buttons |
| Start, Select | Enter, Backspace | Start, Back |
| Fast-forward, while held | Tab | Right trigger |
| Game menu | Esc | Guide |
| Full screen | F11 | |

Change the keys under **Settings → Keyboard keys**.

Games, saves, settings and graphics live in one folder: `%APPDATA%\superdream` on Windows. **Settings → Open this folder** shows it. Pass `--data FOLDER` to use a different one.

## Check a build without touching the keyboard

```sh
superdream --data FOLDER --import Sunseed.gba --import Garden.prismpack \
  --play first --frames 120 --screenshot grove.png
```

`--play` takes `first` or a cartridge's 40-digit identifier. `--classic` forces the original picture, `--hold MASK` holds buttons as a GBA key mask, `--open menu|settings|graphics` starts with that panel showing, and `--frames N` exits after N frames, writing `--screenshot FILE` first.

## How the source maps to iOS

| Desktop | iOS counterpart |
| --- | --- |
| `src/Core.c` | `ios/Console/Core.c`. Both include the shared `ios/Platform/Core/GameDriver.h`. |
| `src/Library.*` | `ios/Platform/Engine/Session.swift` |
| `src/Content.*` | The store in `ios/Console/ContentStore.swift`, for plain packs |
| `src/Meadow.*`, `src/Gl.*` | `ios/Rendering/MetalCore` and `ios/Rendering/Meadow` |
| `src/Package.h` | `ios/Console/Package.swift` |
| `src/Grove.cpp` | `ios/Packages/Grove` |
| `src/Player.cpp`, `src/Main.cpp` | `ios/Platform/Host/Player.swift` and `ios/Console` |

To add a game, write its package against `Package.h` the way `Grove.cpp` does and list it in `installedPackages()` in `src/Player.cpp`.

## Names and licenses

The desktop source is original work under the [MIT license](../LICENSE), like the platform it ports. For a fork with its own identity, run `python desktop/setup.py --independent`, or add `--name "Orchard"`. See the [branding guide](../TRADEMARKS.md).

The build links these libraries. Keep their notices with any binary you share.

| Library | Terms |
| --- | --- |
| mGBA 0.10.5, with inih and blip_buf | MPL 2.0, BSD-3-Clause and LGPL 2.1 or later. See the [dependency notices](../DEPENDENCY_NOTICES.md). |
| SDL 3.4.22 | zlib license |
| Dear ImGui 1.93.1 | MIT |
| nlohmann/json 3.12.0 | MIT |

The interface uses the system's own font and ships none.
