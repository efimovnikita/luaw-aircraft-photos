#include "companion/api_routes.hpp"
#include "core/dll_inspector.hpp"
#include "core/photo_library.hpp"
#include "core/steam_locator.hpp"
#include "core/wikimedia_client.hpp"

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

struct TempDirGuard {
    fs::path path;
    explicit TempDirGuard(const std::string &tag) {
        auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("luaw_photos_test_" + tag + "_" + std::to_string(nonce));
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDirGuard() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_file_bytes(const fs::path &p, const std::string &content) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void test_steam_vdf_and_acf_parsing() {
    const std::string modern_vdf = R"(
"libraryfolders"
{
    "0"
    {
        "path"		"C:\\Program Files (x86)\\Steam"
    }
    "1"
    {
        "path"		"D:\\SteamLibrary"
    }
}
)";
    auto roots = luaw::parse_library_folders_vdf(modern_vdf);
    CHECK(roots.size() == 2);
    if (roots.size() == 2) {
        CHECK(roots[0] == fs::path(R"(C:\Program Files (x86)\Steam)"));
        CHECK(roots[1] == fs::path(R"(D:\SteamLibrary)"));
    }

    const std::string acf = R"(
"AppState"
{
    "appid"		"1234567"
    "name"		"Line Up and Wait"
    "installdir"		"Line Up and Wait"
}
)";
    auto info = luaw::parse_app_manifest_acf(acf);
    CHECK(info.has_value());
    if (info) {
        CHECK(info->appid == "1234567");
        CHECK(info->name == "Line Up and Wait");
        CHECK(info->installdir == "Line Up and Wait");
    }

    TempDirGuard tmp("steam");
    const fs::path lib = tmp.path / "Lib";
    const fs::path expected_game = lib / "steamapps" / "common" / "Line Up and Wait";
    fs::create_directories(expected_game);
    write_file_bytes(lib / "steamapps" / "appmanifest_1234567.acf", acf);

    auto found = luaw::find_game_in_library_folders({lib}, "Line Up and Wait");
    CHECK(found.has_value());
    if (found) {
        CHECK(fs::weakly_canonical(*found) == fs::weakly_canonical(expected_game));
    }
}

