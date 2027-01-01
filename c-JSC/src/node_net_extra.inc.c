/* c-JSC node:net extra APIs: BlockList, SocketAddress, autoSelectFamily helpers.
 * Pure C99/libc + POSIX inet_pton/inet_ntop; integrated with c-JSC native modes 15300-15399. */
#include <arpa/inet.h>
#include <netinet/in.h>

static Obj *mnetx_bl_proto = NULL;
static Obj *mnetx_sa_proto = NULL;
static Value mnetx_bl_ctor_value = {0};
static Value mnetx_sa_ctor_value = {0};
static int mnetx_autofamily = 1;
static int mnetx_autofamily_timeout = 250;

static void mnetx_gc_mark(void) {
    if (mnetx_bl_proto) gc_mark_obj(mnetx_bl_proto);
    if (mnetx_sa_proto) gc_mark_obj(mnetx_sa_proto);
    if (mnetx_bl_ctor_value.t == V_OBJ && mnetx_bl_ctor_value.u.o) gc_mark_obj(mnetx_bl_ctor_value.u.o);
    if (mnetx_sa_ctor_value.t == V_OBJ && mnetx_sa_ctor_value.u.o) gc_mark_obj(mnetx_sa_ctor_value.u.o);
}
static int mnetx_family_parse(const char *fam) {
    if (!fam) return 0;
    if (!strcmp(fam, "ipv4")) return 4;
    if (!strcmp(fam, "ipv6")) return 6;
    return 0;
}
static const char *mnetx_family_name(int fam) { return fam == 6 ? "ipv6" : "ipv4"; }
static int mnetx_parse_ip(const char *s, int fam, unsigned char *out) {
    if (!s || !s[0] || !out) return 0;
    if (fam == 4) return inet_pton(AF_INET, s, out) == 1;
    if (fam == 6) return inet_pton(AF_INET6, s, out) == 1;
    return 0;
}
static void mnetx_format_ip(int fam, const unsigned char *bytes, char *out, size_t n) {
    if (!inet_ntop(fam == 6 ? AF_INET6 : AF_INET, bytes, out, (socklen_t)n)) {
        out[0] = 0;
    }
}
static void mnetx_mask_network(int fam, unsigned char *bytes, int prefix) {
    int total = fam == 6 ? 16 : 4;
    for (int i = 0; i < total; i++) {
        int bits = prefix - i * 8;
        if (bits >= 8) continue;
        if (bits <= 0) { bytes[i] = 0; continue; }
        unsigned char mask = (unsigned char)(0xff << (8 - bits));
        bytes[i] &= mask;
    }
}
static int mnetx_prefix_match(int fam, const unsigned char *a, const unsigned char *b, int prefix) {
    int total = fam == 6 ? 16 : 4;
    int full = prefix / 8, rem = prefix % 8;
    if (full > total) full = total;
    for (int i = 0; i < full; i++) if (a[i] != b[i]) return 0;
    if (rem > 0 && full < total) {
        unsigned char mask = (unsigned char)(0xff << (8 - rem));
        if ((a[full] & mask) != (b[full] & mask)) return 0;
    }
    return 1;
}
static Obj *mnetx_bl_rules(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value rv = obj_get(thisv.u.o, "\001bl_rules");
    if (rv.t == V_OBJ && rv.u.o && rv.u.o->type == OBJ_ARRAY) return rv.u.o;
    (void)vm;
    return NULL;
}
static Value mnetx_make_error(VM *vm, const char *name, const char *code, const char *msg) {
    Value e = modx_make_error(vm, name, msg, code);
    vm->throwing = 1; vm->thrown = e;
    return v_undef();
}
static Value mnetx_arg_family(VM *vm, int argc, Value *argv, int idx, int *has) {
    (void)vm;
    *has = 0;
    if (idx >= argc || argv[idx].t == V_UNDEF) return v_undef();
    if (argv[idx].t != V_STR) {
        *has = 1;
        char msg[160];
        snprintf(msg, sizeof(msg), "The property 'options.family' is invalid. Received %s",
                 argv[idx].t == V_NULL ? "null" : "non-string");
        return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
    }
    *has = 1;
    const char *fs = argv[idx].u.s ? argv[idx].u.s : "";
    if (mnetx_family_parse(fs)) return v_num(mnetx_family_parse(fs));
    char msg[200];
    snprintf(msg, sizeof(msg), "The property 'options.family' is invalid. Received '%s'", fs);
    return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
}
static Value mnetx_arg_ip(VM *vm, Value v, int fam, unsigned char out[16]) {
    if (v.t != V_STR || !v.u.s || !mnetx_parse_ip(v.u.s, fam, out))
        return mnetx_make_error(vm, "Error", "ERR_INVALID_ADDRESS", "Invalid socket address");
    return v_undef();
}
static Value mnetx_rule_add(VM *vm, Value thisv, int argc, Value *argv, int mode) {
    Obj *rules = mnetx_bl_rules(vm, thisv);
    if (!rules) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation");
    int hasfam = 0;
    Value famv = mnetx_arg_family(vm, argc, argv, mode == 15301 ? 1 : 2, &hasfam);
    if (vm_stopped(vm) || vm->throwing) return v_undef();
    int fam = hasfam ? (int)famv.u.n : 0;
    if (mode == 15301) { /* addAddress */
        if (argc < 1 || argv[0].t != V_STR) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"address\" argument must be of type string.");
        const char *s = argv[0].u.s ? argv[0].u.s : "";
        unsigned char ip[16];
        if (!fam) fam = inet_pton(AF_INET, s, ip) == 1 ? 4 : 6;
        mnetx_arg_ip(vm, argv[0], fam, ip);
        if (vm->throwing || vm_stopped(vm)) return v_undef();
        char text[128]; mnetx_format_ip(fam, ip, text, sizeof(text));
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "\001kind", v_num(0));
        obj_set(r, "\001fam", v_num(fam));
        obj_set(r, "\001addr", v_str(text));
        array_push_raw(rules, v_obj(r));
        return v_undef();
    }
    if (mode == 15302) { /* addRange */
        if (argc < 2 || argv[0].t != V_STR || argv[1].t != V_STR) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"start\" argument must be of type string.");
        const char *s1 = argv[0].u.s ? argv[0].u.s : "";
        unsigned char a[16], b[16];
        if (!fam) fam = inet_pton(AF_INET, s1, a) == 1 ? 4 : 6;
        mnetx_arg_ip(vm, argv[0], fam, a);
        if (vm->throwing || vm_stopped(vm)) return v_undef();
        mnetx_arg_ip(vm, argv[1], fam, b);
        if (vm->throwing || vm_stopped(vm)) return v_undef();
        char t1[128], t2[128]; mnetx_format_ip(fam, a, t1, sizeof(t1)); mnetx_format_ip(fam, b, t2, sizeof(t2));
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "\001kind", v_num(1));
        obj_set(r, "\001fam", v_num(fam));
        obj_set(r, "\001addr", v_str(t1));
        obj_set(r, "\001end", v_str(t2));
        array_push_raw(rules, v_obj(r));
        return v_undef();
    }
    /* addSubnet(address, prefix, family?) */
    if (argc < 2 || argv[0].t != V_STR || argv[1].t != V_NUM)
        return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"prefix\" argument must be of type number.");
    const char *s = argv[0].u.s ? argv[0].u.s : "";
    double pd = argv[1].u.n;
    unsigned char ip[16];
    if (!fam) fam = inet_pton(AF_INET, s, ip) == 1 ? 4 : 6;
    mnetx_arg_ip(vm, argv[0], fam, ip);
    if (vm->throwing || vm_stopped(vm)) return v_undef();
    int maxp = fam == 6 ? 128 : 32;
    if (pd < 0 || pd > maxp || pd != (double)(int)pd) {
        char msg[180];
        snprintf(msg, sizeof(msg), "The value of \"prefix\" is out of range. It must be >= 0 && <= %d. Received %.15g", maxp, pd);
        return mnetx_make_error(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
    }
    int prefix = (int)pd;
    char text[128]; mnetx_format_ip(fam, ip, text, sizeof(text));
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "\001kind", v_num(2));
    obj_set(r, "\001fam", v_num(fam));
    obj_set(r, "\001addr", v_str(text));
    obj_set(r, "\001prefix", v_num(prefix));
    array_push_raw(rules, v_obj(r));
    return v_undef();
}
static Value mnetx_bl_check(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_bool(0);
    if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s) return v_bool(0);
    int fam = 0;
    if (argc > 1 && argv[1].t == V_STR && argv[1].u.s) fam = mnetx_family_parse(argv[1].u.s);
    if (argc > 1 && argv[1].t != V_UNDEF && !fam) return v_bool(0);
    const char *s = argv[0].u.s;
    unsigned char ip[16];
    if (!fam) fam = inet_pton(AF_INET, s, ip) == 1 ? 4 : 6;
    if (!mnetx_parse_ip(s, fam, ip)) return v_bool(0);
    Value rv = obj_get(thisv.u.o, "\001bl_rules");
    Obj *rules = rv.t == V_OBJ ? rv.u.o : NULL;
    if (!rules || rules->type != OBJ_ARRAY) return v_bool(0);
    for (int i = 0; i < rules->len; i++) {
        Value robj = rules->items[i];
        if (robj.t != V_OBJ || !robj.u.o) continue;
        int rf = (int)value_to_number(obj_get(robj.u.o, "\001fam"));
        if (rf != fam) continue;
        int kind = (int)value_to_number(obj_get(robj.u.o, "\001kind"));
        Value av = obj_get(robj.u.o, "\001addr");
        unsigned char a[16];
        if (av.t != V_STR || !mnetx_parse_ip(av.u.s, fam, a)) continue;
        if (kind == 0) {
            if (!memcmp(ip, a, fam == 6 ? 16 : 4)) return v_bool(1);
        } else if (kind == 1) {
            Value ev = obj_get(robj.u.o, "\001end");
            unsigned char b[16];
            if (ev.t != V_STR || !mnetx_parse_ip(ev.u.s, fam, b)) continue;
            int n = fam == 6 ? 16 : 4;
            if (memcmp(ip, a, n) >= 0 && memcmp(ip, b, n) <= 0) return v_bool(1);
        } else {
            int prefix = (int)value_to_number(obj_get(robj.u.o, "\001prefix"));
            if (mnetx_prefix_match(fam, ip, a, prefix)) return v_bool(1);
        }
    }
    return v_bool(0);
}
static Value mnetx_bl_rules_array(VM *vm, Value thisv) {
    (void)vm;
    Obj *out = obj_new(OBJ_ARRAY);
    Value rv = (thisv.t == V_OBJ && thisv.u.o) ? obj_get(thisv.u.o, "\001bl_rules") : v_undef();
    Obj *rules = rv.t == V_OBJ ? rv.u.o : NULL;
    if (!rules || rules->type != OBJ_ARRAY) return v_obj(out);
    for (int i = rules->len - 1; i >= 0; i--) {
        Value robj = rules->items[i];
        if (robj.t != V_OBJ || !robj.u.o) continue;
        int kind = (int)value_to_number(obj_get(robj.u.o, "\001kind"));
        int fam = (int)value_to_number(obj_get(robj.u.o, "\001fam"));
        Value av = obj_get(robj.u.o, "\001addr");
        const char *addr = av.t == V_STR && av.u.s ? av.u.s : "";
        const char *fl = fam == 6 ? "IPv6" : "IPv4";
        char buf[512];
        if (kind == 0) {
            snprintf(buf, sizeof(buf), "Address: %s %s", fl, addr);
        } else if (kind == 1) {
            Value ev = obj_get(robj.u.o, "\001end");
            const char *end = ev.t == V_STR && ev.u.s ? ev.u.s : "";
            snprintf(buf, sizeof(buf), "Range: %s %s-%s", fl, addr, end);
        } else {
            int prefix = (int)value_to_number(obj_get(robj.u.o, "\001prefix"));
            snprintf(buf, sizeof(buf), "Subnet: %s %s/%d", fl, addr, prefix);
        }
        array_push_raw(out, v_str(buf));
    }
    return v_obj(out);
}
static Value mnetx_bl_fromjson(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation");
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY)
        return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"list\" argument must be an instance of Array.");
    Obj *arr = argv[0].u.o;
    Value rv = obj_get(thisv.u.o, "\001bl_rules");
    Obj *rules = rv.t == V_OBJ ? rv.u.o : NULL;
    if (!rules) { rules = obj_new(OBJ_ARRAY); obj_set(thisv.u.o, "\001bl_rules", v_obj(rules)); }
    Obj *parsed = obj_new(OBJ_ARRAY);
    for (int i = 0; i < arr->len; i++) {
        Value item = arr->items[i];
        if (item.t != V_STR || !item.u.s) continue;
        const char *s = item.u.s;
        const char *p = s;
        int kind = -1, fam = 4;
        if (!strncmp(p, "Address: ", 9)) { kind = 0; p += 9; }
        else if (!strncmp(p, "Range: ", 7)) { kind = 1; p += 7; }
        else if (!strncmp(p, "Subnet: ", 8)) { kind = 2; p += 8; }
        else continue;
        if (!strncmp(p, "IPv4 ", 5)) { fam = 4; p += 5; }
        else if (!strncmp(p, "IPv6 ", 5)) { fam = 6; p += 5; }
        else continue;
        char tmp[420]; snprintf(tmp, sizeof(tmp), "%s", p);
        char *dash = strchr(tmp, '-');
        char *slash = strchr(tmp, '/');
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "\001kind", v_num(kind));
        obj_set(r, "\001fam", v_num(fam));
        if (kind == 1 && dash) {
            *dash = 0;
            obj_set(r, "\001addr", v_str(tmp));
            obj_set(r, "\001end", v_str(dash + 1));
        } else if (kind == 2 && slash) {
            *slash = 0;
            obj_set(r, "\001addr", v_str(tmp));
            obj_set(r, "\001prefix", v_num(atoi(slash + 1)));
        } else {
            obj_set(r, "\001addr", v_str(tmp));
        }
        array_push_raw(parsed, v_obj(r));
    }
    /* Node appends rules in list order; getter exposes reverse list order */
    for (int i = 0; i < parsed->len; i++) array_push_raw(rules, parsed->items[i]);
    return v_undef();
}
static Value mnetx_bl_construct(VM *vm) {
    if (!vm->native_constructing) {
        modn_throw_code(vm, "TypeError", NULL, "Class constructor BlockList cannot be invoked without 'new'");
        return v_undef();
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mnetx_bl_proto ? mnetx_bl_proto : vm->object_proto;
    obj_set(o, "\001bl_rules", v_obj(obj_new(OBJ_ARRAY)));
    return v_obj(o);
}
static Value mnetx_sa_construct(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        modn_throw_code(vm, "TypeError", NULL, "Class constructor SocketAddress cannot be invoked without 'new'");
        return v_undef();
    }
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
        char msg[256];
        const char *tn = "undefined";
        if (argc >= 1) tn = argv[0].t == V_STR ? "string" : argv[0].t == V_NULL ? "null" : argv[0].t == V_NUM ? "number" : argv[0].t == V_BOOL ? "boolean" : "undefined";
        if (argc >= 1 && argv[0].t == V_STR) snprintf(msg, sizeof(msg), "The \"options\" argument must be of type object. Received type string ('%s')", argv[0].u.s ? argv[0].u.s : "");
        else snprintf(msg, sizeof(msg), "The \"options\" argument must be of type object. Received type %s", tn);
        return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
    }
    Value opts = argv[0];
    Value av = get_property(vm, opts, "address");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (av.t == V_UNDEF) av = v_str("127.0.0.1");
    if (av.t != V_STR) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.address\" property must be of type string.");
    Value fv = get_property(vm, opts, "family");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    int fam = 0;
    if (fv.t == V_UNDEF) fam = 0;
    else if (fv.t != V_STR) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'options.family' is invalid");
    else {
        fam = mnetx_family_parse(fv.u.s ? fv.u.s : "");
        if (!fam) {
            char msg[200]; snprintf(msg, sizeof(msg), "The property 'options.family' is invalid. Received '%s'", fv.u.s ? fv.u.s : "");
            return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        }
    }
    const char *as = av.u.s ? av.u.s : "";
    unsigned char ip[16];
    if (!fam) fam = inet_pton(AF_INET, as, ip) == 1 ? 4 : 0;
    if (!fam || !mnetx_parse_ip(as, fam, ip)) return mnetx_make_error(vm, "Error", "ERR_INVALID_ADDRESS", "Invalid socket address");
    Value pv = get_property(vm, opts, "port");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    double portd = 0;
    if (pv.t != V_UNDEF) {
        if (pv.t != V_NUM) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.port\" property must be of type number.");
        portd = pv.u.n;
        if (!(portd >= 0 && portd <= 65535) || portd != (double)(int)portd) {
            char msg[220];
            snprintf(msg, sizeof(msg), "options.port should be >= 0 and < 65536. Received type number (%g).", portd);
            return mnetx_make_error(vm, "RangeError", "ERR_SOCKET_BAD_PORT", msg);
        }
    }
    int port = (int)portd;
    Value flv = get_property(vm, opts, "flowlabel");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    int flow = 0;
    if (flv.t != V_UNDEF && fam == 6) {
        if (flv.t != V_NUM) return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.flowlabel\" property must be of type number.");
        double fd = flv.u.n;
        if (!(fd >= 0 && fd <= 1048575) || fd != (double)(int)fd) {
            char msg[220];
            snprintf(msg, sizeof(msg), "The value of \"options.flowlabel\" is out of range. It must be >= 0 && <= 1048575. Received %g", fd);
            return mnetx_make_error(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        }
        flow = (int)fd;
    }
    char text[128]; mnetx_format_ip(fam, ip, text, sizeof(text));
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mnetx_sa_proto ? mnetx_sa_proto : vm->object_proto;
    obj_set(o, "\001sa_addr", v_str(text));
    obj_set(o, "\001sa_port", v_num(port));
    obj_set(o, "\001sa_family", v_str(mnetx_family_name(fam)));
    obj_set(o, "\001sa_flow", v_num(flow));
    return v_obj(o);
}
static Value mnetx_sa_get(VM *vm, Value thisv, int which) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *o = thisv.u.o;
    if (which == 0) { Value v = obj_get(o, "\001sa_addr"); return v.t == V_UNDEF ? v_str("127.0.0.1") : v; }
    if (which == 1) { Value v = obj_get(o, "\001sa_port"); return v.t == V_UNDEF ? v_num(0) : v; }
    if (which == 2) { Value v = obj_get(o, "\001sa_family"); return v.t == V_UNDEF ? v_str("ipv4") : v; }
    Value v = obj_get(o, "\001sa_flow"); return v.t == V_UNDEF ? v_num(0) : v;
}
static Value mnetx_sa_tojson(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *out = obj_new(OBJ_OBJECT); out->proto = vm->object_proto;
    obj_set(out, "address", mnetx_sa_get(vm, thisv, 0));
    obj_set(out, "port", mnetx_sa_get(vm, thisv, 1));
    obj_set(out, "family", mnetx_sa_get(vm, thisv, 2));
    obj_set(out, "flowlabel", mnetx_sa_get(vm, thisv, 3));
    return v_obj(out);
}
static Value mnetx_normalize_args(VM *vm, int argc, Value *argv) {
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY) {
        Obj *a = argv[0].u.o;
        argc = a->len; argv = a->items;
    }
    Value cb = v_null();
    if (argc > 0 && value_is_callable_value(argv[argc - 1])) { cb = argv[argc - 1]; argc--; }
    Value opts = v_undef();
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type != OBJ_ARRAY && !value_is_callable_value(argv[0])) {
        opts = argv[0];
    } else if (argc > 0) {
        Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
        Value pv = argv[0];
        if (pv.t == V_NUM) obj_set(o, "port", pv);
        else if (pv.t == V_STR) obj_set(o, "path", pv);
        if (argc > 1 && argv[1].t == V_STR) obj_set(o, "host", argv[1]);
        opts = v_obj(o);
    }
    Obj *arr = obj_new(OBJ_ARRAY);
    array_push_raw(arr, opts); array_push_raw(arr, cb);
    return v_obj(arr);
}
static Value mnetx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode == 15300) return mnetx_bl_construct(vm);
    if (mode == 15350) return mnetx_sa_construct(vm, argc, argv);
    if (mode >= 15301 && mode <= 15303) return mnetx_rule_add(vm, thisv, argc, argv, (int)mode);
    if (mode == 15304) return mnetx_bl_check(vm, thisv, argc, argv);
    if (mode == 15305 || mode == 15307) return mnetx_bl_rules_array(vm, thisv);
    if (mode == 15306) return mnetx_bl_fromjson(vm, thisv, argc, argv);
    if (mode == 15351) return mnetx_sa_tojson(vm, thisv);
    if (mode >= 15310 && mode <= 15313) return mnetx_sa_get(vm, thisv, (int)(mode - 15310));
    if (mode == 15320) return v_undef();
    if (mode == 15321) return mnetx_normalize_args(vm, argc, argv);
    if (mode == 15322) return v_undef();
    if (mode == 15330) return v_bool(mnetx_autofamily);
    if (mode == 15331) {
        if (argc < 1 || argv[0].t != V_BOOL) {
            char msg[220];
            if (argc < 1) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type boolean. Received undefined");
            else if (argv[0].t == V_NUM) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type boolean. Received type number (%g)", argv[0].u.n);
            else if (argv[0].t == V_STR) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type boolean. Received type string ('%s')", argv[0].u.s ? argv[0].u.s : "");
            else snprintf(msg, sizeof(msg), "The \"value\" argument must be of type boolean. Received type %s", argv[0].t == V_NULL ? "null" : "object");
            return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        }
        mnetx_autofamily = argv[0].u.b ? 1 : 0;
        return v_undef();
    }
    if (mode == 15332) return v_num(mnetx_autofamily_timeout);
    if (mode == 15333) {
        if (argc < 1 || argv[0].t != V_NUM) {
            char msg[220];
            if (argc < 1) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type number. Received undefined");
            else if (argv[0].t == V_STR) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type number. Received type string ('%s')", argv[0].u.s ? argv[0].u.s : "");
            else if (argv[0].t == V_NULL) snprintf(msg, sizeof(msg), "The \"value\" argument must be of type number. Received null");
            else snprintf(msg, sizeof(msg), "The \"value\" argument must be of type number. Received type %s", argv[0].t == V_BOOL ? "boolean" : "object");
            return mnetx_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        }
        double d = argv[0].u.n;
        if (!(d >= 1.0 && d <= 2147483647.0) || d != (double)(int)d) {
            char msg[200];
            snprintf(msg, sizeof(msg), "The value of \"value\" is out of range. It must be >= 1 && <= 2147483647. Received %g", d);
            return mnetx_make_error(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        }
        int t = (int)d;
        if (t < 10) t = 10;
        mnetx_autofamily_timeout = t;
        return v_undef();
    }
    return v_undef();
}
static Obj *mnetx_bl_proto_get(VM *vm) {
    if (mnetx_bl_proto) return mnetx_bl_proto;
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    Value ctor = modx_fn(vm, "BlockList", 15300, v_undef());
    obj_set(p, "constructor", ctor);
    const char *ms[] = {"addAddress", "addRange", "addSubnet", "check", "toJSON", "fromJSON"};
    double modes[] = {15301, 15302, 15303, 15304, 15305, 15306};
    for (int i = 0; i < 6; i++) obj_set(p, ms[i], modn_new_fn(ms[i], modes[i]));
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "BlockList", 0);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    mnetx_bl_ctor_value = ctor;
    obj_define_accessor(p, "rules", modn_new_fn("get rules", 15307), v_undef());
    mnetx_bl_proto = p;
    return p;
}
static Obj *mnetx_sa_proto_get(VM *vm) {
    if (mnetx_sa_proto) return mnetx_sa_proto;
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    obj_set(p, "constructor", v_undef());
    obj_define_accessor(p, "address", modn_new_fn("get address", 15310), v_undef());
    obj_define_accessor(p, "port", modn_new_fn("get port", 15311), v_undef());
    obj_define_accessor(p, "family", modn_new_fn("get family", 15312), v_undef());
    obj_define_accessor(p, "flowlabel", modn_new_fn("get flowlabel", 15313), v_undef());
    obj_set(p, "toJSON", modn_new_fn("toJSON", 15351));
    Value ctor = modx_fn(vm, "SocketAddress", 15350, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "SocketAddress", 0);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    mnetx_sa_ctor_value = ctor;
    obj_set(p, "constructor", ctor);
    mnetx_sa_proto = p;
    return p;
}
static Value mnetx_blocklist_value(VM *vm) { mnetx_bl_proto_get(vm); return mnetx_bl_ctor_value; }
static Value mnetx_socketaddress_value(VM *vm) { mnetx_sa_proto_get(vm); return mnetx_sa_ctor_value; }
