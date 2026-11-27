#include "settings.h"

typedef struct
{
    SettingsState *state;
    GtkWidget *size_scale;
    GtkWidget *size_val_lbl;
    GtkWidget *autohide_sw;
    GtkWidget *edge_btns[4];
    int edge;
    int icon_size;
    gboolean autohide;
    gboolean loading;
} DockSettingsCtx;

static char *get_dock_ini_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "blurred_dock", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "dock.ini", NULL);
    g_free(dir);
    return path;
}

static guint dock_save_timer_id = 0;

static void save_dock_ini_now(DockSettingsCtx *ctx)
{
    if (!ctx || ctx->loading)
        return;

    char *path = get_dock_ini_path();
    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);

    g_key_file_set_integer(kf, "General", "edge", ctx->edge);
    g_key_file_set_integer(kf, "General", "icon_size", ctx->icon_size);
    g_key_file_set_boolean(kf, "General", "autohide", ctx->autohide);

    GError *err = NULL;
    if (g_key_file_save_to_file(kf, path, &err))
    {
        if (ctx->state && ctx->state->status_label)
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), "Updated Blurred Dock live");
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

static gboolean deferred_save_dock_ini_cb(gpointer user_data)
{
    dock_save_timer_id = 0;
    save_dock_ini_now((DockSettingsCtx *)user_data);
    return G_SOURCE_REMOVE;
}

static void save_dock_ini(DockSettingsCtx *ctx)
{
    if (!ctx || ctx->loading)
        return;
    if (dock_save_timer_id != 0)
        g_source_remove(dock_save_timer_id);
    dock_save_timer_id = g_timeout_add(150, deferred_save_dock_ini_cb, ctx);
}

static void refresh_edge_button_styles(DockSettingsCtx *ctx)
{
    for (int i = 0; i < 4; i++)
    {
        if (!ctx->edge_btns[i])
            continue;
        if (i == ctx->edge)
            gtk_widget_add_css_class(ctx->edge_btns[i], "active");
        else
            gtk_widget_remove_css_class(ctx->edge_btns[i], "active");
    }
}

static void on_dock_edge_clicked(GtkButton *btn, gpointer user_data)
{
    DockSettingsCtx *ctx = (DockSettingsCtx *)user_data;
    int edge = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "dock-edge-id"));
    ctx->edge = CLAMP(edge, 0, 3);
    refresh_edge_button_styles(ctx);
    save_dock_ini(ctx);
}

static void on_dock_size_changed(GtkRange *range, gpointer user_data)
{
    DockSettingsCtx *ctx = (DockSettingsCtx *)user_data;
    ctx->icon_size = (int)gtk_range_get_value(range);
    if (ctx->size_val_lbl)
    {
        char *txt = g_strdup_printf("%d px", ctx->icon_size);
        gtk_label_set_text(GTK_LABEL(ctx->size_val_lbl), txt);
        g_free(txt);
    }
    save_dock_ini(ctx);
}

static void on_dock_autohide_switched(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    DockSettingsCtx *ctx = (DockSettingsCtx *)user_data;
    ctx->autohide = gtk_switch_get_active(GTK_SWITCH(obj));
    save_dock_ini(ctx);
}

static GtkWidget *make_dock_row(const char *title, const char *subtitle, GtkWidget *control)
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

GtkWidget *build_dock_settings_page(SettingsState *state)
{
    DockSettingsCtx *ctx = g_new0(DockSettingsCtx, 1);
    ctx->state = state;
    ctx->edge = 0;
    ctx->icon_size = 44;
    ctx->autohide = FALSE;
    ctx->loading = TRUE;

char *path = get_dock_ini_path();
GKeyFile *kf = g_key_file_new();
if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL))
{
if (g_key_file_has_key(kf, "General", "edge", NULL))
ctx->edge = CLAMP(g_key_file_get_integer(kf, "General", "edge", NULL), 0, 3);
if (g_key_file_has_key(kf, "General", "icon_size", NULL))
ctx->icon_size = CLAMP(g_key_file_get_integer(kf, "General", "icon_size", NULL), 32, 64);
if (g_key_file_has_key(kf, "General", "autohide", NULL))
ctx->autohide = g_key_file_get_boolean(kf, "General", "autohide", NULL);
}
g_key_file_free(kf);
g_free(path);
GtkWidget *scroll = gtk_scrolled_window_new();
gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
gtk_widget_set_vexpand(scroll, TRUE);
g_object_set_data_full(G_OBJECT(scroll), "dock-settings-ctx", ctx, g_free);
GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
gtk_widget_add_css_class(box, "settings-page");
gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
/* 1. Dock Position (Bottom / Left / Right / Top) */
GtkWidget *edge_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
const char *edge_labels[4] = {"Bottom", "Left", "Right", "Top"};
for (int i = 0; i < 4; i++)
{
GtkWidget *b = gtk_button_new_with_label(edge_labels[i]);
gtk_widget_add_css_class(b, "settings-pill-btn");
g_object_set_data(G_OBJECT(b), "dock-edge-id", GINT_TO_POINTER(i));
g_signal_connect(b, "clicked", G_CALLBACK(on_dock_edge_clicked), ctx);
ctx->edge_btns[i] = b;
gtk_box_append(GTK_BOX(edge_box), b);
}
refresh_edge_button_styles(ctx);
gtk_box_append(GTK_BOX(box),
make_dock_row("Dock Position", "Screen edge where Blurred Dock is anchored", edge_box));
/* 2. Dock Icon Size (32px - 64px) */
GtkWidget *size_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
GtkWidget *size_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 32, 64, 2);
gtk_widget_set_size_request(size_scale, 200, -1);
gtk_range_set_value(GTK_RANGE(size_scale), ctx->icon_size);
g_signal_connect(size_scale, "value-changed", G_CALLBACK(on_dock_size_changed), ctx);
ctx->size_scale = size_scale;
char *init_sz = g_strdup_printf("%d px", ctx->icon_size);
GtkWidget *size_lbl = gtk_label_new(init_sz);
g_free(init_sz);
gtk_widget_add_css_class(size_lbl, "settings-meta-label");
gtk_widget_set_size_request(size_lbl, 46, -1);
ctx->size_val_lbl = size_lbl;
gtk_box_append(GTK_BOX(size_box), size_scale);
gtk_box_append(GTK_BOX(size_box), size_lbl);
gtk_box_append(GTK_BOX(box),
make_dock_row("Dock Icon Size", "Adjust icon scale inside the dock superellipse pill", size_box));
/* 3. Auto-Hide Dock */
GtkWidget *hide_sw = gtk_switch_new();
gtk_switch_set_active(GTK_SWITCH(hide_sw), ctx->autohide);
g_signal_connect(hide_sw, "notify::active", G_CALLBACK(on_dock_autohide_switched), ctx);
ctx->autohide_sw = hide_sw;
gtk_box_append(GTK_BOX(box),
make_dock_row("Auto-Hide Dock", "Slide dock off-screen when pointer leaves", hide_sw));
ctx->loading = FALSE;
return scroll;
}
