// Guided setup and removal. Works when piped from curl, because it talks to the terminal directly.
#include "mac.h"
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static FILE *in;
static volatile sig_atomic_t cancelled;
static void cancel(int s) { (void)s; cancelled = 1; }

static bool prompt(char *line, int size, const char *format, ...) {
    va_list a;
    va_start(a, format);
    vprintf(format, a);
    va_end(a);
    fflush(stdout);
    if (cancelled || !fgets(line, size, in)) { cancelled = 1; puts(""); return false; }
    line[strcspn(line, "\r\n")] = 0;
    return true;
}

static bool yes(const char *question, bool fallback) {
    char line[32];
    while (prompt(line, sizeof line, "%s [%s] ", question, fallback ? "Y/n" : "y/N")) {
        if (!*line) return fallback;
        if (strchr("yY", *line)) return true;
        if (strchr("nN", *line)) return false;
    }
    return false;
}

static int choose(const char *const *options, int n, int fallback) {
    char line[32];
    for (int i = 0; i < n; i++) printf("    %d  %s\n", i + 1, options[i]);
    while (prompt(line, sizeof line, "  Choose 1-%d [%d] ", n, fallback + 1)) {
        if (!*line) return fallback;
        int v = atoi(line);
        if (v >= 1 && v <= n) return v - 1;
    }
    return fallback;
}

/// Sleeps in short steps so Ctrl-C is noticed.
static void rest(double seconds) { for (int i = 0; i < seconds * 10 && !cancelled; i++) usleep(100000); }

static void try_fan(pad *p) {
    fault why;
    while (!cancelled) {
        if (!pad_fan(p, 1500, &why)) { printf("  The pad did not accept a speed: %s\n", why.text); break; }
        printf("  Spinning the fan for a few seconds. Listen...\n");
        int rpm = 0;
        for (int i = 0; i < 6 && !cancelled; i++) { rest(1); if (!pad_speed(p, &rpm, &why)) break; }
        pad_fan(p, 0, &why);
        if (cancelled) return;
        if (rpm > 0 && rpm <= 4000) { printf("  The pad reports %d RPM. It works.\n", rpm); return; }
        printf("  The pad answers, but its fan is not spinning.\n"
               "  Check its power adapter, then press the power button on the pad.\n");
        if (!yes("  Try again?", true)) return;
    }
}

static void show_heat(pad *p) {
    fault why;
    packet frame[2];
    for (int t = 50; t <= 100 && !cancelled; t += 10)
        if (!pad_light(p, frame, light_packets((light){LIGHT_HEAT, 0, 0, 0}, t, frame), &why)) return;
    rest(1);
}

static bool on_path(void) {
    char self[PATH_MAX], dir[PATH_MAX];
    const char *path = getenv("PATH");
    if (!path || !own_path(self)) return true;
    *strrchr(self, '/') = 0;
    snprintf(dir, sizeof dir, ":%s:", self);
    char *all = NULL;
    bool found = asprintf(&all, ":%s:", path) >= 0 && strstr(all, dir);
    free(all);
    return found;
}

static int finish(const settings *s) {
    fault why;
    if (!settings_save(s)) { fprintf(stderr, "Cannot save settings in %s\n", file_path(FILE_DIR)); return 1; }
    if (!service_install(&why)) { fprintf(stderr, "%s\n", why.text); return 1; }
    char self[PATH_MAX] = "coolpad";
    bool short_name = on_path();
    if (!short_name) own_path(self);
    printf("\nDone. coolpad starts whenever the pad is connected and quits when it is not.\n\n"
           "  %s status          what it is doing\n"
           "  %s noise quiet     silent, quiet or strong\n"
           "  %s light heat      heat, rainbow, wave, breathe, off, or a colour like ff8800\n"
           "  %s set 1500        hold one speed; '%s auto' to undo\n"
           "  %s uninstall       remove everything\n", self, self, self, self, self, self);
    if (!short_name) {
        const char *shell = getenv("SHELL");
        *strrchr(self, '/') = 0;
        printf("\nTo type just 'coolpad', run this once and open a new terminal:\n  ");
        if (shell && strstr(shell, "fish")) printf("fish_add_path '%s'\n", self);
        else printf("echo 'export PATH=\"%s:$PATH\"' >> ~/%s\n", self, shell && strstr(shell, "bash") ? ".bash_profile" : ".zprofile");
    }
    return 0;
}

