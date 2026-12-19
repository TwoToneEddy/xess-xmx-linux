// XefgHook.cpp - the shim's hooks on the exports of libxess_fg.dll (XeSS frame generation): its log (IGDEXT_XEFG_LOG),
// more than 4x (XESS_FG=5..8), the game's own multi-frame number under XESS_FG, the images and the frame latency of
// vkd3d-proton's swap chain where XeSS-FG creates its swap chain (IGDEXT_XEFG_SWAPCHAIN_IMAGES,
// IGDEXT_XEFG_LATENCY_FRAMES, FgLatency.h), and what the low latency of XellHook.cpp needs of XeSS-FG: whether frame
// generation is on, and the swap chain it hands the game (XefgAnswers.cpp).
#include "XellHook.h"
#include "WitcherDiag.h"
#include "WitcherMarker.h"
#include <atomic>
#include "FgLatency.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <intrin.h>

// XeFG (libxess_fg.dll) diagnostics, IGDEXT_XEFG_LOG=1 (XESS_LOG=1 sets it): XeFG's own log through its public
// xefgSwapChainSetLoggingCallback, and what the game asks for and gets: the maximum number of interpolated frames after
// context creation (where an Intel Graphics Software override, ControlLib.dll with XESS_FG here, takes effect), the
// value the game passes at initialization, and every change of the number. Written to C:\igdext_xefg.log.
typedef int32_t (*PFN_XefgCreate)(void* dev, void** ctx);
typedef int32_t (*PFN_XefgInit)(void* ctx, void* queue, const void* params);
typedef int32_t (*PFN_XefgSetNum)(void* ctx, uint32_t n);
typedef int32_t (*PFN_XefgSetLog)(void* ctx, int32_t level, void (*cb)(const char*, int32_t, void*), void* user);
typedef int32_t (*PFN_XefgGetProps)(void* ctx, void* props);
typedef int32_t (*PFN_XefgGetInit)(void* ctx, void* params);
#pragma pack(push, 8)
struct XefgProps { uint32_t requiredDescriptorCount; uint64_t tempBufferHeapSize, tempTextureHeapSize, constantBufferSize; uint32_t maxSupportedInterpolations; };
struct XefgInitParams { void* pApplicationSwapChain; uint32_t initFlags, maxInterpolatedFrames, creationNodeMask, visibleNodeMask;
                        uint8_t heapsAndLibrary[40]; uint32_t uiMode; uint8_t reserved[20]; };
#pragma pack(pop)
static PFN_XefgCreate g_fgCreate; static PFN_XefgInit g_fgInit; static PFN_XefgSetNum g_fgSetNum;
// xefgSwapChainD3D12GetSwapChainPtr(ctx, riid, ppSwapChain): the swap chain the game presents to (ProxyHook)
typedef int32_t (*PFN_XefgGetSwapChainPtr)(void* ctx, REFIID riid, void** sc);
static PFN_XefgGetSwapChainPtr g_fgGetSc;
static volatile LONG g_fgScTries;   // from a context, when the game got its swap chain before the hooks were in
static void ProxyFromContext(void* ctx)
{
    if (g_scVt || !g_fgGetSc || !ctx || g_fgScTries >= 8) return;
    InterlockedIncrement(&g_fgScTries);
    IUnknown* sc = nullptr;
    if (g_fgGetSc(ctx, __uuidof(IDXGISwapChain), (void**) &sc) == 0 && sc) { ProxyHook(sc); sc->Release(); }
}
static int32_t Hook_XefgGetSwapChainPtr(void* ctx, REFIID riid, void** sc)
{
    const int32_t r = g_fgGetSc(ctx, riid, sc);
    if (r == 0 && sc && *sc) ProxyHook((IUnknown*) *sc);
    return r;
}
static PFN_XefgSetLog g_fgSetLog; static PFN_XefgGetProps g_fgGetProps; static PFN_XefgGetInit g_fgGetInit;

using FgGetVersion = int32_t (*)(uint16_t*);
static FgGetVersion g_fgVersion;
static bool g_fgLog = false;
static void FLog(const char* fmt, ...)
{
    if (!g_fgLog) return;
    va_list ap; va_start(ap, fmt); AppendLogLine("C:\\igdext_xefg.log", fmt, ap); va_end(ap);
}

// The overlay needs only state transitions. Keep verbose SDK callbacks and
// per-frame diagnostic logs opt-in, and keep old launches out of the HUD.
static char overlayFG[MAX_PATH];
void FgEvent(const char* fmt, ...)
{
    if (overlayFG[0]) {
        va_list ap; va_start(ap, fmt); AppendLogLine(overlayFG, fmt, ap); va_end(ap);
    }
    if (g_fgLog) {
        va_list ap; va_start(ap, fmt); AppendLogLine("C:\\igdext_xefg.log", fmt, ap); va_end(ap);
    }
}

static void XefgLogCb(const char* msg, int32_t level, void*)
{
    if (msg) FLog("XeFG[%d] %s", level, msg);
}

static void XefgReportMax(void* ctx, const char* when)
{
    XefgProps p = {};
    int32_t r = g_fgGetProps ? g_fgGetProps(ctx, &p) : -1;
    FgEvent("  %s: xefgSwapChainGetProperties -> %d, maxSupportedInterpolations %u", when, r, p.maxSupportedInterpolations);
}

// More than 4x (XESS_FG=5..8): XeSS-FG takes its maximum number of interpolated frames from the Intel Graphics Software
// override (ControlLib.dll answers it; Intel's enum and XeSS-FG's parser end at 4x), and keeps that number in its own
// writable data. It is found by observation, without any knowledge of the library's layout: after the game's context
// creation (override 4x: 3 frames) every 32-bit value 3 in libxess_fg's writable sections is a candidate; a probe
// context created through the public API with the override at 3x (XESS_FG_PROBE=2, read by ControlLib.dll) leaves only
// the value that followed it. That one is set to the wanted number, and the public xefgSwapChainGetProperties of the
// game's context must then report it - otherwise the old value goes back and the game keeps 4x.
typedef int32_t (*PFN_XefgDestroy)(void* ctx);
static PFN_XefgDestroy g_fgDestroy;

