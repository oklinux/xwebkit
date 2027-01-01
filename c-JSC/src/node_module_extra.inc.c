/* c-JSC node:module extra APIs: cache/paths resolution helpers, compile cache,
 * package.json lookup, source map support/SourceMap class, hooks registration
 * and TypeScript type stripping. Native modes 15700-15799. */

static int mme_sm_enabled = 0, mme_sm_node_modules = 0, mme_sm_generated = 0;
static int mme_compile_status = 0;
static char mme_compile_dir[PATH_MAX];
static Obj *mme_hooks = NULL;
static Obj *mme_classes[3]; /* SourceMap ctor, prototype */

static void mme_gc_mark(void) {
    if (mme_hooks) gc_mark_obj(mme_hooks);
    for (int i = 0; i < 3; i++) if (mme_classes[i]) gc_mark_obj(mme_classes[i]);
}

static void mme_mkdir_p(const char *dir) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", dir ? dir : "");
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0777); *p = '/'; }
    }
    mkdir(tmp, 0777);
}

static Value mme_make_error(VM *vm, const char *name, const char *code, const char *msg) {
    Value e = modx_make_error(vm, name, msg, code);
    vm->throwing = 1; vm->thrown = e;
    return v_undef();
}

static char *mme_str_arg(VM *vm, Value v) {
    if (v.t == V_STR) return xstrdup(v.u.s ? v.u.s : "");
    if (v.t == V_NUM || v.t == V_BOOL) {
        Value s = value_to_string(vm, v);
        char *r = value_to_cstring(vm, s);
        return r ? r : xstrdup("");
    }
    if (v.t == V_OBJ && v.u.o) {
        Value uv = get_property(vm, v, "href");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (uv.t == V_STR && uv.u.s) return xstrdup(uv.u.s);
        Value fv = get_property(vm, v, "filename");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (fv.t == V_STR && fv.u.s) return xstrdup(fv.u.s);
    }
    return xstrdup("");
}

static char *mme_file_url_to_path(const char *s) {
    if (s && !strncmp(s, "file://", 7)) {
        const char *p = s + 7;
        if (!strncmp(p, "localhost/", 10)) p += 9;
        return xstrdup(p);
    }
    return xstrdup(s ? s : "");
}

static int mme_is_file(const char *p) {
    struct stat st; return p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}
static int mme_is_dir(const char *p) {
    struct stat st; return p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static Value mme_node_module_paths(VM *vm, const char *from) {
    char *abs = mme_file_url_to_path(from);
    char norm[PATH_MAX];
    if (abs[0] != '/') {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) && snprintf(norm, sizeof(norm), "%s/%s", cwd, abs) < (int)sizeof(norm)) {}
        else snprintf(norm, sizeof(norm), "%s", abs);
    } else snprintf(norm, sizeof(norm), "%s", abs);
    free(abs);
    size_t nl = strlen(norm);
    while (nl > 1 && norm[nl-1] == '/') norm[--nl] = 0;
    Obj *arr = obj_new(OBJ_ARRAY);
    char cur[PATH_MAX];
    snprintf(cur, sizeof(cur), "%s", norm);
    for (;;) {
        char item[PATH_MAX * 2];
        if (!strcmp(cur, "/")) snprintf(item, sizeof(item), "/node_modules");
        else snprintf(item, sizeof(item), "%s/node_modules", cur);
        array_push_raw(arr, v_str(item));
        if (!strcmp(cur, "/")) break;
        char *slash = strrchr(cur, '/');
        if (!slash) break;
        if (slash == cur) cur[1] = 0;
        else *slash = 0;
    }
    return v_obj(arr);
}

static int mme_path_in_array(Obj *arr, const char *p) {
    for (int i = 0; i < arr->len; i++) if (arr->items[i].t == V_STR && arr->items[i].u.s && !strcmp(arr->items[i].u.s, p)) return 1;
    return 0;
}
static void mme_gp_add(Obj *arr, const char *p) {
    if (p && *p && !mme_path_in_array(arr, p)) array_push_raw(arr, v_str(p));
}
static Value mme_global_paths(VM *vm) {
    Obj *arr = obj_new(OBJ_ARRAY);
    const char *home = getenv("HOME"); if (!home) home = "/root";
    const char *np = getenv("NODE_PATH");
    if (np && *np) {
        char tmp[PATH_MAX]; snprintf(tmp, sizeof(tmp), "%s", np);
        char *save = NULL; for (char *t = strtok_r(tmp, ":", &save); t; t = strtok_r(NULL, ":", &save)) mme_gp_add(arr, t);
    }
    char b[PATH_MAX];
    snprintf(b, sizeof(b), "%s/.node_modules", home); mme_gp_add(arr, b);
    snprintf(b, sizeof(b), "%s/.node_libraries", home); mme_gp_add(arr, b);
    char exe[PATH_MAX]; ssize_t el = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (el > 0) {
        exe[el] = 0; char *sl = strrchr(exe, '/'); if (sl) { *sl = 0; sl = strrchr(exe, '/'); if (sl) *sl = 0; }
        if (exe[0]) { char exeb[PATH_MAX * 2]; snprintf(exeb, sizeof(exeb), "%s/lib/node", exe); mme_gp_add(arr, exeb); }
    }
    (void)vm;
    return v_obj(arr);
}

