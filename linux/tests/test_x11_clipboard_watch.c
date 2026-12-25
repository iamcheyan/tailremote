#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "host/tr_x11_clipboard_watch.h"
#include "tr_input.h"

#undef NDEBUG
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static char g_clipboard_value[128] = "first clipboard value";
static char g_received[128];
static unsigned g_received_count;

Display *tr_x11_open_display(const char *output) {
    (void)output;
    return XOpenDisplay(NULL);
}

void tr_x11_close_display(Display *display) {
    if (display) XCloseDisplay(display);
}

int tr_clipboard_read(char *mime_out, size_t mime_cap, uint8_t **data_out, size_t *len_out) {
    if (!mime_out || mime_cap == 0 || !data_out || !len_out) return -1;
    snprintf(mime_out, mime_cap, "%s", "text/plain;charset=utf-8");
    pthread_mutex_lock(&g_mu);
    size_t len = strlen(g_clipboard_value);
    uint8_t *copy = malloc(len ? len : 1);
    if (copy && len) memcpy(copy, g_clipboard_value, len);
    pthread_mutex_unlock(&g_mu);
    if (!copy) return -1;
    *data_out = copy;
    *len_out = len;
    return 0;
}

static void on_clipboard_changed(const char *mime, const uint8_t *text, size_t len, void *userdata) {
    (void)userdata;
    assert(strcmp(mime, "text/plain;charset=utf-8") == 0);
    pthread_mutex_lock(&g_mu);
    size_t take = len < sizeof(g_received) - 1 ? len : sizeof(g_received) - 1;
    memcpy(g_received, text, take);
    g_received[take] = '\0';
    g_received_count++;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

static void set_clipboard_owner(Display *display, Window owner, const char *text) {
    pthread_mutex_lock(&g_mu);
    snprintf(g_clipboard_value, sizeof(g_clipboard_value), "%s", text);
    pthread_mutex_unlock(&g_mu);
    Atom clipboard = XInternAtom(display, "CLIPBOARD", False);
    XSetSelectionOwner(display, clipboard, owner, CurrentTime);
    XSync(display, False);
}

static bool wait_for_clipboard(const char *expected, unsigned previous_count) {
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += 3;
    pthread_mutex_lock(&g_mu);
    while ((g_received_count == previous_count || strcmp(g_received, expected) != 0)) {
        int rc = pthread_cond_timedwait(&g_cv, &g_mu, &deadline);
        if (rc != 0) break;
    }
    bool received = g_received_count > previous_count && strcmp(g_received, expected) == 0;
    pthread_mutex_unlock(&g_mu);
    return received;
}

int main(void) {
    Display *display = XOpenDisplay(NULL);
    assert(display != NULL);
    Window first = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    Window second = XCreateSimpleWindow(display, DefaultRootWindow(display), 1, 1, 1, 1, 0, 0, 0);
    XSync(display, False);

    tr_x11_clipboard_watch_t *watch = tr_x11_clipboard_watch_start(on_clipboard_changed, NULL);
    assert(watch != NULL);

    set_clipboard_owner(display, first, "first clipboard value");
    assert(wait_for_clipboard("first clipboard value", 0));

    pthread_mutex_lock(&g_mu);
    unsigned previous_count = g_received_count;
    pthread_mutex_unlock(&g_mu);
    set_clipboard_owner(display, second, "second clipboard value");
    assert(wait_for_clipboard("second clipboard value", previous_count));

    tr_x11_clipboard_watch_stop(watch);
    XDestroyWindow(display, first);
    XDestroyWindow(display, second);
    XCloseDisplay(display);
    puts("test_x11_clipboard_watch: PASS");
    return 0;
}
