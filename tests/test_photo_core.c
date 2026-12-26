#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/photo_core.h"

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_tests_failed++; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int _before = g_tests_failed; \
    g_tests_run++; \
    fn(); \
    if (g_tests_failed == _before) { \
        printf("PASS: %s\n", #fn); \
    } \
} while (0)

static void make_temp_dir(const char *tag, char *out_dir, size_t out_sz) {
    char base[MAX_PATH] = {0};
    DWORD n = GetTempPathA(sizeof(base), base);
    if (n == 0 || n >= sizeof(base)) {
        fprintf(stderr, "FATAL: GetTempPathA failed\n");
        exit(1);
    }
    snprintf(out_dir, out_sz, "%sluaw_photo_test_%s_%lu", base, tag, (unsigned long)GetCurrentProcessId());
    CreateDirectoryA(out_dir, NULL);
}

static void write_dummy_file(const char *dir, const char *name, const char *content) {
    char path[MAX_PATH] = {0};
    snprintf(path, sizeof(path), "%s\\%s", dir, name);
    FILE *f = NULL;
    if (fopen_s(&f, path, "wb") != 0 || f == NULL) {
        fprintf(stderr, "FATAL: failed to open %s\n", path);
        exit(1);
    }
    fputs(content, f);
    fclose(f);
}

