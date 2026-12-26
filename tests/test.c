#include "../src/core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(ok, ...) do { if (!(ok)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static const char *hex(const uint8_t *b, int n) {
    static char s[200];
    for (int i = 0; i < n; i++) snprintf(s + i * 2, 3, "%02x", b[i]);
    return s;
}
static uint8_t xor_of(const uint8_t *b) { uint8_t x = 0; for (int i = 2; i < 88; i++) x ^= b[i]; return x; }

static void packets(void) {
    // Bytes acknowledged by a real pad on firmware 1.10.
    const struct { int rpm; const char *head; int sum; } fan[] = {
        {800, "0002000000030d0101051000", 0x1b}, {1500, "0002000000030d0101051e00", 0x15},
        {2700, "0002000000030d0101053600", 0x3d}, {3200, "0002000000030d0101054000", 0x4b}, {0, "0002000000030d1000060000", 0x18},
    };
    for (int i = 0; i < 5; i++) {
        packet p = packet_fan(fan[i].rpm);
        CHECK(!strcmp(hex(p.b, 12), fan[i].head) && p.b[88] == fan[i].sum && p.b[89] == 0, "fan %d: %s", fan[i].rpm, hex(p.b, 12));
    }
    CHECK(packet_query_speed().b[88] == 0x8b && packet_query_firmware().b[88] == 0x83, "query checksums");
    CHECK(packet_fan(1).b[10] == 16 && packet_fan(99999).b[10] == 64, "speeds are always legal");
    CHECK(rpm_legal(1524) == 1500 && rpm_legal(1526) == 1550 && rpm_legal(NAN) == 800 && rpm_legal(1e19) == 3200, "rounding");

    packet p = packet_fan(1500);
    uint8_t r[PACKET];
    memcpy(r, p.b, PACKET);
    CHECK(packet_check(&p, r) == REPLY_BUSY, "no answer yet");
    r[0] = 2;
    CHECK(packet_check(&p, r) == REPLY_OK, "good reply");
    packet q = packet_query_speed();
    CHECK(packet_check(&q, r) == REPLY_BAD, "reply to another command");
    r[10] ^= 1;
    CHECK(packet_check(&p, r) == REPLY_BAD, "corrupt reply");
    r[10] ^= 1; r[0] = 3;
    CHECK(packet_check(&p, r) == REPLY_BAD, "rejected");
}

static light L(const char *t) { light l; if (!light_parse(t, &l)) { CHECK(false, "cannot parse %s", t); exit(1); } return l; }