static void XefgRaise(void* dev, void* gameCtx)
{
    char b[16];
    if (GetEnvironmentVariableA("XESS_FG", b, sizeof(b)) == 0) return;
    int n = atoi(b);
    if (n <= 4) return;
    uint32_t want = (uint32_t) (n > 8 ? 8 : n) - 1;
    HMODULE m = GetModuleHandleW(L"libxess_fg.dll");
    XefgProps p0 = {};
    if (!m || !g_fgCreate || !g_fgDestroy || !g_fgGetProps || g_fgGetProps(gameCtx, &p0) != 0) { FLog("  XESS_FG=%d: no libxess_fg API, 4x", n); return; }
    if (p0.maxSupportedInterpolations != 3) { FLog("  XESS_FG=%d: maximum is %u, not the 4x override (ControlLib.dll missing?)", n, p0.maxSupportedInterpolations); return; }
    // candidates: every aligned 3 in the writable sections
    uint8_t* base = (uint8_t*) m;
    auto* nt = (IMAGE_NT_HEADERS*) (base + ((IMAGE_DOS_HEADER*) base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    static uint32_t* cand[4096]; size_t nc = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
    {
        if (!(sec[i].Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        auto* q = (uint32_t*) (base + sec[i].VirtualAddress);
        size_t words = sec[i].Misc.VirtualSize / 4;
        for (size_t k = 0; k < words; ++k)
            if (q[k] == 3) { if (nc < 4096) cand[nc++] = &q[k]; else { FLog("  XESS_FG=%d: too many candidates, 4x", n); return; } }
    }
    // the probe: the same device, override 3x
    SetEnvironmentVariableA("XESS_FG_PROBE", "2");
    void* probe = nullptr;
    int32_t r = g_fgCreate(dev, &probe);
    SetEnvironmentVariableA("XESS_FG_PROBE", nullptr);
    if (r == 0 && probe) g_fgDestroy(probe);
    uint32_t* hit = nullptr; size_t nh = 0;
    for (size_t k = 0; k < nc; ++k) if (*cand[k] == 2) { hit = cand[k]; ++nh; }
    FLog("  XESS_FG=%d: probe context -> %d, %zu candidate(s), %zu followed the override", n, r, nc, nh);
    if (nh != 1)
    {
        for (size_t k = 0; k < nc; ++k) if (*cand[k] == 2) *cand[k] = 3;   // whatever followed the probe goes back
        FLog("  XESS_FG=%d: not unique, 4x", n);
        return;
    }
    *hit = want;
    XefgProps p1 = {};
    if (g_fgGetProps(gameCtx, &p1) == 0 && p1.maxSupportedInterpolations == want)
    {
        FLog("  XESS_FG=%d: libxess_fg+0x%llx %u -> %u, the game's context now reports %u interpolated frames", n,
             (unsigned long long) ((uint8_t*) hit - base), 3u, want, p1.maxSupportedInterpolations);
        return;
    }
    *hit = 3;
    FLog("  XESS_FG=%d: the context reports %u after the change, put back: 4x", n, p1.maxSupportedInterpolations);
}

// The raise happens once per context, at the first call after its creation: in the creation hook, or - when the
// game created the context before the hooks were in place (the shim is loaded by libxess_fg itself during that call,
// as in Wuthering Waves) - at the first of the calls a game makes next to size and set up frame generation.
static void* g_fgDevice;              // the D3D12 device of the last extension request (the probe needs one)
static void* g_fgDone[16]; static LONG g_fgNDone;
static SRWLOCK g_fgLock = SRWLOCK_INIT;
static volatile DWORD g_fgOwner;      // thread inside XefgRaiseOnce: libxess_fg may call its own exports while it
                                      // creates the probe context, and those calls must not wait for themselves
static void XefgRaiseOnce(void* dev, void* ctx)
{
    if (!ctx || g_fgOwner == GetCurrentThreadId()) return;
    AcquireSRWLockExclusive(&g_fgLock);
    g_fgOwner = GetCurrentThreadId();
    bool seen = false;
    // the last 16 contexts (g_fgNDone keeps counting past the ring's size)
    const LONG nDone = std::min<LONG>(g_fgNDone, 16);
    for (LONG i = 0; i < nDone && !seen; ++i) seen = g_fgDone[i] == ctx;
    if (!seen)
    {
        g_fgDone[g_fgNDone % 16] = ctx; ++g_fgNDone;
        if (dev) XefgRaise(dev, ctx); else FLog("  XESS_FG: no D3D12 device seen yet, 4x");
    }
    g_fgOwner = 0;
    ReleaseSRWLockExclusive(&g_fgLock);
}

typedef int32_t (*PFN_XefgD3D12Props)(void* ctx, const void* init, uint32_t w, uint32_t h, uint32_t fmt, void* props);
typedef int32_t (*PFN_XefgBuild)(void* ctx, void* lib, uint8_t blocking, uint32_t flags);
static PFN_XefgD3D12Props g_fgD3D12Props; static PFN_XefgBuild g_fgBuild;

static void XefgIntelVendor(void* device);

static int32_t Hook_XefgCreate(void* dev, void** ctx)
{
    XefgIntelVendor(dev);   // before XeSS-FG looks at the vendor, inside the creation
    int32_t r = g_fgCreate(dev, ctx);
    FLog("xefgSwapChainD3D12CreateContext -> %d ctx %p", r, ctx ? *ctx : nullptr);
    if (r == 0 && ctx && *ctx)
    {
        g_fgDevice = dev;
        XefgRaiseOnce(dev, *ctx);
        if (g_fgLog && g_fgSetLog) FLog("  xefgSwapChainSetLoggingCallback(debug) -> %d", g_fgSetLog(*ctx, 0, XefgLogCb, nullptr));
        XefgReportMax(*ctx, "after creation");
    }
    return r;
}
static int32_t Hook_XefgGetProps(void* ctx, void* props) { XefgRaiseOnce(g_fgDevice, ctx); return g_fgGetProps(ctx, props); }
static int32_t Hook_XefgD3D12Props(void* ctx, const void* init, uint32_t w, uint32_t h, uint32_t fmt, void* props)
{
    XefgRaiseOnce(g_fgDevice, ctx);
    return g_fgD3D12Props(ctx, init, w, h, fmt, props);
}
static int32_t Hook_XefgBuild(void* ctx, void* lib, uint8_t blocking, uint32_t flags)
{
    XefgRaiseOnce(g_fgDevice, ctx);
    return g_fgBuild(ctx, lib, blocking, flags);
}

static void XefgInitBefore(const char* name, void* ctx, const void* params)
{
    XefgRaiseOnce(g_fgDevice, ctx);
    uint32_t want = params ? ((const XefgInitParams*) params)->maxInterpolatedFrames : 0;
    FLog("%s: game asks maxInterpolatedFrames %u%s, init flags 0x%x, ui mode %u", name, want,
         want == 0xFFFFFFFFu ? " (maximum supported)" : "", params ? ((const XefgInitParams*) params)->initFlags : 0u,
         params ? ((const XefgInitParams*) params)->uiMode : 0u);
}
static void XefgInitAfter(void* ctx, int32_t r)
{
    if (!g_fgLog && !overlayFG[0]) return;
    // Query here, outside the loader lock and after the SDK has initialized.
    uint16_t v[4] = {};
    if (g_fgVersion && g_fgVersion(v) == 0) FgEvent("XeSS-FG %u.%u.%u", v[0], v[1], v[2]);
    XefgInitParams got = {};
    int32_t g = g_fgGetInit ? g_fgGetInit(ctx, &got) : -1;
    FgEvent("  -> %d; initialization parameters (%d): maxInterpolatedFrames %u", r, g, got.maxInterpolatedFrames);
    // UINT32_MAX asks for the maximum supported by this context.
    if (g_fgLog || (overlayFG[0] && !r && !g && got.maxInterpolatedFrames == UINT32_MAX))
        XefgReportMax(ctx, "after initialization");
}

// The images and the frame latency of vkd3d-proton's swap chain (FgLatency.h has what they are, the numbers and the
// measurements). XeSS-FG creates the real swap chain inside its initialization call, also where the game hands it a
// swap chain of its own (it makes a new one in its place). vkd3d-proton reads VKD3D_SWAPCHAIN_LATENCY_FRAMES when a
// swap chain is created, so that variable holds the number for the length of the call; it reads
// VKD3D_SWAPCHAIN_IMAGES later, whenever it makes the Vulkan swap chain, so that variable is set at the call and
// stays. One line in the log for each says what was set and from which numbers, or why nothing was.
static fglat::Switch g_latSwitch;     // IGDEXT_XEFG_LATENCY_FRAMES (StartXefgHook)
static fglat::Bracket g_latBracket;
static fglat::Switch g_imgSwitch;     // IGDEXT_XEFG_SWAPCHAIN_IMAGES (StartXefgHook)
static fglat::Kept g_imgKept;

// the package's own frame generation DLL (ffxfg/: amd_fidelityfx_framegeneration_dx12.dll, or ffx_xefg_bridge.dll with
// FSR_FG=inject and OFLOW_FG), by an export that only it has
static bool FromPackageFg(void* ret)
{
    HMODULE m = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) ret, &m) && m &&
           GetProcAddress(m, "XefgBridgeCreateSwapChain") != nullptr;
}

// right before the original initialization call, after XefgInitBefore (a maximum that XESS_FG raised is in place);
// `ret`: where the hooked call returns to, which tells who initializes XeSS-FG
static void SwapChainBefore(void* ctx, const void* params, void* ret)
{
    fglat::Inputs in;
    char var[64], b[16], line[640];
    in.sw = g_latSwitch;
    in.varSet = fglat::ReadEnv(fglat::kLatencyVar, var, sizeof(var));
    in.varFrames = fglat::Vkd3dReadsLatency(var);
    in.pacing = g_capAuto;
    in.packageFg = FromPackageFg(ret);
    in.ask = params ? ((const XefgInitParams*) params)->maxInterpolatedFrames : 0;
    XefgProps p = {};
    if (g_fgGetProps && ctx && g_fgGetProps(ctx, &p) == 0) in.sup = p.maxSupportedInterpolations;
    in.xessFg = GetEnvironmentVariableA("XESS_FG", b, sizeof(b)) > 0 ? atoi(b) : 0;
    const fglat::Decision d = fglat::Decide(in);
    const fglat::Began began = fglat::Begin(g_latBracket, d.frames);
    DWORD err = GetLastError();
    if (g_fgLog)
    {
        fglat::Describe(in, d, var, line, sizeof(line));
        if (began == fglat::BeganInside) FLog("  swap chain latency: inside another initialization call, which has decided");
        else if (began == fglat::BeganFailed) FLog("  swap chain latency: %s could not be set (%lu)", fglat::kLatencyVar, err);
        else FLog("  %s", line);
    }

    fglat::ImagesInputs im;
    im.sw = g_imgSwitch;
    im.packageFg = in.packageFg;
    im.presents = fglat::PresentsPerFrame(in.ask, in.sup, in.xessFg);
    bool failed = false;
    const fglat::ImagesDecision di = fglat::KeepImages(g_imgKept, im, var, sizeof(var), &failed);
    err = GetLastError();
    if (!g_fgLog) return;
    fglat::DescribeImages(im, di, var, line, sizeof(line));
    if (failed) FLog("  swap chain images: %s could not be set (%lu)", fglat::kImagesVar, err);
    else FLog("  %s", line);
}
static void SwapChainAfter()
{
    if (!fglat::End(g_latBracket)) FLog("  swap chain latency: %s could not be put back (%lu)", fglat::kLatencyVar, GetLastError());
}

// Witcher 3 tags HUD-less colour, depth and motion vectors. XeSS-FG 1.3.1
// rejects mode 2 without a separate UI texture. Let the SDK select from the
// actual inputs. Only change calls from the game itself, never an FG bridge.
static bool g_witcherUI;
using DebugFeature = int32_t (*)(void*, int32_t, uint32_t, void*);
static DebugFeature g_fgDebug;
typedef int32_t (*PFN_XefgUiState)(void* ctx, uint32_t state);
static PFN_XefgUiState g_fgUiState;
static WitcherDiag g_diag;
static WitcherMarker g_marker;
static std::atomic<IDXGISwapChain*> g_markerChain{nullptr};
static SRWLOCK g_markerLock = SRWLOCK_INIT;
static void StartMarker(void* ctx, void* queue)
{
    g_markerChain = nullptr;
    IDXGISwapChain* sc = nullptr;
    if (g_diag.marker && g_fgGetSc && !g_xefgAsync &&
        g_fgGetSc(ctx,__uuidof(IDXGISwapChain),(void**)&sc)==0 && sc)
        ProxyHook(sc);
    bool attach = sc && g_scVt && *(void***)sc == g_scVt;
    AcquireSRWLockExclusive(&g_markerLock);
    bool ready = g_marker.restart(attach ? static_cast<ID3D12CommandQueue*>(queue) : nullptr);
    if (ready) g_markerChain = sc;
    ReleaseSRWLockExclusive(&g_markerLock);
    if (g_diag.marker)
        FLog("W3 marker filter %s ctx=%p chain=%p queue=%p reproject=%d",
             ready ? "ready" : "unavailable",ctx,sc,queue,(int)g_diag.reproject);
    if (sc) sc->Release();
}
static void* volatile g_diagCtx;
#include "WitcherCapture.h"
static WitcherCapture g_capture;
static void* g_captureCtx;

static void ReadWitcherDiag()
{
    char buf[128] = {};
    DWORD n = GetEnvironmentVariableA("IGDEXT_W3", buf, sizeof(buf));
    if (!n)
    {
        HANDLE h = CreateFileW(L"C:\\witcher-fg.txt", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE)
        {
            if (!ReadFile(h, buf, sizeof(buf), &n, nullptr)) n = sizeof(buf);
            CloseHandle(h);
        }
    }
    if (n >= sizeof(buf)) strcpy(buf, "invalid-length");
    else while (n && (buf[n-1] == '\n' || buf[n-1] == '\r')) buf[--n] = 0;
    if (!g_diag.parse(buf)) FLog("W3 invalid options '%s', using base", buf);
    FLog("W3 requested=%s ui=%u debug=%d time=x%d mv=x%g,%g jitter=x%g,%g",
         *buf ? buf : "base", g_diag.uiMode, g_diag.debug, g_diag.timeScale,
         g_diag.mx, g_diag.my, g_diag.jx, g_diag.jy);
}

static void ActivateWitcherDiag(void* ctx)
{
    InterlockedExchangePointer(&g_diagCtx, ctx);
    if (g_diag.uiMode)
    {
        const uint32_t compose = g_diag.uiMode == 4;
        if (g_fgUiState) FLog("W3 composition=%u -> %d", compose, g_fgUiState(ctx, compose));
        else FLog("W3 composition API unavailable");
    }
    if (g_diag.debug >= 0)
    {
        if (g_fgDebug) FLog("W3 debug feature %d -> %d", g_diag.debug, g_fgDebug(ctx, g_diag.debug, 1, nullptr));
        else FLog("W3 debug API unavailable");
    }
}

void WitcherBuffer(IDXGISwapChain* sc, const char* event, HRESULT hr, int cs)
{
    if (!g_witcherUI || !g_fgLog || !sc) return;
    DXGI_SWAP_CHAIN_DESC desc = {};
    HRESULT result = sc->GetDesc(&desc);
    FLog("W3 %s hr=0x%lx requestedColorSpace=%d GetDesc=0x%lx backbuffer=%ux%u DXGI_FORMAT=%u buffers=%u",
         event, (unsigned long)hr, cs, (unsigned long)result, desc.BufferDesc.Width, desc.BufferDesc.Height,
         (unsigned)desc.BufferDesc.Format, desc.BufferCount);
}

static const void* WitcherInit(const void* params, void* caller, XefgInitParams& copy)
{
    if (!g_witcherUI || !params || !g_fgVersion) return params;
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)caller, &owner) || owner != GetModuleHandleW(nullptr)) return params;
    uint16_t version[4] = {};
    if (g_fgVersion(version) || version[0] != 1 || version[1] != 3 || version[2] != 1) return params;
    static_assert(offsetof(XefgInitParams, uiMode) == 64);
    if (static_cast<const XefgInitParams*>(params)->uiMode != 2) return params;
    memcpy(&copy, params, offsetof(XefgInitParams, uiMode));
    g_markerChain = nullptr;
    InterlockedExchangePointer(&g_diagCtx, nullptr);
    ReadWitcherDiag();
    copy.uiMode = g_diag.uiMode;
    FLog("Witcher 3: XeSS-FG 1.3.1 UI mode 2 -> %u", copy.uiMode);
    WitcherBuffer(static_cast<IDXGISwapChain*>(copy.pApplicationSwapChain), "init", S_OK, -1);
    return &copy;
}

