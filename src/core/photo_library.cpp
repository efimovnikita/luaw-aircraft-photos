#include "core/photo_library.hpp"

#include "photo_core.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <vector>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const wchar_t *kAttributionFileName = L"attribution.json";
constexpr const char *kSupportedExts[] = {".jpg", ".jpeg", ".png", ".webp"};

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string to_upper_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return s;
}

std::string extract_lower_ext(const std::string &filename) {
    const auto dot = filename.find_last_of('.');
    if (dot == std::string::npos) return {};
    return to_lower_ascii(filename.substr(dot));
}

bool is_supported_ext(const std::string &ext_lower) {
    for (const char *e : kSupportedExts) {
        if (ext_lower == e) return true;
    }
    return false;
}

json read_json_object_file(const fs::path &path) {
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec) || !fs::is_regular_file(path, ec)) {
        return json::object();
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) return json::object();
    try {
        json j = json::parse(in);
        if (j.is_object()) return j;
    } catch (...) {
    }
    return json::object();
}

bool atomic_write_file(const fs::path &target, const std::string &content) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    fs::path tmp = target;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
    if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string find_file_for_stem(const fs::path &dir, const std::string &stem_upper) {
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return {};
    }
    for (const char *ext : kSupportedExts) {
        const std::string fname = stem_upper + ext;
        fs::path cand = dir / fs::u8path(fname);
        if (fs::exists(cand, ec) && fs::is_regular_file(cand, ec)) {
            return cand.filename().u8string();
        }
    }
    return {};
}

std::map<std::string, std::vector<std::pair<std::string, std::string>>> scan_overrides(
    const fs::path &dir) {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> out;
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return out;
    }
    for (const auto &entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        std::error_code entry_ec;
        if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
        const std::string fname = entry.path().filename().u8string();
        const std::string ext_lower = extract_lower_ext(fname);
        if (!is_supported_ext(ext_lower)) continue;
        const std::string stem = entry.path().stem().u8string();
        const auto us = stem.find('_');
        if (us == std::string::npos || us == 0 || us + 1 >= stem.size()) continue;
        const std::string icao = to_upper_ascii(stem.substr(0, us));
        const std::string op = to_upper_ascii(stem.substr(us + 1));
        out[icao].emplace_back(op, fname);
    }
    for (auto &[icao, list] : out) {
        (void)icao;
        std::sort(list.begin(), list.end());
    }
    return out;
}

bool formats_match(ImageFormat magic_fmt, ImageFormat ext_fmt) {
    return magic_fmt != ImageFormat::Unknown && magic_fmt == ext_fmt;
}

} // namespace

ImageFormat detect_image_format_magic(const std::string &data) {
    const auto *b = reinterpret_cast<const unsigned char *>(data.data());
    const size_t n = data.size();
    if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) {
        return ImageFormat::Jpeg;
    }
    if (n >= 8 &&
        b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47 &&
        b[4] == 0x0D && b[5] == 0x0A && b[6] == 0x1A && b[7] == 0x0A) {
        return ImageFormat::Png;
    }
    if (n >= 12 &&
        b[0] == 'R' && b[1] == 'I' && b[2] == 'F' && b[3] == 'F' &&
        b[8] == 'W' && b[9] == 'E' && b[10] == 'B' && b[11] == 'P') {
        return ImageFormat::Webp;
    }
    return ImageFormat::Unknown;
}

ImageFormat image_format_from_extension(const std::string &ext_or_filename) {
    std::string ext;
    if (!ext_or_filename.empty() && ext_or_filename[0] == '.') {
        ext = to_lower_ascii(ext_or_filename);
    } else {
        ext = extract_lower_ext(ext_or_filename);
    }
    if (ext == ".jpg" || ext == ".jpeg") return ImageFormat::Jpeg;
    if (ext == ".png") return ImageFormat::Png;
    if (ext == ".webp") return ImageFormat::Webp;
    return ImageFormat::Unknown;
}

