#pragma once
#include <d3d12.h>
#include <cstdio>
#include <cstdint>
#include <algorithm>

// One native Witcher 3 context, one render thread, six frames per launch.
// Use plane 0 only. Depth/stencil copies must cover the whole subresource.
struct WitcherCapture
{
    struct Sample
    {
        ID3D12Resource* readback = nullptr;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
        UINT64 bytes = 0;
        UINT w = 0, h = 0;
    };
    Sample samples[2][2] = {};
    ID3D12CommandQueue* queue = nullptr; // borrowed from the active swap chain
    ID3D12Fence* fence = nullptr;
    DWORD thread = 0;
    UINT batch = 1;
    bool signalled = false;

    void start(ID3D12CommandQueue* q)
    {
        if (!q || queue || q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
        ID3D12Device* device = nullptr;
        if (FAILED(q->GetDevice(IID_PPV_ARGS(&device)))) return;
        HRESULT hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        device->Release();
        if (SUCCEEDED(hr)) queue = q;
        FLog("W3 capture start hr=0x%lx", (unsigned long)hr);
    }

    bool record(Sample& s, ID3D12GraphicsCommandList* cl, ID3D12Resource* res,
                UINT type, UINT state, UINT w, UINT h)
    {
        if (!cl || !res || s.readback || cl->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        auto rd = res->GetDesc();
        if (rd.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || rd.SampleDesc.Count != 1 ||
            rd.DepthOrArraySize != 1 || rd.MipLevels != 1 || !w || !h || w > rd.Width || h > rd.Height ||
            rd.Width > 4096 || rd.Height > 2160 ||
            (type == 1 ? (rd.Format != DXGI_FORMAT_R32G8X24_TYPELESS || state != 0xe0)
                       : (rd.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || state != 0xc0))) return false;
        ID3D12Device* device = nullptr;
        if (FAILED(res->GetDevice(IID_PPV_ARGS(&device)))) return false;
        device->GetCopyableFootprints(&rd, 0, 1, 0, &s.layout, nullptr, nullptr, &s.bytes);
        if (!s.bytes || s.bytes > 40 * 1024 * 1024 || s.layout.Offset)
        {
            device->Release();
            return false;
        }
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd = {};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = s.bytes;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HRESULT hr = device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&s.readback));
        device->Release();
        if (FAILED(hr)) return false;
        s.w = w;
        s.h = h;
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = res;
        barrier.Transition.Subresource = 0;
        barrier.Transition.StateBefore = (D3D12_RESOURCE_STATES)state;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
        src.pResource = res;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = s.readback;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = s.layout;
        cl->ResourceBarrier(1, &barrier);
        cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        cl->ResourceBarrier(1, &barrier);
        return true;
    }

    void save(Sample& s, UINT id, UINT type)
    {
        if (!s.readback) return;
        void* p = nullptr;
        D3D12_RANGE range = {0, (SIZE_T)s.bytes};
        bool ok = false;
        if (SUCCEEDED(s.readback->Map(0, &range, &p)))
        {
            char path[96];
            snprintf(path, sizeof(path), "C:\\w3fg-%u-%s.bin", id, type == 1 ? "depth" : "mv");
            if (FILE* f = fopen(path, "wb"))
            {
                auto& fp = s.layout.Footprint;
                UINT header[] = {s.w, s.h, fp.RowPitch, (UINT)fp.Format, fp.Width, fp.Height};
                ok = fwrite(header, sizeof(header), 1, f) && fwrite(p, (size_t)s.bytes, 1, f);
                if (fclose(f)) ok = false;
            }
            D3D12_RANGE none = {};
            s.readback->Unmap(0, &none);
        }
        FLog("W3 capture frame=%u type=%u %ux%u format=%u bytes=%llu saved=%d", id, type,
             s.w, s.h, (UINT)s.layout.Footprint.Format, (unsigned long long)s.bytes, (int)ok);
        s.readback->Release();
        s = {};
    }

    void tag(UINT id, UINT type, ID3D12GraphicsCommandList* cl, ID3D12Resource* res, UINT state, UINT w, UINT h)
    {
        if (!queue || batch > 3 || (type != 1 && type != 2)) return;
        if (!thread) thread = GetCurrentThreadId();
        if (thread != GetCurrentThreadId()) return;
        const UINT end = batch * 300;
        if (id == end - 1 || id == end)
        {
            if (!record(samples[id + 1 - end][type - 1], cl, res, type, state, w, h))
                FLog("W3 capture skipped id=%u type=%u", id, type);
        }
        // The game submits these lists before Present on the direct queue. Queue a fence
        // several presents later, then poll without stalling the game or calling Wait.
        if (id < end + 5) return;
        if (!signalled)
        {
            if (FAILED(queue->Signal(fence, batch))) { batch = 4; FLog("W3 capture signal failed"); }
            else signalled = true;
            return;
        }
        UINT64 completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX || completed < batch) return;
        for (UINT i = 0; i < 2; ++i)
            for (UINT j = 0; j < 2; ++j)
                save(samples[i][j], end - 1 + i, j + 1);
        signalled = false;
        if (++batch > 3) { fence->Release(); fence = nullptr; queue = nullptr; }
    }
};
