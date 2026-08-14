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
        perspectiveInput() noexcept
    {
        godrays::render::SunbeamsProjectionInput input{};
        for (auto& eye : input.eyes) {
            eye.view = identity();
            eye.projection = identity();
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

    [[nodiscard]] bool sameUv(
        const godrays::render::SunbeamsProjectionResult& first,
        const godrays::render::SunbeamsProjectionResult& second) noexcept
    {
        return close(
                   first.publishedLocalUv[0],
                   second.publishedLocalUv[0]) &&
            close(
                   first.publishedLocalUv[1],
                   second.publishedLocalUv[1]);
    }
}

int main()
{
    using godrays::render::sunbeams_projection_model::project;

    auto centered = perspectiveInput();
    centered.worldPosition = { 0.0f, 0.0f, 2.0f };
    const auto centeredResult = project(centered);
    if (!centeredResult.valid ||
        !close(centeredResult.publishedLocalUv[0], 0.5f) ||
        !close(centeredResult.publishedLocalUv[1], 0.5f) ||
        !close(centeredResult.sourceWorldDirection[2], 1.0f)) {
        std::cerr << "Centered directional projection changed\n";
        return 1;
    }

    auto offscreen = perspectiveInput();
    offscreen.worldPosition = { 4.0f, 0.0f, 1.0f };
    const auto offscreenResult = project(offscreen);
    if (!offscreenResult.valid ||
        !close(offscreenResult.publishedLocalUv[0], 2.5f) ||
        offscreenResult.publishedLocalUv[0] <= 1.0f) {
        std::cerr << "Forward off-screen direction was clamped early\n";
        return 2;
    }

    auto stereo = perspectiveInput();
    stereo.worldPosition = { 1.0f, 0.0f, 2.0f };
    stereo.eyes[1].origin[0] = 0.2f;
    const auto stereoResult = project(stereo);
    if (!stereoResult.valid ||
        !close(stereoResult.stereoCenterOrigin[0], 0.1f) ||
        !close(stereoResult.eyeLocalUv[0][0], 0.725f) ||
        !close(stereoResult.eyeLocalUv[1][0], 0.725f) ||
        !close(stereoResult.publishedLocalUv[0], 0.725f)) {
        std::cerr << "Shared stereo-center direction gained eye parallax\n";
        return 3;
    }

    auto front = perspectiveInput();
    front.worldPosition = { 1.0f, 0.5f, 2.0f };
    const auto frontResult = project(front);
    if (!frontResult.valid ||
        frontResult.negativeProjectiveW[0] ||
        !close(frontResult.publishedLocalUv[0], 0.75f) ||
        !close(frontResult.publishedLocalUv[1], 0.625f)) {
        std::cerr << "Accepted front projection changed\n";
        return 4;
    }

    auto antipode = perspectiveInput();
    antipode.worldPosition = { -1.0f, -0.5f, -2.0f };
    const auto antipodeResult = project(antipode);
    if (!antipodeResult.valid ||
        !antipodeResult.negativeProjectiveW[0] ||
        !sameUv(frontResult, antipodeResult)) {
        std::cerr << "Projective antipode changed the ray line\n";
        return 5;
    }

    auto translated = stereo;
    constexpr std::array<float, 3> translation{ 100.0f, -50.0f, 25.0f };
    for (std::size_t component = 0; component < translation.size();
         ++component) {
        translated.worldPosition[component] += translation[component];
        for (auto& eye : translated.eyes) {
            eye.origin[component] += translation[component];
        }
    }
    const auto translatedResult = project(translated);
    if (!translatedResult.valid || !sameUv(stereoResult, translatedResult)) {
        std::cerr << "World translation changed the sun direction\n";
        return 6;
    }

    auto narrowIpd = perspectiveInput();
    narrowIpd.worldPosition = { 1.0f, 0.5f, 2.0f };
    narrowIpd.eyes[0].origin[0] = -0.1f;
    narrowIpd.eyes[1].origin[0] = 0.1f;
    auto wideIpd = narrowIpd;
    wideIpd.eyes[0].origin[0] = -1.0f;
    wideIpd.eyes[1].origin[0] = 1.0f;
    const auto narrowIpdResult = project(narrowIpd);
    const auto wideIpdResult = project(wideIpd);
    if (!narrowIpdResult.valid || !wideIpdResult.valid ||
        !sameUv(narrowIpdResult, wideIpdResult)) {
        std::cerr << "IPD changed a shared directional source\n";
        return 7;
    }

    auto translatedView = front;
    for (auto& eye : translatedView.eyes) {
        eye.view[12] = 500.0f;
        eye.view[13] = -200.0f;
        eye.view[14] = 75.0f;
    }
    const auto translatedViewResult = project(translatedView);
    if (!translatedViewResult.valid ||
        !sameUv(frontResult, translatedViewResult)) {
        std::cerr << "View translation affected homogeneous direction\n";
        return 8;
    }

    auto positiveHorizon = perspectiveInput();
    positiveHorizon.worldPosition = { 1.0f, 0.0f, 1.0e-9f };
    auto negativeHorizon = positiveHorizon;
    negativeHorizon.worldPosition[2] = -1.0e-9f;
    const auto positiveHorizonResult = project(positiveHorizon);
    const auto negativeHorizonResult = project(negativeHorizon);
    if (!positiveHorizonResult.valid || !negativeHorizonResult.valid ||
        !close(positiveHorizonResult.publishedLocalUv[0], 8.5f) ||
        !close(negativeHorizonResult.publishedLocalUv[0], -7.5f)) {
        std::cerr << "Signed horizon crossing was not finite and bounded\n";
        return 9;
    }

    auto coincident = perspectiveInput();
    if (project(coincident).valid) {
        std::cerr << "Zero-length world direction was accepted\n";
        return 10;
    }
    auto invalid = perspectiveInput();
    invalid.worldPosition[0] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (project(invalid).valid) {
        std::cerr << "Non-finite source was accepted\n";
        return 11;
    }
    return 0;
}
