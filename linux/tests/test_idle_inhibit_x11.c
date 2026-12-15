/* Run only on a disposable X server; never change the user's saver settings. */
#include "tr_input.h"

#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long long now_ms(void) {
    struct timespec ts;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool saver_active(Display *d) {
    XScreenSaverInfo info = {0};
    assert(XScreenSaverQueryInfo(d, DefaultRootWindow(d), &info));
    return info.state == ScreenSaverOn;
}

static void expect_saver_active(Display *d) {
    long long deadline = now_ms() + 4000;
    while (!saver_active(d) && now_ms() < deadline) usleep(20000);
    assert(saver_active(d) && "screensaver should resume after inhibition ends");
}

static void expect_saver_inhibited(Display *d) {
    long long deadline = now_ms() + 1800;
    do {
        assert(!saver_active(d) && "connected viewer should inhibit the screensaver");
        usleep(20000);
    } while (now_ms() < deadline);
}

static void reset_saver(Display *d) {
    XResetScreenSaver(d);
    XSync(d, False);
    assert(!saver_active(d));
}

int main(int argc, char **argv) {
    bool no_screensaver = argc == 3 && strcmp(argv[2], "--no-screensaver") == 0;
    if ((argc != 2 && !no_screensaver) || strcmp(argv[1], "--fixture") != 0) {
        fputs("Run with --fixture [--no-screensaver] only inside xvfb-run\n", stderr);
        return 2;
    }
    assert(setenv("TAILREMOTE_BACKEND", "x11", 1) == 0);
    Display *d = XOpenDisplay(NULL);
    assert(d);
    int event, error, major, minor;
    bool have_screensaver = XScreenSaverQueryExtension(d, &event, &error);
    assert(have_screensaver != no_screensaver);
    if (no_screensaver) {
        tr_input_t *in = tr_input_create();
        assert(in);
        tr_input_set_idle_inhibit(in, true);
        tr_input_set_idle_inhibit(in, true);
        tr_input_set_idle_inhibit(in, false);
        tr_input_set_idle_inhibit(in, true);
        tr_input_destroy(in);
        XCloseDisplay(d);
        puts("X11 input works without the screensaver extension");
        return 0;
    }
    assert(XScreenSaverQueryVersion(d, &major, &minor));
    assert(major > 1 || (major == 1 && minor >= 1));
    XSetScreenSaver(d, 1, 0, PreferBlanking, AllowExposures);
    reset_saver(d);
    expect_saver_active(d); /* prove this fixture can actually idle */
    reset_saver(d);

    tr_input_t *in = tr_input_create();
    assert(in);
    /* Idempotent transitions: repeated updates must not leak suspensions. */
    tr_input_set_idle_inhibit(in, false);
    tr_input_set_idle_inhibit(in, true);
    tr_input_set_idle_inhibit(in, true);
    tr_input_release_all(in); /* losing input focus must not drop inhibition */
    expect_saver_inhibited(d);
    tr_input_set_idle_inhibit(in, false);
    expect_saver_active(d);
    tr_input_destroy(in);

    /* Each object owns its suspension, including destroy of an inactive peer. */
    reset_saver(d);
    tr_input_t *first = tr_input_create();
    tr_input_t *second = tr_input_create();
    assert(first && second);
    tr_input_set_idle_inhibit(first, true);
    tr_input_set_idle_inhibit(second, true);
    tr_input_set_idle_inhibit(first, false);
    expect_saver_inhibited(d);
    tr_input_destroy(first);
    expect_saver_inhibited(d);
    tr_input_destroy(second); /* active destroy must release the last hold */
    expect_saver_active(d);

    /* Inhibition never rewrites the user's configured timeout or policy. */
    int timeout, interval, blanking, exposures;
    XGetScreenSaver(d, &timeout, &interval, &blanking, &exposures);
    assert(timeout == 1 && interval == 0);
    assert(blanking == PreferBlanking && exposures == AllowExposures);
    tr_input_set_idle_inhibit(NULL, true);
    XCloseDisplay(d);
    puts("X11 idle inhibition lifecycle tests passed");
    return 0;
}
