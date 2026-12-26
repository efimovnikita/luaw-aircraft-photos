#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "photo_core.h"

/* Minimal Godot 4.x GDExtension C ABI definitions (hash-free via variant_call) */
typedef uint8_t GDExtensionBool;
typedef int64_t GDExtensionInt;
typedef void *GDExtensionClassLibraryPtr;
typedef void *GDExtensionObjectPtr;
typedef void *GDExtensionVariantPtr;
typedef const void *GDExtensionConstVariantPtr;
typedef void *GDExtensionStringNamePtr;
typedef const void *GDExtensionConstStringNamePtr;
typedef void *GDExtensionStringPtr;
typedef const void *GDExtensionConstStringPtr;
typedef void *GDExtensionTypePtr;

typedef void (*GDExtensionInterfaceFunctionPtr)(void);
typedef GDExtensionInterfaceFunctionPtr (*GDExtensionInterfaceGetProcAddress)(const char *p_function_name);

typedef struct {
    int32_t minimum_initialization_level;
    void *userdata;
    void (*initialize)(void *userdata, int32_t p_level);
    void (*deinitialize)(void *userdata, int32_t p_level);
} GDExtensionInitialization;

typedef struct {
    void (*startup_func)(void);
    void (*shutdown_func)(void);
    void (*frame_func)(void);
} GDExtensionMainLoopCallbacks;

typedef struct {
    int32_t error;
    int32_t argument;
    int32_t expected;
} GDExtensionCallError;

typedef struct {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
    const char *string;
} GDExtensionGodotVersion;

typedef void (*GDExtensionVariantFromTypeConstructorFunc)(GDExtensionVariantPtr, GDExtensionTypePtr);
typedef void (*GDExtensionTypeFromVariantConstructorFunc)(GDExtensionTypePtr, GDExtensionVariantPtr);
typedef void (*GDExtensionPtrDestructor)(GDExtensionTypePtr);

enum {
    GDEXT_VARIANT_TYPE_NIL = 0,
    GDEXT_VARIANT_TYPE_BOOL = 1,
    GDEXT_VARIANT_TYPE_INT = 2,
    GDEXT_VARIANT_TYPE_FLOAT = 3,
    GDEXT_VARIANT_TYPE_STRING = 4,
    GDEXT_VARIANT_TYPE_VECTOR2 = 5,
    GDEXT_VARIANT_TYPE_RECT2 = 7,
    GDEXT_VARIANT_TYPE_COLOR = 20,
    GDEXT_VARIANT_TYPE_STRING_NAME = 21,
    GDEXT_VARIANT_TYPE_OBJECT = 24,
    GDEXT_VARIANT_TYPE_DICTIONARY = 27,
    GDEXT_VARIANT_TYPE_ARRAY = 28
};

/* Godot opaque value storage (oversized for safety) */
typedef struct { uint64_t data[4]; } GdVariant;
typedef struct { uint64_t data[2]; } GdString;
typedef struct { uint64_t data[2]; } GdStringName;
typedef struct { float x; float y; } GdVector2;
typedef struct { float x; float y; float w; float h; } GdRect2;
typedef struct { float r; float g; float b; float a; } GdColor;

/* Godot GDExtension interface function pointers */
typedef void (*PFN_get_godot_version)(GDExtensionGodotVersion *r_godot_version);
typedef GDExtensionObjectPtr (*PFN_global_get_singleton)(GDExtensionConstStringNamePtr p_name);
typedef void (*PFN_string_name_new_with_utf8_chars)(GDExtensionStringNamePtr r_dest, const char *p_contents);
typedef void (*PFN_string_new_with_utf8_chars)(GDExtensionStringPtr r_dest, const char *p_contents);
typedef GDExtensionInt (*PFN_string_to_utf8_chars)(GDExtensionConstStringPtr p_self, char *r_text, GDExtensionInt p_max_write_length);
typedef GDExtensionVariantFromTypeConstructorFunc (*PFN_get_variant_from_type_constructor)(int32_t p_type);
typedef GDExtensionTypeFromVariantConstructorFunc (*PFN_get_variant_to_type_constructor)(int32_t p_type);
typedef GDExtensionPtrDestructor (*PFN_variant_get_ptr_destructor)(int32_t p_type);
typedef void (*PFN_variant_destroy)(GDExtensionVariantPtr p_self);
typedef int32_t (*PFN_variant_get_type)(GDExtensionConstVariantPtr p_self);
typedef void (*PFN_variant_call)(GDExtensionVariantPtr p_self, GDExtensionConstStringNamePtr p_method, const GDExtensionConstVariantPtr *p_args, GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error);
typedef void (*PFN_variant_get_indexed)(GDExtensionConstVariantPtr p_self, GDExtensionInt p_index, GDExtensionVariantPtr r_ret, GDExtensionBool *r_valid, GDExtensionBool *r_oob);
typedef void (*PFN_variant_stringify)(GDExtensionConstVariantPtr p_self, GDExtensionStringPtr r_ret);
typedef GDExtensionObjectPtr (*PFN_classdb_construct_object2)(GDExtensionConstStringNamePtr p_classname);
typedef void (*PFN_register_main_loop_callbacks)(GDExtensionClassLibraryPtr p_library, const GDExtensionMainLoopCallbacks *p_callbacks);

typedef GDExtensionBool (*PFN_orig_init)(GDExtensionInterfaceGetProcAddress, GDExtensionClassLibraryPtr, GDExtensionInitialization *);

/* Window layout constants */
#define PHOTO_WIN_W 420
#define PHOTO_WIN_H 352
#define PHOTO_IMG_W 400
#define PHOTO_IMG_H 224
#define PHOTO_TRIGGER_SIZE 24
#define GD_KEY_ESCAPE 4194305 /* KEY_SPECIAL (1<<22) | 0x01 */
#define GD_MOUSE_BUTTON_LEFT 1

/* Original DLL forwarding */
static HMODULE g_orig_mod = NULL;
static void (*g_orig_initialize)(void *userdata, int32_t p_level) = NULL;
static void (*g_orig_deinitialize)(void *userdata, int32_t p_level) = NULL;
static GDExtensionClassLibraryPtr g_library = NULL;

/* Resolved GDExtension interface */
static PFN_get_godot_version fn_get_godot_version = NULL;
static PFN_global_get_singleton fn_global_get_singleton = NULL;
static PFN_string_name_new_with_utf8_chars fn_sn_new = NULL;
static PFN_string_new_with_utf8_chars fn_str_new = NULL;
static PFN_string_to_utf8_chars fn_str_to_utf8 = NULL;
static PFN_get_variant_from_type_constructor fn_var_from_type = NULL;
static PFN_get_variant_to_type_constructor fn_var_to_type = NULL;
static PFN_variant_get_ptr_destructor fn_ptr_dtor = NULL;
static PFN_variant_destroy fn_var_destroy = NULL;
static PFN_variant_get_type fn_var_get_type = NULL;
static PFN_variant_call fn_var_call = NULL;
static PFN_variant_get_indexed fn_var_get_indexed = NULL;
static PFN_variant_stringify fn_var_stringify = NULL;
static PFN_classdb_construct_object2 fn_construct_obj = NULL;
static PFN_register_main_loop_callbacks fn_reg_ml_cb = NULL;

static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_obj = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_bool = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_int = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_str = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_sn = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_vec2 = NULL;
static GDExtensionVariantFromTypeConstructorFunc ctor_var_from_color = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_obj_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_bool_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_int_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_float_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_str_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_vec2_from_var = NULL;
static GDExtensionTypeFromVariantConstructorFunc ctor_rect2_from_var = NULL;
static GDExtensionPtrDestructor dtor_str = NULL;
static GDExtensionPtrDestructor dtor_sn = NULL;

/* Paths & config */
static char g_mod_dir[MAX_PATH] = {0};
static char g_log_path[MAX_PATH] = {0};
static char g_cfg_path[MAX_PATH] = {0};
static char g_photos_dir[MAX_PATH] = {0};
static PhotoConfig g_config;

/* Mod runtime state */
static PhotoWindowFSM g_fsm;
static PhotoDragState g_drag;
static int g_last_lmb_pressed = 0;
static int g_last_vp_w = 0;
static int g_last_vp_h = 0;
static int g_win_pos_x = 0;
static int g_win_pos_y = 0;
static int g_frame_count = 0;
static int g_initialized_paths = 0;
static int g_ui_created = 0;
static int g_ui_attached = 0;
static int g_logged_flight_card = 0;
static int g_logged_flight_props = 0;
static int g_last_trigger_pressed = 0;
static int g_last_esc_pressed = 0;
static int64_t g_hud_id = 0;
static int64_t g_heading_id = 0;
static int64_t g_trigger_id = 0;
static int64_t g_last_logged_flight_key_hash = 0;

/* Persistent UI references (owned by SceneTree root once attached) */
static GDExtensionObjectPtr g_canvas_layer = NULL;
static GDExtensionObjectPtr g_window_panel = NULL;
static GDExtensionObjectPtr g_title_label = NULL;
static GDExtensionObjectPtr g_close_btn = NULL;
static GDExtensionObjectPtr g_photo_rect = NULL;
static GDExtensionObjectPtr g_placeholder_lbl = NULL;
static GDExtensionObjectPtr g_summary_line1 = NULL;
static GDExtensionObjectPtr g_summary_line2 = NULL;
static GDExtensionObjectPtr g_trigger_btn = NULL;

/* Texture cache */
static char g_cached_photo_path[MAX_PATH * 2] = {0};
static int g_has_cached_tex = 0;
static GdVariant g_cached_tex_var;

/* Active flight snapshot */
typedef struct {
    char callsign[64];
    char icao[32];
    char operator_code[32];
    char type_name[96];
    char engines[32];
    char wake[32];
    int length_ft;
    int span_ft;
    int vapp_kt;
    int vr_kt;
    int min_runway_ft;
} FlightSnapshot;

static FlightSnapshot g_cur_flight;

static void log_msg(const char *fmt, ...) {
    if (!g_log_path[0]) return;
    FILE *f = NULL;
    if (fopen_s(&f, g_log_path, "a") == 0 && f) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(f, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fprintf(f, "\n");
        fclose(f);
    }
}

static void init_paths_once(void) {
    if (g_initialized_paths) return;
    g_initialized_paths = 1;

    HMODULE self = NULL;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCWSTR)&init_paths_once,
        &self
    );
    GetModuleFileNameA(self, g_mod_dir, (DWORD)sizeof(g_mod_dir));
    char *slash = strrchr(g_mod_dir, '\\');
    if (slash) *(slash + 1) = '\0';

    snprintf(g_log_path, sizeof(g_log_path), "%saircraft_photos.log", g_mod_dir);
    FILE *f = NULL;
    if (fopen_s(&f, g_log_path, "w") == 0 && f) {
        fclose(f);
    }

    snprintf(g_cfg_path, sizeof(g_cfg_path), "%saircraft_photos.json", g_mod_dir);
    int loaded = photo_config_load(g_cfg_path, &g_config);

    if (g_config.photos_dir[0] &&
        (strchr(g_config.photos_dir, ':') != NULL || g_config.photos_dir[0] == '\\' || g_config.photos_dir[0] == '/')) {
        strcpy_s(g_photos_dir, sizeof(g_photos_dir), g_config.photos_dir);
    } else {
        snprintf(g_photos_dir, sizeof(g_photos_dir), "%s%s", g_mod_dir,
                 g_config.photos_dir[0] ? g_config.photos_dir : "aircraft_photos");
    }

    log_msg("=== LUAW Aircraft Photos proxy started ===");
    log_msg("Config %s: loaded=%d photos_dir='%s' win=(%d,%d)",
            g_cfg_path, loaded, g_photos_dir, g_config.window_x, g_config.window_y);
    photo_fsm_init(&g_fsm);
    photo_drag_init(&g_drag);
}

/* Variant construction helpers */
static GdVariant make_var_obj(GDExtensionObjectPtr obj) {
    GdVariant v = {0};
    ctor_var_from_obj(&v, &obj);
    return v;
}

