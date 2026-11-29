#include "settings.h"
#include <string.h>

char *get_wayfire_ini_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "wayfire.ini", NULL);
}

static char *wayfire_ini_get_key_safe(const char *ini_path, const char *section, const char *key)
{
    char *contents = NULL;
    if (!ini_path || !g_file_get_contents(ini_path, &contents, NULL, NULL))
        return NULL;

    g_autofree char *sec_header = g_strdup_printf("[%s]", section);
    gboolean in_target = FALSE;
    char *result = NULL;

    char **lines = g_strsplit(contents, "\n", -1);
    for (int i = 0; lines[i] != NULL; i++)
    {
        g_autofree char *trimmed = g_strstrip(g_strdup(lines[i]));
        if (trimmed[0] == '[' && strchr(trimmed, ']') != NULL)
        {
            in_target = (g_strcmp0(trimmed, sec_header) == 0);
            continue;
        }
        if (in_target && trimmed[0] != '#' && trimmed[0] != ';')
        {
            const char *eq = strchr(trimmed, '=');
            if (eq)
            {
                g_autofree char *kname = g_strstrip(g_strndup(trimmed, (gsize)(eq - trimmed)));
                if (g_strcmp0(kname, key) == 0)
                {
                    result = g_strstrip(g_strdup(eq + 1));
                    break;
                }
            }
        }
    }
    g_strfreev(lines);
    g_free(contents);
    return result;
}

static gboolean wayfire_ini_set_key_safe(const char *ini_path, const char *section, const char *key, const char *val, GError **error)
{
    if (!ini_path || !section || !key || !val)
        return FALSE;

    char *dir = g_path_get_dirname(ini_path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    char *contents = NULL;
    gsize len = 0;
    g_file_get_contents(ini_path, &contents, &len, NULL);

    g_autofree char *sec_header = g_strdup_printf("[%s]", section);
    g_autofree char *new_line = g_strdup_printf("%s = %s", key, val);

    GString *out = g_string_new("");
    gboolean in_target_sec = FALSE;
    gboolean found_sec = FALSE;
    gboolean replaced_key = FALSE;

    if (contents)
    {
        char **lines = g_strsplit(contents, "\n", -1);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (lines[i + 1] == NULL && lines[i][0] == '\0')
                break;

            g_autofree char *trimmed = g_strstrip(g_strdup(lines[i]));
            if (trimmed[0] == '[' && strchr(trimmed, ']') != NULL)
            {
                if (in_target_sec && !replaced_key)
                {
                    g_string_append(out, new_line);
                    g_string_append_c(out, '\n');
                    replaced_key = TRUE;
                }
                in_target_sec = (g_strcmp0(trimmed, sec_header) == 0);
                if (in_target_sec)
                    found_sec = TRUE;
                g_string_append(out, lines[i]);
                g_string_append_c(out, '\n');
                continue;
            }

            if (in_target_sec && trimmed[0] != '#' && trimmed[0] != ';')
            {
                const char *eq = strchr(trimmed, '=');
                if (eq)
                {
                    g_autofree char *kname = g_strstrip(g_strndup(trimmed, (gsize)(eq - trimmed)));
                    if (g_strcmp0(kname, key) == 0)
                    {
                        if (!replaced_key)
                        {
                            g_string_append(out, new_line);
                            g_string_append_c(out, '\n');
                            replaced_key = TRUE;
                        }
                        continue;
                    }
                }
            }

            g_string_append(out, lines[i]);
            g_string_append_c(out, '\n');
        }
        g_strfreev(lines);
        g_free(contents);
    }

    if (in_target_sec && !replaced_key)
    {
        g_string_append(out, new_line);
        g_string_append_c(out, '\n');
        replaced_key = TRUE;
    }

    if (!found_sec)
    {
        if (out->len > 0 && out->str[out->len - 1] != '\n')
            g_string_append_c(out, '\n');
        g_string_append_printf(out, "\n%s\n%s\n", sec_header, new_line);
    }

    gboolean ok = g_file_set_contents(ini_path, out->str, (gssize)out->len, error);
    g_string_free(out, TRUE);
    return ok;
}

