// Head pose: from the headset through OpenXR (see xr.h) or simulated from a file for testing.
// iwstereo.ini [Head]: Source=openxr|sim|off, UnitsPerMeter=52.5. F9 recentres.
// Simulated pose: iwstereo.pose beside the DLL holds "yaw pitch roll x y z": degrees left, up, tilt left; metres right, up, back.
#pragma once
#include <math.h>

static int g_headMode;                        // 0 off, 1 headset, 2 simulated
static float g_unitsPerMeter = 52.5f;         // 1 unit = 1.905 cm (the game's own UnrealToHavokScale)
static bool g_skyPass, g_testPose, g_replaceMenu; static float g_cameraZ;
static Pose g_head; static bool g_headValid, g_recentre = true; static float g_yaw0, g_pos0[3];
static bool readPose(Pose& o) {
    if (g_headMode == 1) {
        if (!g_testPose || !g_xrHeadValid) { o = g_xrHead; return g_xrHeadValid; }   // testing: the pose file replaces the headset's pose
    }
    static float v[6]; static bool have;
    if (g_frame % 10 == 0 || !have) {
        char p[MAX_PATH]; sprintf_s(p, "%siwstereo.pose", g_dir); FILE* f = _fsopen(p, "r", _SH_DENYNO);
        if (f) { float n[6]; if (fscanf_s(f, "%f %f %f %f %f %f", n, n + 1, n + 2, n + 3, n + 4, n + 5) == 6) memcpy(v, n, sizeof v); fclose(f); } have = true;
    }
    float k = 3.14159265f / 180, cy = cosf(v[0]*k), sy = sinf(v[0]*k), cx = cosf(v[1]*k), sx = sinf(v[1]*k), cz = cosf(v[2]*k), sz = sinf(v[2]*k);
    float a[3][3] = { { cy*cz + sy*sx*sz, -cy*sz + sy*sx*cz, sy*cx }, { cx*sz, cx*cz, -sx }, { -sy*cz + cy*sx*sz, sy*sz + cy*sx*cz, cy*cx } };   // yaw * pitch * roll
    memcpy(o.r, a, sizeof a); o.p[0] = v[3]; o.p[1] = v[4]; o.p[2] = v[5]; return true;
}

static void placeMenu(); static bool handsCamera(float* m); static void moveArms(const float* cam);
static void updateHead() {
    Pose n; bool ok = readPose(n);
    if (ok != g_headValid) logf("head: tracking %s at frame %u", ok ? "started" : "lost", g_frame);
    g_headValid = ok; if (!ok) return;                      // while lost, the last good pose is not used: the game view returns
    static bool f9; bool now = (GetAsyncKeyState(VK_F9) & 0x8000) != 0; if (now && !f9) { g_recentre = true; g_replaceMenu = true; } f9 = now;
    if (g_recentre) { g_recentre = false; if (g_headMode == 1) { g_yaw0 = atan2f(n.r[0][2], n.r[2][2]); memcpy(g_pos0, n.p, sizeof g_pos0); } logf("head: recentred"); }
    // Remove the starting direction (yaw only, so up stays up) and the starting position.
    float c = cosf(g_yaw0), s = sinf(g_yaw0); float d[3] = { n.p[0] - g_pos0[0], n.p[1] - g_pos0[1], n.p[2] - g_pos0[2] };
    for (int j = 0; j < 3; j++) { g_head.r[0][j] = c*n.r[0][j] - s*n.r[2][j]; g_head.r[1][j] = n.r[1][j]; g_head.r[2][j] = s*n.r[0][j] + c*n.r[2][j]; }
    g_head.p[0] = c*d[0] - s*d[2]; g_head.p[1] = d[1]; g_head.p[2] = s*d[0] + c*d[2];
}

// cam rows: right, up, forward, position. Each is replaced by the head's matching direction, expressed in the game's view.
static void applyHead(float* m, bool sky, bool firstOfFrame) {
    g_skyPass = sky;
    if (!g_headMode) return;
    static unsigned at = ~0u; if (firstOfFrame || at != g_frame) { at = g_frame; updateHead(); placeMenu(); }   // one pose for all passes of a frame, whichever comes first
    if (!g_headValid) return;
    handsCamera(m); float b[12]; memcpy(b, m, sizeof b);
    for (int i = 0; i < 3; i++) {
        float R = b[i], U = b[4 + i], F = b[8 + i];
        m[i]     =   g_head.r[0][0]*R + g_head.r[1][0]*U - g_head.r[2][0]*F;
        m[4 + i] =   g_head.r[0][1]*R + g_head.r[1][1]*U - g_head.r[2][1]*F;
        m[8 + i] = -(g_head.r[0][2]*R + g_head.r[1][2]*U - g_head.r[2][2]*F);
        if (!sky) m[12 + i] += g_unitsPerMeter * (g_head.p[0]*R + g_head.p[1]*U - g_head.p[2]*F);
    }
    if (!sky) moveArms(m);
    if (!sky) g_cameraZ = m[14];   // testing: height of the drawn camera
}
static void startHead(const char* ini) {
    char v[32]; GetPrivateProfileStringA("Head", "Source", "openxr", v, sizeof v, ini);
    g_headMode = !_stricmp(v, "sim") ? 2 : !_stricmp(v, "off") ? 0 : 1;
    GetPrivateProfileStringA("Head", "UnitsPerMeter", "52.5", v, sizeof v, ini); g_unitsPerMeter = (float)atof(v);
    g_testPose = GetPrivateProfileIntA("Head", "TestPose", 0, ini) != 0;
    logf("head: source %d, %.1f units per metre", g_headMode, g_unitsPerMeter);
}
