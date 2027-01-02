static int css_named_supported(const char *key) {
    static const char *names[] = {
        "color", "background", "backgroundColor", "backgroundImage",
        "backgroundRepeat", "backgroundPosition", "backgroundSize",
        "backgroundAttachment", "backgroundClip", "backgroundOrigin",
        "border", "borderWidth", "borderStyle", "borderColor", "borderRadius",
        "borderTop", "borderRight", "borderBottom", "borderLeft",
        "borderTopWidth", "borderRightWidth", "borderBottomWidth", "borderLeftWidth",
        "borderTopStyle", "borderRightStyle", "borderBottomStyle", "borderLeftStyle",
        "borderTopColor", "borderRightColor", "borderBottomColor", "borderLeftColor",
        "borderTopLeftRadius", "borderTopRightRadius",
        "borderBottomLeftRadius", "borderBottomRightRadius",
        "outline", "outlineWidth", "outlineStyle", "outlineColor",
        "margin", "marginTop", "marginRight", "marginBottom", "marginLeft",
        "padding", "paddingTop", "paddingRight", "paddingBottom", "paddingLeft",
        "width", "height", "minWidth", "minHeight", "maxWidth", "maxHeight",
        "top", "right", "bottom", "left", "display", "position",
        "flex", "flexDirection", "flexWrap", "flexFlow", "justifyContent",
        "alignItems", "alignContent", "alignSelf", "flexGrow", "flexShrink",
        "flexBasis", "gap", "rowGap", "columnGap",
        "gridTemplateColumns", "gridTemplateRows", "gridColumn", "gridRow",
        "gridArea", "font", "fontFamily", "fontSize", "fontWeight", "fontStyle",
        "fontVariant", "lineHeight", "letterSpacing", "wordSpacing", "textAlign",
        "textDecoration", "textIndent", "textTransform", "whiteSpace",
        "verticalAlign", "overflow", "overflowX", "overflowY", "cursor",
        "opacity", "visibility", "zIndex", "transform", "transformOrigin",
        "transition", "animation", "boxShadow", "textShadow", "objectFit",
        "pointerEvents", "userSelect", "listStyle", "listStyleType",
        "tableLayout", "borderCollapse", "boxSizing", "clear", "float"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!strcmp(key, names[i])) return 1;
    return 0;
}

static int css_named_empty_value(Obj *o, const char *key) {
    Prop *pr;
    if (!o || o->type != OBJ_OBJECT || !css_named_supported(key)) return 0;
    int has_css = 0, has_get = 0;
    for (Obj *q = o; q; q = q->proto) { if (!has_css && obj_find_prop(q, "cssText")) has_css = 1; if (!has_get && obj_find_prop(q, "getPropertyValue")) has_get = 1; }
    if (!has_css || !has_get) return 0;
    pr = obj_find_prop(o, key);
    return !pr || (!pr->accessor && pr->val.t == V_UNDEF);
}

static int proxy_call_trap(VM *vm, Obj *proxy, const char *name, int argc, Value *argv, Value *out) {
    if (!proxy || proxy->type != OBJ_PROXY) return 0;
    if (proxy->proxy_revoked || !proxy->proxy_target || !proxy->proxy_handler) {
        vm_throw_type(vm, "Cannot perform operation on a revoked Proxy");
        if (out) *out = v_undef();
        return 1;
    }
    Value trap = get_property(vm, v_obj(proxy->proxy_handler), name);
    if (vm_stopped(vm)) { if (out) *out = v_undef(); return 1; }
    if (trap.t == V_UNDEF) { if (out) *out = v_undef(); return 0; }
    if (value_is_callable_value(trap)) {
        Value r = call_value(vm, trap, v_obj(proxy->proxy_handler), argc, argv);
        if (out) *out = r;
        return 1;
    }
    vm_throw_type(vm, "proxy handler trap is not callable");
    if (out) *out = v_undef();
    return 1;
}

static int proxy_target_lookup(Obj *t, const char *key, Prop **outp, unsigned *idxp, int *is_idx, int *is_len) {
    if (outp) *outp = NULL;
    if (idxp) *idxp = 0;
    if (is_idx) *is_idx = 0;
    if (is_len) *is_len = 0;
    if (!t) return 0;
    if (t->type == OBJ_ARRAY) {
        if (!strcmp(key, "length")) { if (is_len) *is_len = 1; return 1; }
        unsigned idx;
        if (is_array_index(key, &idx) && array_slot_present(t, idx)) {
            if (idxp) *idxp = idx;
            if (is_idx) *is_idx = 1;
            if (outp) *outp = array_index_prop(t, idx);
            return 1;
        }
    }
    Prop *p = obj_find_prop(t, key);
    if (p) { if (outp) *outp = p; return 1; }
    return 0;
}
static int proxy_target_key_nonconfig(Obj *t, const char *key) {
    if (!t) return 0;
    if (t->type == OBJ_ARRAY && !strcmp(key, "length")) return 1;
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    if (!proxy_target_lookup(t, key, &p, &idx, &ii, &il)) return 0;
    if (p) return !p->configurable;
    if (ii) return t->frozen || t->sealed;
    return 0;
}
static int proxy_target_key_nonwritable(Obj *t, const char *key, Prop **outp, unsigned *outidx, int *out_is_idx, int *out_is_len) {
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    if (!proxy_target_lookup(t, key, &p, &idx, &ii, &il)) return 0;
    if (outp) *outp = p;
    if (outidx) *outidx = idx;
    if (out_is_idx) *out_is_idx = ii;
    if (out_is_len) *out_is_len = il;
    if (il) return !t->array_len_writable;
    if (ii) return p ? (!p->accessor && !p->writable) : t->frozen;
    return p && !p->accessor && !p->writable;
}
static int proxy_key_is_symbolish(Value v) {
    if (v.t == V_OBJ && v.u.o->type == OBJ_SYMBOL) return 1;
    if (v.t == V_STR && is_symbol_key(v.u.s)) return 1;
    return 0;
}
static int proxy_own_keys_has_name(Obj *ka, const char *key) {
    const char *want = key ? key : "";
    int want_sym = is_symbol_key(want);
    for (int i = 0; i < ka->len; i++) {
        Value kv = ka->items[i];
        if (!want_sym) {
            if (kv.t == V_STR && !strcmp(kv.u.s ? kv.u.s : "", want)) return 1;
        } else if (kv.t == V_OBJ && kv.u.o && kv.u.o->type == OBJ_SYMBOL &&
                   !strcmp(symbol_prop_key(kv.u.o), want)) return 1;
    }
    return 0;
}
static int proxy_validate_own_keys(VM *vm, Obj *proxy, Value keysv) {
    if (vm_stopped(vm)) return 0;
    if (keysv.t != V_OBJ || keysv.u.o->type != OBJ_ARRAY) {
        vm_throw_type(vm, "ownKeys trap must return an array");
        return 0;
    }
    Obj *ka = keysv.u.o;
    for (int i = 0; i < ka->len; i++) {
        Value kv = ka->items[i];
        if (!(kv.t == V_STR || (kv.t == V_OBJ && kv.u.o->type == OBJ_SYMBOL))) {
            vm_throw_type(vm, "ownKeys trap result elements must be strings or symbols");
            return 0;
        }
        for (int j = 0; j < i; j++) {
            Value pv = ka->items[j];
            int same = 0;
            if (kv.t == V_STR && pv.t == V_STR) same = !strcmp(kv.u.s ? kv.u.s : "", pv.u.s ? pv.u.s : "");
            else if (kv.t == V_OBJ && pv.t == V_OBJ && kv.u.o->type == OBJ_SYMBOL && pv.u.o->type == OBJ_SYMBOL) same = kv.u.o == pv.u.o;
            if (same) { vm_throw_type(vm, "ownKeys trap result contains duplicate keys"); return 0; }
        }
    }
    Obj *t = proxy ? proxy->proxy_target : NULL;
    if (!t) return 1;
    int tcount = 0;
    if (t->type == OBJ_ARRAY) {
        if (t->ta_kind > 0) {
            tcount += t->ta_length;
        } else {
            for (int ai = 0; ai < t->len; ai++) {
                if (array_slot_present(t, (unsigned)ai) || array_index_prop(t, (unsigned)ai) != NULL) tcount++;
            }
            tcount++;
        }
    }
    for (Prop *p = t->props; p; p = p->next) {
        if (!p->key) continue;
        if (obj_internal_hidden_key(t, p->key)) continue;
        if (t->type == OBJ_ARRAY) {
            unsigned ix;
            if (!strcmp(p->key, "length") || (is_array_index(p->key, &ix) && ix < (unsigned)t->len)) continue;
        }
        tcount++;
    }
    if (t->non_extensible && ka->len != tcount) {
        vm_throw_type(vm, "ownKeys trap result does not match non-extensible target");
        return 0;
    }
    if (t->type == OBJ_ARRAY) {
        /* Array length is always a non-configurable own property. */
        if (!proxy_own_keys_has_name(ka, "length")) { vm_throw_type(vm, "ownKeys trap omitted non-configurable property"); return 0; }
        if (t->frozen || t->sealed || t->non_extensible) {
            for (int ai = 0; ai < t->len; ai++) {
                if (!array_slot_present(t, (unsigned)ai) && array_index_prop(t, (unsigned)ai) == NULL) continue;
                char kb[32]; snprintf(kb, sizeof(kb), "%d", ai);
                if (!proxy_own_keys_has_name(ka, kb)) { vm_throw_type(vm, "ownKeys trap omitted non-configurable property"); return 0; }
            }
        }
    }
    for (Prop *p = t->props; p; p = p->next) {
        if (t->type == OBJ_ARRAY) {
            unsigned ix;
            if (!strcmp(p->key, "length") || (is_array_index(p->key, &ix) && ix < (unsigned)t->len)) continue;
        }
        int required = !p->configurable || t->non_extensible || t->sealed || t->frozen;
        if (required && !proxy_own_keys_has_name(ka, p->key)) {
            vm_throw_type(vm, "ownKeys trap omitted non-configurable property");
            return 0;
        }
    }
    if (t->non_extensible) {
        for (int i = 0; i < ka->len; i++) {
            Value kv = ka->items[i];
            char *kname = NULL;
            if (kv.t == V_STR) kname = xstrdup(kv.u.s ? kv.u.s : "");
            else if (kv.t == V_OBJ && kv.u.o && kv.u.o->type == OBJ_SYMBOL) kname = xstrdup(symbol_prop_key(kv.u.o));
            if (!kname) continue;
            int own = 0;
            if (t->type == OBJ_ARRAY) {
                unsigned ix;
                if (!strcmp(kname, "length")) own = 1;
                else if (is_array_index(kname, &ix) && ix < (unsigned)t->len && (array_slot_present(t, ix) || array_index_prop(t, ix) != NULL)) own = 1;
            }
            if (!own && obj_find_prop(t, kname)) own = 1;
            free(kname);
            if (!own) { vm_throw_type(vm, "ownKeys trap returned key not present on non-extensible target"); return 0; }
        }
    }
    return 1;
}
static int proxy_desc_bool_field(VM *vm, Value desc, Obj *d, const char *name, int complete, int *out) {
    if (!complete && !obj_has(d, name)) return 0;
    *out = value_to_bool(get_property(vm, desc, name));
    return 1;
}
static void proxy_validate_nonconfig_desc(VM *vm, Obj *t, const char *key, Prop *p,
                                          unsigned idx, int ii, int il, Value desc, int complete) {
    Obj *d = desc.u.o;
    int b = 0;
    if (proxy_desc_bool_field(vm, desc, d, "configurable", complete, &b) && b) {
        vm_throw_type(vm, "trap made non-configurable property configurable");
        return;
    }
    if (vm_stopped(vm)) return;
    if (proxy_desc_bool_field(vm, desc, d, "enumerable", complete, &b)) {
        int cur = il ? 0 : (ii ? 1 : (p ? p->enumerable : 0));
        if (b != cur) { vm_throw_type(vm, "trap incompatible descriptor enumerable"); return; }
    }
    if (vm_stopped(vm)) return;
    int dacc = obj_has(d, "get") || obj_has(d, "set");
    int tacc = p && p->accessor;
    if (tacc) {
        if (complete && !dacc) { vm_throw_type(vm, "trap incompatible descriptor kind"); return; }
        if (obj_has(d, "value") || obj_has(d, "writable")) {
            vm_throw_type(vm, "trap incompatible descriptor kind");
            return;
        }
        if (complete || obj_has(d, "get")) {
            Value dv = obj_has(d, "get") ? get_property(vm, desc, "get") : v_undef();
            if (vm_stopped(vm)) return;
            if (!strict_eq(p ? p->getter : v_undef(), dv)) { vm_throw_type(vm, "trap changed non-configurable accessor getter"); return; }
        }
        if (complete || obj_has(d, "set")) {
            Value dv = obj_has(d, "set") ? get_property(vm, desc, "set") : v_undef();
            if (vm_stopped(vm)) return;
            if (!strict_eq(p ? p->setter : v_undef(), dv)) { vm_throw_type(vm, "trap changed non-configurable accessor setter"); return; }
        }
        return;
    }
    if (dacc) { vm_throw_type(vm, "trap incompatible descriptor kind"); return; }
    Prop *pw = p; unsigned iw = 0; int iiw = 0, ilw = 0;
    int nonwritable = proxy_target_key_nonwritable(t, key, &pw, &iw, &iiw, &ilw);
    if (nonwritable) {
        if (complete || obj_has(d, "writable")) {
            int w = obj_has(d, "writable") ? value_to_bool(get_property(vm, desc, "writable")) : 0;
            if (vm_stopped(vm)) return;
            if (w) { vm_throw_type(vm, "trap reported writable non-writable property"); return; }
        }
        if (complete || obj_has(d, "value")) {
            Value dv = obj_has(d, "value") ? get_property(vm, desc, "value") : v_undef();
            if (vm_stopped(vm)) return;
            Value cur = il ? v_num(t->len) : (ii ? t->items[idx] : (p ? p->val : v_undef()));
            if (!strict_eq(cur, dv)) { vm_throw_type(vm, "trap changed non-writable property value"); return; }
        }
    }
}
static void proxy_validate_gopd(VM *vm, Obj *proxy, const char *key, Value desc) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    int exists = proxy_target_lookup(t, key, &p, &idx, &ii, &il);
    int nonconfig = exists && proxy_target_key_nonconfig(t, key);
    if (desc.t == V_UNDEF) {
        if (exists && (t->non_extensible || nonconfig)) vm_throw_type(vm, "getOwnPropertyDescriptor trap cannot report missing non-configurable property");
        return;
    }
    if (desc.t != V_OBJ) { vm_throw_type(vm, "getOwnPropertyDescriptor trap must return object or undefined"); return; }
    if (!t) return;
    Obj *dobj = desc.u.o;
    int repconf = obj_has(dobj, "configurable") ? value_to_bool(get_property(vm, desc, "configurable")) : 0;
    if (vm_stopped(vm)) return;
    if (!repconf) {
        if (!exists || !nonconfig) { vm_throw_type(vm, "getOwnPropertyDescriptor trap reported non-configurable property that is absent or configurable on target"); return; }
        proxy_validate_nonconfig_desc(vm, t, key, p, idx, ii, il, desc, 1);
        if (vm_stopped(vm)) return;
        if (!(p && p->accessor) && !proxy_target_key_nonwritable(t, key, NULL, NULL, NULL, NULL)) {
            int repw = obj_has(dobj, "writable") ? value_to_bool(get_property(vm, desc, "writable")) : 0;
            if (!vm_stopped(vm) && !repw)
                vm_throw_type(vm, "getOwnPropertyDescriptor trap reported non-writable for writable non-configurable target property");
        }
        return;
    }
    if (t->non_extensible && !exists) { vm_throw_type(vm, "getOwnPropertyDescriptor trap cannot report new property on non-extensible target"); return; }
    if (exists && nonconfig) {
        proxy_validate_nonconfig_desc(vm, t, key, p, idx, ii, il, desc, 1);
        if (vm_stopped(vm)) return;
        int target_accessor = p && p->accessor;
        if (!target_accessor && !proxy_target_key_nonwritable(t, key, NULL, NULL, NULL, NULL)) {
            int repw = obj_has(dobj, "writable") ? value_to_bool(get_property(vm, desc, "writable")) : 0;
            if (!vm_stopped(vm) && !repw)
                vm_throw_type(vm, "getOwnPropertyDescriptor trap reported non-writable for writable non-configurable target property");
        }
    }
}
static void proxy_validate_get(VM *vm, Obj *proxy, const char *key, Value got) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    int exists = proxy_target_lookup(t, key, &p, &idx, &ii, &il);
    if (!exists || !proxy_target_key_nonconfig(t, key)) return;
    if (p && p->accessor) {
        if (p->getter.t != V_OBJ && got.t != V_UNDEF) { vm_throw_type(vm, "get trap must return undefined for accessor without getter"); }
        return;
    }
    if (proxy_target_key_nonwritable(t, key, &p, &idx, &ii, &il)) {
        Value cur = il ? v_num(t->len) : (ii ? t->items[idx] : p->val);
        if (!strict_eq(cur, got)) vm_throw_type(vm, "get trap returned different value for non-writable property");
    }
}
static void proxy_validate_set(VM *vm, Obj *proxy, const char *key, Value v, int ok) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    int exists = proxy_target_lookup(t, key, &p, &idx, &ii, &il);
    if (!exists) return;
    if (!proxy_target_key_nonconfig(t, key)) return;
    if (p && p->accessor) {
        if (p->setter.t != V_OBJ && ok)
            vm_throw_type(vm, "set trap reported success for non-configurable accessor without setter");
        return;
    }
    if (proxy_target_key_nonwritable(t, key, &p, &idx, &ii, &il)) {
        Value cur = il ? v_num(t->len) : (ii ? t->items[idx] : p->val);
        if (ok && !strict_eq(cur, v)) vm_throw_type(vm, "set trap changed non-writable property");
    }
}
static void proxy_validate_has(VM *vm, Obj *proxy, const char *key, int result) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    if (!t) return;
    int exists = proxy_target_lookup(t, key, NULL, NULL, NULL, NULL);
    if (!result && exists && (proxy_target_key_nonconfig(t, key) || t->non_extensible))
        vm_throw_type(vm, "has trap cannot report missing non-configurable property");
}
static void proxy_validate_delete(VM *vm, Obj *proxy, const char *key, int result) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    if (!result || !t) return;
    int exists = proxy_target_lookup(t, key, NULL, NULL, NULL, NULL);
    if (!exists) return;
    if (proxy_target_key_nonconfig(t, key) || t->non_extensible)
        vm_throw_type(vm, "deleteProperty trap cannot report success deleting property on non-extensible or non-configurable target");
}
static void proxy_validate_getproto(VM *vm, Obj *proxy, Value out) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    if (!t) return;
    if (t->non_extensible) {
        Obj *want = t->proto;
        int same = (!want && out.t == V_NULL) || (want && out.t == V_OBJ && out.u.o == want);
        if (!same) vm_throw_type(vm, "getPrototypeOf trap mismatch with non-extensible target");
    }
}
static void proxy_validate_setproto(VM *vm, Obj *proxy, Value proto, int ok) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY || !ok) return;
    Obj *t = proxy->proxy_target;
    if (!t || !t->non_extensible) return;
    Obj *want = t->proto;
    int same = (!want && proto.t == V_NULL) || (want && proto.t == V_OBJ && proto.u.o == want);
    if (!same) vm_throw_type(vm, "setPrototypeOf trap mismatch with non-extensible target");
}
static void proxy_validate_isext(VM *vm, Obj *proxy, int reported) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    if (!t) return;
    if (reported != !t->non_extensible) vm_throw_type(vm, "isExtensible trap result does not match target");
}
static void proxy_validate_preventext(VM *vm, Obj *proxy, int ok) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY || !ok) return;
    Obj *t = proxy->proxy_target;
    if (t && !t->non_extensible) vm_throw_type(vm, "preventExtensions trap returned true for extensible target");
}
static void proxy_validate_define(VM *vm, Obj *proxy, const char *key, Value desc) {
    if (vm_stopped(vm) || !proxy || proxy->type != OBJ_PROXY) return;
    Obj *t = proxy->proxy_target;
    if (!t) return;
    Prop *p = NULL; unsigned idx = 0; int ii = 0, il = 0;
    int exists = proxy_target_lookup(t, key, &p, &idx, &ii, &il);
    if (t->non_extensible && !exists) { vm_throw_type(vm, "defineProperty trap cannot add property to non-extensible target"); return; }
    if (!exists || !proxy_target_key_nonconfig(t, key) || desc.t != V_OBJ) return;
    proxy_validate_nonconfig_desc(vm, t, key, p, idx, ii, il, desc, 0);
}

static int delete_property_value(VM *vm, Value base, const char *key) {
    if (base.t != V_OBJ) return 1;
    Obj *o = base.u.o;
    if (o->type == OBJ_PROXY) {
        Value out;
        if (proxy_call_trap(vm, o, "deleteProperty", 2, (Value[]){ v_obj(o->proxy_target), property_key_value(vm, key) }, &out)) {
            int ok = !vm_stopped(vm) && value_to_bool(out);
            if (!vm_stopped(vm)) proxy_validate_delete(vm, o, key, ok);
            return vm_stopped(vm) ? 0 : ok;
        }
        if (!o->proxy_target) return 1;
        o = o->proxy_target;
    }
    if (o->frozen || o->sealed) return 0;
    if (o->dataset_owner) { dataset_named_delete(vm, o, key); return 1; }
    if (o->type == OBJ_ARRAY) {
        if (!strcmp(key, "length")) return 0;
        unsigned idx;
        if (is_array_index(key, &idx) && idx < (unsigned)o->len) {
            Prop *ap = array_index_prop(o, idx);
            if (ap && !ap->configurable) return 0;
            if (ap) { Prop **pp = &o->props; while (*pp) { if (*pp == ap) { *pp = ap->next; break; } pp = &(*pp)->next; } }
            args_map_unmap(o, idx);
            array_clear_slot_raw(o, idx);
            return 1;
        }
    }
    Prop **pp = &o->props;
    while (*pp) {
        if (!strcmp((*pp)->key, key)) {
            if (!(*pp)->configurable) return 0;
            Prop *dead = *pp; *pp = dead->next;
            if (o->is_arguments) { unsigned aix; if (is_array_index(key, &aix)) args_map_unmap(o, aix); }
            if (o->global_env) global_env_remove_binding(vm, key);
            return 1;
        }
        pp = &(*pp)->next;
    }
    return 1;
}

static int env_delete_identifier(VM *vm, Env *e, const char *name) {
    for (Env *cur = e; cur; cur = cur->parent) {
        Binding *b = env_find_local(cur, name);
        if (b) {
            if (cur == vm->global && vm->global_object && !b->is_lexical) {
                int r = delete_property_value(vm, v_obj(vm->global_object), name);
                if (r) global_env_remove_binding(vm, name);
                return r;
            }
            return 0;
        }
        if (cur->with_obj && with_env_has(cur, name))
            return delete_property_value(vm, v_obj(cur->with_obj), name);
    }
    if (vm->global_object) {
        for (Obj *q = vm->global_object; q; q = q->proto) {
            Prop *p = obj_find_prop(q, name);
            if (p) return delete_property_value(vm, v_obj(vm->global_object), name);
        }
    }
    return 1;
}

