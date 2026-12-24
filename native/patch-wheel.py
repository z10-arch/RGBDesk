from pathlib import Path
p=Path('linux/src/tr_input_wayland.c')
s=p.read_text()
start=s.index('void tr_input_mouse_wheel(')
end=s.index('void tr_input_magnify(',start)
part=s[start:end]
for delta,axis in [('dy','VERTICAL'),('dx','HORIZONTAL')]:
    old=f'''zwlr_virtual_pointer_v1_axis(in->vptr, ts,
                                         WL_POINTER_AXIS_{axis}_SCROLL,
                                         wl_fixed_from_double({delta}));'''
    new=f'''zwlr_virtual_pointer_v1_axis_discrete(in->vptr, ts,
                                         WL_POINTER_AXIS_{axis}_SCROLL,
                                         wl_fixed_from_double({delta} / 8.0),
                                         (int32_t)({delta} > 0 ? ceil({delta}/120.0) : floor({delta}/120.0)));'''
    assert old in part
    part=part.replace(old,new)
smooth=s[start:end].replace('tr_input_mouse_wheel(', 'tr_input_mouse_smooth_scroll(').replace('WL_POINTER_AXIS_SOURCE_WHEEL','WL_POINTER_AXIS_SOURCE_FINGER')
for delta in ['dx','dy']:
    smooth=smooth.replace(f'wl_fixed_from_double({delta})',f'wl_fixed_from_double({delta} / 4.0)')
smooth=smooth.replace("tr_input_portal_mouse_wheel(&in->portal, dx, dy);","tr_input_portal_mouse_wheel(&in->portal, dx / 4.0, dy / 4.0);")
finish = """
void tr_input_mouse_smooth_scroll_end(tr_input_t *in, unsigned axes) {
    if (!in || !axes) return;
    pthread_mutex_lock(&in->lock);
    tr_input_sync_events_locked(in, false, false);
    if (in->vptr && in->display) {
        const uint32_t ts = tr_input_now_ms();
        zwlr_virtual_pointer_v1_axis_source(in->vptr, WL_POINTER_AXIS_SOURCE_FINGER);
        if (axes & 1) zwlr_virtual_pointer_v1_axis_stop(in->vptr, ts, WL_POINTER_AXIS_HORIZONTAL_SCROLL);
        if (axes & 2) zwlr_virtual_pointer_v1_axis_stop(in->vptr, ts, WL_POINTER_AXIS_VERTICAL_SCROLL);
        zwlr_virtual_pointer_v1_frame(in->vptr);
        wl_display_flush(in->display);
    }
    pthread_mutex_unlock(&in->lock);
}
"""
p.write_text(s[:start]+part+smooth+finish+s[end:])
