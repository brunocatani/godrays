#include "render/SunbeamsProjectionModel.h"
#include "render/SunbeamsProjectionPhase.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

namespace
{
    [[nodiscard]] constexpr std::array<float, 16> identity() noexcept
    {
        return {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
    }

    [[nodiscard]] godrays::render::SunbeamsProjectionInput
        identityInput() noexcept
    {
        godrays::render::SunbeamsProjectionInput input{};
        input.behindCameraFallbackDirection = { 1.0f, 0.0f };
        for (auto& eye : input.eyes) {
            eye.view = identity();
            eye.projection = identity();
        }
        return input;
    }

    [[nodiscard]] godrays::render::SunbeamsProjectionInput
        perspectiveInput() noexcept
    {
        auto input = identityInput();
        for (auto& eye : input.eyes) {
            eye.projection[15] = 0.0f;
            eye.projection[11] = 1.0f;
        }
        return input;
    }

    [[nodiscard]] bool close(
        const float first,
        const float second,
        const float tolerance = 1.0e-5f) noexcept
    {
        return std::fabs(first - second) <= tolerance;
    }
}

int main()
{
    using godrays::render::sunbeams_projection_model::project;

    auto centered = identityInput();
    const auto centeredResult = project(centered);
    if (!centeredResult.valid || centeredResult.behindCamera ||
        !close(centeredResult.publishedLocalUv[0], 0.5f) ||
        !close(centeredResult.publishedLocalUv[1], 0.5f)) {
        std::cerr << "Centered stereo projection changed\n";
        return 1;
    }

    auto offscreen = identityInput();
    offscreen.worldPosition = { 4.0f, 0.0f, 0.0f };
    const auto offscreenResult = project(offscreen);
    if (!offscreenResult.valid || offscreenResult.behindCamera ||
        !close(offscreenResult.publishedLocalUv[0], 2.5f) ||
        offscreenResult.publishedLocalUv[0] <= 1.0f) {
        std::cerr << "Forward off-screen projection was clamped\n";
        return 2;
    }

    auto stereo = identityInput();
    stereo.worldPosition = { 1.0f, 0.0f, 0.0f };
    stereo.eyes[1].origin[0] = 0.2f;
    const auto stereoResult = project(stereo);
    if (!stereoResult.valid ||
        !close(stereoResult.eyeLocalUv[0][0], 1.0f) ||
        !close(stereoResult.eyeLocalUv[1][0], 0.9f) ||
        !close(stereoResult.publishedLocalUv[0], 0.95f)) {
        std::cerr << "Stereo midpoint publication changed\n";
        return 3;
    }

    auto behind = perspectiveInput();
    behind.worldPosition = { 0.0f, 0.0f, -2.0f };
    behind.behindCameraFallbackDirection = { 0.0f, -1.0f };
    behind.behindCameraFallbackValid = true;
    behind.sourceBehindCamera = true;
    const auto behindResult = project(behind);
    if (!behindResult.valid || !behindResult.behindCamera ||
        !close(behindResult.publishedLocalUv[0], 0.5f) ||
        behindResult.publishedLocalUv[1] > -0.99f ||
        !close(behindResult.stableDirection[0], 0.0f) ||
        !close(behindResult.stableDirection[1], -1.0f)) {
        std::cerr << "Behind-camera source did not remain off-screen\n";
        return 4;
    }

    auto rearLocked = perspectiveInput();
    rearLocked.worldPosition = { 1.0f, 0.5f, 2.0f };
    rearLocked.behindCameraFallbackDirection = { 0.6f, -0.8f };
    rearLocked.behindCameraFallbackValid = true;
    rearLocked.sourceBehindCamera = true;
    const auto rearLockedResult = project(rearLocked);
    rearLocked.worldPosition = { -50.0f, 50.0f, 2.0f };
    const auto rearMovedResult = project(rearLocked);
    if (!rearLockedResult.valid || !rearLockedResult.behindCamera ||
        !rearMovedResult.valid || !rearMovedResult.behindCamera ||
        !close(rearLockedResult.publishedLocalUv[0], 1.625f) ||
        !close(rearLockedResult.publishedLocalUv[1], -1.0f) ||
        !close(
            rearMovedResult.publishedLocalUv[0],
            rearLockedResult.publishedLocalUv[0]) ||
        !close(
            rearMovedResult.publishedLocalUv[1],
            rearLockedResult.publishedLocalUv[1]) ||
        !close(rearMovedResult.stableDirection[0], 0.6f) ||
        !close(rearMovedResult.stableDirection[1], -0.8f)) {
        std::cerr <<
            "Behind-camera head motion changed the locked ray direction\n";
        return 5;
    }

    auto rearSeed = perspectiveInput();
    rearSeed.worldPosition = { 1.0f, -2.0f, -2.0f };
    rearSeed.sourceBehindCamera = true;
    const auto rearSeedResult = project(rearSeed);
    if (!rearSeedResult.valid || !rearSeedResult.behindCamera ||
        !close(rearSeedResult.publishedLocalUv[0], 1.25f) ||
        !close(rearSeedResult.publishedLocalUv[1], -1.0f) ||
        !close(
            rearSeedResult.stableDirection[0],
            1.0f / std::sqrt(5.0f)) ||
        !close(
            rearSeedResult.stableDirection[1],
            -2.0f / std::sqrt(5.0f))) {
        std::cerr << "Initial rear observation did not seed one direction\n";
        return 6;
    }

    auto forwardPerspective = perspectiveInput();
    forwardPerspective.worldPosition = { 1.0f, 0.5f, 2.0f };
    const auto forwardPerspectiveResult = project(forwardPerspective);
    if (!forwardPerspectiveResult.valid ||
        forwardPerspectiveResult.behindCamera ||
        !close(forwardPerspectiveResult.publishedLocalUv[0], 0.75f) ||
        !close(forwardPerspectiveResult.publishedLocalUv[1], 0.625f)) {
        std::cerr << "Forward perspective projection changed\n";
        return 7;
    }

    auto frontWithNegativeClipW = perspectiveInput();
    frontWithNegativeClipW.worldPosition = { 1.0f, 0.5f, -2.0f };
    const auto frontWithNegativeClipWResult =
        project(frontWithNegativeClipW);
    if (!frontWithNegativeClipWResult.valid ||
        frontWithNegativeClipWResult.behindCamera ||
        !close(frontWithNegativeClipWResult.publishedLocalUv[0], 0.75f) ||
        !close(frontWithNegativeClipWResult.publishedLocalUv[1], 0.625f)) {
        std::cerr << "Native front classification did not own the phase\n";
        return 8;
    }

    godrays::render::SunbeamsProjectionPhaseLatch phaseLatch;
    if (phaseLatch.observe(true) !=
            godrays::render::SunbeamsProjectionPhase::frontTracking ||
        phaseLatch.observe(false) !=
            godrays::render::SunbeamsProjectionPhase::rearLocked ||
        phaseLatch.observe(true) !=
            godrays::render::SunbeamsProjectionPhase::rearLocked ||
        phaseLatch.observe(false) !=
            godrays::render::SunbeamsProjectionPhase::rearLocked ||
        phaseLatch.observe(true) !=
            godrays::render::SunbeamsProjectionPhase::rearLocked ||
        phaseLatch.observe(true) !=
            godrays::render::SunbeamsProjectionPhase::rearLocked ||
        phaseLatch.observe(true) !=
            godrays::render::SunbeamsProjectionPhase::frontTracking) {
        std::cerr << "Rear phase latch released on an unstable front sample\n";
        return 9;
    }

    auto extreme = identityInput();
    extreme.worldPosition = { 1000.0f, -500.0f, 0.0f };
    const auto extremeResult = project(extreme);
    if (!extremeResult.valid ||
        extremeResult.publishedLocalUv[0] > 8.50001f ||
        extremeResult.publishedLocalUv[1] < -7.50001f) {
        std::cerr << "Extreme source exceeded the bounded ray domain\n";
        return 10;
    }

    auto invalid = identityInput();
    invalid.worldPosition[0] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (project(invalid).valid) {
        std::cerr << "Non-finite source was accepted\n";
        return 11;
    }
    return 0;
}