static GdVariant make_var_bool(int b) {
    GDExtensionBool val = b ? 1 : 0;
    GdVariant v = {0};
    ctor_var_from_bool(&v, &val);
    return v;
}

static GdVariant make_var_int(int64_t val) {
    GdVariant v = {0};
    ctor_var_from_int(&v, &val);
    return v;
}

static GdVariant make_var_str(const char *s) {
    GdString gs = {0};
    fn_str_new(&gs, s ? s : "");
    GdVariant v = {0};
    ctor_var_from_str(&v, &gs);
    if (dtor_str) dtor_str(&gs);
    return v;
}

static GdVariant make_var_sn(const char *s) {
    GdStringName sn = {0};
    fn_sn_new(&sn, s ? s : "");
    GdVariant v = {0};
    ctor_var_from_sn(&v, &sn);
    if (dtor_sn) dtor_sn(&sn);
    return v;
}

static GdVariant make_var_vec2(float x, float y) {
    GdVector2 vec = { x, y };
    GdVariant v = {0};
    ctor_var_from_vec2(&v, &vec);
    return v;
}

static GdVariant make_var_color(float r, float g, float b, float a) {
    GdColor c = { r, g, b, a };
    GdVariant v = {0};
    ctor_var_from_color(&v, &c);
    return v;
}

static void var_to_cstr(GdVariant *v, char *buf, size_t buf_sz) {
    if (!buf || buf_sz == 0) return;
    buf[0] = '\0';
    if (!v) return;
    int32_t t = fn_var_get_type(v);
    if (t == GDEXT_VARIANT_TYPE_NIL) return;
    if (t == GDEXT_VARIANT_TYPE_STRING) {
        GdString gs = {0};
        ctor_str_from_var(&gs, v);
        GDExtensionInt len = fn_str_to_utf8(&gs, buf, (GDExtensionInt)(buf_sz - 1));
        if (len >= 0 && (size_t)len < buf_sz) buf[len] = '\0';
        else buf[buf_sz - 1] = '\0';
        if (dtor_str) dtor_str(&gs);
    } else if (fn_var_stringify) {
        GdString gs = {0};
        fn_var_stringify(v, &gs);
        GDExtensionInt len = fn_str_to_utf8(&gs, buf, (GDExtensionInt)(buf_sz - 1));
        if (len >= 0 && (size_t)len < buf_sz) buf[len] = '\0';
        else buf[buf_sz - 1] = '\0';
        if (dtor_str) dtor_str(&gs);
    }
}

static int call_method_opt(
    GdVariant *self,
    const char *method,
    const GdVariant **args,
    int argc,
    GdVariant *ret,
    int log_errors
) {
    GdStringName sn = {0};
    fn_sn_new(&sn, method);
    GDExtensionCallError err = {0};
    memset(ret, 0, sizeof(*ret));
    fn_var_call(self, &sn, (const GDExtensionConstVariantPtr *)args, argc, ret, &err);
    if (dtor_sn) dtor_sn(&sn);
    if (err.error != 0) {
        if (log_errors) {
            log_msg("ERROR: variant_call('%s') failed: err=%d arg=%d exp=%d",
                    method, err.error, err.argument, err.expected);
        }
        return 0;
    }
    return 1;
}

static int call_method(
    GdVariant *self,
    const char *method,
    const GdVariant **args,
    int argc,
    GdVariant *ret
) {
    return call_method_opt(self, method, args, argc, ret, 1);
}

static int g_construct_api_ver = 0;

static GDExtensionObjectPtr construct_class(const char *classname) {
    GdStringName sn = {0};
    fn_sn_new(&sn, classname);
    GDExtensionObjectPtr obj = fn_construct_obj(&sn);
    if (dtor_sn) dtor_sn(&sn);
    if (!obj) {
        log_msg("ERROR: construct_class('%s') returned NULL", classname);
    }
    return obj;
}

static void obj_call_void_1(GDExtensionObjectPtr obj, const char *method, GdVariant *arg0) {
    if (!obj) return;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_ret = {0};
    const GdVariant *args[1] = { arg0 };
    call_method(&v_self, method, args, 1, &v_ret);
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_self);
}

static void obj_call_void_2(GDExtensionObjectPtr obj, const char *method, GdVariant *arg0, GdVariant *arg1) {
    if (!obj) return;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_ret = {0};
    const GdVariant *args[2] = { arg0, arg1 };
    call_method(&v_self, method, args, 2, &v_ret);
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_self);
}

static void obj_set_bool(GDExtensionObjectPtr obj, const char *setter, int b) {
    GdVariant v = make_var_bool(b);
    obj_call_void_1(obj, setter, &v);
    fn_var_destroy(&v);
}

static void obj_set_int(GDExtensionObjectPtr obj, const char *setter, int64_t val) {
    GdVariant v = make_var_int(val);
    obj_call_void_1(obj, setter, &v);
    fn_var_destroy(&v);
}

static void obj_set_str(GDExtensionObjectPtr obj, const char *setter, const char *s) {
    GdVariant v = make_var_str(s);
    obj_call_void_1(obj, setter, &v);
    fn_var_destroy(&v);
}

static void obj_set_vec2(GDExtensionObjectPtr obj, const char *setter, float x, float y) {
    GdVariant v = make_var_vec2(x, y);
    obj_call_void_1(obj, setter, &v);
    fn_var_destroy(&v);
}

static void obj_set_color(GDExtensionObjectPtr obj, const char *setter, float r, float g, float b, float a) {
    GdVariant v = make_var_color(r, g, b, a);
    obj_call_void_1(obj, setter, &v);
    fn_var_destroy(&v);
}

static void obj_set_theme_color(GDExtensionObjectPtr obj, const char *name, float r, float g, float b, float a) {
    GdVariant v_name = make_var_sn(name);
    GdVariant v_col = make_var_color(r, g, b, a);
    obj_call_void_2(obj, "add_theme_color_override", &v_name, &v_col);
    fn_var_destroy(&v_col);
    fn_var_destroy(&v_name);
}

static void obj_set_theme_font_size(GDExtensionObjectPtr obj, const char *name, int64_t size) {
    GdVariant v_name = make_var_sn(name);
    GdVariant v_sz = make_var_int(size);
    obj_call_void_2(obj, "add_theme_font_size_override", &v_name, &v_sz);
    fn_var_destroy(&v_sz);
    fn_var_destroy(&v_name);
}

static void obj_set_theme_constant(GDExtensionObjectPtr obj, const char *name, int64_t val) {
    GdVariant v_name = make_var_sn(name);
    GdVariant v_val = make_var_int(val);
    obj_call_void_2(obj, "add_theme_constant_override", &v_name, &v_val);
    fn_var_destroy(&v_val);
    fn_var_destroy(&v_name);
}

static void obj_add_child(GDExtensionObjectPtr parent, GDExtensionObjectPtr child, int deferred) {
    if (!parent || !child) return;
    if (deferred) {
        GdVariant v_m = make_var_sn("add_child");
        GdVariant v_c = make_var_obj(child);
        obj_call_void_2(parent, "call_deferred", &v_m, &v_c);
        fn_var_destroy(&v_c);
        fn_var_destroy(&v_m);
    } else {
        GdVariant v_c = make_var_obj(child);
        obj_call_void_1(parent, "add_child", &v_c);
        fn_var_destroy(&v_c);
    }
}

static int64_t obj_get_instance_id(GDExtensionObjectPtr obj) {
    if (!obj) return 0;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_ret = {0};
    int64_t id = 0;
    if (call_method(&v_self, "get_instance_id", NULL, 0, &v_ret)) {
        if (fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_INT) {
            ctor_int_from_var(&id, &v_ret);
        }
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_self);
    return id;
}

static int obj_get_bool_opt(GDExtensionObjectPtr obj, const char *getter, int default_val) {
    if (!obj) return default_val;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_ret = {0};
    int res = default_val;
    if (call_method_opt(&v_self, getter, NULL, 0, &v_ret, 0)) {
        if (fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_BOOL) {
            GDExtensionBool b = 0;
            ctor_bool_from_var(&b, &v_ret);
            res = b ? 1 : 0;
        }
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_self);
    return res;
}

static int obj_get_bool(GDExtensionObjectPtr obj, const char *getter) {
    if (!obj) return 0;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_ret = {0};
    int res = 0;
    if (call_method(&v_self, getter, NULL, 0, &v_ret)) {
        if (fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_BOOL) {
            GDExtensionBool b = 0;
            ctor_bool_from_var(&b, &v_ret);
            res = b ? 1 : 0;
        }
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_self);
    return res;
}

static int node_is_visible(GDExtensionObjectPtr node) {
    if (!node) return 0;
    /* CanvasLayer (e.g. HUD) has is_visible(), not is_visible_in_tree(). */
    int v = obj_get_bool_opt(node, "is_visible_in_tree", -1);
    if (v >= 0) return v;
    v = obj_get_bool_opt(node, "is_visible", -1);
    return (v >= 0) ? v : 1;
}

static int obj_get_prop(GDExtensionObjectPtr obj, const char *prop_name, GdVariant *out_val) {
    memset(out_val, 0, sizeof(*out_val));
    if (!obj || !prop_name) return 0;
    GdVariant v_self = make_var_obj(obj);
    GdVariant v_key = make_var_sn(prop_name);
    const GdVariant *args[1] = { &v_key };
    int ok = call_method_opt(&v_self, "get", args, 1, out_val, 0);
    fn_var_destroy(&v_key);
    fn_var_destroy(&v_self);
    if (!ok || fn_var_get_type(out_val) == GDEXT_VARIANT_TYPE_NIL) {
        fn_var_destroy(out_val);
        memset(out_val, 0, sizeof(*out_val));
        return 0;
    }
    return 1;
}

static GDExtensionObjectPtr find_child_named(GDExtensionObjectPtr parent, const char *pattern, int recursive) {
    if (!parent || !pattern) return NULL;
    GdVariant v_self = make_var_obj(parent);
    GdVariant v_pat = make_var_str(pattern);
    GdVariant v_rec = make_var_bool(recursive);
    GdVariant v_owned = make_var_bool(0);
    GdVariant v_ret = {0};
    const GdVariant *args[3] = { &v_pat, &v_rec, &v_owned };
    GDExtensionObjectPtr result = NULL;
    if (call_method_opt(&v_self, "find_child", args, 3, &v_ret, 0)) {
        if (fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_OBJECT) {
            ctor_obj_from_var(&result, &v_ret);
        }
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_owned);
    fn_var_destroy(&v_rec);
    fn_var_destroy(&v_pat);
    fn_var_destroy(&v_self);
    return result;
}

