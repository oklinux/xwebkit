/* c-JSC Node cluster compatibility module (pure C99/POSIX).
 * Primary forks real worker processes (fork+exec of this engine) and talks
 * newline-delimited JSON over an AF_UNIX socketpair (CJSC_CLUSTER_FD).
 * Worker processes reuse the same entry script with CJSC_CLUSTER_ID set.
 * TCP servers in workers bind with SO_REUSEPORT so they share a port. */
#include <sys/prctl.h>

#define MCL_MAX_WORKERS 256

typedef struct MclWorker {
    Obj *worker_obj;
    Obj *process_obj;
    pid_t pid;
    int id;
    int fd;
    int active;          /* struct allocated for parent worker */
    int connected;
    int online;
    int listening;
    int disconnected;
    int exited;
    int exited_after_disconnect;
    int sent_disconnect;
    int exit_code;
    int signaled;
    int sig;
    int destroy_pending;
    Buf out;
    Buf in;
    int buf_init_done;
} MclWorker;

static MclWorker g_mcl_workers[MCL_MAX_WORKERS];
static int g_mcl_worker_count = 0;
static int g_mcl_next_id = 0;
static int g_mcl_is_worker = 0;
static MclWorker g_mcl_self;
static int g_mcl_self_init = 0;
static Value g_mcl_disc_cb = { V_UNDEF };
static int g_mcl_disc_pending = 0;
static Obj *g_mcl_cluster_obj = NULL;
static Obj *g_mcl_workers_map = NULL;
static Obj *g_mcl_settings_obj = NULL;
static Obj *g_mcl_worker_proto = NULL;
static Value g_mcl_worker_ctor = { V_UNDEF };
static VM *g_mcl_vm = NULL;

static Value mcl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mcl_make_module(VM *vm);
static void mcl_emit(VM *vm, Value target, const char *ev, int argc, Value *argv);
static void mcl_frame_send(VM *vm, MclWorker *w, const char *type, Value payload);
static void mcl_child_disconnect(VM *vm, int send_ack, int force_exit);
static void mcl_worker_process_init(VM *vm, Obj *proc, int wid);
static void modnet_cluster_close_servers(VM *vm);

static void mcl_gc_mark(void) {
    if (g_mcl_cluster_obj) gc_mark_obj(g_mcl_cluster_obj);
    if (g_mcl_workers_map) gc_mark_obj(g_mcl_workers_map);
    if (g_mcl_settings_obj) gc_mark_obj(g_mcl_settings_obj);
    if (g_mcl_worker_proto) gc_mark_obj(g_mcl_worker_proto);
    if (g_mcl_worker_ctor.t == V_OBJ && g_mcl_worker_ctor.u.o) gc_mark_obj(g_mcl_worker_ctor.u.o);
    if (g_mcl_disc_cb.t == V_OBJ && g_mcl_disc_cb.u.o) gc_mark_obj(g_mcl_disc_cb.u.o);
    for (int i = 0; i < g_mcl_worker_count; i++) {
        MclWorker *w = &g_mcl_workers[i];
        if (w->worker_obj) gc_mark_obj(w->worker_obj);
        if (w->process_obj) gc_mark_obj(w->process_obj);
    }
    if (g_mcl_self.worker_obj) gc_mark_obj(g_mcl_self.worker_obj);
    if (g_mcl_self.process_obj) gc_mark_obj(g_mcl_self.process_obj);
}

static Value mcl_make_error(VM *vm, const char *type, const char *msg, const char *code) {
    Value e = modx_make_error(vm, type, msg, code);
    (void)vm;
    return e;
}
static MclWorker *mcl_self_for_this(VM *vm, Value thisv) {
    (void)vm;
    if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->helper_items.t == V_NUM) {
        int idx = (int)thisv.u.o->helper_items.u.n;
        if (idx == -1) return &g_mcl_self;
        if (idx >= 0 && idx < g_mcl_worker_count) return &g_mcl_workers[idx];
    }
    return NULL;
}
static void mcl_events_enum(VM *vm, Obj *o) {
    Value evs = get_property(vm, v_obj(o), "\001events");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (evs.t == V_OBJ && evs.u.o) obj_define_data(o, "_events", evs, 1, 1, 1);
}
static char *mcl_json_text(VM *vm, Value v) {
    Value js = json_stringify(vm, v, v_undef(), v_undef());
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return xstrdup("null"); }
    if (js.t == V_STR && js.u.s) return xstrdup(js.u.s);
    return xstrdup("null");
}
static void mcl_flush_buf(MclWorker *w) {
    if (!w || w->fd < 0 || !w->buf_init_done) return;
    while (w->out.len > 0) {
        ssize_t n = write(w->fd, w->out.data, w->out.len);
        if (n > 0) {
            if ((size_t)n >= w->out.len) w->out.len = 0;
            else { memmove(w->out.data, w->out.data + n, w->out.len - (size_t)n); w->out.len -= (size_t)n; }
        } else if (n < 0 && errno == EINTR) continue;
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        else { w->out.len = 0; w->connected = 0; break; }
    }
}
static void mcl_queue(MclWorker *w, const char *s, size_t n) {
    if (!w) return;
    if (!w->buf_init_done) { buf_init(&w->out); buf_init(&w->in); w->buf_init_done = 1; }
    buf_append_n(&w->out, s, n);
    mcl_flush_buf(w);
}
static void mcl_frame_send(VM *vm, MclWorker *w, const char *type, Value payload) {
    if (!w || w->fd < 0 || !w->connected) return;
    char *js = mcl_json_text(vm, payload);
    if (vm_stopped(vm)) { free(js); return; }
    Buf b; buf_init(&b);
    buf_append(&b, "{\"t\":\"");
    buf_append(&b, type ? type : "msg");
    buf_append(&b, "\",\"d\":");
    buf_append(&b, js);
    buf_append(&b, "}\n");
    free(js);
    size_t n = b.len;
    char *line = (char *)buf_take(&b);
    if (line) { mcl_queue(w, line, n); free(line); }
}
static void mcl_frame_simple(MclWorker *w, const char *type) {
    if (!w || w->fd < 0) return;
    Buf b; buf_init(&b);
    buf_append(&b, "{\"t\":\"");
    buf_append(&b, type ? type : "online");
    buf_append(&b, "\"}\n");
    size_t n = b.len;
    char *line = (char *)buf_take(&b);
    if (line) { mcl_queue(w, line, n); free(line); }
}
static void mcl_emit(VM *vm, Value target, const char *ev, int argc, Value *argv) {
    if (target.t != V_OBJ || !target.u.o) return;
    Value a[8];
    if (argc > 6) argc = 6;
    a[0] = v_str(ev);
    for (int i = 0; i < argc; i++) a[i + 1] = argv[i];
    modn_events_method(vm, target, argc + 1, a, 4001, "emit");
}
static void mcl_set_worker_state(VM *vm, MclWorker *w, const char *s) {
    if (w && w->worker_obj) obj_set(w->worker_obj, "state", v_str(s));
    Value sv = v_str(s);
    (void)vm; (void)sv;
}
static void mcl_emit_disconnect(VM *vm, MclWorker *w) {
    if (!w || w->disconnected) return;
    w->disconnected = 1;
    w->connected = 0;
    mcl_set_worker_state(vm, w, "disconnected");
    if (w->process_obj) obj_set(w->process_obj, "connected", v_bool(0));
    if (w->worker_obj) {
        mcl_emit(vm, v_obj(w->worker_obj), "disconnect", 0, NULL);
        if (vm_stopped(vm)) return;
    }
    if (w->process_obj) {
        mcl_emit(vm, v_obj(w->process_obj), "disconnect", 0, NULL);
        if (vm_stopped(vm)) return;
    }
    if (!g_mcl_is_worker && g_mcl_cluster_obj && w->worker_obj) {
        Value a = v_obj(w->worker_obj);
        mcl_emit(vm, v_obj(g_mcl_cluster_obj), "disconnect", 1, &a);
    }
}
static void mcl_callback_async(VM *vm, Value cb, Value err) {
    if (!value_is_callable_value(cb)) return;
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "cb", cb);
    obj_set(h, "err", err);
    Value fn = modx_fn(vm, "clusterCallback", 15051, v_obj(h));
    task_push_fn(vm, fn, 0, NULL);
}
static void mcl_callback_sync_null(VM *vm, Value cb) {
    if (!value_is_callable_value(cb)) return;
    mcl_callback_async(vm, cb, v_null());
}
static int mcl_active_count(void) {
    int n = 0;
    for (int i = 0; i < g_mcl_worker_count; i++) if (g_mcl_workers[i].active && !g_mcl_workers[i].exited) n++;
    return n;
}
static void mcl_maybe_finish_disconnect(VM *vm) {
    if (!g_mcl_is_worker && g_mcl_disc_pending && mcl_active_count() == 0) {
        g_mcl_disc_pending = 0;
        Value cb = g_mcl_disc_cb;
        g_mcl_disc_cb = v_undef();
        if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
    }
}

