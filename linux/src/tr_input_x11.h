#pragma once

#include "tr_input.h"
#include <stdlib.h>
#include <string.h>

/* Explicit selection wins; otherwise do not mistake Xwayland for X11. */
static inline bool tr_input_use_x11(void) {
    const char *backend = getenv("TAILREMOTE_BACKEND");
    if (backend && strcmp(backend, "x11") == 0) return true;
    if (backend && strcmp(backend, "wayland") == 0) return false;
    const char *session = getenv("XDG_SESSION_TYPE");
    if (session && strcmp(session, "x11") == 0) return true;
    const char *display = getenv("DISPLAY");
    const char *wayland = getenv("WAYLAND_DISPLAY");
    return display && display[0] && (!wayland || !wayland[0]);
}

typedef struct tr_input_x11 tr_input_x11_t;
tr_input_x11_t *tr_input_x11_create(const char *output);
void tr_input_x11_destroy(tr_input_x11_t *in);
void tr_input_x11_set_output(tr_input_x11_t *in, const char *output);
void tr_input_x11_move(tr_input_x11_t *in, double x, double y);
void tr_input_x11_button(tr_input_x11_t *in, uint32_t button, bool down);
void tr_input_x11_wheel(tr_input_x11_t *in, double dx, double dy);
void tr_input_x11_key(tr_input_x11_t *in, uint32_t evdev, bool down, uint8_t mods);
void tr_input_x11_release_all(tr_input_x11_t *in);
void tr_input_x11_set_idle_inhibit(tr_input_x11_t *in, bool active);
