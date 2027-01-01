/* c-JSC node:module API surface: real Module constructor/prototype,
 * require(module) callable export object, wrap/wrapper, _stat,
 * _readPackage and helper lookup functions. Native modes 16900-16999. */

static void mma_fn_meta(Obj *f, const char *name, double length) {
    if (!f) return;
    if (name && (!f->name || strcmp(f->name, name))) {
        free(f->name);
        f->name = xstrdup(name);
    }
    Prop *lp = obj_find_prop(f, "length");
    if (lp) { lp->val = v_num(length); lp->writable = 0; lp->enumerable = 0; lp->configurable = 1; }
    else obj_define_data(f, "length", v_num(length), 0, 0, 1);
    Prop *np = obj_find_prop(f, "name");
    if (np) { np->val = v_str(f->name ? f->name : ""); np->writable = 0; np->enumerable = 0; np->configurable = 1; }
    else obj_define_data(f, "name", v_str(f->name ? f->name : ""), 0, 0, 1);
}

static Value mma_hidden(VM *vm, const char *key) {
    Value v = env_get(vm->global, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    return v;
}
static void mma_store(VM *vm, const char *key, Value v) {
    env_define(vm->global, key, v);
}
static Obj *mma_proto_obj(VM *vm) {
    Value cv = mma_hidden(vm, "\001_mma_module_ctor");
    if (cv.t == V_OBJ && cv.u.o) {
        Prop *pp = obj_find_prop(cv.u.o, "prototype");
        if (pp && pp->val.t == V_OBJ && pp->val.u.o) return pp->val.u.o;
    }
    return NULL;
}
static Value mma_copy_fn(VM *vm, Obj *old, Obj *m, const char *key) {
    Value v = get_property(vm, v_obj(old), key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (v.t != V_UNDEF) obj_set(m, key, v);
    return v;
}
static Value mma_make_wrap_fn(VM *vm) {
    Value f = modn_new_fn("wrap", 16910);
    if (f.t == V_OBJ && f.u.o) mma_fn_meta(f.u.o, "wrap", 1);
    mma_store(vm, "\001_mma_wrap_fn", f);
    return f;
}
static Value mma_make_stat_fn(VM *vm) {
    Value f = modn_new_fn("stat", 16904);
    if (f.t == V_OBJ && f.u.o) mma_fn_meta(f.u.o, "stat", 1);
    mma_store(vm, "\001_mma_stat_fn", f);
    return f;
}
static Value mma_make_readpkg_fn(VM *vm) {
    Value f = modn_new_fn("_readPackage", 16905);
    if (f.t == V_OBJ && f.u.o) mma_fn_meta(f.u.o, "_readPackage", 1);
    mma_store(vm, "\001_mma_readpkg_fn", f);
    return f;
}

static void mma_def_accessor(Obj *o, const char *key, Value getter, Value setter, int configurable) {
    obj_define_accessor(o, key, getter, setter);
    Prop *p = obj_find_prop(o, key);
    if (p) { p->enumerable = 0; p->configurable = configurable; }
}

static Value mma_make_module_ctor(VM *vm) {
    Obj *proto = obj_new(OBJ_OBJECT);
    if (vm->object_proto) proto->proto = vm->object_proto;
    Value ctor = modn_new_fn("Module", 16900);
    Obj *c = ctor.t == V_OBJ ? ctor.u.o : NULL;
    if (c) {
        mma_fn_meta(c, "Module", 0);
        obj_define_data(c, "prototype", v_obj(proto), 1, 0, 0);
        mma_store(vm, "\001_mma_module_ctor", ctor);
    }
    /* prototype own keys in Node order: constructor, isPreloading, parent,
     * load, require, _compile */
    Value g_ctor = modn_new_fn("get", 16920);
    Value g_pre = modn_new_fn("get", 16921);
    Value g_parent = modn_new_fn("get", 16922);
    if (g_ctor.t == V_OBJ && g_ctor.u.o) mma_fn_meta(g_ctor.u.o, "get", 0);
    if (g_pre.t == V_OBJ && g_pre.u.o) mma_fn_meta(g_pre.u.o, "get", 0);
    if (g_parent.t == V_OBJ && g_parent.u.o) mma_fn_meta(g_parent.u.o, "get", 0);
    mma_def_accessor(proto, "constructor", g_ctor, v_undef(), 0);
    mma_def_accessor(proto, "isPreloading", g_pre, v_undef(), 0);
    mma_def_accessor(proto, "parent", g_parent, v_undef(), 0);
    Value loadf = modn_new_fn("", 16901);
    Value reqf = modn_new_fn("", 16902);
    Value compf = modn_new_fn("", 16903);
    if (loadf.t == V_OBJ && loadf.u.o) mma_fn_meta(loadf.u.o, "", 1);
    if (reqf.t == V_OBJ && reqf.u.o) mma_fn_meta(reqf.u.o, "", 1);
    if (compf.t == V_OBJ && compf.u.o) mma_fn_meta(compf.u.o, "", 3);
    obj_set(proto, "load", loadf);
    obj_set(proto, "require", reqf);
    obj_set(proto, "_compile", compf);
    return ctor;
}

static Value mma_stat_native(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) {
        const char *got = argc < 1 || argv[0].t == V_UNDEF ? "undefined" : "non-string";
        char msg[160];
        snprintf(msg, sizeof(msg), "The \"filename\" argument must be of type string. Received %s", got);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        return v_undef();
    }
    const char *p = argv[0].u.s ? argv[0].u.s : "";
    struct stat st;
    if (stat(p, &st) != 0) return v_num((double)(-errno));
    if (S_ISDIR(st.st_mode)) return v_num(1);
    return v_num(0);
}

static Value mma_read_package_native(VM *vm, int argc, Value *argv) {
    const char *arg = ".";
    char *argbuf = NULL;
    if (argc > 0) {
        Value sv = value_to_string(vm, argv[0]);
        if (vm_stopped(vm)) return v_undef();
        argbuf = value_to_cstring(vm, sv);
        if (!argbuf) argbuf = xstrdup("");
        arg = argbuf;
    }
    char full[PATH_MAX * 2];
    if (arg[0] == '/') snprintf(full, sizeof(full), "%s", arg);
    else {
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), ".");
        snprintf(full, sizeof(full), "%s/%s", cwd, arg);
    }
    size_t fl = strlen(full);
    while (fl > 1 && full[fl - 1] == '/') full[--fl] = 0;
    char pj[PATH_MAX * 2];
    if (!strcmp(full, "/")) snprintf(pj, sizeof(pj), "/package.json");
    else snprintf(pj, sizeof(pj), "%s/package.json", full);
    char *norm = mod_normalize_abs(pj);
    if (norm) snprintf(pj, sizeof(pj), "%s", norm);
    free(norm);
    free(argbuf);

    Obj *out = obj_new(OBJ_OBJECT);
    out->proto = NULL;
    out->proto_is_null_explicit = 1;
    int exists = mme_is_file(pj);
    const char *ptype = "none";
    if (exists) {
        char *src = read_file(pj);
        if (src) {
            int ok = 0;
            Value pv = json_parse_cstr(vm, src, &ok);
            free(src);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ok = 0; pv = v_undef(); }
            if (!(ok && pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_OBJECT)) {
                vm_throw_named(vm, "Error", "Invalid package config");
                if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                    char em[PATH_MAX + 64];
                    snprintf(em, sizeof(em), "Invalid package config %s.", pj);
                    obj_set(vm->thrown.u.o, "message", v_str(em));
                    obj_set(vm->thrown.u.o, "code", v_str("ERR_INVALID_PACKAGE_CONFIG"));
                }
                return v_undef();
            }
            if (ok && pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_OBJECT) {
                Obj *po = pv.u.o;
                /* Node package_json_reader exposes fields in canonical order:
                 * name, main, type, imports, exports. */
                static const char *canon[5] = {"name", "main", "type", "imports", "exports"};
                for (int ci = 0; ci < 5; ci++) {
                    Prop *pr = obj_find_prop(po, canon[ci]);
                    if (!pr || pr->accessor || !pr->enumerable) continue;
                    Value v = pr->val;
                    if (!strcmp(canon[ci], "type")) {
                        if (v.t == V_STR && v.u.s && (!strcmp(v.u.s, "module") || !strcmp(v.u.s, "commonjs"))) ptype = v.u.s;
                        else ptype = "none";
                        obj_set(out, "type", v_str(ptype));
                    } else if (!strcmp(canon[ci], "name") || !strcmp(canon[ci], "main")) {
                        if (v.t == V_STR) obj_set(out, canon[ci], v);
                    } else {
                        if (v.t != V_UNDEF) obj_set(out, canon[ci], v);
                    }
                }
                if (!obj_find_prop(out, "type")) obj_set(out, "type", v_str(ptype));
            } else {
                obj_set(out, "type", v_str("none"));
            }
        } else obj_set(out, "type", v_str("none"));
    } else obj_set(out, "type", v_str("none"));
    obj_set(out, "exists", v_bool(exists ? 1 : 0));
    obj_set(out, "pjsonPath", v_str(pj));
    return v_obj(out);
}