static Value mme_resolve_filename(VM *vm, int argc, Value *argv) {
    if (argc < 1) return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"request\" argument must be of type string. Received undefined");
    char *spec = mme_str_arg(vm, argv[0]);
    if (mod_is_node_builtin(spec)) { Value r = v_str(spec); free(spec); return r; }
    char *from = xstrdup(".");
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value pv = get_property(vm, argv[1], "filename");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (pv.t == V_STR && pv.u.s) { free(from); from = xstrdup(pv.u.s); }
    } else if (argc > 1 && argv[1].t == V_STR && argv[1].u.s) { free(from); from = xstrdup(argv[1].u.s); }
    char out[PATH_MAX], err[1024], code[64];
    if (!mod_cjs_resolve(vm, spec, from, out, err, sizeof(err), code, sizeof(code)) || vm_stopped(vm)) {
        if (!vm_stopped(vm)) mod_cjs_throw_require(vm, spec, from, err, code);
        free(spec); free(from); return v_undef();
    }
    free(spec); free(from);
    return v_str(out);
}

static Value mme_find_path(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) return v_bool(0);
    char *req = xstrdup(argv[0].u.s ? argv[0].u.s : "");
    Obj *paths = (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o && argv[1].u.o->type == OBJ_ARRAY) ? argv[1].u.o : NULL;
    int found = 0; char out[PATH_MAX]; out[0] = 0;
    if (paths) {
        for (int i = 0; i < paths->len; i++) {
            Value pv = paths->items[i];
            if (pv.t != V_STR || !pv.u.s) continue;
            char cand[PATH_MAX];
            if (snprintf(cand, sizeof(cand), "%s%s%s", pv.u.s, pv.u.s[strlen(pv.u.s)-1] == '/' ? "" : "/", req) >= (int)sizeof(cand)) continue;
            char err[1024], code[64];
            if (mod_cjs_resolve(vm, cand, ".", out, err, sizeof(err), code, sizeof(code)) && !vm_stopped(vm)) { found = 1; break; }
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    free(req);
    return found ? v_str(out) : v_bool(0);
}

static Value mme_resolve_lookup_paths(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR) return v_null();
    const char *req = argv[0].u.s ? argv[0].u.s : "";
    Obj *arr = obj_new(OBJ_ARRAY);
    if (req[0] == '.' || req[0] == '/' || (req[0] && req[1] == ':')) {
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value pv = get_property(vm, argv[1], "filename");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (pv.t == V_STR && pv.u.s) {
                char *p = mme_file_url_to_path(pv.u.s);
                char *sl = strrchr(p, '/'); if (sl) *sl = 0;
                array_push_raw(arr, v_str(p[0] ? p : "/")); free(p);
                return v_obj(arr);
            }
        }
        array_push_raw(arr, v_str("."));
        return v_obj(arr);
    }
    int added_paths = 0;
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value ps = get_property(vm, argv[1], "paths");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (ps.t == V_OBJ && ps.u.o && ps.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < ps.u.o->len; i++) { array_push_raw(arr, ps.u.o->items[i]); added_paths = 1; }
        }
    }
    if (!added_paths) array_push_raw(arr, v_str(req));
    Value gp = mme_global_paths(vm);
    if (gp.t == V_OBJ && gp.u.o && gp.u.o->type == OBJ_ARRAY)
        for (int i = 0; i < gp.u.o->len; i++) array_push_raw(arr, gp.u.o->items[i]);
    return v_obj(arr);
}

static Value mme_load(VM *vm, int argc, Value *argv) {
    if (argc < 1) return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"request\" argument must be of type string. Received undefined");
    char *spec = mme_str_arg(vm, argv[0]);
    if (mod_is_node_builtin(spec)) { Value r = mod_node_builtin_exports(vm, spec); free(spec); return r; }
    Obj *parent = (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) ? argv[1].u.o : NULL;
    char *from = xstrdup(".");
    if (parent) {
        Value fv = get_property(vm, v_obj(parent), "filename");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (fv.t == V_STR && fv.u.s) { free(from); from = xstrdup(fv.u.s); }
    }
    char out[PATH_MAX], err[1024], code[64];
    if (!mod_cjs_resolve(vm, spec, from, out, err, sizeof(err), code, sizeof(code)) || vm_stopped(vm)) {
        if (!vm_stopped(vm)) mod_cjs_throw_require(vm, spec, from, err, code);
        free(spec); free(from); return v_undef();
    }
    free(spec); free(from);
    int is_main = (argc > 2 && value_to_bool(argv[2])) ? 1 : 0;
    return mod_cjs_load(vm, out, parent, is_main);
}

