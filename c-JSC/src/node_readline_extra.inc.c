/* c-JSC Node compatibility: real readline / readline/promises module.
 * Interface hierarchy (InterfaceConstructor -> public Interface prototype ->
 * per-variant internal prototype), EventEmitter integration, non-terminal and
 * terminal line editing, history, completer, question promises, async
 * iterator, cursor helpers and emitKeypressEvents. Pure C99. Mode 16600-16699. */
static Value mrdl_fn_data(VM *vm, const char *name, double mode, int len, Value data);
static void mrdl_define_meta(Obj *o, const char *name, int len) {
    if (!o) return;
    int hl = 0, hn = 0;
    for (Prop *p = o->props; p; p = p->next) {
        if (!strcmp(p->key, "length")) { p->val = v_num(len); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; hl = 1; }
        else if (!strcmp(p->key, "name")) { p->val = v_str(name); p->enumerable = 0; p->writable = 0; p->configurable = 1; p->accessor = 0; hn = 1; }
    }
    if (!hl) obj_define_data(o, "length", v_num(len), 0, 0, 1);
    if (!hn) obj_define_data(o, "name", v_str(name), 0, 0, 1);
    free(o->name); o->name = xstrdup(name);
}
static Value mrdl_fn_data(VM *vm, const char *name, double mode, int len, Value data) {
    Value fv = make_native_value(B_NODE_BUILTIN, name);
    if (fv.t == V_OBJ && fv.u.o) {
        fv.u.o->helper_items = modx_holder(vm, mode, data);
        mrdl_define_meta(fv.u.o, name, len);
    }
    return fv;
}
static Value mrdl_fn(VM *vm, const char *name, double mode, int len) {
    return mrdl_fn_data(vm, name, mode, len, v_undef());
}
static void mrdl_def(Obj *o, const char *name, Value fv) {
    if (!o) return;
    obj_define_data(o, name, fv, 1, 0, 1);
}
static void mrdl_own(Obj *o, const char *name, Value v) {
    if (!o) return;
    obj_define_data(o, name, v, 1, 1, 1);
}
static int mrdl_truthy(Value v) { return mdmn_truthy(v); }
static Obj *mrdl_proto_of(VM *vm, const char *key) {
    Value v = mdmn_gget(vm, key);
    return (v.t == V_OBJ && v.u.o) ? v.u.o : NULL;
}
static void mrdl_set_proto_cache(VM *vm, const char *key, Value v) {
    mdmn_gset(vm, key, v);
}
static int mrdl_has_proto(Obj *o, Obj *target) {
    for (Obj *p = o ? o->proto : NULL; p; p = p->proto) if (p == target) return 1;
    return 0;
}
static void mrdl_write(VM *vm, Obj *rl, const char *s) {
    if (!rl || !s || !*s) return;
    Value ov = get_property(vm, v_obj(rl), "output");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (ov.t != V_OBJ || !ov.u.o) return;
    Value w = get_property(vm, ov, "write");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (value_is_callable_value(w)) {
        Value a = v_str(s);
        call_value(vm, w, ov, 1, &a);
    }
}
static void mrdl_listen(VM *vm, Value stream, const char *ev, Value fn, int add) {
    if (stream.t != V_OBJ || !stream.u.o) return;
    Value m = get_property(vm, stream, add ? "on" : "removeListener");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return; }
    if (value_is_callable_value(m)) {
        Value a[2]; a[0] = v_str(ev); a[1] = fn;
        call_value(vm, m, stream, 2, a);
    }
}
static void mrdl_emit(VM *vm, Obj *rl, const char *ev, int argc, Value *argv) {
    Value a[8]; if (argc > 7) argc = 7;
    a[0] = v_str(ev);
    for (int i = 0; i < argc; i++) a[i + 1] = argv[i];
    modn_events_method(vm, v_obj(rl), argc + 1, a, 4001, "emit");
}
static int mrdl_listener_count(VM *vm, Obj *rl, const char *ev) {
    Value a[1]; a[0] = v_str(ev);
    Value r = modn_events_method(vm, v_obj(rl), 1, a, 4001, "listenerCount");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
    return r.t == V_NUM ? (int)r.u.n : 0;
}
static void mrdl_make_result(VM *vm, Obj *p, Value val, int done) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "value", done ? v_undef() : val);
    obj_set(r, "done", v_bool(done));
    (void)vm;
    promise_resolve_value(vm, p, v_obj(r));
}
static void mrdl_iterator_finish(VM *vm, Obj *rl, int done) {
    Value wv = get_property(vm, v_obj(rl), "\001rdl_waiters");
    if (wv.t == V_OBJ && wv.u.o && wv.u.o->type == OBJ_ARRAY) {
        for (int i = 0; i < wv.u.o->len; i++) {
            Value pv = wv.u.o->items[i];
            if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) mrdl_make_result(vm, pv.u.o, v_undef(), done);
        }
        wv.u.o->len = 0;
    }
}
static void mrdl_add_history(VM *vm, Obj *rl, const char *line) {
    if (!rl || !line || !line[0]) return;
    Value hs = get_property(vm, v_obj(rl), "historySize");
    int max = (hs.t == V_NUM && hs.u.n >= 0) ? (int)hs.u.n : 30;
    if (max <= 0) return;
    Obj *hist = NULL;
    Value hv = get_property(vm, v_obj(rl), "history");
    if (hv.t == V_OBJ && hv.u.o && hv.u.o->type == OBJ_ARRAY) hist = hv.u.o;
    if (!hist) return;
    Value rd = get_property(vm, v_obj(rl), "removeHistoryDuplicates");
    if (rd.t == V_BOOL && rd.u.b) {
        for (int i = 0; i < hist->len; i++) {
            if (hist->items[i].t == V_STR && hist->items[i].u.s && !strcmp(hist->items[i].u.s, line)) {
                for (int j = i; j + 1 < hist->len; j++) hist->items[j] = hist->items[j + 1];
                hist->len--; i--; break;
            }
        }
    }
    if (hist->len > 0 && hist->items[0].t == V_STR && hist->items[0].u.s && !strcmp(hist->items[0].u.s, line)) return;
    /* Node stores history newest-first (unshift), trimmed to historySize. */
    array_reserve(hist, hist->len + 1);
    if (hist->present) hist->present = xrealloc(hist->present, (size_t)(hist->len + 1) * sizeof(unsigned char));
    for (int i = hist->len; i > 0; i--) {
        hist->items[i] = hist->items[i - 1];
        if (hist->present) hist->present[i] = hist->present[i - 1];
    }
    hist->items[0] = v_str(line);
    if (hist->present) hist->present[0] = 1;
    hist->len++;
    if (hist->len > max) hist->len = max;
}
/* Deliver a completed line: pending question owns it, otherwise iterator queue + line event. */
static void mrdl_on_line(VM *vm, Obj *rl, const char *line) {
    if (!rl) return;
    Value qcb = get_property(vm, v_obj(rl), "\001rdl_qcb");
    if (value_is_callable_value(qcb)) {
        obj_set(rl, "\001rdl_qcb", v_undef());
        Value a = v_str(line);
        call_value(vm, qcb, v_obj(rl), 1, &a);
        return;
    }
    Value qres = get_property(vm, v_obj(rl), "\001rdl_qres");
    if (qres.t == V_OBJ && qres.u.o && qres.u.o->type == OBJ_PROMISE) {
        obj_set(rl, "\001rdl_qres", v_undef());
        promise_resolve_value(vm, qres.u.o, v_str(line));
        return;
    }
    Value wv = get_property(vm, v_obj(rl), "\001rdl_waiters");
    int delivered = 0;
    if (wv.t == V_OBJ && wv.u.o && wv.u.o->type == OBJ_ARRAY && wv.u.o->len > 0) {
        Value pv = wv.u.o->items[0];
        for (int i = 1; i < wv.u.o->len; i++) wv.u.o->items[i - 1] = wv.u.o->items[i];
        wv.u.o->len--;
        if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_PROMISE) {
            mrdl_make_result(vm, pv.u.o, v_str(line), 0);
            delivered = 1;
        }
    }
    if (!delivered) {
        Value qv = get_property(vm, v_obj(rl), "\001rdl_queue");
        if (qv.t != V_OBJ || !qv.u.o || qv.u.o->type != OBJ_ARRAY) {
            Obj *a = obj_new(OBJ_ARRAY); if (vm->array_proto) a->proto = vm->array_proto;
            qv = v_obj(a); obj_set(rl, "\001rdl_queue", qv);
        }
        array_push_raw(qv.u.o, v_str(line));
    }
    Value a = v_str(line);
    mrdl_emit(vm, rl, "line", 1, &a);
}
static void mrdl_normal_process(VM *vm, Obj *rl, const char *data) {
    Value bv = get_property(vm, v_obj(rl), "\001rdl_buf");
    const char *old = (bv.t == V_STR && bv.u.s) ? bv.u.s : "";
    Buf b; buf_init(&b);
    buf_append_n(&b, old, strlen(old));
    if (data && *data) buf_append_n(&b, data, strlen(data));
    char *all = buf_take(&b);
    if (!all) all = xstrdup(old);
    size_t n = strlen(all), start = 0;
    int skip_lf = 0;
    Value crf = get_property(vm, v_obj(rl), "\001rdl_lastcr");
    if (crf.t == V_BOOL && crf.u.b) skip_lf = 1;
    obj_set(rl, "\001rdl_lastcr", v_bool(0));
    if (skip_lf && n > 0 && all[0] == '\n') start = 1;
    for (size_t i = start; i < n; i++) {
        if (all[i] == '\n' || all[i] == '\r') {
            size_t end = i;
            if (all[i] == '\r' && i + 1 < n && all[i + 1] == '\n') i++;
            char *line = xstrndup(all + start, end - start);
            mrdl_on_line(vm, rl, line);
            free(line);
            start = i + 1;
        }
    }
    int lastcr = 0;
    if (n > 0 && all[n - 1] == '\r' && start == n - 0 - 1) {
        /* trailing \r handled as a line now; ignore following LF for CRLF pairs */
        lastcr = 1;
    }
    if (n > 0 && all[n - 1] == '\r' && start == n) { lastcr = 1; }
    if (start > 0) memmove(all, all + start, n - start + 1);
    obj_set(rl, "\001rdl_buf", v_str(all));
    obj_set(rl, "\001rdl_lastcr", v_bool(lastcr));
    free(all);
}
static void mrdl_term_process(VM *vm, Obj *rl, const char *data);
static void mrdl_close(VM *vm, Obj *rl, int emit) {
    if (!rl) return;
    Value cv = get_property(vm, v_obj(rl), "\001rdl_closed");
    if (cv.t == V_BOOL && cv.u.b) return;
    obj_set(rl, "\001rdl_closed", v_bool(1));
    Value input = get_property(vm, v_obj(rl), "input");
    Value h = get_property(vm, v_obj(rl), "\001rdl_handler");
    Value eh = get_property(vm, v_obj(rl), "\001rdl_endor");
    Value outv = get_property(vm, v_obj(rl), "output");
    Value rh = get_property(vm, v_obj(rl), "\001rdl_resize");
    if (outv.t == V_OBJ && outv.u.o && rh.t == V_OBJ) mrdl_listen(vm, outv, "resize", rh, 0);
    if (input.t == V_OBJ && input.u.o) {
        if (h.t == V_OBJ) mrdl_listen(vm, input, "data", h, 0);
        if (eh.t == V_OBJ) mrdl_listen(vm, input, "end", eh, 0);
        Value pm = get_property(vm, input, "pause");
        if (!vm_stopped(vm) && value_is_callable_value(pm)) call_value(vm, pm, input, 0, NULL);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    mrdl_iterator_finish(vm, rl, 1);
    if (emit) mrdl_emit(vm, rl, "close", 0, NULL);
}
/* terminal editor */
static void mrdl_set_line(VM *vm, Obj *rl, const char *s) {
    obj_set(rl, "line", v_str(s ? s : ""));
}
static const char *mrdl_line_cstr(VM *vm, Obj *rl) {
    Value lv = get_property(vm, v_obj(rl), "line");
    return (lv.t == V_STR && lv.u.s) ? lv.u.s : "";
}
static int mrdl_cursor_get(VM *vm, Obj *rl) {
    Value cv = get_property(vm, v_obj(rl), "cursor");
    return (cv.t == V_NUM && cv.u.n >= 0) ? (int)cv.u.n : 0;
}
static void mrdl_cursor_set(VM *vm, Obj *rl, int c) {
    int l = (int)strlen(mrdl_line_cstr(vm, rl));
    if (c < 0) c = 0;
    if (c > l) c = l;
    if (get_property(vm, v_obj(rl), "cursor").t != V_UNDEF) obj_set(rl, "cursor", v_num(c));
}
static void mrdl_term_finalize(VM *vm, Obj *rl) {
    const char *line = mrdl_line_cstr(vm, rl);
    char *copy = xstrdup(line);
    mrdl_write(vm, rl, "\r\n");
    mrdl_add_history(vm, rl, copy);
    mrdl_set_line(vm, rl, "");
    mrdl_cursor_set(vm, rl, 0);
    obj_set(rl, "historyIndex", v_num(-1));
    mrdl_on_line(vm, rl, copy);
    free(copy);
}
static void mrdl_tab_complete(VM *vm, Obj *rl) {
    Value comp = get_property(vm, v_obj(rl), "completer");
    if (!value_is_callable_value(comp)) return;
    Value linev = v_str(mrdl_line_cstr(vm, rl));
    Value rv = call_value(vm, comp, v_obj(rl), 1, &linev);
    if (vm_stopped(vm)) return;
    if (rv.t != V_OBJ || !rv.u.o || rv.u.o->type != OBJ_ARRAY || rv.u.o->len < 2) return;
    Value hits = rv.u.o->items[0];
    if (hits.t != V_OBJ || !hits.u.o || hits.u.o->type != OBJ_ARRAY || hits.u.o->len == 0) return;
    if (hits.u.o->items[0].t != V_STR || !hits.u.o->items[0].u.s) return;
    char *ins = NULL;
    if (hits.u.o->len == 1) {
        const char *h = hits.u.o->items[0].u.s;
        size_t n = strlen(h);
        ins = xmalloc(n + 2); memcpy(ins, h, n); ins[n] = ' '; ins[n + 1] = 0;
    } else {
        const char *h0 = hits.u.o->items[0].u.s;
        size_t k = strlen(h0);
        for (int i = 1; i < hits.u.o->len; i++) {
            const char *h = (hits.u.o->items[i].t == V_STR && hits.u.o->items[i].u.s) ? hits.u.o->items[i].u.s : "";
            size_t j = 0; while (j < k && h0[j] == h[j]) j++;
            k = j;
        }
        ins = xstrndup(h0, k);
    }
    if (ins && *ins) {
        const char *cur = mrdl_line_cstr(vm, rl);
        Buf b; buf_init(&b); buf_append(&b, ins);
        mrdl_set_line(vm, rl, buf_take(&b));
        mrdl_write(vm, rl, cur + strlen(cur)); /* no-op echo of suffix trimmed below */
        free(ins);
    }
}
static void mrdl_term_process(VM *vm, Obj *rl, const char *data) {
    if (!data) return;
    size_t n = strlen(data);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)data[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < n && data[i + 1] == '\n') i++;
            mrdl_term_finalize(vm, rl);
            if (vm_stopped(vm)) return;
            continue;
        }
        if (c == 27) { /* ESC sequence */
            if (i + 1 < n && data[i + 1] == '[') {
                if (i + 2 < n) {
                    char seq = data[i + 2];
                    int used = 3;
                    if (seq >= '0' && seq <= '9' && i + 3 < n) { used = 4; seq = data[i + 3]; }
                    i += (size_t)used - 1;
                    if (seq == 'A') { /* up: history is newest-first */
                        Value hv = get_property(vm, v_obj(rl), "history");
                        if (hv.t == V_OBJ && hv.u.o && hv.u.o->type == OBJ_ARRAY && hv.u.o->len > 0) {
                            Value ixv = get_property(vm, v_obj(rl), "historyIndex");
                            int ix = (ixv.t == V_NUM) ? (int)ixv.u.n : -1;
                            if (ix < 0) { obj_set(rl, "\001rdl_saved", v_str(mrdl_line_cstr(vm, rl))); ix = 0; }
                            else if (ix < hv.u.o->len) ix++;
                            obj_set(rl, "historyIndex", v_num(ix));
                            if (ix >= hv.u.o->len) mrdl_set_line(vm, rl, "");
                            else { Value it = hv.u.o->items[ix]; mrdl_set_line(vm, rl, it.t == V_STR && it.u.s ? it.u.s : ""); }
                            mrdl_cursor_set(vm, rl, (int)strlen(mrdl_line_cstr(vm, rl)));
                        }
                    } else if (seq == 'B') { /* down */
                        Value hv = get_property(vm, v_obj(rl), "history");
                        if (hv.t == V_OBJ && hv.u.o && hv.u.o->type == OBJ_ARRAY) {
                            Value ixv = get_property(vm, v_obj(rl), "historyIndex");
                            int ix = (ixv.t == V_NUM) ? (int)ixv.u.n : -1;
                            if (ix >= 0) {
                                ix--;
                                if (ix < 0) {
                                    obj_set(rl, "historyIndex", v_num(-1));
                                    Value sv = get_property(vm, v_obj(rl), "\001rdl_saved");
                                    mrdl_set_line(vm, rl, sv.t == V_STR && sv.u.s ? sv.u.s : "");
                                } else {
                                    obj_set(rl, "historyIndex", v_num(ix));
                                    Value it = hv.u.o->items[ix];
                                    mrdl_set_line(vm, rl, it.t == V_STR && it.u.s ? it.u.s : "");
                                }
                                mrdl_cursor_set(vm, rl, (int)strlen(mrdl_line_cstr(vm, rl)));
                            }
                        }
                    } else if (seq == 'C') mrdl_cursor_set(vm, rl, mrdl_cursor_get(vm, rl) + 1);
                    else if (seq == 'D') mrdl_cursor_set(vm, rl, mrdl_cursor_get(vm, rl) - 1);
                    else if (seq == 'H') mrdl_cursor_set(vm, rl, 0);
                    else if (seq == 'F') mrdl_cursor_set(vm, rl, (int)strlen(mrdl_line_cstr(vm, rl)));
                    else if (seq == '~' && i >= 2 && data[i - 1] == '3') {
                        const char *cur = mrdl_line_cstr(vm, rl); int l = (int)strlen(cur), curx = mrdl_cursor_get(vm, rl);
                        if (curx < l) { Buf b; buf_init(&b); buf_append_n(&b, cur, (size_t)curx); buf_append(&b, cur + curx + 1); mrdl_set_line(vm, rl, buf_take(&b)); }
                    }
                }
                continue;
            }
            continue;
        }
        if (c == 3) { /* Ctrl+C */
            Value a = v_undef();
            mrdl_emit(vm, rl, "SIGINT", 0, &a);
            if (mrdl_listener_count(vm, rl, "SIGINT") == 0) mrdl_close(vm, rl, 1);
            continue;
        }
        if (c == 4) { /* Ctrl+D */
            if (mrdl_line_cstr(vm, rl)[0]) mrdl_term_finalize(vm, rl);
            else mrdl_close(vm, rl, 1);
            continue;
        }
        if (c == 127 || c == 8) { /* backspace */
            const char *cur = mrdl_line_cstr(vm, rl); int curx = mrdl_cursor_get(vm, rl);
            if (curx > 0) {
                Buf b; buf_init(&b); buf_append_n(&b, cur, (size_t)(curx - 1)); buf_append(&b, cur + curx);
                mrdl_set_line(vm, rl, buf_take(&b)); mrdl_cursor_set(vm, rl, curx - 1);
                mrdl_write(vm, rl, "\b \b");
            }
            continue;
        }
        if (c == 9) { mrdl_tab_complete(vm, rl); continue; }
        if (c == 1) { mrdl_cursor_set(vm, rl, 0); continue; } /* Ctrl+A */
        if (c == 5) { mrdl_cursor_set(vm, rl, (int)strlen(mrdl_line_cstr(vm, rl))); continue; } /* Ctrl+E */
        if (c == 11) { /* Ctrl+K */
            const char *cur = mrdl_line_cstr(vm, rl); int curx = mrdl_cursor_get(vm, rl);
            char *head = xstrndup(cur, (size_t)curx); mrdl_set_line(vm, rl, head); free(head); continue;
        }
        if (c == 21) { /* Ctrl+U */
            const char *cur = mrdl_line_cstr(vm, rl); int curx = mrdl_cursor_get(vm, rl);
            mrdl_set_line(vm, rl, cur + curx); mrdl_cursor_set(vm, rl, 0); continue;
        }
        if (c < 32) continue;
        {
            const char *cur = mrdl_line_cstr(vm, rl); int l = (int)strlen(cur), curx = mrdl_cursor_get(vm, rl);
            char *nb = xmalloc((size_t)l + 2);
            memcpy(nb, cur, (size_t)curx); nb[curx] = (char)c; memcpy(nb + curx + 1, cur + curx, (size_t)(l - curx)); nb[l + 1] = 0;
            mrdl_set_line(vm, rl, nb); free(nb); mrdl_cursor_set(vm, rl, curx + 1);
            char es[2] = {(char)c, 0}; mrdl_write(vm, rl, es);
        }
    }
}
static Value mrdl_data_handler(VM *vm, Obj *fn, int argc, Value *argv) {
    Value rlv = modx_fn_data(vm, fn);
    if (rlv.t != V_OBJ || !rlv.u.o) return v_undef();
    Obj *rl = rlv.u.o;
    Value tv = get_property(vm, rlv, "terminal");
    int terminal = tv.t == V_BOOL && tv.u.b;
    char *txt = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("");
    if (terminal) mrdl_term_process(vm, rl, txt);
    else mrdl_normal_process(vm, rl, txt);
    free(txt);
    return v_undef();
}
static Value mrdl_end_handler(VM *vm, Obj *fn, int argc, Value *argv) {
    (void)argc; (void)argv;
    Value rlv = modx_fn_data(vm, fn);
    if (rlv.t == V_OBJ && rlv.u.o) mrdl_close(vm, rlv.u.o, 1);
    return v_undef();
}
/* ---------------------------------------------------------------- constructors */
static void mrdl_init_props(VM *vm, Obj *self, Value input, Value output, Value opts, int terminal, Value completer, int historySize, int removeDup, double crlfDelay, double escTimeout, int tabSize, int isPromises) {
    Obj *proto = isPromises ? mrdl_proto_of(vm, "\001rdl_r0") : mrdl_proto_of(vm, "\001rdl_l0");
    if (proto && !mrdl_has_proto(self, proto)) self->proto = proto;
    if (!mrdl_has_proto(self, proto) && self->proto == vm->object_proto && proto) self->proto = proto;
    mrdl_own(self, "isCompletionEnabled", v_bool(1));
    mrdl_own(self, "escapeCodeTimeout", v_num(escTimeout));
    mrdl_own(self, "tabSize", v_num(tabSize));
    modn_events_obj(vm, v_obj(self), 1);
    Value ev = get_property(vm, v_obj(self), "\001events");
    if (ev.t == V_OBJ && ev.u.o) {
        obj_define_data(self, "_events", ev, 1, 1, 1);
    }
    mrdl_own(self, "_eventsCount", v_num(0));
    mrdl_own(self, "_maxListeners", v_undef());
    mrdl_own(self, "line", v_str(""));
    mrdl_own(self, "output", output);
    mrdl_own(self, "input", input);
    Obj *hist = obj_new(OBJ_ARRAY); if (vm->array_proto) hist->proto = vm->array_proto;
    mrdl_own(self, "history", v_obj(hist));
    mrdl_own(self, "historySize", v_num(historySize));
    mrdl_own(self, "removeHistoryDuplicates", v_bool(removeDup ? 1 : 0));
    mrdl_own(self, "crlfDelay", v_num(crlfDelay));
    mrdl_own(self, "completer", completer);
    mrdl_own(self, "terminal", v_bool(terminal ? 1 : 0));
    if (terminal) {
        mrdl_own(self, "cursor", v_num(0));
        mrdl_own(self, "historyIndex", v_num(-1));
    }
    obj_define_data(self, "\001rdl_input", input, 1, 0, 1);
    obj_define_data(self, "\001rdl_output", output, 1, 0, 1);
    obj_define_data(self, "\001rdl_prompt", v_str("> "), 1, 0, 1);
    obj_define_data(self, "\001rdl_buf", v_str(""), 1, 0, 1);
    obj_define_data(self, "\001rdl_lastcr", v_bool(0), 1, 0, 1);
    obj_define_data(self, "\001rdl_closed", v_bool(0), 1, 0, 1);
    obj_define_data(self, "\001rdl_promises", v_bool(isPromises), 1, 0, 1);
    Obj *q = obj_new(OBJ_ARRAY); if (vm->array_proto) q->proto = vm->array_proto;
    Obj *w = obj_new(OBJ_ARRAY); if (vm->array_proto) w->proto = vm->array_proto;
    obj_define_data(self, "\001rdl_queue", v_obj(q), 1, 0, 1);
    obj_define_data(self, "\001rdl_waiters", v_obj(w), 1, 0, 1);
    obj_define_data(self, "\001rdl_qcb", v_undef(), 1, 0, 1);
    obj_define_data(self, "\001rdl_qres", v_undef(), 1, 0, 1);
    Value h = mrdl_fn_data(vm, "ondata", 16632, 1, v_obj(self));
    Value eh = mrdl_fn_data(vm, "onend", 16633, 0, v_obj(self));
    obj_set(self, "\001rdl_handler", h);
    obj_set(self, "\001rdl_endor", eh);
    /* internal once close listener, as in Node readline */
    Value noop = mrdl_fn(vm, "onSelfCloseWithoutTerminal", 16640, 0);
    Value ca[2]; ca[0] = v_str("close"); ca[1] = noop;
    modn_events_add(vm, v_obj(self), 2, ca, 1, 0);
    obj_set(self, "_eventsCount", v_num(1));
    if (input.t == V_OBJ && input.u.o) {
        mrdl_listen(vm, input, "data", h, 1);
        mrdl_listen(vm, input, "end", eh, 1);
    }
    if (terminal) {
        Value onm = (output.t == V_OBJ && output.u.o) ? get_property(vm, output, "on") : v_undef();
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (!value_is_callable_value(onm)) {
            vm_throw_type(vm, output.t == V_OBJ && output.u.o ? "output.on is not a function" : "Cannot read properties of undefined (reading 'on')");
            return;
        }
        Value rh = mrdl_fn(vm, "onresize", 16641, 0);
        Value a[2]; a[0] = v_str("resize"); a[1] = rh;
        call_value(vm, onm, output, 2, a);
        if (!vm_stopped(vm)) obj_set(self, "\001rdl_resize", rh);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
}
static Value mrdl_ctor_common(VM *vm, Value thisv, int argc, Value *argv, int isPromises) {
    Value input = v_undef(), output = v_undef(), completer = v_undef();
    double historySize = 30, crlfDelay = 100;
    int terminal = 0, removeDup = 0;
    int positional = 0;
    if (argc >= 2 && (argv[0].t != V_OBJ || argv[0].u.o == NULL || get_property(vm, argv[0], "input").t == V_UNDEF)) positional = 1;
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); positional = 0; }
    if (positional) {
        input = argv[0]; output = argv[1];
        if (argc > 2) completer = argv[2];
        if (argc > 3) terminal = mrdl_truthy(argv[3]);
    } else {
        Value opts = argc > 0 ? argv[0] : v_undef();
        if (opts.t == V_OBJ && opts.u.o) {
            input = get_property(vm, opts, "input");
            output = get_property(vm, opts, "output");
            completer = get_property(vm, opts, "completer");
            Value tv = get_property(vm, opts, "terminal");
            if (tv.t == V_BOOL) terminal = tv.u.b;
            else { Value itty = output.t == V_OBJ && output.u.o ? get_property(vm, output, "isTTY") : v_undef(); terminal = mrdl_truthy(itty); }
            Value hv = get_property(vm, opts, "historySize");
            if (hv.t == V_NUM) {
                if (hv.u.n < 0 || hv.u.n != (double)(int)hv.u.n) {
                    char msg[128]; snprintf(msg, sizeof(msg), "The value of \"historySize\" is out of range. It must be >= 0. Received %g", hv.u.n);
                    modn_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", msg);
                    return v_undef();
                }
                historySize = hv.u.n;
            }
            Value rd = get_property(vm, opts, "removeHistoryDuplicates");
            removeDup = mrdl_truthy(rd);
            Value cd = get_property(vm, opts, "crlfDelay");
            if (cd.t == V_NUM && cd.u.n >= 100) crlfDelay = cd.u.n;
            else if (cd.t == V_NUM && cd.u.n > 0) crlfDelay = cd.u.n;
        }
    }
    if (vm_stopped(vm)) return v_undef();
    /* input.on must exist callable */
    Value onv = (input.t == V_OBJ && input.u.o) ? get_property(vm, input, "on") : v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (!value_is_callable_value(onv)) {
        vm_throw_type(vm, input.t == V_OBJ && input.u.o ? "input.on is not a function" : "Cannot read properties of undefined (reading 'on')");
        return v_undef();
    }
    Obj *self = (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) ? thisv.u.o : obj_new(OBJ_OBJECT);
    mrdl_init_props(vm, self, input, output, v_undef(), terminal, completer, (int)historySize, removeDup, crlfDelay, 500, 8, isPromises);
    return v_obj(self);
}
/* ---------------------------------------------------------------- cursor helpers */
static Value mrdl_stream_write_result(VM *vm, Value stream, const char *seq, Value cb) {
    Value ret = v_bool(0);
    if (stream.t == V_OBJ && stream.u.o) {
        Value w = get_property(vm, stream, "write");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (value_is_callable_value(w)) {
            Value a = v_str(seq ? seq : "");
            ret = call_value(vm, w, stream, 1, &a);
        }
    }
    if (value_is_callable_value(cb)) {
        Value pv = env_get(vm->global, "process");
        Value nt = pv.t == V_OBJ && pv.u.o ? get_property(vm, pv, "nextTick") : v_undef();
        if (!vm_stopped(vm) && value_is_callable_value(nt)) {
            Value a[2]; a[0] = cb; a[1] = v_null();
            call_value(vm, nt, pv, 2, a);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
    }
    return ret;
}
static Value mrdl_cursorTo(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    Value x = argc > 1 ? argv[1] : v_undef();
    Value y = argc > 2 ? argv[2] : v_undef();
    Value cb = argc > 3 ? argv[3] : v_undef();
    if (value_is_callable_value(y)) { cb = y; y = v_undef(); }
    char seq[96] = "";
    if (x.t == V_NUM) {
        if (y.t == V_NUM) snprintf(seq, sizeof(seq), "\x1b[%d;%dH", (int)y.u.n + 1, (int)x.u.n + 1);
        else snprintf(seq, sizeof(seq), "\x1b[%dG", (int)x.u.n + 1);
    }
    return mrdl_stream_write_result(vm, stream, seq, cb);
}
static Value mrdl_moveCursor(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    Value dx = argc > 1 ? argv[1] : v_undef();
    Value dy = argc > 2 ? argv[2] : v_undef();
    Value cb = argc > 3 ? argv[3] : v_undef();
    char seq[160] = "";
    size_t pos = 0;
    if (dx.t == V_NUM) {
        int n = (int)dx.u.n;
        if (n > 0) pos += (size_t)snprintf(seq + pos, sizeof(seq) - pos, "\x1b[%dC", n);
        else if (n < 0) pos += (size_t)snprintf(seq + pos, sizeof(seq) - pos, "\x1b[%dD", -n);
    }
    if (dy.t == V_NUM) {
        int n = (int)dy.u.n;
        if (n > 0) pos += (size_t)snprintf(seq + pos, sizeof(seq) - pos, "\x1b[%dB", n);
        else if (n < 0) pos += (size_t)snprintf(seq + pos, sizeof(seq) - pos, "\x1b[%dA", -n);
    }
    return mrdl_stream_write_result(vm, stream, seq, cb);
}
static Value mrdl_clearLine(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    Value dir = argc > 1 ? argv[1] : v_undef();
    Value cb = argc > 2 ? argv[2] : v_undef();
    int d = dir.t == V_NUM ? (int)dir.u.n : 0;
    const char *seq = d < 0 ? "\x1b[1K" : (d == 0 ? "\x1b[2K" : "\x1b[0K");
    return mrdl_stream_write_result(vm, stream, seq, cb);
}
static Value mrdl_clearScreenDown(VM *vm, int argc, Value *argv) {
    Value stream = argc > 0 ? argv[0] : v_undef();
    Value cb = argc > 1 ? argv[1] : v_undef();
    return mrdl_stream_write_result(vm, stream, "\x1b[0J", cb);
}
/* ---------------------------------------------------------------- keypress */
static Value mrdl_key_obj(VM *vm, const char *seq, const char *name, int ctrl, int meta, int shift, const char *code) {
    Obj *k = obj_new(OBJ_OBJECT);
    obj_set(k, "sequence", v_str(seq ? seq : ""));
    obj_set(k, "name", v_str(name ? name : ""));
    obj_set(k, "ctrl", v_bool(ctrl));
    obj_set(k, "meta", v_bool(meta));
    obj_set(k, "shift", v_bool(shift));
    if (code && *code) obj_set(k, "code", v_str(code));
    return v_obj(k);
}
static Value mrdl_kp_emit(VM *vm, Value sv, Value strv, Value keyv) {
    Value emitm = get_property(vm, sv, "emit");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    if (value_is_callable_value(emitm)) {
        Value args[3]; args[0] = v_str("keypress"); args[1] = strv; args[2] = keyv;
        call_value(vm, emitm, sv, 3, args);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return v_undef();
}
static Value mrdl_kp_handler(VM *vm, Obj *fn, int argc, Value *argv) {
    Value sv = modx_fn_data(vm, fn);
    if (sv.t != V_OBJ || !sv.u.o) return v_undef();
    Buf b; buf_init(&b);
    Value pend = get_property(vm, sv, "\001rdl_kp_pending");
    if (pend.t == V_STR && pend.u.s && pend.u.s[0]) { buf_append(&b, pend.u.s); obj_set(sv.u.o, "\001rdl_kp_pending", v_str("")); }
    if (argc > 0) { char *t0 = modx_value_text(vm, argv[0]); buf_append(&b, t0); free(t0); }
    char *txt = buf_take(&b); if (!txt) txt = xstrdup("");
    size_t n = strlen(txt);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)txt[i];
        Value strv = v_null(), keyv = v_undef();
        if (c == 27) {
            if (i + 1 >= n) { obj_set(sv.u.o, "\001rdl_kp_pending", v_str(txt + i)); break; }
            if (txt[i + 1] == '[') {
                size_t j = i + 2;
                while (j < n && !(txt[j] >= '@' && txt[j] <= '~')) j++;
                if (j >= n) { obj_set(sv.u.o, "\001rdl_kp_pending", v_str(txt + i)); break; }
                char fin = txt[j];
                char params[32]; size_t pl = j - (i + 2); if (pl >= sizeof(params)) pl = sizeof(params) - 1;
                memcpy(params, txt + i + 2, pl); params[pl] = 0;
                int ctrl = 0, meta = 0, shift = 0;
                char *semi = strchr(params, ';');
                if (semi) { int mod = atoi(semi + 1); if (mod > 0) mod--; if (mod & 1) shift = 1; if (mod & 2) meta = 1; if (mod & 4) ctrl = 1; }
                const char *nm = fin == 'A' ? "up" : fin == 'B' ? "down" : fin == 'C' ? "right" : fin == 'D' ? "left" : fin == 'H' ? "home" : fin == 'F' ? "end" : fin == '~' && !strcmp(params, "3") ? "delete" : fin == '~' && !strcmp(params, "5") ? "pageup" : fin == '~' && !strcmp(params, "6") ? "pagedown" : "";
                char codebuf[64];
                if (fin == '~') snprintf(codebuf, sizeof(codebuf), "[%s~", params);
                else snprintf(codebuf, sizeof(codebuf), "[%c", fin);
                char *sq = xstrndup(txt + i, j - i + 1);
                keyv = mrdl_key_obj(vm, sq, nm, ctrl, meta, shift, codebuf);
                free(sq); i = j;
            } else {
                unsigned char nc = (unsigned char)txt[i + 1];
                char sq[3] = {27, (char)nc, 0};
                if (nc == 9) keyv = mrdl_key_obj(vm, sq, "tab", 0, 1, 0, NULL);
                else if (nc == 13) keyv = mrdl_key_obj(vm, sq, "return", 0, 1, 0, NULL);
                else if (nc < 32) { char nm[2] = {(char)(nc + 96), 0}; keyv = mrdl_key_obj(vm, sq, nm, 1, 1, 0, NULL); }
                else { char nm[2] = {(char)tolower(nc), 0}; keyv = mrdl_key_obj(vm, sq, nm, 0, 1, 0, NULL); }
                strv = v_null();
                i++;
            }
        } else if (c == 13 || c == 10) {
            keyv = mrdl_key_obj(vm, c == 13 ? "\r" : "\n", "return", 0, 0, 0, NULL);
            strv = v_str(c == 13 ? "\r" : "\n");
        } else if (c == 9) { keyv = mrdl_key_obj(vm, "\t", "tab", 0, 0, 0, NULL); strv = v_str("\t"); }
        else if (c == 32) { keyv = mrdl_key_obj(vm, " ", "space", 0, 0, 0, NULL); strv = v_str(" "); }
        else if (c < 32) {
            char nm[2]; nm[0] = (char)(c + 96); nm[1] = 0; char sq[2] = {(char)c, 0};
            keyv = mrdl_key_obj(vm, sq, nm, 1, 0, 0, NULL); strv = v_str(sq);
        } else if (c < 127) {
            char sq[2] = {(char)c, 0}; char nm[2] = {(char)tolower(c), 0};
            int up = c >= 'A' && c <= 'Z';
            keyv = mrdl_key_obj(vm, sq, nm, 0, 0, up, NULL); strv = v_str(sq);
        } else { continue; }
        mrdl_kp_emit(vm, sv, strv, keyv);
    }
    free(txt);
    return v_undef();
}
static Value mrdl_emit_keypress_events(VM *vm, int argc, Value *argv) {
    if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o) return v_undef();
    Value stream = argv[0];
    Value mark = get_property(vm, stream, "\001rdl_kp_attached");
    if (mark.t == V_BOOL && mark.u.b) return v_undef();
    obj_set(stream.u.o, "\001rdl_kp_attached", v_bool(1));
    Value fn = mrdl_fn_data(vm, "onkeypressdata", 16660, 1, stream);
    mrdl_listen(vm, stream, "data", fn, 1);
    return v_undef();
}
/* ---------------------------------------------------------------- native dispatch */
static Value mrdl_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)name;
    if (mode == 16600 || mode == 16601) {
        if (mode == 16601 && !vm->native_constructing) {
            vm_throw_type(vm, "Class constructor Interface cannot be invoked without 'new'");
            return v_undef();
        }
        return mrdl_ctor_common(vm, thisv, argc, argv, mode == 16601 ? 1 : 0);
    }
    if (mode == 16602) { /* promises Readline */
        Obj *self = (thisv.t == V_OBJ && thisv.u.o && vm->native_constructing) ? thisv.u.o : obj_new(OBJ_OBJECT);
        Obj *rp = mrdl_proto_of(vm, "\001rdl_rlp");
        if (rp && !mrdl_has_proto(self, rp)) self->proto = rp;
        Value in = argc > 0 ? argv[0] : v_undef(), out = argc > 1 ? argv[1] : v_undef();
        obj_define_data(self, "\001rdl_input", in, 1, 0, 1);
        obj_define_data(self, "\001rdl_output", out, 1, 0, 1);
        return v_obj(self);
    }
    if (mode == 16603 || mode == 16604) {
        Value rv = mrdl_ctor_common(vm, v_undef(), argc, argv, mode == 16604 ? 1 : 0);
        return rv;
    }
    if (mode == 16605) return mrdl_cursorTo(vm, argc, argv);
    if (mode == 16606) return mrdl_moveCursor(vm, argc, argv);
    if (mode == 16607) return mrdl_clearLine(vm, argc, argv);
    if (mode == 16608) return mrdl_clearScreenDown(vm, argc, argv);
    if (mode == 16609) return mrdl_emit_keypress_events(vm, argc, argv);
    if (mode == 16620) { /* question */
        if (!(thisv.t == V_OBJ && thisv.u.o)) { vm_throw_type(vm, "Illegal invocation"); return v_undef(); }
        Obj *rl = thisv.u.o;
        Value pr = get_property(vm, thisv, "\001rdl_promises");
        int isp = pr.t == V_BOOL && pr.u.b;
        Value cb = argc > 1 ? argv[1] : v_undef();
        if (!isp && !value_is_callable_value(cb)) return v_undef();
        char *q = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("");
        if (argc == 0 || argv[0].t == V_UNDEF) { free(q); q = xstrdup(""); }
        if (*q) mrdl_write(vm, rl, q);
        free(q);
        if (isp) {
            Obj *p = promise_new(vm);
            obj_set(rl, "\001rdl_qcb", v_undef());
            obj_set(rl, "\001rdl_qres", v_obj(p));
            return v_obj(p);
        }
        obj_set(rl, "\001rdl_qcb", cb);
        obj_set(rl, "\001rdl_qres", v_undef());
        return v_undef();
    }
    if (mode == 16621) { /* setPrompt */
        if (!(thisv.t == V_OBJ && thisv.u.o)) return v_undef();
        char *s = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("> ");
        if (argc == 0) { free(s); s = xstrdup("> "); }
        obj_set(thisv.u.o, "\001rdl_prompt", v_str(s)); free(s); return v_undef();
    }
    if (mode == 16622) {
        if (!(thisv.t == V_OBJ && thisv.u.o)) return v_undef();
        Value pv = get_property(vm, thisv, "\001rdl_prompt");
        return pv.t == V_STR ? pv : v_str("> ");
    }
    if (mode == 16623) { /* prompt */
        if (!(thisv.t == V_OBJ && thisv.u.o)) return v_undef();
        Value pv = get_property(vm, thisv, "\001rdl_prompt");
        if (pv.t == V_STR && pv.u.s && pv.u.s[0]) mrdl_write(vm, thisv.u.o, pv.u.s);
        return v_undef();
    }
    if (mode == 16624) { if (thisv.t == V_OBJ && thisv.u.o) mrdl_close(vm, thisv.u.o, 1); return v_undef(); }
    if (mode == 16625 || mode == 16626) { /* pause / resume */
        if (!(thisv.t == V_OBJ && thisv.u.o)) return thisv;
        Obj *rl = thisv.u.o;
        if (!obj_find_prop(rl, "paused")) mrdl_own(rl, "paused", v_bool(mode == 16625));
        else obj_set(rl, "paused", v_bool(mode == 16625));
        Value input = get_property(vm, thisv, "input");
        if (input.t == V_OBJ && input.u.o) {
            Value m = get_property(vm, input, mode == 16625 ? "pause" : "resume");
            if (!vm_stopped(vm) && value_is_callable_value(m)) call_value(vm, m, input, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        return thisv;
    }
    if (mode == 16627) { /* write */
        if (!(thisv.t == V_OBJ && thisv.u.o)) return v_undef();
        Obj *rl = thisv.u.o;
        char *s = argc > 0 ? modx_value_text(vm, argv[0]) : xstrdup("");
        Value tv = get_property(vm, thisv, "terminal");
        if (tv.t == V_BOOL && tv.u.b) mrdl_term_process(vm, rl, s);
        else mrdl_normal_process(vm, rl, s);
        free(s);
        return v_undef();
    }
    if (mode == 16628) { /* clearLine method */
        if (thisv.t == V_OBJ && thisv.u.o) {
            mrdl_write(vm, thisv.u.o, "\x1b[2K\r");
            mrdl_set_line(vm, thisv.u.o, "");
            mrdl_cursor_set(vm, thisv.u.o, 0);
        }
        return v_undef();
    }
    if (mode == 16629) { /* getCursorPos */
        Obj *o = obj_new(OBJ_OBJECT);
        int col = (thisv.t == V_OBJ && thisv.u.o) ? mrdl_cursor_get(vm, thisv.u.o) : 0;
        obj_set(o, "rows", v_num(0)); obj_set(o, "cols", v_num(col));
        return v_obj(o);
    }
    if (mode == 16630) { /* columns getter */
        if (thisv.t == V_OBJ && thisv.u.o) {
            Value out = get_property(vm, thisv, "output");
            if (out.t == V_OBJ && out.u.o) {
                Value c = get_property(vm, out, "columns");
                if (!vm_stopped(vm) && c.t == V_NUM) return c;
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            }
        }
        return v_num(INFINITY);
    }
    if (mode >= 16631 && mode < 16632) return v_undef();
    if (mode == 16632) return mrdl_data_handler(vm, fn, argc, argv);
    if (mode == 16633) return mrdl_end_handler(vm, fn, argc, argv);
    if (mode == 16634 || mode == 16635 || mode == 16636) { /* iterator next/return/throw */
        Value rlv = modx_fn_data(vm, fn);
        if (rlv.t != V_OBJ || !rlv.u.o) { Obj *p = promise_new(vm); promise_settle(vm, p, 1, v_undef()); return v_obj(p); }
        Obj *rl = rlv.u.o;
        if (mode == 16636) {
            Obj *p = promise_new(vm);
            Value er = argc > 0 ? argv[0] : v_undef();
            if (er.t == V_UNDEF) { vm_throw_type(vm, "undefined is not an object"); return v_undef(); }
            promise_settle(vm, p, 2, er);
            return v_obj(p);
        }
        if (mode == 16635) {
            mrdl_close(vm, rl, 1);
            Obj *p = promise_new(vm); mrdl_make_result(vm, p, v_undef(), 1); return v_obj(p);
        }
        Obj *p = promise_new(vm);
        Value qv = get_property(vm, rlv, "\001rdl_queue");
        if (qv.t == V_OBJ && qv.u.o && qv.u.o->type == OBJ_ARRAY && qv.u.o->len > 0) {
            Value line = qv.u.o->items[0];
            for (int i = 1; i < qv.u.o->len; i++) qv.u.o->items[i - 1] = qv.u.o->items[i];
            qv.u.o->len--;
            mrdl_make_result(vm, p, line, 0);
            return v_obj(p);
        }
        Value cv = get_property(vm, rlv, "\001rdl_closed");
        if (cv.t == V_BOOL && cv.u.b) { mrdl_make_result(vm, p, v_undef(), 1); return v_obj(p); }
        Value wv = get_property(vm, rlv, "\001rdl_waiters");
        if (wv.t != V_OBJ || !wv.u.o) { mrdl_make_result(vm, p, v_undef(), 1); return v_obj(p); }
        array_push_raw(wv.u.o, v_obj(p));
        return v_obj(p);
    }
    if (mode == 16637) { /* Symbol.asyncIterator */
        Obj *it = obj_new(OBJ_OBJECT);
        if (thisv.t != V_OBJ || !thisv.u.o) return v_obj(it);
        Value rlv = thisv;
        obj_set(it, "next", mrdl_fn_data(vm, "next", 16634, 0, rlv));
        obj_set(it, "return", mrdl_fn_data(vm, "return", 16635, 0, rlv));
        obj_set(it, "throw", mrdl_fn_data(vm, "throw", 16636, 1, rlv));
        return v_obj(it);
    }
    if (mode == 16640 || mode == 16641) return v_undef();
    if (mode >= 16650 && mode < 16656) { /* promises Readline class methods */
        if (mode == 16653) { /* commit -> promise */
            Obj *p = promise_new(vm); promise_settle(vm, p, 1, v_undef()); return v_obj(p);
        }
        Value out = (thisv.t == V_OBJ && thisv.u.o) ? get_property(vm, thisv, "\001rdl_output") : v_undef();
        if (mode == 16654) { /* rollback */
            if (out.t == V_OBJ && out.u.o) mrdl_stream_write_result(vm, out, "", v_undef());
            return thisv;
        }
        Value args[4]; int n = 0;
        args[n++] = out;
        for (int i = 0; i < argc && n < 4; i++) args[n++] = argv[i];
        if (mode == 16650) mrdl_cursorTo(vm, n, args);
        else if (mode == 16651) mrdl_moveCursor(vm, n, args);
        else if (mode == 16652) mrdl_clearLine(vm, n, args);
        return thisv;
    }
    if (mode == 16655) { return thisv; /* clearScreenDown in Readline */ }
    if (mode == 16660) return mrdl_kp_handler(vm, fn, argc, argv);
    return v_undef();
}
/* ---------------------------------------------------------------- module setup */
static void mrdl_add_symbol_alias(Obj *proto, const char *key, Value fv) {
    /* engine represents well-known symbols by "Symbol.<US>name" keys */
    obj_define_data(proto, key, fv, 1, 0, 1);
}
static Value mrdl_make_module(VM *vm, int promises) {
    const char *done_key = promises ? "\001rdl_mod_rp" : "\001rdl_mod_r";
    Value cached = mdmn_gget(vm, done_key);
    if (cached.t == V_OBJ && cached.u.o) return cached;
    /* Build shared hierarchy once */
    Obj *l1 = mrdl_proto_of(vm, "\001rdl_l1");
    if (!l1) {
        Obj *ee = modmore_events_proto(vm);
        Obj *l2 = obj_new(OBJ_OBJECT); l2->proto = ee; l1 = obj_new(OBJ_OBJECT); l1->proto = l2;
        Obj *l0 = obj_new(OBJ_OBJECT); l0->proto = l1;
        Obj *r0 = obj_new(OBJ_OBJECT); r0->proto = l1;
        mrdl_set_proto_cache(vm, "\001rdl_l1", v_obj(l1));
        mrdl_set_proto_cache(vm, "\001rdl_l2", v_obj(l2));
        mrdl_set_proto_cache(vm, "\001rdl_l0", v_obj(l0));
        mrdl_set_proto_cache(vm, "\001rdl_r0", v_obj(r0));
        /* Interface constructor (rl) */
        Value rlif = mrdl_fn(vm, "Interface", 16600, 4);
        Value rpif = mrdl_fn(vm, "Interface", 16601, 0);
        Value rlp_rl = mrdl_fn(vm, "Readline", 16602, 1);
        mrdl_set_proto_cache(vm, "\001rdl_ctor_r", rlif);
        mrdl_set_proto_cache(vm, "\001rdl_ctor_rp", rpif);
        mrdl_set_proto_cache(vm, "\001rdl_ctor_readline", rlp_rl);
        Value ic = mrdl_fn(vm, "InterfaceConstructor", 16631, 4);
        Value icp = v_obj(l2);
        obj_define_data(ic.u.o, "prototype", icp, 1, 0, 1);
        mrdl_def(l2, "constructor", ic);
        mrdl_def(l1, "constructor", rpif);
        /* L1 public methods (order matches Node) */
        Value colget = mrdl_fn(vm, "get columns", 16630, 0);
        obj_define_accessor(l1, "columns", colget, v_undef());
        if (obj_find_prop(l1, "columns")) obj_find_prop(l1, "columns")->enumerable = 0;
        mrdl_def(l1, "setPrompt", mrdl_fn(vm, "setPrompt", 16621, 1));
        mrdl_def(l1, "getPrompt", mrdl_fn(vm, "getPrompt", 16622, 0));
        mrdl_def(l1, "prompt", mrdl_fn(vm, "prompt", 16623, 1));
        mrdl_def(l1, "close", mrdl_fn(vm, "close", 16624, 0));
        mrdl_def(l1, "pause", mrdl_fn(vm, "pause", 16625, 0));
        mrdl_def(l1, "resume", mrdl_fn(vm, "resume", 16626, 0));
        mrdl_def(l1, "write", mrdl_fn(vm, "write", 16627, 2));
        mrdl_def(l1, "clearLine", mrdl_fn(vm, "clearLine", 16628, 0));
        mrdl_def(l1, "getCursorPos", mrdl_fn(vm, "getCursorPos", 16629, 0));
        mrdl_add_symbol_alias(l1, "Symbol.\037asyncIterator", mrdl_fn(vm, "[Symbol.asyncIterator]", 16637, 0));
        /* L0 internal methods (string-named subset, non-enumerable) */
        mrdl_def(l0, "constructor", rlif);
        {
            Value qfn = mrdl_fn(vm, "question", 16620, 3);
            obj_define_data(l0, "question", qfn, 1, 1, 1);
        }
        const char *undefs[] = {"_decoder","_line_buffer","_oldPrompt","_previousKey","_prompt","_questionCallback","_sawKeyPress","_sawReturnAt",NULL};
        for (int i = 0; undefs[i]; i++) obj_define_data(l0, undefs[i], v_undef(), 1, 0, 1);
        struct { const char *n; const char *fn; int len; } ints[] = {
            {"_setRawMode","[_setRawMode]",1},{"_onLine","[_onLine]",1},{"_writeToOutput","[_writeToOutput]",1},{"_addHistory","[_addHistory]",0},{"_refreshLine","[_refreshLine]",0},
            {"_normalWrite","[_normalWrite]",1},{"_insertString","[_insertString]",1},{"_tabComplete","",1},{"_wordLeft","[_wordLeft]",0},{"_wordRight","[_wordRight]",0},
            {"_deleteLeft","[_deleteLeft]",0},{"_deleteRight","[_deleteRight]",0},{"_deleteWordLeft","[_deleteWordLeft]",0},{"_deleteWordRight","[_deleteWordRight]",0},
            {"_deleteLineLeft","[_deleteLineLeft]",0},{"_deleteLineRight","[_deleteLineRight]",0},{"_line","[_line]",0},{"_historyNext","[_historyNext]",0},{"_historyPrev","[_historyPrev]",0},
            {"_getDisplayPos","[_getDisplayPos]",1},{"_getCursorPos","getCursorPos",0},{"_moveCursor","[_moveCursor]",1},{"_ttyWrite","[_ttyWrite]",2},{NULL,NULL,0}};
        for (int i = 0; ints[i].n; i++) {
            Value ifn = mrdl_fn(vm, ints[i].fn, 16631, ints[i].len);
            obj_define_data(l0, ints[i].n, ifn, 1, 1, 1);
        }
        /* Promises Interface proto R0 */
        mrdl_def(r0, "constructor", rpif);
        mrdl_def(r0, "question", mrdl_fn(vm, "question", 16620, 1));
        /* Promises Readline class prototype */
        Obj *rlp = obj_new(OBJ_OBJECT); rlp->proto = vm->object_proto;
        mrdl_set_proto_cache(vm, "\001rdl_rlp", v_obj(rlp));
        mrdl_def(rlp, "constructor", rlp_rl);
        mrdl_def(rlp, "cursorTo", mrdl_fn(vm, "cursorTo", 16650, 1));
        mrdl_def(rlp, "moveCursor", mrdl_fn(vm, "moveCursor", 16651, 2));
        mrdl_def(rlp, "clearLine", mrdl_fn(vm, "clearLine", 16652, 1));
        mrdl_def(rlp, "clearScreenDown", mrdl_fn(vm, "clearScreenDown", 16655, 0));
        mrdl_def(rlp, "commit", mrdl_fn(vm, "commit", 16653, 0));
        mrdl_def(rlp, "rollback", mrdl_fn(vm, "rollback", 16654, 0));
        obj_define_data(rlif.u.o, "prototype", v_obj(l0), 1, 0, 1);
        obj_define_data(rpif.u.o, "prototype", v_obj(r0), 1, 0, 1);
        obj_define_data(rlp_rl.u.o, "prototype", v_obj(rlp), 1, 0, 1);
    }
    Obj *rlp = mrdl_proto_of(vm, "\001rdl_rlp");
    (void)rlp;
    Value rlif = mdmn_gget(vm, "\001rdl_ctor_r");
    Value rpif = mdmn_gget(vm, "\001rdl_ctor_rp");
    Value rlp_rl = mdmn_gget(vm, "\001rdl_ctor_readline");
    if (promises) {
        Obj *m = obj_new(OBJ_OBJECT); if (vm->object_proto) m->proto = vm->object_proto;
        obj_set(m, "Interface", rpif);
        obj_set(m, "Readline", rlp_rl);
        Value ci = mrdl_fn(vm, "createInterface", 16604, 4);
        obj_set(m, "createInterface", ci);
        mdmn_gset(vm, done_key, v_obj(m));
        return v_obj(m);
    }
    Obj *m = obj_new(OBJ_OBJECT); if (vm->object_proto) m->proto = vm->object_proto;
    obj_set(m, "Interface", rlif);
    obj_set(m, "clearLine", mrdl_fn(vm, "clearLine", 16607, 3));
    obj_set(m, "clearScreenDown", mrdl_fn(vm, "clearScreenDown", 16608, 2));
    obj_set(m, "createInterface", mrdl_fn(vm, "createInterface", 16603, 4));
    obj_set(m, "cursorTo", mrdl_fn(vm, "cursorTo", 16605, 4));
    obj_set(m, "emitKeypressEvents", mrdl_fn(vm, "emitKeypressEvents", 16609, 1));
    obj_set(m, "moveCursor", mrdl_fn(vm, "moveCursor", 16606, 4));
    /* promises namespace; built then assigned last so Object.keys order matches Node */
    Value rp = mod_node_builtin_exports(vm, "readline/promises");
    obj_set(m, "promises", rp);
    mdmn_gset(vm, done_key, v_obj(m));
    return v_obj(m);
}
