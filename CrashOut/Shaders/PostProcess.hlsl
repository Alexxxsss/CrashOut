// Forward-renderer post FX. Reuse the existing directional light/shadow bindings.
#include "ShaderData.hlsli"

Texture2D<float4> SceneColor : register(t8);
Texture2D<float> SceneDepth : register(t9);
Texture2D<float4> BloomTexture : register(t10);
Texture2D<float> ExposureTexture : register(t11);
Texture2D<float4> VolumeTexture : register(t12);
SamplerState LinearClamp : register(s2);
SamplerState PointClamp : register(s3);

cbuffer PostBuffer : register(b4)
{
    row_major float4x4 inverseView, previousVP;
    float4 eye;         // world position, reserved
    float4 size;        // inverse width/height, width/height
    float4 grade;       // exposure multiplier, contrast, saturation, temperature
    float4 bloomAO;     // bloom intensity, threshold, AO strength, AO radius
    float4 volumeLens;  // volume strength, distance, DOF strength, focus distance
    float4 lensFinish;  // focus range, motion strength, vignette, sharpening
    float4 temporal;    // auto exposure, valid prior exposure, blend, FXAA
    float4 direction;   // xy: blur offset, z: color grading enabled, w: reserved
    float4 projection;  // P11, P22, P33, P43 of LH perspective projection
};

struct Fullscreen
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

Fullscreen FullscreenVS(uint id : SV_VertexID)
{
    Fullscreen o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.position = float4(o.uv * float2(2,-2) + float2(-1,1), 0, 1);
    return o;
}

float Luminance(float3 c) { return dot(c, float3(.2126,.7152,.0722)); }
float3 ColorAt(float2 uv) { return clamp(SceneColor.SampleLevel(LinearClamp,uv,0).rgb,0,60000.0); }
float DepthAt(float2 uv) { return SceneDepth.SampleLevel(PointClamp,uv,0); }
// For D3D's LH perspective depth d = P33 + P43 / viewZ.
// AO and DOF need only view-space coordinates, not two matrix transforms
// per depth tap. The camera uses a standard forward-Z perspective projection.
float ViewZ(float depth) { return -projection.w / max(projection.z-depth,1e-8); }
float3 ViewPosition(float2 uv, float z)
{
    return float3((uv*float2(2,-2)+float2(-1,1))*z/projection.xy,z);
}
float3 WorldOffset(float2 uv, float depth)
{
    return mul(float4(ViewPosition(uv,ViewZ(depth)),0),inverseView).xyz;
}
float3 WorldAt(float2 uv, float depth)
{
    return WorldOffset(uv,depth)+eye.xyz;
}
float Exposure()
{
    [branch] if (temporal.x > .5) return grade.x * ExposureTexture.Load(int3(0,0,0));
    return grade.x;
}

float4 LogLuminance(Fullscreen i) : SV_Target
{
    // Stratified 4x4 grid in each cell: a 64x64 image-wide meter.
    float total = 0;
    [unroll] for (int y=0;y<4;y++) [unroll] for (int x=0;x<4;x++)
    {
        float2 offset = (float2(x,y)-1.5)/64.0;
        total += log2(clamp(Luminance(ColorAt(i.uv+offset)),.001,64));
    }
    return total / 16.0;
}

float4 AdaptExposure(Fullscreen i) : SV_Target
{
    float logAverage = 0;
    [loop] for (int y=0;y<16;y++) [loop] for (int x=0;x<16;x++)
        logAverage += SceneColor.Load(int3(x,y,0)).r;
    float target = clamp(.18 / exp2(logAverage/256.0), .0625, 16);
    [branch] if (temporal.y > .5)
        target = lerp(ExposureTexture.Load(int3(0,0,0)),target,temporal.z);
    return target;
}

float3 BloomPrefilter(float3 color, float exposure)
{
    float3 c = min(color*exposure,60000.0);
    float threshold = max(bloomAO.y,0);
    float brightness = max(c.r,max(c.g,c.b));
    float knee = max(.001,threshold*.5);
    float soft = clamp(brightness-threshold+knee,0,2*knee);
    soft = soft*soft/(4*knee);
    return c*max(soft,brightness-threshold)/max(brightness,.001);
}

