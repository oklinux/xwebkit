/* ===================== node:test/reporters + node:sea ===================== */
#include <unistd.h>

typedef struct TrNode {
    int kind; /* 0 suite, 1 test, 2 comment */
    char *name;
    int pass, fail, skip, todo, disabled;
    double dur;
    int has_dur;
    char *errmsg, *errstack, *errcode;
    struct TrNode **kids;
    int nkids, kcap;
} TrNode;

static TrNode *tr_node_new(int kind, const char *name) {
    TrNode *n = (TrNode *)calloc(1, sizeof(TrNode));
    n->kind = kind; n->name = xstrdup(name ? name : "");
    return n;
}
static void tr_node_add(TrNode *p, TrNode *c) {
    if (!p || !c) return;
    if (p->nkids + 1 > p->kcap) { p->kcap = p->kcap ? p->kcap * 2 : 8; p->kids = (TrNode **)xrealloc(p->kids, sizeof(TrNode *) * (size_t)p->kcap); }
    p->kids[p->nkids++] = c;
}
static void tr_node_free(TrNode *n) {
    if (!n) return;
    for (int i = 0; i < n->nkids; i++) tr_node_free(n->kids[i]);
    free(n->kids); free(n->name); free(n->errmsg); free(n->errstack); free(n->errcode); free(n);
}
static char *tr_js_str(VM *vm, Value o, const char *key) {
    if (o.t != V_OBJ || !o.u.o) return NULL;
    Value v = get_property(vm, o, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return NULL; }
    if (v.t == V_STR) return xstrdup(v.u.s ? v.u.s : "");
    if (v.t == V_UNDEF || v.t == V_NULL) return NULL;
    char *s = value_to_cstring(vm, v);
    return s ? s : xstrdup("");
}
static double tr_js_num(VM *vm, Value o, const char *key, int *has) {
    if (has) *has = 0;
    if (o.t != V_OBJ || !o.u.o) return 0;
    Value v = get_property(vm, o, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (v.t == V_NUM) { if (has) *has = 1; return v.u.n; }
    return 0;
}
static int tr_js_bool(VM *vm, Value o, const char *key) {
    if (o.t != V_OBJ || !o.u.o) return 0;
    Value v = get_property(vm, o, key);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    if (v.t == V_BOOL) return v.u.b;
    return 0;
}
static TrNode *tr_parse_events(VM *vm, Value source) {
    TrNode *root = tr_node_new(0, "");
    Obj *arr = NULL;
    if (source.t == V_OBJ && source.u.o && source.u.o->type == OBJ_ARRAY) arr = source.u.o;
    else if (source.t == V_OBJ && source.u.o) {
        Value itf = get_property(vm, source, "Symbol.\037iterator");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); itf = v_undef(); }
        if (value_is_callable_value(itf)) {
            Value it = call_value(vm, itf, source, 0, NULL);
            arr = obj_new(OBJ_ARRAY);
            for (int guard = 0; guard < 100000 && it.t == V_OBJ && it.u.o; guard++) {
                Value nx = get_property(vm, it, "next");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                if (!value_is_callable_value(nx)) break;
                Value r = call_value(vm, nx, it, 0, NULL);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                Value dn = get_property(vm, r, "done");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                if (dn.t == V_BOOL && dn.u.b) break;
                Value val = get_property(vm, r, "value");
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
                array_push_raw(arr, val);
            }
        }
    }
    if (!arr) return root;
    TrNode *at[64]; char *starts[64];
    memset(at, 0, sizeof(at)); memset(starts, 0, sizeof(starts));
    for (int ei = 0; ei < arr->len; ei++) {
        Value ev = arr->items[ei];
        if (ev.t != V_OBJ || !ev.u.o) continue;
        char *type = tr_js_str(vm, ev, "type");
        Value data = get_property(vm, ev, "data");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); data = v_undef(); }
        if (!type) continue;
        int nest = (int)tr_js_num(vm, data, "nesting", NULL);
        if (nest < 0) nest = 0;
        if (nest > 60) nest = 60;
        if (!strcmp(type, "test:start")) {
            char *nm = tr_js_str(vm, data, "name");
            free(starts[nest]); starts[nest] = xstrdup(nm ? nm : "");
            TrNode *par = nest > 0 ? at[nest - 1] : root;
            if (!par) par = root;
            TrNode *nd = tr_node_new(0, nm ? nm : "");
            tr_node_add(par, nd); at[nest] = nd;
            free(nm);
        } else if (!strcmp(type, "test:pass") || !strcmp(type, "test:fail")) {
            int failed = !strcmp(type, "test:fail");
            char *nm = tr_js_str(vm, data, "name");
            Value details = get_property(vm, data, "details");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); details = v_undef(); }
            char *dtype = tr_js_str(vm, details, "type");
            int is_suite = dtype && !strcmp(dtype, "suite");
            TrNode *nd = at[nest];
            if (!nd || (nm && strcmp(nd->name, nm) != 0)) {
                TrNode *par = nest > 0 ? at[nest - 1] : root;
                if (!par) par = root;
                nd = tr_node_new(is_suite ? 0 : 1, nm ? nm : "");
                tr_node_add(par, nd);
            } else if (!is_suite && details.t == V_OBJ) {
                nd->kind = 1;
            }
            if (nm && !nd->name[0]) { free(nd->name); nd->name = xstrdup(nm); }
            int hasd = 0; double du = tr_js_num(vm, details, "duration_ms", &hasd);
            if (!hasd) du = tr_js_num(vm, data, "duration_ms", &hasd);
            nd->dur = du; nd->has_dur = hasd;
            if (tr_js_bool(vm, details, "skipped") || tr_js_bool(vm, data, "skip")) nd->skip = 1;
            if (tr_js_bool(vm, details, "todo") || tr_js_bool(vm, data, "todo")) nd->todo = 1;
            if (failed) nd->fail = 1; else nd->pass = 1;
            Value err = details.t == V_OBJ ? get_property(vm, details, "error") : v_undef();
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); err = v_undef(); }
            if (err.t == V_OBJ && err.u.o) {
                free(nd->errmsg); free(nd->errstack); free(nd->errcode);
                nd->errmsg = tr_js_str(vm, err, "message");
                nd->errstack = tr_js_str(vm, err, "stack");
                nd->errcode = tr_js_str(vm, err, "code");
                if (!nd->errmsg) nd->errmsg = xstrdup("Error");
            }
            if (is_suite && !failed && at[nest] == nd) at[nest] = NULL;
            if (!is_suite && at[nest] == nd) at[nest] = NULL;
            free(dtype); free(nm); free(starts[nest]); starts[nest] = NULL;
        } else if (!strcmp(type, "test:diagnostic")) {
            char *msg = tr_js_str(vm, data, "message");
            TrNode *par = nest > 0 ? at[nest - 1] : root;
            if (!par) par = root;
            TrNode *nd = tr_node_new(2, msg ? msg : "");
            tr_node_add(par, nd);
            free(msg);
        }
        free(type);
    }
    for (int i = 0; i < 64; i++) free(starts[i]);
    return root;
}
static void tr_count(TrNode *n, int *tests, int *fails, int *skips) {
    if (!n) return;
    if (n->kind == 1) { (*tests)++; if (n->fail) (*fails)++; if (n->skip || n->todo) (*skips)++; }
    for (int i = 0; i < n->nkids; i++) tr_count(n->kids[i], tests, fails, skips);
}
static void tr_buf_escape_xml(Buf *b, const char *s) {
    if (!s) return;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '&') buf_append(b, "&amp;"); else if (*p == '<') buf_append(b, "&lt;");
        else if (*p == '>') buf_append(b, "&gt;"); else if (*p == '"') buf_append(b, "&quot;");
        else if (*p == '\'') buf_append(b, "&apos;"); else buf_putc(b, (char)*p);
    }
}
static void tr_junit_node(VM *vm, Buf *b, TrNode *n, int depth) {
    if (!n) return;
    for (int k = 0; k < depth; k++) buf_putc(b, '\t');
    if (n->kind == 2) { buf_append(b, "<!-- "); for (const char *p = n->name; p && *p; p++) { if (*p == '-' ) buf_append(b, "- "); else buf_putc(b, *p); } buf_append(b, " -->\n"); return; }
    if (n->kind == 0) {
        int tests = 0, fails = 0, skips = 0; tr_count(n, &tests, &fails, &skips);
        buf_append(b, "<testsuite name=\""); tr_buf_escape_xml(b, n->name); buf_append(b, "\" time=\"");
        char num[64]; if (n->has_dur) snprintf(num, sizeof(num), "%g", n->dur); else snprintf(num, sizeof(num), "NaN"); buf_append(b, num);
        char attr[160]; snprintf(attr, sizeof(attr), "\" disabled=\"0\" errors=\"0\" tests=\"%d\" failures=\"%d\" skipped=\"%d\" hostname=\"", tests, fails, skips); buf_append(b, attr);
        char host[256]; if (gethostname(host, sizeof(host)) != 0) strcpy(host, "localhost"); host[sizeof(host) - 1] = 0; tr_buf_escape_xml(b, host);
        buf_append(b, "\">\n");
        for (int i = 0; i < n->nkids; i++) tr_junit_node(vm, b, n->kids[i], depth + 1);
        for (int k = 0; k < depth; k++) buf_putc(b, '\t');
        buf_append(b, "</testsuite>\n");
    } else {
        buf_append(b, "<testcase name=\""); tr_buf_escape_xml(b, n->name); buf_append(b, "\" time=\"");
        char num[64]; if (n->has_dur) snprintf(num, sizeof(num), "%g", n->dur); else snprintf(num, sizeof(num), "NaN"); buf_append(b, num);
        buf_append(b, "\" classname=\"test\"");
        if (n->fail) {
            buf_append(b, " failure=\""); tr_buf_escape_xml(b, n->errmsg ? n->errmsg : "failed"); buf_append(b, "\">\n");
            for (int k = 0; k < depth + 1; k++) buf_putc(b, '\t');
            buf_append(b, "<failure type=\""); tr_buf_escape_xml(b, n->errcode ? n->errcode : "Error"); buf_append(b, "\" message=\"");
            tr_buf_escape_xml(b, n->errmsg ? n->errmsg : "failed"); buf_append(b, "\">\n");
            if (n->errstack) { buf_append(b, n->errstack); if (!strchr(n->errstack, '\n') || n->errstack[strlen(n->errstack)-1] != '\n') buf_putc(b, '\n'); }
            for (int k = 0; k < depth + 1; k++) buf_putc(b, '\t');
            buf_append(b, "</failure>\n");
            for (int k = 0; k < depth; k++) buf_putc(b, '\t');
            buf_append(b, "</testcase>\n");
        } else if (n->skip || n->todo) {
            buf_append(b, ">\n");
            for (int k = 0; k < depth + 1; k++) buf_putc(b, '\t');
            buf_append(b, "<skipped/>\n");
            for (int k = 0; k < depth; k++) buf_putc(b, '\t');
            buf_append(b, "</testcase>\n");
        } else buf_append(b, "/>\n");
    }
}
static void tr_quote_yaml(Buf *b, const char *s) {
    buf_putc(b, '\'');
    for (const char *p = s ? s : ""; *p; p++) {
        if (*p == '\'') buf_append(b, "''");
        else if (*p == '\n') buf_append(b, "\\n");
        else buf_putc(b, *p);
    }
    buf_putc(b, '\'');
}
static void tr_yaml_line(Buf *b, int indent, const char *key, const char *val) {
    for (int i = 0; i < indent; i++) buf_putc(b, ' ');
    buf_append(b, key); buf_append(b, ": "); tr_quote_yaml(b, val); buf_putc(b, '\n');
}
static void tr_tap_result(VM *vm, Buf *b, TrNode *ch, int depth, int *nump) {
    (void)vm;
    int indent = depth * 4;
    for (int i = 0; i < indent; i++) buf_putc(b, ' ');
    if (ch->pass && !ch->fail) buf_append(b, "ok "); else buf_append(b, "not ok ");
    char nb[32]; snprintf(nb, sizeof(nb), "%d", (*nump)++); buf_append(b, nb);
    buf_append(b, " - "); buf_append(b, ch->name);
    if (ch->skip) buf_append(b, " # SKIP");
    else if (ch->todo) buf_append(b, " # TODO");
    buf_putc(b, '\n');
    int yi = indent + 2;
    for (int i = 0; i < yi; i++) buf_putc(b, ' ');
    buf_append(b, "---\n");
    tr_yaml_line(b, yi, "type", ch->kind == 0 ? "suite" : "test");
    if (ch->fail) {
        if (ch->errmsg) tr_yaml_line(b, yi, "message", ch->errmsg);
        if (ch->errstack) {
            for (int i = 0; i < yi; i++) buf_putc(b, ' ');
            buf_append(b, "stack: |-\n");
            const char *p = ch->errstack;
            while (*p) {
                const char *e = strchr(p, '\n'); int len = e ? (int)(e - p) : (int)strlen(p);
                for (int i = 0; i < yi + 2; i++) buf_putc(b, ' ');
                buf_append_n(b, p, len); buf_putc(b, '\n');
                p = e ? e + 1 : p + len;
            }
        }
        if (ch->errcode) tr_yaml_line(b, yi, "code", ch->errcode);
    }
    for (int i = 0; i < yi; i++) buf_putc(b, ' ');
    buf_append(b, "...\n");
}
static void tr_tap_out(VM *vm, Buf *b, TrNode *root) {
    int num = 1;
    typedef struct { TrNode *n; int idx; int depth; } Fr;
    Fr fr[256]; int fp = 0;
    fr[fp].n = root; fr[fp].idx = 0; fr[fp].depth = -1; fp++;
    while (fp > 0) {
        Fr *f = &fr[fp - 1];
        if (f->idx >= f->n->nkids) {
            if (f->n != root && f->n->kind == 0) tr_tap_result(vm, b, f->n, f->depth, &num);
            fp--; continue;
        }
        TrNode *ch = f->n->kids[f->idx++];
        int depth = f->depth + 1;
        if (ch->kind == 2) {
            for (int i = 0; i < depth * 4; i++) buf_putc(b, ' ');
            buf_append(b, "# "); buf_append(b, ch->name); buf_putc(b, '\n');
            continue;
        }
        if (ch->kind == 0) {
            int indent = depth * 4;
            for (int i = 0; i < indent; i++) buf_putc(b, ' ');
            buf_append(b, "# Subtest: "); buf_append(b, ch->name); buf_putc(b, '\n');
            if (fp < 256) { fr[fp].n = ch; fr[fp].idx = 0; fr[fp].depth = depth; fp++; }
            else tr_tap_result(vm, b, ch, depth, &num);
        } else {
            tr_tap_result(vm, b, ch, depth, &num);
        }
    }
}
static void tr_spec_out(Buf *b, TrNode *root, int depth) {
    for (int i = 0; i < root->nkids; i++) {
        TrNode *n = root->kids[i];
        if (n->kind == 2) { for (int k = 0; k < depth; k++) buf_append(b, "  "); buf_append(b, "ℹ "); buf_append(b, n->name); buf_putc(b, '\n'); continue; }
        for (int k = 0; k < depth; k++) buf_append(b, "  ");
        if (n->skip || n->todo) buf_append(b, "﹣ ");
        else if (n->fail) buf_append(b, "✖ ");
        else buf_append(b, "✔ ");
        buf_append(b, n->name);
        if (n->has_dur) { char db[48]; snprintf(db, sizeof(db), " (%.3fms)", n->dur); buf_append(b, db); }
        buf_putc(b, '\n');
        if (n->fail && n->errstack) {
            const char *p = n->errstack;
            while (*p) {
                const char *e = strchr(p, '\n'); int len = e ? (int)(e - p) : (int)strlen(p);
                for (int k = 0; k < depth + 2; k++) buf_append(b, "  ");
                buf_append_n(b, p, len); buf_putc(b, '\n'); p = e ? e + 1 : p + len;
            }
        }
        if (n->kind == 0) tr_spec_out(b, n, depth + 1);
    }
}
static Obj *g_tr_iter_proto = NULL;
static Obj *g_tr_module = NULL;
static Obj *g_sea_module = NULL;
static Value tr_make_reporter(VM *vm, Obj *chunks) {
    if (!g_tr_iter_proto) {
        Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
        obj_set(p, "next", modn_new_fn("next", 15260));
        obj_set(p, "return", modn_new_fn("return", 15261));
        obj_set(p, "throw", modn_new_fn("throw", 15261));
        obj_set(p, "Symbol.\037asyncIterator", modx_fn(vm, "[Symbol.asyncIterator]", 15262, v_undef()));
        g_tr_iter_proto = p;
    }
    Obj *it = obj_new(OBJ_OBJECT); it->proto = g_tr_iter_proto;
    it->helper_items = v_obj(obj_new(OBJ_OBJECT));
    obj_set(it->helper_items.u.o, "\001chunks", v_obj(chunks));
    obj_set(it->helper_items.u.o, "\001idx", v_num(0));
    return v_obj(it);
}
static Value tr_finish_buf(VM *vm, Buf *b) {
    char *s = buf_take(b);
    if (!s) s = xstrdup("");
    Obj *arr = obj_new(OBJ_ARRAY);
    array_push_raw(arr, v_str(s));
    free(s);
    return tr_make_reporter(vm, arr);
}
static Value tr_make_async_result(VM *vm, Value val, int done) {
    Obj *r = obj_new(OBJ_OBJECT); r->proto = vm->object_proto;
    obj_set(r, "value", val); obj_set(r, "done", v_bool(done));
    Obj *p = promise_new(vm); promise_resolve_value(vm, p, v_obj(r));
    return v_obj(p);
}
static Value tr_report_native(VM *vm, int argc, Value *argv, int kind) {
    Value source = argc > 0 ? argv[0] : v_undef();
    TrNode *root = tr_parse_events(vm, source);
    Buf b; buf_init(&b);
    if (kind == 0) { /* dot */
        int fails = 0;
        typedef struct { TrNode *n; int idx; int post; } Fr; Fr fr[256]; int fp = 0;
        fr[fp].n = root; fr[fp].idx = 0; fr[fp].post = 0; fp++;
        while (fp > 0) { Fr *f = &fr[fp-1]; if (f->idx < f->n->nkids) { TrNode *ch = f->n->kids[f->idx++]; if (ch->kind != 2 && fp < 256) { fr[fp].n = ch; fr[fp].idx = 0; fr[fp].post = 0; fp++; } continue; }
            TrNode *ch = f->n; fp--;
            if (ch == root || ch->kind == 2) continue;
            if (ch->skip || ch->todo) buf_putc(&b, ',');
            else if (ch->fail) { buf_putc(&b, 'X'); fails++; }
            else buf_putc(&b, '.');
        }
        buf_putc(&b, '\n');
        if (fails) {
            buf_append(&b, "\nFailed tests:\n\n");
            /* collect failed leaves */
            TrNode *st[256]; int sp = 0; st[sp++] = root;
            while (sp > 0) { TrNode *n = st[--sp]; if (!n) continue;
                if (n->kind == 1 && n->fail) {
                    buf_append(&b, "✖ "); buf_append(&b, n->name); buf_putc(&b, '\n');
                    buf_append(&b, "  { message: '"); buf_append(&b, n->errmsg ? n->errmsg : "failed");
                    buf_append(&b, "', stack: '"); buf_append(&b, n->errstack ? n->errstack : "");
                    buf_append(&b, "', code: '"); buf_append(&b, n->errcode ? n->errcode : "ERR_ASSERTION");
                    buf_append(&b, "' }\n\n");
                }
                for (int i = n->nkids - 1; i >= 0; i--) if (sp < 256) st[sp++] = n->kids[i];
            }
        }
    } else if (kind == 1) { /* tap */
        buf_append(&b, "TAP version 13\n");
        tr_tap_out(vm, &b, root);
    } else if (kind == 2) { /* junit */
        buf_append(&b, "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<testsuites>\n");
        for (int i = 0; i < root->nkids; i++) tr_junit_node(vm, &b, root->kids[i], 1);
        buf_append(&b, "</testsuites>\n");
    } else if (kind == 3) { /* spec */
        tr_spec_out(&b, root, 0);
        int tests = 0, fails = 0, skips = 0, passes = 0; tr_count(root, &tests, &fails, &skips); passes = tests - fails - skips;
        char line[160]; snprintf(line, sizeof(line), "ℹ tests %d\nℹ suites 0\nℹ pass %d\nℹ fail %d\nℹ cancelled 0\nℹ skipped %d\nℹ todo 0\n", tests, passes, fails, skips);
        buf_append(&b, line);
    }
    tr_node_free(root);
    return tr_finish_buf(vm, &b);
}
static Value tr_lcov_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)argc; (void)argv; (void)mode; (void)name; (void)fn;
    Buf b; buf_init(&b);
    return tr_finish_buf(vm, &b);
}
static Value mtrs_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)name; (void)fn;
    if (mode >= 15200 && mode < 15210) return tr_report_native(vm, argc, argv, (int)(mode - 15200));
    if (mode >= 15260 && mode < 15261) { /* next */
        if (thisv.t != V_OBJ || !thisv.u.o) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *h = thisv.u.o->helper_items.t == V_OBJ ? thisv.u.o->helper_items.u.o : NULL;
        Value chunks = h ? obj_get(h, "\001chunks") : v_undef();
        int idx = h ? (int)value_to_number(obj_get(h, "\001idx")) : 0;
        Obj *arr = chunks.t == V_OBJ ? chunks.u.o : NULL;
        if (!arr || idx >= arr->len) return tr_make_async_result(vm, v_undef(), 1);
        obj_set(h, "\001idx", v_num(idx + 1));
        return tr_make_async_result(vm, arr->items[idx], 0);
    }
    if (mode >= 15261 && mode < 15262) return tr_make_async_result(vm, v_undef(), 1);
    if (mode >= 15262 && mode < 15263) return thisv;
    if (mode >= 15270 && mode < 15280) { /* sea methods */
        if (mode >= 15270 && mode < 15271) return v_bool(0);
        char msg[] = "Operation cannot be invoked when not in a single-executable application";
        modn_throw_code(vm, "Error", "ERR_NOT_IN_SINGLE_EXECUTABLE_APPLICATION", msg);
        return v_undef();
    }
    return v_undef();
}
static void mtrs_gc_mark(void) {
    if (g_tr_iter_proto) gc_mark_obj(g_tr_iter_proto);
    if (g_tr_module) gc_mark_obj(g_tr_module);
    if (g_sea_module) gc_mark_obj(g_sea_module);
}
static Obj *mtr_make_reporters_module(VM *vm) {
    if (g_tr_module) return g_tr_module;
    Obj *m = obj_new(OBJ_OBJECT);
    Value dot = modn_new_fn("dot", 15200); function_define_meta(dot.t == V_OBJ ? dot.u.o : NULL, "dot", 1); obj_set(m, "dot", dot);
    Value junit = modn_new_fn("junitReporter", 15202); function_define_meta(junit.t == V_OBJ ? junit.u.o : NULL, "junitReporter", 1); obj_set(m, "junit", junit);
    Value spec = modx_fn(vm, "value", 15203, v_undef()); function_define_meta(spec.t == V_OBJ ? spec.u.o : NULL, "value", 0); obj_set(m, "spec", spec);
    Value tap = modn_new_fn("tapReporter", 15201); function_define_meta(tap.t == V_OBJ ? tap.u.o : NULL, "tapReporter", 1); obj_set(m, "tap", tap);
    Value lv = tr_lcov_native(vm, v_undef(), 0, NULL, 0, "", NULL);
    Obj *lc = lv.u.o;
    obj_set(lc, "pipe", modn_new_fn("pipe", 15261));
    obj_set(lc, "write", modn_new_fn("write", 15261));
    obj_set(m, "lcov", lv);
    g_tr_module = m;
    return m;
}
static Obj *msea_make_module(VM *vm) {
    if (g_sea_module) return g_sea_module;
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    obj_set(m, "getAsset", modn_new_fn("getAsset", 15271));
    obj_set(m, "getAssetAsBlob", modn_new_fn("getAssetAsBlob", 15272));
    obj_set(m, "getAssetKeys", modn_new_fn("getAssetKeys", 15273));
    obj_set(m, "getRawAsset", modn_new_fn("getRawAsset", 15274));
    obj_set(m, "isSea", modn_new_fn("isSea", 15270));
    g_sea_module = m;
    return m;
}
