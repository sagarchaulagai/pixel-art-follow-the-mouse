#include "settings.h"
#include "json_lite.h"

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace dc {

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"DesktopCompanion";

std::wstring buildQuotedStartupCommand() {
    std::wstring exe = getCurrentExePath();
    if (exe.empty()) return {};
    return L"\"" + exe + L"\"";
}

} // namespace

void AppSettings::clamp() noexcept {
    characterSize = std::clamp(characterSize, 48, 160);
    walkSpeed = std::clamp(walkSpeed, 30.0, 600.0);
    sprintSpeed = std::clamp(sprintSpeed, walkSpeed + 40.0, 1400.0);
    sprintActivationDistance = std::clamp(sprintActivationDistance, 80.0, 1200.0);
    sprintCooldownSec = std::clamp(sprintCooldownSec, 1.0, 300.0);
    mouseVelocityThreshold = std::clamp(mouseVelocityThreshold, 200.0, 5000.0);
    cursorStopDistance = std::clamp(cursorStopDistance, 16.0, 200.0);
    animationFps = std::clamp(animationFps, 2.0, 30.0);
    randomAnimMinSec = std::clamp(randomAnimMinSec, 5.0, 600.0);
    randomAnimMaxSec = std::clamp(randomAnimMaxSec, randomAnimMinSec + 2.0, 900.0);
    snackIntervalSec = std::clamp(snackIntervalSec, 30.0, 3600.0);
    poutIntervalSec = std::clamp(poutIntervalSec, 30.0, 3600.0);
    sleepRoutineIntervalSec = std::clamp(sleepRoutineIntervalSec, 60.0, 7200.0);
    sleepTimeoutSec = std::clamp(sleepTimeoutSec, 30.0, 3600.0);
    probDance = std::clamp(probDance, 0.0, 1.0);
    probEatMartabak = std::clamp(probEatMartabak, 0.0, 1.0);
    probDrinkBoba = std::clamp(probDrinkBoba, 0.0, 1.0);
    probPout = std::clamp(probPout, 0.0, 1.0);
    probScratch = std::clamp(probScratch, 0.0, 1.0);
    memoryCacheLimitMB = std::clamp(memoryCacheLimitMB, 2, 32);
}

std::wstring getCurrentExePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

std::wstring getSettingsFilePath() {
    PWSTR localAppData = nullptr;
    std::wstring baseDir;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        baseDir = localAppData;
        ::CoTaskMemFree(localAppData);
    } else {
        wchar_t envBuf[MAX_PATH]{};
        DWORD n = ::GetEnvironmentVariableW(L"LOCALAPPDATA", envBuf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            baseDir.assign(envBuf, n);
        }
    }
    if (baseDir.empty()) {
        std::filesystem::path exePath(getCurrentExePath());
        return (exePath.parent_path() / L"settings.json").wstring();
    }
    return baseDir + L"\\DesktopCompanion\\settings.json";
}

bool loadSettings(AppSettings& outSettings) {
    AppSettings defaults;
    outSettings = defaults;

    std::wstring path = getSettingsFilePath();
    std::ifstream ifs(std::filesystem::path(path), std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }

    std::ostringstream ss;
    ss << ifs.rdbuf();
    auto parsed = parseJson(ss.str());
    if (!parsed || !parsed->isObject()) {
        // Corrupt settings file: recover cleanly using defaults
        return false;
    }

    const auto& root = *parsed;
    auto readBool = [&](const char* key, bool& dst) {
        if (const auto* v = root.find(key); v && v->isBool()) dst = v->asBool();
    };
    auto readInt = [&](const char* key, int& dst) {
        if (const auto* v = root.find(key); v && v->isNumber()) dst = v->asInt();
    };
    auto readDouble = [&](const char* key, double& dst) {
        if (const auto* v = root.find(key); v && v->isNumber()) dst = v->asDouble();
    };

    readBool("visible", outSettings.visible);
    readBool("startWithWindows", outSettings.startWithWindows);
    readBool("startupInitialized", outSettings.startupInitialized);
    readBool("sprintEnabled", outSettings.sprintEnabled);
    readBool("randomAnimationsEnabled", outSettings.randomAnimationsEnabled);

    readInt("characterSize", outSettings.characterSize);
    readDouble("walkSpeed", outSettings.walkSpeed);
    readDouble("sprintSpeed", outSettings.sprintSpeed);
    readDouble("sprintActivationDistance", outSettings.sprintActivationDistance);
    readDouble("sprintCooldownSec", outSettings.sprintCooldownSec);
    readDouble("mouseVelocityThreshold", outSettings.mouseVelocityThreshold);
    readDouble("cursorStopDistance", outSettings.cursorStopDistance);
    readDouble("animationFps", outSettings.animationFps);
    readDouble("randomAnimMinSec", outSettings.randomAnimMinSec);
    readDouble("randomAnimMaxSec", outSettings.randomAnimMaxSec);
    readDouble("snackIntervalSec", outSettings.snackIntervalSec);
    readDouble("poutIntervalSec", outSettings.poutIntervalSec);
    readDouble("sleepRoutineIntervalSec", outSettings.sleepRoutineIntervalSec);
    readDouble("sleepTimeoutSec", outSettings.sleepTimeoutSec);
    readInt("memoryCacheLimitMB", outSettings.memoryCacheLimitMB);

    if (const auto* probs = root.find("animationProbabilities"); probs && probs->isObject()) {
        auto readProb = [&](const char* key, double& dst) {
            if (const auto* v = probs->find(key); v && v->isNumber()) dst = v->asDouble();
        };
        readProb("dance", outSettings.probDance);
        readProb("eatMartabak", outSettings.probEatMartabak);
        readProb("drinkBoba", outSettings.probDrinkBoba);
        readProb("pout", outSettings.probPout);
        readProb("scratch", outSettings.probScratch);
    }

    outSettings.clamp();
    return true;
}