float4 ExtractBloom(Fullscreen i) : SV_Target
{
    // Threshold each tap before averaging so small HDR highlights are not
    // averaged below the threshold during quarter-resolution downsampling.
    float exposure = Exposure();
    float3 c = BloomPrefilter(ColorAt(i.uv+size.xy*float2(-1,-1)),exposure) +
               BloomPrefilter(ColorAt(i.uv+size.xy*float2(1,-1)),exposure) +
               BloomPrefilter(ColorAt(i.uv+size.xy*float2(-1,1)),exposure) +
               BloomPrefilter(ColorAt(i.uv+size.xy*float2(1,1)),exposure);
    return float4(c*.25,1);
}

float4 BlurBloom(Fullscreen i) : SV_Target
{
    // Five bilinear samples approximate a nine-tap Gaussian.
    float3 c = ColorAt(i.uv)*.227027;
    c += (ColorAt(i.uv+direction.xy*1.384615)+ColorAt(i.uv-direction.xy*1.384615))*.316216;
    c += (ColorAt(i.uv+direction.xy*3.230769)+ColorAt(i.uv-direction.xy*3.230769))*.070270;
    return float4(c,1);
}

float SunVisibility(float3 p)
{
    if (cShadowSettings.x < .5) return 1;
    float4 lightClip = mul(float4(p,1),cShadowViewProjection);
    if (lightClip.w <= 0) return 1;
    float3 q = lightClip.xyz/lightClip.w;
    float2 uv = q.xy*float2(.5,-.5)+.5;
    if (any(uv<0) || any(uv>1) || q.z<0 || q.z>1) return 1;
    return gShadowMap.SampleCmpLevelZero(gShadowSampler,uv,q.z-cShadowSettings.y);
}

float4 IntegrateVolume(float2 uv, float depth)
{
    if (cDirectionalCount == 0 || cDirectionalLights[0].colorIntensity.a <= 0) return 0;
    float3 delta = WorldOffset(uv,depth);
    float dist = length(delta);
    float3 ray = delta/max(dist,.0001);
    dist = min(dist,volumeLens.y);
    // Eight fixed samples, quarter-resolution; actual shadow-map occlusion.
    float stepLength = dist / 8;
    float density = .018*volumeLens.x;
    float transmittance = 1;
    float scattering = 0;
    float attenuation = exp(-density*stepLength);
    [unroll] for (int j=0;j<8;j++)
    {
        float3 p = eye.xyz + ray * ((j+.5)*stepLength);
        scattering += transmittance * (1-attenuation) * SunVisibility(p);
        transmittance *= attenuation;
    }
    float mu = dot(ray,-cDirectionalLights[0].direction.xyz);
    float phase = .3 + .7*pow(saturate(mu*.5+.5),4);
    return float4(clamp(scattering*phase*cDirectionalLights[0].colorIntensity.rgb*
        cDirectionalLights[0].colorIntensity.a,0,60000.0),1-transmittance);
}

float4 Volumetric(Fullscreen i) : SV_Target
{
    return IntegrateVolume(i.uv,DepthAt(i.uv));
}

// Bilateral upsampling: only mix quarter-resolution volume samples with
// compatible scene depth. At a thin silhouette with no compatible sample,
// integrate that pixel directly instead of letting foreground/background bleed.
float4 UpsampleVolume(float2 uv, float depth)
{
    uint width, height;
    VolumeTexture.GetDimensions(width,height);
    float2 dimensions = float2(width,height);
    float2 pixel = uv*dimensions-.5;
    int2 basePixel = int2(floor(pixel));
    float2 f = frac(pixel);
    float z = ViewZ(depth);
    float4 total = 0;
    float weightSum = 0;
    [unroll] for (int y=0;y<2;y++) [unroll] for (int x=0;x<2;x++)
    {
        int2 q = clamp(basePixel+int2(x,y),int2(0,0),int2(width,height)-1);
        float sampleDepth = DepthAt((float2(q)+.5)/dimensions);
        float sampleZ = ViewZ(sampleDepth);
        float relativeDifference = abs(sampleZ-z)/max(z,.1);
        float compatible = ((depth >= 1) == (sampleDepth >= 1))
            ? 1-smoothstep(.03,.15,relativeDifference) : 0;
        float weight = (x != 0 ? f.x : 1-f.x)*(y != 0 ? f.y : 1-f.y)*compatible;
        total += VolumeTexture.Load(int3(q,0))*weight;
        weightSum += weight;
    }
    [branch] if (weightSum < .025)
        return IntegrateVolume(uv,depth);
    return total/weightSum;
}

