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
    float4 eye;         // world position, w: elapsed time (seconds)
    float4 size;        // inverse width/height, width/height
    float4 grade;       // exposure multiplier, contrast, saturation, temperature
    float4 bloomAO;     // bloom intensity, threshold, AO strength, AO radius
    float4 volumeLens;  // volume strength, distance, DOF strength, focus distance
    float4 lensFinish;  // focus range, motion strength, vignette, sharpening
    float4 temporal;    // auto exposure, valid prior exposure, blend, FXAA
    float4 direction;   // xy: blur offset, z: color grading enabled, w: volumetric quality (0=low, 1=med, 2=high)
    float4 projection;  // P11, P22, P33, P43 of LH perspective projection
    float4 style;       // x: art style id (0..7), y: strength, z: parameter, w: bands/flags
    float4 lensFlare;   // x: flare strength, y: flare threshold, z: lens dirt strength, w: film grain
    float4 lensWater;   // x: rain drops strength, y: rain speed, z: chromatic aberration, w: barrel distortion
    float4 lensExtra;      // x: heat haze strength, y: rain drop size, z: rain size randomness, w: rain density
    float4 fogSceneColor;  // rgb: scene fog color, a: enabled ? maxOpacity : 0
    float4 fogSceneParams; // x: mode (0=exp, 1=linear), y: startDist, z: endDist, w: density
    float4 fogHeightColor; // rgb: height fog color, a: enabled (0/1)
    float4 fogHeightBounds;// x: minHeight, y: maxHeight, z: edgeSoftness, w: density
    float4 fogHeightExtra; // x: startDist, y: maxOpacity, z: affectSkybox (0/1), w: unused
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

float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

float HenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 0.001);
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(denom, 1.5));
}

float4 IntegrateVolume(float2 uv, float depth, float2 pixelPos)
{
    if (cDirectionalCount == 0 || cDirectionalLights[0].colorIntensity.a <= 0) return 0;
    float3 delta = WorldOffset(uv,depth);
    float dist = length(delta);
    float3 ray = delta/max(dist,.0001);
    dist = min(dist,volumeLens.y);
    int quality = (int)round(direction.w);
    float densityBase = .018*volumeLens.x;
    float transmittance = 1;
    float scattering = 0;

    if (quality <= 0)
    {
        // Low: fast quarter-res, 8 fixed steps (original behavior).
        float stepLength = dist / 8.0;
        float attenuation = exp(-densityBase*stepLength);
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

    int steps = quality >= 2 ? 64 : 24;
    float jitter = InterleavedGradientNoise(pixelPos);
    float stepLength = dist / (float)steps;

    [loop] for (int j=0;j<steps;j++)
    {
        float t = ((float)j + jitter) * stepLength;
        float3 p = eye.xyz + ray * t;
        float density = densityBase;
        if (quality >= 2)
        {
            // Gentle height-aware atmospheric mist on High for rich depth layering
            // without washing out overhead sky.
            float relY = max(p.y - eye.y, 0.0);
            float heightFactor = lerp(1.22, 0.72, smoothstep(0.0, 48.0, relY));
            density *= heightFactor;
        }
        float attenuation = exp(-density * stepLength);
        float vis = SunVisibility(p);
        scattering += transmittance * (1.0 - attenuation) * vis;
        transmittance *= attenuation;
        if (transmittance < 0.01) break;
    }

    float mu = dot(ray, -cDirectionalLights[0].direction.xyz);
    float phase = 1.0;
    if (quality == 1)
    {
        // Medium: clean single-lobe Henyey-Greenstein blended with gentle ambient scatter.
        float hg = HenyeyGreenstein(mu, 0.62) * 3.14159265;
        phase = clamp(lerp(0.32, hg, 0.72), 0.15, 2.25);
    }
    else
    {
        // High: dual-lobe Henyey-Greenstein for dramatic forward sunbeams + silky off-axis glow.
        float hgForward = HenyeyGreenstein(mu, 0.72) * 3.14159265;
        float hgWide = HenyeyGreenstein(mu, 0.25) * 3.14159265;
        phase = clamp(0.20 + hgWide * 0.42 + hgForward * 0.52, 0.18, 2.85);
    }
    float3 lightCol = cDirectionalLights[0].colorIntensity.rgb * cDirectionalLights[0].colorIntensity.a;
    return float4(clamp(scattering * phase * lightCol, 0, 60000.0), 1.0 - transmittance);
}

float4 Volumetric(Fullscreen i) : SV_Target
{
    return IntegrateVolume(i.uv, DepthAt(i.uv), i.position.xy);
}

// Separable depth-aware bilateral blur used on Medium (1 pass) and High (2 passes)
// to turn jittered raymarching into buttery-smooth, edge-preserving god rays.
float4 BlurVolume(Fullscreen i) : SV_Target
{
    float centerDepth = DepthAt(i.uv);
    float centerZ = ViewZ(centerDepth);
    bool centerSky = centerDepth >= 1.0;
    float4 total = SceneColor.SampleLevel(PointClamp, i.uv, 0) * 0.227027;
    float weightSum = 0.227027;
    const float offsets[4] = { 1.0, 2.0, 3.0, 4.0 };
    const float gauss[4] = { 0.1945946, 0.1216216, 0.054054, 0.016216 };
    int quality = (int)round(direction.w);
    float depthThresh = quality >= 2 ? 0.045 : 0.08;
    float stride = quality >= 2 ? 1.0 : 1.15;

    [unroll] for (int k = 0; k < 4; ++k)
    {
        float2 off = direction.xy * (offsets[k] * stride);
        [unroll] for (int s = -1; s <= 1; s += 2)
        {
            float2 q = saturate(i.uv + off * (float)s);
            float sampleDepth = DepthAt(q);
            bool sampleSky = sampleDepth >= 1.0;
            float w = 0.0;
            if (centerSky == sampleSky)
            {
                if (centerSky)
                {
                    w = gauss[k];
                }
                else
                {
                    float sampleZ = ViewZ(sampleDepth);
                    float rel = abs(sampleZ - centerZ) / max(centerZ, 0.1);
                    w = gauss[k] * (1.0 - smoothstep(depthThresh * 0.4, depthThresh, rel));
                }
            }
            total += SceneColor.SampleLevel(PointClamp, q, 0) * w;
            weightSum += w;
        }
    }
    return total / max(weightSum, 1e-5);
}

// Bilateral upsampling: only mix lower-resolution volume samples with
// compatible scene depth. At a thin silhouette with no compatible sample,
// integrate that pixel directly instead of letting foreground/background bleed.
float4 UpsampleVolume(float2 uv, float depth, float2 pixelPos)
{
    uint width, height;
    VolumeTexture.GetDimensions(width,height);
    int quality = (int)round(direction.w);
    if (quality >= 2)
    {
        return VolumeTexture.SampleLevel(PointClamp, uv, 0);
    }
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
        return IntegrateVolume(uv, depth, pixelPos);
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

float StyleHash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453123);
}

