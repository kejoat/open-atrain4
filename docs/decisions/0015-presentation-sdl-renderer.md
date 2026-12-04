# 0015: Presentation through SDL_Renderer, Dear ImGui with the SDL3 backends

- Date: 2026-12-04
- Status: accepted (Claude, work package M2.7; owner informed)

## Context

ADR [0001](0001-language-cpp.md) fixes SDL3 for window, input, audio and the final GPU scaling, and Dear ImGui for
tool UIs. SDL3 offers two ways to get pixels on screen: the 2D **SDL_Renderer** API and the low-level **SDL_GPU** API;
Dear ImGui has a backend for each (`imgui_impl_sdlrenderer3`, `imgui_impl_sdlgpu3`). Upstream Dear ImGui calls
SDL_Renderer "largely obsolete" and points new 3D-heavy projects to SDL_GPU.

What OpenA4 draws: the game renders in software into an 8-bit indexed framebuffer (plan section 1); per frame the
platform only uploads one RGBA texture of at most a few megabytes, draws it as one scaled rectangle (nearest
neighbour, whole-number factor, ADR [0007](0007-display-and-input.md)) and puts the ImGui overlay on top.

## Decision

- **SDL_Renderer** (`SDL_CreateRenderer` with automatic driver choice: Direct3D 11/12, Metal, OpenGL, Vulkan or SDL's
  GPU renderer) plus the ImGui backends **`imgui_impl_sdl3` + `imgui_impl_sdlrenderer3`** (vcpkg features
  `imgui[sdl3-binding,sdl3-renderer-binding]`).
  - It does everything we need (streaming texture, nearest/linear scaling, vsync) without shaders, so there is no
    shader toolchain (SPIR-V/DXIL/MSL) in the build.
  - It has a **software renderer** that works with SDL's dummy video driver: the viewer and later the game run
    headless in CI (`--headless`) and on machines without usable GPU drivers (VMs, some WSLg setups). SDL_GPU has no
    software fallback.
  - The cost of the "2D API" is irrelevant here: one textured quad plus the ImGui triangles per frame.
- **Scaling math stays our own** (`render::compute_presentation`, unit-tested), not `SDL_SetRenderLogicalPresentation`:
  the ADR 0007 rules (auto zoom from the height, minimum canvas, ratio/fixed/fit modes, mouse mapping) must be exact
  and identical on every platform; SDL is only told the destination rectangle.
- **Palette conversion on the CPU** (`render::to_rgba32`): simple, testable, endian-independent and cheap (an 8K
  canvas is 33 MB/frame at most; the default canvases are around 1 MB). SDL 3.4's indexed textures
  (`SDL_SetTexturePalette`) are a possible later optimisation for palette animation, not needed now.
- **SDL3 with its default vcpkg features** (Linux: X11, Wayland, ALSA, PulseAudio, PipeWire, D-Bus, udev,
  io_uring). A trimmed set (`"default-features": false`) does not work: the `imgui[sdl3-binding]` port depends on
  plain `sdl3`, which re-enables the defaults. The price is a long first Linux build (PulseAudio pulls glib, JACK,
  FFTW and more from source); afterwards the vcpkg binary cache makes it cheap. If that ever hurts, an overlay port for
  imgui that depends on `sdl3` without default features is the fix. The Linux release package (M10) may use the
  distribution's SDL3 instead.

## Consequences

- `platform` is the only module that includes SDL or ImGui backend headers; its public headers expose no SDL types.
  Tools that draw ImGui panels (`openA4-viewer`, later the editor) link `imgui::imgui` themselves.
- If the remake ever needs custom shaders (CRT filter, smooth palette effects at high resolution), switching the
  presentation path to SDL_GPU stays local to `platform/src/window.cpp`; the rest of the code only sees
  `Window::present(rgba, presentation)`.
- Linux builds need the X11/Wayland/EGL/udev development packages and `autoconf-archive` from the system (listed in
  [`../building.md`](../building.md)); vcpkg's X11/Wayland ports expect them.
