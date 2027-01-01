/* c-JSC extra Node builtin API surface: fs watch, buffer transcode, repl, stream internals, misc. */
#include <sys/inotify.h>
#include <poll.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <strings.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static long long msc_mono_ms(void);
static Obj *msc_fsw_proto = NULL;
static Obj *msc_statw_proto = NULL;
static Obj *msc_pwatch_proto = NULL;
static Obj *msc_recov_proto = NULL;
static Value msc_recov_ctor = {0};
static Obj *msc_repl_writer_proto = NULL;

typedef struct MscWatch {
    int used;
    int fd;
    int wd;
    int closed;
    int is_dir;
    Obj *obj;
    char *path;
} MscWatch;
static MscWatch msc_watches[64];

typedef struct MscStatWatch {
    int used;
    Obj *obj;
    char *path;
    long long mtime_ms;
    long long size;
    long long interval_ms;
    long long last_check_ms;
} MscStatWatch;
static MscStatWatch msc_stats[64];

typedef struct MscPWatch {
    int used;
    Obj *obj;
    int watcher_index;
    int closed;
} MscPWatch;
static MscPWatch msc_pws[64];

static void msc_gc_mark(void) {
    if (msc_fsw_proto) gc_mark_obj(msc_fsw_proto);
    if (msc_statw_proto) gc_mark_obj(msc_statw_proto);
    if (msc_pwatch_proto) gc_mark_obj(msc_pwatch_proto);
    if (msc_recov_proto) gc_mark_obj(msc_recov_proto);
    if (msc_recov_ctor.t == V_OBJ && msc_recov_ctor.u.o) gc_mark_obj(msc_recov_ctor.u.o);
    if (msc_repl_writer_proto) gc_mark_obj(msc_repl_writer_proto);
    for (int i = 0; i < 64; i++) {
        if (msc_watches[i].used && msc_watches[i].obj) gc_mark_obj(msc_watches[i].obj);
        if (msc_stats[i].used && msc_stats[i].obj) gc_mark_obj(msc_stats[i].obj);
        if (msc_pws[i].used && msc_pws[i].obj) gc_mark_obj(msc_pws[i].obj);
    }
}

static Value msc_err(VM *vm, const char *name, const char *msg, const char *code) {
    Value e = modx_make_error(vm, name ? name : "Error", msg ? msg : "", code);
    vm->throwing = 1; vm->thrown = e;
    return v_undef();
}

static char *msc_to_str(VM *vm, Value v) {
    Value s = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *r = value_to_cstring(vm, s);
    return r ? r : xstrdup("");
}

static void msc_emit(VM *vm, Obj *o, const char *ev, int argc, Value *argv) {
    if (!o) return;
    Value args[8];
    if (argc > 6) argc = 6;
    args[0] = v_str(ev ? ev : "");
    for (int i = 0; i < argc; i++) args[i + 1] = argv[i];
    modn_events_method(vm, v_obj(o), argc + 1, args, 4001, "emit");
    if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
}

static Obj *msc_ee_proto(VM *vm) {
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value ec = get_property(vm, ev, "EventEmitter");
        if (!vm_stopped(vm) && ec.t == V_OBJ && ec.u.o) {
            Value p = get_property(vm, ec, "prototype");
            if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) return p.u.o;
        }
        if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return vm->object_proto;
}

static Value msc_make_event_obj(VM *vm, Obj *proto) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = proto ? proto : msc_ee_proto(vm);
    return v_obj(o);
}

static const char *msc_base_name(const char *p) {
    const char *s = p ? p : "";
    const char *sl = strrchr(s, '/');
    return sl ? sl + 1 : s;
}

static void msc_fsw_close_index(VM *vm, int idx, int emit_close) {
    if (idx < 0 || idx >= 64 || !msc_watches[idx].used) return;
    MscWatch *w = &msc_watches[idx];
    if (!w->closed) {
        w->closed = 1;
        if (w->fd >= 0) { close(w->fd); w->fd = -1; }
    }
    if (emit_close && w->obj) msc_emit(vm, w->obj, "close", 0, NULL);
    w->used = 0;
    w->obj = NULL;
    free(w->path); w->path = NULL;
}

static int msc_watch_create_obj(VM *vm, const char *path, int recursive, Value listener, int is_pwatch, Obj *pwatch_obj) {
    (void)recursive;
    int fd = inotify_init();
    if (fd < 0) return -1;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    unsigned mask = IN_MODIFY | IN_ATTRIB | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE |
                    IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF | IN_CREATE | IN_DELETE;
    int wd = inotify_add_watch(fd, path, mask);
    if (wd < 0) { int e = errno; close(fd); errno = e; return -1; }
    int idx = -1;
    for (int i = 0; i < 64; i++) if (!msc_watches[i].used) { idx = i; break; }
    if (idx < 0) { close(fd); errno = EMFILE; return -1; }
    struct stat st;
    int isdir = (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0;
    Value wv;
    if (is_pwatch && pwatch_obj) { wv = v_obj(pwatch_obj); }
    else { wv = msc_make_event_obj(vm, msc_fsw_proto); }
    MscWatch *w = &msc_watches[idx];
    memset(w, 0, sizeof(*w));
    w->used = 1; w->fd = fd; w->wd = wd; w->is_dir = isdir;
    w->obj = wv.t == V_OBJ ? wv.u.o : NULL;
    w->path = xstrdup(path ? path : "");
    if (w->obj) {
        obj_define_data(w->obj, "\001watch_index", v_num(idx), 1, 0, 1);
        obj_define_data(w->obj, "\001watch_fd", v_num(fd), 1, 0, 1);
        obj_set(w->obj, "_handle", v_undef());
    }
    if (value_is_callable_value(listener) && w->obj) {
        Value a[2]; a[0] = v_str("change"); a[1] = listener;
        modn_events_method(vm, wv, 2, a, 4001, "on");
        if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return idx;
}

static Value msc_fsw_proto_get(VM *vm);
static Value msc_watch_common(VM *vm, int argc, Value *argv, int is_pwatch) {
    msc_fsw_proto_get(vm);
    if (argc < 1) return msc_err(vm, "TypeError", "The \"filename\" argument must be of type string", "ERR_INVALID_ARG_TYPE");
    char *path = msc_to_str(vm, argv[0]);
    Value listener = v_undef();
    int enc_buf = 0;
    Obj *pwatch_obj = NULL;
    if (is_pwatch) {
        pwatch_obj = obj_new(OBJ_OBJECT);
        pwatch_obj->proto = msc_pwatch_proto;
        Value lv = modx_fn(vm, "watchCb", 15818, v_obj(pwatch_obj));
        listener = lv;
    }
    for (int i = 1; i < argc; i++) {
        if (value_is_callable_value(argv[i])) listener = argv[i];
        else if (argv[i].t == V_OBJ && argv[i].u.o) {
            Value enc = get_property(vm, argv[i], "encoding");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (enc.t == V_STR && enc.u.s && !strcmp(enc.u.s, "buffer")) enc_buf = 1;
        }
    }
    int idx = msc_watch_create_obj(vm, path, 0, listener, is_pwatch, pwatch_obj);
    if (idx >= 0 && enc_buf && !is_pwatch && msc_watches[idx].obj) obj_set(msc_watches[idx].obj, "\001watch_enc_buf", v_bool(1));
    if (idx < 0) {
        int e = errno;
        char msg[PATH_MAX + 128];
        const char *en = strerror(e);
        snprintf(msg, sizeof(msg), "%s: %s, watch '%s'", e == ENOENT ? "ENOENT" : "EINVAL", en ? en : "error", path);
        free(path);
        return msc_err(vm, "Error", msg, e == ENOENT ? "ENOENT" : "EINVAL");
    }
    free(path);
    if (is_pwatch) {
        if (pwatch_obj) obj_set(pwatch_obj, "\001watch_index", v_num(idx));
        return v_obj(pwatch_obj);
    }
    return msc_watches[idx].obj ? v_obj(msc_watches[idx].obj) : v_undef();
}

static Value msc_fsw_proto_get(VM *vm) {
    if (msc_fsw_proto) return v_obj(msc_fsw_proto);
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = msc_ee_proto(vm);
    const char *names[] = {"start","close","ref","unref",NULL};
    int modes[] = {15820, 15821, 15822, 15823};
    for (int i = 0; names[i]; i++) obj_set(p, names[i], modx_fn(vm, names[i], modes[i], v_undef()));
    Value ctor = modx_fn(vm, "FSWatcher", 15819, v_undef());
    function_define_meta(ctor.u.o, "FSWatcher", 0);
    if (ctor.t == V_OBJ && ctor.u.o) ctor.u.o->proto = vm->function_proto;
    obj_define_data(p, "constructor", ctor, 1, 0, 1);
    msc_fsw_proto = p;
    return v_obj(p);
}

static Value msc_fsw_method(VM *vm, Value thisv, int argc, Value *argv, double mode) {
    (void)argc; (void)argv;
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Obj *o = thisv.u.o;
    if (mode == 15819) { /* FSWatcher constructor (not normally called directly) */
        if (vm->native_constructing && thisv.t == V_OBJ) {
            if (!o->proto) o->proto = msc_fsw_proto ? msc_fsw_proto : msc_ee_proto(vm);
            return thisv;
        }
        return msc_err(vm, "TypeError", "Class constructor FSWatcher cannot be invoked without 'new'", "ERR_CONSTRUCT_CALL_REQUIRED");
    }
    if (mode == 15820) return thisv; /* start */
    if (mode == 15822 || mode == 15823) return thisv;
    if (mode == 15821) {
        Value iv = get_property(vm, thisv, "\001watch_index");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); iv = v_num(-1); }
        int idx = iv.t == V_NUM ? (int)iv.u.n : -1;
        msc_fsw_close_index(vm, idx, 1);
        return v_undef();
    }
    return v_undef();
}

