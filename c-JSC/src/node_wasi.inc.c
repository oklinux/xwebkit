/* c-JSC Node wasi module (legacy preview1 API): WASI class with options
 * validation, wasiImport table backed by real host syscalls (args/env,
 * clocks, random, stdio, preopened directories, fd/path basics).
 * Pure C99/libc. Unsupported preview1 calls return WASI errno ENOSYS. */
#include <sys/time.h>
#include <sched.h>

static const char *mw_type_desc(Value v) {
    if (v.t == V_UNDEF) return "undefined";
    if (v.t == V_NULL) return "null";
    if (v.t == V_BOOL) return "boolean";
    if (v.t == V_NUM) return "number";
    if (v.t == V_STR) return "string";
    if (v.t == V_OBJ && v.u.o) {
        if (v.u.o->type == OBJ_ARRAY) return "an instance of Array";
        if (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) return "function";
    }
    return "an instance of Object";
}
static Value mw_state(Value thisv) {
    if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->helper_items.t == V_OBJ && thisv.u.o->helper_items.u.o) return thisv.u.o->helper_items;
    return v_undef();
}
static Value mw_dget(Obj *o, const char *k) {
    if (!o) return v_undef();
    Prop *p = obj_find_prop(o, k);
    if (!p || p->accessor) return v_undef();
    return p->val;
}
static Obj *mw_mem(Value state) {
    if (state.t != V_OBJ || !state.u.o) return NULL;
    Value mv = mw_dget(state.u.o, "\001wasi_mem");
    if (mv.t != V_OBJ || !mv.u.o || !mv.u.o->is_wasm_memory) return NULL;
    return mv.u.o;
}
static Obj *mw_buf(Obj *mem, size_t *len) {
    if (!mem || !mem->wasm_mem_buf) return NULL;
    Obj *b = ta_buffer_bytes(mem->wasm_mem_buf);
    int n = ab_bytes_len(mem->wasm_mem_buf, NULL);
    if (!b || n < 0) return NULL;
    *len = (size_t)n;
    return b;
}
static int mw_rd32(Obj *mem, uint32_t off, uint32_t *out) {
    size_t n; Obj *b = mw_buf(mem, &n);
    if (!b || off > n || n - off < 4) return 0;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= ((uint32_t)((unsigned)b->items[off + (uint32_t)i].u.n & 0xff)) << (8 * i);
    *out = v; return 1;
}
static int mw_wr8(Obj *mem, uint32_t off, uint8_t v) {
    size_t n; Obj *b = mw_buf(mem, &n);
    if (!b || off >= n) return 0;
    b->items[off] = v_num((double)v); return 1;
}
static int mw_wr32(Obj *mem, uint32_t off, uint32_t v) {
    size_t n; Obj *b = mw_buf(mem, &n);
    if (!b || off > n || n - off < 4) return 0;
    for (int i = 0; i < 4; i++) b->items[off + (uint32_t)i] = v_num((double)((v >> (8 * i)) & 0xff));
    return 1;
}
static int mw_wr64(Obj *mem, uint32_t off, uint64_t v) {
    return mw_wr32(mem, off, (uint32_t)(v & 0xffffffffULL)) && mw_wr32(mem, off + 4, (uint32_t)(v >> 32));
}
static int mw_wrcpy(Obj *mem, uint32_t off, const char *s, size_t len) {
    size_t n; Obj *b = mw_buf(mem, &n);
    if (!b || off > n || len > n - off) return 0;
    for (size_t i = 0; i < len; i++) b->items[off + (uint32_t)i] = v_num((double)(unsigned char)s[i]);
    return 1;
}
static uint32_t mw_argi(VM *vm, int argc, Value *argv, int i) {
    if (i >= argc) return 0;
    double d = value_to_number(argv[i]);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (!isfinite(d) || d < 0) return 0;
    return (uint32_t)(uint64_t)d;
}
static uint64_t mw_argi64(VM *vm, int argc, Value *argv, int i) {
    if (i >= argc) return 0;
    if (argv[i].t == V_OBJ && argv[i].u.o) {
        Value bv = get_property(vm, argv[i], "__bigint");
        if (!vm_stopped(vm) && bv.t == V_STR && bv.u.s) return (uint64_t)strtoull(bv.u.s, NULL, 10);
    }
    double d = value_to_number(argv[i]);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (!isfinite(d)) return 0;
    return (uint64_t)d;
}
static uint32_t mw_errno(int e) {
    switch (e) {
        case 0: return 0; case EACCES: return 2; case EAGAIN: return 6; case EBADF: return 8;
        case EBUSY: return 10; case EEXIST: return 20; case EFAULT: return 21; case EINTR: return 27;
        case EINVAL: return 28; case EIO: return 29; case EISDIR: return 31; case ELOOP: return 32;
        case EMFILE: return 33; case ENAMETOOLONG: return 37; case ENFILE: return 41; case ENOENT: return 44;
        case ENOMEM: return 48; case ENOSPC: return 51; case ENOTDIR: return 54; case ENOTEMPTY: return 55;
        case ENOTSUP: return 58; case EOVERFLOW: return 61; case EPERM: return 63; case EPIPE: return 64;
        case EROFS: return 69; case ESPIPE: return 70; case EXDEV: return 75; case ENOSYS: return 52;
        default: return 29;
    }
}
static Obj *mw_fds(Value state) {
    if (state.t != V_OBJ || !state.u.o) return NULL;
    Value fv = mw_dget(state.u.o, "\001wasi_fds");
    return (fv.t == V_OBJ && fv.u.o) ? fv.u.o : NULL;
}
static Obj *mw_fd_entry(Value state, uint32_t fd) {
    Obj *a = mw_fds(state);
    if (!a) return NULL;
    for (int i = 0; i < a->len; i++) {
        Value ev = a->items[i];
        if (ev.t == V_OBJ && ev.u.o) {
            Value gv = mw_dget(ev.u.o, "\001g");
            if (gv.t == V_NUM && (uint32_t)gv.u.n == fd) return ev.u.o;
        }
    }
    return NULL;
}
static int mw_fd_host(Value state, uint32_t fd, int *host, char **path, int *kind) {
    if (fd <= 2) { if (host) *host = (int)fd; if (kind) *kind = 0; if (path) *path = NULL; return 1; }
    Obj *e = mw_fd_entry(state, fd);
    if (!e) return 0;
    Value hv = mw_dget(e, "\001h"), kv = mw_dget(e, "\001k"), pv = mw_dget(e, "\001p");
    if (hv.t != V_NUM) return 0;
    if (host) *host = (int)hv.u.n;
    if (kind) *kind = (kv.t == V_NUM) ? (int)kv.u.n : 0;
    if (path) *path = (pv.t == V_STR && pv.u.s) ? pv.u.s : NULL;
    return 1;
}
static uint32_t mw_fd_add(Value state, int host, int kind, const char *path, const char *hostpath, uint64_t rights) {
    Obj *a = mw_fds(state);
    if (!a) return 0;
    uint32_t g = 3;
    for (;;) {
        int used = 0;
        for (int i = 0; i < a->len; i++) {
            Value gv = a->items[i].t == V_OBJ && a->items[i].u.o ? mw_dget(a->items[i].u.o, "\001g") : v_undef();
            if (gv.t == V_NUM && (uint32_t)gv.u.n == g) { used = 1; break; }
        }
        if (!used) break;
        g++;
    }
    Obj *e = obj_new(OBJ_OBJECT);
    obj_set(e, "\001g", v_num((double)g));
    obj_set(e, "\001h", v_num((double)host));
    obj_set(e, "\001k", v_num((double)kind));
    obj_set(e, "\001p", v_str(path ? path : ""));
    obj_set(e, "\001hp", v_str(hostpath ? hostpath : (path ? path : "")));
    obj_set(e, "\001r", v_num((double)rights));
    array_push_raw(a, v_obj(e));
    return g;
}
static Value mw_build_imports(VM *vm, Value st);
static Value mw_throw_already(VM *vm) {
    modn_throw_code(vm, "Error", "ERR_WASI_ALREADY_STARTED", "WASI instance has already started");
    return v_undef();
}
static Value mw_ctor(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor WASI cannot be invoked without 'new'");
        return v_undef();
    }
    Value opts = argc > 0 ? argv[0] : v_undef();
    Value ver = (opts.t == V_OBJ && opts.u.o) ? get_property(vm, opts, "version") : v_undef();
    if (vm_stopped(vm)) return v_undef();
    char msg[512];
    if (ver.t != V_STR) {
        snprintf(msg, sizeof(msg), "The \"options.version\" property must be of type string. Received %s", mw_type_desc(ver));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    if (strcmp(ver.u.s ? ver.u.s : "", "preview1") != 0 && strcmp(ver.u.s ? ver.u.s : "", "unstable") != 0) {
        snprintf(msg, sizeof(msg), "The property 'options.version' unsupported WASI version. Received '%s'", ver.u.s ? ver.u.s : "");
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return v_undef();
    }
    Obj *st = obj_new(OBJ_OBJECT);
    Value argsv = opts.t == V_OBJ ? get_property(vm, opts, "args") : v_undef();
    if (vm_stopped(vm)) return v_undef();
    Obj *args = obj_new(OBJ_ARRAY);
    if (argsv.t == V_OBJ && argsv.u.o && argsv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < argsv.u.o->len; i++) {
            Value s = value_to_string(vm, argsv.u.o->items[i]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            array_push_raw(args, v_str(s.u.s ? s.u.s : ""));
        }
    } else if (argsv.t == V_UNDEF) {
        Value pv = env_get(vm->global, "process");
        Value av = pv.t == V_OBJ ? get_property(vm, pv, "argv") : v_undef();
        if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 0) {
            Value s = value_to_string(vm, av.u.o->items[0]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else array_push_raw(args, v_str(s.u.s ? s.u.s : ""));
        }
    } else {
        snprintf(msg, sizeof(msg), "The \"options.args\" property must be an instance of Array. Received %s", mw_type_desc(argsv));
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    obj_set(st, "\001wasi_args", v_obj(args));
    Value envv = opts.t == V_OBJ ? get_property(vm, opts, "env") : v_undef();
    if (vm_stopped(vm)) return v_undef();
    Obj *env = obj_new(OBJ_ARRAY);
    if (envv.t == V_OBJ && envv.u.o && envv.u.o->type != OBJ_ARRAY) {
        for (Prop *p = envv.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001' || p->accessor) continue;
            Value val = get_property(vm, envv, p->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            if (val.t == V_STR) {
                Buf b; buf_init(&b);
                for (const char *s = p->key; *s; s++) buf_putc(&b, *s);
                buf_putc(&b, '=');
                for (const char *s = val.u.s ? val.u.s : ""; *s; s++) buf_putc(&b, *s);
                char *line = buf_take(&b);
                array_push_raw(env, v_str(line ? line : ""));
                free(line);
            }
        }
    } else if (envv.t != V_UNDEF && envv.t != V_NULL) {
        if (envv.t != V_OBJ || (envv.u.o && envv.u.o->type != OBJ_ARRAY)) {
            snprintf(msg, sizeof(msg), "The \"options.env\" property must be of type object. Received %s", mw_type_desc(envv));
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
    }
    obj_set(st, "\001wasi_env", v_obj(env));
    obj_set(st, "\001wasi_fds", v_obj(obj_new(OBJ_ARRAY)));
    Value pre = opts.t == V_OBJ ? get_property(vm, opts, "preopens") : v_undef();
    if (!vm_stopped(vm) && pre.t == V_OBJ && pre.u.o) {
        for (Prop *p = pre.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001' || p->accessor) continue;
            Value host = get_property(vm, pre, p->key);
            if (host.t == V_STR && host.u.s) {
                int hfd = open(host.u.s, O_RDONLY | O_DIRECTORY);
                if (hfd >= 0) mw_fd_add(v_obj(st), hfd, 1, p->key, host.u.s, 0xffffffffffffffffULL);
            }
        }
    }
    obj_set(st, "\001wasi_started", v_bool(0));
    obj_set(st, "\001wasi_exitcode", v_num(0));
    Obj *w = obj_new(OBJ_OBJECT);
    Value proto = env_get(vm->global, "\001_wasi_proto");
    if (proto.t == V_OBJ && proto.u.o) w->proto = proto.u.o;
    w->helper_items = v_obj(st);
    obj_set(w, "wasiImport", mw_build_imports(vm, v_obj(st)));
    return v_obj(w);
}
static const char *mw_import_names[] = {
    "args_get","args_sizes_get","clock_res_get","clock_time_get","environ_get","environ_sizes_get",
    "fd_advise","fd_allocate","fd_close","fd_datasync","fd_fdstat_get","fd_fdstat_set_flags",
    "fd_fdstat_set_rights","fd_filestat_get","fd_filestat_set_size","fd_filestat_set_times",
    "fd_pread","fd_prestat_get","fd_prestat_dir_name","fd_pwrite","fd_read","fd_readdir",
    "fd_renumber","fd_seek","fd_sync","fd_tell","fd_write","path_create_directory",
    "path_filestat_get","path_filestat_set_times","path_link","path_open","path_readlink",
    "path_remove_directory","path_rename","path_symlink","path_unlink_file","poll_oneoff",
    "proc_exit","proc_raise","random_get","sched_yield","sock_accept","sock_recv","sock_send",
    "sock_shutdown",NULL
};
static Value mw_make_fn(VM *vm, const char *name, Value st) {
    Obj *fn = obj_new(OBJ_NATIVE);
    fn->native_id = B_NODE_BUILTIN;
    fn->name = xstrdup(name);
    fn->proto = vm->function_proto;
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(14400));
    obj_set(h, "\001data", st);
    obj_set(h, "\001import", v_str(name));
    fn->helper_items = v_obj(h);
    return v_obj(fn);
}
static Value mw_build_imports(VM *vm, Value st) {
    Obj *imp = obj_new(OBJ_OBJECT);
    if (vm->object_proto) imp->proto = vm->object_proto;
    for (int i = 0; mw_import_names[i]; i++) obj_set(imp, mw_import_names[i], mw_make_fn(vm, mw_import_names[i], st));
    return v_obj(imp);
}
static Value mw_make_exit(VM *vm, int code) {
    vm_throw_named(vm, "Error", "WASI exited");
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        obj_set(vm->thrown.u.o, "\001wasi_exit", v_bool(1));
        obj_set(vm->thrown.u.o, "\001wasi_code", v_num((double)code));
    }
    return v_undef();
}
static uint32_t mw_import_strv(Value state, const char *prop, int is_get, uint32_t p0, uint32_t p1) {
    Obj *mem = mw_mem(state); if (!mem) return 21;
    Value av = mw_dget(state.u.o, prop);
    Obj *a = (av.t == V_OBJ && av.u.o) ? av.u.o : NULL;
    uint32_t count = 0, total = 0;
    if (a) for (int i = 0; i < a->len; i++) {
        Value s = a->items[i];
        uint32_t l = (s.t == V_STR && s.u.s) ? (uint32_t)strlen(s.u.s) : 0;
        count++; total += l + 1;
    }
    if (!is_get) {
        if (!mw_wr32(mem, p0, count) || !mw_wr32(mem, p1, total)) return 21;
        return 0;
    }
    uint32_t cur = p1;
    if (a) for (int i = 0; i < a->len; i++) {
        Value s = a->items[i];
        const char *str = (s.t == V_STR && s.u.s) ? s.u.s : "";
        uint32_t l = (uint32_t)strlen(str);
        if (!mw_wr32(mem, p0 + (uint32_t)i * 4, cur)) return 21;
        if (!mw_wrcpy(mem, cur, str, l) || !mw_wrcpy(mem, cur + l, "\0", 1)) return 21;
        cur += l + 1;
    }
    return 0;
}
static int mw_guest_path(Value state, Obj *mem, uint32_t ptr, uint32_t len, char *out, size_t cap, Obj *dir_ent, char **host_out) {
    size_t n; Obj *b = mw_buf(mem, &n);
    if (!b || ptr > n || len > n - ptr || len >= cap) return -1;
    for (uint32_t i = 0; i < len; i++) out[i] = (char)((unsigned)b->items[ptr + i].u.n & 0xff);
    out[len] = 0;
    if (host_out) *host_out = NULL;
    if (dir_ent) {
        Value hp = mw_dget(dir_ent, "\001hp");
        if (hp.t != V_STR || !hp.u.s) return -1;
        size_t hl = strlen(hp.u.s);
        char *full = xmalloc(hl + len + 2);
        memcpy(full, hp.u.s, hl); full[hl] = '/';
        memcpy(full + hl + 1, out, len); full[hl + 1 + len] = 0;
        if (host_out) *host_out = full; else free(full);
    }
    (void)state;
    return 0;
}
static int mw_need_right(Value state, uint32_t fd, uint64_t bit) {
    if (fd <= 2) return 1;
    Obj *e = mw_fd_entry(state, fd);
    if (!e) return 0;
    Value rv = mw_dget(e, "\001r");
    if (rv.t != V_NUM) return 1;
    return (((uint64_t)rv.u.n) & bit) != 0;
}
static Value mw_import(VM *vm, const char *name, Value state, int argc, Value *argv) {
    if (state.t == V_OBJ && state.u.o) {
        Value sv = mw_dget(state.u.o, "\001wasi_started");
        if (sv.t != V_BOOL || !sv.u.b) {
            modn_throw_code(vm, "Error", "ERR_WASI_NOT_STARTED", "wasi.start() has not been called");
            return v_undef();
        }
    }
    Obj *mem = mw_mem(state);
    if (!mem) return v_num(21);
    uint32_t a0 = mw_argi(vm, argc, argv, 0), a1 = mw_argi(vm, argc, argv, 1), a2 = mw_argi(vm, argc, argv, 2);
    uint32_t a3 = mw_argi(vm, argc, argv, 3), a4 = mw_argi(vm, argc, argv, 4);
    uint64_t a1_64 = mw_argi64(vm, argc, argv, 1);
    if (!strcmp(name, "args_sizes_get")) return v_num(mw_import_strv(state, "\001wasi_args", 0, a0, a1));
    if (!strcmp(name, "args_get")) return v_num(mw_import_strv(state, "\001wasi_args", 1, a0, a1));
    if (!strcmp(name, "environ_sizes_get")) return v_num(mw_import_strv(state, "\001wasi_env", 0, a0, a1));
    if (!strcmp(name, "environ_get")) return v_num(mw_import_strv(state, "\001wasi_env", 1, a0, a1));
    if (!strcmp(name, "random_get")) {
        size_t n; Obj *b = mw_buf(mem, &n);
        if (!b || a0 > n || a1 > n - a0) return v_num(21);
        int fd = open("/dev/urandom", O_RDONLY);
        if (fd < 0) return v_num(29);
        unsigned char tmp[256]; size_t got = 0;
        while (got < a1) {
            size_t want = a1 - got; if (want > sizeof(tmp)) want = sizeof(tmp);
            ssize_t r = read(fd, tmp, want); if (r <= 0) break;
            for (ssize_t i = 0; i < r; i++) b->items[a0 + (uint32_t)(got + (size_t)i)] = v_num((double)tmp[i]);
            got += (size_t)r;
        }
        close(fd);
        return v_num(got == a1 ? 0 : 29);
    }
    if (!strcmp(name, "clock_res_get") || !strcmp(name, "clock_time_get")) {
        int clk = CLOCK_REALTIME;
        if (a0 == 1) clk = CLOCK_MONOTONIC;
        else if (a0 == 2) clk = CLOCK_PROCESS_CPUTIME_ID;
        else if (a0 == 3) clk = CLOCK_THREAD_CPUTIME_ID;
        struct timespec ts;
        int rc = (!strcmp(name, "clock_res_get")) ? clock_getres(clk, &ts) : clock_gettime(clk, &ts);
        uint32_t out = (!strcmp(name, "clock_res_get")) ? a1 : a2;
        if (rc != 0) return v_num(mw_errno(errno));
        uint64_t ns = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
        if (!mw_wr64(mem, out, ns)) return v_num(21);
        return v_num(0);
    }
    if (!strcmp(name, "sched_yield")) { sched_yield(); return v_num(0); }
    if (!strcmp(name, "proc_raise")) return v_num(58);
    if (!strcmp(name, "proc_exit")) {
        int code = (int)a0;
        if (state.t == V_OBJ && state.u.o) obj_set(state.u.o, "\001wasi_exitcode", v_num((double)code));
        mw_make_exit(vm, code);
        return v_undef();
    }
    if (!strcmp(name, "fd_write") || !strcmp(name, "fd_read")) {
        int is_write = !strcmp(name, "fd_write");
        int host; if (!mw_fd_host(state, a0, &host, NULL, NULL)) return v_num(8);
        if (!mw_need_right(state, a0, is_write ? 64 : 2)) return v_num(76);
        size_t n; Obj *b = mw_buf(mem, &n);
        uint32_t total = 0;
        for (uint32_t i = 0; i < a2; i++) {
            uint32_t ptr = 0, len = 0;
            if (!mw_rd32(mem, a1 + i * 8, &ptr) || !mw_rd32(mem, a1 + i * 8 + 4, &len)) return v_num(21);
            if (ptr > n || len > n - ptr) return v_num(21);
            uint32_t done = 0;
            while (done < len) {
                unsigned char tmp[512]; uint32_t chunk = len - done;
                if (chunk > sizeof(tmp)) chunk = sizeof(tmp);
                if (is_write) for (uint32_t k = 0; k < chunk; k++) tmp[k] = (unsigned char)((unsigned)b->items[ptr + done + k].u.n & 0xff);
                ssize_t r = is_write ? write(host, tmp, chunk) : read(host, tmp, chunk);
                if (r < 0) { if (errno == EINTR) continue; return v_num(mw_errno(errno)); }
                if (r == 0) break;
                if (!is_write) for (ssize_t k = 0; k < r; k++) b->items[ptr + done + (uint32_t)k] = v_num((double)tmp[k]);
                done += (uint32_t)r;
                if (!is_write) break;
            }
            total += done;
            if (!is_write && done < len) break;
        }
        if (!mw_wr32(mem, a3, total)) return v_num(21);
        return v_num(0);
    }
    if (!strcmp(name, "fd_close")) {
        Obj *e = mw_fd_entry(state, a0);
        if (!e) return v_num(8);
        Value hv = mw_dget(e, "\001h");
        if (hv.t == V_NUM && hv.u.n > 2) close((int)hv.u.n);
        Obj *a = mw_fds(state);
        if (a) for (int i = 0; i < a->len; i++) if (a->items[i].t == V_OBJ && a->items[i].u.o == e) {
            for (int j = i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
            a->len--; break;
        }
        return v_num(0);
    }
    if (!strcmp(name, "fd_seek") || !strcmp(name, "fd_tell")) {
        int host; if (!mw_fd_host(state, a0, &host, NULL, NULL)) return v_num(8);
        if (!mw_need_right(state, a0, 4)) return v_num(76);
        if (!strcmp(name, "fd_seek")) {
            int whence = (a2 == 1) ? SEEK_CUR : (a2 == 2) ? SEEK_END : SEEK_SET;
            off_t r = lseek(host, (off_t)a1_64, whence);
            if (r < 0) return v_num(mw_errno(errno));
            if (!mw_wr64(mem, a3, (uint64_t)r)) return v_num(21);
            return v_num(0);
        }
        off_t r = lseek(host, 0, SEEK_CUR);
        if (r < 0) return v_num(mw_errno(errno));
        if (!mw_wr64(mem, a1, (uint64_t)r)) return v_num(21);
        return v_num(0);
    }
    if (!strcmp(name, "fd_fdstat_get")) {
        int host, kind = 0; if (!mw_fd_host(state, a0, &host, NULL, &kind)) return v_num(8);
        struct stat st; int ok = fstat(host, &st) == 0;
        for (int i = 0; i < 24; i++) mw_wr8(mem, a1 + (uint32_t)i, 0);
        uint8_t ft = 2;
        if (kind == 1 || (ok && S_ISDIR(st.st_mode))) ft = 3;
        mw_wr8(mem, a1, ft);
        mw_wr64(mem, a1 + 8, 0xffffffffffffffffULL);
        mw_wr64(mem, a1 + 16, 0xffffffffffffffffULL);
        return v_num(0);
    }
    if (!strcmp(name, "fd_prestat_get")) {
        Obj *e = mw_fd_entry(state, a0);
        if (!e) return v_num(8);
        Value pv = mw_dget(e, "\001p");
        uint32_t len = (pv.t == V_STR && pv.u.s) ? (uint32_t)strlen(pv.u.s) : 0;
        for (int i = 0; i < 8; i++) mw_wr8(mem, a1 + (uint32_t)i, 0);
        mw_wr32(mem, a1 + 4, len);
        return v_num(0);
    }
    if (!strcmp(name, "fd_prestat_dir_name")) {
        Obj *e = mw_fd_entry(state, a0);
        if (!e) return v_num(8);
        Value pv = mw_dget(e, "\001p");
        const char *path = (pv.t == V_STR && pv.u.s) ? pv.u.s : "";
        uint32_t len = (uint32_t)strlen(path);
        if (a2 < len) return v_num(37);
        if (!mw_wrcpy(mem, a1, path, len)) return v_num(21);
        return v_num(0);
    }
    if (!strcmp(name, "path_open")) {
        Obj *de = mw_fd_entry(state, a0);
        if (!de) return v_num(8);
        char rel[1024]; char *full = NULL;
        if (mw_guest_path(state, mem, a2, a3, rel, sizeof(rel), de, &full) != 0) return v_num(21);
        if (!full) return v_num(8);
        int oflags = (int)a4, flags = 0;
        if (oflags & 1) flags |= O_CREAT;
        if (oflags & 2) flags |= O_DIRECTORY;
        if (oflags & 4) flags |= O_EXCL;
        if (oflags & 8) flags |= O_TRUNC;
        int fd = open(full, flags | O_RDWR, 0666);
        if (fd < 0) { int e = errno; free(full); return v_num(mw_errno(e)); }
        uint32_t g = mw_fd_add(state, fd, 0, rel, full, mw_argi64(vm, argc, argv, 5));
        free(full);
        if (!mw_wr32(mem, mw_argi(vm, argc, argv, 8), g)) return v_num(21);
        return v_num(0);
    }
    if (!strcmp(name, "fd_filestat_set_size")) {
        int host; if (!mw_fd_host(state, a0, &host, NULL, NULL)) return v_num(8);
        if (ftruncate(host, (off_t)a1_64) != 0) return v_num(mw_errno(errno));
        return v_num(0);
    }
    if (!strcmp(name, "fd_sync") || !strcmp(name, "fd_datasync")) {
        int host; if (!mw_fd_host(state, a0, &host, NULL, NULL)) return v_num(8);
        fsync(host); return v_num(0);
    }
    if (!strcmp(name, "fd_filestat_get")) {
        int host; if (!mw_fd_host(state, a0, &host, NULL, NULL)) return v_num(8);
        struct stat st; if (fstat(host, &st) != 0) return v_num(mw_errno(errno));
        for (int i = 0; i < 64; i++) mw_wr8(mem, a1 + (uint32_t)i, 0);
        mw_wr64(mem, a1, (uint64_t)st.st_dev); mw_wr64(mem, a1 + 8, (uint64_t)st.st_ino);
        mw_wr8(mem, a1 + 16, S_ISDIR(st.st_mode) ? 3 : S_ISCHR(st.st_mode) ? 2 : 4);
        mw_wr64(mem, a1 + 24, (uint64_t)st.st_nlink);
        mw_wr64(mem, a1 + 32, (uint64_t)st.st_size);
        mw_wr64(mem, a1 + 40, (uint64_t)st.st_atime * 1000000000ULL);
        mw_wr64(mem, a1 + 48, (uint64_t)st.st_mtime * 1000000000ULL);
        mw_wr64(mem, a1 + 56, (uint64_t)st.st_ctime * 1000000000ULL);
        return v_num(0);
    }
    if (!strcmp(name, "path_create_directory")) {
        Obj *de = mw_fd_entry(state, a0); if (!de) return v_num(8);
        char rel[1024]; char *full = NULL;
        if (mw_guest_path(state, mem, a1, a2, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        int rc = mkdir(full, 0777); int e = rc == 0 ? 0 : mw_errno(errno); free(full);
        return v_num(e);
    }
    if (!strcmp(name, "path_unlink_file") || !strcmp(name, "path_remove_directory")) {
        Obj *de = mw_fd_entry(state, a0); if (!de) return v_num(8);
        char rel[1024]; char *full = NULL;
        if (mw_guest_path(state, mem, a1, a2, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        int rc = !strcmp(name, "path_unlink_file") ? unlink(full) : rmdir(full);
        int e = rc == 0 ? 0 : mw_errno(errno); free(full);
        return v_num(e);
    }
    if (!strcmp(name, "path_rename")) {
        Obj *de = mw_fd_entry(state, a0);
        uint32_t nfd = mw_argi(vm, argc, argv, 3);
        Obj *nde = mw_fd_entry(state, nfd);
        if (!de || !nde) return v_num(8);
        char rel[1024], rel2[1024]; char *full = NULL, *full2 = NULL;
        if (mw_guest_path(state, mem, a1, a2, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        if (mw_guest_path(state, mem, mw_argi(vm, argc, argv, 4), mw_argi(vm, argc, argv, 5), rel2, sizeof(rel2), nde, &full2) != 0 || !full2) { free(full); return v_num(21); }
        int rc = rename(full, full2); int e = rc == 0 ? 0 : mw_errno(errno);
        free(full); free(full2); return v_num(e);
    }
    if (!strcmp(name, "path_link")) {
        Obj *de = mw_fd_entry(state, a0);
        uint32_t nfd = mw_argi(vm, argc, argv, 4);
        Obj *nde = mw_fd_entry(state, nfd);
        if (!de || !nde) return v_num(8);
        char rel[1024], rel2[1024]; char *full = NULL, *full2 = NULL;
        if (mw_guest_path(state, mem, a2, a3, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        if (mw_guest_path(state, mem, mw_argi(vm, argc, argv, 5), mw_argi(vm, argc, argv, 6), rel2, sizeof(rel2), nde, &full2) != 0 || !full2) { free(full); return v_num(21); }
        int rc = link(full, full2); int e = rc == 0 ? 0 : mw_errno(errno);
        free(full); free(full2); return v_num(e);
    }
    if (!strcmp(name, "path_symlink")) {
        uint32_t gfd = mw_argi(vm, argc, argv, 2);
        Obj *de = mw_fd_entry(state, gfd);
        if (!de) return v_num(8);
        size_t n; Obj *b = mw_buf(mem, &n);
        if (!b || a0 > n || a1 > n - a0) return v_num(21);
        char oldp[1024];
        if (a1 >= sizeof(oldp)) return v_num(37);
        for (uint32_t i = 0; i < a1; i++) oldp[i] = (char)((unsigned)b->items[a0 + i].u.n & 0xff);
        oldp[a1] = 0;
        char rel[1024]; char *full = NULL;
        if (mw_guest_path(state, mem, a3, a4, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        int rc = symlink(oldp, full); int e = rc == 0 ? 0 : mw_errno(errno);
        free(full); return v_num(e);
    }
    if (!strcmp(name, "path_readlink")) {
        Obj *de = mw_fd_entry(state, a0);
        if (!de) return v_num(8);
        char rel[1024]; char *full = NULL;
        if (mw_guest_path(state, mem, a1, a2, rel, sizeof(rel), de, &full) != 0 || !full) return v_num(21);
        char buf[4096]; ssize_t r = readlink(full, buf, sizeof(buf)); int e = r < 0 ? mw_errno(errno) : 0;
        free(full);
        if (e) return v_num(e);
        uint32_t blen = mw_argi(vm, argc, argv, 4);
        if ((uint64_t)r > blen) r = blen;
        if (!mw_wrcpy(mem, a3, buf, (size_t)r)) return v_num(21);
        if (!mw_wr32(mem, mw_argi(vm, argc, argv, 5), (uint32_t)r)) return v_num(21);
        return v_num(0);
    }
    return v_num(52);
}
static Value mw_method(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    Value st = mw_state(thisv);
    if (st.t != V_OBJ || !st.u.o || mw_dget(st.u.o, "\001wasi_args").t != V_OBJ) {
        vm_throw_type(vm, "Illegal invocation");
        return v_undef();
    }
    if (!strcmp(name, "getImportObject")) {
        Obj *gi = obj_new(OBJ_OBJECT);
        if (vm->object_proto) gi->proto = vm->object_proto;
        Value imp = get_property(vm, thisv, "wasiImport");
        obj_set(gi, "wasi_snapshot_preview1", imp);
        return v_obj(gi);
    }
    Value started = mw_dget(st.u.o, "\001wasi_started");
    int already = started.t == V_BOOL && started.u.b;
    Value inst = argc > 0 ? argv[0] : v_undef();
    if (!strcmp(name, "start") || !strcmp(name, "initialize")) {
        int is_start = !strcmp(name, "start");
        if (already) return mw_throw_already(vm);
        if (inst.t != V_OBJ || !inst.u.o) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"instance\" argument must be of type object. Received undefined");
            return v_undef();
        }
        Value exports = get_property(vm, inst, "exports");
        if (vm_stopped(vm)) return vm->thrown = vm->thrown, v_undef();
        Value mv = exports.t == V_OBJ ? get_property(vm, exports, "memory") : v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (mv.t != V_OBJ || !mv.u.o || !mv.u.o->is_wasm_memory) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"instance\" argument must be an instance of WebAssembly.Instance");
            return v_undef();
        }
        obj_set(st.u.o, "\001wasi_mem", mv);
        obj_set(st.u.o, "\001wasi_started", v_bool(1));
        Value fn = get_property(vm, exports, is_start ? "_start" : "_initialize");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); fn = v_undef(); }
        if (!value_is_callable_value(fn)) return is_start ? v_num(0) : v_undef();
        call_value(vm, fn, v_undef(), 0, NULL);
        if (!is_start) return v_undef();
        if (vm_stopped(vm)) {
            if (vm->throwing && vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                Value ex = mw_dget(vm->thrown.u.o, "\001wasi_exit");
                if (ex.t == V_BOOL && ex.u.b) {
                    Value cv = mw_dget(vm->thrown.u.o, "\001wasi_code");
                    int code = cv.t == V_NUM ? (int)cv.u.n : 0;
                    vm->throwing = 0; vm->thrown = v_undef();
                    return v_num((double)code);
                }
            }
            return v_undef();
        }
        return v_num(0);
    }
    return v_undef();
}
static Value mw_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)mode;
    if (fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o) {
        Value st = mw_dget(fn->helper_items.u.o, "\001data");
        Value im = mw_dget(fn->helper_items.u.o, "\001import");
        if (st.t == V_OBJ && im.t == V_STR && im.u.s) return mw_import(vm, im.u.s, st, argc, argv);
    }
    if (!strcmp(name, "WASI")) return mw_ctor(vm, argc, argv);
    return mw_method(vm, thisv, argc, argv, name);
}
static Obj *mw_make_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_wasi_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) proto->proto = vm->object_proto;
    env_define(vm->global, "\001_wasi_proto", v_obj(proto));
    return proto;
}
static Obj *mw_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Obj *proto = mw_make_proto(vm);
    Obj *ctor = obj_new(OBJ_NATIVE);
    ctor->native_id = B_NODE_BUILTIN;
    ctor->name = xstrdup("WASI");
    ctor->proto = vm->function_proto;
    ctor->helper_items = v_num(14410);
    obj_define_data(ctor, "prototype", v_obj(proto), 0, 0, 0);
    obj_define_data(proto, "constructor", v_obj(ctor), 1, 0, 1);
    obj_define_data(proto, "start", modn_new_fn("start", 14411), 1, 0, 1);
    obj_define_data(proto, "initialize", modn_new_fn("initialize", 14412), 1, 0, 1);
    obj_define_data(proto, "getImportObject", modn_new_fn("getImportObject", 14413), 1, 0, 1);
    obj_set(m, "WASI", v_obj(ctor));
    return m;
}
