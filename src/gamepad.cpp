// Controller Overlay - created by Vznum
#include "gamepad.h"
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
#include <math.h>
#include <string.h>

static const uint16_t SONY = 0x054C;
static bool is_dualsense(uint16_t p) { return p == 0x0CE6 || p == 0x0DF2; }
static bool is_ds4(uint16_t p) { return p == 0x05C4 || p == 0x09CC || p == 0x0BA0; }

// ------------------------------------------------------------------ decoding

static float axis(uint8_t v) { float f = ((int)v - 128) / 127.0f; return f < -1 ? -1 : f; }

static uint32_t sony_buttons(uint8_t a, uint8_t b, uint8_t c)
{
    static const uint8_t HAT[8] = { 1, 1 | 8, 8, 8 | 2, 2, 2 | 4, 4, 4 | 1 };   // up 1, down 2, left 4, right 8
    uint32_t o = 0;
    uint8_t h = (a & 15) < 8 ? HAT[a & 15] : 0;
    if (h & 1) o |= 1u << B_UP;
    if (h & 2) o |= 1u << B_DOWN;
    if (h & 4) o |= 1u << B_LEFT;
    if (h & 8) o |= 1u << B_RIGHT;
    if (a & 0x10) o |= 1u << B_SQUARE;
    if (a & 0x20) o |= 1u << B_CROSS;
    if (a & 0x40) o |= 1u << B_CIRCLE;
    if (a & 0x80) o |= 1u << B_TRIANGLE;
    if (b & 0x01) o |= 1u << B_L1;
    if (b & 0x02) o |= 1u << B_R1;
    if (b & 0x10) o |= 1u << B_CREATE;
    if (b & 0x20) o |= 1u << B_OPTIONS;
    if (b & 0x40) o |= 1u << B_L3;
    if (b & 0x80) o |= 1u << B_R3;
    if (c & 0x01) o |= 1u << B_PS;
    if (c & 0x02) o |= 1u << B_TOUCHPAD;
    return o;
}

static void touch(const uint8_t* t, float height, Pad* p)
{
    for (int i = 0; i < 2; i++, t += 4) {
        p->touch[i].on = !(t[0] & 0x80);
        p->touch[i].x = (t[1] | ((t[2] & 15) << 8)) / 1919.0f;
        p->touch[i].y = ((t[2] >> 4) | (t[3] << 4)) / height;
        if (p->touch[i].x > 1) p->touch[i].x = 1;
        if (p->touch[i].y > 1) p->touch[i].y = 1;
    }
}

bool pad_decode(uint16_t pid, const uint8_t* r, unsigned len, Pad* p)
{
    memset(p, 0, sizeof *p);
    if (len < 10) return false;
    // offsets of: sticks, L2, first button byte, touch data
    int st, tr, bt, tp = 0; float th = 942;
    if (is_dualsense(pid)) {
        th = 1079;
        if (r[0] == 0x31 && len >= 42) { st = 2; tr = 6; bt = 9; tp = 34; }              // Bluetooth, full
        else if (r[0] == 0x01 && len == 64) { st = 1; tr = 5; bt = 8; tp = 33; }         // USB
        else if (r[0] == 0x01) { st = 1; bt = 5; tr = 8; }                               // Bluetooth, basic
        else return false;
    } else if (is_ds4(pid)) {
        if (r[0] == 0x11 && len >= 45) { st = 3; bt = 7; tr = 10; tp = 37; }             // Bluetooth, full
        else if (r[0] == 0x01) { st = 1; bt = 5; tr = 8; if (len == 64) tp = 35; }       // USB or Bluetooth basic
        else return false;
    } else return false;
    p->lx = axis(r[st]); p->ly = axis(r[st + 1]); p->rx = axis(r[st + 2]); p->ry = axis(r[st + 3]);
    p->l2 = r[tr] / 255.0f; p->r2 = r[tr + 1] / 255.0f;
    p->buttons = sony_buttons(r[bt], r[bt + 1], r[bt + 2]);
    if (tp) touch(r + tp, th, p);
    return true;
}

// ------------------------------------------------------------------ shared state

static CRITICAL_SECTION g_cs;
static Pad g_pad;
static uint32_t g_tapped;
static PadSource g_src = SRC_NONE;
static volatile LONG g_key, g_key_count, g_started;

struct Track { Pad pad; ULONGLONG last_use; bool live; };