static Value mma_require_from(VM *vm, Value thisv, int argc, Value *argv, int is_load) {
    if (argc < 1) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"id\" argument must be of type string. Received undefined");
        return v_undef();
    }
    Value sv = argv[0];
    if (sv.t != V_STR) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"id\" argument must be of type string");
        return v_undef();
    }
    const char *spec = sv.u.s ? sv.u.s : "";
    if (mod_is_node_builtin(spec)) {
        Value r = mod_node_builtin_exports(vm, spec);
        if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "exports", r);
        return r;
    }
    char *from = xstrdup(".");
    if (thisv.t == V_OBJ && thisv.u.o) {
        Value fv = get_property(vm, thisv, "filename");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); fv = v_undef(); }
        if (fv.t == V_STR && fv.u.s && fv.u.s[0]) { free(from); from = xstrdup(fv.u.s); }
    }
    char out[PATH_MAX], err[1024], code[64];
    if (!mod_cjs_resolve(vm, spec, from, out, err, sizeof(err), code, sizeof(code)) || vm_stopped(vm)) {
        if (!vm_stopped(vm)) mod_cjs_throw_require(vm, spec, from, err, code);
        free(from);
        return v_undef();
    }
    free(from);
    Obj *parent = (thisv.t == V_OBJ) ? thisv.u.o : NULL;
    Value r = mod_cjs_load(vm, out, parent, 0);
    if (is_load && thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "exports", r);
    return r;
}