float3 ReconstructNormal(float2 uv, float3 center)
{
    // Choose the closest-depth neighbor on each axis instead of using quad
    // derivatives across a silhouette. This prevents sky pixels from
    // producing bogus normals on foreground geometry.
    float2 lo = .5*size.xy, hi = 1-lo;
    float2 left = clamp(uv-float2(size.x,0),lo,hi);
    float2 right = clamp(uv+float2(size.x,0),lo,hi);
    float2 top = clamp(uv-float2(0,size.y),lo,hi);
    float2 bottom = clamp(uv+float2(0,size.y),lo,hi);
    float zl = ViewZ(DepthAt(left)), zr = ViewZ(DepthAt(right));
    float zt = ViewZ(DepthAt(top)), zb = ViewZ(DepthAt(bottom));
    float3 dx = (abs(zl-center.z)<abs(zr-center.z) || right.x<=uv.x)
        ? center-ViewPosition(left,zl) : ViewPosition(right,zr)-center;
    float3 dy = (abs(zt-center.z)<abs(zb-center.z) || bottom.y<=uv.y)
        ? center-ViewPosition(top,zt) : ViewPosition(bottom,zb)-center;
    // At a viewport boundary prefer the in-bounds difference.
    if (left.x>=uv.x) dx = ViewPosition(right,zr)-center;
    if (top.y>=uv.y) dy = ViewPosition(bottom,zb)-center;
    float3 n = cross(dx,dy);
    float magnitude = dot(n,n);
    if (magnitude < 1e-20) return -normalize(center);
    n *= rsqrt(magnitude);
    return dot(n,-center)<0 ? -n : n;
}

float AmbientOcclusion(float2 uv, float3 center, float z, float3 normal)
{
    // Depth-reconstructed hemisphere test; no normal buffer or geometry pass.
    float r = max(bloomAO.w,.001);
    float radiusUV = min(.15, r*projection.y*.5/max(z,.05));
    // Sub-pixel radii have no useful depth information at this resolution.
    if (radiusUV*size.w < .5) return 1;
    float2 aspect = float2(size.x/size.y,1);
    const float2 taps[8] = {
        float2(1,0),float2(.707,.707),float2(0,1),float2(-.707,.707),
        float2(-1,0),float2(-.707,-.707),float2(0,-1),float2(.707,-.707)
    };
    float occlusion = 0;
    [unroll] for (int j=0;j<8;j++)
    {
        float2 q = uv + taps[j]*radiusUV*aspect*(j%2 == 0 ? .55 : 1);
        if (all(q>0) && all(q<1))
        {
            float d = DepthAt(q);
            if (d < 1)
            {
                float3 offset = ViewPosition(q,ViewZ(d))-center;
                float distanceToSample = length(offset);
                float above = dot(normal,offset)/max(distanceToSample,.001);
                occlusion += saturate((above-.08)*2)*saturate(1-distanceToSample/r);
            }
        }
    }
    return 1-saturate(occlusion*(bloomAO.z*.5));
}

float3 LensColor(float3 color, float2 uv, float depth, float viewZ)
{
    [branch] if (lensFinish.y > 0 && depth < 1)
    {
        float4 prev = mul(float4(WorldAt(uv,depth),1),previousVP);
        if (prev.w > .0001)
        {
            float2 prevUV = prev.xy/prev.w*float2(.5,-.5)+.5;
            float2 vel = uv-prevUV;
            // Clamp camera cuts and extreme movement.
            vel *= lensFinish.y;
            vel *= min(1,.035/max(length(vel),.0001));
            [branch] if (length(vel*size.zw) > .5)
            {
                float weight = 1;
                [unroll] for (int j=1;j<=4;j++)
                {
                    float2 q = uv-vel*(j*.25);
                    if (all(q>=0) && all(q<=1))
                    {
                        float sampleDepth = DepthAt(q);
                        float difference = abs(ViewZ(sampleDepth)-viewZ)/max(viewZ,.1);
                        float w = sampleDepth<1 ? 1-smoothstep(.02,.12,difference) : 0;
                        color += ColorAt(q)*w;
                        weight += w;
                    }
                }
                color /= weight;
            }
        }
    }
    [branch] if (volumeLens.z > 0)
    {
        float coc = saturate(abs(viewZ-volumeLens.w)/max(lensFinish.x,.05))*volumeLens.z;
        if (coc > .02)
        {
            float2 radius = size.xy*6*coc;
            const float2 taps[8] = {
                float2(1,0),float2(.707,.707),float2(0,1),float2(-.707,.707),
                float2(-1,0),float2(-.707,-.707),float2(0,-1),float2(.707,-.707)
            };
            float weight = 1;
            [unroll] for (int j=0;j<8;j++)
            {
                float2 q = saturate(uv+taps[j]*radius);
                float sampleZ = ViewZ(DepthAt(q));
                // Don't pull a sharp foreground object into a blurred background.
                float sampleCoc = saturate(abs(sampleZ-volumeLens.w)/max(lensFinish.x,.05));
                float w = sampleZ < viewZ ? sampleCoc : 1;
                color += ColorAt(q)*w;
                weight += w;
            }
            color /= weight;
        }
    }
    return color;
}

