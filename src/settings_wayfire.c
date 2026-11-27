#include "settings.h"
#include <string.h>

char *get_wayfire_ini_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "wayfire.ini", NULL);
}

gboolean wayfire_get_blur_enabled(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return TRUE;

    GKeyFile *kf = g_key_file_new();
    gboolean enabled = FALSE;
    if (g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL))
    {
        char *plugins = g_key_file_get_string(kf, "core", "plugins", NULL);
        if (plugins)
        {
            char **tokens = g_strsplit_set(plugins, " \t", -1);
            for (int i = 0; tokens && tokens[i] != NULL; i++)
            {
                if (g_strcmp0(tokens[i], "blur") == 0)
                {
                    enabled = TRUE;
                    break;
                }
            }
            g_strfreev(tokens);
            g_free(plugins);
        }
    }
    g_key_file_free(kf);
    return enabled;
}

gboolean wayfire_get_blur_by_default(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return FALSE;

    GKeyFile *kf = g_key_file_new();
    gboolean val = FALSE;
    if (g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL))
    {
        if (g_key_file_has_key(kf, "blur", "blur_by_default", NULL))
            val = g_key_file_get_boolean(kf, "blur", "blur_by_default", NULL);
    }
    g_key_file_free(kf);
    return val;
}

int wayfire_get_kawase_iterations(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return 3;

    GKeyFile *kf = g_key_file_new();
    int iters = 3;
    if (g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL))
    {
        if (g_key_file_has_key(kf, "blur", "kawase_iterations", NULL))
            iters = CLAMP(g_key_file_get_integer(kf, "blur", "kawase_iterations", NULL), 1, 8);
    }
    g_key_file_free(kf);
    return iters;
}

gboolean wayfire_set_blur_settings(const char *ini_path,
                                   gboolean enabled,
                                   gboolean blur_by_default,
                                   int iterations,
                                   GError **error)
{
    if (!ini_path)
        return FALSE;

    char *dir = g_path_get_dirname(ini_path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL);

    char *plugins = g_key_file_get_string(kf, "core", "plugins", NULL);
    GString *new_plugins = g_string_new("");
    gboolean found = FALSE;

    if (plugins)
    {
        char **tokens = g_strsplit_set(plugins, " \t", -1);
        for (int i = 0; tokens && tokens[i] != NULL; i++)
        {
            if (*tokens[i] == '\0')
                continue;
            if (g_strcmp0(tokens[i], "blur") == 0)
            {
                found = TRUE;
                if (!enabled)
                    continue;
            }
            if (new_plugins->len > 0)
                g_string_append_c(new_plugins, ' ');
            g_string_append(new_plugins, tokens[i]);
        }
        g_strfreev(tokens);
        g_free(plugins);
    }

    if (enabled && !found)
    {
        if (new_plugins->len > 0)
            g_string_append_c(new_plugins, ' ');
        g_string_append(new_plugins, "blur");
    }

    g_key_file_set_string(kf, "core", "plugins", new_plugins->str);
    g_key_file_set_string(kf, "blur", "method", "kawase");
    g_key_file_set_boolean(kf, "blur", "blur_by_default", blur_by_default);
    g_key_file_set_integer(kf, "blur", "kawase_iterations", CLAMP(iterations, 1, 8));

    gboolean ok = g_key_file_save_to_file(kf, ini_path, error);
    g_string_free(new_plugins, TRUE);
    g_key_file_free(kf);
    return ok;
}

gboolean wayfire_sync_decorations(const char *ini_path,
                                  const BlurredThemeConfig *cfg,
                                  GError **error)
{
    if (!ini_path || !cfg)
        return FALSE;

    char *dir = g_path_get_dirname(ini_path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL);

    GdkRGBA acc = {1.0, 0.42, 0.0, 1.0};
    if (cfg->accent_mid)
        gdk_rgba_parse(&acc, cfg->accent_mid);

    double dec_alpha = cfg->blur_enabled ? CLAMP(cfg->glass_opacity + 0.34, 0.78, 0.96) : 0.98;
    int corner_px = (int)CLAMP(cfg->squircle_ry * 0.28, 6.0, 36.0);

    char *active_col = g_strdup_printf("%.3f %.3f %.3f %.2f",
                                       acc.red, acc.green, acc.blue, dec_alpha);
    const char *inactive_col = cfg->is_light
                                   ? "0.890 0.910 0.945 0.92"
                                   : "0.145 0.168 0.220 0.92";
    const char *text_col = cfg->is_light
                               ? "0.094 0.110 0.141 1.00"
                               : "0.953 0.961 0.973 1.00";

    /* Standard Wayfire [decoration] plugin */
    g_key_file_set_string(kf, "decoration", "active_color", active_col);
    g_key_file_set_string(kf, "decoration", "inactive_color", inactive_col);
    g_key_file_set_integer(kf, "decoration", "border_size", 2);
    g_key_file_set_integer(kf, "decoration", "title_height", 32);

    /* Wayfire [pixdecor] plugin (rounded SSD borders & titlebars) */
    g_key_file_set_string(kf, "pixdecor", "fg_color", active_col);
    g_key_file_set_string(kf, "pixdecor", "bg_color", inactive_col);
    g_key_file_set_string(kf, "pixdecor", "fg_text_color", "1.000 1.000 1.000 1.00");
    g_key_file_set_string(kf, "pixdecor", "bg_text_color", text_col);
    g_key_file_set_integer(kf, "pixdecor", "rounded_corner_radius", corner_px);
    g_key_file_set_integer(kf, "pixdecor", "border_size", 2);

    gboolean ok = g_key_file_save_to_file(kf, ini_path, error);
    g_free(active_col);
    g_key_file_free(kf);
    return ok;
}