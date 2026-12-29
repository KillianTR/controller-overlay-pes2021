// Controller Overlay - created by Vznum
// Draws the controller straight into the game's back buffer. Sider calls the Lua module once per frame, just before
// the frame is shown, and the module calls co_frame(): no hooks, no extra window, works in exclusive fullscreen.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gamepad.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

#define API extern "C" __declspec(dllexport)
template <class T> static void drop(T*& p) { if (p) { p->Release(); p = 0; } }

enum Setting { S_CORNER, S_SIZE, S_OPACITY, S_MARGIN_X, S_MARGIN_Y, S_KEY, S_COUNT };
static float g_set[S_COUNT] = { 0, 100, 95, 3, 5, 0 };
static char g_status[160] = "starting";
static char g_skin[64] = "white", g_loaded[64];
static HMODULE g_self;

static const float CW = 1280, CH = 960;                 // skin canvas
enum Layer { L_BODY, L_PRESSED, L_TRIG, L_TRIG_ON, L_STICK, L_STICK_ON, L_COUNT };
static const char* FILES[L_COUNT] = { "body", "pressed", "triggers", "triggers_pressed", "stick", "stick_pressed" };

static ID3D11Device* g_dev;
static ID3D11VertexShader* g_vs;
static ID3D11PixelShader* g_ps;
static ID3D11InputLayout* g_il;
static ID3D11Buffer* g_vb;
static ID3D11BlendState* g_blend;
static ID3D11SamplerState* g_samp;
static ID3D11RasterizerState* g_rast;
static ID3D11DepthStencilState* g_depth;
static ID3D11ShaderResourceView* g_tex[L_COUNT];
static ID3D11Texture2D* g_canvas;                       // the controller is composed here, then faded as one picture
static ID3D11RenderTargetView* g_canvas_rtv;
static ID3D11ShaderResourceView* g_canvas_srv;
static int g_cw, g_ch;
static bool g_failed;

static const char SHADER[] =
    "struct V{float4 p:SV_Position;float2 t:TEXCOORD0;float4 c:COLOR0;};"
    "V vs(float2 p:POSITION,float2 t:TEXCOORD0,float4 c:COLOR0){V o;o.p=float4(p,0,1);o.t=t;o.c=c;return o;}"
    "Texture2D x:register(t0);SamplerState s:register(s0);"
    "float4 ps(V i):SV_Target{return x.Sample(s,i.t)*i.c;}";

static void release_all()
{
    for (auto& t : g_tex) drop(t);
    drop(g_canvas_srv); drop(g_canvas_rtv); drop(g_canvas); g_cw = g_ch = 0;
    drop(g_vs); drop(g_ps); drop(g_il); drop(g_vb); drop(g_blend); drop(g_samp); drop(g_rast); drop(g_depth); drop(g_dev);
    g_loaded[0] = 0;
}

static bool fail(const char* what, HRESULT hr) { snprintf(g_status, sizeof g_status, "error: %s (0x%08lX)", what, (unsigned long)hr); g_failed = true; return false; }

// ------------------------------------------------------------------ resources

struct Vertex { float x, y, u, v, c[4]; };
static const int MAX_VERTS = 6 * 48;

