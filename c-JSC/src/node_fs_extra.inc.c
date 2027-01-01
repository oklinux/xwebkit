/* ===================== Node fs extra: fd ops, streams, promises FileHandle, Dir, cp, glob ===================== */
#include <sys/vfs.h>
#include <sys/time.h>
#include <fnmatch.h>

static void modfs_bputs(Buf *b, const char *s) { if (!s) return; while (*s) buf_putc(b, *s++); }
static void modfs_buf_append(Buf *b, const unsigned char *p, size_t n) { for (size_t i = 0; i < n; i++) buf_putc(b, (char)p[i]); }
static const char *modfs_enc_name(int enc) {
    switch (enc) {
        case MODB_ENC_UTF16LE: return "utf16le";
        case MODB_ENC_LATIN1: return "latin1";
        case MODB_ENC_ASCII: return "ascii";
        case MODB_ENC_HEX: return "hex";
        case MODB_ENC_B64: return "base64";
        case MODB_ENC_B64URL: return "base64url";
        default: return "utf8";
    }
}

static void modfs_def_proto(Obj *p, const char *name, double mode) {
    Value fv = modn_new_fn(name, mode);
    obj_set(p, name, fv);
    Prop *pr = obj_find_prop(p, name);
    if (pr) pr->enumerable = 0;
}

static void modfs_schedule_args(VM *vm, Value cb, int argc, Value *argv) {
    Obj *h = NULL;
    Value fn = mods_make_helper("fsCallbackTask", 13500, &h);
    obj_set(h, "\001cb", cb);
    Obj *a = obj_new(OBJ_ARRAY);
    for (int i = 0; i < argc; i++) array_push_raw(a, argv[i]);
    obj_set(h, "\001args", v_obj(a));
    task_push_fn(vm, fn, 0, NULL);
}

static Value modfs_resolve_promise(VM *vm, Value v) {
    Obj *p = promise_new(vm);
    promise_resolve_value(vm, p, v);
    return v_obj(p);
}
static Value modfs_reject_promise(VM *vm) {
    if (vm->throwing) return mod_reject_thrown(vm);
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 2, v_undef());
    return v_obj(p);
}

static int modfs_enc_from_arg(VM *vm, Value v, int def) {
    if (v.t == V_STR && v.u.s && *v.u.s) {
        int e = modb_enc_id(v.u.s);
        if (!e) {
            char msg[160];
            snprintf(msg, sizeof(msg), "Unknown encoding: %s", v.u.s);
            vm_throw_type(vm, msg);
            return 0;
        }
        return e;
    }
    return def;
}

static int modfs_value_bytes(VM *vm, Value v, int enc, unsigned char **out, int *outn) {
    *out = NULL; *outn = 0;
    if (v.t == V_STR) {
        Buf b; buf_init(&b);
        modb_enc_str(v.u.s ? v.u.s : "", enc, &b);
        *outn = (int)b.len;
        *out = (unsigned char *)buf_take(&b);
        if (!*out) { *out = (unsigned char *)calloc(1, 1); }
        return 1;
    }
    if (v.t == V_OBJ && v.u.o) {
        if (modb_get_ta_bytes(vm, v, out, outn)) {
            if (!*out) *out = (unsigned char *)calloc(1, 1);
            return 1;
        }
        if (v.u.o->type == OBJ_ARRAY) {
            int n = v.u.o->len;
            unsigned char *p = (unsigned char *)calloc((size_t)n + 1, 1);
            for (int i = 0; i < n; i++) p[i] = (unsigned char)((long long)value_to_number(v.u.o->items[i]) & 0xff);
            *out = p; *outn = n;
            return 1;
        }
    }
    vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
    return 0;
}

static int modfs_parse_flags(VM *vm, Value v, int *out) {
    if (v.t == V_NUM) { *out = (int)v.u.n; return 1; }
    if (v.t == V_UNDEF || v.t == V_NULL) { *out = O_RDONLY; return 1; }
    if (v.t != V_STR || !v.u.s) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The \"flags\" argument must be of type number or string.");
        return 0;
    }
    const char *s = v.u.s;
    int plus = strchr(s, '+') != NULL;
    int xcl = strchr(s, 'x') != NULL || strchr(s, 'X') != NULL;
    int sync = strchr(s, 's') != NULL || strchr(s, 'S') != NULL;
    int f = 0;
    if (s[0] == 'r') {
        f = plus ? O_RDWR : O_RDONLY;
        if (sync) f |= O_SYNC;
    } else if (s[0] == 'w') {
        f = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
        if (xcl) f |= O_EXCL;
    } else if (s[0] == 'a') {
        f = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
        if (xcl) f |= O_EXCL;
    } else {
        char msg[160];
        snprintf(msg, sizeof(msg), "The value of \"flags\" is out of range. Received '%s'", s);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", msg);
        return 0;
    }
    *out = f;
    return 1;
}

static ssize_t modfs_read_fd(int fd, unsigned char *buf, size_t n, double pos, int haspos) {
    if (haspos) return pread(fd, buf, n, (off_t)pos);
    return read(fd, buf, n);
}
static ssize_t modfs_write_fd(int fd, const unsigned char *buf, size_t n, double pos, int haspos) {
    if (haspos) return pwrite(fd, buf, n, (off_t)pos);
    return write(fd, buf, n);
}

static int modfs_parse_io_opts(VM *vm, int argc, Value *argv, int base, long long buflen,
                               long long *off, long long *len, double *pos, int *haspos) {
    *off = 0; *len = buflen; *pos = 0; *haspos = 0;
    if (base < argc && argv[base].t == V_OBJ && argv[base].u.o) {
        Value v = get_property(vm, argv[base], "offset");
        if (!vm_stopped(vm) && v.t == V_NUM) *off = (long long)v.u.n;
        v = get_property(vm, argv[base], "length");
        if (!vm_stopped(vm) && v.t == V_NUM) *len = (long long)v.u.n;
        v = get_property(vm, argv[base], "position");
        if (!vm_stopped(vm) && v.t == V_NUM) { *pos = v.u.n; *haspos = 1; }
        if (vm_stopped(vm)) return 0;
    } else {
        if (base < argc && argv[base].t != V_UNDEF && argv[base].t != V_NULL) *off = (long long)value_to_number(argv[base]);
        if (base + 1 < argc && argv[base + 1].t != V_UNDEF && argv[base + 1].t != V_NULL) *len = (long long)value_to_number(argv[base + 1]);
        else *len = buflen - *off;
        if (base + 2 < argc && argv[base + 2].t == V_NUM) { *pos = argv[base + 2].u.n; *haspos = 1; }
    }
    if (*off < 0 || *len < 0 || *off > buflen || *off + *len > buflen) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"offset\" is out of range.");
        return 0;
    }
    return 1;
}

static int modfs_read_into(VM *vm, int fd, Value bufv, long long off, long long len, double pos, int haspos, ssize_t *got) {
    unsigned char *cur = NULL; int cap = 0;
    if (fd < 0) { modn_throw_errno(vm, "read", "", EBADF); return 0; }
    if (!modb_get_ta_bytes(vm, bufv, &cur, &cap)) {
        vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView");
        return 0;
    }
    free(cur);
    if (off < 0 || len < 0 || off + len > cap) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"offset\" is out of range.");
        return 0;
    }
    unsigned char *tmp = (unsigned char *)malloc((size_t)(len > 0 ? len : 1));
    if (!tmp) { vm_throw_named(vm, "RangeError", "Out of memory"); return 0; }
    ssize_t r;
    do { r = modfs_read_fd(fd, tmp, (size_t)len, pos, haspos); } while (r < 0 && errno == EINTR);
    if (r < 0) { int e = errno; free(tmp); modn_throw_errno(vm, "read", "", e); return 0; }
    Obj *bo = (bufv.t == V_OBJ) ? bufv.u.o : NULL;
    if (bo) for (ssize_t i = 0; i < r; i++) modb_byte_set(bo, (int)(off + i), tmp[i]);
    free(tmp);
    *got = r;
    return 1;
}

static int modfs_write_bytes(VM *vm, int fd, const unsigned char *p, long long n, double pos, int haspos, const char *sc, ssize_t *done) {
    if (fd < 0) { modn_throw_errno(vm, sc ? sc : "write", "", EBADF); return 0; }
    ssize_t w;
    do { w = modfs_write_fd(fd, p, (size_t)n, pos, haspos); } while (w < 0 && errno == EINTR);
    if (w < 0) { modn_throw_errno(vm, sc ? sc : "write", "", errno); return 0; }
    *done = w;
    return 1;
}

static int modfs_timeval_from(VM *vm, Value v, struct timeval *tv) {
    double sec = 0;
    if (v.t == V_NUM) sec = v.u.n;
    else if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_DATE) {
        Value gtv = get_property(vm, v, "getTime");
        if (!vm_stopped(vm) && value_is_callable_value(gtv)) {
            Value ms = call_value(vm, gtv, v, 0, NULL);
            if (!vm_stopped(vm)) sec = value_to_number(ms) / 1000.0;
        }
        if (vm_stopped(vm)) return 0;
    } else if (v.t == V_STR && v.u.s) {
        sec = atof(v.u.s);
    } else sec = value_to_number(v);
    if (!isfinite(sec)) {
        vm_throw_type(vm, "The \"time\" argument must be a number, a Date, or a string.");
        return 0;
    }
    double fl = floor(sec);
    tv->tv_sec = (time_t)fl;
    tv->tv_usec = (suseconds_t)((sec - fl) * 1000000.0);
    return 1;
}

static Value modfs_statfs_obj(VM *vm, const struct statfs *s) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "type", v_num((double)s->f_type));
    obj_set(o, "bsize", v_num((double)s->f_bsize));
    obj_set(o, "blocks", v_num((double)s->f_blocks));
    obj_set(o, "bfree", v_num((double)s->f_bfree));
    obj_set(o, "bavail", v_num((double)s->f_bavail));
    obj_set(o, "files", v_num((double)s->f_files));
    obj_set(o, "ffree", v_num((double)s->f_ffree));
    return v_obj(o);
}

/* ---------- Dirent / Dir ---------- */
static int modfs_kind_from_mode(mode_t m) {
    return S_ISREG(m) ? 1 : S_ISDIR(m) ? 2 : S_ISLNK(m) ? 3 : S_ISFIFO(m) ? 4 : S_ISSOCK(m) ? 5 : S_ISCHR(m) ? 6 : S_ISBLK(m) ? 7 : 0;
}

