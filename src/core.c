#include "core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- Packets

static uint8_t checksum(const uint8_t *b) {
    uint8_t x = 0;
    for (int i = 2; i < 88; i++) x ^= b[i];
    return x;
}

packet packet_make(uint8_t tid, uint8_t cls, uint8_t cmd, uint8_t size, const uint8_t *args, size_t n) {
    packet p = {{0}};
    p.b[1] = tid;
    p.b[5] = size;
    p.b[6] = cls;
    p.b[7] = cmd;
    if (n > 80) n = 80;
    if (n) memcpy(p.b + 8, args, n);
    p.b[88] = checksum(p.b);
    return p;
}

int rpm_legal(double rpm) {
    if (!(rpm > RPM_MIN)) return RPM_MIN;   // also catches NAN. Below 800 the pad has been seen to stall and restart.
    if (rpm >= RPM_MAX) return RPM_MAX;
    return (int)lround(rpm / RPM_STEP) * RPM_STEP;
}

packet packet_fan(int rpm) {
    if (rpm <= 0) return packet_make(0x02, 0x0d, 0x10, 3, (uint8_t[]){0, 6, 0}, 3);
    return packet_make(0x02, 0x0d, 0x01, 3, (uint8_t[]){1, 5, (uint8_t)(rpm_legal(rpm) / RPM_STEP), 0}, 4);
}

packet packet_query_speed(void) { return packet_make(0x02, 0x0d, 0x81, 3, (uint8_t[]){1, 5, 0}, 3); }
packet packet_query_firmware(void) { return packet_make(0x1f, 0x00, 0x81, 2, NULL, 0); }
packet packet_query_light(void) { return packet_make(0x1f, 0x0f, 0x82, 12, (uint8_t[]){1, 0}, 2); }

reply_kind packet_check(const packet *sent, const uint8_t r[PACKET]) {
    if (r[0] == 0 || r[0] == 1) return REPLY_BUSY;
    if (r[0] != 2 || r[1] != sent->b[1] || r[6] != sent->b[6] || r[7] != sent->b[7] || r[88] != checksum(r)) return REPLY_BAD;
    return REPLY_OK;
}

// ---- Lights

// The first argument picks the pad's temporary slot (0). Slot 1 is its permanent storage and is never written.
static packet effect(uint8_t size, const uint8_t *a, size_t n) {
    uint8_t args[16] = {0, 0};
    memcpy(args + 2, a, n);
    return packet_make(0x1f, 0x0f, 0x02, size, args, n + 2);
}

packet packet_restore_light(const uint8_t reply[PACKET]) {
    if (reply[10] == 8) return effect(6, (uint8_t[]){3}, 1);  // a custom frame cannot be read back: rainbow
    return effect(12, reply + 10, 10);                         // effect, flags, rate, count, two colours
}

static const struct { const char *name; light_kind kind; } light_names[] = {
    {"pad", LIGHT_PAD}, {"off", LIGHT_OFF}, {"heat", LIGHT_HEAT}, {"rainbow", LIGHT_RAINBOW},
    {"wave", LIGHT_WAVE}, {"breathe", LIGHT_BREATHE},
};

