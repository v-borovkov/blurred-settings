#include "settings.h"
#include <sys/utsname.h>
#include <string.h>

static char *read_os_pretty_name(void)
{
    g_autofree char *contents = NULL;
    if (!g_file_get_contents("/etc/os-release", &contents, NULL, NULL) || !contents)
        return g_strdup("Linux");

    g_auto(GStrv) lines = g_strsplit(contents, "\n", 64);
    for (int i = 0; lines[i] != NULL; i++)
    {
        if (g_str_has_prefix(lines[i], "PRETTY_NAME="))
        {
            const char *val = lines[i] + 12;
            char *clean = g_strdup(val);
            g_strdelimit(clean, "\"'", ' ');
            g_strstrip(clean);
            return clean;
        }
    }
    return g_strdup("Linux");
}

static char *read_cpu_info(void)
{
    g_autofree char *contents = NULL;
    g_autofree char *model = NULL;
    if (g_file_get_contents("/proc/cpuinfo", &contents, NULL, NULL) && contents)
    {
        g_auto(GStrv) lines = g_strsplit(contents, "\n", 128);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (g_str_has_prefix(lines[i], "model name"))
            {
                const char *colon = strchr(lines[i], ':');
                if (colon)
                {
                    model = g_strdup(colon + 1);
                    g_strstrip(model);
                    break;
                }
            }
        }
    }
    guint cores = g_get_num_processors();
    return g_strdup_printf("%s (%u threads)", model ? model : "Unknown Processor", cores);
}

static char *read_gpu_info(void)
{
    const char * const argv[] = {"lspci", NULL};
    g_autofree char *out = NULL;
    if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                     NULL, NULL, &out, NULL, NULL, NULL) && out)
    {
        g_auto(GStrv) lines = g_strsplit(out, "\n", 128);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (strstr(lines[i], "VGA compatible controller") != NULL ||
                strstr(lines[i], "3D controller") != NULL ||
                strstr(lines[i], "Display controller") != NULL)
            {
                const char *c1 = strchr(lines[i], ':');
                const char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
                if (c2)
                {
                    char *gpu = g_strdup(c2 + 1);
                    g_strstrip(gpu);
                    return gpu;
                }
            }
        }
    }
    return g_strdup("Wayland / Mesa DRM Graphics");
}

static char *read_memory_info(void)
{
    g_autofree char *contents = NULL;
    guint64 total_kb = 0, avail_kb = 0;
    if (g_file_get_contents("/proc/meminfo", &contents, NULL, NULL) && contents)
    {
        g_auto(GStrv) lines = g_strsplit(contents, "\n", 32);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (g_str_has_prefix(lines[i], "MemTotal:"))
                total_kb = g_ascii_strtoull(lines[i] + 9, NULL, 10);
            else if (g_str_has_prefix(lines[i], "MemAvailable:"))
                avail_kb = g_ascii_strtoull(lines[i] + 13, NULL, 10);
        }
    }
    if (total_kb > 0)
    {
        double tot_gb = (double)total_kb / (1024.0 * 1024.0);
        double used_gb = (double)(total_kb > avail_kb ? total_kb - avail_kb : 0) / (1024.0 * 1024.0);
        int pct = (int)((used_gb / tot_gb) * 100.0 + 0.5);
        return g_strdup_printf("%.2f GiB / %.2f GiB (%d%%)", used_gb, tot_gb, pct);
    }
    return g_strdup("Unknown");
}

static char *read_disk_info(void)
{
    g_autoptr(GFile) root = g_file_new_for_path("/");
    g_autoptr(GFileInfo) info = g_file_query_filesystem_info(
        root,
        G_FILE_ATTRIBUTE_FILESYSTEM_SIZE "," G_FILE_ATTRIBUTE_FILESYSTEM_USED,
        NULL, NULL);
    if (info)
    {
        guint64 sz = g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_FILESYSTEM_SIZE);
        guint64 used = g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_FILESYSTEM_USED);
        if (sz > 0)
        {
            double sz_gb = (double)sz / (1024.0 * 1024.0 * 1024.0);
            double used_gb = (double)used / (1024.0 * 1024.0 * 1024.0);
            int pct = (int)((used_gb / sz_gb) * 100.0 + 0.5);
            return g_strdup_printf("%.1f GiB / %.1f GiB (%d%%) on /", used_gb, sz_gb, pct);
        }
    }
    return g_strdup("Unknown");
}

