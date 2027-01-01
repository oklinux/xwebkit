/* c-JSC node:vm extras: exact module/Script shape, cached-data proto,
 * Script option handling and sourceURL/sourceMapURL own props. */

static Obj *mve2_finalize_vm_module(VM *vm, Obj *m) {
    Value scriptv = get_property(vm, v_obj(m), "Script");
    Value createContext = get_property(vm, v_obj(m), "createContext");
    Value createScript = get_property(vm, v_obj(m), "createScript");
    Value runInContext = get_property(vm, v_obj(m), "runInContext");
    Value runInNewContext = get_property(vm, v_obj(m), "runInNewContext");
    Value runInThisContext = get_property(vm, v_obj(m), "runInThisContext");
    Value isContext = get_property(vm, v_obj(m), "isContext");
    Value compileFunction = get_property(vm, v_obj(m), "compileFunction");
    Value measureMemory = get_property(vm, v_obj(m), "measureMemory");
    Value constants = get_property(vm, v_obj(m), "constants");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return m; }
    /* reorder module exports */
    while (m->props) {
        Prop *nx = m->props->next;
        free(m->props->key); free(m->props);
        m->props = nx;
    }
    struct { const char *k; Value v; } order[] = {
        {"Script", scriptv}, {"createContext", createContext}, {"createScript", createScript},
        {"runInContext", runInContext}, {"runInNewContext", runInNewContext},
        {"runInThisContext", runInThisContext}, {"isContext", isContext},
        {"compileFunction", compileFunction}, {"measureMemory", measureMemory}, {"constants", constants}
    };
    for (int i = 0; i < 10; i++) obj_set(m, order[i].k, order[i].v);
    struct { Value v; const char *n; int len; } fns[] = {
        {scriptv, "Script", 1}, {createContext, "createContext", 0}, {createScript, "createScript", 2},
        {runInContext, "runInContext", 3}, {runInNewContext, "runInNewContext", 3},
        {runInThisContext, "runInThisContext", 2}, {isContext, "isContext", 1},
        {compileFunction, "compileFunction", 2}, {measureMemory, "measureMemory", 0}
    };
    for (int i = 0; i < 9; i++)
        if (fns[i].v.t == V_OBJ && fns[i].v.u.o) mte2_rebuild_fn_meta(fns[i].v.u.o, fns[i].n, fns[i].len);
    /* Script prototype chain: Script.prototype -> ContextifyScript.prototype with createCachedData */
    if (scriptv.t == V_OBJ && scriptv.u.o) {
        Obj *ctor = scriptv.u.o;
        Value pv = get_property(vm, scriptv, "prototype");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
        if (pv.t == V_OBJ && pv.u.o) {
            Obj *sp = pv.u.o;
            Value rtic = get_property(vm, v_obj(sp), "runInThisContext");
            Value ric = get_property(vm, v_obj(sp), "runInContext");
            Value rinc = get_property(vm, v_obj(sp), "runInNewContext");
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            while (sp->props) {
                Prop *nx = sp->props->next;
                free(sp->props->key); free(sp->props);
                sp->props = nx;
            }
            obj_set(sp, "constructor", scriptv);
            obj_set(sp, "runInThisContext", rtic);
            obj_set(sp, "runInContext", ric);
            obj_set(sp, "runInNewContext", rinc);
            struct { Value v; const char *n; int len; } pm[] = {
                {rtic, "runInThisContext", 1}, {ric, "runInContext", 2}, {rinc, "runInNewContext", 2}
            };
            for (int i = 0; i < 3; i++)
                if (pm[i].v.t == V_OBJ && pm[i].v.u.o) mte2_rebuild_fn_meta(pm[i].v.u.o, pm[i].n, pm[i].len);
            Obj *base = obj_new(OBJ_OBJECT);
            if (vm->object_proto) base->proto = vm->object_proto;
            Value rcc = modx_fn(vm, "runInContext", 12620, v_undef()); mte2_rebuild_fn_meta(rcc.u.o, "runInContext", 2);
            Value ccd = modx_fn(vm, "createCachedData", 12620, v_undef()); mte2_rebuild_fn_meta(ccd.u.o, "createCachedData", 0);
            obj_set(base, "createCachedData", ccd);
            obj_set(base, "runInContext", rcc);
            obj_set(base, "constructor", scriptv);
            sp->proto = base;
            mte2_rebuild_fn_meta(ctor, "Script", 1);
            /* ensure own ctor props order length,name,prototype */
            Prop *lp = obj_find_prop(ctor, "length");
            Prop *np = obj_find_prop(ctor, "name");
            Prop *pp = obj_find_prop(ctor, "prototype");
            /* leave native order (already length,name,prototype) */
            (void)lp; (void)np; (void)pp;
        }
    }
    /* constants: real symbols with Node descriptions */
    if (constants.t == V_OBJ && constants.u.o) {
        Obj *c3 = constants.u.o;
        Obj *s1 = obj_new(OBJ_SYMBOL);
        s1->name = xstrdup("Symbol(vm_context_no_contextify)");
        s1->symbol_key = xstrdup("vm_context_no_contextify");
        s1->proto = vm->symbol_proto; s1->symbol_has_desc = 1;
        Obj *s2 = obj_new(OBJ_SYMBOL);
        s2->name = xstrdup("Symbol(USE_MAIN_CONTEXT_DEFAULT_LOADER)");
        s2->symbol_key = xstrdup("vm_use_main_context_default_loader");
        s2->proto = vm->symbol_proto; s2->symbol_has_desc = 1;
        while (c3->props) {
            Prop *nx = c3->props->next;
            free(c3->props->key); free(c3->props);
            c3->props = nx;
        }
        obj_set(c3, "USE_MAIN_CONTEXT_DEFAULT_LOADER", v_obj(s2));
        obj_set(c3, "DONT_CONTEXTIFY", v_obj(s1));
    }
    return m;
}
static Value mve2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)mode; (void)name; (void)fn;
    if (thisv.t == V_OBJ && thisv.u.o) {
        Value cd = get_property(vm, thisv, "\001cached_rejected");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        if (!strcmp(name, "cachedDataRejected")) return cd.t == V_UNDEF ? v_undef() : cd;
        if (!strcmp(name, "createCachedData")) {
            return modmore_native(vm, thisv, argc, argv, 12620, "createCachedData", fn);
        }
    }
    return v_undef();
}
