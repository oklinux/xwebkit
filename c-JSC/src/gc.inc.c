/* GC: object, environment and V_STR string registries + precise VM/object graph
 * marking + conservative C-stack scanning. Collection is requested from JS via
 * gc() and runs at a top-level statement safe point, or from the explicit debug
 * report. Dead objects, environments and strings are unlinked and freed. */
#define GC_HANDLE_MAX 4096
static Value gc_handles[GC_HANDLE_MAX];
static int gc_handle_count = 0;
static int gc_push_handle(Value v) {
    if (gc_handle_count >= GC_HANDLE_MAX) return gc_handle_count;
    gc_handles[gc_handle_count] = v;
    return gc_handle_count++;
}
static void gc_pop_handles(int mark) {
    if (mark >= 0 && mark < gc_handle_count) gc_handle_count = mark;
}
static void gc_mark_obj(Obj *o);
static void gc_mark_env(Env *e);
static void gc_mark_gen_state(void *state);
static GcStr **gc_str_set = NULL;
static size_t gc_str_set_mask = 0;
static void gc_str_set_build(void) {
    size_t cap = 16;
    while (cap < (gc_string_count + 1) * 2) cap <<= 1;
    gc_str_set = xmalloc(sizeof(GcStr *) * cap);
    memset(gc_str_set, 0, sizeof(GcStr *) * cap);
    gc_str_set_mask = cap - 1;
    for (GcStr *n = gc_strings; n; n = n->gc_next) {
        uintptr_t k = (uintptr_t)n->s;
        size_t h = (size_t)((k >> 3) * 2654435761u) & gc_str_set_mask;
        while (gc_str_set[h]) h = (h + 1) & gc_str_set_mask;
        gc_str_set[h] = n;
    }
}
static GcStr *gc_str_set_lookup(const void *p) {
    if (!gc_str_set || !p) return NULL;
    uintptr_t k = (uintptr_t)p;
    size_t h = (size_t)((k >> 3) * 2654435761u) & gc_str_set_mask;
    while (gc_str_set[h]) {
        if ((const void *)gc_str_set[h]->s == p) return gc_str_set[h];
        h = (h + 1) & gc_str_set_mask;
    }
    return NULL;
}
static void gc_mark_str(char *s) {
    GcStr *n = gc_str_set_lookup(s);
    if (n) n->mark = 1;
}
static void gc_mark_value(Value v) {
    if (v.t == V_OBJ && v.u.o) gc_mark_obj(v.u.o);
    else if (v.t == V_STR && v.u.s) gc_mark_str(v.u.s);
}
static void gc_mark_env(Env *e) {
    for (; e && !e->gc_mark; e = e->parent) {
        e->gc_mark = 1;
        for (Binding *b = e->vars; b; b = b->next) {
            gc_mark_value(b->val);
            if (b->is_live) gc_mark_value(b->live_ns);
        }
        for (int ui = 0; ui < e->using_count; ui++) {
            gc_mark_value(e->using_res[ui].val);
            gc_mark_value(e->using_res[ui].method);
        }
        if (e->with_obj) gc_mark_obj(e->with_obj);
    }
}
static void gc_mark_promise_data(PromiseData *pd) {
    if (!pd) return;
    gc_mark_value(pd->value);
    for (PromiseHandler *h = pd->handlers; h; h = h->next) {
        gc_mark_value(h->onFulfilled); gc_mark_value(h->onRejected);
        gc_mark_value(h->cap_resolve); gc_mark_value(h->cap_reject);
        gc_mark_obj(h->result);
    }
}
static void gc_mark_obj(Obj *o) {
    if (!o || o->gc_mark) return;
    o->gc_mark = 1;
    gc_mark_obj(o->proto);
    if (o->has_boxed_prim) gc_mark_value(o->boxed_prim);
    for (Prop *p = o->props; p; p = p->next) {
        gc_mark_value(p->val); gc_mark_value(p->getter); gc_mark_value(p->setter);
    }
    for (PrivSlot *ps = o->priv_slots; ps; ps = ps->next) {
        gc_mark_value(ps->val); gc_mark_value(ps->getter); gc_mark_value(ps->setter);
    }
    for (int i = 0; i < o->len; i++) gc_mark_value(o->items[i]);
    if (o->closure) gc_mark_env(o->closure);
    gc_mark_obj(o->super_ctor); gc_mark_obj(o->home_super); gc_mark_obj(o->home_object);
    gc_mark_obj(o->bound_fn); gc_mark_value(o->bound_this);
    for (int i = 0; i < o->bound_argc; i++) gc_mark_value(o->bound_args[i]);
    if (!(o->is_weak && (o->type == OBJ_MAP || o->type == OBJ_SET))) {
        for (int i = 0; i < o->entry_count; i++) { gc_mark_value(o->keys[i]); gc_mark_value(o->vals[i]); }
    }
    if (o->is_finreg) {
        gc_mark_value(o->fin_cleanup_cb);
        for (FinRegCell *c = o->fin_cells; c; c = c->next) gc_mark_value(c->held);
    }
    gc_mark_obj(o->promise_owner); gc_mark_obj(o->promise_guard); gc_mark_value(o->promise_pass_value);
    gc_mark_value(o->promise_cap_resolve); gc_mark_value(o->promise_cap_reject);
    gc_mark_value(o->promise_finally_cb); gc_mark_value(o->promise_finally_ctor);
    gc_mark_promise_data(o->promise_data);
    if (o->agg) {
        gc_mark_obj(o->agg->result); gc_mark_obj(o->agg->values);
        gc_mark_value(o->agg->cap_resolve); gc_mark_value(o->agg->cap_reject);
    }
    gc_mark_obj(o->proxy_target); gc_mark_obj(o->proxy_handler); gc_mark_obj(o->proxy_revoke_target);
    gc_mark_obj(o->ta_buffer);
    gc_mark_obj(o->dv_buffer);
    gc_mark_obj(o->dataset_owner);
    gc_mark_obj(o->attr_owner);
    gc_mark_obj(o->attr_cache);
    gc_mark_obj(o->wasm_exn_tag);
    for (int i = 0; i < o->wasm_exn_count; i++) gc_mark_value(o->wasm_exn_values[i]);
    gc_mark_obj(o->wasm_mem_buf);
    gc_mark_obj(o->wasm_table_elems);
    gc_mark_value(o->wasm_global_value);
    gc_mark_obj(o->wasm_mod_imports); gc_mark_obj(o->wasm_mod_exports); gc_mark_obj(o->wasm_mod_custom);
    gc_mark_obj(o->wasm_inst_module); gc_mark_obj(o->wasm_inst_exports);
    gc_mark_obj(o->wasm_inst_memory);
    for (uint32_t wi = 0; wi < o->wasm_inst_nmems; wi++) gc_mark_obj(o->wasm_inst_mems[wi]);
    for (uint32_t wt = 0; wt < o->wasm_inst_ntables; wt++) gc_mark_obj(o->wasm_inst_tables[wt]);
    gc_mark_obj(o->wasm_inst_globals);
    gc_mark_obj(o->wasm_inst_table);
    gc_mark_obj(o->wasm_inst_funcs);
    gc_mark_obj(o->wasm_inst_tags);
    gc_mark_obj(o->wasm_func_inst);
    gc_mark_value(o->iter_source);
    gc_mark_value(o->iter_next_method);
    gc_mark_value(o->helper_fn);
    gc_mark_value(o->helper_inner);
    gc_mark_value(o->helper_inner_next);
    gc_mark_value(o->helper_items);
    if (o->global_env) gc_mark_env(o->global_env);
    if (o->arg_env) gc_mark_env(o->arg_env);
    if (o->gen_state) gc_mark_gen_state(o->gen_state);
}
static void gc_mark_extra_roots(void);
static void gc_mark_roots(VM *vm) {
    if (!vm) return;
    gc_mark_extra_roots();
    gc_mark_env(vm->global); gc_mark_obj(vm->global_object);
    for (int ei = 0; ei < XE_IDX_COUNT; ei++) {
        gc_mark_obj(vm->intrinsic_error_ctors[ei]);
        gc_mark_obj(vm->intrinsic_error_protos[ei]);
    }
    gc_mark_obj(vm->module_cache); gc_mark_obj(vm->current_module);
    gc_mark_obj(vm->array_proto); gc_mark_obj(vm->ta_proto); gc_mark_obj(vm->ta_ctor); for (int ti = 1; ti < 13; ti++) { gc_mark_obj(vm->ta_protos[ti]); gc_mark_obj(vm->ta_ctors[ti]); } for (int ci = 1; ci < 4; ci++) gc_mark_obj(vm->coll_protos[ci]);
    gc_mark_obj(vm->blob_proto); gc_mark_obj(vm->file_proto); gc_mark_obj(vm->filereader_proto);
    gc_mark_obj(vm->intl_nf_proto); gc_mark_obj(vm->intl_dtf_proto); gc_mark_obj(vm->intl_coll_proto); gc_mark_obj(vm->intl_pr_proto); gc_mark_obj(vm->intl_lf_proto); gc_mark_obj(vm->intl_dn_proto); gc_mark_obj(vm->intl_rtf_proto); gc_mark_obj(vm->intl_seg_proto); gc_mark_obj(vm->intl_segments_proto); gc_mark_obj(vm->intl_segiter_proto); gc_mark_obj(vm->intl_locale_proto); gc_mark_obj(vm->intl_durfmt_proto);
    gc_mark_obj(vm->formdata_proto); gc_mark_obj(vm->headers_proto); gc_mark_obj(vm->usp_proto);
    gc_mark_obj(vm->url_proto); gc_mark_obj(vm->textencoder_proto); gc_mark_obj(vm->textdecoder_proto);
    gc_mark_obj(vm->crypto_proto); gc_mark_obj(vm->subtle_proto); gc_mark_obj(vm->cryptokey_proto);
    gc_mark_obj(vm->dom_exception_proto); gc_mark_obj(vm->count_qs_proto); gc_mark_obj(vm->byte_qs_proto);
    gc_mark_obj(vm->disposable_stack_proto); gc_mark_obj(vm->async_disposable_stack_proto); gc_mark_obj(vm->event_target_proto); gc_mark_obj(vm->event_proto); gc_mark_obj(vm->custom_event_proto); gc_mark_obj(vm->abort_signal_proto); gc_mark_obj(vm->abort_controller_proto); gc_mark_obj(vm->iterator_proto); gc_mark_obj(vm->iterator_ctor); gc_mark_obj(vm->async_iterator_proto); gc_mark_obj(vm->async_iterator_ctor); gc_mark_obj(vm->async_wrap_iter_proto); gc_mark_obj(vm->async_iterator_helper_proto); gc_mark_obj(vm->formdata_iter_proto); gc_mark_obj(vm->headers_iter_proto); gc_mark_obj(vm->usp_iter_proto); gc_mark_obj(vm->wrap_iter_proto); gc_mark_obj(vm->iterator_helper_proto); gc_mark_obj(vm->map_iter_proto); gc_mark_obj(vm->set_iter_proto); gc_mark_obj(vm->array_iter_proto); gc_mark_obj(vm->string_iter_proto); gc_mark_obj(vm->css_rule_proto); gc_mark_obj(vm->css_style_rule_proto); gc_mark_obj(vm->css_rule_list_proto); gc_mark_obj(vm->css_style_sheet_proto); gc_mark_obj(vm->css_style_decl_proto); gc_mark_obj(vm->node_proto); gc_mark_obj(vm->element_proto); gc_mark_obj(vm->html_proto); gc_mark_obj(vm->text_proto); gc_mark_obj(vm->comment_proto); gc_mark_obj(vm->document_proto); gc_mark_obj(vm->htmldoc_proto); gc_mark_obj(vm->fragment_proto); gc_mark_obj(vm->shadow_proto); gc_mark_obj(vm->character_data_proto); gc_mark_obj(vm->attr_proto); gc_mark_obj(vm->doctype_proto); gc_mark_obj(vm->pi_proto); gc_mark_obj(vm->cdata_proto); gc_mark_obj(vm->xmldoc_proto); gc_mark_obj(vm->svgdoc_proto); gc_mark_obj(vm->svg_proto); gc_mark_obj(vm->mathml_proto); gc_mark_obj(vm->function_proto);
    gc_mark_obj(vm->map_proto); gc_mark_obj(vm->set_proto);
    gc_mark_obj(vm->weakmap_proto); gc_mark_obj(vm->weakset_proto); gc_mark_obj(vm->weakref_proto); gc_mark_obj(vm->finreg_proto);
    gc_mark_obj(vm->regexp_proto); gc_mark_obj(vm->regexp_ctor); gc_mark_obj(vm->regexp_iter_proto); gc_mark_obj(vm->date_proto);
    gc_mark_obj(vm->promise_proto); gc_mark_obj(vm->symbol_registry); gc_mark_obj(vm->symbol_identities); gc_mark_obj(vm->symbol_proto); gc_mark_obj(vm->bigint_proto); gc_mark_obj(vm->wasm_ref_pool);
    gc_mark_obj(vm->string_proto); gc_mark_obj(vm->number_proto);
    gc_mark_obj(vm->boolean_proto); gc_mark_obj(vm->object_proto); gc_mark_obj(vm->generator_proto);
    gc_mark_obj(vm->generator_function_proto); gc_mark_obj(vm->generator_function_ctor);
    gc_mark_obj(vm->async_function_proto); gc_mark_obj(vm->async_function_ctor);
    gc_mark_obj(vm->async_generator_proto); gc_mark_obj(vm->async_generator_function_proto); gc_mark_obj(vm->async_generator_function_ctor);
    gc_mark_value(vm->ret); gc_mark_value(vm->thrown); gc_mark_obj(vm->active_native); gc_mark_value(vm->active_new_target);
    for (int ci = 0; ci < vm->call_depth && ci < 1001; ci++) gc_mark_obj(vm->call_objs[ci]);
    if (vm->cur_gen) gc_mark_gen_state(vm->cur_gen);
    for (int i = 0; i < gc_handle_count; i++) gc_mark_value(gc_handles[i]);
    for (FinCleanup *fc = vm->fin_cleanups; fc; fc = fc->next) { gc_mark_value(fc->callback); gc_mark_value(fc->held); }
    for (Microtask *m = vm->microtasks; m < vm->microtasks + vm->microtask_count; m++) {
        gc_mark_obj(m->promise); gc_mark_value(m->onFulfilled); gc_mark_value(m->onRejected);
        gc_mark_obj(m->result); gc_mark_value(m->value);
        gc_mark_value(m->cap_resolve); gc_mark_value(m->cap_reject);
        gc_mark_value(m->thenable); gc_mark_value(m->then_fn);
    }
    for (int i = 0; i < vm->task_count; i++) {
        gc_mark_value(vm->tasks[i].fn);
        for (int j = 0; j < vm->tasks[i].argc; j++) gc_mark_value(vm->tasks[i].argv[j]);
    }
    for (int i = 0; i < vm->cleared_count; i++) (void)vm->cleared_ids[i];
}
static void gc_clear_marks(void) {
    for (Obj *o = gc_objects; o; o = o->gc_next) o->gc_mark = 0;
    for (Env *e = gc_envs; e; e = e->gc_next) e->gc_mark = 0;
    for (GcStr *n = gc_strings; n; n = n->gc_next) n->mark = 0;
}
static size_t gc_live_object_count(void) {
    size_t n = 0;
    for (Obj *o = gc_objects; o; o = o->gc_next) if (o->gc_mark) n++;
    return n;
}
static void *gc_stack_base = NULL;
#if defined(__SANITIZE_ADDRESS__)
__attribute__((no_sanitize_address))
#endif
static void gc_set_stack_base(void *p) {
    (void)p;
    uintptr_t marker = 0;
    gc_stack_base = (void *)&marker;
}
static Obj **gc_obj_set = NULL;
static size_t gc_obj_set_mask = 0;
static Env **gc_env_set = NULL;
static size_t gc_env_set_mask = 0;
static void gc_env_set_build(void) {
    size_t cap = 16;
    while (cap < (gc_env_count + 1) * 2) cap <<= 1;
    gc_env_set = xmalloc(sizeof(Env *) * cap);
    memset(gc_env_set, 0, sizeof(Env *) * cap);
    gc_env_set_mask = cap - 1;
    for (Env *e = gc_envs; e; e = e->gc_next) {
        uintptr_t k = (uintptr_t)e;
        size_t h = (size_t)((k >> 3) * 2654435761u) & gc_env_set_mask;
        while (gc_env_set[h]) h = (h + 1) & gc_env_set_mask;
        gc_env_set[h] = e;
    }
}
static Env *gc_env_set_lookup(void *p) {
    if (!gc_env_set) return NULL;
    uintptr_t k = (uintptr_t)p;
    size_t h = (size_t)((k >> 3) * 2654435761u) & gc_env_set_mask;
    while (gc_env_set[h]) {
        if ((void *)gc_env_set[h] == p) return gc_env_set[h];
        h = (h + 1) & gc_env_set_mask;
    }
    return NULL;
}
static void gc_free_gen_state(void *state);
static void gc_free_props(Prop *p) {
    while (p) { Prop *nx = p->next; free(p->key); free(p); p = nx; }
}
static void gc_free_obj(Obj *o) {
    if (!o) return;
    gc_free_props(o->props);
    { PrivSlot *ps = o->priv_slots; while (ps) { PrivSlot *nx = ps->next; free(ps->key); free(ps); ps = nx; } }
    free(o->items);
    free(o->present);
    free(o->name);
    free(o->source_text);
    free(o->symbol_key);
    free(o->rawjson_text);
    free(o->keys); free(o->vals); free(o->entry_seq);
    free(o->bound_args);
    free(o->regex_pattern); free(o->regex_flags);
    free(o->blob_data); free(o->blob_type); free(o->blob_name);
    if (o->wasm_tag_types) { for (int i = 0; i < o->wasm_tag_count; i++) free(o->wasm_tag_types[i]); free(o->wasm_tag_types); }
    free(o->wasm_exn_values);
    free(o->wasm_global_type);
    if (o->wasm_comp) { wasm_comp_free(o->wasm_comp); o->wasm_comp = NULL; }
    if (o->regex_prog) { rx_free((RxProg *)o->regex_prog); o->regex_prog = NULL; }
    o->regex_compiled = 0;
    if (o->promise_data) {
        PromiseHandler *h = o->promise_data->handlers;
        while (h) { PromiseHandler *nx = h->next; free(h); h = nx; }
        free(o->promise_data);
    }
    if (o->agg_owner) free(o->agg);
    free(o->arg_map);
    if (o->fin_cells) {
        FinRegCell *c = o->fin_cells;
        while (c) { FinRegCell *nx = c->next; free(c); c = nx; }
    }
    if (o->gen_state) gc_free_gen_state(o->gen_state);
    free(o);
}
static void gc_sweep_envs(void) {
    Env **pp = &gc_envs;
    while (*pp) {
        Env *e = *pp;
        if (e->gc_mark) { e->gc_mark = 0; pp = &e->gc_next; }
        else {
            *pp = e->gc_next;
            Binding *b = e->vars;
            while (b) { Binding *nx = b->next; free(b->name); free(b); b = nx; }
            free(e);
            gc_env_count--;
        }
    }
}
static size_t gc_sweep(void) {
    size_t freed = 0;
    Obj **pp = &gc_objects;
    while (*pp) {
        Obj *o = *pp;
        if (o->gc_mark) { o->gc_mark = 0; pp = &o->gc_next; }
        else { *pp = o->gc_next; gc_free_obj(o); gc_object_count--; freed++; }
    }
    return freed;
}
static void gc_obj_set_build(void) {
    size_t cap = 16;
    while (cap < (gc_object_count + 1) * 2) cap <<= 1;
    gc_obj_set = xmalloc(sizeof(Obj *) * cap);
    memset(gc_obj_set, 0, sizeof(Obj *) * cap);
    gc_obj_set_mask = cap - 1;
    for (Obj *o = gc_objects; o; o = o->gc_next) {
        uintptr_t k = (uintptr_t)o;
        size_t h = (size_t)((k >> 3) * 2654435761u) & gc_obj_set_mask;
        while (gc_obj_set[h]) h = (h + 1) & gc_obj_set_mask;
        gc_obj_set[h] = o;
    }
}
static Obj *gc_obj_set_lookup(void *p) {
    uintptr_t k = (uintptr_t)p;
    size_t h = (size_t)((k >> 3) * 2654435761u) & gc_obj_set_mask;
    while (gc_obj_set[h]) {
        if ((void *)gc_obj_set[h] == p) return gc_obj_set[h];
        h = (h + 1) & gc_obj_set_mask;
    }
    return NULL;
}
#if defined(__SANITIZE_ADDRESS__)
__attribute__((no_sanitize_address))
#endif
static void gc_scan_memory(const void *mem, size_t bytes) {
    if (!mem || !bytes) return;
    if (!gc_obj_set) gc_obj_set_build();
    if (!gc_env_set) gc_env_set_build();
    uintptr_t lo = (uintptr_t)mem;
    uintptr_t hi = lo + bytes;
    lo = (lo + sizeof(void *) - 1) & ~(uintptr_t)(sizeof(void *) - 1);
    for (uintptr_t a = lo; a + sizeof(void *) <= hi; a += sizeof(void *)) {
        void *cand = *(void **)a;
        if (!cand) continue;
        Obj *o = gc_obj_set_lookup(cand);
        if (o) { gc_mark_obj(o); continue; }
        Env *e = gc_env_set_lookup(cand);
        if (e) { gc_mark_env(e); continue; }
        GcStr *n = gc_str_set_lookup(cand);
        if (n) n->mark = 1;
    }
}
static void gc_scan_stack(void *cur) {
    if (!gc_stack_base) return;
    uintptr_t lo = (uintptr_t)cur, hi = (uintptr_t)gc_stack_base;
    if (lo > hi) { uintptr_t t = lo; lo = hi; hi = t; }
    gc_scan_memory((const void *)lo, (size_t)(hi - lo));
}
#if defined(__SANITIZE_ADDRESS__)
__attribute__((no_sanitize_address))
#endif
static void gc_scan_current_stack(void) {
    uintptr_t marker = 0;
    gc_scan_stack(&marker);
}
/* WeakMap values are ephemerons: mark a value only when its object key is
 * already reachable from ordinary roots or another marked ephemeron value. */
