#pragma once

#include <cstddef>
#include <cstdint>

struct ID3D11DeviceContext;
struct ID3D11PixelShader;

namespace godrays::render
{
    struct DFCompositeSceneProbeSnapshot
    {
        bool sourceAccepted{};
        bool completed{};
        bool terminal{};
        std::uint32_t registeredShaders{};
        std::uint32_t registeredEnvironmentShaders{};
        std::uint32_t registeredBoundaryShaders{};
        std::uint64_t environmentBindings{};
        std::uint64_t qualifyingDraws{};
        std::uint32_t acquisitionAttempts{};
        std::uint16_t contractPlusOne{};
        std::uint32_t checksumPrefix{};
        std::uint32_t drawMethod{};
        std::uint32_t colorViewFormat{};
        std::uint32_t colorWidth{};
        std::uint32_t colorHeight{};
        std::uint32_t colorTextureFormat{};
        std::uint32_t depthViewFormat{};
        std::uint32_t depthWidth{};
        std::uint32_t depthHeight{};
        std::uint32_t depthTextureFormat{};
        std::uint32_t outputViewFormat{};
        std::uint32_t outputWidth{};
        std::uint32_t outputHeight{};
        std::uint32_t outputTextureFormat{};
    };

    void observeDFCompositePixelShaderCreated(
        const void* bytecode,
        std::size_t bytecodeLength,
        ID3D11PixelShader* shader) noexcept;
    void observeDFCompositePixelShaderTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept;
    void observeDFCompositePixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept;
    void observeDFCompositeDrawCompletion(
        ID3D11DeviceContext* context,
        std::uint32_t drawMethod) noexcept;
    [[nodiscard]] DFCompositeSceneProbeSnapshot
        dfCompositeSceneProbeSnapshot() noexcept;
}
