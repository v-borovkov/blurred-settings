#include "settings.h"
#include <string.h>

typedef struct {
    SettingsState *state;
    char *current_path;
    char *current_mode;
    GtkWidget *preview_pic;
    GtkWidget *path_label;
    GtkWidget *mode_dropdown;
    GtkWidget *flowbox;
    GtkWidget *login_preview_pic;
    GtkWidget *login_path_label;
    GtkWidget *auto_accent_switch;
} WallpaperPageCtx;

static void free_wallpaper_ctx(gpointer data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)data;
    if (!ctx) return;
    g_free(ctx->current_path);
    g_free(ctx->current_mode);
    g_free(ctx);
}

static char *expand_tilde_path(const char *raw) {
    if (!raw || *raw == '\0') return NULL;
    if (g_str_has_prefix(raw, "~/"))
        return g_build_filename(g_get_home_dir(), raw + 2, NULL);
    return g_strdup(raw);
}

static void load_current_wallpaper_state(WallpaperPageCtx *ctx) {
    /* 1. Check ~/.config/wayfire.ini [autostart] background=... */
    char *wf_path = get_wayfire_ini_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, wf_path, G_KEY_FILE_NONE, NULL)) {
        char *bg_cmd = g_key_file_get_string(kf, "autostart", "background", NULL);
        if (bg_cmd) {
            int argc = 0;
            char **argv = NULL;
            if (g_shell_parse_argv(bg_cmd, &argc, &argv, NULL)) {
                for (int i = 0; i < argc; i++) {
                    if (g_strcmp0(argv[i], "-i") == 0 && i + 1 < argc) {
                        g_free(ctx->current_path);
                        ctx->current_path = expand_tilde_path(argv[i + 1]);
                    } else if (g_strcmp0(argv[i], "-m") == 0 && i + 1 < argc) {
                        g_free(ctx->current_mode);
                        ctx->current_mode = g_strdup(argv[i + 1]);
                    }
                }
                g_strfreev(argv);
            }
            g_free(bg_cmd);
        }
    }
    g_key_file_free(kf);
    g_free(wf_path);

    if (!ctx->current_mode || *ctx->current_mode == '\0') {
        g_free(ctx->current_mode);
        ctx->current_mode = g_strdup("fill");
    }
}

static void apply_and_save_wallpaper(WallpaperPageCtx *ctx, const char *img_path, const char *mode) {
    if (!ctx || !img_path || *img_path == '\0') return;
    const char *use_mode = (mode && *mode) ? mode : "fill";

    char *new_path = expand_tilde_path(img_path);
    char *new_mode = g_strdup(use_mode);
    g_free(ctx->current_path);
    g_free(ctx->current_mode);
    ctx->current_path = new_path;
    ctx->current_mode = new_mode;

    /* 1. Update ~/.config/wayfire.ini [autostart] background */
    char *wf_path = get_wayfire_ini_path();
    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, wf_path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    char *quoted = g_shell_quote(ctx->current_path);
    char *cmd = g_strdup_printf("swaybg -i %s -m %s &", quoted, ctx->current_mode);
    g_key_file_set_string(kf, "autostart", "background", cmd);
    GError *err = NULL;
    g_key_file_save_to_file(kf, wf_path, &err);
    g_key_file_free(kf);
    g_free(wf_path);
    g_free(cmd);

    /* 2. Apply live immediately via swaybg */
    char *live_cmd = g_strdup_printf("sh -c 'pkill -x swaybg 2>/dev/null || true; nohup swaybg -i %s -m %s >/dev/null 2>&1 &'",
                                     quoted, ctx->current_mode);
    g_spawn_command_line_async(live_cmd, NULL);
    g_free(live_cmd);
    g_free(quoted);

    /* 2b. Dynamic OKLCH Wallpaper Color Extraction */
    gboolean extracted_accent = FALSE;
    if (ctx->state && ctx->state->theme.auto_wallpaper_accent) {
        char *s_hex = NULL, *m_hex = NULL, *e_hex = NULL;
        if (oklch_extract_wallpaper_gradient(ctx->current_path, ctx->state->theme.is_light, &s_hex, &m_hex, &e_hex)) {
            theme_config_set_preset(&ctx->state->theme, "wallpaper-oklch", s_hex, m_hex, e_hex);
            apply_theme_to_settings_window(ctx->state);
            theme_config_save_and_sync(&ctx->state->theme, NULL);
            extracted_accent = TRUE;
        }
        g_free(s_hex);
        g_free(m_hex);
        g_free(e_hex);
    }

    /* 3. Update preview card & status bar */
    if (ctx->preview_pic)
        gtk_picture_set_filename(GTK_PICTURE(ctx->preview_pic), ctx->current_path);
    if (ctx->path_label) {
        char *base = g_path_get_basename(ctx->current_path);
        char *sub = g_strdup_printf("%s  (%s)", base, ctx->current_path);
        gtk_label_set_text(GTK_LABEL(ctx->path_label), sub);
        g_free(sub);
        g_free(base);
    }

    if (ctx->state && ctx->state->status_label) {
        if (err) {
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), err->message);
            g_clear_error(&err);
        } else {
            char *base = g_path_get_basename(ctx->current_path);
            char *msg = g_strdup_printf(extracted_accent
                ? "Applied '%s' (%s) & synced OKLCH dynamic accent palette"
                : "Applied wallpaper '%s' (%s) & saved to wayfire.ini",
                base, ctx->current_mode);
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), msg);
            g_free(msg);
            g_free(base);
        }
    }
}

