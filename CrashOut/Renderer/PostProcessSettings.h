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
    float depthOfField = 0.5f;
    float focusDistance = 10.0f;
    float focusRange = 5.0f;
    float motionBlur = 0.35f;
    float vignette = 0.2f;
    float sharpening = 0.2f;

    // Default image is unchanged: only grading, bloom and FXAA start enabled.
    bool colorGradingEnabled = true;
    bool bloomEnabled = true;
    bool ambientOcclusionEnabled = false;
    bool volumetricLightEnabled = false;
    bool depthOfFieldEnabled = false;
    bool motionBlurEnabled = false;
    bool vignetteEnabled = false;
    bool sharpeningEnabled = false;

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
            (vignetteEnabled && vignette > 0);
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
        return result;
    }
};
