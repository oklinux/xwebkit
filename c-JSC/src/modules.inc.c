/* ============================ ES Modules ============================
 * ES module graph, static import/export declarations, live export getters,
 * import.meta and dynamic import(). Pure C99, no external dependencies. */

static void mod_name_add(char ***arr, int *n, int *cap, const char *name) {
    if (!name) return;
    for (int i = 0; i < *n; i++) if (!strcmp((*arr)[i], name)) return;
    if (*n >= *cap) { *cap = *cap ? *cap * 2 : 8; *arr = (char **)xrealloc(*arr, sizeof(char *) * (size_t)*cap); }
    (*arr)[(*n)++] = xstrdup(name);
}

static void mod_collect_pattern_names(Node *pat, char ***arr, int *n, int *cap) {
    if (!pat) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) { mod_name_add(arr, n, cap, pat->str); return; }
    if (pat->kind == N_DECL) {
        if (pat->str) mod_name_add(arr, n, cap, pat->str);
        if (pat->b) mod_collect_pattern_names(pat->b, arr, n, cap);
        return;
    }
    if (pat->kind == N_PAT_ARR || pat->kind == N_ARRAY) {
        for (int i = 0; i < pat->list.len; i++) mod_collect_pattern_names(pat->list.items[i], arr, n, cap);
        return;
    }
    if (pat->kind == N_PAT_OBJ || pat->kind == N_OBJECT) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr && pr->kind == N_PROP) mod_collect_pattern_names(pr->a, arr, n, cap);
            else mod_collect_pattern_names(pr, arr, n, cap);
        }
        return;
    }
    if (pat->kind == N_ASSIGN || pat->kind == N_SPREAD) mod_collect_pattern_names(pat->a, arr, n, cap);
}

static void mod_collect_decl_names(Node *decl, char ***arr, int *n, int *cap) {
    if (!decl) return;
    if (decl->kind == N_VAR) {
        for (int i = 0; i < decl->list.len; i++) {
            Node *d = decl->list.items[i];
            if (!d) continue;
            if (d->str) mod_name_add(arr, n, cap, d->str);
            else if (d->b) mod_collect_pattern_names(d->b, arr, n, cap);
        }
        return;
    }
    if (decl->kind == N_FUNC || decl->kind == N_CLASS) { mod_name_add(arr, n, cap, decl->str); return; }
}

static void mod_define_getter(Obj *ns, const char *export_name, const char *binding_name, Env *env, Value target_ns) {
    if (!ns || !export_name || !binding_name) return;
    if (obj_find_prop(ns, export_name)) return;
    Value gv = make_native_value(B_MODULE_GET, binding_name);
    Obj *g = gv.u.o;
    if (target_ns.t == V_OBJ && target_ns.u.o) g->helper_items = target_ns;
    else g->closure = env;
    obj_define_accessor(ns, export_name, gv, v_undef());
    Prop *p = obj_find_prop(ns, export_name);
    if (p) { p->enumerable = 1; p->configurable = 0; p->writable = 0; }
}

static int mod_state_get(VM *vm, Obj *rec) {
    Value sv = get_property(vm, v_obj(rec), "__state");
    return sv.t == V_NUM ? (int)sv.u.n : 0;
}
static void mod_state_set(Obj *rec, int st, const char *err) {
    obj_set(rec, "__state", v_num((double)st));
    if (err) obj_set(rec, "__err", v_str(err));
}

static char *mod_path_dirname(const char *path) {
    const char *slash = path ? strrchr(path, '/') : NULL;
    if (!slash) return xstrdup(".");
    if (slash == path) return xstrdup("/");
    size_t n = (size_t)(slash - path);
    char *d = xmalloc(n + 1);
    memcpy(d, path, n); d[n] = 0;
    return d;
}

static char *mod_resolve_path(const char *spec, const char *base_path, char out[PATH_MAX]) {
    if (!spec) return NULL;
    char candidate[PATH_MAX];
    const char *s = spec;
    if (!strncmp(s, "file://", 7)) s += 7;
    if (s[0] == '/') snprintf(candidate, sizeof(candidate), "%s", s);
    else if (base_path && (s[0] == '.' || !strchr(s, ':'))) {
        char *dir = mod_path_dirname(base_path);
        snprintf(candidate, sizeof(candidate), "%s/%s", dir, s);
        free(dir);
    } else snprintf(candidate, sizeof(candidate), "%s", s);
    if (!realpath(candidate, out)) return NULL;
    return out;
}

