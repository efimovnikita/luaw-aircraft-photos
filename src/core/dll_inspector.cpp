#include "core/dll_inspector.hpp"

#include "core/steam_locator.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const wchar_t *kConfigFileName = L"aircraft_photos.json";
constexpr const char *kDefaultPhotosDir = "aircraft_photos";

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string wide_to_utf8(const wchar_t *ws) {
    if (!ws || !*ws) return "";
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return "";
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

std::string win32_error_message(DWORD code) {
    wchar_t *buf = nullptr;
    DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    if (len == 0 || !buf) {
        return "Win32 error " + std::to_string(code);
    }
    std::string msg = wide_to_utf8(buf);
    LocalFree(buf);
    while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' ')) {
        msg.pop_back();
    }
    return msg;
}

std::string query_version_string(const void *ver_data,
                                 WORD lang,
                                 WORD codepage,
                                 const wchar_t *key) {
    wchar_t sub_block[128] = {};
    swprintf_s(sub_block, L"\\StringFileInfo\\%04x%04x\\%s", lang, codepage, key);
    wchar_t *value = nullptr;
    UINT value_len = 0;
    if (!VerQueryValueW(ver_data, sub_block, reinterpret_cast<LPVOID *>(&value), &value_len) ||
        !value || value_len == 0) {
        return "";
    }
    return wide_to_utf8(value);
}

std::string format_version_from_fixed_info(const VS_FIXEDFILEINFO *fi) {
    if (!fi) return "";
    unsigned maj = HIWORD(fi->dwFileVersionMS);
    unsigned min = LOWORD(fi->dwFileVersionMS);
    unsigned pat = HIWORD(fi->dwFileVersionLS);
    unsigned bld = LOWORD(fi->dwFileVersionLS);
    char buf[64] = {};
    if (bld == 0) {
        std::snprintf(buf, sizeof(buf), "%u.%u.%u", maj, min, pat);
    } else {
        std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", maj, min, pat, bld);
    }
    return buf;
}

std::string trim_trailing_dot_zero(const std::string &v) {
    if (v.size() > 2 && v.substr(v.size() - 2) == ".0") {
        size_t dots = 0;
        for (char c : v) {
            if (c == '.') ++dots;
        }
        if (dots == 3) {
            return v.substr(0, v.size() - 2);
        }
    }
    return v;
}

std::optional<std::array<unsigned, 4>> parse_version_tuple(const std::string &v) {
    if (v.empty()) return std::nullopt;
    std::array<unsigned, 4> parts{0, 0, 0, 0};
    size_t part_idx = 0;
    size_t pos = 0;
    while (pos < v.size() && part_idx < 4) {
        if (v[pos] < '0' || v[pos] > '9') return std::nullopt;
        unsigned val = 0;
        while (pos < v.size() && v[pos] >= '0' && v[pos] <= '9') {
            val = val * 10 + static_cast<unsigned>(v[pos] - '0');
            ++pos;
        }
        parts[part_idx++] = val;
        if (pos == v.size()) break;
        if (v[pos] != '.') return std::nullopt;
        ++pos;
        if (pos == v.size()) return std::nullopt;
    }
    if (part_idx == 0) return std::nullopt;
    return parts;
}

std::optional<int> compare_versions(const std::string &a, const std::string &b) {
    auto va = parse_version_tuple(a);
    auto vb = parse_version_tuple(b);
    if (!va || !vb) return std::nullopt;
    for (size_t i = 0; i < 4; ++i) {
        if ((*va)[i] < (*vb)[i]) return -1;
        if ((*va)[i] > (*vb)[i]) return 1;
    }
    return 0;
}

bool is_syncable_photo_asset(const fs::path &p) {
    const std::string name_lower = to_lower_ascii(p.filename().u8string());
    if (name_lower == "preview.html") return false;
    if (name_lower == "attribution.json") return true;
    const std::string ext_lower = to_lower_ascii(p.extension().u8string());
    return ext_lower == ".jpg";
}

