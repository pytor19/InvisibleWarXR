// Hooks the game routine at 4B2CD0 (GOG 1.21 DX2Main.exe), which hands the camera to the renderer:
//   void setCamera(const float cam[16], float nearZ, float farZ, float fov)
// cam is a 4x4 matrix: three direction rows, then the position row.
#pragma once
typedef void (__cdecl *SetCamera_t)(const float*, float, float, float);
static SetCamera_t oSetCamera;
static int g_camLog; static bool g_drawLog;
static void applyHead(float* cam, bool sky, bool firstOfFrame);
static float headsetFov(float fov);
static bool g_inSetCamera;
static bool g_cameraUsed;   // the game drew a 3D view this frame (false on loading screens)

static void __cdecl hSetCamera(const float* cam, float zn, float zf, float fov) {
    float m[16]; memcpy(m, cam, sizeof m);
    DWORD from = *(DWORD*)_AddressOfReturnAddress();
    if (g_camLog && g_frame == (unsigned)g_camLog)
        logf("camera from %08x near %.2f far %.1f fov %.4f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.2f %.2f %.2f %.3f", from, zn, zf, fov,
             m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
    if (g_drawLog) { static DWORD seen[32]; static int n; bool old = false; for (int i = 0; i < n; i++) old |= seen[i] == from; if (!old && n < 32) { seen[n++] = from; logf("trace: camera call from %08x at frame %u, fov %.3f", from, g_frame, fov); } }
    applyHead(m, from == 0x68F11A, from == 0x68EC74);
    g_cameraUsed = g_inSetCamera = true; oSetCamera(m, zn, zf, headsetFov(fov)); g_inSetCamera = false;
}
static bool startCameraHook() {
    BYTE* t = (BYTE*)0x4B2CD0; static const BYTE want[13] = { 0xA1, 0x74, 0x5A, 0x9E, 0x00, 0x85, 0xC0, 0x74, 0x56, 0x8B, 0x4C, 0x24, 0x0C };
    if (GetModuleHandleA(0) != (HMODULE)0x400000 || IsBadReadPtr(t, 13) || memcmp(t, want, 13)) { logf("camera hook: this is not the expected game version, head tracking is off"); return false; }
    BYTE* tr = (BYTE*)VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!tr) return false;
    memcpy(tr, t, 5); tr[5] = 0xE9; *(int*)(tr + 6) = (int)((t + 5) - (tr + 10)); oSetCamera = (SetCamera_t)tr;
    DWORD old; VirtualProtect(t, 5, PAGE_EXECUTE_READWRITE, &old); t[0] = 0xE9; *(int*)(t + 1) = (int)((BYTE*)&hSetCamera - (t + 5));
    VirtualProtect(t, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), t, 5); logf("camera hook ready"); return true;
}
