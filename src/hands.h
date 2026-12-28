// VR controllers. The layout is the one of the DeusExXR mod wherever the game has the same action.
//
//   readControls   (from xrNextFrame) reads sticks, buttons and hand poses through OpenXR, or from a file for testing
//   controlsFrame  (from Present) turns them into game actions, or into pointer and clicks while a menu is open
//   hInputUpdate   the game's own input update: hands the actions and the walking stick to the game
//   hLook          the game's routine that turns the view: the right hand sets where the player aims
//   handsCamera    the picture follows only the head and the turning stick, not the aim
//
// The game's actions are used directly, not keys, so the player's own key settings do not matter.
#pragma once

struct Controls { float ls[2], rs[2], lt, rt, lg, rg; bool lc, rc, x, y, a, b, menu, lrest, rrest; bool lhand, rhand; Pose left, right; };
static Controls g_ctl;                              // poses are in tracking space
static bool g_handsOn;                              // the controllers steer the game; the mouse takes over when it is moved
static float g_turnSpeed = 120, g_snapTurn = 0;     // degrees a second; degrees a push, 0 = smooth
static float g_bodyYaw;                             // the way the player's body faces: game yaw in radians, right is positive
static int g_aimRot[2]; static bool g_aimSet;       // pitch and yaw given to the game, 65536 = full circle
static float g_aimPoint[3]; static bool g_aimPointOk;   // where the crosshair is: metres from the recentred origin

enum { A_JUMP = 0, A_CROUCH = 1, A_FROB = 2, A_CREEP = 3, A_QUICKSAVE = 7, A_QUICKLOAD = 8, A_USE = 9, A_MENU = 12, A_ALTFIRE = 22, A_THROW = 23, A_MENUUP = 24, A_MENUDOWN = 25,
       A_AUG1 = 30, A_ITEM1 = 36, A_DATAVAULT = 43, A_INVENTORY = 47, A_NEXTWEAPON = 56, A_COUNT = 62 };
static bool g_want[A_COUNT], g_sent[A_COUNT]; static int g_pulse[A_COUNT]; static float g_walk[2];

// ---- reading -------------------------------------------------------------------------------------------------------------
static XrActionSet g_aset; static XrAction g_act[17]; static XrSpace g_handSpace[2]; static bool g_actionsReady;
static const struct { const char *name, *label, *path; XrActionType type; } g_actInfo[17] = {
    { "walk", "Walk", "/user/hand/left/input/thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT }, { "turn", "Turn", "/user/hand/right/input/thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT },
    { "augmentation", "Biomod on or off", "/user/hand/left/input/trigger/value", XR_ACTION_TYPE_FLOAT_INPUT }, { "fire", "Fire or use item", "/user/hand/right/input/trigger/value", XR_ACTION_TYPE_FLOAT_INPUT },
    { "augmentation_wheel", "Biomod wheel", "/user/hand/left/input/squeeze/value", XR_ACTION_TYPE_FLOAT_INPUT }, { "item_wheel", "Item wheel", "/user/hand/right/input/squeeze/value", XR_ACTION_TYPE_FLOAT_INPUT },
    { "crouch", "Crouch", "/user/hand/left/input/thumbstick/click", XR_ACTION_TYPE_BOOLEAN_INPUT }, { "alternate_fire", "Alternate fire", "/user/hand/right/input/thumbstick/click", XR_ACTION_TYPE_BOOLEAN_INPUT },
    { "inventory", "Inventory", "/user/hand/left/input/x/click", XR_ACTION_TYPE_BOOLEAN_INPUT }, { "goals", "Goals and notes", "/user/hand/left/input/y/click", XR_ACTION_TYPE_BOOLEAN_INPUT },
    { "use", "Use, open, talk", "/user/hand/right/input/a/click", XR_ACTION_TYPE_BOOLEAN_INPUT }, { "jump", "Jump", "/user/hand/right/input/b/click", XR_ACTION_TYPE_BOOLEAN_INPUT },
    { "game_menu", "Game menu", "/user/hand/left/input/menu/click", XR_ACTION_TYPE_BOOLEAN_INPUT },
    { "walk_or_run", "Walk or run", "/user/hand/left/input/thumbrest/touch", XR_ACTION_TYPE_BOOLEAN_INPUT }, { "scope", "Scope", "/user/hand/right/input/thumbrest/touch", XR_ACTION_TYPE_BOOLEAN_INPUT },
    { "left_aim", "Left hand", "/user/hand/left/input/aim/pose", XR_ACTION_TYPE_POSE_INPUT }, { "right_aim", "Right hand", "/user/hand/right/input/aim/pose", XR_ACTION_TYPE_POSE_INPUT } };

static bool startControls() {   // after the session exists, before it begins
    XrActionSetCreateInfo si = { XR_TYPE_ACTION_SET_CREATE_INFO }; strcpy_s(si.actionSetName, "game"); strcpy_s(si.localizedActionSetName, "Invisible War");
    if (!xok(xCreateActionSet(g_xi, &si, &g_aset), "controllers: action set")) return false;
    XrActionSuggestedBinding b[17];
    for (int i = 0; i < 17; i++) {
        XrActionCreateInfo ai = { XR_TYPE_ACTION_CREATE_INFO }; ai.actionType = g_actInfo[i].type; strcpy_s(ai.actionName, g_actInfo[i].name); strcpy_s(ai.localizedActionName, g_actInfo[i].label);
        if (!xok(xCreateAction(g_aset, &ai, &g_act[i]), g_actInfo[i].name)) return false;
        b[i].action = g_act[i]; if (!xok(xStringToPath(g_xi, g_actInfo[i].path, &b[i].binding), g_actInfo[i].path)) return false;
    }
    XrInteractionProfileSuggestedBinding sb = { XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING }; sb.countSuggestedBindings = 17; sb.suggestedBindings = b;
    xStringToPath(g_xi, "/interaction_profiles/oculus/touch_controller", &sb.interactionProfile); if (!xok(xSuggestInteractionProfileBindings(g_xi, &sb), "controllers: Touch layout")) return false;
    for (int i = 0; i < 2; i++) { XrActionSpaceCreateInfo ci = { XR_TYPE_ACTION_SPACE_CREATE_INFO }; ci.action = g_act[15 + i]; ci.poseInActionSpace.orientation.w = 1; if (!xok(xCreateActionSpace(g_xs, &ci, &g_handSpace[i]), "controllers: hand pose")) return false; }
    XrSessionActionSetsAttachInfo at = { XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO }; at.countActionSets = 1; at.actionSets = &g_aset;
    g_actionsReady = xok(xAttachSessionActionSets(g_xs, &at), "controllers: attaching"); logf("controllers: ready %d", g_actionsReady); return g_actionsReady;
}

