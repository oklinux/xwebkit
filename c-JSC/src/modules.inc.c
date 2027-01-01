/* ============================ ES Modules ============================
 * ES module graph, static import/export declarations, live export getters,
 * import.meta and dynamic import(). Pure C99, no external dependencies. */

static char **mod_conditions = NULL;
static int mod_condition_count = 0;
static int mod_condition_cap = 0;
static int mod_condition_mode = 0; /* 0 = ESM (import), 1 = CommonJS (require) */
static void mod_add_condition(const char *name) {
    if (!name || !*name) return;
    for (int i = 0; i < mod_condition_count; i++)
        if (!strcmp(mod_conditions[i], name)) return;
    if (mod_condition_count >= mod_condition_cap) {
        mod_condition_cap = mod_condition_cap ? mod_condition_cap * 2 : 4;
        mod_conditions = (char **)xrealloc(mod_conditions, sizeof(char *) * (size_t)mod_condition_cap);
    }
    mod_conditions[mod_condition_count++] = xstrdup(name);
}
static int mod_condition_is_active(const char *name) {
    if (!name || !*name) return 0;
    if (!strcmp(name, "node") || !strcmp(name, "default")) return 1;
    if (!strcmp(name, "import")) return mod_condition_mode == 0;
    if (!strcmp(name, "require")) return mod_condition_mode == 1;
    for (int i = 0; i < mod_condition_count; i++)
        if (!strcmp(mod_conditions[i], name)) return 1;
    return 0;
}
static void mod_err_set(char *err, size_t errn, char *errcode, size_t ecn, const char *code, const char *msg) {
    if (err && errn) snprintf(err, errn, "%s", msg ? msg : "");
    if (errcode && ecn) snprintf(errcode, ecn, "%s", code ? code : "");
}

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

static int mod_is_file(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}
static int mod_is_dir(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
static void mod_split_suffix(const char *spec, char *pathbuf, size_t pn, char *suffix, size_t sn) {
    const char *q = spec ? spec : "";
    const char *s = strpbrk(q[0] == '#' ? q + 1 : q, "?#");
    size_t pl = s ? (size_t)(s - q) : strlen(q);
    if (pl >= pn) pl = pn - 1;
    memcpy(pathbuf, q, pl); pathbuf[pl] = 0;
    if (suffix && sn) { snprintf(suffix, sn, "%s", s ? s : ""); }
}
static void mod_url_decode_inplace(char *s) {
    if (!s) return;
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) {
            int h = hexval(r[1]), l = hexval(r[2]);
            *w++ = (char)((h << 4) | l); r += 2;
        } else *w++ = *r;
    }
    *w = 0;
}
static char *mod_url_encode_path(const char *path) {
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(path ? path : "");
    char *out = (char *)xmalloc(n * 3 + 2);
    size_t oi = 0;
    for (const unsigned char *p = (const unsigned char *)(path ? path : ""); *p; p++) {
        unsigned char c = *p;
        int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == ':' || c == '@'
            || c == '!' || c == '$' || c == '&' || c == '\'' || c == '(' || c == ')' || c == '*'
            || c == '+' || c == ',' || c == ';' || c == '=';
        if (keep) out[oi++] = (char)c;
        else { out[oi++] = '%'; out[oi++] = hex[c >> 4]; out[oi++] = hex[c & 15]; }
    }
    out[oi] = 0;
    return out;
}
static void mod_str_lower_inplace(char *s) {
    if (!s) return;
    for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a');
}
/* Parse a data: URL. Returns 0 on success, -1 for malformed URL, -2 for unknown media type.
 * On success *out_media is lowercased media type, *out_src the decoded module source. */