static Value msc_stat_date(VM *vm, double ms) {
    Value d = env_get(vm->global, "Date");
    if (value_is_callable_value(d)) {
        Value arg = v_num(ms);
        Value dv = construct_value(vm, d, 1, &arg, d);
        if (!vm_stopped(vm) && dv.t == V_OBJ && dv.u.o) return dv;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return v_num(ms);
}
static Obj *msc_stat_obj(VM *vm, const struct stat *st) {
    Obj *o = obj_new(OBJ_OBJECT);
    double at = (double)st->st_atim.tv_sec * 1000.0 + (double)st->st_atim.tv_nsec / 1e6;
    double mt = (double)st->st_mtim.tv_sec * 1000.0 + (double)st->st_mtim.tv_nsec / 1e6;
    double ct = (double)st->st_ctim.tv_sec * 1000.0 + (double)st->st_ctim.tv_nsec / 1e6;
    obj_set(o, "dev", v_num((double)st->st_dev));
    obj_set(o, "ino", v_num((double)st->st_ino));
    obj_set(o, "mode", v_num((double)st->st_mode));
    obj_set(o, "nlink", v_num((double)st->st_nlink));
    obj_set(o, "uid", v_num((double)st->st_uid));
    obj_set(o, "gid", v_num((double)st->st_gid));
    obj_set(o, "rdev", v_num((double)st->st_rdev));
    obj_set(o, "size", v_num((double)st->st_size));
    obj_set(o, "blksize", v_num((double)st->st_blksize));
    obj_set(o, "blocks", v_num((double)st->st_blocks));
    obj_set(o, "atimeMs", v_num(at));
    obj_set(o, "mtimeMs", v_num(mt));
    obj_set(o, "ctimeMs", v_num(ct));
    obj_set(o, "birthtimeMs", v_num(ct));
    obj_set(o, "atime", msc_stat_date(vm, at));
    obj_set(o, "mtime", msc_stat_date(vm, mt));
    obj_set(o, "ctime", msc_stat_date(vm, ct));
    obj_set(o, "birthtime", msc_stat_date(vm, ct));
    static const struct { const char *k; int mode; } sm[] = {
        {"isFile", 15830}, {"isDirectory", 15831}, {"isSymbolicLink", 15832}, {"isFIFO", 15833},
        {"isSocket", 15834}, {"isCharacterDevice", 15835}, {"isBlockDevice", 15836}, {NULL, 0}
    };
    for (int i = 0; sm[i].k; i++) obj_set(o, sm[i].k, modx_fn(vm, sm[i].k, sm[i].mode, v_num((double)st->st_mode)));
    return o;
}

static Value msc_watch_file(VM *vm, int argc, Value *argv) {
    if (argc < 1) return msc_err(vm, "TypeError", "The \"filename\" argument must be of type string", "ERR_INVALID_ARG_TYPE");
    char *path = msc_to_str(vm, argv[0]);
    Value listener = v_undef();
    double interval = 0;
    for (int i = 1; i < argc; i++) {
        if (value_is_callable_value(argv[i])) listener = argv[i];
        else if (argv[i].t == V_OBJ && argv[i].u.o) {
            Value iv = get_property(vm, argv[i], "interval");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (iv.t == V_NUM && iv.u.n > 0) interval = iv.u.n;
        }
    }
    if (!value_is_callable_value(listener)) { free(path); return msc_err(vm, "TypeError", "The \"listener\" argument must be of type function", "ERR_INVALID_ARG_TYPE"); }
    struct stat st;
    if (stat(path, &st) != 0) { int e = errno; char msg[PATH_MAX + 128]; snprintf(msg, sizeof(msg), "%s: no such file or directory, watch '%s'", e == ENOENT ? "ENOENT" : "EINVAL", path); free(path); return msc_err(vm, "Error", msg, e == ENOENT ? "ENOENT" : "EINVAL"); }
    int idx = -1;
    for (int i = 0; i < 64; i++) if (!msc_stats[i].used) { idx = i; break; }
    if (idx < 0) { free(path); return msc_err(vm, "Error", "too many watchFile watchers", "EMFILE"); }
    Value wv = msc_make_event_obj(vm, msc_statw_proto);
    MscStatWatch *w = &msc_stats[idx];
    memset(w, 0, sizeof(*w));
    w->used = 1; w->obj = wv.t == V_OBJ ? wv.u.o : NULL;
    w->path = path;
    w->mtime_ms = (long long)st.st_mtim.tv_sec * 1000LL + (long long)st.st_mtim.tv_nsec / 1000000LL;
    w->size = (long long)st.st_size;
    w->interval_ms = (long long)interval;
    w->last_check_ms = msc_mono_ms();
    if (w->obj) {
        obj_define_data(w->obj, "\001stat_index", v_num(idx), 1, 0, 1);
        obj_set(w->obj, "listener", listener);
        Value a[2]; a[0] = v_str("change"); a[1] = listener;
        modn_events_method(vm, wv, 2, a, 4001, "on");
        if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return wv;
}

static Value msc_unwatch_file(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_undef();
    char *path = msc_to_str(vm, argv[0]);
    Value listener = argc > 1 ? argv[1] : v_undef();
    for (int i = 0; i < 64; i++) {
        if (!msc_stats[i].used) continue;
        if (strcmp(msc_stats[i].path ? msc_stats[i].path : "", path)) continue;
        if (value_is_callable_value(listener)) {
            Value lv = msc_stats[i].obj ? get_property(vm, v_obj(msc_stats[i].obj), "listener") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); lv = v_undef(); }
            if (lv.t == V_OBJ && listener.t == V_OBJ && lv.u.o == listener.u.o) {
                msc_stats[i].used = 0;
                if (msc_stats[i].obj) msc_emit(vm, msc_stats[i].obj, "stop", 0, NULL);
                free(msc_stats[i].path); msc_stats[i].path = NULL; msc_stats[i].obj = NULL;
            }
            continue;
        }
        msc_stats[i].used = 0;
        if (msc_stats[i].obj) msc_emit(vm, msc_stats[i].obj, "stop", 0, NULL);
        free(msc_stats[i].path); msc_stats[i].path = NULL; msc_stats[i].obj = NULL;
    }
    free(path);
    return v_undef();
}

