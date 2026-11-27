#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    SettingsState *state;
    GPtrArray *cursor_themes; /* char* */
    GPtrArray *icon_themes;   /* char* */

    GtkWidget *cursor_dropdown;
    GtkWidget *size_dropdown;
    GtkWidget *icon_dropdown;
    GtkWidget *cursor_preview_box;
    GtkWidget *icon_preview_box;
} IconsPageCtx;

static void free_icons_ctx(gpointer data) {
    IconsPageCtx *ctx = (IconsPageCtx *)data;
    if (!ctx) return;
    if (ctx->cursor_themes) g_ptr_array_free(ctx->cursor_themes, TRUE);
    if (ctx->icon_themes) g_ptr_array_free(ctx->icon_themes, TRUE);
    g_free(ctx);
}

static gboolean ptr_array_contains_str(GPtrArray *arr, const char *s) {
    for (guint i = 0; i < arr->len; i++) {
        if (g_strcmp0((const char *)g_ptr_array_index(arr, i), s) == 0)
            return TRUE;
    }
    return FALSE;
}

static gint cmp_str_ptr(gconstpointer a, gconstpointer b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return g_ascii_strcasecmp(sa, sb);
}

static void scan_icon_and_cursor_themes(GPtrArray *cursors, GPtrArray *icons) {
    char *home_icons = g_build_filename(g_get_home_dir(), ".icons", NULL);
    char *local_icons = g_build_filename(g_get_user_data_dir(), "icons", NULL);
    const char *dirs[] = {"/usr/share/icons", local_icons, home_icons, NULL};

    for (int d = 0; dirs[d] != NULL; d++) {
        if (!g_file_test(dirs[d], G_FILE_TEST_IS_DIR))
            continue;
        GDir *gd = g_dir_open(dirs[d], 0, NULL);
        if (!gd)
            continue;
        const char *ent;
        while ((ent = g_dir_read_name(gd)) != NULL) {
            if (*ent == '.' || g_strcmp0(ent, "default") == 0 || g_strcmp0(ent, "hicolor") == 0)
                continue;
            char *theme_dir = g_build_filename(dirs[d], ent, NULL);
            if (!g_file_test(theme_dir, G_FILE_TEST_IS_DIR)) {
                g_free(theme_dir);
                continue;
            }
            char *cur_sub = g_build_filename(theme_dir, "cursors", NULL);
            char *idx_file = g_build_filename(theme_dir, "index.theme", NULL);

            if (g_file_test(cur_sub, G_FILE_TEST_IS_DIR)) {
                if (!ptr_array_contains_str(cursors, ent))
                    g_ptr_array_add(cursors, g_strdup(ent));
            }
            if (g_file_test(idx_file, G_FILE_TEST_IS_REGULAR)) {
                GKeyFile *kf = g_key_file_new();
                if (g_key_file_load_from_file(kf, idx_file, G_KEY_FILE_NONE, NULL)) {
                    gboolean hidden = g_key_file_get_boolean(kf, "Icon Theme", "Hidden", NULL);
                    gboolean has_dirs = g_key_file_has_key(kf, "Icon Theme", "Directories", NULL);
                    if (!hidden && has_dirs && !ptr_array_contains_str(icons, ent))
                        g_ptr_array_add(icons, g_strdup(ent));
                }
                g_key_file_free(kf);
            }
            g_free(cur_sub);
            g_free(idx_file);
            g_free(theme_dir);
        }
        g_dir_close(gd);
    }
    g_free(home_icons);
    g_free(local_icons);

    if (cursors->len == 0)
        g_ptr_array_add(cursors, g_strdup("Adwaita"));
    if (icons->len == 0)
        g_ptr_array_add(icons, g_strdup("Adwaita"));

    g_ptr_array_sort(cursors, cmp_str_ptr);
    g_ptr_array_sort(icons, cmp_str_ptr);
}

