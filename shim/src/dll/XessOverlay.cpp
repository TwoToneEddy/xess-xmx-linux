// Optional sampling for xmx-overlay.sh --details. Only install on an extension
// request, outside DllMain. Recheck on later requests in case XeSS was reloaded.
#include "XellHook.h"
#include <atomic>
#include <cstring>

namespace {
// Common x64 prefixes from Intel's xess_d3d11.h and xess_d3d12.h.
struct ExecuteParams {
    void* textures[6];
    float jitterX, jitterY, exposure;
    uint32_t reset, width, height;
};
static_assert(offsetof(ExecuteParams, width) == 64);
struct InitParams {
    uint32_t width, height, quality, flags;
    // Space for both APIs' remaining node masks, heaps, offsets and library.
    uint64_t rest[16];
};
using GetInit = int32_t (*)(void*, InitParams*);
using SrGetVersion = int32_t (*)(uint16_t*);
using Execute11 = int32_t (*)(void*, const ExecuteParams*);
using Execute12 = int32_t (*)(void*, void*, const ExecuteParams*);
Execute11 execute11;
Execute12 execute12;
SRWLOCK installLock = SRWLOCK_INIT;
std::atomic<ULONGLONG> nextSample{0};

struct Sampler {
    char path[MAX_PATH];
    GetInit getInit;
    SrGetVersion getVersion;

    void sample(void* ctx, const ExecuteParams* args) const
    {
        ULONGLONG now = GetTickCount64(), next = nextSample.load();
        if (!args || now < next || !nextSample.compare_exchange_strong(next, now + 250)) return;
        // Query after Execute, so an Init that loaded the shim is covered too.
        InitParams init = {};
        uint16_t v[4] = {};
        if (getInit(ctx, &init) != 0 || !init.width || !init.height) return;
        if (getVersion) getVersion(v);
        FILE* out = fopen(path, "w");
        if (!out) return;
        fprintf(out, "SR %u.%u.%u %ux%u %ux%u %u\n", v[0], v[1], v[2],
                args->width, args->height, init.width, init.height, init.quality);
        fclose(out);
    }
} dx11, dx12;

int32_t ExecuteD3D11(void* ctx, const ExecuteParams* args)
{
    int32_t r = execute11(ctx, args);
    if (!r) dx11.sample(ctx, args);
    return r;
}
int32_t ExecuteD3D12(void* ctx, void* list, const ExecuteParams* args)
{
    int32_t r = execute12(ctx, list, args);
    if (!r) dx12.sample(ctx, args);
    return r;
}
}

void XessOverlayInstall(bool d3d11)
{
    char path[MAX_PATH];
    DWORD len = GetEnvironmentVariableA("XMX_OVERLAY_SR", path, MAX_PATH);
    if (!len || len >= MAX_PATH) return;
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(0, d3d11 ? L"libxess_dx11.dll" : L"libxess.dll", &m)) return;
    AcquireSRWLockExclusive(&installLock);
    const char* name = d3d11 ? "xessD3D11Execute" : "xessD3D12Execute";
    auto entry = (uint8_t*)GetProcAddress(m, name);
    auto hook = d3d11 ? (void*)ExecuteD3D11 : (void*)ExecuteD3D12;
    auto getInit = (GetInit)GetProcAddress(m, d3d11 ? "xessD3D11GetInitParams" : "xessD3D12GetInitParams");
    if (entry && entry[0] == 0xe9 && getInit)
    {
        int32_t delta;
        memcpy(&delta, entry + 1, sizeof(delta));
        if (entry + 5 + delta != hook)
        {
            Sampler& sampler = d3d11 ? dx11 : dx12;
            memcpy(sampler.path, path, len + 1);
            sampler.getInit = getInit;
            sampler.getVersion = (SrGetVersion)GetProcAddress(m, "xessGetVersion");
            PatchThunk(entry, hook, d3d11 ? (void**)&execute11 : (void**)&execute12, name);
        }
    }
    ReleaseSRWLockExclusive(&installLock);
    FreeLibrary(m);
}