static void make_stylebox_flat(
    GdColor bg,
    GdColor border,
    int64_t border_w,
    int64_t radius,
    int64_t margin_h,
    int64_t margin_v,
    GdVariant *out_var
) {
    memset(out_var, 0, sizeof(*out_var));
    GDExtensionObjectPtr sb = construct_class("StyleBoxFlat");
    if (!sb) {
        return;
    }

    /* Hold RefCounted ownership in out_var IMMEDIATELY so temp Variant calls do not free sb! */
    *out_var = make_var_obj(sb);

    GdVariant v_bg = make_var_color(bg.r, bg.g, bg.b, bg.a);
    GdVariant v_border = make_var_color(border.r, border.g, border.b, border.a);
    GdVariant v_bw = make_var_int(border_w);
    GdVariant v_rad = make_var_int(radius);
    GdVariant v_ret = {0};

    const GdVariant *a_bg[1] = { &v_bg };
    call_method(out_var, "set_bg_color", a_bg, 1, &v_ret);
    fn_var_destroy(&v_ret);

    const GdVariant *a_bd[1] = { &v_border };
    call_method(out_var, "set_border_color", a_bd, 1, &v_ret);
    fn_var_destroy(&v_ret);

    const GdVariant *a_bw[1] = { &v_bw };
    call_method(out_var, "set_border_width_all", a_bw, 1, &v_ret);
    fn_var_destroy(&v_ret);

    const GdVariant *a_rad[1] = { &v_rad };
    call_method(out_var, "set_corner_radius_all", a_rad, 1, &v_ret);
    fn_var_destroy(&v_ret);

    GdVariant v_h = make_var_int(margin_h);
    GdVariant v_v = make_var_int(margin_v);
    GdVariant v_l = make_var_int(0);
    GdVariant v_t = make_var_int(1);
    GdVariant v_r = make_var_int(2);
    GdVariant v_b = make_var_int(3);
    const GdVariant *a_l[2] = { &v_l, &v_h };
    const GdVariant *a_r[2] = { &v_r, &v_h };
    const GdVariant *a_t[2] = { &v_t, &v_v };
    const GdVariant *a_b[2] = { &v_b, &v_v };
    call_method(out_var, "set_content_margin", a_l, 2, &v_ret); fn_var_destroy(&v_ret);
    call_method(out_var, "set_content_margin", a_r, 2, &v_ret); fn_var_destroy(&v_ret);
    call_method(out_var, "set_content_margin", a_t, 2, &v_ret); fn_var_destroy(&v_ret);
    call_method(out_var, "set_content_margin", a_b, 2, &v_ret); fn_var_destroy(&v_ret);

    fn_var_destroy(&v_b);
    fn_var_destroy(&v_r);
    fn_var_destroy(&v_t);
    fn_var_destroy(&v_l);
    fn_var_destroy(&v_v);
    fn_var_destroy(&v_h);
    fn_var_destroy(&v_rad);
    fn_var_destroy(&v_bw);
    fn_var_destroy(&v_border);
    fn_var_destroy(&v_bg);
}

static void set_button_styles(
    GDExtensionObjectPtr btn,
    GdColor normal_bg,
    GdColor hover_bg,
    GdColor pressed_bg,
    GdColor border,
    int64_t radius,
    int64_t margin_h,
    int64_t margin_v
) {
    GdVariant v_n = {0}, v_h = {0}, v_p = {0};
    make_stylebox_flat(normal_bg, border, 1, radius, margin_h, margin_v, &v_n);
    if (fn_var_get_type(&v_n) == GDEXT_VARIANT_TYPE_OBJECT) {
        GdVariant k = make_var_sn("normal");
        obj_call_void_2(btn, "add_theme_stylebox_override", &k, &v_n);
        fn_var_destroy(&k);
        fn_var_destroy(&v_n);
    }
    make_stylebox_flat(hover_bg, border, 1, radius, margin_h, margin_v, &v_h);
    if (fn_var_get_type(&v_h) == GDEXT_VARIANT_TYPE_OBJECT) {
        GdVariant k = make_var_sn("hover");
        obj_call_void_2(btn, "add_theme_stylebox_override", &k, &v_h);
        fn_var_destroy(&k);
        fn_var_destroy(&v_h);
    }
    make_stylebox_flat(pressed_bg, border, 1, radius, margin_h, margin_v, &v_p);
    if (fn_var_get_type(&v_p) == GDEXT_VARIANT_TYPE_OBJECT) {
        GdVariant k = make_var_sn("pressed");
        obj_call_void_2(btn, "add_theme_stylebox_override", &k, &v_p);
        fn_var_destroy(&k);
        fn_var_destroy(&v_p);
    }
}

static void clear_cached_texture(void) {
    if (g_has_cached_tex) {
        fn_var_destroy(&g_cached_tex_var);
        memset(&g_cached_tex_var, 0, sizeof(g_cached_tex_var));
        g_has_cached_tex = 0;
    }
    g_cached_photo_path[0] = '\0';
}

static void show_placeholder(const char *icao, const char *detail) {
    char msg[256];
    if (icao && icao[0]) {
        snprintf(msg, sizeof(msg), "%s\nICAO: %s\nExpected: aircraft_photos/%s.jpg",
                 detail ? detail : "No photo available", icao, icao);
    } else {
        snprintf(msg, sizeof(msg), "No aircraft selected");
    }
    obj_set_bool(g_photo_rect, "set_visible", 0);
    obj_set_str(g_placeholder_lbl, "set_text", msg);
    obj_set_bool(g_placeholder_lbl, "set_visible", 1);
}

static int var_to_int(GdVariant *v, int *out_val) {
    if (!v || !out_val) return 0;
    int32_t t = fn_var_get_type(v);
    if (t == GDEXT_VARIANT_TYPE_INT) {
        int64_t i = 0;
        ctor_int_from_var(&i, v);
        *out_val = (int)i;
        return 1;
    }
    if (t == GDEXT_VARIANT_TYPE_FLOAT && ctor_float_from_var) {
        double d = 0.0;
        ctor_float_from_var(&d, v);
        *out_val = (int)(d + (d >= 0.0 ? 0.5 : -0.5));
        return 1;
    }
    return 0;
}

static int64_t hash_key_str(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)s; p && *p; p++) {
        h ^= *p;
        h *= 1099511628211ULL;
    }
    return (int64_t)(h & 0x7FFFFFFFFFFFFFFFULL);
}

static void update_tech_summary_labels(void) {
    if (!g_summary_line1 || !g_summary_line2) return;
    PhotoAircraftInfo info;
    info.name = g_cur_flight.type_name;
    info.engines = g_cur_flight.engines;
    info.wake = g_cur_flight.wake;
    info.length_ft = g_cur_flight.length_ft;
    info.span_ft = g_cur_flight.span_ft;
    info.vapp_kt = g_cur_flight.vapp_kt;
    info.vr_kt = g_cur_flight.vr_kt;
    info.min_runway_ft = g_cur_flight.min_runway_ft;

    char line1[256] = {0};
    char line2[256] = {0};
    photo_format_tech_summary(&info, line1, sizeof(line1), line2, sizeof(line2));

    obj_set_str(g_summary_line1, "set_text", line1);
    obj_set_bool(g_summary_line1, "set_visible", line1[0] ? 1 : 0);
    obj_set_str(g_summary_line2, "set_text", line2);
    obj_set_bool(g_summary_line2, "set_visible", line2[0] ? 1 : 0);
}

static void refresh_photo_window_content(void) {
    if (!g_ui_created) return;

    /* Title: callsign / ICAO */
    char title[128];
    if (g_cur_flight.callsign[0] && g_cur_flight.icao[0]) {
        snprintf(title, sizeof(title), "%s  (%s)", g_cur_flight.callsign, g_cur_flight.icao);
    } else if (g_cur_flight.callsign[0]) {
        snprintf(title, sizeof(title), "%s", g_cur_flight.callsign);
    } else if (g_cur_flight.icao[0]) {
        snprintf(title, sizeof(title), "%s", g_cur_flight.icao);
    } else {
        snprintf(title, sizeof(title), "Aircraft Photo");
    }
    obj_set_str(g_title_label, "set_text", title);

    /* Always update Tech Summary (including when Photo Placeholder is active) */
    update_tech_summary_labels();

    if (!g_cur_flight.icao[0]) {
        show_placeholder("", NULL);
        return;
    }

    char resolved_path[MAX_PATH * 2] = {0};
    PhotoResolveStatus st = photo_resolve_asset(
        g_photos_dir,
        g_cur_flight.icao,
        g_cur_flight.operator_code,
        resolved_path,
        sizeof(resolved_path)
    );

    if (st == PHOTO_NOT_FOUND) {
        log_msg("Photo not found for ICAO='%s' op='%s' in '%s'",
                g_cur_flight.icao, g_cur_flight.operator_code, g_photos_dir);
        show_placeholder(g_cur_flight.icao, "Photo not found");
        return;
    }

    /* Cache hit: reuse already loaded ImageTexture */
    if (g_has_cached_tex && _stricmp(g_cached_photo_path, resolved_path) == 0) {
        obj_set_bool(g_placeholder_lbl, "set_visible", 0);
        obj_set_bool(g_photo_rect, "set_visible", 1);
        return;
    }

    /* Load image via Image.load_from_file(path) -> ImageTexture.create_from_image(img) */
    GDExtensionObjectPtr img = construct_class("Image");
    if (!img) {
        show_placeholder(g_cur_flight.icao, "Failed to allocate Image");
        return;
    }
    GdVariant v_img = make_var_obj(img);
    GdVariant v_path = make_var_str(resolved_path);
    GdVariant v_loaded = {0};
    const GdVariant *args_load[1] = { &v_path };
    int loaded_ok = 0;

    if (call_method_opt(&v_img, "load_from_file", args_load, 1, &v_loaded, 0) &&
        fn_var_get_type(&v_loaded) == GDEXT_VARIANT_TYPE_OBJECT) {
        loaded_ok = 1;
    } else {
        fn_var_destroy(&v_loaded);
        memset(&v_loaded, 0, sizeof(v_loaded));
        /* Fallback to instance method Image.load(path) returning Error (0 == OK) */
        GdVariant v_err = {0};
        if (call_method(&v_img, "load", args_load, 1, &v_err)) {
            int64_t err_code = -1;
            if (fn_var_get_type(&v_err) == GDEXT_VARIANT_TYPE_INT) {
                ctor_int_from_var(&err_code, &v_err);
            }
            if (err_code == 0) {
                v_loaded = make_var_obj(img);
                loaded_ok = 1;
            } else {
                log_msg("ERROR: Image.load('%s') returned error=%lld", resolved_path, (long long)err_code);
            }
        }
        fn_var_destroy(&v_err);
    }
    fn_var_destroy(&v_path);
    fn_var_destroy(&v_img);

    if (!loaded_ok) {
        fn_var_destroy(&v_loaded);
        show_placeholder(g_cur_flight.icao, "Failed to load image");
        return;
    }

    GDExtensionObjectPtr tex_ctor_helper = construct_class("ImageTexture");
    if (!tex_ctor_helper) {
        fn_var_destroy(&v_loaded);
        show_placeholder(g_cur_flight.icao, "Failed to allocate ImageTexture");
        return;
    }
    GdVariant v_tex_helper = make_var_obj(tex_ctor_helper);
    GdVariant v_tex_new = {0};
    const GdVariant *args_tex[1] = { &v_loaded };
    int tex_ok = 0;

    if (call_method_opt(&v_tex_helper, "create_from_image", args_tex, 1, &v_tex_new, 0) &&
        fn_var_get_type(&v_tex_new) == GDEXT_VARIANT_TYPE_OBJECT) {
        tex_ok = 1;
    } else {
        fn_var_destroy(&v_tex_new);
        memset(&v_tex_new, 0, sizeof(v_tex_new));
        /* Fallback to instance method set_image(img) */
        GdVariant v_ret = {0};
        if (call_method(&v_tex_helper, "set_image", args_tex, 1, &v_ret)) {
            v_tex_new = make_var_obj(tex_ctor_helper);
            tex_ok = 1;
        }
        fn_var_destroy(&v_ret);
    }
    fn_var_destroy(&v_tex_helper);
    fn_var_destroy(&v_loaded);

    if (!tex_ok) {
        fn_var_destroy(&v_tex_new);
        show_placeholder(g_cur_flight.icao, "Failed to create texture");
        return;
    }

    obj_call_void_1(g_photo_rect, "set_texture", &v_tex_new);
    clear_cached_texture();
    g_cached_tex_var = v_tex_new; /* retain reference */
    g_has_cached_tex = 1;
    strcpy_s(g_cached_photo_path, sizeof(g_cached_photo_path), resolved_path);

    obj_set_bool(g_placeholder_lbl, "set_visible", 0);
    obj_set_bool(g_photo_rect, "set_visible", 1);
    log_msg("Loaded Photo Asset: '%s' (status=%d)", resolved_path, (int)st);
}

static void get_viewport_size(GDExtensionObjectPtr root, int *out_w, int *out_h) {
    int vp_w = 1280;
    int vp_h = 720;
    if (root) {
        GdVariant v_root = make_var_obj(root);
        GdVariant v_rect = {0};
        if (call_method_opt(&v_root, "get_visible_rect", NULL, 0, &v_rect, 0) &&
            fn_var_get_type(&v_rect) == GDEXT_VARIANT_TYPE_RECT2) {
            GdRect2 r = {0};
            ctor_rect2_from_var(&r, &v_rect);
            if (r.w > 100.0f && r.h > 100.0f) {
                vp_w = (int)r.w;
                vp_h = (int)r.h;
            }
        }
        fn_var_destroy(&v_rect);
        fn_var_destroy(&v_root);
    }
    if (out_w) *out_w = vp_w;
    if (out_h) *out_h = vp_h;
}