bool has_any_image_for_stem(const fs::path &dir, const std::string &stem_lower) {
    static constexpr const char *kExts[] = {".jpg", ".jpeg", ".png", ".webp"};
    std::error_code ec;
    for (const char *ext : kExts) {
        fs::path cand = dir / fs::u8path(stem_lower + ext);
        if (fs::exists(cand, ec) && fs::is_regular_file(cand, ec)) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string dll_status_code(DllStatus status) {
    switch (status) {
        case DllStatus::GameDirNotFound:    return "game_dir_not_found";
        case DllStatus::DllMissing:         return "dll_missing";
        case DllStatus::OriginalGameDll:    return "original_game_dll";
        case DllStatus::ProxyActive:        return "proxy_active";
        case DllStatus::UpdateAvailable:    return "update_available";
        case DllStatus::OverwrittenBySteam: return "overwritten_by_steam";
        case DllStatus::BrokenMissingOrig:  return "broken_missing_orig";
    }
    return "unknown";
}

std::string dll_status_label(DllStatus status, const std::string &version) {
    switch (status) {
        case DllStatus::GameDirNotFound:
            return "Game Directory Not Found";
        case DllStatus::DllMissing:
            return "DLL Missing";
        case DllStatus::OriginalGameDll:
            return "Original Game DLL";
        case DllStatus::ProxyActive:
            if (!version.empty()) {
                return "Active (v" + trim_trailing_dot_zero(version) + ")";
            }
            return "Active";
        case DllStatus::UpdateAvailable:
            if (!version.empty()) {
                return "Update Available (v" + trim_trailing_dot_zero(version) + ")";
            }
            return "Update Available";
        case DllStatus::OverwrittenBySteam:
            return "Overwritten by Steam (Re-apply needed)";
        case DllStatus::BrokenMissingOrig:
            return "Broken (Proxy without .orig.dll)";
    }
    return "Unknown";
}

std::optional<std::string> compute_file_sha256(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return std::nullopt;
    }

    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD hash_len = 0;
    DWORD cb_data = 0;
    std::optional<std::string> result;

    if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len),
                          sizeof(hash_len), &cb_data, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::array<char, 65536> buf{};
        bool ok = true;
        while (in) {
            in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
            std::streamsize n = in.gcount();
            if (n > 0) {
                if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()),
                                   static_cast<ULONG>(n), 0) != 0) {
                    ok = false;
                    break;
                }
            }
        }
        if (ok) {
            std::vector<UCHAR> digest(hash_len);
            if (BCryptFinishHash(hash, digest.data(), hash_len, 0) == 0) {
                static constexpr char kHex[] = "0123456789abcdef";
                std::string hex;
                hex.reserve(digest.size() * 2);
                for (UCHAR b : digest) {
                    hex.push_back(kHex[(b >> 4) & 0x0F]);
                    hex.push_back(kHex[b & 0x0F]);
                }
                result = std::move(hex);
            }
        }
    }

    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}

DllVersionInfo read_dll_version_info(const fs::path &path) {
    DllVersionInfo info;
    DWORD handle = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) {
        return info;
    }
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
        return info;
    }

    info.has_version_info = true;

    struct LangAndCodePage {
        WORD language;
        WORD code_page;
    };
    LangAndCodePage *trans = nullptr;
    UINT trans_bytes = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                       reinterpret_cast<LPVOID *>(&trans), &trans_bytes) &&
        trans && trans_bytes >= sizeof(LangAndCodePage)) {
        info.product_name = query_version_string(data.data(), trans[0].language, trans[0].code_page,
                                                 L"ProductName");
        info.file_version = query_version_string(data.data(), trans[0].language, trans[0].code_page,
                                                 L"FileVersion");
    }

    if (info.product_name.empty()) {
        info.product_name = query_version_string(data.data(), 0x0409, 0x04b0, L"ProductName");
    }
    if (info.file_version.empty()) {
        info.file_version = query_version_string(data.data(), 0x0409, 0x04b0, L"FileVersion");
    }

    if (info.file_version.empty()) {
        VS_FIXEDFILEINFO *fi = nullptr;
        UINT fi_len = 0;
        if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID *>(&fi), &fi_len) &&
            fi && fi_len >= sizeof(VS_FIXEDFILEINFO)) {
            info.file_version = format_version_from_fixed_info(fi);
        }
    }

    return info;
}

bool is_our_mod_dll(const DllVersionInfo &info) {
    return info.has_version_info && info.product_name == kModProductName;
}

fs::path resolve_effective_photos_dir(const fs::path &game_dir) {
    if (game_dir.empty()) return {};
    std::string raw_dir = kDefaultPhotosDir;
    const fs::path cfg_path = game_dir / kConfigFileName;
    std::error_code ec;
    if (fs::exists(cfg_path, ec) && fs::is_regular_file(cfg_path, ec)) {
        std::ifstream in(cfg_path, std::ios::binary);
        if (in) {
            try {
                json j = json::parse(in);
                if (j.is_object()) {
                    if (auto it = j.find("photos_dir"); it != j.end() && it->is_string()) {
                        std::string v = it->get<std::string>();
                        if (!v.empty()) {
                            raw_dir = std::move(v);
                        }
                    }
                }
            } catch (...) {
                // Fall back to default photos_dir on malformed config.
            }
        }
    }
    const fs::path p = fs::u8path(raw_dir);
    if (p.is_absolute()) {
        return p.lexically_normal();
    }
    return (game_dir / p).lexically_normal();
}

