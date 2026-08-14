#pragma once

#include <cstdint>

struct ID3D11DeviceContext;
struct ID3D11PixelShader;

namespace godrays::render
{
    enum class SunbeamsDrawMethod : std::uint32_t
    {
        drawIndexed,
        draw,
        drawIndexedInstanced,
        drawInstanced
    };

    struct SunbeamsDrawDiagnosticSnapshot
    {
        bool bindingObserved{};
        bool captureAttempted{};
        bool captured{};
        bool reportQueued{};
        bool reportCompleted{};
        std::uint64_t bindings{};
        std::uint64_t exactBindings{};
        std::uint64_t qualifyingDraws{};
        std::uint64_t reportQueueFailures{};
    };

    void observeSunbeamsPixelShaderTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept;
    void observeSunbeamsPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept;
    void observeSunbeamsDraw(
        ID3D11DeviceContext* context,
        SunbeamsDrawMethod method) noexcept;
    [[nodiscard]] SunbeamsDrawDiagnosticSnapshot
        sunbeamsDrawDiagnosticSnapshot() noexcept;
}