static void apply_login_screen_wallpaper(WallpaperPageCtx *ctx, const char *src_img_path) {
    if (!ctx || !src_img_path || !g_file_test(src_img_path, G_FILE_TEST_IS_REGULAR))
        return;

    char *q_img = g_shell_quote(src_img_path);
    char *theme_src = g_build_filename(g_get_user_config_dir(), "blurred", "theme.ini", NULL);
    char *q_theme = g_shell_quote(theme_src);
    g_free(theme_src);

    char *script = g_strdup_printf(
        "mkdir -p /etc/blurred /usr/local/share/blurred_greeter && "
        "cp -f %s /usr/local/share/blurred_greeter/wallpaper.jpg && "
        "chmod 644 /usr/local/share/blurred_greeter/wallpaper.jpg && "
        "{ [ -f %s ] && cp -f %s /etc/blurred/theme.ini && chmod 644 /etc/blurred/theme.ini || true; }",
        q_img, q_theme, q_theme);
    char *q_script = g_shell_quote(script);
    char *cmd = g_strdup_printf("pkexec /bin/sh -c %s", q_script);

    gint exit_status = 0;
    GError *err = NULL;
    gboolean ok = g_spawn_command_line_sync(cmd, NULL, NULL, &exit_status, &err);

    if (ok && exit_status == 0) {
        if (ctx->login_preview_pic)
            gtk_picture_set_filename(GTK_PICTURE(ctx->login_preview_pic), "/usr/local/share/blurred_greeter/wallpaper.jpg");
        if (ctx->login_path_label) {
            char *base = g_path_get_basename(src_img_path);
            char *sub = g_strdup_printf("Synced from: %s", base);
            gtk_label_set_text(GTK_LABEL(ctx->login_path_label), sub);
            g_free(sub);
            g_free(base);
        }
        if (ctx->state && ctx->state->status_label) {
            char *base = g_path_get_basename(src_img_path);
            char *msg = g_strdup_printf("Updated Login Screen wallpaper to '%s'", base);
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), msg);
            g_free(msg);
            g_free(base);
        }
    } else if (ctx->state && ctx->state->status_label) {
        gtk_label_set_text(GTK_LABEL(ctx->state->status_label),
                           err ? err->message : "Login wallpaper update canceled");
    }

    g_clear_error(&err);
    g_free(cmd);
    g_free(q_script);
    g_free(script);
    g_free(q_theme);
    g_free(q_img);
}

static void on_use_current_for_login_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    if (ctx && ctx->current_path)
        apply_login_screen_wallpaper(ctx, ctx->current_path);
}

static void on_login_browse_done(GObject *source, GAsyncResult *res, gpointer user_data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, NULL);
    if (file) {
        char *path = g_file_get_path(file);
        if (path) {
            apply_login_screen_wallpaper(ctx, path);
            g_free(path);
        }
        g_object_unref(file);
    }
}

