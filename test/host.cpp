// fake game: D3D11 window + sider-like Lua sandbox
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <initializer_list>
#include "../src/gamepad.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
extern "C" {
#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
}
static BYTE sci[0x200], sci2[0x200]; static bool has; static lua_State* L; static int M;
static int l_log(lua_State* l){ printf("  [log] %s\n", lua_tostring(l,1)); return 0; }
static int l_stats(lua_State* l){ if(!has){lua_pushnil(l);return 1;} lua_newtable(l);
 lua_pushlightuserdata(l,sci); lua_setfield(l,-2,"ptr"); DWORD mi=*(DWORD*)(sci+0x130), se=*(DWORD*)(sci+0x134);
 lua_pushnumber(l,mi); lua_setfield(l,-2,"clock_minutes"); lua_pushnumber(l,se); lua_setfield(l,-2,"clock_seconds");
 lua_pushnumber(l,sci2[0x88]==0x10?5:1); lua_setfield(l,-2,"period"); return 1; }
static int l_reg(lua_State* l){ return 0; }
static int errors;
static void call(const char* fn,int vk){ lua_rawgeti(L,LUA_REGISTRYINDEX,M); lua_getfield(L,-1,fn); lua_newtable(L); if(vk) lua_pushnumber(L,vk);
 if(lua_pcall(L,vk?2:1,1,0)){ printf("LUA ERROR %s: %s\n",fn,lua_tostring(L,-1)); errors++; } else if(!strcmp(fn,"overlay_on")&&lua_isstring(L,-1)&&vk==0){ static int once; if(once++<1) printf("%s\n",lua_tostring(L,-1)); } lua_settop(L,0); }
IDXGISwapChain* sc; ID3D11Device* dev; ID3D11DeviceContext* cx; int W=1920,H=1080; ID3D11Texture2D* bgt; 
static void bg(){ ID3D11Texture2D* bb; sc->GetBuffer(0,__uuidof(ID3D11Texture2D),(void**)&bb); ID3D11RenderTargetView* r; dev->CreateRenderTargetView(bb,0,&r); float g[4]={.20f,.42f,.17f,1}; cx->ClearRenderTargetView(r,g); if(bgt&&W==1920) cx->CopyResource(bb,bgt); r->Release(); bb->Release(); }
static long diff; static BYTE ref[3]={51,107,43};
static void shot(const char* name){ ID3D11Texture2D *bb,*st; sc->GetBuffer(0,__uuidof(ID3D11Texture2D),(void**)&bb); D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d); d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ; d.MiscFlags=0; dev->CreateTexture2D(&d,0,&st); cx->CopyResource(st,bb); D3D11_MAPPED_SUBRESOURCE m; cx->Map(st,0,D3D11_MAP_READ,0,&m);
 BYTE* o=(BYTE*)malloc(W*H*3); diff=0; for(int y=0;y<H;y++)for(int x=0;x<W;x++){BYTE*p=(BYTE*)m.pData+y*m.RowPitch+x*4; for(int c=0;c<3;c++)o[(y*W+x)*3+c]=p[c]; if(abs(p[0]-ref[0])>2||abs(p[1]-ref[1])>2)diff++;} cx->Unmap(st,0); if(name){stbi_write_png(name,W,H,3,o,W*3);} free(o); st->Release(); bb->Release(); }
static int run(int ms,int tick){ // returns drawn pixels in last frame
 DWORD t0=GetTickCount(); while(GetTickCount()-t0<(DWORD)ms){ MSG g; while(PeekMessageA(&g,0,0,0,PM_REMOVE))DispatchMessageA(&g); bg(); if(tick){ DWORD s=(GetTickCount()/tick)%60; *(DWORD*)(sci+0x134)=s; } call("display_frame",0); sc->Present(0,0); Sleep(10);} bg(); call("display_frame",0); shot(0); return diff; }
