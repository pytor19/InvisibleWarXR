// Invisible War VR: a stand-in d3d8.dll that passes the game's drawing on to Direct3D 9 (d3d8to9)
// and patches a few device functions so the scene is drawn once per eye.
//
// Every game vertex shader computes clip position as (dot(v,c1), dot(v,c2), dot(v,c3), dot(v,c4)).
// The per-eye image is x' = x + e*(w - C), so only c1 changes: c1' = c1 + e*c4, c1'.w -= e*C.
//
// Settings are in iwstereo.ini beside the DLL. F10 toggles stereo, F11/F12 change separation.
// Creating a file named "iwstereo.shot" beside the DLL saves the next frame as iwstereo-<n>.bmp.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <share.h>
#include <stdarg.h>
#include <string.h>
#include "diag.h"
#include "camera.h"

struct Viewport { DWORD X, Y, W, H; float MinZ, MaxZ; };
struct PresentParams { UINT W, H; DWORD Fmt; UINT Count; DWORD MS; DWORD Swap; HWND Wnd; BOOL Windowed; BOOL AutoDS; DWORD DSFmt; DWORD Flags; UINT Hz; UINT Interval; };
struct SurfaceDesc { DWORD Format, Type, Usage, Pool; UINT Size; DWORD MS; UINT W, H; };
struct LockedRect { INT Pitch; void* Bits; };

// Slot numbers in the Direct3D 8 interfaces.
enum { D3D_CreateDevice = 15 };
enum { DEV_Release = 2, DEV_TestCoop = 3, DEV_Reset = 14, DEV_Present = 15, DEV_GetBackBuffer = 16, DEV_CreateImageSurface = 27, DEV_CopyRects = 28,
       DEV_SetRenderTarget = 31, DEV_GetRenderTarget = 32, DEV_SetTransform = 37, DEV_SetViewport = 40, DEV_GetViewport = 41,
       DEV_ApplyStateBlock = 54, DEV_DrawPrimitive = 70, DEV_DrawIndexedPrimitive = 71, DEV_DrawPrimitiveUP = 72,
       DEV_DrawIndexedPrimitiveUP = 73, DEV_SetVertexShader = 76, DEV_SetVertexShaderConstant = 79 };
enum { SURF_GetDesc = 8, SURF_LockRect = 9, SURF_UnlockRect = 10 };

#define SC __stdcall
typedef void* P;
typedef HRESULT (SC *CreateDevice_t)(P, UINT, DWORD, HWND, DWORD, PresentParams*, P*);
typedef HRESULT (SC *Reset_t)(P, PresentParams*);
typedef HRESULT (SC *Present_t)(P, const RECT*, const RECT*, HWND, const void*);
typedef HRESULT (SC *GetBackBuffer_t)(P, UINT, DWORD, P*);
typedef HRESULT (SC *CreateImageSurface_t)(P, UINT, UINT, DWORD, P*);
typedef HRESULT (SC *CopyRects_t)(P, P, const RECT*, UINT, P, const POINT*);
typedef HRESULT (SC *SetRenderTarget_t)(P, P, P);
typedef HRESULT (SC *GetRenderTarget_t)(P, P*);
typedef HRESULT (SC *SetTransform_t)(P, DWORD, const float*);
typedef HRESULT (SC *SetViewport_t)(P, const Viewport*);
typedef HRESULT (SC *GetViewport_t)(P, Viewport*);
typedef HRESULT (SC *ApplyStateBlock_t)(P, DWORD);
typedef HRESULT (SC *DrawPrimitive_t)(P, DWORD, UINT, UINT);
typedef HRESULT (SC *DrawIndexedPrimitive_t)(P, DWORD, UINT, UINT, UINT, UINT);
typedef HRESULT (SC *DrawPrimitiveUP_t)(P, DWORD, UINT, const void*, UINT);
typedef HRESULT (SC *DrawIndexedPrimitiveUP_t)(P, DWORD, UINT, UINT, UINT, const void*, DWORD, const void*, UINT);
typedef HRESULT (SC *SetVertexShader_t)(P, DWORD);
typedef HRESULT (SC *SetVSConst_t)(P, DWORD, const void*, DWORD);
typedef ULONG (SC *Release_t)(P);
typedef HRESULT (SC *GetDesc_t)(P, SurfaceDesc*);
typedef HRESULT (SC *LockRect_t)(P, LockedRect*, const RECT*, DWORD);
typedef HRESULT (SC *UnlockRect_t)(P);

typedef HRESULT (SC *TestCoop_t)(P);
static P* vt(P o) { return *(P**)o; }
static ULONG rel(P o) { return o ? ((Release_t)vt(o)[2])(o) : 0; }

static HMODULE g_real;
static char g_dir[MAX_PATH];
static FILE* g_log;
static CreateDevice_t oCreateDevice; static TestCoop_t oTestCoop;
static Reset_t oReset; static Present_t oPresent; static SetRenderTarget_t oSetRT; static SetTransform_t oSetTransform;
static SetViewport_t oSetViewport; static GetViewport_t oGetViewport; static ApplyStateBlock_t oApplySB; static DrawPrimitive_t oDP; static DrawIndexedPrimitive_t oDIP;
static DrawPrimitiveUP_t oDPUP; static DrawIndexedPrimitiveUP_t oDIPUP; static SetVertexShader_t oSetVS; static SetVSConst_t oSetConst;

static bool g_stereo = true;
static float g_sep = 0.03f;     // image shift at infinity, as a fraction of half the eye image width
static float g_conv = 100.0f;   // distance in game units that appears at screen depth
static int g_forceWindowed = 0;

static float g_c[5][4];         // shadow of c0..c4
static bool g_poseLog;
static float g_proj[16];
static Viewport g_vp;
static DWORD g_vs;
static bool g_translate = true;  // Direct3D 8 calls go through the built-in translator to Direct3D 9
static bool isShader() { return g_translate ? g_vs >> 31 != 0 : (g_vs & 1) != 0; }   // the translator marks shader numbers in the top bit
static bool g_main = true;      // is the back buffer the current target?
static UINT g_bbW, g_bbH;        // real back buffer size; in the headset it is larger than the game thinks
static UINT g_gameW, g_gameH;    // the size the game asked for
static bool g_ownFov;            // the current projection is an object's own (held item, HUD part), not the main camera's
static float g_hudWidth = 2.4f, g_hudDist = 2.0f, g_renderScale = 1;   // flat 2D drawing in the headset: a screen this wide, this far away (metres)
static unsigned g_shot;
static struct { unsigned shader3d, shaderFlat, fixed3d, fixedFlat, rhw, offscreen, stateBlocks, rtChanges; } g_n;

