#include "../src/settings.h"
#include <glib/gstdio.h>
#include <math.h>

static void test_theme_save_load_and_toolkit_sync(void)
{
    GError *err = NULL;
    char *tmp_cfg = g_strdup(g_get_user_config_dir());

    BlurredThemeConfig cfg;
    theme_config_init_defaults(&cfg);
    cfg.is_light = TRUE;
    cfg.blur_enabled = FALSE;
    cfg.glass_opacity = 0.72;
    cfg.squircle_rx_ratio = 0.35;
    cfg.squircle_ry = 110.0;
    cfg.squircle_n = 4.2;
    theme_config_set_preset(&cfg, "purple", "#D8B4FE", "#A855F7", "#6B21A8");

    gboolean saved = theme_config_save_and_sync(&cfg, &err);
    g_assert_no_error(err);
    g_assert_true(saved);
    theme_config_clear(&cfg);

    /* Verify GTK4, GTK3, and Qt color files were generated */
    char *gtk4_css = g_build_filename(tmp_cfg, "gtk-4.0", "gtk.css", NULL);
    char *gtk3_css = g_build_filename(tmp_cfg, "gtk-3.0", "gtk.css", NULL);
    char *qt6_conf = g_build_filename(tmp_cfg, "qt6ct", "colors", "blurred-light.conf", NULL);
    g_assert_true(g_file_test(gtk4_css, G_FILE_TEST_IS_REGULAR));
    g_assert_true(g_file_test(gtk3_css, G_FILE_TEST_IS_REGULAR));
    g_assert_true(g_file_test(qt6_conf, G_FILE_TEST_IS_REGULAR));

    /* Reload and assert all custom values round-trip */
    BlurredThemeConfig loaded;
    memset(&loaded, 0, sizeof(loaded));
    theme_config_load(&loaded);
    g_assert_true(loaded.is_light);
    g_assert_false(loaded.blur_enabled);
    g_assert_cmpfloat_with_epsilon(loaded.glass_opacity, 0.72, 1e-4);
    g_assert_cmpfloat_with_epsilon(loaded.squircle_rx_ratio, 0.35, 1e-4);
    g_assert_cmpfloat_with_epsilon(loaded.squircle_ry, 110.0, 1e-4);
    g_assert_cmpfloat_with_epsilon(loaded.squircle_n, 4.2, 1e-4);
    g_assert_cmpstr(loaded.accent_name, ==, "purple");
    g_assert_cmpstr(loaded.accent_mid, ==, "#A855F7");
    theme_config_clear(&loaded);

    g_free(gtk4_css);
    g_free(gtk3_css);
    g_free(qt6_conf);
    g_free(tmp_cfg);
}

static void test_wayfire_blur_ini_roundtrip(void)
{
    GError *err = NULL;
    char *tmp_dir = g_dir_make_tmp("blurred_settings_wf_XXXXXX", &err);
    g_assert_no_error(err);
    char *wf_ini = g_build_filename(tmp_dir, "wayfire.ini", NULL);

    g_file_set_contents(wf_ini, "[core]\nplugins = alpha animate blur cube\n", -1, &err);
    g_assert_no_error(err);
    g_assert_true(wayfire_get_blur_enabled(wf_ini));

    /* Disable blur and verify other plugins remain intact */
    g_assert_true(wayfire_set_blur_settings(wf_ini, FALSE, TRUE, 5, &err));
    g_assert_no_error(err);
    g_assert_false(wayfire_get_blur_enabled(wf_ini));
    g_assert_true(wayfire_get_blur_by_default(wf_ini));
    g_assert_cmpint(wayfire_get_kawase_iterations(wf_ini), ==, 5);

    /* Re-enable blur */
    g_assert_true(wayfire_set_blur_settings(wf_ini, TRUE, FALSE, 4, &err));
    g_assert_no_error(err);
    g_assert_true(wayfire_get_blur_enabled(wf_ini));
    g_assert_false(wayfire_get_blur_by_default(wf_ini));
    g_assert_cmpint(wayfire_get_kawase_iterations(wf_ini), ==, 4);

    g_unlink(wf_ini);
    g_rmdir(tmp_dir);
    g_free(wf_ini);
    g_free(tmp_dir);
}

static void test_cairo_squircle_render(void)
{
    SettingsState state;
    memset(&state, 0, sizeof(state));
    theme_config_init_defaults(&state.theme);

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 420, 220);
    cairo_t *cr = cairo_create(surf);
    on_draw_theme_preview(NULL, cr, 420, 220, &state);
    g_assert_cmpint(cairo_status(cr), ==, CAIRO_STATUS_SUCCESS);

    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    theme_config_clear(&state.theme);
}

static void test_dock_and_panel_pages_creation(void)
{
    char *tmp_css = g_build_filename(g_get_user_config_dir(), "gtk-4.0", "gtk.css", NULL);
    g_unlink(tmp_css);
    g_free(tmp_css);

    SettingsState state;
    memset(&state, 0, sizeof(state));
    theme_config_init_defaults(&state.theme);

    GtkWidget *dock_page = build_dock_settings_page(&state);
    g_assert_nonnull(dock_page);
    g_object_ref_sink(dock_page);
    g_object_unref(dock_page);

    GtkWidget *panel_page = build_panel_settings_page(&state);
    g_assert_nonnull(panel_page);
    g_object_ref_sink(panel_page);
    g_object_unref(panel_page);

    theme_config_clear(&state.theme);
}

static gboolean ignore_gtk_theme_parser_warnings(const gchar *log_domain,
                                                  GLogLevelFlags log_level,
                                                  const gchar *message,
                                                  gpointer user_data)
{
    (void)log_domain;
    (void)log_level;
    (void)user_data;
    if (message && strstr(message, "Theme parser error:") != NULL)
        return FALSE;
    return TRUE;
}

int main(int argc, char **argv)
{
    char *boot_cfg = g_dir_make_tmp("blurred_settings_boot_cfg_XXXXXX", NULL);
    char *boot_data = g_dir_make_tmp("blurred_settings_boot_data_XXXXXX", NULL);
    g_setenv("XDG_CONFIG_HOME", boot_cfg, TRUE);
    g_setenv("XDG_DATA_HOME", boot_data, TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_setenv("GSK_RENDERER", "cairo", TRUE);
    g_setenv("GTK_A11Y", "none", TRUE);
    g_test_log_set_fatal_handler(ignore_gtk_theme_parser_warnings, NULL);
    gtk_test_init(&argc, &argv, NULL);

    g_test_add_func("/settings/theme_save_load_and_toolkit_sync", test_theme_save_load_and_toolkit_sync);
    g_test_add_func("/settings/wayfire_blur_ini_roundtrip", test_wayfire_blur_ini_roundtrip);
    g_test_add_func("/settings/cairo_squircle_render", test_cairo_squircle_render);
    g_test_add_func("/settings/dock_and_panel_pages_creation", test_dock_and_panel_pages_creation);

    return g_test_run();
}