#include "tr_drop_target_x11.h"
#include "capture/tr_capture_x11_virtual.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

Display *tr_dnd_x11_open(const char *output) {
    Display *d = tr_x11_open_display(output);
    if (d && !tr_x11_error_trap_begin(d)) {
        tr_x11_close_display(d);
        return NULL;
    }
    return d;
}

void tr_dnd_x11_close(Display *d) {
    if (d) {
        tr_x11_error_trap_end(d);
        tr_x11_close_display(d);
    }
}

static XRRMonitorInfo *monitors(Display *d, int *count) {
    int major = 1, minor = 5, event, error;
    *count = 0;
    if (!XRRQueryExtension(d, &event, &error) ||
        !XRRQueryVersion(d, &major, &minor) ||
        major < 1 || (major == 1 && minor < 5)) return NULL;
    return XRRGetMonitors(d, DefaultRootWindow(d), True, count);
}

int tr_dnd_x11_output(Display *d, const char *name,
                      int *x, int *y, int *w, int *h,
                      char *selected, size_t cap) {
    if (tr_x11_virtual_id(name)) {
        XWindowAttributes a;
        if (!XGetWindowAttributes(d, DefaultRootWindow(d), &a)) return -1;
        *x = *y = 0; *w = a.width; *h = a.height;
        if (selected && cap) snprintf(selected, cap, "%s", name);
        return a.width > 0 && a.height > 0 ? 0 : -1;
    }
    int count = 0, pick = -1;
    XRRMonitorInfo *ms = monitors(d, &count);
    /* Xvfb and some single-output X servers expose a synthetic RandR monitor
     * whose geometry can lag the screen framebuffer. The default output is
     * the screen in this case; named physical monitors still use RandR. */
    if ((!name || !name[0]) && count == 1) {
        XWindowAttributes a;
        if (XGetWindowAttributes(d, DefaultRootWindow(d), &a) &&
            a.width > 0 && a.height > 0) {
            *x = *y = 0; *w = a.width; *h = a.height;
            if (selected && cap) {
                char fallback[64];
                snprintf(fallback, sizeof(fallback), "x11-screen-%d", DefaultScreen(d));
                snprintf(selected, cap, "%s", fallback);
            }
            XRRFreeMonitors(ms);
            return 0;
        }
    }
    for (int i = 0; ms && i < count; i++) {
        if (ms[i].width <= 0 || ms[i].height <= 0) continue;
        char *n = XGetAtomName(d, ms[i].name);
        bool match = name && name[0] && n && !strcmp(name, n);
        if (match || ((!name || !name[0]) && (pick < 0 || ms[i].primary))) pick = i;
        if (n) XFree(n);
        if (match) break;
    }
    int rc = -1;
    if (pick >= 0) {
        *x = ms[pick].x; *y = ms[pick].y;
        *w = ms[pick].width; *h = ms[pick].height;
        char *n = XGetAtomName(d, ms[pick].name);
        if (selected && cap) snprintf(selected, cap, "%s", n ? n : "x11-monitor");
        if (n) XFree(n);
        rc = 0;
    } else if (!count) {
        char fallback[64];
        snprintf(fallback, sizeof(fallback), "x11-screen-%d", DefaultScreen(d));
        XWindowAttributes a;
        if ((!name || !name[0] || !strcmp(name, fallback)) &&
            XGetWindowAttributes(d, DefaultRootWindow(d), &a)) {
            *x = *y = 0; *w = a.width; *h = a.height;
            if (selected && cap) snprintf(selected, cap, "%s", fallback);
            rc = (a.width > 0 && a.height > 0) ? 0 : -1;
        }
    }
    if (ms) XRRFreeMonitors(ms);
    return rc;
}

unsigned long tr_dnd_x11_property(Display *d, Window w, Atom prop, Atom type) {
    Atom actual = None;
    int format = 0;
    unsigned long count = 0, after = 0, value = 0;
    unsigned char *data = NULL;
    if (prop != None &&
        XGetWindowProperty(d, w, prop, 0, 1, False, type,
                           &actual, &format, &count, &after, &data) == Success &&
        actual == type && format == 32 && count && data) value = *(unsigned long *)data;
    if (data) XFree(data);
    return value;
}