float EdgeFactor(float2 uv, float thickness, float sensitivity)
{
    float2 px = size.xy * thickness;
    float dC = DepthAt(uv);
    float zC = ViewZ(dC);
    float3 nC = ReconstructNormal(uv, ViewPosition(uv, zC));

    float2 offs[4] = {
        float2(-px.x, 0), float2(px.x, 0),
        float2(0, -px.y), float2(0, px.y)
    };
    float dEdge = 0.0;
    float nEdge = 0.0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        float2 q = saturate(uv + offs[k]);
        float dQ = DepthAt(q);
        float zQ = ViewZ(dQ);
        float relZ = abs(zQ - zC) / max(zC, 0.1);
        dEdge = max(dEdge, (dC >= 1.0 && dQ >= 1.0) ? 0.0 : relZ);
        if (dC < 1.0 || dQ < 1.0)
        {
            float3 nQ = ReconstructNormal(q, ViewPosition(q, zQ));
            nEdge = max(nEdge, 1.0 - saturate(dot(nC, nQ)));
        }
    }
    float depthThresh = lerp(0.18, 0.04, sensitivity);
    float normThresh = lerp(0.65, 0.22, sensitivity);
    float eD = smoothstep(depthThresh * 0.6, depthThresh * 1.4, dEdge);
    float eN = smoothstep(normThresh * 0.6, normThresh * 1.4, nEdge);
    return saturate(max(eD, eN));
}

float3 QuantizeToon(float3 color, float bands)
{
    // Quantize using value-weighted brightness instead of raw Rec.709 luminance so
    // saturated blues/reds in shadow stay rich and colorful instead of crushing to black.
    float val = max(color.r, max(color.g, color.b));
    float lum = Luminance(color);
    float b = max(lerp(lum, val, 0.75), 0.0);
    float qB = floor(b * bands + 0.5) / max(bands, 1.0);
    // Prevent visible shadowed surfaces from rounding down to the 0.0 (pure black) band.
    float floorB = 0.55 / max(bands, 1.0);
    qB = (b > 0.015) ? max(qB, floorB) : b;
    float scale = qB / max(b, 0.001);
    return saturate(color * lerp(1.0, scale, 0.88));
}

float3 SampleDisplayLDR(float2 uv)
{
    float3 c = ColorAt(uv) * Exposure();
    if (bloomAO.x > 0) c += BloomTexture.SampleLevel(LinearClamp, uv, 0).rgb * bloomAO.x;
    [branch] if (direction.z > .5)
    {
        c *= float3(1 + grade.w * .15, 1, 1 - grade.w * .15);
        c = ToneMap(max(c, 0));
        float g = Luminance(c);
        c = lerp(float3(g, g, g), c, grade.z);
        c = saturate((c - .5) * grade.y + .5);
    }
    else
    {
        c = saturate(c);
    }
    return c;
}

