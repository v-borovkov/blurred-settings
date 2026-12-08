#include "settings.h"

static void persist_and_refresh(SettingsState *state)
{
    if (!state || state->updating_ui)
        return;

    apply_theme_to_settings_window(state);

    GError *err = NULL;
    if (theme_config_save_and_sync(&state->theme, &err))
    {
        if (state->status_label)
            gtk_label_set_text(GTK_LABEL(state->status_label), "Synced live to Blurred Suite, GTK3/4 & Qt");
    }
    else
    {
        if (state->status_label && err)
            gtk_label_set_text(GTK_LABEL(state->status_label), err->message);
        g_clear_error(&err);
    }
}

static void on_reset_defaults_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    SettingsState *state = (SettingsState *)user_data;
    if (!state)
        return;

    state->updating_ui = TRUE;

    theme_config_clear(&state->theme);
    theme_config_init_defaults(&state->theme);

    if (state->mode_switch)
        gtk_switch_set_active(GTK_SWITCH(state->mode_switch), state->theme.is_light);
    if (state->blur_switch)
        gtk_switch_set_active(GTK_SWITCH(state->blur_switch), state->theme.blur_enabled);
    if (state->opacity_scale)
        gtk_range_set_value(GTK_RANGE(state->opacity_scale), state->theme.glass_opacity);
    if (state->shadow_switch)
        gtk_switch_set_active(GTK_SWITCH(state->shadow_switch), state->theme.shadow_enabled);
    if (state->shadow_scale)
        gtk_range_set_value(GTK_RANGE(state->shadow_scale), state->theme.shadow_intensity);
    if (state->rx_scale)
        gtk_range_set_value(GTK_RANGE(state->rx_scale), state->theme.squircle_rx_ratio);
    if (state->ry_scale)
        gtk_range_set_value(GTK_RANGE(state->ry_scale), state->theme.squircle_ry);
    if (state->n_scale)
        gtk_range_set_value(GTK_RANGE(state->n_scale), state->theme.squircle_n);

    state->updating_ui = FALSE;
    persist_and_refresh(state);

    if (state->status_label)
        gtk_label_set_text(GTK_LABEL(state->status_label), "Restored default Blurred Orange dark theme");
}

static void on_mode_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    SettingsState *state = (SettingsState *)user_data;
    state->theme.is_light = gtk_switch_get_active(GTK_SWITCH(obj));
    if (state->theme.auto_wallpaper_accent) {
        char *wf_path = get_wayfire_ini_path();
        GKeyFile *kf = g_key_file_new();
        if (g_key_file_load_from_file(kf, wf_path, G_KEY_FILE_NONE, NULL)) {
            char *bg_cmd = g_key_file_get_string(kf, "autostart", "background", NULL);
            int argc = 0; char **argv = NULL;
            if (bg_cmd && g_shell_parse_argv(bg_cmd, &argc, &argv, NULL)) {
                for (int i = 0; i < argc; i++) {
                    if (g_strcmp0(argv[i], "-i") == 0 && i + 1 < argc) {
                        char *s_hex = NULL, *m_hex = NULL, *e_hex = NULL;
                        if (oklch_extract_wallpaper_gradient(argv[i + 1], state->theme.is_light, &s_hex, &m_hex, &e_hex))
                            theme_config_set_preset(&state->theme, "wallpaper-oklch", s_hex, m_hex, e_hex);
                        g_free(s_hex); g_free(m_hex); g_free(e_hex);
                        break;
                    }
                }
                g_strfreev(argv);
            }
            g_free(bg_cmd);
        }
        g_key_file_free(kf);
        g_free(wf_path);
    }
    persist_and_refresh(state);
}

static void on_blur_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    SettingsState *state = (SettingsState *)user_data;
    state->theme.blur_enabled = gtk_switch_get_active(GTK_SWITCH(obj));
    persist_and_refresh(state);
}

static void on_opacity_changed(GtkRange *range, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    state->theme.glass_opacity = gtk_range_get_value(range);
    persist_and_refresh(state);
}

static void on_shadow_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    SettingsState *state = (SettingsState *)user_data;
    state->theme.shadow_enabled = gtk_switch_get_active(GTK_SWITCH(obj));
    persist_and_refresh(state);
}

