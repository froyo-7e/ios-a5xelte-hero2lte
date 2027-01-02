// SPDX-License-Identifier: MIT
// (0439, 0441) The S7's accelerometer, gyroscope, barometer, proximity and light sensors into iOS, from backboardd. The kernel reads the sensor
// hub (herolte_shub.c, boot-arg shub=6) into /dev/hakios-sensors; here they become HID events of built-in services,
// and the orientation is worked out from the accelerometer and given to CMDeviceOrientationManager.
// Adapted from userland/src/inject.c of github.com/danstronics/ios-s9plus-exynos (MIT, Copyright (c) 2025-2026 the
// HakiOS authors), where it works on a Galaxy S9. Never run on an S7. Without the device node nothing happens.
#include <Block.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>

// hero_log.c puts stderr into the kernel log
#define say(fmt, ...) fprintf(stderr, fmt "\n", ##__VA_ARGS__)

struct sample {                 // herolte_shub.c's struct hero_sensor_sample
    uint64_t time, hub_ns;
    uint32_t type;
    int32_t scale;
    int32_t v[4];
};

typedef struct __IOHIDEvent *EventRef;
typedef struct __IOHIDEventSystemClient *ClientRef;
typedef struct __IOHIDServiceClient *ServiceRef;

struct callbacks {              // IOHIDVirtualServiceClientCallbacksV2
    uint64_t version;
    void (*notification)(void *, void *, ServiceRef, uint32_t, CFDictionaryRef);
    Boolean (*setProperty)(void *, void *, ServiceRef, CFStringRef, CFTypeRef);
    CFTypeRef (*copyProperty)(void *, void *, ServiceRef, CFStringRef);
    EventRef (*copyEvent)(void *, void *, ServiceRef, uint32_t, EventRef, uint32_t);
    int (*setOutputEvent)(void *, void *, ServiceRef, EventRef);
    CFTypeRef (*copyMatchingEvent)(void *, void *, ServiceRef, CFDictionaryRef);
};

// IOKit's private HID event system, found at run time
static ClientRef (*ClientCreate)(CFAllocatorRef, int, CFDictionaryRef);
static void (*ClientSchedule)(ClientRef, dispatch_queue_t);
static ServiceRef (*ServiceCreate)(ClientRef, CFDictionaryRef, const struct callbacks *, void *, void *);
static Boolean (*ServiceRemove)(ServiceRef);
static Boolean (*Dispatch)(ServiceRef, EventRef);
static void (*SetInteger)(EventRef, uint32_t, CFIndex);
static void (*SetFloat)(EventRef, uint32_t, double);
static EventRef (*AccelerometerEvent)(CFAllocatorRef, uint64_t, double, double, double, uint32_t);
static EventRef (*GyroEvent)(CFAllocatorRef, uint64_t, double, double, double, uint32_t);
static EventRef (*PressureEvent)(CFAllocatorRef, uint64_t, double, uint32_t, uint32_t);  // optional
static EventRef (*LightEvent)(CFAllocatorRef, uint64_t, uint32_t, uint32_t);
static EventRef (*ProximityEvent)(CFAllocatorRef, uint64_t, uint32_t, uint32_t);

struct service {
    CFMutableDictionaryRef properties;
    volatile bool opened;
    ServiceRef ref;
    EventRef last;      // the light sensor's last event: CoreBrightness asks for it (copyEvent)
};
static pthread_mutex_t last_lock = PTHREAD_MUTEX_INITIALIZER;

static CFTypeRef copy_property(void *target, void *refcon, ServiceRef s, CFStringRef key) {
    CFTypeRef v = CFDictionaryGetValue(((struct service *)refcon)->properties, key);
    return v ? CFRetain(v) : NULL;
}

static Boolean set_property(void *target, void *refcon, ServiceRef s, CFStringRef key, CFTypeRef value) {
    if (key && CFEqual(key, CFSTR("DeviceOpenedByEventSystem"))) ((struct service *)refcon)->opened = true;
    return true;
}

static void notification(void *target, void *refcon, ServiceRef s, uint32_t type, CFDictionaryRef property) {}

static EventRef copy_event(void *target, void *refcon, ServiceRef s, uint32_t type, EventRef match, uint32_t options) {
    struct service *made = refcon;
    pthread_mutex_lock(&last_lock);
    EventRef e = type == 12 && made->last ? (EventRef)CFRetain(made->last) : NULL;  // 12: ambient light
    pthread_mutex_unlock(&last_lock);
    return e;
}

static const struct callbacks service_callbacks = {
    .version = 2, .notification = notification, .setProperty = set_property,
    .copyProperty = copy_property, .copyEvent = copy_event,
};

