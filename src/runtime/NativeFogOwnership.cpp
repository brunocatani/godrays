#include "PCH.h"

#include "runtime/NativeFogOwnership.h"

#include "support/Logger.h"

#pragma push_macro("MEM_RELEASE")
#undef MEM_RELEASE
#include <RE/Bethesda/Settings.h>
#pragma pop_macro("MEM_RELEASE")

namespace godrays::runtime
{
    namespace
    {
        constexpr std::string_view nativeFogSettingName{
            "bFogEnabled:Weather" };

        class NativeFogOwnership final
        {
        public:
            [[nodiscard]] static NativeFogOwnership& get() noexcept
            {
                static NativeFogOwnership value;
                return value;
            }

            [[nodiscard]] bool start(
                const bool customAtmosphereEnabled) noexcept
            {
                std::scoped_lock lock(mutex_);
                if (started_) {
                    apply(customAtmosphereEnabled);
                    return true;
                }

                auto* const setting = RE::GetINISetting(
                    nativeFogSettingName);
                if (!setting ||
                    setting->GetKey() != nativeFogSettingName ||
                    setting->GetType() !=
                        RE::Setting::SETTING_TYPE::kBinary) {
                    logging::critical(
                        "Native fog ownership rejected: '{}' is unavailable or is not a binary INI setting.",
                        nativeFogSettingName);
                    return false;
                }

                // INI setting objects are engine-owned process-lifetime
                // records. The pointer is retained only after its exact key
                // and value type pass validation.
                setting_ = setting;
                originalFogEnabled_ = setting_->GetBinary();
                started_ = true;
                apply(customAtmosphereEnabled);
                logging::info(
                    "Native fog ownership started: original={}, customAtmosphere={}, current={}.",
                    originalFogEnabled_,
                    customAtmosphereEnabled_,
                    setting_->GetBinary());
                return true;
            }

            void setEnabled(const bool enabled) noexcept
            {
                std::scoped_lock lock(mutex_);
                if (started_ && setting_) {
                    const auto expectedFogEnabled = enabled ?
                        false : originalFogEnabled_;
                    if (customAtmosphereEnabled_ == enabled &&
                        setting_->GetBinary() == expectedFogEnabled) {
                        return;
                    }
                    apply(enabled);
                    logging::info(
                        "Native fog ownership changed: customAtmosphere={}, nativeFog={}.",
                        customAtmosphereEnabled_,
                        setting_->GetBinary());
                }
            }

            void restore() noexcept
            {
                std::scoped_lock lock(mutex_);
                if (!started_ || !setting_) {
                    return;
                }
                setting_->SetBinary(originalFogEnabled_);
                started_ = false;
                customAtmosphereEnabled_ = false;
                ++applications_;
                logging::info(
                    "Native fog ownership restored: current={}.",
                    originalFogEnabled_);
                setting_ = nullptr;
            }

            [[nodiscard]] NativeFogOwnershipSnapshot snapshot() noexcept
            {
                std::scoped_lock lock(mutex_);
                return {
                    .started = started_,
                    .customAtmosphereEnabled = customAtmosphereEnabled_,
                    .originalFogEnabled = originalFogEnabled_,
                    .currentFogEnabled = setting_ ?
                        setting_->GetBinary() : originalFogEnabled_,
                    .applications = applications_,
                };
            }

            NativeFogOwnership(const NativeFogOwnership&) = delete;
            NativeFogOwnership& operator=(
                const NativeFogOwnership&) = delete;

        private:
            NativeFogOwnership() = default;

            void apply(const bool enabled) noexcept
            {
                customAtmosphereEnabled_ = enabled;
                setting_->SetBinary(
                    enabled ? false : originalFogEnabled_);
                ++applications_;
            }

            std::mutex mutex_;
            RE::Setting* setting_{};
            std::uint64_t applications_{};
            bool started_{};
            bool customAtmosphereEnabled_{};
            bool originalFogEnabled_{};
        };
    }

    bool startNativeFogOwnership(
        const bool customAtmosphereEnabled) noexcept
    {
        return NativeFogOwnership::get().start(
            customAtmosphereEnabled);
    }

    void setCustomAtmosphereEnabled(const bool enabled) noexcept
    {
        NativeFogOwnership::get().setEnabled(enabled);
    }

    void restoreNativeFogOwnership() noexcept
    {
        NativeFogOwnership::get().restore();
    }

    NativeFogOwnershipSnapshot nativeFogOwnershipSnapshot() noexcept
    {
        return NativeFogOwnership::get().snapshot();
    }
}
