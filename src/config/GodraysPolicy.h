#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace godrays::config
{
    struct GodraysPolicy final
    {
        bool enabled{ true };

        [[nodiscard]] bool operator==(
            const GodraysPolicy&) const noexcept = default;
    };

    struct GodraysPolicyParseResult final
    {
        std::optional<GodraysPolicy> policy;
        std::string diagnostic;
    };

    [[nodiscard]] GodraysPolicyParseResult parseGodraysPolicy(
        std::string_view source) noexcept;

    [[nodiscard]] std::string_view godraysPolicyTemplate() noexcept;
}