static void set_number(CFMutableDictionaryRef d, CFStringRef key, int value) {
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &value);
    CFDictionarySetValue(d, key, n);
    CFRelease(n);
}

// A built-in service on Apple's vendor page; made again until the event server (this program) has opened it.
static struct service *make_service(ClientRef client, const char *product, int usage, bool top) {
    struct service *s = calloc(1, sizeof(*s));
    int page = usage == 0x31 ? 0x20 : 0xff00;  // the barometer is on the HID sensor page, the rest on Apple's
    s->properties = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFMutableDictionaryRef pair = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    set_number(pair, CFSTR("DeviceUsagePage"), page);
    set_number(pair, CFSTR("DeviceUsage"), usage);
    CFArrayRef pairs = CFArrayCreate(NULL, (const void **)&pair, 1, &kCFTypeArrayCallBacks);
    set_number(s->properties, CFSTR("PrimaryUsagePage"), page);
    set_number(s->properties, CFSTR("PrimaryUsage"), usage);
    set_number(s->properties, CFSTR("DeviceUsagePage"), page);
    set_number(s->properties, CFSTR("DeviceUsage"), usage);
    CFDictionarySetValue(s->properties, CFSTR("DeviceUsagePairs"), pairs);
    CFDictionarySetValue(s->properties, CFSTR("Built-In"), kCFBooleanTrue);
    CFDictionarySetValue(s->properties, CFSTR("Transport"), CFSTR("SPI"));
    CFStringRef name = CFStringCreateWithCString(NULL, product, kCFStringEncodingUTF8);
    CFDictionarySetValue(s->properties, CFSTR("Product"), name);
    set_number(s->properties, CFSTR("VendorID"), 0);
    set_number(s->properties, CFSTR("ProductID"), 0);
    if (top) set_number(s->properties, CFSTR("Placement"), 1);  // backboardd ignores a proximity sensor not "top"
    if (usage == 0x04) {
        // what CoreBrightness reads of an iPhone's light sensor before it takes one: the set and values of
        // github.com/UniXNU/QcomQshSensors, as danstronics/ios27-s9plus-exynos uses them for auto-brightness
        CFDictionarySetValue(s->properties, CFSTR("HIDServiceSupport"), kCFBooleanTrue);
        set_number(s->properties, CFSTR("Placement"), 1);
        set_number(s->properties, CFSTR("Orientation"), 1);
        set_number(s->properties, CFSTR("SensorLocation"), 0x101);
        set_number(s->properties, CFSTR("ALSSensorType"), 8);
        set_number(s->properties, CFSTR("ALSFastIntegrationTime"), 100000);
        set_number(s->properties, CFSTR("ALSSuperFastIntegrationTime"), 99000);
        set_number(s->properties, CFSTR("ALSSlowIntegrationTime"), 250000);
        set_number(s->properties, CFSTR("SensorPropertySupported"), 1);
    }
    CFRelease(name);
    CFRelease(pairs);
    CFRelease(pair);
    for (int attempt = 1; attempt <= 10; attempt++) {
        s->opened = false;
        s->ref = ServiceCreate(client, s->properties, &service_callbacks, NULL, s);
        if (!s->ref) break;
        for (int t = 0; t < 20 && !s->opened; t++) usleep(100000);
        if (s->opened) break;
        ServiceRemove(s->ref);
        CFRelease(s->ref);
        s->ref = NULL;
    }
    say("herosensors: service %s %s", product, s->ref ? "made" : "NOT made");
    return s;
}

static void send(struct service *s, EventRef event) {
    if (!event) return;
    if (s && s->ref) {
        SetInteger(event, 0x4, 1);  // built in
        Dispatch(s->ref, event);
    }
    CFRelease(event);
}

// ---- the orientation, handed to backboardd through CMDeviceOrientationManager --------------------------------------
static volatile int orientation;    // UIDeviceOrientation: 0 unknown, 1-6
static id queue_obj;
static void (^handler_block)(id, id);
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static id make_orientation(int value) {
    Class cls = objc_getClass("CMDeviceOrientation");
    id o = cls ? ((id (*)(id, SEL))objc_msgSend)((id)cls, sel_registerName("alloc")) : NULL;
    return o ? ((id (*)(id, SEL, int, double))objc_msgSend)(o, sel_registerName("initWithOrientation:andTimestamp:"),
        value, CFAbsoluteTimeGetCurrent()) : NULL;
}

static void orientation_changed(int value) {
    pthread_mutex_lock(&lock);
    orientation = value;
    id queue = queue_obj;
    void (^handler)(id, id) = handler_block ? Block_copy(handler_block) : NULL;
    pthread_mutex_unlock(&lock);
    say("herosensors: orientation %d", value);
    if (!handler || !queue) {
        if (handler) Block_release(handler);
        return;
    }
    ((void (*)(id, SEL, void (^)(void)))objc_msgSend)(queue, sel_registerName("addOperationWithBlock:"), ^{
        id o = make_orientation(value);
        handler(o, NULL);
        if (o) ((void (*)(id, SEL))objc_msgSend)(o, sel_registerName("release"));
        Block_release(handler);
    });
}

