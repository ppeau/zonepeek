# Zonepeek

**In development.** See parts of your real room through the PC-streamed game on the Valve Steam Frame, in zones you
draw yourself in VR.

- Draw rectangles and circles in your space with the Frame's controllers, around your sim gear (button boxes,
  pedals, a stream deck, a keyboard): the Frame's passthrough shows the real thing there, everything else stays the
  game.
- Resize, delete or add zones; they are saved on the headset.
- A zone can stay always open, or open only while one of your hands is in it.

- The first time you draw in a room, a short room calibration comes first: it learns your room, so your zones come back in
  place after SteamVR restarts, and what looks like a hand there but isn't. Handpeek 2 uses the same one.

Zonepeek works alone or together with [Handpeek](https://github.com/ppeau/handpeek) 2 (holes around the hands): both are
built on [peekengine](https://github.com/ppeau/peekengine) and share one hand tracker and one room calibration. Handpeek
1.x keeps the cameras for itself: close it while Zonepeek looks for your room, or update it.

PCVR only (SteamVR streaming from your PC), Steam Frame only.

> [!CAUTION]
> **Known Steam Frame bug (SteamOS 0.5.11, not Zonepeek): the right hand is tracked less well than the left.**
> SteamOS gives a copy of the upper *left* tracking camera's picture where the upper *right* camera's should be,
> so your right hand is seen by 2 cameras instead of 3. It happens with every app that uses the Frame's cameras,
> and a factory reset doesn't fix it. Zones that open only while a hand is in them react later to the right hand until Valve fixes it. Reported to Valve: [SteamOS #3227](https://github.com/ValveSoftware/SteamOS/issues/3227). Details: [Known issue](https://github.com/ppeau/handpeek#known-issue-the-right-hand-is-tracked-less-well-steamos-0511).

## Development

- `engine/` is peekengine, a git submodule: clone with `git clone --recurse-submodules`, or run
  `git submodule update --init --recursive`.
- Build for the Frame: `scripts/build-arm64.sh` (x86_64 Linux / WSL; needs
  `cmake ninja-build g++-aarch64-linux-gnu patchelf`).

## Credits

Built on peekengine; see [NOTICE](NOTICE) and `engine/NOTICE`.

## License

MIT ([LICENSE](LICENSE)). The hand tracking models (in peekengine) are CC BY-NC 4.0: non-commercial use only.
