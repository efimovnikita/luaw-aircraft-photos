#include "companion/api_routes.hpp"

#include "core/dll_inspector.hpp"
#include "core/photo_library.hpp"
#include "core/steam_locator.hpp"
#include "core/wikimedia_client.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <fstream>
#include <random>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const wchar_t *kCompanionDataSubdir = L"luaw-aircraft-photos";
constexpr const wchar_t *kConfigFileName = L"aircraft_photos.json";
constexpr const wchar_t *kLogFileName = L"aircraft_photos.log";
constexpr const char *kDefaultPhotosDir = "aircraft_photos";

std::string trim_copy(std::string s) {
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    if (start > 0) {
        s.erase(0, start);
    }
    return s;
}

json read_raw_config_object(const fs::path &cfg_path, bool &exists_out) {
    exists_out = false;
    std::error_code ec;
    if (cfg_path.empty() || !fs::exists(cfg_path, ec) || !fs::is_regular_file(cfg_path, ec)) {
        return json::object();
    }
    exists_out = true;
    std::ifstream in(cfg_path, std::ios::binary);
    if (!in) return json::object();
    try {
        json j = json::parse(in);
        if (j.is_object()) return j;
    } catch (...) {
    }
    return json::object();
}

int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string inject_csrf_meta(const std::string &html, const std::string &token) {
    const std::string meta = "<meta name=\"csrf-token\" content=\"" + token + "\">";
    const std::string placeholder = "<!--CSRF_TOKEN_META-->";
    auto pos = html.find(placeholder);
    if (pos != std::string::npos) {
        std::string out = html;
        out.replace(pos, placeholder.size(), meta);
        return out;
    }
    auto head_pos = html.find("</head>");
    if (head_pos != std::string::npos) {
        std::string out = html;
        out.insert(head_pos, "    " + meta + "\n");
        return out;
    }
    return meta + "\n" + html;
}

std::wstring get_env_wide(const wchar_t *name) {
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring val(needed, L'\0');
    DWORD written = GetEnvironmentVariableW(name, val.data(), needed);
    if (written == 0) return {};
    val.resize(written);
    return val;
}

json inspection_to_json(const DllInspectionResult &ins) {
    return json{
        {"dll_status", ins.status_code},
        {"dll_status_label", ins.status_label},
        {"installed_version", ins.installed_version},
        {"installed_product_name", ins.installed_product_name},
        {"installed_sha256", ins.installed_sha256},
        {"payload_version", ins.payload_version},
        {"payload_sha256", ins.payload_sha256},
        {"payload_available", ins.payload_available},
        {"backup_exists", ins.backup_exists},
        {"backup_sha256", ins.backup_sha256},
    };
}

std::optional<fs::path> browse_folder_dialog() {
    HRESULT hr_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool need_uninit = SUCCEEDED(hr_init);

    std::optional<fs::path> result;
    IFileOpenDialog *dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog))) &&
        dialog) {
        DWORD opts = 0;
        if (SUCCEEDED(dialog->GetOptions(&opts))) {
            dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        dialog->SetTitle(L"Select Line Up and Wait game folder");
        if (SUCCEEDED(dialog->Show(nullptr))) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR path_str = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path_str)) && path_str) {
                    result = fs::path(path_str).lexically_normal();
                    CoTaskMemFree(path_str);
                }
                item->Release();
            }
        }
        dialog->Release();
    }

    if (need_uninit) {
        CoUninitialize();
    }
    return result;
}

} // namespace

