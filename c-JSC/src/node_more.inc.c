/* c-JSC Node compatibility builtins: vm, v8, tty, domain, stream/web.
 * Pure C99/libc/POSIX, no external deps. */
static void modmore_gc_mark(void);
static Obj *modmore_make_vm(VM *vm);
static Obj *modmore_make_v8(VM *vm);
static Obj *modmore_make_tty(VM *vm);
static Obj *modmore_make_domain(VM *vm);
static Obj *modmore_make_stream_web(VM *vm);
static Value modmore_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);

static char *modmore_opt_str(VM *vm, Value opts, const char *key, const char *def) {
    if (opts.t != V_OBJ || !opts.u.o) return def ? xstrdup(def) : NULL;
    Value v = get_property(vm, opts, key);
    if (vm_stopped(vm)) { return def ? xstrdup(def) : NULL; }
    if (v.t == V_STR && v.u.s) return xstrdup(v.u.s);
    return def ? xstrdup(def) : NULL;
}
static Value modmore_arg_or_undef(int argc, Value *argv, int i) { return i < argc ? argv[i] : v_undef(); }

/* ============================== vm module ============================== */
typedef struct ModmoreVmCtx {
    Obj *sandbox;
    Env *env;
} ModmoreVmCtx;
static ModmoreVmCtx modmore_vm_ctxs[64];
static int modmore_vm_ctx_count = 0;

