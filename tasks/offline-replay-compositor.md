# Offline replay compositor

- [ ] Build a standalone tool that takes an **F11** clip folder and combines
  `gameplay.mp4` and `hud.zst` into a new MP4 matching **Shift+F11**. Keep the
  original files intact. It should work without launching the game or
  loading the original map.

Use the [portable HUD format](../docs/REPLAY.md#portable-hud-format) and the
assets embedded in the archive. Match the first HUD record to the first
displayed video frame after trimming. Honor repeat counts and letterboxing
so the reticle, panels, minimap and full map stay aligned.

Compare a clip against a baked export of the same frames, including a
window resize and a switch to the full map. Check the duration and overlay
placement at both ends. Report damaged or incompatible archives and timing
mismatches without publishing a partial video.
