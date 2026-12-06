#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace CrashOut
{
    struct BlendPoint2D { float x=0,y=0; };

    // Freeform Cartesian blend space: each other sample defines a projection
    // along the segment between the two motions. The smallest projection band
    // determines influence. Normalize the non-negative weights to sum to one.
    // Exact sample points play that clip exclusively; outside the sample hull
    // the nearest region continues to blend without negative weights.
    inline std::vector<double> BlendWeights2D(const std::vector<BlendPoint2D>& samples,float x,float y)
    {
        std::vector<double> weights(samples.size(),0.0);
        if(samples.empty()) return weights;
        if(!std::isfinite(x) || !std::isfinite(y))
        {weights.front()=1;return weights;}
        for(size_t i=0;i<samples.size();++i)
            if(samples[i].x==x && samples[i].y==y)
            {weights[i]=1;return weights;}
        double sum=0;
        for(size_t i=0;i<samples.size();++i)
        {
            double w=1;
            const auto& a=samples[i];
            for(size_t j=0;j<samples.size() && w>0;++j)
            {
                if(i==j) continue;
                const double dx=double(samples[j].x)-a.x,dy=double(samples[j].y)-a.y;
                const double length2=dx*dx+dy*dy;
                if(length2==0) continue; // duplicate positions rejected by graph validation
                const double projection=((double(x)-a.x)*dx+(double(y)-a.y)*dy)/length2;
                w=(std::min)(w,std::clamp(1.0-projection,0.0,1.0));
            }
            weights[i]=w;sum+=w;
        }
        if(sum>0 && std::isfinite(sum))
            for(auto& weight:weights) weight/=sum;
        else
        {
            std::fill(weights.begin(),weights.end(),0);
            weights.front()=1;
        }
        return weights;
    }
}
