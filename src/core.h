// Everything that can be decided without hardware: packets, settings, fan speed, light colours.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- Packets: the 90-byte feature report of the Razer Laptop Cooling Pad (USB 1532:0f43, interface 0)
//   0 status | 1 transaction id | 2-4 zero | 5 argument size | 6 class | 7 command
//   8-87 arguments | 88 XOR of bytes 2-87 | 89 zero
enum { PACKET = 90, RPM_MIN = 800, RPM_MAX = 3200, RPM_STEP = 50, LEDS = 18 };

typedef struct { uint8_t b[PACKET]; } packet;
typedef enum { REPLY_OK, REPLY_BUSY, REPLY_BAD } reply_kind;

packet packet_make(uint8_t tid, uint8_t cls, uint8_t cmd, uint8_t size, const uint8_t *args, size_t n);
packet packet_fan(int rpm);          // 0 is off; other speeds are made legal
packet packet_query_speed(void);
packet packet_query_firmware(void);
packet packet_query_light(void);     // the effect saved in the pad
packet packet_restore_light(const uint8_t reply[PACKET]);
reply_kind packet_check(const packet *sent, const uint8_t reply[PACKET]);
int rpm_legal(double rpm);

// ---- Lights
typedef enum { LIGHT_PAD, LIGHT_OFF, LIGHT_HEAT, LIGHT_RAINBOW, LIGHT_WAVE, LIGHT_BREATHE, LIGHT_COLOR } light_kind;
typedef struct { light_kind kind; uint8_t r, g, b; } light;

bool light_parse(const char *text, light *out);
void light_name(light l, char out[16]);
bool light_animated(light l);
/// Fills at most two packets. Returns 0 when there is nothing to send. `temp` may be NAN when unknown.
int light_packets(light l, double temp, packet out[2]);

// ---- Settings
enum { AUTO = -1, CURVE_MAX = 12 };
typedef struct {
    int hold;                        // AUTO, 0 for off, or a fixed speed
    light light;
    double start_at, start_for;      // fan starts after this many seconds at or above start_at
    double stop_below, stop_for;     // and stops after this many seconds below stop_below
    int points;
    double curve_temp[CURVE_MAX];
    int curve_rpm[CURVE_MAX];
    int emergency;                   // speed while macOS reports serious thermal pressure
} settings;

settings settings_default(void);
bool settings_noise(settings *s, const char *level);   // silent, quiet, strong
const char *settings_noise_name(const settings *s);    // or "custom"
bool settings_parse(const char *text, settings *out, char *error, size_t error_size);
size_t settings_format(const settings *s, char *out, size_t size);
int settings_speed(const settings *s, double temp);

// ---- Fan decisions
typedef struct { bool ready; double value; } smoother;
double smoother_add(smoother *m, double x, double dt);

typedef struct { int rpm; double hot, cool; } governor;
int governor_step(governor *g, double smooth, double raw, double dt, bool emergency, const settings *s);

/// True after two readings in a row that mean the pad is switched off at its own button.
bool pad_looks_off(int *strikes, int commanded, int reported, double running_for);

/// Average of the hottest quarter, so one spiky sensor cannot drive the fan. Sorts `v`.
double hottest_quarter(double *v, int n);
