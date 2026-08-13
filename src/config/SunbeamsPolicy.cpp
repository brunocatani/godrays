#include "config/SunbeamsPolicy.h"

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

        [[nodiscard]] SunbeamsPolicyParseResult reject(
            const std::size_t line,
            std::string diagnostic)
        {
            return {
                .diagnostic = "line " + std::to_string(line) + ": " +
                    std::move(diagnostic),
            };
        }
    }

    SunbeamsPolicyParseResult parseSunbeamsPolicy(
        const std::string_view source) noexcept
    {
        try {
            SunbeamsPolicy policy;
            std::string section;
            bool sunbeamsAssigned{};
            bool stereoOverlayAssigned{};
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
                if (section != "display" && section != "diagnostics") {
                    continue;
                }
                const auto sunbeamsKey = section == "display" &&
                    key == "busesunbeams";
                const auto stereoOverlayKey = section == "diagnostics" &&
                    key == "bshowstereodiagnosticoverlay";
                if (!sunbeamsKey && !stereoOverlayKey) {
                    return reject(
                        lineNumber,
                        "unknown managed key '" + section + "." + key + "'");
                }
                auto& assigned = sunbeamsKey ? sunbeamsAssigned :
                    stereoOverlayAssigned;
                if (assigned) {
                    return reject(
                        lineNumber,
                        "duplicate managed key '" + section + "." + key + "'");
                }
                const auto parsed = parseBoolean(value);
                if (!parsed) {
                    return reject(
                        lineNumber,
                        (sunbeamsKey ? "bUseSunbeams" :
                            "bShowStereoDiagnosticOverlay") +
                            std::string{
                                " must be 0/1, true/false, yes/no, or on/off" });
                }
                if (sunbeamsKey) {
                    policy.enabled = *parsed;
                } else {
                    policy.stereoDiagnosticOverlay = *parsed;
                }
                assigned = true;
            }

            return { .policy = policy };
        } catch (const std::exception& error) {
            return { .diagnostic = error.what() };
        } catch (...) {
            return { .diagnostic = "unknown parser failure" };
        }
    }

    std::string_view sunbeamsPolicyTemplate() noexcept
    {
        return R"ini(# FO4VR Godrays owns the Fallout4VR sunbeams availability gate.
# The setting enables the native path; GFSDK rendering and stereo correction
# remain separate responsibilities of this plugin.

[Display]
bUseSunbeams=1

[Diagnostics]
# Draws the red/green stereo classification over the submitted VR image.
# Keep disabled while evaluating native Godrays.
bShowStereoDiagnosticOverlay=0
)ini";
    }
}