static bool create_pipeline()
{
    HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!m) m = LoadLibraryW(L"d3dcompiler_43.dll");
    pD3DCompile compile = m ? (pD3DCompile)(void*)GetProcAddress(m, "D3DCompile") : 0;
    if (!compile) return fail("d3dcompiler_47.dll is missing", GetLastError());
    ID3DBlob *vs = 0, *ps = 0, *err = 0; HRESULT hr;
    if (FAILED(hr = compile(SHADER, sizeof SHADER - 1, 0, 0, 0, "vs", "vs_4_0", 0, 0, &vs, &err))) { drop(err); return fail("vertex shader", hr); }
    drop(err);
    if (FAILED(hr = compile(SHADER, sizeof SHADER - 1, 0, 0, 0, "ps", "ps_4_0", 0, 0, &ps, &err))) { drop(err); drop(vs); return fail("pixel shader", hr); }
    drop(err);
    static const D3D11_INPUT_ELEMENT_DESC IL[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    hr = g_dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), 0, &g_vs);
    if (SUCCEEDED(hr)) hr = g_dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), 0, &g_ps);
    if (SUCCEEDED(hr)) hr = g_dev->CreateInputLayout(IL, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &g_il);
    drop(vs); drop(ps);
    if (FAILED(hr)) return fail("shaders", hr);

    D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = MAX_VERTS * sizeof(Vertex); bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(hr = g_dev->CreateBuffer(&bd, 0, &g_vb))) return fail("vertex buffer", hr);
    D3D11_BLEND_DESC b = {}; auto& rt = b.RenderTarget[0]; rt.BlendEnable = TRUE;     // premultiplied alpha
    rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ONE; rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD; rt.RenderTargetWriteMask = 15;
    if (FAILED(hr = g_dev->CreateBlendState(&b, &g_blend))) return fail("blend state", hr);
    D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.MipLODBias = -0.5f; sd.MaxLOD = D3D11_FLOAT32_MAX;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_NEVER; sd.MaxAnisotropy = 1;
    if (FAILED(hr = g_dev->CreateSamplerState(&sd, &g_samp))) return fail("sampler", hr);
    D3D11_RASTERIZER_DESC rd = {}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    if (FAILED(hr = g_dev->CreateRasterizerState(&rd, &g_rast))) return fail("rasterizer", hr);
    D3D11_DEPTH_STENCIL_DESC dd = {}; dd.DepthFunc = D3D11_COMPARISON_ALWAYS; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(hr = g_dev->CreateDepthStencilState(&dd, &g_depth))) return fail("depth state", hr);
    return true;
}

static unsigned char* read_file(const wchar_t* path, DWORD* size)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD n = GetFileSize(f, 0), got = 0; unsigned char* d = n && n < (64u << 20) ? (unsigned char*)malloc(n) : 0;
    if (d && (!ReadFile(f, d, n, &got, 0) || got != n)) { free(d); d = 0; }
    CloseHandle(f); *size = n; return d;
}

static ID3D11ShaderResourceView* load_png(const wchar_t* path)
{
    DWORD size; unsigned char* file = read_file(path, &size);
    if (!file) return 0;
    int w, h, n; unsigned char* px = stbi_load_from_memory(file, size, &w, &h, &n, 4);
    free(file);
    if (!px) return 0;
    for (int i = 0; i < w * h; i++) { unsigned char* p = px + i * 4; for (int c = 0; c < 3; c++) p[c] = (p[c] * p[3] + 127) / 255; }
    // mip chain by hand: a clean box filter keeps thin symbols readable at small sizes
    D3D11_SUBRESOURCE_DATA sub[14]; int levels = 0; unsigned char* cur = px; int cw = w, ch = h;
    for (;;) {
        sub[levels] = { cur, (UINT)cw * 4, 0 }; levels++;
        if ((cw == 1 && ch == 1) || levels == 14) break;
        int nw = cw > 1 ? cw / 2 : 1, nh = ch > 1 ? ch / 2 : 1; unsigned char* nx = (unsigned char*)malloc(nw * nh * 4);
        for (int y = 0; y < nh; y++) for (int x = 0; x < nw; x++) for (int c = 0; c < 4; c++) {
            int x0 = x * 2, y0 = y * 2, x1 = x0 + 1 < cw ? x0 + 1 : x0, y1 = y0 + 1 < ch ? y0 + 1 : y0;
            nx[(y * nw + x) * 4 + c] = (cur[(y0 * cw + x0) * 4 + c] + cur[(y0 * cw + x1) * 4 + c] + cur[(y1 * cw + x0) * 4 + c] + cur[(y1 * cw + x1) * 4 + c] + 2) / 4;
        }
        cur = nx; cw = nw; ch = nh;
    }
    D3D11_TEXTURE2D_DESC td = {}; td.Width = w; td.Height = h; td.MipLevels = levels; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* t = 0; ID3D11ShaderResourceView* v = 0;
    if (SUCCEEDED(g_dev->CreateTexture2D(&td, sub, &t))) { g_dev->CreateShaderResourceView(t, 0, &v); t->Release(); }
    stbi_image_free(px); for (int i = 1; i < levels; i++) free((void*)sub[i].pSysMem);
    return v;
}

