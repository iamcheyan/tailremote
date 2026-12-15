#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TR_WL_DND_OK          = 0,  /* Target accepted and completed the drop */
    TR_WL_DND_REJECTED    = 1,  /* Target rejected or cancelled the drop */
    TR_WL_DND_PENDING     = 2,  /* Target accepted drop and received URIs, still finishing */
    TR_WL_DND_UNAVAILABLE = -1, /* Native DnD unavailable or timed out */
} tr_wl_dnd_result_t;

/*
 * Perform a native drag-and-drop with text/uri-list: Wayland start_drag or
 * X11 XDND according to the selected capture backend. Coordinates are normalized
 * to the named display, or the focused/primary display when NULL/empty.
 */
tr_wl_dnd_result_t tr_wayland_dnd_drop(double norm_x, double norm_y,
                                       const char *display_id,
                                       const char *uri_list, size_t uri_len);

/* Native Xdnd delivery used when TailRemote is capturing an X11 desktop. */
tr_wl_dnd_result_t tr_x11_dnd_drop(double norm_x, double norm_y,
                                   const char *display_id,
                                   const char *uri_list, size_t uri_len);

#ifdef __cplusplus
}
#endif
