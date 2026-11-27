#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct {
    char *label;
    char *wf_mode;
    char *randr_mode;
    gboolean current;
    gboolean preferred;
} DisplayModeInfo;

typedef struct {
    char *name;
    char *description;
    gboolean enabled;
    double scale;
    char *transform;
    char *position;
    gboolean vrr;
    GPtrArray *modes;
    int active_mode_idx;
} DisplayOutputInfo;

typedef struct {
    SettingsState *state;
    GPtrArray *outputs;
    int selected_idx;
    GtkWidget *monitor_dropdown;
    GtkWidget *summary_title;
    GtkWidget *summary_sub;
    GtkWidget *mode_dropdown;
    GtkWidget *scale_dropdown;
    GtkWidget *transform_dropdown;
    GtkWidget *position_dropdown;
    GtkWidget *vrr_switch;
    gboolean syncing_controls;
} DisplayPageCtx;

static void free_mode_info(gpointer p) {
    DisplayModeInfo *m = (DisplayModeInfo *)p;
    if (!m) return;
    g_free(m->label); g_free(m->wf_mode); g_free(m->randr_mode); g_free(m);
}

static void free_output_info(gpointer p) {
    DisplayOutputInfo *o = (DisplayOutputInfo *)p;
    if (!o) return;
    g_free(o->name); g_free(o->description); g_free(o->transform); g_free(o->position);
    if (o->modes) g_ptr_array_free(o->modes, TRUE);
    g_free(o);
}

static void free_display_ctx(gpointer data) {
    DisplayPageCtx *ctx = (DisplayPageCtx *)data;
    if (!ctx) return;
    if (ctx->outputs) g_ptr_array_free(ctx->outputs, TRUE);
    g_free(ctx);
}

static void load_wayfire_output_overrides(DisplayOutputInfo *out) {
    if (!out || !out->name) return;
    char *ini_path = get_wayfire_ini_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL)) {
        char *group = g_strdup_printf("output:%s", out->name);
        if (g_key_file_has_group(kf, group)) {
            if (g_key_file_has_key(kf, group, "scale", NULL)) {
                double sc = g_key_file_get_double(kf, group, "scale", NULL);
                if (sc >= 0.5 && sc <= 4.0) out->scale = sc;
            }
            if (g_key_file_has_key(kf, group, "transform", NULL)) {
                char *tr = g_key_file_get_string(kf, group, "transform", NULL);
                if (tr && *tr) { g_free(out->transform); out->transform = tr; } else g_free(tr);
            }
            if (g_key_file_has_key(kf, group, "position", NULL)) {
                char *pos = g_key_file_get_string(kf, group, "position", NULL);
                if (pos && *pos) { g_free(out->position); out->position = pos; } else g_free(pos);
            }
            if (g_key_file_has_key(kf, group, "vrr", NULL))
                out->vrr = g_key_file_get_boolean(kf, group, "vrr", NULL);
            if (g_key_file_has_key(kf, group, "mode", NULL)) {
                char *saved = g_key_file_get_string(kf, group, "mode", NULL);
                if (saved && *saved) {
                    int match = -1;
                    for (guint i = 0; i < out->modes->len; i++) {
                        DisplayModeInfo *m = g_ptr_array_index(out->modes, i);
                        if (g_strcmp0(m->wf_mode, saved) == 0) { match = (int)i; break; }
                    }
                    if (match >= 0 && out->active_mode_idx < 0) out->active_mode_idx = match;
                    else if (match < 0 && g_strcmp0(saved, "auto") != 0) {
                        DisplayModeInfo *c = g_new0(DisplayModeInfo, 1);
                        c->wf_mode = g_strdup(saved); c->randr_mode = g_strdup(saved);
                        c->label = g_strdup_printf("%s (Saved)", saved);
                        g_ptr_array_add(out->modes, c);
                        if (out->active_mode_idx < 0) out->active_mode_idx = (int)out->modes->len - 1;
                    }
                }
                g_free(saved);
            }
        }
        g_free(group);
    }
    g_key_file_free(kf); g_free(ini_path);
}

