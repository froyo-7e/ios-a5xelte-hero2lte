/*
 * libherosb.dylib, in SpringBoard (boot-arg herosb=1, bsd/dev/herolte_gl.c): PosterBoard has no poster providers on this
 * root, so the wallpaper windows stay black. The picture of the drop zone goes into them, and behind the home screen.
 * DROP_DIR wallpaper.off turns it off.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdbool.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

#define DROP_DIR "/private/var/herolte/"
#define VIEW_TAG 0x48455230

typedef struct { double x, y, w, h; } rect_t;

extern void herodrm_log(const char *format, ...);

static id
nsstring(const char *text)
{
   return ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"),
      sel_registerName("stringWithUTF8String:"), text);
}

static id
send0(id target, const char *selector)
{
   return ((id (*)(id, SEL))objc_msgSend)(target, sel_registerName(selector));
}

static id picture;
static bool gestures_on;
static int status_bar_kept, status_bar_asked, status_bar_replaced;
static unsigned rounds;

static void
give_picture(id window, bool behind_all)
{
   if (((id (*)(id, SEL, long))objc_msgSend)(window, sel_registerName("viewWithTag:"), VIEW_TAG))
      return;
   id view = ((id (*)(id, SEL, id))objc_msgSend)(send0((id)objc_getClass("UIImageView"), "alloc"),
      sel_registerName("initWithImage:"), picture);
   rect_t bounds = ((rect_t (*)(id, SEL))objc_msgSend)(window, sel_registerName("bounds"));
   ((void (*)(id, SEL, rect_t))objc_msgSend)(view, sel_registerName("setFrame:"), bounds);
   ((void (*)(id, SEL, long))objc_msgSend)(view, sel_registerName("setContentMode:"), 2);          /* aspect fill */
   ((void (*)(id, SEL, unsigned long))objc_msgSend)(view, sel_registerName("setAutoresizingMask:"), 18);
   ((void (*)(id, SEL, long))objc_msgSend)(view, sel_registerName("setTag:"), VIEW_TAG);
   ((void (*)(id, SEL, BOOL))objc_msgSend)(view, sel_registerName("setUserInteractionEnabled:"), NO);
   if (behind_all)
      ((void (*)(id, SEL, id, long))objc_msgSend)(window, sel_registerName("insertSubview:atIndex:"), view, 0);
   else
      ((void (*)(id, SEL, id))objc_msgSend)(window, sel_registerName("addSubview:"), view);
   herodrm_log("herosb: picture in %s, %.0f x %.0f", object_getClassName(window), bounds.w, bounds.h);
}

static void
look_at_windows(void *unused)
{
   rounds++;
   Class windows_class = objc_getClass("UIWindow");
   SEL all = sel_registerName("allWindowsIncludingInternalWindows:onlyVisibleWindows:");
   id windows = windows_class && class_respondsToSelector(object_getClass((id)windows_class), all) ?
      ((id (*)(id, SEL, BOOL, BOOL))objc_msgSend)((id)windows_class, all, YES, NO) : nil;
   if (!picture && objc_getClass("UIImage")) {
      picture = ((id (*)(id, SEL, id))objc_msgSend)((id)objc_getClass("UIImage"), sel_registerName("imageWithContentsOfFile:"),
         nsstring(DROP_DIR "wallpaper.png"));
      if (picture)
         send0(picture, "retain");
   }
   size_t count = windows ? ((size_t (*)(id, SEL))objc_msgSend)(windows, sel_registerName("count")) : 0;
   if (rounds == 1 || rounds == 6)
      herodrm_log("herosb: round %u, %zu windows, picture %d, gestures %d, status bar hooks %d asked %d replaced %d", rounds, count, picture != nil, gestures_on, status_bar_kept, status_bar_asked, status_bar_replaced);
   for (size_t i = 0; picture && i < count; i++) {
      id window = ((id (*)(id, SEL, size_t))objc_msgSend)(windows, sel_registerName("objectAtIndex:"), i);
      const char *name = object_getClassName(window);
      if (rounds == 6)
         herodrm_log("herosb: window %s", name);
      if (strstr(name, "Wallpaper"))
         give_picture(window, false);
      else if (strcmp(name, "SBHomeScreenWindow") == 0)
         give_picture(window, true);
   }
   if (rounds < 60)
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, look_at_windows);
}