/* ---------- frame handling ---------- */
static void mcl_parent_handle_frame(VM *vm, MclWorker *w, const char *line, size_t len) {
    char *src = (char *)xmalloc(len + 1);
    memcpy(src, line, len); src[len] = 0;
    int ok = 0;
    Value obj = json_parse_cstr(vm, src, &ok);
    free(src);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (!ok || obj.t != V_OBJ || !obj.u.o) return;
    Value tv = get_property(vm, obj, "t");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    const char *t = (tv.t == V_STR && tv.u.s) ? tv.u.s : "";
    if (!strcmp(t, "online")) {
        if (!w->online) {
            w->online = 1;
            mcl_set_worker_state(vm, w, "online");
            if (w->worker_obj) {
                mcl_emit(vm, v_obj(w->worker_obj), "online", 0, NULL);
                if (vm_stopped(vm)) return;
                if (g_mcl_cluster_obj) {
                    Value a = v_obj(w->worker_obj);
                    mcl_emit(vm, v_obj(g_mcl_cluster_obj), "online", 1, &a);
                }
            }
        }
    } else if (!strcmp(t, "listening")) {
        Value addr = get_property(vm, obj, "d");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
        w->listening = 1;
        mcl_set_worker_state(vm, w, "listening");
        if (w->worker_obj) {
            Value args[1] = { addr };
            mcl_emit(vm, v_obj(w->worker_obj), "listening", 1, args);
            if (vm_stopped(vm)) return;
            if (g_mcl_cluster_obj) {
                Value ca[2] = { v_obj(w->worker_obj), addr };
                mcl_emit(vm, v_obj(g_mcl_cluster_obj), "listening", 2, ca);
            }
        }
    } else if (!strcmp(t, "msg")) {
        Value d = get_property(vm, obj, "d");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
        if (w->worker_obj) {
            Value args[2] = { d, v_undef() };
            mcl_emit(vm, v_obj(w->worker_obj), "message", 2, args);
            if (vm_stopped(vm)) return;
        }
        if (g_mcl_cluster_obj && w->worker_obj) {
            Value ca[3] = { v_obj(w->worker_obj), d, v_undef() };
            mcl_emit(vm, v_obj(g_mcl_cluster_obj), "message", 3, ca);
        }
    } else if (!strcmp(t, "disconnect")) {
        mcl_emit_disconnect(vm, w);
    }
}
static void mcl_child_handle_frame(VM *vm, const char *line, size_t len) {
    char *src = (char *)xmalloc(len + 1);
    memcpy(src, line, len); src[len] = 0;
    int ok = 0;
    Value obj = json_parse_cstr(vm, src, &ok);
    free(src);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (!ok || obj.t != V_OBJ || !obj.u.o) return;
    Value tv = get_property(vm, obj, "t");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    const char *t = (tv.t == V_STR && tv.u.s) ? tv.u.s : "";
    if (!strcmp(t, "msg")) {
        Value d = get_property(vm, obj, "d");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
        if (g_mcl_self.worker_obj) {
            Value args[2] = { d, v_undef() };
            mcl_emit(vm, v_obj(g_mcl_self.worker_obj), "message", 2, args);
            if (vm_stopped(vm)) return;
        }
        if (g_mcl_self.process_obj) {
            Value args[2] = { d, v_undef() };
            mcl_emit(vm, v_obj(g_mcl_self.process_obj), "message", 2, args);
        }
    } else if (!strcmp(t, "disconnect")) {
        mcl_child_disconnect(vm, 1, 0);
    }
}
static void mcl_process_lines(VM *vm, MclWorker *w, int is_child) {
    if (!w || !w->buf_init_done) return;
    for (;;) {
        char *nl = NULL;
        size_t n = w->in.len;
        for (size_t i = 0; i < n; i++) if (w->in.data[i] == '\n') { nl = w->in.data + i; break; }
        if (!nl) {
            if (w->in.len > 4 * 1024 * 1024) w->in.len = 0;
            break;
        }
        size_t ll = (size_t)(nl - w->in.data);
        size_t consumed = ll + 1;
        char *line = (char *)xmalloc(ll + 1);
        memcpy(line, w->in.data, ll); line[ll] = 0;
        if (consumed >= w->in.len) w->in.len = 0;
        else { memmove(w->in.data, w->in.data + consumed, w->in.len - consumed); w->in.len -= consumed; }
        if (is_child) mcl_child_handle_frame(vm, line, ll);
        else mcl_parent_handle_frame(vm, w, line, ll);
        free(line);
        if (vm_stopped(vm)) break;
    }
}
static void mcl_read_fd(VM *vm, MclWorker *w, int is_child) {
    if (!w || w->fd < 0 || !w->buf_init_done) return;
    char tmp[4096];
    for (;;) {
        ssize_t n = recv(w->fd, tmp, sizeof(tmp), 0);
        if (n > 0) {
            buf_append_n(&w->in, tmp, (size_t)n);
            if (w->in.len > 1024 * 1024) { w->in.len = 0; }
            mcl_process_lines(vm, w, is_child);
            if (vm_stopped(vm)) break;
            if (n < (ssize_t)sizeof(tmp)) break;
        } else if (n == 0) {
            if (w->fd >= 0) { close(w->fd); w->fd = -1; }
            w->connected = 0;
            if (is_child) {
                if (!w->disconnected) mcl_child_disconnect(vm, 0, 0);
            } else {
                if (!w->disconnected) mcl_emit_disconnect(vm, w);
            }
            break;
        } else if (errno == EINTR) continue;
        else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        else {
            if (w->fd >= 0) { close(w->fd); w->fd = -1; }
            w->connected = 0;
            if (!is_child && !w->disconnected) mcl_emit_disconnect(vm, w);
            break;
        }
    }
}
static void mcl_check_exit(VM *vm, MclWorker *w) {
    if (!w || w->exited || w->pid <= 0) return;
    int status = 0;
    pid_t r = waitpid(w->pid, &status, WNOHANG);
    if (r != w->pid) return;
    w->exited = 1;
    if (WIFEXITED(status)) { w->exit_code = WEXITSTATUS(status); w->signaled = 0; }
    else if (WIFSIGNALED(status)) { w->exit_code = -1; w->signaled = 1; w->sig = WTERMSIG(status); }
    if (w->fd >= 0) {
        mcl_read_fd(vm, w, 0);
        if (w->fd >= 0) { close(w->fd); w->fd = -1; }
    }
    w->connected = 0;
    if (!w->disconnected) mcl_emit_disconnect(vm, w);
    mcl_set_worker_state(vm, w, "dead");
    if (w->process_obj) {
        obj_set(w->process_obj, "connected", v_bool(0));
        obj_set(w->process_obj, "exitCode", w->signaled ? v_null() : v_num(w->exit_code));
        obj_set(w->process_obj, "signalCode", w->signaled ? v_str(modc_sig_name(w->sig)) : v_null());
    }
    Value codev = w->signaled ? v_null() : v_num(w->exit_code);
    Value sigv = w->signaled ? v_str(modc_sig_name(w->sig)) : v_null();
    if (g_mcl_workers_map) {
        char k[32]; snprintf(k, sizeof(k), "%d", w->id);
        delete_property_value(vm, v_obj(g_mcl_workers_map), k);
    }
    if (w->worker_obj) {
        Value a[2] = { codev, sigv };
        mcl_emit(vm, v_obj(w->worker_obj), "exit", 2, a);
        if (vm_stopped(vm)) return;
        if (w->process_obj) {
            Value pa[2] = { codev, sigv };
            mcl_emit(vm, v_obj(w->process_obj), "exit", 2, pa);
            if (vm_stopped(vm)) return;
        }
        if (g_mcl_cluster_obj) {
            Value ea[3] = { v_obj(w->worker_obj), codev, sigv };
            mcl_emit(vm, v_obj(g_mcl_cluster_obj), "exit", 3, ea);
            if (vm_stopped(vm)) return;
        }
    }
    mcl_maybe_finish_disconnect(vm);
}

