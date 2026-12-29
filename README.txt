CONTROLLER OVERLAY 1.5.0
created by Vznum

Shows your controller on screen while you play a match, and hides it in menus, pauses,
replays and cutscenes. For PES 2021 and SP Football Life on PC, with sider 7.3.0 or newer.

INSTALL
1. Copy the folders "modules" and "content" into your sider folder
   (Football Life: the "SiderAddons" folder).
2. Open sider.ini and make sure these two lines say 1:
       luajit.ext.enabled = 1
       match-stats.enabled = 1
3. Add this line below the other lua.module lines:
       lua.module = "ControllerOverlay.lua"
4. Start the game with sider as usual.

USE
F8                 turn the overlay on or off (it is remembered)
Space, then 1      open the sider overlay and switch to "Controller Overlay" for the settings:
                   9 / 0 choose, - / + change, 8 default
Settings: when to show it, skin (white, black), position, size, opacity and margins.
The default position, "EA FC", is on the right, a bit below the corner. It ignores the margins.
They are saved in content\controller-overlay\settings.ini

CONTROLLERS
DualSense, DualSense Edge and DualShock 4 (USB or Bluetooth), and any XInput controller.

YOUR OWN SKIN
Copy a folder inside content\controller-overlay\skins, edit the PNG files keeping their size and
layout, and add the folder name to the "skins" line in settings.ini.

REMOVE
Delete the lua.module line, modules\ControllerOverlay.lua and content\controller-overlay.