static Env *modmore_vm_clone_env(VM *vm, Obj *sandbox) {
    Env *ce = env_new(NULL);
    ce->is_function = 1;
    static const char *skip[] = {
        "process","window","self","top","parent","frames","document","navigator",
        "location","history","screen","localStorage","sessionStorage","XMLHttpRequest",
        "WebSocket","EventSource","fetch","performance","crypto","Buffer","require",
        "module","exports","__dirname","__filename","setTimeout","setInterval",
        "setImmediate","clearTimeout","clearInterval","clearImmediate","queueMicrotask",
        NULL
    };
    for (Binding *b = vm->global->vars; b; b = b->next) {
        if (!b->name || b->name[0] == '\001' || b->is_live) continue;
        if (b->is_lexical) continue;
        int sk = 0;
        for (int i = 0; skip[i]; i++) if (!strcmp(b->name, skip[i])) { sk = 1; break; }
        if (sk) continue;
        env_define(ce, b->name, b->val);
    }
    env_define(ce, "globalThis", v_obj(sandbox));
    env_define(ce, "this", v_obj(sandbox));
    ce->with_obj = sandbox;
    return ce;
}
static Obj *modmore_vm_make_context(VM *vm, Value sandboxv) {
    if (sandboxv.t == V_OBJ && sandboxv.u.o) {
        Prop *p = obj_find_prop(sandboxv.u.o, "\001vm_ctx");
        if (p && !p->accessor && p->val.t == V_NUM) {
            int idx = (int)p->val.u.n;
            if (idx >= 0 && idx < modmore_vm_ctx_count && modmore_vm_ctxs[idx].sandbox == sandboxv.u.o)
                return sandboxv.u.o;
        }
    }
    if (modmore_vm_ctx_count >= 64) {
        modn_throw_code(vm, "RangeError", "ERR_VM_CONTEXT_LIMIT", "Too many VM contexts created");
        return NULL;
    }
    Obj *sb = (sandboxv.t == V_OBJ && sandboxv.u.o) ? sandboxv.u.o : obj_new(OBJ_OBJECT);
    if (!sb->proto && vm->object_proto) sb->proto = vm->object_proto;
    int idx = modmore_vm_ctx_count++;
    modmore_vm_ctxs[idx].sandbox = sb;
    modmore_vm_ctxs[idx].env = modmore_vm_clone_env(vm, sb);
    obj_define_data(sb, "\001vm_ctx", v_num(idx), 0, 0, 1);
    return sb;
}
static int modmore_vm_ctx_index(VM *vm, Value v) {
    (void)vm;
    if (v.t != V_OBJ || !v.u.o) return -1;
    Prop *p = obj_find_prop(v.u.o, "\001vm_ctx");
    if (!p || p->accessor || p->val.t != V_NUM) return -1;
    int idx = (int)p->val.u.n;
    if (idx < 0 || idx >= modmore_vm_ctx_count) return -1;
    if (modmore_vm_ctxs[idx].sandbox != v.u.o) return -1;
    return idx;
}
static Value modmore_vm_eval(VM *vm, const char *code, ModmoreVmCtx *ctx) {
    char *src = xstrdup(code ? code : "");
    Parser p;
    memset(&p, 0, sizeof(p));
    p.src = src;
    Node *prog = parse_program(&p);
    if (p.failed) {
        vm_throw_named(vm, "SyntaxError", p.err);
        free(src);
        return v_undef();
    }
    Env *saveg = vm->global;
    Obj *savego = vm->global_object;
    if (ctx) {
        vm->global = ctx->env;
        vm->global_object = ctx->sandbox;
    }
    Value r = eval(vm, vm->global, prog);
    vm->global = saveg;
    vm->global_object = savego;
    free(src);
    return r;
}
static Obj *modmore_vm_make_script_obj(VM *vm, Value codev, Value opts, Obj *proto) {
    if (codev.t != V_STR) {
        vm_throw_type(vm, "The \"code\" argument must be of type string or an instance of Script");
        return NULL;
    }
    {
        char *check = xstrdup(codev.u.s ? codev.u.s : "");
        Parser cp; memset(&cp, 0, sizeof(cp)); cp.src = check;
        Node *prog = parse_program(&cp);
        if (cp.failed) { vm_throw_named(vm, "SyntaxError", cp.err); free(check); (void)prog; return NULL; }
        free(check);
    }
    Obj *self = obj_new(OBJ_OBJECT);
    if (proto) self->proto = proto;
    else if (vm->object_proto) self->proto = vm->object_proto;
    obj_set(self, "\001src", v_str(codev.u.s ? codev.u.s : ""));
    char *fn = modmore_opt_str(vm, opts, "filename", "evalmachine.<anonymous>");
    if (vm_stopped(vm)) { free(fn); return self; }
    obj_set(self, "\001filename", v_str(fn ? fn : "evalmachine.<anonymous>"));
    free(fn);
    return self;
}
static Value modmore_vm_script_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001vm_script_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    const char *names[] = {"runInThisContext","runInContext","runInNewContext","createCachedData",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 12620);
    Value out = v_obj(p);
    env_define(vm->global, "\001vm_script_proto", out);
    return out;
}
static Value modmore_vm_compile_function(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        vm_throw_type(vm, "The \"code\" argument must be of type string");
        return v_undef();
    }
    char *code = value_to_cstring(vm, argv[0]);
    if (vm_stopped(vm)) { free(code); return v_undef(); }
    Buf b; buf_init(&b);
    buf_append(&b, "(function anonymous(");
    Value params = argc > 1 ? argv[1] : v_undef();
    if (params.t == V_OBJ && params.u.o) {
        if (params.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < params.u.o->len; i++) {
                if (i) buf_putc(&b, ',');
                char *ps = modn_arg(vm, 1, &params.u.o->items[i], 0);
                if (vm_stopped(vm)) { free(ps); free(code); free(b.data); return v_undef(); }
                buf_append(&b, ps); free(ps);
            }
        } else {
            char *ps = value_to_cstring(vm, params);
            if (ps) { buf_append(&b, ps); free(ps); }
        }
    } else if (params.t == V_STR && params.u.s) {
        buf_append(&b, params.u.s);
    }
    buf_append(&b, "\n) {\n");
    buf_append(&b, code ? code : "");
    buf_append(&b, "\n})");
    free(code);
    ModmoreVmCtx *ctx = NULL;
    if (argc > 2 && argv[2].t == V_OBJ && argv[2].u.o) {
        Value pc = get_property(vm, argv[2], "parsingContext");
        if (vm_stopped(vm)) { free(b.data); return v_undef(); }
        int idx = modmore_vm_ctx_index(vm, pc);
        if (idx >= 0) ctx = &modmore_vm_ctxs[idx];
    }
    Value r = modmore_vm_eval(vm, b.data ? b.data : "", ctx);
    free(b.data);
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable_value(r)) {
        vm_throw_type(vm, "compileFunction did not produce a function");
        return v_undef();
    }
    if (r.t == V_OBJ && r.u.o) {
        Prop *np = obj_find_prop(r.u.o, "name");
        if (np) np->val = v_str("");
    }
    return r;
}
static Value modmore_vm_promise_value(VM *vm, Value v) {
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 1, v);
    return v_obj(p);
}
static Value modmore_vm_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    if (mode >= 12620 && mode < 12621) {
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Value srcv = get_property(vm, thisv, "\001src");
        if (vm_stopped(vm)) return v_undef();
        char *src = (srcv.t == V_STR && srcv.u.s) ? xstrdup(srcv.u.s) : xstrdup("");
        if (!strcmp(name, "runInThisContext")) {
            Value r = modmore_vm_eval(vm, src, NULL); free(src); return r;
        }
        if (!strcmp(name, "runInContext")) {
            int idx = argc > 0 ? modmore_vm_ctx_index(vm, argv[0]) : -1;
            if (idx < 0) { free(src); vm_throw_type(vm, "The \"contextifiedObject\" argument must be an instance of vm.Context"); return v_undef(); }
            Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
        }
        if (!strcmp(name, "runInNewContext")) {
            Value sb = argc > 0 ? argv[0] : v_undef();
            Obj *sbobj = (sb.t == V_OBJ && sb.u.o) ? sb.u.o : NULL;
            int idx = sbobj ? modmore_vm_ctx_index(vm, v_obj(sbobj)) : -1;
            if (idx < 0) {
                sbobj = modmore_vm_make_context(vm, sb);
                if (!sbobj || vm_stopped(vm)) { free(src); return v_undef(); }
                idx = modmore_vm_ctx_index(vm, v_obj(sbobj));
            }
            Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
        }
        if (!strcmp(name, "createCachedData")) {
            free(src);
            Value out = modb_alloc_raw(vm, 4);
            if (out.t == V_OBJ && out.u.o) {
                modb_byte_set(out.u.o, 0, 0x00); modb_byte_set(out.u.o, 1, 0x00);
                modb_byte_set(out.u.o, 2, 0x00); modb_byte_set(out.u.o, 3, 0x00);
            }
            return out;
        }
        free(src);
        return v_undef();
    }
    if (mode >= 12630 && mode < 12631) {
        if (!vm->native_constructing) { vm_throw_type(vm, "Class constructor Script cannot be invoked without 'new'"); return v_undef(); }
        Value proto = env_get(vm->global, "\001vm_script_proto");
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        if (proto.t == V_OBJ && proto.u.o) self->proto = proto.u.o;
        Value codev = argc > 0 ? argv[0] : v_undef();
        Value opts = argc > 1 ? argv[1] : v_undef();
        if (codev.t != V_STR) {
            Value sv = value_to_string(vm, codev);
            if (vm_stopped(vm)) return v_undef();
            codev = sv.t == V_STR ? sv : v_str("");
        }
        if (opts.t == V_STR) {
            Obj *no = obj_new(OBJ_OBJECT);
            obj_set(no, "filename", opts);
            opts = v_obj(no);
        }
        {
            char *check = xstrdup(codev.u.s ? codev.u.s : "");
            Parser cp; memset(&cp, 0, sizeof(cp)); cp.src = check;
            Node *prog = parse_program(&cp);
            if (cp.failed) { vm_throw_named(vm, "SyntaxError", cp.err); free(check); (void)prog; return v_undef(); }
            free(check);
        }
        obj_set(self, "\001src", v_str(codev.u.s ? codev.u.s : ""));
        char *fnm = modmore_opt_str(vm, opts, "filename", "evalmachine.<anonymous>");
        if (vm_stopped(vm)) { free(fnm); return v_undef(); }
        obj_set(self, "\001filename", v_str(fnm ? fnm : "evalmachine.<anonymous>"));
        free(fnm);
        Value srcu = v_undef(), mapu = v_undef();
        if (opts.t == V_OBJ && opts.u.o) {
            Value sv2 = get_property(vm, opts, "sourceURL");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (sv2.t == V_STR) srcu = sv2;
            Value mv2 = get_property(vm, opts, "sourceMapURL");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (mv2.t == V_STR) mapu = mv2;
            Value cdata = get_property(vm, opts, "cachedData");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (cdata.t == V_OBJ && cdata.u.o) obj_set(self, "\001cached_rejected", v_bool(0));
        }
        obj_set(self, "sourceURL", srcu);
        obj_set(self, "sourceMapURL", mapu);
        return v_obj(self);
    }
    if (mode >= 12610 && mode < 12620) {
        if (!strcmp(name, "createContext")) {
            Value sb = argc > 0 ? argv[0] : v_undef();
            Obj *sbobj = modmore_vm_make_context(vm, sb);
            if (!sbobj || vm_stopped(vm)) return v_undef();
            return v_obj(sbobj);
        }
        if (!strcmp(name, "isContext")) return v_bool(argc > 0 && modmore_vm_ctx_index(vm, argv[0]) >= 0);
        if (!strcmp(name, "runInThisContext") || !strcmp(name, "runInContext") || !strcmp(name, "runInNewContext")) {
            Value codev = argc > 0 ? argv[0] : v_undef();
            Value opts = v_undef();
            if (codev.t == V_OBJ && codev.u.o && codev.u.o->proto) {
                Prop *sp = obj_find_prop(codev.u.o, "\001src");
                if (sp && sp->val.t == V_STR) {
                    opts = argc > 1 ? argv[1] : v_undef();
                    char *src = xstrdup(sp->val.u.s ? sp->val.u.s : "");
                    if (!strcmp(name, "runInThisContext")) { Value r = modmore_vm_eval(vm, src, NULL); free(src); return r; }
                    if (!strcmp(name, "runInContext")) {
                        int idx = argc > 1 ? modmore_vm_ctx_index(vm, argv[1]) : -1;
                        if (idx < 0) { free(src); vm_throw_type(vm, "The \"contextifiedObject\" argument must be an instance of vm.Context"); return v_undef(); }
                        Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
                    }
                    Value sb = argc > 1 ? argv[1] : v_undef();
                    Obj *sbobj = (sb.t == V_OBJ && sb.u.o) ? sb.u.o : NULL;
                    int idx = sbobj ? modmore_vm_ctx_index(vm, v_obj(sbobj)) : -1;
                    if (idx < 0) {
                        sbobj = modmore_vm_make_context(vm, sb);
                        if (!sbobj || vm_stopped(vm)) { free(src); return v_undef(); }
                        idx = modmore_vm_ctx_index(vm, v_obj(sbobj));
                    }
                    Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
                }
            }
            if (codev.t != V_STR) { vm_throw_type(vm, "The \"code\" argument must be of type string"); return v_undef(); }
            char *src = value_to_cstring(vm, codev);
            if (vm_stopped(vm)) { free(src); return v_undef(); }
            opts = argc > 1 ? argv[1] : v_undef();
            if (!strcmp(name, "runInThisContext")) { Value r = modmore_vm_eval(vm, src, NULL); free(src); return r; }
            if (!strcmp(name, "runInContext")) {
                int idx = argc > 1 ? modmore_vm_ctx_index(vm, argv[1]) : -1;
                if (idx < 0) { free(src); vm_throw_type(vm, "The \"contextifiedObject\" argument must be an instance of vm.Context"); return v_undef(); }
                Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
            }
            Value sb = argc > 1 ? argv[1] : v_undef();
            Obj *sbobj = (sb.t == V_OBJ && sb.u.o) ? sb.u.o : NULL;
            int idx = sbobj ? modmore_vm_ctx_index(vm, v_obj(sbobj)) : -1;
            if (idx < 0) {
                sbobj = modmore_vm_make_context(vm, sb);
                if (!sbobj || vm_stopped(vm)) { free(src); return v_undef(); }
                idx = modmore_vm_ctx_index(vm, v_obj(sbobj));
            }
            Value r = modmore_vm_eval(vm, src, &modmore_vm_ctxs[idx]); free(src); return r;
        }
        if (!strcmp(name, "compileFunction")) return modmore_vm_compile_function(vm, argc, argv);
        if (!strcmp(name, "createScript")) {
            Value proto = modmore_vm_script_proto(vm);
            Value codev = argc > 0 ? argv[0] : v_undef();
            Value opts = argc > 1 ? argv[1] : v_undef();
            Obj *s = modmore_vm_make_script_obj(vm, codev, opts, proto.t == V_OBJ ? proto.u.o : NULL);
            return s ? v_obj(s) : v_undef();
        }
        if (!strcmp(name, "measureMemory")) {
            Obj *r = obj_new(OBJ_OBJECT);
            Obj *tot = obj_new(OBJ_OBJECT);
            obj_set(tot, "jsMemoryEstimate", v_num((double)gc_object_count * 512.0));
            Obj *rng = obj_new(OBJ_ARRAY);
            array_push_raw(rng, v_num((double)gc_object_count * 512.0));
            array_push_raw(rng, v_num((double)gc_object_count * 1024.0));
            obj_set(tot, "jsMemoryRange", v_obj(rng));
            obj_set(r, "total", v_obj(tot));
            return modmore_vm_promise_value(vm, v_obj(r));
        }
        return v_undef();
    }
    (void)thisv; (void)argv; (void)argc;
    return v_undef();
}
static Obj *modmore_make_vm(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *fns[] = {"createContext","runInThisContext","runInContext","runInNewContext","isContext","compileFunction","createScript","measureMemory",NULL};
    for (int i = 0; fns[i]; i++) modn_def(m, fns[i], 12610);
    Value sp = modmore_vm_script_proto(vm);
    Value ctor = modn_new_fn("Script", 12630);
    if (ctor.t == V_OBJ && ctor.u.o) {
        obj_set(ctor.u.o, "prototype", sp);
        if (sp.t == V_OBJ && sp.u.o) obj_set(sp.u.o, "constructor", ctor);
    }
    obj_set(m, "Script", ctor);
    Obj *consts = obj_new(OBJ_OBJECT);
    obj_set(consts, "DONT_CONTEXTIFY", v_obj(obj_new(OBJ_SYMBOL)));
    obj_set(consts, "USE_MAIN_CONTEXT_DEFAULT_LOADER", v_obj(obj_new(OBJ_SYMBOL)));
    obj_set(m, "constants", v_obj(consts));
    return m;
}