/* ---------- pump integrated with engine task loop ---------- */
static int mcl_has_open(void) {
    if (g_mcl_is_worker) {
        if (!g_mcl_self_init) return 0;
        return g_mcl_self.connected || g_mcl_self.fd >= 0;
    }
    return mcl_active_count() > 0;
}
static void mcl_pump(VM *vm) {
    if (!vm) return;
    if (g_mcl_is_worker) {
        if (g_mcl_self_init) {
            mcl_flush_buf(&g_mcl_self);
            if (g_mcl_self.fd >= 0) mcl_read_fd(vm, &g_mcl_self, 1);
            if (vm_stopped(vm)) return;
        }
        return;
    }
    for (int i = 0; i < g_mcl_worker_count; i++) {
        MclWorker *w = &g_mcl_workers[i];
        if (!w->active || w->exited) continue;
        mcl_flush_buf(w);
        if (w->fd >= 0) mcl_read_fd(vm, w, 0);
        if (vm_stopped(vm)) return;
        mcl_check_exit(vm, w);
        if (vm_stopped(vm)) return;
    }
}
static int mcl_wait(VM *vm) {
    if (!mcl_has_open()) return 0;
    fd_set rfds, wfds;
    FD_ZERO(&rfds); FD_ZERO(&wfds);
    int maxfd = -1;
    int anyfd = 0;
    if (g_mcl_is_worker) {
        if (g_mcl_self_init && g_mcl_self.fd >= 0) {
            FD_SET(g_mcl_self.fd, &rfds);
            if (g_mcl_self.out.len > 0) FD_SET(g_mcl_self.fd, &wfds);
            if (g_mcl_self.fd > maxfd) maxfd = g_mcl_self.fd;
            anyfd = 1;
        }
    } else {
        for (int i = 0; i < g_mcl_worker_count; i++) {
            MclWorker *w = &g_mcl_workers[i];
            if (!w->active || w->exited || w->fd < 0) continue;
            FD_SET(w->fd, &rfds);
            if (w->out.len > 0) FD_SET(w->fd, &wfds);
            if (w->fd > maxfd) maxfd = w->fd;
            anyfd = 1;
        }
    }
    if (anyfd && maxfd >= 0) {
        struct timeval tv; tv.tv_sec = 0; tv.tv_usec = 5000;
        select(maxfd + 1, &rfds, &wfds, NULL, &tv);
        mcl_pump(vm);
    } else {
        mcl_pump(vm);
        usleep(2000);
    }
    return 1;
}