static long long msc_mono_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)ts.tv_nsec / 1000000LL;
}
static void msc_stat_poll(VM *vm) {
    long long now = msc_mono_ms();
    for (int i = 0; i < 64; i++) {
        MscStatWatch *w = &msc_stats[i];
        if (!w->used) continue;
        if (w->interval_ms > 0 && w->last_check_ms > 0 && now - w->last_check_ms < w->interval_ms) continue;
        w->last_check_ms = now;
        struct stat st;
        if (stat(w->path, &st) != 0) continue;
        long long mt = (long long)st.st_mtim.tv_sec * 1000LL + (long long)st.st_mtim.tv_nsec / 1000000LL;
        long long sz = (long long)st.st_size;
        if (mt != w->mtime_ms || sz != w->size) {
            Obj *prev = msc_stat_obj(vm, &st);
            if (prev) { obj_set(prev, "size", v_num((double)w->size)); obj_set(prev, "mtimeMs", v_num((double)w->mtime_ms)); }
            Obj *curr = msc_stat_obj(vm, &st);
            w->mtime_ms = mt; w->size = sz;
            Value args[2]; args[0] = v_obj(curr); args[1] = v_obj(prev);
            msc_emit(vm, w->obj, "change", 2, args);
        }
    }
}

static void msc_process_inotify(VM *vm, int idx) {
    MscWatch *w = &msc_watches[idx];
    char buf[8192] __attribute__((aligned(__alignof__(struct inotify_event))));
    for (;;) {
        ssize_t n = read(w->fd, buf, sizeof(buf));
        if (n <= 0) break;
        ssize_t off = 0;
        while (off + (ssize_t)sizeof(struct inotify_event) <= n) {
            struct inotify_event *ev = (struct inotify_event *)(buf + off);
            off += (ssize_t)sizeof(struct inotify_event) + (ssize_t)ev->len;
            if (ev->mask & IN_IGNORED) continue;
            const char *evtype = "change";
            if (ev->mask & (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF)) evtype = "rename";
            const char *fname = (ev->len > 0 && ev->name[0]) ? ev->name : msc_base_name(w->path);
            Value args[2]; args[0] = v_str(evtype);
            int want_buf = 0;
            if (w->obj) {
                Value eb = get_property(vm, v_obj(w->obj), "\001watch_enc_buf");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); eb = v_undef(); }
                if (eb.t == V_BOOL && eb.u.b) want_buf = 1;
            }
            if (want_buf) {
                int fl = (int)strlen(fname ? fname : "");
                Value bv = modb_alloc_raw(vm, fl);
                if (bv.t == V_OBJ && bv.u.o) for (int bi = 0; bi < fl; bi++) modb_byte_set(bv.u.o, bi, (unsigned char)fname[bi]);
                args[1] = bv;
            } else args[1] = v_str(fname ? fname : "");
            msc_emit(vm, w->obj, "change", 2, args);
        }
    }
}

static int msc_has_open(void) {
    for (int i = 0; i < 64; i++) if (msc_watches[i].used || msc_stats[i].used || msc_pws[i].used) return 1;
    return 0;
}

static int msc_wait(VM *vm) {
    struct pollfd pfds[64];
    int pidx[64];
    int nf = 0;
    for (int i = 0; i < 64; i++) {
        if (msc_watches[i].used && !msc_watches[i].closed && msc_watches[i].fd >= 0) {
            pfds[nf].fd = msc_watches[i].fd; pfds[nf].events = POLLIN; pfds[nf].revents = 0;
            pidx[nf] = i; nf++;
        }
    }
    int timeout = 50;
    int r = poll(nf > 0 ? pfds : NULL, (nfds_t)nf, timeout);
    int did = 0;
    if (r > 0) {
        for (int j = 0; j < nf; j++) {
            if (pfds[j].revents & (POLLIN | POLLERR | POLLHUP)) {
                if (msc_watches[pidx[j]].used) { msc_process_inotify(vm, pidx[j]); did = 1; }
            }
        }
    }
    msc_stat_poll(vm);
    if (msc_has_open()) did = 1;
    return did;
}

static void msc_pump(VM *vm) { (void)vm; }

static Value msc_fs_watch_native(VM *vm, int argc, Value *argv) { return msc_watch_common(vm, argc, argv, 0); }

