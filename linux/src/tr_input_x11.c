#include "tr_input_x11.h"
#include "capture/tr_capture_x11_virtual.h"

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/scrnsaver.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

struct tr_input_x11 {
    Display *display;
    pthread_mutex_t lock;
    char output[64];
    int screen;
    Window root;
    int origin_x, origin_y, geometry_width, geometry_height;
    uint64_t geometry_checked_ms;
    bool geometry_valid;
    bool keys[256];
    unsigned buttons;
    double wheel_x, wheel_y;
    bool idle_inhibit_supported;
    bool idle_inhibited;
};

static pthread_once_t x11_once = PTHREAD_ONCE_INIT;
static void init_x11(void) { (void)XInitThreads(); }

static uint64_t input_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

/* Keep RandR monitor geometry off the per-move hot path. Refresh at most
 * once a second while the display remains connected. */
static void refresh_geometry_locked(tr_input_x11_t *in) {
    Display *d = in->display;
    in->geometry_valid = false;
    in->geometry_checked_ms = input_monotonic_ms();
    if (!d) return;
    XWindowAttributes attr;
    if (!XGetWindowAttributes(d, in->root, &attr)) return;
    int ox = 0, oy = 0, width = attr.width, height = attr.height;
    int rr_event, rr_error, major = 1, minor = 5;
    if (XRRQueryExtension(d, &rr_event, &rr_error) &&
        XRRQueryVersion(d, &major, &minor) &&
        (major > 1 || (major == 1 && minor >= 5))) {
        /* Match capture's RandR 1.5 monitor names (not connector names). */
        int count = 0;
        XRRMonitorInfo *monitors = XRRGetMonitors(d, in->root, True, &count);
        /* A single RandR monitor is the full X screen for default routing.
         * Use root dimensions to avoid stale synthetic monitor geometry on
         * Xvfb and single-output X servers. */
        if (!in->output[0] && count == 1) {
            width = attr.width;
            height = attr.height;
        }
        int selected = -1;
        for (int i = 0; monitors && i < count; ++i) {
            if (monitors[i].width <= 0 || monitors[i].height <= 0) continue;
            char *name = XGetAtomName(d, monitors[i].name);
            if (in->output[0]) {
                if (name && strcmp(in->output, name) == 0) selected = i;
            } else if (selected < 0 || monitors[i].primary) {
                selected = i;
            }
            if (name) XFree(name);
        }
        if (selected >= 0 && (in->output[0] || count != 1)) {
            ox = monitors[selected].x; oy = monitors[selected].y;
            width = monitors[selected].width; height = monitors[selected].height;
        }
        if (monitors) XRRFreeMonitors(monitors);
    }
    in->origin_x = ox;
    in->origin_y = oy;
    in->geometry_width = width;
    in->geometry_height = height;
    in->geometry_valid = width > 0 && height > 0;
}

tr_input_x11_t *tr_input_x11_create(const char *output) {
    pthread_once(&x11_once, init_x11);
    /* Xlib connections are private and every operation is serialized. */
    tr_input_x11_t *in = calloc(1, sizeof(*in));
    if (!in) return NULL;
    if (pthread_mutex_init(&in->lock, NULL) != 0) { free(in); return NULL; }
    in->display = tr_x11_open_display(output);
    int event, error, major, minor;
    if (!in->display) {
        if (tr_x11_virtual_id(output)) {
            snprintf(in->output, sizeof(in->output), "%s", output);
            return in; /* Inert object; never fall back to the primary desktop. */
        }
        pthread_mutex_destroy(&in->lock);
        free(in);
        return NULL;
    }
    if (!XTestQueryExtension(in->display, &event, &error, &major, &minor)) {
        tr_x11_close_display(in->display);
        pthread_mutex_destroy(&in->lock);
        free(in);
        return NULL;
    }
    /* Suspend is client-scoped (and released by XCloseDisplay), since 1.1. */
    in->idle_inhibit_supported =
        XScreenSaverQueryExtension(in->display, &event, &error) &&
        XScreenSaverQueryVersion(in->display, &major, &minor) &&
        (major > 1 || (major == 1 && minor >= 1));
    in->screen = DefaultScreen(in->display);
    in->root = RootWindow(in->display, in->screen);
    snprintf(in->output, sizeof(in->output), "%s", output ? output : "");
    refresh_geometry_locked(in);
    return in;
}

static void key_locked(tr_input_x11_t *in, unsigned key, bool down) {
    if (key < 8 || key > 255) return;
    XTestFakeKeyEvent(in->display, key, down, CurrentTime);
    in->keys[key] = down;
}

static void release_locked(tr_input_x11_t *in) {
    if (!in->display) return;
    for (unsigned key = 8; key < 256; ++key)
        if (in->keys[key]) key_locked(in, key, false);
    for (unsigned button = 1; button <= 9; ++button)
        if (in->buttons & (1u << button))
            XTestFakeButtonEvent(in->display, button, False, CurrentTime);
    in->buttons = 0;
    in->wheel_x = in->wheel_y = 0;
    XFlush(in->display);
}

void tr_input_x11_release_all(tr_input_x11_t *in) {
    pthread_mutex_lock(&in->lock);
    release_locked(in);
    pthread_mutex_unlock(&in->lock);
}