static void readFakeControls() {   // testing: iwstereo.hands holds: walk x y, turn x y, 4 triggers and grips (lt rt lg rg), buttons as letters or -, right hand yaw left, pitch up (degrees)
    static DWORD at; if (GetTickCount() - at < 15) return; at = GetTickCount();
    char p[MAX_PATH], k[32] = ""; sprintf_s(p, "%siwstereo.hands", g_dir); FILE* f = _fsopen(p, "r", _SH_DENYNO); if (!f) { g_ctl = Controls(); return; }
    Controls c = {}; float yaw = 0, pitch = 0; int n = fscanf_s(f, "%f %f %f %f %f %f %f %f %31s %f %f", &c.ls[0], &c.ls[1], &c.rs[0], &c.rs[1], &c.lt, &c.rt, &c.lg, &c.rg, k, (unsigned)sizeof k, &yaw, &pitch); fclose(f); if (n != 11) return;   // half written: keep the last
    c.x = strchr(k, 'x') != 0; c.y = strchr(k, 'y') != 0; c.a = strchr(k, 'a') != 0; c.b = strchr(k, 'b') != 0; c.menu = strchr(k, 'm') != 0; c.lc = strchr(k, 'l') != 0; c.rc = strchr(k, 'r') != 0; c.lrest = strchr(k, 'q') != 0; c.rrest = strchr(k, 'p') != 0;
    float cy = cosf(yaw / 57.29578f), sy = sinf(yaw / 57.29578f), cx = cosf(pitch / 57.29578f), sx = sinf(pitch / 57.29578f), a[3][3] = { { cy, sy*sx, sy*cx }, { 0, cx, -sx }, { -sy, cy*sx, cy*cx } };
    memcpy(c.right.r, a, sizeof a); memcpy(c.left.r, a, sizeof a); c.right.p[0] = 0.2f; c.left.p[0] = -0.2f; c.right.p[1] = c.left.p[1] = -0.25f; c.right.p[2] = c.left.p[2] = -0.35f; c.lhand = true; c.rhand = !strchr(k, 'o'); g_ctl = c;   // o = the right controller is not found
}
static void readControls(XrTime when) {
    if (g_fake) { readFakeControls(); return; }
    if (!g_actionsReady || !g_xrShowing) { g_ctl = Controls(); return; }
    XrActiveActionSet as = { g_aset, XR_NULL_PATH }; XrActionsSyncInfo si = { XR_TYPE_ACTIONS_SYNC_INFO }; si.countActiveActionSets = 1; si.activeActionSets = &as;
    if (xSyncActions(g_xs, &si) != XR_SUCCESS) { g_ctl = Controls(); return; }   // not focused: a headset menu has the controllers
    Controls c = {}; XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
    float* sticks[2] = { c.ls, c.rs }; float* pulls[4] = { &c.lt, &c.rt, &c.lg, &c.rg }; bool* buttons[9] = { &c.lc, &c.rc, &c.x, &c.y, &c.a, &c.b, &c.menu, &c.lrest, &c.rrest };
    for (int i = 0; i < 2; i++) { gi.action = g_act[i]; XrActionStateVector2f s = { XR_TYPE_ACTION_STATE_VECTOR2F }; if (XR_SUCCEEDED(xGetActionStateVector2f(g_xs, &gi, &s)) && s.isActive) { sticks[i][0] = s.currentState.x; sticks[i][1] = s.currentState.y; } }
    for (int i = 0; i < 4; i++) { gi.action = g_act[2 + i]; XrActionStateFloat s = { XR_TYPE_ACTION_STATE_FLOAT }; if (XR_SUCCEEDED(xGetActionStateFloat(g_xs, &gi, &s)) && s.isActive) *pulls[i] = s.currentState; }
    for (int i = 0; i < 9; i++) { gi.action = g_act[6 + i]; XrActionStateBoolean s = { XR_TYPE_ACTION_STATE_BOOLEAN }; if (XR_SUCCEEDED(xGetActionStateBoolean(g_xs, &gi, &s)) && s.isActive) *buttons[i] = s.currentState != 0; }
    for (int i = 0; i < 2; i++) {
        XrSpaceLocation l = { XR_TYPE_SPACE_LOCATION }; const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
        if (XR_FAILED(xLocateSpace(g_handSpace[i], g_xLocal, when, &l)) || (l.locationFlags & need) != need) continue;
        Pose& o = i ? c.right : c.left; toMatrix(l.pose.orientation, o.r); o.p[0] = l.pose.position.x; o.p[1] = l.pose.position.y; o.p[2] = l.pose.position.z; (i ? c.rhand : c.lhand) = true;
    }
    static bool seen; if (!seen && c.rhand) { seen = true; logf("controllers: right hand found at frame %u", g_frame); }
    g_ctl = c;
}

// ---- where the hands point -----------------------------------------------------------------------------------------------
static void toPlayer(const Pose& n, float pos[3], float dir[3]) {   // the same recentring as the head's
    float c = cosf(g_yaw0), s = sinf(g_yaw0), d[3] = { n.p[0] - g_pos0[0], n.p[1] - g_pos0[1], n.p[2] - g_pos0[2] }, f[3] = { -n.r[0][2], -n.r[1][2], -n.r[2][2] };
    pos[0] = c*d[0] - s*d[2]; pos[1] = d[1]; pos[2] = s*d[0] + c*d[2]; dir[0] = c*f[0] - s*f[2]; dir[1] = f[1]; dir[2] = s*f[0] + c*f[2];
}
static float leftOf(const float d[3]) { return atan2f(-d[0], -d[2]); }
static float upOf(const float d[3]) { return atan2f(d[1], sqrtf(d[0]*d[0] + d[2]*d[2])); }
static float around(float a) { while (a > 3.14159265f) a -= 6.28318531f; while (a < -3.14159265f) a += 6.28318531f; return a; }

