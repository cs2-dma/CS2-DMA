#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <source_location>
#include "app/Localization/localization.h"
#include "app/Localization/localization_catalog.h"
#include "../../../src/app/Config/config.cpp"

namespace fixture {
    std::filesystem::path root;
    std::mutex remoteMutex;
    std::map<std::string, webradar::remote::Settings> remote;
    std::map<std::string, int> remoteFailures;
    std::string lastRemoteWriter;
}
std::filesystem::path app::paths::GetConfigDirectory() { return fixture::root / "profiles"; }
std::filesystem::path app::paths::GetLegacyProfilesDirectory() { return fixture::root / "legacy"; }
std::filesystem::path app::paths::GetSettingsDirectory() { return fixture::root / "settings"; }
webradar::remote::Settings webradar::remote::CaptureSettingsFromGlobals(bool includePassword) {
    Settings value;
    value.host = g::webRadarRemoteHost;
    if (includePassword) value.password = g::webRadarRemotePassword;
    return value;
}
bool webradar::remote::SaveProtectedSettings(std::string_view name, const Settings& settings,
    std::string_view protectedPassword) {
    if (!settings.password.empty()) return false;
    auto password = app::platform::UnprotectUserSecret(protectedPassword);
    if (!password) return false;
    std::lock_guard<std::mutex> lock(fixture::remoteMutex);
    auto failure = fixture::remoteFailures.find(std::string(name));
    if (failure != fixture::remoteFailures.end() && failure->second > 0) {
        --failure->second;
        return false;
    }
    fixture::remote[std::string(name)] = settings;
    fixture::remote[std::string(name)].password = std::move(*password);
    fixture::lastRemoteWriter = name;
    return true;
}
bool webradar::remote::LoadSettings(std::string_view name) {
    std::lock_guard<std::mutex> lock(fixture::remoteMutex);
    g::webRadarRemoteHost = fixture::remote[std::string(name)].host;
    return true;
}