static Value mod_ns_from_record(VM *vm, Obj *rec) {
    (void)vm;
    return rec ? rec->helper_items : v_undef();
}

/* Forward declarations for recursive evaluation and attribute-aware loading. */
static Value module_load_spec(VM *vm, const char *spec, const char *base_path);
static Value module_load_spec_ex(VM *vm, const char *spec, const char *base_path, const char *attr_type);
static const char *mod_decl_attr_type(Node *decl) {
    if (!decl || !decl->b) return NULL;
    if (decl->b->kind == N_STR && decl->b->str && decl->b->str[0]) return decl->b->str;
    return NULL;
}
static char *mod_normalize_abs(const char *path) {
    size_t n = strlen(path ? path : "");
    char *out = (char *)xmalloc(n + 2);
    size_t oi = 0;
    const char *p = path ? path : "/";
    if (*p != '/') out[oi++] = '/';
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *seg = p;
        while (*p && *p != '/') p++;
        size_t sl = (size_t)(p - seg);
        if (sl == 1 && seg[0] == '.') continue;
        if (sl == 2 && seg[0] == '.' && seg[1] == '.') {
            while (oi > 1 && out[oi - 1] != '/') oi--;
            if (oi > 1) oi--;
            continue;
        }
        out[oi++] = '/';
        memcpy(out + oi, seg, sl); oi += sl;
    }
    if (oi == 0) out[oi++] = '/';
    out[oi] = 0;
    return out;
}
static Value module_meta_resolve(VM *vm, Obj *rec, Value spec) {
    char *sp = value_to_cstring(vm, spec);
    if (!sp) sp = xstrdup("");
    Value out = v_undef();
    if (!strncmp(sp, "file://", 7)) {
        char *np = mod_normalize_abs(sp + 7);
        size_t bl = strlen(np) + 8;
        char *u = (char *)xmalloc(bl);
        snprintf(u, bl, "file://%s", np);
        out = v_str(u);
        free(u); free(np);
    } else if (!strchr(sp, ':') || sp[0] == '.' || sp[0] == '/') {
        char *base = NULL;
        if (rec) {
            Value pv = get_property(vm, v_obj(rec), "__path");
            if (pv.t == V_STR && pv.u.s) base = xstrdup(pv.u.s);
        }
        if (!base && vm->entry_dir) base = xstrdup(vm->entry_dir);
        char *joined = NULL;
        if (sp[0] == '/') joined = xstrdup(sp);
        else {
            char *dir = mod_path_dirname(base ? base : ".");
            size_t jl = strlen(dir) + strlen(sp) + 2;
            joined = (char *)xmalloc(jl);
            snprintf(joined, jl, "%s/%s", dir, sp);
            free(dir);
        }
        char *np = mod_normalize_abs(joined);
        size_t bl = strlen(np) + 8;
        char *u = (char *)xmalloc(bl);
        snprintf(u, bl, "file://%s", np);
        out = v_str(u);
        free(u); free(np); free(joined); free(base);
    } else {
        out = v_str(sp);
    }
    free(sp);
    return out;
}

static int mod_has_export(VM *vm, Value ns, const char *name) {
    if (ns.t != V_OBJ || !ns.u.o || !name) return 0;
    return desc_has_property(vm, ns, name) != 0;
}

static void mod_bind_import(VM *vm, Env *env, Value ns, Node *e, const char *spec) {
    if (!e) return;
    const char *local = e->label;
    if (!local) return;
    if (e->flags & 2) {
        env_define_const(env, local, ns);
        return;
    }
    const char *imp = (e->flags & 1) ? "default" : (e->str ? e->str : local);
    if (!mod_has_export(vm, ns, imp)) {
        int conflicting = 0;
        if (ns.t == V_OBJ && ns.u.o) {
            Prop *ap = obj_find_prop(ns.u.o, "__module_ambig");
            if (ap && ap->val.t == V_OBJ && ap->val.u.o && obj_find_prop(ap->val.u.o, imp)) conflicting = 1;
        }
        char msg[512];
        if (conflicting)
            snprintf(msg, sizeof(msg), "The requested module '%s' contains conflicting star exports for name '%s'", spec ? spec : "", imp);
        else
            snprintf(msg, sizeof(msg), "The requested module '%s' does not provide an export named '%s'", spec ? spec : "", imp);
        vm_throw_named(vm, "SyntaxError", msg);
        return;
    }
    env_define_live(env, local, ns, imp);
}

