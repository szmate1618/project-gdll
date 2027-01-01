# Instant replay (experimental)

In the OpenGL viewer or a graphical game session, the client keeps up to the
last 60 seconds of gameplay and HUD state in memory. A save takes the
available history up to the key press. Recording continues while the clip
exports. You can save again after the completion message.

Minimizing the window or reconnecting to a game pauses capture. Recording
resumes automatically with the earlier footage still in memory. If the game
freezes for more than one second between frames, the clip cuts directly to
the next frame. Shorter hitches keep their original duration.

| Key | Files in each clip folder |
| --- | --- |
| **F11** | Clean `gameplay.mp4` and compressed HUD data in `hud.zst` |
| **Shift+F11** | `replay.mp4` with the HUD and reticle baked in |
| **F6** | Stop and clear the rolling history, or start a fresh recording |

Clips go in **`userdata/replays/Replay-YYYYMMDD-HHMMSS/`** beside the game
executable. The game adds a suffix for same-second saves. Exiting a session
finishes an outstanding export and discards unsaved history. No replay data
is sent to the server. Clips are silent, including game sound and voice chat.
Visible player names, menus and other on-screen information can appear in
the HUD. The archive can also include the entire satellite image and road
network, even if only a small part was on screen. Review clips before sharing.

**F11 is the fast save during play.** You can watch the MP4 immediately.
Keep `hud.zst` beside it for future offline compositing. The archive stores
drawing instructions and assets. There is no playback tool for it yet.
Use **Shift+F11** when you need a single video showing the HUD. This takes
longer because the game renders the HUD and re-encodes the video.

## Finding a slow frame

Every saved clip includes **`performance.csv`**. Open it beside the video
and sort by `frame_ms` to find long frames. Seek to `video_ms` in the
clip and check the surrounding rows. Times are in milliseconds. There is
one row per real render, including renders between video samples.

| Columns | Meaning |
| --- | --- |
| `video_frame`, `video_ms` | Zero-based sample and time in the exported video, after pauses, cuts and trimming |
| `video_frames` | How many video frames show this image, including repeats. Zero means this render did not replace the displayed image. |
| `frame` | Render number within this game session, also used for the worst frame in diagnostic logs |
| `frame_ms`, `fps` | Elapsed time between completed presentations and its reciprocal in frames per second. The first frame after a break measures that iteration alone. |
| `cpu_simulation_ms`, `cpu_preparation_ms`, `cpu_render_ms` | Time on the main thread for simulation and updates, drawing preparation, then rendering including replay capture and HUD |
| `cpu_replay_ms` | Portion of render time spent on foreground replay work, including capture and export updates. Background encoding runs separately. |
| `gpu_ms` | Asynchronous GPU render time for the same frame. Blank if unsupported, skipped or still pending at export. |
| `queue_ms`, `presentation_ms` | Frame queue wait and final presentation including any VSync wait |

Use the mean of `frame_ms` to calculate sustained FPS as 1,000 divided by
that mean. The video's 30 or 60 fps rate is independent of gameplay speed.
CPU and GPU work can overlap. A wait during capture or presentation can
reflect earlier graphics work. If the clip starts on a repeated picture,
the first row describes the render that supplied that picture.

The recorder keeps at most 60,000 recent render measurements. At extremely
high frame rates the earliest measurements can fall outside this limit.
**F6** clears unsaved measurements with the video. The multiplayer client's
diagnostic log separately records a short timing summary about once per
second, even with replay off. Reports can include those summaries under
**Diagnostic logs**. The CSV and footage stay local.

## What comes with the game

