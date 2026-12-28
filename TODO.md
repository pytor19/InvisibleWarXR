# To do

Reported from play in the headset:

- **Menu button:** the left controller's menu button is meant to open the game menu, but SteamVR always takes it for its own menu. The game menu needs another button.
- **Inventory (X):** the buttons at the bottom (drop, and what looks like back) cannot be reached with the pointer.
- **Inventory (X):** the screen mentions swapping with the right mouse button, which does not work.
- **Binoculars:** when selected they sit to the left instead of in the middle; in use they appear in the middle of the body, and zooming leaves visual artifacts.

Standalone Quest (an idea for later, none of this has been tried):

- The game is a 32-bit Windows program without source code, so it needs an x86 and Windows layer on the headset, or a port.
- First idea: run the PC game with this DLL in WinlatorXR, whose XrAPI takes side-by-side pictures and sends tracking over UDP. That needs a second version of the headset part in `src/pcvr/xr.h`, in `src/quest`, and of the controller reading in `src/hands.h`.
- Second idea: start from the Xbox version of the game with a recompiler. This DLL could then not be used as it is.
- Open question for both: whether a Quest is fast enough to draw every scene twice.

Known gaps:

- Scope zoom has no effect in the headset.
- Leaning through walls is possible.
- On-screen hints name keyboard and mouse buttons; the wheels show numbers instead of names.
- Not tried for real yet: security terminals, hacking, installing biomods and weapon mods, controlling a bot, holding a gun.
