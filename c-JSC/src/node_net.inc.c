/* c-JSC Node net builtin: TCP/unix sockets and servers on POSIX fds.
 * Integrated with the engine task queue / event pump. Pure C99/libc. */
#include <sys/un.h>

typedef struct NetSock {
    Obj *obj;
    int fd;
    int is_server;
    int listening;
    int accepted;
    int connected;
    int destroyed;
    int read_ended;
    int write_ended;
    int did_shutdown;
    int paused;
    int closing;
    int close_emitted;
    int end_emitted;
    Buf wbuf;
    Buf dbuf;
    int enc;
    long long bytes_read;
    long long bytes_written;
    char remote_addr[128];
    int remote_port;
    char local_addr[128];
    int local_port;
    char path[256];
    int pending_connect;
} NetSock;

#define NET_MAX 256
static NetSock *net_socks[NET_MAX];
static int net_sock_count = 0;
static int net_task_seq = 0;

static void modhttp_gc_mark(void);
static void modnet_gc_mark(void) {
    mnetx_gc_mark();
    for (int i = 0; i < net_sock_count; i++) if (net_socks[i] && net_socks[i]->obj) gc_mark_obj(net_socks[i]->obj);
    modhttp_gc_mark();
}
static Obj *modnet_socket_proto(VM *vm);
static Obj *modnet_server_proto(VM *vm);
static Value modnet_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mcl_worker_on_listen(VM *vm, const char *addr, int port, const char *path);