static void on_shadow_intensity_changed(GtkRange *range, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    state->theme.shadow_intensity = gtk_range_get_value(range);
    persist_and_refresh(state);
}

static void on_rx_changed(GtkRange *range, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    state->theme.squircle_rx_ratio = gtk_range_get_value(range);
    persist_and_refresh(state);
}

static void on_ry_changed(GtkRange *range, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    state->theme.squircle_ry = gtk_range_get_value(range);
    persist_and_refresh(state);
}

static void on_n_changed(GtkRange *range, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    state->theme.squircle_n = gtk_range_get_value(range);
    persist_and_refresh(state);
}

static void on_preset_clicked(GtkButton *btn, gpointer user_data)
{
    SettingsState *state = (SettingsState *)user_data;
    const char *preset = gtk_widget_get_name(GTK_WIDGET(btn));

    if (g_strcmp0(preset, "purple") == 0)
        theme_config_set_preset(&state->theme, "purple", "#D8B4FE", "#A855F7", "#6B21A8");
    else if (g_strcmp0(preset, "cyan") == 0)
        theme_config_set_preset(&state->theme, "cyan", "#67E8F9", "#06B6D4", "#0E7490");
    else if (g_strcmp0(preset, "emerald") == 0)
        theme_config_set_preset(&state->theme, "emerald", "#6EE7B7", "#10B981", "#047857");
    else if (g_strcmp0(preset, "rose") == 0)
        theme_config_set_preset(&state->theme, "rose", "#FDA4AF", "#F43F5E", "#BE123C");
    else
        theme_config_set_preset(&state->theme, "orange", "#FFB857", "#FF6B00", "#D14000");

    persist_and_refresh(state);
}

static void on_wayfire_blur_changed(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)obj;
    (void)pspec;
    SettingsState *state = (SettingsState *)user_data;
    if (!state || state->updating_ui)
        return;

    char *wf_path = get_wayfire_ini_path();
    gboolean enabled = gtk_switch_get_active(GTK_SWITCH(state->wf_blur_switch));
    gboolean by_def = gtk_switch_get_active(GTK_SWITCH(state->wf_blur_default_switch));
    int iters = (int)gtk_range_get_value(GTK_RANGE(state->wf_iterations_scale));

    GError *err = NULL;
    if (wayfire_set_blur_settings(wf_path, enabled, by_def, iters, &err))
    {
        if (state->status_label)
            gtk_label_set_text(GTK_LABEL(state->status_label), "Updated ~/.config/wayfire.ini live");
    }
    else
    {
        if (state->status_label && err)
            gtk_label_set_text(GTK_LABEL(state->status_label), err->message);
        g_clear_error(&err);
    }
    g_free(wf_path);
}

static void on_wayfire_iter_changed(GtkRange *range, gpointer user_data)
{
    (void)range;
    on_wayfire_blur_changed(NULL, NULL, user_data);
}

static void on_min_clicked(GtkButton *btn, GtkWindow *win)
{
    (void)btn;
    gtk_window_minimize(win);
}

static void on_max_clicked(GtkButton *btn, GtkWindow *win)
{
    (void)btn;
    if (gtk_window_is_maximized(win))
        gtk_window_unmaximize(win);
    else
        gtk_window_maximize(win);
}

static void on_close_clicked(GtkButton *btn, GtkWindow *win)
{
    (void)btn;
    gtk_window_close(win);
}

static GtkWidget *make_setting_row(const char *title, const char *subtitle, GtkWidget *control)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(row, "settings-card");

    GtkWidget *lbl_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(lbl_box, TRUE);
    gtk_widget_set_valign(lbl_box, GTK_ALIGN_CENTER);

    GtkWidget *t = gtk_label_new(title);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_widget_add_css_class(t, "settings-row-title");

    GtkWidget *s = gtk_label_new(subtitle);
    gtk_widget_set_halign(s, GTK_ALIGN_START);
    gtk_widget_add_css_class(s, "settings-row-sub");

    gtk_box_append(GTK_BOX(lbl_box), t);
    gtk_box_append(GTK_BOX(lbl_box), s);

    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(row), lbl_box);
    gtk_box_append(GTK_BOX(row), control);
    return row;
}

static void on_window_destroyed(GtkWidget *widget, gpointer user_data)
{
    (void)widget;
    SettingsState *state = (SettingsState *)user_data;
    theme_config_clear(&state->theme);
    g_clear_object(&state->dynamic_css);
    g_free(state);
}

