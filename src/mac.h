// The parts that touch the Mac: the pad over USB, the heat sensors, files and launchd.
#pragma once
#include "core.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <limits.h>

#define VERSION "1.0.0"
#define LABEL "io.github.scotej.coolpad"
#define CHANGED LABEL ".changed"          // posted by the command line when settings change

typedef struct { char text[120]; } fault;  // why something failed

// ---- pad.c
typedef struct pad pad;
CFMutableDictionaryRef pad_usb_match(void);
bool pad_present(void);
pad *pad_open(fault *why);
void pad_close(pad *p);
bool pad_fan(pad *p, int rpm, fault *why);
bool pad_speed(pad *p, int *rpm, fault *why);
bool pad_light(pad *p, const packet *list, int n, fault *why);
bool pad_restore_light(pad *p, fault *why);
bool pad_firmware(pad *p, char out[12], fault *why);

// ---- heat.c
/// Chip temperature in C, or NAN when no sensor gives a believable value.
double heat_read(int *sensors);

// ---- files.c
typedef enum { FILE_DIR, FILE_CONFIG, FILE_STATE, FILE_LOCK, FILE_LOG, FILE_PLIST } file_kind;
const char *file_path(file_kind k);
bool file_read(const char *path, char *out, size_t size);
bool file_write(const char *path, const char *text);   // replaces the file in one step
bool files_prepare(void);
int lock_take(void);                                    // descriptor, or -1 while a controller is running
bool settings_load(settings *s, fault *why);            // a missing file gives the defaults
bool settings_save(const settings *s);

// ---- service.c
bool service_install(fault *why);
void service_stop(void);
bool service_installed(void);
bool own_path(char out[PATH_MAX]);

// ---- controller.c, setup.c
_Noreturn void controller_run(int lock);
int setup_run(bool ask);
int uninstall_run(bool ask);