static bool load_skin()
{
    if (!strcmp(g_loaded, g_skin)) return g_tex[L_BODY] != 0;
    strcpy(g_loaded, g_skin);                              // tried once; a broken skin is not retried every frame
    wchar_t dir[MAX_PATH * 2], path[MAX_PATH * 3], name[128];
    DWORD n = GetModuleFileNameW(g_self, dir, MAX_PATH * 2);
    while (n && dir[n - 1] != L'\\') n--;
    dir[n] = 0; MultiByteToWideChar(CP_UTF8, 0, g_skin, -1, name, 128);
    ID3D11ShaderResourceView* fresh[L_COUNT] = {};
    for (int i = 0; i < L_COUNT; i++) {
        swprintf(path, MAX_PATH * 3, L"%lsskins\\%ls\\%hs.png", dir, name, FILES[i]);
        if (!(fresh[i] = load_png(path))) {
            for (auto& t : fresh) drop(t);
            snprintf(g_status, sizeof g_status, "skin \"%s\": %s.png could not be loaded", g_skin, FILES[i]);
            return g_tex[L_BODY] != 0;
        }
    }
    for (int i = 0; i < L_COUNT; i++) { drop(g_tex[i]); g_tex[i] = fresh[i]; }
    strcpy(g_status, "ok");
    return true;
}

static bool make_canvas(int w, int h)
{
    if (w == g_cw && h == g_ch && g_canvas) return true;
    drop(g_canvas_srv); drop(g_canvas_rtv); drop(g_canvas); g_cw = w; g_ch = h;
    D3D11_TEXTURE2D_DESC td = {}; td.Width = w; td.Height = h; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    HRESULT hr = g_dev->CreateTexture2D(&td, 0, &g_canvas);
    if (SUCCEEDED(hr)) hr = g_dev->CreateRenderTargetView(g_canvas, 0, &g_canvas_rtv);
    if (SUCCEEDED(hr)) hr = g_dev->CreateShaderResourceView(g_canvas, 0, &g_canvas_srv);
    return SUCCEEDED(hr) || fail("canvas", hr);
}

// ------------------------------------------------------------------ keeping the game's own state

struct Saved {
    ID3D11RenderTargetView* rtv[8]; ID3D11DepthStencilView* dsv; UINT nvp, nsc;
    D3D11_VIEWPORT vp[16]; D3D11_RECT sc[16];
    ID3D11BlendState* bs; float bf[4]; UINT mask; ID3D11DepthStencilState* ds; UINT ref; ID3D11RasterizerState* rs;
    ID3D11InputLayout* il; ID3D11Buffer* vb; UINT stride, off; D3D11_PRIMITIVE_TOPOLOGY topo;
    ID3D11VertexShader* vs; ID3D11PixelShader* ps; ID3D11GeometryShader* gs; ID3D11HullShader* hs; ID3D11DomainShader* dms;
    ID3D11ClassInstance *vi[256], *pi[256], *gi[256], *hi[256], *di[256]; UINT nv, np, ng, nh, nd;
    ID3D11ShaderResourceView* srv; ID3D11SamplerState* smp; ID3D11Predicate* pred; BOOL pv;
};
static Saved S;

static void save(ID3D11DeviceContext* c)
{
    memset(&S, 0, sizeof S);
    S.nvp = S.nsc = 16; S.nv = S.np = S.ng = S.nh = S.nd = 256;
    c->OMGetRenderTargets(8, S.rtv, &S.dsv); c->RSGetViewports(&S.nvp, S.vp); c->RSGetScissorRects(&S.nsc, S.sc);
    c->OMGetBlendState(&S.bs, S.bf, &S.mask); c->OMGetDepthStencilState(&S.ds, &S.ref); c->RSGetState(&S.rs);
    c->IAGetInputLayout(&S.il); c->IAGetVertexBuffers(0, 1, &S.vb, &S.stride, &S.off); c->IAGetPrimitiveTopology(&S.topo);
    c->VSGetShader(&S.vs, S.vi, &S.nv); c->PSGetShader(&S.ps, S.pi, &S.np); c->GSGetShader(&S.gs, S.gi, &S.ng);
    c->HSGetShader(&S.hs, S.hi, &S.nh); c->DSGetShader(&S.dms, S.di, &S.nd);
    c->PSGetShaderResources(0, 1, &S.srv); c->PSGetSamplers(0, 1, &S.smp); c->GetPredication(&S.pred, &S.pv);
}

