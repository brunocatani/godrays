#include "PCH.h"

#include "runtime/SunbeamsAvailabilityGate.h"

#include "config/GodraysPolicy.h"
#include "support/Logger.h"

#include <ShlObj.h>

#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <thread>

namespace godrays::runtime
{
    namespace
    {
        constexpr std::uintptr_t iniSettingVtableRva = 0x02C81230;
        constexpr std::uintptr_t sunbeamsSettingRecordRva = 0x037C76E8;
        constexpr std::uintptr_t sunbeamsSettingNameRva = 0x02D7A3C0;
        constexpr std::uintptr_t sunbeamsAvailabilityRva = 0x0689AC94;
        constexpr std::uintptr_t sunbeamsConsumerRva = 0x0288D156;
        constexpr std::size_t maximumConfigSize = 1024 * 1024;
        constexpr auto configChangeDebounce = std::chrono::milliseconds(100);
        constexpr DWORD configChangeWaitMilliseconds = 250;
        constexpr char sunbeamsSettingName[] = "bUseSunbeams:Display";

        class ChangeNotification final
        {
        public:
            explicit ChangeNotification(const HANDLE handle) noexcept :
                handle_(handle)
            {}

            ~ChangeNotification()
            {
                if (valid()) {
                    (void)FindCloseChangeNotification(handle_);
                }
            }

            ChangeNotification(ChangeNotification&& other) noexcept :
                handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE))
            {}

            ChangeNotification& operator=(ChangeNotification&&) = delete;
            ChangeNotification(const ChangeNotification&) = delete;
            ChangeNotification& operator=(const ChangeNotification&) = delete;

            [[nodiscard]] bool valid() const noexcept
            {
                return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
            }

            [[nodiscard]] HANDLE get() const noexcept
            {
                return handle_;
            }

