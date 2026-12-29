# Controller Overlay test - created by Vznum. Expects LuaJIT in ~/ref/lj and stb in ~/ref/stb.
cd ~/co/test; rm -rf run; mkdir -p run/sider/modules run/sider/content/controller-overlay; cp -r ../assets/skins run/sider/content/controller-overlay/; cp ../src/ControllerOverlay.lua run/sider/modules/
F="-std=c++17 -O2 -static -Wno-unused-function -I$HOME/ref/lj/src -I$HOME/ref/stb"
x86_64-w64-mingw32-g++ -shared -DCO_TEST $F -o run/sider/content/controller-overlay/controller_overlay.dll ../src/overlay.cpp ../src/gamepad.cpp -ldxguid -lsetupapi -lhid
x86_64-w64-mingw32-g++ $F -o run/host.exe host.cpp ../src/gamepad.cpp ~/ref/lj/src/lua51.dll -ld3d11 -ldxguid -lsetupapi -lhid -lgdi32 -luser32 2>&1 | grep -E "error|undefined"; cp ~/ref/lj/src/lua51.dll run/; cd run
exec env -i HOME=/root PATH=/usr/local/bin:/usr/bin:/bin WINEDEBUG=${WD:--all} LIBGL_ALWAYS_SOFTWARE=1 WINEDLLOVERRIDES="mscoree,mshtml=" timeout 400 xvfb-run -a -s "-screen 0 2560x1440x24" sh -c "wine host.exe 2>&1 | tail -100"