static void restore(ID3D11DeviceContext* c)
{
    c->OMSetRenderTargets(8, S.rtv, S.dsv); c->RSSetViewports(S.nvp, S.vp); c->RSSetScissorRects(S.nsc, S.sc);
    c->OMSetBlendState(S.bs, S.bf, S.mask); c->OMSetDepthStencilState(S.ds, S.ref); c->RSSetState(S.rs);
    c->IASetInputLayout(S.il); c->IASetVertexBuffers(0, 1, &S.vb, &S.stride, &S.off); c->IASetPrimitiveTopology(S.topo);
    c->VSSetShader(S.vs, S.vi, S.nv); c->PSSetShader(S.ps, S.pi, S.np); c->GSSetShader(S.gs, S.gi, S.ng);
    c->HSSetShader(S.hs, S.hi, S.nh); c->DSSetShader(S.dms, S.di, S.nd);
    c->PSSetShaderResources(0, 1, &S.srv); c->PSSetSamplers(0, 1, &S.smp); c->SetPredication(S.pred, S.pv);
    for (auto& r : S.rtv) drop(r);
    for (UINT i = 0; i < S.nv; i++) drop(S.vi[i]);
    for (UINT i = 0; i < S.np; i++) drop(S.pi[i]);
    for (UINT i = 0; i < S.ng; i++) drop(S.gi[i]);
    for (UINT i = 0; i < S.nh; i++) drop(S.hi[i]);
    for (UINT i = 0; i < S.nd; i++) drop(S.di[i]);
    drop(S.dsv); drop(S.bs); drop(S.ds); drop(S.rs); drop(S.il); drop(S.vb); drop(S.vs); drop(S.ps); drop(S.gs); drop(S.hs); drop(S.dms);
    drop(S.srv); drop(S.smp); drop(S.pred);
}

// ------------------------------------------------------------------ drawing

static Vertex g_v[MAX_VERTS]; static int g_n;
struct Batch { ID3D11ShaderResourceView* t; int first, count; };
static Batch g_b[48]; static int g_nb;
struct P2 { float x, y; };

// four corners in canvas units, clockwise from top left, with their texture coordinates
static void quad(ID3D11ShaderResourceView* t, const P2 p[4], const P2 uv[4], float a)
{
    if (a <= .003f || g_n + 6 > MAX_VERTS || g_nb >= 48) return;
    static const int I[6] = { 0, 1, 2, 0, 2, 3 };
    g_b[g_nb++] = { t, g_n, 6 };
    for (int i : I) g_v[g_n++] = { p[i].x / CW * 2 - 1, 1 - p[i].y / CH * 2, uv[i].x, uv[i].y, { a, a, a, a } };
}

// a piece of a full canvas layer, moved down by dy
static void piece(int layer, const P2 c[4], float a, float dy = 0)
{
    P2 p[4], uv[4];
    for (int i = 0; i < 4; i++) { p[i] = { c[i].x, c[i].y + dy }; uv[i] = { c[i].x / CW, c[i].y / CH }; }
    quad(g_tex[layer], p, uv, a);
}
static void rect(int layer, float x0, float y0, float x1, float y1, float a, float dy = 0)
{
    P2 c[4] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } }; piece(layer, c, a, dy);
}

static float g_press[B_COUNT], g_l2, g_r2, g_lx, g_ly, g_rx, g_ry, g_vis, g_touch[2];

static float ease(float v, float to, float dt, float t) { return to + (v - to) * expf(-dt / t); }

