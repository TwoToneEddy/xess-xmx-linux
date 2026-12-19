#pragma once
#include <cstdint>
#include <cstring>

// XeSS-FG 1.3.1. The game owns the original constants and can reuse them.
struct XefgFrameConstants { float view[16], proj[16], jitterX, jitterY, mvScaleX, mvScaleY; uint32_t reset; float renderTime; };
static_assert(sizeof(XefgFrameConstants) == 152);

struct WitcherDiag
{
    uint32_t uiMode = 0; // AUTO. 1 interpolates the backbuffer, 4 extracts UI from backbuffer + HUD-less.
    int debug = -1;      // -1 untouched, 0 show only interpolation, 1 tag generated frames
    bool marker = false, reproject = false;
    int timeScale = 1;
    float mx = 1, my = 1, jx = 1, jy = 1;

    // Atomic parse: a typo, duplicate or conflicting option discards the whole override.
    bool parse(const char* options)
    {
        *this = {};
        WitcherDiag next;
        bool mv = false, jitter = false;
        if (!options || !*options || !strcmp(options, "base")) return true;
        for (const char* p = options; ; )
        {
            const size_t n = strcspn(p, ",");
            auto is = [&](const char* s) { return strlen(s) == n && !strncmp(s, p, n); };
            if (is("ms") && next.timeScale == 1) next.timeScale = 1000;
            else if (is("only") && next.debug < 0) next.debug = 0;
            else if (is("tag") && next.debug < 0) next.debug = 1;
            else if (is("backbuffer") && !next.uiMode) next.uiMode = 1;
            else if (is("hudless") && !next.uiMode) next.uiMode = 4;
            else if (!mv && (is("marker") || is("reproject")))
            {
                next.marker = mv = true;
                next.reproject = is("reproject");
            }
            else if (!mv && (is("quietmv") || is("half") || is("double") || is("flipx") || is("flipy") || is("reverse")))
            {
                mv = true;
                // Keep scales nonzero, but even a (2,2) texel moves <0.04 px at 1080p.
                if (is("quietmv")) next.mx = next.my = 1.0f / 131072;
                else if (is("half")) next.mx = next.my = 0.5f;
                else if (is("double")) next.mx = next.my = 2;
                else
                {
                    if (!is("flipy")) next.mx = -1;
                    if (!is("flipx")) next.my = -1;
                }
            }
            else if (!jitter && (is("nojitter") || is("jittery") || is("invertjitter")))
            {
                jitter = true;
                next.jy = is("nojitter") ? 0 : -1;
                if (!is("jittery")) next.jx = next.jy;
            }
            else return false;
            if (!p[n]) break;
            p += n + 1;
        }
        *this = next;
        return true;
    }

    const XefgFrameConstants* apply(const XefgFrameConstants* in, XefgFrameConstants& out) const
    {
        if (!in || (timeScale == 1 && mx == 1 && my == 1 && jx == 1 && jy == 1)) return in;
        out = *in;
        out.renderTime *= timeScale;
        out.mvScaleX *= mx;
        out.mvScaleY *= my;
        out.jitterX *= jx;
        out.jitterY *= jy;
        return &out;
    }
};