static bool g_aimHeld;   // a wheel is open: tilting the hand chooses, so the aim stays
static void updateAim() {
    if (g_aimHeld || !g_ctl.rhand || !g_headValid) return;
    float p[3], d[3]; toPlayer(g_ctl.right, p, d);
    for (int i = 0; i < 3; i++) g_aimPoint[i] = p[i] + 8 * d[i];   // shots leave from the player's eyes: aim them at the point 8 m along the hand's direction
    g_aimPointOk = true;
}

// ---- the game's side -----------------------------------------------------------------------------------------------------
typedef void(__fastcall* Update_t)(BYTE*, int, float); typedef void(__fastcall* Dispatch_t)(BYTE*, int, float, int, int);   // value, action, 1 = pressed or 3 = released
 typedef bool(__fastcall* IsDown_t)(BYTE*, int, int); typedef void(__fastcall* Look_t)(void*, int, BYTE*, float, float*, float*);
static Update_t oInputUpdate; static IsDown_t oIsDown; static Look_t oLook; static const Dispatch_t dispatchAction = (Dispatch_t)0x6A2240; static BYTE* const g_input = (BYTE*)0xA80500;

static bool __fastcall hIsDown(BYTE* self, int, int id) { return (id >= 0 && id < A_COUNT && g_sent[id]) || oIsDown(self, 0, id); }
static void testCommand(); static bool handInLevel(float at[3], float axes[3][3]);
static void __fastcall hInputUpdate(BYTE* self, int, float dt) {
    if (self == g_input) testCommand();
    oInputUpdate(self, 0, dt); if (self != g_input) return;
    for (int i = 0; i < A_COUNT; i++) {
        bool on = g_want[i]; if (g_pulse[i] > 0) { on = g_pulse[i] > 2; g_pulse[i]--; }
        if (on != g_sent[i]) { g_sent[i] = on; dispatchAction(self, 0, on ? 1.0f : 0.0f, i, on ? 1 : 3); if (g_inputLog) logf("controllers: action %d %s, frame %u", i, on ? "on" : "off", g_frame); }
    }
    if (!g_walk[0] && !g_walk[1]) return;
    // The game walks relative to the aim; the stick is meant relative to the head.
    float turn = 0; if (g_handsOn && g_aimSet && g_headValid) turn = g_bodyYaw - atan2f(g_head.r[0][2], g_head.r[2][2]) - g_aimRot[1] * (6.28318531f / 65536);
    float c = cosf(turn), s = sinf(turn), fwd = g_walk[1]*c - g_walk[0]*s, right = g_walk[1]*s + g_walk[0]*c;
    float* analog = (float*)(self + 0x608); analog[0] = max(-1.0f, min(1.0f, analog[0] + fwd)); analog[1] = max(-1.0f, min(1.0f, analog[1] + right));
}

// How far the aim goes before it hits something, with the game's own line test (used the same way at 513826).
static float g_eyeAt[3]; static bool g_eyeOk;   // the player's eyes in the level, from the camera
static float traceAim(const int rot[2]) {
    typedef void*(__cdecl* Level_t)(); typedef void*(__fastcall* HitInit_t)(void*); typedef bool(__fastcall* Line_t)(void*, int, const float*, const float*, int, void*, int, int);
    const float most = 100 * g_unitsPerMeter; if (!g_eyeOk) return 8; void* level = ((Level_t)0x5AAB70)(); if (!level) return 8;
    float p = rot[0] * (6.28318531f / 65536), y = rot[1] * (6.28318531f / 65536), f[3] = { cosf(p)*cosf(y), cosf(p)*sinf(y), sinf(p) }, a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = g_eyeAt[i] + f[i] * 0.3f * g_unitsPerMeter; b[i] = a[i] + f[i] * most; }
    alignas(16) float hit[128] = {}; ((HitInit_t)0x508900)(hit); if (!((Line_t)0x5A8110)(level, 0, a, b, 3, hit, 0, 0)) return 100;
    float d = 0; for (int i = 0; i < 3; i++) d += (hit[i] - g_eyeAt[i]) * f[i]; d /= g_unitsPerMeter; return d > 0.3f && d < 100 ? d : 8;
}

// Mouse buttons for menus. The game reads them from DirectInput here, so they are handed to its engine in the same way.
typedef void(__fastcall* Poll_t)(BYTE*, int, int); typedef void(__fastcall* Key_t)(void*, int, void*, int, int, float); static Poll_t oPoll; static bool g_mouseWant[2], g_mouseSent[2];
static void __fastcall hPoll(BYTE* view, int, int reset) {
    oPoll(view, 0, reset);
    for (int i = 0; i < 2; i++) if (g_mouseWant[i] != g_mouseSent[i]) {
        BYTE* client = *(BYTE**)(view + 0x18); void* engine = client ? *(void**)(client + 0x2C) : 0; if (!engine) return;
        g_mouseSent[i] = g_mouseWant[i]; if (g_inputLog) logf("controllers: menu button %d %s, frame %u", i + 1, g_mouseSent[i] ? "down" : "up", g_frame);
        (*(Key_t**)engine)[0x90 / 4](engine, 0, view, i + 1, g_mouseSent[i] ? 1 : 3, 0);
    }
}

// Movies: the logos at the start and the story movies. Both players show their pictures through this routine and stop when the
// movie says it has ended, so that is what a button makes it say. Moving pictures on screens in the level come from elsewhere.
typedef bool(__fastcall* MoviePicture_t)(BYTE*); static MoviePicture_t oMoviePicture; static DWORD g_movieAt, g_movieSince; static bool g_skipMovie;
static bool moviePlaying() { return g_movieAt && GetTickCount() - g_movieAt < 300; }
static bool __fastcall hMoviePicture(BYTE* movie) {
    DWORD from = (DWORD)_ReturnAddress(); if (from != 0x6C02FB && from != 0x7197B7) return oMoviePicture(movie);
    static BYTE* last; if (!moviePlaying() || movie != last) { last = movie; g_movieSince = GetTickCount(); g_skipMovie = false; logf("movie: started (%s), frame %u", from == 0x7197B7 ? "logo" : "story", g_frame); }
    g_movieAt = GetTickCount(); if (g_skipMovie) { g_skipMovie = false; movie[4] = 1; logf("movie: skipped after %.1f s, frame %u", (g_movieAt - g_movieSince) / 1000.0f, g_frame); }
    return oMoviePicture(movie);
}