static Obj *modfs_dirent_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_dirent_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    const char *names[] = {"isFile","isDirectory","isSymbolicLink","isFIFO","isSocket","isCharacterDevice","isBlockDevice","isOther",NULL};
    for (int i = 0; names[i]; i++) modfs_def_proto(p, names[i], 13565);
    Obj *c = modn_new_fn("Dirent", 13573).u.o;
    if (c) {
        obj_set(p, "constructor", v_obj(c));
        Prop *cp = obj_find_prop(p, "constructor");
        if (cp) { cp->enumerable = 0; cp->writable = 0; }
        obj_set(c, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(c, "prototype");
        if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    env_define(vm->global, "\001_dirent_proto", v_obj(p));
    env_define(vm->global, "\001_dirent_ctor", c ? v_obj(c) : v_undef());
    return p;
}

static Value modfs_make_dirent(VM *vm, const char *name, const char *parent, mode_t mode) {
    Obj *p = modfs_dirent_proto(vm);
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = p;
    obj_set(o, "name", v_str(name ? name : ""));
    obj_set(o, "parentPath", v_str(parent ? parent : ""));
    obj_set(o, "path", v_str(parent ? parent : ""));
    obj_define_data(o, "\001_kind", v_num(modfs_kind_from_mode(mode)), 1, 0, 1);
    return v_obj(o);
}

static Obj *modfs_dir_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_dir_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    modfs_def_proto(p, "readSync", 13560);
    modfs_def_proto(p, "closeSync", 13560);
    modfs_def_proto(p, "read", 13560);
    modfs_def_proto(p, "close", 13560);
    modfs_def_proto(p, "entries", 13582);
    modfs_def_proto(p, "Symbol.\037asyncIterator", 13582);
    Value itp = env_get(vm->global, "\001_diriter_proto");
    if (itp.t != V_OBJ || !itp.u.o) {
        Obj *ip = obj_new(OBJ_OBJECT);
        ip->proto = vm->object_proto;
        modfs_def_proto(ip, "next", 13583);
        modfs_def_proto(ip, "return", 13584);
        modfs_def_proto(ip, "Symbol.\037asyncIterator", 13585);
        env_define(vm->global, "\001_diriter_proto", v_obj(ip));
    }
    Obj *c = modn_new_fn("Dir", 13572).u.o;
    if (c) {
        obj_set(p, "constructor", v_obj(c));
        Prop *cp = obj_find_prop(p, "constructor");
        if (cp) { cp->enumerable = 0; cp->writable = 0; }
        obj_set(c, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(c, "prototype");
        if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    env_define(vm->global, "\001_dir_proto", v_obj(p));
    env_define(vm->global, "\001_dir_ctor", c ? v_obj(c) : v_undef());
    return p;
}

static Value modfs_make_dir(VM *vm, const char *path, Obj *entries) {
    Obj *d = obj_new(OBJ_OBJECT);
    d->proto = modfs_dir_proto(vm);
    obj_set(d, "\001_entries", v_obj(entries));
    obj_set(d, "\001_idx", v_num(0));
    obj_set(d, "\001_closed", v_bool(0));
    obj_define_data(d, "\001_path", v_str(path ? path : ""), 1, 0, 1);
    obj_set(d, "path", v_str(path ? path : ""));
    Prop *pr = obj_find_prop(d, "path");
    if (pr) pr->enumerable = 0;
    return v_obj(d);
}

/* ---------- FileHandle ---------- */
static Obj *modfs_fh_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001_fh_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    const char *names[] = {"read","write","readFile","writeFile","appendFile","stat","truncate","chmod","chown","utimes","sync","datasync","close","createReadStream","createWriteStream","readv","writev",NULL};
    for (int i = 0; names[i]; i++) modfs_def_proto(p, names[i], 13570);
    Obj *c = modn_new_fn("FileHandle", 13571).u.o;
    if (c) {
        obj_set(p, "constructor", v_obj(c));
        Prop *cp = obj_find_prop(p, "constructor");
        if (cp) { cp->enumerable = 0; cp->writable = 0; }
        obj_set(c, "prototype", v_obj(p));
        Prop *pp = obj_find_prop(c, "prototype");
        if (pp) { pp->enumerable = 0; pp->writable = 0; }
    }
    env_define(vm->global, "\001_fh_proto", v_obj(p));
    env_define(vm->global, "\001_fh_ctor", c ? v_obj(c) : v_undef());
    return p;
}

static Value modfs_make_fh(VM *vm, int fd, const char *path) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = modfs_fh_proto(vm);
    obj_set(o, "fd", v_num((double)fd));
    obj_define_data(o, "\001_fd_num", v_num((double)fd), 1, 0, 1);
    if (path) obj_define_data(o, "\001_path", v_str(path), 1, 0, 1);
    return v_obj(o);
}

static int modfs_fh_fd(VM *vm, Value fv) {
    if (fv.t != V_OBJ || !fv.u.o) { vm_throw_type(vm, "Illegal invocation"); return -1; }
    Value v = get_property(vm, fv, "\001_fd_num");
    if (vm_stopped(vm)) return -1;
    if (v.t != V_NUM) { vm_throw_type(vm, "Illegal invocation"); return -1; }
    int fd = (int)v.u.n;
    if (fd < 0) { modn_throw_errno(vm, "close", "", EBADF); return -1; }
    return fd;
}

/* ---------- cpSync ---------- */
static void modfs_throw_cp(VM *vm, const char *name, const char *code, const char *msg) {
    modn_throw_code(vm, name ? name : "Error", code, msg);
}

static int modfs_cp_rec(VM *vm, const char *src, const char *dst, int recursive, int force, int errorOnExist, int deref, int verbatim) {
    struct stat st;
    int rc = deref ? stat(src, &st) : lstat(src, &st);
    if (rc != 0) { modn_throw_errno(vm, "stat", src, errno); return 0; }
    if (S_ISLNK(st.st_mode)) {
        char lb[PATH_MAX]; ssize_t n = readlink(src, lb, sizeof(lb) - 1);
        if (n < 0) { modn_throw_errno(vm, "readlink", src, errno); return 0; }
        lb[n] = 0;
        char resolved[PATH_MAX];
        const char *target = lb;
        if (!verbatim) {
            if (realpath(src, resolved)) target = resolved;
        }
        struct stat dstst;
        if (lstat(dst, &dstst) == 0) {
            if (force) { if (unlink(dst) != 0) { modn_throw_errno(vm, "unlink", dst, errno); return 0; } }
            else if (errorOnExist) { char m[512]; snprintf(m, sizeof(m), "dest already exists. dest: %s", dst); modfs_throw_cp(vm, "Error", "ERR_FS_CP_EEXIST", m); return 0; }
            else return 1;
        }
        if (symlink(target, dst) != 0) { modn_throw_errno(vm, "symlink", dst, errno); return 0; }
        return 1;
    }
    if (S_ISDIR(st.st_mode)) {
        if (!recursive) {
            modfs_throw_cp(vm, "Error", "ERR_FS_EISDIR", "Path is a directory: cpSync function arguments are invalid");
            return 0;
        }
        struct stat dstst;
        if (stat(dst, &dstst) == 0) {
            if (!S_ISDIR(dstst.st_mode)) {
                if (force) { if (unlink(dst) != 0) { modn_throw_errno(vm, "unlink", dst, errno); return 0; } }
                else { modfs_throw_cp(vm, "Error", "ERR_FS_CP_EEXIST", "dest already exists and is not a directory"); return 0; }
            }
        }
        if (mkdir(dst, 0777) != 0 && errno != EEXIST) { modn_throw_errno(vm, "mkdir", dst, errno); return 0; }
        DIR *d = opendir(src);
        if (!d) { modn_throw_errno(vm, "scandir", src, errno); return 0; }
        struct dirent *de;
        int ok = 1;
        while (ok && (de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char s[PATH_MAX], t[PATH_MAX];
            if ((size_t)snprintf(s, sizeof(s), "%s/%s", src, de->d_name) >= sizeof(s) ||
                (size_t)snprintf(t, sizeof(t), "%s/%s", dst, de->d_name) >= sizeof(t)) {
                modn_throw_errno(vm, "cp", src, ENAMETOOLONG); ok = 0; break;
            }
            if (!modfs_cp_rec(vm, s, t, recursive, force, errorOnExist, deref, verbatim)) { ok = 0; break; }
        }
        closedir(d);
        if (ok) chmod(dst, st.st_mode & 07777);
        return ok;
    }
    if (!S_ISREG(st.st_mode)) {
        modfs_throw_cp(vm, "Error", "ERR_FS_CP_SOCKET", "cannot copy non-regular file");
        return 0;
    }
    struct stat dstst;
    if (lstat(dst, &dstst) == 0) {
        if (force) { if (unlink(dst) != 0) { modn_throw_errno(vm, "unlink", dst, errno); return 0; } }
        else if (errorOnExist) { char m[512]; snprintf(m, sizeof(m), "dest already exists. dest: %s", dst); modfs_throw_cp(vm, "Error", "ERR_FS_CP_EEXIST", m); return 0; }
        else return 1;
    }
    int in = open(src, O_RDONLY);
    if (in < 0) { modn_throw_errno(vm, "open", src, errno); return 0; }
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st.st_mode & 0777);
    if (out < 0) { int e = errno; close(in); modn_throw_errno(vm, "open", dst, e); return 0; }
    char buf[65536]; int ok = 1;
    for (;;) {
        ssize_t r = read(in, buf, sizeof(buf));
        if (r < 0) { if (errno == EINTR) continue; modn_throw_errno(vm, "read", src, errno); ok = 0; break; }
        if (r == 0) break;
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out, buf + off, (size_t)(r - off));
            if (w < 0) { if (errno == EINTR) continue; modn_throw_errno(vm, "write", dst, errno); ok = 0; break; }
            off += w;
        }
        if (!ok) break;
    }
    close(in); close(out);
    if (ok) chmod(dst, st.st_mode & 07777);
    return ok;
}

/* ---------- globSync ---------- */
typedef struct ModfsGlobCtx {
    VM *vm;
    char **pat;
    int pn;
    char *cwd;
    int abs;
    int withTypes;
    Obj *arr;
} ModfsGlobCtx;

static int modfs_has_magic(const char *s) {
    return strpbrk(s, "*?[{") != NULL;
}

static int modfs_glob_seg_match(const char *pat, const char *seg) {
    if (!strcmp(pat, "**")) return 1;
    return fnmatch(pat, seg, FNM_PERIOD) == 0;
}

static int modfs_glob_match(char **pat, int pn, int pi, char **path, int rn, int ri) {
    while (pi < pn) {
        if (!strcmp(pat[pi], "**")) {
            if (pi + 1 == pn) return 1;
            for (int k = ri; k <= rn; k++) {
                if (k > ri && path[k - 1][0] == '.') break;
                if (modfs_glob_match(pat, pn, pi + 1, path, rn, k)) return 1;
            }
            return 0;
        }
        if (ri >= rn) return 0;
        if (!modfs_glob_seg_match(pat[pi], path[ri])) return 0;
        pi++; ri++;
    }
    return ri == rn;
}