static GPtrArray *probe_display_outputs(void) {
    GPtrArray *outputs = g_ptr_array_new_with_free_func(free_output_info);
    char *stdout_buf = NULL;
    gint exit_status = 0;

    if (g_spawn_command_line_sync("wlr-randr", &stdout_buf, NULL, &exit_status, NULL) &&
        stdout_buf && exit_status == 0) {
        char **lines = g_strsplit(stdout_buf, "\n", -1);
        DisplayOutputInfo *cur = NULL;
        gboolean in_modes = FALSE;

        for (int i = 0; lines && lines[i] != NULL; i++) {
            const char *line = lines[i];
            if (*line == '\0') continue;

            if (line[0] != ' ' && line[0] != '\t') {
                in_modes = FALSE;
                char *sp = strchr(line, ' ');
                char *name = sp ? g_strndup(line, sp - line) : g_strdup(line);
                g_strstrip(name);
                if (*name != '\0') {
                    cur = g_new0(DisplayOutputInfo, 1);
                    cur->name = name; cur->enabled = TRUE; cur->scale = 1.0;
                    cur->transform = g_strdup("normal"); cur->position = g_strdup("auto");
                    cur->modes = g_ptr_array_new_with_free_func(free_mode_info);
                    cur->active_mode_idx = -1;
                    if (sp) {
                        const char *desc = sp + 1;
                        while (*desc == ' ') desc++;
                        if (*desc == '"') {
                            desc++;
                            const char *endq = strrchr(desc, '"');
                            cur->description = endq ? g_strndup(desc, endq - desc) : g_strdup(desc);
                        } else if (*desc != '\0') cur->description = g_strdup(desc);
                    }
                    if (!cur->description || !*cur->description) {
                        g_free(cur->description);
                        cur->description = g_strdup("Wayland Display Output");
                    }
                    g_ptr_array_add(outputs, cur);
                } else g_free(name);
                continue;
            }
            if (!cur) continue;
            char *trimmed = g_strdup(line);
            g_strstrip(trimmed);

            if (g_str_has_prefix(trimmed, "Enabled:")) { cur->enabled = (strstr(trimmed, "yes") != NULL); in_modes = FALSE; }
            else if (g_str_has_prefix(trimmed, "Scale:")) { double sc = g_ascii_strtod(trimmed + 6, NULL); if (sc >= 0.5 && sc <= 4.0) cur->scale = sc; in_modes = FALSE; }
            else if (g_str_has_prefix(trimmed, "Transform:")) { const char *v = trimmed + 10; while (*v == ' ') v++; if (*v) { g_free(cur->transform); cur->transform = g_strdup(v); } in_modes = FALSE; }
            else if (g_str_has_prefix(trimmed, "Position:")) { const char *v = trimmed + 9; while (*v == ' ') v++; if (*v) { g_free(cur->position); cur->position = g_strdup(v); } in_modes = FALSE; }
            else if (g_str_has_prefix(trimmed, "Adaptive Sync:")) { cur->vrr = (strstr(trimmed, "enabled") != NULL); in_modes = FALSE; }
            else if (g_strcmp0(trimmed, "Modes:") == 0) in_modes = TRUE;
            else if (in_modes) {
                int w = 0, h = 0; double hz = 0.0;
                if (sscanf(trimmed, "%dx%d px, %lf Hz", &w, &h, &hz) == 3 && w > 0 && h > 0 && hz > 1.0) {
                    gboolean is_cur = (strstr(trimmed, "(current)") != NULL);
                    gboolean is_pref = (strstr(trimmed, "(preferred)") != NULL);
                    int mhz = (int)llround(hz * 1000.0);
                    DisplayModeInfo *mi = g_new0(DisplayModeInfo, 1);
                    mi->wf_mode = g_strdup_printf("%dx%d@%d", w, h, mhz);
                    mi->randr_mode = g_strdup_printf("%dx%d@%.6fHz", w, h, hz);
                    mi->current = is_cur; mi->preferred = is_pref;
                    mi->label = g_strdup_printf("%d × %d @ %.2f Hz%s%s", w, h, hz,
                                                is_pref ? "  ★ Preferred" : "", is_cur ? "  (Active)" : "");
                    gboolean dup = FALSE;
                    for (guint k = 0; k < cur->modes->len; k++) {
                        DisplayModeInfo *prev = g_ptr_array_index(cur->modes, k);
                        if (g_strcmp0(prev->wf_mode, mi->wf_mode) == 0) {
                            if (is_cur) cur->active_mode_idx = (int)k;
                            dup = TRUE; break;
                        }
                    }
                    if (!dup) {
                        g_ptr_array_add(cur->modes, mi);
                        if (is_cur || (cur->active_mode_idx < 0 && is_pref)) cur->active_mode_idx = (int)cur->modes->len - 1;
                    } else free_mode_info(mi);
                }
            }
            g_free(trimmed);
        }
        g_strfreev(lines);
    }
    g_free(stdout_buf);

    for (guint i = 0; i < outputs->len; i++) {
        DisplayOutputInfo *out = g_ptr_array_index(outputs, i);
        DisplayModeInfo *auto_m = g_new0(DisplayModeInfo, 1);
        auto_m->wf_mode = g_strdup("auto"); auto_m->randr_mode = g_strdup("auto");
        auto_m->label = g_strdup("Auto (Compositor Default)");
        g_ptr_array_add(out->modes, auto_m);
        load_wayfire_output_overrides(out);
        if (out->active_mode_idx < 0) out->active_mode_idx = 0;
    }
    return outputs;
}