static void logf(const char* f, ...) {
    if (!g_log) return;
    static DWORD t0 = GetTickCount(); fprintf(g_log, "[%6.2f] ", (GetTickCount() - t0) / 1000.0);
    va_list a; va_start(a, f); vfprintf(g_log, f, a); va_end(a); fputc('\n', g_log); fflush(g_log);
}

#include "d3d8to9/d3dx9.hpp"
#include "pcvr/xr.h"
#include "head.h"
#include "panel.h"
#include "pointer.h"
#include "focus.h"
#include "hands.h"
static unsigned g_prims;   // triangles in the current drawing call
#include "arms.h"

static IDirect3DDevice9* dev9(P dev) { return g_translate ? ((Direct3DDevice8*)dev)->GetProxyInterface() : 0; }

// Horizontal field of view to give the game so that nothing either eye can see is culled (vertical = fov / aspect).
static float headsetFov(float fov) {
    if (!g_xrReady || !g_gameH) return fov;
    float aspect = (float)g_gameW / g_gameH, v = 2 * atanf(1.05f * max(g_needTanY, g_needTanX / aspect));
    if (v > 2.6f) v = 2.6f;
    return v * aspect;
}

// The game's viewport, scaled up to the real back buffer when it is larger. Clears and unhandled drawing use it.
static HRESULT setGameViewport(P dev) {
    Viewport v = g_vp;
    if (g_xrReady && g_main) { v.X = v.X * g_bbW / g_gameW; v.W = v.W * g_bbW / g_gameW; v.Y = v.Y * g_bbH / g_gameH; v.H = v.H * g_bbH / g_gameH; }
    return oSetViewport(dev, &v);
}

static bool g_scenePicture;     // drawing into the game's separate scene picture instead of the screen
static Viewport g_vpAsked; static unsigned g_reduced, g_copies;   // the counts are for testing
// The game sometimes draws the scene at 80% size into a corner of that picture and stretches it afterwards, to save time.
// In the headset the scene always gets the full size.
static void takeViewport(const Viewport& v) {
    g_vpAsked = g_vp = v;
    if (g_xrReady && g_scenePicture && !v.X && !v.Y && v.W >= g_gameW / 4 && (v.W != g_gameW || v.H != g_gameH)) { g_vp.W = g_gameW; g_vp.H = g_gameH; g_reduced++; }
}
static void refreshTarget(P dev) {
    g_main = true; g_scenePicture = false;
    P rt = 0, bb = 0;
    ((GetRenderTarget_t)vt(dev)[DEV_GetRenderTarget])(dev, &rt);
    ((GetBackBuffer_t)vt(dev)[DEV_GetBackBuffer])(dev, 0, 0, &bb);
    if (rt && bb) g_main = rt == bb;
    // For some views the game draws the whole scene into a separate picture as large as the screen, then copies it over.
    // In the headset that picture gets both eyes too, exactly like the screen.
    if (rt && !g_main && g_xrReady) { SurfaceDesc d; if (SUCCEEDED(((GetDesc_t)vt(rt)[SURF_GetDesc])(rt, &d)) && d.W == g_bbW && d.H == g_bbH) g_main = g_scenePicture = true; }
    if (rt) { SurfaceDesc d; if (SUCCEEDED(((GetDesc_t)vt(rt)[SURF_GetDesc])(rt, &d))) { Viewport v = { 0, 0, d.W, d.H, 0, 1 }; g_vp = v; if (g_main) { g_bbW = d.W; g_bbH = d.H; if (g_xrReady) { g_vp.W = g_gameW; g_vp.H = g_gameH; } } } g_vpAsked = g_vp; }
    rel(rt); rel(bb);
}

// Headset: rewrites the x and y rows of the projection for one eye. row arrays: x, y and w rows of clip space.
static void eyeRows(int eye, bool world, const float* x, const float* y, const float* w, float* ox, float* oy) {
    const EyeView& e = g_eye[eye]; float dx = e.r - e.l, dy = e.t - e.b, ax, bx, ay, by, tx = 0, ty = 0;
    if (world) {   // the game's symmetric view -> this lens, from this eye's position
        ax = 2 / (dx * (g_proj[0] ? g_proj[0] : 1)); bx = -(e.r + e.l) / dx;
        ay = 2 / (dy * (g_proj[5] ? g_proj[5] : 1)); by = -(e.t + e.b) / dy;
        if (!g_skyPass) { tx = -2 * e.off[0] * g_unitsPerMeter / dx; ty = -2 * e.off[1] * g_unitsPerMeter / dy; }
    } else {       // flat drawing -> a screen floating in front of the head
        float hw = 1 / g_menuProj[0], hh = 1 / g_menuProj[1]; if (!g_cameraUsed) { hw = g_hudWidth / 2 / g_hudDist; hh = hw * g_gameH / g_gameW; }
        float cx = 2 * (g_vp.X + g_vp.W * 0.5f) / g_gameW - 1, cy = 1 - 2 * (g_vp.Y + g_vp.H * 0.5f) / g_gameH;
        ax = 2 * hw / dx * g_vp.W / g_gameW; bx = (2 * hw * cx - 2 * e.off[0] / g_hudDist - e.r - e.l) / dx;
        ay = 2 * hh / dy * g_vp.H / g_gameH; by = (2 * hh * cy - 2 * e.off[1] / g_hudDist - e.t - e.b) / dy;
    }
    for (int i = 0; i < 4; i++) { ox[i] = ax * x[i] + bx * w[i]; oy[i] = ay * y[i] + by * w[i]; }
    ox[3] += tx; oy[3] += ty;
}