static void modfs_split_path(const char *s, char ***out, int *outn) {
    char *copy = xstrdup(s ? s : "");
    int cap = 16, n = 0;
    char **arr = (char **)xmalloc(sizeof(char *) * (size_t)cap);
    char *p = copy;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *st = p;
        while (*p && *p != '/') p++;
        if (*p) *p++ = 0;
        if (n == cap) { cap *= 2; arr = (char **)xrealloc(arr, sizeof(char *) * (size_t)cap); }
        arr[n++] = xstrdup(st);
    }
    free(copy);
    *out = arr; *outn = n;
}
static void modfs_free_segs(char **arr, int n) {
    for (int i = 0; i < n; i++) free(arr[i]);
    free(arr);
}
static void modfs_glob_push(ModfsGlobCtx *c, const char *relpath, const char *fullpath, const char *name, const char *parent, const struct stat *st) {
    if (c->withTypes) {
        Value dv = modfs_make_dirent(c->vm, name, parent, st->st_mode);
        if (dv.t == V_OBJ && dv.u.o) obj_define_data(dv.u.o, "\001_rel", v_str(c->abs ? fullpath : relpath), 1, 0, 1);
        array_push_raw(c->arr, dv);
    } else if (c->abs) {
        array_push_raw(c->arr, v_str(fullpath));
    } else {
        array_push_raw(c->arr, v_str(relpath));
    }
}
static void modfs_glob_walk(ModfsGlobCtx *c, const char *dirpath, const char *relbase) {
    DIR *d = opendir(dirpath);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (vm_stopped(c->vm)) break;
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char full[PATH_MAX], rel[PATH_MAX];
        if ((size_t)snprintf(full, sizeof(full), "%s%s%s", dirpath, strcmp(dirpath, "/") ? "/" : "", de->d_name) >= sizeof(full)) continue;
        if (relbase && *relbase) {
            if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", relbase, de->d_name) >= sizeof(rel)) continue;
        } else {
            if ((size_t)snprintf(rel, sizeof(rel), "%s", de->d_name) >= sizeof(rel)) continue;
        }
        struct stat st;
        if (lstat(full, &st) != 0) continue;
        char **ps = NULL; int pn = 0;
        modfs_split_path(rel, &ps, &pn);
        int matched = modfs_glob_match(c->pat, c->pn, 0, ps, pn, 0);
        char *parent = modn_path_dirname_s(full, 0);
        modfs_free_segs(ps, pn);
        if (matched) {
            char *reluse = rel;
            const char *fulluse = full;
            modfs_glob_push(c, reluse, fulluse, de->d_name, parent, &st);
            if (vm_stopped(c->vm)) { free(parent); break; }
        }
        free(parent);
        if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) modfs_glob_walk(c, full, rel);
    }
    closedir(d);
}

