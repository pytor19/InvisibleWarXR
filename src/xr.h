// Headset display through OpenXR.
//
// The game draws both eyes side by side into its (enlarged) back buffer. Each frame that picture is copied into a
// Direct3D 9Ex texture shared with Direct3D 11, then into the OpenXR swapchain. Everything runs on the game's
// render thread, from the CreateDevice and Present hooks:
//   xrPrepare      before the device exists: is there a headset, and what picture size does it want?
//   xrStart        after the device exists: shared texture, Direct3D 11 device, session, swapchain
//   xrSubmitFrame  at Present: hand over the finished picture
//   xrNextFrame    right after: wait for the headset, then read the head and eye poses for the next picture
// If any step fails the game carries on as a normal flat game, and the log says why.
#pragma once
#include <math.h>
#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>
#include "d3d8to9/d3d8to9.hpp"
extern "C" IDirect3D8* WINAPI Direct3DCreate8(UINT);   // the translator's entry point
#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vector>

struct Pose { float r[3][3]; float p[3]; };   // columns of r: right, up, back in tracking space
struct EyeView { float l, r, t, b; float off[3]; };   // edge tangents (l and b negative); eye position from the head: right, up, back, metres

static bool g_xrReady;                        // a headset was found: draw with its lens values
static bool g_xrGone;                         // the headset software closed the session
static bool g_xrShowing;                      // the session is running
static bool g_xrFocused; static DWORD g_xrFocusAt;   // the headset is worn and shows the game, with no headset menu open; since when
static UINT g_eyeW, g_eyeH;
static EyeView g_eye[2];
static Pose g_xrHead; static bool g_xrHeadValid;
static float g_needTanX, g_needTanY;          // widest view either eye needs, for the game's own culling

#define XR_FUNCS(X) X(DestroyInstance) X(GetInstanceProperties) X(GetSystem) X(GetSystemProperties) X(EnumerateViewConfigurationViews) \
    X(CreateSession) X(EnumerateSwapchainFormats) X(CreateSwapchain) X(EnumerateSwapchainImages) X(CreateReferenceSpace) X(PollEvent) \
    X(BeginSession) X(EndSession) X(WaitFrame) X(BeginFrame) X(EndFrame) X(LocateSpace) X(LocateViews) X(AcquireSwapchainImage) \
    X(WaitSwapchainImage) X(ReleaseSwapchainImage) X(GetD3D11GraphicsRequirementsKHR) X(StringToPath) X(CreateActionSet) X(CreateAction) X(CreateActionSpace) \
    X(SuggestInteractionProfileBindings) X(AttachSessionActionSets) X(SyncActions) X(GetActionStateBoolean) X(GetActionStateFloat) X(GetActionStateVector2f)
#define X(n) static PFN_xr##n x##n;
XR_FUNCS(X)
#undef X

static XrInstance g_xi = XR_NULL_HANDLE; static XrSystemId g_xsys; static XrSession g_xs = XR_NULL_HANDLE;
static XrSpace g_xLocal, g_xView; static XrSwapchain g_xsc; static std::vector<XrSwapchainImageD3D11KHR> g_xImg;
static XrFrameState g_xFrame; static bool g_xBegun; static XrView g_xEye[2]; static XrQuaternionf g_xHeadQ = { 0, 0, 0, 1 };
static ID3D11Device* g_d11; static ID3D11DeviceContext* g_cx; static ID3D11Texture2D* g_t11;
static IDirect3DTexture9* g_shareT; static IDirect3DSurface9* g_shareS; static IDirect3DQuery9* g_query;
static IDirect3D9Ex* g_d3d9;

static bool xok(XrResult r, const char* what) { if (XR_SUCCEEDED(r)) return true; logf("openxr: %s failed (%d)", what, r); return false; }
static bool dok(HRESULT h, const char* what) { if (SUCCEEDED(h)) return true; logf("graphics: %s failed 0x%08x", what, h); return false; }

void IwNote(const char* error, const char* source) { static int n; if (n++ < 4) logf("shader not translated: %s\n%.1500s", error, source); }