static void get_active_cursor_and_icons(char **out_cursor, int *out_size, char **out_icon) {
    *out_cursor = NULL;
    *out_size = 24;
    *out_icon = NULL;

    char *wf_path = get_wayfire_ini_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, wf_path, G_KEY_FILE_NONE, NULL)) {
        if (g_key_file_has_key(kf, "input", "cursor_theme", NULL))
            *out_cursor = g_key_file_get_string(kf, "input", "cursor_theme", NULL);
        if (g_key_file_has_key(kf, "input", "cursor_size", NULL))
            *out_size = CLAMP(g_key_file_get_integer(kf, "input", "cursor_size", NULL), 16, 64);
    }
    g_key_file_free(kf);
    g_free(wf_path);

    GSettingsSchemaSource *src = g_settings_schema_source_get_default();
    if (src) {
        GSettingsSchema *schema = g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE);
        if (schema) {
            GSettings *gs = g_settings_new("org.gnome.desktop.interface");
            if (!*out_cursor || g_strcmp0(*out_cursor, "default") == 0) {
                g_free(*out_cursor);
                *out_cursor = g_settings_get_string(gs, "cursor-theme");
            }
            *out_icon = g_settings_get_string(gs, "icon-theme");
            g_object_unref(gs);
            g_settings_schema_unref(schema);
        }
    }
    if (!*out_cursor || **out_cursor == '\0') {
        g_free(*out_cursor);
        *out_cursor = g_strdup("Adwaita");
    }
    if (!*out_icon || **out_icon == '\0') {
        g_free(*out_icon);
        *out_icon = g_strdup("Adwaita");
    }
}

static const int k_cursor_sizes[] = {24, 28, 32, 36, 48};
static const char *const k_cursor_size_labels[] = {
    "24 px  (Standard)",
    "28 px  (Medium)",
    "32 px  (Large)",
    "36 px  (Extra Large)",
    "48 px  (HiDPI 2x)",
    NULL};

static GdkTexture *load_xcursor_glyph_texture(const char *theme_name, const char *const *names, int target_px) {
    char *home_icons = g_build_filename(g_get_home_dir(), ".icons", NULL);
    char *local_icons = g_build_filename(g_get_user_data_dir(), "icons", NULL);
    const char *bases[] = {home_icons, local_icons, "/usr/share/icons", NULL};

    GdkTexture *result = NULL;
    for (int b = 0; bases[b] != NULL && !result; b++) {
        for (int n = 0; names[n] != NULL && !result; n++) {
            char *path = g_build_filename(bases[b], theme_name, "cursors", names[n], NULL);
            gchar *data = NULL;
            gsize len = 0;
            if (g_file_get_contents(path, &data, &len, NULL) && len >= 28 && memcmp(data, "Xcur", 4) == 0) {
                const guint8 *u = (const guint8 *)data;
                guint32 hdr_size = u[4] | (u[5] << 8) | (u[6] << 16) | ((guint32)u[7] << 24);
                guint32 ntoc = u[12] | (u[13] << 8) | (u[14] << 16) | ((guint32)u[15] << 24);
                guint32 best_pos = 0;
                int best_diff = 999999;

                for (guint32 i = 0; i < ntoc && hdr_size + (i + 1) * 12 <= len; i++) {
                    const guint8 *e = u + hdr_size + i * 12;
                    guint32 type = e[0] | (e[1] << 8) | (e[2] << 16) | ((guint32)e[3] << 24);
                    guint32 subtype = e[4] | (e[5] << 8) | (e[6] << 16) | ((guint32)e[7] << 24);
                    guint32 pos = e[8] | (e[9] << 8) | (e[10] << 16) | ((guint32)e[11] << 24);
                    if (type == 0xfffd0002u && pos + 36 <= len) {
                        int diff = abs((int)subtype - target_px);
                        if (diff < best_diff) {
                            best_diff = diff;
                            best_pos = pos;
                        }
                    }
                }

                if (best_pos > 0 && best_pos + 36 <= len) {
                    const guint8 *ch = u + best_pos;
                    guint32 ch_hdr = ch[0] | (ch[1] << 8) | (ch[2] << 16) | ((guint32)ch[3] << 24);
                    guint32 w = ch[16] | (ch[17] << 8) | (ch[18] << 16) | ((guint32)ch[19] << 24);
                    guint32 h = ch[20] | (ch[21] << 8) | (ch[22] << 16) | ((guint32)ch[23] << 24);
                    gsize px_bytes = (gsize)w * (gsize)h * 4;
                    if (w > 0 && w <= 256 && h > 0 && h <= 256 && best_pos + ch_hdr + px_bytes <= len) {
                        GBytes *bytes = g_bytes_new(ch + ch_hdr, px_bytes);
                        result = gdk_memory_texture_new((int)w, (int)h, GDK_MEMORY_B8G8R8A8_PREMULTIPLIED, bytes, (gsize)w * 4);
                        g_bytes_unref(bytes);
                    }
                }
            }
            g_free(data);
            g_free(path);
        }
    }

    g_free(home_icons);
    g_free(local_icons);
    return result;
}

