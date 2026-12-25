#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct tr_x11_clipboard_watch tr_x11_clipboard_watch_t;
typedef void (*tr_x11_clipboard_changed_cb)(const char *mime, const uint8_t *data,
                                            size_t len, void *userdata);

tr_x11_clipboard_watch_t *tr_x11_clipboard_watch_start(tr_x11_clipboard_changed_cb callback,
                                                       void *userdata);
void tr_x11_clipboard_watch_stop(tr_x11_clipboard_watch_t *watch);