static Value get_property_receiver(VM *vm, Value base, const char *key, Value receiver) {
    if (!key) key = "undefined";
    if (base.t == V_UNDEF || base.t == V_NULL) {
        char msg[128];
        snprintf(msg, sizeof(msg), "cannot read property '%s' of %s", key,
                 base.t == V_NULL ? "null" : "undefined");
        vm_throw_type(vm, msg);
        return v_undef();
    }
    if (base.t == V_STR) {
        const char *s = base.u.s ? base.u.s : "";
        if (!strcmp(key, "length")) return v_num((double)string_utf16_length(s));
        unsigned idx;
        if (is_array_index(key, &idx)) {
            if ((size_t)idx < string_utf16_length(s))
                return v_str_take(string_utf16_unit_string(s, idx));
            return v_undef();
        }
        return get_property_receiver(vm, v_obj(vm->string_proto), key, base);
    }
    if (base.t == V_NUM) return get_property_receiver(vm, v_obj(vm->number_proto), key, base);
    if (base.t == V_BOOL) return get_property_receiver(vm, v_obj(vm->boolean_proto ? vm->boolean_proto : vm->object_proto), key, base);
    if (base.t != V_OBJ) return v_undef();
    Obj *o = base.u.o;
    if (obj_is_string_wrapper(vm, o)) {
        Value pv = obj_get_boxed_prim(o);
        if (pv.t == V_STR) {
            const char *ss = pv.u.s ? pv.u.s : "";
            if (!strcmp(key, "length")) return v_num((double)string_utf16_length(ss));
            unsigned sidx;
            if (is_array_index(key, &sidx) && (size_t)sidx < string_utf16_length(ss))
                return v_str_take(string_utf16_unit_string(ss, sidx));
        }
    }
    if (css_named_empty_value(o, key)) return v_str("");
    {
        Value dataset_value;
        if (dataset_named_get(vm, o, key, &dataset_value)) return dataset_value;
    }
    if (o->type == OBJ_PROXY) {
        Obj *t = o->proxy_target;
        Value out;
        if (proxy_call_trap(vm, o, "get", 3, (Value[]){ v_obj(t), property_key_value(vm, key), receiver }, &out)) {
            if (!vm_stopped(vm)) proxy_validate_get(vm, o, key, out);
            return out;
        }
        return t ? get_property_receiver(vm, v_obj(t), key, receiver) : v_undef();
    }
    if (o->type == OBJ_NATIVE && o->native_id == B_SUPER) {
        Value rcvr = receiver;
        if (rcvr.t == V_OBJ && rcvr.u.o == o) rcvr = o->bound_this;
        for (Obj *q = o->proto; q; q = q->proto) {
            Prop *pr = obj_find_prop(q, key);
            if (pr) {
                if (pr->accessor) {
                    if (value_is_callable_value(pr->getter))
                        return call_value(vm, pr->getter, rcvr, 0, NULL);
                    return v_undef();
                }
                return pr->val;
            }
        }
        return v_undef();
    }
    if (o->is_arguments) {
        unsigned aix;
        if (is_array_index(key, &aix)) {
            Binding *mb = args_map_binding(o, aix);
            if (mb) return mb->val;
        }
    }
    if (o->type == OBJ_ARRAY) {
        if (o->ta_kind > 0) {
            if (!strcmp(key, "length")) return v_num((double)o->ta_length);
            if (!strcmp(key, "buffer")) return o->ta_buffer ? v_obj(o->ta_buffer) : v_undef();
            if (!strcmp(key, "byteOffset")) return v_num((double)o->ta_offset);
            if (!strcmp(key, "byteLength")) return v_num((double)o->ta_length * o->ta_esize);
            unsigned tidx;
            if (is_array_index(key, &tidx)) {
                Value tv = ta_view_get_value(vm, o, (int)tidx);
                return vm_stopped(vm) ? v_undef() : tv;
            }
        }
        if (!strcmp(key, "length")) return v_num(o->len);
        unsigned idx;
        if (is_array_index(key, &idx)) {
            Binding *mb = args_map_binding(o, idx);
            if (mb) return mb->val;
            Prop *ap = array_index_prop(o, idx);
            if (ap) {
                if (ap->accessor) {
                    if (value_is_callable_value(ap->getter))
                        return call_value(vm, ap->getter, receiver, 0, NULL);
                    return v_undef();
                }
                return ap->val;
            }
            if (idx < (unsigned)o->len && array_slot_present(o, idx)) return o->items[idx];
        }
    }
    Obj *last_q = o;
    for (Obj *q = o; q; q = q->proto) {
        last_q = q;
        if (q != o && q->type == OBJ_ARRAY) {
            if (!strcmp(key, "length")) return v_num(q->len);
            unsigned aidx;
            if (is_array_index(key, &aidx)) {
                Binding *amb = args_map_binding(q, aidx);
                if (amb) return amb->val;
                Prop *ap = array_index_prop(q, aidx);
                if (ap) {
                    if (ap->accessor) {
                        if (value_is_callable_value(ap->getter))
                            return call_value(vm, ap->getter, receiver, 0, NULL);
                        return v_undef();
                    }
                    return ap->val;
                }
                if (aidx < (unsigned)q->len && array_slot_present(q, aidx)) return q->items[aidx];
            }
        }
        if (q->is_rawjson && key && !strcmp(key, "__rawJSON")) continue;
        Prop *pr = obj_find_prop(q, key);
        if (pr) {
            if (pr->accessor) {
                if (value_is_callable_value(pr->getter))
                    return call_value(vm, pr->getter, receiver, 0, NULL);
                return v_undef();
            }
            return pr->val;
        }
    }
    if (o->global_env) {
        for (Binding *gb = o->global_env->vars; gb; gb = gb->next) {
            if (gb->name && !gb->is_lexical && !strcmp(gb->name, key)) return gb->val;
        }
    }
    if (last_q && !last_q->proto_is_null_explicit) {
        if (last_q->type == OBJ_ARRAY) return obj_get((last_q->ta_kind > 0 && last_q->ta_kind < 13 && vm->ta_protos[last_q->ta_kind]) ? vm->ta_protos[last_q->ta_kind] : vm->array_proto, key);
        if (last_q->type == OBJ_FUNC || last_q->type == OBJ_NATIVE) return obj_get(vm->function_proto, key);
        if (last_q->type == OBJ_MAP) return obj_get(last_q->is_weak ? vm->weakmap_proto : vm->map_proto, key);
        if (last_q->type == OBJ_SET) return obj_get(last_q->is_weak ? vm->weakset_proto : vm->set_proto, key);
        if (last_q->type == OBJ_REGEXP) return obj_get(vm->regexp_proto, key);
        if (last_q->type == OBJ_DATE) return obj_get(vm->date_proto, key);
        if (last_q->type == OBJ_PROMISE) return obj_get(vm->promise_proto, key);
        return obj_get(vm->object_proto, key);
    }
    return v_undef();
}
static Value get_property(VM *vm, Value base, const char *key) {
    return get_property_receiver(vm, base, key, base);
}
static int is_super_base(Value v) {
    return v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_NATIVE && v.u.o->native_id == B_SUPER;
}

static Value env_get_this_checked(VM *vm, Env *env) {
    Value un = env_get(env, "@this_uninit");
    if (un.t == V_BOOL && un.u.b) {
        vm_throw_named(vm, "ReferenceError", "Must call super constructor in derived class before accessing 'this'");
        return v_undef();
    }
    return env_get(env, "this");
}
static int define_on_receiver(VM *vm, Value receiver, const char *key, Value v) {
    if (receiver.t != V_OBJ) return 0;
    Obj *r = receiver.u.o;
    if (r->type == OBJ_PROXY) {
        Value descv;
        int has = 0;
        if (proxy_call_trap(vm, r, "getOwnPropertyDescriptor", 2, (Value[]){ v_obj(r->proxy_target), property_key_value(vm, key) }, &descv)) {
            if (vm_stopped(vm)) return 0;
            proxy_validate_gopd(vm, r, key, descv);
            if (vm_stopped(vm)) return 0;
            has = descv.t == V_OBJ;
        } else if (r->proxy_target) {
            has = proxy_target_lookup(r->proxy_target, key, NULL, NULL, NULL, NULL);
        }
        Obj *desc = obj_new(OBJ_OBJECT);
        obj_set(desc, "value", v);
        if (!has) {
            obj_set(desc, "writable", v_bool(1));
            obj_set(desc, "enumerable", v_bool(1));
            obj_set(desc, "configurable", v_bool(1));
        }
        Value out;
        if (proxy_call_trap(vm, r, "defineProperty", 3, (Value[]){ v_obj(r->proxy_target), property_key_value(vm, key), v_obj(desc) }, &out)) {
            if (vm_stopped(vm)) return 0;
            int ok = value_to_bool(out);
            if (ok) proxy_validate_define(vm, r, key, v_obj(desc));
            return vm_stopped(vm) ? 0 : ok;
        }
        if (!r->proxy_target) return 0;
        r = r->proxy_target;
    }
    if (r->type == OBJ_ARRAY) {
        if (r->ta_kind > 0) {
            unsigned tidx;
            if (is_array_index(key, &tidx)) { if (tidx < (unsigned)r->ta_length) return ta_view_set_value(vm, r, (int)tidx, v); return 0; }
            if (!strcmp(key, "length") || !strcmp(key, "buffer") || !strcmp(key, "byteOffset") || !strcmp(key, "byteLength")) return 1;
        }
        if (!strcmp(key, "length")) { if (r->frozen || !r->array_len_writable) return 0; array_set_length_raw(r, (int)value_to_number(v)); return 1; }
        unsigned ix;
        if (is_array_index(key, &ix)) {
            Prop *ap = array_index_prop(r, ix);
            if (ap) { if (ap->accessor || !ap->writable) return 0; ap->val = v; args_map_update(r, ix, v); if (ix < (unsigned)r->len) array_set_slot_raw(r, ix, v); return 1; }
            if (ix < (unsigned)r->len) {
                if (r->frozen) return 0;
                if (!array_slot_present(r, ix) && r->non_extensible) return 0;
                array_set_slot_raw(r, ix, v);
                args_map_update(r, ix, v);
                return 1;
            }
            if (r->non_extensible || r->frozen || !r->array_len_writable) return 0;
            array_set_slot_raw(r, ix, v);
            args_map_update(r, ix, v);
            return 1;
        }
    }
    Prop *p = obj_find_prop(r, key);
    if (p) {
        if (p->accessor || !p->writable) return 0;
        p->val = v;
        if (r->is_arguments) { unsigned aix; if (is_array_index(key, &aix)) args_map_update(r, aix, v); }
        return 1;
    }
    if (r->non_extensible || r->frozen) return 0;
    obj_set(r, key, v);
    return 1;
}

static int set_property_receiver(VM *vm, Value base, const char *key, Value v, Value receiver) {
    if (base.t == V_UNDEF || base.t == V_NULL) {
        vm_throw_type(vm, "cannot set property on null or undefined");
        return 0;
    }
    if (base.t != V_OBJ) return 0;
    Obj *o = base.u.o;
    if (o->type == OBJ_PROXY) {
        Obj *t = o->proxy_target;
        Value out;
        if (proxy_call_trap(vm, o, "set", 4, (Value[]){ v_obj(t), property_key_value(vm, key), v, receiver }, &out)) {
            if (vm_stopped(vm)) return 0;
            int ok = value_to_bool(out);
            proxy_validate_set(vm, o, key, v, ok);
            return vm_stopped(vm) ? 0 : ok;
        }
        if (!t) return 1;
        return set_property_receiver(vm, v_obj(t), key, v, receiver);
    }
    if (receiver.t == V_OBJ && receiver.u.o == o) {
        if (o->dataset_owner && dataset_named_set(vm, o, key, v)) return 1;
        if (o->type == OBJ_ARRAY && o->ta_kind > 0) {
            if (!strcmp(key, "length") || !strcmp(key, "buffer") || !strcmp(key, "byteOffset") || !strcmp(key, "byteLength")) return 1;
            unsigned idx;
            if (is_array_index(key, &idx)) {
                if (idx < (unsigned)o->ta_length) return ta_view_set_value(vm, o, (int)idx, v);
                return 1;
            }
        }
        if (o->global_env) {
            Obj *go = o;
            Obj *owner = NULL; Prop *gp = NULL;
            for (Obj *q = go; q; q = q->proto) {
                Prop *pp = obj_find_prop(q, key);
                if (pp) { owner = q; gp = pp; break; }
            }
            if (gp) {
                if (gp->accessor) {
                    if (!value_is_callable_value(gp->setter)) return 0;
                    Value arg = v;
                    call_value(vm, gp->setter, receiver, 1, &arg);
                    return !vm_stopped(vm);
                }
                if (!gp->writable) return 0;
                if (owner == go) gp->val = v;
                else if (!define_on_receiver(vm, receiver, key, v)) return 0;
                global_env_sync_value(vm, key, v);
                return 1;
            }
            Binding *gb = env_find_local(go->global_env, key);
            if (gb && !gb->is_lexical) {
                if (gb->is_const) { vm_throw_type(vm, "assignment to constant variable"); return 0; }
                gb->val = v;
                return 1;
            }
            if (go->non_extensible || go->frozen) return 0;
            obj_set(go, key, v); /* implicit global: writable, enumerable, configurable */
            return 1;
        }
    }
    /* OrdinarySet walk: locate the descriptor governing this key. */
    Obj *q = o;
    while (q) {
        if (q->type == OBJ_PROXY)
            return set_property_receiver(vm, v_obj(q), key, v, receiver);
        if (q->type != OBJ_ARRAY && obj_has_boxed_prim(q)) {
            Value spv = obj_get_boxed_prim(q);
            if (spv.t == V_STR && spv.u.s) {
                if (!strcmp(key, "length")) return 0;
                unsigned six = 0;
                if (is_array_index(key, &six) && (size_t)six < string_utf16_length(spv.u.s)) return 0;
            }
        }
        if (q->type == OBJ_ARRAY) {
            unsigned ix;
            if (!strcmp(key, "length")) {
                if (q->frozen || !q->array_len_writable) return 0;
                return define_on_receiver(vm, receiver, key, v);
            }
            if (is_array_index(key, &ix) && ix < (unsigned)q->len) {
                Prop *ap = array_index_prop(q, ix);
                if (ap) {
                    if (ap->accessor) {
                        if (!value_is_callable_value(ap->setter)) return 0;
                        Value arg = v; call_value(vm, ap->setter, receiver, 1, &arg); return !vm_stopped(vm);
                    }
                    if (!ap->writable) return 0;
                    return define_on_receiver(vm, receiver, key, v);
                }
                if (q->frozen) return 0;
                return define_on_receiver(vm, receiver, key, v);
            }
        }
        Prop *pr = obj_find_prop(q, key);
        if (pr) {
            if (pr->accessor) {
                if (!value_is_callable_value(pr->setter))
                    return 0;
                Value arg = v;
                call_value(vm, pr->setter, receiver, 1, &arg);
                return !vm_stopped(vm);
            }
            if (!pr->writable) return 0;
            return define_on_receiver(vm, receiver, key, v);
        }
        q = q->proto;
    }
    /* No property anywhere on the prototype chain: create on receiver. */
    return define_on_receiver(vm, receiver, key, v);
}

static void set_property(VM *vm, Value base, const char *key, Value v) {
    set_property_receiver(vm, base, key, v, base);
}

static char *copy_key_cstring(Value keyv) {
    if (keyv.t == V_OBJ && keyv.u.o && keyv.u.o->type == OBJ_SYMBOL)
        return xstrdup(symbol_prop_key(keyv.u.o));
    return value_to_cstring(NULL, keyv);
}
static Value copy_key_value_for_name(VM *vm, const char *key) {
    if (key && is_symbol_key(key)) return prop_symbol_value(vm, key);
    return v_str(key ? key : "");
}
static int copy_key_excluded(Obj *excluded, const char *key) {
    if (!excluded || !key) return 0;
    for (int i = 0; i < excluded->len; i++) {
        Value ev = excluded->items[i];
        if (ev.t == V_STR && ev.u.s && !strcmp(ev.u.s, key)) return 1;
        if (ev.t == V_OBJ && ev.u.o && ev.u.o->type == OBJ_SYMBOL) {
            if (!strcmp(symbol_prop_key(ev.u.o), key)) return 1;
        }
    }
    return 0;
}
static int mod_own_key_value_cmp(const void *pa, const void *pb) {
    const Value *a = (const Value *)pa, *b = (const Value *)pb;
    const char *sa = (a->t == V_STR && a->u.s) ? a->u.s : "";
    const char *sb = (b->t == V_STR && b->u.s) ? b->u.s : "";
    return strcmp(sa, sb);
}
static int copy_own_keys_collect(VM *vm, Obj *o, Obj *out) {
    if (!o || vm_stopped(vm)) return 0;
    if (o->type == OBJ_PROXY) {
        int r = object_proxy_own_keys(vm, o, out);
        if (r < 0 || vm_stopped(vm)) return 0;
        if (r > 0) return 1;
        return copy_own_keys_collect(vm, o->proxy_target, out);
    }
    if (o->dataset_owner) {
        dataset_collect_keys(vm, o, out);
        return 1;
    }
    if (o->type == OBJ_ARRAY) {
        if (o->ta_kind > 0) {
            for (int i = 0; i < o->ta_length; i++) {
                char key[32]; snprintf(key, sizeof(key), "%d", i);
                array_push_raw(out, v_str(key));
            }
        } else {
            for (int i = 0; i < o->len; i++) {
                if (!array_slot_present(o, (unsigned)i) && array_index_prop(o, (unsigned)i) == NULL) continue;
                char key[32]; snprintf(key, sizeof(key), "%d", i);
                array_push_raw(out, v_str(key));
            }
            array_push_raw(out, v_str("length"));
        }
    }
    int boxed_string = 0;
    if (o->type != OBJ_ARRAY && obj_has_boxed_prim(o)) {
        Value pv = obj_get_boxed_prim(o);
        if (pv.t == V_STR && pv.u.s) {
            boxed_string = 1;
            size_t u16len = string_utf16_length(pv.u.s);
            for (size_t i = 0; i < u16len; i++) {
                char key[32]; snprintf(key, sizeof(key), "%zu", i);
                array_push_raw(out, v_str(key));
            }
            for (Prop *pr = o->props; pr; pr = pr->next) {
                unsigned aij;
                if (!pr->key || !is_array_index(pr->key, &aij)) continue;
                if ((size_t)aij >= u16len) array_push_raw(out, copy_key_value_for_name(vm, pr->key));
            }
            array_push_raw(out, v_str("length"));
        }
    }
    for (Prop *pr = o->props; pr; pr = pr->next) {
        if (!pr->key) continue;
        if (obj_internal_hidden_key(o, pr->key)) continue;
        unsigned aij;
        if (o->type == OBJ_ARRAY && is_array_index(pr->key, &aij)) continue;
        if (boxed_string) {
            if (!strcmp(pr->key, "length")) continue;
            if (is_array_index(pr->key, &aij)) continue;
        }
        array_push_raw(out, copy_key_value_for_name(vm, pr->key));
    }
    if (o->is_module_namespace && out->len > 1)
        qsort(out->items, (size_t)out->len, sizeof(Value), mod_own_key_value_cmp);
    return 1;
}
static int copy_own_descriptor(VM *vm, Value src, Value keyv, const char *key, int *exists, int *enumerable) {
    *exists = 0; *enumerable = 0;
    if (src.t != V_OBJ || !src.u.o) return 1;
    Obj *o = src.u.o;
    while (o && o->type == OBJ_PROXY) {
        Value desc;
        int gr = object_proxy_gopd(vm, o, key, keyv, &desc);
        if (gr < 0 || vm_stopped(vm)) return 0;
        if (gr > 0) {
            if (desc.t == V_OBJ) {
                *exists = 1;
                Value ev = get_property(vm, desc, "enumerable");
                if (vm_stopped(vm)) return 0;
                *enumerable = value_to_bool(ev);
            }
            return 1;
        }
        o = o->proxy_target;
    }
    if (!o) return 1;
    if (obj_internal_hidden_key(o, key)) return 1;
    if (o->type == OBJ_ARRAY) {
        if (o->ta_kind > 0) {
            unsigned tix;
            if (is_array_index(key, &tix) && tix < (unsigned)o->ta_length) { *exists = 1; *enumerable = 1; return 1; }
            return 1;
        }
        if (!strcmp(key, "length")) { *exists = 1; *enumerable = 0; return 1; }
        unsigned ix;
        if (is_array_index(key, &ix) && ix < (unsigned)o->len) {
            if (array_slot_present(o, ix)) { *exists = 1; *enumerable = 1; return 1; }
            Prop *ap = array_index_prop(o, ix);
            if (ap) { *exists = 1; *enumerable = ap->enumerable; return 1; }
            return 1;
        }
    }
    if (obj_has_boxed_prim(o)) {
        Value pv = obj_get_boxed_prim(o);
        if (pv.t == V_STR && pv.u.s) {
            const char *ss = pv.u.s;
            if (!strcmp(key, "length")) { *exists = 1; *enumerable = 0; return 1; }
            unsigned ix;
            if (is_array_index(key, &ix) && ix < string_utf16_length(ss)) { *exists = 1; *enumerable = 1; return 1; }
        }
    }
    if (o->dataset_owner && dataset_has_member(vm, o, key)) { *exists = 1; *enumerable = 1; return 1; }
    Prop *pr = obj_find_prop(o, key);
    if (pr) { *exists = 1; *enumerable = pr->enumerable; return 1; }
    return 1;
}
static Value copy_data_get(VM *vm, Value src, Value keyv, const char *key) {
    if (src.t == V_STR) return get_property(vm, src, key);
    if (src.t != V_OBJ || !src.u.o) return v_undef();
    Obj *o = src.u.o;
    if (o->type == OBJ_PROXY) {
        Value out;
        if (proxy_call_trap(vm, o, "get", 3, (Value[]){ v_obj(o->proxy_target), keyv, src }, &out)) {
            if (!vm_stopped(vm)) proxy_validate_get(vm, o, key, out);
            return out;
        }
        if (!o->proxy_target) return v_undef();
        return get_property_receiver(vm, v_obj(o->proxy_target), key, src);
    }
    return get_property(vm, src, key);
}
static int copy_define_data(Obj *dst, const char *key, Value val) {
    if (!dst) return 0;
    if (dst->type == OBJ_ARRAY) { obj_set(dst, key, val); return 1; }
    Prop *p = obj_find_prop(dst, key);
    if (!p) {
        if (dst->non_extensible) return 0;
        obj_set(dst, key, val);
        return 1;
    }
    if (p->configurable) {
        p->accessor = 0;
        p->val = val;
        p->getter = v_undef(); p->setter = v_undef();
        p->enumerable = 1; p->writable = 1; p->configurable = 1;
        return 1;
    }
    if (p->accessor || !p->writable) return 0;
    p->val = val;
    return 1;
}
static int copy_data_properties(VM *vm, Obj *dst, Value src, Obj *excluded) {
    if (!dst || vm_stopped(vm)) return 0;
    if (src.t == V_UNDEF || src.t == V_NULL) return 1;
    if (big_is(src)) return 1;
    if (src.t == V_STR) {
        const char *str = src.u.s ? src.u.s : "";
        size_t ulen = string_utf16_length(str);
        for (size_t i = 0; i < ulen && !vm_stopped(vm); i++) {
            char key[32]; snprintf(key, sizeof(key), "%zu", i);
            if (copy_key_excluded(excluded, key)) continue;
            if (!copy_define_data(dst, key, v_str_take(string_utf16_unit_string(str, i)))) return 0;
        }
        return !vm_stopped(vm);
    }
    if (src.t != V_OBJ || !src.u.o) return 1;
    Obj *keys = obj_new(OBJ_ARRAY);
    if (!copy_own_keys_collect(vm, src.u.o, keys)) return 0;
    for (int i = 0; i < keys->len && !vm_stopped(vm); i++) {
        Value keyv = keys->items[i];
        char *key = copy_key_cstring(keyv);
        if (copy_key_excluded(excluded, key)) { free(key); continue; }
        int exists = 0, enumerable = 0;
        if (!copy_own_descriptor(vm, src, keyv, key, &exists, &enumerable)) { free(key); return 0; }
        if (exists && enumerable) {
            Value val = copy_data_get(vm, src, keyv, key);
            if (!vm_stopped(vm)) copy_define_data(dst, key, val);
        }
        free(key);
    }
    return !vm_stopped(vm);
}