static Value mma_construct_module(VM *vm, int argc, Value *argv) {
    Obj *inst = obj_new(OBJ_OBJECT);
    Obj *proto = mma_proto_obj(vm);
    inst->proto = proto ? proto : vm->object_proto;
    Value idv = (argc > 0 && argv[0].t != V_UNDEF) ? argv[0] : v_str("");
    if (idv.t == V_STR) obj_set(inst, "id", idv);
    else { Value s = value_to_string(vm, idv); obj_set(inst, "id", s); }
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); obj_set(inst, "id", v_str("")); }
    obj_set(inst, "path", v_str("."));
    obj_set(inst, "exports", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(inst, "filename", v_null());
    obj_set(inst, "loaded", v_bool(0));
    obj_set(inst, "children", v_obj(obj_new(OBJ_ARRAY)));
    Value parent = argc > 1 ? argv[1] : v_undef();
    obj_define_data(inst, "\001_mma_parent", parent, 1, 0, 1);
    return v_obj(inst);
}

static Value mma_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode == 16900) return mma_construct_module(vm, argc, argv);
    if (mode == 16901) return mma_require_from(vm, thisv, argc, argv, 1);
    if (mode == 16902) return mma_require_from(vm, thisv, argc, argv, 0);
    if (mode == 16903) { /* _compile(content, filename): load compiled file if available */
        if (argc > 1 && argv[1].t == V_STR && argv[1].u.s && argv[1].u.s[0]) {
            Value r = mod_cjs_load(vm, argv[1].u.s, thisv.t == V_OBJ ? thisv.u.o : NULL, 0);
            if (thisv.t == V_OBJ && thisv.u.o && !vm_stopped(vm)) obj_set(thisv.u.o, "exports", r);
            return v_undef();
        }
        return v_undef();
    }
    if (mode == 16904) return mma_stat_native(vm, argc, argv);
    if (mode == 16905) return mma_read_package_native(vm, argc, argv);
    if (mode == 16910) { /* wrap(script) */
        Value wv = mma_hidden(vm, "\001_mma_wrapper");
        if (wv.t != V_OBJ || !wv.u.o || wv.u.o->type != OBJ_ARRAY || wv.u.o->len < 2) return v_str("");
        Value a = value_to_string(vm, argc > 0 ? argv[0] : v_undef());
        if (vm_stopped(vm)) return v_undef();
        const char *s = a.u.s ? a.u.s : "";
        const char *p0 = wv.u.o->items[0].t == V_STR && wv.u.o->items[0].u.s ? wv.u.o->items[0].u.s : "";
        const char *p1 = wv.u.o->items[1].t == V_STR && wv.u.o->items[1].u.s ? wv.u.o->items[1].u.s : "";
        Buf b; buf_init(&b);
        buf_append(&b, p0); buf_append(&b, s); buf_append(&b, p1);
        char *out = buf_take(&b);
        Value r = v_str(out); free(out); return r;
    }
    if (mode == 16918) { /* get wrap function */
        Value f = mma_hidden(vm, "\001_mma_wrap_fn");
        if (f.t != V_OBJ) f = mma_make_wrap_fn(vm);
        return f;
    }
    if (mode == 16919) { /* set wrap */
        if (argc > 0) mma_store(vm, "\001_mma_wrap_fn", argv[0]);
        return v_undef();
    }
    if (mode == 16923) { /* get wrapper array */
        Value wv = mma_hidden(vm, "\001_mma_wrapper");
        if (wv.t == V_OBJ && wv.u.o) return wv;
        Obj *a = obj_new(OBJ_ARRAY);
        array_push_raw(a, v_str("(function (exports, require, module, __filename, __dirname) { "));
        array_push_raw(a, v_str("\n});"));
        mma_store(vm, "\001_mma_wrapper", v_obj(a));
        return v_obj(a);
    }
    if (mode == 16924) { /* set wrapper */
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY)
            mma_store(vm, "\001_mma_wrapper", argv[0]);
        return v_undef();
    }
    if (mode == 16914) { Value f = mma_hidden(vm, "\001_mma_stat_fn"); if (f.t != V_OBJ) f = mma_make_stat_fn(vm); return f; }
    if (mode == 16915) { if (argc > 0) mma_store(vm, "\001_mma_stat_fn", argv[0]); return v_undef(); }
    if (mode == 16916) { Value f = mma_hidden(vm, "\001_mma_readpkg_fn"); if (f.t != V_OBJ) f = mma_make_readpkg_fn(vm); return f; }
    if (mode == 16917) { if (argc > 0) mma_store(vm, "\001_mma_readpkg_fn", argv[0]); return v_undef(); }
    if (mode == 16930) return v_undef(); /* console stdout error handler */
    if (mode == 16931) return v_undef();
    if (mode == 16932) return mma_hidden(vm, "\001_mctr_stdout");
    if (mode == 16933) { if (argc > 0) mma_store(vm, "\001_mctr_stdout", argv[0]); return v_undef(); }
    if (mode == 16934) return mma_hidden(vm, "\001_mctr_stderr");
    if (mode == 16935) { if (argc > 0) mma_store(vm, "\001_mctr_stderr", argv[0]); return v_undef(); }
    if (mode == 16940) { /* repl.writer(obj) */
        Value av = argc > 0 ? argv[0] : v_undef();
        return modn_inspect_value(vm, av, 2);
    }
    if (mode == 16941) return v_bool(1); /* repl.isValidSyntax placeholder validated below */
    if (mode == 16942) { /* repl.Recoverable(err) */
        Obj *inst = obj_new(OBJ_OBJECT);
        inst->proto = vm->object_proto;
        Value err = argc > 0 ? argv[0] : v_undef();
        obj_define_data(inst, "\001_recoverable_err", err, 1, 0, 1);
        if (err.t == V_OBJ && err.u.o && err.u.o->type == OBJ_ERROR) {
            char *m = mctr_ex_text(vm, err);
            obj_set(inst, "message", v_str(m ? m : ""));
            free(m);
            obj_set(inst, "name", v_str("Recoverable"));
        } else obj_set(inst, "message", v_str(""));
        return v_obj(inst);
    }
    if (mode == 16943 || mode == 16945) { /* repl builtin module list getters */
        Value cached = mma_hidden(vm, "\001_mctr_builtins");
        if (cached.t == V_OBJ && cached.u.o && cached.u.o->type == OBJ_ARRAY) return cached;
        static const char *libs[] = {"assert","assert/strict","async_hooks","buffer","child_process","cluster","console","constants","crypto","dgram","diagnostics_channel","dns","dns/promises","domain","events","fs","fs/promises","http","http2","https","inspector","inspector/promises","module","net","os","path","path/posix","path/win32","perf_hooks","process","punycode","querystring","readline","readline/promises","repl","stream","stream/consumers","stream/promises","stream/web","string_decoder","sys","timers","timers/promises","tls","trace_events","tty","url","util","util/types","v8","vm","wasi","worker_threads","zlib",NULL};
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; libs[i]; i++) array_push_raw(arr, v_str(libs[i]));
        mma_store(vm, "\001_mctr_builtins", v_obj(arr));
        return v_obj(arr);
    }
    if (mode == 16944 || mode == 16946) return v_undef();
    if (mode == 16920) { Value c = mma_hidden(vm, "\001_mma_module_ctor"); return c; }
    if (mode == 16921) return v_bool(0);
    if (mode == 16922) {
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value pv = get_property(vm, thisv, "\001_mma_parent");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_null(); }
            if (pv.t != V_UNDEF) return pv;
        }
        return v_null();
    }
    return v_undef();
}

