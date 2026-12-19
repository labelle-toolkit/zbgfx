# ZBgfx

[![GitHub Actions](https://github.com/cyberegoorg/zbgfx/actions/workflows/test.yaml/badge.svg)](https://github.com/cyberegoorg/zbgfx/actions/workflows/test.yaml)

When [zig](https://codeberg.org/ziglang/zig) meets [bgfx](https://github.com/bkaradzic/bgfx).

## Features

- [x] Zig api.
- [x] Compile as standard zig library.
- [x] `shaderc` as build artifact.
- [x] Shader compile from runtime via `shaderc` as child process.
- [x] Shader compile in `build.zig` and embed as zig module.
- [x] Binding for [DebugDraw API](https://github.com/bkaradzic/bgfx/tree/master/examples/common/debugdraw)
- [x] `imgui` render backend. Use build option `imgui_include` to enable. ex. for
  zgui: `.imgui_include = zgui.path("libs").getPath(b),`
- [x] Zig based allocator. (Thx @jn-jairo)

> [!IMPORTANT]
>
> - This is only zig binding. For BGFX stuff goto [bgfx](https://github.com/bkaradzic/bgfx).
> - Github repository is only mirror. Development continues [here](https://codeberg.org/cyberegoorg/zbgfx)

> [!WARNING]
>
> - `shaderc` need some time to compile.

## Vulkan surface pre-rotation (labelle-toolkit fork)

Supported 90°, 180° and 270° surface transforms use pre-rotated swapchain
images. Application coordinates remain logical: backbuffer projection
uniforms, viewports, scissors and clears rotate during submission, and
screenshots/video capture return upright logical pixels. Offscreen targets
and compute projections keep application coordinates.

Vertex shaders must use bgfx's predefined projection, view-projection or
model-view-projection uniforms. Direct clip-space output and manually supplied
projection uniforms bypass this transform. Fragment-coordinate-dependent
effects also need to account for physical backbuffer coordinates.

Caller-owned depth attachments must cover the physical swapchain dimensions.
If a logical-sized attachment cannot cover a quarter-turn image, the renderer
keeps identity/compositor presentation. Mirror transforms likewise keep
compositor presentation.

Run the coordinate, projection, readback and depth-layout tests with
`zig build test -Dwith_shaderc=false`. Actual rotated-surface rendering,
composition and performance still require device validation.

## Asynchronous screenshot readback (labelle-toolkit fork)

Upstream fulfils `bgfx::requestScreenShot` by waiting on the render thread
for the GPU to finish the frame before it calls `CallbackI::screenShot`. On
Metal, Vulkan and OpenGL (main back buffer, GL 3.2+/ES 3.0+, not WebGL) this
fork only records the copy into a persistent CPU-visible buffer and hands the
pixels to `screenShot` once the GPU is done, checked once per frame without
waiting. `screenShot` is still called on the render thread, once per request
and in request order, usually one or two frames later than upstream. Pending
captures are delivered at shutdown. D3D11/D3D12 keep the blocking readback.

The patch lives in `libs/bgfx/src/screenshot_readback*.h` plus a few hook
lines in each renderer (and a `pollScreenShots` hook in `bgfx.cpp`), so syncs
with upstream stay small merges. Build with `-Dscreenshot_async_readback=false`
(it sets `BGFX_CONFIG_SCREENSHOT_ASYNC_READBACK` to 0) to get upstream's
blocking behaviour back, for code that requests a screenshot, calls `frame()`
once and expects the capture to be done.

## License

Folders `libs`, `shaders` is copy&paste from [bgfx](https://github.com/bkaradzic/bgfx) for more sell-contained
experience and is licensed by [LICENSEE](https://github.com/bkaradzic/bgfx/blob/master/LICENSE)

ZBGFX is licensed by [WTFPL](LICENSE)

## Zig version

Minimal is `0.17.0`. But you know try your version and believe.

## Bgfx version

See `build.zig.zon` for pinned commits.

### Upgrade BGFX by yourself.
- Uncomment deps in `build.zig.zon`.
- Change commit ref and hash for deps you need.
- `zig build -Dwith_sync sync`.
- Comment deps in `build.zig.zon`.

## Getting started

Copy `zbgfx` to a subdirectory of your project and then add the following to your `build.zig.zon` .dependencies:

```zig
    .zbgfx = .{ .path = "path/to/zbgfx" },
```

or use `zig fetch --save ...` way.

Then in your `build.zig` add:

```zig
const zbgfx = @import("zbgfx");

pub fn build(b: *std.Build) void {
    const exe = b.addExecutable(.{ ... });

    const zbgfx_dep = b.dependency("zbgfx", .{});
    exe.root_module.addImport("zbgfx", zbgfx_dep.module("zbgfx"));
    exe.linkLibrary(zbgfx.artifact("bgfx"));
    _ = try zbgfx.build_step.installShaderc(b, zbgfx_dep);
}
```

## Usage

See examples for binding usage and [bgfx](https://github.com/bkaradzic/bgfx) for bgfx stuff.

## Build options

| Build option    | Default | Description                                          |
|-----------------|---------|------------------------------------------------------|
| `shared`        | `false` | Build as shared library.                             |
| `imgui_include` | `null`  | Path to ImGui includes (need for imgui bgfx backend) |
| `multithread`   | `true`  | Compile with `BGFX_CONFIG_MULTITHREADED`             |
| `with_shaderc`  | `true`  | Compile with `shaderc`                               |


## Useful tools
- [bgfx_shader_analyzer](https://github.com/r0ckHopper/bgfx_shader_analyzer) - LSP for bgfx shaders.

## Examples

Run this for build all examples:

```sh
cd examples
zig build
```

### [Minimal GLFW](examples/minimal-glfw/)

Minimal setup with GLFW for window and input.

```sh
zig-out/bin/minimal-glfw
```

| Key | Description  |
|-----|--------------|
| `v` | Vsync on/off |
| `d` | Debug on/off |

### [Shader embed](examples/shader-embed/)

Basic usage of shaders compiled in build and embed to zig module.

```sh
zig-out/bin/shader-embed
```

| Key | Description  |
|-----|--------------|
| `v` | Vsync on/off |
| `d` | Debug on/off |

### [Shader runtime](examples/shader-runtime/)

Basic usage of shader compile in runtime.
Try edit shaders in `zig-out/bin/shaders` and hit `r` to recompile.

```sh
zig-out/bin/shader-runtime
```

| Key | Description                 |
|-----|-----------------------------|
| `v` | Vsync on/off                |
| `d` | Debug on/off                |
| `r` | Recompile shaders form file |

### [ZGui](examples/zgui/)

Minimal setup for zgui/ImGui.

```sh
zig-out/bin/zgui
```

| Key | Description  |
|-----|--------------|
| `v` | Vsync on/off |
| `d` | Debug on/off |

### [debugdraw](examples/debugdraw/)

DebugDraw api usage example.

```sh
zig-out/bin/debugdraw
```

| Key | Description  |
|-----|--------------|
| `v` | Vsync on/off |
| `d` | Debug on/off |