static int forin_visited_has(Obj *visited, const char *key) {
    for (int i = 0; i < visited->len; i++) {
        Value v = visited->items[i];
        if (v.t == V_STR && v.u.s && !strcmp(v.u.s, key)) return 1;
    }
    return 0;
}
static Obj *forin_next_proto(VM *vm, Obj *cur) {
    if (!cur) return NULL;
    if (cur->type == OBJ_PROXY) {
        Value out;
        if (proxy_call_trap(vm, cur, "getPrototypeOf", 1, (Value[]){ v_obj(cur->proxy_target) }, &out)) {
            if (vm_stopped(vm)) return NULL;
            if (out.t != V_NULL && out.t != V_OBJ) {
                vm_throw_type(vm, "getPrototypeOf trap must return object or null");
                return NULL;
            }
            proxy_validate_getproto(vm, cur, out);
            if (vm_stopped(vm)) return NULL;
            return out.t == V_OBJ ? out.u.o : NULL;
        }
        if (vm_stopped(vm)) return NULL;
        return cur->proto ? cur->proto : (cur->proxy_target ? cur->proxy_target->proto : NULL);
    }
    return cur->proto;
}
static int forin_collect(VM *vm, Obj *start, Obj *keys, Obj *owners) {
    Obj *visited = obj_new(OBJ_ARRAY);
    Obj *cur = start;
    while (cur && !vm_stopped(vm)) {
        Obj *own = obj_new(OBJ_ARRAY);
        if (!copy_own_keys_collect(vm, cur, own)) return 0;
        for (int i = 0; i < own->len && !vm_stopped(vm); i++) {
            Value kv = own->items[i];
            if (kv.t != V_STR || !kv.u.s || is_symbol_key(kv.u.s)) continue;
            if (forin_visited_has(visited, kv.u.s)) continue;
            array_push_raw(visited, v_str(kv.u.s));
            int exists = 0, enumerable = 0;
            if (!copy_own_descriptor(vm, v_obj(cur), kv, kv.u.s, &exists, &enumerable)) return 0;
            if (exists && enumerable) {
                array_push_raw(keys, kv);
                array_push_raw(owners, v_obj(cur));
            }
        }
        if (vm_stopped(vm)) return 0;
        cur = forin_next_proto(vm, cur);
    }
    return !vm_stopped(vm);
}
static Value eval(VM *vm, Env *env, Node *n);
static void define_args_callee_poison(Obj *a) {
    Value thrower = make_native_value(B_ARG_POISON, "");
    obj_define_accessor(a, "callee", thrower, thrower);
    Prop *pc = obj_find_prop(a, "callee");
    if (pc) { pc->enumerable = 0; pc->configurable = 0; }
}
static void define_function_caller_poison(Obj *f) {
    if (!f) return;
    if (!obj_find_prop(f, "arguments")) obj_define_accessor(f, "arguments", make_native_value(B_ARG_POISON, ""), make_native_value(B_ARG_POISON, ""));
    if (!obj_find_prop(f, "caller")) obj_define_accessor(f, "caller", make_native_value(B_ARG_POISON, ""), make_native_value(B_ARG_POISON, ""));
    Prop *pc = obj_find_prop(f, "caller");
    Prop *pa = obj_find_prop(f, "arguments");
    if (pc) { pc->enumerable = 0; pc->configurable = 1; }
    if (pa) { pa->enumerable = 0; pa->configurable = 1; }
}
static Obj *make_arguments_obj(VM *vm, Value fn, Env *fenv, Node *fnode, int argc, Value *argv) {
    Obj *args = obj_new(OBJ_OBJECT);
    args->is_arguments = 1;
    args->proto = vm->object_proto ? vm->object_proto : NULL;
    for (int i = 0; i < argc; i++) {
        char kb[32]; snprintf(kb, sizeof(kb), "%d", i);
        obj_set(args, kb, argv[i]);
        Prop *ip = obj_find_prop(args, kb);
        if (ip) { ip->writable = 1; ip->enumerable = 1; ip->configurable = 1; }
    }
    obj_define_data(args, "length", v_num(argc), 1, 0, 1);
    int pc = fnode ? fnode->list.len : 0;
    int simple = 1;
    if (fnode) {
        for (int i = 0; i < pc; i++) {
            Node *pr = fnode->list.items[i];
            if (!pr || pr->kind != N_IDENT || (pr->flags & 1) || pr->a) { simple = 0; break; }
        }
    }
    int can_map = !fenv->strict && fnode && simple;
    if (!can_map) {
        define_args_callee_poison(args);
    } else {
        obj_define_data(args, "callee", fn, 1, 0, 1);
        if (argc > 0) {
            int mapped = 0;
            for (int i = 0; i < pc && i < argc; i++) {
                Node *pr = fnode->list.items[i];
                if (!pr->str) continue;
                int dup = 0;
                for (int j = i + 1; j < pc; j++) {
                    Node *q = fnode->list.items[j];
                    if (q && q->kind == N_IDENT && q->str && !strcmp(q->str, pr->str)) { dup = 1; break; }
                }
                if (dup) continue;
                Binding *b = env_find_local(fenv, pr->str);
                if (!b || b->is_const) continue;
                if (!args->arg_map) {
                    args->arg_map = xmalloc(sizeof(Binding *) * (size_t)argc);
                    memset(args->arg_map, 0, sizeof(Binding *) * (size_t)argc);
                    args->arg_map_len = argc;
                    args->arg_env = fenv;
                }
                args->arg_map[i] = b;
                mapped = 1;
            }
            if (!mapped) args->arg_env = NULL;
        }
    }
    /* %Array.prototype[@@iterator]% installed as own non-enumerable symbol prop */
    Value values_fn = v_undef();
    if (vm && vm->array_proto) values_fn = obj_get(vm->array_proto, "values");
    if (values_fn.t == V_OBJ) {
        Prop *vp = obj_find_prop(args, "Symbol.\037iterator");
        if (!vp) {
            vp = xmalloc(sizeof(Prop)); memset(vp, 0, sizeof(*vp));
            vp->key = xstrdup("Symbol.\037iterator"); vp->val = values_fn;
            vp->getter = v_undef(); vp->setter = v_undef();
            vp->accessor = 0; vp->writable = 1; vp->enumerable = 0; vp->configurable = 1;
            prop_insert_ordered(args, vp);
        }
    }
    return args;
}
static Obj *get_generator_proto(VM *vm);
static Obj *get_generator_function_proto(VM *vm) {
    if (!vm) return NULL;
    if (!vm->generator_function_proto) {
        Obj *gp = get_generator_proto(vm);
        Obj *gfp = obj_new(OBJ_OBJECT); gfp->proto = vm->function_proto;
        Obj *gfc = obj_new(OBJ_NATIVE); gfc->native_id = B_GEN_FUNCTION_CTOR; gfc->name = xstrdup("GeneratorFunction"); function_define_meta(gfc, "GeneratorFunction", 1); gfc->proto = vm->function_proto;
        obj_set(gfp, "constructor", v_obj(gfc)); { Prop *p = obj_find_prop(gfp, "constructor"); if (p) { p->writable = 1; p->enumerable = 0; p->configurable = 1; } }
        obj_set(gfp, "prototype", v_obj(gp)); { Prop *p = obj_find_prop(gfp, "prototype"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 0; } }
        obj_set(gfp, "Symbol.\037toStringTag", v_str("GeneratorFunction")); { Prop *p = obj_find_prop(gfp, "Symbol.\037toStringTag"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 1; } }
        obj_set(gfc, "prototype", v_obj(gfp)); { Prop *p = obj_find_prop(gfc, "prototype"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 0; } }
        vm->generator_function_proto = gfp; vm->generator_function_ctor = gfc;
    }
    return vm->generator_function_proto;
}
static Obj *get_async_function_proto(VM *vm) {
    if (!vm) return NULL;
    if (!vm->async_function_proto) {
        Obj *afp = obj_new(OBJ_OBJECT); afp->proto = vm->function_proto;
        Obj *afc = obj_new(OBJ_NATIVE); afc->native_id = B_ASYNC_FUNCTION_CTOR; afc->name = xstrdup("AsyncFunction"); function_define_meta(afc, "AsyncFunction", 1); afc->proto = vm->function_proto;
        obj_set(afp, "constructor", v_obj(afc)); { Prop *p = obj_find_prop(afp, "constructor"); if (p) { p->writable = 1; p->enumerable = 0; p->configurable = 1; } }
        obj_set(afp, "Symbol.\037toStringTag", v_str("AsyncFunction")); { Prop *p = obj_find_prop(afp, "Symbol.\037toStringTag"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 1; } }
        obj_set(afc, "prototype", v_obj(afp)); { Prop *p = obj_find_prop(afc, "prototype"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 0; } }
        vm->async_function_proto = afp; vm->async_function_ctor = afc;
    }
    return vm->async_function_proto;
}
static Obj *get_async_generator_proto(VM *vm) {
    if (!vm) return NULL;
    if (!vm->async_generator_proto) {
        Obj *agp = obj_new(OBJ_OBJECT);
        agp->proto = vm->async_iterator_proto ? vm->async_iterator_proto : vm->object_proto;
        def_native(agp, "next", B_ASYNC_GEN_NEXT);
        def_native(agp, "return", B_ASYNC_GEN_RETURN);
        def_native(agp, "throw", B_ASYNC_GEN_THROW);
        obj_set(agp, "Symbol.\037toStringTag", v_str("AsyncGenerator"));
        { Prop *tp = obj_find_prop(agp, "Symbol.\037toStringTag"); if (tp) tp->enumerable = 0; }
        vm->async_generator_proto = agp;
    }
    return vm->async_generator_proto;
}
static Obj *get_async_generator_function_proto(VM *vm) {
    if (!vm) return NULL;
    if (!vm->async_generator_function_proto) {
        Obj *agp = get_async_generator_proto(vm);
        Obj *agfp = obj_new(OBJ_OBJECT); agfp->proto = vm->function_proto;
        Obj *agfc = obj_new(OBJ_NATIVE); agfc->native_id = B_ASYNC_GEN_FUNCTION_CTOR; agfc->name = xstrdup("AsyncGeneratorFunction"); function_define_meta(agfc, "AsyncGeneratorFunction", 1); agfc->proto = agfp;
        obj_set(agfp, "constructor", v_obj(agfc)); { Prop *p = obj_find_prop(agfp, "constructor"); if (p) { p->writable = 1; p->enumerable = 0; p->configurable = 1; } }
        obj_set(agfp, "prototype", v_obj(agp)); { Prop *p = obj_find_prop(agfp, "prototype"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 0; } }
        obj_set(agfp, "Symbol.\037toStringTag", v_str("AsyncGeneratorFunction")); { Prop *p = obj_find_prop(agfp, "Symbol.\037toStringTag"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 1; } }
        obj_set(agfc, "prototype", v_obj(agfp)); { Prop *p = obj_find_prop(agfc, "prototype"); if (p) { p->writable = 0; p->enumerable = 0; p->configurable = 0; } }
        vm->async_generator_function_proto = agfp; vm->async_generator_function_ctor = agfc;
    }
    return vm->async_generator_function_proto;
}
static Obj *get_generator_proto(VM *vm) {
    if (!vm) return NULL;
    if (!vm->generator_proto) {
        Obj *gp = obj_new(OBJ_OBJECT);
        gp->proto = vm->iterator_proto ? vm->iterator_proto : vm->object_proto;
        def_native(gp, "next", B_GEN_NEXT);
        def_native(gp, "return", B_GEN_RETURN);
        def_native(gp, "throw", B_GEN_THROW);
        { Value iv = make_native_value(B_GEN_SELF, "[Symbol.iterator]"); obj_set(gp, "Symbol.\037iterator", iv); Prop *ip = obj_find_prop(gp, "Symbol.\037iterator"); if (ip) ip->enumerable = 0; }
        obj_define_data(gp, "Symbol.\037toStringTag", v_str("Generator"), 0, 0, 1);
        obj_set(gp, "@@toStringTag", v_str("Generator"));
        { Prop *legacy = obj_find_prop(gp, "@@toStringTag"); if (legacy) legacy->enumerable = 0; }
        vm->generator_proto = gp;
    }
    return vm->generator_proto;
}
static int function_node_length(Node *fn) {
    if (!fn) return 0;
    int len = 0;
    for (int i = 0; i < fn->list.len; i++) {
        Node *pr = fn->list.items[i];
        if (!pr || (pr->flags & 1) || pr->a) break;
        len++;
    }
    return len;
}
static void function_set_meta_name(Value v, const char *name) {
    if (!name || v.t != V_OBJ || !v.u.o || (v.u.o->type != OBJ_FUNC && v.u.o->type != OBJ_NATIVE)) return;
    Obj *f = v.u.o;
    Prop *np = obj_find_prop(f, "name");
    if (!np || np->accessor) return;
    if (!f->name || strcmp(f->name, name)) { free(f->name); f->name = xstrdup(name); }
    np->val = v_str(name);
}
static void function_try_infer_name(Value v, const char *name) {
    if (!name || !*name || v.t != V_OBJ || !v.u.o || v.u.o->type != OBJ_FUNC) return;
    Obj *f = v.u.o;
    if (f->is_class && f->name && f->name[0]) return;
    Prop *np = obj_find_prop(f, "name");
    if (!np || np->accessor || np->val.t != V_STR || !np->val.u.s || np->val.u.s[0]) return;
    if (f->name && f->name[0]) return;
    function_set_meta_name(v, name);
}
static void init_function_object(Obj *f) {
    VM *vm = g_vm;
    Node *n = f->fn_node;
    if (n && n->source_text && !f->source_text) f->source_text = xstrdup(n->source_text);
    {
        const char *base = f->name && f->name[0] ? f->name : (n && n->str ? n->str : "");
        char nbuf[600];
        if (n && (n->flags & (256 | 512))) {
            snprintf(nbuf, sizeof(nbuf), "%s %s", (n->flags & 256) ? "get" : "set", base);
            base = nbuf;
        }
        function_define_meta(f, base, function_node_length(n));
    }
    int is_arrow = n && (n->flags & 4);
    int is_async = n && (n->flags & 8);
    int is_generator = n && (n->flags & 16);
    int is_method = n && (n->flags & 64);
    int is_async_gen = is_async && is_generator;
    if (vm) {
        if (is_async_gen) f->proto = get_async_generator_function_proto(vm);
        else if (is_generator) f->proto = get_generator_function_proto(vm);
        else if (is_async) f->proto = get_async_function_proto(vm);
        else f->proto = vm->function_proto;
    }
    int fn_strict = (n && (n->flags & 32)) || (f->closure && f->closure->strict);
    int plain_fn = !is_arrow && !is_async && !is_generator && !is_method;
    if (plain_fn && !fn_strict) {
        /* Non-strict ordinary functions expose own null 'arguments'/'caller'
           data properties (length,name,arguments,caller,prototype). */
        obj_define_data(f, "arguments", v_null(), 0, 0, 0);
        obj_define_data(f, "caller", v_null(), 0, 0, 0);
    }
    if (!is_arrow && ((!is_async && !is_generator && !is_method) || is_generator)) {
        Obj *proto = obj_new(OBJ_OBJECT);
        proto->proto = vm ? (is_async_gen ? get_async_generator_proto(vm) : is_generator ? get_generator_proto(vm) : vm->object_proto) : NULL;
        obj_set(proto, "constructor", v_obj(f));
        { Prop *cp = obj_find_prop(proto, "constructor"); if (cp) cp->enumerable = 0; }
        obj_set(f, "prototype", v_obj(proto));
        { Prop *fp = obj_find_prop(f, "prototype"); if (fp) { fp->enumerable = 0; fp->configurable = 0; fp->writable = 1; } }
    }
}
typedef struct NameVec {
    char **items;
    int len, cap;
} NameVec;
static int namevec_has(NameVec *v, const char *name) {
    if (!v || !name) return 0;
    for (int i = 0; i < v->len; i++)
        if (v->items[i] && !strcmp(v->items[i], name)) return 1;
    return 0;
}
static void namevec_add_unique(NameVec *v, const char *name) {
    if (!v || !name || namevec_has(v, name)) return;
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->items = xrealloc(v->items, sizeof(char *) * (size_t)v->cap);
    }
    v->items[v->len++] = xstrdup(name);
}
static void namevec_free(NameVec *v) {
    if (!v) return;
    for (int i = 0; i < v->len; i++) free(v->items[i]);
    free(v->items);
    v->items = NULL; v->len = v->cap = 0;
}
static void collect_pattern_runtime_names(Node *pat, NameVec *out) {
    if (!pat) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) namevec_add_unique(out, pat->str);
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) namevec_add_unique(out, pat->str);
        if (pat->b) collect_pattern_runtime_names(pat->b, out);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++) collect_pattern_runtime_names(pat->list.items[i], out);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) collect_pattern_runtime_names(pr->a, out);
        }
    }
}
static void collect_var_runtime_names(Node *st, NameVec *out) {
    if (!st) return;
    switch (st->kind) {
    case N_VAR:
        if (st->flags == 0) {
            for (int i = 0; i < st->list.len; i++) {
                Node *d = st->list.items[i];
                if (!d) continue;
                if (d->b) collect_pattern_runtime_names(d->b, out);
                else if (d->str) namevec_add_unique(out, d->str);
            }
        }
        return;
    case N_BLOCK:
        for (int i = 0; i < st->list.len; i++) {
            Node *ch = st->list.items[i];
            if (ch && ch->kind == N_FUNC && (ch->flags & 256) && ch->str)
                namevec_add_unique(out, ch->str);
            collect_var_runtime_names(ch, out);
        }
        return;
    case N_IF:
        collect_var_runtime_names(st->b, out);
        collect_var_runtime_names(st->c, out);
        return;
    case N_WHILE:
        collect_var_runtime_names(st->b, out);
        return;
    case N_DOWHILE:
        collect_var_runtime_names(st->a, out);
        return;
    case N_FOR:
        if (st->a && st->a->kind == N_VAR) collect_var_runtime_names(st->a, out);
        collect_var_runtime_names(st->d, out);
        return;
    case N_FORIN:
    case N_FOROF:
        if ((st->flags & 7) == 1) {
            if (st->str) namevec_add_unique(out, st->str);
            else if (st->c) collect_pattern_runtime_names(st->c, out);
        }
        collect_var_runtime_names(st->b, out);
        return;
    case N_SWITCH:
        for (int i = 0; i < st->list.len; i++) {
            Node *c = st->list.items[i];
            if (!c) continue;
            for (int j = 0; j < c->list.len; j++) {
                Node *ch = c->list.items[j];
                if (ch && ch->kind == N_FUNC && (ch->flags & 256) && ch->str)
                    namevec_add_unique(out, ch->str);
                collect_var_runtime_names(ch, out);
            }
        }
        return;
    case N_TRY:
        collect_var_runtime_names(st->a, out);
        collect_var_runtime_names(st->b, out);
        collect_var_runtime_names(st->c, out);
        return;
    case N_WITH:
        collect_var_runtime_names(st->b, out);
        return;
    case N_LABEL:
        collect_var_runtime_names(st->a, out);
        return;
    default:
        return;
    }
}
static void predeclare_pattern_lexical(Env *e, Node *pat) {
    if (!e || !pat) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) env_predeclare_lexical(e, pat->str);
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) env_predeclare_lexical(e, pat->str);
        if (pat->b) predeclare_pattern_lexical(e, pat->b);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++) predeclare_pattern_lexical(e, pat->list.items[i]);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) predeclare_pattern_lexical(e, pr->a);
        }
    }
}
static void predeclare_stmt_lexical(Env *e, Node *st) {
    if (!e || !st) return;
    if (st->kind == N_VAR && st->flags >= 1 && st->flags <= 4) {
        for (int i = 0; i < st->list.len; i++) {
            Node *d = st->list.items[i];
            if (!d) continue;
            if (d->b) predeclare_pattern_lexical(e, d->b);
            else if (d->str) env_predeclare_lexical(e, d->str);
        }
    } else if (st->kind == N_CLASS && (st->flags & 1) && st->str) {
        env_predeclare_lexical(e, st->str);
    }
}
static void predeclare_list_lexical(Env *e, NodeList *list) {
    if (!e || !list) return;
    for (int i = 0; i < list->len; i++) predeclare_stmt_lexical(e, list->items[i]);
}
static void bind_pattern(VM *vm, Env *env, Node *pat, Value v, int define_mode);
static void set_lvalue(VM *vm, Env *env, Node *target, Value v);
static void predeclare_pattern_mutable(Env *e, Node *pat) {
    if (!e || !pat) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) env_predeclare_mutable(e, pat->str);
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) env_predeclare_mutable(e, pat->str);
        if (pat->b) predeclare_pattern_mutable(e, pat->b);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++) predeclare_pattern_mutable(e, pat->list.items[i]);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) predeclare_pattern_mutable(e, pr->a);
        }
    }
}
static int function_params_simple(Node *fnode) {
    if (!fnode) return 1;
    for (int i = 0; i < fnode->list.len; i++) {
        Node *pr = fnode->list.items[i];
        if (!pr || pr->kind != N_IDENT || (pr->flags & 1) || pr->a) return 0;
    }
    return 1;
}
static void predeclare_function_params(Env *e, Node *fnode) {
    if (!e || !fnode) return;
    for (int i = 0; i < fnode->list.len; i++)
        predeclare_pattern_mutable(e, fnode->list.items[i]);
}
static void copy_function_params_to_var_env(Env *dst, Env *param_env, Node *fnode) {
    if (!dst || !param_env || !fnode) return;
    NameVec vars; memset(&vars, 0, sizeof(vars));
    collect_var_runtime_names(fnode->a, &vars);
    for (int i = 0; i < vars.len; i++) {
        const char *name = vars.items[i];
        if (!name || env_find_local(dst, name)) continue;
        Binding *b = env_find_local(param_env, name);
        if (b && !b->is_tdz) env_define(dst, name, b->val);
    }
    namevec_free(&vars);
}
static void bind_function_params(VM *vm, Env *fenv, Node *fnode, int argc, Value *argv) {
    if (!fenv || !fnode) return;
    for (int i = 0; i < fnode->list.len && !vm_stopped(vm); i++) {
        Node *param = fnode->list.items[i];
        if (!param) continue;
        if (param->flags & 1) {
            Obj *rest = obj_new(OBJ_ARRAY);
            rest->proto = vm->array_proto;
            for (int j = i; j < argc; j++) array_push_raw(rest, argv[j]);
            bind_pattern(vm, fenv, param, v_obj(rest), 1);
            break;
        }
        Value pv = i < argc ? argv[i] : v_undef();
        if (param->kind == N_IDENT) {
            if (pv.t == V_UNDEF && param->a) {
                pv = eval(vm, fenv, param->a);
                if (vm_stopped(vm)) return;
                function_try_infer_name(pv, param->str);
            }
            env_define(fenv, param->str, pv);
        } else {
            bind_pattern(vm, fenv, param, pv, 1);
        }
    }
}
static void global_define_var_prop_ex(VM *vm, Obj *go, const char *name, Value val, int has_val, int is_func, int configurable) {
    if (!vm || !go || !name) return;
    Prop *p = obj_find_prop(go, name);
    if (is_func) {
        if (!p) {
            if (go->non_extensible || go->frozen) {
                char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global function '%s'", name);
                vm_throw_type(vm, msg);
                return;
            }
            obj_set(go, name, val);
            p = obj_find_prop(go, name);
            if (p) { p->accessor = 0; p->writable = 1; p->enumerable = 1; p->configurable = configurable; }
            global_env_sync_value(vm, name, val);
            return;
        }
        if (p->configurable) {
            p->accessor = 0;
            p->val = val;
            p->getter = v_undef(); p->setter = v_undef();
            p->writable = 1; p->enumerable = 1; p->configurable = configurable;
            global_env_sync_value(vm, name, val);
            return;
        }
        if (!p->accessor && p->writable) {
            p->val = val;
            global_env_sync_value(vm, name, val);
            return;
        }
        {
            char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global function '%s'", name);
            vm_throw_type(vm, msg);
        }
        return;
    }
    if (p) {
        if (has_val && !p->accessor && p->writable) {
            p->val = val;
            global_env_sync_value(vm, name, val);
        }
        return;
    }
    if (go->non_extensible || go->frozen) {
        char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global variable '%s'", name);
        vm_throw_type(vm, msg);
        return;
    }
    obj_set(go, name, has_val ? val : v_undef());
    p = obj_find_prop(go, name);
    if (p) { p->accessor = 0; p->writable = 1; p->enumerable = 1; p->configurable = configurable; }
    global_env_sync_value(vm, name, has_val ? val : v_undef());
}
static void global_define_function_prop(VM *vm, Obj *go, const char *name, Value val, int configurable) {
    global_define_var_prop_ex(vm, go, name, val, 1, 1, configurable);
}
static void mark_pattern_lexical(Env *env, Node *pat) {
    if (!env || !pat) return;
    if (pat->kind == N_DECL) {
        if (pat->str) {
            Binding *b = env_find_local(env, pat->str);
            if (b) b->is_lexical = 1;
        }
        if (pat->b) mark_pattern_lexical(env, pat->b);
        return;
    }
    if (pat->kind == N_PAT_ID || pat->kind == N_IDENT) {
        if (pat->str) {
            Binding *b = env_find_local(env, pat->str);
            if (b) b->is_lexical = 1;
        }
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++) mark_pattern_lexical(env, pat->list.items[i]);
    } else if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) mark_pattern_lexical(env, pr->a);
        }
    }
}
static void mark_pattern_const(Env *env, Node *pat) {
    if (!env || !pat) return;
    if (pat->kind == N_DECL) {
        if (pat->str) env_mark_const(env, pat->str);
        if (pat->b) mark_pattern_const(env, pat->b);
        return;
    }
    if (pat->kind == N_PAT_ID || pat->kind == N_IDENT) {
        if (pat->str) env_mark_const(env, pat->str);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++) mark_pattern_const(env, pat->list.items[i]);
    } else if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) mark_pattern_const(env, pr->a);
        }
    }
}
static void precheck_global_instantiation(VM *vm, Env *env, NodeList *list) {
    if (!vm || !env || !list) return;
    Env *vscope = env_var_scope(env);
    if (env->is_eval_root && !env->strict) {
        NameVec ev; memset(&ev, 0, sizeof(ev));
        for (int i = 0; i < list->len; i++) {
            Node *st = list->items[i];
            if (!st) continue;
            if (st->kind == N_FUNC && st->str) namevec_add_unique(&ev, st->str);
            collect_var_runtime_names(st, &ev);
        }
        for (int i = 0; i < ev.len && !vm_stopped(vm); i++) {
            const char *name = ev.items[i];
            if (!name || !strcmp(name, "this")) continue;
            for (Env *cur = env->parent; cur; cur = cur->parent) {
                Binding *b = env_find_local(cur, name);
                if (b && b->is_lexical) {
                    char msg[512]; snprintf(msg, sizeof(msg), "Identifier '%s' has already been declared", name);
                    vm_throw_named(vm, "SyntaxError", msg);
                    break;
                }
            }
        }
        namevec_free(&ev);
        if (vm_stopped(vm)) return;
    }
    if (vscope != vm->global || !vm->global_object || !vm->global) return;
    Obj *go = vm->global_object;
    int script_global = (env == vm->global);
    NameVec lex; memset(&lex, 0, sizeof(lex));
    NameVec vars; memset(&vars, 0, sizeof(vars));
    NameVec funcs; memset(&funcs, 0, sizeof(funcs));
    for (int i = 0; i < list->len && !vm_stopped(vm); i++) {
        Node *st = list->items[i];
        if (!st) continue;
        if (st->kind == N_VAR && (st->flags == 1 || st->flags == 2)) {
            for (int j = 0; j < st->list.len; j++) {
                Node *d = st->list.items[j];
                if (!d) continue;
                if (d->b) collect_pattern_runtime_names(d->b, &lex);
                else if (d->str) namevec_add_unique(&lex, d->str);
            }
        } else if (st->kind == N_CLASS && (st->flags & 1) && st->str) {
            namevec_add_unique(&lex, st->str);
        } else if (st->kind == N_FUNC && st->str) {
            namevec_add_unique(&funcs, st->str);
        }
        collect_var_runtime_names(st, &vars);
    }
    if (script_global) {
        for (int i = 0; i < lex.len && !vm_stopped(vm); i++) {
            const char *name = lex.items[i];
            if (!name || !strcmp(name, "this")) continue;
            Binding *gb = env_find_local(vm->global, name);
            if (gb && gb->is_lexical) {
                char msg[512]; snprintf(msg, sizeof(msg), "Identifier '%s' has already been declared", name);
                vm_throw_named(vm, "SyntaxError", msg);
                break;
            }
            Prop *gp = obj_find_prop(go, name);
            if (gp && !gp->configurable) {
                char msg[512]; snprintf(msg, sizeof(msg), "Identifier '%s' has already been declared", name);
                vm_throw_named(vm, "SyntaxError", msg);
                break;
            }
        }
    }
    for (int i = 0; i < vars.len && !vm_stopped(vm); i++) {
        const char *name = vars.items[i];
        if (!name || !strcmp(name, "this")) continue;
        Binding *gb = env_find_local(vm->global, name);
        if (gb && gb->is_lexical) {
            char msg[512]; snprintf(msg, sizeof(msg), "Identifier '%s' has already been declared", name);
            vm_throw_named(vm, "SyntaxError", msg);
        }
    }
    for (int i = 0; i < funcs.len && !vm_stopped(vm); i++) {
        const char *name = funcs.items[i];
        if (!name || !strcmp(name, "this")) continue;
        Binding *gb = env_find_local(vm->global, name);
        if (gb && gb->is_lexical) {
            char msg[512]; snprintf(msg, sizeof(msg), "Identifier '%s' has already been declared", name);
            vm_throw_named(vm, "SyntaxError", msg);
            break;
        }
        Prop *gp = obj_find_prop(go, name);
        if (gp) {
            if (!gp->configurable && (gp->accessor || !gp->writable)) {
                char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global function '%s'", name);
                vm_throw_type(vm, msg);
                break;
            }
        } else if (go->non_extensible || go->frozen) {
            char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global function '%s'", name);
            vm_throw_type(vm, msg);
            break;
        }
    }
    for (int i = 0; i < vars.len && !vm_stopped(vm); i++) {
        const char *name = vars.items[i];
        if (!name || !strcmp(name, "this")) continue;
        if (!obj_find_prop(go, name) && (go->non_extensible || go->frozen)) {
            char msg[512]; snprintf(msg, sizeof(msg), "Cannot declare global variable '%s'", name);
            vm_throw_type(vm, msg);
            break;
        }
    }
    namevec_free(&lex); namevec_free(&vars); namevec_free(&funcs);
}
static Env *function_decl_target_env(Env *env) {
    if (env && env->is_eval_root && !env->strict) return env_var_scope(env);
    return env;
}
static void hoist_decls(VM *vm, Env *env, NodeList *list) {
    Env *vscope = env_var_scope(env);
    Env *ftarget = function_decl_target_env(env);
    int at_global_prog = (vm->global_object && ftarget == vm->global &&
                          (env == vm->global || env->is_eval_root));
    int eval_del = env->eval_var_deletable;
    for (int i = 0; i < list->len; i++) {
        Node *st = list->items[i];
        if (st->kind == N_FUNC && st->str) {
            Obj *f = obj_new(OBJ_FUNC);
            f->fn_node = st;
            f->closure = env;
            f->name = xstrdup(st->str);
            init_function_object(f);
            if (at_global_prog)
                global_define_function_prop(vm, vm->global_object, st->str, v_obj(f), eval_del);
            else env_define(ftarget, st->str, v_obj(f));
        }
    }
    NameVec vars; memset(&vars, 0, sizeof(vars));
    for (int i = 0; i < list->len; i++) collect_var_runtime_names(list->items[i], &vars);
    for (int i = 0; i < vars.len && !vm_stopped(vm); i++) {
        const char *vn = vars.items[i];
        if (!vn) continue;
        if (vscope == vm->global && vm->global_object)
            global_define_var_prop_ex(vm, vm->global_object, vn, v_undef(), 0, 0, eval_del);
        else if (!env_find_local(vscope, vn)) env_define(vscope, vn, v_undef());
    }
    namevec_free(&vars);
}

