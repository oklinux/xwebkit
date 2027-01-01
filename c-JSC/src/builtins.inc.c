static void init_error_proto_meta(Obj *p, const char *name) {
    obj_define_data(p, "name", v_str(name), 1, 0, 1);
    obj_define_data(p, "message", v_str(""), 1, 0, 1);
}
static void init_builtin_ctor_meta(Obj *c, const char *name, int length) {
    obj_define_data(c, "length", v_num((double)length), 0, 0, 1);
    obj_define_data(c, "name", v_str(name), 0, 0, 1);
}
static void builtins_reorder_own(Obj *o, const char *const *order, int n) {
    if (!o) return;
    Prop *head = NULL, **tail = &head;
    for (int i = 0; i < n; i++) {
        Prop **pp = &o->props;
        while (*pp) {
            if (!strcmp((*pp)->key, order[i])) {
                Prop *p = *pp;
                *pp = p->next;
                p->next = NULL;
                *tail = p;
                tail = &p->next;
                break;
            }
            pp = &(*pp)->next;
        }
    }
    *tail = o->props;
    o->props = head;
}
static void init_error_ctor_link(VM *vm, Obj *ctor, Obj *proto, int slot) {
    obj_set(ctor, "prototype", v_obj(proto));
    Prop *pp = obj_find_prop(ctor, "prototype");
    if (pp) { pp->writable = 0; pp->enumerable = 0; pp->configurable = 0; }
    if (slot >= 0 && slot < XE_IDX_COUNT) {
        vm->intrinsic_error_ctors[slot] = ctor;
        vm->intrinsic_error_protos[slot] = proto;
    }
}
static void init_builtins(VM *vm) {
    Env *g = vm->global;
    vm->object_proto = obj_new(OBJ_OBJECT);
    vm->boolean_proto = obj_new(OBJ_OBJECT);
    vm->boolean_proto->proto = vm->object_proto;
    obj_set_boxed_prim(vm->boolean_proto, v_bool(0));
    vm->function_proto = obj_new(OBJ_NATIVE);
    vm->array_proto = obj_new(OBJ_ARRAY);
    vm->map_proto = obj_new(OBJ_OBJECT);
    vm->set_proto = obj_new(OBJ_OBJECT);
    vm->weakmap_proto = obj_new(OBJ_OBJECT);
    vm->weakset_proto = obj_new(OBJ_OBJECT);
    vm->weakref_proto = obj_new(OBJ_OBJECT);
    vm->finreg_proto = obj_new(OBJ_OBJECT);
    vm->regexp_proto = obj_new(OBJ_OBJECT);
    vm->regexp_proto->proto = vm->object_proto;
    vm->date_proto = obj_new(OBJ_OBJECT);
    vm->date_proto->proto = vm->object_proto;
    vm->promise_proto = obj_new(OBJ_OBJECT);
    vm->promise_proto->proto = vm->object_proto;
    vm->array_proto->proto = vm->object_proto;
    vm->function_proto->proto = vm->object_proto;
    vm->function_proto->native_id = B_WIN_NOOP;
    vm->function_proto->name = xstrdup("");
    vm->function_proto->not_ctor = 1;
    { Prop *lp = NULL; obj_set(vm->function_proto, "length", v_num(0)); lp = obj_find_prop(vm->function_proto, "length"); if (lp) { lp->writable = 0; lp->enumerable = 0; lp->configurable = 1; } }
    { Prop *np = NULL; obj_set(vm->function_proto, "name", v_str("")); np = obj_find_prop(vm->function_proto, "name"); if (np) { np->writable = 0; np->enumerable = 0; np->configurable = 1; } }
    define_function_caller_poison(vm->function_proto);
    def_native(vm->function_proto, "call", B_FUNC_CALL);
    def_native(vm->function_proto, "apply", B_FUNC_APPLY);
    def_native(vm->function_proto, "bind", B_FUNC_BIND);
    def_native(vm->function_proto, "toString", B_FUNC_TOSTRING);
    { Value hasinst = make_native_value(B_FUNC_HASINSTANCE, "[Symbol.hasInstance]"); obj_define_data(vm->function_proto, "Symbol.\037hasInstance", hasinst, 0, 0, 0); }
    vm->map_proto->proto = vm->object_proto;
    vm->set_proto->proto = vm->object_proto;
    vm->weakmap_proto->proto = vm->object_proto;
    vm->weakset_proto->proto = vm->object_proto;
    vm->weakref_proto->proto = vm->object_proto;
    vm->finreg_proto->proto = vm->object_proto;
    def_native(vm->array_proto, "push", B_ARRAY_PUSH);
    def_native(vm->array_proto, "pop", B_ARRAY_POP);
    def_native(vm->array_proto, "join", B_ARRAY_JOIN);
    def_native(vm->array_proto, "toLocaleString", B_ARRAY_TOLOCALESTRING);
    def_native(vm->array_proto, "toString", B_ARRAY_TOSTRING);
    def_native(vm->array_proto, "slice", B_ARRAY_SLICE);
    def_native(vm->array_proto, "indexOf", B_ARRAY_INDEXOF);
    def_native(vm->array_proto, "forEach", B_ARRAY_FOREACH);
    def_native(vm->array_proto, "map", B_ARRAY_MAP);
    def_native(vm->array_proto, "reduce", B_ARRAY_REDUCE);
    def_native(vm->array_proto, "unshift", B_ARRAY_UNSHIFT);
    def_native(vm->array_proto, "shift", B_ARRAY_SHIFT);
    def_native(vm->array_proto, "filter", B_ARRAY_FILTER);
    def_native(vm->array_proto, "some", B_ARRAY_SOME);
    def_native(vm->array_proto, "every", B_ARRAY_EVERY);
    def_native(vm->array_proto, "find", B_ARRAY_FIND);
    def_native(vm->array_proto, "reverse", B_ARRAY_REVERSE);
    def_native(vm->array_proto, "concat", B_ARRAY_CONCAT);
    def_native(vm->array_proto, "includes", B_ARRAY_INCLUDES);
    def_native(vm->array_proto, "lastIndexOf", B_ARRAY_LASTINDEXOF);
    def_native(vm->array_proto, "sort", B_ARRAY_SORT);
    def_native(vm->array_proto, "findIndex", B_ARRAY_FINDINDEX);
    def_native(vm->array_proto, "flat", B_ARRAY_FLAT);
    def_native(vm->array_proto, "flatMap", B_ARRAY_FLATMAP);
    def_native(vm->array_proto, "fill", B_ARRAY_FILL);
    def_native(vm->array_proto, "at", B_ARRAY_AT);
    def_native(vm->map_proto, "entries", B_MAP_ITER);
    def_native(vm->map_proto, "keys", B_MAP_ITER);
    def_native(vm->map_proto, "values", B_MAP_ITER);
    def_native(vm->set_proto, "entries", B_SET_ENTRIES);
    obj_define_accessor(vm->set_proto, "size", make_native_value(B_SET_SIZE_GET, "get size"), v_undef());
    { Prop *sp = obj_find_prop(vm->set_proto, "size"); if (sp) { sp->writable = 0; sp->enumerable = 0; sp->configurable = 1; } }
    def_native(vm->set_proto, "keys", B_SET_ITER);
    def_native(vm->set_proto, "values", B_SET_ITER);
    def_native(vm->map_proto, "Symbol.\037iterator", B_MAP_ITER);
    def_native(vm->set_proto, "Symbol.\037iterator", B_SET_ITER);
    def_native(vm->array_proto, "keys", B_ARRAY_KEYS);
    def_native(vm->array_proto, "entries", B_ARRAY_ENTRIES);
    def_native(vm->array_proto, "splice", B_ARRAY_SPLICE);
    def_native(vm->array_proto, "reduceRight", B_ARRAY_REDUCE_RIGHT);
    def_native(vm->array_proto, "copyWithin", B_ARRAY_COPYWITHIN);
    def_native(vm->array_proto, "with", B_ARRAY_WITH);
    def_native(vm->array_proto, "toReversed", B_ARRAY_TOREVERSED);
    def_native(vm->array_proto, "toSorted", B_ARRAY_TOSORTED);
    def_native(vm->array_proto, "toSpliced", B_ARRAY_TOSPLICED);
    def_native(vm->array_proto, "findLast", B_ARRAY_FINDLAST);
    def_native(vm->array_proto, "findLastIndex", B_ARRAY_FINDLASTINDEX);
    def_native(vm->array_proto, "next", B_ITER_NEXT);
    { Value av = make_native_value(B_ARRAY_VALUES, "values"); obj_set(vm->array_proto, "values", av); obj_set(vm->array_proto, "Symbol.\037iterator", av); { Prop *vp = obj_find_prop(vm->array_proto, "values"); if (vp) vp->enumerable = 0; } }
    { Obj *us = obj_new(OBJ_OBJECT); const char *uk[] = {"at","copyWithin","entries","fill","find","findIndex","findLast","findLastIndex","flat","flatMap","includes","keys","toReversed","toSorted","toSpliced","values",NULL}; for (int i = 0; uk[i]; i++) obj_set(us, uk[i], v_bool(1)); obj_set(vm->array_proto, "Symbol.\037unscopables", v_obj(us)); }

    vm->string_proto = obj_new(OBJ_OBJECT);
    obj_set_boxed_prim(vm->string_proto, v_str(""));
    def_native(vm->string_proto, "charAt", B_STRING_CHARAT);
    def_native(vm->string_proto, "charCodeAt", B_STRING_CHARCODEAT);
    def_native(vm->string_proto, "indexOf", B_STRING_INDEXOF);
    def_native(vm->string_proto, "lastIndexOf", B_STRING_LASTINDEXOF);
    def_native(vm->string_proto, "localeCompare", B_STRING_LOCALE);
    def_native(vm->string_proto, "substring", B_STRING_SUBSTRING);
    def_native(vm->string_proto, "substr", B_STRING_SUBSTR);
    def_native(vm->string_proto, "slice", B_STRING_SLICE);
    def_native(vm->string_proto, "split", B_STRING_SPLIT);
    def_native(vm->string_proto, "toUpperCase", B_STRING_TOUPPER);
    def_native(vm->string_proto, "toString", B_STRING_TOSTRING);
    def_native(vm->string_proto, "valueOf", B_STRING_VALUEOF);
    def_native(vm->string_proto, "toLowerCase", B_STRING_TOLOWER);
    def_native(vm->string_proto, "toLocaleLowerCase", B_STRING_TOLOCALELOWER);
    def_native(vm->string_proto, "toLocaleUpperCase", B_STRING_TOLOCALEUPPER);
    def_native(vm->string_proto, "trim", B_STRING_TRIM);
    def_native(vm->string_proto, "startsWith", B_STRING_STARTSWITH);
    def_native(vm->string_proto, "endsWith", B_STRING_ENDSWITH);
    def_native(vm->string_proto, "replace", B_STRING_REPLACE);
    def_native(vm->string_proto, "includes", B_STRING_INCLUDES);
    def_native(vm->string_proto, "concat", B_STRING_CONCAT);
    def_native(vm->string_proto, "repeat", B_STRING_REPEAT);
    def_native(vm->string_proto, "match", B_STRING_MATCH);
    def_native(vm->string_proto, "padStart", B_STRING_PADSTART);
    def_native(vm->string_proto, "localeCompare", B_STRING_LOCALECOMPARE);
    def_native(vm->string_proto, "normalize", B_STRING_NORMALIZE);
    def_native(vm->string_proto, "matchAll", B_STRING_MATCHALL);
    def_native(vm->string_proto, "isWellFormed", B_STRING_ISWELLFORMED);
    def_native(vm->string_proto, "toWellFormed", B_STRING_TOWELLFORMED);
    { Value fv = obj_get(vm->string_proto, "isWellFormed"); if (fv.t == V_OBJ && fv.u.o) fv.u.o->not_ctor = 1; }
    { Value fv = obj_get(vm->string_proto, "toWellFormed"); if (fv.t == V_OBJ && fv.u.o) fv.u.o->not_ctor = 1; }
    obj_set(vm->string_proto, "Symbol.\037iterator", make_native_value(B_ARRAY_ITER, "[Symbol.iterator]"));
    def_native(vm->string_proto, "padEnd", B_STRING_PADEND);
    def_native(vm->string_proto, "trimStart", B_STRING_TRIMSTART);
    def_native(vm->string_proto, "trimEnd", B_STRING_TRIMEND);
    def_native(vm->string_proto, "trimLeft", B_STRING_TRIMSTART);
    def_native(vm->string_proto, "trimRight", B_STRING_TRIMEND);
    def_native(vm->string_proto, "replaceAll", B_STRING_REPLACEALL);
    def_native(vm->string_proto, "at", B_STRING_AT);
    def_native(vm->string_proto, "codePointAt", B_STRING_CODEPOINTAT);
    def_native(vm->string_proto, "search", B_STRING_SEARCH);
    def_native(vm->string_proto, "anchor", B_STRING_ANCHOR);
    def_native(vm->string_proto, "big", B_STRING_BIG);
    def_native(vm->string_proto, "blink", B_STRING_BLINK);
    def_native(vm->string_proto, "bold", B_STRING_BOLD);
    def_native(vm->string_proto, "fixed", B_STRING_FIXED);
    def_native(vm->string_proto, "fontcolor", B_STRING_FONTCOLOR);
    def_native(vm->string_proto, "fontsize", B_STRING_FONTSIZE);
    def_native(vm->string_proto, "italics", B_STRING_ITALICS);
    def_native(vm->string_proto, "link", B_STRING_LINK);
    def_native(vm->string_proto, "small", B_STRING_SMALL);
    def_native(vm->string_proto, "strike", B_STRING_STRIKE);
    def_native(vm->string_proto, "sub", B_STRING_SUB);
    def_native(vm->string_proto, "sup", B_STRING_SUP);

    vm->number_proto = obj_new(OBJ_OBJECT);
    obj_set_boxed_prim(vm->number_proto, v_num(0));
    def_native(vm->map_proto, "set", B_MAP_SET);
    def_native(vm->map_proto, "get", B_MAP_GET);
    def_native(vm->map_proto, "getOrInsert", B_MAP_GETORINSERT);
    def_native(vm->map_proto, "getOrInsertComputed", B_MAP_GETORINSERTCOMPUTED);
    def_native(vm->map_proto, "has", B_MAP_HAS);
    def_native(vm->map_proto, "delete", B_MAP_DELETE);
    def_native(vm->map_proto, "clear", B_MAP_CLEAR);
    def_native(vm->map_proto, "forEach", B_MAP_FOREACH);
    def_native(vm->map_proto, "keys", B_MAP_KEYS);
    def_native(vm->map_proto, "values", B_MAP_VALUES);
    def_native(vm->map_proto, "entries", B_MAP_ENTRIES);
    obj_define_accessor(vm->map_proto, "size", make_native_value(B_MAP_SIZE_GET, "get size"), v_undef());
    { Prop *sp = obj_find_prop(vm->map_proto, "size"); if (sp) { sp->writable = 0; sp->enumerable = 0; sp->configurable = 1; } }

    def_native(vm->set_proto, "add", B_SET_ADD);
    def_native(vm->set_proto, "has", B_SET_HAS);
    def_native(vm->set_proto, "delete", B_SET_DELETE);
    def_native(vm->set_proto, "clear", B_SET_CLEAR);
    def_native(vm->set_proto, "forEach", B_SET_FOREACH);
    def_native(vm->set_proto, "values", B_SET_VALUES);
    def_native(vm->set_proto, "keys", B_SET_VALUES);
    def_native(vm->set_proto, "entries", B_SET_ENTRIES);
    def_native(vm->set_proto, "union", B_SET_UNION);
    def_native(vm->set_proto, "intersection", B_SET_INTERSECTION);
    def_native(vm->set_proto, "difference", B_SET_DIFFERENCE);
    def_native(vm->set_proto, "symmetricDifference", B_SET_SYMDIFF);
    def_native(vm->set_proto, "isSubsetOf", B_SET_ISSUBSET);
    def_native(vm->set_proto, "isSupersetOf", B_SET_ISSUPERSET);
    def_native(vm->set_proto, "isDisjointFrom", B_SET_ISDISJOINT);
    def_native(vm->set_proto, "keys", B_SET_VALUES);
    { Value ev = obj_get(vm->map_proto, "entries"); obj_set(vm->map_proto, "Symbol.\037iterator", ev); Prop *ip = obj_find_prop(vm->map_proto, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }
    { Value vv = obj_get(vm->set_proto, "values"); obj_set(vm->set_proto, "keys", vv); obj_set(vm->set_proto, "Symbol.\037iterator", vv); Prop *kp = obj_find_prop(vm->set_proto, "keys"); if (kp) kp->enumerable = 0; Prop *ip = obj_find_prop(vm->set_proto, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }

    obj_set(vm->map_proto, "Symbol.\037toStringTag", v_str("Map"));
    { Prop *mp = obj_find_prop(vm->map_proto, "Symbol.\037toStringTag"); if (mp) { mp->writable = 0; mp->enumerable = 0; mp->configurable = 1; } }
    obj_set(vm->set_proto, "Symbol.\037toStringTag", v_str("Set"));
    { Prop *sp = obj_find_prop(vm->set_proto, "Symbol.\037toStringTag"); if (sp) { sp->writable = 0; sp->enumerable = 0; sp->configurable = 1; } }

    obj_set(vm->weakmap_proto, "Symbol.\037toStringTag", v_str("WeakMap"));
    { Prop *wp = obj_find_prop(vm->weakmap_proto, "Symbol.\037toStringTag"); if (wp) { wp->writable = 0; wp->enumerable = 0; wp->configurable = 1; } }
    obj_set(vm->weakset_proto, "Symbol.\037toStringTag", v_str("WeakSet"));
    { Prop *wp = obj_find_prop(vm->weakset_proto, "Symbol.\037toStringTag"); if (wp) { wp->writable = 0; wp->enumerable = 0; wp->configurable = 1; } }
    def_native(vm->weakmap_proto, "set", B_WEAKMAP_SET);
    def_native(vm->weakmap_proto, "get", B_WEAKMAP_GET);
    def_native(vm->weakmap_proto, "getOrInsert", B_WEAKMAP_GETORINSERT);
    def_native(vm->weakmap_proto, "getOrInsertComputed", B_WEAKMAP_GETORINSERTCOMPUTED);
    def_native(vm->weakmap_proto, "has", B_WEAKMAP_HAS);
    def_native(vm->weakmap_proto, "delete", B_WEAKMAP_DELETE);
    def_native(vm->weakset_proto, "add", B_WEAKSET_ADD);
    def_native(vm->weakset_proto, "has", B_WEAKSET_HAS);
    def_native(vm->weakset_proto, "delete", B_WEAKSET_DELETE);
    def_native(vm->weakset_proto, "union", B_WEAKSET_UNION);
    def_native(vm->weakset_proto, "intersection", B_WEAKSET_INTERSECTION);
    def_native(vm->weakset_proto, "difference", B_WEAKSET_DIFFERENCE);
    def_native(vm->weakset_proto, "isSubsetOf", B_WEAKSET_ISSUBSET);
    def_native(vm->weakset_proto, "isSupersetOf", B_WEAKSET_ISSUPERSET);
    def_native(vm->weakset_proto, "isDisjointFrom", B_WEAKSET_ISDISJOINT);
    def_native(vm->weakref_proto, "deref", B_WEAKREF_DEREF);
    obj_set(vm->weakref_proto, "Symbol.\037toStringTag", v_str("WeakRef"));
    { Prop *wp = obj_find_prop(vm->weakref_proto, "Symbol.\037toStringTag"); if (wp) { wp->writable = 0; wp->enumerable = 0; wp->configurable = 1; } }
    def_native(vm->finreg_proto, "register", B_FINREG_REGISTER);
    def_native(vm->finreg_proto, "unregister", B_FINREG_UNREGISTER);
    obj_set(vm->finreg_proto, "Symbol.\037toStringTag", v_str("FinalizationRegistry"));
    { Prop *wp = obj_find_prop(vm->finreg_proto, "Symbol.\037toStringTag"); if (wp) { wp->writable = 0; wp->enumerable = 0; wp->configurable = 1; } }

    def_native(vm->promise_proto, "then", B_PROMISE_THEN);
    def_native(vm->promise_proto, "catch", B_PROMISE_CATCH);
    def_native(vm->promise_proto, "finally", B_PROMISE_FINALLY);
    obj_set(vm->promise_proto, "Symbol.\037toStringTag", v_str("Promise"));
    { Prop *ptp = obj_find_prop(vm->promise_proto, "Symbol.\037toStringTag"); if (ptp) { ptp->writable = 0; ptp->enumerable = 0; ptp->configurable = 1; } }
    def_native(vm->date_proto, "getTime", B_DATE_GETTIME); def_native(vm->date_proto, "toTemporalInstant", B_DATE_TEMPORAL);
    def_native(vm->date_proto, "valueOf", B_DATE_VALUEOF);
    def_native(vm->date_proto, "toISOString", B_DATE_ISO);
    def_native(vm->date_proto, "toJSON", B_DATE_TOJSON);
    def_native(vm->date_proto, "toString", B_DATE_TOSTRING);
    def_native(vm->date_proto, "Symbol.\037toPrimitive", B_DATE_TOPRIMITIVE);
    def_native(vm->date_proto, "getYear", B_DATE_GETYEAR);
    def_native(vm->date_proto, "setYear", B_DATE_SETYEAR);
    def_native(vm->date_proto, "toUTCString", B_DATE_UTCSTRING);
    def_native(vm->date_proto, "toGMTString", B_DATE_UTCSTRING);
    def_native(vm->date_proto, "toDateString", B_DATE_DATESTRING);
    def_native(vm->date_proto, "toTimeString", B_DATE_TIMESTRING);
    def_native(vm->date_proto, "toLocaleString", B_DATE_TOLOCALESTRING);
    def_native(vm->date_proto, "toLocaleDateString", B_DATE_TOLOCALEDATESTRING);
    def_native(vm->date_proto, "toLocaleTimeString", B_DATE_TOLOCALETIMESTRING);
    def_native(vm->date_proto, "getUTCFullYear", B_DATE_GETUTCFULLYEAR);
    def_native(vm->date_proto, "getUTCMonth", B_DATE_GETUTCMONTH);
    def_native(vm->date_proto, "getUTCDate", B_DATE_GETUTCDATE);
    def_native(vm->date_proto, "getUTCHours", B_DATE_GETUTCHOURS);
    def_native(vm->date_proto, "getUTCMinutes", B_DATE_GETUTCMINUTES);
    def_native(vm->date_proto, "getUTCSeconds", B_DATE_GETUTCSECONDS);
    def_native(vm->date_proto, "getUTCMilliseconds", B_DATE_GETUTCMILLISECONDS);
    def_native(vm->date_proto, "getFullYear", B_DATE_GETFULLYEAR);
    def_native(vm->date_proto, "getMonth", B_DATE_GETMONTH);
    def_native(vm->date_proto, "getDate", B_DATE_GETDATE);
    def_native(vm->date_proto, "getHours", B_DATE_GETHOURS);
    def_native(vm->date_proto, "getMinutes", B_DATE_GETMINUTES);
    def_native(vm->date_proto, "getSeconds", B_DATE_GETSECONDS);
    def_native(vm->date_proto, "getMilliseconds", B_DATE_GETMILLISECONDS);
    def_native(vm->date_proto, "getDay", B_DATE_GETDAY);
    def_native(vm->date_proto, "getUTCDay", B_DATE_GETUTCDAY);
    def_native(vm->date_proto, "getTimezoneOffset", B_DATE_GETTIMEZONE);
    def_native(vm->date_proto, "setTime", B_DATE_SETTIME);
    def_native(vm->date_proto, "setUTCMilliseconds", B_DATE_SETUTCMILLISECONDS);
    def_native(vm->date_proto, "setMilliseconds", B_DATE_SETMILLISECONDS);
    def_native(vm->date_proto, "setUTCSeconds", B_DATE_SETUTCSECONDS);
    def_native(vm->date_proto, "setSeconds", B_DATE_SETSECONDS);
    def_native(vm->date_proto, "setUTCMinutes", B_DATE_SETUTCMINUTES);
    def_native(vm->date_proto, "setMinutes", B_DATE_SETMINUTES);
    def_native(vm->date_proto, "setUTCHours", B_DATE_SETUTCHOURS);
    def_native(vm->date_proto, "setHours", B_DATE_SETHOURS);
    def_native(vm->date_proto, "setUTCDate", B_DATE_SETUTCDATE);
    def_native(vm->date_proto, "setDate", B_DATE_SETDATE);
    def_native(vm->date_proto, "setUTCMonth", B_DATE_SETUTCMONTH);
    def_native(vm->date_proto, "setMonth", B_DATE_SETMONTH);
    def_native(vm->date_proto, "setUTCFullYear", B_DATE_SETUTCFULLYEAR);
    def_native(vm->date_proto, "setFullYear", B_DATE_SETFULLYEAR);
    def_native(vm->date_proto, "setMonth", B_DATE_SETMONTH);
    def_native(vm->date_proto, "setDate", B_DATE_SETDATE);
    def_native(vm->date_proto, "setHours", B_DATE_SETHOURS);
    def_native(vm->date_proto, "setMinutes", B_DATE_SETMINUTES);
    def_native(vm->date_proto, "setSeconds", B_DATE_SETSECONDS);
    def_native(vm->date_proto, "setMilliseconds", B_DATE_SETMILLISECONDS);
    def_native(vm->date_proto, "setFullYear", B_DATE_SETFULLYEAR);

    def_native(vm->regexp_proto, "test", B_REGEXP_TEST);
    def_native(vm->regexp_proto, "exec", B_REGEXP_EXEC);
    def_native(vm->regexp_proto, "compile", B_REGEXP_COMPILE);
    def_native(vm->regexp_proto, "toString", B_REGEXP_TOSTRING);
    def_native(vm->regexp_proto, "Symbol.\037match", B_RE_MATCH);
    def_native(vm->regexp_proto, "Symbol.\037replace", B_RE_REPLACE);
    def_native(vm->regexp_proto, "Symbol.\037search", B_RE_SEARCH);
    def_native(vm->regexp_proto, "Symbol.\037split", B_RE_SPLIT);
    def_native(vm->regexp_proto, "Symbol.\037matchAll", B_RE_MATCHALL);
    obj_define_accessor(vm->regexp_proto, "source", make_native_value(B_RE_GET_SOURCE, "get source"), v_undef());
    obj_define_accessor(vm->regexp_proto, "flags", make_native_value(B_RE_GET_FLAGS, "get flags"), v_undef());
    obj_define_accessor(vm->regexp_proto, "global", make_native_value(B_RE_GET_GLOBAL, "get global"), v_undef());
    obj_define_accessor(vm->regexp_proto, "ignoreCase", make_native_value(B_RE_GET_ICASE, "get ignoreCase"), v_undef());
    obj_define_accessor(vm->regexp_proto, "multiline", make_native_value(B_RE_GET_MULTI, "get multiline"), v_undef());
    obj_define_accessor(vm->regexp_proto, "sticky", make_native_value(B_RE_GET_STICKY, "get sticky"), v_undef());
    obj_define_accessor(vm->regexp_proto, "unicode", make_native_value(B_RE_GET_UNICODE, "get unicode"), v_undef());
    obj_define_accessor(vm->regexp_proto, "dotAll", make_native_value(B_RE_GET_DOTALL, "get dotAll"), v_undef());
    obj_define_accessor(vm->regexp_proto, "hasIndices", make_native_value(B_RE_GET_HASINDICES, "get hasIndices"), v_undef());
    obj_define_accessor(vm->regexp_proto, "unicodeSets", make_native_value(B_RE_GET_USETS, "get unicodeSets"), v_undef());
    { const char *rn[] = {"source","flags","global","ignoreCase","multiline","sticky","unicode","dotAll","hasIndices","unicodeSets",NULL}; for (int ri = 0; rn[ri]; ri++) { Prop *rp = obj_find_prop(vm->regexp_proto, rn[ri]); if (rp) { rp->enumerable = 0; rp->configurable = 1; } } }

    def_native(vm->number_proto, "toFixed", B_NUMBER_TOFIXED);
    def_native(vm->number_proto, "toLocaleString", B_NUMBER_LOCALE);
    def_native(vm->number_proto, "toPrecision", B_NUMBER_TOPRECISION);
    def_native(vm->number_proto, "toExponential", B_NUMBER_TOEXPONENTIAL);
    def_native(vm->boolean_proto, "toString", B_BOOL_TOSTRING);
    def_native(vm->boolean_proto, "valueOf", B_BOOL_VALUEOF);
    def_native(vm->number_proto, "toString", B_NUMBER_TOSTRING);
    def_native(vm->number_proto, "valueOf", B_NUMBER_VALUEOF);

    def_native(vm->object_proto, "hasOwnProperty", B_OBJECT_HASOWN);
    def_native(vm->object_proto, "toString", B_OBJECT_TOSTRING);
    def_native(vm->object_proto, "valueOf", B_OBJECT_VALUEOF);
    def_native(vm->object_proto, "toLocaleString", B_OBJECT_TOLOCALESTRING);
    def_native(vm->object_proto, "propertyIsEnumerable", B_OBJECT_PROPENUM);
    def_native(vm->object_proto, "__defineGetter__", B_OBJECT_DEFGET);
    def_native(vm->object_proto, "__defineSetter__", B_OBJECT_DEFSET);
    def_native(vm->object_proto, "__lookupGetter__", B_OBJECT_LOOKUPGET);
    def_native(vm->object_proto, "__lookupSetter__", B_OBJECT_LOOKUPSET);
    def_native(vm->object_proto, "isPrototypeOf", B_OBJECT_ISPROTO);
    obj_define_accessor(vm->object_proto, "__proto__", make_native_value(B_OBJ_PROTO_GET, "get __proto__"), make_native_value(B_OBJ_PROTO_SET, "set __proto__"));
    { Prop *p = obj_find_prop(vm->object_proto, "__proto__"); if (p) p->enumerable = 0; }

    def_global_native(g, "print", B_PRINT);
    def_global_native(g, "gc", B_GC_COLLECT);
    def_global_native(g, "__gcStats", B_GC_STATS);
    def_global_native(g, "parseInt", B_PARSEINT);
    def_global_native(g, "parseFloat", B_PARSEFLOAT);
    def_global_native(g, "isNaN", B_ISNAN);
    def_global_native(g, "isFinite", B_ISFINITE);
    env_define(g, "undefined", v_undef());
    env_define(g, "NaN", v_num(NAN));
    env_define(g, "Infinity", v_num(INFINITY));

    Obj *console = obj_new(OBJ_OBJECT);
    def_native(console, "log", B_PRINT);
    def_native(console, "error", B_CONSOLE_ERROR);
    def_native(console, "warn", B_CONSOLE_WARN);
    def_native(console, "info", B_CONSOLE_INFO);
    def_native(console, "debug", B_CONSOLE_DEBUG);
    def_native(console, "assert", B_CONSOLE_ASSERT);
    def_native(console, "trace", B_CONSOLE_TRACE);
    def_native(console, "time", B_CONSOLE_TIME);
    def_native(console, "timeEnd", B_CONSOLE_TIMEEND); def_native(console, "dirxml", B_PRINT); def_native(console, "groupCollapsed", B_CONSOLE_TIME); def_native(console, "timeLog", B_CONSOLE_TIME); def_native(console, "countReset", B_DOM_NOOP); def_native(console, "profileEnd", B_DOM_NOOP); def_native(console, "context", B_DOM_NOOP); def_native(console, "createTask", B_DOM_NOOP);
    def_native(console, "count", B_CONSOLE_COUNT);
    def_native(console, "group", B_CONSOLE_GROUP);
    def_native(console, "groupEnd", B_CONSOLE_GROUPEND);
    def_native(console, "table", B_CONSOLE_TABLE); def_native(console, "clear", B_DOM_NOOP); def_native(console, "dir", B_CONSOLE_TABLE); def_native(console, "profile", B_DOM_NOOP); def_native(console, "profileEnd", B_DOM_NOOP);
    obj_set(console, "__timers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(console, "__counts", v_obj(obj_new(OBJ_OBJECT)));
    env_define(g, "console", v_obj(console));

    /* Constructors */
    Obj *obj_ctor = obj_new(OBJ_NATIVE); obj_ctor->native_id = B_OBJECT; obj_ctor->name = xstrdup("Object");
    def_native(obj_ctor, "keys", B_OBJECT_KEYS);
    def_native(obj_ctor, "assign", B_OBJECT_ASSIGN);
    def_native(obj_ctor, "create", B_OBJECT_CREATE);
    def_native(obj_ctor, "values", B_OBJECT_VALUES);
    def_native(obj_ctor, "entries", B_OBJECT_ENTRIES);
    def_native(obj_ctor, "getPrototypeOf", B_OBJECT_GETPROTO);
    def_native(obj_ctor, "setPrototypeOf", B_OBJECT_SETPROTO);
    def_native(obj_ctor, "groupBy", B_OBJECT_GROUPBY);
    def_native(obj_ctor, "getOwnPropertyDescriptors", B_OBJECT_GETOWNPROPDESCS);
    def_native(obj_ctor, "freeze", B_OBJECT_FREEZE);
    def_native(obj_ctor, "seal", B_OBJECT_SEAL);
    def_native(obj_ctor, "isSealed", B_OBJECT_ISSEALED);
    def_native(obj_ctor, "preventExtensions", B_OBJECT_PREVENTEXT);
    def_native(obj_ctor, "isExtensible", B_OBJECT_ISEXTENSIBLE);
    def_native(obj_ctor, "isFrozen", B_OBJECT_ISFROZEN);
    def_native(obj_ctor, "defineProperty", B_OBJECT_DEFINEPROP);
    def_native(obj_ctor, "defineProperties", B_OBJECT_DEFINEPROPS);
    def_native(obj_ctor, "getOwnPropertyDescriptor", B_OBJECT_GETOWNPROPDESC);
    def_native(obj_ctor, "getOwnPropertyNames", B_OBJECT_GETOWNPROPNAMES);
    def_native(obj_ctor, "getOwnPropertySymbols", B_OBJECT_GETOWNPROPSYMS);
    def_native(obj_ctor, "is", B_OBJECT_IS);
    def_native(obj_ctor, "hasOwn", B_OBJECT_HASOWN_STATIC);
    def_native(obj_ctor, "fromEntries", B_OBJECT_FROMENTRIES);
    obj_set(obj_ctor, "prototype", v_obj(vm->object_proto));
    env_define(g, "Object", v_obj(obj_ctor));

    Obj *arr_ctor = obj_new(OBJ_NATIVE); arr_ctor->native_id = B_ARRAY; arr_ctor->name = xstrdup("Array");
    def_native(arr_ctor, "isArray", B_ARRAY_ISARRAY);
    def_native(arr_ctor, "from", B_ARRAY_FROM);
    def_native(arr_ctor, "of", B_ARRAY_OF);
    def_native(arr_ctor, "groupBy", B_OBJECT_GROUPBY);
    def_native(arr_ctor, "fromAsync", B_ARRAY_FROMASYNC);
    obj_set(arr_ctor, "prototype", v_obj(vm->array_proto));
    obj_define_accessor(arr_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(arr_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    env_define(g, "Array", v_obj(arr_ctor));

    Obj *str_ctor = obj_new(OBJ_NATIVE); str_ctor->native_id = B_STRING; str_ctor->name = xstrdup("String");
    def_native(str_ctor, "raw", B_STRING_RAW);
    def_native(str_ctor, "fromCharCode", B_STRING_FROMCHAR);
    def_native(str_ctor, "fromCodePoint", B_STRING_FROMCODEPOINT);
    obj_set(str_ctor, "prototype", v_obj(vm->string_proto));
    env_define(g, "String", v_obj(str_ctor));
    Obj *big_ctor = obj_new(OBJ_NATIVE); big_ctor->native_id = B_BIGINT; big_ctor->name = xstrdup("BigInt"); big_ctor->not_ctor = 1;
    def_native(big_ctor, "asIntN", B_BIGINT_ASINTN);
    def_native(big_ctor, "asUintN", B_BIGINT_ASUINTN);
    Obj *big_proto = obj_new(OBJ_OBJECT);
    big_proto->proto = vm->object_proto;
    vm->bigint_proto = big_proto;
    def_native(big_proto, "toString", B_BIGINT_TOSTRING);
    def_native(big_proto, "toLocaleString", B_BIGINT_LOCALE);
    def_native(big_proto, "valueOf", B_BIGINT_VALUEOF);
    obj_set(big_proto, "Symbol.\037toStringTag", v_str("BigInt"));
    { Prop *btp = obj_find_prop(big_proto, "Symbol.\037toStringTag"); if (btp) { btp->writable = 0; btp->enumerable = 0; btp->configurable = 1; } }
    obj_set(big_ctor, "prototype", v_obj(big_proto));
    env_define(g, "BigInt", v_obj(big_ctor));
    Obj *num_ctor = obj_new(OBJ_NATIVE); num_ctor->native_id = B_NUMBER; num_ctor->name = xstrdup("Number");
    def_native(num_ctor, "isInteger", B_NUMBER_ISINTEGER);
    def_native(num_ctor, "isNaN", B_NUMBER_ISNAN);
    def_native(num_ctor, "isFinite", B_NUMBER_ISFINITE);
    def_native(num_ctor, "isSafeInteger", B_NUMBER_ISSAFEINTEGER);
    def_native(num_ctor, "parseInt", B_PARSEINT);
    def_native(num_ctor, "parseFloat", B_PARSEFLOAT);
    obj_set(num_ctor, "parseInt", env_get(g, "parseInt"));
    obj_set(num_ctor, "parseFloat", env_get(g, "parseFloat"));
    obj_set(num_ctor, "EPSILON", v_num(2.22044604925031308085e-16));
    obj_set(num_ctor, "MAX_SAFE_INTEGER", v_num(9007199254740991.0));
    obj_set(num_ctor, "MIN_SAFE_INTEGER", v_num(-9007199254740991.0));
    obj_set(num_ctor, "MAX_VALUE", v_num(1.7976931348623157e308));
    obj_set(num_ctor, "MIN_VALUE", v_num(5e-324));
    obj_set(num_ctor, "NaN", v_num(NAN));
    obj_set(num_ctor, "POSITIVE_INFINITY", v_num(INFINITY));
    obj_set(num_ctor, "NEGATIVE_INFINITY", v_num(-INFINITY));
    obj_set(num_ctor, "prototype", v_obj(vm->number_proto));
    env_define(g, "Number", v_obj(num_ctor));
    Obj *bool_ctor = obj_new(OBJ_NATIVE); bool_ctor->native_id = B_BOOLEAN; bool_ctor->name = xstrdup("Boolean");
    obj_set(bool_ctor, "prototype", v_obj(vm->boolean_proto));
    env_define(g, "Boolean", v_obj(bool_ctor));

    Obj *math = obj_new(OBJ_OBJECT);
    obj_set(math, "PI", v_num(3.14159265358979323846));
    obj_set(math, "E", v_num(2.71828182845904523536));
    obj_set(math, "LN2", v_num(0.69314718055994530942));
    obj_set(math, "LN10", v_num(2.30258509299404568402));
    obj_set(math, "LOG2E", v_num(1.44269504088896340736));
    obj_set(math, "LOG10E", v_num(0.43429448190325182765));
    obj_set(math, "SQRT2", v_num(1.41421356237309504880));
    obj_set(math, "SQRT1_2", v_num(0.70710678118654752440));
    obj_define_data(math, "Symbol.\037toStringTag", v_str("Math"), 0, 0, 1);
    def_native(math, "abs", B_MATH_ABS);
    def_native(math, "floor", B_MATH_FLOOR);
    def_native(math, "ceil", B_MATH_CEIL);
    def_native(math, "round", B_MATH_ROUND);
    def_native(math, "sqrt", B_MATH_SQRT);
    def_native(math, "pow", B_MATH_POW);
    def_native(math, "min", B_MATH_MIN);
    def_native(math, "max", B_MATH_MAX);
    def_native(math, "random", B_MATH_RANDOM);
    def_native(math, "trunc", B_MATH_TRUNC);
    def_native(math, "clamp", B_MATH_CLAMP);
    def_native(math, "f16round", B_MATH_F16);
    def_native(math, "sumPrecise", B_MATH_SUMPRECISE);
    def_native(math, "sign", B_MATH_SIGN);
    def_native(math, "log", B_MATH_LOG);
    def_native(math, "exp", B_MATH_EXP);
    def_native(math, "sin", B_MATH_SIN);
    def_native(math, "cos", B_MATH_COS);
    def_native(math, "tan", B_MATH_TAN);
    def_native(math, "cbrt", B_MATH_CBRT);
    def_native(math, "log2", B_MATH_LOG2);
    def_native(math, "log10", B_MATH_LOG10);
    def_native(math, "atan2", B_MATH_ATAN2);
    def_native(math, "asin", B_MATH_ASIN);
    def_native(math, "acos", B_MATH_ACOS);
    def_native(math, "atan", B_MATH_ATAN);
    def_native(math, "hypot", B_MATH_HYPOT);
    def_native(math, "expm1", B_MATH_EXPM1);
    def_native(math, "log1p", B_MATH_LOG1P);
    def_native(math, "sinh", B_MATH_SINH);
    def_native(math, "cosh", B_MATH_COSH);
    def_native(math, "tanh", B_MATH_TANH);
    def_native(math, "asinh", B_MATH_ASINH);
    def_native(math, "acosh", B_MATH_ACOSH);
    def_native(math, "atanh", B_MATH_ATANH);
    def_native(math, "imul", B_MATH_IMUL);
    def_native(math, "clz32", B_MATH_CLZ32);
    def_native(math, "fround", B_MATH_FROUND);
    env_define(g, "Math", v_obj(math));

    Obj *err_proto = obj_new(OBJ_OBJECT); err_proto->proto = vm->object_proto;
    Obj *err_ctor = obj_new(OBJ_NATIVE); err_ctor->native_id = B_ERROR; err_ctor->name = xstrdup("Error");
    init_builtin_ctor_meta(err_ctor, "Error", 1);
    init_error_ctor_link(vm, err_ctor, err_proto, XE_IDX_ERROR);
    obj_set(err_proto, "constructor", v_obj(err_ctor)); { Prop *cp = obj_find_prop(err_proto, "constructor"); if (cp) cp->enumerable = 0; }
    init_error_proto_meta(err_proto, "Error");
    def_native(err_proto, "toString", B_ERROR_TOSTRING);
    env_define(g, "Error", v_obj(err_ctor));
    def_native(err_ctor, "isError", B_ERROR_ISERROR);
    def_native(err_ctor, "captureStackTrace", B_ERROR_CAPTURE); obj_set(err_ctor, "prepareStackTrace", v_null()); obj_set(err_ctor, "stackTraceLimit", v_num(10));
    Obj *type_proto = obj_new(OBJ_OBJECT); type_proto->proto = err_proto;
    Obj *type_ctor = obj_new(OBJ_NATIVE); type_ctor->native_id = B_TYPEERROR; type_ctor->name = xstrdup("TypeError");
    init_builtin_ctor_meta(type_ctor, "TypeError", 1);
    init_error_ctor_link(vm, type_ctor, type_proto, XE_IDX_TYPEERROR);
    obj_set(type_proto, "constructor", v_obj(type_ctor)); { Prop *cp = obj_find_prop(type_proto, "constructor"); if (cp) cp->enumerable = 0; }
    init_error_proto_meta(type_proto, "TypeError");
    env_define(g, "TypeError", v_obj(type_ctor));
    Obj *range_proto = obj_new(OBJ_OBJECT); range_proto->proto = err_proto;
    Obj *range_ctor = obj_new(OBJ_NATIVE); range_ctor->native_id = B_RANGEERROR; range_ctor->name = xstrdup("RangeError");
    init_builtin_ctor_meta(range_ctor, "RangeError", 1);
    init_error_ctor_link(vm, range_ctor, range_proto, XE_IDX_RANGEERROR);
    obj_set(range_proto, "constructor", v_obj(range_ctor)); { Prop *cp = obj_find_prop(range_proto, "constructor"); if (cp) cp->enumerable = 0; }
    init_error_proto_meta(range_proto, "RangeError");
    env_define(g, "RangeError", v_obj(range_ctor));
    const char *ecn[] = {"SyntaxError","ReferenceError","EvalError","URIError"};
    int eci[] = {B_SYNTAXERROR,B_REFERENCEERROR,B_EVALERROR,B_URIERROR};
    for (int i = 0; i < 4; i++) {
        Obj *ep = obj_new(OBJ_OBJECT); ep->proto = err_proto;
        Obj *ec = obj_new(OBJ_NATIVE); ec->native_id = eci[i]; ec->name = xstrdup(ecn[i]);
        init_builtin_ctor_meta(ec, ecn[i], 1);
        int eslot = i == 0 ? XE_IDX_SYNTAXERROR : i == 1 ? XE_IDX_REFERENCEERROR : i == 2 ? XE_IDX_EVALERROR : XE_IDX_URIERROR;
        init_error_ctor_link(vm, ec, ep, eslot);
        obj_set(ep, "constructor", v_obj(ec)); { Prop *cp = obj_find_prop(ep, "constructor"); if (cp) cp->enumerable = 0; }
        init_error_proto_meta(ep, ecn[i]);
        env_define(g, ecn[i], v_obj(ec));
    }
    Obj *agg_proto = obj_new(OBJ_OBJECT); agg_proto->proto = err_proto;
    Obj *agg_ctor = obj_new(OBJ_NATIVE); agg_ctor->native_id = B_AGGREGATEERROR; agg_ctor->name = xstrdup("AggregateError");
    init_builtin_ctor_meta(agg_ctor, "AggregateError", 2);
    init_error_ctor_link(vm, agg_ctor, agg_proto, XE_IDX_AGGREGATEERROR);
    obj_set(agg_proto, "constructor", v_obj(agg_ctor)); { Prop *cp = obj_find_prop(agg_proto, "constructor"); if (cp) cp->enumerable = 0; }
    init_error_proto_meta(agg_proto, "AggregateError");
    env_define(g, "AggregateError", v_obj(agg_ctor));
    Obj *sup_proto = obj_new(OBJ_OBJECT); sup_proto->proto = err_proto;
    Obj *sup_ctor = obj_new(OBJ_NATIVE); sup_ctor->native_id = B_SUPPRESSEDERROR; sup_ctor->name = xstrdup("SuppressedError");
    init_builtin_ctor_meta(sup_ctor, "SuppressedError", 3);
    init_error_ctor_link(vm, sup_ctor, sup_proto, XE_IDX_SUPPRESSEDERROR);
    obj_set(sup_proto, "constructor", v_obj(sup_ctor));
    { Prop *cp = obj_find_prop(sup_proto, "constructor"); if (cp) cp->enumerable = 0; }
    init_error_proto_meta(sup_proto, "SuppressedError");
    env_define(g, "SuppressedError", v_obj(sup_ctor));
    def_global_native(g, "eval", B_EVAL);
    {
        Obj *fun_ctor = obj_new(OBJ_NATIVE); fun_ctor->native_id = B_FUNCTION_CTOR; fun_ctor->name = xstrdup("Function");
        env_define(g, "Function", v_obj(fun_ctor));
        obj_set(fun_ctor, "prototype", v_obj(vm->function_proto));
        Prop *pp = obj_find_prop(fun_ctor, "prototype"); if (pp) { pp->writable = 0; pp->enumerable = 0; pp->configurable = 0; }
        obj_set(vm->function_proto, "constructor", v_obj(fun_ctor));
        Prop *cp = obj_find_prop(vm->function_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; }
    }
    def_global_native(g, "setTimeout", B_SETTIMEOUT);
    def_global_native(g, "clearTimeout", B_CLEARTIMEOUT);
    def_global_native(g, "queueMicrotask", B_QUEUEMICROTASK);
    Obj *te_ctor = obj_new(OBJ_NATIVE);
    Obj *ev_ctor = obj_new(OBJ_NATIVE);
    Obj *reflect = obj_new(OBJ_OBJECT);
    Obj *ac_ctor = obj_new(OBJ_NATIVE); ac_ctor->native_id = B_ABORTCONTROLLER; ac_ctor->name = xstrdup("AbortController");
    env_define(g, "AbortController", v_obj(ac_ctor));
    Obj *as_ctor = obj_new(OBJ_NATIVE); as_ctor->native_id = B_ABORTSIGNAL; as_ctor->name = xstrdup("AbortSignal"); def_native(as_ctor, "timeout", B_ABORT_TIMEOUT); def_native(as_ctor, "abort", B_ABORT_STATIC); def_native(as_ctor, "any", B_ABORT_ANY);
    def_native(as_ctor, "abort", B_AS_ABORT);
    def_native(as_ctor, "any", B_AS_ANY);
    def_native(as_ctor, "timeout", B_AS_TIMEOUT);
    obj_set(as_ctor, "aborted", v_bool(0)); obj_set(as_ctor, "reason", v_null()); def_native(as_ctor, "throwIfAborted", B_DOM_NOOP);
    env_define(g, "AbortSignal", v_obj(as_ctor));
    Obj *sab_ctor = obj_new(OBJ_NATIVE); sab_ctor->native_id = B_SHAREDARRAYBUFFER; sab_ctor->name = xstrdup("SharedArrayBuffer");
    Obj *sab_proto = obj_new(OBJ_OBJECT);
    def_native(sab_proto, "slice", B_SAB_SLICE);
    def_native(sab_proto, "grow", B_SAB_GROW);
    obj_define_accessor(sab_proto, "byteLength", make_native_value(B_SAB_BYTELENGTH_GET, "get byteLength"), v_undef());
    obj_define_accessor(sab_proto, "maxByteLength", make_native_value(B_SAB_MAXBYTELENGTH_GET, "get maxByteLength"), v_undef());
    obj_define_accessor(sab_proto, "growable", make_native_value(B_SAB_GROWABLE_GET, "get growable"), v_undef());
    { const char *sks[] = {"byteLength","maxByteLength","growable",NULL}; for (int si = 0; sks[si]; si++) { Prop *sp = obj_find_prop(sab_proto, sks[si]); if (sp) { sp->enumerable = 0; sp->configurable = 1; } } }
    obj_set(sab_proto, "Symbol.\037toStringTag", v_str("SharedArrayBuffer"));
    { Prop *tp = obj_find_prop(sab_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(sab_proto, "constructor", v_obj(sab_ctor));
    { Prop *cp = obj_find_prop(sab_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(sab_ctor, "prototype", v_obj(sab_proto));
    obj_define_accessor(sab_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(sab_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    env_define(g, "SharedArrayBuffer", v_obj(sab_ctor));
    Obj *ab_ctor = obj_new(OBJ_NATIVE); ab_ctor->native_id = B_ARRAYBUFFER; ab_ctor->name = xstrdup("ArrayBuffer");
    Obj *ab_proto = obj_new(OBJ_OBJECT);
    def_native(ab_proto, "slice", B_AB_SLICE);
    def_native(ab_proto, "transfer", B_AB_TRANSFER);
    def_native(ab_proto, "transferToFixedLength", B_AB_TRANSFER_FIXED);
    def_native(ab_proto, "resize", B_AB_RESIZE);
    obj_define_accessor(ab_proto, "byteLength", make_native_value(B_AB_BYTELENGTH_GET, "get byteLength"), v_undef());
    obj_define_accessor(ab_proto, "maxByteLength", make_native_value(B_AB_MAXBYTELENGTH_GET, "get maxByteLength"), v_undef());
    obj_define_accessor(ab_proto, "resizable", make_native_value(B_AB_RESIZABLE_GET, "get resizable"), v_undef());
    obj_define_accessor(ab_proto, "detached", make_native_value(B_AB_DETACHED, "get detached"), v_undef());
    { const char *aks[] = {"byteLength","maxByteLength","resizable","detached",NULL}; for (int ai = 0; aks[ai]; ai++) { Prop *ap = obj_find_prop(ab_proto, aks[ai]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
    obj_set(ab_proto, "Symbol.\037toStringTag", v_str("ArrayBuffer"));
    { Prop *tp = obj_find_prop(ab_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(ab_proto, "constructor", v_obj(ab_ctor));
    { Prop *cp = obj_find_prop(ab_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(ab_ctor, "prototype", v_obj(ab_proto));
    def_native(ab_ctor, "isView", B_AB_ISVIEW);
    obj_define_accessor(ab_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(ab_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    env_define(g, "ArrayBuffer", v_obj(ab_ctor));
    Obj *dv_ctor = obj_new(OBJ_NATIVE); dv_ctor->native_id = B_DATAVIEW; dv_ctor->name = xstrdup("DataView");
    Obj *dv_proto = obj_new(OBJ_OBJECT);
    def_native(dv_proto, "getInt8", B_DV_GETI8);
    def_native(dv_proto, "getUint8", B_DV_GETU8);
    def_native(dv_proto, "getInt16", B_DV_GETI16);
    def_native(dv_proto, "getUint16", B_DV_GETU16);
    def_native(dv_proto, "getInt32", B_DV_GETI32);
    def_native(dv_proto, "getUint32", B_DV_GETU32);
    def_native(dv_proto, "getFloat32", B_DV_GETF32);
    def_native(dv_proto, "getFloat64", B_DV_GETF64);
    def_native(dv_proto, "getFloat16", B_DV_GETF16);
    def_native(dv_proto, "getBigInt64", B_DV_GETBIG64);
    def_native(dv_proto, "getBigUint64", B_DV_GETBIGU64);
    def_native(dv_proto, "setBigInt64", B_DV_SETBIG64);
    def_native(dv_proto, "setBigUint64", B_DV_SETBIGU64);
    def_native(dv_proto, "setInt8", B_DV_SETI8);
    def_native(dv_proto, "setUint8", B_DV_SETU8);
    def_native(dv_proto, "setInt16", B_DV_SETI16);
    def_native(dv_proto, "setUint16", B_DV_SETU16);
    def_native(dv_proto, "setInt32", B_DV_SETI32);
    def_native(dv_proto, "setUint32", B_DV_SETU32);
    def_native(dv_proto, "setFloat32", B_DV_SETF32);
    def_native(dv_proto, "setFloat64", B_DV_SETF64);
    def_native(dv_proto, "setFloat16", B_DV_SETF16);
    obj_define_accessor(dv_proto, "buffer", make_native_value(B_DV_BUFFER_GET, "get buffer"), v_undef());
    obj_define_accessor(dv_proto, "byteLength", make_native_value(B_DV_BYTELENGTH_GET, "get byteLength"), v_undef());
    obj_define_accessor(dv_proto, "byteOffset", make_native_value(B_DV_BYTEOFFSET_GET, "get byteOffset"), v_undef());
    { const char *dks[] = {"buffer","byteLength","byteOffset",NULL}; for (int di = 0; dks[di]; di++) { Prop *dp = obj_find_prop(dv_proto, dks[di]); if (dp) { dp->enumerable = 0; dp->configurable = 1; } } }
    obj_set(dv_proto, "Symbol.\037toStringTag", v_str("DataView"));
    { Prop *tp = obj_find_prop(dv_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(dv_proto, "constructor", v_obj(dv_ctor));
    { Prop *cp = obj_find_prop(dv_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(dv_ctor, "prototype", v_obj(dv_proto));
    env_define(g, "DataView", v_obj(dv_ctor));
    Obj *headers_ctor = obj_new(OBJ_NATIVE); headers_ctor->native_id = B_HEADERS; headers_ctor->name = xstrdup("Headers");
    Obj *hd_proto = obj_new(OBJ_OBJECT);
    hd_proto->proto = vm->object_proto;
    vm->headers_proto = hd_proto;
    def_native(hd_proto, "append", B_HD_APPEND);
    def_native(hd_proto, "get", B_HD_GET);
    def_native(hd_proto, "has", B_HD_HAS);
    def_native(hd_proto, "set", B_HD_SET);
    def_native(hd_proto, "delete", B_HD_DELETE);
    def_native(hd_proto, "entries", B_HD_ENTRIES);
    def_native(hd_proto, "keys", B_HD_KEYS);
    def_native(hd_proto, "values", B_HD_VALUES);
    def_native(hd_proto, "forEach", B_HD_FOREACH);
    def_native(hd_proto, "getSetCookie", B_HD_GETSETCOOKIE);
    obj_set(hd_proto, "Symbol.\037iterator", obj_get(hd_proto, "entries"));
    { Prop *ip = obj_find_prop(hd_proto, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }
    obj_set(hd_proto, "Symbol.\037toStringTag", v_str("Headers"));
    { Prop *tp = obj_find_prop(hd_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(hd_proto, "constructor", v_obj(headers_ctor));
    { Prop *cp = obj_find_prop(hd_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(headers_ctor, "prototype", v_obj(hd_proto));
    env_define(g, "Headers", v_obj(headers_ctor));
    Obj *request_ctor = obj_new(OBJ_NATIVE); request_ctor->native_id = B_REQUEST; request_ctor->name = xstrdup("Request");
    Obj *req_proto = obj_new(OBJ_OBJECT);
    def_native(req_proto, "text", B_REQ_TEXT);
    def_native(req_proto, "json", B_REQ_JSON);
    def_native(req_proto, "arrayBuffer", B_REQ_ARRAYBUFFER);
    def_native(req_proto, "clone", B_REQ_CLONE); obj_set(req_proto, "body", v_null()); obj_set(req_proto, "bodyUsed", v_bool(0)); def_native(req_proto, "bytes", B_BODY_BYTES); def_native(req_proto, "blob", B_BODY_BLOB); def_native(req_proto, "formData", B_BODY_FORMDATA);
    def_native(req_proto, "textStream", B_BODY_TEXTSTREAM);
    obj_set(req_proto, "headers", headers_new_obj(vm, v_undef()));
    obj_set(req_proto, "method", v_str("GET")); obj_set(req_proto, "url", v_str(""));
    obj_set(req_proto, "signal", abort_signal_new(vm)); obj_set(req_proto, "credentials", v_str("same-origin"));
    obj_set(req_proto, "mode", v_str("cors")); obj_set(req_proto, "referrer", v_str(""));
    obj_set(req_proto, "referrerPolicy", v_str("")); obj_set(req_proto, "redirect", v_str("follow"));
    obj_set(req_proto, "integrity", v_str("")); obj_set(req_proto, "cache", v_str("default")); obj_set(req_proto, "destination", v_str(""));
    obj_set(req_proto, "keepalive", v_bool(0)); obj_set(req_proto, "duplex", v_str("half")); obj_set(req_proto, "isReloadNavigation", v_bool(0)); obj_set(req_proto, "isHistoryNavigation", v_bool(0));
    obj_set(request_ctor, "prototype", v_obj(req_proto));
    vm->request_proto = req_proto;
    env_define(g, "Request", v_obj(request_ctor));
    Obj *response_ctor = obj_new(OBJ_NATIVE); response_ctor->native_id = B_RESPONSE; response_ctor->name = xstrdup("Response");
    Obj *res_proto = obj_new(OBJ_OBJECT);
    def_native(res_proto, "text", B_RES_TEXT);
    def_native(res_proto, "json", B_RES_JSON);
    def_native(res_proto, "arrayBuffer", B_RES_ARRAYBUFFER);
    def_native(res_proto, "clone", B_RES_CLONE); obj_set(res_proto, "body", v_null()); obj_set(res_proto, "bodyUsed", v_bool(0)); def_native(res_proto, "bytes", B_BODY_BYTES); def_native(res_proto, "blob", B_BODY_BLOB); def_native(res_proto, "formData", B_BODY_FORMDATA);
    def_native(res_proto, "textStream", B_BODY_TEXTSTREAM);
    obj_set(res_proto, "headers", headers_new_obj(vm, v_undef()));
    obj_set(res_proto, "ok", v_bool(1)); obj_set(res_proto, "status", v_num(200));
    obj_set(res_proto, "statusText", v_str("")); obj_set(res_proto, "type", v_str("default"));
    obj_set(res_proto, "url", v_str("")); obj_set(res_proto, "redirected", v_bool(0));
    def_native(res_proto, "error", B_RES_ERROR_STATIC); def_native(res_proto, "redirect", B_RES_REDIRECT_STATIC);
    obj_set(response_ctor, "prototype", v_obj(res_proto));
    def_native(response_ctor, "json", B_RES_JSON_STATIC);
    def_native(response_ctor, "error", B_RES_ERROR_STATIC);
    def_native(response_ctor, "redirect", B_RES_REDIRECT_STATIC);
    vm->response_proto = res_proto;
    env_define(g, "Response", v_obj(response_ctor));
    Obj *reader_ctor = obj_new(OBJ_NATIVE); reader_ctor->native_id = B_FILEREADER; reader_ctor->name = xstrdup("FileReader");
    env_define(g, "FileReader", v_obj(reader_ctor));
    env_define(g, "localStorage", storage_new(vm));
    env_define(g, "sessionStorage", storage_new(vm));
    Obj *perf = obj_new(OBJ_OBJECT); { Obj *mem = obj_new(OBJ_OBJECT); obj_set(mem, "jsHeapSizeLimit", v_num(4294705152.0)); obj_set(mem, "totalJSHeapSize", v_num(24000000)); obj_set(mem, "usedJSHeapSize", v_num(12000000)); obj_set(perf, "memory", v_obj(mem)); }
    def_native(perf, "now", B_PERF_NOW);
    def_native(perf, "getEntries", B_PERF_GETENTRIES); def_native(perf, "getEntriesByType", B_PERF_GETENTRIES); def_native(perf, "getEntriesByName", B_PERF_GETENTRIES);
    def_native(perf, "mark", B_PERF_MARK); def_native(perf, "measure", B_PERF_MEASURE); def_native(perf, "clearMarks", B_PERF_CLEAR); def_native(perf, "clearMeasures", B_PERF_CLEAR); def_native(perf, "clearResourceTimings", B_PERF_CLEAR); def_native(perf, "setResourceTimingBufferSize", B_DOM_NOOP); def_native(perf, "toJSON", B_NAV_OP); obj_set(perf, "eventCounts", v_obj(obj_new(OBJ_OBJECT))); obj_set(perf, "interactionCount", v_num(0)); obj_set(perf, "onresourcetimingbufferfull", v_null());
    { struct timespec tso; clock_gettime(CLOCK_REALTIME, &tso); obj_set(perf, "timeOrigin", v_num((double)tso.tv_sec * 1000.0 + (double)tso.tv_nsec / 1000000.0)); }
    env_define(g, "performance", v_obj(perf));
    Obj *nav = obj_new(OBJ_OBJECT);
    obj_set(nav, "userAgent", v_str("xcjs/0.9"));
    obj_set(nav, "language", v_str("zh-CN"));
    Obj *langs = obj_new(OBJ_ARRAY); array_push_raw(langs, v_str("zh-CN")); array_push_raw(langs, v_str("en")); obj_set(nav, "languages", v_obj(langs));
    obj_set(nav, "platform", v_str("Linux"));
    obj_set(nav, "onLine", v_bool(1)); obj_set(nav, "cookieEnabled", v_bool(1)); obj_set(nav, "hardwareConcurrency", v_num(4)); obj_set(nav, "deviceMemory", v_num(4)); obj_set(nav, "product", v_str("Gecko")); obj_set(nav, "contacts", v_obj(obj_new(OBJ_OBJECT))); obj_set(nav, "mediaSession", v_null()); def_native(nav, "getGamepads", B_CTOR_GENERIC);
    obj_set(nav, "doNotTrack", v_null()); obj_set(nav, "webdriver", v_bool(0)); obj_set(nav, "pdfViewerEnabled", v_bool(1)); { Obj *pl = obj_new(OBJ_ARRAY); obj_set(nav, "plugins", v_obj(pl)); obj_set(nav, "mimeTypes", v_obj(obj_new(OBJ_ARRAY))); }
    obj_set(nav, "vendor", v_str("")); obj_set(nav, "vendorSub", v_str("")); obj_set(nav, "productSub", v_str("20030107")); obj_set(nav, "appCodeName", v_str("Mozilla")); obj_set(nav, "appName", v_str("Netscape")); obj_set(nav, "appVersion", v_str("5.0")); obj_set(nav, "maxTouchPoints", v_num(0));
    Obj *clip = obj_new(OBJ_OBJECT); def_native(clip, "writeText", B_CLIP_WRITE); def_native(clip, "readText", B_CLIP_READ); def_native(clip, "write", B_CLIP_WRITE); def_native(clip, "read", B_CLIP_READ);
    Obj *geo = obj_new(OBJ_OBJECT); def_native(geo, "getCurrentPosition", B_GEO_GET); def_native(geo, "watchPosition", B_GEO_WATCH); def_native(geo, "clearWatch", B_GEO_CLEAR);
    Obj *md = obj_new(OBJ_OBJECT); def_native(md, "getUserMedia", B_MD_GUM); def_native(md, "enumerateDevices", B_MD_ENUM);
    Obj *sw = obj_new(OBJ_OBJECT); def_native(sw, "register", B_SW_REG); def_native(sw, "getRegistrations", B_SW_GETREGS); obj_set(sw, "controller", v_null()); obj_set(sw, "ready", promise_resolved_value(vm, v_null())); obj_set(sw, "oncontrollerchange", v_null()); obj_set(sw, "onmessage", v_null()); obj_set(sw, "onmessageerror", v_null()); def_native(sw, "getRegistration", B_SW_REG); def_native(sw, "startMessages", B_DOM_NOOP);
    Obj *conn = obj_new(OBJ_OBJECT); obj_set(conn, "effectiveType", v_str("4g")); obj_set(conn, "downlink", v_num(10)); obj_set(conn, "rtt", v_num(50)); obj_set(conn, "saveData", v_bool(0));
    def_native(nav, "getBattery", B_BATTERY_GET);
    Obj *stor = obj_new(OBJ_OBJECT); def_native(stor, "estimate", B_NAV_ST_ESTIMATE); def_native(stor, "persist", B_NAV_ST_PERSIST); def_native(stor, "persisted", B_NAV_ST_PERSISTED); def_native(stor, "getDirectory", B_NAV_ST_GETDIR); obj_set(nav, "storage", v_obj(stor));
    def_native(nav, "registerProtocolHandler", B_DOM_NOOP); def_native(nav, "unregisterProtocolHandler", B_DOM_NOOP); def_native(nav, "javaEnabled", B_CTOR_GENERIC); def_native(nav, "taintEnabled", B_CTOR_GENERIC); def_native(nav, "vibrate", B_NAV_VIBRATE); def_native(nav, "share", B_NAV_SHARE); def_native(nav, "canShare", B_NAV_CANSHARE); def_native(nav, "sendBeacon", B_NAV_BEACON);
    Obj *cred = obj_new(OBJ_OBJECT); def_native(cred, "get", B_CRED_GET); def_native(cred, "store", B_CRED_STORE); def_native(cred, "create", B_CRED_CREATE); def_native(cred, "preventSilentAccess", B_CRED_PREVENT); obj_set(nav, "credentials", v_obj(cred));
        { Obj *ac = obj_new(OBJ_NATIVE); ac->native_id = B_AUDIO_CTOR; ac->name = xstrdup("AudioContext"); env_define(g, "AudioContext", v_obj(ac)); Obj *oac = obj_new(OBJ_NATIVE); oac->native_id = B_AUDIO_CTOR; oac->name = xstrdup("OfflineAudioContext"); env_define(g, "OfflineAudioContext", v_obj(oac)); }
    Obj *uad = obj_new(OBJ_OBJECT); { Obj *br = obj_new(OBJ_ARRAY); const char *bn[] = {"Chromium","Google Chrome","Not-A.Brand"}; const char *bv[] = {"120","120","99"}; for (int i = 0; i < 3; i++) { Obj *bo = obj_new(OBJ_OBJECT); obj_set(bo, "brand", v_str(bn[i])); obj_set(bo, "version", v_str(bv[i])); array_push_raw(br, v_obj(bo)); } obj_set(uad, "brands", v_obj(br)); } obj_set(uad, "mobile", v_bool(0)); obj_set(uad, "platform", v_str("Linux")); def_native(uad, "getHighEntropyValues", B_UAD_GET); obj_set(nav, "userAgentData", v_obj(uad));
    Obj *perms = obj_new(OBJ_OBJECT); def_native(perms, "query", B_PERM_QUERY); def_native(perms, "request", B_PERM_REQUEST); obj_set(nav, "permissions", v_obj(perms));
    Obj *locks = obj_new(OBJ_OBJECT); def_native(locks, "request", B_LOCK_REQUEST); def_native(locks, "query", B_LOCK_QUERY); obj_set(nav, "locks", v_obj(locks));
    Obj *ms = obj_new(OBJ_OBJECT); obj_set(ms, "metadata", v_null()); obj_set(ms, "playbackState", v_str("none")); obj_set(ms, "setActionHandler", make_native_value(B_MS_SETACTION,"setActionHandler")); obj_set(ms, "setPositionState", make_native_value(B_MS_SETPOS,"setPositionState")); def_native(ms, "setActionHandler", B_MS_SETACTION); def_native(ms, "setPositionState", B_MS_SETPOS);
    obj_set(ms, "playing", make_native_value(B_MS_SETSTATE,"playing")); /* playbackState setter handled by assignment */
    env_define(g, "mediaSession", v_obj(ms)); { Value nv = env_get(g, "navigator"); if (nv.t == V_OBJ) obj_set(nv.u.o, "mediaSession", v_obj(ms)); }
    obj_set(nav, "clipboard", v_obj(clip)); obj_set(nav, "geolocation", v_obj(geo)); obj_set(nav, "mediaDevices", v_obj(md)); obj_set(nav, "serviceWorker", v_obj(sw)); obj_set(nav, "connection", v_obj(conn));
    { const char *ndev[] = {"midi","bluetooth","usb","hid","serial","xr","keyboard","virtualKeyboard","presentation","wakeLock","mediaCapabilities","gamepad"}; for (int i = 0; i < 12; i++) { Obj *ob = obj_new(OBJ_OBJECT); if (!strcmp(ndev[i], "keyboard")) { def_native(ob, "getLayoutMap", B_CTOR_GENERIC); def_native(ob, "lock", B_CTOR_GENERIC); def_native(ob, "unlock", B_CTOR_GENERIC); } else if (!strcmp(ndev[i], "xr")) { def_native(ob, "isSessionSupported", B_CTOR_GENERIC); def_native(ob, "requestSession", B_CTOR_GENERIC); } else if (!strcmp(ndev[i], "gamepad")) { def_native(ob, "getGamepads", B_CTOR_GENERIC); } else { def_native(ob, "requestDevice", B_CTOR_GENERIC); def_native(ob, "getDevices", B_CTOR_GENERIC); def_native(ob, "requestPort", B_CTOR_GENERIC); def_native(ob, "requestMIDIAccess", B_CTOR_GENERIC); } obj_set(nav, ndev[i], v_obj(ob)); } }
    env_define(g, "navigator", v_obj(nav));
    Obj *sched = obj_new(OBJ_OBJECT); def_native(sched, "postTask", B_SCHED_POST); def_native(sched, "yield", B_SCHED_YIELD); obj_set(sched, "currentTask", v_null());
    env_define(g, "scheduler", v_obj(sched));
    Obj *tt = obj_new(OBJ_OBJECT); obj_set(tt, "defaultPolicy", v_null());
    { Obj *tp = obj_new(OBJ_OBJECT); obj_set(tp, "createHTML", make_native_value(B_TRUSTED_OP, "createHTML")); obj_set(tp, "createScript", make_native_value(B_TRUSTED_OP, "createScript")); obj_set(tp, "createScriptURL", make_native_value(B_TRUSTED_OP, "createScriptURL")); obj_set(tp, "createPolicy", make_native_value(B_TRUSTED_OP, "createPolicy")); }
    def_native(tt, "createPolicy", B_TRUSTED_OP); def_native(tt, "getPolicyNames", B_CTOR_GENERIC); env_define(g, "trustedTypes", v_obj(tt));
    Obj *ss = obj_new(OBJ_OBJECT); obj_set(ss, "speaking", v_bool(0)); obj_set(ss, "pending", v_bool(0)); obj_set(ss, "paused", v_bool(0)); obj_set(ss, "onvoiceschanged", v_null());
    def_native(ss, "speak", B_SPEECH_SPEAK); def_native(ss, "cancel", B_SPEECH_CANCEL); def_native(ss, "pause", B_NAV_OP); def_native(ss, "resume", B_NAV_OP); def_native(ss, "getVoices", B_SPEECH_GETVOICES);
    env_define(g, "speechSynthesis", v_obj(ss));
    Obj *ssu = obj_new(OBJ_NATIVE); ssu->native_id = B_SSU_CTOR; ssu->name = xstrdup("SpeechSynthesisUtterance"); env_define(g, "SpeechSynthesisUtterance", v_obj(ssu));
    Obj *es = obj_new(OBJ_NATIVE); es->native_id = B_EVENTSOURCE_CTOR; es->name = xstrdup("EventSource");
    { Obj *esp = obj_new(OBJ_OBJECT);
      def_native(esp, "close", B_ES_CLOSE); def_native(esp, "addEventListener", B_ET_ADD); def_native(esp, "removeEventListener", B_ET_REMOVE); def_native(esp, "dispatchEvent", B_ET_DISPATCH);
      obj_set(esp, "constructor", v_obj(es)); { Prop *cp = obj_find_prop(esp, "constructor"); if (cp) cp->enumerable = 0; }
      obj_set(esp, "Symbol.\037toStringTag", v_str("EventSource")); { Prop *tp = obj_find_prop(esp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
      obj_set(es, "prototype", v_obj(esp)); }
    obj_set(es, "CONNECTING", v_num(0)); obj_set(es, "OPEN", v_num(1)); obj_set(es, "CLOSED", v_num(2));
    env_define(g, "EventSource", v_obj(es));
    Obj *crypto_proto = obj_new(OBJ_OBJECT); vm->crypto_proto = crypto_proto;
    Obj *crypto_ctor = obj_new(OBJ_NATIVE); crypto_ctor->native_id = B_CRYPTO_CTOR; crypto_ctor->name = xstrdup("Crypto");
    init_builtin_ctor_meta(crypto_ctor, "Crypto", 0);
    obj_set(crypto_proto, "constructor", v_obj(crypto_ctor)); { Prop *cp = obj_find_prop(crypto_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(crypto_proto, "Symbol.\037toStringTag", v_str("Crypto")); { Prop *tp = obj_find_prop(crypto_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(crypto_ctor, "prototype", v_obj(crypto_proto));
    def_native(crypto_proto, "getRandomValues", B_CRYPTO_RANDOM);
    def_native(crypto_proto, "randomUUID", B_CRYPTO_UUID);
    obj_define_accessor(crypto_proto, "subtle", make_native_value(B_CRYPTO_SUBTLE_GET, "get subtle"), v_undef());
    env_define(g, "Crypto", v_obj(crypto_ctor));
    Obj *subtle_proto = obj_new(OBJ_OBJECT); vm->subtle_proto = subtle_proto;
    Obj *subtle_ctor = obj_new(OBJ_NATIVE); subtle_ctor->native_id = B_SUBTLE_CTOR; subtle_ctor->name = xstrdup("SubtleCrypto");
    init_builtin_ctor_meta(subtle_ctor, "SubtleCrypto", 0);
    obj_set(subtle_proto, "constructor", v_obj(subtle_ctor)); { Prop *cp = obj_find_prop(subtle_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(subtle_proto, "Symbol.\037toStringTag", v_str("SubtleCrypto")); { Prop *tp = obj_find_prop(subtle_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(subtle_ctor, "prototype", v_obj(subtle_proto));
    def_native(subtle_proto, "digest", B_SUBTLE_DIGEST); def_native(subtle_proto, "encrypt", B_SUBTLE_ENC); def_native(subtle_proto, "decrypt", B_SUBTLE_DEC); def_native(subtle_proto, "sign", B_SUBTLE_SIGN); def_native(subtle_proto, "verify", B_SUBTLE_VERIFY); def_native(subtle_proto, "generateKey", B_SUBTLE_GENKEY); def_native(subtle_proto, "importKey", B_SUBTLE_IMPORT); def_native(subtle_proto, "exportKey", B_SUBTLE_EXPORT); def_native(subtle_proto, "deriveBits", B_SUBTLE_DERIVE); def_native(subtle_proto, "deriveKey", B_SUBTLE_DERIVEKEY); def_native(subtle_proto, "wrapKey", B_SUBTLE_WRAP); def_native(subtle_proto, "unwrapKey", B_SUBTLE_UNWRAP);
    env_define(g, "SubtleCrypto", v_obj(subtle_ctor));
    Obj *cryptokey_proto = obj_new(OBJ_OBJECT); vm->cryptokey_proto = cryptokey_proto;
    Obj *cryptokey_ctor = obj_new(OBJ_NATIVE); cryptokey_ctor->native_id = B_CRYPTOKEY_CTOR; cryptokey_ctor->name = xstrdup("CryptoKey");
    init_builtin_ctor_meta(cryptokey_ctor, "CryptoKey", 0);
    obj_set(cryptokey_proto, "constructor", v_obj(cryptokey_ctor)); { Prop *cp = obj_find_prop(cryptokey_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(cryptokey_proto, "Symbol.\037toStringTag", v_str("CryptoKey")); { Prop *tp = obj_find_prop(cryptokey_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(cryptokey_ctor, "prototype", v_obj(cryptokey_proto));
    obj_define_accessor(cryptokey_proto, "type", make_native_value(B_CK_TYPE_GET, "get type"), v_undef());
    obj_define_accessor(cryptokey_proto, "extractable", make_native_value(B_CK_EXTRACTABLE_GET, "get extractable"), v_undef());
    obj_define_accessor(cryptokey_proto, "algorithm", make_native_value(B_CK_ALGORITHM_GET, "get algorithm"), v_undef());
    obj_define_accessor(cryptokey_proto, "usages", make_native_value(B_CK_USAGES_GET, "get usages"), v_undef());
    env_define(g, "CryptoKey", v_obj(cryptokey_ctor));
    Obj *crypto = obj_new(OBJ_OBJECT); crypto->is_crypto = 1; crypto->proto = crypto_proto;
    def_native(crypto, "getRandomValues", B_CRYPTO_RANDOM);
    def_native(crypto, "randomUUID", B_CRYPTO_UUID);
    Obj *subtle = obj_new(OBJ_OBJECT); subtle->is_subtle = 1; subtle->proto = subtle_proto;
    def_native(subtle, "digest", B_SUBTLE_DIGEST); def_native(subtle, "encrypt", B_SUBTLE_ENC); def_native(subtle, "decrypt", B_SUBTLE_DEC); def_native(subtle, "sign", B_SUBTLE_SIGN); def_native(subtle, "verify", B_SUBTLE_VERIFY); def_native(subtle, "generateKey", B_SUBTLE_GENKEY); def_native(subtle, "importKey", B_SUBTLE_IMPORT); def_native(subtle, "exportKey", B_SUBTLE_EXPORT); def_native(subtle, "deriveBits", B_SUBTLE_DERIVE); def_native(subtle, "deriveKey", B_SUBTLE_DERIVEKEY); def_native(subtle, "wrapKey", B_SUBTLE_WRAP); def_native(subtle, "unwrapKey", B_SUBTLE_UNWRAP);
    obj_set(crypto, "__cr_subtle", v_obj(subtle));
    obj_set(crypto, "subtle", v_obj(subtle));
    env_define(g, "crypto", v_obj(crypto));
    Obj *intl = obj_new(OBJ_OBJECT);
    obj_define_data(intl, "Symbol.\037toStringTag", v_str("Intl"), 0, 0, 1);
#define XCJS_INTL_CTOR(var, id, nm, proto, len) do { \
    Obj *c_ = obj_new(OBJ_NATIVE); c_->native_id = (id); c_->name = xstrdup(nm); \
    init_builtin_ctor_meta(c_, nm, len); proto = obj_new(OBJ_OBJECT); \
    obj_set(proto, "constructor", v_obj(c_)); { Prop *cp_ = obj_find_prop(proto, "constructor"); if (cp_) cp_->enumerable = 0; } \
    { char tg_[64]; snprintf(tg_, sizeof(tg_), "Intl.%s", nm); obj_set(proto, "Symbol.\037toStringTag", v_str(tg_)); } { Prop *tp_ = obj_find_prop(proto, "Symbol.\037toStringTag"); if (tp_) { tp_->writable = 0; tp_->enumerable = 0; tp_->configurable = 1; } } \
    obj_set(c_, "prototype", v_obj(proto)); obj_set(intl, nm, v_obj(c_)); } while (0)
    XCJS_INTL_CTOR(nf_ctor, B_INTL_NF, "NumberFormat", vm->intl_nf_proto, 0);
    obj_define_accessor(vm->intl_nf_proto, "format", make_native_value(B_NF_FORMAT_GET, "get format"), v_undef());
    def_native(vm->intl_nf_proto, "formatToParts", B_NF_PARTS);
    def_native(vm->intl_nf_proto, "formatRange", B_NF_RANGE);
    def_native(vm->intl_nf_proto, "formatRangeToParts", B_NF_RANGE_PARTS);
    def_native(vm->intl_nf_proto, "resolvedOptions", B_NF_RESOLVED);
    XCJS_INTL_CTOR(dtf_ctor, B_INTL_DTF, "DateTimeFormat", vm->intl_dtf_proto, 0);
    obj_define_accessor(vm->intl_dtf_proto, "format", make_native_value(B_DTF_FORMAT_GET, "get format"), v_undef());
    def_native(vm->intl_dtf_proto, "formatToParts", B_DTF_PARTS);
    def_native(vm->intl_dtf_proto, "formatRange", B_DTF_RANGE);
    def_native(vm->intl_dtf_proto, "formatRangeToParts", B_DTF_RANGE_PARTS);
    def_native(vm->intl_dtf_proto, "resolvedOptions", B_DTF_RESOLVED);
    XCJS_INTL_CTOR(coll_ctor, B_INTL_COLLATOR, "Collator", vm->intl_coll_proto, 0);
    obj_define_accessor(vm->intl_coll_proto, "compare", make_native_value(B_COLL_COMPARE_GET, "get compare"), v_undef());
    def_native(vm->intl_coll_proto, "resolvedOptions", B_COLL_RESOLVED);
    XCJS_INTL_CTOR(pr_ctor, B_INTL_PLURALRULES, "PluralRules", vm->intl_pr_proto, 0);
    def_native(vm->intl_pr_proto, "select", B_PR_SELECT);
    def_native(vm->intl_pr_proto, "selectRange", B_PR_RANGE);
    def_native(vm->intl_pr_proto, "resolvedOptions", B_PR_RESOLVED);
    XCJS_INTL_CTOR(lf_ctor, B_INTL_LISTFORMAT, "ListFormat", vm->intl_lf_proto, 0);
    def_native(vm->intl_lf_proto, "format", B_LF_FORMAT);
    def_native(vm->intl_lf_proto, "formatToParts", B_LF_PARTS);
    def_native(vm->intl_lf_proto, "resolvedOptions", B_LF_RESOLVED);
    XCJS_INTL_CTOR(dn_ctor, B_INTL_DISPLAYNAMES, "DisplayNames", vm->intl_dn_proto, 2);
    def_native(vm->intl_dn_proto, "of", B_DN_OF);
    def_native(vm->intl_dn_proto, "resolvedOptions", B_DN_RESOLVED);
    XCJS_INTL_CTOR(rtf_ctor, B_INTL_RELTIME, "RelativeTimeFormat", vm->intl_rtf_proto, 0);
    def_native(vm->intl_rtf_proto, "format", B_RTF_FORMAT);
    def_native(vm->intl_rtf_proto, "formatToParts", B_RTF_PARTS);
    def_native(vm->intl_rtf_proto, "resolvedOptions", B_RTF_RESOLVED);
    XCJS_INTL_CTOR(seg_ctor, B_INTL_SEGMENTER, "Segmenter", vm->intl_seg_proto, 0);
    def_native(vm->intl_seg_proto, "segment", B_SEG_SEGMENT);
    def_native(vm->intl_seg_proto, "resolvedOptions", B_SEG_RESOLVED);
    XCJS_INTL_CTOR(loc_ctor, B_INTL_LOCALE, "Locale", vm->intl_locale_proto, 1);
    def_native(vm->intl_locale_proto, "toString", B_LOCALE_TOSTRING);
    def_native(vm->intl_locale_proto, "maximize", B_LOCALE_MAX);
    def_native(vm->intl_locale_proto, "minimize", B_LOCALE_MIN);
    {
        const char *lprops[] = {"baseName","language","script","region","calendar","collation","hourCycle","numberingSystem","caseFirst","numeric"};
        for (int li = 0; li < 10; li++) {
            char gname[64]; snprintf(gname, sizeof(gname), "get %s", lprops[li]);
            obj_define_accessor(vm->intl_locale_proto, lprops[li], make_native_value(B_LOCALE_GET, gname), v_undef());
            Prop *lp = obj_find_prop(vm->intl_locale_proto, lprops[li]); if (lp) lp->enumerable = 0;
        }
    }
    XCJS_INTL_CTOR(df_ctor, B_INTL_DURFMT, "DurationFormat", vm->intl_durfmt_proto, 0);
    def_native(vm->intl_durfmt_proto, "format", B_DF_FORMAT);
    def_native(vm->intl_durfmt_proto, "formatToParts", B_DF_PARTS);
    def_native(vm->intl_durfmt_proto, "resolvedOptions", B_DF_RESOLVED);
    obj_set(intl, "NumberFormat", get_property(vm, v_obj(intl), "NumberFormat"));
    obj_set(intl, "DateTimeFormat", get_property(vm, v_obj(intl), "DateTimeFormat"));
    obj_set(intl, "Collator", get_property(vm, v_obj(intl), "Collator"));
    obj_set(intl, "PluralRules", get_property(vm, v_obj(intl), "PluralRules"));
    obj_set(intl, "ListFormat", get_property(vm, v_obj(intl), "ListFormat"));
    obj_set(intl, "DisplayNames", get_property(vm, v_obj(intl), "DisplayNames"));
    obj_set(intl, "RelativeTimeFormat", get_property(vm, v_obj(intl), "RelativeTimeFormat"));
    obj_set(intl, "Segmenter", get_property(vm, v_obj(intl), "Segmenter"));
    obj_set(intl, "Locale", get_property(vm, v_obj(intl), "Locale"));
    obj_set(intl, "DurationFormat", get_property(vm, v_obj(intl), "DurationFormat"));
    {
        const char *scn[] = {"NumberFormat","DateTimeFormat","Collator","PluralRules","ListFormat","DisplayNames","RelativeTimeFormat","Segmenter","DurationFormat"};
        for (int si = 0; si < 9; si++) {
            Value cv = get_property(vm, v_obj(intl), scn[si]);
            if (cv.t == V_OBJ && cv.u.o) def_native(cv.u.o, "supportedLocalesOf", B_INTL_SUP_LOCALES);
        }
    }
#undef XCJS_INTL_CTOR
    Obj *sup_fn = obj_new(OBJ_NATIVE); sup_fn->native_id = B_INTL_SUPPORTED; sup_fn->name = xstrdup("supportedValuesOf");
    obj_set(intl, "supportedValuesOf", v_obj(sup_fn));
    Obj *canon_fn = obj_new(OBJ_NATIVE); canon_fn->native_id = B_INTL_CANON; canon_fn->name = xstrdup("getCanonicalLocales");
    obj_set(intl, "getCanonicalLocales", v_obj(canon_fn));
    env_define(g, "Intl", v_obj(intl));
    { Obj *nf = obj_new(OBJ_OBJECT); obj_set(nf, "FILTER_ACCEPT", v_num(1)); obj_set(nf, "FILTER_REJECT", v_num(2)); obj_set(nf, "FILTER_SKIP", v_num(3)); obj_set(nf, "SHOW_ALL", v_num(0xFFFFFFFF)); obj_set(nf, "SHOW_ELEMENT", v_num(1)); obj_set(nf, "SHOW_ATTRIBUTE", v_num(2)); obj_set(nf, "SHOW_TEXT", v_num(4)); obj_set(nf, "SHOW_CDATA_SECTION", v_num(8)); obj_set(nf, "SHOW_ENTITY_REFERENCE", v_num(16)); obj_set(nf, "SHOW_ENTITY", v_num(32)); obj_set(nf, "SHOW_PROCESSING_INSTRUCTION", v_num(64)); obj_set(nf, "SHOW_COMMENT", v_num(128)); obj_set(nf, "SHOW_DOCUMENT", v_num(256)); obj_set(nf, "SHOW_DOCUMENT_TYPE", v_num(512)); obj_set(nf, "SHOW_DOCUMENT_FRAGMENT", v_num(1024)); obj_set(nf, "SHOW_NOTATION", v_num(2048)); env_define(g, "NodeFilter", v_obj(nf)); }
    { Obj *ce = obj_new(OBJ_OBJECT); obj_set(ce, "__defs", v_obj(obj_new(OBJ_OBJECT))); obj_set(ce, "__waiters", v_obj(obj_new(OBJ_OBJECT)));
      def_native(ce, "define", B_CE_DEFINE); def_native(ce, "get", B_CE_GET); def_native(ce, "whenDefined", B_CE_WHEN); def_native(ce, "upgrade", B_CE_UPGRADE); env_define(g, "customElements", v_obj(ce)); }
    def_global_native(g, "fetch", B_FETCH); def_global_native(g, "showDirectoryPicker", B_FS_PICK); def_global_native(g, "showOpenFilePicker", B_FS_PICK); def_global_native(g, "showSaveFilePicker", B_FS_PICK);
    vm->ta_proto = obj_new(OBJ_OBJECT);
    vm->ta_proto->proto = vm->object_proto;
    vm->ta_ctor = obj_new(OBJ_NATIVE);
    vm->ta_ctor->native_id = B_TA_BASE_CTOR;
    vm->ta_ctor->name = xstrdup("TypedArray");
    vm->ta_ctor->proto = vm->function_proto;
    obj_set(vm->ta_ctor, "prototype", v_obj(vm->ta_proto));
    obj_set(vm->ta_proto, "constructor", v_obj(vm->ta_ctor));
    { Prop *cp = obj_find_prop(vm->ta_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    def_native(vm->ta_ctor, "from", B_TA_FROM);
    def_native(vm->ta_ctor, "of", B_TA_OF);
    obj_define_accessor(vm->ta_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(vm->ta_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    obj_define_accessor(vm->ta_proto, "buffer", make_native_value(B_TA_BUFFER_GET, "get buffer"), v_undef());
    obj_define_accessor(vm->ta_proto, "byteLength", make_native_value(B_TA_BYTELENGTH_GET, "get byteLength"), v_undef());
    obj_define_accessor(vm->ta_proto, "byteOffset", make_native_value(B_TA_BYTEOFFSET_GET, "get byteOffset"), v_undef());
    obj_define_accessor(vm->ta_proto, "length", make_native_value(B_TA_LENGTH_GET, "get length"), v_undef());
    obj_define_accessor(vm->ta_proto, "Symbol.\037toStringTag", make_native_value(B_TA_TAG_GET, "get [Symbol.toStringTag]"), v_undef());
    { const char *aks[] = {"buffer","byteLength","byteOffset","length","Symbol.\037toStringTag",NULL}; for (int ai = 0; aks[ai]; ai++) { Prop *ap = obj_find_prop(vm->ta_proto, aks[ai]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
    def_native(vm->ta_proto, "at", B_TA_AT);
    def_native(vm->ta_proto, "copyWithin", B_TA_COPYWITHIN);
    def_native(vm->ta_proto, "entries", B_TA_ENTRIES);
    def_native(vm->ta_proto, "every", B_TA_EVERY);
    def_native(vm->ta_proto, "fill", B_TA_FILL);
    def_native(vm->ta_proto, "filter", B_TA_FILTER);
    def_native(vm->ta_proto, "find", B_TA_FIND);
    def_native(vm->ta_proto, "findIndex", B_TA_FINDINDEX);
    def_native(vm->ta_proto, "findLast", B_TA_FINDLAST);
    def_native(vm->ta_proto, "findLastIndex", B_TA_FINDLASTINDEX);
    def_native(vm->ta_proto, "forEach", B_TA_FOREACH);
    def_native(vm->ta_proto, "includes", B_TA_INCLUDES);
    def_native(vm->ta_proto, "indexOf", B_TA_INDEXOF);
    def_native(vm->ta_proto, "join", B_TA_JOIN);
    def_native(vm->ta_proto, "keys", B_TA_KEYS);
    def_native(vm->ta_proto, "lastIndexOf", B_TA_LASTINDEXOF);
    def_native(vm->ta_proto, "map", B_TA_MAP);
    def_native(vm->ta_proto, "reduce", B_TA_REDUCE);
    def_native(vm->ta_proto, "reduceRight", B_TA_REDUCE_RIGHT);
    def_native(vm->ta_proto, "reverse", B_TA_REVERSE);
    def_native(vm->ta_proto, "set", B_TA_SET);
    def_native(vm->ta_proto, "slice", B_TA_SLICE);
    def_native(vm->ta_proto, "some", B_TA_SOME);
    def_native(vm->ta_proto, "sort", B_TA_SORT);
    def_native(vm->ta_proto, "subarray", B_TA_SUBARRAY);
    def_native(vm->ta_proto, "toLocaleString", B_TA_TOLOCALESTRING);
    def_native(vm->ta_proto, "toReversed", B_TA_TOREVERSED);
    def_native(vm->ta_proto, "toSorted", B_TA_TOSORTED);
    def_native(vm->ta_proto, "toString", B_TA_TOSTRING);
    def_native(vm->ta_proto, "with", B_TA_WITH);
    def_native(vm->ta_proto, "toArray", B_ARRAY_TOARRAY);
    def_native(vm->ta_proto, "group", B_ARRAY_GROUP);
    def_native(vm->ta_proto, "groupToMap", B_ARRAY_GROUPTOMAP);
    { Value vv = make_native_value(B_TA_VALUES, "values"); obj_set(vm->ta_proto, "values", vv); obj_set(vm->ta_proto, "Symbol.\037iterator", vv); Prop *vp1 = obj_find_prop(vm->ta_proto, "values"); if (vp1) vp1->enumerable = 0; Prop *vp2 = obj_find_prop(vm->ta_proto, "Symbol.\037iterator"); if (vp2) vp2->enumerable = 0; }
    const char *ta_names[] = { "Uint8Array", "Int8Array", "Uint16Array", "Int16Array", "Uint32Array", "Int32Array", "Float32Array", "Float64Array", "Uint8ClampedArray", "Float16Array", "BigInt64Array", "BigUint64Array" };
    int ta_ids[] = { B_UINT8ARRAY, B_INT8ARRAY, B_UINT16ARRAY, B_INT16ARRAY, B_UINT32ARRAY, B_INT32ARRAY, B_FLOAT32ARRAY, B_FLOAT64ARRAY, B_UINT8CLAMPEDARRAY, B_FLOAT16ARRAY, B_BIGINT64ARRAY, B_BIGUINT64ARRAY };
    for (int ti = 0; ti < 12; ti++) {
        Obj *tc = obj_new(OBJ_NATIVE); tc->native_id = ta_ids[ti]; tc->name = xstrdup(ta_names[ti]);
        tc->proto = vm->ta_ctor;
        Obj *tp = obj_new(OBJ_OBJECT); tp->proto = vm->ta_proto; tp->ta_proto_kind = ti + 1; vm->ta_protos[ti + 1] = tp;
        vm->ta_ctors[ti + 1] = tc;
        obj_set(tc, "prototype", v_obj(tp));
        obj_set(tp, "constructor", v_obj(tc));
        { Prop *cp = obj_find_prop(tp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
        double bpe = ti==0||ti==1||ti==8 ? 1 : ti==2||ti==3||ti==9 ? 2 : (ti==7||ti==10||ti==11) ? 8 : 4; obj_set(tc, "BYTES_PER_ELEMENT", v_num(bpe)); obj_set(tp, "BYTES_PER_ELEMENT", v_num(bpe)); { Prop *bp1 = obj_find_prop(tc, "BYTES_PER_ELEMENT"); if (bp1) { bp1->writable = 0; bp1->enumerable = 0; bp1->configurable = 0; } Prop *bp2 = obj_find_prop(tp, "BYTES_PER_ELEMENT"); if (bp2) { bp2->writable = 0; bp2->enumerable = 0; bp2->configurable = 0; } }
        if (ti == 0) {
            def_native(tc, "fromHex", B_UINT8_FROMHEX);
            def_native(tc, "fromBase64", B_UINT8_FROMBASE64);
            def_native(tp, "toHex", B_TA_TOHEX);
            def_native(tp, "toBase64", B_TA_TOBASE64);
            def_native(tp, "setFromHex", B_UINT8_SETFROMHEX);
            def_native(tp, "setFromBase64", B_UINT8_SETFROMBASE64);
        }
        env_define(g, ta_names[ti], v_obj(tc));
    }
    Obj *blob_proto = obj_new(OBJ_OBJECT); blob_proto->proto = vm->object_proto; vm->blob_proto = blob_proto;
    obj_set(blob_proto, "Symbol.\037toStringTag", v_str("Blob"));
    { Prop *bp = obj_find_prop(blob_proto, "Symbol.\037toStringTag"); if (bp) { bp->writable = 0; bp->enumerable = 0; bp->configurable = 1; } }
    obj_define_accessor(blob_proto, "size", make_native_value(B_BLOB_SIZE_GET, "get size"), v_undef());
    obj_define_accessor(blob_proto, "type", make_native_value(B_BLOB_TYPE_GET, "get type"), v_undef());
    { const char *baks[] = {"size","type",NULL}; for (int bi = 0; baks[bi]; bi++) { Prop *ap = obj_find_prop(blob_proto, baks[bi]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
    def_native(blob_proto, "slice", B_BLOB_SLICE);
    def_native(blob_proto, "text", B_BLOB_TEXT);
    def_native(blob_proto, "arrayBuffer", B_BLOB_ARRAYBUFFER);
    def_native(blob_proto, "bytes", B_BLOB_BYTES);
    def_native(blob_proto, "stream", B_BLOB_STREAM);
    def_native(blob_proto, "textStream", B_BLOB_TEXTSTREAM);
    Obj *blob_ctor = obj_new(OBJ_NATIVE); blob_ctor->native_id = B_BLOB; blob_ctor->name = xstrdup("Blob");
    obj_set(blob_ctor, "prototype", v_obj(blob_proto));
    obj_set(blob_proto, "constructor", v_obj(blob_ctor));
    { Prop *cp = obj_find_prop(blob_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "Blob", v_obj(blob_ctor));
    Obj *file_proto = obj_new(OBJ_OBJECT); file_proto->proto = blob_proto; vm->file_proto = file_proto;
    obj_set(file_proto, "Symbol.\037toStringTag", v_str("File"));
    { Prop *fp = obj_find_prop(file_proto, "Symbol.\037toStringTag"); if (fp) { fp->writable = 0; fp->enumerable = 0; fp->configurable = 1; } }
    obj_define_accessor(file_proto, "name", make_native_value(B_FILE_NAME_GET, "get name"), v_undef());
    obj_define_accessor(file_proto, "lastModified", make_native_value(B_FILE_LAST_MODIFIED_GET, "get lastModified"), v_undef());
    obj_define_accessor(file_proto, "webkitRelativePath", make_native_value(B_FILE_WEBKITREL_GET, "get webkitRelativePath"), v_undef());
    { const char *faks[] = {"name","lastModified","webkitRelativePath",NULL}; for (int fi = 0; faks[fi]; fi++) { Prop *ap = obj_find_prop(file_proto, faks[fi]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
    Obj *file_ctor = obj_new(OBJ_NATIVE); file_ctor->native_id = B_FILE; file_ctor->name = xstrdup("File");
    obj_set(file_ctor, "prototype", v_obj(file_proto));
    obj_set(file_proto, "constructor", v_obj(file_ctor));
    { Prop *cp = obj_find_prop(file_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "File", v_obj(file_ctor));
    Obj *fd_proto = obj_new(OBJ_OBJECT); fd_proto->proto = vm->object_proto; vm->formdata_proto = fd_proto;
    obj_set(fd_proto, "Symbol.\037toStringTag", v_str("FormData"));
    { Prop *fp = obj_find_prop(fd_proto, "Symbol.\037toStringTag"); if (fp) { fp->writable = 0; fp->enumerable = 0; fp->configurable = 1; } }
    def_native(fd_proto, "append", B_FD_APPEND);
    def_native(fd_proto, "get", B_FD_GET);
    def_native(fd_proto, "getAll", B_FD_GETALL);
    def_native(fd_proto, "has", B_FD_HAS);
    def_native(fd_proto, "set", B_FD_SET);
    def_native(fd_proto, "delete", B_FD_DELETE);
    def_native(fd_proto, "entries", B_FD_ENTRIES);
    def_native(fd_proto, "forEach", B_FD_FOREACH);
    def_native(fd_proto, "keys", B_FD_KEYS);
    def_native(fd_proto, "values", B_FD_VALUES);
    def_native(fd_proto, "Symbol.\037iterator", B_FD_ENTRIES);
    obj_set(fd_proto, "Symbol.\037iterator", obj_get(fd_proto, "entries"));
    { Prop *sp = obj_find_prop(fd_proto, "Symbol.\037iterator"); if (sp) sp->enumerable = 0; }
    Obj *fd_ctor = obj_new(OBJ_NATIVE); fd_ctor->native_id = B_FORMDATA; fd_ctor->name = xstrdup("FormData");
    obj_set(fd_ctor, "prototype", v_obj(fd_proto));
    obj_set(fd_proto, "constructor", v_obj(fd_ctor));
    { Prop *cp = obj_find_prop(fd_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "FormData", v_obj(fd_ctor));
    Obj *wr_ctor = obj_new(OBJ_NATIVE); wr_ctor->native_id = B_WEAKREF; wr_ctor->name = xstrdup("WeakRef");
    obj_set(wr_ctor, "prototype", v_obj(vm->weakref_proto));
    obj_set(vm->weakref_proto, "constructor", v_obj(wr_ctor));
    { Prop *cp = obj_find_prop(vm->weakref_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "WeakRef", v_obj(wr_ctor));
    Obj *fin_ctor = obj_new(OBJ_NATIVE); fin_ctor->native_id = B_FINALIZATION_REGISTRY; fin_ctor->name = xstrdup("FinalizationRegistry");
    obj_set(fin_ctor, "prototype", v_obj(vm->finreg_proto));
    obj_set(vm->finreg_proto, "constructor", v_obj(fin_ctor));
    { Prop *cp = obj_find_prop(vm->finreg_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "FinalizationRegistry", v_obj(fin_ctor));

    def_native(vm->array_proto, "toArray", B_ARRAY_TOARRAY);
    def_native(vm->array_proto, "group", B_ARRAY_GROUP);
    def_native(vm->array_proto, "groupToMap", B_ARRAY_GROUPTOMAP);

    def_native(reflect, "getOwnPropertyDescriptor", B_REFLECT_GETOWNDESC);
    def_native(reflect, "get", B_REFLECT_GET);
    def_native(reflect, "set", B_REFLECT_SET);
    def_native(reflect, "has", B_REFLECT_HAS);
    def_native(reflect, "ownKeys", B_REFLECT_OWNKEYS);
    def_native(reflect, "apply", B_REFLECT_APPLY);
    def_native(reflect, "construct", B_REFLECT_CONSTRUCT);
    def_native(reflect, "deleteProperty", B_REFLECT_DELETE);
    def_native(reflect, "defineProperty", B_REFLECT_DEFINE);
    def_native(reflect, "getPrototypeOf", B_REFLECT_GETPROTO);
    def_native(reflect, "setPrototypeOf", B_REFLECT_SETPROTO);
    def_native(reflect, "isExtensible", B_REFLECT_ISEXT); def_native(reflect, "preventExtensions", B_REFLECT_PREVENTEXT);
    obj_define_data(reflect, "Symbol.\037toStringTag", v_str("Reflect"), 0, 0, 1);
    env_define(g, "Reflect", v_obj(reflect));
    ev_ctor->native_id = B_EVENT; ev_ctor->name = xstrdup("Event");
    {
        Obj *etp = obj_new(OBJ_OBJECT); etp->proto = vm->object_proto;
        Obj *etc = obj_new(OBJ_NATIVE); etc->native_id = B_EVENTTARGET; etc->name = xstrdup("EventTarget");
        obj_set(etc, "prototype", v_obj(etp)); obj_set(etp, "constructor", v_obj(etc)); obj_set(etp, "Symbol.\037toStringTag", v_str("EventTarget"));
        obj_set(etp, "addEventListener", make_native_value(B_ET_ADD, "addEventListener")); obj_set(etp, "removeEventListener", make_native_value(B_ET_REMOVE, "removeEventListener")); obj_set(etp, "dispatchEvent", make_native_value(B_ET_DISPATCH, "dispatchEvent"));
        vm->event_target_proto = etp; env_define(g, "EventTarget", v_obj(etc));
        Value acv = env_get(g, "AbortController"), asv = env_get(g, "AbortSignal");
        Obj *acp = obj_new(OBJ_OBJECT); acp->proto = vm->object_proto; obj_set(acp, "Symbol.\037toStringTag", v_str("AbortController")); def_native(acp, "abort", B_ABORT_ABORT);
        obj_define_accessor(acp, "signal", make_native_value(B_AC_SIGNAL_GET, "get signal"), v_undef());
        Obj *asp = obj_new(OBJ_OBJECT); asp->proto = etp; obj_set(asp, "Symbol.\037toStringTag", v_str("AbortSignal")); obj_set(asp, "constructor", asv);
        obj_define_accessor(asp, "aborted", make_native_value(B_AS_ABORTED_GET, "get aborted"), v_undef());
        obj_define_accessor(asp, "reason", make_native_value(B_AS_REASON_GET, "get reason"), v_undef());
        obj_define_accessor(asp, "onabort", make_native_value(B_AS_ONABORT_GET, "get onabort"), make_native_value(B_AS_ONABORT_SET, "set onabort"));
        def_native(asp, "throwIfAborted", B_AS_THROWIF);
        vm->abort_signal_proto = asp; vm->abort_controller_proto = acp;
        if (acv.t == V_OBJ) { obj_set(acv.u.o, "prototype", v_obj(acp)); obj_set(acp, "constructor", acv); }
        if (asv.t == V_OBJ) obj_set(asv.u.o, "prototype", v_obj(asp));
        Value reqc = env_get(g, "Request"); if (reqc.t == V_OBJ) { Value rp = get_property(vm, reqc, "prototype"); if (rp.t == V_OBJ) obj_set(rp.u.o, "signal", abort_signal_new(vm)); }
    }
    {
        Obj *evp = obj_new(OBJ_OBJECT); evp->proto = vm->object_proto;
        obj_set(ev_ctor, "prototype", v_obj(evp)); obj_set(evp, "constructor", v_obj(ev_ctor));
        obj_set(evp, "Symbol.\037toStringTag", v_str("Event"));
        obj_set(ev_ctor, "NONE", v_num(0)); obj_set(ev_ctor, "CAPTURING_PHASE", v_num(1)); obj_set(ev_ctor, "AT_TARGET", v_num(2)); obj_set(ev_ctor, "BUBBLING_PHASE", v_num(3));
        obj_set(evp, "NONE", v_num(0)); obj_set(evp, "CAPTURING_PHASE", v_num(1)); obj_set(evp, "AT_TARGET", v_num(2)); obj_set(evp, "BUBBLING_PHASE", v_num(3));
        def_native(evp, "preventDefault", B_EVENT_PREVENT); def_native(evp, "stopPropagation", B_EVENT_STOP); def_native(evp, "stopImmediatePropagation", B_EVENT_STOPIMMEDIATE);
        def_native(evp, "composedPath", B_EV_COMPOSED); def_native(evp, "getModifierState", B_EV_MOD); def_native(evp, "getCoalescedEvents", B_EV_COALESCED); def_native(evp, "getPredictedEvents", B_EV_COALESCED);
        def_native(evp, "initEvent", B_EVENT_INIT); def_native(evp, "initCustomEvent", B_EVENT_INIT); def_native(evp, "initUIEvent", B_EVENT_INIT); def_native(evp, "initMouseEvent", B_EVENT_INIT); def_native(evp, "initKeyboardEvent", B_EVENT_INIT);
        obj_define_accessor(evp, "type", make_native_value(B_EV_TYPE_GET, "get type"), v_undef());
        obj_define_accessor(evp, "bubbles", make_native_value(B_EV_BUBBLES_GET, "get bubbles"), v_undef());
        obj_define_accessor(evp, "cancelable", make_native_value(B_EV_CANCELABLE_GET, "get cancelable"), v_undef());
        obj_define_accessor(evp, "composed", make_native_value(B_EV_COMPOSED_GET, "get composed"), v_undef());
        obj_define_accessor(evp, "currentTarget", make_native_value(B_EV_CURRENTTARGET_GET, "get currentTarget"), v_undef());
        obj_define_accessor(evp, "defaultPrevented", make_native_value(B_EV_DEFAULTPREVENTED_GET, "get defaultPrevented"), v_undef());
        obj_define_accessor(evp, "eventPhase", make_native_value(B_EV_EVENTPHASE_GET, "get eventPhase"), v_undef());
        obj_define_accessor(evp, "isTrusted", make_native_value(B_EV_ISTRUSTED_GET, "get isTrusted"), v_undef());
        obj_define_accessor(evp, "returnValue", make_native_value(B_EV_RETURNVALUE_GET, "get returnValue"), v_undef());
        obj_define_accessor(evp, "srcElement", make_native_value(B_EV_SRCELEMENT_GET, "get srcElement"), v_undef());
        obj_define_accessor(evp, "target", make_native_value(B_EV_TARGET_GET, "get target"), v_undef());
        obj_define_accessor(evp, "timeStamp", make_native_value(B_EV_TIMESTAMP_GET, "get timeStamp"), v_undef());
        obj_define_accessor(evp, "cancelBubble", make_native_value(B_EV_CANCELBUBBLE_GET, "get cancelBubble"), v_undef());
        { const char *evaks[] = {"type","bubbles","cancelable","composed","currentTarget","defaultPrevented","eventPhase","isTrusted","returnValue","srcElement","target","timeStamp","cancelBubble",NULL}; for (int ei = 0; evaks[ei]; ei++) { Prop *ap = obj_find_prop(evp, evaks[ei]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
        vm->event_proto = evp;
    }
    env_define(g, "Event", v_obj(ev_ctor));
    {
        const char *evnames[] = { "CustomEvent", "ErrorEvent", "MessageEvent", "CloseEvent", "ProgressEvent", "StorageEvent", "PopStateEvent", "HashChangeEvent", "KeyboardEvent", "MouseEvent", "TouchEvent", "PointerEvent", "DragEvent", "ClipboardEvent", "WheelEvent", "FocusEvent", "InputEvent", "SubmitEvent", "AnimationEvent", "TransitionEvent", "MediaQueryListEvent", "SecurityPolicyViolationEvent", "PromiseRejectionEvent" };
        for (size_t ei = 0; ei < sizeof(evnames)/sizeof(evnames[0]); ei++) {
            Obj *ec = obj_new(OBJ_NATIVE); ec->native_id = B_CUSTOMEVENT; ec->name = xstrdup(evnames[ei]);
            Obj *ep = obj_new(OBJ_OBJECT); ep->proto = vm->event_proto; obj_set(ec, "prototype", v_obj(ep)); obj_set(ep, "constructor", v_obj(ec)); obj_set(ep, "Symbol.\037toStringTag", v_str(evnames[ei]));
            if (!strcmp(evnames[ei], "CustomEvent")) {
                vm->custom_event_proto = ep;
                obj_define_accessor(ep, "detail", make_native_value(B_CUSTOMEVENT_DETAIL_GET, "get detail"), v_undef());
                Prop *dp = obj_find_prop(ep, "detail"); if (dp) { dp->enumerable = 0; dp->configurable = 1; }
            }
            env_define(g, evnames[ei], v_obj(ec));
        }
        Obj *pe = obj_new(OBJ_NATIVE); pe->native_id = B_CTOR_GENERIC; pe->name = xstrdup("PerformanceEntry"); env_define(g, "PerformanceEntry", v_obj(pe));
        Obj *pm = obj_new(OBJ_NATIVE); pm->native_id = B_CTOR_GENERIC; pm->name = xstrdup("PerformanceMark"); env_define(g, "PerformanceMark", v_obj(pm));
        Obj *pme = obj_new(OBJ_NATIVE); pme->native_id = B_CTOR_GENERIC; pme->name = xstrdup("PerformanceMeasure"); env_define(g, "PerformanceMeasure", v_obj(pme));
        Obj *ib = obj_new(OBJ_NATIVE); ib->native_id = B_IMAGE_CTOR; ib->name = xstrdup("ImageBitmap"); env_define(g, "ImageBitmap", v_obj(ib));
        Obj *cr = obj_new(OBJ_NATIVE); cr->native_id = B_CSSSHEET; cr->name = xstrdup("CSSRule"); env_define(g, "CSSRule", v_obj(cr));
        Obj *csr = obj_new(OBJ_NATIVE); csr->native_id = B_CSSSHEET; csr->name = xstrdup("CSSStyleRule"); env_define(g, "CSSStyleRule", v_obj(csr));
        Obj *crl = obj_new(OBJ_NATIVE); crl->native_id = B_CTOR_GENERIC; crl->name = xstrdup("CSSRuleList"); env_define(g, "CSSRuleList", v_obj(crl));
        Obj *ss = obj_new(OBJ_NATIVE); ss->native_id = B_CSSSHEET; ss->name = xstrdup("StyleSheet"); env_define(g, "StyleSheet", v_obj(ss));


    }
    {
        struct { const char *name; int id; } ctors[] = {
            {"Node", B_DOM_CTOR_NODE}, {"Element", B_DOM_CTOR_ELEMENT}, {"HTMLElement", B_DOM_CTOR_HTMLELEMENT},
            {"Attr", B_DOM_CTOR_ATTR}, {"CharacterData", B_CTOR_GENERIC}, {"Text", B_DOM_CTOR_TEXT}, {"Comment", B_DOM_CTOR_COMMENT},
            {"CDATASection", B_CTOR_GENERIC}, {"ProcessingInstruction", B_CTOR_GENERIC}, {"DocumentType", B_CTOR_GENERIC},
            {"XMLDocument", B_CTOR_GENERIC}, {"SVGDocument", B_CTOR_GENERIC},
            {"DocumentFragment", B_DOM_CTOR_FRAGMENT}, {"ShadowRoot", B_DOM_CTOR_SHADOWROOT},
            {"Range", B_DOM_CTOR_RANGE}, {"Selection", B_DOM_CTOR_SELECTION},
            {"CSSStyleSheet", B_CSSSHEET}, {"CSSStyleDeclaration", B_CSSTYLE}, {"MediaQueryList", B_MQL},
            {"Storage", B_STORAGE_CTOR}, {"Notification", B_NOTIF_CTOR}, {"Worker", B_WORKER_CTOR}, {"SharedWorker", B_WORKER_CTOR},
            {"DOMPoint", B_POINT_CTOR}, {"DOMPointReadOnly", B_POINT_READONLY_CTOR}, {"DOMQuad", B_QUAD_CTOR}, {"DOMRect", B_RECT_CTOR}, {"DOMRectReadOnly", B_RECT_CTOR}, {"DOMMatrix", B_MATRIX_CTOR}, {"DOMMatrixReadOnly", B_MATRIX_CTOR}
        };
        for (size_t i = 0; i < sizeof(ctors)/sizeof(ctors[0]); i++) {
            Obj *c = obj_new(OBJ_NATIVE); c->native_id = ctors[i].id; c->name = xstrdup(ctors[i].name);
            Obj *p = obj_new(OBJ_OBJECT);
            obj_set(c, "prototype", v_obj(p));
            if (ctors[i].id == B_POINT_CTOR || ctors[i].id == B_POINT_READONLY_CTOR) def_native(c, "fromPoint", B_POINT_FROMPOINT);
            if (ctors[i].id == B_RECT_CTOR) def_native(c, "fromRect", B_RECT_FROMRECT);
            if (ctors[i].id == B_MATRIX_CTOR) { def_native(c, "fromMatrix", B_MATRIX_CTOR); def_native(c, "fromFloat32Array", B_MATRIX_CTOR); def_native(c, "fromFloat64Array", B_MATRIX_CTOR); }
            if (ctors[i].id == B_QUAD_CTOR) { def_native(c, "fromRect", B_QUAD_FROMRECT); def_native(c, "fromQuad", B_QUAD_FROMQUAD); }
            if (!strcmp(ctors[i].name, "Node")) vm->node_proto = p;
            if (!strcmp(ctors[i].name, "Element")) vm->element_proto = p;
            if (!strcmp(ctors[i].name, "HTMLElement")) vm->html_proto = p;
            if (!strcmp(ctors[i].name, "Attr")) vm->attr_proto = p;
            if (!strcmp(ctors[i].name, "CharacterData")) vm->character_data_proto = p;
            if (!strcmp(ctors[i].name, "Text")) vm->text_proto = p;
            if (!strcmp(ctors[i].name, "Comment")) vm->comment_proto = p;
            if (!strcmp(ctors[i].name, "CDATASection")) vm->cdata_proto = p;
            if (!strcmp(ctors[i].name, "ProcessingInstruction")) vm->pi_proto = p;
            if (!strcmp(ctors[i].name, "DocumentType")) vm->doctype_proto = p;
            if (!strcmp(ctors[i].name, "XMLDocument")) vm->xmldoc_proto = p;
            if (!strcmp(ctors[i].name, "SVGDocument")) vm->svgdoc_proto = p;
            if (!strcmp(ctors[i].name, "DocumentFragment")) vm->fragment_proto = p;
            if (!strcmp(ctors[i].name, "ShadowRoot")) vm->shadow_proto = p;
            obj_set(p, "constructor", v_obj(c));
            if (ctors[i].id == B_DOM_CTOR_NODE) {
                obj_set(p, "ELEMENT_NODE", v_num(1)); obj_set(p, "ATTRIBUTE_NODE", v_num(2)); obj_set(p, "TEXT_NODE", v_num(3)); obj_set(p, "CDATA_SECTION_NODE", v_num(4)); obj_set(p, "PROCESSING_INSTRUCTION_NODE", v_num(7)); obj_set(p, "COMMENT_NODE", v_num(8)); obj_set(p, "DOCUMENT_NODE", v_num(9)); obj_set(p, "DOCUMENT_TYPE_NODE", v_num(10)); obj_set(p, "DOCUMENT_FRAGMENT_NODE", v_num(11));
            }
            if (ctors[i].id == B_NOTIF_CTOR) { obj_set(c, "permission", v_str("granted")); obj_set(p, "permission", v_str("granted")); }
            env_define(g, ctors[i].name, v_obj(c));
        }
        if (vm->element_proto && vm->node_proto) vm->element_proto->proto = vm->node_proto;
        if (vm->html_proto && vm->element_proto) vm->html_proto->proto = vm->element_proto;
        if (vm->attr_proto && vm->node_proto) vm->attr_proto->proto = vm->node_proto;
        if (vm->doctype_proto && vm->node_proto) vm->doctype_proto->proto = vm->node_proto;
        if (vm->character_data_proto && vm->node_proto) vm->character_data_proto->proto = vm->node_proto;
        if (vm->text_proto && vm->character_data_proto) vm->text_proto->proto = vm->character_data_proto;
        if (vm->comment_proto && vm->character_data_proto) vm->comment_proto->proto = vm->character_data_proto;
        if (vm->cdata_proto && vm->text_proto) vm->cdata_proto->proto = vm->text_proto;
        if (vm->pi_proto && vm->character_data_proto) vm->pi_proto->proto = vm->character_data_proto;
        if (vm->fragment_proto && vm->node_proto) vm->fragment_proto->proto = vm->node_proto;
        if (vm->shadow_proto && vm->fragment_proto) vm->shadow_proto->proto = vm->fragment_proto;
        {
            Value ev = env_get(g, "Element");
            if (ev.t == V_OBJ) {
                Obj *ep = vm->element_proto;
                const char *nms[2] = { "SVGElement", "MathMLElement" };
                for (int si = 0; si < 2; si++) {
                    Obj *sc = obj_new(OBJ_NATIVE); sc->native_id = B_CTOR_GENERIC; sc->name = xstrdup(nms[si]);
                    Obj *sp = obj_new(OBJ_OBJECT); sp->proto = ep;
                    obj_set(sc, "prototype", v_obj(sp)); obj_set(sp, "constructor", v_obj(sc));
                    obj_set(sp, "Symbol.\037toStringTag", v_str(nms[si]));
                    if (si == 0) vm->svg_proto = sp; else vm->mathml_proto = sp;
                    env_define(g, nms[si], v_obj(sc));
                }
            }
        }
        struct { const char *name; int id; } streams[] = {
            {"ReadableStream", B_READABLESTREAM}, {"WritableStream", B_WRITABLESTREAM}, {"TransformStream", B_TRANSFORMSTREAM},
            {"TextEncoderStream", B_TES_CTOR}, {"TextDecoderStream", B_TDS_CTOR}, {"CompressionStream", B_CS_CTOR}, {"DecompressionStream", B_DS_CTOR}
        };
        for (size_t i = 0; i < sizeof(streams)/sizeof(streams[0]); i++) {
            Obj *c = obj_new(OBJ_NATIVE); c->native_id = streams[i].id; c->name = xstrdup(streams[i].name);
            Obj *p = obj_new(OBJ_OBJECT);
            p->proto = vm->object_proto;
            obj_set(p, "locked", v_bool(0));
            if (streams[i].id == B_READABLESTREAM) {
                def_native(p, "cancel", B_RS_CANCEL);
                def_native(p, "getReader", B_RS_GETREADER);
                def_native(p, "pipeThrough", B_RS_PIPE_THROUGH);
                def_native(p, "pipeTo", B_RS_PIPE_TO);
                def_native(p, "tee", B_RS_TEE);
                def_native(p, "values", B_RS_VALUES);
                def_native(p, "Symbol.\037asyncIterator", B_RS_VALUES);
                def_native(p, "[Symbol.asyncIterator]", B_RS_VALUES);
                def_native(c, "from", B_RS_FROM);
                def_native(c, "of", B_ITER_CONCAT);
            } else if (streams[i].id == B_WRITABLESTREAM) {
                def_native(p, "abort", B_WS_ABORT_OP);
                def_native(p, "close", B_WS_CLOSE_OP);
                def_native(p, "getWriter", B_WS_GETWRITER);
            } else if (streams[i].id == B_TRANSFORMSTREAM) {
                obj_define_accessor(p, "readable", make_native_value(B_TS_READABLE_GET, "get readable"), v_undef());
                { Prop *ap = obj_find_prop(p, "readable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                obj_define_accessor(p, "writable", make_native_value(B_TS_WRITABLE_GET, "get writable"), v_undef());
                { Prop *ap = obj_find_prop(p, "writable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            } else if (streams[i].id == B_TES_CTOR || streams[i].id == B_TDS_CTOR) {
                int is_te = streams[i].id == B_TES_CTOR;
                obj_define_accessor(p, "readable", make_native_value(is_te ? B_TES_READABLE_GET : B_TDS_READABLE_GET, "get readable"), v_undef());
                { Prop *ap = obj_find_prop(p, "readable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                obj_define_accessor(p, "writable", make_native_value(is_te ? B_TES_WRITABLE_GET : B_TDS_WRITABLE_GET, "get writable"), v_undef());
                { Prop *ap = obj_find_prop(p, "writable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                obj_define_accessor(p, "encoding", make_native_value(is_te ? B_TES_ENCODING_GET : B_TDS_ENCODING_GET, "get encoding"), v_undef());
                { Prop *ap = obj_find_prop(p, "encoding"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                if (!is_te) {
                    obj_define_accessor(p, "fatal", make_native_value(B_TDS_FATAL_GET, "get fatal"), v_undef());
                    { Prop *ap = obj_find_prop(p, "fatal"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                    obj_define_accessor(p, "ignoreBOM", make_native_value(B_TDS_IGNORE_BOM_GET, "get ignoreBOM"), v_undef());
                    { Prop *ap = obj_find_prop(p, "ignoreBOM"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                }
            } else if (streams[i].id == B_CS_CTOR || streams[i].id == B_DS_CTOR) {
                int is_cs = streams[i].id == B_CS_CTOR;
                obj_define_accessor(p, "readable", make_native_value(is_cs ? B_CS_READABLE_GET : B_DS_READABLE_GET, "get readable"), v_undef());
                { Prop *ap = obj_find_prop(p, "readable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                obj_define_accessor(p, "writable", make_native_value(is_cs ? B_CS_WRITABLE_GET : B_DS_WRITABLE_GET, "get writable"), v_undef());
                { Prop *ap = obj_find_prop(p, "writable"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
                obj_define_accessor(p, "format", make_native_value(is_cs ? B_CS_FORMAT_GET : B_DS_FORMAT_GET, "get format"), v_undef());
                { Prop *ap = obj_find_prop(p, "format"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            } else {
                obj_set(p, "readable", v_null());
                obj_set(p, "writable", v_null());
                obj_set(p, "encoding", v_str("utf-8"));
                obj_set(p, "format", v_str("gzip"));
            }
            obj_set(c, "prototype", v_obj(p));
            obj_set(p, "constructor", v_obj(c));
            { Prop *cp = obj_find_prop(p, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(p, "Symbol.\037toStringTag", v_str(streams[i].name));
            { Prop *tp = obj_find_prop(p, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            if (streams[i].id == B_READABLESTREAM) {
                obj_define_accessor(p, "locked", make_native_value(B_RS_LOCKED_GET, "get locked"), v_undef());
                Prop *lp = obj_find_prop(p, "locked"); if (lp) { lp->writable = 0; lp->enumerable = 0; lp->configurable = 1; }
            } else if (streams[i].id == B_WRITABLESTREAM) {
                obj_define_accessor(p, "locked", make_native_value(B_WS_LOCKED_GET, "get locked"), v_undef());
                Prop *lp = obj_find_prop(p, "locked"); if (lp) { lp->writable = 0; lp->enumerable = 0; lp->configurable = 1; }
            }
            env_define(g, streams[i].name, v_obj(c));
        }
        {
            Obj *rcc = obj_new(OBJ_NATIVE); rcc->native_id = B_RS_CTL_CTOR; rcc->name = xstrdup("ReadableStreamDefaultController");
            Obj *rcp = obj_new(OBJ_OBJECT); rcp->proto = vm->object_proto;
            def_native(rcp, "enqueue", B_RS_ENQ); def_native(rcp, "close", B_RS_CLOSE); def_native(rcp, "error", B_RS_ERROR);
            obj_define_accessor(rcp, "desiredSize", make_native_value(B_RS_CTL_DESIRED_GET, "get desiredSize"), v_undef());
            { Prop *ap = obj_find_prop(rcp, "desiredSize"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_set(rcc, "prototype", v_obj(rcp)); obj_set(rcp, "constructor", v_obj(rcc));
            { Prop *cp = obj_find_prop(rcp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(rcp, "Symbol.\037toStringTag", v_str("ReadableStreamDefaultController"));
            { Prop *tp = obj_find_prop(rcp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "ReadableStreamDefaultController", v_obj(rcc));
        }
        {
            Obj *wcc = obj_new(OBJ_NATIVE); wcc->native_id = B_WS_CTL_CTOR; wcc->name = xstrdup("WritableStreamDefaultController");
            Obj *wcp = obj_new(OBJ_OBJECT); wcp->proto = vm->object_proto;
            def_native(wcp, "error", B_WS_CTL_ERROR);
            obj_set(wcc, "prototype", v_obj(wcp)); obj_set(wcp, "constructor", v_obj(wcc));
            { Prop *cp = obj_find_prop(wcp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(wcp, "Symbol.\037toStringTag", v_str("WritableStreamDefaultController"));
            { Prop *tp = obj_find_prop(wcp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "WritableStreamDefaultController", v_obj(wcc));
        }
        {
            Obj *tcc = obj_new(OBJ_NATIVE); tcc->native_id = B_TS_CTL_CTOR; tcc->name = xstrdup("TransformStreamDefaultController");
            Obj *tcp = obj_new(OBJ_OBJECT); tcp->proto = vm->object_proto;
            def_native(tcp, "enqueue", B_TS_CTL_ENQ); def_native(tcp, "close", B_TS_CTL_CLOSE); def_native(tcp, "terminate", B_TS_CTL_TERM); def_native(tcp, "error", B_TS_CTL_ERR);
            obj_define_accessor(tcp, "desiredSize", make_native_value(B_TS_CTL_DESIRED_GET, "get desiredSize"), v_undef());
            { Prop *ap = obj_find_prop(tcp, "desiredSize"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_set(tcc, "prototype", v_obj(tcp)); obj_set(tcp, "constructor", v_obj(tcc));
            { Prop *cp = obj_find_prop(tcp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(tcp, "Symbol.\037toStringTag", v_str("TransformStreamDefaultController"));
            { Prop *tp = obj_find_prop(tcp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "TransformStreamDefaultController", v_obj(tcc));
        }
        {
            Obj *rrc = obj_new(OBJ_NATIVE); rrc->native_id = B_RS_READER_CTOR; rrc->name = xstrdup("ReadableStreamDefaultReader");
            Obj *rrp = obj_new(OBJ_OBJECT);
            def_native(rrp, "read", B_RS_READ); def_native(rrp, "cancel", B_RS_READER_CANCEL); def_native(rrp, "releaseLock", B_RS_RELEASE_LOCK);
            obj_define_accessor(rrp, "closed", make_native_value(B_RS_READER_CLOSED_GET, "get closed"), v_undef());
            obj_set(rrc, "prototype", v_obj(rrp)); obj_set(rrp, "constructor", v_obj(rrc));
            { Prop *cp = obj_find_prop(rrp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(rrp, "Symbol.\037toStringTag", v_str("ReadableStreamDefaultReader"));
            { Prop *tp = obj_find_prop(rrp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "ReadableStreamDefaultReader", v_obj(rrc));
        }
        {
            Obj *rbc = obj_new(OBJ_NATIVE); rbc->native_id = B_RBSC_CTOR; rbc->name = xstrdup("ReadableByteStreamController");
            Obj *rbp = obj_new(OBJ_OBJECT); rbp->proto = vm->object_proto;
            def_native(rbp, "enqueue", B_RBSC_ENQ); def_native(rbp, "close", B_RBSC_CLOSE); def_native(rbp, "error", B_RBSC_ERR);
            obj_define_accessor(rbp, "desiredSize", make_native_value(B_RBSC_DESIRED_GET, "get desiredSize"), v_undef());
            { Prop *ap = obj_find_prop(rbp, "desiredSize"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_define_accessor(rbp, "byobRequest", make_native_value(B_RBSC_BYOBREQ_GET, "get byobRequest"), v_undef());
            { Prop *ap = obj_find_prop(rbp, "byobRequest"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_set(rbc, "prototype", v_obj(rbp)); obj_set(rbp, "constructor", v_obj(rbc));
            { Prop *cp = obj_find_prop(rbp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(rbp, "Symbol.\037toStringTag", v_str("ReadableByteStreamController"));
            { Prop *tp = obj_find_prop(rbp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "ReadableByteStreamController", v_obj(rbc));
        }
        {
            Obj *brc = obj_new(OBJ_NATIVE); brc->native_id = B_BYOB_READER_CTOR; brc->name = xstrdup("ReadableStreamBYOBReader");
            Obj *brp = obj_new(OBJ_OBJECT); brp->proto = vm->object_proto;
            def_native(brp, "read", B_BYOB_READ); def_native(brp, "cancel", B_RS_READER_CANCEL); def_native(brp, "releaseLock", B_RS_RELEASE_LOCK);
            obj_define_accessor(brp, "closed", make_native_value(B_RS_READER_CLOSED_GET, "get closed"), v_undef());
            { Prop *ap = obj_find_prop(brp, "closed"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_set(brc, "prototype", v_obj(brp)); obj_set(brp, "constructor", v_obj(brc));
            { Prop *cp = obj_find_prop(brp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(brp, "Symbol.\037toStringTag", v_str("ReadableStreamBYOBReader"));
            { Prop *tp = obj_find_prop(brp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "ReadableStreamBYOBReader", v_obj(brc));
        }
        {
            Obj *bqc = obj_new(OBJ_NATIVE); bqc->native_id = B_BYOB_REQ_CTOR; bqc->name = xstrdup("ReadableStreamBYOBRequest");
            Obj *bqp = obj_new(OBJ_OBJECT); bqp->proto = vm->object_proto;
            def_native(bqp, "respond", B_BYOB_REQ_RESPOND); def_native(bqp, "respondWithNewView", B_BYOB_REQ_RESPOND_NEW);
            obj_define_accessor(bqp, "view", make_native_value(B_BYOB_REQ_VIEW_GET, "get view"), v_undef());
            { Prop *ap = obj_find_prop(bqp, "view"); if (ap) { ap->enumerable = 0; ap->configurable = 1; } }
            obj_set(bqc, "prototype", v_obj(bqp)); obj_set(bqp, "constructor", v_obj(bqc));
            { Prop *cp = obj_find_prop(bqp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(bqp, "Symbol.\037toStringTag", v_str("ReadableStreamBYOBRequest"));
            { Prop *tp = obj_find_prop(bqp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "ReadableStreamBYOBRequest", v_obj(bqc));
        }
        {
            Obj *wrc = obj_new(OBJ_NATIVE); wrc->native_id = B_WS_WRITER_CTOR; wrc->name = xstrdup("WritableStreamDefaultWriter");
            Obj *wrp = obj_new(OBJ_OBJECT);
            def_native(wrp, "write", B_WS_WRITE_OP); def_native(wrp, "close", B_WS_CLOSE_OP); def_native(wrp, "abort", B_WS_ABORT_OP); def_native(wrp, "releaseLock", B_WS_RELEASE_LOCK);
            obj_define_accessor(wrp, "closed", make_native_value(B_WS_WRITER_CLOSED_GET, "get closed"), v_undef());
            obj_define_accessor(wrp, "ready", make_native_value(B_WS_WRITER_READY_GET, "get ready"), v_undef());
            obj_define_accessor(wrp, "desiredSize", make_native_value(B_WS_WRITER_DESIRED_GET, "get desiredSize"), v_undef());
            obj_set(wrc, "prototype", v_obj(wrp)); obj_set(wrp, "constructor", v_obj(wrc));
            { Prop *cp = obj_find_prop(wrp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(wrp, "Symbol.\037toStringTag", v_str("WritableStreamDefaultWriter"));
            { Prop *tp = obj_find_prop(wrp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, "WritableStreamDefaultWriter", v_obj(wrc));
        }
        {
            Value nv = env_get(g, "Node"), ev = env_get(g, "Element"), hv = env_get(g, "HTMLElement");
            Obj *nodep = obj_new(OBJ_OBJECT);
            struct { const char *name; int id; } pm[] = {
                {"appendChild", B_DOM_APPEND_CHILD}, {"getElementsByTagName", B_DOM_GETBYTAG}, {"getElementsByClassName", B_DOM_GETBYCLASS},
                {"querySelector", B_DOM_QS}, {"querySelectorAll", B_DOM_QSA}, {"append", B_DOM_APPEND}, {"prepend", B_DOM_PREPEND},
                {"remove", B_DOM_REMOVE_EL}, {"removeChild", B_DOM_REMOVECHILD}, {"insertBefore", B_DOM_INSERTBEFORE},
                {"replaceChildren", B_DOM_REPLACECHILDREN}, {"contains", B_DOM_CONTAINS}, {"cloneNode", B_DOM_CLONE},
                {"setAttribute", B_DOM_SETATTR}, {"getAttribute", B_DOM_GETATTR}, {"hasAttribute", B_DOM_HASATTR}, {"removeAttribute", B_DOM_RM_ATTR},
                {"replaceWith", B_DOM_REPLACEWITH}, {"before", B_DOM_BEFORE}, {"after", B_DOM_AFTER}, {"closest", B_DOM_CLOSEST}, {"matches", B_DOM_MATCHES}
            };
            for (size_t i = 0; i < sizeof(pm)/sizeof(pm[0]); i++) def_native(nodep, pm[i].name, pm[i].id);
            obj_set(nodep, "ELEMENT_NODE", v_num(1)); obj_set(nodep, "ATTRIBUTE_NODE", v_num(2)); obj_set(nodep, "TEXT_NODE", v_num(3)); obj_set(nodep, "CDATA_SECTION_NODE", v_num(4)); obj_set(nodep, "PROCESSING_INSTRUCTION_NODE", v_num(7)); obj_set(nodep, "COMMENT_NODE", v_num(8)); obj_set(nodep, "DOCUMENT_NODE", v_num(9)); obj_set(nodep, "DOCUMENT_TYPE_NODE", v_num(10)); obj_set(nodep, "DOCUMENT_FRAGMENT_NODE", v_num(11));
            obj_set(nodep, "DOCUMENT_POSITION_DISCONNECTED", v_num(1)); obj_set(nodep, "DOCUMENT_POSITION_PRECEDING", v_num(2)); obj_set(nodep, "DOCUMENT_POSITION_FOLLOWING", v_num(4)); obj_set(nodep, "DOCUMENT_POSITION_CONTAINS", v_num(8)); obj_set(nodep, "DOCUMENT_POSITION_CONTAINED_BY", v_num(16)); obj_set(nodep, "DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC", v_num(32));
            if (nv.t == V_OBJ) { Obj *nc = nv.u.o; obj_set(nc, "ELEMENT_NODE", v_num(1)); obj_set(nc, "ATTRIBUTE_NODE", v_num(2)); obj_set(nc, "TEXT_NODE", v_num(3)); obj_set(nc, "CDATA_SECTION_NODE", v_num(4)); obj_set(nc, "PROCESSING_INSTRUCTION_NODE", v_num(7)); obj_set(nc, "COMMENT_NODE", v_num(8)); obj_set(nc, "DOCUMENT_NODE", v_num(9)); obj_set(nc, "DOCUMENT_TYPE_NODE", v_num(10)); obj_set(nc, "DOCUMENT_FRAGMENT_NODE", v_num(11)); obj_set(nc, "DOCUMENT_POSITION_DISCONNECTED", v_num(1)); obj_set(nc, "DOCUMENT_POSITION_PRECEDING", v_num(2)); obj_set(nc, "DOCUMENT_POSITION_FOLLOWING", v_num(4)); obj_set(nc, "DOCUMENT_POSITION_CONTAINS", v_num(8)); obj_set(nc, "DOCUMENT_POSITION_CONTAINED_BY", v_num(16)); obj_set(nc, "DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC", v_num(32)); }
            def_native(nodep, "normalize", B_DOM_NORMALIZE);
            if (vm->character_data_proto) { def_native(vm->character_data_proto, "appendData", B_CD_APPEND); def_native(vm->character_data_proto, "deleteData", B_CD_DELETE); def_native(vm->character_data_proto, "insertData", B_CD_INSERT); def_native(vm->character_data_proto, "replaceData", B_CD_REPLACE); def_native(vm->character_data_proto, "substringData", B_CD_SUBSTR); obj_define_accessor(vm->character_data_proto, "length", make_native_value(B_CD_LENGTH_GET, "get length"), v_undef()); }
            if (vm->text_proto) { def_native(vm->text_proto, "splitText", B_DOM_SPLITTEXT); obj_define_accessor(vm->text_proto, "wholeText", make_native_value(B_CD_WHOLETEXT_GET, "get wholeText"), v_undef()); }
            Obj *elemp = obj_new(OBJ_OBJECT); elemp->proto = nodep;
            Obj *htmlp = obj_new(OBJ_OBJECT); htmlp->proto = elemp;
            if (nv.t == V_OBJ) { obj_set(nv.u.o, "prototype", v_obj(nodep)); obj_set(nodep, "constructor", nv); nodep->proto = vm->event_target_proto; vm->node_proto = nodep; }
            if (ev.t == V_OBJ) { obj_set(ev.u.o, "prototype", v_obj(elemp)); obj_set(elemp, "constructor", ev); vm->element_proto = elemp; }
            if (hv.t == V_OBJ) { obj_set(hv.u.o, "prototype", v_obj(htmlp)); obj_set(htmlp, "constructor", hv); vm->html_proto = htmlp; }
            if (vm->svg_proto) vm->svg_proto->proto = vm->element_proto;
            if (vm->mathml_proto) vm->mathml_proto->proto = vm->element_proto;
            if (vm->attr_proto) vm->attr_proto->proto = vm->node_proto;
            if (vm->doctype_proto) vm->doctype_proto->proto = vm->node_proto;
            if (vm->character_data_proto) vm->character_data_proto->proto = vm->node_proto;
            if (vm->text_proto) vm->text_proto->proto = vm->character_data_proto ? vm->character_data_proto : vm->node_proto;
            if (vm->comment_proto) vm->comment_proto->proto = vm->character_data_proto ? vm->character_data_proto : vm->node_proto;
            if (vm->cdata_proto) vm->cdata_proto->proto = vm->text_proto ? vm->text_proto : vm->node_proto;
            if (vm->pi_proto) vm->pi_proto->proto = vm->character_data_proto ? vm->character_data_proto : vm->node_proto;
            if (vm->fragment_proto) vm->fragment_proto->proto = vm->node_proto;
            if (vm->shadow_proto) vm->shadow_proto->proto = vm->fragment_proto;
            Obj *caches = obj_new(OBJ_OBJECT);
            def_native(caches, "open", B_CACHE_OPEN); def_native(caches, "keys", B_CACHE_KEYS); def_native(caches, "delete", B_CACHE_DELETE); def_native(caches, "match", B_CACHE_MATCH); def_native(caches, "has", B_CACHE_HAS);
            env_define(g, "caches", v_obj(caches));
            Obj *idb = obj_new(OBJ_OBJECT);
            def_native(idb, "open", B_IDB_OPEN); def_native(idb, "deleteDatabase", B_IDB_DELETE_DB); def_native(idb, "databases", B_IDB_DATABASES); def_native(idb, "cmp", B_DOM_NOOP);
            env_define(g, "indexedDB", v_obj(idb));
            Obj *idbkr = obj_new(OBJ_OBJECT);
            def_native(idbkr, "only", B_IDB_KR_ONLY); def_native(idbkr, "lowerBound", B_IDB_KR_LOWER); def_native(idbkr, "upperBound", B_IDB_KR_UPPER); def_native(idbkr, "bound", B_IDB_KR_BOUND);
            { Obj *krp = obj_new(OBJ_OBJECT); obj_set(krp, "lower", v_null()); obj_set(krp, "upper", v_null()); obj_set(krp, "lowerOpen", v_bool(0)); obj_set(krp, "upperOpen", v_bool(0)); def_native(krp, "includes", B_DOM_NOOP); obj_set(idbkr, "prototype", v_obj(krp)); }
            obj_set(idbkr, "lower", v_null()); obj_set(idbkr, "upper", v_null()); obj_set(idbkr, "lowerOpen", v_bool(0)); obj_set(idbkr, "upperOpen", v_bool(0)); def_native(idbkr, "includes", B_DOM_NOOP);
            env_define(g, "IDBKeyRange", v_obj(idbkr));
        }
        Obj *raf = obj_new(OBJ_NATIVE); raf->native_id = B_RAFRAME; raf->name = xstrdup("requestAnimationFrame"); env_define(g, "requestAnimationFrame", v_obj(raf));
        Obj *rafc = obj_new(OBJ_NATIVE); rafc->native_id = B_RAF_CANCEL; rafc->name = xstrdup("cancelAnimationFrame"); env_define(g, "cancelAnimationFrame", v_obj(rafc));
        Obj *si = obj_new(OBJ_NATIVE); si->native_id = B_SETINTERVAL; si->name = xstrdup("setInterval"); env_define(g, "setInterval", v_obj(si));
        Obj *ci = obj_new(OBJ_NATIVE); ci->native_id = B_CLEARTIMEOUT; ci->name = xstrdup("clearInterval"); env_define(g, "clearInterval", v_obj(ci));
        Obj *gcs = obj_new(OBJ_NATIVE); gcs->native_id = B_GETCOMPUTED; gcs->name = xstrdup("getComputedStyle"); env_define(g, "getComputedStyle", v_obj(gcs));
        Obj *gsel = obj_new(OBJ_NATIVE); gsel->native_id = B_GETSELECTION; gsel->name = xstrdup("getSelection"); env_define(g, "getSelection", v_obj(gsel));
        Obj *dtl = obj_new(OBJ_NATIVE); dtl->native_id = B_DOMTOKENLIST_CTOR; dtl->name = xstrdup("DOMTokenList"); env_define(g, "DOMTokenList", v_obj(dtl));
        Obj *screen = obj_new(OBJ_OBJECT);
        obj_set(screen, "width", v_num(1024)); obj_set(screen, "height", v_num(768)); obj_set(screen, "availWidth", v_num(1024)); obj_set(screen, "availHeight", v_num(768));
        obj_set(screen, "colorDepth", v_num(24)); obj_set(screen, "pixelDepth", v_num(24)); obj_set(screen, "isExtended", v_bool(0)); obj_set(screen, "availLeft", v_num(0)); obj_set(screen, "availTop", v_num(0));
        Obj *orient = obj_new(OBJ_OBJECT); obj_set(orient, "type", v_str("landscape-primary")); obj_set(orient, "angle", v_num(0)); def_native(orient, "lock", B_ORIENT_LOCK); def_native(orient, "unlock", B_ORIENT_UNLOCK); def_native(orient, "addEventListener", B_ET_ADD); def_native(orient, "removeEventListener", B_ET_REMOVE); def_native(orient, "dispatchEvent", B_ET_DISPATCH); obj_set(screen, "orientation", v_obj(orient));
        env_define(g, "screen", v_obj(screen));
        Obj *location = obj_new(OBJ_OBJECT);
        obj_set(location, "href", v_str("about:blank")); obj_set(location, "protocol", v_str("about:")); obj_set(location, "host", v_str("")); obj_set(location, "hostname", v_str(""));
        obj_set(location, "port", v_str("")); obj_set(location, "pathname", v_str("blank")); obj_set(location, "search", v_str("")); obj_set(location, "hash", v_str("")); obj_set(location, "origin", v_str("null")); { Obj *ao = obj_new(OBJ_ARRAY); obj_set(ao, "length", v_num(0)); obj_set(location, "ancestorOrigins", v_obj(ao)); }
        def_native(location, "assign", B_LOC_ASSIGN); def_native(location, "replace", B_LOC_ASSIGN); def_native(location, "reload", B_LOC_RELOAD);
        env_define(g, "location", v_obj(location));
        Obj *hist = obj_new(OBJ_OBJECT);
        obj_set(hist, "state", v_null()); obj_set(hist, "length", v_num(1)); obj_set(hist, "scrollRestoration", v_str("auto")); obj_set(hist, "__location", v_obj(location));
        { Obj *stk = obj_new(OBJ_ARRAY); Obj *rec = obj_new(OBJ_ARRAY); array_push_raw(rec, v_null()); array_push_raw(rec, get_property(vm, v_obj(location), "href")); array_push_raw(stk, v_obj(rec)); obj_set(hist, "__stack", v_obj(stk)); obj_set(hist, "__idx", v_num(0)); }
        def_native(hist, "pushState", B_HIST_PUSH); def_native(hist, "replaceState", B_HIST_REPLACE); def_native(hist, "back", B_HIST_BACK); def_native(hist, "forward", B_HIST_FORWARD); def_native(hist, "go", B_HIST_GO);
        env_define(g, "history", v_obj(hist));
        { Obj *dp = obj_new(OBJ_OBJECT); dp->proto = vm->node_proto; obj_set(dp, "Symbol.\037toStringTag", v_str("Document")); vm->document_proto = dp; if (vm->xmldoc_proto) vm->xmldoc_proto->proto = dp; if (vm->svgdoc_proto) vm->svgdoc_proto->proto = dp; Obj *hdp = obj_new(OBJ_OBJECT); hdp->proto = dp; obj_set(hdp, "Symbol.\037toStringTag", v_str("HTMLDocument")); vm->htmldoc_proto = hdp; }
        Value doc = dom_parse_html(vm, "<html><head></head><body></body></html>", 0);
        if (doc.t == V_OBJ) {
            obj_set(doc.u.o, "readyState", v_str("complete"));
            obj_define_accessor(doc.u.o, "cookie", make_native_value(B_DOC_COOKIE, "get cookie"), make_native_value(B_DOC_COOKIE, "set cookie"));
            obj_define_accessor(doc.u.o, "title", make_native_value(B_DOC_TITLE, "get title"), make_native_value(B_DOC_TITLE, "set title"));
            obj_set(doc.u.o, "URL", v_str("about:blank")); obj_set(doc.u.o, "documentURI", v_str("about:blank")); obj_set(doc.u.o, "compatMode", v_str("CSS1Compat"));
            obj_set(doc.u.o, "currentScript", v_null()); { Value de = get_property(vm, doc, "documentElement"); obj_set(doc.u.o, "scrollingElement", de.t == V_UNDEF ? v_null() : de); } { Obj *di = obj_new(OBJ_OBJECT); def_native(di, "hasFeature", B_CTOR_GENERIC); def_native(di, "createHTMLDocument", B_DOC_CTOR); def_native(di, "createDocument", B_DOC_CTOR); obj_set(doc.u.o, "implementation", v_obj(di)); }
            obj_set(doc.u.o, "hidden", v_bool(0)); obj_set(doc.u.o, "visibilityState", v_str("visible")); obj_set(doc.u.o, "inputEncoding", v_str("UTF-8")); obj_set(doc.u.o, "designMode", v_str("off")); obj_set(doc.u.o, "dir", v_str("")); obj_set(doc.u.o, "location", v_obj(location)); obj_set(doc.u.o, "plugins", v_obj(obj_new(OBJ_ARRAY))); obj_set(doc.u.o, "fullscreenElement", v_null()); obj_set(doc.u.o, "pointerLockElement", v_null()); { Obj *dt = dom_new_node(10, "html").u.o; obj_set(dt, "name", v_str("html")); obj_set(dt, "publicId", v_str("")); obj_set(dt, "systemId", v_str("")); obj_set(doc.u.o, "doctype", v_obj(dt)); } obj_set(doc.u.o, "pictureInPictureElement", v_null()); obj_set(doc.u.o, "fullscreenEnabled", v_bool(1)); obj_set(doc.u.o, "pictureInPictureEnabled", v_bool(1)); obj_set(doc.u.o, "wasDiscarded", v_bool(0)); { Obj *pr = obj_new(OBJ_OBJECT); obj_set(pr, "isRendering", v_bool(0)); obj_set(pr, "onprerenderingchange", v_null()); obj_set(doc.u.o, "prerendering", v_obj(pr)); } obj_set(doc.u.o, "onbeforeprint", v_null()); obj_set(doc.u.o, "onafterprint", v_null()); obj_set(doc.u.o, "onbeforematch", v_null()); obj_set(doc.u.o, "ondevicemotion", v_null()); obj_set(doc.u.o, "ondeviceorientation", v_null()); obj_set(doc.u.o, "onlanguagechange", v_null()); obj_set(doc.u.o, "onrejectionhandled", v_null()); obj_set(doc.u.o, "onunhandledrejection", v_null()); obj_set(doc.u.o, "onappinstalled", v_null()); obj_set(doc.u.o, "onanimationstart", v_null()); obj_set(doc.u.o, "onanimationend", v_null()); obj_set(doc.u.o, "ontransitionrun", v_null()); obj_set(doc.u.o, "onwebkitanimationend", v_null()); obj_set(doc.u.o, "onvisibilitychange", v_null()); obj_set(doc.u.o, "onfullscreenchange", v_null()); obj_set(doc.u.o, "onpointerlockchange", v_null()); obj_set(doc.u.o, "onfreeze", v_null()); obj_set(doc.u.o, "onresume", v_null()); obj_set(doc.u.o, "onreadystatechange", v_null()); obj_set(doc.u.o, "onselectionchange", v_null()); obj_set(doc.u.o, "oncontentvisibilityautostatechange", v_null());
        obj_set(doc.u.o, "characterSet", v_str("UTF-8")); obj_set(doc.u.o, "charset", v_str("UTF-8")); obj_set(doc.u.o, "contentType", v_str("text/html"));
        obj_set(doc.u.o, "baseURI", v_str("about:blank")); obj_set(doc.u.o, "referrer", v_str("")); obj_set(doc.u.o, "domain", v_str("")); obj_set(doc.u.o, "lastModified", v_str("01/01/2026 00:00:00")); { Value de2 = get_property(vm, doc, "documentElement"); Obj *ch = obj_new(OBJ_ARRAY); if (de2.t == V_OBJ) array_push_raw(ch, de2); obj_set(doc.u.o, "children", v_obj(ch)); obj_set(doc.u.o, "firstElementChild", de2.t == V_OBJ ? de2 : v_null()); obj_set(doc.u.o, "lastElementChild", de2.t == V_OBJ ? de2 : v_null()); obj_set(doc.u.o, "childElementCount", v_num(de2.t == V_OBJ ? 1 : 0)); }
        obj_set(doc.u.o, "defaultView", v_null()); obj_set(doc.u.o, "activeElement", v_null());
        obj_define_accessor(doc.u.o, "scripts", make_native_value(B_DOC_SCRIPTS, "get scripts"), v_undef());
        obj_define_accessor(doc.u.o, "images", make_native_value(B_DOC_IMAGES, "get images"), v_undef());
        obj_define_accessor(doc.u.o, "links", make_native_value(B_DOC_LINKS, "get links"), v_undef());
        obj_define_accessor(doc.u.o, "forms", make_native_value(B_DOC_FORMS, "get forms"), v_undef());
        obj_define_accessor(doc.u.o, "anchors", make_native_value(B_DOC_ANCHORS, "get anchors"), v_undef());
        obj_define_accessor(doc.u.o, "embeds", make_native_value(B_DOC_EMBEDS, "get embeds"), v_undef());
            def_native(doc.u.o, "caretPositionFromPoint", B_DOC_CARET); def_native(doc.u.o, "write", B_DOC_WRITE); def_native(doc.u.o, "writeln", B_DOC_WRITE);
            def_native(doc.u.o, "open", B_WIN_OP); def_native(doc.u.o, "close", B_WIN_OP);
            def_native(doc.u.o, "createComment", B_DOC_CREATE_COMMENT); def_native(doc.u.o, "renameNode", B_DOC_RENAMENODE); def_native(doc.u.o, "hasStorageAccess", B_DOC_HASSTORAGE); def_native(doc.u.o, "requestStorageAccess", B_DOC_REQSTORAGE); def_native(doc.u.o, "createCDATASection", B_DOC_CREATE_CDATA); def_native(doc.u.o, "createProcessingInstruction", B_DOC_CREATE_PI); def_native(doc.u.o, "createDocumentFragment", B_DOC_CREATEFRAG);
            def_native(doc.u.o, "createElementNS", B_DOC_CREATE_ELEMNS); def_native(doc.u.o, "getElementsByName", B_DOC_GETBYNAME);
            def_native(doc.u.o, "hasFocus", B_DOC_HASFOCUS);
            def_native(doc.u.o, "elementFromPoint", B_DOC_EFP); def_native(doc.u.o, "elementsFromPoint", B_DOC_EFPS);
            def_native(doc.u.o, "exitFullscreen", B_DOC_EXITFS); def_native(doc.u.o, "exitPointerLock", B_DOC_EXITPL); def_native(doc.u.o, "exitPictureInPicture", B_DOM_NOOP); def_native(doc.u.o, "createDocumentType", B_DOC_CREATE_DOCTYPE);
            env_define(g, "document", doc);
        }
        { Obj *mc = obj_new(OBJ_NATIVE); mc->native_id = B_MEDIARECORDER_CTOR; mc->name = xstrdup("MediaRecorder"); env_define(g, "MediaRecorder", v_obj(mc)); Obj *pc = obj_new(OBJ_NATIVE); pc->native_id = B_RTCPEER_CTOR; pc->name = xstrdup("RTCPeerConnection"); env_define(g, "RTCPeerConnection", v_obj(pc)); }
        { Obj *jar = obj_new(OBJ_OBJECT);
          Obj *cs = obj_new(OBJ_OBJECT); def_native(cs, "get", B_COOKIE_GET); def_native(cs, "getAll", B_COOKIE_GETALL); def_native(cs, "set", B_COOKIE_SET); def_native(cs, "delete", B_COOKIE_DELETE); def_native(cs, "addEventListener", B_ET_ADD); def_native(cs, "removeEventListener", B_ET_REMOVE); obj_set(cs, "onchange", v_null());
          obj_set(cs, "__jar", v_obj(jar)); env_define(g, "__cookie_jar", v_obj(jar)); env_define(g, "cookieStore", v_obj(cs));
          Obj *navg = obj_new(OBJ_OBJECT); def_native(navg, "navigate", B_NAVIGATE_OP); def_native(navg, "back", B_NAVIGATE_OP); def_native(navg, "forward", B_NAVIGATE_OP);
          def_native(navg, "entries", B_NAVIGATE_ENTRIES); def_native(navg, "reload", B_NAVIGATE_RELOAD); def_native(navg, "traverseTo", B_NAVIGATE_TRAVERSE); def_native(navg, "updateCurrentEntry", B_NAVIGATE_UPDATE);
          obj_set(navg, "__idx", v_num(0)); obj_set(navg, "canGoBack", v_bool(0)); obj_set(navg, "canGoForward", v_bool(0)); obj_set(navg, "transition", v_null()); obj_set(navg, "oncurrententrychange", v_null()); obj_set(navg, "onnavigate", v_null()); obj_set(navg, "onnavigatesuccess", v_null()); obj_set(navg, "onnavigateerror", v_null()); def_native(navg, "addEventListener", B_ET_ADD); def_native(navg, "removeEventListener", B_ET_REMOVE);
          { Obj *ents = obj_new(OBJ_ARRAY); Obj *e0 = obj_new(OBJ_OBJECT); obj_set(e0, "url", v_str("about:blank")); obj_set(e0, "index", v_num(0)); obj_set(e0, "id", v_str("entry0")); obj_set(e0, "key", v_str("key0")); obj_set(e0, "sameDocument", v_bool(1)); array_push_raw(ents, v_obj(e0)); obj_set(navg, "__entries", v_obj(ents)); obj_set(navg, "currentEntry", v_obj(e0)); }
          env_define(g, "navigation", v_obj(navg));
          Obj *hlc = obj_new(OBJ_NATIVE); hlc->native_id = B_HIGHLIGHT_CTOR; hlc->name = xstrdup("Highlight"); env_define(g, "Highlight", v_obj(hlc));
          Obj *hls = obj_new(OBJ_OBJECT); def_native(hls, "set", B_HIGHLIGHTS_OP); def_native(hls, "get", B_HIGHLIGHTS_OP); def_native(hls, "delete", B_HIGHLIGHTS_OP); def_native(hls, "clear", B_HIGHLIGHTS_OP); def_native(hls, "has", B_HIGHLIGHTS_OP);
          env_define(g, "__highlights", v_obj(hls));
          { Value cssv = env_get(g, "CSS"); if (cssv.t == V_OBJ) { obj_set(cssv.u.o, "highlights", v_obj(hls)); obj_set(cssv.u.o, "numbered", v_null()); } else { Obj *css = obj_new(OBJ_OBJECT); obj_set(css, "highlights", v_obj(hls)); env_define(g, "CSS", v_obj(css)); } }
          Obj *vtc = obj_new(OBJ_NATIVE); vtc->native_id = B_VIEWTRANSITION_CTOR; vtc->name = xstrdup("ViewTransition"); env_define(g, "ViewTransition", v_obj(vtc));
        }
        if (g) { Value w = env_get(g, "window"); if (w.t == V_OBJ) { Value d = env_get(g, "document"); if (d.t == V_OBJ) obj_set(w.u.o, "document", d); } }
    }
    Obj *ws_ctor = obj_new(OBJ_NATIVE); ws_ctor->native_id = B_WEBSOCKET; ws_ctor->name = xstrdup("WebSocket");
    Obj *ws_proto = obj_new(OBJ_OBJECT);
    def_native(ws_proto, "send", B_WS_SEND);
    def_native(ws_proto, "close", B_WS_CLOSE);
    obj_set(ws_ctor, "prototype", v_obj(ws_proto));
    obj_set(ws_ctor, "CONNECTING", v_num(0)); obj_set(ws_ctor, "OPEN", v_num(1)); obj_set(ws_ctor, "CLOSING", v_num(2)); obj_set(ws_ctor, "CLOSED", v_num(3));
    obj_set(ws_proto, "CONNECTING", v_num(0)); obj_set(ws_proto, "OPEN", v_num(1)); obj_set(ws_proto, "CLOSING", v_num(2)); obj_set(ws_proto, "CLOSED", v_num(3));
    env_define(g, "WebSocket", v_obj(ws_ctor));
    Obj *de_proto = obj_new(OBJ_OBJECT);
    { Value ec = env_get(g, "Error"); if (ec.t == V_OBJ) { Value ep = obj_get(ec.u.o, "prototype"); if (ep.t == V_OBJ) de_proto->proto = ep.u.o; } }
    Obj *de_ctor = obj_new(OBJ_NATIVE); de_ctor->native_id = B_DOMEXCEPTION; de_ctor->name = xstrdup("DOMException");
    vm->dom_exception_proto = de_proto;
    init_builtin_ctor_meta(de_ctor, "DOMException", 0);
    obj_define_accessor(de_proto, "name", make_native_value(B_DE_NAME_GET, "get name"), v_undef());
    obj_define_accessor(de_proto, "message", make_native_value(B_DE_MESSAGE_GET, "get message"), v_undef());
    obj_define_accessor(de_proto, "code", make_native_value(B_DE_CODE_GET, "get code"), v_undef());
    for (int dei = 0; dei < 25; dei++) {
        obj_define_data(de_ctor, dom_exception_names[dei], v_num((double)(dei + 1)), 0, 1, 0);
        obj_define_data(de_proto, dom_exception_names[dei], v_num((double)(dei + 1)), 0, 1, 0);
    }
    obj_set(de_proto, "Symbol.\037toStringTag", v_str("DOMException"));
    { Prop *tp = obj_find_prop(de_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(de_proto, "constructor", v_obj(de_ctor));
    { Prop *cp = obj_find_prop(de_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(de_ctor, "prototype", v_obj(de_proto));
    env_define(g, "DOMException", v_obj(de_ctor));
    Obj *url_ctor = obj_new(OBJ_NATIVE); url_ctor->native_id = B_URL; url_ctor->name = xstrdup("URL");
    Obj *url_proto = obj_new(OBJ_OBJECT);
    url_proto->proto = vm->object_proto;
    vm->url_proto = url_proto;
    {
        static const char *unames[] = {"href","protocol","username","password","host","hostname","port","pathname","search","hash","origin","searchParams","href","protocol","username","password","host","hostname","port","pathname","search","hash"};
        for (int ui = 0; ui < 22; ui++) {
            int is_set = ui >= 12;
            int gid = B_URL_HREF_GET + (is_set ? (ui - 12) : ui);
            int sid = is_set ? (B_URL_HREF_SET + (ui - 12)) : -1;
            if (!is_set) obj_define_accessor(url_proto, unames[ui], make_native_value(gid, "get"), sid >= 0 ? make_native_value(sid, "set") : v_undef());
            else {
                Prop *ap = obj_find_prop(url_proto, unames[ui]);
                if (ap && ap->accessor) ap->setter = make_native_value(sid, "set");
            }
        }
    }
    obj_set(url_proto, "Symbol.\037toStringTag", v_str("URL"));
    { Prop *tp = obj_find_prop(url_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(url_proto, "constructor", v_obj(url_ctor));
    { Prop *cp = obj_find_prop(url_proto, "constructor"); if (cp) cp->enumerable = 0; }
    def_native(url_proto, "toString", B_URL_TOSTRING);
    def_native(url_proto, "toJSON", B_URL_TOSTRING);
    obj_set(url_ctor, "prototype", v_obj(url_proto));
    def_native(url_ctor, "canParse", B_URL_CANPARSE);
    def_native(url_ctor, "parse", B_URL_PARSE);
    def_native(url_ctor, "createObjectURL", B_URL_OBJURL);
    def_native(url_ctor, "revokeObjectURL", B_URL_REVOKE);
    env_define(g, "URL", v_obj(url_ctor));
    Obj *usp_ctor = obj_new(OBJ_NATIVE); usp_ctor->native_id = B_USP_CTOR; usp_ctor->name = xstrdup("URLSearchParams");
    Obj *usp_proto = obj_new(OBJ_OBJECT);
    usp_proto->proto = vm->object_proto;
    vm->usp_proto = usp_proto;
    def_native(usp_proto, "append", B_USP_APPEND);
    def_native(usp_proto, "get", B_USP_GET);
    def_native(usp_proto, "getAll", B_USP_GETALL);
    def_native(usp_proto, "has", B_USP_HAS);
    def_native(usp_proto, "set", B_USP_SET);
    def_native(usp_proto, "delete", B_USP_DELETE);
    def_native(usp_proto, "sort", B_USP_SORT);
    def_native(usp_proto, "forEach", B_USP_FOREACH);
    def_native(usp_proto, "entries", B_USP_ENTRIES);
    def_native(usp_proto, "keys", B_USP_KEYS);
    def_native(usp_proto, "values", B_USP_VALUES);
    def_native(usp_proto, "toString", B_USP_TOSTRING);
    obj_define_accessor(usp_proto, "size", make_native_value(B_USP_SIZE_GET, "get size"), v_undef());
    obj_set(usp_proto, "Symbol.\037iterator", obj_get(usp_proto, "entries"));
    { Prop *ip = obj_find_prop(usp_proto, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }
    obj_set(usp_proto, "Symbol.\037toStringTag", v_str("URLSearchParams"));
    { Prop *tp = obj_find_prop(usp_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    obj_set(usp_proto, "constructor", v_obj(usp_ctor));
    { Prop *cp = obj_find_prop(usp_proto, "constructor"); if (cp) cp->enumerable = 0; }
    obj_set(usp_ctor, "prototype", v_obj(usp_proto));
    env_define(g, "URLSearchParams", v_obj(usp_ctor));
    {
        te_ctor->native_id = B_TEXTENCODER; te_ctor->name = xstrdup("TextEncoder");
        Obj *te_proto = obj_new(OBJ_OBJECT);
        vm->textencoder_proto = te_proto;
        def_native(te_proto, "encode", B_TE_ENCODE);
        def_native(te_proto, "encodeInto", B_TE_ENCODEINTO);
        obj_define_accessor(te_proto, "encoding", make_native_value(B_TE_ENCODING_GET, "get encoding"), v_undef());
        obj_set(te_proto, "Symbol.\037toStringTag", v_str("TextEncoder"));
        { Prop *tp = obj_find_prop(te_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
        obj_set(te_proto, "constructor", v_obj(te_ctor));
        { Prop *cp = obj_find_prop(te_proto, "constructor"); if (cp) cp->enumerable = 0; }
        obj_set(te_ctor, "prototype", v_obj(te_proto));
        env_define(g, "TextEncoder", v_obj(te_ctor));
    }
    {
        Obj *td_ctor = obj_new(OBJ_NATIVE); td_ctor->native_id = B_TEXTDECODER; td_ctor->name = xstrdup("TextDecoder");
        Obj *td_proto = obj_new(OBJ_OBJECT);
        vm->textdecoder_proto = td_proto;
        def_native(td_proto, "decode", B_TD_DECODE);
        obj_define_accessor(td_proto, "encoding", make_native_value(B_TD_ENCODING_GET, "get encoding"), v_undef());
        obj_define_accessor(td_proto, "fatal", make_native_value(B_TD_FATAL_GET, "get fatal"), v_undef());
        obj_define_accessor(td_proto, "ignoreBOM", make_native_value(B_TD_IGNORE_BOM_GET, "get ignoreBOM"), v_undef());
        obj_set(td_proto, "Symbol.\037toStringTag", v_str("TextDecoder"));
        { Prop *tp = obj_find_prop(td_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
        obj_set(td_proto, "constructor", v_obj(td_ctor));
        { Prop *cp = obj_find_prop(td_proto, "constructor"); if (cp) cp->enumerable = 0; }
        obj_set(td_ctor, "prototype", v_obj(td_proto));
        env_define(g, "TextDecoder", v_obj(td_ctor));
    }
    def_global_native(g, "encodeURI", B_ENCODEURI);
    def_global_native(g, "encodeURIComponent", B_ENCODEURICOMPONENT);
    def_global_native(g, "decodeURI", B_DECODEURI);
    def_global_native(g, "decodeURIComponent", B_DECODEURICOMPONENT);
    def_global_native(g, "escape", B_GLOBAL_ESCAPE);
    def_global_native(g, "unescape", B_GLOBAL_UNESCAPE);
    def_global_native(g, "btoa", B_BTOA);
    def_global_native(g, "atob", B_ATOB);
    { Value fv = env_get(g, "btoa"); if (fv.t == V_OBJ && fv.u.o) fv.u.o->not_ctor = 1; }
    { Value fv = env_get(g, "atob"); if (fv.t == V_OBJ && fv.u.o) fv.u.o->not_ctor = 1; }
    def_global_native(g, "structuredClone", B_STRUCTUREDCLONE); { Value fv = env_get(g, "structuredClone"); if (fv.t == V_OBJ && fv.u.o) fv.u.o->not_ctor = 1; } def_global_native(g, "__cloneTransfer", B_CLONE_TRANSFER);


    Obj *dp_ctor = obj_new(OBJ_NATIVE); dp_ctor->native_id = B_DOMPARSER; dp_ctor->name = xstrdup("DOMParser");
    env_define(g, "DOMParser", v_obj(dp_ctor));
    Obj *xp_ctor = obj_new(OBJ_NATIVE); xp_ctor->native_id = B_XPATH_CTOR; xp_ctor->name = xstrdup("XPathEvaluator");
    { Obj *xp = obj_new(OBJ_OBJECT); def_native(xp, "evaluate", B_XPATH_EVAL); def_native(xp, "createExpression", B_XPATH_EVAL); def_native(xp, "createNSResolver", B_XPATH_EVAL); obj_set(xp_ctor, "prototype", v_obj(xp)); }
    env_define(g, "XPathEvaluator", v_obj(xp_ctor));
    {
        Obj *xr_ctor = obj_new(OBJ_NATIVE); xr_ctor->native_id = B_CTOR_GENERIC; xr_ctor->name = xstrdup("XPathResult");
        int xrv[] = {0,1,2,3,4,5,6,7,8,9};
        const char *xrn[] = {"ANY_TYPE","NUMBER_TYPE","STRING_TYPE","BOOLEAN_TYPE","UNORDERED_NODE_ITERATOR_TYPE","ORDERED_NODE_ITERATOR_TYPE","UNORDERED_NODE_SNAPSHOT_TYPE","ORDERED_NODE_SNAPSHOT_TYPE","ANY_UNORDERED_NODE_TYPE","FIRST_ORDERED_NODE_TYPE"};
        for (int xi=0; xi<10; xi++) obj_set(xr_ctor, xrn[xi], v_num(xrv[xi]));
        Obj *xrp = obj_new(OBJ_OBJECT);
        obj_set(xrp, "resultType", v_num(0)); obj_set(xrp, "numberValue", v_num(0)); obj_set(xrp, "stringValue", v_str("")); obj_set(xrp, "booleanValue", v_bool(0)); obj_set(xrp, "singleNodeValue", v_null()); obj_set(xrp, "invalidIteratorState", v_bool(0)); obj_set(xrp, "snapshotLength", v_num(0));
        def_native(xrp, "iterateNext", B_XPATH_ITER); def_native(xrp, "snapshotItem", B_XPATH_ITEM);
        obj_set(xr_ctor, "prototype", v_obj(xrp));
        env_define(g, "XPathResult", v_obj(xr_ctor));
    }
    {
        Obj *T = obj_new(OBJ_OBJECT);
        struct { const char *name; int id; } tctors[] = {
            {"Instant", B_T_INST_CTOR}, {"PlainDate", B_T_DATE_CTOR}, {"PlainTime", B_T_TIME_CTOR}, {"PlainDateTime", B_T_PDT_CTOR}, {"Duration", B_T_DUR_CTOR}, {"ZonedDateTime", B_T_ZDT_CTOR}, {"PlainYearMonth", B_T_YM_CTOR}, {"PlainMonthDay", B_T_MD_CTOR}, {"Calendar", B_T_DATE_CTOR}, {"TimeZone", B_T_ZDT_CTOR}
        };
        for (size_t i = 0; i < sizeof(tctors)/sizeof(tctors[0]); i++) {
            Obj *c = obj_new(OBJ_NATIVE); c->native_id = tctors[i].id; c->name = xstrdup(tctors[i].name);
            Obj *p = obj_new(OBJ_OBJECT); p->proto = vm->object_proto;
            obj_set(c, "prototype", v_obj(p));
            obj_set(p, "constructor", v_obj(c)); { Prop *cp = obj_find_prop(p, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            char tag[64]; snprintf(tag, sizeof(tag), "Temporal.%s", tctors[i].name);
            obj_set(p, "Symbol.\037toStringTag", v_str(tag)); { Prop *tp = obj_find_prop(p, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            env_define(g, tctors[i].name, v_obj(c)); obj_set(T, tctors[i].name, v_obj(c));
        }
        {
            struct { const char *cn; int n; const char *mn[24]; int mi[24]; } tmethods[] = {
                {"Instant", 12, {"add","subtract","until","since","equals","round","toISOString","toString","toJSON","valueOf","toZonedDateTimeISO","toLocaleString"}, {B_T_INST_ADD,B_T_INST_SUB,B_T_INST_UNTIL,B_T_INST_SINCE,B_T_INST_EQUALS,B_T_INST_ROUND,B_T_INST_STR,B_T_INST_STR,B_T_INST_STR,B_T_INST_STR,B_T_INST_TOZDT,B_T_INST_STR}},
                {"PlainDate", 16, {"add","subtract","with","until","since","equals","toString","toJSON","valueOf","toLocaleString","toPlainDateTime","toZonedDateTime","getISOFields","withCalendar","toPlainYearMonth","toPlainMonthDay"}, {B_T_DATE_ADD,B_T_DATE_SUB,B_T_DATE_WITH,B_T_DATE_UNTIL,B_T_DATE_SINCE,B_T_DATE_EQUALS,B_T_DATE_STR,B_T_DATE_STR,B_T_DATE_STR,B_T_DATE_STR,B_T_DATE_TO_PDT,B_T_DATE_TO_ZDT,B_T_GETISO,B_T_WITH_CAL,B_T_DATE_TO_YM,B_T_DATE_TO_MD}},
                {"PlainTime", 13, {"add","subtract","with","until","since","equals","toString","toJSON","valueOf","toLocaleString","toPlainDateTime","round","getISOFields"}, {B_T_TIME_ADD,B_T_TIME_SUB,B_T_TIME_WITH,B_T_TIME_UNTIL,B_T_TIME_SINCE,B_T_TIME_EQUALS,B_T_TIME_STR,B_T_TIME_STR,B_T_TIME_STR,B_T_TIME_STR,B_T_TIME_TO_PDT,B_T_TIME_ROUND,B_T_GETISO}},
                {"PlainDateTime", 17, {"add","subtract","with","until","since","equals","toString","toJSON","valueOf","toLocaleString","toPlainDate","toPlainTime","round","getISOFields","toZonedDateTime","withCalendar","withPlainTime"}, {B_T_PDT_ADD,B_T_PDT_SUB,B_T_PDT_WITH,B_T_PDT_UNTIL,B_T_PDT_SINCE,B_T_PDT_EQUALS,B_T_PDT_STR,B_T_PDT_STR,B_T_PDT_STR,B_T_PDT_STR,B_T_PDT_TO_DATE,B_T_PDT_TO_TIME,B_T_PDT_ROUND,B_T_GETISO,B_T_PDT_TO_ZDT,B_T_WITH_CAL,B_T_WITH_PT}},
                {"Duration", 11, {"negated","abs","total","toString","toJSON","valueOf","toLocaleString","add","subtract","with","round"}, {B_T_DUR_NEG,B_T_DUR_ABS,B_T_DUR_TOTAL,B_T_DUR_STR,B_T_DUR_STR,B_T_DUR_STR,B_T_DUR_STR,B_T_DUR_ADD,B_T_DUR_SUB,B_T_DUR_WITH,B_T_DUR_ROUND}},
                {"ZonedDateTime", 21, {"add","subtract","with","until","since","equals","toString","toJSON","valueOf","toLocaleString","toInstant","toPlainDate","toPlainTime","toPlainDateTime","round","getISOFields","withCalendar","withPlainTime","withTimeZone","startOfDay","getTimeZoneTransition"}, {B_T_ZDT_ADD,B_T_ZDT_SUB,B_T_ZDT_WITH,B_T_ZDT_UNTIL,B_T_ZDT_SINCE,B_T_ZDT_EQUALS,B_T_ZDT_STR,B_T_ZDT_STR,B_T_ZDT_STR,B_T_ZDT_STR,B_T_ZDT_TO_INST,B_T_ZDT_TO_DATE,B_T_ZDT_TO_TIME,B_T_ZDT_TO_PDT,B_T_ZDT_ROUND,B_T_GETISO,B_T_WITH_CAL,B_T_WITH_PT,B_T_ZDT_WITH_TZ,B_T_ZDT_START,B_T_ZDT_TRANS}},
                {"PlainYearMonth", 11, {"add","subtract","with","until","since","equals","toString","toJSON","valueOf","toPlainDate","getISOFields"}, {B_T_YM_ADD,B_T_YM_SUB,B_T_YM_WITH,B_T_YM_UNTIL,B_T_YM_SINCE,B_T_YM_EQUALS,B_T_YM_STR,B_T_YM_STR,B_T_YM_STR,B_T_YM_TO_PD,B_T_GETISO}},
                {"PlainMonthDay", 6, {"with","equals","toString","toJSON","toPlainDate","getISOFields"}, {B_T_MD_WITH,B_T_MD_EQUALS,B_T_MD_STR,B_T_MD_STR,B_T_MD_TO_PD,B_T_GETISO}}
            };
            for (size_t i = 0; i < sizeof(tmethods)/sizeof(tmethods[0]); i++) {
                Value cv = env_get(g, tmethods[i].cn); if (cv.t != V_OBJ) continue;
                Value pv = get_property(vm, cv, "prototype"); if (pv.t != V_OBJ) continue;
                Obj *p = pv.u.o;
                for (int k = 0; k < tmethods[i].n; k++) def_native(p, tmethods[i].mn[k], tmethods[i].mi[k]);
            }
        }
        { Value ipv = get_property(vm, env_get(g, "Instant"), "prototype"); Obj *ip = ipv.t == V_OBJ ? ipv.u.o : NULL; if (ip) { def_native(ip, "epochSeconds", B_T_INST_FROM_SEC); def_native(ip, "subtract", B_T_INST_SUB); def_native(ip, "until", B_T_INST_UNTIL); def_native(ip, "since", B_T_INST_SINCE); def_native(ip, "toZonedDateTimeISO", B_T_INST_TOZDT); } }
        { Value pv = get_property(vm, env_get(g, "PlainDate"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "subtract", B_T_DATE_SUB); def_native(p, "until", B_T_DATE_UNTIL); def_native(p, "since", B_T_DATE_SINCE); def_native(p, "toPlainDateTime", B_T_DATE_TO_PDT); def_native(p, "toZonedDateTime", B_T_DATE_TO_ZDT); def_native(p, "getISOFields", B_T_GETISO); def_native(p, "withCalendar", B_T_WITH_CAL); def_native(p, "toPlainYearMonth", B_T_DATE_TO_YM); def_native(p, "toPlainMonthDay", B_T_DATE_TO_MD); } }
        { Value pv = get_property(vm, env_get(g, "PlainTime"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "subtract", B_T_TIME_SUB); def_native(p, "until", B_T_TIME_UNTIL); def_native(p, "since", B_T_TIME_SINCE); def_native(p, "toPlainDateTime", B_T_TIME_TO_PDT); def_native(p, "round", B_T_TIME_ROUND); def_native(p, "getISOFields", B_T_GETISO); def_native(p, "until", B_T_TIME_UNTIL); } }
        { Value pv = get_property(vm, env_get(g, "PlainDateTime"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "subtract", B_T_PDT_SUB); def_native(p, "until", B_T_PDT_UNTIL); def_native(p, "since", B_T_PDT_SINCE); def_native(p, "toPlainDate", B_T_PDT_TO_DATE); def_native(p, "toPlainTime", B_T_PDT_TO_TIME); def_native(p, "round", B_T_PDT_ROUND); def_native(p, "getISOFields", B_T_GETISO); def_native(p, "toZonedDateTime", B_T_PDT_TO_ZDT); def_native(p, "withCalendar", B_T_WITH_CAL); def_native(p, "withPlainTime", B_T_WITH_PT); } }
        { Value pv = get_property(vm, env_get(g, "Duration"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "negated", B_T_DUR_NEG); def_native(p, "total", B_T_DUR_TOTAL); def_native(p, "subtract", B_T_DUR_SUB); def_native(p, "round", B_T_DUR_ROUND); } }
        { Value pv = get_property(vm, env_get(g, "ZonedDateTime"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "subtract", B_T_ZDT_SUB); def_native(p, "until", B_T_ZDT_UNTIL); def_native(p, "since", B_T_ZDT_SINCE); def_native(p, "toInstant", B_T_ZDT_TO_INST); def_native(p, "toPlainDate", B_T_ZDT_TO_DATE); def_native(p, "toPlainTime", B_T_ZDT_TO_TIME); def_native(p, "toPlainDateTime", B_T_ZDT_TO_PDT); def_native(p, "round", B_T_ZDT_ROUND); def_native(p, "getISOFields", B_T_GETISO); def_native(p, "withCalendar", B_T_WITH_CAL); def_native(p, "withPlainTime", B_T_WITH_PT); def_native(p, "withTimeZone", B_T_ZDT_WITH_TZ); def_native(p, "startOfDay", B_T_ZDT_START); def_native(p, "getTimeZoneTransition", B_T_ZDT_TRANS); } }
        { Value pv = get_property(vm, env_get(g, "PlainYearMonth"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "getISOFields", B_T_GETISO); def_native(p, "add", B_T_YM_ADD); def_native(p, "subtract", B_T_YM_SUB); } }
        { Value pv = get_property(vm, env_get(g, "PlainMonthDay"), "prototype"); Obj *p = pv.t == V_OBJ ? pv.u.o : NULL; if (p) { def_native(p, "getISOFields", B_T_GETISO); def_native(p, "with", B_T_MD_WITH); def_native(p, "equals", B_T_MD_EQUALS); } }
        { Obj *c = env_get(g, "Instant").u.o; def_native(c, "from", B_T_INST_FROM); def_native(c, "fromEpochMilliseconds", B_T_INST_FROM_MS); def_native(c, "fromEpochSeconds", B_T_INST_FROM_SEC); def_native(c, "fromEpochMicroseconds", B_T_INST_FROM_US); def_native(c, "fromEpochNanoseconds", B_T_INST_FROM_NS); def_native(c, "compare", B_T_INST_COMPARE);
          c = env_get(g, "PlainDate").u.o; def_native(c, "from", B_T_DATE_FROM); def_native(c, "compare", B_T_DATE_COMPARE);
          c = env_get(g, "PlainTime").u.o; def_native(c, "from", B_T_TIME_FROM); def_native(c, "compare", B_T_TIME_COMPARE);
          c = env_get(g, "PlainDateTime").u.o; def_native(c, "from", B_T_PDT_FROM); def_native(c, "compare", B_T_PDT_COMPARE);
          c = env_get(g, "Duration").u.o; def_native(c, "from", B_T_DUR_FROM); def_native(c, "compare", B_T_DUR_COMPARE);
          c = env_get(g, "ZonedDateTime").u.o; def_native(c, "from", B_T_ZDT_FROM); def_native(c, "compare", B_T_ZDT_COMPARE);
          c = env_get(g, "PlainYearMonth").u.o; def_native(c, "from", B_T_YM_FROM); def_native(c, "compare", B_T_YM_COMPARE);
          c = env_get(g, "PlainMonthDay").u.o; def_native(c, "from", B_T_MD_FROM); def_native(c, "compare", B_T_MD_COMPARE); }
        { Obj *now = obj_new(OBJ_OBJECT); def_native(now, "instant", B_T_NOW_INST); def_native(now, "timeZoneId", B_T_NOW_TZ); def_native(now, "plainDateISO", B_T_NOW_DATE); def_native(now, "plainTimeISO", B_T_NOW_TIME); def_native(now, "plainDateTimeISO", B_T_NOW_PDT); def_native(now, "zonedDateTimeISO", B_T_NOW_ZDT); obj_set(T, "Now", v_obj(now)); }
        {
            Obj *tzc = obj_new(OBJ_NATIVE); tzc->native_id = B_T_TZ_CTOR; tzc->name = xstrdup("TimeZone");
            Obj *tzp = obj_new(OBJ_OBJECT); tzp->proto = vm->object_proto;
            obj_set(tzc, "prototype", v_obj(tzp)); obj_set(tzp, "constructor", v_obj(tzc)); { Prop *cp = obj_find_prop(tzp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(tzp, "Symbol.\037toStringTag", v_str("Temporal.TimeZone")); { Prop *tp = obj_find_prop(tzp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            def_native(tzc, "from", B_T_TZ_FROM);
            def_native(tzp, "getOffsetNanosecondsFor", B_T_TZ_OFFNS); def_native(tzp, "getOffsetStringFor", B_T_TZ_OFFSTR);
            def_native(tzp, "getPlainDateTimeFor", B_T_TZ_PDT); def_native(tzp, "getInstantFor", B_T_TZ_INST); def_native(tzp, "getPossibleInstantsFor", B_T_TZ_POSS);
            def_native(tzp, "equals", B_T_TZ_EQ); def_native(tzp, "toString", B_T_TZ_STR); def_native(tzp, "getId", B_T_TZ_STR);
            Obj *calc = obj_new(OBJ_NATIVE); calc->native_id = B_T_CAL_CTOR; calc->name = xstrdup("Calendar");
            Obj *calp = obj_new(OBJ_OBJECT); calp->proto = vm->object_proto;
            obj_set(calc, "prototype", v_obj(calp)); obj_set(calp, "constructor", v_obj(calc)); { Prop *cp = obj_find_prop(calp, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(calp, "Symbol.\037toStringTag", v_str("Temporal.Calendar")); { Prop *tp = obj_find_prop(calp, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            def_native(calc, "from", B_T_CAL_FROM);
            def_native(calp, "equals", B_T_CAL_EQ); def_native(calp, "toString", B_T_CAL_STR); def_native(calp, "getId", B_T_CAL_STR);
            def_native(calp, "dateFromFields", B_T_CAL_DF); def_native(calp, "yearMonthFromFields", B_T_CAL_YMF); def_native(calp, "monthDayFromFields", B_T_CAL_MDF);
            def_native(calp, "dateAdd", B_T_CAL_ADD); def_native(calp, "dateUntil", B_T_CAL_UNTIL);
            obj_set(T, "Calendar", v_obj(calc)); obj_set(T, "TimeZone", v_obj(tzc)); env_define(g, "Temporal", v_obj(T));
        }
    }
    Obj *xhr_ctor = obj_new(OBJ_NATIVE); xhr_ctor->native_id = B_XMLHTTPREQUEST; xhr_ctor->name = xstrdup("XMLHttpRequest");
    env_define(g, "XMLHttpRequest", v_obj(xhr_ctor));
    Obj *up_ctor = obj_new(OBJ_NATIVE); up_ctor->native_id = B_URLPATTERN; up_ctor->name = xstrdup("URLPattern");
    { Obj *up_proto = obj_new(OBJ_OBJECT); up_proto->proto = vm->object_proto;
      obj_set(up_proto, "constructor", v_obj(up_ctor));
      def_native(up_proto, "test", B_UP_TEST); def_native(up_proto, "exec", B_UP_EXEC);
      obj_set(up_ctor, "prototype", v_obj(up_proto)); init_builtin_ctor_meta(up_ctor, "URLPattern", 0); }
    env_define(g, "URLPattern", v_obj(up_ctor));
    Obj *iter_glob = obj_new(OBJ_NATIVE); iter_glob->native_id = B_ITERATOR_GLOBAL; iter_glob->name = xstrdup("Iterator"); iter_glob->proto = vm->function_proto;
    obj_set(iter_glob, "from", make_native_value(B_ITERATOR_FROM, "from"));
    { Prop *fp = obj_find_prop(iter_glob, "from"); if (fp) { fp->writable = 1; fp->enumerable = 0; fp->configurable = 1; } }
    obj_set(iter_glob, "concat", make_native_value(B_ITER_CONCAT, "concat"));
    { Prop *cp = obj_find_prop(iter_glob, "concat"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    obj_define_data(iter_glob, "zip", make_native_value(B_ITER_ZIP, "zip"), 1, 0, 1);
    obj_define_data(iter_glob, "zipKeyed", make_native_value(B_ITER_ZIPKEYED, "zipKeyed"), 1, 0, 1);
    vm->iterator_ctor = iter_glob;
    {
        Obj *ip = obj_new(OBJ_OBJECT); ip->proto = vm->object_proto;
        const char *names[] = {"map","filter","take","drop","flatMap","reduce","toArray","forEach","some","every","find"};
        int ids[] = {B_IH_MAP,B_IH_FILTER,B_IH_TAKE,B_IH_DROP,B_IH_FLATMAP,B_IH_REDUCE,B_IH_TOARRAY,B_IH_FOREACH,B_IH_SOME,B_IH_EVERY,B_IH_FIND};
        for (int ii=0; ii<(int)(sizeof(names)/sizeof(names[0])); ii++) obj_define_data(ip, names[ii], make_native_value(ids[ii], names[ii]), 1, 0, 1);
        def_native(ip, "take", B_IH_TAKE);
        def_native(ip, "drop", B_IH_DROP);
        obj_define_data(ip, "toAsync", make_native_value(B_AITER_TOASYNC, "toAsync"), 1, 0, 1);
        obj_define_data(ip, "Symbol.\037iterator", make_native_value(B_ITER_SELF, "[Symbol.iterator]"), 1, 0, 1);
        obj_define_data(ip, "Symbol.\037dispose", make_native_value(B_ITER_DISPOSE, "[Symbol.dispose]"), 1, 0, 1);
        obj_define_accessor(ip, "constructor", make_native_value(B_ITER_CTOR_GET, "get constructor"), make_native_value(B_ITER_CTOR_SET, "set constructor"));
        { Prop *cp = obj_find_prop(ip, "constructor"); if (cp) { cp->enumerable = 0; cp->configurable = 1; } }
        obj_define_accessor(ip, "Symbol.\037toStringTag", make_native_value(B_ITER_TAG_GET, "get [Symbol.toStringTag]"), make_native_value(B_ITER_TAG_SET, "set [Symbol.toStringTag]"));
        { Prop *tp = obj_find_prop(ip, "Symbol.\037toStringTag"); if (tp) { tp->enumerable = 0; tp->configurable = 1; } }
        obj_set(iter_glob, "prototype", v_obj(ip));
        vm->iterator_proto = ip;
        if (vm->intl_seg_proto) {
            Obj *sp = obj_new(OBJ_OBJECT); sp->proto = ip;
            def_native(sp, "containing", B_SEG_CONTAINING);
            def_native(sp, "Symbol.\037iterator", B_SEG_ITER);
            vm->intl_segments_proto = sp;
            Obj *sip = obj_new(OBJ_OBJECT); sip->proto = ip;
            def_native(sip, "next", B_SEG_NEXT);
            vm->intl_segiter_proto = sip;
        }
        Obj *wip = obj_new(OBJ_OBJECT); wip->proto = ip;
        def_native(wip, "next", B_IH_NEXT);
        def_native(wip, "return", B_IH_RETURN);
        vm->wrap_iter_proto = wip;
        Obj *ihp = obj_new(OBJ_OBJECT); ihp->proto = ip;
        def_native(ihp, "next", B_IH_NEXT);
        def_native(ihp, "return", B_IH_RETURN);
        obj_define_data(ihp, "Symbol.\037toStringTag", v_str("Iterator Helper"), 0, 0, 1);
        vm->iterator_helper_proto = ihp;
        Obj *mip = obj_new(OBJ_OBJECT); mip->proto = ip;
        def_native(mip, "next", B_MAP_ITER_NEXT);
        obj_define_data(mip, "Symbol.\037toStringTag", v_str("Map Iterator"), 0, 0, 1);
        vm->map_iter_proto = mip;
        Obj *sip = obj_new(OBJ_OBJECT); sip->proto = ip;
        def_native(sip, "next", B_SET_ITER_NEXT);
        obj_define_data(sip, "Symbol.\037toStringTag", v_str("Set Iterator"), 0, 0, 1);
        vm->set_iter_proto = sip;
        Obj *aip = obj_new(OBJ_OBJECT); aip->proto = ip;
        def_native(aip, "next", B_ARRAY_ITER_NEXT);
        obj_define_data(aip, "Symbol.\037toStringTag", v_str("Array Iterator"), 0, 0, 1);
        vm->array_iter_proto = aip;
        Obj *stip = obj_new(OBJ_OBJECT); stip->proto = ip;
        def_native(stip, "next", B_ARRAY_ITER_NEXT);
        obj_define_data(stip, "Symbol.\037toStringTag", v_str("String Iterator"), 0, 0, 1);
        vm->string_iter_proto = stip;
        Obj *rip = obj_new(OBJ_OBJECT); rip->proto = ip;
        def_native(rip, "next", B_RE_MATCHALL_NEXT);
        obj_define_data(rip, "Symbol.\037toStringTag", v_str("RegExp String Iterator"), 0, 0, 1);
        vm->regexp_iter_proto = rip;
    }
    env_define(g, "Iterator", v_obj(iter_glob));
    {
        Obj *aip = obj_new(OBJ_OBJECT); aip->proto = vm->object_proto;
        const char *anames[] = {"map","filter","take","drop","flatMap","reduce","toArray","forEach","some","every","find"};
        int aids[] = {B_AITER_MAP,B_AITER_FILTER,B_AITER_TAKE,B_AITER_DROP,B_AITER_FLATMAP,B_AITER_REDUCE,B_AITER_TOARRAY,B_AITER_FOREACH,B_AITER_SOME,B_AITER_EVERY,B_AITER_FIND};
        for (int ii=0; ii<(int)(sizeof(anames)/sizeof(anames[0])); ii++) obj_define_data(aip, anames[ii], make_native_value(aids[ii], anames[ii]), 1, 0, 1);
        obj_define_data(aip, "Symbol.\037asyncIterator", make_native_value(B_ITER_SELF, "[Symbol.asyncIterator]"), 1, 0, 1);
        obj_define_accessor(aip, "constructor", make_native_value(B_AITER_CTOR_GET, "get constructor"), make_native_value(B_AITER_CTOR_SET, "set constructor"));
        { Prop *cp = obj_find_prop(aip, "constructor"); if (cp) { cp->enumerable = 0; cp->configurable = 1; } }
        obj_define_accessor(aip, "Symbol.\037toStringTag", make_native_value(B_AITER_TAG_GET, "get [Symbol.toStringTag]"), make_native_value(B_AITER_TAG_SET, "set [Symbol.toStringTag]"));
        { Prop *tp = obj_find_prop(aip, "Symbol.\037toStringTag"); if (tp) { tp->enumerable = 0; tp->configurable = 1; } }
        vm->async_iterator_proto = aip;
        Obj *ac = obj_new(OBJ_NATIVE); ac->native_id = B_ASYNC_ITERATOR_GLOBAL; ac->name = xstrdup("AsyncIterator"); ac->proto = vm->function_proto;
        obj_define_data(ac, "from", make_native_value(B_AITER_FROM, "from"), 1, 0, 1);
        obj_define_data(ac, "prototype", v_obj(aip), 0, 0, 0);
        vm->async_iterator_ctor = ac;
        Obj *awip = obj_new(OBJ_OBJECT); awip->proto = aip;
        def_native(awip, "next", B_AITER_NEXT);
        def_native(awip, "return", B_AITER_RETURN);
        vm->async_wrap_iter_proto = awip;
        Obj *ahp = obj_new(OBJ_OBJECT); ahp->proto = aip;
        def_native(ahp, "next", B_AITER_NEXT);
        def_native(ahp, "return", B_AITER_RETURN);
        obj_define_data(ahp, "Symbol.\037toStringTag", v_str("Async Iterator Helper"), 0, 0, 1);
        vm->async_iterator_helper_proto = ahp;
        env_define(g, "AsyncIterator", v_obj(ac));
    }
    Obj *ds_proto = obj_new(OBJ_OBJECT); ds_proto->proto = vm->object_proto;
    Obj *ds_ctor = obj_new(OBJ_NATIVE); ds_ctor->native_id = B_DISPOSABLESTACK; ds_ctor->name = xstrdup("DisposableStack");
    obj_set(ds_ctor, "prototype", v_obj(ds_proto));
    { Prop *pp = obj_find_prop(ds_ctor, "prototype"); if (pp) pp->enumerable = 0; }
    obj_set(ds_proto, "constructor", v_obj(ds_ctor));
    { Prop *cp = obj_find_prop(ds_proto, "constructor"); if (cp) cp->enumerable = 0; }
    def_native(ds_proto, "use", B_DS_USE);
    def_native(ds_proto, "adopt", B_DS_ADOPT);
    def_native(ds_proto, "defer", B_DS_DEFER);
    def_native(ds_proto, "dispose", B_DS_DISPOSE);
    def_native(ds_proto, "move", B_DS_MOVE);
    obj_set(ds_proto, "disposed", v_undef());
    obj_define_accessor(ds_proto, "disposed", make_native_value(B_DS_DISPOSED_GET, "get disposed"), v_undef());
    { Prop *dp = obj_find_prop(ds_proto, "disposed"); if (dp) dp->enumerable = 0; }
    def_native(ds_proto, "Symbol.\037dispose", B_DS_DISPOSE);
    obj_set(ds_proto, "Symbol.\037toStringTag", v_str("DisposableStack"));
    { Prop *tp = obj_find_prop(ds_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    vm->disposable_stack_proto = ds_proto;
    env_define(g, "DisposableStack", v_obj(ds_ctor));
    Obj *ads_proto = obj_new(OBJ_OBJECT); ads_proto->proto = vm->object_proto;
    Obj *ads_ctor = obj_new(OBJ_NATIVE); ads_ctor->native_id = B_ASYNC_DISPOSABLESTACK; ads_ctor->name = xstrdup("AsyncDisposableStack");
    obj_set(ads_ctor, "prototype", v_obj(ads_proto));
    { Prop *pp = obj_find_prop(ads_ctor, "prototype"); if (pp) pp->enumerable = 0; }
    obj_set(ads_proto, "constructor", v_obj(ads_ctor));
    { Prop *cp = obj_find_prop(ads_proto, "constructor"); if (cp) cp->enumerable = 0; }
    def_native(ads_proto, "use", B_ADS_USE);
    def_native(ads_proto, "adopt", B_ADS_ADOPT);
    def_native(ads_proto, "defer", B_ADS_DEFER);
    def_native(ads_proto, "disposeAsync", B_ADS_DISPOSEASYNC);
    def_native(ads_proto, "move", B_ADS_MOVE);
    obj_set(ads_proto, "disposed", v_undef());
    obj_define_accessor(ads_proto, "disposed", make_native_value(B_ADS_DISPOSED_GET, "get disposed"), v_undef());
    { Prop *dp = obj_find_prop(ads_proto, "disposed"); if (dp) dp->enumerable = 0; }
    def_native(ads_proto, "Symbol.\037asyncDispose", B_ADS_DISPOSEASYNC);
    obj_set(ads_proto, "Symbol.\037toStringTag", v_str("AsyncDisposableStack"));
    { Prop *tp = obj_find_prop(ads_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
    vm->async_disposable_stack_proto = ads_proto;
    env_define(g, "AsyncDisposableStack", v_obj(ads_ctor));
    Obj *global_obj = obj_new(OBJ_OBJECT);
    obj_set(global_obj, "closed", v_bool(0)); env_define(g, "closed", v_bool(0)); obj_set(global_obj, "origin", v_str("null")); env_define(g, "origin", v_str("null")); obj_set(global_obj, "isSecureContext", v_bool(1)); env_define(g, "isSecureContext", v_bool(1)); obj_set(global_obj, "opener", v_null()); env_define(g, "opener", v_null());
    obj_set(global_obj, "onload", v_null()); env_define(g, "onload", v_null()); obj_set(global_obj, "onbeforeunload", v_null()); obj_set(global_obj, "onunload", v_null()); obj_set(global_obj, "onpopstate", v_null()); obj_set(global_obj, "onhashchange", v_null()); obj_set(global_obj, "onstorage", v_null()); obj_set(global_obj, "onclick", v_null()); obj_set(global_obj, "onkeydown", v_null()); obj_set(global_obj, "onkeyup", v_null()); obj_set(global_obj, "onfocus", v_null()); obj_set(global_obj, "onblur", v_null()); obj_set(global_obj, "ononline", v_null()); obj_set(global_obj, "onoffline", v_null()); obj_set(global_obj, "onpageshow", v_null()); obj_set(global_obj, "onpagehide", v_null()); obj_set(global_obj, "onorientationchange", v_null()); obj_set(global_obj, "onerror", v_null()); env_define(g, "onerror", v_null()); obj_set(global_obj, "onresize", v_null()); env_define(g, "onresize", v_null()); obj_set(global_obj, "onmessage", v_null()); env_define(g, "onmessage", v_null()); { const char *wev[] = {"onmessageerror","onlanguagechange","onrejectionhandled","onunhandledrejection","ondevicemotion","ondeviceorientation","onbeforeinstallprompt","onappinstalled","onactivate","onfetch","onscroll","onscrollend","onsecuritypolicyviolation","onpointerlockerror","onpointerlockchange","onwheel","oncontextmenu","ondragstart","ondrag","ondragend","ondragenter","ondragleave","ondragover","ondrop","oninput","onchange","onsubmit","onreset","onselect","oninvalid","oncut","oncopy","onpaste","ontouchstart","ontouchmove","ontouchend","ontouchcancel","onplay","onpause","onended","onvolumechange","ontimeupdate","onloadstart","onprogress","oncanplay","onplaying","onwaiting","onseeking","onseeked"}; for (int i=0;i<48;i++){ obj_set(global_obj, wev[i], v_null()); env_define(g, wev[i], v_null()); } }
    obj_set(global_obj, "innerWidth", v_num(1024)); env_define(g, "innerWidth", v_num(1024)); obj_set(global_obj, "innerHeight", v_num(768)); env_define(g, "innerHeight", v_num(768)); obj_set(global_obj, "outerWidth", v_num(1024)); env_define(g, "outerWidth", v_num(1024)); obj_set(global_obj, "outerHeight", v_num(768)); env_define(g, "outerHeight", v_num(768));
    obj_set(global_obj, "devicePixelRatio", v_num(1)); env_define(g, "devicePixelRatio", v_num(1)); obj_set(global_obj, "scrollX", v_num(0)); env_define(g, "scrollX", v_num(0)); obj_set(global_obj, "scrollY", v_num(0)); env_define(g, "scrollY", v_num(0)); obj_set(global_obj, "pageXOffset", v_num(0)); env_define(g, "pageXOffset", v_num(0)); obj_set(global_obj, "pageYOffset", v_num(0)); env_define(g, "pageYOffset", v_num(0));
    obj_set(global_obj, "screenX", v_num(0)); env_define(g, "screenX", v_num(0)); obj_set(global_obj, "screenY", v_num(0)); env_define(g, "screenY", v_num(0)); obj_set(global_obj, "name", v_str("")); env_define(g, "name", v_str("")); obj_set(global_obj, "status", v_str("")); env_define(g, "status", v_str("")); def_native(global_obj, "stop", B_DOM_NOOP); env_define(g, "stop", make_native_value(B_DOM_NOOP, "stop"));
    { Obj *vv = obj_new(OBJ_OBJECT); obj_set(vv, "width", v_num(1024)); obj_set(vv, "height", v_num(768)); obj_set(vv, "offsetLeft", v_num(0)); obj_set(vv, "offsetTop", v_num(0)); obj_set(vv, "pageLeft", v_num(0)); obj_set(vv, "pageTop", v_num(0)); obj_set(vv, "scale", v_num(1)); obj_set(vv, "onresize", v_null()); obj_set(vv, "onscroll", v_null()); obj_set(vv, "onscrollend", v_null()); def_native(vv, "addEventListener", B_DOM_NOOP); def_native(vv, "removeEventListener", B_DOM_NOOP); def_native(vv, "dispatchEvent", B_DOM_NOOP); obj_set(global_obj, "visualViewport", v_obj(vv)); env_define(g, "visualViewport", v_obj(vv)); }
    { const char *bars[] = {"menubar","toolbar","locationbar","personalbar","scrollbars","statusbar","directories"}; for (int i = 0; i < 7; i++) { Obj *bp = obj_new(OBJ_OBJECT); obj_set(bp, "visible", v_bool(1)); obj_set(global_obj, bars[i], v_obj(bp)); env_define(g, bars[i], v_obj(bp)); } }
    obj_set(global_obj, "crossOriginIsolated", v_bool(0)); env_define(g, "crossOriginIsolated", v_bool(0)); { Value nv = env_get(g, "navigator"); if (nv.t == V_OBJ) { obj_set(global_obj, "clientInformation", nv); env_define(g, "clientInformation", nv); } }
    { Obj *sm = obj_new(OBJ_OBJECT); def_native(sm, "matchMedium", B_DOM_NOOP); obj_set(global_obj, "styleMedia", v_obj(sm)); }
    { Obj *lq = obj_new(OBJ_OBJECT); def_native(lq, "setConsumer", B_DOM_NOOP); obj_set(global_obj, "launchQueue", v_obj(lq)); env_define(g, "launchQueue", v_obj(lq)); Obj *dpp = obj_new(OBJ_OBJECT); obj_set(dpp, "window", v_null()); def_native(dpp, "requestWindow", B_FS_PICK); obj_set(global_obj, "documentPictureInPicture", v_obj(dpp)); Obj *wco = obj_new(OBJ_OBJECT); obj_set(wco, "visible", v_bool(0)); obj_set(global_obj, "windowControlsOverlay", v_obj(wco)); def_global_native(g, "getScreenDetails", B_FS_PICK); }
    { Obj *wp = obj_new(OBJ_OBJECT); wp->proto = vm->event_target_proto ? vm->event_target_proto : vm->object_proto; obj_set(wp, "Symbol.\037toStringTag", v_str("Window")); Obj *wc = obj_new(OBJ_NATIVE); wc->native_id = B_CTOR_GENERIC; wc->name = xstrdup("Window"); obj_set(wc, "prototype", v_obj(wp)); obj_set(wp, "constructor", v_obj(wc)); env_define(g, "Window", v_obj(wc)); global_obj->proto = wp; }
    global_obj->global_env = g;
    vm->global_object = global_obj;
    env_define(g, "globalThis", v_obj(global_obj));
    env_define(g, "global", v_obj(global_obj));
    {
        Obj *c;
        c = obj_new(OBJ_NATIVE); c->native_id = B_MUTATIONOBS; c->name = xstrdup("MutationObserver"); env_define(g, "MutationObserver", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_RO; c->name = xstrdup("ResizeObserver"); env_define(g, "ResizeObserver", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_IO; c->name = xstrdup("IntersectionObserver"); env_define(g, "IntersectionObserver", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_PO; c->name = xstrdup("PerformanceObserver"); env_define(g, "PerformanceObserver", v_obj(c)); { Obj *set = obj_new(OBJ_ARRAY); const char *sn[] = {"mark","measure","resource","navigation","paint","longtask","event","element","layout-shift","largest-contentful-paint"}; for (int si=0; si<10; si++) array_push_raw(set, v_str(sn[si])); obj_set(c, "supportedEntryTypes", v_obj(set)); }
        c = obj_new(OBJ_NATIVE); c->native_id = B_BC; c->name = xstrdup("BroadcastChannel"); env_define(g, "BroadcastChannel", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_MC; c->name = xstrdup("MessageChannel"); env_define(g, "MessageChannel", v_obj(c));
        Obj *cssns = obj_new(OBJ_OBJECT); def_native(cssns, "escape", B_CSS_ESCAPE); def_native(cssns, "supports", B_CSS_SUPPORTS); def_native(cssns, "registerProperty", B_CSS_REGPROP); def_native(cssns, "unregisterProperty", B_CSS_REGPROP); def_native(cssns, "parse", B_CTOR_GENERIC); def_native(cssns, "parseAll", B_CTOR_GENERIC); def_native(cssns, "px", B_CTOR_GENERIC); def_native(cssns, "number", B_CTOR_GENERIC); def_native(cssns, "percent", B_CTOR_GENERIC); def_native(cssns, "deg", B_CTOR_GENERIC); def_native(cssns, "rad", B_CTOR_GENERIC); def_native(cssns, "grad", B_CTOR_GENERIC); def_native(cssns, "turn", B_CTOR_GENERIC); { Value csvv = env_get(g, "CSSStyleValue"); if (csvv.t == V_OBJ) { Obj *csv = csvv.u.o; def_native(csv, "parse", B_CTOR_GENERIC); def_native(csv, "parseAll", B_CTOR_GENERIC); } }
        { Obj *hlreg = obj_new(OBJ_OBJECT); def_native(hlreg, "set", B_HIGHLIGHTS_OP); def_native(hlreg, "get", B_HIGHLIGHTS_OP); def_native(hlreg, "delete", B_HIGHLIGHTS_OP); def_native(hlreg, "clear", B_HIGHLIGHTS_OP); def_native(hlreg, "has", B_HIGHLIGHTS_OP); obj_set(cssns, "highlights", v_obj(hlreg)); obj_set(cssns, "numbered", v_null()); }
    env_define(g, "CSS", v_obj(cssns));
        c = obj_new(OBJ_NATIVE); c->native_id = B_MATCHMEDIA; c->name = xstrdup("matchMedia"); env_define(g, "matchMedia", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_REPORTERROR; c->name = xstrdup("reportError"); env_define(g, "reportError", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_CANVAS_OP; c->name = xstrdup("CanvasRenderingContext2D"); env_define(g, "CanvasRenderingContext2D", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_FONTFACE_CTOR; c->name = xstrdup("FontFace"); env_define(g, "FontFace", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_DOC_CTOR; c->name = xstrdup("Document"); def_native(c, "parseHTMLUnsafe", B_DOC_PARSEUNSAFE); if (!vm->document_proto) { vm->document_proto = obj_new(OBJ_OBJECT); vm->document_proto->proto = vm->node_proto; obj_set(vm->document_proto, "Symbol.\037toStringTag", v_str("Document")); } obj_set(c, "prototype", v_obj(vm->document_proto)); obj_set(vm->document_proto, "constructor", v_obj(c)); env_define(g, "Document", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_DOC_CTOR; c->name = xstrdup("HTMLDocument"); { Obj *hp = vm->htmldoc_proto ? vm->htmldoc_proto : obj_new(OBJ_OBJECT); if (!vm->htmldoc_proto) { hp->proto = vm->document_proto; vm->htmldoc_proto = hp; } obj_set(hp, "constructor", v_obj(c)); obj_set(hp, "Symbol.\037toStringTag", v_str("HTMLDocument")); obj_set(c, "prototype", v_obj(hp)); } env_define(g, "HTMLDocument", v_obj(c));
        const char *ctags[] = {"HTMLInputElement","HTMLCanvasElement","HTMLDivElement","HTMLSpanElement","HTMLAnchorElement","HTMLImageElement","HTMLButtonElement","HTMLFormElement","HTMLSelectElement","HTMLTextAreaElement","HTMLIFrameElement","HTMLScriptElement","HTMLStyleElement","HTMLVideoElement","HTMLAudioElement","HTMLTableElement","HTMLUListElement","HTMLLIElement","HTMLBodyElement","HTMLHeadElement","HTMLHtmlElement",NULL};
        for (int i = 0; ctags[i]; i++) { c = obj_new(OBJ_NATIVE); c->native_id = B_DOM_CREATE_ELEM; c->name = xstrdup(ctags[i]); env_define(g, ctags[i], v_obj(c)); }
        c = obj_new(OBJ_NATIVE); c->native_id = B_IMAGE_CTOR; c->name = xstrdup("Image"); env_define(g, "Image", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_HTML_AUDIO_CTOR; c->name = xstrdup("Audio"); env_define(g, "Audio", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_IMAGEDATA_CTOR; c->name = xstrdup("ImageData"); env_define(g, "ImageData", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_PATH2D_CTOR; c->name = xstrdup("Path2D"); env_define(g, "Path2D", v_obj(c));
        c = obj_new(OBJ_NATIVE); c->native_id = B_OFFSCREEN_CTOR; c->name = xstrdup("OffscreenCanvas"); env_define(g, "OffscreenCanvas", v_obj(c));
        { Obj *cu = obj_new(OBJ_NATIVE); cu->native_id = B_CSSUNIT_CTOR; cu->name = xstrdup("CSSUnitValue"); env_define(g, "CSSUnitValue", v_obj(cu)); }
        const char *xctors[] = {"VideoFrame","EncodedVideoChunk","VideoDecoder","VideoEncoder","AudioDecoder","AudioEncoder","MediaStreamTrackProcessor","MediaStreamTrackGenerator","FileSystemObserver","EyeDropper","IdleDetector","PressureObserver","HTMLDialogElement","HTMLTemplateElement","HTMLSlotElement","HTMLDetailsElement","HTMLProgressElement","HTMLMeterElement","HTMLFieldSetElement","HTMLLabelElement","HTMLOutputElement","HTMLMenuElement","HTMLPictureElement","HTMLSourceElement","HTMLTrackElement","HTMLBRElement","HTMLHRElement","HTMLPreElement","HTMLQuoteElement","HTMLModElement","HTMLTimeElement","HTMLDataElement","HTMLDataListElement","HTMLMapElement","HTMLAreaElement","HTMLBaseElement","HTMLMetaElement","HTMLLinkElement","HTMLTitleElement","HTMLHeadingElement","HTMLParagraphElement","HTMLDListElement","HTMLOListElement","HTMLTableCaptionElement","HTMLTableSectionElement","SVGSVGElement","SVGGElement","SVGPathElement","SVGTextElement","SVGRectElement","SVGCircleElement","SVGEllipseElement","SVGLineElement","SVGPolylineElement","SVGPolygonElement","SVGImageElement","SVGUseElement","SVGSymbolElement","SVGForeignObjectElement","SVGDefsElement","SVGStyleElement","SVGTitleElement","SVGDescElement","SVGMetadataElement","SVGAnimateElement","SVGAnimateMotionElement","SVGAnimateTransformElement","SVGMPathElement","SVGSetElement","SVGFilterElement","SVGFEBlendElement","SVGFEColorMatrixElement","SVGFECompositeElement","SVGFEGaussianBlurElement","SVGFEMergeElement","SVGFEMorphologyElement","SVGFEOffsetElement","SVGFETileElement","SVGFETurbulenceElement","SVGMarkerElement","SVGPatternElement","SVGLinearGradientElement","SVGRadialGradientElement","SVGStopElement","SVGClipPathElement","SVGMaskElement","SVGTextPathElement","SVGTextPositioningElement","SVGGeometryElement","SVGElement","SVGGraphicsElement","HTMLUnknownElement","HTMLCollection","HTMLAllCollection","HTMLFormControlsCollection","HTMLOptionsCollection","DOMStringMap","DOMTokenList","NamedNodeMap","StyleSheetList","CSSRuleList","CSSStyleSheet","CSSRule","CSSStyleRule","CSSMediaRule","CSSKeyframesRule","CSSKeyframeRule","CSSImportRule","CSSFontFaceRule","CSSSupportsRule","CSSNamespaceRule","CSSPageRule","CSSGroupingRule","CSSLayerBlockRule","CSSPropertyRule","CSSNumericValue","CSSUnitValue","CSSKeywordValue","CSSMathSum","CSSMathProduct","CSSMathMin","CSSMathMax","CSSMathNegate","CSSMathInvert","CSSMathClamp","CSSTransformValue","CSSTranslate","CSSRotate","CSSScale","CSSSkew","CSSPerspective","CSSMatrixComponent","CSSTransition","CSSAnimation","AnimationTimeline","DocumentTimeline","ScrollTimeline","ViewTimeline","AnimationPlaybackEvent","KeyframeEffect","AudioParam","AudioNode","AudioDestinationNode","GainNode","OscillatorNode","AnalyserNode","BiquadFilterNode","BufferSourceNode","AudioBufferSourceNode","ChannelSplitterNode","ChannelMergerNode","ConvolverNode","DelayNode","DynamicsCompressorNode","IIRFilterNode","PannerNode","StereoPannerNode","ConstantSourceNode","AudioScheduledSourceNode","AudioListener","MediaElementAudioSourceNode","MediaStreamAudioSourceNode","Worklet","AudioWorklet","AudioWorkletNode","WorkletNode","FileSystemHandle","FileSystemFileHandle","FileSystemDirectoryHandle","FileSystemWritableFileStream","FileSystemSyncAccessHandle","StorageManager","Clipboard","ClipboardItem","Navigation","NavigationHistoryEntry","NavigationTransition","NavigationPreloadManager","CookieStore","Crypto","SubtleCrypto","CryptoKey","HTMLElement","Element","Node","EventTarget","DOMException","AbortController","AbortSignal","Blob","File","FileList","FileReader","FormData","Headers","Request","Response","URL","URLSearchParams","URLPattern","TextEncoder","TextDecoder","TextEncoderStream","TextDecoderStream","CompressionStream","DecompressionStream","ReadableStream","WritableStream","TransformStream","ByteLengthQueuingStrategy","CountQueuingStrategy","BroadcastChannel","MessageChannel","MessagePort","Worker","SharedWorker","WebSocket","EventSource","XMLHttpRequest","XMLSerializer","DOMParser","ImageBitmap","ImageData","Path2D","CanvasGradient","CanvasPattern","CanvasRenderingContext2D","OffscreenCanvasRenderingContext2D","WebGLRenderingContext","WebGL2RenderingContext","WebGLProgram","WebGLShader","WebGLBuffer","WebGLTexture","WebGLFramebuffer","WebGLRenderbuffer","WebGLUniformLocation","WebGLActiveInfo","WebGLShaderPrecisionFormat","GPU","GPUAdapter","GPUDevice","GPUQueue","GPUBuffer","GPUTexture","GPUSampler","GPUBindGroup","GPUPipelineLayout","GPUShaderModule","GPUComputePipeline","GPURenderPipeline","GPUCommandEncoder","GPUCommandBuffer","GPURenderPassEncoder","GPUComputePassEncoder","MediaDevices","MediaStream","MediaStreamTrack","MediaRecorder","RTCPeerConnection","RTCSessionDescription","RTCIceCandidate","RTCDataChannel","RTCRtpSender","RTCRtpReceiver","RTCRtpTransceiver","PushManager","ServiceWorkerRegistration","ServiceWorker","ServiceWorkerContainer","Notification","Geolocation","Permissions","PermissionStatus","BatteryManager","NetworkInformation","Vibration","Scheduling","LockManager","Lock","MediaSession","ScreenOrientation","WakeLock","WakeLockSentinel","CredentialsContainer","PasswordCredential","FederatedCredential","PublicKeyCredential","AuthenticatorAssertionResponse","AuthenticatorAttestationResponse","UserAgentData","IndexedDB","IDBFactory","IDBDatabase","IDBObjectStore","IDBTransaction","IDBRequest","IDBCursor","IDBIndex","IDBKeyRange","IDBOpenDBRequest","IDBVersionChangeEvent","CacheStorage","Cache","BackgroundFetchManager","BackgroundFetchRegistration","SyncManager","PeriodicSyncManager","ContactsManager","ShareData","FileSystemDirectoryEntry","FileSystemFileEntry","FileSystemEntry","FileSystemDirectoryReader","FileSystemFileSystem","DirectoryEntry","DirectoryReader","FileEntry","Entry","WebKitFileSystem","ResizeObserver","MutationObserver","IntersectionObserver","PerformanceObserver","ReportingObserver","MutationRecord","IntersectionObserverEntry","PerformanceEntry","PerformanceMark","PerformanceMeasure","PerformanceResourceTiming","PerformanceNavigationTiming","PerformancePaintTiming","PerformanceLongTaskTiming","PerformanceEventTiming","ElementInternals","CustomElementRegistry","ShadowRoot","DocumentFragment","Range","Selection","StaticRange","AbstractRange","TreeWalker","NodeIterator","NodeFilter","TreeWalker","XPathEvaluator","XPathExpression","XPathResult","XPathNSResolver","XSLTProcessor","CSSStyleDeclaration","MediaQueryList","MediaQueryListEvent","Screen","History","Location","Navigator","PluginArray","MimeTypeArray","Plugin","MimeType","External","BarProp","Storage","StorageEvent","PopStateEvent","HashChangeEvent","PageTransitionEvent","BeforeUnloadEvent","ErrorEvent","PromiseRejectionEvent","MessageEvent","CloseEvent","ProgressEvent","CustomEvent","UIEvent","MouseEvent","PointerEvent","TouchEvent","Touch","TouchList","KeyboardEvent","WheelEvent","DragEvent","DataTransfer","DataTransferItem","DataTransferItemList","ClipboardEvent","InputEvent","CompositionEvent","FocusEvent","AnimationEvent","TransitionEvent","SecurityPolicyViolationEvent","WebGLContextEvent","OfflineAudioCompletionEvent","IDBRequestEvent","AudioProcessingEvent","ScriptProcessorNode","OfflineAudioContext","OscillatorType","AudioBuffer","AudioContext","BaseAudioContext","DOMRect","DOMRectReadOnly","DOMPoint","DOMPointReadOnly","DOMPointInit","DOMMatrix","DOMMatrixReadOnly","DOMQuad","DOMStringList","DOMImplementation","DocumentType","ProcessingInstruction","CDATASection","Attr","CharacterData","Text","Comment","Document","HTMLDocument","XMLDocument","SVGDocument"};
        for (size_t xi = 0; xi < sizeof(xctors)/sizeof(xctors[0]); xi++) {
            if (env_get(g, xctors[xi]).t != V_UNDEF) continue;
            Obj *xc = obj_new(OBJ_NATIVE); xc->native_id = B_CTOR_GENERIC; xc->name = xstrdup(xctors[xi]); Obj *xp = obj_new(OBJ_OBJECT); obj_set(xp, "constructor", v_obj(xc)); obj_set(xc, "prototype", v_obj(xp)); env_define(g, xctors[xi], v_obj(xc));
        }
    }
    { Obj *rptc = obj_new(OBJ_NATIVE); rptc->native_id = B_REPORT; rptc->name = xstrdup("Report"); env_define(g, "Report", v_obj(rptc)); }
    {
        Obj *bq_ctor = obj_new(OBJ_NATIVE); bq_ctor->native_id = B_BQS_CTOR; bq_ctor->name = xstrdup("ByteLengthQueuingStrategy");
        Obj *bq_proto = obj_new(OBJ_OBJECT); bq_proto->proto = vm->object_proto; vm->byte_qs_proto = bq_proto;
        def_native(bq_proto, "size", B_BQS_SIZE);
        obj_define_accessor(bq_proto, "highWaterMark", make_native_value(B_BQS_HWM_GET, "get highWaterMark"), v_undef());
        obj_set(bq_proto, "Symbol.\037toStringTag", v_str("ByteLengthQueuingStrategy"));
        { Prop *tp = obj_find_prop(bq_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
        obj_set(bq_proto, "constructor", v_obj(bq_ctor));
        { Prop *cp = obj_find_prop(bq_proto, "constructor"); if (cp) cp->enumerable = 0; }
        obj_set(bq_ctor, "prototype", v_obj(bq_proto));
        env_define(g, "ByteLengthQueuingStrategy", v_obj(bq_ctor));
        Obj *cq_ctor = obj_new(OBJ_NATIVE); cq_ctor->native_id = B_CQS_CTOR; cq_ctor->name = xstrdup("CountQueuingStrategy");
        Obj *cq_proto = obj_new(OBJ_OBJECT); cq_proto->proto = vm->object_proto; vm->count_qs_proto = cq_proto;
        def_native(cq_proto, "size", B_CQS_SIZE);
        obj_define_accessor(cq_proto, "highWaterMark", make_native_value(B_CQS_HWM_GET, "get highWaterMark"), v_undef());
        obj_set(cq_proto, "Symbol.\037toStringTag", v_str("CountQueuingStrategy"));
        { Prop *tp = obj_find_prop(cq_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
        obj_set(cq_proto, "constructor", v_obj(cq_ctor));
        { Prop *cp = obj_find_prop(cq_proto, "constructor"); if (cp) cp->enumerable = 0; }
        obj_set(cq_ctor, "prototype", v_obj(cq_proto));
        env_define(g, "CountQueuingStrategy", v_obj(cq_ctor));
    }
    { Obj *sanc = obj_new(OBJ_NATIVE); sanc->native_id = B_SANITIZER_CTOR; sanc->name = xstrdup("Sanitizer"); env_define(g, "Sanitizer", v_obj(sanc)); }
    { Obj *dtc = obj_new(OBJ_NATIVE); dtc->native_id = B_DATATRANSFER; dtc->name = xstrdup("DataTransfer"); env_define(g, "DataTransfer", v_obj(dtc)); }
    { const char *nctors[] = { "TrustedHTML","TrustedScript","TrustedScriptURL","TrustedTypePolicy","TrustedTypePolicyFactory","Sanitizer","PaymentRequest","PaymentResponse","PresentationRequest","RemotePlayback","ScreenDetails","Window","WorkerNavigator","WorkerLocation","WorkerGlobalScope","DedicatedWorkerGlobalScope","SharedWorkerGlobalScope","ServiceWorkerGlobalScope","Client","WindowClient","Clients","ExtendableEvent","FetchEvent","InstallEvent","ActivateEvent","NotificationEvent","PushEvent","PushSubscription","PushSubscriptionOptions","SyncEvent","PeriodicSyncEvent","BackgroundFetchEvent","BackgroundFetchManager","BackgroundFetchRegistration","MIDIAccess","MIDIPort","MIDIMessageEvent","Bluetooth","BluetoothDevice","USB","USBDevice","HID","HIDDevice","Serial","SerialPort","XRSystem","XRSession","Keyboard","KeyboardLayoutMap","VirtualKeyboard","PresentationReceiver","MediaCapabilities","Gamepad","GamepadButton","GamepadHapticActuator","AudioData","EncodedAudioChunk","ImageDecoder","VideoFrameCallback","WorkletGlobalScope","DocumentPictureInPicture","LaunchQueue","WindowControlsOverlay","ShapeDetection","AmbientLightSensor","Accelerometer","Gyroscope","Magnetometer","OrientationSensor","GravitySensor","LinearAccelerationSensor","RelativeOrientationSensor","AbsoluteOrientationSensor","DeviceMotionEvent","DeviceOrientationEvent","GamepadEvent","BluetoothDeviceEvent","BluetoothAdvertisingEvent","USBConnectionEvent","HIDConnectionEvent","SerialPortEvent","MIDIConnectionEvent","XRDeviceEvent","VideoColorSpace","XRViewport","XRRigidTransform","XRPose","XRViewerPose","XRReferenceSpace","XRFrame","XRInputSource","XRInputSourceArray","XRLayer","XRWebGLLayer","XRSessionEvent","XRReferenceSpaceEvent","XRInputSourceEvent","PerformanceObserverEntryList","PerformanceNavigation","PerformanceTiming","MemoryInfo","Report","ReportBody","DeprecationReportBody","InterventionReportBody","CrashReportBody","CSPViolationReportBody","TrustedTypes","Header","SVGGradientElement","SVGTransform","SVGPoint","SVGNumber","SVGAngle","SVGLength","SVGAnimatedString","SVGAnimatedLength","SVGAnimatedRect","SVGAnimatedTransformList","CloseWatcher","BlobEvent","FormDataEvent","SVGAnimatedNumber","SVGAnimatedBoolean","SVGAnimatedEnumeration","SVGAnimatedInteger","SVGAnimatedPreserveAspectRatio","SVGPreserveAspectRatio","SVGViewSpec","SVGZoomEvent","SVGUnitTypes","SVGAnimatedAngle","SVGAnimatedPoints","SVGElementInstance","SVGNumberList","SVGPointList","SVGLengthList","SVGTransformList","SVGStringList","Animation","CSSAnimation","CSSTransition","WebKitCSSMatrix","WebKitPoint","AudioParamMap","MediaStreamEvent","TrackEvent","DataCue","TextTrack","TextTrackCue","TextTrackList","TextTrackCueList","VTTCue","VTTRegion","TimeRanges","AudioTrack","VideoTrack","AudioTrackList","VideoTrackList","MediaSource","SourceBuffer","SourceBufferList","ManagedMediaSource","MediaKeySession","MediaKeys","MediaKeySystemAccess","MediaKeyStatusMap","MediaKeyMessageEvent","MediaEncryptedEvent","WaveShaperNode","MediaStreamAudioDestinationNode","PeriodicWave","AudioWorkletNode","AudioWorklet","CSSLayerStatementRule","CSSNestedDeclarations","CSSHue","CSSColor","CSSStringValue","CSSUnparsedValue","CSSVariableReferenceValue","HTMLOptGroupElement","HTMLLegendElement","HTMLTableRowElement","HTMLTableCellElement","HTMLTableColElement","HTMLMediaElement","HTMLFrameSetElement","HTMLObjectElement","HTMLEmbedElement","HTMLParamElement","HTMLMarqueeElement","HTMLFrameElement","HTMLFontElement","HTMLDirectoryElement" }; /*NC2*/ for (size_t ni=0; ni<sizeof(nctors)/sizeof(nctors[0]); ni++) { if (env_get(g,nctors[ni]).t != V_UNDEF) continue; Obj *nc = obj_new(OBJ_NATIVE); nc->native_id = B_CTOR_GENERIC; nc->name = xstrdup(nctors[ni]); Obj *np = obj_new(OBJ_OBJECT); obj_set(np, "constructor", v_obj(nc)); obj_set(nc, "prototype", v_obj(np)); env_define(g,nctors[ni],v_obj(nc)); } }
    {
        Obj *at = obj_new(OBJ_OBJECT);
        const char *an[] = {"load","store","add","sub","and","or","xor","exchange","compareExchange","isLockFree","wait","notify","waitAsync","pause",NULL};
        int aid[] = {B_ATOMICS_LOAD,B_ATOMICS_STORE,B_ATOMICS_ADD,B_ATOMICS_SUB,B_ATOMICS_AND,B_ATOMICS_OR,B_ATOMICS_XOR,B_ATOMICS_XCHG,B_ATOMICS_CMPXCHG,B_ATOMICS_ISLOCKFREE,B_ATOMICS_WAIT,B_ATOMICS_NOTIFY,B_ATOMICS_WAITASYNC,B_ATOMICS_PAUSE};
        for (int i = 0; an[i]; i++) def_native(at, an[i], aid[i]);
        obj_define_data(at, "Symbol.\037toStringTag", v_str("Atomics"), 0, 0, 1);
        env_define(g, "Atomics", v_obj(at));
        Obj *wa = obj_new(OBJ_OBJECT);
        {
            Obj *mpr = obj_new(OBJ_OBJECT); mpr->proto = vm->object_proto;
            Obj *mct = obj_new(OBJ_NATIVE); mct->native_id = B_WASM_MODULE_CTOR; mct->name = xstrdup("Module");
            init_builtin_ctor_meta(mct, "Module", 1);
            obj_define_data(mct, "prototype", v_obj(mpr), 0, 0, 0);
            obj_define_data(mct, "imports", make_native_value(B_WASM_MODULE_IMPORTS, "imports"), 1, 1, 1);
            obj_define_data(mct, "exports", make_native_value(B_WASM_MODULE_EXPORTS, "exports"), 1, 1, 1);
            obj_define_data(mct, "customSections", make_native_value(B_WASM_MODULE_CUSTOMSECTIONS, "customSections"), 1, 1, 1);
            obj_define_data(mpr, "constructor", v_obj(mct), 1, 0, 1);
            obj_define_data(mpr, "Symbol.\037toStringTag", v_str("WebAssembly.Module"), 0, 0, 1);
            obj_define_data(wa, "Module", v_obj(mct), 1, 0, 1);
            Obj *ipr = obj_new(OBJ_OBJECT); ipr->proto = vm->object_proto;
            Obj *ict = obj_new(OBJ_NATIVE); ict->native_id = B_WASM_INSTANCE_CTOR; ict->name = xstrdup("Instance");
            init_builtin_ctor_meta(ict, "Instance", 1);
            obj_define_data(ict, "prototype", v_obj(ipr), 0, 0, 0);
            obj_define_data(ipr, "constructor", v_obj(ict), 1, 0, 1);
            obj_define_accessor(ipr, "exports", make_native_value(B_WASM_INSTANCE_EXPORTS_GET, "get exports"), v_undef());
            obj_define_data(ipr, "Symbol.\037toStringTag", v_str("WebAssembly.Instance"), 0, 0, 1);
            obj_define_data(wa, "Instance", v_obj(ict), 1, 0, 1);
        }
        {
            Obj *mp = obj_new(OBJ_OBJECT); mp->proto = vm->object_proto;
            Obj *mc = obj_new(OBJ_NATIVE); mc->native_id = B_WASM_MEMORY; mc->name = xstrdup("Memory");
            init_builtin_ctor_meta(mc, "Memory", 1);
            obj_define_data(mc, "prototype", v_obj(mp), 0, 0, 0);
            obj_define_data(mp, "constructor", v_obj(mc), 1, 0, 1);
            obj_define_data(mp, "grow", make_native_value(B_WASM_MEM_GROW, "grow"), 1, 1, 1);
            obj_define_data(mp, "toFixedLengthBuffer", make_native_value(B_WASM_MEM_TOFIXED, "toFixedLengthBuffer"), 1, 1, 1);
            obj_define_data(mp, "toResizableBuffer", make_native_value(B_WASM_MEM_TORESIZABLE, "toResizableBuffer"), 1, 1, 1);
            obj_define_accessor(mp, "buffer", make_native_value(B_WASM_MEM_BUFFER_GET, "get buffer"), v_undef());
            obj_define_data(mp, "Symbol.\037toStringTag", v_str("WebAssembly.Memory"), 0, 0, 1);
            obj_define_data(wa, "Memory", v_obj(mc), 1, 0, 1);
            Obj *tp = obj_new(OBJ_OBJECT); tp->proto = vm->object_proto;
            Obj *tc = obj_new(OBJ_NATIVE); tc->native_id = B_WASM_TABLE; tc->name = xstrdup("Table");
            init_builtin_ctor_meta(tc, "Table", 1);
            obj_define_data(tc, "prototype", v_obj(tp), 0, 0, 0);
            obj_define_data(tp, "constructor", v_obj(tc), 1, 0, 1);
            obj_define_accessor(tp, "length", make_native_value(B_WASM_TABLE_LENGTH_GET, "get length"), v_undef());
            obj_define_data(tp, "grow", make_native_value(B_WASM_TABLE_GROW, "grow"), 1, 1, 1);
            obj_define_data(tp, "set", make_native_value(B_WASM_TABLE_SET, "set"), 1, 1, 1);
            obj_define_data(tp, "get", make_native_value(B_WASM_TABLE_GET, "get"), 1, 1, 1);
            obj_define_data(tp, "Symbol.\037toStringTag", v_str("WebAssembly.Table"), 0, 0, 1);
            obj_define_data(wa, "Table", v_obj(tc), 1, 0, 1);
            Obj *gp = obj_new(OBJ_OBJECT); gp->proto = vm->object_proto;
            Obj *gc = obj_new(OBJ_NATIVE); gc->native_id = B_WASM_GLOBAL; gc->name = xstrdup("Global");
            init_builtin_ctor_meta(gc, "Global", 1);
            obj_define_data(gc, "prototype", v_obj(gp), 0, 0, 0);
            obj_define_data(gp, "constructor", v_obj(gc), 1, 0, 1);
            obj_define_data(gp, "valueOf", make_native_value(B_WASM_GLOBAL_VALUEOF, "valueOf"), 1, 1, 1);
            obj_define_accessor(gp, "value", make_native_value(B_WASM_GLOBAL_VALUE_GET, "get value"), make_native_value(B_WASM_GLOBAL_VALUE_SET, "set value"));
            obj_define_data(gp, "Symbol.\037toStringTag", v_str("WebAssembly.Global"), 0, 0, 1);
            obj_define_data(wa, "Global", v_obj(gc), 1, 0, 1);
        }
        {
            const char *wen[] = {"CompileError","LinkError","RuntimeError"};
            int weid[] = {B_WASM_COMPILEERROR, B_WASM_LINKERROR, B_WASM_RUNTIMEERROR};
            for (int i = 0; i < 3; i++) {
                Obj *wp = obj_new(OBJ_OBJECT); wp->proto = err_proto;
                Obj *wc = obj_new(OBJ_NATIVE); wc->native_id = weid[i]; wc->name = xstrdup(wen[i]); wc->proto = err_ctor;
                init_builtin_ctor_meta(wc, wen[i], 1);
                init_error_ctor_link(vm, wc, wp, -1);
                obj_define_data(wp, "constructor", v_obj(wc), 1, 0, 1);
                init_error_proto_meta(wp, wen[i]);
                obj_define_data(wa, wen[i], v_obj(wc), 1, 0, 1);
            }
            Obj *tag_proto = obj_new(OBJ_OBJECT); tag_proto->proto = vm->object_proto;
            Obj *tag_ctor = obj_new(OBJ_NATIVE); tag_ctor->native_id = B_WASM_TAG; tag_ctor->name = xstrdup("Tag");
            init_builtin_ctor_meta(tag_ctor, "Tag", 1);
            obj_define_data(tag_ctor, "prototype", v_obj(tag_proto), 0, 0, 0);
            obj_define_data(tag_proto, "constructor", v_obj(tag_ctor), 1, 0, 1);
            obj_define_data(tag_proto, "Symbol.\037toStringTag", v_str("WebAssembly.Tag"), 0, 0, 1);
            obj_define_data(wa, "Tag", v_obj(tag_ctor), 1, 0, 1);
            Obj *jstag = obj_new(OBJ_OBJECT); jstag->proto = tag_proto; jstag->is_wasm_tag = 1; jstag->is_wasm_jstag = 1;
            obj_define_data(wa, "JSTag", v_obj(jstag), 0, 0, 1);
            Obj *ex_proto = obj_new(OBJ_OBJECT); ex_proto->proto = vm->object_proto;
            Obj *ex_ctor = obj_new(OBJ_NATIVE); ex_ctor->native_id = B_WASM_EXCEPTION; ex_ctor->name = xstrdup("Exception");
            init_builtin_ctor_meta(ex_ctor, "Exception", 1);
            obj_define_data(ex_ctor, "prototype", v_obj(ex_proto), 0, 0, 0);
            obj_define_data(ex_proto, "constructor", v_obj(ex_ctor), 1, 0, 1);
            obj_define_data(ex_proto, "getArg", make_native_value(B_WASM_GETARG, "getArg"), 1, 1, 1);
            obj_define_data(ex_proto, "is", make_native_value(B_WASM_IS, "is"), 1, 1, 1);
            obj_define_data(ex_proto, "Symbol.\037toStringTag", v_str("WebAssembly.Exception"), 0, 0, 1);
            obj_define_data(wa, "Exception", v_obj(ex_ctor), 1, 0, 1);
        }
        def_native(wa, "validate", B_OBS_OP);
        def_native(wa, "compile", B_OBS_OP);
        def_native(wa, "instantiate", B_OBS_OP);
        def_native(wa, "compileStreaming", B_OBS_OP);
        def_native(wa, "instantiateStreaming", B_OBS_OP);
        obj_define_data(wa, "validate", make_native_value(B_WASM_VALIDATE, "validate"), 1, 1, 1);
        obj_define_data(wa, "compile", make_native_value(B_WASM_COMPILE, "compile"), 1, 1, 1);
        obj_define_data(wa, "instantiate", make_native_value(B_WASM_INSTANTIATE, "instantiate"), 1, 1, 1);
        obj_define_data(wa, "compileStreaming", make_native_value(B_OBS_OP, "compileStreaming"), 1, 1, 1);
        obj_define_data(wa, "instantiateStreaming", make_native_value(B_OBS_OP, "instantiateStreaming"), 1, 1, 1);
        obj_define_data(wa, "Symbol.\037toStringTag", v_str("WebAssembly"), 0, 0, 1);
        env_define(g, "WebAssembly", v_obj(wa));
    }
    /* Window inherits EventTarget.prototype via the Window prototype placed above. */
    {
        Value sc = env_get(g, "screen"); if (sc.t == V_OBJ) env_define(g, "Screen", sc);
        Value hi = env_get(g, "history"); if (hi.t == V_OBJ) env_define(g, "History", hi);
        Value lo = env_get(g, "location"); if (lo.t == V_OBJ) env_define(g, "Location", lo);
        Value na = env_get(g, "navigator"); if (na.t == V_OBJ) env_define(g, "Navigator", na);
        {
            const char *colls[3] = { "NodeList", "HTMLCollection", "NamedNodeMap" };
            for (int ci = 0; ci < 3; ci++) {
                Obj *cc = obj_new(OBJ_NATIVE); cc->native_id = B_CTOR_GENERIC; cc->name = xstrdup(colls[ci]);
                Obj *cp = obj_new(OBJ_OBJECT); cp->proto = vm->object_proto;
                obj_set(cc, "prototype", v_obj(cp));
                obj_set(cp, "constructor", v_obj(cc));
                obj_set(cp, "Symbol.\037toStringTag", v_str(colls[ci]));
                def_native(cp, "item", B_COLL_ITEM);
                if (ci > 0) def_native(cp, "namedItem", B_COLL_NAMED);
                vm->coll_protos[ci + 1] = cp;
                env_define(g, colls[ci], v_obj(cc));
            }
        }
        Obj *dic = obj_new(OBJ_OBJECT); def_native(dic, "createDocument", B_DOMPARSER); def_native(dic, "createHTMLDocument", B_DOMPARSER); env_define(g, "DOMImplementation", v_obj(dic));
        Obj *opt = obj_new(OBJ_NATIVE); opt->native_id = B_OPTION_CTOR; opt->name = xstrdup("Option"); env_define(g, "Option", v_obj(opt));
        Obj *xs = obj_new(OBJ_NATIVE); xs->native_id = B_XMLSER_CTOR; xs->name = xstrdup("XMLSerializer"); env_define(g, "XMLSerializer", v_obj(xs));
        const char *ifaces[] = { "VisualViewport", "CookieStore", "Scheduler" };
        for (size_t ii = 0; ii < sizeof(ifaces)/sizeof(ifaces[0]); ii++) { Obj *ic = obj_new(OBJ_NATIVE); ic->native_id = B_CTOR_GENERIC; ic->name = xstrdup(ifaces[ii]); env_define(g, ifaces[ii], v_obj(ic)); }
        env_define(g, "NodeIterator", env_get(g, "NodeFilter"));
        if (global_obj) { obj_set(global_obj, "length", v_num(0)); obj_set(global_obj, "closed", v_bool(0)); obj_set(global_obj, "self", v_obj(global_obj)); obj_set(global_obj, "parent", v_obj(global_obj)); obj_set(global_obj, "top", v_obj(global_obj)); obj_set(global_obj, "frames", v_obj(global_obj)); { Value raf = env_get(g, "requestAnimationFrame"); if (raf.t != V_UNDEF) { obj_set(global_obj, "webkitRequestAnimationFrame", raf); env_define(g, "webkitRequestAnimationFrame", raf); obj_set(global_obj, "mozRequestAnimationFrame", raf); } Value u = env_get(g, "URL"); if (u.t != V_UNDEF) { obj_set(global_obj, "webkitURL", u); } } }
    }
    obj_set(global_obj, "window", v_obj(global_obj)); obj_set(global_obj, "frameElement", v_null());
    env_define(g, "window", v_obj(global_obj));
    def_global_native(g, "addEventListener", B_ET_ADD); def_global_native(g, "removeEventListener", B_ET_REMOVE); def_global_native(g, "dispatchEvent", B_ET_DISPATCH);
    def_global_native(g, "captureEvents", B_WIN_NOOP); def_global_native(g, "releaseEvents", B_WIN_NOOP); def_global_native(g, "webkitRequestFileSystem", B_FS_PICK);
    def_global_native(g, "postMessage", B_WIN_NOOP); def_global_native(g, "close", B_WIN_NOOP); def_global_native(g, "focus", B_WIN_NOOP); def_global_native(g, "blur", B_WIN_NOOP); def_global_native(g, "open", B_WIN_NOOP);
    def_global_native(g, "scrollTo", B_WIN_SCROLL); def_global_native(g, "scrollBy", B_WIN_SCROLLBY); def_global_native(g, "scroll", B_WIN_SCROLL); def_global_native(g, "moveTo", B_WIN_NOOP); def_global_native(g, "moveBy", B_WIN_NOOP); def_global_native(g, "resizeTo", B_WIN_NOOP); def_global_native(g, "resizeBy", B_WIN_NOOP);
    def_global_native(g, "alert", B_WIN_ALERT); def_global_native(g, "confirm", B_WIN_NOOP); def_global_native(g, "prompt", B_WIN_NOOP);
    def_global_native(g, "requestIdleCallback", B_WIN_REQIDLE); def_global_native(g, "cancelIdleCallback", B_CLEARTIMEOUT);
    def_global_native(g, "createImageBitmap", B_WIN_IMGBITMAP);
    def_global_native(g, "__hvmlRender", B_HVML_RENDER);
    def_global_native(g, "setImmediate", B_WIN_SETIMMEDIATE); def_global_native(g, "clearImmediate", B_CLEARTIMEOUT);
    env_define(g, "self", v_obj(global_obj));
    env_define(g, "top", v_obj(global_obj));
    env_define(g, "parent", v_obj(global_obj));
    env_define(g, "frames", v_obj(global_obj));

    Obj *promise_ctor = obj_new(OBJ_NATIVE); promise_ctor->native_id = B_PROMISE; promise_ctor->name = xstrdup("Promise");
    def_native(promise_ctor, "resolve", B_PROMISE_RESOLVE);
    def_native(promise_ctor, "reject", B_PROMISE_REJECT);
    def_native(promise_ctor, "all", B_PROMISE_ALL);
    def_native(promise_ctor, "race", B_PROMISE_RACE);
    def_native(promise_ctor, "allSettled", B_PROMISE_ALLSETTLED);
    def_native(promise_ctor, "any", B_PROMISE_ANY);
    def_native(promise_ctor, "withResolvers", B_PROMISE_WITH_RESOLVERS);
    def_native(promise_ctor, "try", B_PROMISE_TRY);
    obj_set(promise_ctor, "prototype", v_obj(vm->promise_proto));
    obj_define_accessor(promise_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(promise_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    obj_set(vm->promise_proto, "constructor", v_obj(promise_ctor));
    { Prop *cp = obj_find_prop(vm->promise_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
    env_define(g, "Promise", v_obj(promise_ctor));

    Obj *date_ctor = obj_new(OBJ_NATIVE); date_ctor->native_id = B_DATE; date_ctor->name = xstrdup("Date");
    def_native(date_ctor, "now", B_DATE_NOW);
    def_native(date_ctor, "parse", B_DATE_PARSE);
    def_native(date_ctor, "UTC", B_DATE_UTC);
    obj_set(date_ctor, "prototype", v_obj(vm->date_proto));
    env_define(g, "Date", v_obj(date_ctor));

    Obj *re_ctor = obj_new(OBJ_NATIVE); re_ctor->native_id = B_REGEXP; re_ctor->name = xstrdup("RegExp");
    vm->regexp_ctor = re_ctor;
    obj_set(re_ctor, "prototype", v_obj(vm->regexp_proto));
    def_native(re_ctor, "escape", B_REGEXP_ESCAPE);
    { Value escv = obj_get(re_ctor, "escape"); if (escv.t == V_OBJ && escv.u.o) escv.u.o->not_ctor = 1; }
    obj_define_accessor(re_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *rp = obj_find_prop(re_ctor, "Symbol.\037species"); if (rp) { rp->enumerable = 0; rp->configurable = 1; } }
    {
        const char *legacy[] = {"input","$_","lastMatch","$&","lastParen","$+","leftContext","$`","rightContext","$'","$1","$2","$3","$4","$5","$6","$7","$8","$9",NULL};
        for (int li = 0; legacy[li]; li++) {
            char gnm[40], snm[40];
            snprintf(gnm, sizeof(gnm), "get %s", legacy[li]);
            snprintf(snm, sizeof(snm), "set %s", legacy[li]);
            obj_define_accessor(re_ctor, legacy[li], make_native_value(B_RE_STATIC_GET, gnm), make_native_value(B_RE_STATIC_SET, snm));
            Prop *lp = obj_find_prop(re_ctor, legacy[li]);
            if (lp) { lp->enumerable = 0; lp->configurable = 1; }
        }
    }
    env_define(g, "RegExp", v_obj(re_ctor));
    Obj *map_ctor = obj_new(OBJ_NATIVE); map_ctor->native_id = B_MAP; map_ctor->name = xstrdup("Map");
    def_native(map_ctor, "groupBy", B_MAP_GROUPBY);
    obj_set(map_ctor, "prototype", v_obj(vm->map_proto));
    obj_define_accessor(map_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *mp = obj_find_prop(map_ctor, "Symbol.\037species"); if (mp) { mp->enumerable = 0; mp->configurable = 1; } }
    env_define(g, "Map", v_obj(map_ctor));
    Obj *set_ctor = obj_new(OBJ_NATIVE); set_ctor->native_id = B_SET; set_ctor->name = xstrdup("Set");
    obj_set(set_ctor, "prototype", v_obj(vm->set_proto));
    obj_define_accessor(set_ctor, "Symbol.\037species", make_native_value(B_ITER_SELF, "get [Symbol.species]"), v_undef());
    { Prop *sp = obj_find_prop(set_ctor, "Symbol.\037species"); if (sp) { sp->enumerable = 0; sp->configurable = 1; } }
    env_define(g, "Set", v_obj(set_ctor));
    Obj *weakmap_ctor = obj_new(OBJ_NATIVE); weakmap_ctor->native_id = B_WEAKMAP; weakmap_ctor->name = xstrdup("WeakMap");
    obj_set(weakmap_ctor, "prototype", v_obj(vm->weakmap_proto));
    env_define(g, "WeakMap", v_obj(weakmap_ctor));
    Obj *weakset_ctor = obj_new(OBJ_NATIVE); weakset_ctor->native_id = B_WEAKSET; weakset_ctor->name = xstrdup("WeakSet");
    obj_set(weakset_ctor, "prototype", v_obj(vm->weakset_proto));
    env_define(g, "WeakSet", v_obj(weakset_ctor));
    Obj *sym_ctor = obj_new(OBJ_NATIVE); sym_ctor->native_id = B_SYMBOL; sym_ctor->name = xstrdup("Symbol"); sym_ctor->not_ctor = 1;
    Obj *sym_proto = obj_new(OBJ_OBJECT);
    sym_proto->proto = vm->object_proto;
    vm->symbol_proto = sym_proto;
    Obj *sym_iter = obj_new(OBJ_SYMBOL); sym_iter->name = xstrdup("Symbol.iterator"); sym_iter->proto = sym_proto; sym_iter->symbol_has_desc = 1; symbol_assign_key(vm, sym_iter);
    obj_set(sym_ctor, "iterator", v_obj(sym_iter));
    const char *wellknown[] = { "hasInstance", "isConcatSpreadable", "species", "toPrimitive", "unscopables", "match", "replace", "search", "split", "matchAll", "dispose", "asyncDispose" };
    for (int wi = 0; wi < 12; wi++) {
        Obj *ws = obj_new(OBJ_SYMBOL);
        char wb[64]; snprintf(wb, sizeof(wb), "Symbol.%s", wellknown[wi]);
        ws->name = xstrdup(wb); ws->proto = sym_proto; ws->symbol_has_desc = 1; symbol_assign_key(vm, ws);
        obj_set(sym_ctor, wellknown[wi], v_obj(ws));
    }
    Obj *sym_tag = obj_new(OBJ_SYMBOL); sym_tag->name = xstrdup("Symbol.toStringTag"); sym_tag->proto = sym_proto; sym_tag->symbol_has_desc = 1; symbol_assign_key(vm, sym_tag);
    obj_set(sym_ctor, "toStringTag", v_obj(sym_tag));
    Obj *sym_async = obj_new(OBJ_SYMBOL); sym_async->name = xstrdup("Symbol.asyncIterator"); sym_async->proto = sym_proto; sym_async->symbol_has_desc = 1; symbol_assign_key(vm, sym_async);
    obj_set(sym_ctor, "asyncIterator", v_obj(sym_async));
    { Obj *sym_meta = obj_new(OBJ_SYMBOL); sym_meta->name = xstrdup("Symbol.metadata"); sym_meta->proto = sym_proto; sym_meta->symbol_has_desc = 1; symbol_assign_key(vm, sym_meta); obj_set(sym_ctor, "metadata", v_obj(sym_meta)); }
    def_native(sym_ctor, "for", B_SYMBOL_FOR);
    def_native(sym_ctor, "keyFor", B_SYMBOL_KEYFOR);
    def_native(sym_proto, "toString", B_SYMBOL_TOSTRING);
    def_native(sym_proto, "valueOf", B_SYMBOL_VALUEOF);
    def_native(sym_proto, "Symbol.\037toPrimitive", B_SYMBOL_TOPRIMITIVE);
    obj_define_accessor(sym_proto, "description", make_native_value(B_SYMBOL_DESC, "get description"), v_undef());
    obj_set(sym_proto, "Symbol.\037toStringTag", v_str("Symbol"));
    { Prop *stp = obj_find_prop(sym_proto, "Symbol.\037toStringTag"); if (stp) { stp->writable = 0; stp->enumerable = 0; stp->configurable = 1; } }
    obj_set(sym_ctor, "prototype", v_obj(sym_proto));
    env_define(g, "Symbol", v_obj(sym_ctor));
    Obj *proxy_ctor = obj_new(OBJ_NATIVE); proxy_ctor->native_id = B_PROXY; proxy_ctor->name = xstrdup("Proxy");
    def_native(proxy_ctor, "revocable", B_PROXY_REVOCABLE);
    { Value rv = obj_get(proxy_ctor, "revocable"); if (rv.t == V_OBJ && rv.u.o) rv.u.o->not_ctor = 1; }
    env_define(g, "Proxy", v_obj(proxy_ctor));

    Obj *json = obj_new(OBJ_OBJECT);
    def_native(json, "stringify", B_JSON_STRINGIFY);
    def_native(json, "parse", B_JSON_PARSE);
    def_native(json, "rawJSON", B_JSON_RAWJSON);
    def_native(json, "isRawJSON", B_JSON_ISRAWJSON);
    obj_define_data(json, "Symbol.\037toStringTag", v_str("JSON"), 0, 0, 1);
    env_define(g, "JSON", v_obj(json));

    {
        Obj *crp = obj_new(OBJ_OBJECT); crp->proto = vm->object_proto; obj_set(crp, "Symbol.\037toStringTag", v_str("CSSRule"));
        obj_set(crp, "STYLE_RULE", v_num(1)); obj_set(crp, "CHARSET_RULE", v_num(2)); obj_set(crp, "IMPORT_RULE", v_num(3)); obj_set(crp, "MEDIA_RULE", v_num(4)); obj_set(crp, "FONT_FACE_RULE", v_num(5)); obj_set(crp, "PAGE_RULE", v_num(6)); obj_set(crp, "KEYFRAMES_RULE", v_num(7)); obj_set(crp, "KEYFRAME_RULE", v_num(8)); obj_set(crp, "NAMESPACE_RULE", v_num(10)); obj_set(crp, "SUPPORTS_RULE", v_num(12));
        obj_define_accessor(crp, "cssText", make_native_value(B_CSSRULE_CSSTEXT_GET, "get cssText"), make_native_value(B_CSSRULE_CSSTEXT_SET, "set cssText"));
        Obj *csrp = obj_new(OBJ_OBJECT); csrp->proto = crp; obj_set(csrp, "Symbol.\037toStringTag", v_str("CSSStyleRule"));
        obj_define_accessor(csrp, "selectorText", make_native_value(B_CSR_SELECTOR_GET, "get selectorText"), make_native_value(B_CSR_SELECTOR_SET, "set selectorText"));
        obj_set(csrp, "selectorText", v_undef());
        obj_define_accessor(csrp, "style", make_native_value(B_CSR_STYLE_GET, "get style"), v_undef());
        def_native(csrp, "insertRule", B_CSS_INSERT); def_native(csrp, "deleteRule", B_CSS_DELETE);
        Obj *crl = obj_new(OBJ_OBJECT); crl->proto = vm->object_proto; obj_set(crl, "Symbol.\037toStringTag", v_str("CSSRuleList"));
        def_native(crl, "item", B_CRL_ITEM);
        obj_define_accessor(crl, "length", make_native_value(B_CRL_LENGTH_GET, "get length"), v_undef());
        Obj *ssp = obj_new(OBJ_OBJECT); ssp->proto = vm->object_proto; obj_set(ssp, "Symbol.\037toStringTag", v_str("CSSStyleSheet"));
        def_native(ssp, "insertRule", B_CSS_INSERT); def_native(ssp, "deleteRule", B_CSS_DELETE); def_native(ssp, "replaceSync", B_CSS_REPLACE); def_native(ssp, "replace", B_CSS_REPLACE_ASYNC);
        def_native(ssp, "addRule", B_CSS_INSERT); def_native(ssp, "removeRule", B_CSS_DELETE);
        Obj *sdp = obj_new(OBJ_OBJECT); sdp->proto = vm->object_proto; obj_set(sdp, "Symbol.\037toStringTag", v_str("CSSStyleDeclaration"));
        def_native(sdp, "setProperty", B_CSSTYLE); def_native(sdp, "getPropertyValue", B_STYLE_GETPROP);
        def_native(sdp, "removeProperty", B_STYLE_REMOVE); def_native(sdp, "getPropertyPriority", B_STYLE_PRIORITY); def_native(sdp, "item", B_STYLE_ITEM);
        obj_define_accessor(sdp, "cssText", make_native_value(B_STYLE_CSS_GET, "get cssText"), make_native_value(B_STYLE_CSS_SET, "set cssText"));
        obj_define_accessor(sdp, "length", make_native_value(B_STYLE_LEN_GET, "get length"), v_undef());
        vm->css_rule_proto = crp; vm->css_style_rule_proto = csrp; vm->css_rule_list_proto = crl; vm->css_style_sheet_proto = ssp; vm->css_style_decl_proto = sdp;
        const char *cn[] = {"CSSRule", "CSSStyleRule", "CSSRuleList", "CSSStyleSheet", "CSSStyleDeclaration"};
        Obj *cp[] = {crp, csrp, crl, ssp, sdp};
        for (int ci = 0; ci < 5; ci++) {
            Value cv = env_get(g, cn[ci]);
            if (cv.t == V_OBJ) { obj_set(cv.u.o, "prototype", v_obj(cp[ci])); obj_set(cp[ci], "constructor", cv); }
        }
    }
    /* Keep the standard constructor<->prototype invariant for built-in
       constructors.  Several early prototypes were assembled before their
       constructor binding existed; own constructor is only filled when the
       prototype implementation did not already install one. */
    {
        const char *preferred_ctors[] = {
            "Object", "Function", "Array", "String", "Number", "Boolean", "BigInt",
            "Symbol", "Error", "TypeError", "RangeError", "SyntaxError", "ReferenceError",
            "EvalError", "URIError", "AggregateError", "Date", "RegExp", "Map", "Set",
            "WeakMap", "WeakSet", "Promise", "ArrayBuffer", "SharedArrayBuffer",
            "DataView", "Int8Array", "Uint8Array", "Uint8ClampedArray", "Int16Array",
            "Uint16Array", "Int32Array", "Uint32Array", "Float32Array", "Float64Array"
        };
        for (size_t pi = 0; pi < sizeof(preferred_ctors)/sizeof(preferred_ctors[0]); pi++) {
            Value cv = env_get(g, preferred_ctors[pi]);
            if (cv.t != V_OBJ || (cv.u.o->type != OBJ_NATIVE && cv.u.o->type != OBJ_FUNC)) continue;
            Prop *pp = obj_find_prop(cv.u.o, "prototype");
            if (!pp || pp->accessor || pp->val.t != V_OBJ) continue;
            Obj *po = pp->val.u.o;
            if (!po->frozen && !obj_find_prop(po, "constructor")) { obj_set(po, "constructor", cv); Prop *cp = obj_find_prop(po, "constructor"); if (cp) cp->enumerable = 0; }
        }
        for (Binding *cb = g->vars; cb; cb = cb->next) {
            if (!cb->name || cb->val.t != V_OBJ) continue;
            Obj *co = cb->val.u.o;
            if (co->type != OBJ_NATIVE && co->type != OBJ_FUNC) continue;
            Prop *pp = obj_find_prop(co, "prototype");
            if (!pp || pp->accessor || pp->val.t != V_OBJ) continue;
            Obj *po = pp->val.u.o;
            if (!po->frozen && !obj_find_prop(po, "constructor")) { obj_set(po, "constructor", cb->val); Prop *cp = obj_find_prop(po, "constructor"); if (cp) cp->enumerable = 0; }
        }
    }

    /* The global object is also exposed as window.  Most browser APIs were
       installed as global bindings before global_obj existed; mirror only
       missing names so explicit window aliases/overrides stay authoritative. */
    for (Binding *gb = g->vars; gb; gb = gb->next) {
        if (!gb->name || !*gb->name) continue;
        if (!strcmp(gb->name, "addEventListener") || !strcmp(gb->name, "removeEventListener") || !strcmp(gb->name, "dispatchEvent")) continue;
        if (obj_find_prop(global_obj, gb->name)) continue;
        obj_set(global_obj, gb->name, gb->val);
    }
    /* Standard restricted global value properties are non-writable,
       non-enumerable and non-configurable. */
    {
        const char *restricted[] = { "undefined", "NaN", "Infinity" };
        for (size_t ri = 0; ri < sizeof(restricted)/sizeof(restricted[0]); ri++) {
            Prop *rp = obj_find_prop(global_obj, restricted[ri]);
            if (rp) { rp->accessor = 0; rp->writable = 0; rp->enumerable = 0; rp->configurable = 0; }
        }
    }
    /* ECMAScript global object properties are writable and configurable but
       non-enumerable (Web API globals installed as window props retain their
       own descriptor).  Normalize the standard builtins exposed on globalThis. */
    {
        static const char *ecma_globals[] = {
            "globalThis", "eval", "isFinite", "isNaN", "parseFloat", "parseInt",
            "decodeURI", "decodeURIComponent", "encodeURI", "encodeURIComponent",
            "escape", "unescape", "Object", "Function", "Array", "String", "Number",
            "Boolean", "BigInt", "Symbol", "Error", "EvalError", "RangeError",
            "ReferenceError", "SyntaxError", "TypeError", "URIError", "AggregateError",
            "Date", "RegExp", "Map", "Set", "WeakMap", "WeakSet", "WeakRef",
            "FinalizationRegistry", "Promise", "Proxy", "Reflect", "JSON", "Math", "Intl",
            "ArrayBuffer", "SharedArrayBuffer", "DataView", "Int8Array", "Uint8Array",
            "Uint8ClampedArray", "Int16Array", "Uint16Array", "Int32Array", "Uint32Array",
            "Float16Array", "Float32Array", "Float64Array", "BigInt64Array",
            "BigUint64Array", "Atomics", "Iterator", "DisposableStack", "AsyncDisposableStack"
        };
        for (size_t gi = 0; gi < sizeof(ecma_globals)/sizeof(ecma_globals[0]); gi++) {
            Prop *gp = obj_find_prop(global_obj, ecma_globals[gi]);
            if (gp && !gp->accessor) { gp->writable = 1; gp->enumerable = 0; gp->configurable = 1; }
        }
        static const char *builtin_ctors[] = {
            "Object", "Function", "Array", "String", "Number", "Boolean", "BigInt", "Symbol",
            "Error", "EvalError", "RangeError", "ReferenceError", "SyntaxError", "TypeError",
            "URIError", "AggregateError", "Date", "RegExp", "Map", "Set", "WeakMap", "WeakSet",
            "WeakRef", "FinalizationRegistry", "Promise", "ArrayBuffer", "SharedArrayBuffer",
            "DataView", "Int8Array", "Uint8Array", "Uint8ClampedArray", "Int16Array",
            "Uint16Array", "Int32Array", "Uint32Array", "Float16Array", "Float32Array",
            "Float64Array", "BigInt64Array", "BigUint64Array", "Iterator",
            "DisposableStack", "AsyncDisposableStack"
        };
        for (size_t ci = 0; ci < sizeof(builtin_ctors)/sizeof(builtin_ctors[0]); ci++) {
            Value cv = env_get(g, builtin_ctors[ci]);
            if (cv.t != V_OBJ) continue;
            Prop *pp = obj_find_prop(cv.u.o, "prototype");
            if (pp && !pp->accessor) { pp->writable = 0; pp->enumerable = 0; pp->configurable = 0; }
        }
    }
    /* Script top-level this is the global object, but "this" is not an own
       property of the global object exposed through globalThis. */
    env_define(g, "this", v_obj(global_obj));
    { Binding *tb = env_find_local(g, "this"); if (tb) tb->is_lexical = 1; }
    {
        Value rv = env_get(g, "FileReader");
        if (rv.t == V_OBJ) {
            Obj *reader_proto = obj_new(OBJ_OBJECT); reader_proto->proto = vm->event_target_proto ? vm->event_target_proto : vm->object_proto; vm->filereader_proto = reader_proto;
            obj_set(rv.u.o, "prototype", v_obj(reader_proto));
            obj_set(reader_proto, "constructor", rv);
            { Prop *cp = obj_find_prop(reader_proto, "constructor"); if (cp) { cp->writable = 1; cp->enumerable = 0; cp->configurable = 1; } }
            obj_set(reader_proto, "Symbol.\037toStringTag", v_str("FileReader"));
            { Prop *tp = obj_find_prop(reader_proto, "Symbol.\037toStringTag"); if (tp) { tp->writable = 0; tp->enumerable = 0; tp->configurable = 1; } }
            obj_define_accessor(reader_proto, "result", make_native_value(B_FR_RESULT_GET, "get result"), v_undef());
            obj_define_accessor(reader_proto, "readyState", make_native_value(B_FR_READYSTATE_GET, "get readyState"), v_undef());
            obj_define_accessor(reader_proto, "error", make_native_value(B_FR_ERROR_GET, "get error"), v_undef());
            { const char *faks[] = {"result","readyState","error",NULL}; for (int fi = 0; faks[fi]; fi++) { Prop *ap = obj_find_prop(reader_proto, faks[fi]); if (ap) { ap->enumerable = 0; ap->configurable = 1; } } }
            def_native(reader_proto, "readAsText", B_FR_READTEXT);
            def_native(reader_proto, "readAsArrayBuffer", B_FR_READAB);
            def_native(reader_proto, "readAsDataURL", B_FR_READURL);
            def_native(reader_proto, "readAsBinaryString", B_FR_READBINARY);
            def_native(reader_proto, "abort", B_FR_ABORT);
            obj_set(rv.u.o, "EMPTY", v_num(0)); obj_set(rv.u.o, "LOADING", v_num(1)); obj_set(rv.u.o, "DONE", v_num(2));
        }
    }
    {
        const char *const op_order[] = {
            "constructor", "__defineGetter__", "__defineSetter__", "hasOwnProperty",
            "__lookupGetter__", "__lookupSetter__", "isPrototypeOf", "propertyIsEnumerable",
            "toString", "valueOf", "__proto__", "toLocaleString"
        };
        builtins_reorder_own(vm->object_proto, op_order, (int)(sizeof(op_order)/sizeof(op_order[0])));
        const char *const fp_order[] = {
            "length", "name", "arguments", "caller", "constructor",
            "apply", "bind", "call", "toString"
        };
        builtins_reorder_own(vm->function_proto, fp_order, (int)(sizeof(fp_order)/sizeof(fp_order[0])));
    }
    for (Obj *o = gc_objects; o; o = o->gc_next) {
        if (o->type != OBJ_NATIVE || !o->name || o->native_id == B_BOUND) continue;
        if (!obj_find_prop(o, "length"))
            obj_define_data(o, "length", v_num((double)native_name_arity(o->name, o->native_id)), 0, 0, 1);
        if (!obj_find_prop(o, "name"))
            obj_define_data(o, "name", v_str(o->name), 0, 0, 1);
        function_reorder_meta(o);
    }

}

static VM *vm_new(void) {
    VM *vm = xmalloc(sizeof(VM));
    memset(vm, 0, sizeof(*vm));
    g_vm = vm;
    vm->global = env_new(NULL);
    vm->global->is_function = 1;
    vm->gc_threshold_growth = 8192;
    vm->gc_threshold = 20000;
    { const char *gt = getenv("XCJS_GC_THRESHOLD"); if (gt && atoi(gt) > 0) { vm->gc_threshold_growth = (size_t)atoi(gt); vm->gc_threshold = (size_t)atoi(gt); } }
    init_builtins(vm);
    mod_node_init_process(vm);
    /* Node global environment: make global perf_hooks Performance and
       worker_threads MessagePort/MessageChannel/BroadcastChannel real from
       startup (same objects as require('perf_hooks'/'worker_threads')), and
       cache those modules so later require() reuses them. Done after all
       builtins/process state exists so GC can safely trigger during setup. */
    mod_node_builtin_exports(vm, "perf_hooks");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    mod_node_builtin_exports(vm, "worker_threads");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    gc_collect(vm);
    return vm;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = 0;
    fclose(f);
    return buf;
}