/* ---------- extra sync fs functions ---------- */
static Value modfs_sync_general(VM *vm, const char *name, int argc, Value *argv) {
    if (!strcmp(name, "openSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        int flags = O_RDONLY;
        if (!modfs_parse_flags(vm, argc > 1 ? argv[1] : v_undef(), &flags)) { free(p); return v_undef(); }
        mode_t md = (argc > 2 && argv[2].t == V_NUM) ? (mode_t)argv[2].u.n : 0666;
        int fd = open(p, flags, md);
        if (fd < 0) { modn_throw_errno(vm, "open", p, errno); free(p); return v_undef(); }
        free(p);
        return v_num((double)fd);
    }
    if (!strcmp(name, "closeSync")) {
        int fd = (argc > 0 && argv[0].t == V_NUM) ? (int)argv[0].u.n : -1;
        if (fd < 0 || close(fd) != 0) { modn_throw_errno(vm, "close", "", fd < 0 ? EBADF : errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "readSync")) {
        if (argc < 2 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        int fd = (int)argv[0].u.n;
        unsigned char *tmp = NULL; int cap = 0;
        if (!modb_get_ta_bytes(vm, argv[1], &tmp, &cap)) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        free(tmp);
        long long off = 0, len = cap; double pos = 0; int haspos = 0;
        if (!modfs_parse_io_opts(vm, argc, argv, 2, cap, &off, &len, &pos, &haspos)) return v_undef();
        ssize_t got = 0;
        if (!modfs_read_into(vm, fd, argv[1], off, len, pos, haspos, &got)) return v_undef();
        return v_num((double)got);
    }
    if (!strcmp(name, "writeSync")) {
        if (argc < 2 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        int fd = (int)argv[0].u.n;
        if (argv[1].t == V_STR) {
            double pos = 0; int haspos = 0;
            if (argc > 2 && argv[2].t == V_NUM) { pos = argv[2].u.n; haspos = 1; }
            int enc = MODB_ENC_UTF8;
            if (argc > 3 && argv[3].t == V_STR) { enc = modfs_enc_from_arg(vm, argv[3], MODB_ENC_UTF8); if (!enc) return v_undef(); }
            unsigned char *p = NULL; int n = 0;
            if (!modfs_value_bytes(vm, argv[1], enc, &p, &n)) return v_undef();
            ssize_t w = 0;
            int ok = modfs_write_bytes(vm, fd, p, n, pos, haspos, "write", &w);
            free(p);
            return ok ? v_num((double)w) : v_undef();
        }
        unsigned char *p = NULL; int n = 0;
        if (!modfs_value_bytes(vm, argv[1], MODB_ENC_UTF8, &p, &n)) return v_undef();
        long long off = 0, len = n; double pos = 0; int haspos = 0;
        int base = 2;
        if (argc > 2 && argv[2].t == V_OBJ) base = 2;
        if (!modfs_parse_io_opts(vm, argc, argv, base, n, &off, &len, &pos, &haspos)) { free(p); return v_undef(); }
        ssize_t w = 0;
        int ok = modfs_write_bytes(vm, fd, p + off, len, pos, haspos, "write", &w);
        free(p);
        return ok ? v_num((double)w) : v_undef();
    }
    if (!strcmp(name, "fstatSync")) {
        if (argc < 1 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        struct stat st;
        if (fstat((int)argv[0].u.n, &st) != 0) { modn_throw_errno(vm, "fstat", "", errno); return v_undef(); }
        return modn_stat_obj(vm, &st);
    }
    if (!strcmp(name, "fsyncSync") || !strcmp(name, "fdatasyncSync")) {
        if (argc < 1 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        int fd = (int)argv[0].u.n;
        int rc = !strcmp(name, "fsyncSync") ? fsync(fd) : fdatasync(fd);
        if (rc != 0) { modn_throw_errno(vm, !strcmp(name, "fsyncSync") ? "fsync" : "fdatasync", "", errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "ftruncateSync")) {
        if (argc < 1 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        off_t len = (argc > 1 && argv[1].t == V_NUM) ? (off_t)argv[1].u.n : 0;
        if (ftruncate((int)argv[0].u.n, len) != 0) { modn_throw_errno(vm, "ftruncate", "", errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "fchmodSync")) {
        if (argc < 2 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        mode_t md = (mode_t)value_to_number(argv[1]);
        if (fchmod((int)argv[0].u.n, md) != 0) { modn_throw_errno(vm, "fchmod", "", errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "fchownSync")) {
        if (argc < 3 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        uid_t uid = (uid_t)value_to_number(argv[1]); gid_t gid = (gid_t)value_to_number(argv[2]);
        if (fchown((int)argv[0].u.n, uid, gid) != 0) { modn_throw_errno(vm, "fchown", "", errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "futimesSync")) {
        if (argc < 3 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        struct timeval tv[2];
        if (!modfs_timeval_from(vm, argv[1], &tv[0]) || !modfs_timeval_from(vm, argv[2], &tv[1])) return v_undef();
        if (futimes((int)argv[0].u.n, tv) != 0) { modn_throw_errno(vm, "futimes", "", errno); return v_undef(); }
        return v_undef();
    }
    if (!strcmp(name, "utimesSync") || !strcmp(name, "lutimesSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        struct timeval tv[2];
        if (!modfs_timeval_from(vm, argc > 1 ? argv[1] : v_num(0), &tv[0]) ||
            !modfs_timeval_from(vm, argc > 2 ? argv[2] : v_num(0), &tv[1])) { free(p); return v_undef(); }
        int rc = !strcmp(name, "utimesSync") ? utimes(p, tv) : lutimes(p, tv);
        if (rc != 0) { modn_throw_errno(vm, !strcmp(name, "utimesSync") ? "utime" : "lutime", p, errno); free(p); return v_undef(); }
        free(p);
        return v_undef();
    }
    if (!strcmp(name, "chownSync") || !strcmp(name, "lchownSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        uid_t uid = argc > 1 ? (uid_t)value_to_number(argv[1]) : (uid_t)-1;
        gid_t gid = argc > 2 ? (gid_t)value_to_number(argv[2]) : (gid_t)-1;
        int rc = !strcmp(name, "chownSync") ? chown(p, uid, gid) : lchown(p, uid, gid);
        if (rc != 0) { modn_throw_errno(vm, !strcmp(name, "chownSync") ? "chown" : "lchown", p, errno); free(p); return v_undef(); }
        free(p);
        return v_undef();
    }
    if (!strcmp(name, "lchmodSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        mode_t md = argc > 1 ? (mode_t)value_to_number(argv[1]) : 0644;
        int rc = chmod(p, md);
        if (rc != 0) { modn_throw_errno(vm, "lchmod", p, errno); free(p); return v_undef(); }
        free(p);
        return v_undef();
    }
    if (!strcmp(name, "linkSync")) {
        char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1);
        if (link(a, b) != 0) { modn_throw_errno(vm, "link", a, errno); free(a); free(b); return v_undef(); }
        free(a); free(b);
        return v_undef();
    }
    if (!strcmp(name, "statfsSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        struct statfs sfs;
        if (statfs(p, &sfs) != 0) { modn_throw_errno(vm, "statfs", p, errno); free(p); return v_undef(); }
        free(p);
        return modfs_statfs_obj(vm, &sfs);
    }
    if (!strcmp(name, "opendirSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        DIR *d = opendir(p);
        if (!d) { modn_throw_errno(vm, "scandir", p, errno); free(p); return v_undef(); }
        Obj *entries = obj_new(OBJ_ARRAY);
        struct dirent *de;
        while ((de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char full[PATH_MAX];
            if ((size_t)snprintf(full, sizeof(full), "%s%s%s", p, strcmp(p, "/") ? "/" : "", de->d_name) >= sizeof(full)) continue;
            struct stat st;
            if (lstat(full, &st) != 0) memset(&st, 0, sizeof(st));
            array_push_raw(entries, modfs_make_dirent(vm, de->d_name, p, st.st_mode));
        }
        closedir(d);
        Value dir = modfs_make_dir(vm, p, entries);
        free(p);
        return dir;
    }
    if (!strcmp(name, "cpSync")) {
        char *src = modn_arg(vm, argc, argv, 0), *dst = modn_arg(vm, argc, argv, 1);
        int recursive = 0, force = 1, errorOnExist = 0, deref = 0, verbatim = 0;
        if (argc > 2 && argv[2].t == V_OBJ && argv[2].u.o) {
            Value v = get_property(vm, argv[2], "recursive"); if (!vm_stopped(vm) && v.t != V_UNDEF) recursive = value_to_bool(v);
            v = get_property(vm, argv[2], "force"); if (!vm_stopped(vm) && v.t != V_UNDEF) force = value_to_bool(v);
            v = get_property(vm, argv[2], "errorOnExist"); if (!vm_stopped(vm) && v.t != V_UNDEF) errorOnExist = value_to_bool(v);
            v = get_property(vm, argv[2], "dereference"); if (!vm_stopped(vm) && v.t != V_UNDEF) deref = value_to_bool(v);
            v = get_property(vm, argv[2], "verbatimSymlinks"); if (!vm_stopped(vm) && v.t != V_UNDEF) verbatim = value_to_bool(v);
            if (vm_stopped(vm)) { free(src); free(dst); return v_undef(); }
        }
        char rs[PATH_MAX], rd[PATH_MAX];
        if (!realpath(src, rs)) snprintf(rs, sizeof(rs), "%s", src);
        if (!realpath(dst, rd)) {
            char *dd = modn_path_dirname_s(dst, 0);
            char rp[PATH_MAX];
            if (realpath(dd, rp)) snprintf(rd, sizeof(rd), "%s/%s", rp, modn_path_basename_s(dst, "", 0));
            else snprintf(rd, sizeof(rd), "%s", dst);
            free(dd);
        }
        size_t sl = strlen(rs);
        if (!strcmp(rs, rd) || (!strncmp(rd, rs, sl) && rd[sl] == '/')) {
            free(src); free(dst);
            modn_throw_code(vm, "Error", "ERR_FS_CP_EINVAL", "invalid src or dest");
            return v_undef();
        }
        int ok = modfs_cp_rec(vm, src, dst, recursive, force, errorOnExist, deref, verbatim);
        free(src); free(dst);
        return ok ? v_undef() : v_undef();
    }
    if (!strcmp(name, "globSync")) {
        char *pat = modn_arg(vm, argc, argv, 0);
        char *cwd = NULL; int withTypes = 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value cv = get_property(vm, argv[1], "cwd");
            if (!vm_stopped(vm) && cv.t == V_STR && cv.u.s) cwd = xstrdup(cv.u.s);
            Value wv = get_property(vm, argv[1], "withFileTypes");
            if (!vm_stopped(vm) && wv.t != V_UNDEF) withTypes = value_to_bool(wv);
            if (vm_stopped(vm)) { free(pat); free(cwd); return v_undef(); }
        }
        if (!cwd) { char b[PATH_MAX]; if (!getcwd(b, sizeof(b))) snprintf(b, sizeof(b), "."); cwd = xstrdup(b); }
        if (cwd[0] != '/') {
            char b[PATH_MAX], t[PATH_MAX * 2];
            if (!getcwd(b, sizeof(b))) snprintf(b, sizeof(b), "/");
            snprintf(t, sizeof(t), "%s/%s", b, cwd);
            free(cwd); cwd = xstrdup(t);
        }
        char normcwd[PATH_MAX * 2];
        modn_path_norm(cwd, 0, normcwd, sizeof(normcwd));
        free(cwd); cwd = xstrdup(normcwd);
        int abs = pat[0] == '/';
        while (!strncmp(pat, "./", 2)) memmove(pat, pat + 2, strlen(pat + 2) + 1);
        ModfsGlobCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.vm = vm; ctx.cwd = cwd; ctx.abs = abs; ctx.withTypes = withTypes;
        ctx.arr = obj_new(OBJ_ARRAY);
        modfs_split_path(pat, &ctx.pat, &ctx.pn);
        /* static prefix */
        int prefix_n = 0;
        while (prefix_n < ctx.pn && ctx.pat[prefix_n][0] && !modfs_has_magic(ctx.pat[prefix_n]) && strcmp(ctx.pat[prefix_n], "**")) prefix_n++;
        Buf sb; buf_init(&sb);
        if (abs) buf_putc(&sb, '/');
        else modfs_bputs(&sb, cwd);
        for (int i = 0; i < prefix_n; i++) {
            if (sb.len > 0 && sb.data[sb.len - 1] != '/') buf_putc(&sb, '/');
            modfs_bputs(&sb, ctx.pat[i]);
        }
        if (sb.len == 0) modfs_bputs(&sb, ".");
        char *start = buf_take(&sb);
        char *relbase = xstrdup("");
        for (int i = 0; i < prefix_n; i++) {
            if (i) relbase = (char *)xrealloc(relbase, strlen(relbase) + strlen(ctx.pat[i]) + 2), strcat(relbase, "/");
            relbase = (char *)xrealloc(relbase, strlen(relbase) + strlen(ctx.pat[i]) + 1);
            strcat(relbase, ctx.pat[i]);
        }
        struct stat st;
        if (stat(start, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                modfs_glob_walk(&ctx, start, relbase);
            } else {
                char **ps = NULL; int pn = 0;
                modfs_split_path(relbase, &ps, &pn);
                if (modfs_glob_match(ctx.pat, ctx.pn, 0, ps, pn, 0)) {
                    char *base = modn_path_basename_s(start, "", 0);
                    char *par = modn_path_dirname_s(start, 0);
                    modfs_glob_push(&ctx, relbase, start, base, par, &st);
                    free(base); free(par);
                }
                modfs_free_segs(ps, pn);
            }
        }
        free(start); free(relbase); free(cwd);
        modfs_free_segs(ctx.pat, ctx.pn);
        /* sort results lexicographically (strings or Dirent hidden rel path) */
        for (int i = 0; i < ctx.arr->len; i++)
            for (int j = i + 1; j < ctx.arr->len; j++) {
                const char *a = ctx.arr->items[i].t == V_STR ? ctx.arr->items[i].u.s : "";
                const char *b = ctx.arr->items[j].t == V_STR ? ctx.arr->items[j].u.s : "";
                if (withTypes) {
                    Value ra = ctx.arr->items[i].t == V_OBJ && ctx.arr->items[i].u.o ? get_property(vm, ctx.arr->items[i], "\001_rel") : v_undef();
                    Value rb = ctx.arr->items[j].t == V_OBJ && ctx.arr->items[j].u.o ? get_property(vm, ctx.arr->items[j], "\001_rel") : v_undef();
                    a = (ra.t == V_STR && ra.u.s) ? ra.u.s : "";
                    b = (rb.t == V_STR && rb.u.s) ? rb.u.s : "";
                    if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; a = b = ""; }
                }
                if (strcmp(a, b) > 0) { Value tmp = ctx.arr->items[i]; ctx.arr->items[i] = ctx.arr->items[j]; ctx.arr->items[j] = tmp; }
            }
        return v_obj(ctx.arr);
    }
    if (!strcmp(name, "readvSync")) {
        if (argc < 2 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        int fd = (int)argv[0].u.n;
        if (argv[1].t != V_OBJ || !argv[1].u.o || argv[1].u.o->type != OBJ_ARRAY) { vm_throw_type(vm, "The \"buffers\" argument must be an instance of Array"); return v_undef(); }
        Obj *arr = argv[1].u.o;
        double pos = 0; int haspos = 0;
        if (argc > 2 && argv[2].t == V_NUM) { pos = argv[2].u.n; haspos = 1; }
        double total = 0;
        for (int i = 0; i < arr->len; i++) {
            unsigned char *tmp = NULL; int cap = 0;
            if (!modb_get_ta_bytes(vm, arr->items[i], &tmp, &cap)) { vm_throw_type(vm, "The \"buffers\" argument must contain ArrayBufferView entries"); return v_undef(); }
            free(tmp);
            ssize_t got = 0;
            if (!modfs_read_into(vm, fd, arr->items[i], 0, cap, pos + total, haspos, &got)) return v_undef();
            total += got;
            if (got < cap) break;
        }
        return v_num(total);
    }
    if (!strcmp(name, "writevSync")) {
        if (argc < 2 || argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number."); return v_undef(); }
        int fd = (int)argv[0].u.n;
        if (argv[1].t != V_OBJ || !argv[1].u.o || argv[1].u.o->type != OBJ_ARRAY) { vm_throw_type(vm, "The \"buffers\" argument must be an instance of Array"); return v_undef(); }
        Obj *arr = argv[1].u.o;
        Buf all; buf_init(&all);
        for (int i = 0; i < arr->len; i++) {
            unsigned char *tmp = NULL; int n = 0;
            if (!modb_get_ta_bytes(vm, arr->items[i], &tmp, &n)) { free(all.data); vm_throw_type(vm, "The \"buffers\" argument must contain ArrayBufferView entries"); return v_undef(); }
            if (n > 0) modfs_buf_append(&all, tmp, (size_t)n);
            free(tmp);
        }
        double pos = 0; int haspos = 0;
        if (argc > 2 && argv[2].t == V_NUM) { pos = argv[2].u.n; haspos = 1; }
        ssize_t w = 0;
        int ok = modfs_write_bytes(vm, fd, (const unsigned char *)all.data, (long long)all.len, pos, haspos, "writev", &w);
        free(all.data);
        return ok ? v_num((double)w) : v_undef();
    }
    return v_undef();
}

/* ---------- FileHandle methods ---------- */
static Value modfs_fh_call(VM *vm, Value thisv, const char *name, int argc, Value *argv) {
    if (!strcmp(name, "close") && thisv.t == V_OBJ && thisv.u.o) {
        Value hv = get_property(vm, thisv, "\001_fd_num");
        if (!vm_stopped(vm) && hv.t == V_NUM && hv.u.n < 0) return modfs_resolve_promise(vm, v_undef());
    }
    int fd = modfs_fh_fd(vm, thisv);
    if (fd < 0) return modfs_reject_promise(vm);
    Obj *fo = thisv.u.o;
    if (!strcmp(name, "read")) {
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return modfs_reject_promise(vm); }
        unsigned char *tmp = NULL; int cap = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &tmp, &cap)) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return modfs_reject_promise(vm); }
        free(tmp);
        long long off = 0, len = cap; double pos = 0; int haspos = 0;
        if (!modfs_parse_io_opts(vm, argc, argv, 1, cap, &off, &len, &pos, &haspos)) return mod_reject_thrown(vm);
        ssize_t got = 0;
        if (!modfs_read_into(vm, fd, argv[0], off, len, pos, haspos, &got)) return mod_reject_thrown(vm);
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "bytesRead", v_num((double)got));
        obj_set(r, "buffer", argv[0]);
        return modfs_resolve_promise(vm, v_obj(r));
    }
    if (!strcmp(name, "write")) {
        if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return modfs_reject_promise(vm); }
        if (argv[0].t == V_STR) {
            double pos = 0; int haspos = 0;
            int enc = MODB_ENC_UTF8;
            if (argc > 1 && argv[1].t == V_NUM) { pos = argv[1].u.n; haspos = 1; }
            if (argc > 2 && argv[2].t == V_STR) { enc = modfs_enc_from_arg(vm, argv[2], MODB_ENC_UTF8); if (!enc) return mod_reject_thrown(vm); }
            else if (argc > 1 && argv[1].t == V_STR) { enc = modfs_enc_from_arg(vm, argv[1], MODB_ENC_UTF8); if (!enc) return mod_reject_thrown(vm); }
            unsigned char *p = NULL; int n = 0;
            if (!modfs_value_bytes(vm, argv[0], enc, &p, &n)) return mod_reject_thrown(vm);
            ssize_t w = 0;
            int ok = modfs_write_bytes(vm, fd, p, n, pos, haspos, "write", &w);
            free(p);
            if (!ok) return mod_reject_thrown(vm);
            Obj *r = obj_new(OBJ_OBJECT);
            obj_set(r, "bytesWritten", v_num((double)w));
            obj_set(r, "buffer", argv[0]);
            return modfs_resolve_promise(vm, v_obj(r));
        }
        unsigned char *p = NULL; int n = 0;
        if (!modfs_value_bytes(vm, argv[0], MODB_ENC_UTF8, &p, &n)) return mod_reject_thrown(vm);
        long long off = 0, len = n; double pos = 0; int haspos = 0;
        if (!modfs_parse_io_opts(vm, argc, argv, 1, n, &off, &len, &pos, &haspos)) { free(p); return mod_reject_thrown(vm); }
        ssize_t w = 0;
        int ok = modfs_write_bytes(vm, fd, p + off, len, pos, haspos, "write", &w);
        free(p);
        if (!ok) return mod_reject_thrown(vm);
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "bytesWritten", v_num((double)w));
        obj_set(r, "buffer", argv[0]);
        return modfs_resolve_promise(vm, v_obj(r));
    }
    if (!strcmp(name, "readFile")) {
        int enc = 0;
        if (argc > 0 && argv[0].t == V_STR) { enc = modfs_enc_from_arg(vm, argv[0], 0); if (!enc) return mod_reject_thrown(vm); }
        else if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Value ev = get_property(vm, argv[0], "encoding");
            if (vm_stopped(vm)) return mod_reject_thrown(vm);
            if (ev.t == V_STR && ev.u.s && *ev.u.s) { enc = modfs_enc_from_arg(vm, ev, 0); if (!enc) return mod_reject_thrown(vm); }
        }
        Buf b; buf_init(&b);
        char tmp[65536];
        for (;;) {
            ssize_t r = read(fd, tmp, sizeof(tmp));
            if (r < 0) { if (errno == EINTR) continue; modn_throw_errno(vm, "read", "", errno); free(b.data); return mod_reject_thrown(vm); }
            if (r == 0) break;
            modfs_buf_append(&b, (const unsigned char *)tmp, (size_t)r);
        }
        if (!enc) {
            Value bo = zlib_buffer_from(vm, (const unsigned char *)b.data, b.len);
            free(b.data);
            return modfs_resolve_promise(vm, bo);
        }
        Buf out; buf_init(&out);
        modb_dec_bytes((const unsigned char *)b.data, (int)b.len, enc, &out);
        free(b.data);
        Value s = v_str_take(buf_take(&out));
        return modfs_resolve_promise(vm, s);
    }
    if (!strcmp(name, "writeFile") || !strcmp(name, "appendFile")) {
        if (argc < 1) { vm_throw_type(vm, "The \"data\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return modfs_reject_promise(vm); }
        int enc = MODB_ENC_UTF8;
        if (argc > 1) {
            if (argv[1].t == V_STR) { enc = modfs_enc_from_arg(vm, argv[1], MODB_ENC_UTF8); if (!enc) return mod_reject_thrown(vm); }
            else if (argv[1].t == V_OBJ && argv[1].u.o) {
                Value ev = get_property(vm, argv[1], "encoding");
                if (vm_stopped(vm)) return mod_reject_thrown(vm);
                if (ev.t == V_STR) { enc = modfs_enc_from_arg(vm, ev, MODB_ENC_UTF8); if (!enc) return mod_reject_thrown(vm); }
            }
        }
        unsigned char *p = NULL; int n = 0;
        if (!modfs_value_bytes(vm, argv[0], enc, &p, &n)) return mod_reject_thrown(vm);
        if (!strcmp(name, "appendFile")) lseek(fd, 0, SEEK_END);
        size_t off = 0; int err = 0;
        while (off < (size_t)n) {
            ssize_t w = write(fd, p + off, (size_t)n - off);
            if (w < 0) { if (errno == EINTR) continue; err = errno; break; }
            if (w == 0) break;
            off += (size_t)w;
        }
        free(p);
        if (err) { modn_throw_errno(vm, "write", "", err); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "readv") || !strcmp(name, "writev")) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
            vm_throw_type(vm, "The \"buffers\" argument must be an instance of Array");
            return modfs_reject_promise(vm);
        }
        Obj *arr = argv[0].u.o;
        double pos = 0; int haspos = 0;
        if (argc > 1 && argv[1].t == V_NUM) { pos = argv[1].u.n; haspos = 1; }
        if (!strcmp(name, "readv")) {
            double total = 0;
            for (int i = 0; i < arr->len; i++) {
                unsigned char *tmp = NULL; int cap = 0;
                if (!modb_get_ta_bytes(vm, arr->items[i], &tmp, &cap)) { vm_throw_type(vm, "The \"buffers\" argument must contain ArrayBufferView entries"); return modfs_reject_promise(vm); }
                free(tmp);
                ssize_t got = 0;
                if (!modfs_read_into(vm, fd, arr->items[i], 0, cap, pos + total, haspos, &got)) return mod_reject_thrown(vm);
                total += got;
                if (got < cap) break;
            }
            Obj *r = obj_new(OBJ_OBJECT);
            obj_set(r, "bytesRead", v_num(total));
            obj_set(r, "buffers", argv[0]);
            return modfs_resolve_promise(vm, v_obj(r));
        }
        Buf all; buf_init(&all);
        for (int i = 0; i < arr->len; i++) {
            unsigned char *tmp = NULL; int n = 0;
            if (!modb_get_ta_bytes(vm, arr->items[i], &tmp, &n)) { free(all.data); vm_throw_type(vm, "The \"buffers\" argument must contain ArrayBufferView entries"); return modfs_reject_promise(vm); }
            if (n > 0) modfs_buf_append(&all, tmp, (size_t)n);
            free(tmp);
        }
        ssize_t w = 0;
        int ok = modfs_write_bytes(vm, fd, (const unsigned char *)(all.data ? all.data : ""), (long long)all.len, pos, haspos, "writev", &w);
        free(all.data);
        if (!ok) return mod_reject_thrown(vm);
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "bytesWritten", v_num((double)w));
        obj_set(r, "buffers", argv[0]);
        return modfs_resolve_promise(vm, v_obj(r));
    }
    if (!strcmp(name, "stat")) {
        struct stat st;
        if (fstat(fd, &st) != 0) { modn_throw_errno(vm, "fstat", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, modn_stat_obj(vm, &st));
    }
    if (!strcmp(name, "truncate")) {
        off_t len = (argc > 0 && argv[0].t == V_NUM) ? (off_t)argv[0].u.n : 0;
        if (ftruncate(fd, len) != 0) { modn_throw_errno(vm, "ftruncate", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "chmod")) {
        mode_t md = (argc > 0) ? (mode_t)value_to_number(argv[0]) : 0644;
        if (fchmod(fd, md) != 0) { modn_throw_errno(vm, "fchmod", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "chown")) {
        uid_t uid = argc > 0 ? (uid_t)value_to_number(argv[0]) : (uid_t)-1;
        gid_t gid = argc > 1 ? (gid_t)value_to_number(argv[1]) : (gid_t)-1;
        if (fchown(fd, uid, gid) != 0) { modn_throw_errno(vm, "fchown", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "utimes")) {
        struct timeval tv[2];
        if (!modfs_timeval_from(vm, argc > 0 ? argv[0] : v_num(0), &tv[0]) ||
            !modfs_timeval_from(vm, argc > 1 ? argv[1] : v_num(0), &tv[1])) return mod_reject_thrown(vm);
        if (futimes(fd, tv) != 0) { modn_throw_errno(vm, "futimes", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "sync") || !strcmp(name, "datasync")) {
        int rc = !strcmp(name, "sync") ? fsync(fd) : fdatasync(fd);
        if (rc != 0) { modn_throw_errno(vm, !strcmp(name, "sync") ? "fsync" : "fdatasync", "", errno); return mod_reject_thrown(vm); }
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "close")) {
        int rc = close(fd);
        if (rc != 0) { modn_throw_errno(vm, "close", "", errno); return mod_reject_thrown(vm); }
        obj_set(fo, "\001_fd_num", v_num(-1));
        obj_set(fo, "fd", v_num(-1));
        return modfs_resolve_promise(vm, v_undef());
    }
    if (!strcmp(name, "createReadStream") || !strcmp(name, "createWriteStream")) {
        Value pathv = get_property(vm, v_obj(fo), "\001_path");
        if (vm_stopped(vm)) return mod_reject_thrown(vm);
        if (pathv.t != V_STR) { vm_throw_type(vm, "FileHandle has no path"); return modfs_reject_promise(vm); }
        Value fsv = mod_node_builtin_exports(vm, "fs");
        Value fn = get_property(vm, fsv, !strcmp(name, "createReadStream") ? "createReadStream" : "createWriteStream");
        if (vm_stopped(vm)) return mod_reject_thrown(vm);
        Value args[2];
        int n = 1; args[0] = pathv;
        if (argc > 0) { args[1] = argv[0]; n = 2; }
        Value stream = call_value(vm, fn, v_undef(), n, args);
        if (vm_stopped(vm)) return mod_reject_thrown(vm);
        return modfs_resolve_promise(vm, stream);
    }
    return modfs_resolve_promise(vm, v_undef());
}

/* ---------- fs streams ---------- */
static void modfs_schedule_emit(VM *vm, Value stream, const char *event, Value arg, int hasArg) {
    Obj *h = NULL;
    Value fn = mods_make_helper("fsStreamEvent", 13555, &h);
    obj_set(h, "\001stream", stream);
    obj_set(h, "\001event", v_str(event));
    if (hasArg) { obj_set(h, "\001arg", arg); obj_set(h, "\001hasArg", v_bool(1)); }
    else obj_set(h, "\001hasArg", v_bool(0));
    task_push_fn(vm, fn, 0, NULL);
}

static Value modfs_construct_stream(VM *vm, const char *ctor_name, Obj *opts) {
    Value sv = mod_node_builtin_exports(vm, "stream");
    if (sv.t != V_OBJ || !sv.u.o) { vm_throw_type(vm, "stream module unavailable"); return v_undef(); }
    Value ctor = get_property(vm, sv, ctor_name);
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(ctor)) { vm_throw_type(vm, "stream constructor unavailable"); return v_undef(); }
    Value ov = v_obj(opts);
    return construct_value(vm, ctor, 1, &ov, ctor);
}

static Value modfs_create_read_stream(VM *vm, int argc, Value *argv) {
    char *path = modn_arg(vm, argc, argv, 0);
    Obj *st = obj_new(OBJ_OBJECT);
    int fd = -1, autoClose = 1, flags = O_RDONLY;
    double start = 0, end = -1, hwm = 65536;
    int enc = 0;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value v = get_property(vm, argv[1], "flags");
        if (!vm_stopped(vm) && v.t != V_UNDEF) { if (!modfs_parse_flags(vm, v, &flags)) { free(path); return v_undef(); } }
        v = get_property(vm, argv[1], "autoClose"); if (!vm_stopped(vm) && v.t != V_UNDEF) autoClose = value_to_bool(v);
        v = get_property(vm, argv[1], "start"); if (!vm_stopped(vm) && v.t == V_NUM) start = v.u.n;
        v = get_property(vm, argv[1], "end"); if (!vm_stopped(vm) && v.t == V_NUM) end = v.u.n;
        v = get_property(vm, argv[1], "highWaterMark"); if (!vm_stopped(vm) && v.t == V_NUM) hwm = v.u.n;
        v = get_property(vm, argv[1], "encoding"); if (!vm_stopped(vm) && v.t == V_STR) enc = modfs_enc_from_arg(vm, v, 0);
        if (vm_stopped(vm)) { free(path); return v_undef(); }
    } else if (argc > 1 && argv[1].t == V_STR) {
        enc = modfs_enc_from_arg(vm, argv[1], 0);
        if (!enc && vm->throwing) { free(path); return v_undef(); }
    }
    fd = open(path, flags, 0666);
    int openErr = (fd < 0) ? errno : 0;
    Obj *opts = obj_new(OBJ_OBJECT);
    Value readfn = modn_new_fn("_read", 13552);
    obj_set(opts, "read", readfn);
    if (hwm > 0) obj_set(opts, "highWaterMark", v_num(hwm));
    if (enc) obj_set(opts, "encoding", v_str(modfs_enc_name(enc)));
    Value stream = modfs_construct_stream(vm, "Readable", opts);
    if (vm_stopped(vm)) { if (fd >= 0) close(fd); free(path); return v_undef(); }
    Obj *so = stream.t == V_OBJ ? stream.u.o : NULL;
    obj_set(st, "\001fd", v_num((double)fd));
    obj_set(st, "\001_pos", v_num(start));
    obj_set(st, "\001_end", v_num(end));
    obj_set(st, "\001_autoClose", v_bool(autoClose));
    obj_set(st, "\001_closed", v_bool(fd < 0));
    obj_set(st, "\001_eofPushed", v_bool(0));
    obj_set(st, "\001_reading", v_bool(0));
    obj_set(st, "\001_bytesRead", v_num(0));
    obj_set(st, "\001_path", v_str(path));
    if (so) {
        obj_define_data(so, "\001_fsstream", v_obj(st), 1, 0, 1);
        obj_set(so, "path", v_str(path));
        obj_set(so, "fd", v_num((double)fd));
        obj_set(so, "pending", v_bool(fd < 0));
        obj_set(so, "bytesRead", v_num(0));
        obj_set(so, "start", v_num(start));
        if (end >= 0) obj_set(so, "end", v_num(end));
        obj_set(so, "autoClose", v_bool(autoClose));
        if (fd < 0) {
            Value e = v_undef();
            {
                char msg[512];
                snprintf(msg, sizeof(msg), "%s: %s, open '%s'", modn_err_code(openErr), strerror(openErr), path);
                e = v_str(msg);
            }
            modfs_schedule_emit(vm, stream, "error", e, 1);
            modfs_schedule_emit(vm, stream, "close", v_undef(), 0);
        } else {
            modfs_schedule_emit(vm, stream, "open", v_num((double)fd), 1);
            modfs_schedule_emit(vm, stream, "ready", v_undef(), 0);
        }
    }
    free(path);
    return stream;
}

static Value modfs_create_write_stream(VM *vm, int argc, Value *argv) {
    char *path = modn_arg(vm, argc, argv, 0);
    Obj *st = obj_new(OBJ_OBJECT);
    int fd = -1, autoClose = 1, flags = O_WRONLY | O_CREAT | O_TRUNC;
    double start = 0, hwm = 16384;
    int enc = MODB_ENC_UTF8;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value v = get_property(vm, argv[1], "flags");
        if (!vm_stopped(vm) && v.t != V_UNDEF) { if (!modfs_parse_flags(vm, v, &flags)) { free(path); return v_undef(); } }
        v = get_property(vm, argv[1], "autoClose"); if (!vm_stopped(vm) && v.t != V_UNDEF) autoClose = value_to_bool(v);
        v = get_property(vm, argv[1], "start"); if (!vm_stopped(vm) && v.t == V_NUM) start = v.u.n;
        v = get_property(vm, argv[1], "highWaterMark"); if (!vm_stopped(vm) && v.t == V_NUM) hwm = v.u.n;
        v = get_property(vm, argv[1], "encoding"); if (!vm_stopped(vm) && v.t == V_STR) { enc = modfs_enc_from_arg(vm, v, MODB_ENC_UTF8); if (!enc) { free(path); return v_undef(); } }
        if (vm_stopped(vm)) { free(path); return v_undef(); }
    }
    fd = open(path, flags, 0666);
    int openErr = (fd < 0) ? errno : 0;
    Obj *opts = obj_new(OBJ_OBJECT);
    Value writefn = modn_new_fn("_write", 13553);
    Value finalfn = modn_new_fn("_final", 13554);
    obj_set(opts, "write", writefn);
    obj_set(opts, "final", finalfn);
    if (hwm > 0) obj_set(opts, "highWaterMark", v_num(hwm));
    Value stream = modfs_construct_stream(vm, "Writable", opts);
    if (vm_stopped(vm)) { if (fd >= 0) close(fd); free(path); return v_undef(); }
    Obj *so = stream.t == V_OBJ ? stream.u.o : NULL;
    obj_set(st, "\001fd", v_num((double)fd));
    obj_set(st, "\001_pos", v_num(start));
    obj_set(st, "\001_autoClose", v_bool(autoClose));
    obj_set(st, "\001_closed", v_bool(fd < 0));
    obj_set(st, "\001_bytesWritten", v_num(0));
    obj_set(st, "\001_path", v_str(path));
    if (so) {
        obj_define_data(so, "\001_fsstream", v_obj(st), 1, 0, 1);
        obj_set(so, "path", v_str(path));
        obj_set(so, "fd", v_num((double)fd));
        obj_set(so, "pending", v_bool(fd < 0));
        obj_set(so, "bytesWritten", v_num(0));
        obj_set(so, "autoClose", v_bool(autoClose));
        obj_set(so, "start", v_num(start));
        if (fd < 0) {
            char msg[512];
            snprintf(msg, sizeof(msg), "%s: %s, open '%s'", modn_err_code(openErr), strerror(openErr), path);
            modfs_schedule_emit(vm, stream, "error", v_str(msg), 1);
            modfs_schedule_emit(vm, stream, "close", v_undef(), 0);
        } else {
            modfs_schedule_emit(vm, stream, "open", v_num((double)fd), 1);
            modfs_schedule_emit(vm, stream, "ready", v_undef(), 0);
        }
    }
    free(path);
    return stream;
}

/* ---------- Dir helpers ---------- */
static void modfs_dir_next(VM *vm, Value thisv, Value *out, int *iserr) {
    *iserr = 0; *out = v_null();
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); *iserr = 1; return; }
    Value cl = get_property(vm, thisv, "\001_closed");
    if (!vm_stopped(vm) && cl.t == V_BOOL && cl.u.b) {
        modn_throw_code(vm, "Error", "ERR_DIR_CLOSED", "Directory handle was closed");
        *iserr = 1; return;
    }
    Value ev = get_property(vm, thisv, "\001_entries");
    Value iv = get_property(vm, thisv, "\001_idx");
    if (ev.t != V_OBJ || !ev.u.o || ev.u.o->type != OBJ_ARRAY) return;
    int idx = iv.t == V_NUM ? (int)iv.u.n : 0;
    if (idx >= ev.u.o->len) { *out = v_null(); return; }
    *out = ev.u.o->items[idx];
    obj_set(thisv.u.o, "\001_idx", v_num(idx + 1));
}

/* ---------- fs sync/async dispatch ---------- */
static Value modfs_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv;
    if (mode >= 13500 && mode < 13501) {
        Value cb = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001cb") : v_undef();
        Value av = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001args") : v_undef();
        if (!vm_stopped(vm) && value_is_callable_value(cb)) {
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY)
                call_value(vm, cb, v_undef(), av.u.o->len, av.u.o->items);
            else call_value(vm, cb, v_undef(), 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 13510 && mode < 13511) {
        Value cb = v_undef();
        int cbIdx = -1;
        for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; cbIdx = i; break; }
        if (!value_is_callable_value(cb)) { vm_throw_type(vm, "The \"cb\" argument must be of type function"); return v_undef(); }
        char syname[128];
        snprintf(syname, sizeof(syname), "%sSync", name);
        Value fsv = mod_node_builtin_exports(vm, "fs");
        Value sf = get_property(vm, fsv, syname);
        if (vm_stopped(vm)) { Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; if (err.t == V_UNDEF) return v_undef(); Value a[1] = { err }; modfs_schedule_args(vm, cb, 1, a); return v_undef(); }
        if (!value_is_callable_value(sf)) { vm_throw_type(vm, "Node fs sync function unavailable"); return v_undef(); }
        Value rv = call_value(vm, sf, v_undef(), cbIdx, argv);
        if (vm->throwing) {
            Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
            Value a[1] = { err };
            modfs_schedule_args(vm, cb, 1, a);
            return v_undef();
        }
        int nores = (!strcmp(name, "writeFile") || !strcmp(name, "appendFile") || !strcmp(name, "rename") ||
                     !strcmp(name, "unlink") || !strcmp(name, "rm") || !strcmp(name, "rmdir") ||
                     !strcmp(name, "chmod") || !strcmp(name, "chown") || !strcmp(name, "lchown") ||
                     !strcmp(name, "lchmod") || !strcmp(name, "truncate") || !strcmp(name, "close") ||
                     !strcmp(name, "fsync") || !strcmp(name, "fdatasync") || !strcmp(name, "ftruncate") ||
                     !strcmp(name, "fchmod") || !strcmp(name, "fchown") || !strcmp(name, "futimes") ||
                     !strcmp(name, "utimes") || !strcmp(name, "lutimes") || !strcmp(name, "symlink") ||
                     !strcmp(name, "link") || !strcmp(name, "access"));
        if (!strcmp(name, "read")) {
            Value a[3] = { v_null(), rv, cbIdx > 1 ? argv[1] : v_undef() };
            modfs_schedule_args(vm, cb, 3, a);
        } else if (!strcmp(name, "write")) {
            Value a[3] = { v_null(), rv, cbIdx > 1 ? argv[1] : v_undef() };
            modfs_schedule_args(vm, cb, 3, a);
        } else if (nores) {
            Value a[1] = { v_null() };
            modfs_schedule_args(vm, cb, 1, a);
        } else {
            Value a[2] = { v_null(), rv };
            modfs_schedule_args(vm, cb, rv.t == V_UNDEF ? 1 : 2, a);
        }
        return v_undef();
    }
    if (mode >= 13512 && mode < 13513) {
        int flags = O_RDONLY; mode_t md = 0666;
        if (!modfs_parse_flags(vm, argc > 1 ? argv[1] : v_undef(), &flags)) return mod_reject_thrown(vm);
        if (argc > 2 && argv[2].t == V_NUM) md = (mode_t)argv[2].u.n;
        char *p = modn_arg(vm, argc, argv, 0);
        int fd = open(p, flags, md);
        if (fd < 0) { modn_throw_errno(vm, "open", p, errno); free(p); return mod_reject_thrown(vm); }
        Value fh = modfs_make_fh(vm, fd, p);
        free(p);
        return modfs_resolve_promise(vm, fh);
    }
    if (mode >= 13513 && mode < 13514) {
        /* fs.exists(path, cb) */
        Value cb = v_undef();
        for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
        if (!value_is_callable_value(cb)) { vm_throw_type(vm, "The \"callback\" argument must be of type function"); return v_undef(); }
        char *p = modn_arg(vm, argc, argv, 0);
        int ok = access(p, F_OK) == 0;
        free(p);
        Value a[1] = { v_bool(ok) };
        modfs_schedule_args(vm, cb, 1, a);
        return v_undef();
    }
    if (mode >= 13514 && mode < 13515) {
        /* fs.promises.glob -> AsyncIterator */
        Obj *it = obj_new(OBJ_OBJECT);
        Value pv = env_get(vm->global, "\001_globiter_proto");
        if (pv.t == V_OBJ && pv.u.o) it->proto = pv.u.o;
        Value fsv = mod_node_builtin_exports(vm, "fs");
        Value gs = get_property(vm, fsv, "globSync");
        if (vm_stopped(vm)) {
            Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
            obj_set(it, "\001_err", err);
            obj_set(it, "\001_items", v_obj(obj_new(OBJ_ARRAY)));
        } else {
            Value res = call_value(vm, gs, v_undef(), argc, argv);
            if (vm_stopped(vm)) {
                Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
                obj_set(it, "\001_err", err);
                obj_set(it, "\001_items", v_obj(obj_new(OBJ_ARRAY)));
            } else {
                obj_set(it, "\001_items", res.t == V_OBJ ? res : v_obj(obj_new(OBJ_ARRAY)));
                obj_set(it, "\001_err", v_undef());
            }
        }
        obj_set(it, "\001_idx", v_num(0));
        return v_obj(it);
    }
    if (mode >= 13550 && mode < 13552) {
        return (mode >= 13551 || strstr(name, "WriteStream")) ? modfs_create_write_stream(vm, argc, argv) : modfs_create_read_stream(vm, argc, argv);
    }
    if (mode >= 13552 && mode < 13553) {
        /* ReadStream _read */
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Value stv = get_property(vm, thisv, "\001_fsstream");
        if (vm_stopped(vm)) return v_undef();
        if (stv.t != V_OBJ || !stv.u.o) return v_undef();
        Obj *st = stv.u.o;
        Value pushv = get_property(vm, thisv, "push");
        if (vm_stopped(vm)) return v_undef();
        Value clv = get_property(vm, v_obj(st), "\001_closed");
        Value eofv = get_property(vm, v_obj(st), "\001_eofPushed");
        if ((clv.t == V_BOOL && clv.u.b) || (eofv.t == V_BOOL && eofv.u.b)) return v_undef();
        int fd = (int)(get_property(vm, v_obj(st), "\001fd").t == V_NUM ? get_property(vm, v_obj(st), "\001fd").u.n : -1);
        double pos = get_property(vm, v_obj(st), "\001_pos").t == V_NUM ? get_property(vm, v_obj(st), "\001_pos").u.n : 0;
        double end = get_property(vm, v_obj(st), "\001_end").t == V_NUM ? get_property(vm, v_obj(st), "\001_end").u.n : -1;
        int autoClose = get_property(vm, v_obj(st), "\001_autoClose").t == V_BOOL ? get_property(vm, v_obj(st), "\001_autoClose").u.b : 1;
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; return v_undef(); }
        double wantd = argc > 0 && argv[0].t == V_NUM && argv[0].u.n > 0 ? argv[0].u.n : 65536;
        int want = wantd > 65536 ? 65536 : (int)wantd;
        if (end >= 0) {
            long long remain = (long long)(end - pos + 1);
            if (remain <= 0) {
                obj_set(st, "\001_eofPushed", v_bool(1));
                if (autoClose && fd >= 0) { close(fd); obj_set(st, "\001_closed", v_bool(1)); obj_set(st, "\001fd", v_num(-1)); obj_set(thisv.u.o, "fd", v_num(-1)); }
                if (value_is_callable_value(pushv)) { Value a[1] = { v_null() }; call_value(vm, pushv, thisv, 1, a); }
                return v_undef();
            }
            if (remain < want) want = (int)remain;
        }
        if (fd < 0) {
            obj_set(st, "\001_eofPushed", v_bool(1));
            if (value_is_callable_value(pushv)) { Value a[1] = { v_null() }; call_value(vm, pushv, thisv, 1, a); }
            return v_undef();
        }
        unsigned char *tmp = (unsigned char *)malloc((size_t)want);
        if (!tmp) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
        ssize_t r = pread(fd, tmp, (size_t)want, (off_t)pos);
        if (r < 0) {
            int e = errno; free(tmp);
            char msg[256]; snprintf(msg, sizeof(msg), "%s: %s, read", modn_err_code(e), strerror(e));
            Value ev = v_str(msg);
            Value em = get_property(vm, thisv, "emit");
            if (value_is_callable_value(em)) {
                Value ea[2] = { v_str("error"), ev };
                call_value(vm, em, thisv, 2, ea);
            }
            if (autoClose) { close(fd); obj_set(st, "\001_closed", v_bool(1)); obj_set(st, "\001fd", v_num(-1)); }
            return v_undef();
        }
        if (r == 0) {
            free(tmp);
            obj_set(st, "\001_eofPushed", v_bool(1));
            if (autoClose) {
                close(fd);
                obj_set(st, "\001_closed", v_bool(1));
                obj_set(st, "\001fd", v_num(-1));
                obj_set(thisv.u.o, "fd", v_num(-1));
            }
            if (value_is_callable_value(pushv)) { Value a[1] = { v_null() }; call_value(vm, pushv, thisv, 1, a); }
            return v_undef();
        }
        Value chunk = zlib_buffer_from(vm, tmp, (size_t)r);
        free(tmp);
        pos += (double)r;
        obj_set(st, "\001_pos", v_num(pos));
        Value br = get_property(vm, v_obj(st), "\001_bytesRead");
        double total = (br.t == V_NUM ? br.u.n : 0) + (double)r;
        obj_set(st, "\001_bytesRead", v_num(total));
        obj_set(thisv.u.o, "bytesRead", v_num(total));
        if (value_is_callable_value(pushv)) { Value a[1] = { chunk }; call_value(vm, pushv, thisv, 1, a); }
        return v_undef();
    }
    if (mode >= 13553 && mode < 13554) {
        /* WriteStream _write */
        Value cb = argc > 2 ? argv[2] : v_undef();
        if (thisv.t != V_OBJ || !thisv.u.o) { return v_undef(); }
        Value stv = get_property(vm, thisv, "\001_fsstream");
        if (vm_stopped(vm)) return v_undef();
        Obj *st = stv.t == V_OBJ ? stv.u.o : NULL;
        int fd = st ? (int)(get_property(vm, v_obj(st), "\001fd").t == V_NUM ? get_property(vm, v_obj(st), "\001fd").u.n : -1) : -1;
        if (fd < 0) {
            if (value_is_callable_value(cb)) { Value a[1] = { v_str("EBADF: bad file descriptor, write") }; call_value(vm, cb, v_undef(), 1, a); }
            return v_undef();
        }
        unsigned char *p = NULL; size_t nsz = 0;
        if (!zlib_input_bytes(vm, argc > 0 ? argv[0] : v_undef(), &p, &nsz)) {
            if (vm->throwing) {
                Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
                if (value_is_callable_value(cb)) { Value a[1] = { err }; call_value(vm, cb, v_undef(), 1, a); }
            }
            return v_undef();
        }
        double pos = get_property(vm, v_obj(st), "\001_pos").t == V_NUM ? get_property(vm, v_obj(st), "\001_pos").u.n : 0;
        size_t off = 0; int err = 0;
        while (off < nsz) {
            ssize_t w = pwrite(fd, p + off, nsz - off, (off_t)(pos + off));
            if (w < 0) { if (errno == EINTR) continue; err = errno; break; }
            if (w == 0) break;
            off += (size_t)w;
        }
        free(p);
        if (err) {
            char msg[256]; snprintf(msg, sizeof(msg), "%s: %s, write", modn_err_code(err), strerror(err));
            if (value_is_callable_value(cb)) { Value a[1] = { v_str(msg) }; call_value(vm, cb, v_undef(), 1, a); }
            return v_undef();
        }
        pos += (double)off;
        obj_set(st, "\001_pos", v_num(pos));
        Value bw = get_property(vm, v_obj(st), "\001_bytesWritten");
        double total = (bw.t == V_NUM ? bw.u.n : 0) + (double)off;
        obj_set(st, "\001_bytesWritten", v_num(total));
        obj_set(thisv.u.o, "bytesWritten", v_num(total));
        if (value_is_callable_value(cb)) { Value a[1] = { v_null() }; call_value(vm, cb, v_undef(), 1, a); }
        return v_undef();
    }
    if (mode >= 13554 && mode < 13555) {
        /* WriteStream _final */
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value stv = get_property(vm, thisv, "\001_fsstream");
            if (!vm_stopped(vm) && stv.t == V_OBJ && stv.u.o) {
                Obj *st = stv.u.o;
                Value clv = get_property(vm, v_obj(st), "\001_closed");
                if (!(clv.t == V_BOOL && clv.u.b)) {
                    int fd = get_property(vm, v_obj(st), "\001fd").t == V_NUM ? (int)get_property(vm, v_obj(st), "\001fd").u.n : -1;
                    int ac = get_property(vm, v_obj(st), "\001_autoClose").t == V_BOOL ? get_property(vm, v_obj(st), "\001_autoClose").u.b : 1;
                    if (ac && fd >= 0) { close(fd); obj_set(st, "\001_closed", v_bool(1)); obj_set(st, "\001fd", v_num(-1)); obj_set(thisv.u.o, "fd", v_num(-1)); }
                }
            }
        }
        if (value_is_callable_value(cb)) { Value a[1] = { v_null() }; call_value(vm, cb, v_undef(), 1, a); }
        return v_undef();
    }
    if (mode >= 13555 && mode < 13556) {
        Value stream = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001stream") : v_undef();
        Value ev = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001event") : v_undef();
        Value has = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001hasArg") : v_undef();
        Value arg = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001arg") : v_undef();
        if (vm_stopped(vm)) return v_undef();
        if (stream.t == V_OBJ && stream.u.o) {
            Value emitv = get_property(vm, stream, "emit");
            if (!vm_stopped(vm) && value_is_callable_value(emitv)) {
                Value a[2];
                a[0] = ev.t == V_STR ? ev : v_str("");
                if (has.t == V_BOOL && has.u.b) {
                    a[1] = arg;
                    call_value(vm, emitv, stream, !strcmp(a[0].u.s ? a[0].u.s : "", "ready") ? 1 : 2, a);
                } else call_value(vm, emitv, stream, 1, a);
            }
        }
        return v_undef();
    }
    if (mode >= 13560 && mode < 13561) {
        /* Dir methods */
        if (!strcmp(name, "readSync")) { Value out; int err = 0; modfs_dir_next(vm, thisv, &out, &err); return err ? v_undef() : out; }
        if (!strcmp(name, "closeSync")) {
            if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            obj_set(thisv.u.o, "\001_closed", v_bool(1)); return v_undef();
        }
        if (!strcmp(name, "read")) {
            Value cb = v_undef();
            for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
            Value out; int err = 0; modfs_dir_next(vm, thisv, &out, &err);
            if (value_is_callable_value(cb)) {
                if (err) {
                    Value e = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
                    Value a[2] = { e, v_undef() }; modfs_schedule_args(vm, cb, 2, a);
                } else { Value a[2] = { v_null(), out }; modfs_schedule_args(vm, cb, 2, a); }
            } else if (err) return mod_reject_thrown(vm);
            else return modfs_resolve_promise(vm, out);
            return v_undef();
        }
        if (!strcmp(name, "close")) {
            Value cb = v_undef();
            for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
            if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "\001_closed", v_bool(1));
            if (value_is_callable_value(cb)) {
                Value a[1] = { v_null() }; modfs_schedule_args(vm, cb, 1, a);
                return v_undef();
            }
            return modfs_resolve_promise(vm, v_undef());
        }
        return v_undef();
    }
    if (mode >= 13565 && mode < 13566) {
        /* Dirent predicates */
        if (thisv.t != V_OBJ || !thisv.u.o) return v_bool(0);
        Value kv = get_property(vm, thisv, "\001_kind");
        int k = kv.t == V_NUM ? (int)kv.u.n : 0;
        int want = 0;
        if (!strcmp(name, "isFile")) want = 1;
        else if (!strcmp(name, "isDirectory")) want = 2;
        else if (!strcmp(name, "isSymbolicLink")) want = 3;
        else if (!strcmp(name, "isFIFO")) want = 4;
        else if (!strcmp(name, "isSocket")) want = 5;
        else if (!strcmp(name, "isCharacterDevice")) want = 6;
        else if (!strcmp(name, "isBlockDevice")) want = 7;
        else want = 0;
        return v_bool(k == want);
    }
    if (mode >= 13570 && mode < 13571) {
        return modfs_fh_call(vm, thisv, name, argc, argv);
    }
    if (mode >= 13571 && mode < 13572) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "FileHandle constructor is not constructible");
        return v_undef();
    }
    if (mode >= 13572 && mode < 13573) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Dir constructor is not constructible");
        return v_undef();
    }
    if (mode >= 13573 && mode < 13574) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "Dirent constructor is not constructible");
        return v_undef();
    }
    if (mode >= 13574 && mode < 13575) {
        Obj *o = obj_new(OBJ_OBJECT);
        return v_obj(o);
    }
    if (mode >= 13580 && mode < 13582) {
        if (mode >= 13581 && mode < 13582) return thisv;
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return modfs_reject_promise(vm); }
        Value ev = get_property(vm, thisv, "\001_err");
        if (vm_stopped(vm)) return modfs_reject_promise(vm);
        if (ev.t != V_UNDEF && ev.t != V_NULL) {
            obj_set(thisv.u.o, "\001_err", v_undef());
            Obj *p = promise_new(vm);
            promise_settle(vm, p, 2, ev);
            return v_obj(p);
        }
        Value iv = get_property(vm, thisv, "\001_items");
        Value xv = get_property(vm, thisv, "\001_idx");
        int idx = xv.t == V_NUM ? (int)xv.u.n : 0;
        Obj *r = obj_new(OBJ_OBJECT);
        if (iv.t == V_OBJ && iv.u.o && iv.u.o->type == OBJ_ARRAY && idx < iv.u.o->len) {
            obj_set(r, "value", iv.u.o->items[idx]);
            obj_set(r, "done", v_bool(0));
            obj_set(thisv.u.o, "\001_idx", v_num(idx + 1));
        } else {
            obj_set(r, "value", v_undef());
            obj_set(r, "done", v_bool(1));
        }
        return modfs_resolve_promise(vm, v_obj(r));
    }
    if (mode >= 13582 && mode < 13586) {
        if (mode >= 13582 && mode < 13583) {
            if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            Obj *it = obj_new(OBJ_OBJECT);
            Value ipv = env_get(vm->global, "\001_diriter_proto");
            if (ipv.t == V_OBJ && ipv.u.o) it->proto = ipv.u.o;
            obj_set(it, "\001_dir", thisv);
            return v_obj(it);
        }
        if (mode >= 13585 && mode < 13586) return thisv;
        if (mode >= 13583 && mode < 13584) {
            if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return modfs_reject_promise(vm); }
            Value dv = get_property(vm, thisv, "\001_dir");
            if (vm_stopped(vm)) return modfs_reject_promise(vm);
            if (dv.t != V_OBJ || !dv.u.o) { vm_throw_type(vm, "Illegal invocation"); return modfs_reject_promise(vm); }
            Value out; int err = 0; modfs_dir_next(vm, dv, &out, &err);
            if (err) return mod_reject_thrown(vm);
            Obj *r = obj_new(OBJ_OBJECT);
            obj_set(r, "value", out.t == V_NULL ? v_undef() : out);
            obj_set(r, "done", v_bool(out.t == V_NULL));
            return modfs_resolve_promise(vm, v_obj(r));
        }
        if (mode >= 13584 && mode < 13585) {
            if (thisv.t == V_OBJ && thisv.u.o) {
                Value dv = get_property(vm, thisv, "\001_dir");
                if (!vm_stopped(vm) && dv.t == V_OBJ && dv.u.o) obj_set(dv.u.o, "\001_closed", v_bool(1));
            }
            Obj *r = obj_new(OBJ_OBJECT);
            obj_set(r, "value", argc > 0 ? argv[0] : v_undef());
            obj_set(r, "done", v_bool(1));
            return modfs_resolve_promise(vm, v_obj(r));
        }
    }
    return v_undef();
}