PhotoSyncStatus inspect_photo_sync_status(const fs::path &game_dir,
                                          const fs::path &payload_photos_dir) {
    PhotoSyncStatus status;
    std::error_code ec;

    if (!game_dir.empty()) {
        status.resolved_photos_dir = resolve_effective_photos_dir(game_dir);
        status.photos_dir_exists = !status.resolved_photos_dir.empty() &&
                                   fs::exists(status.resolved_photos_dir, ec) &&
                                   fs::is_directory(status.resolved_photos_dir, ec);
    }

    if (!payload_photos_dir.empty() &&
        fs::exists(payload_photos_dir, ec) &&
        fs::is_directory(payload_photos_dir, ec)) {
        for (const auto &entry : fs::directory_iterator(payload_photos_dir, ec)) {
            if (ec) break;
            std::error_code entry_ec;
            if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
            const std::string ext_lower = to_lower_ascii(entry.path().extension().u8string());
            if (ext_lower != ".jpg") continue;
            ++status.baseline_count;
            if (status.photos_dir_exists) {
                const std::string stem_lower = to_lower_ascii(entry.path().stem().u8string());
                if (has_any_image_for_stem(status.resolved_photos_dir, stem_lower)) {
                    ++status.installed_count;
                }
            }
        }
    }

    return status;
}

DllInspectionResult inspect_dll_status(const fs::path &game_dir, const fs::path &payload_dll) {
    DllInspectionResult res;

    std::error_code ec;
    if (!payload_dll.empty() && fs::exists(payload_dll, ec) && fs::is_regular_file(payload_dll, ec)) {
        res.payload_available = true;
        auto pver = read_dll_version_info(payload_dll);
        res.payload_version = trim_trailing_dot_zero(pver.file_version);
        if (auto psha = compute_file_sha256(payload_dll)) {
            res.payload_sha256 = *psha;
        }
    }

    auto finalize = [&res](DllStatus s) -> DllInspectionResult {
        res.status = s;
        res.status_code = dll_status_code(s);
        std::string ver = (s == DllStatus::UpdateAvailable && !res.payload_version.empty())
                              ? res.payload_version
                              : res.installed_version;
        res.status_label = dll_status_label(s, ver);
        return res;
    };

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        return finalize(DllStatus::GameDirNotFound);
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path orig = game_dir / kOrigDllName;

    if (fs::exists(orig, ec) && fs::is_regular_file(orig, ec)) {
        res.backup_exists = true;
        if (auto bsha = compute_file_sha256(orig)) {
            res.backup_sha256 = *bsha;
        }
    }

    if (!fs::exists(target, ec) || !fs::is_regular_file(target, ec)) {
        return finalize(DllStatus::DllMissing);
    }

    auto tver = read_dll_version_info(target);
    res.installed_product_name = tver.product_name;
    res.installed_version = trim_trailing_dot_zero(tver.file_version);
    if (auto tsha = compute_file_sha256(target)) {
        res.installed_sha256 = *tsha;
    }

    if (is_our_mod_dll(tver)) {
        if (!res.backup_exists) {
            return finalize(DllStatus::BrokenMissingOrig);
        }
        if (res.payload_available) {
            if (auto cmp = compare_versions(res.installed_version, res.payload_version)) {
                if (*cmp < 0) {
                    return finalize(DllStatus::UpdateAvailable);
                }
                if (*cmp > 0) {
                    return finalize(DllStatus::ProxyActive);
                }
            }
            if (!res.payload_sha256.empty() && !res.installed_sha256.empty() &&
                res.installed_sha256 != res.payload_sha256) {
                return finalize(DllStatus::UpdateAvailable);
            }
        }
        return finalize(DllStatus::ProxyActive);
    }

    if (res.backup_exists) {
        return finalize(DllStatus::OverwrittenBySteam);
    }

    return finalize(DllStatus::OriginalGameDll);
}