static int get_mouse_pos(GDExtensionObjectPtr root, int *out_x, int *out_y) {
    if (!root) return 0;
    GdVariant v_root = make_var_obj(root);
    GdVariant v_pos = {0};
    int ok = 0;
    if (call_method_opt(&v_root, "get_mouse_position", NULL, 0, &v_pos, 0) &&
        fn_var_get_type(&v_pos) == GDEXT_VARIANT_TYPE_VECTOR2) {
        GdVector2 p = {0};
        ctor_vec2_from_var(&p, &v_pos);
        if (out_x) *out_x = (int)p.x;
        if (out_y) *out_y = (int)p.y;
        ok = 1;
    }
    fn_var_destroy(&v_pos);
    fn_var_destroy(&v_root);
    return ok;
}

static int get_control_global_rect(GDExtensionObjectPtr ctrl, GdRect2 *out_rect) {
    if (!ctrl || !out_rect) return 0;
    GdVariant v_ctrl = make_var_obj(ctrl);
    GdVariant v_rect = {0};
    int ok = 0;
    if (call_method_opt(&v_ctrl, "get_global_rect", NULL, 0, &v_rect, 0) &&
        fn_var_get_type(&v_rect) == GDEXT_VARIANT_TYPE_RECT2) {
        ctor_rect2_from_var(out_rect, &v_rect);
        ok = 1;
    }
    fn_var_destroy(&v_rect);
    fn_var_destroy(&v_ctrl);
    return ok;
}