static size_t text_property(Display *d, Window w, Atom atom, char *out, size_t cap) {
    Atom actual = None;
    int format = 0;
    unsigned long count = 0, after = 0;
    unsigned char *data = NULL;
    size_t len = 0;
    if (atom != None && cap > 0 &&
        XGetWindowProperty(d, w, atom, 0, (long)((cap + 3) / 4), False, AnyPropertyType,
                           &actual, &format, &count, &after, &data) == Success &&
        actual != None && format == 8 && data) {
        len = count < cap - 1 ? count : cap - 1;
        memcpy(out, data, len);
    }
    if (cap) out[len] = '\0';
    if (data) XFree(data);
    return len;
}

Window tr_dnd_x11_hit(Display *d, int x, int y, Window *client) {
    Window root = DefaultRootWindow(d), current = root;
    Window aware = None, app = None, top = None;
    Atom xdnd = XInternAtom(d, "XdndAware", False);
    Atom wm_state = XInternAtom(d, "WM_STATE", False);
    /* XTranslateCoordinates uses the actual stacking and input shape. No
     * pointer warp, focus change, or synthetic button is needed for probing. */
    for (int depth = 0; depth < 64; depth++) {
        int local_x, local_y;
        Window child = None;
        if (!XTranslateCoordinates(d, root, current, x, y, &local_x, &local_y, &child) ||
            child == None || child == current) break;
        current = child;
        XWindowAttributes a;
        if (!XGetWindowAttributes(d, current, &a) || a.map_state != IsViewable) break;
        if (!top) top = current;
        char cls[256];
        if (text_property(d, current, XA_WM_CLASS, cls, sizeof(cls)) ||
            tr_dnd_x11_property(d, current, wm_state, wm_state)) app = current;
        unsigned long version = tr_dnd_x11_property(d, current, xdnd, XA_ATOM);
        if (version >= 3) aware = current;
    }
    if (client) *client = app ? app : top;
    return aware;
}

static const char *file_manager_name(const char *cls) {
    static const struct { const char *cls, *label; } apps[] = {
        {"thunar", "Thunar"}, {"nautilus", "Files"}, {"org.gnome.Nautilus", "Files"},
        {"nemo", "Nemo"}, {"dolphin", "Dolphin"}, {"org.kde.dolphin", "Dolphin"},
        {"pcmanfm", "PCManFM"}, {"pcmanfm-qt", "PCManFM"}, {"xfdesktop", "Desktop"},
    };
    for (size_t i = 0; i < sizeof(apps) / sizeof(apps[0]); i++)
        if (!strcasecmp(cls, apps[i].cls)) return apps[i].label;
    return NULL;
}

int tr_drop_target_x11_probe(double nx, double ny, const char *output, tr_drop_target_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!isfinite(nx)) nx = 0;
    if (!isfinite(ny)) ny = 0;
    nx = fmin(1, fmax(0, nx)); ny = fmin(1, fmax(0, ny));
    Display *d = tr_dnd_x11_open(output);
    if (!d) return -1;
    int ox, oy, width, height;
    if (tr_dnd_x11_output(d, output, &ox, &oy, &width, &height, NULL, 0)) {
        tr_dnd_x11_close(d);
        return -1;
    }
    int x = ox + (int)llround(nx * (width - 1));
    int y = oy + (int)llround(ny * (height - 1));
    Window app = None;
    Window target = tr_dnd_x11_hit(d, x, y, &app);
    if (!app) app = target;
    if (app) {
        char cls[256], title[256];
        size_t len = text_property(d, app, XA_WM_CLASS, cls, sizeof(cls));
        /* WM_CLASS is two NUL-terminated strings: instance, then class. */
        size_t first = strnlen(cls, len);
        const char *class_name = first + 1 < len ? cls + first + 1 : cls;
        const char *label = file_manager_name(class_name);
        text_property(d, app, XInternAtom(d, "_NET_WM_NAME", False), title, sizeof(title));
        if (!title[0]) text_property(d, app, XA_WM_NAME, title, sizeof(title));
        out->kind = TR_DROP_KIND_APP;
        snprintf(out->app_name, sizeof(out->app_name), "%s", class_name);
        snprintf(out->label, sizeof(out->label), "%s", label ? label :
                 (title[0] ? title : (class_name[0] ? class_name : "Window")));
        Window tracked = target ? target : app;
        XWindowAttributes a;
        Window child;
        int wx, wy;
        if (XGetWindowAttributes(d, tracked, &a) &&
            XTranslateCoordinates(d, tracked, DefaultRootWindow(d), 0, 0, &wx, &wy, &child) &&
            x >= wx && y >= wy && x < wx + a.width && y < wy + a.height) {
            out->track_window = true;
            if (tr_x11_virtual_id(output))
                snprintf(out->window_id, sizeof(out->window_id), "%s/%lx", output, (unsigned long)tracked);
            else
                snprintf(out->window_id, sizeof(out->window_id), "%lx", (unsigned long)tracked);
            out->rel_x = x - wx; out->rel_y = y - wy;
            out->win_w = a.width; out->win_h = a.height;
        }
    }
    tr_dnd_x11_close(d);
    return 0;
}

