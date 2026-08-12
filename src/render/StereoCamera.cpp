#include "PCH.h"

#include "render/StereoCamera.h"

#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#include <DirectXMath.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t runtimeRootPointerRva = 0x6235AC8;
        constexpr std::uintptr_t uploadIdentityRva = 0x1D939AF;
        constexpr std::uintptr_t firstOriginOffset = 0x2590;
        constexpr std::uintptr_t recordsPointerOffset = 0x25D0;
        constexpr std::uintptr_t recordStride = 0x210;
        constexpr std::uintptr_t primaryOffset = 0x50;
        constexpr std::uintptr_t compositeOffset = 0xD0;
        constexpr std::uintptr_t secondCompositeOffset =
            recordStride + compositeOffset;
        constexpr std::size_t recordsReadSize =
            secondCompositeOffset + sizeof(float) * 16;
        constexpr float maximumMagnitude = 1.0e8f;
        constexpr float minimumDeterminantMagnitude = 1.0e-12f;

        // Fallout4VR.exe 1.2.72.0, 0x141D939AF. This is the raw stereo
        // constant-upload chain: current/fallback roots, state +0x1EE0,
        // records +0x6F0. Later instructions in the same function derive the
        // second record by +0x210 and consume both composite +0xD0 matrices.
        constexpr std::array<std::uint8_t, 44> uploadIdentity{
            0x48, 0x8B, 0x05, 0x12, 0x21, 0x4A, 0x04,
            0x4C, 0x8B, 0x65, 0xB0,
            0x48, 0x8B, 0x0D, 0xFF, 0x20, 0x4A, 0x04,
            0x4C, 0x8D, 0xA8, 0xE0, 0x1E, 0x00, 0x00,
            0x48, 0x85, 0xC0,
            0x75, 0x07,
            0x4C, 0x8D, 0xA9, 0xE0, 0x1E, 0x00, 0x00,
            0x4D, 0x8B, 0xAD, 0xF0, 0x06, 0x00, 0x00
        };

        // Raw 0x141D93C65 passes first-record +0x50 to the engine's inverse
        // routine immediately before copying that inverse to shared constant
        // buffer +0x140 (CB12 registers 20..23). This matrix owns the active
        // DFLight shader's ordinary-depth reconstruction branch.
        constexpr std::uintptr_t primaryInverseIdentityRva = 0x1D93C65;
        constexpr std::array<std::uint8_t, 18> primaryInverseIdentity{
            0x4D, 0x8D, 0x45, 0x50,
            0x48, 0x8D, 0x8D, 0xC0, 0x02, 0x00, 0x00,
            0x33, 0xD2,
            0xE8, 0x49, 0xD9, 0x3F, 0xFE
        };

        struct RootFields
        {
            float firstOrigin[4]{};
            float secondOrigin[4]{};
            std::byte reserved[0x20]{};
            std::uintptr_t records{};
        };

        static_assert(
            offsetof(RootFields, secondOrigin) == 0x10);
        static_assert(
            offsetof(RootFields, records) ==
                recordsPointerOffset - firstOriginOffset);
        static_assert(sizeof(RootFields) == 0x48);
        static_assert(secondCompositeOffset == 0x2E0);
        static_assert(recordsReadSize == 0x320);

        std::mutex lifecycleMutex;
        std::atomic<bool> initialized{};
        std::uintptr_t moduleBase{};
        std::uintptr_t rootPointerAddress{};

        [[nodiscard]] bool plausiblePointer(
            std::uintptr_t address,
            std::size_t size) noexcept
        {
            constexpr std::uintptr_t minimumUserAddress = 0x10000;
            constexpr std::uintptr_t maximumUserAddress =
                0x00007FFFFFFFFFFF;
            return address >= minimumUserAddress &&
                address <= maximumUserAddress &&
                size != 0 &&
                address <= maximumUserAddress - (size - 1);
        }

        [[nodiscard]] bool readMemory(
            std::uintptr_t address,
            void* destination,
            std::size_t size) noexcept
        {
            if (!destination || !plausiblePointer(address, size)) {
                return false;
            }
            SIZE_T bytesRead{};
            return ReadProcessMemory(
                       GetCurrentProcess(),
                       reinterpret_cast<const void*>(address),
                       destination,
                       size,
                       &bytesRead) != FALSE &&
                bytesRead == size;
        }

        [[nodiscard]] bool finiteValues(
            const float* values,
            std::size_t count,
            bool requireNonzero = true) noexcept
        {
            if (!values) {
                return false;
            }
            bool nonzero{};
            for (std::size_t index = 0; index < count; ++index) {
                if (!std::isfinite(values[index]) ||
                    std::fabs(values[index]) > maximumMagnitude) {
                    return false;
                }
                nonzero = nonzero ||
                    std::fabs(values[index]) > 1.0e-7f;
            }
            return !requireNonzero || nonzero;
        }

        [[nodiscard]] bool invertComposite(
            const float* source,
            std::array<float, 16>& output,
            float& determinant) noexcept
        {
            DirectX::XMFLOAT4X4 stored{};
            std::memcpy(&stored, source, sizeof(stored));
            const auto matrix = DirectX::XMLoadFloat4x4(&stored);
            const auto determinantVector =
                DirectX::XMMatrixDeterminant(matrix);
            determinant = DirectX::XMVectorGetX(determinantVector);
            if (!std::isfinite(determinant) ||
                std::fabs(determinant) < minimumDeterminantMagnitude) {
                return false;
            }
            const auto inverse = DirectX::XMMatrixInverse(
                nullptr,
                matrix);
            DirectX::XMFLOAT4X4 inverseStored{};
            DirectX::XMStoreFloat4x4(&inverseStored, inverse);
            std::memcpy(
                output.data(),
                &inverseStored,
                sizeof(inverseStored));
            return finiteValues(output.data(), output.size());
        }
    }

    bool initializeStereoCameraReader() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (initialized.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            return false;
        }

        moduleBase = REL::Module::get().base();
        rootPointerAddress = moduleBase + runtimeRootPointerRva;
        if (!runtime::matchesProcessBytes(
                moduleBase + uploadIdentityRva,
                uploadIdentity) ||
            !runtime::matchesProcessBytes(
                moduleBase + primaryInverseIdentityRva,
                primaryInverseIdentity)) {
            logging::critical(
                "FO4VR stereo-camera upload/matrix identity gate failed; camera memory will not be read.");
            moduleBase = 0;
            rootPointerAddress = 0;
            return false;
        }

        initialized.store(true, std::memory_order_release);
        logging::info(
            "Initialized exact FO4VR stereo-camera reader: rootCell=0x{:X}, uploadIdentity=0x{:X}, primaryInverseIdentity=0x{:X}.",
            rootPointerAddress,
            moduleBase + uploadIdentityRva,
            moduleBase + primaryInverseIdentityRva);
        return true;
    }

    StereoCameraSnapshot captureStereoCameraSnapshot() noexcept
    {
        StereoCameraSnapshot result;
        if (!initialized.load(std::memory_order_acquire)) {
            return result;
        }

        std::uintptr_t root{};
        if (!readMemory(
                rootPointerAddress,
                &root,
                sizeof(root)) ||
            !plausiblePointer(root, firstOriginOffset + sizeof(RootFields))) {
            return result;
        }

        RootFields fields{};
        if (!readMemory(
                root + firstOriginOffset,
                &fields,
                sizeof(fields)) ||
            !finiteValues(fields.firstOrigin, 3, false) ||
            !finiteValues(fields.secondOrigin, 3, false) ||
            !plausiblePointer(fields.records, recordsReadSize)) {
            return result;
        }

        std::array<std::byte, recordsReadSize> records{};
        if (!readMemory(
                fields.records,
                records.data(),
                records.size())) {
            return result;
        }

        const auto* primary = reinterpret_cast<const float*>(
            records.data() + primaryOffset);
        const auto* firstComposite = reinterpret_cast<const float*>(
            records.data() + compositeOffset);
        const auto* secondComposite = reinterpret_cast<const float*>(
            records.data() + secondCompositeOffset);
        if (!finiteValues(primary, 16) ||
            !finiteValues(firstComposite, 16) ||
            !finiteValues(secondComposite, 16) ||
            !invertComposite(
                primary,
                result.inversePrimary,
                result.primaryDeterminant) ||
            !invertComposite(
                firstComposite,
                result.inverseComposite[0],
                result.determinant[0]) ||
            !invertComposite(
                secondComposite,
                result.inverseComposite[1],
                result.determinant[1])) {
            return {};
        }

        std::copy_n(
            fields.firstOrigin,
            4,
            result.origin[0].begin());
        std::copy_n(
            fields.secondOrigin,
            4,
            result.origin[1].begin());
        result.origin[0][3] = 0.0f;
        result.origin[1][3] = 0.0f;
        result.valid = true;
        return result;
    }
}