static void on_choose_login_wallpaper_clicked(GtkButton *btn, gpointer user_data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(btn));
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Select Login Screen Wallpaper");

    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "Images (PNG, JPG, WebP)");
    gtk_file_filter_add_mime_type(flt, "image/png");
    gtk_file_filter_add_mime_type(flt, "image/jpeg");
    gtk_file_filter_add_mime_type(flt, "image/webp");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, flt);
    gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
    g_object_unref(flt);
    g_object_unref(filters);

    char *wp_dir = g_build_filename(g_get_home_dir(), "Pictures", "Wallpapers", NULL);
    if (g_file_test(wp_dir, G_FILE_TEST_IS_DIR)) {
        GFile *init_dir = g_file_new_for_path(wp_dir);
        gtk_file_dialog_set_initial_folder(dlg, init_dir);
        g_object_unref(init_dir);
    }
    g_free(wp_dir);

    gtk_file_dialog_open(dlg, GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL, NULL, on_login_browse_done, ctx);
    g_object_unref(dlg);
}

static const char *const k_wp_modes[] = {"fill", "fit", "stretch", "center", "tile"};
static const char *const k_wp_mode_labels[] = {
    "Fill (Crop to Cover Screen)",
    "Fit (Letterbox Whole Image)",
    "Stretch (Fill Exact Aspect)",
    "Center (Original Size)",
    "Tile (Repeat Pattern)",
    NULL};

static void on_auto_accent_switched(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    if (!ctx || !ctx->state) return;
    gboolean active = gtk_switch_get_active(GTK_SWITCH(obj));
    ctx->state->theme.auto_wallpaper_accent = active;
    if (active && ctx->current_path && g_file_test(ctx->current_path, G_FILE_TEST_IS_REGULAR)) {
        char *s_hex = NULL, *m_hex = NULL, *e_hex = NULL;
        if (oklch_extract_wallpaper_gradient(ctx->current_path, ctx->state->theme.is_light, &s_hex, &m_hex, &e_hex)) {
            theme_config_set_preset(&ctx->state->theme, "wallpaper-oklch", s_hex, m_hex, e_hex);
            apply_theme_to_settings_window(ctx->state);
            if (ctx->state->status_label) {
                char *msg = g_strdup_printf("Extracted OKLCH wallpaper palette (%s -> %s -> %s)", s_hex, m_hex, e_hex);
                gtk_label_set_text(GTK_LABEL(ctx->state->status_label), msg);
                g_free(msg);
            }
        }
        g_free(s_hex);
        g_free(m_hex);
        g_free(e_hex);
    }
    theme_config_save_and_sync(&ctx->state->theme, NULL);
}

static void on_wp_mode_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    if (!ctx || !ctx->current_path) return;
    guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
    const char *m = (idx < G_N_ELEMENTS(k_wp_modes)) ? k_wp_modes[idx] : "fill";
    if (g_strcmp0(m, ctx->current_mode) != 0)
        apply_and_save_wallpaper(ctx, ctx->current_path, m);
}

static void on_wp_thumb_clicked(GtkButton *btn, gpointer user_data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    const char *path = (const char *)g_object_get_data(G_OBJECT(btn), "wp-path");
    if (ctx && path)
        apply_and_save_wallpaper(ctx, path, ctx->current_mode);
}

static void on_browse_dialog_done(GObject *source, GAsyncResult *res, gpointer user_data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, NULL);
    if (file) {
        char *path = g_file_get_path(file);
        if (path) {
            apply_and_save_wallpaper(ctx, path, ctx->current_mode);
            g_free(path);
        }
        g_object_unref(file);
    }
}

