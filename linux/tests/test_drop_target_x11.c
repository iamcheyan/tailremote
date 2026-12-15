/* Run only on a disposable Xvfb server: never the user's desktop. */
#include "tr_input.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    assert(getenv("TAILREMOTE_TEST_X11"));
    Display *d = XOpenDisplay(NULL);
    assert(d);
    Window root = DefaultRootWindow(d);
    Window w = XCreateSimpleWindow(d, root, 40, 30, 320, 240, 0, 0, 0);
    XClassHint cls = {.res_name="thunar", .res_class="Thunar"};
    XSetClassHint(d, w, &cls);
    XStoreName(d, w, "Test folder");
    unsigned long version = 5;
    XChangeProperty(d, w, XInternAtom(d,"XdndAware",False), XA_ATOM, 32,
                    PropModeReplace,(unsigned char *)&version,1);
    XMapWindow(d,w);
    XSync(d,False);
    tr_drop_target_t hit;
    assert(tr_drop_target_probe(0.25,0.25,NULL,&hit)==0);
    assert(hit.kind==TR_DROP_KIND_APP);
    assert(strcmp(hit.label,"Thunar")==0);
    assert(hit.track_window && hit.window_id[0]);
    assert(hit.rel_x == 120 && hit.rel_y == 90);
    char id[64]; snprintf(id,sizeof(id),"%s",hit.window_id);
    double nx,ny; char output[64];
    assert(tr_drop_target_resolve_tracked_window(id,hit.rel_x,hit.rel_y,
        hit.win_w,hit.win_h,&nx,&ny,output,sizeof(output))==0);
    assert(nx>0 && nx<1 && ny>0 && ny<1);
    assert(tr_drop_target_resolve_tracked_window("-1",hit.rel_x,hit.rel_y,
        hit.win_w,hit.win_h,&nx,&ny,output,sizeof(output))!=0);
    assert(tr_drop_target_resolve_tracked_window(id,hit.rel_x,hit.rel_y,
        hit.win_w+1,hit.win_h,&nx,&ny,output,sizeof(output))!=0);
    Window cover = XCreateSimpleWindow(d,root,40,30,320,240,0,0,0);
    XMapRaised(d,cover); XSync(d,False);
    assert(tr_drop_target_resolve_tracked_window(id,hit.rel_x,hit.rel_y,
        hit.win_w,hit.win_h,&nx,&ny,output,sizeof(output))!=0);
    XDestroyWindow(d,cover);
    XResizeWindow(d,w,300,200); XSync(d,False);
    assert(tr_drop_target_resolve_tracked_window(id,hit.rel_x,hit.rel_y,
        hit.win_w,hit.win_h,&nx,&ny,output,sizeof(output))!=0);
    XDestroyWindow(d,w); XSync(d,False);
    assert(tr_drop_target_resolve_tracked_window(id,hit.rel_x,hit.rel_y,
        hit.win_w,hit.win_h,&nx,&ny,output,sizeof(output))!=0);
    assert(tr_drop_target_probe(.9,.9,NULL,&hit)==0);
    assert(hit.kind==TR_DROP_KIND_DEFAULT);
    assert(tr_drop_target_probe(.5,.5,"nonexistent-output",&hit)!=0);
    XCloseDisplay(d);
    puts("X11 target probing and tracking passed");
    return 0;
}
