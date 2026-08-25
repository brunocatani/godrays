#pragma once

#include <cstdint>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace godrays::render
{
    struct SunbeamsFroxelVolumeSnapshot final
    {
        bool preparationAttempted{};
        bool shadersReady{};
        bool deviceReady{};
        bool resourcesReady{};
        std::int32_t lastResult{};
        std::uint64_t dispatches{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t depth{};
        std::uint32_t format{};
    };

    class SunbeamsFroxelVolume final
    {
    public:
        static constexpr std::uint32_t widthPerEye = 320;
        static constexpr std::uint32_t width = widthPerEye * 2;
        static constexpr std::uint32_t height = 192;
        static constexpr std::uint32_t depth = 96;

        [[nodiscard]] bool prepareShaders() noexcept;
        [[nodiscard]] bool initializeDevice(
            ID3D11Device* device) noexcept;
        [[nodiscard]] bool initializeResources() noexcept;
        void releaseSizeDependentResources() noexcept;
        [[nodiscard]] bool dispatch(
            ID3D11DeviceContext* context,
            ID3D11ShaderResourceView* directionalShadow,
            ID3D11SamplerState* comparisonSampler,
            ID3D11Buffer* worldVolumeConstants,
            ID3D11Buffer* nativeDFLightConstants,
            ID3D11Buffer* nativeStereoConstants,
            ID3D11Buffer* nativeCameraConstants,
            ID3D11Buffer* samplingConstants) noexcept;

        [[nodiscard]] ID3D11PixelShader* applyShader() const noexcept;
        [[nodiscard]] ID3D11ShaderResourceView*
            integratedVolumeSource() const noexcept;
        [[nodiscard]] SunbeamsFroxelVolumeSnapshot snapshot() const noexcept;

    private:
        Microsoft::WRL::ComPtr<ID3DBlob> generateBytecode_;
        Microsoft::WRL::ComPtr<ID3DBlob> integrateBytecode_;
        Microsoft::WRL::ComPtr<ID3DBlob> applyBytecode_;
        Microsoft::WRL::ComPtr<ID3D11Device> device_;
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> generateShader_;
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> integrateShader_;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> applyShader_;
        Microsoft::WRL::ComPtr<ID3D11Texture3D> volumeTexture_;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> volumeSource_;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> volumeTarget_;
        DXGI_FORMAT volumeFormat_{ DXGI_FORMAT_UNKNOWN };
        bool preparationAttempted_{};
        bool shadersReady_{};
        bool resourcesReady_{};
        std::int32_t lastResult_{ E_PENDING };
        std::uint64_t dispatches_{};
    };
}