static float g_aimDist = 8; static float g_turnBy;   // radians to turn the body, collected since the last game update
static void __fastcall hLook(void* self, int, BYTE* who, float dt, float* yaw, float* pitch) {
    oLook(self, 0, who, dt, yaw, pitch); if (!who) return; int* rot = (int*)(who + 0x38);
    if (g_handsOn && (fabsf(*yaw) > 500 || fabsf(*pitch) > 500)) {   // the mouse was really moved: it takes over, looking where the body faces
        g_handsOn = false; if (g_aimSet) { rot[0] = 0; rot[1] = (int)(g_bodyYaw * (65536 / 6.28318531f)) & 0xFFFF; } g_aimSet = false; logf("controllers: the mouse takes over, frame %u", g_frame); return;
    }
    if (!g_handsOn || g_pointerShown || !g_headValid) return;
    if (!g_aimSet) g_bodyYaw = rot[1] * (6.28318531f / 65536);
    else { float moved = around((rot[1] - g_aimRot[1]) * (6.28318531f / 65536)); if (fabsf(moved) > 0.05f) { g_bodyYaw += moved; logf("controllers: the game turned the player by %.1f degrees, frame %u", moved * 57.3f, g_frame); } }   // new level, teleport, scripted turn
    g_bodyYaw = around(g_bodyYaw + g_turnBy); g_turnBy = 0; updateAim(); if (!g_aimPointOk) return;
    float up = max(-1.5f, min(1.5f, upOf(g_aimPoint))), left = leftOf(g_aimPoint);
    g_aimRot[0] = (int)(up * (65536 / 6.28318531f)) & 0xFFFC; g_aimRot[1] = (int)(around(g_bodyYaw - left) * (65536 / 6.28318531f)) & 0xFFFC; g_aimSet = true;
    rot[0] = g_aimRot[0]; rot[1] = g_aimRot[1]; *yaw = *pitch = 0; g_aimDist = traceAim(g_aimRot);
    if (g_inputLog && g_frame % 100 == 0) logf("controllers: aim %.1f up %.1f right, body %.1f, hits after %.2f m, eyes %.0f %.0f %.0f, frame %u", up * 57.3f, around(-left) * 57.3f, g_bodyYaw * 57.3f, g_aimDist, g_eyeAt[0], g_eyeAt[1], g_eyeAt[2], g_frame);
}

// The game's camera looks along the aim. Take the aim out again, so that only the head and the turning stick move the picture.
// Cutscene and security cameras look somewhere else and are left alone.
static bool handsCamera(float* m) {
    if (!g_handsOn || !g_aimSet) return false;
    float p = g_aimRot[0] * (6.28318531f / 65536), y = g_aimRot[1] * (6.28318531f / 65536), f[3] = { cosf(p)*cosf(y), cosf(p)*sinf(y), sinf(p) };
    bool mine = f[0]*m[8] + f[1]*m[9] + f[2]*m[10] > 0.9f; static bool was = true; if (mine != was) { was = mine; logf("controllers: the picture is %s, frame %u", mine ? "the player's view" : "another camera", g_frame); }
    if (!mine) return false; memcpy(g_eyeAt, m + 12, sizeof g_eyeAt); g_eyeOk = true;
    float c = cosf(g_bodyYaw), s = sinf(g_bodyYaw), b[12] = { -s, c, 0, 0, 0, 0, 1, 0, c, s, 0, 0 }; for (int r = 0; r < 3; r++) for (int i = 0; i < 3; i++) m[r*4 + i] = b[r*4 + i]; return true;
}