float3 KuwaharaFilter(float2 uv, float radius)
{
    float2 px = size.xy * radius;
    float3 mean[4] = { float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0) };
    float3 sq[4] = { float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0) };
    float count = 9.0;
    [unroll] for (int q = 0; q < 4; ++q)
    {
        int sx = (q == 0 || q == 2) ? -1 : 1;
        int sy = (q == 0 || q == 1) ? -1 : 1;
        [unroll] for (int y = 0; y <= 2; ++y)
        {
            [unroll] for (int x = 0; x <= 2; ++x)
            {
                float2 off = float2(x * sx, y * sy) * px * 0.5;
                float3 col = SampleDisplayLDR(saturate(uv + off));
                mean[q] += col;
                sq[q] += col * col;
            }
        }
        mean[q] /= count;
        sq[q] = abs(sq[q] / count - mean[q] * mean[q]);
    }
    float bestVar = 1e9;
    float3 bestCol = mean[0];
    [unroll] for (int k = 0; k < 4; ++k)
    {
        float v = sq[k].r + sq[k].g + sq[k].b;
        if (v < bestVar)
        {
            bestVar = v;
            bestCol = mean[k];
        }
    }
    return bestCol;
}

float3 ApplyArtStyle(float3 baseColor, float2 uv, float2 pixelPos)
{
    int mode = (int)round(style.x);
    float strength = style.y;
    float param = style.z;
    float bands = max(style.w, 2.0);
    if (mode <= 0 || strength <= 0.0)
    {
        return baseColor;
    }

    float3 outColor = baseColor;
    if (mode == 1)
    {
        // Toon / Cel-Shaded
        float3 toon = QuantizeToon(baseColor, bands);
        float edge = EdgeFactor(uv, lerp(0.8, 2.2, param), param);
        float3 ink = float3(0.06, 0.05, 0.08);
        outColor = lerp(toon, ink, edge * lerp(0.45, 1.0, param));
    }
    else if (mode == 2)
    {
        // Comic / Halftone
        float3 cel = QuantizeToon(baseColor, bands);
        float lum = Luminance(cel);
        // Rotated Ben-Day dot grid in midtones/shadows.
        float angle = 0.523599; // 30 degrees
        float2 rot = float2(
            pixelPos.x * cos(angle) - pixelPos.y * sin(angle),
            pixelPos.x * sin(angle) + pixelPos.y * cos(angle));
        float cell = lerp(4.5, 8.0, param);
        float2 gv = frac(rot / cell) - 0.5;
        float dotDist = length(gv);
        float shadowMask = saturate(1.0 - lum * 1.45);
        float dotRadius = shadowMask * 0.42;
        float dots = 1.0 - smoothstep(dotRadius - 0.08, dotRadius + 0.08, dotDist);
        float3 comic = cel * (1.0 - dots * 0.42 * shadowMask);
        // Subtle warm print paper saturation boost.
        float g = Luminance(comic);
        comic = saturate(lerp(float3(g, g, g), comic, 1.18));
        float edge = EdgeFactor(uv, lerp(1.0, 2.6, param), lerp(0.35, 0.9, param));
        outColor = lerp(comic, float3(0.03, 0.03, 0.04), edge);
    }
    else if (mode == 3)
    {
        // Sketch / Pencil / Cross-Hatch
        float lum = Luminance(baseColor);
        float3 paper = float3(0.95, 0.92, 0.85);
        float grain = (StyleHash(floor(pixelPos * 0.5)) - 0.5) * 0.07;
        paper += grain;
        float hatchA = abs(sin((pixelPos.x + pixelPos.y) * 0.55));
        float hatchB = abs(sin((pixelPos.x - pixelPos.y) * 0.55));
        float hatchC = abs(sin(pixelPos.y * 0.72));
        float stroke = 0.0;
        if (lum < 0.72) stroke = max(stroke, smoothstep(0.82, 0.98, hatchA) * (1.0 - lum / 0.72));
        if (lum < 0.48) stroke = max(stroke, smoothstep(0.80, 0.98, hatchB) * (1.0 - lum / 0.48));
        if (lum < 0.25) stroke = max(stroke, smoothstep(0.76, 0.96, hatchC) * (1.0 - lum / 0.25));
        float edge = EdgeFactor(uv, lerp(0.8, 2.0, param), lerp(0.4, 0.95, param));
        float3 graphite = float3(0.11, 0.11, 0.13);
        float inkAmt = saturate(stroke * 0.85 + edge * 1.1);
        outColor = lerp(paper, graphite, inkAmt);
    }
    else if (mode == 4)
    {
        // Pixel / Retro (with ordered 4x4 Bayer dithering)
        float pixelScale = round(lerp(2.0, 10.0, param));
        float2 grid = max(size.zw / pixelScale, 1.0);
        float2 puv = (floor(uv * grid) + 0.5) / grid;
        float3 col = SampleDisplayLDR(puv);
        const float bayer4[16] = {
             0.0/16.0,  8.0/16.0,  2.0/16.0, 10.0/16.0,
            12.0/16.0,  4.0/16.0, 14.0/16.0,  6.0/16.0,
             3.0/16.0, 11.0/16.0,  1.0/16.0,  9.0/16.0,
            15.0/16.0,  7.0/16.0, 13.0/16.0,  5.0/16.0
        };
        int2 bIdx = int2(floor(uv * grid)) & 3;
        float dither = (bayer4[bIdx.y * 4 + bIdx.x] - 0.5) / bands;
        outColor = saturate(floor((col + dither) * bands + 0.5) / bands);
    }
    else if (mode == 5)
    {
        // Watercolor / Painterly (Kuwahara filter + gentle pigment edge)
        float radius = lerp(1.6, 5.2, param);
        float3 painted = KuwaharaFilter(uv, radius);
        float edge = EdgeFactor(uv, 1.2, 0.45);
        float paperGrain = (StyleHash(floor(pixelPos * 0.75)) - 0.5) * 0.05;
        // Darken pigment gently at dry edges and boost warm softness.
        painted = painted * (1.0 - edge * 0.22) + paperGrain;
        float g = Luminance(painted);
        outColor = saturate(lerp(float3(g, g, g), painted, 1.12));
    }
    else if (mode == 6)
    {
        // Noir / Sin City (cinematic B&W with readable shadow detail + selectable accent hue & outlines)
        int noirFlags = (int)round(style.w);
        int accentMode = noirFlags & 7;
        bool useOutlines = (noirFlags & 8) != 0;
        float val = max(baseColor.r, max(baseColor.g, baseColor.b));
        float lum = Luminance(baseColor);
        float b = lerp(lum, val, 0.45);
        // Lift dark blues/greens gently before applying contrast so buildings and foliage stay readable.
        float lifted = pow(saturate(b), 0.72);
        float contrastAmt = lerp(1.15, 2.35, param);
        float contrastLum = saturate((lifted - 0.36) * contrastAmt + 0.36);
        contrastLum = lerp(contrastLum, contrastLum * contrastLum * (3.0 - 2.0 * contrastLum), 0.45);
        float3 mono = float3(contrastLum, contrastLum * 0.99, contrastLum * 0.97);
        if (accentMode > 0)
        {
            const float targetHues[7] = {
                0.00, // Red
                0.08, // Orange
                0.16, // Yellow
                0.33, // Green
                0.50, // Cyan / Teal
                0.65, // Blue
                0.82  // Purple / Magenta
            };
            float targetHue = targetHues[clamp(accentMode - 1, 0, 6)];
            float cMax = max(baseColor.r, max(baseColor.g, baseColor.b));
            float cMin = min(baseColor.r, min(baseColor.g, baseColor.b));
            float delta = cMax - cMin;
            float sat = (cMax > 0.001) ? (delta / cMax) : 0.0;
            float hue = 0.0;
            if (delta > 0.001)
            {
                if (cMax == baseColor.r) hue = frac((baseColor.g - baseColor.b) / (delta * 6.0) + 1.0);
                else if (cMax == baseColor.g) hue = (baseColor.b - baseColor.r) / (delta * 6.0) + (2.0 / 6.0);
                else hue = (baseColor.r - baseColor.g) / (delta * 6.0) + (4.0 / 6.0);
            }
            float hueDiff = abs(hue - targetHue);
            hueDiff = min(hueDiff, 1.0 - hueDiff);
            float width = (accentMode == 2 || accentMode == 3) ? 0.075 : 0.11;
            float hueKeep = 1.0 - smoothstep(width * 0.45, width, hueDiff);
            float satKeep = smoothstep(0.18, 0.42, sat) * smoothstep(0.06, 0.22, cMax);
            float mask = hueKeep * satKeep;
            float3 popColor = saturate(lerp(float3(lum, lum, lum), baseColor, 1.25));
            mono = lerp(mono, popColor, mask);
        }
        if (useOutlines)
        {
            float edge = EdgeFactor(uv, lerp(0.8, 1.8, param), lerp(0.35, 0.85, param));
            mono = lerp(mono, float3(0.03, 0.03, 0.035), edge * lerp(0.55, 0.92, param));
        }
        outColor = mono;
    }
    else if (mode == 7)
    {
        // VHS / CRT (subtle curvature, chromatic aberration, scanlines, grain)
        float2 centered = uv * 2.0 - 1.0;
        float curve = lerp(0.03, 0.14, param);
        centered *= 1.0 + dot(centered, centered) * curve;
        float2 crtUV = centered * 0.5 + 0.5;
        if (any(crtUV < 0.0) || any(crtUV > 1.0))
        {
            outColor = float3(0.01, 0.01, 0.015);
        }
        else
        {
            float t = eye.w;
            float jitter = (StyleHash(float2(floor(crtUV.y * 160.0), floor(t * 24.0))) - 0.5) * 0.0025 * param;
            float ca = lerp(0.0012, 0.0055, param);
            float r = SampleDisplayLDR(saturate(crtUV + float2(ca + jitter, 0))).r;
            float g = SampleDisplayLDR(saturate(crtUV + float2(jitter, 0))).g;
            float b = SampleDisplayLDR(saturate(crtUV + float2(-ca + jitter, 0))).b;
            float3 vhs = float3(r, g, b);
            // Scanlines & subtle RGB phosphor shimmer.
            float scan = 1.0 - lerp(0.10, 0.28, param) * (0.5 + 0.5 * sin(crtUV.y * size.w * 3.14159265));
            float grain = (StyleHash(pixelPos + float2(t * 17.0, t * 31.0)) - 0.5) * lerp(0.03, 0.09, param);
            // Subtle rolling tracking bar.
            float bar = exp(-pow(frac(crtUV.y - t * 0.08) - 0.5, 2.0) * 180.0) * 0.04 * param;
            outColor = saturate(vhs * scan + grain + bar);
        }
    }
    return lerp(baseColor, saturate(outColor), strength);
}