/*
 * The ADT says "home button" (home-button-type 1): UIKit then has a status bar for this 750x1334 screen, where type 2
 * gets the red rdar:45025538 one. SpringBoard alone is told type 2, which is where the home gestures are decided, as
 * the old home-gesture tweaks did. DROP_DIR gestures.off turns it off.
 */
static long
says_gestures(id self, SEL cmd)
{
   return 2;
}

static BOOL
says_yes(id self, SEL cmd)
{
   return YES;
}

/*
 * ...but told type 2, UIKit in SpringBoard asks each provider class in turn, none takes a 750x1334 screen and it ends on
 * the red rdar:45025538 fallback. The plain phone's class takes any screen here, and is put in where the fallback
 * still reaches the status bar.
 */
static Class
phone_takes_it(id self, SEL cmd, id screen, id info)
{
   status_bar_asked++;
   return objc_getClass("_UIStatusBarVisualProvider_Phone");
}

static void (*set_provider_was)(id, SEL, Class);

static void
set_provider(id self, SEL cmd, Class provider)
{
   if (provider == objc_getClass("_UIStatusBarVisualProvider_Fallback")) {
      status_bar_replaced++;
      provider = objc_getClass("_UIStatusBarVisualProvider_Phone");
   }
   set_provider_was(self, cmd, provider);
}

static void
keep_status_bar(void)
{
   static const char *const providers[] = { "_UIStatusBarVisualProvider_iOS", "_UIStatusBarVisualProvider_Phone",
      "_UIStatusBarVisualProvider_Fallback" };
   SEL pick = sel_registerName("visualProviderSubclassForScreen:visualProviderInfo:");
   for (size_t i = 0; i < sizeof(providers) / sizeof(providers[0]); i++) {
      Class provider = objc_getClass(providers[i]);
      Method method = provider ? class_getClassMethod(provider, pick) : NULL;
      if (method) {
         method_setImplementation(method, (IMP)phone_takes_it);
         status_bar_kept++;
      }
   }
   Class bar = objc_getClass("_UIStatusBar");
   Method setter = bar ? class_getInstanceMethod(bar, sel_registerName("setVisualProviderClass:")) : NULL;
   if (setter) {
      set_provider_was = (void (*)(id, SEL, Class))method_setImplementation(setter, (IMP)set_provider);
      status_bar_kept += 10;
   }
}

static void
ask_for_gestures(void)
{
   keep_status_bar();
   Class platform = objc_getClass("BSPlatform");
   Method type = platform ? class_getInstanceMethod(platform, sel_registerName("homeButtonType")) : NULL;
   if (type) {
      method_setImplementation(type, (IMP)says_gestures);
      gestures_on = true;
   }
   Class settings = objc_getClass("SBHomeGestureSettings");
   Method enabled = settings ? class_getInstanceMethod(settings, sel_registerName("isHomeGestureEnabled")) : NULL;
   if (enabled)
      method_setImplementation(enabled, (IMP)says_yes);
}

/*
 * SpringBoard's own frame rate caps (from Scion's inject_sb.c, Galaxy S9). Some of its animations ask for fewer frames
 * than the panel has: the crossfade of the page dots and the search pill after every page's slide is
 * CAFrameRateRangeMake(20, 30, 0), and CoreAnimation gives SpringBoard 30 a second for as long as it runs -- on the S9
 * half of all the refreshes missed while swiping. A range whose most is under 60 gets 60 as its most and preferred.
 * DROP_DIR fps.off leaves them as Apple set them.
 */
typedef struct { float minimum, maximum, preferred; } frame_rate_range_t;
static void (*fluid_set_range_was)(id, SEL, frame_rate_range_t, unsigned);
static void (*animation_set_range_was)(id, SEL, frame_rate_range_t, unsigned);
static unsigned ranges_raised;

static frame_rate_range_t
raise_range(frame_rate_range_t range)
{
   if (range.maximum > 0.0f && range.maximum < 60.0f) {
      range.maximum = 60.0f;
      range.preferred = 60.0f;
      ranges_raised++;
   }
   return range;
}

