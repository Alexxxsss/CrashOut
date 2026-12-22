#include "ShaderData.hlsli"

cbuffer WaterBuffer : register(b4)
{
    float4 cWaterTimeLevel; // x: time (sec), y: water level (local Y), z: style (0..3), w: opacity
    float4 cWaterWaves;     // x: wave height, y: wave speed, z: wave scale, w: foam width
    float4 cWaterBounds;    // x: terrain width, y: terrain depth, z: min height, w: max height
    float4 cWaterShallow;   // rgb: shallow color, w: hasHeightmap (0/1)
    float4 cWaterDeep;      // rgb: deep color, w: extendEnabled (0/1)
    float4 cWaterFoam;      // rgb: foam color, w: extendRange
    float4 cWaterEye;       // xyz: camera world position, w: 0
};

Texture2D<float> gWaterHeightmap : register(t8);

float2 WaterHash22(float2 p)
{
    p = float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)));
    return frac(sin(p) * 43758.5453123);
}

float WaterNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);

    float a = WaterHash22(i).x;
    float b = WaterHash22(i + float2(1.0, 0.0)).x;
    float c = WaterHash22(i + float2(0.0, 1.0)).x;
    float d = WaterHash22(i + float2(1.0, 1.0)).x;

    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float WaterFbm(float2 p)
{
    float v = 0.0;
    float a = 0.5;
    float2x2 rot = float2x2(0.80, -0.60, 0.60, 0.80);
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        v += a * WaterNoise(p);
        p = mul(p, rot) * 2.03;
        a *= 0.5;
    }
    return v;
}

float WaterVoronoi(float2 x, float time)
{
    float2 n = floor(x);
    float2 f = frac(x);
    float minDist = 1.0;

    [unroll]
    for (int j = -1; j <= 1; ++j)
    {
        [unroll]
        for (int i = -1; i <= 1; ++i)
        {
            float2 g = float2((float)i, (float)j);
            float2 o = WaterHash22(n + g);
            o = 0.5 + 0.42 * sin(time * 1.15 + 6.28318 * o);
            float2 r = g + o - f;
            minDist = min(minDist, dot(r, r));
        }
    }
    return sqrt(minDist);
}

float SampleWaterShadow(float3 worldPosition)
{
    float result = 1.0;
    if (cShadowSettings.x >= 0.5)
    {
        float4 lightClip = mul(float4(worldPosition, 1.0), cShadowViewProjection);
        if (lightClip.w > 0.0)
        {
            float3 projected = lightClip.xyz / lightClip.w;
            float2 uv = float2(projected.x * 0.5 + 0.5, 0.5 - projected.y * 0.5);
            if (uv.x >= 0.0 && uv.x <= 1.0 && uv.y >= 0.0 && uv.y <= 1.0 && projected.z >= 0.0 && projected.z <= 1.0)
            {
                float shadow = gShadowMap.SampleCmpLevelZero(gShadowSampler, uv, projected.z - cShadowSettings.y);
                float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
                result = lerp(1.0, shadow, smoothstep(0.0, 0.04, edge));
            }
        }
    }
    return result;
}

float ComputeWaterDepth(float2 localXZ)
{
    float depth = 8.0;
    if (cWaterShallow.w >= 0.5 && cWaterBounds.x > 0.001 && cWaterBounds.y > 0.001)
    {
        float2 uv = localXZ / max(cWaterBounds.xy, float2(0.001, 0.001));
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        {
            // Extended water outside the landscape border behaves as deep open ocean.
            depth = 20.0;
        }
        else
        {
            float groundY = gWaterHeightmap.SampleLevel(gTextureSampler, uv, 0);
            depth = max(0.0, cWaterTimeLevel.y - groundY);

            // Smoothly transition into open ocean near the border when extended water is enabled.
            if (cWaterDeep.w > 0.5)
            {
                float edgeDist = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
                float oceanBlend = 1.0 - smoothstep(0.0, 0.015, edgeDist);
                depth = lerp(depth, 20.0, oceanBlend * 0.25);
            }
        }
    }
    return depth;
}