static Obj *mma_augment_module(VM *vm, Obj *old) {
    /* Ensure wrapper/stat/readPackage helpers exist and are reachable. */
    if (mma_hidden(vm, "\001_mma_stat_fn").t != V_OBJ) mma_make_stat_fn(vm);
    if (mma_hidden(vm, "\001_mma_readpkg_fn").t != V_OBJ) mma_make_readpkg_fn(vm);
    if (mma_hidden(vm, "\001_mma_wrap_fn").t != V_OBJ) mma_make_wrap_fn(vm);
    if (mma_hidden(vm, "\001_mma_wrapper").t != V_OBJ) {
        Obj *a = obj_new(OBJ_ARRAY);
        array_push_raw(a, v_str("(function (exports, require, module, __filename, __dirname) { "));
        array_push_raw(a, v_str("\n});"));
        mma_store(vm, "\001_mma_wrapper", v_obj(a));
    }
    Value ctor = mma_make_module_ctor(vm);
    Obj *m = ctor.t == V_OBJ ? ctor.u.o : NULL;
    if (!m) return old;
    mma_fn_meta(m, "Module", 0);

    /* accessors first in exact Node module export order */
    Value gs = modn_new_fn("get", 16914);
    Value ss = modn_new_fn("set", 16915);
    Value gw = modn_new_fn("get", 16918);
    Value sw = modn_new_fn("set", 16919);
    Value gwr = modn_new_fn("get", 16923);
    Value swr = modn_new_fn("set", 16924);
    Value grp = modn_new_fn("get", 16916);
    Value srp = modn_new_fn("set", 16917);
    if (gs.t == V_OBJ && gs.u.o) mma_fn_meta(gs.u.o, "get", 0);
    if (ss.t == V_OBJ && ss.u.o) mma_fn_meta(ss.u.o, "set", 1);
    if (gw.t == V_OBJ && gw.u.o) mma_fn_meta(gw.u.o, "get", 0);
    if (sw.t == V_OBJ && sw.u.o) mma_fn_meta(sw.u.o, "set", 1);
    if (gwr.t == V_OBJ && gwr.u.o) mma_fn_meta(gwr.u.o, "get", 0);
    if (swr.t == V_OBJ && swr.u.o) mma_fn_meta(swr.u.o, "set", 1);
    if (grp.t == V_OBJ && grp.u.o) mma_fn_meta(grp.u.o, "get", 0);
    if (srp.t == V_OBJ && srp.u.o) mma_fn_meta(srp.u.o, "set", 1);
    mma_def_accessor(m, "_stat", gs, ss, 1);
    mma_copy_fn(vm, old, m, "_cache");
    mma_copy_fn(vm, old, m, "_pathCache");
    mma_copy_fn(vm, old, m, "_extensions");
    mma_copy_fn(vm, old, m, "globalPaths");
    mma_def_accessor(m, "wrap", gw, sw, 0);
    mma_def_accessor(m, "wrapper", gwr, swr, 0);
    mma_copy_fn(vm, old, m, "_debug");
    mma_copy_fn(vm, old, m, "isBuiltin");
    mma_def_accessor(m, "_readPackage", grp, srp, 1);
    mma_copy_fn(vm, old, m, "_findPath");
    mma_copy_fn(vm, old, m, "_nodeModulePaths");
    mma_copy_fn(vm, old, m, "_resolveLookupPaths");
    mma_copy_fn(vm, old, m, "_load");
    mma_copy_fn(vm, old, m, "_resolveFilename");
    mma_copy_fn(vm, old, m, "createRequire");
    mma_copy_fn(vm, old, m, "_initPaths");
    mma_copy_fn(vm, old, m, "_preloadModules");
    mma_copy_fn(vm, old, m, "syncBuiltinESMExports");
    obj_set(m, "Module", ctor);
    /* Node's require('module') export is the Module constructor itself. */
    mma_copy_fn(vm, old, m, "registerHooks");
    mma_copy_fn(vm, old, m, "builtinModules");
    mma_copy_fn(vm, old, m, "runMain");
    mma_copy_fn(vm, old, m, "register");
    mma_copy_fn(vm, old, m, "constants");
    mma_copy_fn(vm, old, m, "enableCompileCache");
    mma_copy_fn(vm, old, m, "findPackageJSON");
    mma_copy_fn(vm, old, m, "flushCompileCache");
    mma_copy_fn(vm, old, m, "stripTypeScriptTypes");
    mma_copy_fn(vm, old, m, "getCompileCacheDir");
    mma_copy_fn(vm, old, m, "findSourceMap");
    mma_copy_fn(vm, old, m, "SourceMap");
    mma_copy_fn(vm, old, m, "getSourceMapsSupport");
    mma_copy_fn(vm, old, m, "setSourceMapsSupport");
    return m;
}