float2 Hash22(float2 p)
{
    p = float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)));
    return frac(sin(p) * 43758.5453123);
}

// Single animated layer of falling water droplets + trailing micro-beads on camera glass.
// In D3D UV space y=0 is top and y=1 is bottom, so positive speed slides downward.
float3 RainDropLayer(float2 uv, float time, float scale, float seed, float sizeMul, float sizeRandom, float density)
{
    float aspect = size.z * size.y;
    float2 st = float2(uv.x * aspect, uv.y) * scale + seed;
    st.y -= time * 0.25;
    float2 grid = floor(st);
    float2 gv = frac(st) - 0.5;

    float2 rnd = Hash22(grid);
    float2 rnd2 = Hash22(grid + 41.9);
    // Density controls both grid scale (caller) and per-cell spawn chance.
    float spawnChance = saturate(0.25 + density * 0.45);
    if (rnd2.x > spawnChance)
    {
        return float3(0, 0, 0);
    }

    float t = time + rnd.x * 6.28318;
    float dropX = (rnd.x - 0.5) * 0.65;
    // Wavy horizontal slide as the drop rolls down the lens.
    dropX += sin(uv.y * 12.0 + t * 1.4) * 0.08 * (1.0 - abs(dropX));
    float yPhase = frac(t * 0.22 + rnd.y);
    float dropY = -0.36 + 0.72 * (yPhase * yPhase);

    // Main teardrop with configurable size & randomization ratio.
    float2 diff = gv - float2(dropX, dropY);
    diff.y *= 0.82;
    float mainDist = length(diff);
    float baseRadius = 0.11 * sizeMul;
    float randFactor = lerp(1.0, lerp(0.38, 1.75, rnd2.y), sizeRandom);
    float mainRadius = clamp(baseRadius * randFactor, 0.02, 0.34);
    float mainDrop = smoothstep(mainRadius, mainRadius * 0.25, mainDist);

    // Trailing micro-beads behind the sliding drop.
    float trailDir = (time >= 0.0) ? -1.0 : 1.0;
    float behind = (gv.y - dropY) * trailDir;
    float trailMask = smoothstep(-0.02, 0.06, behind) * smoothstep(0.45, 0.08, behind);
    float trailWidth = clamp(0.055 * sizeMul * lerp(1.0, 0.75 + 0.5 * rnd2.y, sizeRandom), 0.015, 0.14);
    float trailX = smoothstep(trailWidth, trailWidth * 0.28, abs(gv.x - dropX));
    float trailBead = smoothstep(0.45, 0.92, sin(gv.y * 34.0 + rnd.x * 20.0) * 0.5 + 0.5);
    float trail = trailMask * trailX * trailBead * 0.55;

    float mask = saturate(mainDrop + trail);
    // Approximate surface normal of the droplet for crisp refraction & specular rim.
    float2 normal = (diff / max(mainDist, 0.001)) * mainDrop;
    normal += float2(gv.x - dropX, 0.0) * trail * 3.0;
    return float3(normal, mask);
}