void activate_settings(GtkApplication *app, gpointer user_data)
{
    (void)user_data;

    GtkCssProvider *base_css = gtk_css_provider_new();
    if (g_file_test("src/settings.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(base_css, "src/settings.css");
    else if (g_file_test("settings.css", G_FILE_TEST_EXISTS))
        gtk_css_provider_load_from_path(base_css, "settings.css");
    else
        gtk_css_provider_load_from_path(base_css, DATADIR "/settings.css");

    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(base_css),
        GTK_STYLE_PROVIDER_PRIORITY_USER);
    g_object_unref(base_css);

    SettingsState *state = g_new0(SettingsState, 1);
    state->dynamic_css = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(state->dynamic_css),
        GTK_STYLE_PROVIDER_PRIORITY_USER + 1);

    theme_config_load(&state->theme);

    GtkWidget *window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), "Blurred Settings");
    gtk_window_set_default_size(GTK_WINDOW(window), 1160, 820);
    gtk_widget_set_size_request(window, 880, 620);
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    state->window = window;
    g_object_set_data(G_OBJECT(window), "settings-state", state);
    g_signal_connect(window, "destroy", G_CALLBACK(on_window_destroyed), state);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_window_set_child(GTK_WINDOW(window), overlay);

    GtkWidget *bg_canvas = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(bg_canvas), on_draw_settings_squircle, state, NULL);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), bg_canvas);
    state->bg_canvas = bg_canvas;

    GtkWidget *main_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(main_vbox, "settings-inner");

    /* Concave Header Bar */
    GtkWidget *win_handle = gtk_window_handle_new();
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(header, "settings-header-bar");
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(win_handle), header);

    GtkWidget *title_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(title_box, TRUE);
    gtk_widget_set_halign(title_box, GTK_ALIGN_START);
    gtk_widget_set_valign(title_box, GTK_ALIGN_CENTER);

    GtkWidget *title_lbl = gtk_label_new("Blurred Control Center");
    gtk_widget_add_css_class(title_lbl, "settings-title-label");
    GtkWidget *sub_lbl = gtk_label_new("Live Wayfire & Desktop Suite Theme Engine");
    gtk_widget_add_css_class(sub_lbl, "settings-meta-label");
    state->status_label = sub_lbl;
    gtk_box_append(GTK_BOX(title_box), title_lbl);
    gtk_box_append(GTK_BOX(title_box), sub_lbl);

    GtkWidget *reset_btn = gtk_button_new_with_label("Restore Defaults");
    gtk_widget_add_css_class(reset_btn, "settings-pill-btn");
    gtk_widget_set_valign(reset_btn, GTK_ALIGN_CENTER);
    g_signal_connect(reset_btn, "clicked", G_CALLBACK(on_reset_defaults_clicked), state);

    GtkWidget *min_btn = gtk_button_new_from_icon_name("window-minimize-symbolic");
    GtkWidget *max_btn = gtk_button_new_from_icon_name("window-maximize-symbolic");

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(min_btn, "settings-win-btn");
    gtk_widget_add_css_class(max_btn, "settings-win-btn");
    gtk_widget_add_css_class(close_btn, "settings-win-btn");
    g_signal_connect(min_btn, "clicked", G_CALLBACK(on_min_clicked), window);
    g_signal_connect(max_btn, "clicked", G_CALLBACK(on_max_clicked), window);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_close_clicked), window);
    GtkWidget *win_ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_valign(win_ctrl, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(win_ctrl, 8);
    gtk_box_append(GTK_BOX(win_ctrl), min_btn);
    gtk_box_append(GTK_BOX(win_ctrl), max_btn);
    gtk_box_append(GTK_BOX(win_ctrl), close_btn);
    gtk_box_append(GTK_BOX(header), title_box);
    gtk_box_append(GTK_BOX(header), reset_btn);
    gtk_box_append(GTK_BOX(header), win_ctrl);
    gtk_box_append(GTK_BOX(main_vbox), win_handle);
    /* Body: Sidebar + Scrollable Settings Pages */
    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_vexpand(body, TRUE);
    gtk_widget_add_css_class(body, "settings-body");
    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_set_vexpand(stack, TRUE);
    state->stack = stack;
    GtkWidget *sidebar = gtk_stack_sidebar_new();
    gtk_stack_sidebar_set_stack(GTK_STACK_SIDEBAR(sidebar), GTK_STACK(stack));
    gtk_widget_set_size_request(sidebar, 195, -1);
    gtk_widget_add_css_class(sidebar, "settings-sidebar");
    /* Page 1: Appearance & Superellipse Geometry */
    GtkWidget *app_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(app_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(app_scroll, TRUE);
    GtkWidget *app_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(app_box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(app_scroll), app_box);
    GtkWidget *preview = gtk_drawing_area_new();
    gtk_widget_set_size_request(preview, -1, 150);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(preview), on_draw_theme_preview, state, NULL);
    state->preview_canvas = preview;
    gtk_box_append(GTK_BOX(app_box), preview);
    /* Accent Preset Pills */
    GtkWidget *preset_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const struct
    {
        const char *id;
        const char *label;
    } presets[] = {
        {"orange", "Blurred Orange"},
        {"purple", "Nebula Purple"},
        {"cyan", "Arctic Cyan"},
        {"emerald", "Emerald Mint"},
        {"rose", "Crimson Rose"}};
    for (size_t i = 0; i < G_N_ELEMENTS(presets); i++)
    {
        GtkWidget *b = gtk_button_new_with_label(presets[i].label);
        gtk_widget_set_name(b, presets[i].id);
        gtk_widget_add_css_class(b, "settings-pill-btn");
        g_signal_connect(b, "clicked", G_CALLBACK(on_preset_clicked), state);
        gtk_box_append(GTK_BOX(preset_box), b);
    }
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Accent Gradient", "Live rim & highlight palette across all apps", preset_box));
    state->updating_ui = TRUE;
    GtkWidget *mode_sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(mode_sw), state->theme.is_light);
    g_signal_connect(mode_sw, "notify::active", G_CALLBACK(on_mode_switched), state);
    state->mode_switch = mode_sw;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Light Appearance", "Switch between Dark Slate and Frosted Alabaster (Qt apps using qt6ct hot-reload or update on reopen)", mode_sw));
    GtkWidget *op_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.25, 0.95, 0.02);
    gtk_widget_set_size_request(op_scale, 200, -1);
    gtk_range_set_value(GTK_RANGE(op_scale), state->theme.glass_opacity);
    g_signal_connect(op_scale, "value-changed", G_CALLBACK(on_opacity_changed), state);
    state->opacity_scale = op_scale;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Glass Opacity", "Adjust surface translucency over Wayfire blur", op_scale));
    GtkWidget *sh_sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sh_sw), state->theme.shadow_enabled);
    g_signal_connect(sh_sw, "notify::active", G_CALLBACK(on_shadow_switched), state);
    state->shadow_switch = sh_sw;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Window Shadows", "Enable ambient superellipse drop shadows across all suite windows", sh_sw));
    GtkWidget *sh_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.20, 2.00, 0.05);
    gtk_widget_set_size_request(sh_scale, 200, -1);
    gtk_range_set_value(GTK_RANGE(sh_scale), state->theme.shadow_intensity);
    g_signal_connect(sh_scale, "value-changed", G_CALLBACK(on_shadow_intensity_changed), state);
    state->shadow_scale = sh_scale;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Shadow Intensity", "Adjust ambient depth and spread of window shadows", sh_scale));
    GtkWidget *rx_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.10, 0.50, 0.01);
    gtk_widget_set_size_request(rx_scale, 200, -1);
    gtk_range_set_value(GTK_RANGE(rx_scale), state->theme.squircle_rx_ratio);
    g_signal_connect(rx_scale, "value-changed", G_CALLBACK(on_rx_changed), state);
    state->rx_scale = rx_scale;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Superellipse Horizontal Radius (rx)", "Width ratio of the corner curve", rx_scale));
    GtkWidget *ry_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 20.0, 150.0, 2.0);
    gtk_widget_set_size_request(ry_scale, 200, -1);
    gtk_range_set_value(GTK_RANGE(ry_scale), state->theme.squircle_ry);
    g_signal_connect(ry_scale, "value-changed", G_CALLBACK(on_ry_changed), state);
    state->ry_scale = ry_scale;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Superellipse Vertical Radius (ry)", "Vertical arc height in pixels", ry_scale));
    GtkWidget *n_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 2.2, 6.5, 0.1);
    gtk_widget_set_size_request(n_scale, 200, -1);
    gtk_range_set_value(GTK_RANGE(n_scale), state->theme.squircle_n);
    g_signal_connect(n_scale, "value-changed", G_CALLBACK(on_n_changed), state);
    state->n_scale = n_scale;
    gtk_box_append(GTK_BOX(app_box),
                   make_setting_row("Superellipse Exponent (n)", "Curve squaring factor (default 3.8)", n_scale));
    gtk_stack_add_titled(GTK_STACK(stack), app_scroll, "appearance", "Appearance");
    /* Page 2: Wayfire Blur & Glass */
    GtkWidget *wf_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(wf_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(wf_scroll, TRUE);
    GtkWidget *wf_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(wf_box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(wf_scroll), wf_box);
    char *wf_path = get_wayfire_ini_path();
    GtkWidget *suite_blur_sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(suite_blur_sw), state->theme.blur_enabled);
    g_signal_connect(suite_blur_sw, "notify::active", G_CALLBACK(on_blur_switched), state);
    state->blur_switch = suite_blur_sw;
    gtk_box_append(GTK_BOX(wf_box),
                   make_setting_row("Blurred Suite Translucency", "Enable see-through glass across Blurred apps", suite_blur_sw));
    GtkWidget *wf_blur_sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(wf_blur_sw), wayfire_get_blur_enabled(wf_path));
    g_signal_connect(wf_blur_sw, "notify::active", G_CALLBACK(on_wayfire_blur_changed), state);
    state->wf_blur_switch = wf_blur_sw;
    gtk_box_append(GTK_BOX(wf_box),
                   make_setting_row("Wayfire Kawase Blur Plugin", "Toggle blur plugin in ~/.config/wayfire.ini", wf_blur_sw));
    GtkWidget *wf_def_sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(wf_def_sw), wayfire_get_blur_by_default(wf_path));
    g_signal_connect(wf_def_sw, "notify::active", G_CALLBACK(on_wayfire_blur_changed), state);
    state->wf_blur_default_switch = wf_def_sw;
    gtk_box_append(GTK_BOX(wf_box),
                   make_setting_row("Blur All Windows by Default", "Apply Kawase blur to 3rd-party GTK & Qt windows", wf_def_sw));
    GtkWidget *wf_iter = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 1, 8, 1);
    gtk_widget_set_size_request(wf_iter, 200, -1);
    gtk_range_set_value(GTK_RANGE(wf_iter), wayfire_get_kawase_iterations(wf_path));
    g_signal_connect(wf_iter, "value-changed", G_CALLBACK(on_wayfire_iter_changed), state);
    state->wf_iterations_scale = wf_iter;
    gtk_box_append(GTK_BOX(wf_box),
                   make_setting_row("Kawase Blur Iterations", "Higher values create softer background diffusion", wf_iter));
    g_free(wf_path);
    gtk_stack_add_titled(GTK_STACK(stack), wf_scroll, "blur", "Blur & Wayfire");
    gtk_stack_add_titled(GTK_STACK(stack), build_wallpaper_settings_page(state), "wallpaper", "Wallpaper");
    gtk_stack_add_titled(GTK_STACK(stack), build_icons_settings_page(state), "icons", "Cursors & Icons");
    gtk_stack_add_titled(GTK_STACK(stack), build_dock_settings_page(state), "dock", "Dock");
    gtk_stack_add_titled(GTK_STACK(stack), build_panel_settings_page(state), "panel", "Panel");
    gtk_stack_add_titled(GTK_STACK(stack), build_sound_settings_page(state), "sound", "Sound & Mic");
    gtk_stack_add_titled(GTK_STACK(stack), build_system_settings_page(state), "system", "About & System");
    gtk_stack_add_titled(GTK_STACK(stack), build_display_settings_page(state), "displays", "Displays");
    state->updating_ui = FALSE;
    gtk_box_append(GTK_BOX(body), sidebar);
    gtk_box_append(GTK_BOX(body), stack);
    gtk_box_append(GTK_BOX(main_vbox), body);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), main_vbox);
    apply_theme_to_settings_window(state);
    gtk_window_present(GTK_WINDOW(window));
}