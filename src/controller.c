// The background controller. It exists only while the pad is connected, sleeps between readings, and reads less often
// when there is nothing to do.
#include "mac.h"
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <dispatch/dispatch.h>
#include <math.h>
#include <notify.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <xpc/xpc.h>

extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *);

static struct {
    pad *pad;
    settings set;
    struct timespec config_time;
    smoother heat;
    governor fan;
    double raw, last, asleep_since;
    int misses, strikes;
    int sent, reported;                       // -1 when unknown
    double sent_at, started_at, checked_at, retry_at;
    packet shown[2];
    int shown_count;                          // 0: send the lights again
    bool ours;                                // the strip shows our lighting, so the pad's own is owed back
    double shown_at, light_retry_at;
    dispatch_source_t timer;
    io_connect_t power;
    int thermal;
    char state[400];
} c = {.sent = -1, .reported = -1};

enum { NOTE_USB, NOTE_POWER, NOTE_LIGHT, NOTE_SENSOR, NOTE_CONFIG, NOTES };
static char notes[NOTES][140];

/// Seconds, not counting system sleep.
static double now(void) { return (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

static void say(const char *text) {
    char stamp[24];
    time_t t = time(NULL);
    struct tm tm;
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime_r(&t, &tm));
    struct stat st;
    if (!fstat(1, &st) && S_ISREG(st.st_mode) && st.st_size > 256 * 1024) ftruncate(1, 0);  // keep the log small
    printf("%s %s\n", stamp, text);
    fflush(stdout);
}

/// Logs a problem once when it appears and once when it clears.
static void note(int which, const char *text) {
    static const char *name[] = {"pad connection", "pad power", "lights", "sensors", "settings"};
    char line[160];
    if (!strcmp(notes[which], text ? text : "")) return;
    snprintf(notes[which], sizeof *notes, "%s", text ? text : "");
    snprintf(line, sizeof line, "%s%s%s", name[which], text ? ": " : " ok again", text ? text : "");
    say(line);
}

static void write_state(int want) {
    char text[sizeof c.state];
    int n = snprintf(text, sizeof text, "%d %d\n", want, c.reported);
    for (int i = 0; i < NOTES; i++)
        if (*notes[i] && n < (int)sizeof text) n += snprintf(text + n, sizeof text - (size_t)n, "%s\n", notes[i]);
    if (strcmp(text, c.state) && file_write(file_path(FILE_STATE), text)) memcpy(c.state, text, sizeof text);
}

static void load_settings(void) {
    struct stat st;
    if (stat(file_path(FILE_CONFIG), &st)) memset(&st, 0, sizeof st);
    if (c.set.points && !memcmp(&st.st_mtimespec, &c.config_time, sizeof c.config_time)) return;
    c.config_time = st.st_mtimespec;
    fault why;
    settings next;
    if (settings_load(&next, &why)) { c.set = next; note(NOTE_CONFIG, NULL); return; }
    if (!c.set.points) c.set = settings_default();
    char text[140];
    snprintf(text, sizeof text, "config ignored, %s", why.text);
    note(NOTE_CONFIG, text);
}

static void lost(const char *why) {
    pad_close(c.pad);
    c.pad = NULL;
    c.sent = c.reported = -1;
    c.shown_count = 0;
    c.retry_at = now() + 5;
    note(NOTE_USB, why);
}

static bool turn_off(void) {
    fault why;
    // The pad keeps its last speed by itself, so this must work even while the connection is being retried.
    for (int i = 0; i < 2; i++) {
        if (!c.pad) c.pad = pad_open(&why);
        if (c.pad && pad_fan(c.pad, 0, &why)) return true;
        pad_close(c.pad);
        c.pad = NULL;
    }
    return false;
}

_Noreturn static void leave(const char *why) {
    say(why);
    unlink(file_path(FILE_STATE));
    exit(0);
}

static void drive(int want, double t, double temp) {
    fault why;
    if (!c.pad) {
        if (t < c.retry_at) return;
        if (!(c.pad = pad_open(&why))) {
            if (!pad_present()) leave("pad disconnected");
            lost(why.text);
            return;
        }
    }
    bool changed = want != c.sent;
    // Repeating also recovers a pad that lost power or had its button pressed.
    if (changed || t - c.sent_at >= (want ? 30 : 60)) {
        if (!pad_fan(c.pad, want, &why)) { lost(why.text); return; }
        if (changed) {
            if (c.sent <= 0 || want == 0) {
                char line[80];
                if (isnan(temp)) snprintf(line, sizeof line, "fan %s", want ? "on" : "off");
                else snprintf(line, sizeof line, "fan %s at %.0f C", want ? "on" : "off", temp);
                say(line);
                c.started_at = t;
            }
            c.reported = -1;  // the last reading belongs to the old speed
            c.checked_at = t;
        }
        c.sent = want;
        c.sent_at = t;
    }
    if (want == 0) {
        c.strikes = 0;
        note(NOTE_POWER, NULL);
    } else if (t - c.checked_at >= (t - c.started_at < 40 || c.strikes ? 5 : 30)) {
        c.checked_at = t;
        if (!pad_speed(c.pad, &c.reported, &why)) { lost(why.text); return; }
        if (pad_looks_off(&c.strikes, want, c.reported, t - c.started_at))
            note(NOTE_POWER, "not spinning. Press the pad's power button and check its power adapter");
        else if (!c.strikes) note(NOTE_POWER, NULL);
    }
    note(NOTE_USB, NULL);
}

/// Lighting trouble must never disturb the fan, so it has its own retry and leaves the connection alone.
static void illuminate(double t, double temp) {
    if (!c.pad || t < c.light_retry_at) return;
    fault why;
    packet next[2];
    memset(next, 0, sizeof next);
    bool ok = true;
    if (c.set.light.kind == LIGHT_PAD) {
        if (c.ours && (ok = pad_restore_light(c.pad, &why))) { c.ours = false; c.shown_count = 0; }
    } else {
        int n = light_packets(c.set.light, temp, next);
        // Repeating recovers a pad that was switched off and on. Animations would visibly restart, so not those.
        bool stale = !light_animated(c.set.light) && t - c.shown_at >= 60;
        if (n && (n != c.shown_count || memcmp(next, c.shown, sizeof next) || stale)) {
            c.ours = true;
            if ((ok = pad_light(c.pad, next, n, &why))) { memcpy(c.shown, next, sizeof next); c.shown_count = n; c.shown_at = t; }
        }
    }
    if (!ok) { c.shown_count = 0; c.light_retry_at = t + 30; }
    note(NOTE_LIGHT, ok ? NULL : why.text);
}

static double read_heat(double dt) {
    double x = heat_read(NULL);
    if (!isnan(x)) {
        c.misses = 0;
        c.raw = x;
        note(NOTE_SENSOR, NULL);
        return smoother_add(&c.heat, x, dt);
    }
    if (++c.misses < 5 && c.heat.ready) return c.heat.value;
    c.heat.ready = false;
    note(NOTE_SENSOR, "not readable, so the fan holds a medium speed");
    return NAN;
}

static bool serious_heat(void) {
    uint64_t level = 0;
    return c.thermal >= 0 && !notify_get_state(c.thermal, &level) && level >= 3 && level < 100;
}

static void woke(void) {
    if (!c.asleep_since) return;
    c.asleep_since = 0;
    c.heat.ready = false;
    c.fan = (governor){0};
    pad_close(c.pad);
    c.pad = NULL;
    c.sent = c.reported = -1;
    c.shown_count = 0;
    c.retry_at = c.light_retry_at = 0;
    c.last = now();
}

static double step(void) {
    double t = now(), dt = fmin(fmax(t - c.last, 0.1), 15);
    if (c.asleep_since) {
        if (t - c.asleep_since < 120) return 30;  // normally the wake message ends this
        woke();
    }
    c.last = t;
    load_settings();
    bool automatic = c.set.hold == AUTO, needs_heat = automatic || c.set.light.kind == LIGHT_HEAT;
    double temp = needs_heat ? read_heat(dt) : NAN;
    int want = c.set.hold;
    if (automatic) {
        bool serious = serious_heat();
        want = !isnan(temp) ? governor_step(&c.fan, temp, c.raw, dt, serious, &c.set) : serious ? c.set.emergency : 1200;
    } else {
        c.fan = (governor){.rpm = want};  // continue smoothly from here when automatic returns
    }
    drive(want, t, temp);
    illuminate(t, temp);
    write_state(want);

    if (!c.pad) return 5;
    if (want > 0 && t - c.started_at < 40) return 3;
    if (!needs_heat) return 30;
    bool calm = want == 0 && !isnan(temp) && (!automatic || temp < c.set.start_at - 10);
    return calm ? 10 : 3;
}

static void tick(void) {
    void *pool = objc_autoreleasePoolPush();
    double wait = step();
    objc_autoreleasePoolPop(pool);
    // A generous leeway lets macOS bundle this wakeup with others.
    dispatch_source_set_timer(c.timer, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait * NSEC_PER_SEC)),
                              DISPATCH_TIME_FOREVER, (uint64_t)(wait * NSEC_PER_SEC / 4));
}

