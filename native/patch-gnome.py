from pathlib import Path
p=Path('linux/src/capture/tr_portal_internal.h');s=p.read_text().replace('    bool revoked;', '    bool revoked;\n    bool mutter;\n    char mutter_stream[256];\n    double mutter_ptr_x, mutter_ptr_y;\n    unsigned mutter_motions;\n    bool mutter_ptr_seen;');p.write_text(s)
p=Path('linux/src/capture/tr_portal_session.c');s=p.read_text()
s=s.replace('static tr_portal_session_t *portal_session_open_impl', '#ifdef TAILREMOTE_HAS_SDBUS\n#include "mutter-session.h"\n#endif\n\nstatic tr_portal_session_t *portal_session_open_impl')
s=s.replace('    return portal_session_open_impl(show_cursor, false);','''#ifdef TAILREMOTE_HAS_SDBUS
    if(getenv("RGB_GNOME_NATIVE"))return mutter_open(show_cursor);
#endif
    return portal_session_open_impl(show_cursor, false);''')
s=s.replace('            (void)sd_bus_call_method(ps->bus, TR_PORTAL_DEST, ps->session_handle,\n                                     TR_PORTAL_IFACE_SESS, "Close", NULL, NULL, "");','''            if(ps->mutter)(void)sd_bus_call_method(ps->bus,MUTTER_RD,ps->session_handle,MUTTER_RD ".Session","Stop",NULL,NULL,"");
            else (void)sd_bus_call_method(ps->bus, TR_PORTAL_DEST, ps->session_handle,
                                     TR_PORTAL_IFACE_SESS, "Close", NULL, NULL, "");''')
p.write_text(s)
p=Path('linux/src/capture/tr_portal_dbus_input.c');s=p.read_text()
if '#include <unistd.h>' not in s:
    s=s.replace('#include "tr_portal_internal.h"', '#include "tr_portal_internal.h"\n#include <unistd.h>', 1)
s=s.replace('    if (!ps->bus) goto done;', '''    if (!ps->bus) goto done;
    if(ps->mutter){
        static const char *native[]={"NotifyPointerMotionAbsolute","NotifyPointerMotionRelative","NotifyPointerButton","NotifyPointerAxis","NotifyPointerAxisDiscrete","NotifyKeyboardKeycode","NotifyKeyboardKeysym"};
        sd_bus_message *m=NULL;
        r=sd_bus_message_new_method_call(ps->bus,&m,"org.gnome.Mutter.RemoteDesktop",ps->session_handle,
        "org.gnome.Mutter.RemoteDesktop.Session",native[op]);
        if(r>=0)switch(op){
        case TR_PORTAL_ABSOLUTE:r=sd_bus_message_append(m,"sdd",ps->mutter_stream,x,y);break;
        case TR_PORTAL_RELATIVE:r=sd_bus_message_append(m,"dd",x,y);break;
        case TR_PORTAL_SCROLL:r=sd_bus_message_append(m,"ddu",x,y,state?state:2u);break;
        case TR_PORTAL_DISCRETE:r=sd_bus_message_append(m,"ui",state,code);break;
        case TR_PORTAL_BUTTON:r=sd_bus_message_append(m,"ib",code,state!=0);break;
        default:r=sd_bus_message_append(m,"ub",(uint32_t)code,state!=0);break;
        }
        if(r>=0){sd_bus_message_set_expect_reply(m,0);r=sd_bus_send(ps->bus,m,NULL);}
        sd_bus_message_unref(m);goto done;
    }''')
p.write_text(s)

# Mutter treats NotifyPointerAxis flag 0 as a touchpad gesture. Send wheel
# deltas with the wheel source, and close the gesture when the wheel stops.
p=Path('linux/src/capture/tr_portal_session.h');s=p.read_text()
old='    int (*pointer_axis)(void *ctx, double dx, double dy);\n    int (*pointer_axis_discrete)(void *ctx, uint32_t axis, int32_t steps);'
new='    int (*pointer_axis)(void *ctx, double dx, double dy);\n    int (*pointer_axis_finish)(void *ctx);\n    int (*pointer_axis_discrete)(void *ctx, uint32_t axis, int32_t steps);'
assert old in s
p.write_text(s.replace(old,new,1))