static void stop_orientation(id self, SEL cmd) {
    pthread_mutex_lock(&lock);
    if (handler_block) Block_release(handler_block);
    handler_block = NULL;
    if (queue_obj) ((void (*)(id, SEL))objc_msgSend)(queue_obj, sel_registerName("release"));
    queue_obj = NULL;
    pthread_mutex_unlock(&lock);
}

static void start_orientation(id self, SEL cmd, id queue, void (^handler)(id, id)) {
    stop_orientation(self, cmd);
    pthread_mutex_lock(&lock);
    handler_block = handler ? Block_copy(handler) : NULL;
    queue_obj = queue ? ((id (*)(id, SEL))objc_msgSend)(queue, sel_registerName("retain")) : NULL;
    int now = orientation;
    pthread_mutex_unlock(&lock);
    say("herosensors: backboardd asks for the orientation (now %d)", now);
    if (now) orientation_changed(now);
}

static id orientation_blocking(id self, SEL cmd) {
    id o = make_orientation(orientation);
    return o ? ((id (*)(id, SEL))objc_msgSend)(o, sel_registerName("autorelease")) : NULL;
}

static BOOL orientation_available(id self, SEL cmd) { return YES; }

static void orientation_hooks(void) {
    const struct { const char *name; IMP imp; } m[] = {
        { "startDeviceOrientationUpdatesToQueue:withHandler:", (IMP)start_orientation },
        { "stopDeviceOrientationUpdates", (IMP)stop_orientation },
        { "deviceOrientationBlocking", (IMP)orientation_blocking },
        { "isDeviceOrientationAvailable", (IMP)orientation_available },
    };
    Class cls = objc_getClass("CMDeviceOrientationManager");
    unsigned n = 0;
    for (unsigned i = 0; cls && i < sizeof(m) / sizeof(m[0]); i++) {
        Method method = class_getInstanceMethod(cls, sel_registerName(m[i].name));
        if (method) {
            method_setImplementation(method, m[i].imp);
            n++;
        }
    }
    say("herosensors: %u orientation methods replaced", n);
}

// from g in iOS's axes, filtered; a change counts after 300 ms
static void orientation_from(double x, double y, double z, uint64_t now_us) {
    static double f[3];
    static int candidate;
    static uint64_t since;
    static bool primed;
    if (!primed) f[0] = x, f[1] = y, f[2] = z, primed = true;
    f[0] += 0.2 * (x - f[0]);
    f[1] += 0.2 * (y - f[1]);
    f[2] += 0.2 * (z - f[2]);
    double ax = __builtin_fabs(f[0]), ay = __builtin_fabs(f[1]), az = __builtin_fabs(f[2]);
    int o = 0;
    if (ay >= ax && ay >= az && ay > 0.75) o = f[1] < 0 ? 1 : 2;
    else if (ax >= ay && ax >= az && ax > 0.75) o = f[0] < 0 ? 3 : 4;
    else if (az > 0.75) o = f[2] < 0 ? 5 : 6;
    if (!o) return;
    if (o != candidate) {
        candidate = o;
        since = now_us;
        return;
    }
    if (o != orientation && now_us - since >= 300000) orientation_changed(o);
}

static bool resolve(void) {
    struct { void *to; const char *name; } s[] = {
        { &ClientCreate, "IOHIDEventSystemClientCreateWithType" },
        { &ClientSchedule, "IOHIDEventSystemClientScheduleWithDispatchQueue" },
        { &ServiceCreate, "IOHIDVirtualServiceClientCreateWithCallbacks" },
        { &ServiceRemove, "IOHIDVirtualServiceClientRemove" },
        { &Dispatch, "IOHIDVirtualServiceClientDispatchEvent" },
        { &SetInteger, "IOHIDEventSetIntegerValue" },
        { &SetFloat, "IOHIDEventSetFloatValue" },
        { &AccelerometerEvent, "IOHIDEventCreateAccelerometerEvent" },
        { &GyroEvent, "IOHIDEventCreateGyroEvent" },
        { &LightEvent, "IOHIDEventCreateAmbientLightSensorEvent" },
        { &ProximityEvent, "IOHIDEventCreateProximtyEvent" },  // Apple's spelling
    };
    dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_NOW);
    for (unsigned i = 0; i < sizeof(s) / sizeof(s[0]); i++) {
        void *p = dlsym(RTLD_DEFAULT, s[i].name);
        if (!p) {
            say("herosensors: no %s", s[i].name);
            return false;
        }
        memcpy(s[i].to, &p, sizeof(p));
    }
    // without it there is no barometer, and the other sensors go on
    void *p = dlsym(RTLD_DEFAULT, "IOHIDEventCreateAtmosphericPressureEvent");
    if (p) memcpy(&PressureEvent, &p, sizeof(p));
    else say("herosensors: no IOHIDEventCreateAtmosphericPressureEvent: no barometer");
    return true;
}

