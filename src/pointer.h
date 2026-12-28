// The game shows its menu pointer as a hardware cursor, which exists only on the monitor. In the headset the same
// picture is drawn into both eyes, at the distance of the menu options.
// Included after xr.h and focus.h; uses the translated Direct3D 9 device directly.
#pragma once

static POINT g_pointerAt = { 512, 384 };    // in the game's own picture coordinates


static IDirect3DTexture9* g_ptrTex; static UINT g_ptrW, g_ptrH; static POINT g_ptrHot;

static void setPointerPicture(IDirect3DDevice9* dev, UINT hx, UINT hy, IDirect3DSurface9* s) {
    D3DSURFACE_DESC d; D3DLOCKED_RECT a, b; if (!dev || !s || FAILED(s->GetDesc(&d)) || d.Format != D3DFMT_A8R8G8B8) return;
    if (g_ptrTex && (g_ptrW != d.Width || g_ptrH != d.Height)) { g_ptrTex->Release(); g_ptrTex = 0; }
    if (!g_ptrTex && FAILED(dev->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_ptrTex, 0))) { g_ptrTex = 0; return; }
    g_ptrW = d.Width; g_ptrH = d.Height; g_ptrHot.x = hx; g_ptrHot.y = hy;
    HRESULT h = s->LockRect(&a, 0, D3DLOCK_READONLY); static bool told; if (!told) { told = true; logf("pointer: picture %ux%u, reading it 0x%08x", d.Width, d.Height, h); }
    if (FAILED(h)) return;
    if (SUCCEEDED(g_ptrTex->LockRect(0, &b, 0, D3DLOCK_DISCARD))) { for (UINT y = 0; y < d.Height; y++) memcpy((char*)b.pBits + y * b.Pitch, (char*)a.pBits + y * a.Pitch, d.Width * 4); g_ptrTex->UnlockRect(0); }
    s->UnlockRect();
}

// Draws a see-through picture over both eyes; everything about the device is put back afterwards.
template <class F> static void overlay(IDirect3DDevice9* dev, IDirect3DTexture9* tex, F draw) {
    IDirect3DStateBlock9* sb = 0; IDirect3DSurface9 *rt = 0, *bb = 0; if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &sb))) return;
    dev->GetRenderTarget(0, &rt); dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb); if (bb && rt != bb) dev->SetRenderTarget(0, bb);
    D3DVIEWPORT9 vp = { 0, 0, g_eyeW * 2, g_eyeH, 0, 1 }; dev->SetViewport(&vp);
    dev->SetPixelShader(0); dev->SetTexture(0, tex); dev->SetTexture(1, 0);
    static const DWORD rs[][2] = { { D3DRS_ZENABLE, 0 }, { D3DRS_ZWRITEENABLE, 0 }, { D3DRS_CULLMODE, D3DCULL_NONE }, { D3DRS_ALPHATESTENABLE, 0 }, { D3DRS_ALPHABLENDENABLE, 1 }, { D3DRS_SRCBLEND, D3DBLEND_SRCALPHA },
        { D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA }, { D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_FOGENABLE, 0 }, { D3DRS_STENCILENABLE, 0 }, { D3DRS_LIGHTING, 0 }, { D3DRS_COLORWRITEENABLE, 15 }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_SCISSORTESTENABLE, 0 } };
    for (auto& r : rs) dev->SetRenderState((D3DRENDERSTATETYPE)r[0], r[1]);
    static const DWORD ts[][2] = { { D3DTSS_COLOROP, D3DTOP_SELECTARG1 }, { D3DTSS_COLORARG1, D3DTA_TEXTURE }, { D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 }, { D3DTSS_ALPHAARG1, D3DTA_TEXTURE }, { D3DTSS_TEXCOORDINDEX, 0 }, { D3DTSS_TEXTURETRANSFORMFLAGS, 0 } };
    for (auto& t : ts) dev->SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)t[0], t[1]); dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP); dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
    bool scene = SUCCEEDED(dev->BeginScene()); draw(); if (scene) dev->EndScene();
    if (bb && rt && rt != bb) dev->SetRenderTarget(0, rt); if (rt) rt->Release(); if (bb) bb->Release();
    sb->Apply(); sb->Release();
}

static void drawPointer(IDirect3DDevice9* dev, UINT gameW, UINT gameH) {
    if (!g_xrReady || !g_pointerShown || !g_ptrTex || !gameW || !gameH) return;
    struct { float x, y, z, w, u, v; } q[4];
    for (int i = 0; i < 4; i++) {
        q[i].x = (float)(g_pointerAt.x - g_ptrHot.x) + (i & 1 ? g_ptrW * gameW / 1024.0f : 0); q[i].y = (float)(g_pointerAt.y - g_ptrHot.y) + (i & 2 ? g_ptrH * gameW / 1024.0f : 0);
        q[i].z = 0; q[i].w = 1; q[i].u = (float)(i & 1); q[i].v = (float)(i >> 1);
    }
    overlay(dev, g_ptrTex, [&] { drawScreen(dev, D3DFVF_XYZRHW | D3DFVF_TEX1, gameW, gameH, [&] { dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof q[0]); }); });
}