static void modfs_augment_module(VM *vm, Obj *f) {
    env_define(vm->global, "\001_fs_module", v_obj(f));
    const char *sync_names[] = {"openSync","readSync","writeSync","closeSync","fstatSync","fsyncSync","fdatasyncSync",
        "ftruncateSync","fchmodSync","fchownSync","futimesSync","utimesSync","lutimesSync","chownSync","lchownSync",
        "lchmodSync","linkSync","statfsSync","opendirSync","cpSync","globSync","readvSync","writevSync",NULL};
    for (int i = 0; sync_names[i]; i++) modn_def(f, sync_names[i], 0);
    const char *async_names[] = {"readFile","writeFile","appendFile","mkdir","rmdir","rm","unlink","rename","copyFile",
        "realpath","stat","lstat","readdir","mkdtemp","chmod","access","truncate","readlink","symlink","open","close",
        "read","write","fstat","fsync","fdatasync","ftruncate","fchmod","fchown","futimes","utimes","lutimes","chown",
        "lchown","link","cp","glob","statfs","opendir","readv","writev",NULL};
    for (int i = 0; async_names[i]; i++) modn_def(f, async_names[i], 13510);
    modn_def(f, "exists", 13513);
    modn_def(f, "createReadStream", 13550);
    modn_def(f, "createWriteStream", 13551);
    /* constructors and prototypes */
    modfs_dir_proto(vm);
    modfs_dirent_proto(vm);
    modfs_fh_proto(vm);
    Value dv = env_get(vm->global, "\001_dir_ctor");
    Value ev = env_get(vm->global, "\001_dirent_ctor");
    if (dv.t == V_OBJ) obj_set(f, "Dir", dv);
    if (ev.t == V_OBJ) obj_set(f, "Dirent", ev);
    /* constants additions */
    Value cv = get_property(vm, v_obj(f), "constants");
    if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; cv = v_undef(); }
    if (cv.t == V_OBJ && cv.u.o) {
        Obj *c = cv.u.o;
        obj_set(c, "O_CLOEXEC", v_num(O_CLOEXEC));
        obj_set(c, "O_NOFOLLOW", v_num(O_NOFOLLOW));
#ifdef O_DIRECTORY
        obj_set(c, "O_DIRECTORY", v_num(O_DIRECTORY));
#endif
#ifdef O_SYNC
        obj_set(c, "O_SYNC", v_num(O_SYNC));
#endif
        obj_set(c, "S_IFMT", v_num(S_IFMT));
        obj_set(c, "S_IFREG", v_num(S_IFREG));
        obj_set(c, "S_IFDIR", v_num(S_IFDIR));
        obj_set(c, "S_IFLNK", v_num(S_IFLNK));
        obj_set(c, "S_IRUSR", v_num(S_IRUSR)); obj_set(c, "S_IWUSR", v_num(S_IWUSR)); obj_set(c, "S_IXUSR", v_num(S_IXUSR));
        obj_set(c, "S_IRGRP", v_num(S_IRGRP)); obj_set(c, "S_IWGRP", v_num(S_IWGRP)); obj_set(c, "S_IXGRP", v_num(S_IXGRP));
        obj_set(c, "S_IROTH", v_num(S_IROTH)); obj_set(c, "S_IWOTH", v_num(S_IWOTH)); obj_set(c, "S_IXOTH", v_num(S_IXOTH));
        obj_set(c, "COPYFILE_EXCL", v_num(1));
        obj_set(c, "COPYFILE_FICLONE", v_num(2));
        obj_set(c, "COPYFILE_FICLONE_FORCE", v_num(4));
    }
    /* ReadStream/WriteStream constructor aliases */
    modn_def(f, "ReadStream", 13550);
    modn_def(f, "WriteStream", 13551);
    modn_def(f, "FileReadStream", 13550);
    modn_def(f, "FileWriteStream", 13551);
    obj_set(f, "Stats", modn_new_fn("Stats", 13574));
}