// The same for parts of an open menu, which stands still in the room. These need all four rows, because the depth direction changes too.
static void menuRows(int eye, bool persp, const float* x, const float* y, const float* z, const float* w, float o[4][4]) {
    float unit = g_unitsPerMeter / g_menuDepth, m[3][4];
    if (persp) for (int i = 0; i < 4; i++) { m[0][i] = x[i] / g_proj[0]; m[1][i] = y[i] / g_proj[5]; m[2][i] = -w[i]; }
    else {
        float D = flatDist() * unit, sx = D / g_menuProj[0], sy = D / g_menuProj[1], fw = (float)g_vp.W / g_gameW, fh = (float)g_vp.H / g_gameH;
        float cx = 2 * (g_vp.X + g_vp.W * 0.5f) / g_gameW - 1, cy = 1 - 2 * (g_vp.Y + g_vp.H * 0.5f) / g_gameH;
        for (int i = 0; i < 4; i++) { m[0][i] = sx * (fw * x[i] + cx * w[i]); m[1][i] = sy * (fh * y[i] + cy * w[i]); m[2][i] = -D * w[i]; }
    }
    panelToEye(eye, m, unit, o[0], o[1], o[3]);
    if (persp) { for (int i = 0; i < 4; i++) o[2][i] = g_proj[10] * o[3][i]; o[2][3] += g_proj[14]; }
    else { float d = w[3] ? z[3] / w[3] : 0; for (int i = 0; i < 4; i++) o[2][i] = d * o[3][i]; }
}

// Testing: does each picture show the direction that is reported to the headset? Compares the world's drawn direction with the head's.
static void checkPose(bool world) {
    static unsigned frame, frames, late, undrawn; static float best = 9, worst, base; static bool have; if (!g_poseLog) return;
    float headYaw = atan2f(g_xrHead.r[0][2], g_xrHead.r[2][2]);
    if (g_frame != frame) {
        if (best < 9 && have) { frames++; undrawn += g_frame - frame - 1; worst = max(worst, best); if (best > 0.002f) late++; if (frames == 200) { logf("pose check: %u pictures, %u drawn with a different head direction, largest difference %.2f degrees, %u without a new view, %u copied, %u times reduced size avoided", frames, late, worst * 57.3f, undrawn, g_copies, g_reduced); frames = late = undrawn = g_copies = g_reduced = 0; worst = 0; } }
        frame = g_frame; best = 9;
    }
    if (!world || fabsf(g_c[4][2]) > 0.8f) return; float len = g_c[4][0]*g_c[4][0] + g_c[4][1]*g_c[4][1] + g_c[4][2]*g_c[4][2]; if (fabsf(len - 1) > 0.01f) return;
    float y = atan2f(g_c[4][1], g_c[4][0]) + headYaw; if (!have) { if (g_frame > 900) { have = true; base = y; logf("pose check: started, head at %.1f degrees", headYaw * 57.3f); } return; }
    float d = y - base; while (d > 3.14159f) d -= 6.28319f; while (d < -3.14159f) d += 6.28319f; best = min(best, fabsf(d));
}

template <class F> static HRESULT drawHeadset(P dev, F draw, bool shader, bool persp) {
    bool full = g_vp.X == 0 && g_vp.Y == 0 && g_vp.W == g_gameW && g_vp.H == g_gameH; HRESULT hr = S_OK;
    if (!persp && full) {   // effects over the whole picture
        IDirect3DBaseTexture9* t = 0; dev9(dev)->GetTexture(0, &t); D3DSURFACE_DESC d = {}; if (t && t->GetType() == D3DRTYPE_TEXTURE) ((IDirect3DTexture9*)t)->GetLevelDesc(0, &d);
        if (t && (d.Usage & D3DUSAGE_RENDERTARGET) && d.Width == g_bbW && d.Height == g_bbH && !g_scenePicture) {   // the finished scene picture goes to the screen: both eyes, unscaled
            IDirect3DSurface9 *from = 0, *to = 0; HRESULT h = ((IDirect3DTexture9*)t)->GetSurfaceLevel(0, &from); if (SUCCEEDED(h)) h = dev9(dev)->GetRenderTarget(0, &to);
            if (SUCCEEDED(h)) h = dev9(dev)->StretchRect(from, 0, to, 0, D3DTEXF_NONE); if (from) from->Release(); if (to) to->Release();
            static bool told; if (!told) { told = true; logf("scene picture: first copy at frame %u, result 0x%08x", g_frame, h); }
            if (SUCCEEDED(h)) { t->Release(); g_copies++; return S_OK; }
        }
        if (t) t->Release();
        if (t && (d.Usage & D3DUSAGE_RENDERTARGET)) { g_copies++; setGameViewport(dev); return draw(); }   // a picture of the scene, already with both eyes: copy it as it is
        if (t && d.Width <= 8 && d.Height <= 8) { setGameViewport(dev); return draw(); }      // fades and dimming: cover both eyes completely
    }
    bool menu = g_menuPlaced && (!persp || g_ownFov); if (persp && !g_ownFov) checkPose(shader);
    for (int eye = 0; eye < 2 && menu; eye++) {
        Viewport v = { eye * g_eyeW, 0, g_eyeW, g_eyeH, g_vp.MinZ, g_vp.MaxZ }; oSetViewport(dev, &v); float o[4][4];
        if (shader) { menuRows(eye, persp && full, g_c[1], g_c[2], g_c[3], g_c[4], o); oSetConst(dev, 1, o, 4); }
        else {
            float m[16], r[4][4]; for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) r[k][i] = g_proj[i*4 + k];
            menuRows(eye, persp && full, r[0], r[1], r[2], r[3], o); for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) m[i*4 + k] = o[k][i]; oSetTransform(dev, 3, m);
        }
        HRESULT h = draw(); if (FAILED(h)) hr = h;
    }
    if (menu) { setGameViewport(dev); if (shader) oSetConst(dev, 1, g_c[1], 4); else oSetTransform(dev, 3, g_proj); return hr; }
    for (int eye = 0; eye < 2; eye++) {
        Viewport v = { eye * g_eyeW, 0, g_eyeW, g_eyeH, g_vp.MinZ, g_vp.MaxZ }; oSetViewport(dev, &v);
        if (shader) { float o[8]; eyeRows(eye, persp && full, g_c[1], g_c[2], g_c[4], o, o + 4); oSetConst(dev, 1, o, 2); }
        else {
            float m[16], x[4], y[4], w[4], ox[4], oy[4]; memcpy(m, g_proj, sizeof m);
            for (int r = 0; r < 4; r++) { x[r] = m[r*4]; y[r] = m[r*4 + 1]; w[r] = m[r*4 + 3]; }
            eyeRows(eye, persp && full, x, y, w, ox, oy); for (int r = 0; r < 4; r++) { m[r*4] = ox[r]; m[r*4 + 1] = oy[r]; } oSetTransform(dev, 3, m);
        }
        HRESULT h = draw(); if (FAILED(h)) hr = h;
    }
    setGameViewport(dev); if (shader) oSetConst(dev, 1, g_c[1], 2); else oSetTransform(dev, 3, g_proj);
    return hr;
}

