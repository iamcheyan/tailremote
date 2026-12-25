#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "tr_x11_clipboard_watch.h"

#include "../capture/tr_capture_x11_virtual.h"
#include "tr_input.h"

#include <X11/Xatom.h>
#include <X11/extensions/Xfixes.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct tr_x11_clipboard_watch {
    Display *display;
    pthread_t thread;
    atomic_bool stop;
    Atom clipboard;
    int fixes_event_base;
    tr_x11_clipboard_changed_cb callback;
    void *userdata;
};

static uint64_t text_hash(const uint8_t *data, size_t len) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void publish_selection(tr_x11_clipboard_watch_t *watch, uint64_t *last_hash,
                              size_t *last_len) {
    char mime[128] = {0};
    uint8_t *data = NULL;
    size_t len = 0;
    if (tr_clipboard_read(mime, sizeof(mime), &data, &len) != 0 || !data) {
        free(data);
        return;
    }
    const bool text_mime = strncmp(mime, "text/", 5) == 0 || strcmp(mime, "UTF8_STRING") == 0;
    const bool image_mime = strcmp(mime, "image/png") == 0;
    if ((!text_mime && !image_mime) || len == 0 || len > 16u * 1024u * 1024u) {
        free(data);
        return;
    }
    uint64_t hash = text_hash(data, len);
    if (hash != *last_hash || len != *last_len) {
        *last_hash = hash;
        *last_len = len;
        watch->callback(mime, data, len, watch->userdata);
    }
    free(data);
}

static void *watch_thread(void *arg) {
    tr_x11_clipboard_watch_t *watch = (tr_x11_clipboard_watch_t *)arg;
    uint64_t last_hash = 0;
    size_t last_len = 0;
    const int fd = ConnectionNumber(watch->display);
    while (!atomic_load(&watch->stop)) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        int rc = poll(&pfd, 1, 500);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (rc == 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (!(pfd.revents & POLLIN)) continue;

        while (XPending(watch->display) > 0) {
            XEvent event;
            XNextEvent(watch->display, &event);
            if (event.type != watch->fixes_event_base + XFixesSelectionNotify) continue;
            XFixesSelectionNotifyEvent *selection = (XFixesSelectionNotifyEvent *)&event;
            if (selection->selection != watch->clipboard || selection->owner == None) continue;
            publish_selection(watch, &last_hash, &last_len);
        }
    }
    return NULL;
}

tr_x11_clipboard_watch_t *tr_x11_clipboard_watch_start(tr_x11_clipboard_changed_cb callback,
                                                       void *userdata) {
    if (!callback) return NULL;
    Display *display = tr_x11_open_display(NULL);
    if (!display) return NULL;

    int fixes_error_base = 0;
    int fixes_event_base = 0;
    if (!XFixesQueryExtension(display, &fixes_event_base, &fixes_error_base)) {
        tr_x11_close_display(display);
        return NULL;
    }

    tr_x11_clipboard_watch_t *watch = calloc(1, sizeof(*watch));
    if (!watch) {
        tr_x11_close_display(display);
        return NULL;
    }
    watch->display = display;
    watch->fixes_event_base = fixes_event_base;
    watch->clipboard = XInternAtom(display, "CLIPBOARD", False);
    watch->callback = callback;
    watch->userdata = userdata;
    atomic_init(&watch->stop, false);

    XFixesSelectSelectionInput(display, DefaultRootWindow(display), watch->clipboard,
                               XFixesSetSelectionOwnerNotifyMask);
    XFlush(display);
    if (pthread_create(&watch->thread, NULL, watch_thread, watch) != 0) {
        tr_x11_close_display(display);
        free(watch);
        return NULL;
    }
    return watch;
}

void tr_x11_clipboard_watch_stop(tr_x11_clipboard_watch_t *watch) {
    if (!watch) return;
    atomic_store(&watch->stop, true);
    pthread_join(watch->thread, NULL);
    tr_x11_close_display(watch->display);
    free(watch);
}