// Called by the Direct3D 8 translator in place of Direct3DCreate9.
bool IwUseEx = true;
static bool g_noEx;   // testing only: plain Direct3D 9, which cannot share frames
IDirect3D9* IwCreate9() {
    IwUseEx = !g_noEx; if (g_noEx) return Direct3DCreate9(D3D_SDK_VERSION);
    if (FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION, &g_d3d9))) { logf("Direct3D 9Ex is not available"); g_d3d9 = 0; return Direct3DCreate9(D3D_SDK_VERSION); }
    return g_d3d9;
}

static bool startControls(); static void readControls(XrTime when);   // see hands.h
static LUID g_card;   // the graphics card the headset uses
static void cardName(const LUID& id, char* out, size_t n) {
    IDXGIFactory1* f = 0; IDXGIAdapter1* a = 0; strcpy_s(out, n, "unknown card"); if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) return;
    for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); if (!memcmp(&d.AdapterLuid, &id, sizeof id)) sprintf_s(out, n, "%ls (%08x)", d.Description, id.LowPart); a->Release(); }
    f->Release();
}
// Pictures can only be shared on one card, so the headset and the game must use the same one.
static bool xrCheckCard(UINT adapter) {
    XrGraphicsRequirementsD3D11KHR gr = { XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR };
    if (!xok(xGetD3D11GraphicsRequirementsKHR(g_xi, g_xsys, &gr), "reading the graphics needs")) return false;
    LUID mine = {}; if (g_d3d9) g_d3d9->GetAdapterLUID(adapter, &mine); g_card = gr.adapterLuid;
    char a[200], b[200]; cardName(mine, a, sizeof a); cardName(g_card, b, sizeof b); logf("openxr: the game uses %s, the headset uses %s", a, b);
    if (!g_card.LowPart && !g_card.HighPart) { g_card = mine; return true; }   // no preference (SteamVR's virtual headset)
    if (!memcmp(&mine, &g_card, sizeof mine)) return true;
    logf("openxr: these are different graphics cards, playing flat"); return false;
}

// Testing without any headset software ([Headset] Fake=1): the lens values of a Quest 3 through SteamVR, nothing is sent anywhere.
static bool g_fake; static int g_fakeMove; static float g_fakeYaw, g_fakePitch;   // g_fakeMove: 1 turns, nods and rises, 2 only rises and sinks
static bool fakePrepare(float scale) {
    g_eyeW = (UINT)(2900 * scale) & ~3u; g_eyeH = (UINT)(3104 * scale) & ~3u;
    g_eye[0] = { -1.376f, 0.839f, 0.966f, -1.428f, { -0.0354f, 0, 0 } }; g_eye[1] = { -0.839f, 1.376f, 0.966f, -1.428f, { 0.0354f, 0, 0 } };
    g_needTanX = 1.376f; g_needTanY = 1.428f; g_xrHead.r[0][0] = g_xrHead.r[1][1] = g_xrHead.r[2][2] = 1; g_xrHeadValid = true;
    logf("openxr: FAKE headset for testing, %ux%u per eye", g_eyeW, g_eyeH); return g_xrReady = true;
}

static bool xrPrepare(float scale, UINT adapter) {
    if (g_fake) return fakePrepare(scale);
    char p[MAX_PATH]; sprintf_s(p, "%sopenxr_loader.dll", g_dir); HMODULE m = LoadLibraryA(p);
    PFN_xrGetInstanceProcAddr gip = m ? (PFN_xrGetInstanceProcAddr)GetProcAddress(m, "xrGetInstanceProcAddr") : 0;
    if (!gip) { logf("openxr: openxr_loader.dll not found beside the game"); return false; }
    PFN_xrCreateInstance create = 0; gip(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction*)&create);
    if (!create) { logf("openxr: the loader is not usable"); return false; }
    const char* ext[] = { XR_KHR_D3D11_ENABLE_EXTENSION_NAME };
    XrInstanceCreateInfo ci = { XR_TYPE_INSTANCE_CREATE_INFO };
    strcpy_s(ci.applicationInfo.applicationName, "Invisible War VR"); ci.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
    ci.enabledExtensionCount = 1; ci.enabledExtensionNames = ext;
    DWORD t0 = GetTickCount();
    if (!xok(create(&ci, &g_xi), "creating the instance")) return false;
#define X(n) if (XR_FAILED(gip(g_xi, "xr" #n, (PFN_xrVoidFunction*)&x##n))) { logf("openxr: xr" #n " is missing"); return false; }
    XR_FUNCS(X)
