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

## Setup (PCVR)

There is no ready-made download, so you build the mod yourself. It takes a few commands and changes nothing in your original game.

### 1. What you need

- Windows 10 or 11, and a VR headset that works with SteamVR
- The **GOG version** of *Deus Ex: Invisible War*, installed. The Steam version does not work.
- [SteamVR](https://store.steampowered.com/app/250820/SteamVR/), set as the OpenXR runtime (SteamVR settings, OpenXR). Other runtimes have not been tried.
- [Visual Studio 2022](https://visualstudio.microsoft.com/) or its Build Tools, with the **Desktop development with C++** workload
- The [DirectX End-User Runtimes (June 2010)](https://www.microsoft.com/en-us/download/details.aspx?id=8109), for `d3dx9_43.dll`. Many games install it already; check for `C:\Windows\SysWOW64\d3dx9_43.dll`.
- About 3 GB of free space for a second copy of the game

### 2. Get the source

With [Git](https://git-scm.com/):

```powershell
git clone https://github.com/pytor19/InvisibleWarXR.git
cd InvisibleWarXR
```

Or choose **Code > Download ZIP** on GitHub, extract it, and open PowerShell in the extracted folder.

### 3. Build

```powershell
powershell -ExecutionPolicy Bypass -File .\fetch-deps.ps1
.\build.cmd
```

The first command downloads the OpenXR loader and headers from nuget.org and checks them. The second should end with `Built out\d3d8.dll`.

### 4. Install

Give the folder of your GOG game and a new folder for the VR copy:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -Game 'C:\Program Files\GOG Galaxy\Games\Deus Ex - Invisible War' -Target 'C:\Games\InvisibleWarXR'
```

This copies the game and adds the mod to the copy only.

### 5. Play

1. Connect the headset and start SteamVR.
2. Run `Play in VR.cmd` in the VR copy.
3. Press F9 to recentre the view if needed.

The VR copy shares its **saved games** and settings with the original, because the game keeps them in
`Documents\Deus Ex - Invisible War`. Back that folder up first if your saves matter to you.

### Update or remove

To update, run `git pull`, delete the `out` folder, then repeat steps 3 and 4 with the same folders. Your `iwstereo.ini` is kept.
To remove the mod, delete the VR copy. Your saved games stay in Documents.

### If something goes wrong

| Problem | Try |
| --- | --- |
| `Visual Studio with the C++ tools was not found` | Add the C++ workload in the Visual Studio Installer |
| `This is not the GOG version of DX2Main.exe` | Use an unmodified GOG install as `-Game` |
| `Failed to load d3dx9_43.dll` | Install the DirectX End-User Runtimes from step 1 |
| The game runs but the headset shows nothing | Start SteamVR before the game, and check that it is the OpenXR runtime |
| Anything else | Look in `System\iwstereo.log` in the VR copy |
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

## Future: a mod built from source

[Project Apostle](https://github.com/msuts/project-apostle) by msuts is an independent project that rebuilds the source code of the PC
version of *Invisible War*, so that it compiles to the same bytes as the original. It is the intended source for a future VR mod: with
the game's own code, VR could be built into the game instead of hooked into the finished program, and a standalone Quest version would
be more realistic.

That is a hope for later, not a plan with a date. The rebuild is not finished (38.8% of the game's own code matched on 23 December 2026),
and its source is private: the public repository holds progress figures and documents, no game code. InvisibleWarXR uses nothing from
it and is not affiliated with it.

## Licence

MIT, see [LICENSE](LICENSE). d3d8to9 has its own licence in `src/d3d8to9/LICENSE.md`. The OpenXR loader and headers are downloaded from
Khronos' NuGet packages (Apache-2.0). *Deus Ex* belongs to its owners; this is an unofficial fan project.