static void mod_collect_explicit_set(Obj *explicit, Node *prog) {
    if (!explicit || !prog) return;
    for (int i = 0; i < prog->list.len; i++) {
        Node *st = prog->list.items[i];
        if (!st || st->kind != N_EXPORT_DECL) continue;
        if (st->flags & 2) { obj_set(explicit, "default", v_bool(1)); continue; }
        if (st->flags & 1) {
            if ((st->flags & 4) && (st->flags & 8)) {
                if (st->label) obj_set(explicit, st->label, v_bool(1));
            } else if (!(st->flags & 4)) {
                for (int j = 0; j < st->list.len; j++) {
                    Node *e = st->list.items[j];
                    if (!e) continue;
                    const char *exp = e->label ? e->label : e->str;
                    if (exp) obj_set(explicit, exp, v_bool(1));
                }
            }
            continue;
        }
        if (st->a) {
            char **dn = NULL; int nn = 0, cap = 0;
            mod_collect_decl_names(st->a, &dn, &nn, &cap);
            for (int j = 0; j < nn; j++) obj_set(explicit, dn[j], v_bool(1));
            for (int j = 0; j < nn; j++) free(dn[j]);
            free(dn);
        } else {
            for (int j = 0; j < st->list.len; j++) {
                Node *e = st->list.items[j];
                if (!e) continue;
                const char *exp = e->label ? e->label : e->str;
                if (exp) obj_set(explicit, exp, v_bool(1));
            }
        }
    }
}
static void mod_export_star(VM *vm, Obj *rec, Obj *ns, Value target) {
    (void)vm;
    if (target.t != V_OBJ || !target.u.o || !rec) return;
    Value sv = get_property(vm, v_obj(rec), "__star");
    Obj *stars = (sv.t == V_OBJ && sv.u.o) ? sv.u.o : NULL;
    if (!stars) {
        stars = obj_new(OBJ_OBJECT);
        stars->proto = NULL;
        stars->proto_is_null_explicit = 1;
        obj_set(rec, "__star", v_obj(stars));
    }
    Value ev = get_property(vm, v_obj(rec), "__explicit");
    Obj *explicit = (ev.t == V_OBJ && ev.u.o) ? ev.u.o : NULL;
    for (Prop *p = target.u.o->props; p; p = p->next) {
        const char *k = p->key;
        if (!k || !strcmp(k, "default") || !strncmp(k, "Symbol.", 7)) continue;
        if (explicit && obj_find_prop(explicit, k)) continue;
        Prop *sp = obj_find_prop(stars, k);
        if (!sp) { obj_set(stars, k, target); continue; }
        if (sp->val.t == V_OBJ && sp->val.u.o == target.u.o) continue;
        sp->val = v_null(); /* conflicting star export => ambiguous */
        sp->accessor = 0; sp->writable = 1;
        if (ns) {
            Prop *ap = obj_find_prop(ns, "__module_ambig");
            Obj *amb = (ap && ap->val.t == V_OBJ && ap->val.u.o) ? ap->val.u.o : NULL;
            if (!amb) {
                amb = obj_new(OBJ_OBJECT);
                amb->proto = NULL; amb->proto_is_null_explicit = 1;
                obj_define_data(ns, "__module_ambig", v_obj(amb), 0, 0, 0);
            }
            obj_set(amb, k, v_bool(1));
        }
    }
}
static void mod_materialize_stars(Obj *ns, Obj *rec) {
    if (!ns || !rec) return;
    Value sv = get_property(g_vm, v_obj(rec), "__star");
    if (sv.t != V_OBJ || !sv.u.o) return;
    Obj *stars = sv.u.o;
    for (Prop *p = stars->props; p; p = p->next) {
        const char *k = p->key;
        if (!k) continue;
        if (p->val.t != V_OBJ || !p->val.u.o) continue; /* ambiguous */
        if (obj_find_prop(ns, k)) continue;
        mod_define_getter(ns, k, k, NULL, p->val);
    }
}