static const double k_scale_vals[] = {1.0, 1.25, 1.5, 1.75, 2.0};
static const char *const k_scale_labels[] = {
    "100%  (1.0x Native)", "125%  (1.25x)", "150%  (1.5x)", "175%  (1.75x)", "200%  (2.0x HiDPI)", NULL};

static const char *const k_transform_vals[] = {
    "normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"};
static const char *const k_transform_labels[] = {
    "Normal (0° Landscape)", "90° Counter-Clockwise", "180° Inverted", "270° Clockwise",
    "Flipped Horizontal", "Flipped + 90°", "Flipped + 180°", "Flipped + 270°", NULL};

static void sync_controls_to_selected_output(DisplayPageCtx *ctx) {
    if (!ctx || !ctx->outputs || ctx->outputs->len == 0) return;
    ctx->syncing_controls = TRUE;
    if (ctx->selected_idx < 0 || ctx->selected_idx >= (int)ctx->outputs->len) ctx->selected_idx = 0;
    DisplayOutputInfo *out = g_ptr_array_index(ctx->outputs, ctx->selected_idx);

    char *title = g_strdup_printf("%s — %s", out->name, out->description);
    gtk_label_set_text(GTK_LABEL(ctx->summary_title), title);
    g_free(title);

    DisplayModeInfo *cur_m = (out->active_mode_idx >= 0 && out->active_mode_idx < (int)out->modes->len)
                                 ? g_ptr_array_index(out->modes, out->active_mode_idx) : NULL;
    char *sub = g_strdup_printf("Active Mode: %s   •   Scale: %.2fx   •   Position: %s",
                                cur_m ? cur_m->wf_mode : "auto", out->scale, out->position ? out->position : "auto");
    gtk_label_set_text(GTK_LABEL(ctx->summary_sub), sub);
    g_free(sub);

    GtkStringList *mode_list = gtk_string_list_new(NULL);
    for (guint i = 0; i < out->modes->len; i++) {
        DisplayModeInfo *m = g_ptr_array_index(out->modes, i);
        gtk_string_list_append(mode_list, m->label);
    }
    gtk_drop_down_set_model(GTK_DROP_DOWN(ctx->mode_dropdown), G_LIST_MODEL(mode_list));
    g_object_unref(mode_list);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->mode_dropdown),
                               (guint)CLAMP(out->active_mode_idx, 0, (int)out->modes->len - 1));

    guint scale_sel = 0; double best = 99.0;
    for (guint i = 0; i < G_N_ELEMENTS(k_scale_vals); i++) {
        if (fabs(out->scale - k_scale_vals[i]) < best) { best = fabs(out->scale - k_scale_vals[i]); scale_sel = i; }
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->scale_dropdown), scale_sel);

    guint tr_sel = 0;
    for (guint i = 0; i < G_N_ELEMENTS(k_transform_vals); i++) {
        if (g_strcmp0(out->transform, k_transform_vals[i]) == 0) { tr_sel = i; break; }
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->transform_dropdown), tr_sel);

    GtkStringList *pos_list = gtk_string_list_new(NULL);
    gtk_string_list_append(pos_list, "Auto (Compositor Managed)");
    gtk_string_list_append(pos_list, "0,0  (Origin / Primary Left)");
    guint pos_sel = 0;
    if (g_strcmp0(out->position, "0,0") == 0) pos_sel = 1;
    else if (out->position && g_strcmp0(out->position, "auto") != 0) {
        char *cl = g_strdup_printf("%s  (Custom Coordinates)", out->position);
        gtk_string_list_append(pos_list, cl); g_free(cl); pos_sel = 2;
    }
    gtk_drop_down_set_model(GTK_DROP_DOWN(ctx->position_dropdown), G_LIST_MODEL(pos_list));
    g_object_unref(pos_list);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(ctx->position_dropdown), pos_sel);
    gtk_switch_set_active(GTK_SWITCH(ctx->vrr_switch), out->vrr);
    ctx->syncing_controls = FALSE;
}

