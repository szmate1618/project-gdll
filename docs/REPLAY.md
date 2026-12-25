# Instant replay (experimental)

In the OpenGL viewer or a graphical game session, the client keeps up to the
last 60 seconds of gameplay and HUD state in memory. A save takes the
available history up to the key press. Recording continues while the clip
exports. You can save again after the completion message.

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

## Setup

Install [FFmpeg](https://ffmpeg.org/) with H.264, libx264, the h264_metadata
bitstream filter and QuickTime Animation (qtrle) support. On Ubuntu, install
the `ffmpeg` package. On Windows, use an FFmpeg build that includes those
encoders. Put `ffmpeg` or `ffmpeg.exe` next to the executable or on PATH.
The game package leaves this optional dependency to the player. If the
recorder fails to start, gameplay continues. After installing FFmpeg, press
F6 to start recording.

## Working with layers

Import both files at the same start time, with the MOV on the track above
the MP4. Use **straight alpha**. The MOV is lossless and can be large,
especially with moving maps or menus. The weapon, hands and world effects
belong to gameplay. The crosshair, scope, map, menus and status widgets
belong to the HUD. A player without alpha support may show a black background.

## Performance and options

The recorder uses real elapsed time. It starts at the initial framebuffer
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
H.264 stream, trying available hardware encoders before the libx264 CPU
fallback. At the target 12 Mbit/s, one minute of compressed video is
roughly 90 MB. Actual memory use also includes the retained HUD geometry,
textures, frame queues, decoding lead-in and any export in progress. Missed
sample times repeat the previous image and matching HUD together. If the
encoder cannot keep up, try 30 fps or turn recording off.

A clean export copies the compressed video. HUD exports replay the saved
draws on the graphics thread and send the transparent result to an export
worker. They use more GPU and CPU time and can take longer to finish.
