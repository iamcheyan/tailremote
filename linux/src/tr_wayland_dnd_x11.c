#include "tr_drop_target_x11.h"
#include "tr_wayland_dnd.h"
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define X11_DND_MAX_URI_BYTES (1024u * 1024u)
#define X11_DND_TIMEOUT_MS 1800
#define X11_DND_VERSION 5

static pthread_mutex_t dnd_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
static bool valid_uri_list(const char *s, size_t n) {
    if (!s || !n || n > X11_DND_MAX_URI_BYTES || memchr(s, '\0', n)) return false;
    size_t i = 0; bool any = false;
    while (i < n) {
        size_t start = i;
        while (i < n && s[i] != '\n' && s[i] != '\r') {
            unsigned char c = (unsigned char)s[i++];
            if (c < 0x20 || c == 0x7f) return false;
        }
        size_t len = i - start;
        if (len) {
            if (len < 8 || memcmp(s + start, "file:///", 8)) return false;
            any = true;
        }
        if (i < n && s[i] == '\r') i++;
        if (i < n && s[i] == '\n') i++;
    }
    return any;
}
static void send_client(Display *d, Window to, Atom type, long a, long b, long c, long e, long f) {
    XEvent ev = {0};
    ev.xclient.type = ClientMessage; ev.xclient.display = d; ev.xclient.window = to;
    ev.xclient.message_type = type; ev.xclient.format = 32;
    ev.xclient.data.l[0] = a; ev.xclient.data.l[1] = b; ev.xclient.data.l[2] = c;
    ev.xclient.data.l[3] = e; ev.xclient.data.l[4] = f;
    XSendEvent(d, to, False, NoEventMask, &ev);
}
static Time server_time(Display *d, Window w) {
    Atom prop = XInternAtom(d, "_TAILREMOTE_DND_TIME", False);
    unsigned char value = 0;
    XChangeProperty(d, w, prop, XA_INTEGER, 8, PropModeReplace, &value, 1);
    XFlush(d);
    uint64_t deadline = now_ms() + 300;
    while (now_ms() < deadline) {
        XEvent ev;
        if (XCheckTypedWindowEvent(d, w, PropertyNotify, &ev) &&
            ev.xproperty.atom == prop) return ev.xproperty.time;
        struct pollfd pfd = {.fd = ConnectionNumber(d), .events = POLLIN};
        int pr = poll(&pfd, 1, 20);
        if (pr < 0 && errno != EINTR) break;
        if (pr > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) break;
    }
    return CurrentTime;
}

static void answer_selection(Display *d, XSelectionRequestEvent *req,
                             Atom uri, Atom targets, Atom timestamp, Time time,
                             const char *data, size_t len) {
    XSelectionEvent answer = {0};
    answer.type = SelectionNotify; answer.display = d; answer.requestor = req->requestor;
    answer.selection = req->selection; answer.target = req->target;
    answer.time = req->time; answer.property = None;
    Atom prop = req->property == None ? req->target : req->property;
    if (req->selection == XInternAtom(d, "XdndSelection", False)) {
        if (req->target == uri) {
            XChangeProperty(d, req->requestor, prop, uri, 8, PropModeReplace,
                            (const unsigned char *)data, (int)len);
            answer.property = prop;
        } else if (req->target == targets) {
            Atom offered[] = {targets, uri, timestamp};
            XChangeProperty(d, req->requestor, prop, XA_ATOM, 32,
                            PropModeReplace, (unsigned char *)offered, 3);
            answer.property = prop;
        } else if (req->target == timestamp) {
            unsigned long t = time;
            XChangeProperty(d, req->requestor, prop, XA_INTEGER, 32,
                            PropModeReplace, (unsigned char *)&t, 1);
            answer.property = prop;
        }
    }
    XSendEvent(d, req->requestor, False, 0, (XEvent *)&answer);
    XFlush(d);
}