static Value mme_find_package_json(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_undef();
    char *target = mme_file_url_to_path(mme_str_arg(vm, argv[0]));
    /* For relative path, join against base argument (file URL or path). */
    if (target[0] != '/' && argc > 1 && argv[1].t != V_UNDEF) {
        char *base = mme_file_url_to_path(mme_str_arg(vm, argv[1]));
        char joined[PATH_MAX * 2];
        if (base[0] && snprintf(joined, sizeof(joined), "%s%s%s", base, base[strlen(base)-1] == '/' ? "" : "/", target) < (int)sizeof(joined)) {
            free(target); target = xstrdup(joined);
        }
        free(base);
    }
    if (target[0] != '/') {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) { char j[PATH_MAX * 2]; snprintf(j, sizeof(j), "%s/%s", cwd, target); free(target); target = xstrdup(j); }
    }
    char cur[PATH_MAX]; snprintf(cur, sizeof(cur), "%s", target);
    struct stat st;
    if (stat(cur, &st) == 0 && !S_ISDIR(st.st_mode)) {
        char *sl = strrchr(cur, '/'); if (sl) *sl = 0;
    } else if (stat(cur, &st) != 0) {
        /* non-existent file path: start at its containing directory */
        char *sl = strrchr(cur, '/'); if (sl) *sl = 0;
    }
    free(target);
    char found[PATH_MAX]; found[0] = 0;
    for (;;) {
        char cand[PATH_MAX];
        if (snprintf(cand, sizeof(cand), "%s/package.json", strcmp(cur, "/") ? cur : "") >= (int)sizeof(cand)) break;
        if (mme_is_file(cand)) { snprintf(found, sizeof(found), "%s", cand); break; }
        if (!strcmp(cur, "/")) break;
        char *sl = strrchr(cur, '/');
        if (!sl) break;
        if (sl == cur) cur[1] = 0; else *sl = 0;
    }
    if (!found[0]) return v_undef();
    FILE *f = fopen(found, "rb");
    if (!f) return v_undef();
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > 4 * 1024 * 1024) { fclose(f); return v_undef(); }
    char *txt = (char *)malloc((size_t)sz + 1);
    size_t rd = fread(txt, 1, (size_t)sz, f); txt[rd] = 0; fclose(f);
    Value json = env_get(vm->global, "JSON");
    Value parse = get_property(vm, json, "parse");
    Value sv = v_str(txt), out = v_undef();
    if (value_is_callable_value(parse)) out = call_value(vm, parse, json, 1, &sv);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); out = v_undef(); }
    free(txt);
    return out;
}


/* Decode one VLQ value from mappings, advancing *pos. */
static int mme_vlq_decode(const char *s, int len, int *pos, int *out) {
    static const char *b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int p = *pos; if (p >= len) return 0;
    int shift = 0, value = 0, digit = 0;
    for (;;) {
        if (p >= len) return 0;
        const char *q = strchr(b64, s[p]); if (!q) return 0;
        int d = (int)(q - b64);
        p++;
        digit = d & 31;
        value += digit << shift;
        shift += 5;
        if (!(d & 32)) break;
    }
    *pos = p;
    *out = (value & 1) ? -(value >> 1) : (value >> 1);
    return 1;
}

static Obj *mme_sm_entries(VM *vm, Obj *sm) {
    Value ev = get_property(vm, v_obj(sm), "\001sm_entries");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ev = v_undef(); }
    if (ev.t == V_OBJ && ev.u.o && ev.u.o->type == OBJ_ARRAY) return ev.u.o;
    Obj *arr = obj_new(OBJ_ARRAY);
    Value pv = get_property(vm, v_obj(sm), "\001sm_payload");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (pv.t == V_OBJ && pv.u.o) {
        Value mv = get_property(vm, pv, "mappings");
        const char *mp = (mv.t == V_STR && mv.u.s) ? mv.u.s : "";
        int len = (int)strlen(mp), pos = 0, genLine = 0, genCol = 0, src = 0, oline = 0, ocol = 0, name = 0, have_name = 0;
        while (pos <= len) {
            if (pos == len || mp[pos] == ';') { genLine++; genCol = 0; pos++; if (pos > len) break; continue; }
            if (mp[pos] == ',') { pos++; continue; }
            int start = pos;
            int vals[5], nv = 0;
            while (pos < len && mp[pos] != ',' && mp[pos] != ';' && nv < 5) {
                int v = 0; int before = pos;
                if (!mme_vlq_decode(mp, len, &pos, &v)) { pos++; break; }
                (void)before;
                vals[nv++] = v;
            }
            if (nv >= 1) {
                genCol += vals[0];
                Obj *e = obj_new(OBJ_OBJECT);
                obj_set(e, "genLine", v_num(genLine));
                obj_set(e, "genCol", v_num(genCol));
                if (nv >= 4) {
                    src += vals[1]; oline += vals[2]; ocol += vals[3];
                    obj_set(e, "origLine", v_num(oline));
                    obj_set(e, "origCol", v_num(ocol));
                    obj_set(e, "src", v_num(src));
                    if (nv >= 5) { name += vals[4]; have_name = 1; }
                    if (have_name) obj_set(e, "name", v_num(name));
                }
                array_push_raw(arr, v_obj(e));
            }
            if (pos == start) pos++;
        }
    }
    obj_set(sm, "\001sm_entries", v_obj(arr));
    return arr;
}