static void on_monitor_selected(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; DisplayPageCtx *ctx = (DisplayPageCtx *)user_data;
    if (!ctx || ctx->syncing_controls) return;
    ctx->selected_idx = (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
    sync_controls_to_selected_output(ctx);
}

static gboolean save_output_to_wayfire_ini(const DisplayOutputInfo *out, const char *wf_mode,
                                           double scale, const char *transform, const char *position,
                                           gboolean vrr, GError **error) {
    char *ini_path = get_wayfire_ini_path();
    GKeyFile *kf = g_key_file_new();
    g_key_file_load_from_file(kf, ini_path, G_KEY_FILE_KEEP_COMMENTS, NULL);

    char *group = g_strdup_printf("output:%s", out->name);
    if (!g_key_file_has_key(kf, group, "depth", NULL)) g_key_file_set_integer(kf, group, "depth", 8);
    if (!g_key_file_has_key(kf, group, "hdr", NULL)) g_key_file_set_boolean(kf, group, "hdr", FALSE);
    if (!g_key_file_has_key(kf, group, "icc_profile", NULL)) g_key_file_set_string(kf, group, "icc_profile", "");
    g_key_file_set_string(kf, group, "mode", wf_mode);
    g_key_file_set_string(kf, group, "position", position);
    char sc_buf[32]; g_ascii_formatd(sc_buf, sizeof(sc_buf), "%.6f", scale);
    g_key_file_set_string(kf, group, "scale", sc_buf);
    g_key_file_set_string(kf, group, "transform", transform);
    g_key_file_set_boolean(kf, group, "vrr", vrr);

    gboolean ok = g_key_file_save_to_file(kf, ini_path, error);
    g_free(group); g_key_file_free(kf); g_free(ini_path);
    return ok;
}

static void on_apply_display_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; DisplayPageCtx *ctx = (DisplayPageCtx *)user_data;
    if (!ctx || !ctx->outputs || ctx->outputs->len == 0) return;
    DisplayOutputInfo *out = g_ptr_array_index(ctx->outputs, ctx->selected_idx);

    guint m_idx = MIN(gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->mode_dropdown)), out->modes->len - 1);
    DisplayModeInfo *sel_mode = g_ptr_array_index(out->modes, m_idx);
    guint s_idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->scale_dropdown));
    double new_scale = (s_idx < G_N_ELEMENTS(k_scale_vals)) ? k_scale_vals[s_idx] : 1.0;
    guint t_idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->transform_dropdown));
    const char *new_tr = (t_idx < G_N_ELEMENTS(k_transform_vals)) ? k_transform_vals[t_idx] : "normal";
    guint p_idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(ctx->position_dropdown));
    const char *new_pos = (p_idx == 1) ? "0,0" : ((p_idx == 2 && out->position) ? out->position : "auto");
    gboolean new_vrr = gtk_switch_get_active(GTK_SWITCH(ctx->vrr_switch));

    GError *err = NULL;
    if (!save_output_to_wayfire_ini(out, sel_mode->wf_mode, new_scale, new_tr, new_pos, new_vrr, &err)) {
        if (ctx->state && ctx->state->status_label && err)
            gtk_label_set_text(GTK_LABEL(ctx->state->status_label), err->message);
        g_clear_error(&err);
        return;
    }

    char sc_str[32]; g_ascii_formatd(sc_str, sizeof(sc_str), "%.4f", new_scale);
    GPtrArray *argv = g_ptr_array_new();
    g_ptr_array_add(argv, (gpointer)"wlr-randr");
    g_ptr_array_add(argv, (gpointer)"--output");
    g_ptr_array_add(argv, (gpointer)out->name);
    if (g_strcmp0(sel_mode->randr_mode, "auto") != 0) {
        g_ptr_array_add(argv, (gpointer)"--mode");
        g_ptr_array_add(argv, (gpointer)sel_mode->randr_mode);
    }
    g_ptr_array_add(argv, (gpointer)"--scale"); g_ptr_array_add(argv, (gpointer)sc_str);
    g_ptr_array_add(argv, (gpointer)"--transform"); g_ptr_array_add(argv, (gpointer)new_tr);
    g_ptr_array_add(argv, (gpointer)"--adaptive-sync"); g_ptr_array_add(argv, (gpointer)(new_vrr ? "enabled" : "disabled"));
    if (g_strcmp0(new_pos, "auto") != 0) { g_ptr_array_add(argv, (gpointer)"--pos"); g_ptr_array_add(argv, (gpointer)new_pos); }
    g_ptr_array_add(argv, NULL);
    g_spawn_async(NULL, (char **)argv->pdata, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    g_ptr_array_free(argv, TRUE);

    out->active_mode_idx = (int)m_idx; out->scale = new_scale;
    g_free(out->transform); out->transform = g_strdup(new_tr);
    if (new_pos != out->position) { char *cp = g_strdup(new_pos); g_free(out->position); out->position = cp; }
    out->vrr = new_vrr;
    sync_controls_to_selected_output(ctx);

    if (ctx->state && ctx->state->status_label) {
        char *msg = g_strdup_printf("Applied %s (%s) & saved [output:%s] to wayfire.ini", out->name, sel_mode->wf_mode, out->name);
        gtk_label_set_text(GTK_LABEL(ctx->state->status_label), msg);
        g_free(msg);
    }
}