// xefgSwapChainD3D12InitFromSwapChain(ctx, queue, params)
static int32_t Hook_XefgInit(void* ctx, void* queue, const void* params)
{
    XefgInitBefore("xefgSwapChainD3D12InitFromSwapChain", ctx, params);
    SwapChainBefore(ctx, params, _ReturnAddress());
    int32_t r = -1;
    XefgInitParams copy = {};
    params = WitcherInit(params, _ReturnAddress(), copy);
    __try { r = g_fgInit(ctx, queue, params); }
    __finally { SwapChainAfter(); }   // also when the call is left by an exception: the frame latency never stays
    if (!r && params == &copy)
    {
        ActivateWitcherDiag(ctx);
        StartMarker(ctx, queue);
        g_captureCtx = nullptr;
        if (DeleteFileW(L"C:\\w3fg-capture.once"))
        {
            g_capture.start(static_cast<ID3D12CommandQueue*>(queue));
            if (g_capture.queue) g_captureCtx = ctx;
        }
    }
    XefgInitAfter(ctx, r);
    return r;
}
// xefgSwapChainD3D12InitFromSwapChainDesc(ctx, hWnd, desc, fullscreenDesc, queue, dxgiFactory, params)
typedef int32_t (*PFN_XefgInitDesc)(void* ctx, HWND wnd, const void* desc, const void* fsDesc, void* queue, void* factory, const void* params);
static PFN_XefgInitDesc g_fgInitDescFn;
static int32_t Hook_XefgInitDesc(void* ctx, HWND wnd, const void* desc, const void* fsDesc, void* queue, void* factory, const void* params)
{
    XefgInitBefore("xefgSwapChainD3D12InitFromSwapChainDesc", ctx, params);
    SwapChainBefore(ctx, params, _ReturnAddress());
    int32_t r = -1;
    __try { r = g_fgInitDescFn(ctx, wnd, desc, fsDesc, queue, factory, params); }
    __finally { SwapChainAfter(); }
    XefgInitAfter(ctx, r);
    return r;
}

