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
}