/* ============================== v8 module ============================== */
static void modmore_u32(Buf *b, uint32_t v) { for (int i = 0; i < 4; i++) buf_putc(b, (char)((v >> (8 * i)) & 0xff)); }
static void modmore_f64(Buf *b, double d) { uint64_t u = 0; memcpy(&u, &d, 8); for (int i = 0; i < 8; i++) buf_putc(b, (char)((u >> (8 * i)) & 0xff)); }
static int modmore_rd_u32(const unsigned char *p, int n, int *pos, uint32_t *out) {
    if (*pos + 4 > n) return 0;
    uint32_t v = (uint32_t)p[*pos] | ((uint32_t)p[*pos+1] << 8) | ((uint32_t)p[*pos+2] << 16) | ((uint32_t)p[*pos+3] << 24);
    *pos += 4; *out = v; return 1;
}
static int modmore_rd_f64(const unsigned char *p, int n, int *pos, double *out) {
    if (*pos + 8 > n) return 0;
    uint64_t u = 0;
    for (int i = 0; i < 8; i++) u |= ((uint64_t)p[*pos+i]) << (8 * i);
    *pos += 8; memcpy(out, &u, 8); return 1;
}
static void modmore_v8_ser(VM *vm, Value v, Buf *b, Obj **stack, int depth) {
    if (vm_stopped(vm)) return;
    if (depth > 128) { vm_throw_named(vm, "RangeError", "Maximum call stack size exceeded"); return; }
    if (v.t == V_UNDEF) { buf_putc(b, 'U'); return; }
    if (v.t == V_NULL) { buf_putc(b, 'N'); return; }
    if (v.t == V_BOOL) { buf_putc(b, v.u.b ? 'T' : 'F'); return; }
    if (v.t == V_NUM) { buf_putc(b, 'D'); modmore_f64(b, v.u.n); return; }
    if (v.t == V_STR) {
        const char *s = v.u.s ? v.u.s : "";
        uint32_t n = (uint32_t)strlen(s);
        buf_putc(b, 'S'); modmore_u32(b, n); buf_append_n(b, s, n); return;
    }
    if (v.t != V_OBJ || !v.u.o) {
        vm_throw_type(vm, "The value cannot be cloned");
        return;
    }
    Obj *o = v.u.o;
    if (modb_is_buf_value(v)) {
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, v, &p, &n)) { vm_throw_type(vm, "The value cannot be cloned"); return; }
        buf_putc(b, 'B'); modmore_u32(b, (uint32_t)n);
        if (n > 0 && p) buf_append_n(b, (const char *)p, (size_t)n);
        free(p); return;
    }
    for (int i = 0; i < depth; i++) if (stack[i] == o) { vm_throw_named(vm, "TypeError", "Converting circular structure to JSON"); return; }
    stack[depth] = o;
    if (o->type == OBJ_ARRAY) {
        buf_putc(b, 'A'); modmore_u32(b, (uint32_t)o->len);
        for (int i = 0; i < o->len && !vm_stopped(vm); i++)
            modmore_v8_ser(vm, o->items[i], b, stack, depth + 1);
        return;
    }
    if (o->type == OBJ_FUNC || o->type == OBJ_NATIVE) {
        vm_throw_named(vm, "Error", "Function could not be cloned");
        return;
    }
    buf_putc(b, 'O');
    int count = 0;
    for (Prop *pr = o->props; pr; pr = pr->next)
        if (pr->key && pr->key[0] != '\001' && pr->enumerable) count++;
    modmore_u32(b, (uint32_t)count);
    for (Prop *pr = o->props; pr && !vm_stopped(vm); pr = pr->next) {
        if (!pr->key || pr->key[0] == '\001' || !pr->enumerable) continue;
        uint32_t kn = (uint32_t)strlen(pr->key);
        buf_putc(b, 'S'); modmore_u32(b, kn); buf_append_n(b, pr->key, kn);
        Value pv = get_property(vm, v, pr->key);
        if (vm_stopped(vm)) return;
        modmore_v8_ser(vm, pv, b, stack, depth + 1);
    }
}
static Value modmore_v8_de(VM *vm, const unsigned char *p, int n, int *pos, int depth) {
    if (depth > 128 || *pos >= n) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
    unsigned char tag = p[(*pos)++];
    if (tag == 'U') return v_undef();
    if (tag == 'N') return v_null();
    if (tag == 'T') return v_bool(1);
    if (tag == 'F') return v_bool(0);
    if (tag == 'D') { double d = 0; if (!modmore_rd_f64(p, n, pos, &d)) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); } return v_num(d); }
    if (tag == 'S') {
        uint32_t len = 0; if (!modmore_rd_u32(p, n, pos, &len) || (int)len < 0 || *pos + (int)len > n) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
        char *s = xstrndup((const char *)p + *pos, len); *pos += (int)len;
        return v_str_take(s);
    }
    if (tag == 'B') {
        uint32_t len = 0; if (!modmore_rd_u32(p, n, pos, &len) || (int)len < 0 || *pos + (int)len > n) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
        Value out = modb_alloc_raw(vm, (int)len);
        if (out.t == V_OBJ && out.u.o) for (uint32_t i = 0; i < len; i++) modb_byte_set(out.u.o, (int)i, p[*pos + (int)i]);
        *pos += (int)len; return out;
    }
    if (tag == 'A') {
        uint32_t len = 0; if (!modmore_rd_u32(p, n, pos, &len) || len > 10000000u) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
        Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
        for (uint32_t i = 0; i < len; i++) {
            Value it = modmore_v8_de(vm, p, n, pos, depth + 1);
            if (vm_stopped(vm)) return v_undef();
            array_push_raw(a, it);
        }
        return v_obj(a);
    }
    if (tag == 'O') {
        uint32_t cnt = 0; if (!modmore_rd_u32(p, n, pos, &cnt) || cnt > 10000000u) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
        Obj *o = obj_new(OBJ_OBJECT); if (vm->object_proto) o->proto = vm->object_proto;
        for (uint32_t i = 0; i < cnt; i++) {
            Value kv = modmore_v8_de(vm, p, n, pos, depth + 1);
            if (vm_stopped(vm)) return v_undef();
            if (kv.t != V_STR) { vm_throw_named(vm, "Error", "Invalid serialization data"); return v_undef(); }
            char *key = value_to_cstring(vm, kv);
            Value val = modmore_v8_de(vm, p, n, pos, depth + 1);
            if (vm_stopped(vm)) { free(key); return v_undef(); }
            obj_set(o, key ? key : "", val); free(key);
        }
        return v_obj(o);
    }
    vm_throw_named(vm, "Error", "Invalid serialization data");
    return v_undef();
}
static Value modmore_v8_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (!strcmp(name, "getHeapStatistics")) {
        Obj *o = obj_new(OBJ_OBJECT);
        double objs = (double)gc_object_count;
        obj_set(o, "total_heap_size", v_num(objs * 96.0 + 1048576.0));
        obj_set(o, "total_heap_size_executable", v_num(524288.0));
        obj_set(o, "total_physical_size", v_num(objs * 96.0 + 1048576.0));
        obj_set(o, "total_available_size", v_num(2097152000.0));
        obj_set(o, "used_heap_size", v_num(objs * 64.0));
        obj_set(o, "heap_size_limit", v_num(2172649472.0));
        obj_set(o, "malloced_memory", v_num((double)gc_string_count * 16.0));
        obj_set(o, "peak_malloced_memory", v_num((double)gc_string_count * 16.0));
        obj_set(o, "does_zap_garbage", v_num(0));
        obj_set(o, "number_of_native_contexts", v_num(1));
        obj_set(o, "number_of_detached_contexts", v_num(0));
        obj_set(o, "total_global_handles_size", v_num(0));
        obj_set(o, "node_global_handles_size", v_num(0));
        obj_set(o, "external_memory", v_num(0));
        return v_obj(o);
    }
    if (!strcmp(name, "getHeapSpaceStatistics")) {
        const char *sn[] = {"read_only_space","new_space","old_space","code_space","shared_space","trusted_space","new_large_object_space","large_object_space","code_large_object_space","shared_large_object_space","trusted_large_object_space"};
        Obj *arr = obj_new(OBJ_ARRAY); if (vm->array_proto) arr->proto = vm->array_proto;
        for (int i = 0; i < 11; i++) {
            Obj *o = obj_new(OBJ_OBJECT);
            obj_set(o, "space_name", v_str(sn[i]));
            obj_set(o, "space_size", v_num(i == 2 ? 8388608.0 : 1048576.0));
            obj_set(o, "space_used_size", v_num(i == 2 ? (double)gc_object_count * 64.0 : 1024.0));
            obj_set(o, "space_available_size", v_num(1048576.0));
            obj_set(o, "physical_space_size", v_num(i == 2 ? 8388608.0 : 1048576.0));
            array_push_raw(arr, v_obj(o));
        }
        return v_obj(arr);
    }
    if (!strcmp(name, "getHeapCodeStatistics")) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "code_and_metadata_size", v_num(0));
        obj_set(o, "bytecode_and_metadata_size", v_num(0));
        obj_set(o, "external_script_source_size", v_num(0));
        obj_set(o, "cpu_profiler_metadata_size", v_num(0));
        return v_obj(o);
    }
    if (!strcmp(name, "getCppHeapStatistics")) {
        Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "total", v_num(0));
        return v_obj(o);
    }
    if (!strcmp(name, "cachedDataVersionTag")) return v_num(0x4a534331);
    if (!strcmp(name, "setFlagsFromString")) return v_undef();
    if (!strcmp(name, "isStringOneByteRepresentation")) return v_bool(argc > 0 && argv[0].t == V_STR);
    if (!strcmp(name, "serialize")) {
        if (argc < 1) { vm_throw_type(vm, "The \"value\" argument is required"); return v_undef(); }
        Buf b; buf_init(&b);
        Obj *stack[160]; memset(stack, 0, sizeof(stack));
        modmore_v8_ser(vm, argv[0], &b, stack, 0);
        if (vm_stopped(vm)) { free(b.data); return v_undef(); }
        Value out = modb_alloc_raw(vm, (int)b.len);
        if (out.t == V_OBJ && out.u.o) for (size_t i = 0; i < b.len; i++) modb_byte_set(out.u.o, (int)i, (unsigned char)b.data[i]);
        free(b.data);
        return out;
    }
    if (!strcmp(name, "deserialize")) {
        if (argc < 1 || argv[0].t == V_UNDEF || argv[0].t == V_NULL) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) { vm_throw_type(vm, "The \"buffer\" argument must be an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
        int pos = 0;
        Value r = modmore_v8_de(vm, p, n, &pos, 0);
        free(p);
        return r;
    }
    if (!strcmp(name, "getHeapSnapshot") || !strcmp(name, "writeHeapSnapshot") || !strcmp(name, "takeCoverage") || !strcmp(name, "stopCoverage") || !strcmp(name, "setHeapSnapshotNearHeapLimit") || !strcmp(name, "queryObjects") || !strcmp(name, "GCProfiler") || !strcmp(name, "Serializer") || !strcmp(name, "Deserializer")) {
        return v_undef();
    }
    return v_undef();
}
static Obj *modmore_make_v8(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *fns[] = {"cachedDataVersionTag","getHeapSnapshot","getHeapStatistics","getHeapSpaceStatistics","getHeapCodeStatistics","getCppHeapStatistics","setFlagsFromString","takeCoverage","stopCoverage","serialize","deserialize","writeHeapSnapshot","queryObjects","setHeapSnapshotNearHeapLimit","GCProfiler","Serializer","Deserializer","isStringOneByteRepresentation",NULL};
    for (int i = 0; fns[i]; i++) modn_def(m, fns[i], 12600);
    Obj *ph = obj_new(OBJ_OBJECT); modn_def(ph, "createHook", 12600); modn_def(ph, "on", 12600); modn_def(ph, "onInit", 12600); modn_def(ph, "onBefore", 12600); modn_def(ph, "onAfter", 12600); modn_def(ph, "onSettled", 12600); modn_def(ph, "onPromiseSettled", 12600); modn_def(ph, "onGC", 12600);
    obj_set(m, "promiseHooks", v_obj(ph));
    Obj *ss = obj_new(OBJ_OBJECT); obj_set(ss, "isBuildingSnapshot", v_bool(0)); modn_def(ss, "initialize", 12600); modn_def(ss, "getEmbedderDataSnapshot", 12600);
    obj_set(m, "startupSnapshot", v_obj(ss));
    obj_set(m, "DefaultSerializer", modn_new_fn("DefaultSerializer", 12600));
    obj_set(m, "DefaultDeserializer", modn_new_fn("DefaultDeserializer", 12600));
    return m;
}