/* ---------- IPC sending API ---------- */
static Value mcl_send_impl(VM *vm, MclWorker *w, int argc, Value *argv) {
    if (!w || !w->connected || w->fd < 0 || w->disconnected) {
        Value e = mcl_make_error(vm, "Error", "Channel closed", "ERR_IPC_CHANNEL_CLOSED");
        vm->thrown = e; vm->throwing = 1;
        return v_bool(0);
    }
    Value msg = argc > 0 ? argv[0] : v_undef();
    Value cb = v_undef();
    for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) cb = argv[i];
    char *js = mcl_json_text(vm, msg);
    if (vm_stopped(vm)) { free(js); return v_undef(); }
    Buf b; buf_init(&b);
    buf_append(&b, "{\"t\":\"msg\",\"d\":");
    buf_append(&b, js);
    buf_append(&b, "}\n");
    free(js);
    size_t n = b.len;
    char *line = (char *)buf_take(&b);
    if (line) { mcl_queue(w, line, n); free(line); }
    mcl_flush_buf(w);
    if (value_is_callable_value(cb)) mcl_callback_sync_null(vm, cb);
    return v_bool(1);
}
static void mcl_child_disconnect(VM *vm, int send_ack, int force_exit) {
    if (!g_mcl_self_init) { if (force_exit) exit(0); return; }
    int was = g_mcl_self.connected;
    if (was && send_ack) mcl_frame_simple(&g_mcl_self, "disconnect");
    mcl_flush_buf(&g_mcl_self);
    if (g_mcl_self.fd >= 0) { close(g_mcl_self.fd); g_mcl_self.fd = -1; }
    if (!g_mcl_self.disconnected) {
        g_mcl_self.disconnected = 1;
        g_mcl_self.exited_after_disconnect = 1;
        if (g_mcl_self.worker_obj) {
            obj_set(g_mcl_self.worker_obj, "exitedAfterDisconnect", v_bool(1));
            obj_set(g_mcl_self.worker_obj, "state", v_str("disconnected"));
            mcl_emit(vm, v_obj(g_mcl_self.worker_obj), "disconnect", 0, NULL);
        }
        if (!vm_stopped(vm) && g_mcl_self.process_obj) {
            obj_set(g_mcl_self.process_obj, "connected", v_bool(0));
            mcl_emit(vm, v_obj(g_mcl_self.process_obj), "disconnect", 0, NULL);
        }
    }
    g_mcl_self.connected = 0;
    modnet_cluster_close_servers(vm);
    if (force_exit) { fflush(NULL); exit(0); }
}
static Value mcl_worker_send_common(VM *vm, MclWorker *w, int argc, Value *argv) {
    Value r = mcl_send_impl(vm, w, argc, argv);
    if (vm_stopped(vm)) return v_undef();
    return r;
}
static Value mcl_worker_disconnect_common(VM *vm, MclWorker *w) {
    if (!w) return v_undef();
    if (g_mcl_is_worker) {
        mcl_child_disconnect(vm, 1, 0);
        return v_undef();
    }
    if (w->exited || !w->active) return v_undef();
    w->exited_after_disconnect = 1;
    if (w->worker_obj) obj_set(w->worker_obj, "exitedAfterDisconnect", v_bool(1));
    if (!w->sent_disconnect && w->connected) {
        w->sent_disconnect = 1;
        mcl_frame_simple(w, "disconnect");
    }
    return v_undef();
}
static Value mcl_worker_kill_common(VM *vm, MclWorker *w, int argc, Value *argv);
static int mcl_kill_in_childproto(VM *vm, Value thisv, int argc, Value *argv) {
    MclWorker *w = mcl_self_for_this(vm, thisv);
    if (!w) return 0;
    Value r = mcl_worker_kill_common(vm, w, argc, argv);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return r.t == V_BOOL && r.u.b ? 1 : 0;
}
static Value mcl_worker_kill_common(VM *vm, MclWorker *w, int argc, Value *argv) {
    if (!w) return v_bool(0);
    int sig = SIGTERM;
    if (argc > 0 && argv[0].t == V_NUM) sig = (int)argv[0].u.n;
    else if (argc > 0 && argv[0].t == V_STR && argv[0].u.s) sig = modc_sig_from_name(argv[0].u.s);
    if (g_mcl_is_worker || w->pid <= 0 || w->exited) return v_bool(0);
    int r = kill(w->pid, sig);
    return v_bool(r == 0);
}

/* ---------- Worker constructor / prototype ---------- */
static Obj *mcl_worker_proto_get(VM *vm) {
    if (g_mcl_worker_proto) return g_mcl_worker_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    Value ev = mod_node_builtin_exports(vm, "events");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Obj *eep = vm->object_proto;
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (ee.t == V_OBJ && ee.u.o) {
            Value ep = get_property(vm, ee, "prototype");
            if (!vm_stopped(vm) && ep.t == V_OBJ && ep.u.o) eep = ep.u.o;
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    p->proto = eep;
    Value ctor = modx_fn(vm, "Worker", 15003, v_undef());
    g_mcl_worker_ctor = ctor;
    if (ctor.t == V_OBJ && ctor.u.o) {
        function_define_meta(ctor.u.o, "Worker", 1);
        obj_set(ctor.u.o, "prototype", v_obj(p));
    }
    obj_set(p, "constructor", ctor);
    const char *ms[] = {"kill", "send", "isDead", "isConnected", "disconnect", "destroy", NULL};
    for (int i = 0; ms[i]; i++) modn_def(p, ms[i], 15001);
    g_mcl_worker_proto = p;
    return p;
}
static Obj *mcl_new_worker_obj(VM *vm, int id, int wid, Obj *proc, int is_child) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = mcl_worker_proto_get(vm);
    modn_events_obj(vm, v_obj(o), 1);
    obj_set(o, "_eventsCount", v_num(0));
    obj_set(o, "_maxListeners", v_undef());
    obj_set(o, "exitedAfterDisconnect", v_undef());
    obj_set(o, "state", v_str(is_child ? "online" : "none"));
    obj_set(o, "id", v_num(id));
    obj_set(o, "process", v_obj(proc));
    o->helper_items = v_num(wid);
    mcl_events_enum(vm, o);
    return o;
}

