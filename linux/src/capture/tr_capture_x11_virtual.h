#pragma once
#include "tr_capture.h"
#include <X11/Xlib.h>

/* All XOpenDisplay calls in the host should use this helper: Xlib's explicit
 * authorization override is process-global and must be serialized. Owned
 * connections pin the managed server until tr_x11_close_display(). */
Display *tr_x11_open_display(const char *output);
void tr_x11_close_display(Display *display);
/* Shared process-wide Xlib error dispatcher. A trap is per Display and may
 * coexist with traps on other connections; end synchronizes before unregister. */
bool tr_x11_error_trap_begin(Display *display);
bool tr_x11_error_trap_end(Display *display);
/* Copy non-secret subprocess connection metadata while an owned connection
 * pins the server. Cookie bytes remain exclusively in the private auth file. */
int tr_x11_display_environment(Display *display, char *name, size_t name_capacity,
                               char *authority, size_t authority_capacity);
bool tr_x11_virtual_available(void);
bool tr_x11_virtual_id(const char *id);
int tr_x11_virtual_list(tr_display_t *out, int capacity);
int tr_x11_virtual_ensure(int width, int height, int fps, float scale,
                         char *name, size_t capacity);
int tr_x11_virtual_remove(const char *id);
