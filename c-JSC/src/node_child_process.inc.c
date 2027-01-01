/* c-JSC Node compatibility: child_process (pure C99/POSIX). */
typedef struct ModcOpts {
    char *cwd;
    int has_env;
    Value envv;
    int shell;
    char *shellpath;
    unsigned char *input;
    size_t input_len;
    int timeout_ms;
    int maxbuf;
    int kill_sig;
    int enc;
    int stdio[3]; /* 0 pipe, 1 ignore, 2 inherit */
} ModcOpts;

typedef struct ModcRes {
    Buf out, err;
    int pid;
    int status;          /* -1 when signaled/not exited */
    int signaled;
    int sig;
    int spawn_err;       /* errno from fork/exec failure */
    int timed_out;
    int maxbuf_err;
} ModcRes;

typedef struct ModcArgv {
    char **v;
    int n;
    int cap;
} ModcArgv;

static void modc_argv_free(ModcArgv *a) {
    if (!a) return;
    for (int i = 0; i < a->n; i++) free(a->v[i]);
    free(a->v);
    a->v = NULL; a->n = a->cap = 0;
}
static void modc_argv_push(ModcArgv *a, const char *s) {
    if (a->n + 2 >= a->cap) { a->cap = a->cap ? a->cap * 2 : 8; a->v = (char **)xrealloc(a->v, sizeof(char *) * (size_t)a->cap); }
    a->v[a->n++] = xstrdup(s ? s : "");
    a->v[a->n] = NULL;
}
static void modc_opts_init(ModcOpts *o) {
    memset(o, 0, sizeof(*o));
    o->maxbuf = 1024 * 1024;
    o->kill_sig = SIGTERM;
    o->enc = 0;
    o->stdio[0] = o->stdio[1] = o->stdio[2] = 0;
}
static void modc_opts_free(ModcOpts *o) {
    free(o->cwd); free(o->shellpath); free(o->input);
    o->cwd = NULL; o->shellpath = NULL; o->input = NULL;
}
static int modc_sig_from_name(const char *s) {
    if (!s) return SIGTERM;
    if (!strcmp(s, "SIGKILL") || !strcmp(s, "KILL")) return SIGKILL;
    if (!strcmp(s, "SIGTERM") || !strcmp(s, "TERM")) return SIGTERM;
    if (!strcmp(s, "SIGINT") || !strcmp(s, "INT")) return SIGINT;
    if (!strcmp(s, "SIGHUP") || !strcmp(s, "HUP")) return SIGHUP;
    if (!strcmp(s, "SIGQUIT") || !strcmp(s, "QUIT")) return SIGQUIT;
    return SIGTERM;
}
static const char *modc_sig_name(int sig) {
    switch (sig) {
        case SIGHUP: return "SIGHUP"; case SIGINT: return "SIGINT"; case SIGQUIT: return "SIGQUIT";
        case SIGKILL: return "SIGKILL"; case SIGTERM: return "SIGTERM"; case SIGSEGV: return "SIGSEGV";
        case SIGPIPE: return "SIGPIPE"; case SIGABRT: return "SIGABRT"; case SIGALRM: return "SIGALRM";
        case SIGBUS: return "SIGBUS"; case SIGCHLD: return "SIGCHLD"; case SIGSTOP: return "SIGSTOP";
        case SIGTSTP: return "SIGTSTP"; case SIGCONT: return "SIGCONT";
#ifdef SIGUSR1
        case SIGUSR1: return "SIGUSR1";
#endif
#ifdef SIGUSR2
        case SIGUSR2: return "SIGUSR2";
#endif
        default: return "SIGTERM";
    }
}
static int modc_stdio_kind(VM *vm, Value v) {
    if (v.t == V_STR && v.u.s) {
        if (!strcmp(v.u.s, "ignore")) return 1;
        if (!strcmp(v.u.s, "inherit")) return 2;
        return 0;
    }
    return 0;
}
static void modc_parse_opts(VM *vm, Value opts, ModcOpts *o, int default_utf8) {
    o->enc = default_utf8 ? MODB_ENC_UTF8 : 0;
    if (opts.t != V_OBJ || !opts.u.o) return;
    Value v;
    v = get_property(vm, opts, "cwd");
    if (!vm_stopped(vm) && v.t != V_UNDEF && v.t != V_NULL) { Value s = value_to_string(vm, v); if (!vm_stopped(vm)) { free(o->cwd); o->cwd = value_to_cstring(vm, s); } }
    if (vm_stopped(vm)) return;
    v = get_property(vm, opts, "env");
    if (!vm_stopped(vm) && v.t == V_OBJ && v.u.o) { o->has_env = 1; o->envv = v; }
    v = get_property(vm, opts, "shell");
    if (!vm_stopped(vm)) {
        if (v.t == V_BOOL) { o->shell = v.u.b ? 1 : 0; }
        else if (v.t == V_STR && v.u.s && *v.u.s) { o->shell = 1; free(o->shellpath); o->shellpath = xstrdup(v.u.s); }
        else if (v.t == V_NUM && v.u.n != 0) o->shell = 1;
    }
    v = get_property(vm, opts, "timeout");
    if (!vm_stopped(vm) && v.t == V_NUM && v.u.n > 0) o->timeout_ms = (int)v.u.n;
    v = get_property(vm, opts, "maxBuffer");
    if (!vm_stopped(vm) && v.t == V_NUM && v.u.n > 0) o->maxbuf = (int)v.u.n;
    v = get_property(vm, opts, "killSignal");
    if (!vm_stopped(vm) && v.t == V_STR && v.u.s) o->kill_sig = modc_sig_from_name(v.u.s);
    v = get_property(vm, opts, "encoding");
    if (!vm_stopped(vm) && v.t == V_STR && v.u.s && *v.u.s) {
        if (!strcmp(v.u.s, "buffer")) o->enc = 0;
        else { int id = modb_enc_id(v.u.s); if (id) o->enc = id; }
    }
    if (vm_stopped(vm)) return;
    v = get_property(vm, opts, "input");
    if (!vm_stopped(vm) && v.t != V_UNDEF && v.t != V_NULL) {
        Buf b; buf_init(&b);
        if (v.t == V_STR) {
            Value s = value_to_string(vm, v);
            if (!vm_stopped(vm)) { char *cs = value_to_cstring(vm, s); modb_enc_str(cs ? cs : "", MODB_ENC_UTF8, &b); free(cs); }
        } else if (v.t == V_OBJ && v.u.o) {
            unsigned char *p = NULL; int n = 0;
            if (modb_get_ta_bytes(vm, v, &p, &n)) { if (n > 0) buf_append_n(&b, (const char *)p, (size_t)n); free(p); }
            else if (v.u.o->type == OBJ_ARRAY) { Value bv = modb_from_value(vm, v, 0, NULL); if (!vm_stopped(vm) && bv.t == V_OBJ) { p = NULL; n = 0; if (modb_get_ta_bytes(vm, bv, &p, &n)) { if (n > 0) buf_append_n(&b, (const char *)p, (size_t)n); free(p); } } }
        }
        if (!vm_stopped(vm)) { o->input_len = b.len; o->input = (unsigned char *)buf_take(&b); }
        else free(b.data);
    }
    if (vm_stopped(vm)) return;
    v = get_property(vm, opts, "stdio");
    if (!vm_stopped(vm) && (v.t == V_STR || (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY))) {
        if (v.t == V_STR) {
            int k = modc_stdio_kind(vm, v);
            o->stdio[0] = o->stdio[1] = o->stdio[2] = k;
        } else {
            for (int i = 0; i < 3 && i < v.u.o->len; i++) {
                Value it = v.u.o->items[i];
                if (it.t == V_STR) o->stdio[i] = modc_stdio_kind(vm, it);
            }
        }
    }
}
static char **modc_build_envp(VM *vm, ModcOpts *o) {
    if (!o->has_env) return NULL;
    Obj *eo = o->envv.u.o;
    int cap = 16, n = 0;
    char **envp = (char **)xmalloc(sizeof(char *) * (size_t)cap);
    envp[0] = NULL;
    if (!eo) return envp;
    for (Prop *pr = eo->props; pr; pr = pr->next) {
        if (!pr->key || !*pr->key || pr->accessor || pr->key[0] == '\001' || !strncmp(pr->key, "Symbol.", 7)) continue;
        Value vv = get_property(vm, o->envv, pr->key);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
        if (vv.t == V_UNDEF) continue;
        Value sv = value_to_string(vm, vv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); continue; }
        char *vs = value_to_cstring(vm, sv);
        if (!vs) continue;
        size_t need = strlen(pr->key) + strlen(vs) + 2;
        char *entry = (char *)xmalloc(need);
        snprintf(entry, need, "%s=%s", pr->key, vs);
        free(vs);
        if (n + 2 >= cap) { cap *= 2; envp = (char **)xrealloc(envp, sizeof(char *) * (size_t)cap); }
        envp[n++] = entry; envp[n] = NULL;
    }
    return envp;
}
static void modc_free_envp(char **envp) {
    if (!envp) return;
    for (int i = 0; envp[i]; i++) free(envp[i]);
    free(envp);
}
static void modc_set_nonblock(int fd) {
    if (fd < 0) return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}