static void update_preview_strips(IconsPageCtx *ctx) {
    if (!ctx) return;

    /* Rebuild Icon Preview Strip using GtkIconTheme for the selected icon theme */
    if (ctx->icon_preview_box) {
        GtkWidget *child;
        while ((child = gtk_widget_get_first_child(ctx->icon_preview_box)) != NULL)
            gtk_box_remove(GTK_BOX(ctx->icon_preview_box), child);

        guint i_idx = MIN(gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->icon_dropdown)), ctx->icon_themes->len - 1);
        const char *sel_icon = g_ptr_array_index(ctx->icon_themes, i_idx);

        GtkIconTheme *it = gtk_icon_theme_new();
        gtk_icon_theme_set_theme_name(it, sel_icon);

        const char *sample_icons[] = {
            "folder", "user-home", "utilities-terminal", "preferences-system", "image-x-generic", "text-x-generic"};
        for (size_t k = 0; k < G_N_ELEMENTS(sample_icons); k++) {
            GtkIconPaintable *paint = gtk_icon_theme_lookup_icon(
                it, sample_icons[k], NULL, 32, 1, GTK_TEXT_DIR_LTR, 0);
            GtkWidget *img = gtk_image_new_from_paintable(GDK_PAINTABLE(paint));
            gtk_image_set_pixel_size(GTK_IMAGE(img), 32);
            gtk_box_append(GTK_BOX(ctx->icon_preview_box), img);
            g_object_unref(paint);
        }
        g_object_unref(it);
    }

    /* Render actual XCursor glyphs from the selected theme folder */
    if (ctx->cursor_preview_box) {
        guint c_idx = MIN(gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->cursor_dropdown)), ctx->cursor_themes->len - 1);
        const char *sel_cur = g_ptr_array_index(ctx->cursor_themes, c_idx);
        GtkWidget *child;
        while ((child = gtk_widget_get_first_child(ctx->cursor_preview_box)) != NULL)
            gtk_box_remove(GTK_BOX(ctx->cursor_preview_box), child);

        const char *const g0[] = {"default", "left_ptr", NULL};
        const char *const g1[] = {"pointer", "hand2", "hand1", NULL};
        const char *const g2[] = {"ns-resize", "sb_v_double_arrow", "v_double_arrow", NULL};
        const char *const g3[] = {"all-scroll", "fleur", "move", NULL};
        const char *const g4[] = {"text", "xterm", NULL};
        const char *const g5[] = {"w-resize", "left_side", NULL};
        const char *const g6[] = {"nw-resize", "top_left_corner", NULL};
        const char *const g7[] = {"ew-resize", "sb_h_double_arrow", "h_double_arrow", NULL};
        const char *const g8[] = {"progress", "left_ptr_watch", "wait", NULL};
        const char *const *glyphs[] = {g0, g1, g2, g3, g4, g5, g6, g7, g8};

        for (size_t k = 0; k < G_N_ELEMENTS(glyphs); k++) {
            GdkTexture *tex = load_xcursor_glyph_texture(sel_cur, glyphs[k], 32);
            if (!tex && g_strcmp0(sel_cur, "Adwaita") != 0)
                tex = load_xcursor_glyph_texture("Adwaita", glyphs[k], 32);
            if (tex) {
                GtkWidget *pic = gtk_picture_new_for_paintable(GDK_PAINTABLE(tex));
                gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
                gtk_widget_set_size_request(pic, 28, 28);
                gtk_widget_set_cursor_from_name(pic, glyphs[k][0]);
                gtk_box_append(GTK_BOX(ctx->cursor_preview_box), pic);
                g_object_unref(tex);
            }
        }
    }
}

static void on_preview_selection_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)obj; (void)pspec;
    update_preview_strips((IconsPageCtx *)user_data);
}

