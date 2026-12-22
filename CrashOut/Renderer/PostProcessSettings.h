#pragma once

// A camera-local profile. Each effect can be bypassed without losing its parameters.
struct PostProcessSettings
{
    bool enabled = true;
    bool fxaa = true;
    bool autoExposure = false;
    float exposure = 0.0f;          // EV compensation
    float contrast = 1.0f;
    float saturation = 1.0f;
    float temperature = 0.0f;       // -1 cool, +1 warm
    float bloom = 0.15f;
    float bloomThreshold = 1.0f;
    float ambientOcclusion = 0.5f;
    float aoRadius = 0.5f;          // world units
    float volumetricLight = 0.2f;
    float volumetricDistance = 50.0f;
    int volumetricQuality = 0;      // 0 = Low, 1 = Medium, 2 = High
    float depthOfField = 0.5f;
    float focusDistance = 10.0f;
    float focusRange = 5.0f;
    float motionBlur = 0.35f;
    float vignette = 0.2f;
    float sharpening = 0.2f;
    int artStyle = 0;               // 0=None, 1=Toon, 2=Comic, 3=Sketch, 4=Pixel, 5=Watercolor, 6=Noir, 7=VHS/CRT
    float artStyleStrength = 1.0f;
    float artStyleParameter = 0.5f; // Outlines / pixel size / brush / distortion depending on style
    float artStyleBands = 4.0f;     // Quantization bands for Toon / Comic / Pixel
    int artStyleAccent = 0;         // Noir accent color: 0=None, 1=Red, 2=Orange, 3=Yellow, 4=Green, 5=Cyan, 6=Blue, 7=Purple
    bool artStyleOutlines = true;   // Toggle ink outlines for Noir / Sin City

    // Optical & camera lens effects.
    float lensFlare = 0.4f;
    float lensFlareThreshold = 1.0f;
    float lensDirt = 0.4f;
    float rainDrops = 0.5f;
    float rainDropsSpeed = 1.0f;    // -4..+4 (positive = downward, negative = upward)
    float rainDropsSize = 1.0f;     // 0.25..3.0 droplet radius multiplier
    float rainDropsRandomness = 0.5f; // 0..1 size randomization ratio
    float rainDropsDensity = 1.0f;  // 0.1..2.5 grid density & spawn rate
    float chromaticAberration = 0.35f;
    float lensDistortion = 0.0f;    // -0.5 pincushion .. +0.5 barrel
    float filmGrain = 0.15f;
    float heatHaze = 0.25f;

    // Default image is unchanged: only grading, bloom and FXAA start enabled.
    bool colorGradingEnabled = true;
    bool bloomEnabled = true;
    bool ambientOcclusionEnabled = false;
    bool volumetricLightEnabled = false;
    bool depthOfFieldEnabled = false;
    bool motionBlurEnabled = false;
    bool vignetteEnabled = false;
    bool sharpeningEnabled = false;
    bool artStyleEnabled = false;
    bool lensFlareEnabled = false;
    bool lensDirtEnabled = false;
    bool rainDropsEnabled = false;
    bool chromaticAberrationEnabled = false;
    bool filmGrainEnabled = false;
    bool heatHazeEnabled = false;

    // FXAA and sharpening are LDR-only filters and do not require a
    // composite/HDR pass; color grading is never implicitly enabled by them.
    bool NeedsComposite() const
    {
        return colorGradingEnabled || autoExposure ||
            (bloomEnabled && bloom > 0) ||
            (ambientOcclusionEnabled && ambientOcclusion > 0) ||
            (volumetricLightEnabled && volumetricLight > 0) ||
            (depthOfFieldEnabled && depthOfField > 0) ||
            (motionBlurEnabled && motionBlur > 0) ||
            (vignetteEnabled && vignette > 0) ||
            (artStyleEnabled && artStyle > 0 && artStyleStrength > 0) ||
            (lensFlareEnabled && lensFlare > 0) ||
            (lensDirtEnabled && lensDirt > 0) ||
            (rainDropsEnabled && rainDrops > 0) ||
            (chromaticAberrationEnabled && (chromaticAberration > 0 || lensDistortion != 0)) ||
            (filmGrainEnabled && filmGrain > 0) ||
            (heatHazeEnabled && heatHaze > 0);
    }

    bool NeedsFinalFilter() const
    {
        return fxaa || (sharpeningEnabled && sharpening > 0);
    }

    bool HasActiveEffects() const
    {
        return NeedsComposite() || NeedsFinalFilter();
    }

    // Render with a temporary effective copy, never modify the saved profile.
    // Zero strength still skips the corresponding pass/samples.
    PostProcessSettings Effective() const
    {
        auto result = *this;
        if (!colorGradingEnabled)
        {
            result.exposure = 0.0f;
            result.contrast = 1.0f;
            result.saturation = 1.0f;
            result.temperature = 0.0f;
        }
        if (!bloomEnabled) result.bloom = 0.0f;
        if (!ambientOcclusionEnabled) result.ambientOcclusion = 0.0f;
        if (!volumetricLightEnabled) result.volumetricLight = 0.0f;
        if (!depthOfFieldEnabled) result.depthOfField = 0.0f;
        if (!motionBlurEnabled) result.motionBlur = 0.0f;
        if (!vignetteEnabled) result.vignette = 0.0f;
        if (!sharpeningEnabled) result.sharpening = 0.0f;
        if (!artStyleEnabled) { result.artStyle = 0; result.artStyleStrength = 0.0f; }
        if (!lensFlareEnabled) result.lensFlare = 0.0f;
        if (!lensDirtEnabled) result.lensDirt = 0.0f;
        if (!rainDropsEnabled) result.rainDrops = 0.0f;
        if (!chromaticAberrationEnabled) { result.chromaticAberration = 0.0f; result.lensDistortion = 0.0f; }
        if (!filmGrainEnabled) result.filmGrain = 0.0f;
        if (!heatHazeEnabled) result.heatHaze = 0.0f;
        return result;
    }
};