gboolean wayfire_get_blur_enabled(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return TRUE;

    g_autofree char *plugins = wayfire_ini_get_key_safe(ini_path, "core", "plugins");
    if (!plugins)
        return FALSE;

    gboolean enabled = FALSE;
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
    return enabled;
}

gboolean wayfire_get_blur_by_default(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return FALSE;

    g_autofree char *val = wayfire_ini_get_key_safe(ini_path, "blur", "blur_by_default");
    if (!val)
        return FALSE;
    return (g_strcmp0(val, "true") == 0 || g_strcmp0(val, "1") == 0 || strstr(val, "toplevel") != NULL);
}

int wayfire_get_kawase_iterations(const char *ini_path)
{
    if (!ini_path || !g_file_test(ini_path, G_FILE_TEST_IS_REGULAR))
        return 3;

    g_autofree char *val = wayfire_ini_get_key_safe(ini_path, "blur", "kawase_iterations");
    if (!val)
        return 3;
    int it = (int)g_ascii_strtoll(val, NULL, 10);
    return CLAMP(it > 0 ? it : 3, 1, 8);
}

gboolean wayfire_set_blur_settings(const char *ini_path,
                                   gboolean enabled,
                                   gboolean blur_by_default,
                                   int iterations,
                                   GError **error)
{
    if (!ini_path)
        return FALSE;

    g_autofree char *plugins = wayfire_ini_get_key_safe(ini_path, "core", "plugins");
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
    }

    if (enabled && !found)
    {
        if (new_plugins->len > 0)
            g_string_append_c(new_plugins, ' ');
        g_string_append(new_plugins, "blur");
    }

    char iter_buf[16];
    g_snprintf(iter_buf, sizeof(iter_buf), "%d", CLAMP(iterations, 1, 8));

    gboolean ok = wayfire_ini_set_key_safe(ini_path, "core", "plugins", new_plugins->str, error) &&
                  wayfire_ini_set_key_safe(ini_path, "blur", "method", "kawase", error) &&
                  wayfire_ini_set_key_safe(ini_path, "blur", "blur_by_default", blur_by_default ? "true" : "false", error) &&
                  wayfire_ini_set_key_safe(ini_path, "blur", "kawase_iterations", iter_buf, error);

    g_string_free(new_plugins, TRUE);
    return ok;
}

gboolean wayfire_sync_decorations(const char *ini_path,
                                  const BlurredThemeConfig *cfg,
                                  GError **error)
{
    if (!ini_path || !cfg)
        return FALSE;

    GdkRGBA acc = {1.0, 0.42, 0.0, 1.0};
    if (cfg->accent_mid)
        gdk_rgba_parse(&acc, cfg->accent_mid);

    double dec_alpha = cfg->blur_enabled ? CLAMP(cfg->glass_opacity + 0.34, 0.78, 0.96) : 0.98;
    int corner_px = (int)CLAMP(cfg->squircle_ry * 0.28, 6.0, 36.0);

    g_autofree char *active_col = g_strdup_printf("%.3f %.3f %.3f %.2f", acc.red, acc.green, acc.blue, dec_alpha);
    const char *inactive_col = cfg->is_light ? "0.890 0.910 0.945 0.92" : "0.145 0.168 0.220 0.92";
    const char *text_col = cfg->is_light ? "0.094 0.110 0.141 1.00" : "0.953 0.961 0.973 1.00";
    char corner_buf[16];
    g_snprintf(corner_buf, sizeof(corner_buf), "%d", corner_px);

    return wayfire_ini_set_key_safe(ini_path, "decoration", "active_color", active_col, error) &&
           wayfire_ini_set_key_safe(ini_path, "decoration", "inactive_color", inactive_col, error) &&
           wayfire_ini_set_key_safe(ini_path, "decoration", "border_size", "2", error) &&
           wayfire_ini_set_key_safe(ini_path, "decoration", "title_height", "32", error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "fg_color", active_col, error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "bg_color", inactive_col, error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "fg_text_color", "1.000 1.000 1.000 1.00", error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "bg_text_color", text_col, error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "rounded_corner_radius", corner_buf, error) &&
           wayfire_ini_set_key_safe(ini_path, "pixdecor", "border_size", "2", error);
}