/* ============================== tty module ============================== */
static Obj *modmore_events_proto(VM *vm) {
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value p = get_property(vm, ev, "prototype");
        if (!vm_stopped(vm) && p.t == V_OBJ && p.u.o) return p.u.o;
    }
    if (vm->object_proto) return vm->object_proto;
    return NULL;
}
static Obj *modmore_tty_proto(VM *vm, int wstream) {
    const char *key = wstream ? "\001tty_wproto" : "\001tty_rproto";
    Value pv = env_get(vm->global, key);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = modmore_events_proto(vm);
    if (wstream) {
        const char *ms[] = {"write","end","destroy","getWindowSize","clearLine","clearScreenDown","cursorTo","moveCursor",NULL};
        for (int i = 0; ms[i]; i++) modn_def(p, ms[i], 12650);
        const char *es[] = {"on","addListener","once","off","removeListener","emit","listeners","listenerCount","removeAllListeners","eventNames","setMaxListeners","getMaxListeners","hasListeners","prependListener","prependOnceListener","rawListeners",NULL};
        for (int i = 0; es[i]; i++) modn_def(p, es[i], 12651);
    } else {
        const char *ms[] = {"setRawMode","setEncoding","pause","resume","destroy","read",NULL};
        for (int i = 0; ms[i]; i++) modn_def(p, ms[i], 12652);
        const char *es[] = {"on","addListener","once","off","removeListener","emit","listeners","listenerCount","removeAllListeners","eventNames","setMaxListeners","getMaxListeners","hasListeners",NULL};
        for (int i = 0; es[i]; i++) modn_def(p, es[i], 12651);
    }
    Value out = v_obj(p);
    env_define(vm->global, key, out);
    return p;
}
static void modmore_fd_write(int fd, const char *s, size_t n) {
    size_t off = 0;
    while (off < n) { ssize_t w = write(fd, s + off, n - off); if (w <= 0) break; off += (size_t)w; }
}
static Value modmore_tty_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    if (mode >= 12640 && mode < 12641) {
        if (!strcmp(name, "isatty")) {
            if (argc < 1 || argv[0].t != V_NUM) return v_bool(0);
            int fd = (int)value_to_number(argv[0]);
            return v_bool(fd >= 0 && isatty(fd));
        }
        if (!strcmp(name, "WriteStream") || !strcmp(name, "ReadStream")) {
            int isw = !strcmp(name, "WriteStream");
            if (!vm->native_constructing) { vm_throw_type(vm, isw ? "Class WriteStream cannot be invoked without 'new'" : "Class ReadStream cannot be invoked without 'new'"); return v_undef(); }
            Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
            self->proto = modmore_tty_proto(vm, isw);
            int fd = 1;
            if (argc > 0) {
                if (argv[0].t != V_NUM) { vm_throw_type(vm, "The \"fd\" argument must be of type number"); return v_undef(); }
                fd = (int)value_to_number(argv[0]);
            }
            int tty = fd >= 0 && isatty(fd);
            if (!tty) {
                char msg[160]; snprintf(msg, sizeof(msg), "TTY initialization failed: uv_tty_init returned EINVAL (invalid argument)");
                modn_throw_code(vm, "SystemError", "ERR_TTY_INIT_FAILED", msg);
                if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "name", v_str("SystemError"));
                return v_undef();
            }
            obj_set(self, "fd", v_num(fd));
            obj_set(self, "isTTY", v_bool(tty));
            if (isw) {
                int cols = 80, rows = 24;
                const char *ce = getenv("COLUMNS"), *le = getenv("LINES");
                if (ce && atoi(ce) > 0) cols = atoi(ce);
                if (le && atoi(le) > 0) rows = atoi(le);
                if (tty) { obj_set(self, "columns", v_num(cols)); obj_set(self, "rows", v_num(rows)); }
            } else {
                obj_set(self, "isRaw", v_bool(0));
            }
            return v_obj(self);
        }
        return v_undef();
    }
    if (mode >= 12651 && mode < 12652) {
        return modn_events_method(vm, thisv, argc, argv, 4001, name);
    }
    if (mode >= 12650 && mode < 12651) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Obj *o = thisv.u.o;
        Value fdv = get_property(vm, thisv, "fd");
        int fd = fdv.t == V_NUM ? (int)fdv.u.n : 1;
        if (!strcmp(name, "write")) {
            if (argc < 1) return v_bool(1);
            char *s = modn_arg(vm, argc, argv, 0);
            if (!s) return v_bool(1);
            modmore_fd_write(fd, s, strlen(s));
            free(s);
            return v_bool(1);
        }
        if (!strcmp(name, "end")) {
            if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL && !value_is_callable_value(argv[0])) {
                char *s = modn_arg(vm, argc, argv, 0);
                if (s && *s) modmore_fd_write(fd, s, strlen(s));
                free(s);
            }
            Value av[1] = { v_str("finish") };
            modn_events_method(vm, thisv, 1, av, 4001, "emit");
            return thisv;
        }
        if (!strcmp(name, "destroy")) {
            Value av[1] = { v_str("close") };
            modn_events_method(vm, thisv, 1, av, 4001, "emit");
            return thisv;
        }
        if (!strcmp(name, "getWindowSize")) {
            Value cv = get_property(vm, thisv, "columns"), rv = get_property(vm, thisv, "rows");
            double c = cv.t == V_NUM ? cv.u.n : 80.0, r = rv.t == V_NUM ? rv.u.n : 24.0;
            Obj *arr = obj_new(OBJ_ARRAY); if (vm->array_proto) arr->proto = vm->array_proto;
            array_push_raw(arr, v_num(c)); array_push_raw(arr, v_num(r));
            return v_obj(arr);
        }
        if (!strcmp(name, "clearLine")) { modmore_fd_write(fd, "\033[2K", 4); }
        else if (!strcmp(name, "clearScreenDown")) { modmore_fd_write(fd, "\033[0J", 4); }
        else if (!strcmp(name, "cursorTo")) {
            double x = argc > 0 ? value_to_number(argv[0]) : 0; double y = argc > 1 && argv[1].t == V_NUM ? value_to_number(argv[1]) : -1;
            char seq[64]; int n = y >= 0 ? snprintf(seq, sizeof(seq), "\033[%d;%dH", (int)y + 1, (int)x + 1) : snprintf(seq, sizeof(seq), "\033[%dG", (int)x + 1);
            if (n > 0) modmore_fd_write(fd, seq, (size_t)n);
        } else if (!strcmp(name, "moveCursor")) {
            double dx = argc > 0 ? value_to_number(argv[0]) : 0, dy = argc > 1 ? value_to_number(argv[1]) : 0;
            char seq[64]; int n = snprintf(seq, sizeof(seq), "\033[%d%c\033[%d%c", (int)fabs(dy), dy >= 0 ? 'B' : 'A', (int)fabs(dx), dx >= 0 ? 'C' : 'D');
            if (n > 0) modmore_fd_write(fd, seq, (size_t)n);
        }
        (void)o;
        return v_bool(1);
    }
    if (mode >= 12652 && mode < 12653) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        if (!strcmp(name, "setRawMode")) {
            int m = argc > 0 && value_to_bool(argv[0]);
            obj_set(thisv.u.o, "isRaw", v_bool(m));
            return thisv;
        }
        if (!strcmp(name, "setEncoding") || !strcmp(name, "pause") || !strcmp(name, "resume")) return thisv;
        if (!strcmp(name, "read")) return v_null();
        if (!strcmp(name, "destroy")) {
            Value av[1] = { v_str("close") };
            modn_events_method(vm, thisv, 1, av, 4001, "emit");
            return thisv;
        }
        return thisv;
    }
    return v_undef();
}
static Obj *modmore_make_tty(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "isatty", 12640);
    const char *ct[] = {"WriteStream", "ReadStream"};
    for (int i = 0; i < 2; i++) {
        Value cv = modn_new_fn(ct[i], 12640);
        if (cv.t == V_OBJ && cv.u.o) {
            Obj *p = modmore_tty_proto(vm, i == 0);
            obj_set(cv.u.o, "prototype", v_obj(p));
            obj_set(p, "constructor", cv);
        }
        obj_set(m, ct[i], cv);
    }
    return m;
}

