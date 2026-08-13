#include "config/SunbeamsPolicy.h"

#include <cstdlib>

namespace
{
    void require(const bool condition)
    {
        if (!condition) {
            std::abort();
        }
    }

    void testDefaultIsEnabled()
    {
        const auto parsed = godrays::config::parseSunbeamsPolicy("");
        require(parsed.policy.has_value());
        require(parsed.policy->enabled);
    }

    void testTemplateRoundTrips()
    {
        const auto parsed = godrays::config::parseSunbeamsPolicy(
            godrays::config::sunbeamsPolicyTemplate());
        require(parsed.policy.has_value());
        require(parsed.policy->enabled);
    }

    void testBooleanFormsAndCaseAreAccepted()
    {
        const auto disabled = godrays::config::parseSunbeamsPolicy(
            "[display]\nbUseSunbeams=OFF\n");
        require(disabled.policy.has_value());
        require(!disabled.policy->enabled);

        const auto enabled = godrays::config::parseSunbeamsPolicy(
            "[DISPLAY]\nBUSESUNBEAMS=yes ; live gate\n");
        require(enabled.policy.has_value());
        require(enabled.policy->enabled);
    }

    void testInvalidManagedValuesAreRejectedTransactionally()
    {
        const auto invalid = godrays::config::parseSunbeamsPolicy(
            "[Display]\nbUseSunbeams=maybe\n");
        require(!invalid.policy.has_value());
        require(!invalid.diagnostic.empty());

        const auto duplicate = godrays::config::parseSunbeamsPolicy(
            "[Display]\nbUseSunbeams=1\nbUseSunbeams=0\n");
        require(!duplicate.policy.has_value());

        const auto unknown = godrays::config::parseSunbeamsPolicy(
            "[Display]\nbUseSunbeam=1\n");
        require(!unknown.policy.has_value());
    }

    void testUnrelatedSectionsAreIgnored()
    {
        const auto parsed = godrays::config::parseSunbeamsPolicy(
            "[Diagnostics]\nLogLevel=trace\n[Display]\nbUseSunbeams=1\n");
        require(parsed.policy.has_value());
        require(parsed.policy->enabled);
    }
}

int main()
{
    testDefaultIsEnabled();
    testTemplateRoundTrips();
    testBooleanFormsAndCaseAreAccepted();
    testInvalidManagedValuesAreRejectedTransactionally();
    testUnrelatedSectionsAreIgnored();
    return EXIT_SUCCESS;
}