DllActionResult install_or_reapply_dll(const fs::path &game_dir,
                                       const fs::path &payload_dll,
                                       const fs::path &payload_photos_dir) {
    DllActionResult result;
    std::error_code ec;

    if (payload_dll.empty() || !fs::exists(payload_dll, ec) || !fs::is_regular_file(payload_dll, ec)) {
        result.message = "Payload DLL not found: " + payload_dll.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        result.message = "Game directory does not exist: " + game_dir.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const DllInspectionResult current = inspect_dll_status(game_dir, payload_dll);
    if (current.status == DllStatus::BrokenMissingOrig) {
        result.message =
            "Proxy DLL is installed without original backup (.orig.dll). "
            "Forwarding is broken. Run Steam -> Library -> Line Up and Wait -> "
            "Properties -> Installed Files -> Verify integrity of game files, then try again.";
        result.inspection = current;
        return result;
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path orig = game_dir / kOrigDllName;

    // Backup protection: update .orig.dll ONLY if current target is NOT our proxy DLL.
    if (fs::exists(target, ec) && fs::is_regular_file(target, ec)) {
        const auto target_ver = read_dll_version_info(target);
        if (!is_our_mod_dll(target_ver)) {
            bool need_backup = !fs::exists(orig, ec);
            if (!need_backup) {
                auto target_sha = compute_file_sha256(target);
                auto orig_sha = compute_file_sha256(orig);
                if (!target_sha || !orig_sha || *target_sha != *orig_sha) {
                    need_backup = true;
                }
            }
            if (need_backup) {
                if (!CopyFileW(target.c_str(), orig.c_str(), FALSE)) {
                    DWORD err = GetLastError();
                    result.message =
                        "Failed to create/update original DLL backup (.orig.dll): " +
                        win32_error_message(err);
                    result.inspection = inspect_dll_status(game_dir, payload_dll);
                    return result;
                }
                result.backup_updated = true;
            }
        }
    }

    if (!CopyFileW(payload_dll.c_str(), target.c_str(), FALSE)) {
        DWORD err = GetLastError();
        result.message =
            "Failed to copy proxy DLL (is Line Up and Wait closed?): " +
            win32_error_message(err);
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    // Create default aircraft_photos.json if missing.
    const fs::path cfg_path = game_dir / kConfigFileName;
    if (!fs::exists(cfg_path, ec)) {
        json default_cfg = {
            {"window_x", -1},
            {"window_y", -1},
            {"photos_dir", kDefaultPhotosDir},
        };
        std::ofstream out(cfg_path, std::ios::binary | std::ios::trunc);
        if (out) {
            out << default_cfg.dump(2) << "\n";
            result.config_created = true;
        }
    }

    // Non-destructively sync *.jpg and attribution.json from payload_photos_dir.
    if (!payload_photos_dir.empty() &&
        fs::exists(payload_photos_dir, ec) &&
        fs::is_directory(payload_photos_dir, ec)) {
        const fs::path dst_photos_dir = resolve_effective_photos_dir(game_dir);
        fs::create_directories(dst_photos_dir, ec);
        if (!ec) {
            for (const auto &entry : fs::directory_iterator(payload_photos_dir, ec)) {
                if (ec) break;
                std::error_code entry_ec;
                if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
                if (!is_syncable_photo_asset(entry.path())) continue;

                const fs::path dst_file = dst_photos_dir / entry.path().filename();
                if (fs::exists(dst_file, entry_ec)) {
                    ++result.photos_skipped;
                    continue;
                }
                if (CopyFileW(entry.path().c_str(), dst_file.c_str(), TRUE)) {
                    ++result.photos_copied;
                }
            }
        }
    }

    result.ok = true;
    result.inspection = inspect_dll_status(game_dir, payload_dll);
    result.message = result.backup_updated
                         ? "Proxy DLL installed and original backup (.orig.dll) updated."
                         : "Proxy DLL installed/re-applied.";
    return result;
}

DllActionResult restore_original_dll(const fs::path &game_dir, const fs::path &payload_dll) {
    DllActionResult result;
    std::error_code ec;

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        result.message = "Game directory does not exist: " + game_dir.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path orig = game_dir / kOrigDllName;

    if (!fs::exists(orig, ec) || !fs::is_regular_file(orig, ec)) {
        result.message = "Original DLL backup (.orig.dll) not found in game directory.";
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const auto orig_ver = read_dll_version_info(orig);
    if (is_our_mod_dll(orig_ver)) {
        result.message = "Original backup (.orig.dll) appears to be a proxy DLL; refusing to restore.";
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    if (!CopyFileW(orig.c_str(), target.c_str(), FALSE)) {
        DWORD err = GetLastError();
        result.message =
            "Failed to restore original DLL (is Line Up and Wait closed?): " +
            win32_error_message(err);
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    fs::remove(orig, ec);

    result.ok = true;
    result.inspection = inspect_dll_status(game_dir, payload_dll);
    result.message = "Original game DLL restored and .orig.dll removed. Photos and config preserved.";
    return result;
}

} // namespace luaw
