/* c-JSC Node compatibility builtins: console, repl, test.
 * Pure C99/libc, no external deps. */
static Value mctr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mctr_make_console_module(VM *vm);
static Obj *mctr_make_repl_module(VM *vm);
static void mma_fn_meta(Obj *f, const char *name, double length);
static Obj *mctr_make_test_module(VM *vm);
static void mte2_augment_ctx(VM *vm, Obj *ctx);
static void mte2_on_finish_ctx(VM *vm, Value ctx, Value err);

static Value mctr_hidden(VM *vm, const char *key) {
    Value v = env_get(vm->global, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    return v;
}
static void mctr_set_hidden(VM *vm, const char *key, Value v) {
    env_define(vm->global, key, v);
}
static Value mctr_take_ex(VM *vm) {
    if (!vm_stopped(vm)) return v_undef();
    Value ex = vm->thrown;
    vm->throwing = 0;
    vm->thrown = v_undef();
    return ex;
}
static char *mctr_ex_text(VM *vm, Value ex) {
    if (ex.t == V_UNDEF) return xstrdup("undefined");
    if (ex.t == V_OBJ && ex.u.o) {
        Value mv = get_property(vm, ex, "stack");
        if (vm_stopped(vm)) { mctr_take_ex(vm); mv = v_undef(); }
        if (mv.t != V_STR || !mv.u.s || !*mv.u.s) mv = get_property(vm, ex, "message");
        if (vm_stopped(vm)) { mctr_take_ex(vm); mv = v_undef(); }
        if (mv.t == V_STR && mv.u.s) return xstrdup(mv.u.s);
    }
    Value s = value_to_string(vm, ex);
    if (vm_stopped(vm)) { mctr_take_ex(vm); return xstrdup("Error"); }
    char *c = value_to_cstring(vm, s);
    return c ? c : xstrdup("Error");
}
static int mctr_is_callable(VM *vm, Value o, const char *key) {
    if (o.t != V_OBJ || !o.u.o) return 0;
    Value f = get_property(vm, o, key);
    if (vm_stopped(vm)) { mctr_take_ex(vm); return 0; }
    return value_is_callable_value(f);
}
static void mctr_stream_write(VM *vm, Value stream, const char *s, int is_err) {
    if (s && *s) {
        if (stream.t == V_OBJ && stream.u.o) {
            Value w = get_property(vm, stream, "write");
            if (!vm_stopped(vm) && value_is_callable_value(w)) {
                Value args[1]; args[0] = v_str(s);
                call_value(vm, w, stream, 1, args);
                if (vm_stopped(vm)) {
                    Value ex = mctr_take_ex(vm);
                    (void)ex;
                }
                return;
            }
            if (vm_stopped(vm)) mctr_take_ex(vm);
        }
        FILE *f = is_err ? stderr : stdout;
        fwrite(s, 1, strlen(s), f);
        fflush(f);
    }
}
static double mctr_now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

/* ============================== console module ============================== */
static Value mctr_console_proto(VM *vm) {
    Value pv = mctr_hidden(vm, "\001ctr_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    const char *names[] = {"log","info","debug","warn","error","dir","dirxml","table","trace","assert",
        "count","countReset","time","timeLog","timeEnd","group","groupCollapsed","groupEnd","clear",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 12820);
    Value out = v_obj(p);
    mctr_set_hidden(vm, "\001ctr_proto", out);
    return out;
}
static Value mctr_console_new_instance(VM *vm, Obj *self, int argc, Value *argv) {
    Value out = v_undef(), err = v_undef();
    int ignore_err = 0, ind = 2;
    if (argc > 0 && mctr_is_callable(vm, argv[0], "write")) {
        out = argv[0];
        if (argc > 1 && mctr_is_callable(vm, argv[1], "write")) err = argv[1];
        else err = out;
        if (argc > 2) ignore_err = value_to_bool(argv[2]);
    } else if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value opts = argv[0];
        Value so = get_property(vm, opts, "stdout"); if (vm_stopped(vm)) mctr_take_ex(vm);
        if (!vm_stopped(vm) && mctr_is_callable(vm, so, "write")) out = so;
        Value se = get_property(vm, opts, "stderr"); if (vm_stopped(vm)) mctr_take_ex(vm);
        if (!vm_stopped(vm) && mctr_is_callable(vm, se, "write")) err = se;
        if (err.t == V_UNDEF) err = out;
        Value ig = get_property(vm, opts, "ignoreErrors");
        if (!vm_stopped(vm) && ig.t != V_UNDEF) ignore_err = value_to_bool(ig);
        else if (vm_stopped(vm)) mctr_take_ex(vm);
        Value gi = get_property(vm, opts, "groupIndentation");
        if (!vm_stopped(vm) && gi.t == V_NUM) {
            ind = (int)gi.u.n; if (ind < 0) ind = 0; if (ind > 16) ind = 16;
        } else if (vm_stopped(vm)) mctr_take_ex(vm);
        Value cm = get_property(vm, opts, "colorMode");
        if (!vm_stopped(vm) && cm.t == V_STR) obj_set(self, "\001ctr_color", cm);
        else if (vm_stopped(vm)) mctr_take_ex(vm);
        Value io = get_property(vm, opts, "inspectOptions");
        if (!vm_stopped(vm) && io.t == V_OBJ && io.u.o) obj_set(self, "\001ctr_iopts", io);
        else if (vm_stopped(vm)) mctr_take_ex(vm);
    }
    obj_set(self, "\001ctr_out", out);
    obj_set(self, "\001ctr_err", err);
    obj_set(self, "\001ctr_ignore", v_bool(ignore_err));
    obj_set(self, "\001ctr_indent", v_num(ind));
    obj_set(self, "\001ctr_depth", v_num(0));
    obj_set(self, "\001ctr_timers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(self, "\001ctr_counts", v_obj(obj_new(OBJ_OBJECT)));
    return v_obj(self);
}
static void mctr_write_prefixed(VM *vm, Obj *self, int is_err, const char *text, int newline) {
    Value depthv = get_property(vm, v_obj(self), "\001ctr_depth"); if (vm_stopped(vm)) { mctr_take_ex(vm); depthv = v_num(0); }
    Value indv = get_property(vm, v_obj(self), "\001ctr_indent"); if (vm_stopped(vm)) { mctr_take_ex(vm); indv = v_num(2); }
    int depth = depthv.t == V_NUM ? (int)depthv.u.n : 0;
    int ind = indv.t == V_NUM ? (int)indv.u.n : 2;
    if (depth < 0) depth = 0;
    if (ind < 0) ind = 0;
    Buf b; buf_init(&b);
    for (int i = 0; i < depth * ind; i++) buf_putc(&b, ' ');
    if (text) buf_append(&b, text);
    if (newline) buf_putc(&b, '\n');
    Value stream = get_property(vm, v_obj(self), is_err ? "\001ctr_err" : "\001ctr_out");
    if (vm_stopped(vm)) { mctr_take_ex(vm); stream = v_undef(); }
    char *s = buf_take(&b);
    mctr_stream_write(vm, stream, s ? s : "", is_err);
    free(s);
}
static char *mctr_fmt_args(VM *vm, int argc, Value *argv) {
    if (argc <= 0) return xstrdup("");
    Value s = modn_util_format(vm, argc, argv);
    if (vm_stopped(vm)) { mctr_take_ex(vm); return xstrdup(""); }
    if (s.t != V_STR) { s = value_to_string(vm, s); if (vm_stopped(vm)) { mctr_take_ex(vm); return xstrdup(""); } }
    char *c = value_to_cstring(vm, s);
    return c ? c : xstrdup("");
}
static void mctr_console_table(VM *vm, Obj *self, int is_err, int argc, Value *argv) {
    if (argc < 1 || argv[0].t == V_UNDEF || argv[0].t == V_NULL) {
        mctr_write_prefixed(vm, self, is_err, "undefined", 1);
        return;
    }
    Value v = argv[0];
    if (v.t != V_OBJ || !v.u.o) {
        mctr_write_prefixed(vm, self, is_err, mctr_fmt_args(vm, 1, &v), 1);
        return;
    }
    Obj *o = v.u.o;
    Obj *cols = obj_new(OBJ_ARRAY);
    int is_arr = o->type == OBJ_ARRAY;
    if (is_arr) {
        array_push_raw(cols, v_str("(index)"));
        Obj *keys = obj_new(OBJ_ARRAY);
        /* collect union of properties from first few array elements */
        int lim = o->len < 32 ? o->len : 32;
        for (int i = 0; i < lim; i++) {
            Value el = o->items[i];
            if (el.t == V_OBJ && el.u.o && el.u.o->type == OBJ_OBJECT) {
                for (Prop *p = el.u.o->props; p; p = p->next) {
                    if (!p->key || p->key[0] == '\001' || !strcmp(p->key, "Symbol.\037toStringTag")) continue;
                    int found = 0;
                    for (int k = 0; k < keys->len; k++) if (keys->items[k].t == V_STR && !strcmp(keys->items[k].u.s, p->key)) { found = 1; break; }
                    if (!found) array_push_raw(keys, v_str(p->key));
                }
            }
        }
        for (int k = 0; k < keys->len; k++) array_push_raw(cols, keys->items[k]);
    } else {
        array_push_raw(cols, v_str("(index)"));
        int n = 0;
        for (Prop *p = o->props; p && n < 64; p = p->next) {
            if (!p->key || p->key[0] == '\001' || !strcmp(p->key, "Symbol.\037toStringTag")) continue;
            int dup = 0;
            for (int k = 0; k < cols->len; k++) if (cols->items[k].t == V_STR && !strcmp(cols->items[k].u.s, p->key)) { dup = 1; break; }
            if (!dup) { array_push_raw(cols, v_str(p->key)); n++; }
        }
    }
    int ncols = cols->len;
    int *widths = (int *)xmalloc(sizeof(int) * (size_t)(ncols > 0 ? ncols : 1));
    for (int c = 0; c < ncols; c++) widths[c] = (int)strlen(cols->items[c].u.s ? cols->items[c].u.s : "");
    int nrows = is_arr ? o->len : 1;
    if (nrows > 200) nrows = 200;
    char ***cells = (char ***)calloc((size_t)(nrows > 0 ? nrows : 1), sizeof(char **));
    char **rowkeys = (char **)calloc((size_t)(nrows > 0 ? nrows : 1), sizeof(char *));
    if (is_arr) {
        for (int r = 0; r < nrows; r++) {
            char kbuf[32]; snprintf(kbuf, sizeof(kbuf), "%d", r); rowkeys[r] = xstrdup(kbuf);
            cells[r] = (char **)calloc((size_t)(ncols > 0 ? ncols : 1), sizeof(char *));
            Value el = o->items[r];
            for (int c = 1; c < ncols; c++) {
                Value cv = v_undef();
                if (el.t == V_OBJ && el.u.o && el.u.o->type == OBJ_OBJECT) {
                    cv = get_property(vm, el, cols->items[c].u.s);
                    if (vm_stopped(vm)) { mctr_take_ex(vm); cv = v_undef(); }
                }
                Value iv = modn_inspect_value(vm, cv, 1);
                cells[r][c] = xstrdup(iv.t == V_STR && iv.u.s ? iv.u.s : "");
                int w = (int)strlen(cells[r][c]); if (w > widths[c]) widths[c] = w;
            }
        }
    } else {
        cells[0] = (char **)calloc((size_t)(ncols > 0 ? ncols : 1), sizeof(char *));
        rowkeys[0] = xstrdup("");
        for (int c = 1; c < ncols; c++) {
            Value cv = get_property(vm, v, cols->items[c].u.s);
            if (vm_stopped(vm)) { mctr_take_ex(vm); cv = v_undef(); }
            Value iv = modn_inspect_value(vm, cv, 1);
            cells[0][c] = xstrdup(iv.t == V_STR && iv.u.s ? iv.u.s : "");
            int w = (int)strlen(cells[0][c]); if (w > widths[c]) widths[c] = w;
        }
    }
    for (int c = 0; c < ncols; c++) if (widths[c] > 30) widths[c] = 30;
    Buf b; buf_init(&b);
    for (int c = 0; c < ncols; c++) {
        buf_append(&b, c == 0 ? "\xe2\x94\x8c" : "\xe2\x94\xac");
        for (int k = 0; k < widths[c] + 2; k++) buf_append(&b, "\xe2\x94\x80");
    }
    buf_append(&b, "\xe2\x94\x90\n");
    for (int c = 0; c < ncols; c++) {
        buf_append(&b, "\xe2\x94\x82 ");
        const char *s = cols->items[c].u.s ? cols->items[c].u.s : "";
        int l = (int)strlen(s); buf_append(&b, s);
        for (int k = l; k < widths[c]; k++) buf_putc(&b, ' ');
        buf_putc(&b, ' ');
    }
    buf_append(&b, "\xe2\x94\x82\n");
    for (int c = 0; c < ncols; c++) {
        buf_append(&b, c == 0 ? "\xe2\x94\x9c" : "\xe2\x94\xbc");
        for (int k = 0; k < widths[c] + 2; k++) buf_append(&b, "\xe2\x94\x80");
    }
    buf_append(&b, "\xe2\x94\xa4\n");
    for (int r = 0; r < nrows; r++) {
        for (int c = 0; c < ncols; c++) {
            const char *s = c == 0 ? rowkeys[r] : (cells[r] && cells[r][c] ? cells[r][c] : "");
            int l = (int)strlen(s); if (l > widths[c]) l = widths[c];
            buf_append(&b, "\xe2\x94\x82 ");
            buf_append_n(&b, s, (size_t)l);
            for (int k = l; k < widths[c]; k++) buf_putc(&b, ' ');
            buf_putc(&b, ' ');
        }
        buf_append(&b, "\xe2\x94\x82\n");
    }
    for (int c = 0; c < ncols; c++) {
        buf_append(&b, c == 0 ? "\xe2\x94\x94" : "\xe2\x94\xb4");
        for (int k = 0; k < widths[c] + 2; k++) buf_append(&b, "\xe2\x94\x80");
    }
    buf_append(&b, "\xe2\x94\x98");
    char *out = buf_take(&b);
    mctr_write_prefixed(vm, self, is_err, out ? out : "", 1);
    free(out);
    for (int r = 0; r < nrows; r++) {
        if (cells[r]) { for (int c = 0; c < ncols; c++) free(cells[r][c]); free(cells[r]); }
        free(rowkeys[r]);
    }
    free(cells); free(rowkeys); free(widths);
}
static Value mctr_console_method(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (!self) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    int is_err = !strcmp(name, "warn") || !strcmp(name, "error") || !strcmp(name, "trace") || !strcmp(name, "assert");
    if (!strcmp(name, "group") || !strcmp(name, "groupCollapsed")) {
        if (argc > 0) { char *s = mctr_fmt_args(vm, argc, argv); mctr_write_prefixed(vm, self, 0, s, 1); free(s); }
        Value d = get_property(vm, v_obj(self), "\001ctr_depth");
        if (vm_stopped(vm)) { mctr_take_ex(vm); d = v_num(0); }
        obj_set(self, "\001ctr_depth", v_num((d.t == V_NUM ? d.u.n : 0) + 1));
        return v_undef();
    }
    if (!strcmp(name, "groupEnd")) {
        Value d = get_property(vm, v_obj(self), "\001ctr_depth");
        if (vm_stopped(vm)) { mctr_take_ex(vm); d = v_num(1); }
        double nd = d.t == V_NUM ? d.u.n - 1 : 0;
        if (nd < 0) nd = 0;
        obj_set(self, "\001ctr_depth", v_num(nd));
        return v_undef();
    }
    if (!strcmp(name, "dir") || !strcmp(name, "dirxml")) {
        int depth = 2;
        if (!strcmp(name, "dir") && argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value dv = get_property(vm, argv[1], "depth");
            if (vm_stopped(vm)) mctr_take_ex(vm);
            else if (dv.t == V_NUM) depth = (int)dv.u.n;
        }
        Value iv = modn_inspect_value(vm, argc > 0 ? argv[0] : v_undef(), depth);
        char *s = (iv.t == V_STR && iv.u.s) ? xstrdup(iv.u.s) : xstrdup("");
        mctr_write_prefixed(vm, self, 0, s, 1);
        free(s);
        return v_undef();
    }
    if (!strcmp(name, "table")) { mctr_console_table(vm, self, 0, argc, argv); return v_undef(); }
    if (!strcmp(name, "trace")) {
        Buf b; buf_init(&b);
        char *s = mctr_fmt_args(vm, argc, argv);
        buf_append(&b, "Trace: "); buf_append(&b, s ? s : ""); free(s);
        buf_append(&b, "\n    at console.trace");
        char *t = buf_take(&b);
        mctr_write_prefixed(vm, self, 1, t ? t : "", 1);
        free(t);
        return v_undef();
    }
    if (!strcmp(name, "assert")) {
        if (argc > 0) {
            int tr = value_to_bool(argv[0]);
            if (vm_stopped(vm)) { mctr_take_ex(vm); tr = 0; }
            if (tr) return v_undef();
        }
        Buf b; buf_init(&b);
        buf_append(&b, "Assertion failed");
        if (argc > 1) {
            buf_append(&b, ": ");
            char *s = mctr_fmt_args(vm, argc - 1, argv + 1);
            buf_append(&b, s ? s : ""); free(s);
        }
        char *t = buf_take(&b);
        mctr_write_prefixed(vm, self, 1, t ? t : "", 1);
        free(t);
        return v_undef();
    }
    if (!strcmp(name, "count") || !strcmp(name, "countReset")) {
        Value lv = argc > 0 ? argv[0] : v_undef();
        char *label = (lv.t == V_UNDEF) ? xstrdup("default") : modn_arg(vm, 1, &lv, 0);
        if (!label) label = xstrdup("default");
        Value cobjv = get_property(vm, v_obj(self), "\001ctr_counts");
        if (vm_stopped(vm) || cobjv.t != V_OBJ || !cobjv.u.o) { mctr_take_ex(vm); cobjv = v_obj(obj_new(OBJ_OBJECT)); obj_set(self, "\001ctr_counts", cobjv); }
        Obj *co = cobjv.u.o;
        Value cur = get_property(vm, cobjv, label);
        if (vm_stopped(vm)) { mctr_take_ex(vm); cur = v_undef(); }
        if (!strcmp(name, "count")) {
            double n = cur.t == V_NUM ? cur.u.n + 1 : 1;
            obj_set(co, label, v_num(n));
            char msg[512]; snprintf(msg, sizeof(msg), "%s: %.0f", label, n);
            mctr_write_prefixed(vm, self, 0, msg, 1);
        } else {
            obj_set(co, label, v_num(0));
        }
        free(label);
        return v_undef();
    }
    if (!strcmp(name, "time") || !strcmp(name, "timeLog") || !strcmp(name, "timeEnd")) {
        Value lv = argc > 0 ? argv[0] : v_undef();
        char *label = (lv.t == V_UNDEF) ? xstrdup("default") : modn_arg(vm, 1, &lv, 0);
        if (!label) label = xstrdup("default");
        Value tobjv = get_property(vm, v_obj(self), "\001ctr_timers");
        if (vm_stopped(vm) || tobjv.t != V_OBJ || !tobjv.u.o) { mctr_take_ex(vm); tobjv = v_obj(obj_new(OBJ_OBJECT)); obj_set(self, "\001ctr_timers", tobjv); }
        Obj *to = tobjv.u.o;
        Value tv = get_property(vm, tobjv, label);
        if (vm_stopped(vm)) { mctr_take_ex(vm); tv = v_undef(); }
        if (!strcmp(name, "time")) {
            if (tv.t == V_NUM) {
                char msg[512]; snprintf(msg, sizeof(msg), "Warning: Label '%s' already exists for console.time()", label);
                mctr_write_prefixed(vm, self, 1, msg, 1);
            } else obj_set(to, label, v_num(mctr_now_ms()));
        } else if (tv.t != V_NUM) {
            char msg[512]; snprintf(msg, sizeof(msg), "Warning: No such label '%s' for console.timeEnd()", label);
            mctr_write_prefixed(vm, self, 1, msg, 1);
        } else {
            double el = mctr_now_ms() - tv.u.n;
            char msg[512]; snprintf(msg, sizeof(msg), "%s: %.3fms", label, el);
            Buf b; buf_init(&b); buf_append(&b, msg);
            if (!strcmp(name, "timeLog") && argc > 1) {
                char *extra = mctr_fmt_args(vm, argc - 1, argv + 1);
                if (extra && *extra) { buf_putc(&b, ' '); buf_append(&b, extra); }
                free(extra);
            }
            char *out = buf_take(&b);
            mctr_write_prefixed(vm, self, 0, out ? out : "", 1);
            free(out);
            if (!strcmp(name, "timeEnd")) obj_set(to, label, v_undef());
        }
        free(label);
        return v_undef();
    }
    if (!strcmp(name, "clear") || !strcmp(name, "profile") || !strcmp(name, "profileEnd") ||
        !strcmp(name, "timeStamp") || !strcmp(name, "context") || !strcmp(name, "createTask")) {
        if (!strcmp(name, "createTask")) return v_obj(obj_new(OBJ_OBJECT));
        return v_undef();
    }
    char *s = mctr_fmt_args(vm, argc, argv);
    mctr_write_prefixed(vm, self, is_err, s, 1);
    free(s);
    return v_undef();
}
static Value mctr_console_ctor(VM *vm, Value thisv, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor Console cannot be invoked without 'new'");
        return v_undef();
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (!self) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Value pv = mctr_console_proto(vm);
    if (pv.t == V_OBJ && pv.u.o && !self->proto) self->proto = pv.u.o;
    return mctr_console_new_instance(vm, self, argc, argv);
}
static Obj *mctr_make_console_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Value gc = env_get(vm->global, "console");
    if (gc.t == V_OBJ && gc.u.o) {
        for (Prop *p = gc.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001' || !strncmp(p->key, "__", 2)) continue;
            Value v = p->accessor ? v_undef() : p->val;
            obj_set(m, p->key, v);
        }
    }
    Value ctor = modn_new_fn("Console", 12800);
    if (ctor.t == V_OBJ && ctor.u.o) {
        Value pv = mctr_console_proto(vm);
        obj_set(ctor.u.o, "prototype", pv);
        if (pv.t == V_OBJ && pv.u.o) {
            obj_set(pv.u.o, "constructor", ctor);
            Prop *cp = obj_find_prop(pv.u.o, "constructor"); if (cp) cp->enumerable = 0;
        }
    }
    obj_set(m, "Console", ctor);
    modn_def(m, "timeStamp", 12821);
    {
        Value h1 = modx_fn(vm, "", 16936, v_undef());
        Value h2 = modx_fn(vm, "", 16937, v_undef());
        if (h1.t == V_OBJ && h1.u.o) mma_fn_meta(h1.u.o, "", 1);
        if (h2.t == V_OBJ && h2.u.o) mma_fn_meta(h2.u.o, "", 1);
        obj_define_data(m, "_stdoutErrorHandler", h1, 1, 0, 1);
        obj_define_data(m, "_stderrErrorHandler", h2, 1, 0, 1);
        obj_define_data(m, "_ignoreErrors", v_bool(1), 1, 0, 1);
        Obj *times = obj_new(OBJ_OBJECT);
        if (vm->object_proto) times->proto = vm->object_proto;
        obj_define_data(m, "_times", v_obj(times), 1, 0, 1);
        Value gso = modx_fn(vm, "get", 16932, v_undef());
        Value sso = modx_fn(vm, "set", 16933, v_undef());
        Value gse = modx_fn(vm, "get", 16934, v_undef());
        Value sse = modx_fn(vm, "set", 16935, v_undef());
        if (gso.t == V_OBJ && gso.u.o) mma_fn_meta(gso.u.o, "get", 0);
        if (sso.t == V_OBJ && sso.u.o) mma_fn_meta(sso.u.o, "set", 1);
        if (gse.t == V_OBJ && gse.u.o) mma_fn_meta(gse.u.o, "get", 0);
        if (sse.t == V_OBJ && sse.u.o) mma_fn_meta(sse.u.o, "set", 1);
        obj_define_accessor(m, "_stdout", gso, sso);
        obj_define_accessor(m, "_stderr", gse, sse);
        Prop *p = obj_find_prop(m, "_stdout"); if (p) { p->enumerable = 0; p->configurable = 1; }
        p = obj_find_prop(m, "_stderr"); if (p) { p->enumerable = 0; p->configurable = 1; }
    }
    return m;
}