std::string generate_csrf_token() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        std::random_device rd;
        for (auto &b : bytes) {
            b = static_cast<unsigned char>(rd() & 0xFF);
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (unsigned char b : bytes) {
        hex.push_back(kHex[(b >> 4) & 0x0F]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
}

fs::path resolve_companion_data_dir(const fs::path &override_local_app_data) {
    if (!override_local_app_data.empty()) {
        return override_local_app_data / kCompanionDataSubdir;
    }
    const std::wstring local_app_data = get_env_wide(L"LOCALAPPDATA");
    if (!local_app_data.empty()) {
        return fs::path(local_app_data) / kCompanionDataSubdir;
    }
    return fs::temp_directory_path() / kCompanionDataSubdir;
}

CompanionServer::CompanionServer(CompanionOptions options)
    : options_(std::move(options)),
      csrf_token_(options_.csrf_token.empty() ? generate_csrf_token() : options_.csrf_token),
      server_(std::make_unique<httplib::Server>()) {
    if (!options_.game_dir.empty()) {
        manual_game_dir_ = options_.game_dir;
    } else {
        load_persisted_state();
        if (!options_.disable_auto_detect) {
            if (auto detected = auto_detect_luaw_game_dir()) {
                auto_game_dir_ = *detected;
            }
        }
    }
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
    server_->set_payload_max_length(kMaxPhotoSizeBytes + 2u * 1024u * 1024u);
    setup_routes();
}

CompanionServer::~CompanionServer() {
    stop();
}

std::string CompanionServer::url() const {
    return "http://127.0.0.1:" + std::to_string(port_.load(std::memory_order_relaxed)) + "/";
}

fs::path CompanionServer::state_file_path() const {
    return resolve_companion_data_dir(options_.local_app_data_override) / L"companion_state.json";
}

void CompanionServer::load_persisted_state() {
    const fs::path sf = state_file_path();
    std::error_code ec;
    if (!fs::exists(sf, ec)) return;
    std::ifstream in(sf, std::ios::binary);
    if (!in) return;
    try {
        json j = json::parse(in);
        if (j.is_object()) {
            if (auto it = j.find("game_dir"); it != j.end() && it->is_string()) {
                const std::string gd = it->get<std::string>();
                if (!gd.empty()) {
                    manual_game_dir_ = fs::u8path(gd);
                }
            }
        }
    } catch (...) {
        // Ignore malformed state file.
    }
}

void CompanionServer::save_persisted_state() const {
    fs::path dir_to_save;
    {
        std::lock_guard<std::mutex> lk(state_mu_);
        dir_to_save = manual_game_dir_;
    }
    const fs::path sf = state_file_path();
    std::error_code ec;
    fs::create_directories(sf.parent_path(), ec);
    json j = {
        {"game_dir", dir_to_save.u8string()},
    };
    std::ofstream out(sf, std::ios::binary | std::ios::trunc);
    if (out) {
        out << j.dump(2) << "\n";
    }
}

fs::path CompanionServer::current_game_dir(std::string &source_out) const {
    std::lock_guard<std::mutex> lk(state_mu_);
    if (!manual_game_dir_.empty()) {
        source_out = "manual";
        return manual_game_dir_;
    }
    if (!auto_game_dir_.empty()) {
        source_out = "auto";
        return auto_game_dir_;
    }
    source_out = "none";
    return {};
}

std::string CompanionServer::build_status_json() const {
    std::string source;
    const fs::path gd = current_game_dir(source);
    const DllInspectionResult ins = inspect_dll_status(gd, options_.payload_dll);
    const PhotoSyncStatus ps = inspect_photo_sync_status(gd, options_.payload_photos_dir);

    json out = inspection_to_json(ins);
    out["game_dir"] = gd.u8string();
    out["game_dir_source"] = source;
    out["photos_installed_count"] = ps.installed_count;
    out["photos_baseline_count"] = ps.baseline_count;
    out["photos_dir_exists"] = ps.photos_dir_exists;
    out["companion_version"] = LUAW_VERSION;
    return out.dump();
}

std::string CompanionServer::build_config_json() const {
    std::string source;
    const fs::path gd = current_game_dir(source);
    const fs::path cfg_path = gd.empty() ? fs::path{} : (gd / kConfigFileName);

    bool exists = false;
    const json raw = read_raw_config_object(cfg_path, exists);

    int window_x = -1;
    int window_y = -1;
    std::string photos_dir = kDefaultPhotosDir;

    if (auto it = raw.find("window_x"); it != raw.end() && it->is_number_integer()) {
        window_x = it->get<int>();
    }
    if (auto it = raw.find("window_y"); it != raw.end() && it->is_number_integer()) {
        window_y = it->get<int>();
    }
    if (auto it = raw.find("photos_dir"); it != raw.end() && it->is_string()) {
        const std::string v = trim_copy(it->get<std::string>());
        if (!v.empty()) {
            photos_dir = v;
        }
    }

    const fs::path resolved_photos_dir = gd.empty() ? fs::path{} : resolve_effective_photos_dir(gd);
    std::error_code ec;
    const bool photos_dir_exists = !resolved_photos_dir.empty() &&
                                   fs::exists(resolved_photos_dir, ec) &&
                                   fs::is_directory(resolved_photos_dir, ec);

    return json{
        {"window_x", window_x},
        {"window_y", window_y},
        {"photos_dir", photos_dir},
        {"resolved_photos_dir", resolved_photos_dir.u8string()},
        {"photos_dir_exists", photos_dir_exists},
        {"config_path", cfg_path.u8string()},
        {"exists", exists},
    }.dump();
}

void CompanionServer::record_activity() {
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
}

bool CompanionServer::check_csrf(const std::string &header_value) const {
    if (header_value.size() != csrf_token_.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < csrf_token_.size(); ++i) {
        diff |= static_cast<unsigned char>(header_value[i] ^ csrf_token_[i]);
    }
    return diff == 0;
}

bool CompanionServer::require_csrf(const httplib::Request &req, httplib::Response &res) const {
    if (check_csrf(req.get_header_value("X-CSRF-Token"))) {
        return true;
    }
    res.status = 403;
    res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                    "application/json; charset=utf-8");
    return false;
}

void CompanionServer::setup_routes() {
    server_->set_pre_routing_handler([this](const httplib::Request &req, httplib::Response &res) {
        if (req.method == "POST" || req.method == "DELETE") {
            if (!require_csrf(req, res)) {
                return httplib::Server::HandlerResponse::Handled;
            }
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    server_->Get("/", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        const std::string html = inject_csrf_meta(
            options_.index_html.empty()
                ? "<!doctype html><html><head></head><body>LUAW Aircraft Photos</body></html>"
                : options_.index_html,
            csrf_token_);
        res.set_header("Cache-Control", "no-store");
        res.set_content(html, "text/html; charset=utf-8");
    });

    server_->Get("/api/status", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_status_json(), "application/json; charset=utf-8");
    });

    server_->Post("/api/game-dir", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        try {
            json body = json::parse(req.body);
            if (!body.contains("game_dir") || !body["game_dir"].is_string()) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Missing 'game_dir' string."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            const std::string raw_dir = body["game_dir"].get<std::string>();
            const fs::path candidate = fs::u8path(raw_dir).lexically_normal();
            std::error_code ec;
            if (raw_dir.empty() || !fs::exists(candidate, ec) || !fs::is_directory(candidate, ec)) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Directory does not exist."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            {
                std::lock_guard<std::mutex> lk(state_mu_);
                manual_game_dir_ = candidate;
            }
            save_persisted_state();
            json out = json::parse(build_status_json());
            out["ok"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/auto-detect", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::optional<fs::path> detected;
        if (!options_.disable_auto_detect) {
            detected = auto_detect_luaw_game_dir();
        }
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            manual_game_dir_.clear();
            auto_game_dir_ = detected ? *detected : fs::path{};
        }
        save_persisted_state();
        json out = json::parse(build_status_json());
        out["ok"] = detected.has_value();
        if (!detected) {
            out["message"] = "Could not auto-detect Line Up and Wait in Steam libraries.";
        }
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/browse-game-dir", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        auto picked = browse_folder_dialog();
        if (!picked) {
            json out = json::parse(build_status_json());
            out["ok"] = true;
            out["cancelled"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
            return;
        }
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            manual_game_dir_ = *picked;
        }
        save_persisted_state();
        json out = json::parse(build_status_json());
        out["ok"] = true;
        out["cancelled"] = false;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/install", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act =
            install_or_reapply_dll(gd, options_.payload_dll, options_.payload_photos_dir);
        const PhotoSyncStatus ps = inspect_photo_sync_status(gd, options_.payload_photos_dir);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["backup_updated"] = act.backup_updated;
        out["photos_copied"] = act.photos_copied;
        out["photos_skipped"] = act.photos_skipped;
        out["config_created"] = act.config_created;
        out["photos_installed_count"] = ps.installed_count;
        out["photos_baseline_count"] = ps.baseline_count;
        out["photos_dir_exists"] = ps.photos_dir_exists;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        out["companion_version"] = LUAW_VERSION;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/restore", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act = restore_original_dll(gd, options_.payload_dll);
        const PhotoSyncStatus ps = inspect_photo_sync_status(gd, options_.payload_photos_dir);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["photos_installed_count"] = ps.installed_count;
        out["photos_baseline_count"] = ps.baseline_count;
        out["photos_dir_exists"] = ps.photos_dir_exists;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        out["companion_version"] = LUAW_VERSION;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/config", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_config_json(), "application/json; charset=utf-8");
    });

    server_->Post("/api/config", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        std::error_code ec;
        if (gd.empty() || !fs::exists(gd, ec) || !fs::is_directory(gd, ec)) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Game directory is not configured or does not exist."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        try {
            json body = req.body.empty() ? json::object() : json::parse(req.body);
            if (!body.is_object()) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Request body must be a JSON object."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }

            const fs::path cfg_path = gd / kConfigFileName;
            bool exists = false;
            json cfg = read_raw_config_object(cfg_path, exists);
            if (!cfg.contains("window_x") || !cfg["window_x"].is_number_integer()) {
                cfg["window_x"] = -1;
            }
            if (!cfg.contains("window_y") || !cfg["window_y"].is_number_integer()) {
                cfg["window_y"] = -1;
            }
            if (!cfg.contains("photos_dir") || !cfg["photos_dir"].is_string() ||
                trim_copy(cfg["photos_dir"].get<std::string>()).empty()) {
                cfg["photos_dir"] = kDefaultPhotosDir;
            }

            if (auto it = body.find("photos_dir"); it != body.end()) {
                if (!it->is_string()) {
                    res.status = 400;
                    res.set_content(json{{"ok", false}, {"error", "'photos_dir' must be a string."}}.dump(),
                                    "application/json; charset=utf-8");
                    return;
                }
                const std::string pdir = trim_copy(it->get<std::string>());
                if (pdir.empty()) {
                    res.status = 400;
                    res.set_content(json{{"ok", false}, {"error", "'photos_dir' cannot be empty."}}.dump(),
                                    "application/json; charset=utf-8");
                    return;
                }
                cfg["photos_dir"] = pdir;
            }

            if (body.value("reset_window_pos", false)) {
                cfg["window_x"] = -1;
                cfg["window_y"] = -1;
            }

            std::ofstream out_file(cfg_path, std::ios::binary | std::ios::trunc);
            if (!out_file) {
                res.status = 500;
                res.set_content(json{{"ok", false}, {"error", "Failed to write aircraft_photos.json."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            out_file << cfg.dump(2) << "\n";
            out_file.close();

            json out = json::parse(build_config_json());
            out["ok"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/open-photos-dir", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        std::error_code ec;
        if (gd.empty() || !fs::exists(gd, ec) || !fs::is_directory(gd, ec)) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Game directory is not configured or does not exist."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const fs::path resolved = resolve_effective_photos_dir(gd);
        if (resolved.empty() || !fs::exists(resolved, ec) || !fs::is_directory(resolved, ec)) {
            res.status = 400;
            res.set_content(json{{"ok", false},
                                 {"error", "Photo Library folder does not exist yet: " + resolved.u8string()}}
                                .dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const HINSTANCE hi = ShellExecuteW(
            nullptr, L"open", resolved.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        const bool ok = reinterpret_cast<intptr_t>(hi) > 32;
        res.status = ok ? 200 : 500;
        res.set_content(json{{"ok", ok}, {"resolved_photos_dir", resolved.u8string()}}.dump(),
                        "application/json; charset=utf-8");
    });

    server_->Get("/api/logs", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        int max_lines = 200;
        if (req.has_param("lines")) {
            try {
                max_lines = std::stoi(req.get_param_value("lines"));
            } catch (...) {
                max_lines = 200;
            }
        }
        max_lines = std::max(1, std::min(max_lines, 2000));

        std::string source;
        const fs::path gd = current_game_dir(source);
        const fs::path log_path = gd.empty() ? fs::path{} : (gd / kLogFileName);
        std::error_code ec;
        if (log_path.empty() || !fs::exists(log_path, ec) || !fs::is_regular_file(log_path, ec)) {
            res.set_content(json{
                {"ok", true},
                {"exists", false},
                {"log_path", log_path.u8string()},
                {"total_lines", 0},
                {"lines", json::array()},
                {"text", ""},
            }.dump(), "application/json; charset=utf-8");
            return;
        }

        std::ifstream in(log_path, std::ios::binary);
        std::deque<std::string> tail;
        size_t total_lines = 0;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            ++total_lines;
            tail.push_back(std::move(line));
            if (static_cast<int>(tail.size()) > max_lines) {
                tail.pop_front();
            }
        }

        json lines_arr = json::array();
        std::string joined;
        for (size_t i = 0; i < tail.size(); ++i) {
            if (i > 0) joined.push_back('\n');
            joined += tail[i];
            lines_arr.push_back(tail[i]);
        }

        res.set_content(json{
            {"ok", true},
            {"exists", true},
            {"log_path", log_path.u8string()},
            {"total_lines", total_lines},
            {"lines", std::move(lines_arr)},
            {"text", std::move(joined)},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/photos", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllInspectionResult ins = inspect_dll_status(gd, options_.payload_dll);
        const fs::path installed_dir = gd.empty() ? fs::path{} : resolve_effective_photos_dir(gd);
        std::error_code ec;
        const bool installed_dir_ok = !installed_dir.empty() &&
                                      fs::exists(installed_dir, ec) &&
                                      fs::is_directory(installed_dir, ec);
        const bool read_only = !installed_dir_ok ||
                               (ins.status != DllStatus::ProxyActive &&
                                ins.status != DllStatus::UpdateAvailable);
        json out = build_photo_catalog_json(installed_dir, options_.payload_photos_dir, read_only);
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/photos/image", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!req.has_param("file")) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Missing 'file' parameter."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const std::string filename = req.get_param_value("file");
        if (!is_safe_image_filename(filename)) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Invalid image filename."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const std::string src_param = req.has_param("source") ? req.get_param_value("source") : "installed";
        fs::path base_dir;
        if (src_param == "payload") {
            base_dir = options_.payload_photos_dir;
        } else if (src_param == "installed") {
            std::string source;
            const fs::path gd = current_game_dir(source);
            base_dir = gd.empty() ? fs::path{} : resolve_effective_photos_dir(gd);
        } else {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Invalid 'source' parameter."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }

        const auto safe_path = resolve_safe_image_path(base_dir, filename);
        if (!safe_path) {
            res.status = 404;
            res.set_content(json{{"ok", false}, {"error", "Image not found."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }

        std::ifstream in(*safe_path, std::ios::binary);
        if (!in) {
            res.status = 404;
            res.set_content(json{{"ok", false}, {"error", "Failed to read image."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        std::string data((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        res.set_header("Cache-Control", "no-store");
        res.set_content(data, image_content_type(filename));
    });

    server_->Post("/api/photos/upload", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        std::error_code ec;
        if (gd.empty() || !fs::exists(gd, ec) || !fs::is_directory(gd, ec)) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Game directory is not configured."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const fs::path installed_dir = resolve_effective_photos_dir(gd);

        std::string icao;
        std::string op;
        std::string filename_hint;
        std::string bytes;

        if (req.is_multipart_form_data()) {
            if (req.has_file("icao")) icao = req.get_file_value("icao").content;
            if (req.has_file("operator")) op = req.get_file_value("operator").content;
            if (req.has_file("file")) {
                const auto f = req.get_file_value("file");
                filename_hint = f.filename;
                bytes = f.content;
            }
            if (icao.empty() && req.has_param("icao")) icao = req.get_param_value("icao");
            if (op.empty() && req.has_param("operator")) op = req.get_param_value("operator");
            if (filename_hint.empty() && req.has_param("filename")) filename_hint = req.get_param_value("filename");
        } else {
            if (req.has_param("icao")) icao = req.get_param_value("icao");
            else icao = req.get_header_value("X-Photo-ICAO");
            if (req.has_param("operator")) op = req.get_param_value("operator");
            else op = req.get_header_value("X-Photo-Operator");
            if (req.has_param("filename")) filename_hint = req.get_param_value("filename");
            else filename_hint = req.get_header_value("X-Photo-Filename");
            bytes = req.body;
        }

        AttributionUpdate attr;
        attr.title = "";
        attr.artist = "";
        attr.license = "Custom (local file)";
        attr.source_url = "";
        attr.status = "user_upload";

        const PhotoSaveResult save = save_photo_asset(
            installed_dir, trim_copy(icao), trim_copy(op), trim_copy(filename_hint), bytes, attr);
        res.status = save.http_status;
        if (!save.ok) {
            res.set_content(json{{"ok", false}, {"error", save.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        res.set_content(json{
            {"ok", true},
            {"icao", save.icao},
            {"operator", save.operator_code},
            {"file", save.filename},
            {"is_override", save.is_override},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Delete("/api/photos/override", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const fs::path installed_dir = gd.empty() ? fs::path{} : resolve_effective_photos_dir(gd);
        const std::string icao = req.has_param("icao") ? req.get_param_value("icao") : "";
        const std::string op = req.has_param("operator") ? req.get_param_value("operator") : "";

        const PhotoDeleteResult del = delete_operator_override(installed_dir, trim_copy(icao), trim_copy(op));
        res.status = del.http_status;
        if (!del.ok) {
            res.set_content(json{{"ok", false}, {"error", del.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        res.set_content(json{
            {"ok", true},
            {"icao", del.icao},
            {"operator", del.operator_code},
            {"removed", del.removed_count},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/photos/reset-base", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const fs::path installed_dir = gd.empty() ? fs::path{} : resolve_effective_photos_dir(gd);
        std::string icao;
        try {
            json body = req.body.empty() ? json::object() : json::parse(req.body);
            if (body.is_object() && body.contains("icao") && body["icao"].is_string()) {
                icao = body["icao"].get<std::string>();
            }
        } catch (...) {
        }
        const PhotoResetResult rst = reset_base_photo(installed_dir, options_.payload_photos_dir, trim_copy(icao));
        res.status = rst.http_status;
        if (!rst.ok) {
            res.set_content(json{{"ok", false}, {"error", rst.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        res.set_content(json{
            {"ok", true},
            {"icao", rst.icao},
            {"file", rst.filename},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/photos/search", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        const std::string query = req.has_param("query") ? trim_copy(req.get_param_value("query")) : "";
        int offset = 0;
        if (req.has_param("offset")) {
            try {
                offset = std::max(0, std::stoi(req.get_param_value("offset")));
            } catch (...) {
                offset = 0;
            }
        }
        WikimediaClient client(options_.wikimedia_endpoint);
        const WikimediaSearchResult sr = client.search_candidates(query, offset, 3);
        res.status = sr.http_status;
        if (!sr.ok) {
            res.set_content(json{{"ok", false}, {"error", sr.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        json cands = json::array();
        for (const auto &c : sr.candidates) {
            cands.push_back(json{
                {"title", c.title},
                {"thumb_url", c.thumb_url},
                {"download_url", c.download_url},
                {"width", c.width},
                {"height", c.height},
                {"mime", c.mime},
                {"artist", c.artist},
                {"license", c.license},
                {"source_url", c.source_url},
            });
        }
        res.set_content(json{
            {"ok", true},
            {"query", sr.query},
            {"offset", sr.offset},
            {"next_offset", sr.next_offset},
            {"has_more", sr.has_more},
            {"candidates", std::move(cands)},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/photos/download", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        std::error_code ec;
        if (gd.empty() || !fs::exists(gd, ec) || !fs::is_directory(gd, ec)) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Game directory is not configured."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        const fs::path installed_dir = resolve_effective_photos_dir(gd);

        json body;
        try {
            body = json::parse(req.body);
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        if (!body.is_object()) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Request body must be a JSON object."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }

        const std::string icao = trim_copy(body.value("icao", ""));
        const std::string op = trim_copy(body.value("operator", ""));
        const std::string download_url = trim_copy(body.value("download_url", ""));
        if (icao.empty() || download_url.empty()) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", "Missing 'icao' or 'download_url'."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }

        WikimediaClient client(options_.wikimedia_endpoint);
        const WikimediaDownloadResult dl = client.download_image(download_url);
        if (!dl.ok) {
            res.status = dl.http_status;
            res.set_content(json{{"ok", false}, {"error", dl.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }

        AttributionUpdate attr;
        attr.title = body.value("title", "");
        attr.artist = body.value("artist", "");
        attr.license = body.value("license", "Wikimedia Commons");
        attr.source_url = body.value("source_url", "");
        attr.status = "wikimedia_custom";

        const PhotoSaveResult save = save_photo_asset(
            installed_dir, icao, op, "", dl.bytes, attr);
        res.status = save.http_status;
        if (!save.ok) {
            res.set_content(json{{"ok", false}, {"error", save.error}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        res.set_content(json{
            {"ok", true},
            {"icao", save.icao},
            {"operator", save.operator_code},
            {"file", save.filename},
            {"is_override", save.is_override},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/events", [this](const httplib::Request &, httplib::Response &res) {
        res.set_header("Cache-Control", "no-store");
        res.set_header("Connection", "keep-alive");

        struct ClientCounter {
            std::atomic<int> &active;
            explicit ClientCounter(std::atomic<int> &a) : active(a) {
                active.fetch_add(1, std::memory_order_relaxed);
            }
            ~ClientCounter() {
                active.fetch_sub(1, std::memory_order_relaxed);
            }
        };

        auto counter = std::make_shared<ClientCounter>(active_clients_);
        ever_connected_.store(true, std::memory_order_relaxed);
        record_activity();

        res.set_chunked_content_provider(
            "text/event-stream; charset=utf-8",
            [this, counter](size_t offset, httplib::DataSink &sink) {
                if (stop_requested_.load(std::memory_order_relaxed)) {
                    return false;
                }
                if (offset == 0) {
                    const std::string init = "event: connected\ndata: ok\n\n";
                    if (!sink.write(init.data(), init.size())) {
                        return false;
                    }
                    record_activity();
                    return true;
                }
                // Sleep in short slices so shutdown is responsive.
                for (int i = 0; i < 10; ++i) {
                    if (stop_requested_.load(std::memory_order_relaxed)) {
                        return false;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                const std::string ping = ": ping\n\n";
                if (!sink.write(ping.data(), ping.size())) {
                    return false;
                }
                record_activity();
                return true;
            },
            [this, counter](bool) {
                record_activity();
            });
    });

    server_->Post("/api/heartbeat", [this](const httplib::Request &req, httplib::Response &res) {
        if (!require_csrf(req, res)) return;
        ever_connected_.store(true, std::memory_order_relaxed);
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(json{{"ok", true}}.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/shutdown", [this](const httplib::Request &req, httplib::Response &res) {
        if (!require_csrf(req, res)) return;
        res.set_header("Cache-Control", "no-store");
        res.set_content(json{{"ok", true}}.dump(), "application/json; charset=utf-8");
        const int64_t deadline = steady_now_ns() +
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::milliseconds(40)).count();
        shutdown_at_ns_.store(deadline, std::memory_order_relaxed);
    });
}

bool CompanionServer::start() {
    if (running_.load(std::memory_order_relaxed)) return true;

    const int bound_port = server_->bind_to_any_port("127.0.0.1");
    if (bound_port <= 0) {
        return false;
    }

    port_.store(bound_port, std::memory_order_relaxed);
    stop_requested_.store(false, std::memory_order_relaxed);
    shutdown_at_ns_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(exit_mu_);
        exited_ = false;
    }

    listen_thread_ = std::thread([this]() {
        server_->listen_after_bind();
        running_.store(false, std::memory_order_relaxed);
        stop_requested_.store(true, std::memory_order_relaxed);
        if (options_.on_exit) {
            options_.on_exit();
        }
        {
            std::lock_guard<std::mutex> lk(exit_mu_);
            exited_ = true;
        }
        exit_cv_.notify_all();
    });

    watchdog_thread_ = std::thread([this]() {
        const int64_t timeout_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(options_.auto_exit_timeout)
                .count();
        while (!stop_requested_.load(std::memory_order_relaxed) &&
               running_.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            const int64_t now = steady_now_ns();
            const int64_t shutdown_at = shutdown_at_ns_.load(std::memory_order_relaxed);
            if (shutdown_at > 0 && now >= shutdown_at) {
                stop_requested_.store(true, std::memory_order_relaxed);
                server_->stop();
                break;
            }
            if (timeout_ns > 0 &&
                ever_connected_.load(std::memory_order_relaxed) &&
                active_clients_.load(std::memory_order_relaxed) == 0) {
                const int64_t elapsed = now - last_activity_ns_.load(std::memory_order_relaxed);
                if (elapsed >= timeout_ns) {
                    stop_requested_.store(true, std::memory_order_relaxed);
                    server_->stop();
                    break;
                }
            }
        }
    });

    return true;
}

void CompanionServer::wait_for_exit() {
    std::unique_lock<std::mutex> lk(exit_mu_);
    exit_cv_.wait(lk, [this]() { return exited_; });
    if (listen_thread_.joinable()) listen_thread_.join();
    if (watchdog_thread_.joinable()) watchdog_thread_.join();
}

void CompanionServer::stop() {
    stop_requested_.store(true, std::memory_order_relaxed);
    if (server_) {
        server_->stop();
    }
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }
    if (watchdog_thread_.joinable()) {
        watchdog_thread_.join();
    }
    running_.store(false, std::memory_order_relaxed);
}

} // namespace luaw