static void power(void *ctx, io_service_t s, uint32_t type, void *arg) {
    (void)ctx; (void)s;
    if (type == kIOMessageCanSystemSleep) {
        IOAllowPowerChange(c.power, (long)arg);
    } else if (type == kIOMessageSystemWillSleep) {
        c.asleep_since = now();
        turn_off();
        if (c.ours && c.pad) {
            fault why;
            packet dark[2];
            pad_light(c.pad, dark, light_packets((light){LIGHT_OFF, 0, 0, 0}, NAN, dark), &why);
        }
        IOAllowPowerChange(c.power, (long)arg);
    } else if (type == kIOMessageSystemWillNotSleep || type == kIOMessageSystemHasPoweredOn) {
        woke();
        tick();
    }
}

static void stop(void) {
    bool off = turn_off();
    fault why;
    if (c.ours && c.pad) pad_restore_light(c.pad, &why);
    leave(off ? "stopped, fan off" : "stopped, but the pad could not be told to stop");
}

/// The pad's USB node went away: unplugged, or a dock glitch that brings it straight back.
static void removed(void *ctx, io_iterator_t it) {
    for (io_object_t o; (o = IOIteratorNext(it)); IOObjectRelease(o)) {}
    if (!ctx || c.asleep_since) return;  // only arming the notification, or waking will sort it out
    lost("disconnected");
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (c.asleep_since) return;
        if (!pad_present()) leave("pad disconnected");
        c.retry_at = c.light_retry_at = 0;
        tick();
    });
}