static void
fluid_set_range(id self, SEL cmd, frame_rate_range_t range, unsigned reason)
{
   fluid_set_range_was(self, cmd, raise_range(range), reason);
}

static void
animation_set_range(id self, SEL cmd, frame_rate_range_t range, unsigned reason)
{
   animation_set_range_was(self, cmd, raise_range(range), reason);
}

static void
raise_frame_rates(void)
{
   SEL set = sel_registerName("setFrameRateRange:highFrameRateReason:");
   Class fluid = objc_getClass("SBFFluidBehaviorSettings"), animation = objc_getClass("SBFAnimationSettings");
   Method m = fluid && !fluid_set_range_was ? class_getInstanceMethod(fluid, set) : NULL;
   if (m)
      fluid_set_range_was = (void (*)(id, SEL, frame_rate_range_t, unsigned))method_setImplementation(m, (IMP)fluid_set_range);
   m = animation && !animation_set_range_was ? class_getInstanceMethod(animation, set) : NULL;
   if (m)
      animation_set_range_was = (void (*)(id, SEL, frame_rate_range_t, unsigned))method_setImplementation(m, (IMP)animation_set_range);
   herodrm_log("herosb: frame rate caps raised to 60: fluid settings %s, animation settings %s",
      fluid_set_range_was ? "yes" : "NO", animation_set_range_was ? "yes" : "NO");
}

static void
report_ranges(void *unused)
{
   herodrm_log("herosb: %u frame rate ranges raised to 60 so far", ranges_raised);
}

/*
 * While the kernel holds the adapter at 9 V (hw.herolte_fastcharge, patch 0422), the lock screen's "NN% Charged" reads
 * "Fast Charge: NN%". By the text, not by a private class; English only. DROP_DIR fastcharge.off turns it off.
 */
static id
fast_charge_text(id text)
{
   int fast = 0, percent = 0, end = 0;
   size_t size = sizeof(fast);
   const char *utf8 = text ? ((const char *(*)(id, SEL))objc_msgSend)(text, sel_registerName("UTF8String")) : NULL;
   if (!utf8 || sscanf(utf8, "%d%% Charged%n", &percent, &end) != 1 || end == 0 || utf8[end] != 0)
      return text;
   if (sysctlbyname("hw.herolte_fastcharge", &fast, &size, NULL, 0) != 0 || !fast)
      return text;
   char line[40];
   snprintf(line, sizeof(line), "Fast Charge: %d%%", percent);
   return nsstring(line);
}

static void (*label_set_text_was)(id, SEL, id);
static void (*legible_set_string_was)(id, SEL, id);

static void
label_set_text(id self, SEL cmd, id text)
{
   label_set_text_was(self, cmd, fast_charge_text(text));
}

static void
legible_set_string(id self, SEL cmd, id text)
{
   legible_set_string_was(self, cmd, fast_charge_text(text));
}

static void
name_fast_charge(void *unused)
{
   Class label = objc_getClass("UILabel"), legible = objc_getClass("SBUILegibilityLabel");
   Method m = label ? class_getInstanceMethod(label, sel_registerName("setText:")) : NULL;
   if (m)
      label_set_text_was = (void (*)(id, SEL, id))method_setImplementation(m, (IMP)label_set_text);
   m = legible ? class_getInstanceMethod(legible, sel_registerName("setString:")) : NULL;
   if (m)
      legible_set_string_was = (void (*)(id, SEL, id))method_setImplementation(m, (IMP)legible_set_string);
   herodrm_log("herosb: fast charge text: label %d, legibility label %d", label_set_text_was != NULL,
      legible_set_string_was != NULL);
}

/*
 * Control Center's flashlight, to the kernel's torch (hw.herolte_torch, patch 0436, boot-arg herotorch=1). iOS drives the
 * torch through the camera, which is not here. SpringBoard's SBUIFlashlightController is hooked by the selectors it
 * has; the ones found are logged. Never run on a phone.
 */
static bool torch_on, torch_ticking;

static bool
torch_write(int level)
{
   return sysctlbyname("hw.herolte_torch", NULL, NULL, &level, sizeof(level)) == 0;
}

/* The chip has its own timer, so the light is asked for again while it is meant to be on. */
static void
torch_again(void *unused)
{
   torch_ticking = torch_on;
   if (!torch_on)
      return;
   torch_write(4);
   dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, torch_again);
}