static Value make_function(Node *n, Env *env) {
    Obj *f = obj_new(OBJ_FUNC);
    f->fn_node = n;
    f->closure = env;
    f->name = n->str ? xstrdup(n->str) : xstrdup("");
    init_function_object(f);
    return v_obj(f);
}

static Value gen_await_value(VM *vm, Value v);
static int iter_open(VM *vm, Value iterable, Value *out) {
    if (iterable.t == V_UNDEF || iterable.t == V_NULL) {
        vm_throw_type(vm, "value is not iterable");
        return 0;
    }
    Value itf = get_property(vm, iterable, "Symbol.\037iterator");
    if (vm_stopped(vm)) return 0;
    if (!value_is_callable(itf)) {
        vm_throw_type(vm, "value is not iterable");
        return 0;
    }
    Value it = call_value(vm, itf, iterable, 0, NULL);
    if (vm_stopped(vm)) return 0;
    if (it.t != V_OBJ) {
        vm_throw_type(vm, "iterator must be an object");
        return 0;
    }
    *out = it;
    return 1;
}
static int iter_next_value(VM *vm, Value iter, Value *value, int *done) {
    Value nf = get_property(vm, iter, "next");
    if (vm_stopped(vm)) return 0;
    if (!value_is_callable(nf)) {
        vm_throw_type(vm, "iterator next is not a function");
        return 0;
    }
    Value step = call_value(vm, nf, iter, 0, NULL);
    if (vm_stopped(vm)) return 0;
    if (step.t != V_OBJ) {
        vm_throw_type(vm, "iterator result is not an object");
        return 0;
    }
    Value dv = get_property(vm, step, "done");
    if (vm_stopped(vm)) return 0;
    *done = value_to_bool(dv);
    if (*done) {
        *value = v_undef();
        return 1;
    }
    *value = get_property(vm, step, "value");
    return !vm_stopped(vm);
}
/* Invoke a cached iterator next method (GetIteratorFromMethod reads "next"
 * once before the first IteratorStep). */
static int iter_next_with_method(VM *vm, Value iter, Value nf, Value *value, int *done) {
    if (!value_is_callable(nf)) {
        vm_throw_type(vm, "iterator next is not a function");
        return 0;
    }
    Value step = call_value(vm, nf, iter, 0, NULL);
    if (vm_stopped(vm)) return 0;
    if (step.t != V_OBJ) {
        vm_throw_type(vm, "iterator result is not an object");
        return 0;
    }
    Value dv = get_property(vm, step, "done");
    if (vm_stopped(vm)) return 0;
    *done = value_to_bool(dv);
    if (*done) {
        *value = v_undef();
        return 1;
    }
    *value = get_property(vm, step, "value");
    return !vm_stopped(vm);
}
static int iter_open_async(VM *vm, Value iterable, Value *out) {
    if (iterable.t == V_UNDEF || iterable.t == V_NULL) {
        vm_throw_type(vm, "value is not async iterable");
        return 0;
    }
    Value aif = get_property(vm, iterable, "Symbol.\037asyncIterator");
    if (vm_stopped(vm)) return 0;
    if (aif.t != V_UNDEF && aif.t != V_NULL) {
        if (!value_is_callable(aif)) {
            vm_throw_type(vm, "value is not async iterable");
            return 0;
        }
        Value it = call_value(vm, aif, iterable, 0, NULL);
        if (vm_stopped(vm)) return 0;
        if (it.t != V_OBJ) {
            vm_throw_type(vm, "async iterator must be an object");
            return 0;
        }
        *out = it;
        return 1;
    }
    return iter_open(vm, iterable, out);
}
static int iter_next_async_value(VM *vm, Value iter, Value *value, int *done) {
    Value nf = get_property(vm, iter, "next");
    if (vm_stopped(vm)) return 0;
    if (!value_is_callable(nf)) {
        vm_throw_type(vm, "iterator next is not a function");
        return 0;
    }
    Value step = call_value(vm, nf, iter, 0, NULL);
    if (vm_stopped(vm)) return 0;
    if (vm->throwing) return 0;
    step = gen_await_value(vm, step);
    if (vm_stopped(vm) || vm->throwing) return 0;
    if (step.t != V_OBJ) {
        vm_throw_type(vm, "iterator result is not an object");
        return 0;
    }
    Value dv = get_property(vm, step, "done");
    if (vm_stopped(vm)) return 0;
    *done = value_to_bool(dv);
    if (*done) {
        *value = v_undef();
        return 1;
    }
    Value val = get_property(vm, step, "value");
    if (vm_stopped(vm)) return 0;
    val = gen_await_value(vm, val);
    if (vm_stopped(vm) || vm->throwing) return 0;
    *value = val;
    return 1;
}
static void iter_close_async(VM *vm, Value iter, int preserve_throw) {
    if (iter.t != V_OBJ) return;
    int had_throw = vm->throwing;
    Value saved = vm->thrown;
    if (preserve_throw && had_throw) {
        vm->throwing = 0;
        vm->thrown = v_undef();
    }
    Value rf = get_property(vm, iter, "return");
    if (!vm_stopped(vm) && rf.t != V_UNDEF && rf.t != V_NULL) {
        if (value_is_callable(rf)) {
            Value rr = call_value(vm, rf, iter, 0, NULL);
            if (!vm_stopped(vm) && !vm->throwing) rr = gen_await_value(vm, rr);
            if (!vm_stopped(vm) && !vm->throwing && rr.t != V_OBJ)
                vm_throw_type(vm, "iterator return result is not an object");
        } else {
            vm_throw_type(vm, "iterator return is not a function");
        }
    }
    if (preserve_throw && had_throw) {
        vm->throwing = 1;
        vm->thrown = saved;
    }
}
static void iter_close(VM *vm, Value iter, int preserve_throw) {
    if (iter.t != V_OBJ) return;
    int had_throw = vm->throwing;
    Value saved = vm->thrown;
    if (preserve_throw && had_throw) {
        vm->throwing = 0;
        vm->thrown = v_undef();
    }
    Value rf = get_property(vm, iter, "return");
    if (!vm_stopped(vm) && rf.t != V_UNDEF && rf.t != V_NULL) {
        if (value_is_callable(rf)) {
            Value rr = call_value(vm, rf, iter, 0, NULL);
            if (!vm_stopped(vm) && rr.t != V_OBJ)
                vm_throw_type(vm, "iterator return result is not an object");
        } else {
            vm_throw_type(vm, "iterator return is not a function");
        }
    }
    if (preserve_throw && had_throw) {
        vm->throwing = 1;
        vm->thrown = saved;
    }
}
static void bind_pattern(VM *vm, Env *env, Node *pat, Value v, int define_mode) {
    if (!pat || vm_stopped(vm)) return;
    if (v.t == V_UNDEF && pat->a) v = eval(vm, env, pat->a);
    if (vm_stopped(vm)) return;
    if (pat->kind == N_PAT_ID || pat->kind == N_IDENT) {
        if (pat->str) {
            if (define_mode) env_define(env, pat->str, v);
            else env_set(env, pat->str, v);
        }
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        Value iter;
        if (!iter_open(vm, v, &iter)) return;
        int iter_done = 0;
        for (int i = 0; i < pat->list.len && !vm_stopped(vm); i++) {
            Node *el = pat->list.items[i];
            if (el->flags & 1) {
                Obj *rest = obj_new(OBJ_ARRAY);
                rest->proto = vm->array_proto;
                while (!iter_done && !vm_stopped(vm)) {
                    Value x; int d = 0;
                    if (!iter_next_value(vm, iter, &x, &d)) { iter_close(vm, iter, 1); return; }
                    if (d) { iter_done = 1; break; }
                    array_push_raw(rest, x);
                }
                if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
                bind_pattern(vm, env, el, v_obj(rest), define_mode);
                if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
                break;
            }
            Value item = v_undef();
            if (!iter_done) {
                Value x; int d = 0;
                if (!iter_next_value(vm, iter, &x, &d)) { iter_close(vm, iter, 1); return; }
                if (d) iter_done = 1;
                else item = x;
            }
            bind_pattern(vm, env, el, item, define_mode);
            if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
        }
        if (!iter_done) iter_close(vm, iter, 0);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        if (v.t == V_UNDEF || v.t == V_NULL) { vm_throw_type(vm, "cannot destructure null or undefined"); return; }
        Obj *excluded = obj_new(OBJ_ARRAY);
        for (int i = 0; i < pat->list.len && !vm_stopped(vm); i++) {
            Node *prop = pat->list.items[i];
            if (prop->flags & 1) {
                Obj *rest = obj_new(OBJ_OBJECT);
                if (g_vm) rest->proto = g_vm->object_proto;
                copy_data_properties(vm, rest, v, excluded);
                bind_pattern(vm, env, prop->a, v_obj(rest), define_mode);
                break;
            }
            char *owned_key = NULL;
            const char *pk = prop->str ? prop->str : "";
            if (prop->flags & 16) {
                Value kv = eval(vm, env, prop->b);
                if (vm_stopped(vm)) return;
                owned_key = value_to_property_key(vm, kv);
                pk = owned_key;
            }
            array_push_raw(excluded, v_str(pk));
            Value got = get_property(vm, v, pk);
            if (vm_stopped(vm)) { if (owned_key) free(owned_key); return; }
            function_try_infer_name(got, pk);
            if (owned_key) free(owned_key);
            bind_pattern(vm, env, prop->a, got, define_mode);
        }
        return;
    }
}

static int using_get_method(VM *vm, Value v, int is_async, Value *out_method);
static void using_push(VM *vm, Env *e, Value val, Value method, int is_async);
static Env *loop_bind(Env *env, Node *n, Value item) {
    int kind = (n->flags & 7) ? (n->flags & 7) - 1 : -1;
    Env *iter_env = env;
    VM *vm = g_vm;
    if (kind >= 1 && kind <= 4) iter_env = env_new(env);
    if (kind == 0) {
        /* var loop targets resolve through enclosing with/catch bindings;
         * the var declaration itself was already hoisted. */
        if (n->c) bind_pattern(vm, env, n->c, item, 0);
        else if (n->str) env_set(env, n->str, item);
        return env;
    }
    if (kind < 0 && n->d) {
        /* Non-declaration loop target: member expression or assignment pattern. */
        set_lvalue(vm, env, n->d, item);
        return env;
    }
    if (n->c) bind_pattern(vm, iter_env, n->c, item, 1);
    else if (kind == 2) env_define_const(iter_env, n->str, item);
    else if (kind == 3 || kind == 4) {
        Value method = v_undef();
        if (!using_get_method(vm, item, kind == 4, &method)) return iter_env;
        env_define_const(iter_env, n->str, item);
        if (item.t == V_OBJ) using_push(vm, iter_env, item, method, kind == 4);
    }
    else if (kind == 1) env_define(iter_env, n->str, item);
    else env_set(iter_env, n->str, item);
    return iter_env;
}

static PrivSlot *priv_find_slot(Obj *o, const char *key) {
    if (!o || !key) return NULL;
    for (PrivSlot *s = o->priv_slots; s; s = s->next)
        if (s->key && !strcmp(s->key, key)) return s;
    return NULL;
}
static PrivSlot *priv_ensure_slot(Obj *o, const char *key) {
    PrivSlot *s = priv_find_slot(o, key);
    if (s) return s;
    s = xmalloc(sizeof(PrivSlot));
    memset(s, 0, sizeof(*s));
    s->key = xstrdup(key);
    s->val = v_undef(); s->getter = v_undef(); s->setter = v_undef();
    s->writable = 1;
    s->next = o->priv_slots;
    o->priv_slots = s;
    return s;
}
static void priv_define_data(Obj *o, const char *key, Value v, int writable) {
    if (!o || !key) return;
    PrivSlot *s = priv_ensure_slot(o, key);
    s->accessor = 0; s->val = v; s->getter = v_undef(); s->setter = v_undef(); s->writable = writable;
}
static void priv_define_accessor(Obj *o, const char *key, Value getter, Value setter) {
    if (!o || !key) return;
    PrivSlot *s = priv_ensure_slot(o, key);
    if (!s->accessor) {
        s->accessor = 1; s->val = v_undef();
        s->getter = v_undef(); s->setter = v_undef(); s->writable = 0;
    }
    if (getter.t != V_UNDEF) s->getter = getter;
    if (setter.t != V_UNDEF) s->setter = setter;
}
static const char *priv_resolve(VM *vm, Env *env, const char *raw) {
    if (!raw || raw[0] != '#') return NULL;
    size_t n = strlen(raw) + 8;
    char *kb = xmalloc(n);
    snprintf(kb, n, "@priv:%s", raw);
    Binding *b = env_find(env, kb);
    free(kb);
    if (!b || b->val.t != V_STR || !b->val.u.s) {
        vm_throw_named(vm, "SyntaxError", "Private field must be declared in an enclosing class");
        return NULL;
    }
    return b->val.u.s;
}
static Value priv_get_value(VM *vm, Value base, Env *env, const char *raw) {
    const char *key = priv_resolve(vm, env, raw);
    if (!key || vm_stopped(vm)) return v_undef();
    if (base.t != V_OBJ || !base.u.o) {
        vm_throw_type(vm, "Cannot read private member from an object whose class did not declare it");
        return v_undef();
    }
    PrivSlot *s = priv_find_slot(base.u.o, key);
    if (!s) {
        vm_throw_type(vm, "Cannot read private member from an object whose class did not declare it");
        return v_undef();
    }
    if (s->accessor) {
        if (s->getter.t == V_UNDEF) { vm_throw_type(vm, "Private accessor was defined without a getter"); return v_undef(); }
        return call_value(vm, s->getter, base, 0, NULL);
    }
    return s->val;
}
static void priv_set_value(VM *vm, Value base, Env *env, const char *raw, Value v) {
    const char *key = priv_resolve(vm, env, raw);
    if (!key || vm_stopped(vm)) return;
    if (base.t != V_OBJ || !base.u.o) {
        vm_throw_type(vm, "Cannot write private member to an object whose class did not declare it");
        return;
    }
    PrivSlot *s = priv_find_slot(base.u.o, key);
    if (!s) {
        vm_throw_type(vm, "Cannot write private member to an object whose class did not declare it");
        return;
    }
    if (s->accessor) {
        if (s->setter.t == V_UNDEF) { vm_throw_type(vm, "Private accessor was defined without a setter"); return; }
        Value av = v;
        call_value(vm, s->setter, base, 1, &av);
        return;
    }
    if (!s->writable) { vm_throw_type(vm, "Private method is not writable"); return; }
    s->val = v;
}
static int priv_in_value(VM *vm, Env *env, const char *raw, Value rhs) {
    if (rhs.t != V_OBJ || !rhs.u.o) {
        vm_throw_type(vm, "Cannot use 'in' operator to search for private field in non-object");
        return 0;
    }
    const char *key = priv_resolve(vm, env, raw);
    if (!key) return 0;
    return priv_find_slot(rhs.u.o, key) != NULL;
}
static void set_lvalue(VM *vm, Env *env, Node *target, Value v);
static void assign_destructure(VM *vm, Env *env, Node *target, Value v) {
    if (!target || vm_stopped(vm)) return;
    if (target->kind == N_ASSIGN) {
        if (v.t == V_UNDEF) v = eval(vm, env, target->b);
        set_lvalue(vm, env, target->a, v);
        return;
    }
    if (target->kind == N_ARRAY) {
        Value iter;
        if (!iter_open(vm, v, &iter)) return;
        int iter_done = 0;
        for (int i = 0; i < target->list.len && !vm_stopped(vm); i++) {
            Node *el = target->list.items[i];
            if (el->kind == N_UNDEF) {
                if (!iter_done) {
                    Value x; int d = 0;
                    if (!iter_next_value(vm, iter, &x, &d)) { iter_close(vm, iter, 1); return; }
                    if (d) iter_done = 1;
                }
                continue;
            }
            if (el->kind == N_SPREAD) {
                Obj *rest = obj_new(OBJ_ARRAY);
                rest->proto = vm->array_proto;
                while (!iter_done && !vm_stopped(vm)) {
                    Value x; int d = 0;
                    if (!iter_next_value(vm, iter, &x, &d)) { iter_close(vm, iter, 1); return; }
                    if (d) { iter_done = 1; break; }
                    array_push_raw(rest, x);
                }
                if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
                set_lvalue(vm, env, el->a, v_obj(rest));
                if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
                break;
            }
            Value item = v_undef();
            if (!iter_done) {
                Value x; int d = 0;
                if (!iter_next_value(vm, iter, &x, &d)) { iter_close(vm, iter, 1); return; }
                if (d) iter_done = 1;
                else item = x;
            }
            if (el->kind == N_ARRAY || el->kind == N_OBJECT || el->kind == N_ASSIGN) assign_destructure(vm, env, el, item);
            else set_lvalue(vm, env, el, item);
            if (vm_stopped(vm)) { iter_close(vm, iter, 1); return; }
        }
        if (!iter_done) iter_close(vm, iter, 0);
        return;
    }
    if (target->kind == N_OBJECT) {
        if (v.t == V_UNDEF || v.t == V_NULL) { vm_throw_type(vm, "cannot destructure null or undefined"); return; }
        Obj *excluded = obj_new(OBJ_ARRAY);
        for (int i = 0; i < target->list.len && !vm_stopped(vm); i++) {
            Node *pr = target->list.items[i];
            if (pr->kind != N_PROP) continue;
            if (pr->flags & 2) {
                Obj *rest = obj_new(OBJ_OBJECT);
                if (g_vm) rest->proto = g_vm->object_proto;
                copy_data_properties(vm, rest, v, excluded);
                set_lvalue(vm, env, pr->a, v_obj(rest)); continue;
            }
            char *owned_key = NULL;
            const char *pk = pr->str ? pr->str : "";
            if (pr->flags & 16) {
                Value kv = eval(vm, env, pr->b);
                if (vm_stopped(vm)) return;
                owned_key = value_to_property_key(vm, kv);
                pk = owned_key;
            }
            array_push_raw(excluded, v_str(pk));
            Value pv = get_property(vm, v, pk);
            if (owned_key) free(owned_key);
            Node *tgt = pr->a;
            if (tgt && tgt->kind == N_ASSIGN) { if (pv.t == V_UNDEF) pv = eval(vm, env, tgt->b); tgt = tgt->a; }
            if (tgt && (tgt->kind == N_ARRAY || tgt->kind == N_OBJECT)) assign_destructure(vm, env, tgt, pv);
            else if (tgt) set_lvalue(vm, env, tgt, pv);
        }
        return;
    }
    set_lvalue(vm, env, target, v);
}
static void strict_assign_member(VM *vm, Env *env, Value base, const char *key, Value v, Value receiver) {
    if (vm_stopped(vm)) return;
    int ok = set_property_receiver(vm, base, key, v, receiver);
    if (!ok && !vm_stopped(vm) && env && env->strict)
        vm_throw_type(vm, "cannot assign to read only property in strict mode");
}
typedef struct LValueRef {
    int kind; /* 0 = identifier, 1 = named member, 2 = computed member, 3 = private member */
    Env *env;
    const char *name;
    Value base;
    char *owned_key;
    int resolved;
} LValueRef;

