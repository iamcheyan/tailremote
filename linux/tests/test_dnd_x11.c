/* Synthetic XDND receiver on isolated Xvfb; no input is injected. */
#include "tr_wayland_dnd.h"
#include "tr_drop_target_x11.h"
#include "tr_capture.h"
#include "capture/tr_capture_x11_virtual.h"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char payload[] = "file:///tmp/tailremote%20one.txt\r\nfile:///tmp/second.txt\r\n";
static Window target;
static int receiver_ok;
static int reject_drop;
static void *receiver(void *arg) {
    Display *d = arg;
    Atom enter = XInternAtom(d, "XdndEnter", False);
    Atom position = XInternAtom(d, "XdndPosition", False);
    Atom drop = XInternAtom(d, "XdndDrop", False);
    Atom status = XInternAtom(d, "XdndStatus", False);
    Atom leave = XInternAtom(d, "XdndLeave", False);
    Atom finished = XInternAtom(d, "XdndFinished", False);
    Atom selection = XInternAtom(d, "XdndSelection", False);
    Atom uri = XInternAtom(d, "text/uri-list", False);
    Atom action = XInternAtom(d, "XdndActionCopy", False);
    Atom property = XInternAtom(d, "TAILREMOTE_TEST_URI", False);
    Window source = None;
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == SelectionNotify) {
            assert(e.xselection.property == property);
            Atom type;
            int format;
            unsigned long n, after;
            unsigned char *data = NULL;
            assert(XGetWindowProperty(d, target, property, 0, 4096, True, uri,
                        &type, &format, &n, &after, &data) == Success);
            assert(type == uri && format == 8 && n == sizeof(payload) - 1);
            assert(memcmp(data, payload, n) == 0);
            XFree(data);
            XEvent r = {0};
            r.xclient.type = ClientMessage; r.xclient.display = d;
            r.xclient.window = source; r.xclient.message_type = finished;
            r.xclient.format = 32; r.xclient.data.l[0] = (long)target;
            r.xclient.data.l[1] = 1; r.xclient.data.l[2] = (long)action;
            XSendEvent(d, source, False, NoEventMask, &r);
            XFlush(d);
            receiver_ok = 1;
            return NULL;
        }
        if (e.type != ClientMessage) continue;
        if (e.xclient.message_type == enter) {
            source = (Window)e.xclient.data.l[0];
            assert((e.xclient.data.l[1] >> 24) >= 3);
            assert((Atom)e.xclient.data.l[2] == uri);
        } else if (e.xclient.message_type == position) {
            assert(source);
            unsigned long xy = (unsigned long)e.xclient.data.l[2];
            assert((xy >> 16 & 0xffff) == 320 && (xy & 0xffff) == 240);
            assert(e.xclient.data.l[3] != CurrentTime);
            XEvent r = {0};
            r.xclient.type = ClientMessage; r.xclient.display = d;
            r.xclient.window = source; r.xclient.message_type = status;
            r.xclient.format = 32; r.xclient.data.l[0] = (long)target;
            r.xclient.data.l[1] = !reject_drop;
            r.xclient.data.l[4] = reject_drop ? None : (long)action;
            XSendEvent(d, source, False, NoEventMask, &r);
            XFlush(d);
        } else if (e.xclient.message_type == drop) {
            assert(!reject_drop);
            assert(e.xclient.data.l[2] != CurrentTime);
            XConvertSelection(d, selection, uri, property, target, (Time)e.xclient.data.l[2]);
            XFlush(d);
        } else if (e.xclient.message_type == leave && reject_drop) {
            receiver_ok = 1;
            return NULL;
        }
    }
}