static Value msc_transcode(VM *vm, int argc, Value *argv) {
    if (argc < 3) return msc_err(vm, "TypeError", "The \"source\", \"fromEnc\" and \"toEnc\" arguments are required", "ERR_INVALID_ARG_TYPE");
    unsigned char *src = NULL; int n = 0;
    if (!modb_get_ta_bytes(vm, argv[0], &src, &n)) return msc_err(vm, "TypeError", "The first argument must be a Buffer or Uint8Array", "ERR_INVALID_ARG_TYPE");
    char *fe = msc_to_str(vm, argv[1]);
    char *te = msc_to_str(vm, argv[2]);
    char *f = fe, *t = te;
    if (!strcasecmp(f, "utf-8")) f = "utf8";
    if (!strcasecmp(t, "utf-8")) t = "utf8";
    if (!strcasecmp(f, "binary")) f = "latin1";
    if (!strcasecmp(t, "binary")) t = "latin1";
    if (!strcasecmp(f, "ucs2") || !strcasecmp(f, "ucs-2") || !strcasecmp(f, "utf-16le")) f = "utf16le";
    if (!strcasecmp(t, "ucs2") || !strcasecmp(t, "ucs-2") || !strcasecmp(t, "utf-16le")) t = "utf16le";
    int encok = 0;
    for (int i = 0; i < 2; i++) {
        const char *e = i ? t : f;
        if (!strcmp(e, "utf8") || !strcmp(e, "utf16le") || !strcmp(e, "latin1") || !strcmp(e, "ascii") || !strcmp(e, "base64") || !strcmp(e, "hex")) encok++;
    }
    if (encok < 2) {
        char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", encok == 0 ? fe : te);
        free(fe); free(te);
        return msc_err(vm, "TypeError", msg, "ERR_UNKNOWN_ENCODING");
    }
    int cap = n * 2 + 16, cp_n = 0;
    unsigned int *cp = (unsigned int *)xmalloc(sizeof(unsigned int) * (size_t)(cap > 8 ? cap : 8));
    if (!strcmp(f, "utf8")) {
        int i = 0;
        while (i < n) {
            unsigned char c = src[i++];
            unsigned int u = 0xFFFD;
            if (c < 0x80) u = c;
            else if ((c & 0xE0) == 0xC0 && i < n) { u = ((c & 0x1F) << 6) | (src[i++] & 0x3F); }
            else if ((c & 0xF0) == 0xE0 && i + 1 < n) { u = ((c & 0x0F) << 12) | ((src[i] & 0x3F) << 6) | (src[i+1] & 0x3F); i += 2; }
            else if ((c & 0xF8) == 0xF0 && i + 2 < n) { u = ((c & 0x07) << 18) | ((src[i] & 0x3F) << 12) | ((src[i+1] & 0x3F) << 6) | (src[i+2] & 0x3F); i += 3; }
            cp[cp_n++] = u;
        }
    } else if (!strcmp(f, "utf16le")) {
        int i = 0;
        while (i + 1 < n) {
            unsigned int u = (unsigned int)src[i] | ((unsigned int)src[i+1] << 8);
            i += 2;
            if (u >= 0xD800 && u <= 0xDBFF && i + 1 < n) {
                unsigned int lo = (unsigned int)src[i] | ((unsigned int)src[i+1] << 8);
                if (lo >= 0xDC00 && lo <= 0xDFFF) { u = 0x10000 + (((u - 0xD800) << 10) | (lo - 0xDC00)); i += 2; }
            }
            cp[cp_n++] = u;
        }
        if (i < n) cp[cp_n++] = 0xFFFD;
    } else if (!strcmp(f, "hex")) {
        for (int i = 0; i + 1 < n; i += 2) {
            int hi = src[i], lo = src[i+1];
            int hv = hi >= '0' && hi <= '9' ? hi - '0' : (hi >= 'a' && hi <= 'f' ? hi - 'a' + 10 : (hi >= 'A' && hi <= 'F' ? hi - 'A' + 10 : -1));
            int lv = lo >= '0' && lo <= '9' ? lo - '0' : (lo >= 'a' && lo <= 'f' ? lo - 'a' + 10 : (lo >= 'A' && lo <= 'F' ? lo - 'A' + 10 : -1));
            if (hv >= 0 && lv >= 0) cp[cp_n++] = (unsigned int)((hv << 4) | lv);
        }
    } else if (!strcmp(f, "base64")) {
        int vals[4], vn = 0;
        for (int i = 0; i < n; i++) {
            int c = src[i], v = -1;
            if (c >= 'A' && c <= 'Z') v = c - 'A';
            else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
            else if (c >= '0' && c <= '9') v = c - '0' + 52;
            else if (c == '+') v = 62; else if (c == '/') v = 63; else if (c == '=') v = -2; else continue;
            if (v == -2) break;
            vals[vn++] = v;
            if (vn == 4) { cp[cp_n++] = (unsigned)((vals[0] << 18) | (vals[1] << 12) | (vals[2] << 6) | vals[3]); vn = 0; }
        }
        if (vn >= 2) cp[cp_n++] = (unsigned)((vals[0] << 18) | (vals[1] << 12) | (vn > 2 ? vals[2] << 6 : 0));
    } else { /* latin1 / ascii */
        for (int i = 0; i < n; i++) cp[cp_n++] = (!strcmp(f, "ascii") ? (src[i] & 0x7f) : src[i]);
    }
    Buf out; buf_init(&out);
    if (!strcmp(t, "utf8")) {
        for (int i = 0; i < cp_n; i++) {
            unsigned int u = cp[i];
            if (u <= 0x7F) buf_putc(&out, (char)u);
            else if (u <= 0x7FF) { buf_putc(&out, (char)(0xC0 | (u >> 6))); buf_putc(&out, (char)(0x80 | (u & 0x3F))); }
            else if (u <= 0xFFFF) { buf_putc(&out, (char)(0xE0 | (u >> 12))); buf_putc(&out, (char)(0x80 | ((u >> 6) & 0x3F))); buf_putc(&out, (char)(0x80 | (u & 0x3F))); }
            else { buf_putc(&out, (char)(0xF0 | (u >> 18))); buf_putc(&out, (char)(0x80 | ((u >> 12) & 0x3F))); buf_putc(&out, (char)(0x80 | ((u >> 6) & 0x3F))); buf_putc(&out, (char)(0x80 | (u & 0x3F))); }
        }
    } else if (!strcmp(t, "utf16le")) {
        for (int i = 0; i < cp_n; i++) {
            unsigned int u = cp[i];
            if (u >= 0x10000) { u -= 0x10000; unsigned hi = 0xD800 + (u >> 10), lo = 0xDC00 + (u & 0x3FF); buf_putc(&out, (char)(hi & 0xFF)); buf_putc(&out, (char)(hi >> 8)); buf_putc(&out, (char)(lo & 0xFF)); buf_putc(&out, (char)(lo >> 8)); }
            else { buf_putc(&out, (char)(u & 0xFF)); buf_putc(&out, (char)((u >> 8) & 0xFF)); }
        }
    } else if (!strcmp(t, "latin1") || !strcmp(t, "ascii")) {
        for (int i = 0; i < cp_n; i++) { unsigned int u = cp[i]; if (!strcmp(t, "ascii")) u &= 0x7f; buf_putc(&out, (char)(u & 0xFF)); }
    } else if (!strcmp(t, "hex")) {
        static const char hx[] = "0123456789abcdef";
        for (int i = 0; i < cp_n; i++) { unsigned u = cp[i] & 0xFF; buf_putc(&out, hx[u >> 4]); buf_putc(&out, hx[u & 15]); }
    } else if (!strcmp(t, "base64")) {
        static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < cp_n; i += 3) {
            unsigned a = cp[i] & 0xFF, b = i + 1 < cp_n ? (cp[i+1] & 0xFF) : 0, c = i + 2 < cp_n ? (cp[i+2] & 0xFF) : 0;
            buf_putc(&out, b64[a >> 2]); buf_putc(&out, b64[((a & 3) << 4) | (b >> 4)]);
            buf_putc(&out, i + 1 < cp_n ? b64[((b & 15) << 2) | (c >> 6)] : '=');
            buf_putc(&out, i + 2 < cp_n ? b64[c & 63] : '=');
        }
    }
    free(cp); free(fe); free(te);
    Value r = modb_alloc_raw(vm, (int)out.len);
    if (r.t == V_OBJ && r.u.o) for (size_t i = 0; i < out.len; i++) modb_byte_set(r.u.o, (int)i, (unsigned char)out.data[i]);
    free(out.data);
    return r;
}

static Value msc_open_as_blob(VM *vm, int argc, Value *argv) {
    if (argc < 1) return msc_err(vm, "TypeError", "The \"path\" argument must be of type string", "ERR_INVALID_ARG_TYPE");
    char *path = msc_to_str(vm, argv[0]);
    Obj *p = promise_new(vm);
    Value pv = v_obj(p);
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        int e = errno;
        char msg[PATH_MAX + 128];
        snprintf(msg, sizeof(msg), "%s: %s, open '%s'", e == ENOENT ? "ENOENT" : "EIO", strerror(e), path);
        free(path);
        Value er = modx_make_error(vm, "Error", msg, e == ENOENT ? "ENOENT" : "EIO");
        promise_settle(vm, p, 2, er);
        return pv;
    }
    Buf b; buf_init(&b);
    char tmp[8192]; ssize_t r;
    while ((r = read(fd, tmp, sizeof(tmp))) > 0) buf_append_n(&b, tmp, (size_t)r);
    close(fd); free(path);
    Value bufv = modb_alloc_raw(vm, (int)b.len);
    if (bufv.t == V_OBJ && bufv.u.o) for (size_t i = 0; i < b.len; i++) modb_byte_set(bufv.u.o, (int)i, (unsigned char)b.data[i]);
    free(b.data);
    int blen = 0;
    unsigned char *bp = NULL;
    if (modb_get_ta_bytes(vm, bufv, &bp, &blen)) {
        Value blob = blob_new_from_bytes(vm, bp, blen, "");
        promise_resolve_value(vm, p, blob);
    } else {
        promise_resolve_value(vm, p, bufv);
    }
    return pv;
}