int setup_run(bool ask) {
    fault why;
    settings s;
    bool fresh = access(file_path(FILE_CONFIG), F_OK) != 0;
    if (!files_prepare()) { fprintf(stderr, "Cannot create %s\n", file_path(FILE_DIR)); return 1; }
    if (!settings_load(&s, &why)) { printf("Ignoring the old settings: %s\n", why.text); s = settings_default(); fresh = true; }
    if (fresh) s.light.kind = LIGHT_HEAT;

    if (ask) in = isatty(0) ? stdin : fopen("/dev/tty", "r");
    if (!in) return finish(&s);

    struct sigaction act = {.sa_handler = cancel};  // no SA_RESTART, so Ctrl-C also ends a prompt
    sigaction(SIGINT, &act, NULL);
    sigaction(SIGTERM, &act, NULL);
    sigaction(SIGHUP, &act, NULL);   // the terminal window was closed

    printf("\ncoolpad " VERSION ": quiet, automatic control for the Razer Laptop Cooling Pad\n\n");
    bool had_service = service_installed();
    if (had_service) service_stop();  // only one program may talk to the pad

    int sensors = 0;
    double temp = heat_read(&sensors);
    if (isnan(temp)) {
        printf("This Mac's chip temperature is not readable, so automatic control cannot work here.\n"
               "It needs an Apple silicon Mac.\n");
        return 1;
    }
    printf("1. Heat      %.0f C right now, from %d sensors\n", temp, sensors);

    pad *p = pad_open(&why);
    char firmware[12];
    if (p && pad_firmware(p, firmware, &why)) printf("2. Pad       connected, firmware %s\n", firmware);
    else {
        pad_close(p);
        p = NULL;
        printf("2. Pad       %s. Setup can continue; it will start when you connect the pad.\n", why.text);
    }

    printf("\n3. Fan\n");
    if (p) try_fan(p);
    static const char *const noise[] = {
        "Silent   off unless the Mac is very hot, then barely audible",
        "Quiet    off until the Mac works hard, then a low hum (recommended)",
        "Strong   more air, clearly audible under load",
    };
    static const char *const noise_name[] = {"silent", "quiet", "strong"};
    int level = 1;
    for (int i = 0; i < 3; i++) if (!strcmp(settings_noise_name(&s), noise_name[i])) level = i;
    if (!cancelled) {
        puts("\n  How much noise is fine?");
        s.hold = AUTO;  // choosing a level means automatic control
        bool custom = !strcmp(settings_noise_name(&s), "custom");
        if (!custom || !yes("  You have a custom fan curve. Keep it?", true)) settings_noise(&s, noise_name[choose(noise, 3, level)]);
    }

    static const char *const lights[] = {
        "Heat     a thermometer across the strip, blue to red (recommended)",
        "Rainbow  the usual colour cycle",
        "Off      dark",
        "Leave    whatever the pad does by itself",
    };
    static const light_kind kinds[] = {LIGHT_HEAT, LIGHT_RAINBOW, LIGHT_OFF, LIGHT_PAD};
    if (!cancelled) {
        puts("\n4. Lights");
        if (p) { puts("  The strip is showing the heat thermometer filling up."); show_heat(p); }
        int pick = 0;
        for (int i = 0; i < 4; i++) if (s.light.kind == kinds[i]) pick = i;
        bool keep = s.light.kind == LIGHT_COLOR || s.light.kind == LIGHT_WAVE || s.light.kind == LIGHT_BREATHE;
        if (!cancelled && (!keep || !yes("  Keep your current light setting?", true))) s.light = (light){kinds[choose(lights, 4, pick)], 0, 0, 0};
    }
    if (p) { pad_fan(p, 0, &why); pad_restore_light(p, &why); pad_close(p); }

    if (!cancelled) puts("\n5. Start automatically");
    bool go = !cancelled && yes("  Run in the background whenever the pad is connected?", true);
    if (cancelled || !go) {
        if (cancelled) { puts("Cancelled. Nothing was changed."); if (had_service) service_install(&why); return 130; }
        settings_save(&s);
        unlink(file_path(FILE_PLIST));
        puts("Settings saved. Run 'coolpad setup' again to turn automatic control on.");
        return 0;
    }
    return finish(&s);
}

int uninstall_run(bool ask) {
    in = isatty(0) ? stdin : fopen("/dev/tty", "r");
    if (ask && (!in || !yes("Remove coolpad, its settings and its background service?", false))) { puts("Nothing removed."); return 1; }
    service_stop();  // turns the fan off and gives the lights back
    fault why;
    pad *p = pad_open(&why);  // without a running controller, a speed set by hand would stay
    if (p) { pad_fan(p, 0, &why); pad_restore_light(p, &why); pad_close(p); }
    unlink(file_path(FILE_PLIST));
    unlink(file_path(FILE_CONFIG));
    unlink(file_path(FILE_STATE));
    unlink(file_path(FILE_LOCK));
    rmdir(file_path(FILE_DIR));
    unlink(file_path(FILE_LOG));
    char self[PATH_MAX];
    bool gone = own_path(self) && !strcmp(strrchr(self, '/'), "/coolpad") && !unlink(self);
    puts("Removed.");
    if (!gone) printf("The program itself is still at %s\n", self);
    return 0;
}
