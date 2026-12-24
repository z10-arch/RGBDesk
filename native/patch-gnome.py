from pathlib import Path
p=Path('linux/src/capture/tr_portal_internal.h');s=p.read_text().replace('    bool revoked;', '    bool revoked;\n    bool mutter;\n    char mutter_stream[256];');p.write_text(s)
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
s=s.replace('    if (!ps->bus) goto done;', '''    if (!ps->bus) goto done;
    if(ps->mutter){
        static const char *native[]={"NotifyPointerMotionAbsolute","NotifyPointerMotionRelative","NotifyPointerButton","NotifyPointerAxis","NotifyPointerAxisDiscrete","NotifyKeyboardKeycode","NotifyKeyboardKeysym"};
        sd_bus_message *m=NULL;
        r=sd_bus_message_new_method_call(ps->bus,&m,"org.gnome.Mutter.RemoteDesktop",ps->session_handle,
        "org.gnome.Mutter.RemoteDesktop.Session",native[op]);
        if(r>=0)switch(op){
        case TR_PORTAL_ABSOLUTE:r=sd_bus_message_append(m,"sdd",ps->mutter_stream,x,y);break;
        case TR_PORTAL_RELATIVE:r=sd_bus_message_append(m,"dd",x,y);break;
        case TR_PORTAL_SCROLL:r=sd_bus_message_append(m,"ddu",x,y,0u);break;
        case TR_PORTAL_DISCRETE:r=sd_bus_message_append(m,"ui",state,code);break;
        case TR_PORTAL_BUTTON:r=sd_bus_message_append(m,"ib",code,state!=0);break;
        default:r=sd_bus_message_append(m,"ub",(uint32_t)code,state!=0);break;
        }
        if(r>=0){sd_bus_message_set_expect_reply(m,0);r=sd_bus_send(ps->bus,m,NULL);}
        sd_bus_message_unref(m);goto done;
    }''')
p.write_text(s)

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