#undef X
    XrInstanceProperties ip = { XR_TYPE_INSTANCE_PROPERTIES }; xGetInstanceProperties(g_xi, &ip);
    XrSystemGetInfo si = { XR_TYPE_SYSTEM_GET_INFO }; si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrResult r = xGetSystem(g_xi, &si, &g_xsys);
    logf("openxr: runtime %s, headset status %d, %u ms", ip.runtimeName, r, GetTickCount() - t0);
    if (XR_FAILED(r)) { logf("openxr: no headset found, playing flat"); xDestroyInstance(g_xi); g_xi = XR_NULL_HANDLE; return false; }
    if (!xrCheckCard(adapter)) { xDestroyInstance(g_xi); g_xi = XR_NULL_HANDLE; return false; }
    XrSystemProperties sp = { XR_TYPE_SYSTEM_PROPERTIES }; xGetSystemProperties(g_xi, g_xsys, &sp);
    XrViewConfigurationView v[2] = { { XR_TYPE_VIEW_CONFIGURATION_VIEW }, { XR_TYPE_VIEW_CONFIGURATION_VIEW } }; uint32_t n = 0;
    if (!xok(xEnumerateViewConfigurationViews(g_xi, g_xsys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, v), "reading the picture size") || n != 2) return false;
    float w = v[0].recommendedImageRectWidth * scale, h = v[0].recommendedImageRectHeight * scale;
    float most = (float)sp.graphicsProperties.maxSwapchainImageWidth, tall = (float)sp.graphicsProperties.maxSwapchainImageHeight, k = 1;   // both eyes share one picture
    if (most > 0 && 2 * w * k > most) k = most / (2 * w);
    if (tall > 0 && h * k > tall) k = tall / h;
    g_eyeW = (UINT)(w * k) & ~3u; g_eyeH = (UINT)(h * k) & ~3u;
    for (int i = 0; i < 2; i++) { EyeView e = { -1, 1, 1, -1, { i ? 0.032f : -0.032f, 0, 0 } }; g_eye[i] = e; g_xEye[i] = { XR_TYPE_VIEW }; g_xEye[i].pose.orientation.w = 1; }
    g_needTanX = g_needTanY = 1; g_xrHead.r[0][0] = g_xrHead.r[1][1] = g_xrHead.r[2][2] = 1;
    logf("openxr: headset '%s', asks for %ux%u per eye, using %ux%u", sp.systemName, v[0].recommendedImageRectWidth, v[0].recommendedImageRectHeight, g_eyeW, g_eyeH);
    return g_xrReady = true;
}