// Did the player really do something (stick noise and resting fingers do not count)?
static bool used(const Pad& a, const Pad& b)
{
    return a.buttons != b.buttons || fabsf(a.lx - b.lx) > .12f || fabsf(a.ly - b.ly) > .12f || fabsf(a.rx - b.rx) > .12f
        || fabsf(a.ry - b.ry) > .12f || fabsf(a.l2 - b.l2) > .1f || fabsf(a.r2 - b.r2) > .1f;
}

struct Device {
    HANDLE file; OVERLAPPED ov; bool pending; uint16_t pid; unsigned report; uint8_t buf[1024];
    wchar_t path[300]; Track t; Pad ref;
};
static Device g_dev[4];
static Track g_x[4];
static Pad g_xref[4];

static void publish()
{
    // the controller used last wins; a Sony pad beats the virtual Xbox pad that DS4Windows or Steam makes of it
    Track* best = 0; PadSource src = SRC_NONE; ULONGLONG when = 0;
    for (Device& d : g_dev)
        if (d.file && d.t.live && (!best || d.t.last_use > when)) {
            best = &d.t; when = d.t.last_use; src = is_dualsense(d.pid) ? SRC_DUALSENSE : SRC_DUALSHOCK4;
        }
    for (Track& t : g_x)
        if (t.live && (!best || t.last_use > when + 1000)) { best = &t; when = t.last_use; src = SRC_XINPUT; }
    EnterCriticalSection(&g_cs);
    if (best) { g_pad = best->pad; g_tapped |= best->pad.buttons; } else { memset(&g_pad, 0, sizeof g_pad); g_tapped = 0; }
    g_src = src;
    LeaveCriticalSection(&g_cs);
}

static void feed(Track* t, Pad* ref, const Pad& now)
{
    if (!t->live || used(now, *ref)) { t->last_use = t->live ? GetTickCount64() : t->last_use; *ref = now; }
    t->pad = now; t->live = true;
}

// ------------------------------------------------------------------ HID

static void drop(Device* d)
{
    if (!d->file) return;
    if (d->pending) { DWORD n; CancelIo(d->file); GetOverlappedResult(d->file, &d->ov, &n, TRUE); }
    CloseHandle(d->file); CloseHandle(d->ov.hEvent);
    memset(d, 0, sizeof *d);
}

static void arm(Device* d)
{
    while (d->file && !d->pending) {
        ResetEvent(d->ov.hEvent);
        if (ReadFile(d->file, d->buf, d->report, 0, &d->ov) || GetLastError() == ERROR_IO_PENDING) d->pending = true;
        else drop(d);
    }
}

static void scan_hid()
{
    GUID guid; HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, 0, 0, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA di = { sizeof di };
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, 0, &guid, i, &di); i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; uint8_t raw[1024]; } u;
        u.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &di, &u.d, sizeof u, 0, 0)) continue;
        wchar_t* path = u.d.DevicePath;
        if (wcslen(path) >= 300) continue;
        bool known = false; Device* slot = 0;
        for (Device& d : g_dev) { if (d.file && !wcscmp(d.path, path)) known = true; if (!d.file && !slot) slot = &d; }
        if (known || !slot) continue;
        // attributes are read without asking for access, so other devices are left alone
        HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES at = { sizeof at }; HIDP_CAPS caps = {}; PHIDP_PREPARSED_DATA pp = 0;
        bool ok = HidD_GetAttributes(h, &at) && at.VendorID == SONY && (is_dualsense(at.ProductID) || is_ds4(at.ProductID));
        if (ok && (ok = HidD_GetPreparsedData(h, &pp))) { HidP_GetCaps(pp, &caps); HidD_FreePreparsedData(pp); }
        CloseHandle(h);
        if (!ok || caps.UsagePage != 1 || caps.Usage != 5 || caps.InputReportByteLength > sizeof slot->buf) continue;
        h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, 0);
        if (h == INVALID_HANDLE_VALUE) continue;
        memset(slot, 0, sizeof *slot);
        slot->file = h; slot->pid = at.ProductID; slot->report = caps.InputReportByteLength;
        slot->ov.hEvent = CreateEventW(0, TRUE, FALSE, 0);
        wcscpy(slot->path, path);
        arm(slot);
    }
    SetupDiDestroyDeviceInfoList(set);
}

// ------------------------------------------------------------------ XInput

struct XState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
typedef DWORD(WINAPI* XGet)(DWORD, XState*);
static XGet g_xget;

