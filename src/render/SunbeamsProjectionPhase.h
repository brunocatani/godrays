#pragma once

#include <cstdint>

namespace godrays::render
{
    enum class SunbeamsProjectionPhase : std::uint8_t
    {
        frontTracking,
        rearLocked
    };

    class SunbeamsProjectionPhaseLatch final
    {
    public:
        static constexpr std::uint8_t frontReleaseObservationCount = 3;

        [[nodiscard]] SunbeamsProjectionPhase observe(
            const bool sourceInFront) noexcept
        {
            if (!initialized_) {
                initialized_ = true;
                phase_ = sourceInFront ?
                    SunbeamsProjectionPhase::frontTracking :
                    SunbeamsProjectionPhase::rearLocked;
                frontReleaseObservations_ = 0;
                return phase_;
            }

            if (!sourceInFront) {
                phase_ = SunbeamsProjectionPhase::rearLocked;
                frontReleaseObservations_ = 0;
                return phase_;
            }

            if (phase_ == SunbeamsProjectionPhase::frontTracking) {
                frontReleaseObservations_ = 0;
                return phase_;
            }

            if (++frontReleaseObservations_ >=
                frontReleaseObservationCount) {
                phase_ = SunbeamsProjectionPhase::frontTracking;
                frontReleaseObservations_ = 0;
            }
            return phase_;
        }

        [[nodiscard]] bool rearLocked() const noexcept
        {
            return phase_ == SunbeamsProjectionPhase::rearLocked;
        }

    private:
        SunbeamsProjectionPhase phase_{
            SunbeamsProjectionPhase::frontTracking
        };
        std::uint8_t frontReleaseObservations_{};
        bool initialized_{};
    };
}