static void lvalue_release(LValueRef *r) {
    if (r && r->owned_key) { free(r->owned_key); r->owned_key = NULL; }
}

static int eval_lvalue_ref(VM *vm, Env *env, Node *target, LValueRef *r) {
    memset(r, 0, sizeof(*r));
    r->env = env;
    if (target->kind == N_IDENT) {
        r->kind = 0;
        r->name = target->str;
        r->resolved = env_has_binding(env, target->str);
        return 1;
    }
    if (target->kind == N_MEMBER) {
        Value base = eval(vm, env, target->a);
        if (vm_stopped(vm)) return 0;
        r->base = base;
        r->name = target->str;
        r->kind = (target->str && target->str[0] == '#') ? 3 : 1;
        return 1;
    }
    if (target->kind == N_INDEX) {
        Value base = eval(vm, env, target->a);
        if (vm_stopped(vm)) return 0;
        Value idx = eval(vm, env, target->b);
        if (vm_stopped(vm)) return 0;
        r->base = base;
        r->owned_key = value_to_property_key(vm, idx);
        if (vm_stopped(vm)) { lvalue_release(r); return 0; }
        r->name = r->owned_key;
        r->kind = 2;
        return 1;
    }
    vm_error(vm, "invalid assignment target");
    return 0;
}

static Value lvalue_get(VM *vm, Env *env, LValueRef *r) {
    if (r->kind == 0) return env_get_checked(env, r->name, 0);
    if (r->kind == 3) return priv_get_value(vm, r->base, env, r->name);
    if (is_super_base(r->base))
        {
        Value recv = env_get_this_checked(vm, env);
        if (vm_stopped(vm)) return v_undef();
        return get_property_receiver(vm, r->base, r->name, recv);
    }
    return get_property(vm, r->base, r->name);
}

static void lvalue_put(VM *vm, Env *env, LValueRef *r, Value v) {
    if (r->kind == 0) {
        if (env && env->strict && !r->resolved) {
            vm_throw_named(vm, "ReferenceError", "assignment to undeclared variable in strict mode");
            return;
        }
        env_set(env, r->name, v);
        return;
    }
    if (r->kind == 3) {
        priv_set_value(vm, r->base, env, r->name, v);
        return;
    }
    Value recv = is_super_base(r->base) ? env_get_this_checked(vm, env) : r->base;
    if (vm_stopped(vm)) return;
    strict_assign_member(vm, env, r->base, r->name, v, recv);
}

static void set_lvalue(VM *vm, Env *env, Node *target, Value v) {
    if (target->kind == N_ARRAY || target->kind == N_OBJECT) { assign_destructure(vm, env, target, v); return; }
    if (target->kind == N_IDENT) {
        if (env && env->strict && !env_has_binding(env, target->str)) {
            vm_throw_named(vm, "ReferenceError", "assignment to undeclared variable in strict mode");
            return;
        }
        env_set(env, target->str, v);
        return;
    }
    if (target->kind == N_MEMBER) {
        Value base = eval(vm, env, target->a);
        if (!vm_stopped(vm)) {
            if (target->str && target->str[0] == '#') { priv_set_value(vm, base, env, target->str, v); return; }
            Value recv = is_super_base(base) ? env_get_this_checked(vm, env) : base;
            if (vm_stopped(vm)) return;
            strict_assign_member(vm, env, base, target->str, v, recv);
        }
        return;
    }
    if (target->kind == N_INDEX) {
        Value base = eval(vm, env, target->a);
        Value idx = eval(vm, env, target->b);
        if (!vm_stopped(vm)) {
            char *k = value_to_property_key(vm, idx);
            Value recv = is_super_base(base) ? env_get_this_checked(vm, env) : base;
            if (vm_stopped(vm)) { free(k); return; }
            strict_assign_member(vm, env, base, k, v, recv);
            free(k);
        }
        return;
    }
    vm_error(vm, "invalid assignment target");
}

static void spread_values(VM *vm, Obj *a, Value v) {
    Value iter;
    int hm = gc_handle_count;
    gc_push_handle(v_obj(a));
    gc_push_handle(v);
    if (!iter_open(vm, v, &iter)) { gc_pop_handles(hm); return; }
    gc_push_handle(iter);
    for (;;) {
        Value x; int done = 0;
        if (!iter_next_value(vm, iter, &x, &done)) { gc_pop_handles(hm); return; }
        if (done) break;
        array_push_raw(a, x);
    }
    gc_pop_handles(hm);
}
static void apply_class_fields(VM *vm, Obj *ctor, Value inst) {
    if (!ctor || inst.t != V_OBJ) return;
    Value fl = obj_get(ctor, "__class_fields");
    if (fl.t != V_OBJ || fl.u.o->type != OBJ_ARRAY) return;
    for (int i = 0; i < fl.u.o->len && !vm_stopped(vm); i++) {
        Value pair = fl.u.o->items[i];
        if (pair.t != V_OBJ || pair.u.o->type != OBJ_ARRAY || pair.u.o->len < 3) continue;
        Value kv0 = pair.u.o->items[0];
        Value kv1 = pair.u.o->items[1];
        Value fnv = pair.u.o->items[2];
        const char *kind = (kv0.t == V_STR && kv0.u.s) ? kv0.u.s : "";
        const char *key = (kv1.t == V_STR && kv1.u.s) ? kv1.u.s : "";
        if (!strcmp(kind, "pm")) { priv_define_data(inst.u.o, key, fnv, 0); continue; }
        if (!strcmp(kind, "pg")) { priv_define_accessor(inst.u.o, key, fnv, v_undef()); continue; }
        if (!strcmp(kind, "ps")) { priv_define_accessor(inst.u.o, key, v_undef(), fnv); continue; }
        Value fv = call_value(vm, fnv, inst, 0, NULL);
        if (vm_stopped(vm)) return;
        if (!strcmp(kind, "pf")) priv_define_data(inst.u.o, key, fv, 1);
        else copy_define_data(inst.u.o, key, fv);
    }
}
static void eval_args_release(Value *argv, int hmark) { free(argv); gc_pop_handles(hmark); }
static Value *eval_args(VM *vm, Env *env, NodeList *list, int *out_argc, int *out_hmark) {
    Value *argv = NULL;
    int argc = 0, cap = 0;
    int hmark = gc_handle_count;
    for (int i = 0; i < list->len && !vm_stopped(vm); i++) {
        Node *item = list->items[i];
        if (item->kind == N_SPREAD) {
            Value v = eval(vm, env, item->a);
            if (vm_stopped(vm)) break;
            Obj *tmp = obj_new(OBJ_ARRAY);
            spread_values(vm, tmp, v);
            for (int j = 0; j < tmp->len; j++) {
                if (argc == cap) { cap = cap ? cap * 2 : 4; argv = xrealloc(argv, sizeof(Value) * (size_t)cap); }
                argv[argc] = tmp->items[j];
                gc_push_handle(argv[argc]);
                argc++;
            }
        } else {
            Value v = eval(vm, env, item);
            if (vm_stopped(vm)) break;
            if (argc == cap) { cap = cap ? cap * 2 : 4; argv = xrealloc(argv, sizeof(Value) * (size_t)cap); }
            argv[argc] = v;
            gc_push_handle(v);
            argc++;
        }
    }
    *out_hmark = hmark;
    if (vm_stopped(vm)) { free(argv); gc_pop_handles(hmark); *out_argc = 0; return NULL; }
    *out_argc = argc;
    return argv ? argv : xmalloc(sizeof(Value));
}

static Value tagged_template_object(VM *vm, Node *n) {
    Value holder = env_get(vm->global, "__tagged_templates");
    if (holder.t != V_OBJ || holder.u.o->type != OBJ_ARRAY) {
        holder = v_obj(obj_new(OBJ_ARRAY));
        env_define(vm->global, "__tagged_templates", holder);
    }
    Obj *sites = holder.u.o;
    while (sites->len < n->tag_id) array_push_raw(sites, v_undef());
    int idx = n->tag_id - 1;
    if (idx >= 0 && idx < sites->len && sites->items[idx].t == V_OBJ) return sites->items[idx];
    Obj *cooked = obj_new(OBJ_ARRAY);
    Obj *raw = obj_new(OBJ_ARRAY);
    Node *tpl = n->b;
    int seg = 0;
    if (tpl) {
        for (int i = 0; i < tpl->list.len; i += 2) {
            Node *sn = tpl->list.items[i];
            if (sn && sn->kind == N_STR && sn->flags == 3) array_push_raw(cooked, v_undef());
            else {
                const char *cs = (sn && sn->kind == N_STR && sn->str) ? sn->str : "";
                array_push_raw(cooked, v_str(cs));
            }
            Node *rs = seg < n->raw.len ? n->raw.items[seg] : NULL;
            const char *rsrc = (rs && rs->str) ? rs->str : "";
            array_push_raw(raw, v_str(rsrc));
            seg++;
        }
    }
    obj_set(cooked, "raw", v_obj(raw));
    Prop *rp = obj_find_prop(cooked, "raw");
    if (rp) { rp->enumerable = 0; rp->writable = 0; rp->configurable = 0; }
    object_ordinary_integrity_apply(vm, raw, 1);
    object_ordinary_integrity_apply(vm, cooked, 1);
    Value tv = v_obj(cooked);
    if (idx >= 0 && idx < sites->len) sites->items[idx] = tv;
    else array_push_raw(sites, tv);
    return tv;
}

static Value eval_tagged_template(VM *vm, Env *env, Node *n) {
    Value fn, thisv = v_undef();
    Node *callee = n->a;
    if (callee->kind == N_MEMBER) {
        Value base = eval(vm, env, callee->a);
        if (vm_stopped(vm)) return v_undef();
        if (is_super_base(base)) { thisv = env_get_this_checked(vm, env); if (vm_stopped(vm)) return v_undef(); }
        else thisv = base;
        if (callee->str && callee->str[0] == '#') fn = priv_get_value(vm, base, env, callee->str);
        else if (is_super_base(base)) fn = get_property_receiver(vm, base, callee->str, thisv);
        else fn = get_property(vm, base, callee->str);
    } else if (callee->kind == N_INDEX) {
        Value base = eval(vm, env, callee->a);
        Value idxv = eval(vm, env, callee->b);
        if (vm_stopped(vm)) return v_undef();
        char *k = value_to_property_key(vm, idxv);
        if (is_super_base(base)) { thisv = env_get_this_checked(vm, env); if (vm_stopped(vm)) return v_undef(); }
        else thisv = base;
        if (is_super_base(base)) fn = get_property_receiver(vm, base, k, thisv);
        else fn = get_property(vm, base, k);
        free(k);
    } else {
        fn = eval(vm, env, callee);
        if (vm_stopped(vm)) return v_undef();
        if (callee->kind == N_IDENT && callee->str) {
            Obj *wb = env_with_binding(env, callee->str);
            if (wb) thisv = v_obj(wb);
        }
    }
    if (vm_stopped(vm)) return v_undef();
    Value tmpl = tagged_template_object(vm, n);
    if (vm_stopped(vm)) return v_undef();
    Node *tpl = n->b;
    int argc = 0, cap = 0;
    Value *argv = NULL;
    int hmark = gc_handle_count;
    cap = 4; argv = xmalloc(sizeof(Value) * (size_t)cap);
    argv[argc++] = tmpl;
    gc_push_handle(tmpl);
    if (tpl) {
        for (int i = 1; i < tpl->list.len; i += 2) {
            Value av = eval(vm, env, tpl->list.items[i]);
            if (vm_stopped(vm)) { free(argv); gc_pop_handles(hmark); return v_undef(); }
            if (argc == cap) { cap *= 2; argv = xrealloc(argv, sizeof(Value) * (size_t)cap); }
            argv[argc++] = av;
            gc_push_handle(av);
        }
    }
    Value r = call_value(vm, fn, thisv, argc, argv);
    free(argv);
    gc_pop_handles(hmark);
    return r;
}

static Value eval_call(VM *vm, Env *env, Node *n) {
    Value fn, thisv = v_undef();
    Node *callee = n->a;
    if (callee->kind == N_MEMBER) {
        Value base = eval(vm, env, callee->a);
        if (vm_stopped(vm)) return v_undef();
        if (is_super_base(base)) { thisv = env_get_this_checked(vm, env); if (vm_stopped(vm)) return v_undef(); }
        else thisv = base;
        if ((callee->flags & 2) && (base.t == V_UNDEF || base.t == V_NULL)) fn = v_undef();
        else if (callee->str && callee->str[0] == '#') fn = priv_get_value(vm, base, env, callee->str);
        else if (is_super_base(base)) fn = get_property_receiver(vm, base, callee->str, thisv);
        else fn = get_property(vm, base, callee->str);
    } else if (callee->kind == N_INDEX) {
        Value base = eval(vm, env, callee->a);
        Value idx = eval(vm, env, callee->b);
        if (vm_stopped(vm)) return v_undef();
        char *k = value_to_property_key(vm, idx);
        if (is_super_base(base)) { thisv = env_get_this_checked(vm, env); if (vm_stopped(vm)) return v_undef(); }
        else thisv = base;
        if ((callee->flags & 2) && (base.t == V_UNDEF || base.t == V_NULL)) fn = v_undef();
        else if (is_super_base(base)) fn = get_property_receiver(vm, base, k, thisv);
        else fn = get_property(vm, base, k);
        free(k);
    } else {
        fn = eval(vm, env, callee);
        if (callee->kind == N_IDENT && !strcmp(callee->str, "super"))
            thisv = env_get(env, "this");
        else if (callee->kind == N_IDENT && callee->str) {
            Obj *wb = env_with_binding(env, callee->str);
            if (wb) thisv = v_obj(wb);
        }
    }
    if (vm_stopped(vm)) return v_undef();
    if ((n->flags & 2) && (fn.t == V_UNDEF || fn.t == V_NULL)) return v_undef();
    int argc = 0, hmark = -1;
    Value *argv = eval_args(vm, env, &n->list, &argc, &hmark);
    if (vm_stopped(vm)) { eval_args_release(argv, hmark); return v_undef(); }
    if (callee->kind == N_IDENT && callee->str && !strcmp(callee->str, "super")) {
        Obj *so = (fn.t == V_OBJ && fn.u.o && fn.u.o->type == OBJ_NATIVE && fn.u.o->native_id == B_SUPER) ? fn.u.o : NULL;
        if (!so || !so->super_ctor) {
            eval_args_release(argv, hmark);
            vm_throw_type(vm, "super constructor is not callable");
            return v_undef();
        }
        Value nt = env_get(env, "@new.target");
        if (nt.t != V_OBJ) {
            eval_args_release(argv, hmark);
            vm_throw_type(vm, "super constructor called without new.target");
            return v_undef();
        }
        if (env_get(env, "this").t == V_OBJ) {
            eval_args_release(argv, hmark);
            vm_throw_named(vm, "ReferenceError", "Super constructor may only be called once");
            return v_undef();
        }
        Value res = construct_value(vm, v_obj(so->super_ctor), argc, argv, nt);
        eval_args_release(argv, hmark);
        if (vm_stopped(vm)) return v_undef();
        if (res.t != V_OBJ) {
            vm_throw_type(vm, "super constructor returned non-object");
            return v_undef();
        }
        Value cv = env_get(env, "@ctor");
        if (cv.t == V_OBJ && cv.u.o->is_class) {
            apply_class_fields(vm, cv.u.o, res);
            if (vm_stopped(vm)) return v_undef();
        }
        env_set(env, "this", res);
        env_set(env, "@this_uninit", v_bool(0));
        so->bound_this = res;
        return res;
    }
    if (callee->kind == N_IDENT && callee->str && !strcmp(callee->str, "eval") &&
        fn.t == V_OBJ && fn.u.o->type == OBJ_NATIVE && fn.u.o->native_id == B_EVAL) {
        Value gev = env_get(vm->global, "eval");
        if (gev.t == V_OBJ && gev.u.o == fn.u.o) {
            if (argc < 1 || argv[0].t != V_STR) {
                Value ev = argc > 0 ? argv[0] : v_undef();
                eval_args_release(argv, hmark);
                return ev;
            }
            char *esrc = value_to_cstring(vm, argv[0]);
            Parser ep;
            memset(&ep, 0, sizeof(ep));
            ep.src = esrc;
            int allow_eval_nt = 0;
            for (Env *ce = env; ce; ce = ce->parent)
                if (env_find_local(ce, "@new.target")) { allow_eval_nt = 1; break; }
            ep.allow_new_target = allow_eval_nt;
            Node *eprog = parse_eval_program(&ep, env->strict);
            if (ep.failed) {
                vm_throw_named(vm, "SyntaxError", ep.err);
                free(esrc);
                eval_args_release(argv, hmark);
                return v_undef();
            }
            int estrict = (env->strict || (eprog->flags & 32)) ? 1 : 0;
            Env *ee = env_new(env);
            ee->strict = estrict;
            ee->is_function = estrict; /* strict eval vars stay in eval scope; sloppy eval vars target caller var scope */
            ee->is_eval_root = 1;
            ee->eval_var_deletable = estrict ? 0 : 1;
            Value er = eval(vm, ee, eprog);
            free(esrc);
            eval_args_release(argv, hmark);
            return er;
        }
    }
    Value r = call_value(vm, fn, thisv, argc, argv);
    eval_args_release(argv, hmark);
    return r;
}

