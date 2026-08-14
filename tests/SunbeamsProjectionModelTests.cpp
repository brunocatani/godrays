#include "render/SunbeamsProjectionModel.h"

#include <algorithm>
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

    [[nodiscard]] float maximumPublishedOffset(
        const godrays::render::SunbeamsProjectionResult& value) noexcept
    {
        return (std::max)(
            std::fabs(value.publishedLocalUv[0] - 0.5f),
            std::fabs(value.publishedLocalUv[1] - 0.5f));
    }
}

int main()
{
    using godrays::render::sunbeams_projection_model::project;

    auto centered = perspectiveInput();
    centered.worldPosition = { 0.0f, 0.0f, 2.0f };
    const auto centeredResult = project(centered);
    if (!centeredResult.valid || centeredResult.rearFacing ||
        !close(centeredResult.publishedLocalUv[0], 0.5f) ||
        !close(centeredResult.publishedLocalUv[1], 0.5f) ||
        !close(centeredResult.sourceWorldDirection[2], 1.0f)) {
        std::cerr << "Centered directional projection changed\n";
        return 1;
    }

    auto offscreen = perspectiveInput();
    offscreen.worldPosition = { 4.0f, 0.0f, 1.0f };
    const auto offscreenResult = project(offscreen);
    if (!offscreenResult.valid || offscreenResult.rearFacing ||
        !close(offscreenResult.publishedLocalUv[0], 2.5f) ||
        offscreenResult.publishedLocalUv[0] <= 1.0f) {
        std::cerr << "Forward off-screen direction was clamped early\n";
        return 2;
    }

    auto stereo = perspectiveInput();
    stereo.worldPosition = { 1.0f, 0.0f, 2.0f };
    stereo.eyes[1].origin[0] = 0.2f;
    const auto stereoResult = project(stereo);
    if (!stereoResult.valid || stereoResult.rearFacing ||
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
    if (!frontResult.valid || frontResult.rearFacing ||
        !frontResult.lineReferenceValid ||
        frontResult.negativeProjectiveW[0] ||
        !close(frontResult.publishedLocalUv[0], 0.75f) ||
        !close(frontResult.publishedLocalUv[1], 0.625f)) {
        std::cerr << "Accepted front projection changed\n";
        return 4;
    }

    auto rear = perspectiveInput();
    rear.worldPosition = { -1.0f, -0.5f, -2.0f };
    rear.rearLineReference = frontResult.stableLineDirection;
    rear.rearLineReferenceValid = frontResult.lineReferenceValid;
    const auto rearResult = project(rear);
    if (!rearResult.valid || !rearResult.rearFacing ||
        !rearResult.lineReferenceValid ||
        !rearResult.negativeProjectiveW[0] ||
        !close(rearResult.publishedLocalUv[0], 2.0f) ||
        !close(rearResult.publishedLocalUv[1], 1.25f) ||
        maximumPublishedOffset(rearResult) < 1.49999f ||
        !close(
            rearResult.eyeLocalUv[0][0],
            rearResult.eyeLocalUv[1][0]) ||
        !close(
            rearResult.eyeLocalUv[0][1],
            rearResult.eyeLocalUv[1][1])) {
        std::cerr << "Rear direction did not use one strong endpoint\n";
        return 5;
    }

    auto translated = rear;
    constexpr std::array<float, 3> translation{ 100.0f, -50.0f, 25.0f };
    for (std::size_t component = 0; component < translation.size();
         ++component) {
        translated.worldPosition[component] += translation[component];
        for (auto& eye : translated.eyes) {
            eye.origin[component] += translation[component];
        }
    }
    const auto translatedResult = project(translated);
    if (!translatedResult.valid || !translatedResult.rearFacing ||
        !sameUv(rearResult, translatedResult)) {
        std::cerr << "World translation changed the rear ray line\n";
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

    auto firstSide = perspectiveInput();
    firstSide.worldPosition = { 1.0e-3f, 0.0f, -1.0f };
    firstSide.rearLineReference = { 1.0f, 0.0f };
    firstSide.rearLineReferenceValid = true;
    const auto firstSideResult = project(firstSide);
    auto oppositeSide = firstSide;
    oppositeSide.worldPosition[0] = -1.0e-3f;
    oppositeSide.rearLineReference = firstSideResult.stableLineDirection;
    const auto oppositeSideResult = project(oppositeSide);
    if (!firstSideResult.valid || !oppositeSideResult.valid ||
        !firstSideResult.rearFacing || !oppositeSideResult.rearFacing ||
        !sameUv(firstSideResult, oppositeSideResult) ||
        firstSideResult.stableLineDirection[0] < 0.999f ||
        oppositeSideResult.stableLineDirection[0] < 0.999f) {
        std::cerr << "Rear line changed origin across the antipodal seam\n";
        return 9;
    }

    auto positiveHorizon = perspectiveInput();
    positiveHorizon.worldPosition = { 1.0f, 0.0f, 1.0e-9f };
    auto negativeHorizon = positiveHorizon;
    negativeHorizon.worldPosition[2] = -1.0e-9f;
    negativeHorizon.rearLineReference = { 1.0f, 0.0f };
    negativeHorizon.rearLineReferenceValid = true;
    const auto positiveHorizonResult = project(positiveHorizon);
    const auto negativeHorizonResult = project(negativeHorizon);
    if (!positiveHorizonResult.valid || !negativeHorizonResult.valid ||
        positiveHorizonResult.rearFacing ||
        !negativeHorizonResult.rearFacing ||
        !close(positiveHorizonResult.publishedLocalUv[0], 8.5f) ||
        !close(negativeHorizonResult.publishedLocalUv[0], 2.0f) ||
        positiveHorizonResult.publishedLocalUv[0] <= 1.0f ||
        negativeHorizonResult.publishedLocalUv[0] <= 1.0f) {
        std::cerr << "Horizon crossing did not remain on one ray side\n";
        return 10;
    }

    auto exactRear = perspectiveInput();
    exactRear.worldPosition = { 0.0f, 0.0f, -2.0f };
    const auto exactRearResult = project(exactRear);
    if (!exactRearResult.valid || !exactRearResult.rearFacing ||
        !exactRearResult.lineReferenceValid ||
        !close(exactRearResult.publishedLocalUv[0], 2.0f) ||
        !close(exactRearResult.publishedLocalUv[1], 0.5f)) {
        std::cerr << "First-frame exact rear fallback was not deterministic\n";
        return 11;
    }

    auto coincident = perspectiveInput();
    if (project(coincident).valid) {
        std::cerr << "Zero-length world direction was accepted\n";
        return 12;
    }
    auto invalid = perspectiveInput();
    invalid.worldPosition[0] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (project(invalid).valid) {
        std::cerr << "Non-finite source was accepted\n";
        return 13;
    }
    return 0;
}