/* ============================== domain module ============================== */
static Value modmore_domain_stack_arr = { V_UNDEF, {0} };
static Value modmore_domain_active = { V_UNDEF, {0} };
static Value modmore_domain_module_obj = { V_UNDEF, {0} };
static void modmore_domain_sync_module(VM *vm) {
    (void)vm;
    if (modmore_domain_module_obj.t == V_OBJ && modmore_domain_module_obj.u.o) {
        Value av = (modmore_domain_active.t == V_OBJ || modmore_domain_active.t == V_NULL) ? modmore_domain_active : v_null();
        obj_set(modmore_domain_module_obj.u.o, "active", av);
        obj_set(modmore_domain_module_obj.u.o, "_stack", modmore_domain_stack_arr);
    }
}
static Obj *modmore_domain_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001domain_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = modmore_events_proto(vm);
    const char *ms[] = {"enter","exit","add","remove","bind","intercept","run","dispose","emit",NULL};
    for (int i = 0; ms[i]; i++) modn_def(p, ms[i], 12670);
    Value out = v_obj(p);
    env_define(vm->global, "\001domain_proto", out);
    return p;
}
static int modmore_domain_is(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Prop *p = obj_find_prop(v.u.o, "\001domain");
    return p && p->val.t == V_BOOL && p->val.u.b;
}
static Value modmore_domain_new_obj(VM *vm) {
    Obj *d = obj_new(OBJ_OBJECT);
    d->proto = modmore_domain_proto(vm);
    obj_define_data(d, "\001domain", v_bool(1), 0, 0, 1);
    Obj *members = obj_new(OBJ_ARRAY); if (vm->array_proto) members->proto = vm->array_proto;
    obj_set(d, "members", v_obj(members));
    modn_events_obj(vm, v_obj(d), 1);
    Value ev = get_property(vm, v_obj(d), "\001events");
    if (ev.t == V_OBJ && ev.u.o) obj_set(d, "_events", ev);
    obj_set(d, "_eventsCount", v_num(0));
    obj_set(d, "_maxListeners", v_num(10));
    Obj *handlers = obj_new(OBJ_ARRAY); if (vm->array_proto) handlers->proto = vm->array_proto;
    obj_define_data(d, "\001em_handlers", v_obj(handlers), 1, 0, 1);
    return v_obj(d);
}
static int modmore_domain_has_error_listener(VM *vm, Obj *d) {
    Value ev = get_property(vm, v_obj(d), "\001events");
    if (vm_stopped(vm)) return 0;
    if (ev.t != V_OBJ || !ev.u.o) return 0;
    Value arr = get_property(vm, ev, "e:error");
    if (vm_stopped(vm)) return 0;
    if (arr.t == V_OBJ && arr.u.o && arr.u.o->type == OBJ_ARRAY) return arr.u.o->len > 0;
    return 0;
}
static Value modmore_domain_emit_error(VM *vm, Obj *d, Value err) {
    if (modmore_domain_has_error_listener(vm, d)) {
        Value av[2] = { v_str("error"), err };
        return modn_events_method(vm, v_obj(d), 2, av, 4001, "emit");
    }
    vm->throwing = 1;
    vm->thrown = err;
    return v_undef();
}
static Obj *modmore_domain_active_obj(VM *vm) {
    if (modmore_domain_active.t == V_OBJ && modmore_domain_active.u.o && modmore_domain_is(modmore_domain_active))
        return modmore_domain_active.u.o;
    (void)vm;
    return NULL;
}
static void modmore_domain_enter_obj(VM *vm, Obj *d) {
    if (!d) return;
    modmore_domain_active = v_obj(d);
    if (modmore_domain_stack_arr.t == V_OBJ && modmore_domain_stack_arr.u.o)
        array_push_raw(modmore_domain_stack_arr.u.o, v_obj(d));
    modmore_domain_sync_module(vm);
}
static void modmore_domain_exit_obj(VM *vm, Obj *d) {
    if (modmore_domain_stack_arr.t == V_OBJ && modmore_domain_stack_arr.u.o) {
        Obj *a = modmore_domain_stack_arr.u.o;
        for (int i = a->len - 1; i >= 0; i--) {
            if (a->items[i].t == V_OBJ && a->items[i].u.o == d) {
                for (int j = i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
                a->len--; break;
            }
        }
        if (a->len > 0 && a->items[a->len - 1].t == V_OBJ) modmore_domain_active = a->items[a->len - 1];
        else modmore_domain_active = v_undef();
    } else modmore_domain_active = v_undef();
    modmore_domain_sync_module(vm);
}
static Value modmore_domain_run(VM *vm, Obj *d, Value fn, Value thisv, int argc, Value *argv) {
    if (!value_is_callable_value(fn)) { vm_throw_type(vm, "The \"fn\" argument must be of type function"); return v_undef(); }
    modmore_domain_enter_obj(vm, d);
    Value r = call_value(vm, fn, thisv, argc, argv);
    if (vm->throwing) {
        Value err = vm->thrown;
        vm->throwing = 0; vm->thrown = v_undef();
        modmore_domain_exit_obj(vm, d);
        return modmore_domain_emit_error(vm, d, err);
    }
    modmore_domain_exit_obj(vm, d);
    return r;
}
static Value modmore_domain_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12660 && mode < 12661) {
        if (!strcmp(name, "create") || !strcmp(name, "createDomain")) return modmore_domain_new_obj(vm);
        if (!strcmp(name, "Domain")) return modmore_domain_new_obj(vm);
        return v_undef();
    }
    if (mode >= 12661 && mode < 12662) {
        return modmore_domain_new_obj(vm);
    }
    if (mode >= 12678 && mode < 12679) {
        Value datav = modx_fn_data(vm, fn);
        if (datav.t == V_OBJ && datav.u.o) {
            Value dv = get_property(vm, datav, "\001domain");
            Value err = argc > 0 ? argv[0] : v_undef();
            if (dv.t == V_OBJ && dv.u.o) return modmore_domain_emit_error(vm, dv.u.o, err);
        }
        return v_undef();
    }
    if (mode >= 12675 && mode < 12676) {
        Value datav = modx_fn_data(vm, fn);
        if (datav.t != V_OBJ || !datav.u.o) return v_undef();
        Value dv = get_property(vm, datav, "\001domain");
        Value f = get_property(vm, datav, "\001fn");
        Obj *d = dv.t == V_OBJ && dv.u.o ? dv.u.o : modmore_domain_active_obj(vm);
        if (!d) return call_value(vm, f, thisv, argc, argv);
        return modmore_domain_run(vm, d, f, thisv, argc, argv);
    }
    if (mode >= 12670 && mode < 12671) {
        if (thisv.t != V_OBJ || !thisv.u.o || !modmore_domain_is(thisv)) {
            if (!strcmp(name, "run") || !strcmp(name, "bind") || !strcmp(name, "intercept")) {
                Obj *d = modmore_domain_active_obj(vm);
                if (d) thisv = v_obj(d);
            }
        }
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *d = thisv.u.o;
        if (!strcmp(name, "enter")) { modmore_domain_enter_obj(vm, d); return thisv; }
        if (!strcmp(name, "exit")) {
            modmore_domain_exit_obj(vm, d);
            Value ev = get_property(vm, v_obj(d), "\001events");
            if (!vm_stopped(vm) && ev.t == V_OBJ && ev.u.o) obj_set(d, "_eventsCount", v_num(0));
            return thisv;
        }
        if (!strcmp(name, "add")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) { vm_throw_type(vm, "The \"emitter\" argument must be an object"); return v_undef(); }
            Obj *em = argv[0].u.o;
            Value mv = get_property(vm, thisv, "members");
            if (mv.t == V_OBJ && mv.u.o && mv.u.o->type == OBJ_ARRAY) {
                int found = 0;
                for (int i = 0; i < mv.u.o->len; i++) if (mv.u.o->items[i].t == V_OBJ && mv.u.o->items[i].u.o == em) { found = 1; break; }
                if (!found) array_push_raw(mv.u.o, argv[0]);
            }
            if (em != d) {
                Value onv = get_property(vm, argv[0], "on");
                if (!vm_stopped(vm) && value_is_callable_value(onv)) {
                    Obj *holder = obj_new(OBJ_OBJECT);
                    obj_set(holder, "\001domain", thisv);
                    Value h = modx_fn(vm, "domainError", 12678, v_obj(holder));
                    Value av[2] = { v_str("error"), h };
                    call_value(vm, onv, argv[0], 2, av);
                    if (vm_stopped(vm)) return v_undef();
                    Value hs = get_property(vm, thisv, "\001em_handlers");
                    if (hs.t == V_OBJ && hs.u.o) {
                        Obj *pair = obj_new(OBJ_ARRAY);
                        array_push_raw(pair, argv[0]); array_push_raw(pair, h);
                        array_push_raw(hs.u.o, v_obj(pair));
                    }
                } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
            return thisv;
        }
        if (!strcmp(name, "remove")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return thisv;
            Obj *em = argv[0].u.o;
            Value mv = get_property(vm, thisv, "members");
            if (mv.t == V_OBJ && mv.u.o && mv.u.o->type == OBJ_ARRAY) {
                Obj *a = mv.u.o;
                for (int i = 0; i < a->len; i++) if (a->items[i].t == V_OBJ && a->items[i].u.o == em) {
                    for (int j = i; j + 1 < a->len; j++) a->items[j] = a->items[j + 1];
                    a->len--; break;
                }
            }
            Value hs = get_property(vm, thisv, "\001em_handlers");
            if (hs.t == V_OBJ && hs.u.o && hs.u.o->type == OBJ_ARRAY) {
                Obj *arr = hs.u.o;
                for (int i = 0; i < arr->len; i++) {
                    Value pv = arr->items[i];
                    if (pv.t != V_OBJ || !pv.u.o || pv.u.o->type != OBJ_ARRAY || pv.u.o->len < 2) continue;
                    Value ev0 = pv.u.o->items[0];
                    if (ev0.t == V_OBJ && ev0.u.o == em) {
                        Value remv = get_property(vm, ev0, "removeListener");
                        if (!vm_stopped(vm) && value_is_callable_value(remv)) {
                            Value av[2] = { v_str("error"), pv.u.o->items[1] };
                            call_value(vm, remv, ev0, 2, av);
                            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                        }
                        for (int j = i; j + 1 < arr->len; j++) arr->items[j] = arr->items[j + 1];
                        arr->len--; i--; continue;
                    }
                }
            }
            return thisv;
        }
        if (!strcmp(name, "bind") || !strcmp(name, "intercept")) {
            if (argc < 1 || !value_is_callable_value(argv[0])) { vm_throw_type(vm, "The \"fn\" argument must be of type function"); return v_undef(); }
            Obj *holder = obj_new(OBJ_OBJECT);
            obj_set(holder, "\001domain", thisv);
            obj_set(holder, "\001fn", argv[0]);
            return modx_fn(vm, "domainBound", 12675, v_obj(holder));
        }
        if (!strcmp(name, "run")) {
            if (argc < 1) { vm_throw_type(vm, "The \"fn\" argument must be of type function"); return v_undef(); }
            return modmore_domain_run(vm, d, argv[0], v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
        }
        if (!strcmp(name, "dispose")) {
            Value mv = get_property(vm, thisv, "members");
            if (mv.t == V_OBJ && mv.u.o && mv.u.o->type == OBJ_ARRAY) {
                while (mv.u.o->len > 0) {
                    Value em = mv.u.o->items[0];
                    Value av[1] = { em };
                    modmore_domain_native(vm, thisv, 1, av, 12670, "remove", fn);
                }
            }
            return thisv;
        }
        if (!strcmp(name, "emit")) {
            if (argc > 0 && argv[0].t == V_STR && argv[0].u.s && !strcmp(argv[0].u.s, "error"))
                return modmore_domain_emit_error(vm, d, argc > 1 ? argv[1] : v_undef());
            return modn_events_method(vm, thisv, argc, argv, 4001, "emit");
        }
        return v_undef();
    }
    return v_undef();
}
static Obj *modmore_make_domain(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Value ctor = modn_new_fn("Domain", 12661);
    Obj *proto = modmore_domain_proto(vm);
    if (ctor.t == V_OBJ && ctor.u.o) { obj_set(ctor.u.o, "prototype", v_obj(proto)); obj_set(proto, "constructor", ctor); }
    obj_set(m, "Domain", ctor);
    modn_def(m, "create", 12660);
    modn_def(m, "createDomain", 12660);
    if (modmore_domain_stack_arr.t == V_UNDEF) {
        Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
        modmore_domain_stack_arr = v_obj(a);
    }
    if (modmore_domain_active.t == V_UNDEF) modmore_domain_active = v_undef();
    modmore_domain_module_obj = v_obj(m);
    obj_set(m, "_stack", modmore_domain_stack_arr);
    obj_set(m, "active", modmore_domain_active.t == V_OBJ || modmore_domain_active.t == V_NULL ? modmore_domain_active : v_null());
    return m;
}