int wmain(int argc, wchar_t** argv) {
    using app::platform::file_detail::WritePhase;
    if (argc == 4 && std::wstring_view(argv[1]) == L"--transaction-fixture") {
        const auto mode = std::wstring_view(argv[3]);
        std::error_code ec;
        const auto checkpoint = [mode](WritePhase phase) -> std::error_code {
            if ((mode == L"before" && phase == WritePhase::Replace) ||
                (mode == L"after" && phase == WritePhase::Committed))
                std::_Exit(19);
            return {};
        };
        for (int i = 0; i < (mode == L"writer" ? 16 : 1); ++i) {
            if (!app::platform::file_detail::WriteFileAtomically(argv[2], R"({"writer":"child"})", ec, checkpoint))
                return 3;
        }
        return mode == L"writer" ? 0 : 4;
    }
    fixture::root = std::filesystem::temp_directory_path() /
        ("kevq-config-regression-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    if (!std::filesystem::create_directories(fixture::root))
        return 2;
    int failures = 0;
    const auto check = [&](bool value, std::source_location location = std::source_location::current()) {
        if (!value) {
            std::cerr << "Config check failed at line " << location.line() << '\n';
            ++failures;
        }
    };
    using app::config_parse::ParseIntString;
    using app::config_parse::ParseFloatString;
    check(ParseIntString(" 42 ", -99) == 42);
    check(ParseIntString("+5", -99) == 5);
    check(ParseIntString("-2147483648", -99) == (std::numeric_limits<int>::min)());
    check(ParseIntString("2147483647", -99) == (std::numeric_limits<int>::max)());
    for (const auto* invalid : {"42junk", "+-5", "++5", "", "+", "2147483648", "1,5"})
        check(ParseIntString(invalid, -99) == -99);
    check(ParseFloatString(" +1.25 ", -99) == 1.25f);
    for (const auto* invalid : {"1.25junk", "+-5", "++5", "", "+", "nan", "inf", "1,5", "1e9999"})
        check(ParseFloatString(invalid, -99) == -99);
    for (const auto* invalid : {"CON", "con", "PRN", "NUL", "AUX", "COM1", "COM9", "LPT1", "lpt9", "", "a.b", "a/b"})
        check(!app::profile_name::IsUsableProfileName(invalid));
    check(!app::profile_name::IsUsableProfileName(std::string(65, 'a')));
    check(app::profile_name::IsUsableProfileName("Profile_01-test"));
    using app::localization::HasCompatibleFormatArguments;
    for (const auto& pair : {std::pair{"{}", "{"}, {"{0}", "{1}"}, {"{}", "{} {0}"},
            {"{:f}", "{:d}"}, {"%d", "%s"}, {"%d", "%n"}, {"%d", "%1$d"}, {"x", "x}"}})
        check(!HasCompatibleFormatArguments(pair.first, pair.second));
    check(HasCompatibleFormatArguments("{0} {1:.1f}", "{1:.1f} {0}"));
    check(HasCompatibleFormatArguments("{{{0}}}", "{{{0}}}"));
    check(HasCompatibleFormatArguments("%*.*f %%", "%*.*f %%"));
    check(HasCompatibleFormatArguments("%%d", "%%d"));
    app::localization::Catalog catalog;
    using app::localization::CatalogState;
    using app::localization::ResolveCatalogState;
    check(ResolveCatalogState(true, false) == CatalogState::Ready);
    check(ResolveCatalogState(false, true) == CatalogState::Fallback);
    check(ResolveCatalogState(false, false) == CatalogState::Failed);
    check(std::string_view(app::localization::FindTranslation(nullptr, nullptr, "Source text")) == "Source text");
    {
        std::ifstream contracts("tools/tests/fixtures/localization_contracts.json");
        const auto entries = nlohmann::json::parse(contracts);
        for (const auto& entry : entries)
            check(HasCompatibleFormatArguments(entry[0].get<std::string>(), entry[1].get<std::string>()) == entry[2].get<bool>());
    }
    {
        std::ifstream catalogs("tools/tests/fixtures/localization_catalogs.json");
        const auto entries = nlohmann::json::parse(catalogs);
        for (const auto& entry : entries) {
            const bool actual = app::localization::ParseCatalogJson(entry[1].get<std::string>(), &catalog);
            if (actual != entry[2].get<bool>()) {
                std::cerr << "Catalog fixture: " << entry[0] << '\n';
                check(false);
            }
        }
    }
    check(!app::localization::ParseCatalogJson(R"({"translations":{"x":"x","\u0078":"y"}})", &catalog));
    check(!app::localization::ParseCatalogJson(R"({"translations":{"x":"hi\u0000there"}})", &catalog));
    for (const auto* language : {"en", "zh-CN"}) {
        std::ifstream input(std::filesystem::path("src/assets/locales") / (std::string(language) + ".json"));
        const std::string contents(std::istreambuf_iterator<char>{input}, {});
        check(app::localization::ParseCatalogJson(contents, &catalog));
    }
    {
        app::platform::UniqueWinHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        const HANDLE handle = event.Get();
        event.Reset(handle);
        check(SetEvent(event.Get()) != FALSE);
        app::platform::UniqueWinHandle moved(std::move(event));
        check(!event && WaitForSingleObject(moved.Get(), 0) == WAIT_OBJECT_0);
        moved.Reset(moved.Get());
        check(ResetEvent(moved.Get()) != FALSE);
    }
    const auto statePath = app::user_state::GetPath();
    using app::user_state::ReadStatus;
    check(app::user_state::ReadRoot().status == ReadStatus::Missing);
    check(app::user_state::SaveLanguageCode("zh-CN"));
    check(app::user_state::ReadRoot().status == ReadStatus::Valid);
    app::user_state::RadarCalibrationRecord calibration;
    calibration.rotationDeg = 12.0f;
    check(app::user_state::SaveRadarCalibration("map", calibration));
    std::string languageCode;
    check(app::user_state::LoadLanguageCode(&languageCode) && languageCode == "zh-CN");
    check(app::user_state::SaveActiveProfile("Stable"));
    {
        app::platform::UniqueWinHandle held(CreateFileW(statePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        check(static_cast<bool>(held));
        check(app::user_state::SaveActiveProfile("Stable"));
        check(app::user_state::SaveLanguageCode("zh-CN"));
        check(!app::user_state::SaveActiveProfile("Other"));
    }
    config::Load();
    check(config::GetActiveProfile() == "KevqDefault");
    {
        std::ofstream corrupt(statePath, std::ios::binary | std::ios::trunc);
        corrupt << "{broken";
    }
    check(!app::user_state::SaveActiveProfile("Next"));
    {
        std::ifstream preserved(statePath, std::ios::binary);
        check(std::string(std::istreambuf_iterator<char>{preserved}, {}) == "{broken");
    }
    std::error_code fileError;
    for (const auto& fixtureState : {std::pair{std::string("[]"), ReadStatus::Corrupt},
             {std::string(R"({"schemaVersion":999})"), ReadStatus::UnsupportedVersion},
             {std::string(1024u * 1024u + 1u, ' '), ReadStatus::TooLarge}}) {
        check(app::platform::WriteFileAtomically(statePath, fixtureState.first, fileError));
        check(app::user_state::ReadRoot().status == fixtureState.second);
        check(!app::user_state::SaveActiveProfile("Next"));
        std::string preserved;
        check(app::platform::ReadFileBounded(statePath, fixtureState.first.size(), preserved, fileError) &&
            preserved == fixtureState.first);
    }
    check(app::platform::WriteFileAtomically(statePath, R"({"language":"en"})", fileError));
    {
        app::platform::UniqueWinHandle locked(CreateFileW(statePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        check(static_cast<bool>(locked));
        check(!app::user_state::WriteRoot(nlohmann::ordered_json::object()));
        check(std::filesystem::exists(statePath));
    }
    const auto missing = fixture::root / "missing.json";
    check(app::platform::DeleteFileIfExists(missing, fileError));
    check(!app::platform::DeleteFileIfExists(fixture::root, fileError));
    check(!app::platform::WriteFileAtomically("relative.json", "{}", fileError));
    const auto unicodePath = fixture::root / L"данные_测试" / L"settings.json";
    check(app::platform::WriteFileAtomically(unicodePath, "{}", fileError));
    std::string unicodeContents;
    check(app::platform::ReadFileBounded(unicodePath, 1024, unicodeContents, fileError) && unicodeContents == "{}");
    {
        auto longPath = std::filesystem::path(L"\\\\?\\" + fixture::root.wstring());
        while (longPath.native().size() < 285) longPath /= L"путь с пробелами-1234567890";
        longPath /= L"settings.json";
        check(app::platform::WriteFileAtomically(longPath, "{}", fileError));
        check(app::platform::ReadFileBounded(longPath, 1024, unicodeContents, fileError) && unicodeContents == "{}");
        check(!app::platform::WriteFileAtomically(unicodePath / "not-a-directory" / "file.json", "{}", fileError));
    }
    {
        const auto path = fixture::root / "atomic.json";
        const std::string oldDocument = R"({"writer":"original"})";
        const std::string newDocument = "{\"writer\":\"" + std::string(70000, 't') + "\"}";
        check(app::platform::WriteFileAtomically(path, oldDocument, fileError));
        for (const auto failedPhase : { WritePhase::Create, WritePhase::WriteChunk, WritePhase::Flush,
                WritePhase::Close, WritePhase::Replace }) {
            int writeRequests = 0;
            const auto checkpoint = [&](WritePhase phase) -> std::error_code {
                if (phase == WritePhase::WriteChunk) ++writeRequests;
                if (phase != failedPhase || (phase == WritePhase::WriteChunk && writeRequests == 1)) return {};
                return std::make_error_code(phase == WritePhase::WriteChunk ? std::errc::no_space_on_device : std::errc::io_error);
            };
            check(!app::platform::file_detail::WriteFileAtomically(path, newDocument, fileError, checkpoint) && !!fileError);
            check(app::platform::ReadFileBounded(path, 1024, unicodeContents, fileError) && unicodeContents == oldDocument);
        }
        const auto launch = [&](std::wstring_view mode) {
            wchar_t module[32768] = {};
            if (!GetModuleFileNameW(nullptr, module, static_cast<DWORD>(std::size(module))))
                return app::platform::UniqueWinHandle{};
            std::wstring command = L"\"" + std::wstring(module) + L"\" --transaction-fixture \"" + path.wstring() + L"\" " + std::wstring(mode);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION info{};
            if (!CreateProcessW(module, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                    nullptr, nullptr, &startup, &info)) return app::platform::UniqueWinHandle{};
            app::platform::UniqueWinHandle thread(info.hThread);
            return app::platform::UniqueWinHandle(info.hProcess);
        };
        const auto expectExit = [&](const app::platform::UniqueWinHandle& child, DWORD expected) {
            if (!child) return false;
            if (WaitForSingleObject(child.Get(), 3000) != WAIT_OBJECT_0) {
                TerminateProcess(child.Get(), 99);
                WaitForSingleObject(child.Get(), 1000);
                return false;
            }
            DWORD status = 0;
            return GetExitCodeProcess(child.Get(), &status) && status == expected;
        };
        check(expectExit(launch(L"before"), 19));
        check(app::platform::ReadFileBounded(path, 1024, unicodeContents, fileError) && unicodeContents == oldDocument);
        check(expectExit(launch(L"after"), 19));
        check(app::platform::ReadFileBounded(path, 1024, unicodeContents, fileError) && unicodeContents == R"({"writer":"child"})");
        const auto child = launch(L"writer");
        for (int i = 0; i < 16; ++i) {
            check(app::platform::WriteFileAtomically(path, oldDocument, fileError));
            check(app::platform::ReadFileBounded(path, 1024, unicodeContents, fileError) &&
                (unicodeContents == oldDocument || unicodeContents == R"({"writer":"child"})"));
        }
        check(expectExit(child, 0));
    }
    {
        std::lock_guard lock(fixture::remoteMutex);
        fixture::remoteFailures["retry-A"] = 1;
    }
    g::espHealth = true;
    g::SetWebRadarRemotePassword("local-test-secret-marker");
    auto retryJob = CaptureProfileSave("retry-A");
    check(retryJob.remote.password.empty() && retryJob.protectedPassword.has_value() &&
        retryJob.protectedPassword->find("local-test-secret-marker") == std::string::npos &&
        retryJob.root.dump().find("local-test-secret-marker") == std::string::npos);
    QueueProfileSave(std::move(retryJob));
    g::SetWebRadarRemotePassword("");
    g::espHealth = false;
    {
        std::unique_lock lock(s_asyncSaveMutex);
        const bool observedFailure = s_asyncSaveCv.wait_for(lock, std::chrono::seconds(3), [] {
            return s_failedSaves.contains("retry-a");
        });
        check(observedFailure);
        if (observedFailure) {
            const auto& failed = s_failedSaves.at("retry-a");
            check(failed.remote.password.empty() && failed.protectedPassword.has_value());
            check(failed.protectedPassword->find("local-test-secret-marker") == std::string::npos);
        }
    }
    QueueProfileSave(CaptureProfileSave("retry-B"));
    {
        std::unique_lock lock(s_asyncSaveMutex);
        check(s_asyncSaveCv.wait_for(lock, std::chrono::seconds(5), [] {
            return s_failedSaves.empty() && s_pendingSaves.empty() && !s_asyncSaveActive;
        }));
    }
    {
        std::ifstream saved(fixture::root / "profiles/retry-A.json");
        check(nlohmann::json::parse(saved)["ESP"]["Health"].get<bool>());
    }
    {
        std::lock_guard lock(fixture::remoteMutex);
        check(fixture::lastRemoteWriter == "retry-B" && !fixture::remote.contains("retry-A"));
    }
    g::SetWebRadarRemotePassword("local-test-secret-marker");
    check(config::SaveNamed("protected-secret"));
    {
        std::lock_guard lock(fixture::remoteMutex);
        check(fixture::remote["protected-secret"].password == "local-test-secret-marker");
    }
    g::SetWebRadarRemotePassword("");
    g::espHealth = false; g::webRadarRemoteHost = "profile-B";
    check(config::SaveNamed("B"));
    g::espHealth = true; g::webRadarRemoteHost = "profile-A";
    check(config::SaveNamed("A"));
    if (argc == 2 && std::wstring_view(argv[1]) == L"--profile-audit") {
        std::array<int64_t, 200> durations{};
        for (int i = -10; i < static_cast<int>(durations.size()); ++i) {
            const auto start = std::chrono::steady_clock::now();
            check(config::LoadNamed("A"));
            if (i >= 0)
                durations[i] = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - start).count();
        }
        std::sort(durations.begin(), durations.end());
        std::cout << "Profile load n=" << durations.size() << " p50_us=" << durations[99]
            << " p95_us=" << durations[189] << " p99_us=" << durations[197]
            << " max_us=" << durations.back() << '\n';
    }
    for (int repeat = 0; repeat < 40; ++repeat) {
        check(config::LoadNamed("A"));
        config::SaveAsync();
        check(config::LoadNamed("B"));
        check(config::FlushAsyncSaves());
        std::ifstream file(fixture::root / "profiles/A.json");
        const auto saved = nlohmann::json::parse(file);
        check(saved["ESP"]["Health"].get<bool>());
        check(fixture::remote["A"].host == "profile-A");
        check(config::GetActiveProfile() == "B" && !g::espHealth);
    }
    check(config::LoadNamed("A"));
    const auto immutableA = CaptureProfileSave("A");
    check(config::LoadNamed("B"));
    check(SaveProfileContents(immutableA));
    check(config::LoadNamed("A") && g::espHealth);
    const auto older = CaptureProfileSave("A");
    g::espHealth = false;
    const auto newer = CaptureProfileSave("A");
    check(SaveProfileContents(newer));
    check(SaveProfileContents(older));
    std::ifstream file(fixture::root / "profiles/A.json");
    check(!nlohmann::json::parse(file)["ESP"]["Health"].get<bool>());
    file.close();
    ApplyConfig(GetDefaultConfig());
    check(g::uiSettings.menuMotion);

    g::uiSettings.menuMotion = false;
    const auto menuProfile = CaptureProfileSave("appearance");
    ApplyConfig(GetDefaultConfig());
    check(g::uiSettings.menuMotion);
    ApplyLoadedConfig(menuProfile.root);
    check(!g::uiSettings.menuMotion);
    ApplyConfig(GetDefaultConfig());
    check(g::inputDeviceMakcuBaud == 0);
    g::inputDeviceMakcuBaud = 921600;
    const auto serialProfile = CaptureProfileSave("serial");
    ApplyConfig(GetDefaultConfig());
    ApplyLoadedConfig(serialProfile.root);
    check(g::inputDeviceMakcuBaud == 921600);
    for (int invalid : {-1, 1, 40000000}) {
        g::inputDeviceMakcuBaud = invalid;
        ValidateLoadedValues();
        check(g::inputDeviceMakcuBaud == 0);
    }
    ApplyLoadedConfig(nlohmann::json{{"Target", {{"AimSmoothing",9.0},{"TriggerAimSmoothing",6.0},
        {"WeaponProfiles",nlohmann::json::array({{{"AimSmoothing",7.0}}})}}}});
    check(g::targetWeaponProfiles[0].aimSmoothing == 7.0f);
    check(g::targetWeaponProfiles[1].aimSmoothing == 9.0f);
    check(g::targetWeaponProfiles[0].triggerSmoothing == 6.0f);
    const auto migrated = CaptureProfileSave("migration");
    g::displaySettings.mapping.gameWidth = 1280;
    g::displaySettings.mapping.gameHeight = 960;
    g::displaySettings.mapping.autoAspect = true;
    g::displaySettings.mapping.scaling = 2;
    g::displaySettings.mapping.x = 0.1f;
    g::displaySettings.mapping.width = 0.8f;
    g::radarSettings.hud.manual = true;
    g::radarSettings.hud.shape = 1;
    g::radarSettings.hud.x = 14;
    g::radarSettings.hud.width = 380;
    const auto displayProfile = CaptureProfileSave("display");
    ApplyConfig(GetDefaultConfig());
    check(g::displaySettings.mapping.gameWidth == 1920 && g::displaySettings.mapping.gameHeight == 1080);
    ApplyLoadedConfig(displayProfile.root);
    check(g::displaySettings.mapping.gameWidth == 1280 && g::displaySettings.mapping.gameHeight == 960);
    check(g::displaySettings.mapping.autoAspect && g::displaySettings.mapping.scaling == 2);
    check(g::displaySettings.mapping.x == 0.1f && g::displaySettings.mapping.width == 0.8f);
    check(g::radarSettings.hud.manual && g::radarSettings.hud.shape == 1);
    check(g::radarSettings.hud.x == 14 && g::radarSettings.hud.width == 380);
    const auto mappingSnapshot = CaptureCurrentConfig();
    g::espWorldSmokeTimerColor[0] = 0.25f;
    g::espWorldSmokeTimerColor[3] = 0.75f;
    g::espWorldInfernoTimerColor[1] = 0.125f;
    const auto timerProfile = CaptureProfileSave("timer-colors");
    ApplyConfig(GetDefaultConfig());
    check(g::espWorldSmokeTimerColor[3] == 1.0f);
    ApplyLoadedConfig(timerProfile.root);
    check(g::espWorldSmokeTimerColor[0] == 0.25f && g::espWorldSmokeTimerColor[3] == 0.75f);
    check(g::espWorldInfernoTimerColor[1] == 0.125f);
    const auto timerSnapshot = CaptureCurrentConfig();
    ApplyConfig(GetDefaultConfig());
    ApplyConfig(timerSnapshot);
    check(g::espWorldSmokeTimerColor[0] == 0.25f && g::espWorldInfernoTimerColor[1] == 0.125f);
    g::displaySettings.mapping = {}; g::radarSettings.hud = {};
    ApplyConfig(mappingSnapshot);
    check(g::displaySettings.mapping.gameWidth == 1280 && g::radarSettings.hud.shape == 1);
    check(!migrated.root["Target"].contains("AimSmoothing"));
    check(!migrated.root["Target"].contains("TriggerAimSmoothing"));
    check(!migrated.root["Target"]["WeaponProfiles"][0].contains("AimRecoilVariation"));
    g::targetSettings.fovUnit = 1; g::targetSettings.fovDegrees = 7.5f;
    auto& modern = g::targetWeaponProfiles[1];
    modern.aimTrajectoryControl = false; modern.aimRespectInput = false;
    modern.aimMaxAcceleration = 650; modern.aimMaxJerk = 32000; modern.fovDegrees = 3.5f;
    const auto modernSnapshot = CaptureCurrentConfig();
    ApplyConfig(GetDefaultConfig());
    ApplyConfig(modernSnapshot);
    check(g::targetSettings.fovUnit == 1 && g::targetSettings.fovDegrees == 7.5f);
    check(!modern.aimTrajectoryControl && !modern.aimRespectInput && modern.aimMaxAcceleration == 650);
    check(modern.aimMaxJerk == 32000 && modern.fovDegrees == 3.5f);
    modern.aimMaxAcceleration = NAN; modern.aimMaxJerk = -1; modern.fovDegrees = 90;
    g::targetSettings.fovUnit = 9; g::targetSettings.fovDegrees = NAN;
    ValidateLoadedValues();
    check(g::targetSettings.fovUnit == 0 && std::isfinite(g::targetSettings.fovDegrees));
    check(std::isfinite(modern.aimMaxAcceleration) && modern.aimMaxJerk >= 1000 && modern.fovDegrees <= 30);
    const auto guardedPath = fixture::root / "profiles/guarded.json";
    const auto writeGuarded = [&](const nlohmann::json& document) {
        std::ofstream output(guardedPath, std::ios::binary | std::ios::trunc);
        output << document.dump();
    };
    const auto readGuarded = [&]() {
        std::ifstream input(guardedPath, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    for (const auto& version : {nlohmann::json(2), nlohmann::json(-1),
            nlohmann::json("1"), nlohmann::json(1.5), nlohmann::json(nullptr),
            nlohmann::json(18446744073709551615ull)}) {
        writeGuarded({{"configVersion",version},{"ESP",{{"Health",false}}}});
        const auto original = readGuarded();
        g::espHealth = true;
        check(!LoadJsonConfig(guardedPath.string()) && g::espHealth);
        check(!WriteJsonConfig(guardedPath.string(),timerProfile.root));
        check(original == readGuarded());
    }
    writeGuarded({{"configVersion",1},{"ESP",false}});
    check(!LoadJsonConfig(guardedPath.string()));
    writeGuarded({{"configVersion",1},{"customExtension",{{"keep",42}}}});
    check(WriteJsonConfig(guardedPath.string(),timerProfile.root));
    check(nlohmann::json::parse(readGuarded())["customExtension"]["keep"] == 42);
    check(std::filesystem::exists(guardedPath.string()+".bak"));
    {
        std::ofstream oversized(guardedPath, std::ios::binary | std::ios::trunc);
        oversized << std::string(static_cast<size_t>(kMaxConfigBytes)+1,' ');
    }
    check(!LoadJsonConfig(guardedPath.string()));
    std::filesystem::create_directories(fixture::root/"legacy");
    const auto lastGood = config::GetActiveProfile();
    {
        std::ofstream stale(fixture::root/"legacy/guarded.ini");
        stale << "[UI]\nMenuToggleKey=77\n";
        std::ofstream oversized(fixture::root/"legacy/oversized.ini");
        oversized << "[UI]\nMenuToggleKey=77\n" << std::string(kMaxConfigBytes, ' ');
    }
    check(!config::LoadNamed("guarded") && config::GetActiveProfile() == lastGood);
    check(std::filesystem::exists(fixture::root/"legacy/guarded.ini"));
    check(!config::LoadNamed("oversized") && config::GetActiveProfile() == lastGood);
    check(!std::filesystem::exists(fixture::root/"profiles/oversized.json"));
    check(std::filesystem::exists(fixture::root/"legacy/oversized.ini"));
    {
        std::ofstream legacy(fixture::root/"legacy/recover.ini");
        legacy << "[ESP]\nHealth=1\n";
    }
    check(MigrateLegacyProfileToJson("recover"));
    check(std::filesystem::exists(fixture::root/"legacy/recover.ini.bak"));
    check(!std::filesystem::exists(fixture::root/"legacy/recover.ini"));
    {
        std::ofstream legacy(fixture::root/"legacy/Found.INI");
        legacy << "[UI]\nMenuToggleKey=77\n";
        std::ofstream unrelated(fixture::root / L"profiles/测试.json");
        unrelated << "{}";
        std::filesystem::create_directory(fixture::root/"profiles/folder.json");
    }
    const auto discovered = config::ListProfiles();
    check(std::is_sorted(discovered.begin(), discovered.end()));
    check(std::count(discovered.begin(), discovered.end(), "Found") == 1);
    check(std::find(discovered.begin(), discovered.end(), "folder") == discovered.end());
    check(std::find(discovered.begin(), discovered.end(), "oversized") == discovered.end());
    check(config::GetActiveProfile() == lastGood);
    check(discovered == config::ListProfiles());
    check(std::filesystem::exists(fixture::root/"legacy/Found.INI"));
    check(!std::filesystem::exists(fixture::root/"legacy/Found.ini.bak"));
    check(!std::filesystem::exists(fixture::root/"profiles/Found.json"));
    check(config::LoadNamed("Found"));
    check(config::GetActiveProfile() == "Found" && g::menuToggleKey == 77);
    check(std::filesystem::exists(fixture::root/"profiles/Found.json"));
    check(std::filesystem::exists(fixture::root/"legacy/Found.ini.bak"));
    check(discovered == config::ListProfiles());
    {
        std::lock_guard lock(fixture::remoteMutex);
        fixture::remoteFailures["failed-final"] = 10;
    }
    SetActiveProfile("close-edits");
    g::webRadarRemoteHost = "initial";
    config::SaveIfDirty(true);
    const auto beforeClose = s_saveSequence;
    g::webRadarRemoteHost = "last-edit";
    s_nextDirtyCheckMs.store(INT64_MAX);
    config::SaveIfDirty();
    check(s_saveSequence == beforeClose);
    config::SaveIfDirty(true);
    config::SaveIfDirty(true);
    check(s_saveSequence == beforeClose + 1);
    check(config::FlushAsyncSaves());
    {
        std::lock_guard lock(fixture::remoteMutex);
        check(fixture::remote["close-edits"].host == "last-edit");
    }
    SetActiveProfile("failed-final");
    QueueProfileSave(CaptureProfileSave("failed-final"));
    {
        std::unique_lock lock(s_asyncSaveMutex);
        check(s_asyncSaveCv.wait_for(lock, std::chrono::seconds(3), [] {
            return s_failedSaves.contains("failed-final");
        }));
    }
    check(!config::FlushAsyncSaves());
    {
        std::lock_guard lock(fixture::remoteMutex);
        fixture::remoteFailures.clear();
    }
    QueueProfileSave(CaptureProfileSave("failed-final"));
    check(config::FlushAsyncSaves());
    std::cout << "Config snapshot/ordering/restart/guard/backup checks: " << failures << " failures; fixture " << fixture::root << '\n';
    if (fixture::root.is_absolute() && fixture::root.parent_path() == std::filesystem::temp_directory_path() &&
            fixture::root.filename().wstring().starts_with(L"kevq-config-regression-")) {
        std::filesystem::remove_all(fixture::root);
    }
    return failures ? 1 : 0;
}