typedef struct GenState {
    ucontext_t ctx, caller;
    VM *vm;
    Env *env;
    Value fn, thisv;
    int argc;
    Value *argv;
    int state; /* 0=new 1=suspended 2=running 3=done */
    int is_async;
    int resume_mode; /* 0=next 1=throw */
    Value sent;
    Value result;
    int threw;
    char *stack;
} GenState;
static void gen_release_stack(GenState *g) {
    if (g && g->stack) { free(g->stack); g->stack = NULL; }
}
static void gc_free_gen_state(void *state) {
    GenState *g = (GenState *)state;
    if (!g) return;
    free(g->argv); free(g->stack); free(g);
}
static void gc_mark_gen_state(void *state) {
    GenState *g = (GenState *)state;
    if (!g) return;
    gc_mark_value(g->fn); gc_mark_value(g->thisv);
    for (int i = 0; i < g->argc; i++) gc_mark_value(g->argv[i]);
    gc_mark_value(g->sent); gc_mark_value(g->result);
    if (g->env) gc_mark_env(g->env);
    if (g->stack) gc_scan_memory(g->stack, 512 * 1024);
}
static GenState *gen_starting = NULL;
static Value sloppy_this_value(VM *vm, Value v) {
    if (v.t == V_UNDEF || v.t == V_NULL)
        return (vm && vm->global_object) ? v_obj(vm->global_object) : v_undef();
    if (v.t != V_OBJ) {
        Value boxed;
        if (value_to_object_value(vm, v, &boxed)) return boxed;
    }
    return v;
}
static Value gen_create(VM *vm, Value fn, Value thisv, int argc, Value *argv);
static Value gen_yield(VM *vm, Value v);
static Value gen_make_result(VM *vm, Value value, int done) {
    Obj *o = obj_new(OBJ_OBJECT); obj_set(o, "value", value); obj_set(o, "done", v_bool(done)); return v_obj(o);
}
static void gen_trampoline(void) {
    GenState *g = gen_starting;
    VM *vm = g->vm;
    Obj *fo = g->fn.u.o; Node *fnode = fo->fn_node;
    Env *fenv = env_new(fo->closure); fenv->is_function = 1;
    if (fo->closure && fo->closure->strict) fenv->strict = 1;
    if (fnode && (fnode->flags & 32)) fenv->strict = 1;
    g->env = fenv;
    int simple_params = function_params_simple(fnode);
    Value gthis = fenv->strict ? g->thisv : sloppy_this_value(vm, g->thisv);
    env_define(fenv, "this", gthis);
    env_define(fenv, "@new.target", v_undef());
    if (fo->home_super || fo->home_object) {
        Obj *sup = obj_new(OBJ_NATIVE);
        sup->proto = NULL;
        sup->native_id = B_SUPER;
        sup->super_ctor = fo->home_super;
        sup->bound_this = gthis;
        if (fo->home_object) sup->proto = fo->home_object->proto;
        else if (fo->home_super) {
            Value pv = obj_get(fo->home_super, "prototype");
            if (pv.t == V_OBJ) sup->proto = pv.u.o;
        }
        env_define(fenv, "super", v_obj(sup));
    }
    predeclare_function_params(fenv, fnode);
    Obj *args = make_arguments_obj(vm, g->fn, fenv, fnode, g->argc, g->argv);
    env_define(fenv, "arguments", v_obj(args));
    bind_function_params(vm, fenv, fnode, g->argc, g->argv);
    Env *body_env = fenv;
    if (!simple_params) {
        Env *venv = env_new(fenv);
        venv->is_function = 1;
        venv->strict = fenv->strict;
        copy_function_params_to_var_env(venv, fenv, fnode);
        body_env = venv;
    }
    g->env = body_env;
    int sr = vm->returning, sb = vm->breaking, sc = vm->continuing;
    Value sv = vm->ret;
    vm->returning = vm->breaking = vm->continuing = 0; vm->ret = v_undef();
    if (fnode->a) eval(vm, body_env, fnode->a);
    if (vm->throwing) {
        if (vm->gen_return_pending) {
            g->result = vm->thrown;
            vm->throwing = 0; vm->thrown = v_undef(); vm->gen_return_pending = 0;
            g->threw = 0;
        } else { g->threw = 1; g->result = vm->thrown; }
    }
    else g->result = vm->returning ? vm->ret : v_undef();
    g->state = 3;
    vm->returning = sr; vm->breaking = sb; vm->continuing = sc; vm->ret = sv;
    swapcontext(&g->ctx, &g->caller);
    for (;;) { }
}
static Value gen_create(VM *vm, Value fn, Value thisv, int argc, Value *argv) {
    Obj *o = obj_new(OBJ_OBJECT);
    int is_async = fn.t == V_OBJ && fn.u.o && fn.u.o->type == OBJ_FUNC && fn.u.o->fn_node &&
                   (fn.u.o->fn_node->flags & 8) && (fn.u.o->fn_node->flags & 16);
    Obj *proto = is_async ? get_async_generator_proto(vm) : get_generator_proto(vm);
    if (fn.t == V_OBJ && fn.u.o) {
        Value pv = get_property(vm, fn, "prototype");
        if (vm_stopped(vm)) return v_undef();
        if (pv.t == V_OBJ && pv.u.o) proto = pv.u.o;
    }
    o->proto = proto ? proto : vm->object_proto;
    GenState *g = xmalloc(sizeof(GenState)); memset(g, 0, sizeof(*g));
    g->vm = vm; g->fn = fn; g->thisv = thisv; g->argc = argc;
    if (argc > 0) { g->argv = xmalloc(sizeof(Value) * (size_t)argc); memcpy(g->argv, argv, sizeof(Value) * (size_t)argc); }
    g->state = 0; g->result = v_undef(); g->sent = v_undef(); g->is_async = is_async;
    o->gen_state = g;
    return v_obj(o);
}
static Value gen_await_value(VM *vm, Value v) {
    v = promise_await_value(vm, v);
    if (vm_stopped(vm)) return v_undef();
    if (v.t == V_OBJ && v.u.o->type == OBJ_PROMISE) {
        PromiseData *pd = v.u.o->promise_data;
        if (pd && pd->state == 0) await_pump(vm, pd);
        if (pd && pd->state == 1) return pd->value;
        if (pd && pd->state == 2) {
            vm->thrown = pd->value;
            vm->throwing = 1;
            return v_undef();
        }
        return v_undef();
    }
    return v;
}
static Value gen_yield(VM *vm, Value v) {
    GenState *g = (GenState *)vm->cur_gen;
    if (!g) return v;
    if (g->is_async) {
        v = gen_await_value(vm, v);
        if (vm_stopped(vm) || vm->throwing) return v_undef();
    }
    g->result = v; g->state = 1;
    swapcontext(&g->ctx, &g->caller);
    int mode = g->resume_mode;
    g->resume_mode = 0;
    if (mode == 1) {
        vm->gen_return_pending = 0;
        vm->thrown = g->sent; vm->throwing = 1;
        return v_undef();
    }
    if (mode == 2) {
        vm->thrown = g->sent; vm->throwing = 1; vm->gen_return_pending = 1;
        return v_undef();
    }
    return g->sent;
}
static void gen_resume(VM *vm, GenState *g) {
    void *prev_gen = vm->cur_gen; vm->cur_gen = g;
    if (g->state == 0) {
        g->stack = xmalloc(512 * 1024);
        getcontext(&g->ctx);
        g->ctx.uc_stack.ss_sp = g->stack; g->ctx.uc_stack.ss_size = 512 * 1024; g->ctx.uc_link = NULL;
        gen_starting = g;
        makecontext(&g->ctx, gen_trampoline, 0);
    }
    g->state = 2;
    swapcontext(&g->caller, &g->ctx);
    vm->cur_gen = prev_gen;
    if (g->state == 3) gen_release_stack(g);
}
static Value gen_next_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state) return gen_make_result(vm, v_undef(), 1);
    GenState *g = (GenState *)thisv.u.o->gen_state;
    if (g->state == 3) return gen_make_result(vm, v_undef(), 1);
    g->sent = (g->state == 1 && argc > 0) ? argv[0] : v_undef();
    g->resume_mode = 0;
    gen_resume(vm, g);
    if (vm->throwing) return v_undef();
    if (g->state == 3) return gen_make_result(vm, g->result, 1);
    return gen_make_result(vm, g->result, 0);
}
static Value gen_return_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state) return gen_make_result(vm, v_undef(), 1);
    GenState *g = (GenState *)thisv.u.o->gen_state;
    Value rv = argc > 0 ? argv[0] : v_undef();
    if (g->state == 3) return gen_make_result(vm, rv, 1);
    if (g->state == 0) { g->state = 3; return gen_make_result(vm, rv, 1); }
    g->sent = rv; g->resume_mode = 2;
    gen_resume(vm, g);
    if (vm->throwing) return v_undef();
    if (g->state == 3) return gen_make_result(vm, g->result, 1);
    return gen_make_result(vm, g->result, 0);
}
static Value gen_throw_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state) return gen_make_result(vm, v_undef(), 1);
    GenState *g = (GenState *)thisv.u.o->gen_state;
    Value ev = argc > 0 ? argv[0] : v_undef();
    if (g->state == 3 || g->state == 0) {
        g->state = 3; gen_release_stack(g);
        vm->gen_return_pending = 0; vm->thrown = ev; vm->throwing = 1;
        return v_undef();
    }
    g->sent = ev; g->resume_mode = 1;
    gen_resume(vm, g);
    if (vm->throwing) return v_undef();
    if (g->state == 3) return gen_make_result(vm, g->result, 1);
    return gen_make_result(vm, g->result, 0);
}
static Value gen_async_reject_type(VM *vm, const char *msg) {
    Obj *p = promise_new(vm);
    int st = vm->throwing; Value sv = vm->thrown;
    vm->throwing = 0; vm->thrown = v_undef();
    vm_throw_type(vm, msg);
    Value ex = vm->thrown;
    vm->throwing = st; vm->thrown = sv;
    promise_settle(vm, p, 2, ex);
    return v_obj(p);
}
static Value gen_async_result(VM *vm, Value r) {
    if (vm->failed) return v_undef();
    Obj *p = promise_new(vm);
    if (vm->throwing) {
        Value ex = vm->thrown;
        vm->throwing = 0; vm->thrown = v_undef();
        promise_settle(vm, p, 2, ex);
    } else {
        promise_settle(vm, p, 1, r);
    }
    return v_obj(p);
}
static Value gen_next_async_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state || !((GenState *)thisv.u.o->gen_state)->is_async)
        return gen_async_reject_type(vm, "Method AsyncGenerator.prototype.next called on incompatible receiver");
    Value r = gen_next_impl(vm, thisv, argc, argv);
    return gen_async_result(vm, r);
}
static Value gen_return_async_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state || !((GenState *)thisv.u.o->gen_state)->is_async)
        return gen_async_reject_type(vm, "Method AsyncGenerator.prototype.return called on incompatible receiver");
    Value r = gen_return_impl(vm, thisv, argc, argv);
    return gen_async_result(vm, r);
}
static Value gen_throw_async_impl(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || !thisv.u.o->gen_state || !((GenState *)thisv.u.o->gen_state)->is_async)
        return gen_async_reject_type(vm, "Method AsyncGenerator.prototype.throw called on incompatible receiver");
    Value r = gen_throw_impl(vm, thisv, argc, argv);
    return gen_async_result(vm, r);
}
static int value_is_callable(Value v) {
    return value_is_callable_value(v);
}
static int value_is_constructor(Value v) {
    if (v.t != V_OBJ) return 0;
    Obj *o = v.u.o;
    if (o->type == OBJ_PROXY) return o->proxy_constructable || (!o->proxy_revoked && o->proxy_target && value_is_constructor(v_obj(o->proxy_target)));
    if (o->type == OBJ_FUNC) return !(o->fn_node && (o->fn_node->flags & (4 | 8 | 16 | 64)));
    if (o->type == OBJ_NATIVE) {
        if (o->native_id == B_BOUND && o->bound_fn) return value_is_constructor(v_obj(o->bound_fn));
        return !o->not_ctor;
    }
    return 0;
}
static Value call_value_full(VM *vm, Value fn, Value thisv, int argc, Value *argv, Value new_target, Value *out_this) {
    if (vm_stopped(vm)) return v_undef();
    if (fn.t == V_OBJ && fn.u.o->type == OBJ_PROXY) {
        Obj *po = fn.u.o;
        Obj *target = po->proxy_target;
        if (!value_is_callable(fn)) {
            vm_throw_type(vm, "proxy target is not callable");
            return v_undef();
        }
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < argc; i++) array_push_raw(arr, argv[i]);
        Value out;
        if (proxy_call_trap(vm, po, "apply", 3, (Value[]){ v_obj(target), thisv, v_obj(arr) }, &out))
            return out;
        if (vm_stopped(vm)) return v_undef();
        return call_value_full(vm, v_obj(target), thisv, argc, argv, new_target, out_this);
    }
    if (fn.t != V_OBJ || (fn.u.o->type != OBJ_FUNC && fn.u.o->type != OBJ_NATIVE)) {
        vm_throw_type(vm, "value is not a function");
        return v_undef();
    }
    Obj *o = fn.u.o;
    if (o->type == OBJ_NATIVE) {
        if (o->native_id == B_SUPER && o->super_ctor)
            return call_value_full(vm, v_obj(o->super_ctor), thisv, argc, argv, v_obj(o->super_ctor), out_this);
        if (o->native_id == B_PROMISE_AGG_FN) {
            promise_agg_handle(vm, o, argc > 0 ? argv[0] : v_undef());
            return v_undef();
        }
        if (o->native_id == B_PROMISE_RESOLVE_FN || o->native_id == B_PROMISE_REJECT_FN) {
            if (o->promise_owner) {
                if (!promise_guard_take(o->promise_guard)) return v_undef();
                if (o->native_id == B_PROMISE_REJECT_FN)
                    promise_settle(vm, o->promise_owner, 2, argc > 0 ? argv[0] : v_undef());
                else
                    promise_resolve_value(vm, o->promise_owner, argc > 0 ? argv[0] : v_undef());
            }
            return v_undef();
        }
        if (o->native_id == B_BOUND && o->bound_fn) {
            int total = o->bound_argc + argc;
            Value *all = xmalloc(sizeof(Value) * (size_t)(total ? total : 1));
            for (int i = 0; i < o->bound_argc; i++) all[i] = o->bound_args[i];
            for (int i = 0; i < argc; i++) all[o->bound_argc + i] = argv[i];
            Value r = call_value_full(vm, v_obj(o->bound_fn), o->bound_this, total, all, new_target, out_this);
            free(all);
            return r;
        }
        int saved_constructing = vm->native_constructing;
        Obj *saved_active_native = vm->active_native;
        Value saved_new_target = vm->active_new_target;
        vm->native_constructing = new_target.t != V_UNDEF;
        vm->active_native = o;
        vm->active_new_target = new_target;
        Value nr = native_dispatch(vm, thisv, argc, argv, o->native_id);
        vm->active_new_target = saved_new_target;
        vm->active_native = saved_active_native;
        vm->native_constructing = saved_constructing;
        return nr;
    }
    if (o->is_class && new_target.t == V_UNDEF) {
        vm_throw_type(vm, "Class constructor cannot be invoked without 'new'");
        return v_undef();
    }
    if (o->fn_node && (o->fn_node->flags & 16)) return gen_create(vm, fn, thisv, argc, argv);
    if (++vm->call_depth > 1000) {
        vm_throw_named(vm, "RangeError", "maximum call stack exceeded");
        vm->call_depth--;
        return v_undef();
    }
    vm->call_names[vm->call_depth - 1] = (o->name && o->name[0]) ? o->name : "<anonymous>";
    vm->call_objs[vm->call_depth - 1] = o;
    Env *fenv = env_new(o->closure);
    fenv->is_function = 1;
    if (o->closure && o->closure->strict) fenv->strict = 1;
    if (o->fn_node && (o->fn_node->flags & 32)) fenv->strict = 1;
    int is_arrow = (o->fn_node && (o->fn_node->flags & 4));
    Node *fnode = o->fn_node;
    int simple_params = function_params_simple(fnode);
    if (!is_arrow) {
        Value fthis = fenv->strict ? thisv : sloppy_this_value(vm, thisv);
        env_define(fenv, "this", fthis);
        env_define(fenv, "@new.target", new_target);
        env_define(fenv, "@ctor", fn);
        if (o->is_class && (o->home_super || o->extends_null)) env_define(fenv, "@this_uninit", v_bool(1));
    }
    if (o->home_super || o->home_object) {
        Obj *sup = obj_new(OBJ_NATIVE);
        sup->proto = NULL;
        sup->native_id = B_SUPER;
        sup->super_ctor = o->home_super;
        sup->bound_this = thisv;
        if (o->home_object) sup->proto = o->home_object->proto;
        else if (o->home_super) {
            Value pv = obj_get(o->home_super, "prototype");
            if (pv.t == V_OBJ) sup->proto = pv.u.o;
        }
        env_define(fenv, "super", v_obj(sup));
    }
    predeclare_function_params(fenv, fnode);
    if (!is_arrow) {
        Obj *args = make_arguments_obj(vm, fn, fenv, fnode, argc, argv);
        env_define(fenv, "arguments", v_obj(args));
    }
    bind_function_params(vm, fenv, fnode, argc, argv);
    if (vm_stopped(vm)) {
        vm->call_names[vm->call_depth - 1] = NULL;
        vm->call_objs[vm->call_depth - 1] = NULL;
        vm->call_depth--;
        return v_undef();
    }
    if (o->default_derived && !o->home_super && o->extends_null) {
        vm_throw_type(vm, "Super constructor null is not a constructor");
        vm->call_names[vm->call_depth - 1] = NULL;
        vm->call_objs[vm->call_depth - 1] = NULL;
        vm->call_depth--;
        return v_undef();
    }
    if (o->default_derived && o->home_super) {
        Value nt = new_target.t == V_UNDEF ? fn : new_target;
        Value res = construct_value(vm, v_obj(o->home_super), argc, argv, nt);
        if (!vm_stopped(vm)) {
            if (res.t != V_OBJ) {
                vm_throw_type(vm, "Derived constructors may only return object or undefined");
            } else {
                apply_class_fields(vm, o, res);
                if (out_this) *out_this = res;
            }
        }
        vm->call_names[vm->call_depth - 1] = NULL;
        vm->call_objs[vm->call_depth - 1] = NULL;
        vm->call_depth--;
        return vm_stopped(vm) ? v_undef() : res;
    }

    Env *body_env = fenv;
    if (!simple_params) {
        Env *venv = env_new(fenv);
        venv->is_function = 1;
        venv->strict = fenv->strict;
        copy_function_params_to_var_env(venv, fenv, fnode);
        body_env = venv;
    }
    int sr = vm->returning, sb = vm->breaking, sc = vm->continuing;
    Value sv = vm->ret;
    vm->returning = vm->breaking = vm->continuing = 0;
    vm->ret = v_undef();

    if (fnode->a) eval(vm, body_env, fnode->a);
    Value r;
    if (fnode->flags & 8) {
        Obj *p = promise_new(vm);
        if (vm->throwing) {
            Value ex = vm->thrown;
            vm->throwing = 0; vm->thrown = v_undef();
            promise_settle(vm, p, 2, ex);
        } else {
            r = vm->returning ? vm->ret : v_undef();
            promise_adopt(vm, p, r);
        }
        r = v_obj(p);
    } else {
        r = vm->returning ? vm->ret : v_undef();
    }

    if (out_this) *out_this = is_arrow ? thisv : env_get(fenv, "this");
    vm->returning = sr; vm->breaking = sb; vm->continuing = sc; vm->ret = sv;
    vm->call_names[vm->call_depth - 1] = NULL;
    vm->call_objs[vm->call_depth - 1] = NULL;
    vm->call_depth--;
    return r;
}
static Value call_value(VM *vm, Value fn, Value thisv, int argc, Value *argv) {
    return call_value_full(vm, fn, thisv, argc, argv, v_undef(), NULL);
}

static Value construct_value(VM *vm, Value callee, int argc, Value *argv, Value new_target) {
    if (vm_stopped(vm)) return v_undef();
    if (callee.t != V_OBJ) {
        vm_throw_type(vm, "value is not a constructor");
        return v_undef();
    }
    if (callee.u.o->type == OBJ_PROXY) {
        Obj *po = callee.u.o, *t = po->proxy_target;
        if (!value_is_constructor(callee)) {
            vm_throw_type(vm, "proxy target is not a constructor");
            return v_undef();
        }
        Value out;
        Obj *args = obj_new(OBJ_ARRAY);
        for (int i = 0; i < argc; i++) array_push_raw(args, argv[i]);
        Value nt = new_target.t == V_UNDEF ? callee : new_target;
        if (!value_is_constructor(nt)) {
            vm_throw_type(vm, "newTarget is not a constructor");
            return v_undef();
        }
        if (proxy_call_trap(vm, po, "construct", 3, (Value[]){ v_obj(t), v_obj(args), nt }, &out)) {
            if (vm_stopped(vm)) return v_undef();
            if (out.t != V_OBJ) {
                vm_throw_type(vm, "'construct' on proxy: trap returned non-object");
                return v_undef();
            }
            return out;
        }
        if (!t) {
            vm_throw_type(vm, "proxy target is not a constructor");
            return v_undef();
        }
        return construct_value(vm, v_obj(t), argc, argv, nt);
    }
    if (callee.u.o->type != OBJ_FUNC && callee.u.o->type != OBJ_NATIVE) {
        vm_throw_type(vm, "value is not a constructor");
        return v_undef();
    }
    if (callee.u.o->type == OBJ_NATIVE && callee.u.o->native_id == B_BOUND && callee.u.o->bound_fn) {
        Obj *bo = callee.u.o;
        int total = bo->bound_argc + argc;
        Value *all = xmalloc(sizeof(Value) * (size_t)(total ? total : 1));
        for (int i = 0; i < bo->bound_argc; i++) all[i] = bo->bound_args[i];
        for (int i = 0; i < argc; i++) all[bo->bound_argc + i] = argv[i];
        Value nt = new_target.t == V_UNDEF ? callee : new_target;
        if (nt.t == V_OBJ && nt.u.o == bo) nt = v_obj(bo->bound_fn);
        Value br = construct_value(vm, v_obj(bo->bound_fn), total, all, nt);
        free(all);
        return br;
    }
    if (callee.u.o->type == OBJ_NATIVE && callee.u.o->not_ctor) {
        vm_throw_type(vm, "value is not a constructor");
        return v_undef();
    }
    if (callee.u.o->type == OBJ_FUNC && callee.u.o->fn_node) {
        int fl = callee.u.o->fn_node->flags;
        if (fl & 4) {
            vm_throw_type(vm, "arrow function is not a constructor");
            return v_undef();
        }
        if (fl & (8 | 16 | 64)) {
            vm_throw_type(vm, "value is not a constructor");
            return v_undef();
        }
    }
    Value nt = new_target.t == V_UNDEF ? callee : new_target;
    if (!value_is_constructor(nt)) {
        vm_throw_type(vm, "newTarget is not a constructor");
        return v_undef();
    }
    Obj *co = callee.u.o;
    int derived = co->type == OBJ_FUNC && co->is_class && (co->home_super != NULL || co->extends_null);
    Value this_arg = v_undef();
    Obj *nt_proto = NULL;
    if (!derived) {
        Obj *inst = obj_new(OBJ_OBJECT);
        Value pv = get_property(vm, nt, "prototype");
        if (vm_stopped(vm)) return v_undef();
        if (pv.t == V_OBJ) { inst->proto = pv.u.o; nt_proto = pv.u.o; }
        else inst->proto = vm->object_proto;
        this_arg = v_obj(inst);
        if (co->type == OBJ_FUNC) {
            apply_class_fields(vm, co, this_arg);
            if (vm_stopped(vm)) return v_undef();
        }
    }
    Value final_this = v_undef();
    Value r = call_value_full(vm, callee, this_arg, argc, argv, nt, &final_this);
    if (vm_stopped(vm)) return v_undef();
    if (co->type == OBJ_NATIVE && this_arg.t == V_OBJ && this_arg.u.o) {
        if (co->native_id == B_OBJECT && nt.t == V_OBJ && nt.u.o != co) return this_arg;
        if (co->native_id != B_OBJECT && r.t == V_OBJ && r.u.o && r.u.o != this_arg.u.o && nt_proto && co->native_id != B_PROXY)
            r.u.o->proto = nt_proto;
    }
    if (r.t == V_OBJ) return r;
    if (derived) {
        if (r.t != V_UNDEF) {
            vm_throw_type(vm, "Derived constructors may only return object or undefined");
            return v_undef();
        }
        if (final_this.t != V_OBJ) {
            vm_throw_named(vm, "ReferenceError", "Must call super constructor in derived class before accessing 'this' or returning from derived constructor");
            return v_undef();
        }
        return final_this;
    }
    if (final_this.t == V_OBJ) return final_this;
    return this_arg;
}

