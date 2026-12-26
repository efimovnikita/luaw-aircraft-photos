#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace luaw {

inline constexpr const char *kModProductName = "LUAW Aircraft Photos";

struct DllVersionInfo {
    bool has_version_info = false;
    std::string product_name;
    std::string file_version;
};

enum class DllStatus {
    GameDirNotFound,
    DllMissing,
    OriginalGameDll,
    ProxyActive,
    UpdateAvailable,
    OverwrittenBySteam,
    BrokenMissingOrig,
};

std::string dll_status_code(DllStatus status);
std::string dll_status_label(DllStatus status, const std::string &version = "");

struct DllInspectionResult {
    DllStatus status = DllStatus::GameDirNotFound;
    std::string status_code;
    std::string status_label;
    std::string installed_version;
    std::string installed_product_name;
    std::string installed_sha256;
    std::string payload_version;
    std::string payload_sha256;
    bool payload_available = false;
    bool backup_exists = false;
    std::string backup_sha256;
};

struct DllActionResult {
    bool ok = false;
    bool backup_updated = false;
    size_t photos_copied = 0;
    size_t photos_skipped = 0;
    bool config_created = false;
    std::string message;
    DllInspectionResult inspection;
};

struct PhotoSyncStatus {
    size_t installed_count = 0;
    size_t baseline_count = 0;
    bool photos_dir_exists = false;
    std::filesystem::path resolved_photos_dir;
};

// Compute lowercase hex SHA-256 of a file using Windows BCrypt (no external deps).
std::optional<std::string> compute_file_sha256(const std::filesystem::path &path);

// Read Win32 VERSIONINFO (ProductName, FileVersion) without LoadLibrary.
DllVersionInfo read_dll_version_info(const std::filesystem::path &path);

// True if the VERSIONINFO ProductName identifies our proxy DLL.
bool is_our_mod_dll(const DllVersionInfo &info);

// Resolve the effective photos_dir from <game_dir>/aircraft_photos.json (relative to game_dir,
// or absolute as-is; defaults to <game_dir>/aircraft_photos).
std::filesystem::path resolve_effective_photos_dir(const std::filesystem::path &game_dir);

// Count baseline *.jpg files in payload_photos_dir and matching installed photos in game_dir.
PhotoSyncStatus inspect_photo_sync_status(const std::filesystem::path &game_dir,
                                          const std::filesystem::path &payload_photos_dir);

// Inspect game_dir against payload_dll to determine the exact DLL status.
DllInspectionResult inspect_dll_status(const std::filesystem::path &game_dir,
                                       const std::filesystem::path &payload_dll);

// Install or re-apply proxy DLL:
// - Blocks with error on BrokenMissingOrig (never overwrites or breaks forwarding).
// - Updates .orig.dll only when target DLL is NOT our proxy DLL.
// - Copies payload_dll via CopyFileW.
// - Non-destructively copies missing *.jpg and attribution.json from payload_photos_dir.
// - Creates default aircraft_photos.json if missing.
DllActionResult install_or_reapply_dll(const std::filesystem::path &game_dir,
                                       const std::filesystem::path &payload_dll,
                                       const std::filesystem::path &payload_photos_dir = {});

// Restore original DLL from .orig.dll and remove .orig.dll.
// Preserves aircraft_photos/ and aircraft_photos.json.
DllActionResult restore_original_dll(const std::filesystem::path &game_dir,
                                     const std::filesystem::path &payload_dll);

} // namespace luaw
