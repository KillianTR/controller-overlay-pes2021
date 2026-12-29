# Controller Overlay for PES 2021 and SP Football Life

Shows your controller on screen while you play a match, and hides it in menus, pauses, replays and cutscenes.
A free module for [sider](https://mapote.com/doc/sider/sider7/readme.html), created by Vznum.

![Controller Overlay demo](docs/demo.gif)

## Features
- Buttons, d-pad, triggers, sticks and touchpad, live
- Only visible while the match is being played
- White and black skins, or your own
- Position, size, opacity and margins can be changed inside the game
- F8 turns it on and off

## Compatibility
| Game | Status |
| --- | --- |
| SP Football Life 2026 | Tested |
| PES 2021 on PC and its patches, other SP Football Life versions | Should work with sider 7.3.0 or newer |

If you try it on another version, please open an issue and tell us how it went.

Controllers: DualSense, DualSense Edge and DualShock 4 (USB or Bluetooth), and any XInput controller.

## Install
1. Download the zip from **Releases**.
2. Copy the folders `modules` and `content` into your sider folder (Football Life: the `SiderAddons` folder).
3. Open `sider.ini` and make sure these two lines say 1:
   ```ini
   luajit.ext.enabled = 1
   match-stats.enabled = 1
   ```
4. Add this line below the other `lua.module` lines:
   ```ini
   lua.module = "ControllerOverlay.lua"
   ```
5. Start the game with sider as usual.

## Settings
Press **Space** to open the sider overlay and **1** until you see *Controller Overlay*. Then **9 / 0** choose a setting,
**- / +** change it and **8** goes back to the default. They are saved in `content\controller-overlay\settings.ini`.

The default position, *EA FC*, is the same spot EA FC uses. Set the size to 60 to get about the same size too.

## Your own skin
Copy a folder inside `content\controller-overlay\skins`, edit the PNG files keeping their size and layout, and add the
folder name to the `skins` line in `settings.ini`.

## Remove
Delete the `lua.module` line, `modules\ControllerOverlay.lua` and the folder `content\controller-overlay`.

## Build
`src/build.sh` builds `controller_overlay.dll` with mingw-w64 (Linux, or MSYS2 on Windows). See [art](art/README.md) for the skins.

## Credits
- Created by Vznum
- Skins based on an illustration by [everesd_design](https://pixabay.com/vectors/playstation-ps4-ps5-controller-5326719/)

The code is under the [MIT license](LICENSE). The skins are not: they follow the Pixabay Content License.

This is an unofficial fan project. It is not affiliated with Konami, SmokePatch, EA or Sony. All trademarks belong to their owners.
