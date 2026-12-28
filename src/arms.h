// Where the player's arms and held weapon are drawn.
//
// The game puts both at the player's eyes and lets them look along the aim. On a monitor that looks right; in a headset the
// shoulders are then level with the face. As in the DeusExXR mod, they are moved to the real hand while a picture is drawn,
// less a grip offset: where the model has its right hand, seen from the eyes. Without controllers they are only lowered.
// Only the drawing is shifted; the game's own positions stay as they are.
#pragma once
// With nothing held the game stretches both arms out sideways from above the eyes, out of a monitor's view: not drawn, as in DeusExXR.
static bool g_armsOn = true, g_emptyHands = false; static float g_grip[3] = { 60, 31, -13 }, g_armsDown = 20;   // cm: forward, right, up; lowering without controllers

static void rotAxes(const int r[3], float a[3][3]) {   // pitch, yaw, roll -> forward, right, up
    const float k = 6.28318531f / 65536; float cp = cosf(r[0]*k), sp = sinf(r[0]*k), cy = cosf(r[1]*k), sy = sinf(r[1]*k), cr = cosf(r[2]*k), sr = sinf(r[2]*k);
    float m[3][3] = { { cp*cy, cp*sy, sp }, { sr*sp*cy - cr*sy, sr*sp*sy + cr*cy, -sr*cp }, { -(cr*sp*cy + sr*sy), cy*sr - cr*sp*sy, cr*cp } }; memcpy(a, m, sizeof m);
}