static void traceDraw(P dev, const char* kind, bool shader, bool persp, bool full) {
    if (!g_drawLog || (persp && full)) return;
    IDirect3DBaseTexture9* t = 0; dev9(dev)->GetTexture(0, &t); D3DSURFACE_DESC d = {}; if (t && t->GetType() == D3DRTYPE_TEXTURE) ((IDirect3DTexture9*)t)->GetLevelDesc(0, &d);
    DWORD key = (DWORD)kind[0] * 7919 + g_vp.X * 31 + g_vp.Y * 37 + g_vp.W * 41 + g_vp.H * 43 + (shader ? 1 : 0) + (persp ? 2 : 0) + d.Width * 101 + d.Height * 103 + d.Usage * 107 + d.Format * 109 + g_vs * 113;
    static struct { DWORD key, last, count; } seen[128]; static int n; int i = 0; while (i < n && seen[i].key != key) i++;
    if (i == n) { if (n == 128) return; seen[n].key = key; seen[n].last = seen[n].count = 0; n++; }
    if (g_frame - seen[i].last > 200 || !seen[i].count) { char s[200]; sprintf_s(s, "trace: %s frame %u shader %d persp %d vs %x view %u,%u %ux%u texture %ux%u usage %x format %u", kind, g_frame, shader, persp, g_vs, g_vp.X, g_vp.Y, g_vp.W, g_vp.H, d.Width, d.Height, d.Usage, d.Format); logStack(s); }
    seen[i].last = g_frame; seen[i].count++; if (t) t->Release();
}
template <class F> static HRESULT drawEyes(P dev, F draw) {
    bool shader = isShader();
    bool rhw = !shader && (g_vs & 0xE) == 0x4;
    if (!g_main) { g_n.offscreen++; return draw(); }

    if (rhw) { traceDraw(dev, "rhw", shader, false, false); g_n.rhw++;
        if (g_xrReady && talking()) {   // the black bars of a conversation are left out; the text stands alone at the top (DX2UI.ini)
            IDirect3DBaseTexture9* t = 0; dev9(dev)->GetTexture(0, &t); if (!t) return S_OK; t->Release();
            if (g_windowOpen[W_CHOICE] && !g_answers.placed && g_answers.wait < 20) return S_OK;   // not yet in the middle
        }
        if (g_xrReady && drawScreen(dev9(dev), g_vs, g_gameW, g_gameH, draw)) return S_OK; return draw(); }
    bool persp = shader ? (g_c[4][0] != 0 || g_c[4][1] != 0 || g_c[4][2] != 0) : g_proj[11] != 0;
    if (g_traceFrame && g_frame == (unsigned)g_traceFrame) logf("draw: shader %d persp %d own %d proj %.3f %.3f | w of object origin %.1f | view %u,%u %ux%u | w row %.3f %.3f %.3f | x %.3f y %.3f | vs %x", shader, persp, g_ownFov, g_proj[0], g_proj[5], g_c[4][3], g_vp.X, g_vp.Y, g_vp.W, g_vp.H, g_c[4][0], g_c[4][1], g_c[4][2], g_c[1][3], g_c[2][3], g_vs);
    if (shader) { if (persp) g_n.shader3d++; else g_n.shaderFlat++; } else { if (persp) g_n.fixed3d++; else g_n.fixedFlat++; }
    if (g_xrReady && shader && persp && g_ownFov && g_prims == 32 && (handsAim() || (keyWindow() && g_handsOn)) && g_c[4][0] == 0 && g_c[4][1] == 1 && g_c[4][2] == 0 && fabsf(g_c[4][3]) < 0.01f) return S_OK;   // the game's crosshair, fixed in the middle: the hand has its own
    if (persp && g_ownFov && g_proj[0] && g_proj[5]) { g_menuProj[0] = g_proj[0]; g_menuProj[1] = g_proj[5]; }   // for the pointer
    if (g_drawLog) traceDraw(dev, persp ? "3D part" : "flat", shader, persp, g_vp.X == 0 && g_vp.Y == 0 && g_vp.W == g_gameW && g_vp.H == g_gameH);
    if (g_xrReady && shader && persp && !g_ownFov && !g_skyPass && armsPart()) {   // the arms and the held item: drawn at the real hand
        if (g_armParts < 2 && !g_emptyHands) return D3D_OK;
        float was[4][4]; memcpy(was, g_c[1], sizeof was); armsRows(); oSetConst(dev, 1, g_c[1], 4); HRESULT h = drawHeadset(dev, draw, shader, persp);
        memcpy(g_c[1], was, sizeof was); oSetConst(dev, 1, was, 4); return h;
    }
    if (g_xrReady) return drawHeadset(dev, draw, shader, persp);
    if (!g_stereo) return draw();

    HRESULT hr = S_OK;
    for (int eye = 0; eye < 2; eye++) {
        Viewport v = g_vp;
        v.X = g_vp.X / 2 + (eye ? g_bbW / 2 : 0); v.W = g_vp.W / 2; if (!v.W) v.W = 1;
        oSetViewport(dev, &v);
        if (persp) {
            float e = eye ? g_sep : -g_sep;   // far objects move left in the left eye, right in the right eye
            float conv = g_skyPass ? 0 : g_conv;   // the sky scene is a small model: treat it as infinitely far
            if (shader) {
                float c1[4]; for (int i = 0; i < 4; i++) c1[i] = g_c[1][i] + e * g_c[4][i];
                c1[3] -= e * conv; oSetConst(dev, 1, c1, 1);
            } else {
                float m[16]; memcpy(m, g_proj, sizeof m);
                for (int r = 0; r < 4; r++) m[r * 4] += e * m[r * 4 + 3];
                m[12] -= e * conv; oSetTransform(dev, 3, m);
            }
        }
        HRESULT h = draw(); if (FAILED(h)) hr = h;
    }
    oSetViewport(dev, &g_vp);
    if (persp) { if (shader) oSetConst(dev, 1, g_c[1], 1); else oSetTransform(dev, 3, g_proj); }
    return hr;
}