bool light_parse(const char *t, light *out) {
    for (size_t i = 0; i < sizeof light_names / sizeof *light_names; i++)
        if (!strcasecmp(t, light_names[i].name)) { *out = (light){light_names[i].kind, 0, 0, 0}; return true; }
    if (*t == '#') t++;
    if (strlen(t) != 6 || strspn(t, "0123456789abcdefABCDEF") != 6) return false;
    unsigned v = (unsigned)strtoul(t, NULL, 16);
    *out = (light){LIGHT_COLOR, (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    return true;
}

void light_name(light l, char out[16]) {
    if (l.kind == LIGHT_COLOR) { snprintf(out, 16, "%02x%02x%02x", l.r, l.g, l.b); return; }
    for (size_t i = 0; i < sizeof light_names / sizeof *light_names; i++)
        if (light_names[i].kind == l.kind) snprintf(out, 16, "%s", light_names[i].name);
}

bool light_animated(light l) { return l.kind == LIGHT_RAINBOW || l.kind == LIGHT_WAVE || l.kind == LIGHT_BREATHE; }

static double unit(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

/// A thermometer over the whole strip. Every LED keeps its place on a blue, cyan, green, yellow, red scale.
/// The part up to the current heat is bright, the rest glows faintly.
static packet heat_frame(double temp) {
    const double cool = 50, hot = 100, glow = 0.05;
    double level = unit((round(temp / 2) * 2 - cool) / (hot - cool));  // 2-degree steps: small wobbles send nothing
    double lit = 1 + level * (LEDS - 1);
    uint8_t a[5 + LEDS * 3] = {0, 0, 0, 0, LEDS - 1};
    for (int i = 0; i < LEDS; i++) {
        double h = 4 - 4.0 * i / (LEDS - 1), bright = glow + (1 - glow) * unit(lit - i);  // h: 4 blue, 2 green, 0 red
        double rgb[3] = {2 - h, h < 2 ? h : 4 - h, h - 2};
        for (int c = 0; c < 3; c++) a[5 + i * 3 + c] = (uint8_t)lround(unit(rgb[c]) * bright * 255);
    }
    return packet_make(0x1f, 0x0f, 0x03, sizeof a, a, sizeof a);
}

int light_packets(light l, double temp, packet out[2]) {
    switch (l.kind) {
    case LIGHT_PAD: return 0;
    case LIGHT_OFF: out[0] = effect(6, (uint8_t[]){0}, 1); return 1;
    case LIGHT_BREATHE: out[0] = effect(6, (uint8_t[]){2}, 1); return 1;
    case LIGHT_RAINBOW: out[0] = effect(6, (uint8_t[]){3}, 1); return 1;
    case LIGHT_WAVE: out[0] = effect(6, (uint8_t[]){4, 2, 0x28}, 3); return 1;
    case LIGHT_COLOR: out[0] = effect(9, (uint8_t[]){1, 0, 0, 1, l.r, l.g, l.b}, 7); return 1;
    case LIGHT_HEAT:
        if (isnan(temp)) return 0;
        out[0] = heat_frame(temp);
        out[1] = effect(12, (uint8_t[]){8}, 1);  // show the frame
        return 2;
    }
    return 0;
}

// ---- Settings

static const struct {
    const char *name;
    double start_at, start_for, stop_below, stop_for;
    int points;
    double temp[4];
    int rpm[4], emergency;
} levels[] = {
    {"silent", 95, 30, 86, 45, 2, {86, 100}, {800, 1000}, 1600},
    {"quiet", 85, 15, 78, 60, 4, {78, 88, 95, 100}, {800, 1000, 1400, 1600}, 2400},
    {"strong", 80, 10, 72, 60, 4, {72, 80, 90, 97}, {800, 1200, 2200, 3200}, 3200},
};
enum { LEVELS = sizeof levels / sizeof *levels };

bool settings_noise(settings *s, const char *name) {
    for (int k = 0; k < LEVELS; k++) {
        if (strcasecmp(name, levels[k].name)) continue;
        s->start_at = levels[k].start_at;
        s->start_for = levels[k].start_for;
        s->stop_below = levels[k].stop_below;
        s->stop_for = levels[k].stop_for;
        s->emergency = levels[k].emergency;
        s->points = levels[k].points;
        for (int i = 0; i < s->points; i++) { s->curve_temp[i] = levels[k].temp[i]; s->curve_rpm[i] = levels[k].rpm[i]; }
        return true;
    }
    return false;
}

settings settings_default(void) {
    settings s = {.hold = AUTO, .light = {LIGHT_PAD, 0, 0, 0}};
    settings_noise(&s, "quiet");
    return s;
}

const char *settings_noise_name(const settings *s) {
    for (int k = 0; k < LEVELS; k++) {
        bool same = s->start_at == levels[k].start_at && s->start_for == levels[k].start_for &&
                    s->stop_below == levels[k].stop_below && s->stop_for == levels[k].stop_for &&
                    s->emergency == levels[k].emergency && s->points == levels[k].points;
        for (int i = 0; same && i < s->points; i++)
            same = s->curve_temp[i] == levels[k].temp[i] && s->curve_rpm[i] == levels[k].rpm[i];
        if (same) return levels[k].name;
    }
    return "custom";
}

static bool number(const char *t, double low, double high, double *out) {
    if (!t) return false;
    char *end;
    double v = strtod(t, &end);
    if (end == t || *end || !(v >= low && v <= high)) return false;
    *out = v;
    return true;
}

static bool parse_line(char *key, char **rest, settings *s) {
    char *a = strsep(rest, " \t"), *b = NULL;
    double x, y;
    if (!strcmp(key, "fan")) {
        if (a && !strcasecmp(a, "auto")) { s->hold = AUTO; return true; }
        if (a && !strcasecmp(a, "off")) { s->hold = 0; return true; }
        if (!number(a, RPM_MIN, RPM_MAX, &x)) return false;
        s->hold = rpm_legal(x);
        return true;
    }
    if (!strcmp(key, "light")) return a && light_parse(a, &s->light);
    if (!strcmp(key, "emergency")) {
        if (!number(a, RPM_MIN, RPM_MAX, &x)) return false;
        s->emergency = rpm_legal(x);
        return true;
    }
    if (!strcmp(key, "start") || !strcmp(key, "stop")) {
        while (*rest && (b = strsep(rest, " \t")) && !*b) {}
        if (!number(a, 20, 120, &x) || !number(b, 0, 3600, &y)) return false;
        if (key[2] == 'a') { s->start_at = x; s->start_for = y; } else { s->stop_below = x; s->stop_for = y; }
        return true;
    }
    if (!strcmp(key, "curve")) {
        int n = 0;
        for (; a; a = *rest ? strsep(rest, " \t") : NULL) {
            if (!*a) continue;
            char *speed = a;
            strsep(&speed, ":");
            if (n == CURVE_MAX || !number(a, 0, 150, &x) || !number(speed, RPM_MIN, RPM_MAX, &y)) return false;
            if (n && (x <= s->curve_temp[n - 1] || y < s->curve_rpm[n - 1])) return false;
            s->curve_temp[n] = x;
            s->curve_rpm[n++] = rpm_legal(y);
        }
        s->points = n;
        return n > 0;
    }
    return false;
}

bool settings_parse(const char *text, settings *out, char *error, size_t size) {
    settings s = settings_default();
    char *copy = strdup(text), *cursor = copy, *line;
    bool ok = copy != NULL;
    for (int row = 1; ok && (line = strsep(&cursor, "\n")); row++) {
        line[strcspn(line, "#\r")] = 0;
        size_t len = strlen(line);
        while (len && (line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
        line += strspn(line, " \t");
        if (!*line) continue;
        char *rest = line, *key = strsep(&rest, " \t");
        if (rest) rest += strspn(rest, " \t");
        if (!parse_line(key, &rest, &s)) { snprintf(error, size, "line %d (%.20s) is not valid", row, key); ok = false; }
    }
    if (ok && s.stop_below >= s.start_at) { snprintf(error, size, "stop must be a lower temperature than start"); ok = false; }
    free(copy);
    if (ok) *out = s;
    return ok;
}

size_t settings_format(const settings *s, char *out, size_t size) {
    char name[16], fan[16], curve[CURVE_MAX * 24] = "";
    light_name(s->light, name);
    if (s->hold == AUTO) snprintf(fan, sizeof fan, "auto");
    else if (s->hold == 0) snprintf(fan, sizeof fan, "off");
    else snprintf(fan, sizeof fan, "%d", s->hold);
    for (int i = 0, n = 0; i < s->points; i++)
        n += snprintf(curve + n, sizeof curve - (size_t)n, " %g:%d", s->curve_temp[i], s->curve_rpm[i]);
    int n = snprintf(out, size,
        "# coolpad settings. Edits apply within seconds. The coolpad command rewrites this file.\n"
        "fan %s\n"
        "light %s\n\n"
        "# start: temperature in C, seconds it must last. stop: the same for turning off.\n"
        "start %g %g\n"
        "stop %g %g\n"
        "# curve: temperature:rpm, %d-%d. emergency: rpm while macOS reports serious overheating.\n"
        "curve%s\n"
        "emergency %d\n",
        fan, name, s->start_at, s->start_for, s->stop_below, s->stop_for, RPM_MIN, RPM_MAX, curve, s->emergency);
    return n < 0 ? 0 : (size_t)n;
}

int settings_speed(const settings *s, double t) {
    int n = s->points;
    if (t <= s->curve_temp[0]) return s->curve_rpm[0];
    for (int i = 1; i < n; i++) {
        double t0 = s->curve_temp[i - 1], t1 = s->curve_temp[i];
        if (t <= t1) return rpm_legal(s->curve_rpm[i - 1] + (s->curve_rpm[i] - s->curve_rpm[i - 1]) * (t - t0) / (t1 - t0));
    }
    return s->curve_rpm[n - 1];
}

// ---- Fan decisions

double smoother_add(smoother *m, double x, double dt) {
    if (!m->ready) { m->ready = true; return m->value = x; }
    double tau = x > m->value ? 6 : 30;  // follow heat quickly, cooling slowly
    return m->value += (x - m->value) * (1 - exp(-dt / tau));
}

int governor_step(governor *g, double smooth, double raw, double dt, bool emergency, const settings *s) {
    const double rise = 50, fall = 25;  // RPM per second: slow changes are harder to notice than the speed itself
    const int deadband = 150;
    if (emergency) {
        g->hot = g->cool = 0;
        if (g->rpm < s->emergency) g->rpm = s->emergency;
        return g->rpm;
    }
    if (g->rpm == 0) {
        // Smoothed heat lingers after a burst, so a start also needs the latest reading to still be warm.
        g->hot = smooth >= s->start_at && raw >= s->stop_below ? g->hot + dt : 0;
        if (g->hot >= s->start_for) *g = (governor){.rpm = s->curve_rpm[0]};
        return g->rpm;
    }
    g->cool = smooth < s->stop_below ? g->cool + dt : 0;
    if (g->cool >= s->stop_for) { *g = (governor){0}; return 0; }

    int target = settings_speed(s, smooth), gap = target - g->rpm;
    if (gap == 0 || (abs(gap) < deadband && target != s->curve_rpm[0])) return g->rpm;
    double most = fmax(RPM_STEP, (gap > 0 ? rise : fall) * dt);
    return g->rpm = rpm_legal(g->rpm + fmax(-most, fmin(most, gap)));
}

bool pad_looks_off(int *strikes, int commanded, int reported, double running_for) {
    if (commanded <= 0 || running_for < 12) { *strikes = 0; return false; }
    // Switched off at its button, the pad reports 0 or far more than it can do.
    *strikes = reported == 0 || reported > 4000 ? *strikes + 1 : 0;
    return *strikes >= 2;
}

static int descending(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x < y) - (x > y);
}

double hottest_quarter(double *v, int n) {
    if (n <= 0) return NAN;
    qsort(v, (size_t)n, sizeof *v, descending);
    int top = n / 4 > 0 ? n / 4 : 1;
    double sum = 0;
    for (int i = 0; i < top; i++) sum += v[i];
    return sum / top;
}
