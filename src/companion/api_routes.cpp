#include "companion/api_routes.hpp"

#include "core/dll_inspector.hpp"
#include "core/steam_locator.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <shobjidl.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <random>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr const wchar_t *kCompanionDataSubdir = L"luaw-aircraft-photos";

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
