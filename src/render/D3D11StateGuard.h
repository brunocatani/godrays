#pragma once

#include <array>
#include <cstddef>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    class D3D11StateGuard final
    {
    public:
        explicit D3D11StateGuard(ID3D11DeviceContext* context) noexcept;
        ~D3D11StateGuard() noexcept;

        D3D11StateGuard(const D3D11StateGuard&) = delete;
        D3D11StateGuard& operator=(const D3D11StateGuard&) = delete;

    private:
        static constexpr std::size_t maximumClassInstances = 256;
        static constexpr UINT pixelResourceSlots = 4;
        static constexpr UINT pixelSamplerSlots = 2;
        // The diagnostic binds its private constants at b0 and the verified
        // native DFLight stereo/camera buffers at b8/b12. Preserve the entire
        // contiguous range so no engine constant-buffer binding leaks across
        // the submitted-atlas draw.
        static constexpr UINT pixelConstantBufferSlots = 13;
        static constexpr UINT computeResourceSlots = 1;
        static constexpr UINT computeSamplerSlots = 1;
        static constexpr UINT computeConstantBufferSlots = 6;
        static constexpr UINT computeUnorderedAccessSlots = 1;

        ID3D11DeviceContext* context_{};
        std::array<
            ID3D11RenderTargetView*,
            D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT>
            renderTargets_{};
        ID3D11DepthStencilView* depthStencil_{};

        Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout_;
        D3D11_PRIMITIVE_TOPOLOGY topology_ =
            D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;

        Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
        Microsoft::WRL::ComPtr<ID3D11GeometryShader> geometryShader_;
        Microsoft::WRL::ComPtr<ID3D11HullShader> hullShader_;
        Microsoft::WRL::ComPtr<ID3D11DomainShader> domainShader_;
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            vertexClasses_{};
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            pixelClasses_{};
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            geometryClasses_{};
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            hullClasses_{};
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            domainClasses_{};
        UINT vertexClassCount_{};
        UINT pixelClassCount_{};
        UINT geometryClassCount_{};
        UINT hullClassCount_{};
        UINT domainClassCount_{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> computeShader_;
        std::array<ID3D11ClassInstance*, maximumClassInstances>
            computeClasses_{};
        UINT computeClassCount_{};

        std::array<ID3D11ShaderResourceView*, pixelResourceSlots>
            pixelResources_{};
        std::array<ID3D11SamplerState*, pixelSamplerSlots>
            pixelSamplers_{};
        std::array<ID3D11Buffer*, pixelConstantBufferSlots>
            pixelConstantBuffers_{};
        std::array<ID3D11ShaderResourceView*, computeResourceSlots>
            computeResources_{};
        std::array<ID3D11SamplerState*, computeSamplerSlots>
            computeSamplers_{};
        std::array<ID3D11Buffer*, computeConstantBufferSlots>
            computeConstantBuffers_{};
        std::array<
            ID3D11UnorderedAccessView*,
            computeUnorderedAccessSlots>
            computeUnorderedAccessViews_{};

        Microsoft::WRL::ComPtr<ID3D11BlendState> blendState_;
        FLOAT blendFactor_[4]{};
        UINT sampleMask_ = 0xFFFFFFFFu;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthState_;
        UINT stencilReference_{};
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterState_;
        std::array<
            D3D11_VIEWPORT,
            D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE>
            viewports_{};
        UINT viewportCount_{};
        Microsoft::WRL::ComPtr<ID3D11Predicate> predicate_;
        BOOL predicateValue_ = FALSE;
    };
}
