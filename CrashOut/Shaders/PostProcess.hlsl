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
    row_major float4x4 inverseVP, previousVP, view;
    float4 eye;         // world position, projection Y scale
    float4 size;        // inverse width/height, width/height
    float4 grade;       // exposure multiplier, contrast, saturation, temperature
    float4 bloomAO;     // bloom intensity, threshold, AO strength, AO radius
    float4 volumeLens;  // volume strength, distance, DOF strength, focus distance
    float4 lensFinish;  // focus range, motion strength, vignette, sharpening
    float4 temporal;    // auto exposure, valid prior exposure, blend, FXAA
    float4 direction;   // xy: blur offset, z: color grading enabled, w: reserved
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
float3 WorldAt(float2 uv, float d)
{
    float4 h = mul(float4(uv*float2(2,-2)+float2(-1,1), d, 1), inverseVP);
    return h.xyz / max(h.w, 1e-7);
}
float ViewZ(float3 p) { return mul(float4(p,1),view).z; }
float Exposure()
{
    return grade.x * (temporal.x > .5 ? ExposureTexture.Load(int3(0,0,0)) : 1);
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
    if (temporal.y > .5)
        target = lerp(ExposureTexture.Load(int3(0,0,0)),target,temporal.z);
    return target;
}

float4 ExtractBloom(Fullscreen i) : SV_Target
{
    // Downsample with a soft threshold, in exposed HDR space.
    float3 c = (ColorAt(i.uv+size.xy*float2(-1,-1)) +
                ColorAt(i.uv+size.xy*float2(1,-1)) +
                ColorAt(i.uv+size.xy*float2(-1,1)) +
                ColorAt(i.uv+size.xy*float2(1,1))) * (.25*Exposure());
    c = min(c,60000.0);
    float brightness = max(c.r,max(c.g,c.b));
    float knee = max(.001,bloomAO.y*.5);
    float soft = clamp(brightness-bloomAO.y+knee,0,2*knee);
    soft = soft*soft/(4*knee);
    return float4(c*max(soft,brightness-bloomAO.y)/max(brightness,.001),1);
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

float4 Volumetric(Fullscreen i) : SV_Target
{
    if (cDirectionalCount == 0) return 0;
    float3 delta = WorldAt(i.uv,DepthAt(i.uv))-eye.xyz;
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

float AmbientOcclusion(float2 uv, float3 center, float z, float3 normal)
{
    // Depth-reconstructed hemisphere test; no normal buffer or geometry pass.
    float r = bloomAO.w;
    float radiusUV = min(.15, r*eye.w*.5/max(z,.05));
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
                float3 offset = WorldAt(q,d)-center;
                float distanceToSample = length(offset);
                float above = dot(normal,offset)/max(distanceToSample,.001);
                occlusion += saturate((above-.08)*2)*saturate(1-distanceToSample/r);
            }
        }
    }
    return 1-saturate(occlusion*(bloomAO.z*.5));
}

float3 LensColor(float2 uv, float depth, float3 world, float viewZ)
{
    float3 color = ColorAt(uv);
    [branch] if (lensFinish.y > 0 && depth < 1)
    {
        float4 prev = mul(float4(world,1),previousVP);
        if (prev.w > .0001)
        {
            float2 prevUV = prev.xy/prev.w*float2(.5,-.5)+.5;
            float2 vel = uv-prevUV;
            // Clamp camera cuts and extreme movement.
            vel *= lensFinish.y;
            vel *= min(1,.035/max(length(vel),.0001));
            [branch] if (length(vel*size.zw) > .5)
            {
                color += ColorAt(uv-vel*.25)+ColorAt(uv-vel*.5)+ColorAt(uv-vel*.75)+ColorAt(uv-vel);
                color *= .2;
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
                float sampleZ = ViewZ(WorldAt(q,DepthAt(q)));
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
    [branch] if (bloomAO.z > 0 || volumeLens.z > 0 || lensFinish.y > 0)
    {
        float depth = DepthAt(uv);
        float3 world = WorldAt(uv,depth);
        float z = ViewZ(world);
        color = LensColor(uv,depth,world,z);
        [branch] if (bloomAO.z > 0)
        {
            // Derivatives must be evaluated before the per-pixel sky branch.
            float3 n = cross(ddx(world),ddy(world));
            n *= rsqrt(max(dot(n,n),1e-12));
            n *= dot(n,eye.xyz-world) < 0 ? -1 : 1;
            if (depth < 1)
                color *= AmbientOcclusion(uv,world,z,n);
        }
    }
    [branch] if (volumeLens.x > 0)
    {
        float4 fog = VolumeTexture.SampleLevel(LinearClamp,uv,0);
        color = color*(1-fog.a)+fog.rgb;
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
