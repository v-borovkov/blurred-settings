#include "settings.h"
#include <string.h>

typedef struct {
    SettingsState *state;
    GtkWidget *sink_dropdown;
    GtkWidget *sink_vol_scale;
    GtkWidget *sink_mute_switch;
    GtkWidget *src_dropdown;
    GtkWidget *src_vol_scale;
    GtkWidget *src_mute_switch;
    GtkWidget *mic_status_lbl;
    GPtrArray *sink_names;
    GPtrArray *src_names;
    gboolean syncing;
} SoundPageState;

static void sound_page_free(gpointer data)
{
    SoundPageState *sp = (SoundPageState *)data;
    if (!sp)
        return;
    if (sp->sink_names) g_ptr_array_free(sp->sink_names, TRUE);
    if (sp->src_names) g_ptr_array_free(sp->src_names, TRUE);
    g_free(sp);
}

static char *run_cmd_capture(const char * const *argv)
{
    g_autofree char *out = NULL;
    if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                     NULL, NULL, &out, NULL, NULL, NULL))
    {
        return g_steal_pointer(&out);
    }
    return NULL;
}

static void run_cmd_async(const char * const *argv)
{
    g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static double query_wpctl_volume(const char *target, gboolean *out_muted)
{
    if (out_muted) *out_muted = FALSE;
    const char * const argv[] = {"wpctl", "get-volume", target, NULL};
    g_autofree char *out = run_cmd_capture(argv);
    if (!out)
        return 1.0;

    if (out_muted && strstr(out, "MUTED") != NULL)
        *out_muted = TRUE;

    const char *p = strstr(out, "Volume:");
    if (p)
    {
        p += 7;
        while (*p == ' ') p++;
        double v = g_ascii_strtod(p, NULL);
        if (v >= 0.0 && v <= 2.0)
            return v;
    }
    return 1.0;
}

static void populate_devices(SoundPageState *sp)
{
    sp->syncing = TRUE;

    if (sp->sink_names) g_ptr_array_free(sp->sink_names, TRUE);
    if (sp->src_names) g_ptr_array_free(sp->src_names, TRUE);
    sp->sink_names = g_ptr_array_new_with_free_func(g_free);
    sp->src_names = g_ptr_array_new_with_free_func(g_free);

    /* Query default sink & source names via pactl */
    const char * const def_sink_argv[] = {"pactl", "get-default-sink", NULL};
    const char * const def_src_argv[]  = {"pactl", "get-default-source", NULL};
    g_autofree char *def_sink = run_cmd_capture(def_sink_argv);
    g_autofree char *def_src  = run_cmd_capture(def_src_argv);
    if (def_sink) g_strstrip(def_sink);
    if (def_src) g_strstrip(def_src);

    /* Output Sinks */
    GtkStringList *sink_model = gtk_string_list_new(NULL);
    guint active_sink = 0;
    const char * const sinks_argv[] = {"pactl", "list", "short", "sinks", NULL};
    g_autofree char *sinks_out = run_cmd_capture(sinks_argv);
    if (sinks_out)
    {
        g_auto(GStrv) lines = g_strsplit(sinks_out, "\n", 32);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (*lines[i] == '\0') continue;
            g_auto(GStrv) cols = g_strsplit(lines[i], "\t", 4);
            if (cols[0] && cols[1])
            {
                if (def_sink && strcmp(cols[1], def_sink) == 0)
                    active_sink = sp->sink_names->len;
                g_ptr_array_add(sp->sink_names, g_strdup(cols[1]));
                gtk_string_list_append(sink_model, cols[1]);
            }
        }
    }
    if (sp->sink_names->len == 0)
        gtk_string_list_append(sink_model, "Default Output");
    gtk_drop_down_set_model(GTK_DROP_DOWN(sp->sink_dropdown), G_LIST_MODEL(sink_model));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(sp->sink_dropdown), active_sink);
    g_object_unref(sink_model);

    /* Microphone Sources (skip .monitor loopback sources) */
    GtkStringList *src_model = gtk_string_list_new(NULL);
    guint active_src = 0;
    const char * const srcs_argv[] = {"pactl", "list", "short", "sources", NULL};
    g_autofree char *srcs_out = run_cmd_capture(srcs_argv);
    if (srcs_out)
    {
        g_auto(GStrv) lines = g_strsplit(srcs_out, "\n", 32);
        for (int i = 0; lines[i] != NULL; i++)
        {
            if (*lines[i] == '\0') continue;
            g_auto(GStrv) cols = g_strsplit(lines[i], "\t", 4);
            if (cols[0] && cols[1] && !g_str_has_suffix(cols[1], ".monitor"))
            {
                if (def_src && strcmp(cols[1], def_src) == 0)
                    active_src = sp->src_names->len;
                g_ptr_array_add(sp->src_names, g_strdup(cols[1]));
                gtk_string_list_append(src_model, cols[1]);
            }
        }
    }
    if (sp->src_names->len == 0)
        gtk_string_list_append(src_model, "No hardware microphone detected");
    gtk_drop_down_set_model(GTK_DROP_DOWN(sp->src_dropdown), G_LIST_MODEL(src_model));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(sp->src_dropdown), active_src);
    g_object_unref(src_model);

    /* Sync volume sliders & mute switches */
    gboolean sink_muted = FALSE, src_muted = FALSE;
    double sink_vol = query_wpctl_volume("@DEFAULT_AUDIO_SINK@", &sink_muted);
    double src_vol  = query_wpctl_volume("@DEFAULT_AUDIO_SOURCE@", &src_muted);

    gtk_range_set_value(GTK_RANGE(sp->sink_vol_scale), sink_vol * 100.0);
    gtk_switch_set_active(GTK_SWITCH(sp->sink_mute_switch), sink_muted);

    gtk_range_set_value(GTK_RANGE(sp->src_vol_scale), src_vol * 100.0);
    gtk_switch_set_active(GTK_SWITCH(sp->src_mute_switch), src_muted);

    if (sp->mic_status_lbl)
    {
        g_autofree char *msg = NULL;
        if (sp->src_names->len == 0)
            msg = g_strdup("No microphone input source found in PipeWire / PulseAudio");
        else if (src_muted)
            msg = g_strdup_printf("Microphone is MUTED (%u input device%s detected)",
                                  sp->src_names->len, sp->src_names->len == 1 ? "" : "s");
        else
            msg = g_strdup_printf("Active at %.0f%% input gain (%u input device%s detected)",
                                  src_vol * 100.0, sp->src_names->len, sp->src_names->len == 1 ? "" : "s");
        gtk_label_set_text(GTK_LABEL(sp->mic_status_lbl), msg);
    }

    sp->syncing = FALSE;
}