static void lights(void) {
    packet p[2];
    CHECK(light_packets(L("#FF0000"), NAN, p) == 1 && !strcmp(hex(p[0].b + 5, 15), "090f02000001000001ff0000000000"), "red %s", hex(p[0].b + 5, 15));
    CHECK(light_packets(L("rainbow"), NAN, p) == 1 && !strcmp(hex(p[0].b + 5, 15), "060f02000003000000000000000000"), "rainbow");
    CHECK(light_packets(L("off"), NAN, p) == 1 && !strcmp(hex(p[0].b + 5, 15), "060f02000000000000000000000000"), "off");
    const char *all[] = {"off", "heat", "rainbow", "wave", "breathe", "12ab9f"};
    for (int i = 0; i < 6; i++) {
        char name[16];
        light_name(L(all[i]), name);
        CHECK(!strcmp(name, all[i]), "%s keeps its name", all[i]);
        for (int t = -20; t < 140; t++) {
            int n = light_packets(L(all[i]), t, p);
            for (int k = 0; k < n; k++)
                CHECK(p[k].b[8] == 0 && p[k].b[6] == 0x0f && (p[k].b[7] == 2 || p[k].b[7] == 3) && p[k].b[88] == xor_of(p[k].b),
                      "%s at %d never writes the pad's saved lighting", all[i], t);
        }
    }
    light l;
    const char *bad[] = {"", "red", "fff", "#ggg000", "ff00001", "heat "};
    for (int i = 0; i < 6; i++) CHECK(!light_parse(bad[i], &l), "rejects '%s'", bad[i]);
    CHECK(light_packets(L("pad"), 80, p) == 0 && light_packets(L("heat"), NAN, p) == 0, "nothing to send");

    // The heat gauge: colours fixed along the strip, brightness shows how much.
    int before = -1;
    for (int t = 40; t <= 110; t++) {
        light_packets(L("heat"), t, p);
        CHECK(p[0].b[5] == 59 && p[1].b[10] == 8, "frame then show");
        int bright = 0, total = 0;
        for (int i = 0; i < LEDS; i++) {
            const uint8_t *c = p[0].b + 13 + i * 3;
            int top = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
            CHECK(top >= 10, "LED %d stays visible at %d C", i, t);
            bright += top > 200;
            total += top;
        }
        CHECK(total >= before, "more heat, more light at %d C", t);
        before = total;
        if (t == 40) CHECK(bright == 1, "cool shows one LED, got %d", bright);
        if (t == 75) CHECK(bright >= 9 && bright <= 10, "half way at 75 C, got %d", bright);
        if (t == 110) CHECK(bright == 18, "hot fills the strip, got %d", bright);
    }
    const uint8_t *c = p[0].b + 13;
    CHECK(c[0] == 0 && c[2] == 255 && c[51] == 255 && c[52] == 0 && c[53] == 0, "blue end and red end");
    packet a[2], b[2];
    light_packets(L("heat"), 80.2, a); light_packets(L("heat"), 80.7, b);
    CHECK(!memcmp(a, b, sizeof a), "a small wobble sends nothing new");

    uint8_t saved[PACKET] = {[9] = 5, [10] = 1, [13] = 1, [14] = 9, [15] = 8, [16] = 7};
    CHECK(!strcmp(hex(packet_restore_light(saved).b + 5, 15), "0c0f02000001000001090807000000"), "restores saved colour");
    saved[10] = 8;
    CHECK(packet_restore_light(saved).b[10] == 3, "custom frame falls back to rainbow");
}

static bool parses(const char *t, settings *s) { char e[80]; return settings_parse(t, s, e, sizeof e); }

static void config(void) {
    settings d = settings_default(), s;
    char text[1024];
    const char *names[] = {"silent", "quiet", "strong"};
    for (int i = 0; i < 3; i++) {
        CHECK(settings_noise(&d, names[i]) && !strcmp(settings_noise_name(&d), names[i]), "noise level %s", names[i]);
        CHECK(settings_format(&d, text, sizeof text) < sizeof text && parses(text, &s) && !strcmp(settings_noise_name(&s), names[i]), "%s survives saving", names[i]);
        for (double t = 20, last = 0; t < 120; t += 0.5) { int v = settings_speed(&d, t); CHECK(v >= last && v >= 800 && v <= 3200, "curve"); last = v; }
    }
    d = settings_default();
    d.hold = 1850; d.light = L("ff8800");
    settings_format(&d, text, sizeof text);
    CHECK(parses(text, &s) && s.hold == 1850 && s.light.kind == LIGHT_COLOR && s.light.g == 0x88, "fan and light survive saving");
    CHECK(parses("", &s) && s.hold == AUTO && !strcmp(settings_noise_name(&s), "quiet"), "empty file means defaults");
    CHECK(parses("  start   90   5  # note\r\n\n\tfan off", &s) && s.start_at == 90 && s.start_for == 5 && s.hold == 0, "spaces, comments");
    CHECK(parses("curve 70:900  80:1200", &s) && s.points == 2 && s.curve_rpm[1] == 1200, "curve");
    // The longest numbers a curve can hold must still fit when saved.
    CHECK(parses("curve 1.00001e-05:3200 1.00002e-05:3200 1.00003e-05:3200 1.00004e-05:3200 1.00005e-05:3200 1.00006e-05:3200 "
                 "1.00007e-05:3200 1.00008e-05:3200 1.00009e-05:3200 1.00011e-05:3200 1.00012e-05:3200 1.00013e-05:3200", &s) && s.points == 12, "long curve");
    CHECK(settings_format(&s, text, sizeof text) < sizeof text && parses(text, &d) && d.points == 12, "long curve survives saving");
    const char *bad[] = {"fan", "fan 99", "fan 5000", "light", "light red", "start 90", "start x 5", "start nan 5", "start 60 5", "curve",
        "curve 70", "curve 70:", "curve 70:900 60:1000", "curve 70:900 80:850", "curve 70:1e19", "emergency 9999", "nonsense 1", "fan auto\nstop 99 1",
        "curve 1:800 2:800 3:800 4:800 5:800 6:800 7:800 8:800 9:800 10:800 11:800 12:800 13:800"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!parses(bad[i], &s), "rejects '%s'", bad[i]);
}