/* ---------- parent process wrapper ---------- */
static void mcl_worker_process_init(VM *vm, Obj *proc, int wid) {
    mcl_events_enum(vm, proc);
    obj_set(proc, "_eventsCount", v_num(0));
    obj_set(proc, "_maxListeners", v_undef());
    obj_set(proc, "_closesNeeded", v_num(1));
    obj_set(proc, "_closesGot", v_num(0));
    obj_set(proc, "connected", v_bool(1));
    obj_set(proc, "signalCode", v_null());
    obj_set(proc, "exitCode", v_null());
    obj_set(proc, "killed", v_bool(0));
    obj_set(proc, "spawnfile", v_str(""));
    obj_set(proc, "_handle", v_null());
    obj_set(proc, "spawnargs", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(proc, "pid", v_num(0));
    obj_set(proc, "stdin", v_null());
    obj_set(proc, "stdout", v_null());
    obj_set(proc, "stderr", v_null());
    obj_set(proc, "stdio", v_obj(obj_new(OBJ_ARRAY)));
    Obj *ch = obj_new(OBJ_OBJECT);
    modn_events_obj(vm, v_obj(ch), 1);
    mcl_events_enum(vm, ch);
    modn_def(ch, "ref", 15052);
    modn_def(ch, "unref", 15052);
    obj_set(proc, "channel", v_obj(ch));
    obj_set(proc, "_channel", v_obj(ch));
    obj_set(proc, "_handleQueue", v_null());
    obj_set(proc, "_pendingMessage", v_undef());
    modn_def(proc, "send", 15042);
    modn_def(proc, "_send", 15042);
    modn_def(proc, "disconnect", 15043);
    modn_def(proc, "_disconnect", 15043);
    proc->helper_items = v_num(wid);
}
static Obj *mcl_new_parent_process(VM *vm, MclWorker *w, const char *execpath, char **args, int nargs) {
    Obj *proc = obj_new(OBJ_OBJECT);
    proc->proto = modc_child_proto(vm);
    modn_events_obj(vm, v_obj(proc), 1);
    mcl_worker_process_init(vm, proc, (int)(w - g_mcl_workers));
    obj_set(proc, "spawnfile", v_str(execpath ? execpath : ""));
    Obj *sa = obj_new(OBJ_ARRAY);
    for (int i = 0; i < nargs; i++) array_push_raw(sa, v_str(args[i] ? args[i] : ""));
    obj_set(proc, "spawnargs", v_obj(sa));
    obj_set(proc, "pid", v_num((double)w->pid));
    Obj *stda = obj_new(OBJ_ARRAY);
    array_push_raw(stda, v_null()); array_push_raw(stda, v_null()); array_push_raw(stda, v_null());
    obj_set(proc, "stdio", v_obj(stda));
    return proc;
}

/* ---------- child process setup ---------- */
static void mcl_child_event_methods(VM *vm, Obj *proc) {
    const char *evm[] = {"on","once","off","removeListener","removeAllListeners","addListener","prependListener","prependOnceListener","emit","listeners","rawListeners","listenerCount","eventNames","setMaxListeners","getMaxListeners",NULL};
    for (int i = 0; evm[i]; i++) modn_def(proc, evm[i], 15050);
}

/* ---------- process environment helpers ---------- */
static void mcl_env_set(char ***envp, int *n, int *cap, const char *key, const char *val) {
    size_t kl = strlen(key);
    for (int i = 0; i < *n; i++) {
        if (!strncmp((*envp)[i], key, kl) && (*envp)[i][kl] == '=') {
            size_t need = kl + 1 + strlen(val ? val : "") + 1;
            char *entry = (char *)xmalloc(need);
            snprintf(entry, need, "%s=%s", key, val ? val : "");
            free((*envp)[i]);
            (*envp)[i] = entry;
            return;
        }
    }
    if (*n + 2 >= *cap) { *cap = *cap ? *cap * 2 : 32; *envp = (char **)xrealloc(*envp, sizeof(char *) * (size_t)*cap); }
    size_t need = kl + 1 + strlen(val ? val : "") + 1;
    char *entry = (char *)xmalloc(need);
    snprintf(entry, need, "%s=%s", key, val ? val : "");
    (*envp)[(*n)++] = entry;
    (*envp)[*n] = NULL;
}
static char **mcl_build_envp(VM *vm, Value fork_env, int id, int fd) {
    int cap = 64, n = 0;
    char **envp = (char **)xmalloc(sizeof(char *) * (size_t)cap);
    envp[0] = NULL;
    Value pv = env_get_checked(vm->global, "process", 0);
    Obj *penv = NULL;
    char idbuf[32], fdbuf[32];
    snprintf(idbuf, sizeof(idbuf), "%d", id);
    snprintf(fdbuf, sizeof(fdbuf), "%d", fd);
    if (pv.t == V_OBJ && pv.u.o) {
        Value envv = get_property(vm, pv, "env");
        if (!vm_stopped(vm) && envv.t == V_OBJ && envv.u.o) penv = envv.u.o;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (penv) {
        for (Prop *pr = penv->props; pr; pr = pr->next) {
            if (!pr->key || !*pr->key || pr->key[0] == '\001' || pr->accessor || !strncmp(pr->key, "Symbol.", 7)) continue;
            Value vv = get_property(vm, v_obj(penv), pr->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            if (vv.t == V_UNDEF || vv.t == V_NULL) continue;
            Value sv = value_to_string(vm, vv);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            char *vs = value_to_cstring(vm, sv);
            if (!vs) continue;
            mcl_env_set(&envp, &n, &cap, pr->key, vs);
            free(vs);
        }
    }
    if (fork_env.t == V_OBJ && fork_env.u.o) {
        Obj *fe = fork_env.u.o;
        for (Prop *pr = fe->props; pr; pr = pr->next) {
            if (!pr->key || !*pr->key || pr->key[0] == '\001' || pr->accessor || !strncmp(pr->key, "Symbol.", 7)) continue;
            Value vv = get_property(vm, fork_env, pr->key);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            if (vv.t == V_UNDEF) continue;
            Value sv = value_to_string(vm, vv);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            char *vs = value_to_cstring(vm, sv);
            if (!vs) continue;
            mcl_env_set(&envp, &n, &cap, pr->key, vs);
            free(vs);
        }
    }
    mcl_env_set(&envp, &n, &cap, "CJSC_CLUSTER_ID", idbuf);
    mcl_env_set(&envp, &n, &cap, "CJSC_CLUSTER_FD", fdbuf);
    mcl_env_set(&envp, &n, &cap, "CJSC_CLUSTER_REUSEPORT", "1");
    return envp;
}
static void mcl_free_envp(char **envp) {
    if (!envp) return;
    for (int i = 0; envp[i]; i++) free(envp[i]);
    free(envp);
}

/* ---------- settings / fork ---------- */
static Obj *mcl_settings_ensure(VM *vm) {
    if (g_mcl_settings_obj && obj_find_prop(g_mcl_settings_obj, "args")) return g_mcl_settings_obj;
    Obj *s = g_mcl_settings_obj ? g_mcl_settings_obj : obj_new(OBJ_OBJECT);
    g_mcl_settings_obj = s;
    obj_set(s, "args", v_obj(obj_new(OBJ_ARRAY)));
    char cwd[PATH_MAX];
    const char *cwd_s = getcwd(cwd, sizeof(cwd)) ? cwd : ".";
    Value pv = env_get_checked(vm->global, "process", 0);
    char *exec = NULL;
    if (pv.t == V_OBJ && pv.u.o) {
        Value av = get_property(vm, pv, "argv");
        if (!vm_stopped(vm) && av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 1) {
            Value f = av.u.o->items[1];
            if (f.t == V_STR && f.u.s) {
                if (f.u.s[0] == '/') exec = xstrdup(f.u.s);
                else {
                    char buf[PATH_MAX * 2];
                    snprintf(buf, sizeof(buf), "%s/%s", cwd_s, f.u.s);
                    char rp[PATH_MAX];
                    exec = xstrdup(realpath(buf, rp) ? rp : buf);
                }
            }
        }
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    if (!exec) exec = xstrdup("");
    obj_set(s, "exec", v_str(exec));
    free(exec);
    obj_set(s, "execArgv", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(s, "silent", v_bool(0));
    return s;
}
static void mcl_copy_str_array(VM *vm, Value v, Obj **out) {
    Obj *a = obj_new(OBJ_ARRAY);
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < v.u.o->len; i++) {
            Value sv = value_to_string(vm, v.u.o->items[i]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            char *cs = value_to_cstring(vm, sv);
            if (cs) { array_push_raw(a, v_str(cs)); free(cs); }
        }
    }
    *out = a;
}
static Value mcl_setup_primary(VM *vm, int argc, Value *argv) {
    Obj *s = mcl_settings_ensure(vm);
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
        if (argv[0].t != V_OBJ || !argv[0].u.o) {
            vm_throw_named(vm, "TypeError", "The \"settings\" argument must be of type object");
            return v_undef();
        }
        Value v = get_property(vm, argv[0], "exec");
        if (!vm_stopped(vm) && v.t != V_UNDEF) {
            if (v.t != V_STR) { vm_throw_named(vm, "TypeError", "The \"exec\" property must be of type string"); return v_undef(); }
            char *es = value_to_cstring(vm, v);
            if (es && es[0] != '/') {
                char cwd[PATH_MAX]; const char *cw = getcwd(cwd, sizeof(cwd)) ? cwd : ".";
                char buf[PATH_MAX * 2]; snprintf(buf, sizeof(buf), "%s/%s", cw, es);
                char rp[PATH_MAX]; free(es); es = xstrdup(realpath(buf, rp) ? rp : buf);
            }
            obj_set(s, "exec", v_str(es ? es : ""));
            free(es);
        }
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); obj_set(s, "exec", v_str("")); }
        v = get_property(vm, argv[0], "args");
        if (!vm_stopped(vm) && v.t != V_UNDEF) {
            if (v.t != V_OBJ || !v.u.o || v.u.o->type != OBJ_ARRAY) { vm_throw_named(vm, "TypeError", "The \"args\" property must be an instance of Array"); return v_undef(); }
            Obj *a = NULL; mcl_copy_str_array(vm, v, &a); obj_set(s, "args", v_obj(a));
        }
        v = get_property(vm, argv[0], "execArgv");
        if (!vm_stopped(vm) && v.t != V_UNDEF) {
            if (v.t != V_OBJ || !v.u.o || v.u.o->type != OBJ_ARRAY) { vm_throw_named(vm, "TypeError", "The \"execArgv\" property must be an instance of Array"); return v_undef(); }
            Obj *a = NULL; mcl_copy_str_array(vm, v, &a); obj_set(s, "execArgv", v_obj(a));
        }
        v = get_property(vm, argv[0], "silent");
        if (!vm_stopped(vm) && v.t != V_UNDEF) obj_set(s, "silent", v_bool(value_to_bool(v)));
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    }
    return v_undef();
}
static Value mcl_fork(VM *vm, int argc, Value *argv) {
    if (g_mcl_is_worker) return v_undef();
    Obj *s = mcl_settings_ensure(vm);
    Value spv = g_mcl_cluster_obj ? get_property(vm, v_obj(g_mcl_cluster_obj), "schedulingPolicy") : v_num(2);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); spv = v_num(2); }
    int policy = spv.t == V_NUM ? (int)spv.u.n : 2;
    if (policy != 1 && policy != 2) {
        char msg[128]; snprintf(msg, sizeof(msg), "Bad cluster.schedulingPolicy: %d", policy);
        Value e = mcl_make_error(vm, "Error", msg, "ERR_INTERNAL_ASSERTION");
        vm->thrown = e; vm->throwing = 1;
        return v_undef();
    }
    if (g_mcl_worker_count >= MCL_MAX_WORKERS) {
        Value e = mcl_make_error(vm, "Error", "cluster worker limit reached", "ERR_CLUSTER_WORKER_LIMIT");
        vm->thrown = e; vm->throwing = 1;
        return v_undef();
    }
    int id = ++g_mcl_next_id;
    int idx = g_mcl_worker_count++;
    MclWorker *w = &g_mcl_workers[idx];
    memset(w, 0, sizeof(*w));
    w->active = 1; w->fd = -1; w->id = id; w->connected = 1; w->buf_init_done = 0;
    buf_init(&w->out); buf_init(&w->in); w->buf_init_done = 1;

    Value settings_exec = get_property(vm, v_obj(s), "exec");
    Value settings_args = get_property(vm, v_obj(s), "args");
    Value settings_execArgv = get_property(vm, v_obj(s), "execArgv");
    Value settings_silent = get_property(vm, v_obj(s), "silent");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    char *exec_path = (settings_exec.t == V_STR && settings_exec.u.s) ? xstrdup(settings_exec.u.s) : xstrdup("");
    char *bin_path = NULL;
    {
        Value pv = env_get_checked(vm->global, "process", 0);
        if (pv.t == V_OBJ && pv.u.o) {
            Value ep = get_property(vm, pv, "execPath");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (ep.t == V_STR && ep.u.s) bin_path = xstrdup(ep.u.s);
        }
    }
    if (!bin_path) {
        char exe[PATH_MAX]; ssize_t el = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (el > 0) { exe[el] = 0; bin_path = xstrdup(exe); }
        else bin_path = xstrdup("c-JSC");
    }
    int silent = settings_silent.t == V_BOOL && settings_silent.u.b;
    int aargc = 1;
    int cap = 16;
    char **cargv = (char **)xmalloc(sizeof(char *) * (size_t)cap);
    cargv[0] = xstrdup(bin_path);
    cargv[1] = NULL;
    if (settings_execArgv.t == V_OBJ && settings_execArgv.u.o && settings_execArgv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < settings_execArgv.u.o->len; i++) {
            Value sv = value_to_string(vm, settings_execArgv.u.o->items[i]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            char *cs = value_to_cstring(vm, sv);
            if (aargc + 4 >= cap) { cap *= 2; cargv = (char **)xrealloc(cargv, sizeof(char *) * (size_t)cap); }
            cargv[aargc++] = cs ? cs : xstrdup("");
            (void)aargc;
        }
    }
    if (exec_path[0]) {
        if (aargc + 4 >= cap) { cap *= 2; cargv = (char **)xrealloc(cargv, sizeof(char *) * (size_t)cap); }
        cargv[aargc++] = xstrdup(exec_path);
    }
    if (settings_args.t == V_OBJ && settings_args.u.o && settings_args.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < settings_args.u.o->len; i++) {
            Value sv = value_to_string(vm, settings_args.u.o->items[i]);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
            char *cs = value_to_cstring(vm, sv);
            if (aargc + 4 >= cap) { cap *= 2; cargv = (char **)xrealloc(cargv, sizeof(char *) * (size_t)cap); }
            cargv[aargc++] = cs ? cs : xstrdup("");
        }
    }
    cargv[aargc] = NULL;
    Value fork_env = (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) ? argv[0] : v_undef();
    int sv[2] = { -1, -1 };
    int spawn_ok = 0;
    char **envp = NULL;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0) {
        envp = mcl_build_envp(vm, fork_env, id, sv[1]);
        pid_t pid = fork();
        if (pid == 0) {
            prctl(PR_SET_PDEATHSIG, SIGTERM);
            if (sv[0] >= 0) close(sv[0]);
            int fl = fcntl(sv[1], F_GETFD, 0);
            if (fl >= 0) fcntl(sv[1], F_SETFD, fl & ~FD_CLOEXEC);
            if (silent) {
                int dn = open("/dev/null", O_RDWR);
                if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
            }
            if (envp) execve(cargv[0], cargv, envp);
            else execvp(cargv[0], cargv);
            _exit(127);
        } else if (pid > 0) {
            spawn_ok = 1;
            if (sv[1] >= 0) close(sv[1]);
            w->pid = pid;
            w->fd = sv[0];
            int fl = fcntl(w->fd, F_GETFL, 0);
            if (fl >= 0) fcntl(w->fd, F_SETFL, fl | O_NONBLOCK);
            int fdfl = fcntl(w->fd, F_GETFD, 0);
            if (fdfl >= 0) fcntl(w->fd, F_SETFD, fdfl | FD_CLOEXEC);
        } else {
            if (sv[0] >= 0) close(sv[0]);
            if (sv[1] >= 0) close(sv[1]);
            w->pid = -1;
        }
    }
    mcl_free_envp(envp);
    Obj *proc = mcl_new_parent_process(vm, w, bin_path, cargv, aargc);
    for (int i = 0; i < aargc; i++) free(cargv[i]);
    free(cargv);

    w->process_obj = proc;
    Obj *wo = mcl_new_worker_obj(vm, id, idx, proc, 0);
    w->worker_obj = wo;
    if (g_mcl_workers_map) {
        char k[32]; snprintf(k, sizeof(k), "%d", id);
        obj_set(g_mcl_workers_map, k, v_obj(wo));
    }
    if (!spawn_ok || w->pid <= 0) {
        w->exited = 1; w->connected = 0;
        obj_set(wo, "state", v_str("dead"));
        obj_set(proc, "connected", v_bool(0));
        obj_set(proc, "exitCode", v_num(127));
        if (g_mcl_workers_map) {
            char k[32]; snprintf(k, sizeof(k), "%d", id);
            delete_property_value(vm, v_obj(g_mcl_workers_map), k);
        }
    }
    free(bin_path);
    free(exec_path);
    (void)settings_execArgv; (void)settings_args; (void)settings_exec; (void)settings_silent;
    return v_obj(wo);
}