void test_dll_lifecycle_and_photo_sync_via_http() {
    TempDirGuard tmp("lifecycle");
    const fs::path game_dir = tmp.path / "game";
    const fs::path payload_dir = tmp.path / "payload";
    const fs::path payload_photos = payload_dir / "aircraft_photos";
    const fs::path local_app = tmp.path / "localappdata";
    fs::create_directories(game_dir);
    fs::create_directories(payload_photos);
    fs::create_directories(local_app);

    const fs::path orig_v1 = FIXTURE_ORIGINAL_V1;
    const fs::path orig_v2 = FIXTURE_ORIGINAL_V2;
    const fs::path mod_v100 = FIXTURE_MOD_V100;
    const fs::path mod_v110 = FIXTURE_MOD_V110;

    const std::string sha_orig_v1 = *luaw::compute_file_sha256(orig_v1);
    const std::string sha_orig_v2 = *luaw::compute_file_sha256(orig_v2);
    const std::string sha_mod_v100 = *luaw::compute_file_sha256(mod_v100);
    const std::string sha_mod_v110 = *luaw::compute_file_sha256(mod_v110);

    const fs::path target_dll = game_dir / luaw::kTargetDllName;
    const fs::path orig_dll = game_dir / luaw::kOrigDllName;
    const fs::path payload_dll = payload_dir / luaw::kTargetDllName;

    fs::copy_file(orig_v1, target_dll, fs::copy_options::overwrite_existing);
    fs::copy_file(mod_v100, payload_dll, fs::copy_options::overwrite_existing);

    // Seed payload photos (2 .jpg + attribution.json + preview.html which must NOT be copied)
    write_file_bytes(payload_photos / "A320.jpg", "PAYLOAD_A320");
    write_file_bytes(payload_photos / "B738.jpg", "PAYLOAD_B738");
    write_file_bytes(payload_photos / "attribution.json", R"({"A320":{"name":"Airbus A320"}})");
    write_file_bytes(payload_photos / "preview.html", "<html>preview</html>");

    luaw::CompanionOptions opts;
    opts.payload_dll = payload_dll;
    opts.payload_photos_dir = payload_photos;
    opts.local_app_data_override = local_app;
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());
    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdrs{{"X-CSRF-Token", server.csrf_token()}};

    // 1. Before setting game_dir -> game_dir_not_found
    {
        auto r = cli.Get("/api/status");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["game_dir_source"] == "none");
        CHECK(j["dll_status"] == "game_dir_not_found");
        CHECK(j["companion_version"] == LUAW_VERSION);
    }

    // 2. Set manual game_dir via POST /api/game-dir (persists companion_state.json)
    {
        json body{{"game_dir", game_dir.u8string()}};
        auto r = cli.Post("/api/game-dir", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["game_dir_source"] == "manual");
        CHECK(j["dll_status"] == "original_game_dll");
        CHECK(j["backup_exists"] == false);
        CHECK(j["photos_baseline_count"] == 2);
        CHECK(j["photos_installed_count"] == 0);
        CHECK(fs::exists(local_app / "luaw-aircraft-photos" / "companion_state.json"));
    }

    // 3. First install -> creates .orig.dll, copies mod_v100, syncs photos (no preview.html), creates aircraft_photos.json
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == true);
        CHECK(j["dll_status"] == "proxy_active");
        CHECK(j["installed_version"] == "1.0.0");
        CHECK(j["photos_installed_count"] == 2);
        CHECK(j["photos_baseline_count"] == 2);
        CHECK(j["photos_dir_exists"] == true);

        CHECK(fs::exists(orig_dll));
        CHECK(*luaw::compute_file_sha256(orig_dll) == sha_orig_v1);
        CHECK(*luaw::compute_file_sha256(target_dll) == sha_mod_v100);
        CHECK(fs::exists(game_dir / "aircraft_photos" / "A320.jpg"));
        CHECK(fs::exists(game_dir / "aircraft_photos" / "B738.jpg"));
        CHECK(fs::exists(game_dir / "aircraft_photos" / "attribution.json"));
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "preview.html"));
        CHECK(fs::exists(game_dir / "aircraft_photos.json"));
    }

    // 4. Customize a photo & config, then re-install -> preserves .orig.dll, custom photo, and config
    write_file_bytes(game_dir / "aircraft_photos" / "A320.jpg", "USER_CUSTOM_A320");
    write_file_bytes(game_dir / "aircraft_photos.json", R"({"window_x":42,"window_y":77,"photos_dir":"aircraft_photos"})");
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == false);
        CHECK(j["dll_status"] == "proxy_active");
        CHECK(*luaw::compute_file_sha256(orig_dll) == sha_orig_v1);
        CHECK(read_file_text(game_dir / "aircraft_photos" / "A320.jpg") == "USER_CUSTOM_A320");
        CHECK(read_file_text(game_dir / "aircraft_photos.json").find("42") != std::string::npos);
    }

    // 5. Simulate Steam update overwriting target with original_v2 -> OverwrittenBySteam -> Re-apply updates .orig.dll
    fs::copy_file(orig_v2, target_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Get("/api/status");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "overwritten_by_steam");
    }
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == true);
        CHECK(j["dll_status"] == "proxy_active");
        CHECK(*luaw::compute_file_sha256(orig_dll) == sha_orig_v2);
        CHECK(*luaw::compute_file_sha256(target_dll) == sha_mod_v100);
        CHECK(read_file_text(game_dir / "aircraft_photos" / "A320.jpg") == "USER_CUSTOM_A320");
    }

    // 6. Newer payload mod_v110 -> UpdateAvailable -> Install upgrades to 1.1.0
    fs::copy_file(mod_v110, payload_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Get("/api/status");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "update_available");
        CHECK(j["payload_version"] == "1.1.0");
    }
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == false);
        CHECK(j["dll_status"] == "proxy_active");
        CHECK(*luaw::compute_file_sha256(target_dll) == sha_mod_v110);
        CHECK(*luaw::compute_file_sha256(orig_dll) == sha_orig_v2);
    }

    // 7. BrokenMissingOrig: remove .orig.dll while proxy is installed -> status is broken_missing_orig and install is blocked
    fs::remove(orig_dll);
    {
        auto r = cli.Get("/api/status");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "broken_missing_orig");
    }
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 400);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == false);
        CHECK(j["message"].get<std::string>().find("Verify integrity") != std::string::npos);
    }

    // 8. Restore .orig.dll back and test POST /api/restore (removes .orig.dll, preserves photos and config)
    fs::copy_file(orig_v2, orig_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Post("/api/restore", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["dll_status"] == "original_game_dll");
        CHECK(j["backup_exists"] == false);
        CHECK(!fs::exists(orig_dll));
        CHECK(*luaw::compute_file_sha256(target_dll) == sha_orig_v2);
        CHECK(read_file_text(game_dir / "aircraft_photos" / "A320.jpg") == "USER_CUSTOM_A320");
        CHECK(fs::exists(game_dir / "aircraft_photos.json"));
    }

    server.stop();
}