static bool xrStart(IDirect3DDevice9* dev) {
    if (g_fake) { g_xrFocused = true; g_xrFocusAt = GetTickCount(); return true; }
    IDXGIFactory1* fac = 0; IDXGIAdapter1* ad = 0;
    if (!dok(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&fac), "DXGI")) return false;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); if (!memcmp(&d.AdapterLuid, &g_card, sizeof(LUID))) break; ad->Release(); ad = 0; }
    fac->Release(); if (!ad) { logf("openxr: the headset's graphics card was not found"); return false; }
    D3D_FEATURE_LEVEL want[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    HRESULT h = D3D11CreateDevice(ad, D3D_DRIVER_TYPE_UNKNOWN, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, want, 2, D3D11_SDK_VERSION, &g_d11, 0, &g_cx);
    ad->Release(); if (!dok(h, "Direct3D 11 device")) return false;

    HANDLE share = 0;
    if (!dok(dev->CreateTexture(g_eyeW * 2, g_eyeH, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_shareT, &share), "shared texture")) return false;
    g_shareT->GetSurfaceLevel(0, &g_shareS); dev->CreateQuery(D3DQUERYTYPE_EVENT, &g_query);
    if (!dok(g_d11->OpenSharedResource(share, __uuidof(ID3D11Texture2D), (void**)&g_t11), "opening the shared texture")) return false;

    XrGraphicsBindingD3D11KHR gb = { XR_TYPE_GRAPHICS_BINDING_D3D11_KHR }; gb.device = g_d11;
    XrSessionCreateInfo sci = { XR_TYPE_SESSION_CREATE_INFO, &gb }; sci.systemId = g_xsys;
    if (!xok(xCreateSession(g_xi, &sci, &g_xs), "creating the session")) return false;
    XrReferenceSpaceCreateInfo rs = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO }; rs.poseInReferenceSpace.orientation.w = 1;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL; if (!xok(xCreateReferenceSpace(g_xs, &rs, &g_xLocal), "local space")) return false;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW; if (!xok(xCreateReferenceSpace(g_xs, &rs, &g_xView), "view space")) return false;

    // The copy needs the same channel order as the game's picture. The sRGB kind tells the headset the picture is already gamma encoded.
    int64_t f[64]; uint32_t n = 0; xEnumerateSwapchainFormats(g_xs, 64, &n, f); int64_t use = 0;
    for (uint32_t i = 0; i < n; i++) if (f[i] == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) use = f[i];
    if (!use) for (uint32_t i = 0; i < n; i++) if (f[i] == DXGI_FORMAT_B8G8R8A8_UNORM) use = f[i];
    if (!use) { logf("openxr: no matching picture format among %u", n); for (uint32_t i = 0; i < n; i++) logf("  format %d", (int)f[i]); return false; }
    XrSwapchainCreateInfo sc = { XR_TYPE_SWAPCHAIN_CREATE_INFO }; sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    sc.format = use; sc.sampleCount = 1; sc.width = g_eyeW * 2; sc.height = g_eyeH; sc.faceCount = sc.arraySize = sc.mipCount = 1;
    if (!xok(xCreateSwapchain(g_xs, &sc, &g_xsc), "creating the swapchain")) return false;
    xEnumerateSwapchainImages(g_xsc, 0, &n, 0); g_xImg.assign(n, { XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR });
    if (!xok(xEnumerateSwapchainImages(g_xsc, n, &n, (XrSwapchainImageBaseHeader*)g_xImg.data()), "swapchain images")) return false;
    logf("openxr: session created, picture format %d, %u images", (int)use, n); startControls();   // without controllers the game still works
    return true;
}