// The right hand in the level: place, and forward/right/up directions.
static bool handInLevel(float at[3], float axes[3][3]) {
    if (!g_handsOn || !g_aimSet || !g_ctl.rhand || !g_headValid || !g_eyeOk) return false;
    const Pose& n = g_ctl.right; float c = cosf(g_yaw0), s = sinf(g_yaw0), d[3] = { n.p[0] - g_pos0[0], n.p[1] - g_pos0[1], n.p[2] - g_pos0[2] };
    float bc = cosf(g_bodyYaw), bs = sinf(g_bodyYaw), v[4][3] = { { c*d[0] - s*d[2], d[1], s*d[0] + c*d[2] } };
    for (int k = 0; k < 3; k++) { float x = n.r[0][k], y = n.r[1][k], z = n.r[2][k]; v[1 + k][0] = c*x - s*z; v[1 + k][1] = y; v[1 + k][2] = s*x + c*z; }   // the hand's right, up and back
    float w[4][3]; for (int i = 0; i < 4; i++) { w[i][0] = -bs*v[i][0] - bc*v[i][2]; w[i][1] = bc*v[i][0] - bs*v[i][2]; w[i][2] = v[i][1]; }
    for (int i = 0; i < 3; i++) { at[i] = g_eyeAt[i] + g_unitsPerMeter * w[0][i]; axes[0][i] = -w[3][i]; axes[1][i] = w[1][i]; axes[2][i] = w[2][i]; }
    return true;
}
static float g_armA[3][3], g_armB[3], g_armCam[12], g_armAt[2][3]; static int g_armParts; static bool g_armsSet;   // the shift in camera space, and where the game has the arms and the item
static void moveArms(const float* cam) {   // whenever the scene's camera is set
    g_armsSet = false; if (!g_armsOn || !g_xrReady) return; BYTE* game = *(BYTE**)0x9ED78C; if (!game) return;
    BYTE* ctl = *(BYTE**)(game + 0x150); if (!ctl || *(DWORD*)ctl != 0x91E280) return; BYTE* arms = *(BYTE**)(ctl + 0x208); BYTE* item = *(BYTE**)(ctl + 0x1F4); if (!arms) return;
    if (g_inputLog && g_frame % 10 == 0) { char p[MAX_PATH]; sprintf_s(p, "%siwstereo.arms", g_dir); FILE* f = _fsopen(p, "r", _SH_DENYNO); if (f) { float v[4]; if (fscanf_s(f, "%f %f %f %f", v, v + 1, v + 2, v + 3) == 4) { memcpy(g_grip, v, sizeof g_grip); g_armsDown = v[3]; } fclose(f); } }
    float at[3], to[3][3], from[3][3], u = g_unitsPerMeter / 100, eye[3]; memcpy(eye, arms + 0x2C, 12); rotAxes((int*)(arms + 0x38), from); g_armParts = item ? 2 : 1; memcpy(g_armAt[0], eye, 12); if (item) memcpy(g_armAt[1], item + 0x2C, 12);
    if (g_inputLog && item && g_frame % 100 == 0) { float o[3], w[3] = { g_armAt[1][0] - eye[0], g_armAt[1][1] - eye[1], g_armAt[1][2] - eye[2] }; for (int k = 0; k < 3; k++) o[k] = (w[0]*from[k][0] + w[1]*from[k][1] + w[2]*from[k][2]) / u; logf("arms: held item %p is %.0f forward %.0f right %.0f up (cm), frame %u", item, o[0], o[1], o[2], g_frame); }
    if (handInLevel(at, to)) { for (int i = 0; i < 3; i++) at[i] -= u * (g_grip[0]*to[0][i] + g_grip[1]*to[1][i] + g_grip[2]*to[2][i]); }
    else { memcpy(at, eye, sizeof at); memcpy(to, from, sizeof to); at[2] -= u * g_armsDown; }
    // In the level: new = Q (old - eye) + at. The drawing works in camera space, so the same is expressed there.
    float Q[3][3], T[3][3], b[3]; memcpy(g_armCam, cam, 12 * sizeof(float)); g_armCam[3] = cam[12]; g_armCam[7] = cam[13]; g_armCam[11] = cam[14]; const float C[3] = { cam[12], cam[13], cam[14] };
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) Q[i][j] = to[0][i]*from[0][j] + to[1][i]*from[1][j] + to[2][i]*from[2][j];
    for (int r = 0; r < 3; r++) for (int j = 0; j < 3; j++) T[r][j] = cam[r*4]*Q[0][j] + cam[r*4 + 1]*Q[1][j] + cam[r*4 + 2]*Q[2][j];
    for (int r = 0; r < 3; r++) for (int j = 0; j < 3; j++) g_armA[r][j] = T[r][0]*cam[j*4] + T[r][1]*cam[j*4 + 1] + T[r][2]*cam[j*4 + 2];
    for (int i = 0; i < 3; i++) b[i] = Q[i][0]*(C[0] - eye[0]) + Q[i][1]*(C[1] - eye[1]) + Q[i][2]*(C[2] - eye[2]) + at[i] - C[i];
    for (int r = 0; r < 3; r++) g_armB[r] = cam[r*4]*b[0] + cam[r*4 + 1]*b[1] + cam[r*4 + 2]*b[2];
    g_armsSet = true;
}
// Is the current part one of them? Its own zero point, taken back into the level, tells.
static bool armsPart() {
    if (!g_armsSet || !g_proj[0] || !g_proj[5]) return false; float v[3] = { g_c[1][3] / g_proj[0], g_c[2][3] / g_proj[5], g_c[4][3] }, p[3], best = 1e9f;
    for (int i = 0; i < 3; i++) p[i] = g_armCam[3 + i*4] + v[0]*g_armCam[i] + v[1]*g_armCam[4 + i] + v[2]*g_armCam[8 + i];
    for (int n = 0; n < g_armParts; n++) { float d[3] = { p[0] - g_armAt[n][0], p[1] - g_armAt[n][1], p[2] - g_armAt[n][2] }; best = min(best, sqrtf(d[0]*d[0] + d[1]*d[1] + d[2]*d[2])); }
    static unsigned from; if (g_inputLog && g_frame % 500 == 0 && best < 60) { static int lines; if (from != g_frame) { from = g_frame; lines = 0; } if (lines++ < 14) logf("arms: part of %u triangles at %.1f %.1f %.1f, %.2f units away, frame %u", g_prims, p[0], p[1], p[2], best, g_frame); }
    return best < 1.5f;
}
static void armsRows() {   // the current part's rows (x, y, depth, w), shifted
    float v[3][4], n[3][4]; for (int i = 0; i < 4; i++) { v[0][i] = g_c[1][i] / g_proj[0]; v[1][i] = g_c[2][i] / g_proj[5]; v[2][i] = g_c[4][i]; }
    for (int r = 0; r < 3; r++) for (int i = 0; i < 4; i++) n[r][i] = g_armA[r][0]*v[0][i] + g_armA[r][1]*v[1][i] + g_armA[r][2]*v[2][i] + (i == 3 ? g_armB[r] : 0);
    for (int i = 0; i < 4; i++) { g_c[1][i] = n[0][i] * g_proj[0]; g_c[2][i] = n[1][i] * g_proj[5]; g_c[4][i] = n[2][i]; g_c[3][i] = g_proj[10] * n[2][i]; } g_c[3][3] += g_proj[14];
}
static void testCommand() {   // testing: runs the game's own debug command from iwstereo.exec, once
    if (!g_inputLog || g_frame % 10) return; char p[MAX_PATH], s[100] = ""; sprintf_s(p, "%siwstereo.exec", g_dir); FILE* f = _fsopen(p, "r", _SH_DENYNO); if (!f) return; fgets(s, sizeof s, f); fclose(f); DeleteFileA(p);
    if (!strncmp(s, "window ", 7)) {   // opens one of the game's windows by its name in DX2UI.ini, as the security terminal does at 579CB5; "window -name" closes it
        void* name = 0; ((void*(__fastcall*)(void*, int, const char*))0x40A2D0)(&name, 0, s + 7 + (s[7] == '-')); void* all = *(void**)0xA804DC; void* w = all ? ((void*(__fastcall*)(void*, int, void*))0x69B700)(all, 0, &name) : 0;
        logf("test window '%s' %p, frame %u", s + 7, w, g_frame); if (w) __try { ((void(__fastcall*)(void*, int, void*))(s[7] == '-' ? 0x533C00 : 0x533CD0))(*(void**)(*(BYTE**)0x9ED78C + 0x1AC), 0, w); } __except (EXCEPTION_EXECUTE_HANDLER) { logf("test window: failed"); }
        return;
    }
    typedef int(__fastcall* Exec_t)(void*, int, const char*, void*); int r = ((Exec_t)0x544CA0)(*(void**)0x9ED78C, 0, s, 0); logf("test command '%s' -> %d, frame %u", s, r, g_frame);
}
static void startArms(const char* ini) {
    char v[32]; const char* names[4] = { "Forward", "Right", "Up", "LowerWithoutControllers" }; float* to[4] = { &g_grip[0], &g_grip[1], &g_grip[2], &g_armsDown };
    for (int i = 0; i < 4; i++) if (GetPrivateProfileStringA("Arms", names[i], "", v, sizeof v, ini)) *to[i] = (float)atof(v);
    g_emptyHands = GetPrivateProfileIntA("Arms", "ShowEmptyHands", 0, ini) != 0;
    g_armsOn = GetPrivateProfileIntA("Arms", "Enabled", 1, ini) != 0; logf("arms: %s, grip %.0f %.0f %.0f cm, lowered %.0f cm without controllers", g_armsOn ? "on" : "off", g_grip[0], g_grip[1], g_grip[2], g_armsDown);
}