void test_config_open_dir_and_logs() {
    TempDirGuard tmp("cfg_logs");
    const fs::path game_dir = tmp.path / "game";
    fs::create_directories(game_dir);

    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());
    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdrs{{"X-CSRF-Token", server.csrf_token()}};

    // 1. GET /api/config returns defaults when aircraft_photos.json is missing
    {
        auto r = cli.Get("/api/config");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["window_x"] == -1);
        CHECK(j["window_y"] == -1);
        CHECK(j["photos_dir"] == "aircraft_photos");
        CHECK(j["exists"] == false);
        CHECK(j["resolved_photos_dir"] == (game_dir / "aircraft_photos").lexically_normal().u8string());
    }

    // 2. POST /api/config saves custom photos_dir and preserves existing window coords
    write_file_bytes(game_dir / "aircraft_photos.json",
                     R"({"window_x":120,"window_y":240,"photos_dir":"aircraft_photos"})");
    {
        json body{{"photos_dir", "custom_photos"}};
        auto r = cli.Post("/api/config", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["window_x"] == 120);
        CHECK(j["window_y"] == 240);
        CHECK(j["photos_dir"] == "custom_photos");
        CHECK(j["exists"] == true);
        CHECK(j["resolved_photos_dir"] == (game_dir / "custom_photos").lexically_normal().u8string());

        auto saved = json::parse(read_file_text(game_dir / "aircraft_photos.json"));
        CHECK(saved["window_x"] == 120);
        CHECK(saved["window_y"] == 240);
        CHECK(saved["photos_dir"] == "custom_photos");
    }

    // 3. POST /api/config with reset_window_pos:true sets window_x=-1, window_y=-1
    {
        json body{{"reset_window_pos", true}};
        auto r = cli.Post("/api/config", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["window_x"] == -1);
        CHECK(j["window_y"] == -1);
        CHECK(j["photos_dir"] == "custom_photos");

        auto saved = json::parse(read_file_text(game_dir / "aircraft_photos.json"));
        CHECK(saved["window_x"] == -1);
        CHECK(saved["window_y"] == -1);
        CHECK(saved["photos_dir"] == "custom_photos");
    }

    // 4. POST /api/config rejects empty photos_dir
    {
        json body{{"photos_dir", "   "}};
        auto r = cli.Post("/api/config", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 400);
    }

    // 5. POST /api/open-photos-dir returns clear error when folder does not exist yet
    {
        auto r = cli.Post("/api/open-photos-dir", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 400);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == false);
        CHECK(j.contains("error"));
    }

    // 6. GET /api/logs when log file is missing
    {
        auto r = cli.Get("/api/logs");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["exists"] == false);
        CHECK(j["total_lines"] == 0);
        CHECK(j["lines"].is_array() && j["lines"].empty());
    }

    // 7. GET /api/logs returns last N lines (tail)
    {
        std::string content;
        for (int i = 1; i <= 250; ++i) {
            content += "line " + std::to_string(i) + "\n";
        }
        write_file_bytes(game_dir / "aircraft_photos.log", content);

        auto r_default = cli.Get("/api/logs");
        CHECK(r_default != nullptr && r_default->status == 200);
        auto jd = json::parse(r_default->body);
        CHECK(jd["exists"] == true);
        CHECK(jd["total_lines"] == 250);
        CHECK(jd["lines"].size() == 200);
        CHECK(jd["lines"][0] == "line 51");
        CHECK(jd["lines"][199] == "line 250");

        auto r_tail = cli.Get("/api/logs?lines=5");
        CHECK(r_tail != nullptr && r_tail->status == 200);
        auto jt = json::parse(r_tail->body);
        CHECK(jt["lines"].size() == 5);
        CHECK(jt["lines"][0] == "line 246");
        CHECK(jt["lines"][4] == "line 250");
    }

    server.stop();
}