static char *read_uptime_info(void)
{
    g_autofree char *contents = NULL;
    if (g_file_get_contents("/proc/uptime", &contents, NULL, NULL) && contents)
    {
        double secs = g_ascii_strtod(contents, NULL);
        guint64 total = (guint64)secs;
        guint64 days = total / 86400;
        guint64 hrs = (total % 86400) / 3600;
        guint64 mins = (total % 3600) / 60;
        if (days > 0)
            return g_strdup_printf("%llud %lluh %llum", (unsigned long long)days, (unsigned long long)hrs, (unsigned long long)mins);
        return g_strdup_printf("%lluh %llum", (unsigned long long)hrs, (unsigned long long)mins);
    }
    return g_strdup("Unknown");
}

static GtkWidget *make_sys_info_row(const char *title, const char *value)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(row, "settings-card");

    GtkWidget *t = gtk_label_new(title);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_widget_set_size_request(t, 180, -1);
    gtk_widget_add_css_class(t, "settings-row-title");

    GtkWidget *v = gtk_label_new(value);
    gtk_widget_set_halign(v, GTK_ALIGN_END);
    gtk_widget_set_hexpand(v, TRUE);
    gtk_label_set_selectable(GTK_LABEL(v), TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(v), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(v, "settings-row-sub");

    gtk_box_append(GTK_BOX(row), t);
    gtk_box_append(GTK_BOX(row), v);
    return row;
}

static void on_update_suite_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    gboolean full_os = GPOINTER_TO_INT(user_data);
    const char *cmd = full_os
        ? "foot -e bash -lc 'blurred-update --system; printf \"\\nPress Enter to close...\"; read -r'"
        : "foot -e bash -lc 'blurred-update; printf \"\\nPress Enter to close...\"; read -r'";
    g_spawn_command_line_async(cmd, NULL);
}

static void on_copy_specs_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    const char *summary = (const char *)user_data;
    GdkClipboard *cb = gdk_display_get_clipboard(gdk_display_get_default());
    if (cb && summary)
        gdk_clipboard_set_text(cb, summary);
    gtk_button_set_label(btn, "Copied Specs!");
}

