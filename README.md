# Zonepeek for Steam Frame

See parts of your real room through the PC VR game streamed to the **Steam Frame**, in zones you draw yourself in VR:
around a button box, pedals, a stream deck or a keyboard. The headset's own passthrough (Valve's camera image) shows the
real thing in the zones, and everything else stays the game.

<img src="docs/panel.png" alt="The Zonepeek panel in the SteamVR dashboard" width="640">

- Draw rectangles and circles right on the real objects, with the Frame's controllers. Up to 4 zones.
- Each zone is **always open**, or opens only while a hand or a controller is **inside** it.
- Your zones are saved on the headset and come back in place after SteamVR restarts: Zonepeek recognises your room.

> Unofficial. Not affiliated with or endorsed by Valve.

> [!IMPORTANT]
> **Work in progress.** Zonepeek is a personal project I built for my own sim rig and share as is, for free. Expect bugs,
> and test it at your own risk.

> [!WARNING]
> **Steam Frame only, and only for games streamed from a PC.** The zones are cut in the picture that comes from the PC:
> without the PC stream, or in a game that runs on the headset itself, there are none.

> [!CAUTION]
> **Known Steam Frame bug (SteamOS 0.5.11, not Zonepeek): the right hand is tracked less well than the left.**
> SteamOS gives a copy of the upper *left* tracking camera's picture where the upper *right* camera's should be,
> so your right hand is seen by 2 cameras instead of 3. It happens with every app that uses the Frame's cameras,
> and a factory reset doesn't fix it. Zones that open only while a hand is in them react later to the right hand until Valve fixes it. Reported to Valve: [SteamOS #3227](https://github.com/ValveSoftware/SteamOS/issues/3227). Details: [Known issue](https://github.com/ppeau/handpeek#known-issue-the-right-hand-is-tracked-less-well-steamos-0511).

## Requirements

- A **Steam Frame**, with SteamVR **streaming from a PC**.
- The headset's camera turned on in SteamVR's settings. Zonepeek's panel warns when it is off.

Nothing else to install. Zonepeek works alone or together with [Handpeek](https://github.com/ppeau/handpeek) 2 (holes that
follow your hands): both share one hand tracker and one room calibration. Handpeek 1.x keeps the cameras for itself: update
it, or close it while Zonepeek looks for your room.

## Install / update

From a terminal on the headset (or over SSH):

```bash
curl -fsSL https://raw.githubusercontent.com/ppeau/zonepeek/main/scripts/install.sh | bash
```

Run it again to update. **Restart SteamVR once** after the first install, and when the installer says so. Everything goes in
your home folder (`~/.local/share/zonepeek`, and `~/.local/share/peekengine` for the parts shared with Handpeek): no root,
and nothing of SteamOS is modified.

## Use

