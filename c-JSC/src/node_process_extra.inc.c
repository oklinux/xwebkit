/* c-JSC process extra APIs: POSIX identity, signals, resource usage, env files,
 * builtin module lookup, process flags/features/config/report metadata. Modes 15400-15499. */
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <signal.h>
#include <grp.h>
#include <pwd.h>
#include <time.h>
#include <fcntl.h>

static Value mprx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mprx_augment_process(VM *vm, Obj *p);

static double mprx_ru_user_us(const struct rusage *ru) {
    return (double)ru->ru_utime.tv_sec * 1e6 + (double)ru->ru_utime.tv_usec;
}
static double mprx_ru_sys_us(const struct rusage *ru) {
    return (double)ru->ru_stime.tv_sec * 1e6 + (double)ru->ru_stime.tv_usec;
}
static Value mprx_cpu_obj(VM *vm, const struct rusage *ru, Value prev, int thread) {
    double user = mprx_ru_user_us(ru), sys = mprx_ru_sys_us(ru);
    (void)thread;
    if (prev.t == V_OBJ && prev.u.o) {
        Value pu = get_property(vm, prev, "user");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (pu.t == V_NUM) user -= pu.u.n;
        Value ps = get_property(vm, prev, "system");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (ps.t == V_NUM) sys -= ps.u.n;
    }
    if (user < 0) user = 0;
    if (sys < 0) sys = 0;
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    obj_set(o, "user", v_num(user));
    obj_set(o, "system", v_num(sys));
    return v_obj(o);
}
static long long mprx_parse_meminfo(const char *key) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return 0;
    char line[256];
    long long val = 0;
    size_t kl = strlen(key);
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, key, kl) && line[kl] == ':') {
            val = atoll(line + kl + 1);
            break;
        }
    }
    fclose(f);
    return val * 1024;
}
static long long mprx_rss_bytes(void) {
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0) return (long long)ru.ru_maxrss * 1024;
    return 0;
}
static long long mprx_read_cgroup_limit(void) {
    FILE *f = fopen("/sys/fs/cgroup/memory.max", "r");
    if (!f) return 0;
    char b[64]; long long v = 0;
    if (fgets(b, sizeof(b), f) && b[0] >= '0' && b[0] <= '9') v = atoll(b);
    fclose(f);
    return v;
}
static void mprx_set_env(VM *vm, Obj *proc, const char *key, const char *val) {
    Value ev = get_property(vm, v_obj(proc), "env");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (ev.t != V_OBJ || !ev.u.o) return;
    obj_set(ev.u.o, key, v_str(val ? val : ""));
    setenv(key, val ? val : "", 1);
}
static Value mprx_load_env_file(VM *vm, Obj *proc, int argc, Value *argv) {
    char *path = NULL;
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) path = modn_arg(vm, argc, argv, 0);
    else path = xstrdup(".env");
    FILE *f = fopen(path, "r");
    if (!f) {
        int e = errno;
        modn_throw_errno(vm, "loadEnvFile", path, e);
        free(path);
        return v_undef();
    }
    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '\n' || *p == '\r' || *p == '#') continue;
        if (!strncmp(p, "export ", 7)) p += 7;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = p; size_t kl = strlen(k);
        while (kl > 0 && (k[kl-1] == ' ' || k[kl-1] == '\t')) k[--kl] = 0;
        if (!kl) continue;
        char *v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        size_t vl = strlen(v);
        while (vl > 0 && (v[vl-1] == '\n' || v[vl-1] == '\r')) v[--vl] = 0;
        if (vl >= 2 && (v[0] == '"' || v[0] == '\'') && v[vl-1] == v[0]) {
            v[vl-1] = 0; v++;
        }
        mprx_set_env(vm, proc, k, v);
    }
    fclose(f);
    free(path);
    return v_undef();
}
static Value mprx_env_exports(VM *vm) {
    Value pv = env_get_checked(vm->global, "process", 0);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    return pv;
}
static Value mprx_signal_value(VM *vm, int argc, Value *argv) {
    if (argc < 2 || argv[1].t == V_UNDEF || argv[1].t == V_NULL) return v_num(15);
    if (argv[1].t == V_NUM) return argv[1];
    if (argv[1].t != V_STR) return modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"signal\" argument must be of type string or number."), v_undef();
    const char *s = argv[1].u.s ? argv[1].u.s : "";
    if ((s[0] >= '0' && s[0] <= '9') || (s[0] == '-' && s[1] >= '0' && s[1] <= '9')) return v_num((double)atoi(s));
    struct { const char *n; int v; } tab[] = {
        {"SIGHUP",SIGHUP},{"SIGINT",SIGINT},{"SIGQUIT",SIGQUIT},{"SIGILL",SIGILL},{"SIGTRAP",SIGTRAP},
        {"SIGABRT",SIGABRT},{"SIGBUS",SIGBUS},{"SIGFPE",SIGFPE},{"SIGKILL",SIGKILL},{"SIGUSR1",SIGUSR1},
        {"SIGSEGV",SIGSEGV},{"SIGUSR2",SIGUSR2},{"SIGPIPE",SIGPIPE},{"SIGALRM",SIGALRM},{"SIGTERM",SIGTERM},
        {"SIGCHLD",SIGCHLD},{"SIGCONT",SIGCONT},{"SIGSTOP",SIGSTOP},{"SIGTSTP",SIGTSTP},{"SIGTTIN",SIGTTIN},
        {"SIGTTOU",SIGTTOU},{"SIGURG",SIGURG},{"SIGXCPU",SIGXCPU},{"SIGXFSZ",SIGXFSZ},{"SIGVTALRM",SIGVTALRM},
        {"SIGPROF",SIGPROF},{"SIGWINCH",SIGWINCH},{"SIGIO",SIGIO},{"SIGPWR",SIGPWR},{"SIGSYS",SIGSYS},
        {NULL,0}
    };
    for (int i = 0; tab[i].n; i++) if (!strcmp(s, tab[i].n)) return v_num(tab[i].v);
    char msg[160]; snprintf(msg, sizeof(msg), "Unknown signal: %s", s);
    modn_throw_code(vm, "TypeError", "ERR_UNKNOWN_SIGNAL", msg);
    return v_undef();
}
static Value mprx_kill_impl(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_NUM) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"pid\" argument must be of type number.");
        return v_undef();
    }
    Value sv = mprx_signal_value(vm, argc, argv);
    if (vm_stopped(vm) || vm->throwing) return v_undef();
    int pid = (int)argv[0].u.n, sig = (int)sv.u.n;
    if (kill((pid_t)pid, sig) != 0) {
        int e = errno;
        modn_throw_errno(vm, "kill", "", e);
        if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
            const char *code = e == ESRCH ? "ESRCH" : e == EPERM ? "EPERM" : e == EINVAL ? "EINVAL" : "EACCES";
            obj_set(vm->thrown.u.o, "code", v_str(code));
        }
        return v_bool(0);
    }
    return v_bool(1);
}
static Value mprx_resource_usage(VM *vm) {
    struct rusage ru; memset(&ru, 0, sizeof(ru));
    getrusage(RUSAGE_SELF, &ru);
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    obj_set(o, "userCPUTime", v_num(mprx_ru_user_us(&ru)));
    obj_set(o, "systemCPUTime", v_num(mprx_ru_sys_us(&ru)));
    obj_set(o, "maxRSS", v_num((double)ru.ru_maxrss * 1024.0));
    obj_set(o, "sharedMemorySize", v_num((double)ru.ru_ixrss * 1024.0));
    obj_set(o, "unsharedDataSize", v_num((double)ru.ru_idrss * 1024.0));
    obj_set(o, "unsharedStackSize", v_num((double)ru.ru_isrss * 1024.0));
    obj_set(o, "minorPageFault", v_num((double)ru.ru_minflt));
    obj_set(o, "majorPageFault", v_num((double)ru.ru_majflt));
    obj_set(o, "swappedOut", v_num((double)ru.ru_nswap));
    obj_set(o, "fsRead", v_num((double)ru.ru_inblock));
    obj_set(o, "fsWrite", v_num((double)ru.ru_oublock));
    obj_set(o, "ipcSent", v_num((double)ru.ru_msgsnd));
    obj_set(o, "ipcReceived", v_num((double)ru.ru_msgrcv));
    obj_set(o, "signalsCount", v_num((double)ru.ru_nsignals));
    obj_set(o, "voluntaryContextSwitches", v_num((double)ru.ru_nvcsw));
    obj_set(o, "involuntaryContextSwitches", v_num((double)ru.ru_nivcsw));
    return v_obj(o);
}
static Value mprx_memory_usage(VM *vm, int with_rss_only) {
    long long rss = mprx_rss_bytes();
    if (with_rss_only) return v_num((double)rss);
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    long long heapTotal = 0, heapUsed = 0;
    FILE *f = fopen("/proc/self/status", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            if (!strncmp(line, "VmData:", 7)) heapTotal = atoll(line + 7) * 1024;
            else if (!strncmp(line, "VmRSS:", 6)) heapUsed = atoll(line + 6) * 1024;
        }
        fclose(f);
    }
    if (heapTotal <= 0) heapTotal = rss;
    if (heapUsed <= 0) heapUsed = rss;
    obj_set(o, "rss", v_num((double)(rss > 0 ? rss : heapUsed)));
    obj_set(o, "heapTotal", v_num((double)heapTotal));
    obj_set(o, "heapUsed", v_num((double)heapUsed));
    obj_set(o, "external", v_num(0));
    obj_set(o, "arrayBuffers", v_num(0));
    return v_obj(o);
}
static Value mprx_process_assert(VM *vm, int argc, Value *argv) {
    Value cond = argc > 0 ? argv[0] : v_undef();
    if (value_to_bool(cond)) return v_undef();
    char *msg = argc > 1 ? modn_arg(vm, argc, argv, 1) : xstrdup("The expression evaluated to a falsy value");
    Value e = modx_make_error(vm, "AssertionError", msg, "ERR_ASSERTION");
    free(msg);
    if (e.t == V_OBJ && e.u.o) {
        obj_set(e.u.o, "actual", argc > 0 ? argv[0] : v_undef());
        obj_set(e.u.o, "expected", v_bool(1));
        obj_set(e.u.o, "operator", v_str("=="));
    }
    vm->throwing = 1; vm->thrown = e;
    return v_undef();
}
static Value mprx_allowed_flags(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    /* Set-like read-only view of NODE_* flags allowed by Node */
    Obj *arr = obj_new(OBJ_ARRAY);
    const char *fl[] = {"--experimental-vm-modules","--no-warnings","--expose-gc","--trace-warnings",NULL};
    for (int i = 0; fl[i]; i++) array_push_raw(arr, v_str(fl[i]));
    obj_set(o, "\001flags", v_obj(arr));
    obj_set(o, "has", modn_new_fn("has", 15420));
    obj_set(o, "values", modn_new_fn("values", 15421));
    obj_set(o, "forEach", modn_new_fn("forEach", 15422));
    return v_obj(o);
}
static Value mprx_features(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    obj_set(o, "inspector", v_bool(1));
    obj_set(o, "debug", v_bool(0));
    obj_set(o, "uv", v_bool(1));
    obj_set(o, "ipv6", v_bool(1));
    obj_set(o, "tls_alpn", v_bool(1));
    obj_set(o, "tls_sni", v_bool(1));
    obj_set(o, "tls_ocsp", v_bool(1));
    obj_set(o, "tls", v_bool(1));
    return v_obj(o);
}
static Value mprx_config(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    Obj *vars = obj_new(OBJ_OBJECT); vars->proto = vm->object_proto;
    obj_set(vars, "target_arch", v_str("x64"));
    obj_set(vars, "target_platform", v_str("linux"));
    obj_set(vars, "host_arch", v_str("x64"));
    obj_set(vars, "host_platform", v_str("linux"));
    obj_set(vars, "v8_enable_i18n_support", v_bool(1));
    obj_set(vars, "node_shared", v_bool(0));
    obj_set(o, "variables", v_obj(vars));
    obj_set(o, "target_defaults", v_obj(obj_new(OBJ_OBJECT)));
    return v_obj(o);
}
static Value mprx_release(VM *vm, Obj *p) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    Value vv = get_property(vm, v_obj(p), "version");
    const char *ver = (vv.t == V_STR && vv.u.s) ? vv.u.s : "v22.0.0";
    char url[256];
    obj_set(o, "name", v_str("node"));
    obj_set(o, "lts", v_bool(0));
    snprintf(url, sizeof(url), "https://nodejs.org/download/release/%s/c-JSC.tar.gz", ver);
    obj_set(o, "sourceUrl", v_str(url));
    snprintf(url, sizeof(url), "https://nodejs.org/download/release/%s/c-JSC-headers.tar.gz", ver);
    obj_set(o, "headersUrl", v_str(url));
    return v_obj(o);
}
static Value mprx_report_make(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
    obj_set(o, "writeReport", modn_new_fn("writeReport", 15460));
    obj_set(o, "getReport", modn_new_fn("getReport", 15461));
    obj_set(o, "directory", v_str("."));
    obj_set(o, "filename", v_str("report.json"));
    obj_set(o, "compact", v_bool(0));
    obj_set(o, "signal", v_str("SIGUSR2"));
    obj_set(o, "reportOnFatalError", v_bool(0));
    obj_set(o, "reportOnSignal", v_bool(0));
    obj_set(o, "reportOnUncaughtException", v_bool(0));
    return v_obj(o);
}
static Value mprx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    switch ((int)mode) {
    case 15400: return mprx_kill_impl(vm, argc, argv);
    case 15401: return mprx_kill_impl(vm, argc, argv);
    case 15402: { /* realmenteExit / exit-like */
        int code = argc > 0 && argv[0].t == V_NUM ? (int)argv[0].u.n : 0;
        fflush(NULL); exit(code);
    }
    case 15403: { Value pu = mprx_env_exports(vm); if (pu.t != V_OBJ) return v_undef(); return mprx_load_env_file(vm, pu.u.o, argc, argv); }
    case 15404: { /* cpuUsage */
        struct rusage ru; getrusage(RUSAGE_SELF, &ru);
        return mprx_cpu_obj(vm, &ru, argc > 0 ? argv[0] : v_undef(), 0);
    }
    case 15405: { /* threadCpuUsage */
        struct rusage ru; getrusage(RUSAGE_THREAD, &ru);
        return mprx_cpu_obj(vm, &ru, argc > 0 ? argv[0] : v_undef(), 1);
    }
    case 15406: return mprx_resource_usage(vm);
    case 15407: return mprx_memory_usage(vm, 0);
    case 15408: return mprx_memory_usage(vm, 1);
    case 15409: return v_num((double)mprx_read_cgroup_limit());
    case 15410: return v_num((double)mprx_parse_meminfo("MemAvailable"));
    case 15411: { /* getActiveResourcesInfo */
        Obj *a = obj_new(OBJ_ARRAY);
        array_push_raw(a, v_str("TTYWrap"));
        return v_obj(a);
    }
    case 15412: return v_obj(obj_new(OBJ_ARRAY));
    case 15413: return v_obj(obj_new(OBJ_ARRAY));
    case 15414: return v_undef(); /* ref */
    case 15415: return v_undef(); /* unref */
    case 15416: return v_undef(); /* openStdin */
    case 15417: return v_undef(); /* finalization register */
    case 15418: return v_undef(); /* finalization unregister */
    case 15419: { /* _rawDebug */
        for (int i = 0; i < argc; i++) {
            if (i) fputc(' ', stderr);
            char *s = value_to_cstring(vm, value_to_string(vm, argv[i]));
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            if (s) { fputs(s, stderr); free(s); }
        }
        fputc('\n', stderr); fflush(stderr);
        return v_undef();
    }
    case 15420: { /* allowedFlags.has */
        if (argc < 1) return v_bool(0);
        char *s = modn_arg(vm, argc, argv, 0);
        int r = 0;
        const char *fl[] = {"--experimental-vm-modules","--no-warnings","--expose-gc","--trace-warnings",NULL};
        for (int i = 0; fl[i]; i++) if (!strcmp(s, fl[i])) { r = 1; break; }
        free(s); return v_bool(r);
    }
    case 15421: { /* allowedFlags.values */
        Obj *a = obj_new(OBJ_ARRAY);
        const char *fl[] = {"--experimental-vm-modules","--no-warnings","--expose-gc","--trace-warnings",NULL};
        for (int i = 0; fl[i]; i++) array_push_raw(a, v_str(fl[i]));
        return v_obj(a);
    }
    case 15422: return v_undef();
    case 15423: { /* getuid */
        switch ((int)mode) { default: break; }
        return v_num((double)getuid());
    }
    case 15424: return v_num((double)geteuid());
    case 15425: return v_num((double)getgid());
    case 15426: return v_num((double)getegid());
    case 15427: { /* getgroups */
        int n = getgroups(0, NULL);
        if (n < 0) n = 0;
        gid_t *gs = (gid_t *)xmalloc(sizeof(gid_t) * (size_t)(n > 0 ? n : 1));
        int cnt = getgroups(n, gs);
        if (cnt < 0) cnt = 0;
        Obj *a = obj_new(OBJ_ARRAY);
        for (int i = 0; i < cnt; i++) array_push_raw(a, v_num((double)gs[i]));
        free(gs);
        return v_obj(a);
    }
    case 15428: { /* umask */
        if (argc < 1 || argv[0].t == V_UNDEF) {
            mode_t cur = umask(0); umask(cur);
            return v_num((double)cur);
        }
        if (argv[0].t != V_NUM) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"mask\" argument must be of type number."); return v_undef(); }
        double d = argv[0].u.n;
        if (!(d >= 0 && d <= 511) || d != (double)(int)d) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"mask\" is out of range. It must be >= 0 && <= 511."); return v_undef(); }
        mode_t old = umask((mode_t)(int)d);
        return v_num((double)old);
    }
    case 15429: return v_num((double)getpid());
    case 15430: { /* execve stub */
        modn_throw_code(vm, "Error", "ERR_FEATURE_UNAVAILABLE", "process.execve is not supported");
        return v_undef();
    }
    case 15431: return v_undef(); /* dlopen stub */
    case 15432: return mprx_process_assert(vm, argc, argv);
    case 15433: { /* setUncaughtExceptionCaptureCallback */
        Value pv = mprx_env_exports(vm);
        if (pv.t == V_OBJ && pv.u.o) {
            if (argc > 0 && value_is_callable_value(argv[0])) obj_set(pv.u.o, "\001uexc_cb", argv[0]);
            else if (argc > 0 && argv[0].t == V_NULL) obj_set(pv.u.o, "\001uexc_cb", v_null());
            else obj_set(pv.u.o, "\001uexc_cb", v_null());
        }
        return v_undef();
    }
    case 15434: { /* hasUncaughtExceptionCaptureCallback */
        Value pv = mprx_env_exports(vm);
        if (pv.t == V_OBJ && pv.u.o) {
            Value cb = obj_get(pv.u.o, "\001uexc_cb");
            return v_bool(value_is_callable_value(cb));
        }
        return v_bool(0);
    }
    case 15435: { /* setSourceMapsEnabled */
        Value pv = mprx_env_exports(vm);
        int b = argc > 0 ? value_to_bool(argv[0]) : 0;
        if (pv.t == V_OBJ && pv.u.o) obj_set(pv.u.o, "sourceMapsEnabled", v_bool(b));
        return v_undef();
    }
    case 15436: { /* getBuiltinModule */
        if (argc < 1 || argv[0].t != V_STR) return v_undef();
        const char *s = argv[0].u.s ? argv[0].u.s : "";
        if (!mod_is_node_builtin(s)) return v_undef();
        return mod_node_builtin_exports(vm, s);
    }
    case 15437: return v_undef(); /* _debugProcess */
    case 15438: return v_undef(); /* _debugEnd */
    case 15439: return v_undef(); /* start profiler */
    case 15440: return v_undef(); /* stop profiler */
    case 15441: return v_undef(); /* _tickCallback */
    case 15442: return v_undef(); /* _fatalException */
    case 15443: return v_undef(); /* _startProfilerIdleNotifier */
    case 15444: return v_undef(); /* _stopProfilerIdleNotifier */
    case 15445: { /* initgroups */
        if (argc < 2 || argv[0].t != V_STR) return v_undef();
        char *user = modn_arg(vm, argc, argv, 0);
        int gid = argv[1].t == V_NUM ? (int)argv[1].u.n : -1;
        int r = initgroups(user, (gid_t)gid);
        if (r != 0) { int e = errno; free(user); modn_throw_errno(vm, "initgroups", "", e); return v_undef(); }
        free(user); return v_undef();
    }
    case 15446: { /* setgroups */
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) return v_undef();
        Obj *a = argv[0].u.o;
        gid_t *gs = (gid_t *)xmalloc(sizeof(gid_t) * (size_t)(a->len > 0 ? a->len : 1));
        for (int i = 0; i < a->len; i++) gs[i] = (gid_t)value_to_number(a->items[i]);
        int r = setgroups((size_t)a->len, gs);
        free(gs);
        if (r != 0) { int e = errno; modn_throw_errno(vm, "setgroups", "", e); }
        return v_undef();
    }
    case 15447: case 15448: case 15449: case 15450: { /* setegid, seteuid, setgid, setuid */
        if (argc < 1 || argv[0].t != V_NUM) return v_undef();
        int id = (int)argv[0].u.n, r = 0;
        if (mode == 15447) r = setegid((gid_t)id);
        else if (mode == 15448) r = seteuid((uid_t)id);
        else if (mode == 15449) r = setgid((gid_t)id);
        else r = setuid((uid_t)id);
        if (r != 0) { int e = errno; modn_throw_errno(vm, "setid", "", e); }
        return v_undef();
    }
    case 15451: { /* abort */
        abort();
        return v_undef();
    }
    case 15460: { /* report.writeReport */
        Obj *rep = obj_new(OBJ_OBJECT); rep->proto = vm->object_proto;
        obj_set(rep, "header", v_str("c-JSC diagnostic report"));
        obj_set(rep, "javascriptHeaps", v_obj(obj_new(OBJ_ARRAY)));
        obj_set(rep, "environmentVariables", v_obj(obj_new(OBJ_OBJECT)));
        char json[256];
        snprintf(json, sizeof(json), "{\"header\":\"c-JSC diagnostic report\"}\n");
        char fname[512];
        if (argc > 0 && argv[0].t == V_STR && argv[0].u.s && argv[0].u.s[0]) snprintf(fname, sizeof(fname), "%s", argv[0].u.s);
        else snprintf(fname, sizeof(fname), "report.%d.json", (int)getpid());
        FILE *f = fopen(fname, "w");
        if (f) { fputs(json, f); fclose(f); }
        return v_str(fname);
    }
    case 15461: { /* report.getReport */
        Obj *rep = obj_new(OBJ_OBJECT); rep->proto = vm->object_proto;
        obj_set(rep, "header", v_str("c-JSC diagnostic report"));
        obj_set(rep, "javascriptHeaps", v_obj(obj_new(OBJ_ARRAY)));
        return v_obj(rep);
    }
    default: break;
    }
    (void)name;
    return v_undef();
}
static void mprx_add(Obj *p, const char *name, double mode) { modn_def(p, name, mode); }
static void mprx_augment_process(VM *vm, Obj *p) {
    if (!p) return;
    /* release / metadata */
    obj_set(p, "release", mprx_release(vm, p));
    obj_set(p, "_rawDebug", modn_new_fn("_rawDebug", 15419));
    obj_set(p, "moduleLoadList", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(p, "_linkedBinding", modn_new_fn("_linkedBinding", 0));
    obj_set(p, "_events", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(p, "_eventsCount", v_num(0));
    obj_set(p, "_maxListeners", v_num(10));
    obj_set(p, "domain", v_null());
    obj_set(p, "_exiting", v_bool(0));
    obj_set(p, "exitCode", v_undef());
    obj_set(p, "config", mprx_config(vm));
    obj_set(p, "dlopen", modn_new_fn("dlopen", 15431));
    obj_set(p, "_getActiveRequests", modn_new_fn("_getActiveRequests", 15412));
    obj_set(p, "_getActiveHandles", modn_new_fn("_getActiveHandles", 15413));
    obj_set(p, "getActiveResourcesInfo", modn_new_fn("getActiveResourcesInfo", 15411));
    obj_set(p, "reallyExit", modn_new_fn("reallyExit", 15402));
    obj_set(p, "_kill", modn_new_fn("_kill", 15401));
    obj_set(p, "loadEnvFile", modn_new_fn("loadEnvFile", 15403));
    obj_set(p, "cpuUsage", modn_new_fn("cpuUsage", 15404));
    obj_set(p, "threadCpuUsage", modn_new_fn("threadCpuUsage", 15405));
    obj_set(p, "resourceUsage", modn_new_fn("resourceUsage", 15406));
    Value memfn = modn_new_fn("memoryUsage", 15407);
    if (memfn.t == V_OBJ && memfn.u.o) obj_set(memfn.u.o, "rss", modn_new_fn("rss", 15408));
    obj_set(p, "memoryUsage", memfn);
    obj_set(p, "constrainedMemory", modn_new_fn("constrainedMemory", 15409));
    obj_set(p, "availableMemory", modn_new_fn("availableMemory", 15410));
    obj_set(p, "kill", modn_new_fn("kill", 15400));
    obj_set(p, "execve", modn_new_fn("execve", 15430));
    obj_set(p, "ref", modn_new_fn("ref", 15414));
    obj_set(p, "unref", modn_new_fn("unref", 15415));
    {
        Obj *fin = obj_new(OBJ_OBJECT); fin->proto = vm->object_proto;
        obj_set(fin, "register", modn_new_fn("register", 15417));
        obj_set(fin, "unregister", modn_new_fn("unregister", 15418));
        obj_set(p, "finalization", v_obj(fin));
    }
    obj_set(p, "openStdin", modn_new_fn("openStdin", 15416));
    obj_set(p, "getuid", modn_new_fn("getuid", 15423));
    obj_set(p, "geteuid", modn_new_fn("geteuid", 15424));
    obj_set(p, "getgid", modn_new_fn("getgid", 15425));
    obj_set(p, "getegid", modn_new_fn("getegid", 15426));
    obj_set(p, "getgroups", modn_new_fn("getgroups", 15427));
    obj_set(p, "allowedNodeEnvironmentFlags", mprx_allowed_flags(vm));
    obj_set(p, "assert", modn_new_fn("assert", 15432));
    obj_set(p, "features", mprx_features(vm));
    obj_set(p, "setUncaughtExceptionCaptureCallback", modn_new_fn("setUncaughtExceptionCaptureCallback", 15433));
    obj_set(p, "hasUncaughtExceptionCaptureCallback", modn_new_fn("hasUncaughtExceptionCaptureCallback", 15434));
    obj_set(p, "sourceMapsEnabled", v_bool(0));
    obj_set(p, "setSourceMapsEnabled", modn_new_fn("setSourceMapsEnabled", 15435));
    obj_set(p, "getBuiltinModule", modn_new_fn("getBuiltinModule", 15436));
    obj_set(p, "_debugProcess", modn_new_fn("_debugProcess", 15437));
    obj_set(p, "_debugEnd", modn_new_fn("_debugEnd", 15438));
    obj_set(p, "_tickCallback", modn_new_fn("_tickCallback", 15441));
    obj_set(p, "_fatalException", modn_new_fn("_fatalException", 15442));
    obj_set(p, "_startProfilerIdleNotifier", modn_new_fn("_startProfilerIdleNotifier", 15443));
    obj_set(p, "_stopProfilerIdleNotifier", modn_new_fn("_stopProfilerIdleNotifier", 15444));
    obj_set(p, "stdin", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(p, "abort", modn_new_fn("abort", 15451));
    obj_set(p, "umask", modn_new_fn("umask", 15428));
    obj_set(p, "initgroups", modn_new_fn("initgroups", 15445));
    obj_set(p, "setgroups", modn_new_fn("setgroups", 15446));
    obj_set(p, "setegid", modn_new_fn("setegid", 15447));
    obj_set(p, "seteuid", modn_new_fn("seteuid", 15448));
    obj_set(p, "setgid", modn_new_fn("setgid", 15449));
    obj_set(p, "setuid", modn_new_fn("setuid", 15450));
    obj_set(p, "execArgv", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(p, "debugPort", v_num(9229));
    obj_set(p, "_preload_modules", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(p, "report", mprx_report_make(vm));
    obj_set(p, "mainModule", v_null());
    (void)mprx_add;
}