float3 ComputeRealisticNormal(float2 xz, float time, float scale, float waveHeight)
{
    float2 p1 = xz * (scale * 1.15) + float2(time * 0.14, time * 0.09);
    float2 p2 = xz * (scale * 2.10) + float2(-time * 0.19, time * 0.12);
    float2 p3 = xz * (scale * 4.30) + float2(time * 0.27, -time * 0.21);

    float eps = 0.22;
    float h0 = WaterFbm(p1) * 0.55 + WaterFbm(p2) * 0.30 + WaterNoise(p3) * 0.15;
    float hx = WaterFbm(p1 + float2(eps, 0.0)) * 0.55 + WaterFbm(p2 + float2(eps, 0.0)) * 0.30 + WaterNoise(p3 + float2(eps, 0.0)) * 0.15;
    float hz = WaterFbm(p1 + float2(0.0, eps)) * 0.55 + WaterFbm(p2 + float2(0.0, eps)) * 0.30 + WaterNoise(p3 + float2(0.0, eps)) * 0.15;

    float strength = clamp(0.85 + waveHeight * 1.8, 0.4, 3.2);
    return normalize(float3((h0 - hx) * strength, 1.0, (h0 - hz) * strength));
}

void GetSunLight(out float3 outDir, out float3 outColor, out float outIntensity)
{
    outDir = normalize(float3(0.45, 0.78, 0.42));
    outColor = float3(1.0, 0.96, 0.88);
    outIntensity = 1.0;
    if (cDirectionalCount > 0)
    {
        outDir = -normalize(cDirectionalLights[0].direction.xyz);
        outColor = cDirectionalLights[0].colorIntensity.rgb;
        outIntensity = cDirectionalLights[0].colorIntensity.a;
    }
}

