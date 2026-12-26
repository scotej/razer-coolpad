#include "mac.h"
#include <math.h>
#include <notify.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
    "coolpad " VERSION ": quiet, automatic control for the Razer Laptop Cooling Pad on Mac\n\n"
    "  coolpad setup          guided setup; run it again to change your choices\n"
    "  coolpad status         temperature, fan, lights and any problem\n\n"
    "  coolpad auto           let the temperature decide (default)\n"
    "  coolpad noise LEVEL    silent, quiet or strong\n"
    "  coolpad set RPM        hold one speed, 800-3200\n"
    "  coolpad off            hold the fan off\n\n"
    "  coolpad light heat     thermometer across the strip, blue to red\n"
    "  coolpad light MODE     rainbow, wave, breathe, off, or a colour like ff8800\n"
    "  coolpad light pad      leave the lights to the pad\n\n"
    "  coolpad uninstall      remove everything\n";

static int fail(const char *text) { fprintf(stderr, "%s\n", text); return 1; }

/// Saves the settings. A running controller picks them up; without one the pad is set directly.
static int apply(const settings *s) {
    fault why;
    if (!settings_save(s)) return fail("cannot save the settings");
    int lock = lock_take();
    if (lock < 0) { notify_post(CHANGED); return 0; }
    pad *p = pad_open(&why);
    if (!p) { puts("Saved. It applies when the pad is connected."); return 0; }
    packet list[2];
    int n = light_packets(s->light, heat_read(NULL), list);
    bool ok = pad_fan(p, s->hold == AUTO ? 0 : s->hold, &why) &&
              (s->light.kind == LIGHT_PAD ? pad_restore_light(p, &why) : pad_light(p, list, n, &why));
    pad_close(p);
    if (!ok) return fail(why.text);
    if (s->hold == AUTO || s->light.kind == LIGHT_HEAT) puts("Automatic control is not running. Start it with: coolpad setup");
    return 0;
}

static int status(const settings *s) {
    char name[16], text[400];
    light_name(s->light, name);
    int lock = lock_take();
    double temp = heat_read(NULL);
    if (isnan(temp)) puts("chip     unknown"); else printf("chip     %.0f C\n", temp);
    if (lock >= 0) {
        close(lock);
        bool here = pad_present();
        printf("pad      %s\n", here ? "connected" : "not connected");
        puts(service_installed() ? here ? "control  not running; restart it with: coolpad setup" : "control  not running; starts when the pad is connected"
                                 : "control  not set up; run: coolpad setup");
        return 0;
    }
    int want = 0, reported = -1;
    char *problems = NULL;
    if (file_read(file_path(FILE_STATE), text, sizeof text) && sscanf(text, "%d %d", &want, &reported) == 2) problems = strchr(text, '\n');
    printf("fan      ");
    if (want) printf("%d RPM", want); else printf("off");
    if (reported >= 0 && want) printf(" (pad reports %d)", reported);
    printf(", %s\n", s->hold == AUTO ? "automatic" : "held by you; undo with: coolpad auto");
    printf("noise    %s\nlights   %s\n", settings_noise_name(s), name);
    for (char *line; problems && (line = strsep(&problems, "\n"));) if (*line) printf("problem  %s\n", line);
    return 0;
}

int main(int argc, char **argv) {
    const char *verb = argc > 1 ? argv[1] : "", *value = argc > 2 ? argv[2] : NULL;
    bool only = argc == 2, one = argc == 3, assume_yes = one && !strcmp(value, "--yes");
    if (argc == 1 || !strcmp(verb, "help") || !strcmp(verb, "--help") || !strcmp(verb, "-h")) { fputs(usage, stdout); return 0; }
    if (!strcmp(verb, "version") || !strcmp(verb, "--version")) { puts(VERSION); return 0; }
    if (!files_prepare()) return fail("cannot create the settings folder");
    if (!strcmp(verb, "setup") && (only || assume_yes)) return setup_run(!assume_yes);
    if (!strcmp(verb, "uninstall") && (only || assume_yes)) return uninstall_run(!assume_yes);
    if (!strcmp(verb, "run") && only) {
        int lock = lock_take();
        if (lock < 0) return fail("already running");
        controller_run(lock);
    }

    fault why;
    settings s;
    if (!settings_load(&s, &why)) { fprintf(stderr, "%s: %s\n", file_path(FILE_CONFIG), why.text); return 1; }
    if (!strcmp(verb, "status") && only) return status(&s);
    if (!strcmp(verb, "auto") && only) { s.hold = AUTO; puts("fan: automatic"); return apply(&s); }
    if (!strcmp(verb, "off") && only) { s.hold = 0; puts("fan: held off"); return apply(&s); }
    if (!strcmp(verb, "set") && one) {
        char *end;
        double rpm = strtod(value, &end);
        if (end == value || *end || !(rpm >= RPM_MIN && rpm <= RPM_MAX)) return fail("speed must be 800-3200");
        s.hold = rpm_legal(rpm);
        printf("fan: held at %d RPM\n", s.hold);
        return apply(&s);
    }
    if (!strcmp(verb, "noise") && one) {
        if (!settings_noise(&s, value)) return fail("noise must be silent, quiet or strong");
        s.hold = AUTO;
        printf("noise: %s\n", settings_noise_name(&s));
        return apply(&s);
    }
    if (!strcmp(verb, "light") && one) {
        if (!light_parse(value, &s.light)) return fail("light must be heat, rainbow, wave, breathe, off, pad, or a colour like ff8800");
        printf("lights: %s\n", value);
        return apply(&s);
    }
    fputs(usage, stderr);
    return 2;
}