// A game with its own multi-frame choice (Wuthering Waves: 2x/3x/4x in its menu) sets the number while it runs; with
// XESS_FG the override decides, as with Intel Graphics Software, so any number but 0 (off) becomes XESS_FG's. If
// XeSS-FG refuses it (above its maximum, e.g. when raising past 4x did not work), the game's own number goes through.
static int32_t Hook_XefgSetNum(void* ctx, uint32_t n)
{
    char b[8];
    int want = GetEnvironmentVariableA("XESS_FG", b, sizeof(b)) > 0 ? atoi(b) : 0;
    if (n > 0 && want >= 2)
    {
        uint32_t m = (uint32_t) (want > 8 ? 8 : want) - 1;
        if (m != n)
        {
            int32_t r = g_fgSetNum(ctx, m);
            FgEvent("xefgSwapChainSetNumInterpolatedFrames(%u): XESS_FG=%d -> %u -> %d", n, want, m, r);
            if (r == 0) return r;
        }
    }
    int32_t r = g_fgSetNum(ctx, n);
    FgEvent("xefgSwapChainSetNumInterpolatedFrames(%u) -> %d", n, r);
    return r;
}

// xefgSwapChainTagFrameConstants(ctx, presentId, constants): with XESS_LOG the camera a game hands to XeSS-FG, two
// frames in a row every 300 (what the header's "row-major" means in practice; FSR_FG=xess builds these itself)
typedef int32_t (*PFN_XefgTagConstants)(void* ctx, uint32_t id, const XefgFrameConstants* c);
static PFN_XefgTagConstants g_fgTagConstants;
struct XefgPresentStatus { uint32_t framesPresented; int32_t frameGenResult; uint32_t enabled; };
using GetPresentStatus = int32_t (*)(void*, XefgPresentStatus*);
static GetPresentStatus g_getPresentStatus;
static int32_t Hook_XefgTagConstants(void* ctx, uint32_t id, const XefgFrameConstants* c)
{
    static volatile LONG n;
    LONG k = InterlockedIncrement(&n);
    if (!g_scVt) ProxyFromContext(ctx);
    if (g_fgLog && g_witcherUI && g_getPresentStatus && k > 1 && (k <= 6 || k % 120 == 0))
    {
        XefgPresentStatus status = {};
        if (g_getPresentStatus(ctx, &status) == 0)
            FLog("last present before id %u: framesPresented=%u frameGenResult=%d enabled=%u",
                 id, status.framesPresented, status.frameGenResult, status.enabled);
    }
    XefgFrameConstants adjusted;
    if (ctx && ctx == g_diagCtx)
    {
        if (g_markerChain && g_diag.reproject && c)
        {
            AcquireSRWLockExclusive(&g_markerLock);
            if (ctx==g_diagCtx && g_markerChain) g_marker.camera.update(id,*c);
            ReleaseSRWLockExclusive(&g_markerLock);
        }
        const auto* raw = c;
        c = g_diag.apply(c, adjusted);
        if (raw && c != raw && k % 300 == 1)
            FLog("W3 raw id %u jitter %.4f,%.4f mvScale %.2f,%.2f renderTime %.6g", id,
                 raw->jitterX, raw->jitterY, raw->mvScaleX, raw->mvScaleY, raw->renderTime);
    }
    if (g_fgLog && c && (k % 300 == 0 || k % 300 == 1))
    {
        char b[1024]; int o = 0;
        for (int i = 0; i < 16; ++i) o += snprintf(b + o, sizeof(b) - o, "%s%.5g", i ? (i % 4 ? " " : " | ") : "", c->view[i]);
        o += snprintf(b + o, sizeof(b) - o, "   proj ");
        for (int i = 0; i < 16; ++i) o += snprintf(b + o, sizeof(b) - o, "%s%.5g", i ? (i % 4 ? " " : " | ") : "", c->proj[i]);
        FLog("constants #%ld id %u: view %s; jitter %.3f,%.3f mvScale %.7g,%.7g reset %u renderTime %.6g", k, id, b,
             c->jitterX, c->jitterY, c->mvScaleX, c->mvScaleY, c->reset, c->renderTime);
    }
    return g_fgTagConstants(ctx, id, c);
}