static int mod_data_url_parse(const char *spec, char **out_media, char **out_src, int *out_json) {
    *out_media = NULL; *out_src = NULL; if (out_json) *out_json = 0;
    if (!spec || strncmp(spec, "data:", 5) != 0) return -1;
    const char *p = spec + 5;
    const char *comma = strchr(p, ',');
    if (!comma) return -1;
    size_t mlen = (size_t)(comma - p);
    char *meta = (char *)xmalloc(mlen + 1);
    memcpy(meta, p, mlen); meta[mlen] = 0;
    mod_str_lower_inplace(meta);
    char *media = NULL;
    int is_b64 = 0;
    char *tok = meta;
    int first = 1;
    while (tok) {
        char *semi = strchr(tok, ';');
        if (semi) *semi = 0;
        if (first) {
            first = 0;
            if (*tok) media = xstrdup(tok);
        } else {
            if (!strcmp(tok, "base64")) is_b64 = 1;
        }
        tok = semi ? semi + 1 : NULL;
    }
    free(meta);
    if (!media) media = xstrdup("text/plain");
    const char *payload = comma + 1;
    char *src = NULL;
    if (is_b64) {
        Buf bytes; buf_init(&bytes);
        size_t read = 0;
        char *ps = xstrdup(payload);
        int ok = b64_from_base64_core(ps, 0, 2, (size_t)-1, &bytes, &read);
        free(ps);
        if (!ok) { free(bytes.data); free(media); return -1; }
        src = bytes.data ? buf_take(&bytes) : xstrdup("");
    } else {
        Buf b; buf_init(&b);
        for (const char *q = payload; *q; q++) {
            if (*q == '%' && isxdigit((unsigned char)q[1]) && isxdigit((unsigned char)q[2])) {
                buf_putc(&b, (char)((hexval(q[1]) << 4) | hexval(q[2])));
                q += 2;
            } else {
                buf_putc(&b, *q);
            }
        }
        src = buf_take(&b);
    }
    int is_json = !strcmp(media, "application/json");
    int is_js = !strcmp(media, "text/javascript") || !strcmp(media, "application/javascript")
             || !strcmp(media, "text/ecmascript") || !strcmp(media, "application/ecmascript");
    if (!is_json && !is_js) {
        free(src);
        *out_media = media;
        return -2;
    }
    *out_media = media;
    *out_src = src;
    if (out_json) *out_json = is_json;
    return 0;
}
static char *mod_resolve_candidate(VM *vm, const char *candidate, char out[PATH_MAX], int allow_ext, int depth);
static int mod_pkg_load(VM *vm, const char *pkgdir, Obj **out_pkg) {
    *out_pkg = NULL;
    if (!vm || !pkgdir) return 0;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/package.json", pkgdir);
    if (!mod_is_file(path)) return 0;
    char *src = read_file(path);
    if (!src) return 0;
    int ok = 0;
    Value v = json_parse_cstr(vm, src, &ok);
    free(src);
    if (vm_stopped(vm) || !ok || v.t != V_OBJ || !v.u.o) return 0;
    *out_pkg = v.u.o;
    return 1;
}
static char *mod_target_pick(VM *vm, Value v, const char *star, int depth, int *blocked) {
    if (depth > 12 || vm_stopped(vm)) return NULL;
    if (v.t == V_NULL) { if (blocked) *blocked = 1; return NULL; }
    if (v.t == V_STR) {
        const char *ts = v.u.s ? v.u.s : "";
        if (!star) return xstrdup(ts);
        Buf b; buf_init(&b);
        const char *p = ts;
        for (;;) {
            const char *st = strchr(p, '*');
            if (!st) { buf_append(&b, p); break; }
            buf_append_n(&b, p, (size_t)(st - p));
            buf_append(&b, star);
            p = st + 1;
        }
        return buf_take(&b);
    }
    if (v.t != V_OBJ || !v.u.o) return NULL;
    Obj *o = v.u.o;
    if (o->type == OBJ_ARRAY) {
        for (int i = 0; i < o->len; i++) {
            char key[32]; snprintf(key, sizeof(key), "%d", i);
            Value iv = get_property(vm, v, key);
            if (vm_stopped(vm)) return NULL;
            int b = 0;
            char *t = mod_target_pick(vm, iv, star, depth + 1, &b);
            if (t) return t;
            if (b) { if (blocked) *blocked = 1; return NULL; }
        }
        return NULL;
    }
    for (Prop *pr = o->props; pr; pr = pr->next) {
        if (!pr->key || !mod_condition_is_active(pr->key)) continue;
        Value cv = get_property(vm, v, pr->key);
        if (vm_stopped(vm)) return NULL;
        if (cv.t == V_STR || cv.t == V_OBJ || cv.t == V_NULL) {
            int b = 0;
            char *t = mod_target_pick(vm, cv, star, depth + 1, &b);
            if (t) return t;
            if (b) { if (blocked) *blocked = 1; return NULL; }
        }
    }
    return NULL;
}
static char *mod_export_target_pick(VM *vm, Value v, const char *star, int depth) {
    int blocked = 0;
    return mod_target_pick(vm, v, star, depth, &blocked);
}
/* returns: 0 = no exports field, 1 = matched (target out), -1 = exports present but path not exported */
static int mod_exports_resolve(VM *vm, Obj *pkg, const char *subpath, char **out_target) {
    *out_target = NULL;
    if (!pkg) return 0;
    Prop *ep = NULL;
    for (Prop *pr = pkg->props; pr; pr = pr->next) if (pr->key && !strcmp(pr->key, "exports")) { ep = pr; break; }
    if (!ep) return 0;
    Value ex = get_property(vm, v_obj(pkg), "exports");
    if (vm_stopped(vm)) return -1;
    if (ex.t == V_UNDEF || ex.t == V_NULL) return 0;
    if (ex.t == V_STR) {
        if (!subpath || strcmp(subpath, ".") != 0) return -1;
        char *t = mod_export_target_pick(vm, ex, NULL, 0);
        if (t && t[0] == '.' && t[1] == '/') { *out_target = t; return 1; }
        free(t);
        return -1;
    }
    if (ex.t != V_OBJ || !ex.u.o) return -1;
    Obj *eo = ex.u.o;
    if (eo->type == OBJ_ARRAY) {
        if (!subpath || strcmp(subpath, ".") != 0) return -1;
        char *t = mod_export_target_pick(vm, ex, NULL, 0);
        if (t && t[0] == '.' && t[1] == '/') { *out_target = t; return 1; }
        free(t);
        return -1;
    }
    int has_subpaths = 0;
    for (Prop *pr = eo->props; pr; pr = pr->next)
        if (pr->key && pr->key[0] == '.') { has_subpaths = 1; break; }
    if (!has_subpaths) {
        if (!subpath || strcmp(subpath, ".") != 0) return -1;
        char *t = mod_export_target_pick(vm, ex, NULL, 0);
        if (t && t[0] == '.' && t[1] == '/') { *out_target = t; return 1; }
        free(t);
        return -1;
    }
    /* exact subpath key */
    Prop *hit = NULL;
    for (Prop *pr = eo->props; pr; pr = pr->next)
        if (pr->key && !strcmp(pr->key, subpath)) { hit = pr; break; }
    if (hit) {
        Value hv = get_property(vm, v_obj(eo), hit->key);
        char *t = mod_export_target_pick(vm, hv, NULL, 0);
        if (t && t[0] == '.' && t[1] == '/') { *out_target = t; return 1; }
        free(t);
        return -1;
    }
    /* wildcard patterns: choose longest prefix match */
    const char *best_key = NULL; size_t best_pre = 0;
    char *best_star = NULL;
    for (Prop *pr = eo->props; pr; pr = pr->next) {
        if (!pr->key || pr->key[0] != '.') continue;
        const char *star = strchr(pr->key, '*');
        if (!star || strchr(star + 1, '*')) continue;
        size_t pre = (size_t)(star - pr->key), suf = strlen(star + 1);
        if (strlen(subpath) < pre + suf) continue;
        if (strncmp(subpath, pr->key, pre) != 0) continue;
        if (strcmp(subpath + strlen(subpath) - suf, star + 1) != 0) continue;
        if (!best_key || pre > best_pre) {
            free(best_star); best_star = NULL;
            size_t sl = strlen(subpath) - pre - suf;
            best_star = (char *)xmalloc(sl + 1);
            memcpy(best_star, subpath + pre, sl); best_star[sl] = 0;
            best_key = pr->key; best_pre = pre;
        }
    }
    if (best_key) {
        Value hv = get_property(vm, v_obj(eo), best_key);
        char *t = mod_export_target_pick(vm, hv, best_star, 0);
        free(best_star);
        if (t && t[0] == '.' && t[1] == '/') { *out_target = t; return 1; }
        free(t);
        return -1;
    }
    return -1;
}
static char *mod_resolve_candidate(VM *vm, const char *candidate, char out[PATH_MAX], int allow_ext, int depth) {
    if (!candidate || !*candidate || depth > 12) return NULL;
    if (mod_is_file(candidate)) return realpath(candidate, out) ? out : NULL;
    if (allow_ext) {
        static const char *exts_esm[] = { ".mjs", ".js", ".json", ".cjs", NULL };
        static const char *exts_cjs[] = { ".js", ".json", ".cjs", ".mjs", NULL };
        const char **exts = mod_condition_mode ? exts_cjs : exts_esm;
        char tryp[PATH_MAX];
        for (int i = 0; exts[i]; i++) {
            snprintf(tryp, sizeof(tryp), "%s%s", candidate, exts[i]);
            if (mod_is_file(tryp)) return realpath(tryp, out) ? out : NULL;
        }
    }
    if (mod_is_dir(candidate)) {
        Obj *pkg = NULL;
        if (mod_pkg_load(vm, candidate, &pkg) && pkg) {
            Value mv = get_property(vm, v_obj(pkg), "main");
            if (vm_stopped(vm)) return NULL;
            if (mv.t == V_STR && mv.u.s && *mv.u.s) {
                char mp[PATH_MAX];
                snprintf(mp, sizeof(mp), "%s/%s", candidate, mv.u.s);
                if (mod_resolve_candidate(vm, mp, out, 1, depth + 1)) return out;
            }
        }
        static const char *idxs_esm[] = { "index.mjs", "index.js", "index.json", "index.cjs", NULL };
        static const char *idxs_cjs[] = { "index.js", "index.json", "index.cjs", "index.mjs", NULL };
        const char **idxs = mod_condition_mode ? idxs_cjs : idxs_esm;
        char ip[PATH_MAX];
        for (int i = 0; idxs[i]; i++) {
            snprintf(ip, sizeof(ip), "%s/%s", candidate, idxs[i]);
            if (mod_is_file(ip)) return realpath(ip, out) ? out : NULL;
        }
    }
    return NULL;
}
static int mod_find_pkg_scope(VM *vm, const char *base_path, char scope_dir[PATH_MAX], char pkgfile[PATH_MAX], Obj **out_pkg) {
    *out_pkg = NULL;
    if (scope_dir && PATH_MAX) scope_dir[0] = 0;
    if (pkgfile && PATH_MAX) pkgfile[0] = 0;
    char *dir = mod_path_dirname(base_path ? base_path : ".");
    for (int hops = 0; hops < 64 && dir; hops++) {
        char pj[PATH_MAX];
        snprintf(pj, sizeof(pj), "%s/package.json", dir[0] == '/' ? dir : ".");
        if (mod_is_file(pj)) {
            snprintf(scope_dir, PATH_MAX, "%s", dir);
            snprintf(pkgfile, PATH_MAX, "%s", pj);
            Obj *pkg = NULL;
            mod_pkg_load(vm, dir, &pkg);
            if (vm_stopped(vm)) { free(dir); return 0; }
            *out_pkg = pkg;
            free(dir);
            return 1;
        }
        if (!strcmp(dir, "/") || !strcmp(dir, ".")) break;
        char *parent = mod_path_dirname(dir);
        if (!parent || !strcmp(parent, dir)) { free(parent); break; }
        free(dir); dir = parent;
    }
    free(dir);
    return 0;
}
static int mod_obj_has_key(Obj *o, const char *key) {
    if (!o || !key) return 0;
    for (Prop *pr = o->props; pr; pr = pr->next) if (pr->key && !strcmp(pr->key, key)) return 1;
    return 0;
}
static char *mod_resolve_bare(VM *vm, const char *spec, const char *base_path, char out[PATH_MAX], char *err, size_t errn, char *errcode, size_t ecn) {
    const char *base_show = base_path ? base_path : ".";
    const char *slash = strchr(spec, '/');
    if (spec[0] == '@' && slash) slash = strchr(slash + 1, '/');
    size_t pn = slash ? (size_t)(slash - spec) : strlen(spec);
    if (pn == 0) {
        char msg[800];
        snprintf(msg, sizeof(msg), "Cannot find package '%s' imported from %s", spec, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
        return NULL;
    }
    char pkgname[512]; if (pn >= sizeof(pkgname)) pn = sizeof(pkgname) - 1;
    memcpy(pkgname, spec, pn); pkgname[pn] = 0;
    char subpath[1024];
    if (slash && slash[1]) snprintf(subpath, sizeof(subpath), "./%s", slash + 1);
    else snprintf(subpath, sizeof(subpath), ".");
    /* Package self-reference: nearest package scope with matching name and exports. */
    {
        char scope_dir[PATH_MAX], pkgfile[PATH_MAX];
        Obj *spkg = NULL;
        if (mod_find_pkg_scope(vm, base_path, scope_dir, pkgfile, &spkg) && spkg) {
            Value nv = get_property(vm, v_obj(spkg), "name");
            if (vm_stopped(vm)) return NULL;
            if (nv.t == V_STR && nv.u.s && !strcmp(nv.u.s, pkgname) && mod_obj_has_key(spkg, "exports")) {
                char *target = NULL;
                int er = mod_exports_resolve(vm, spkg, subpath, &target);
                if (vm_stopped(vm)) { free(target); return NULL; }
                if (er > 0 && target) {
                    char cand[PATH_MAX];
                    snprintf(cand, sizeof(cand), "%s/%s", scope_dir, target + 2);
                    free(target);
                    if (mod_resolve_candidate(vm, cand, out, 1, 0)) return out;
                    char msg[800];
                    snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", cand, base_show);
                    mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
                    return NULL;
                }
                free(target);
                char msg[900];
                snprintf(msg, sizeof(msg), "Package subpath '%s' is not defined by \"exports\" in %s imported from %s", subpath, pkgfile, base_show);
                mod_err_set(err, errn, errcode, ecn, "ERR_PACKAGE_PATH_NOT_EXPORTED", msg);
                return NULL;
            }
        }
    }
    char *dir = mod_path_dirname(base_path ? base_path : ".");
    for (int hops = 0; hops < 64 && dir; hops++) {
        char pkgdir[PATH_MAX], nm[PATH_MAX];
        snprintf(nm, sizeof(nm), "%s/node_modules", dir[0] == '/' ? dir : ".");
        snprintf(pkgdir, sizeof(pkgdir), "%s/%s", nm, pkgname);
        if (mod_is_dir(pkgdir)) {
            Obj *pkg = NULL;
            int has_pkg = mod_pkg_load(vm, pkgdir, &pkg);
            if (vm_stopped(vm)) { free(dir); return NULL; }
            char *target = NULL;
            int er = has_pkg ? mod_exports_resolve(vm, pkg, subpath, &target) : 0;
            if (vm_stopped(vm)) { free(dir); free(target); return NULL; }
            if (er < 0) {
                char msg[900];
                snprintf(msg, sizeof(msg), "Package subpath '%s' is not defined by \"exports\" in %s/package.json imported from %s", subpath, pkgdir, base_show);
                mod_err_set(err, errn, errcode, ecn, "ERR_PACKAGE_PATH_NOT_EXPORTED", msg);
                free(dir); return NULL;
            }
            if (er > 0 && target) {
                char cand[PATH_MAX];
                snprintf(cand, sizeof(cand), "%s/%s", pkgdir, target + 2);
                free(target);
                if (mod_resolve_candidate(vm, cand, out, 1, 0)) { free(dir); return out; }
                char msg[800];
                snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", cand, base_show);
                mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
                free(dir); return NULL;
            }
            if (strcmp(subpath, ".") != 0) {
                char cand[PATH_MAX];
                snprintf(cand, sizeof(cand), "%s/%s", pkgdir, subpath + 2);
                if (mod_resolve_candidate(vm, cand, out, 1, 0)) { free(dir); return out; }
                char msg[800];
                snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", cand, base_show);
                mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
                free(dir); return NULL;
            }
            if (has_pkg && pkg) {
                Value mv = get_property(vm, v_obj(pkg), "main");
                if (vm_stopped(vm)) { free(dir); return NULL; }
                if (mv.t == V_STR && mv.u.s && *mv.u.s) {
                    char cand[PATH_MAX];
                    snprintf(cand, sizeof(cand), "%s/%s", pkgdir, mv.u.s);
                    if (mod_resolve_candidate(vm, cand, out, 1, 0)) { free(dir); return out; }
                }
            }
            if (mod_resolve_candidate(vm, pkgdir, out, 0, 0)) { free(dir); return out; }
            char msg[800];
            snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", pkgdir, base_show);
            mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
            free(dir); return NULL;
        }
        if (!strcmp(dir, "/") || !strcmp(dir, ".")) break;
        char *parent = mod_path_dirname(dir);
        if (!parent || !strcmp(parent, dir)) { free(parent); break; }
        free(dir); dir = parent;
    }
    free(dir);
    {
        char msg[800];
        snprintf(msg, sizeof(msg), "Cannot find package '%s' imported from %s", spec, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
    }
    return NULL;
}
static char *mod_resolve_imports(VM *vm, const char *spec, const char *base_path, char out[PATH_MAX], char *err, size_t errn, char *errcode, size_t ecn, int depth) {
    const char *base_show = base_path ? base_path : ".";
    if (depth > 8) {
        char msg[800];
        snprintf(msg, sizeof(msg), "Invalid package import target for '%s' imported from %s", spec, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_INVALID_PACKAGE_TARGET", msg);
        return NULL;
    }
    char scope_dir[PATH_MAX], pkgfile[PATH_MAX];
    Obj *pkg = NULL;
    int has_scope = mod_find_pkg_scope(vm, base_path, scope_dir, pkgfile, &pkg);
    if (vm_stopped(vm)) return NULL;
    Value iv = v_undef();
    if (has_scope && pkg) iv = get_property(vm, v_obj(pkg), "imports");
    if (vm_stopped(vm)) return NULL;
    if (iv.t != V_OBJ || !iv.u.o) {
        char msg[900];
        if (has_scope && pkg)
            snprintf(msg, sizeof(msg), "Package import specifier \"%s\" is not defined in package %s imported from %s", spec, pkgfile, base_show);
        else
            snprintf(msg, sizeof(msg), "Package import specifier \"%s\" is not defined imported from %s", spec, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_PACKAGE_IMPORT_NOT_DEFINED", msg);
        return NULL;
    }
    Obj *io = iv.u.o;
    Prop *hit = NULL;
    for (Prop *pr = io->props; pr; pr = pr->next) {
        if (!pr->key || pr->key[0] != '#') continue;
        if (!strcmp(pr->key, spec)) { hit = pr; break; }
    }
    char *starval = NULL;
    const char *best_key = NULL;
    size_t best_pre = 0;
    if (!hit) {
        for (Prop *pr = io->props; pr; pr = pr->next) {
            if (!pr->key || pr->key[0] != '#') continue;
            const char *star = strchr(pr->key, '*');
            if (!star || strchr(star + 1, '*')) continue;
            size_t pre = (size_t)(star - pr->key), suf = strlen(star + 1);
            if (strlen(spec) < pre + suf) continue;
            if (strncmp(spec, pr->key, pre) != 0) continue;
            if (strcmp(spec + strlen(spec) - suf, star + 1) != 0) continue;
            if (!best_key || pre > best_pre) {
                free(starval); starval = NULL;
                size_t sl = strlen(spec) - pre - suf;
                starval = (char *)xmalloc(sl + 1);
                memcpy(starval, spec + pre, sl); starval[sl] = 0;
                best_key = pr->key; best_pre = pre;
            }
        }
    }
    const char *key = hit ? hit->key : best_key;
    if (!key) {
        free(starval);
        char msg[900];
        snprintf(msg, sizeof(msg), "Package import specifier \"%s\" is not defined in package %s imported from %s", spec, pkgfile, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_PACKAGE_IMPORT_NOT_DEFINED", msg);
        return NULL;
    }
    Value tv = get_property(vm, v_obj(io), key);
    if (vm_stopped(vm)) { free(starval); return NULL; }
    char *target = mod_export_target_pick(vm, tv, starval, 0);
    free(starval);
    if (!target || !*target) {
        free(target);
        char msg[900];
        snprintf(msg, sizeof(msg), "Package import specifier \"%s\" is not defined in package %s imported from %s", spec, pkgfile, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_PACKAGE_IMPORT_NOT_DEFINED", msg);
        return NULL;
    }
    if (target[0] == '.' && target[1] == '/') {
        char cand[PATH_MAX];
        snprintf(cand, sizeof(cand), "%s/%s", scope_dir, target + 2);
        free(target);
        if (mod_resolve_candidate(vm, cand, out, 1, 0)) return out;
        char msg[800];
        snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", cand, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
        return NULL;
    }
    if (target[0] == '/' || (target[0] == '.' && target[1] == '.')) {
        char msg[900];
        snprintf(msg, sizeof(msg), "Invalid package target \"%s\" for import \"%s\" imported from %s", target, spec, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_INVALID_PACKAGE_TARGET", msg);
        free(target);
        return NULL;
    }
    /* External package target: resolve relative to the package scope. */
    char *rp = mod_resolve_bare(vm, target, has_scope ? pkgfile : base_path, out, err, errn, errcode, ecn);
    free(target);
    return rp;
}
static char *mod_resolve_spec(VM *vm, const char *spec, const char *base_path, char out[PATH_MAX], char suffix[1024], char *err, size_t errn, char *errcode, size_t ecn) {
    if (suffix) suffix[0] = 0;
    if (err && errn) err[0] = 0;
    if (errcode && ecn) errcode[0] = 0;
    if (!spec || !*spec) return NULL;
    const char *base_show = base_path ? base_path : ".";
    char pathpart[PATH_MAX];
    char local_suffix[1024];
    mod_split_suffix(spec, pathpart, sizeof(pathpart), local_suffix, sizeof(local_suffix));
    if (suffix) snprintf(suffix, 1024, "%s", local_suffix);
    char decoded[PATH_MAX];
    snprintf(decoded, sizeof(decoded), "%s", pathpart);
    int is_file_url = 0;
    if (!strncmp(decoded, "file://", 7)) { memmove(decoded, decoded + 7, strlen(decoded + 7) + 1); mod_url_decode_inplace(decoded); is_file_url = 1; }
    if (is_file_url || decoded[0] == '/') {
        if (mod_resolve_candidate(vm, decoded, out, 1, 0)) return out;
        char msg[800];
        snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", decoded, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
        return NULL;
    }
    if (base_path && !strncmp(base_path, "data:", 5)) {
        char msg[900];
        snprintf(msg, sizeof(msg), "Failed to resolve module specifier \"%s\" from \"%s\": Invalid relative URL or base scheme is not hierarchical.", spec, base_path);
        mod_err_set(err, errn, errcode, ecn, "ERR_UNSUPPORTED_RESOLVE_REQUEST", msg);
        return NULL;
    }
    if (decoded[0] == '.' && (decoded[1] == 0 || decoded[1] == '/' || (decoded[1] == '.' && (decoded[2] == 0 || decoded[2] == '/')))) {
        char *dir = mod_path_dirname(base_path ? base_path : ".");
        char cand[PATH_MAX];
        snprintf(cand, sizeof(cand), "%s/%s", dir, decoded);
        free(dir);
        if (mod_resolve_candidate(vm, cand, out, 1, 0)) return out;
        char msg[800];
        snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", cand, base_show);
        mod_err_set(err, errn, errcode, ecn, "ERR_MODULE_NOT_FOUND", msg);
        return NULL;
    }
    if (decoded[0] == '#') return mod_resolve_imports(vm, decoded, base_path, out, err, errn, errcode, ecn, 0);
    if (!strchr(decoded, ':')) return mod_resolve_bare(vm, decoded, base_path, out, err, errn, errcode, ecn);
    {
        char msg[800];
        snprintf(msg, sizeof(msg), "Only URLs with a scheme in: file, data, and node are supported by the default ESM loader. Received protocol '%s:'", decoded);
        mod_err_set(err, errn, errcode, ecn, "ERR_UNSUPPORTED_ESM_URL_SCHEME", msg);
    }
    return NULL;
}

static Value mod_ns_from_record(VM *vm, Obj *rec) {
    (void)vm;
    return rec ? rec->helper_items : v_undef();
}

/* Forward declarations for recursive evaluation and attribute-aware loading. */
static Value module_load_spec(VM *vm, const char *spec, const char *base_path);
static Value module_load_spec_ex(VM *vm, const char *spec, const char *base_path, const char *attr_type);
static Value module_load_spec_full(VM *vm, const char *spec, const char *base_path, const char *attr_type,
                                   const char *bad_key, const char *bad_val);
static Value mod_cjs_load(VM *vm, const char *filename, Obj *parent, int is_main);
static Obj *mod_cjs_cache_lookup(VM *vm, const char *filename);
static Value mod_cjs_namespace(VM *vm, Obj *mod);
static void module_run_cjs_main(VM *vm, const char *abs);
static void mod_decl_attrs(Node *decl, char **atype, char **bad_key, char **bad_val) {
    *atype = NULL; *bad_key = NULL; *bad_val = NULL;
    if (!decl) return;
    if (decl->raw.len > 0) {
        for (int i = 0; i < decl->raw.len; i++) {
            Node *a = decl->raw.items[i];
            if (!a || !a->label) continue;
            if (!strcmp(a->label, "type")) {
                free(*atype);
                *atype = xstrdup(a->str ? a->str : "");
            } else if (!*bad_key && !*bad_val) {
                *bad_key = xstrdup(a->label);
                *bad_val = xstrdup(a->str ? a->str : "");
            }
        }
        return;
    }
    const char *t = (decl->b && decl->b->kind == N_STR && decl->b->str && decl->b->str[0]) ? decl->b->str : NULL;
    if (t) *atype = xstrdup(t);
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
static void mod_throw_mod_err(VM *vm, const char *code, const char *msg);
static Value module_meta_resolve(VM *vm, Obj *rec, Value spec) {
    char *sp = value_to_cstring(vm, spec);
    if (!sp) sp = xstrdup("");
    Value out = v_undef();
    char base[PATH_MAX];
    int have_base = 0;
    if (rec) {
        Value pv = get_property(vm, v_obj(rec), "__path");
        if (pv.t == V_STR && pv.u.s) { snprintf(base, sizeof(base), "%s", pv.u.s); have_base = 1; }
    }
    if (!have_base && vm->entry_dir) {
        size_t bl = strlen(vm->entry_dir) + 3;
        if (bl < sizeof(base)) { snprintf(base, sizeof(base), "%s/_", vm->entry_dir); have_base = 1; }
    }
    if (have_base && !strncmp(base, "data:", 5) && sp[0] != '/' && !strchr(sp, ':')) {
        char msg[1000];
        snprintf(msg, sizeof(msg), "Failed to resolve module specifier \"%s\" from \"%s\": Invalid relative URL or base scheme is not hierarchical.", sp, base);
        mod_throw_mod_err(vm, "ERR_UNSUPPORTED_RESOLVE_REQUEST", msg);
        free(sp);
        return v_undef();
    }
    if (!strncmp(sp, "file://", 7)) {
        char pathpart[PATH_MAX], suffix[1024];
        mod_split_suffix(sp + 7, pathpart, sizeof(pathpart), suffix, sizeof(suffix));
        mod_url_decode_inplace(pathpart);
        char *np = mod_normalize_abs(pathpart);
        char *enc = mod_url_encode_path(np);
        size_t bl = strlen(enc) + strlen(suffix) + 8;
        char *u = (char *)xmalloc(bl);
        snprintf(u, bl, "file://%s%s", enc, suffix);
        out = v_str(u);
        free(u); free(enc); free(np);
    } else if (!strncmp(sp, "file:", 5)) {
        /* non-file scheme fallback */
        out = v_str(sp);
    } else if (sp[0] == '.' || sp[0] == '/') {
        char pathpart[PATH_MAX], suffix[1024];
        mod_split_suffix(sp, pathpart, sizeof(pathpart), suffix, sizeof(suffix));
        int is_abs = pathpart[0] == '/';
        char *joined = NULL;
        if (is_abs) joined = xstrdup(pathpart);
        else {
            char *dir = mod_path_dirname(have_base ? base : ".");
            size_t jl = strlen(dir) + strlen(pathpart) + 2;
            joined = (char *)xmalloc(jl);
            snprintf(joined, jl, "%s/%s", dir, pathpart);
            free(dir);
        }
        char *np = mod_normalize_abs(joined);
        char *enc = mod_url_encode_path(np);
        size_t bl = strlen(enc) + strlen(suffix) + 8;
        char *u = (char *)xmalloc(bl);
        snprintf(u, bl, "file://%s%s", enc, suffix);
        out = v_str(u);
        free(u); free(enc); free(np); free(joined);
    } else if (strchr(sp, ':')) {
        out = v_str(sp);
    } else {
        /* bare package specifier: resolve package if visible */
        char resolved[PATH_MAX], suffix[1024], rerr[1024], rcode[64];
        char *rp = mod_resolve_spec(vm, sp, have_base ? base : NULL, resolved, suffix, rerr, sizeof(rerr), rcode, sizeof(rcode));
        if (rp) {
            char *enc = mod_url_encode_path(rp);
            size_t bl = strlen(enc) + strlen(suffix) + 8;
            char *u = (char *)xmalloc(bl);
            snprintf(u, bl, "file://%s%s", enc, suffix);
            out = v_str(u);
            free(u); free(enc);
        } else {
            char msg[1000];
            if (rerr[0]) snprintf(msg, sizeof(msg), "%s", rerr);
            else snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", sp, have_base ? base : ".");
            mod_throw_mod_err(vm, rcode[0] ? rcode : "ERR_MODULE_NOT_FOUND", msg);
            out = v_undef();
        }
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
    return module_load_spec_full(vm, spec, base_path, attr_type, NULL, NULL);
}
static void mod_throw_mod_err(VM *vm, const char *code, const char *msg) {
    if (code && !strcmp(code, "ERR_UNSUPPORTED_RESOLVE_REQUEST")) vm_throw_type(vm, msg);
    else vm_throw_named(vm, "Error", msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o && code)
        obj_set(vm->thrown.u.o, "code", v_str(code));
}
static void mod_cjs_throw(VM *vm, const char *name, const char *code, const char *msg) {
    vm_throw_named(vm, name, msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o && code)
        obj_set(vm->thrown.u.o, "code", v_str(code));
}
static int mod_ast_has_esm(Node *n, int in_func) {
    if (!n) return 0;
    if (n->kind == N_IMPORT_DECL || n->kind == N_EXPORT_DECL || n->kind == N_IMPORT_META) return 1;
    if (n->kind == N_UNARY && n->op == OP_AWAIT && !in_func) return 1;
    int nf = in_func || n->kind == N_FUNC;
    if (mod_ast_has_esm(n->a, nf) || mod_ast_has_esm(n->b, nf) || mod_ast_has_esm(n->c, nf) || mod_ast_has_esm(n->d, nf)) return 1;
    for (int i = 0; i < n->list.len; i++) if (mod_ast_has_esm(n->list.items[i], nf)) return 1;
    for (int i = 0; i < n->raw.len; i++) if (mod_ast_has_esm(n->raw.items[i], nf)) return 1;
    return 0;
}
static int mod_source_looks_esm(const char *src) {
    if (!src) return 0;
    Parser p;
    memset(&p, 0, sizeof(p));
    p.src = src;
    p.is_module = 1;
    Node *prog = parse_program(&p);
    if (p.failed || !prog) return 0;
    return mod_ast_has_esm(prog, 0);
}
/* 0 = ESM, 1 = CommonJS, 2 = JSON; optionally returns source already read for ambiguous .js. */
static int mod_file_format(VM *vm, const char *path, char **out_src) {
    if (out_src) *out_src = NULL;
    if (!path) return 0;
    size_t n = strlen(path);
    if (n >= 5 && !strcmp(path + n - 5, ".json")) return 2;
    if (n >= 4 && !strcmp(path + n - 4, ".cjs")) return 1;
    if (n >= 4 && !strcmp(path + n - 4, ".mjs")) return 0;
    if (n >= 3 && !strcmp(path + n - 3, ".js")) {
        char scope_dir[PATH_MAX], pkgfile[PATH_MAX];
        Obj *pkg = NULL;
        if (mod_find_pkg_scope(vm, path, scope_dir, pkgfile, &pkg) && pkg) {
            Value tv = get_property(vm, v_obj(pkg), "type");
            if (vm_stopped(vm)) return 0;
            if (tv.t == V_STR && tv.u.s) {
                if (!strcmp(tv.u.s, "module")) return 0;
                if (!strcmp(tv.u.s, "commonjs")) return 1;
            }
        }
        char *src = read_file(path);
        if (out_src) *out_src = src;
        if (!src) return 1;
        return mod_source_looks_esm(src) ? 0 : 1;
    }
    return 0;
}
static Obj *mod_cjs_cache_get(VM *vm, int create) {
    if (!vm->module_cache) {
        if (!create) return NULL;
        vm->module_cache = obj_new(OBJ_OBJECT);
        vm->module_cache->proto = NULL;
        vm->module_cache->proto_is_null_explicit = 1;
    }
    Value cv = get_property(vm, v_obj(vm->module_cache), "\001cjs_cache");
    if (cv.t == V_OBJ && cv.u.o) return cv.u.o;
    if (!create) return NULL;
    Obj *c = obj_new(OBJ_OBJECT);
    obj_set(vm->module_cache, "\001cjs_cache", v_obj(c));
    return c;
}
static Obj *mod_cjs_cache_lookup(VM *vm, const char *filename) {
    Obj *c = mod_cjs_cache_get(vm, 0);
    if (!c) return NULL;
    Value v = get_property(vm, v_obj(c), filename);
    return (v.t == V_OBJ) ? v.u.o : NULL;
}
static Value mod_cjs_main_get(VM *vm) {
    if (!vm->module_cache) return v_undef();
    return get_property(vm, v_obj(vm->module_cache), "\001cjs_main");
}
static void mod_cjs_main_set(VM *vm, Obj *mod) {
    mod_cjs_cache_get(vm, 1);
    obj_set(vm->module_cache, "\001cjs_main", v_obj(mod));
}
static int mod_cjs_try_file(const char *cand, char out[PATH_MAX]) {
    if (!cand || !*cand) return 0;
    if (!mod_is_file(cand)) return 0;
    return realpath(cand, out) != NULL;
}
static int mod_cjs_resolve_file(VM *vm, const char *candidate, char out[PATH_MAX], int depth) {
    if (!candidate || !*candidate || depth > 12) return 0;
    if (mod_cjs_try_file(candidate, out)) return 1;
    static const char *exts[] = { ".js", ".json", ".cjs", ".mjs", NULL };
    char tryp[PATH_MAX];
    for (int i = 0; exts[i]; i++) {
        if (snprintf(tryp, sizeof(tryp), "%s%s", candidate, exts[i]) >= (int)sizeof(tryp)) continue;
        if (mod_cjs_try_file(tryp, out)) return 1;
    }
    if (mod_is_dir(candidate)) {
        Obj *pkg = NULL;
        if (mod_pkg_load(vm, candidate, &pkg) && pkg) {
            Value mv = get_property(vm, v_obj(pkg), "main");
            if (vm_stopped(vm)) return 0;
            if (mv.t == V_STR && mv.u.s && *mv.u.s) {
                char mp[PATH_MAX];
                if (snprintf(mp, sizeof(mp), "%s/%s", candidate, mv.u.s) < (int)sizeof(mp)) {
                    if (mod_cjs_resolve_file(vm, mp, out, depth + 1)) return 1;
                }
            }
        }
        static const char *idxs[] = { "index.js", "index.json", "index.cjs", "index.mjs", NULL };
        char ip[PATH_MAX];
        for (int i = 0; idxs[i]; i++) {
            if (snprintf(ip, sizeof(ip), "%s/%s", candidate, idxs[i]) >= (int)sizeof(ip)) continue;
            if (mod_cjs_try_file(ip, out)) return 1;
        }
    }
    return 0;
}
static int mod_cjs_resolve(VM *vm, const char *spec, const char *from_file, char out[PATH_MAX],
                           char *err, size_t errn, char *errcode, size_t ecn) {
    if (err && errn) err[0] = 0;
    if (errcode && ecn) errcode[0] = 0;
    if (!spec || !*spec) {
        mod_err_set(err, errn, errcode, ecn, "ERR_INVALID_ARG_VALUE", "The \"id\" argument must be a non-empty string");
        return 0;
    }
    char pathpart[PATH_MAX], suffix[1024];
    mod_split_suffix(spec, pathpart, sizeof(pathpart), suffix, sizeof(suffix));
    char decoded[PATH_MAX];
    snprintf(decoded, sizeof(decoded), "%s", pathpart);
    if (!strncmp(decoded, "file://", 7)) {
        memmove(decoded, decoded + 7, strlen(decoded + 7) + 1);
        mod_url_decode_inplace(decoded);
    }
    const char *base_show = from_file ? from_file : ".";
    if (decoded[0] == '/') {
        if (mod_cjs_resolve_file(vm, decoded, out, 0)) return 1;
        char msg[900];
        snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", decoded, base_show);
        mod_err_set(err, errn, errcode, ecn, "MODULE_NOT_FOUND", msg);
        return 0;
    }
    if (decoded[0] == '.' && (decoded[1] == 0 || decoded[1] == '/' ||
        (decoded[1] == '.' && (decoded[2] == 0 || decoded[2] == '/')))) {
        char *dir = mod_path_dirname(from_file ? from_file : ".");
        char cand[PATH_MAX];
        snprintf(cand, sizeof(cand), "%s/%s", dir, decoded);
        free(dir);
        if (mod_cjs_resolve_file(vm, cand, out, 0)) return 1;
        char msg[900];
        snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", decoded, base_show);
        mod_err_set(err, errn, errcode, ecn, "MODULE_NOT_FOUND", msg);
        return 0;
    }
    mod_condition_mode = 1;
    int ok = 0;
    if (decoded[0] == '#') {
        char *rp = mod_resolve_imports(vm, decoded, from_file, out, err, errn, errcode, ecn, 0);
        ok = rp != NULL;
    } else if (!strchr(decoded, ':')) {
        char *rp = mod_resolve_bare(vm, decoded, from_file, out, err, errn, errcode, ecn);
        ok = rp != NULL;
    } else {
        mod_err_set(err, errn, errcode, ecn, "ERR_UNSUPPORTED_ESM_URL_SCHEME",
                    "Only URLs with a scheme in: file, data, and node are supported by the default loader");
    }
    mod_condition_mode = 0;
    if (!ok && errcode && ecn && !strcmp(errcode, "ERR_MODULE_NOT_FOUND")) {
        char msg[1200];
        snprintf(msg, sizeof(msg), "Cannot find module '%s'\nRequire stack:\n- %s", decoded, base_show);
        mod_err_set(err, errn, errcode, ecn, "MODULE_NOT_FOUND", msg);
    }
    return ok;
}
static void mod_cjs_throw_require(VM *vm, const char *spec, const char *from, const char *err, const char *code) {
    char msg[1500];
    if (code && code[0] && strcmp(code, "MODULE_NOT_FOUND") != 0)
        snprintf(msg, sizeof(msg), "%s", (err && err[0]) ? err : "Cannot find module");
    else
        snprintf(msg, sizeof(msg), "Cannot find module '%s'\nRequire stack:\n- %s", spec ? spec : "", from ? from : ".");
    mod_cjs_throw(vm, "Error", (code && code[0]) ? code : "MODULE_NOT_FOUND", msg);
}
static Value module_load_spec_full(VM *vm, const char *spec, const char *base_path, const char *attr_type,
                                   const char *bad_key, const char *bad_val) {
    char resolved[PATH_MAX];
    char suffix[1024];
    char rerr[1024], rcode[64];
    char *fallback_base = NULL;
    if (!base_path && vm && vm->entry_dir) {
        size_t bl = strlen(vm->entry_dir) + 3;
        fallback_base = xmalloc(bl);
        snprintf(fallback_base, bl, "%s/_", vm->entry_dir);
        base_path = fallback_base;
    }
    int data_mode = spec && !strncmp(spec, "data:", 5);
    char *data_src = NULL;
    char *data_media = NULL;
    int data_json = 0;
    int resolved_ok = 0;
    char *early_src = NULL;
    if (data_mode) {
        if (strlen(spec) >= 15000) {
            free(fallback_base);
            vm_throw_named(vm, "RangeError", "data URL module is too long");
            return v_undef();
        }
        int dp = mod_data_url_parse(spec, &data_media, &data_src, &data_json);
        if (dp == -1) {
            free(fallback_base);
            vm_throw_type(vm, "Invalid URL");
            if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "code", v_str("ERR_INVALID_URL"));
            return v_undef();
        }
        if (dp == -2) {
            free(fallback_base);
            char msg[900];
            snprintf(msg, sizeof(msg), "Unknown module format: %s for URL %s", data_media ? data_media : "null", spec);
            vm_throw_named(vm, "RangeError", msg);
            if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "code", v_str("ERR_UNKNOWN_MODULE_FORMAT"));
            free(data_media);
            return v_undef();
        }
        snprintf(resolved, sizeof(resolved), "%s", spec);
        suffix[0] = 0;
        resolved_ok = 1;
    } else {
        resolved_ok = mod_resolve_spec(vm, spec, base_path, resolved, suffix, rerr, sizeof(rerr), rcode, sizeof(rcode)) != NULL;
        if (!resolved_ok) {
            char msg[1000];
            if (rerr[0]) snprintf(msg, sizeof(msg), "%s", rerr);
            else snprintf(msg, sizeof(msg), "Cannot find module '%s' imported from %s", spec ? spec : "", base_path ? base_path : ".");
            mod_throw_mod_err(vm, rcode[0] ? rcode : "ERR_MODULE_NOT_FOUND", msg);
        }
    }
    free(fallback_base);
    if (vm_stopped(vm)) { free(data_src); free(data_media); return v_undef(); }
    if (!resolved_ok) { free(data_src); free(data_media); return v_undef(); }
    if (bad_key) {
        char msg[800];
        if (data_mode)
            snprintf(msg, sizeof(msg), "Import attribute \"%s\" with value \"%s\" is not supported in %s",
                     bad_key, bad_val ? bad_val : "", resolved);
        else
            snprintf(msg, sizeof(msg), "Import attribute \"%s\" with value \"%s\" is not supported in file://%s",
                     bad_key, bad_val ? bad_val : "", resolved);
        vm_throw_type(vm, msg);
        free(data_src); free(data_media);
        return v_undef();
    }
    size_t rl = strlen(resolved);
    int is_json_path = data_mode ? data_json : (rl >= 5 && !strcmp(resolved + rl - 5, ".json"));
    if (attr_type && strcmp(attr_type, "json") != 0) {
        mod_throw_attr_unsupported(vm, attr_type, resolved);
        free(data_src); free(data_media);
        return v_undef();
    }
    int json_mode = attr_type && !strcmp(attr_type, "json");
    if (is_json_path && !json_mode) {
        char msg[800];
        if (data_mode) {
            snprintf(msg, sizeof(msg), "Module \"%s\" needs an import attribute of \"type: json\"", resolved);
            vm_throw_type(vm, msg);
            if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "code", v_str("ERR_IMPORT_ATTRIBUTE_MISSING"));
        } else {
            snprintf(msg, sizeof(msg), "Module \"file://%s\" needs an import attribute of type \"json\"", resolved);
            vm_throw_type(vm, msg);
        }
        free(data_src); free(data_media);
        return v_undef();
    }
    if (json_mode && !is_json_path) {
        char msg[800];
        if (data_mode) snprintf(msg, sizeof(msg), "Module \"%s\" is not of type \"json\" and cannot be imported with this type", resolved);
        else snprintf(msg, sizeof(msg), "Module \"file://%s\" is not of type \"json\" and cannot be imported with this type", resolved);
        vm_throw_type(vm, msg);
        if (vm->thrown.t == V_OBJ && vm->thrown.u.o)
            obj_set(vm->thrown.u.o, "code", v_str("ERR_IMPORT_ATTRIBUTE_TYPE_INCOMPATIBLE"));
        free(data_src); free(data_media);
        return v_undef();
    }
    if (!data_mode && !json_mode) {
        int fmt = mod_file_format(vm, resolved, &early_src);
        if (fmt == 1) {
            free(data_media);
            Value exp = mod_cjs_load(vm, resolved, NULL, 0);
            if (vm_stopped(vm)) { free(early_src); return v_undef(); }
            Obj *mobj = mod_cjs_cache_lookup(vm, resolved);
            Value ns = mobj ? mod_cjs_namespace(vm, mobj) : exp;
            free(early_src);
            return ns;
        }
    }
    char cache_key[PATH_MAX + 4400];
    if (data_mode) {
        if (json_mode) snprintf(cache_key, sizeof(cache_key), "data\001json%s", resolved);
        else snprintf(cache_key, sizeof(cache_key), "data\001js%s", resolved);
    } else if (json_mode) snprintf(cache_key, sizeof(cache_key), "%s\001json%s", resolved, suffix);
    else snprintf(cache_key, sizeof(cache_key), "%s\001js%s", resolved, suffix);
    free(data_media);
    if (!vm->module_cache) {
        vm->module_cache = obj_new(OBJ_OBJECT);
        vm->module_cache->proto = NULL;
        vm->module_cache->proto_is_null_explicit = 1;
    }
    Value cached = get_property(vm, v_obj(vm->module_cache), cache_key);
    if (cached.t == V_OBJ && cached.u.o) {
        Obj *rec = cached.u.o;
        int st = mod_state_get(vm, rec);
        if (st == 2 || st == 1) { free(early_src); return mod_ns_from_record(vm, rec); }
        if (st < 0) {
            Value ev = get_property(vm, v_obj(rec), "__err");
            char *es = value_to_cstring(vm, ev);
            vm_throw_named(vm, "SyntaxError", (es && *es) ? es : "module parse error");
            free(es);
            free(early_src);
            return v_undef();
        }
    }
    char *src = data_mode ? data_src : (early_src ? early_src : read_file(resolved));
    early_src = NULL;
    if (!src) {
        char msg[512];
        snprintf(msg, sizeof(msg), "Cannot read module '%s'", resolved);
        vm_throw_named(vm, "Error", msg);
        return v_undef();
    }
    Obj *rec = obj_new(OBJ_OBJECT);
    obj_set(rec, "__path", v_str(resolved));
    if (suffix[0]) obj_set(rec, "__suffix", v_str(suffix));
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
            char *atype = NULL, *badk = NULL, *badv = NULL;
            mod_decl_attrs(st, &atype, &badk, &badv);
            Value tns = module_load_spec_full(vm, st->str, resolved, atype, badk, badv);
            free(atype); free(badk); free(badv);
            if (vm_stopped(vm)) break;
            for (int j = 0; j < st->list.len && !vm_stopped(vm); j++)
                mod_bind_import(vm, env, tns, st->list.items[j], st->str);
            continue;
        }
        if (st->kind == N_EXPORT_DECL && (st->flags & 1) && st->str) {
            char *atype = NULL, *badk = NULL, *badv = NULL;
            mod_decl_attrs(st, &atype, &badk, &badv);
            Value tns = module_load_spec_full(vm, st->str, resolved, atype, badk, badv);
            free(atype); free(badk); free(badv);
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

static Obj *mod_cjs_new_module(VM *vm, const char *filename, Obj *parent, Obj **out_exports) {
    Obj *exports = obj_new(OBJ_OBJECT);
    Obj *mod = obj_new(OBJ_OBJECT);
    obj_set(mod, "id", v_str(filename));
    char *dir = mod_path_dirname(filename);
    obj_set(mod, "path", v_str(dir));
    obj_set(mod, "exports", v_obj(exports));
    obj_set(mod, "filename", v_str(filename));
    obj_set(mod, "loaded", v_bool(0));
    obj_set(mod, "children", v_obj(obj_new(OBJ_ARRAY)));
    Obj *paths = obj_new(OBJ_ARRAY);
    char cur[PATH_MAX];
    snprintf(cur, sizeof(cur), "%s", dir ? dir : ".");
    for (int hops = 0; hops < 64; hops++) {
        char nm[PATH_MAX];
        if (snprintf(nm, sizeof(nm), "%s/node_modules", cur) < (int)sizeof(nm))
            array_push_raw(paths, v_str(nm));
        if (!strcmp(cur, "/") || !strcmp(cur, ".")) break;
        char *par = mod_path_dirname(cur);
        if (!par || !strcmp(par, cur)) { free(par); break; }
        snprintf(cur, sizeof(cur), "%s", par);
        free(par);
    }
    obj_set(mod, "paths", v_obj(paths));
    if (parent) {
        obj_set(mod, "parent", v_obj(parent));
        Value chv = get_property(vm, v_obj(parent), "children");
        if (chv.t == V_OBJ && chv.u.o) array_push_raw(chv.u.o, v_obj(mod));
    } else {
        obj_set(mod, "parent", v_null());
    }
    obj_set(mod, "isPreloading", v_bool(0));
    Obj *cache = mod_cjs_cache_get(vm, 1);
    obj_set(cache, filename, v_obj(mod));
    free(dir);
    if (out_exports) *out_exports = exports;
    return mod;
}
static Value mod_cjs_make_require(VM *vm, Obj *mod) {
    Value rfv = make_native_value(B_CJS_REQUIRE, "require");
    Obj *rf = rfv.u.o;
    rf->helper_items = v_obj(mod);
    Obj *cache = mod_cjs_cache_get(vm, 1);
    obj_set(rf, "cache", v_obj(cache));
    obj_set(rf, "main", mod_cjs_main_get(vm));
    Value resv = make_native_value(B_CJS_REQUIRE_RESOLVE, "resolve");
    resv.u.o->helper_items = v_obj(mod);
    obj_set(rf, "resolve", resv);
    obj_set(mod, "require", rfv);
    return rfv;
}
static const char *mod_cjs_strip_shebang(const char *src, char **owned) {
    *owned = NULL;
    if (src && src[0] == '#' && src[1] == '!') {
        size_t n = strlen(src);
        char *s = xmalloc(n + 1);
        memcpy(s, src, n + 1);
        for (size_t i = 0; i < n && s[i] != '\n' && s[i] != '\r'; i++) s[i] = ' ';
        *owned = s;
        return s;
    }
    return src;
}
static Value mod_cjs_load(VM *vm, const char *filename, Obj *parent, int is_main) {
    Obj *cache = mod_cjs_cache_get(vm, 1);
    Value cachedv = get_property(vm, v_obj(cache), filename);
    if (cachedv.t == V_OBJ && cachedv.u.o) return get_property(vm, cachedv, "exports");
    char *det_src = NULL;
    int fmt = mod_file_format(vm, filename, &det_src);
    if (vm_stopped(vm)) { free(det_src); return v_undef(); }
    if (fmt == 0) {
        free(det_src);
        Obj *exports = NULL;
        Obj *mod = mod_cjs_new_module(vm, filename, parent, &exports);
        if (is_main) mod_cjs_main_set(vm, mod);
        mod_cjs_make_require(vm, mod);
        Value ns = module_load_spec_full(vm, filename, filename, NULL, NULL, NULL);
        if (vm_stopped(vm)) {
            delete_property_value(vm, v_obj(cache), filename);
            return v_undef();
        }
        obj_set(mod, "exports", ns);
        obj_set(mod, "loaded", v_bool(1));
        return ns;
    }
    if (fmt == 2) {
        char *src = read_file(filename);
        if (!src) {
            mod_cjs_throw(vm, "Error", "MODULE_NOT_FOUND", "Cannot find module");
            return v_undef();
        }
        Obj *exports = NULL;
        Obj *mod = mod_cjs_new_module(vm, filename, parent, &exports);
        if (is_main) mod_cjs_main_set(vm, mod);
        mod_cjs_make_require(vm, mod);
        int ok = 0;
        Value jv = json_parse_cstr(vm, src, &ok);
        free(src);
        if (!ok || vm_stopped(vm)) {
            delete_property_value(vm, v_obj(cache), filename);
            if (!vm_stopped(vm)) {
                char msg[1200];
                snprintf(msg, sizeof(msg), "Unexpected token in JSON in %s", filename);
                mod_cjs_throw(vm, "SyntaxError", NULL, msg);
            }
            return v_undef();
        }
        obj_set(mod, "exports", jv);
        obj_set(mod, "loaded", v_bool(1));
        return jv;
    }
    /* CommonJS */
    char *src = det_src ? det_src : read_file(filename);
    if (!src) {
        mod_cjs_throw(vm, "Error", "MODULE_NOT_FOUND", "Cannot find module");
        return v_undef();
    }
    Obj *exports = NULL;
    Obj *mod = mod_cjs_new_module(vm, filename, parent, &exports);
    if (is_main) mod_cjs_main_set(vm, mod);
    Value reqv = mod_cjs_make_require(vm, mod);
    char *owned = NULL;
    const char *body = mod_cjs_strip_shebang(src, &owned);
    const char *pre = "(function (exports, require, module, __filename, __dirname) {\n";
    const char *post = "\n})";
    size_t blen = strlen(body);
    size_t wlen = strlen(pre) + blen + strlen(post) + 1;
    char *wrapped = xmalloc(wlen);
    snprintf(wrapped, wlen, "%s%s%s", pre, body, post);
    Parser p;
    memset(&p, 0, sizeof(p));
    p.src = wrapped;
    p.is_module = 0;
    Node *prog = parse_program(&p);
    if (p.failed) {
        delete_property_value(vm, v_obj(cache), filename);
        char msg[1200];
        snprintf(msg, sizeof(msg), "%s in %s", p.err[0] ? p.err : "SyntaxError", filename);
        mod_cjs_throw(vm, "SyntaxError", NULL, msg);
        free(wrapped); free(owned);
        return v_undef();
    }
    Env *env = env_new(vm->global);
    Obj *prec = obj_new(OBJ_OBJECT);
    obj_set(prec, "__path", v_str(filename));
    env_define(env, "@module", v_obj(prec));
    Value fnv = eval_stmt(vm, env, prog);
    if (vm_stopped(vm)) {
        delete_property_value(vm, v_obj(cache), filename);
        free(wrapped); free(owned);
        return v_undef();
    }
    if (fnv.t != V_OBJ || !fnv.u.o || (fnv.u.o->type != OBJ_FUNC && fnv.u.o->type != OBJ_NATIVE)) {
        delete_property_value(vm, v_obj(cache), filename);
        mod_cjs_throw(vm, "TypeError", NULL, "CommonJS wrapper is not a function");
        free(wrapped); free(owned);
        return v_undef();
    }
    char *wdir = mod_path_dirname(filename);
    Value args[5];
    args[0] = v_obj(exports);
    args[1] = reqv;
    args[2] = v_obj(mod);
    args[3] = v_str(filename);
    args[4] = v_str(wdir ? wdir : ".");
    free(wdir);
    call_value(vm, fnv, v_obj(exports), 5, args);
    free(wrapped); free(owned);
    if (vm_stopped(vm)) {
        delete_property_value(vm, v_obj(cache), filename);
        return v_undef();
    }
    obj_set(mod, "loaded", v_bool(1));
    return get_property(vm, v_obj(mod), "exports");
}
static Value mod_cjs_namespace(VM *vm, Obj *mod) {
    if (!mod) return v_undef();
    Value nv = get_property(vm, v_obj(mod), "\001ns");
    if (nv.t == V_OBJ && nv.u.o) return nv;
    Value ev = get_property(vm, v_obj(mod), "exports");
    if (vm_stopped(vm)) return v_undef();
    Obj *ns = obj_new(OBJ_OBJECT);
    ns->proto = NULL;
    ns->proto_is_null_explicit = 1;
    ns->is_module_namespace = 1;
    obj_define_data(ns, "Symbol.\037toStringTag", v_str("Module"), 0, 0, 0);
    obj_define_data(ns, "default", ev, 0, 1, 0);
    if (ev.t == V_OBJ && ev.u.o) {
        for (Prop *pr = ev.u.o->props; pr; pr = pr->next) {
            if (!pr->key || !pr->enumerable || !*pr->key) continue;
            if (!strcmp(pr->key, "default") || !strncmp(pr->key, "Symbol.", 7)) continue;
            if (obj_find_prop(ns, pr->key)) continue;
            Value pv = pr->accessor ? get_property(vm, ev, pr->key) : pr->val;
            if (vm_stopped(vm)) break;
            obj_define_data(ns, pr->key, pv, 0, 1, 0);
        }
    }
    ns->non_extensible = 1;
    obj_set(mod, "\001ns", v_obj(ns));
    return v_obj(ns);
}
static void module_run_cjs_main(VM *vm, const char *abs) {
    mod_cjs_load(vm, abs, NULL, 1);
}
static Value mod_cjs_require_native(VM *vm, int argc, Value *argv) {
    Obj *fn = vm->active_native;
    Obj *mod = (fn && fn->helper_items.t == V_OBJ) ? fn->helper_items.u.o : NULL;
    if (!mod) {
        vm_throw_type(vm, "require is not available in this context");
        return v_undef();
    }
    if (argc < 1) {
        mod_cjs_throw(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"id\" argument must be of type string. Received undefined");
        return v_undef();
    }
    Value sv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    char *spec = value_to_cstring(vm, sv);
    if (!spec) return v_undef();
    Value fv = get_property(vm, v_obj(mod), "filename");
    char *from = (fv.t == V_STR && fv.u.s) ? xstrdup(fv.u.s) : xstrdup(".");
    char out[PATH_MAX], err[1024], code[64];
    int ok = mod_cjs_resolve(vm, spec, from, out, err, sizeof(err), code, sizeof(code));
    if (!ok || vm_stopped(vm)) {
        if (!vm_stopped(vm)) mod_cjs_throw_require(vm, spec, from, err, code);
        free(spec); free(from);
        return v_undef();
    }
    char *det = NULL;
    int fmt = mod_file_format(vm, out, &det);
    free(det);
    if (vm_stopped(vm)) { free(spec); free(from); return v_undef(); }
    Value result;
    if (fmt == 0) result = module_load_spec_full(vm, out, from, NULL, NULL, NULL);
    else result = mod_cjs_load(vm, out, mod, 0);
    free(spec); free(from);
    return result;
}
static Value mod_cjs_require_resolve_native(VM *vm, int argc, Value *argv) {
    Obj *fn = vm->active_native;
    Obj *mod = (fn && fn->helper_items.t == V_OBJ) ? fn->helper_items.u.o : NULL;
    if (!mod) {
        vm_throw_type(vm, "require.resolve is not available in this context");
        return v_undef();
    }
    if (argc < 1) {
        mod_cjs_throw(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"id\" argument must be of type string. Received undefined");
        return v_undef();
    }
    Value sv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    char *spec = value_to_cstring(vm, sv);
    if (!spec) return v_undef();
    Value fv = get_property(vm, v_obj(mod), "filename");
    char *from = (fv.t == V_STR && fv.u.s) ? xstrdup(fv.u.s) : xstrdup(".");
    char out[PATH_MAX], err[1024], code[64];
    int ok = mod_cjs_resolve(vm, spec, from, out, err, sizeof(err), code, sizeof(code));
    if (!ok || vm_stopped(vm)) {
        if (!vm_stopped(vm)) mod_cjs_throw_require(vm, spec, from, err, code);
        free(spec); free(from);
        return v_undef();
    }
    free(spec); free(from);
    return v_str(out);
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
    Value sv = get_property(vm, v_obj(rec), "__suffix");
    char *suf = (sv.t == V_STR && sv.u.s) ? xstrdup(sv.u.s) : xstrdup("");
    char *url;
    if (path && !strncmp(path, "data:", 5)) {
        size_t n = strlen(path) + strlen(suf ? suf : "") + 2;
        url = xmalloc(n);
        snprintf(url, n, "%s%s", path, suf ? suf : "");
        free(suf);
    } else {
        char *encpath = mod_url_encode_path(path ? path : "");
        size_t n = strlen(encpath) + strlen(suf ? suf : "") + 16;
        url = xmalloc(n);
        snprintf(url, n, "file://%s%s", encpath, suf ? suf : "");
        free(encpath); free(suf);
    }
    obj_set(meta, "url", v_str(url));
    if (path && !strncmp(path, "data:", 5)) {
        obj_set(meta, "dirname", v_undef());
        obj_set(meta, "filename", v_undef());
    } else {
        char *dirp = mod_path_dirname(path ? path : "");
        obj_set(meta, "dirname", v_str(dirp));
        free(dirp);
        obj_set(meta, "filename", v_str(path ? path : ""));
    }
    free(url); free(path);
    Value rv = make_native_value(B_MODULE_RESOLVE, "resolve");
    if (rv.t == V_OBJ && rv.u.o) rv.u.o->helper_items = v_obj(rec);
    obj_set(meta, "resolve", rv);
    obj_set(rec, "__meta", v_obj(meta));
    return v_obj(meta);
}

static Value mod_reject_thrown(VM *vm) {
    Value err = vm->thrown;
    vm->thrown = v_undef();
    vm->throwing = 0;
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 2, err);
    return v_obj(p);
}
static Value mod_reject_type(VM *vm, const char *msg) {
    vm_throw_type(vm, msg);
    return mod_reject_thrown(vm);
}
static Value module_dynamic_import_from_ex(VM *vm, Env *env, Value spec, Value options) {
    char *sp = value_to_cstring(vm, spec);
    if (vm_stopped(vm)) { free(sp); if (vm->throwing) return mod_reject_thrown(vm); return v_undef(); }
    char *atype = NULL, *badk = NULL, *badv = NULL;
    if (options.t != V_UNDEF) {
        if (options.t != V_OBJ || !options.u.o) {
            free(sp);
            return mod_reject_type(vm, "The second argument to import() must be an object");
        }
        Value wv = get_property(vm, options, "with");
        if (vm_stopped(vm)) { free(sp); if (vm->throwing) return mod_reject_thrown(vm); return v_undef(); }
        if (wv.t != V_UNDEF) {
            if (wv.t != V_OBJ || !wv.u.o) {
                free(sp);
                return mod_reject_type(vm, "Import assertions are only supported when the 'with' value is an object");
            }
            Obj *keys = obj_new(OBJ_ARRAY);
            if (!copy_own_keys_collect(vm, wv.u.o, keys)) {
                free(sp);
                if (vm->throwing) return mod_reject_thrown(vm);
                return v_undef();
            }
            for (int i = 0; i < keys->len && !vm_stopped(vm); i++) {
                Value keyv = keys->items[i];
                if (keyv.t == V_OBJ && keyv.u.o && keyv.u.o->type == OBJ_SYMBOL) continue;
                char *key = value_to_cstring(vm, keyv);
                if (!key) { free(sp); if (vm->throwing) return mod_reject_thrown(vm); return v_undef(); }
                if (is_symbol_key(key)) { free(key); continue; }
                int exists = 0, enumerable = 0;
                if (!copy_own_descriptor(vm, wv, keyv, key, &exists, &enumerable)) {
                    free(key); free(sp);
                    if (vm->throwing) return mod_reject_thrown(vm);
                    return v_undef();
                }
                if (!exists || !enumerable) { free(key); continue; }
                Value val = get_property(vm, wv, key);
                if (vm_stopped(vm)) {
                    free(key); free(sp);
                    if (vm->throwing) return mod_reject_thrown(vm);
                    return v_undef();
                }
                if (val.t != V_STR) {
                    free(key); free(sp);
                    if (vm->throwing) return mod_reject_thrown(vm);
                    return mod_reject_type(vm, "Import assertion value must be a string");
                }
                if (!strcmp(key, "type")) {
                    free(atype);
                    atype = xstrdup(val.u.s ? val.u.s : "");
                } else if (!badk) {
                    badk = xstrdup(key);
                    badv = xstrdup(val.u.s ? val.u.s : "");
                }
                free(key);
            }
            if (vm_stopped(vm)) {
                free(atype); free(badk); free(badv); free(sp);
                if (vm->throwing) return mod_reject_thrown(vm);
                return v_undef();
            }
        }
    }
    char *base = NULL;
    Obj *rec = module_record_from_env(vm, env);
    if (vm_stopped(vm)) {
        if (vm->throwing) {
            free(atype); free(badk); free(badv); free(sp);
            return mod_reject_thrown(vm);
        }
        rec = NULL;
    }
    if (rec) {
        Value pv = get_property(vm, v_obj(rec), "__path");
        if (vm_stopped(vm)) {
            free(atype); free(badk); free(badv); free(sp);
            if (vm->throwing) return mod_reject_thrown(vm);
            return v_undef();
        }
        if (pv.t == V_STR && pv.u.s) base = xstrdup(pv.u.s);
    }
    Value ns = module_load_spec_full(vm, sp ? sp : "", base, atype, badk, badv);
    free(atype); free(badk); free(badv); free(base); free(sp);
    if (vm->throwing) return mod_reject_thrown(vm);
    if (vm->failed) return v_undef();
    Obj *p = promise_new(vm);
    promise_settle(vm, p, 1, ns);
    return v_obj(p);
}