static void *sensors_thread(void *arg) {
    int device = (int)(intptr_t)arg;
    sleep(3);                   // let backboardd start its event server
    ClientRef client = NULL;
    struct service *light = NULL;
    const int types[] = { 4, 3 };  // simple, rate controlled
    for (unsigned i = 0; i < 2 && !(light && light->ref); i++) {
        client = ClientCreate(NULL, types[i], NULL);
        if (!client) continue;
        ClientSchedule(client, dispatch_queue_create("hero.sensors", NULL));
        light = make_service(client, "hero ambient light sensor", 0x04, false);
    }
    if (!light || !light->ref) return NULL;
    struct service *accel = make_service(client, "hero accelerometer", 0x03, false);
    struct service *gyro = make_service(client, "hero gyroscope", 0x09, false);
    struct service *proximity = make_service(client, "hero proximity sensor", 0x08, true);
    struct service *pressure = PressureEvent ? make_service(client, "hero barometer", 0x31, false) : NULL;
    uint32_t pressures = 0;
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    struct sample s;
    int near = -1;
    uint32_t lux = 0;
    bool have_lux = false;
    uint64_t lux_at = 0;
    while (read(device, &s, sizeof(s)) == (ssize_t)sizeof(s)) {
        uint64_t now_us = s.time * tb.numer / tb.denom / 1000;
        // the light: on a change, and once a second with the last reading (the hub only sends changes)
        bool changed = s.type == 5 && (!have_lux || (uint32_t)(s.v[0] < 0 ? 0 : s.v[0]) != lux);
        if (s.type == 5) lux = s.v[0] < 0 ? 0 : (uint32_t)s.v[0], have_lux = true;
        if (have_lux && (changed || now_us - lux_at >= 1000000)) {
            EventRef e = LightEvent(NULL, s.time, lux, 0);
            if (e) {
                SetFloat(e, 0xc000b, lux);
                pthread_mutex_lock(&last_lock);
                if (light->last) CFRelease(light->last);
                light->last = (EventRef)CFRetain(e);
                pthread_mutex_unlock(&last_lock);
                send(light, e);
            }
            lux_at = now_us;
        }
        if (s.type == 1) {
            double k = (s.scale > 0 ? s.scale : 8) / 32768.0;
            double x = -s.v[0] * k, y = -s.v[1] * k, z = -s.v[2] * k;  // Android's sign to iOS's
            orientation_from(x, y, z, now_us);
            send(accel, AccelerometerEvent(NULL, s.time, x, y, z, 0));
        } else if (s.type == 2) {
            // rad/s. The same axes and signs as Android. The counts' size is inferred by the S9 port from a phone at
            // rest (1/16400 of a degree/s each) and not checked by a turn of any phone: turn this one 90 degrees.
            double k = 1.0 / 16400 * 3.14159265358979323846 / 180;
            send(gyro, GyroEvent(NULL, s.time, s.v[0] * k, s.v[1] * k, s.v[2] * k, 0));
        } else if (s.type == 3 && pressure && s.v[0] > 30000 && s.v[0] < 110000) {
            // pascals to the kPa iOS's locationd reads (github.com/Scion-Project/scion-kernel PR 801, on iOS 27)
            if (pressures == 0) say("herosensors: pressure %d Pa", s.v[0]);
            send(pressure, PressureEvent(NULL, s.time, s.v[0] / 1000.0, pressures++, 0));
        } else if (s.type == 6 && (s.v[0] != 0) != near) {
            near = s.v[0] != 0;
            say("herosensors: proximity %s", near ? "near" : "far");
            send(proximity, ProximityEvent(NULL, s.time, near ? 0x40 : 0, 0));
        }
    }
    say("herosensors: the device stopped");
    return NULL;
}

__attribute__((constructor)) static void hero_sensors_init(void) {
    if (strcmp(getprogname(), "backboardd") != 0) return;
    int device = open("/dev/hakios-sensors", O_RDONLY);
    if (device < 0) {
        if (errno != ENOENT) say("herosensors: /dev/hakios-sensors: %s", strerror(errno));
        return;
    }
    if (!resolve()) return;
    orientation_hooks();
    pthread_t thread;
    pthread_create(&thread, NULL, sensors_thread, (void *)(intptr_t)device);
}