static Value msc_pwatch_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (mode == 15816) return msc_watch_common(vm, argc, argv, 1);
    if (mode == 15817) return v_undef();
    if (mode == 15818) { /* fs.watch callback for promises.watch */
        Value it = modx_fn_data(vm, fn);
        if (it.t == V_OBJ && it.u.o) {
            Value pend = get_property(vm, it, "\001pending");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pend = v_undef(); }
            Obj *ev = obj_new(OBJ_OBJECT); ev->proto = vm->object_proto;
            obj_set(ev, "eventType", argc > 0 ? argv[0] : v_str("change"));
            obj_set(ev, "filename", argc > 1 ? argv[1] : v_str(""));
            Obj *reso = obj_new(OBJ_OBJECT); reso->proto = vm->object_proto;
            Value res = v_obj(reso);
            obj_set(res.u.o, "value", v_obj(ev)); obj_set(res.u.o, "done", v_bool(0));
            if (pend.t == V_OBJ && pend.u.o && pend.u.o->type == OBJ_ARRAY && pend.u.o->len > 0) {
                Value pv = pend.u.o->items[0];
                for (int i = 0; i + 1 < pend.u.o->len; i++) pend.u.o->items[i] = pend.u.o->items[i + 1];
                pend.u.o->len--;
                if (pv.t == V_OBJ && pv.u.o) promise_resolve_value(vm, pv.u.o, res);
            } else {
                Value q = get_property(vm, it, "\001queue");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); q = v_undef(); }
                if (q.t != V_OBJ || !q.u.o) { q = v_obj(obj_new(OBJ_ARRAY)); obj_set(it.u.o, "\001queue", q); }
                array_push_raw(q.u.o, res);
            }
        }
        return v_undef();
    }
    if (mode == 15824) { /* next() */
        Value q = get_property(vm, thisv, "\001queue");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); q = v_undef(); }
        Obj *p = promise_new(vm);
        if (q.t == V_OBJ && q.u.o && q.u.o->type == OBJ_ARRAY && q.u.o->len > 0) {
            Value res = q.u.o->items[0];
            for (int i = 0; i + 1 < q.u.o->len; i++) q.u.o->items[i] = q.u.o->items[i + 1];
            q.u.o->len--;
            promise_resolve_value(vm, p, res);
        } else {
            Value pend = get_property(vm, thisv, "\001pending");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pend = v_undef(); }
            if (pend.t != V_OBJ || !pend.u.o) {
                Obj *pa = obj_new(OBJ_ARRAY);
                obj_set(thisv.u.o, "\001pending", v_obj(pa));
                pend = v_obj(pa);
            }
            array_push_raw(pend.u.o, v_obj(p));
        }
        return v_obj(p);
    }
    if (mode == 15825) { /* return() */
        Value idx = get_property(vm, thisv, "\001watch_index");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); idx = v_num(-1); }
        msc_fsw_close_index(vm, idx.t == V_NUM ? (int)idx.u.n : -1, 0);
        Obj *p = promise_new(vm);
        Value done = v_obj(obj_new(OBJ_OBJECT));
        obj_set(done.u.o, "value", v_undef()); obj_set(done.u.o, "done", v_bool(1));
        promise_resolve_value(vm, p, done);
        return v_obj(p);
    }
    if (mode == 15826) return thisv; /* [Symbol.asyncIterator] */
    return v_undef();
}

static Value msc_pwatch_get_proto(VM *vm) {
    if (msc_pwatch_proto) return v_obj(msc_pwatch_proto);
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    obj_set(p, "next", modx_fn(vm, "next", 15824, v_undef()));
    obj_set(p, "return", modx_fn(vm, "return", 15825, v_undef()));
    obj_set(p, "Symbol.\037asyncIterator", modx_fn(vm, "[Symbol.asyncIterator]", 15826, v_undef()));
    msc_pwatch_proto = p;
    return v_obj(p);
}

