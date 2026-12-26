#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace luaw {

inline constexpr size_t kMaxPhotoSizeBytes = 10u * 1024u * 1024u; // 10 MB

enum class ImageFormat {
    Unknown = 0,
    Jpeg,
    Png,
    Webp,
};

struct AttributionUpdate {
    std::string title;
    std::string artist;
    std::string license;
    std::string source_url;
    std::string status; // "user_upload" or "wikimedia_custom"
};

struct PhotoSaveResult {
    bool ok = false;
    int http_status = 400;
    std::string error;
    std::string icao;
    std::string operator_code;
    std::string filename;
    bool is_override = false;
};

struct PhotoDeleteResult {
    bool ok = false;
    int http_status = 400;
    std::string error;
    std::string icao;
    std::string operator_code;
    size_t removed_count = 0;
};

struct PhotoResetResult {
    bool ok = false;
    int http_status = 400;
    std::string error;
    std::string icao;
    std::string filename;
};

// Detect image format from magic bytes (no external decoder).
ImageFormat detect_image_format_magic(const std::string &data);

// Parse image format from a filename extension (".jpg", ".jpeg", ".png", ".webp").
ImageFormat image_format_from_extension(const std::string &ext_or_filename);

// Canonical lowercase extension (".jpg", ".png", ".webp") for a detected format.
std::string canonical_extension_for_format(ImageFormat fmt);

// MIME type for a supported image filename or extension.
std::string image_content_type(const std::string &filename);

// Strict token validation + normalization via photo_sanitize_token().
// Rejects empty values and raw tokens containing "..", "/", "\", or "_".
bool sanitize_photo_token_strict(const std::string &raw, std::string &out_sanitized, std::string &err_out);

// Validate a bare image filename (no path separators, no "..", supported extension).
bool is_safe_image_filename(const std::string &filename);

// Resolve a safe image path strictly inside base_dir. Returns nullopt on traversal or missing file.
std::optional<std::filesystem::path> resolve_safe_image_path(
    const std::filesystem::path &base_dir,
    const std::string &filename);

// Build JSON catalog of all aircraft types (from installed photos_dir or payload_photos_dir).
nlohmann::json build_photo_catalog_json(
    const std::filesystem::path &installed_photos_dir,
    const std::filesystem::path &payload_photos_dir,
    bool read_only);

// Validate and atomically save a base photo (<ICAO>.<ext>) or Operator Override (<ICAO>_<OP>.<ext>).
// Removes conflicting older files with the same base key and a different extension.
// For base photos, updates <installed_photos_dir>/attribution.json preserving 'name'.
PhotoSaveResult save_photo_asset(
    const std::filesystem::path &installed_photos_dir,
    const std::string &raw_icao,
    const std::string &raw_operator,
    const std::string &filename_hint,
    const std::string &bytes,
    const AttributionUpdate &attr_update);

// Remove all <ICAO>_<OPERATOR>.{jpg,jpeg,png,webp} files.
PhotoDeleteResult delete_operator_override(
    const std::filesystem::path &installed_photos_dir,
    const std::string &raw_icao,
    const std::string &raw_operator);

// Reset base <ICAO> photo and attribution.json entry back to payload_photos_dir defaults.
PhotoResetResult reset_base_photo(
    const std::filesystem::path &installed_photos_dir,
    const std::filesystem::path &payload_photos_dir,
    const std::string &raw_icao);

} // namespace luaw