static void mod_install_local_export(Obj *ns, Env *env, const char *exported, const char *local) {
    mod_define_getter(ns, exported ? exported : local, local, env, v_undef());
}

static Value module_load_spec(VM *vm, const char *spec, const char *base_path) {
    return module_load_spec_ex(vm, spec, base_path, NULL);
}
static int mod_export_name_seen(char ***arr, int *n, int *cap, const char *name) {
    if (!name) return 0;
    for (int i = 0; i < *n; i++) if (!strcmp((*arr)[i], name)) return 1;
    if (*n >= *cap) { *cap = *cap ? *cap * 2 : 8; *arr = (char **)xrealloc(*arr, sizeof(char *) * (size_t)*cap); }
    (*arr)[(*n)++] = xstrdup(name);
    return 0;
}
static int mod_validate_exports(VM *vm, Node *prog, char *errbuf, size_t errn) {
    char **names = NULL; int nn = 0, cap = 0, dup = 0;
    for (int i = 0; i < prog->list.len && !dup; i++) {
        Node *st = prog->list.items[i];
        if (!st || st->kind != N_EXPORT_DECL) continue;
        if (st->flags & 2) {
            if (mod_export_name_seen(&names, &nn, &cap, "default")) dup = 1;
        } else if (st->flags & 1) {
            if ((st->flags & 4) && (st->flags & 8)) {
                if (st->label && mod_export_name_seen(&names, &nn, &cap, st->label)) dup = 1;
            } else if (!(st->flags & 4)) {
                for (int j = 0; j < st->list.len && !dup; j++) {
                    Node *e = st->list.items[j];
                    if (!e) continue;
                    const char *exp = e->label ? e->label : e->str;
                    if (exp && mod_export_name_seen(&names, &nn, &cap, exp)) dup = 1;
                }
            }
        } else if (st->a) {
            char **dn = NULL; int dnn = 0, dcap = 0;
            mod_collect_decl_names(st->a, &dn, &dnn, &dcap);
            for (int j = 0; j < dnn && !dup; j++) {
                if (mod_export_name_seen(&names, &nn, &cap, dn[j])) dup = 1;
            }
            for (int j = 0; j < dnn; j++) free(dn[j]);
            free(dn);
        } else {
            for (int j = 0; j < st->list.len && !dup; j++) {
                Node *e = st->list.items[j];
                if (!e) continue;
                const char *exp = e->label ? e->label : e->str;
                if (exp && mod_export_name_seen(&names, &nn, &cap, exp)) dup = 1;
            }
        }
    }
    if (dup) snprintf(errbuf, errn, "Duplicate export of '%s'", names[nn - 1]);
    for (int i = 0; i < nn; i++) free(names[i]);
    free(names);
    (void)vm;
    return dup ? 0 : 1;
}
static int mod_check_bindings(VM *vm, Node *prog, char *errbuf, size_t errn) {
    char **decls = NULL; int dn = 0, dcap = 0;
    for (int i = 0; i < prog->list.len; i++) {
        Node *st = prog->list.items[i];
        if (!st) continue;
        if (st->kind == N_VAR || st->kind == N_FUNC || st->kind == N_CLASS) {
            mod_collect_decl_names(st, &decls, &dn, &dcap);
        } else if (st->kind == N_EXPORT_DECL && st->a) {
            if (st->flags & 2) {
                if ((st->a->kind == N_FUNC || st->a->kind == N_CLASS) && st->a->str)
                    mod_name_add(&decls, &dn, &dcap, st->a->str);
            } else {
                mod_collect_decl_names(st->a, &decls, &dn, &dcap);
            }
        }
    }
    char **imports = NULL; int in = 0, icap = 0;
    int bad = 0;
    for (int i = 0; i < prog->list.len && !bad; i++) {
        Node *st = prog->list.items[i];
        if (!st || st->kind != N_IMPORT_DECL) continue;
        for (int j = 0; j < st->list.len; j++) {
            Node *e = st->list.items[j];
            if (!e || !e->label) continue;
            for (int k = 0; k < dn; k++) if (!strcmp(decls[k], e->label)) {
                snprintf(errbuf, errn, "Identifier '%s' has already been declared", e->label);
                bad = 1; break;
            }
            if (bad) break;
            if (mod_export_name_seen(&imports, &in, &icap, e->label)) {
                snprintf(errbuf, errn, "Identifier '%s' has already been declared", e->label);
                bad = 1; break;
            }
        }
    }
    for (int j = 0; j < in && !bad; j++) mod_name_add(&decls, &dn, &dcap, imports[j]);
    for (int i = 0; i < prog->list.len && !bad; i++) {
        Node *st = prog->list.items[i];
        if (!st || st->kind != N_EXPORT_DECL) continue;
        if ((st->flags & 2) || (st->flags & 1) || st->a) continue;
        for (int j = 0; j < st->list.len; j++) {
            Node *e = st->list.items[j];
            if (!e || !e->str) continue;
            int found = 0;
            for (int k = 0; k < dn; k++) if (!strcmp(decls[k], e->str)) { found = 1; break; }
            if (!found) {
                snprintf(errbuf, errn, "Export '%s' is not defined in module", e->str);
                bad = 1; break;
            }
        }
    }
    for (int i = 0; i < dn; i++) free(decls[i]);
    free(decls);
    for (int i = 0; i < in; i++) free(imports[i]);
    free(imports);
    (void)vm;
    return bad ? 0 : 1;
}
static void mod_throw_attr_unsupported(VM *vm, const char *type, const char *resolved) {
    char msg[700];
    snprintf(msg, sizeof(msg), "Import attribute \"type\" with value \"%s\" is not supported in file://%s",
             type ? type : "", resolved ? resolved : "");
    vm_throw_type(vm, msg);
}
static Value module_load_json(VM *vm, Obj *rec, const char *resolved, const char *src) {
    int ok = 0;
    Value jv = json_parse_cstr(vm, src, &ok);
    if (vm_stopped(vm)) { mod_state_set(rec, -2, "json module parse failed"); return v_undef(); }
    if (!ok) {
        mod_state_set(rec, -1, "invalid JSON");
        char msg[600];
        snprintf(msg, sizeof(msg), "invalid JSON in %s", resolved);
        vm_throw_named(vm, "SyntaxError", msg);
        return v_undef();
    }
    Obj *ns = obj_new(OBJ_OBJECT);
    ns->proto = NULL;
    ns->proto_is_null_explicit = 1;
    ns->is_module_namespace = 1;
    obj_define_data(ns, "Symbol.\037toStringTag", v_str("Module"), 0, 0, 0);
    Env *env = env_new(vm->global);
    env->is_function = 1;
    env->strict = 1;
    env_define_const(env, "this", v_undef());
    env_define_const(env, "@module", v_obj(rec));
    env_define_const(env, "*default*", jv);
    rec->closure = env;
    rec->helper_items = v_obj(ns);
    mod_define_getter(ns, "default", "*default*", env, v_undef());
    ns->non_extensible = 1;
    mod_state_set(rec, 2, NULL);
    return v_obj(ns);
}
static Value module_load_spec_ex(VM *vm, const char *spec, const char *base_path, const char *attr_type) {
    char resolved[PATH_MAX];
    char *fallback_base = NULL;
    if (!base_path && vm && vm->entry_dir) {
        size_t bl = strlen(vm->entry_dir) + 3;
        fallback_base = xmalloc(bl);
        snprintf(fallback_base, bl, "%s/_", vm->entry_dir);
        base_path = fallback_base;
    }
    int resolved_ok = mod_resolve_path(spec, base_path, resolved) != NULL;
    free(fallback_base);
    if (!resolved_ok) {
        char msg[512];
        snprintf(msg, sizeof(msg), "Cannot find module '%s'", spec ? spec : "");
        vm_throw_named(vm, "Error", msg);
        return v_undef();
    }
    size_t rl = strlen(resolved);
    int is_json_path = rl >= 5 && !strcmp(resolved + rl - 5, ".json");
    if (attr_type && strcmp(attr_type, "json") != 0) {
        mod_throw_attr_unsupported(vm, attr_type, resolved);
        return v_undef();
    }
    int json_mode = attr_type && !strcmp(attr_type, "json");
    if (is_json_path && !json_mode) {
        char msg[700];
        snprintf(msg, sizeof(msg), "Module \"file://%s\" needs an import attribute of type \"json\"", resolved);
        vm_throw_type(vm, msg);
        return v_undef();
    }
    char cache_key[PATH_MAX + 16];
    if (json_mode) snprintf(cache_key, sizeof(cache_key), "%s\001json", resolved);
    else snprintf(cache_key, sizeof(cache_key), "%s", resolved);
    if (!vm->module_cache) {
        vm->module_cache = obj_new(OBJ_OBJECT);
        vm->module_cache->proto = NULL;
        vm->module_cache->proto_is_null_explicit = 1;
    }
    Value cached = get_property(vm, v_obj(vm->module_cache), cache_key);
    if (cached.t == V_OBJ && cached.u.o) {
        Obj *rec = cached.u.o;
        int st = mod_state_get(vm, rec);
        if (st == 2 || st == 1) return mod_ns_from_record(vm, rec);
        if (st < 0) {
            Value ev = get_property(vm, v_obj(rec), "__err");
            char *es = value_to_cstring(vm, ev);
            vm_throw_named(vm, "SyntaxError", (es && *es) ? es : "module parse error");
            free(es);
            return v_undef();
        }
    }
    char *src = read_file(resolved);
    if (!src) {
        char msg[512];
        snprintf(msg, sizeof(msg), "Cannot read module '%s'", resolved);
        vm_throw_named(vm, "Error", msg);
        return v_undef();
    }
    Obj *rec = obj_new(OBJ_OBJECT);
    obj_set(rec, "__path", v_str(resolved));
    if (json_mode) obj_set(rec, "__type", v_str("json"));
    mod_state_set(rec, 1, NULL);
    if (json_mode) {
        obj_set(vm->module_cache, cache_key, v_obj(rec));
        Value jns = module_load_json(vm, rec, resolved, src);
        free(src);
        return jns;
    }
    Obj *ns = obj_new(OBJ_OBJECT);
    ns->proto = NULL;
    ns->proto_is_null_explicit = 1;
    ns->is_module_namespace = 1;
    obj_define_data(ns, "Symbol.\037toStringTag", v_str("Module"), 0, 0, 0);
    rec->helper_items = v_obj(ns);
    obj_set(vm->module_cache, cache_key, v_obj(rec));

    Parser p;
    memset(&p, 0, sizeof(p));
    p.src = src;
    p.is_module = 1;
    Node *prog = parse_program(&p);
    if (p.failed) {
        char emsg[512];
        snprintf(emsg, sizeof(emsg), "%s", p.err[0] ? p.err : "module parse error");
        mod_state_set(rec, -1, emsg);
        char msg[700];
        snprintf(msg, sizeof(msg), "%s in %s", emsg, resolved);
        vm_throw_named(vm, "SyntaxError", msg);
        return v_undef();
    }
    char duperr[256];
    if (!mod_validate_exports(vm, prog, duperr, sizeof(duperr)) ||
        !mod_check_bindings(vm, prog, duperr, sizeof(duperr))) {
        mod_state_set(rec, -1, duperr);
        char msg[700];
        snprintf(msg, sizeof(msg), "%s in %s", duperr, resolved);
        vm_throw_named(vm, "SyntaxError", msg);
        return v_undef();
    }
    {
        Obj *explicit = obj_new(OBJ_OBJECT);
        explicit->proto = NULL;
        explicit->proto_is_null_explicit = 1;
        mod_collect_explicit_set(explicit, prog);
        obj_set(rec, "__explicit", v_obj(explicit));
    }
    Env *env = env_new(vm->global);
    env->is_function = 1;
    env->strict = 1;
    env_define_const(env, "this", v_undef());
    env_define_const(env, "@module", v_obj(rec));
    rec->closure = env;

    /* Pass 1: install local export getters before dependencies (cycles). */
    for (int i = 0; i < prog->list.len; i++) {
        Node *st = prog->list.items[i];
        if (!st || st->kind != N_EXPORT_DECL) continue;
        if (st->flags & 2) {
            mod_install_local_export(ns, env, "default", "*default*");
        } else if (st->a) {
            char **names = NULL; int nn = 0, cap = 0;
            mod_collect_decl_names(st->a, &names, &nn, &cap);
            for (int j = 0; j < nn; j++) mod_install_local_export(ns, env, names[j], names[j]);
            for (int j = 0; j < nn; j++) free(names[j]);
            free(names);
        } else if (!(st->flags & 1)) {
            for (int j = 0; j < st->list.len; j++) {
                Node *e = st->list.items[j];
                if (e && e->str) mod_install_local_export(ns, env, e->label ? e->label : e->str, e->str);
            }
        }
    }

    /* Build executable program with import/re-export wrappers removed. */
    Node *prog2 = node_new(N_PROGRAM);
    prog2->flags = prog->flags;
    NodeList exec_list; memset(&exec_list, 0, sizeof(exec_list));
    for (int i = 0; i < prog->list.len; i++) {
        Node *st = prog->list.items[i];
        if (!st) continue;
        if (st->kind == N_IMPORT_DECL) { list_push(&exec_list, node_new(N_EMPTY)); continue; }
        if (st->kind == N_EXPORT_DECL) {
            if (st->flags & 2) {
                Node *da = st->a;
                if (da && da->kind == N_FUNC && da->str) {
                    list_push(&exec_list, da);
                    Node *var = node_new(N_VAR);
                    var->flags = 2; /* const */
                    Node *d = node_new(N_DECL);
                    d->str = xstrdup("*default*");
                    Node *id = node_new(N_IDENT);
                    id->str = xstrdup(da->str);
                    d->a = id;
                    list_push(&var->list, d);
                    list_push(&exec_list, var);
                } else if (da && da->kind == N_CLASS && da->str) {
                    Node *var = node_new(N_VAR);
                    var->flags = 2;
                    Node *d = node_new(N_DECL);
                    d->str = xstrdup("*default*");
                    d->a = da;
                    list_push(&var->list, d);
                    list_push(&exec_list, var);
                    Node *alias = node_new(N_VAR);
                    alias->flags = 2;
                    Node *ad = node_new(N_DECL);
                    ad->str = xstrdup(da->str);
                    Node *aid = node_new(N_IDENT);
                    aid->str = xstrdup("*default*");
                    ad->a = aid;
                    list_push(&alias->list, ad);
                    list_push(&exec_list, alias);
                } else {
                    Node *var = node_new(N_VAR);
                    var->flags = 2; /* const */
                    Node *d = node_new(N_DECL);
                    d->str = xstrdup("*default*");
                    d->a = da;
                    list_push(&var->list, d);
                    list_push(&exec_list, var);
                }
            } else if (st->a) {
                list_push(&exec_list, st->a);
            } else {
                list_push(&exec_list, node_new(N_EMPTY));
            }
            continue;
        }
        list_push(&exec_list, st);
    }
    prog2->list = exec_list;

    /* Hoist module bindings before dependency evaluation so cycles observe functions. */
    predeclare_list_lexical(env, &prog2->list);
    hoist_decls(vm, env, &prog2->list);
    if (vm_stopped(vm)) { mod_state_set(rec, -1, "module instantiation failed"); return v_undef(); }

    /* Pass 2: load and bind static dependencies and re-exports. */
    for (int i = 0; i < prog->list.len && !vm_stopped(vm); i++) {
        Node *st = prog->list.items[i];
        if (!st) continue;
        if (st->kind == N_IMPORT_DECL) {
            Value tns = module_load_spec_ex(vm, st->str, resolved, mod_decl_attr_type(st));
            if (vm_stopped(vm)) break;
            for (int j = 0; j < st->list.len && !vm_stopped(vm); j++)
                mod_bind_import(vm, env, tns, st->list.items[j], st->str);
            continue;
        }
        if (st->kind == N_EXPORT_DECL && (st->flags & 1) && st->str) {
            Value tns = module_load_spec_ex(vm, st->str, resolved, mod_decl_attr_type(st));
            if (vm_stopped(vm)) break;
            if (st->flags & 4) {
                if (st->flags & 8) {
                    if (st->label) {
                        obj_define_data(ns, st->label, tns, 0, 1, 0);
                    }
                } else mod_export_star(vm, rec, ns, tns);
            } else {
                for (int j = 0; j < st->list.len; j++) {
                    Node *e = st->list.items[j];
                    if (!e || !e->str) continue;
                    const char *expname = e->label ? e->label : e->str;
                    if (!mod_has_export(vm, tns, e->str)) {
                        char msg[512];
                        snprintf(msg, sizeof(msg), "The requested module '%s' does not provide an export named '%s'", st->str, e->str);
                        vm_throw_named(vm, "SyntaxError", msg);
                        break;
                    }
                    mod_define_getter(ns, expname, e->str, NULL, tns);
                }
            }
        }
    }
    if (vm_stopped(vm)) {
        if (!mod_state_get(vm, rec) || mod_state_get(vm, rec) == 1) mod_state_set(rec, -2, "module dependency failed");
        return v_undef();
    }
    mod_materialize_stars(ns, rec);
    ns->non_extensible = 1;

    Value last = eval_stmt(vm, env, prog2);
    (void)last;
    if (vm_stopped(vm)) {
        if (mod_state_get(vm, rec) == 1) mod_state_set(rec, -2, "module evaluation failed");
        return v_undef();
    }
    mod_state_set(rec, 2, NULL);
    return v_obj(ns);
}

