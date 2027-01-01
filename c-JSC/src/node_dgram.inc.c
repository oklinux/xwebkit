/* c-JSC Node dgram builtin: UDP sockets on POSIX fds.
 * Pure C99/libc, integrated with the engine task queue and select pump. */
typedef struct DgOut {
    struct sockaddr_storage dst;
    socklen_t dstlen;
    char *data;
    size_t len;
    Value cb;
} DgOut;

typedef struct DgSock {
    Obj *obj;
    int fd;
    int family;          /* AF_INET or AF_INET6 */
    int bound;
    int closed;
    int connected;
    int ref;
    int reuse_addr;
    int ipv6_only;
    struct sockaddr_storage peer;
    socklen_t peerlen;
    DgOut *out;
    int out_n, out_cap;
    int recv_buf, send_buf;
    char last_err[128];
} DgSock;

#define DG_MAX 128
static DgSock *dg_socks[DG_MAX];
static int dg_sock_count = 0;

static void moddg_gc_mark(void) {
    for (int i = 0; i < dg_sock_count; i++) if (dg_socks[i] && dg_socks[i]->obj) gc_mark_obj(dg_socks[i]->obj);
}
static Obj *moddg_proto(VM *vm);
static Value moddg_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

static DgSock *dg_find(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value iv = get_property(vm, thisv, "\001dg_id");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (iv.t != V_NUM) return NULL;
    int idx = (int)iv.u.n;
    if (idx < 0 || idx >= dg_sock_count) return NULL;
    return dg_socks[idx];
}
static DgSock *dg_new(VM *vm, Obj *obj, int family) {
    if (dg_sock_count >= DG_MAX) return NULL;
    DgSock *d = xmalloc(sizeof(DgSock));
    memset(d, 0, sizeof(*d));
    d->fd = -1; d->obj = obj; d->family = family; d->ref = 1;
    int idx = dg_sock_count++;
    dg_socks[idx] = d;
    obj_set(obj, "\001dg_id", v_num(idx));
    return d;
}
static Value dg_buf_value(VM *vm, const char *p, int n) {
    Value out = modb_alloc_raw(vm, n);
    Obj *o = out.t == V_OBJ ? out.u.o : NULL;
    if (o) for (int i = 0; i < n; i++) modb_byte_set(o, i, (unsigned char)p[i]);
    return out;
}
static void dg_value_bytes(VM *vm, Value v, Buf *b) {
    if (v.t == V_STR) {
        char *s = value_to_cstring(vm, v);
        if (!vm_stopped(vm) && s) buf_append_n(b, s, strlen(s));
        free(s);
        return;
    }
    unsigned char *p = NULL; int n = 0;
    if (modb_get_ta_bytes(vm, v, &p, &n)) { if (n > 0) buf_append_n(b, (const char *)p, (size_t)n); free(p); return; }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value bv = modb_from_value(vm, v, 0, NULL);
    if (!vm_stopped(vm) && bv.t == V_OBJ && modb_get_ta_bytes(vm, bv, &p, &n)) {
        if (n > 0) buf_append_n(b, (const char *)p, (size_t)n);
        free(p);
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
}
static void dg_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) {
    Value a[8];
    if (argc > 6) argc = 6;
    a[0] = v_str(ev);
    for (int i = 0; i < argc; i++) a[i + 1] = argv[i];
    modn_events_method(vm, self, argc + 1, a, 4001, "emit");
}
static void dg_task(VM *vm, double mode, Value data) {
    task_push_fn(vm, modx_fn(vm, "dgEvent", mode, data), 0, NULL);
}
static void dg_schedule_cb(VM *vm, Value cb, Value err, int nvals, Value *vals) {
    if (!value_is_callable_value(cb)) return;
    Obj *job = obj_new(OBJ_OBJECT);
    obj_set(job, "cb", cb);
    Obj *args = obj_new(OBJ_ARRAY);
    array_push_raw(args, err);
    for (int i = 0; i < nvals; i++) array_push_raw(args, vals[i]);
    obj_set(job, "args", v_obj(args));
    dg_task(vm, 12490, v_obj(job));
}
static Value dg_error(VM *vm, int err, const char *sc) {
    const char *cs = "EIO";
    if (err == EADDRINUSE) cs = "EADDRINUSE";
    else if (err == EADDRNOTAVAIL) cs = "EADDRNOTAVAIL";
    else if (err == EACCES) cs = "EACCES";
    else if (err == ECONNREFUSED) cs = "ECONNREFUSED";
    else if (err == ENETUNREACH) cs = "ENETUNREACH";
    else if (err == EHOSTUNREACH) cs = "EHOSTUNREACH";
    else if (err == EMSGSIZE) cs = "EMSGSIZE";
    else if (err == EBADF) cs = "EBADF";
    else if (err == EINVAL) cs = "EINVAL";
    char msg[256];
    snprintf(msg, sizeof(msg), "%s %s", sc ? sc : "dgram", cs);
    Value ev = modx_make_error(vm, "Error", msg, cs);
    if (ev.t == V_OBJ && ev.u.o) {
        obj_set(ev.u.o, "errno", v_num(-err));
        obj_set(ev.u.o, "syscall", v_str(sc ? sc : "dgram"));
    }
    return ev;
}
static void dg_emit_error(VM *vm, Value self, int err, const char *sc) {
    Value ev = dg_error(vm, err, sc);
    Value a[1] = { ev };
    dg_emit(vm, self, "error", 1, a);
}
static void dg_set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}
static int dg_ensure_fd(VM *vm, DgSock *d) {
    if (d->closed) { if (vm) vm_throw_named(vm, "Error", "This socket has been closed"); return -1; }
    if (d->fd >= 0) return 0;
    int fd = socket(d->family, SOCK_DGRAM, 0);
    if (fd < 0) return -errno;
    if (d->reuse_addr) { int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)); }