static Value mme_sm_construct(VM *vm, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    if (mme_classes[1]) o->proto = mme_classes[1];
    if (argc > 0 && argv[0].t == V_OBJ) obj_set(o, "\001sm_payload", argv[0]);
    else obj_set(o, "\001sm_payload", v_undef());
    return v_obj(o);
}

static Value mme_sm_find_entry(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    int line = argc > 0 ? (int)value_to_number(argv[0]) : 0;
    int col = argc > 1 ? (int)value_to_number(argv[1]) : 0;
    Obj *arr = mme_sm_entries(vm, thisv.u.o);
    Value pv = get_property(vm, thisv, "\001sm_payload");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
    Obj *sources = NULL, *names = NULL;
    if (pv.t == V_OBJ && pv.u.o) {
        Value sv = get_property(vm, pv, "sources"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); sv = v_undef(); }
        Value nv = get_property(vm, pv, "names"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); nv = v_undef(); }
        if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_ARRAY) sources = sv.u.o;
        if (nv.t == V_OBJ && nv.u.o && nv.u.o->type == OBJ_ARRAY) names = nv.u.o;
    }
    Obj *best = NULL;
    for (int i = 0; i < arr->len; i++) {
        Value ev = arr->items[i];
        if (ev.t != V_OBJ || !ev.u.o) continue;
        int gl = (int)value_to_number(get_property(vm, ev, "genLine"));
        int gc = (int)value_to_number(get_property(vm, ev, "genCol"));
        if (gl == line && gc <= col) best = ev.u.o;
        else if (gl > line) break;
        else if (gl < line && (best == NULL || i == arr->len - 1 || value_to_number(get_property(vm, arr->items[i+1], "genLine")) > line)) {
            if (i == arr->len - 1 || (arr->items[i+1].t == V_OBJ && value_to_number(get_property(vm, arr->items[i+1], "genLine")) > line)) best = ev.u.o;
        }
    }
    if (!best && arr->len > 0 && arr->items[arr->len-1].t == V_OBJ) {
        int gl = (int)value_to_number(get_property(vm, arr->items[arr->len-1], "genLine"));
        if (line > gl) best = arr->items[arr->len-1].u.o;
    }
    if (!best) return v_undef();
    Obj *out = obj_new(OBJ_OBJECT);
    obj_set(out, "generatedLine", v_num(value_to_number(get_property(vm, v_obj(best), "genLine"))));
    obj_set(out, "generatedColumn", v_num(value_to_number(get_property(vm, v_obj(best), "genCol"))));
    Value sv = get_property(vm, v_obj(best), "src");
    if (sv.t == V_NUM) {
        int si = (int)sv.u.n;
        obj_set(out, "originalSource", (sources && si >= 0 && si < sources->len) ? sources->items[si] : v_undef());
        obj_set(out, "originalLine", get_property(vm, v_obj(best), "origLine"));
        obj_set(out, "originalColumn", get_property(vm, v_obj(best), "origCol"));
        Value nv = get_property(vm, v_obj(best), "name");
        if (nv.t == V_NUM) {
            int ni = (int)nv.u.n;
            obj_set(out, "name", (names && ni >= 0 && ni < names->len) ? names->items[ni] : v_undef());
        } else obj_set(out, "name", v_undef());
    } else {
        obj_set(out, "originalSource", v_undef());
        obj_set(out, "originalLine", v_undef());
        obj_set(out, "originalColumn", v_undef());
        obj_set(out, "name", v_undef());
    }
    return v_obj(out);
}

static Value mme_sm_find_origin(VM *vm, Value thisv, int argc, Value *argv) {
    Value fe = mme_sm_find_entry(vm, thisv, argc, argv);
    Obj *out = obj_new(OBJ_OBJECT);
    if (fe.t == V_OBJ && fe.u.o) {
        Value src = get_property(vm, fe, "originalSource");
        Value ol = get_property(vm, fe, "originalLine");
        Value oc = get_property(vm, fe, "originalColumn");
        if (src.t != V_UNDEF) {
            obj_set(out, "fileName", src);
            obj_set(out, "lineNumber", v_num(ol.t == V_NUM ? ol.u.n + 1 : 0));
            obj_set(out, "columnNumber", v_num(oc.t == V_NUM ? oc.u.n + 1 : 0));
        }
    }
    return v_obj(out);
}

