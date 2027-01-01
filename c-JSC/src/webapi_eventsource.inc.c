/* c-JSC EventSource (Server-Sent Events) Web API.
 * Real HTTP/1.1 client over nonblocking host sockets with incremental SSE
 * field parsing, event dispatch, listener/on* handlers, close() and reconnect. */
typedef struct EsConn {
    Obj *obj;
    int fd;
    int failed;
    int ever_opened;
    int reconnects;
    char host[256];
    int port;
    char path[1024];
    char origin[320];
    char *buf;
    size_t len;
    int hdr_done;
    char *data;
    char *evname;
    char *lastid;
    int retry_ms;
    long long reconnect_at;
    int idx;
    int depth;
    int close_pending;
    int had_data;
} EsConn;
#define ES_MAX 64
static EsConn *es_conns[ES_MAX];

static void es_destroy(EsConn *e);
static void es_gc_mark(void) {
    for (int i = 0; i < ES_MAX; i++) if (es_conns[i] && es_conns[i]->obj) gc_mark_obj(es_conns[i]->obj);
}
static long long es_now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}
static void es_free_conn_buffers(EsConn *e) {
    free(e->buf); e->buf = NULL; e->len = 0;
    free(e->data); e->data = NULL;
    free(e->evname); e->evname = NULL;
}
static void es_close_fd(EsConn *e) {
    if (e && e->fd >= 0) { close(e->fd); e->fd = -1; }
}
static void es_emit(VM *vm, EsConn *e, const char *type, Value data, int with_data) {
    if (!e || !e->obj) return;
    Value self = v_obj(e->obj);
    Obj *ev = obj_new(OBJ_OBJECT);
    obj_set(ev, "type", v_str(type));
    obj_set(ev, "target", self);
    obj_set(ev, "currentTarget", self);
    obj_set(ev, "bubbles", v_bool(0));
    obj_set(ev, "cancelable", v_bool(0));
    obj_set(ev, "defaultPrevented", v_bool(0));
    if (with_data) {
        obj_set(ev, "data", data);
        obj_set(ev, "lastEventId", v_str(e->lastid ? e->lastid : ""));
        obj_set(ev, "origin", v_str(e->origin));
        obj_set(ev, "ports", v_obj(obj_new(OBJ_ARRAY)));
    }
    Value evv = v_obj(ev);
    char onkey[160]; snprintf(onkey, sizeof(onkey), "on%s", type);
    Value cb = get_property(vm, self, onkey);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (promise_then_callable(cb)) { call_value(vm, cb, self, 1, &evv); if (vm_stopped(vm)) return; }
    Value lv = get_property(vm, self, "__listeners");
    if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) {
        Obj *list = lv.u.o;
        for (int i = 0; i < list->len; i++) {
            Value rec = list->items[i];
            if (rec.t != V_OBJ || !rec.u.o || rec.u.o->type != OBJ_ARRAY || rec.u.o->len < 2) continue;
            char *rt = value_to_cstring(vm, rec.u.o->items[0]);
            int match = !strcmp(rt, type); free(rt);
            if (!match) continue;
            Value fn = rec.u.o->items[1];
            int once = rec.u.o->len >= 3 ? value_to_bool(rec.u.o->items[2]) : 0;
            if (once) { for (int j = i; j + 1 < list->len; j++) list->items[j] = list->items[j + 1]; list->len--; i--; }
            call_value(vm, fn, self, 1, &evv);
            if (vm_stopped(vm)) return;
        }
    }
}
static void es_fail(VM *vm, EsConn *e) {
    es_close_fd(e);
    e->hdr_done = 0; es_free_conn_buffers(e);
    if (e->obj) obj_set(e->obj, "readyState", v_num(2));
    es_emit(vm, e, "error", v_undef(), 0);
}
static void es_parse_body(VM *vm, EsConn *e) {
    while (e->len > 0) {
        char *nl = memchr(e->buf, '\n', e->len);
        if (!nl) break;
        size_t line_len = (size_t)(nl - e->buf);
        char *line = xmalloc(line_len + 1);
        memcpy(line, e->buf, line_len); line[line_len] = 0;
        if (line_len > 0 && line[line_len - 1] == '\r') line[line_len - 1] = 0;
        size_t consumed = line_len + 1;
        e->len -= consumed;
        if (e->len > 0) memmove(e->buf, e->buf + consumed, e->len);
        if (line[0] == 0) {
            if (e->had_data) {
                if (e->data) { size_t dl = strlen(e->data); if (dl > 0 && e->data[dl - 1] == '\n') e->data[dl - 1] = 0; }
                const char *etype = (e->evname && e->evname[0]) ? e->evname : "message";
                if (!strcmp(etype, "open") || !strcmp(etype, "error")) etype = "message";
                es_emit(vm, e, etype, v_str(e->data ? e->data : ""), 1);
            }
            free(e->data); e->data = NULL;
            free(e->evname); e->evname = NULL;
            e->had_data = 0;
            free(line);
            if (vm_stopped(vm) || e->close_pending) return;
            continue;
        }
        if (line[0] == ':') { free(line); continue; }
        char *colon = strchr(line, ':');
        char *field = line, *value = (char *)"";
        if (colon) { *colon = 0; value = colon + 1; if (*value == ' ') value++; }
        if (!strcmp(field, "data")) {
            e->had_data = 1;
            size_t dl = e->data ? strlen(e->data) : 0, vl = strlen(value);
            char *nd = xmalloc(dl + vl + 2);
            if (e->data) memcpy(nd, e->data, dl);
            memcpy(nd + dl, value, vl); nd[dl + vl++] = '\n'; nd[dl + vl] = 0;
            free(e->data); e->data = nd;
        } else if (!strcmp(field, "event")) {
            free(e->evname); e->evname = xstrdup(value);
        } else if (!strcmp(field, "id")) {
            free(e->lastid); e->lastid = xstrdup(value);
        } else if (!strcmp(field, "retry")) {
            if (*value) {
                int ok = 1; for (const char *p = value; *p; p++) if (*p < '0' || *p > '9') { ok = 0; break; }
                if (ok) e->retry_ms = atoi(value);
            }
        }
        free(line);
    }
}
static void es_handle_headers(VM *vm, EsConn *e) {
    char *end = strstr(e->buf, "\r\n\r\n");
    if (!end) return;
    size_t hlen = (size_t)(end - e->buf) + 4;
    char *hdr = xmalloc(hlen + 1);
    memcpy(hdr, e->buf, hlen); hdr[hlen] = 0;
    e->len -= hlen;
    if (e->len > 0) memmove(e->buf, e->buf + hlen, e->len);
    int ok = 0;
    if (!strncmp(hdr, "HTTP/", 5)) {
        char *sp = strchr(hdr, ' ');
        if (sp && sp[1] == '2' && sp[2] == '0' && sp[3] == '0' && (sp[4] == ' ' || sp[4] == '\r')) ok = 1;
    }
    int ctype_ok = 0;
    if (ok) {
        const char *p = hdr;
        while ((p = strcasestr(p, "\r\n")) != NULL) {
            p += 2;
            if (p[0] == '\r' || p[0] == '\n' || p[0] == 0) break;
            if (!strncasecmp(p, "content-type:", 13)) {
                const char *v = p + 13;
                while (*v == ' ' || *v == '\t') v++;
                if (!strncasecmp(v, "text/event-stream", 17)) ctype_ok = 1;
                break;
            }
        }
    }
    free(hdr);
    if (!ok || !ctype_ok) { es_fail(vm, e); return; }
    e->hdr_done = 1;
    e->ever_opened = 1;
    e->reconnects = 0;
    if (e->obj) obj_set(e->obj, "readyState", v_num(1));
    es_emit(vm, e, "open", v_undef(), 0);
    if (!vm_stopped(vm) && !e->close_pending) es_parse_body(vm, e);
}
static void es_eof(VM *vm, EsConn *e) {
    es_close_fd(e);
    free(e->buf); e->buf = NULL; e->len = 0;
    e->hdr_done = 0;
    if (!e->obj) return;
    Value rsv = get_property(vm, v_obj(e->obj), "readyState");
    if (rsv.t == V_NUM && (int)rsv.u.n == 2) return;
    if (e->reconnects >= 3) { es_fail(vm, e); return; }
    obj_set(e->obj, "readyState", v_num(0));
    e->reconnects++;
    e->reconnect_at = es_now_ms() + (e->retry_ms > 0 ? e->retry_ms : 3000);
    es_emit(vm, e, "error", v_undef(), 0);
}
static int es_try_connect(EsConn *e) {
    char portstr[16]; snprintf(portstr, sizeof(portstr), "%d", e->port);
    struct addrinfo hints; memset(&hints, 0, sizeof(hints)); hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(e->host, portstr, &hints, &res) != 0 || !res) return -1;
    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol); if (fd < 0) continue;
        int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            fd_set wfds; FD_ZERO(&wfds); FD_SET(fd, &wfds);
            struct timeval tv; tv.tv_sec = 3; tv.tv_usec = 0;
            if (select(fd + 1, NULL, &wfds, NULL, &tv) > 0) { int soerr = 0; socklen_t sl = sizeof(soerr); getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl); if (soerr == 0) rc = 0; }
        }
        if (rc == 0) break;
        close(fd); fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) return -1;
    char req[2048];
    int rn = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%d\r\nAccept: text/event-stream\r\nCache-Control: no-cache\r\nUser-Agent: c-JSC\r\nConnection: keep-alive\r\n\r\n", e->path, e->host, e->port);
    size_t sent = 0;
    while (sent < (size_t)rn) {
        ssize_t k = send(fd, req + sent, (size_t)rn - sent, 0);
        if (k <= 0) { if (k < 0 && errno == EINTR) continue; close(fd); return -1; }
        sent += (size_t)k;
    }
    int fl = fcntl(fd, F_GETFL, 0); fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    e->fd = fd; e->hdr_done = 0;
    free(e->buf); e->buf = NULL; e->len = 0;
    return 0;
}
static int es_has_open(VM *vm) {
    (void)vm;
    for (int i = 0; i < ES_MAX; i++) {
        EsConn *e = es_conns[i]; if (!e || !e->obj) continue;
        Value rsv = get_property(vm, v_obj(e->obj), "readyState");
        if (rsv.t == V_NUM && ((int)rsv.u.n == 0 || (int)rsv.u.n == 1)) return 1;
    }
    return 0;
}
static void es_pump(VM *vm) {
    for (int i = 0; i < ES_MAX; i++) {
        EsConn *e = es_conns[i]; if (!e || !e->obj) continue;
        if (e->close_pending) { e->depth++; e->depth--; if (e->depth == 0) es_destroy(e); continue; }
        Value rsv = get_property(vm, v_obj(e->obj), "readyState");
        if (rsv.t != V_NUM || (int)rsv.u.n == 2) { if (e->depth == 0) es_destroy(e); continue; }
        e->depth++;
        if (e->failed) { e->failed = 0; es_fail(vm, e); e->depth--; if (e->depth == 0 && e->close_pending) es_destroy(e); continue; }
        if (e->fd < 0) {
            if (e->reconnect_at > 0 && es_now_ms() >= e->reconnect_at) {
                e->reconnect_at = 0;
                if (es_try_connect(e) != 0) { e->failed = 1; }
            }
            e->depth--; if (e->depth == 0 && e->close_pending) es_destroy(e);
            continue;
        }
        char tmp[8192];
        int saw_eof = 0;
        for (;;) {
            ssize_t n = recv(e->fd, tmp, sizeof(tmp), MSG_DONTWAIT);
            if (n > 0) {
                e->buf = xrealloc(e->buf, e->len + (size_t)n + 1);
                memcpy(e->buf + e->len, tmp, (size_t)n);
                e->len += (size_t)n; e->buf[e->len] = 0;
            } else if (n == 0) { saw_eof = 1; break; }
            else { if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break; saw_eof = 1; break; }
            if (vm_stopped(vm)) break;
        }
        if (vm_stopped(vm) || e->close_pending) { e->depth--; if (e->depth == 0 && e->close_pending) es_destroy(e); continue; }
        if (!e->hdr_done) es_handle_headers(vm, e);
        if (e->fd >= 0 && e->hdr_done && !vm_stopped(vm) && !e->close_pending) es_parse_body(vm, e);
        if (saw_eof && e->fd >= 0 && !vm_stopped(vm) && !e->close_pending) es_eof(vm, e);
        e->depth--;
        if (e->depth == 0 && e->close_pending) es_destroy(e);
    }
}
static int es_wait(VM *vm) {
    fd_set rfds; FD_ZERO(&rfds); int maxfd = -1; int any = 0;
    for (int i = 0; i < ES_MAX; i++) {
        EsConn *e = es_conns[i]; if (!e || !e->obj) continue;
        Value rsv = get_property(vm, v_obj(e->obj), "readyState");
        if (rsv.t != V_NUM || (int)rsv.u.n == 2) continue;
        any = 1;
        if (e->fd >= 0) { FD_SET(e->fd, &rfds); if (e->fd > maxfd) maxfd = e->fd; }
    }
    if (!any) return 0;
    struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 20000;
    int sr = select(maxfd + 1, maxfd >= 0 ? &rfds : NULL, NULL, NULL, &tv);
    (void)sr;
    es_pump(vm);
    return 1;
}
static int es_parse_url(const char *url, EsConn *e) {
    if (strncmp(url, "http://", 7) != 0) return -1;
    const char *p = url + 7;
    const char *slash = strchr(p, '/');
    const char *q = strchr(p, '?');
    const char *hash = strchr(p, '#');
    const char *endhost = slash ? slash : (q ? q : (hash ? hash : p + strlen(p)));
    if (q && q < endhost) endhost = q;
    if (hash && hash < endhost) endhost = hash;
    size_t hlen = (size_t)(endhost - p);
    if (hlen == 0 || hlen >= sizeof(e->host)) return -1;
    memcpy(e->host, p, hlen); e->host[hlen] = 0;
    e->port = 80;
    char *colon = strrchr(e->host, ':');
    if (colon && strchr(e->host, ']') == NULL) { *colon = 0; e->port = atoi(colon + 1); if (e->port <= 0 || e->port > 65535) return -1; }
    if (!e->host[0]) return -1;
    if (slash) {
        size_t plen = strlen(slash);
        if (q && q > slash) plen = (size_t)(q - slash);
        if (hash && hash > slash && (!q || hash < q)) plen = (size_t)(hash - slash);
        if (plen >= sizeof(e->path)) return -1;
        memcpy(e->path, slash, plen); e->path[plen] = 0;
    } else if (q) {
        size_t plen = hash && hash > q ? (size_t)(hash - q) : strlen(q);
        if (plen + 1 >= sizeof(e->path)) return -1;
        e->path[0] = '/'; memcpy(e->path + 1, q, plen); e->path[plen + 1] = 0;
    } else snprintf(e->path, sizeof(e->path), "/");
    snprintf(e->origin, sizeof(e->origin), "http://%s:%d", e->host, e->port);
    return 0;
}
static Value es_construct(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t == V_UNDEF || argv[0].t == V_NULL) { vm_throw_type(vm, "EventSource requires a URL"); return v_undef(); }
    char *url = value_to_cstring(vm, argv[0]);
    EsConn tmp; memset(&tmp, 0, sizeof(tmp)); tmp.retry_ms = 3000;
    if (es_parse_url(url, &tmp) != 0) { free(url); vm_throw_named(vm, "SyntaxError", "Invalid URL"); return v_undef(); }
    int wc = 0;
    if (argc > 1 && argv[1].t == V_OBJ) { Value w = get_property(vm, argv[1], "withCredentials"); if (w.t != V_UNDEF) wc = value_to_bool(w); }
    int slot = -1;
    for (int i = 0; i < ES_MAX; i++) if (!es_conns[i]) { slot = i; break; }
    if (slot < 0) { free(url); vm_throw_named(vm, "Error", "EventSource: too many connections"); return v_undef(); }
    Obj *o = obj_new(OBJ_OBJECT);
    if (vm->global) {
        Value ctor = env_get(vm->global, "EventSource");
        if (ctor.t == V_OBJ && ctor.u.o) {
            Value pv = obj_get(ctor.u.o, "prototype");
            if (pv.t == V_OBJ && pv.u.o) o->proto = pv.u.o;
        }
    }
    obj_set(o, "url", v_str(url));
    obj_set(o, "readyState", v_num(0));
    obj_set(o, "withCredentials", v_bool(wc));
    obj_set(o, "onopen", v_null());
    obj_set(o, "onmessage", v_null());
    obj_set(o, "onerror", v_null());
    obj_set(o, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(o, "__es_idx", v_num(slot));
    free(url);
    EsConn *e = xmalloc(sizeof(EsConn));
    *e = tmp; e->obj = o; e->fd = -1; e->lastid = xstrdup(""); e->retry_ms = 3000; e->idx = slot; e->depth = 0; e->close_pending = 0;
    es_conns[slot] = e;
    if (es_try_connect(e) != 0) e->failed = 1;
    return v_obj(o);
}
static void es_destroy(EsConn *e) {
    if (!e) return;
    es_close_fd(e); es_free_conn_buffers(e);
    free(e->lastid);
    int idx = e->idx;
    if (idx >= 0 && idx < ES_MAX && es_conns[idx] == e) es_conns[idx] = NULL;
    free(e);
}
static Value es_close(VM *vm, Value thisv) {
    (void)vm;
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    obj_set(thisv.u.o, "readyState", v_num(2));
    Value iv = get_property(vm, thisv, "__es_idx");
    if (iv.t == V_NUM) {
        int idx = (int)iv.u.n;
        if (idx >= 0 && idx < ES_MAX && es_conns[idx]) {
            EsConn *e = es_conns[idx];
            es_close_fd(e);
            e->close_pending = 1;
            if (e->depth == 0) es_destroy(e);
        }
    }
    return v_undef();
}