float3 ToneMap(float3 x)
{
    // Filmic shoulder, so emission survives the HDR scene and rolls off smoothly.
    return saturate((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14));
}

float4 Composite(Fullscreen i) : SV_Target
{
    float2 uv = i.uv;
    float3 color = ColorAt(uv);
    [branch] if (bloomAO.z > 0 || volumeLens.z > 0 || lensFinish.y > 0 || volumeLens.x > 0)
    {
        float depth = DepthAt(uv);
        float z = ViewZ(depth);
        [branch] if (volumeLens.z > 0 || lensFinish.y > 0)
            color = LensColor(color,uv,depth,z);
        [branch] if (bloomAO.z > 0 && depth < 1)
        {
            float3 center = ViewPosition(uv,z);
            color *= AmbientOcclusion(uv,center,z,ReconstructNormal(uv,center));
        }
        [branch] if (volumeLens.x > 0 && cDirectionalCount > 0 && cDirectionalLights[0].colorIntensity.a > 0)
        {
            float4 fog = UpsampleVolume(uv,depth);
            color = color*(1-fog.a)+fog.rgb;
        }
    }
    color *= Exposure();
    if (bloomAO.x > 0) color += BloomTexture.SampleLevel(LinearClamp,uv,0).rgb*bloomAO.x;
    // Filmic tone mapping is part of Color Grading, not a side effect of
    // enabling another post effect. Keep auto exposure independent.
    [branch] if (direction.z > .5)
    {
        color *= float3(1+grade.w*.15,1,1-grade.w*.15);
        color = ToneMap(max(color,0));
        float gray = Luminance(color);
        color = lerp(float3(gray,gray,gray),color,grade.z);
        color = saturate((color-.5)*grade.y+.5);
    }
    else
    {
        // Only convert the HDR working values to displayable LDR; no filmic
        // curve, tint, contrast or saturation changes.
        color = saturate(color);
    }
    float2 v = uv*2-1;
    color *= 1-lensFinish.z*smoothstep(.15,1.8,dot(v,v));
    return float4(color,1);
}

float4 Finish(Fullscreen i) : SV_Target
{
    float2 uv=i.uv, px=size.xy;
    float3 center=ColorAt(uv);
    float3 result=center;
    [branch] if (temporal.w > .5)
    {
        // FXAA: luminance contrast test, then filter parallel to the edge.
        float nw=Luminance(ColorAt(uv+px*float2(-1,-1)));
        float ne=Luminance(ColorAt(uv+px*float2(1,-1)));
        float sw=Luminance(ColorAt(uv+px*float2(-1,1)));
        float se=Luminance(ColorAt(uv+px*float2(1,1)));
        float m=Luminance(center);
        float lo=min(m,min(min(nw,ne),min(sw,se)));
        float hi=max(m,max(max(nw,ne),max(sw,se)));
        [branch] if (hi-lo >= max(.0312,hi*.125))
        {
            float2 edge=float2(-(nw+ne-sw-se),nw+sw-ne-se);
            float reduce=max((nw+ne+sw+se)*(.25/8),1.0/128);
            edge=clamp(edge/(min(abs(edge.x),abs(edge.y))+reduce),-8,8)*px;
            float3 a=.5*(ColorAt(uv-edge/6)+ColorAt(uv+edge/6));
            float3 b=a*.5+.25*(ColorAt(uv-edge*.5)+ColorAt(uv+edge*.5));
            float l=Luminance(b);
            result=(l<lo || l>hi) ? a : b;
        }
    }
    [branch] if (lensFinish.w > 0)
    {
        float3 n=ColorAt(uv-float2(0,px.y)), s=ColorAt(uv+float2(0,px.y));
        float3 w=ColorAt(uv-float2(px.x,0)), e=ColorAt(uv+float2(px.x,0));
        float3 lo=min(center,min(min(n,s),min(w,e)));
        float3 hi=max(center,max(max(n,s),max(w,e)));
        result=clamp(result+(center-(n+s+w+e)*.25)*lensFinish.w*.6,lo,hi);
    }
    return float4(saturate(result),1);
}