/* Preserve exact source length by replacing stripped regions with spaces (newlines kept). */
static void mme_blank_range(char *s, int a, int b) {
    for (int i = a; i < b && s[i]; i++) {
        if (s[i] != '\n' && s[i] != '\r') s[i] = ' ';
    }
}
static char *mme_strip_ts(const char *src) {
    size_t n = strlen(src);
    char *s = xstrdup(src);
    int i = 0;
    while (i < (int)n) {
        char c = s[i];
        if (c == '\'' || c == '"' || c == '`') {
            char q = c; i++;
            while (i < (int)n) {
                if (s[i] == '\\') { i += 2; continue; }
                if (s[i] == q) { i++; break; }
                i++;
            }
            continue;
        }
        if (c == '/' && i + 1 < (int)n && s[i+1] == '/') { while (i < (int)n && s[i] != '\n') i++; continue; }
        if (c == '/' && i + 1 < (int)n && s[i+1] == '*') { i += 2; while (i + 1 < (int)n && !(s[i] == '*' && s[i+1] == '/')) i++; i += 2; continue; }
        /* interface / type declarations at statement boundaries */
        int stmt = (i == 0) || s[i-1] == '\n' || s[i-1] == ';' || s[i-1] == '{' || s[i-1] == '}';
        if (stmt && (strncmp(s + i, "interface ", 10) == 0 || strncmp(s + i, "interface\t", 10) == 0)) {
            int st = i; i += 9;
            while (i < (int)n && s[i] != '{' && s[i] != ';' && s[i] != '\n') i++;
            if (i < (int)n && s[i] == '{') {
                int depth = 0;
                while (i < (int)n) {
                    if (s[i] == '{') depth++;
                    else if (s[i] == '}') { depth--; i++; if (depth == 0) break; }
                    else if (s[i] == '\'' || s[i] == '"' || s[i] == '`') { char q = s[i++]; while (i < (int)n) { if (s[i] == '\\') { i += 2; continue; } if (s[i] == q) { i++; break; } i++; } continue; }
                    i++;
                }
            } else if (i < (int)n && s[i] == ';') i++;
            mme_blank_range(s, st, i);
            continue;
        }
        if (stmt && strncmp(s + i, "type ", 5) == 0) {
            int st = i;
            while (i < (int)n && s[i] != '=') i++;
            if (i < (int)n) {
                i++;
                int depth = 0;
                while (i < (int)n) {
                    if (s[i] == '{' || s[i] == '(' || s[i] == '[' || s[i] == '<') depth++;
                    else if (s[i] == '}' || s[i] == ')' || s[i] == ']' || s[i] == '>') { if (depth > 0) depth--; }
                    else if (depth == 0 && s[i] == ';') { i++; break; }
                    else if (depth == 0 && s[i] == '\n') { int j = i + 1; while (j < (int)n && (s[j] == ' ' || s[j] == '\t')) j++; if (j < (int)n && strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_$", s[j]) && s[j] != '|' && s[j] != '&') break; }
                    i++;
                }
            }
            mme_blank_range(s, st, i);
            continue;
        }
        /* type annotation colon: in parameter/return/variable/property context */
        if (c == ':') {
            /* skip ternary `? ... : ...` */
            int ternary = 0;
            for (int j = i - 1; j >= 0 && j > i - 80; j--) {
                char p = s[j];
                if (p == '?' && (j == 0 || s[j-1] != '?')) { ternary = 1; break; }
                if (p == ';' || p == '\n' || p == '(' || p == '{' || p == ',') break;
            }
            int prev_ok = i > 0 && (isalnum((unsigned char)s[i-1]) || s[i-1] == '_' || s[i-1] == '$' || s[i-1] == ')' || s[i-1] == ']' || s[i-1] == '?');
            if (!ternary && prev_ok) {
                int st = i;
                int depth = 0, j = i + 1;
                while (j < (int)n) {
                    char d = s[j];
                    if (d == '\'' || d == '"' || d == '`') { char q = d; j++; while (j < (int)n) { if (s[j] == '\\') { j += 2; continue; } if (s[j] == q) { j++; break; } j++; } continue; }
                    if (depth == 0 && (d == ',' || d == ';' || d == '=' || d == '\n' || d == '{')) break;
                    if (d == '(' || d == '[' || d == '<' || d == '{') depth++;
                    else if (d == ')' || d == ']' || d == '>' || d == '}') { if (depth == 0) break; depth--; }
                    if (depth == 0 && d == ':' && s[j+1] != ':' && s[j-1] != ':') break;
                    j++;
                }
                /* don't strip object literal `{ a: 1 }` shape if type contains no alpha */
                int has_alpha = 0, has_type_word = 0;
                for (int k = i + 1; k < j; k++) if (isalpha((unsigned char)s[k])) has_alpha = 1;
                if (j > i + 1 && has_alpha) {
                    mme_blank_range(s, st, j);
                    i = j; continue;
                }
                (void)has_type_word;
            }
        }
        /* `as Type` / `satisfies Type` */
        if ((i == 0 || !isalnum((unsigned char)s[i-1])) && (strncmp(s + i, " as ", 4) == 0 || strncmp(s + i, " satisfies ", 11) == 0)) {
            int kw = strncmp(s + i, " as ", 4) == 0 ? 3 : 9;
            int st = i;
            int j = i + 1 + kw + 1;
            int depth = 0;
            while (j < (int)n) {
                char d = s[j];
                if (d == '(' || d == '[' || d == '{' || d == '<') depth++;
                else if (d == ')' || d == ']' || d == '}' || d == '>') { if (depth == 0) break; depth--; }
                if (depth == 0 && (d == ',' || d == ';' || d == '\n' || d == ')' || d == '=')) break;
                j++;
            }
            mme_blank_range(s, st, j);
            i = j; continue;
        }
        /* generic type arguments `<...>` on functions/classes (heuristic: preceding identifier) */
        if (c == '<' && i > 0 && isalnum((unsigned char)s[i-1])) {
            int j = i + 1, depth = 1, ok = 0;
            while (j < (int)n && j < i + 120) {
                if (s[j] == '<') depth++;
                else if (s[j] == '>') { depth--; if (depth == 0) { ok = 1; break; } }
                else if (s[j] == '\n' || s[j] == ';' || s[j] == '{') break;
                else if (s[j] == '(' || s[j] == '=') break;
                j++;
            }
            if (ok && j > i + 1) {
                int has_type = 0;
                for (int k = i + 1; k < j; k++) if (isalnum((unsigned char)s[k]) || s[k] == ',' || s[k] == ' ') has_type = 1;
                int prev = i - 1;
                while (prev > 0 && (isalnum((unsigned char)s[prev-1]) || s[prev-1] == '_' || s[prev-1] == '$')) prev--;
                int plen = i - prev;
                char nameb[64]; if (plen > 63) plen = 63; memcpy(nameb, s + prev, (size_t)plen); nameb[plen] = 0;
                int is_known = !strcmp(nameb, "function") || !strcmp(nameb, "class") || !strcmp(nameb, "new") || !strcmp(nameb, "Array") || !strcmp(nameb, "Map") || !strcmp(nameb, "Set") || !strcmp(nameb, "Promise") || !strcmp(nameb, "Record") || !strcmp(nameb, "Partial") || !strcmp(nameb, "Readonly") || !strcmp(nameb, "Pick") || !strcmp(nameb, "Omit");
                if (has_type && (is_known || (j + 1 < (int)n && (s[j+1] == '(' || s[j+1] == '{')))) {
                    mme_blank_range(s, i, j + 1);
                    i = j + 1; continue;
                }
            }
        }
        i++;
    }
    return s;
}

static Value mme_strip_ts_native(VM *vm, int argc, Value *argv) {
    if (argc < 1) return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"code\" argument must be of type string. Received undefined");
    char *code = mme_str_arg(vm, argv[0]);
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value modev = get_property(vm, argv[1], "mode");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (modev.t == V_STR && modev.u.s && strcmp(modev.u.s, "strip") && strcmp(modev.u.s, "transform")) {
            free(code);
            return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "The property 'mode' must be one of: 'strip', 'transform'");
        } else if (modev.t != V_UNDEF && modev.t != V_STR) {
            free(code);
            return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"mode\" argument must be of type string");
        }
    }
    char *out = mme_strip_ts(code);
    free(code);
    Value r = v_str(out);
    free(out);
    return r;
}