std::string make_fake_jpeg(const std::string &payload = "jpegdata") {
    return std::string("\xFF\xD8\xFF\xE0", 4) + payload;
}

std::string make_fake_png(const std::string &payload = "pngdata") {
    return std::string("\x89PNG\r\n\x1A\n", 8) + payload;
}

std::string make_fake_webp(const std::string &payload = "webpdata") {
    return std::string("RIFF\x24\x00\x00\x00WEBP", 12) + payload;
}

void test_photo_manager_local_crud() {
    TempDirGuard tmp("photo_mgr");
    const fs::path game_dir = tmp.path / "game";
    const fs::path payload_dir = tmp.path / "payload";
    const fs::path payload_photos = payload_dir / "aircraft_photos";
    const fs::path local_app = tmp.path / "localappdata";
    fs::create_directories(game_dir);
    fs::create_directories(payload_photos);
    fs::create_directories(local_app);

    const fs::path target_dll = game_dir / luaw::kTargetDllName;
    const fs::path payload_dll = payload_dir / luaw::kTargetDllName;
    fs::copy_file(FIXTURE_ORIGINAL_V1, target_dll, fs::copy_options::overwrite_existing);
    fs::copy_file(FIXTURE_MOD_V100, payload_dll, fs::copy_options::overwrite_existing);

    const std::string orig_a320 = make_fake_jpeg("ORIG_A320");
    const std::string orig_b738 = make_fake_jpeg("ORIG_B738");
    write_file_bytes(payload_photos / "A320.jpg", orig_a320);
    write_file_bytes(payload_photos / "B738.jpg", orig_b738);
    write_file_bytes(payload_photos / "attribution.json",
                     R"({"A320":{"name":"Airbus A320","file":"A320.jpg","artist":"Hugo","license":"CC BY-SA 4.0","source_url":"https://example.com/a320","status":"downloaded"},"B738":{"name":"Boeing 737-800","file":"B738.jpg","artist":"Bob","license":"CC0","source_url":"https://example.com/b738","status":"downloaded"}})");
    write_file_bytes(tmp.path / "secret.txt", "TOP_SECRET");

    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.payload_dll = payload_dll;
    opts.payload_photos_dir = payload_photos;
    opts.local_app_data_override = local_app;
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());
    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdrs{{"X-CSRF-Token", server.csrf_token()}};

    // 1. Before install: read_only = true, preview served from payload
    {
        auto r = cli.Get("/api/photos");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["read_only"] == true);
        CHECK(j["count"] == 2);
        CHECK(j["types"][0]["icao"] == "A320");
        CHECK(j["types"][0]["base_source"] == "payload");
        CHECK(j["types"][0]["base_file"] == "A320.jpg");

        auto img = cli.Get("/api/photos/image?file=A320.jpg&source=payload");
        CHECK(img != nullptr && img->status == 200);
        CHECK(img->get_header_value("Content-Type") == "image/jpeg");
        CHECK(img->body == orig_a320);
    }

    // 2. Path traversal attempts rejected with 400
    {
        CHECK(cli.Get("/api/photos/image?file=../secret.txt&source=payload")->status == 400);
        CHECK(cli.Get("/api/photos/image?file=..%5Csecret.txt&source=payload")->status == 400);
        CHECK(cli.Get("/api/photos/image?file=sub/A320.jpg&source=payload")->status == 400);
    }

    // 3. Install mod -> read_only becomes false
    {
        auto r = cli.Post("/api/install", hdrs, "{}", "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto p = cli.Get("/api/photos");
        CHECK(p != nullptr && p->status == 200);
        auto j = json::parse(p->body);
        CHECK(j["read_only"] == false);
        CHECK(j["types"][0]["base_source"] == "installed");
    }

    // 4. Reject fake extension (JPEG bytes with .png), bad magic bytes, forbidden tokens, and >10 MB
    {
        auto r_fake = cli.Post("/api/photos/upload?icao=A320&filename=bad.png",
                               hdrs, make_fake_jpeg(), "application/octet-stream");
        CHECK(r_fake != nullptr && r_fake->status == 400);

        auto r_bad = cli.Post("/api/photos/upload?icao=A320&filename=bad.jpg",
                              hdrs, "NOT_AN_IMAGE", "application/octet-stream");
        CHECK(r_bad != nullptr && r_bad->status == 400);

        auto r_tok = cli.Post("/api/photos/upload?icao=A320&operator=DL_H&filename=ok.jpg",
                              hdrs, make_fake_jpeg(), "application/octet-stream");
        CHECK(r_tok != nullptr && r_tok->status == 400);

        std::string too_big = make_fake_jpeg();
        too_big.resize(luaw::kMaxPhotoSizeBytes + 1, 'X');
        auto r_big = cli.Post("/api/photos/upload?icao=A320&filename=big.jpg",
                              hdrs, too_big, "application/octet-stream");
        CHECK(r_big != nullptr && r_big->status == 413);
    }

    // 5. Replace base A320.jpg with A320.png -> old A320.jpg removed, attribution updated (name preserved)
    const std::string custom_png = make_fake_png("CUSTOM_A320_PNG");
    {
        auto r = cli.Post("/api/photos/upload?icao=a320&filename=myplane.png",
                          hdrs, custom_png, "application/octet-stream");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["icao"] == "A320");
        CHECK(j["file"] == "A320.png");
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "A320.jpg"));
        CHECK(fs::exists(game_dir / "aircraft_photos" / "A320.png"));

        auto attr = json::parse(read_file_text(game_dir / "aircraft_photos" / "attribution.json"));
        CHECK(attr["A320"]["name"] == "Airbus A320");
        CHECK(attr["A320"]["file"] == "A320.png");
        CHECK(attr["A320"]["status"] == "user_upload");
        CHECK(attr["A320"]["license"] == "Custom (local file)");
        CHECK(attr["A320"]["artist"] == "");

        auto img = cli.Get("/api/photos/image?file=A320.png&source=installed");
        CHECK(img != nullptr && img->status == 200);
        CHECK(img->get_header_value("Content-Type") == "image/png");
        CHECK(img->body == custom_png);
    }

    // 6. Add Operator Override A320_DLH.webp via multipart/form-data, then replace with A320_DLH.jpg
    {
        httplib::MultipartFormDataItems items = {
            {"icao", "a320", "", ""},
            {"operator", "dlh", "", ""},
            {"file", make_fake_webp("DLH_WEBP"), "livery.webp", "image/webp"},
        };
        auto r1 = cli.Post("/api/photos/upload", hdrs, items);
        CHECK(r1 != nullptr && r1->status == 200);
        CHECK(fs::exists(game_dir / "aircraft_photos" / "A320_DLH.webp"));

        auto r2 = cli.Post("/api/photos/upload?icao=A320&operator=DLH&filename=livery.jpg",
                           hdrs, make_fake_jpeg("DLH_JPG"), "application/octet-stream");
        CHECK(r2 != nullptr && r2->status == 200);
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "A320_DLH.webp"));
        CHECK(fs::exists(game_dir / "aircraft_photos" / "A320_DLH.jpg"));

        auto p = cli.Get("/api/photos");
        auto j = json::parse(p->body);
        CHECK(j["types"][0]["is_custom_base"] == true);
        CHECK(j["types"][0]["overrides"].size() == 1);
        CHECK(j["types"][0]["overrides"][0]["operator"] == "DLH");
        CHECK(j["types"][0]["overrides"][0]["file"] == "A320_DLH.jpg");
    }

    // 7. DELETE /api/photos/override
    {
        auto d1 = cli.Delete("/api/photos/override?icao=A320&operator=DLH", hdrs);
        CHECK(d1 != nullptr && d1->status == 200);
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "A320_DLH.jpg"));

        auto d2 = cli.Delete("/api/photos/override?icao=A320&operator=DLH", hdrs);
        CHECK(d2 != nullptr && d2->status == 404);
    }

    // 8. POST /api/photos/reset-base restores A320.jpg and attribution.json entry from payload
    {
        json body{{"icao", "A320"}};
        auto r = cli.Post("/api/photos/reset-base", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["file"] == "A320.jpg");
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "A320.png"));
        CHECK(read_file_text(game_dir / "aircraft_photos" / "A320.jpg") == orig_a320);

        auto attr = json::parse(read_file_text(game_dir / "aircraft_photos" / "attribution.json"));
        CHECK(attr["A320"]["status"] == "downloaded");
        CHECK(attr["A320"]["artist"] == "Hugo");
        CHECK(attr["A320"]["license"] == "CC BY-SA 4.0");
    }

    server.stop();
}