void controller_run(int lock) {
    (void)lock;  // held until the process ends
    dispatch_queue_t main = dispatch_get_main_queue();
    // launchd starts us when the pad appears. Taking the event tells it that the launch was handled.
    xpc_set_event_stream_handler("com.apple.iokit.matching", main, ^(xpc_object_t event) { (void)event; });

    int signals[] = {SIGTERM, SIGINT, SIGHUP};
    for (int i = 0; i < 3; i++) {
        signal(signals[i], SIG_IGN);
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)signals[i], 0, main);
        dispatch_source_set_event_handler(s, ^{ stop(); });
        dispatch_resume(s);
    }
    c.timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, main);
    dispatch_source_set_event_handler(c.timer, ^{ tick(); });

    IONotificationPortRef gone = IONotificationPortCreate(kIOMainPortDefault), sleep_port = NULL;
    IONotificationPortSetDispatchQueue(gone, main);
    io_iterator_t it = 0;
    if (!IOServiceAddMatchingNotification(gone, kIOTerminatedNotification, pad_usb_match(), removed, &c, &it)) removed(NULL, it);
    io_object_t notifier = 0;
    c.power = IORegisterForSystemPower(NULL, &sleep_port, power, &notifier);
    if (c.power) IONotificationPortSetDispatchQueue(sleep_port, main);
    else say("cannot watch for sleep");

    if (notify_register_check("com.apple.system.thermalpressurelevel", &c.thermal)) c.thermal = -1;
    int token;
    notify_register_dispatch(CHANGED, &token, main, ^(int t) { (void)t; if (!c.asleep_since) tick(); });

    c.last = now();
    say("started");
    dispatch_resume(c.timer);
    tick();
    dispatch_main();
}
