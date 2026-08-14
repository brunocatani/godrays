#include "render/DFCompositeSceneModel.h"
#include "render/HdrPackedPixelModel.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
    using godrays::render::DFCompositeShaderContract;
    using godrays::render::DFCompositePassState;
    using godrays::render::DFCompositeShaderBinding;
    using godrays::render::advanceDFCompositePass;
    using godrays::render::classifyDFCompositeShader;
    using godrays::render::decodeR11G11B10Float;
    using godrays::render::kDFCompositeBoundaryContracts;
    using godrays::render::kDFCompositeEnvironmentContracts;
    using godrays::render::shouldCompleteDFCompositePass;

    [[nodiscard]] std::vector<std::uint8_t> bytecodeFor(
        const DFCompositeShaderContract& contract)
    {
        std::vector<std::uint8_t> bytes(contract.bytecodeSize);
        bytes[0] = 'D';
        bytes[1] = 'X';
        bytes[2] = 'B';
        bytes[3] = 'C';
        for (std::size_t index = 0; index < contract.checksum.size(); ++index) {
            bytes[4 + index] = contract.checksum[index];
        }
        return bytes;
    }

    void require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }
}

int main()
{
    try {
        require(
            kDFCompositeEnvironmentContracts.size() == 41,
            "environment identity count changed");
        require(
            kDFCompositeBoundaryContracts.size() == 38,
            "boundary identity count changed");

        for (std::size_t index = 0;
             index < kDFCompositeEnvironmentContracts.size();
             ++index) {
            const auto bytes = bytecodeFor(
                kDFCompositeEnvironmentContracts[index]);
            const auto binding = classifyDFCompositeShader(
                bytes.data(),
                bytes.size());
            require(binding.isDFComposite, "environment shader was rejected");
            require(
                binding.environmentContractPlusOne == index + 1,
                "environment identity index changed");
        }
        for (const auto& contract : kDFCompositeBoundaryContracts) {
            const auto bytes = bytecodeFor(contract);
            const auto binding = classifyDFCompositeShader(
                bytes.data(),
                bytes.size());
            require(binding.isDFComposite, "boundary shader was rejected");
            require(
                binding.environmentContractPlusOne == 0,
                "boundary shader qualified scene capture");
        }

        std::array<std::uint8_t, 20> invalid{};
        require(
            !classifyDFCompositeShader(invalid.data(), invalid.size())
                 .isDFComposite,
            "invalid DXBC header was accepted");
        auto altered = bytecodeFor(kDFCompositeEnvironmentContracts[0]);
        altered[4] ^= 0xFF;
        require(
            !classifyDFCompositeShader(altered.data(), altered.size())
                 .isDFComposite,
            "altered DXBC checksum was accepted");

        constexpr DFCompositeShaderBinding environment{ true, 20 };
        constexpr DFCompositeShaderBinding boundary{ true, 0 };
        constexpr DFCompositeShaderBinding outside{};
        constexpr auto environmentState = advanceDFCompositePass(
            DFCompositePassState{},
            environment);
        static_assert(environmentState.inDFComposite);
        static_assert(
            environmentState.lastEnvironmentContractPlusOne == 20);
        constexpr auto boundaryState = advanceDFCompositePass(
            environmentState,
            boundary);
        static_assert(boundaryState.inDFComposite);
        static_assert(
            boundaryState.lastEnvironmentContractPlusOne == 20);
        static_assert(!shouldCompleteDFCompositePass(
            environmentState,
            boundary));
        static_assert(shouldCompleteDFCompositePass(
            boundaryState,
            outside));
        static_assert(!advanceDFCompositePass(boundaryState, outside)
                           .inDFComposite);
        static_assert(!shouldCompleteDFCompositePass(
            advanceDFCompositePass(DFCompositePassState{}, boundary),
            outside));

        const auto zero = decodeR11G11B10Float(0);
        require(
            zero.red == 0.0F && zero.green == 0.0F && zero.blue == 0.0F,
            "packed HDR zero did not decode to black");
        constexpr std::uint32_t oneR = 15u << 6;
        constexpr std::uint32_t oneG = (15u << 6) << 11;
        constexpr std::uint32_t oneB = (15u << 5) << 22;
        const auto one = decodeR11G11B10Float(oneR | oneG | oneB);
        require(
            std::abs(one.red - 1.0F) < 0.000001F &&
                std::abs(one.green - 1.0F) < 0.000001F &&
                std::abs(one.blue - 1.0F) < 0.000001F,
            "packed HDR one did not decode exactly");
    } catch (const std::exception& error) {
        std::cerr << "DFCompositeSceneModelTests failed: " << error.what()
                  << '\n';
        return 1;
    }
    return 0;
}