// Static tiny condensation droplets on the glass.
float3 StaticDropLayer(float2 uv, float time, float scale, float sizeMul, float sizeRandom, float density)
{
    float aspect = size.z * size.y;
    float2 st = float2(uv.x * aspect, uv.y) * scale;
    float2 grid = floor(st);
    float2 gv = frac(st) - 0.5;
    float2 rnd = Hash22(grid + 13.7);
    float2 rnd2 = Hash22(grid + 73.1);
    float spawnChance = saturate(0.20 + density * 0.45);
    if (rnd2.x > spawnChance)
    {
        return float3(0, 0, 0);
    }
    float life = sin(time * 0.5 + rnd.x * 6.28318) * 0.5 + 0.5;
    float2 diff = gv - (rnd - 0.5) * 0.55;
    float d = length(diff);
    float baseR = 0.07 * sizeMul;
    float randFactor = lerp(1.0, lerp(0.35, 1.85, rnd2.y), sizeRandom);
    float r = clamp(baseR * randFactor, 0.015, 0.24) * smoothstep(0.1, 0.55, life);
    float mask = smoothstep(r, r * 0.2, d);
    float2 normal = (diff / max(d, 0.001)) * mask;
    return float3(normal, mask * 0.75);
}

// Procedural smudge/dust mask for Lens Dirt (catches bright lights & bloom naturally).
float LensDirtMask(float2 uv)
{
    float aspect = size.z * size.y;
    float2 p = float2(uv.x * aspect, uv.y);
    float dirt = 0.0;
    // Layer soft bokeh-like dust spots of varying sizes.
    [unroll] for (int layer = 0; layer < 2; ++layer)
    {
        float scale = (layer == 0) ? 5.5 : 13.0;
        float2 st = p * scale + layer * 4.3;
        float2 id = floor(st);
        float2 gv = frac(st) - 0.5;
        float2 rnd = Hash22(id + layer * 31.7);
        float2 center = (rnd - 0.5) * 0.55;
        float r = lerp(0.10, 0.34, rnd.y);
        float d = length(gv - center);
        float spot = smoothstep(r, r * 0.25, d) * smoothstep(0.25, 0.9, rnd.x);
        dirt += spot * (layer == 0 ? 0.65 : 0.45);
    }
    // Slight soft smudge gradient stronger toward the edges of the glass.
    float2 c = uv * 2.0 - 1.0;
    dirt *= lerp(0.55, 1.25, saturate(dot(c, c) * 0.7));
    return saturate(dirt);
}