// ---- windows without a pointer -------------------------------------------------------------------------------------------
// Conversations, saving, loading and security terminals are worked with keys and never show the game's pointer.
enum { W_TALK, W_CHOICE, W_TERMINAL, W_SAVE, W_LOAD, W_COUNT }; static bool g_windowOpen[W_COUNT];
// The answers in a conversation: the game always starts them at the left margin of their window, so the text is measured as it
// is drawn and the margin set to have it in the middle. The game places its own click areas by the same margin.
static struct { float lo, hi; UINT prims, was; bool placed; int wait; } g_answers = { 1e9f, -1e9f };
static void measureAnswers(IDirect3DDevice9* dev, UINT first, UINT count, UINT prims) {
    IDirect3DVertexBuffer9* vb = 0; UINT off = 0, stride = 0; BYTE* v = 0; dev->GetStreamSource(0, &vb, &off, &stride); if (!vb) return;
    if (stride >= 16 && SUCCEEDED(vb->Lock(off + first * stride, count * stride, (void**)&v, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE))) {
        for (UINT i = 0; i < count; i++) { float x = *(float*)(v + i * stride); if (x > -1e5f && x < 1e5f) { g_answers.lo = min(g_answers.lo, x); g_answers.hi = max(g_answers.hi, x); } } vb->Unlock(); g_answers.prims += prims;
    }
    vb->Release();
}
static void placeAnswers(BYTE* window, bool open) {   // once per frame
    static float margin; static BYTE* had; float* now = (float*)(window + 0x170); auto& a = g_answers;   // the left margin, from TextDistanceFromBorderX
    if (window != had) { had = window; margin = *now; }
    if (!open) { if (a.was) *now = margin; a.was = 0; a.placed = false; a.wait = 0; }
    else if (a.prims && a.prims != a.was) { if (a.was) *now = margin; a.placed = a.was != 0 ? false : a.placed; a.was = a.prims; a.wait = 0; }   // other answers: measure them at the normal margin first
    else if (a.prims && !a.placed && a.lo > 1) {
        float to = (g_gameW - (a.hi - a.lo)) / 2 - 8; if (to > a.lo) *now *= to / a.lo; a.placed = true;
        logf("answers: text from %.0f to %.0f of %u, margin %.4f to %.4f, frame %u", a.lo, a.hi, g_gameW, margin, *now, g_frame);
    } else if (!a.placed) a.wait++;
    a.lo = 1e9f; a.hi = -1e9f; a.prims = 0;
}
static void lookAtWindows() {
    static const char* const names[W_COUNT] = { "CinematicWindow", "CinematicChoiceWindow", "SecurityTerminalWindow", "SaveHUD", "LoadHUD" }; static void* made[W_COUNT];   // the game's own text objects
    void* all = *(void**)0xA804DC; if (!all) { memset(g_windowOpen, 0, sizeof g_windowOpen); return; }
    for (int i = 0; i < W_COUNT; i++) {
        if (!made[i]) ((void*(__fastcall*)(void*, int, const char*))0x40A2D0)(&made[i], 0, names[i]);
        BYTE* w = (BYTE*)((void*(__fastcall*)(void*, int, void*))0x69B700)(all, 0, &made[i]); bool open = w && (*(bool(__fastcall***)(void*))w)[0xB8 / 4](w);
        if (open != g_windowOpen[i]) { g_windowOpen[i] = open; logf("window: %s %s, frame %u", names[i], open ? "open" : "closed", g_frame); }
        if (i == W_CHOICE && w) placeAnswers(w, open);
    }
    g_listOpen = g_windowOpen[W_TERMINAL] || g_windowOpen[W_SAVE] || g_windowOpen[W_LOAD];
}
static bool talking() { return g_windowOpen[W_TALK] || g_windowOpen[W_CHOICE]; }
static bool keyWindow() { return !g_pointerShown && (g_listOpen || talking()); }
// ---- wheels --------------------------------------------------------------------------------------------------------------
static int g_wheel, g_wheelAt = -1, g_augSel; static float g_wheelFrom[2]; static DWORD g_wheelTime;   // 1 = biomods, 2 = items; slot under the choice
static void openWheel(int kind) { g_wheel = kind; g_wheelAt = kind == 1 ? g_augSel : -1; float p[3], d[3]; toPlayer(kind == 1 ? g_ctl.left : g_ctl.right, p, d); g_wheelFrom[0] = leftOf(d); g_wheelFrom[1] = upOf(d); g_aimHeld = kind == 2; }
static void turnWheel() {   // the right stick chooses, or tilting the hand that opened the wheel
    float x = g_ctl.rs[0], y = g_ctl.rs[1]; bool any = x*x + y*y > 0.36f;
    if (!any && (g_wheel == 1 ? g_ctl.lhand : g_ctl.rhand)) { float p[3], d[3]; toPlayer(g_wheel == 1 ? g_ctl.left : g_ctl.right, p, d); x = -around(leftOf(d) - g_wheelFrom[0]); y = upOf(d) - g_wheelFrom[1]; any = x*x + y*y > 0.02f; }   // 8 degrees
    if (any) { float a = atan2f(x, y); if (a < 0) a += 6.28318531f; g_wheelAt = (int)(a / 6.28318531f * 6 + 0.5f) % 6; }
}
static void closeWheel(bool take) {
    if (take && g_wheelAt >= 0) { if (g_wheel == 1) g_augSel = g_wheelAt; else g_pulse[A_ITEM1 + g_wheelAt] = 6; if (g_inputLog) logf("controllers: wheel %d chose slot %d", g_wheel, g_wheelAt + 1); }
    g_wheel = 0; g_aimHeld = false;
}

// ---- once per picture ----------------------------------------------------------------------------------------------------
struct Button { bool now, was, dead; DWORD since; bool down() const { return now && !was; } bool up() const { return !now && was; } DWORD held() const { return GetTickCount() - since; } };
enum { B_LT, B_RT, B_LG, B_RG, B_LC, B_RC, B_X, B_Y, B_A, B_B, B_MENU, B_LREST, B_RREST, B_COUNT }; static Button g_btn[B_COUNT];
static bool doubleTap(const Button& b, DWORD& last) { if (!b.down()) return false; DWORD t = GetTickCount(); bool twice = t - last < 400; last = twice ? 0 : t; return twice; }
static void postKey(UINT vk) { UINT sc = MapVirtualKeyA(vk, 0); PostMessageA(g_wnd, WM_KEYDOWN, vk, 1 | sc << 16); PostMessageA(g_wnd, WM_KEYUP, vk, 0xC0000001 | sc << 16); }