static HRESULT SC hDP(P d, DWORD t, UINT s, UINT n) { g_prims = n; return drawEyes(d, [&] { return oDP(d, t, s, n); }); }
static HRESULT SC hDIP(P d, DWORD t, UINT mi, UINT nv, UINT si, UINT n) { g_prims = n;
    if (g_xrReady && g_main && !isShader() && (g_vs & 0xE) == 4 && g_windowOpen[W_CHOICE]) {
        IDirect3DBaseTexture9* tex = 0; dev9(d)->GetTexture(0, &tex); UINT base = 0; void* ib = 0;
        if (tex) { tex->Release(); ((HRESULT(SC*)(P, void**, UINT*))(*(void***)d)[86])(d, &ib, &base); if (ib) ((IUnknown*)ib)->Release(); measureAnswers(dev9(d), base + mi, nv, n); }
    }
    return drawEyes(d, [&] { return oDIP(d, t, mi, nv, si, n); }); }
static HRESULT SC hDPUP(P d, DWORD t, UINT n, const void* v, UINT st) { g_prims = n; return drawEyes(d, [&] { return oDPUP(d, t, n, v, st); }); }
static HRESULT SC hDIPUP(P d, DWORD t, UINT mi, UINT nv, UINT n, const void* i, DWORD f, const void* v, UINT st) { g_prims = n; return drawEyes(d, [&] { return oDIPUP(d, t, mi, nv, n, i, f, v, st); }); }

// Diagnostics: on frame TraceFrame, log each distinct place in the game that sets the camera constants, with values.
static int g_traceFrame;
static void traceConst(DWORD reg, const float* v, DWORD n) {
    if (!g_traceFrame || g_frame != (unsigned)g_traceFrame) return;
    static DWORD seen[64]; static int ns; static int dumps;
    bool cam = reg <= 4 && reg + n > 1, world = reg <= 15 && reg + n > 12, eye = reg <= 26 && reg + n > 26;
    if (!cam && !world && !eye) return;
    DWORD* sp = (DWORD*)_AddressOfReturnAddress(); DWORD key = reg * 131 + n;
    for (int i = 0, k = 0; i < 200 && k < 3; i++) if (sp[i] > 0x401000 && sp[i] < 0x908000) { key = key * 31 + sp[i]; k++; }
    bool fresh = true; for (int i = 0; i < ns; i++) if (seen[i] == key) fresh = false;
    if (fresh && ns < 64) { seen[ns++] = key; char s[80]; sprintf_s(s, "constant c%u x%u source %p", reg, n, v); logStack(s); }
    if (dumps < 60) { dumps++; for (DWORD i = 0; i < n && i < 5; i++) logf("  c%u = %.4f %.4f %.4f %.4f", reg + i, v[i*4], v[i*4+1], v[i*4+2], v[i*4+3]); }
}

static void traceProj() {
    if (!g_traceFrame || g_frame != (unsigned)g_traceFrame) return;
    char s[120]; sprintf_s(s, "projection x %.4f y %.4f z %.4f %.4f own %d camera %d", g_proj[0], g_proj[5], g_proj[10], g_proj[14], g_ownFov, g_inSetCamera); logStack(s);
}

static HRESULT SC hSetConst(P d, DWORD reg, const void* data, DWORD n) {
    if (data) traceConst(reg, (const float*)data, n);
    if (data) for (DWORD i = 0; i < n && reg + i < 5; i++) memcpy(g_c[reg + i], (const float*)data + 4 * i, 16);
    return oSetConst(d, reg, data, n);
}
static HRESULT SC hSetVS(P d, DWORD h) { g_vs = h; return oSetVS(d, h); }
static HRESULT SC hSetViewport(P d, const Viewport* v) { if (!v) return E_FAIL; Viewport was = g_vp, asked = g_vpAsked; takeViewport(*v); HRESULT h = setGameViewport(d); if (FAILED(h)) { g_vp = was; g_vpAsked = asked; } return h; }
static HRESULT SC hGetViewport(P d, Viewport* v) { if (g_xrReady && g_main && v) { *v = g_vpAsked; return S_OK; } return oGetViewport(d, v); }
static HRESULT SC hSetTransform(P d, DWORD t, const float* m) { if (t == 3 && m) { static float cam; if (g_inSetCamera) cam = m[0]; g_ownFov = !g_inSetCamera && m[0] != cam; memcpy(g_proj, m, sizeof g_proj); traceProj(); } return oSetTransform(d, t, m); }
static HRESULT SC hSetRT(P d, P rt, P ds) { HRESULT h = oSetRT(d, rt, ds); g_n.rtChanges++; refreshTarget(d); return h; }
typedef HRESULT (SC *CursorProps_t)(P, UINT, UINT, P); typedef BOOL (SC *ShowCursor_t)(P, BOOL); static CursorProps_t oCursorProps; static ShowCursor_t oShowCursor;
static HRESULT SC hCursorProps(P d, UINT x, UINT y, P s) { if (g_xrReady && s) setPointerPicture(dev9(d), x, y, ((Direct3DSurface8*)s)->GetProxyInterface()); return oCursorProps(d, x, y, s); }
static BOOL SC hShowCursor(P d, BOOL on) { if (g_pointerShown != (on != 0)) { g_pointerShown = on != 0; logf("pointer: %s at frame %u", on ? "shown" : "hidden", g_frame); } return oShowCursor(d, on); }
static CopyRects_t oCopyRects;
static HRESULT SC hCopyRects(P d, P s, const RECT* r, UINT n, P to, const POINT* p) {
    HRESULT h = oCopyRects(d, s, r, n, to, p); static int k; SurfaceDesc a = {}, b = {}; if (g_drawLog && k < 40) { k++; ((GetDesc_t)vt(s)[SURF_GetDesc])(s, &a); ((GetDesc_t)vt(to)[SURF_GetDesc])(to, &b); logf("trace: copy frame %u from %ux%u to %ux%u result 0x%08x", g_frame, a.W, a.H, b.W, b.H, h); } return h;
}
static HRESULT SC hApplySB(P d, DWORD t) { g_n.stateBlocks++; return oApplySB(d, t); }