static int loop_label_matches(VM *vm, Node *loop, char *lab) {
    (void)vm;
    if (lab[0] == 0) return 1;
    if (!loop) return 0;
    if (loop->label && !strcmp(loop->label, lab)) return 1;
    for (int i = 0; i < loop->label_list.len; i++) {
        Node *lx = loop->label_list.items[i];
        if (lx && lx->str && !strcmp(lx->str, lab)) return 1;
    }
    return 0;
}
static int loop_consume_continue(VM *vm, Node *loop) {
    if (!vm->continuing) return 0;
    if (!loop_label_matches(vm, loop, vm->cont_label)) return -1;
    vm->continuing = 0; vm->cont_label[0] = 0; return 1;
}
static int loop_consume_break(VM *vm, Node *loop) {
    if (!vm->breaking) return 0;
    if (!loop_label_matches(vm, loop, vm->break_label)) return -1;
    vm->breaking = 0; vm->break_label[0] = 0; return 1;
}
static int using_get_method(VM *vm, Value v, int is_async, Value *out_method) {
    *out_method = v_undef();
    if (v.t == V_UNDEF || v.t == V_NULL) return 1;
    if (v.t != V_OBJ) {
        vm_throw_type(vm, "using declaration value is not an object");
        return 0;
    }
    Value m = get_property(vm, v, is_async ? "Symbol.\037asyncDispose" : "Symbol.\037dispose");
    if (vm_stopped(vm)) return 0;
    if (is_async && (m.t == V_UNDEF || m.t == V_NULL)) {
        m = get_property(vm, v, "Symbol.\037dispose");
        if (vm_stopped(vm)) return 0;
    }
    if (m.t == V_UNDEF || m.t == V_NULL) {
        vm_throw_type(vm, is_async ? "using declaration value has no async dispose method"
                                   : "using declaration value has no dispose method");
        return 0;
    }
    if (!value_is_callable_value(m)) {
        vm_throw_type(vm, "using declaration dispose method is not a function");
        return 0;
    }
    *out_method = m;
    return 1;
}
static void using_push(VM *vm, Env *e, Value val, Value method, int is_async) {
    (void)vm;
    if (e->using_count == e->using_cap) {
        e->using_cap = e->using_cap ? e->using_cap * 2 : 4;
        e->using_res = (UsingResource *)xrealloc(e->using_res, sizeof(UsingResource) * (size_t)e->using_cap);
    }
    UsingResource *r = &e->using_res[e->using_count++];
    r->val = val;
    r->method = method;
    r->is_async = is_async;
}
static void using_make_suppressed(VM *vm, Value newer, Value older, Value *out) {
    Obj *ctor = vm->intrinsic_error_ctors[XE_IDX_SUPPRESSEDERROR];
    if (ctor) {
        Value args[2] = { newer, older };
        Value se = construct_value(vm, v_obj(ctor), 2, args, v_obj(ctor));
        if (!vm_stopped(vm) && se.t == V_OBJ) { *out = se; return; }
        vm->throwing = 0; vm->thrown = v_undef();
        if (vm->failed) return;
    }
    *out = newer;
}
static void env_dispose_using(VM *vm, Env *e, int base_count) {
    if (!e || e->using_count <= base_count) return;
    int sr = vm->returning, sb = vm->breaking, sc = vm->continuing, st = vm->throwing;
    Value rv = vm->ret, tv = vm->thrown;
    vm->returning = vm->breaking = vm->continuing = 0;
    vm->throwing = 0; vm->thrown = v_undef();
    int have_err = 0;
    Value err = v_undef();
    for (int i = e->using_count - 1; i >= base_count && !vm->failed; i--) {
        UsingResource r = e->using_res[i];
        Value callres = call_value(vm, r.method, r.val, 0, NULL);
        (void)callres;
        if (vm->throwing || vm->failed) {
            Value ne = vm->thrown;
            int was_failed = vm->failed;
            vm->throwing = 0; vm->thrown = v_undef();
            if (was_failed) { vm->failed = 1; break; }
            if (have_err) using_make_suppressed(vm, ne, err, &err);
            else { err = ne; have_err = 1; }
        }
        if (r.is_async && callres.t == V_OBJ && callres.u.o && callres.u.o->promise_data) {
            PromiseData *pd = callres.u.o->promise_data;
            if (pd->state == 0) await_pump(vm, pd);
            if (pd->state == 2 && !vm->throwing && !vm->failed) {
                Value ne = pd->value;
                if (have_err) using_make_suppressed(vm, ne, err, &err);
                else { err = ne; have_err = 1; }
            }
        }
    }
    e->using_count = base_count;
    if (have_err) {
        if (st) using_make_suppressed(vm, err, tv, &err);
        if (!vm->failed) { vm->throwing = 1; vm->thrown = err; }
    } else if (!vm->failed) {
        vm->returning = sr; vm->breaking = sb; vm->continuing = sc;
        vm->throwing = st; vm->ret = rv; vm->thrown = tv;
    }
}
static Value eval_stmt_c(VM *vm, Env *env, Node *n, int *out_has) {
    if (out_has) *out_has = 0;
    if (!n || vm_stopped(vm)) return v_undef();
    switch (n->kind) {
    case N_PROGRAM: {
        if (n->flags & 32) env->strict = 1;
        precheck_global_instantiation(vm, env, &n->list);
        if (vm_stopped(vm)) return v_undef();
        predeclare_list_lexical(env, &n->list);
        hoist_decls(vm, env, &n->list);
        if (vm_stopped(vm)) return v_undef();
        int using_base = env->using_count;
        Value last = v_undef();
        int has = 0;
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            int ch = 0;
            Value cv = eval_stmt_c(vm, env, n->list.items[i], &ch);
            if (ch) { last = cv; has = 1; }
            if (!vm->throwing && !vm->returning && !vm->breaking && !vm->continuing) {
                int gch = gc_push_handle(last);
                gc_safe_point(vm);
                gc_pop_handles(gch);
            }
            if (vm->returning || vm->breaking || vm->continuing || vm->throwing) break;
        }
        env_dispose_using(vm, env, using_base);
        if (out_has) *out_has = has && !vm->throwing && !vm->failed;
        return last;
    }
    case N_BLOCK: {
        Env *benv = env_new(env);
        predeclare_list_lexical(benv, &n->list);
        hoist_decls(vm, benv, &n->list);
        if (vm_stopped(vm)) return v_undef();
        Value last = v_undef();
        int has = 0;
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            int ch = 0;
            Value cv = eval_stmt_c(vm, benv, n->list.items[i], &ch);
            if (ch) { last = cv; has = 1; }
            if (vm->returning || vm->breaking || vm->continuing || vm->throwing) break;
        }
        env_dispose_using(vm, benv, 0);
        if (out_has) *out_has = has && !vm->throwing && !vm->failed;
        return last;
    }
    case N_EMPTY: return v_undef();
    case N_VAR: {
        int kind = n->flags; /* 0=var, 1=let, 2=const, 3=using, 4=await using */
        Env *target = kind == 0 ? env_var_scope(env) : env;
        int gvar = (kind == 0 && target == vm->global && vm->global_object);
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            Node *d = n->list.items[i];
            if ((kind == 2 || kind == 3 || kind == 4) && !d->a) {
                vm_throw_named(vm, "SyntaxError", kind == 2 ? "missing initializer in const declaration" : "missing initializer in using declaration");
                return v_undef();
            }
            int has_val = d->a != NULL;
            Value v = v_undef();
            if (has_val) {
                v = eval(vm, env, d->a);
                if (vm_stopped(vm)) return v_undef();
                if (!d->b && d->str) function_try_infer_name(v, d->str);
            }
            if (d->b) {
                if (kind == 0) {
                    /* var destructuring initializes through ResolveBinding so an
                     * enclosing with/catch binding receives the value. */
                    bind_pattern(vm, env, d->b, v, 0);
                    if (vm_stopped(vm)) return v_undef();
                } else {
                    bind_pattern(vm, target, d->b, v, 1);
                    if (vm_stopped(vm)) return v_undef();
                    if (target == vm->global) mark_pattern_lexical(target, d->b);
                    if (kind >= 2) mark_pattern_const(target, d->b);
                }
            } else if (kind == 3 || kind == 4) {
                int is_async = kind == 4;
                Value method = v_undef();
                if (!using_get_method(vm, v, is_async, &method)) return v_undef();
                env_define_const(target, d->str, v);
                if (target == vm->global) mark_pattern_lexical(target, d);
                if (v.t == V_OBJ) using_push(vm, target, v, method, is_async);
            } else if (kind == 2) {
                env_define_const(target, d->str, v);
                if (target == vm->global) mark_pattern_lexical(target, d);
            } else if (kind == 0 && has_val) {
                /* var x = init uses PutValue on the resolved binding, not a
                 * direct store into the variable environment. */
                env_set(env, d->str, v);
                if (vm_stopped(vm)) return v_undef();
            } else if (gvar) {
                global_define_var_prop_ex(vm, vm->global_object, d->str, v, 0, 0, env->eval_var_deletable);
            } else if (kind == 0) {
                if (!env_find_local(target, d->str)) env_define(target, d->str, v_undef());
            } else {
                env_define(target, d->str, v);
                if (kind != 0 && target == vm->global) mark_pattern_lexical(target, d);
            }
        }
        return v_undef();
    }
    case N_FUNC:
        if (n->str) {
            Env *ftarget = function_decl_target_env(env);
            if (ftarget == vm->global && vm->global_object &&
                (env == vm->global || env->is_eval_root)) {
                if (!obj_find_prop(vm->global_object, n->str)) {
                    Value fv = make_function(n, env);
                    global_define_function_prop(vm, vm->global_object, n->str, fv, env->eval_var_deletable);
                }
            } else if (!env_find_local(ftarget, n->str)) {
                Value fv = make_function(n, env);
                env_define(ftarget, n->str, fv);
            }
            if (n->flags & 256) {
                Env *vscope = env_var_scope(env);
                Env *target = NULL;
                int blocked = 0;
                for (Env *cur = env ? env->parent : NULL; cur; cur = cur->parent) {
                    Binding *b = env_find_local(cur, n->str);
                    if (!b) continue;
                    if (!b->is_lexical && !b->is_const) target = cur;
                    else blocked = 1;
                    break;
                }
                if (!blocked && vscope && !target) {
                    Binding *vb = env_find_local(vscope, n->str);
                    if (vb && (vb->is_lexical || vb->is_const)) blocked = 1;
                    else target = vscope;
                }
                if (!blocked && target) {
                    Value fv = v_undef();
                    Binding *local = env_find_local(env, n->str);
                    if (local && local->val.t != V_UNDEF) fv = local->val;
                    else fv = make_function(n, env);
                    Binding *tb = env_find_local(target, n->str);
                    if (!tb) {
                        if (target == vm->global && vm->global_object)
                            global_define_var_prop_ex(vm, vm->global_object, n->str, fv, 1, 0, env->eval_var_deletable);
                        else env_define(target, n->str, fv);
                    } else env_set(target, n->str, fv);
                }
            }
        }
        return v_undef();
    case N_EXPRSTMT: {
        Value v = eval(vm, env, n->a);
        if (!vm_stopped(vm) && out_has) *out_has = 1;
        return v;
    }
    case N_IF: {
        Value c = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        int ch = 0;
        Value r = v_undef();
        if (value_to_bool(c)) r = eval_stmt_c(vm, env, n->b, &ch);
        else if (n->c) r = eval_stmt_c(vm, env, n->c, &ch);
        if (vm_stopped(vm)) return v_undef();
        if (!ch) r = v_undef();
        if (out_has) *out_has = 1;
        return r;
    }
    case N_WITH: {
        Value ov = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        Value boxed;
        if (!value_to_object_value(vm, ov, &boxed)) return v_undef();
        Env *wenv = env_new(env);
        wenv->with_obj = boxed.u.o;
        int ch = 0;
        Value r = eval_stmt_c(vm, wenv, n->b, &ch);
        if (vm_stopped(vm)) return v_undef();
        if (!ch) r = v_undef();
        if (out_has) *out_has = 1;
        return r;
    }
    case N_WHILE: {
        long guard = 0;
        Value V = v_undef();
        while (!vm_stopped(vm)) {
            Value c = eval(vm, env, n->a);
            if (vm_stopped(vm)) break;
            if (!value_to_bool(c)) break;
            int bh = 0;
            Value bv = eval_stmt_c(vm, env, n->b, &bh);
            if (bh) V = bv;
            if (vm_stopped(vm)) break;
            if (vm->returning) break;
            if (vm->breaking) { loop_consume_break(vm, n); break; }
            if (vm->continuing) { if (loop_consume_continue(vm, n) < 0) break; }
            gc_safe_point(vm);
            if (++guard > 100000000L) { vm_error(vm, "infinite loop guard"); break; }
        }
        loop_consume_break(vm, n);
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_FOR: {
        int lexical = n->a && n->a->kind == N_VAR && (n->a->flags == 1 || n->a->flags == 2);
        Env *loop_env = lexical ? env_new(env) : env;
        if (lexical) predeclare_stmt_lexical(loop_env, n->a);
        if (n->a) eval_stmt(vm, loop_env, n->a);
        long guard = 0;
        Value V = v_undef();
        while (!vm_stopped(vm)) {
            Env *iter_env = lexical ? env_clone(loop_env) : loop_env;
            if (n->b) {
                Value c = eval(vm, iter_env, n->b);
                if (vm_stopped(vm) || !value_to_bool(c)) break;
            }
            int bh = 0;
            Value bv = eval_stmt_c(vm, iter_env, n->d, &bh);
            if (bh) V = bv;
            if (lexical) env_copy_back(loop_env, iter_env);
            if (vm_stopped(vm)) break;
            if (vm->returning) break;
            if (vm->breaking) { loop_consume_break(vm, n); break; }
            if (vm->continuing) { if (loop_consume_continue(vm, n) < 0) break; }
            if (n->c) eval(vm, loop_env, n->c);
            gc_safe_point(vm);
            if (++guard > 100000000L) { vm_error(vm, "infinite loop guard"); break; }
        }
        loop_consume_break(vm, n);
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_DOWHILE: {
        long guard = 0;
        Value V = v_undef();
        do {
            int bh = 0;
            Value bv = eval_stmt_c(vm, env, n->a, &bh);
            if (bh) V = bv;
            if (vm_stopped(vm)) break;
            if (vm->returning) break;
            if (vm->breaking) { loop_consume_break(vm, n); break; }
            if (vm->continuing) { if (loop_consume_continue(vm, n) < 0) break; }
            Value c = eval(vm, env, n->b);
            if (vm_stopped(vm) || !value_to_bool(c)) break;
            gc_safe_point(vm);
            if (++guard > 100000000L) { vm_error(vm, "infinite loop guard"); break; }
        } while (!vm_stopped(vm));
        loop_consume_break(vm, n);
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_SWITCH: {
        Value disc = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        Env *senv = env_new(env);
        for (int i = 0; i < n->list.len; i++) {
            Node *c = n->list.items[i];
            if (!c) continue;
            for (int j = 0; j < c->list.len; j++) predeclare_stmt_lexical(senv, c->list.items[j]);
        }
        int match = -1, def = -1;
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            Node *c = n->list.items[i];
            if (!c->a) { def = i; continue; }
            Value tv = eval(vm, senv, c->a);
            if (vm_stopped(vm)) return v_undef();
            if (strict_eq(disc, tv)) { match = i; break; }
        }
        int start = match >= 0 ? match : def;
        Value V = v_undef();
        if (start >= 0) {
            for (int i = start; i < n->list.len && !vm_stopped(vm); i++) {
                Node *c = n->list.items[i];
                for (int j = 0; j < c->list.len; j++) {
                    int ch = 0;
                    Value cv = eval_stmt_c(vm, senv, c->list.items[j], &ch);
                    if (ch) V = cv;
                    if (vm_stopped(vm) || vm->returning || vm->breaking || vm->continuing) break;
                }
                if (vm_stopped(vm) || vm->returning || vm->breaking || vm->continuing) break;
            }
        }
        env_dispose_using(vm, senv, 0);
        if (vm->breaking && vm->break_label[0] == 0) vm->breaking = 0;
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_FORIN: {
        int lex_loop = ((n->flags & 7) >= 2 && (n->flags & 7) <= 5);
        Env *head_env = env;
        if (lex_loop) {
            head_env = env_new(env);
            if (n->str) env_predeclare_lexical(head_env, n->str);
            else if (n->c) predeclare_pattern_lexical(head_env, n->c);
        }
        if ((n->flags & 16) && n->d) {
            Value iv = eval(vm, env, n->d);
            if (vm_stopped(vm)) return v_undef();
            env_set(env, n->str, iv);
            if (vm_stopped(vm)) return v_undef();
        }
        Value objv = eval(vm, head_env, n->a);
        if (vm_stopped(vm)) return v_undef();
        if (objv.t == V_UNDEF || objv.t == V_NULL) { loop_consume_break(vm, n); if (out_has) *out_has = 1; return v_undef(); }
        Value boxed;
        if (!value_to_object_value(vm, objv, &boxed)) return v_undef();
        Obj *keys = obj_new(OBJ_ARRAY);
        Obj *owners = obj_new(OBJ_ARRAY);
        if (!forin_collect(vm, boxed.u.o, keys, owners)) return v_undef();
        Value V = v_undef();
        for (int i = 0; i < keys->len && !vm_stopped(vm); i++) {
            Value kv = keys->items[i];
            Value owner = owners->items[i];
            if (kv.t != V_STR || !kv.u.s) continue;
            char *key = copy_key_cstring(kv);
            int exists = 0, enumerable = 0;
            int ok = copy_own_descriptor(vm, owner, kv, key, &exists, &enumerable);
            free(key);
            if (!ok || vm_stopped(vm)) break;
            if (!exists || !enumerable) continue;
            Env *ienv = loop_bind(env, n, kv);
            if (vm_stopped(vm)) break;
            int bh = 0;
            Value bv = eval_stmt_c(vm, ienv, n->b, &bh);
            if (bh) V = bv;
            if (((n->flags & 7) == 4) || ((n->flags & 7) == 5)) env_dispose_using(vm, ienv, 0);
            if (vm_stopped(vm)) break;
            if (vm->returning) break;
            if (vm->breaking) { loop_consume_break(vm, n); break; }
            if (vm->continuing) { if (loop_consume_continue(vm, n) < 0) break; }
        }
        loop_consume_break(vm, n);
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_FOROF: {
        int lex_loop = ((n->flags & 7) >= 2 && (n->flags & 7) <= 5);
        Env *head_env = env;
        if (lex_loop) {
            head_env = env_new(env);
            if (n->str) env_predeclare_lexical(head_env, n->str);
            else if (n->c) predeclare_pattern_lexical(head_env, n->c);
        }
        Value objv = eval(vm, head_env, n->a);
        if (vm_stopped(vm)) return v_undef();
        Value iter;
        int async_loop = (n->flags & 8) != 0;
        if (async_loop) {
            if (!iter_open_async(vm, objv, &iter)) return v_undef();
        } else {
            if (!iter_open(vm, objv, &iter)) return v_undef();
        }
        long guard = 0;
        Value V = v_undef();
        for (;;) {
            Value item; int done = 0;
            if (async_loop) {
                if (!iter_next_async_value(vm, iter, &item, &done)) break;
            } else {
                if (!iter_next_value(vm, iter, &item, &done)) break;
            }
            if (done) break;
            Env *ienv = loop_bind(env, n, item);
            if (vm_stopped(vm)) { if (async_loop) iter_close_async(vm, iter, 1); else iter_close(vm, iter, 1); break; }
            int bh = 0;
            Value bv = eval_stmt_c(vm, ienv, n->b, &bh);
            if (bh) V = bv;
            if (((n->flags & 7) == 4) || ((n->flags & 7) == 5)) env_dispose_using(vm, ienv, 0);
            if (vm->throwing || vm->returning || vm->breaking) {
                if (async_loop) iter_close_async(vm, iter, vm->throwing); else iter_close(vm, iter, vm->throwing);
                if (vm->breaking) loop_consume_break(vm, n);
                break;
            }
            if (vm->continuing) {
                if (loop_consume_continue(vm, n) < 0) { if (async_loop) iter_close_async(vm, iter, 0); else iter_close(vm, iter, 0); break; }
            }
            if (++guard > 100000000L) { vm_error(vm, "infinite iterable guard"); break; }
        }
        if (vm->breaking) loop_consume_break(vm, n);
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = 1;
        return V;
    }
    case N_CLASS: {
        Obj *proto = obj_new(OBJ_OBJECT);
        proto->proto = vm->object_proto;
        Obj *super = NULL;
        int extends_null = 0;
        if (n->a) {
            Value sv = eval(vm, env, n->a);
            if (vm_stopped(vm)) return v_undef();
            if (sv.t == V_NULL) {
                extends_null = 1;
                proto->proto = NULL;
                proto->proto_is_null_explicit = 1;
            } else if (value_is_constructor(sv)) {
                super = sv.u.o;
                Value pv = get_property(vm, sv, "prototype");
                if (vm_stopped(vm)) return v_undef();
                if (pv.t == V_OBJ) proto->proto = pv.u.o;
                else if (pv.t == V_NULL) { proto->proto = NULL; proto->proto_is_null_explicit = 1; }
                else {
                    vm_throw_type(vm, "Class extends value does not have valid prototype property");
                    return v_undef();
                }
            } else {
                vm_throw_type(vm, "Class extends value is not a constructor or null");
                return v_undef();
            }
        }
        Node *ctor_node = NULL;
        int has_ctor = 0;
        for (int i = 0; i < n->list.len; i++) {
            Node *prop = n->list.items[i];
            if (prop->flags & (16 | 128 | 256)) continue;
            if (!(prop->flags & 1) && prop->str && !strcmp(prop->str, "constructor")) { ctor_node = prop->a; has_ctor = 1; break; }
        }
        if (!ctor_node) {
            ctor_node = node_new(N_FUNC);
            ctor_node->str = n->str ? n->str : "";
            ctor_node->flags |= 32;
            ctor_node->a = node_new(N_BLOCK);
        }
        Env *cenv = env_new(env);
        cenv->strict = 1;
        static unsigned long priv_uid = 0;
        for (int i = 0; i < n->list.len; i++) {
            Node *prop = n->list.items[i];
            if ((prop->flags & 128) || !prop->str || prop->str[0] != '#') continue;
            char pk[300];
            snprintf(pk, sizeof(pk), "@priv:%s", prop->str);
            if (!env_find_local(cenv, pk)) {
                char mk[400];
                snprintf(mk, sizeof(mk), "#%s@%lu", prop->str, ++priv_uid);
                env_define(cenv, pk, v_str(mk));
            }
        }
        Obj *ctor = obj_new(OBJ_FUNC);
        ctor->fn_node = ctor_node;
        ctor->source_text = n->source_text ? xstrdup(n->source_text) : NULL;
        ctor->closure = cenv;
        ctor->name = xstrdup(n->str ? n->str : "");
        function_define_meta(ctor, ctor->name, function_node_length(ctor_node));
        ctor->proto = super ? super : vm->function_proto;
        ctor->home_super = super;
        ctor->home_object = proto;
        ctor->is_class = 1;
        ctor->extends_null = extends_null;
        if ((super || extends_null) && !has_ctor) ctor->default_derived = 1;
        obj_set(ctor, "prototype", v_obj(proto));
        { Prop *cp = obj_find_prop(ctor, "prototype"); if (cp) { cp->enumerable = 0; cp->configurable = 0; cp->writable = 0; } }
        obj_set(proto, "constructor", v_obj(ctor));
        { Prop *cc = obj_find_prop(proto, "constructor"); if (cc) cc->enumerable = 0; }
        if (n->str) env_define(cenv, n->str, v_obj(ctor));
        Env *senv = env_new(cenv);
        senv->is_function = 1; senv->strict = 1;
        env_define(senv, "this", v_obj(ctor));
        env_define(senv, "@new.target", v_undef());
        {
            Obj *sup = obj_new(OBJ_NATIVE);
            sup->proto = NULL;
            sup->native_id = B_SUPER;
            sup->super_ctor = super;
            sup->bound_this = v_obj(ctor);
            sup->proto = ctor->proto;
            env_define(senv, "super", v_obj(sup));
        }
        Obj *field_list = obj_new(OBJ_ARRAY);
        Obj *pre_list = obj_new(OBJ_ARRAY);
        for (int i = 0; i < n->list.len; i++) {
            Node *prop = n->list.items[i];
            if (prop->flags & 256) {
                int sr = vm->returning, sb = vm->breaking, sc = vm->continuing;
                Value sv = vm->ret;
                vm->returning = vm->breaking = vm->continuing = 0; vm->ret = v_undef();
                eval_stmt(vm, senv, prop->a);
                vm->returning = sr; vm->breaking = sb; vm->continuing = sc; vm->ret = sv;
                if (vm_stopped(vm)) return v_undef();
                continue;
            }
            int computed = (prop->flags & 128) != 0;
            char *owned_key = NULL;
            char *priv_key = NULL;
            const char *key = prop->str ? prop->str : "";
            if (computed) {
                Value kv = prop->b ? eval(vm, cenv, prop->b) : v_undef();
                if (vm_stopped(vm)) return v_undef();
                owned_key = value_to_property_key(vm, kv);
                key = owned_key;
            } else if (key[0] == '#') {
                const char *mk = priv_resolve(vm, cenv, key);
                if (!mk) { free(owned_key); return v_undef(); }
                priv_key = xstrdup(mk);
                key = priv_key;
            }
            int is_private = priv_key != NULL;
            if ((prop->flags & 1) && computed && !is_private && !strcmp(key, "prototype")) {
                free(owned_key); free(priv_key);
                vm_throw_type(vm, "Classes may not have a static property named 'prototype'");
                return v_undef();
            }
            if (!computed && !(prop->flags & 1) && !is_private && !strcmp(key, "constructor")) { free(owned_key); free(priv_key); continue; }
            if (prop->flags & 16) {
                if (prop->flags & 1) {
                    Value sv = eval(vm, senv, prop->a);
                    if (vm_stopped(vm)) { free(owned_key); free(priv_key); return v_undef(); }
                    if (is_private) priv_define_data(ctor, key, sv, 1);
                    else copy_define_data(ctor, key, sv);
                } else {
                    Node *ret = node_new(N_RETURN); ret->a = prop->a;
                    Node *body = node_new(N_BLOCK); list_push(&body->list, ret);
                    Node *fnode = node_new(N_FUNC); fnode->a = body; fnode->str = xstrdup(key);
                    fnode->flags |= 32;
                    Obj *initfn = obj_new(OBJ_FUNC);
                    initfn->fn_node = fnode; initfn->closure = cenv; initfn->name = xstrdup(key);
                    function_define_meta(initfn, key, 0);
                    initfn->home_super = super; initfn->home_object = proto;
                    initfn->proto = vm->function_proto;
                    Obj *pair = obj_new(OBJ_ARRAY);
                    array_push_raw(pair, v_str(is_private ? "pf" : "f"));
                    array_push_raw(pair, v_str(key));
                    array_push_raw(pair, v_obj(initfn));
                    array_push_raw(field_list, v_obj(pair));
                }
                free(owned_key); free(priv_key);
                continue;
            }
            Obj *m = obj_new(OBJ_FUNC);
            m->fn_node = prop->a;
            m->source_text = prop->a && prop->a->source_text ? xstrdup(prop->a->source_text) : NULL;
            m->closure = cenv;
            m->name = xstrdup(key);
            {
                const char *base = is_private ? prop->str : key;
                char mnbuf[600];
                if (prop->flags & 4) snprintf(mnbuf, sizeof(mnbuf), "get %s", base ? base : "");
                else if (prop->flags & 8) snprintf(mnbuf, sizeof(mnbuf), "set %s", base ? base : "");
                else snprintf(mnbuf, sizeof(mnbuf), "%s", base ? base : "");
                function_define_meta(m, mnbuf, function_node_length(prop->a));
            }
            m->home_super = super;
            int m_async, m_gen;
            { Node *mn = prop->a; m_async = mn && (mn->flags & 8); m_gen = mn && (mn->flags & 16);
              if (m_async && m_gen) m->proto = get_async_generator_function_proto(vm);
              else if (m_gen) m->proto = get_generator_function_proto(vm);
              else if (m_async) m->proto = get_async_function_proto(vm);
              else m->proto = vm->function_proto; }
            if (m_gen) {
                /* Generator and async-generator methods (unlike other methods)
                   carry a non-enumerable, non-configurable, writable prototype. */
                Obj *mproto = obj_new(OBJ_OBJECT);
                mproto->proto = m_async ? get_async_generator_proto(vm) : get_generator_proto(vm);
                obj_set(mproto, "constructor", v_obj(m));
                { Prop *mcp = obj_find_prop(mproto, "constructor"); if (mcp) mcp->enumerable = 0; }
                obj_set(m, "prototype", v_obj(mproto));
                { Prop *mpp = obj_find_prop(m, "prototype"); if (mpp) { mpp->enumerable = 0; mpp->configurable = 0; mpp->writable = 1; } }
            }
            Obj *target = (prop->flags & 1) ? ctor : proto;
            m->home_object = target;
            if (is_private) {
                if (prop->flags & 1) {
                    if (prop->flags & 4) priv_define_accessor(ctor, key, v_obj(m), v_undef());
                    else if (prop->flags & 8) priv_define_accessor(ctor, key, v_undef(), v_obj(m));
                    else priv_define_data(ctor, key, v_obj(m), 0);
                } else {
                    Obj *pair = obj_new(OBJ_ARRAY);
                    const char *kind = (prop->flags & 4) ? "pg" : (prop->flags & 8) ? "ps" : "pm";
                    array_push_raw(pair, v_str(kind));
                    array_push_raw(pair, v_str(key));
                    array_push_raw(pair, v_obj(m));
                    array_push_raw(pre_list, v_obj(pair));
                }
            } else if (prop->flags & 4) {
                obj_define_accessor(target, key, v_obj(m), v_undef());
            } else if (prop->flags & 8) {
                obj_define_accessor(target, key, v_undef(), v_obj(m));
            } else {
                copy_define_data(target, key, v_obj(m));
            }
            if (!is_private) { Prop *mp = obj_find_prop(target, key); if (mp) mp->enumerable = 0; }
            free(owned_key); free(priv_key);
        }
        if (pre_list->len || field_list->len) {
            Obj *all_fields = obj_new(OBJ_ARRAY);
            for (int i = 0; i < pre_list->len; i++) array_push_raw(all_fields, pre_list->items[i]);
            for (int i = 0; i < field_list->len; i++) array_push_raw(all_fields, field_list->items[i]);
            obj_set(ctor, "__class_fields", v_obj(all_fields));
            { Prop *fp = obj_find_prop(ctor, "__class_fields"); if (fp) fp->enumerable = 0; }
        }
        if (n->str && (n->flags & 1)) {
            env_define(env, n->str, v_obj(ctor));
            if (env == vm->global) {
                Binding *cb = env_find_local(env, n->str);
                if (cb) cb->is_lexical = 1;
            }
        }
        if (n->flags & 1) return v_undef(); /* ClassDeclaration has empty completion */
        if (out_has) *out_has = 1;
        return v_obj(ctor);
    }
    case N_THROW: {
        Value ev = n->a ? eval(vm, env, n->a) : v_undef();
        if (!vm_stopped(vm)) {
            vm->thrown = ev;
            vm->throwing = 1;
        }
        return v_undef();
    }
    case N_TRY: {
        int ch = 0;
        Value cv = eval_stmt_c(vm, env, n->a, &ch);
        if (vm->throwing && !vm->gen_return_pending && (n->flags & 1) && !vm->failed) {
            Value ex = vm->thrown;
            vm->throwing = 0;
            vm->thrown = v_undef();
            Env *cenv = env_new(env);
            if (n->d) bind_pattern(vm, cenv, n->d, ex, 1);
            else if (n->str) env_define(cenv, n->str, ex);
            ch = 0; cv = v_undef();
            if (!vm_stopped(vm)) cv = eval_stmt_c(vm, cenv, n->b, &ch);
        }
        if (n->flags & 2) {
            int sr = vm->returning, sb = vm->breaking, sc = vm->continuing, st = vm->throwing;
            int sgp = vm->gen_return_pending;
            Value sret = vm->ret, sth = vm->thrown;
            vm->returning = vm->breaking = vm->continuing = vm->throwing = 0;
            vm->gen_return_pending = 0;
            vm->ret = v_undef();
            vm->thrown = v_undef();
            int fh = 0;
            Value fv = eval_stmt_c(vm, env, n->c, &fh);
            if (!vm->failed &&
                !(vm->returning || vm->breaking || vm->continuing || vm->throwing)) {
                vm->returning = sr; vm->breaking = sb; vm->continuing = sc;
                vm->throwing = st; vm->gen_return_pending = sgp;
                vm->ret = sret; vm->thrown = sth;
            } else {
                cv = fh ? fv : v_undef();
                ch = 1;
            }
        }
        if (vm_stopped(vm)) return v_undef();
        if (!ch) cv = v_undef();
        if (out_has) *out_has = 1;
        return cv;
    }
    case N_RETURN:
        vm->ret = n->a ? eval(vm, env, n->a) : v_undef();
        vm->returning = 1;
        return vm->ret;
    case N_LABEL: {
        int ch = 0;
        Value cv = eval_stmt_c(vm, env, n->a, &ch);
        if (vm->breaking && n->str && !strcmp(n->str, vm->break_label)) { vm->breaking = 0; vm->break_label[0] = 0; }
        if (vm_stopped(vm)) return v_undef();
        if (out_has) *out_has = ch;
        return cv;
    }
    case N_BREAK: vm->breaking = 1; vm->break_label[0] = 0; if (n->str) { strncpy(vm->break_label, n->str, 63); vm->break_label[63] = 0; } return v_undef();
    case N_CONTINUE: vm->continuing = 1; vm->cont_label[0] = 0; if (n->str) { strncpy(vm->cont_label, n->str, 63); vm->cont_label[63] = 0; } return v_undef();
    default:
        return eval(vm, env, n);
    }
}

static Value eval_stmt(VM *vm, Env *env, Node *n) {
    int has = 0;
    return eval_stmt_c(vm, env, n, &has);
}

static Value gen_delegate_done_value(VM *vm, Value step, int is_async) {
    Value v = get_property(vm, step, "value");
    if (vm_stopped(vm)) return v_undef();
    if (is_async) {
        v = gen_await_value(vm, v);
        if (vm_stopped(vm) || vm->throwing) return v_undef();
    }
    return v;
}
static Value gen_delegate(VM *vm, Value iterable) {
    GenState *cg = (GenState *)vm->cur_gen;
    int is_async = cg && cg->is_async;
    Value it;
    if (is_async) {
        if (!iter_open_async(vm, iterable, &it)) return v_undef();
    } else {
        if (!iter_open(vm, iterable, &it)) return v_undef();
    }
    Value nextMethod = get_property(vm, it, "next");
    if (vm_stopped(vm)) return v_undef();
    if (!value_is_callable(nextMethod)) { vm_throw_type(vm, "iterator next is not a function"); return v_undef(); }
    int first = 1;
    Value send = v_undef();
    for (long guard = 0; guard < 10000000L; guard++) {
        Value step;
        if (first) {
            first = 0;
            step = call_value(vm, nextMethod, it, 0, NULL);
        } else {
            Value arg = send;
            step = call_value(vm, nextMethod, it, 1, &arg);
        }
        if (vm_stopped(vm)) return v_undef();
        if (is_async) { step = gen_await_value(vm, step); if (vm_stopped(vm) || vm->throwing) return v_undef(); }
        if (step.t != V_OBJ) { vm_throw_type(vm, "iterator result is not an object"); return v_undef(); }
        Value dv = get_property(vm, step, "done");
        if (vm_stopped(vm)) return v_undef();
        if (value_to_bool(dv)) return gen_delegate_done_value(vm, step, is_async);
        Value yv = get_property(vm, step, "value");
        if (vm_stopped(vm)) return v_undef();
        for (;;) {
            Value out = gen_yield(vm, yv);
            if (!vm->throwing) { send = out; break; }
            if (vm->failed) return v_undef();
            if (!vm->gen_return_pending) {
                Value ev = vm->thrown;
                vm->throwing = 0; vm->thrown = v_undef();
                Value throwMethod = get_property(vm, it, "throw");
                if (vm_stopped(vm)) return v_undef();
                if (throwMethod.t == V_UNDEF || throwMethod.t == V_NULL) {
                    iter_close(vm, it, 0);
                    if (vm_stopped(vm)) return v_undef();
                    vm_throw_type(vm, "The iterator does not provide a 'throw' method.");
                    return v_undef();
                }
                if (!value_is_callable(throwMethod)) { vm_throw_type(vm, "iterator throw is not a function"); return v_undef(); }
                step = call_value(vm, throwMethod, it, 1, &ev);
                if (vm_stopped(vm)) return v_undef();
                if (is_async) { step = gen_await_value(vm, step); if (vm_stopped(vm) || vm->throwing) return v_undef(); }
                if (step.t != V_OBJ) { vm_throw_type(vm, "iterator result is not an object"); return v_undef(); }
                Value tdv = get_property(vm, step, "done");
                if (vm_stopped(vm)) return v_undef();
                if (value_to_bool(tdv)) return gen_delegate_done_value(vm, step, is_async);
                yv = get_property(vm, step, "value");
                if (vm_stopped(vm)) return v_undef();
                continue;
            } else {
                Value rv = vm->thrown;
                vm->throwing = 0; vm->thrown = v_undef(); vm->gen_return_pending = 0;
                Value returnMethod = get_property(vm, it, "return");
                if (vm_stopped(vm)) return v_undef();
                if (returnMethod.t == V_UNDEF || returnMethod.t == V_NULL) {
                    vm->thrown = rv; vm->throwing = 1; vm->gen_return_pending = 1;
                    return v_undef();
                }
                if (!value_is_callable(returnMethod)) { vm_throw_type(vm, "iterator return is not a function"); return v_undef(); }
                step = call_value(vm, returnMethod, it, 1, &rv);
                if (vm_stopped(vm)) return v_undef();
                if (is_async) { step = gen_await_value(vm, step); if (vm_stopped(vm) || vm->throwing) return v_undef(); }
                if (step.t != V_OBJ) { vm_throw_type(vm, "iterator result is not an object"); return v_undef(); }
                Value rdv = get_property(vm, step, "done");
                if (vm_stopped(vm)) return v_undef();
                if (value_to_bool(rdv)) {
                    Value rval = gen_delegate_done_value(vm, step, is_async);
                    if (vm_stopped(vm)) return v_undef();
                    if (vm->throwing) return v_undef();
                    vm->thrown = rval; vm->throwing = 1; vm->gen_return_pending = 1;
                    return v_undef();
                }
                yv = get_property(vm, step, "value");
                if (vm_stopped(vm)) return v_undef();
                continue;
            }
        }
    }
    return v_undef();
}

static Value module_import_meta(VM *vm, Env *env);
static Value module_dynamic_import_from(VM *vm, Env *env, Value spec);
static Value module_dynamic_import_from_ex(VM *vm, Env *env, Value spec, Value options);
static Value eval(VM *vm, Env *env, Node *n) {
    if (!n || vm_stopped(vm)) return v_undef();
    switch (n->kind) {
    case N_NUM: return v_num(n->num);
    case N_BIGINT: return bigint_from_cstr(vm, n->str ? n->str : "0", NULL);
    case N_STR: return v_str(n->str ? n->str : "");
    case N_REGEX: {
        const char *flags = (n->a && n->a->kind == N_STR && n->a->str) ? n->a->str : "";
        Obj *re = make_regexp(vm, n->str ? n->str : "", flags);
        return vm_stopped(vm) ? v_undef() : v_obj(re);
    }
    case N_TEMPLATE: {
        Buf b; buf_init(&b);
        for (int i = 0; i < n->list.len; i++) {
            Value part = eval(vm, env, n->list.items[i]);
            if (vm_stopped(vm)) return v_undef();
            Value pv = value_to_primitive(vm, part, 2);
            if (vm_stopped(vm)) return v_undef();
            if (value_is_symbol(vm, pv)) {
                vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a string");
                return v_undef();
            }
            char *s = value_to_cstring(vm, pv);
            if (vm_stopped(vm)) { free(s); return v_undef(); }
            buf_append(&b, s);
            free(s);
        }
        return v_str_take(buf_take(&b));
    }
    case N_BOOL: return v_bool((int)n->num);
    case N_NULL: return v_null();
    case N_UNDEF: return v_undef();
    case N_YIELD: {
        Value yv = n->a ? eval(vm, env, n->a) : v_undef();
        if (vm_stopped(vm)) return v_undef();
        if (n->flags & 1) {
            if (vm->cur_gen) return gen_delegate(vm, yv);
            return yv;
        }
        if (vm->cur_gen) return gen_yield(vm, yv);
        return yv;
    }
    case N_IMPORT_META: return module_import_meta(vm, env);
    case N_DYNAMIC_IMPORT: {
        Value sv = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        Value optv = v_undef();
        if (n->b) {
            optv = eval(vm, env, n->b);
            if (vm_stopped(vm)) return v_undef();
        }
        return module_dynamic_import_from_ex(vm, env, sv, optv);
    }
    case N_THIS: {
        return env_get_this_checked(vm, env);
    }
    case N_NEW_TARGET: return env_get(env, "@new.target");
    case N_IDENT:
        return env_get_checked(env, n->str, 0);
    case N_ARRAY: {
        Obj *a = obj_new(OBJ_ARRAY);
        a->proto = vm->array_proto;
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            Node *item = n->list.items[i];
            if (item->kind == N_UNDEF && item->flags == 3) { array_push_hole_raw(a); continue; }
            Value v = eval(vm, env, item->kind == N_SPREAD ? item->a : item);
            if (vm_stopped(vm)) return v_undef();
            if (item->kind == N_SPREAD) spread_values(vm, a, v);
            else array_push_raw(a, v);
        }
        return v_obj(a);
    }
    case N_OBJECT: {
        Obj *o = obj_new(OBJ_OBJECT);
        o->proto = vm->object_proto;
        for (int i = 0; i < n->list.len && !vm_stopped(vm); i++) {
            Node *p = n->list.items[i];
            if (p->flags & 2) {
                Value v = eval(vm, env, p->a);
                if (vm_stopped(vm)) return v_undef();
                if (!copy_data_properties(vm, o, v, NULL)) return v_undef();
                continue;
            }
            char *owned_key = NULL;
            const char *key = p->str;
            if (p->flags & 16) {
                Value kv = p->b ? eval(vm, env, p->b) : v_undef();
                if (vm_stopped(vm)) return v_undef();
                owned_key = value_to_property_key(vm, kv);
                key = owned_key;
            }
            if ((p->flags & 1) && !(p->flags & 16) && key && !strcmp(key, "__proto__")) {
                Value pv = eval(vm, env, p->a);
                if (vm_stopped(vm)) { free(owned_key); return v_undef(); }
                if (pv.t == V_OBJ) { o->proto = pv.u.o; o->proto_is_null_explicit = 0; }
                else if (pv.t == V_NULL) { o->proto = NULL; o->proto_is_null_explicit = 1; }
                free(owned_key);
                continue;
            }
            Value v = eval(vm, env, p->a);
            if (vm_stopped(vm)) { free(owned_key); return v_undef(); }
            if (p->a && p->a->kind == N_FUNC && (p->a->flags & 64)) {
                char mnbuf[600];
                if (p->flags & 4) snprintf(mnbuf, sizeof(mnbuf), "get %s", key ? key : "");
                else if (p->flags & 8) snprintf(mnbuf, sizeof(mnbuf), "set %s", key ? key : "");
                else snprintf(mnbuf, sizeof(mnbuf), "%s", key ? key : "");
                function_set_meta_name(v, mnbuf);
            } else if (p->a && ((p->a->kind == N_FUNC && !(p->a->flags & 64) && !p->a->str) || (p->a->kind == N_CLASS && !p->a->str)))
                function_try_infer_name(v, key);
            if ((p->flags & 4) || (p->flags & 8) || (p->a && p->a->kind == N_FUNC && (p->a->flags & 64))) {
                if (v.t == V_OBJ && v.u.o->type == OBJ_FUNC) v.u.o->home_object = o;
            }
            if (p->flags & 4) obj_define_accessor(o, key, v, v_undef());
            else if (p->flags & 8) obj_define_accessor(o, key, v_undef(), v);
            else copy_define_data(o, key, v);
            free(owned_key);
        }
        return v_obj(o);
    }
    case N_FUNC: return make_function(n, env);
    case N_MEMBER: {
        Value base = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        if ((n->flags & 2) && (base.t == V_UNDEF || base.t == V_NULL)) return v_undef();
        if (n->str && n->str[0] == '#') return priv_get_value(vm, base, env, n->str);
        if (is_super_base(base)) {
            Value recv = env_get_this_checked(vm, env);
            if (vm_stopped(vm)) return v_undef();
            return get_property_receiver(vm, base, n->str, recv);
        }
        return get_property(vm, base, n->str);
    }
    case N_INDEX: {
        Value base = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        if ((n->flags & 2) && (base.t == V_UNDEF || base.t == V_NULL)) return v_undef();
        Value idx = eval(vm, env, n->b);
        if (vm_stopped(vm)) return v_undef();
        char *k = value_to_property_key(vm, idx);
        Value r;
        if (is_super_base(base)) {
            Value recv = env_get_this_checked(vm, env);
            r = vm_stopped(vm) ? v_undef() : get_property_receiver(vm, base, k, recv);
        } else r = get_property(vm, base, k);
        free(k);
        return r;
    }
    case N_UNARY: {
        if (n->op == OP_TYPEOF) {
            Value v;
            if (n->a && n->a->kind == N_IDENT) {
                v = env_get_checked(env, n->a->str, 1);
                if (vm_stopped(vm)) return v_undef();
            } else {
                v = eval(vm, env, n->a);
                if (vm_stopped(vm)) return v_undef();
            }
            const char *t = "undefined";
            switch (v.t) {
            case V_UNDEF: t = "undefined"; break;
            case V_NULL: t = "object"; break;
            case V_BOOL: t = "boolean"; break;
            case V_NUM: t = "number"; break;
            case V_STR: t = "string"; break;
            case V_OBJ:
                if (v.u.o->type == OBJ_SYMBOL) t = "symbol";
                else if (obj_has(v.u.o, "__bigint")) t = "bigint";
                else if (v.u.o->type == OBJ_PROXY) t = value_is_callable(v) ? "function" : "object";
                else t = (v.u.o->type == OBJ_FUNC || v.u.o->type == OBJ_NATIVE) ? "function" : "object";
                break;
            }
            return v_str(t);
        }
        if (n->op == OP_AWAIT) {
            Value av = eval(vm, env, n->a);
            if (vm_stopped(vm)) return v_undef();
            av = promise_await_value(vm, av);
            if (vm_stopped(vm)) return v_undef();
            if (av.t == V_OBJ && av.u.o->type == OBJ_PROMISE) {
                PromiseData *pd = av.u.o->promise_data;
                if (pd && pd->state == 0) await_pump(vm, pd);
                if (pd && pd->state == 1) return pd->value;
                if (pd && pd->state == 2) {
                    vm->thrown = pd->value; vm->throwing = 1;
                    return v_undef();
                }
                return v_undef();
            }
            return av;
        }
        if (n->op == OP_DELETE) {
            Node *t = n->a;
            if (t->kind == N_MEMBER) {
                Value base = eval(vm, env, t->a);
                if (vm_stopped(vm)) return v_undef();
                if (is_super_base(base)) {
                    vm_throw_named(vm, "ReferenceError", "Unsupported reference to 'super'");
                    return v_undef();
                }
                int r = delete_property_value(vm, base, t->str);
                if (!r && !vm_stopped(vm) && env && env->strict)
                    vm_throw_type(vm, "cannot delete non-configurable property in strict mode");
                return v_bool(r);
            }
            if (t->kind == N_INDEX) {
                Value base = eval(vm, env, t->a);
                if (vm_stopped(vm)) return v_undef();
                if (is_super_base(base)) {
                    vm_throw_named(vm, "ReferenceError", "Unsupported reference to 'super'");
                    return v_undef();
                }
                Value iv = eval(vm, env, t->b);
                if (vm_stopped(vm)) return v_undef();
                char *k = value_to_property_key(vm, iv);
                int r = delete_property_value(vm, base, k);
                free(k);
                if (!r && !vm_stopped(vm) && env && env->strict)
                    vm_throw_type(vm, "cannot delete non-configurable property in strict mode");
                return v_bool(r);
            }
            if (t->kind == N_IDENT) return v_bool(env_delete_identifier(vm, env, t->str));
            return v_bool(1);
        }
        Value v = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        if (n->op == OP_VOID) return v_undef();
        if (n->op == OP_NOT) return v_bool(!value_to_bool(v));
        v = value_to_primitive(vm, v, 1);
        if (vm_stopped(vm)) return v_undef();
        if (value_is_symbol(vm, v)) {
            vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number");
            return v_undef();
        }
        switch (n->op) {
        case OP_BITNOT:
            if (big_is(v)) { char *x = value_to_cstring(vm, v); char *nx = bigint_neg_str(x); free(x); char *r = bigint_add_str(nx, "-1"); free(nx); return bigint_make_str(vm, r); }
            return v_num((double)(~to_int32(value_to_number(v))));
        case OP_NEG:
            if (big_is(v)) { char *x = value_to_cstring(vm, v); Buf b; buf_init(&b); if (x[0] == '-') buf_append(&b, x + 1); else { buf_putc(&b, '-'); buf_append(&b, x); } free(x); return bigint_from_cstr(vm, buf_take(&b), NULL); }
            return v_num(-value_to_number(v));
        case OP_POS:
            if (big_is(v)) { vm_throw_named(vm, "TypeError", "Cannot convert BigInt to number"); return v_undef(); }
            return v_num(value_to_number(v));
        default: return v_undef();
        }
    }
    case N_UPDATE: {
        LValueRef ref;
        if (!eval_lvalue_ref(vm, env, n->a, &ref)) return v_undef();
        Value old = lvalue_get(vm, env, &ref);
        if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
        Value prim = value_to_primitive(vm, old, 1);
        if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
        if (value_is_symbol(vm, prim)) { lvalue_release(&ref); vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number"); return v_undef(); }
        Value nv;
        Value oldval;
        if (big_is(prim)) {
            char *x = value_to_cstring(vm, prim);
            char *r = bigint_add_str(x, n->op == OP_INC ? "1" : "-1");
            free(x);
            nv = bigint_from_cstr(vm, r, NULL);
            oldval = prim;
        } else {
            double d = value_to_number(prim);
            nv = v_num(n->op == OP_INC ? d + 1 : d - 1);
            oldval = v_num(d);
        }
        lvalue_put(vm, env, &ref, nv);
        lvalue_release(&ref);
        return n->flags ? oldval : nv;
    }
    case N_BINARY: {
        if (n->op == OP_IN && n->a && n->a->kind == N_STR && n->a->str && (n->a->flags & 128)) {
            Value rhs = eval(vm, env, n->b);
            if (vm_stopped(vm)) return v_undef();
            int has = priv_in_value(vm, env, n->a->str, rhs);
            if (vm_stopped(vm)) return v_undef();
            return v_bool(has);
        }
        if (n->op == OP_COMMA) { eval(vm, env, n->a); if (vm_stopped(vm)) return v_undef(); return eval(vm, env, n->b); }
        if (n->op == OP_AND) {
            Value l = eval(vm, env, n->a);
            if (!value_to_bool(l)) return l;
            return eval(vm, env, n->b);
        }
        if (n->op == OP_OR) {
            Value l = eval(vm, env, n->a);
            if (value_to_bool(l)) return l;
            return eval(vm, env, n->b);
        }
        if (n->op == OP_NULLISH) {
            Value l = eval(vm, env, n->a);
            if (l.t != V_NULL && l.t != V_UNDEF) return l;
            return eval(vm, env, n->b);
        }
        Value l = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        Value r = eval(vm, env, n->b);
        if (vm_stopped(vm)) return v_undef();
        return apply_binop(vm, n->op, l, r);
    }
    case N_ASSIGN: {
        if (n->a && (n->a->kind == N_ARRAY || n->a->kind == N_OBJECT)) {
            Value r0 = eval(vm, env, n->b);
            if (vm_stopped(vm)) return v_undef();
            set_lvalue(vm, env, n->a, r0);
            return r0;
        }
        LValueRef ref;
        if (!eval_lvalue_ref(vm, env, n->a, &ref)) return v_undef();
        if (n->op == OP_AND || n->op == OP_OR || n->op == OP_NULLISH) {
            Value old = lvalue_get(vm, env, &ref);
            if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
            int skip = n->op == OP_AND ? !value_to_bool(old)
                     : n->op == OP_OR ? value_to_bool(old)
                     : (old.t != V_NULL && old.t != V_UNDEF);
            if (skip) { lvalue_release(&ref); return old; }
            Value r = eval(vm, env, n->b);
            if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
            lvalue_put(vm, env, &ref, r);
            lvalue_release(&ref);
            return r;
        }
        Value old = v_undef();
        if (n->op != OP_NONE) {
            old = lvalue_get(vm, env, &ref);
            if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
        }
        Value r = eval(vm, env, n->b);
        if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
        if (n->op == OP_NONE && n->a && n->a->kind == N_IDENT && n->a->str)
            function_try_infer_name(r, n->a->str);
        if (n->op != OP_NONE) {
            r = apply_binop(vm, n->op, old, r);
            if (vm_stopped(vm)) { lvalue_release(&ref); return v_undef(); }
        }
        lvalue_put(vm, env, &ref, r);
        lvalue_release(&ref);
        return r;
    }
    case N_TERNARY: {
        Value c = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        return value_to_bool(c) ? eval(vm, env, n->b) : eval(vm, env, n->c);
    }
    case N_CALL: return eval_call(vm, env, n);
    case N_TAGGED_TEMPLATE: return eval_tagged_template(vm, env, n);
    case N_NEW: {
        Value callee = eval(vm, env, n->a);
        if (vm_stopped(vm)) return v_undef();
        int argc = 0, hmark = -1;
        Value *argv = eval_args(vm, env, &n->list, &argc, &hmark);
        if (vm_stopped(vm)) { free(argv); return v_undef(); }
        Value r = construct_value(vm, callee, argc, argv, v_undef());
        eval_args_release(argv, hmark);
        return r;
    }
    default:
        return eval_stmt(vm, env, n);
    }
}