static void write_gtk_settings_ini(const char *path, const char *cursor_theme, int cursor_size, const char *icon_theme) {
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    g_key_file_set_string(kf, "Settings", "gtk-cursor-theme-name", cursor_theme);
    g_key_file_set_integer(kf, "Settings", "gtk-cursor-theme-size", cursor_size);
    g_key_file_set_string(kf, "Settings", "gtk-icon-theme-name", icon_theme);
    g_key_file_save_to_file(kf, path, NULL);
    g_key_file_free(kf);
}

static void on_apply_icons_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    IconsPageCtx *ctx = (IconsPageCtx *)user_data;
    if (!ctx) return;

    guint c_idx = MIN(gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->cursor_dropdown)), ctx->cursor_themes->len - 1);
    const char *cursor_theme = g_ptr_array_index(ctx->cursor_themes, c_idx);

    guint s_idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->size_dropdown));
    int cursor_size = (s_idx < G_N_ELEMENTS(k_cursor_sizes)) ? k_cursor_sizes[s_idx] : 24;

    guint i_idx = MIN(gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->icon_dropdown)), ctx->icon_themes->len - 1);
    const char *icon_theme = g_ptr_array_index(ctx->icon_themes, i_idx);

    const char *home = g_get_home_dir();
    const char *cfg_dir = g_get_user_config_dir();

    /* 1. Update ~/.config/wayfire.ini [input] */
    char *wf_path = get_wayfire_ini_path();
    GKeyFile *wkf = g_key_file_new();
    g_key_file_load_from_file(wkf, wf_path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    g_key_file_set_string(wkf, "input", "cursor_theme", cursor_theme);
    g_key_file_set_integer(wkf, "input", "cursor_size", cursor_size);
    g_key_file_save_to_file(wkf, wf_path, NULL);
    g_key_file_free(wkf);
    g_free(wf_path);

    /* 2. Update ~/.icons/default/index.theme */
    char *def_idx = g_build_filename(home, ".icons", "default", "index.theme", NULL);
    char *def_dir = g_path_get_dirname(def_idx);
g_mkdir_with_parents(def_dir, 0755);
char *idx_txt = g_strdup_printf("[Icon Theme]\nName=Default\nComment=Default Cursor Theme\nInherits=%s\n", cursor_theme);
g_file_set_contents(def_idx, idx_txt, -1, NULL);
g_free(idx_txt);
g_free(def_dir);
g_free(def_idx);
/* 3. Update GTK3 & GTK4 settings.ini (host + Flatpaks) */
char *g3 = g_build_filename(cfg_dir, "gtk-3.0", "settings.ini", NULL);
char *g4 = g_build_filename(cfg_dir, "gtk-4.0", "settings.ini", NULL);
write_gtk_settings_ini(g3, cursor_theme, cursor_size, icon_theme);
write_gtk_settings_ini(g4, cursor_theme, cursor_size, icon_theme);
g_free(g3);
g_free(g4);
char *var_app = g_build_filename(home, ".var", "app", NULL);
if (g_file_test(var_app, G_FILE_TEST_IS_DIR)) {
GDir *vd = g_dir_open(var_app, 0, NULL);
if (vd) {
const char *app_ent;
while ((app_ent = g_dir_read_name(vd)) != NULL) {
char *fg3 = g_build_filename(var_app, app_ent, "config", "gtk-3.0", "settings.ini", NULL);
char *fg4 = g_build_filename(var_app, app_ent, "config", "gtk-4.0", "settings.ini", NULL);
write_gtk_settings_ini(fg3, cursor_theme, cursor_size, icon_theme);
write_gtk_settings_ini(fg4, cursor_theme, cursor_size, icon_theme);
g_free(fg3);
g_free(fg4);
}
g_dir_close(vd);
}
}
g_free(var_app);
/* 4. Update Qt / KDE configs (~/.config/kcminputrc, kdeglobals, qt5ct, qt6ct) */
char *kcm_path = g_build_filename(cfg_dir, "kcminputrc", NULL);
GKeyFile *kkcm = g_key_file_new();
g_key_file_load_from_file(kkcm, kcm_path, G_KEY_FILE_KEEP_COMMENTS, NULL);
g_key_file_set_string(kkcm, "Mouse", "cursorTheme", cursor_theme);
g_key_file_set_integer(kkcm, "Mouse", "cursorSize", cursor_size);
g_key_file_save_to_file(kkcm, kcm_path, NULL);
g_key_file_free(kkcm);
g_free(kcm_path);
char *kde_path = g_build_filename(cfg_dir, "kdeglobals", NULL);
GKeyFile *kkde = g_key_file_new();
g_key_file_load_from_file(kkde, kde_path, G_KEY_FILE_KEEP_COMMENTS, NULL);
g_key_file_set_string(kkde, "Icons", "Theme", icon_theme);
g_key_file_save_to_file(kkde, kde_path, NULL);
g_key_file_free(kkde);
g_free(kde_path);
const char *qt_dirs[] = {"qt5ct", "qt6ct"};
for (size_t q = 0; q < G_N_ELEMENTS(qt_dirs); q++) {
char *qini = g_build_filename(cfg_dir, qt_dirs[q], q == 0 ? "qt5ct.conf" : "qt6ct.conf", NULL);
if (g_file_test(qini, G_FILE_TEST_IS_REGULAR)) {
GKeyFile *qkf = g_key_file_new();
g_key_file_load_from_file(qkf, qini, G_KEY_FILE_KEEP_COMMENTS, NULL);
g_key_file_set_string(qkf, "Appearance", "icon_theme", icon_theme);
g_key_file_save_to_file(qkf, qini, NULL);
g_key_file_free(qkf);
}
g_free(qini);
}
/* 5. Live-sync GSettings for running GTK3/GTK4/libadwaita apps */
GSettingsSchemaSource *src = g_settings_schema_source_get_default();
if (src) {
GSettingsSchema *schema = g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE);
if (schema) {
GSettings *gs = g_settings_new("org.gnome.desktop.interface");
g_settings_set_string(gs, "cursor-theme", cursor_theme);
g_settings_set_int(gs, "cursor-size", cursor_size);
g_settings_set_string(gs, "icon-theme", icon_theme);
g_object_unref(gs);
g_settings_schema_unref(schema);
}
}
if (ctx->state && ctx->state->status_label) {
char *msg = g_strdup_printf("Applied cursor '%s' (%dpx) & icons '%s' across desktop",
cursor_theme, cursor_size, icon_theme);
gtk_label_set_text(GTK_LABEL(ctx->state->status_label), msg);
g_free(msg);
}
}
static GtkWidget *make_section_header(const char *title) {
    GtkWidget *lbl = gtk_label_new(title);
    gtk_widget_set_halign(lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(lbl, "settings-section-header");
    return lbl;
}

static GtkWidget *make_icons_row(const char *title, const char *subtitle, GtkWidget *control) {
GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
gtk_widget_add_css_class(row, "settings-card");
GtkWidget *lb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
gtk_widget_set_hexpand(lb, TRUE);
gtk_widget_set_valign(lb, GTK_ALIGN_CENTER);
GtkWidget *t = gtk_label_new(title);
gtk_widget_set_halign(t, GTK_ALIGN_START);
gtk_widget_add_css_class(t, "settings-row-title");
GtkWidget *s = gtk_label_new(subtitle);
gtk_widget_set_halign(s, GTK_ALIGN_START);
gtk_widget_add_css_class(s, "settings-row-sub");
gtk_box_append(GTK_BOX(lb), t);
gtk_box_append(GTK_BOX(lb), s);
gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
gtk_box_append(GTK_BOX(row), lb);
gtk_box_append(GTK_BOX(row), control);
return row;
}
GtkWidget *build_icons_settings_page(SettingsState *state) {
IconsPageCtx *ctx = g_new0(IconsPageCtx, 1);
ctx->state = state;
ctx->cursor_themes = g_ptr_array_new_with_free_func(g_free);
ctx->icon_themes = g_ptr_array_new_with_free_func(g_free);
scan_icon_and_cursor_themes(ctx->cursor_themes, ctx->icon_themes);
char *active_cursor = NULL, *active_icon = NULL;
int active_size = 24;
get_active_cursor_and_icons(&active_cursor, &active_size, &active_icon);
GtkWidget *scroll = gtk_scrolled_window_new();
gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
gtk_widget_set_vexpand(scroll, TRUE);
g_object_set_data_full(G_OBJECT(scroll), "icons-ctx", ctx, free_icons_ctx);
GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
gtk_widget_add_css_class(box, "settings-page");
gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
gtk_box_append(GTK_BOX(box), make_section_header("Mouse Cursor"));
    /* Cursor Theme Dropdown */
GtkStringList *cl = gtk_string_list_new(NULL);
guint c_sel = 0;
for (guint i = 0; i < ctx->cursor_themes->len; i++) {
const char *name = g_ptr_array_index(ctx->cursor_themes, i);
gtk_string_list_append(cl, name);
if (g_strcmp0(name, active_cursor) == 0) c_sel = i;
}
ctx->cursor_dropdown = gtk_drop_down_new(G_LIST_MODEL(cl), NULL);
g_object_unref(cl);
gtk_widget_set_size_request(ctx->cursor_dropdown, 250, -1);
gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->cursor_dropdown), c_sel);
g_signal_connect(ctx->cursor_dropdown, "notify::selected", G_CALLBACK(on_preview_selection_changed), ctx);
gtk_box_append(GTK_BOX(box),
make_icons_row("Mouse Cursor Theme", "Synced across Wayfire, GTK3/4, Flatpaks & Qt", ctx->cursor_dropdown));
/* Cursor Size Dropdown */
ctx->size_dropdown = gtk_drop_down_new_from_strings(k_cursor_size_labels);
gtk_widget_set_size_request(ctx->size_dropdown, 250, -1);
guint s_sel = 0;
for (guint i = 0; i < G_N_ELEMENTS(k_cursor_sizes); i++) {
if (k_cursor_sizes[i] == active_size) { s_sel = i; break; }
}
gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->size_dropdown), s_sel);
gtk_box_append(GTK_BOX(box),
make_icons_row("Cursor Size", "Pointer scale in pixels across Wayfire & apps", ctx->size_dropdown));
/* Cursor Interactive Hover Preview Card */
GtkWidget *cur_prev = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
ctx->cursor_preview_box = cur_prev;
gtk_box_append(GTK_BOX(box),
make_icons_row("Cursor Theme Preview", "Live glyph preview from the selected XCursor theme", cur_prev));
GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_add_css_class(sep, "settings-section-sep");
    gtk_box_append(GTK_BOX(box), sep);
    gtk_box_append(GTK_BOX(box), make_section_header("Desktop & App Icons"));
    /* Icon Theme Dropdown */