static void saveShot(P dev) {
    P bb = 0, img = 0; SurfaceDesc s; LockedRect lr;
    if (FAILED(((GetBackBuffer_t)vt(dev)[DEV_GetBackBuffer])(dev, 0, 0, &bb)) || !bb) return;
    ((GetDesc_t)vt(bb)[SURF_GetDesc])(bb, &s);
    if (SUCCEEDED(((CreateImageSurface_t)vt(dev)[DEV_CreateImageSurface])(dev, s.W, s.H, s.Format, &img)) && img) {
        HRESULT h = ((CopyRects_t)vt(dev)[DEV_CopyRects])(dev, bb, 0, 0, img, 0);
        if (SUCCEEDED(h) && SUCCEEDED(((LockRect_t)vt(img)[SURF_LockRect])(img, &lr, 0, 0x10))) {
            char p[MAX_PATH]; sprintf_s(p, "%siwstereo-%u.bmp", g_dir, ++g_shot);
            FILE* f = 0; fopen_s(&f, p, "wb");
            if (f && (s.Format == 21 || s.Format == 22)) {   // A8R8G8B8, X8R8G8B8
                BITMAPFILEHEADER bf = { 0x4D42, 54 + s.W * s.H * 4, 0, 0, 54 };
                BITMAPINFOHEADER bi = { 40, (LONG)s.W, -(LONG)s.H, 1, 32 };
                fwrite(&bf, 14, 1, f); fwrite(&bi, 40, 1, f);
                for (UINT y = 0; y < s.H; y++) fwrite((char*)lr.Bits + y * lr.Pitch, 4, s.W, f);
            }
            if (f) fclose(f);
            ((UnlockRect_t)vt(img)[SURF_UnlockRect])(img);
            logf("frame %u saved %s (%ux%u format %u)", g_frame, p, s.W, s.H, s.Format);
        } else logf("screenshot copy failed 0x%08x", h);
    }
    rel(img); rel(bb);
}