static void on_browse_wallpaper_clicked(GtkButton *btn, gpointer user_data) {
    WallpaperPageCtx *ctx = (WallpaperPageCtx *)user_data;
    GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(btn));
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "Select Wallpaper Image");

    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "Images (PNG, JPG, WebP)");
    gtk_file_filter_add_mime_type(flt, "image/png");
    gtk_file_filter_add_mime_type(flt, "image/jpeg");
    gtk_file_filter_add_mime_type(flt, "image/webp");
    GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, flt);
    gtk_file_dialog_set_filters(dlg, G_LIST_MODEL(filters));
    g_object_unref(flt);
    g_object_unref(filters);

    char *wp_dir = g_build_filename(g_get_home_dir(), "Pictures", "Wallpapers", NULL);
    g_mkdir_with_parents(wp_dir, 0755);
    if (g_file_test(wp_dir, G_FILE_TEST_IS_DIR)) {
        GFile *init_dir = g_file_new_for_path(wp_dir);
        gtk_file_dialog_set_initial_folder(dlg, init_dir);
        g_object_unref(init_dir);
    }
    g_free(wp_dir);

    gtk_file_dialog_open(dlg, GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL, NULL, on_browse_dialog_done, ctx);
    g_object_unref(dlg);
}

static gboolean is_image_filename(const char *name) {
    if (!name) return FALSE;
    char *low = g_ascii_strdown(name, -1);
    gboolean ok = g_str_has_suffix(low, ".png") || g_str_has_suffix(low, ".jpg") ||
                  g_str_has_suffix(low, ".jpeg") || g_str_has_suffix(low, ".webp");
    g_free(low);
    return ok;
}

static void scan_dir_into_gallery(WallpaperPageCtx *ctx, const char *dir_path, guint *added) {
    if (!dir_path || !g_file_test(dir_path, G_FILE_TEST_IS_DIR) || *added >= 120) return;
    GDir *d = g_dir_open(dir_path, 0, NULL);
    if (!d) return;
    const char *ent;
    while ((ent = g_dir_read_name(d)) != NULL && *added < 120) {
        if (ent[0] == '.' || !is_image_filename(ent)) continue;
        char *full = g_build_filename(dir_path, ent, NULL);
        if (g_file_test(full, G_FILE_TEST_IS_REGULAR)) {
            GtkWidget *btn = gtk_button_new();
            gtk_widget_add_css_class(btn, "wallpaper-thumb-btn");
            gtk_widget_set_size_request(btn, 184, 112);
            gtk_widget_set_tooltip_text(btn, ent);
            g_object_set_data_full(G_OBJECT(btn), "wp-path", full, g_free);

            GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            GtkWidget *pic = gtk_picture_new_for_filename(full);
            gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
            gtk_widget_set_size_request(pic, 172, 86);
            gtk_widget_add_css_class(pic, "wallpaper-thumb-pic");

            GtkWidget *lbl = gtk_label_new(ent);
            gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
            gtk_label_set_max_width_chars(GTK_LABEL(lbl), 20);
            gtk_widget_add_css_class(lbl, "settings-row-sub");

            gtk_box_append(GTK_BOX(vbox), pic);
            gtk_box_append(GTK_BOX(vbox), lbl);
            gtk_button_set_child(GTK_BUTTON(btn), vbox);
            g_signal_connect(btn, "clicked", G_CALLBACK(on_wp_thumb_clicked), ctx);
            gtk_flow_box_append(GTK_FLOW_BOX(ctx->flowbox), btn);
            (*added)++;
        } else {
            g_free(full);
        }
    }
    g_dir_close(d);
}

