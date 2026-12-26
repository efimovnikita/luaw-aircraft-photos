#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "photo_core.h"

static int file_exists_regular(const char *path) {
    DWORD attrs = GetFileAttributesA(path);
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

size_t photo_sanitize_token(const char *input, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return 0;
    out[0] = '\0';
    if (!input) return 0;

    size_t len = 0;
    int last_was_sep = 1; /* trim leading separators */
    for (const unsigned char *p = (const unsigned char *)input; *p != '\0' && len + 1 < out_sz; p++) {
        unsigned char ch = *p;
        if (isalnum(ch)) {
            out[len++] = (char)toupper(ch);
            last_was_sep = 0;
        } else if (ch == '-' || ch == '/' || ch == '\\' || ch == '_' || isspace(ch)) {
            if (!last_was_sep && len + 1 < out_sz) {
                out[len++] = '-';
                last_was_sep = 1;
            }
        }
        /* Other punctuation (e.g. '?', '!', '.') is dropped. */
    }
    while (len > 0 && out[len - 1] == '-') {
        len--;
    }
    out[len] = '\0';
    return len;
}

static int try_extensions(
    const char *photos_dir,
    const char *stem,
    char *out_path,
    size_t out_path_sz
) {
    static const char *const exts[] = { "jpg", "jpeg", "png", "webp" };
    size_t dir_len = strlen(photos_dir);
    int needs_slash = (dir_len > 0 && photos_dir[dir_len - 1] != '\\' && photos_dir[dir_len - 1] != '/');

    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        char candidate[MAX_PATH * 2];
        int n = snprintf(
            candidate,
            sizeof(candidate),
            "%s%s%s.%s",
            photos_dir,
            needs_slash ? "\\" : "",
            stem,
            exts[i]
        );
        if (n <= 0 || (size_t)n >= sizeof(candidate)) continue;
        if (file_exists_regular(candidate)) {
            if ((size_t)n < out_path_sz) {
                memcpy(out_path, candidate, (size_t)n + 1);
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

PhotoResolveStatus photo_resolve_asset(
    const char *photos_dir,
    const char *icao,
    const char *operator_code,
    char *out_path,
    size_t out_path_sz
) {
    if (out_path && out_path_sz > 0) out_path[0] = '\0';
    if (!photos_dir || !photos_dir[0] || !icao || !out_path || out_path_sz == 0) {
        return PHOTO_NOT_FOUND;
    }

    char clean_icao[64];
    if (photo_sanitize_token(icao, clean_icao, sizeof(clean_icao)) == 0) {
        return PHOTO_NOT_FOUND;
    }

    char clean_op[64];
    if (operator_code && photo_sanitize_token(operator_code, clean_op, sizeof(clean_op)) > 0) {
        char stem[132];
        int n = snprintf(stem, sizeof(stem), "%s_%s", clean_icao, clean_op);
        if (n > 0 && (size_t)n < sizeof(stem)) {
            if (try_extensions(photos_dir, stem, out_path, out_path_sz)) {
                return PHOTO_FOUND_OPERATOR;
            }
        }
    }

    if (try_extensions(photos_dir, clean_icao, out_path, out_path_sz)) {
        return PHOTO_FOUND_GENERIC;
    }

    out_path[0] = '\0';
    return PHOTO_NOT_FOUND;
}

static void append_part(char *buf, size_t buf_sz, const char *part) {
    if (!buf || buf_sz == 0 || !part || !part[0]) return;
    size_t cur = strlen(buf);
    if (cur >= buf_sz - 1) return;
    if (cur > 0) {
        int n = snprintf(buf + cur, buf_sz - cur, " | %s", part);
        if (n < 0) buf[cur] = '\0';
    } else {
        snprintf(buf, buf_sz, "%s", part);
    }
}

void photo_format_tech_summary(
    const PhotoAircraftInfo *info,
    char *out_line1,
    size_t line1_sz,
    char *out_line2,
    size_t line2_sz
) {
    if (out_line1 && line1_sz > 0) out_line1[0] = '\0';
    if (out_line2 && line2_sz > 0) out_line2[0] = '\0';
    if (!info) return;

    if (out_line1 && line1_sz > 0) {
        if (info->name && info->name[0]) {
            append_part(out_line1, line1_sz, info->name);
        }
        if (info->engines && info->engines[0]) {
            append_part(out_line1, line1_sz, info->engines);
        }
        if (info->wake && info->wake[0]) {
            char wake_buf[32];
            snprintf(wake_buf, sizeof(wake_buf), "Wake %s", info->wake);
            append_part(out_line1, line1_sz, wake_buf);
        }
    }

    if (out_line2 && line2_sz > 0) {
        char tmp[64];
        if (info->length_ft > 0) {
            snprintf(tmp, sizeof(tmp), "L %d ft", info->length_ft);
            append_part(out_line2, line2_sz, tmp);
        }
        if (info->span_ft > 0) {
            snprintf(tmp, sizeof(tmp), "Span %d ft", info->span_ft);
            append_part(out_line2, line2_sz, tmp);
        }
        if (info->vapp_kt > 0) {
            snprintf(tmp, sizeof(tmp), "Vapp %d kt", info->vapp_kt);
            append_part(out_line2, line2_sz, tmp);
        }
        if (info->vr_kt > 0) {
            snprintf(tmp, sizeof(tmp), "Vr %d kt", info->vr_kt);
            append_part(out_line2, line2_sz, tmp);
        }
        if (info->min_runway_ft > 0) {
            snprintf(tmp, sizeof(tmp), "RWY %d ft", info->min_runway_ft);
            append_part(out_line2, line2_sz, tmp);
        }
    }
}

void photo_config_default(PhotoConfig *cfg) {
    if (!cfg) return;
    cfg->window_x = -1;
    cfg->window_y = -1;
    strcpy_s(cfg->photos_dir, sizeof(cfg->photos_dir), "aircraft_photos");
}

static const char *skip_ws(const char *p) {
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static int parse_json_int_field(const char *json, const char *key, int *out_val) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return 0;
    p += strlen(pattern);
    p = skip_ws(p);
    if (*p != ':') return 0;
    p = skip_ws(p + 1);
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (end == p) return 0;
    *out_val = (int)v;
    return 1;
}

static int parse_json_str_field(const char *json, const char *key, char *out, size_t out_sz) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return 0;
    p += strlen(pattern);
    p = skip_ws(p);
    if (*p != ':') return 0;
    p = skip_ws(p + 1);
    if (*p != '"') return 0;
    p++;

    size_t len = 0;
    while (*p && *p != '"') {
        char ch = *p++;
        if (ch == '\\') {
            if (!*p) return 0;
            ch = *p++;
        }
        if (len + 1 < out_sz) {
            out[len++] = ch;
        }
    }
    if (*p != '"') return 0;
    out[len] = '\0';
    return 1;
}

int photo_config_load(const char *path, PhotoConfig *cfg) {
    if (!cfg) return 0;
    photo_config_default(cfg);
    if (!path || !path[0]) return 0;

    FILE *f = NULL;
    if (fopen_s(&f, path, "rb") != 0 || !f) return 0;

    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    const char *start = skip_ws(buf);
    if (*start != '{') return 0;
    const char *end = buf + n;
    while (end > start && isspace((unsigned char)*(end - 1))) end--;
    if (end <= start || *(end - 1) != '}') return 0;

    int wx = cfg->window_x;
    int wy = cfg->window_y;
    char dir[260];
    strcpy_s(dir, sizeof(dir), cfg->photos_dir);

    int has_any = 0;
    if (parse_json_int_field(buf, "window_x", &wx)) has_any = 1;
    if (parse_json_int_field(buf, "window_y", &wy)) has_any = 1;
    if (parse_json_str_field(buf, "photos_dir", dir, sizeof(dir))) has_any = 1;

    if (!has_any) return 0;

    cfg->window_x = wx;
    cfg->window_y = wy;
    if (dir[0]) {
        strcpy_s(cfg->photos_dir, sizeof(cfg->photos_dir), dir);
    }
    return 1;
}

static void write_json_escaped(FILE *f, const char *s) {
    for (const char *p = s; p && *p; p++) {
        if (*p == '\\' || *p == '"') {
            fputc('\\', f);
        }
        fputc(*p, f);
    }
}

int photo_config_save(const char *path, const PhotoConfig *cfg) {
    if (!path || !path[0] || !cfg) return 0;

    FILE *f = NULL;
    if (fopen_s(&f, path, "wb") != 0 || !f) return 0;

    fprintf(f, "{\n");
    fprintf(f, "  \"window_x\": %d,\n", cfg->window_x);
    fprintf(f, "  \"window_y\": %d,\n", cfg->window_y);
    fprintf(f, "  \"photos_dir\": \"");
    write_json_escaped(f, cfg->photos_dir[0] ? cfg->photos_dir : "aircraft_photos");
    fprintf(f, "\"\n");
    fprintf(f, "}\n");

    fclose(f);
    return 1;
}

void photo_clamp_window_pos(
    int x,
    int y,
    int win_w,
    int win_h,
    int vp_w,
    int vp_h,
    int *out_x,
    int *out_y
) {
    const int margin = 8;
    int max_x = vp_w - win_w - margin;
    int max_y = vp_h - win_h - margin;
    if (max_x < margin) max_x = margin;
    if (max_y < margin) max_y = margin;

    if (x < margin) x = margin;
    if (x > max_x) x = max_x;
    if (y < margin) y = margin;
    if (y > max_y) y = max_y;

    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
}

void photo_resolve_initial_pos(
    const PhotoConfig *cfg,
    int default_x,
    int default_y,
    int win_w,
    int win_h,
    int vp_w,
    int vp_h,
    int *out_x,
    int *out_y
) {
    int raw_x = default_x;
    int raw_y = default_y;
    if (cfg && cfg->window_x >= 0 && cfg->window_y >= 0) {
        raw_x = cfg->window_x;
        raw_y = cfg->window_y;
    }
    photo_clamp_window_pos(raw_x, raw_y, win_w, win_h, vp_w, vp_h, out_x, out_y);
}

int photo_point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    if (rw <= 0 || rh <= 0) return 0;
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh) ? 1 : 0;
}

void photo_drag_init(PhotoDragState *d) {
    if (!d) return;
    d->dragging = 0;
    d->offset_x = 0;
    d->offset_y = 0;
}

void photo_drag_begin(PhotoDragState *d, int mouse_x, int mouse_y, int win_x, int win_y) {
    if (!d) return;
    d->dragging = 1;
    d->offset_x = mouse_x - win_x;
    d->offset_y = mouse_y - win_y;
}

void photo_drag_update(
    const PhotoDragState *d,
    int mouse_x,
    int mouse_y,
    int win_w,
    int win_h,
    int vp_w,
    int vp_h,
    int *out_x,
    int *out_y
) {
    if (!d) return;
    int raw_x = mouse_x - d->offset_x;
    int raw_y = mouse_y - d->offset_y;
    photo_clamp_window_pos(raw_x, raw_y, win_w, win_h, vp_w, vp_h, out_x, out_y);
}

void photo_drag_end(PhotoDragState *d) {
    if (!d) return;
    d->dragging = 0;
}

void photo_fsm_init(PhotoWindowFSM *fsm) {
    if (!fsm) return;
    fsm->state = PHOTO_WIN_CLOSED;
    fsm->active_flight_key[0] = '\0';
    fsm->needs_refresh = 0;
}

void photo_fsm_handle(PhotoWindowFSM *fsm, PhotoWindowEventType evt, const char *flight_key) {
    if (!fsm) return;

    switch (evt) {
        case PHOTO_EVT_TOGGLE_CLICKED:
            if (fsm->state == PHOTO_WIN_CLOSED) {
                fsm->state = PHOTO_WIN_OPEN;
                fsm->needs_refresh = 1;
            } else {
                fsm->state = PHOTO_WIN_CLOSED;
            }
            break;

        case PHOTO_EVT_CLOSE_CLICKED:
        case PHOTO_EVT_ESC_PRESSED:
            fsm->state = PHOTO_WIN_CLOSED;
            break;

        case PHOTO_EVT_FLIGHT_SELECTED: {
            const char *key = flight_key ? flight_key : "";
            if (strcmp(fsm->active_flight_key, key) != 0) {
                strncpy_s(fsm->active_flight_key, sizeof(fsm->active_flight_key), key, _TRUNCATE);
                if (fsm->state == PHOTO_WIN_OPEN) {
                    fsm->needs_refresh = 1;
                }
            }
            break;
        }

        case PHOTO_EVT_SELECTION_CLEARED:
            /* Intentionally preserve state and active_flight_key. */
            break;

        case PHOTO_EVT_LEFT_SHIFT_TO_MENU:
            fsm->state = PHOTO_WIN_CLOSED;
            fsm->active_flight_key[0] = '\0';
            fsm->needs_refresh = 0;
            break;

        default:
            break;
    }
}