std::string canonical_extension_for_format(ImageFormat fmt) {
    switch (fmt) {
        case ImageFormat::Jpeg: return ".jpg";
        case ImageFormat::Png:  return ".png";
        case ImageFormat::Webp: return ".webp";
        default:                return "";
    }
}

std::string image_content_type(const std::string &filename) {
    switch (image_format_from_extension(filename)) {
        case ImageFormat::Jpeg: return "image/jpeg";
        case ImageFormat::Png:  return "image/png";
        case ImageFormat::Webp: return "image/webp";
        default:                return "application/octet-stream";
    }
}

bool sanitize_photo_token_strict(const std::string &raw, std::string &out_sanitized, std::string &err_out) {
    out_sanitized.clear();
    if (raw.empty()) {
        err_out = "Token cannot be empty.";
        return false;
    }
    if (raw.find("..") != std::string::npos ||
        raw.find('/') != std::string::npos ||
        raw.find('\\') != std::string::npos ||
        raw.find('_') != std::string::npos ||
        raw.find('\0') != std::string::npos) {
        err_out = "Token contains forbidden characters ('..', '/', '\\', or '_').";
        return false;
    }
    char buf[64] = {};
    const size_t len = photo_sanitize_token(raw.c_str(), buf, sizeof(buf));
    if (len == 0) {
        err_out = "Token is empty after sanitization.";
        return false;
    }
    out_sanitized.assign(buf, len);
    return true;
}

bool is_safe_image_filename(const std::string &filename) {
    if (filename.empty() || filename == "." || filename == "..") return false;
    if (filename.find("..") != std::string::npos) return false;
    if (filename.find('/') != std::string::npos) return false;
    if (filename.find('\\') != std::string::npos) return false;
    if (filename.find(':') != std::string::npos) return false;
    if (filename.find('\0') != std::string::npos) return false;
    return is_supported_ext(extract_lower_ext(filename));
}

std::optional<fs::path> resolve_safe_image_path(const fs::path &base_dir,
                                                const std::string &filename) {
    if (base_dir.empty() || !is_safe_image_filename(filename)) {
        return std::nullopt;
    }
    std::error_code ec;
    if (!fs::exists(base_dir, ec) || !fs::is_directory(base_dir, ec)) {
        return std::nullopt;
    }
    const fs::path candidate = (base_dir / fs::u8path(filename)).lexically_normal();
    if (candidate.parent_path() != base_dir.lexically_normal()) {
        return std::nullopt;
    }
    if (!fs::exists(candidate, ec) || !fs::is_regular_file(candidate, ec)) {
        return std::nullopt;
    }
    return candidate;
}

json build_photo_catalog_json(const fs::path &installed_photos_dir,
                              const fs::path &payload_photos_dir,
                              bool read_only) {
    const json payload_attr = read_json_object_file(
        payload_photos_dir.empty() ? fs::path{} : (payload_photos_dir / kAttributionFileName));
    const json installed_attr = read_only
                                    ? json::object()
                                    : read_json_object_file(
                                          installed_photos_dir.empty()
                                              ? fs::path{}
                                              : (installed_photos_dir / kAttributionFileName));

    // Merge all known ICAO keys (prefer installed attribution, fallback to payload attribution).
    std::map<std::string, json> merged_attr;
    for (auto &[k, v] : payload_attr.items()) {
        if (v.is_object()) merged_attr[to_upper_ascii(k)] = v;
    }
    if (!read_only) {
        for (auto &[k, v] : installed_attr.items()) {
            if (v.is_object()) merged_attr[to_upper_ascii(k)] = v;
        }
    }

    const auto overrides_map = read_only
                                   ? std::map<std::string, std::vector<std::pair<std::string, std::string>>>{}
                                   : scan_overrides(installed_photos_dir);

    json types = json::array();
    for (const auto &[icao, attr] : merged_attr) {
        const std::string payload_file = find_file_for_stem(payload_photos_dir, icao);
        const std::string installed_file = read_only ? std::string{} : find_file_for_stem(installed_photos_dir, icao);

        std::string base_file;
        std::string base_source;
        if (!installed_file.empty()) {
            base_file = installed_file;
            base_source = "installed";
        } else if (!payload_file.empty()) {
            base_file = payload_file;
            base_source = "payload";
        }

        const std::string status = attr.value("status", "");
        const bool is_custom_base = !read_only &&
                                    (status == "user_upload" || status == "wikimedia_custom");

        json ov_arr = json::array();
        if (auto it = overrides_map.find(icao); it != overrides_map.end()) {
            for (const auto &[op, fname] : it->second) {
                ov_arr.push_back(json{
                    {"operator", op},
                    {"file", fname},
                });
            }
        }

        types.push_back(json{
            {"icao", icao},
            {"name", attr.value("name", icao)},
            {"base_file", base_file},
            {"base_source", base_source},
            {"is_custom_base", is_custom_base},
            {"has_payload_default", !payload_file.empty()},
            {"attribution", attr},
            {"overrides", std::move(ov_arr)},
        });
    }

    return json{
        {"ok", true},
        {"read_only", read_only},
        {"count", types.size()},
        {"types", std::move(types)},
    };
}

