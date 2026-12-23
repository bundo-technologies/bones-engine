# Bones Engine

Bones Engine is a cross-platform game engine based on GameObjects and Components for Windows, Linux and PlayStation 3.

It is a continuation of [Xenity Engine](https://github.com/Fewnity/Xenity-Engine), focused on a Zig-based toolchain, a redesigned renderer with Vulkan, and a new physics layer.

**Current version: 0.01**

## Status

| Status | Platform |
|-|-|
| ✔️ | Linux (primary development build) |
| ✔️ | Windows |
| ✔️ | PlayStation 3 (RSX renderer, Docker/PSL1GHT) |

## Roadmap

- **0.01** — Bones Engine branding, stable Zig build, C ABI (`bones/api.h`), runtime/editor split, Linux and Windows CI, and the automated scene smoke test.
- **0.02** (in progress) — backend capabilities and the explicit `Device`/`Buffer`/`Texture`/`RenderTarget`/`Shader`/`Pipeline`/`CommandList` contract, with tested OpenGL and Vulkan implementations. The engine now creates mesh buffers, textures, the light uniform buffer and complete camera render targets (colour, depth, MSAA and resolve) through the RHI. The legacy draw path still records OpenGL calls.
- **0.03** (started) — Vulkan backend foundation: headless device, buffers, shaders, pipelines, descriptor bindings, offscreen rendering and readback. Remaining: swapchain presentation and the 1.4 feature set.
- **0.04** — Jolt Physics replaces Bullet, with a new physics format.
- **0.05** — Stable plugin ABI (Nim scripting support is exploratory).
- **0.06** (in progress) — Qt6-based editor UI. The Qt window, `QOpenGLWidget` viewport, native dock shell, menu bar, project actions and the Hierarchy, Inspector, Files and Console panels are in place; the remaining ImGui-only features are being ported.

## Compatibility

- Scenes (`.xen`) and assets from Xenity Engine projects remain readable.
- The C++ game API and project build files are not frozen and may change between releases.
- Scenes containing Bullet physics components will be rejected once Jolt is introduced; a new physics format will be required.

## Building

The build uses [Zig](https://ziglang.org/) 0.17 or newer.

On Linux, install the dependencies first (Arch):

```sh
sudo pacman -S sdl3 freetype2 assimp curl openssl vulkan-headers qt6-base gcc nim pkgconf
```

Then:

```sh
zig build                     # editor, installed to zig-out/bin
zig build run                 # build and run the editor
zig build check               # compile every source without linking
zig build -Doptimize=ReleaseFast
zig build -Dvulkan=false      # build without the Vulkan backend
zig build -Dqt=false          # legacy ImGui editor (used on Windows for now)
```

### Qt6 editor (migration in progress)

The editor UI is being ported from ImGui to Qt6 (Widgets + `QOpenGLWidget`).
On Linux the whole build uses the system libstdc++ so Qt6 and the engine share
the same C++ ABI; Zig's bundled libc++ is no longer used there. The build reads
g++'s real C++ include search path, so both the Arch layout
(`/usr/include/c++/<version>/<triple>`) and the Debian/Ubuntu one
(`/usr/include/<triple>/c++/<version>`) work.

```sh
sudo pacman -S qt6-base
zig build
cd zig-out/bin && ./bones_editor --qt-demo
```

The shell has a native Qt dock layout with working Hierarchy, Files, Inspector
and Console panels, drag/float/tab support, File > New/Open Project and Save
Scene, and a viewport that follows the dock's central pane. The panels use the
editor core events for selection and command history. The ImGui sources still
compile during the port but are not initialized. `--qt-demo` creates a
temporary project with a lit cube, like `--scene-smoke`, and keeps the editor
open. The legacy ImGui editor can still be built with `-Dqt=false`.

The Qt6 editor is currently Linux-only. On Windows the Qt6 build is not wired
yet, `-Dqt=true` is rejected, and the default editor remains the ImGui one;
target Zig's MinGW ABI:

```sh
zig build -Dtarget=x86_64-windows-gnu
```

The build links the MSVC-built libraries in `third_party/libs/x64` and uses assimp's C API, so the Visual Studio toolchain is not required.

The editor and the runtime are separate builds. A runtime build needs the game source tree:

```sh
zig build -Deditor=false -Dgame-source=tests/runtime_game
./zig-out/bin/bones_runtime --version
```

### Modules (Nim)

Third-party and in-house modules live in `modules/` as git submodules and are
written in Nim behind a C ABI. `bones_audio` and `bones_rhi` are linked today:
on native builds `zig build` compiles them together with the system Nim
compiler into one self-contained static library. For Windows cross builds the
host Nim generates the C for the target (when `nim` is in `PATH`) and Zig
compiles and links it with the engine. Both paths define
`BONES_AUDIO_NIM`/`BONES_RHI_NIM`, so the engine audio uses the `ba_*` API and
the OpenGL RHI runs on the `bones_rhi` core. Other cross targets (PS3/powerpc)
keep the legacy C++ paths; pass `-Dnim-audio=false` or `-Dnim-rhi=false` to
build without a module.

The submodule pins resolve through the local sibling checkouts
(`.git/config` URL overrides) until the module repositories are pushed.

### Tests

Unit tests are compiled into Debug editor builds and run at engine startup. To
run only them and exit:

```sh
cd zig-out/bin
xvfb-run -a env QT_QPA_PLATFORM=xcb ./bones_editor --unit-tests
```

With `-Dqt=false` the legacy SDL editor uses `SDL_VIDEODRIVER=offscreen` instead:

```sh
SDL_VIDEODRIVER=offscreen ./bones_editor --unit-tests
```

`--unit-tests` exits with a non-zero code when a test fails. In a Release build
the unit tests are not compiled; `--unit-tests` then exits with an error. The
suite covers the engine, the renderer contract and the editor core (commands,
selection, debug history and GameObject moves).

The Zig modules under `engine/zig` have their own unit tests:

```sh
zig build zig-tests
```

For a headless scene check, run the editor with `--scene-smoke` from `zig-out/bin`. It runs the unit tests, creates a temporary project, loads its start scene, draws it and exits:

```sh
cd zig-out/bin
xvfb-run -a env QT_QPA_PLATFORM=xcb ./bones_editor --scene-smoke
```

With `-Dqt=false`:

```sh
SDL_VIDEODRIVER=offscreen ./bones_editor --scene-smoke
```

For the Vulkan render path, `--vulkan-smoke` draws the same smoke cube
offscreen through the Vulkan RHI, reads it back and compares the cube
luminance with the OpenGL frame:

```sh
cd zig-out/bin
xvfb-run -a env QT_QPA_PLATFORM=xcb ./bones_editor --vulkan-smoke
```

The process exits with a non-zero code when a unit test fails; CI also checks
the smoke log to confirm the scene was drawn. The temporary project is removed
when the editor shuts down. CI builds and links the editor and runtime on
Linux and Windows; the headless scene check runs on Linux, and the Windows job
runs both version entry points.

`zig build` also copies the runtime assets (`engine_assets`, `public_engine_assets`, `icons`, `vscodeSample`, `plugins`) next to the executable, along with the editor font and `libassimp`.

Hosts can drive the engine through the stable C ABI in `engine/src/bones/api.h` (`bones_init`, `bones_run`, `bones_stop`, `bones_quit`). The header is installed to `zig-out/include/bones/api.h` and stays valid C.

The internal renderer contract is `engine/src/engine/graphics/rhi/rhi.h` (`Device`, `Buffer`, `Texture`, `RenderTarget`, `Shader`, `Pipeline`, `CommandList`). The OpenGL implementation in `rhi_opengl.cpp` is the reference backend; the `Renderer Contract` unit test draws a triangle into an offscreen target and reads the pixels back. The Vulkan implementation in `rhi_vulkan.cpp` renders headlessly through dynamic rendering; it is enabled by default on Linux (`-Dvulkan=false` disables it) and covered by `Renderer Contract (Vulkan)` and `Renderer Contract Resources (Vulkan)`. The resources tests on both backends cover uniform buffers, textures, index buffers and readback. Vulkan window presentation is not implemented yet.

PS3 builds still use the PSL1GHT Makefile inside Docker (`app/packaging`).

## Repository layout

- `engine/src` — engine runtime (`engine/`), editor (`editor/`), platform code (`windows/`, `ps3/`), the C ABI (`bones/`), SDK headers and unit tests.
- `app/src` — executable entry point (uses only the C ABI).
- `app/assets` — runtime assets copied next to the executable.
- `app/res` — Windows resources (icon, `.rc`).
- `app/packaging` — Dockerfile, PS3 Makefile and shader compilation script.
- `tests/runtime_game` — minimal game used to build and smoke-test the runtime without the editor.
- `tests/shaders` — GLSL sources and checked-in SPIR-V used by the renderer contract tests.
- `third_party` — vendored libraries (headers in `third_party/<lib>`, prebuilt binaries in `third_party/libs`).
- `build.zig` — build definition.

## Using the editor

### Play a game in the editor
1. Compile the game in **Game → Compile Game**.
2. Click the play button.

### Build a game
1. Open **File → Build Settings**.
2. Select the platform.
3. Click build.

On PS3, Docker must be installed and configured (**Window → Docker Configuration**).

### Compatible files

- Images: `.png .jpg .bmp .tga`
- Audio: `.wav .mp3` (44100 Hz; use 48000 Hz on PS3)
- Meshes: `.obj .fbx`
- Fonts: `.ttf`

## How the engine works

When a project is loaded, the engine indexes every file and assigns each one a unique ID. Classes backed by files, such as `Texture`, `AudioClip` and `MeshData`, inherit from `FileReference` and keep a reference to their file.

Classes such as `Component`, `GameObject` and `Vector3` inherit from `Reflective`. This lets the inspector read and modify their fields and lets scenes serialize them without knowing the concrete type.

## License

MIT. Bones Engine is based on Xenity Engine, Copyright (c) 2022-2026 Gregory Machefer (Fewnity).

## Third-party libraries

- stb (stb_image, stb_image_resize, stb_image_write): https://github.com/nothings/stb
- drmp3 / drwav (dr_libs): https://github.com/mackron/dr_libs
- JSON for Modern C++: https://github.com/nlohmann/json
- GLM: https://github.com/g-truc/glm
- Bullet 2.82 (will be replaced by Jolt Physics)
- Assimp: https://github.com/assimp/assimp
- FreeType: https://freetype.org
- ImGui (docking branch): https://github.com/ocornut/imgui
- SDL3: https://github.com/libsdl-org/SDL
