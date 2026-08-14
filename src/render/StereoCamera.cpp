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
        constexpr std::uintptr_t matrix50Offset = 0x50;
        constexpr std::uintptr_t matrix90Offset = 0x90;
        constexpr std::uintptr_t matrixD0Offset = 0xD0;
        constexpr std::uintptr_t secondMatrixD0Offset =
            recordStride + matrixD0Offset;
        constexpr std::size_t recordsReadSize =
            secondMatrixD0Offset + sizeof(float) * 16;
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

        // Raw 0x141D93A7C..0x141D93A89 obtains +0x90 from both 0x210-byte
        // eye records before transposing and uploading the two matrices.
        constexpr std::uintptr_t matrix90ReadIdentityRva = 0x1D93A7C;
        constexpr std::array<std::uint8_t, 14> matrix90ReadIdentity{
            0x4D, 0x8D, 0xB5, 0x90, 0x00, 0x00, 0x00,
            0x4C, 0x8D, 0xBF, 0x90, 0x00, 0x00, 0x00
        };

        // Raw 0x141D93B75..0x141D93B86 obtains first-record +0xD0 and
        // immediately reads its first and third float4 rows. The same block
        // advances the already-derived second record by +0xD0.
        constexpr std::uintptr_t matrixD0ReadIdentityRva = 0x1D93B75;
        constexpr std::array<std::uint8_t, 17> matrixD0ReadIdentity{
            0x49, 0x8D, 0x9D, 0xD0, 0x00, 0x00, 0x00,
            0x0F, 0x28, 0x23,
            0x0F, 0x28, 0x53, 0x20,
            0x0F, 0x28, 0xDC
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
        static_assert(secondMatrixD0Offset == 0x2E0);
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

        [[nodiscard]] float matrixProductMaximumAbsoluteError(
            const std::array<float, 16>& left,
            const std::array<float, 16>& right,
            const std::array<float, 16>& expected) noexcept
        {
            DirectX::XMFLOAT4X4 leftStored{};
            DirectX::XMFLOAT4X4 rightStored{};
            DirectX::XMFLOAT4X4 productStored{};
            std::memcpy(&leftStored, left.data(), sizeof(leftStored));
            std::memcpy(&rightStored, right.data(), sizeof(rightStored));
            const auto product = DirectX::XMMatrixMultiply(
                DirectX::XMLoadFloat4x4(&leftStored),
                DirectX::XMLoadFloat4x4(&rightStored));
            DirectX::XMStoreFloat4x4(&productStored, product);

            const auto* const values =
                reinterpret_cast<const float*>(&productStored);
            float maximumError{};
            for (std::size_t index = 0; index < 16; ++index) {
                const auto error = std::fabs(values[index] - expected[index]);
                if (!std::isfinite(error)) {
                    return std::numeric_limits<float>::infinity();
                }
                maximumError = (std::max)(maximumError, error);
            }
            return maximumError;
        }

        [[nodiscard]] float matrixMaximumAbsoluteDifference(
            const std::array<float, 16>& first,
            const std::array<float, 16>& second) noexcept
        {
            float maximumDifference{};
            for (std::size_t index = 0; index < 16; ++index) {
                maximumDifference = (std::max)(
                    maximumDifference,
                    std::fabs(first[index] - second[index]));
            }
            return maximumDifference;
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
                primaryInverseIdentity) ||
            !runtime::matchesProcessBytes(
                moduleBase + matrix90ReadIdentityRva,
                matrix90ReadIdentity) ||
            !runtime::matchesProcessBytes(
                moduleBase + matrixD0ReadIdentityRva,
                matrixD0ReadIdentity)) {
            logging::critical(
                "FO4VR stereo-camera upload/matrix identity gate failed; camera memory will not be read.");
            moduleBase = 0;
            rootPointerAddress = 0;
            return false;
        }

        initialized.store(true, std::memory_order_release);
        logging::info(
            "Initialized exact FO4VR stereo-camera reader: rootCell=0x{:X}, uploadIdentity=0x{:X}, primaryInverseIdentity=0x{:X}, matrixReadIdentities=[+90=0x{:X},+D0=0x{:X}].",
            rootPointerAddress,
            moduleBase + uploadIdentityRva,
            moduleBase + primaryInverseIdentityRva,
            moduleBase + matrix90ReadIdentityRva,
            moduleBase + matrixD0ReadIdentityRva);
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

        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto eyeOffset = eye * recordStride;
            std::memcpy(
                result.recordMatrix50[eye].data(),
                records.data() + eyeOffset + matrix50Offset,
                sizeof(result.recordMatrix50[eye]));
            std::memcpy(
                result.recordMatrix90[eye].data(),
                records.data() + eyeOffset + matrix90Offset,
                sizeof(result.recordMatrix90[eye]));
            std::memcpy(
                result.recordMatrixD0[eye].data(),
                records.data() + eyeOffset + matrixD0Offset,
                sizeof(result.recordMatrixD0[eye]));
            if (!finiteValues(result.recordMatrix50[eye].data(), 16) ||
                !finiteValues(result.recordMatrix90[eye].data(), 16) ||
                !finiteValues(result.recordMatrixD0[eye].data(), 16)) {
                return {};
            }
            result.matrix50Times90Error[eye] =
                matrixProductMaximumAbsoluteError(
                    result.recordMatrix50[eye],
                    result.recordMatrix90[eye],
                    result.recordMatrixD0[eye]);
            result.matrix90Times50Error[eye] =
                matrixProductMaximumAbsoluteError(
                    result.recordMatrix90[eye],
                    result.recordMatrix50[eye],
                    result.recordMatrixD0[eye]);
        }
        result.matrix50EyeDifference = matrixMaximumAbsoluteDifference(
            result.recordMatrix50[0],
            result.recordMatrix50[1]);
        result.matrix90EyeDifference = matrixMaximumAbsoluteDifference(
            result.recordMatrix90[0],
            result.recordMatrix90[1]);
        result.matrixD0EyeDifference = matrixMaximumAbsoluteDifference(
            result.recordMatrixD0[0],
            result.recordMatrixD0[1]);

        if (!invertComposite(
                result.recordMatrix50[0].data(),
                result.inversePrimary,
                result.primaryDeterminant) ||
            !invertComposite(
                result.recordMatrixD0[0].data(),
                result.inverseComposite[0],
                result.determinant[0]) ||
            !invertComposite(
                result.recordMatrixD0[1].data(),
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

    bool captureSunbeamsProjectionEyes(
        std::array<SunbeamsProjectionEye, 2>& output) noexcept
    {
        output = {};
        if (!initialized.load(std::memory_order_acquire)) {
            return false;
        }

        std::uintptr_t root{};
        if (!readMemory(
                rootPointerAddress,
                &root,
                sizeof(root)) ||
            !plausiblePointer(root, firstOriginOffset + sizeof(RootFields))) {
            return false;
        }

        RootFields fields{};
        if (!readMemory(
                root + firstOriginOffset,
                &fields,
                sizeof(fields)) ||
            !finiteValues(fields.firstOrigin, 3, false) ||
            !finiteValues(fields.secondOrigin, 3, false) ||
            !plausiblePointer(fields.records, recordsReadSize)) {
            return false;
        }

        std::array<std::byte, recordsReadSize> records{};
        if (!readMemory(
                fields.records,
                records.data(),
                records.size())) {
            return false;
        }

        const std::array<const float*, 2> origins{
            fields.firstOrigin,
            fields.secondOrigin
        };
        for (std::size_t eye = 0; eye < output.size(); ++eye) {
            const auto eyeOffset = eye * recordStride;
            std::copy_n(origins[eye], 3, output[eye].origin.begin());
            std::memcpy(
                output[eye].view.data(),
                records.data() + eyeOffset + matrix50Offset,
                sizeof(output[eye].view));
            std::memcpy(
                output[eye].projection.data(),
                records.data() + eyeOffset + matrix90Offset,
                sizeof(output[eye].projection));
            if (!finiteValues(
                    output[eye].origin.data(),
                    output[eye].origin.size(),
                    false) ||
                !finiteValues(
                    output[eye].view.data(),
                    output[eye].view.size()) ||
                !finiteValues(
                    output[eye].projection.data(),
                    output[eye].projection.size())) {
                output = {};
                return false;
            }
        }
        return true;
    }
}