// Testing: compares every finished picture with the one before, as small copies. Results go to iwstereo-motion.csv.
static void motionLog(IDirect3DDevice9* dev) {
    static IDirect3DSurface9 *tiny, *mem; static BYTE was[64 * 32 * 3]; static FILE* f; static LARGE_INTEGER fr; LARGE_INTEGER q; if (!g_poseLog || !g_cameraUsed) return;
    if (!f) { char p[MAX_PATH]; sprintf_s(p, "%siwstereo-motion.csv", g_dir); fopen_s(&f, p, "w"); if (!f) return; fprintf(f, "frame,ms,yaw,pitch,change,brightness,copied,headcm,cameracm\n"); QueryPerformanceFrequency(&fr);
        dev->CreateRenderTarget(64, 32, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &tiny, 0); dev->CreateOffscreenPlainSurface(64, 32, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &mem, 0); }
    IDirect3DSurface9* bb = 0; D3DLOCKED_RECT l; if (!tiny || !mem || FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return;
    HRESULT h = dev->StretchRect(bb, 0, tiny, 0, D3DTEXF_LINEAR); bb->Release(); if (FAILED(h) || FAILED(dev->GetRenderTargetData(tiny, mem)) || FAILED(mem->LockRect(&l, 0, D3DLOCK_READONLY))) return;
    unsigned diff = 0, sum = 0; for (int y = 0; y < 32; y++) for (int x = 0; x < 64; x++) for (int c = 0; c < 3; c++) { BYTE v = ((BYTE*)l.pBits)[y * l.Pitch + x * 4 + c]; BYTE& o = was[(y * 64 + x) * 3 + c]; diff += abs(v - o); sum += v; o = v; }
    mem->UnlockRect(); QueryPerformanceCounter(&q); static unsigned lastCopies; fprintf(f, "%u,%.2f,%.3f,%.3f,%u,%u,%u,%.2f,%.2f\n", g_frame, 1000.0 * q.QuadPart / fr.QuadPart, g_fakeYaw * 57.2958f, g_fakePitch * 57.2958f, diff, sum, g_copies != lastCopies, g_head.p[1] * 100, g_cameraZ / g_unitsPerMeter * 100); lastCopies = g_copies; fflush(f);
}
static bool pressed(int k) { static bool was[256]; bool now = (GetAsyncKeyState(k) & 0x8000) != 0, hit = now && !was[k]; was[k] = now; return hit; }

static HRESULT SC hPresent(P d, const RECT* a, const RECT* b, HWND w, const void* r) {
    g_frame++; if (g_wnd) { logWindow(); keepInput(); }
    if (g_xrReady) motionLog(dev9(d));
    controlsFrame(); if (g_xrReady) drawHands(dev9(d));
    if (g_xrReady) drawPointer(dev9(d), g_gameW, g_gameH);   // before the test pictures, so they show it too
    if (pressed(VK_F10)) { g_stereo = !g_stereo; logf("stereo %d", g_stereo); }
    if (pressed(VK_F11)) { g_sep -= 0.005f; logf("separation %.3f", g_sep); }
    if (pressed(VK_F12)) { g_sep += 0.005f; logf("separation %.3f", g_sep); }
    if (g_frame % 30 == 0) { char p[MAX_PATH]; sprintf_s(p, "%siwstereo.shot", g_dir); if (DeleteFileA(p)) saveShot(d); }
    if (g_frame <= 3 || g_frame % 1000 == 0 || g_frame == 500)
        logf("frame %u: shader3d %u shaderFlat %u fixed3d %u fixedFlat %u rhw %u offscreen %u stateBlocks %u targetChanges %u | c4 %.3f %.3f %.3f %.3f",
             g_frame, g_n.shader3d, g_n.shaderFlat, g_n.fixed3d, g_n.fixedFlat, g_n.rhw, g_n.offscreen, g_n.stateBlocks, g_n.rtChanges, g_c[4][0], g_c[4][1], g_c[4][2], g_c[4][3]);
    // Loading screens redraw as fast as they can: send only about 30 of those pictures a second, so the headset does not slow loading.
    static DWORD sentAt; DWORD now = GetTickCount(); bool send = g_xrReady && (g_cameraUsed || now - sentAt >= 30); g_cameraUsed = false;
    // Working time per picture, without the wait for the headset's next refresh.
    static LARGE_INTEGER freq, start; static double sum, worst; static unsigned count; LARGE_INTEGER q; if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    if (send) { sentAt = now; xrSubmitFrame(dev9(d)); }
    QueryPerformanceCounter(&q); if (send && start.QuadPart && g_n.shader3d) { double ms = 1000.0 * (q.QuadPart - start.QuadPart) / freq.QuadPart; if (ms < 200) { sum += ms; worst = max(worst, ms); count++; } }
    if (count >= 300) { logf("openxr: average %.1f ms per picture, worst %.1f ms, over %u", sum / count, worst, count); sum = worst = 0; count = 0; }
    DWORD before = GetTickCount(); static DWORD after; static int slow;
    memset(&g_n, 0, sizeof g_n);
    HRESULT h = oPresent(d, a, b, w, r);
    DWORD done = GetTickCount(); if (slow < 60 && (done - before > 60 || (after && before - after > 400))) { slow++; logf("slow: frame %u, game work %u ms, showing it %u ms", g_frame, after ? before - after : 0, done - before); } after = done;
    if (send) { xrNextFrame(); QueryPerformanceCounter(&start); }
    return h;
}

static void logParams(const char* what, const PresentParams* p) {
    logf("%s: %ux%u format %u windowed %d multisample %u swap %u depth %u flags 0x%x hz %u", what, p->W, p->H, p->Fmt, p->Windowed, p->MS, p->Swap, p->DSFmt, p->Flags, p->Hz);
}
// In the headset the game draws into a window whose picture is as large as the headset wants. The game keeps its own idea of the size.
static void headsetParams(PresentParams* p) {
    g_gameW = p->W; g_gameH = p->H;
    // Full screen, Direct3D 9 needs 60-80 ms for each redraw, which made loading 10 seconds slower. A window has no such delay.
    if (g_translate && !p->Windowed) { p->Windowed = TRUE; p->Hz = 0; p->Interval = 0; }
    if (!g_xrReady) return;
    p->W = g_eyeW * 2; p->H = g_eyeH; p->Windowed = TRUE; p->Hz = 0; p->Interval = 0; p->MS = 0;
}
static HRESULT SC hReset(P d, PresentParams* p) {
    PresentParams q; if (p) { logParams("Reset", p); q = *p; headsetParams(&q); }
    HRESULT h = oReset(d, p ? &q : 0); logf("Reset result 0x%08x", h);
    if (SUCCEEDED(h)) refreshTarget(d);
    return h;
}

// Logs changes only: 0x88760868 = device lost (no focus), 0x88760869 = ready to reset.
static HRESULT SC hTestCoop(P d) {
    static HRESULT last = 1; HRESULT h = oTestCoop(d);
    if (h != last) { last = h; logf("device state 0x%08x at frame %u", h, g_frame); }
    return h;
}

template <class T> static void patch(P* table, int slot, T hook, T& orig) {
    if (table[slot] == (P)hook) return;
    DWORD old; if (!VirtualProtect(&table[slot], sizeof(P), PAGE_EXECUTE_READWRITE, &old)) { logf("could not patch slot %d", slot); return; }
    orig = (T)table[slot]; table[slot] = (P)hook; VirtualProtect(&table[slot], sizeof(P), old, &old);
}

// Diagnostics: report requests the graphics layer refuses.
typedef HRESULT (SC *Any8_t)(P, UINT, UINT, UINT, DWORD, DWORD, DWORD, P*); typedef HRESULT (SC *Any9_t)(P, UINT, UINT, UINT, UINT, DWORD, DWORD, DWORD, P*);
typedef HRESULT (SC *Cube_t)(P, UINT, UINT, DWORD, DWORD, DWORD, P*); typedef HRESULT (SC *Buf_t)(P, UINT, DWORD, DWORD, DWORD, P*);
typedef HRESULT (SC *VSh_t)(P, const DWORD*, const DWORD*, DWORD*, DWORD); typedef HRESULT (SC *PSh_t)(P, const DWORD*, DWORD*);
static Any8_t oTex; static Any9_t oVol; static Cube_t oCube; static Buf_t oVB, oIB; static VSh_t oVSh; static PSh_t oPSh;
static unsigned g_made[7];
static void refused(int k, const char* what, HRESULT h, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) {
    g_made[k]++; if (SUCCEEDED(h)) return; static int n; if (n++ > 40) return;
    MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m);
    logf("refused %s 0x%08x: %u %u %u 0x%x %u | made so far tex %u vol %u cube %u vb %u ib %u vs %u ps %u | free address space %u MB", what, h, a, b, c, d, e, g_made[0], g_made[1], g_made[2], g_made[3], g_made[4], g_made[5], g_made[6], (unsigned)(m.ullAvailVirtual >> 20));
}
static HRESULT SC hTex(P d, UINT w, UINT h, UINT l, DWORD u, DWORD f, DWORD p, P* o) { HRESULT r = oTex(d, w, h, l, u, f, p, o); refused(0, "texture", r, w, h, l, f, p | u << 8); return r; }
static HRESULT SC hVol(P d, UINT w, UINT h, UINT z, UINT l, DWORD u, DWORD f, DWORD p, P* o) { HRESULT r = oVol(d, w, h, z, l, u, f, p, o); refused(1, "volume", r, w, h, z, f, p | u << 8); return r; }
static HRESULT SC hCube(P d, UINT w, UINT l, DWORD u, DWORD f, DWORD p, P* o) { HRESULT r = oCube(d, w, l, u, f, p, o); refused(2, "cube", r, w, l, u, f, p); return r; }
static HRESULT SC hVB(P d, UINT n, DWORD u, DWORD f, DWORD p, P* o) { HRESULT r = oVB(d, n, u, f, p, o); refused(3, "vertex buffer", r, n, u, 0, f, p); return r; }
static HRESULT SC hIB(P d, UINT n, DWORD u, DWORD f, DWORD p, P* o) { HRESULT r = oIB(d, n, u, f, p, o); refused(4, "index buffer", r, n, u, 0, f, p); return r; }
static HRESULT SC hVSh(P d, const DWORD* a, const DWORD* b, DWORD* o, DWORD u) { HRESULT r = oVSh(d, a, b, o, u); refused(5, "vertex shader", r, u, b ? b[0] : 0, 0, 0, 0); return r; }
static HRESULT SC hPSh(P d, const DWORD* b, DWORD* o) { HRESULT r = oPSh(d, b, o); refused(6, "pixel shader", r, b ? b[0] : 0, 0, 0, 0, 0); return r; }