// xefgSwapChainD3D12TagFrameResource / xefgSwapChainSetUiCompositionState: with XESS_LOG which inputs a game hands to
// XeSS-FG (each new type, size, format and validity once)
struct XefgResData { uint32_t type, validity, baseX, baseY, w, h; ID3D12Resource* res; uint32_t state; };
typedef int32_t (*PFN_XefgTagRes)(void* ctx, void* cl, uint32_t id, const XefgResData* d);
static PFN_XefgTagRes g_fgTagRes;

// This game's native path submits the tagged command list before presenting
// the same frame. Queue the private dispatch and the SDK copy in that gap.
void WitcherBeforePresent(IDXGISwapChain* sc)
{
    if (sc != g_markerChain || !sc) return;
    AcquireSRWLockExclusive(&g_markerLock);
    if (sc == g_markerChain && g_marker.pending)
    {
        const bool ok = g_marker.submit([](ID3D12GraphicsCommandList* cl, ID3D12Resource* output,
                                           UINT id, UINT w, UINT h) {
            XefgResData copy = {2,1,0,0,w,h,output,0xc0};
            int32_t r = g_fgTagRes(g_diagCtx,cl,id,&copy);
            if (r || g_marker.sequence < 3 || id % 300 == 0)
                FLog("W3 marker filtered id %u size %ux%u camera=%d SDK tag -> %d",
                     id,w,h,(int)g_marker.reconstructed,r);
            return r == 0;
        });
        if (!ok) FLog("W3 marker submit failed, resuming native tags");
    }
    ReleaseSRWLockExclusive(&g_markerLock);
}
static int32_t Hook_XefgTagRes(void* ctx, void* cl, uint32_t id, const XefgResData* d)
{
    if (ctx && ctx == g_captureCtx && d && d->validity == 1 && !d->baseX && !d->baseY)
        g_capture.tag(id, d->type, static_cast<ID3D12GraphicsCommandList*>(cl), d->res, d->state, d->w, d->h);
    if (g_markerChain && g_diag.reproject && ctx && ctx==g_diagCtx && d && d->type==1 &&
        d->state==0xe0 && d->validity==1 && !d->baseX && !d->baseY)
    {
        AcquireSRWLockExclusive(&g_markerLock);
        if (g_markerChain && ctx==g_diagCtx)
            g_marker.stageDepth(static_cast<ID3D12GraphicsCommandList*>(cl),d->res,d->w,d->h,id);
        ReleaseSRWLockExclusive(&g_markerLock);
    }
    if (g_markerChain && ctx && ctx == g_diagCtx && d && d->type == 2 && d->validity == 1 &&
        d->state == 0xc0 && !d->baseX && !d->baseY)
    {
        AcquireSRWLockExclusive(&g_markerLock);
        bool staged = g_markerChain && ctx==g_diagCtx && g_marker.stage(static_cast<ID3D12GraphicsCommandList*>(cl), d->res, d->w, d->h, id);
        ReleaseSRWLockExclusive(&g_markerLock);
        if (staged) return 0;
        if (id < 3 || id % 300 == 0) FLog("W3 marker bypass id %u", id);
    }
    int32_t r = g_fgTagRes(ctx, cl, id, d);
    if (g_fgLog && d)
    {
        static uint64_t seen[32]; static volatile LONG nSeen;
        uint32_t fmt = 0;
        if (d->res) { D3D12_RESOURCE_DESC rd = d->res->GetDesc(); fmt = (uint32_t) rd.Format; }
        uint64_t key = (uint64_t) d->type | (uint64_t) d->validity << 4 | (uint64_t) fmt << 8 | (uint64_t) d->w << 16 | (uint64_t) d->h << 40 | (uint64_t) (cl != nullptr) << 63;
        bool known = false;
        for (LONG i = 0; i < nSeen && i < 32; ++i) known |= seen[i] == key;
        // the slot is taken first: two threads past the check would otherwise both index from one count
        const LONG slot = !known && nSeen < 32 ? InterlockedIncrement(&nSeen) - 1 : 32;
        if (slot < 32)
        {
            seen[slot] = key;
            FLog("tag resource id %u: type %u validity %u base %u,%u size %ux%u format %u state 0x%x cmdlist %d -> %d", id, d->type,
                 d->validity, d->baseX, d->baseY, d->w, d->h, fmt, d->state, cl != nullptr, r);
        }
    }
    return r;
}
static int32_t Hook_XefgUiState(void* ctx, uint32_t state)
{
    if (ctx && ctx == g_diagCtx && g_diag.uiMode) state = g_diag.uiMode == 4;
    int32_t r = g_fgUiState(ctx, state);
    FLog("xefgSwapChainSetUiCompositionState(%u) -> %d", state, r);
    return r;
}

