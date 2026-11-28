#include "settings.h"

typedef struct
{
    SettingsState *state;
    GtkWidget *week_btns[2];
    GtkWidget *ampm_btns[2];
    GtkWidget *date_dropdown;
    GtkWidget *time_only_sw;
    GtkWidget *seconds_sw;
    GtkWidget *font_scale;
    GtkWidget *font_val_lbl;
    GtkWidget *clip_sw;
    GtkWidget *kbd_sw;
    GtkWidget *notif_sw;

    gboolean week_start_monday;
    gboolean use_24h;
    gboolean show_seconds;
    gboolean time_only;
    int date_format_idx;
    int font_size;
    gboolean show_clipboard;
    gboolean show_keyboard;
    gboolean show_notifications;
    gboolean loading;
} PanelSettingsCtx;

static char *get_panel_ini_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "blurred_panel", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "panel.ini", NULL);
    g_free(dir);
    return path;
}

static guint panel_save_timer_id = 0;

static void save_panel_ini_now(PanelSettingsCtx *ctx)
{
    if (!ctx || ctx->loading)
        return;

    char *path = get_panel_ini_path();
    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);

    g_key_file_set_boolean(kf, "Panel", "week_start_monday", ctx->week_start_monday);
    g_key_file_set_boolean(kf, "Panel", "use_24h", ctx->use_24h);
    g_key_file_set_boolean(kf, "Panel", "show_seconds", ctx->show_seconds);
    g_key_file_set_boolean(kf, "Panel", "time_only", ctx->time_only);
    g_key_file_set_integer(kf, "Panel", "date_format_idx", ctx->date_format_idx);
    g_key_file_set_integer(kf, "Panel", "font_size", ctx->font_size);
    g_key_file_set_boolean(kf, "Panel", "show_clipboard", ctx->show_clipboard);
    g_key_file_set_boolean(kf, "Panel", "show_keyboard", ctx->show_keyboard);
    g_key_file_set_boolean(kf, "Panel", "show_notifications", ctx->show_notifications);

    GError *err = NULL;
    if (g_key_file_save_to_file(kf, path, &err))
    {
        if (ctx->state && ctx->state->status_label)
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), "Updated Blurred Panel live");
    }
    else
    {
        if (ctx->state && ctx->state->status_label && err)
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), err->message);
        g_clear_error(&err);
    }

    g_key_file_free(kf);
    g_free(path);
}

static gboolean deferred_save_panel_ini_cb(gpointer user_data)
{
    panel_save_timer_id = 0;
    save_panel_ini_now((PanelSettingsCtx *)user_data);
    return G_SOURCE_REMOVE;
}

static void schedule_save_panel_ini(PanelSettingsCtx *ctx)
{
    if (!ctx || ctx->loading)
        return;
    if (panel_save_timer_id != 0)
        g_source_remove(panel_save_timer_id);
    panel_save_timer_id = g_timeout_add(120, deferred_save_panel_ini_cb, ctx);
}

static void refresh_panel_pill_styles(PanelSettingsCtx *ctx)
{
    int week_active = ctx->week_start_monday ? 0 : 1;
    for (int i = 0; i < 2; i++)
    {
        if (!ctx->week_btns[i])
            continue;
        if (i == week_active)
            gtk_widget_add_css_class(ctx->week_btns[i], "active");
        else
            gtk_widget_remove_css_class(ctx->week_btns[i], "active");
    }

    int ampm_active = ctx->use_24h ? 0 : 1;
    for (int i = 0; i < 2; i++)
    {
        if (!ctx->ampm_btns[i])
            continue;
        if (i == ampm_active)
            gtk_widget_add_css_class(ctx->ampm_btns[i], "active");
        else
            gtk_widget_remove_css_class(ctx->ampm_btns[i], "active");
    }
}

static void on_week_start_clicked(GtkButton *btn, gpointer user_data)
{
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "week-idx"));
    ctx->week_start_monday = (idx == 0);
    refresh_panel_pill_styles(ctx);
    schedule_save_panel_ini(ctx);
}

static void on_ampm_clicked(GtkButton *btn, gpointer user_data)
{
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "ampm-idx"));
    ctx->use_24h = (idx == 0);
    refresh_panel_pill_styles(ctx);
    schedule_save_panel_ini(ctx);
}

static void on_date_format_selected(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    ctx->date_format_idx = (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
    schedule_save_panel_ini(ctx);
}

static void on_time_only_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    ctx->time_only = gtk_switch_get_active(GTK_SWITCH(obj));
    schedule_save_panel_ini(ctx);
}