static void load_xinput()
{
    // the system copy, never the xinput1_3.dll some patches put next to the game
    wchar_t p[MAX_PATH + 32]; UINT n = GetSystemDirectoryW(p, MAX_PATH);
    static const wchar_t* NAMES[] = { L"\\xinput1_4.dll", L"\\xinput9_1_0.dll" };
    for (const wchar_t* name : NAMES) {
        wcscpy(p + n, name);
        HMODULE m = LoadLibraryW(p);
        if (m && (g_xget = (XGet)(void*)GetProcAddress(m, "XInputGetState"))) return;
    }
}

static void poll_x(int i)
{
    XState s;
    if (g_xget(i, &s) != 0) { memset(&g_x[i], 0, sizeof g_x[i]); return; }
    static const struct { WORD x; uint8_t b; } MAP[] = {
        { 0x0001, B_UP }, { 0x0002, B_DOWN }, { 0x0004, B_LEFT }, { 0x0008, B_RIGHT }, { 0x0010, B_OPTIONS }, { 0x0020, B_CREATE },
        { 0x0040, B_L3 }, { 0x0080, B_R3 }, { 0x0100, B_L1 }, { 0x0200, B_R1 }, { 0x1000, B_CROSS }, { 0x2000, B_CIRCLE },
        { 0x4000, B_SQUARE }, { 0x8000, B_TRIANGLE } };
    Pad p = {};
    for (auto& m : MAP) if (s.buttons & m.x) p.buttons |= 1u << m.b;
    p.lx = s.lx / 32768.0f; p.ly = -s.ly / 32768.0f; p.rx = s.rx / 32768.0f; p.ry = -s.ry / 32768.0f;
    p.l2 = s.lt / 255.0f; p.r2 = s.rt / 255.0f;
    feed(&g_x[i], &g_xref[i], p);
}

// ------------------------------------------------------------------ thread

static void poll_key()
{
    static int last_key; static bool was;
    int key = g_key;
    if (key != last_key) { last_key = key; was = true; }       // a key held while it is being changed does not count
    if (!key) return;
    bool down = (GetAsyncKeyState(key) & 0x8000) != 0;
    if (down && !was) {
        DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == GetCurrentProcessId()) InterlockedIncrement(&g_key_count);
    }
    was = down;
}

static DWORD WINAPI worker(void*)
{
    load_xinput();
    ULONGLONG next_scan = 0;
    for (;;) {
        ULONGLONG now = GetTickCount64();
        bool scan = now >= next_scan;
        if (scan) { next_scan = now + 2000; scan_hid(); }       // also finds controllers plugged in later
        if (g_xget) for (int i = 0; i < 4; i++) if (scan || g_x[i].live) poll_x(i);
        HANDLE ev[4]; Device* own[4]; DWORD n = 0;
        for (Device& d : g_dev) if (d.file && d.pending) { ev[n] = d.ov.hEvent; own[n++] = &d; }
        if (!n) Sleep(6);
        else if (WaitForMultipleObjects(n, ev, FALSE, 6) != WAIT_TIMEOUT)
            for (DWORD i = 0; i < n; i++) {
                Device* d = own[i]; DWORD got = 0;
                if (WaitForSingleObject(ev[i], 0) != WAIT_OBJECT_0) continue;
                d->pending = false;
                if (!GetOverlappedResult(d->file, &d->ov, &got, FALSE)) { drop(d); continue; }
                Pad p;
                if (pad_decode(d->pid, d->buf, got, &p)) feed(&d->t, &d->ref, p);
                arm(d);
            }
        publish();
        poll_key();
    }
    return 0;
}

void pad_start()
{
    if (InterlockedExchange(&g_started, 1)) return;
    InitializeCriticalSection(&g_cs);
    HANDLE h = CreateThread(0, 0, worker, 0, 0, 0);
    if (h) CloseHandle(h);
}

PadSource pad_read(Pad* out)
{
#ifdef CO_TEST
    extern Pad g_test_pad; if (out) *out = g_test_pad; return SRC_DUALSENSE;
#endif
    EnterCriticalSection(&g_cs);
    if (out) { *out = g_pad; out->buttons |= g_tapped; g_tapped = 0; }
    PadSource s = g_src;
    LeaveCriticalSection(&g_cs);
    return s;
}

void pad_watch_key(int vkey) { InterlockedExchange(&g_key, vkey); }
unsigned pad_key_presses() { return (unsigned)InterlockedExchange(&g_key_count, 0); }
