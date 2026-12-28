// Menus and flat drawing in the headset. While the game shows its pointer (a menu is open) everything that belongs to the
// menu - its 3D parts, text and pointer - stands still in the room, in front of where the player looked when it opened.
// Without a menu, flat drawing (HUD text, loading pictures) stays in front of the head.
#pragma once
#include <map>
#include <string>
static bool g_pointerShown;                       // the game wants its pointer visible: a menu is open
static bool g_listOpen;                           // a window that stands in the room like a menu but has no pointer: saving, loading, security terminal
static bool menuOpen() { return g_pointerShown || g_listOpen; }
static float g_menuDepth = 6;                     // menus are drawn this many times farther away (and larger), so they look the same size
static float g_menuProj[2] = { 1.324f, 1.765f };  // the view the game draws its menu and HUD parts with
static float g_menuYaw, g_menuPos[3]; static bool g_menuPlaced;
static float g_panR[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, g_panP[3];   // the head, seen from the menu's place: rotation, metres

// Once per frame, before anything is drawn.
static void placeMenu() {
    if (!menuOpen() || !g_headValid) { g_menuPlaced = false; memset(g_panR, 0, sizeof g_panR); g_panR[0][0] = g_panR[1][1] = g_panR[2][2] = 1; memset(g_panP, 0, sizeof g_panP); return; }
    if (!g_menuPlaced || g_replaceMenu) { g_replaceMenu = false; g_menuPlaced = true; g_menuYaw = atan2f(g_head.r[0][2], g_head.r[2][2]); memcpy(g_menuPos, g_head.p, sizeof g_menuPos); }
    float c = cosf(g_menuYaw), s = sinf(g_menuYaw), d[3] = { g_head.p[0] - g_menuPos[0], g_head.p[1] - g_menuPos[1], g_head.p[2] - g_menuPos[2] };
    for (int j = 0; j < 3; j++) { g_panR[0][j] = c*g_head.r[0][j] - s*g_head.r[2][j]; g_panR[1][j] = g_head.r[1][j]; g_panR[2][j] = s*g_head.r[0][j] + c*g_head.r[2][j]; }
    g_panP[0] = c*d[0] - s*d[2]; g_panP[1] = d[1]; g_panP[2] = s*d[0] + c*d[2];
}
static float flatDist() { return menuOpen() ? 0.43f * g_menuDepth : g_hudDist; }   // metres; the menu options are 0.43 m away at the game's own scale

// rows: right, up and back coordinates as linear functions of the input (4 numbers each, the last one constant), in the
// menu's place, with "unit" lengths per metre. Gives the clip space x, y and w rows for one eye.
static void panelToEye(int eye, const float in[3][4], float unit, float* ox, float* oy, float* ow) {
    const EyeView& e = g_eye[eye]; float m[3][4], h[3][4]; memcpy(m, in, sizeof m); for (int k = 0; k < 3; k++) m[k][3] -= g_panP[k] * unit;
    for (int j = 0; j < 3; j++) { for (int i = 0; i < 4; i++) h[j][i] = g_panR[0][j]*m[0][i] + g_panR[1][j]*m[1][i] + g_panR[2][j]*m[2][i]; h[j][3] -= e.off[j] * unit; }
    for (int i = 0; i < 4; i++) { ow[i] = -h[2][i]; ox[i] = (2*h[0][i] - (e.r + e.l) * ow[i]) / (e.r - e.l); oy[i] = (2*h[1][i] - (e.t + e.b) * ow[i]) / (e.t - e.b); }
}

// Ready-made screen positions (text, pointer): the same vertices with a small vertex shader that puts them on the panel.
static IDirect3DVertexShader9* screenShader(IDirect3DDevice9* dev, DWORD fvf, IDirect3DVertexDeclaration9** decl) {
    struct Kind { IDirect3DVertexShader9* vs; IDirect3DVertexDeclaration9* decl; }; static std::map<DWORD, Kind> made;
    auto it = made.find(fvf); if (it != made.end()) { *decl = it->second.decl; return it->second.vs; }
    Kind k = {}; int tex = (fvf >> 8) & 15; std::vector<D3DVERTEXELEMENT9> el; WORD off = 16;
    std::string s = "vs_2_0\ndef c250, 0, 1, 0, 0\ndcl_position v0\n", t = "mov r1, v0\nmov r1.z, c250.y\ndp3 oPos.x, r1, c244\ndp3 oPos.y, r1, c245\ndp3 r2.x, r1, c246\nmul oPos.z, r2.x, v0.z\nmov oPos.w, r2.x\n";
    el.push_back({ 0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 });
    if (fvf & D3DFVF_DIFFUSE) { el.push_back({ 0, off, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 }); off += 4; s += "dcl_color0 v1\n"; t += "mov oD0, v1\n"; } else t += "mov oD0, c250.yyyy\n";
    if (fvf & D3DFVF_SPECULAR) { el.push_back({ 0, off, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 1 }); off += 4; s += "dcl_color1 v2\n"; t += "mov oD1, v2\n"; } else t += "mov oD1, c250.xxxx\n";
    for (int i = 0; i < tex && i < 8; i++) {
        static const int size[4] = { 2, 3, 4, 1 }; int n = size[(fvf >> (16 + 2*i)) & 3]; char a[80];
        el.push_back({ 0, off, (BYTE)(D3DDECLTYPE_FLOAT1 + n - 1), D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, (BYTE)i }); off += (WORD)(4 * n);
        sprintf_s(a, "dcl_texcoord%d v%d\n", i, 3 + i); s += a; sprintf_s(a, "mov oT%d, v%d\n", i, 3 + i); t += a;
    }
    D3DVERTEXELEMENT9 end = D3DDECL_END(); el.push_back(end); s += t; LPD3DXBUFFER code = 0, err = 0;
    HRESULT h = D3DXAssembleShader ? D3DXAssembleShader(s.c_str(), (UINT)s.size(), 0, 0, 0, &code, &err) : E_FAIL;
    if (SUCCEEDED(h)) h = dev->CreateVertexShader((const DWORD*)code->GetBufferPointer(), &k.vs); if (SUCCEEDED(h)) h = dev->CreateVertexDeclaration(el.data(), &k.decl);
    logf("panel: text shader for vertex kind %x: 0x%08x %s", fvf, h, err ? (const char*)err->GetBufferPointer() : ""); if (code) code->Release(); if (err) err->Release();
    if (FAILED(h)) k.vs = 0; made[fvf] = k; *decl = k.decl; return k.vs;
}
static void screenConstants(IDirect3DDevice9* dev, int eye, UINT gameW, UINT gameH) {
    float D = flatDist(), hw = D / g_menuProj[0], hh = D / g_menuProj[1];   // the panel fills the same view as the game's menu and HUD parts
    if (!g_cameraUsed) { hw = D * g_hudWidth / 2 / g_hudDist; hh = hw * gameH / gameW; }   // loading pictures
    // Input: pixel x, pixel y, 1. Slot 3 of each row is the constant part here, moved to slot 2 for the shader.
    float in[3][4] = { { 2 * hw / gameW, 0, 0, -hw }, { 0, -2 * hh / gameH, 0, hh }, { 0, 0, 0, -D } }, o[3][4]; panelToEye(eye, in, 1, o[0], o[1], o[2]);
    for (auto& r : o) { r[2] = r[3]; r[3] = 0; } dev->SetVertexShaderConstantF(244, o[0], 3);
}
template <class F> static bool drawScreen(IDirect3DDevice9* dev, DWORD fvf, UINT gameW, UINT gameH, F draw) {
    IDirect3DVertexDeclaration9 *decl = 0, *oldDecl = 0; IDirect3DVertexShader9 *vs = screenShader(dev, fvf, &decl), *oldVs = 0; if (!vs) return false;
    DWORD oldFvf = 0; dev->GetFVF(&oldFvf); dev->GetVertexDeclaration(&oldDecl); dev->GetVertexShader(&oldVs); D3DVIEWPORT9 old; dev->GetViewport(&old);
    dev->SetVertexDeclaration(decl); dev->SetVertexShader(vs);
    for (int eye = 0; eye < 2; eye++) { D3DVIEWPORT9 v = { eye * g_eyeW, 0, g_eyeW, g_eyeH, old.MinZ, old.MaxZ }; dev->SetViewport(&v); screenConstants(dev, eye, gameW, gameH); draw(); }
    dev->SetViewport(&old); dev->SetVertexShader(oldVs); if (oldFvf) dev->SetFVF(oldFvf); else if (oldDecl) dev->SetVertexDeclaration(oldDecl);
    if (oldDecl) oldDecl->Release(); if (oldVs) oldVs->Release(); return true;
}
