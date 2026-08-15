#include "render/DirectionalShadowProjectionModel.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

namespace model =
    godrays::render::directional_shadow_projection_model;

namespace
{
    [[nodiscard]] bool near(const float left, const float right) noexcept
    {
        return std::abs(left - right) <= 0.00001F;
    }

    [[nodiscard]] bool nearBias(const float left, const float right) noexcept
    {
        return std::abs(left - right) <= 0.000000001F;
    }

    [[nodiscard]] float applyRow(
        const std::array<float, 4>& row,
        const std::array<float, 3>& position) noexcept
    {
        return row[0] * position[0] + row[1] * position[1] +
            row[2] * position[2] + row[3];
    }
}

int main()
{
    std::array<model::CascadeInput, model::cascadeCount> input{};
    for (std::size_t cascade = 0; cascade < input.size(); ++cascade) {
        auto& value = input[cascade];
        value.active = true;
        value.splitDistance = cascade == 0 ? 800.0F : 3000.0F;
        // Exact observed FO4VR field order: +0x70, +0x80, +0x90. The
        // projection builder consumes these as Z, Y, X respectively.
        value.builderBasis = {
            std::array<float, 3>{ 0.0F, 0.0F, -1.0F },
            std::array<float, 3>{ 0.0F, 1.0F, 0.0F },
            std::array<float, 3>{ 1.0F, 0.0F, 0.0F }
        };
        value.builderPosition = { 10.0F, 20.0F, 30.0F };
        value.nativeTextureProjection[0] = cascade == 0 ? 2.0F : 5.0F;
        value.nativeTextureProjection[5] = cascade == 0 ? 3.0F : 6.0F;
        value.nativeTextureProjection[10] = cascade == 0 ? 4.0F : 7.0F;
        value.nativeTextureProjection[12] = 0.1F;
        value.nativeTextureProjection[13] = 0.2F;
        value.nativeTextureProjection[14] = 0.3F;
    }

    const auto projection = model::buildAbsoluteWorldRows(input);
    if (!projection.valid ||
        !near(projection.receiverBias[0], 1.1F) ||
        !near(projection.receiverBias[1], 7.0F) ||
        !near(projection.absoluteWorldRows[0][0][0], 2.0F) ||
        !near(projection.absoluteWorldRows[0][0][3], -19.9F) ||
        !near(projection.absoluteWorldRows[0][1][1], 3.0F) ||
        !near(projection.absoluteWorldRows[0][1][3], -59.8F) ||
        !near(projection.absoluteWorldRows[0][2][2], -4.0F) ||
        !near(projection.absoluteWorldRows[0][2][3], 120.3F)) {
        std::cerr << "Absolute-world shadow rows were composed incorrectly\n";
        return 1;
    }
    for (std::size_t cascade = 0; cascade < input.size(); ++cascade) {
        for (std::size_t row = 0; row < model::projectionRowCount; ++row) {
            if (!near(
                    applyRow(
                        projection.absoluteWorldRows[cascade][row],
                        input[cascade].builderPosition),
                    input[cascade].nativeTextureProjection[12 + row])) {
                std::cerr <<
                    "Builder origin did not map to native shadow translation\n";
                return 1;
            }
        }
    }

    auto observed = input;
    for (auto& cascade : observed) {
        cascade.builderPosition = { -81116.0F, 87954.0F, 57792.0F };
        cascade.nativeTextureProjection = {};
        cascade.nativeTextureProjection[0] = 6.1035156e-05F;
        cascade.nativeTextureProjection[5] = -6.1035156e-05F;
        cascade.nativeTextureProjection[10] = -1.8822657e-05F;
        cascade.nativeTextureProjection[12] = 0.29626465F;
        cascade.nativeTextureProjection[13] = 0.7183838F;
        cascade.nativeTextureProjection[14] = 0.93917525F;
    }
    const auto observedProjection = model::buildAbsoluteWorldRows(observed);
    const std::array<float, 3> observedReceiver{
        -81177.836F,
        87931.69F,
        7790.254F
    };
    const auto observedU = applyRow(
        observedProjection.absoluteWorldRows[0][0],
        observedReceiver);
    const auto observedV = applyRow(
        observedProjection.absoluteWorldRows[0][1],
        observedReceiver);
    if (!observedProjection.valid ||
        !nearBias(
            observedProjection.receiverBias[0],
            0.275F * 1.8822657e-05F) ||
        !nearBias(
            observedProjection.receiverBias[1],
            1.8822657e-05F) ||
        !near(observedU, 0.29249048F) ||
        !near(observedV, 0.71974564F) ||
        observedU < 0.0F || observedU > 1.0F ||
        observedV < 0.0F || observedV > 1.0F) {
        std::cerr <<
            "Observed FO4VR receiver did not remain inside the shadow atlas\n";
        return 1;
    }

    auto invalid = input;
    invalid[1].splitDistance = invalid[0].splitDistance;
    if (model::buildAbsoluteWorldRows(invalid).valid) {
        std::cerr << "Unordered cascades were accepted\n";
        return 1;
    }
    invalid = input;
    invalid[0].active = false;
    if (model::buildAbsoluteWorldRows(invalid).valid) {
        std::cerr << "Inactive cascade was accepted\n";
        return 1;
    }
    invalid = input;
    invalid[0].nativeTextureProjection[10] = 0.0F;
    if (model::buildAbsoluteWorldRows(invalid).valid) {
        std::cerr << "Zero native depth scale was accepted\n";
        return 1;
    }
    invalid = input;
    invalid[0].builderPosition[1] =
        std::numeric_limits<float>::quiet_NaN();
    if (model::buildAbsoluteWorldRows(invalid).valid) {
        std::cerr << "Non-finite builder position was accepted\n";
        return 1;
    }
    return 0;
}