static void on_sink_selected(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)obj; (void)pspec;
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing || !sp->sink_names || sp->sink_names->len == 0) return;
    guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(sp->sink_dropdown));
    if (idx < sp->sink_names->len)
    {
        const char *name = g_ptr_array_index(sp->sink_names, idx);
        const char * const argv[] = {"pactl", "set-default-sink", name, NULL};
        run_cmd_async(argv);
    }
}

static void on_src_selected(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)obj; (void)pspec;
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing || !sp->src_names || sp->src_names->len == 0) return;
    guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(sp->src_dropdown));
    if (idx < sp->src_names->len)
    {
        const char *name = g_ptr_array_index(sp->src_names, idx);
        const char * const argv[] = {"pactl", "set-default-source", name, NULL};
        run_cmd_async(argv);
    }
}

static void on_sink_vol_changed(GtkRange *range, gpointer user_data)
{
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing) return;
    double pct = gtk_range_get_value(range);
    char val_str[24];
    g_snprintf(val_str, sizeof(val_str), "%.2f", pct / 100.0);
    const char * const argv[] = {"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", val_str, NULL};
    run_cmd_async(argv);
}

static void on_sink_mute_toggled(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing) return;
    gboolean muted = gtk_switch_get_active(GTK_SWITCH(obj));
    const char * const argv[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", muted ? "1" : "0", NULL};
    run_cmd_async(argv);
}

static void on_src_vol_changed(GtkRange *range, gpointer user_data)
{
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing) return;
    double pct = gtk_range_get_value(range);
    char val_str[24];
    g_snprintf(val_str, sizeof(val_str), "%.2f", pct / 100.0);
    const char * const argv[] = {"wpctl", "set-volume", "@DEFAULT_AUDIO_SOURCE@", val_str, NULL};
    run_cmd_async(argv);
}

static void on_src_mute_toggled(GObject *obj, GParamSpec *pspec, gpointer user_data)
{
    (void)pspec;
    const SoundPageState *sp = (const SoundPageState *)user_data;
    if (sp->syncing) return;
    gboolean muted = gtk_switch_get_active(GTK_SWITCH(obj));
    const char * const argv[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", muted ? "1" : "0", NULL};
    run_cmd_async(argv);
    populate_devices(sp);
}

static void on_refresh_sound_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    populate_devices((SoundPageState *)user_data);
}

static void on_open_pavucontrol_clicked(GtkButton *btn, gpointer user_data)
{
    (void)btn; (void)user_data;
    const char * const argv[] = {"pavucontrol", "-t", "4", NULL};
    run_cmd_async(argv);
}