bool saveSettings(const AppSettings& rawSettings) {
    AppSettings s = rawSettings;
    s.clamp();

    JsonValue::Object probs;
    probs["dance"] = s.probDance;
    probs["eatMartabak"] = s.probEatMartabak;
    probs["drinkBoba"] = s.probDrinkBoba;
    probs["pout"] = s.probPout;
    probs["scratch"] = s.probScratch;

    JsonValue::Object root;
    root["visible"] = s.visible;
    root["startWithWindows"] = s.startWithWindows;
    root["startupInitialized"] = s.startupInitialized;
    root["sprintEnabled"] = s.sprintEnabled;
    root["randomAnimationsEnabled"] = s.randomAnimationsEnabled;
    root["characterSize"] = s.characterSize;
    root["walkSpeed"] = s.walkSpeed;
    root["sprintSpeed"] = s.sprintSpeed;
    root["sprintActivationDistance"] = s.sprintActivationDistance;
    root["sprintCooldownSec"] = s.sprintCooldownSec;
    root["mouseVelocityThreshold"] = s.mouseVelocityThreshold;
    root["cursorStopDistance"] = s.cursorStopDistance;
    root["animationFps"] = s.animationFps;
    root["randomAnimMinSec"] = s.randomAnimMinSec;
    root["randomAnimMaxSec"] = s.randomAnimMaxSec;
    root["snackIntervalSec"] = s.snackIntervalSec;
    root["poutIntervalSec"] = s.poutIntervalSec;
    root["sleepRoutineIntervalSec"] = s.sleepRoutineIntervalSec;
    root["sleepTimeoutSec"] = s.sleepTimeoutSec;
    root["memoryCacheLimitMB"] = s.memoryCacheLimitMB;
    root["animationProbabilities"] = JsonValue(std::move(probs));

    std::string text = serializeJson(JsonValue(std::move(root)), 2);

    std::filesystem::path targetPath(getSettingsFilePath());
    std::error_code ec;
    std::filesystem::create_directories(targetPath.parent_path(), ec);

    std::filesystem::path tmpPath = targetPath;
    tmpPath += L".tmp";

    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }

    if (!::MoveFileExW(tmpPath.c_str(), targetPath.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    return true;
}

bool isStartupRegistered(std::wstring* outRegisteredCommand) {
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD byteSize = 0;
    LONG rc = ::RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &byteSize);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || byteSize == 0) {
        ::RegCloseKey(hKey);
        return false;
    }
    if (outRegisteredCommand) {
        std::wstring val(byteSize / sizeof(wchar_t), L'\0');
        rc = ::RegQueryValueExW(hKey, kRunValueName, nullptr, &type,
                                reinterpret_cast<LPBYTE>(val.data()), &byteSize);
        if (rc == ERROR_SUCCESS) {
            while (!val.empty() && val.back() == L'\0') val.pop_back();
            *outRegisteredCommand = std::move(val);
        }
    }
    ::RegCloseKey(hKey);
    return true;
}

bool setStartupRegistration(bool enable) {
    HKEY hKey = nullptr;
    LONG rc = ::RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0,
                                KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &hKey, nullptr);
    if (rc != ERROR_SUCCESS) return false;

    bool ok = false;
    if (enable) {
        std::wstring cmd = buildQuotedStartupCommand();
        if (!cmd.empty()) {
            DWORD bytes = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
            rc = ::RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                                  reinterpret_cast<const BYTE*>(cmd.c_str()), bytes);
            ok = (rc == ERROR_SUCCESS);
        }
    } else {
        rc = ::RegDeleteValueW(hKey, kRunValueName);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }

    ::RegCloseKey(hKey);
    return ok;
}

void syncStartupRegistration(AppSettings& settings, bool allowRegistryWrite) {
    if (!allowRegistryWrite) return;

    if (!settings.startupInitialized) {
        // First launch: enable automatic startup by default
        settings.startWithWindows = true;
        settings.startupInitialized = true;
        setStartupRegistration(true);
        saveSettings(settings);
        return;
    }

    // Subsequent launches: respect user preference; never recreate if disabled
    if (settings.startWithWindows) {
        std::wstring existing;
        std::wstring expected = buildQuotedStartupCommand();
        if (!isStartupRegistered(&existing) || _wcsicmp(existing.c_str(), expected.c_str()) != 0) {
            // Update relocated executable path if user kept startup enabled
            setStartupRegistration(true);
        }
    }
}

} // namespace dc
