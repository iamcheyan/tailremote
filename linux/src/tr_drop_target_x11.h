#pragma once
#include "tr_input.h"
#include <X11/Xlib.h>

int tr_drop_target_x11_probe(double nx, double ny, const char *output, tr_drop_target_t *out);
int tr_drop_target_x11_resolve(const char *id, int rx, int ry, int w, int h,
    double *nx, double *ny, char *output, size_t cap);
/* Private connection helpers also used by the XDND sender. */
Display *tr_dnd_x11_open(const char *output);
void tr_dnd_x11_close(Display *d);
int tr_dnd_x11_output(Display *d, const char *name, int *x, int *y, int *w, int *h,
    char *selected, size_t cap);
Window tr_dnd_x11_hit(Display *d, int x, int y, Window *client);
unsigned long tr_dnd_x11_property(Display *d, Window w, Atom property, Atom type);