/* ============================== async_hooks module ============================== */
static Obj *modmore_ah_proto(VM *vm, const char *key, const char *ctor_name, const char *const *methods, int n, double mode) {
    Value pv = env_get(vm->global, key);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT);
    if (vm->object_proto) p->proto = vm->object_proto;
    for (int i = 0; i < n; i++) modn_def(p, methods[i], mode);
    obj_set(p, "constructor", modn_new_fn(ctor_name, mode + 10));
    Value out = v_obj(p); env_define(vm->global, key, out);
    return p;
}
static Value modmore_als_store(VM *vm, Obj *o) {
    Value av = get_property(vm, v_obj(o), "\001als");
    if (vm_stopped(vm)) return v_undef();
    if (av.t != V_OBJ || !av.u.o || av.u.o->type != OBJ_ARRAY) {
        Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
        obj_define_data(o, "\001als", v_obj(a), 1, 0, 1);
        return v_undef();
    }
    if (av.u.o->len <= 0) return v_undef();
    return av.u.o->items[av.u.o->len - 1];
}
static Obj *modmore_als_array(VM *vm, Obj *o) {
    Value av = get_property(vm, v_obj(o), "\001als");
    if (vm_stopped(vm)) return NULL;
    if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) return av.u.o;
    Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
    obj_define_data(o, "\001als", v_obj(a), 1, 0, 1);
    return a;
}
static Value modmore_ah_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    if (mode >= 12700 && mode < 12701) {
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        if (!strcmp(name, "getStore")) return modmore_als_store(vm, thisv.u.o);
        if (!strcmp(name, "enterWith") || !strcmp(name, "disable") || !strcmp(name, "exit"))
            return modmore_ah_native(vm, thisv, argc, argv, 12704, name, fn);
        if (!strcmp(name, "bind")) {
            Value av[2] = { argc > 0 ? argv[0] : v_undef(), thisv };
            return modmore_ah_native(vm, thisv, argc > 0 ? 1 : 0, av, 12702, "bind", fn);
        }
        if (argc < 2 || !value_is_callable_value(argv[1])) { vm_throw_type(vm, "The \"callback\" argument must be of type function"); return v_undef(); }
        Obj *a = modmore_als_array(vm, thisv.u.o);
        if (!a) return v_undef();
        array_push_raw(a, argv[0]);
        Value r = call_value(vm, argv[1], v_undef(), argc > 2 ? argc - 2 : 0, argc > 2 ? argv + 2 : NULL);
        Value av = get_property(vm, thisv, "\001als");
        if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 0) av.u.o->len--;
        return r;
    }
    if (mode >= 12701 && mode < 12702) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        return modmore_als_store(vm, thisv.u.o);
    }
    if (mode >= 12702 && mode < 12703) { /* bind(fn) / static bind */
        int fnidx = 0;
        if (argc < 1 || !value_is_callable_value(argv[0])) {
            if (argc > 1 && value_is_callable_value(argv[1])) fnidx = 1;
            else { vm_throw_type(vm, "The \"callback\" argument must be of type function"); return v_undef(); }
        }
        Obj *holder = obj_new(OBJ_OBJECT);
        Value store = v_undef();
        Obj *als = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : NULL;
        if (als) {
            Prop *mp = obj_find_prop(als, "\001als");
            if (mp && mp->val.t == V_OBJ && mp->val.u.o && mp->val.u.o->type == OBJ_ARRAY && mp->val.u.o->len > 0) store = mp->val.u.o->items[mp->val.u.o->len - 1];
            obj_set(holder, "\001als", thisv);
        }
        obj_set(holder, "\001fn", argv[fnidx]); obj_set(holder, "\001store", store);
        Obj *domain_ret = modx_fn(vm, "alsBound", 12705, v_obj(holder)).u.o;
        return v_obj(domain_ret);
    }
    if (mode >= 12703 && mode < 12704) { /* AsyncResource methods */
        if (!strcmp(name, "bind")) {
            Value av[2] = { argc > 0 ? argv[0] : v_undef(), thisv };
            return modmore_ah_native(vm, thisv, argc > 0 ? 1 : 0, av, 12702, "bind", fn);
        }
        if (strcmp(name, "runInAsyncScope")) return v_undef();
        if (argc < 1 || !value_is_callable_value(argv[0])) { vm_throw_type(vm, "The \"fn\" argument must be of type function"); return v_undef(); }
        Value th = argc > 1 ? argv[1] : v_undef();
        return call_value(vm, argv[0], th, argc > 2 ? argc - 2 : 0, argc > 2 ? argv + 2 : NULL);
    }
    if (mode >= 12704 && mode < 12705) { /* enterWith/enter/exit/disable/emitDestroy */
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        if (!strcmp(name, "enterWith")) {
            Obj *a = modmore_als_array(vm, thisv.u.o);
            if (!a) return v_undef();
            if (a->len > 0) a->items[a->len - 1] = argc > 0 ? argv[0] : v_undef();
            else array_push_raw(a, argc > 0 ? argv[0] : v_undef());
            return v_undef();
        }
        if (!strcmp(name, "disable")) { Obj *a = modmore_als_array(vm, thisv.u.o); if (a) a->len = 0; return v_undef(); }
        if (!strcmp(name, "exit")) {
            Value av = get_property(vm, thisv, "\001als");
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 0) av.u.o->len--;
            return v_undef();
        }
        if (!strcmp(name, "emitDestroy") || !strcmp(name, "asyncInit")) return v_undef();
        if (!strcmp(name, "bind") && argc > 0) {
            Value av[1] = { argv[0] };
            return modmore_ah_native(vm, thisv, 1, av, 12702, "bind", fn);
        }
        return v_undef();
    }
    if (mode >= 12705 && mode < 12706) { /* bound */
        Value datav = modx_fn_data(vm, fn);
        if (datav.t != V_OBJ || !datav.u.o) return v_undef();
        Value f = get_property(vm, datav, "\001fn");
        Value alsv = get_property(vm, datav, "\001als");
        Obj *a = NULL;
        if (alsv.t == V_OBJ && alsv.u.o) a = modmore_als_array(vm, alsv.u.o);
        if (a) array_push_raw(a, get_property(vm, datav, "\001store"));
        Value r = call_value(vm, f, thisv, argc, argv);
        if (a) { Value av = get_property(vm, v_obj(alsv.u.o), "\001als"); if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 0) av.u.o->len--; }
        return r;
    }
    if (mode >= 12710 && mode < 12712) { /* constructors */
        const char *key = mode >= 12711 ? "\001ah_res_proto" : "\001ah_als_proto";
        Value pv = env_get(vm->global, key);
        Obj *self = (thisv.t == V_OBJ && thisv.u.o) ? thisv.u.o : obj_new(OBJ_OBJECT);
        if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
        else if (vm->object_proto) self->proto = vm->object_proto;
        if (mode >= 12711) { obj_set(self, "asyncId", v_num(1)); obj_set(self, "triggerAsyncId", v_num(0)); }
        return v_obj(self);
    }
    if (mode >= 12712 && mode < 12713) {
        Obj *o = obj_new(OBJ_OBJECT);
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
            Prop *pr = argv[0].u.o->props;
            for (; pr; pr = pr->next) if (pr->key && pr->key[0] != '\001' && pr->enumerable) obj_set(o, pr->key, get_property(vm, argv[0], pr->key));
        }
        modn_def(o, "enable", 12713); modn_def(o, "disable", 12713);
        const char *ns[] = {"init","before","after","destroy","promiseResolve","gcstart","gcdone","finalize","bootstrap","settled","settledAfter","importModuleDynamically","loadModuleDynamically",NULL};
        for (int i = 0; ns[i]; i++) modn_def(o, ns[i], 12713);
        return v_obj(o);
    }
    if (mode >= 12713 && mode < 12714) return v_undef();
    if (mode >= 12714 && mode < 12715) return v_num(1);
    return v_undef();
}
static Obj *modmore_make_async_hooks(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *als[] = {"run","getStore","enterWith","disable","exit","bind",NULL};
    Obj *alsp = modmore_ah_proto(vm, "\001ah_als_proto", "AsyncLocalStorage", als, 6, 12700);
    const char *res[] = {"runInAsyncScope","emitDestroy","bind",NULL};
    Obj *resp = modmore_ah_proto(vm, "\001ah_res_proto", "AsyncResource", res, 3, 12703);
    (void)alsp; (void)resp;
    modn_def(m, "createHook", 12712);
    modn_def(m, "executionAsyncId", 12714);
    modn_def(m, "triggerAsyncId", 12714);
    modn_def(m, "asyncId", 12714);
    Value alsc = modn_new_fn("AsyncLocalStorage", 12710);
    if (alsc.t == V_OBJ && alsc.u.o) { obj_set(alsc.u.o, "prototype", env_get(vm->global, "\001ah_als_proto")); obj_set(alsp, "constructor", alsc); }
    modn_def(alsc.t == V_OBJ && alsc.u.o ? alsc.u.o : m, "bind", 12702);
    obj_set(m, "AsyncLocalStorage", alsc);
    Value resc = modn_new_fn("AsyncResource", 12711);
    if (resc.t == V_OBJ && resc.u.o) {
        obj_set(resc.u.o, "prototype", env_get(vm->global, "\001ah_res_proto"));
        obj_set(resp, "constructor", resc);
        modn_def(resc.u.o, "bind", 12702);
    }
    obj_set(m, "AsyncResource", resc);
    obj_set(m, "async_hooks", v_obj(m));
    return m;
}
/* ============================== stream/web module ============================== */
static Obj *modmore_make_stream_web(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *names[] = {
        "ReadableStream","ReadableStreamDefaultReader","ReadableStreamBYOBReader",
        "ReadableStreamBYOBRequest","ReadableByteStreamController","ReadableStreamDefaultController",
        "TransformStream","TransformStreamDefaultController","WritableStream",
        "WritableStreamDefaultWriter","WritableStreamDefaultController",
        "ByteLengthQueuingStrategy","CountQueuingStrategy","TextEncoderStream",
        "TextDecoderStream","CompressionStream","DecompressionStream",NULL
    };
    for (int i = 0; names[i]; i++) {
        Value v = env_get(vm->global, names[i]);
        if (v.t != V_UNDEF) obj_set(m, names[i], v);
    }
    return m;
}
static void modmore_gc_mark(void) {
    for (int i = 0; i < modmore_vm_ctx_count; i++) {
        if (modmore_vm_ctxs[i].sandbox) gc_mark_obj(modmore_vm_ctxs[i].sandbox);
        if (modmore_vm_ctxs[i].env) gc_mark_env(modmore_vm_ctxs[i].env);
    }
    gc_mark_value(modmore_domain_stack_arr);
    gc_mark_value(modmore_domain_active);
    gc_mark_value(modmore_domain_module_obj);
}
static Value modmore_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 12600 && mode < 12610) return modmore_v8_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12610 && mode < 12640) return modmore_vm_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12640 && mode < 12660) return modmore_tty_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12660 && mode < 12700) return modmore_domain_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12700 && mode < 12720) return modmore_ah_native(vm, thisv, argc, argv, mode, name, fn);
    return v_undef();
}
