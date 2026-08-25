#include "config/GodraysPolicy.h"

#include <cctype>
#include <cstddef>
#include <exception>
#include <string>
#include <utility>

namespace godrays::config
{
    namespace
    {
        [[nodiscard]] std::string_view trim(std::string_view value) noexcept
        {
            while (!value.empty() &&
                   std::isspace(static_cast<unsigned char>(value.front()))) {
                value.remove_prefix(1);
            }
            while (!value.empty() &&
                   std::isspace(static_cast<unsigned char>(value.back()))) {
                value.remove_suffix(1);
            }
            return value;
        }

        [[nodiscard]] std::string lower(std::string_view value)
        {
            std::string result;
            result.reserve(value.size());
            for (const auto character : value) {
                result.push_back(static_cast<char>(
                    std::tolower(static_cast<unsigned char>(character))));
            }
            return result;
        }

        [[nodiscard]] std::optional<bool> parseBoolean(
            std::string_view value)
        {
            const auto normalized = lower(trim(value));
            if (normalized == "1" || normalized == "true" ||
                normalized == "yes" || normalized == "on") {
                return true;
            }
            if (normalized == "0" || normalized == "false" ||
                normalized == "no" || normalized == "off") {
                return false;
            }
            return std::nullopt;
        }

        [[nodiscard]] GodraysPolicyParseResult reject(
            const std::size_t line,
            std::string diagnostic)
        {
            return {
                .diagnostic = "line " + std::to_string(line) + ": " +
                    std::move(diagnostic),
            };
        }
    }

    GodraysPolicyParseResult parseGodraysPolicy(
        const std::string_view source) noexcept
    {
        try {
            GodraysPolicy policy;
            std::string section;
            bool enabledAssigned{};
            std::size_t lineNumber{};
            std::size_t cursor{};

            while (cursor <= source.size()) {
                ++lineNumber;
                const auto end = source.find_first_of("\r\n", cursor);
                auto line = trim(source.substr(
                    cursor,
                    end == std::string_view::npos ?
                        source.size() - cursor : end - cursor));
                if (end == std::string_view::npos) {
                    cursor = source.size() + 1;
                } else {
                    cursor = end + 1;
                    if (source[end] == '\r' && cursor < source.size() &&
                        source[cursor] == '\n') {
                        ++cursor;
                    }
                }

                if (line.empty() || line.front() == ';' ||
                    line.front() == '#') {
                    continue;
                }
                if (line.front() == '[') {
                    if (line.back() != ']') {
                        return reject(lineNumber, "malformed section header");
                    }
                    section = lower(trim(line.substr(1, line.size() - 2)));
                    if (section.empty()) {
                        return reject(lineNumber, "empty section name");
                    }
                    continue;
                }

                const auto equals = line.find('=');
                if (equals == std::string_view::npos) {
                    return reject(lineNumber, "expected key=value");
                }
                const auto key = lower(trim(line.substr(0, equals)));
                auto value = trim(line.substr(equals + 1));
                const auto comment = value.find_first_of(";#");
                if (comment != std::string_view::npos) {
                    value = trim(value.substr(0, comment));
                }
                if (key.empty() || value.empty()) {
                    return reject(lineNumber, "empty key or value");
                }
                if (section != "godrays") {
                    continue;
                }
                const auto enabledKey = key == "benablegodrays";
                if (!enabledKey) {
                    return reject(
                        lineNumber,
                        "unknown managed key '" + section + "." + key + "'");
                }
                if (enabledAssigned) {
                    return reject(
                        lineNumber,
                        "duplicate managed key '" + section + "." + key + "'");
                }
                const auto parsed = parseBoolean(value);
                if (!parsed) {
                    return reject(
                        lineNumber,
                        "bEnableGodrays must be 0/1, true/false, yes/no, or on/off");
                }
                policy.enabled = *parsed;
                enabledAssigned = true;
            }

            return { .policy = policy };
        } catch (const std::exception& error) {
            return { .diagnostic = error.what() };
        } catch (...) {
            return { .diagnostic = "unknown parser failure" };
        }
    }

    std::string_view godraysPolicyTemplate() noexcept
    {
        return R"ini(# Enables or disables the complete custom FO4VR Godrays effect.
# 0 disables both the internal renderer and its native scheduling host.

[Godrays]
bEnableGodrays=1
)ini";
    }
}