static void remove_dir_recursive(const char *dir) {
    char pattern[MAX_PATH] = {0};
    snprintf(pattern, sizeof(pattern), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            char full[MAX_PATH] = {0};
            snprintf(full, sizeof(full), "%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                remove_dir_recursive(full);
            } else {
                DeleteFileA(full);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static void test_resolve_operator_overrides_generic(void) {
    char dir[MAX_PATH];
    make_temp_dir("resolve_op", dir, sizeof(dir));
    write_dummy_file(dir, "A320.png", "generic");
    write_dummy_file(dir, "A320_DLH.jpg", "dlh");

    char out[MAX_PATH] = {0};
    PhotoResolveStatus st = photo_resolve_asset(dir, "a320", "dlh", out, sizeof(out));
    CHECK(st == PHOTO_FOUND_OPERATOR, "expected PHOTO_FOUND_OPERATOR");
    CHECK(strstr(out, "A320_DLH.jpg") != NULL, "expected path to end with A320_DLH.jpg");

    remove_dir_recursive(dir);
}

static void test_resolve_falls_back_to_generic_when_operator_missing(void) {
    char dir[MAX_PATH];
    make_temp_dir("resolve_fb", dir, sizeof(dir));
    write_dummy_file(dir, "A320.webp", "generic");

    char out[MAX_PATH] = {0};
    PhotoResolveStatus st = photo_resolve_asset(dir, "A320", "AFR", out, sizeof(out));
    CHECK(st == PHOTO_FOUND_GENERIC, "expected PHOTO_FOUND_GENERIC");
    CHECK(strstr(out, "A320.webp") != NULL, "expected path to end with A320.webp");

    remove_dir_recursive(dir);
}

static void test_resolve_sanitizes_operator_special_chars(void) {
    char dir[MAX_PATH];
    make_temp_dir("resolve_san", dir, sizeof(dir));
    write_dummy_file(dir, "B738_KLM-CITY.jpeg", "klm");

    char out[MAX_PATH] = {0};
    PhotoResolveStatus st = photo_resolve_asset(dir, "b738", " klm/city?! ", out, sizeof(out));
    CHECK(st == PHOTO_FOUND_OPERATOR, "expected PHOTO_FOUND_OPERATOR after sanitization");
    CHECK(strstr(out, "B738_KLM-CITY.jpeg") != NULL, "expected sanitized operator filename");

    remove_dir_recursive(dir);
}

static void test_resolve_not_found_and_empty_operator(void) {
    char dir[MAX_PATH];
    make_temp_dir("resolve_nf", dir, sizeof(dir));

    char out[MAX_PATH] = "stale";
    PhotoResolveStatus st = photo_resolve_asset(dir, "EC35", "", out, sizeof(out));
    CHECK(st == PHOTO_NOT_FOUND, "expected PHOTO_NOT_FOUND");
    CHECK(out[0] == '\0', "expected out_path to be cleared on NOT_FOUND");

    remove_dir_recursive(dir);
}

static void test_tech_summary_full_airliner(void) {
    PhotoAircraftInfo info = {
        "Airbus A320",
        "Jet",
        "M",
        123,
        117,
        137,
        138,
        6000
    };
    char line1[256] = {0};
    char line2[256] = {0};
    photo_format_tech_summary(&info, line1, sizeof(line1), line2, sizeof(line2));

    CHECK(strstr(line1, "Airbus A320") != NULL, "line1 should contain name");
    CHECK(strstr(line1, "Jet") != NULL, "line1 should contain engines");
    CHECK(strstr(line1, "Wake M") != NULL, "line1 should contain wake category");
    CHECK(strcmp(line2, "L 123 ft | Span 117 ft | Vapp 137 kt | Vr 138 kt | RWY 6000 ft") == 0,
          "line2 should format all positive performance fields");
}

static void test_tech_summary_partial_and_tug(void) {
    PhotoAircraftInfo heli = { "Eurocopter EC135", "Heli", "L", 40, 33, 0, 0, 0 };
    char line1[256] = {0};
    char line2[256] = {0};
    photo_format_tech_summary(&heli, line1, sizeof(line1), line2, sizeof(line2));
    CHECK(strcmp(line1, "Eurocopter EC135 | Heli | Wake L") == 0, "heli line1 mismatch");
    CHECK(strcmp(line2, "L 40 ft | Span 33 ft") == 0, "heli line2 should omit zero speeds/runway");

    PhotoAircraftInfo tug = { "Pushback Tug", "", "", 0, 0, 0, 0, 0 };
    photo_format_tech_summary(&tug, line1, sizeof(line1), line2, sizeof(line2));
    CHECK(strcmp(line1, "Pushback Tug") == 0, "tug line1 should contain only name");
    CHECK(line2[0] == '\0', "tug line2 should be empty when no dimensions/speeds");
}

static void test_tech_summary_ga_without_vr(void) {
    PhotoAircraftInfo ga = { "Cessna 172", "Prop", "L", 27, 36, 65, 0, 1500 };
    char line1[256] = {0};
    char line2[256] = {0};
    photo_format_tech_summary(&ga, line1, sizeof(line1), line2, sizeof(line2));
    CHECK(strcmp(line1, "Cessna 172 | Prop | Wake L") == 0, "ga line1 mismatch");
    CHECK(strcmp(line2, "L 27 ft | Span 36 ft | Vapp 65 kt | RWY 1500 ft") == 0, "ga line2 mismatch");
}

static void test_config_roundtrip_and_escaped_path(void) {
    char dir[MAX_PATH];
    make_temp_dir("cfg_rt", dir, sizeof(dir));
    char cfg_path[MAX_PATH];
    snprintf(cfg_path, sizeof(cfg_path), "%s\\aircraft_photos.json", dir);

    PhotoConfig src = {0};
    photo_config_default(&src);
    src.window_x = 120;
    src.window_y = 240;
    strcpy_s(src.photos_dir, sizeof(src.photos_dir), "D:\\Games\\custom_photos");

    CHECK(photo_config_save(cfg_path, &src) == 1, "save should succeed");

    PhotoConfig loaded = {0};
    CHECK(photo_config_load(cfg_path, &loaded) == 1, "load should succeed");
    CHECK(loaded.window_x == 120, "window_x mismatch");
    CHECK(loaded.window_y == 240, "window_y mismatch");
    CHECK(strcmp(loaded.photos_dir, "D:\\Games\\custom_photos") == 0, "photos_dir mismatch");

    remove_dir_recursive(dir);
}

static void test_config_missing_and_corrupt_return_defaults(void) {
    char dir[MAX_PATH];
    make_temp_dir("cfg_bad", dir, sizeof(dir));
    char cfg_path[MAX_PATH];
    snprintf(cfg_path, sizeof(cfg_path), "%s\\missing.json", dir);

    PhotoConfig cfg = {0};
    cfg.window_x = 999;
    CHECK(photo_config_load(cfg_path, &cfg) == 0, "missing file should return 0");
    CHECK(cfg.window_x == -1 && cfg.window_y == -1, "defaults should set -1,-1");
    CHECK(strcmp(cfg.photos_dir, "aircraft_photos") == 0, "default photos_dir mismatch");

    write_dummy_file(dir, "corrupt.json", "{ not valid json ");
    snprintf(cfg_path, sizeof(cfg_path), "%s\\corrupt.json", dir);
    cfg.window_x = 555;
    CHECK(photo_config_load(cfg_path, &cfg) == 0, "corrupt file should return 0");
    CHECK(cfg.window_x == -1 && cfg.window_y == -1, "corrupt should restore defaults");
    CHECK(strcmp(cfg.photos_dir, "aircraft_photos") == 0, "corrupt should restore photos_dir");

    remove_dir_recursive(dir);
}

static void test_clamp_window_pos_margins(void) {
    int ox = 0, oy = 0;

    /* Too far top-left */
    photo_clamp_window_pos(-100, -50, 420, 320, 1920, 1080, &ox, &oy);
    CHECK(ox == 8 && oy == 8, "top-left clamp should enforce 8px margin");

    /* Too far bottom-right */
    photo_clamp_window_pos(2000, 1200, 420, 320, 1920, 1080, &ox, &oy);
    CHECK(ox == 1920 - 420 - 8, "right clamp should enforce 8px margin");
    CHECK(oy == 1080 - 320 - 8, "bottom clamp should enforce 8px margin");

    /* Already inside viewport */
    photo_clamp_window_pos(300, 200, 420, 320, 1920, 1080, &ox, &oy);
    CHECK(ox == 300 && oy == 200, "valid position should remain unchanged");

    /* Viewport smaller than window */
    photo_clamp_window_pos(50, 50, 420, 320, 300, 200, &ox, &oy);
    CHECK(ox == 8 && oy == 8, "tiny viewport should still clamp to min 8px");
}

static void test_fsm_toggle_and_live_switch(void) {
    PhotoWindowFSM fsm;
    photo_fsm_init(&fsm);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "initial state should be CLOSED");
    CHECK(fsm.active_flight_key[0] == '\0', "initial flight key should be empty");

    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "DLH123|A320|DLH");
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "selecting flight while CLOSED should stay CLOSED");
    CHECK(strcmp(fsm.active_flight_key, "DLH123|A320|DLH") == 0, "flight key should be tracked");

    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    CHECK(fsm.state == PHOTO_WIN_OPEN, "toggle from CLOSED should OPEN");
    CHECK(fsm.needs_refresh == 1, "opening should request refresh");

    fsm.needs_refresh = 0;
    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "DLH123|A320|DLH");
    CHECK(fsm.needs_refresh == 0, "re-selecting same flight should not trigger refresh");

    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "BAW456|B738|BAW");
    CHECK(fsm.state == PHOTO_WIN_OPEN, "should stay OPEN on flight switch");
    CHECK(strcmp(fsm.active_flight_key, "BAW456|B738|BAW") == 0, "active flight key should update");
    CHECK(fsm.needs_refresh == 1, "switching flight while OPEN should set needs_refresh");

    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "toggle from OPEN should CLOSE");
}

