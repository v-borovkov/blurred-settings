#ifndef SETTINGS_H
#define SETTINGS_H

#include <gtk/gtk.h>
#include <gio/gio.h>

#ifndef DATADIR
#define DATADIR "/usr/local/share/blurred_settings"
#endif

typedef struct
{
    gboolean is_light;
    gboolean blur_enabled;
    double glass_opacity;
    gboolean shadow_enabled;
    double shadow_intensity;
    gboolean auto_wallpaper_accent;

    char *accent_name;
    char *accent_start;
    char *accent_mid;
    char *accent_end;

    /* Live Superellipse Silhouette Parameters */
    double squircle_rx_ratio; /* default 0.41 */
    double squircle_ry;       /* default 88.0 */
    double squircle_n;        /* default 3.8 */
} BlurredThemeConfig;

typedef struct
{
    GtkWidget *window;
    GtkWidget *bg_canvas;
    GtkWidget *preview_canvas;
    GtkWidget *stack;

    /* Controls */
    GtkWidget *mode_switch;
    GtkWidget *blur_switch;
    GtkWidget *opacity_scale;
    GtkWidget *shadow_switch;
    GtkWidget *shadow_scale;
    GtkWidget *rx_scale;
    GtkWidget *ry_scale;
    GtkWidget *n_scale;
    GtkWidget *status_label;

    /* Wayfire Blur Controls */
    GtkWidget *wf_blur_switch;
    GtkWidget *wf_blur_default_switch;
    GtkWidget *wf_iterations_scale;

    BlurredThemeConfig theme;
    GtkCssProvider *dynamic_css;
    gboolean updating_ui;
} SettingsState;

/* settings_theme.c */
void theme_config_init_defaults(BlurredThemeConfig *cfg);
void theme_config_clear(BlurredThemeConfig *cfg);
char *get_blurred_theme_path(void);
void theme_config_load(BlurredThemeConfig *cfg);
gboolean theme_config_save_and_sync(const BlurredThemeConfig *cfg, GError **error);
void theme_config_set_preset(BlurredThemeConfig *cfg,
                             const char *name,
                             const char *start_hex,
                             const char *mid_hex,
                             const char *end_hex);
void apply_theme_to_settings_window(SettingsState *state);

/* settings_wayfire.c */
char *get_wayfire_ini_path(void);
gboolean wayfire_get_blur_enabled(const char *ini_path);
gboolean wayfire_get_blur_by_default(const char *ini_path);
int wayfire_get_kawase_iterations(const char *ini_path);
gboolean wayfire_set_blur_settings(const char *ini_path,
                                   gboolean enabled,
                                   gboolean blur_by_default,
                                   int iterations,
                                   GError **error);
gboolean wayfire_sync_decorations(const char *ini_path,
                                  const BlurredThemeConfig *cfg,
                                  GError **error);

/* settings_oklch.c */
gboolean oklch_extract_wallpaper_gradient(const char *image_path,
                                          gboolean is_light_mode,
                                          char **out_start_hex,
                                          char **out_mid_hex,
                                          char **out_end_hex);

/* settings_squircle.c */
void settings_build_squircle_path(cairo_t *cr, double x, double y, double w, double h, double rx, double ry, double n);
void on_draw_settings_squircle(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);
void on_draw_theme_preview(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data);

GtkWidget *build_display_settings_page(SettingsState *state);
GtkWidget *build_wallpaper_settings_page(SettingsState *state);
GtkWidget *build_icons_settings_page(SettingsState *state);
GtkWidget *build_dock_settings_page(SettingsState *state);
GtkWidget *build_panel_settings_page(SettingsState *state);
GtkWidget *build_sound_settings_page(SettingsState *state);
GtkWidget *build_system_settings_page(SettingsState *state);
/* settings_ui.c */
void activate_settings(GtkApplication *app, gpointer user_data);

#endif /* SETTINGS_H */