// Screen-space multi-ghost + halo + anamorphic streak flare + physical sun starburst.
float3 ComputeLensFlare(float2 uv, float flareStrength, float threshold)
{
    float3 flare = float3(0, 0, 0);
    float2 aspect = float2(size.z * size.y, 1.0);
    float2 center = float2(0.5, 0.5);
    float2 ghostVec = (center - uv) * 0.38;

    // 1. Image-based ghosts & rainbow halo from the blurred bright Bloom buffer.
    const float ghostWeights[4] = { 0.45, 0.30, 0.20, 0.12 };
    const float3 ghostTints[4] = {
        float3(1.00, 0.88, 0.65),
        float3(0.55, 0.85, 1.00),
        float3(1.00, 0.62, 0.78),
        float3(0.75, 1.00, 0.72)
    };
    float threshScale = 1.0 / max(threshold, 0.1);
    [unroll] for (int g = 0; g < 4; ++g)
    {
        float2 suv = frac(uv + ghostVec * (float)(g + 1) * 1.15);
        float distFromCenter = length((suv - center) * aspect);
        float window = pow(saturate(1.0 - distFromCenter * 1.15), 2.2);
        // Subtle radial chromatic spread on each ghost.
        float2 dir = normalize(suv - center + 1e-5) * 0.008;
        float3 s = float3(
            BloomTexture.SampleLevel(LinearClamp, suv + dir, 0).r,
            BloomTexture.SampleLevel(LinearClamp, suv, 0).g,
            BloomTexture.SampleLevel(LinearClamp, suv - dir, 0).b);
        float lum = Luminance(s);
        float knee = smoothstep(0.08, 0.45, lum * threshScale);
        flare += s * knee * ghostWeights[g] * ghostTints[g] * window;
    }

    // Soft wide halo ring from reflected bloom.
    float2 haloVec = normalize(ghostVec + 1e-5) * 0.34;
    float2 haloUV = saturate(uv + haloVec);
    float haloWeight = pow(saturate(1.0 - length((haloUV - center) * aspect) * 1.2), 4.0);
    float3 haloCol = BloomTexture.SampleLevel(LinearClamp, haloUV, 0).rgb;
    flare += haloCol * haloWeight * smoothstep(0.10, 0.50, Luminance(haloCol) * threshScale) * 0.35;

    // 2. Physical directional sun lens flare (ghosts + halo + anamorphic streak + starburst).
    if (cDirectionalCount > 0 && cDirectionalLights[0].colorIntensity.a > 0)
    {
        float3 sunDirWorld = -normalize(cDirectionalLights[0].direction.xyz);
        // Orthonormal camera view rotation is transpose(inverseView).
        float3 sunDirView = float3(
            dot(sunDirWorld, inverseView[0].xyz),
            dot(sunDirWorld, inverseView[1].xyz),
            dot(sunDirWorld, inverseView[2].xyz));
        if (sunDirView.z > 0.08)
        {
            float2 ndc = (sunDirView.xy / sunDirView.z) * projection.xy;
            float2 sunUV = ndc * float2(0.5, -0.5) + 0.5;
            if (all(sunUV > -0.35) && all(sunUV < 1.35))
            {
                // Fade out when sun is blocked by foreground geometry.
                float sunDepth = DepthAt(saturate(sunUV));
                float visible = smoothstep(0.992, 0.9999, sunDepth);
                // Fade gently as sun approaches screen border.
                float edgeFade = saturate(1.0 - length((sunUV - center) * 1.25));
                float vis = visible * smoothstep(0.0, 0.35, edgeFade);
                if (vis > 0.001)
                {
                    float3 sunCol = cDirectionalLights[0].colorIntensity.rgb * min(cDirectionalLights[0].colorIntensity.a, 4.0);
                    float2 d = (uv - sunUV) * aspect;
                    float dist = length(d);

                    // Core glow + 6-point cinema starburst.
                    float core = exp(-dist * 10.0) * 0.65;
                    float ang = atan2(d.y, d.x);
                    float rays = pow(abs(cos(ang * 3.0)), 18.0) * exp(-dist * 5.2) * 0.55;
                    float streak = exp(-abs(d.y) * 55.0) * exp(-abs(d.x) * 3.2) * 0.48;
                    flare += sunCol * (core + rays) * vis;
                    flare += sunCol * float3(0.72, 0.86, 1.0) * streak * vis;

                    // Crisp chromatic sun ghosts along axis through screen center.
                    float2 axis = center - sunUV;
                    const float gPos[4] = { 0.45, 0.88, 1.35, 1.85 };
                    const float gRad[4] = { 0.045, 0.024, 0.068, 0.036 };
                    [unroll] for (int k = 0; k < 4; ++k)
                    {
                        float2 gp = sunUV + axis * gPos[k];
                        float gd = length((uv - gp) * aspect);
                        float disc = smoothstep(gRad[k], gRad[k] * 0.35, gd);
                        float ring = smoothstep(gRad[k] * 1.12, gRad[k] * 0.92, gd) * smoothstep(gRad[k] * 0.65, gRad[k] * 0.92, gd);
                        flare += sunCol * ghostTints[k] * (disc * 0.14 + ring * 0.22) * vis;
                    }
                }
            }
        }
    }

    return clamp(flare * flareStrength, 0.0, 8.0);
}