static void stick(float cx, float cy, float x, float y, float press)
{
    // moved: turns white and leaves a gray one behind in its place. Clicked in: white and smaller
    float m = sqrtf(x * x + y * y);
    if (m < .06f) { x = y = m = 0; } else if (m > 1) { x /= m; y /= m; m = 1; }
    float moved = fminf(1, fmaxf(0, (m - .06f) / .14f)), lit = fmaxf(moved, press);
    float dx = m > 0 ? x / m : 0, dy = m > 0 ? y / m : 0, k = .08f * m, s = 100 * (1 - .16f * press);
    static const P2 C[4] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; static const P2 UV[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    P2 p[4];
    for (int i = 0; i < 4; i++) p[i] = { cx + C[i].x * 100, cy + C[i].y * 100 };
    quad(g_tex[L_STICK], p, UV, moved); quad(g_tex[L_STICK_ON], p, UV, .45f * moved);
    for (int i = 0; i < 4; i++) { float d = (C[i].x * dx + C[i].y * dy) * k; p[i] = { cx + x * 64 + (C[i].x - dx * d) * s, cy + y * 64 + (C[i].y - dy * d) * s }; }
    quad(g_tex[L_STICK], p, UV, 1); quad(g_tex[L_STICK_ON], p, UV, lit);
}

static void trigger(float x0, float x1, float press)
{
    // on or off, like any other button
    float dy = 26 * press;
    rect(L_TRIG, x0, 0, x1, 185, 1, dy); rect(L_TRIG_ON, x0, 0, x1, 185, press, dy);
}

static void build(const Pad& pad, float dt)
{
    g_n = g_nb = 0;
    for (int i = 0; i < B_COUNT; i++) { bool on = pad.buttons >> i & 1; g_press[i] = on ? 1 : ease(g_press[i], 0, dt, .045f); }
    g_l2 = pad.l2 > .12f ? 1 : ease(g_l2, 0, dt, .045f); g_r2 = pad.r2 > .12f ? 1 : ease(g_r2, 0, dt, .045f);
    g_lx = ease(g_lx, pad.lx, dt, .015f); g_ly = ease(g_ly, pad.ly, dt, .015f);
    g_rx = ease(g_rx, pad.rx, dt, .015f); g_ry = ease(g_ry, pad.ry, dt, .015f);
    const float* b = g_press;

    trigger(150, 335, g_l2); trigger(945, 1130, g_r2);
    rect(L_BODY, 0, 0, CW, CH, 1);
    rect(L_PRESSED, 150, 105, 335, 178, b[B_L1]); rect(L_PRESSED, 945, 105, 1132, 178, b[B_R1]);
    rect(L_PRESSED, 380, 100, 900, 410, b[B_TOUCHPAD]);
    rect(L_PRESSED, 316, 176, 366, 254, b[B_CREATE]); rect(L_PRESSED, 914, 176, 964, 254, b[B_OPTIONS]);
    rect(L_PRESSED, 586, 474, 694, 566, b[B_PS]);
    static const struct { int b; float x, y; } FACE[] = { { B_TRIANGLE, 1042, 262 }, { B_SQUARE, 949, 356 }, { B_CIRCLE, 1135, 356 }, { B_CROSS, 1042, 449 } };
    for (auto& f : FACE) rect(L_PRESSED, f.x - 45, f.y - 45, f.x + 45, f.y + 45, b[f.b]);
    // each direction is an arm plus a wedge that ends in the middle of the d-pad, so neighbours never overlap
    static const struct { int b; float dx, dy; } DIR[] = { { B_UP, 0, -1 }, { B_RIGHT, 1, 0 }, { B_DOWN, 0, 1 }, { B_LEFT, -1, 0 } };
    for (auto& d : DIR) {
        auto at = [&](float along, float side) { return P2{ 241 + d.dx * along - d.dy * side, 356 + d.dy * along + d.dx * side }; };
        const P2 arm[4] = { at(118, -46), at(118, 46), at(46, 46), at(46, -46) }, tip[4] = { at(46, -46), at(46, 46), at(0, 0), at(0, 0) };
        piece(L_PRESSED, arm, b[d.b]); piece(L_PRESSED, tip, b[d.b]);
    }
    for (int i = 0; i < 2; i++) {
        g_touch[i] = ease(g_touch[i], pad.touch[i].on ? 1 : 0, dt, .04f);
        if (!pad.touch[i].on) continue;
        float y = 150 + pad.touch[i].y * 215, side = 415 + (y - 150) * .16f, w = CW - 2 * side;
        float x = side + pad.touch[i].x * w, r = 30; P2 p[4] = { { x - r, y - r }, { x + r, y - r }, { x + r, y + r }, { x - r, y + r } };
        static const P2 UV[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } }; quad(g_tex[L_STICK_ON], p, UV, g_touch[i]);
    }
    stick(435, 531, g_lx, g_ly, b[B_L3]); stick(844, 531, g_rx, g_ry, b[B_R3]);
}