static int gc_mark_weakmap_ephemerons(void) {
    int changed = 0;
    for (Obj *o = gc_objects; o; o = o->gc_next) {
        if (!o->gc_mark || !o->is_weak || o->type != OBJ_MAP) continue;
        for (int i = 0; i < o->entry_count; i++) {
            Value k = o->keys[i];
            if (k.t != V_OBJ || !k.u.o || !k.u.o->gc_mark) continue;
            Value val = o->vals[i];
            if (val.t == V_OBJ && val.u.o && !val.u.o->gc_mark) {
                gc_mark_obj(val.u.o);
                changed = 1;
            } else if (val.t == V_STR && val.u.s) {
                gc_mark_str(val.u.s);
            }
        }
    }
    return changed;
}
static void gc_prune_weak_ephemera(VM *vm) {
    for (Obj *o = gc_objects; o; o = o->gc_next) {
        if (!o->gc_mark) continue;
        if (o->weak_ref_target && !o->weak_ref_target->gc_mark) o->weak_ref_target = NULL;
        if (o->is_finreg) {
            FinRegCell **cp = &o->fin_cells;
            while (*cp) {
                FinRegCell *cell = *cp;
                if (cell->target && cell->target->gc_mark) {
                    if (cell->token && !cell->token->gc_mark) cell->token = NULL;
                    cp = &cell->next;
                    continue;
                }
                *cp = cell->next;
                FinCleanup *fc = xmalloc(sizeof(FinCleanup));
                fc->callback = o->fin_cleanup_cb;
                fc->held = cell->held;
                fc->next = NULL;
                if (!vm->fin_cleanups) vm->fin_cleanups = fc;
                else vm->fin_cleanups_tail->next = fc;
                vm->fin_cleanups_tail = fc;
                gc_mark_value(fc->callback);
                gc_mark_value(fc->held);
                free(cell);
            }
        }
        if (!o->is_weak || (o->type != OBJ_MAP && o->type != OBJ_SET)) continue;
        int w = 0;
        for (int i = 0; i < o->entry_count; i++) {
            Value k = o->keys[i];
            if (k.t != V_OBJ || !k.u.o || !k.u.o->gc_mark) continue;
            if (w != i) {
                o->keys[w] = o->keys[i];
                o->vals[w] = o->vals[i];
                o->entry_seq[w] = o->entry_seq[i];
            }
            w++;
        }
        o->entry_count = w;
    }
}
static size_t gc_sweep_strings(void) {
    size_t freed = 0;
    GcStr **pp = &gc_strings;
    while (*pp) {
        GcStr *n = *pp;
        if (n->mark) { n->mark = 0; pp = &n->gc_next; }
        else { *pp = n->gc_next; free(n->s); free(n); gc_string_count--; freed++; }
    }
    return freed;
}
static size_t gc_live_string_count(void) {
    size_t n = 0;
    for (GcStr *s = gc_strings; s; s = s->gc_next) if (s->mark) n++;
    return n;
}
static void gc_debug_report(VM *vm) {
    gc_clear_marks();
    gc_str_set_build();
    gc_mark_roots(vm);
    gc_scan_current_stack();
    while (gc_mark_weakmap_ephemerons()) {}
    fprintf(stderr, "gc: objects=%zu reachable=%zu strings=%zu reachable_strings=%zu handles=%d\n", gc_object_count, gc_live_object_count(), gc_string_count, gc_live_string_count(), gc_handle_count);
    free(gc_obj_set); gc_obj_set = NULL; gc_obj_set_mask = 0;
    free(gc_str_set); gc_str_set = NULL; gc_str_set_mask = 0;
}

