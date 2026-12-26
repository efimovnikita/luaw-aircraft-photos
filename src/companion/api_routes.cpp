#include "companion/api_routes.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdint>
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
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
    setup_routes();
}

CompanionServer::~CompanionServer() {
    stop();
}

std::string CompanionServer::url() const {
    return "http://127.0.0.1:" + std::to_string(port_.load(std::memory_order_relaxed)) + "/";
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