static bool upload(ID3D11DeviceContext* c)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(c->Map(g_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, g_v, g_n * sizeof(Vertex)); c->Unmap(g_vb, 0); return true;
}

static float seconds()
{
    static LARGE_INTEGER f, last; LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); last = now; }
    float dt = (float)(now.QuadPart - last.QuadPart) / f.QuadPart; last = now; return dt > .1f ? .1f : dt;
}

// the address comes from sider.log: make sure it still is the object seen the first time
static bool alive(void* sc)
{
    static void *known, *table; void* vt = 0; SIZE_T n = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), sc, &vt, sizeof vt, &n) || n != sizeof vt) return false;
    if (sc != known) { void* fn; if (!ReadProcessMemory(GetCurrentProcess(), vt, &fn, sizeof fn, &n)) return false; known = sc; table = vt; }
    return vt == table;
}

// ------------------------------------------------------------------ exports

API unsigned co_abi() { return 2; }
API const char* co_status() { return g_status; }
API void co_set(int id, float v) { if (id >= 0 && id < S_COUNT) { g_set[id] = v; if (id == S_KEY) pad_watch_key((int)v); } }
API void co_skin(const char* name) { if (name && strlen(name) < sizeof g_skin && !strpbrk(name, "/\\:")) strcpy(g_skin, name); }
API double co_ms() { return (double)GetTickCount64(); }
API unsigned co_key_presses() { return pad_key_presses(); }
API const char* co_controller()
{
    static const char* N[] = { "none", "DualSense", "DualShock 4", "XInput" }; pad_start(); return N[pad_read(0)];
}

// Extra match flags from Sider's scoreboard structure (match.stats().ptr). Bits: 1 = read ok, 2 = paused; bits 8-15 = match stage.
API unsigned co_match(void* sci)
{
    unsigned char a[0x40], b[0xA0]; void* sci2; SIZE_T n; HANDLE me = GetCurrentProcess();
    if (!sci || !ReadProcessMemory(me, sci, a, sizeof a, &n) || n != sizeof a) return 0;
    unsigned out = 1 | (a[0x20] ? 2 : 0);
    memcpy(&sci2, a + 0x38, 8);
    if (sci2 && ReadProcessMemory(me, sci2, b, sizeof b, &n) && n == sizeof b) { if (b[0x9D] == 1) out |= 2; out |= (unsigned)b[0x88] << 8; }
    return out;
}