        private:
            HANDLE handle_{ INVALID_HANDLE_VALUE };
        };

        [[nodiscard]] bool readableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) == 0 ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto begin = reinterpret_cast<std::uintptr_t>(address);
            const auto regionBegin =
                reinterpret_cast<std::uintptr_t>(information.BaseAddress);
            const auto regionEnd = regionBegin + information.RegionSize;
            return begin >= regionBegin && begin <= regionEnd &&
                size <= regionEnd - begin;
        }

        [[nodiscard]] bool writableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!readableRange(address, size)) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            (void)VirtualQuery(address, &information, sizeof(information));
            constexpr DWORD writableMask = PAGE_READWRITE | PAGE_WRITECOPY |
                PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            return (information.Protect & writableMask) != 0;
        }

        void writeBoolean(std::uint8_t* destination, const bool value) noexcept
        {
            (void)InterlockedExchange8(
                reinterpret_cast<volatile char*>(destination),
                value ? 1 : 0);
        }

        class SunbeamsAvailabilityGate final
        {
        public:
            [[nodiscard]] static SunbeamsAvailabilityGate& get() noexcept
            {
                static SunbeamsAvailabilityGate value;
                return value;
            }

            [[nodiscard]] bool startHotReload(
                const GodraysPolicyConsumer consumer) noexcept
            {
                std::scoped_lock lock(mutex_);
                if (hotReloadStarted_) {
                    return hotReloadRunning_.load(
                        std::memory_order_acquire);
                }
                if (!started_ || !contractValid_ || configPath_.empty() ||
                    !consumer) {
                    return false;
                }

                ChangeNotification notification{
                    FindFirstChangeNotificationW(
                        configPath_.parent_path().c_str(),
                        FALSE,
                        FILE_NOTIFY_CHANGE_FILE_NAME |
                            FILE_NOTIFY_CHANGE_SIZE |
                            FILE_NOTIFY_CHANGE_LAST_WRITE) };
                if (!notification.valid()) {
                    logging::critical(
                        "Could not create FO4VRGodrays.ini change notification: error={}.",
                        GetLastError());
                    return false;
                }

                policyConsumer_ = consumer;
                policyConsumer_(activePolicy_.enabled);
                try {
                    hotReloadRunning_.store(
                        true,
                        std::memory_order_release);
                    hotReloadThread_ = std::jthread(
                        [this,
                         notification = std::move(notification)](
                            const std::stop_token stopToken) mutable noexcept {
                            monitorConfigChanges(
                                stopToken,
                                std::move(notification));
                        });
                } catch (const std::exception& error) {
                    hotReloadRunning_.store(
                        false,
                        std::memory_order_release);
                    policyConsumer_ = nullptr;
                    logging::critical(
                        "Could not start FO4VRGodrays.ini hot reload: {}.",
                        error.what());
                    return false;
                } catch (...) {
                    hotReloadRunning_.store(
                        false,
                        std::memory_order_release);
                    policyConsumer_ = nullptr;
                    logging::critical(
                        "Could not start FO4VRGodrays.ini hot reload: unknown thread creation failure.");
                    return false;
                }

                hotReloadStarted_ = true;
                logging::info(
                    "FO4VRGodrays.ini hot reload started: config='{}', debounceMs={}.",
                    configPath_.string(),
                    configChangeDebounce.count());
                return true;
            }

            [[nodiscard]] bool start() noexcept
            {
                std::scoped_lock lock(mutex_);
                if (started_) {
                    return contractValid_;
                }

                moduleBase_ = reinterpret_cast<std::uintptr_t>(
                    GetModuleHandleW(nullptr));
                if (!validateContract()) {
                    return false;
                }

                configPath_ = resolveConfigPath();
                if (!configPath_.empty()) {
                    ensureConfigExists();
                    (void)reloadIfChanged(true);
                } else {
                    logging::warn(
                        "Godrays host gate could not resolve FO4VRGodrays.ini; built-in bEnableGodrays=1 remains active.");
                }
                applyPolicy();
                started_ = true;
                logging::info(
                    "Godrays host gate started: requested={}, settingRecord=true, availability={}, config='{}'.",
                    activePolicy_.enabled,
                    activePolicy_.enabled,
                    configPath_.empty() ? "<unresolved>" :
                        configPath_.string());
                return true;
            }

            void refresh() noexcept
            {
                std::scoped_lock lock(mutex_);
                if (!started_ || !contractValid_) {
                    return;
                }
                if (!configPath_.empty()) {
                    (void)reloadIfChanged(false);
                }
                applyPolicy();
            }

            void restore() noexcept
            {
                std::scoped_lock lock(mutex_);
                if (!started_ || !contractValid_) {
                    return;
                }
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + sunbeamsSettingRecordRva + 8),
                    originalSettingValue_);
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + sunbeamsAvailabilityRva),
                    originalAvailabilityValue_);
                started_ = false;
                logging::info(
                    "Restored sunbeams availability gate after loader rollback: settingRecord={}, availability={}.",
                    originalSettingValue_,
                    originalAvailabilityValue_);
            }

            [[nodiscard]] SunbeamsAvailabilitySnapshot snapshot() noexcept
            {
                std::scoped_lock lock(mutex_);
                SunbeamsAvailabilitySnapshot result{
                    .started = started_,
                    .contractValid = contractValid_,
                    .configResolved = !configPath_.empty(),
                    .godraysRequested = activePolicy_.enabled,
                    .applications = applications_,
                    .acceptedReloads = acceptedReloads_,
                    .rejectedReloads = rejectedReloads_,
                    .hotReloadEvents = hotReloadEvents_,
                    .hotReloadStarted = hotReloadStarted_,
                    .hotReloadRunning = hotReloadRunning_.load(
                        std::memory_order_acquire),
                };
                if (!contractValid_) {
                    return result;
                }
                const auto* setting = reinterpret_cast<const std::uint8_t*>(
                    moduleBase_ + sunbeamsSettingRecordRva + 8);
                const auto* availability =
                    reinterpret_cast<const std::uint8_t*>(
                        moduleBase_ + sunbeamsAvailabilityRva);
                result.settingValue = *setting != 0;
                result.availabilityValue = *availability != 0;
                return result;
            }

            SunbeamsAvailabilityGate(
                const SunbeamsAvailabilityGate&) = delete;
            SunbeamsAvailabilityGate& operator=(
                const SunbeamsAvailabilityGate&) = delete;

        private:
            SunbeamsAvailabilityGate() = default;

            void monitorConfigChanges(
                const std::stop_token stopToken,
                ChangeNotification notification) noexcept
            {
                while (!stopToken.stop_requested()) {
                    const auto waitResult = WaitForSingleObject(
                        notification.get(),
                        configChangeWaitMilliseconds);
                    if (waitResult == WAIT_TIMEOUT) {
                        continue;
                    }
                    if (waitResult != WAIT_OBJECT_0) {
                        logging::critical(
                            "FO4VRGodrays.ini hot reload stopped after change-notification wait failure: result={}, error={}.",
                            waitResult,
                            GetLastError());
                        break;
                    }
                    if (!FindNextChangeNotification(notification.get())) {
                        logging::critical(
                            "FO4VRGodrays.ini hot reload stopped because the directory notification could not be rearmed: error={}.",
                            GetLastError());
                        break;
                    }

                    std::this_thread::sleep_for(configChangeDebounce);
                    if (!stopToken.stop_requested()) {
                        applyHotReloadFromDisk();
                    }
                }
                hotReloadRunning_.store(false, std::memory_order_release);
            }

            void applyHotReloadFromDisk() noexcept
            {
                GodraysPolicyConsumer consumer{};
                bool enabled{};
                {
                    std::scoped_lock lock(mutex_);
                    if (!started_ || !contractValid_ ||
                        configPath_.empty() ||
                        !reloadIfChanged(false)) {
                        return;
                    }
                    applyPolicy();
                    enabled = activePolicy_.enabled;
                    consumer = policyConsumer_;
                    ++hotReloadEvents_;
                }

                if (consumer) {
                    consumer(enabled);
                }
                logging::info(
                    "Applied FO4VRGodrays.ini hot reload: bEnableGodrays={}.",
                    enabled);
            }

            [[nodiscard]] bool validateContract() noexcept
            {
                if (!moduleBase_) {
                    logging::critical(
                        "Sunbeams gate rejected: Fallout4VR module base is unavailable.");
                    return false;
                }

                const auto* record = reinterpret_cast<const std::uint8_t*>(
                    moduleBase_ + sunbeamsSettingRecordRva);
                if (!readableRange(record, 0x18) ||
                    !writableRange(record + 8, 1)) {
                    logging::critical(
                        "Sunbeams gate rejected: bUseSunbeams setting record is inaccessible.");
                    return false;
                }

                std::uintptr_t vtable{};
                std::uintptr_t namePointer{};
                std::memcpy(&vtable, record, sizeof(vtable));
                std::memcpy(
                    &namePointer,
                    record + 0x10,
                    sizeof(namePointer));
                if (vtable != moduleBase_ + iniSettingVtableRva ||
                    namePointer != moduleBase_ + sunbeamsSettingNameRva ||
                    !readableRange(
                        reinterpret_cast<const void*>(namePointer),
                        sizeof(sunbeamsSettingName)) ||
                    std::memcmp(
                        reinterpret_cast<const char*>(namePointer),
                        sunbeamsSettingName,
                        sizeof(sunbeamsSettingName)) != 0 ||
                    record[8] > 1) {
                    logging::critical(
                        "Sunbeams gate rejected: bUseSunbeams setting identity does not match Fallout4VR 1.2.72.0.");
                    return false;
                }

                const auto* consumer = reinterpret_cast<const std::uint8_t*>(
                    moduleBase_ + sunbeamsConsumerRva);
                constexpr std::array<std::uint8_t, 2> compareRip{ 0x80, 0x3D };
                if (!readableRange(consumer, 7) ||
                    std::memcmp(
                        consumer,
                        compareRip.data(),
                        compareRip.size()) != 0) {
                    logging::critical(
                        "Sunbeams gate rejected: availability consumer signature does not match Fallout4VR 1.2.72.0.");
                    return false;
                }
                std::int32_t displacement{};
                std::memcpy(
                    &displacement,
                    consumer + 2,
                    sizeof(displacement));
                const auto consumerTarget = moduleBase_ +
                    sunbeamsConsumerRva + 7 + displacement;
                auto* const availability = reinterpret_cast<std::uint8_t*>(
                    moduleBase_ + sunbeamsAvailabilityRva);
                if (consumerTarget != reinterpret_cast<std::uintptr_t>(
                        availability) ||
                    !writableRange(availability, 1) || *availability > 1) {
                    logging::critical(
                        "Sunbeams gate rejected: availability target failed identity or writable-state validation.");
                    return false;
                }

                originalSettingValue_ = record[8] != 0;
                originalAvailabilityValue_ = *availability != 0;

                contractValid_ = true;
                logging::info(
                    "Sunbeams gate memory contract passed: setting record, name, vtable, consumer, and availability target are verified.");
                return true;
            }

            [[nodiscard]] std::filesystem::path resolveConfigPath() noexcept
            {
                try {
                    PWSTR documentsPath{};
                    if (FAILED(SHGetKnownFolderPath(
                            FOLDERID_Documents,
                            KF_FLAG_DEFAULT,
                            nullptr,
                            &documentsPath)) ||
                        !documentsPath) {
                        return {};
                    }
                    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)>
                        documents{ documentsPath, &CoTaskMemFree };
                    return std::filesystem::path(documents.get()) /
                        L"My Games" / L"Fallout4VR" / L"Mods_Config" /
                        L"FO4VRGodrays" / L"FO4VRGodrays.ini";
                } catch (...) {
                    return {};
                }
            }

            void ensureConfigExists() noexcept
            {
                try {
                    std::error_code existsError;
                    if (std::filesystem::exists(configPath_, existsError)) {
                        return;
                    }
                    std::filesystem::create_directories(
                        configPath_.parent_path());
                    std::ofstream output(
                        configPath_,
                        std::ios::binary | std::ios::out | std::ios::trunc);
                    if (!output) {
                        logging::warn(
                            "Could not create '{}'; built-in bEnableGodrays=1 remains active.",
                            configPath_.string());
                        return;
                    }
                    output << config::godraysPolicyTemplate();
                    output.flush();
                    if (!output) {
                        logging::warn(
                            "Could not finish writing '{}'; built-in bEnableGodrays=1 remains active.",
                            configPath_.string());
                        return;
                    }
                    logging::info(
                        "Created FO4VR Godrays configuration '{}'.",
                        configPath_.string());
                } catch (const std::exception& error) {
                    logging::warn(
                        "Could not create FO4VRGodrays.ini: {}; built-in bEnableGodrays=1 remains active.",
                        error.what());
                } catch (...) {
                    logging::warn(
                        "Could not create FO4VRGodrays.ini; built-in bEnableGodrays=1 remains active.");
                }
            }

            [[nodiscard]] bool reloadIfChanged(const bool force) noexcept
            {
                try {
                    std::error_code timeError;
                    const auto writeTime = std::filesystem::last_write_time(
                        configPath_,
                        timeError);
                    if (timeError) {
                        publishRejection(
                            "could not inspect FO4VRGodrays.ini: " +
                            timeError.message());
                        return false;
                    }
                    if (!force && acceptedWriteTime_ &&
                        *acceptedWriteTime_ == writeTime) {
                        return false;
                    }

                    std::error_code sizeError;
                    const auto sizeBefore = std::filesystem::file_size(
                        configPath_,
                        sizeError);
                    if (sizeError || sizeBefore > maximumConfigSize) {
                        publishRejection(
                            sizeError ?
                                "could not size FO4VRGodrays.ini: " +
                                    sizeError.message() :
                                "FO4VRGodrays.ini exceeds the 1 MiB safety limit");
                        return false;
                    }
                    std::ifstream input(configPath_, std::ios::binary);
                    if (!input) {
                        publishRejection("could not open FO4VRGodrays.ini");
                        return false;
                    }
                    std::string source{
                        std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>{} };
                    if (!input.eof() && input.fail()) {
                        publishRejection("could not read FO4VRGodrays.ini");
                        return false;
                    }

                    std::error_code stableTimeError;
                    std::error_code stableSizeError;
                    const auto stableWriteTime =
                        std::filesystem::last_write_time(
                            configPath_,
                            stableTimeError);
                    const auto stableSize = std::filesystem::file_size(
                        configPath_,
                        stableSizeError);
                    if (stableTimeError || stableSizeError ||
                        stableWriteTime != writeTime ||
                        stableSize != sizeBefore || source.size() != sizeBefore) {
                        publishRejection(
                            "FO4VRGodrays.ini changed while it was being read; retrying on the next change notification or game lifecycle event");
                        return false;
                    }

                    const auto parsed = config::parseGodraysPolicy(source);
                    if (!parsed.policy) {
                        publishRejection(parsed.diagnostic);
                        return false;
                    }
                    const auto changed = *parsed.policy != activePolicy_;
                    activePolicy_ = *parsed.policy;
                    acceptedWriteTime_ = writeTime;
                    lastRejection_.clear();
                    ++acceptedReloads_;
                    if (force || changed) {
                        logging::info(
                            "Accepted FO4VRGodrays.ini policy: bEnableGodrays={}.",
                            activePolicy_.enabled);
                    }
                    return changed;
                } catch (const std::exception& error) {
                    publishRejection(error.what());
                } catch (...) {
                    publishRejection("unknown FO4VRGodrays.ini reload failure");
                }
                return false;
            }

            void publishRejection(const std::string& diagnostic) noexcept
            {
                if (diagnostic == lastRejection_) {
                    return;
                }
                lastRejection_ = diagnostic;
                ++rejectedReloads_;
                logging::warn(
                    "Rejected FO4VRGodrays.ini reload: {}; the last valid Godrays policy remains active.",
                    diagnostic);
            }

            void applyPolicy() noexcept
            {
                if (!contractValid_) {
                    return;
                }
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + sunbeamsSettingRecordRva + 8),
                    true);
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + sunbeamsAvailabilityRva),
                    activePolicy_.enabled);
                ++applications_;
            }

            std::mutex mutex_;
            std::uintptr_t moduleBase_{};
            std::filesystem::path configPath_;
            config::GodraysPolicy activePolicy_{};
            std::optional<std::filesystem::file_time_type>
                acceptedWriteTime_;
            std::string lastRejection_;
            std::uint64_t applications_{};
            std::uint64_t acceptedReloads_{};
            std::uint64_t rejectedReloads_{};
            std::uint64_t hotReloadEvents_{};
            GodraysPolicyConsumer policyConsumer_{};
            std::atomic_bool hotReloadRunning_{};
            bool hotReloadStarted_{};
            bool started_{};
            bool contractValid_{};
            bool originalSettingValue_{};
            bool originalAvailabilityValue_{};
            // Destroyed first so shutdown requests stop and joins before any
            // state used by the watcher is destroyed.
            std::jthread hotReloadThread_;
        };
    }

    bool startSunbeamsAvailabilityGate() noexcept
    {
        return SunbeamsAvailabilityGate::get().start();
    }

    bool startSunbeamsAvailabilityHotReload(
        const GodraysPolicyConsumer consumer) noexcept
    {
        return SunbeamsAvailabilityGate::get().startHotReload(consumer);
    }

    void restoreSunbeamsAvailabilityGate() noexcept
    {
        SunbeamsAvailabilityGate::get().restore();
    }

    void refreshSunbeamsAvailabilityGate() noexcept
    {
        SunbeamsAvailabilityGate::get().refresh();
    }

    SunbeamsAvailabilitySnapshot
        sunbeamsAvailabilitySnapshot() noexcept
    {
        return SunbeamsAvailabilityGate::get().snapshot();
    }
}