void tr_input_x11_set_output(tr_input_x11_t *in, const char *output) {
    const char *target = output ? output : "";
    pthread_mutex_lock(&in->lock);
    if (strcmp(in->output, target) != 0) {
        Display *next = tr_x11_open_display(target);
        int event, error, major, minor;
        bool inhibit = in->idle_inhibited;
        release_locked(in);
        if (in->display) {
            if (inhibit) XScreenSaverSuspend(in->display, False);
            tr_x11_close_display(in->display);
        }
        in->display = NULL;
        in->idle_inhibited = in->idle_inhibit_supported = false;
        in->geometry_valid = false;
        snprintf(in->output, sizeof(in->output), "%s", target);
        if (next && XTestQueryExtension(next, &event, &error, &major, &minor)) {
            in->display = next;
            in->screen = DefaultScreen(next);
            in->root = RootWindow(next, in->screen);
            in->idle_inhibit_supported =
                XScreenSaverQueryExtension(next, &event, &error) &&
                XScreenSaverQueryVersion(next, &major, &minor) &&
                (major > 1 || (major == 1 && minor >= 1));
            in->idle_inhibited = inhibit && in->idle_inhibit_supported;
            if (in->idle_inhibited) XScreenSaverSuspend(next, True);
            refresh_geometry_locked(in);
            XFlush(next);
        } else if (next) {
            tr_x11_close_display(next);
        }
    }
    pthread_mutex_unlock(&in->lock);
}

void tr_input_x11_set_idle_inhibit(tr_input_x11_t *in, bool active) {
    pthread_mutex_lock(&in->lock);
    if (in->display && in->idle_inhibit_supported && in->idle_inhibited != active) {
        XScreenSaverSuspend(in->display, active ? True : False);
        XFlush(in->display);
        in->idle_inhibited = active;
    }
    pthread_mutex_unlock(&in->lock);
}

void tr_input_x11_destroy(tr_input_x11_t *in) {
    tr_input_x11_release_all(in);
    tr_input_x11_set_idle_inhibit(in, false);
    tr_x11_close_display(in->display);
    pthread_mutex_destroy(&in->lock);
    free(in);
}

void tr_input_x11_move(tr_input_x11_t *in, double x, double y) {
    if (!isfinite(x)) x = 0;
    if (!isfinite(y)) y = 0;
    x = fmin(1, fmax(0, x));
    y = fmin(1, fmax(0, y));
    pthread_mutex_lock(&in->lock);
    Display *d = in->display;
    if (!d) { pthread_mutex_unlock(&in->lock); return; }
    uint64_t now = input_monotonic_ms();
    if (!in->geometry_valid || now - in->geometry_checked_ms >= 1000ULL)
        refresh_geometry_locked(in);
    if (in->geometry_valid) {
        XTestFakeMotionEvent(d, in->screen,
                             in->origin_x + (int)lround(x * (in->geometry_width - 1)),
                             in->origin_y + (int)lround(y * (in->geometry_height - 1)),
                             CurrentTime);
        XFlush(d);
    }
    pthread_mutex_unlock(&in->lock);
}

void tr_input_x11_button(tr_input_x11_t *in, uint32_t button, bool down) {
    static const unsigned map[] = {1, 2, 3, 8, 9};
    if (button >= sizeof(map) / sizeof(map[0])) return;
    pthread_mutex_lock(&in->lock);
    if (!in->display) { pthread_mutex_unlock(&in->lock); return; }
    unsigned b = map[button];
    if (down) in->buttons |= 1u << b;
    else in->buttons &= ~(1u << b);
    XTestFakeButtonEvent(in->display, b, down, CurrentTime);
    XFlush(in->display);
    pthread_mutex_unlock(&in->lock);
}

static void wheel_locked(tr_input_x11_t *in, double *acc, double delta,
                         unsigned negative, unsigned positive) {
    if (!isfinite(delta)) return;
    /* DOM delta pixels: accumulate high-resolution trackpad events. */
    *acc += fmin(10000, fmax(-10000, delta)) / 40.0;
    while (fabs(*acc) >= 1) {
        unsigned button = *acc > 0 ? positive : negative;
        XTestFakeButtonEvent(in->display, button, True, CurrentTime);
        XTestFakeButtonEvent(in->display, button, False, CurrentTime);
        *acc += *acc > 0 ? -1 : 1;
    }
}

void tr_input_x11_wheel(tr_input_x11_t *in, double dx, double dy) {
    pthread_mutex_lock(&in->lock);
    if (!in->display) { pthread_mutex_unlock(&in->lock); return; }
    wheel_locked(in, &in->wheel_y, dy, 4, 5);
    wheel_locked(in, &in->wheel_x, dx, 6, 7);
    XFlush(in->display);
    pthread_mutex_unlock(&in->lock);
}

void tr_input_x11_key(tr_input_x11_t *in, uint32_t evdev, bool down, uint8_t mods) {
    /* Xorg's evdev keyboard uses the Linux physical keycode plus eight. */
    if (!evdev || evdev > 247) return;
    static const unsigned left[] = {42, 29, 56, 125};
    static const unsigned right[] = {54, 97, 100, 126};
    bool modifier = false;
    for (unsigned i = 0; i < 4; ++i)
        if (evdev == left[i] || evdev == right[i]) modifier = true;
    pthread_mutex_lock(&in->lock);
    if (!in->display) { pthread_mutex_unlock(&in->lock); return; }
    if (!modifier) {
        for (unsigned i = 0; i < 4; ++i) {
            bool want = (mods & (1u << i)) != 0;
            if (want && !in->keys[left[i] + 8] && !in->keys[right[i] + 8])
                key_locked(in, left[i] + 8, true);
            if (!want) {
                if (in->keys[left[i] + 8]) key_locked(in, left[i] + 8, false);
                if (in->keys[right[i] + 8]) key_locked(in, right[i] + 8, false);
            }
        }
    }
    key_locked(in, evdev + 8, down);
    XFlush(in->display);
    pthread_mutex_unlock(&in->lock);
}