/* ---------- worker prototype method dispatch ---------- */
static Value mcl_worker_method(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    MclWorker *w = mcl_self_for_this(vm, thisv);
    if (!w) {
        vm_throw_named(vm, "TypeError", "Illegal invocation");
        return v_undef();
    }
    if (!strcmp(name, "send")) return mcl_worker_send_common(vm, w, argc, argv);
    if (!strcmp(name, "disconnect")) return mcl_worker_disconnect_common(vm, w);
    if (!strcmp(name, "kill")) return mcl_worker_kill_common(vm, w, argc, argv);
    if (!strcmp(name, "destroy")) {
        if (g_mcl_is_worker) return v_bool(0);
        if (w->exited || w->pid <= 0) return v_bool(0);
        return v_bool(kill(w->pid, SIGKILL) == 0);
    }
    if (!strcmp(name, "isDead")) {
        if (w->exited) return v_bool(1);
        Value sv = w->worker_obj ? get_property(vm, v_obj(w->worker_obj), "state") : v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sv = v_undef(); }
        return v_bool(sv.t == V_STR && sv.u.s && !strcmp(sv.u.s, "dead"));
    }
    if (!strcmp(name, "isConnected")) return v_bool(w->connected && !w->disconnected && !w->exited);
    return v_undef();
}

