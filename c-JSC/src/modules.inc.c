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
    if (mod_is_node_builtin(sp)) {
        char nb[128];
        if (!strncmp(sp, "node:", 5)) snprintf(nb, sizeof(nb), "%s", sp);
        else snprintf(nb, sizeof(nb), "node:%s", sp);
        free(sp);
        return v_str(nb);
    }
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
    if (spec && mod_is_node_builtin(spec)) { free(fallback_base); return mod_node_builtin_esm(vm, spec); }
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
    if (mod_is_node_builtin(spec)) {
        Value bv = mod_node_builtin_exports(vm, spec);
        free(spec);
        return bv;
    }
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
    if (mod_is_node_builtin(spec)) {
        Value rv = v_str(spec);
        free(spec);
        return rv;
    }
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

/* ===================== Node-compatible core builtins ===================== */
static Value mod_node_builtin_exports(VM *vm, const char *spec);
static int mod_is_node_builtin(const char *spec);
static const char *mod_node_builtin_name(const char *spec);
static Value modfs_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void modfs_augment_module(VM *vm, Obj *f);
static void modfs_augment_promises(VM *vm, Obj *p);
static Value modfs_sync_general(VM *vm, const char *name, int argc, Value *argv);

static Value modn_new_fn(const char *name, double mode) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) fv.u.o->helper_items = v_num(mode);
    return fv;
}
static void modn_def(Obj *o, const char *name, double mode) {
    Value fv = modn_new_fn(name, mode);
    obj_set(o, name, fv);
}
static char *modn_arg(VM *vm, int argc, Value *argv, int i) {
    if (i >= argc) return xstrdup("");
    Value s = value_to_string(vm, argv[i]);
    if (vm_stopped(vm)) return xstrdup("");
    char *c = value_to_cstring(vm, s);
    return c ? c : xstrdup("");
}
static void modn_throw_code(VM *vm, const char *name, const char *code, const char *msg) {
    vm_throw_named(vm, name, msg);
    if (code && vm->thrown.t == V_OBJ && vm->thrown.u.o)
        obj_set(vm->thrown.u.o, "code", v_str(code));
}
static const char *modn_err_code(int e) {
    switch (e) {
        case ENOENT: return "ENOENT"; case EACCES: return "EACCES"; case EEXIST: return "EEXIST";
        case ENOTDIR: return "ENOTDIR"; case EISDIR: return "EISDIR"; case EPERM: return "EPERM";
        case ENOTEMPTY: return "ENOTEMPTY"; case EINVAL: return "EINVAL"; case ENOSPC: return "ENOSPC";
        case EMFILE: return "EMFILE"; case ENAMETOOLONG: return "ENAMETOOLONG"; case EROFS: return "EROFS";
        case EBADF: return "EBADF"; case EAGAIN: return "EAGAIN"; case EBUSY: return "EBUSY";
        case ENODEV: return "ENODEV"; case EPIPE: return "EPIPE"; case EIO: return "EIO"; case ENOSYS: return "ENOSYS";
        default: return "EIO";
    }
}
static void modn_throw_errno(VM *vm, const char *sc, const char *path, int e) {
    const char *code = modn_err_code(e);
    char msg[1500];
    snprintf(msg, sizeof(msg), "%s: %s, %s '%s'", code, strerror(e), sc ? sc : "open", path ? path : "");
    vm_throw_named(vm, "Error", msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        Obj *o = vm->thrown.u.o;
        obj_set(o, "errno", v_num(-e));
        obj_set(o, "code", v_str(code));
        obj_set(o, "syscall", v_str(sc ? sc : "open"));
        if (path) obj_set(o, "path", v_str(path));
    }
}
/* ---------- path ---------- */
static int modn_is_sep(char c, int win) { return c == '/' || (win && c == '\\'); }
static int modn_abs(const char *p, int win) {
    if (!p || !*p) return 0;
    if (modn_is_sep(p[0], win)) return 1;
    if (win && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') return 2;
    return 0;
}
static void modn_path_norm(const char *in, int win, char *out, size_t outn) {
    char sep = win ? '\\' : '/';
    if (!in || !*in) { snprintf(out, outn, "."); return; }
    size_t len = strlen(in);
    char *tmp = xstrdup(in);
    for (size_t i = 0; i < len; i++) if (modn_is_sep(tmp[i], win)) tmp[i] = '/';
    int abs = 0, drive = 0;
    char dc = 0;
    size_t pos = 0;
    if (win && len >= 2 && tmp[1] == ':' && ((tmp[0] >= 'A' && tmp[0] <= 'Z') || (tmp[0] >= 'a' && tmp[0] <= 'z'))) {
        drive = 1; dc = tmp[0]; pos = 2;
        if (tmp[pos] == '/') abs = 1;
    } else if (tmp[0] == '/') { abs = 1; pos = 1; }
    int trailing = len > 1 && tmp[len - 1] == '/';
    const char *stack[512]; int sp = 0;
    char *seg = tmp + pos;
    while (*seg) {
        while (*seg == '/') seg++;
        if (!*seg) break;
        char *start = seg;
        while (*seg && *seg != '/') seg++;
        if (*seg) { *seg = 0; seg++; }
        if (!strcmp(start, ".")) continue;
        if (!strcmp(start, "..")) {
            if (sp > 0 && strcmp(stack[sp - 1], "..") != 0) sp--;
            else if (!abs) stack[sp++] = start;
            continue;
        }
        stack[sp++] = start;
    }
    char buf[PATH_MAX * 2]; size_t bn = 0;
    if (drive) { buf[bn++] = dc; buf[bn++] = ':'; if (abs) buf[bn++] = sep; }
    else if (abs) buf[bn++] = sep;
    for (int i = 0; i < sp; i++) {
        if (i) buf[bn++] = sep;
        size_t sl = strlen(stack[i]);
        if (bn + sl + 3 >= sizeof(buf)) break;
        memcpy(buf + bn, stack[i], sl); bn += sl;
    }
    if (bn == 0) { buf[bn++] = '.'; }
    else if (trailing && buf[bn - 1] != sep && !(drive && bn == 2 && abs)) buf[bn++] = sep;
    buf[bn] = 0;
    snprintf(out, outn, "%s", buf);
    free(tmp);
}
static char *modn_path_join_argv(VM *vm, int argc, Value *argv, int win) {
    char sep = win ? '\\' : '/';
    char acc[PATH_MAX * 2]; acc[0] = 0;
    for (int i = 0; i < argc; i++) {
        char *p = modn_arg(vm, argc, argv, i);
        if (vm_stopped(vm)) { free(p); return xstrdup(""); }
        if (!*p) { free(p); continue; }
        if (acc[0]) {
            size_t al = strlen(acc);
            if (al + 1 < sizeof(acc)) { acc[al] = sep; acc[al + 1] = 0; }
        }
        strncat(acc, p, sizeof(acc) - strlen(acc) - 1);
        free(p);
    }
    char out[PATH_MAX * 2];
    modn_path_norm(acc[0] ? acc : ".", win, out, sizeof(out));
    return xstrdup(out);
}
static char *modn_path_resolve_argv(VM *vm, int argc, Value *argv, int win) {
    char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "/");
    char acc[PATH_MAX * 2]; acc[0] = 0; int hit_abs = 0;
    char sep = win ? '\\' : '/';
    for (int i = argc - 1; i >= 0; i--) {
        char *p = modn_arg(vm, argc, argv, i);
        if (vm_stopped(vm)) { free(p); return xstrdup(""); }
        if (!*p) { free(p); continue; }
        char tmp[PATH_MAX * 2];
        if (acc[0]) snprintf(tmp, sizeof(tmp), "%s%c%s", p, sep, acc);
        else snprintf(tmp, sizeof(tmp), "%s", p);
        snprintf(acc, sizeof(acc), "%s", tmp);
        if (modn_abs(p, win)) { hit_abs = 1; free(p); break; }
        free(p);
    }
    char joined[PATH_MAX * 2];
    if (!hit_abs) { if (acc[0]) snprintf(joined, sizeof(joined), "%s%c%s", cwd, sep, acc); else snprintf(joined, sizeof(joined), "%s", cwd); }
    else snprintf(joined, sizeof(joined), "%s", acc);
    char out[PATH_MAX * 2]; modn_path_norm(joined, win, out, sizeof(out)); return xstrdup(out);
}
static char *modn_path_dirname_s(const char *p, int win) {
    if (!p || !*p) return xstrdup(".");
    char norm[PATH_MAX * 2]; modn_path_norm(p, win, norm, sizeof(norm));
    char sep = win ? '\\' : '/';
    size_t n = strlen(norm);
    while (n > 1 && norm[n - 1] == sep) norm[--n] = 0;
    if (n == 1 && norm[0] == sep) return xstrdup(norm);
    if (win && n == 3 && norm[1] == ':' && norm[2] == sep) return xstrdup(norm);
    char *q = strrchr(norm, sep);
    if (!q) return xstrdup(".");
    if (q == norm) { norm[1] = 0; return xstrdup(norm); }
    *q = 0;
    return xstrdup(norm);
}
static char *modn_path_basename_s(const char *p, const char *ext, int win) {
    if (!p || !*p) return xstrdup("");
    char norm[PATH_MAX * 2]; modn_path_norm(p, win, norm, sizeof(norm));
    char sep = win ? '\\' : '/';
    size_t n = strlen(norm);
    while (n > 1 && norm[n - 1] == sep) norm[--n] = 0;
    char *q = strrchr(norm, sep);
    char *b = q ? q + 1 : norm;
    char *r = xstrdup(b);
    if (ext && *ext) {
        size_t bl = strlen(r), el = strlen(ext);
        if (bl >= el && !strcmp(r + bl - el, ext)) r[bl - el] = 0;
    }
    return r;
}
static char *modn_path_extname_s(const char *p, int win) {
    if (!p || !*p) return xstrdup("");
    char norm[PATH_MAX * 2]; modn_path_norm(p, win, norm, sizeof(norm));
    char sep = win ? '\\' : '/';
    size_t n = strlen(norm);
    while (n > 1 && norm[n - 1] == sep) norm[--n] = 0;
    char *q = strrchr(norm, sep);
    char *b = q ? q + 1 : norm;
    char *dot = strrchr(b, '.');
    if (!dot || dot == b) return xstrdup("");
    return xstrdup(dot);
}
static char *modn_path_relative(const char *from, const char *to, int win) {
    char af[PATH_MAX * 2], at[PATH_MAX * 2];
    modn_path_norm(from, win, af, sizeof(af));
    modn_path_norm(to, win, at, sizeof(at));
    char sep = win ? '\\' : '/';
    if (!strcmp(af, at)) return xstrdup("");
    const char *fp[512], *tp[512]; int fn = 0, tn = 0;
    char *fa = xstrdup(af), *ta = xstrdup(at);
    for (char *s = strtok(fa, win ? "/\\" : "/"); s; s = strtok(NULL, win ? "/\\" : "/")) if (fn < 512) fp[fn++] = s;
    for (char *s = strtok(ta, win ? "/\\" : "/"); s; s = strtok(NULL, win ? "/\\" : "/")) if (tn < 512) tp[tn++] = s;
    int c = 0; while (c < fn && c < tn && !strcmp(fp[c], tp[c])) c++;
    char out[PATH_MAX * 2]; out[0] = 0;
    for (int i = c; i < fn; i++) { strncat(out, "..", sizeof(out) - strlen(out) - 1); strncat(out, (char[]){sep,0}, sizeof(out) - strlen(out) - 1); }
    for (int i = c; i < tn; i++) { strncat(out, tp[i], sizeof(out) - strlen(out) - 1); if (i + 1 < tn) strncat(out, (char[]){sep,0}, sizeof(out) - strlen(out) - 1); }
    free(fa); free(ta);
    char norm[PATH_MAX * 2]; modn_path_norm(out[0] ? out : ".", win, norm, sizeof(norm));
    if (!strcmp(norm, ".")) return xstrdup("");
    return xstrdup(norm);
}
/* ---------- fs helpers ---------- */
static int modn_mkdir_p(const char *path, mode_t mode) {
    char tmp[PATH_MAX]; snprintf(tmp, sizeof(tmp), "%s", path);
    size_t n = strlen(tmp);
    while (n > 1 && tmp[n - 1] == '/') tmp[--n] = 0;
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1; *p = '/'; }
    }
    if (mkdir(tmp, mode) != 0) { if (errno == EEXIST) { struct stat st; if (stat(tmp, &st) == 0 && S_ISDIR(st.st_mode)) return 0; } return -1; }
    return 0;
}
static Value modn_stat_date(VM *vm, double ms) {
    Value d = env_get(vm->global, "Date");
    if (value_is_callable_value(d)) {
        Value arg = v_num(ms);
        Value dv = construct_value(vm, d, 1, &arg, d);
        if (!vm_stopped(vm) && dv.t == V_OBJ && dv.u.o) return dv;
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return v_num(ms);
}
static Value modn_stat_obj(VM *vm, const struct stat *st) {
    Obj *o = obj_new(OBJ_OBJECT);
    double at = (double)st->st_atim.tv_sec * 1000.0 + (double)st->st_atim.tv_nsec / 1e6;
    double mt = (double)st->st_mtim.tv_sec * 1000.0 + (double)st->st_mtim.tv_nsec / 1e6;
    double ct = (double)st->st_ctim.tv_sec * 1000.0 + (double)st->st_ctim.tv_nsec / 1e6;
    obj_set(o, "dev", v_num((double)st->st_dev)); obj_set(o, "ino", v_num((double)st->st_ino));
    obj_set(o, "mode", v_num((double)st->st_mode)); obj_set(o, "nlink", v_num((double)st->st_nlink));
    obj_set(o, "uid", v_num((double)st->st_uid)); obj_set(o, "gid", v_num((double)st->st_gid));
    obj_set(o, "rdev", v_num((double)st->st_rdev)); obj_set(o, "size", v_num((double)st->st_size));
    obj_set(o, "blksize", v_num((double)st->st_blksize)); obj_set(o, "blocks", v_num((double)st->st_blocks));
    obj_set(o, "atimeMs", v_num(at)); obj_set(o, "mtimeMs", v_num(mt));
    obj_set(o, "ctimeMs", v_num(ct)); obj_set(o, "birthtimeMs", v_num(ct));
    obj_set(o, "atime", modn_stat_date(vm, at)); obj_set(o, "mtime", modn_stat_date(vm, mt));
    obj_set(o, "ctime", modn_stat_date(vm, ct)); obj_set(o, "birthtime", modn_stat_date(vm, ct));
    int kind = S_ISREG(st->st_mode) ? 1 : S_ISDIR(st->st_mode) ? 2 : S_ISLNK(st->st_mode) ? 3 : S_ISFIFO(st->st_mode) ? 4 : S_ISSOCK(st->st_mode) ? 5 : S_ISCHR(st->st_mode) ? 6 : S_ISBLK(st->st_mode) ? 7 : 0;
    const char *names[] = {"isFile","isDirectory","isSymbolicLink","isFIFO","isSocket","isCharacterDevice","isBlockDevice","isOther"};
    for (int i = 0; i < 8; i++) {
        Value fv = modn_new_fn(names[i], 1000 + kind);
        obj_set(o, names[i], fv);
    }
    return v_obj(o);
}
static int modn_read_all(const char *path, char **out, size_t *outn) {
    int fd = open(path, O_RDONLY); if (fd < 0) return -1;
    size_t cap = 4096, n = 0; char *buf = xmalloc(cap + 1);
    for (;;) {
        if (n + 4096 > cap) { cap *= 2; buf = xrealloc(buf, cap + 1); }
        ssize_t r = read(fd, buf + n, 4096);
        if (r < 0) { int e = errno; close(fd); free(buf); errno = e; return -1; }
        if (r == 0) break; n += (size_t)r;
    }
    close(fd); buf[n] = 0; *out = buf; if (outn) *outn = n; return 0;
}
/* ---------- URL helpers ---------- */
static int modn_hex(int c) { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'a' && c <= 'f') return c - 'a' + 10; if (c >= 'A' && c <= 'F') return c - 'A' + 10; return -1; }
static char *modn_pct_decode(const char *s) {
    size_t n = strlen(s); char *o = xmalloc(n + 1); size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n && modn_hex(s[i+1]) >= 0 && modn_hex(s[i+2]) >= 0) { o[j++] = (char)((modn_hex(s[i+1]) << 4) | modn_hex(s[i+2])); i += 2; }
        else o[j++] = s[i];
    }
    o[j] = 0; return o;
}
static char *modn_pct_encode(const char *s) {
    static const char *hexd = "0123456789ABCDEF";
    size_t n = strlen(s); char *o = xmalloc(n * 3 + 1); size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') o[j++] = (char)c;
        else { o[j++] = '%'; o[j++] = hexd[c >> 4]; o[j++] = hexd[c & 15]; }
    }
    o[j] = 0; return o;
}
static Obj *modn_make_url_obj(VM *vm, const char *href) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "href", v_str(href));
    obj_set(o, "origin", v_str("null"));
    obj_set(o, "protocol", v_str("file:"));
    obj_set(o, "username", v_str("")); obj_set(o, "password", v_str(""));
    obj_set(o, "host", v_str("")); obj_set(o, "hostname", v_str("")); obj_set(o, "port", v_str(""));
    const char *p = strlen(href) >= 7 && !strncmp(href, "file://", 7) ? href + 7 : href;
    char path[PATH_MAX * 2]; snprintf(path, sizeof(path), "%s", p);
    char *q = strpbrk(path, "?#"); if (q) *q = 0;
    char *dec = modn_pct_decode(path);
    obj_set(o, "pathname", v_str(path)); free(dec);
    obj_set(o, "search", v_str("")); obj_set(o, "hash", v_str(""));
    Value tv = modn_new_fn("toString", 2000);
    tv.u.o->helper_items = v_obj(o);
    obj_set(o, "toString", tv);
    Value tj = modn_new_fn("toJSON", 2000);
    tj.u.o->helper_items = v_obj(o);
    obj_set(o, "toJSON", tj);
    return o;
}
#include "node_extra.inc.c"
static Obj *modc_make_child_process_module(VM *vm);
static Value modc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *modnet_make_module(VM *vm);
static Value modnet_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mnetx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mprx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mprx_augment_process(VM *vm, Obj *p);
static Obj *modhttp_make_module(VM *vm);
static Obj *mhe_augment_http(VM *vm, Obj *m);
static Value mhe_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mhe_make_internal(VM *vm, const char *name);
static Value modhttp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *moddg_make_module(VM *vm);
static Value moddg_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *moddn_make_module(VM *vm);
static Obj *moddn_make_promises_module(VM *vm);
static Value moddn_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *modmore_make_vm(VM *vm);
static Obj *mctr_make_console_module(VM *vm);
static Obj *mctr_make_repl_module(VM *vm);
static Obj *mctr_make_test_module(VM *vm);
static Value mctr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value modcm_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *ncko_proto(VM *vm);
static Value modko_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value modcc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value ncea_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value ncea_ecdh_make_ctor(VM *vm);
static Value ncok_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value ncok_make_sign_ctor(VM *vm, int verify);
static Value nx509_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value nx509_make_ctor(VM *vm);
static Value ncleg_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mutil_augment_util(VM *vm, Obj *u);
static void mutil_augment_events(VM *vm, Obj *ev);
static Value mutil_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void murl_augment_url(VM *vm, Obj *exp);
static Value murl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mwt_make_module(VM *vm);
static Value mwt_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mte_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mte_make_module(VM *vm);
static Value mw_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value ninsp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mth_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mth_make_module(VM *vm, const char *name);
static Value mht2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mht2_make_module(VM *vm);
static Value mcl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mcl_make_module(VM *vm);
static Value msql_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *msql_make_module(VM *vm);
static Value mtrs_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mzx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mzx_gc_mark(void);
static Value mme_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mma_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void mme_gc_mark(void);
static Obj *mtr_make_reporters_module(VM *vm);
static Obj *msea_make_module(VM *vm);
static Obj *ninsp_make_module(VM *vm, int promises);
static Value msw_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value msw_ctor_value(VM *vm);
static Obj *mw_make_module(VM *vm);
static Value mmi_make_module(VM *vm, const char *name);
static Obj *nconst_make_constants_module(VM *vm);
static void nconst_augment_os(VM *vm, Obj *os);
static void nconst_augment_fs(VM *vm, Obj *fs);
static void nconst_augment_crypto(VM *vm, Obj *m);
static void nconst_augment_zlib(VM *vm, Obj *m);
static void nconst_augment_buffer(VM *vm, Obj *m);
static Value ncleg_make_cert_ctor(VM *vm);
static Value ncleg_make_hash_ctor(VM *vm, int hmac);
static Value ncleg_make_cipher_ctor(VM *vm, int enc);
static void ncleg_attach_cipher_proto(VM *vm, Obj *o, int enc);
static Value ncea_dh_make_ctor(VM *vm);
static Value ncea_dhg_make_ctor(VM *vm);
static Obj *modmore_make_v8(VM *vm);
static Obj *mv8x_make_module(VM *vm);
static Value mv8x_serialize_value(VM *vm, Value v, int *ok);
static Value mv8x_deserialize_bytes(VM *vm, const unsigned char *p, int n, int *ok);
static Value mv8x_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mte2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mte2_finalize_test_module(VM *vm, Obj *exp);
static Obj *mve2_finalize_vm_module(VM *vm, Obj *m);
static Value mve2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mph_make_module(VM *vm);
static Value mph_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mdce_make_module(VM *vm);
static Value mdce_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mahx_make_module(VM *vm);
static Value mahx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mdmn_make_module(VM *vm);
static Value mdmn_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value mrdl_make_module(VM *vm, int promises);
static Value mrdl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value msr_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void msr_augment_stream(VM *vm, Obj *mod);
static void msp_augment_stream(VM *vm, Obj *mod);
static Value msp_attach_from_signal(VM *vm, Value selfv, Obj *opts);
static Value msp_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Value modn_events_emit_raw(VM *vm, Value thisv, int argc, Value *argv);
static int mdmn_emit_hook(VM *vm, Value thisv, int argc, Value *argv, Value *out);
static void mdmn_ee_init(VM *vm, Obj *self);
static Obj *modmore_make_tty(VM *vm);
static Obj *modmore_make_domain(VM *vm);
static Obj *modmore_make_stream_web(VM *vm);
static Obj *modmore_make_async_hooks(VM *vm);
static Value msc_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static void msc_augment_module(VM *vm, const char *name, Obj *m);
static Value modmore_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
/* ---------- module factory ---------- */
static Obj *modn_get_builtin_map(VM *vm) {
    Obj *cache = mod_cjs_cache_get(vm, 1);
    Value mv = get_property(vm, v_obj(cache), "\001node_builtins");
    if (mv.t == V_OBJ && mv.u.o) return mv.u.o;
    Obj *m = obj_new(OBJ_OBJECT);
    obj_set(cache, "\001node_builtins", v_obj(m));
    return m;
}
static const char *mod_node_builtin_name(const char *spec) {
    if (!spec) return NULL;
    if (!strncmp(spec, "node:", 5)) spec += 5;
    else if (!strcmp(spec, "sqlite") || !strcmp(spec, "test") || !strcmp(spec, "test/reporters") || !strcmp(spec, "sea")) return NULL;
    static const char *names[] = {"fs","path","url","os","module","process","fs/promises","events","util","assert","buffer","stream","stream/promises","stream/consumers","zlib","string_decoder","querystring","crypto","timers","timers/promises","readline","readline/promises","punycode","diagnostics_channel","perf_hooks","child_process","net","http","dgram","dns","dns/promises","vm","v8","tty","domain","stream/web","async_hooks","console","repl","test","path/posix","path/win32","assert/strict","worker_threads","constants","sys","util/types","trace_events","wasi","_stream_readable","_stream_writable","_stream_duplex","_stream_transform","_stream_passthrough","_http_agent","_http_client","_http_common","_http_incoming","_http_outgoing","_http_server","inspector","inspector/promises","_stream_wrap","tls","https","_tls_common","_tls_wrap","http2","cluster","sqlite","test/reporters","sea",NULL};
    for (int i = 0; names[i]; i++) if (!strcmp(spec, names[i])) return names[i];
    return NULL;
}
static int mod_is_node_builtin(const char *spec) { return mod_node_builtin_name(spec) != NULL; }
static Obj *modn_make_path(VM *vm, int win) {
    Obj *p = obj_new(OBJ_OBJECT);
    double w = win ? 1 : 0;
    obj_set(p, "sep", v_str(win ? "\\" : "/"));
    obj_set(p, "delimiter", v_str(win ? ";" : ":"));
    const char *names[] = {"normalize","join","resolve","dirname","basename","extname","relative","isAbsolute","parse","format","toNamespacedPath","matchesGlob",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 3000 + w);
    return p;
}
static Obj *modn_make_fs(VM *vm) {
    Obj *f = obj_new(OBJ_OBJECT);
    const char *names[] = {"readFileSync","writeFileSync","appendFileSync","existsSync","mkdirSync","rmdirSync","rmSync","unlinkSync","renameSync","copyFileSync","realpathSync","statSync","lstatSync","readdirSync","mkdtempSync","chmodSync","accessSync","truncateSync","readlinkSync","symlinkSync",NULL};
    for (int i = 0; names[i]; i++) modn_def(f, names[i], 0);
    Obj *c = obj_new(OBJ_OBJECT);
    obj_set(c, "F_OK", v_num(0)); obj_set(c, "R_OK", v_num(4)); obj_set(c, "W_OK", v_num(2)); obj_set(c, "X_OK", v_num(1));
    obj_set(c, "O_RDONLY", v_num(O_RDONLY)); obj_set(c, "O_WRONLY", v_num(O_WRONLY)); obj_set(c, "O_RDWR", v_num(O_RDWR));
    obj_set(c, "O_CREAT", v_num(O_CREAT)); obj_set(c, "O_TRUNC", v_num(O_TRUNC)); obj_set(c, "O_APPEND", v_num(O_APPEND));
    obj_set(c, "COPYFILE_EXCL", v_num(1)); obj_set(c, "COPYFILE_FICLONE", v_num(2));
    obj_set(f, "constants", v_obj(c));
    obj_set(f, "F_OK", v_num(0)); obj_set(f, "R_OK", v_num(4)); obj_set(f, "W_OK", v_num(2)); obj_set(f, "X_OK", v_num(1));
    modfs_augment_module(vm, f);
    return f;
}
static Obj *modn_make_os(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    struct utsname u; memset(&u, 0, sizeof(u)); uname(&u);
    const char *arch = "x64";
#ifdef __aarch64__
    arch = "arm64";
#elif defined(__i386__)
    arch = "ia32";
#elif defined(__arm__)
    arch = "arm";
#elif defined(__riscv)
    arch = "riscv64";
#elif defined(__loongarch64)
    arch = "loong64";
#endif
    obj_set(o, "EOL", v_str("\n")); obj_set(o, "platform", v_str("linux")); obj_set(o, "arch", v_str(arch));
    obj_set(o, "type", v_str(u.sysname[0] ? u.sysname : "Linux"));
    obj_set(o, "release", v_str(u.release)); obj_set(o, "version", v_str(u.version));
    obj_set(o, "machine", v_str(u.machine));
    char hn[256]; if (gethostname(hn, sizeof(hn)) != 0) snprintf(hn, sizeof(hn), "localhost"); hn[sizeof(hn)-1] = 0;
    obj_set(o, "hostname", v_str(hn));
    const char *home = getenv("HOME"); obj_set(o, "homedir", v_str(home ? home : "/root"));
    const char *tmp = getenv("TMPDIR"); obj_set(o, "tmpdir", v_str(tmp && *tmp ? tmp : "/tmp"));
    obj_set(o, "devNull", v_str("/dev/null"));
    obj_set(o, "endianness", v_str("LE"));
    const char *names[] = {"availableParallelism","getPriority","setPriority","tmpdir","homedir","hostname","release","version","type","machine","arch","platform","cpus","totalmem","freemem","uptime","loadavg","networkInterfaces","userInfo","constants",NULL};
    for (int i = 0; names[i]; i++) modn_def(o, names[i], 0);
    return o;
}
static Obj *mme_build_module(VM *vm);
static Obj *modn_make_module(VM *vm) {
    return mme_build_module(vm);
}

/* ===================== Node events / util / assert / fs.promises ===================== */
static Value mod_reject_thrown(VM *vm);
static int modn_strict_eq(Value a, Value b);
static void modn_bputs(Buf *b, const char *s) { if (!s) return; while (*s) buf_putc(b, *s++); }
static Obj *modn_make_fs_promises(VM *vm) {
    Obj *p = obj_new(OBJ_OBJECT);
    const char *names[] = {"readFile","writeFile","appendFile","mkdir","rmdir","rm","unlink","rename","copyFile","realpath","stat","lstat","readdir","mkdtemp","chmod","access","truncate","readlink","symlink",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 7000);
    modfs_augment_promises(vm, p);
    return p;
}
static Value modn_event_key(const char *ev, char *buf, size_t cap) {
    snprintf(buf, cap, "%s", ev ? ev : "undefined");
    return v_str(buf);
}
static Obj *modn_events_obj(VM *vm, Value thisv, int create) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    Value ev = get_property(vm, thisv, "\001events");
    if (!vm_stopped(vm) && ev.t == V_OBJ && ev.u.o) return ev.u.o;
    if (!create) return NULL;
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = NULL;
    o->proto_is_null_explicit = 1;
    obj_define_data(thisv.u.o, "\001events", v_obj(o), 1, 0, 1);
    obj_define_data(thisv.u.o, "_events", v_obj(o), 1, 1, 1);
    obj_define_data(thisv.u.o, "_eventsCount", v_num(0), 1, 1, 1);
    obj_define_data(thisv.u.o, "_maxListeners", v_undef(), 1, 1, 1);
    return o;
}
static void modn_events_sync_count(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return;
    Obj *evs = modn_events_obj(vm, thisv, 0);
    int cnt = 0;
    if (evs) for (Prop *pr = evs->props; pr; pr = pr->next) {
        if (pr->key && pr->key[0] != '\001' && pr->val.t == V_OBJ && pr->val.u.o && pr->val.u.o->type == OBJ_ARRAY && pr->val.u.o->len > 0) cnt++;
    }
    obj_define_data(thisv.u.o, "_eventsCount", v_num(cnt), 1, 1, 1);
}
static int modn_event_listener_ok(Value v) { return value_is_callable_value(v); }
static Value modn_events_add(VM *vm, Value thisv, int argc, Value *argv, int once, int prepend) {
    if (argc < 2 || !modn_event_listener_ok(argv[1])) {
        vm_throw_type(vm, "The \"listener\" argument must be of type function");
        return v_undef();
    }
    Obj *evs = modn_events_obj(vm, thisv, 1);
    if (!evs) return thisv;
    char *type = modn_arg(vm, argc, argv, 0);
    char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
    if (vm_stopped(vm)) return v_undef();
    Value arrv = get_property(vm, v_obj(evs), kb);
    Obj *arr;
    if (!vm_stopped(vm) && arrv.t == V_OBJ && arrv.u.o && arrv.u.o->type == OBJ_ARRAY) arr = arrv.u.o;
    else { arr = obj_new(OBJ_ARRAY); obj_set(evs, kb, v_obj(arr)); }
    Obj *entry = obj_new(OBJ_ARRAY);
    array_push_raw(entry, argv[1]);
    array_push_raw(entry, v_bool(once));
    if (prepend) {
        array_reserve(arr, arr->len + 1);
        if (arr->present) { arr->present = xrealloc(arr->present, (size_t)(arr->len + 1) * sizeof(unsigned char)); }
        for (int i = arr->len; i > 0; i--) {
            arr->items[i] = arr->items[i - 1];
            if (arr->present) arr->present[i] = arr->present[i - 1];
        }
        arr->items[0] = v_obj(entry);
        if (arr->present) arr->present[0] = 1;
        arr->len++;
    } else array_push_raw(arr, v_obj(entry));
    modn_events_sync_count(vm, thisv);
    return thisv;
}
static void modn_events_drop_key(Obj *evs, const char *kb) {
    if (!evs || !kb) return;
    Prop **pp = &evs->props;
    while (*pp) {
        Prop *p = *pp;
        if (!strcmp(p->key, kb)) { *pp = p->next; free(p->key); free(p); return; }
        pp = &p->next;
    }
}
static int modn_events_remove_one(VM *vm, Value thisv, const char *kb, Value listener, int last) {
    Obj *evs = modn_events_obj(vm, thisv, 0);
    if (!evs) return 0;
    Value av = get_property(vm, v_obj(evs), kb);
    if (vm_stopped(vm) || av.t != V_OBJ || !av.u.o || av.u.o->type != OBJ_ARRAY) return 0;
    Obj *arr = av.u.o;
    for (int i = last ? arr->len - 1 : 0; last ? i >= 0 : i < arr->len; i += last ? -1 : 1) {
        Value en = arr->items[i];
        if (en.t != V_OBJ || !en.u.o) continue;
        Value fnv = en.u.o->type == OBJ_ARRAY && en.u.o->len > 0 ? en.u.o->items[0] : v_undef();
        if (modn_strict_eq(listener, fnv)) {
            for (int j = i; j + 1 < arr->len; j++) arr->items[j] = arr->items[j + 1];
            arr->len--;
            if (arr->len == 0) modn_events_drop_key(evs, kb);
            modn_events_sync_count(vm, thisv);
            return 1;
        }
    }
    return 0;
}
static Value modn_events_throw_unhandled(VM *vm, int argc, Value *argv) {
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o && argv[1].u.o->type == OBJ_ERROR) {
        vm->thrown = argv[1];
        vm->throwing = 1;
        return v_undef();
    }
    char msg[256];
    if (argc < 2) snprintf(msg, sizeof(msg), "Unhandled error. (undefined)");
    else if (argv[1].t == V_NULL) snprintf(msg, sizeof(msg), "Unhandled error. (null)");
    else if (argv[1].t == V_STR) snprintf(msg, sizeof(msg), "Unhandled error. ('%s')", argv[1].u.s ? argv[1].u.s : "");
    else if (argv[1].t == V_NUM) snprintf(msg, sizeof(msg), "Unhandled error. (%.15g)", argv[1].u.n);
    else if (argv[1].t == V_BOOL) snprintf(msg, sizeof(msg), "Unhandled error. (%s)", argv[1].u.b ? "true" : "false");
    else snprintf(msg, sizeof(msg), "Unhandled error. ([object Object])");
    modn_throw_code(vm, "Error", "ERR_UNHANDLED_ERROR", msg);
    return v_undef();
}
static Value modn_events_emit_raw(VM *vm, Value thisv, int argc, Value *argv) {
    if (!(argc > 0)) return v_bool(0);

        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb));
        Obj *evs = modn_events_obj(vm, thisv, 0);
        if (!evs) {
            if (!strcmp(type, "error")) {
                free(type); return modn_events_throw_unhandled(vm, argc, argv);
            }
            free(type); return v_bool(0);
        }
        Value av = get_property(vm, v_obj(evs), kb); free(type);
        if (vm_stopped(vm)) return v_undef();
        if (av.t != V_OBJ || !av.u.o || av.u.o->type != OBJ_ARRAY || av.u.o->len == 0) {
            if (!strcmp(kb, "error")) return modn_events_throw_unhandled(vm, argc, argv);
            return v_bool(0);
        }
        Obj *arr = av.u.o;
        /* snapshot entries */
        int n = arr->len;
        Value *snap = xmalloc(sizeof(Value) * (size_t)(n ? n : 1));
        for (int i = 0; i < n; i++) snap[i] = arr->items[i];
        for (int i = 0; i < n; i++) {
            Value en = snap[i];
            if (en.t != V_OBJ || !en.u.o) continue;
            Obj *e = en.u.o;
            Value lv = e->len > 0 ? e->items[0] : v_undef();
            int once = e->len > 1 && value_to_bool(e->items[1]);
            if (once) modn_events_remove_one(vm, thisv, kb, lv, 0);
            if (!value_is_callable_value(lv)) continue;
            call_value(vm, lv, thisv, argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            if (vm_stopped(vm)) break;
        }
        free(snap);
        return vm_stopped(vm) ? v_undef() : v_bool(1);
    return vm_stopped(vm) ? v_undef() : v_bool(1);
}
static Value modn_events_method(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    if (!strcmp(name, "on") || !strcmp(name, "addListener") || !strcmp(name, "off") || !strcmp(name, "removeListener")) {
        if (!strcmp(name, "on") || !strcmp(name, "addListener")) return modn_events_add(vm, thisv, argc, argv, 0, 0);
        if (argc < 2 || !modn_event_listener_ok(argv[1])) { vm_throw_type(vm, "The \"listener\" argument must be of type function"); return v_undef(); }
        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
        modn_events_remove_one(vm, thisv, kb, argv[1], 0);
        return thisv;
    }
    if (!strcmp(name, "once") || !strcmp(name, "prependOnceListener") || !strcmp(name, "prependListener")) {
        if (!strcmp(name, "once")) return modn_events_add(vm, thisv, argc, argv, 1, 0);
        if (!strcmp(name, "prependOnceListener")) return modn_events_add(vm, thisv, argc, argv, 1, 1);
        return modn_events_add(vm, thisv, argc, argv, 0, 1);
    }
    if (!strcmp(name, "emit")) {
        Value hret = v_undef();
        if (mdmn_emit_hook(vm, thisv, argc, argv, &hret)) return hret;
        return modn_events_emit_raw(vm, thisv, argc, argv);
    }
    if (!strcmp(name, "listeners") || !strcmp(name, "rawListeners")) {
        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
        Obj *out = obj_new(OBJ_ARRAY);
        Obj *evs = modn_events_obj(vm, thisv, 0);
        if (evs) {
            Value av = get_property(vm, v_obj(evs), kb);
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY)
                for (int i = 0; i < av.u.o->len; i++) {
                    Value en = av.u.o->items[i];
                    if (en.t == V_OBJ && en.u.o && en.u.o->type == OBJ_ARRAY && en.u.o->len > 0) array_push_raw(out, en.u.o->items[0]);
                }
        }
        return v_obj(out);
    }
    if (!strcmp(name, "listenerCount")) {
        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
        int cnt = 0; Obj *evs = modn_events_obj(vm, thisv, 0);
        if (evs) {
            Value av = get_property(vm, v_obj(evs), kb);
            if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) {
                if (argc > 1) {
                    for (int i = 0; i < av.u.o->len; i++) { Value en = av.u.o->items[i]; if (en.t == V_OBJ && en.u.o && en.u.o->type == OBJ_ARRAY && en.u.o->len > 0 && modn_strict_eq(en.u.o->items[0], argv[1])) cnt++; }
                } else cnt = av.u.o->len;
            }
        }
        return v_num(cnt);
    }
    if (!strcmp(name, "removeAllListeners")) {
        if (argc < 1) { Obj *evs = modn_events_obj(vm, thisv, 0); if (evs) { evs->props = NULL; } modn_events_sync_count(vm, thisv); return thisv; }
        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
        Obj *evs = modn_events_obj(vm, thisv, 0);
        if (evs) { Value av = get_property(vm, v_obj(evs), kb); if (av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY) av.u.o->len = 0; modn_events_drop_key(evs, kb); }
        modn_events_sync_count(vm, thisv);
        return thisv;
    }
    if (!strcmp(name, "eventNames")) {
        Obj *out = obj_new(OBJ_ARRAY);
        Obj *evs = modn_events_obj(vm, thisv, 0);
        if (evs) for (Prop *pr = evs->props; pr; pr = pr->next) {
            if (!pr->key || pr->val.t != V_OBJ || !pr->val.u.o || pr->val.u.o->type != OBJ_ARRAY || pr->val.u.o->len == 0) continue;
            array_push_raw(out, v_str(pr->key));
        }
        return v_obj(out);
    }
    if (!strcmp(name, "setMaxListeners")) {
        Value av = argc > 0 ? argv[0] : v_undef();
        if (av.t != V_NUM) {
            char rb[160], msg[320];
            if (av.t == V_UNDEF) snprintf(rb, sizeof(rb), "undefined");
            else if (av.t == V_NULL) snprintf(rb, sizeof(rb), "null");
            else if (av.t == V_BOOL) snprintf(rb, sizeof(rb), "type boolean (%s)", av.u.b ? "true" : "false");
            else if (av.t == V_STR) snprintf(rb, sizeof(rb), "type string ('%s')", av.u.s ? av.u.s : "");
            else if (av.t == V_NUM) snprintf(rb, sizeof(rb), "type number (%.15g)", av.u.n);
            else snprintf(rb, sizeof(rb), "an instance of Object");
            snprintf(msg, sizeof(msg), "The \"setMaxListeners\" argument must be of type number. Received %s", rb);
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
            return v_undef();
        }
        double n = av.u.n;
        if (isnan(n) || n < 0) {
            char msg[220], num[64];
            if (isnan(n)) snprintf(num, sizeof(num), "NaN");
            else if (isinf(n)) snprintf(num, sizeof(num), n < 0 ? "-Infinity" : "Infinity");
            else snprintf(num, sizeof(num), "%.15g", n);
            snprintf(msg, sizeof(msg), "The value of \"setMaxListeners\" is out of range. It must be >= 0. Received %s", num);
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
            return v_undef();
        }
        if (thisv.t == V_OBJ && thisv.u.o) {
            obj_define_data(thisv.u.o, "\001max", v_num(n), 1, 0, 1);
            obj_define_data(thisv.u.o, "_maxListeners", v_num(n), 1, 1, 1);
        } else vm_throw_type(vm, "The \"this\" value must be an EventEmitter");
        return thisv;
    }
    if (!strcmp(name, "getMaxListeners")) {
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value mv = get_property(vm, thisv, "_maxListeners");
            if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
            else if (mv.t == V_NUM) return mv;
            mv = get_property(vm, thisv, "\001max");
            if (!vm_stopped(vm) && mv.t == V_NUM) return mv;
        }
        Value dv = env_get(vm->global, "\001_mutil_ee_default_max");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (dv.t == V_NUM) return dv;
        return v_num(10);
    }
    if (!strcmp(name, "hasListeners")) {
        char *type = modn_arg(vm, argc, argv, 0); char kb[128]; modn_event_key(type, kb, sizeof(kb)); free(type);
        Obj *evs = modn_events_obj(vm, thisv, 0); int has = 0;
        if (evs) { Value av = get_property(vm, v_obj(evs), kb); has = av.t == V_OBJ && av.u.o && av.u.o->type == OBJ_ARRAY && av.u.o->len > 0; }
        return v_bool(has);
    }
    (void)mode;
    return v_undef();
}
static Obj *modn_make_events(VM *vm) {
    Obj *fn = modn_new_fn("EventEmitter", 4000).u.o;
    Obj *proto = obj_new(OBJ_OBJECT); proto->proto = vm->object_proto;
    obj_define_data(fn, "prototype", v_obj(proto), 1, 0, 0);
    obj_define_data(proto, "constructor", v_obj(fn), 1, 0, 1);
    obj_define_data(proto, "_events", v_undef(), 1, 1, 1);
    obj_define_data(proto, "_eventsCount", v_num(0), 1, 1, 1);
    obj_define_data(proto, "_maxListeners", v_undef(), 1, 1, 1);
    const char *names[] = {"setMaxListeners","getMaxListeners","emit","addListener","on","prependListener","once","prependOnceListener","removeListener","off","removeAllListeners","listeners","rawListeners","listenerCount","eventNames","hasListeners",NULL};
    for (int i = 0; names[i]; i++) modn_def(proto, names[i], 4001);
    obj_define_data(fn, "EventEmitter", v_obj(fn), 1, 1, 1);
    obj_define_data(fn, "defaultMaxListeners", v_num(10), 1, 1, 1);
    obj_define_data(fn, "captureRejections", v_bool(0), 1, 1, 1);
    obj_define_data(fn, "errorMonitor", v_obj(obj_new(OBJ_SYMBOL)), 1, 1, 1);
    {
        Value symfn = env_get(vm->global, "Symbol");
        if (symfn.t == V_OBJ && value_is_callable_value(symfn)) {
            const char *sdesc[2] = {"events.maxEventTargetListeners", "events.maxEventTargetListenersWarned"};
            const char *skeys[2] = {"kMaxEventTargetListeners", "kMaxEventTargetListenersWarned"};
            for (int si = 0; si < 2; si++) {
                Value dv = v_str(sdesc[si]);
                Value sv = call_value(vm, symfn, v_undef(), 1, &dv);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                obj_set(fn, skeys[si], sv);
                Prop *sp = obj_find_prop(fn, skeys[si]); if (sp) { sp->enumerable = 0; sp->writable = 0; sp->configurable = 0; }
            }
        }
    }
    mutil_augment_events(vm, fn);
    return fn;
}
/* util */
static void modn_inspect_rec(VM *vm, Value v, Buf *b, int depth, int maxdepth, int *seq, Obj **stack, int stackn) {
    if (vm_stopped(vm)) return;
    if (v.t == V_UNDEF) { modn_bputs(b, "undefined"); return; }
    if (v.t == V_NULL) { modn_bputs(b, "null"); return; }
    if (v.t == V_BOOL) { modn_bputs(b, v.u.b ? "true" : "false"); return; }
    if (v.t == V_NUM) {
        char tmp[64];
        if (isnan(v.u.n)) snprintf(tmp, sizeof(tmp), "NaN");
        else if (isinf(v.u.n)) snprintf(tmp, sizeof(tmp), v.u.n < 0 ? "-Infinity" : "Infinity");
        else if (v.u.n == 0 && signbit(v.u.n)) snprintf(tmp, sizeof(tmp), "-0");
        else snprintf(tmp, sizeof(tmp), "%.15g", v.u.n);
        modn_bputs(b, tmp); return;
    }
    if (v.t == V_STR) {
        buf_putc(b, '\'');
        for (const char *p = v.u.s ? v.u.s : ""; *p; p++) {
            if (*p == '\'' || *p == '\\') { buf_putc(b, '\\'); buf_putc(b, *p); }
            else if (*p == '\n') modn_bputs(b, "\\n");
            else if (*p == '\r') modn_bputs(b, "\\r");
            else if (*p == '\t') modn_bputs(b, "\\t");
            else buf_putc(b, *p);
        }
        buf_putc(b, '\''); return;
    }
    if (v.t != V_OBJ || !v.u.o) { modn_bputs(b, "undefined"); return; }
    if (depth > maxdepth) { modn_bputs(b, "[Object]"); return; }
    Obj *o = v.u.o;
    for (int i = 0; i < stackn; i++) if (stack[i] == o) { modn_bputs(b, "[Circular *1]"); return; }
    if (o->type == OBJ_SYMBOL) { modn_bputs(b, "Symbol("); if (o->name) modn_bputs(b, o->name); buf_putc(b, ')'); return; }
    if (o->type == OBJ_FUNC || o->type == OBJ_NATIVE) {
        modn_bputs(b, "[Function: "); modn_bputs(b, o->name ? o->name : ""); buf_putc(b, ']'); return;
    }
    if (o->type == OBJ_DATE) { modn_bputs(b, "Date"); return; }
    if (o->type == OBJ_REGEXP) { modn_bputs(b, "RegExp"); return; }
    if (o->type == OBJ_PROMISE) { modn_bputs(b, "Promise { <pending> }"); return; }
    if (o->type == OBJ_ERROR) {
        Value nm = get_property(vm, v, "name");
        char *ns = value_to_cstring(vm, nm); if (!ns) ns = xstrdup("Error");
        modn_bputs(b, ns); free(ns); return;
    }
    if (depth > maxdepth) { modn_bputs(b, o->type == OBJ_ARRAY ? "[Array]" : "[Object]"); return; }
    if (stackn < 64) stack[stackn++] = o;
    if (o->type == OBJ_ARRAY) {
        modn_bputs(b, "[ ");
        for (int i = 0; i < o->len && i < 100; i++) {
            if (i) modn_bputs(b, ", ");
            modn_inspect_rec(vm, o->items[i], b, depth + 1, maxdepth, seq, stack, stackn);
        }
        if (o->len > 100) modn_bputs(b, ", ...");
        modn_bputs(b, " ]");
    } else {
        modn_bputs(b, "{ ");
        int first = 1, cnt = 0;
        for (Prop *pr = o->props; pr && cnt < 100; pr = pr->next) {
            if (!pr->key || pr->accessor || !pr->enumerable || pr->key[0] == '\001' || !strncmp(pr->key, "Symbol.", 7)) continue;
            if (!first) modn_bputs(b, ", ");
            first = 0; cnt++;
            int simple = 1;
            for (const char *q = pr->key; *q; q++) if (!(isalnum((unsigned char)*q) || *q == '_' || *q == '$')) { simple = 0; break; }
            if (simple && *pr->key) modn_bputs(b, pr->key);
            else { buf_putc(b, '\''); modn_bputs(b, pr->key); buf_putc(b, '\''); }
            modn_bputs(b, ": ");
            modn_inspect_rec(vm, pr->val, b, depth + 1, maxdepth, seq, stack, stackn);
        }
        if (!first) buf_putc(b, ' ');
        buf_putc(b, '}');
    }
    (void)seq;
}
static Value modn_inspect_value(VM *vm, Value v, int depth) {
    Buf b; buf_init(&b); Obj *stack[64]; int seq = 0;
    modn_inspect_rec(vm, v, &b, 0, depth, &seq, stack, 0);
    return v_str(buf_take(&b));
}
static Value modn_util_format(VM *vm, int argc, Value *argv) {
    if (argc < 1) return v_str("");
    Value fv = value_to_string(vm, argv[0]);
    if (vm_stopped(vm)) return v_undef();
    if (argv[0].t != V_STR) return fv;
    const char *fmt = argv[0].u.s ? argv[0].u.s : "";
    Buf b; buf_init(&b); int ai = 1;
    for (size_t i = 0; fmt[i]; i++) {
        if (fmt[i] != '%' || !fmt[i + 1]) { buf_putc(&b, fmt[i]); continue; }
        char spec = fmt[++i];
        if (spec == '%') { buf_putc(&b, '%'); continue; }
        if (ai >= argc) { buf_putc(&b, '%'); buf_putc(&b, spec); continue; }
        Value a = argv[ai++];
        if (spec == 's') {
            if (a.t == V_OBJ && a.u.o && value_is_callable_value(a)) { char *t = value_to_cstring(vm, value_to_string(vm, a)); modn_bputs(&b, t ? t : ""); free(t); }
            else { char *t = value_to_cstring(vm, value_to_string(vm, a)); if (t) { modn_bputs(&b, t); free(t); } }
        } else if (spec == 'd' || spec == 'f' || spec == 'i') {
            double x = value_to_number(a);
            if (spec == 'i') x = trunc(x);
            char tmp[64];
            if (isnan(x)) snprintf(tmp, sizeof(tmp), "NaN");
            else if (isinf(x)) snprintf(tmp, sizeof(tmp), x < 0 ? "-Infinity" : "Infinity");
            else if (spec == 'i') snprintf(tmp, sizeof(tmp), "%.0f", x);
            else snprintf(tmp, sizeof(tmp), "%.15g", x);
            modn_bputs(&b, tmp);
        } else if (spec == 'j') {
            Value j = json_stringify(vm, a, v_undef(), v_undef());
            if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } modn_bputs(&b, "[Circular]"); }
            else if (j.t == V_STR) modn_bputs(&b, j.u.s ? j.u.s : "");
        } else if (spec == 'o' || spec == 'O') {
            Value iv = modn_inspect_value(vm, a, 4); modn_bputs(&b, iv.u.s ? iv.u.s : "");
        } else if (spec == 'c') {
            /* CSS format specifier: consume only */
        } else {
            buf_putc(&b, '%'); buf_putc(&b, spec);
        }
    }
    while (ai < argc) {
        buf_putc(&b, ' ');
        Value iv = modn_inspect_value(vm, argv[ai++], 2);
        modn_bputs(&b, iv.u.s ? iv.u.s : "");
    }
    return v_str(buf_take(&b));
}
static Obj *modn_util_types(VM *vm);
static Obj *modn_util_types(VM *vm) {
    Obj *t = obj_new(OBJ_OBJECT);
    const char *names[] = {"isArgumentsObject","isArrayBuffer","isArrayBufferView","isDataView","isDate","isMap","isSet","isWeakMap","isWeakSet","isRegExp","isPromise","isProxy","isNativeError","isTypedArray","isUint8Array","isInt8Array","isUint16Array","isInt16Array","isUint32Array","isInt32Array","isFloat32Array","isFloat64Array","isUint8ClampedArray","isFloat16Array","isBigInt64Array","isBigUint64Array","isSharedArrayBuffer","isBoxedPrimitive","isStringObject","isNumberObject","isBooleanObject","isSymbolObject","isFunction","isBigIntObject",NULL};
    for (int i = 0; names[i]; i++) modn_def(t, names[i], 5100);
    const char *xt[] = {"isAnyArrayBuffer","isAsyncFunction","isGeneratorFunction","isGeneratorObject","isMapIterator","isSetIterator","isCryptoKey","isKeyObject","isModuleNamespaceObject","isExternal",NULL};
    for (int i = 0; xt[i]; i++) modn_def(t, xt[i], 13130);
    return t;
}
static Obj *modn_make_util(VM *vm) {
    Obj *u = obj_new(OBJ_OBJECT);
    const char *names[] = {"format","inspect","promisify","callbackify","deprecate","inherits","stripVTControlCharacters","isDeepStrictEqual",NULL};
    for (int i = 0; names[i]; i++) modn_def(u, names[i], 5000);
    modn_def(u, "parseArgs", 13100);
    modn_def(u, "styleText", 13101);
    modn_def(u, "parseEnv", 13102);
    modn_def(u, "formatWithOptions", 13110);
    modn_def(u, "debuglog", 13111);
    {
        const char *ub[] = {"isArray","isBoolean","isBuffer","isDate","isError","isFunction","isNull","isNullOrUndefined","isNumber","isObject","isPrimitive","isRegExp","isString","isSymbol","isUndefined",NULL};
        for (int i = 0; ub[i]; i++) modn_def(u, ub[i], 13120);
    }
    obj_set(u, "types", v_obj(modn_util_types(vm)));
    obj_set(u, "promisify", v_obj(modn_new_fn("promisify", 5000).u.o));
    Value te = env_get_checked(vm->global, "TextEncoder", 0);
    if (te.t != V_UNDEF) obj_set(u, "TextEncoder", te);
    Value td = env_get_checked(vm->global, "TextDecoder", 0);
    if (td.t != V_UNDEF) obj_set(u, "TextDecoder", td);
    mutil_augment_util(vm, u);
    return u;
}
/* assert */
static int modn_strict_eq(Value a, Value b) {
    if (a.t != b.t) return 0;
    switch (a.t) {
        case V_UNDEF: case V_NULL: return 1;
        case V_BOOL: return a.u.b == b.u.b;
        case V_NUM: if (isnan(a.u.n) && isnan(b.u.n)) return 0; return a.u.n == b.u.n;
        case V_STR: return strcmp(a.u.s ? a.u.s : "", b.u.s ? b.u.s : "") == 0;
        case V_OBJ: return a.u.o == b.u.o;
    }
    return 0;
}
static int modn_loose_eq(Value a, Value b) {
    if (modn_strict_eq(a, b)) return 1;
    if ((a.t == V_NULL && b.t == V_UNDEF) || (a.t == V_UNDEF && b.t == V_NULL)) return 1;
    if (a.t == V_BOOL) return modn_loose_eq(v_num(a.u.b ? 1 : 0), b);
    if (b.t == V_BOOL) return modn_loose_eq(a, v_num(b.u.b ? 1 : 0));
    if ((a.t == V_NUM && b.t == V_STR) || (a.t == V_STR && b.t == V_NUM)) {
        double x = a.t == V_NUM ? a.u.n : value_to_number(a), y = b.t == V_NUM ? b.u.n : value_to_number(b);
        return x == y;
    }
    if (a.t == V_OBJ && obj_has_boxed_prim(a.u.o)) return modn_loose_eq(obj_get_boxed_prim(a.u.o), b);
    if (b.t == V_OBJ && obj_has_boxed_prim(b.u.o)) return modn_loose_eq(a, obj_get_boxed_prim(b.u.o));
    return 0;
}
static int modn_deep_eq_rec(VM *vm, Value a, Value b, int depth) {
    if (modn_strict_eq(a, b)) return 1;
    if (depth > 40 || a.t != V_OBJ || b.t != V_OBJ || !a.u.o || !b.u.o) {
        if ((a.t == V_NUM && isnan(a.u.n) && b.t == V_NUM && isnan(b.u.n))) return 1;
        return 0;
    }
    Obj *oa = a.u.o, *ob = b.u.o;
    if (oa == ob) return 1;
    if (oa->type != ob->type) return 0;
    if (oa->type == OBJ_ARRAY) {
        if (oa->len != ob->len) return 0;
        for (int i = 0; i < oa->len; i++) if (!modn_deep_eq_rec(vm, oa->items[i], ob->items[i], depth + 1)) return 0;
        return 1;
    }
    if (oa->type == OBJ_DATE) return oa->date_ms == ob->date_ms;
    if (oa->type == OBJ_REGEXP) return oa->regex_pattern && ob->regex_pattern && !strcmp(oa->regex_pattern, ob->regex_pattern) && oa->regex_flags && ob->regex_flags && !strcmp(oa->regex_flags, ob->regex_flags);
    if (oa->type == OBJ_SYMBOL) return oa->name && ob->name && !strcmp(oa->name, ob->name);
    if (oa->type == OBJ_FUNC || oa->type == OBJ_NATIVE) return 0;
    int ca = 0, cb = 0;
    for (Prop *pa = oa->props; pa; pa = pa->next) {
        if (!pa->key || pa->accessor || !pa->enumerable || pa->key[0] == '\001' || !strncmp(pa->key, "Symbol.", 7)) continue;
        ca++;
        Prop *pb = obj_find_prop(ob, pa->key);
        if (!pb || pb->accessor || !pb->enumerable || !modn_deep_eq_rec(vm, pa->val, pb->val, depth + 1)) return 0;
    }
    for (Prop *pb = ob->props; pb; pb = pb->next) {
        if (!pb->key || pb->accessor || !pb->enumerable || pb->key[0] == '\001' || !strncmp(pb->key, "Symbol.", 7)) continue;
        cb++;
    }
    return ca == cb;
}
static Value modn_assert_fail(VM *vm, const char *msg, Value actual, Value expected, const char *op);
static void modn_assert_type_desc(Value v, char *out, size_t n) {
    if (v.t == V_UNDEF) { snprintf(out, n, "undefined"); return; }
    if (v.t == V_NULL) { snprintf(out, n, "null"); return; }
    if (v.t == V_BOOL) { snprintf(out, n, "type boolean (%s)", v.u.b ? "true" : "false"); return; }
    if (v.t == V_NUM) {
        char b[64]; double d = v.u.n;
        if (isnan(d)) snprintf(b, sizeof(b), "NaN");
        else if (isinf(d)) snprintf(b, sizeof(b), d < 0 ? "-Infinity" : "Infinity");
        else if (d == (double)(long long)d) snprintf(b, sizeof(b), "%lld", (long long)d);
        else snprintf(b, sizeof(b), "%.17g", d);
        snprintf(out, n, "type number (%s)", b); return;
    }
    if (v.t == V_STR) { snprintf(out, n, "type string ('%s')", v.u.s ? v.u.s : ""); return; }
    if (v.t == V_OBJ && v.u.o) {
        if (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) { snprintf(out, n, "function"); return; }
        if (v.u.o->type == OBJ_ARRAY) { snprintf(out, n, "an instance of Array"); return; }
        snprintf(out, n, "an instance of %s", v.u.o->type == OBJ_ERROR ? "Error" : "Object"); return;
    }
    snprintf(out, n, "unknown");
}
/* Match a thrown/rejected error against assert validation: RegExp (tests
 * String(error)), constructor (prototype chain), validation function, or
 * partial property object. Returns 1 match, 0 mismatch, -1 exception thrown. */
static int modn_assert_match_error(VM *vm, Value err, Value exp, char *why, size_t cap) {
    if (exp.t == V_UNDEF) return 1;
    if (exp.t == V_OBJ && exp.u.o && exp.u.o->type == OBJ_REGEXP) {
        Value sv = value_to_string(vm, err);
        if (vm_stopped(vm)) return -1;
        char *s = value_to_cstring(vm, sv);
        Value tf = get_property(vm, exp, "test");
        if (vm_stopped(vm)) { free(s); return -1; }
        if (value_is_callable_value(tf)) {
            Value arg = v_str(s ? s : "");
            Value r = call_value(vm, tf, exp, 1, &arg);
            if (vm_stopped(vm)) { free(s); return -1; }
            int ok = value_to_bool(r);
            if (!ok && why && cap) snprintf(why, cap, "The input did not match the regular expression /%s/. Input:\n\n'%s'",
                (exp.u.o->regex_pattern ? exp.u.o->regex_pattern : ""), s ? s : "");
            free(s);
            return ok;
        }
        free(s);
        return 0;
    }
    if (value_is_callable_value(exp)) {
        Value proto = get_property(vm, exp, "prototype");
        if (vm_stopped(vm)) return -1;
        if (proto.t == V_OBJ && proto.u.o && err.t == V_OBJ && err.u.o && proto.u.o->type == OBJ_OBJECT) {
            for (Obj *q = err.u.o->proto; q; q = q->proto) if (q == proto.u.o) return 1;
        }
        /* Constructor check first (prototype chain), then plain validator function. */
        int is_ctor = 0;
        if (proto.t == V_OBJ && proto.u.o) {
            Prop *cp = obj_find_prop(proto.u.o, "constructor");
            if (cp && !cp->accessor && cp->val.t == V_OBJ && cp->val.u.o == exp.u.o) is_ctor = 1;
            if (exp.u.o->type == OBJ_NATIVE && !strcmp(exp.u.o->name ? exp.u.o->name : "", "Error")) is_ctor = 1;
        }
        if (is_ctor) {
            if (why && cap) {
                Value en = (err.t == V_OBJ && err.u.o) ? get_property(vm, err, "constructor") : v_undef();
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); en = v_undef(); }
                const char *enm = (en.t == V_OBJ && en.u.o && en.u.o->name) ? en.u.o->name : "Object";
                snprintf(why, cap, "The error is expected to be an instance of \"%s\". Received \"%s\"", exp.u.o->name ? exp.u.o->name : "Object", enm);
            }
            return 0;
        }
        Value r = call_value(vm, exp, v_undef(), 1, &err);
        if (vm_stopped(vm)) return -1;
        int ok = value_to_bool(r);
        if (!ok && why && cap) snprintf(why, cap, "The validation function is expected to return \"true\". Received %s", ok ? "true" : "false");
        return ok;
    }
    if (exp.t == V_OBJ && exp.u.o) {
        Obj *eo = exp.u.o;
        if (eo->type == OBJ_ARRAY) { if (why && cap) snprintf(why, cap, "The error did not match expected validation"); return 0; }
        for (Prop *p = eo->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001' || !p->enumerable || !strncmp(p->key, "Symbol.", 7)) continue;
            Value ev = get_property(vm, exp, p->key);
            if (vm_stopped(vm)) return -1;
            Value av = get_property(vm, err, p->key);
            if (vm_stopped(vm)) return -1;
            if (!modn_deep_eq_rec(vm, av, ev, 0)) {
                if (why && cap) snprintf(why, cap, "Expected values to be strictly deep-equal");
                return 0;
            }
        }
        return 1;
    }
    char desc[160];
    modn_assert_type_desc(exp, desc, sizeof(desc));
    if (why && cap) snprintf(why, cap, "The \"error\" argument must be of type function or an instance of Error, RegExp, or Object. Received %s", desc);
    return -2;
}
static void modn_assert_fail_msg(VM *vm, Value msgv, const char *def, char *out, size_t cap) {
    if (msgv.t != V_UNDEF && msgv.t != V_NULL) {
        char *s = value_to_cstring(vm, value_to_string(vm, msgv));
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); s = NULL; }
        if (s && *s) {
            size_t dl = strlen(def);
            while (dl > 0 && def[dl - 1] == '.') dl--;
            snprintf(out, cap, "%.*s: %s", (int)dl, def, s);
            free(s); return;
        }
        free(s);
    }
    snprintf(out, cap, "%s", def);
}
static void modn_assert_reject_with(VM *vm, Obj *p, const char *msg, Value actual, Value expected, const char *op) {
    modn_assert_fail(vm, msg, actual, expected, op);
    Value err = vm->thrown;
    vm->thrown = v_undef(); vm->throwing = 0;
    promise_settle(vm, p, 2, err);
}
static Value modn_assert_rejects_settled(VM *vm, Obj *fn, int fulfilled, Value v) {
    Value data = (fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o) ? fn->helper_items : v_undef();
    if (data.t != V_OBJ || !data.u.o) return v_undef();
    Value pv = get_property(vm, data, "\001promise");
    Value exp = get_property(vm, data, "\001expected");
    Value msgv = get_property(vm, data, "\001message");
    Value opv = get_property(vm, data, "\001op");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (pv.t != V_OBJ || !pv.u.o) return v_undef();
    Obj *p = pv.u.o;
    int is_dnr = (opv.t == V_STR && opv.u.s && !strcmp(opv.u.s, "doesNotReject"));
    if (fulfilled) {
        if (is_dnr) { promise_resolve_value(vm, p, v_undef()); return v_undef(); }
        char msg[512]; modn_assert_fail_msg(vm, msgv, "Missing expected rejection.", msg, sizeof(msg));
        modn_assert_reject_with(vm, p, msg, v, exp, "rejects");
        return v_undef();
    }
    if (is_dnr) {
        char base[512], em[256] = "";
        if (v.t == V_OBJ && v.u.o) {
            Value m = get_property(vm, v, "message");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); m = v_undef(); }
            if (m.t == V_STR && m.u.s) snprintf(em, sizeof(em), "%s", m.u.s);
            else if (m.t != V_UNDEF) { char *s = value_to_cstring(vm, value_to_string(vm, m)); if (s) { snprintf(em, sizeof(em), "%s", s); free(s); } }
        }
        snprintf(base, sizeof(base), "Got unwanted rejection.\nActual message: \"%s\"", em);
        if (msgv.t != V_UNDEF && msgv.t != V_NULL) {
            char *s = value_to_cstring(vm, value_to_string(vm, msgv));
            if (s && *s) { char tmp[512]; snprintf(tmp, sizeof(tmp), "%s: %s", base, s); snprintf(base, sizeof(base), "%s", tmp); }
            free(s);
        }
        modn_assert_reject_with(vm, p, base, v, v_undef(), "doesNotReject");
        return v_undef();
    }
    if (exp.t == V_UNDEF || exp.t == V_NULL) { promise_resolve_value(vm, p, v_undef()); return v_undef(); }
    char why[640];
    int ma = modn_assert_match_error(vm, v, exp, why, sizeof(why));
    if (ma == -1) {
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_undef();
    }
    if (ma == 1) { promise_resolve_value(vm, p, v_undef()); return v_undef(); }
    if (ma == -2) {
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", why);
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_undef();
    }
    char msg[640];
    if (msgv.t != V_UNDEF && msgv.t != V_NULL) {
        char *s = value_to_cstring(vm, value_to_string(vm, msgv));
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); s = NULL; }
        if (s && *s) snprintf(msg, sizeof(msg), "%s: %s", why[0] ? why : "The error did not match expected validation", s);
        else snprintf(msg, sizeof(msg), "%s", why[0] ? why : "The error did not match expected validation");
        free(s);
    } else snprintf(msg, sizeof(msg), "%s", why[0] ? why : "The error did not match expected validation");
    modn_assert_reject_with(vm, p, msg, v, exp, "rejects");
    return v_undef();
}
static Value modn_assert_async_impl(VM *vm, int argc, Value *argv, int is_dnr) {
    Value fnv = argc > 0 ? argv[0] : v_undef();
    Obj *p = promise_new(vm);
    Value target = v_undef();
    if (value_is_callable_value(fnv)) {
        target = call_value(vm, fnv, v_undef(), 0, NULL);
        if (vm_stopped(vm)) {
            /* A synchronous throw from the async function rejects the returned promise. */
            Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; vm->failed = 0;
            promise_settle(vm, p, 2, err);
            return v_obj(p);
        }
    } else if (fnv.t == V_OBJ && fnv.u.o && fnv.u.o->type == OBJ_PROMISE) {
        target = fnv;
    } else {
        char desc[160], msg[320];
        modn_assert_type_desc(fnv, desc, sizeof(desc));
        snprintf(msg, sizeof(msg), "The \"promiseFn\" argument must be of type function or an instance of Promise. Received %s", desc);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    int msgidx = is_dnr ? 1 : 2;
    Value exp = (!is_dnr && argc > 1) ? argv[1] : v_undef();
    Value msgv = argc > msgidx ? argv[msgidx] : v_undef();
    if (exp.t != V_UNDEF && !(exp.t == V_OBJ && exp.u.o && (exp.u.o->type == OBJ_REGEXP || exp.u.o->type == OBJ_FUNC || exp.u.o->type == OBJ_NATIVE || exp.u.o->type == OBJ_ERROR || exp.u.o->type == OBJ_OBJECT))) {
        char desc[160], msg[360]; modn_assert_type_desc(exp, desc, sizeof(desc));
        snprintf(msg, sizeof(msg), "The \"error\" argument must be of type function or an instance of Error, RegExp, or Object. Received %s", desc);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    Value thenv = get_property(vm, target, "then");
    if (vm_stopped(vm)) {
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    if (!value_is_callable_value(thenv)) {
        char desc[160], msg[320]; modn_assert_type_desc(target, desc, sizeof(desc));
        snprintf(msg, sizeof(msg), "The \"promiseFn\" argument must be of type function or an instance of Promise. Received %s", desc);
        modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
        promise_settle(vm, p, 2, err);
        return v_obj(p);
    }
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(6018));
    obj_set(h, "\001promise", v_obj(p));
    obj_set(h, "\001expected", exp);
    obj_set(h, "\001message", msgv);
    obj_set(h, "\001op", v_str(is_dnr ? "doesNotReject" : "rejects"));
    Value okf = modn_new_fn("assertRejectsFulfilled", 6018);
    Value nof = modn_new_fn("assertRejectsRejected", 6019);
    if (okf.t == V_OBJ && okf.u.o) okf.u.o->helper_items = v_obj(h);
    if (nof.t == V_OBJ && nof.u.o) nof.u.o->helper_items = v_obj(h);
    Value ta[2] = { okf, nof };
    call_value(vm, thenv, target, 2, ta);
    if (vm_stopped(vm)) {
        Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; vm->failed = 0;
        promise_settle(vm, p, 2, err);
    }
    return v_obj(p);
}
static void modn_assert_message(VM *vm, int argc, Value *argv, int msgidx, const char *def, char *out, size_t cap) {
    if (argc > msgidx && argv[msgidx].t != V_UNDEF && argv[msgidx].t != V_STR) {
        char *s = value_to_cstring(vm, value_to_string(vm, argv[msgidx]));
        if (s && *s) { snprintf(out, cap, "%s", s); free(s); return; }
        free(s);
    } else if (argc > msgidx && argv[msgidx].t == V_STR && argv[msgidx].u.s && *argv[msgidx].u.s) {
        snprintf(out, cap, "%s", argv[msgidx].u.s); return;
    }
    snprintf(out, cap, "%s", def);
}
static Value modn_assert_fail(VM *vm, const char *msg, Value actual, Value expected, const char *op) {
    Obj *e = obj_new(OBJ_ERROR);
    Obj *g = vm->global;
    if (g) {
        Value cv = get_property(vm, v_obj(g), "\001assert_ctor");
        if (vm_stopped(vm)) { if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; } }
        else if (cv.t == V_OBJ && cv.u.o) {
            Value pv = get_property(vm, cv, "prototype");
            if (pv.t == V_OBJ && pv.u.o) e->proto = pv.u.o;
        }
    }
    obj_set(e, "name", v_str("AssertionError"));
    obj_set(e, "message", v_str(msg ? msg : "Assertion failed"));
    obj_set(e, "code", v_str("ERR_ASSERTION"));
    obj_set(e, "actual", actual);
    obj_set(e, "expected", expected);
    obj_set(e, "operator", v_str(op ? op : "assert"));
    obj_set(e, "generatedMessage", v_bool(1));
    vm->thrown = v_obj(e); vm->throwing = 1;
    return v_undef();
}
static Value modn_assert_ctor(VM *vm, int argc, Value *argv) {
    Value opts = argc > 0 ? argv[0] : v_undef();
    char msg[512] = "Assertion failed";
    if (opts.t == V_OBJ && opts.u.o) {
        Value mv = get_property(vm, opts, "message");
        if (mv.t == V_STR && mv.u.s) snprintf(msg, sizeof(msg), "%s", mv.u.s);
        else if (mv.t != V_UNDEF) { char *s = value_to_cstring(vm, value_to_string(vm, mv)); if (s) { snprintf(msg, sizeof(msg), "%s", s); free(s); } }
    } else if (opts.t == V_STR && opts.u.s) snprintf(msg, sizeof(msg), "%s", opts.u.s);
    Obj *e = obj_new(OBJ_ERROR);
    if (vm->active_native) {
        Value pv = get_property(vm, v_obj(vm->active_native), "prototype");
        if (pv.t == V_OBJ && pv.u.o) e->proto = pv.u.o;
    }
    obj_set(e, "name", v_str("AssertionError")); obj_set(e, "message", v_str(msg)); obj_set(e, "code", v_str("ERR_ASSERTION"));
    if (opts.t == V_OBJ && opts.u.o) {
        Value av = get_property(vm, opts, "actual"), ev = get_property(vm, opts, "expected"), ov = get_property(vm, opts, "operator");
        obj_set(e, "actual", av); obj_set(e, "expected", ev); if (ov.t != V_UNDEF) obj_set(e, "operator", ov);
    }
    return v_obj(e);
}
static Obj *modn_ct_proto(VM *vm);
static void modn_assert_fn_meta(Obj *f, const char *name, double len) {
    if (!f) return;
    if (name) { free(f->name); f->name = xstrdup(name); }
    Prop *lp = obj_find_prop(f, "length");
    if (lp) lp->val = v_num(len);
    else obj_define_data(f, "length", v_num(len), 0, 0, 1);
    Prop *np = obj_find_prop(f, "name");
    if (np) np->val = v_str(f->name ? f->name : "");
    else obj_define_data(f, "name", v_str(f->name ? f->name : ""), 0, 0, 1);
}
static Obj *modn_make_assert(VM *vm) {
    Obj *fn = modn_new_fn("assert", 6000).u.o;
    Obj *ctor = modn_new_fn("AssertionError", 6005).u.o;
    Obj *eproto = obj_new(OBJ_OBJECT);
    Value er = env_get_checked(vm->global, "Error", 0);
    if (er.t == V_OBJ && er.u.o) {
        Value ep = get_property(vm, er, "prototype");
        if (ep.t == V_OBJ && ep.u.o) eproto->proto = ep.u.o;
    }
    obj_set(ctor, "prototype", v_obj(eproto)); obj_set(eproto, "constructor", v_obj(ctor));
    { Prop *cp = obj_find_prop(eproto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(fn, "AssertionError", v_obj(ctor));
    if (vm->global) obj_define_data(vm->global, "\001assert_ctor", v_obj(ctor), 1, 0, 1);
    const char *names[] = {"ok","equal","notEqual","strictEqual","notStrictEqual","deepEqual","deepStrictEqual","notDeepEqual","notDeepStrictEqual","throws","doesNotThrow","fail","ifError","match","doesNotMatch","rejects","doesNotReject","deepEqual","partialDeepStrictEqual",NULL};
    for (int i = 0; names[i]; i++) modn_def(fn, names[i], 6000);
    obj_set(fn, "ok", v_obj(fn));
    Obj *strict = modn_new_fn("strict", 6000).u.o;
    obj_set(strict, "ok", v_obj(strict));
    const char *snames[] = {"equal","notEqual","deepEqual","notDeepEqual","throws","doesNotThrow","fail","ifError","match","doesNotMatch","rejects","doesNotReject",NULL};
    for (int i = 0; snames[i]; i++) modn_def(strict, snames[i], 6000);
    obj_set(strict, "equal", modn_new_fn("strictEqual", 6000));
    obj_set(strict, "deepEqual", modn_new_fn("deepStrictEqual", 6000));
    obj_set(strict, "AssertionError", v_obj(ctor));
    /* Assert + CallTracker compatibility (Node assert/strict shares these keys) */
    Obj *assert_alias = modn_new_fn("Assert", 6000).u.o;
    function_define_meta(assert_alias, "Assert", 1);
    Obj *ctp = modn_ct_proto(vm);
    Value ctctor = get_property(vm, v_obj(ctp), "constructor");
    obj_set(fn, "CallTracker", ctctor);
    obj_set(fn, "Assert", v_obj(assert_alias));
    obj_set(strict, "CallTracker", ctctor);
    obj_set(strict, "Assert", v_obj(assert_alias));
    obj_set(strict, "strictEqual", modn_new_fn("strictEqual", 6000));
    obj_set(strict, "notStrictEqual", modn_new_fn("notStrictEqual", 6000));
    obj_set(strict, "deepStrictEqual", modn_new_fn("deepStrictEqual", 6000));
    obj_set(strict, "notDeepStrictEqual", modn_new_fn("notDeepStrictEqual", 6000));
    obj_set(strict, "partialDeepStrictEqual", modn_new_fn("partialDeepStrictEqual", 6000));
    obj_set(strict, "strict", v_obj(strict));
    obj_set(fn, "strict", v_obj(strict));
    modn_assert_fn_meta(fn, "ok", 0);
    modn_assert_fn_meta(strict, "strict", 0);
    {
        static const struct { const char *n; int l; } ametas[] = {
            {"equal",3},{"notEqual",3},{"strictEqual",3},{"notStrictEqual",3},{"deepEqual",3},
            {"deepStrictEqual",3},{"notDeepEqual",3},{"notDeepStrictEqual",3},{"throws",1},
            {"doesNotThrow",1},{"fail",5},{"ifError",1},{"match",3},{"doesNotMatch",3},
            {"rejects",1},{"doesNotReject",1},{"partialDeepStrictEqual",3},{NULL,0}
        };
        for (int ai = 0; ametas[ai].n; ai++) {
            Value av = get_property(vm, v_obj(fn), ametas[ai].n);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (av.t == V_OBJ && av.u.o) modn_assert_fn_meta(av.u.o, ametas[ai].n, ametas[ai].l);
            Value sv = get_property(vm, v_obj(strict), ametas[ai].n);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (sv.t == V_OBJ && sv.u.o) modn_assert_fn_meta(sv.u.o, ametas[ai].n, ametas[ai].l);
        }
    }
    {
        Obj *ap = obj_new(OBJ_OBJECT);
        if (vm->object_proto) ap->proto = vm->object_proto;
        obj_define_data(ap, "constructor", v_obj(fn), 1, 0, 1);
        obj_define_data(fn, "prototype", v_obj(ap), 1, 0, 0);
        Obj *sp = obj_new(OBJ_OBJECT);
        if (vm->object_proto) sp->proto = vm->object_proto;
        obj_define_data(sp, "constructor", v_obj(strict), 1, 0, 1);
        obj_define_data(strict, "prototype", v_obj(sp), 1, 0, 0);
    }
    return fn;
}

/* ===================== Node buffer / Buffer ===================== */
enum { MODB_ENC_UTF8 = 1, MODB_ENC_UTF16LE = 2, MODB_ENC_LATIN1 = 3, MODB_ENC_ASCII = 4, MODB_ENC_HEX = 5, MODB_ENC_B64 = 6, MODB_ENC_B64URL = 7 };
static Obj *g_modb_proto_cache = NULL;
static Obj *modb_proto_obj(VM *vm) {
    if (!vm || !vm->global) return NULL;
    Value pv = env_get(vm->global, "\001buffer_proto");
    if (pv.t == V_OBJ && pv.u.o) { g_modb_proto_cache = pv.u.o; return pv.u.o; }
    Value zv = v_num(0);
    Value bv = make_typed_array(vm, B_UINT8ARRAY, 1, &zv);
    if (bv.t != V_OBJ || !bv.u.o) return NULL;
    Obj *bp = bv.u.o;
    if (vm->ta_protos[1]) bp->proto = vm->ta_protos[1];
    env_define(vm->global, "\001buffer_proto", v_obj(bp));
    g_modb_proto_cache = bp;
    return bp;
}
static void modb_def_method(Obj *o, const char *name, double mode) {
    Value fv = modn_new_fn(name, mode);
    obj_set(o, name, fv);
    Prop *pr = obj_find_prop(o, name);
    if (pr) pr->enumerable = 0;
}
static Obj *modb_ctor_obj(VM *vm);
static int modb_is_buf_value(Value v) {
    if (v.t != V_OBJ || !v.u.o || v.u.o->ta_kind != 1) return 0;
    return g_modb_proto_cache && v.u.o->proto == g_modb_proto_cache;
}
static Value modb_mark(VM *vm, Obj *o) {
    if (!o) return v_undef();
    Obj *bp = modb_proto_obj(vm);
    if (bp) o->proto = bp;
    return v_obj(o);
}
static Value modb_alloc_raw(VM *vm, int n) {
    if (n < 0) n = 0;
    Value capv = v_num((double)n);
    Value v = make_typed_array(vm, B_UINT8ARRAY, 1, &capv);
    if (v.t != V_OBJ || !v.u.o) return v;
    return modb_mark(vm, v.u.o);
}
static unsigned char modb_byte_at(Obj *o, int i) {
    if (!o || !o->ta_buffer || i < 0 || i >= o->ta_length) return 0;
    Obj *b = ta_buffer_bytes(o->ta_buffer);
    int off = o->ta_offset + i;
    if (!b || off < 0 || off >= b->len) return 0;
    return (unsigned char)(((unsigned long long)value_to_number(b->items[off])) & 0xffu);
}
static void modb_byte_set(Obj *o, int i, unsigned char c) { ta_view_set_num(o, i, (double)c); }
static int modb_enc_id(const char *e) {
    if (!e || !*e) return MODB_ENC_UTF8;
    char b[32]; size_t n = strlen(e); if (n >= sizeof(b)) return 0;
    for (size_t i = 0; i <= n; i++) b[i] = (char)tolower((unsigned char)e[i]);
    if (!strcmp(b, "utf8") || !strcmp(b, "utf-8")) return MODB_ENC_UTF8;
    if (!strcmp(b, "utf16le") || !strcmp(b, "utf-16le") || !strcmp(b, "ucs2") || !strcmp(b, "ucs-2")) return MODB_ENC_UTF16LE;
    if (!strcmp(b, "latin1") || !strcmp(b, "binary")) return MODB_ENC_LATIN1;
    if (!strcmp(b, "ascii")) return MODB_ENC_ASCII;
    if (!strcmp(b, "hex")) return MODB_ENC_HEX;
    if (!strcmp(b, "base64")) return MODB_ENC_B64;
    if (!strcmp(b, "base64url")) return MODB_ENC_B64URL;
    return 0;
}
static int modb_enc_arg(VM *vm, int argc, Value *argv, int idx, int def) {
    if (idx >= argc || argv[idx].t == V_UNDEF || argv[idx].t == V_NULL) return def;
    if (argv[idx].t == V_STR) {
        int id = modb_enc_id(argv[idx].u.s ? argv[idx].u.s : "");
        if (!id) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", argv[idx].u.s ? argv[idx].u.s : ""); vm_throw_type(vm, msg); return 0; }
        return id;
    }
    return def;
}
static int modb_last_enc_arg(VM *vm, int argc, Value *argv, int from, int def) {
    for (int i = argc - 1; i >= from; i--) {
        if (argv[i].t == V_STR) {
            int id = modb_enc_id(argv[i].u.s ? argv[i].u.s : "");
            if (!id) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", argv[i].u.s ? argv[i].u.s : ""); vm_throw_type(vm, msg); return 0; }
            return id;
        }
    }
    return def;
}
static int modb_hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void modb_b64_encode(const unsigned char *p, int n, int url, int pad, Buf *out) {
    static const char tb_std[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char tb_url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char *tb = url ? tb_url : tb_std;
    int i = 0;
    while (i + 2 < n) {
        unsigned x = ((unsigned)p[i] << 16) | ((unsigned)p[i + 1] << 8) | (unsigned)p[i + 2];
        buf_putc(out, tb[(x >> 18) & 63]); buf_putc(out, tb[(x >> 12) & 63]);
        buf_putc(out, tb[(x >> 6) & 63]); buf_putc(out, tb[x & 63]);
        i += 3;
    }
    if (i < n) {
        unsigned x = (unsigned)p[i] << 16; int rem = n - i;
        if (rem == 2) x |= (unsigned)p[i + 1] << 8;
        buf_putc(out, tb[(x >> 18) & 63]); buf_putc(out, tb[(x >> 12) & 63]);
        if (pad || rem == 2) {
            buf_putc(out, rem == 2 ? tb[(x >> 6) & 63] : '=');
            if (pad) buf_putc(out, '=');
        } else if (rem == 2) {
            buf_putc(out, tb[(x >> 6) & 63]);
        }
    }
}
static void modb_b64_decode(const char *s, int url, Buf *out) {
    static const char tb_std[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char tb_url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char *tb = url ? tb_url : tb_std;
    unsigned long acc = 0; int bits = 0;
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        if (*p == '=') break;
        const char *q = strchr(tb, (int)*p);
        if (!q) continue;
        int v = (int)(q - tb);
        acc = (acc << 6) | (unsigned long)v; bits += 6;
        if (bits >= 8) { bits -= 8; buf_putc(out, (char)((acc >> bits) & 0xffu)); }
    }
}
static void modb_enc_str(const char *s, int enc, Buf *out) {
    size_t n = s ? strlen(s) : 0;
    if (enc == MODB_ENC_UTF8) {
        text_encode_utf8_string(s ? s : "", n, out);
        return;
    }
    if (enc == MODB_ENC_UTF16LE) {
        size_t u = string_utf16_length(s ? s : "");
        for (size_t i = 0; i < u; i++) {
            unsigned unit = 0; string_utf16_unit_at(s ? s : "", i, &unit);
            buf_putc(out, (char)(unit & 0xff)); buf_putc(out, (char)((unit >> 8) & 0xff));
        }
        return;
    }
    if (enc == MODB_ENC_LATIN1 || enc == MODB_ENC_ASCII) {
        size_t u = string_utf16_length(s ? s : "");
        for (size_t i = 0; i < u; i++) {
            unsigned unit = 0; string_utf16_unit_at(s ? s : "", i, &unit);
            buf_putc(out, (char)(unit & 0xff));
        }
        return;
    }
    if (enc == MODB_ENC_HEX) {
        size_t i = 0;
        while (i + 1 < n) {
            int hi = modb_hexval((unsigned char)s[i]), lo = modb_hexval((unsigned char)s[i + 1]);
            if (hi < 0 || lo < 0) break;
            buf_putc(out, (char)((hi << 4) | lo)); i += 2;
        }
        return;
    }
    if (enc == MODB_ENC_B64 || enc == MODB_ENC_B64URL) modb_b64_decode(s ? s : "", enc == MODB_ENC_B64URL, out);
}
static void modb_dec_utf8(const unsigned char *p, int n, Buf *out) {
    int i = 0;
    while (i < n) {
        unsigned b = p[i];
        if (b < 0x80) { string_append_wtf8_cp(out, b); i++; continue; }
        int need = 0; unsigned cp = 0, min = 0;
        if (b >= 0xC2 && b <= 0xDF) { need = 1; cp = b & 0x1F; min = 0x80; }
        else if (b >= 0xE0 && b <= 0xEF) { need = 2; cp = b & 0x0F; min = 0x800; }
        else if (b >= 0xF0 && b <= 0xF4) { need = 3; cp = b & 0x07; min = 0x10000; }
        else { string_append_wtf8_cp(out, 0xFFFD); i++; continue; }
        int j = 1;
        for (; j <= need; j++) {
            if (i + j >= n || (p[i + j] & 0xC0) != 0x80) break;
            cp = (cp << 6) | (p[i + j] & 0x3F);
        }
        if (j <= need) { string_append_wtf8_cp(out, 0xFFFD); i += j; continue; }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { string_append_wtf8_cp(out, 0xFFFD); i += need + 1; continue; }
        string_append_wtf8_cp(out, cp); i += need + 1;
    }
}
static void modb_dec_bytes(const unsigned char *p, int n, int enc, Buf *out) {
    if (enc == MODB_ENC_UTF8) { modb_dec_utf8(p, n, out); return; }
    if (enc == MODB_ENC_UTF16LE) {
        for (int i = 0; i + 1 < n; i += 2) {
            unsigned u = (unsigned)p[i] | ((unsigned)p[i + 1] << 8);
            if (u >= 0xD800 && u <= 0xDBFF && i + 3 < n) {
                unsigned lo = (unsigned)p[i + 2] | ((unsigned)p[i + 3] << 8);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    unsigned cp = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    string_append_wtf8_cp(out, cp); i += 2; continue;
                }
            }
            string_append_wtf8_cp(out, u);
        }
        return;
    }
    if (enc == MODB_ENC_LATIN1) { for (int i = 0; i < n; i++) string_append_wtf8_cp(out, p[i]); return; }
    if (enc == MODB_ENC_ASCII) { for (int i = 0; i < n; i++) string_append_wtf8_cp(out, p[i] & 0x7F); return; }
    if (enc == MODB_ENC_HEX) {
        static const char hx[] = "0123456789abcdef";
        for (int i = 0; i < n; i++) { buf_putc(out, hx[p[i] >> 4]); buf_putc(out, hx[p[i] & 15]); }
        return;
    }
    if (enc == MODB_ENC_B64 || enc == MODB_ENC_B64URL) {
        modb_b64_encode(p, n, enc == MODB_ENC_B64URL, enc == MODB_ENC_B64, out);
        return;
    }
}
static int modb_get_ta_bytes(VM *vm, Value v, unsigned char **out, int *outlen) {
    *out = NULL; *outlen = 0;
    if (v.t != V_OBJ || !v.u.o) return 0;
    Obj *o = v.u.o;
    if (o->ta_kind > 0 && o->ta_kind < 13) {
        Obj *b = o->ta_buffer ? ta_buffer_bytes(o->ta_buffer) : NULL;
        int n = o->ta_length * o->ta_esize;
        unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
        if (!p && n > 0) { vm_throw_type(vm, "Out of memory"); return 0; }
        for (int i = 0; i < n; i++) {
            int off = o->ta_offset + i;
            p[i] = (b && off >= 0 && off < b->len) ? (unsigned char)((unsigned long long)value_to_number(b->items[off]) & 0xffu) : 0;
        }
        *out = p; *outlen = n; return 1;
    }
    if (o->is_dataview) {
        Obj *b = o->dv_buffer ? ta_buffer_bytes(o->dv_buffer) : NULL;
        int n = o->dv_length;
        unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
        if (!p && n > 0) { vm_throw_type(vm, "Out of memory"); return 0; }
        for (int i = 0; i < n; i++) {
            int off = o->dv_offset + i;
            p[i] = (b && off >= 0 && off < b->len) ? (unsigned char)((unsigned long long)value_to_number(b->items[off]) & 0xffu) : 0;
        }
        *out = p; *outlen = n; return 1;
    }
    if (o->is_arraybuffer) {
        Obj *b = ta_buffer_bytes(o);
        int n = b ? b->len : 0;
        unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
        if (!p && n > 0) { vm_throw_type(vm, "Out of memory"); return 0; }
        for (int i = 0; i < n; i++) p[i] = (unsigned char)((unsigned long long)value_to_number(b->items[i]) & 0xffu);
        *out = p; *outlen = n; return 1;
    }
    return 0;
}
static int modb_size_arg(VM *vm, Value v, int *out) {
    double d = value_to_number(v);
    if (!isfinite(d) || d < 0 || floor(d) != d || d > 100000000.0) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"size\" is out of range.");
        return 0;
    }
    *out = (int)d; return 1;
}
static int modb_off_arg(VM *vm, Value v, const char *what, int *out) {
    double d = value_to_number(v);
    if (!isfinite(d) || d < 0 || floor(d) != d || d > 100000000.0) {
        char msg[160]; snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range.", what ? what : "offset");
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
        return 0;
    }
    *out = (int)d; return 1;
}
static int modb_int_range(VM *vm, Value v, double lo, double hi) {
    double d = value_to_number(v);
    if (!isfinite(d) || d < lo || d > hi || floor(d) != d) {
        modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"value\" is out of range.");
        return 0;
    }
    return 1;
}
static Value modb_from_value(VM *vm, Value v, int argc, Value *argv) {
    if (v.t == V_STR) {
        int enc = MODB_ENC_UTF8;
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            if (argv[1].t == V_STR) {
                enc = modb_enc_id(argv[1].u.s ? argv[1].u.s : "");
                if (!enc) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", argv[1].u.s ? argv[1].u.s : ""); vm_throw_type(vm, msg); return v_undef(); }
            }
        }
        Buf b; buf_init(&b); modb_enc_str(v.u.s ? v.u.s : "", enc, &b);
        Value out = modb_alloc_raw(vm, (int)b.len);
        if (vm_stopped(vm)) { free(b.data); return v_undef(); }
        Obj *o = out.t == V_OBJ ? out.u.o : NULL;
        if (o) for (size_t i = 0; i < b.len; i++) modb_byte_set(o, (int)i, (unsigned char)b.data[i]);
        free(b.data); return out;
    }
    if (v.t != V_OBJ || !v.u.o) {
        vm_throw_type(vm, "The first argument must be of type string or an instance of Buffer, ArrayBuffer, Array, or Array-like Object.");
        return v_undef();
    }
    Obj *o = v.u.o;
    if (o->is_arraybuffer) {
        Obj *raw = ta_buffer_bytes(o);
        int blen = raw ? raw->len : 0, off = 0, len = -1;
        if (argc > 1 && argv[1].t != V_UNDEF) {
            if (!modb_off_arg(vm, argv[1], "offset", &off)) return v_undef();
        }
        if (argc > 2 && argv[2].t != V_UNDEF) {
            if (!modb_off_arg(vm, argv[2], "length", &len)) return v_undef();
        }
        if (off > blen) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"offset\" is out of range."); return v_undef(); }
        if (len < 0) len = blen - off;
        if (len > blen - off) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"length\" is out of range."); return v_undef(); }
        Obj *view = ta_new_view(vm, 1, o, off, len);
        return modb_mark(vm, view);
    }
    if (o->is_dataview || o->ta_kind > 0) {
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, v, &p, &n)) { vm_throw_type(vm, "The first argument must be of type string or an instance of Buffer, ArrayBuffer, Array, or Array-like Object."); return v_undef(); }
        Value out = modb_alloc_raw(vm, n);
        Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
        if (bo) for (int i = 0; i < n; i++) modb_byte_set(bo, i, p[i]);
        free(p); return out;
    }
    if (o->type == OBJ_ARRAY) {
        int n = o->len;
        Value out = modb_alloc_raw(vm, n);
        Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
        if (bo) for (int i = 0; i < n; i++) {
            Value item = o->items[i];
            double d = item.t == V_UNDEF ? 0 : value_to_number(item);
            modb_byte_set(bo, i, (unsigned char)(((long long)d) & 0xff));
        }
        return out;
    }
    Value lv = get_property(vm, v, "length");
    if (vm_stopped(vm)) return v_undef();
    int n = 0;
    if (lv.t != V_UNDEF) {
        double d = value_to_number(lv);
        if (!isfinite(d) || d < 0 || d > 100000000.0) d = 0;
        n = (int)d;
    }
    Value out = modb_alloc_raw(vm, n);
    Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
    if (bo) for (int i = 0; i < n; i++) {
        char key[32]; snprintf(key, sizeof(key), "%d", i);
        Value item = get_property(vm, v, key);
        if (vm_stopped(vm)) return v_undef();
        double d = item.t == V_UNDEF ? 0 : value_to_number(item);
        modb_byte_set(bo, i, (unsigned char)(((long long)d) & 0xff));
    }
    return out;
}
static Obj *modb_receiver(VM *vm, Value thisv, const char *meth) {
    if (thisv.t == V_OBJ && thisv.u.o && thisv.u.o->ta_kind == 1) return thisv.u.o;
    char msg[160]; snprintf(msg, sizeof(msg), "The \"this\" value must be an instance of Buffer for %s", meth ? meth : "method");
    vm_throw_type(vm, msg); return NULL;
}
static int modb_range(VM *vm, Obj *o, int off, int size) {
    if (off < 0 || size < 0 || off + size > o->ta_length) {
        modn_throw_code(vm, "RangeError", "ERR_BUFFER_OUT_OF_BOUNDS", "Attempt to access memory outside buffer bounds");
        return 0;
    }
    return 1;
}
static void modb_put_u(Obj *o, int off, unsigned long long raw, int size, int le) {
    for (int j = 0; j < size; j++) {
        int sh = le ? (8 * j) : (8 * (size - 1 - j));
        modb_byte_set(o, off + j, (unsigned char)((raw >> sh) & 0xffu));
    }
}
static unsigned long long modb_get_u(Obj *o, int off, int size, int le) {
    unsigned long long raw = 0;
    for (int j = 0; j < size; j++) {
        int sh = le ? (8 * j) : (8 * (size - 1 - j));
        raw |= ((unsigned long long)modb_byte_at(o, off + j)) << sh;
    }
    return raw;
}
static Value modb_big_from_raw(VM *vm, unsigned long long raw, int sign) {
    char buf[64];
    if (sign) snprintf(buf, sizeof(buf), "%lld", (long long)(int64_t)raw);
    else snprintf(buf, sizeof(buf), "%llu", (unsigned long long)raw);
    return bigint_from_cstr(vm, buf, NULL);
}
static int modb_big_raw(VM *vm, Value v, int sign, unsigned long long *out) {
    if (!big_is(v)) { vm_throw_type(vm, "The \"value\" argument must be of type bigint."); return 0; }
    char *s = value_to_cstring(vm, v);
    if (!s) return 0;
    errno = 0;
    if (sign) *out = (unsigned long long)strtoll(s, NULL, 10);
    else *out = strtoull(s, NULL, 10);
    free(s); return 1;
}
static Value modb_buf_index_search(VM *vm, Obj *o, int argc, Value *argv, int last) {
    if (argc < 1) { vm_throw_type(vm, "The \"value\" argument must be of type string or an instance of Buffer, TypedArray, or DataView."); return v_undef(); }
    unsigned char needle[256]; int nlen = 0; unsigned char *heap = NULL;
    Value val = argv[0];
    if (val.t == V_NUM) {
        double d = value_to_number(val);
        needle[0] = (unsigned char)(((long long)d) & 0xff); nlen = 1;
    } else if (val.t == V_STR) {
        int enc = modb_last_enc_arg(vm, argc, argv, 1, MODB_ENC_UTF8);
        if (vm_stopped(vm)) return v_undef();
        Buf b; buf_init(&b); modb_enc_str(val.u.s ? val.u.s : "", enc, &b);
        if ((int)b.len > (int)sizeof(needle)) { heap = (unsigned char *)b.data; nlen = (int)b.len; }
        else { nlen = (int)b.len; if (nlen) memcpy(needle, b.data, (size_t)nlen); free(b.data); }
    } else if (val.t == V_OBJ) {
        if (!modb_get_ta_bytes(vm, val, &heap, &nlen)) {
            vm_throw_type(vm, "The \"value\" argument must be of type string or an instance of Buffer, TypedArray, or DataView.");
            return v_undef();
        }
    } else {
        double d = value_to_number(val);
        needle[0] = (unsigned char)(((long long)d) & 0xff); nlen = 1;
    }
    const unsigned char *np = heap ? heap : needle;
    int len = o->ta_length;
    int offset = last ? len : 0;
    if (argc > 1) {
        if (argv[1].t == V_STR) { /* encoding only */ }
        else if (argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            double d = value_to_number(argv[1]);
            if (!isfinite(d)) d = last ? len : 0;
            offset = (int)d;
            if (offset < 0) offset = last ? len + offset : 0;
            if (offset > len) offset = len;
        }
    }
    if (last && argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL && argv[2].t != V_STR) {
        double d = value_to_number(argv[2]);
        if (isfinite(d)) { offset = (int)d; if (offset < 0) offset = len + offset; if (offset > len) offset = len; }
    }
    int found = -1;
    if (nlen == 0) found = offset;
    else if (!last) {
        int maxs = len - nlen;
        for (int i = offset; i <= maxs; i++) {
            int ok = 1;
            for (int j = 0; j < nlen; j++) if (modb_byte_at(o, i + j) != np[j]) { ok = 0; break; }
            if (ok) { found = i; break; }
        }
    } else {
        int start = offset; if (start > len - nlen) start = len - nlen;
        for (int i = start; i >= 0; i--) {
            int ok = 1;
            for (int j = 0; j < nlen; j++) if (modb_byte_at(o, i + j) != np[j]) { ok = 0; break; }
            if (ok) { found = i; break; }
        }
    }
    if (heap) free(heap);
    return v_num((double)found);
}
static Value modb_proto_native(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *fn = vm->active_native;
    const char *name = (fn && fn->name) ? fn->name : "";
    Obj *o = modb_receiver(vm, thisv, name);
    if (!o) return v_undef();
    int len = o->ta_length;
    if (!strcmp(name, "toString")) {
        int enc = modb_enc_arg(vm, argc, argv, 0, MODB_ENC_UTF8);
        if (vm_stopped(vm)) return v_undef();
        int start = 0, end = len;
        if (argc > 1 && argv[1].t != V_UNDEF) { double d = value_to_number(argv[1]); if (isfinite(d)) start = (int)d; }
        if (argc > 2 && argv[2].t != V_UNDEF) { double d = value_to_number(argv[2]); if (isfinite(d)) end = (int)d; }
        if (start < 0) start = 0; if (end > len) end = len; if (start > len) start = len; if (end < 0) end = 0;
        if (end <= start) return v_str("");
        int n = end - start; unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
        for (int i = 0; i < n; i++) p[i] = modb_byte_at(o, start + i);
        Buf b; buf_init(&b); modb_dec_bytes(p, n, enc, &b); free(p);
        return v_str_take(buf_take(&b));
    }
    if (!strcmp(name, "write")) {
        if (argc < 1) { vm_throw_type(vm, "The \"string\" argument must be of type string."); return v_undef(); }
        Value sv = value_to_string(vm, argv[0]); if (vm_stopped(vm)) return v_undef();
        char *str = value_to_cstring(vm, sv); if (!str) return v_undef();
        int offset = 0, length = -1, enc = MODB_ENC_UTF8;
        if (argc > 1) {
            if (argv[1].t == V_STR) enc = modb_enc_arg(vm, argc, argv, 1, MODB_ENC_UTF8);
            else if (argv[1].t != V_UNDEF) { if (!modb_off_arg(vm, argv[1], "offset", &offset)) { free(str); return v_undef(); } }
        }
        if (argc > 2) {
            if (argv[2].t == V_STR) enc = modb_enc_arg(vm, argc, argv, 2, MODB_ENC_UTF8);
            else if (argv[2].t != V_UNDEF) { if (!modb_off_arg(vm, argv[2], "length", &length)) { free(str); return v_undef(); } }
        }
        if (argc > 3 && argv[3].t != V_UNDEF) enc = modb_enc_arg(vm, argc, argv, 3, MODB_ENC_UTF8);
        if (vm_stopped(vm)) { free(str); return v_undef(); }
        if (offset > len) { free(str); modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"offset\" is out of range."); return v_undef(); }
        if (length < 0) length = len - offset;
        if (length > len - offset) { free(str); modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"length\" is out of range."); return v_undef(); }
        Buf b; buf_init(&b); modb_enc_str(str, enc, &b); free(str);
        int n = (int)b.len; if (n > length) n = length;
        for (int i = 0; i < n; i++) modb_byte_set(o, offset + i, (unsigned char)b.data[i]);
        free(b.data); return v_num((double)n);
    }
    if (!strcmp(name, "slice") || !strcmp(name, "subarray")) {
        int s = 0, e = len;
        if (argc > 0 && argv[0].t != V_UNDEF) { double d = value_to_number(argv[0]); if (isfinite(d)) s = (int)d; }
        if (argc > 1 && argv[1].t != V_UNDEF) { double d = value_to_number(argv[1]); if (isfinite(d)) e = (int)d; }
        if (s < 0) s += len; if (e < 0) e += len;
        if (s < 0) s = 0; if (e > len) e = len; if (s > len) s = len; if (e < s) e = s;
        if (!o->ta_buffer) {
            Value out = modb_alloc_raw(vm, e - s); Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
            if (bo) for (int i = s; i < e; i++) modb_byte_set(bo, i - s, modb_byte_at(o, i));
            return out;
        }
        Obj *view = ta_new_view(vm, 1, o->ta_buffer, o->ta_offset + s, e - s);
        return modb_mark(vm, view);
    }
    if (!strcmp(name, "fill")) {
        unsigned char pat[512]; int plen = 0; unsigned char *heap = NULL; unsigned char single = 0; int mode = 0;
        if (argc < 1 || argv[0].t == V_UNDEF) { mode = 1; single = 0; }
        else if (argv[0].t == V_NUM) { mode = 1; double d = value_to_number(argv[0]); single = (unsigned char)(((long long)d) & 0xff); }
        else if (argv[0].t == V_STR) {
            int enc = modb_last_enc_arg(vm, argc, argv, 1, MODB_ENC_UTF8); if (vm_stopped(vm)) return v_undef();
            Buf b; buf_init(&b); modb_enc_str(argv[0].u.s ? argv[0].u.s : "", enc, &b); plen = (int)b.len;
            if (plen > (int)sizeof(pat)) { heap = (unsigned char *)b.data; } else if (plen > 0) memcpy(pat, b.data, (size_t)plen);
            if (heap) {} else free(b.data);
            if (!plen) { single = 0; mode = 1; }
        } else if (argv[0].t == V_OBJ) {
            if (!modb_get_ta_bytes(vm, argv[0], &heap, &plen)) { vm_throw_type(vm, "The \"value\" argument must be of type string or an instance of Buffer or Uint8Array."); return v_undef(); }
            if (plen > 0 && plen <= (int)sizeof(pat)) { memcpy(pat, heap, (size_t)plen); free(heap); heap = NULL; }
            if (!plen) single = 0;
        } else { mode = 1; single = (unsigned char)(((long long)value_to_number(argv[0])) & 0xff); }
        int start = 0, end = len;
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_STR) { double d = value_to_number(argv[1]); if (isfinite(d)) start = (int)d; }
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_STR) { double d = value_to_number(argv[2]); if (isfinite(d)) end = (int)d; }
        if (start < 0) start += len; if (end < 0) end += len; if (start < 0) start = 0; if (end > len) end = len; if (start > len) start = len; if (end < start) end = start;
        if (mode == 1) { for (int i = start; i < end; i++) modb_byte_set(o, i, single); }
        else {
            const unsigned char *pp = heap ? heap : pat;
            for (int i = start; i < end; i++) modb_byte_set(o, i, pp[(i - start) % plen]);
        }
        if (heap) free(heap);
        return v_obj(o);
    }
    if (!strcmp(name, "copy")) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->ta_kind != 1) { vm_throw_type(vm, "The \"target\" argument must be an instance of Buffer or Uint8Array."); return v_undef(); }
        Obj *t = argv[0].u.o; int tlen = t->ta_length;
        int tstart = 0, sstart = 0, send = len;
        if (argc > 1 && argv[1].t != V_UNDEF) { double d = value_to_number(argv[1]); if (isfinite(d)) tstart = (int)d; }
        if (argc > 2 && argv[2].t != V_UNDEF) { double d = value_to_number(argv[2]); if (isfinite(d)) sstart = (int)d; }
        if (argc > 3 && argv[3].t != V_UNDEF) { double d = value_to_number(argv[3]); if (isfinite(d)) send = (int)d; }
        if (tstart < 0) tstart = 0; if (sstart < 0) sstart = 0; if (send > len) send = len;
        if (send < sstart) send = sstart; if (tstart > tlen) tstart = tlen;
        int n = send - sstart; if (n > tlen - tstart) n = tlen - tstart; if (n < 0) n = 0;
        for (int i = 0; i < n; i++) modb_byte_set(t, tstart + i, modb_byte_at(o, sstart + i));
        return v_num((double)n);
    }
    if (!strcmp(name, "equals")) {
        if (argc < 1 || argv[0].t != V_OBJ) { vm_throw_type(vm, "The \"otherBuffer\" argument must be an instance of Buffer or Uint8Array."); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) { vm_throw_type(vm, "The \"otherBuffer\" argument must be an instance of Buffer or Uint8Array."); return v_undef(); }
        int eq = (n == len);
        if (eq) for (int i = 0; i < n; i++) if (modb_byte_at(o, i) != p[i]) { eq = 0; break; }
        free(p); return v_bool(eq);
    }
    if (!strcmp(name, "compare")) {
        if (argc < 1 || argv[0].t != V_OBJ) { vm_throw_type(vm, "The \"target\" argument must be an instance of Buffer or Uint8Array."); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) { vm_throw_type(vm, "The \"target\" argument must be an instance of Buffer or Uint8Array."); return v_undef(); }
        int tstart = 0, tend = n, sstart = 0, send = len;
        if (argc > 1 && argv[1].t != V_UNDEF) { double d = value_to_number(argv[1]); if (isfinite(d)) tstart = (int)d; }
        if (argc > 2 && argv[2].t != V_UNDEF) { double d = value_to_number(argv[2]); if (isfinite(d)) tend = (int)d; }
        if (argc > 3 && argv[3].t != V_UNDEF) { double d = value_to_number(argv[3]); if (isfinite(d)) sstart = (int)d; }
        if (argc > 4 && argv[4].t != V_UNDEF) { double d = value_to_number(argv[4]); if (isfinite(d)) send = (int)d; }
        if (tstart < 0) tstart = 0; if (tend > n) tend = n; if (sstart < 0) sstart = 0; if (send > len) send = len;
        if (tend < tstart) tend = tstart; if (send < sstart) send = sstart;
        int an = send - sstart, bn = tend - tstart, mn = an < bn ? an : bn, r = 0;
        for (int i = 0; i < mn; i++) { unsigned a = modb_byte_at(o, sstart + i), b = p[tstart + i]; if (a != b) { r = a < b ? -1 : 1; break; } }
        if (r == 0) r = an < bn ? -1 : (an > bn ? 1 : 0);
        free(p); return v_num((double)r);
    }
    if (!strcmp(name, "indexOf") || !strcmp(name, "includes") || !strcmp(name, "lastIndexOf")) {
        Value r = modb_buf_index_search(vm, o, argc, argv, !strcmp(name, "lastIndexOf"));
        if (vm_stopped(vm)) return v_undef();
        if (!strcmp(name, "includes")) return v_bool(value_to_number(r) >= 0);
        return r;
    }
    if (!strcmp(name, "toJSON")) {
        Obj *j = obj_new(OBJ_OBJECT);
        obj_set(j, "type", v_str("Buffer"));
        Obj *da = obj_new(OBJ_ARRAY);
        for (int i = 0; i < len; i++) array_push_raw(da, v_num((double)modb_byte_at(o, i)));
        obj_set(j, "data", v_obj(da));
        return v_obj(j);
    }
    if (!strcmp(name, "swap16") || !strcmp(name, "swap32") || !strcmp(name, "swap64")) {
        int sz = !strcmp(name, "swap16") ? 2 : (!strcmp(name, "swap32") ? 4 : 8);
        if (len % sz != 0) { modn_throw_code(vm, "RangeError", "ERR_INVALID_BUFFER_SIZE", "Buffer size must be a multiple of 16-bits"); return v_undef(); }
        for (int i = 0; i < len; i += sz) for (int j = 0; j < sz / 2; j++) {
            unsigned char a = modb_byte_at(o, i + j), b = modb_byte_at(o, i + sz - 1 - j);
            modb_byte_set(o, i + j, b); modb_byte_set(o, i + sz - 1 - j, a);
        }
        return v_obj(o);
    }
    /* read/write integer and float helpers */
    if (!strcmp(name, "readUInt8") || !strcmp(name, "readInt8") || !strcmp(name, "readUInt16LE") || !strcmp(name, "readUInt16BE") ||
        !strcmp(name, "readInt16LE") || !strcmp(name, "readInt16BE") || !strcmp(name, "readUInt32LE") || !strcmp(name, "readUInt32BE") ||
        !strcmp(name, "readInt32LE") || !strcmp(name, "readInt32BE") || !strcmp(name, "readFloatLE") || !strcmp(name, "readFloatBE") ||
        !strcmp(name, "readDoubleLE") || !strcmp(name, "readDoubleBE") || !strcmp(name, "readBigInt64LE") || !strcmp(name, "readBigInt64BE") ||
        !strcmp(name, "readBigUInt64LE") || !strcmp(name, "readBigUInt64BE")) {
        int off = 0;
        if (argc > 0 && !modb_off_arg(vm, argv[0], "offset", &off)) return v_undef();
        int is64 = strstr(name, "Big") != NULL, isf = strstr(name, "Float") || strstr(name, "Double");
        int sz = !strcmp(name, "readUInt8") || !strcmp(name, "readInt8") ? 1 : (strstr(name, "16") ? 2 : (strstr(name, "32") || !strcmp(name, "readFloatLE") || !strcmp(name, "readFloatBE") ? 4 : 8));
        if (!modb_range(vm, o, off, sz)) return v_undef();
        int le = strstr(name, "LE") != NULL;
        if (!strcmp(name, "readUInt8")) return v_num((double)modb_byte_at(o, off));
        if (!strcmp(name, "readInt8")) return v_num((double)(int8_t)modb_byte_at(o, off));
        if (isf) {
            unsigned long long raw = modb_get_u(o, off, sz, le);
            if (sz == 4) { uint32_t u = (uint32_t)raw; float f; memcpy(&f, &u, 4); return v_num((double)f); }
            uint64_t u = (uint64_t)raw; double d; memcpy(&d, &u, 8); return v_num(d);
        }
        unsigned long long raw = modb_get_u(o, off, sz, le);
        if (is64) return modb_big_from_raw(vm, raw, strstr(name, "BigInt") != NULL);
        int sign = strstr(name, "Int") != NULL && strstr(name, "Big") == NULL && strstr(name, "UInt") == NULL;
        if (sign) {
            long long v = (long long)raw;
            if (sz == 1) v = (int8_t)raw; else if (sz == 2) v = (int16_t)raw; else if (sz == 4) v = (int32_t)raw;
            return v_num((double)v);
        }
        return v_num((double)raw);
    }
    if (!strcmp(name, "readUIntLE") || !strcmp(name, "readUIntBE") || !strcmp(name, "readIntLE") || !strcmp(name, "readIntBE")) {
        int off = 0, bl = 0;
        if (argc < 1 || !modb_off_arg(vm, argv[0], "offset", &off)) return v_undef();
        if (argc < 2 || !modb_off_arg(vm, argv[1], "byteLength", &bl)) return v_undef();
        if (bl < 1 || bl > 6) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"byteLength\" is out of range."); return v_undef(); }
        if (!modb_range(vm, o, off, bl)) return v_undef();
        int le = strcmp(name, "readUIntBE") && strcmp(name, "readIntBE");
        unsigned long long raw = modb_get_u(o, off, bl, le);
        if (strstr(name, "Int") && !strstr(name, "UInt")) { long long v = (long long)raw; if (raw & (1ULL << (bl * 8 - 1))) v = (long long)(raw | (~0ULL << (bl * 8))); return v_num((double)v); }
        return v_num((double)raw);
    }
    if (strstr(name, "LE") || strstr(name, "BE")) {
        int isw = !strncmp(name, "write", 5);
        if (isw && strstr(name, "UInt8") == NULL && strstr(name, "Int8") == NULL) {
            /* handled below uniformly */
        }
    }
    if (!strcmp(name, "writeUIntLE") || !strcmp(name, "writeUIntBE") || !strcmp(name, "writeIntLE") || !strcmp(name, "writeIntBE")) {
        if (argc < 1) { vm_throw_type(vm, "The \"value\" argument must be provided."); return v_undef(); }
        int off = 0, bl = 0;
        if (argc > 1 && argv[1].t != V_UNDEF && !modb_off_arg(vm, argv[1], "offset", &off)) return v_undef();
        if (argc > 2 && argv[2].t != V_UNDEF && !modb_off_arg(vm, argv[2], "byteLength", &bl)) return v_undef();
        if (bl < 1 || bl > 6) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"byteLength\" is out of range."); return v_undef(); }
        if (!modb_range(vm, o, off, bl)) return v_undef();
        int sign = strstr(name, "Int") != NULL && strstr(name, "UInt") == NULL;
        double lo = sign ? -pow(2.0, bl * 8 - 1) : 0.0, hi = sign ? pow(2.0, bl * 8 - 1) - 1 : pow(2.0, bl * 8) - 1;
        if (!modb_int_range(vm, argv[0], lo, hi)) return v_undef();
        long long iv = (long long)value_to_number(argv[0]);
        unsigned long long mask = bl >= 8 ? ~0ULL : ((1ULL << (bl * 8)) - 1ULL);
        unsigned long long raw = ((unsigned long long)iv) & mask;
        int le = strstr(name, "LE") != NULL;
        modb_put_u(o, off, raw, bl, le);
        return v_num((double)(off + bl));
    }
    if (!strncmp(name, "write", 5)) {
        int isbig = strstr(name, "Big") != NULL, isf = strstr(name, "Float") || strstr(name, "Double");
        int sz = strstr(name, "8") && !strstr(name, "Big") ? 1 : (strstr(name, "16") ? 2 : (strstr(name, "32") && !strstr(name, "Big") ? 4 : 8));
        if (!strcmp(name, "writeUInt8") || !strcmp(name, "writeInt8")) sz = 1;
        else if (!strcmp(name, "writeUInt16LE") || !strcmp(name, "writeUInt16BE") || !strcmp(name, "writeInt16LE") || !strcmp(name, "writeInt16BE")) sz = 2;
        else if (!strcmp(name, "writeUInt32LE") || !strcmp(name, "writeUInt32BE") || !strcmp(name, "writeInt32LE") || !strcmp(name, "writeInt32BE") || !strcmp(name, "writeFloatLE") || !strcmp(name, "writeFloatBE")) sz = 4;
        else if (!strcmp(name, "writeBigInt64LE") || !strcmp(name, "writeBigInt64BE") || !strcmp(name, "writeBigUInt64LE") || !strcmp(name, "writeBigUInt64BE") || !strcmp(name, "writeDoubleLE") || !strcmp(name, "writeDoubleBE")) sz = 8;
        if (argc < 1) { vm_throw_type(vm, "The \"value\" argument must be provided."); return v_undef(); }
        int off = 0;
        if (argc > 1 && argv[1].t != V_UNDEF && !modb_off_arg(vm, argv[1], "offset", &off)) return v_undef();
        if (!modb_range(vm, o, off, sz)) return v_undef();
        if (isbig) {
            unsigned long long raw = 0;
            if (!modb_big_raw(vm, argv[0], strstr(name, "BigInt") != NULL && !strcmp(name, "writeBigInt64LE") ? 1 : (!strcmp(name, "writeBigInt64BE") ? 1 : 0), &raw)) return v_undef();
            int le = strstr(name, "LE") != NULL;
            modb_put_u(o, off, raw, 8, le); return v_num((double)(off + 8));
        }
        double d = value_to_number(argv[0]);
        if (isf) {
            unsigned long long raw = 0;
            if (sz == 4) { float f = (float)d; uint32_t u; memcpy(&u, &f, 4); raw = u; }
            else { uint64_t u; memcpy(&u, &d, 8); raw = u; }
            modb_put_u(o, off, raw, sz, strstr(name, "LE") != NULL); return v_num((double)(off + sz));
        }
        int unsigned8 = !strcmp(name, "writeUInt8"), signed8 = !strcmp(name, "writeInt8");
        int unsigned16 = strstr(name, "UInt16") != NULL, signed16 = strstr(name, "Int16") != NULL && !unsigned16;
        int unsigned32 = strstr(name, "UInt32") != NULL, signed32 = strstr(name, "Int32") != NULL && !unsigned32;
        if (unsigned8) { if (!modb_int_range(vm, argv[0], 0, 255)) return v_undef(); }
        else if (signed8) { if (!modb_int_range(vm, argv[0], -128, 127)) return v_undef(); }
        else if (unsigned16) { if (!modb_int_range(vm, argv[0], 0, 65535)) return v_undef(); }
        else if (signed16) { if (!modb_int_range(vm, argv[0], -32768, 32767)) return v_undef(); }
        else if (unsigned32) { if (!modb_int_range(vm, argv[0], 0, 4294967295.0)) return v_undef(); }
        else if (signed32) { if (!modb_int_range(vm, argv[0], -2147483648.0, 2147483647.0)) return v_undef(); }
        long long iv = (long long)d;
        unsigned long long raw = 0;
        if (unsigned8) raw = (unsigned long long)iv & 0xffu;
        else if (signed8) raw = (unsigned long long)(unsigned char)(int8_t)iv;
        else if (unsigned16) raw = (unsigned long long)iv & 0xffffu;
        else if (signed16) raw = (unsigned long long)(unsigned short)(int16_t)iv;
        else if (unsigned32) raw = (unsigned long long)iv & 0xffffffffu;
        else if (signed32) raw = (unsigned long long)(unsigned int)(int32_t)iv;
        int le = strstr(name, "LE") != NULL;
        modb_put_u(o, off, raw, sz, le);
        return v_num((double)(off + sz));
    }
    if (!strncmp(name, "write", 5) && (strstr(name, "LE") == NULL && strstr(name, "BE") == NULL)) {
        /* handled writeUIntLE/writeIntLE below */
    }
    return v_undef();
}

static int modb_collect_value_bytes(VM *vm, Value v, unsigned char **out, int *outlen, int *owned) {
    *out = NULL; *outlen = 0; *owned = 0;
    if (v.t == V_STR) {
        Buf b; buf_init(&b); modb_enc_str(v.u.s ? v.u.s : "", MODB_ENC_UTF8, &b);
        *out = (unsigned char *)b.data; *outlen = (int)b.len; *owned = 1; return 1;
    }
    if (v.t == V_OBJ && v.u.o) {
        if (modb_get_ta_bytes(vm, v, out, outlen)) { *owned = 1; return 1; }
        if (v.u.o->type == OBJ_ARRAY) {
            int n = v.u.o->len; unsigned char *p = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
            for (int i = 0; i < n; i++) { double d = v.u.o->items[i].t == V_UNDEF ? 0 : value_to_number(v.u.o->items[i]); p[i] = (unsigned char)(((long long)d) & 0xff); }
            *out = p; *outlen = n; *owned = 1; return 1;
        }
    }
    return 0;
}
static Value modb_static_native(VM *vm, Value thisv, int argc, Value *argv) {
    (void)thisv;
    Obj *fn = vm->active_native;
    const char *name = (fn && fn->name) ? fn->name : "";
    if (!strcmp(name, "Buffer") || !strcmp(name, "SlowBuffer")) {
        if (argc == 0) return modb_alloc_raw(vm, 0);
        if (argv[0].t == V_NUM) { int n = 0; if (!modb_size_arg(vm, argv[0], &n)) return v_undef(); return modb_alloc_raw(vm, n); }
        return modb_from_value(vm, argv[0], argc, argv);
    }
    if (!strcmp(name, "from")) {
        if (argc < 1) { vm_throw_type(vm, "The first argument must be of type string or an instance of Buffer, ArrayBuffer, Array, or Array-like Object."); return v_undef(); }
        return modb_from_value(vm, argv[0], argc, argv);
    }
    if (!strcmp(name, "of")) {
        Value out = modb_alloc_raw(vm, argc); Obj *o = out.t == V_OBJ ? out.u.o : NULL;
        if (o) for (int i = 0; i < argc; i++) { double d = value_to_number(argv[i]); modb_byte_set(o, i, (unsigned char)(((long long)d) & 0xff)); }
        return out;
    }
    if (!strcmp(name, "alloc") || !strcmp(name, "allocUnsafe") || !strcmp(name, "allocUnsafeSlow")) {
        if (argc < 1) { vm_throw_type(vm, "The \"size\" argument must be provided."); return v_undef(); }
        int n = 0; if (!modb_size_arg(vm, argv[0], &n)) return v_undef();
        Value out = modb_alloc_raw(vm, n); Obj *o = out.t == V_OBJ ? out.u.o : NULL;
        if (!o) return out;
        if (!strcmp(name, "alloc") && argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            unsigned char pat[1024]; unsigned char *heap = NULL; int plen = 0; int single_mode = 0; unsigned char single = 0;
            Value fv = argv[1];
            if (fv.t == V_NUM) { single_mode = 1; double d = value_to_number(fv); single = (unsigned char)(((long long)d) & 0xff); }
            else if (fv.t == V_STR) {
                int enc = modb_enc_arg(vm, argc, argv, 2, MODB_ENC_UTF8); if (vm_stopped(vm)) return v_undef();
                Buf b; buf_init(&b); modb_enc_str(fv.u.s ? fv.u.s : "", enc, &b); plen = (int)b.len;
                if (plen > (int)sizeof(pat)) { heap = (unsigned char *)b.data; } else if (plen > 0) { memcpy(pat, b.data, (size_t)plen); free(b.data); }
                if (!plen) { single_mode = 1; single = 0; }
            } else if (fv.t == V_OBJ) {
                if (!modb_get_ta_bytes(vm, fv, &heap, &plen)) { vm_throw_type(vm, "The \"fill\" argument must be of type string or an instance of Buffer or Uint8Array."); return v_undef(); }
                if (!plen) { single_mode = 1; single = 0; }
            } else { single_mode = 1; single = 0; }
            if (single_mode) { for (int i = 0; i < n; i++) modb_byte_set(o, i, single); }
            else if (heap) { for (int i = 0; i < n; i++) modb_byte_set(o, i, heap[i % plen]); }
            else { for (int i = 0; i < n; i++) modb_byte_set(o, i, pat[i % plen]); }
            if (heap) free(heap);
        }
        return out;
    }
    if (!strcmp(name, "isBuffer")) { return v_bool(argc > 0 && modb_is_buf_value(argv[0])); }
    if (!strcmp(name, "isEncoding")) {
        if (argc < 1 || argv[0].t != V_STR || !argv[0].u.s || !*argv[0].u.s) return v_bool(0);
        return v_bool(modb_enc_id(argv[0].u.s) != 0);
    }
    if (!strcmp(name, "byteLength")) {
        if (argc < 1) { vm_throw_type(vm, "The \"string\" argument must be provided."); return v_undef(); }
        if (argv[0].t == V_STR) {
            int enc = modb_enc_arg(vm, argc, argv, 1, MODB_ENC_UTF8); if (vm_stopped(vm)) return v_undef();
            Buf b; buf_init(&b); modb_enc_str(argv[0].u.s ? argv[0].u.s : "", enc, &b); double n = (double)b.len; free(b.data); return v_num(n);
        }
        unsigned char *p = NULL; int n = 0, owned = 0;
        if (modb_collect_value_bytes(vm, argv[0], &p, &n, &owned)) { if (owned) free(p); return v_num((double)n); }
        return v_num(0);
    }
    if (!strcmp(name, "compare")) {
        if (argc < 2) { vm_throw_type(vm, "The \"buf1\" and \"buf2\" arguments must be provided."); return v_undef(); }
        unsigned char *a = NULL, *b = NULL; int an = 0, bn = 0, ao = 0, bo = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &a, &an) || !modb_get_ta_bytes(vm, argv[1], &b, &bn)) {
            if (!modb_collect_value_bytes(vm, argv[0], &a, &an, &ao) || !modb_collect_value_bytes(vm, argv[1], &b, &bn, &bo)) {
                free(a); free(b); vm_throw_type(vm, "The arguments must be instances of Buffer or Uint8Array."); return v_undef();
            }
        }
        int mn = an < bn ? an : bn, r = 0;
        for (int i = 0; i < mn; i++) if (a[i] != b[i]) { r = a[i] < b[i] ? -1 : 1; break; }
        if (r == 0) r = an < bn ? -1 : (an > bn ? 1 : 0);
        free(a); free(b); return v_num((double)r);
    }
    if (!strcmp(name, "concat")) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->type != OBJ_ARRAY) {
            vm_throw_type(vm, "The \"list\" argument must be an instance of Array."); return v_undef();
        }
        Obj *arr = argv[0].u.o; int count = arr->len;
        int total = 0;
        for (int i = 0; i < count; i++) {
            Value it = arr->items[i];
            unsigned char *p = NULL; int n = 0;
            if (!modb_get_ta_bytes(vm, it, &p, &n)) { vm_throw_type(vm, "The list argument must contain only Buffer or Uint8Array instances."); return v_undef(); }
            free(p); total += n;
        }
        if (argc > 1 && argv[1].t != V_UNDEF) {
            if (!modb_off_arg(vm, argv[1], "totalLength", &total)) return v_undef();
        }
        Value out = modb_alloc_raw(vm, total); Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
        if (!bo) return out;
        int pos = 0;
        for (int i = 0; i < count && pos < total; i++) {
            unsigned char *p = NULL; int n = 0;
            if (!modb_get_ta_bytes(vm, arr->items[i], &p, &n)) continue;
            int take = n; if (take > total - pos) take = total - pos;
            for (int j = 0; j < take; j++) modb_byte_set(bo, pos + j, p[j]);
            free(p); pos += take;
        }
        return out;
    }
    if (!strcmp(name, "copyBytesFrom")) {
        if (argc < 1) { vm_throw_type(vm, "The \"view\" argument must be provided."); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) { vm_throw_type(vm, "The \"view\" argument must be an instance of Buffer, TypedArray, or DataView."); return v_undef(); }
        int start = 0, len = n;
        if (argc > 1 && argv[1].t != V_UNDEF) { if (!modb_off_arg(vm, argv[1], "offset", &start)) { free(p); return v_undef(); } }
        if (argc > 2 && argv[2].t != V_UNDEF) { if (!modb_off_arg(vm, argv[2], "length", &len)) { free(p); return v_undef(); } }
        if (start > n) start = n; if (len > n - start) len = n - start;
        Value out = modb_alloc_raw(vm, len); Obj *bo = out.t == V_OBJ ? out.u.o : NULL;
        if (bo) for (int i = 0; i < len; i++) modb_byte_set(bo, i, p[start + i]);
        free(p); return out;
    }
    if (!strcmp(name, "isUtf8") || !strcmp(name, "isAscii")) {
        if (argc < 1) { vm_throw_type(vm, "The \"input\" argument must be provided."); return v_undef(); }
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) { vm_throw_type(vm, "The \"input\" argument must be an instance of Buffer, TypedArray, or DataView."); return v_undef(); }
        if (!strcmp(name, "isAscii")) {
            int ok = 1; for (int i = 0; i < n; i++) if (p[i] >= 0x80) { ok = 0; break; }
            free(p); return v_bool(ok);
        }
        int i = 0, ok = 1;
        while (i < n) {
            unsigned b = p[i];
            if (b < 0x80) { i++; continue; }
            int need = 0;
            if (b >= 0xC2 && b <= 0xDF) need = 1;
            else if (b >= 0xE0 && b <= 0xEF) need = 2;
            else if (b >= 0xF0 && b <= 0xF4) need = 3;
            else { ok = 0; break; }
            if (i + need >= n) { ok = 0; break; }
            unsigned cp = b & ((1u << (7 - need)) - 1);
            for (int j = 1; j <= need; j++) { if ((p[i + j] & 0xC0) != 0x80) { ok = 0; break; } cp = (cp << 6) | (p[i + j] & 0x3F); }
            if (!ok) break;
            if ((need == 2 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF))) { ok = 0; break; }
            i += need + 1;
        }
        free(p); return v_bool(ok);
    }
    return v_undef();
}
static Obj *modb_make_ctor(VM *vm) {
    if (!vm || !vm->global) return NULL;
    Value cv = env_get(vm->global, "\001buffer_ctor");
    if (cv.t == V_OBJ && cv.u.o) return cv.u.o;
    Obj *bp = modb_proto_obj(vm);
    if (!bp) return NULL;
    Value fv = modn_new_fn("Buffer", 8000);
    if (fv.t != V_OBJ || !fv.u.o) return NULL;
    Obj *f = fv.u.o;
    obj_set(f, "prototype", v_obj(bp));
    Prop *pp = obj_find_prop(f, "prototype"); if (pp) { pp->enumerable = 0; pp->writable = 0; }
    const char *snames[] = {"from","of","alloc","allocUnsafe","allocUnsafeSlow","isBuffer","isEncoding","byteLength","compare","concat","copyBytesFrom",NULL};
    for (int i = 0; snames[i]; i++) modn_def(f, snames[i], 8000);
    const char *pnames[] = {"toString","write","slice","subarray","fill","copy","equals","compare","indexOf","includes","lastIndexOf","toJSON","swap16","swap32","swap64",
        "readUInt8","readInt8","readUInt16LE","readUInt16BE","readInt16LE","readInt16BE","readUInt32LE","readUInt32BE","readInt32LE","readInt32BE",
        "readFloatLE","readFloatBE","readDoubleLE","readDoubleBE","readBigInt64LE","readBigInt64BE","readBigUInt64LE","readBigUInt64BE",
        "readUIntLE","readUIntBE","readIntLE","readIntBE",
        "writeUInt8","writeInt8","writeUInt16LE","writeUInt16BE","writeInt16LE","writeInt16BE","writeUInt32LE","writeUInt32BE","writeInt32LE","writeInt32BE",
        "writeFloatLE","writeFloatBE","writeDoubleLE","writeDoubleBE","writeBigInt64LE","writeBigInt64BE","writeBigUInt64LE","writeBigUInt64BE",
        "writeUIntLE","writeUIntBE","writeIntLE","writeIntBE",NULL};
    for (int i = 0; pnames[i]; i++) modb_def_method(bp, pnames[i], 8001);
    Value ctorv = v_obj(f);
    obj_set(bp, "constructor", ctorv);
    Prop *cp = obj_find_prop(bp, "constructor"); if (cp) cp->enumerable = 0;
    env_define(vm->global, "\001buffer_ctor", ctorv);
    return f;
}
static Obj *modb_make_buffer_module(VM *vm) {
    Obj *mod = obj_new(OBJ_OBJECT);
    if (vm->object_proto) mod->proto = vm->object_proto;
    Obj *f = modb_make_ctor(vm);
    if (f) {
        obj_set(mod, "Buffer", v_obj(f));
        obj_set(mod, "SlowBuffer", v_obj(f));
    }
    obj_set(mod, "transcode", modx_fn(vm, "transcode", 15804, v_undef()));
    modn_def(mod, "isUtf8", 8000);
    modn_def(mod, "isAscii", 8000);
    obj_set(mod, "kMaxLength", v_num(4294967296.0));
    obj_set(mod, "kStringMaxLength", v_num(536870888.0));
    Value bv = env_get(vm->global, "btoa"), av = env_get(vm->global, "atob");
    if (bv.t != V_UNDEF) obj_set(mod, "btoa", bv);
    if (av.t != V_UNDEF) obj_set(mod, "atob", av);
    Obj *consts = obj_new(OBJ_OBJECT);
    obj_set(consts, "MAX_LENGTH", v_num(4294967296.0));
    obj_set(consts, "MAX_STRING_LENGTH", v_num(536870888.0));
    obj_set(consts, "UINT8_MAX", v_num(255));
    obj_set(consts, "UINT16_MAX", v_num(65535));
    obj_set(consts, "UINT32_MAX", v_num(4294967295.0));
    obj_set(mod, "constants", v_obj(consts));
    obj_set(mod, "INSPECT_MAX_BYTES", v_num(50));
    Value blob = env_get(vm->global, "Blob");
    if (blob.t != V_UNDEF) obj_set(mod, "Blob", blob);
    obj_set(mod, "resolveObjectURL", modx_fn(vm, "resolveObjectURL", 15805, v_undef()));
    Value file = env_get(vm->global, "File");
    if (file.t != V_UNDEF) obj_set(mod, "File", file);
    return mod;
}

/* ===================== Node stream (Readable/Writable/Duplex/Transform/PassThrough) ===================== */
enum {
    MODS_K_READABLE = 1, MODS_K_WRITABLE = 2, MODS_K_DUPLEX = 3, MODS_K_TRANSFORM = 4, MODS_K_PASSTHROUGH = 5
};
static const char *mods_ev_help = NULL;
static Obj *mods_state_new(VM *vm, Value self, int kind) {
    Obj *st = obj_new(OBJ_OBJECT);
    obj_set(st, "\001kind", v_num(kind));
    obj_set(st, "\001chunks", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(st, "\001endedIn", v_bool(0));
    obj_set(st, "\001eof", v_bool(0));
    obj_set(st, "\001endedOut", v_bool(0));
    obj_set(st, "\001finished", v_bool(0));
    obj_set(st, "\001closed", v_bool(0));
    obj_set(st, "\001destroyed", v_bool(0));
    obj_set(st, "\001flowing", v_null());
    obj_set(st, "\001objMode", v_bool(0));
    obj_set(st, "\001fromSource", v_bool(0));
    obj_set(st, "\001reading", v_bool(0));
    obj_set(st, "\001inPump", v_bool(0));
    obj_set(st, "\001pumpScheduled", v_bool(0));
    obj_set(st, "\001finishScheduled", v_bool(0));
    obj_set(st, "\001endScheduled", v_bool(0));
    obj_set(st, "\001encoding", v_str(""));
    obj_set(st, "\001encId", v_num(0));
    obj_set(st, "\001highWaterMark", v_num(65536));
    obj_set(st, "\001pipes", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(st, "\001defaultEncoding", v_str("utf8"));
    if (self.t == V_OBJ && self.u.o) {
        obj_define_data(self.u.o, "\001stream_state", v_obj(st), 1, 0, 1);
        if (kind == MODS_K_READABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH)
            obj_define_data(self.u.o, "_readableState", v_obj(st), 1, 1, 1);
        if (kind == MODS_K_WRITABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH)
            obj_define_data(self.u.o, "_writableState", v_obj(st), 1, 1, 1);
        if (kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH)
            obj_define_data(self.u.o, "allowHalfOpen", v_bool(1), 1, 1, 1);
    }
    return st;
}
static Obj *mods_state(VM *vm, Value self) {
    if (self.t != V_OBJ || !self.u.o) return NULL;
    Value sv = get_property(vm, self, "\001stream_state");
    if (!vm_stopped(vm) && sv.t == V_OBJ && sv.u.o) return sv.u.o;
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return NULL;
}
static int mods_geti(VM *vm, Obj *st, const char *k, int def) {
    Value v = get_property(vm, v_obj(st), k);
    if (vm_stopped(vm)) return def;
    if (v.t == V_BOOL) return v.u.b ? 1 : 0;
    if (v.t == V_NUM) return (int)v.u.n;
    if (v.t == V_STR && v.u.s) return 1;
    return def;
}
static double mods_getn(VM *vm, Obj *st, const char *k, double def) {
    Value v = get_property(vm, v_obj(st), k);
    if (vm_stopped(vm)) return def;
    if (v.t == V_NUM) return v.u.n;
    return def;
}
static void mods_seti(VM *vm, Obj *st, const char *k, int x) { obj_set(st, k, v_bool(x)); }
static Obj *mods_chunks(VM *vm, Obj *st) {
    Value cv = get_property(vm, v_obj(st), "\001chunks");
    if (!vm_stopped(vm) && cv.t == V_OBJ && cv.u.o && cv.u.o->type == OBJ_ARRAY) return cv.u.o;
    Obj *a = obj_new(OBJ_ARRAY); obj_set(st, "\001chunks", v_obj(a)); return a;
}
static Value mods_shift(Obj *arr) {
    if (!arr || arr->len <= 0) return v_undef();
    Value out = arr->items[0];
    for (int i = 0; i + 1 < arr->len; i++) { arr->items[i] = arr->items[i + 1]; if (arr->present) arr->present[i] = arr->present[i + 1]; }
    arr->len--;
    return out;
}
static void mods_unshift(Obj *arr, Value v) {
    array_reserve(arr, arr->len + 1);
    if (arr->present) arr->present = xrealloc(arr->present, (size_t)(arr->len + 1) * sizeof(unsigned char));
    for (int i = arr->len; i > 0; i--) { arr->items[i] = arr->items[i - 1]; if (arr->present) arr->present[i] = arr->present[i - 1]; }
    arr->items[0] = v;
    if (arr->present) arr->present[0] = 1;
    arr->len++;
}
static int mods_pending_bytes(VM *vm, Obj *st) {
    int objMode = mods_geti(vm, st, "\001objMode", 0);
    Obj *arr = mods_chunks(vm, st);
    if (objMode) return arr->len;
    int total = 0;
    for (int i = 0; i < arr->len; i++) {
        Value c = arr->items[i];
        if (c.t == V_STR) total += (int)strlen(c.u.s ? c.u.s : "");
        else if (c.t == V_OBJ && c.u.o) total += c.u.o->ta_length;
    }
    return total;
}
static void mods_sync_props(VM *vm, Value self, Obj *st) {
    (void)vm; (void)self; (void)st;
}
static Value mods_emit_argv(VM *vm, Value self, int argc, Value *argv) {
    if (vm_stopped(vm)) return v_undef();
    return modn_events_method(vm, self, argc, argv, 4001, "emit");
}
static Value mods_emit0(VM *vm, Value self, const char *name) {
    Value a = v_str(name);
    return mods_emit_argv(vm, self, 1, &a);
}
static int mods_has_listener(VM *vm, Value self, const char *name) {
    Value a = v_str(name);
    Value n = modn_events_method(vm, self, 1, &a, 4001, "listenerCount");
    return n.t == V_NUM && n.u.n > 0;
}
static Value mods_bytes_buf(VM *vm, const unsigned char *p, int n) {
    Value out = modb_alloc_raw(vm, n);
    Obj *o = out.t == V_OBJ ? out.u.o : NULL;
    if (o) for (int i = 0; i < n; i++) modb_byte_set(o, i, p ? p[i] : 0);
    return out;
}
static Value mods_bytes_value(VM *vm, const unsigned char *p, int n, int enc) {
    if (enc) {
        Buf b; buf_init(&b);
        modb_dec_bytes(p, n, enc, &b);
        char *s = buf_take(&b);
        Value out = v_str(s ? s : "");
        free(s);
        return out;
    }
    return mods_bytes_buf(vm, p, n);
}
static Value mods_str_to_buf(VM *vm, Value sv, int enc) {
    Buf b; buf_init(&b);
    modb_enc_str((sv.t == V_STR && sv.u.s) ? sv.u.s : "", enc ? enc : MODB_ENC_UTF8, &b);
    Value out = mods_bytes_buf(vm, (const unsigned char *)b.data, (int)b.len);
    free(b.data);
    return out;
}
static int mods_chunk_to_bytes(VM *vm, Value c, Buf *out) {
    if (c.t == V_STR) { modb_enc_str(c.u.s ? c.u.s : "", MODB_ENC_UTF8, out); return 1; }
    if (c.t == V_OBJ && c.u.o) {
        unsigned char *p = NULL; int n = 0;
        if (modb_get_ta_bytes(vm, c, &p, &n)) {
            for (int i = 0; i < n; i++) buf_putc(out, (char)p[i]);
            free(p); return 1;
        }
    }
    Value s = value_to_string(vm, c);
    if (vm_stopped(vm)) return 0;
    char *cs = value_to_cstring(vm, s);
    modb_enc_str(cs ? cs : "", MODB_ENC_UTF8, out);
    free(cs);
    return 1;
}
static Value mods_normalize_chunk(VM *vm, Value v, int encId, int objMode) {
    if (objMode) return v;
    if (v.t == V_STR) return mods_str_to_buf(vm, v, encId ? encId : MODB_ENC_UTF8);
    if (v.t == V_OBJ && v.u.o) {
        if (modb_is_buf_value(v)) return v;
        if (v.u.o->ta_kind > 0 || v.u.o->is_dataview || v.u.o->is_arraybuffer) {
            Value out = modb_from_value(vm, v, 0, NULL);
            return out;
        }
        if (v.u.o->type == OBJ_ARRAY) return modb_from_value(vm, v, 0, NULL);
    }
    vm_throw_type(vm, "The \"chunk\" argument must be of type string or an instance of Buffer, TypedArray, or DataView");
    return v_undef();
}
static void mods_call_read(VM *vm, Value self, Obj *st) {
    if (mods_geti(vm, st, "\001eof", 0) || mods_geti(vm, st, "\001fromSource", 0)) return;
    if (mods_geti(vm, st, "\001reading", 0)) return;
    Value rv = get_property(vm, self, "_read");
    if (vm_stopped(vm)) return;
    if (!value_is_callable_value(rv)) return;
    mods_seti(vm, st, "\001reading", 1);
    double hwm = mods_getn(vm, st, "\001highWaterMark", 16384);
    Value sz = v_num(hwm);
    call_value(vm, rv, self, 1, &sz);
    mods_seti(vm, st, "\001reading", 0);
}
static void mods_close_once(VM *vm, Value self, Obj *st) {
    if (!st || mods_geti(vm, st, "\001closed", 0) || vm_stopped(vm)) return;
    mods_seti(vm, st, "\001closed", 1);
    mods_sync_props(vm, self, st);
    mods_emit0(vm, self, "close");
}
static void mods_finish_readable(VM *vm, Value self, Obj *st) {
    if (!st || mods_geti(vm, st, "\001endedOut", 0) || vm_stopped(vm)) return;
    mods_seti(vm, st, "\001endedOut", 1);
    mods_sync_props(vm, self, st);
    mods_emit0(vm, self, "end");
    if (vm_stopped(vm)) return;
    int kind = mods_geti(vm, st, "\001kind", 0);
    if (!(kind == MODS_K_WRITABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH) || mods_geti(vm, st, "\001finished", 0))
        mods_close_once(vm, self, st);
    else if (kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH) {
        /* close only once both sides finished */
        if (mods_geti(vm, st, "\001finished", 0)) mods_close_once(vm, self, st);
    }
}
static Value mods_deliver_chunk(VM *vm, Value self, Obj *st, Value chunk) {
    int enc = (int)mods_getn(vm, st, "\001encId", 0);
    if (enc && !(chunk.t == V_STR)) {
        Buf b; buf_init(&b);
        if (mods_chunk_to_bytes(vm, chunk, &b)) {
            Buf out; buf_init(&out);
            modb_dec_bytes((const unsigned char *)b.data, (int)b.len, enc, &out);
            char *s = buf_take(&out);
            Value sv = v_str(s ? s : "");
            free(s);
            free(b.data);
            chunk = sv;
        } else free(b.data);
    }
    Value args[2]; args[0] = v_str("data"); args[1] = chunk;
    mods_emit_argv(vm, self, 2, args);
    return chunk;
}
static Value mods_make_helper(const char *name, double mode, Obj **out_h);
static void mods_schedule_pump(VM *vm, Value self, Obj *st) {
    if (!st || mods_geti(vm, st, "\001pumpScheduled", 0)) return;
    mods_seti(vm, st, "\001pumpScheduled", 1);
    Obj *h = NULL;
    Value fn = mods_make_helper("streamPumpTask", 4370, &h);
    obj_set(h, "\001self", self);
    task_push_fn(vm, fn, 0, NULL);
}
static void mods_schedule_finish(VM *vm, Value self, Obj *st, Value cb) {
    if (!st || mods_geti(vm, st, "\001finishScheduled", 0)) return;
    mods_seti(vm, st, "\001finishScheduled", 1);
    Obj *h = NULL;
    Value fn = mods_make_helper("streamFinishTask", 4371, &h);
    obj_set(h, "\001self", self);
    obj_set(h, "\001cb", cb);
    task_push_fn(vm, fn, 0, NULL);
}
static void mods_schedule_end(VM *vm, Value self, Obj *st) {
    if (!st || mods_geti(vm, st, "\001endScheduled", 0) || mods_geti(vm, st, "\001endedOut", 0)) return;
    mods_seti(vm, st, "\001endScheduled", 1);
    Obj *h = NULL;
    Value fn = mods_make_helper("streamEndTask", 4372, &h);
    obj_set(h, "\001self", self);
    task_push_fn(vm, fn, 0, NULL);
}
static void mods_schedule_cb(VM *vm, Value cb, int hasErr, Value err) {
    if (!value_is_callable_value(cb)) return;
    Obj *h = NULL;
    Value fn = mods_make_helper("streamWriteCbTask", 4373, &h);
    obj_set(h, "\001cb", cb);
    obj_set(h, "\001hasErr", v_bool(hasErr));
    obj_set(h, "\001err", err);
    task_push_fn(vm, fn, 0, NULL);
}
static void mods_pump(VM *vm, Value self, Obj *st) {
    if (!st || vm_stopped(vm)) return;
    if (mods_geti(vm, st, "\001inPump", 0)) return;
    mods_seti(vm, st, "\001inPump", 1);
    Obj *arr = mods_chunks(vm, st);
    while (!vm_stopped(vm) && mods_geti(vm, st, "\001flowing", 0) && mods_has_listener(vm, self, "data")) {
        if (vm_stopped(vm)) break;
        if (arr->len == 0) {
            if (!mods_geti(vm, st, "\001eof", 0) && !mods_geti(vm, st, "\001fromSource", 0)) {
                mods_call_read(vm, self, st);
                if (vm_stopped(vm)) break;
                if (arr->len == 0) break;
            } else break;
        }
        Value chunk = mods_shift(arr);
        mods_sync_props(vm, self, st);
        mods_deliver_chunk(vm, self, st, chunk);
        if (vm_stopped(vm)) break;
    }
    if (!vm_stopped(vm) && mods_geti(vm, st, "\001eof", 0) && arr->len == 0 && !mods_geti(vm, st, "\001endedOut", 0) && mods_geti(vm, st, "\001flowing", 0))
        mods_finish_readable(vm, self, st);
    if (st) mods_seti(vm, st, "\001inPump", 0);
    if (st) mods_sync_props(vm, self, st);
}
static Value mods_push_value(VM *vm, Value self, Obj *st, Value chunk) {
    if (!st) return v_bool(0);
    if (chunk.t == V_NULL || chunk.t == V_UNDEF) {
        mods_seti(vm, st, "\001eof", 1);
        mods_sync_props(vm, self, st);
        Obj *arr = mods_chunks(vm, st);
        if (mods_geti(vm, st, "\001flowing", 0)) mods_schedule_pump(vm, self, st);
        (void)arr;
        return v_bool(0);
    }
    int objMode = mods_geti(vm, st, "\001objMode", 0);
    chunk = mods_normalize_chunk(vm, chunk, MODB_ENC_UTF8, objMode);
    if (vm_stopped(vm)) return v_bool(0);
    Obj *arr = mods_chunks(vm, st);
    array_push_raw(arr, chunk);
    mods_sync_props(vm, self, st);
    if (mods_geti(vm, st, "\001flowing", 0)) mods_pump(vm, self, st);
    return v_bool(1);
}
static Value mods_make_helper(const char *name, double mode, Obj **out_h) {
    Value fv = modn_new_fn(name, mode);
    Obj *h = obj_new(OBJ_OBJECT);
    obj_set(h, "\001mode", v_num(mode));
    if (fv.t == V_OBJ && fv.u.o) fv.u.o->helper_items = v_obj(h);
    if (out_h) *out_h = h;
    return fv;
}
static Value mods_ctx_get(VM *vm, Obj *fn, const char *k) {
    if (!fn || fn->helper_items.t != V_OBJ || !fn->helper_items.u.o) return v_undef();
    Value v = get_property(vm, fn->helper_items, k);
    if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return v;
}
static Value mods_ctx_obj(VM *vm, Obj *fn, const char *k) {
    Value v = mods_ctx_get(vm, fn, k);
    return (v.t == V_OBJ && v.u.o) ? v_obj(v.u.o) : v_undef();
}
static void mods_call_cb(VM *vm, Value cb, int argc, Value *argv) {
    if (vm_stopped(vm)) return;
    if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), argc, argv);
}
static void mods_do_finish(VM *vm, Value self, Obj *st) {
    if (!st || mods_geti(vm, st, "\001finished", 0) || vm_stopped(vm)) return;
    mods_seti(vm, st, "\001finished", 1);
    mods_sync_props(vm, self, st);
    mods_emit0(vm, self, "finish");
    if (vm_stopped(vm)) return;
    int kind = mods_geti(vm, st, "\001kind", 0);
    if (kind == MODS_K_WRITABLE) mods_close_once(vm, self, st);
    else if (mods_geti(vm, st, "\001endedOut", 0)) mods_close_once(vm, self, st);
}
static Value mods_ctor_value(VM *vm, Value thisv, int kind, int argc, Value *argv) {
    Obj *fn = vm->active_native;
    Value proto;
    if (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) {
        proto = v_obj(thisv.u.o);
    } else {
        proto = fn ? get_property(vm, v_obj(fn), "prototype") : v_undef();
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; proto = v_undef(); }
    }
    Value selfv;
    if (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) selfv = thisv;
    else {
        Obj *o = obj_new(OBJ_OBJECT);
        if (proto.t == V_OBJ && proto.u.o) o->proto = proto.u.o;
        selfv = v_obj(o);
    }
    Obj *st = mods_state_new(vm, selfv, kind);
    if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Obj *opts = argv[0].u.o;
        Value ov = get_property(vm, argv[0], "objectMode"); if (vm_stopped(vm)) return v_undef();
        if (ov.t == V_BOOL ? ov.u.b : (ov.t != V_UNDEF && ov.t != V_NULL)) mods_seti(vm, st, "\001objMode", 1);
        Value hwm = get_property(vm, argv[0], "highWaterMark");
                if (!vm_stopped(vm) && hwm.t == V_NUM && hwm.u.n > 0) obj_set(st, "\001highWaterMark", hwm);
        Value rdv = get_property(vm, argv[0], "readableObjectMode");
        if (!vm_stopped(vm) && (rdv.t == V_BOOL ? rdv.u.b : (rdv.t != V_UNDEF && rdv.t != V_NULL))) {
            if (kind == MODS_K_READABLE) mods_seti(vm, st, "\001objMode", 1);
        }
        Value wrv = get_property(vm, argv[0], "writableObjectMode");
        if (!vm_stopped(vm) && (wrv.t == V_BOOL ? wrv.u.b : (wrv.t != V_UNDEF && wrv.t != V_NULL))) {
            if (kind == MODS_K_WRITABLE) mods_seti(vm, st, "\001objMode", 1);
        }
        Value dec = get_property(vm, argv[0], "decodeStrings");
        (void)dec;
        if (selfv.t == V_OBJ && selfv.u.o) {
            const char *optmap[][2] = {{"read","_read"},{"write","_write"},{"final","_final"},{"transform","_transform"},{"flush","_flush"},{"destroy","_destroy"},{"writev","_writev"},NULL};
            for (int i = 0; optmap[i][0]; i++) {
                Value fv = get_property(vm, v_obj(opts), optmap[i][0]);
                if (vm_stopped(vm)) return v_undef();
                if (value_is_callable_value(fv)) obj_set(selfv.u.o, optmap[i][1], fv);
            }
            Value encv = get_property(vm, v_obj(opts), "encoding");
            if (!vm_stopped(vm) && encv.t == V_STR && encv.u.s && *encv.u.s) {
                int encid = modb_enc_id(encv.u.s);
                if (encid) { obj_set(st, "\001encId", v_num(encid)); obj_set(st, "\001encoding", encv); }
            }
        }
    }
    mods_sync_props(vm, selfv, st);
    return selfv;
}
static Value mods_read_impl(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) return v_null();
    if (mods_geti(vm, st, "\001destroyed", 0)) return v_null();
    Obj *arr = mods_chunks(vm, st);
    if (arr->len == 0 && !mods_geti(vm, st, "\001eof", 0) && !mods_geti(vm, st, "\001fromSource", 0)) {
        mods_call_read(vm, self, st);
        if (vm_stopped(vm)) return v_undef();
    }
    if (arr->len == 0) {
        if (mods_geti(vm, st, "\001eof", 0)) mods_schedule_end(vm, self, st);
        mods_sync_props(vm, self, st);
        return v_null();
    }
    int objMode = mods_geti(vm, st, "\001objMode", 0);
    int enc = (int)mods_getn(vm, st, "\001encId", 0);
    if (objMode) {
        Value c = mods_shift(arr);
        mods_sync_props(vm, self, st);
        if (arr->len == 0 && mods_geti(vm, st, "\001eof", 0)) mods_schedule_end(vm, self, st);
        return c;
    }
    double n = -1;
    if (argc > 0 && argv[0].t != V_UNDEF) {
        n = value_to_number(argv[0]);
        if (isnan(n)) n = -1;
        if (n == 0) return v_null();
    }
    if (n < 0) {
        Buf all; buf_init(&all);
        while (arr->len > 0) {
            Value c = mods_shift(arr);
            if (!mods_chunk_to_bytes(vm, c, &all)) { free(all.data); return v_undef(); }
        }
        Value out = mods_bytes_value(vm, (const unsigned char *)all.data, (int)all.len, enc);
        free(all.data);
        mods_sync_props(vm, self, st);
        if (mods_geti(vm, st, "\001eof", 0)) mods_schedule_end(vm, self, st);
        return out;
    }
    int want = n > 100000000.0 ? 100000000 : (int)n;
    Buf all; buf_init(&all);
    int firstlen = 0;
    if (arr->len > 0) {
        Value c0 = arr->items[0];
        if (c0.t == V_OBJ && c0.u.o) firstlen = c0.u.o->ta_length;
        else if (c0.t == V_STR) firstlen = (int)strlen(c0.u.s ? c0.u.s : "");
    }
    int take = 0;
    if (firstlen >= want) {
        Value c = arr->items[0];
        unsigned char *p = NULL; int pn = 0;
        if (c.t == V_OBJ && modb_get_ta_bytes(vm, c, &p, &pn)) {
            take = want;
            Value out = mods_bytes_value(vm, p, take, enc);
            free(p);
            if (pn >= take) {
                unsigned char *p2 = NULL; int pn2 = 0;
                if (modb_get_ta_bytes(vm, c, &p2, &pn2)) {
                    if (pn2 > take) arr->items[0] = mods_bytes_buf(vm, p2 + take, pn2 - take);
                    else mods_shift(arr);
                    free(p2);
                }
            }
            mods_sync_props(vm, self, st);
            if (arr->len == 0 && mods_geti(vm, st, "\001eof", 0)) mods_schedule_end(vm, self, st);
            return out;
        }
    }
    while (arr->len > 0 && (int)all.len < want) {
        Value c = arr->items[0];
        Buf one; buf_init(&one);
        if (!mods_chunk_to_bytes(vm, c, &one)) { free(one.data); free(all.data); return v_undef(); }
        int remain = want - (int)all.len;
        if ((int)one.len <= remain) {
            for (size_t i = 0; i < one.len; i++) buf_putc(&all, one.data[i]);
            mods_shift(arr);
        } else {
            for (int i = 0; i < remain; i++) buf_putc(&all, one.data[i]);
            Value rest = mods_bytes_buf(vm, (const unsigned char *)one.data + remain, (int)one.len - remain);
            arr->items[0] = rest;
            free(one.data);
            break;
        }
        free(one.data);
    }
    take = (int)all.len;
    Value out = mods_bytes_value(vm, (const unsigned char *)all.data, take, enc);
    free(all.data);
    mods_sync_props(vm, self, st);
    if (arr->len == 0 && mods_geti(vm, st, "\001eof", 0)) mods_schedule_end(vm, self, st);
    return out;
}
static Value mods_push_method(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) return v_bool(0);
    if (mods_geti(vm, st, "\001destroyed", 0)) return v_bool(0);
    return mods_push_value(vm, self, st, argc > 0 ? argv[0] : v_null());
}
static Value mods_write_impl(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) { vm_throw_type(vm, "The \"this\" value must be a Writable stream"); return v_undef(); }
    if (mods_geti(vm, st, "\001destroyed", 0)) return v_bool(0);
    if (mods_geti(vm, st, "\001endedIn", 0)) {
        modn_throw_code(vm, "Error", "ERR_STREAM_WRITE_AFTER_END", "write after end");
        return v_undef();
    }
    Value chunk = argc > 0 ? argv[0] : v_undef();
    int encId = MODB_ENC_UTF8;
    if (argc > 1 && argv[1].t == V_STR) {
        encId = modb_enc_id(argv[1].u.s ? argv[1].u.s : "");
        if (!encId) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", argv[1].u.s ? argv[1].u.s : ""); vm_throw_type(vm, msg); return v_undef(); }
    }
    Value cb = v_undef();
    for (int i = argc - 1; i >= 1; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
    int objMode = mods_geti(vm, st, "\001objMode", 0);
    chunk = mods_normalize_chunk(vm, chunk, encId, objMode);
    if (vm_stopped(vm)) return v_undef();
    int kind = mods_geti(vm, st, "\001kind", 0);
    if (!(kind == MODS_K_WRITABLE || kind == MODS_K_DUPLEX || kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH)) {
        vm_throw_type(vm, "The \"this\" value must be a Writable stream");
        return v_undef();
    }
    if (kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH) {
        Value trv = get_property(vm, self, "_transform");
        if (vm_stopped(vm)) return v_undef();
        if (value_is_callable_value(trv)) {
            Obj *h = NULL;
            Value cbfn = mods_make_helper("transformCallback", 4301, &h);
            obj_set(h, "\001self", self);
            obj_set(h, "\001cb", cb);
            Value args[3]; args[0] = chunk; args[1] = v_str("buffer"); args[2] = cbfn;
            call_value(vm, trv, self, 3, args);
            return v_bool(1);
        }
        mods_push_value(vm, self, st, chunk);
        if (vm_stopped(vm)) return v_undef();
        mods_schedule_cb(vm, cb, 0, v_null());
        return v_bool(1);
    }
    Value wrv = get_property(vm, self, "_write");
    if (vm_stopped(vm)) return v_undef();
    if (value_is_callable_value(wrv)) {
        Obj *h = NULL;
        Value cbfn = mods_make_helper("writeCallback", 4310, &h);
        obj_set(h, "\001self", self);
        obj_set(h, "\001cb", cb);
        Value args[3]; args[0] = chunk; args[1] = v_str("buffer"); args[2] = cbfn;
        call_value(vm, wrv, self, 3, args);
        return v_bool(1);
    }
    mods_schedule_cb(vm, cb, 0, v_null());
    return v_bool(1);
}
static Value mods_end_impl(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) return self;
    if (mods_geti(vm, st, "\001endedIn", 0)) return self;
    Value endcb = v_undef();
    for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { endcb = argv[i]; break; }
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL && !value_is_callable_value(argv[0])) {
        Value wargs[2]; wargs[0] = argv[0]; wargs[1] = (argc > 1 && !value_is_callable_value(argv[1])) ? argv[1] : v_undef();
        mods_write_impl(vm, self, 2, wargs);
        if (vm_stopped(vm)) return v_undef();
    }
    mods_seti(vm, st, "\001endedIn", 1);
    mods_sync_props(vm, self, st);
    int kind = mods_geti(vm, st, "\001kind", 0);
    if (kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH || kind == MODS_K_DUPLEX) {
        Value flv = get_property(vm, self, "_flush");
        if (vm_stopped(vm)) return v_undef();
        if (value_is_callable_value(flv)) {
            Obj *h = NULL;
            Value cbfn = mods_make_helper("flushCallback", 4311, &h);
            obj_set(h, "\001self", self);
            obj_set(h, "\001cb", endcb);
            call_value(vm, flv, self, 1, &cbfn);
            return self;
        }
    }
    Value finv = get_property(vm, self, "_final");
    if (vm_stopped(vm)) return v_undef();
    if (value_is_callable_value(finv)) {
        Obj *h = NULL;
        Value cbfn = mods_make_helper("finalCallback", 4312, &h);
        obj_set(h, "\001self", self);
        obj_set(h, "\001cb", endcb);
        call_value(vm, finv, self, 1, &cbfn);
        return self;
    }
    if (kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH) {
        mods_push_value(vm, self, st, v_null());
        if (vm_stopped(vm)) return v_undef();
        mods_schedule_finish(vm, self, st, endcb);
    } else {
        mods_schedule_finish(vm, self, st, endcb);
    }
    return self;
}
static Value mods_destroy_impl(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) return self;
    if (mods_geti(vm, st, "\001destroyed", 0)) return self;
    mods_seti(vm, st, "\001destroyed", 1);
    Obj *arr = mods_chunks(vm, st); if (arr) arr->len = 0;
    mods_sync_props(vm, self, st);
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
        obj_set(st, "\001errored", argv[0]);
        if (mods_has_listener(vm, self, "error")) {
            Value args[2]; args[0] = v_str("error"); args[1] = argv[0];
            mods_emit_argv(vm, self, 2, args);
        }
    }
    if (!vm_stopped(vm)) mods_close_once(vm, self, st);
    return self;
}
static Value mods_pipe_impl(VM *vm, Value self, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) { vm_throw_type(vm, "The \"dest\" argument must be a stream"); return v_undef(); }
    Value dest = argv[0];
    Obj *h1 = NULL;
    Value datafn = mods_make_helper("pipeData", 4302, &h1);
    obj_set(h1, "\001dest", dest);
    Obj *h2 = NULL;
    Value endfn = mods_make_helper("pipeEnd", 4303, &h2);
    obj_set(h2, "\001dest", dest);
    Value args[2]; args[0] = v_str("data"); args[1] = datafn;
    modn_events_add(vm, self, 2, args, 0, 0);
    args[0] = v_str("end"); args[1] = endfn;
    modn_events_add(vm, self, 2, args, 0, 0);
    Obj *st = mods_state(vm, self);
    if (st) {
        Value pv = get_property(vm, v_obj(st), "\001pipes");
        Obj *pipes = (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) ? pv.u.o : NULL;
        if (!pipes) { pipes = obj_new(OBJ_ARRAY); obj_set(st, "\001pipes", v_obj(pipes)); }
        Obj *entry = obj_new(OBJ_ARRAY);
        array_push_raw(entry, dest); array_push_raw(entry, datafn); array_push_raw(entry, endfn);
        array_push_raw(pipes, v_obj(entry));
        mods_seti(vm, st, "\001flowing", 1);
        mods_sync_props(vm, self, st);
        mods_schedule_pump(vm, self, st);
    }
    return dest;
}
static Value mods_unpipe_impl(VM *vm, Value self, int argc, Value *argv) {
    Obj *st = mods_state(vm, self);
    if (!st) return self;
    Value only = (argc > 0 && argv[0].t == V_OBJ) ? argv[0] : v_undef();
    Value pv = get_property(vm, v_obj(st), "\001pipes");
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_ARRAY) {
        Obj *pipes = pv.u.o;
        int keep = 0;
        for (int i = 0; i < pipes->len; i++) {
            Value en = pipes->items[i];
            if (en.t != V_OBJ || !en.u.o || en.u.o->type != OBJ_ARRAY || en.u.o->len < 3) continue;
            Obj *e = en.u.o;
            if (only.t == V_OBJ && only.u.o && e->items[0].t == V_OBJ && e->items[0].u.o != only.u.o) {
                pipes->items[keep++] = en; continue;
            }
            Value args[3]; args[0] = v_str("data"); args[1] = e->items[1];
            modn_events_method(vm, self, 2, args, 4001, "removeListener");
            args[0] = v_str("end"); args[1] = e->items[2];
            modn_events_method(vm, self, 2, args, 4001, "removeListener");
        }
        pipes->len = keep;
    }
    if (only.t == V_UNDEF) mods_seti(vm, st, "\001flowing", 0);
    mods_sync_props(vm, self, st);
    return self;
}
static Value mods_from_impl(VM *vm, int argc, Value *argv) {
    Value cv = env_get(vm->global, "\001stream_Readable");
    Obj *proto = NULL;
    if (cv.t == V_OBJ && cv.u.o) {
        Value pv = get_property(vm, cv, "prototype");
        if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) proto = pv.u.o;
    }
    Obj *self = obj_new(OBJ_OBJECT);
    if (proto) self->proto = proto;
    Value selfv = v_obj(self);
    Obj *st = mods_state_new(vm, selfv, MODS_K_READABLE);
    mods_seti(vm, st, "\001objMode", 1);
    mods_seti(vm, st, "\001fromSource", 1);
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
        Value om = get_property(vm, argv[1], "objectMode");
        if (!vm_stopped(vm) && om.t == V_BOOL) mods_seti(vm, st, "\001objMode", om.u.b ? 1 : 0);
    }
    mods_sync_props(vm, selfv, st);
    Value src = argc > 0 ? argv[0] : v_undef();
    if (src.t == V_STR) {
        size_t u = string_utf16_length(src.u.s ? src.u.s : "");
        for (size_t i = 0; i < u; i++) {
            char *ch = string_utf16_unit_string(src.u.s ? src.u.s : "", i);
            mods_push_value(vm, selfv, st, v_str(ch ? ch : ""));
            free(ch);
            if (vm_stopped(vm)) break;
        }
    } else if (src.t == V_OBJ && src.u.o && src.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < src.u.o->len; i++) {
            mods_push_value(vm, selfv, st, src.u.o->items[i]);
            if (vm_stopped(vm)) break;
        }
    } else if (src.t == V_OBJ && src.u.o) {
        Value lenv = get_property(vm, src, "length");
        int n = (!vm_stopped(vm) && lenv.t == V_NUM) ? (int)lenv.u.n : 0;
        if (n > 0) for (int i = 0; i < n; i++) {
            char key[32]; snprintf(key, sizeof(key), "%d", i);
            Value item = get_property(vm, src, key);
            if (vm_stopped(vm)) break;
            mods_push_value(vm, selfv, st, item);
        }
    }
    if (vm_stopped(vm)) return v_undef();
    mods_push_value(vm, selfv, st, v_null());
    return selfv;
}
static void mods_attach_finished(VM *vm, Value stream, Value cb, int promiseMode) {
    Obj *done = obj_new(OBJ_OBJECT);
    obj_set(done, "called", v_bool(0));
    if (promiseMode) {
        Obj *p = promise_new(vm);
        Obj *h1 = NULL; Value ok = mods_make_helper("streamPromiseDone", 4325, &h1);
        obj_set(h1, "\001promise", v_obj(p)); obj_set(h1, "\001done", v_obj(done));
        Obj *h2 = NULL; Value er = mods_make_helper("streamPromiseError", 4326, &h2);
        obj_set(h2, "\001promise", v_obj(p)); obj_set(h2, "\001done", v_obj(done));
        Value args[2];
        args[0] = v_str("end"); args[1] = ok; modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("finish"); modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("close"); modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("error"); args[1] = er; modn_events_add(vm, stream, 2, args, 0, 0);
        /* store promise for caller via hidden on stream */
        (void)cb;
    } else {
        Obj *h1 = NULL; Value ok = mods_make_helper("streamFinishedDone", 4320, &h1);
        obj_set(h1, "\001cb", cb); obj_set(h1, "\001done", v_obj(done));
        Obj *h2 = NULL; Value er = mods_make_helper("streamFinishedError", 4321, &h2);
        obj_set(h2, "\001cb", cb); obj_set(h2, "\001done", v_obj(done));
        Value args[2];
        args[0] = v_str("end"); args[1] = ok; modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("finish"); modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("close"); modn_events_add(vm, stream, 2, args, 0, 0);
        args[0] = v_str("error"); args[1] = er; modn_events_add(vm, stream, 2, args, 0, 0);
    }
}
static Value mods_finished_promise(VM *vm, Value stream) {
    Obj *p = promise_new(vm);
    Obj *done = obj_new(OBJ_OBJECT);
    obj_set(done, "called", v_bool(0));
    Obj *h1 = NULL; Value ok = mods_make_helper("streamPromiseDone", 4325, &h1);
    obj_set(h1, "\001promise", v_obj(p)); obj_set(h1, "\001done", v_obj(done));
    Obj *h2 = NULL; Value er = mods_make_helper("streamPromiseError", 4326, &h2);
    obj_set(h2, "\001promise", v_obj(p)); obj_set(h2, "\001done", v_obj(done));
    Value args[2];
    args[0] = v_str("end"); args[1] = ok; modn_events_add(vm, stream, 2, args, 0, 0);
    args[0] = v_str("finish"); modn_events_add(vm, stream, 2, args, 0, 0);
    args[0] = v_str("close"); modn_events_add(vm, stream, 2, args, 0, 0);
    args[0] = v_str("error"); args[1] = er; modn_events_add(vm, stream, 2, args, 0, 0);
    return v_obj(p);
}
static Value mods_pipeline_run(VM *vm, int argc, Value *argv, Value cb, int promiseMode) {
    int n = argc;
    if (!promiseMode && value_is_callable_value(cb)) n = argc - 1;
    if (n < 2) {
        if (promiseMode) {
            Obj *p = promise_new(vm);
            Value err; vm_throw_type(vm, "The \"streams\" argument must contain at least two streams");
            if (vm->throwing) { err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; }
            else err = v_str("pipeline error");
            promise_settle(vm, p, 2, err);
            return v_obj(p);
        }
        Value err; vm_throw_type(vm, "The \"streams\" argument must contain at least two streams");
        if (vm->throwing) { err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0; }
        mods_call_cb(vm, cb, 1, &err);
        return v_undef();
    }
    Obj *done = obj_new(OBJ_OBJECT);
    obj_set(done, "called", v_bool(0));
    Value ok, er;
    if (promiseMode) {
        Obj *p = promise_new(vm);
        Obj *h1 = NULL; ok = mods_make_helper("pipelinePromiseDone", 4325, &h1);
        obj_set(h1, "\001promise", v_obj(p)); obj_set(h1, "\001done", v_obj(done));
        Obj *h2 = NULL; er = mods_make_helper("pipelinePromiseError", 4326, &h2);
        obj_set(h2, "\001promise", v_obj(p)); obj_set(h2, "\001done", v_obj(done));
    } else {
        Obj *h1 = NULL; ok = mods_make_helper("pipelineDone", 4320, &h1);
        obj_set(h1, "\001cb", cb); obj_set(h1, "\001done", v_obj(done));
        Obj *h2 = NULL; er = mods_make_helper("pipelineError", 4321, &h2);
        obj_set(h2, "\001cb", cb); obj_set(h2, "\001done", v_obj(done));
    }
    for (int i = 0; i < n; i++) {
        if (argv[i].t != V_OBJ || !argv[i].u.o) continue;
        Value args[2]; args[0] = v_str("error"); args[1] = er;
        modn_events_add(vm, argv[i], 2, args, 0, 0);
    }
    Value last = argv[n - 1];
    if (last.t == V_OBJ && last.u.o) {
        Value args[2];
        args[0] = v_str("end"); args[1] = ok; modn_events_add(vm, last, 2, args, 0, 0);
        args[0] = v_str("finish"); modn_events_add(vm, last, 2, args, 0, 0);
    }
    for (int i = 0; i + 1 < n; i++) {
        if (argv[i].t != V_OBJ || !argv[i].u.o) continue;
        Value pipev = get_property(vm, argv[i], "pipe");
        if (vm_stopped(vm)) break;
        if (value_is_callable_value(pipev)) {
            Value dst = argv[i + 1];
            call_value(vm, pipev, argv[i], 1, &dst);
            if (vm_stopped(vm)) break;
        }
    }
    if (promiseMode) {
        /* promise is stored in ok helper context; retrieve */
        Value pv = mods_ctx_get(vm, ok.t == V_OBJ ? ok.u.o : NULL, "\001promise");
        return pv;
    }
    return last;
}
static Value mods_helper_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    (void)thisv; (void)name;
    Obj *fn = vm->active_native;
    if (mode >= 4300 && mode < 4301) { return v_undef(); }
    if (mode >= 4301 && mode < 4302) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Obj *st = mods_state(vm, self);
        Value err = argc > 0 ? argv[0] : v_undef();
        if (err.t != V_UNDEF && err.t != V_NULL) {
            mods_destroy_impl(vm, self, 1, &err);
            mods_call_cb(vm, cb, 1, &err);
            return v_undef();
        }
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL && st) {
            mods_push_value(vm, self, st, argv[1]);
        }
        mods_schedule_cb(vm, cb, 0, v_null());
        return v_undef();
    }
    if (mode >= 4302 && mode < 4303) {
        Value dest = mods_ctx_obj(vm, fn, "\001dest");
        if (dest.t == V_OBJ && dest.u.o && argc > 0) {
            Value wr = get_property(vm, dest, "write");
            if (vm_stopped(vm)) return v_undef();
            if (value_is_callable_value(wr)) call_value(vm, wr, dest, 1, &argv[0]);
        }
        return v_undef();
    }
    if (mode >= 4303 && mode < 4304) {
        Value dest = mods_ctx_obj(vm, fn, "\001dest");
        if (dest.t == V_OBJ && dest.u.o) {
            Value en = get_property(vm, dest, "end");
            if (vm_stopped(vm)) return v_undef();
            if (value_is_callable_value(en)) call_value(vm, en, dest, 0, NULL);
        }
        return v_undef();
    }
    if (mode >= 4310 && mode < 4311) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value err = argc > 0 ? argv[0] : v_undef();
        if (err.t != V_UNDEF && err.t != V_NULL) {
            mods_destroy_impl(vm, self, 1, &err);
            mods_schedule_cb(vm, cb, 1, err);
        } else mods_schedule_cb(vm, cb, 0, v_null());
        return v_undef();
    }
    if (mode >= 4311 && mode < 4312) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value err = argc > 0 ? argv[0] : v_undef();
        if (err.t != V_UNDEF && err.t != V_NULL) {
            mods_destroy_impl(vm, self, 1, &err);
            mods_call_cb(vm, cb, 1, &err);
            return v_undef();
        }
        Obj *st = mods_state(vm, self);
        if (st) {
            mods_push_value(vm, self, st, v_null());
            if (!vm_stopped(vm)) mods_schedule_finish(vm, self, st, cb);
        } else mods_call_cb(vm, cb, 0, NULL);
        return v_undef();
    }
    if (mode >= 4312 && mode < 4313) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value err = argc > 0 ? argv[0] : v_undef();
        if (err.t != V_UNDEF && err.t != V_NULL) {
            mods_destroy_impl(vm, self, 1, &err);
            mods_call_cb(vm, cb, 1, &err);
            return v_undef();
        }
        Obj *st = mods_state(vm, self);
        if (st) {
            int kind = mods_geti(vm, st, "\001kind", 0);
            if ((kind == MODS_K_TRANSFORM || kind == MODS_K_PASSTHROUGH) && !mods_geti(vm, st, "\001eof", 0))
                mods_push_value(vm, self, st, v_null());
            if (vm_stopped(vm)) return v_undef();
            mods_schedule_finish(vm, self, st, cb);
        } else mods_call_cb(vm, cb, 0, NULL);
        return v_undef();
    }
    if (mode >= 4320 && mode < 4321) {
        Value done = mods_ctx_obj(vm, fn, "\001done");
        if (done.t == V_OBJ && done.u.o) {
            Value called = get_property(vm, done, "called");
            if (!vm_stopped(vm) && called.t == V_BOOL && called.u.b) return v_undef();
            obj_set(done.u.o, "called", v_bool(1));
        }
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value arg = v_null();
        mods_call_cb(vm, cb, 1, &arg);
        return v_undef();
    }
    if (mode >= 4321 && mode < 4322) {
        Value done = mods_ctx_obj(vm, fn, "\001done");
        if (done.t == V_OBJ && done.u.o) {
            Value called = get_property(vm, done, "called");
            if (!vm_stopped(vm) && called.t == V_BOOL && called.u.b) return v_undef();
            obj_set(done.u.o, "called", v_bool(1));
        }
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value err = argc > 0 ? argv[0] : v_undef();
        if (err.t == V_UNDEF) {
            vm_throw_named(vm, "Error", "Unhandled stream error");
            err = vm->throwing ? vm->thrown : v_str("stream error");
            if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
        }
        mods_call_cb(vm, cb, 1, &err);
        return v_undef();
    }
    if (mode >= 4325 && mode < 4326) {
        Value done = mods_ctx_obj(vm, fn, "\001done");
        if (done.t == V_OBJ && done.u.o) {
            Value called = get_property(vm, done, "called");
            if (!vm_stopped(vm) && called.t == V_BOOL && called.u.b) return v_undef();
            obj_set(done.u.o, "called", v_bool(1));
        }
        Value pv = mods_ctx_obj(vm, fn, "\001promise");
        if (pv.t == V_OBJ && pv.u.o) promise_resolve_value(vm, pv.u.o, v_undef());
        return v_undef();
    }
    if (mode >= 4326 && mode < 4327) {
        Value done = mods_ctx_obj(vm, fn, "\001done");
        if (done.t == V_OBJ && done.u.o) {
            Value called = get_property(vm, done, "called");
            if (!vm_stopped(vm) && called.t == V_BOOL && called.u.b) return v_undef();
            obj_set(done.u.o, "called", v_bool(1));
        }
        Value pv = mods_ctx_obj(vm, fn, "\001promise");
        Value err = argc > 0 ? argv[0] : v_undef();
        if (pv.t == V_OBJ && pv.u.o) promise_settle(vm, pv.u.o, 2, err);
        return v_undef();
    }
    if (mode >= 4370 && mode < 4371) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Obj *st = mods_state(vm, self);
        if (st) { mods_seti(vm, st, "\001pumpScheduled", 0); mods_pump(vm, self, st); }
        return v_undef();
    }
    if (mode >= 4371 && mode < 4372) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Obj *st = mods_state(vm, self);
        if (st) {
            mods_do_finish(vm, self, st);
            if (vm_stopped(vm)) return v_undef();
        }
        mods_call_cb(vm, cb, 0, NULL);
        return v_undef();
    }
    if (mode >= 4372 && mode < 4373) {
        Value self = mods_ctx_obj(vm, fn, "\001self");
        Obj *st = mods_state(vm, self);
        if (st) { mods_seti(vm, st, "\001endScheduled", 0); mods_finish_readable(vm, self, st); }
        return v_undef();
    }
    if (mode >= 4373 && mode < 4374) {
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value has = mods_ctx_get(vm, fn, "\001hasErr");
        if (has.t == V_BOOL && has.u.b) {
            Value err = mods_ctx_get(vm, fn, "\001err");
            mods_call_cb(vm, cb, 1, &err);
        } else mods_call_cb(vm, cb, 0, NULL);
        return v_undef();
    }
    return v_undef();
}
static Value mods_proto_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    (void)mode;
    if (!strcmp(name, "on") || !strcmp(name, "addListener") || !strcmp(name, "once") ||
        !strcmp(name, "prependListener") || !strcmp(name, "prependOnceListener")) {
        int once = !strcmp(name, "once") || !strcmp(name, "prependOnceListener");
        int prepend = !strcmp(name, "prependListener") || !strcmp(name, "prependOnceListener");
        Value r = modn_events_add(vm, thisv, argc, argv, once, prepend);
        if (vm_stopped(vm)) return r;
        if (argc > 0 && argv[0].t == V_STR && argv[0].u.s && !strcmp(argv[0].u.s, "data")) {
            Obj *st = mods_state(vm, thisv);
            if (st) { mods_seti(vm, st, "\001flowing", 1); mods_sync_props(vm, thisv, st); mods_schedule_pump(vm, thisv, st); }
        }
        return r;
    }
    if (!strcmp(name, "off") || !strcmp(name, "removeListener") || !strcmp(name, "emit") ||
        !strcmp(name, "listeners") || !strcmp(name, "rawListeners") || !strcmp(name, "listenerCount") ||
        !strcmp(name, "removeAllListeners") || !strcmp(name, "eventNames") ||
        !strcmp(name, "setMaxListeners") || !strcmp(name, "getMaxListeners") || !strcmp(name, "hasListeners"))
        return modn_events_method(vm, thisv, argc, argv, 4001, name);
    if (!strcmp(name, "push")) return mods_push_method(vm, thisv, argc, argv);
    if (!strcmp(name, "read")) return mods_read_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "unshift")) {
        Obj *st = mods_state(vm, thisv);
        if (!st || argc < 1) return v_undef();
        Value chunk = mods_normalize_chunk(vm, argv[0], MODB_ENC_UTF8, mods_geti(vm, st, "\001objMode", 0));
        if (vm_stopped(vm)) return v_undef();
        mods_unshift(mods_chunks(vm, st), chunk);
        mods_sync_props(vm, thisv, st);
        return v_undef();
    }
    if (!strcmp(name, "setEncoding")) {
        Obj *st = mods_state(vm, thisv);
        if (!st) return thisv;
        int id = MODB_ENC_UTF8;
        if (argc > 0 && argv[0].t == V_STR) {
            id = modb_enc_id(argv[0].u.s ? argv[0].u.s : "");
            if (!id) { vm_throw_type(vm, "Unknown encoding"); return v_undef(); }
        }
        obj_set(st, "\001encId", v_num(id));
        obj_set(st, "\001encoding", v_str(argc > 0 && argv[0].t == V_STR && argv[0].u.s ? argv[0].u.s : "utf8"));
        mods_sync_props(vm, thisv, st);
        return thisv;
    }
    if (!strcmp(name, "resume")) {
        Obj *st = mods_state(vm, thisv);
        if (st) { mods_seti(vm, st, "\001flowing", 1); mods_sync_props(vm, thisv, st); mods_schedule_pump(vm, thisv, st); }
        return thisv;
    }
    if (!strcmp(name, "pause")) {
        Obj *st = mods_state(vm, thisv);
        if (st) { mods_seti(vm, st, "\001flowing", 0); mods_sync_props(vm, thisv, st); }
        return thisv;
    }
    if (!strcmp(name, "isPaused")) {
        Obj *st = mods_state(vm, thisv);
        return v_bool(st ? !mods_geti(vm, st, "\001flowing", 0) : 1);
    }
    if (!strcmp(name, "pipe")) return mods_pipe_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "unpipe")) return mods_unpipe_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "destroy")) return mods_destroy_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "write")) return mods_write_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "end")) return mods_end_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "cork") || !strcmp(name, "uncork")) return thisv;
    if (!strcmp(name, "destroySoon")) return mods_destroy_impl(vm, thisv, argc, argv);
    if (!strcmp(name, "setDefaultEncoding")) {
        Obj *st = mods_state(vm, thisv);
        if (st && argc > 0 && argv[0].t == V_STR && argv[0].u.s) obj_set(st, "\001defaultEncoding", argv[0]);
        return thisv;
    }
    return v_undef();
}
static Value mods_ctor_native(VM *vm, Value thisv, int argc, Value *argv, double mode) {
    if (mode >= 4100 && mode < 4101) return mods_ctor_value(vm, thisv, MODS_K_READABLE, argc, argv);
    if (mode >= 4110 && mode < 4111) return mods_ctor_value(vm, thisv, MODS_K_WRITABLE, argc, argv);
    if (mode >= 4120 && mode < 4121) return mods_ctor_value(vm, thisv, MODS_K_DUPLEX, argc, argv);
    if (mode >= 4130 && mode < 4131) return mods_ctor_value(vm, thisv, MODS_K_TRANSFORM, argc, argv);
    if (mode >= 4140 && mode < 4141) return mods_ctor_value(vm, thisv, MODS_K_PASSTHROUGH, argc, argv);
    if (mode >= 4180 && mode < 4181) return mods_from_impl(vm, argc, argv);
    return v_undef();
}
static void mods_def_m(Obj *proto, const char *name, double mode) {
    Value fv = modn_new_fn(name, mode);
    obj_set(proto, name, fv);
    Prop *pr = obj_find_prop(proto, name);
    if (pr) pr->enumerable = 0;
}
static Obj *mods_make_proto(Obj *parent) {
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = parent;
    return p;
}
static Obj *mods_make_ctor_obj(VM *vm, const char *name, double mode, Obj *proto) {
    Value fv = modn_new_fn(name, mode);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    if (!f) return NULL;
    obj_set(f, "prototype", v_obj(proto));
    Prop *pp = obj_find_prop(f, "prototype");
    if (pp) { pp->enumerable = 0; pp->writable = 0; }
    obj_set(proto, "constructor", v_obj(f));
    Prop *cp = obj_find_prop(proto, "constructor");
    if (cp) cp->enumerable = 0;
    return f;
}
static Value msx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *msx_stream_proto(VM *vm, Obj *stream_fn, Obj *ee_proto);
static Obj *mods_make_stream_module(VM *vm) {
    Obj *ee_proto = vm->object_proto;
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = get_property(vm, ev, "EventEmitter");
        if (!vm_stopped(vm) && ee.t == V_OBJ && ee.u.o) {
            Value ep = get_property(vm, ee, "prototype");
            if (!vm_stopped(vm) && ep.t == V_OBJ && ep.u.o) ee_proto = ep.u.o;
        }
    }
    Value modfv = modn_new_fn("Stream", 15509);
    Obj *mod = modfv.t == V_OBJ ? modfv.u.o : obj_new(OBJ_OBJECT);
    Obj *sp = msx_stream_proto(vm, mod, ee_proto);
    obj_define_data(mod, "prototype", v_obj(sp), 1, 0, 0);
    Obj *rp = mods_make_proto(ee_proto);
    Obj *wp = mods_make_proto(ee_proto);
    Obj *dp = mods_make_proto(rp);
    Obj *tp = mods_make_proto(dp);
    Obj *pp = mods_make_proto(tp);
    const char *rmeths[] = {"on","addListener","once","prependListener","prependOnceListener","off","removeListener","emit",
        "listeners","rawListeners","listenerCount","removeAllListeners","eventNames","setMaxListeners","getMaxListeners","hasListeners",
        "push","read","unshift","setEncoding","resume","pause","isPaused","pipe","unpipe","destroy",NULL};
    const char *wmeths[] = {"write","end","cork","uncork","setDefaultEncoding","destroy","destroySoon",NULL};
    for (int i = 0; rmeths[i]; i++) mods_def_m(rp, rmeths[i], 4200);
    for (int i = 0; wmeths[i]; i++) mods_def_m(wp, wmeths[i], 4200);
    for (int i = 0; wmeths[i]; i++) mods_def_m(dp, wmeths[i], 4200);
    for (int i = 0; rmeths[i]; i++) { if (!obj_find_prop(dp, rmeths[i])) mods_def_m(dp, rmeths[i], 4200); }
    /* Transform and PassThrough inherit all methods through the prototype chain. */
    Obj *rc = mods_make_ctor_obj(vm, "Readable", 4100, rp);
    Obj *wc = mods_make_ctor_obj(vm, "Writable", 4110, wp);
    Obj *dc = mods_make_ctor_obj(vm, "Duplex", 4120, dp);
    Obj *tc = mods_make_ctor_obj(vm, "Transform", 4130, tp);
    Obj *pc = mods_make_ctor_obj(vm, "PassThrough", 4140, pp);
    if (rc) {
        modn_def(rc, "from", 4180);
        env_define(vm->global, "\001stream_Readable", v_obj(rc));
    }
    modn_def(mod, "isDestroyed", 15500);
    modn_def(mod, "isDisturbed", 15501);
    modn_def(mod, "isErrored", 15502);
    modn_def(mod, "isReadable", 15503);
    modn_def(mod, "isWritable", 15504);
    if (rc) obj_set(mod, "Readable", v_obj(rc));
    if (wc) obj_set(mod, "Writable", v_obj(wc));
    if (dc) obj_set(mod, "Duplex", v_obj(dc));
    if (tc) obj_set(mod, "Transform", v_obj(tc));
    if (pc) obj_set(mod, "PassThrough", v_obj(pc));
    modn_def(mod, "duplexPair", 15505);
    modn_def(mod, "pipeline", 4360);
    modn_def(mod, "addAbortSignal", 4364);
    modn_def(mod, "finished", 4361);
    modn_def(mod, "destroy", 15506);
    modn_def(mod, "compose", 4365);
    modn_def(mod, "setDefaultHighWaterMark", 15507);
    modn_def(mod, "getDefaultHighWaterMark", 15508);
    Obj *prom = obj_new(OBJ_OBJECT);
    modn_def(prom, "pipeline", 4362);
    modn_def(prom, "finished", 4363);
    obj_set(mod, "promises", v_obj(prom));
    obj_set(mod, "Stream", v_obj(mod));
    modn_def(mod, "_isArrayBufferView", 15512);
    modn_def(mod, "_isUint8Array", 15513);
    modn_def(mod, "_uint8ArrayToBuffer", 15514);
    if (tc && rc) {
        Value fr = get_property(vm, v_obj(rc), "from");
        if (!vm_stopped(vm) && fr.t == V_OBJ && fr.u.o) obj_set(tc, "from", fr);
    }
    msr_augment_stream(vm, mod);
    msp_augment_stream(vm, mod);
    return mod;
}
static Value mods_module_native(VM *vm, int argc, Value *argv, double mode) {
    if (mode >= 4300 && mode < 4400) {
        if (mode >= 4360 && mode < 4361) {
            Value cb = (argc > 0 && value_is_callable_value(argv[argc - 1])) ? argv[argc - 1] : v_undef();
            Value r = mods_pipeline_run(vm, argc, argv, cb, 0);
            (void)r;
            return v_undef();
        }
        if (mode >= 4361 && mode < 4362) {
            if (argc < 2 || argv[0].t != V_OBJ || !value_is_callable_value(argv[1])) {
                vm_throw_type(vm, "The \"callback\" argument must be of type function");
                return v_undef();
            }
            mods_attach_finished(vm, argv[0], argv[1], 0);
            return modn_new_fn("cleanup", 4300);
        }
        if (mode >= 4362 && mode < 4363) {
            return mods_pipeline_run(vm, argc, argv, v_undef(), 1);
        }
        if (mode >= 4363 && mode < 4364) {
            if (argc < 1 || argv[0].t != V_OBJ) { vm_throw_type(vm, "The \"stream\" argument must be a stream"); return v_undef(); }
            return mods_finished_promise(vm, argv[0]);
        }
        if (mode >= 4364 && mode < 4365) {
            if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
                Value av = get_property(vm, argv[1], "aborted");
                if (!vm_stopped(vm) && av.t == V_BOOL && av.u.b && argc > 0) {
                    Value errv = v_str("The operation was aborted");
                    mods_destroy_impl(vm, argv[0], 1, &errv);
                }
            }
            return argc > 0 ? argv[0] : v_undef();
        }
        if (mode >= 4365 && mode < 4366) {
            /* compose: return first stream when simple, otherwise last */
            return argc > 0 ? argv[0] : v_undef();
        }
        return mods_helper_native(vm, v_undef(), argc, argv, mode, "");
    }
    return v_undef();
}
static Value mods_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    if (mode >= 4100 && mode < 4200) return mods_ctor_native(vm, thisv, argc, argv, mode);
    if (mode >= 4200 && mode < 4300) return mods_proto_native(vm, thisv, argc, argv, mode, name);
    if (mode >= 4300 && mode < 4400) {
        if (mode >= 4360 && mode < 4370) return mods_module_native(vm, argc, argv, mode);
        return mods_helper_native(vm, thisv, argc, argv, mode, name);
    }
    return v_undef();
}

/* ===================== Node zlib (gzip/deflate/raw, sync/async/stream, crc32) ===================== */
static int zlib_is_wrap_fmt(const char *fmt) {
    return fmt && (!strcmp(fmt, "brotli") || !strcmp(fmt, "zstd"));
}
static const unsigned char *zlib_wrap_magic(const char *fmt) {
    static const unsigned char br[4] = {'C','J','B','R'};
    static const unsigned char zs[4] = {'C','J','Z','S'};
    if (fmt && !strcmp(fmt, "brotli")) return br;
    if (fmt && !strcmp(fmt, "zstd")) return zs;
    return NULL;
}
static const char *zlib_detect_fmt(const unsigned char *in, size_t n) {
    if (n >= 4 && !memcmp(in, "CJBR", 4)) return "brotli";
    if (n >= 4 && !memcmp(in, "CJZS", 4)) return "zstd";
    if (n >= 2 && in[0] == 0x1f && in[1] == 0x8b) return "gzip";
    if (n >= 2 && (in[0] & 0x0f) == 8 && (in[0] >> 4) <= 7 && (((unsigned)in[0] * 256u + (unsigned)in[1]) % 31u) == 0) return "deflate";
    return "raw";
}
static int zlib_input_bytes(VM *vm, Value v, unsigned char **out, size_t *outlen) {
    *out = NULL; *outlen = 0;
    if (v.t == V_STR) {
        Buf b; buf_init(&b);
        modb_enc_str(v.u.s ? v.u.s : "", MODB_ENC_UTF8, &b);
        size_t n = b.len;
        char *p = buf_take(&b);
        if (!p) p = (char *)calloc(1, 1);
        *out = (unsigned char *)p; *outlen = n;
        return 1;
    }
    if (v.t == V_OBJ && v.u.o) {
        unsigned char *p = NULL; int n = 0;
        if (modb_get_ta_bytes(vm, v, &p, &n)) {
            if (!p && n == 0) p = (unsigned char *)calloc(1, 1);
            *out = p; *outlen = (size_t)n;
            return 1;
        }
        if (vm_stopped(vm)) return 0;
        if (v.u.o->type == OBJ_ARRAY) {
            size_t len = (size_t)v.u.o->len;
            unsigned char *q = (unsigned char *)malloc(len + 1);
            if (!q) { vm_throw_named(vm, "RangeError", "Out of memory"); return 0; }
            for (size_t i = 0; i < len; i++) q[i] = (unsigned char)((unsigned)value_to_number(v.u.o->items[i]) & 0xffu);
            q[len] = 0;
            *out = q; *outlen = len;
            return 1;
        }
    }
    vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, DataView, or ArrayBuffer");
    return 0;
}
static Value zlib_buffer_from(VM *vm, const unsigned char *p, size_t n) {
    if (n > 0x7fffffff) n = 0x7fffffff;
    Value out = modb_alloc_raw(vm, (int)n);
    Obj *o = out.t == V_OBJ ? out.u.o : NULL;
    if (o) for (size_t i = 0; i < n; i++) modb_byte_set(o, (int)i, p ? p[i] : 0);
    return out;
}
static int zlib_do_compress(const char *fmt, const unsigned char *in, size_t n, Buf *out) {
    if (zlib_is_wrap_fmt(fmt)) {
        Buf inner; buf_init(&inner);
        if (!zlib_do_compress("deflate", in, n, &inner)) return 0;
        const unsigned char *mag = zlib_wrap_magic(fmt);
        buf_init(out);
        buf_append_n(out, (const char *)mag, 4);
        buf_append_n(out, inner.data ? inner.data : "", inner.len);
        free(inner.data);
        return 1;
    }
    buf_init(out);
    cs_emit_comp_header(out, fmt);
    uint32_t crc = 0xffffffffu, adler = 1;
    unsigned bb = 0; int bc = 0;
    if (n > 0) {
        crc = cs_crc32_update(crc, in, n);
        adler = cs_adler32_update(adler, in, n);
        unsigned nb = 0; int nc = 0;
        if (!cs_emit_compressed(out, in, n, bb, bc, &nb, &nc)) { free(out->data); out->data = NULL; out->len = 0; return 0; }
        bb = nb; bc = nc;
    }
    unsigned fb = 0; int fc = 0;
    cs_emit_stored_bits(out, NULL, 0, 1, bb, bc, &fb, &fc);
    cs_emit_comp_trailer(out, fmt, crc, adler, (uint32_t)n);
    return 1;
}
static int zlib_do_decompress(const char *fmt, const unsigned char *in, size_t n, Buf *out, int *need, const char **err) {
    if (zlib_is_wrap_fmt(fmt)) {
        const unsigned char *mag = zlib_wrap_magic(fmt);
        if (n < 4) {
            if (mag && memcmp(in, mag, n) != 0) { buf_init(out); if (need) *need = 0; if (err) *err = "Invalid compressed data"; return 0; }
            buf_init(out); if (need) *need = 1; if (err) *err = NULL; return 0;
        }
        if (!mag || memcmp(in, mag, 4) != 0) {
            buf_init(out); if (need) *need = 0; if (err) *err = "Invalid compressed data"; return 0;
        }
        return zlib_do_decompress("deflate", in + 4, n - 4, out, need, err);
    }
    buf_init(out);
    int nd = 0; const char *e = NULL;
    int ok = ds_try_decode(fmt, in, n, out, &nd, &e);
    if (need) *need = nd;
    if (err) *err = e;
    if (!ok) { free(out->data); out->data = NULL; out->len = 0; return 0; }
    return 1;
}
static Value zlib_error_value(VM *vm, const char *code, const char *msg) {
    int oldt = vm->throwing; Value oldth = vm->thrown;
    vm->throwing = 0; vm->thrown = v_undef();
    modn_throw_code(vm, "Error", code, msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        int en = (code && strstr(code, "BUF")) ? -5 : (code && strstr(code, "MEM") ? -4 : -3);
        obj_set(vm->thrown.u.o, "errno", v_num(en));
    }
    Value e = vm->thrown;
    vm->thrown = oldth; vm->throwing = oldt;
    return e;
}
static void zlib_throw_data(VM *vm, int need, const char *err) {
    const char *code = need ? "Z_BUF_ERROR" : "Z_DATA_ERROR";
    const char *msg = need ? "unexpected end of file" : (err ? err : "Invalid compressed data");
    vm_throw_named(vm, "Error", msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        obj_set(vm->thrown.u.o, "code", v_str(code));
        obj_set(vm->thrown.u.o, "errno", v_num(need ? -5 : -3));
    }
}
static const char *zlib_fmt_for_sync(const char *name, int decomp, const unsigned char *in, size_t n) {
    if (!decomp) {
        if (strstr(name, "brotli")) return "brotli";
        if (strstr(name, "zstd")) return "zstd";
        if (strstr(name, "Raw")) return "raw";
        if (!strncmp(name, "gzip", 4)) return "gzip";
        return "deflate";
    }
    if (strstr(name, "brotli")) return "brotli";
    if (strstr(name, "zstd")) return "zstd";
    if (strstr(name, "gunzip")) return "gzip";
    if (strstr(name, "inflateRaw")) return "raw";
    if (strstr(name, "unzip")) return zlib_detect_fmt(in, n);
    return "deflate";
}
static Value zlib_sync_native(VM *vm, int argc, Value *argv, const char *name) {
    if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, DataView, or ArrayBuffer"); return v_undef(); }
    unsigned char *in = NULL; size_t n = 0;
    if (!zlib_input_bytes(vm, argv[0], &in, &n)) return v_undef();
    int decomp = strstr(name, "inflate") != NULL || strstr(name, "gunzip") != NULL || strstr(name, "unzip") != NULL || strstr(name, "Decompress") != NULL;
    const char *fmt = zlib_fmt_for_sync(name, decomp, in, n);
    Buf out; buf_init(&out);
    if (!decomp) {
        if (!zlib_do_compress(fmt, in, n, &out)) {
            free(in);
            modn_throw_code(vm, "RangeError", "Z_MEM_ERROR", "Out of memory");
            return v_undef();
        }
    } else {
        int need = 0; const char *err = NULL;
        if (!zlib_do_decompress(fmt, in, n, &out, &need, &err)) {
            free(in);
            zlib_throw_data(vm, need, err);
            return v_undef();
        }
    }
    free(in);
    Value res = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
    free(out.data);
    return res;
}
static void zlib_schedule_cb(VM *vm, Value cb, Value err, Value result) {
    Obj *h = NULL;
    Value fn = mods_make_helper("zlibCallback", 9100, &h);
    obj_set(h, "\001cb", cb);
    obj_set(h, "\001err", err);
    obj_set(h, "\001result", result);
    task_push_fn(vm, fn, 0, NULL);
}
static Value zlib_async_native(VM *vm, int argc, Value *argv, const char *name) {
    Value cb = v_undef();
    for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
    if (!value_is_callable_value(cb)) {
        vm_throw_type(vm, "The \"callback\" argument must be of type function. Received undefined");
        return v_undef();
    }
    if (argc < 1) { vm_throw_type(vm, "The \"buffer\" argument must be of type string or an instance of Buffer, TypedArray, DataView, or ArrayBuffer"); return v_undef(); }
    unsigned char *in = NULL; size_t n = 0;
    if (!zlib_input_bytes(vm, argv[0], &in, &n)) return v_undef();
    int decomp = strstr(name, "inflate") != NULL || strstr(name, "gunzip") != NULL || strstr(name, "unzip") != NULL || strstr(name, "Decompress") != NULL;
    const char *fmt = zlib_fmt_for_sync(name, decomp, in, n);
    Buf out; buf_init(&out);
    if (!decomp) {
        if (!zlib_do_compress(fmt, in, n, &out)) {
            free(in);
            Value e = zlib_error_value(vm, "Z_MEM_ERROR", "Out of memory");
            zlib_schedule_cb(vm, cb, e, v_undef());
            return v_undef();
        }
        free(in);
        Value res = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
        free(out.data);
        zlib_schedule_cb(vm, cb, v_null(), res);
        return v_undef();
    }
    int need = 0; const char *err = NULL;
    if (!zlib_do_decompress(fmt, in, n, &out, &need, &err)) {
        free(in);
        Value e = zlib_error_value(vm, need ? "Z_BUF_ERROR" : "Z_DATA_ERROR", need ? "unexpected end of file" : (err ? err : "Invalid compressed data"));
        zlib_schedule_cb(vm, cb, e, v_undef());
        return v_undef();
    }
    free(in);
    Value res = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
    free(out.data);
    zlib_schedule_cb(vm, cb, v_null(), res);
    return v_undef();
}
static Value zlib_create_stream(VM *vm, int argc, Value *argv, const char *name) {
    const char *fmt = "gzip"; int decomp = 0;
    if (!strcmp(name, "createGzip")) { fmt = "gzip"; }
    else if (!strcmp(name, "createGunzip")) { fmt = "gzip"; decomp = 1; }
    else if (!strcmp(name, "createDeflate")) { fmt = "deflate"; }
    else if (!strcmp(name, "createInflate")) { fmt = "deflate"; decomp = 1; }
    else if (!strcmp(name, "createDeflateRaw")) { fmt = "raw"; }
    else if (!strcmp(name, "createInflateRaw")) { fmt = "raw"; decomp = 1; }
    else if (!strcmp(name, "createUnzip")) { fmt = "auto"; decomp = 1; }
    else if (!strcmp(name, "createBrotliCompress")) { fmt = "brotli"; }
    else if (!strcmp(name, "createBrotliDecompress")) { fmt = "brotli"; decomp = 1; }
    else if (!strcmp(name, "createZstdCompress")) { fmt = "zstd"; }
    else if (!strcmp(name, "createZstdDecompress")) { fmt = "zstd"; decomp = 1; }
    Value sv = mod_node_builtin_exports(vm, "stream");
    Value tv = get_property(vm, sv, "Transform");
    Value pv = (tv.t == V_OBJ && tv.u.o) ? get_property(vm, tv, "prototype") : v_undef();
    Obj *o = obj_new(OBJ_OBJECT);
    if (pv.t == V_OBJ && pv.u.o) o->proto = pv.u.o;
    Value selfv = v_obj(o);
    Obj *st = mods_state_new(vm, selfv, MODS_K_TRANSFORM);
    if (st && argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) {
        Value h = get_property(vm, argv[0], "highWaterMark");
        if (!vm_stopped(vm) && h.t == V_NUM && h.u.n > 0) obj_set(st, "\001highWaterMark", h);
        Value enc = get_property(vm, argv[0], "encoding");
        if (vm_stopped(vm)) { vm->thrown = v_undef(); vm->throwing = 0; }
        else if (enc.t == V_STR && enc.u.s && *enc.u.s) { obj_set(st, "\001encoding", enc); }
    }
    obj_set(o, "\001_z_fmt", v_str(fmt));
    obj_set(o, "\001_z_decomp", v_bool(decomp));
    obj_set(o, "\001_z_started", v_bool(0));
    obj_set(o, "\001_z_crc", v_num(4294967295.0));
    obj_set(o, "\001_z_adler", v_num(1));
    obj_set(o, "\001_z_total", v_num(0));
    obj_set(o, "\001_z_bitbuf", v_num(0));
    obj_set(o, "\001_z_bitcnt", v_num(0));
    obj_set(o, "\001_z_done", v_bool(0));
    obj_set(o, "\001_z_buf", v_obj(obj_new(OBJ_ARRAY)));
    Obj *h1 = NULL;
    Value tr = mods_make_helper("zlibTransform", decomp ? 9051 : 9050, &h1);
    obj_set(o, "_transform", tr);
    Obj *h2 = NULL;
    Value fl = mods_make_helper("zlibFlush", decomp ? 9053 : 9052, &h2);
    obj_set(o, "_flush", fl);
    mods_sync_props(vm, selfv, st);
    return selfv;
}
static int zlib_obj_bool(VM *vm, Obj *o, const char *key) {
    Value v = get_property(vm, v_obj(o), key);
    if (vm_stopped(vm)) return 0;
    return value_to_bool(v);
}
static double zlib_obj_num(VM *vm, Obj *o, const char *key) {
    Value v = get_property(vm, v_obj(o), key);
    if (vm_stopped(vm) || v.t != V_NUM) return 0;
    return v.u.n;
}
static Value zlib_stream_step(VM *vm, Value thisv, int argc, Value *argv, int decomp, int flush) {
    if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Obj *o = thisv.u.o;
    Obj *st = mods_state(vm, thisv);
    Value cb = flush ? (argc > 0 ? argv[0] : v_undef()) : (argc > 2 ? argv[2] : v_undef());
    Value fv = get_property(vm, thisv, "\001_z_fmt");
    const char *fmt = (fv.t == V_STR && fv.u.s) ? fv.u.s : "gzip";
    const char *ufmt = zlib_is_wrap_fmt(fmt) ? "deflate" : fmt;
    if (flush) {
        if (decomp) {
            if (!zlib_obj_bool(vm, o, "\001_z_done")) {
                Value bv = get_property(vm, thisv, "\001_z_buf");
                Obj *arr = (bv.t == V_OBJ && bv.u.o && bv.u.o->type == OBJ_ARRAY) ? bv.u.o : NULL;
                size_t len = arr ? (size_t)arr->len : 0;
                unsigned char *in = (unsigned char *)malloc(len + 1);
                if (!in) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
                for (size_t i = 0; i < len; i++) in[i] = (unsigned char)((unsigned)value_to_number(arr->items[i]) & 0xffu);
                in[len] = 0;
                const char *dfmt = strcmp(fmt, "auto") ? fmt : zlib_detect_fmt(in, len);
                Buf out; int need = 0; const char *err = NULL;
                int ok = zlib_do_decompress(dfmt, in, len, &out, &need, &err);
                free(in);
                if (!ok) {
                    Value e = zlib_error_value(vm, need ? "Z_BUF_ERROR" : "Z_DATA_ERROR", need ? "unexpected end of file" : (err ? err : "Invalid compressed data"));
                    if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &e);
                    return v_undef();
                }
                obj_set(o, "\001_z_done", v_bool(1));
                if (arr) arr->len = 0;
                if (out.len > 0 && st) {
                    Value ob = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
                    mods_push_value(vm, thisv, st, ob);
                }
                free(out.data);
            }
            if (vm_stopped(vm)) return v_undef();
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
            return v_undef();
        }
        Buf out; buf_init(&out);
        if (!zlib_obj_bool(vm, o, "\001_z_started")) {
            if (zlib_is_wrap_fmt(fmt)) buf_append_n(&out, (const char *)zlib_wrap_magic(fmt), 4);
            cs_emit_comp_header(&out, ufmt);
            obj_set(o, "\001_z_started", v_bool(1));
        }
        unsigned bb = (unsigned)zlib_obj_num(vm, o, "\001_z_bitbuf");
        int bc = (int)zlib_obj_num(vm, o, "\001_z_bitcnt");
        unsigned nb = 0; int nc = 0;
        cs_emit_stored_bits(&out, NULL, 0, 1, bb, bc, &nb, &nc);
        obj_set(o, "\001_z_bitbuf", v_num((double)nb));
        obj_set(o, "\001_z_bitcnt", v_num((double)nc));
        uint32_t crc = (uint32_t)zlib_obj_num(vm, o, "\001_z_crc");
        uint32_t adler = (uint32_t)zlib_obj_num(vm, o, "\001_z_adler");
        uint32_t total = (uint32_t)zlib_obj_num(vm, o, "\001_z_total");
        cs_emit_comp_trailer(&out, ufmt, crc, adler, total);
        obj_set(o, "\001_z_done", v_bool(1));
        if (out.len > 0 && st) {
            Value ob = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
            mods_push_value(vm, thisv, st, ob);
        }
        free(out.data);
        if (vm_stopped(vm)) return v_undef();
        if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
        return v_undef();
    }
    Value chunk = argc > 0 ? argv[0] : v_undef();
    unsigned char *in = NULL; size_t n = 0;
    if (!zlib_input_bytes(vm, chunk, &in, &n)) return v_undef();
    if (decomp) {
        if (zlib_obj_bool(vm, o, "\001_z_done")) {
            if (n > 0) {
                free(in);
                Value e = zlib_error_value(vm, "Z_DATA_ERROR", "Unexpected trailing compressed data");
                if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &e);
                return v_undef();
            }
            free(in);
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
            return v_undef();
        }
        Value bv = get_property(vm, thisv, "\001_z_buf");
        Obj *arr = (bv.t == V_OBJ && bv.u.o && bv.u.o->type == OBJ_ARRAY) ? bv.u.o : NULL;
        if (!arr) { arr = obj_new(OBJ_ARRAY); obj_set(o, "\001_z_buf", v_obj(arr)); }
        for (size_t i = 0; i < n; i++) array_push_raw(arr, v_num((double)in[i]));
        free(in);
        size_t len = (size_t)arr->len;
        if (len == 0) { if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL); return v_undef(); }
        if (!strcmp(fmt, "auto") && len < 2) { if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL); return v_undef(); }
        unsigned char *buf = (unsigned char *)malloc(len + 1);
        if (!buf) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
        for (size_t i = 0; i < len; i++) buf[i] = (unsigned char)((unsigned)value_to_number(arr->items[i]) & 0xffu);
        buf[len] = 0;
        const char *dfmt = strcmp(fmt, "auto") ? fmt : zlib_detect_fmt(buf, len);
        Buf out; int need = 0; const char *err = NULL;
        int ok = zlib_do_decompress(dfmt, buf, len, &out, &need, &err);
        free(buf);
        if (ok) {
            obj_set(o, "\001_z_done", v_bool(1));
            arr->len = 0;
            if (out.len > 0) {
                Value ob = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
                free(out.data);
                if (value_is_callable_value(cb)) { Value a[2]; a[0] = v_null(); a[1] = ob; call_value(vm, cb, v_undef(), 2, a); }
            } else {
                free(out.data);
                if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
            }
            return v_undef();
        }
        free(out.data);
        if (need) {
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
            return v_undef();
        }
        Value e = zlib_error_value(vm, "Z_DATA_ERROR", err ? err : "Invalid compressed data");
        if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &e);
        return v_undef();
    }
    Buf out; buf_init(&out);
    if (!zlib_obj_bool(vm, o, "\001_z_started")) {
        if (zlib_is_wrap_fmt(fmt)) buf_append_n(&out, (const char *)zlib_wrap_magic(fmt), 4);
        cs_emit_comp_header(&out, ufmt);
        obj_set(o, "\001_z_started", v_bool(1));
    }
    if (n > 0) {
        uint32_t crc = (uint32_t)zlib_obj_num(vm, o, "\001_z_crc");
        uint32_t adler = (uint32_t)zlib_obj_num(vm, o, "\001_z_adler");
        uint32_t total = (uint32_t)zlib_obj_num(vm, o, "\001_z_total");
        crc = cs_crc32_update(crc, in, n);
        adler = cs_adler32_update(adler, in, n);
        total = (uint32_t)(total + (uint32_t)n);
        obj_set(o, "\001_z_crc", v_num((double)crc));
        obj_set(o, "\001_z_adler", v_num((double)adler));
        obj_set(o, "\001_z_total", v_num((double)total));
        unsigned bb = (unsigned)zlib_obj_num(vm, o, "\001_z_bitbuf");
        int bc = (int)zlib_obj_num(vm, o, "\001_z_bitcnt");
        unsigned nb = 0; int nc = 0;
        if (!cs_emit_compressed(&out, in, n, bb, bc, &nb, &nc)) {
            free(in); free(out.data);
            Value e = zlib_error_value(vm, "Z_MEM_ERROR", "Out of memory");
            if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 1, &e);
            return v_undef();
        }
        obj_set(o, "\001_z_bitbuf", v_num((double)nb));
        obj_set(o, "\001_z_bitcnt", v_num((double)nc));
    }
    free(in);
    if (out.len > 0) {
        Value ob = zlib_buffer_from(vm, (const unsigned char *)out.data, out.len);
        free(out.data);
        if (value_is_callable_value(cb)) { Value a[2]; a[0] = v_null(); a[1] = ob; call_value(vm, cb, v_undef(), 2, a); }
    } else {
        free(out.data);
        if (value_is_callable_value(cb)) call_value(vm, cb, v_undef(), 0, NULL);
    }
    return v_undef();
}
static Value zlib_crc32_native(VM *vm, int argc, Value *argv) {
    if (argc < 1) { vm_throw_type(vm, "The \"data\" argument must be of type string or an instance of Buffer, TypedArray, DataView, or ArrayBuffer"); return v_undef(); }
    unsigned char *in = NULL; size_t n = 0;
    if (!zlib_input_bytes(vm, argv[0], &in, &n)) return v_undef();
    uint32_t seed = 0;
    if (argc > 1 && argv[1].t != V_UNDEF) {
        if (argv[1].t != V_NUM) { free(in); vm_throw_type(vm, "The \"value\" argument must be of type number"); return v_undef(); }
        seed = (uint32_t)(long long)argv[1].u.n;
    }
    uint32_t res = cs_crc32_update(seed ^ 0xffffffffu, in, n) ^ 0xffffffffu;
    free(in);
    return v_num((double)res);
}
static Obj *mzx_build_module(VM *vm);
static Obj *modn_make_zlib(VM *vm) {
    return mzx_build_module(vm);
}
static Value zlib_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    if (mode >= 9100 && mode < 9101) {
        Value cb = mods_ctx_get(vm, fn, "\001cb");
        Value err = mods_ctx_get(vm, fn, "\001err");
        Value res = mods_ctx_get(vm, fn, "\001result");
        Value a[2]; a[0] = err; a[1] = res;
        mods_call_cb(vm, cb, 2, a);
        return v_undef();
    }
    if (mode >= 9050 && mode < 9060) {
        int decomp = (mode >= 9051 && mode < 9052) || (mode >= 9053 && mode < 9054);
        int flush = (mode >= 9052 && mode < 9054);
        return zlib_stream_step(vm, thisv, argc, argv, decomp, flush);
    }
    if (mode >= 9000 && mode < 9001) return zlib_sync_native(vm, argc, argv, name);
    if (mode >= 9001 && mode < 9002) return zlib_async_native(vm, argc, argv, name);
    if (mode >= 9002 && mode < 9003) return zlib_create_stream(vm, argc, argv, name);
    if (mode >= 9003 && mode < 9004) return zlib_crc32_native(vm, argc, argv);
    return v_undef();
}
/* ===================== Node stream/consumers ===================== */
static Value modn_consumer_error(VM *vm) {
    Value err = vm->throwing ? vm->thrown : v_str("stream consumer error");
    if (vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    return err;
}
static Value modn_consumers_end(VM *vm, Obj *fn) {
    Value pv = mods_ctx_obj(vm, fn, "\001promise");
    Obj *p = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : NULL;
    if (!p) return v_undef();
    int kind = (int)mods_ctx_get(vm, fn, "\001kind").u.n;
    int encid = (int)mods_ctx_get(vm, fn, "\001encid").u.n;
    if (encid <= 0) encid = MODB_ENC_UTF8;
    Buf all; buf_init(&all);
    Value chunksv = mods_ctx_obj(vm, fn, "\001chunks");
    if (chunksv.t == V_OBJ && chunksv.u.o && chunksv.u.o->type == OBJ_ARRAY) {
        Obj *arr = chunksv.u.o;
        for (int i = 0; i < arr->len; i++) {
            if (!mods_chunk_to_bytes(vm, arr->items[i], &all)) {
                free(all.data);
                Value e = modn_consumer_error(vm);
                promise_settle(vm, p, 2, e);
                return v_undef();
            }
        }
    }
    Value result = v_undef();
    if (kind == 1) {
        result = zlib_buffer_from(vm, (const unsigned char *)all.data, all.len);
    } else if (kind == 2) {
        Buf dec; buf_init(&dec);
        modb_dec_bytes((const unsigned char *)(all.data ? all.data : ""), (int)all.len, encid, &dec);
        char *str = buf_take(&dec);
        result = v_str(str ? str : "");
        free(str);
    } else if (kind == 3) {
        Buf dec; buf_init(&dec);
        modb_dec_bytes((const unsigned char *)(all.data ? all.data : ""), (int)all.len, MODB_ENC_UTF8, &dec);
        char *str = buf_take(&dec);
        int ok = 0;
        Value parsed = json_parse_cstr(vm, str ? str : "", &ok);
        if (!ok) {
            free(str);
            int oldt = vm->throwing; Value oldth = vm->thrown;
            vm->throwing = 0; vm->thrown = v_undef();
            vm_throw_named(vm, "SyntaxError", "Unexpected token in JSON");
            Value e = vm->thrown;
            vm->thrown = oldth; vm->throwing = oldt;
            free(all.data);
            promise_settle(vm, p, 2, e);
            return v_undef();
        }
        free(str);
        result = parsed;
    } else if (kind == 4) {
        Value bv = zlib_buffer_from(vm, (const unsigned char *)all.data, all.len);
        if (bv.t == V_OBJ && bv.u.o && bv.u.o->ta_buffer) result = v_obj(bv.u.o->ta_buffer);
        else result = bv;
    } else if (kind == 5) {
        result = cs_ta_from_buf(vm, (const unsigned char *)(all.data ? all.data : ""), all.len);
    } else if (kind == 6) {
        Value bv = zlib_buffer_from(vm, (const unsigned char *)all.data, all.len);
        result = body_make_blob_ex(vm, bv, NULL);
    } else {
        result = zlib_buffer_from(vm, (const unsigned char *)all.data, all.len);
    }
    free(all.data);
    if (vm_stopped(vm)) {
        if (vm->throwing) {
            Value e = modn_consumer_error(vm);
            promise_settle(vm, p, 2, e);
        }
        return v_undef();
    }
    promise_resolve_value(vm, p, result);
    return v_undef();
}
static Value modn_consumers_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv;
    if (mode >= 9510 && mode < 9513) {
        if (mode >= 9510 && mode < 9511) {
            Value chunksv = mods_ctx_obj(vm, fn, "\001chunks");
            if (chunksv.t == V_OBJ && chunksv.u.o && chunksv.u.o->type == OBJ_ARRAY && argc > 0)
                array_push_raw(chunksv.u.o, argv[0]);
            return v_undef();
        }
        if (mode >= 9511 && mode < 9512) {
            return modn_consumers_end(vm, fn);
        }
        Value pv = mods_ctx_obj(vm, fn, "\001promise");
        Value err = argc > 0 ? argv[0] : v_str("stream error");
        if (pv.t == V_OBJ && pv.u.o) promise_settle(vm, pv.u.o, 2, err);
        return v_undef();
    }
    if (mode >= 9500 && mode < 9501) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) {
            vm_throw_type(vm, "The \"stream\" argument must be an instance of ReadableStream, or an async iterable");
            return v_undef();
        }
        Value sv = argv[0];
        int kind = 1;
        if (!strcmp(name, "text")) kind = 2;
        else if (!strcmp(name, "json")) kind = 3;
        else if (!strcmp(name, "arrayBuffer")) kind = 4;
        else if (!strcmp(name, "bytes")) kind = 5;
        else if (!strcmp(name, "blob")) kind = 6;
        int encid = MODB_ENC_UTF8;
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            char *e = modn_arg(vm, argc, argv, 1);
            int id = modb_enc_id(e);
            free(e);
            if (id) encid = id;
        }
        Obj *p = promise_new(vm);
        Obj *ctx = obj_new(OBJ_OBJECT);
        obj_set(ctx, "\001promise", v_obj(p));
        obj_set(ctx, "\001kind", v_num(kind));
        obj_set(ctx, "\001encid", v_num(encid));
        Obj *chunks = obj_new(OBJ_ARRAY);
        obj_set(ctx, "\001chunks", v_obj(chunks));
        Obj *h1 = NULL; Value datafn = mods_make_helper("consumerData", 9510, &h1);
        obj_set(h1, "\001chunks", v_obj(chunks));
        Obj *h2 = NULL; Value endfn = mods_make_helper("consumerEnd", 9511, &h2);
        obj_set(h2, "\001promise", v_obj(p)); obj_set(h2, "\001kind", v_num(kind));
        obj_set(h2, "\001encid", v_num(encid)); obj_set(h2, "\001chunks", v_obj(chunks));
        Obj *h3 = NULL; Value errfn = mods_make_helper("consumerError", 9512, &h3);
        obj_set(h3, "\001promise", v_obj(p));
        Value args[2];
        args[0] = v_str("data"); args[1] = datafn; modn_events_add(vm, sv, 2, args, 0, 0);
        args[0] = v_str("end"); args[1] = endfn; modn_events_add(vm, sv, 2, args, 0, 0);
        args[0] = v_str("error"); args[1] = errfn; modn_events_add(vm, sv, 2, args, 0, 0);
        Value flow = get_property(vm, sv, "resume");
        if (!vm_stopped(vm) && value_is_callable_value(flow)) call_value(vm, flow, sv, 0, NULL);
        if (vm->throwing) {
            Value e = modn_consumer_error(vm);
            promise_settle(vm, p, 2, e);
        }
        return v_obj(p);
    }
    return v_undef();
}
static Obj *modn_make_stream_consumers(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    const char *names[] = {"buffer","text","json","arrayBuffer","bytes","blob",NULL};
    for (int i = 0; names[i]; i++) modn_def(m, names[i], 9500);
    return m;
}

/* ===================== Node string_decoder ===================== */
static Value sd_write_impl(VM *vm, Value self, int argc, Value *argv, int is_end) {
    if (self.t != V_OBJ || !self.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
    Obj *o = self.u.o;
    Value encv = get_property(vm, self, "\001_sd_enc");
    int enc = (encv.t == V_NUM) ? (int)encv.u.n : MODB_ENC_UTF8;
    Value pendv = get_property(vm, self, "\001_sd_pend");
    Obj *pend = (pendv.t == V_OBJ && pendv.u.o && pendv.u.o->type == OBJ_ARRAY) ? pendv.u.o : NULL;
    if (!pend) { pend = obj_new(OBJ_ARRAY); obj_set(o, "\001_sd_pend", v_obj(pend)); }
    if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
        unsigned char *p = NULL; int n = 0;
        if (!modb_get_ta_bytes(vm, argv[0], &p, &n)) {
            if (vm_stopped(vm)) return v_undef();
            vm_throw_type(vm, "The \"buf\" argument must be an instance of Buffer, TypedArray, or DataView");
            return v_undef();
        }
        for (int i = 0; i < n; i++) array_push_raw(pend, v_num((double)p[i]));
        free(p);
    }
    size_t len = (size_t)pend->len;
    if (len == 0) return v_str("");
    unsigned char *buf = (unsigned char *)malloc(len + 1);
    if (!buf) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
    for (size_t i = 0; i < len; i++) buf[i] = (unsigned char)((unsigned)value_to_number(pend->items[i]) & 0xffu);
    buf[len] = 0;
    size_t cut = len;
    if (!is_end) {
        if (enc == MODB_ENC_UTF8) {
            size_t i = 0;
            while (i < len) {
                unsigned char c = buf[i];
                size_t need = 1;
                if (c < 0x80) need = 1;
                else if ((c & 0xE0) == 0xC0) need = 2;
                else if ((c & 0xF0) == 0xE0) need = 3;
                else if ((c & 0xF8) == 0xF0) need = 4;
                if (i + need > len) { cut = i; break; }
                i += need;
            }
            if (i >= len) cut = len;
        } else if (enc == MODB_ENC_UTF16LE) {
            cut = len & ~(size_t)1;
        } else if (enc == MODB_ENC_B64 || enc == MODB_ENC_B64URL) {
            cut = len - (len % 3);
        } else if (enc == MODB_ENC_HEX) {
            cut = len - (len % 2);
        }
    }
    Buf dec; buf_init(&dec);
    if (cut > 0) modb_dec_bytes(buf, (int)cut, enc, &dec);
    char *str = buf_take(&dec);
    Value out = v_str(str ? str : "");
    free(str);
    if (cut > 0) {
        size_t remain = len - cut;
        for (size_t i = 0; i < remain; i++) pend->items[i] = pend->items[cut + i];
        pend->len = (int)remain;
        if (pend->present) for (size_t i = 0; i < remain; i++) pend->present[i] = 1;
    }
    if (is_end) pend->len = 0;
    free(buf);
    return out;
}
static Value modn_sd_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    if (mode >= 9200 && mode < 9210) {
        Obj *self = NULL;
        if (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) self = thisv.u.o;
        else {
            self = obj_new(OBJ_OBJECT);
            Value pv = vm->active_native ? get_property(vm, v_obj(vm->active_native), "prototype") : v_undef();
            if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
        }
        int enc = MODB_ENC_UTF8;
        const char *encname = "utf8";
        if (argc > 0 && argv[0].t != V_UNDEF && argv[0].t != V_NULL) {
            char *e = modn_arg(vm, argc, argv, 0);
            int id = modb_enc_id(e);
            if (!id) {
                char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", e);
                free(e);
                vm_throw_type(vm, msg);
                return v_undef();
            }
            enc = id; encname = e;
            free(e);
        }
        obj_set(self, "\001_sd_enc", v_num(enc));
        obj_set(self, "\001_sd_encname", v_str(encname));
        obj_set(self, "\001_sd_pend", v_obj(obj_new(OBJ_ARRAY)));
        obj_set(self, "encoding", v_str(encname));
        return v_obj(self);
    }
    if (mode >= 9210 && mode < 9220) {
        if (!strcmp(name, "end")) return sd_write_impl(vm, thisv, argc, argv, 1);
        return sd_write_impl(vm, thisv, argc, argv, 0);
    }
    return v_undef();
}
static Obj *modn_make_string_decoder(VM *vm) {
    Obj *fn = modn_new_fn("StringDecoder", 9200).u.o;
    Obj *proto = obj_new(OBJ_OBJECT);
    proto->proto = vm->object_proto;
    obj_set(fn, "prototype", v_obj(proto));
    obj_set(proto, "constructor", v_obj(fn));
    Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0;
    modn_def(proto, "write", 9210);
    modn_def(proto, "end", 9210);
    return fn;
}

/* ===================== Node querystring ===================== */
static char *qs_escape_cstr(const char *s) {
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(s ? s : "");
    char *out = (char *)malloc(n * 3 + 1);
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~' || c == '!' || c == '\'' || c == '(' || c == ')' || c == '*') {
            out[k++] = (char)c;
        } else {
            out[k++] = '%'; out[k++] = hex[c >> 4]; out[k++] = hex[c & 15];
        }
    }
    out[k] = 0;
    return out;
}
static char *qs_unescape_cstr(const char *s, int plus_space) {
    size_t n = strlen(s ? s : "");
    char *tmp = (char *)malloc(n + 1);
    for (size_t i = 0; i < n; i++) tmp[i] = (plus_space && s[i] == '+') ? ' ' : s[i];
    tmp[n] = 0;
    char *dec = modn_pct_decode(tmp);
    free(tmp);
    return dec ? dec : xstrdup("");
}
static char *qs_utf8_cstr(VM *vm, Value v) {
    Value sv = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *cs = value_to_cstring(vm, sv);
    if (!cs) return xstrdup("");
    Buf b; buf_init(&b);
    modb_enc_str(cs, MODB_ENC_UTF8, &b);
    free(cs);
    char *r = (char *)malloc(b.len + 1);
    if (b.len) memcpy(r, b.data, b.len);
    r[b.len] = 0;
    free(b.data);
    return r;
}
static void qs_append_pair(VM *vm, Obj *res, const char *key, const char *val) {
    Value old = get_property(vm, v_obj(res), key);
    if (old.t == V_UNDEF) {
        obj_set(res, key, v_str(val));
    } else if (old.t == V_OBJ && old.u.o && old.u.o->type == OBJ_ARRAY) {
        array_push_raw(old.u.o, v_str(val));
    } else {
        Obj *arr = obj_new(OBJ_ARRAY);
        array_push_raw(arr, old);
        array_push_raw(arr, v_str(val));
        obj_set(res, key, v_obj(arr));
    }
}
static Value qs_parse_native(VM *vm, int argc, Value *argv) {
    char *str = modn_arg(vm, argc, argv, 0);
    char *sep = (argc > 1 && argv[1].t != V_UNDEF) ? modn_arg(vm, argc, argv, 1) : xstrdup("&");
    char *eq = (argc > 2 && argv[2].t != V_UNDEF) ? modn_arg(vm, argc, argv, 2) : xstrdup("=");
    int maxKeys = 1000;
    int decode_plus = 1;
    if (argc > 3 && argv[3].t == V_OBJ && argv[3].u.o) {
        Value mk = get_property(vm, argv[3], "maxKeys");
        if (!vm_stopped(vm) && mk.t == V_NUM) maxKeys = (int)mk.u.n;
        Value dec = get_property(vm, argv[3], "decodeURIComponent");
        if (!vm_stopped(vm) && dec.t != V_UNDEF) decode_plus = value_to_bool(dec);
    }
    if (!sep[0]) { free(sep); sep = xstrdup("&"); }
    if (!eq[0]) { free(eq); eq = xstrdup("="); }
    Obj *res = obj_new(OBJ_OBJECT);
    res->proto = NULL; res->proto_is_null_explicit = 1;
    const char *p = str;
    size_t seplen = strlen(sep), eqlen = strlen(eq);
    int count = 0;
    while (*p && (maxKeys <= 0 || count < maxKeys)) {
        const char *next = strstr(p, sep);
        size_t partlen = next ? (size_t)(next - p) : strlen(p);
        if (partlen > 0) {
            char *part = (char *)malloc(partlen + 1);
            memcpy(part, p, partlen); part[partlen] = 0;
            char *cut = strstr(part, eq);
            char *keyraw, *valraw;
            if (cut) {
                *cut = 0;
                keyraw = part; valraw = cut + eqlen;
            } else { keyraw = part; valraw = ""; }
            char *key = qs_unescape_cstr(keyraw, decode_plus ? 1 : 0);
            char *val = qs_unescape_cstr(valraw, decode_plus ? 1 : 0);
            qs_append_pair(vm, res, key, val);
            free(key); free(val); free(part);
            count++;
        }
        if (!next) break;
        p = next + seplen;
    }
    free(str); free(sep); free(eq);
    return v_obj(res);
}
static void qs_stringify_one(VM *vm, Buf *out, const char *key, const char *val, const char *sep, const char *eq, int *first) {
    if (!*first && sep[0]) buf_append_n(out, sep, strlen(sep));
    *first = 0;
    char *ek = qs_escape_cstr(key);
    char *ev = qs_escape_cstr(val);
    buf_append_n(out, ek, strlen(ek));
    buf_append_n(out, eq, strlen(eq));
    buf_append_n(out, ev, strlen(ev));
    free(ek); free(ev);
}
static Value qs_stringify_native(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t == V_NULL || argv[0].t == V_UNDEF) return v_str("");
    if (argv[0].t != V_OBJ || !argv[0].u.o) { vm_throw_type(vm, "The \"obj\" argument must be of type object"); return v_undef(); }
    char *sep = (argc > 1 && argv[1].t != V_UNDEF) ? modn_arg(vm, argc, argv, 1) : xstrdup("&");
    char *eq = (argc > 2 && argv[2].t != V_UNDEF) ? modn_arg(vm, argc, argv, 2) : xstrdup("=");
    if (!sep[0]) { free(sep); sep = xstrdup("&"); }
    if (!eq[0]) { free(eq); eq = xstrdup("="); }
    Obj *keys = obj_new(OBJ_ARRAY);
    copy_own_keys_collect(vm, argv[0].u.o, keys);
    Buf out; buf_init(&out);
    int first = 1;
    for (int i = 0; i < keys->len && !vm_stopped(vm); i++) {
        Value kv = keys->items[i];
        if (kv.t != V_STR || !kv.u.s) continue;
        if (is_symbol_key(kv.u.s)) continue;
        Value val = get_property(vm, argv[0], kv.u.s);
        if (vm_stopped(vm)) break;
        if (val.t == V_OBJ && val.u.o && val.u.o->type == OBJ_ARRAY) {
            for (int j = 0; j < val.u.o->len && !vm_stopped(vm); j++) {
                Value item = val.u.o->items[j];
                if (item.t == V_OBJ && item.u.o && (item.u.o->type == OBJ_FUNC || item.u.o->type == OBJ_NATIVE || item.u.o->type == OBJ_SYMBOL)) continue;
                Value sv = (item.t == V_UNDEF || item.t == V_NULL) ? v_str("") : value_to_string(vm, item);
                if (vm_stopped(vm)) break;
                char *vs = value_to_cstring(vm, sv);
                qs_stringify_one(vm, &out, kv.u.s, vs ? vs : "", sep, eq, &first);
                free(vs);
            }
            continue;
        }
        if (val.t == V_OBJ && val.u.o && (val.u.o->type == OBJ_FUNC || val.u.o->type == OBJ_NATIVE || val.u.o->type == OBJ_SYMBOL)) continue;
        Value sv = (val.t == V_NULL || val.t == V_UNDEF) ? v_str("") : value_to_string(vm, val);
        if (vm_stopped(vm)) break;
        char *vs = value_to_cstring(vm, sv);
        qs_stringify_one(vm, &out, kv.u.s, vs ? vs : "", sep, eq, &first);
        free(vs);
    }
    char *str = buf_take(&out);
    Value res = v_str(str ? str : "");
    free(str); free(sep); free(eq);
    return res;
}
static Value modn_querystring_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    (void)thisv; (void)name;
    if (mode >= 9300 && mode < 9301) return qs_parse_native(vm, argc, argv);
    if (mode >= 9301 && mode < 9302) return qs_stringify_native(vm, argc, argv);
    if (mode >= 9302 && mode < 9303) {
        char *s = qs_utf8_cstr(vm, argc > 0 ? argv[0] : v_str(""));
        char *e = qs_escape_cstr(s);
        Value r = v_str(e); free(s); free(e); return r;
    }
    if (mode >= 9303 && mode < 9304) {
        char *s = qs_utf8_cstr(vm, argc > 0 ? argv[0] : v_str(""));
        char *d = qs_unescape_cstr(s, 0);
        Value r = v_str(d); free(s); free(d); return r;
    }
    return v_undef();
}
static Obj *modn_make_querystring(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "parse", 9300);
    modn_def(m, "stringify", 9301);
    modn_def(m, "escape", 9302);
    modn_def(m, "unescape", 9303);
    obj_set(m, "encode", modn_new_fn("escape", 9302));
    obj_set(m, "decode", modn_new_fn("unescape", 9303));
    return m;
}
/* ===================== Node crypto (hash/hmac/random/UUID/timingSafeEqual) ===================== */
static void node_md5_digest(const unsigned char *msg, size_t len, unsigned char out[16]) {
    size_t total = ((len + 8) / 64 + 1) * 64;
    unsigned char *buf = (unsigned char *)calloc(1, total);
    if (!buf) { memset(out, 0, 16); return; }
    if (len) memcpy(buf, msg, len);
    buf[len] = 0x80;
    unsigned long long bits = (unsigned long long)len * 8ULL;
    for (int i = 0; i < 8; i++) buf[total - 8 + i] = (unsigned char)(bits >> (i * 8));
    static const uint32_t K[64] = {
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u
    };
    static const int S[64] = {7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    uint32_t h0=0x67452301u,h1=0xefcdab89u,h2=0x98badcfeu,h3=0x10325476u;
    for (size_t off=0; off<total; off+=64) {
        uint32_t w[16];
        for (int i=0;i<16;i++) w[i]=(uint32_t)buf[off+i*4]|((uint32_t)buf[off+i*4+1]<<8)|((uint32_t)buf[off+i*4+2]<<16)|((uint32_t)buf[off+i*4+3]<<24);
        uint32_t a=h0,b=h1,c=h2,d=h3;
        for (int i=0;i<64;i++) {
            uint32_t f; int g;
            if (i<16) { f=(b&c)|((~b)&d); g=i; }
            else if (i<32) { f=(d&b)|((~d)&c); g=(5*i+1)&15; }
            else if (i<48) { f=b^c^d; g=(3*i+5)&15; }
            else { f=c^(b|(~d)); g=(7*i)&15; }
            uint32_t tmp=d; d=c; c=b; b=b+((a+f+K[i]+w[g])<<S[i]|(a+f+K[i]+w[g])>>(32-S[i])); a=tmp;
        }
        h0+=a; h1+=b; h2+=c; h3+=d;
    }
    free(buf);
    uint32_t hs[4]={h0,h1,h2,h3};
    for (int i=0;i<4;i++) for (int j=0;j<4;j++) out[i*4+j]=(unsigned char)(hs[i]>>(j*8));
}
static int node_hash_alg_id(const char *name) {
    if (!name) return -1;
    char norm[32]; size_t k=0;
    for (const char *p=name; *p && k+1<sizeof(norm); p++) {
        char c=(char)tolower((unsigned char)*p);
        if (c=='-' || c=='_') continue;
        norm[k++]=c;
    }
    norm[k]=0;
    if (!strcmp(norm,"sha1")) return 0;
    if (!strcmp(norm,"sha256")) return 1;
    if (!strcmp(norm,"sha384")) return 2;
    if (!strcmp(norm,"sha512")) return 3;
    if (!strcmp(norm,"sha3256")) return 4;
    if (!strcmp(norm,"sha3384")) return 5;
    if (!strcmp(norm,"sha3512")) return 6;
    if (!strcmp(norm,"md5")) return 7;
    return -1;
}
static int node_hash_block_size(int w) {
    if (w==2||w==3) return 128;
    if (w==4) return 136;
    if (w==5) return 104;
    if (w==6) return 72;
    return 64;
}
static int node_hash_digest_size(int w) {
    if (w==0) return 20;
    if (w==1||w==4||w==7) return 32;
    if (w==2||w==5) return 48;
    return 64;
}
static void node_hash_compute(int w, const unsigned char *in, size_t n, unsigned char *out, size_t *olen) {
    if (w == 7) { node_md5_digest(in, n, out); *olen = 16; return; }
    crypto_hash_bytes(w, in, n, out, olen);
}
static void node_hmac_compute(int w, const unsigned char *key, size_t klen, const unsigned char *msg, size_t mlen, unsigned char *out, size_t *olen) {
    int block = node_hash_block_size(w), dlen = node_hash_digest_size(w);
    unsigned char k[136]; memset(k, 0, sizeof(k));
    if (klen > (size_t)block) {
        unsigned char tmp[64]; size_t tl = 0;
        node_hash_compute(w, key, klen, tmp, &tl);
        memcpy(k, tmp, tl); dlen = (int)tl;
    } else if (klen) memcpy(k, key, klen);
    size_t need = (size_t)block + (mlen > (size_t)dlen ? mlen : (size_t)dlen);
    unsigned char *buf = (unsigned char *)malloc(need ? need : 1);
    if (!buf) { *olen = 0; return; }
    for (int i = 0; i < block; i++) buf[i] = k[i] ^ 0x36;
    if (mlen) memcpy(buf + block, msg, mlen);
    unsigned char inner[64]; size_t il = 0;
    node_hash_compute(w, buf, (size_t)block + mlen, inner, &il);
    for (int i = 0; i < block; i++) buf[i] = k[i] ^ 0x5c;
    memcpy(buf + block, inner, il);
    node_hash_compute(w, buf, (size_t)block + il, out, olen);
    free(buf);
}
static int node_crypto_bytes(VM *vm, Value v, Value encv, unsigned char **out, size_t *outlen) {
    if (v.t == V_OBJ && v.u.o) {
        Value kk = get_property(vm, v, "\001_ko_kind");
        if (kk.t == V_STR && kk.u.s && !strcmp(kk.u.s, "secret")) {
            Value dv = get_property(vm, v, "\001_ko_data");
            if (dv.t == V_OBJ && dv.u.o) return zlib_input_bytes(vm, dv, out, outlen);
        }
    }
    if (v.t == V_STR) {
        int enc = MODB_ENC_UTF8;
        if (encv.t == V_STR && encv.u.s && *encv.u.s) {
            enc = modb_enc_id(encv.u.s);
            if (!enc) {
                char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", encv.u.s);
                vm_throw_type(vm, msg);
                return 0;
            }
        }
        Buf b; buf_init(&b);
        modb_enc_str(v.u.s ? v.u.s : "", enc, &b);
        size_t n = b.len; char *p = buf_take(&b);
        if (!p) p = (char *)calloc(1, 1);
        *out = (unsigned char *)p; *outlen = n;
        return 1;
    }
    return zlib_input_bytes(vm, v, out, outlen);
}
static void node_buf_append_arr(Obj *arr, const unsigned char *p, size_t n) {
    for (size_t i = 0; i < n; i++) array_push_raw(arr, v_num((double)p[i]));
}
static unsigned char *node_arr_bytes(Obj *arr, size_t *outn) {
    size_t n = arr ? (size_t)arr->len : 0;
    unsigned char *p = (unsigned char *)malloc(n + 1);
    if (!p) { *outn = 0; return NULL; }
    for (size_t i = 0; i < n; i++) p[i] = (unsigned char)((unsigned)value_to_number(arr->items[i]) & 0xffu);
    p[n] = 0; *outn = n;
    return p;
}
static Value node_digest_to_value(VM *vm, const unsigned char *dig, size_t dn, Value encv) {
    if (encv.t == V_STR && encv.u.s && *encv.u.s) {
        int enc = modb_enc_id(encv.u.s);
        if (!enc) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", encv.u.s); vm_throw_type(vm, msg); return v_undef(); }
        Buf b; buf_init(&b); modb_dec_bytes(dig, (int)dn, enc, &b);
        char *s = buf_take(&b); Value out = v_str(s ? s : ""); free(s); return out;
    }
    return zlib_buffer_from(vm, dig, dn);
}
static Obj *node_hash_proto(VM *vm, int is_hmac) {
    const char *key = is_hmac ? "\001_crypto_hmac_proto" : "\001_crypto_hash_proto";
    Value pv = env_get(vm->global, key);
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    modn_def(p, "update", is_hmac ? 9611 : 9610);
    modn_def(p, "digest", is_hmac ? 9611 : 9610);
    modn_def(p, "copy", is_hmac ? 9611 : 9610);
    env_define(vm->global, key, v_obj(p));
    return p;
}
static Value node_make_hash_obj(VM *vm, int alg, int is_hmac, const unsigned char *key, size_t kn) {
    Obj *o = obj_new(OBJ_OBJECT);
    o->proto = node_hash_proto(vm, is_hmac);
    if (is_hmac) {
        obj_set(o, "\001_hm_alg", v_num(alg));
        Obj *ka = obj_new(OBJ_ARRAY); node_buf_append_arr(ka, key, kn);
        obj_set(o, "\001_hm_key", v_obj(ka));
        obj_set(o, "\001_hm_chunks", v_obj(obj_new(OBJ_ARRAY)));
    } else {
        obj_set(o, "\001_h_alg", v_num(alg));
        obj_set(o, "\001_h_chunks", v_obj(obj_new(OBJ_ARRAY)));
    }
    return v_obj(o);
}
static Value node_crypto_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name) {
    if (mode >= 9610 && mode < 9612) {
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        int is_hmac = mode >= 9611;
        if (thisv.u.o->proto != node_hash_proto(vm, is_hmac)) {
            if (vm->object_proto && thisv.u.o->proto == vm->object_proto) { /* tolerate */ }
        }
        const char *ckey = is_hmac ? "\001_hm_chunks" : "\001_h_chunks";
        Value cv = get_property(vm, thisv, ckey);
        Obj *chunks = (cv.t == V_OBJ && cv.u.o && cv.u.o->type == OBJ_ARRAY) ? cv.u.o : NULL;
        Value av = get_property(vm, thisv, is_hmac ? "\001_hm_alg" : "\001_h_alg");
        int alg = (av.t == V_NUM) ? (int)av.u.n : -1;
        if (!strcmp(name, "update")) {
            if (!chunks || alg < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            if (argc < 1) { vm_throw_type(vm, "The \"data\" argument must be of type string or an instance of Buffer, TypedArray, or DataView"); return v_undef(); }
            unsigned char *p = NULL; size_t n = 0;
            Value encv = argc > 1 ? argv[1] : v_undef();
            if (!node_crypto_bytes(vm, argv[0], encv, &p, &n)) return v_undef();
            node_buf_append_arr(chunks, p, n); free(p);
            return thisv;
        }
        if (!strcmp(name, "copy")) {
            if (!chunks || alg < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            const unsigned char *key = NULL; size_t kn = 0; unsigned char *kb = NULL;
            if (is_hmac) {
                Value kv = get_property(vm, thisv, "\001_hm_key");
                kb = node_arr_bytes((kv.t == V_OBJ && kv.u.o && kv.u.o->type == OBJ_ARRAY) ? kv.u.o : NULL, &kn);
                key = kb;
            }
            Value nv = node_make_hash_obj(vm, alg, is_hmac, key, kn);
            free(kb);
            Value ncv = get_property(vm, nv, ckey);
            if (ncv.t == V_OBJ && ncv.u.o && ncv.u.o->type == OBJ_ARRAY)
                for (int i = 0; i < chunks->len; i++) array_push_raw(ncv.u.o, chunks->items[i]);
            return nv;
        }
        if (!strcmp(name, "digest")) {
            if (!chunks || alg < 0) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
            size_t inlen = 0; unsigned char *in = node_arr_bytes(chunks, &inlen);
            unsigned char dig[64]; size_t dn = 0;
            if (is_hmac) {
                Value kv = get_property(vm, thisv, "\001_hm_key");
                size_t kn = 0; unsigned char *kb = node_arr_bytes((kv.t == V_OBJ && kv.u.o && kv.u.o->type == OBJ_ARRAY) ? kv.u.o : NULL, &kn);
                node_hmac_compute(alg, kb, kn, in ? in : (const unsigned char *)"", inlen, dig, &dn);
                free(kb);
            } else {
                node_hash_compute(alg, in ? in : (const unsigned char *)"", inlen, dig, &dn);
            }
            free(in);
            chunks->len = 0;
            Value encv = argc > 0 ? argv[0] : v_undef();
            return node_digest_to_value(vm, dig, dn, encv);
        }
        return v_undef();
    }
    if (mode >= 9600 && mode < 9601) {
        if (argc < 1) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" argument must be of type string"); return v_undef(); }
        char *an = modn_arg(vm, argc, argv, 0);
        int alg = node_hash_alg_id(an); free(an);
        if (alg < 0) { vm_throw_named(vm, "Error", "Digest method not supported"); return v_undef(); }
        return node_make_hash_obj(vm, alg, 0, NULL, 0);
    }
    if (mode >= 9601 && mode < 9602) {
        if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" and \"key\" arguments are required"); return v_undef(); }
        char *an = modn_arg(vm, argc, argv, 0); int alg = node_hash_alg_id(an); free(an);
        if (alg < 0) { vm_throw_named(vm, "Error", "Digest method not supported"); return v_undef(); }
        unsigned char *kb = NULL; size_t kn = 0;
        Value encv = argc > 2 ? argv[2] : v_undef();
        if (!node_crypto_bytes(vm, argv[1], encv, &kb, &kn)) return v_undef();
        Value r = node_make_hash_obj(vm, alg, 1, kb, kn); free(kb); return r;
    }
    if (mode >= 9602 && mode < 9603) {
        if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"algorithm\" and \"data\" arguments are required"); return v_undef(); }
        char *an = modn_arg(vm, argc, argv, 0); int alg = node_hash_alg_id(an); free(an);
        if (alg < 0) { vm_throw_named(vm, "Error", "Digest method not supported"); return v_undef(); }
        unsigned char *in = NULL; size_t n = 0;
        if (!node_crypto_bytes(vm, argv[1], argc > 3 ? argv[3] : v_undef(), &in, &n)) return v_undef();
        unsigned char dig[64]; size_t dn = 0;
        node_hash_compute(alg, in ? in : (const unsigned char *)"", n, dig, &dn);
        free(in);
        return node_digest_to_value(vm, dig, dn, argc > 2 ? argv[2] : v_str("hex"));
    }
    if (mode >= 9603 && mode < 9604) {
        double sz = argc > 0 ? value_to_number(argv[0]) : 0;
        if (!isfinite(sz) || sz < 0 || sz > 100000000) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"size\" is out of range."); return v_undef(); }
        int n = (int)sz;
        unsigned char *p = (unsigned char *)malloc((size_t)n + 1);
        if (!p) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
        crypto_random_bytes(p, (size_t)n);
        Value out = zlib_buffer_from(vm, p, (size_t)n);
        free(p);
        Value cb = v_undef();
        if (argc > 1 && value_is_callable_value(argv[1])) cb = argv[1];
        if (cb.t != V_UNDEF) { zlib_schedule_cb(vm, cb, v_null(), out); return v_undef(); }
        return out;
    }
    if (mode >= 9604 && mode < 9605) {
        unsigned char r[16]; crypto_random_bytes(r, 16);
        r[6] = (unsigned char)((r[6] & 0x0F) | 0x40);
        r[8] = (unsigned char)((r[8] & 0x3F) | 0x80);
        char ub[40];
        snprintf(ub, sizeof(ub), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                 r[0],r[1],r[2],r[3],r[4],r[5],r[6],r[7],r[8],r[9],r[10],r[11],r[12],r[13],r[14],r[15]);
        return v_str(ub);
    }
    if (mode >= 9605 && mode < 9606) {
        Value cb = v_undef();
        for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
        double mn = 0, mx = 0;
        if (argc >= 2 && !value_is_callable_value(argv[1])) { mn = value_to_number(argv[0]); mx = value_to_number(argv[1]); }
        else { mn = 0; mx = argc > 0 ? value_to_number(argv[0]) : 0; }
        if (!isfinite(mn) || !isfinite(mx) || floor(mn) != mn || floor(mx) != mx || mx <= mn || mx - mn > 281474976710656.0) {
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"max\" is out of range.");
            return v_undef();
        }
        unsigned char rnd[8]; crypto_random_bytes(rnd, 8);
        unsigned long long r = 0; for (int i = 0; i < 8; i++) r = (r << 8) | rnd[i];
        unsigned long long span = (unsigned long long)(mx - mn);
        double val = mn + (double)(r % span);
        if (cb.t != V_UNDEF) { zlib_schedule_cb(vm, cb, v_null(), v_num(val)); return v_undef(); }
        return v_num(val);
    }
    if (mode >= 9606 && mode < 9607) {
        if (argc < 2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"buf1\" and \"buf2\" arguments are required"); return v_undef(); }
        unsigned char *a = NULL, *b = NULL; size_t an = 0, bn = 0;
        if (!zlib_input_bytes(vm, argv[0], &a, &an)) return v_undef();
        if (!zlib_input_bytes(vm, argv[1], &b, &bn)) { free(a); return v_undef(); }
        if (an != bn) { free(a); free(b); modn_throw_code(vm, "RangeError", "ERR_CRYPTO_TIMING_SAFE_EQUAL_LENGTH", "Input buffers must have the same byte length"); return v_undef(); }
        unsigned char diff = 0; for (size_t i = 0; i < an; i++) diff |= (unsigned char)(a[i] ^ b[i]);
        free(a); free(b);
        return v_bool(diff == 0);
    }
    if (mode >= 9608 && mode < 9609) {
        if (!strcmp(name, "getFips") || !strcmp(name, "get fips")) return v_num(0);
        return v_undef();
    }
    if (mode >= 9609 && mode < 9610) {
        if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->ta_kind <= 0) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"buf\" argument must be an instance of Buffer, TypedArray, or DataView");
            return v_undef();
        }
        Obj *bo = argv[0].u.o;
        int total = bo->ta_length * bo->ta_esize;
        int off = 0, size = -1;
        int ai = 1;
        if (argc > ai && argv[ai].t == V_NUM) { off = (int)value_to_number(argv[ai]); ai++; }
        if (argc > ai && argv[ai].t == V_NUM) { size = (int)value_to_number(argv[ai]); }
        if (off < 0 || off > total) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"offset\" is out of range."); return v_undef(); }
        if (size < 0) size = total - off;
        if (size > total - off) { modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", "The value of \"size\" is out of range."); return v_undef(); }
        unsigned char *rnd = (unsigned char *)malloc((size_t)size + 1);
        if (!rnd) { vm_throw_named(vm, "RangeError", "Out of memory"); return v_undef(); }
        crypto_random_bytes(rnd, (size_t)size);
        int es = bo->ta_esize > 0 ? bo->ta_esize : 1;
        for (int i = 0; i < size; i++) ta_view_set_num(bo, (off + i) / es, (double)rnd[i]);
        free(rnd);
        Value cb = v_undef();
        for (int i = 1; i < argc; i++) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
        if (cb.t != V_UNDEF) { zlib_schedule_cb(vm, cb, v_null(), argv[0]); return v_undef(); }
        return argv[0];
    }
    if (mode >= 9607 && mode < 9608) {
        static const char *hs[] = {"md5","sha1","sha256","sha384","sha512","sha3-256","sha3-384","sha3-512",NULL};
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; hs[i]; i++) array_push_raw(arr, v_str(hs[i]));
        return v_obj(arr);
    }
    return v_undef();
}
static Obj *modn_make_crypto(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    modn_def(m, "createHash", 9600);
    modn_def(m, "createHmac", 9601);
    modn_def(m, "hash", 9602);
    modn_def(m, "randomBytes", 9603);
    modn_def(m, "randomUUID", 9604);
    modn_def(m, "randomInt", 9605);
    modn_def(m, "randomFillSync", 9609);
    modn_def(m, "randomFill", 9609);
    modn_def(m, "timingSafeEqual", 9606);
    modn_def(m, "getHashes", 9607);
    modn_def(m, "getFips", 9608);
    modn_def(m, "setFips", 9608);
    /* Node legacy crypto exports: fips accessor + randomBytes aliases. */
    {
        Value gf = modn_new_fn("get fips", 9608), sf = modn_new_fn("set fips", 9608);
        obj_define_accessor(m, "fips", gf, sf);
        Prop *fp = obj_find_prop(m, "fips");
        if (fp) { fp->enumerable = 0; fp->configurable = 1; }
        Value rb = get_property(vm, v_obj(m), "randomBytes");
        if (rb.t == V_OBJ && rb.u.o) {
            Prop *lp = obj_find_prop(rb.u.o, "length");
            if (lp && !lp->accessor) { lp->val = v_num(2); lp->enumerable = 0; lp->writable = 0; lp->configurable = 1; }
        }
        obj_set(m, "prng", rb);
        obj_set(m, "rng", rb);
        obj_set(m, "pseudoRandomBytes", rb);
    }
    modn_def(m, "pbkdf2Sync", 13000);
    modn_def(m, "pbkdf2", 13001);
    modn_def(m, "hkdfSync", 13002);
    modn_def(m, "hkdf", 13003);
    modn_def(m, "scryptSync", 13004);
    modn_def(m, "scrypt", 13005);
    modn_def(m, "createCipheriv", 13200);
    modn_def(m, "createDecipheriv", 13201);
    modn_def(m, "getCiphers", 13202);
    modn_def(m, "getCipherInfo", 13203);
    Obj *kop = ncko_proto(vm);
    Value kof = modn_new_fn("KeyObject", 13300);
    if (kof.t == V_OBJ && kof.u.o) {
        obj_set(kof.u.o, "prototype", v_obj(kop));
        obj_set(kof.u.o, "from", modn_new_fn("from", 13304));
    }
    obj_set(kop, "constructor", kof);
    { Prop *cp = obj_find_prop(kop, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(m, "KeyObject", kof);
    modn_def(m, "createSecretKey", 13301);
    modn_def(m, "getCurves", 13305);
    Value wc = env_get(vm->global, "crypto");
    if (wc.t == V_OBJ && wc.u.o) {
        obj_set(m, "webcrypto", wc);
        Value sv = get_property(vm, wc, "subtle");
        if (sv.t == V_OBJ && sv.u.o) obj_set(m, "subtle", sv);
            modn_def(m, "getRandomValues", 13306);
    }
    modn_def(m, "checkPrimeSync", 13730);
    modn_def(m, "checkPrime", 13731);
    modn_def(m, "generatePrimeSync", 13732);
    modn_def(m, "generatePrime", 13733);
    modn_def(m, "createECDH", 13700);
    obj_set(m, "ECDH", ncea_ecdh_make_ctor(vm));
    modn_def(m, "createDiffieHellman", 13710);
    {
        Value getdh = modn_new_fn("getDiffieHellman", 13712);
        obj_set(m, "getDiffieHellman", getdh);
        obj_set(m, "createDiffieHellmanGroup", getdh);
    }
    obj_set(m, "DiffieHellman", ncea_dh_make_ctor(vm));
    obj_set(m, "DiffieHellmanGroup", ncea_dhg_make_ctor(vm));
    modn_def(m, "createPrivateKey", 13800);
    modn_def(m, "createPublicKey", 13801);
    modn_def(m, "createSign", 13802);
    modn_def(m, "createVerify", 13803);
    modn_def(m, "publicEncrypt", 13804);
    modn_def(m, "privateDecrypt", 13805);
    modn_def(m, "privateEncrypt", 13806);
    modn_def(m, "publicDecrypt", 13807);
    modn_def(m, "generateKeyPairSync", 13808);
    modn_def(m, "generateKeyPair", 13809);
    modn_def(m, "sign", 13810);
    modn_def(m, "verify", 13811);
    obj_set(m, "Sign", ncok_make_sign_ctor(vm, 0));
    obj_set(m, "Verify", ncok_make_sign_ctor(vm, 1));
    {
        Obj *cc = obj_new(OBJ_OBJECT);
        obj_set(cc, "RSA_PKCS1_PADDING", v_num(1));
        obj_set(cc, "RSA_NO_PADDING", v_num(3));
        obj_set(cc, "RSA_PKCS1_OAEP_PADDING", v_num(4));
        obj_set(cc, "RSA_X931_PADDING", v_num(5));
        obj_set(cc, "RSA_PKCS1_PSS_PADDING", v_num(6));
        obj_set(cc, "RSA_PSS_SALTLEN_DIGEST", v_num(-1));
        obj_set(cc, "RSA_PSS_SALTLEN_MAX_SIGN", v_num(-2));
        obj_set(cc, "RSA_PSS_SALTLEN_AUTO", v_num(-2));
        obj_set(m, "constants", v_obj(cc));
    }
    obj_set(m, "X509Certificate", nx509_make_ctor(vm));
    obj_set(m, "Certificate", ncleg_make_cert_ctor(vm));
    modn_def(m, "diffieHellman", 13960);
    modn_def(m, "generateKeySync", 13961);
    modn_def(m, "generateKey", 13962);
    modn_def(m, "secureHeapUsed", 13963);
    modn_def(m, "setEngine", 13964);
    obj_set(m, "Cipher", v_undef());
    obj_set(m, "Decipher", v_undef());
    obj_set(m, "Hash", ncleg_make_hash_ctor(vm, 0));
    obj_set(m, "Hmac", ncleg_make_hash_ctor(vm, 1));
    obj_set(m, "Cipheriv", ncleg_make_cipher_ctor(vm, 1));
    obj_set(m, "Decipheriv", ncleg_make_cipher_ctor(vm, 0));
    return m;
}
static Value mod_node_builtin_exports(VM *vm, const char *spec) {
    const char *name = mod_node_builtin_name(spec);
    if (!name && spec && (!strcmp(spec, "sqlite") || !strcmp(spec, "test") || !strcmp(spec, "test/reporters") || !strcmp(spec, "sea"))) name = spec;
    if (!name) return v_undef();
    Obj *map = modn_get_builtin_map(vm);
    Value cached = get_property(vm, v_obj(map), name);
    if (cached.t == V_OBJ && cached.u.o) return cached;
    Obj *exp = NULL;
    if (!strcmp(name, "path")) {
        Obj *pp = modn_make_path(vm, 0), *pw = modn_make_path(vm, 1);
        obj_set(pp, "posix", v_obj(pp)); obj_set(pp, "win32", v_obj(pw));
        obj_set(pw, "posix", v_obj(pp)); obj_set(pw, "win32", v_obj(pw));
        exp = pp;
    } else if (!strcmp(name, "fs")) {
        exp = modn_make_fs(vm);
        Obj *pr = modn_make_fs_promises(vm);
        obj_set(exp, "promises", v_obj(pr));
        nconst_augment_fs(vm, exp);
    } else if (!strcmp(name, "fs/promises")) {
        Value fsv = mod_node_builtin_exports(vm, "fs");
        if (fsv.t == V_OBJ && fsv.u.o) {
            Value pv = get_property(vm, fsv, "promises");
            if (pv.t == V_OBJ && pv.u.o) exp = pv.u.o;
        }
        if (exp) { msc_augment_module(vm, name, exp); obj_set(map, name, v_obj(exp)); return v_obj(exp); }
    } else if (!strcmp(name, "events")) exp = modn_make_events(vm);
    else if (!strcmp(name, "util")) exp = modn_make_util(vm);
    else if (!strcmp(name, "assert")) exp = modn_make_assert(vm);
    else if (!strcmp(name, "buffer")) { exp = modb_make_buffer_module(vm); nconst_augment_buffer(vm, exp); }
    else if (!strcmp(name, "stream")) exp = mods_make_stream_module(vm);
    else if (!strcmp(name, "stream/promises")) {
        Value streamv = mod_node_builtin_exports(vm, "stream");
        if (streamv.t == V_OBJ && streamv.u.o) {
            Value pv = get_property(vm, streamv, "promises");
            if (pv.t == V_OBJ && pv.u.o) exp = pv.u.o;
        }
        if (exp) { obj_set(map, name, v_obj(exp)); return v_obj(exp); }
    }
    else if (!strcmp(name, "stream/consumers")) exp = modn_make_stream_consumers(vm);
    else if (!strcmp(name, "zlib")) { exp = mzx_build_module(vm); }
    else if (!strcmp(name, "string_decoder")) {
        Value sd = v_obj(modn_make_string_decoder(vm));
        exp = obj_new(OBJ_OBJECT); if (vm->object_proto) exp->proto = vm->object_proto;
        obj_set(exp, "StringDecoder", sd);
    }
    else if (!strcmp(name, "querystring")) exp = modn_make_querystring(vm);
    else if (!strcmp(name, "crypto")) { exp = modn_make_crypto(vm); nconst_augment_crypto(vm, exp); }
    else if (!strcmp(name, "timers")) exp = modn_make_timers(vm);
    else if (!strcmp(name, "timers/promises")) exp = modn_make_timers_promises(vm);
    else if (!strcmp(name, "readline") || !strcmp(name, "readline/promises")) {
        Value rdm = mrdl_make_module(vm, !strcmp(name, "readline/promises") ? 1 : 0);
        if (rdm.t == V_OBJ && rdm.u.o) exp = rdm.u.o;
    }
    else if (!strcmp(name, "punycode")) {
        exp = obj_new(OBJ_OBJECT);
        obj_set(exp, "version", v_str("2.1.0"));
        modn_def(exp, "decode", 10000.2);
        modn_def(exp, "encode", 10000);
        modn_def(exp, "toUnicode", 10000.6);
        modn_def(exp, "toASCII", 10000.4);
        Obj *u = obj_new(OBJ_OBJECT);
        modn_def(u, "decode", 10001);
        modn_def(u, "encode", 10000.8);
        obj_set(exp, "ucs2", v_obj(u));
    }
    else if (!strcmp(name, "diagnostics_channel")) exp = mdce_make_module(vm);
    else if (!strcmp(name, "perf_hooks")) exp = mph_make_module(vm);
    else if (!strcmp(name, "child_process")) exp = modc_make_child_process_module(vm);
    else if (!strcmp(name, "net")) exp = modnet_make_module(vm);
    else if (!strcmp(name, "http")) exp = modhttp_make_module(vm);
    else if (!strcmp(name, "tls")) exp = mth_make_module(vm, "tls");
    else if (!strcmp(name, "https")) exp = mth_make_module(vm, "https");
    else if (!strcmp(name, "_tls_common")) exp = mth_make_module(vm, "_tls_common");
    else if (!strcmp(name, "_tls_wrap")) exp = mth_make_module(vm, "_tls_wrap");
    else if (!strcmp(name, "http2")) exp = mht2_make_module(vm);
    else if (!strcmp(name, "cluster")) exp = mcl_make_module(vm);
    else if (!strcmp(name, "sqlite")) exp = msql_make_module(vm);
    else if (!strcmp(name, "test/reporters")) exp = mtr_make_reporters_module(vm);
    else if (!strcmp(name, "sea")) exp = msea_make_module(vm);
    else if (!strcmp(name, "inspector")) exp = ninsp_make_module(vm, 0);
    else if (!strcmp(name, "inspector/promises")) exp = ninsp_make_module(vm, 1);
    else if (!strcmp(name, "_stream_wrap")) {
        Value sw = msw_ctor_value(vm);
        if (sw.t == V_OBJ && sw.u.o) { exp = sw.u.o; obj_set(map, name, sw); return sw; }
    }
    else if (!strncmp(name, "_http_", 6)) {
        Value hv = mhe_make_internal(vm, name);
        if (hv.t == V_OBJ && hv.u.o) { exp = hv.u.o; obj_set(map, name, hv); return hv; }
    }
    else if (!strcmp(name, "dgram")) exp = moddg_make_module(vm);
    else if (!strcmp(name, "dns")) exp = moddn_make_module(vm);
    else if (!strcmp(name, "dns/promises")) exp = moddn_make_promises_module(vm);
    else if (!strcmp(name, "vm")) exp = mve2_finalize_vm_module(vm, modmore_make_vm(vm));
    else if (!strcmp(name, "v8")) exp = mv8x_make_module(vm);
    else if (!strcmp(name, "tty")) exp = modmore_make_tty(vm);
    else if (!strcmp(name, "domain")) exp = mdmn_make_module(vm);
    else if (!strcmp(name, "stream/web")) exp = modmore_make_stream_web(vm);
    else if (!strcmp(name, "async_hooks")) exp = mahx_make_module(vm);
    else if (!strcmp(name, "console")) exp = mctr_make_console_module(vm);
    else if (!strcmp(name, "repl")) exp = mctr_make_repl_module(vm);
    else if (!strcmp(name, "test")) exp = mte2_finalize_test_module(vm, mctr_make_test_module(vm));
    else if (!strcmp(name, "worker_threads")) exp = mwt_make_module(vm);
    else if (!strcmp(name, "trace_events")) exp = mte_make_module(vm);
    else if (!strcmp(name, "wasi")) exp = mw_make_module(vm);
    else if (!strncmp(name, "_stream_", 8)) {
        Value sv = mmi_make_module(vm, name);
        if (sv.t == V_OBJ && sv.u.o) { exp = sv.u.o; msc_augment_module(vm, name, exp); obj_set(map, name, sv); return sv; }
        else if (sv.t != V_UNDEF) { obj_set(map, name, sv); return sv; }
        exp = NULL;
    }
    else if (!strcmp(name, "constants")) exp = nconst_make_constants_module(vm);
    else if (!strcmp(name, "sys")) {
        Value uv = mod_node_builtin_exports(vm, "util");
        if (uv.t == V_OBJ && uv.u.o) {
            exp = uv.u.o;
            obj_set(map, name, v_obj(exp));
            return v_obj(exp);
        }
    }
    else if (!strcmp(name, "util/types")) {
        Value uv = mod_node_builtin_exports(vm, "util");
        if (uv.t == V_OBJ && uv.u.o) {
            Value tv = get_property(vm, uv, "types");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (tv.t == V_OBJ && tv.u.o) {
                exp = tv.u.o;
                msc_augment_module(vm, name, exp);
                obj_set(map, name, v_obj(exp));
                return v_obj(exp);
            }
        }
    }
    else if (!strcmp(name, "path/posix")) {
        Value pth = mod_node_builtin_exports(vm, "path");
        if (pth.t == V_OBJ && pth.u.o) {
            Value pv = get_property(vm, pth, "posix");
            if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
                exp = pv.u.o; obj_set(map, name, v_obj(exp)); return v_obj(exp);
            }
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        exp = modn_make_path(vm, 0);
    }
    else if (!strcmp(name, "path/win32")) {
        Value pth = mod_node_builtin_exports(vm, "path");
        if (pth.t == V_OBJ && pth.u.o) {
            Value pv = get_property(vm, pth, "win32");
            if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
                exp = pv.u.o; obj_set(map, name, v_obj(exp)); return v_obj(exp);
            }
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        exp = modn_make_path(vm, 1);
    }
    else if (!strcmp(name, "assert/strict")) {
        Value av = mod_node_builtin_exports(vm, "assert");
        if (av.t == V_OBJ && av.u.o) {
            Value sv = get_property(vm, av, "strict");
            if (!vm_stopped(vm) && sv.t == V_OBJ && sv.u.o) exp = sv.u.o;
            else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    else if (!strcmp(name, "url")) {
        exp = obj_new(OBJ_OBJECT);
        exp->proto = vm->object_proto;
        modn_def(exp, "fileURLToPath", 0);
        modn_def(exp, "pathToFileURL", 0);
        modn_def(exp, "format", 0);
        modn_def(exp, "resolve", 0);
        Value uv = env_get_checked(vm->global, "URL", 0);
        if (uv.t != V_UNDEF) obj_set(exp, "URL", uv);
        Value sv = env_get_checked(vm->global, "URLSearchParams", 0);
        if (sv.t != V_UNDEF) obj_set(exp, "URLSearchParams", sv);
        murl_augment_url(vm, exp);
    } else if (!strcmp(name, "os")) { exp = modn_make_os(vm); nconst_augment_os(vm, exp); }
    else if (!strcmp(name, "module")) exp = modn_make_module(vm);
    else if (!strcmp(name, "process")) {
        Value pv = env_get_checked(vm->global, "process", 0);
        if (pv.t == V_OBJ && pv.u.o) exp = pv.u.o;
        else exp = obj_new(OBJ_OBJECT);
    }
    if (!exp) exp = obj_new(OBJ_OBJECT);
    msc_augment_module(vm, name, exp);
    obj_set(map, name, v_obj(exp));
    return v_obj(exp);
}
static Value mod_node_require_builtin(VM *vm, const char *spec) {
    return mod_node_builtin_exports(vm, spec);
}
static Value mod_node_builtin_esm(VM *vm, const char *spec) {
    const char *name = mod_node_builtin_name(spec);
    if (!name) return v_undef();
    if (!vm->module_cache) { vm->module_cache = obj_new(OBJ_OBJECT); vm->module_cache->proto = NULL; vm->module_cache->proto_is_null_explicit = 1; }
    char key[128]; snprintf(key, sizeof(key), "node\001%s", name);
    Value cv = get_property(vm, v_obj(vm->module_cache), key);
    if (cv.t == V_OBJ && cv.u.o) return cv;
    Value ev = mod_node_builtin_exports(vm, name);
    Obj *ns = obj_new(OBJ_OBJECT);
    ns->proto = NULL; ns->proto_is_null_explicit = 1; ns->is_module_namespace = 1;
    obj_define_data(ns, "Symbol.\037toStringTag", v_str("Module"), 0, 0, 0);
    obj_define_data(ns, "default", ev, 0, 1, 0);
    if (ev.t == V_OBJ && ev.u.o) {
        for (Prop *pr = ev.u.o->props; pr; pr = pr->next) {
            if (!pr->key || pr->accessor || !*pr->key || !strcmp(pr->key, "default") || !strncmp(pr->key, "Symbol.", 7)) continue;
            if (!obj_find_prop(ns, pr->key)) obj_define_data(ns, pr->key, pr->val, 0, 1, 0);
        }
    }
    ns->non_extensible = 1;
    obj_set(vm->module_cache, key, v_obj(ns));
    return v_obj(ns);
}
static void mod_node_init_process(VM *vm) {
    if (!vm || !vm->global) return;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->object_proto;
    obj_set(p, "title", v_str("c-JSC"));
    obj_set(p, "version", v_str("v22.0.0"));
    obj_set(p, "versions", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(p, "platform", v_str("linux"));
    struct utsname u; memset(&u, 0, sizeof(u)); uname(&u);
    const char *arch = "x64";
#ifdef __aarch64__
    arch = "arm64";
#endif
    obj_set(p, "arch", v_str(arch));
    obj_set(p, "pid", v_num((double)getpid()));
    obj_set(p, "ppid", v_num((double)getppid()));
    char exe[PATH_MAX]; ssize_t el = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (el > 0) { exe[el] = 0; obj_set(p, "execPath", v_str(exe)); } else obj_set(p, "execPath", v_str("c-JSC"));
    obj_set(p, "argv0", v_str("c-JSC"));
    Obj *argv = obj_new(OBJ_ARRAY); array_push_raw(argv, v_str("c-JSC")); obj_set(p, "argv", v_obj(argv));
    Obj *env = obj_new(OBJ_OBJECT);
    extern char **environ;
    if (environ) for (char **e = environ; *e; e++) {
        const char *eq = strchr(*e, '='); if (!eq) continue;
        size_t kl = (size_t)(eq - *e); if (kl > 500) continue;
        char key[512]; memcpy(key, *e, kl); key[kl] = 0;
        obj_set(env, key, v_str(eq + 1));
    }
    obj_set(p, "env", v_obj(env));
    const char *names[] = {"cwd","chdir","exit","nextTick","uptime","hrtime","memoryUsage","emitWarning","on","binding",NULL};
    for (int i = 0; names[i]; i++) modn_def(p, names[i], 0);
    { Prop *op = obj_find_prop(p, "on"); if (op) op->enumerable = 0; }
    Obj *out = obj_new(OBJ_OBJECT);
    obj_set(out, "write", modn_new_fn("stdout.write", 0));
    obj_set(p, "stdout", v_obj(out));
    Obj *err = obj_new(OBJ_OBJECT);
    obj_set(err, "write", modn_new_fn("stderr.write", 0));
    obj_set(p, "stderr", v_obj(err));
    mprx_augment_process(vm, p);
    env_define(vm->global, "process", v_obj(p));
    if (vm->global_object) obj_set(vm->global_object, "process", v_obj(p));
    Obj *bctor = modb_make_ctor(vm);
    if (bctor) {
        env_define(vm->global, "Buffer", v_obj(bctor));
        if (vm->global_object) obj_define_data(vm->global_object, "Buffer", v_obj(bctor), 1, 0, 1);
    }
}
static int modn_rm_rf(const char *path, int force) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        if (force && errno == ENOENT) return 0;
        return -1;
    }
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    DIR *d = opendir(path);
    if (!d) return -1;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char child[PATH_MAX];
        if (snprintf(child, sizeof(child), "%s/%s", path, de->d_name) >= (int)sizeof(child)) continue;
        modn_rm_rf(child, force);
    }
    closedir(d);
    return rmdir(path);
}
static Obj *modn_ct_proto(VM *vm) {
    Value pv = env_get(vm->global, "\001ct_proto");
    if (pv.t == V_OBJ && pv.u.o) return pv.u.o;
    Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
    Value ctor = modx_fn(vm, "deprecated", 6010, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "deprecated", 0);
    if (ctor.t == V_OBJ && ctor.u.o) { obj_set(ctor.u.o, "prototype", v_obj(p)); obj_set(p, "constructor", ctor); }
    const char *ms[] = {"reset","getCalls","calls","report","verify"};
    double md[] = {6016, 6012, 6011, 6014, 6015};
    for (int i = 0; i < 5; i++) obj_set(p, ms[i], modn_new_fn(ms[i], md[i]));
    env_define(vm->global, "\001ct_proto", v_obj(p));
    return p;
}
static Value modn_ct_entries(VM *vm, Value thisv, int create) {
    if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
    Value ev = get_property(vm, thisv, "\001ct_entries");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    if (ev.t == V_OBJ && ev.u.o && ev.u.o->type == OBJ_ARRAY) return ev;
    if (!create) return v_undef();
    Obj *a = obj_new(OBJ_ARRAY);
    obj_set(thisv.u.o, "\001ct_entries", v_obj(a));
    return v_obj(a);
}
static Value modn_ct_native(VM *vm, Value thisv, int argc, Value *argv, double mode, Obj *fn) {
    if (mode == 6018 || mode == 6019) {
        int fulfilled = (mode == 6018);
        if (fn && fn->name && !strcmp(fn->name, "assertRejectsRejected")) fulfilled = 0;
        return modn_assert_rejects_settled(vm, fn, fulfilled, argc > 0 ? argv[0] : v_undef());
    }
    if (mode == 6010) {
        Obj *o = obj_new(OBJ_OBJECT); o->proto = modn_ct_proto(vm);
        obj_set(o, "\001ct_entries", v_obj(obj_new(OBJ_ARRAY)));
        return v_obj(o);
    }
    if (mode == 6013) { /* returned wrapper from calls(fn, expected) */
        Value data = modx_fn_data(vm, fn);
        if (data.t == V_OBJ && data.u.o) {
            Value cv = get_property(vm, data, "\001count");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); cv = v_num(0); }
            obj_set(data.u.o, "\001count", v_num((cv.t == V_NUM ? cv.u.n : 0) + 1));
            Value org = get_property(vm, data, "\001fn");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (value_is_callable_value(org)) return call_value(vm, org, v_undef(), argc, argv);
        }
        return v_undef();
    }
    Obj *entries = NULL;
    Value ev = modn_ct_entries(vm, thisv, mode == 6011 ? 1 : 0);
    if (ev.t == V_OBJ && ev.u.o) entries = ev.u.o;
    if (mode == 6011) { /* calls(fn, expectedCalls) */
        if (argc < 1 || !value_is_callable_value(argv[0])) {
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"fn\" argument must be of type function");
            return v_undef();
        }
        Obj *e = obj_new(OBJ_OBJECT);
        obj_set(e, "\001fn", argv[0]);
        double expected = -1;
        if (argc > 1 && argv[1].t == V_NUM) expected = argv[1].u.n;
        obj_set(e, "\001expected", v_num(expected));
        obj_set(e, "\001count", v_num(0));
        if (entries) array_push_raw(entries, v_obj(e));
        return modx_fn(vm, "calls", 6013, v_obj(e));
    }
    if (mode == 6016) { if (entries) entries->len = 0; return v_undef(); }
    if (mode == 6012) { /* getCalls(fn) */
        if (entries && argc > 0) for (int i = 0; i < entries->len; i++) {
            Value ef = entries->items[i].t == V_OBJ ? get_property(vm, entries->items[i], "\001fn") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); ef = v_undef(); }
            if (ef.t == V_OBJ && argv[0].t == V_OBJ && ef.u.o == argv[0].u.o) return entries->items[i];
        }
        return v_undef();
    }
    Obj *errs = obj_new(OBJ_ARRAY);
    if (entries) for (int i = 0; i < entries->len; i++) {
        Value evv = entries->items[i];
        Value expv = get_property(vm, evv, "\001expected");
        Value cv = get_property(vm, evv, "\001count");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
        double exp = expv.t == V_NUM ? expv.u.n : -1, got = cv.t == V_NUM ? cv.u.n : 0;
        if (exp >= 0 && (int)exp != (int)got) {
            char msg[256];
            snprintf(msg, sizeof(msg), "Expected the calls function to be executed %d time(s) but was executed %d time(s).", (int)exp, (int)got);
            Value er = modx_make_error(vm, "AssertionError", msg, "ERR_ASSERTION");
            array_push_raw(errs, er);
        }
    }
    if (mode == 6014) return v_obj(errs);
    if (mode == 6015) {
        if (errs->len > 0) { vm->throwing = 1; vm->thrown = errs->items[0]; return v_undef(); }
        return v_undef();
    }
    return v_undef();
}
static Value mod_node_builtin_native(VM *vm, Value thisv, int argc, Value *argv) {
    Obj *fn = vm->active_native;
    const char *name = (fn && fn->name) ? fn->name : "";
    double mode = (fn && fn->helper_items.t == V_NUM) ? fn->helper_items.u.n : 0;
    if (fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o) {
        Value hmv = get_property(vm, fn->helper_items, "\001mode");
        if (!vm_stopped(vm) && hmv.t == V_NUM) mode = hmv.u.n;
        if (vm_stopped(vm) && vm->throwing) { vm->thrown = v_undef(); vm->throwing = 0; }
    }
    if (fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o && obj_find_prop(fn->helper_items.u.o, "href") && (!strcmp(name, "toString") || !strcmp(name, "toJSON"))) {
        Obj *self = fn->helper_items.u.o;
        Value hv = get_property(vm, v_obj(self), "href");
        if (!strcmp(name, "toJSON")) obj_set(self, "toJSON", hv);
        return hv;
    }
    /* statSync result predicates */
    if (mode >= 1000 && mode < 2000) {
        int k = (int)(mode - 1000);
        int want = 0;
        if (!strcmp(name, "isFile")) want = 1;
        else if (!strcmp(name, "isDirectory")) want = 2;
        else if (!strcmp(name, "isSymbolicLink")) want = 3;
        else if (!strcmp(name, "isFIFO")) want = 4;
        else if (!strcmp(name, "isSocket")) want = 5;
        else if (!strcmp(name, "isCharacterDevice")) want = 6;
        else if (!strcmp(name, "isBlockDevice")) want = 7;
        else if (!strcmp(name, "isOther")) want = 0;
        return v_bool(k == want);
    }
    /* extra Node modules (timers/readline/punycode/diagnostics_channel/perf_hooks) */
    if (mode >= 13900 && mode < 13950) return nx509_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14100 && mode < 14200) return murl_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14200 && mode < 14300) return mwt_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14300 && mode < 14400) return mte_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14400 && mode < 14500) return mw_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14500 && mode < 14600) return mhe_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14600 && mode < 14700) return ninsp_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14700 && mode < 14800) return msw_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14800 && mode < 14900) return mth_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14900 && mode < 15000) return mht2_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15000 && mode < 15100) return mcl_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15100 && mode < 15200) return msql_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15200 && mode < 15300) return mtrs_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 14000 && mode < 14100) return mutil_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13950 && mode < 14000) return ncleg_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13800 && mode < 13900) return ncok_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13700 && mode < 13800) return ncea_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13500 && mode < 13700) return modfs_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13300 && mode < 13400) return modko_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13200 && mode < 13300) return modcc_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 13000 && mode < 13200) return modcm_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12800 && mode < 13000) return mctr_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12600 && mode < 12800) return modmore_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12500 && mode < 12600) return moddn_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12400 && mode < 12500) return moddg_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12200 && mode < 12400) return modhttp_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15400 && mode < 15500) return mprx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15500 && mode < 15600) return msx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15600 && mode < 15700) return mzx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15700 && mode < 15800) return mme_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15800 && mode < 15900) return msc_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15900 && mode < 16000) return mv8x_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16000 && mode < 16100) return mte2_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16100 && mode < 16200) return mve2_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16200 && mode < 16300) return mph_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16300 && mode < 16400) return mdce_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16400 && mode < 16500) return mahx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16500 && mode < 16600) return mdmn_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16600 && mode < 16700) return mrdl_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16700 && mode < 16800) return msr_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16800 && mode < 16900) return msp_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 16900 && mode < 17000) return mma_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 15300 && mode < 15400) return mnetx_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 12000 && mode < 12200) return modnet_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 11000 && mode < 11200) return modc_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 9800 && mode < 10300) return modn_extra_native(vm, thisv, argc, argv, mode, name, fn);
    /* zlib */
    if (mode >= 9000 && mode < 9200) return zlib_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 9200 && mode < 9300) return modn_sd_native(vm, thisv, argc, argv, mode, name);
    if (mode >= 9300 && mode < 9400) return modn_querystring_native(vm, thisv, argc, argv, mode, name);
    if (mode >= 9500 && mode < 9600) return modn_consumers_native(vm, thisv, argc, argv, mode, name, fn);
    if (mode >= 9600 && mode < 9700) return node_crypto_native(vm, thisv, argc, argv, mode, name);
    /* stream */
    if (mode >= 4100 && mode < 4400) return mods_native(vm, thisv, argc, argv, mode, name);
    /* buffer */
    if (mode >= 8000 && mode < 8001) return modb_static_native(vm, thisv, argc, argv);
    if (mode >= 8001 && mode < 8002) return modb_proto_native(vm, thisv, argc, argv);
    /* path */
    if (mode >= 3000 && mode < 3001) {
        int win = mode >= 3000.5 ? 1 : 0;
        char out[PATH_MAX * 2];
        if (!strcmp(name, "normalize")) {
            char *p = modn_arg(vm, argc, argv, 0);
            modn_path_norm(p, win, out, sizeof(out)); free(p);
            return v_str(out);
        }
        if (!strcmp(name, "join")) { char *r = modn_path_join_argv(vm, argc, argv, win); Value v = v_str(r); free(r); return v; }
        if (!strcmp(name, "resolve")) { char *r = modn_path_resolve_argv(vm, argc, argv, win); Value v = v_str(r); free(r); return v; }
        if (!strcmp(name, "dirname")) { char *p = modn_arg(vm, argc, argv, 0); char *r = modn_path_dirname_s(p, win); free(p); Value v = v_str(r); free(r); return v; }
        if (!strcmp(name, "basename")) { char *p = modn_arg(vm, argc, argv, 0); char *e = argc > 1 ? modn_arg(vm, argc, argv, 1) : xstrdup(""); char *r = modn_path_basename_s(p, e, win); free(p); free(e); Value v = v_str(r); free(r); return v; }
        if (!strcmp(name, "extname")) { char *p = modn_arg(vm, argc, argv, 0); char *r = modn_path_extname_s(p, win); free(p); Value v = v_str(r); free(r); return v; }
        if (!strcmp(name, "isAbsolute")) { char *p = modn_arg(vm, argc, argv, 0); int b = modn_abs(p, win) != 0; free(p); return v_bool(b); }
        if (!strcmp(name, "relative")) {
            char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1);
            Value va = v_str(a), vb = v_str(b);
            char *ra = modn_path_resolve_argv(vm, 1, &va, win);
            char *rb = modn_path_resolve_argv(vm, 1, &vb, win);
            char *r = modn_path_relative(ra, rb, win);
            free(a); free(b); free(ra); free(rb); Value v = v_str(r); free(r); return v;
        }
        if (!strcmp(name, "parse")) {
            char *p = modn_arg(vm, argc, argv, 0);
            modn_path_norm(p, win, out, sizeof(out));
            char *base = modn_path_basename_s(out, "", win);
            char *ext = modn_path_extname_s(out, win);
            char *dir = modn_path_dirname_s(out, win);
            Obj *o = obj_new(OBJ_OBJECT);
            char root[8]; root[0] = 0;
            if (modn_abs(out, win) == 1) snprintf(root, sizeof(root), "%c", win ? '\\' : '/');
            if (win && strlen(out) >= 2 && out[1] == ':') { root[0] = out[0]; root[1] = ':'; root[2] = win ? '\\' : '/'; root[3] = 0; }
            obj_set(o, "root", v_str(root));
            obj_set(o, "dir", v_str(dir));
            obj_set(o, "base", v_str(base));
            obj_set(o, "ext", v_str(ext));
            char nm[PATH_MAX]; snprintf(nm, sizeof(nm), "%s", base);
            size_t bl = strlen(nm), el = strlen(ext); if (el && bl >= el) nm[bl - el] = 0;
            obj_set(o, "name", v_str(nm));
            free(p); free(base); free(ext); free(dir);
            return v_obj(o);
        }
        if (!strcmp(name, "format")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_str("");
            Obj *o = argv[0].u.o;
            char buf[PATH_MAX * 2]; buf[0] = 0;
            Value dv = get_property(vm, v_obj(o), "dir"), rv = get_property(vm, v_obj(o), "root");
            Value bv = get_property(vm, v_obj(o), "base"), nv = get_property(vm, v_obj(o), "name"), ev = get_property(vm, v_obj(o), "ext");
            char *ds = (dv.t == V_STR && dv.u.s) ? xstrdup(dv.u.s) : xstrdup("");
            char *rs = (rv.t == V_STR && rv.u.s) ? xstrdup(rv.u.s) : xstrdup("");
            char *bs = (bv.t == V_STR && bv.u.s) ? xstrdup(bv.u.s) : xstrdup("");
            char *ns = (nv.t == V_STR && nv.u.s) ? xstrdup(nv.u.s) : xstrdup("");
            char *es = (ev.t == V_STR && ev.u.s) ? xstrdup(ev.u.s) : xstrdup("");
            if (bs && *bs) snprintf(buf, sizeof(buf), "%s", bs);
            else snprintf(buf, sizeof(buf), "%s%s%s", ns ? ns : "", es ? es : "", "");
            char joined[PATH_MAX * 2];
            const char *pre = (ds && *ds) ? ds : ((rs && *rs) ? rs : "");
            if (pre && *pre) snprintf(joined, sizeof(joined), "%s%s%s", pre, (win ? "\\" : "/"), buf);
            else snprintf(joined, sizeof(joined), "%s", buf);
            modn_path_norm(joined, win, out, sizeof(out));
            free(ds); free(rs); free(bs); free(ns); free(es);
            return v_str(out);
        }
        if (!strcmp(name, "toNamespacedPath")) { char *p = modn_arg(vm, argc, argv, 0); Value v = v_str(p); free(p); return v; }
        if (!strcmp(name, "matchesGlob")) return v_bool(0);
        return v_undef();
    }
    if (mode >= 3001 && mode < 3002) {
        int win = 1;
        char out[PATH_MAX * 2];
        if (!strcmp(name, "normalize") || !strcmp(name, "join") || !strcmp(name, "resolve") || !strcmp(name, "dirname") || !strcmp(name, "basename") || !strcmp(name, "extname") || !strcmp(name, "isAbsolute") || !strcmp(name, "relative")) {
            /* adjust helper mode to posix logic by using local implementation with win=1 */
            if (!strcmp(name, "normalize")) { char *p = modn_arg(vm, argc, argv, 0); modn_path_norm(p, win, out, sizeof(out)); free(p); return v_str(out); }
            if (!strcmp(name, "join")) { char *r = modn_path_join_argv(vm, argc, argv, win); Value v = v_str(r); free(r); return v; }
            if (!strcmp(name, "resolve")) { char *r = modn_path_resolve_argv(vm, argc, argv, win); Value v = v_str(r); free(r); return v; }
            if (!strcmp(name, "dirname")) { char *p = modn_arg(vm, argc, argv, 0); char *r = modn_path_dirname_s(p, win); free(p); Value v = v_str(r); free(r); return v; }
            if (!strcmp(name, "basename")) { char *p = modn_arg(vm, argc, argv, 0); char *e = argc > 1 ? modn_arg(vm, argc, argv, 1) : xstrdup(""); char *r = modn_path_basename_s(p, e, win); free(p); free(e); Value v = v_str(r); free(r); return v; }
            if (!strcmp(name, "extname")) { char *p = modn_arg(vm, argc, argv, 0); char *r = modn_path_extname_s(p, win); free(p); Value v = v_str(r); free(r); return v; }
            if (!strcmp(name, "isAbsolute")) { char *p = modn_arg(vm, argc, argv, 0); int b = modn_abs(p, win) != 0; free(p); return v_bool(b); }
            if (!strcmp(name, "relative")) { char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1); char *r = modn_path_relative(a, b, win); free(a); free(b); Value v = v_str(r); free(r); return v; }
        }
        if (!strcmp(name, "parse")) {
            char *p = modn_arg(vm, argc, argv, 0);
            modn_path_norm(p, win, out, sizeof(out));
            char *base = modn_path_basename_s(out, "", win);
            char *ext = modn_path_extname_s(out, win);
            char *dir = modn_path_dirname_s(out, win);
            Obj *o = obj_new(OBJ_OBJECT);
            char root[8]; root[0] = 0;
            if (win && strlen(out) >= 2 && out[1] == ':') { root[0] = out[0]; root[1] = ':'; root[2] = '\\'; root[3] = 0; }
            obj_set(o, "root", v_str(root)); obj_set(o, "dir", v_str(dir));
            obj_set(o, "base", v_str(base)); obj_set(o, "ext", v_str(ext));
            char nm[PATH_MAX]; snprintf(nm, sizeof(nm), "%s", base);
            size_t bl = strlen(nm), el = strlen(ext); if (el && bl >= el) nm[bl - el] = 0;
            obj_set(o, "name", v_str(nm));
            free(p); free(base); free(ext); free(dir);
            return v_obj(o);
        }
        if (!strcmp(name, "format")) {
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_str("");
            Obj *o = argv[0].u.o;
            Value dv = get_property(vm, v_obj(o), "dir"), rv = get_property(vm, v_obj(o), "root");
            Value bv = get_property(vm, v_obj(o), "base"), nv = get_property(vm, v_obj(o), "name"), ev = get_property(vm, v_obj(o), "ext");
            char *ds = (dv.t == V_STR && dv.u.s) ? xstrdup(dv.u.s) : xstrdup("");
            char *rs = (rv.t == V_STR && rv.u.s) ? xstrdup(rv.u.s) : xstrdup("");
            char *bs = (bv.t == V_STR && bv.u.s) ? xstrdup(bv.u.s) : xstrdup("");
            char *ns = (nv.t == V_STR && nv.u.s) ? xstrdup(nv.u.s) : xstrdup("");
            char *es = (ev.t == V_STR && ev.u.s) ? xstrdup(ev.u.s) : xstrdup("");
            char buf[PATH_MAX * 2]; buf[0] = 0;
            if (bs && *bs) snprintf(buf, sizeof(buf), "%s", bs);
            else snprintf(buf, sizeof(buf), "%s%s", ns ? ns : "", es ? es : "");
            char joined[PATH_MAX * 2]; const char *pre = (ds && *ds) ? ds : ((rs && *rs) ? rs : "");
            if (pre && *pre) snprintf(joined, sizeof(joined), "%s\\%s", pre, buf);
            else snprintf(joined, sizeof(joined), "%s", buf);
            modn_path_norm(joined, win, out, sizeof(out));
            free(ds); free(rs); free(bs); free(ns); free(es);
            return v_str(out);
        }
        return v_undef();
    }
    /* events */
    if (mode >= 4000 && mode < 4100) {
        if (mode >= 4000 && mode < 4001) {
            Obj *self = obj_new(OBJ_OBJECT);
            Value pv = get_property(vm, v_obj(vm->active_native), "prototype");
            if (pv.t == V_OBJ && pv.u.o) self->proto = pv.u.o;
            if (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) self = thisv.u.o;
            modn_events_obj(vm, v_obj(self), 1);
            mdmn_ee_init(vm, self);
            return v_obj(self);
        }
        return modn_events_method(vm, thisv, argc, argv, mode, name);
    }
    /* fs.promises wrappers */
    if (mode >= 7000 && mode < 7010) {
        char syncname[64];
        snprintf(syncname, sizeof(syncname), "%sSync", name);
        Value sfv = modn_new_fn(syncname, 0);
        Obj *p = promise_new(vm);
        Value rv = call_value(vm, sfv, thisv, argc, argv);
        if (vm_stopped(vm)) {
            if (vm->throwing) return mod_reject_thrown(vm);
            return v_undef();
        }
        promise_resolve_value(vm, p, rv);
        return v_obj(p);
    }
    /* util */
    if (mode >= 5000 && mode < 5200) {
        if (mode >= 5001 && mode < 5002) {
            Value orig = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001fn") : v_undef();
            Obj *p = promise_new(vm);
            Value cbv = modn_new_fn("promisifyCallback", 5002);
            Obj *h = obj_new(OBJ_OBJECT); obj_set(h, "\001promise", v_obj(p)); obj_set(h, "\001mode", v_num(5002));
            if (cbv.t == V_OBJ && cbv.u.o) cbv.u.o->helper_items = v_obj(h);
            Value *na = xmalloc(sizeof(Value) * (size_t)(argc + 1));
            for (int i = 0; i < argc; i++) na[i] = argv[i];
            na[argc] = cbv;
            call_value(vm, orig, thisv, argc + 1, na);
            free(na);
            if (vm_stopped(vm)) { if (vm->throwing) return mod_reject_thrown(vm); return v_undef(); }
            return v_obj(p);
        }
        if (mode >= 5002 && mode < 5003) {
            Value pv = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001promise") : v_undef();
            if (pv.t == V_OBJ && pv.u.o) {
                Value err = argc > 0 ? argv[0] : v_undef();
                if (err.t != V_NULL && err.t != V_UNDEF) promise_settle(vm, pv.u.o, 2, err);
                else promise_resolve_value(vm, pv.u.o, argc > 1 ? argv[1] : v_undef());
            }
            return v_undef();
        }
        if (mode >= 5003 && mode < 5004) {
            Value orig = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001fn") : v_undef();
            return call_value(vm, orig, thisv, argc, argv);
        }
        if (mode >= 5004 && mode < 5007) {
            if (mode >= 5005 && mode < 5007) {
                Value cb = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001cb") : v_undef();
                Value args[2]; int n = 0;
                if (!strcmp(name, "callbackifyResolve")) { args[n++] = v_null(); if (argc > 0) args[n++] = argv[0]; }
                else { args[n++] = argc > 0 ? argv[0] : v_undef(); }
                return call_value(vm, cb, v_undef(), n, args);
            }
            Value orig = fn && fn->helper_items.t == V_OBJ && fn->helper_items.u.o ? get_property(vm, fn->helper_items, "\001fn") : v_undef();
            Value cb = argc > 0 ? argv[argc - 1] : v_undef();
            Obj *h = obj_new(OBJ_OBJECT); obj_set(h, "\001cb", cb); obj_set(h, "\001mode", v_num(5005));
            Value r = call_value(vm, orig, thisv, argc > 0 ? argc - 1 : 0, argc > 0 ? argv : NULL);
            if (vm_stopped(vm)) {
                if (vm->throwing) {
                    Value err = vm->thrown; vm->thrown = v_undef(); vm->throwing = 0;
                    call_value(vm, cb, v_undef(), 1, &err);
                }
                return v_undef();
            }
            Value thenv = get_property(vm, r, "then");
            if (!vm_stopped(vm) && value_is_callable_value(thenv)) {
                Value okv = modn_new_fn("callbackifyResolve", 5005); if (okv.t == V_OBJ && okv.u.o) okv.u.o->helper_items = v_obj(h);
                Value nov = modn_new_fn("callbackifyReject", 5006); if (nov.t == V_OBJ && nov.u.o) { nov.u.o->helper_items = v_obj(h); }
                Value ta[2] = { okv, nov };
                call_value(vm, thenv, r, 2, ta);
            } else call_value(vm, cb, v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            return v_undef();
        }
        if (mode >= 5100 && mode < 5101) {
            Value a = argc > 0 ? argv[0] : v_undef();
            if (a.t != V_OBJ || !a.u.o) return v_bool(0);
            Obj *o = a.u.o;
            if (!strcmp(name, "isArgumentsObject")) return v_bool(o->is_arguments);
            if (!strcmp(name, "isArrayBuffer")) return v_bool(o->is_arraybuffer && !o->is_sharedarraybuffer);
            if (!strcmp(name, "isSharedArrayBuffer")) return v_bool(o->is_arraybuffer && o->is_sharedarraybuffer);
            if (!strcmp(name, "isDataView")) return v_bool(o->is_dataview);
            if (!strcmp(name, "isTypedArray")) return v_bool(o->ta_kind > 0);
            if (!strcmp(name, "isUint8Array")) return v_bool(o->ta_kind == 1);
            if (!strcmp(name, "isInt8Array")) return v_bool(o->ta_kind == 2);
            if (!strcmp(name, "isUint16Array")) return v_bool(o->ta_kind == 3);
            if (!strcmp(name, "isInt16Array")) return v_bool(o->ta_kind == 4);
            if (!strcmp(name, "isUint32Array")) return v_bool(o->ta_kind == 5);
            if (!strcmp(name, "isInt32Array")) return v_bool(o->ta_kind == 6);
            if (!strcmp(name, "isFloat32Array")) return v_bool(o->ta_kind == 7);
            if (!strcmp(name, "isFloat64Array")) return v_bool(o->ta_kind == 8);
            if (!strcmp(name, "isUint8ClampedArray")) return v_bool(o->ta_kind == 9);
            if (!strcmp(name, "isFloat16Array")) return v_bool(o->ta_kind == 10);
            if (!strcmp(name, "isBigInt64Array")) return v_bool(o->ta_kind == 11);
            if (!strcmp(name, "isBigUint64Array")) return v_bool(o->ta_kind == 12);
            if (!strcmp(name, "isArrayBufferView")) return v_bool(o->ta_kind > 0 || o->is_dataview);
            if (!strcmp(name, "isDate")) return v_bool(o->type == OBJ_DATE);
            if (!strcmp(name, "isMap")) return v_bool(o->type == OBJ_MAP && !o->is_weak);
            if (!strcmp(name, "isSet")) return v_bool(o->type == OBJ_SET && !o->is_weak);
            if (!strcmp(name, "isRegExp")) return v_bool(o->type == OBJ_REGEXP);
            if (!strcmp(name, "isPromise")) return v_bool(o->type == OBJ_PROMISE);
            if (!strcmp(name, "isProxy")) return v_bool(o->type == OBJ_PROXY);
            if (!strcmp(name, "isNativeError")) return v_bool(o->type == OBJ_ERROR);
            if (!strcmp(name, "isFunction")) return v_bool(value_is_callable_value(a));
            if (!strcmp(name, "isBoxedPrimitive")) return v_bool(obj_has_boxed_prim(o));
            if (!strcmp(name, "isStringObject")) return v_bool(obj_has_boxed_prim(o) && obj_get_boxed_prim(o).t == V_STR);
            if (!strcmp(name, "isNumberObject")) return v_bool(obj_has_boxed_prim(o) && obj_get_boxed_prim(o).t == V_NUM);
            if (!strcmp(name, "isBooleanObject")) return v_bool(obj_has_boxed_prim(o) && obj_get_boxed_prim(o).t == V_BOOL);
            if (!strcmp(name, "isSymbolObject")) return v_bool(obj_has_boxed_prim(o) && obj_get_boxed_prim(o).t == V_OBJ && obj_get_boxed_prim(o).u.o && obj_get_boxed_prim(o).u.o->type == OBJ_SYMBOL);
            if (!strcmp(name, "isWeakMap")) return v_bool(o->type == OBJ_MAP && o->is_weak);
            if (!strcmp(name, "isWeakSet")) return v_bool(o->type == OBJ_SET && o->is_weak);
            return v_bool(0);
        }
        /* 5000 main util properties */
        if (!strcmp(name, "format")) return modn_util_format(vm, argc, argv);
        if (!strcmp(name, "inspect")) {
            int depth = 2;
            if (argc > 1 && argv[1].t == V_NUM) depth = (int)argv[1].u.n;
            else if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) { Value dv = get_property(vm, argv[1], "depth"); if (dv.t == V_NUM) depth = (int)dv.u.n; }
            if (depth < 0) depth = 100; if (depth > 8) depth = 8;
            return modn_inspect_value(vm, argc > 0 ? argv[0] : v_undef(), depth);
        }
        if (!strcmp(name, "promisify")) {
            Value fv = modn_new_fn("promisified", 5001);
            Obj *h = obj_new(OBJ_OBJECT); obj_set(h, "\001fn", argc > 0 ? argv[0] : v_undef()); obj_set(h, "\001mode", v_num(5001));
            if (fv.t == V_OBJ && fv.u.o) fv.u.o->helper_items = v_obj(h);
            return fv;
        }
        if (!strcmp(name, "callbackify")) {
            Value fv = modn_new_fn("callbackified", 5004);
            Obj *h = obj_new(OBJ_OBJECT); obj_set(h, "\001fn", argc > 0 ? argv[0] : v_undef()); obj_set(h, "\001mode", v_num(5004));
            if (fv.t == V_OBJ && fv.u.o) fv.u.o->helper_items = v_obj(h);
            return fv;
        }
        if (!strcmp(name, "deprecate")) {
            Value fv = modn_new_fn("deprecated", 5003);
            Obj *h = obj_new(OBJ_OBJECT); obj_set(h, "\001fn", argc > 0 ? argv[0] : v_undef()); obj_set(h, "\001mode", v_num(5003));
            if (fv.t == V_OBJ && fv.u.o) {
                fv.u.o->helper_items = v_obj(h);
                if (argc > 1) obj_set(fv.u.o, "message", argv[1]);
            }
            return fv;
        }
        if (!strcmp(name, "inherits")) {
            Value cv = argc > 0 ? argv[0] : v_undef(), sv = argc > 1 ? argv[1] : v_undef();
            if (cv.t == V_OBJ && cv.u.o && sv.t == V_OBJ && sv.u.o) {
                Value sp = get_property(vm, sv, "prototype");
                if (sp.t == V_OBJ && sp.u.o) {
                    Obj *np = obj_new(OBJ_OBJECT); np->proto = sp.u.o;
                    obj_set(cv.u.o, "super_", sv);
                    obj_set(cv.u.o, "prototype", v_obj(np));
                    obj_set(np, "constructor", cv);
                }
            }
            return v_undef();
        }
        if (!strcmp(name, "stripVTControlCharacters")) {
            char *s = modn_arg(vm, argc, argv, 0); Buf b; buf_init(&b);
            for (size_t i = 0; s[i]; i++) {
                if ((unsigned char)s[i] == 0x1b && s[i + 1] == '[') { size_t j = i + 2; while (s[j] && !(s[j] >= '@' && s[j] <= '~')) j++; if (s[j]) { i = j; continue; } }
                buf_putc(&b, s[i]);
            }
            free(s); return v_str(buf_take(&b));
        }
        if (!strcmp(name, "isDeepStrictEqual")) return v_bool(modn_deep_eq_rec(vm, argc > 0 ? argv[0] : v_undef(), argc > 1 ? argv[1] : v_undef(), 0));
        return v_undef();
    }
    /* assert */
    if (mode >= 6010 && mode < 6020) return modn_ct_native(vm, thisv, argc, argv, mode, fn);
    if (mode >= 6000 && mode < 6010) {
        if (mode >= 6005 && mode < 6006) return modn_assert_ctor(vm, argc, argv);
        Value a = argc > 0 ? argv[0] : v_undef(), b = argc > 1 ? argv[1] : v_undef();
        if (!strcmp(name, "AssertionError")) return modn_assert_ctor(vm, argc, argv);
        if (!strcmp(name, "fail")) {
            char msg[512] = "Failed";
            if (argc == 1) { char *ms = value_to_cstring(vm, value_to_string(vm, a)); if (ms && *ms) snprintf(msg, sizeof(msg), "%s", ms); free(ms); }
            else if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) { char *ms = value_to_cstring(vm, value_to_string(vm, argv[2])); if (ms && *ms) snprintf(msg, sizeof(msg), "%s", ms); free(ms); }
            const char *fop = (argc > 3 && argv[3].t == V_STR && argv[3].u.s) ? argv[3].u.s : "fail";
            Value fa = argc > 0 ? argv[0] : v_undef(), fe = argc > 1 ? argv[1] : v_undef();
            return modn_assert_fail(vm, msg, fa, fe, fop);
        }
        if (!strcmp(name, "ifError")) {
            if (a.t == V_NULL || a.t == V_UNDEF) return v_undef();
            char em[256] = "";
            if (a.t == V_OBJ && a.u.o) {
                Value mv = get_property(vm, a, "message");
                if (mv.t == V_STR && mv.u.s) snprintf(em, sizeof(em), "%s", mv.u.s);
            }
            if (!em[0]) { char *ms = value_to_cstring(vm, value_to_string(vm, a)); if (ms) { snprintf(em, sizeof(em), "%s", ms); free(ms); } }
            char msg[512]; snprintf(msg, sizeof(msg), "ifError got unwanted exception: %s", em);
            return modn_assert_fail(vm, msg, a, v_undef(), "ifError");
        }
        if (!strcmp(name, "assert") || !strcmp(name, "ok") || !strcmp(name, "equal") || !strcmp(name, "notEqual") || !strcmp(name, "strictEqual") || !strcmp(name, "notStrictEqual") || !strcmp(name, "deepEqual") || !strcmp(name, "deepStrictEqual") || !strcmp(name, "notDeepEqual") || !strcmp(name, "notDeepStrictEqual") || !strcmp(name, "strict")) {
            int pass = 1; const char *op = "ok"; char def[256] = "The expression evaluated to a falsy value";
            if (!strcmp(name, "equal")) { pass = modn_loose_eq(a, b); op = "=="; }
            else if (!strcmp(name, "notEqual")) { pass = !modn_loose_eq(a, b); op = "!="; }
            else if (!strcmp(name, "strictEqual")) { pass = modn_strict_eq(a, b); op = "strictEqual"; }
            else if (!strcmp(name, "notStrictEqual")) { pass = !modn_strict_eq(a, b); op = "notStrictEqual"; }
            else if (!strcmp(name, "deepEqual") || !strcmp(name, "deepStrictEqual")) { pass = modn_deep_eq_rec(vm, a, b, 0); op = "deepStrictEqual"; snprintf(def, sizeof(def), "Expected values to be strictly deep-equal:"); }
            else if (!strcmp(name, "notDeepEqual") || !strcmp(name, "notDeepStrictEqual")) { pass = !modn_deep_eq_rec(vm, a, b, 0); op = "notDeepStrictEqual"; snprintf(def, sizeof(def), "Expected values not to be strictly deep-equal:"); }
            else { pass = value_to_bool(a); op = "=="; }
            if (!pass) {
                char msg[512]; modn_assert_message(vm, argc, argv, 2, def, msg, sizeof(msg));
                return modn_assert_fail(vm, msg, a, b, op);
            }
            (void)op; return v_undef();
        }
        if (!strcmp(name, "throws") || !strcmp(name, "doesNotThrow")) {
            Value fnv = a;
            if (!value_is_callable_value(fnv)) { char msg[256]; modn_assert_message(vm, argc, argv, 1, "Expected value must be a function", msg, sizeof(msg)); return modn_assert_fail(vm, msg, fnv, v_undef(), "throws"); }
            int is_dnt = !strcmp(name, "doesNotThrow");
            Value matcher = v_undef(), msgopt = v_undef();
            if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
                if (argv[1].t == V_STR) msgopt = argv[1];
                else { matcher = argv[1]; if (argc > 2) msgopt = argv[2]; }
            } else if (argc > 2) msgopt = argv[2];
            call_value(vm, fnv, v_undef(), 0, NULL);
            if (is_dnt) {
                if (!vm_stopped(vm)) return v_undef();
                if (!vm->throwing) return v_undef();
                vm->thrown = v_undef(); vm->throwing = 0;
                char msg[640]; modn_assert_fail_msg(vm, msgopt, "Got unwanted exception.", msg, sizeof(msg));
                return modn_assert_fail(vm, msg, v_undef(), v_undef(), "doesNotThrow");
            }
            if (!vm_stopped(vm)) { char msg[640]; modn_assert_fail_msg(vm, msgopt, "Missing expected exception.", msg, sizeof(msg)); return modn_assert_fail(vm, msg, v_undef(), v_undef(), "throws"); }
            if (!vm->throwing) return v_undef();
            Value err = vm->thrown;
            vm->thrown = v_undef(); vm->throwing = 0;
            if (matcher.t != V_UNDEF && matcher.t != V_NULL) {
                char why[640]; why[0] = 0;
                int ma = modn_assert_match_error(vm, err, matcher, why, sizeof(why));
                if (ma == -1) return v_undef();
                if (ma != 1) {
                    if (ma == -2) { modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", why); return v_undef(); }
                    char msg[640]; modn_assert_fail_msg(vm, msgopt, why[0] ? why : "The error did not match expected validation", msg, sizeof(msg));
                    return modn_assert_fail(vm, msg, err, matcher, "throws");
                }
            }
            return v_undef();
        }
        if (!strcmp(name, "match") || !strcmp(name, "doesNotMatch")) {
            Value rv = b;
            if (!(rv.t == V_OBJ && rv.u.o && rv.u.o->type == OBJ_REGEXP)) {
                char desc[160], msg[320]; modn_assert_type_desc(rv, desc, sizeof(desc));
                snprintf(msg, sizeof(msg), "The \"regexp\" argument must be an instance of RegExp. Received %s", desc);
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", msg);
                return v_undef();
            }
            Value testv = get_property(vm, rv, "test");
            int matched = 0;
            if (value_is_callable_value(testv)) { Value r = call_value(vm, testv, rv, 1, &a); matched = value_to_bool(r); }
            int want_match = strcmp(name, "doesNotMatch") != 0;
            if ((want_match && matched) || (!want_match && !matched)) return v_undef();
            char *s = value_to_cstring(vm, value_to_string(vm, a));
            char msg[640];
            snprintf(msg, sizeof(msg), "The input %s regular expression /%s/. Input:\n\n'%s'",
                want_match ? "did not match the" : "was expected to not match the",
                (rv.u.o->regex_pattern ? rv.u.o->regex_pattern : ""), s ? s : "");
            free(s);
            return modn_assert_fail(vm, msg, a, b, strcmp(name, "doesNotMatch") ? "match" : "doesNotMatch");
        }
        if (!strcmp(name, "rejects")) return modn_assert_async_impl(vm, argc, argv, 0);
        if (!strcmp(name, "doesNotReject")) return modn_assert_async_impl(vm, argc, argv, 1);
        return v_undef();
    }
    /* fs extra sync functions (fd ops / cp / glob / statfs / opendir / vectors) */
    if (mode == 0) {
        const char *fsg_names[] = {"openSync","readSync","writeSync","closeSync","fstatSync","fsyncSync","fdatasyncSync",
            "ftruncateSync","fchmodSync","fchownSync","futimesSync","utimesSync","lutimesSync","chownSync","lchownSync",
            "lchmodSync","linkSync","statfsSync","opendirSync","cpSync","globSync","readvSync","writevSync",NULL};
        for (int fi = 0; fsg_names[fi]; fi++)
            if (!strcmp(name, fsg_names[fi])) return modfs_sync_general(vm, name, argc, argv);
    }
    /* fs */
    if (!strcmp(name, "readFileSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        char *buf = NULL; size_t n = 0;
        if (modn_read_all(p, &buf, &n) != 0) { modn_throw_errno(vm, "open", p, errno); free(p); return v_undef(); }
        free(p);
        int enc = 0;
        if (argc > 1 && argv[1].t != V_UNDEF && argv[1].t != V_NULL) {
            const char *es = NULL;
            if (argv[1].t == V_STR) es = argv[1].u.s;
            else if (argv[1].t == V_OBJ && argv[1].u.o) {
                Value ev = get_property(vm, argv[1], "encoding");
                if (vm_stopped(vm)) { free(buf); return v_undef(); }
                if (ev.t == V_STR) es = ev.u.s;
            }
            if (es && *es) {
                enc = modb_enc_id(es);
                if (!enc) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", es); free(buf); vm_throw_type(vm, msg); return v_undef(); }
            }
        }
        if (!enc) {
            Value bo = modb_alloc_raw(vm, (int)n);
            if (bo.t == V_OBJ && bo.u.o) for (size_t i = 0; i < n; i++) modb_byte_set(bo.u.o, (int)i, (unsigned char)buf[i]);
            free(buf); return bo;
        }
        Buf out; buf_init(&out); modb_dec_bytes((const unsigned char *)buf, (int)n, enc, &out); free(buf);
        return v_str_take(buf_take(&out));
    }
    if (!strcmp(name, "writeFileSync") || !strcmp(name, "appendFileSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        Value dv = argc > 1 ? argv[1] : v_undef();
        unsigned char *bytes = NULL; int blen = 0; int owned = 0;
        int enc = MODB_ENC_UTF8;
        if (argc > 2 && argv[2].t != V_UNDEF && argv[2].t != V_NULL) {
            const char *es = NULL;
            if (argv[2].t == V_STR) es = argv[2].u.s;
            else if (argv[2].t == V_OBJ && argv[2].u.o) {
                Value ev = get_property(vm, argv[2], "encoding");
                if (vm_stopped(vm)) { free(p); return v_undef(); }
                if (ev.t == V_STR) es = ev.u.s;
            }
            if (es && *es) { enc = modb_enc_id(es); if (!enc) { char msg[128]; snprintf(msg, sizeof(msg), "Unknown encoding: %s", es); free(p); vm_throw_type(vm, msg); return v_undef(); } }
        }
        if (dv.t == V_STR) {
            Buf b; buf_init(&b); modb_enc_str(dv.u.s ? dv.u.s : "", enc, &b); bytes = (unsigned char *)b.data; blen = (int)b.len; owned = 1;
        } else if (dv.t == V_OBJ) {
            if (modb_get_ta_bytes(vm, dv, &bytes, &blen)) owned = 1;
            else { int err = 0; modb_collect_value_bytes(vm, dv, &bytes, &blen, &owned); if (err) { free(p); return v_undef(); } }
            if (!bytes && blen == 0) { bytes = (unsigned char *)xstrdup(""); owned = 1; }
        } else if (dv.t == V_UNDEF || dv.t == V_NULL) {
            bytes = (unsigned char *)xstrdup(""); blen = 0; owned = 1;
        } else {
            char *ds = modn_arg(vm, argc, argv, 1);
            Buf b; buf_init(&b); modb_enc_str(ds, enc, &b); free(ds); bytes = (unsigned char *)b.data; blen = (int)b.len; owned = 1;
        }
        int flags = !strcmp(name, "writeFileSync") ? (O_WRONLY | O_CREAT | O_TRUNC) : (O_WRONLY | O_CREAT | O_APPEND);
        int fd = open(p, flags, 0666);
        if (fd < 0) { modn_throw_errno(vm, "open", p, errno); free(p); if (owned) free(bytes); return v_undef(); }
        size_t dr = (size_t)blen, off = 0; int err = 0;
        while (off < dr) { ssize_t w = write(fd, bytes + off, dr - off); if (w < 0) { err = errno; break; } off += (size_t)w; }
        close(fd);
        if (err) modn_throw_errno(vm, "write", p, err);
        free(p); if (owned) free(bytes); return v_undef();
    }
    if (!strcmp(name, "existsSync")) {
        char *p = modn_arg(vm, argc, argv, 0); int ok = access(p, F_OK) == 0; free(p); return v_bool(ok);
    }
    if (!strcmp(name, "mkdirSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        int rec = 0; mode_t md = 0777;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value rv = get_property(vm, argv[1], "recursive");
            if (!vm_stopped(vm)) rec = value_to_bool(rv);
            Value mv = get_property(vm, argv[1], "mode");
            if (!vm_stopped(vm) && mv.t != V_UNDEF) md = (mode_t)mv.u.n;
        }
        int rc = rec ? modn_mkdir_p(p, md) : mkdir(p, md);
        if (rc != 0) { modn_throw_errno(vm, "mkdir", p, errno); free(p); return v_undef(); }
        free(p); return rec ? v_undef() : v_undef();
    }
    if (!strcmp(name, "rmdirSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        int rec = 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) rec = value_to_bool(get_property(vm, argv[1], "recursive"));
        int rc = rec ? modn_rm_rf(p, 0) : rmdir(p);
        if (rc != 0) { modn_throw_errno(vm, "rmdir", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "rmSync")) {
        char *p = modn_arg(vm, argc, argv, 0); int force = 0; int rec = 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) { force = value_to_bool(get_property(vm, argv[1], "force")); rec = value_to_bool(get_property(vm, argv[1], "recursive")); }
        int rc = rec ? modn_rm_rf(p, force) : unlink(p);
        if (rc != 0) { if (force && errno == ENOENT) { free(p); return v_undef(); } modn_throw_errno(vm, "rm", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "unlinkSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        if (unlink(p) != 0) { modn_throw_errno(vm, "unlink", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "renameSync")) {
        char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1);
        if (rename(a, b) != 0) { modn_throw_errno(vm, "rename", a, errno); free(a); free(b); return v_undef(); }
        free(a); free(b); return v_undef();
    }
    if (!strcmp(name, "copyFileSync")) {
        char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1);
        char *buf = NULL; size_t n = 0;
        if (modn_read_all(a, &buf, &n) != 0) { modn_throw_errno(vm, "open", a, errno); free(a); free(b); return v_undef(); }
        int fd = open(b, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) { modn_throw_errno(vm, "open", b, errno); free(a); free(b); free(buf); return v_undef(); }
        size_t off = 0; int err = 0;
        while (off < n) { ssize_t w = write(fd, buf + off, n - off); if (w < 0) { err = errno; break; } off += (size_t)w; }
        close(fd); if (err) modn_throw_errno(vm, "write", b, err);
        free(a); free(b); free(buf); return v_undef();
    }
    if (!strcmp(name, "realpathSync")) {
        char *p = modn_arg(vm, argc, argv, 0); char out[PATH_MAX];
        if (!realpath(p, out)) { modn_throw_errno(vm, "realpath", p, errno); free(p); return v_undef(); }
        free(p); return v_str(out);
    }
    if (!strcmp(name, "statSync") || !strcmp(name, "lstatSync")) {
        char *p = modn_arg(vm, argc, argv, 0); struct stat st;
        int rc = !strcmp(name, "statSync") ? stat(p, &st) : lstat(p, &st);
        if (rc != 0) { modn_throw_errno(vm, !strcmp(name, "statSync") ? "stat" : "lstat", p, errno); free(p); return v_undef(); }
        free(p); return modn_stat_obj(vm, &st);
    }
    if (!strcmp(name, "readdirSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        DIR *d = opendir(p); if (!d) { modn_throw_errno(vm, "scandir", p, errno); free(p); return v_undef(); }
        Obj *arr = obj_new(OBJ_ARRAY); struct dirent *de;
        while ((de = readdir(d))) { if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue; array_push_raw(arr, v_str(de->d_name)); }
        closedir(d); free(p); return v_obj(arr);
    }
    if (!strcmp(name, "mkdtempSync")) {
        char *p = modn_arg(vm, argc, argv, 0);
        size_t pl = strlen(p);
        if (pl + 7 < PATH_MAX) strcat(p, "XXXXXX");
        char *r = mkdtemp(p);
        if (!r) { modn_throw_errno(vm, "mkdtemp", p, errno); free(p); return v_undef(); }
        Value v = v_str(r); free(p); return v;
    }
    if (!strcmp(name, "chmodSync")) {
        char *p = modn_arg(vm, argc, argv, 0); mode_t md = argc > 1 ? (mode_t)argv[1].u.n : 0644;
        if (chmod(p, md) != 0) { modn_throw_errno(vm, "chmod", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "accessSync")) {
        char *p = modn_arg(vm, argc, argv, 0); int md = argc > 1 ? (int)argv[1].u.n : F_OK;
        if (access(p, md) != 0) { modn_throw_errno(vm, "access", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "truncateSync")) {
        char *p = modn_arg(vm, argc, argv, 0); off_t len = argc > 1 ? (off_t)argv[1].u.n : 0;
        if (truncate(p, len) != 0) { modn_throw_errno(vm, "truncate", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "readlinkSync")) {
        char *p = modn_arg(vm, argc, argv, 0); char buf[PATH_MAX]; ssize_t n = readlink(p, buf, sizeof(buf) - 1);
        if (n < 0) { modn_throw_errno(vm, "readlink", p, errno); free(p); return v_undef(); }
        buf[n] = 0; free(p); return v_str(buf);
    }
    if (!strcmp(name, "symlinkSync")) {
        char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, 1);
        if (symlink(a, b) != 0) { modn_throw_errno(vm, "symlink", a, errno); free(a); free(b); return v_undef(); }
        free(a); free(b); return v_undef();
    }
    /* url */
    if (!strcmp(name, "fileURLToPath")) {
        char *u = modn_arg(vm, argc, argv, 0);
        if (!strncmp(u, "file://", 7)) {
            const char *p = u + 7; const char *slash = strchr(p, '/');
            char host[256]; size_t hl = slash ? (size_t)(slash - p) : strlen(p);
            if (hl >= sizeof(host)) hl = sizeof(host) - 1;
            memcpy(host, p, hl); host[hl] = 0;
            if (*host && strcmp(host, "localhost")) {
                free(u); modn_throw_code(vm, "TypeError", "ERR_INVALID_FILE_URL_HOST", "File URL host must be \"localhost\" or empty"); return v_undef();
            }
            char *dec = modn_pct_decode(slash ? slash : "/");
            free(u); Value v = v_str(dec); free(dec); return v;
        }
        int isfile = !strncmp(u, "file:", 5);
        free(u);
        if (!isfile) { modn_throw_code(vm, "TypeError", "ERR_INVALID_URL_SCHEME", "The URL must be of scheme file"); return v_undef(); }
        return v_str("/");
    }
    if (!strcmp(name, "pathToFileURL")) {
        char *p = modn_arg(vm, argc, argv, 0);
        char abs[PATH_MAX];
        if (p[0] != '/') { char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "/"); snprintf(abs, sizeof(abs), "%s/%s", cwd, p); }
        else snprintf(abs, sizeof(abs), "%s", p);
        char norm[PATH_MAX]; modn_path_norm(abs, 0, norm, sizeof(norm));
        char *enc = modn_pct_encode(norm);
        char href[PATH_MAX * 3 + 16]; snprintf(href, sizeof(href), "file://%s", enc[0] == '/' ? enc : (char[]){(char)0});
        if (enc[0] != '/') snprintf(href, sizeof(href), "file:///%s", enc);
        Obj *o = modn_make_url_obj(vm, href);
        free(p); free(enc); return v_obj(o);
    }
    if (!strcmp(name, "format")) {
        if (argc < 1) return v_str("");
        if (argv[0].t == V_OBJ && argv[0].u.o) {
            Value hv = get_property(vm, argv[0], "href");
            if (hv.t == V_STR) return hv;
            if (hv.t == V_UNDEF) return value_to_string(vm, argv[0]);
        }
        Value s = value_to_string(vm, argv[0]); return s;
    }
    if (!strcmp(name, "resolve")) {
        char *a = modn_arg(vm, argc, argv, 0), *b = modn_arg(vm, argc, argv, argc > 1 ? 1 : 0);
        if (strstr(b, "://")) { free(a); Value v = v_str(b); free(b); return v; }
        char out[PATH_MAX * 3];
        if (b[0] == '/') {
            const char *scheme = strstr(a, "://");
            if (scheme) { size_t sl = (size_t)(scheme - a) + 3; const char *host_end = strchr(scheme + 3, '/'); size_t hlen = host_end ? (size_t)(host_end - a) : strlen(a); if (hlen < sizeof(out) - strlen(b) - 2) { memcpy(out, a, hlen); snprintf(out + hlen, sizeof(out) - hlen, "%s", b); } else out[0] = 0; }
            else snprintf(out, sizeof(out), "%s", b);
        } else {
            char dir[PATH_MAX * 2]; snprintf(dir, sizeof(dir), "%s", a ? a : "");
            char *ls = strrchr(dir, '/'); if (ls) *(ls + 1) = 0; else dir[0] = 0;
            snprintf(out, sizeof(out), "%s%s", dir, b);
        }
        free(a); free(b); Value v = v_str(out); return v;
    }
    /* os */
    if (!strcmp(name, "tmpdir")) { const char *t = getenv("TMPDIR"); return v_str(t && *t ? t : "/tmp"); }
    if (!strcmp(name, "homedir")) { const char *h = getenv("HOME"); return v_str(h ? h : "/root"); }
    if (!strcmp(name, "hostname")) { char hn[256]; if (gethostname(hn, sizeof(hn)) != 0) snprintf(hn, sizeof(hn), "localhost"); hn[255] = 0; return v_str(hn); }
    if (!strcmp(name, "release") || !strcmp(name, "version") || !strcmp(name, "type") || !strcmp(name, "machine")) {
        struct utsname u; memset(&u, 0, sizeof(u)); uname(&u);
        if (!strcmp(name, "release")) return v_str(u.release);
        if (!strcmp(name, "version")) return v_str(u.version);
        if (!strcmp(name, "machine")) return v_str(u.machine);
        return v_str(u.sysname[0] ? u.sysname : "Linux");
    }
    if (!strcmp(name, "platform")) return v_str("linux");
    if (!strcmp(name, "arch")) {
#ifdef __aarch64__
        return v_str("arm64");
#else
        return v_str("x64");
#endif
    }
    if (!strcmp(name, "cpus")) {
        Obj *arr = obj_new(OBJ_ARRAY);
        long nc = sysconf(_SC_NPROCESSORS_ONLN); if (nc < 1) nc = 1;
        for (long i = 0; i < nc && i < 64; i++) {
            Obj *c = obj_new(OBJ_OBJECT);
            struct utsname u; memset(&u, 0, sizeof(u)); uname(&u);
            obj_set(c, "model", v_str(u.machine));
            obj_set(c, "speed", v_num(0));
            Obj *times = obj_new(OBJ_OBJECT);
            obj_set(times, "user", v_num(0)); obj_set(times, "nice", v_num(0)); obj_set(times, "sys", v_num(0)); obj_set(times, "idle", v_num(0)); obj_set(times, "irq", v_num(0));
            obj_set(c, "times", v_obj(times));
            array_push_raw(arr, v_obj(c));
        }
        return v_obj(arr);
    }
    if (!strcmp(name, "totalmem") || !strcmp(name, "freemem")) {
        long pages = sysconf(!strcmp(name, "totalmem") ? _SC_PHYS_PAGES : _SC_AVPHYS_PAGES);
        long psz = sysconf(_SC_PAGESIZE);
        return v_num((double)(pages > 0 ? pages : 0) * (double)(psz > 0 ? psz : 4096));
    }
    if (!strcmp(name, "uptime")) {
        FILE *f = fopen("/proc/uptime", "r"); double up = 0;
        if (f) { if (fscanf(f, "%lf", &up) != 1) up = 0; fclose(f); }
        return v_num(up);
    }
    if (!strcmp(name, "loadavg")) {
        double a = 0, b = 0, c = 0; FILE *f = fopen("/proc/loadavg", "r");
        if (f) { if (fscanf(f, "%lf %lf %lf", &a, &b, &c) != 3) { a = b = c = 0; } fclose(f); }
        Obj *arr = obj_new(OBJ_ARRAY); array_push_raw(arr, v_num(a)); array_push_raw(arr, v_num(b)); array_push_raw(arr, v_num(c));
        return v_obj(arr);
    }
    if (!strcmp(name, "networkInterfaces")) return v_obj(obj_new(OBJ_OBJECT));
    if (!strcmp(name, "availableParallelism")) {
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        return v_num(n > 0 ? (double)n : 1.0);
    }
    if (!strcmp(name, "getPriority")) {
        int pid = 0;
        if (argc > 0 && argv[0].t != V_UNDEF) {
            if (argv[0].t != V_NUM) {
                char desc[256];
                if (argv[0].t == V_STR) snprintf(desc, sizeof(desc), "The \"pid\" argument must be of type number. Received type string ('%s')", argv[0].u.s ? argv[0].u.s : "");
                else if (argv[0].t == V_NULL) snprintf(desc, sizeof(desc), "The \"pid\" argument must be of type number. Received null");
                else snprintf(desc, sizeof(desc), "The \"pid\" argument must be of type number");
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", desc);
                return v_undef();
            }
            pid = (int)argv[0].u.n;
        }
        errno = 0;
        int pr = getpriority(PRIO_PROCESS, (id_t)pid);
        if (pr == -1 && errno) {
            char msg[256];
            if (errno == ESRCH) snprintf(msg, sizeof(msg), "A system error occurred: uv_os_getpriority returned ESRCH (no such process)");
            else snprintf(msg, sizeof(msg), "A system error occurred: uv_os_getpriority returned %s (%s)", modn_err_code(errno), strerror(errno));
            modn_throw_code(vm, "SystemError", "ERR_SYSTEM_ERROR", msg);
            return v_undef();
        }
        return v_num((double)pr);
    }
    if (!strcmp(name, "setPriority")) {
        if (argc < 1 || argv[0].t != V_NUM) {
            char desc[256];
            if (argc < 1) snprintf(desc, sizeof(desc), "The \"priority\" argument must be of type number. Received undefined");
            else if (argv[0].t == V_STR) snprintf(desc, sizeof(desc), "The \"priority\" argument must be of type number. Received type string ('%s')", argv[0].u.s ? argv[0].u.s : "");
            else if (argv[0].t == V_NULL) snprintf(desc, sizeof(desc), "The \"priority\" argument must be of type number. Received null");
            else snprintf(desc, sizeof(desc), "The \"priority\" argument must be of type number");
            modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", desc);
            return v_undef();
        }
        double prd = argv[0].u.n;
        if (!(prd >= -20 && prd <= 19)) {
            char msg[256]; snprintf(msg, sizeof(msg), "The value of \"priority\" is out of range. It must be >= -20 && <= 19. Received %s", modn_arg(vm, argc, argv, 0));
            modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
            return v_undef();
        }
        int pid = 0;
        if (argc > 1 && argv[1].t != V_UNDEF) {
            if (argv[1].t != V_NUM) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"pid\" argument must be of type number");
                return v_undef();
            }
            pid = (int)argv[1].u.n;
        }
        errno = 0;
        if (setpriority(PRIO_PROCESS, (id_t)pid, (int)prd) != 0) {
            int e = errno;
            char msg[256];
            if (e == EPERM) snprintf(msg, sizeof(msg), "A system error occurred: uv_os_setpriority returned EPERM (operation not permitted)");
            else snprintf(msg, sizeof(msg), "A system error occurred: uv_os_setpriority returned %s (%s)", modn_err_code(e), strerror(e));
            modn_throw_code(vm, "SystemError", "ERR_SYSTEM_ERROR", msg);
            return v_undef();
        }
        return v_undef();
    }
    if (!strcmp(name, "constants")) return v_obj(obj_new(OBJ_OBJECT));
    if (!strcmp(name, "userInfo")) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "uid", v_num((double)getuid())); obj_set(o, "gid", v_num((double)getgid()));
        const char *home = getenv("HOME");
        obj_set(o, "homedir", v_str(home ? home : "/root"));
        obj_set(o, "username", v_str(getenv("USER") ? getenv("USER") : "root"));
        obj_set(o, "shell", v_str(getenv("SHELL") ? getenv("SHELL") : "/bin/sh"));
        return v_obj(o);
    }
    /* module */
    if (!strcmp(name, "isBuiltin")) {
        char *s = modn_arg(vm, argc, argv, 0); int b = mod_is_node_builtin(s); free(s); return v_bool(b);
    }
    if (!strcmp(name, "createRequire")) {
        char *p = modn_arg(vm, argc, argv, 0);
        if (argc > 0 && argv[0].t == V_OBJ && argv[0].u.o) { free(p); Value hv = get_property(vm, argv[0], "href"); p = value_to_cstring(vm, hv); }
        if (!strncmp(p, "file://", 7)) { memmove(p, p + 7, strlen(p + 7) + 1); char *dec = modn_pct_decode(p); free(p); p = dec; }
        char abs[PATH_MAX];
        char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "/");
        if (p[0] != '/') snprintf(abs, sizeof(abs), "%s/%s", cwd, p); else snprintf(abs, sizeof(abs), "%s", p);
        char norm[PATH_MAX * 2]; modn_path_norm(abs, 0, norm, sizeof(norm));
        Obj *mod = obj_new(OBJ_OBJECT);
        obj_set(mod, "filename", v_str(norm)); obj_set(mod, "id", v_str(norm));
        obj_set(mod, "exports", v_obj(obj_new(OBJ_OBJECT)));
        obj_set(mod, "loaded", v_bool(1)); obj_set(mod, "parent", v_null());
        obj_set(mod, "children", v_obj(obj_new(OBJ_ARRAY)));
        char *dir = modn_path_dirname_s(norm, 0); obj_set(mod, "path", v_str(dir)); free(dir);
        Value rv = mod_cjs_make_require(vm, mod);
        free(p);
        return rv;
    }
    if (!strcmp(name, "noop")) return v_undef();
    /* process */
    if (!strcmp(name, "cwd")) { char cwd[PATH_MAX]; if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "/"); return v_str(cwd); }
    if (!strcmp(name, "chdir")) {
        char *p = modn_arg(vm, argc, argv, 0);
        if (chdir(p) != 0) { modn_throw_errno(vm, "chdir", p, errno); free(p); return v_undef(); }
        free(p); return v_undef();
    }
    if (!strcmp(name, "exit")) { fflush(NULL); exit(argc > 0 && argv[0].t == V_NUM ? (int)argv[0].u.n : 0); }
    if (!strcmp(name, "nextTick")) {
        if (argc > 0) {
            Value cb = argv[0];
            if (cb.t == V_OBJ && (cb.u.o->type == OBJ_FUNC || cb.u.o->type == OBJ_NATIVE)) {
                Value args[1]; (void)args;
                call_value(vm, cb, v_undef(), argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
            }
        }
        return v_undef();
    }
    if (!strcmp(name, "uptime")) return v_num((double)time(NULL) * 0.01);
    if (!strcmp(name, "hrtime")) {
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        Obj *arr = obj_new(OBJ_ARRAY); array_push_raw(arr, v_num((double)ts.tv_sec)); array_push_raw(arr, v_num((double)ts.tv_nsec));
        return v_obj(arr);
    }
    if (!strcmp(name, "memoryUsage")) {
        Obj *o = obj_new(OBJ_OBJECT);
        obj_set(o, "rss", v_num(0)); obj_set(o, "heapTotal", v_num(0)); obj_set(o, "heapUsed", v_num(0)); obj_set(o, "external", v_num(0));
        return v_obj(o);
    }
    if (!strcmp(name, "emitWarning")) return v_undef();
    if (!strcmp(name, "on")) return v_undef();
    if (!strcmp(name, "binding")) return v_undef();
    if (!strcmp(name, "stdout.write") || !strcmp(name, "stderr.write")) {
        char *s = modn_arg(vm, argc, argv, 0);
        FILE *f = !strcmp(name, "stderr.write") ? stderr : stdout;
        fwrite(s, 1, strlen(s), f); fflush(f);
        free(s);
        Obj *b = obj_new(OBJ_OBJECT);
        obj_set(b, "ok", v_bool(1));
        return v_obj(b);
    }
    return v_undef();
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
#include "node_child_process.inc.c"
#include "node_process_extra.inc.c"
#include "node_stream_extra.inc.c"
#include "node_net_extra.inc.c"
#include "node_net.inc.c"
#include "node_http.inc.c"
#include "node_http_extra.inc.c"
#include "node_dgram.inc.c"
#include "node_dns.inc.c"
#include "node_more.inc.c"
#include "node_console_repl_test.inc.c"
#include "node_crypto_more.inc.c"
#include "node_crypto_keyobject.inc.c"
#include "node_crypto_cipher.inc.c"
#include "node_fs_extra.inc.c"
#include "node_crypto_asym.inc.c"
#include "node_crypto_keys.inc.c"
#include "node_crypto_keyext.inc.c"
#include "node_crypto_x509.inc.c"
#include "node_crypto_legacy.inc.c"
#include "node_util_extra.inc.c"
#include "node_url_extra.inc.c"
#include "node_worker_extra.inc.c"
#include "node_constants_extra.inc.c"
#include "node_trace_events.inc.c"
#include "node_wasi.inc.c"
#include "node_stream_internal.inc.c"
#include "node_inspector_extra.inc.c"
#include "node_stream_wrap.inc.c"
#include "node_tls_https.inc.c"
#include "node_http2.inc.c"
#include "node_cluster.inc.c"
#include "node_sqlite.inc.c"
#include "node_test_reporters_sea.inc.c"
#include "node_zlib_extra.inc.c"
#include "node_module_extra.inc.c"
#include "node_module_api.inc.c"
#include "node_misc_extra.inc.c"
#include "node_v8_extra.inc.c"
#include "node_test_extra.inc.c"
#include "node_vm_extra.inc.c"
#include "node_perf_hooks_extra.inc.c"
#include "node_diagnostics_channel_extra.inc.c"
#include "node_async_hooks_extra.inc.c"
#include "node_domain_extra.inc.c"
#include "node_readline_extra.inc.c"
#include "node_stream_real.inc.c"
#include "node_stream_api.inc.c"