static void modfs_augment_promises(VM *vm, Obj *p) {
    const char *names[] = {"cp","statfs","utimes","lutimes","chown","lchown","link","opendir","readFile","writeFile","appendFile","lchmod",NULL};
    for (int i = 0; names[i]; i++) if (!obj_find_prop(p, names[i])) modn_def(p, names[i], 7000);
    if (!obj_find_prop(p, "open")) modn_def(p, "open", 13512);
    if (!obj_find_prop(p, "glob")) modn_def(p, "glob", 13514);
    Value fsv = env_get(vm->global, "\001_fs_module");
    if (fsv.t == V_OBJ && fsv.u.o) {
        Value cv = get_property(vm, fsv, "constants");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (cv.t == V_OBJ) obj_set(p, "constants", cv);
    }
    Value gv = env_get(vm->global, "\001_globiter_proto");
    if (gv.t != V_OBJ || !gv.u.o) {
        Obj *gp = obj_new(OBJ_OBJECT);
        gp->proto = vm->object_proto;
        modfs_def_proto(gp, "next", 13580);
        modfs_def_proto(gp, "return", 13580);
        modfs_def_proto(gp, "Symbol.\037asyncIterator", 13581);
        env_define(vm->global, "\001_globiter_proto", v_obj(gp));
    }
}
