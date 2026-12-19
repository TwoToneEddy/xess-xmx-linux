// No GPU required. Compile in place of XefgHook.cpp and link the other shim objects.
#include "../src/dll/XefgHook.cpp"
#include <cassert>

static int ui = -1, feature = -1;
static const XefgFrameConstants* original;
static XefgFrameConstants received;
static bool forwarded;

int main()
{
    WitcherDiag d;
    for (auto bad : {"only,tag","ms,ms","marker,quietmv","half,marker","marker,marker","marker,reproject","reproject,quietmv","only,","ms,,tag","hudless,backbuffer","half,reverse","half,quietmv",
                     "invertjitter,jittery","ms,invalid","base,tag","junk"})
    {
        assert(!d.parse(bad));
        assert(!d.uiMode && d.debug == -1 && d.timeScale == 1 && d.mx == 1 && d.jy == 1);
    }
    XefgFrameConstants raw = {}, tmp;
    original = &raw;
    raw.view[4] = 0.7f;
    raw.proj[11] = 1;
    raw.reset = 1;
    raw.mvScaleX = 2;
    raw.mvScaleY = -2;
    raw.jitterX = 0.125f;
    raw.jitterY = -0.25f;
    raw.renderTime = 0.02f;
    const auto saved = raw;
    struct Compare { const char* mode; float x, y, jx, jy; };
    for (auto c : {Compare{"half",1,-1,0.125f,-0.25f}, Compare{"double",4,-4,0.125f,-0.25f},
                   Compare{"flipx",-2,-2,0.125f,-0.25f}, Compare{"flipy",2,2,0.125f,-0.25f},
                   Compare{"reverse",-2,2,0.125f,-0.25f}, Compare{"nojitter",2,-2,0,0},
                   Compare{"invertjitter",2,-2,-0.125f,0.25f}, Compare{"jittery",2,-2,0.125f,0.25f}})
    {
        assert(d.parse(c.mode) && d.apply(&raw, tmp) == &tmp && !d.apply(nullptr, tmp));
        assert(tmp.mvScaleX == c.x && tmp.mvScaleY == c.y && tmp.jitterX == c.jx && tmp.jitterY == c.jy);
    }

    assert(d.parse("backbuffer,ms,reproject") && d.marker && d.reproject && d.debug == -1);
    assert(d.parse("backbuffer,ms,only,marker") && d.marker && !d.reproject);
    WitcherCamera cam;
    cam.update(89,raw);
    cam.update(90,raw);
    assert(!cam.valid); // singular
    XefgFrameConstants c = {};
    c.mvScaleX=2; c.mvScaleY=-2;
    c.view[0]=c.view[5]=c.view[10]=c.view[15]=1;
    c.proj[0]=c.proj[5]=c.proj[11]=c.proj[14]=1;
    c.reset=1;
    cam.update(91,c);
    assert(!cam.valid);
    c.reset=0;
    cam.update(92,c);
    assert(cam.valid && cam.matrix[0]==1 && cam.matrix[15]==1);
    cam.update(100,c);
    assert(!cam.valid);
    c.view[12]=-0.125f;
    cam.update(101,c);
    assert(cam.valid && cam.matrix[8]==0.125f);
    c.reset=1;
    cam.update(102,c);
    assert(!cam.valid);
    assert(d.apply(&raw,tmp) == &tmp && tmp.mvScaleX == 2 && tmp.mvScaleY == -2);
    assert(d.parse("backbuffer,ms,only,quietmv") && !d.marker);
    assert(d.apply(&raw, tmp) == &tmp);
    assert(tmp.mvScaleX == 1.0f/65536 && tmp.mvScaleY == -1.0f/65536);
    assert(tmp.jitterX == raw.jitterX && tmp.jitterY == raw.jitterY && tmp.renderTime == 20);
    assert(d.debug == 0 && d.uiMode == 1 && !memcmp(&raw, &saved, sizeof(raw)));
    g_fgLog = true;
    g_fgVersion = [](uint16_t* v) { v[0]=1; v[1]=3; v[2]=1; return 0; };
    g_fgUiState = [](void*, uint32_t state) { ui = state; return 0; };
    g_fgDebug = [](void*, int f, uint32_t e, void* p) { assert(e == 1 && !p); feature=f; return 0; };
    g_fgTagConstants = [](void*, uint32_t id, const XefgFrameConstants* c) {
        assert(id == 42); received = *c; forwarded = c == original; return 17;
    };
    void* caller = (void*)&main;
    XefgInitParams params = {}, copy = {};
    params.uiMode = 2;
    params.initFlags = 9;
    assert(WitcherInit(&params, caller, copy) == &params);
    g_witcherUI = true;
    assert(WitcherInit(&params, (void*)&GetProcAddress, copy) == &params);
    params.uiMode = 1;
    assert(WitcherInit(&params, caller, copy) == &params);
    params.uiMode = 2;
    SetEnvironmentVariableA("IGDEXT_W3", nullptr);
    assert(WitcherInit(&params, caller, copy) == &copy && copy.uiMode == 0);
    ActivateWitcherDiag(&params);
    assert(feature == -1 && ui == -1);
    assert(Hook_XefgTagConstants(&params,42,&raw) == 17 && forwarded);
    SetEnvironmentVariableA("IGDEXT_W3", "ms,only,hudless,flipy,nojitter");
    assert(WitcherInit(&params, caller, copy) == &copy);
    assert(copy.uiMode == 4 && copy.initFlags == 9 && params.uiMode == 2);
    ActivateWitcherDiag(&params);
    assert(feature == 0 && ui == 1);
    Hook_XefgUiState(&params, 0);
    assert(ui == 1);
    Hook_XefgUiState(&copy, 0);
    assert(ui == 0);
    assert(Hook_XefgTagConstants(&copy,42,&raw) == 17 && forwarded);
    assert(Hook_XefgTagConstants(&params,42,&raw) == 17 && !forwarded);
    assert(received.renderTime == 20 && received.mvScaleY == 2 && received.jitterY == 0);
    assert(received.view[4] == raw.view[4] && received.proj[11] == 1 && received.reset == 1);
    assert(!memcmp(&raw,&saved,sizeof(raw)));
    SetEnvironmentVariableA("IGDEXT_W3", "tag,backbuffer");
    assert(WitcherInit(&params, caller, copy) == &copy && copy.uiMode == 1);
    ActivateWitcherDiag(&params);
    assert(feature == 1 && ui == 0);
    g_fgDebug = nullptr;
    ActivateWitcherDiag(&params);
    puts("Witcher diagnostics passed");
}