static void test_fsm_selection_cleared_retains_last_flight(void) {
    PhotoWindowFSM fsm;
    photo_fsm_init(&fsm);
    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "AFR100|A359|AFR");
    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    fsm.needs_refresh = 0;

    photo_fsm_handle(&fsm, PHOTO_EVT_SELECTION_CLEARED, NULL);
    CHECK(fsm.state == PHOTO_WIN_OPEN, "SELECTION_CLEARED must keep window OPEN");
    CHECK(strcmp(fsm.active_flight_key, "AFR100|A359|AFR") == 0,
          "SELECTION_CLEARED must preserve active_flight_key");
    CHECK(fsm.needs_refresh == 0, "SELECTION_CLEARED should not flicker/refresh");
}

static void test_fsm_close_esc_and_left_shift(void) {
    PhotoWindowFSM fsm;
    photo_fsm_init(&fsm);
    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "KLM12|E75L|KLM");

    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    photo_fsm_handle(&fsm, PHOTO_EVT_CLOSE_CLICKED, NULL);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "CLOSE_CLICKED should close window");

    /* ESC while CLOSED is a no-op and preserves active_flight_key */
    fsm.needs_refresh = 0;
    photo_fsm_handle(&fsm, PHOTO_EVT_ESC_PRESSED, NULL);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "ESC_PRESSED while CLOSED should stay CLOSED");
    CHECK(strcmp(fsm.active_flight_key, "KLM12|E75L|KLM") == 0,
          "ESC_PRESSED while CLOSED should preserve active_flight_key");
    CHECK(fsm.needs_refresh == 0, "ESC_PRESSED while CLOSED should not request refresh");

    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    photo_fsm_handle(&fsm, PHOTO_EVT_ESC_PRESSED, NULL);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "ESC_PRESSED should close window");

    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    photo_fsm_handle(&fsm, PHOTO_EVT_LEFT_SHIFT_TO_MENU, NULL);
    CHECK(fsm.state == PHOTO_WIN_CLOSED, "LEFT_SHIFT_TO_MENU should close window");
    CHECK(fsm.active_flight_key[0] == '\0', "LEFT_SHIFT_TO_MENU should clear active_flight_key");
}