static int run(governor *g, double temp, int seconds, const settings *s) {
    for (int t = 0; t < seconds; t += 3) {
        int was = g->rpm, now = governor_step(g, temp, temp, 3, false, s);
        CHECK(!was || !now || abs(now - was) <= 150, "gentle: %d to %d", was, now);
    }
    return g->rpm;
}

static bool starts(double idle, double burst, int seconds) {
    settings s = settings_default();
    smoother m = {0};
    governor g = {0};
    for (int t = 0; t < 240; t += 3) {
        double raw = t >= 60 && t < 60 + seconds ? burst : idle;
        if (governor_step(&g, smoother_add(&m, raw, 3), raw, 3, false, &s)) return true;
    }
    return false;
}

static void fan(void) {
    settings s = settings_default();
    governor g = {0};
    CHECK(run(&g, 80, 3600, &s) == 0, "warm stays silent");
    CHECK(run(&g, 95, 12, &s) == 0 && run(&g, 80, 3, &s) == 0 && run(&g, 95, 12, &s) == 0, "bursts do not add up");
    CHECK(run(&g, 95, 3, &s) == 800, "starts at the slowest speed, got %d", g.rpm);
    int hot = run(&g, 95, 120, &s);
    CHECK(abs(hot - settings_speed(&s, 95)) < 150, "reaches the curve: %d", hot);
    for (int i = 0; i < 100; i++) CHECK(governor_step(&g, 95 + (i % 2 ? 0.4 : -0.4), 95, 3, false, &s) == hot, "no hunting");
    CHECK(run(&g, 78, 300, &s) == 800, "eases down but stays on at the stop temperature");
    CHECK(run(&g, 70, 57, &s) == 800 && run(&g, 70, 3, &s) == 0, "stops after a cool minute");
    CHECK(governor_step(&g, 40, 40, 3, true, &s) == s.emergency, "emergency is immediate");
    governor full = {0};
    CHECK(run(&full, 110, 600, &s) <= 1600, "quiet cap holds");
    for (int sec = 3; sec <= 9; sec += 3) CHECK(!starts(60, 100, sec), "%d s burst stays silent", sec);
    CHECK(starts(60, 100, 60), "sustained load starts the fan");

    smoother up = {0}, down = {0};
    smoother_add(&up, 50, 3); smoother_add(&down, 80, 3);
    CHECK(smoother_add(&up, 80, 3) - 50 > 80 - smoother_add(&down, 50, 3), "follows heat faster than cooling");

    int k = 0;
    CHECK(!pad_looks_off(&k, 1500, 0, 5) && !pad_looks_off(&k, 1500, 0, 20) && pad_looks_off(&k, 1500, 0, 30), "two bad readings");
    CHECK(!pad_looks_off(&k, 1500, 1500, 40) && !pad_looks_off(&k, 0, 0, 99), "running, or off on purpose");
    double v[] = {10, 80, 30, 70, 50, 60, 40, 20}, one[] = {42};
    CHECK(hottest_quarter(v, 8) == 75 && hottest_quarter(one, 1) == 42 && isnan(hottest_quarter(v, 0)), "hottest quarter");
}

int main(void) {
    packets(); lights(); config(); fan();
    puts(failures ? "tests failed" : "all tests passed");
    return failures != 0;
}