/* ---------- cluster primary methods ---------- */
static Value mcl_cluster_disconnect(VM *vm, int argc, Value *argv) {
    if (g_mcl_is_worker) return v_undef();
    for (int i = 0; i < g_mcl_worker_count; i++) {
        MclWorker *w = &g_mcl_workers[i];
        if (!w->active || w->exited) continue;
        mcl_worker_disconnect_common(vm, w);
        if (vm_stopped(vm)) return v_undef();
    }
    Value cb = (argc > 0 && value_is_callable_value(argv[0])) ? argv[0] : v_undef();
    if (value_is_callable_value(cb)) {
        g_mcl_disc_cb = cb;
        g_mcl_disc_pending = 1;
    }
    if (mcl_active_count() == 0) mcl_maybe_finish_disconnect(vm);
    return v_undef();
}
static Value mcl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 15001 && mode < 15002) return mcl_worker_method(vm, thisv, argc, argv, name ? name : "");
    if (mode >= 15003 && mode < 15004) {
        Obj *o = obj_new(OBJ_OBJECT);
        o->proto = mcl_worker_proto_get(vm);
        modn_events_obj(vm, v_obj(o), 1);
        obj_set(o, "_eventsCount", v_num(0));
        obj_set(o, "_maxListeners", v_undef());
        obj_set(o, "exitedAfterDisconnect", v_undef());
        obj_set(o, "state", v_str("none"));
        obj_set(o, "id", v_num(0));
        obj_set(o, "process", v_null());
        return v_obj(o);
    }
    if (mode >= 15010 && mode < 15011) {
        if (!strcmp(name, "setupPrimary") || !strcmp(name, "setupMaster")) return mcl_setup_primary(vm, argc, argv);
        if (!strcmp(name, "fork")) return mcl_fork(vm, argc, argv);
        if (!strcmp(name, "disconnect")) return mcl_cluster_disconnect(vm, argc, argv);
        return v_undef();
    }
    if (mode >= 15040 && mode < 15050) {
        if (!strcmp(name, "send") || !strcmp(name, "_send")) {
            MclWorker *w = mcl_self_for_this(vm, thisv);
            if (!w) { vm_throw_named(vm, "TypeError", "Illegal invocation"); return v_undef(); }
            return mcl_worker_send_common(vm, w, argc, argv);
        }
        if (!strcmp(name, "disconnect") || !strcmp(name, "_disconnect")) {
            MclWorker *w = mcl_self_for_this(vm, thisv);
            if (!w) return v_undef();
            return mcl_worker_disconnect_common(vm, w);
        }
        if (!strcmp(name, "kill")) {
            MclWorker *w = mcl_self_for_this(vm, thisv);
            if (!w) return v_bool(0);
            return mcl_worker_kill_common(vm, w, argc, argv);
        }
        return v_undef();
    }
    if (mode >= 15050 && mode < 15051) {
        return modn_events_method(vm, thisv, argc, argv, 0, name ? name : "");
    }
    if (mode >= 15051 && mode < 15052) {
        Value data = modx_fn_data(vm, fn);
        if (data.t == V_OBJ && data.u.o) {
            Value cb = get_property(vm, data, "cb");
            Value err = get_property(vm, data, "err");
            if (!vm_stopped(vm) && value_is_callable_value(cb)) {
                Value args[1] = { err };
                call_value(vm, cb, v_undef(), 1, args);
            }
        }
        return v_undef();
    }
    if (mode >= 15052 && mode < 15053) {
        if (!strcmp(name, "ref") || !strcmp(name, "unref")) return thisv;
        return v_undef();
    }
    if (mode >= 15060 && mode < 15061) {
        if (!strcmp(name, "_getServer")) return v_undef();
        return v_undef();
    }
    return v_undef();
}

