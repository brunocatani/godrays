#include "render/GfsdkDescriptors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace
{
    [[nodiscard]] std::array<float, 16> multiply(
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> result{};
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                for (std::size_t inner = 0; inner < 4; ++inner) {
                    result[row * 4 + column] +=
                        left[row * 4 + inner] *
                        right[inner * 4 + column];
                }
            }
        }
        return result;
    }

    [[nodiscard]] bool nearlyEqual(
        float left,
        float right) noexcept
    {
        return std::fabs(left - right) <=
            1.0e-5f + 1.0e-6f * (std::max)(
                std::fabs(left),
                std::fabs(right));
    }

    [[nodiscard]] godrays::render::StereoCameraSnapshot validCamera()
    {
        godrays::render::StereoCameraSnapshot camera{};
        camera.valid = true;
        const std::array<float, 16> view{
            0.0f, 1.0f, 0.0f, 0.0f,
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.0f, -1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        camera.recordMatrix50[0] = view;
        camera.recordMatrix50[1] = view;
        camera.recordMatrix90[0] = {
            2.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 3.0f, 0.0f, 0.0f,
            0.1f, -0.2f, 1.0f, 1.0f,
            0.0f, 0.0f, -0.5f, 0.0f
        };
        camera.recordMatrix90[1] = camera.recordMatrix90[0];
        camera.recordMatrix90[1][8] = -0.1f;
        camera.recordMatrixD0[0] = multiply(
            camera.recordMatrix50[0],
            camera.recordMatrix90[0]);
        camera.recordMatrixD0[1] = multiply(
            camera.recordMatrix50[1],
            camera.recordMatrix90[1]);
        camera.origin[0] = { 10.0f, 20.0f, 30.0f, 0.0f };
        camera.origin[1] = { -4.0f, 5.0f, 6.0f, 0.0f };
        return camera;
    }
}

int main()
{
    using namespace godrays::render;

    const auto camera = validCamera();
    const auto descriptors = assembleGfsdkViewerDescs(
        camera,
        100,
        50,
        200,
        50);
    if (!descriptors.valid ||
        descriptors.status != GfsdkViewerDescStatus::valid) {
        return 1;
    }
    for (std::size_t eye = 0; eye < descriptors.eyes.size(); ++eye) {
        const auto& viewer = descriptors.eyes[eye];
        if (viewer.projection != camera.recordMatrix90[eye] ||
            viewer.viewportWidth != 100 ||
            viewer.viewportHeight != 50 ||
            viewer.eyePosition[0] != camera.origin[eye][0] ||
            viewer.eyePosition[1] != camera.origin[eye][1] ||
            viewer.eyePosition[2] != camera.origin[eye][2]) {
            return 2;
        }

        std::array<float, 16> translation{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            -camera.origin[eye][0],
            -camera.origin[eye][1],
            -camera.origin[eye][2],
            1.0f
        };
        const auto expected = multiply(
            multiply(translation, camera.recordMatrix50[eye]),
            camera.recordMatrix90[eye]);
        for (std::size_t index = 0; index < expected.size(); ++index) {
            if (!nearlyEqual(viewer.viewProjection[index], expected[index])) {
                return 3;
            }
        }
    }

    auto invalidCamera = camera;
    invalidCamera.valid = false;
    if (assembleGfsdkViewerDescs(
            invalidCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::cameraInvalid) {
        return 4;
    }
    if (assembleGfsdkViewerDescs(
            camera,
            100,
            50,
            100,
            50).status != GfsdkViewerDescStatus::stereoTargetMismatch) {
        return 5;
    }

    auto mismatchedCamera = camera;
    mismatchedCamera.recordMatrixD0[0][0] += 1.0f;
    if (assembleGfsdkViewerDescs(
            mismatchedCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::compositionMismatch) {
        return 6;
    }

    auto nonfiniteCamera = camera;
    nonfiniteCamera.origin[1][1] =
        (std::numeric_limits<float>::infinity)();
    if (assembleGfsdkViewerDescs(
            nonfiniteCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::sourceValuesInvalid) {
        return 7;
    }

    GodraysDataSnapshot godraysData{};
    godraysData.valid = true;
    godraysData.medium = {
        10000.0f,
        20000.0f,
        30000.0f,
        40000.0f,
        50000.0f,
        60000.0f,
        70000.0f,
        80000.0f,
        90000.0f,
        -0.25f,
        0.25f
    };
    godraysData.intensity = 0.18f;
    const auto medium = assembleGfsdkMediumDesc(godraysData);
    if (!medium.valid ||
        medium.status != GfsdkMediumDescStatus::valid) {
        return 8;
    }
    const std::array<float, 3> expectedAir{ 1.0f, 2.0f, 3.0f };
    const std::array<float, 3> expectedForward{ 4.0f, 5.0f, 6.0f };
    const std::array<float, 3> expectedBack{ 7.0f, 8.0f, 9.0f };
    for (std::size_t component = 0; component < 3; ++component) {
        if (!nearlyEqual(
                medium.descriptor.airScatter[component],
                expectedAir[component]) ||
            !nearlyEqual(
                medium.descriptor.forwardScatter[component],
                expectedForward[component]) ||
            !nearlyEqual(
                medium.descriptor.backScatter[component],
                expectedBack[component]) ||
            medium.descriptor.sigmaAbsorption[component] != 0.0f) {
            return 9;
        }
    }
    if (medium.descriptor.forwardPhase != -0.25f ||
        medium.descriptor.backPhase != 0.25f ||
        medium.beginDistanceScale != 1.0f ||
        medium.sourceIntensity != godraysData.intensity) {
        return 10;
    }

    auto invalidGodraysData = godraysData;
    invalidGodraysData.valid = false;
    if (assembleGfsdkMediumDesc(invalidGodraysData).status !=
        GfsdkMediumDescStatus::godraysDataInvalid) {
        return 11;
    }

    auto nonfiniteGodraysData = godraysData;
    nonfiniteGodraysData.medium[4] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (assembleGfsdkMediumDesc(nonfiniteGodraysData).status !=
        GfsdkMediumDescStatus::sourceValuesInvalid) {
        return 12;
    }

    auto nonfiniteIntensity = godraysData;
    nonfiniteIntensity.intensity =
        (std::numeric_limits<float>::infinity)();
    if (assembleGfsdkMediumDesc(nonfiniteIntensity).status !=
        GfsdkMediumDescStatus::sourceValuesInvalid) {
        return 13;
    }
    return 0;
}
