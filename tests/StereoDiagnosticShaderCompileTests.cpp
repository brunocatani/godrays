#include "render/StereoDiagnosticShaders.h"

#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <iostream>

namespace
{
    [[nodiscard]] bool compile(
        const char* source,
        const char* name,
        const char* target)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const auto result = D3DCompile(
            source,
            std::strlen(source),
            name,
            nullptr,
            nullptr,
            "main",
            target,
            D3DCOMPILE_ENABLE_STRICTNESS |
                D3DCOMPILE_WARNINGS_ARE_ERRORS,
            0,
            bytecode.GetAddressOf(),
            errors.GetAddressOf());
        if (FAILED(result)) {
            std::cerr << name << " failed with HRESULT 0x" << std::hex
                      << static_cast<unsigned long>(result);
            if (errors) {
                std::cerr << ": "
                          << static_cast<const char*>(
                                 errors->GetBufferPointer());
            }
            std::cerr << '\n';
            return false;
        }
        return bytecode && bytecode->GetBufferSize() != 0;
    }
}

int main()
{
    const auto vertexCompiled = compile(
        godrays::render::stereo_diagnostic_shaders::vertex,
        "FO4VRGodraysStereoDiagnosticVS",
        "vs_5_0");
    const auto pixelCompiled = compile(
        godrays::render::stereo_diagnostic_shaders::pixel,
        "FO4VRGodraysStereoDiagnosticPS",
        "ps_5_0");
    return vertexCompiled && pixelCompiled ? 0 : 1;
}
