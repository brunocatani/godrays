#pragma once

#include "render/GodraysDataDiagnostic.h"
#include "render/StereoCamera.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace godrays::render
{
    struct GfsdkViewerDesc
    {
        std::array<float, 16> projection{};
        std::array<float, 16> viewProjection{};
        std::array<float, 3> eyePosition{};
        std::uint32_t viewportWidth{};
        std::uint32_t viewportHeight{};
    };

    static_assert(std::is_standard_layout_v<GfsdkViewerDesc>);
    static_assert(std::is_trivially_copyable_v<GfsdkViewerDesc>);
    static_assert(offsetof(GfsdkViewerDesc, projection) == 0x00);
    static_assert(offsetof(GfsdkViewerDesc, viewProjection) == 0x40);
    static_assert(offsetof(GfsdkViewerDesc, eyePosition) == 0x80);
    static_assert(offsetof(GfsdkViewerDesc, viewportWidth) == 0x8C);
    static_assert(offsetof(GfsdkViewerDesc, viewportHeight) == 0x90);
    static_assert(sizeof(GfsdkViewerDesc) == 0x94);

    struct GfsdkMediumDesc
    {
        std::array<float, 3> airScatter{};
        std::array<float, 3> forwardScatter{};
        std::array<float, 3> backScatter{};
        float forwardPhase{};
        float backPhase{};
        std::array<float, 3> sigmaAbsorption{};
    };

    static_assert(std::is_standard_layout_v<GfsdkMediumDesc>);
    static_assert(std::is_trivially_copyable_v<GfsdkMediumDesc>);
    static_assert(offsetof(GfsdkMediumDesc, airScatter) == 0x00);
    static_assert(offsetof(GfsdkMediumDesc, forwardScatter) == 0x0C);
    static_assert(offsetof(GfsdkMediumDesc, backScatter) == 0x18);
    static_assert(offsetof(GfsdkMediumDesc, forwardPhase) == 0x24);
    static_assert(offsetof(GfsdkMediumDesc, backPhase) == 0x28);
    static_assert(offsetof(GfsdkMediumDesc, sigmaAbsorption) == 0x2C);
    static_assert(sizeof(GfsdkMediumDesc) == 0x38);

    struct GfsdkLightDesc
    {
        std::uint32_t type{};
        std::array<float, 16> lightToWorld{};
        std::array<float, 3> lightColor{};
        std::array<float, 3> lightDirection{};
        float lightToEyeDepth{};
        std::array<float, 8> typeTail{};
    };

    static_assert(std::is_standard_layout_v<GfsdkLightDesc>);
    static_assert(std::is_trivially_copyable_v<GfsdkLightDesc>);
    static_assert(offsetof(GfsdkLightDesc, type) == 0x00);
    static_assert(offsetof(GfsdkLightDesc, lightToWorld) == 0x04);
    static_assert(offsetof(GfsdkLightDesc, lightColor) == 0x44);
    static_assert(offsetof(GfsdkLightDesc, lightDirection) == 0x50);
    static_assert(offsetof(GfsdkLightDesc, lightToEyeDepth) == 0x5C);
    static_assert(offsetof(GfsdkLightDesc, typeTail) == 0x60);
    static_assert(sizeof(GfsdkLightDesc) == 0x80);

    struct GfsdkShadowMapRecord
    {
        std::uint32_t viewportX{};
        std::uint32_t viewportY{};
        std::uint32_t viewportWidth{};
        std::uint32_t viewportHeight{};
        std::array<float, 16> lightProjection{};
        std::uint32_t arrayIndex{};
    };

    struct GfsdkShadowMapDesc
    {
        std::uint32_t layout{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::array<GfsdkShadowMapRecord, 4> records{};
    };

    static_assert(std::is_standard_layout_v<GfsdkShadowMapRecord>);
    static_assert(std::is_trivially_copyable_v<GfsdkShadowMapRecord>);
    static_assert(offsetof(GfsdkShadowMapRecord, viewportX) == 0x00);
    static_assert(offsetof(GfsdkShadowMapRecord, viewportY) == 0x04);
    static_assert(offsetof(GfsdkShadowMapRecord, viewportWidth) == 0x08);
    static_assert(offsetof(GfsdkShadowMapRecord, viewportHeight) == 0x0C);
    static_assert(offsetof(GfsdkShadowMapRecord, lightProjection) == 0x10);
    static_assert(offsetof(GfsdkShadowMapRecord, arrayIndex) == 0x50);
    static_assert(sizeof(GfsdkShadowMapRecord) == 0x54);
    static_assert(std::is_standard_layout_v<GfsdkShadowMapDesc>);
    static_assert(std::is_trivially_copyable_v<GfsdkShadowMapDesc>);
    static_assert(offsetof(GfsdkShadowMapDesc, layout) == 0x00);
    static_assert(offsetof(GfsdkShadowMapDesc, textureWidth) == 0x04);
    static_assert(offsetof(GfsdkShadowMapDesc, textureHeight) == 0x08);
    static_assert(offsetof(GfsdkShadowMapDesc, records) == 0x0C);
    static_assert(sizeof(GfsdkShadowMapDesc) == 0x15C);

    enum class GfsdkViewerDescStatus : std::uint32_t
    {
        valid,
        cameraInvalid,
        dimensionsUnavailable,
        stereoTargetMismatch,
        sourceValuesInvalid,
        compositionMismatch,
        absoluteCompositionMismatch
    };

    struct GfsdkViewerDescPair
    {
        bool valid{};
        GfsdkViewerDescStatus status{
            GfsdkViewerDescStatus::cameraInvalid
        };
        std::array<GfsdkViewerDesc, 2> eyes{};
        std::array<float, 2> cameraCompositionError{};
        std::array<float, 2> cameraCompositionToleranceRatio{};
        std::array<float, 2> absoluteCompositionError{};
        std::array<float, 2> absoluteCompositionToleranceRatio{};
        std::uint32_t perEyeWidth{};
        std::uint32_t perEyeHeight{};
        std::uint32_t stereoTargetWidth{};
        std::uint32_t stereoTargetHeight{};
    };

    enum class GfsdkMediumDescStatus : std::uint32_t
    {
        valid,
        godraysDataInvalid,
        sourceValuesInvalid,
        convertedValuesInvalid
    };

    struct GfsdkMediumDescAssembly
    {
        bool valid{};
        GfsdkMediumDescStatus status{
            GfsdkMediumDescStatus::godraysDataInvalid
        };
        GfsdkMediumDesc descriptor{};
        float beginDistanceScale{};
        float sourceIntensity{};
    };

    struct GfsdkDirectionalLightSource
    {
        bool valid{};
        std::array<std::array<float, 3>, 2> eyeDirection{};
        std::array<float, 3> color{};
    };

    enum class GfsdkLightDescStatus : std::uint32_t
    {
        valid,
        sourceInvalid,
        sourceValuesInvalid,
        stereoDirectionMismatch,
        sourceDirectionNotNormalized,
        colorInvalid,
        convertedValuesInvalid
    };

    struct GfsdkLightDescAssembly
    {
        bool valid{};
        GfsdkLightDescStatus status{
            GfsdkLightDescStatus::sourceInvalid
        };
        GfsdkLightDesc descriptor{};
        std::array<float, 2> sourceDirectionNorm{};
        float eyeDirectionDifference{};
        float assembledDirectionNorm{};
    };

    struct GfsdkDirectionalShadowSource
    {
        bool valid{};
        bool resourceContractValid{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::uint32_t textureArraySize{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t cascadeMask{};
        std::uint32_t availableCascadeCount{};
        std::array<bool, 4> projectionPopulated{};
        std::array<std::array<float, 16>, 4> textureProjections{};
    };

    enum class GfsdkShadowMapDescStatus : std::uint32_t
    {
        valid,
        sourceInvalid,
        resourceContractInvalid,
        cascadeMaskInvalid,
        cascadeProjectionInvalid,
        sliceRangeInvalid,
        conversionMismatch
    };

    struct GfsdkShadowMapDescAssembly
    {
        bool valid{};
        GfsdkShadowMapDescStatus status{
            GfsdkShadowMapDescStatus::sourceInvalid
        };
        GfsdkShadowMapDesc descriptor{};
        std::uint32_t activeCascadeCount{};
        std::uint32_t sourceCascadeMask{};
        std::array<float, 4> conversionError{};
        std::array<float, 4> conversionToleranceRatio{};
    };

    [[nodiscard]] GfsdkViewerDescPair assembleGfsdkViewerDescs(
        const StereoCameraSnapshot& camera,
        std::uint32_t perEyeWidth,
        std::uint32_t perEyeHeight,
        std::uint32_t stereoTargetWidth,
        std::uint32_t stereoTargetHeight) noexcept;

    [[nodiscard]] const char* gfsdkViewerDescStatusName(
        GfsdkViewerDescStatus status) noexcept;

    [[nodiscard]] GfsdkMediumDescAssembly assembleGfsdkMediumDesc(
        const GodraysDataSnapshot& godraysData) noexcept;

    [[nodiscard]] const char* gfsdkMediumDescStatusName(
        GfsdkMediumDescStatus status) noexcept;

    [[nodiscard]] GfsdkLightDescAssembly assembleGfsdkDirectionalLightDesc(
        const GfsdkDirectionalLightSource& source) noexcept;

    [[nodiscard]] const char* gfsdkLightDescStatusName(
        GfsdkLightDescStatus status) noexcept;

    [[nodiscard]] GfsdkShadowMapDescAssembly assembleGfsdkShadowMapDesc(
        const GfsdkDirectionalShadowSource& source) noexcept;

    [[nodiscard]] const char* gfsdkShadowMapDescStatusName(
        GfsdkShadowMapDescStatus status) noexcept;
}