#ifdef IPV6_V6ONLY
    if (d->family == AF_INET6 && d->ipv6_only) { int one = 1; setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof(one)); }
#endif
    if (d->recv_buf > 0) setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &d->recv_buf, sizeof(d->recv_buf));
    if (d->send_buf > 0) setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &d->send_buf, sizeof(d->send_buf));
    dg_set_nonblock(fd);
    d->fd = fd;
    return 0;
}
static int dg_autobind(VM *vm, DgSock *d) {
    if (d->bound) return 0;
    int r = dg_ensure_fd(vm, d);
    if (r < 0) return r;
    struct sockaddr_storage ss; socklen_t sl = sizeof(ss);
    memset(&ss, 0, sizeof(ss));
    if (d->family == AF_INET6) {
        struct sockaddr_in6 *a = (struct sockaddr_in6 *)&ss;
        a->sin6_family = AF_INET6; a->sin6_addr = in6addr_any; a->sin6_port = 0;
        sl = sizeof(*a);
    } else {
        struct sockaddr_in *a = (struct sockaddr_in *)&ss;
        a->sin_family = AF_INET; a->sin_addr.s_addr = htonl(INADDR_ANY); a->sin_port = 0;
        sl = sizeof(*a);
    }
    if (bind(d->fd, (struct sockaddr *)&ss, sl) != 0) return -errno;
    d->bound = 1;
    return 0;
}
static void dg_fill_rinfo(VM *vm, struct sockaddr_storage *ss, int size, Value *out) {
    Obj *r = obj_new(OBJ_OBJECT);
    char addr[128] = "";
    int port = 0;
    if (ss->ss_family == AF_INET) {
        struct sockaddr_in *a = (struct sockaddr_in *)ss;
        inet_ntop(AF_INET, &a->sin_addr, addr, sizeof(addr));
        port = ntohs(a->sin_port);
        obj_set(r, "family", v_str("IPv4"));
    } else if (ss->ss_family == AF_INET6) {
        struct sockaddr_in6 *a = (struct sockaddr_in6 *)ss;
        inet_ntop(AF_INET6, &a->sin6_addr, addr, sizeof(addr));
        port = ntohs(a->sin6_port);
        obj_set(r, "family", v_str("IPv6"));
    } else obj_set(r, "family", v_str("IPv4"));
    obj_set(r, "address", v_str(addr));
    obj_set(r, "port", v_num(port));
    obj_set(r, "size", v_num(size));
    *out = v_obj(r);
}
static Value dg_make_addr(VM *vm, const char *host, int port, int family, struct sockaddr_storage *out, socklen_t *outlen) {
    memset(out, 0, sizeof(*out));
    *outlen = 0;
    if (!host || !*host) host = family == AF_INET6 ? "::1" : "127.0.0.1";
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = family ? family : AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    char ps[32]; snprintf(ps, sizeof(ps), "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) {
        if (res) freeaddrinfo(res);
        return v_undef();
    }
    memcpy(out, res->ai_addr, res->ai_addrlen);
    *outlen = (socklen_t)res->ai_addrlen;
    int fam = res->ai_family;
    freeaddrinfo(res);
    return v_num(fam);
}
static void dg_flush_out(VM *vm, DgSock *d) {
    if (!d || d->fd < 0 || d->closed) return;
    int i = 0;
    while (i < d->out_n) {
        DgOut *o = &d->out[i];
        ssize_t n = sendto(d->fd, o->data, o->len, 0, (struct sockaddr *)&o->dst, o->dstlen);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n < 0 && errno == EINTR) continue;
        Value err = v_null();
        if (n < 0) err = dg_error(vm, errno, "send");
        Value bv = v_num(n < 0 ? 0 : (double)n);
        dg_schedule_cb(vm, o->cb, err, 1, &bv);
        free(o->data);
        memmove(&d->out[i], &d->out[i + 1], sizeof(DgOut) * (size_t)(d->out_n - i - 1));
        d->out_n--;
    }
}
static void moddg_pump(VM *vm) {
    for (int i = 0; i < dg_sock_count; i++) {
        DgSock *d = dg_socks[i];
        if (!d || d->closed || d->fd < 0) continue;
        Value self = v_obj(d->obj);
        dg_flush_out(vm, d);
        while (!d->closed && d->fd >= 0) {
            struct sockaddr_storage ss; socklen_t sl = sizeof(ss);
            char buf[65536];
            ssize_t n = recvfrom(d->fd, buf, sizeof(buf), 0, (struct sockaddr *)&ss, &sl);
            if (n < 0) {
                if (errno == EINTR) continue;
                if (errno != EAGAIN && errno != EWOULDBLOCK) { dg_emit_error(vm, self, errno, "recvmsg"); }
                break;
            }
            Value msg = dg_buf_value(vm, buf, (int)n);
            Value rinfo;
            dg_fill_rinfo(vm, &ss, (int)n, &rinfo);
            Value a[2] = { msg, rinfo };
            dg_emit(vm, self, "message", 2, a);
            if (vm_stopped(vm)) return;
        }
    }
}
static int moddg_has_open(void) {
    for (int i = 0; i < dg_sock_count; i++) {
        DgSock *d = dg_socks[i];
        if (!d || d->closed) continue;
        if (d->fd >= 0) return 1;
        if (d->bound) return 1;
    }
    return 0;
}
static int moddg_wait(VM *vm) {
    if (!moddg_has_open()) return 0;
    fd_set rfds; FD_ZERO(&rfds);
    int maxfd = -1;
    for (int i = 0; i < dg_sock_count; i++) {
        DgSock *d = dg_socks[i];
        if (!d || d->closed || d->fd < 0) continue;
        FD_SET(d->fd, &rfds);
        if (d->fd > maxfd) maxfd = d->fd;
    }
    if (maxfd >= 0) {
        struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 5000;
        select(maxfd + 1, &rfds, NULL, NULL, &tv);
    } else usleep(2000);
    moddg_pump(vm);
    return 1;
}
/* ---------- socket methods ---------- */
static Value dg_bind_impl(VM *vm, Value thisv, DgSock *d, int argc, Value *argv) {
    int port = 0; char host[256] = ""; Value cb = v_undef();
    int ai = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type != OBJ_ARRAY) {
        Value pv = get_property(vm, argv[0], "port");
        if (!vm_stopped(vm) && pv.t == V_NUM) port = (int)pv.u.n;
        Value av = get_property(vm, argv[0], "address");
        if (!vm_stopped(vm) && av.t == V_STR && av.u.s) snprintf(host, sizeof(host), "%s", av.u.s);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        ai = 1;
    } else if (argc > 0 && argv[0].t == V_NUM) {
        port = (int)argv[0].u.n; ai = 1;
        if (ai < argc && argv[ai].t == V_STR) { char *s = value_to_cstring(vm, argv[ai]); if (s) { snprintf(host, sizeof(host), "%s", s); free(s); ai++; } }
    }
    for (; ai < argc; ai++) if (value_is_callable_value(argv[ai])) cb = argv[ai];
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("listening"), cb };
        modn_events_method(vm, thisv, 2, a, 4001, "once");
    }
    if (d->closed) { Value err = dg_error(vm, EBADF, "bind"); Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job)); return thisv; }
    int r = dg_ensure_fd(vm, d);
    if (r < 0) { Value err = dg_error(vm, -r, "bind"); dg_schedule_cb(vm, cb, err, 0, NULL); return thisv; }
    struct sockaddr_storage ss; socklen_t sl;
    Value fam = dg_make_addr(vm, host[0] ? host : NULL, port, d->family, &ss, &sl);
    if (fam.t != V_NUM) {
        Value err = dg_error(vm, EADDRNOTAVAIL, "bind");
        Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job));
        return thisv;
    }
    if (d->family == AF_UNSPEC) d->family = (int)fam.u.n;
    if (bind(d->fd, (struct sockaddr *)&ss, sl) != 0) {
        int e = errno;
    Value err = dg_error(vm, e, "bind");
        Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job));
        return thisv;
    }
    d->bound = 1;
    Value self = thisv;
    dg_task(vm, 12410, self);
    return thisv;
}
static Value dg_send_impl(VM *vm, Value thisv, DgSock *d, int argc, Value *argv) {
    if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or Buffer"); return v_undef(); }
    Buf payload; buf_init(&payload);
    dg_value_bytes(vm, argv[0], &payload);
    if (vm_stopped(vm)) { free(payload.data); return v_undef(); }
    int offset = 0, length = (int)payload.len;
    int ai = 1;
    if (argc > 2 && argv[1].t == V_NUM && argv[2].t == V_NUM) {
        offset = (int)argv[1].u.n; length = (int)argv[2].u.n; ai = 3;
    }
    if (offset < 0) offset = 0;
    if (length < 0) length = 0;
    if ((size_t)(offset + length) > payload.len) { if ((size_t)offset > payload.len) offset = (int)payload.len; length = (int)payload.len - offset; }
    int port = 0; char host[256] = ""; Value cb = v_undef();
    if (ai < argc && argv[ai].t == V_NUM) { port = (int)argv[ai].u.n; ai++; }
    if (ai < argc && argv[ai].t == V_STR) { char *s = value_to_cstring(vm, argv[ai]); if (s) { snprintf(host, sizeof(host), "%s", s); free(s); } ai++; }
    for (; ai < argc; ai++) if (value_is_callable_value(argv[ai])) cb = argv[ai];
    struct sockaddr_storage dst; socklen_t dstlen = 0;
    if (port <= 0 && d->connected) { memcpy(&dst, &d->peer, sizeof(dst)); dstlen = d->peerlen; }
    else {
        if (port <= 0) {
            free(payload.data);
            Value err = dg_error(vm, EINVAL, "send");
            dg_schedule_cb(vm, cb, err, 0, NULL);
            return v_bool(0);
        }
        Value fam = dg_make_addr(vm, host[0] ? host : NULL, port, d->family, &dst, &dstlen);
        if (fam.t != V_NUM) {
            free(payload.data);
            Value err = dg_error(vm, EHOSTUNREACH, "send");
            dg_schedule_cb(vm, cb, err, 0, NULL);
            return v_bool(0);
        }
    }
    int r = dg_autobind(vm, d);
    if (r < 0) {
        free(payload.data);
        Value err = dg_error(vm, -r, "send");
        dg_schedule_cb(vm, cb, err, 0, NULL);
        return v_bool(0);
    }
    char *slice = (char *)xmalloc((size_t)(length > 0 ? length : 1));
    if (length > 0) memcpy(slice, payload.data + offset, (size_t)length);
    free(payload.data);
    ssize_t n = sendto(d->fd, slice, (size_t)length, 0, (struct sockaddr *)&dst, dstlen);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        if (d->out_n == d->out_cap) { d->out_cap = d->out_cap ? d->out_cap * 2 : 8; d->out = xrealloc(d->out, sizeof(DgOut) * (size_t)d->out_cap); }
        DgOut *o = &d->out[d->out_n++];
        memset(o, 0, sizeof(*o));
        o->dst = dst; o->dstlen = dstlen; o->data = slice; o->len = (size_t)length; o->cb = cb;
        return v_bool(1);
    }
    if (n < 0) {
        int e = errno;
        free(slice);
        Value err = dg_error(vm, e, "send");
        dg_schedule_cb(vm, cb, err, 0, NULL);
        return v_bool(0);
    }
    free(slice);
    Value bv = v_num((double)n);
    dg_schedule_cb(vm, cb, v_null(), 1, &bv);
    return v_bool(1);
}
static Value dg_close_impl(VM *vm, Value thisv, DgSock *d, int argc, Value *argv) {
    Value cb = v_undef();
    for (int i = 0; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("close"), cb };
        modn_events_method(vm, thisv, 2, a, 4001, "once");
    }
    if (d->closed) return thisv;
    d->closed = 1;
    if (d->fd >= 0) { close(d->fd); d->fd = -1; }
    d->bound = 0; d->connected = 0;
    for (int i = 0; i < d->out_n; i++) {
        Value err = dg_error(vm, EBADF, "send");
        dg_schedule_cb(vm, d->out[i].cb, err, 0, NULL);
        free(d->out[i].data);
    }
    d->out_n = 0;
    dg_task(vm, 12411, thisv);
    return thisv;
}
static Value dg_connect_impl(VM *vm, Value thisv, DgSock *d, int argc, Value *argv) {
    int port = 0; char host[256] = "127.0.0.1"; Value cb = v_undef();
    int ai = 0;
    if (argc > 0 && argv[0].t == V_NUM) { port = (int)argv[0].u.n; ai = 1; }
    if (ai < argc && argv[ai].t == V_STR) { char *s = value_to_cstring(vm, argv[ai]); if (s) { snprintf(host, sizeof(host), "%s", s); free(s); } ai++; }
    for (; ai < argc; ai++) if (value_is_callable_value(argv[ai])) cb = argv[ai];
    if (value_is_callable_value(cb)) { Value a[2] = { v_str("connect"), cb }; modn_events_method(vm, thisv, 2, a, 4001, "once"); }
    int r = dg_autobind(vm, d);
    if (r < 0) { Value err = dg_error(vm, -r, "connect"); dg_schedule_cb(vm, cb, err, 0, NULL); return thisv; }
    struct sockaddr_storage ss; socklen_t sl;
    Value fam = dg_make_addr(vm, host, port, d->family, &ss, &sl);
    if (fam.t != V_NUM) { Value err = dg_error(vm, EHOSTUNREACH, "connect"); dg_schedule_cb(vm, cb, err, 0, NULL); return thisv; }
    if (connect(d->fd, (struct sockaddr *)&ss, sl) != 0) {
        Value err = dg_error(vm, errno, "connect");
        dg_schedule_cb(vm, cb, err, 0, NULL);
        return thisv;
    }
    d->peer = ss; d->peerlen = sl; d->connected = 1;
    Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv);
    dg_task(vm, 12420, v_obj(job));
    return thisv;
}
static Value dg_address_impl(VM *vm, DgSock *d) {
    if (d->closed) {
        modn_throw_code(vm, "Error", "ERR_SOCKET_DGRAM_NOT_RUNNING", "Not running");
        return v_undef();
    }
    if (!d->bound || d->fd < 0) {
        modn_throw_code(vm, "Error", "EBADF", "getsockname EBADF");
        return v_undef();
    }
    struct sockaddr_storage ss; socklen_t sl = sizeof(ss);
    if (getsockname(d->fd, (struct sockaddr *)&ss, &sl) != 0) return v_null();
    Obj *a = obj_new(OBJ_OBJECT);
    char addr[128] = "";
    int port = 0;
    if (ss.ss_family == AF_INET) {
        struct sockaddr_in *s4 = (struct sockaddr_in *)&ss;
        inet_ntop(AF_INET, &s4->sin_addr, addr, sizeof(addr));
        port = ntohs(s4->sin_port);
        obj_set(a, "family", v_str("IPv4"));
    } else {
        struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)&ss;
        inet_ntop(AF_INET6, &s6->sin6_addr, addr, sizeof(addr));
        port = ntohs(s6->sin6_port);
        obj_set(a, "family", v_str("IPv6"));
    }
    obj_set(a, "address", v_str(addr));
    obj_set(a, "port", v_num(port));
    return v_obj(a);
}
static Value dg_methods(VM *vm, Value thisv, int argc, Value *argv, const char *nm) {
    DgSock *d = dg_find(vm, thisv);
    if (!d) { vm_throw_type(vm, "The \"this\" value must be a dgram.Socket"); return v_undef(); }
    if (!strcmp(nm, "bind")) return dg_bind_impl(vm, thisv, d, argc, argv);
    if (!strcmp(nm, "send")) return dg_send_impl(vm, thisv, d, argc, argv);
    if (!strcmp(nm, "close")) return dg_close_impl(vm, thisv, d, argc, argv);
    if (!strcmp(nm, "address")) return dg_address_impl(vm, d);
    if (!strcmp(nm, "connect")) return dg_connect_impl(vm, thisv, d, argc, argv);
    if (!strcmp(nm, "disconnect")) {
        d->connected = 0;
        if (d->fd >= 0) {
            struct sockaddr sa; memset(&sa, 0, sizeof(sa)); sa.sa_family = AF_UNSPEC; connect(d->fd, &sa, sizeof(sa));
        }
        Value a[0]; dg_emit(vm, thisv, "disconnect", 0, a);
        return thisv;
    }
    if (!strcmp(nm, "ref")) { d->ref = 1; return thisv; }
    if (!strcmp(nm, "unref")) { d->ref = 0; return thisv; }
    if (!strcmp(nm, "setBroadcast")) {
        int on = argc > 0 ? (value_to_bool(argv[0]) ? 1 : 0) : 0;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return thisv; }
        dg_ensure_fd(vm, d); if (d->fd >= 0) setsockopt(d->fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
        return thisv;
    }
    if (!strcmp(nm, "setTTL")) {
        int ttl = argc > 0 ? (int)value_to_number(argv[0]) : 1;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return thisv; }
        dg_ensure_fd(vm, d); if (d->fd >= 0) setsockopt(d->fd, IPPROTO_IP, IP_TTL, &ttl, sizeof(ttl));
        return thisv;
    }
    if (!strcmp(nm, "setMulticastTTL")) {
        int ttl = argc > 0 ? (int)value_to_number(argv[0]) : 1;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return thisv; }
        dg_ensure_fd(vm, d); if (d->fd >= 0) setsockopt(d->fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
        return thisv;
    }
    if (!strcmp(nm, "setMulticastLoopback")) {
        int on = argc > 0 ? (value_to_bool(argv[0]) ? 1 : 0) : 1;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return thisv; }
        dg_ensure_fd(vm, d); if (d->fd >= 0) setsockopt(d->fd, IPPROTO_IP, IP_MULTICAST_LOOP, &on, sizeof(on));
        return thisv;
    }
    if (!strcmp(nm, "addMembership") || !strcmp(nm, "dropMembership")) {
        if (argc < 1) { vm_throw_type(vm, "The \"multicastAddress\" argument must be of type string"); return v_undef(); }
        char *ms = modn_arg(vm, argc, argv, 0);
        int r = dg_ensure_fd(vm, d);
        if (r < 0) { free(ms); Value err = dg_error(vm, -r, nm); Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job)); return thisv; }
        struct ip_mreq mreq; memset(&mreq, 0, sizeof(mreq));
        if (inet_pton(AF_INET, ms, &mreq.imr_multiaddr) != 1) {
            free(ms);
            Value err = dg_error(vm, EINVAL, nm);
            Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job));
            return thisv;
        }
        if (argc > 1 && argv[1].t == V_STR) {
            char *is = modn_arg(vm, argc, argv, 1);
            inet_pton(AF_INET, is, &mreq.imr_interface);
            free(is);
        } else mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        free(ms);
        int opt = !strcmp(nm, "addMembership") ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP;
        if (setsockopt(d->fd, IPPROTO_IP, opt, &mreq, sizeof(mreq)) != 0) {
            Value err = dg_error(vm, errno, nm);
            Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job));
        }
        return thisv;
    }
    if (!strcmp(nm, "setRecvBufferSize") || !strcmp(nm, "setSendBufferSize")) {
        int sz = argc > 0 ? (int)value_to_number(argv[0]) : 0;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return thisv; }
        int r = dg_ensure_fd(vm, d);
        if (r < 0) { Value err = dg_error(vm, -r, nm); Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job)); return thisv; }
        int opt = !strcmp(nm, "setRecvBufferSize") ? SO_RCVBUF : SO_SNDBUF;
        if (setsockopt(d->fd, SOL_SOCKET, opt, &sz, sizeof(sz)) != 0) {
            Value err = dg_error(vm, errno, nm);
            Obj *job = obj_new(OBJ_OBJECT); obj_set(job, "self", thisv); obj_set(job, "err", err); dg_task(vm, 12412, v_obj(job));
        } else {
            if (opt == SO_RCVBUF) d->recv_buf = sz; else d->send_buf = sz;
        }
        return thisv;
    }
    if (!strcmp(nm, "getRecvBufferSize") || !strcmp(nm, "getSendBufferSize")) {
        int opt = !strcmp(nm, "getRecvBufferSize") ? SO_RCVBUF : SO_SNDBUF;
        int sz = opt == SO_RCVBUF ? d->recv_buf : d->send_buf;
        if (d->fd >= 0) { socklen_t l = sizeof(sz); getsockopt(d->fd, SOL_SOCKET, opt, &sz, &l); }
        return v_num(sz);
    }
    return thisv;
}
static Value moddg_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    Value data = (fn && mode >= 12410) ? modx_fn_data(vm, fn) : v_undef();
    if (mode >= 12490 && mode < 12491) {
        if (data.t == V_OBJ && data.u.o) {
            Value cb = get_property(vm, data, "cb");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value av = get_property(vm, data, "args");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value args[8]; int n = 0;
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) {
                Obj *arr = av.u.o;
                for (int i = 0; i < arr->len && n < 8; i++) args[n++] = arr->items[i];
            }
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), n, args);
        }
        return v_undef();
    }
    if (mode >= 12410 && mode < 12411) {
        if (data.t == V_OBJ && data.u.o) dg_emit(vm, data, "listening", 0, NULL);
        return v_undef();
    }
    if (mode >= 12411 && mode < 12412) {
        if (data.t == V_OBJ && data.u.o) { Value z = v_bool(0); dg_emit(vm, data, "close", 1, &z); }
        return v_undef();
    }
    if (mode >= 12412 && mode < 12413) {
        if (data.t == V_OBJ && data.u.o) {
            Value self = get_property(vm, data, "self");
            Value err = get_property(vm, data, "err");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            if (self.t == V_OBJ && self.u.o) {
                Value a[1] = { err };
                dg_emit(vm, self, "error", 1, a);
            }
        }
        return v_undef();
    }
    if (mode >= 12420 && mode < 12421) {
        if (data.t == V_OBJ && data.u.o) {
            Value self = get_property(vm, data, "self");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            if (self.t == V_OBJ && self.u.o) dg_emit(vm, self, "connect", 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 12402 && mode < 12403) return dg_methods(vm, thisv, argc, argv, name ? name : "");
    if (mode >= 12401 && mode < 12402) {
        DgSock *d = NULL;
        if (thisv.t == V_OBJ && thisv.u.o && get_property(vm, thisv, "\001dg_id").t == V_NUM) {
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else return thisv;
        }
        Obj *o = obj_new(OBJ_OBJECT);
        o->proto = moddg_proto(vm);
        int fam = AF_INET;
        if (argc > 0 && (argv[0].t == V_STR)) {
            char *s = value_to_cstring(vm, argv[0]);
            if (s && !strcasecmp(s, "udp6")) fam = AF_INET6;
            free(s);
        }
        d = dg_new(vm, o, fam);
        if (!d) { vm_throw_named(vm, "Error", "too many dgram sockets"); return v_undef(); }
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value a[2] = { v_str("message"), argv[1] };
            modn_events_method(vm, v_obj(o), 2, a, 4001, "on");
        }
        return v_obj(o);
    }
    if (mode >= 12400 && mode < 12401) {
        Obj *o = obj_new(OBJ_OBJECT);
        o->proto = moddg_proto(vm);
        int fam = AF_INET;
        int reuse = 0, v6only = 0, rbuf = 0, sbuf = 0;
        Value cb = v_undef();
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type != OBJ_ARRAY) {
            Value tv = get_property(vm, argv[0], "type");
            if (!vm_stopped(vm) && tv.t == V_STR) {
                char *s = value_to_cstring(vm, tv);
                if (s && !strcasecmp(s, "udp6")) fam = AF_INET6;
                free(s);
            }
            Value rv = get_property(vm, argv[0], "reuseAddr");
            if (!vm_stopped(vm) && rv.t == V_BOOL) reuse = rv.u.b ? 1 : 0;
            Value vv = get_property(vm, argv[0], "ipv6Only");
            if (!vm_stopped(vm) && vv.t == V_BOOL) v6only = vv.u.b ? 1 : 0;
            Value rb = get_property(vm, argv[0], "recvBufferSize");
            if (!vm_stopped(vm) && rb.t == V_NUM) rbuf = (int)rb.u.n;
            Value sb = get_property(vm, argv[0], "sendBufferSize");
            if (!vm_stopped(vm) && sb.t == V_NUM) sbuf = (int)sb.u.n;
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            if (argc > 1 && value_is_callable_value(argv[1])) cb = argv[1];
        } else {
            if (argc > 0 && argv[0].t == V_STR) {
                char *s = value_to_cstring(vm, argv[0]);
                if (s && !strcasecmp(s, "udp6")) fam = AF_INET6;
                free(s);
            }
            if (argc > 1 && value_is_callable_value(argv[1])) cb = argv[1];
        }
        DgSock *d = dg_new(vm, o, fam);
        if (!d) { vm_throw_named(vm, "Error", "too many dgram sockets"); return v_undef(); }
        d->reuse_addr = reuse; d->ipv6_only = v6only; d->recv_buf = rbuf; d->send_buf = sbuf;
        if (value_is_callable_value(cb)) {
            Value a[2] = { v_str("message"), cb };
            modn_events_method(vm, v_obj(o), 2, a, 4001, "on");
        }
        return v_obj(o);
    }
    if (mode >= 12403 && mode < 12404) {
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            DgSock *d = dg_find(vm, argv[0]);
            if (d) {
                if (!strcmp(name, "bind")) return dg_bind_impl(vm, argv[0], d, argc - 1, argv + 1);
            }
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *moddg_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *eep = vm->object_proto;
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (!vm_stopped(vm) && ee.t == V_OBJ && ee.u.o) {
            Value p = get_property(vm, ee, "prototype");
            if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) eep = p.u.o;
        }
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    proto = obj_new(OBJ_OBJECT); proto->proto = eep;
    const char *meths[] = {"bind","send","close","address","connect","disconnect","ref","unref","setBroadcast","setTTL",
        "setMulticastTTL","setMulticastLoopback","addMembership","dropMembership","setRecvBufferSize","setSendBufferSize",
        "getRecvBufferSize","getSendBufferSize",NULL};
    for (int i = 0; meths[i]; i++) modn_def(proto, meths[i], 12402);
    Value fn = modx_fn(vm, "Socket", 12401, v_undef());
    if (fn.t == V_OBJ && fn.u.o) {
        obj_set(proto, "constructor", fn);
        obj_set(fn.u.o, "prototype", v_obj(proto));
        env_define(vm->global, "\001dg_Socket", fn);
    }
    return proto;
}
static Obj *moddg_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "createSocket", 12400);
    Obj *p = moddg_proto(vm);
    Value ctor = get_property(vm, v_obj(p), "constructor");
    if (!vm_stopped(vm) && ctor.t == V_OBJ) obj_set(m, "Socket", ctor);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return m;
}
