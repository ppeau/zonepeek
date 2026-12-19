# Zonepeek

**In development.** See parts of your real room through the PC-streamed game on the Valve Steam Frame, in zones you
draw yourself in VR.

- Draw rectangles and circles in your space with the Frame's controllers, around your sim gear (button boxes,
  pedals, a stream deck, a keyboard): the Frame's passthrough shows the real thing there, everything else stays the
  game.
- Resize, delete or add zones; they are saved on the headset.
- A zone can stay always open, or open only while one of your hands is in it.

Zonepeek replaces [handpeek](https://github.com/ppeau/handpeek) (holes around the hands): both are built on
[peekengine](https://github.com/ppeau/peekengine), and installing one removes the other.

PCVR only (SteamVR streaming from your PC), Steam Frame only.

## Development

- `engine/` is peekengine, a git submodule: clone with `git clone --recurse-submodules`, or run
  `git submodule update --init`.
- Build for the Frame: `scripts/build-arm64.sh` (x86_64 Linux / WSL; needs
  `cmake ninja-build g++-aarch64-linux-gnu patchelf`).

## Credits

Built on peekengine; see [NOTICE](NOTICE) and `engine/NOTICE`.

## License

MIT ([LICENSE](LICENSE)). The hand tracking models (in peekengine) are CC BY-NC 4.0: non-commercial use only.