static double modc_monotonic_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
/* Execute argv (argv[0] is the executable); returns 0 on successful spawn (even non-zero exit). */
static void modc_run_child(VM *vm, char **argv, ModcOpts *o, ModcRes *r) {
    memset(r, 0, sizeof(*r));
    buf_init(&r->out); buf_init(&r->err);
    r->pid = 0; r->status = -1;
    char **envp = modc_build_envp(vm, o);
    int inpipe[2] = {-1,-1}, outpipe[2] = {-1,-1}, errpipe[2] = {-1,-1}, epipe[2] = {-1,-1};
    int need_in = o->stdio[0] == 0;
    int want_out = o->stdio[1] == 0;
    int want_err = o->stdio[2] == 0;
    if (need_in && pipe(inpipe) != 0) { r->spawn_err = errno; modc_free_envp(envp); return; }
    if (want_out && pipe(outpipe) != 0) { r->spawn_err = errno; modc_free_envp(envp); return; }
    if (want_err && pipe(errpipe) != 0) { r->spawn_err = errno; modc_free_envp(envp); return; }
    if (pipe(epipe) != 0) { r->spawn_err = errno; modc_free_envp(envp); return; }
    fcntl(epipe[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid < 0) {
        r->spawn_err = errno;
        modc_free_envp(envp);
        return;
    }
    if (pid == 0) {
        int err = 0;
        if (o->cwd && chdir(o->cwd) != 0) err = errno;
        if (!err) {
            if (o->stdio[0] == 1) { int fd = open("/dev/null", O_RDONLY); if (fd >= 0) { dup2(fd, 0); if (fd > 2) close(fd); } }
            else if (o->stdio[0] == 0 && inpipe[0] >= 0) dup2(inpipe[0], 0);
            if (o->stdio[1] == 1) { int fd = open("/dev/null", O_WRONLY); if (fd >= 0) { dup2(fd, 1); if (fd > 2) close(fd); } }
            else if (o->stdio[1] == 0 && outpipe[1] >= 0) dup2(outpipe[1], 1);
            if (o->stdio[2] == 1) { int fd = open("/dev/null", O_WRONLY); if (fd >= 0) { dup2(fd, 2); if (fd > 2) close(fd); } }
            else if (o->stdio[2] == 0 && errpipe[1] >= 0) dup2(errpipe[1], 2);
        }
        if (inpipe[0] >= 0) close(inpipe[0]);
        if (inpipe[1] >= 0) close(inpipe[1]);
        if (outpipe[0] >= 0) close(outpipe[0]);
        if (outpipe[1] >= 0) close(outpipe[1]);
        if (errpipe[0] >= 0) close(errpipe[0]);
        if (errpipe[1] >= 0) close(errpipe[1]);
        if (!err) {
            if (envp) execvpe(argv[0], argv, envp);
            else execvp(argv[0], argv);
            err = errno ? errno : ENOENT;
        }
        ssize_t wr = write(epipe[1], &err, sizeof(err)); (void)wr;
        _exit(127);
    }
    r->pid = (int)pid;
    if (inpipe[0] >= 0) close(inpipe[0]);
    if (outpipe[1] >= 0) close(outpipe[1]);
    if (errpipe[1] >= 0) close(errpipe[1]);
    close(epipe[1]);
    int in_fd = inpipe[1];
    if (in_fd >= 0) {
        if (o->input_len == 0) { close(in_fd); in_fd = -1; }
        else { modc_set_nonblock(in_fd); }
    }
    int out_fd = want_out ? outpipe[0] : -1;
    int err_fd = want_err ? errpipe[0] : -1;
    if (out_fd >= 0) modc_set_nonblock(out_fd);
    if (err_fd >= 0) modc_set_nonblock(err_fd);
    int efd = epipe[0];
    modc_set_nonblock(efd);
    size_t in_off = 0;
    int child_done = 0, wstatus = 0, killed = 0;
    double start = modc_monotonic_ms(), kill2_at = 0;
    char buf[8192];
    while (!child_done || in_fd >= 0 || out_fd >= 0 || err_fd >= 0 || efd >= 0) {
        int timeout_left = 1000000;
        double now = modc_monotonic_ms();
        if (o->timeout_ms > 0 && !r->timed_out) {
            double left = (double)o->timeout_ms - (now - start);
            if (left <= 0) {
                r->timed_out = 1;
                if (!killed && r->pid > 0) { kill(r->pid, o->kill_sig); killed = 1; kill2_at = now + 200.0; }
            } else timeout_left = (int)left;
        }
        if (r->timed_out && killed && kill2_at > 0 && now >= kill2_at && !child_done) {
            kill(r->pid, SIGKILL); kill2_at = 0;
        }
        struct pollfd pfds[4]; int mapfd[4]; int pn = 0;
        if (in_fd >= 0) { pfds[pn].fd = in_fd; pfds[pn].events = POLLOUT; mapfd[pn++] = 0; }
        if (out_fd >= 0) { pfds[pn].fd = out_fd; pfds[pn].events = POLLIN; mapfd[pn++] = 1; }
        if (err_fd >= 0) { pfds[pn].fd = err_fd; pfds[pn].events = POLLIN; mapfd[pn++] = 2; }
        if (efd >= 0) { pfds[pn].fd = efd; pfds[pn].events = POLLIN; mapfd[pn++] = 3; }
        int waitms = 20;
        if (timeout_left < waitms) waitms = timeout_left > 0 ? timeout_left : 0;
        if (o->timeout_ms <= 0) waitms = 20;
        if (pn > 0) poll(pfds, (nfds_t)pn, waitms);
        else { struct timespec ts = {0, 5000000}; nanosleep(&ts, NULL); }
        for (int i = 0; i < pn; i++) {
            short re = pfds[i].revents;
            if (!re) continue;
            int kind = mapfd[i];
            if (kind == 0 && in_fd >= 0 && (re & (POLLOUT | POLLERR | POLLHUP))) {
                ssize_t wr = write(in_fd, o->input + in_off, o->input_len - in_off);
                if (wr > 0) in_off += (size_t)wr;
                if (wr < 0 && errno != EAGAIN && errno != EWOULDBLOCK) { close(in_fd); in_fd = -1; }
                else if (in_off >= o->input_len) { close(in_fd); in_fd = -1; }
            } else if (kind == 1 && out_fd >= 0 && (re & (POLLIN | POLLHUP | POLLERR))) {
                ssize_t rd = read(out_fd, buf, sizeof(buf));
                if (rd > 0) {
                    if ((int)(r->out.len + (size_t)rd) > o->maxbuf) { r->maxbuf_err = 1; int take = o->maxbuf - (int)r->out.len; if (take > 0) buf_append_n(&r->out, buf, (size_t)take); if (!killed && r->pid > 0) { kill(r->pid, SIGKILL); killed = 1; } }
                    else buf_append_n(&r->out, buf, (size_t)rd);
                } else if (rd == 0 || (rd < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) { close(out_fd); out_fd = -1; }
            } else if (kind == 2 && err_fd >= 0 && (re & (POLLIN | POLLHUP | POLLERR))) {
                ssize_t rd = read(err_fd, buf, sizeof(buf));
                if (rd > 0) {
                    if ((int)(r->err.len + (size_t)rd) > o->maxbuf) { r->maxbuf_err = 1; int take = o->maxbuf - (int)r->err.len; if (take > 0) buf_append_n(&r->err, buf, (size_t)take); if (!killed && r->pid > 0) { kill(r->pid, SIGKILL); killed = 1; } }
                    else buf_append_n(&r->err, buf, (size_t)rd);
                } else if (rd == 0 || (rd < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) { close(err_fd); err_fd = -1; }
            } else if (kind == 3 && efd >= 0 && (re & (POLLIN | POLLHUP | POLLERR))) {
                int er = 0; ssize_t rd = read(efd, &er, sizeof(er));
                if (rd == (ssize_t)sizeof(er)) r->spawn_err = er ? er : ENOENT;
                close(efd); efd = -1;
            }
        }
        if (r->timed_out && !killed && r->pid > 0) { kill(r->pid, o->kill_sig); killed = 1; kill2_at = modc_monotonic_ms() + 200.0; }
        if (!child_done) {
            pid_t w = waitpid(pid, &wstatus, WNOHANG);
            if (w == pid) child_done = 1;
        }
    }
    if (!child_done) {
        pid_t w = waitpid(pid, &wstatus, 0);
        if (w != pid) wstatus = 0;
    }
    if (r->spawn_err) { r->status = -1; r->signaled = 0; }
    else if (WIFEXITED(wstatus)) { r->status = WEXITSTATUS(wstatus); }
    else if (WIFSIGNALED(wstatus)) { r->signaled = 1; r->sig = WTERMSIG(wstatus); r->status = -1; }
    if (in_fd >= 0) close(in_fd);
    if (out_fd >= 0) close(out_fd);
    if (err_fd >= 0) close(err_fd);
    if (efd >= 0) close(efd);
    modc_free_envp(envp);
    (void)vm;
}
static Value modc_buf_bytes(VM *vm, const char *p, int n) {
    Value out = modb_alloc_raw(vm, n);
    Obj *o = out.t == V_OBJ ? out.u.o : NULL;
    if (o) for (int i = 0; i < n; i++) modb_byte_set(o, i, (unsigned char)p[i]);
    return out;
}
static Value modc_buf_value(VM *vm, Buf *b, int enc) {
    if (!enc) return modc_buf_bytes(vm, b && b->data ? b->data : "", b ? (int)b->len : 0);
    Buf out; buf_init(&out);
    modb_dec_bytes((const unsigned char *)(b && b->data ? b->data : ""), b ? (int)b->len : 0, enc, &out);
    char *s = buf_take(&out);
    Value v = v_str(s ? s : "");
    free(s);
    return v;
}
static Value modc_make_error(VM *vm, ModcRes *r, const char *file, const char *syscall_name, ModcOpts *o) {
    char msg[2048]; msg[0] = 0;
    const char *code = NULL;
    int has_err = 0;
    if (r->spawn_err) {
        code = modn_err_code(r->spawn_err);
        snprintf(msg, sizeof(msg), "%s %s %s", syscall_name ? syscall_name : "spawn", file ? file : "", code);
        has_err = 1;
    } else if (r->timed_out) {
        code = "ETIMEDOUT";
        snprintf(msg, sizeof(msg), "%s %s ETIMEDOUT", syscall_name ? syscall_name : "spawn", file ? file : "");
        has_err = 1;
    } else if (r->maxbuf_err) {
        code = "ENOBUFS";
        snprintf(msg, sizeof(msg), "%s %s ENOBUFS", syscall_name ? syscall_name : "spawn", file ? file : "");
        has_err = 1;
    }
    if (!has_err) return v_undef();
    Value e = modx_make_error(vm, "Error", msg, code);
    if (e.t == V_OBJ && e.u.o) {
        if (r->spawn_err) obj_set(e.u.o, "errno", v_num(-r->spawn_err));
        obj_set(e.u.o, "syscall", v_str(syscall_name ? syscall_name : "spawn"));
        if (file) obj_set(e.u.o, "path", v_str(file));
        if (r->spawn_err && strcmp(code, "ENOENT") == 0) obj_set(e.u.o, "spawnargs", v_obj(obj_new(OBJ_ARRAY)));
        if (r->timed_out) obj_set(e.u.o, "killed", v_bool(1));
        if (r->maxbuf_err) obj_set(e.u.o, "killed", v_bool(1));
    }
    (void)o;
    return e;
}
static Value modc_result_value(VM *vm, ModcRes *r, ModcOpts *o, const char *file) {
    Obj *res = obj_new(OBJ_OBJECT);
    Value ov = o->stdio[1] != 0 ? v_null() : modc_buf_value(vm, &r->out, o->enc);
    Value ev = o->stdio[2] != 0 ? v_null() : modc_buf_value(vm, &r->err, o->enc);
    obj_set(res, "pid", v_num(r->pid));
    if (r->spawn_err) {
        obj_set(res, "output", v_null());
        obj_set(res, "stdout", v_undef());
        obj_set(res, "stderr", v_undef());
    } else {
        Obj *output = obj_new(OBJ_ARRAY);
        array_push_raw(output, v_null()); array_push_raw(output, ov); array_push_raw(output, ev);
        obj_set(res, "output", v_obj(output));
        obj_set(res, "stdout", ov);
        obj_set(res, "stderr", ev);
    }
    if (r->spawn_err || r->timed_out || r->maxbuf_err || r->status < 0) obj_set(res, "status", v_null());
    else obj_set(res, "status", v_num(r->status));
    if (r->signaled) obj_set(res, "signal", v_str(modc_sig_name(r->sig)));
    else if (r->timed_out) obj_set(res, "signal", v_str(modc_sig_name(o->kill_sig)));
    else obj_set(res, "signal", v_null());
    Value errv = modc_make_error(vm, r, file, "spawnSync", o);
    obj_set(res, "error", errv);
    return v_obj(res);
}
/* Build exec argv from command, JS args array, and options. */
static void modc_build_exec_argv(VM *vm, const char *command, Value argsv, ModcOpts *o, ModcArgv *out) {
    ModcArgv args; memset(&args, 0, sizeof(args));
    if (argsv.t == V_OBJ && argsv.u.o && argsv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < argsv.u.o->len; i++) {
            Value sv = value_to_string(vm, argsv.u.o->items[i]);
            if (vm_stopped(vm)) break;
            char *cs = value_to_cstring(vm, sv);
            modc_argv_push(&args, cs ? cs : "");
            free(cs);
        }
    }
    if (o->shell) {
        const char *sh = o->shellpath && *o->shellpath ? o->shellpath : "/bin/sh";
        char *line = NULL;
        if (args.n == 0) line = xstrdup(command ? command : "");
        else {
            Buf b; buf_init(&b);
            if (command) buf_append(&b, command);
            for (int i = 0; i < args.n; i++) { buf_putc(&b, ' '); buf_append(&b, args.v[i]); }
            line = buf_take(&b);
        }
        modc_argv_push(out, sh);
        modc_argv_push(out, "-c");
        modc_argv_push(out, line ? line : "");
        free(line);
        modc_argv_free(&args);
    } else {
        modc_argv_push(out, command ? command : "");
        for (int i = 0; i < args.n; i++) modc_argv_push(out, args.v[i]);
        modc_argv_free(&args);
    }
}
static int modc_parse_args_and_opts(VM *vm, int argc, Value *argv, int arg_start, Value *argsv, Value *optsv) {
    *argsv = v_undef(); *optsv = v_undef();
    int i = arg_start;
    while (i < argc) {
        Value a = argv[i++];
        if (a.t == V_UNDEF || a.t == V_NULL) continue;
        if (a.t == V_OBJ && a.u.o && a.u.o->type == OBJ_ARRAY && argsv->t == V_UNDEF) { *argsv = a; continue; }
        if (a.t == V_OBJ && a.u.o && optsv->t == V_UNDEF) { *optsv = a; break; }
    }
    (void)vm;
    return 0;
}
static Value modc_spawn_sync(VM *vm, int argc, Value *argv) {
    if (argc < 1) { vm_throw_type(vm, "The \"file\" argument must be of type string"); return v_undef(); }
    Value cv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    char *command = value_to_cstring(vm, cv);
    Value argsv, optsv; modc_parse_args_and_opts(vm, argc, argv, 1, &argsv, &optsv);
    ModcOpts o; modc_opts_init(&o); modc_parse_opts(vm, optsv, &o, 0);
    if (vm_stopped(vm)) { free(command); modc_opts_free(&o); return v_undef(); }
    ModcArgv ex; memset(&ex, 0, sizeof(ex));
    modc_build_exec_argv(vm, command ? command : "", argsv, &o, &ex);
    ModcRes r;
    if (vm_stopped(vm)) { free(command); modc_opts_free(&o); modc_argv_free(&ex); return v_undef(); }
    modc_run_child(vm, ex.v, &o, &r);
    Value res = modc_result_value(vm, &r, &o, ex.n > 0 ? ex.v[0] : command);
    free(r.out.data); free(r.err.data);
    modc_argv_free(&ex); modc_opts_free(&o); free(command);
    return res;
}
static Value modc_throw_from_result(VM *vm, ModcRes *r, ModcOpts *o, const char *command, ModcArgv *ex) {
    Value errv = modc_make_error(vm, r, ex->n > 0 ? ex->v[0] : command, "spawnSync", o);
    if (errv.t == V_UNDEF || errv.t != V_OBJ || !errv.u.o) {
        char msg[2048];
        Buf eb = r->err;
        int nul = eb.len < 500 ? (int)eb.len : 500;
        char *ehead = (char *)xmalloc((size_t)nul + 1);
        if (nul > 0) memcpy(ehead, eb.data, (size_t)nul);
        ehead[nul] = 0;
        snprintf(msg, sizeof(msg), "Command failed: %s%s%s", command ? command : "", nul ? "\n" : "", ehead);
        free(ehead);
        errv = modx_make_error(vm, "Error", msg, NULL);
    }
    Obj *eo = errv.u.o;
    if (r->signaled) {
        obj_set(eo, "signal", v_str(modc_sig_name(r->sig)));
        if (eo) obj_set(eo, "code", v_str(modc_sig_name(r->sig)));
        obj_set(eo, "status", v_null());
    } else if (r->status >= 0) {
        obj_set(eo, "status", v_num(r->status));
        obj_set(eo, "signal", v_null());
    } else {
        obj_set(eo, "status", v_null());
        obj_set(eo, "signal", v_null());
    }
    obj_set(eo, "pid", v_num(r->pid));
    obj_set(eo, "killed", v_bool(r->timed_out || r->maxbuf_err));
    Value ov = o->stdio[1] != 0 ? v_null() : modc_buf_value(vm, &r->out, o->enc);
    Value ev = o->stdio[2] != 0 ? v_null() : modc_buf_value(vm, &r->err, o->enc);
    Obj *outarr = obj_new(OBJ_ARRAY); array_push_raw(outarr, ov); array_push_raw(outarr, ev);
    obj_set(eo, "output", v_obj(outarr));
    obj_set(eo, "stdout", ov);
    obj_set(eo, "stderr", ev);
    vm->thrown = errv; vm->throwing = 1;
    return v_undef();
}
static Value modc_exec_file_sync(VM *vm, int argc, Value *argv, int is_exec) {
    if (argc < 1) { vm_throw_type(vm, "The \"file\" argument must be of type string"); return v_undef(); }
    Value cv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    char *command = value_to_cstring(vm, cv);
    Value argsv = v_undef(), optsv = v_undef();
    if (is_exec) {
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) optsv = argv[1];
        else if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) { /* non-object options ignored */ }
    } else {
        modc_parse_args_and_opts(vm, argc, argv, 1, &argsv, &optsv);
    }
    ModcOpts o; modc_opts_init(&o); modc_parse_opts(vm, optsv, &o, 0);
    if (is_exec) {
        if (!optsv.t || optsv.t == V_UNDEF) o.shell = 1;
        else if (!o.shell && o.shellpath == NULL) {
            Value sv = get_property(vm, optsv, "shell");
            if (!vm_stopped(vm) && (sv.t == V_UNDEF || sv.t == V_NULL)) o.shell = 1;
        }
    }
    if (vm_stopped(vm)) { free(command); modc_opts_free(&o); return v_undef(); }
    ModcArgv ex; memset(&ex, 0, sizeof(ex));
    modc_build_exec_argv(vm, command ? command : "", argsv, &o, &ex);
    ModcRes r; modc_run_child(vm, ex.v, &o, &r);
    int bad = r.spawn_err || r.timed_out || r.maxbuf_err || r.signaled || r.status != 0;
    if (bad) {
        Value outv = o.stdio[1] != 0 ? v_null() : modc_buf_value(vm, &r.out, o.enc);
        Value errv = o.stdio[2] != 0 ? v_null() : modc_buf_value(vm, &r.err, o.enc);
        Value ev = modc_throw_from_result(vm, &r, &o, command, &ex);
        (void)outv; (void)errv; (void)ev;
        free(r.out.data); free(r.err.data); modc_argv_free(&ex); modc_opts_free(&o); free(command);
        return v_undef();
    }
    Value out = o.stdio[1] != 0 ? v_null() : modc_buf_value(vm, &r.out, o.enc);
    free(r.out.data); free(r.err.data); modc_argv_free(&ex); modc_opts_free(&o); free(command);
    return out;
}
/* ---------- stream/ChildProcess object helpers ---------- */
static Value modc_make_readable(VM *vm, Buf *b) {
    Value sm = mod_node_builtin_exports(vm, "stream");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value rc = get_property(vm, sm, "Readable");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value r = construct_value(vm, rc, 0, NULL, rc);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Value push = get_property(vm, r, "push");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return r; }
    if (b && b->len > 0) {
        Value chunk = modc_buf_bytes(vm, b->data, (int)b->len);
        call_value(vm, push, r, 1, &chunk);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    Value nul = v_null();
    if (!vm_stopped(vm)) call_value(vm, push, r, 1, &nul);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    return r;
}
static Value modc_writable_noop_write(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    for (int i = argc - 1; i >= 0; i--) {
        if (value_is_callable_value(argv[i])) {
            Value err = v_null();
            Value args[2]; args[0] = err; args[1] = (i > 0 ? argv[i - 1] : v_undef());
            call_value(vm, argv[i], v_undef(), 1, args);
            return v_undef();
        }
    }
    return v_undef();
}
static Value modc_make_writable(VM *vm) {
    Value sm = mod_node_builtin_exports(vm, "stream");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value wc = get_property(vm, sm, "Writable");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    Obj *opts = obj_new(OBJ_OBJECT);
    obj_set(opts, "write", modx_fn(vm, "stdinWrite", 11051, v_undef()));
    Value ov = v_obj(opts);
    Value w = construct_value(vm, wc, 1, &ov, wc);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    return w;
}
static Obj *modc_child_proto(VM *vm);
static Value modc_make_child(VM *vm, ModcRes *r, ModcOpts *o, const char *file, ModcArgv *ex, Value completion_cb, int is_exec, const char *exec_cmdline) {
    Obj *cp = obj_new(OBJ_OBJECT);
    Value cpv = v_obj(cp);
    cp->proto = modc_child_proto(vm);
    modn_events_obj(vm, cpv, 1);
    obj_set(cp, "pid", v_num(r->pid));
    obj_set(cp, "spawnfile", v_str(file ? file : ""));
    Obj *spa = obj_new(OBJ_ARRAY);
    if (ex) for (int i = 0; i < ex->n; i++) array_push_raw(spa, v_str(ex->v[i]));
    obj_set(cp, "spawnargs", v_obj(spa));
    obj_set(cp, "exitCode", r->status >= 0 && !r->spawn_err ? v_num(r->status) : v_null());
    obj_set(cp, "signalCode", r->signaled ? v_str(modc_sig_name(r->sig)) : v_null());
    obj_set(cp, "killed", v_bool(r->timed_out || r->maxbuf_err));
    obj_set(cp, "connected", v_bool(0));
    obj_set(cp, "stdin", o->stdio[0] != 0 ? v_null() : modc_make_writable(vm));
    obj_set(cp, "stdout", o->stdio[1] != 0 ? v_null() : modc_make_readable(vm, &r->out));
    obj_set(cp, "stderr", o->stdio[2] != 0 ? v_null() : modc_make_readable(vm, &r->err));
    Obj *stda = obj_new(OBJ_ARRAY);
    Value inv = get_property(vm, cpv, "stdin"), outv = get_property(vm, cpv, "stdout"), errv = get_property(vm, cpv, "stderr");
    array_push_raw(stda, inv); array_push_raw(stda, outv); array_push_raw(stda, errv);
    obj_set(cp, "stdio", v_obj(stda));
    obj_set(cp, "\001status", r->status >= 0 ? v_num(r->status) : v_null());
    obj_set(cp, "\001signal", r->signaled ? v_str(modc_sig_name(r->sig)) : (r->timed_out ? v_str(modc_sig_name(o->kill_sig)) : v_null()));
    obj_set(cp, "\001spawn_err", v_num(r->spawn_err));
    obj_set(cp, "\001timedout", v_bool(r->timed_out));
    obj_set(cp, "\001maxbuf", v_bool(r->maxbuf_err));
    obj_set(cp, "\001file", v_str(file ? file : ""));
    obj_set(cp, "\001cmd", v_str(exec_cmdline ? exec_cmdline : (file ? file : "")));
    obj_set(cp, "\001deferred", v_bool(0));
    if (value_is_callable_value(completion_cb)) {
        obj_set(cp, "\001completion", completion_cb);
        obj_set(cp, "\001is_exec", v_bool(is_exec));
        obj_set(cp, "\001stdout_v", o->stdio[1] != 0 ? v_null() : modc_buf_value(vm, &r->out, o->enc));
        obj_set(cp, "\001stderr_v", o->stdio[2] != 0 ? v_null() : modc_buf_value(vm, &r->err, o->enc));
    }
    return cpv;
}
static void modc_schedule_finish(VM *vm, Value cpv) {
    task_push_fn(vm, modx_fn(vm, "cpFinish", 11010, cpv), 0, NULL);
}
static Value modc_cp_finish(VM *vm, Value cpv) {
    if (cpv.t != V_OBJ || !cpv.u.o) return v_undef();
    Obj *cp = cpv.u.o;
    Value defv = get_property(vm, cpv, "\001deferred");
    if (!vm_stopped(vm) && !(defv.t == V_BOOL && defv.u.b)) {
        obj_set(cp, "\001deferred", v_bool(1));
        modc_schedule_finish(vm, cpv);
        return v_undef();
    }
    Value errn = get_property(vm, cpv, "\001spawn_err");
    int spawn_err = (errn.t == V_NUM) ? (int)errn.u.n : 0;
    Value timedv = get_property(vm, cpv, "\001timedout");
    Value maxbv = get_property(vm, cpv, "\001maxbuf");
    Value statusv = get_property(vm, cpv, "\001status");
    Value sigv = get_property(vm, cpv, "\001signal");
    Value filev = get_property(vm, cpv, "\001file");
    char *file = (filev.t == V_STR && filev.u.s) ? xstrdup(filev.u.s) : xstrdup("");
    int timedout = timedv.t == V_BOOL && timedv.u.b;
    int maxbuf = maxbv.t == V_BOOL && maxbv.u.b;
    if (vm_stopped(vm)) { free(file); return v_undef(); }
    Value errv = v_undef();
    if (spawn_err || timedout || maxbuf) {
        ModcRes rr; memset(&rr, 0, sizeof(rr));
        rr.spawn_err = spawn_err; rr.timed_out = timedout; rr.maxbuf_err = maxbuf;
        rr.status = -1;
        ModcOpts oo; memset(&oo, 0, sizeof(oo));
        errv = modc_make_error(vm, &rr, file, "spawn", &oo);
        Value eargs[2]; eargs[0] = v_str("error"); eargs[1] = errv;
        modn_events_method(vm, cpv, 2, eargs, 4001, "emit");
        if (vm_stopped(vm)) { free(file); return v_undef(); }
    } else {
        Value xargs[3]; xargs[0] = v_str("exit"); xargs[1] = statusv; xargs[2] = sigv;
        modn_events_method(vm, cpv, 3, xargs, 4001, "emit");
        if (vm_stopped(vm)) { free(file); return v_undef(); }
    }
    {
        Value cargs[3]; cargs[0] = v_str("close"); cargs[1] = statusv; cargs[2] = sigv;
        modn_events_method(vm, cpv, 3, cargs, 4001, "emit");
    }
    if (!vm_stopped(vm)) {
        Value cb = get_property(vm, cpv, "\001completion");
        if (value_is_callable_value(cb)) {
            Value outv = get_property(vm, cpv, "\001stdout_v");
            Value erroutv = get_property(vm, cpv, "\001stderr_v");
            Value first = v_null();
            if (spawn_err || timedout || maxbuf) first = errv;
            else if (statusv.t == V_NUM && statusv.u.n != 0) {
                char msg[1024]; char *cmdv = NULL;
                Value cv = get_property(vm, cpv, "\001cmd");
                cmdv = (cv.t == V_STR && cv.u.s) ? xstrdup(cv.u.s) : xstrdup("");
                size_t en = (erroutv.t == V_STR && erroutv.u.s) ? strlen(erroutv.u.s) : 0;
                size_t take = en > 600 ? 600 : en;
                snprintf(msg, sizeof(msg), "Command failed: %s%s%.*s", cmdv, take ? "\n" : "", (int)take, erroutv.t == V_STR && erroutv.u.s ? erroutv.u.s : "");
                free(cmdv);
                first = modx_make_error(vm, "Error", msg, NULL);
                if (first.t == V_OBJ && first.u.o) {
                    obj_set(first.u.o, "signal", sigv);
                    obj_set(first.u.o, "code", statusv); obj_set(first.u.o, "killed", v_bool(0));
                    obj_set(first.u.o, "stdout", outv); obj_set(first.u.o, "stderr", erroutv);
                }
            } else if (sigv.t == V_STR) {
                char msg[256]; snprintf(msg, sizeof(msg), "Command failed: %s", sigv.u.s ? sigv.u.s : "");
                first = modx_make_error(vm, "Error", msg, NULL);
                if (first.t == V_OBJ && first.u.o) { obj_set(first.u.o, "status", v_null()); obj_set(first.u.o, "signal", sigv); }
            }
            Value cbargs[3]; cbargs[0] = first; cbargs[1] = outv; cbargs[2] = erroutv;
            call_value(vm, cb, v_undef(), 3, cbargs);
            if (vm_stopped(vm) && vm->throwing) { /* keep thrown as uncaught from callback */ }
        }
    }
    free(file);
    return v_undef();
}
static Value modc_cp_spawn_event(VM *vm, Value cpv) {
    if (cpv.t != V_OBJ || !cpv.u.o) return v_undef();
    Value errn = get_property(vm, cpv, "\001spawn_err");
    int spawn_err = (errn.t == V_NUM) ? (int)errn.u.n : 0;
    if (!spawn_err) {
        Value evname = v_str("spawn");
        modn_events_method(vm, cpv, 1, &evname, 4001, "emit");
    }
    return v_undef();
}
static Value modc_spawn_async(VM *vm, int argc, Value *argv, int is_exec, int allow_cb) {
    if (argc < 1) { vm_throw_type(vm, "The \"file\" argument must be of type string"); return v_undef(); }
    Value cv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    char *command = value_to_cstring(vm, cv);
    Value argsv = v_undef(), optsv = v_undef(), cb = v_undef();
    if (is_exec) {
        int idx = 1;
        while (idx < argc && (argv[idx].t == V_UNDEF || argv[idx].t == V_NULL)) idx++;
        if (idx < argc && value_is_callable_value(argv[idx])) { cb = argv[idx]; idx++; }
        else if (idx < argc && argv[idx].t == V_OBJ && argv[idx].u.o) {
            optsv = argv[idx]; idx++;
            while (idx < argc && (argv[idx].t == V_UNDEF || argv[idx].t == V_NULL)) idx++;
            if (idx < argc && value_is_callable_value(argv[idx])) cb = argv[idx];
        }
    } else {
        int idx = 1;
        while (idx < argc && (argv[idx].t == V_UNDEF || argv[idx].t == V_NULL)) idx++;
        if (idx < argc && argv[idx].t == V_OBJ && argv[idx].u.o && argv[idx].u.o->type == OBJ_ARRAY) { argsv = argv[idx]; idx++; }
        while (idx < argc && (argv[idx].t == V_UNDEF || argv[idx].t == V_NULL)) idx++;
        if (allow_cb && idx < argc && value_is_callable_value(argv[idx])) { cb = argv[idx]; idx++; }
        else if (idx < argc && argv[idx].t == V_OBJ && argv[idx].u.o) {
            optsv = argv[idx]; idx++;
            while (idx < argc && (argv[idx].t == V_UNDEF || argv[idx].t == V_NULL)) idx++;
            if (allow_cb && idx < argc && value_is_callable_value(argv[idx])) cb = argv[idx];
        }
    }
    ModcOpts o; modc_opts_init(&o); modc_parse_opts(vm, optsv, &o, allow_cb ? 1 : 0);
    if (is_exec) {
        if (optsv.t == V_UNDEF || optsv.t == V_NULL) o.shell = 1;
        else {
            Value sv = get_property(vm, optsv, "shell");
            if (!vm_stopped(vm) && (sv.t == V_UNDEF || sv.t == V_NULL)) o.shell = 1;
        }
    }
    if (vm_stopped(vm)) { free(command); modc_opts_free(&o); return v_undef(); }
    ModcArgv ex; memset(&ex, 0, sizeof(ex));
    modc_build_exec_argv(vm, command ? command : "", argsv, &o, &ex);
    if (vm_stopped(vm)) { free(command); modc_opts_free(&o); modc_argv_free(&ex); return v_undef(); }
    ModcRes r; modc_run_child(vm, ex.v, &o, &r);
    Value cpv = modc_make_child(vm, &r, &o, ex.n > 0 ? ex.v[0] : command, &ex, cb, is_exec, command);
    free(r.out.data); free(r.err.data);
    task_push_fn(vm, modx_fn(vm, "cpSpawn", 11011, cpv), 0, NULL);
    modc_schedule_finish(vm, cpv);
    modc_argv_free(&ex); modc_opts_free(&o); free(command);
    return cpv;
}
static int mcl_kill_in_childproto(VM *vm, Value thisv, int argc, Value *argv);
static Obj *modc_child_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001child_process_proto");
    if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) return pv.u.o;
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    Obj *p = obj_new(OBJ_OBJECT);
    Value ev = mod_node_builtin_exports(vm, "events");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value ee = get_property(vm, ev, "EventEmitter");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    Value ep = get_property(vm, ee, "prototype");
    if (!vm_stopped(vm) && ep.t == V_OBJ && ep.u.o) p->proto = ep.u.o;
    else p->proto = vm->object_proto;
    const char *names[] = {"kill","send","disconnect","ref","unref",NULL};
    for (int i = 0; names[i]; i++) {
        Value fn = modx_fn(vm, names[i], 11020, v_obj(p));
        obj_set(p, names[i], fn);
    }
    env_define(vm->global, "\001child_process_proto", v_obj(p));
    return p;
}
static Value modc_cp_method(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    if (!strcmp(name, "kill")) {
        if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->helper_items.t == V_NUM)
            return v_bool(mcl_kill_in_childproto(vm, thisv, argc, argv));
        if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "killed", v_bool(0));
        return v_bool(0);
    }
    if (!strcmp(name, "ref") || !strcmp(name, "unref")) return thisv;
    if (!strcmp(name, "disconnect")) {
        if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "connected", v_bool(0));
        return thisv;
    }
    if (!strcmp(name, "send")) {
        modn_throw_code(vm, "Error", "ERR_IPC_CHANNEL_CLOSED", "Channel closed");
        return v_bool(0);
    }
    (void)argc; (void)argv;
    return v_undef();
}
static Obj *modc_make_child_process_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "spawnSync", 11001);
    modn_def(m, "execSync", 11002);
    modn_def(m, "execFileSync", 11003);
    modn_def(m, "spawn", 11004);
    modn_def(m, "exec", 11005);
    modn_def(m, "execFile", 11006);
    modn_def(m, "fork", 11007);
    Obj *ctor = obj_new(OBJ_NATIVE);
    ctor->native_id = B_NODE_BUILTIN; ctor->name = xstrdup("ChildProcess"); ctor->proto = vm->function_proto;
    ctor->helper_items = v_num(11000);
    Obj *proto = modc_child_proto(vm);
    obj_set(ctor, "prototype", v_obj(proto));
    obj_set(proto, "constructor", v_obj(ctor));
    obj_set(m, "ChildProcess", v_obj(ctor));
    return m;
}
static Value modc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 11000 && mode < 11010) {
        if (mode >= 11001 && mode < 11002) return modc_spawn_sync(vm, argc, argv);
        if (mode >= 11002 && mode < 11003) return modc_exec_file_sync(vm, argc, argv, 1);
        if (mode >= 11003 && mode < 11004) return modc_exec_file_sync(vm, argc, argv, 0);
        if (mode >= 11004 && mode < 11005) return modc_spawn_async(vm, argc, argv, 0, 0);
        if (mode >= 11005 && mode < 11006) return modc_spawn_async(vm, argc, argv, 1, 1);
        if (mode >= 11006 && mode < 11007) {
            /* execFile async: file, args?, options?, callback */
            return modc_spawn_async(vm, argc, argv, 0, 1);
        }
        if (mode >= 11007 && mode < 11008) {
            /* fork(modulePath, args?, options?) */
            if (argc < 1) { vm_throw_type(vm, "The \"modulePath\" argument must be of type string"); return v_undef(); }
            char *module_path = modn_arg(vm, argc, argv, 0);
            Value argsv = v_undef(), optsv = v_undef();
            modc_parse_args_and_opts(vm, argc, argv, 1, &argsv, &optsv);
            char exe[PATH_MAX]; ssize_t el = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
            if (el > 0) exe[el] = 0; else snprintf(exe, sizeof(exe), "c-JSC");
            char *exec_path = xstrdup(exe);
            Obj *extra = obj_new(OBJ_OBJECT);
            if (optsv.t == V_OBJ && optsv.u.o) {
                /* shallow-copy options so we can adjust env */
                for (Prop *pr = optsv.u.o->props; pr; pr = pr->next) if (pr->key && pr->key[0] != '\001' && !pr->accessor) obj_set(extra, pr->key, get_property(vm, optsv, pr->key));
                Value execpv = get_property(vm, optsv, "execPath");
                if (!vm_stopped(vm) && execpv.t == V_STR && execpv.u.s) { free(exec_path); exec_path = xstrdup(execpv.u.s); }
                Value envv = get_property(vm, optsv, "env");
                if (!vm_stopped(vm) && envv.t == V_OBJ && envv.u.o) {
                    /* force NODE_CHANNEL_FD placeholder not needed; preserve env */
                }
            }
            Obj *cpobj = obj_new(OBJ_OBJECT);
            Obj *fargv = obj_new(OBJ_ARRAY);
            array_push_raw(fargv, v_str(module_path));
            if (argsv.t == V_OBJ && argsv.u.o && argsv.u.o->type == OBJ_ARRAY)
                for (int i = 0; i < argsv.u.o->len; i++) array_push_raw(fargv, argsv.u.o->items[i]);
            Value argv_v[3]; argv_v[0] = v_str(exec_path); argv_v[1] = v_obj(fargv);
            Value opts_v = (optsv.t == V_OBJ) ? v_obj(extra) : v_undef();
            argv_v[2] = opts_v;
            Value cpv = modc_spawn_async(vm, 3, argv_v, 0, 0);
            free(exec_path); free(module_path);
            (void)cpobj;
            return cpv;
        }
        /* ChildProcess constructor */
        Obj *self = obj_new(OBJ_OBJECT);
        self->proto = modc_child_proto(vm);
        Value selfv = v_obj(self);
        modn_events_obj(vm, selfv, 1);
        obj_set(self, "pid", v_undef());
        obj_set(self, "stdin", v_null()); obj_set(self, "stdout", v_null()); obj_set(self, "stderr", v_null());
        obj_set(self, "connected", v_bool(0));
        (void)thisv; (void)name; (void)fn;
        return selfv;
    }
    if (mode >= 11010 && mode < 11011) {
        Value data = modx_fn_data(vm, fn);
        return modc_cp_finish(vm, data);
    }
    if (mode >= 11011 && mode < 11012) {
        Value data = modx_fn_data(vm, fn);
        return modc_cp_spawn_event(vm, data);
    }
    if (mode >= 11020 && mode < 11021) return modc_cp_method(vm, thisv, argc, argv, name);
    if (mode >= 11051 && mode < 11052) return modc_writable_noop_write(vm, thisv, argc, argv);
    return v_undef();
}