static int point_output(Display *d, int px, int py, int *ox, int *oy, int *w, int *h,
                        char *name, size_t cap) {
    int count = 0, rc = -1;
    XRRMonitorInfo *ms = monitors(d, &count);
    for (int i = 0; ms && i < count; i++) {
        if (px < ms[i].x || py < ms[i].y || px >= ms[i].x + ms[i].width ||
            py >= ms[i].y + ms[i].height) continue;
        *ox = ms[i].x; *oy = ms[i].y; *w = ms[i].width; *h = ms[i].height;
        char *n = XGetAtomName(d, ms[i].name);
        if (name && cap) snprintf(name, cap, "%s", n ? n : "x11-monitor");
        if (n) XFree(n);
        rc = 0;
        break;
    }
    if (ms) XRRFreeMonitors(ms);
    if (!count) rc = tr_dnd_x11_output(d, NULL, ox, oy, w, h, name, cap);
    return rc;
}

int tr_drop_target_x11_resolve(const char *id, int rx, int ry, int ow, int oh,
                               double *nx, double *ny, char *output, size_t cap) {
    if (!id || !id[0] || !nx || !ny || ow <= 0 || oh <= 0 ||
        rx < 0 || ry < 0 || rx >= ow || ry >= oh) return -1;
    char routed_output[64] = {0};
    const char *slash = strchr(id, '/');
    if (slash) {
        size_t n = (size_t)(slash - id);
        if (!n || n >= sizeof(routed_output)) return -1;
        memcpy(routed_output, id, n);
        if (!tr_x11_virtual_id(routed_output)) return -1;
        id = slash + 1;
        if (!id[0]) return -1;
    }
    for (const char *p = id; *p; p++)
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
              (*p >= 'A' && *p <= 'F'))) return -1;
    char *end;
    errno = 0;
    unsigned long xid = strtoul(id, &end, 16);
    if (errno || *end || !xid || xid > UINT32_MAX) return -1;
    Display *d = tr_dnd_x11_open(routed_output);
    if (!d) return -1;
    Window w = (Window)xid, child = None;
    XWindowAttributes a;
    int x, y, rc = -1;
    if (XGetWindowAttributes(d, w, &a) && a.map_state == IsViewable &&
        a.width == ow && a.height == oh &&
        XTranslateCoordinates(d, w, DefaultRootWindow(d), 0, 0, &x, &y, &child)) {
        int px = x + rx, py = y + ry;
        Window app = None, hit = tr_dnd_x11_hit(d, px, py, &app);
        if (hit == w || (!hit && app == w)) {
            int ox, oy, mw, mh;
            int geometry = routed_output[0] ?
                tr_dnd_x11_output(d, routed_output, &ox, &oy, &mw, &mh, output, cap) :
                point_output(d, px, py, &ox, &oy, &mw, &mh, output, cap);
            if (!geometry && mw > 1 && mh > 1) {
                *nx = (double)(px - ox) / (mw - 1);
                *ny = (double)(py - oy) / (mh - 1);
                rc = 0;
            }
        }
    }
    tr_dnd_x11_close(d);
    return rc;
}
