/* c-JSC Node internal stream module aliases (_stream_readable etc.).
 * These modules export the same constructor objects as require('stream'). */
static Value mmi_stream_class(VM *vm, const char *cls) {
    Value sv = mod_node_builtin_exports(vm, "stream");
    if (vm_stopped(vm) || sv.t != V_OBJ || !sv.u.o) return v_undef();
    return get_property(vm, sv, cls);
}
static Value mmi_make_module(VM *vm, const char *name) {
    const char *cls = NULL;
    if (!strcmp(name, "_stream_readable")) cls = "Readable";
    else if (!strcmp(name, "_stream_writable")) cls = "Writable";
    else if (!strcmp(name, "_stream_duplex")) cls = "Duplex";
    else if (!strcmp(name, "_stream_transform")) cls = "Transform";
    else if (!strcmp(name, "_stream_passthrough")) cls = "PassThrough";
    if (!cls) return v_undef();
    return mmi_stream_class(vm, cls);
}