// xefgSwapChainSetEnabled(ctx, enable): XeSS-FG's on/off switch, the low latency's source for "frame generation on"
typedef int32_t (*PFN_XefgSetEnabled)(void* ctx, uint32_t enable);
static PFN_XefgSetEnabled g_fgSetEnabled;
static int32_t Hook_XefgSetEnabled(void* ctx, uint32_t enable)
{
    const int32_t r = g_fgSetEnabled(ctx, enable);
    if (r == 0) { g_fgSource = "xefgSwapChainSetEnabled"; InterlockedExchange(&g_fgState, enable != 0); }
    if (r == 0 && ctx && ctx == g_diagCtx && g_markerChain && !enable)
    {
        AcquireSRWLockExclusive(&g_markerLock);
        g_marker.camera = {};
        g_marker.depthPitch = 0;
        ReleaseSRWLockExclusive(&g_markerLock);
    }
    if (r == 0 && enable) ProxyFromContext(ctx);
    FgEvent("xefgSwapChainSetEnabled(%u) -> %d", enable, r);
    return r;
}

// An Intel GPU that DXVK reports with another vendor id. Proton 11.0's DXVK (2.7.1) reports an Intel GPU as AMD's
// (0x1002) to a process that has libxess loaded when it creates a DXGI factory (its log: "Detected XeSS usage, hiding
// Intel GPU Vendor"; dxgi.hideIntelGpu does not change that), for example Death Stranding 2, which loads XeSS at its
// start. XeSS-FG reads the vendor from the DXGI adapter description when it creates a context, and without 0x8086 it
// never asks Intel's Control Library (ControlLib.dll) for its frame generation override: 2x at most, whatever XESS_FG
// says. So the adapter's GetDesc* answer XeSS-FG and XeLL, and only them, with 0x8086 when the description is Intel's;
// the game keeps seeing what DXVK reports. The frame generation DLL does the same on the FSR routes (ffxfg,
// FFX_XEFG_VENDOR). Only with XESS_FG and a libxess_fg.dll 1.3 or newer: XeSS-FG 1.1.0.19 (Cyberpunk 2077's own)
// crashed at startup when it was given Intel's vendor id. IGDEXT_XEFG_VENDOR=0 turns it off.
typedef HRESULT (STDMETHODCALLTYPE* PFN_GetDesc)(IDXGIAdapter*, void*);
static PFN_GetDesc g_origGetDesc[4];
static const int kGetDescSlot[4] = { 8, 10, 11, 18 };   // GetDesc, GetDesc1, GetDesc2, GetDesc3
static bool g_fgVendor = false;
static volatile LONG g_fgVendorDone = 0;

static bool CalledByXess(void* ret)
{
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR) ret, &m) || !m)
        return false;
    return m == GetModuleHandleW(L"libxess_fg.dll") || m == GetModuleHandleW(L"libxell.dll");
}

