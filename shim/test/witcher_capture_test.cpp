// Exercise the native capture on an isolated D3D12 device with known depth and velocities.
#include <windows.h>
#include <cstdio>
#include <cassert>
#define FLog printf
#include "../src/dll/WitcherCapture.h"
#define CHECK(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) { printf("failure %d %lx\n", __LINE__, (unsigned long)hr_); return 1; } } while (0)
int main()
{
    ID3D12Device* dev;
    CHECK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)));
    ID3D12CommandQueue* q;
    D3D12_COMMAND_QUEUE_DESC qd = {};
    CHECK(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)));
    ID3D12CommandAllocator* alloc;
    ID3D12GraphicsCommandList* cl;
    CHECK(dev->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&alloc)));
    CHECK(dev->CreateCommandList(0,qd.Type,alloc,nullptr,IID_PPV_ARGS(&cl)));
    WitcherCapture capture;
    capture.start(q);
    assert(capture.queue);
    ID3D12Resource* tex[2];
    ID3D12DescriptorHeap* heaps[2];
    for (UINT i=0; i<2; ++i)
    {
        D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd = {};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = 1130; rd.Height = 636;
        rd.SampleDesc.Count = rd.MipLevels = rd.DepthOrArraySize = 1;
        rd.Format = i ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G8X24_TYPELESS;
        rd.Flags = i ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        auto before = i ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_DEPTH_WRITE;
        CHECK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,before,nullptr,IID_PPV_ARGS(&tex[i])));
        D3D12_DESCRIPTOR_HEAP_DESC desc = {};
        desc.Type = i ? D3D12_DESCRIPTOR_HEAP_TYPE_RTV : D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        desc.NumDescriptors = 1;
        CHECK(dev->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heaps[i])));
        auto h = heaps[i]->GetCPUDescriptorHandleForHeapStart();
        if (i)
        {
            dev->CreateRenderTargetView(tex[i],nullptr,h);
            const float values[] = {0.125f,-0.5f,0,1};
            cl->ClearRenderTargetView(h,values,0,nullptr);
        }
        else
        {
            D3D12_DEPTH_STENCIL_VIEW_DESC view = {};
            view.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            dev->CreateDepthStencilView(tex[i],&view,h);
            cl->ClearDepthStencilView(h,D3D12_CLEAR_FLAG_DEPTH,0.75f,0,0,nullptr);
        }
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = tex[i];
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = (D3D12_RESOURCE_STATES)(i ? 0xc0 : 0xe0);
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cl->ResourceBarrier(1,&barrier);
    }
    for (UINT id : {299u,300u})
        for (UINT i=0; i<2; ++i)
            capture.tag(id,i+1,cl,tex[i],i ? 0xc0 : 0xe0,1130,636);
    CHECK(cl->Close());
    ID3D12CommandList* lists[] = {cl};
    q->ExecuteCommandLists(1,lists);
    for (int i=0; i<500 && capture.batch==1; ++i)
    {
        capture.tag(305,1,nullptr,nullptr,0,0,0);
        Sleep(10);
    }
    assert(capture.batch == 2);
    for (auto t : tex) t->Release();
    for (auto h : heaps) h->Release();
    capture.fence->Release();
    cl->Release(); alloc->Release(); q->Release(); dev->Release();
    puts("\nCapture finished");
}
