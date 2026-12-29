#!/bin/sh
# Controller Overlay - created by Vznum. Needs mingw-w64 (Linux, or MSYS2 on Windows).
cd "$(dirname "$0")" && x86_64-w64-mingw32-g++ -shared -O2 -s -std=c++17 -Wall -Wno-misleading-indentation -Wno-unused-function \
  -fno-exceptions -fno-rtti -static -o ../assets/controller_overlay.dll overlay.cpp gamepad.cpp -ldxguid -lsetupapi -lhid
