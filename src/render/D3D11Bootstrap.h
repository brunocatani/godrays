#pragma once

#include <cstdint>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace godrays::render
{
    struct D3D11BootstrapSnapshot
    {
        bool importInstalled{};
        bool importOwned{};
        bool importProtectionRestored{};
        bool deviceCaptured{};
        std::uint64_t deviceCreationCalls{};
        std::uint64_t successfulCaptures{};
        std::uint64_t additionalDevicesIgnored{};
        std::uint64_t failedDeviceCreations{};
        std::uintptr_t importCell{};
        std::uintptr_t expectedExport{};
        std::uintptr_t device{};
        std::uintptr_t immediateContext{};
        std::uintptr_t swapChain{};
        std::uint32_t featureLevel{};
        std::uint32_t renderWidth{};
        std::uint32_t renderHeight{};
        std::int32_t lastResult{};
    };

    [[nodiscard]] bool installEarlyD3D11Bootstrap() noexcept;
    [[nodiscard]] bool ownsD3D11CreationImport() noexcept;
    // Process-lifetime borrowed interfaces retained by the bootstrap's owned
    // COM references. Consumers must not Release them or cache them outside
    // this plugin's renderer lifetime.
    [[nodiscard]] ID3D11Device* capturedD3D11Device() noexcept;
    [[nodiscard]] ID3D11DeviceContext* capturedD3D11Context() noexcept;
    [[nodiscard]] D3D11BootstrapSnapshot d3d11BootstrapSnapshot() noexcept;
}