static void test_fsm_live_switch_same_icao_different_operator(void) {
    PhotoWindowFSM fsm;
    photo_fsm_init(&fsm);
    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "DLH1|A320|DLH");
    photo_fsm_handle(&fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
    fsm.needs_refresh = 0;

    photo_fsm_handle(&fsm, PHOTO_EVT_FLIGHT_SELECTED, "AFR2|A320|AFR");
    CHECK(fsm.state == PHOTO_WIN_OPEN, "should remain OPEN when switching operator");
    CHECK(fsm.needs_refresh == 1, "switching operator on same ICAO must trigger refresh");
    CHECK(strcmp(fsm.active_flight_key, "AFR2|A320|AFR") == 0, "flight key should reflect new operator");
}

static void test_tech_summary_real_game_ec35_and_tug(void) {
    PhotoAircraftInfo ec35 = { "Airbus H135", "turboshaft", "small", 34, 34, 60, 40, 0 };
    char line1[256] = {0};
    char line2[256] = {0};
    photo_format_tech_summary(&ec35, line1, sizeof(line1), line2, sizeof(line2));
    CHECK(strcmp(line1, "Airbus H135 | turboshaft | Wake small") == 0, "EC35 line1 mismatch");
    CHECK(strcmp(line2, "L 34 ft | Span 34 ft | Vapp 60 kt | Vr 40 kt") == 0,
          "EC35 line2 should omit zero min_runway_ft");

    PhotoAircraftInfo tug = { "Tug", "", "small", 22, 9, 0, 0, 0 };
    photo_format_tech_summary(&tug, line1, sizeof(line1), line2, sizeof(line2));
    CHECK(strcmp(line1, "Tug | Wake small") == 0, "TUG line1 mismatch");
    CHECK(strcmp(line2, "L 22 ft | Span 9 ft") == 0, "TUG line2 mismatch");
}

static void test_resolve_initial_pos_saved_and_default(void) {
    PhotoConfig cfg;
    photo_config_default(&cfg);

    int ox = 0, oy = 0;
    /* Default (-1, -1) uses fallback left of Flight Card */
    photo_resolve_initial_pos(&cfg, 900, 100, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 900 && oy == 100, "negative config coords should use default position");

    /* Saved position is respected when valid */
    cfg.window_x = 120;
    cfg.window_y = 200;
    photo_resolve_initial_pos(&cfg, 900, 100, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 120 && oy == 200, "saved coords should be used when >= 0");

    /* Saved position is clamped when viewport shrinks */
    cfg.window_x = 1400;
    cfg.window_y = 800;
    photo_resolve_initial_pos(&cfg, 500, 80, 420, 352, 1280, 720, &ox, &oy);
    CHECK(ox == 1280 - 420 - 8, "saved x should be clamped to shrunk viewport with 8px margin");
    CHECK(oy == 720 - 352 - 8, "saved y should be clamped to shrunk viewport with 8px margin");

    /* Partial negative (e.g. only x = -1) still uses default */
    cfg.window_x = -1;
    cfg.window_y = 250;
    photo_resolve_initial_pos(&cfg, 600, 90, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 600 && oy == 90, "partial negative coords should use default position");

    /* NULL config uses default (clamped) */
    photo_resolve_initial_pos(NULL, -50, 9999, 420, 352, 1280, 720, &ox, &oy);
    CHECK(ox == 8 && oy == 720 - 352 - 8, "NULL config should clamp default position");
}