1. Start SteamVR on the PC, so the headset shows the PC stream.
2. In the headset's menu bar: **+ › Launch a program › Zonepeek**. Its panel appears in the bar.
3. Press **Edit zones**, then close the menu with the Steam button. You see your room.
4. The first time in a room, a card guides you through the [room calibration](#room-calibration).
5. Draw your zones. The violet ball on your controller is where each point goes.

<img src="docs/drawing.png" alt="Drawing a zone: the banner, the zone's outline and the list of buttons" width="640">

| Button | What it does |
|---|---|
| **Trigger** | places a point: 4 corners for a rectangle, 3 points on the edge for a circle |
| **Trigger**, held on a corner | moves the corner (on a circle: resizes it) |
| **Grip** | rectangle or circle; with the ball in a zone: always open, or open only with a hand in it |
| **B** | takes back the last point; held: cancels the zone being drawn, or deletes the zone the ball is in |
| **A** | your room, or the game |

6. Open the menu again and press **Done** to keep your zones, or **Cancel** to get back the ones you had before.

To quit Zonepeek: tap its icon in the dashboard's bar, then **Close**.

### The panel

- **Zones on / off** — off, the hand tracker and the passthrough setting stop too.
- **Always open / Hand inside**, **Delete** and **Redraw** — for each zone.
- **Edge fade** and **Opacity** — how soft the zones' edges are, and how much of the passthrough shows.
- **Show after** and **Hold when lost** — for Hand inside zones: how long a hand must be there before the zone opens, and
  how long it stays open after.
- **Start with SteamVR** — off at first. On, Zonepeek starts each time SteamVR starts on the headset.
- **Glowing zones** — off at first. On, the outlines of your zones stay visible in the game.
- **SteamVR on the PC** — start or restart SteamVR on the PC, when [vrboot](https://github.com/ppeau/vrboot) is set up
  (optional).

The icon's square shows the state: green, the PC stream is there; orange, it is reconnecting; red, it is lost; no square,
the zones are off.

<img src="docs/icons.png" alt="Zonepeek's icon: green square, orange square, red square, no square" width="480">

## Room calibration

You do it once per room, sitting as you play. It learns your room, so your zones come back in place, and what looks like a
hand there but isn't. The cards say what to do; hold **A** for a second to go on, or **B** for 2 seconds to give up.

<img src="docs/calibration.png" alt="The cards: look around with your hands hidden, then show your hands" width="800">

1. **Hide your hands and look around** slowly, left and right, up and down, until the wheel is green. If you can't turn that
   far, hold A to skip the rest.
2. **Hold your controls** for 15 seconds: Zonepeek learns where your hands are when you play.

After SteamVR restarts, look around your zones for a few seconds: they come back once the room is recognised. Zones belong to
the room they were drawn in. If you moved a lot of things, or sit somewhere else in the room, it may not be recognised: draw
the zones again.

**Privacy:** the headset's cameras are used to recognise the room and find your hands. No picture is kept and nothing leaves
the headset: only points to recognise the room by are saved.

## Power use

- With one zone always open, streaming the PC desktop, I couldn't measure any extra power: the difference with Zonepeek closed
  was smaller than the normal ups and downs (about 0.5 W). It uses less than 1 % of one CPU core and about 250 MB of memory.
- **Not measured yet:** in a game, and with Hand inside zones. Those need the hand tracker, which cost 1.2 to 1.9 W with
  Handpeek 1.1. It only runs while such a zone is on.
- An open zone needs the SteamVR setting `camera/forceSceneAlphaBlending`, which cost about 3 W with Handpeek 1.1. Zonepeek
  has it on only while a zone is open. If Zonepeek crashes or the battery runs out meanwhile, a small clean-up service turns
  it back off, at the latest when SteamVR next runs.

## Troubleshooting

- **Zonepeek isn't in the menu:** run the installer again, then restart SteamVR.
- **The icon is red, or the panel says "Not connected to SteamVR on the PC":** the PC stream is gone. Reconnect the
  headset to SteamVR on the PC.
- **Everything is green while you stream, or the PC's windows don't show:** check that Windows isn't locked. Unlock the PC, then
  reconnect the headset to SteamVR.
- **The zones stay closed although everything is green:** restart SteamVR once (needed after the first install). After a
  SteamOS or SteamVR update, run the installer again, then restart SteamVR.
- **The panel says the camera is off:** turn the headset's camera on in SteamVR's settings.
- **UmeFrame:** its hand tracker and Zonepeek's can't use the cameras at the same time. UmeFrame's is paused while Zonepeek
  tracks your hands, and comes back by itself afterwards.
- **SteamVR has a problem and you want to rule Zonepeek out:** this turns off everything SteamVR loads for Zonepeek and Handpeek.
  Then restart SteamVR. Run the installer to put it back.

  ```bash
  rm -f ~/.config/systemd/user/steamvr.service.d/peek-camtap.conf ~/.local/share/vulkan/implicit_layer.d/peek_holes.json
  systemctl --user daemon-reload
  ```

- **"Room not found":** look at your zones from where you drew them, slowly, with the lights on.

## Uninstall

```bash
curl -fsSL https://raw.githubusercontent.com/ppeau/zonepeek/main/scripts/install.sh | bash -s -- --uninstall
```

It closes Zonepeek, turns the passthrough setting back off if it was Zonepeek's, and removes its files. The parts shared with
Handpeek stay as long as Handpeek is installed. Restart SteamVR if it says so. Your zones and learned rooms are kept, in case
you come back. To remove them too (this also removes Handpeek's room calibration):

```bash
rm -rf ~/.config/zonepeek ~/.config/peekengine/rooms ~/.config/peekengine/room*.map
```

## Development

- `engine/` is peekengine, a git submodule: clone with `git clone --recurse-submodules`, or run
  `git submodule update --init --recursive`.
- Build for the Frame: `scripts/build-arm64.sh` (x86_64 Linux / WSL; needs
  `cmake ninja-build g++-aarch64-linux-gnu patchelf`).

## Credits

Built on peekengine; see [NOTICE](NOTICE) and `engine/NOTICE`.

## License

MIT ([LICENSE](LICENSE)). The hand tracking models (in peekengine) are CC BY-NC 4.0: non-commercial use only.
