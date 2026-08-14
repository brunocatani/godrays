#include "render/SunbeamsProjectionModel.h"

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

    auto behind = identityInput();
    behind.worldPosition = { 0.0f, 0.0f, -2.0f };
    behind.behindCameraFallbackDirection = { 0.0f, -1.0f };
    for (auto& eye : behind.eyes) {
        eye.projection[15] = 0.0f;
        eye.projection[11] = 1.0f;
    }
    const auto behindResult = project(behind);
    if (!behindResult.valid || !behindResult.behindCamera ||
        !close(behindResult.publishedLocalUv[0], 0.5f) ||
        behindResult.publishedLocalUv[1] > -0.99f ||
        !close(behindResult.stableDirection[0], 0.0f) ||
        !close(behindResult.stableDirection[1], -1.0f)) {
        std::cerr << "Behind-camera source did not remain off-screen\n";
        return 4;
    }

    auto extreme = identityInput();
    extreme.worldPosition = { 1000.0f, -500.0f, 0.0f };
    const auto extremeResult = project(extreme);
    if (!extremeResult.valid ||
        extremeResult.publishedLocalUv[0] > 8.50001f ||
        extremeResult.publishedLocalUv[1] < -7.50001f) {
        std::cerr << "Extreme source exceeded the bounded ray domain\n";
        return 5;
    }

    auto invalid = identityInput();
    invalid.worldPosition[0] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (project(invalid).valid) {
        std::cerr << "Non-finite source was accepted\n";
        return 6;
    }
    return 0;
}