static void get_window_effective_size(int *out_w, int *out_h) {
    int w = PHOTO_WIN_W;
    int h = PHOTO_WIN_H;
    if (g_window_panel) {
        GdVariant v_win = make_var_obj(g_window_panel);
        GdVariant v_sz = {0};
        if (call_method_opt(&v_win, "get_size", NULL, 0, &v_sz, 0) &&
            fn_var_get_type(&v_sz) == GDEXT_VARIANT_TYPE_VECTOR2) {
            GdVector2 s = {0};
            ctor_vec2_from_var(&s, &v_sz);
            if ((int)s.x > w) w = (int)s.x;
            if ((int)s.y > h) h = (int)s.y;
        }
        fn_var_destroy(&v_sz);
        fn_var_destroy(&v_win);
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

static int poll_left_mouse_pressed(void) {
    GdStringName sn_input = {0};
    fn_sn_new(&sn_input, "Input");
    GDExtensionObjectPtr input = fn_global_get_singleton(&sn_input);
    if (dtor_sn) dtor_sn(&sn_input);
    if (!input) return 0;

    GdVariant v_input = make_var_obj(input);
    GdVariant v_btn = make_var_int(GD_MOUSE_BUTTON_LEFT);
    GdVariant v_ret = {0};
    const GdVariant *args[1] = { &v_btn };
    int pressed = 0;

    if (call_method_opt(&v_input, "is_mouse_button_pressed", args, 1, &v_ret, 0) &&
        fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_BOOL) {
        GDExtensionBool b = 0;
        ctor_bool_from_var(&b, &v_ret);
        pressed = b ? 1 : 0;
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_btn);
    fn_var_destroy(&v_input);
    return pressed;
}

static void position_photo_window(GDExtensionObjectPtr root, GDExtensionObjectPtr flight_panel) {
    int vp_w = 1280, vp_h = 720;
    get_viewport_size(root, &vp_w, &vp_h);

    int win_w = PHOTO_WIN_W, win_h = PHOTO_WIN_H;
    get_window_effective_size(&win_w, &win_h);

    int default_x = vp_w - 300 - win_w - 12;
    int default_y = 80;
    if (flight_panel) {
        GdVariant v_fp = make_var_obj(flight_panel);
        GdVariant v_pos = {0};
        if (call_method_opt(&v_fp, "get_global_position", NULL, 0, &v_pos, 0) &&
            fn_var_get_type(&v_pos) == GDEXT_VARIANT_TYPE_VECTOR2) {
            GdVector2 p = {0};
            ctor_vec2_from_var(&p, &v_pos);
            default_x = (int)p.x - win_w - 12;
            default_y = (int)p.y;
        }
        fn_var_destroy(&v_pos);
        fn_var_destroy(&v_fp);
    }

    int cx = default_x, cy = default_y;
    photo_resolve_initial_pos(&g_config, default_x, default_y, win_w, win_h, vp_w, vp_h, &cx, &cy);
    g_win_pos_x = cx;
    g_win_pos_y = cy;
    g_last_vp_w = vp_w;
    g_last_vp_h = vp_h;
    obj_set_vec2(g_window_panel, "set_position", (float)cx, (float)cy);
}

static GDExtensionObjectPtr find_first_child_of_class(GDExtensionObjectPtr parent, const char *cls_name, int max_depth);

static int fetch_game_font(GDExtensionObjectPtr flight_panel, GdVariant *out_font) {
    memset(out_font, 0, sizeof(*out_font));
    if (!flight_panel) return 0;

    GDExtensionObjectPtr sample_lbl = find_first_child_of_class(flight_panel, "Label", 4);
    GDExtensionObjectPtr target = sample_lbl ? sample_lbl : flight_panel;

    GdVariant v_self = make_var_obj(target);
    GdVariant v_font_sn = make_var_sn("font");
    GdVariant v_type_sn = make_var_sn("Label");
    const GdVariant *a2[2] = { &v_font_sn, &v_type_sn };
    int ok = 0;

    if (call_method_opt(&v_self, "get_theme_font", a2, 2, out_font, 0) &&
        fn_var_get_type(out_font) == GDEXT_VARIANT_TYPE_OBJECT) {
        ok = 1;
    } else {
        fn_var_destroy(out_font);
        memset(out_font, 0, sizeof(*out_font));
        const GdVariant *a1[1] = { &v_font_sn };
        if (call_method_opt(&v_self, "get_theme_font", a1, 1, out_font, 0) &&
            fn_var_get_type(out_font) == GDEXT_VARIANT_TYPE_OBJECT) {
            ok = 1;
        }
    }

    fn_var_destroy(&v_type_sn);
    fn_var_destroy(&v_font_sn);
    fn_var_destroy(&v_self);

    if (!ok) {
        fn_var_destroy(out_font);
        memset(out_font, 0, sizeof(*out_font));
    } else {
        GDExtensionObjectPtr fp = NULL;
        ctor_obj_from_var(&fp, out_font);
        log_msg("fetch_game_font: target=%p font_obj=%p", target, fp);
        if (!fp) {
            fn_var_destroy(out_font);
            memset(out_font, 0, sizeof(*out_font));
            ok = 0;
        }
    }
    return ok;
}

static void obj_set_theme_font(GDExtensionObjectPtr obj, GdVariant *v_font) {
    if (!obj || !v_font || fn_var_get_type(v_font) != GDEXT_VARIANT_TYPE_OBJECT) return;
    GdVariant k = make_var_sn("font");
    obj_call_void_2(obj, "add_theme_font_override", &k, v_font);
    fn_var_destroy(&k);
}

/* Pending child nodes stored until g_window_panel is live in SceneTree */
static GDExtensionObjectPtr g_vbox = NULL;
static GDExtensionObjectPtr g_header = NULL;
static GDExtensionObjectPtr g_img_frame = NULL;

static void create_photo_window_ui(GDExtensionObjectPtr flight_panel, GdVariant *v_game_font) {
    if (g_ui_created) return;

    g_window_panel = construct_class("PanelContainer");
    g_vbox = construct_class("VBoxContainer");
    g_header = construct_class("HBoxContainer");
    g_title_label = construct_class("Label");
    g_close_btn = construct_class("Button");
    g_img_frame = construct_class("PanelContainer");
    g_photo_rect = construct_class("TextureRect");
    g_placeholder_lbl = construct_class("Label");
    g_summary_line1 = construct_class("Label");
    g_summary_line2 = construct_class("Label");

    if (!g_window_panel || !g_vbox || !g_header || !g_title_label ||
        !g_close_btn || !g_img_frame || !g_photo_rect || !g_placeholder_lbl ||
        !g_summary_line1 || !g_summary_line2) {
        log_msg("ERROR: Failed to construct Photo Window UI nodes");
        return;
    }

    GDExtensionObjectPtr vbox = g_vbox;
    GDExtensionObjectPtr header = g_header;
    GDExtensionObjectPtr img_frame = g_img_frame;

    /* Copy game Theme from FlightPanel if present */
    if (flight_panel) {
        GdVariant v_fp = make_var_obj(flight_panel);
        GdVariant v_theme = {0};
        if (call_method_opt(&v_fp, "get_theme", NULL, 0, &v_theme, 0) &&
            fn_var_get_type(&v_theme) == GDEXT_VARIANT_TYPE_OBJECT) {
            obj_call_void_1(g_window_panel, "set_theme", &v_theme);
            log_msg("Applied FlightPanel Theme to Photo Window");
        }
        fn_var_destroy(&v_theme);
        fn_var_destroy(&v_fp);
    }

    /* Explicitly bind game Font on all text controls (Godot 4.8 release has no built-in default font) */
    obj_set_theme_font(g_title_label, v_game_font);
    obj_set_theme_font(g_placeholder_lbl, v_game_font);
    obj_set_theme_font(g_summary_line1, v_game_font);
    obj_set_theme_font(g_summary_line2, v_game_font);
    obj_set_theme_font(g_close_btn, v_game_font);

    obj_set_str(g_window_panel, "set_name", "AircraftPhotoWindow");
    obj_set_vec2(g_window_panel, "set_custom_minimum_size", (float)PHOTO_WIN_W, (float)PHOTO_WIN_H);
    obj_set_vec2(g_window_panel, "set_size", (float)PHOTO_WIN_W, (float)PHOTO_WIN_H);
    obj_set_int(g_window_panel, "set_mouse_filter", 0); /* MOUSE_FILTER_STOP */
    obj_set_bool(g_window_panel, "set_visible", 0);

    GdColor win_bg = { 0.06f, 0.08f, 0.11f, 0.94f };
    GdColor win_border = { 0.28f, 0.36f, 0.45f, 0.85f };
    GdVariant v_win_sb = {0};
    make_stylebox_flat(win_bg, win_border, 1, 6, 10, 8, &v_win_sb);
    if (fn_var_get_type(&v_win_sb) == GDEXT_VARIANT_TYPE_OBJECT) {
        GdVariant k = make_var_sn("panel");
        obj_call_void_2(g_window_panel, "add_theme_stylebox_override", &k, &v_win_sb);
        fn_var_destroy(&k);
        fn_var_destroy(&v_win_sb);
    }

    obj_set_theme_constant(vbox, "separation", 6);

    /* Header: Title + Close button (stops clicks from reaching radar map underneath) */
    obj_set_theme_constant(header, "separation", 6);
    obj_set_vec2(header, "set_custom_minimum_size", 0.0f, 24.0f);
    obj_set_int(header, "set_mouse_filter", 0); /* MOUSE_FILTER_STOP */

    obj_set_str(g_title_label, "set_name", "TitleLabel");
    obj_set_int(g_title_label, "set_h_size_flags", 3); /* SIZE_EXPAND_FILL */
    obj_set_bool(g_title_label, "set_clip_text", 1);
    obj_set_int(g_title_label, "set_mouse_filter", 2); /* MOUSE_FILTER_IGNORE -> bubbles to header */
    obj_set_theme_font_size(g_title_label, "font_size", 13);
    obj_set_theme_color(g_title_label, "font_color", 0.92f, 0.95f, 0.98f, 1.0f);

    obj_set_str(g_close_btn, "set_name", "CloseButton");
    obj_set_str(g_close_btn, "set_text", "\xC3\x97"); /* UTF-8 '×' */
    obj_set_vec2(g_close_btn, "set_custom_minimum_size", 24.0f, 24.0f);
    obj_set_int(g_close_btn, "set_focus_mode", 0); /* FOCUS_NONE */
    obj_set_bool(g_close_btn, "set_toggle_mode", 1);
    obj_set_theme_font_size(g_close_btn, "font_size", 14);
    obj_set_theme_color(g_close_btn, "font_color", 0.85f, 0.90f, 0.95f, 1.0f);
    {
        GdColor n = { 0.14f, 0.18f, 0.24f, 0.85f };
        GdColor h = { 0.55f, 0.20f, 0.22f, 0.95f };
        GdColor p = { 0.40f, 0.14f, 0.16f, 0.95f };
        GdColor b = { 0.30f, 0.38f, 0.48f, 0.70f };
        set_button_styles(g_close_btn, n, h, p, b, 4, 4, 0);
    }

    /* Image frame (~400x240) */
    obj_set_vec2(img_frame, "set_custom_minimum_size", (float)PHOTO_IMG_W, (float)PHOTO_IMG_H);
    obj_set_int(img_frame, "set_v_size_flags", 3); /* SIZE_EXPAND_FILL */
    obj_set_int(img_frame, "set_h_size_flags", 3);
    obj_set_int(img_frame, "set_mouse_filter", 2); /* MOUSE_FILTER_IGNORE */
    {
        GdColor bg = { 0.03f, 0.04f, 0.06f, 0.92f };
        GdColor bd = { 0.20f, 0.26f, 0.34f, 0.70f };
        GdVariant v_sb = {0};
        make_stylebox_flat(bg, bd, 1, 4, 0, 0, &v_sb);
        if (fn_var_get_type(&v_sb) == GDEXT_VARIANT_TYPE_OBJECT) {
            GdVariant k = make_var_sn("panel");
            obj_call_void_2(img_frame, "add_theme_stylebox_override", &k, &v_sb);
            fn_var_destroy(&k);
            fn_var_destroy(&v_sb);
        }
    }

    obj_set_str(g_photo_rect, "set_name", "PhotoTexture");
    obj_set_vec2(g_photo_rect, "set_custom_minimum_size", (float)PHOTO_IMG_W, (float)PHOTO_IMG_H);
    obj_set_int(g_photo_rect, "set_expand_mode", 1);  /* EXPAND_IGNORE_SIZE */
    obj_set_int(g_photo_rect, "set_stretch_mode", 5); /* STRETCH_KEEP_ASPECT_CENTERED */
    obj_set_int(g_photo_rect, "set_mouse_filter", 2); /* MOUSE_FILTER_IGNORE */

    obj_set_str(g_placeholder_lbl, "set_name", "PlaceholderLabel");
    obj_set_int(g_placeholder_lbl, "set_horizontal_alignment", 1); /* CENTER */
    obj_set_int(g_placeholder_lbl, "set_vertical_alignment", 1);   /* CENTER */
    obj_set_int(g_placeholder_lbl, "set_autowrap_mode", 2);        /* AUTOWRAP_WORD */
    obj_set_theme_font_size(g_placeholder_lbl, "font_size", 13);
    obj_set_theme_color(g_placeholder_lbl, "font_color", 0.70f, 0.76f, 0.84f, 0.90f);
    obj_set_bool(g_placeholder_lbl, "set_visible", 0);
    obj_set_int(g_placeholder_lbl, "set_mouse_filter", 2);

    /* Compact 2-line Tech Summary below image */
    obj_set_str(g_summary_line1, "set_name", "TechSummaryLine1");
    obj_set_int(g_summary_line1, "set_autowrap_mode", 2); /* AUTOWRAP_WORD */
    obj_set_theme_font_size(g_summary_line1, "font_size", 11);
    obj_set_theme_color(g_summary_line1, "font_color", 0.88f, 0.92f, 0.96f, 0.98f);
    obj_set_int(g_summary_line1, "set_mouse_filter", 2);
    obj_set_bool(g_summary_line1, "set_visible", 0);

    obj_set_str(g_summary_line2, "set_name", "TechSummaryLine2");
    obj_set_int(g_summary_line2, "set_autowrap_mode", 2); /* AUTOWRAP_WORD */
    obj_set_theme_font_size(g_summary_line2, "font_size", 10);
    obj_set_theme_color(g_summary_line2, "font_color", 0.66f, 0.74f, 0.82f, 0.95f);
    obj_set_int(g_summary_line2, "set_mouse_filter", 2);
    obj_set_bool(g_summary_line2, "set_visible", 0);

    /* Do NOT pre-assemble subtree before entering SceneTree:
     * in Godot 4.8, Container ENTER_TREE queries children's minimum size before
     * descendants receive ENTER_TREE/theme_cache, crashing Label::_shape().
     * Children are attached strictly top-down once g_window_panel is live. */
    (void)vbox;
    (void)header;
    (void)img_frame;

    g_ui_created = 1;
    log_msg("Photo Window UI nodes created (staged top-down attach)");
}

static GDExtensionObjectPtr find_first_child_of_class(GDExtensionObjectPtr parent, const char *cls_name, int max_depth) {
    if (!parent || !cls_name || max_depth < 0) return NULL;
    GdVariant v_node = make_var_obj(parent);
    GdVariant v_children = {0};
    GDExtensionObjectPtr found = NULL;
    if (call_method_opt(&v_node, "get_children", NULL, 0, &v_children, 0) &&
        fn_var_get_type(&v_children) == GDEXT_VARIANT_TYPE_ARRAY) {
        GdVariant v_size = {0};
        if (call_method_opt(&v_children, "size", NULL, 0, &v_size, 0)) {
            int64_t count = 0;
            ctor_int_from_var(&count, &v_size);
            fn_var_destroy(&v_size);
            for (int64_t i = 0; i < count && !found; i++) {
                GdVariant v_elem = {0};
                GDExtensionBool valid = 0, oob = 0;
                fn_var_get_indexed(&v_children, i, &v_elem, &valid, &oob);
                if (valid && fn_var_get_type(&v_elem) == GDEXT_VARIANT_TYPE_OBJECT) {
                    GDExtensionObjectPtr child = NULL;
                    ctor_obj_from_var(&child, &v_elem);
                    char cls_buf[64] = {0};
                    GdVariant v_cls = {0};
                    if (call_method_opt(&v_elem, "get_class", NULL, 0, &v_cls, 0)) {
                        var_to_cstr(&v_cls, cls_buf, sizeof(cls_buf));
                        fn_var_destroy(&v_cls);
                    }
                    if (strcmp(cls_buf, cls_name) == 0) {
                        found = child;
                    } else if (max_depth > 0 && child) {
                        found = find_first_child_of_class(child, cls_name, max_depth - 1);
                    }
                }
                fn_var_destroy(&v_elem);
            }
        }
    }
    fn_var_destroy(&v_children);
    fn_var_destroy(&v_node);
    return found;
}

static void attach_trigger_to_heading(GDExtensionObjectPtr heading, GdVariant *v_game_font) {
    if (!heading) return;

    int64_t hid = obj_get_instance_id(heading);
    if (hid != 0 && hid == g_heading_id && g_trigger_btn != NULL) {
        return; /* already attached to this heading */
    }

    GDExtensionObjectPtr existing = find_child_named(heading, "AircraftPhotoTrigger", 0);
    if (existing) {
        g_trigger_btn = existing;
        g_heading_id = hid;
        g_trigger_id = obj_get_instance_id(existing);
        g_last_trigger_pressed = obj_get_bool(existing, "is_pressed");
        return;
    }

    GDExtensionObjectPtr btn = construct_class("Button");
    if (!btn) return;

    obj_set_theme_font(btn, v_game_font);

    obj_set_str(btn, "set_name", "AircraftPhotoTrigger");
    obj_set_str(btn, "set_text", "PH");
    obj_set_str(btn, "set_tooltip_text", "Aircraft Photo");
    obj_set_vec2(btn, "set_custom_minimum_size", (float)PHOTO_TRIGGER_SIZE, (float)PHOTO_TRIGGER_SIZE);
    obj_set_int(btn, "set_focus_mode", 0); /* FOCUS_NONE */
    obj_set_bool(btn, "set_toggle_mode", 1);
    obj_set_int(btn, "set_v_size_flags", 4); /* SIZE_SHRINK_CENTER */
    obj_set_int(btn, "set_h_size_flags", 0);
    obj_set_theme_font_size(btn, "font_size", 10);
    obj_set_theme_color(btn, "font_color", 0.86f, 0.92f, 0.98f, 1.0f);
    {
        GdColor n = { 0.12f, 0.16f, 0.22f, 0.85f };
        GdColor h = { 0.18f, 0.28f, 0.40f, 0.95f };
        GdColor p = { 0.16f, 0.42f, 0.62f, 0.95f };
        GdColor b = { 0.32f, 0.44f, 0.56f, 0.80f };
        set_button_styles(btn, n, h, p, b, 4, 2, 0);
    }

    obj_add_child(heading, btn, 1); /* call_deferred */
    g_trigger_btn = btn;
    g_heading_id = hid;
    g_trigger_id = obj_get_instance_id(btn);
    g_last_trigger_pressed = 0;

    log_msg("Photo Trigger embedded into FlightPanel heading (hid=%lld, btn=%lld)",
            (long long)g_heading_id, (long long)g_trigger_id);
}

static void reset_ui_state(void) {
    g_ui_created = 0;
    g_ui_attached = 0;
    g_hud_id = 0;
    g_canvas_layer = NULL;
    g_window_panel = NULL;
    g_vbox = NULL;
    g_header = NULL;
    g_img_frame = NULL;
    g_title_label = NULL;
    g_close_btn = NULL;
    g_photo_rect = NULL;
    g_placeholder_lbl = NULL;
    g_summary_line1 = NULL;
    g_summary_line2 = NULL;
    g_trigger_btn = NULL;
    g_heading_id = 0;
    g_trigger_id = 0;
    g_last_trigger_pressed = 0;
    g_last_esc_pressed = 0;
    g_last_lmb_pressed = 0;
    g_last_vp_w = 0;
    g_last_vp_h = 0;
    g_last_logged_flight_key_hash = 0;
    photo_drag_end(&g_drag);
    memset(&g_cur_flight, 0, sizeof(g_cur_flight));
    clear_cached_texture();
    photo_fsm_handle(&g_fsm, PHOTO_EVT_LEFT_SHIFT_TO_MENU, NULL);
}

static void extract_string_prop(GDExtensionObjectPtr obj, const char *prop, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    GdVariant v = {0};
    if (obj_get_prop(obj, prop, &v)) {
        if (fn_var_get_type(&v) == GDEXT_VARIANT_TYPE_STRING) {
            var_to_cstr(&v, out, out_sz);
        }
        fn_var_destroy(&v);
    }
}

static int extract_dict_or_obj_field(GdVariant *container, const char *key, GdVariant *out_val) {
    memset(out_val, 0, sizeof(*out_val));
    if (!container || !key) return 0;
    int32_t t = fn_var_get_type(container);
    if (t == GDEXT_VARIANT_TYPE_OBJECT) {
        GDExtensionObjectPtr obj = NULL;
        ctor_obj_from_var(&obj, container);
        return obj ? obj_get_prop(obj, key, out_val) : 0;
    }
    if (t == GDEXT_VARIANT_TYPE_DICTIONARY) {
        GdVariant vk = make_var_str(key);
        const GdVariant *args[1] = { &vk };
        int ok = call_method_opt(container, "get", args, 1, out_val, 0);
        fn_var_destroy(&vk);
        if (!ok || fn_var_get_type(out_val) == GDEXT_VARIANT_TYPE_NIL) {
            fn_var_destroy(out_val);
            memset(out_val, 0, sizeof(*out_val));
            return 0;
        }
        return 1;
    }
    return 0;
}

static void extract_dict_or_obj_str(
    GdVariant *container,
    const char *const *keys,
    size_t n_keys,
    char *out,
    size_t out_sz
) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    for (size_t i = 0; i < n_keys && !out[0]; i++) {
        GdVariant vr = {0};
        if (extract_dict_or_obj_field(container, keys[i], &vr)) {
            if (fn_var_get_type(&vr) == GDEXT_VARIANT_TYPE_STRING) {
                var_to_cstr(&vr, out, out_sz);
            }
            fn_var_destroy(&vr);
        }
    }
}

static void extract_dict_or_obj_int(GdVariant *container, const char *key, int *out_val) {
    if (!out_val) return;
    GdVariant vr = {0};
    if (extract_dict_or_obj_field(container, key, &vr)) {
        var_to_int(&vr, out_val);
        fn_var_destroy(&vr);
    }
}

static void extract_flight_from_obj(GDExtensionObjectPtr flight, FlightSnapshot *snap) {
    if (!flight || !snap) return;

    extract_string_prop(flight, "callsign", snap->callsign, sizeof(snap->callsign));
    if (!snap->callsign[0]) extract_string_prop(flight, "name", snap->callsign, sizeof(snap->callsign));

    GdVariant v_type = {0};
    if (obj_get_prop(flight, "type", &v_type)) {
        int32_t tt = fn_var_get_type(&v_type);
        if (tt == GDEXT_VARIANT_TYPE_STRING) {
            var_to_cstr(&v_type, snap->icao, sizeof(snap->icao));
        } else if (tt == GDEXT_VARIANT_TYPE_OBJECT || tt == GDEXT_VARIANT_TYPE_DICTIONARY) {
            static const char *const icao_keys[] = { "icao", "code", "id", "type" };
            static const char *const name_keys[] = { "name" };
            static const char *const eng_keys[]  = { "engines" };
            static const char *const wake_keys[] = { "wake" };
            extract_dict_or_obj_str(&v_type, icao_keys, 4, snap->icao, sizeof(snap->icao));
            extract_dict_or_obj_str(&v_type, name_keys, 1, snap->type_name, sizeof(snap->type_name));
            extract_dict_or_obj_str(&v_type, eng_keys,  1, snap->engines, sizeof(snap->engines));
            extract_dict_or_obj_str(&v_type, wake_keys, 1, snap->wake, sizeof(snap->wake));
            extract_dict_or_obj_int(&v_type, "length_ft",     &snap->length_ft);
            extract_dict_or_obj_int(&v_type, "span_ft",       &snap->span_ft);
            extract_dict_or_obj_int(&v_type, "vapp_kt",       &snap->vapp_kt);
            extract_dict_or_obj_int(&v_type, "vr_kt",         &snap->vr_kt);
            extract_dict_or_obj_int(&v_type, "min_runway_ft", &snap->min_runway_ft);
        }
        fn_var_destroy(&v_type);
    }

    if (!snap->icao[0]) extract_string_prop(flight, "aircraft_type", snap->icao, sizeof(snap->icao));
    if (!snap->icao[0]) extract_string_prop(flight, "icao", snap->icao, sizeof(snap->icao));
    if (!snap->icao[0]) extract_string_prop(flight, "type_code", snap->icao, sizeof(snap->icao));

    /* Operator may be a String or a Dictionary/Object like { "name": "Lufthansa", "code": "DLH" } */
    static const char *const op_props[] = { "operator", "airline", "carrier" };
    static const char *const op_code_keys[] = { "code", "icao", "id" };
    for (size_t i = 0; i < sizeof(op_props) / sizeof(op_props[0]) && !snap->operator_code[0]; i++) {
        GdVariant v_op = {0};
        if (obj_get_prop(flight, op_props[i], &v_op)) {
            int32_t ot = fn_var_get_type(&v_op);
            if (ot == GDEXT_VARIANT_TYPE_STRING) {
                var_to_cstr(&v_op, snap->operator_code, sizeof(snap->operator_code));
            } else if (ot == GDEXT_VARIANT_TYPE_DICTIONARY || ot == GDEXT_VARIANT_TYPE_OBJECT) {
                extract_dict_or_obj_str(&v_op, op_code_keys, 3, snap->operator_code, sizeof(snap->operator_code));
            }
            fn_var_destroy(&v_op);
        }
    }
}

static void extract_flight_from_panel_labels(GDExtensionObjectPtr flight_panel, char *cs, size_t cs_sz, char *icao, size_t icao_sz) {
    if (!flight_panel) return;
    /* In FlightPanel: HFlowContainer has callsign Label, next sibling Label starts with ICAO code (e.g. "C172 from AUW RWY 17") */
    GDExtensionObjectPtr hflow = find_first_child_of_class(flight_panel, "HFlowContainer", 3);
    if (hflow && !cs[0]) {
        GDExtensionObjectPtr cs_lbl = find_first_child_of_class(hflow, "Label", 1);
        if (cs_lbl) {
            GdVariant v_lbl = make_var_obj(cs_lbl);
            GdVariant v_txt = {0};
            if (call_method_opt(&v_lbl, "get_text", NULL, 0, &v_txt, 0)) {
                var_to_cstr(&v_txt, cs, cs_sz);
                fn_var_destroy(&v_txt);
            }
            fn_var_destroy(&v_lbl);
        }
    }
    if (hflow && !icao[0]) {
        GdVariant v_hf = make_var_obj(hflow);
        GdVariant v_parent = {0};
        if (call_method_opt(&v_hf, "get_parent", NULL, 0, &v_parent, 0) &&
            fn_var_get_type(&v_parent) == GDEXT_VARIANT_TYPE_OBJECT) {
            GdVariant v_children = {0};
            if (call_method_opt(&v_parent, "get_children", NULL, 0, &v_children, 0) &&
                fn_var_get_type(&v_children) == GDEXT_VARIANT_TYPE_ARRAY) {
                GdVariant v_sz = {0};
                if (call_method_opt(&v_children, "size", NULL, 0, &v_sz, 0)) {
                    int64_t cnt = 0;
                    ctor_int_from_var(&cnt, &v_sz);
                    fn_var_destroy(&v_sz);
                    int seen_hflow = 0;
                    int64_t hflow_id = obj_get_instance_id(hflow);
                    for (int64_t i = 0; i < cnt && !icao[0]; i++) {
                        GdVariant v_el = {0};
                        GDExtensionBool valid = 0, oob = 0;
                        fn_var_get_indexed(&v_children, i, &v_el, &valid, &oob);
                        if (valid && fn_var_get_type(&v_el) == GDEXT_VARIANT_TYPE_OBJECT) {
                            GDExtensionObjectPtr c = NULL;
                            ctor_obj_from_var(&c, &v_el);
                            if (c && obj_get_instance_id(c) == hflow_id) {
                                seen_hflow = 1;
                            } else if (seen_hflow && c) {
                                GdVariant v_cls = {0};
                                char cls_buf[32] = {0};
                                if (call_method_opt(&v_el, "get_class", NULL, 0, &v_cls, 0)) {
                                    var_to_cstr(&v_cls, cls_buf, sizeof(cls_buf));
                                    fn_var_destroy(&v_cls);
                                }
                                if (strcmp(cls_buf, "Label") == 0) {
                                    GdVariant v_txt = {0};
                                    char line[128] = {0};
                                    if (call_method_opt(&v_el, "get_text", NULL, 0, &v_txt, 0)) {
                                        var_to_cstr(&v_txt, line, sizeof(line));
                                        fn_var_destroy(&v_txt);
                                    }
                                    /* First whitespace-delimited token is the ICAO code */
                                    size_t k = 0;
                                    while (line[k] && line[k] != ' ' && line[k] != '\t' && line[k] != '\n' && k + 1 < icao_sz) {
                                        icao[k] = line[k];
                                        k++;
                                    }
                                    icao[k] = '\0';
                                }
                            }
                        }
                        fn_var_destroy(&v_el);
                    }
                }
            }
            fn_var_destroy(&v_children);
        }
        fn_var_destroy(&v_parent);
        fn_var_destroy(&v_hf);
    }
}

static int read_active_flight_snapshot(
    GDExtensionObjectPtr main_node,
    GDExtensionObjectPtr flight_panel,
    FlightSnapshot *out_snap
) {
    memset(out_snap, 0, sizeof(*out_snap));

    GDExtensionObjectPtr flight = NULL;
    static const char *const main_props[] = { "selected", "selected_flight", "_selected", "_selected_flight" };
    static const char *const fp_props[] = { "flight", "_flight", "current_flight", "selected_flight" };

    for (size_t i = 0; i < sizeof(fp_props) / sizeof(fp_props[0]) && !flight && flight_panel; i++) {
        GdVariant vf = {0};
        if (obj_get_prop(flight_panel, fp_props[i], &vf) &&
            fn_var_get_type(&vf) == GDEXT_VARIANT_TYPE_OBJECT) {
            ctor_obj_from_var(&flight, &vf);
        }
        fn_var_destroy(&vf);
    }
    for (size_t i = 0; i < sizeof(main_props) / sizeof(main_props[0]) && !flight && main_node; i++) {
        GdVariant vf = {0};
        if (obj_get_prop(main_node, main_props[i], &vf) &&
            fn_var_get_type(&vf) == GDEXT_VARIANT_TYPE_OBJECT) {
            ctor_obj_from_var(&flight, &vf);
        }
        fn_var_destroy(&vf);
    }

    int fp_visible = flight_panel ? node_is_visible(flight_panel) : 0;
    if (!flight && !fp_visible) {
        return 0; /* No flight selected (SELECTION_CLEARED) */
    }

    if (flight) {
        extract_flight_from_obj(flight, out_snap);
    }

    if (fp_visible && (!out_snap->callsign[0] || !out_snap->icao[0])) {
        extract_flight_from_panel_labels(flight_panel,
                                         out_snap->callsign, sizeof(out_snap->callsign),
                                         out_snap->icao, sizeof(out_snap->icao));
    }

    if (!out_snap->callsign[0] && !out_snap->icao[0]) {
        return 0;
    }

    if (!g_logged_flight_props) {
        g_logged_flight_props = 1;
        log_msg("Flight extraction: flight_obj=%p cs='%s' icao='%s' op='%s' name='%s' eng='%s' wake='%s' L=%d S=%d Vapp=%d Vr=%d RWY=%d",
                flight, out_snap->callsign, out_snap->icao, out_snap->operator_code,
                out_snap->type_name, out_snap->engines, out_snap->wake,
                out_snap->length_ft, out_snap->span_ft, out_snap->vapp_kt, out_snap->vr_kt, out_snap->min_runway_ft);
    }
    return 1;
}

static int poll_escape_key_pressed(void) {
    GdStringName sn_input = {0};
    fn_sn_new(&sn_input, "Input");
    GDExtensionObjectPtr input = fn_global_get_singleton(&sn_input);
    if (dtor_sn) dtor_sn(&sn_input);
    if (!input) return 0;

    GdVariant v_input = make_var_obj(input);
    GdVariant v_key = make_var_int(GD_KEY_ESCAPE);
    GdVariant v_ret = {0};
    const GdVariant *args[1] = { &v_key };
    int pressed = 0;

    if (call_method_opt(&v_input, "is_key_pressed", args, 1, &v_ret, 0) &&
        fn_var_get_type(&v_ret) == GDEXT_VARIANT_TYPE_BOOL) {
        GDExtensionBool b = 0;
        ctor_bool_from_var(&b, &v_ret);
        pressed = b ? 1 : 0;
    }
    fn_var_destroy(&v_ret);
    fn_var_destroy(&v_key);
    fn_var_destroy(&v_input);
    return pressed;
}

static void dump_node_children(GDExtensionObjectPtr node, int depth, int max_depth) {
    if (!node || depth > max_depth) return;
    GdVariant v_node = make_var_obj(node);
    GdVariant v_children = {0};
    if (!call_method_opt(&v_node, "get_children", NULL, 0, &v_children, 0)) {
        fn_var_destroy(&v_node);
        return;
    }
    if (fn_var_get_type(&v_children) == GDEXT_VARIANT_TYPE_ARRAY) {
        GdVariant v_size = {0};
        if (call_method_opt(&v_children, "size", NULL, 0, &v_size, 0)) {
            int64_t count = 0;
            ctor_int_from_var(&count, &v_size);
            fn_var_destroy(&v_size);
            int limit = (count > 20) ? 20 : (int)count;
            for (int i = 0; i < limit; i++) {
                GdVariant v_elem = {0};
                GDExtensionBool valid = 0, oob = 0;
                fn_var_get_indexed(&v_children, i, &v_elem, &valid, &oob);
                if (valid && fn_var_get_type(&v_elem) == GDEXT_VARIANT_TYPE_OBJECT) {
                    GDExtensionObjectPtr child = NULL;
                    ctor_obj_from_var(&child, &v_elem);
                    char name_buf[128] = {0}, cls_buf[128] = {0}, text_buf[64] = {0};
                    GdVariant v_name = {0}, v_cls = {0};
                    if (call_method_opt(&v_elem, "get_name", NULL, 0, &v_name, 0)) {
                        var_to_cstr(&v_name, name_buf, sizeof(name_buf));
                        fn_var_destroy(&v_name);
                    }
                    if (call_method_opt(&v_elem, "get_class", NULL, 0, &v_cls, 0)) {
                        var_to_cstr(&v_cls, cls_buf, sizeof(cls_buf));
                        fn_var_destroy(&v_cls);
                    }
                    if (strcmp(cls_buf, "Label") == 0 || strcmp(cls_buf, "Button") == 0) {
                        GdVariant v_txt = {0};
                        if (call_method_opt(&v_elem, "get_text", NULL, 0, &v_txt, 0)) {
                            var_to_cstr(&v_txt, text_buf, sizeof(text_buf));
                            fn_var_destroy(&v_txt);
                        }
                    }
                    if (text_buf[0]) {
                        log_msg("%*s- [%s] %s text='%s'", depth * 2, "", cls_buf, name_buf, text_buf);
                    } else {
                        log_msg("%*s- [%s] %s", depth * 2, "", cls_buf, name_buf);
                    }
                    if (depth < max_depth) {
                        dump_node_children(child, depth + 1, max_depth);
                    }
                }
                fn_var_destroy(&v_elem);
            }
        }
    }
    fn_var_destroy(&v_children);
    fn_var_destroy(&v_node);
}

static void on_startup(void) {
    init_paths_once();
    log_msg("MainLoop startup_func fired");
}

static void on_shutdown(void) {
    clear_cached_texture();
    log_msg("MainLoop shutdown_func fired");
}

static void on_frame(void) {
    g_frame_count++;
    if (g_frame_count < 30) return;

    init_paths_once();

    /* Locate Engine -> SceneTree -> root */
    GdStringName sn_engine = {0};
    fn_sn_new(&sn_engine, "Engine");
    GDExtensionObjectPtr engine = fn_global_get_singleton(&sn_engine);
    if (dtor_sn) dtor_sn(&sn_engine);
    if (!engine) return;

    GdVariant v_engine = make_var_obj(engine);
    GdVariant v_ml = {0};
    if (!call_method_opt(&v_engine, "get_main_loop", NULL, 0, &v_ml, 0) ||
        fn_var_get_type(&v_ml) != GDEXT_VARIANT_TYPE_OBJECT) {
        fn_var_destroy(&v_ml);
        fn_var_destroy(&v_engine);
        return;
    }
    fn_var_destroy(&v_engine);

    GdVariant v_root = {0};
    if (!call_method_opt(&v_ml, "get_root", NULL, 0, &v_root, 0) ||
        fn_var_get_type(&v_root) != GDEXT_VARIANT_TYPE_OBJECT) {
        fn_var_destroy(&v_root);
        fn_var_destroy(&v_ml);
        return;
    }
    fn_var_destroy(&v_ml);

    GDExtensionObjectPtr root = NULL;
    ctor_obj_from_var(&root, &v_root);
    fn_var_destroy(&v_root);
    if (!root) return;

    /* Locate Main -> HUD -> FlightPanel -> heading */
    GDExtensionObjectPtr main_node = find_child_named(root, "Main", 0);
    GDExtensionObjectPtr hud_node = NULL;
    GDExtensionObjectPtr flight_panel = NULL;

    if (main_node) {
        hud_node = find_child_named(main_node, "HUD", 0);
        if (hud_node) {
            GdVariant v_fp = {0};
            if (obj_get_prop(hud_node, "flight_panel", &v_fp) &&
                fn_var_get_type(&v_fp) == GDEXT_VARIANT_TYPE_OBJECT) {
                ctor_obj_from_var(&flight_panel, &v_fp);
            }
            fn_var_destroy(&v_fp);
            if (!flight_panel) {
                flight_panel = find_child_named(hud_node, "FlightPanel", 1);
            }
        }
        if (!flight_panel) {
            flight_panel = find_child_named(main_node, "FlightPanel", 1);
        }
    }

    int64_t cur_hud_id = hud_node ? obj_get_instance_id(hud_node) : 0;
    if (g_hud_id != 0 && cur_hud_id != g_hud_id) {
        log_msg("HUD scene changed (old=%lld new=%lld): resetting Photo Window UI",
                (long long)g_hud_id, (long long)cur_hud_id);
        reset_ui_state();
    }

    GdVariant v_game_font = {0};
    int has_game_font = 0;
    if ((!g_ui_created || g_trigger_btn == NULL) && flight_panel) {
        has_game_font = fetch_game_font(flight_panel, &v_game_font);
        if (!g_ui_created) {
            log_msg("Fetched game font from FlightPanel: ok=%d", has_game_font);
        }
    }

    if (!g_ui_created && flight_panel && has_game_font) {
        create_photo_window_ui(flight_panel, &v_game_font);
    }

    /* Top-down attach: wait for each parent to be in tree before adding children */
    if (g_ui_created && !g_ui_attached && hud_node) {
        obj_add_child(hud_node, g_window_panel, 1);
        g_ui_attached = 1;
        g_hud_id = cur_hud_id;
        log_msg("Queued Photo Window panel onto HUD=%p (id=%lld)", hud_node, (long long)g_hud_id);
    } else if (g_ui_attached == 1 && g_window_panel && obj_get_bool(g_window_panel, "is_inside_tree")) {
        obj_add_child(g_window_panel, g_vbox, 0);
        obj_add_child(g_vbox, g_header, 0);
        obj_add_child(g_header, g_title_label, 0);
        obj_add_child(g_header, g_close_btn, 0);
        obj_add_child(g_vbox, g_img_frame, 0);
        obj_add_child(g_img_frame, g_photo_rect, 0);
        obj_add_child(g_img_frame, g_placeholder_lbl, 0);
        obj_add_child(g_vbox, g_summary_line1, 0);
        obj_add_child(g_vbox, g_summary_line2, 0);
        obj_set_str(g_title_label, "set_text", "Aircraft Photo");
        g_ui_attached = 2;
        log_msg("Photo Window UI fully attached top-down and live in SceneTree!");
    }

    int trigger_live = 0;
    if (flight_panel) {
        GDExtensionObjectPtr heading = NULL;
        GdVariant v_heading = {0};
        if (obj_get_prop(flight_panel, "heading", &v_heading) &&
            fn_var_get_type(&v_heading) == GDEXT_VARIANT_TYPE_OBJECT) {
            ctor_obj_from_var(&heading, &v_heading);
        }
        fn_var_destroy(&v_heading);
        if (!heading) {
            heading = find_child_named(flight_panel, "heading", 1);
        }
        if (!heading) {
            /* In Line Up and Wait 1.1.6, FlightPanel's header row is an unnamed HFlowContainer */
            heading = find_first_child_of_class(flight_panel, "HFlowContainer", 3);
        }

        if (!g_logged_flight_card) {
            g_logged_flight_card = 1;
            char hud_cls[64] = {0};
            if (hud_node) {
                GdVariant vh = make_var_obj(hud_node);
                GdVariant vc = {0};
                if (call_method_opt(&vh, "get_class", NULL, 0, &vc, 0)) {
                    var_to_cstr(&vc, hud_cls, sizeof(hud_cls));
                    fn_var_destroy(&vc);
                }
                fn_var_destroy(&vh);
            }
            log_msg("Located Main=%p HUD=%p(%s) FlightPanel=%p heading=%p",
                    main_node, hud_node, hud_cls, flight_panel, heading);
        }

        if (heading && (g_trigger_btn != NULL || has_game_font)) {
            attach_trigger_to_heading(heading, &v_game_font);
            trigger_live = (g_trigger_btn != NULL && g_heading_id != 0);
        }
    }

    if (has_game_font) {
        fn_var_destroy(&v_game_font);
    }

    if (!trigger_live && g_trigger_btn != NULL) {
        /* FlightPanel/heading was freed (e.g. returned to menu); drop stale pointer */
        g_trigger_btn = NULL;
        g_heading_id = 0;
        g_trigger_id = 0;
        g_last_trigger_pressed = 0;
    }

    /* Auto-close if HUD was hidden (e.g. switched to main menu or airport editor without freeing HUD) */
    if (g_ui_attached == 2 && hud_node) {
        int hud_visible = node_is_visible(hud_node);
        if (!hud_visible && g_fsm.state == PHOTO_WIN_OPEN) {
            photo_drag_end(&g_drag);
            photo_fsm_handle(&g_fsm, PHOTO_EVT_LEFT_SHIFT_TO_MENU, NULL);
            obj_set_bool(g_window_panel, "set_visible", 0);
            if (g_trigger_btn && trigger_live) {
                obj_set_bool(g_trigger_btn, "set_pressed_no_signal", 0);
                g_last_trigger_pressed = 0;
            }
            memset(&g_cur_flight, 0, sizeof(g_cur_flight));
            log_msg("Photo Window CLOSED automatically (HUD hidden / left shift)");
        }
    }

    /* Live Flight selection tracking & SELECTION_CLEARED invariant */
    if (g_ui_attached == 2 && hud_node) {
        FlightSnapshot snap;
        if (read_active_flight_snapshot(main_node, flight_panel, &snap)) {
            char flight_key[sizeof(g_fsm.active_flight_key)];
            snprintf(flight_key, sizeof(flight_key), "%s|%s|%s",
                     snap.callsign, snap.icao, snap.operator_code);
            photo_fsm_handle(&g_fsm, PHOTO_EVT_FLIGHT_SELECTED, flight_key);

            if (g_fsm.state == PHOTO_WIN_OPEN && g_fsm.needs_refresh) {
                g_cur_flight = snap;
                g_fsm.needs_refresh = 0;
                refresh_photo_window_content();
                int64_t kh = hash_key_str(flight_key);
                if (kh != g_last_logged_flight_key_hash) {
                    g_last_logged_flight_key_hash = kh;
                    log_msg("Photo Window live-updated for '%s' (%s op='%s')",
                            g_cur_flight.callsign, g_cur_flight.icao, g_cur_flight.operator_code);
                }
            } else if (g_fsm.state == PHOTO_WIN_CLOSED) {
                g_cur_flight = snap;
            }
        } else {
            /* Keep Photo Window open and retain last shown flight on SELECTION_CLEARED */
            photo_fsm_handle(&g_fsm, PHOTO_EVT_SELECTION_CLEARED, NULL);
        }
    }

    /* Poll Photo Trigger click only while heading/trigger and UI are live in tree */
    if (trigger_live && g_trigger_btn && g_ui_attached == 2) {
        int pressed = obj_get_bool(g_trigger_btn, "is_pressed");
        if (pressed != g_last_trigger_pressed) {
            g_last_trigger_pressed = pressed;
            photo_fsm_handle(&g_fsm, PHOTO_EVT_TOGGLE_CLICKED, NULL);
            if (g_fsm.state == PHOTO_WIN_OPEN) {
                FlightSnapshot snap;
                if (read_active_flight_snapshot(main_node, flight_panel, &snap)) {
                    g_cur_flight = snap;
                }
                g_fsm.needs_refresh = 0;
                refresh_photo_window_content();
                position_photo_window(root, flight_panel);
                obj_set_bool(g_window_panel, "set_visible", 1);
                obj_set_bool(g_trigger_btn, "set_pressed_no_signal", 1);
                g_last_lmb_pressed = poll_left_mouse_pressed();
                log_msg("Photo Window OPENED for '%s' (%s op='%s') at (%d,%d)",
                        g_cur_flight.callsign, g_cur_flight.icao, g_cur_flight.operator_code,
                        g_win_pos_x, g_win_pos_y);
            } else {
                photo_drag_end(&g_drag);
                obj_set_bool(g_window_panel, "set_visible", 0);
                obj_set_bool(g_trigger_btn, "set_pressed_no_signal", 0);
                log_msg("Photo Window CLOSED via Photo Trigger");
            }
        }
    }

    /* Poll Close '×' button click */
    if (g_close_btn && g_ui_attached == 2) {
        if (obj_get_bool(g_close_btn, "is_pressed")) {
            obj_set_bool(g_close_btn, "set_pressed_no_signal", 0);
            if (g_fsm.state == PHOTO_WIN_OPEN) {
                photo_drag_end(&g_drag);
                photo_fsm_handle(&g_fsm, PHOTO_EVT_CLOSE_CLICKED, NULL);
                obj_set_bool(g_window_panel, "set_visible", 0);
                if (g_trigger_btn && trigger_live) {
                    obj_set_bool(g_trigger_btn, "set_pressed_no_signal", 0);
                    g_last_trigger_pressed = 0;
                }
                log_msg("Photo Window CLOSED via Close button");
            }
        }
    }

    /* Poll header dragging & viewport resize clamping while Photo Window is open */
    if (g_ui_attached == 2 && g_fsm.state == PHOTO_WIN_OPEN && g_window_panel && g_header) {
        int vp_w = 1280, vp_h = 720;
        get_viewport_size(root, &vp_w, &vp_h);
        int win_w = PHOTO_WIN_W, win_h = PHOTO_WIN_H;
        get_window_effective_size(&win_w, &win_h);

        if (vp_w != g_last_vp_w || vp_h != g_last_vp_h) {
            g_last_vp_w = vp_w;
            g_last_vp_h = vp_h;
            int cx = g_win_pos_x, cy = g_win_pos_y;
            photo_clamp_window_pos(g_win_pos_x, g_win_pos_y, win_w, win_h, vp_w, vp_h, &cx, &cy);
            if (cx != g_win_pos_x || cy != g_win_pos_y) {
                g_win_pos_x = cx;
                g_win_pos_y = cy;
                obj_set_vec2(g_window_panel, "set_position", (float)cx, (float)cy);
                log_msg("Viewport changed to %dx%d: clamped Photo Window to (%d,%d)", vp_w, vp_h, cx, cy);
            }
        }

        int lmb_now = poll_left_mouse_pressed();
        int mx = 0, my = 0;
        int has_mouse = get_mouse_pos(root, &mx, &my);

        if (lmb_now && !g_last_lmb_pressed && has_mouse) {
            GdRect2 hdr_r = {0};
            GdRect2 cls_r = {0};
            int in_hdr = get_control_global_rect(g_header, &hdr_r) &&
                         photo_point_in_rect(mx, my, (int)hdr_r.x, (int)hdr_r.y, (int)hdr_r.w, (int)hdr_r.h);
            int in_cls = get_control_global_rect(g_close_btn, &cls_r) &&
                         photo_point_in_rect(mx, my, (int)cls_r.x, (int)cls_r.y, (int)cls_r.w, (int)cls_r.h);
            if (in_hdr && !in_cls) {
                photo_drag_begin(&g_drag, mx, my, g_win_pos_x, g_win_pos_y);
            }
        } else if (g_drag.dragging && lmb_now && has_mouse) {
            int nx = g_win_pos_x, ny = g_win_pos_y;
            photo_drag_update(&g_drag, mx, my, win_w, win_h, vp_w, vp_h, &nx, &ny);
            if (nx != g_win_pos_x || ny != g_win_pos_y) {
                g_win_pos_x = nx;
                g_win_pos_y = ny;
                obj_set_vec2(g_window_panel, "set_position", (float)nx, (float)ny);
            }
        } else if (g_drag.dragging && !lmb_now) {
            photo_drag_end(&g_drag);
            g_config.window_x = g_win_pos_x;
            g_config.window_y = g_win_pos_y;
            int saved = photo_config_save(g_cfg_path, &g_config);
            log_msg("Saved Photo Window position (%d,%d) to %s (ok=%d, photos_dir='%s')",
                    g_config.window_x, g_config.window_y, g_cfg_path, saved, g_config.photos_dir);
        }

        g_last_lmb_pressed = lmb_now;
    }

    /* Poll Esc key ONLY while Photo Window is open (does not interfere when closed) */
    if (g_ui_attached == 2) {
        int esc_now = poll_escape_key_pressed();
        if (esc_now && !g_last_esc_pressed && g_fsm.state == PHOTO_WIN_OPEN) {
            photo_drag_end(&g_drag);
            photo_fsm_handle(&g_fsm, PHOTO_EVT_ESC_PRESSED, NULL);
            obj_set_bool(g_window_panel, "set_visible", 0);
            if (g_trigger_btn && trigger_live) {
                obj_set_bool(g_trigger_btn, "set_pressed_no_signal", 0);
                g_last_trigger_pressed = 0;
            }
            log_msg("Photo Window CLOSED via Esc");
        }
        g_last_esc_pressed = esc_now;
    }
}

static void proxy_initialize(void *userdata, int32_t p_level) {
    init_paths_once();
    log_msg("proxy_initialize(level=%d)", p_level);
    if (g_orig_initialize) {
        g_orig_initialize(userdata, p_level);
    }
    if (p_level == 2) { /* GDEXTENSION_INITIALIZATION_SCENE */
        if (fn_reg_ml_cb && g_library) {
            GDExtensionMainLoopCallbacks cbs = { on_startup, on_shutdown, on_frame };
            fn_reg_ml_cb(g_library, &cbs);
            log_msg("register_main_loop_callbacks registered");
        } else {
            log_msg("WARNING: register_main_loop_callbacks unavailable");
        }
    }
}

static void proxy_deinitialize(void *userdata, int32_t p_level) {
    log_msg("proxy_deinitialize(level=%d)", p_level);
    if (g_orig_deinitialize) {
        g_orig_deinitialize(userdata, p_level);
    }
}

__declspec(dllexport) GDExtensionBool luaw_geometry_init(
    GDExtensionInterfaceGetProcAddress p_get_proc_address,
    GDExtensionClassLibraryPtr p_library,
    GDExtensionInitialization *r_initialization
) {
    init_paths_once();
    log_msg("luaw_geometry_init entered");
    g_library = p_library;

    /* Resolve GDExtension API functions */
    fn_get_godot_version = (PFN_get_godot_version)p_get_proc_address("get_godot_version");
    fn_global_get_singleton = (PFN_global_get_singleton)p_get_proc_address("global_get_singleton");
    fn_sn_new = (PFN_string_name_new_with_utf8_chars)p_get_proc_address("string_name_new_with_utf8_chars");
    fn_str_new = (PFN_string_new_with_utf8_chars)p_get_proc_address("string_new_with_utf8_chars");
    fn_str_to_utf8 = (PFN_string_to_utf8_chars)p_get_proc_address("string_to_utf8_chars");
    fn_var_from_type = (PFN_get_variant_from_type_constructor)p_get_proc_address("get_variant_from_type_constructor");
    fn_var_to_type = (PFN_get_variant_to_type_constructor)p_get_proc_address("get_variant_to_type_constructor");
    fn_ptr_dtor = (PFN_variant_get_ptr_destructor)p_get_proc_address("variant_get_ptr_destructor");
    fn_var_destroy = (PFN_variant_destroy)p_get_proc_address("variant_destroy");
    fn_var_get_type = (PFN_variant_get_type)p_get_proc_address("variant_get_type");
    fn_var_call = (PFN_variant_call)p_get_proc_address("variant_call");
    fn_var_get_indexed = (PFN_variant_get_indexed)p_get_proc_address("variant_get_indexed");
    fn_var_stringify = (PFN_variant_stringify)p_get_proc_address("variant_stringify");
    fn_construct_obj = (PFN_classdb_construct_object2)p_get_proc_address("classdb_construct_object3");
    if (fn_construct_obj) {
        g_construct_api_ver = 3;
    } else {
        fn_construct_obj = (PFN_classdb_construct_object2)p_get_proc_address("classdb_construct_object2");
        if (fn_construct_obj) {
            g_construct_api_ver = 2;
        } else {
            fn_construct_obj = (PFN_classdb_construct_object2)p_get_proc_address("classdb_construct_object");
            if (fn_construct_obj) g_construct_api_ver = 1;
        }
    }
    log_msg("Resolved classdb_construct_object v%d (%p)", g_construct_api_ver, fn_construct_obj);
    fn_reg_ml_cb = (PFN_register_main_loop_callbacks)p_get_proc_address("register_main_loop_callbacks");

    if (fn_get_godot_version) {
        GDExtensionGodotVersion ver = {0};
        fn_get_godot_version(&ver);
        log_msg("Godot version: %u.%u.%u (%s)", ver.major, ver.minor, ver.patch, ver.string ? ver.string : "");
    }

    if (fn_var_from_type && fn_var_to_type && fn_ptr_dtor) {
        ctor_var_from_obj = fn_var_from_type(GDEXT_VARIANT_TYPE_OBJECT);
        ctor_var_from_bool = fn_var_from_type(GDEXT_VARIANT_TYPE_BOOL);
        ctor_var_from_int = fn_var_from_type(GDEXT_VARIANT_TYPE_INT);
        ctor_var_from_str = fn_var_from_type(GDEXT_VARIANT_TYPE_STRING);
        ctor_var_from_sn = fn_var_from_type(GDEXT_VARIANT_TYPE_STRING_NAME);
        ctor_var_from_vec2 = fn_var_from_type(GDEXT_VARIANT_TYPE_VECTOR2);
        ctor_var_from_color = fn_var_from_type(GDEXT_VARIANT_TYPE_COLOR);
        ctor_obj_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_OBJECT);
        ctor_bool_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_BOOL);
        ctor_int_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_INT);
        ctor_float_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_FLOAT);
        ctor_str_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_STRING);
        ctor_vec2_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_VECTOR2);
        ctor_rect2_from_var = fn_var_to_type(GDEXT_VARIANT_TYPE_RECT2);
        dtor_str = fn_ptr_dtor(GDEXT_VARIANT_TYPE_STRING);
        dtor_sn = fn_ptr_dtor(GDEXT_VARIANT_TYPE_STRING_NAME);
    }

    /* Load original libluawgeometry DLL from same folder */
    wchar_t orig_path[MAX_PATH];
    HMODULE self = NULL;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCWSTR)&luaw_geometry_init,
        &self
    );
    GetModuleFileNameW(self, orig_path, MAX_PATH);
    wchar_t *slash = wcsrchr(orig_path, L'\\');
    if (slash) *(slash + 1) = L'\0';
    wcscat_s(orig_path, MAX_PATH, L"libluawgeometry.windows.template_release.x86_64.orig.dll");

    g_orig_mod = LoadLibraryW(orig_path);
    if (!g_orig_mod) {
        log_msg("ERROR: Failed to load original DLL (err=%lu)", GetLastError());
        return 0;
    }

    PFN_orig_init orig_init = (PFN_orig_init)GetProcAddress(g_orig_mod, "luaw_geometry_init");
    if (!orig_init) {
        log_msg("ERROR: luaw_geometry_init not found in original DLL");
        return 0;
    }

    GDExtensionBool ok = orig_init(p_get_proc_address, p_library, r_initialization);
    log_msg("Original luaw_geometry_init returned %d (min_level=%d)",
            (int)ok, r_initialization->minimum_initialization_level);
    if (!ok) return 0;

    g_orig_initialize = r_initialization->initialize;
    g_orig_deinitialize = r_initialization->deinitialize;
    r_initialization->initialize = proxy_initialize;
    r_initialization->deinitialize = proxy_deinitialize;

    return 1;
}