static Obj *module_record_from_env(VM *vm, Env *env) {
    if (!vm || !env) return NULL;
    Value rv = env_get_checked(env, "@module", 1);
    if (vm_stopped(vm)) return NULL;
    if (rv.t != V_OBJ || !rv.u.o) return NULL;
    return rv.u.o;
}

static Value module_import_meta(VM *vm, Env *env) {
    Obj *rec = module_record_from_env(vm, env);
    if (!rec) return v_undef();
    Value mv = get_property(vm, v_obj(rec), "__meta");
    if (mv.t == V_OBJ && mv.u.o) return mv;
    Obj *meta = obj_new(OBJ_OBJECT);
    meta->proto = NULL;
    meta->proto_is_null_explicit = 1;
    Value pv = get_property(vm, v_obj(rec), "__path");
    char *path = value_to_cstring(vm, pv);
    size_t n = strlen(path ? path : "") + 16;
    char *url = xmalloc(n);
    snprintf(url, n, "file://%s", path ? path : "");
    obj_set(meta, "url", v_str(url));
    char *dirp = mod_path_dirname(path ? path : "");
    obj_set(meta, "dirname", v_str(dirp));
    free(dirp);
    obj_set(meta, "filename", v_str(path ? path : ""));
    free(url); free(path);
    Value rv = make_native_value(B_MODULE_RESOLVE, "resolve");
    if (rv.t == V_OBJ && rv.u.o) rv.u.o->helper_items = v_obj(rec);
    obj_set(meta, "resolve", rv);
    obj_set(rec, "__meta", v_obj(meta));
    return v_obj(meta);
}

