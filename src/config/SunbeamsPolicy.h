#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace godrays::config
{
    struct SunbeamsPolicy final
    {
        bool enabled{ true };
        bool stereoDiagnosticOverlay{};

        [[nodiscard]] bool operator==(
            const SunbeamsPolicy&) const noexcept = default;
    };

    struct SunbeamsPolicyParseResult final
    {
        std::optional<SunbeamsPolicy> policy;
        std::string diagnostic;
    };

    [[nodiscard]] SunbeamsPolicyParseResult parseSunbeamsPolicy(
        std::string_view source) noexcept;

    [[nodiscard]] std::string_view sunbeamsPolicyTemplate() noexcept;
}