static GtkWidget *make_display_row(const char *title, const char *subtitle, GtkWidget *control) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(row, "settings-card");
    GtkWidget *lb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(lb, TRUE); gtk_widget_set_valign(lb, GTK_ALIGN_CENTER);
    GtkWidget *t = gtk_label_new(title); gtk_widget_set_halign(t, GTK_ALIGN_START); gtk_widget_add_css_class(t, "settings-row-title");
    GtkWidget *s = gtk_label_new(subtitle); gtk_widget_set_halign(s, GTK_ALIGN_START); gtk_widget_add_css_class(s, "settings-row-sub");
    gtk_box_append(GTK_BOX(lb), t); gtk_box_append(GTK_BOX(lb), s);
    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(row), lb); gtk_box_append(GTK_BOX(row), control);
    return row;
}

GtkWidget *build_display_settings_page(SettingsState *state) {
    DisplayPageCtx *ctx = g_new0(DisplayPageCtx, 1);
    ctx->state = state; ctx->outputs = probe_display_outputs(); ctx->selected_idx = 0;

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    g_object_set_data_full(G_OBJECT(scroll), "display-ctx", ctx, free_display_ctx);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(box, "settings-page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), box);

    GtkWidget *banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_add_css_class(banner, "settings-card");
    GtkWidget *icon = gtk_image_new_from_icon_name("video-display-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 36);
gtk_widget_add_css_class(icon, "display-banner-icon");
GtkWidget *bt = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
gtk_widget_set_hexpand(bt, TRUE); gtk_widget_set_valign(bt, GTK_ALIGN_CENTER);
ctx->summary_title = gtk_label_new("No Connected Display Detected");
gtk_widget_set_halign(ctx->summary_title, GTK_ALIGN_START); gtk_widget_add_css_class(ctx->summary_title, "settings-row-title");
ctx->summary_sub = gtk_label_new("Ensure wlr-randr is available in your Wayfire session");
gtk_widget_set_halign(ctx->summary_sub, GTK_ALIGN_START); gtk_widget_add_css_class(ctx->summary_sub, "settings-row-sub");
gtk_box_append(GTK_BOX(bt), ctx->summary_title); gtk_box_append(GTK_BOX(bt), ctx->summary_sub);
gtk_box_append(GTK_BOX(banner), icon); gtk_box_append(GTK_BOX(banner), bt);
gtk_box_append(GTK_BOX(box), banner);
GtkStringList *ml = gtk_string_list_new(NULL);
for (guint i = 0; i < ctx->outputs->len; i++) {
DisplayOutputInfo *o = g_ptr_array_index(ctx->outputs, i);
char *l = g_strdup_printf("%s  (%s)", o->name, o->description);
gtk_string_list_append(ml, l); g_free(l);
}
if (ctx->outputs->len == 0) gtk_string_list_append(ml, "Default Output");
ctx->monitor_dropdown = gtk_drop_down_new(G_LIST_MODEL(ml), NULL); g_object_unref(ml);
gtk_widget_set_size_request(ctx->monitor_dropdown, 270, -1);
g_signal_connect(ctx->monitor_dropdown, "notify::selected", G_CALLBACK(on_monitor_selected), ctx);
gtk_box_append(GTK_BOX(box), make_display_row("Target Monitor", "Select connected display output", ctx->monitor_dropdown));
ctx->mode_dropdown = gtk_drop_down_new(NULL, NULL); gtk_widget_set_size_request(ctx->mode_dropdown, 270, -1);
gtk_box_append(GTK_BOX(box), make_display_row("Resolution & Refresh Rate", "Saved as [output:] mode in wayfire.ini", ctx->mode_dropdown));
ctx->scale_dropdown = gtk_drop_down_new_from_strings(k_scale_labels); gtk_widget_set_size_request(ctx->scale_dropdown, 270, -1);
gtk_box_append(GTK_BOX(box), make_display_row("Display Scale", "HiDPI fractional or integer UI scaling", ctx->scale_dropdown));
ctx->transform_dropdown = gtk_drop_down_new_from_strings(k_transform_labels); gtk_widget_set_size_request(ctx->transform_dropdown, 270, -1);
gtk_box_append(GTK_BOX(box), make_display_row("Orientation & Rotation", "Screen rotation or mirror transform", ctx->transform_dropdown));
ctx->position_dropdown = gtk_drop_down_new(NULL, NULL); gtk_widget_set_size_request(ctx->position_dropdown, 270, -1);
gtk_box_append(GTK_BOX(box), make_display_row("Workspace Position", "Multi-monitor arrangement coordinate", ctx->position_dropdown));
ctx->vrr_switch = gtk_switch_new();
gtk_box_append(GTK_BOX(box), make_display_row("Adaptive Sync (VRR)", "Enable variable refresh rate for smooth motion", ctx->vrr_switch));
GtkWidget *apply_btn = gtk_button_new_with_label("Apply & Save to wayfire.ini");
gtk_widget_add_css_class(apply_btn, "settings-pill-btn");
gtk_widget_add_css_class(apply_btn, "settings-primary-btn");
g_signal_connect(apply_btn, "clicked", G_CALLBACK(on_apply_display_clicked), ctx);
gtk_box_append(GTK_BOX(box), make_display_row("Apply Live & Persist", "Applies via wlr-randr and saves [output:] to ~/.config/wayfire.ini", apply_btn));
if (ctx->outputs->len > 0) sync_controls_to_selected_output(ctx);
else gtk_widget_set_sensitive(apply_btn, FALSE);
return scroll;
}
