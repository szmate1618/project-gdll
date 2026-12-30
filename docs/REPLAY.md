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
| **F11** | `replay.mp4` with the HUD and reticle |
| **Shift+F11** | `gameplay.mp4` with the HUD and reticle removed |
| **Ctrl+F11** | `gameplay.mp4` and a matching transparent `hud.mov` |
| **F6** | Stop and clear the rolling history, or start a fresh recording |

Clips go in **`userdata/replays/Replay-YYYYMMDD-HHMMSS/`** beside the game
executable. The game adds a suffix for same-second saves. Exiting a session
finishes an outstanding export and discards unsaved history. No replay data
is sent to the server. Clips are silent, including game sound and voice chat.
Visible player names, menus and other on-screen information can appear in
the HUD. Review clips before sharing.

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

Import both files at the same start time, with the MOV on the track above
the MP4. Use **straight alpha**. The MOV is lossless and can be large,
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
- `--save-replay with-hud`, `--save-replay clean` or `--save-replay layers`
  enables recording and requests a clip at session exit if the recorder
  is still on and no export is in progress.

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

A clean export copies the compressed video. HUD exports replay the saved
draws on the graphics thread and send the transparent result to an export
worker. They use more GPU and CPU time and can take longer to finish.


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