static void menuPointer() {   // the hand's ray on the panel -> the game's pointer
    // Always the right hand; the left one only while the right controller has been missing for a second.
    static DWORD rightAt; static int hand = 1; if (g_ctl.rhand || !rightAt) rightAt = GetTickCount(); int use = GetTickCount() - rightAt > 1000 && g_ctl.lhand ? 0 : 1;
    if (use != hand) { hand = use; logf("controllers: the %s hand moves the pointer, frame %u", hand ? "right" : "left", g_frame); }
    static LPARAM at; RECT r = {}; GetClientRect(g_wnd, &r); if (r.right <= 0 || r.bottom <= 0) return;
    if (g_menuPlaced && (hand ? g_ctl.rhand : g_ctl.lhand)) {
        float p[3], d[3]; toPlayer(hand ? g_ctl.right : g_ctl.left, p, d); float c = cosf(g_menuYaw), s = sinf(g_menuYaw), q[3] = { p[0] - g_menuPos[0], p[1] - g_menuPos[1], p[2] - g_menuPos[2] };
        float P[3] = { c*q[0] - s*q[2], q[1], s*q[0] + c*q[2] }, V[3] = { c*d[0] - s*d[2], d[1], s*d[0] + c*d[2] }, D = flatDist();
        if (V[2] < -0.05f) {
            float t = (-D - P[2]) / V[2], u = ((P[0] + t*V[0]) * g_menuProj[0] / D + 1) / 2, v = (1 - (P[1] + t*V[1]) * g_menuProj[1] / D) / 2;
            int x = (int)(max(0.0f, min(0.999f, u)) * r.right), y = (int)(max(0.0f, min(0.999f, v)) * r.bottom);
            if (abs(x - (short)LOWORD(at)) + abs(y - (short)HIWORD(at)) > 1) { at = MAKELPARAM(x, y); PostMessageA(g_wnd, WM_MOUSEMOVE, 0, at); }
        }
    }
    g_mouseWant[0] = g_btn[B_LT].now || g_btn[B_RT].now; g_mouseWant[1] = g_btn[B_RG].now;
    if (g_btn[B_LT].down() || g_btn[B_RT].down()) PostMessageA(g_wnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
    if (g_btn[B_LT].up() || g_btn[B_RT].up()) PostMessageA(g_wnd, WM_LBUTTONUP, 0, at);
    if (g_btn[B_RG].down()) PostMessageA(g_wnd, WM_RBUTTONDOWN, MK_RBUTTON, at); if (g_btn[B_RG].up()) PostMessageA(g_wnd, WM_RBUTTONUP, 0, at);
}

// Up or down with a stick in a list: one step per push, and more only while it is held.
static void listStick(float y) {
    static DWORD next; static bool held; DWORD t = GetTickCount(); if (fabsf(y) < 0.4f) { held = false; return; } if (fabsf(y) < 0.6f || (held && (int)(t - next) < 0)) return;
    next = t + (held ? 200 : 600); held = true; g_pulse[y > 0 ? A_MENUUP : A_MENUDOWN] = 4;
}
static void controlsFrame() {
    if (!g_xrReady || !g_wnd || !oInputUpdate) return; lookAtWindows();
    const Controls& c = g_ctl; bool raw[B_COUNT] = { c.lt > (g_btn[B_LT].now ? 0.4f : 0.55f), c.rt > (g_btn[B_RT].now ? 0.4f : 0.55f), c.lg > (g_btn[B_LG].now ? 0.4f : 0.55f), c.rg > (g_btn[B_RG].now ? 0.4f : 0.55f), c.lc, c.rc, c.x, c.y, c.a, c.b, c.menu, c.lrest, c.rrest };
    static int stateWas; bool movie = moviePlaying(), menu = g_pointerShown && !movie; int state = movie ? 2 : menu ? 1 : keyWindow() ? 3 : 0; bool changed = state != stateWas; stateWas = state; bool any = false; DWORD t = GetTickCount();
    for (int i = 0; i < B_COUNT; i++) {   // a button still held when a menu opens or closes does nothing until it is let go
        Button& b = g_btn[i]; if (!raw[i]) b.dead = false; else if (changed) b.dead = true;
        b.was = b.now; b.now = raw[i] && !b.dead; if (b.now != b.was) b.since = t; if (i < B_LREST) any |= b.now;
    }
    bool stick = fabsf(c.ls[0]) + fabsf(c.ls[1]) > 0.5f || fabsf(c.rs[0]) + fabsf(c.rs[1]) > 0.5f;
    if (!g_handsOn && c.rhand && (any || stick)) { g_handsOn = true; g_aimSet = false; logf("controllers: they steer the game, frame %u", g_frame); }
    memset(g_want, 0, sizeof g_want); g_walk[0] = g_walk[1] = 0; static LARGE_INTEGER f, last; LARGE_INTEGER q; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&q); float dt = last.QuadPart ? (float)(q.QuadPart - last.QuadPart) / f.QuadPart : 0; last = q; dt = min(dt, 0.1f);
    static bool g_creep, longX, longY, snapped, threw; static DWORD tapL, tapR, pushed;
    if (!menu) g_mouseWant[0] = g_mouseWant[1] = false;
    if (movie) {   // A, B, X, Y, the menu button or a trigger skips it
        static const int skip[] = { B_A, B_B, B_X, B_Y, B_MENU, B_LT, B_RT }; for (int i : skip) if (g_btn[i].down() && t - g_movieSince > 500) g_skipMovie = true;
        if (g_wheel) closeWheel(false); g_turnBy = 0; longX = longY = true; return;
    }
    if (!g_handsOn) return;
    if (menu) {
        if (g_wheel) closeWheel(false); g_turnBy = 0; menuPointer(); longX = longY = true;   // letting go of X or Y after the menu opened does nothing more
        if (g_btn[B_X].down() || g_btn[B_Y].down() || (g_btn[B_B].down() && !talking()) || g_btn[B_LG].down() || g_btn[B_MENU].down()) postKey(VK_ESCAPE);
        if (g_btn[B_A].down() || (talking() && (g_btn[B_B].down() || g_btn[B_RC].down()))) postKey(VK_RETURN);   // answers: jump and the stick click confirm too, as in DeusExXR
        listStick(c.rs[1]);
        return;
    }
    if (state == 3) {   // a conversation, or a list without a pointer: A or the trigger goes on, B goes back, a stick moves the choice
        if (g_wheel) closeWheel(false); g_turnBy = 0; g_aimHeld = longX = longY = threw = snapped = true;
        if (g_btn[B_A].down() || g_btn[B_RT].down() || (talking() && g_btn[B_B].down())) postKey(VK_RETURN);
        if ((g_btn[B_B].down() && !talking()) || g_btn[B_MENU].down() || (g_listOpen && (g_btn[B_X].down() || g_btn[B_Y].down()))) postKey(VK_ESCAPE);
        listStick(fabsf(c.rs[1]) > fabsf(c.ls[1]) ? c.rs[1] : c.ls[1]);
        return;
    }
    if (!g_wheel) g_aimHeld = false;
    // Walking: a dead zone, then the full analogue range.
    float len = sqrtf(c.ls[0]*c.ls[0] + c.ls[1]*c.ls[1]); if (len > 0.15f) { float k = min(1.0f, (len - 0.15f) / 0.8f) / len; g_walk[0] = c.ls[0] * k; g_walk[1] = c.ls[1] * k; }
    if (doubleTap(g_btn[B_LREST], tapL)) g_creep = !g_creep; g_want[A_CREEP] = g_creep;
    g_want[A_CROUCH] = g_btn[B_LC].now; g_want[A_FROB] = g_btn[B_A].now; g_want[A_JUMP] = g_btn[B_B].now; g_want[A_MENU] = g_btn[B_MENU].now;
    g_want[A_ALTFIRE] = g_btn[B_RC].now; if (doubleTap(g_btn[B_RREST], tapR)) g_pulse[A_ALTFIRE] = 6;
    // X and Y: a tap opens a screen, holding loads or saves.
    if (g_btn[B_X].down()) longX = false; if (g_btn[B_X].now && !longX && g_btn[B_X].held() > 1000) { longX = true; g_pulse[A_QUICKLOAD] = 6; } if (g_btn[B_X].up() && !longX) g_pulse[A_INVENTORY] = 6;
    if (g_btn[B_Y].down()) longY = false; if (g_btn[B_Y].now && !longY && g_btn[B_Y].held() > 600) { longY = true; g_pulse[A_QUICKSAVE] = 6; } if (g_btn[B_Y].up() && !longY) g_pulse[A_DATAVAULT] = 6;
    // Wheels: hold a grip, choose, let go. A short squeeze of the right grip changes weapon (this game has no reloading).
    if (!g_wheel && g_btn[B_LG].now && g_btn[B_LG].held() > 200) openWheel(1);
    if (!g_wheel && g_btn[B_RG].now && g_btn[B_RG].held() > 250) openWheel(2);
    if (g_btn[B_RG].up() && !g_wheel) g_pulse[A_NEXTWEAPON] = 6;
    if (g_wheel) { turnWheel(); if (!(g_wheel == 1 ? g_btn[B_LG].now : g_btn[B_RG].now)) closeWheel(true); g_turnBy = 0; threw = snapped = true; return; }
    g_want[A_USE] = g_btn[B_RT].now; g_want[A_AUG1 + g_augSel] = g_btn[B_LT].now;
    float x = c.rs[0], y = c.rs[1]; if (x*x + y*y < 0.04f) snapped = threw = false;
    if (fabsf(x) > 0.2f && fabsf(x) > fabsf(y)) { if (g_snapTurn > 0) { if (!snapped && fabsf(x) > 0.6f) { snapped = true; g_turnBy += (x > 0 ? 1 : -1) * g_snapTurn / 57.29578f; } } else g_turnBy += (x > 0 ? 1 : -1) * (fabsf(x) - 0.2f) / 0.8f * g_turnSpeed / 57.29578f * dt; threw = true; }
    if (y < 0.9f || fabsf(x) > 0.35f || g_btn[B_RT].now) pushed = t; else if (!threw && t - pushed > 500) { threw = true; g_pulse[A_THROW] = 6; }   // fully up for half a second
}