static void
torch_switch(bool on)
{
   torch_on = on && torch_write(4);
   if (!on)
      torch_write(0);
   if (torch_on && !torch_ticking)
      torch_again(NULL);
   herodrm_log("herosb: torch %s: %s", on ? "on" : "off", torch_on == on ? "done" : "refused");
}

static void
torch_set_level(id self, SEL cmd, unsigned long level)
{
   torch_switch(level != 0);
}

static unsigned long
torch_level_now(id self, SEL cmd)
{
   return torch_on ? 1 : 0;
}

static void
torch_turn_on(id self, SEL cmd, id reason)
{
   torch_switch(true);
}

static void
torch_turn_off(id self, SEL cmd, id reason)
{
   torch_switch(false);
}

static bool
torch_available(id self, SEL cmd)
{
   return true;
}

static void
hook_torch(void *unused)
{
   Class c = objc_getClass("SBUIFlashlightController");
   if (!c) {
      herodrm_log("herosb: torch: no SBUIFlashlightController");
      return;
   }
   unsigned n = 0;
   Method *all = class_copyMethodList(c, &n);
   for (unsigned i = 0; i < n; i++)
      herodrm_log("herosb: torch: has %s", sel_getName(method_getName(all[i])));
   free(all);
   const struct {
      const char *name;
      IMP imp;
   } hooks[] = {
      { "setLevel:", (IMP)torch_set_level },
      { "level", (IMP)torch_level_now },
      { "turnFlashlightOnForReason:", (IMP)torch_turn_on },
      { "turnFlashlightOffForReason:", (IMP)torch_turn_off },
      { "isAvailable", (IMP)torch_available },
   };
   for (unsigned i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++) {
      Method m = class_getInstanceMethod(c, sel_registerName(hooks[i].name));
      if (m)
         method_setImplementation(m, hooks[i].imp);
   }
}

/*
 * The brightness slider to the kernel (hw.herolte_brightness, patch 0440, boot-arg herobright=1): nothing dims the
 * S7's screen otherwise. iOS's own value is read a few times a second. Never run on a phone.
 */
static void
brightness_tick(void *unused)
{
   static float (*current)(void);
   static int sent = -1, logged, since;
   if (!current) {
      dlopen("/System/Library/PrivateFrameworks/BackBoardServices.framework/BackBoardServices", RTLD_NOW);
      current = (float (*)(void))dlsym(RTLD_DEFAULT, "BKSDisplayBrightnessGetCurrent");
   }
   if (!current) {
      herodrm_log("herosb: brightness: no BKSDisplayBrightnessGetCurrent");
      return;
   }
   float v = current();
   int percent = v < 0 ? 0 : v > 1 ? 100 : (int)(v * 100 + 0.5f);
   /* also every 2 s with the same value: the screen's registers may be set up again after a sleep */
   if (percent != sent || ++since >= 8) {
      int err = sysctlbyname("hw.herolte_brightness", NULL, NULL, &percent, sizeof(percent));
      if (percent != sent && logged < 20) {
         logged++;
         herodrm_log("herosb: brightness %d%%: %s", percent, err ? "refused" : "set");
      }
      sent = percent;
      since = 0;
   }
   dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 4), dispatch_get_main_queue(), NULL, brightness_tick);
}

__attribute__((constructor)) static void
herosb_start(void)
{
   int bright = 0;
   size_t bright_size = sizeof(bright);
   if (sysctlbyname("hw.herolte_brightness", &bright, &bright_size, NULL, 0) == 0 && bright >= 0)
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, brightness_tick);
   int torch = 0;
   size_t size = sizeof(torch);
   if (sysctlbyname("hw.herolte_torch", &torch, &size, NULL, 0) == 0 && torch >= 0)
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, hook_torch);
   if (access(DROP_DIR "fastcharge.off", F_OK) != 0)
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, name_fast_charge);
   if (access(DROP_DIR "fps.off", F_OK) != 0) {
      raise_frame_rates();
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, report_ranges);
   }
   if (access(DROP_DIR "gestures.off", F_OK) != 0)
      ask_for_gestures();
   if (access(DROP_DIR "wallpaper.off", F_OK) == 0)
      return;
   dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, look_at_windows);
}