static void check(const char* n,bool ok){ printf("%s  %s\n",ok?"PASS":"FAIL",n); if(!ok)errors++; }
static void setpads(uint32_t b,float lx,float ly,float rx,float ry,float l2,float r2,bool t){ Pad p={}; p.buttons=b;p.lx=lx;p.ly=ly;p.rx=rx;p.ry=ry;p.l2=l2;p.r2=r2; p.touch[0].on=t;p.touch[0].x=.3f;p.touch[0].y=.5f; auto f=(void(*)(const Pad*))(void*)GetProcAddress(GetModuleHandleA("controller_overlay.dll"),"co_test_pad"); if(f)f(&p); }
int main(){ setvbuf(stdout,0,_IONBF,0);
 { // report decoding
  Pad p; BYTE r[78]={}; auto rep=[&](int st,int tr,int bt,int tp){ memset(r+1,0,77); r[st]=0;r[st+1]=255;r[st+2]=128;r[st+3]=128;r[tr]=255;r[tr+1]=128;r[bt]=0x20|1;r[bt+1]=0x42;r[bt+2]=2; if(tp){r[tp]=5;r[tp+1]=0xBF;r[tp+2]=0x73;r[tp+3]=0x21;r[tp+4]=0x80;} };
  auto good=[&](bool t){ uint32_t w=1u<<B_CROSS|1u<<B_UP|1u<<B_RIGHT|1u<<B_R1|1u<<B_L3|1u<<B_TOUCHPAD; return p.buttons==w&&p.lx==-1&&p.ly==1&&p.rx==0&&p.l2==1&&fabsf(p.r2-.5f)<.01f&&p.touch[0].on==t&&(!t||fabsf(p.touch[0].x-.5f)<.01f)&&!p.touch[1].on==true; };
  r[0]=1; rep(1,5,8,33); r[37]=0x80; check("DualSense USB",pad_decode(0xCE6,r,64,&p)&&good(true));
  r[0]=0x31; rep(2,6,9,34); check("DualSense Bluetooth full",pad_decode(0xCE6,r,78,&p)&&good(true));
  r[0]=1; rep(1,8,5,0); check("DualSense Bluetooth basic",pad_decode(0xCE6,r,78,&p)&&good(false));
  rep(1,8,5,35); check("DualShock 4 USB",pad_decode(0x9CC,r,64,&p)&&good(true));
  r[0]=0x11; rep(3,10,7,37); check("DualShock 4 Bluetooth",pad_decode(0x9CC,r,78,&p)&&good(true)); }
 WNDCLASSA wc={}; wc.lpfnWndProc=DefWindowProcA; wc.lpszClassName="g"; RegisterClassA(&wc); HWND w=CreateWindowA("g","g",WS_POPUP|WS_VISIBLE,0,0,W,H,0,0,0,0);
 DXGI_SWAP_CHAIN_DESC d={}; d.BufferCount=1; d.BufferDesc.Width=W; d.BufferDesc.Height=H; d.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; d.OutputWindow=w; d.SampleDesc.Count=1; d.Windowed=TRUE;
 HRESULT hr=D3D11CreateDeviceAndSwapChain(0,D3D_DRIVER_TYPE_HARDWARE,0,0,0,0,D3D11_SDK_VERSION,&d,&sc,&dev,0,&cx); printf("device %lx\n",(long)hr); if(FAILED(hr))return 1;
 CreateDirectoryA("sider\\modules",0);
 { FILE* f=fopen("sider\\sider.log","wt"); for(int i=0;i<3000;i++)fprintf(f,"noise line %d\n",i); fprintf(f,"==> device: %p\n==> swap chain: %p\n==> window handle: %p\n",dev,sc,w); fclose(f); }
 *(void**)(sci+0x38)=sci2; *(DWORD*)(sci+0x130)=0;
 L=luaL_newstate(); luaL_openlibs(L); lua_newtable(L);
 for(const char* n:{"assert","table","pairs","ipairs","string","math","tonumber","tostring","unpack","error","_VERSION","type","io","collectgarbage","jit"}){lua_getglobal(L,n);lua_setfield(L,-2,n);}
 for(const char* n:{"ffi","bit"}){ lua_getglobal(L,"require"); lua_pushstring(L,n); lua_call(L,1,1); lua_setfield(L,-2,n);}
 lua_pushcfunction(L,l_log); lua_setfield(L,-2,"log"); lua_newtable(L); lua_pushcfunction(L,l_stats); lua_setfield(L,-2,"stats"); lua_setfield(L,-2,"match");
 if(luaL_loadfile(L,"sider\\modules\\ControllerOverlay.lua")){puts(lua_tostring(L,-1));return 1;} lua_insert(L,-2); lua_setfenv(L,-2); if(lua_pcall(L,0,1,0)){puts(lua_tostring(L,-1));return 1;} M=luaL_ref(L,LUA_REGISTRYINDEX);
 lua_rawgeti(L,LUA_REGISTRYINDEX,M); lua_getfield(L,-1,"init"); lua_newtable(L); lua_pushcfunction(L,l_reg); lua_setfield(L,-2,"register"); lua_pushstring(L,"sider\\"); lua_setfield(L,-2,"sider_dir"); if(lua_pcall(L,1,0,0)){puts(lua_tostring(L,-1));return 1;} lua_settop(L,0);
 // the state the game has bound must survive
 check("main menu: hidden", run(1500,0)==0);
 has=true; check("match loading, clock still: hidden", run(800,0)==0);
 setpads(0,0,0,0,0,0,0,0); int full=run(1000,110); check("playing: visible", full>50000); printf("   pixels %d\n",full); shot("play_idle.png");
 setpads(1u<<B_CROSS|1u<<B_R1|1u<<B_UP,.9f,-.5f,0,0,0,1,0); run(400,110); shot("play_pressed.png");
 setpads(1u<<B_SQUARE|1u<<B_LEFT|1u<<B_L1|1u<<B_R3|1u<<B_TOUCHPAD|1u<<B_PS|1u<<B_OPTIONS,-1,0,.7f,.7f,.5f,.2f,1); run(400,110); shot("play_pressed2.png"); setpads(0,0,0,0,0,0,0,0);
 sci[0x20]=1; check("pause menu: hidden within 0.9 s", run(900,0)==0); sci[0x20]=0; check("resume: visible", run(500,110)>50000);
 check("throw-in, 1.5 s without clock: still visible", run(1500,0)>50000);
 check("replay/celebration: hidden", run(2600,0)==0); check("back to play", run(500,110)>50000);
 check("real-time 90 min match: visible", run(2500,1000)>50000);
 sci[0x20]=1; sci2[0x9D]=1; check("paused flag stuck but clock runs: visible", run(1500,110)>50000); sci[0x20]=0; sci2[0x9D]=0;
 sci2[0x88]=0x10; check("penalties: visible with clock stopped", run(4000,0)>50000); sci2[0x88]=5;
 check("full time: hidden", run(4000,0)==0); has=false; check("menus after the match: hidden", run(600,0)==0);
 { int n=0; for(int i=0;i<40;i++){ bg(); call("overlay_on",0); call("display_frame",0); sc->Present(0,0); Sleep(10);} bg(); call("display_frame",0); shot(0); check("settings open: preview", diff>50000);}
 call("key_down",0x30);call("key_down",0x30);call("key_down",0xBB); for(int i=0;i<30;i++){bg();call("overlay_on",0);call("display_frame",0);sc->Present(0,0);Sleep(10);} setpads(1u<<B_CIRCLE|1u<<B_DOWN,.6f,.6f,0,0,1,0,0); for(int i=0;i<30;i++){bg();call("overlay_on",0);call("display_frame",0);sc->Present(0,0);Sleep(10);} bg();call("overlay_on",0);call("display_frame",0);shot("black.png");
 // every position, resize to 2560x1440
 call("key_down",0x30); for(int i=0;i<6;i++){ if(i)call("key_down",0xBB); call("overlay_on",0); bg(); call("display_frame",0); shot(0); {char f[32];sprintf(f,"pos%d.png",i);shot(f);} if(diff<50000){printf("position %d diff %ld\n",i,diff);errors++;} }
 hr=sc->ResizeBuffers(0,2560,1440,DXGI_FORMAT_UNKNOWN,0); W=2560;H=1440; check("resolution change (no buffer references kept)",SUCCEEDED(hr)); call("overlay_on",0); bg(); call("display_frame",0); shot("p1440.png"); printf("   1440p %ld\n",diff); check("visible at 1440p",diff>85000);
 // state restore
 { D3D11_VIEWPORT v={7,8,99,88,0,1},v2; UINT n=1; cx->RSSetViewports(1,&v); cx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST); call("overlay_on",0); call("display_frame",0); cx->RSGetViewports(&n,&v2); D3D11_PRIMITIVE_TOPOLOGY t; cx->IAGetPrimitiveTopology(&t); ID3D11PixelShader* ps; cx->PSGetShader(&ps,0,0); check("game state restored",v2.TopLeftX==7&&v2.Width==99&&t==D3D11_PRIMITIVE_TOPOLOGY_LINELIST&&!ps); }
 { ULONG a,b; dev->AddRef(); a=dev->Release(); for(int i=0;i<200;i++){call("overlay_on",0);call("display_frame",0);} dev->AddRef(); b=dev->Release(); check("no leaks after 200 frames",a==b); LARGE_INTEGER f,x,y; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&x); for(int i=0;i<300;i++){call("overlay_on",0);call("display_frame",0);} QueryPerformanceCounter(&y); printf("   CPU %.3f ms per frame\n",(y.QuadPart-x.QuadPart)*1000.0/f.QuadPart/300); }
 { FILE*f=fopen("sider\\content\\controller-overlay\\settings.ini","r"); char b[2000]; int n=fread(b,1,1999,f); b[n]=0; puts(b); fclose(f);} 
 printf("errors: %d\n",errors); ExitProcess(errors); }