int main(int argc, char **argv) {
    assert(getenv("TAILREMOTE_TEST_X11"));
    if (argc == 2 && !strcmp(argv[1], "--probe")) {
        tr_drop_target_t hit;
        int rc = tr_drop_target_x11_probe(.5, .65, NULL, &hit);
        printf("Target probe: rc=%d kind=%d label=%s tracked=%d\n",
               rc, (int)hit.kind, hit.label, hit.track_window);
        return rc == 0 && hit.kind == TR_DROP_KIND_APP && hit.track_window &&
               !strcmp(hit.label, "Thunar") ? 0 : 1;
    }
    if (argc == 3 && !strcmp(argv[1], "--send")) {
        char uri[16384];
        size_t n = 7;
        memcpy(uri, "file://", n);
        for (const unsigned char *p = (const unsigned char *)argv[2]; *p; p++) {
            assert(n + 5 < sizeof(uri));
            if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                (*p >= '0' && *p <= '9') || strchr("/-_.~", *p)) uri[n++] = (char)*p;
            else n += (size_t)snprintf(uri + n, 4, "%%%02X", *p);
        }
        uri[n++] = '\r'; uri[n++] = '\n';
        tr_wl_dnd_result_t result = tr_wayland_dnd_drop(.5, .65, NULL, uri, n);
        printf("Native receiver result: %d\n", result);
        return result == TR_WL_DND_OK || result == TR_WL_DND_PENDING ? 0 : 1;
    }
    XInitThreads();
    Display *d = XOpenDisplay(NULL);
    assert(d);
    target = XCreateSimpleWindow(d, DefaultRootWindow(d), 30, 30, 500, 400, 0, 0, 0);
    unsigned long version = 5;
    XChangeProperty(d, target, XInternAtom(d, "XdndAware", False), XA_ATOM, 32,
                    PropModeReplace, (unsigned char *)&version, 1);
    XMapWindow(d, target); XSync(d, False);
    for (reject_drop = 0; reject_drop <= 1; reject_drop++) {
        pthread_t thread;
        receiver_ok = 0;
        assert(pthread_create(&thread, NULL, receiver, d) == 0);
        tr_wl_dnd_result_t result = tr_wayland_dnd_drop(.5, .5, NULL, payload, sizeof(payload)-1);
        assert(result == (reject_drop ? TR_WL_DND_REJECTED : TR_WL_DND_OK));
        pthread_join(thread, NULL);
        assert(receiver_ok);
        assert(XGetSelectionOwner(d, XInternAtom(d, "XdndSelection", False)) == None);
    }
    /* Valid target with no event loop must time out, not hang. */
    assert(tr_wayland_dnd_drop(.5, .5, NULL, payload, sizeof(payload)-1) == TR_WL_DND_UNAVAILABLE);
    XDeleteProperty(d, target, XInternAtom(d, "XdndAware", False)); XSync(d, False);
    assert(tr_wayland_dnd_drop(.5, .5, NULL, payload, sizeof(payload)-1) == TR_WL_DND_UNAVAILABLE);
    assert(tr_wayland_dnd_drop(.5, .5, NULL, "https://example.com/\r\n", 22) == TR_WL_DND_UNAVAILABLE);
    const char remote[] = "file://other-host/private.txt\r\n";
    assert(tr_wayland_dnd_drop(.5, .5, NULL, remote, sizeof(remote)-1) == TR_WL_DND_UNAVAILABLE);
    assert(tr_wayland_dnd_drop(.5, .5, NULL, "file:///tmp/a\0b", 15) == TR_WL_DND_UNAVAILABLE);
    XDestroyWindow(d, target); XCloseDisplay(d);
    if (tr_capture_x11_virtual_available()) {
        char id[64];
        assert(tr_capture_ensure_headless(640, 480, 30, 1, id, sizeof(id)) == 0);
        d = tr_x11_open_display(id);
        assert(d);
        XSetWindowAttributes attrs = {.override_redirect = True};
        target = XCreateWindow(d, DefaultRootWindow(d), 30, 30, 500, 400,
            0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect, &attrs);
        XChangeProperty(d, target, XInternAtom(d, "XdndAware", False), XA_ATOM, 32,
                        PropModeReplace, (unsigned char *)&version, 1);
        XMapRaised(d, target); XSync(d, False);
        tr_drop_target_t hit;
        assert(tr_drop_target_x11_probe(.5, .5, id, &hit) == 0 && hit.track_window);
        assert(strchr(hit.window_id, '/'));
        double nx, ny; char resolved[64];
        assert(tr_drop_target_x11_resolve(hit.window_id, hit.rel_x, hit.rel_y,
            hit.win_w, hit.win_h, &nx, &ny, resolved, sizeof(resolved)) == 0);
        assert(strcmp(resolved, id) == 0);
        reject_drop = 0; receiver_ok = 0;
        pthread_t thread;
        assert(pthread_create(&thread, NULL, receiver, d) == 0);
        assert(tr_wayland_dnd_drop(.5, .5, id, payload, sizeof(payload)-1) == TR_WL_DND_OK);
        pthread_join(thread, NULL);
        assert(receiver_ok);
        assert(tr_wayland_dnd_drop(.5, .5, "tailremote-xvfb-unowned",
            payload, sizeof(payload)-1) == TR_WL_DND_UNAVAILABLE);
        XDestroyWindow(d, target);
        tr_x11_close_display(d);
        assert(tr_capture_remove_headless(id) == 0);
    }
    puts("X11 XDND URI delivery, rejection, cleanup, timeout and virtual routing passed");
    return 0;
}