The Linux and Windows packages include the three shared [FFmpeg](https://ffmpeg.org/)
libraries used by replay. Players do not need an FFmpeg installation or a
command-line encoder. Keep the Linux `lib/` folder or the Windows DLLs with
the game, even when recording is off.

The recorder tries VA-API on Linux, NVENC on supported NVIDIA systems and
hardware Media Foundation on Windows. The driver determines which hardware
encoders are available. The included OpenH264 encoder handles CPU fallback
and exports with the HUD baked in. No graphics driver is included.

On Linux, FFmpeg may report that the driver does not support some requested
packed headers. It uses the supported subset. If the next line says
`Replay encoder: h264_vaapi`, hardware encoding started successfully.

## Working with layers

The command-line option `--save-replay layers` exports `gameplay.mp4` and
a matching transparent `hud.mov` on exit. Import both files at the same
start time, with the MOV on the track above the MP4. Use **straight alpha**.
The MOV is lossless and can be large,
especially with moving maps or menus. The weapon, hands and world effects
belong to gameplay. The crosshair, scope, map, menus and status widgets
belong to the HUD. A player without alpha support may show a black background.

## Performance and options

The recorder tracks real time during gameplay. It starts at the initial framebuffer
size, fitted within 1920 × 1080 and rounded for video encoding. Resizing
preserves the clip dimensions and fits the new image inside them.

- `--no-replay` starts with recording off. F6 still works.
- `--replay-fps 30` reduces capture and encoding work. The default is 60.
- `--replay` also enables recording for hidden runs or the viewer's bounded
  frame runs. These are off by default. Headless sessions, servers and the
  experimental Vulkan viewer have no replay capture.
- `--save-replay MODE` enables recording and requests a clip at session
  exit if the recorder is still on and no export is in progress. Use
  `portable` for the F11 files, `with-hud` for the Shift+F11 video,
  `clean` for gameplay alone or `layers` for two video tracks.

The client takes a GPU copy before drawing the reticle and HUD, converts
the scene to NV12 and queues asynchronous readback. A worker encodes one
H.264 stream, trying available hardware encoders before the OpenH264 CPU
fallback. At the target 12 Mbit/s, one minute of compressed video is
roughly 90 MB. Bitrate varies, especially on CPU because the encoder keeps
every frame. Actual memory use also includes the retained HUD geometry,
textures, frame queues, decoding lead-in and any export in progress. For gaps
of up to one second between rendered frames, missed samples repeat the previous
image and matching HUD together. If the encoder cannot keep up, try 30 fps
or turn recording off.

A clean or portable save copies the compressed video packets directly into
the MP4. Portable saves also compress the recorded HUD on a worker. The
recorder retains CPU copies of the shared geometry, image pixels and map.
It collects up to 25 adaptive background opacities with the scene readback.
Only the two rendered HUD modes redraw the saved overlays on the graphics
thread. Baking the HUD into a single video also decodes and re-encodes it.

## Portable HUD format

`hud.zst` contains one checksummed Zstandard stream. The decompressed
header starts with the eight ASCII bytes `GDHUD001`, followed by the video
width, height, frames per second and displayed frame count. Reject unknown
versions. All numbers are little-endian. Integers are unsigned 32-bit unless
specified. Floats are IEEE binary32, vectors are consecutive floats, and
matrices are column-major. There is no padding.

Read frame records until their repeat counts sum to the displayed frame
count. Frame zero matches the first displayed MP4 picture after trimming
the keyframe lead-in. Each record contains the following fields in order.

1. Repeat count including this picture, scene rectangle (x, y, width, height)
   and presentation target width and height in top-left pixels. Fit the
   entire target to the video canvas with the same letterboxing as gameplay.
2. Reticle mode (0 absent, 1 original, 2 zoom10, 3 zoom1). A nonzero mode
   adds spread and center x/y as three floats in the reticle shader's units.
3. HUD width and height, then backdrop group count. If nonzero, read RGB
   as three floats, then one rectangle (four top-left pixel floats) and
   one opacity per group. Opacity is a binary16 bit pattern in the low 16
   bits of an integer. The first 16 groups are panels, then four action
   and five page sectors. Draw these behind the UI, after the reticle.
4. Transform count and 4×4 matrices, then draw count and draws in paint
   order. Each draw stores translation x/y, a signed 32-bit GL scissor
   rectangle (bottom-left origin, negative width disables), zero-based
   transform index and mesh reference. Apply translation before the matrix.
   A nonzero mesh is followed by an image reference. Mesh zero introduces
   a map draw.

Meshes, images and maps have independent, clip-wide ID tables. ID zero
means absent. Each new ID is one greater than the previous maximum in
that table, starting at one. Its definition immediately follows that
first reference. Later references contain only the ID.

- A mesh definition contains vertex count, vertices, index count and
  triangle indices. Each vertex contains two position floats, two UV
  floats and four premultiplied RGBA bytes.
- An image definition contains width, height and tightly packed RGBA8
  pixels in original row order. Text, icons and other UI textures use
  premultiplied alpha and linear filtering. A zero image uses vertex color.
- A map definition contains a satellite image reference (original sRGB,
  nearest filtering), a 3×3 **binary64** transform from world (X east,
  Z south, 1) to UV, minimap span in metres as a float, road vertex count
  and a flat list of X/Z triangle vertices in metres.

Every map draw contains the map reference followed by a minimap flag,
size, origin, extent, road cache flag and road center. Each flag is an
integer and each other field is a two-float vector. The full map uses UV
origin and extent. The north-up minimap uses a world center as origin and
1.15× contrast. Draw the four-sample road overlay around its recorded
center with 1.25× coverage and linear filtering when cached, otherwise
1× coverage and nearest filtering. Markers and labels use ordinary mesh
draws. The reference shaders are `ui/hud.vert`, `ui/hud.frag`,
`ui/hud-backdrop.frag` and `shaders/reticle.frag`.


## Building and redistributing the libraries

The clients link to FFmpeg 7.1.6 `libavcodec`, `libavformat` and `libavutil`
directly. The reduced build enables H.264 recording and decoding, QuickTime
Animation encoding for the alpha layer, and MP4/MOV output. It includes
OpenH264 2.6.0 and uses NVIDIA codec headers 12.1.14.0. Server-only builds
with `GD_VIEWER=OFF` skip the replay dependencies.

On Linux, CMake runs `tools/build_replay_libraries.py` during the first
graphical client build. It checks the source archive hashes and uses the
`replay-downloads/` cache under the build directory. Use Python 3.12,
GCC, G++, Make, pkg-config, NASM and libva development headers. The
`ffmpeg` and `ffprobe` commands are optional independent test decoders.

For a Windows x64 source build, use the `windows-replay-sdk` artifact from
the same workflow or build it on Linux with the MinGW-w64 Win32 toolchain.

```sh
sudo apt install g++-mingw-w64-x86-64-win32 nasm make pkg-config
python3 tools/build_replay_libraries.py --target windows --output build/replay-windows
```

Copy the resulting directory to `build/replay-libs/` on the Windows build
host before configuring MSVC, or point `-DGD_REPLAY_LIBRARIES=...` at it.
The directory contains the headers, module definitions, DLLs and notices.
CMake makes import libraries and copies the DLLs beside each graphical binary.

This software uses FFmpeg under LGPL 2.1 or later. The source distribution
`replay-sources.zip` is published separately from the player download. It
contains the unmodified archives and the script with the build configuration
for both platforms. Keep that matching distribution available alongside
redistributed game packages. The shared libraries can be replaced with
ABI-compatible builds. See `licenses/FFmpeg-LGPL-2.1.txt`, the additional
notices under `licenses/` and [FFmpeg's distribution guide](https://ffmpeg.org/legal.html).