static Value msc_pwatch_obj(VM *vm, int argc, Value *argv) {
    Value itv = msc_make_event_obj(vm, msc_pwatch_proto ? msc_pwatch_proto : msc_pwatch_get_proto(vm).u.o);
    Obj *it = itv.u.o;
    obj_set(it, "\001queue", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(it, "\001pending", v_obj(obj_new(OBJ_ARRAY)));
    Value cb = modx_fn(vm, "watchCb", 15818, itv);
    /* temporarily route fs.watch creation with a custom native listener */
    if (argc < 1) return msc_err(vm, "TypeError", "The \"filename\" argument must be of type string", "ERR_INVALID_ARG_TYPE");
    char *path = msc_to_str(vm, argv[0]);
    int idx = msc_watch_create_obj(vm, path, 0, cb, 0, NULL);
    if (idx < 0) { int e = errno; char msg[PATH_MAX + 128]; snprintf(msg, sizeof(msg), "%s: %s, watch '%s'", e == ENOENT ? "ENOENT" : "EINVAL", strerror(e), path); free(path); return msc_err(vm, "Error", msg, e == ENOENT ? "ENOENT" : "EINVAL"); }
    free(path);
    obj_set(it, "\001watch_index", v_num(idx));
    return itv;
}

static Value msc_repl_writer(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_str("undefined");
    Value obj = argv[0];
    if (obj.t == V_STR) {
        const char *s = obj.u.s ? obj.u.s : "";
        Buf b; buf_init(&b);
        buf_putc(&b, '\'');
        for (const char *p = s; *p; p++) {
            if (*p == '\'' || *p == '\\') { buf_putc(&b, '\\'); buf_putc(&b, *p); }
            else if (*p == '\n') { buf_putc(&b, '\\'); buf_putc(&b, 'n'); }
            else buf_putc(&b, *p);
        }
        buf_putc(&b, '\'');
        char *c = (char *)xmalloc(b.len + 1); memcpy(c, b.data ? b.data : "", b.len); c[b.len] = 0;
        free(b.data); Value r = v_str(c); free(c); return r;
    }
    Value utilv = mod_node_builtin_exports(vm, "util");
    if (utilv.t == V_OBJ && utilv.u.o) {
        Value insp = get_property(vm, utilv, "inspect");
        if (!vm_stopped(vm) && value_is_callable_value(insp)) {
            Value a[1]; a[0] = obj;
            Value r = call_value(vm, insp, utilv, 1, a);
            if (!vm_stopped(vm)) return r;
            vm->throwing = 0; vm->thrown = v_undef();
        } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    Value s = value_to_string(vm, obj);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_str(""); }
    return s;
}

static Value msc_is_valid_syntax(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_bool(0);
    char *src = msc_to_str(vm, argv[0]);
    int allow_return = 0;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value ar = get_property(vm, argv[1], "allowReturnOutsideFunction");
        if (!vm_stopped(vm) && ar.t == V_BOOL) allow_return = ar.u.b;
        if (vm_stopped(vm) && vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (!allow_return) {
        const char *p = src;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (!strncmp(p, "return", 6) && (p[6] == ' ' || p[6] == '\t' || p[6] == ';' || p[6] == '\n' || p[6] == 0)) {
            free(src); return v_bool(0);
        }
    }
    Value fnc = env_get(vm->global, "Function");
    int ok = 1;
    if (fnc.t != V_UNDEF && value_is_callable_value(fnc)) {
        Value a[1]; a[0] = v_str(src);
        call_value(vm, fnc, v_undef(), 1, a);
        if (vm_stopped(vm)) { ok = 0; vm->throwing = 0; vm->thrown = v_undef(); }
    }
    free(src);
    return v_bool(ok);
}

static Value msc_recoverable_ctor(VM *vm, Value thisv, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor Recoverable cannot be invoked without 'new'");
        return v_undef();
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (!self) return v_undef();
    Value pv = msc_recov_proto ? v_obj(msc_recov_proto) : v_undef();
    if (pv.t == V_OBJ && pv.u.o && !self->proto) self->proto = pv.u.o;
    obj_set(self, "err", argc > 0 ? argv[0] : v_undef());
    obj_set(self, "message", v_str(""));
    obj_set(self, "name", v_str("SyntaxError"));
    return thisv;
}

/* -------- misc small API implementations -------- */
static Value msc_misc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (mode == 15801) { /* Recoverable ctor */
        return msc_recoverable_ctor(vm, thisv, argc, argv);
    }
    if (mode == 15802) return msc_repl_writer(vm, argc, argv);
    if (mode == 15803) return msc_is_valid_syntax(vm, argc, argv);
    if (mode == 15804) return msc_transcode(vm, argc, argv);
    if (mode == 15805) { /* resolveObjectURL */
        if (argc < 1 || argv[0].t != V_STR || !vm->global_object) return v_undef();
        Value mv = get_property(vm, v_obj(vm->global_object), "\001blob_urls");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (mv.t != V_OBJ || !mv.u.o) return v_undef();
        const char *url = argv[0].u.s ? argv[0].u.s : "";
        if (strncmp(url, "blob:", 5)) return v_undef();
        Value bv = get_property(vm, mv, url);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        if (bv.t == V_UNDEF) return v_undef();
        Obj *b = bv.t == V_OBJ ? bv.u.o : NULL;
        if (!b || !b->is_blob) return v_undef();
        return blob_new_from_bytes(vm, b->blob_data, b->blob_size, b->blob_type ? b->blob_type : "");
    }
    if (mode == 15806) return v_undef(); /* _forkChild placeholder */
    if (mode == 15807) return v_undef(); /* dgram._createSocketHandle placeholder */
    if (mode == 15808) return thisv; /* timers active/enroll/unenroll helpers */
    if (mode == 15809) { /* querystring.unescapeBuffer */
        if (argc < 1) return modb_alloc_raw(vm, 0);
        char *s = msc_to_str(vm, argv[0]);
        size_t sl = strlen(s);
        unsigned char *out = (unsigned char *)xmalloc(sl + 1); size_t n = 0;
        for (size_t i = 0; i < sl; i++) {
            if (s[i] == '+') out[n++] = ' ';
            else if (s[i] == '%' && i + 2 < sl) {
                int hi = s[i+1], lo = s[i+2];
                int hv = hi >= '0' && hi <= '9' ? hi - '0' : (hi >= 'a' && hi <= 'f' ? hi - 'a' + 10 : (hi >= 'A' && hi <= 'F' ? hi - 'A' + 10 : -1));
                int lv = lo >= '0' && lo <= '9' ? lo - '0' : (lo >= 'a' && lo <= 'f' ? lo - 'a' + 10 : (lo >= 'A' && lo <= 'F' ? lo - 'A' + 10 : -1));
                if (hv >= 0 && lv >= 0) { out[n++] = (unsigned char)((hv << 4) | lv); i += 2; }
                else out[n++] = (unsigned char)s[i];
            } else out[n++] = (unsigned char)s[i];
        }
        Value r = modb_alloc_raw(vm, (int)n);
        if (r.t == V_OBJ && r.u.o) for (size_t i = 0; i < n; i++) modb_byte_set(r.u.o, (int)i, out[i]);
        free(out); free(s);
        return r;
    }
    if (mode == 15810) return msc_watch_common(vm, argc, argv, 0); /* fs.watch */
    if (mode == 15811) return msc_watch_file(vm, argc, argv);
    if (mode == 15812) return msc_unwatch_file(vm, argc, argv);
    if (mode == 15813) { /* _toUnixTimestamp */
        if (argc < 1) return v_num(NAN);
        Value v = argv[0];
        if (v.t == V_OBJ && v.u.o) {
            Value gett = get_property(vm, v, "getTime");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (!vm_stopped(vm) && value_is_callable_value(gett)) {
                Value r = call_value(vm, gett, v, 0, NULL);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_num(NAN); }
                if (r.t == V_NUM) return v_num(floor(r.u.n / 1000.0));
            }
        }
        if (v.t == V_NUM) return v_num(v.u.n);
        return v_num(floor(value_to_number(v) / 1000.0));
    }
    if (mode == 15814) return v_undef(); /* lchmod undefined on Linux */
    if (mode == 15815) return msc_open_as_blob(vm, argc, argv);
    if (mode == 15816 || mode == 15817 || mode == 15818 || mode == 15824 || mode == 15825 || mode == 15826)
        return msc_pwatch_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode == 15819 || (mode >= 15820 && mode <= 15823)) return msc_fsw_method(vm, thisv, argc, argv, mode);
    if (mode == 15831) { /* fs.promises.watch */
        Value it = msc_pwatch_obj(vm, argc, argv);
        if (vm_stopped(vm)) return v_undef();
        return it;
    }
    if (mode == 15832) { /* _makeLong */
        if (argc < 1) return v_str("");
        char *s = msc_to_str(vm, argv[0]);
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value sep = get_property(vm, thisv, "sep");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sep = v_undef(); }
            if (sep.t == V_STR && sep.u.s && sep.u.s[0] == '\\') {
                if ((s[0] && s[1] == ':') || s[0] == '\\') {
                    char out[PATH_MAX + 16]; snprintf(out, sizeof(out), "\\\\?\\%s", s);
                    free(s); return v_str(out);
                }
            }
        }
        Value r = v_str(s); free(s); return r;
    }
    if (mode == 15833) { /* timers active/unrefActive/enroll/unenroll */
        return argc > 0 ? argv[0] : v_undef();
    }
    if (mode >= 15830 && mode <= 15836) {
        Value mv = modx_fn_data(vm, fn);
        unsigned m = (mv.t == V_NUM) ? (unsigned)mv.u.n : 0;
        unsigned ft = m & 0170000u;
        int res = 0;
        if (mode == 15830) res = (ft == 0100000u);
        else if (mode == 15831) res = (ft == 0040000u);
        else if (mode == 15832) res = (ft == 0120000u);
        else if (mode == 15833) res = (ft == 0010000u);
        else if (mode == 15834) res = (ft == 0140000u);
        else if (mode == 15835) res = (ft == 0020000u);
        else if (mode == 15836) res = (ft == 0060000u);
        return v_bool(res);
    }
    return v_undef();
}