/* ---------- net listen hook ---------- */
static void mcl_worker_on_listen(VM *vm, const char *addr, int port, const char *path) {
    if (!g_mcl_is_worker || !g_mcl_self_init || !g_mcl_self.connected) return;
    Obj *a = obj_new(OBJ_OBJECT);
    int is_unix = path && path[0];
    int atype = is_unix ? -1 : (strchr(addr ? addr : "127.0.0.1", ':') ? 6 : 4);
    obj_set(a, "addressType", v_num(atype));
    obj_set(a, "address", v_str(is_unix ? path : (addr && addr[0] ? addr : "127.0.0.1")));
    obj_set(a, "port", v_num(port));
    Value av = v_obj(a);
    if (g_mcl_self.worker_obj) {
        obj_set(g_mcl_self.worker_obj, "state", v_str("listening"));
        mcl_emit(vm, v_obj(g_mcl_self.worker_obj), "listening", 1, &av);
        if (vm_stopped(vm)) return;
    }
    mcl_frame_send(vm, &g_mcl_self, "listening", av);
}

/* ---------- child module setup ---------- */
static void mcl_child_process_setup(VM *vm, Obj *proc) {
    modn_events_obj(vm, v_obj(proc), 1);
    obj_set(proc, "connected", v_bool(1));
    Obj *ch = obj_new(OBJ_OBJECT);
    modn_events_obj(vm, v_obj(ch), 1);
    mcl_events_enum(vm, ch);
    modn_def(ch, "ref", 15052);
    modn_def(ch, "unref", 15052);
    obj_set(proc, "channel", v_obj(ch));
    modn_def(proc, "send", 15042);
    modn_def(proc, "disconnect", 15043);
    mcl_child_event_methods(vm, proc);
    proc->helper_items = v_num(-1);
    mcl_events_enum(vm, proc);
    /* remove internal transport variables from the JS env view */
    Value envv = get_property(vm, v_obj(proc), "env");
    if (!vm_stopped(vm) && envv.t == V_OBJ && envv.u.o) {
        delete_property_value(vm, envv, "CJSC_CLUSTER_ID");
        delete_property_value(vm, envv, "CJSC_CLUSTER_FD");
        delete_property_value(vm, envv, "CJSC_CLUSTER_REUSEPORT");
    }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
}
static Obj *mcl_base_emitter_obj(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    Value ev = mod_node_builtin_exports(vm, "events");
    Obj *eep = vm->object_proto;
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (ee.t == V_OBJ && ee.u.o) {
            Value ep = get_property(vm, ee, "prototype");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (ep.t == V_OBJ && ep.u.o) eep = ep.u.o;
        }
    }
    m->proto = eep;
    modn_events_obj(vm, v_obj(m), 1);
    obj_set(m, "_eventsCount", v_num(0));
    obj_set(m, "_maxListeners", v_undef());
    mcl_events_enum(vm, m);
    return m;
}
static Obj *mcl_make_module(VM *vm) {
    g_mcl_vm = vm;
    const char *idenv = getenv("CJSC_CLUSTER_ID");
    const char *fdenv = getenv("CJSC_CLUSTER_FD");
    g_mcl_is_worker = (idenv && *idenv && fdenv && *fdenv) ? 1 : 0;
    Obj *m = mcl_base_emitter_obj(vm);
    g_mcl_cluster_obj = m;
    Obj *wproto = mcl_worker_proto_get(vm);
    Value ctor = g_mcl_worker_ctor;
    (void)wproto;
    if (g_mcl_is_worker) {
        int wid = atoi(idenv);
        int fd = atoi(fdenv);
        memset(&g_mcl_self, 0, sizeof(g_mcl_self));
        g_mcl_self.id = wid;
        g_mcl_self.fd = fd;
        g_mcl_self.connected = 1;
        g_mcl_self.active = 1;
        g_mcl_self.buf_init_done = 1;
        buf_init(&g_mcl_self.out);
        buf_init(&g_mcl_self.in);
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        int fdfl = fcntl(fd, F_GETFD, 0);
        if (fdfl >= 0) fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC);
        Value pv = env_get_checked(vm->global, "process", 0);
        Obj *proc = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : obj_new(OBJ_OBJECT);
        mcl_child_process_setup(vm, proc);
        g_mcl_self.process_obj = proc;
        Obj *wo = mcl_new_worker_obj(vm, wid, -1, proc, 1);
        g_mcl_self.worker_obj = wo;
        g_mcl_self_init = 1;
        mcl_frame_simple(&g_mcl_self, "online");
        obj_set(m, "isWorker", v_bool(1));
        obj_set(m, "isMaster", v_bool(0));
        obj_set(m, "isPrimary", v_bool(0));
        obj_set(m, "worker", v_obj(wo));
        obj_set(m, "Worker", ctor);
        modn_def(m, "_setupWorker", 15060);
        modn_def(m, "_getServer", 15060);
    } else {
        g_mcl_workers_map = obj_new(OBJ_OBJECT);
        g_mcl_settings_obj = obj_new(OBJ_OBJECT);
        obj_set(m, "isWorker", v_bool(0));
        obj_set(m, "isMaster", v_bool(1));
        obj_set(m, "isPrimary", v_bool(1));
        obj_set(m, "Worker", ctor);
        obj_set(m, "workers", v_obj(g_mcl_workers_map));
        obj_set(m, "settings", v_obj(g_mcl_settings_obj));
        obj_set(m, "SCHED_NONE", v_num(1));
        obj_set(m, "SCHED_RR", v_num(2));
        obj_set(m, "schedulingPolicy", v_num(2));
        Value sp = modn_new_fn("setupPrimary", 15010);
        obj_set(m, "setupPrimary", sp);
        obj_set(m, "setupMaster", sp);
        modn_def(m, "fork", 15010);
        modn_def(m, "disconnect", 15010);
    }
    return m;
}