GtkWidget *build_wallpaper_settings_page(SettingsState *state) {
    WallpaperPageCtx *ctx = g_new0(WallpaperPageCtx, 1);
    ctx->state = state;
    load_current_wallpaper_state(ctx);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    g_object_set_data_full(G_OBJECT(scroll), "wallpaper-ctx", ctx, free_wallpaper_ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    /* Active Wallpaper Preview Card */
GtkWidget *prev_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
gtk_widget_add_css_class(prev_card, "settings-card");
GtkWidget *pic = gtk_picture_new();
gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
gtk_widget_set_size_request(pic, 210, 118);
gtk_widget_add_css_class(pic, "wallpaper-thumb-pic");
if (ctx->current_path && g_file_test(ctx->current_path, G_FILE_TEST_IS_REGULAR))
gtk_picture_set_filename(GTK_PICTURE(pic), ctx->current_path);
ctx->preview_pic = pic;
GtkWidget *info_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
gtk_widget_set_hexpand(info_box, TRUE);
gtk_widget_set_valign(info_box, GTK_ALIGN_CENTER);
GtkWidget *t = gtk_label_new("Active Desktop Wallpaper");
gtk_widget_set_halign(t, GTK_ALIGN_START);
gtk_widget_add_css_class(t, "settings-row-title");
char *init_sub = ctx->current_path ? g_strdup(ctx->current_path) : g_strdup("No wallpaper configured in wayfire.ini");
GtkWidget *s = gtk_label_new(init_sub);
g_free(init_sub);
gtk_label_set_ellipsize(GTK_LABEL(s), PANGO_ELLIPSIZE_MIDDLE);
gtk_widget_set_halign(s, GTK_ALIGN_START);
gtk_widget_add_css_class(s, "settings-row-sub");
ctx->path_label = s;
GtkWidget *browse_btn = gtk_button_new_with_label("Choose Image...");
gtk_widget_add_css_class(browse_btn, "settings-pill-btn");
gtk_widget_add_css_class(browse_btn, "settings-primary-btn");
gtk_widget_set_halign(browse_btn, GTK_ALIGN_START);
gtk_widget_set_margin_top(browse_btn, 6);
g_signal_connect(browse_btn, "clicked", G_CALLBACK(on_browse_wallpaper_clicked), ctx);
gtk_box_append(GTK_BOX(info_box), t);
gtk_box_append(GTK_BOX(info_box), s);
gtk_box_append(GTK_BOX(info_box), browse_btn);
gtk_box_append(GTK_BOX(prev_card), pic);
gtk_box_append(GTK_BOX(prev_card), info_box);
gtk_box_append(GTK_BOX(box), prev_card);

    /* Login Screen Wallpaper Card (blurred-greeter) */
    GtkWidget *login_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_add_css_class(login_card, "settings-card");

    GtkWidget *lpic = gtk_picture_new();
    gtk_picture_set_content_fit(GTK_PICTURE(lpic), GTK_CONTENT_FIT_COVER);
    gtk_widget_set_size_request(lpic, 210, 118);
    gtk_widget_add_css_class(lpic, "wallpaper-thumb-pic");
    if (g_file_test("/usr/local/share/blurred_greeter/wallpaper.jpg", G_FILE_TEST_IS_REGULAR))
        gtk_picture_set_filename(GTK_PICTURE(lpic), "/usr/local/share/blurred_greeter/wallpaper.jpg");
    ctx->login_preview_pic = lpic;

    GtkWidget *linfo = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_hexpand(linfo, TRUE);
    gtk_widget_set_valign(linfo, GTK_ALIGN_CENTER);

    GtkWidget *lt = gtk_label_new("Login Screen Wallpaper (greetd)");
    gtk_widget_set_halign(lt, GTK_ALIGN_START);
    gtk_widget_add_css_class(lt, "settings-row-title");

    GtkWidget *ls = gtk_label_new(
        g_file_test("/usr/local/share/blurred_greeter/wallpaper.jpg", G_FILE_TEST_IS_REGULAR)
            ? "/usr/local/share/blurred_greeter/wallpaper.jpg"
            : "No custom login wallpaper set yet");
    gtk_label_set_ellipsize(GTK_LABEL(ls), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_halign(ls, GTK_ALIGN_START);
    gtk_widget_add_css_class(ls, "settings-row-sub");
    ctx->login_path_label = ls;

    GtkWidget *lbtn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(lbtn_row, 6);

    GtkWidget *sync_btn = gtk_button_new_with_label("Use Desktop Wallpaper");
    gtk_widget_add_css_class(sync_btn, "settings-pill-btn");
    g_signal_connect(sync_btn, "clicked", G_CALLBACK(on_use_current_for_login_clicked), ctx);

    GtkWidget *pick_login_btn = gtk_button_new_with_label("Choose Login Image...");
    gtk_widget_add_css_class(pick_login_btn, "settings-pill-btn");
    gtk_widget_add_css_class(pick_login_btn, "settings-primary-btn");
    g_signal_connect(pick_login_btn, "clicked", G_CALLBACK(on_choose_login_wallpaper_clicked), ctx);

    gtk_box_append(GTK_BOX(lbtn_row), sync_btn);
    gtk_box_append(GTK_BOX(lbtn_row), pick_login_btn);

    gtk_box_append(GTK_BOX(linfo), lt);
    gtk_box_append(GTK_BOX(linfo), ls);
    gtk_box_append(GTK_BOX(linfo), lbtn_row);
    gtk_box_append(GTK_BOX(login_card), lpic);
    gtk_box_append(GTK_BOX(login_card), linfo);
    gtk_box_append(GTK_BOX(box), login_card);
/* Fit Mode Row */
GtkWidget *mode_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
gtk_widget_add_css_class(mode_row, "settings-card");
GtkWidget *mlb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
gtk_widget_set_hexpand(mlb, TRUE);
GtkWidget *mt = gtk_label_new("Wallpaper Scaling Mode");
gtk_widget_set_halign(mt, GTK_ALIGN_START);
gtk_widget_add_css_class(mt, "settings-row-title");
GtkWidget *ms = gtk_label_new("How swaybg scales the image across your display");
gtk_widget_set_halign(ms, GTK_ALIGN_START);
gtk_widget_add_css_class(ms, "settings-row-sub");
gtk_box_append(GTK_BOX(mlb), mt);
gtk_box_append(GTK_BOX(mlb), ms);
GtkWidget *mode_dd = gtk_drop_down_new_from_strings(k_wp_mode_labels);
gtk_widget_set_size_request(mode_dd, 250, -1);
guint sel_m = 0;
for (guint i = 0; i < G_N_ELEMENTS(k_wp_modes); i++) {
if (g_strcmp0(ctx->current_mode, k_wp_modes[i]) == 0) { sel_m = i; break; }
}
gtk_drop_down_set_selected(GTK_DROP_DOWN(mode_dd), sel_m);
g_signal_connect(mode_dd, "notify::selected", G_CALLBACK(on_wp_mode_changed), ctx);
ctx->mode_dropdown = mode_dd;
gtk_box_append(GTK_BOX(mode_row), mlb);
gtk_box_append(GTK_BOX(mode_row), mode_dd);
gtk_box_append(GTK_BOX(box), mode_row);

/* Dynamic OKLCH Color Extraction Row */
GtkWidget *oklch_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
gtk_widget_add_css_class(oklch_row, "settings-card");
GtkWidget *olb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
gtk_widget_set_hexpand(olb, TRUE);
GtkWidget *ot = gtk_label_new("Dynamic OKLCH Accent Colors");
gtk_widget_set_halign(ot, GTK_ALIGN_START);
gtk_widget_add_css_class(ot, "settings-row-title");
GtkWidget *os = gtk_label_new("Automatically extract perceptual OKLCH accent gradients from active wallpaper");
gtk_widget_set_halign(os, GTK_ALIGN_START);
gtk_widget_add_css_class(os, "settings-row-sub");
gtk_box_append(GTK_BOX(olb), ot);
gtk_box_append(GTK_BOX(olb), os);
GtkWidget *oklch_sw = gtk_switch_new();
gtk_widget_set_valign(oklch_sw, GTK_ALIGN_CENTER);
gtk_switch_set_active(GTK_SWITCH(oklch_sw), state ? state->theme.auto_wallpaper_accent : FALSE);
g_signal_connect(oklch_sw, "notify::active", G_CALLBACK(on_auto_accent_switched), ctx);
ctx->auto_accent_switch = oklch_sw;
gtk_box_append(GTK_BOX(oklch_row), olb);
gtk_box_append(GTK_BOX(oklch_row), oklch_sw);
gtk_box_append(GTK_BOX(box), oklch_row);
/* Wallpaper Gallery Grid */
GtkWidget *flow = gtk_flow_box_new();
gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 3);
gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 4);
gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 10);
gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 10);
gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
ctx->flowbox = flow;
guint added = 0;
char *wp_dir = g_build_filename(g_get_home_dir(), "Pictures", "Wallpapers", NULL);
    g_mkdir_with_parents(wp_dir, 0755);
scan_dir_into_gallery(ctx, wp_dir, &added);
    if (added == 0) scan_dir_into_gallery(ctx, "/usr/share/backgrounds", &added);
g_free(wp_dir);
gtk_box_append(GTK_BOX(box), flow);
return scroll;
}