static void xrEvents() {
    for (;;) {
        XrEventDataBuffer e = { XR_TYPE_EVENT_DATA_BUFFER }; if (xPollEvent(g_xi, &e) != XR_SUCCESS) return;
        if (e.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) { logf("openxr: the headset software is closing"); g_xrShowing = false; g_xrGone = true; g_xs = XR_NULL_HANDLE; return; }
        if (e.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        XrSessionState s = ((XrEventDataSessionStateChanged*)&e)->state;
        static const char* names[] = { "unknown", "idle", "ready", "synchronized", "visible", "focused", "stopping", "loss pending", "exiting" };
        logf("openxr: session %s at frame %u", (unsigned)s < 9 ? names[s] : "?", g_frame);
        if ((s == XR_SESSION_STATE_FOCUSED) != g_xrFocused) { g_xrFocused = !g_xrFocused; g_xrFocusAt = GetTickCount(); }
        if (s == XR_SESSION_STATE_READY) {
            XrSessionBeginInfo b = { XR_TYPE_SESSION_BEGIN_INFO }; b.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            g_xrShowing = xok(xBeginSession(g_xs, &b), "starting the session");
        } else if (s == XR_SESSION_STATE_STOPPING) { g_xrShowing = false; xEndSession(g_xs); }
        else if (s == XR_SESSION_STATE_LOSS_PENDING || s == XR_SESSION_STATE_EXITING) { g_xrShowing = false; g_xrGone = true; g_xs = XR_NULL_HANDLE; return; }   // the game itself keeps running
    }
}

static void toMatrix(const XrQuaternionf& q, float m[3][3]) {
    float x = q.x, y = q.y, z = q.z, w = q.w;
    m[0][0] = 1 - 2*(y*y + z*z); m[0][1] = 2*(x*y - w*z); m[0][2] = 2*(x*z + w*y);
    m[1][0] = 2*(x*y + w*z); m[1][1] = 1 - 2*(x*x + z*z); m[1][2] = 2*(y*z - w*x);
    m[2][0] = 2*(x*z - w*y); m[2][1] = 2*(y*z + w*x); m[2][2] = 1 - 2*(x*x + y*y);
}

// Both eyes are drawn facing exactly where the head faces. Headsets whose lenses are angled outward get a slightly wider
// picture that still covers the lens, and are told how it was drawn, so their software corrects for the angle.
static void setEye(int i) {
    float H[3][3], E[3][3]; memcpy(H, g_xrHead.r, sizeof H); toMatrix(g_xEye[i].pose.orientation, E);
    const XrFovf& f = g_xEye[i].fov; float tx[2] = { tanf(f.angleLeft), tanf(f.angleRight) }, ty[2] = { tanf(f.angleDown), tanf(f.angleUp) };
    EyeView v = { 1e9f, -1e9f, -1e9f, 1e9f };
    for (int c = 0; c < 4; c++) {
        float d[3] = { tx[c & 1], ty[c >> 1], -1 }, w[3], h[3];
        for (int k = 0; k < 3; k++) w[k] = E[k][0]*d[0] + E[k][1]*d[1] + E[k][2]*d[2];
        for (int k = 0; k < 3; k++) h[k] = H[0][k]*w[0] + H[1][k]*w[1] + H[2][k]*w[2];
        if (h[2] > -0.1f) { h[2] = -0.1f; }
        float x = h[0] / -h[2], y = h[1] / -h[2];
        if (x < v.l) v.l = x; if (x > v.r) v.r = x; if (y < v.b) v.b = y; if (y > v.t) v.t = y;
    }
    const XrVector3f& p = g_xEye[i].pose.position; float o[3] = { p.x - g_xrHead.p[0], p.y - g_xrHead.p[1], p.z - g_xrHead.p[2] };
    for (int k = 0; k < 3; k++) v.off[k] = H[0][k]*o[0] + H[1][k]*o[1] + H[2][k]*o[2];
    if (v.r - v.l > 0.1f && v.t - v.b > 0.1f) g_eye[i] = v;
}

static void xrNextFrame() {
    if (g_fake) readControls(0);
    if (g_fakeMove) {   // testing: look around smoothly, 34 degrees left and right and 29 up and down, 90 pictures a second like a headset
        static LARGE_INTEGER f, t0; LARGE_INTEGER q; static double next; if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); }
        double t; do { QueryPerformanceCounter(&q); t = (double)(q.QuadPart - t0.QuadPart) / f.QuadPart; if (next - t > 0.002) Sleep(1); } while (t < next);
        next = next + 1 / 90.0 > t ? next + 1 / 90.0 : t + 1 / 90.0;
        if (g_fakeMove == 1) { g_fakeYaw = 0.6f * (float)sin(1.2 * t); g_fakePitch = 0.5f * (float)sin(0.8 * t); }
        g_xrHead.p[1] = 0.35f * (float)sin(1.5 * t);   // 35 cm up and down
        float cy = cosf(g_fakeYaw), sy = sinf(g_fakeYaw), cx = cosf(g_fakePitch), sx = sinf(g_fakePitch), a[3][3] = { { cy, sy*sx, sy*cx }, { 0, cx, -sx }, { -sy, cy*sx, cy*cx } }; memcpy(g_xrHead.r, a, sizeof a); return;
    }
    if (g_xs == XR_NULL_HANDLE) return;
    xrEvents(); if (!g_xrShowing) { g_xrHeadValid = false; return; }
    XrFrameWaitInfo wi = { XR_TYPE_FRAME_WAIT_INFO }; g_xFrame = { XR_TYPE_FRAME_STATE };
    if (!xok(xWaitFrame(g_xs, &wi, &g_xFrame), "waiting for the headset")) { g_xrShowing = false; return; }
    XrFrameBeginInfo bi = { XR_TYPE_FRAME_BEGIN_INFO }; if (!xok(xBeginFrame(g_xs, &bi), "starting a frame")) { g_xrShowing = false; return; }
    g_xBegun = true;
    XrSpaceLocation l = { XR_TYPE_SPACE_LOCATION }; XrViewState vs = { XR_TYPE_VIEW_STATE }; uint32_t n = 0; XrView v[2] = { { XR_TYPE_VIEW }, { XR_TYPE_VIEW } };
    XrViewLocateInfo li = { XR_TYPE_VIEW_LOCATE_INFO }; li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO; li.displayTime = g_xFrame.predictedDisplayTime; li.space = g_xLocal;
    bool a = XR_SUCCEEDED(xLocateSpace(g_xView, g_xLocal, g_xFrame.predictedDisplayTime, &l)) && (l.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT);
    bool b = XR_SUCCEEDED(xLocateViews(g_xs, &li, &vs, 2, &n, v)) && n == 2 && (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT);
    g_xrHeadValid = a && b; if (!g_xrHeadValid) return;
    g_xHeadQ = l.pose.orientation; toMatrix(g_xHeadQ, g_xrHead.r);
    if (l.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) { g_xrHead.p[0] = l.pose.position.x; g_xrHead.p[1] = l.pose.position.y; g_xrHead.p[2] = l.pose.position.z; }
    readControls(g_xFrame.predictedDisplayTime);
    g_needTanX = g_needTanY = 0;
    for (int i = 0; i < 2; i++) {
        g_xEye[i] = v[i]; setEye(i); const EyeView& e = g_eye[i];
        g_needTanX = max(g_needTanX, max(-e.l, e.r)); g_needTanY = max(g_needTanY, max(-e.b, e.t));
    }
    static bool told; if (!told) { told = true; for (int i = 0; i < 2; i++) logf("openxr: eye %d view left %.3f right %.3f up %.3f down %.3f, offset %.4f %.4f %.4f m", i, g_eye[i].l, g_eye[i].r, g_eye[i].t, g_eye[i].b, g_eye[i].off[0], g_eye[i].off[1], g_eye[i].off[2]); }
}