// ---- pictures: crosshair and wheels --------------------------------------------------------------------------------------
static IDirect3DTexture9 *g_dotTex, *g_wheelTex; static int g_wheelShown = -1;
static IDirect3DTexture9* paint(IDirect3DDevice9* dev, IDirect3DTexture9* t, int size, void (*draw)(HDC, int), int glass) {   // Windows drawing -> texture; black is see-through, "glass" is the least opacity inside the circle
    if (!t && FAILED(dev->CreateTexture(size, size, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t, 0))) return 0;
    BITMAPINFO bi = {}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), size, -size, 1, 32 }; DWORD* px = 0; HDC dc = CreateCompatibleDC(0); HBITMAP bm = CreateDIBSection(dc, &bi, 0, (void**)&px, 0, 0); if (!bm) { DeleteDC(dc); return t; }
    HGDIOBJ old = SelectObject(dc, bm); draw(dc, size); GdiFlush(); D3DLOCKED_RECT l;
    if (SUCCEEDED(t->LockRect(0, &l, 0, D3DLOCK_DISCARD))) {
        for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) { DWORD c = px[y*size + x] & 0xFFFFFF; int m = max(max((int)(c & 255), (int)(c >> 8 & 255)), (int)(c >> 16)); float dx = x - size*0.5f, dy = y - size*0.5f; if (dx*dx + dy*dy < size*size*0.235f) m = max(m, glass); ((DWORD*)((BYTE*)l.pBits + y * l.Pitch))[x] = c | m << 24; }
        t->UnlockRect(0);
    }
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc); return t;
}
static void drawDot(HDC dc, int n) { HGDIOBJ b = SelectObject(dc, GetStockObject(NULL_BRUSH)); HPEN p = CreatePen(PS_SOLID, 3, RGB(90, 200, 255)); HGDIOBJ o = SelectObject(dc, p); Ellipse(dc, 6, 6, n - 6, n - 6); SelectObject(dc, o); DeleteObject(p); SelectObject(dc, GetStockObject(WHITE_BRUSH)); Ellipse(dc, n/2 - 4, n/2 - 4, n/2 + 5, n/2 + 5); SelectObject(dc, b); }
static void drawWheelPicture(HDC dc, int n) {
    SetBkMode(dc, TRANSPARENT); SetTextAlign(dc, TA_CENTER | TA_BASELINE); HFONT big = CreateFontA(-n/9, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Arial"), small_ = CreateFontA(-n/20, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Arial");
    HGDIOBJ of = SelectObject(dc, big), op = SelectObject(dc, GetStockObject(NULL_PEN)); float R = n * 0.35f;
    for (int i = 0; i < 6; i++) {
        float a = i * 1.04719755f; int x = (int)(n/2 + R * sinf(a)), y = (int)(n/2 - R * cosf(a)), r = n / 9; bool on = i == g_wheelAt;
        HBRUSH b = CreateSolidBrush(on ? RGB(40, 150, 220) : RGB(16, 44, 66)); HGDIOBJ ob = SelectObject(dc, b); Ellipse(dc, x - r, y - r, x + r, y + r); SelectObject(dc, ob); DeleteObject(b);
        char s[2] = { (char)('1' + i), 0 }; SetTextColor(dc, on ? RGB(255, 255, 255) : RGB(130, 190, 225)); TextOutA(dc, x, y + n/25, s, 1);
    }
    SelectObject(dc, small_); SetTextColor(dc, RGB(190, 225, 245)); const char* s = g_wheel == 1 ? "Biomods" : "Items"; TextOutA(dc, n/2, n/2 + n/60, s, (int)strlen(s));
    SelectObject(dc, of); SelectObject(dc, op); DeleteObject(big); DeleteObject(small_);
}
// A flat square facing the player at a place given from the head (right, up, back in metres).
static void headQuad(IDirect3DDevice9* dev, IDirect3DTexture9* t, const float at[3], float half) {
    if (!t) return;
    overlay(dev, t, [&] {
        for (int eye = 0; eye < 2; eye++) {
            const EyeView& e = g_eye[eye]; float d = -(at[2] - e.off[2]); if (d < 0.1f) continue; D3DVIEWPORT9 v = { eye * g_eyeW, 0, g_eyeW, g_eyeH, 0, 1 }; dev->SetViewport(&v);
            struct { float x, y, z, w, u, v; } q[4];
            for (int i = 0; i < 4; i++) {
                float X = (at[0] - e.off[0] + (i & 1 ? half : -half)) / d, Y = (at[1] - e.off[1] + (i & 2 ? -half : half)) / d;
                q[i].x = eye * g_eyeW + (X - e.l) / (e.r - e.l) * g_eyeW; q[i].y = (e.t - Y) / (e.t - e.b) * g_eyeH; q[i].z = 0; q[i].w = 1; q[i].u = (float)(i & 1); q[i].v = (float)(i >> 1);
            }
            dev->SetVertexShader(0); dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1); dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof q[0]);
        }
    });
}
static bool handsAim() { return g_handsOn && g_aimSet && !g_pointerShown && !keyWindow(); }
static void drawHands(IDirect3DDevice9* dev) {
    if (!g_xrReady || !g_handsOn || !g_headValid || g_pointerShown || !g_cameraUsed || keyWindow()) return;
    if (g_wheel) { int key = g_wheel * 16 + g_wheelAt; if (key != g_wheelShown || !g_wheelTex) { g_wheelShown = key; g_wheelTex = paint(dev, g_wheelTex, 512, drawWheelPicture, 150); } const float at[3] = { 0, -0.05f, -2 }; headQuad(dev, g_wheelTex, at, 0.42f); return; }
    if (g_inputLog && g_dotTex && g_ctl.rhand) {   // testing: marks the real hand
        float p[3], q[3]; toPlayer(g_ctl.right, p, q); float e[3] = { p[0] - g_head.p[0], p[1] - g_head.p[1], p[2] - g_head.p[2] }, h[3]; for (int k = 0; k < 3; k++) h[k] = g_head.r[0][k]*e[0] + g_head.r[1][k]*e[1] + g_head.r[2][k]*e[2]; headQuad(dev, g_dotTex, h, 0.03f);
    }
    if (!g_aimSet || !g_aimPointOk) return;
    if (!g_dotTex) g_dotTex = paint(dev, 0, 64, drawDot, 0);
    float far_ = g_aimDist / sqrtf(g_aimPoint[0]*g_aimPoint[0] + g_aimPoint[1]*g_aimPoint[1] + g_aimPoint[2]*g_aimPoint[2]);   // on the surface it points at
    float d[3] = { g_aimPoint[0]*far_ - g_head.p[0], g_aimPoint[1]*far_ - g_head.p[1], g_aimPoint[2]*far_ - g_head.p[2] }, h[3]; for (int k = 0; k < 3; k++) h[k] = g_head.r[0][k]*d[0] + g_head.r[1][k]*d[1] + g_head.r[2][k]*d[2];
    headQuad(dev, g_dotTex, h, 0.012f * max(0.4f, -h[2]));   // always the same apparent size
}