PhotoSaveResult save_photo_asset(const fs::path &installed_photos_dir,
                                 const std::string &raw_icao,
                                 const std::string &raw_operator,
                                 const std::string &filename_hint,
                                 const std::string &bytes,
                                 const AttributionUpdate &attr_update) {
    PhotoSaveResult res;
    if (installed_photos_dir.empty()) {
        res.error = "Photo Library directory is not configured.";
        return res;
    }

    if (!sanitize_photo_token_strict(raw_icao, res.icao, res.error)) {
        return res;
    }

    if (!raw_operator.empty()) {
        if (!sanitize_photo_token_strict(raw_operator, res.operator_code, res.error)) {
            return res;
        }
        res.is_override = true;
    }

    if (bytes.empty()) {
        res.error = "Image data is empty.";
        return res;
    }
    if (bytes.size() > kMaxPhotoSizeBytes) {
        res.http_status = 413;
        res.error = "Image exceeds maximum allowed size of 10 MB.";
        return res;
    }

    const ImageFormat magic_fmt = detect_image_format_magic(bytes);
    if (magic_fmt == ImageFormat::Unknown) {
        res.error = "Unsupported or invalid image data (expected JPEG, PNG, or WebP magic bytes).";
        return res;
    }

    std::string target_ext;
    if (!filename_hint.empty()) {
        const std::string hint_ext = extract_lower_ext(filename_hint);
        if (!hint_ext.empty()) {
            const ImageFormat ext_fmt = image_format_from_extension(hint_ext);
            if (ext_fmt == ImageFormat::Unknown) {
                res.error = "Unsupported file extension (allowed: .jpg, .jpeg, .png, .webp).";
                return res;
            }
            if (!formats_match(magic_fmt, ext_fmt)) {
                res.error = "File extension does not match actual image content (magic bytes).";
                return res;
            }
            target_ext = hint_ext;
        }
    }
    if (target_ext.empty()) {
        target_ext = canonical_extension_for_format(magic_fmt);
    }

    const std::string stem = res.is_override ? (res.icao + "_" + res.operator_code) : res.icao;
    res.filename = stem + target_ext;
    const fs::path target_path = installed_photos_dir / fs::u8path(res.filename);

    if (!atomic_write_file(target_path, bytes)) {
        res.http_status = 500;
        res.error = "Failed to write image file to Photo Library.";
        return res;
    }

    // Remove conflicting older files for the same stem key with different extensions.
    std::error_code ec;
    for (const char *ext : kSupportedExts) {
        if (target_ext == ext) continue;
        const fs::path conflict = installed_photos_dir / fs::u8path(stem + ext);
        if (fs::exists(conflict, ec)) {
            fs::remove(conflict, ec);
        }
    }

    // Update attribution.json for base photo replacements (preserve 'name').
    if (!res.is_override) {
        const fs::path attr_path = installed_photos_dir / kAttributionFileName;
        json attr_root = read_json_object_file(attr_path);
        json entry = (attr_root.contains(res.icao) && attr_root[res.icao].is_object())
                         ? attr_root[res.icao]
                         : json::object();
        if (!entry.contains("name") || !entry["name"].is_string()) {
            entry["name"] = res.icao;
        }
        entry["file"] = res.filename;
        entry["title"] = attr_update.title;
        entry["artist"] = attr_update.artist;
        entry["license"] = attr_update.license;
        entry["source_url"] = attr_update.source_url;
        entry["status"] = attr_update.status.empty() ? "user_upload" : attr_update.status;
        attr_root[res.icao] = std::move(entry);
        atomic_write_file(attr_path, attr_root.dump(2) + "\n");
    }

    res.ok = true;
    res.http_status = 200;
    return res;
}