static void xrSubmitFrame(IDirect3DDevice9* dev) {
    if (!g_xBegun) return; g_xBegun = false;
    XrCompositionLayerProjectionView pv[2]; XrCompositionLayerProjection layer = { XR_TYPE_COMPOSITION_LAYER_PROJECTION }; const XrCompositionLayerBaseHeader* layers[1] = { (XrCompositionLayerBaseHeader*)&layer };
    bool drawn = false; IDirect3DSurface9* bb = 0;
    if (g_xFrame.shouldRender && SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        HRESULT h = dev->StretchRect(bb, 0, g_shareS, 0, D3DTEXF_NONE); bb->Release();
        // Direct3D 11 must not read the picture before Direct3D 9 has finished drawing it.
        if (g_query) { g_query->Issue(D3DISSUE_END); DWORD t0 = GetTickCount(); while (g_query->GetData(0, 0, D3DGETDATA_FLUSH) == S_FALSE && GetTickCount() - t0 < 200) YieldProcessor(); }
        uint32_t idx = 0; XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO }; XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO }; wi.timeout = XR_INFINITE_DURATION;
        XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
        if (SUCCEEDED(h) && XR_SUCCEEDED(xAcquireSwapchainImage(g_xsc, &ai, &idx))) {
            if (XR_SUCCEEDED(xWaitSwapchainImage(g_xsc, &wi))) { g_cx->CopySubresourceRegion(g_xImg[idx].texture, 0, 0, 0, 0, g_t11, 0, 0); g_cx->Flush(); drawn = true; }
            xReleaseSwapchainImage(g_xsc, &ri);
        } else { static bool told; if (!told) { told = true; logf("openxr: handing over the picture failed 0x%08x", h); } }
    }
    for (int i = 0; i < 2; i++) {
        pv[i] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW }; pv[i].pose.orientation = g_xHeadQ; pv[i].pose.position = g_xEye[i].pose.position;
        pv[i].fov.angleLeft = atanf(g_eye[i].l); pv[i].fov.angleRight = atanf(g_eye[i].r); pv[i].fov.angleUp = atanf(g_eye[i].t); pv[i].fov.angleDown = atanf(g_eye[i].b);
        pv[i].subImage.swapchain = g_xsc; pv[i].subImage.imageRect.offset.x = i * g_eyeW; pv[i].subImage.imageRect.extent.width = g_eyeW; pv[i].subImage.imageRect.extent.height = g_eyeH;
    }
    layer.space = g_xLocal; layer.viewCount = 2; layer.views = pv;
    XrFrameEndInfo ei = { XR_TYPE_FRAME_END_INFO }; ei.displayTime = g_xFrame.predictedDisplayTime; ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = drawn ? 1 : 0; ei.layers = layers;
    XrResult r = xEndFrame(g_xs, &ei); static unsigned sent, bad; if (XR_FAILED(r)) { if (bad++ < 5) logf("openxr: sending the frame failed (%d)", r); } else if (drawn && (++sent == 1 || sent % 1000 == 0)) logf("openxr: %u pictures sent", sent);
}