float3 ApplyHeightAndSceneFog(float3 color, float2 uv, float depth)
{
    float3 result = color;
    bool hasSceneFog = fogSceneColor.a > 0.0;
    bool hasHeightFog = fogHeightColor.a > 0.5 && fogHeightBounds.w > 0.0 && fogHeightExtra.y > 0.0;
    if (hasSceneFog || hasHeightFog)
    {
        float3 viewRay = float3((uv * float2(2.0, -2.0) + float2(-1.0, 1.0)) / projection.xy, 1.0);
        float3 rayDir = normalize(mul(float4(viewRay, 0.0), inverseView).xyz);
        float dist = (depth < 1.0) ? length(WorldOffset(uv, depth)) : 1000.0;

        [branch] if (hasHeightFog)
        {
            float yMin = min(fogHeightBounds.x, fogHeightBounds.y);
            float yMax = max(fogHeightBounds.x, fogHeightBounds.y);
            float soft = max(0.05, fogHeightBounds.z);
            float slabLo = yMin - soft;
            float slabHi = yMax + soft;
            float tStart = max(0.0, fogHeightExtra.x);
            float tEnd = (depth < 1.0) ? dist : 600.0;

            bool hitsSlab = true;
            if (abs(rayDir.y) > 1e-5)
            {
                float t0 = (slabLo - eye.y) / rayDir.y;
                float t1 = (slabHi - eye.y) / rayDir.y;
                tStart = max(tStart, min(t0, t1));
                tEnd = min(tEnd, max(t0, t1));
            }
            else if (eye.y < slabLo || eye.y > slabHi)
            {
                hitsSlab = false;
            }

            if (hitsSlab && tEnd > tStart)
            {
                float optical = 0.0;
                const int kSteps = 12;
                float stepLen = (tEnd - tStart) / float(kSteps);
                [unroll] for (int s = 0; s < kSteps; ++s)
                {
                    float t = tStart + (float(s) + 0.5) * stepLen;
                    float y = eye.y + rayDir.y * t;
                    float bottomFade = smoothstep(slabLo, yMin, y);
                    float topFade = 1.0 - smoothstep(yMax, slabHi, y);
                    optical += (bottomFade * topFade) * stepLen * fogHeightBounds.w;
                }
                float hAlpha = saturate(1.0 - exp(-optical)) * saturate(fogHeightExtra.y);
                result = lerp(result, fogHeightColor.rgb, hAlpha);
            }
        }

        [branch] if (hasSceneFog)
        {
            float sAlpha = 0.0;
            if (depth < 1.0)
            {
                float d = max(0.0, dist - fogSceneParams.y);
                float amount = 0.0;
                if (fogSceneParams.x > 0.5)
                {
                    amount = saturate((dist - fogSceneParams.y) / max(0.001, fogSceneParams.z - fogSceneParams.y));
                }
                else
                {
                    amount = 1.0 - exp(-d * fogSceneParams.w);
                }
                sAlpha = saturate(amount) * saturate(fogSceneColor.a);
            }
            else if (fogHeightExtra.z > 0.5)
            {
                float horizon = 1.0 - saturate(rayDir.y) * 0.55;
                sAlpha = saturate(fogSceneColor.a) * horizon;
            }
            result = lerp(result, fogSceneColor.rgb, sAlpha);
        }
    }
    return result;
}

