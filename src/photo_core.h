#ifndef PHOTO_CORE_H
#define PHOTO_CORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PHOTO_NOT_FOUND = 0,
    PHOTO_FOUND_GENERIC = 1,
    PHOTO_FOUND_OPERATOR = 2
} PhotoResolveStatus;

/*
 * Normalizes an identifier (ICAO code or Operator) into uppercase safe ASCII
 * characters [A-Z0-9-], collapsing or dropping unsafe/special characters.
 * Returns the length of the normalized string (excluding null terminator).
 */
size_t photo_sanitize_token(const char *input, char *out, size_t out_sz);

/*
 * Resolves a Photo Asset path on disk inside photos_dir in priority order:
 *   1. <photos_dir>/<ICAO>_<OPERATOR>.{jpg,jpeg,png,webp}
 *   2. <photos_dir>/<ICAO>.{jpg,jpeg,png,webp}
 *   3. PHOTO_NOT_FOUND
 *
 * Matching on disk is exact against lowercase extensions listed above
 * (Windows NTFS is case-insensitive on filenames).
 */
PhotoResolveStatus photo_resolve_asset(
    const char *photos_dir,
    const char *icao,
    const char *operator_code,
    char *out_path,
    size_t out_path_sz
);

typedef struct {
    const char *name;
    const char *engines;
    const char *wake;
    int length_ft;
    int span_ft;
    int vapp_kt;
    int vr_kt;
    int min_runway_ft;
} PhotoAircraftInfo;

/*
 * Formats a compact 2-line Tech Summary from Aircraft Type fields.
 * Missing/empty strings and non-positive numeric fields are omitted cleanly.
 */
void photo_format_tech_summary(
    const PhotoAircraftInfo *info,
    char *out_line1,
    size_t line1_sz,
    char *out_line2,
    size_t line2_sz
);

typedef struct {
    int window_x;
    int window_y;
    char photos_dir[260];
} PhotoConfig;

void photo_config_default(PhotoConfig *cfg);

/*
 * Reads aircraft_photos.json from path into cfg.
 * Returns 1 if file existed and was parsed as valid JSON object,
 * or 0 if missing/corrupt (in which case cfg is set to defaults).
 */
int photo_config_load(const char *path, PhotoConfig *cfg);

/*
 * Writes cfg as aircraft_photos.json to path.
 * Returns 1 on success, 0 on I/O failure.
 */
int photo_config_save(const char *path, const PhotoConfig *cfg);

/*
 * Clamps a window rectangle (win_w x win_h) inside a viewport (vp_w x vp_h)
 * keeping at least an 8 px margin from each edge.
 */
void photo_clamp_window_pos(
    int x,
    int y,
    int win_w,
    int win_h,
    int vp_w,
    int vp_h,
    int *out_x,
    int *out_y
);

/*
 * Computes the initial Photo Window position clamped to the current viewport.
 * Uses saved (cfg->window_x, cfg->window_y) when both are >= 0; otherwise
 * falls back to (default_x, default_y) (left of Flight Card).
 */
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
);

/*
 * Returns 1 if point (px, py) lies inside rectangle [rx, rx+rw) x [ry, ry+rh).
 */
int photo_point_in_rect(int px, int py, int rx, int ry, int rw, int rh);

typedef struct {
    int dragging;
    int offset_x;
    int offset_y;
} PhotoDragState;

void photo_drag_init(PhotoDragState *d);
void photo_drag_begin(PhotoDragState *d, int mouse_x, int mouse_y, int win_x, int win_y);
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
);
void photo_drag_end(PhotoDragState *d);

typedef enum {
    PHOTO_WIN_CLOSED = 0,
    PHOTO_WIN_OPEN = 1
} PhotoWindowState;

typedef enum {
    PHOTO_EVT_TOGGLE_CLICKED = 0,
    PHOTO_EVT_CLOSE_CLICKED = 1,
    PHOTO_EVT_ESC_PRESSED = 2,
    PHOTO_EVT_FLIGHT_SELECTED = 3,
    PHOTO_EVT_SELECTION_CLEARED = 4,
    PHOTO_EVT_LEFT_SHIFT_TO_MENU = 5
} PhotoWindowEventType;

typedef struct {
    PhotoWindowState state;
    char active_flight_key[64];
    int needs_refresh;
} PhotoWindowFSM;

void photo_fsm_init(PhotoWindowFSM *fsm);

/*
 * Handles a Photo Window lifecycle event.
 * Invariants:
 *   - SELECTION_CLEARED while OPEN preserves state and active_flight_key.
 *   - FLIGHT_SELECTED(new_key) while OPEN updates active_flight_key and sets needs_refresh = 1.
 *   - LEFT_SHIFT_TO_MENU closes the window and clears active_flight_key.
 */
void photo_fsm_handle(PhotoWindowFSM *fsm, PhotoWindowEventType evt, const char *flight_key);

#ifdef __cplusplus
}
#endif

#endif /* PHOTO_CORE_H */
