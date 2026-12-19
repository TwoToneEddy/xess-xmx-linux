#pragma once
#include <cstdint>
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include "WitcherMarkerCS.h"
#include "WitcherCamera.h"

// Capture on the game's direct list, then filter and tag on our own direct list
// immediately before the matching Present. No change to the game's texture,
// descriptor heaps, pipeline or root arguments. Same queue, RV_ONLY_NOW.
struct WitcherMarker
{
    template<typename T> using Ref = Microsoft::WRL::ComPtr<T>;
    Ref<ID3D12Device> dev;
    Ref<ID3D12RootSignature> root;
    Ref<ID3D12PipelineState> pipeline;
    Ref<ID3D12Fence> fence;
    Ref<ID3D12Resource> buffer;
    Ref<ID3D12Resource> textures[4];
    ID3D12Resource* output = nullptr;
    Ref<ID3D12CommandQueue> queue;
    WitcherCamera camera;
    Ref<ID3D12Resource> depth;
    UINT depthId = 0, depthPitch = 0, depthW = 0, depthH = 0;
    bool reconstructed = false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
    struct Slot {
        Ref<ID3D12CommandAllocator> alloc;
        Ref<ID3D12GraphicsCommandList> list;
        UINT64 done = 0;
    } slots[6];
    UINT64 sequence = 0;
    UINT pendingId = 0;
    DWORD owner = 0;
    bool pending = false;
    bool failed = false;
    UINT w = 0, h = 0;

    // A display-mode switch can recreate the context, even on the same
    // device and queue. Retire GPU work before dropping the old allocation.
    bool restart(ID3D12CommandQueue* q)
    {
        if (queue)
        {
            const UINT64 end = sequence+1;
            if (SUCCEEDED(queue->Signal(fence.Get(),end)))
            {
                if (fence->GetCompletedValue()<end && FAILED(fence->SetEventOnCompletion(end,nullptr)))
                    return false;
            }
            else if (SUCCEEDED(dev->GetDeviceRemovedReason())) return false;
        }
        *this = WitcherMarker{};
        return q && init(q);
    }