GtkStringList *il = gtk_string_list_new(NULL);
guint i_sel = 0;
for (guint i = 0; i < ctx->icon_themes->len; i++) {
const char *name = g_ptr_array_index(ctx->icon_themes, i);
gtk_string_list_append(il, name);
if (g_strcmp0(name, active_icon) == 0) i_sel = i;
}
ctx->icon_dropdown = gtk_drop_down_new(G_LIST_MODEL(il), NULL);
g_object_unref(il);
gtk_widget_set_size_request(ctx->icon_dropdown, 250, -1);
gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->icon_dropdown), i_sel);
g_signal_connect(ctx->icon_dropdown, "notify::selected", G_CALLBACK(on_preview_selection_changed), ctx);
gtk_box_append(GTK_BOX(box),
make_icons_row("Desktop & App Icon Theme", "System icon pack for Blurred Files, Dock, GTK & Qt", ctx->icon_dropdown));
/* Live Icon Preview Strip */
GtkWidget *icon_prev = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
ctx->icon_preview_box = icon_prev;
gtk_box_append(GTK_BOX(box),
make_icons_row("Icon Theme Preview", "Live preview of folders, apps, and system icons", icon_prev));
/* Apply Button Row */
GtkWidget *apply_btn = gtk_button_new_with_label("Apply Cursor & Icon Theme");
gtk_widget_add_css_class(apply_btn, "settings-pill-btn");
gtk_widget_add_css_class(apply_btn, "settings-primary-btn");
g_signal_connect(apply_btn, "clicked", G_CALLBACK(on_apply_icons_clicked), ctx);
gtk_box_append(GTK_BOX(box),
make_icons_row("Apply System-Wide", "Updates Wayfire, GTK3/4, Flatpaks, Qt5/Qt6 & KDE immediately", apply_btn));
g_free(active_cursor);
g_free(active_icon);
update_preview_strips(ctx);
return scroll;
}
