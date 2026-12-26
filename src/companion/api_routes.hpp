#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace httplib {
struct Request;
struct Response;
class Server;
}

namespace luaw {

struct CompanionOptions {
    // Optional fixed CSRF token (if empty, a cryptographically random hex token is generated).
    std::string csrf_token;
    // Auto-exit grace period after the last client disconnects.
    std::chrono::milliseconds auto_exit_timeout{7000};
    // Optional override HTML for GET /.
    std::string index_html;
    // Optional callback invoked when the server exits.
    std::function<void()> on_exit;
};

class CompanionServer {
public:
    explicit CompanionServer(CompanionOptions options = {});
    ~CompanionServer();

    CompanionServer(const CompanionServer &) = delete;
    CompanionServer &operator=(const CompanionServer &) = delete;

    // Bind strictly to 127.0.0.1 on an ephemeral port and start listening in background threads.
    bool start();

    // Wait until the server stops (via auto-exit watchdog, /api/shutdown, or stop()).
    void wait_for_exit();

    // Request graceful stop and join background threads.
    void stop();

    bool is_running() const { return running_.load(std::memory_order_relaxed); }
    int port() const { return port_.load(std::memory_order_relaxed); }
    std::string url() const;
    const std::string &csrf_token() const { return csrf_token_; }

private:
    void setup_routes();
    void record_activity();
    bool check_csrf(const std::string &header_value) const;
    bool require_csrf(const httplib::Request &req, httplib::Response &res) const;

    CompanionOptions options_;
    std::string csrf_token_;
    std::unique_ptr<httplib::Server> server_;

    std::atomic<int> port_{0};
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<int64_t> shutdown_at_ns_{0};
    std::atomic<bool> ever_connected_{false};
    std::atomic<int> active_clients_{0};
    std::atomic<int64_t> last_activity_ns_{0};

    std::mutex exit_mu_;
    std::condition_variable exit_cv_;
    bool exited_ = false;

    std::thread listen_thread_;
    std::thread watchdog_thread_;
};

// Generate a random 128-bit hex token for CSRF/session protection.
std::string generate_csrf_token();

// Resolve %LOCALAPPDATA%\luaw-aircraft-photos (or override_local_app_data\luaw-aircraft-photos).
std::filesystem::path resolve_companion_data_dir(
    const std::filesystem::path &override_local_app_data = {});

} // namespace luaw