static HRESULT SC hCreateDevice(P self, UINT ad, DWORD type, HWND w, DWORD flags, PresentParams* p, P* out) {
    if (p) {
        logParams("CreateDevice", p);
        if (g_forceWindowed && !p->Windowed) { p->Windowed = TRUE; p->Hz = 0; p->Interval = 0; logf("forcing a window"); }
    }
    PresentParams q; if (p) { if (g_headMode == 1 && g_translate && !g_xrReady) xrPrepare(g_renderScale, ad); q = *p; headsetParams(&q); if (!q.Wnd) q.Wnd = w; }
    HRESULT h = oCreateDevice(self, ad, type, w, flags, p ? &q : 0, out);
    logf("CreateDevice flags 0x%x result 0x%08x", flags, h);
    if (FAILED(h) || !out || !*out) return h;
    P* t = vt(*out);
    patch(t, DEV_TestCoop, &hTestCoop, oTestCoop); patch(t, 10, &hCursorProps, oCursorProps); patch(t, DEV_CopyRects, &hCopyRects, oCopyRects); patch(t, 12, &hShowCursor, oShowCursor);
    patch(t, DEV_Reset, &hReset, oReset); patch(t, DEV_Present, &hPresent, oPresent); patch(t, DEV_SetRenderTarget, &hSetRT, oSetRT);
    patch(t, DEV_SetTransform, &hSetTransform, oSetTransform); patch(t, DEV_SetViewport, &hSetViewport, oSetViewport); patch(t, DEV_GetViewport, &hGetViewport, oGetViewport);
    patch(t, DEV_ApplyStateBlock, &hApplySB, oApplySB); patch(t, DEV_DrawPrimitive, &hDP, oDP); patch(t, DEV_DrawIndexedPrimitive, &hDIP, oDIP);
    patch(t, DEV_DrawPrimitiveUP, &hDPUP, oDPUP); patch(t, DEV_DrawIndexedPrimitiveUP, &hDIPUP, oDIPUP);
    patch(t, DEV_SetVertexShader, &hSetVS, oSetVS); patch(t, DEV_SetVertexShaderConstant, &hSetConst, oSetConst);
    patch(t, 20, &hTex, oTex); patch(t, 21, &hVol, oVol); patch(t, 22, &hCube, oCube); patch(t, 23, &hVB, oVB); patch(t, 24, &hIB, oIB); patch(t, 75, &hVSh, oVSh); patch(t, 87, &hPSh, oPSh);
    refreshTarget(*out);
    logf("hooks ready, back buffer %ux%u, game size %ux%u", g_bbW, g_bbH, g_gameW, g_gameH);
    if (g_translate) startFocus(q.Wnd);
    if (g_xrReady && !xrStart(dev9(*out))) logf("openxr: the headset picture could not be started");
    return h;
}

static FARPROC real(const char* n) {
    if (!g_real) {
        char p[MAX_PATH]; GetSystemDirectoryA(p, MAX_PATH); strcat_s(p, "\\d3d8.dll");
        g_real = LoadLibraryA(p); logf("loaded %s: %p", p, g_real);
    }
    return g_real ? GetProcAddress(g_real, n) : 0;
}

extern "C" P SC My_Direct3DCreate8(UINT ver) {
    typedef P (SC *F)(UINT); F f = g_translate ? 0 : (F)real("Direct3DCreate8");
    P d = g_translate ? (P)Direct3DCreate8(ver) : f ? f(ver) : 0; logf("Direct3DCreate8(%u) = %p", ver, d);
    if (d) patch(vt(d), D3D_CreateDevice, &hCreateDevice, oCreateDevice);
    return d;
}
extern "C" HRESULT SC My_ValidateVertexShader(const DWORD* a, const DWORD* b, const void* c, BOOL e, char** o) {
    typedef HRESULT (SC *F)(const DWORD*, const DWORD*, const void*, BOOL, char**); F f = (F)real("ValidateVertexShader"); return f ? f(a, b, c, e, o) : E_FAIL;
}
extern "C" HRESULT SC My_ValidatePixelShader(const DWORD* a, const void* c, BOOL e, char** o) {
    typedef HRESULT (SC *F)(const DWORD*, const void*, BOOL, char**); F f = (F)real("ValidatePixelShader"); return f ? f(a, c, e, o) : E_FAIL;
}
extern "C" void SC My_DebugSetMute() {}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        GetModuleFileNameA(h, g_dir, MAX_PATH); char* s = strrchr(g_dir, '\\'); if (s) s[1] = 0;
        char p[MAX_PATH], v[64]; sprintf_s(p, "%siwstereo.log", g_dir); g_log = _fsopen(p, "a", _SH_DENYNO);
        sprintf_s(p, "%siwstereo.ini", g_dir);
        g_stereo = GetPrivateProfileIntA("Stereo", "Enabled", 1, p) != 0;
        g_forceWindowed = GetPrivateProfileIntA("Stereo", "ForceWindowed", 0, p);
        GetPrivateProfileStringA("Stereo", "Separation", "0.03", v, sizeof v, p); g_sep = (float)atof(v);
        GetPrivateProfileStringA("Stereo", "Convergence", "100", v, sizeof v, p); g_conv = (float)atof(v);
        logf("=== pid %u stereo %d separation %.3f convergence %.1f", GetCurrentProcessId(), g_stereo, g_sep, g_conv);
        logf("command line: %s", GetCommandLineA());
        g_traceFrame = GetPrivateProfileIntA("Stereo", "TraceFrame", 0, p);
        g_camLog = g_traceFrame;
        g_noEx = GetPrivateProfileIntA("Stereo", "PlainD3D9", 0, p) != 0;
        g_translate = GetPrivateProfileIntA("Stereo", "Translate", 1, p) != 0;
        GetPrivateProfileStringA("Headset", "RenderScale", "1.0", v, sizeof v, p); g_renderScale = (float)atof(v); if (g_renderScale < 0.2f || g_renderScale > 3) g_renderScale = 1;
        GetPrivateProfileStringA("Headset", "ScreenWidth", "2.4", v, sizeof v, p); g_hudWidth = (float)atof(v);
        GetPrivateProfileStringA("Headset", "ScreenDistance", "2.0", v, sizeof v, p); g_hudDist = max(0.3f, (float)atof(v));
        g_drawLog = GetPrivateProfileIntA("Headset", "DrawLog", 0, p) != 0;
        g_poseLog = GetPrivateProfileIntA("Headset", "PoseLog", 0, p) != 0; g_fake = GetPrivateProfileIntA("Headset", "Fake", 0, p) != 0; g_fakeMove = max(0, (int)GetPrivateProfileIntA("Headset", "Fake", 0, p) - 1); g_inputLog = GetPrivateProfileIntA("Headset", "InputLog", 0, p) != 0;
        GetPrivateProfileStringA("Headset", "MenuDepth", "6", v, sizeof v, p); g_menuDepth = max(1.0f, (float)atof(v));
        startRootRedirect(g_dir);
        if (startCameraHook()) { startHead(p); startHands(p); startArms(p); }
        if (GetPrivateProfileIntA("Stereo", "Diagnostics", 0, p)) startDiagnostics();
    }
    return TRUE;
}
