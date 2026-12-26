#include "companion/api_routes.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool cond, const char *expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

std::string read_file_text(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

std::string extract_csrf_meta(const std::string &html) {
    const std::string prefix = "<meta name=\"csrf-token\" content=\"";
    auto start = html.find(prefix);
    if (start == std::string::npos) return {};
    start += prefix.size();
    auto end = html.find('"', start);
    if (end == std::string::npos) return {};
    return html.substr(start, end - start);
}

void test_get_index_and_csrf_injection() {
    luaw::CompanionOptions opts;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.index_html = read_file_text(COMPANION_INDEX_HTML_PATH);
    CHECK(!opts.index_html.empty());

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());
    CHECK(server.is_running());
    CHECK(server.port() > 0);
    CHECK(server.url() == "http://127.0.0.1:" + std::to_string(server.port()) + "/");
    CHECK(server.csrf_token().size() == 32);

    httplib::Client cli("127.0.0.1", server.port());
    auto res = cli.Get("/");
    CHECK(res != nullptr);
    if (res) {
        CHECK(res->status == 200);
        const std::string ct = res->get_header_value("Content-Type");
        CHECK(ct.find("text/html") != std::string::npos);
        const std::string token = extract_csrf_meta(res->body);
        CHECK(!token.empty());
        CHECK(token == server.csrf_token());
    }

    server.stop();
    CHECK(!server.is_running());
}

void test_csrf_rejection_and_heartbeat_and_shutdown() {
    luaw::CompanionOptions opts;
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(3, 0);

    // POST without CSRF token -> 403
    auto hb_no_csrf = cli.Post("/api/heartbeat", "", "application/json");
    CHECK(hb_no_csrf != nullptr);
    if (hb_no_csrf) {
        CHECK(hb_no_csrf->status == 403);
    }

    // POST with wrong CSRF token -> 403
    httplib::Headers bad_headers{{"X-CSRF-Token", "deadbeef"}};
    auto hb_bad_csrf = cli.Post("/api/heartbeat", bad_headers, "", "application/json");
    CHECK(hb_bad_csrf != nullptr);
    if (hb_bad_csrf) {
        CHECK(hb_bad_csrf->status == 403);
    }

    // DELETE without CSRF token -> 403 (even on unmapped route via pre-routing guard)
    auto del_no_csrf = cli.Delete("/api/anything");
    CHECK(del_no_csrf != nullptr);
    if (del_no_csrf) {
        CHECK(del_no_csrf->status == 403);
    }

    // POST /api/shutdown without CSRF token -> 403 and server stays running
    auto sd_no_csrf = cli.Post("/api/shutdown", "", "application/json");
    CHECK(sd_no_csrf != nullptr);
    if (sd_no_csrf) {
        CHECK(sd_no_csrf->status == 403);
    }
    CHECK(server.is_running());

    // POST /api/heartbeat with valid CSRF token -> 200 ok:true
    httplib::Headers good_headers{{"X-CSRF-Token", server.csrf_token()}};
    auto hb_ok = cli.Post("/api/heartbeat", good_headers, "", "application/json");
    CHECK(hb_ok != nullptr);
    if (hb_ok) {
        CHECK(hb_ok->status == 200);
        auto j = json::parse(hb_ok->body, nullptr, false);
        CHECK(!j.is_discarded());
        CHECK(j.value("ok", false) == true);
    }

    // POST /api/shutdown with valid CSRF token -> 200 and exits cleanly
    auto sd_ok = cli.Post("/api/shutdown", good_headers, "", "application/json");
    CHECK(sd_ok != nullptr);
    if (sd_ok) {
        CHECK(sd_ok->status == 200);
        auto j = json::parse(sd_ok->body, nullptr, false);
        CHECK(!j.is_discarded());
        CHECK(j.value("ok", false) == true);
    }

    server.wait_for_exit();
    CHECK(!server.is_running());
}

void test_sse_and_auto_exit_watchdog() {
    std::atomic<bool> on_exit_called{false};

    luaw::CompanionOptions opts;
    opts.auto_exit_timeout = std::chrono::milliseconds(250);
    opts.on_exit = [&on_exit_called]() {
        on_exit_called.store(true, std::memory_order_relaxed);
    };

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());

    std::atomic<bool> got_connected{false};
    {
        httplib::Client cli("127.0.0.1", server.port());
        cli.set_read_timeout(2, 0);
        auto res = cli.Get(
            "/api/events",
            [&got_connected](const char *data, size_t data_length) {
                std::string chunk(data, data_length);
                if (chunk.find("event: connected") != std::string::npos) {
                    got_connected.store(true, std::memory_order_relaxed);
                    // Disconnect immediately after receiving the initial event.
                    return false;
                }
                return true;
            });
        (void)res;
    }

    CHECK(got_connected.load(std::memory_order_relaxed));

    const auto t0 = std::chrono::steady_clock::now();
    server.wait_for_exit();
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0)
            .count();

    CHECK(!server.is_running());
    CHECK(on_exit_called.load(std::memory_order_relaxed));
    CHECK(elapsed_ms >= 150 && elapsed_ms < 3000);
}

void test_heartbeat_triggers_auto_exit() {
    luaw::CompanionOptions opts;
    opts.auto_exit_timeout = std::chrono::milliseconds(250);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers good_headers{{"X-CSRF-Token", server.csrf_token()}};
    auto hb = cli.Post("/api/heartbeat", good_headers, "", "application/json");
    CHECK(hb != nullptr && hb->status == 200);

    const auto t0 = std::chrono::steady_clock::now();
    server.wait_for_exit();
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0)
            .count();

    CHECK(!server.is_running());
    CHECK(elapsed_ms >= 150 && elapsed_ms < 3000);
}

void test_resolve_companion_data_dir() {
    const fs::path base = fs::temp_directory_path() / "luaw_test_localappdata";
    const fs::path resolved = luaw::resolve_companion_data_dir(base);
    CHECK(resolved == base / L"luaw-aircraft-photos");
}

} // namespace

int main() {
    test_get_index_and_csrf_injection();
    test_csrf_rejection_and_heartbeat_and_shutdown();
    test_sse_and_auto_exit_watchdog();
    test_heartbeat_triggers_auto_exit();
    test_resolve_companion_data_dir();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) failed.\n";
        return 1;
    }
    std::cout << "All test_companion checks passed.\n";
    return 0;
}