PhotoDeleteResult delete_operator_override(const fs::path &installed_photos_dir,
                                           const std::string &raw_icao,
                                           const std::string &raw_operator) {
    PhotoDeleteResult res;
    if (installed_photos_dir.empty()) {
        res.error = "Photo Library directory is not configured.";
        return res;
    }
    if (!sanitize_photo_token_strict(raw_icao, res.icao, res.error)) {
        return res;
    }
    if (!sanitize_photo_token_strict(raw_operator, res.operator_code, res.error)) {
        return res;
    }

    const std::string stem = res.icao + "_" + res.operator_code;
    std::error_code ec;
    for (const char *ext : kSupportedExts) {
        const fs::path p = installed_photos_dir / fs::u8path(stem + ext);
        if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) {
            if (fs::remove(p, ec) && !ec) {
                ++res.removed_count;
            }
        }
    }

    if (res.removed_count == 0) {
        res.http_status = 404;
        res.error = "Operator override not found.";
        return res;
    }

    res.ok = true;
    res.http_status = 200;
    return res;
}

PhotoResetResult reset_base_photo(const fs::path &installed_photos_dir,
                                  const fs::path &payload_photos_dir,
                                  const std::string &raw_icao) {
    PhotoResetResult res;
    if (installed_photos_dir.empty() || payload_photos_dir.empty()) {
        res.error = "Photo Library or payload directory is not configured.";
        return res;
    }
    if (!sanitize_photo_token_strict(raw_icao, res.icao, res.error)) {
        return res;
    }

    const std::string default_file = find_file_for_stem(payload_photos_dir, res.icao);
    if (default_file.empty()) {
        res.http_status = 404;
        res.error = "No default payload photo found for " + res.icao + ".";
        return res;
    }

    const fs::path src = payload_photos_dir / fs::u8path(default_file);
    const fs::path dst = installed_photos_dir / fs::u8path(default_file);

    std::error_code ec;
    fs::create_directories(installed_photos_dir, ec);

    // Remove any existing base photo extensions for this ICAO.
    for (const char *ext : kSupportedExts) {
        const fs::path p = installed_photos_dir / fs::u8path(res.icao + ext);
        if (fs::exists(p, ec)) {
            fs::remove(p, ec);
        }
    }

    if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
        res.http_status = 500;
        res.error = "Failed to copy default photo from payload.";
        return res;
    }

    // Restore attribution.json entry from payload attribution.json.
    const json payload_attr = read_json_object_file(payload_photos_dir / kAttributionFileName);
    if (payload_attr.contains(res.icao) && payload_attr[res.icao].is_object()) {
        const fs::path attr_path = installed_photos_dir / kAttributionFileName;
        json installed_attr = read_json_object_file(attr_path);
        installed_attr[res.icao] = payload_attr[res.icao];
        atomic_write_file(attr_path, installed_attr.dump(2) + "\n");
    }

    res.ok = true;
    res.http_status = 200;
    res.filename = default_file;
    return res;
}

} // namespace luaw