static size_t gc_collect(VM *vm) {
    if (!vm) return 0;
    gc_clear_marks();
    gc_str_set_build();
    gc_mark_roots(vm);
    gc_scan_current_stack();
    while (gc_mark_weakmap_ephemerons()) {}
    free(gc_obj_set); gc_obj_set = NULL; gc_obj_set_mask = 0;
    free(gc_env_set); gc_env_set = NULL; gc_env_set_mask = 0;
    gc_prune_weak_ephemera(vm);
    free(gc_str_set); gc_str_set = NULL; gc_str_set_mask = 0;
    gc_sweep_envs();
    size_t freed = gc_sweep();
    size_t sfreed = gc_sweep_strings();
    vm->gc_collected_last = freed;
    vm->gc_collected_total += freed;
    vm->gc_strings_last = sfreed;
    vm->gc_strings_total += sfreed;
    vm->gc_requested = 0;
    vm->gc_threshold = gc_object_count + gc_string_count + gc_env_count + (vm->gc_threshold_growth ? vm->gc_threshold_growth : 8192);
    return freed;
}

static void gc_safe_point(VM *vm) {
    if (!vm || vm_stopped(vm)) return;
    size_t live = gc_object_count + gc_string_count + gc_env_count;
    if (vm->gc_requested || live > vm->gc_threshold) gc_collect(vm);
}