static void on_seconds_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    ctx->show_seconds = gtk_switch_get_active(GTK_SWITCH(obj));
    schedule_save_panel_ini(ctx);
}

static void on_panel_font_changed(GtkRange *range, gpointer user_data)
{
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    ctx->font_size = (int)gtk_range_get_value(range);
    if (ctx->font_val_lbl)
    {
        char *txt = g_strdup_printf("%d px", ctx->font_size);
        gtk_label_set_text(GTK_LABEL(ctx->font_val_lbl), txt);
        g_free(txt);
    }
    schedule_save_panel_ini(ctx);
}

static void on_panel_widget_toggled(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)obj;
    (void)pspec;
    PanelSettingsCtx *ctx = (PanelSettingsCtx *)user_data;
    ctx->show_clipboard = gtk_switch_get_active(GTK_SWITCH(ctx->clip_sw));
    ctx->show_keyboard = gtk_switch_get_active(GTK_SWITCH(ctx->kbd_sw));
    ctx->show_notifications = gtk_switch_get_active(GTK_SWITCH(ctx->notif_sw));
    schedule_save_panel_ini(ctx);
}

static GtkWidget *make_panel_row(const char *title, const char *subtitle, GtkWidget *control)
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

GtkWidget *build_panel_settings_page(SettingsState *state)
{
    PanelSettingsCtx *ctx = g_new0(PanelSettingsCtx, 1);
    ctx->state = state;
    ctx->week_start_monday = TRUE;
    ctx->use_24h = TRUE;
    ctx->show_seconds = FALSE;
    ctx->time_only = FALSE;
    ctx->date_format_idx = 0;
    ctx->font_size = 13;
    ctx->show_clipboard = TRUE;
    ctx->show_keyboard = TRUE;
    ctx->show_notifications = TRUE;
    ctx->loading = TRUE;

    char *path = get_panel_ini_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL))
    {
        if (g_key_file_has_key(kf, "Panel", "week_start_monday", NULL))
            ctx->week_start_monday = g_key_file_get_boolean(kf, "Panel", "week_start_monday", NULL);
        if (g_key_file_has_key(kf, "Panel", "use_24h", NULL))
            ctx->use_24h = g_key_file_get_boolean(kf, "Panel", "use_24h", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_seconds", NULL))
            ctx->show_seconds = g_key_file_get_boolean(kf, "Panel", "show_seconds", NULL);
        if (g_key_file_has_key(kf, "Panel", "time_only", NULL))
            ctx->time_only = g_key_file_get_boolean(kf, "Panel", "time_only", NULL);
        if (g_key_file_has_key(kf, "Panel", "date_format_idx", NULL))
            ctx->date_format_idx = CLAMP(g_key_file_get_integer(kf, "Panel", "date_format_idx", NULL), 0, 3);
        if (g_key_file_has_key(kf, "Panel", "font_size", NULL))
            ctx->font_size = CLAMP(g_key_file_get_integer(kf, "Panel", "font_size", NULL), 10, 20);
        if (g_key_file_has_key(kf, "Panel", "show_clipboard", NULL))
            ctx->show_clipboard = g_key_file_get_boolean(kf, "Panel", "show_clipboard", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_keyboard", NULL))
            ctx->show_keyboard = g_key_file_get_boolean(kf, "Panel", "show_keyboard", NULL);
        if (g_key_file_has_key(kf, "Panel", "show_notifications", NULL))
            ctx->show_notifications = g_key_file_get_boolean(kf, "Panel", "show_notifications", NULL);
    }
    g_key_file_free(kf);
    g_free(path);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    g_object_set_data_full(G_OBJECT(scroll), "panel-settings-ctx", ctx, g_free);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    /* 1. Calendar First Day of Week (Monday / Sunday) */
    GtkWidget *week_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const char *week_labels[2] = {"Monday", "Sunday"};
    for (int i = 0; i < 2; i++)
    {
        GtkWidget *b = gtk_button_new_with_label(week_labels[i]);
        gtk_widget_add_css_class(b, "settings-pill-btn");
        g_object_set_data(G_OBJECT(b), "week-idx", GINT_TO_POINTER(i));
        g_signal_connect(b, "clicked", G_CALLBACK(on_week_start_clicked), ctx);
        ctx->week_btns[i] = b;
        gtk_box_append(GTK_BOX(week_box), b);
    }
    gtk_box_append(GTK_BOX(box),

make_panel_row("Calendar First Day of Week", "Choose whether the popup calendar week begins on Monday or Sunday", week_box));
/* 2. Time Format (24-Hour / 12-Hour AM/PM) */
GtkWidget *ampm_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
const char *ampm_labels[2] = {"24-Hour", "12-Hour (AM/PM)"};
for (int i = 0; i < 2; i++)
{
GtkWidget *b = gtk_button_new_with_label(ampm_labels[i]);
gtk_widget_add_css_class(b, "settings-pill-btn");
g_object_set_data(G_OBJECT(b), "ampm-idx", GINT_TO_POINTER(i));
g_signal_connect(b, "clicked", G_CALLBACK(on_ampm_clicked), ctx);
ctx->ampm_btns[i] = b;
gtk_box_append(GTK_BOX(ampm_box), b);
}
refresh_panel_pill_styles(ctx);
gtk_box_append(GTK_BOX(box),
make_panel_row("Clock Format", "Display time in 24-hour or 12-hour AM/PM format", ampm_box));
/* 3. Date Format Dropdown */
const char *date_opts[5] = {"Sat 28 Nov", "28 Nov 2026", "2026-11-28 (ISO)", "28.11.2026", NULL};
GtkWidget *dd = gtk_drop_down_new_from_strings(date_opts);
gtk_drop_down_set_selected(GTK_DROP_DOWN(dd), (guint)ctx->date_format_idx);
g_signal_connect(dd, "notify::selected", G_CALLBACK(on_date_format_selected), ctx);
ctx->date_dropdown = dd;
gtk_box_append(GTK_BOX(box),
make_panel_row("Date Format", "Format shown next to the clock when Time Only is off", dd));
/* 4. Time Only Switch */
GtkWidget *to_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(to_sw), ctx->time_only);
g_signal_connect(to_sw, "notify::active", G_CALLBACK(on_time_only_switched), ctx);
ctx->time_only_sw = to_sw;
gtk_box_append(GTK_BOX(box),
make_panel_row("Time Only", "Hide the date in the top clock capsule for a minimal look", to_sw));
/* 5. Show Seconds Switch */
GtkWidget *sec_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(sec_sw), ctx->show_seconds);
g_signal_connect(sec_sw, "notify::active", G_CALLBACK(on_seconds_switched), ctx);
ctx->seconds_sw = sec_sw;
gtk_box_append(GTK_BOX(box),
make_panel_row("Show Seconds", "Include live seconds in the top bar clock", sec_sw));
/* 6. Panel Font Size Slider (10px - 20px) */
GtkWidget *font_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
GtkWidget *font_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 10, 20, 1);
gtk_widget_set_size_request(font_scale, 200, -1);
gtk_range_set_value(GTK_RANGE(font_scale), ctx->font_size);
g_signal_connect(font_scale, "value-changed", G_CALLBACK(on_panel_font_changed), ctx);
ctx->font_scale = font_scale;
char *init_f = g_strdup_printf("%d px", ctx->font_size);
GtkWidget *font_lbl = gtk_label_new(init_f);
g_free(init_f);
gtk_widget_add_css_class(font_lbl, "settings-meta-label");
gtk_widget_set_size_request(font_lbl, 46, -1);
ctx->font_val_lbl = font_lbl;
gtk_box_append(GTK_BOX(font_box), font_scale);
gtk_box_append(GTK_BOX(font_box), font_lbl);
gtk_box_append(GTK_BOX(box),
make_panel_row("Panel Font Size", "Adjust text size across workspaces, clock, and status capsules", font_box));
/* 7. Optional Status Bar Widgets */
GtkWidget *clip_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(clip_sw), ctx->show_clipboard);
g_signal_connect(clip_sw, "notify::active", G_CALLBACK(on_panel_widget_toggled), ctx);
ctx->clip_sw = clip_sw;
gtk_box_append(GTK_BOX(box),
make_panel_row("Show Clipboard History", "Display clipboard manager icon in the right status capsule", clip_sw));
GtkWidget *kbd_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(kbd_sw), ctx->show_keyboard);
g_signal_connect(kbd_sw, "notify::active", G_CALLBACK(on_panel_widget_toggled), ctx);
ctx->kbd_sw = kbd_sw;
gtk_box_append(GTK_BOX(box),
make_panel_row("Show Keyboard Layout", "Display active keyboard layout switcher in the status capsule", kbd_sw));
GtkWidget *notif_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(notif_sw), ctx->show_notifications);
g_signal_connect(notif_sw, "notify::active", G_CALLBACK(on_panel_widget_toggled), ctx);
ctx->notif_sw = notif_sw;
gtk_box_append(GTK_BOX(box),
make_panel_row("Show Notifications Bell", "Display Mako notification history icon in the status capsule", notif_sw));
ctx->loading = FALSE;
return scroll;
}