// ---- start ---------------------------------------------------------------------------------------------------------------
static void* detour(DWORD at, const BYTE* want, int n, void* to) {   // n whole instructions' bytes, at least 5, position independent
    BYTE* t = (BYTE*)at; if (IsBadReadPtr(t, n) || memcmp(t, want, n)) return 0; BYTE* tr = (BYTE*)VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!tr) return 0;
    memcpy(tr, t, n); tr[n] = 0xE9; *(int*)(tr + n + 1) = (int)((t + n) - (tr + n + 5)); DWORD old; VirtualProtect(t, n, PAGE_EXECUTE_READWRITE, &old);
    t[0] = 0xE9; *(int*)(t + 1) = (int)((BYTE*)to - (t + 5)); for (int i = 5; i < n; i++) t[i] = 0x90; VirtualProtect(t, n, old, &old); FlushInstructionCache(GetCurrentProcess(), t, n); return tr;
}
static void startHands(const char* ini) {   // only after the camera hook has recognised the game version
    char v[32]; GetPrivateProfileStringA("Controllers", "TurnSpeed", "120", v, sizeof v, ini); g_turnSpeed = max(10.0f, min(360.0f, (float)atof(v))); GetPrivateProfileStringA("Controllers", "SnapTurn", "0", v, sizeof v, ini); g_snapTurn = max(0.0f, min(90.0f, (float)atof(v)));
    if (!GetPrivateProfileIntA("Controllers", "Enabled", 1, ini)) { logf("controllers: turned off in the settings"); return; }
    static const BYTE down[7] = { 0x8B, 0x44, 0x24, 0x04, 0x8D, 0x04, 0x40 }, look[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 }, poll[6] = { 0x81, 0xEC, 0x1C, 0x02, 0x00, 0x00 }, disp[6] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x14 };
    static const BYTE upd[6] = { 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x04 }; if (IsBadReadPtr((void*)0x6A2240, 6) || memcmp((void*)0x6A2240, disp, 6)) { logf("controllers: the input code is not as expected, controllers are off"); return; }
    oIsDown = (IsDown_t)detour(0x6A2220, down, 7, (void*)&hIsDown); oLook = (Look_t)detour(0x5133B0, look, 6, (void*)&hLook);
    if (oIsDown && oLook) oInputUpdate = (Update_t)detour(0x6A21C0, upd, 6, (void*)&hInputUpdate);
    oPoll = (Poll_t)detour(0x597FA0, poll, 6, (void*)&hPoll);
    static const BYTE pict[6] = { 0x83, 0xEC, 0x08, 0x56, 0x8B, 0xF1 }; oMoviePicture = (MoviePicture_t)detour(0x4E7C80, pict, 6, (void*)&hMoviePicture); logf("movie: skipping %s", oMoviePicture ? "ready" : "not possible");
    logf("controllers: game hooks %d %d %d %d, turning %.0f degrees a second, snap %.0f", oInputUpdate != 0, oIsDown != 0, oLook != 0, oPoll != 0, g_turnSpeed, g_snapTurn);
}
