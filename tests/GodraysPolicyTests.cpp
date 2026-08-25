#include "config/GodraysPolicy.h"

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
        const auto parsed = godrays::config::parseGodraysPolicy("");
        require(parsed.policy.has_value());
        require(parsed.policy->enabled);
    }

    void testTemplateRoundTrips()
    {
        const auto parsed = godrays::config::parseGodraysPolicy(
            godrays::config::godraysPolicyTemplate());
        require(parsed.policy.has_value());
        require(parsed.policy->enabled);
    }

    void testBooleanFormsAndCaseAreAccepted()
    {
        const auto disabled = godrays::config::parseGodraysPolicy(
            "[godrays]\nbEnableGodrays=OFF\n");
        require(disabled.policy.has_value());
        require(!disabled.policy->enabled);

        const auto enabled = godrays::config::parseGodraysPolicy(
            "[GODRAYS]\nBENABLEGODRAYS=yes ; live gate\n");
        require(enabled.policy.has_value());
        require(enabled.policy->enabled);
    }

    void testInvalidManagedValuesAreRejectedTransactionally()
    {
        const auto invalid = godrays::config::parseGodraysPolicy(
            "[Godrays]\nbEnableGodrays=maybe\n");
        require(!invalid.policy.has_value());
        require(!invalid.diagnostic.empty());

        const auto duplicate = godrays::config::parseGodraysPolicy(
            "[Godrays]\nbEnableGodrays=1\nbEnableGodrays=0\n");
        require(!duplicate.policy.has_value());

        const auto unknown = godrays::config::parseGodraysPolicy(
            "[Godrays]\nbEnableGodray=1\n");
        require(!unknown.policy.has_value());

        const auto removedNativeKey = godrays::config::parseGodraysPolicy(
            "[Godrays]\nbUseSunbeams=1\n");
        require(!removedNativeKey.policy.has_value());
    }

    void testUnrelatedSectionsAreIgnored()
    {
        const auto parsed = godrays::config::parseGodraysPolicy(
            "[Unrelated]\nLogLevel=trace\n[Godrays]\nbEnableGodrays=1\n");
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