// Call once per frame. Returns 1 while something is drawn, 0 when hidden, -1 on error (see co_status).
API int co_frame(void* swapchain, int visible)
{
    pad_start();
    float dt = seconds();
    g_vis = visible ? fminf(1, g_vis + dt / .18f) : fmaxf(0, g_vis - dt / .18f);
    Pad pad; pad_read(&pad);
    if (g_failed) return -1;
    if (g_vis <= 0) return 0;
    if (!swapchain || !alive(swapchain)) { strcpy(g_status, "waiting for the game window"); return -1; }

    IDXGISwapChain* sc = (IDXGISwapChain*)swapchain; ID3D11Device* dev = 0;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&dev))) return fail("this game version does not use Direct3D 11", 0) - 1;
    if (dev != g_dev) { release_all(); g_dev = dev; if (!create_pipeline()) return -1; } else dev->Release();
    if (!load_skin()) return -1;

    ID3D11Texture2D* bb = 0; HRESULT hr = sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (FAILED(hr)) return -1;
    D3D11_TEXTURE2D_DESC bd; bb->GetDesc(&bd);
    ID3D11RenderTargetView* rtv = 0; hr = g_dev->CreateRenderTargetView(bb, 0, &rtv); bb->Release();
    if (FAILED(hr)) return fail("back buffer", hr) - 1;

    float H = (float)bd.Height, W = (float)bd.Width;
    int w = (int)(H * .30f * g_set[S_SIZE] / 100 + .5f); if (w < 80) w = 80;
    int h = (int)(w * CH / CW + .5f);
    if (!make_canvas(w, h)) { rtv->Release(); return -1; }
    build(pad, dt);

    ID3D11DeviceContext* c = 0; g_dev->GetImmediateContext(&c);
    save(c);
    if (upload(c)) {
        UINT stride = sizeof(Vertex), off = 0; static const float ZERO[4] = {};
        c->OMSetRenderTargets(1, &g_canvas_rtv, 0); c->ClearRenderTargetView(g_canvas_rtv, ZERO);
        D3D11_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0, 1 }; c->RSSetViewports(1, &vp);
        c->SetPredication(0, FALSE); c->OMSetBlendState(g_blend, ZERO, ~0u); c->OMSetDepthStencilState(g_depth, 0); c->RSSetState(g_rast);
        c->IASetInputLayout(g_il); c->IASetVertexBuffers(0, 1, &g_vb, &stride, &off); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->VSSetShader(g_vs, 0, 0); c->PSSetShader(g_ps, 0, 0); c->GSSetShader(0, 0, 0); c->HSSetShader(0, 0, 0); c->DSSetShader(0, 0, 0);
        c->PSSetSamplers(0, 1, &g_samp);
        for (int i = 0; i < g_nb; i++) { c->PSSetShaderResources(0, 1, &g_b[i].t); c->Draw(g_b[i].count, g_b[i].first); }

        // the finished controller goes on the screen pixel for pixel
        int corner = (int)g_set[S_CORNER]; float mx = floorf(H * g_set[S_MARGIN_X] / 100), my = floorf(H * g_set[S_MARGIN_Y] / 100);
        // 0 = EA FC: same spot as in that game, measured from its center so it does not move with the size.
        // Controllers bigger than the one in EA FC keep its margins and grow inwards.
        if (corner <= 0) { corner = 1; mx = floorf(fmaxf(H * .072f, H * .159f - w / 2.f)); my = floorf(fmaxf(H * .183f, H * .235f - h / 2.f)); }
        float x = corner % 3 == 0 ? mx : corner % 3 == 1 ? W - w - mx : floorf((W - w) / 2), y = corner < 3 ? my : H - h - my;
        x = fmaxf(0, fminf(x, W - w)); y = fmaxf(0, fminf(y, H - h));
        g_n = g_nb = 0; static const P2 P[4] = { { 0, 0 }, { CW, 0 }, { CW, CH }, { 0, CH } }, UV[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        quad(g_canvas_srv, P, UV, g_vis * g_vis * (3 - 2 * g_vis) * g_set[S_OPACITY] / 100);
        c->OMSetRenderTargets(1, &rtv, 0); vp.TopLeftX = x; vp.TopLeftY = y; c->RSSetViewports(1, &vp);
        if (g_n && upload(c)) { c->PSSetShaderResources(0, 1, &g_canvas_srv); c->Draw(6, 0); }
        ID3D11ShaderResourceView* none = 0; c->PSSetShaderResources(0, 1, &none);
    }
    restore(c); c->Release(); rtv->Release();
    return 1;
}

#ifdef CO_TEST
Pad g_test_pad;
API void co_test_pad(const Pad* p) { g_test_pad = *p; }
#endif

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID)
{
    if (why == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        // stay loaded when Sider reloads its modules: the controller thread keeps running
        HMODULE m; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)h, &m);
    }
    return TRUE;
}
