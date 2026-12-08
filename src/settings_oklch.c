#include "settings.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <math.h>
#include <string.h>

typedef struct {
    double L;
    double a;
    double b;
} OkLab;

static inline double srgb_to_linear(double c)
{
    return (c <= 0.04045) ? (c / 12.92) : pow((c + 0.055) / 1.055, 2.4);
}

static inline double linear_to_srgb(double c)
{
    c = CLAMP(c, 0.0, 1.0);
    return (c <= 0.0031308) ? (12.92 * c) : (1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

static OkLab linear_srgb_to_oklab(double r, double g, double b)
{
    double l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
    double m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
    double s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;

    double l_ = cbrt(fmax(0.0, l));
    double m_ = cbrt(fmax(0.0, m));
    double s_ = cbrt(fmax(0.0, s));

    OkLab out;
    out.L = 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_;
    out.a = 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_;
    out.b = 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_;
    return out;
}

static void oklab_to_linear_srgb(OkLab c, double *r, double *g, double *b)
{
    double l_ = c.L + 0.3963377774 * c.a + 0.2158037573 * c.b;
    double m_ = c.L - 0.1055613458 * c.a - 0.0638541728 * c.b;
    double s_ = c.L - 0.0894841775 * c.a - 1.2914855480 * c.b;

    double l = l_ * l_ * l_;
    double m = m_ * m_ * m_;
    double s = s_ * s_ * s_;

    *r = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    *g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    *b = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
}

static gboolean in_srgb_gamut(double r, double g, double b)
{
    const double eps = -1e-4;
    const double hi = 1.0 + 1e-4;
    return (r >= eps && r <= hi && g >= eps && g <= hi && b >= eps && b <= hi);
}

static char *oklch_to_hex(double L, double C, double h_rad)
{
    L = CLAMP(L, 0.12, 0.94);
    C = fmax(0.0, C);

    double cos_h = cos(h_rad);
    double sin_h = sin(h_rad);

    double r = 0.0, g = 0.0, b = 0.0;
    OkLab probe = {L, C * cos_h, C * sin_h};
    oklab_to_linear_srgb(probe, &r, &g, &b);

    if (!in_srgb_gamut(r, g, b)) {
        double lo = 0.0, hi = C;
        for (int iter = 0; iter < 16; iter++) {
            double mid = 0.5 * (lo + hi);
            OkLab test = {L, mid * cos_h, mid * sin_h};
            oklab_to_linear_srgb(test, &r, &g, &b);
            if (in_srgb_gamut(r, g, b))
                lo = mid;
            else
                hi = mid;
        }
        OkLab safe = {L, lo * cos_h, lo * sin_h};
        oklab_to_linear_srgb(safe, &r, &g, &b);
    }

    int ri = (int)llround(linear_to_srgb(r) * 255.0);
    int gi = (int)llround(linear_to_srgb(g) * 255.0);
    int bi = (int)llround(linear_to_srgb(b) * 255.0);
    return g_strdup_printf("#%02X%02X%02X", CLAMP(ri, 0, 255), CLAMP(gi, 0, 255), CLAMP(bi, 0, 255));
}

gboolean oklch_extract_wallpaper_gradient(const char *image_path,
                                          gboolean is_light_mode,
                                          char **out_start_hex,
                                          char **out_mid_hex,
                                          char **out_end_hex)
{
    if (!image_path || !g_file_test(image_path, G_FILE_TEST_IS_REGULAR))
        return FALSE;

    GError *err = NULL;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(image_path, 96, 96, TRUE, &err);
    if (!pb) {
        g_clear_error(&err);
        return FALSE;
    }

    int w = gdk_pixbuf_get_width(pb);
    int h = gdk_pixbuf_get_height(pb);
    int rowstride = gdk_pixbuf_get_rowstride(pb);
    int n_channels = gdk_pixbuf_get_n_channels(pb);
    const guchar *pixels = gdk_pixbuf_get_pixels(pb);

    enum { HUE_BINS = 36 };
    double bin_weight[HUE_BINS] = {0};
    double bin_C_sum[HUE_BINS] = {0};
    double bin_cos_sum[HUE_BINS] = {0};
    double bin_sin_sum[HUE_BINS] = {0};
    double total_chromatic_weight = 0.0;

    for (int y = 0; y < h; y++) {
        const guchar *row = pixels + y * rowstride;
        for (int x = 0; x < w; x++) {
            const guchar *p = row + x * n_channels;
            if (n_channels >= 4 && p[3] < 128)
                continue;

            double lr = srgb_to_linear(p[0] / 255.0);
            double lg = srgb_to_linear(p[1] / 255.0);
            double lb = srgb_to_linear(p[2] / 255.0);

            OkLab lab = linear_srgb_to_oklab(lr, lg, lb);
            double C = hypot(lab.a, lab.b);
            if (C < 0.032 || lab.L < 0.14 || lab.L > 0.93)
                continue;

            double hue = atan2(lab.b, lab.a);
            if (hue < 0.0)
                hue += 2.0 * G_PI;

            int bin = (int)floor((hue / (2.0 * G_PI)) * HUE_BINS) % HUE_BINS;
            double l_bell = 1.0 - fabs(lab.L - 0.58) * 0.9;
            double wt = pow(C, 1.5) * fmax(0.25, l_bell);

            bin_weight[bin] += wt;
            bin_C_sum[bin] += C * wt;
            bin_cos_sum[bin] += cos(hue) * wt;
            bin_sin_sum[bin] += sin(hue) * wt;
            total_chromatic_weight += wt;
        }
    }

    g_object_unref(pb);

    double dom_h = 0.65;
    double dom_C = 0.14;

    if (total_chromatic_weight > 1e-4) {
        int best_bin = 0;
        double best_score = -1.0;

        for (int i = 0; i < HUE_BINS; i++) {
            int prev = (i + HUE_BINS - 1) % HUE_BINS;
            int next = (i + 1) % HUE_BINS;
            double score = bin_weight[i] + 0.45 * (bin_weight[prev] + bin_weight[next]);
            if (score > best_score) {
                best_score = score;
                best_bin = i;
            }
        }

        int prev = (best_bin + HUE_BINS - 1) % HUE_BINS;
        int next = (best_bin + 1) % HUE_BINS;
        double w_sum = bin_weight[prev] + bin_weight[best_bin] + bin_weight[next];

        if (w_sum > 1e-6) {
            double cx = bin_cos_sum[prev] + bin_cos_sum[best_bin] + bin_cos_sum[next];
            double sy = bin_sin_sum[prev] + bin_sin_sum[best_bin] + bin_sin_sum[next];
            dom_h = atan2(sy, cx);
            if (dom_h < 0.0)
                dom_h += 2.0 * G_PI;
            double avg_c = (bin_C_sum[prev] + bin_C_sum[best_bin] + bin_C_sum[next]) / w_sum;
            dom_C = CLAMP(avg_c * 1.15, 0.11, 0.22);
        }
    } else {
        dom_h = 4.35;
        dom_C = 0.055;
    }

    const double hue_shift = 12.0 * (G_PI / 180.0);
    double L_start = is_light_mode ? 0.68 : 0.78;
    double L_mid   = is_light_mode ? 0.56 : 0.65;
    double L_end   = is_light_mode ? 0.44 : 0.50;

    if (out_start_hex)
        *out_start_hex = oklch_to_hex(L_start, dom_C * 0.90, dom_h - hue_shift);
    if (out_mid_hex)
        *out_mid_hex = oklch_to_hex(L_mid, dom_C, dom_h);
    if (out_end_hex)
        *out_end_hex = oklch_to_hex(L_end, dom_C * 0.95, dom_h + hue_shift);

    return TRUE;
}