/* ============================== repl module ============================== */
static Value mctr_repl_proto(VM *vm) {
    Value pv = mctr_hidden(vm, "\001repl_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *ee = NULL;
    Value ev = mod_node_builtin_exports(vm, "events");
    if (vm_stopped(vm)) mctr_take_ex(vm);
    if (ev.t == V_OBJ && ev.u.o) {
        Value eeC = get_property(vm, ev, "EventEmitter");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (eeC.t == V_OBJ && eeC.u.o) {
            Value eep = get_property(vm, eeC, "prototype");
            if (vm_stopped(vm)) mctr_take_ex(vm);
            if (eep.t == V_OBJ && eep.u.o) ee = eep.u.o;
        }
    }
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = ee ? ee : vm->object_proto;
    const char *names[] = {"close","defineCommand","displayPrompt","clearBufferedCommand","write","prompt","setPrompt","getPrompt","setupHistory",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 12848);
    Value out = v_obj(p);
    mctr_set_hidden(vm, "\001repl_proto", out);
    return out;
}
static void mctr_repl_emit(VM *vm, Value server, const char *evname, int argc, Value *argv) {
    /* emit via events helper */
    Value args[16];
    if (argc > 15) argc = 15;
    args[0] = v_str(evname);
    for (int i = 0; i < argc; i++) args[i + 1] = argv[i];
    modn_events_method(vm, server, argc + 1, args, 4001, "emit");
    if (vm_stopped(vm)) { Value ex = mctr_take_ex(vm); free(mctr_ex_text(vm, ex)); }
}
static void mctr_repl_prompt(VM *vm, Value server) {
    Value pr = get_property(vm, server, "\001repl_prompt_text");
    if (vm_stopped(vm)) { mctr_take_ex(vm); pr = v_str("> "); }
    if (pr.t != V_STR) pr = v_str("> ");
    Value out = get_property(vm, server, "output");
    if (vm_stopped(vm)) { mctr_take_ex(vm); out = v_undef(); }
    mctr_stream_write(vm, out, pr.u.s ? pr.u.s : "> ", 0);
}
static void mctr_repl_print_result(VM *vm, Value server, Value result) {
    Value ign = get_property(vm, server, "ignoreUndefined");
    if (vm_stopped(vm)) { mctr_take_ex(vm); ign = v_bool(0); }
    if (result.t == V_UNDEF && ign.t == V_BOOL && ign.u.b) return;
    Value iv = modn_inspect_value(vm, result, 2);
    if (vm_stopped(vm)) { mctr_take_ex(vm); iv = v_str("undefined"); }
    Buf b; buf_init(&b);
    buf_append(&b, iv.t == V_STR && iv.u.s ? iv.u.s : "");
    buf_putc(&b, '\n');
    char *s = buf_take(&b);
    Value out = get_property(vm, server, "output");
    if (vm_stopped(vm)) { mctr_take_ex(vm); out = v_undef(); }
    mctr_stream_write(vm, out, s ? s : "\n", 0);
    free(s);
}
static void mctr_repl_print_error(VM *vm, Value server, Value err) {
    char *t = mctr_ex_text(vm, err);
    Buf b; buf_init(&b);
    buf_append(&b, "Uncaught ");
    buf_append(&b, t ? t : "Error");
    buf_putc(&b, '\n');
    char *s = buf_take(&b);
    Value out = get_property(vm, server, "output");
    if (vm_stopped(vm)) { mctr_take_ex(vm); out = v_undef(); }
    mctr_stream_write(vm, out, s ? s : "Uncaught Error\n", 0);
    free(s); free(t);
}
static void mctr_repl_eval_cb(VM *vm, Value server, Value err, Value result) {
    int had_err = (err.t != V_UNDEF && err.t != V_NULL);
    if (had_err) mctr_repl_print_error(vm, server, err);
    else mctr_repl_print_result(vm, server, result);
    mctr_repl_emit(vm, server, "line", 0, NULL);
    mctr_repl_prompt(vm, server);
}
static Value mctr_repl_eval_in_ctx(VM *vm, Value server, const char *code) {
    Value useg = get_property(vm, server, "useGlobal");
    if (vm_stopped(vm)) { mctr_take_ex(vm); useg = v_bool(0); }
    ModmoreVmCtx *ctx = NULL;
    if (!(useg.t == V_BOOL && useg.u.b)) {
        Value cv = get_property(vm, server, "context");
        if (vm_stopped(vm)) { mctr_take_ex(vm); cv = v_undef(); }
        int idx = modmore_vm_ctx_index(vm, cv);
        if (idx >= 0) ctx = &modmore_vm_ctxs[idx];
    }
    Value r = modmore_vm_eval(vm, code, ctx);
    if (vm_stopped(vm)) {
        Value ex = mctr_take_ex(vm);
        mctr_repl_print_error(vm, server, ex);
        mctr_repl_prompt(vm, server);
        return v_undef();
    }
    mctr_repl_print_result(vm, server, r);
    mctr_repl_prompt(vm, server);
    return v_undef();
}
static void mctr_repl_process_line(VM *vm, Value server, const char *line);
static Value mctr_repl_make_command(VM *vm, Value server, const char *rest, Value result, int called) {
    /* Called by custom eval callback (mode 12841). */
    Obj *self = server.u.o;
    obj_set(self, "\001repl_cb_called", v_bool(1));
    obj_set(self, "\001repl_cb_err", v_undef());
    obj_set(self, "\001repl_cb_res", result);
    return v_undef();
}
static Value mctr_repl_called_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name;
    Value data = modx_fn_data(vm, fn);
    if (data.t == V_OBJ && data.u.o && mode >= 12841 && mode < 12842) {
        Obj *srv = data.u.o;
        Value err = argc > 0 ? argv[0] : v_undef();
        Value res = argc > 1 ? argv[1] : v_undef();
        if (err.t != V_UNDEF && err.t != V_NULL) {
            mctr_repl_print_error(vm, v_obj(srv), err);
            mctr_repl_prompt(vm, v_obj(srv));
            return v_undef();
        }
        mctr_repl_print_result(vm, v_obj(srv), res);
        mctr_repl_emit(vm, v_obj(srv), "line", 0, NULL);
        mctr_repl_prompt(vm, v_obj(srv));
        return v_undef();
    }
    return v_undef();
}
static Value mctr_repl_default_help(VM *vm, Value server, const char *cmd, const char *rest) {
    (void)server; (void)rest;
    Value out = get_property(vm, server, "output");
    if (vm_stopped(vm)) { mctr_take_ex(vm); out = v_undef(); }
    if (!strcmp(cmd, "exit")) {
        Value closef = get_property(vm, server, "close");
        if (vm_stopped(vm)) { mctr_take_ex(vm); closef = v_undef(); }
        if (value_is_callable_value(closef)) {
            call_value(vm, closef, server, 0, NULL);
            if (vm_stopped(vm)) mctr_take_ex(vm);
        }
        return v_undef();
    }
    if (!strcmp(cmd, "help")) {
        Value cmds = get_property(vm, server, "commands");
        if (vm_stopped(vm)) { mctr_take_ex(vm); cmds = v_undef(); }
        Buf hb; buf_init(&hb);
        if (cmds.t == V_OBJ && cmds.u.o) {
            Obj *co = cmds.u.o;
            int n = 0;
            char **ks = (char **)calloc((size_t)(co->props ? 256 : 1), sizeof(char *));
            for (Prop *pp = co->props; pp && n < 256; pp = pp->next) {
                if (!pp->key || pp->key[0] == '\001') continue;
                ks[n++] = xstrdup(pp->key);
            }
            for (int i = 1; i < n; i++) {
                char *tmp = ks[i]; int j = i - 1;
                while (j >= 0 && strcmp(ks[j], tmp) > 0) { ks[j + 1] = ks[j]; j--; }
                ks[j + 1] = tmp;
            }
            for (int i = 0; i < n; i++) {
                Value cobj = get_property(vm, v_obj(co), ks[i]);
                if (vm_stopped(vm)) { mctr_take_ex(vm); cobj = v_undef(); }
                Value hv = cobj.t == V_OBJ && cobj.u.o ? get_property(vm, cobj, "help") : v_undef();
                if (vm_stopped(vm)) { mctr_take_ex(vm); hv = v_undef(); }
                const char *hs = hv.t == V_STR && hv.u.s ? hv.u.s : "";
                char prefix[160]; snprintf(prefix, sizeof(prefix), ".%-8s", ks[i]);
                buf_append(&hb, prefix); buf_append(&hb, hs); buf_putc(&hb, '\n');
                free(ks[i]);
            }
            free(ks);
        }
        buf_append(&hb, "\nPress Ctrl+C to abort current expression, Ctrl+D to exit the REPL\n");
        char *hs = buf_take(&hb);
        mctr_stream_write(vm, out, hs ? hs : "", 0);
        free(hs);
        mctr_repl_prompt(vm, server);
        return v_undef();
    }
    if (!strcmp(cmd, "clear")) {
        Value useg = get_property(vm, server, "useGlobal");
        if (vm_stopped(vm)) { mctr_take_ex(vm); useg = v_bool(0); }
        if (!(useg.t == V_BOOL && useg.u.b)) {
            Value oldc = get_property(vm, server, "context");
            if (vm_stopped(vm)) { mctr_take_ex(vm); oldc = v_undef(); }
            if (oldc.t == V_OBJ && oldc.u.o) {
                /* clear own user properties */
                Obj *o = oldc.u.o;
                Prop **pp = &o->props;
                while (*pp) {
                    Prop *p = *pp;
                    if (!p->key || !*p->key || p->key[0] != '\001') { *pp = p->next; continue; }
                    pp = &p->next;
                }
            }
        }
        mctr_repl_prompt(vm, server);
        return v_undef();
    }
    if (!strcmp(cmd, "break")) { mctr_repl_prompt(vm, server); return v_undef(); }
    if (!strcmp(cmd, "load")) {
        char *fn = xstrdup(rest ? rest : "");
        char *p = fn; while (*p == ' ') p++;
        size_t l = strlen(p); while (l && (p[l-1] == ' ' || p[l-1] == '\n' || p[l-1] == '\r')) p[--l] = 0;
        FILE *f = *p ? fopen(p, "rb") : NULL;
        if (!f) {
            char msg[1200]; snprintf(msg, sizeof(msg), "Failed to load:%s: No such file or directory\n", p);
            mctr_stream_write(vm, out, msg, 0);
        } else {
            fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
            if (sz < 0) sz = 0;
            if (sz > 1024 * 1024) sz = 1024 * 1024;
            char *buf = (char *)xmalloc((size_t)sz + 1);
            size_t rd = fread(buf, 1, (size_t)sz, f); buf[rd] = 0; fclose(f);
            /* evaluate whole file in separate context */
            Value cv = get_property(vm, server, "context");
            if (vm_stopped(vm)) { mctr_take_ex(vm); cv = v_undef(); }
            ModmoreVmCtx *ctx = NULL;
            int idx = modmore_vm_ctx_index(vm, cv);
            if (idx >= 0) ctx = &modmore_vm_ctxs[idx];
            modmore_vm_eval(vm, buf, ctx);
            if (vm_stopped(vm)) { Value ex = mctr_take_ex(vm); mctr_repl_print_error(vm, server, ex); }
            free(buf);
        }
        free(fn);
        mctr_repl_prompt(vm, server);
        return v_undef();
    }
    if (!strcmp(cmd, "save")) {
        mctr_stream_write(vm, out, "Invalid REPL keyword\n", 0);
        mctr_repl_prompt(vm, server);
        return v_undef();
    }
    mctr_stream_write(vm, out, "Invalid REPL keyword\n", 0);
    mctr_repl_prompt(vm, server);
    return v_undef();
}
static void mctr_repl_process_line(VM *vm, Value server, const char *line) {
    if (line && line[0] == '.') {
        const char *p = line + 1;
        const char *sp = p;
        while (*sp && *sp != ' ' && *sp != '\t' && *sp != '\r' && *sp != '\n') sp++;
        char cmd[128];
        size_t cl = (size_t)(sp - p); if (cl >= sizeof(cmd)) cl = sizeof(cmd) - 1;
        memcpy(cmd, p, cl); cmd[cl] = 0;
        const char *rest = sp;
        while (*rest == ' ' || *rest == '\t') rest++;
        Value cmds = get_property(vm, server, "commands");
        if (vm_stopped(vm)) { mctr_take_ex(vm); cmds = v_undef(); }
        if (cmds.t == V_OBJ && cmds.u.o) {
            Value cobj = get_property(vm, cmds, cmd);
            if (vm_stopped(vm)) { mctr_take_ex(vm); cobj = v_undef(); }
            if (cobj.t == V_OBJ && cobj.u.o) {
                Value act = get_property(vm, cobj, "action");
                if (vm_stopped(vm)) { mctr_take_ex(vm); act = v_undef(); }
                if (value_is_callable_value(act)) {
                    Value arg = v_str(rest);
                    call_value(vm, act, server, 1, &arg);
                    if (vm_stopped(vm)) {
                        Value ex = mctr_take_ex(vm);
                        mctr_repl_print_error(vm, server, ex);
                    }
                    Value clv = get_property(vm, server, "\001repl_closed");
                    if (vm_stopped(vm)) { mctr_take_ex(vm); clv = v_bool(0); }
                    if (!(clv.t == V_BOOL && clv.u.b)) mctr_repl_prompt(vm, server);
                    return;
                }
            }
        }
        mctr_repl_default_help(vm, server, cmd, rest);
        return;
    }
    /* default or custom evaluation */
    Value evalfn = get_property(vm, server, "eval");
    if (vm_stopped(vm)) { mctr_take_ex(vm); evalfn = v_undef(); }
    if (value_is_callable_value(evalfn)) {
        Value ctx = get_property(vm, server, "context");
        if (vm_stopped(vm)) { mctr_take_ex(vm); ctx = v_undef(); }
        Buf b; buf_init(&b); buf_append(&b, line ? line : ""); buf_putc(&b, '\n');
        char *code = buf_take(&b);
        Value cb = modx_fn(vm, "replEvalCallback", 12841, server);
        Value ecv = get_property(vm, server, "\001repl_eval_count");
        if (vm_stopped(vm)) { mctr_take_ex(vm); ecv = v_num(0); }
        double ecn = (ecv.t == V_NUM ? ecv.u.n : 0) + 1;
        obj_set(server.u.o, "\001repl_eval_count", v_num(ecn));
        char fname[32]; snprintf(fname, sizeof(fname), "REPL%.0f", ecn);
        Value args[4]; args[0] = v_str(code ? code : ""); args[1] = ctx; args[2] = v_str(fname); args[3] = cb;
        obj_set(server.u.o, "\001repl_cb_called", v_bool(0));
        Value rv = call_value(vm, evalfn, server, 4, args);
        if (vm_stopped(vm)) {
            Value ex = mctr_take_ex(vm);
            mctr_repl_print_error(vm, server, ex);
            mctr_repl_prompt(vm, server);
        } else if (rv.t != V_UNDEF) {
            Value called = get_property(vm, server, "\001repl_cb_called");
            if (vm_stopped(vm)) { mctr_take_ex(vm); called = v_bool(0); }
            if (!(called.t == V_BOOL && called.u.b)) {
                mctr_repl_print_result(vm, server, rv);
                mctr_repl_prompt(vm, server);
            }
        }
        free(code);
        return;
    }
    mctr_repl_eval_in_ctx(vm, server, line ? line : "");
}
static Value mctr_repl_line_handler(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)mode; (void)name;
    Value data = modx_fn_data(vm, fn);
    if (data.t == V_OBJ && data.u.o) {
        char *line = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        if (line) { mctr_repl_process_line(vm, data, line); free(line); }
    }
    return v_undef();
}
static void mctr_repl_init(VM *vm, Obj *self, int argc, Value *argv) {
    Value opts = argc > 0 ? argv[0] : v_undef();
    char *prompt = xstrdup("> ");
    Value input = v_undef(), output = v_undef(), context = v_undef();
    int terminal = 1, useglobal = 0, ignore_undef = 0;
    Value evalfn = v_undef();
    if (opts.t == V_OBJ && opts.u.o) {
        Value pv = get_property(vm, opts, "prompt"); if (vm_stopped(vm)) mctr_take_ex(vm);
        else if (pv.t == V_STR && pv.u.s) { free(prompt); prompt = xstrdup(pv.u.s); }
        Value iv = get_property(vm, opts, "input"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (iv.t == V_OBJ) input = iv;
        Value ov = get_property(vm, opts, "output"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (ov.t == V_OBJ) output = ov;
        Value cv = get_property(vm, opts, "context"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (cv.t == V_OBJ) context = cv;
        Value tv = get_property(vm, opts, "terminal"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (tv.t != V_UNDEF) terminal = value_to_bool(tv);
        Value uv = get_property(vm, opts, "useGlobal"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (uv.t != V_UNDEF) useglobal = value_to_bool(uv);
        Value igv = get_property(vm, opts, "ignoreUndefined"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (igv.t != V_UNDEF) ignore_undef = value_to_bool(igv);
        Value efv = get_property(vm, opts, "eval"); if (vm_stopped(vm)) mctr_take_ex(vm); else if (value_is_callable_value(efv)) evalfn = efv;
    }
    if (output.t == V_UNDEF) {
        Value pv = env_get(vm->global, "process");
        if (pv.t == V_OBJ && pv.u.o) {
            Value ov = get_property(vm, pv, "stdout");
            if (vm_stopped(vm)) mctr_take_ex(vm); else output = ov;
        }
    }
    if (context.t == V_UNDEF) {
        if (useglobal) {
            Value gt = env_get(vm->global, "globalThis");
            if (vm_stopped(vm)) mctr_take_ex(vm);
            context = gt.t == V_OBJ ? gt : v_obj(obj_new(OBJ_OBJECT));
        } else {
            Obj *sb = obj_new(OBJ_OBJECT);
            if (vm->object_proto) sb->proto = vm->object_proto;
            Obj *c = modmore_vm_make_context(vm, v_obj(sb));
            if (vm_stopped(vm)) mctr_take_ex(vm);
            context = c ? v_obj(c) : v_obj(sb);
        }
    } else if (!useglobal) {
        Obj *c = modmore_vm_make_context(vm, context);
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (c) context = v_obj(c);
    }
    obj_set(self, "\001repl_prompt_text", v_str(prompt));
    obj_set(self, "input", input);
    obj_set(self, "output", output);
    obj_set(self, "context", context);
    obj_set(self, "terminal", v_bool(terminal));
    obj_set(self, "useGlobal", v_bool(useglobal));
    obj_set(self, "ignoreUndefined", v_bool(ignore_undef));
    obj_set(self, "replMode", v_bool(1));
    obj_set(self, "lastEval", v_undef());
    obj_set(self, "eval", evalfn);
    obj_set(self, "\001repl_closed", v_bool(0));
    obj_set(self, "\001repl_input_obj", input);
    Value cmds = v_obj(obj_new(OBJ_OBJECT));
    const char *cn[] = {"break","clear","exit","help","save","load"};
    const char *ch[] = {"Sometimes you get stuck, this gets you out","Break, and also clear the local context","Exit the REPL","Print this help message","Save all evaluated commands in this REPL session to a file","Load JS from a file into the REPL session"};
    for (int i = 0; i < 6; i++) {
        Obj *c = obj_new(OBJ_OBJECT);
        obj_set(c, "help", v_str(ch[i]));
        obj_set(cmds.u.o, cn[i], v_obj(c));
    }
    obj_set(self, "commands", cmds);
    /* create readline interface if input looks stream-like */
    Value rl = v_undef();
    if ((input.t == V_OBJ && input.u.o) || (output.t == V_OBJ && output.u.o)) {
        Value rlm = mod_node_builtin_exports(vm, "readline");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (rlm.t == V_OBJ && rlm.u.o) {
            Value ci = get_property(vm, rlm, "createInterface");
            if (vm_stopped(vm)) mctr_take_ex(vm);
            if (value_is_callable_value(ci)) {
                Obj *ro = obj_new(OBJ_OBJECT);
                obj_set(ro, "input", input);
                obj_set(ro, "output", output);
                obj_set(ro, "terminal", v_bool(0));
                Value rarg = v_obj(ro);
                rl = call_value(vm, ci, rlm, 1, &rarg);
                if (vm_stopped(vm)) { Value ex = mctr_take_ex(vm); free(mctr_ex_text(vm, ex)); rl = v_undef(); }
            }
        }
    }
    obj_set(self, "\001repl_rl", rl);
    if (rl.t == V_OBJ && rl.u.o) {
        Value on = get_property(vm, rl, "on");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (value_is_callable_value(on)) {
            Value h = modx_fn(vm, "replLine", 12845, v_obj(self));
            Value a[2]; a[0] = v_str("line"); a[1] = h;
            call_value(vm, on, rl, 2, a);
            if (vm_stopped(vm)) mctr_take_ex(vm);
            Value chd = modx_fn(vm, "replClose", 12846, v_obj(self));
            a[0] = v_str("close"); a[1] = chd;
            call_value(vm, on, rl, 2, a);
            if (vm_stopped(vm)) mctr_take_ex(vm);
        }
    }
    free(prompt);
    mctr_repl_prompt(vm, v_obj(self));
}
static Value mctr_repl_ctor(VM *vm, Value thisv, int argc, Value *argv) {
    if (!vm->native_constructing) {
        vm_throw_type(vm, "Class constructor ReplServer cannot be invoked without 'new'");
        return v_undef();
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (!self) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Value pv = mctr_repl_proto(vm);
    if (pv.t == V_OBJ && pv.u.o && !self->proto) self->proto = pv.u.o;
    mctr_repl_init(vm, self, argc, argv);
    return v_obj(self);
}
static Value mctr_repl_close(VM *vm, Value server) {
    if (server.t != V_OBJ || !server.u.o) return v_undef();
    Value closed = get_property(vm, server, "\001repl_closed");
    if (vm_stopped(vm)) { mctr_take_ex(vm); closed = v_bool(0); }
    if (closed.t == V_BOOL && closed.u.b) return v_undef();
    obj_set(server.u.o, "\001repl_closed", v_bool(1));
    Value rl = get_property(vm, server, "\001repl_rl");
    if (vm_stopped(vm)) { mctr_take_ex(vm); rl = v_undef(); }
    if (rl.t == V_OBJ && rl.u.o) {
        Value cf = get_property(vm, rl, "close");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (value_is_callable_value(cf)) {
            call_value(vm, cf, rl, 0, NULL);
            if (vm_stopped(vm)) mctr_take_ex(vm);
        }
    }
    mctr_repl_emit(vm, server, "exit", 0, NULL);
    return v_undef();
}
static Value mctr_repl_method(VM *vm, Value thisv, int argc, Value *argv, const char *name) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (!strcmp(name, "close")) return mctr_repl_close(vm, thisv);
    if (!strcmp(name, "displayPrompt")) { mctr_repl_prompt(vm, thisv); return v_undef(); }
    if (!strcmp(name, "prompt")) { mctr_repl_prompt(vm, thisv); return v_undef(); }
    if (!strcmp(name, "setPrompt")) {
        if (argc > 0 && argv[0].t != V_UNDEF) {
            char *s = modn_arg(vm, argc, argv, 0);
            obj_set(thisv.u.o, "\001repl_prompt_text", v_str(s ? s : "> "));
            free(s);
        }
        return v_undef();
    }
    if (!strcmp(name, "getPrompt")) {
        Value pv = get_property(vm, thisv, "\001repl_prompt_text");
        return pv.t == V_STR ? pv : v_str("> ");
    }
    if (!strcmp(name, "clearBufferedCommand")) return v_undef();
    if (!strcmp(name, "write")) {
        char *s = modn_arg(vm, argc, argv, 0);
        const char *p = s ? s : "";
        while (*p) {
            const char *nl = p;
            while (*nl && *nl != '\n' && *nl != '\r') nl++;
            size_t ln = (size_t)(nl - p);
            char *line = (char *)xmalloc(ln + 1);
            memcpy(line, p, ln); line[ln] = 0;
            if (ln > 0) mctr_repl_process_line(vm, thisv, line);
            free(line);
            if (*nl == '\r' && nl[1] == '\n') nl++;
            if (*nl) nl++;
            p = nl;
        }
        free(s);
        return v_undef();
    }
    if (!strcmp(name, "defineCommand")) {
        if (argc < 2 || argv[0].t != V_STR || argv[1].t != V_OBJ || !argv[1].u.o) {
            vm_throw_type(vm, "The \"keyword\" and \"cmd\" arguments are required");
            return v_undef();
        }
        Value cmds = get_property(vm, thisv, "commands");
        if (vm_stopped(vm) || cmds.t != V_OBJ || !cmds.u.o) {
            if (vm_stopped(vm)) mctr_take_ex(vm);
            cmds = v_obj(obj_new(OBJ_OBJECT));
            obj_set(thisv.u.o, "commands", cmds);
        }
        Obj *entry = obj_new(OBJ_OBJECT);
        Value hv = get_property(vm, argv[1], "help");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        obj_set(entry, "help", hv.t == V_STR ? hv : v_str(""));
        Value av = get_property(vm, argv[1], "action");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        if (value_is_callable_value(av)) {
            /* wrap action into mode 12844 so this is server and arg is rest */
            Obj *wrapdata = obj_new(OBJ_OBJECT);
            obj_set(wrapdata, "action", av);
            obj_set(wrapdata, "server", thisv);
            Value wrap = modx_fn(vm, "commandAction", 12844, v_obj(wrapdata));
            obj_set(entry, "action", wrap);
        }
        const char *kw = argv[0].u.s ? argv[0].u.s : "";
        if (kw[0] == '.') kw++;
        obj_set(cmds.u.o, kw, v_obj(entry));
        return v_undef();
    }
    if (!strcmp(name, "setupHistory")) {
        Value args[3]; args[0] = argc > 0 ? argv[0] : v_str(""); args[1] = modx_fn(vm, "historyCb", 12847, thisv); args[2] = v_undef();
        call_value(vm, args[1], thisv, 2, args);
        return v_undef();
    }
    return v_undef();
}
static Value mctr_repl_start(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Obj *self = obj_new(OBJ_OBJECT);
    Value pv = mctr_repl_proto(vm);
    if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
    mctr_repl_init(vm, self, argc, argv);
    return v_obj(self);
}
static Obj *mctr_make_repl_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "start", 12842);
    Value ctor = modn_new_fn("ReplServer", 12840);
    if (ctor.t == V_OBJ && ctor.u.o) {
        Value pv = mctr_repl_proto(vm);
        obj_set(ctor.u.o, "prototype", pv);
        if (pv.t == V_OBJ && pv.u.o) {
            obj_set(pv.u.o, "constructor", ctor);
            Prop *cp = obj_find_prop(pv.u.o, "constructor"); if (cp) cp->enumerable = 0;
        }
    }
    obj_set(m, "ReplServer", ctor);
    return m;
}

/* ============================== node:test module ============================== */
static Value mctr_test_proto(VM *vm) {
    Value pv = mctr_hidden(vm, "\001test_ctx_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    const char *names[] = {"plan","diagnostic","pass","fail","skip","todo","test",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 12870);
    Value out = v_obj(p);
    mctr_set_hidden(vm, "\001test_ctx_proto", out);
    return out;
}
static Value mctr_test_state(VM *vm) {
    Value st = mctr_hidden(vm, "\001test_state");
    if (st.t == V_OBJ && st.u.o) return st;
    Obj *s = obj_new(OBJ_OBJECT);
    if (vm->object_proto) s->proto = vm->object_proto;
    Obj *root = obj_new(OBJ_OBJECT);
    obj_set(root, "kind", v_str("suite"));
    obj_set(root, "name", v_str(""));
    obj_set(root, "entries", v_obj(obj_new(OBJ_ARRAY)));
    Obj *hooks = obj_new(OBJ_OBJECT);
    obj_set(hooks, "before", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(hooks, "after", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(hooks, "beforeEach", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(hooks, "afterEach", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(root, "hooks", v_obj(hooks));
    obj_set(s, "root", v_obj(root));
    Obj *stack = obj_new(OBJ_ARRAY);
    array_push_raw(stack, v_obj(root));
    obj_set(s, "stack", v_obj(stack));
    obj_set(s, "scheduled", v_bool(0));
    obj_set(s, "started", v_bool(0));
    obj_set(s, "running", v_bool(0));
    obj_set(s, "waiting", v_bool(0));
    obj_set(s, "idx", v_num(0));
    obj_set(s, "ops", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(s, "tests", v_num(0));
    obj_set(s, "suites", v_num(0));
    obj_set(s, "passed", v_num(0));
    obj_set(s, "failed", v_num(0));
    obj_set(s, "skipped", v_num(0));
    obj_set(s, "todo", v_num(0));
    obj_set(s, "hasOnly", v_bool(0));
    obj_set(s, "\001in_then", v_bool(0));
    obj_set(s, "\001duration_ms", v_num(0));
    Value out = v_obj(s);
    mctr_set_hidden(vm, "\001test_state", out);
    return out;
}
static void mctr_test_write(VM *vm, const char *s) {
    (void)vm;
    if (!s) return;
    fwrite(s, 1, strlen(s), stdout);
    fflush(stdout);
}
static Value mctr_test_mock_state(VM *vm) {
    Value m = mctr_hidden(vm, "\001test_mock_state");
    if (m.t == V_OBJ && m.u.o) return m;
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "restores", v_obj(obj_new(OBJ_ARRAY)));
    Value out = v_obj(o);
    mctr_set_hidden(vm, "\001test_mock_state", out);
    return out;
}
static Value mctr_test_mock_object(VM *vm) {
    Value m = mctr_hidden(vm, "\001test_mock_export");
    if (m.t == V_OBJ && m.u.o) return m;
    Obj *o = obj_new(OBJ_OBJECT);
    const char *names[] = {"fn","method","restoreAll","reset","timers",NULL};
    for (int i = 0; names[i]; i++) modn_def(o, names[i], 12860);
    Obj *timers = obj_new(OBJ_OBJECT);
    const char *tn[] = {"enable","disable","tick","reset","setTime",NULL};
    for (int i = 0; tn[i]; i++) modn_def(timers, tn[i], 12897);
    obj_set(o, "timers", v_obj(timers));
    Value out = v_obj(o);
    mctr_set_hidden(vm, "\001test_mock_export", out);
    return out;
}
static void mctr_test_schedule(VM *vm) {
    Value st = mctr_test_state(vm);
    Value sch = get_property(vm, st, "scheduled");
    if (vm_stopped(vm)) { mctr_take_ex(vm); sch = v_bool(0); }
    if (sch.t == V_BOOL && sch.u.b) return;
    obj_set(st.u.o, "scheduled", v_bool(1));
    task_push_fn(vm, modx_fn(vm, "testRunner", 12850, st), 0, NULL);
}
static Value mctr_test_current_suite(VM *vm, Value st) {
    Value stack = get_property(vm, st, "stack");
    if (vm_stopped(vm) || stack.t != V_OBJ || !stack.u.o || stack.u.o->type != OBJ_ARRAY || stack.u.o->len <= 0) {
        if (vm_stopped(vm)) mctr_take_ex(vm);
        return get_property(vm, st, "root");
    }
    return stack.u.o->items[stack.u.o->len - 1];
}
static int mctr_test_get_flag(VM *vm, Value opts, const char *key) {
    if (opts.t != V_OBJ || !opts.u.o) return 0;
    Value v = get_property(vm, opts, key);
    if (vm_stopped(vm)) { mctr_take_ex(vm); return 0; }
    return value_to_bool(v);
}
static Value mctr_test_reg(VM *vm, int argc, Value *argv, int kind, int force_skip, int force_todo, int force_only) {
    /* kind: 0 test, 1 describe, 2 hook: force_skip encodes hook kind */
    Value st = mctr_test_state(vm);
    if (kind == 2) {
        int hk = force_skip; /* 0 before 1 after 2 beforeEach 3 afterEach */
        int argi = 0;
        if (argc > 1 && argv[0].t == V_OBJ && argv[0].u.o && value_is_callable_value(argv[1])) argi = 1;
        if (argc <= argi || !value_is_callable_value(argv[argi])) {
            vm_throw_type(vm, "The \"fn\" argument must be of type function");
            return v_undef();
        }
        Value suite = mctr_test_current_suite(vm, st);
        Value hooks = get_property(vm, suite, "hooks");
        if (vm_stopped(vm)) { mctr_take_ex(vm); hooks = v_undef(); }
        const char *hn[] = {"before","after","beforeEach","afterEach"};
        Value arr = get_property(vm, hooks, hn[hk]);
        if (vm_stopped(vm)) { mctr_take_ex(vm); arr = v_undef(); }
        if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) array_push_raw(arr.u.o, argv[argi]);
        mctr_test_schedule(vm);
        return v_undef();
    }
    const char *name = "";
    int argi = 0;
    if (argc > argi && argv[argi].t == V_STR) { name = argv[argi].u.s ? argv[argi].u.s : ""; argi++; }
    Value opts = v_undef();
    if (argc > argi && argv[argi].t == V_OBJ && argv[argi].u.o && !value_is_callable_value(argv[argi])) {
        opts = argv[argi]; argi++;
    }
    Value fn = (argc > argi) ? argv[argi] : v_undef();
    int skip = force_skip || mctr_test_get_flag(vm, opts, "skip");
    int todo = force_todo || mctr_test_get_flag(vm, opts, "todo");
    int only = force_only || mctr_test_get_flag(vm, opts, "only");
    if (only) obj_set(st.u.o, "hasOnly", v_bool(1));
    Value suite = mctr_test_current_suite(vm, st);
    Value entries = get_property(vm, suite, "entries");
    if (vm_stopped(vm) || entries.t != V_OBJ || !entries.u.o) {
        if (vm_stopped(vm)) mctr_take_ex(vm);
        entries = v_obj(obj_new(OBJ_ARRAY));
        obj_set(suite.u.o, "entries", entries);
    }
    Obj *entry = obj_new(OBJ_OBJECT);
    obj_set(entry, "kind", v_str(kind == 0 ? "test" : "suite"));
    obj_set(entry, "name", v_str(name));
    obj_set(entry, "fn", fn);
    obj_set(entry, "skip", v_bool(skip));
    obj_set(entry, "todo", v_bool(todo));
    obj_set(entry, "only", v_bool(only));
    if (kind == 1) {
        obj_set(entry, "entries", v_obj(obj_new(OBJ_ARRAY)));
        Obj *hooks = obj_new(OBJ_OBJECT);
        const char *hn[] = {"before","after","beforeEach","afterEach"};
        for (int i = 0; i < 4; i++) obj_set(hooks, hn[i], v_obj(obj_new(OBJ_ARRAY)));
        obj_set(entry, "hooks", v_obj(hooks));
    }
    array_push_raw(entries.u.o, v_obj(entry));
    if (kind == 0 && fn.t != V_UNDEF && !value_is_callable_value(fn)) {
        vm_throw_type(vm, "The \"fn\" argument must be of type function");
        return v_undef();
    }
    if (kind == 1) {
        Value stack = get_property(vm, st, "stack");
        if (value_is_callable_value(fn)) {
            array_push_raw(stack.u.o, v_obj(entry));
            call_value(vm, fn, v_undef(), 0, NULL);
            if (vm_stopped(vm)) {
                Value ex = mctr_take_ex(vm);
                obj_set(entry, "\001error", ex);
            }
            /* pop */
            Value stk2 = get_property(vm, st, "stack");
            if (stk2.t == V_OBJ && stk2.u.o && stk2.u.o->type == OBJ_ARRAY && stk2.u.o->len > 1) stk2.u.o->len--;
        }
    }
    mctr_test_schedule(vm);
    return v_undef();
}

/* Flatten suite tree into ops array. hooks chains are JS arrays. */
static void mctr_copy_arr(VM *vm, Value src, Obj *dst) {
    if (src.t != V_OBJ || !src.u.o || src.u.o->type != OBJ_ARRAY) return;
    for (int i = 0; i < src.u.o->len; i++) array_push_raw(dst, src.u.o->items[i]);
    (void)vm;
}
static void mctr_copy_rev_arr(VM *vm, Value src, Obj *dst) {
    if (src.t != V_OBJ || !src.u.o || src.u.o->type != OBJ_ARRAY) return;
    for (int i = src.u.o->len - 1; i >= 0; i--) array_push_raw(dst, src.u.o->items[i]);
    (void)vm;
}
static void mctr_flatten(VM *vm, Value frame, int inh_skip, int inh_todo, int inh_only, int has_only, Value be, Value ae, Obj *ops, int *suites) {
    Value fskip = get_property(vm, frame, "skip");
    if (vm_stopped(vm)) { mctr_take_ex(vm); fskip = v_bool(0); }
    int skip = inh_skip || (fskip.t == V_BOOL && fskip.u.b);
    Value ftodo = get_property(vm, frame, "todo");
    if (vm_stopped(vm)) { mctr_take_ex(vm); ftodo = v_bool(0); }
    int todo = inh_todo || (ftodo.t == V_BOOL && ftodo.u.b);
    Value fonly = get_property(vm, frame, "only");
    if (vm_stopped(vm)) { mctr_take_ex(vm); fonly = v_bool(0); }
    int only = inh_only || (fonly.t == V_BOOL && fonly.u.b);
    Value ferr = get_property(vm, frame, "\001error");
    if (vm_stopped(vm)) { mctr_take_ex(vm); ferr = v_undef(); }
    if (ferr.t != V_UNDEF) {
        Obj *op = obj_new(OBJ_OBJECT);
        obj_set(op, "kind", v_str("error"));
        obj_set(op, "name", get_property(vm, frame, "name"));
        if (vm_stopped(vm)) { mctr_take_ex(vm); obj_set(op, "name", v_str("")); }
        obj_set(op, "error", ferr);
        array_push_raw(ops, v_obj(op));
    }
    Value hooks = get_property(vm, frame, "hooks");
    if (vm_stopped(vm)) { mctr_take_ex(vm); hooks = v_undef(); }
    Value before = hooks.t == V_OBJ && hooks.u.o ? get_property(vm, hooks, "before") : v_undef();
    if (vm_stopped(vm)) { mctr_take_ex(vm); before = v_undef(); }
    Value after = hooks.t == V_OBJ && hooks.u.o ? get_property(vm, hooks, "after") : v_undef();
    if (vm_stopped(vm)) { mctr_take_ex(vm); after = v_undef(); }
    Value beforeEach = hooks.t == V_OBJ && hooks.u.o ? get_property(vm, hooks, "beforeEach") : v_undef();
    if (vm_stopped(vm)) { mctr_take_ex(vm); beforeEach = v_undef(); }
    Value afterEach = hooks.t == V_OBJ && hooks.u.o ? get_property(vm, hooks, "afterEach") : v_undef();
    if (vm_stopped(vm)) { mctr_take_ex(vm); afterEach = v_undef(); }
    if (before.t == V_OBJ && before.u.o && before.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < before.u.o->len; i++) {
            Obj *op = obj_new(OBJ_OBJECT);
            obj_set(op, "kind", v_str("hook"));
            obj_set(op, "name", v_str("before all hook"));
            obj_set(op, "fn", before.u.o->items[i]);
            obj_set(op, "skip", v_bool(skip));
            array_push_raw(ops, v_obj(op));
        }
    }
    Value entries = get_property(vm, frame, "entries");
    if (vm_stopped(vm)) { mctr_take_ex(vm); entries = v_undef(); }
    /* build hook chains for children */
    Obj *be2 = obj_new(OBJ_ARRAY);
    mctr_copy_arr(vm, be, be2);
    mctr_copy_arr(vm, beforeEach, be2);
    Obj *ae2 = obj_new(OBJ_ARRAY);
    mctr_copy_rev_arr(vm, afterEach, ae2);
    mctr_copy_arr(vm, ae, ae2);
    if (entries.t == V_OBJ && entries.u.o && entries.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < entries.u.o->len; i++) {
            Value ent = entries.u.o->items[i];
            if (ent.t != V_OBJ || !ent.u.o) continue;
            Value kv = get_property(vm, ent, "kind");
            if (vm_stopped(vm)) { mctr_take_ex(vm); kv = v_str("test"); }
            const char *kind = kv.t == V_STR && kv.u.s ? kv.u.s : "test";
            if (!strcmp(kind, "suite")) {
                (*suites)++;
                mctr_flatten(vm, ent, skip, todo, only, has_only, v_obj(be2), v_obj(ae2), ops, suites);
            } else {
                Obj *op = obj_new(OBJ_OBJECT);
                obj_set(op, "kind", v_str("test"));
                Value nv = get_property(vm, ent, "name");
                if (vm_stopped(vm)) { mctr_take_ex(vm); nv = v_str(""); }
                obj_set(op, "name", nv);
                Value fnv = get_property(vm, ent, "fn");
                if (vm_stopped(vm)) { mctr_take_ex(vm); fnv = v_undef(); }
                obj_set(op, "fn", fnv);
                int es = mctr_test_get_flag(vm, ent, "skip") || skip;
                int et = mctr_test_get_flag(vm, ent, "todo") || todo;
                int eo = mctr_test_get_flag(vm, ent, "only") || only;
                if (has_only && !eo) es = 1;
                obj_set(op, "skip", v_bool(es));
                obj_set(op, "todo", v_bool(et));
                obj_set(op, "be", v_obj(be2));
                obj_set(op, "ae", v_obj(ae2));
                array_push_raw(ops, v_obj(op));
            }
        }
    }
    if (after.t == V_OBJ && after.u.o && after.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < after.u.o->len; i++) {
            Obj *op = obj_new(OBJ_OBJECT);
            obj_set(op, "kind", v_str("hook"));
            obj_set(op, "name", v_str("after all hook"));
            obj_set(op, "fn", after.u.o->items[i]);
            obj_set(op, "skip", v_bool(skip));
            array_push_raw(ops, v_obj(op));
        }
    }
}
static Value mctr_test_make_ctx(VM *vm, Value st, Value op) {
    Obj *ctx = obj_new(OBJ_OBJECT);
    Value pv = mctr_test_proto(vm);
    if (pv.t == V_OBJ && pv.u.o) ctx->proto = pv.u.o;
    Value nv = get_property(vm, op, "name");
    if (vm_stopped(vm)) { mctr_take_ex(vm); nv = v_str(""); }
    obj_set(ctx, "name", nv);
    obj_set(ctx, "fullName", nv);
    obj_set(ctx, "\001st", st);
    obj_set(ctx, "\001asserts", v_num(0));
    obj_set(ctx, "\001plan", v_num(-1));
    obj_set(ctx, "\001skip", v_bool(0));
    obj_set(ctx, "\001todo", v_bool(0));
    obj_set(ctx, "\001op", op);
    /* t.assert: wrapper object that counts calls, proto is assert module */
    Value am = mod_node_builtin_exports(vm, "assert");
    if (vm_stopped(vm)) mctr_take_ex(vm);
    Obj *ta = obj_new(OBJ_OBJECT);
    if (am.t == V_OBJ && am.u.o) ta->proto = am.u.o;
    const char *an[] = {"ok","equal","notEqual","strictEqual","notStrictEqual","deepEqual","notDeepEqual","deepStrictEqual","notDeepStrictEqual","throws","doesNotThrow","rejects","doesNotReject","ifError","match","doesNotMatch","fail",NULL};
    for (int i = 0; an[i]; i++) {
        Value orig = am.t == V_OBJ && am.u.o ? get_property(vm, am, an[i]) : v_undef();
        if (vm_stopped(vm)) { mctr_take_ex(vm); orig = v_undef(); }
        Value w = modx_fn(vm, an[i], 12875, v_obj(ctx));
        Obj *h = w.t == V_OBJ && w.u.o && w.u.o->helper_items.t == V_OBJ ? w.u.o->helper_items.u.o : NULL;
        if (h) { obj_set(h, "\001orig", orig); obj_set(h, "\001origthis", am); obj_set(h, "\001aname", v_str(an[i])); }
        obj_set(ta, an[i], w);
    }
    obj_set(ctx, "assert", v_obj(ta));
    obj_set(ctx, "mock", mctr_test_mock_object(vm));
    mte2_augment_ctx(vm, ctx);
    return v_obj(ctx);
}
static Value mctr_test_make_promise_resolved(VM *vm, Value val) {
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 1, val);
    return v_obj(p);
}
static void mctr_test_finish_summary(VM *vm, Value st) {
    double t0 = 0;
    Value dv = get_property(vm, st, "\001duration_ms");
    if (vm_stopped(vm)) { mctr_take_ex(vm); dv = v_num(0); }
    t0 = dv.t == V_NUM ? dv.u.n : 0;
    Value tests = get_property(vm, st, "tests");
    Value suites = get_property(vm, st, "suites");
    Value passed = get_property(vm, st, "passed");
    Value failed = get_property(vm, st, "failed");
    Value skipped = get_property(vm, st, "skipped");
    Value todo = get_property(vm, st, "todo");
    char msg[512];
    double tt = tests.t == V_NUM ? tests.u.n : 0;
    double ss = suites.t == V_NUM ? suites.u.n : 0;
    double pp = passed.t == V_NUM ? passed.u.n : 0;
    double ff = failed.t == V_NUM ? failed.u.n : 0;
    double sk = skipped.t == V_NUM ? skipped.u.n : 0;
    double td = todo.t == V_NUM ? todo.u.n : 0;
    snprintf(msg, sizeof(msg), "# tests %.0f\n# suites %.0f\n# pass %.0f\n# fail %.0f\n# cancelled 0\n# skipped %.0f\n# todo %.0f\n# duration_ms 0\n", tt, ss, pp, ff, sk, td);
    mctr_test_write(vm, msg);
    if (ff > 0) {
        Value pv = env_get(vm->global, "process");
        if (pv.t == V_OBJ && pv.u.o) {
            obj_set(pv.u.o, "exitCode", v_num(1));
        }
    }
    (void)t0;
}
static void mctr_test_run_next(VM *vm, Value st);
static void mctr_test_finish_current(VM *vm, Value st, Value op, Value ctx, Value err);
static Value mctr_test_async_cb(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name;
    Value st = modx_fn_data(vm, fn);
    if (st.t != V_OBJ || !st.u.o) return v_undef();
    Value wv0 = get_property(vm, st, "waiting");
    if (vm_stopped(vm)) { mctr_take_ex(vm); wv0 = v_bool(1); }
    int was_waiting = wv0.t == V_BOOL && wv0.u.b;
    obj_set(st.u.o, "waiting", v_bool(0));
    Value errv = v_undef();
    if (mode >= 12891 && mode < 12892) {
        obj_set(st.u.o, "\001async_fail", v_bool(0));
        obj_set(st.u.o, "\001async_err", v_undef());
    } else {
        errv = argc > 0 ? argv[0] : v_str("async test rejected");
        obj_set(st.u.o, "\001async_fail", v_bool(1));
        obj_set(st.u.o, "\001async_err", errv);
    }
    Value inthen = get_property(vm, st, "\001in_then");
    if (vm_stopped(vm)) { mctr_take_ex(vm); inthen = v_bool(0); }
    if (!(inthen.t == V_BOOL && inthen.u.b)) {
        Value pend = get_property(vm, st, "\001pending");
        if (was_waiting && pend.t == V_BOOL && pend.u.b) {
            obj_set(st.u.o, "\001pending", v_bool(0));
            Value op = get_property(vm, st, "\001cur_op");
            if (vm_stopped(vm)) { mctr_take_ex(vm); op = v_undef(); }
            Value ctx = get_property(vm, st, "\001cur_ctx");
            if (vm_stopped(vm)) { mctr_take_ex(vm); ctx = v_undef(); }
            mctr_test_finish_current(vm, st, op, ctx, errv);
        }
        mctr_test_run_next(vm, st);
    }
    return v_undef();
}
static void mctr_test_finish_current(VM *vm, Value st, Value op, Value ctx, Value err) {
    mte2_on_finish_ctx(vm, ctx, err);
    /* run afterEach chain */
    Value ae = get_property(vm, op, "ae");
    if (vm_stopped(vm)) { mctr_take_ex(vm); ae = v_undef(); }
    int hook_err = 0;
    int skip_hooks = 0;
    {
        Value skv = get_property(vm, op, "skip");
        if (vm_stopped(vm)) { mctr_take_ex(vm); skv = v_bool(0); }
        if (skv.t == V_BOOL && skv.u.b) skip_hooks = 1;
        if (ctx.t == V_OBJ && ctx.u.o) {
            Value sk2 = get_property(vm, ctx, "\001skipped");
            if (vm_stopped(vm)) { mctr_take_ex(vm); sk2 = v_bool(0); }
            if (sk2.t == V_BOOL && sk2.u.b) skip_hooks = 1;
        }
    }
    if (!skip_hooks && ae.t == V_OBJ && ae.u.o && ae.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < ae.u.o->len && !hook_err; i++) {
            call_value(vm, ae.u.o->items[i], v_undef(), 1, &ctx);
            if (vm_stopped(vm)) {
                Value hex = mctr_take_ex(vm);
                if (err.t == V_UNDEF) err = hex;
                hook_err = 1;
            }
        }
    }
    /* skip/todo flags set by t.skip/t.todo */
    if (ctx.t == V_OBJ && ctx.u.o && err.t == V_UNDEF) {
        Value sv = get_property(vm, ctx, "\001skip");
        if (vm_stopped(vm)) { mctr_take_ex(vm); sv = v_bool(0); }
        if (sv.t == V_BOOL && sv.u.b) {
            /* mark as skipped via fake skip in err marker */
            obj_set(ctx.u.o, "\001skipped", v_bool(1));
        }
        Value tv = get_property(vm, ctx, "\001todo");
        if (vm_stopped(vm)) { mctr_take_ex(vm); tv = v_bool(0); }
        if (tv.t == V_BOOL && tv.u.b) obj_set(ctx.u.o, "\001todoed", v_bool(1));
        Value plan = get_property(vm, ctx, "\001plan");
        if (vm_stopped(vm)) { mctr_take_ex(vm); plan = v_num(-1); }
        if (plan.t == V_NUM && plan.u.n >= 0) {
            Value av = get_property(vm, ctx, "\001asserts");
            if (vm_stopped(vm)) { mctr_take_ex(vm); av = v_num(0); }
            double cnt = av.t == V_NUM ? av.u.n : 0;
            if ((int)cnt != (int)plan.u.n) {
                char msg[256];
                snprintf(msg, sizeof(msg), "plan expected %.0f assertions but received %.0f", plan.u.n, cnt);
                Value ctor = env_get(vm->global, "Error");
                if (vm_stopped(vm)) mctr_take_ex(vm);
                Value am = v_str(msg);
                if (value_is_callable_value(ctor)) {
                    err = call_value(vm, ctor, v_undef(), 1, &am);
                    if (vm_stopped(vm)) err = mctr_take_ex(vm);
                } else {
                    Obj *eo = obj_new(OBJ_ERROR); obj_set(eo, "message", v_str(msg)); err = v_obj(eo);
                }
            }
        }
    }
    Value tno = get_property(vm, st, "\001test_no");
    if (vm_stopped(vm)) { mctr_take_ex(vm); tno = v_num(0); }
    double idx = (tno.t == V_NUM ? tno.u.n : 0) + 1;
    obj_set(st.u.o, "\001test_no", v_num(idx));
    char line[1200];
    Value nm = get_property(vm, op, "name");
    if (vm_stopped(vm)) { mctr_take_ex(vm); nm = v_str(""); }
    const char *nms = nm.t == V_STR && nm.u.s ? nm.u.s : "";
    Value skipv = get_property(vm, op, "skip");
    if (vm_stopped(vm)) { mctr_take_ex(vm); skipv = v_bool(0); }
    Value todov = get_property(vm, op, "todo");
    if (vm_stopped(vm)) { mctr_take_ex(vm); todov = v_bool(0); }
    int is_skip = (skipv.t == V_BOOL && skipv.u.b);
    int is_todo = (todov.t == V_BOOL && todov.u.b);
    if (ctx.t == V_OBJ && ctx.u.o) {
        Value sk = get_property(vm, ctx, "\001skipped");
        if (vm_stopped(vm)) { mctr_take_ex(vm); sk = v_bool(0); }
        if (sk.t == V_BOOL && sk.u.b) is_skip = 1;
        Value td = get_property(vm, ctx, "\001todoed");
        if (vm_stopped(vm)) { mctr_take_ex(vm); td = v_bool(0); }
        if (td.t == V_BOOL && td.u.b) is_todo = 1;
    }
    if (err.t == V_UNDEF) {
        if (is_skip) {
            snprintf(line, sizeof(line), "ok %.0f - %s # SKIP\n", idx, nms);
            Value v = get_property(vm, st, "skipped");
            obj_set(st.u.o, "skipped", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
        } else if (is_todo) {
            snprintf(line, sizeof(line), "ok %.0f - %s # TODO\n", idx, nms);
            Value v = get_property(vm, st, "todo");
            obj_set(st.u.o, "todo", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
        } else {
            snprintf(line, sizeof(line), "ok %.0f - %s\n", idx, nms);
            Value v = get_property(vm, st, "passed");
            obj_set(st.u.o, "passed", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
        }
        mctr_test_write(vm, line);
    } else {
        char *et = mctr_ex_text(vm, err);
        snprintf(line, sizeof(line), "not ok %.0f - %s\n  ---\n  error: '%s'\n  ...\n", idx, nms, et ? et : "Error");
        mctr_test_write(vm, line);
        free(et);
        Value v = get_property(vm, st, "failed");
        obj_set(st.u.o, "failed", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
    }
}
static void mctr_test_run_next(VM *vm, Value st) {
    Value runv = get_property(vm, st, "running");
    if (vm_stopped(vm)) { mctr_take_ex(vm); runv = v_bool(0); }
    if (runv.t == V_BOOL && runv.u.b) return;
    obj_set(st.u.o, "running", v_bool(1));
    Value ops = get_property(vm, st, "ops");
    if (vm_stopped(vm)) { mctr_take_ex(vm); ops = v_undef(); }
    Obj *oa = (ops.t == V_OBJ && ops.u.o && ops.u.o->type == OBJ_ARRAY) ? ops.u.o : NULL;
    if (!oa) { obj_set(st.u.o, "running", v_bool(0)); return; }
    for (;;) {
        Value iv = get_property(vm, st, "idx");
        if (vm_stopped(vm)) { mctr_take_ex(vm); iv = v_num(0); }
        int idx = iv.t == V_NUM ? (int)iv.u.n : 0;
        if (idx >= oa->len) break;
        Value op = oa->items[idx];
        obj_set(st.u.o, "idx", v_num(idx + 1));
        Value kv = get_property(vm, op, "kind");
        if (vm_stopped(vm)) { mctr_take_ex(vm); kv = v_str("test"); }
        const char *kind = kv.t == V_STR && kv.u.s ? kv.u.s : "test";
        if (!strcmp(kind, "hook")) {
            Value sk = get_property(vm, op, "skip");
            if (vm_stopped(vm)) { mctr_take_ex(vm); sk = v_bool(0); }
            if (!(sk.t == V_BOOL && sk.u.b)) {
                Value fnv = get_property(vm, op, "fn");
                if (vm_stopped(vm)) { mctr_take_ex(vm); fnv = v_undef(); }
                if (value_is_callable_value(fnv)) {
                    call_value(vm, fnv, v_undef(), 0, NULL);
                    if (vm_stopped(vm)) {
                        Value ex = mctr_take_ex(vm);
                        char *et = mctr_ex_text(vm, ex);
                        char line[1000]; snprintf(line, sizeof(line), "not ok %.0f - %s hook\n  error: '%s'\n", (double)(idx + 1), "suite", et ? et : "Error");
                        mctr_test_write(vm, line); free(et);
                        Value v = get_property(vm, st, "failed");
                        obj_set(st.u.o, "failed", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
                    }
                }
            }
            continue;
        }
        if (!strcmp(kind, "error")) {
            Value ev = get_property(vm, op, "error");
            if (vm_stopped(vm)) { mctr_take_ex(vm); ev = v_str("Error"); }
            char *et = mctr_ex_text(vm, ev);
            char line[1000]; snprintf(line, sizeof(line), "not ok %.0f - %s\n  error: '%s'\n", (double)(idx + 1), "suite", et ? et : "Error");
            mctr_test_write(vm, line); free(et);
            Value v = get_property(vm, st, "failed");
            obj_set(st.u.o, "failed", v_num((v.t == V_NUM ? v.u.n : 0) + 1));
            continue;
        }
        /* test */
        Value tv = get_property(vm, st, "tests");
        obj_set(st.u.o, "tests", v_num((tv.t == V_NUM ? tv.u.n : 0) + 1));
        Value ctx = mctr_test_make_ctx(vm, st, op);
        obj_set(st.u.o, "\001cur_ctx", ctx);
        Value err = v_undef();
        Value skipv = get_property(vm, op, "skip");
        if (vm_stopped(vm)) { mctr_take_ex(vm); skipv = v_bool(0); }
        if (!(skipv.t == V_BOOL && skipv.u.b)) {
            /* beforeEach */
            Value be = get_property(vm, op, "be");
            if (vm_stopped(vm)) { mctr_take_ex(vm); be = v_undef(); }
            if (be.t == V_OBJ && be.u.o && be.u.o->type == OBJ_ARRAY) {
                for (int i = 0; i < be.u.o->len; i++) {
                    call_value(vm, be.u.o->items[i], v_undef(), 1, &ctx);
                    if (vm_stopped(vm)) { err = mctr_take_ex(vm); break; }
                }
            }
            if (err.t == V_UNDEF) {
                Value fnv = get_property(vm, op, "fn");
                if (vm_stopped(vm)) { mctr_take_ex(vm); fnv = v_undef(); }
                if (value_is_callable_value(fnv)) {
                    Value rv = call_value(vm, fnv, v_undef(), 1, &ctx);
                    if (vm_stopped(vm)) err = mctr_take_ex(vm);
                    else if (rv.t == V_OBJ && rv.u.o) {
                        Value thenf = get_property(vm, rv, "then");
                        if (vm_stopped(vm)) { mctr_take_ex(vm); thenf = v_undef(); }
                        if (value_is_callable_value(thenf)) {
                            obj_set(st.u.o, "waiting", v_bool(1));
                            obj_set(st.u.o, "\001pending", v_bool(1));
                            obj_set(st.u.o, "\001cur_op", op);
                            obj_set(st.u.o, "\001cur_ctx", ctx);
                            obj_set(st.u.o, "\001in_then", v_bool(1));
                            obj_set(st.u.o, "\001async_fail", v_bool(0));
                            obj_set(st.u.o, "\001async_err", v_undef());
                            Value resf = modx_fn(vm, "testResolve", 12891, st);
                            Value rejf = modx_fn(vm, "testReject", 12892, st);
                            Value a[2]; a[0] = resf; a[1] = rejf;
                            call_value(vm, thenf, rv, 2, a);
                            if (vm_stopped(vm)) {
                                Value ex = mctr_take_ex(vm);
                                obj_set(st.u.o, "\001in_then", v_bool(0));
                                obj_set(st.u.o, "waiting", v_bool(0));
                                err = ex;
                            } else {
                                obj_set(st.u.o, "\001in_then", v_bool(0));
                                Value wv = get_property(vm, st, "waiting");
                                if (vm_stopped(vm)) { mctr_take_ex(vm); wv = v_bool(0); }
                                if (wv.t == V_BOOL && wv.u.b) {
                                    obj_set(st.u.o, "running", v_bool(0));
                                    return;
                                }
                                obj_set(st.u.o, "\001pending", v_bool(0));
                                Value af = get_property(vm, st, "\001async_fail");
                                if (vm_stopped(vm)) { mctr_take_ex(vm); af = v_bool(0); }
                                if (af.t == V_BOOL && af.u.b) {
                                    Value ae = get_property(vm, st, "\001async_err");
                                    if (vm_stopped(vm)) { mctr_take_ex(vm); ae = v_str("test failed"); }
                                    err = ae;
                                }
                            }
                        }
                    }
                }
            }
        }
        mctr_test_finish_current(vm, st, op, ctx, err);
    }
    obj_set(st.u.o, "running", v_bool(0));
    mctr_test_finish_summary(vm, st);
}
static Value mctr_test_ctx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12875 && mode < 12880) {
        /* t.assert wrapper */
        Value ctx = modx_fn_data(vm, fn);
        Value orig = v_undef(), origthis = v_undef();
        if (fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o) {
            orig = get_property(vm, fn->helper_items, "\001orig");
            if (vm_stopped(vm)) { mctr_take_ex(vm); orig = v_undef(); }
            origthis = get_property(vm, fn->helper_items, "\001origthis");
            if (vm_stopped(vm)) { mctr_take_ex(vm); origthis = v_undef(); }
        }
        if (!value_is_callable_value(orig)) {
            /* ifError/noop etc: fall back to assert module prop by name */
            vm_throw_type(vm, "assert method is not callable");
            return v_undef();
        }
        Value r = call_value(vm, orig, origthis, argc, argv);
        if (vm_stopped(vm)) {
            Value ex = mctr_take_ex(vm);
            vm->throwing = 1; vm->thrown = ex;
            return v_undef();
        }
        if (ctx.t == V_OBJ && ctx.u.o) {
            Value av = get_property(vm, ctx, "\001asserts");
            if (vm_stopped(vm)) { mctr_take_ex(vm); av = v_num(0); }
            obj_set(ctx.u.o, "\001asserts", v_num((av.t == V_NUM ? av.u.n : 0) + 1));
        }
        return r;
    }
    Obj *ctx = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
    if (!ctx) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    if (!strcmp(name, "plan") && argc > 0 && argv[0].t == V_NUM) { obj_set(ctx, "\001plan", argv[0]); return v_undef(); }
    if (!strcmp(name, "diagnostic")) {
        char *m = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("");
        Buf b; buf_init(&b); buf_append(&b, "# "); buf_append(&b, m ? m : ""); buf_putc(&b, '\n');
        char *s = buf_take(&b); mctr_test_write(vm, s ? s : ""); free(s); free(m);
        return v_undef();
    }
    if (!strcmp(name, "pass")) {
        Value av = get_property(vm, thisv, "\001asserts");
        if (vm_stopped(vm)) { mctr_take_ex(vm); av = v_num(0); }
        obj_set(ctx, "\001asserts", v_num((av.t == V_NUM ? av.u.n : 0) + 1));
        return v_undef();
    }
    if (!strcmp(name, "fail")) {
        char *m = argc > 0 ? modn_arg(vm, argc, argv, 0) : xstrdup("fail");
        Value ctor = env_get(vm->global, "Error");
        if (vm_stopped(vm)) mctr_take_ex(vm);
        Value a = v_str(m ? m : "fail");
        if (value_is_callable_value(ctor)) {
            Value e = call_value(vm, ctor, v_undef(), 1, &a);
            if (vm_stopped(vm)) { Value ex = mctr_take_ex(vm); free(m); vm->throwing = 1; vm->thrown = ex; return v_undef(); }
            free(m);
            vm->throwing = 1; vm->thrown = e; return v_undef();
        }
        free(m);
        vm_throw_named(vm, "Error", "fail");
        return v_undef();
    }
    if (!strcmp(name, "skip")) { obj_set(ctx, "\001skip", v_bool(1)); return v_undef(); }
    if (!strcmp(name, "todo")) { obj_set(ctx, "\001todo", v_bool(1)); return v_undef(); }
    if (!strcmp(name, "test")) {
        /* subtest run synchronously */
        int argi = 0; const char *nm = "";
        if (argc > 0 && argv[0].t == V_STR) { nm = argv[0].u.s ? argv[0].u.s : ""; argi++; }
        if (argc > argi && argv[argi].t == V_OBJ && !value_is_callable_value(argv[argi])) argi++;
        Value fnv = argc > argi ? argv[argi] : v_undef();
        if (value_is_callable_value(fnv)) {
            Value op = v_obj(obj_new(OBJ_OBJECT));
            obj_set(op.u.o, "name", v_str(nm));
            Value subctx = mctr_test_make_ctx(vm, get_property(vm, v_obj(ctx), "\001st"), op);
            Value rv = call_value(vm, fnv, v_undef(), 1, &subctx);
            if (vm_stopped(vm)) { Value ex = mctr_take_ex(vm); vm->throwing = 1; vm->thrown = ex; return v_undef(); }
            return rv.t == V_OBJ ? rv : mctr_test_make_promise_resolved(vm, v_undef());
        }
        return mctr_test_make_promise_resolved(vm, v_undef());
    }
    return v_undef();
}
static Value mctr_test_mock_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12870 && mode < 12876) return mctr_test_ctx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12861 && mode < 12862) {
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value st = get_property(vm, thisv, "\001mockstate");
            if (vm_stopped(vm)) { mctr_take_ex(vm); st = v_undef(); }
            if (st.t == V_OBJ && st.u.o) {
                Value calls = get_property(vm, st, "calls");
                if (calls.t == V_OBJ && calls.u.o && calls.u.o->type == OBJ_ARRAY) calls.u.o->len = 0;
                Value res = get_property(vm, st, "results");
                if (res.t == V_OBJ && res.u.o && res.u.o->type == OBJ_ARRAY) res.u.o->len = 0;
                obj_set(st.u.o, "callCount", v_num(0));
            }
        }
        return v_undef();
    }
    if (mode >= 12897 && mode < 12898) return v_undef();
    if (mode >= 12860 && mode < 12861) {
        if (!strcmp(name, "fn")) {
            Obj *mf = obj_new(OBJ_NATIVE);
            mf->native_id = B_NODE_BUILTIN;
            mf->name = xstrdup("mockFunction");
            mf->proto = vm->function_proto;
            Obj *h = obj_new(OBJ_OBJECT);
            obj_set(h, "\001mode", v_num(12866));
            obj_set(h, "\001impl", argc > 0 ? argv[0] : v_undef());
            Obj *ms = obj_new(OBJ_OBJECT);
            obj_set(ms, "calls", v_obj(obj_new(OBJ_ARRAY)));
            obj_set(ms, "results", v_obj(obj_new(OBJ_ARRAY)));
            obj_set(ms, "callCount", v_num(0));
            Value resetf = modx_fn(vm, "resetCalls", 12861, v_obj(ms));
            obj_set(ms, "resetCalls", resetf);
            obj_set(h, "\001mockstate", v_obj(ms));
            Value mockobj = v_obj(obj_new(OBJ_OBJECT));
            obj_set(mockobj.u.o, "calls", get_property(vm, v_obj(ms), "calls"));
            obj_set(mockobj.u.o, "results", get_property(vm, v_obj(ms), "results"));
            obj_set(mockobj.u.o, "callCount", v_num(0));
            obj_set(mockobj.u.o, "resetCalls", resetf);
            obj_set(h, "\001mockobj", mockobj);
            mf->helper_items = v_obj(h);
            obj_set(mf, "mock", mockobj);
            return v_obj(mf);
        }
        if (!strcmp(name, "method")) {
            if (argc < 2 || argv[0].t != V_OBJ || !argv[0].u.o || argv[1].t != V_STR) {
                vm_throw_type(vm, "The \"object\" and \"methodName\" arguments are required");
                return v_undef();
            }
            Value orig = get_property(vm, argv[0], argv[1].u.s ? argv[1].u.s : "");
            if (vm_stopped(vm)) { mctr_take_ex(vm); orig = v_undef(); }
            Value impl = argc > 2 ? argv[2] : (value_is_callable_value(orig) ? orig : v_undef());
            Value margs[1]; margs[0] = impl;
            Value mfn = modn_new_fn("mockFunction", 12866);
            /* rebuild using fn path directly */
            if (mfn.t == V_OBJ && mfn.u.o) {
                Obj *mf = mfn.u.o;
                Obj *h = obj_new(OBJ_OBJECT);
                obj_set(h, "\001mode", v_num(12866));
                obj_set(h, "\001impl", impl);
                Obj *ms = obj_new(OBJ_OBJECT);
                obj_set(ms, "calls", v_obj(obj_new(OBJ_ARRAY)));
                obj_set(ms, "results", v_obj(obj_new(OBJ_ARRAY)));
                obj_set(ms, "callCount", v_num(0));
                Value resetf = modx_fn(vm, "resetCalls", 12861, v_obj(ms));
                obj_set(ms, "resetCalls", resetf);
                obj_set(h, "\001mockstate", v_obj(ms));
                Value mockobj = v_obj(obj_new(OBJ_OBJECT));
                obj_set(mockobj.u.o, "calls", get_property(vm, v_obj(ms), "calls"));
                obj_set(mockobj.u.o, "results", get_property(vm, v_obj(ms), "results"));
                obj_set(mockobj.u.o, "callCount", v_num(0));
                obj_set(mockobj.u.o, "resetCalls", resetf);
                obj_set(h, "\001mockobj", mockobj);
                mf->helper_items = v_obj(h);
                obj_set(mf, "mock", mockobj);
            }
            obj_set(argv[0].u.o, argv[1].u.s ? argv[1].u.s : "", mfn);
            Value ms = mctr_test_mock_state(vm);
            Value restores = get_property(vm, ms, "restores");
            if (vm_stopped(vm)) { mctr_take_ex(vm); restores = v_obj(obj_new(OBJ_ARRAY)); obj_set(ms.u.o, "restores", restores); }
            Obj *r = obj_new(OBJ_OBJECT);
            obj_set(r, "obj", argv[0]);
            obj_set(r, "name", argv[1]);
            obj_set(r, "orig", orig);
            array_push_raw(restores.u.o, v_obj(r));
            return mfn;
        }
        if (!strcmp(name, "restoreAll") || !strcmp(name, "reset")) {
            Value ms = mctr_test_mock_state(vm);
            Value restores = get_property(vm, ms, "restores");
            if (vm_stopped(vm)) { mctr_take_ex(vm); restores = v_undef(); }
            if (restores.t == V_OBJ && restores.u.o && restores.u.o->type == OBJ_ARRAY) {
                for (int i = restores.u.o->len - 1; i >= 0; i--) {
                    Value r = restores.u.o->items[i];
                    if (r.t != V_OBJ || !r.u.o) continue;
                    Value ob = get_property(vm, r, "obj"); if (vm_stopped(vm)) { mctr_take_ex(vm); continue; }
                    Value nm = get_property(vm, r, "name"); if (vm_stopped(vm)) { mctr_take_ex(vm); continue; }
                    Value ov = get_property(vm, r, "orig"); if (vm_stopped(vm)) { mctr_take_ex(vm); continue; }
                    if (ob.t == V_OBJ && ob.u.o && nm.t == V_STR && nm.u.s) obj_set(ob.u.o, nm.u.s, ov);
                }
                restores.u.o->len = 0;
            }
            return v_undef();
        }
        if (!strcmp(name, "timers")) return v_undef();
    }
    /* mode 12866: mock function invocation */
    if (mode >= 12866 && mode < 12867) {
        Value h = fn ? fn->helper_items : v_undef();
        if (h.t != V_OBJ || !h.u.o) return v_undef();
        Value ms = get_property(vm, h, "\001mockstate");
        if (vm_stopped(vm)) { mctr_take_ex(vm); ms = v_undef(); }
        Value impl = get_property(vm, h, "\001impl");
        if (vm_stopped(vm)) { mctr_take_ex(vm); impl = v_undef(); }
        Value mockobj = get_property(vm, h, "\001mockobj");
        if (vm_stopped(vm)) { mctr_take_ex(vm); mockobj = v_undef(); }
        Obj *call = obj_new(OBJ_OBJECT);
        Obj *argarr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < argc; i++) array_push_raw(argarr, argv[i]);
        obj_set(call, "arguments", v_obj(argarr));
        obj_set(call, "this", thisv);
        if (ms.t == V_OBJ && ms.u.o) {
            Value calls = get_property(vm, ms, "calls");
            if (calls.t == V_OBJ && calls.u.o && calls.u.o->type == OBJ_ARRAY) array_push_raw(calls.u.o, v_obj(call));
            Value cc = get_property(vm, ms, "callCount");
            double n = (cc.t == V_NUM ? cc.u.n : 0) + 1;
            obj_set(ms.u.o, "callCount", v_num(n));
            if (mockobj.t == V_OBJ && mockobj.u.o) obj_set(mockobj.u.o, "callCount", v_num(n));
        }
        Value res = v_undef();
        if (value_is_callable_value(impl)) {
            res = call_value(vm, impl, thisv, argc, argv);
            if (vm_stopped(vm)) {
                Value ex = mctr_take_ex(vm);
                obj_set(call, "result", ex);
                Obj *rr = obj_new(OBJ_OBJECT);
                obj_set(rr, "type", v_str("throw"));
                obj_set(rr, "error", ex);
                if (mockobj.t == V_OBJ && mockobj.u.o) {
                    Value results = get_property(vm, mockobj, "results");
                    if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) array_push_raw(results.u.o, v_obj(rr));
                }
                vm->throwing = 1; vm->thrown = ex;
                return v_undef();
            }
        }
        obj_set(call, "result", res);
        Obj *rr = obj_new(OBJ_OBJECT);
        obj_set(rr, "type", v_str("return"));
        obj_set(rr, "value", res);
        if (mockobj.t == V_OBJ && mockobj.u.o) {
            Value results = get_property(vm, mockobj, "results");
            if (results.t == V_OBJ && results.u.o && results.u.o->type == OBJ_ARRAY) array_push_raw(results.u.o, v_obj(rr));
        }
        return res;
    }
    return v_undef();
}
static Value mctr_test_runner_task(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)argc; (void)argv; (void)mode; (void)name;
    Value st = modx_fn_data(vm, fn);
    if (st.t != V_OBJ || !st.u.o) return v_undef();
    mctr_test_write(vm, "TAP version 13\n");
    Value ops = get_property(vm, st, "ops");
    if (vm_stopped(vm) || ops.t != V_OBJ || !ops.u.o || ops.u.o->type != OBJ_ARRAY) {
        if (vm_stopped(vm)) mctr_take_ex(vm);
        ops = v_obj(obj_new(OBJ_ARRAY));
        obj_set(st.u.o, "ops", ops);
    }
    Value root = get_property(vm, st, "root");
    if (vm_stopped(vm)) { mctr_take_ex(vm); root = v_undef(); }
    int suites = 0;
    Value be = v_obj(obj_new(OBJ_ARRAY));
    Value ae = v_obj(obj_new(OBJ_ARRAY));
    Value haso = get_property(vm, st, "hasOnly");
    if (vm_stopped(vm)) { mctr_take_ex(vm); haso = v_bool(0); }
    mctr_flatten(vm, root, 0, 0, 0, haso.t == V_BOOL && haso.u.b, be, ae, ops.u.o, &suites);
    obj_set(st.u.o, "suites", v_num(suites));
    mctr_test_run_next(vm, st);
    return v_undef();
}
static Value mctr_test_fn_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name; (void)fn;
    if (mode >= 12850 && mode < 12851) return mctr_test_runner_task(vm, thisv, argc, argv, 12850, name, fn);
    if (mode >= 12851 && mode < 12852) return mctr_test_reg(vm, argc, argv, 0, 0, 0, 0);
    if (mode >= 12852 && mode < 12853) return mctr_test_reg(vm, argc, argv, 0, 0, 0, 1); /* only */
    if (mode >= 12853 && mode < 12854) return mctr_test_reg(vm, argc, argv, 0, 1, 0, 0); /* skip */
    if (mode >= 12854 && mode < 12855) return mctr_test_reg(vm, argc, argv, 0, 0, 1, 0); /* todo */
    if (mode >= 12855 && mode < 12856) return mctr_test_reg(vm, argc, argv, 1, 0, 0, 0); /* describe */
    if (mode >= 12856 && mode < 12857) return mctr_test_reg(vm, argc, argv, 1, 0, 0, 1); /* describe only */
    if (mode >= 12857 && mode < 12858) return mctr_test_reg(vm, argc, argv, 1, 1, 0, 0); /* describe skip */
    if (mode >= 12858 && mode < 12859) return mctr_test_reg(vm, argc, argv, 1, 0, 1, 0); /* describe todo */
    if (mode >= 12859 && mode < 12860) {
        if (mode < 12859.2) return mctr_test_reg(vm, argc, argv, 2, 0, 0, 0);
        if (mode < 12859.4) return mctr_test_reg(vm, argc, argv, 2, 1, 0, 0);
        if (mode < 12859.6) return mctr_test_reg(vm, argc, argv, 2, 2, 0, 0);
        return mctr_test_reg(vm, argc, argv, 2, 3, 0, 0);
    }
    if (mode >= 12895 && mode < 12896) {
        /* run(): resolved Promise */
        return mctr_test_make_promise_resolved(vm, v_undef());
    }
    return v_undef();
}
static Value mctr_test_extra_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12890 && mode < 12895) return mctr_test_async_cb(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12870 && mode < 12880) return mctr_test_ctx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12860 && mode < 12870) return mctr_test_mock_native(vm, thisv, argc, argv, mode, name, fn);
    return v_undef();
}
static void mctr_def_testable(Obj *fn, const char *name, double mode) {
    Value v = modn_new_fn(name, mode);
    obj_set(fn, name, v);
}
static Obj *mctr_make_test_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Value testv = modn_new_fn("test", 12851);
    Value itv = modn_new_fn("it", 12851);
    Value describe = modn_new_fn("describe", 12855);
    Value suite = modn_new_fn("suite", 12855);
    Value only = modn_new_fn("only", 12852);
    Value skip = modn_new_fn("skip", 12853);
    Value todo = modn_new_fn("todo", 12854);
    Value before = modn_new_fn("before", 12859);
    Value after = modn_new_fn("after", 12859.2);
    Value beforeEach = modn_new_fn("beforeEach", 12859.4);
    Value afterEach = modn_new_fn("afterEach", 12859.6);
    Value absent = v_obj(obj_new(OBJ_OBJECT));
    /* test function statics */
    if (testv.t == V_OBJ && testv.u.o) {
        obj_set(testv.u.o, "only", only);
        obj_set(testv.u.o, "skip", skip);
        obj_set(testv.u.o, "todo", todo);
        obj_set(testv.u.o, "describe", describe);
        obj_set(testv.u.o, "it", itv);
        obj_set(testv.u.o, "suite", suite);
        obj_set(testv.u.o, "before", before);
        obj_set(testv.u.o, "after", after);
        obj_set(testv.u.o, "beforeEach", beforeEach);
        obj_set(testv.u.o, "afterEach", afterEach);
        obj_set(testv.u.o, "assert", mod_node_builtin_exports(vm, "assert"));
        obj_set(testv.u.o, "mock", mctr_test_mock_object(vm));
        obj_set(testv.u.o, "run", modn_new_fn("run", 12895));
    }
    if (describe.t == V_OBJ && describe.u.o) {
        obj_set(describe.u.o, "only", modn_new_fn("describeOnly", 12856));
        obj_set(describe.u.o, "skip", modn_new_fn("describeSkip", 12857));
        obj_set(describe.u.o, "todo", modn_new_fn("describeTodo", 12858));
    }
    if (itv.t == V_OBJ && itv.u.o) {
        obj_set(itv.u.o, "only", only);
        obj_set(itv.u.o, "skip", skip);
        obj_set(itv.u.o, "todo", todo);
    }
    obj_set(m, "test", testv);
    obj_set(m, "it", itv);
    obj_set(m, "describe", describe);
    obj_set(m, "suite", suite);
    obj_set(m, "only", only);
    obj_set(m, "skip", skip);
    obj_set(m, "todo", todo);
    obj_set(m, "before", before);
    obj_set(m, "after", after);
    obj_set(m, "beforeEach", beforeEach);
    obj_set(m, "afterEach", afterEach);
    obj_set(m, "mock", mctr_test_mock_object(vm));
    obj_set(m, "run", modn_new_fn("run", 12895));
    obj_set(m, "assert", mod_node_builtin_exports(vm, "assert"));
    Obj *snap = obj_new(OBJ_OBJECT);
    obj_set(snap, "setDefaultSnapshotSerializers", v_obj(modn_new_fn("noop", 12896).u.o));
    obj_set(m, "snapshot", v_obj(snap));
    (void)absent;
    if (testv.t == V_OBJ && testv.u.o) {
        for (Prop *pp = m->props; pp; pp = pp->next) {
            if (!pp->key || !*pp->key || !strcmp(pp->key, "test")) continue;
            obj_set(testv.u.o, pp->key, pp->val);
        }
        obj_set(testv.u.o, "test", testv);
        return testv.u.o;
    }
    return m;
}
static Value mctr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12800 && mode < 12810) return mctr_console_ctor(vm, thisv, argc, argv);
    if (mode >= 12820 && mode < 12821) return mctr_console_method(vm, thisv, argc, argv, name);
    if (mode >= 12821 && mode < 12822) return v_undef();
    if (mode >= 12840 && mode < 12842) {
        if (mode >= 12841 && mode < 12842) return mctr_repl_called_native(vm, thisv, argc, argv, mode, name, fn);
        return mctr_repl_ctor(vm, thisv, argc, argv);
    }
    if (mode >= 12842 && mode < 12843) return mctr_repl_start(vm, thisv, argc, argv);
    if (mode >= 12844 && mode < 12845) {
        Value wd = modx_fn_data(vm, fn);
        if (wd.t == V_OBJ && wd.u.o) {
            Value act = get_property(vm, wd, "action");
            if (vm_stopped(vm)) { mctr_take_ex(vm); act = v_undef(); }
            Value srv = get_property(vm, wd, "server");
            if (vm_stopped(vm)) { mctr_take_ex(vm); srv = v_undef(); }
            if (value_is_callable_value(act)) {
                call_value(vm, act, srv, argc, argv);
                if (vm_stopped(vm)) {
                    Value ex = mctr_take_ex(vm);
                    mctr_repl_print_error(vm, srv, ex);
                }
            }
        }
        return v_undef();
    }
    if (mode >= 12845 && mode < 12846) return mctr_repl_line_handler(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12846 && mode < 12847) {
        Value srv = modx_fn_data(vm, fn);
        if (srv.t == V_OBJ && srv.u.o) {
            Value cl = get_property(vm, srv, "\001repl_closed");
            if (vm_stopped(vm)) { mctr_take_ex(vm); cl = v_bool(0); }
            if (!(cl.t == V_BOOL && cl.u.b)) {
                obj_set(srv.u.o, "\001repl_closed", v_bool(1));
                mctr_repl_emit(vm, srv, "exit", 0, NULL);
            }
        }
        return v_undef();
    }
    if (mode >= 12847 && mode < 12848) return v_undef();
    if (mode >= 12860 && mode < 12870) return mctr_test_mock_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12870 && mode < 12880) return mctr_test_ctx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12850 && mode < 12860) return mctr_test_fn_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12896 && mode < 12897) return v_undef();
    if (mode >= 12848 && mode < 12850) return mctr_repl_method(vm, thisv, argc, argv, name);
    if (mode >= 12890 && mode < 12896) return mctr_test_extra_native(vm, thisv, argc, argv, mode, name, fn);
    return v_undef();
}