// DXGI_ADAPTER_DESC, DESC1, DESC2 and DESC3 all start with Description[128] followed by VendorId
template <int I> static HRESULT STDMETHODCALLTYPE Hook_GetDesc(IDXGIAdapter* a, void* desc)
{
    const HRESULT hr = g_origGetDesc[I](a, desc);
    if (SUCCEEDED(hr) && desc && CalledByXess(_ReturnAddress()))
    {
        auto* d = (DXGI_ADAPTER_DESC*) desc;
        if (d->VendorId != 0x8086 && wcsncmp(d->Description, L"Intel", 5) == 0) d->VendorId = 0x8086;
    }
    return hr;
}

// the file version of a loaded module from its version resource: major << 16 | minor, 0 when it has none
static DWORD ModuleVersion(HMODULE m)
{
    HRSRC r = FindResourceW(m, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));   // VS_VERSION_INFO, RT_VERSION
    HGLOBAL g = r ? LoadResource(m, r) : nullptr;
    const uint8_t* p = g ? (const uint8_t*) LockResource(g) : nullptr;
    const DWORD n = r ? SizeofResource(m, r) : 0;
    for (DWORD i = 0; p && i + 16 <= n; i += 4)   // VS_FIXEDFILEINFO: its signature, then dwFileVersionMS
        if (*(const DWORD*) (p + i) == 0xFEEF04BD) return *(const DWORD*) (p + i + 8);
    return 0;
}

// once, at the first D3D12 device after libxess_fg.dll is loaded: XeSS-FG checks the vendor inside its context's
// creation, after its extension request (XefgNoteDevice)
static void XefgIntelVendor(void* device)
{
    if (!g_fgVendor || !device || g_fgVendorDone) return;
    HMODULE fg = GetModuleHandleW(L"libxess_fg.dll");
    if (!fg || InterlockedExchange(&g_fgVendorDone, 1)) return;
    const DWORD v = ModuleVersion(fg);
    if (v < 0x00010003)
    {
        FLog("libxess_fg.dll %lu.%lu: XeSS-FG gets the vendor DXVK reports (Intel's only from 1.3 on)", v >> 16, v & 0xffff);
        return;
    }
    IDXGIFactory4* f = nullptr;
    IDXGIAdapter1* a = nullptr;
    DXGI_ADAPTER_DESC1 d = {};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) return;
    if (SUCCEEDED(f->EnumAdapterByLuid(((ID3D12Device*) device)->GetAdapterLuid(), IID_PPV_ARGS(&a))) &&
        SUCCEEDED(a->GetDesc1(&d)) && d.VendorId != 0x8086 && wcsncmp(d.Description, L"Intel", 5) == 0 &&
        SelfModule(GET_MODULE_HANDLE_EX_FLAG_PIN))
    {
        static void* const hooks[4] = { (void*) Hook_GetDesc<0>, (void*) Hook_GetDesc<1>, (void*) Hook_GetDesc<2>,
                                        (void*) Hook_GetDesc<3> };
        IDXGIAdapter4* a4 = nullptr;
        const int slots = SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&a4))) ? 4 : 2;   // IDXGIAdapter1: GetDesc, GetDesc1
        if (a4) a4->Release();
        void** vt = *(void***) a;   // DXVK's adapters share one virtual table
        for (int i = 0; i < slots; ++i)
        {
            DWORD old;
            void** slot = &vt[kGetDescSlot[i]];
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            g_origGetDesc[i] = (PFN_GetDesc) *slot;
            *slot = hooks[i];
            VirtualProtect(slot, sizeof(void*), old, &old);
        }
        FLog("GPU '%ls' reported with vendor %04x: XeSS-FG and XeLL get 8086 (libxess_fg.dll %lu.%lu)", d.Description,
             d.VendorId, v >> 16, v & 0xffff);
    }
    if (a) a->Release();
    f->Release();
}