static GtkWidget *make_sound_card(const char *title, const char *subtitle, GtkWidget *ctrl)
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

    gtk_widget_set_valign(ctrl, GTK_ALIGN_CENTER);

gtk_box_append(GTK_BOX(row), lbl_box);
gtk_box_append(GTK_BOX(row), ctrl);
return row;
}
GtkWidget *build_sound_settings_page(SettingsState *state)
{
SoundPageState *sp = g_new0(SoundPageState, 1);
sp->state = state;
GtkWidget *scroll = gtk_scrolled_window_new();
gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
gtk_widget_set_vexpand(scroll, TRUE);
g_object_set_data_full(G_OBJECT(scroll), "sound-page-state", sp, sound_page_free);
GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
gtk_widget_add_css_class(box, "settings-page");
gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);
/* Microphone Status & Quick Actions Banner */
GtkWidget *action_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
GtkWidget *ref_btn = gtk_button_new_with_label("Refresh Devices");
gtk_widget_add_css_class(ref_btn, "settings-pill-btn");
g_signal_connect(ref_btn, "clicked", G_CALLBACK(on_refresh_sound_clicked), sp);
gtk_box_append(GTK_BOX(action_box), ref_btn);
if (g_find_program_in_path("pavucontrol"))
{
GtkWidget *pav_btn = gtk_button_new_with_label("Advanced Mixer");
gtk_widget_add_css_class(pav_btn, "settings-pill-btn");
g_signal_connect(pav_btn, "clicked", G_CALLBACK(on_open_pavucontrol_clicked), sp);
gtk_box_append(GTK_BOX(action_box), pav_btn);
}
GtkWidget *status_card = make_sound_card("Microphone & Audio Status", "Checking PipeWire / PulseAudio inputs...", action_box);
GtkWidget *lbl_col = gtk_widget_get_first_child(status_card);
sp->mic_status_lbl = gtk_widget_get_last_child(lbl_col);
gtk_box_append(GTK_BOX(box), status_card);
/* Microphone Device, Input Gain & Mute */
GtkWidget *src_dd = gtk_drop_down_new(NULL, NULL);
gtk_widget_set_size_request(src_dd, 250, -1);
g_signal_connect(src_dd, "notify::selected", G_CALLBACK(on_src_selected), sp);
sp->src_dropdown = src_dd;
gtk_box_append(GTK_BOX(box),
make_sound_card("Microphone Input Device", "Select active recording microphone", src_dd));
GtkWidget *src_vol = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 150.0, 2.0);
gtk_widget_set_size_request(src_vol, 210, -1);
g_signal_connect(src_vol, "value-changed", G_CALLBACK(on_src_vol_changed), sp);
sp->src_vol_scale = src_vol;
gtk_box_append(GTK_BOX(box),
make_sound_card("Microphone Input Gain", "Adjust capture sensitivity (0% – 150%)", src_vol));
GtkWidget *src_mute = gtk_switch_new();
g_signal_connect(src_mute, "notify::active", G_CALLBACK(on_src_mute_toggled), sp);
sp->src_mute_switch = src_mute;
gtk_box_append(GTK_BOX(box),
make_sound_card("Mute Microphone", "Disable microphone audio capture globally", src_mute));
/* Output Device, Master Volume & Mute */
GtkWidget *sink_dd = gtk_drop_down_new(NULL, NULL);
gtk_widget_set_size_request(sink_dd, 250, -1);
g_signal_connect(sink_dd, "notify::selected", G_CALLBACK(on_sink_selected), sp);
sp->sink_dropdown = sink_dd;
gtk_box_append(GTK_BOX(box),
make_sound_card("Output Playback Device", "Select speakers or headphones", sink_dd));
GtkWidget *sink_vol = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0.0, 150.0, 2.0);
gtk_widget_set_size_request(sink_vol, 210, -1);
g_signal_connect(sink_vol, "value-changed", G_CALLBACK(on_sink_vol_changed), sp);
sp->sink_vol_scale = sink_vol;
gtk_box_append(GTK_BOX(box),
make_sound_card("Master Output Volume", "Adjust system playback volume (0% – 150%)", sink_vol));
GtkWidget *sink_mute = gtk_switch_new();
g_signal_connect(sink_mute, "notify::active", G_CALLBACK(on_sink_mute_toggled), sp);
sp->sink_mute_switch = sink_mute;
gtk_box_append(GTK_BOX(box),
make_sound_card("Mute Output Audio", "Silence system playback output", sink_mute));
populate_devices(sp);
return scroll;
}
