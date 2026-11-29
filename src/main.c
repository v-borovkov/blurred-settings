#include "settings.h"

static int on_command_line(GApplication *app, GApplicationCommandLine *cmdline, gpointer user_data)
{
    (void)user_data;
    int argc = 0;
    char **argv = g_application_command_line_get_arguments(cmdline, &argc);
    const char *target_page = "appearance";
    for (int i = 1; i < argc; i++)
    {
        if (g_strcmp0(argv[i], "--sync-theme") == 0)
        {
            BlurredThemeConfig cfg = {0};
            theme_config_load(&cfg);
            gboolean ok = theme_config_save_and_sync(&cfg, NULL);
            theme_config_clear(&cfg);
            g_strfreev(argv);
            return ok ? 0 : 1;
        }
        if (g_strcmp0(argv[i], "--page") == 0 && i + 1 < argc)
        {
            target_page = argv[i + 1];
            break;
        }
    }

    GtkWindow *win = gtk_application_get_active_window(GTK_APPLICATION(app));
    if (!win)
    {
        g_application_activate(app);
        win = gtk_application_get_active_window(GTK_APPLICATION(app));
    }

    if (win)
    {
        SettingsState *state = g_object_get_data(G_OBJECT(win), "settings-state");
        if (state && state->stack && target_page)
        {
            gtk_stack_set_visible_child_name(GTK_STACK(state->stack), target_page);
        }
        gtk_window_present(win);
    }

    g_strfreev(argv);
    return 0;
}

int main(int argc, char **argv)
{
    g_setenv("GSK_RENDERER", "gl", FALSE);
    g_setenv("GTK_A11Y", "none", FALSE);

    GtkApplication *app = gtk_application_new("com.github.blurredsettings",
                                              G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app, "activate", G_CALLBACK(activate_settings), NULL);
    g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), NULL);

    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