static Value module_dynamic_import_from_ex(VM *vm, Env *env, Value spec, Value options) {
    char *sp = value_to_cstring(vm, spec);
    if (vm_stopped(vm)) { free(sp); return v_undef(); }
    char *atype = NULL;
    if (options.t == V_OBJ && options.u.o) {
        Value wv = get_property(vm, options, "with");
        if (vm_stopped(vm)) { free(sp); return v_undef(); }
        if (wv.t == V_OBJ && wv.u.o) {
            Value tv = get_property(vm, wv, "type");
            if (vm_stopped(vm)) { free(sp); return v_undef(); }
            if (tv.t == V_STR && tv.u.s) atype = xstrdup(tv.u.s);
        }
    }
    char *base = NULL;
    Obj *rec = module_record_from_env(vm, env);
    if (vm_stopped(vm)) rec = NULL;
    if (rec) {
        Value pv = get_property(vm, v_obj(rec), "__path");
        if (!vm_stopped(vm) && pv.t == V_STR && pv.u.s) base = xstrdup(pv.u.s);
    }
    Value ns = module_load_spec_ex(vm, sp ? sp : "", base, atype);
    free(atype); free(base); free(sp);
    if (vm->throwing) {
        Value err = vm->thrown;
        vm->thrown = v_undef();
        vm->throwing = 0;
        Obj *p = promise_new(vm);
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    if (vm->failed) return v_undef();
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 1, ns);
    return v_obj(p);
}