float4 Composite(Fullscreen i) : SV_Target
{
    float2 uv = i.uv;
    float time = eye.w;
    float rainStrength = lensWater.x;
    float rainSpeed = lensWater.y;
    float caStrength = lensWater.z;
    float distort = lensWater.w;
    float hazeStrength = lensExtra.x;
    float flareStrength = lensFlare.x;
    float flareThreshold = lensFlare.y;
    float dirtStrength = lensFlare.z;
    float grainStrength = lensFlare.w;

    // 1. Optical UV warp (barrel/pincushion distortion, heat haze, rain droplets on lens).
    float rainHighlight = 0.0;
    [branch] if (distort != 0.0)
    {
        float2 c = uv * 2.0 - 1.0;
        c *= 1.0 + dot(c, c) * distort;
        uv = c * 0.5 + 0.5;
    }
    [branch] if (hazeStrength > 0.0)
    {
        float dHaze = DepthAt(saturate(uv));
        float distMask = smoothstep(0.90, 0.996, dHaze);
        float waveX = sin(uv.y * 42.0 - time * 5.2 + sin(uv.x * 18.0 + time * 1.7)) * 0.0032;
        float waveY = cos(uv.x * 32.0 - time * 4.1) * 0.0018;
        uv = saturate(uv + float2(waveX, waveY) * hazeStrength * distMask);
    }
    [branch] if (rainStrength > 0.0)
    {
        float dropSize = lensExtra.y;
        float sizeRand = lensExtra.z;
        float dropDensity = lensExtra.w;
        float densityScale = lerp(0.55, 1.55, saturate((dropDensity - 0.1) / 2.4));
        float rt = time * rainSpeed;
        float3 d1 = RainDropLayer(uv, rt, 6.5 * densityScale, 0.0, dropSize, sizeRand, dropDensity);
        float3 d2 = RainDropLayer(uv, rt * 0.85, 11.0 * densityScale, 7.3, dropSize, sizeRand, dropDensity);
        float3 ds = StaticDropLayer(uv, rt, 18.0 * densityScale, dropSize, sizeRand, dropDensity);
        float2 n = (d1.xy * 0.032 + d2.xy * 0.022 + ds.xy * 0.012) * rainStrength;
        float dropMask = saturate((d1.z + d2.z + ds.z) * rainStrength);
        uv = saturate(uv + n);
        // Specular glint on the upper-left rim of each droplet.
        rainHighlight = saturate(dot(normalize(n + 1e-5), normalize(float2(-0.6, -0.8)))) * dropMask * 0.28;
    }

    bool outOfBounds = any(uv < 0.0) || any(uv > 1.0);
    uv = saturate(uv);

    float3 color = outOfBounds ? float3(0, 0, 0) : ColorAt(uv);
    // Radial chromatic aberration (subtle RGB split strongest toward frame edges).
    [branch] if (!outOfBounds && caStrength > 0.0)
    {
        float2 toEdge = uv - 0.5;
        float edgeDist = dot(toEdge, toEdge) * 2.0;
        float2 caOff = toEdge * edgeDist * caStrength * 0.024;
        color.r = ColorAt(saturate(uv + caOff)).r;
        color.b = ColorAt(saturate(uv - caOff)).b;
    }
    [branch] if (rainHighlight > 0.0)
    {
        color += float3(0.85, 0.92, 1.0) * rainHighlight;
    }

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
            float4 fog = UpsampleVolume(uv, depth, i.position.xy);
            color = color*(1-fog.a)+fog.rgb;
        }
    }
    [branch] if (fogSceneColor.a > 0.0 || (fogHeightColor.a > 0.5 && fogHeightBounds.w > 0.0))
    {
        color = ApplyHeightAndSceneFog(color, uv, DepthAt(uv));
    }
    color *= Exposure();
    float3 bloomSample = float3(0, 0, 0);
    if (bloomAO.x > 0 || dirtStrength > 0)
    {
        bloomSample = BloomTexture.SampleLevel(LinearClamp, uv, 0).rgb;
    }
    if (bloomAO.x > 0)
    {
        color += bloomSample * bloomAO.x;
    }
    // 2. HDR optical overlays: Lens Flare & Lens Dirt (roll off naturally through tone mapping).
    [branch] if (flareStrength > 0.0)
    {
        color += ComputeLensFlare(uv, flareStrength, flareThreshold);
    }
    [branch] if (dirtStrength > 0.0)
    {
        float dirt = LensDirtMask(uv);
        color += bloomSample * dirt * dirtStrength * 2.2;
    }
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
    [branch] if (style.x > 0.5 && style.y > 0.0)
    {
        color = ApplyArtStyle(color, uv, i.position.xy);
    }
    float2 v = uv*2-1;
    color *= 1-lensFinish.z*smoothstep(.15,1.8,dot(v,v));
    // 3. Animated luminance-weighted film grain.
    [branch] if (grainStrength > 0.0)
    {
        float gNoise = StyleHash(i.position.xy + float2(frac(time * 7.13) * 513.0, frac(time * 13.37) * 389.0)) - 0.5;
        float midMask = lerp(1.0, 0.35, saturate(Luminance(color)));
        color = saturate(color + gNoise * grainStrength * 0.22 * midMask);
    }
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