static bool g_fgWanted = false;
static volatile LONG g_fgHooked = 0;
static SRWLOCK g_fgHookLock = SRWLOCK_INIT;
// hooks the exports of the libxess_fg that is loaded now, once per load (Wuthering Waves loads it, unloads it and
// loads it again); returns false while there is none or it is not ready (still loading or being unloaded)
static bool XefgInstallHooks()
{
    HMODULE m = nullptr;
    // pinned while it is patched: an unload in between would leave half a hook table
    if (!GetModuleHandleExW(0, L"libxess_fg.dll", &m) || !m) return false;
    AcquireSRWLockExclusive(&g_fgHookLock);
    // hooked = this load's CreateContext jumps to our hook (a reload at the same address comes back unpatched)
    bool done = false;
    if (const uint8_t* c = (const uint8_t*) GetProcAddress(m, "xefgSwapChainD3D12CreateContext"))
        done = c[0] == 0xE9 && c + 5 + *(const int32_t*) (c + 1) == (const uint8_t*) Hook_XefgCreate;
    struct { const char* name; void* hook; void** orig; void* entry; } hooks[] = {
        { "xefgSwapChainD3D12CreateContext", (void*) Hook_XefgCreate, (void**) &g_fgCreate, nullptr },
        { "xefgSwapChainGetProperties", (void*) Hook_XefgGetProps, (void**) &g_fgGetProps, nullptr },
        { "xefgSwapChainD3D12GetProperties", (void*) Hook_XefgD3D12Props, (void**) &g_fgD3D12Props, nullptr },
        { "xefgSwapChainD3D12BuildPipelines", (void*) Hook_XefgBuild, (void**) &g_fgBuild, nullptr },
        { "xefgSwapChainD3D12InitFromSwapChain", (void*) Hook_XefgInit, (void**) &g_fgInit, nullptr },
        { "xefgSwapChainD3D12InitFromSwapChainDesc", (void*) Hook_XefgInitDesc, (void**) &g_fgInitDescFn, nullptr },
        { "xefgSwapChainSetNumInterpolatedFrames", (void*) Hook_XefgSetNum, (void**) &g_fgSetNum, nullptr },
        { "xefgSwapChainTagFrameConstants", (void*) Hook_XefgTagConstants, (void**) &g_fgTagConstants, nullptr },
        { "xefgSwapChainD3D12TagFrameResource", (void*) Hook_XefgTagRes, (void**) &g_fgTagRes, nullptr },
        { "xefgSwapChainSetUiCompositionState", (void*) Hook_XefgUiState, (void**) &g_fgUiState, nullptr },
    };
    bool ready = !done;
    for (auto& h : hooks)
        if (ready && !(h.entry = (void*) GetProcAddress(m, h.name))) ready = false;   // all of them, or none yet
    if (ready)
    {
        char path[MAX_PATH] = {}; GetModuleFileNameA(m, path, MAX_PATH);
        FgEvent("libxess_fg.dll at %p: %s", m, path);
        g_getPresentStatus = (GetPresentStatus)GetProcAddress(m, "xefgSwapChainGetLastPresentStatus");
        g_fgDebug = (DebugFeature)GetProcAddress(m, "xefgSwapChainEnableDebugFeature");
        g_fgVersion = (FgGetVersion)GetProcAddress(m, "xefgSwapChainGetVersion");
        g_fgSetLog = (PFN_XefgSetLog) GetProcAddress(m, "xefgSwapChainSetLoggingCallback");
        g_fgGetInit = (PFN_XefgGetInit) GetProcAddress(m, "xefgSwapChainD3D12GetInitializationParameters");
        g_fgDestroy = (PFN_XefgDestroy) GetProcAddress(m, "xefgSwapChainDestroy");
        for (auto& h : hooks)
        {
            // PatchThunk stores the original before the jmp goes live, so the hook never sees a null original
            bool ok = PatchThunk(h.entry, h.hook, h.orig, h.name);
            FLog("%s %s", h.name, ok ? "hooked" : "NOT hooked");
        }
        // apart from the set above: a library without it keeps the other hooks, and low latency then stays off unless
        // XeLL reports frame generation
        if (void* e = (void*) GetProcAddress(m, "xefgSwapChainSetEnabled"))
            FLog("xefgSwapChainSetEnabled %s", PatchThunk(e, (void*) Hook_XefgSetEnabled, (void**) &g_fgSetEnabled, "xefgSwapChainSetEnabled") ? "hooked" : "NOT hooked");
        // and the swap chain's getter, for the game's questions to the swap chain (ProxyHook); a new library has a
        // new virtual table
        g_fgScTries = 0;
        if (void* e = (void*) GetProcAddress(m, "xefgSwapChainD3D12GetSwapChainPtr"))
        {
            const bool ok = PatchThunk(e, (void*) Hook_XefgGetSwapChainPtr, (void**) &g_fgGetSc, "xefgSwapChainD3D12GetSwapChainPtr");
            if (!ok) g_fgGetSc = (PFN_XefgGetSwapChainPtr) e;   // not hooked: still there to ask (ProxyFromContext)
            FLog("xefgSwapChainD3D12GetSwapChainPtr %s", ok ? "hooked" : "NOT hooked");
        }
        g_fgHooked = 1;
        done = true;
    }
    ReleaseSRWLockExclusive(&g_fgHookLock);
    FreeLibrary(m);
    return done;
}

// every D3D12 extension request: libxess_fg asks for the extension while it creates a context, so this is where the
// hooks go in when the library loaded the shim itself
void XefgNoteDevice(const void* dev)
{
    if (!g_fgWanted) return;
    if (dev) g_fgDevice = const_cast<void*>(dev);
    XefgInstallHooks();
    XefgIntelVendor(g_fgDevice);
}

static DWORD WINAPI XefgThread(LPVOID)
{
    HANDLE ev = WatchStart(WATCH_XEFG);
    const ULONGLONG deadline = GetTickCount64() + kWatchTotalMs;
    // the install first (the library may have loaded before the notification was in place), and once more after the
    // last wait; a wake that finds it not ready (being unloaded) goes back to waiting for the next load
    while (!XefgInstallHooks() && WatchWait(ev, deadline, 10)) {}
    if (ev) WatchStop();
    if (!g_fgHooked) FLog("libxess_fg.dll never loaded");
    return 0;
}

void StartXefgHook()
{
    // the log (IGDEXT_XEFG_LOG=1), the frame generation override (XESS_FG), the low latency (its on/off source, after
    // StartXellHook set g_capAuto; the swap chain's frame latency goes by itself only with it), a frame latency that
    // IGDEXT_XEFG_LATENCY_FRAMES sets, the swap chain's images (IGDEXT_XEFG_SWAPCHAIN_IMAGES) or XeSS-FG's Present on
    // a thread of the shim (IGDEXT_XEFG_ASYNC, also read by StartXellHook) need the hooks
    char b[8];
    g_witcherUI = g_witcherGame && !(GetEnvironmentVariableA("IGDEXT_XEFG_AUTO_UI", b, sizeof(b)) == 1 && b[0] == '0');
    if (GetEnvironmentVariableA("XMX_OVERLAY_FG", overlayFG, MAX_PATH) >= MAX_PATH) overlayFG[0] = 0;
    g_fgLog = g_witcherUI || (GetEnvironmentVariableA("IGDEXT_XEFG_LOG", b, sizeof(b)) > 0 && atoi(b));
    bool raise = GetEnvironmentVariableA("XESS_FG", b, sizeof(b)) > 0 && atoi(b) >= 2;   // also 2..4: the game's own number
    g_fgVendor = raise && !(GetEnvironmentVariableA("IGDEXT_XEFG_VENDOR", b, sizeof(b)) > 0 && atoi(b) == 0);
    g_latSwitch = fglat::ReadLatencySwitch();
    g_imgSwitch = fglat::ReadImagesSwitch();
    if (g_latSwitch.bad) FLog("%s is none of auto, off and 1 to %d: ignored", fglat::kLatencySwitch, fglat::kVkd3dLatencyMax);
    if (g_imgSwitch.bad) FLog("%s is none of auto, off and %d to %d: ignored", fglat::kImagesSwitch, fglat::kImagesMin, fglat::kImagesMax);
    if (!g_witcherUI && !overlayFG[0] && !g_fgLog && !raise && !g_capAuto && !g_xefgAsync && g_latSwitch.mode != fglat::Fixed &&
        g_imgSwitch.mode == fglat::Off)
        return;
    g_fgWanted = true;
    if (XefgInstallHooks()) return;   // already loaded (it loaded the shim): hook now, not later
    if (!StartModuleRefThread(XefgThread)) FLog("XeFG hook thread not started (%lu)", GetLastError());
}