static Value mme_enable_compile_cache(VM *vm, int argc, Value *argv) {
    char dir[PATH_MAX]; dir[0] = 0;
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value dv = get_property(vm, argv[0], "dir");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        else if (dv.t == V_STR && dv.u.s) snprintf(dir, sizeof(dir), "%s", dv.u.s);
    } else if (argc > 0 && argv[0].t == V_STR && argv[0].u.s) snprintf(dir, sizeof(dir), "%s", argv[0].u.s);
    if (!dir[0]) {
        const char *tmp = getenv("TMPDIR"); if (!tmp || !*tmp) tmp = "/tmp";
        snprintf(dir, sizeof(dir), "%s/c-js-compile-cache-%ld", tmp, (long)getuid());
    }
    if (mme_compile_status == 1 && !strcmp(dir, mme_compile_dir)) {
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "status", v_num(2)); /* ALREADY_ENABLED */
        obj_set(r, "directory", v_str(mme_compile_dir));
        return v_obj(r);
    }
    mme_mkdir_p(dir);
    if (!mme_is_dir(dir)) {
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "status", v_num(0));
        char msg[160]; snprintf(msg, sizeof(msg), "Cannot create cache directory: %s", strerror(errno));
        obj_set(r, "message", v_str(msg));
        return v_obj(r);
    }
    snprintf(mme_compile_dir, sizeof(mme_compile_dir), "%s", dir);
    mme_compile_status = 1;
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "status", v_num(1));
    obj_set(r, "directory", v_str(mme_compile_dir));
    return v_obj(r);
}

static Value mme_register_hooks(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o)
        return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"hooks\" argument must be of type object. Received undefined");
    Obj *hooks = argv[0].u.o;
    Value rv = get_property(vm, v_obj(hooks), "resolve");
    Value lv = get_property(vm, v_obj(hooks), "load");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (rv.t != V_UNDEF && !value_is_callable_value(rv))
        return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"hooks.resolve\" property must be of type function");
    if (lv.t != V_UNDEF && !value_is_callable_value(lv))
        return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"hooks.load\" property must be of type function");
    if (!mme_hooks) mme_hooks = obj_new(OBJ_ARRAY);
    array_push_raw(mme_hooks, argv[0]);
    Obj *ret = obj_new(OBJ_OBJECT);
    if (vm->object_proto) ret->proto = vm->object_proto;
    obj_set(ret, "resolve", rv);
    obj_set(ret, "load", lv);
    return v_obj(ret);
}