float4 main(PixelInput input) : SV_Target
{
    float time = cWaterTimeLevel.x * cWaterWaves.y;
    int style = (int)(cWaterTimeLevel.z + 0.5);
    float opacity = saturate(cWaterTimeLevel.w);
    float waveHeight = cWaterWaves.x;
    float scale = max(0.01, cWaterWaves.z);
    float foamWidth = max(0.05, cWaterWaves.w);

    float3 shallowCol = cWaterShallow.rgb;
    float3 deepCol = cWaterDeep.rgb;
    float3 foamCol = cWaterFoam.rgb;

    float2 localXZ = input.localPosition.xz;
    float depth = ComputeWaterDepth(localXZ);
    float3 V = normalize(cWaterEye.xyz - input.worldPosition);
    float3 geoN = normalize(input.worldNormal);

    float3 sunDir, sunColor;
    float sunIntensity;
    GetSunLight(sunDir, sunColor, sunIntensity);
    float shadow = SampleWaterShadow(input.worldPosition);
    float3 ambient = cAmbient.rgb * cAmbient.a;

    float3 finalColor = deepCol;
    float finalAlpha = opacity;

    if (style == 0)
    {
        // Stylized / Cartoon water: bright depth gradient, cellular caustics, bubbly shore foam.
        float depthFactor = saturate(1.0 - exp(-depth * 0.22));
        float3 base = lerp(shallowCol, deepCol, depthFactor);

        // Animated dual-layer Voronoi caustics brightest in shallow zones.
        float c1 = WaterVoronoi(localXZ * scale * 1.4 + float2(time * 0.22, -time * 0.14), time);
        float c2 = WaterVoronoi(localXZ * scale * 2.1 - float2(time * 0.18, time * 0.20), time * 0.85);
        float caustic = smoothstep(0.55, 0.92, c1 * 0.65 + c2 * 0.45);
        float causticMask = lerp(0.85, 0.28, depthFactor);
        base = lerp(base, foamCol, caustic * causticMask * 0.42);

        // Gentle animated wave shimmer lines.
        float ripple = WaterNoise(localXZ * scale * 0.9 + float2(time * 0.35, -time * 0.25));
        base += ripple * 0.05 * shallowCol;

        // Crisp stylized shoreline foam with organic wobble.
        float wobble = (WaterNoise(localXZ * scale * 2.2 + time * 0.45) - 0.5) * 0.75;
        float foamDist = depth + wobble * 0.45 * foamWidth;
        float shoreLine = 1.0 - smoothstep(0.0, foamWidth * 0.65, foamDist);
        float foamRing = smoothstep(foamWidth * 0.42, foamWidth * 0.55, foamDist) *
                         (1.0 - smoothstep(foamWidth * 0.55, foamWidth * 0.95, foamDist)) *
                         smoothstep(0.32, 0.68, sin(depth * 4.5 - time * 2.2) * 0.5 + 0.5);
        float foam = saturate(shoreLine + foamRing * 0.55) * (cWaterShallow.w > 0.5 ? 1.0 : 0.0);

        float ndl = saturate(dot(geoN, sunDir));
        float3 H = normalize(sunDir + V);
        float spec = pow(saturate(dot(geoN, H)), 64.0);
        float cartoonSpec = smoothstep(0.45, 0.58, spec) * 0.85;

        float3 lightTerm = ambient * 0.95 + sunColor * sunIntensity * (0.45 + 0.55 * ndl) * lerp(0.65, 1.0, shadow);
        finalColor = lerp(base * lightTerm, foamCol * (ambient + sunColor * 0.75), foam);
        finalColor += sunColor * cartoonSpec * shadow * 0.85;

        float edgeFade = cWaterShallow.w > 0.5 ? smoothstep(0.0, 0.35, depth) : 1.0;
        finalAlpha = saturate(max(foam * 0.95, lerp(opacity * 0.55, opacity, depthFactor)) * max(edgeFade, foam));
    }
    else if (style == 1)
    {
        // Realistic water: procedural multi-octave normals, Beer-Lambert absorption, Fresnel sky reflection & GGX sun glint.
        float3 detailN = ComputeRealisticNormal(localXZ, time, scale, waveHeight);
        float3 N = normalize(lerp(geoN, detailN, 0.78));

        // Beer-Lambert depth absorption.
        float absorption = 1.0 - exp(-depth * 0.34);
        float3 waterBody = lerp(shallowCol, deepCol, absorption);

        // Schlick Fresnel reflection.
        float ndv = saturate(dot(N, V));
        float fresnel = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);

        // Sky / horizon gradient reflection tinted by ambient and sun direction.
        float3 R = reflect(-V, N);
        float horizon = pow(1.0 - saturate(abs(R.y)), 3.2);
        float3 zenithColor = lerp(float3(0.08, 0.16, 0.30), ambient * 0.9 + float3(0.18, 0.32, 0.52), 0.65);
        float3 horizonColor = lerp(float3(0.55, 0.68, 0.82), sunColor * 0.75 + float3(0.32, 0.38, 0.45), 0.55);
        float3 reflection = lerp(zenithColor, horizonColor, horizon);

        // Sun reflection glitter / specular lobe.
        float3 H = normalize(sunDir + V);
        float ndh = saturate(dot(N, H));
        float rough = 0.08;
        float a2 = rough * rough * rough * rough;
        float denom = ndh * ndh * (a2 - 1.0) + 1.0;
        float ggx = a2 / max(3.14159265 * denom * denom, 0.0001);
        float3 sunSpec = sunColor * sunIntensity * min(ggx * 0.22, 4.5) * shadow;

        // Subtle subsurface scattering backlit by the sun through wave crests.
        float scatter = pow(saturate(dot(V, -sunDir + N * 0.45)), 3.0) * saturate(0.25 + waveHeight * 1.4);
        float3 sss = shallowCol * sunColor * scatter * 0.35;

        // Natural shoreline & subtle wave-crest foam.
        float shoreNoise = WaterFbm(localXZ * scale * 2.8 + float2(time * 0.22, -time * 0.16));
        float shoreFoam = (1.0 - smoothstep(0.0, foamWidth * 0.85, depth)) * smoothstep(0.28, 0.72, shoreNoise + (1.0 - saturate(depth / foamWidth)) * 0.65);
        shoreFoam *= (cWaterShallow.w > 0.5 ? 1.0 : 0.0);
        float crestFoam = smoothstep(0.62, 0.92, shoreNoise) * saturate(waveHeight * 0.35) * smoothstep(0.5, 2.5, depth) * 0.28;
        float foam = saturate(shoreFoam + crestFoam);

        float ndl = saturate(dot(N, sunDir));
        float3 lighting = ambient + sunColor * sunIntensity * (0.28 + 0.72 * ndl) * lerp(0.55, 1.0, shadow);
        float3 litBody = waterBody * lighting + sss;

        // Add subtle point & spot light specular response.
        for (uint j = 0; j < cPointCount; ++j)
        {
            float3 delta = cPointLights[j].positionRange.xyz - input.worldPosition;
            float dist = length(delta);
            float range = cPointLights[j].positionRange.w;
            if (dist < range && dist > 0.001)
            {
                float3 L = delta / dist;
                float falloff = saturate(1.0 - dist / range);
                falloff *= falloff;
                float pSpec = pow(saturate(dot(N, normalize(L + V))), 96.0);
                litBody += cPointLights[j].colorIntensity.rgb * cPointLights[j].colorIntensity.a * falloff * (waterBody * saturate(dot(N, L)) + pSpec * 0.8);
            }
        }

        finalColor = lerp(litBody, reflection, saturate(fresnel * 0.88)) + sunSpec;
        finalColor = lerp(finalColor, foamCol * max(lighting, float3(0.35, 0.35, 0.35)), foam * 0.88);

        float edgeFade = cWaterShallow.w > 0.5 ? smoothstep(0.0, 0.45, depth) : 1.0;
        finalAlpha = saturate(lerp(opacity * 0.42, max(opacity, 0.94), max(absorption, fresnel)) * max(edgeFade, foam));
        finalAlpha = max(finalAlpha, foam * 0.92 * edgeFade);
    }
    else
    {
        // Cel-Shaded water: stepped depth bands, sharp toon specular oval, graphic foam rings & ink shore edge.
        float depthNorm = saturate(depth / max(foamWidth * 5.0, 4.0));
        float band = floor(depthNorm * 3.0) / 2.0;
        float3 base = lerp(shallowCol, deepCol, saturate(band));

        // Flat quantized ripple patches.
        float r1 = WaterNoise(localXZ * scale * 1.15 + float2(time * 0.30, time * 0.12));
        float r2 = WaterNoise(localXZ * scale * 1.80 - float2(time * 0.20, time * 0.28));
        float rippleBand = step(0.62, r1 * 0.6 + r2 * 0.4);
        base = lerp(base, base * 1.22 + 0.04, rippleBand * 0.65);

        // Stepped toon lighting.
        float ndl = saturate(dot(geoN, sunDir));
        float toonLight = ndl > 0.55 ? 1.0 : (ndl > 0.22 ? 0.78 : 0.58);
        toonLight *= lerp(0.70, 1.0, shadow);

        // Sharp toon specular highlight.
        float3 H = normalize(sunDir + V);
        float spec = pow(saturate(dot(geoN, H)), 48.0);
        float toonSpec = step(0.55, spec);

        // Graphic sharp-edged shoreline foam bands.
        float wobble = sin(localXZ.x * scale * 3.0 + time * 1.8) * cos(localXZ.y * scale * 2.6 - time * 1.3) * 0.25;
        float dW = depth + wobble * foamWidth;
        float outerRing = step(dW, foamWidth * 0.48);
        float waveRing = step(abs(dW - foamWidth * (0.85 + 0.18 * sin(time * 2.1 + localXZ.x * 0.4))), foamWidth * 0.12);
        float foam = saturate(outerRing + waveRing * 0.85) * (cWaterShallow.w > 0.5 ? 1.0 : 0.0);

        // Subtle crisp dark edge contour right where water meets land.
        float contour = (1.0 - step(foamWidth * 0.08, depth)) * (cWaterShallow.w > 0.5 ? 1.0 : 0.0);

        finalColor = base * (ambient * 0.75 + sunColor * sunIntensity * toonLight * 0.85);
        finalColor = lerp(finalColor, foamCol, foam);
        finalColor += sunColor * toonSpec * 0.85;
        finalColor = lerp(finalColor, deepCol * 0.35, contour * 0.55);

        finalAlpha = saturate(max(foam, opacity));
    }

    return float4(max(finalColor, float3(0.0, 0.0, 0.0)), finalAlpha);
}