    bool init(ID3D12CommandQueue* q)
    {
        if (!q || q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT ||
            FAILED(q->GetDevice(IID_PPV_ARGS(&dev)))) return false;
        auto serialize = (decltype(&D3D12SerializeRootSignature))GetProcAddress(
            GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
        if (!serialize) return false;
        D3D12_ROOT_PARAMETER params[3] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants.Num32BitValues = 20;
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        D3D12_ROOT_SIGNATURE_DESC rs = {};
        rs.NumParameters = 3;
        rs.pParameters = params;
        Ref<ID3DBlob> bytes;
        if (FAILED(serialize(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr)) ||
            FAILED(dev->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root))))
            return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps = {};
        ps.pRootSignature = root.Get();
        ps.CS = {kWitcherMarkerCS, sizeof(kWitcherMarkerCS)};
        if (FAILED(dev->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pipeline))) ||
            FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        for (auto& s : slots)
            if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&s.alloc))) ||
                FAILED(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,s.alloc.Get(),nullptr,IID_PPV_ARGS(&s.list))) ||
                FAILED(s.list->Close())) return false;
        queue = q;
        return true;
    }

    bool allocate(UINT width, UINT height)
    {
        // Keep a single high-water allocation across resolution changes. Only
        // the active rectangle is submitted to XeSS-FG. Queue order serializes reuse.
        D3D12_RESOURCE_DESC tex = {};
        tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        tex.Width = width;
        tex.Height = height;
        tex.DepthOrArraySize = tex.MipLevels = tex.SampleDesc.Count = 1;
        tex.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        UINT64 size = 0;
        dev->GetCopyableFootprints(&tex,0,1,0,&layout,nullptr,nullptr,&size);
        D3D12_RESOURCE_DESC buf = {};
        buf.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf.Width = size;
        buf.Height = buf.DepthOrArraySize = buf.MipLevels = buf.SampleDesc.Count = 1;
        buf.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        buf.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        return SUCCEEDED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&buf,D3D12_RESOURCE_STATE_COMMON,
                                                       nullptr,IID_PPV_ARGS(&buffer)));
    }

    // Match the game's texture extent as well as the tagged rectangle. Keep
    // cached sizes alive for submitted lists, including the initial 960x540.
    ID3D12Resource* texture(D3D12_RESOURCE_DESC rd)
    {
        for (auto& t : textures)
        {
            if (t)
            {
                auto desc = t->GetDesc();
                if (desc.Width == rd.Width && desc.Height == rd.Height) return t.Get();
                continue;
            }
            rd.Alignment = 0;
            rd.Flags = D3D12_RESOURCE_FLAG_NONE;
            rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
            if (FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr,IID_PPV_ARGS(&t)))) return nullptr;
            return t.Get();
        }
        return nullptr;
    }

    static void transition(ID3D12GraphicsCommandList* cl, ID3D12Resource* resource,
                           D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
    {
        D3D12_RESOURCE_BARRIER b = {};
        b.Transition = {resource,0,from,to};
        cl->ResourceBarrier(1,&b);
    }

    // D32S8 plane zero is a raw float per pixel. Copy the full plane and
    // retain the SDK's active extent for comparison with the motion tag.
    bool stageDepth(ID3D12GraphicsCommandList* cl, ID3D12Resource* src, UINT width, UINT height, UINT id)
    {
        depthPitch = 0;
        if (!queue || failed || !cl || !src || cl->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        auto rd=src->GetDesc();
        if (rd.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || rd.SampleDesc.Count!=1 ||
            rd.DepthOrArraySize!=1 || rd.MipLevels!=1 || rd.Format!=DXGI_FORMAT_R32G8X24_TYPELESS ||
            width>rd.Width || height>rd.Height) return false;
        UINT64 bytes=0;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp={};
        dev->GetCopyableFootprints(&rd,0,1,0,&fp,nullptr,nullptr,&bytes);
        constexpr UINT64 capacity = 2560*1600*4;
        if (!bytes || bytes>capacity || fp.Offset ||
            (fp.Footprint.Format!=DXGI_FORMAT_R32_TYPELESS && fp.Footprint.Format!=DXGI_FORMAT_R32_FLOAT))
            return false;
        if (!depth)
        {
            D3D12_RESOURCE_DESC bd={};
            bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width=capacity;
            bd.Height=bd.MipLevels=bd.DepthOrArraySize=bd.SampleDesc.Count=1;
            bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES hp={D3D12_HEAP_TYPE_DEFAULT};
            if (FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,
                D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&depth)))) return false;
        }
        D3D12_TEXTURE_COPY_LOCATION from={}, to={};
        from.pResource=src;
        from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource=depth.Get();
        to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint=fp;
        const auto read=(D3D12_RESOURCE_STATES)0xe0;
        transition(cl,src,read,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cl->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        transition(cl,src,D3D12_RESOURCE_STATE_COPY_SOURCE,read);
        depthId=id; depthPitch=fp.Footprint.RowPitch; depthW=width; depthH=height;
        return true;
    }

    bool stage(ID3D12GraphicsCommandList* cl, ID3D12Resource* src, UINT width, UINT height, UINT id)
    {
        if (!queue || failed || pending || !cl || !src || !width || !height ||
            cl->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        if (!owner) owner = GetCurrentThreadId();
        if (owner != GetCurrentThreadId()) return false;
        auto rd = src->GetDesc();
        if (rd.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || rd.SampleDesc.Count != 1 ||
            rd.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || rd.DepthOrArraySize != 1 ||
            rd.MipLevels != 1 || width > rd.Width || height > rd.Height) return false;
        if (!buffer && !allocate(1920,1200)) { failed = true; return false; }
        if (width > layout.Footprint.Width || height > layout.Footprint.Height) return false;
        output = texture(rd);
        if (!output) return false;
        Slot& s = slots[sequence % 6];
        auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX || completed < s.done) return false;
        if (FAILED(s.alloc->Reset()) || FAILED(s.list->Reset(s.alloc.Get(),pipeline.Get())))
        { failed = true; return false; }

        // Buffers promote to COPY_DEST and decay to COMMON upon queue submission.
        D3D12_TEXTURE_COPY_LOCATION from = {}, to = {};
        from.pResource = src;
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource = buffer.Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint = layout;
        D3D12_BOX region = {0,0,0,width,height,1};
        const auto read = (D3D12_RESOURCE_STATES)0xc0;
        transition(cl,src,read,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cl->CopyTextureRegion(&to,0,0,0,&from,&region);
        transition(cl,src,D3D12_RESOURCE_STATE_COPY_SOURCE,read);
        w = width; h = height; pendingId = id; pending = true;
        return true;
    }

    template<class Tag> bool submit(Tag tag)
    {
        if (!pending || failed) return false;
        Slot& s = slots[sequence % 6];
        auto* cl = s.list.Get();
        transition(cl,buffer.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cl->SetComputeRootSignature(root.Get());
        cl->SetComputeRootUnorderedAccessView(0,buffer->GetGPUVirtualAddress());
        reconstructed = camera.valid && camera.frame==pendingId && depthPitch && depthId==pendingId &&
                        depthW==w && depthH==h;
        UINT args[] = {w,h,layout.Footprint.RowPitch,reconstructed ? depthPitch : 0u};
        cl->SetComputeRoot32BitConstants(1,4,args,0);
        cl->SetComputeRoot32BitConstants(1,16,camera.matrix,4);
        // A zero stride disables the SRV load on first frames, cuts, and missing tags.
        cl->SetComputeRootShaderResourceView(2,depth ? depth->GetGPUVirtualAddress() : 0);
        depthPitch=0;
        cl->Dispatch((w+15)/16,(h+15)/16,1);
        transition(cl,buffer.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from = {}, to = {};
        from.pResource = buffer.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = layout;
        to.pResource = output;
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_BOX region = {0,0,0,w,h,1};
        cl->CopyTextureRegion(&to,0,0,0,&from,&region);
        const auto read = (D3D12_RESOURCE_STATES)0xc0;
        transition(cl,output,D3D12_RESOURCE_STATE_COPY_DEST,read);
        pending = false;
        bool ok = tag(cl,output,pendingId,w,h);
        transition(cl,output,read,D3D12_RESOURCE_STATE_COPY_DEST);
        if (FAILED(cl->Close())) { failed = true; return false; }
        ID3D12CommandList* lists[] = {cl};
        queue->ExecuteCommandLists(1,lists);
        s.done = ++sequence;
        failed = FAILED(queue->Signal(fence.Get(),s.done)) || !ok;
        return !failed;
    }
};