static Value mme_register(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_STR)
        return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"specifier\" argument must be of type string. Received undefined");
    if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL && argv[1].t != V_STR && !(argv[1].t == V_OBJ && argv[1].u.o && argv[1].u.o->type == OBJ_ARRAY))
        return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"parentURL\" argument must be of type string, URL, or Array. Received an instance of Object");
    return v_undef();
}

static Value mme_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name; (void)fn;
    if (mode == 15700) return mme_resolve_filename(vm, argc, argv);
    if (mode == 15701) return mme_find_path(vm, argc, argv);
    if (mode == 15702) { /* _nodeModulePaths */
        char *s = mme_str_arg(vm, argc > 0 ? argv[0] : v_undef());
        Value r = mme_node_module_paths(vm, s); free(s); return r;
    }
    if (mode == 15703) return mme_resolve_lookup_paths(vm, argc, argv);
    if (mode == 15704) return mme_load(vm, argc, argv);
    if (mode == 15705) return mme_find_package_json(vm, argc, argv);
    if (mode == 15706) return mme_strip_ts_native(vm, argc, argv);
    if (mode == 15707) return mme_enable_compile_cache(vm, argc, argv);
    if (mode == 15708) {
        if (!mme_compile_dir[0]) return v_undef();
        return v_str(mme_compile_dir);
    }
    if (mode == 15709) {
        Obj *r = obj_new(OBJ_OBJECT);
        obj_set(r, "status", v_num(mme_compile_status == 1 ? 0 : 0));
        return v_obj(r);
    }
    if (mode == 15710) return v_undef(); /* flushCompileCache */
    if (mode == 15711) { /* getSourceMapsSupport */
        Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1;
        obj_set(o, "enabled", v_bool(mme_sm_enabled));
        obj_set(o, "nodeModules", v_bool(mme_sm_node_modules));
        obj_set(o, "generatedCode", v_bool(mme_sm_generated));
        return v_obj(o);
    }
    if (mode == 15712) { /* setSourceMapsSupport(enabled, options?) */
        if (argc < 1 || argv[0].t != V_BOOL) {
            char msg[180];
            const char *tn = argc < 1 ? "undefined" : (argv[0].t == V_OBJ ? "an instance of Object" : "an instance of other");
            snprintf(msg, sizeof(msg), "The \"enabled\" argument must be of type boolean. Received %s", tn);
            return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        }
        mme_sm_enabled = argv[0].u.b ? 1 : 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value nm = get_property(vm, argv[1], "nodeModules");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (nm.t != V_UNDEF) {
                if (nm.t != V_BOOL) return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.nodeModules\" argument must be of type boolean");
                mme_sm_node_modules = nm.u.b ? 1 : 0;
            }
            Value gc = get_property(vm, argv[1], "generatedCode");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (gc.t != V_UNDEF) {
                if (gc.t != V_BOOL) return mme_make_error(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.generatedCode\" argument must be of type boolean");
                mme_sm_generated = gc.u.b ? 1 : 0;
            }
        }
        return v_undef();
    }
    if (mode == 15713) return mme_register_hooks(vm, argc, argv);
    if (mode == 15714) return mme_register(vm, argc, argv);
    if (mode == 15720) return v_undef(); /* deregister */
    if (mode == 15730) return mme_sm_construct(vm, argc, argv);
    if (mode == 15731) { /* payload getter */
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Value pv = get_property(vm, thisv, "\001sm_payload");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
        return pv;
    }
    if (mode == 15732) return v_undef(); /* lineLengths */
    if (mode == 15733) return mme_sm_find_entry(vm, thisv, argc, argv);
    if (mode == 15734) return mme_sm_find_origin(vm, thisv, argc, argv);
    if (mode == 15740) { /* _initPaths */
        return v_undef();
    }
    if (mode == 15741) return v_undef(); /* _preloadModules */
    if (mode == 15742) { /* runMain */
        Value pv = env_get(vm->global, "process");
        if (pv.t == V_OBJ && pv.u.o) {
            Value av = get_property(vm, pv, "argv");
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 1 && av.u.o->items[1].t == V_STR) {
                char abs[PATH_MAX];
                if (realpath(av.u.o->items[1].u.s, abs)) return mod_cjs_load(vm, abs, NULL, 1);
            }
        }
        return v_undef();
    }
    if (mode == 15743) { /* _debug */
        return v_undef();
    }
    return v_undef();
}

static Obj *mme_get_sourcemap_ctor(VM *vm) {
    if (mme_classes[0]) return mme_classes[0];
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    Value ctor = modx_fn(vm, "SourceMap", 15730, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "SourceMap", 1);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    obj_set(p, "constructor", ctor);
    obj_define_accessor(p, "payload", modn_new_fn("get payload", 15731), v_undef());
    obj_define_accessor(p, "lineLengths", modn_new_fn("get lineLengths", 15732), v_undef());
    obj_set(p, "findEntry", modn_new_fn("findEntry", 15733));
    obj_set(p, "findOrigin", modn_new_fn("findOrigin", 15734));
    mme_classes[0] = ctor.t == V_OBJ ? ctor.u.o : NULL;
    mme_classes[1] = p;
    return mme_classes[0];
}