static void test_drag_state_and_hit_test(void) {
    CHECK(photo_point_in_rect(100, 50, 100, 50, 400, 24) == 1, "top-left corner inside rect");
    CHECK(photo_point_in_rect(499, 73, 100, 50, 400, 24) == 1, "bottom-right inside rect");
    CHECK(photo_point_in_rect(500, 50, 100, 50, 400, 24) == 0, "right edge exclusive");
    CHECK(photo_point_in_rect(99, 60, 100, 50, 400, 24) == 0, "left outside rect");
    CHECK(photo_point_in_rect(100, 50, 100, 50, 0, 24) == 0, "empty rect rejects all points");

    PhotoDragState drag;
    photo_drag_init(&drag);
    CHECK(drag.dragging == 0, "initial dragging should be 0");

    photo_drag_begin(&drag, 300, 120, 200, 100);
    CHECK(drag.dragging == 1, "begin should set dragging=1");

    int ox = 0, oy = 0;
    photo_drag_update(&drag, 450, 220, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 350 && oy == 200, "drag update should preserve grab offset");

    /* Dragging past screen edges clamps with 8px margin */
    photo_drag_update(&drag, -100, -100, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 8 && oy == 8, "drag update top-left clamp should keep 8px margin");

    photo_drag_update(&drag, 3000, 2000, 420, 352, 1920, 1080, &ox, &oy);
    CHECK(ox == 1920 - 420 - 8 && oy == 1080 - 352 - 8,
          "drag update bottom-right clamp should keep 8px margin");

    photo_drag_end(&drag);
    CHECK(drag.dragging == 0, "end should clear dragging");
}

static void test_config_drag_save_preserves_photos_dir(void) {
    char dir[MAX_PATH];
    make_temp_dir("cfg_drag", dir, sizeof(dir));
    char cfg_path[MAX_PATH];
    snprintf(cfg_path, sizeof(cfg_path), "%s\\aircraft_photos.json", dir);

    PhotoConfig src;
    photo_config_default(&src);
    strcpy_s(src.photos_dir, sizeof(src.photos_dir), "my_custom_photos");
    CHECK(photo_config_save(cfg_path, &src) == 1, "initial save should succeed");

    PhotoConfig loaded;
    CHECK(photo_config_load(cfg_path, &loaded) == 1, "initial load should succeed");
    loaded.window_x = 345;
    loaded.window_y = 210;
    CHECK(photo_config_save(cfg_path, &loaded) == 1, "save after drag should succeed");

    PhotoConfig reloaded;
    CHECK(photo_config_load(cfg_path, &reloaded) == 1, "reload after drag should succeed");
    CHECK(reloaded.window_x == 345 && reloaded.window_y == 210, "drag coords should persist");
    CHECK(strcmp(reloaded.photos_dir, "my_custom_photos") == 0, "photos_dir must be preserved");

    remove_dir_recursive(dir);
}

int main(void) {
    RUN_TEST(test_resolve_operator_overrides_generic);
    RUN_TEST(test_resolve_falls_back_to_generic_when_operator_missing);
    RUN_TEST(test_resolve_sanitizes_operator_special_chars);
    RUN_TEST(test_resolve_not_found_and_empty_operator);
    RUN_TEST(test_tech_summary_full_airliner);
    RUN_TEST(test_tech_summary_partial_and_tug);
    RUN_TEST(test_tech_summary_ga_without_vr);
    RUN_TEST(test_tech_summary_real_game_ec35_and_tug);
    RUN_TEST(test_config_roundtrip_and_escaped_path);
    RUN_TEST(test_config_missing_and_corrupt_return_defaults);
    RUN_TEST(test_config_drag_save_preserves_photos_dir);
    RUN_TEST(test_clamp_window_pos_margins);
    RUN_TEST(test_resolve_initial_pos_saved_and_default);
    RUN_TEST(test_drag_state_and_hit_test);
    RUN_TEST(test_fsm_toggle_and_live_switch);
    RUN_TEST(test_fsm_live_switch_same_icao_different_operator);
    RUN_TEST(test_fsm_selection_cleared_retains_last_flight);
    RUN_TEST(test_fsm_close_esc_and_left_shift);

    printf("\nTests run: %d, failed: %d\n", g_tests_run, g_tests_failed);
    return g_tests_failed == 0 ? 0 : 1;
}
