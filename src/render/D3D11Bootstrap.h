#pragma once

#include <cstdint>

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
    [[nodiscard]] D3D11BootstrapSnapshot d3d11BootstrapSnapshot() noexcept;
}
