# InvisibleWarXR

A VR mod for the PC version of *Deus Ex: Invisible War*: stereo picture, head tracking and motion controllers through OpenXR.
It is an early version, tested on one PC with a Quest 3 through SteamVR. There are no releases, only source code.

You need your own copy of the game. **Only the GOG version works**, because the mod uses fixed addresses inside its `DX2Main.exe`.
No game files are included here.

## Platforms

| Platform | State |
| --- | --- |
| PCVR (Windows, OpenXR) | Works, early version |
| Standalone Quest | Possible later; nothing built yet, see [TODO](TODO.md) |

## Build and install

These steps are for PCVR.

You need Windows, Visual Studio 2022 with the C++ desktop tools, SteamVR and the DirectX 9 runtime (`d3dx9_43.dll`, 32-bit).

```powershell
.\fetch-deps.ps1
.\build.cmd
.\install.ps1 -Game 'C:\Program Files\GOG Galaxy\Games\Deus Ex - Invisible War' -Target 'D:\Games\InvisibleWarXR'
```

`install.ps1` makes a separate copy of the game and never changes the original. Start SteamVR, then `Play in VR.cmd` in the copy.
Saved games are shared with the original, because the game keeps them in Documents.

## Controls

| Control | In the game | In menus and conversations |
| --- | --- | --- |
| Right hand | Aim | Point |
| Left stick / right stick | Walk / turn | Right stick: move the selection |
| Right trigger | Use or fire the held item | Select, next line |
| Left trigger | Chosen biomod | Select |
| A | Interact | Confirm, next line |
| B | Jump | Back; in conversations: confirm, next line |
| X | Inventory; hold: quick load | Back |
| Y | Goals and notes; hold: quick save | Back |
| Left grip (hold) | Biomod wheel | |
| Right grip | Tap: next weapon; hold: item wheel | |
| Left stick click / right stick click | Crouch / alternate fire | |
| Right stick held up | Throw | |
| Left menu button | Game menu (SteamVR takes this button, see [TODO](TODO.md)) | Back |

A, B, X, Y or a trigger skips a video. On the keyboard, F9 recentres the view.
Settings such as turning, world scale and arm position are in `System\iwstereo.ini` in the VR copy.

## How it works

`d3d8.dll` sits beside the game, which loads it in place of the Windows one. It passes Direct3D 8 on to Direct3D 9 with a built-in
[d3d8to9](https://github.com/crosire/d3d8to9), draws the scene once per eye, and hands the picture to OpenXR through Direct3D 11.
It also hooks a few functions of the running game for the camera, aiming, input and windows. The program file on disk is not changed.

| File in `src` | What it does |
| --- | --- |
| `d3d8proxy.cpp` | Device hooks and drawing for both eyes |
| `pcvr/xr.h` | The headset on a PC: OpenXR session and picture |
| `camera.h`, `head.h` | Camera hook and head pose |
| `panel.h`, `pointer.h` | Menus, text and pointer in the room |
| `hands.h`, `arms.h` | Controls, windows, wheels; arms and held items |
| `focus.h`, `diag.h` | Window focus; logging |

The layout follows Team Beef's [JKXR](https://github.com/Team-Beef-Studios/JKXR), which serves Quest, Pico and PC from one repository:
shared VR code in `src`, and one folder for each platform with its own version of the same calls. Here that is `src/pcvr`, with
`xrPrepare`, `xrStart`, `xrNextFrame` and `xrSubmitFrame`; a Quest version would get `src/quest`. The controller reading in `hands.h`
(`startControls`, `readControls`) still uses OpenXR directly and would have to be split the same way.

For testing without a headset, set `Fake=1` (still) or `Fake=2` (moving head) under `[Headset]` in `iwstereo.ini`.

## Licence

MIT, see [LICENSE](LICENSE). d3d8to9 has its own licence in `src/d3d8to9/LICENSE.md`. The OpenXR loader and headers are downloaded from
Khronos' NuGet packages (Apache-2.0). *Deus Ex* belongs to its owners; this is an unofficial fan project.