static NetSock *net_find(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value iv = get_property(vm, thisv, "\001net_id");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (iv.t != V_NUM) return NULL;
    int idx = (int)iv.u.n;
    if (idx < 0 || idx >= net_sock_count) return NULL;
    return net_socks[idx];
}
static NetSock *net_new(VM *vm, Obj *obj) {
    if (net_sock_count >= NET_MAX) return NULL;
    NetSock *ns = xmalloc(sizeof(NetSock));
    memset(ns, 0, sizeof(*ns));
    ns->fd = -1; ns->obj = obj;
    buf_init(&ns->wbuf); buf_init(&ns->dbuf);
    int idx = net_sock_count++;
    net_socks[idx] = ns;
    obj_set(obj, "\001net_id", v_num(idx));
    return ns;
}
static Value net_buf_value(VM *vm, const char *p, int n) {
    Value out = modb_alloc_raw(vm, n);
    Obj *o = out.t == V_OBJ ? out.u.o : NULL;
    if (o) for (int i = 0; i < n; i++) modb_byte_set(o, i, (unsigned char)p[i]);
    return out;
}
static void net_value_bytes(VM *vm, Value v, Buf *b) {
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
static void net_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) {
    Value a[8];
    if (argc > 6) argc = 6;
    a[0] = v_str(ev);
    for (int i = 0; i < argc; i++) a[i + 1] = argv[i];
    modn_events_method(vm, self, argc + 1, a, 4001, "emit");
}
static void net_emit_error(VM *vm, Value self, int err, const char *sc) {
    const char *code = strerror(err);
    int e = err;
    const char *cs = "EIO";
    if (e == EADDRINUSE) cs = "EADDRINUSE";
    else if (e == EADDRNOTAVAIL) cs = "EADDRNOTAVAIL";
    else if (e == ECONNREFUSED) cs = "ECONNREFUSED";
    else if (e == ECONNRESET) cs = "ECONNRESET";
    else if (e == ETIMEDOUT) cs = "ETIMEDOUT";
    else if (e == EACCES) cs = "EACCES";
    else if (e == ENOENT) cs = "ENOENT";
    else if (e == ENETUNREACH) cs = "ENETUNREACH";
    else if (e == EHOSTUNREACH) cs = "EHOSTUNREACH";
    else if (e == EPIPE) cs = "EPIPE";
    (void)code;
    char msg[256];
    snprintf(msg, sizeof(msg), "%s %s", sc ? sc : "net", cs);
    Value ev = modx_make_error(vm, "Error", msg, cs);
    if (ev.t == V_OBJ && ev.u.o) {
        obj_set(ev.u.o, "errno", v_num(-err));
        obj_set(ev.u.o, "syscall", v_str(sc ? sc : "net"));
    }
    Value a[1] = { ev };
    net_emit(vm, self, "error", 1, a);
}
static void net_sock_destroy_now(VM *vm, NetSock *ns) {
    if (ns->destroyed) return;
    ns->destroyed = 1;
    if (ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
    ns->listening = 0;
    if (ns->obj && !ns->close_emitted) {
        ns->close_emitted = 1;
        Value self = v_obj(ns->obj);
        Value z = v_bool(0);
        net_emit(vm, self, "close", 1, &z);
    }
}
static void net_sock_finish(VM *vm, NetSock *ns) {
    if (!ns || ns->destroyed) return;
    if (ns->is_server) return;
    if (!ns->end_emitted) {
        ns->end_emitted = 1;
        Value self = v_obj(ns->obj);
        net_emit(vm, self, "end", 0, NULL);
    }
    if (!ns->destroyed) net_sock_destroy_now(vm, ns);
}
static void net_set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}
static void net_sock_local_remote(NetSock *ns) {
    struct sockaddr_storage ss; socklen_t sl = sizeof(ss);
    if (ns->fd >= 0 && getsockname(ns->fd, (struct sockaddr *)&ss, &sl) == 0) {
        if (ss.ss_family == AF_INET) {
            struct sockaddr_in *a = (struct sockaddr_in *)&ss;
            inet_ntop(AF_INET, &a->sin_addr, ns->local_addr, sizeof(ns->local_addr));
            ns->local_port = ntohs(a->sin_port);
        } else if (ss.ss_family == AF_INET6) {
            struct sockaddr_in6 *a = (struct sockaddr_in6 *)&ss;
            inet_ntop(AF_INET6, &a->sin6_addr, ns->local_addr, sizeof(ns->local_addr));
            ns->local_port = ntohs(a->sin6_port);
        }
    }
    sl = sizeof(ss);
    if (ns->fd >= 0 && getpeername(ns->fd, (struct sockaddr *)&ss, &sl) == 0) {
        if (ss.ss_family == AF_INET) {
            struct sockaddr_in *a = (struct sockaddr_in *)&ss;
            inet_ntop(AF_INET, &a->sin_addr, ns->remote_addr, sizeof(ns->remote_addr));
            ns->remote_port = ntohs(a->sin_port);
        } else if (ss.ss_family == AF_INET6) {
            struct sockaddr_in6 *a = (struct sockaddr_in6 *)&ss;
            inet_ntop(AF_INET6, &a->sin6_addr, ns->remote_addr, sizeof(ns->remote_addr));
            ns->remote_port = ntohs(a->sin6_port);
        }
    }
}
static Value net_make_socket_obj(VM *vm, NetSock **outns) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = modnet_socket_proto(vm);
    NetSock *ns = net_new(vm, o);
    if (outns) *outns = ns;
    if (!ns) { vm_throw_named(vm, "Error", "too many sockets"); return v_undef(); }
    obj_set(o, "remoteAddress", v_undef()); obj_set(o, "remotePort", v_undef());
    obj_set(o, "localAddress", v_undef()); obj_set(o, "localPort", v_undef());
    obj_set(o, "bytesRead", v_num(0)); obj_set(o, "bytesWritten", v_num(0));
    obj_set(o, "destroyed", v_bool(0)); obj_set(o, "connecting", v_bool(0));
    obj_set(o, "pending", v_bool(0)); obj_set(o, "readyState", v_str("closed"));
    obj_set(o, "allowHalfOpen", v_bool(0));
    return v_obj(o);
}
static void net_emit_task(VM *vm, const char *name, double mode, Value data) {
    Value fn = modx_fn(vm, name, mode, data);
    task_push_fn(vm, fn, 0, NULL);
}
static void modnet_cluster_close_servers(VM *vm) {
    if (!vm) return;
    for (int i = 0; i < net_sock_count; i++) {
        NetSock *ns = net_socks[i];
        if (!ns || ns->destroyed || !ns->is_server || !ns->listening) continue;
        if (ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
        ns->listening = 0;
        if (ns->obj) {
            obj_set(ns->obj, "listening", v_bool(0));
            net_emit_task(vm, "netServerClose", 12123, v_obj(ns->obj));
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
        }
    }
}
static void net_sock_do_connect(VM *vm, NetSock *ns, const char *host, int port, const char *path, int *err_out) {
    *err_out = 0;
    if (ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
    if (path && *path) {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) { *err_out = errno; return; }
        struct sockaddr_un sun; memset(&sun, 0, sizeof(sun)); sun.sun_family = AF_UNIX;
        snprintf(sun.sun_path, sizeof(sun.sun_path), "%s", path);
        if (connect(fd, (struct sockaddr *)&sun, sizeof(sun)) != 0) { *err_out = errno; close(fd); return; }
        ns->fd = fd; snprintf(ns->path, sizeof(ns->path), "%s", path);
        net_set_nonblock(fd);
    } else {
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        char ps[32]; snprintf(ps, sizeof(ps), "%d", port);
        const char *h = host && *host ? host : "localhost";
        int gr = getaddrinfo(h, ps, &hints, &res);
        if (gr != 0 || !res) { *err_out = ECONNREFUSED; return; }
        int fd = -1, last = ECONNREFUSED;
        for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
            fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (fd < 0) { last = errno; continue; }
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
            last = errno; close(fd); fd = -1;
        }
        freeaddrinfo(res);
        if (fd < 0) { *err_out = last; return; }
        ns->fd = fd;
        net_set_nonblock(fd);
    }
    ns->connected = 1; ns->pending_connect = 0;
    net_sock_local_remote(ns);
    Value self = v_obj(ns->obj);
    if (ns->local_addr[0]) obj_set(ns->obj, "localAddress", v_str(ns->local_addr));
    if (ns->local_port) obj_set(ns->obj, "localPort", v_num(ns->local_port));
    if (ns->remote_addr[0]) obj_set(ns->obj, "remoteAddress", v_str(ns->remote_addr));
    if (ns->remote_port) obj_set(ns->obj, "remotePort", v_num(ns->remote_port));
    obj_set(ns->obj, "connecting", v_bool(0));
    obj_set(ns->obj, "pending", v_bool(0));
    obj_set(ns->obj, "readyState", v_str("open"));
    net_emit_task(vm, "netConnectEvent", 12120, self);
}
static int net_flush_write(VM *vm, NetSock *ns) {
    if (ns->fd < 0 || ns->destroyed) { ns->wbuf.len = 0; return -1; }
    while (ns->wbuf.len > 0) {
        ssize_t n = write(ns->fd, ns->wbuf.data, ns->wbuf.len);
        if (n > 0) {
            ns->bytes_written += n;
            if (ns->obj) obj_set(ns->obj, "bytesWritten", v_num((double)ns->bytes_written));
            if ((size_t)n < ns->wbuf.len) memmove(ns->wbuf.data, ns->wbuf.data + n, ns->wbuf.len - (size_t)n);
            ns->wbuf.len -= (size_t)n;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        else if (n < 0 && errno == EINTR) continue;
        else { int e = errno; if (ns->wbuf.len) ns->wbuf.len = 0; return -e; }
    }
    return 0;
}
static void net_run_cbs(VM *vm, Value self, const char *key, Value arg, int has_arg) {
    if (self.t != V_OBJ || !self.u.o) return;
    Value av = get_property(vm, self, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (av.t != V_OBJ || !av.u.o || av.u.o->type != OBJ_ARRAY) return;
    Obj *arr = av.u.o;
    for (int i = 0; i < arr->len; i++) {
        Value fn = arr->items[i];
        if (value_is_callable_value(fn)) {
            if (has_arg) call_value(vm, fn, v_undef(), 1, &arg);
            else call_value(vm, fn, v_undef(), 0, NULL);
            if (vm_stopped(vm)) break;
        }
    }
    arr->len = 0;
}
static void net_emit_chunk(VM *vm, NetSock *ns, const char *data, int len) {
    Value self = v_obj(ns->obj);
    Value chunk;
    if (ns->enc) {
        Buf out; buf_init(&out);
        modb_dec_bytes((const unsigned char *)data, len, ns->enc, &out);
        char *s = buf_take(&out);
        chunk = v_str(s ? s : "");
        free(s);
    } else chunk = net_buf_value(vm, data, len);
    net_emit(vm, self, "data", 1, &chunk);
}
static void modnet_pump(VM *vm) {
    for (int i = 0; i < net_sock_count; i++) {
        NetSock *ns = net_socks[i];
        if (!ns || ns->destroyed || ns->fd < 0) continue;
        Value self = v_obj(ns->obj);
        if (ns->is_server) {
            if (!ns->listening) continue;
            for (;;) {
                struct sockaddr_storage ss; socklen_t sl = sizeof(ss);
                int cfd = accept(ns->fd, (struct sockaddr *)&ss, &sl);
                if (cfd < 0) { if (errno == EINTR) continue; break; }
                NetSock *cs = NULL;
                Value cv = net_make_socket_obj(vm, &cs);
                if (!cs) { close(cfd); continue; }
                cs->fd = cfd; cs->accepted = 1; cs->connected = 1;
                net_set_nonblock(cfd);
                net_sock_local_remote(cs);
                if (cs->local_addr[0]) obj_set(cs->obj, "localAddress", v_str(cs->local_addr));
                if (cs->local_port) obj_set(cs->obj, "localPort", v_num(cs->local_port));
                if (cs->remote_addr[0]) obj_set(cs->obj, "remoteAddress", v_str(cs->remote_addr));
                if (cs->remote_port) obj_set(cs->obj, "remotePort", v_num(cs->remote_port));
                obj_set(cs->obj, "readyState", v_str("open"));
                obj_set(cs->obj, "server", self);
                obj_set(cs->obj, "pending", v_bool(0));
                net_emit(vm, self, "connection", 1, &cv);
                if (vm_stopped(vm)) break;
            }
            continue;
        }
        if (!ns->connected) continue;
        /* flush queued output */
        int fr = net_flush_write(vm, ns);
        if (fr < 0 && !ns->destroyed) {
            net_emit_error(vm, self, -fr, "write");
            if (!vm_stopped(vm)) net_sock_destroy_now(vm, ns);
            continue;
        }
        if ((ns->write_ended || ns->closing) && ns->wbuf.len == 0 && !ns->did_shutdown) {
            shutdown(ns->fd, SHUT_WR);
            ns->did_shutdown = 1;
            if (ns->write_ended) {
                net_emit(vm, self, "finish", 0, NULL);
                net_run_cbs(vm, self, "\001endcbs", v_undef(), 0);
            }
            if (vm_stopped(vm)) break;
        }
        if (ns->closing && ns->wbuf.len == 0) {
            net_sock_destroy_now(vm, ns);
            continue;
        }
        /* read */
        char tmp[16384];
        for (;;) {
            ssize_t n = recv(ns->fd, tmp, sizeof(tmp), 0);
            if (n > 0) {
                ns->bytes_read += n;
                obj_set(ns->obj, "bytesRead", v_num((double)ns->bytes_read));
                if (ns->paused) buf_append_n(&ns->dbuf, tmp, (size_t)n);
                else net_emit_chunk(vm, ns, tmp, (int)n);
                if (vm_stopped(vm)) break;
            } else if (n == 0) {
                ns->read_ended = 1;
                if (!ns->paused && ns->dbuf.len > 0) { net_emit_chunk(vm, ns, ns->dbuf.data, (int)ns->dbuf.len); ns->dbuf.len = 0; if (vm_stopped(vm)) break; }
                if (!ns->end_emitted) {
                    ns->end_emitted = 1;
                    net_emit(vm, self, "end", 0, NULL);
                    if (vm_stopped(vm)) break;
                }
                if (!ns->write_ended && !ns->destroyed) {
                    ns->write_ended = 1;
                    if (ns->wbuf.len == 0 && !ns->did_shutdown) { shutdown(ns->fd, SHUT_WR); ns->did_shutdown = 1; }
                }
                net_sock_destroy_now(vm, ns);
                break;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            else if (errno == EINTR) continue;
            else {
                int e = errno;
                if (ns->destroyed) break;
                net_emit_error(vm, self, e, "read");
                if (!vm_stopped(vm)) net_sock_destroy_now(vm, ns);
                break;
            }
        }
        if (vm_stopped(vm)) break;
    }
}
static int modnet_has_open(void) {
    for (int i = 0; i < net_sock_count; i++) {
        NetSock *ns = net_socks[i];
        if (!ns || ns->destroyed) continue;
        if (ns->is_server) { if (ns->listening) return 1; }
        else if (ns->fd >= 0) return 1;
        else if (ns->pending_connect) return 1;
    }
    return 0;
}
static int modnet_wait(VM *vm) {
    if (!modnet_has_open()) return 0;
    fd_set rfds, wfds; FD_ZERO(&rfds); FD_ZERO(&wfds);
    int maxfd = -1;
    for (int i = 0; i < net_sock_count; i++) {
        NetSock *ns = net_socks[i];
        if (!ns || ns->destroyed || ns->fd < 0) continue;
        if (ns->is_server && !ns->listening) continue;
        if (!ns->is_server && !ns->connected) continue;
        FD_SET(ns->fd, &rfds); if (ns->fd > maxfd) maxfd = ns->fd;
        if (ns->wbuf.len > 0) { FD_SET(ns->fd, &wfds); }
    }
    if (maxfd >= 0) {
        struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 5000;
        select(maxfd + 1, &rfds, &wfds, NULL, &tv);
    } else usleep(2000);
    modnet_pump(vm);
    return 1;
}
/* ---------- socket/server helper methods ---------- */
static void net_proto_add(VM *vm, Obj *proto) {
    const char *meths[] = {"write","end","destroy","pause","resume","setEncoding","setTimeout","setNoDelay","setKeepAlive",
        "ref","unref","address","connect","listen","close","getConnections",NULL};
    for (int i = 0; meths[i]; i++) modn_def(proto, meths[i], 12101);
}
static Obj *modnet_socket_proto(VM *vm) {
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
    net_proto_add(vm, proto);
    Value fn = modx_fn(vm, "Socket", 12102, v_undef());
    if (fn.t == V_OBJ && fn.u.o) {
        obj_set(proto, "constructor", fn);
        obj_set(fn.u.o, "prototype", v_obj(proto));
        env_define(vm->global, "\001net_Socket", fn);
    }
    return proto;
}
static Obj *modnet_server_proto(VM *vm) {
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
    net_proto_add(vm, proto);
    Value fn = modx_fn(vm, "Server", 12103, v_undef());
    if (fn.t == V_OBJ && fn.u.o) {
        obj_set(proto, "constructor", fn);
        obj_set(fn.u.o, "prototype", v_obj(proto));
        env_define(vm->global, "\001net_Server", fn);
    }
    return proto;
}
static Value net_make_server_obj(VM *vm, Value listener) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = modnet_server_proto(vm);
    NetSock *ns = net_new(vm, o);
    if (!ns) { vm_throw_named(vm, "Error", "too many sockets"); return v_undef(); }
    ns->is_server = 1;
    ns->obj = o;
    obj_set(o, "listening", v_bool(0));
    obj_set(o, "maxConnections", v_num(2147483647));
    obj_set(o, "connections", v_num(0));
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("connection"), listener };
        modn_events_method(vm, v_obj(o), 2, a, 4001, "on");
    }
    return v_obj(o);
}
static Value net_listen_impl(VM *vm, Value thisv, int argc, Value *argv) {
    NetSock *ns = net_find(vm, thisv);
    if (!ns || !ns->is_server) { vm_throw_type(vm, "The \"this\" value must be a Server"); return v_undef(); }
    if (ns->listening) { net_emit_error(vm, thisv, EADDRINUSE, "listen"); return thisv; }
    int port = 0; char host[256] = ""; int backlog = 511; char path[256] = "";
    int ai = 0; Value cb = v_undef();
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type != OBJ_ARRAY) {
        Value pv = get_property(vm, argv[0], "port");
        if (!vm_stopped(vm) && pv.t == V_NUM) port = (int)pv.u.n;
        else if (!vm_stopped(vm) && pv.t == V_STR && pv.u.s) snprintf(path, sizeof(path), "%s", pv.u.s);
        Value hv = get_property(vm, argv[0], "host");
        if (!vm_stopped(vm) && hv.t == V_STR && hv.u.s) snprintf(host, sizeof(host), "%s", hv.u.s);
        Value bv = get_property(vm, argv[0], "backlog");
        if (!vm_stopped(vm) && bv.t == V_NUM) backlog = (int)bv.u.n;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        ai = 1;
    } else if (argc > 0 && argv[0].t == V_STR) {
        char *s = value_to_cstring(vm, argv[0]);
        if (s && *s) {
            char *endp = NULL; long pn = strtol(s, &endp, 10);
            if (endp && *endp == 0 && pn >= 0) port = (int)pn;
            else snprintf(path, sizeof(path), "%s", s);
        }
        free(s);
        ai = 1;
    } else if (argc > 0 && argv[0].t == V_NUM) {
        port = (int)argv[0].u.n; ai = 1;
    }
    for (; ai < argc; ai++) {
        if (value_is_callable_value(argv[ai])) cb = argv[ai];
        else if (argv[ai].t == V_STR && !host[0]) { char *s = value_to_cstring(vm, argv[ai]); if (s) { snprintf(host, sizeof(host), "%s", s); free(s); } }
        else if (argv[ai].t == V_NUM && port > 0) backlog = (int)argv[ai].u.n;
    }
    int fd = -1, err = 0;
    if (path[0]) {
        unlink(path);
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0) {
            struct sockaddr_un sun; memset(&sun, 0, sizeof(sun)); sun.sun_family = AF_UNIX;
            snprintf(sun.sun_path, sizeof(sun.sun_path), "%s", path);
            if (bind(fd, (struct sockaddr *)&sun, sizeof(sun)) != 0) { err = errno; close(fd); fd = -1; }
            else if (listen(fd, backlog) != 0) { err = errno; close(fd); fd = -1; }
            else { net_set_nonblock(fd); snprintf(ns->path, sizeof(ns->path), "%s", path); }
        } else err = errno;
    } else {
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM; hints.ai_flags = AI_PASSIVE;
        char ps[32]; snprintf(ps, sizeof(ps), "%d", port);
        int gr = getaddrinfo(host[0] ? host : NULL, ps, &hints, &res);
        if (gr != 0 || !res) err = EADDRNOTAVAIL;
        else {
            for (struct addrinfo *ai2 = res; ai2; ai2 = ai2->ai_next) {
                fd = socket(ai2->ai_family, ai2->ai_socktype, ai2->ai_protocol);
                if (fd < 0) { err = errno; continue; }
                int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#ifdef SO_REUSEPORT
                if (getenv("CJSC_CLUSTER_REUSEPORT")) setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
                if (bind(fd, ai2->ai_addr, ai2->ai_addrlen) != 0) { err = errno; close(fd); fd = -1; continue; }
                if (listen(fd, backlog) != 0) { err = errno; close(fd); fd = -1; continue; }
                break;
            }
            freeaddrinfo(res);
        }
        if (fd >= 0) { net_set_nonblock(fd); }
    }
    if (fd < 0) { net_emit_error(vm, thisv, err ? err : EIO, "listen"); return thisv; }
    ns->fd = fd; ns->listening = 1; ns->destroyed = 0; ns->close_emitted = 0;
    obj_set(ns->obj, "listening", v_bool(1));
    net_sock_local_remote(ns);
    mcl_worker_on_listen(vm, ns->local_addr, ns->local_port, ns->path);
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("listening"), cb };
        modn_events_method(vm, v_obj(ns->obj), 2, a, 4001, "once");
    }
    net_emit_task(vm, "netListenEvent", 12121, thisv);
    return thisv;
}
static Value net_socket_address(VM *vm, NetSock *ns, Value thisv) {
    if (!ns->is_server) {
        if (ns->fd < 0 || ns->destroyed) return v_null();
        Obj *a = obj_new(OBJ_OBJECT);
        if (ns->remote_addr[0]) {
            obj_set(a, "address", v_str(ns->remote_addr));
            obj_set(a, "family", v_str(strchr(ns->remote_addr, ':') ? "IPv6" : "IPv4"));
            obj_set(a, "port", v_num(ns->remote_port));
        } else if (ns->local_addr[0]) {
            obj_set(a, "address", v_str(ns->local_addr));
            obj_set(a, "family", v_str(strchr(ns->local_addr, ':') ? "IPv6" : "IPv4"));
            obj_set(a, "port", v_num(ns->local_port));
        } else { obj_set(a, "address", v_str("0.0.0.0")); obj_set(a, "family", v_str("IPv4")); obj_set(a, "port", v_num(0)); }
        return v_obj(a);
    }
    if (!ns->listening) return v_null();
    if (ns->path[0]) return v_str(ns->path);
    Obj *a = obj_new(OBJ_OBJECT);
    obj_set(a, "address", v_str(ns->local_addr[0] ? ns->local_addr : "0.0.0.0"));
    obj_set(a, "family", v_str(strchr(ns->local_addr, ':') ? "IPv6" : "IPv4"));
    obj_set(a, "port", v_num(ns->local_port));
    (void)thisv;
    return v_obj(a);
}
static Value net_socket_connect_impl(VM *vm, Value thisv, int argc, Value *argv) {
    NetSock *ns = net_find(vm, thisv);
    if (!ns || ns->is_server) { vm_throw_type(vm, "The \"this\" value must be a Socket"); return v_undef(); }
    int port = 0; char host[256] = "localhost"; char path[256] = ""; Value cb = v_undef();
    int ai = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value pv = get_property(vm, argv[0], "port");
        if (!vm_stopped(vm) && pv.t == V_NUM) port = (int)pv.u.n;
        else if (!vm_stopped(vm) && pv.t == V_STR && pv.u.s) snprintf(path, sizeof(path), "%s", pv.u.s);
        Value hv = get_property(vm, argv[0], "host");
        if (!vm_stopped(vm) && hv.t == V_STR && hv.u.s) snprintf(host, sizeof(host), "%s", hv.u.s);
        Value pv2 = get_property(vm, argv[0], "path");
        if (!vm_stopped(vm) && pv2.t == V_STR && pv2.u.s) snprintf(path, sizeof(path), "%s", pv2.u.s);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        ai = 1;
    } else if (argc > 0 && argv[0].t == V_NUM) {
        port = (int)argv[0].u.n; ai = 1;
        if (ai < argc && argv[ai].t == V_STR) { char *s = value_to_cstring(vm, argv[ai]); if (s) { snprintf(host, sizeof(host), "%s", s); free(s); } ai++; }
    } else if (argc > 0 && argv[0].t == V_STR) {
        char *s = value_to_cstring(vm, argv[0]); if (s) { snprintf(path, sizeof(path), "%s", s); free(s); } ai = 1;
    }
    for (; ai < argc; ai++) if (value_is_callable_value(argv[ai])) cb = argv[ai];
    if (value_is_callable_value(cb)) {
        Value a[2] = { v_str("connect"), cb };
        modn_events_method(vm, thisv, 2, a, 4001, "once");
    }
    obj_set(ns->obj, "connecting", v_bool(1));
    obj_set(ns->obj, "readyState", v_str("opening"));
    ns->pending_connect = 1;
    int err = 0;
    net_sock_do_connect(vm, ns, host, port, path, &err);
    if (err) {
        ns->pending_connect = 0;
        ns->destroyed = 0;
        obj_set(ns->obj, "connecting", v_bool(0));
        net_emit_error(vm, thisv, err, "connect");
        if (!vm_stopped(vm)) {
            net_emit_task(vm, "netConnectFail", 12122, thisv);
        }
    }
    return thisv;
}
static Value net_sock_end(VM *vm, Value thisv, NetSock *ns, int argc, Value *argv) {
    int ai = 0;
    if (argc > 0 && (argv[0].t == V_STR || argv[0].t == V_OBJ || argv[0].t == V_NUM)) {
        if (!(argv[0].t == V_OBJ && value_is_callable_value(argv[0]))) {
            Buf b; buf_init(&b); net_value_bytes(vm, argv[0], &b);
            if (!vm_stopped(vm) && b.len > 0) buf_append_n(&ns->wbuf, b.data, b.len);
            free(b.data); ai = 1;
        }
    }
    for (; ai < argc; ai++) if (value_is_callable_value(argv[ai])) {
        Value av = get_property(vm, thisv, "\001endcbs");
        Obj *arr;
        if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) arr = av.u.o;
        else { arr = obj_new(OBJ_ARRAY); obj_set(ns->obj, "\001endcbs", v_obj(arr)); }
        array_push_raw(arr, argv[ai]);
    }
    ns->write_ended = 1;
    if (ns->fd >= 0 && ns->connected) {
        int fr = net_flush_write(vm, ns);
        if (fr < 0) { net_emit_error(vm, thisv, -fr, "write"); net_sock_destroy_now(vm, ns); return thisv; }
        if (ns->wbuf.len == 0 && !ns->did_shutdown) {
            shutdown(ns->fd, SHUT_WR); ns->did_shutdown = 1;
            net_emit(vm, thisv, "finish", 0, NULL);
            net_run_cbs(vm, thisv, "\001endcbs", v_undef(), 0);
        }
    }
    return thisv;
}
static Value modnet_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    Value data = (fn && mode >= 12120 && mode < 12200) ? modx_fn_data(vm, fn) : v_undef();
    if (mode >= 12120 && mode < 12121) { /* connect event */
        if (data.t == V_OBJ && data.u.o) {
            Value evn[2]; evn[0] = v_str("connect"); evn[1] = v_undef();
            net_emit(vm, data, "connect", 0, NULL);
            (void)evn;
        }
        return v_undef();
    }
    if (mode >= 12121 && mode < 12122) { /* listening event */
        if (data.t == V_OBJ && data.u.o) net_emit(vm, data, "listening", 0, NULL);
        return v_undef();
    }
    if (mode >= 12122 && mode < 12123) { /* connect failed -> close */
        if (data.t == V_OBJ && data.u.o) {
            NetSock *ns = net_find(vm, data);
            if (ns && !ns->close_emitted) {
                ns->close_emitted = 1; ns->destroyed = 1;
                obj_set(ns->obj, "destroyed", v_bool(1));
                obj_set(ns->obj, "readyState", v_str("closed"));
                Value z = v_bool(0); net_emit(vm, data, "close", 1, &z);
            }
        }
        return v_undef();
    }
    if (mode >= 12100 && mode < 12101) {
        const char *nm = name ? name : "";
        if (!strcmp(nm, "createServer")) {
            Value listener = v_undef();
            if (argc > 0 && value_is_callable_value(argv[0])) listener = argv[0];
            else if (argc > 1 && value_is_callable_value(argv[1])) listener = argv[1];
            return net_make_server_obj(vm, listener);
        }
        if (!strcmp(nm, "connect") || !strcmp(nm, "createConnection")) {
            NetSock *ns = NULL;
            Value sv = net_make_socket_obj(vm, &ns);
            if (!ns) return sv;
            Value cbres = net_socket_connect_impl(vm, sv, argc, argv);
            return cbres.t == V_OBJ ? sv : sv;
        }
        if (!strcmp(nm, "isIP")) {
            char *s = modn_arg(vm, argc, argv, 0); unsigned char buf[16];
            int r = 0;
            if (inet_pton(AF_INET, s, buf) == 1) r = 4;
            else if (inet_pton(AF_INET6, s, buf) == 1) r = 6;
            free(s); return v_num(r);
        }
        if (!strcmp(nm, "isIPv4")) {
            char *s = modn_arg(vm, argc, argv, 0); unsigned char buf[16];
            int r = inet_pton(AF_INET, s, buf) == 1; free(s); return v_bool(r);
        }
        if (!strcmp(nm, "isIPv6")) {
            char *s = modn_arg(vm, argc, argv, 0); unsigned char buf[16];
            int r = inet_pton(AF_INET6, s, buf) == 1; free(s); return v_bool(r);
        }
        if (!strcmp(nm, "Socket")) {
            NetSock *ns = NULL; Value sv = net_make_socket_obj(vm, &ns);
            if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
                Value ah = get_property(vm, argv[0], "allowHalfOpen");
                if (!vm_stopped(vm) && ah.t == V_BOOL) obj_set(ns->obj, "allowHalfOpen", ah);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
            return sv;
        }
        if (!strcmp(nm, "Server")) {
            Value listener = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
            return net_make_server_obj(vm, listener);
        }
        return v_undef();
    }
    if (mode >= 12101 && mode < 12102) {
        NetSock *ns = net_find(vm, thisv);
        if (!ns) return v_undef();
        const char *nm = name ? name : "";
        if (ns->is_server) {
            if (!strcmp(nm, "listen")) return net_listen_impl(vm, thisv, argc, argv);
            if (!strcmp(nm, "address")) return net_socket_address(vm, ns, thisv);
            if (!strcmp(nm, "close")) {
                Value cb = (argc > 0 && value_is_callable_value(argv[argc - 1])) ? argv[argc - 1] : v_undef();
                if (ns->listening && ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
                ns->listening = 0;
                obj_set(ns->obj, "listening", v_bool(0));
                if (value_is_callable_value(cb)) {
                    Value a[2] = { v_str("close"), cb };
                    modn_events_method(vm, thisv, 2, a, 4001, "once");
                }
                net_emit_task(vm, "netServerClose", 12123, thisv);
                return thisv;
            }
            if (!strcmp(nm, "getConnections")) {
                Value cb = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
                int cnt = 0;
                for (int i = 0; i < net_sock_count; i++) {
                    NetSock *cs = net_socks[i];
                    if (cs && !cs->is_server && !cs->destroyed && cs->fd >= 0) cnt++;
                }
                if (value_is_callable_value(cb)) {
                    Value a[2] = { v_null(), v_num(cnt) };
                    call_value(vm, cb, v_undef(), 2, a);
                }
                return thisv;
            }
            if (!strcmp(nm, "ref") || !strcmp(nm, "unref")) return thisv;
            if (!strcmp(nm, "destroy")) {
                if (ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
                ns->listening = 0;
                obj_set(ns->obj, "listening", v_bool(0));
                net_emit_task(vm, "netServerClose", 12123, thisv);
                return thisv;
            }
            return thisv;
        }
        if (!strcmp(nm, "write")) {
            if (argc < 1) { vm_throw_type(vm, "The \"chunk\" argument must be of type string or Buffer"); return v_undef(); }
            if (ns->destroyed || ns->write_ended) { net_emit_error(vm, thisv, EPIPE, "write"); return v_bool(0); }
            Buf b; buf_init(&b); net_value_bytes(vm, argv[0], &b);
            if (vm_stopped(vm)) { free(b.data); return v_undef(); }
            if (b.len > 0) buf_append_n(&ns->wbuf, b.data, b.len);
            free(b.data);
            int fr = net_flush_write(vm, ns);
            if (fr < 0) { net_emit_error(vm, thisv, -fr, "write"); return v_bool(0); }
            for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) {
                Value av = get_property(vm, thisv, "\001writecbs");
                Obj *arr;
                if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) arr = av.u.o;
                else { arr = obj_new(OBJ_ARRAY); obj_set(ns->obj, "\001writecbs", v_obj(arr)); }
                array_push_raw(arr, argv[i]);
            }
            if (ns->wbuf.len == 0) net_run_cbs(vm, thisv, "\001writecbs", v_undef(), 0);
            return v_bool(ns->wbuf.len < 16384);
        }
        if (!strcmp(nm, "end")) return net_sock_end(vm, thisv, ns, argc, argv);
        if (!strcmp(nm, "destroy")) {
            Value err = v_undef();
            for (int i = 0; i < argc; i++) if (argv[i].t == V_OBJ && !value_is_callable_value(argv[i])) err = argv[i];
            if (ns->fd >= 0) { close(ns->fd); ns->fd = -1; }
            ns->destroyed = 1; ns->connected = 0; ns->listening = 0;
            obj_set(ns->obj, "destroyed", v_bool(1));
            obj_set(ns->obj, "readyState", v_str("closed"));
            if (err.t != V_UNDEF) { Value a[1] = { err }; net_emit(vm, thisv, "error", 1, a); }
            if (!vm_stopped(vm) && !ns->close_emitted) { ns->close_emitted = 1; Value z = v_bool(0); net_emit(vm, thisv, "close", 1, &z); }
            return thisv;
        }
        if (!strcmp(nm, "pause")) { ns->paused = 1; return thisv; }
        if (!strcmp(nm, "resume")) {
            ns->paused = 0;
            if (ns->dbuf.len > 0) { net_emit_chunk(vm, ns, ns->dbuf.data, (int)ns->dbuf.len); ns->dbuf.len = 0; }
            return thisv;
        }
        if (!strcmp(nm, "setEncoding")) {
            char *s = modn_arg(vm, argc, argv, 0);
            ns->enc = modb_enc_id(s);
            free(s);
            return thisv;
        }
        if (!strcmp(nm, "setTimeout") || !strcmp(nm, "setNoDelay") || !strcmp(nm, "setKeepAlive")) return thisv;
        if (!strcmp(nm, "ref") || !strcmp(nm, "unref")) return thisv;
        if (!strcmp(nm, "address")) return net_socket_address(vm, ns, thisv);
        if (!strcmp(nm, "connect")) return net_socket_connect_impl(vm, thisv, argc, argv);
        return thisv;
    }
    if (mode >= 12123 && mode < 12124) {
        if (data.t == V_OBJ && data.u.o) {
            NetSock *ns = net_find(vm, data);
            if (ns && ns->is_server) net_emit(vm, data, "close", 0, NULL);
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *modnet_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Obj *sp = modnet_socket_proto(vm);
    Obj *vp = modnet_server_proto(vm);
    Value sc = get_property(vm, v_obj(sp), "constructor");
    Value vc = get_property(vm, v_obj(vp), "constructor");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sc = v_undef(); vc = v_undef(); }
    modn_def(m, "_createServerHandle", 15320);
    modn_def(m, "_normalizeArgs", 15321);
    modn_def(m, "_setSimultaneousAccepts", 15322);
    obj_set(m, "BlockList", mnetx_blocklist_value(vm));
    obj_set(m, "SocketAddress", mnetx_socketaddress_value(vm));
    modn_def(m, "connect", 12100);
    modn_def(m, "createConnection", 12100);
    modn_def(m, "createServer", 12100);
    modn_def(m, "isIP", 12100);
    modn_def(m, "isIPv4", 12100);
    modn_def(m, "isIPv6", 12100);
    if (vc.t == V_OBJ) obj_set(m, "Server", vc);
    else modn_def(m, "Server", 12100);
    if (sc.t == V_OBJ) { obj_set(m, "Socket", sc); obj_set(m, "Stream", sc); }
    else { modn_def(m, "Socket", 12100); modn_def(m, "Stream", 12100); }
    modn_def(m, "getDefaultAutoSelectFamily", 15330);
    modn_def(m, "setDefaultAutoSelectFamily", 15331);
    modn_def(m, "getDefaultAutoSelectFamilyAttemptTimeout", 15332);
    modn_def(m, "setDefaultAutoSelectFamilyAttemptTimeout", 15333);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return m;
}
