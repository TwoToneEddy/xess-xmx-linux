#include "../src/dll/WitcherMarker.h"
#include <cstdio>
#include <cassert>
#include <cstring>
#include <vector>
#include <cstdint>
#define CHECK(expr) do { HRESULT result=(expr); if(FAILED(result)){printf("failure at line %d %lx\n",__LINE__,(unsigned long)result);return 1;} } while(0)
int main()
{
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D12Device> dev;
    CHECK(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> q;
    D3D12_COMMAND_QUEUE_DESC qd = {};
    CHECK(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)));
    WitcherMarker m;
    assert(m.restart(q.Get()));
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    CHECK(dev->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&alloc)));
    CHECK(dev->CreateCommandList(0,qd.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
    auto* cl = list.Get();
    D3D12_RESOURCE_DESC tex = {};
    tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width=1130; tex.Height=636;
    tex.DepthOrArraySize=tex.MipLevels=tex.SampleDesc.Count=1;
    tex.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
    D3D12_HEAP_PROPERTIES hp={D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> src,upload,download;
    CHECK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&tex,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&src)));
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp = {};
    UINT64 bytes;
    dev->GetCopyableFootprints(&tex,0,1,0,&fp,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC buf = {};
    buf.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    buf.Width=bytes;
    buf.Height=buf.MipLevels=buf.DepthOrArraySize=buf.SampleDesc.Count=1;
    buf.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hp.Type=D3D12_HEAP_TYPE_UPLOAD;
    CHECK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&buf,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
    hp.Type=D3D12_HEAP_TYPE_READBACK;
    CHECK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&buf,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&download)));
    const auto read=(D3D12_RESOURCE_STATES)0xc0;
    auto depthDesc=tex;
    depthDesc.Format=DXGI_FORMAT_R32G8X24_TYPELESS;
    depthDesc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    ComPtr<ID3D12Resource> depth;
    hp.Type=D3D12_HEAP_TYPE_DEFAULT;
    CHECK(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&depthDesc,D3D12_RESOURCE_STATE_DEPTH_WRITE,nullptr,IID_PPV_ARGS(&depth)));
    ComPtr<ID3D12DescriptorHeap> heap;
    D3D12_DESCRIPTOR_HEAP_DESC hd={D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1};
    CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
    auto dsv=heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_DEPTH_STENCIL_VIEW_DESC view={};
    view.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    view.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
    dev->CreateDepthStencilView(depth.Get(),&view,dsv);
    int sample=0;
    for (UINT id : {299u,300u,599u,600u,899u,900u,299u,300u,599u,600u})

    {
        ++sample;
        if (sample>=8)
        {
            // Same queue on reinit, then replace the queue. Simulate stale ownership.
            m.owner=0xffffffff;
            if(sample==9)
            {
                ComPtr<ID3D12CommandQueue> other;
                CHECK(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&other)));
                q=other;
            }
            assert(m.restart(q.Get()) && !m.sequence && !m.owner && !m.camera.seen);
        }
        char path[64];
        snprintf(path,sizeof(path),"w3fg-%u-mv.bin",id);
        FILE* f=fopen(path,"rb"); assert(f);
        UINT hdr[6];
        assert(fread(hdr,sizeof(hdr),1,f)==1 && hdr[2]==fp.Footprint.RowPitch);
        std::vector<unsigned char> data(bytes);
        assert(fread(data.data(),bytes,1,f)==1);
        fclose(f);
        void* p;
        CHECK(upload->Map(0,nullptr,&p));
        memcpy(p,data.data(),bytes);
        upload->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION a={},b={};
        a.pResource=upload.Get(); a.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint=fp;
        b.pResource=src.Get(); b.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        cl->CopyTextureRegion(&b,0,0,0,&a,nullptr);
        m.transition(cl,src.Get(),D3D12_RESOURCE_STATE_COPY_DEST,read);
        if(sample>=8)
        {
            XefgFrameConstants prev = {};
            prev.mvScaleX=2; prev.mvScaleY=-2;
            prev.view[0]=prev.view[5]=prev.view[10]=prev.view[15]=1;
            prev.proj[0]=prev.proj[5]=prev.proj[11]=prev.proj[14]=1;
            auto now=prev;
            prev.view[12]=0.5f;
            prev.view[13]=-0.25f;
            if (sample==9) { prev.view[12]=prev.view[13]=0; prev.proj[8]=0.125f; }
            if (sample==10) now.reset=1;
            m.camera.update(id-1,prev);
            m.camera.update(id,now);
            cl->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,sample==9 ? 0.f : 0.5f,0,0,nullptr);
            const auto depthRead=(D3D12_RESOURCE_STATES)0xe0;
            m.transition(cl,depth.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,depthRead);
            assert(m.stageDepth(cl,depth.Get(),1130,636,id));
            m.transition(cl,depth.Get(),depthRead,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        }
        assert(m.stage(cl,src.Get(),1130,636,id));
        m.transition(cl,src.Get(),read,D3D12_RESOURCE_STATE_COPY_DEST);
        CHECK(cl->Close());
        ID3D12CommandList* lists[]={cl};
        q->ExecuteCommandLists(1,lists);
        assert(m.submit([&](auto* cmd,auto* out,UINT frame,UINT w,UINT h){
            assert(frame==id && w==1130 && h==636);
            a.pResource=download.Get(); b.pResource=out;
            m.transition(cmd,out,read,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_BOX box={0,0,0,w,h,1};
            cmd->CopyTextureRegion(&a,0,0,0,&b,&box);
            m.transition(cmd,out,D3D12_RESOURCE_STATE_COPY_SOURCE,read);
            return true;
        }));
        CHECK(m.fence->SetEventOnCompletion(m.sequence,nullptr));
        CHECK(download->Map(0,nullptr,&p));
        unsigned markers=0, errors=0;
        for(UINT y=0;y<636;y++) for(UINT x=0;x<1130;x++){
            UINT offset=y*hdr[2]+x*8;
            uint64_t v;
            memcpy(&v,data.data()+offset,8);
            if(v==0x40004000ULL){
                // With z=0.5, perspective translation yields (+1/8,+1/16).
                // At sky depth a projection shift gives (+1/16,0). Reset clears both.
                v=sample==8 ? 0x2c003000u : sample==9 ? 0x00002c00u : 0u;
                markers++;
            }
            if(memcmp(&v,(char*)p+offset,8))errors++;
        }
        download->Unmap(0,nullptr);
        printf("id %u markers %u camera %d errors %u\n",id,markers,(int)m.reconstructed,errors);
        assert(m.reconstructed==(sample==8 || sample==9));
        assert(markers>0 && errors==0);
        CHECK(alloc->Reset());
        CHECK(cl->Reset(alloc.Get(),nullptr));
    }
}