static Obj *mma_augment_module(VM *vm, Obj *old);

static Obj *mme_build_module(VM *vm) {
    static const char *bnames[] = {"fs","fs/promises","path","url","os","module","process","events","util","assert","buffer","stream","stream/promises","stream/consumers","zlib","string_decoder","querystring","crypto","timers","timers/promises","readline","readline/promises","punycode","diagnostics_channel","perf_hooks","child_process","net","http","dgram","dns","dns/promises","vm","v8","tty","domain","stream/web","async_hooks","console","repl","path/posix","path/win32","assert/strict","worker_threads","constants","sys","util/types","trace_events","wasi","_stream_readable","_stream_writable","_stream_duplex","_stream_transform","_stream_passthrough","_http_agent","_http_client","_http_common","_http_incoming","_http_outgoing","_http_server","inspector","inspector/promises","_stream_wrap","tls","https","_tls_common","_tls_wrap","http2","cluster",NULL};
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Obj *names = obj_new(OBJ_ARRAY);
    for (int i = 0; bnames[i]; i++) array_push_raw(names, v_str(bnames[i]));
    Obj *cache = mod_cjs_cache_get(vm, 1);
    obj_set(m, "_cache", v_obj(cache));
    obj_set(m, "_pathCache", v_obj(obj_new(OBJ_OBJECT)));
    Obj *exts = obj_new(OBJ_OBJECT);
    obj_set(exts, ".js", modx_fn(vm, "jsExtension", 15743, v_undef()));
    obj_set(exts, ".json", modx_fn(vm, "jsonExtension", 15743, v_undef()));
    obj_set(exts, ".node", modx_fn(vm, "nodeExtension", 15743, v_undef()));
    obj_set(m, "_extensions", v_obj(exts));
    Value gp = mme_global_paths(vm);
    obj_set(m, "globalPaths", gp);
    obj_set(m, "_debug", modn_new_fn("_debug", 15743));
    obj_set(m, "isBuiltin", modn_new_fn("isBuiltin", 0));
    obj_set(m, "_findPath", modn_new_fn("_findPath", 15701));
    obj_set(m, "_nodeModulePaths", modn_new_fn("_nodeModulePaths", 15702));
    obj_set(m, "_resolveLookupPaths", modn_new_fn("_resolveLookupPaths", 15703));
    obj_set(m, "_load", modn_new_fn("_load", 15704));
    obj_set(m, "_resolveFilename", modn_new_fn("_resolveFilename", 15700));
    obj_set(m, "createRequire", modn_new_fn("createRequire", 0));
    obj_set(m, "_initPaths", modn_new_fn("_initPaths", 15740));
    obj_set(m, "_preloadModules", modn_new_fn("_preloadModules", 15741));
    obj_set(m, "syncBuiltinESMExports", v_obj(modn_new_fn("noop", 0).u.o));
    Obj *modcls = obj_new(OBJ_OBJECT);
    obj_set(modcls, "_cache", v_obj(cache));
    obj_set(modcls, "_extensions", v_obj(exts));
    obj_set(modcls, "isBuiltin", modn_new_fn("isBuiltin", 0));
    obj_set(m, "Module", v_obj(modcls));
    obj_set(m, "registerHooks", modn_new_fn("registerHooks", 15713));
    obj_set(m, "builtinModules", v_obj(names));
    obj_set(m, "runMain", modn_new_fn("runMain", 15742));
    obj_set(m, "register", modn_new_fn("register", 15714));
    Obj *consts = obj_new(OBJ_OBJECT);
    Obj *ccs = obj_new(OBJ_OBJECT);
    obj_set(ccs, "FAILED", v_num(0));
    obj_set(ccs, "ENABLED", v_num(1));
    obj_set(ccs, "ALREADY_ENABLED", v_num(2));
    obj_set(ccs, "DISABLED", v_num(3));
    obj_set(consts, "compileCacheStatus", v_obj(ccs));
    obj_set(m, "constants", v_obj(consts));
    obj_set(m, "enableCompileCache", modn_new_fn("enableCompileCache", 15707));
    obj_set(m, "findPackageJSON", modn_new_fn("findPackageJSON", 15705));
    obj_set(m, "flushCompileCache", modn_new_fn("flushCompileCache", 15710));
    obj_set(m, "stripTypeScriptTypes", modn_new_fn("stripTypeScriptTypes", 15706));
    obj_set(m, "getCompileCacheDir", modn_new_fn("getCompileCacheDir", 15708));
    obj_set(m, "findSourceMap", modn_new_fn("findSourceMap", 15743));
    Obj *smc = mme_get_sourcemap_ctor(vm);
    obj_set(m, "SourceMap", v_obj(smc));
    obj_set(m, "getSourceMapsSupport", modn_new_fn("getSourceMapsSupport", 15711));
    obj_set(m, "setSourceMapsSupport", modn_new_fn("setSourceMapsSupport", 15712));
    return mma_augment_module(vm, m);
}