p=Path('linux/src/capture/tr_portal_dbus_input.c');s=p.read_text()
old='static int ops_pointer_motion_abs(void *ctx, double x, double y) {\n    return portal_input_call(ctx, TR_PORTAL_ABSOLUTE, x, y, 0, 0);\n}'
new='''static void mutter_note_pointer(tr_portal_session_t *ps, double x, double y) {
    if (!ps || !ps->mutter) return;
    ps->mutter_ptr_x = x;
    ps->mutter_ptr_y = y;
    ps->mutter_ptr_seen = true;
    if (ps->mutter_motions < 1000) ps->mutter_motions++;
}

static void mutter_bind_pointer_focus(void *ctx) {
    tr_portal_session_t *ps = ctx;
    /* Headless Mutter delivers wheel events to the pointer-focus surface.
       A single absolute warp does not bind that focus, so the first wheel
       of a session is dropped. Approach, settle, land, then settle. */
    if (!ps || !ps->mutter || !ps->mutter_ptr_seen || ps->mutter_motions >= 2) return;
    double x = ps->mutter_ptr_x, y = ps->mutter_ptr_y;
    double ax = x >= 80.0 ? x - 80.0 : x + 80.0;
    double ay = y >= 80.0 ? y - 80.0 : y + 80.0;
    (void)portal_input_call(ctx, TR_PORTAL_ABSOLUTE, ax, ay, 0, 0);
    if (ps->bus) (void)sd_bus_flush(ps->bus);
    usleep(60000);
    (void)portal_input_call(ctx, TR_PORTAL_ABSOLUTE, x, y, 0, 0);
    if (ps->bus) (void)sd_bus_flush(ps->bus);
    usleep(60000);
    ps->mutter_motions = 2;
}

static int ops_pointer_motion_abs(void *ctx, double x, double y) {
    mutter_note_pointer(ctx, x, y);
    return portal_input_call(ctx, TR_PORTAL_ABSOLUTE, x, y, 0, 0);
}'''
assert old in s
s=s.replace(old,new,1)
old='''static int ops_pointer_axis(void *ctx, double dx, double dy) {
    return portal_input_call(ctx, TR_PORTAL_SCROLL, dx, dy, 0, 0);
}'''
new='''static int ops_pointer_axis(void *ctx, double dx, double dy) {
    tr_portal_session_t *ps = ctx;
    /* Mutter 46 turns a wheel-source axis into discrete steps, but this
       Firefox session still ignores that path. Send real wheel clicks. */
    if (ps && ps->mutter) {
        static double acc_x, acc_y;
        int steps_x = 0, steps_y = 0;
        int r = 0;
        mutter_bind_pointer_focus(ctx);
        acc_x += dx;
        acc_y += dy;
        while (acc_y >= 10.0) { steps_y++; acc_y -= 10.0; }
        while (acc_y <= -10.0) { steps_y--; acc_y += 10.0; }
        while (acc_x >= 10.0) { steps_x++; acc_x -= 10.0; }
        while (acc_x <= -10.0) { steps_x--; acc_x += 10.0; }
        if (steps_y) r = portal_input_call(ctx, TR_PORTAL_DISCRETE, 0, 0, steps_y, 0);
        if (steps_x) r = portal_input_call(ctx, TR_PORTAL_DISCRETE, 0, 0, steps_x, 1);
        return r;
    }
    return portal_input_call(ctx, TR_PORTAL_SCROLL, dx, dy, 0, 2);
}

static int ops_pointer_axis_finish(void *ctx) {
    return portal_input_call(ctx, TR_PORTAL_SCROLL, 0, 0, 0, 3);
}'''
assert old in s
s=s.replace(old,new,1)
old='    .pointer_axis          = ops_pointer_axis,\n    .pointer_axis_discrete = ops_pointer_axis_discrete,'
new='    .pointer_axis          = ops_pointer_axis,\n    .pointer_axis_finish   = ops_pointer_axis_finish,\n    .pointer_axis_discrete = ops_pointer_axis_discrete,'
assert old in s
p.write_text(s.replace(old,new,1))

p=Path('linux/src/input/tr_input_portal.h');s=p.read_text()
old='void tr_input_portal_mouse_wheel(tr_input_portal_t *p, double dx, double dy);'
new=old+'\nvoid tr_input_portal_mouse_wheel_end(tr_input_portal_t *p);'
assert old in s
p.write_text(s.replace(old,new,1))

p=Path('linux/src/input/tr_input_portal.c');s=p.read_text()
old='''    (void)p->ops->pointer_axis(p->ctx, dx, dy);
}'''
new='''    (void)p->ops->pointer_axis(p->ctx, dx, dy);
}

void tr_input_portal_mouse_wheel_end(tr_input_portal_t *p) {
    if (!tr_input_portal_is_active(p) || !p->ops->pointer_axis_finish) {
        return;
    }
    (void)p->ops->pointer_axis_finish(p->ctx);
}'''
assert old in s
p.write_text(s.replace(old,new,1))

p=Path('linux/src/capture/tr_capture_hypr.c')
s=p.read_text().replace('        tr_capture_pw_t *pw = tr_capture_pw_create_ex(', """        if(getenv("RGB_GNOME_VIRTUAL")){
            req_w=(uint32_t)atoi(getenv("RGB_CAPTURE_WIDTH")?getenv("RGB_CAPTURE_WIDTH"):"1920");
            req_h=(uint32_t)atoi(getenv("RGB_CAPTURE_HEIGHT")?getenv("RGB_CAPTURE_HEIGHT"):"1080");
        }
        tr_capture_pw_t *pw = tr_capture_pw_create_ex(""")
s += """
bool rgb_capture_resize(tr_capture_t *cap,uint32_t w,uint32_t h,int fps){
    return cap && cap->use_portal && cap->pw_cap && tr_capture_pw_set_size(cap->pw_cap,w,h,fps,3000);
}
"""
p.write_text(s)
