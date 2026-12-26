#include "mac.h"
#include <math.h>

// IOKit exports these without a public header. They only read sensors and need no special rights.
typedef const void *hid_ref;
extern hid_ref IOHIDEventSystemClientCreate(CFAllocatorRef);
extern int IOHIDEventSystemClientSetMatching(hid_ref, CFDictionaryRef);
extern CFArrayRef IOHIDEventSystemClientCopyServices(hid_ref);
extern CFTypeRef IOHIDServiceClientCopyProperty(hid_ref, CFStringRef);
extern hid_ref IOHIDServiceClientCopyEvent(hid_ref, int64_t type, int32_t options, int64_t timeout);
extern double IOHIDEventGetFloatValue(hid_ref, int32_t field);

enum { MAX = 128, TEMPERATURE = 15 };
static CFArrayRef services;
static hid_ref sensor[MAX];
static int count;

/// Several sensors share a name, so they are kept as a list, never looked up by name.
static void pick(CFStringRef part) {
    CFIndex n = services ? CFArrayGetCount(services) : 0;
    for (CFIndex i = 0; i < n && count < MAX; i++) {
        hid_ref s = CFArrayGetValueAtIndex(services, i);
        CFTypeRef name = IOHIDServiceClientCopyProperty(s, CFSTR("Product"));
        if (name && CFGetTypeID(name) == CFStringGetTypeID() && CFStringFind(name, part, 0).location != kCFNotFound) sensor[count++] = s;
        if (name) CFRelease(name);
    }
}

static void discover(void) {
    static hid_ref client;
    if (!client) {
        client = IOHIDEventSystemClientCreate(NULL);
        if (!client) return;
        int page = 0xff00, usage = 5;
        CFNumberRef p = CFNumberCreate(NULL, kCFNumberIntType, &page), u = CFNumberCreate(NULL, kCFNumberIntType, &usage);
        const void *keys[] = {CFSTR("PrimaryUsagePage"), CFSTR("PrimaryUsage")}, *values[] = {p, u};
        CFDictionaryRef match = CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        IOHIDEventSystemClientSetMatching(client, match);
        CFRelease(match); CFRelease(p); CFRelease(u);
    }
    if (services) CFRelease(services);
    services = IOHIDEventSystemClientCopyServices(client);
    count = 0;
    pick(CFSTR("PMU tdie"));
    if (!count) pick(CFSTR("MTR Temp"));  // names used by some other Apple chips
}

double heat_read(int *sensors) {
    if (!count) discover();
    double v[MAX];
    int n = 0;
    for (int i = 0; i < count; i++) {
        hid_ref e = IOHIDServiceClientCopyEvent(sensor[i], TEMPERATURE, 0, 0);
        if (!e) continue;
        double x = IOHIDEventGetFloatValue(e, TEMPERATURE << 16);
        CFRelease(e);
        if (x > 10 && x < 130) v[n++] = x;
    }
    if (!n) count = 0;  // look for sensors again next time
    if (sensors) *sensors = n;
    return hottest_quarter(v, n);
}