GtkWidget *build_system_settings_page(SettingsState *state)
{
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    struct utsname uts;
    memset(&uts, 0, sizeof(uts));
    uname(&uts);

    g_autofree char *os_name = read_os_pretty_name();
    g_autofree char *kernel_str = g_strdup_printf("%s %s (%s)",
                                                  uts.sysname[0] ? uts.sysname : "Linux",
                                                  uts.release[0] ? uts.release : "",
                                                  uts.machine[0] ? uts.machine : "");
    g_autofree char *host_str = g_strdup_printf("%s @ %s",
                                                g_get_user_name(),
                                                uts.nodename[0] ? uts.nodename : "localhost");
    g_autofree char *uptime_str = read_uptime_info();
    g_autofree char *cpu_str = read_cpu_info();
    g_autofree char *gpu_str = read_gpu_info();
    g_autofree char *mem_str = read_memory_info();
    g_autofree char *disk_str = read_disk_info();
    g_autofree char *gtk_str = g_strdup_printf("GTK %u.%u.%u  •  Wayland / Wayfire",
                                               gtk_get_major_version(),
                                               gtk_get_minor_version(),
                                               gtk_get_micro_version());
    const char *theme_name = (state && state->theme.accent_name) ? state->theme.accent_name : "orange";
    g_autofree char *de_str = g_strdup_printf("Blurred Desktop Suite  (%s %s)",
                                              theme_name,
                                              (state && state->theme.is_light) ? "Light" : "Dark");

    char *summary = g_strdup_printf(
        "%s\n"
        "OS: %s\n"
        "Kernel: %s\n"
        "Uptime: %s\n"
        "DE: %s\n"
        "Toolkit: %s\n"
        "CPU: %s\n"
        "GPU: %s\n"
        "Memory: %s\n"
        "Disk: %s",
        host_str, os_name, kernel_str, uptime_str, de_str, gtk_str, cpu_str, gpu_str, mem_str, disk_str);

    /* Top Header Card with Copy Specs button */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(hdr, "settings-card");

    GtkWidget *h_lbls = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(h_lbls, TRUE);
    GtkWidget *ht = gtk_label_new(host_str);
    gtk_widget_set_halign(ht, GTK_ALIGN_START);
    gtk_widget_add_css_class(ht, "settings-row-title");
    GtkWidget *hs = gtk_label_new(de_str);
    gtk_widget_set_halign(hs, GTK_ALIGN_START);
    gtk_widget_add_css_class(hs, "settings-row-sub");
    gtk_box_append(GTK_BOX(h_lbls), ht);
    gtk_box_append(GTK_BOX(h_lbls), hs);

    GtkWidget *copy_btn = gtk_button_new_with_label("Copy System Specs");
    gtk_widget_add_css_class(copy_btn, "settings-pill-btn");
    gtk_widget_set_valign(copy_btn, GTK_ALIGN_CENTER);
    g_object_set_data_full(G_OBJECT(copy_btn), "sys-summary", summary, g_free);
    g_signal_connect(copy_btn, "clicked", G_CALLBACK(on_copy_specs_clicked), summary);

    gtk_box_append(GTK_BOX(hdr), h_lbls);
    gtk_box_append(GTK_BOX(hdr), copy_btn);
    gtk_box_append(GTK_BOX(box), hdr);

    /* Software & System Updates Card */
    GtkWidget *upd_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(upd_card, "settings-card");

    GtkWidget *u_lbls = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(u_lbls, TRUE);
    GtkWidget *ut = gtk_label_new("Software & System Updates");
    gtk_widget_set_halign(ut, GTK_ALIGN_START);
    gtk_widget_add_css_class(ut, "settings-row-title");
    GtkWidget *us = gtk_label_new("Update Blurred Desktop apps from GitHub or run full openSUSE Tumbleweed + Suite upgrade");
    gtk_widget_set_halign(us, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(us), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(us, "settings-row-sub");
    gtk_box_append(GTK_BOX(u_lbls), ut);
    gtk_box_append(GTK_BOX(u_lbls), us);

    GtkWidget *upd_suite_btn = gtk_button_new_with_label("Update Suite");
    gtk_widget_add_css_class(upd_suite_btn, "settings-pill-btn");
    gtk_widget_set_valign(upd_suite_btn, GTK_ALIGN_CENTER);
    g_signal_connect(upd_suite_btn, "clicked", G_CALLBACK(on_update_suite_clicked), GINT_TO_POINTER(FALSE));

    GtkWidget *upd_os_btn = gtk_button_new_with_label("Update Full OS");
    gtk_widget_add_css_class(upd_os_btn, "settings-pill-btn");
    gtk_widget_set_valign(upd_os_btn, GTK_ALIGN_CENTER);
    g_signal_connect(upd_os_btn, "clicked", G_CALLBACK(on_update_suite_clicked), GINT_TO_POINTER(TRUE));

    gtk_box_append(GTK_BOX(upd_card), u_lbls);
    gtk_box_append(GTK_BOX(upd_card), upd_suite_btn);
    gtk_box_append(GTK_BOX(upd_card), upd_os_btn);
    gtk_box_append(GTK_BOX(box), upd_card);

    gtk_box_append(GTK_BOX(box), make_sys_info_row("Operating System", os_name));
    gtk_box_append(GTK_BOX(box), make_sys_info_row("Kernel", kernel_str));
    gtk_box_append(GTK_BOX(box), make_sys_info_row("Uptime", uptime_str));
    gtk_box_append(GTK_BOX(box), make_sys_info_row("Desktop & Theme", de_str));

gtk_box_append(GTK_BOX(box), make_sys_info_row("UI Runtime", gtk_str));
gtk_box_append(GTK_BOX(box), make_sys_info_row("Processor (CPU)", cpu_str));
gtk_box_append(GTK_BOX(box), make_sys_info_row("Graphics (GPU)", gpu_str));
gtk_box_append(GTK_BOX(box), make_sys_info_row("Memory (RAM)", mem_str));
gtk_box_append(GTK_BOX(box), make_sys_info_row("Storage", disk_str));
return scroll;
}