/* Hook called after any builtin module object is constructed. */
static void msc_augment_module(VM *vm, const char *name, Obj *m) {
    if (!vm || !name || !m) return;
    if (!strcmp(name, "fs") || !strcmp(name, "fs/promises")) {
        if (!strcmp(name, "fs")) {
            struct { const char *k; double mode; } add[] = {
                {"_toUnixTimestamp", 15813}, {"watch", 15810}, {"watchFile", 15811},
                {"unwatchFile", 15812}, {"lchmod", 15814}, {"openAsBlob", 15815}, {NULL, 0}
            };
            for (int i = 0; add[i].k; i++) {
                if (!obj_find_prop(m, add[i].k)) obj_set(m, add[i].k, modx_fn(vm, add[i].k, add[i].mode, v_undef()));
            }
            Prop *pp = obj_find_prop(m, "promises");
            if (pp && pp->val.t == V_OBJ && pp->val.u.o) {
                Obj *p = pp->val.u.o;
                if (!obj_find_prop(p, "watch")) obj_set(p, "watch", modx_fn(vm, "watch", 15831, v_undef()));
            }
        } else {
            if (!obj_find_prop(m, "watch")) obj_set(m, "watch", modx_fn(vm, "watch", 15831, v_undef()));
        }
    } else if (!strcmp(name, "repl")) {
        Value sub = env_get(vm->global, "Symbol");
        Value sloppy = v_undef(), strict = v_undef();
        if (sub.t != V_UNDEF && value_is_callable_value(sub)) {
            Value d1 = v_str("repl-sloppy"), d2 = v_str("repl-strict");
            sloppy = call_value(vm, sub, v_undef(), 1, &d1);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sloppy = v_undef(); }
            strict = call_value(vm, sub, v_undef(), 1, &d2);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); strict = v_undef(); }
        }
        /* recover existing ReplServer ctor */
        Value oldc = v_undef();
        Prop *op = obj_find_prop(m, "ReplServer");
        if (op) oldc = op->val;
            if (msc_recov_ctor.t != V_OBJ) {
            if (!msc_recov_proto) {
                Obj *p = obj_new(OBJ_OBJECT);
                Value syn = env_get(vm->global, "SyntaxError");
                Obj *sp = vm->object_proto;
                if (syn.t == V_OBJ && syn.u.o) {
                    Value spv = get_property(vm, syn, "prototype");
                    if (!vm_stopped(vm) && spv.t == V_OBJ && spv.u.o) sp = spv.u.o;
                    else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                }
                p->proto = sp;
                p->name = NULL;
                msc_recov_proto = p;
            }
            msc_recov_ctor = modx_fn(vm, "Recoverable", 15801, v_undef());
            if (msc_recov_ctor.t == V_OBJ && msc_recov_ctor.u.o) {
                function_define_meta(msc_recov_ctor.u.o, "Recoverable", 1);
                obj_set(msc_recov_ctor.u.o, "prototype", v_obj(msc_recov_proto));
                Prop *rp = obj_find_prop(msc_recov_ctor.u.o, "prototype"); if (rp) rp->enumerable = 0;
                obj_define_data(msc_recov_proto, "constructor", msc_recov_ctor, 1, 0, 1);
            }
        }
        if (op) {
            Prop **pp = &m->props;
            while (*pp) {
                if (!strcmp((*pp)->key, "ReplServer")) {
                    Prop *dead = *pp;
                    *pp = dead->next;
                    free(dead->key); free(dead);
                    break;
                }
                pp = &(*pp)->next;
            }
            op = NULL;
        }
        Value wfn = modx_fn(vm, "writer", 15802, v_undef());
        if (wfn.t == V_OBJ && wfn.u.o) mma_fn_meta(wfn.u.o, "writer", 1);
        obj_set(m, "writer", wfn);
        if (oldc.t == V_OBJ && oldc.u.o) {
            function_define_meta(oldc.u.o, "REPLServer", 6);
            oldc.u.o->name = xstrdup("REPLServer");
            { Prop *np = obj_find_prop(oldc.u.o, "name"); if (np) np->val = v_str("REPLServer");
              Prop *lp = obj_find_prop(oldc.u.o, "length"); if (lp) lp->val = v_num(6); }
            obj_set(m, "REPLServer", oldc);
            Value pv = get_property(vm, oldc, "prototype");
            if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
                Obj *p = pv.u.o;
                const char *need[] = {"createContext","resetContext","complete","completeOnEditorMode",NULL};
                for (int i = 0; need[i]; i++) if (!obj_find_prop(p, need[i])) {
                    Value f = modx_fn(vm, need[i], 12848, oldc);
                    obj_set(p, need[i], f);
                }
                Prop *w = obj_find_prop(p, "write"); if (w) w->enumerable = 0;
                Prop *pr = obj_find_prop(p, "prompt"); if (pr) pr->enumerable = 0;
                Prop *gp = obj_find_prop(p, "getPrompt"); if (gp) gp->enumerable = 0;
            } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        obj_set(m, "REPL_MODE_SLOPPY", sloppy.t != V_UNDEF ? sloppy : v_undef());
        obj_set(m, "REPL_MODE_STRICT", strict.t != V_UNDEF ? strict : v_undef());
        if (msc_recov_ctor.t == V_OBJ && msc_recov_ctor.u.o) mma_fn_meta(msc_recov_ctor.u.o, "Recoverable", 1);
        obj_set(m, "Recoverable", msc_recov_ctor);
        Value isv = modx_fn(vm, "isValidSyntax", 15803, v_undef());
        if (isv.t == V_OBJ && isv.u.o) mma_fn_meta(isv.u.o, "isValidSyntax", 1);
        obj_set(m, "isValidSyntax", isv);
        {
            Value gbm = modx_fn(vm, "get", 16943, v_undef());
            Value sbm = modx_fn(vm, "set", 16944, v_undef());
            Value gbl = modx_fn(vm, "get", 16945, v_undef());
            Value sbl = modx_fn(vm, "set", 16946, v_undef());
            if (gbm.t == V_OBJ && gbm.u.o) mma_fn_meta(gbm.u.o, "", 0);
            if (sbm.t == V_OBJ && sbm.u.o) mma_fn_meta(sbm.u.o, "", 1);
            if (gbl.t == V_OBJ && gbl.u.o) mma_fn_meta(gbl.u.o, "", 0);
            if (sbl.t == V_OBJ && sbl.u.o) mma_fn_meta(sbl.u.o, "", 1);
            obj_define_accessor(m, "builtinModules", gbm, sbm);
            obj_define_accessor(m, "_builtinLibs", gbl, sbl);
            Prop *p = obj_find_prop(m, "builtinModules"); if (p) { p->enumerable = 0; p->configurable = 1; }
            p = obj_find_prop(m, "_builtinLibs"); if (p) { p->enumerable = 0; p->configurable = 1; }
        }
    } else if (!strcmp(name, "async_hooks")) {
        Prop *a1 = obj_find_prop(m, "asyncId"); if (a1) a1->enumerable = 0;
        Prop *a2 = obj_find_prop(m, "async_hooks"); if (a2) a2->enumerable = 0;
        if (!obj_find_prop(m, "executionAsyncResource")) {
            Value f = modx_fn(vm, "executionAsyncResource", 15840, v_undef());
            obj_set(m, "executionAsyncResource", f);
        }
        if (!obj_find_prop(m, "asyncWrapProviders")) {
            static const char *prov[] = {"NONE","DIRHANDLE","DNSCHANNEL","ELDHISTOGRAM","FILEHANDLE","FILEHANDLECLOSEREQ","BLOBREADER","FSEVENTWRAP","FSREQCALLBACK","FSREQPROMISE","GETADDRINFOREQWRAP","GETNAMEINFOREQWRAP","HEAPSNAPSHOT","HTTP2SESSION","HTTP2STREAM","HTTP2PING","HTTP2SETTINGS","HTTPINCOMINGMESSAGE","HTTPCLIENTREQUEST","JSSTREAM","JSUDPWRAP","MESSAGEPORT","PIPECONNECTWRAP","PIPESERVERWRAP","PIPEWRAP","PROCESSWRAP","PROMISE","QUERYWRAP","QUIC_ENDPOINT","QUIC_LOGSTREAM","QUIC_PACKET","QUIC_SESSION","QUIC_STREAM","QUIC_UDP","SHUTDOWNWRAP","SIGNALWRAP","STATWATCHER","STREAMPIPE","TCPCONNECTWRAP","TCPSERVERWRAP","TCPWRAP","TTYWRAP","UDPSENDWRAP","UDPWRAP","SIGINTWATCHDOG","WORKER","WORKERCPUPROFILE","WORKERCPUUSAGE","WORKERHEAPSNAPSHOT","WORKERHEAPSTATISTICS","WRITEWRAP","ZLIB","CHECKPRIMEREQUEST","PBKDF2REQUEST","KEYPAIRGENREQUEST","KEYGENREQUEST","KEYEXPORTREQUEST","CIPHERREQUEST","DERIVEBITSREQUEST","HASHREQUEST","RANDOMBYTESREQUEST","RANDOMPRIMEREQUEST","SCRYPTREQUEST","SIGNREQUEST","TLSWRAP","VERIFYREQUEST",NULL};
            Obj *p = obj_new(OBJ_OBJECT);
            for (int i = 0; prov[i]; i++) {
                int val = i + 1;
                if (!strcmp(prov[i], "NONE")) val = 0;
                else if (!strcmp(prov[i], "PROMISE")) val = 26;
                else if (!strcmp(prov[i], "TCPWRAP")) val = 40;
                obj_set(p, prov[i], v_num(val));
            }
            obj_set(m, "asyncWrapProviders", v_obj(p));
        }
    } else if (!strcmp(name, "buffer")) {    } else if (!strcmp(name, "buffer")) {
        /* rebuild export order */
        Obj *buf = NULL; Prop *bp = obj_find_prop(m, "Buffer"); if (bp) buf = bp->val.t == V_OBJ ? bp->val.u.o : NULL;
        (void)buf;
        /* existing builder already placed Buffer/SlowBuffer; just add Blob/File/resolveObjectURL if missing */
        if (!obj_find_prop(m, "resolveObjectURL")) obj_set(m, "resolveObjectURL", modx_fn(vm, "resolveObjectURL", 15805, v_undef()));
        Value bv = env_get(vm->global, "Blob");
        if (bv.t != V_UNDEF && !obj_find_prop(m, "Blob")) obj_set(m, "Blob", bv);
        Value fv = env_get(vm->global, "File");
        if (fv.t != V_UNDEF && !obj_find_prop(m, "File")) obj_set(m, "File", fv);
    } else if (!strcmp(name, "timers")) {
        const char *ks[] = {"_unrefActive","active","enroll","unenroll",NULL};
        for (int i = 0; ks[i]; i++) if (!obj_find_prop(m, ks[i])) obj_set(m, ks[i], modx_fn(vm, ks[i], 15833, v_undef()));
    } else if (!strcmp(name, "querystring")) {
        if (!obj_find_prop(m, "unescapeBuffer")) obj_set(m, "unescapeBuffer", modx_fn(vm, "unescapeBuffer", 15809, v_undef()));
    } else if (!strcmp(name, "child_process")) {
        if (!obj_find_prop(m, "_forkChild")) obj_set(m, "_forkChild", modx_fn(vm, "_forkChild", 15806, v_undef()));
    } else if (!strcmp(name, "dgram")) {
        if (!obj_find_prop(m, "_createSocketHandle")) obj_set(m, "_createSocketHandle", modx_fn(vm, "_createSocketHandle", 15807, v_undef()));
    } else if (!strcmp(name, "constants")) {
        if (!obj_find_prop(m, "defaultCipherList")) obj_set(m, "defaultCipherList", v_str("TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256:TLS_AES_128_GCM_SHA256:ECDHE-RSA-AES128-GCM-SHA256:ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-AES256-GCM-SHA384:DHE-RSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-SHA256:DHE-RSA-AES128-SHA256:ECDHE-RSA-AES256-SHA384:DHE-RSA-AES256-SHA384:ECDHE-RSA-AES256-SHA256:DHE-RSA-AES256-SHA256:HIGH:!aNULL:!eNULL:!EXPORT:!DES:!RC4:!MD5:!PSK:!SRP:!CAMELLIA"));
    } else if (!strcmp(name, "path") || !strcmp(name, "path/posix") || !strcmp(name, "path/win32")) {
        if (!strcmp(name, "path")) {
            Value pp = get_property(vm, v_obj(m), "posix");
            if (!vm_stopped(vm) && pp.t == V_OBJ && pp.u.o) {
                if (!obj_find_prop(pp.u.o, "_makeLong")) obj_set(pp.u.o, "_makeLong", modx_fn(vm, "_makeLong", 15832, pp));
                Prop *wp = obj_find_prop(m, "win32");
                if (wp && wp->val.t == V_OBJ && wp->val.u.o && !obj_find_prop(wp->val.u.o, "_makeLong"))
                    obj_set(wp->val.u.o, "_makeLong", modx_fn(vm, "_makeLong", 15832, wp->val));
                if (!obj_find_prop(m, "_makeLong")) obj_set(m, "_makeLong", modx_fn(vm, "_makeLong", 15832, pp));
            } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (!obj_find_prop(m, "_makeLong")) obj_set(m, "_makeLong", modx_fn(vm, "_makeLong", 15832, v_obj(m)));
        } else {
            if (!obj_find_prop(m, "_makeLong")) obj_set(m, "_makeLong", modx_fn(vm, "_makeLong", 15832, v_obj(m)));
            if (!obj_find_prop(m, "posix")) obj_set(m, "posix", v_obj(m));
            if (!obj_find_prop(m, "win32")) obj_set(m, "win32", v_obj(m));
        }
    } else if (!strcmp(name, "repl")) {
        /* handled above */
    } else if (!strcmp(name, "stream/consumers")) {
        Prop *bp = obj_find_prop(m, "bytes"); if (bp) bp->enumerable = 0;
    } else if (!strcmp(name, "util/types")) {
        Prop *fp = obj_find_prop(m, "isFunction"); if (fp) fp->enumerable = 0;
    }
    if (!strncmp(name, "_stream_", 8)) {
        if (!strcmp(name, "_stream_readable")) {
            const char *need[] = {"ReadableState","_fromList","fromWeb","toWeb","wrap",NULL};
            for (int i = 0; need[i]; i++) if (!obj_find_prop(m, need[i])) {
                double md = !strcmp(need[i], "ReadableState") ? 15842 : 15841;
                obj_set(m, need[i], modx_fn(vm, need[i], md, v_undef()));
            }
        } else if (!strcmp(name, "_stream_writable")) {
            const char *need[] = {"WritableState","fromWeb","toWeb",NULL};
            for (int i = 0; need[i]; i++) if (!obj_find_prop(m, need[i])) obj_set(m, need[i], modx_fn(vm, need[i], 15841, v_undef()));
        } else if (!strcmp(name, "_stream_duplex")) {
            const char *need[] = {"from","fromWeb","toWeb",NULL};
            for (int i = 0; need[i]; i++) if (!obj_find_prop(m, need[i])) obj_set(m, need[i], modx_fn(vm, need[i], 15841, v_undef()));
        } else if (!strcmp(name, "_stream_transform")) {
            Prop *fp = obj_find_prop(m, "from"); if (fp) fp->enumerable = 0;
        }
    }
}

static Value msc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode >= 15840 && mode < 15843) {
        if (mode == 15840) return v_obj(obj_new(OBJ_OBJECT)); /* executionAsyncResource */
        if (mode == 15842) {
            Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
            Value ctor = modx_fn(vm, "ReadableState", 15842, v_undef());
            function_define_meta(ctor.u.o, "ReadableState", 1);
            obj_define_data(o, "constructor", ctor, 1, 0, 1);
            return v_obj(o);
        }
        return thisv;
    }
    return msc_misc_native(vm, thisv, argc, argv, mode, name, fn);
}
