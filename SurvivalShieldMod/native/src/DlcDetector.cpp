#include "DlcDetector.hpp"
#include "JsonUtil.hpp"
#include "SettingsStore.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

namespace survival_shield {
namespace {

void LoadBoolField(std::string_view json, std::string_view key, bool& out) {
    const auto value = FindJsonValue(json, key);
    if (!value) {
        return;
    }
    if (*value == "true") {
        out = true;
    } else if (*value == "false") {
        out = false;
    }
}

void LoadStringField(std::string_view json, std::string_view key, std::string& out) {
    const auto value = FindJsonValue(json, key);
    if (!value || value->size() < 2 || value->front() != '"' || value->back() != '"') {
        return;
    }
    out.assign(value->substr(1, value->size() - 2));
}

bool EndsWithResourcesIcase(const std::wstring& filename) {
    constexpr std::wstring_view kSuffix = L".resources";
    if (filename.size() < kSuffix.size()) {
        return false;
    }
    const std::size_t start = filename.size() - kSuffix.size();
    for (std::size_t i = 0; i < kSuffix.size(); ++i) {
        wchar_t c = filename[start + i];
        if (c >= L'A' && c <= L'Z') {
            c = static_cast<wchar_t>(c + (L'a' - L'A'));
        }
        if (c != kSuffix[i]) {
            return false;
        }
    }
    return true;
}

} // namespace

std::filesystem::path DlcStatePath() {
    const auto dir = SettingsStore::StorageDirectory();
    return dir.empty() ? std::filesystem::path{} : dir / L"dlc_state.json";
}

bool DetectDlc1FilesOnDisk(const std::filesystem::path& gameDir) {
    if (gameDir.empty()) {
        return false;
    }
    const auto dlcRoot = gameDir / L"base" / L"game" / L"dlc";
    std::error_code ec;
    if (!std::filesystem::exists(dlcRoot, ec) || !std::filesystem::is_directory(dlcRoot, ec)) {
        return false;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dlcRoot, ec)) {
        if (ec) {
            break;
        }
        if (entry.is_regular_file(ec) && EndsWithResourcesIcase(entry.path().filename().wstring())) {
            return true;
        }
        if (entry.is_directory(ec)) {
            std::error_code subEc;
            for (const auto& sub : std::filesystem::directory_iterator(entry.path(), subEc)) {
                if (subEc) {
                    break;
                }
                if (sub.is_regular_file(subEc) &&
                    EndsWithResourcesIcase(sub.path().filename().wstring())) {
                    return true;
                }
            }
        }
    }
    return false;
}

DlcState LoadDlcState(const std::filesystem::path& path) {
    DlcState state{};
    if (path.empty()) {
        return state;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return state;
    }
    const std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    LoadBoolField(json, "known", state.known);
    LoadBoolField(json, "dlc1Owned", state.dlc1Owned);
    LoadBoolField(json, "hadDlc1Files", state.hadDlc1Files);
    LoadStringField(json, "source", state.source);
    return state;
}

bool SaveDlcState(const std::filesystem::path& path, const DlcState& state) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        return false;
    }

    const auto tempPath = path.wstring() + L".tmp";
    {
        std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
        if (!file) {
            return false;
        }
        std::string safeSource;
        safeSource.reserve(state.source.size());
        for (const char c : state.source) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-') {
                safeSource.push_back(c);
            }
        }
        if (safeSource.empty()) {
            safeSource = "unknown";
        }
        file << "{\n"
             << "  \"known\": " << (state.known ? "true" : "false") << ",\n"
             << "  \"dlc1Owned\": " << (state.dlc1Owned ? "true" : "false") << ",\n"
             << "  \"hadDlc1Files\": " << (state.hadDlc1Files ? "true" : "false") << ",\n"
             << "  \"source\": \"" << safeSource << "\"\n"
             << "}\n";
        file.flush();
        if (!file) {
            return false;
        }
    }

    return MoveFileExW(tempPath.c_str(), path.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool ResolveDlc1Availability(bool engineKnown,
                             bool engineOwned,
                             bool hasDiskFiles,
                             bool inDlc1Map) noexcept {
    if (inDlc1Map) {
        return true;
    }
    if (engineKnown) {
        return engineOwned;
    }
    return hasDiskFiles;
}

} // namespace survival_shield
