#include "mac.h"
#include <IOKit/hid/IOHIDDevice.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { VENDOR = 0x1532, PRODUCT = 0x0f43 };
struct pad { IOHIDDeviceRef device; };

static bool fail(fault *why, const char *text, IOReturn code) {
    if (code) snprintf(why->text, sizeof why->text, "%s (0x%08x)", text, code);
    else snprintf(why->text, sizeof why->text, "%s", text);
    return false;
}

static void set_int(CFMutableDictionaryRef d, CFStringRef key, int value) {
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &value);
    CFDictionarySetValue(d, key, n);
    CFRelease(n);
}

CFMutableDictionaryRef pad_usb_match(void) {
    CFMutableDictionaryRef d = IOServiceMatching("IOUSBHostDevice");
    set_int(d, CFSTR("idVendor"), VENDOR);
    set_int(d, CFSTR("idProduct"), PRODUCT);
    return d;
}

bool pad_present(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, pad_usb_match());
    if (!s) return false;
    IOObjectRelease(s);
    return true;
}

/// Opens only the control interface, the one with a 90-byte feature report. The media-key interface is left alone.
pad *pad_open(fault *why) {
    CFMutableDictionaryRef match = IOServiceMatching(kIOHIDDeviceKey);
    set_int(match, CFSTR(kIOHIDVendorIDKey), VENDOR);
    set_int(match, CFSTR(kIOHIDProductIDKey), PRODUCT);
    io_iterator_t it = 0;
    IOServiceGetMatchingServices(kIOMainPortDefault, match, &it);
    IOHIDDeviceRef found = NULL;
    for (io_service_t s; it && (s = IOIteratorNext(it)); IOObjectRelease(s)) {
        if (found) continue;
        int size = 0;
        CFTypeRef n = IORegistryEntryCreateCFProperty(s, CFSTR(kIOHIDMaxFeatureReportSizeKey), NULL, 0);
        if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(n, kCFNumberIntType, &size);
        if (n) CFRelease(n);
        if (size == PACKET) found = IOHIDDeviceCreate(NULL, s);
    }
    if (it) IOObjectRelease(it);
    if (!found) { fail(why, "cooling pad not found", 0); return NULL; }
    IOReturn r = IOHIDDeviceOpen(found, kIOHIDOptionsTypeNone);
    pad *p = r ? NULL : malloc(sizeof *p);
    if (!p) { fail(why, "cannot open the pad", r); CFRelease(found); return NULL; }
    p->device = found;
    return p;
}

void pad_close(pad *p) {
    if (!p) return;
    IOHIDDeviceClose(p->device, kIOHIDOptionsTypeNone);
    CFRelease(p->device);
    free(p);
}

static bool transact(pad *p, const packet *out, uint8_t reply[PACKET], fault *why) {
    IOReturn r = IOHIDDeviceSetReport(p->device, kIOHIDReportTypeFeature, 0, out->b, PACKET);
    if (r) return fail(why, "write to the pad failed", r);
    for (int i = 0; i < 5; i++) {
        usleep(150000);
        CFIndex n = PACKET;
        r = IOHIDDeviceGetReport(p->device, kIOHIDReportTypeFeature, 0, reply, &n);
        if (r) return fail(why, "read from the pad failed", r);
        if (n != PACKET) return fail(why, "the pad sent a short reply", 0);
        reply_kind kind = packet_check(out, reply);
        if (kind == REPLY_BAD) return fail(why, "the pad refused a command", 0);
        if (kind == REPLY_OK) {
            // One project saw the lights lock up when a fan command followed a light command at once.
            if (out->b[6] == 0x0f) usleep(200000);
            return true;
        }
    }
    return fail(why, "the pad did not answer", 0);
}

bool pad_fan(pad *p, int rpm, fault *why) {
    uint8_t reply[PACKET];
    packet c = packet_fan(rpm);
    return transact(p, &c, reply, why);
}

bool pad_speed(pad *p, int *rpm, fault *why) {
    uint8_t reply[PACKET];
    packet c = packet_query_speed();
    if (!transact(p, &c, reply, why)) return false;
    *rpm = reply[10] * RPM_STEP;
    return true;
}

bool pad_light(pad *p, const packet *list, int n, fault *why) {
    uint8_t reply[PACKET];
    for (int i = 0; i < n; i++) if (!transact(p, &list[i], reply, why)) return false;
    return true;
}

bool pad_restore_light(pad *p, fault *why) {
    uint8_t reply[PACKET];
    packet c = packet_query_light();
    if (!transact(p, &c, reply, why)) return false;
    c = packet_restore_light(reply);
    return transact(p, &c, reply, why);
}

bool pad_firmware(pad *p, char out[12], fault *why) {
    uint8_t reply[PACKET];
    packet c = packet_query_firmware();
    if (!transact(p, &c, reply, why)) return false;
    snprintf(out, 12, "%d.%02d", reply[8], reply[9]);
    return true;
}