void test_wikimedia_search_and_download_mock() {
    TempDirGuard tmp("wikimedia");
    const fs::path game_dir = tmp.path / "game";
    const fs::path payload_dir = tmp.path / "payload";
    const fs::path payload_photos = payload_dir / "aircraft_photos";
    const fs::path local_app = tmp.path / "localappdata";
    fs::create_directories(game_dir);
    fs::create_directories(payload_photos);
    fs::create_directories(local_app);

    fs::copy_file(FIXTURE_ORIGINAL_V1, game_dir / luaw::kTargetDllName, fs::copy_options::overwrite_existing);
    fs::copy_file(FIXTURE_MOD_V100, payload_dir / luaw::kTargetDllName, fs::copy_options::overwrite_existing);
    write_file_bytes(payload_photos / "A320.jpg", make_fake_jpeg("ORIG_A320"));
    write_file_bytes(payload_photos / "attribution.json",
                     R"({"A320":{"name":"Airbus A320","file":"A320.jpg","artist":"Orig","license":"CC0","source_url":"","status":"downloaded"}})");

    // Start local mock Wikimedia server
    httplib::Server mock_wiki;
    const int mock_port = mock_wiki.bind_to_any_port("127.0.0.1");
    CHECK(mock_port > 0);
    const std::string base_url = "http://127.0.0.1:" + std::to_string(mock_port);

    const std::string ok_png = make_fake_png("WIKI_A320_PNG");
    std::string big_jpg = make_fake_jpeg();
    big_jpg.resize(luaw::kMaxPhotoSizeBytes + 4096, 'Z');

    mock_wiki.Get("/w/api.php", [base_url](const httplib::Request &req, httplib::Response &res) {
        const std::string offset = req.has_param("gsroffset") ? req.get_param_value("gsroffset") : "0";
        if (offset == "0") {
            json resp = {
                {"continue", {{"gsroffset", 12}}},
                {"query", {{"pages", {
                    // Filtered out: vertical
                    {"1", {{"index", 1}, {"title", "File:Vertical.jpg"}, {"imageinfo", json::array({{
                        {"mime", "image/jpeg"}, {"width", 600}, {"height", 900},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                    // Filtered out: too small
                    {"2", {{"index", 2}, {"title", "File:Tiny.jpg"}, {"imageinfo", json::array({{
                        {"mime", "image/jpeg"}, {"width", 300}, {"height", 200},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                    // Filtered out: SVG / diagram
                    {"3", {{"index", 3}, {"title", "File:A320_diagram.svg"}, {"imageinfo", json::array({{
                        {"mime", "image/svg+xml"}, {"width", 1200}, {"height", 800},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                    // Valid #1
                    {"4", {{"index", 4}, {"title", "File:A320_1.png"}, {"imageinfo", json::array({{
                        {"mime", "image/png"}, {"width", 1200}, {"height", 800},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"},
                        {"descriptionurl", "https://commons.wikimedia.org/wiki/File:A320_1.png"},
                        {"extmetadata", {
                            {"Artist", {{"value", "<a href=\"#\">Jane Spotter</a>"}}},
                            {"LicenseShortName", {{"value", "CC BY-SA 4.0"}}}
                        }}
                    }})}}},
                    // Valid #2
                    {"5", {{"index", 5}, {"title", "File:A320_2.jpg"}, {"imageinfo", json::array({{
                        {"mime", "image/jpeg"}, {"width", 1024}, {"height", 680},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                    // Valid #3
                    {"6", {{"index", 6}, {"title", "File:A320_3.webp"}, {"imageinfo", json::array({{
                        {"mime", "image/webp"}, {"width", 1600}, {"height", 900},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                    // Valid #4 (should NOT appear in limit=3)
                    {"7", {{"index", 7}, {"title", "File:A320_4.jpg"}, {"imageinfo", json::array({{
                        {"mime", "image/jpeg"}, {"width", 1280}, {"height", 720},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                }}}}
            };
            res.set_content(resp.dump(), "application/json");
        } else {
            json resp = {
                {"query", {{"pages", {
                    {"8", {{"index", 1}, {"title", "File:A320_page2.jpg"}, {"imageinfo", json::array({{
                        {"mime", "image/jpeg"}, {"width", 1200}, {"height", 800},
                        {"url", base_url + "/img/ok.png"}, {"thumburl", base_url + "/img/ok.png"}
                    }})}}},
                }}}}
            };
            res.set_content(resp.dump(), "application/json");
        }
    });

    mock_wiki.Get("/img/ok.png", [ok_png](const httplib::Request &, httplib::Response &res) {
        res.set_content(ok_png, "image/png");
    });
    mock_wiki.Get("/img/bad.jpg", [](const httplib::Request &, httplib::Response &res) {
        res.set_content("NOT_IMAGE_BYTES", "image/jpeg");
    });
    mock_wiki.Get("/img/big.jpg", [big_jpg](const httplib::Request &, httplib::Response &res) {
        res.set_content(big_jpg, "image/jpeg");
    });

    std::thread mock_thread([&mock_wiki]() { mock_wiki.listen_after_bind(); });

    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.payload_dll = payload_dir / luaw::kTargetDllName;
    opts.payload_photos_dir = payload_photos;
    opts.local_app_data_override = local_app;
    opts.disable_auto_detect = true;
    opts.wikimedia_endpoint.use_tls = false;
    opts.wikimedia_endpoint.host = "127.0.0.1";
    opts.wikimedia_endpoint.port = mock_port;
    opts.wikimedia_endpoint.api_path = "/w/api.php";
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(std::move(opts));
    CHECK(server.start());
    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(10, 0);
    httplib::Headers hdrs{{"X-CSRF-Token", server.csrf_token()}};

    CHECK(cli.Post("/api/install", hdrs, "{}", "application/json")->status == 200);

    // 1. Search filters out vertical/tiny/SVG and returns exactly 3 horizontal candidates + pagination
    int next_offset = 0;
    {
        auto r = cli.Get("/api/photos/search?query=Airbus%20A320&offset=0");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["candidates"].size() == 3);
        CHECK(j["has_more"] == true);
        next_offset = j["next_offset"].get<int>();
        CHECK(next_offset == 12);
        CHECK(j["candidates"][0]["title"] == "File:A320_1.png");
        CHECK(j["candidates"][0]["artist"] == "Jane Spotter");
        CHECK(j["candidates"][0]["license"] == "CC BY-SA 4.0");
        CHECK(j["candidates"][1]["title"] == "File:A320_2.jpg");
        CHECK(j["candidates"][2]["title"] == "File:A320_3.webp");
    }

    // 2. Pagination offset=12
    {
        auto r = cli.Get("/api/photos/search?query=Airbus%20A320&offset=" + std::to_string(next_offset));
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["has_more"] == false);
        CHECK(j["candidates"].size() == 1);
        CHECK(j["candidates"][0]["title"] == "File:A320_page2.jpg");
    }

    // 3. Reject untrusted host, corrupt bytes, and >10 MB
    {
        json evil{{"icao", "A320"}, {"download_url", "https://evil.example.com/x.jpg"}};
        CHECK(cli.Post("/api/photos/download", hdrs, evil.dump(), "application/json")->status == 400);

        json bad{{"icao", "A320"}, {"download_url", base_url + "/img/bad.jpg"}};
        CHECK(cli.Post("/api/photos/download", hdrs, bad.dump(), "application/json")->status == 400);

        json big{{"icao", "A320"}, {"download_url", base_url + "/img/big.jpg"}};
        CHECK(cli.Post("/api/photos/download", hdrs, big.dump(), "application/json")->status == 413);
    }

    // 4. Download valid image as base A320 -> replaces A320.jpg with A320.png and updates attribution.json
    {
        json body{
            {"icao", "A320"},
            {"download_url", base_url + "/img/ok.png"},
            {"title", "File:A320_1.png"},
            {"artist", "Jane Spotter"},
            {"license", "CC BY-SA 4.0"},
            {"source_url", "https://commons.wikimedia.org/wiki/File:A320_1.png"},
        };
        auto r = cli.Post("/api/photos/download", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["file"] == "A320.png");
        CHECK(!fs::exists(game_dir / "aircraft_photos" / "A320.jpg"));
        CHECK(read_file_text(game_dir / "aircraft_photos" / "A320.png") == ok_png);

        auto attr = json::parse(read_file_text(game_dir / "aircraft_photos" / "attribution.json"));
        CHECK(attr["A320"]["name"] == "Airbus A320");
        CHECK(attr["A320"]["file"] == "A320.png");
        CHECK(attr["A320"]["artist"] == "Jane Spotter");
        CHECK(attr["A320"]["license"] == "CC BY-SA 4.0");
        CHECK(attr["A320"]["status"] == "wikimedia_custom");
        CHECK(attr["A320"]["source_url"] == "https://commons.wikimedia.org/wiki/File:A320_1.png");
    }

    // 5. Download valid image as Operator Override A320_AFR.png
    {
        json body{
            {"icao", "A320"},
            {"operator", "AFR"},
            {"download_url", base_url + "/img/ok.png"},
        };
        auto r = cli.Post("/api/photos/download", hdrs, body.dump(), "application/json");
        CHECK(r != nullptr && r->status == 200);
        CHECK(fs::exists(game_dir / "aircraft_photos" / "A320_AFR.png"));
    }

    server.stop();
    mock_wiki.stop();
    if (mock_thread.joinable()) mock_thread.join();
}

} // namespace

int main() {
    test_get_index_and_csrf_injection();
    test_csrf_rejection_and_heartbeat_and_shutdown();
    test_sse_and_auto_exit_watchdog();
    test_heartbeat_triggers_auto_exit();
    test_resolve_companion_data_dir();
    test_steam_vdf_and_acf_parsing();
    test_dll_lifecycle_and_photo_sync_via_http();
    test_config_open_dir_and_logs();
    test_photo_manager_local_crud();
    test_wikimedia_search_and_download_mock();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) failed.\n";
        return 1;
    }
    std::cout << "All test_companion checks passed.\n";
    return 0;
}
