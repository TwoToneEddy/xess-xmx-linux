#pragma once
#include "WitcherDiag.h"
#include <algorithm>
#include <cmath>

// Row vectors as supplied by the native game. Solve currentVP * transform =
// previousVP in double precision to cancel the large world-space translations.
struct WitcherCamera
{
    XefgFrameConstants last = {};
    uint32_t frame = 0;
    bool seen = false, valid = false;
    float matrix[16] = {};

    static bool compute(const XefgFrameConstants& cur, const XefgFrameConstants& prev, float* result)
    {
        double a[4][8] = {};
        for (int i=0;i<4;++i)
            for (int j=0;j<4;++j)
                for (int k=0;k<4;++k)
                {
                    a[i][j] += double(cur.view[i*4+k])*cur.proj[k*4+j];
                    a[i][j+4] += double(prev.view[i*4+k])*prev.proj[k*4+j];
                }
        for (int col=0;col<4;++col)
        {
            int row=col;
            for (int r=col+1;r<4;++r)
                if (std::abs(a[r][col])>std::abs(a[row][col])) row=r;
            if (row!=col) std::swap(a[row],a[col]);
            double pivot=a[col][col];
            if (std::abs(pivot)<1e-12) return false;
            for (auto& v:a[col]) v/=pivot;
            for (int r=0;r<4;++r) if (r!=col)
            {
                double scale=a[r][col];
                for (int j=0;j<8;++j) a[r][j]-=scale*a[col][j];
            }
        }
        for (int i=0;i<16;++i)
        {
            result[i]=float(a[i/4][4+i%4]);
            if (!std::isfinite(result[i])) return false;
        }
        return true;
    }

    void update(uint32_t id, const XefgFrameConstants& c)
    {
        valid = seen && !c.reset && id == frame+1 && c.mvScaleX==2 && c.mvScaleY==-2 &&
                compute(c,last,matrix);
        seen = true;
        frame = id;
        last = c;
    }
};