tr_wl_dnd_result_t tr_x11_dnd_drop(double nx, double ny, const char *display_id,
                                    const char *uri_list, size_t uri_len) {
    if (!valid_uri_list(uri_list, uri_len)) return TR_WL_DND_UNAVAILABLE;
    if (!isfinite(nx)) nx = .5;
    if (!isfinite(ny)) ny = .5;
    nx = fmin(1, fmax(0, nx)); ny = fmin(1, fmax(0, ny));
    pthread_mutex_lock(&dnd_lock);
    Display *d = tr_dnd_x11_open(display_id);
    if (!d) { pthread_mutex_unlock(&dnd_lock); return TR_WL_DND_UNAVAILABLE; }
    /* URI metadata only; oversized lists fall back instead of requiring INCR. */
    long max_request = XMaxRequestSize(d);
    if (max_request < 64 || uri_len > (size_t)(max_request - 64) * 4) goto unavailable;
    int ox, oy, w, h; char selected[64] = {0};
    if (tr_dnd_x11_output(d, display_id, &ox, &oy, &w, &h, selected, sizeof(selected))) goto unavailable;
    int x = ox + (int)llround(nx * (w - 1)), y = oy + (int)llround(ny * (h - 1));
    Window app = None, target = tr_dnd_x11_hit(d, x, y, &app);
    if (target == None || app == None) goto unavailable;
    unsigned long version = tr_dnd_x11_property(d, target,
        XInternAtom(d, "XdndAware", False), XA_ATOM);
    if (version < 3) goto unavailable;
    if (version > X11_DND_VERSION) version = X11_DND_VERSION;
    Window source = XCreateSimpleWindow(d, DefaultRootWindow(d), -10, -10, 1, 1, 0, 0, 0);
    if (source == None) goto unavailable;
    XSelectInput(d, source, PropertyChangeMask);
    Atom selection = XInternAtom(d, "XdndSelection", False);
    Atom uri = XInternAtom(d, "text/uri-list", False);
    Atom targets = XInternAtom(d, "TARGETS", False);
    Atom timestamp = XInternAtom(d, "TIMESTAMP", False);
    Atom enter = XInternAtom(d, "XdndEnter", False);
    Atom position = XInternAtom(d, "XdndPosition", False);
    Atom drop = XInternAtom(d, "XdndDrop", False);
    Atom leave = XInternAtom(d, "XdndLeave", False);
    Atom status = XInternAtom(d, "XdndStatus", False);
    Atom finished = XInternAtom(d, "XdndFinished", False);
    Atom action = XInternAtom(d, "XdndActionCopy", False);
    unsigned long source_version = X11_DND_VERSION;
    XChangeProperty(d, source, XInternAtom(d, "XdndAware", False), XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)&source_version, 1);
    XChangeProperty(d, source, XInternAtom(d, "XdndActionList", False), XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)&action, 1);
    Time time = server_time(d, source);
    if (time == CurrentTime) { XDestroyWindow(d, source); goto unavailable; }
    /* Do not cancel another native drag already in progress. */
    if (XGetSelectionOwner(d, selection) != None) { XDestroyWindow(d, source); goto unavailable; }
    XSetSelectionOwner(d, selection, source, time);
    XSync(d, False);
    if (XGetSelectionOwner(d, selection) != source) { XDestroyWindow(d, source); goto unavailable; }
    send_client(d, target, enter, (long)source, (long)(version << 24), (long)uri, 0, 0);
    send_client(d, target, position, (long)source, 0,
                (long)(((uint32_t)(uint16_t)x << 16) | (uint16_t)y),
                (long)time, (long)action);
    XFlush(d);

    uint64_t deadline = now_ms() + X11_DND_TIMEOUT_MS;
    uint64_t next_position = now_ms() + 80;
    bool accepted = false, dropped = false, served = false, completed = false;
    tr_wl_dnd_result_t result = TR_WL_DND_UNAVAILABLE;
    int fd = ConnectionNumber(d);
    while (now_ms() < deadline && !completed) {
        while (now_ms() < deadline && XPending(d)) {
            XEvent ev; XNextEvent(d, &ev);
            if (ev.type == SelectionRequest) {
                answer_selection(d, &ev.xselectionrequest, uri, targets, timestamp, time, uri_list, uri_len);
                if (ev.xselectionrequest.target == uri &&
                    ev.xselectionrequest.selection == selection) served = true;
            } else if (ev.type == ClientMessage && ev.xclient.message_type == status &&
                       ev.xclient.window == source && ev.xclient.format == 32 &&
                       (Window)ev.xclient.data.l[0] == target) {
                if (dropped) continue;
                accepted = (ev.xclient.data.l[1] & 1) &&
                           ((Atom)ev.xclient.data.l[4] == action);
                if (!accepted) {
                    /* GTK may first reject while asynchronously requesting the
                     * URI list, then send another status after inspecting it. */
                    result = TR_WL_DND_REJECTED;
                    continue;
                }
                send_client(d, target, drop, (long)source, 0, (long)time, 0, 0);
                XFlush(d); dropped = true;
            } else if (ev.type == ClientMessage && ev.xclient.message_type == finished &&
                       ev.xclient.window == source && ev.xclient.format == 32 &&
                       (Window)ev.xclient.data.l[0] == target) {
                bool ok = dropped && served && (version < 5 || ev.xclient.data.l[1] != 0);
                result = ok ? TR_WL_DND_OK : TR_WL_DND_REJECTED;
                completed = true;
            } else if (ev.type == SelectionClear && ev.xselectionclear.selection == selection) {
                /* Source ownership can be taken only after URI data was served. */
                if (dropped && served) { result = TR_WL_DND_PENDING; completed = true; }
            }
        }
        if (completed) break;
        uint64_t now = now_ms();
        if (!dropped && now >= next_position) {
            send_client(d, target, position, (long)source, 0,
                (long)(((uint32_t)(uint16_t)x << 16) | (uint16_t)y),
                (long)time, (long)action);
            XFlush(d);
            next_position = now + 80;
        }
        int timeout = (int)(deadline > now ? deadline - now : 0);
        if (!dropped && timeout > 80) timeout = 80;
        if (timeout < 0) timeout = 0;
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        int pr = poll(&pfd, 1, timeout);
        if (pr < 0 && errno == EINTR) continue;
        if (pr < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) break;
    }
    if (!completed && accepted && dropped && served) result = TR_WL_DND_PENDING;
    if (!dropped) send_client(d, target, leave, (long)source, 0, 0, 0, 0);
    if (XGetSelectionOwner(d, selection) == source)
        XSetSelectionOwner(d, selection, None, CurrentTime);
    XDestroyWindow(d, source);
    XSync(d, False);
    tr_dnd_x11_close(d);
    pthread_mutex_unlock(&dnd_lock);
    return result;

unavailable:
    tr_dnd_x11_close(d);
    pthread_mutex_unlock(&dnd_lock);
    return TR_WL_DND_UNAVAILABLE;
}
