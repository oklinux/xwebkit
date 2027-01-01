static int dom_ci_eq(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 1;
}
static Value make_simple_style(VM *vm);
static void attrs_sync(Obj *at) { if (!at) return; int n = 0; for (Prop *pp = at->props; pp; pp = pp->next) if (pp->key && pp->key[0] != '_' && !pp->accessor && pp->val.t == V_STR) n++; obj_set(at, "length", v_num(n)); }
static void attrs_init(Obj *at) { if (!at) return; if (obj_get(at, "item").t == V_UNDEF) { def_native(at, "item", B_ATTR_ITEM); def_native(at, "getNamedItem", B_ATTR_GETNAMED); def_native(at, "removeNamedItem", B_ATTR_RMNAMED); attrs_sync(at); } }
static int attrs_remove(Obj *at, const char *key) {
    if (!at || !key) return 0;
    Prop **pp = &at->props;
    while (*pp) {
        if (strcmp((*pp)->key, key) == 0) {
            Prop *dead = *pp;
            *pp = dead->next;
            free(dead->key);
            free(dead);
            if (at->attr_cache) { Value oldAttr = obj_get(at->attr_cache, key); if (oldAttr.t == V_OBJ) obj_set(oldAttr.u.o, "ownerElement", v_null()); obj_set(at->attr_cache, key, v_undef()); }
            attrs_sync(at);
            return 1;
        }
        pp = &(*pp)->next;
    }
    return 0;
}
static void mut_notify(VM *vm, const char *type, Value target, Value added, Value removed, const char *attr_name);
static char *dataset_prop_to_attr(const char *key) {
    size_t cap = strlen(key) * 2 + 8;
    char *out = xmalloc(cap);
    size_t j = 0;
    memcpy(out, "data-", 5);
    j = 5;
    for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
        if (j + 3 >= cap) { cap *= 2; out = xrealloc(out, cap); }
        if (isupper(*p)) { out[j++] = '-'; out[j++] = (char)tolower(*p); }
        else out[j++] = (char)*p;
    }
    out[j] = '\0';
    return out;
}
static int dataset_valid_key(const char *key) {
    if (!key || !*key || is_symbol_key(key)) return 0;
    for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
        if (*p <= ' ' || *p == 127) return 0;
    }
    return 1;
}
static int dataset_find_attr(VM *vm, Obj *element, const char *attr, Value *out) {
    Value attrs = get_property(vm, v_obj(element), "attributes");
    if (attrs.t != V_OBJ) return 0;
    Prop *pr = obj_find_prop(attrs.u.o, attr);
    if (!pr || pr->val.t == V_UNDEF || pr->val.t == V_NULL) return 0;
    if (out) *out = pr->val;
    return 1;
}
static int dataset_named_get(VM *vm, Obj *ds, const char *key, Value *out) {
    if (!ds || !ds->dataset_owner || !dataset_valid_key(key)) return 0;
    char *attr = dataset_prop_to_attr(key);
    int found = dataset_find_attr(vm, ds->dataset_owner, attr, out);
    free(attr);
    return found;
}
static int dataset_named_set(VM *vm, Obj *ds, const char *key, Value value) {
    if (!ds || !ds->dataset_owner || !dataset_valid_key(key)) return 0;
    Obj *element = ds->dataset_owner;
    char *attr = dataset_prop_to_attr(key);
    Value attrs = get_property(vm, v_obj(element), "attributes");
    if (attrs.t != V_OBJ) {
        attrs = v_obj(obj_new(OBJ_OBJECT));
        obj_set(element, "attributes", attrs);
    }
    attrs_init(attrs.u.o);
    char *text = value_to_cstring(vm, value);
    obj_set(attrs.u.o, attr, v_str(text ? text : ""));
    free(text);
    attrs_sync(attrs.u.o);
    mut_notify(vm, "attributes", v_obj(element), v_undef(), v_undef(), attr);
    free(attr);
    return 1;
}
static int dataset_named_delete(VM *vm, Obj *ds, const char *key) {
    if (!ds || !ds->dataset_owner || !dataset_valid_key(key)) return 0;
    Obj *element = ds->dataset_owner;
    char *attr = dataset_prop_to_attr(key);
    Value attrs = get_property(vm, v_obj(element), "attributes");
    if (attrs.t == V_OBJ && attrs_remove(attrs.u.o, attr))
        mut_notify(vm, "attributes", v_obj(element), v_undef(), v_undef(), attr);
    free(attr);
    return 1;
}
static void dataset_collect_keys(VM *vm, Obj *ds, Obj *out) {
    if (!ds || !ds->dataset_owner || !out) return;
    Value attrs = get_property(vm, v_obj(ds->dataset_owner), "attributes");
    if (attrs.t != V_OBJ) return;
    for (Prop *pr = attrs.u.o->props; pr; pr = pr->next) {
        const char *name = pr->key;
        if (!name || strncmp(name, "data-", 5) != 0 || strlen(name) <= 5 || pr->val.t != V_STR) continue;
        int valid = 1;
        for (const char *p = name + 5; *p; p++) if (isupper((unsigned char)*p)) { valid = 0; break; }
        if (!valid) continue;
        size_t cap = strlen(name + 5) + 1;
        char *camel = xmalloc(cap);
        size_t j = 0;
        for (size_t i = 5; name[i]; i++) {
            if (name[i] == '-' && islower((unsigned char)name[i + 1])) {
                camel[j++] = (char)toupper((unsigned char)name[++i]);
            } else {
                camel[j++] = name[i];
            }
        }
        camel[j] = '\0';
        array_push_raw(out, v_str_take(camel));
    }
}
static int dataset_has_member(VM *vm, Obj *o, const char *key) {
    if (!o || !o->dataset_owner || !dataset_valid_key(key)) return 0;
    char *attr = dataset_prop_to_attr(key);
    int found = dataset_find_attr(vm, o->dataset_owner, attr, NULL);
    free(attr);
    return found;
}
static void copy_own_enumerable(VM *vm, Obj *dst, Value src, int use_setter) {
    if (!dst || vm_stopped(vm)) return;
    if (src.t == V_STR) {
        const char *str = src.u.s ? src.u.s : "";
        for (size_t i = 0; str[i]; i++) {
            char key[32]; snprintf(key, sizeof(key), "%zu", i);
            char val[2] = { str[i], 0 };
            if (use_setter) set_property(vm, v_obj(dst), key, v_str(val));
            else obj_set(dst, key, v_str(val));
        }
        return;
    }
    if (src.t != V_OBJ) return;
    Obj *o = src.u.o;
    if (o->dataset_owner) {
        Obj *keys = obj_new(OBJ_ARRAY);
        dataset_collect_keys(vm, o, keys);
        for (int i = 0; i < keys->len; i++) {
            const char *key = keys->items[i].u.s;
            Value val = get_property(vm, src, key);
            if (vm_stopped(vm)) break;
            if (use_setter) set_property(vm, v_obj(dst), key, val);
            else obj_set(dst, key, val);
        }
        return;
    }
    if (o->type == OBJ_ARRAY) {
        for (int i = 0; i < o->len; i++) {
            char key[32]; snprintf(key, sizeof(key), "%d", i);
            if (use_setter) set_property(vm, v_obj(dst), key, o->items[i]);
            else obj_set(dst, key, o->items[i]);
        }
    }
    for (Prop *pr = o->props; pr; pr = pr->next) {
        if (!pr->key || is_symbol_key(pr->key)) continue;
        Value val = pr->accessor ? get_property(vm, src, pr->key) : pr->val;
        if (vm_stopped(vm)) break;
        if (use_setter) set_property(vm, v_obj(dst), pr->key, val);
        else obj_set(dst, pr->key, val);
    }
}
static Value dom_new_node(int type, const char *name) {
    Obj *n = obj_new(OBJ_OBJECT);
    if (g_vm) { if (type == 1) n->proto = g_vm->html_proto ? g_vm->html_proto : g_vm->element_proto; else if (type == 2) n->proto = g_vm->attr_proto; else if (type == 3) n->proto = g_vm->text_proto; else if (type == 4) n->proto = g_vm->cdata_proto; else if (type == 7) n->proto = g_vm->pi_proto; else if (type == 8) n->proto = g_vm->comment_proto; else if (type == 10) n->proto = g_vm->doctype_proto; else if (type == 11) n->proto = (name && !strcmp(name, "#shadow-root")) ? g_vm->shadow_proto : g_vm->fragment_proto; else if (type == 9) n->proto = g_vm->document_proto; }
    { const char *nn = (type == 1 || type == 2 || type == 7 || type == 10) ? (name ? name : "") : (type == 3 ? "#text" : (type == 4 ? "#cdata-section" : (type == 8 ? "#comment" : (type == 11 ? (name ? name : "#document-fragment") : "#document")))); obj_set(n, "nodeType", v_num(type)); obj_set(n, "nodeName", v_str(nn)); obj_set(n, "baseURI", v_str("about:blank")); obj_set(n, "nodeValue", v_null()); }
    if (type == 2) { obj_set(n, "name", v_str(name ? name : "")); obj_set(n, "value", v_str("")); obj_set(n, "specified", v_bool(1)); obj_set(n, "ownerElement", v_null()); }
    if (type == 3 || type == 4 || type == 7 || type == 8) obj_set(n, "data", v_str(""));
    if (type == 7) obj_set(n, "target", v_str(name ? name : ""));
    if (type == 10) { obj_set(n, "name", v_str(name ? name : "")); obj_set(n, "publicId", v_str("")); obj_set(n, "systemId", v_str("")); }
    if (type == 1) { obj_set(n, "ownerSVGElement", v_null()); obj_set(n, "viewportElement", v_null()); obj_set(n, "correspondingElement", v_null()); obj_set(n, "correspondingUseElement", v_null()); obj_set(n, "tagName", v_str(name)); obj_set(n, "localName", v_str(name)); obj_set(n, "namespaceURI", v_str("http://www.w3.org/1999/xhtml")); obj_set(n, "prefix", v_null()); if (!strcasecmp(name, "template")) obj_define_accessor(n, "content", make_native_value(B_TPL_CONTENT, "get content"), v_undef()); }
    obj_set(n, "childNodes", v_obj(obj_new(OBJ_ARRAY))); { Value d = g_vm ? env_get(g_vm->global, "document") : v_undef(); obj_set(n, "ownerDocument", d.t == V_OBJ ? d : v_null()); }
    obj_set(n, "parentNode", v_null()); obj_set(n, "shadowRoot", v_null());
    def_native(n, "appendChild", B_DOM_APPEND_CHILD);
    def_native(n, "getElementsByTagName", B_DOM_GETBYTAG);
    def_native(n, "getElementsByClassName", B_DOM_GETBYCLASS);
    def_native(n, "querySelector", B_DOM_QS); if (type == 11) def_native(n, "getElementById", B_DOM_GETBYID);
    def_native(n, "querySelectorAll", B_DOM_QSA);
    def_native(n, "setAttribute", B_DOM_SETATTR);
    def_native(n, "getAttribute", B_DOM_GETATTR);
    def_native(n, "hasAttribute", B_DOM_HASATTR);
    def_native(n, "checkValidity", B_FORM_VALIDATE); def_native(n, "reportValidity", B_FORM_VALIDATE);
    def_native(n, "setCustomValidity", B_FORM_CUSTOM); def_native(n, "select", B_FORM_SELECT);
    def_native(n, "setSelectionRange", B_FORM_SELRANGE); def_native(n, "setRangeText", B_FORM_RANGETEXT);
    def_native(n, "stepUp", B_FORM_STEP); def_native(n, "stepDown", B_FORM_STEPDOWN);
    def_native(n, "insertRow", B_TABLE_ROW); def_native(n, "deleteRow", B_TABLE_ROW);
    def_native(n, "insertCell", B_TABLE_CELL); def_native(n, "deleteCell", B_TABLE_CELL);
    def_native(n, "add", B_SEL_ADD);
    {
        Obj *val = obj_new(OBJ_OBJECT);
        const char *vf[] = { "valueMissing","typeMismatch","patternMismatch","tooLong","tooShort","rangeUnderflow","rangeOverflow","stepMismatch","badInput","customError" };
        for (size_t vi = 0; vi < sizeof(vf)/sizeof(vf[0]); vi++) obj_set(val, vf[vi], v_bool(0));
        obj_set(val, "valid", v_bool(1));
        obj_set(n, "validity", v_obj(val)); obj_set(n, "__customValidity", v_str(""));
    }
    obj_set(n, "name", v_str("")); obj_set(n, "placeholder", v_str("")); obj_set(n, "required", v_bool(0)); obj_set(n, "readOnly", v_bool(0));
    obj_set(n, "pattern", v_str("")); obj_set(n, "min", v_str("")); obj_set(n, "max", v_str("")); obj_set(n, "step", v_str(""));
    obj_set(n, "minLength", v_num(-1)); obj_set(n, "maxLength", v_num(-1)); obj_set(n, "type", v_str("")); obj_set(n, "multiple", v_bool(0));
    obj_set(n, "accept", v_str("")); obj_set(n, "autocomplete", v_str("")); obj_set(n, "autofocus", v_bool(0));
    obj_set(n, "defaultValue", v_str("")); obj_set(n, "defaultChecked", v_bool(0)); obj_set(n, "indeterminate", v_bool(0));
    obj_set(n, "selectionStart", v_num(0)); obj_set(n, "selectionEnd", v_num(0)); obj_set(n, "selectionDirection", v_str("none"));
    obj_set(n, "form", v_null()); obj_set(n, "labels", v_obj(obj_new(OBJ_ARRAY)));
    def_native(n, "removeAttribute", B_DOM_RM_ATTR);
    { Value st = make_simple_style(NULL); obj_set(n, "style", st); }
    { Obj *at = obj_new(OBJ_OBJECT); attrs_init(at); at->attr_owner = n; obj_set(n, "attributes", v_obj(at)); }
    obj_set(n, "id", v_str("")); obj_set(n, "className", v_str(""));
    obj_set(n, "value", v_str("")); obj_set(n, "checked", v_bool(0)); obj_set(n, "disabled", v_bool(0));
    obj_set(n, "src", v_str("")); obj_set(n, "href", v_str("")); obj_set(n, "title", v_str(""));
    obj_set(n, "outerText", v_str("")); obj_set(n, "innerText", v_str("")); obj_set(n, "accessKey", v_str("")); obj_set(n, "tabIndex", v_num(-1));
    obj_set(n, "draggable", v_bool(0)); obj_set(n, "hidden", v_bool(0)); obj_set(n, "lang", v_str("")); obj_set(n, "dir", v_str(""));
    obj_set(n, "spellcheck", v_bool(0)); obj_set(n, "contentEditable", v_str("inherit")); obj_set(n, "isContentEditable", v_bool(0));
    obj_set(n, "offsetWidth", v_num(0)); obj_set(n, "offsetHeight", v_num(0)); obj_set(n, "offsetTop", v_num(0)); obj_set(n, "offsetLeft", v_num(0));
    obj_set(n, "clientWidth", v_num(0)); obj_set(n, "clientHeight", v_num(0)); obj_set(n, "scrollWidth", v_num(0)); obj_set(n, "scrollHeight", v_num(0));
    obj_set(n, "scrollTop", v_num(0)); obj_set(n, "scrollLeft", v_num(0)); obj_set(n, "clientTop", v_num(0)); obj_set(n, "clientLeft", v_num(0)); obj_set(n, "offsetParent", v_null());
    obj_define_accessor(n, "textContent", make_native_value(B_DOM_TEXT_CONTENT_GET, "get textContent"), make_native_value(B_DOM_TEXT_CONTENT_SET, "set textContent"));
    obj_define_accessor(n, "nodeValue", make_native_value(B_NODEVAL_GET, "get nodeValue"), make_native_value(B_NODEVAL_SET, "set nodeValue"));
    obj_define_accessor(n, "innerHTML", make_native_value(B_DOM_HTML_GET, "get innerHTML"), make_native_value(B_DOM_HTML_SET, "set innerHTML"));
    obj_define_accessor(n, "classList", make_native_value(B_DOM_CLASSLIST, "get classList"), v_undef());
    def_native(n, "append", B_DOM_APPEND);
    def_native(n, "prepend", B_DOM_PREPEND);
    def_native(n, "remove", B_DOM_REMOVE_EL);
    def_native(n, "removeChild", B_DOM_REMOVECHILD);
    def_native(n, "insertBefore", B_DOM_INSERTBEFORE);
    if (!(type == 3 || type == 4 || type == 7 || type == 8)) obj_set(n, "length", v_num(0));
    if (!(type == 3 || type == 4)) obj_set(n, "wholeText", v_str(""));
    def_native(n, "replaceChildren", B_DOM_REPLACECHILDREN);
    def_native(n, "contains", B_DOM_CONTAINS);
    def_native(n, "cloneNode", B_DOM_CLONE);
    obj_set(n, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    def_native(n, "replaceWith", B_DOM_REPLACEWITH); def_native(n, "moveBefore", B_DOM_INSERTADJ);
    def_native(n, "before", B_DOM_BEFORE);
    def_native(n, "after", B_DOM_AFTER);
    def_native(n, "closest", B_DOM_CLOSEST);
    def_native(n, "matches", B_DOM_MATCHES); def_native(n, "webkitMatchesSelector", B_DOM_MATCHES); def_native(n, "scrollByLines", B_DOM_NOOP); def_native(n, "scrollByPages", B_DOM_NOOP);
    def_native(n, "getBBox", B_SVG_OP); def_native(n, "getCTM", B_SVG_OP); def_native(n, "getScreenCTM", B_SVG_OP); def_native(n, "getTotalLength", B_SVG_OP); def_native(n, "getPointAtLength", B_SVG_OP); def_native(n, "createSVGPoint", B_SVG_OP); def_native(n, "createSVGMatrix", B_SVG_OP); def_native(n, "createSVGRect", B_SVG_OP); def_native(n, "createSVGTransform", B_SVG_OP); def_native(n, "createSVGTransformFromMatrix", B_SVG_OP); def_native(n, "getTransformToElement", B_SVG_OP);
    def_native(n, "getRootNode", B_DOM_ROOTNODE);
    def_native(n, "hasChildNodes", B_DOM_HASCHILD);
    def_native(n, "isSameNode", B_DOM_ISSAME);
    def_native(n, "isEqualNode", B_DOM_ISEQUAL);
    def_native(n, "compareDocumentPosition", B_DOM_CMDPOS);
    def_native(n, "lookupPrefix", B_DOM_LOOKUPPREFIX);
    def_native(n, "lookupNamespaceURI", B_DOM_LOOKUPNS);
    def_native(n, "isDefaultNamespace", B_DOM_ISDEFAULTNS);
    def_native(n, "attachShadow", B_DOM_ATTACHSHADOW);
    def_native(n, "getAttributeNode", B_DOM_ATTRNODE); def_native(n, "setAttributeNode", B_DOM_SETATTRNODE); def_native(n, "removeAttributeNode", B_DOM_RMATTRNODE);
    def_native(n, "getAttributeNodeNS", B_DOM_ATTRNODE); def_native(n, "setAttributeNodeNS", B_DOM_SETATTRNODE);
    def_native(n, "hasAttributes", B_DOM_HASATTRS); def_native(n, "getElementsByTagNameNS", B_DOM_GETBYTAGNS);
    def_native(n, "attachInternals", B_EL_ATTACHINTERNALS); def_native(n, "requestFullscreen", B_EL_REQFS); def_native(n, "requestPointerLock", B_EL_REQPL); def_native(n, "setPointerCapture", B_EL_SETPC); def_native(n, "releasePointerCapture", B_EL_RELEASEPC); def_native(n, "hasPointerCapture", B_EL_HASPC);
    def_native(n, "scrollBy", B_EL_SCROLL); def_native(n, "scrollTo", B_EL_SCROLL); def_native(n, "scroll", B_EL_SCROLL);
    def_native(n, "showPopover", B_EL_POPOVER); def_native(n, "hidePopover", B_EL_POPOVER); def_native(n, "togglePopover", B_EL_POPOVER);
    def_native(n, "checkVisibility", B_EL_CHECKVIS); def_native(n, "getBoxQuads", B_DOM_RECTS); def_native(n, "computedStyleMap", B_EL_STYLEMAP); def_native(n, "attributeStyleMap", B_EL_STYLEMAP);
    obj_set(n, "part", v_str("")); obj_set(n, "assignedSlot", v_null()); obj_set(n, "slot", v_str(""));
    obj_set(n, "translate", v_bool(1)); obj_set(n, "inert", v_bool(0)); obj_set(n, "nonce", v_str(""));
    obj_set(n, "autocapitalize", v_str("none")); obj_set(n, "enterKeyHint", v_str("")); obj_set(n, "inputMode", v_str(""));
    obj_set(n, "popover", v_null()); obj_set(n, "role", v_null()); obj_set(n, "webkitanimationend", v_null()); obj_set(n, "msMatchesSelector", make_native_value(B_DOM_MATCHES, "msMatchesSelector")); obj_set(n, "invokeTargetElement", v_null()); obj_set(n, "ariaLabel", v_null()); obj_set(n, "ariaHidden", v_null()); obj_set(n, "virtualKeyboardPolicy", v_str("auto")); obj_set(n, "writingSuggestions", v_str("true")); obj_set(n, "popoverTargetElement", v_null()); obj_set(n, "popoverTargetAction", v_str("toggle")); obj_set(n, "commandForElement", v_null()); obj_set(n, "command", v_str("")); obj_set(n, "shadowRootMode", v_null());
    def_native(n, "getAttributeNames", B_DOM_ATTRNAMES);
    def_native(n, "getAnimations", B_DOM_GETANIM);
    def_native(n, "animate", B_DOM_ANIMATE); def_native(n, "setHTMLUnsafe", B_DOM_HTML_SET); def_native(n, "getHTML", B_DOM_HTML_GET); def_native(n, "showPopover", B_EL_SHOWPOP); def_native(n, "hidePopover", B_EL_HIDEPOP); def_native(n, "togglePopover", B_EL_TOGGLEPOP); def_native(n, "show", B_DIALOG_SHOW); def_native(n, "showModal", B_DIALOG_SHOWMODAL); def_native(n, "close", B_DIALOG_CLOSE);
    obj_define_accessor(n, "firstChild", make_native_value(B_DOM_FIRSTCHILD, "get firstChild"), v_undef());
    obj_define_accessor(n, "lastChild", make_native_value(B_DOM_LASTCHILD, "get lastChild"), v_undef());
    obj_define_accessor(n, "nextSibling", make_native_value(B_DOM_NEXTSIB, "get nextSibling"), v_undef());
    obj_define_accessor(n, "previousSibling", make_native_value(B_DOM_PREVSIB, "get previousSibling"), v_undef());
    obj_define_accessor(n, "parentElement", make_native_value(B_DOM_PARENTELEM, "get parentElement"), v_undef());
    obj_define_accessor(n, "children", make_native_value(B_DOM_CHILDREN, "get children"), v_undef());
    obj_define_accessor(n, "childElementCount", make_native_value(B_DOM_CHILDCOUNT, "get childElementCount"), v_undef());
    obj_define_accessor(n, "previousElementSibling", make_native_value(B_DOM_PREVELEMSIB, "get previousElementSibling"), v_undef());
    obj_define_accessor(n, "nextElementSibling", make_native_value(B_DOM_NEXTELEMSIB, "get nextElementSibling"), v_undef());
    obj_define_accessor(n, "firstElementChild", make_native_value(B_DOM_CHILDREN, "get firstElementChild"), v_undef());
    obj_define_accessor(n, "lastElementChild", make_native_value(B_DOM_CHILDREN, "get lastElementChild"), v_undef());
    obj_define_accessor(n, "dataset", make_native_value(B_DOM_DATASET, "get dataset"), v_undef());
    obj_define_accessor(n, "outerHTML", make_native_value(B_DOM_OUTERHTML, "get outerHTML"), v_undef());
    obj_define_accessor(n, "innerText", make_native_value(B_DOM_INNERTEXT, "get innerText"), v_undef());
    obj_define_accessor(n, "isConnected", make_native_value(B_DOM_ISCONNECTED, "get isConnected"), v_undef());
    def_native(n, "toggleAttribute", B_DOM_TOGGLEATTR);
    def_native(n, "replaceChild", B_DOM_REPLACECHILD);
    def_native(n, "insertAdjacentHTML", B_DOM_INSERTADJ);
    def_native(n, "insertAdjacentElement", B_DOM_INSERTADJ);
    def_native(n, "insertAdjacentText", B_DOM_INSERTADJ);
    def_native(n, "scrollIntoView", B_EL_SCROLLINTO); def_native(n, "scrollIntoViewIfNeeded", B_EL_SCROLLINTO);
    def_native(n, "focus", B_DOM_FOCUS);
    def_native(n, "blur", B_DOM_BLUR);
    obj_set(n, "onpointerdown", v_null()); obj_set(n, "onpointerup", v_null()); obj_set(n, "onpointermove", v_null()); obj_set(n, "onpointerover", v_null()); obj_set(n, "onpointerout", v_null()); obj_set(n, "onpointerenter", v_null()); obj_set(n, "onpointerleave", v_null()); obj_set(n, "onpointercancel", v_null()); obj_set(n, "onwheel", v_null()); obj_set(n, "ontouchstart", v_null()); obj_set(n, "ontouchend", v_null()); obj_set(n, "ontouchmove", v_null()); obj_set(n, "ondragstart", v_null()); obj_set(n, "ondrag", v_null()); obj_set(n, "ondragend", v_null()); obj_set(n, "ondragenter", v_null()); obj_set(n, "ondragleave", v_null()); obj_set(n, "ondragover", v_null()); obj_set(n, "ondrop", v_null()); obj_set(n, "oncontextmenu", v_null()); obj_set(n, "onscroll", v_null()); obj_set(n, "onresize", v_null()); obj_set(n, "ontransitionend", v_null()); obj_set(n, "onanimationiteration", v_null());
    obj_set(n, "onclick", v_null()); obj_set(n, "oninput", v_null()); obj_set(n, "onchange", v_null()); obj_set(n, "onsubmit", v_null()); obj_set(n, "onkeydown", v_null()); obj_set(n, "onkeyup", v_null()); obj_set(n, "onmouseover", v_null()); obj_set(n, "onmouseout", v_null()); obj_set(n, "onfocus", v_null()); obj_set(n, "onblur", v_null()); obj_set(n, "onplay", v_null()); obj_set(n, "onpause", v_null()); obj_set(n, "onended", v_null()); obj_set(n, "onloadedmetadata", v_null()); obj_set(n, "ontimeupdate", v_null());
    def_native(n, "click", B_DOM_CLICK); def_native(n, "play", B_MEDIA_PLAY); def_native(n, "pause", B_DOM_NOOP); def_native(n, "load", B_DOM_NOOP); def_native(n, "canPlayType", B_DOM_NOOP);
    def_native(n, "submit", B_FORM_SUBMIT); def_native(n, "requestSubmit", B_FORM_SUBMIT);
    def_native(n, "getBoundingClientRect", B_DOM_RECT);
    def_native(n, "getClientRects", B_DOM_RECTS);
    def_native(n, "getContext", B_DOM_GETCONTEXT);
    def_native(n, "toDataURL", B_DOM_TODATAURL);
    def_native(n, "toBlob", B_CANVAS_TOBLOB);
    def_native(n, "setAttributeNS", B_DOM_SETATTR);
    def_native(n, "getAttributeNS", B_DOM_GETATTR);
    def_native(n, "hasAttributeNS", B_DOM_HASATTR);
    def_native(n, "removeAttributeNS", B_DOM_RM_ATTR);
    if (type == 1) {
        if (!strcasecmp(name, "hiview")) {
            obj_set(n, "width", v_num(300)); obj_set(n, "height", v_num(150));
            obj_set(n, "type", v_str("auto")); obj_set(n, "align", v_str("center"));
            obj_set(n, "design", v_str("default")); obj_set(n, "vendor", v_str(""));
        } else if (!strcasecmp(name, "hiparamlist")) {
            obj_set(n, "name", v_str(""));
        } else if (!strcasecmp(name, "hiparam")) {
            obj_set(n, "name", v_str("")); obj_set(n, "value", v_str(""));
        } else if (!strcasecmp(name, "hipicker")) {
            obj_set(n, "selectedIndex", v_num(0)); obj_set(n, "type", v_str("text"));
            obj_set(n, "length", v_num(0)); obj_set(n, "value", v_str(""));
            obj_set(n, "name", v_str("")); obj_set(n, "endtoend", v_bool(0));
            obj_set(n, "width", v_num(300)); obj_set(n, "height", v_num(150));
            obj_set(n, "sound", v_str("")); obj_set(n, "min", v_num(0));
            obj_set(n, "max", v_num(0)); obj_set(n, "step", v_num(1));
        } else if (!strcasecmp(name, "himeter")) {
            obj_set(n, "width", v_num(300)); obj_set(n, "height", v_num(150));
            obj_set(n, "design", v_str("default"));
        } else if (!strcasecmp(name, "hihand")) {
            obj_set(n, "src", v_str("")); obj_set(n, "name", v_str(""));
            obj_set(n, "value", v_num(0)); obj_set(n, "min", v_num(0));
            obj_set(n, "max", v_num(0)); obj_set(n, "width", v_str(""));
            obj_set(n, "height", v_str("")); obj_set(n, "type", v_str(""));
        } else if (!strcasecmp(name, "hiitem")) {
            obj_set(n, "disabled", v_bool(0)); obj_set(n, "form", v_null());
            obj_set(n, "label", v_str("")); obj_set(n, "defaultSelected", v_bool(0));
            obj_set(n, "selected", v_bool(0)); obj_set(n, "value", v_str(""));
            obj_set(n, "text", v_str("")); obj_set(n, "index", v_num(0));
        }
    }
    obj_set(n, "__dataset", v_obj(obj_new(OBJ_OBJECT)));
    return v_obj(n);
}
static Value dom_attr_for(Obj *attrs, const char *name, Value val) {
    if (!attrs || !name) return v_null();
    Obj *cache = attrs->attr_cache;
    if (!cache) { cache = obj_new(OBJ_OBJECT); attrs->attr_cache = cache; }
    Value ex = obj_get(cache, name);
    Obj *a = NULL;
    if (ex.t == V_OBJ && ex.u.o && g_vm && obj_proto_chain_has(ex.u.o, g_vm->attr_proto)) a = ex.u.o;
    if (!a) {
        Value av = dom_new_node(2, name);
        a = av.u.o;
        obj_set(cache, name, av);
    }
    obj_set(a, "value", val);
    obj_set(a, "textContent", val);
    obj_set(a, "ownerElement", attrs->attr_owner ? v_obj(attrs->attr_owner) : v_null());
    attrs_sync(attrs);
    return v_obj(a);
}
static void dom_attr_store(Obj *attrs, const char *name, Value attr) {
    if (!attrs || !name) return;
    Obj *cache = attrs->attr_cache;
    if (!cache) { cache = obj_new(OBJ_OBJECT); attrs->attr_cache = cache; }
    obj_set(cache, name, attr);
    if (attr.t == V_OBJ) obj_set(attr.u.o, "ownerElement", attrs->attr_owner ? v_obj(attrs->attr_owner) : v_null());
}
static void dom_attr_drop(Obj *attrs, const char *name) {
    if (attrs && attrs->attr_cache && name) obj_set(attrs->attr_cache, name, v_undef());
}
static void dom_append(Value parent, Value child) {
    if (parent.t != V_OBJ || child.t != V_OBJ) return;
    Value oldp = obj_get(child.u.o, "parentNode");
    if (oldp.t == V_OBJ) {
        Value ocn = obj_get(oldp.u.o, "childNodes");
        if (ocn.t == V_OBJ && ocn.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < ocn.u.o->len; i++) if (ocn.u.o->items[i].t == V_OBJ && ocn.u.o->items[i].u.o == child.u.o) { for (int j = i; j + 1 < ocn.u.o->len; j++) ocn.u.o->items[j] = ocn.u.o->items[j + 1]; ocn.u.o->len--; break; }
        }
    }
    Value cn = obj_get(parent.u.o, "childNodes");
    if (cn.t == V_OBJ && cn.u.o->type == OBJ_ARRAY) array_push_raw(cn.u.o, child);
    obj_set(child.u.o, "parentNode", parent);
}
static Value dom_collection_kind(Obj *arr, int kind) {
    if (arr && arr->type == OBJ_ARRAY && g_vm) {
        if (kind < 1 || kind > 3) kind = 1;
        arr->collection_kind = kind;
        if (g_vm->coll_protos[kind]) arr->proto = g_vm->coll_protos[kind];
    }
    return v_obj(arr);
}
static Value dom_collection(Obj *arr) { return dom_collection_kind(arr, 1); }
static Value dom_collect(Value root, const char *tag, Obj *out, int depth) {
    if (depth > 64 || root.t != V_OBJ) return v_obj(out);
    if (root.u.o->type == OBJ_OBJECT) {
        Value tn = obj_get(root.u.o, "tagName");
        if (tn.t == V_STR && tn.u.s && (!tag || !*tag || !strcmp(tag, "*") || dom_ci_eq(tn.u.s, tag, strlen(tag) + 1))) {
            array_push_raw(out, root);
        }
        Value cn = obj_get(root.u.o, "childNodes");
        if (cn.t == V_OBJ && cn.u.o->type == OBJ_ARRAY) {
            for (int i = 0; i < cn.u.o->len; i++) dom_collect(cn.u.o->items[i], tag, out, depth + 1);
        }
    }
    return v_obj(out);
}
static char *html_decode_entities(const char *s) {
    if (!s) return xstrdup("");
    Buf b; buf_init(&b);
    for (const char *p = s; *p; ) {
        if (*p == '&') {
            const char *semi = strchr(p, ';');
            if (semi && semi - p <= 12) {
                char ent[16]; size_t n = (size_t)(semi - p - 1); memcpy(ent, p + 1, n); ent[n] = 0;
                int handled = 1; unsigned cp = 0;
                if (ent[0] == '#') {
                    if (ent[1] == 'x' || ent[1] == 'X') cp = (unsigned)strtoul(ent + 2, NULL, 16); else cp = (unsigned)strtoul(ent + 1, NULL, 10);
                    if (cp) buf_append_utf8(&b, cp); else handled = 0;
                } else if (!strcmp(ent, "amp")) buf_putc(&b, '&');
                else if (!strcmp(ent, "lt")) buf_putc(&b, '<');
                else if (!strcmp(ent, "gt")) buf_putc(&b, '>');
                else if (!strcmp(ent, "quot")) buf_putc(&b, '"');
                else if (!strcmp(ent, "apos")) buf_putc(&b, '\'');
                else if (!strcmp(ent, "nbsp")) buf_append_utf8(&b, 160);
                else if (!strcmp(ent, "copy")) buf_append_utf8(&b, 169);
                else if (!strcmp(ent, "reg")) buf_append_utf8(&b, 174);
                else if (!strcmp(ent, "hellip")) buf_append_utf8(&b, 8230);
                else if (!strcmp(ent, "mdash")) buf_append_utf8(&b, 8212);
                else if (!strcmp(ent, "ndash")) buf_append_utf8(&b, 8211);
                else if (!strcmp(ent, "laquo")) buf_append_utf8(&b, 171);
                else if (!strcmp(ent, "raquo")) buf_append_utf8(&b, 187);
                else if (!strcmp(ent, "ldquo")) buf_append_utf8(&b, 8220);
                else if (!strcmp(ent, "rdquo")) buf_append_utf8(&b, 8221);
                else if (!strcmp(ent, "lsquo")) buf_append_utf8(&b, 8216);
                else if (!strcmp(ent, "rsquo")) buf_append_utf8(&b, 8217);
                else if (!strcmp(ent, "middot")) buf_append_utf8(&b, 183);
                else if (!strcmp(ent, "bull")) buf_append_utf8(&b, 8226);
                else if (!strcmp(ent, "times")) buf_append_utf8(&b, 215);
                else if (!strcmp(ent, "divide")) buf_append_utf8(&b, 247);
                else if (!strcmp(ent, "plusmn")) buf_append_utf8(&b, 177);
                else if (!strcmp(ent, "deg")) buf_append_utf8(&b, 176);
                else if (!strcmp(ent, "euro")) buf_append_utf8(&b, 8364);
                else if (!strcmp(ent, "pound")) buf_append_utf8(&b, 163);
                else if (!strcmp(ent, "yen")) buf_append_utf8(&b, 165);
                else if (!strcmp(ent, "cent")) buf_append_utf8(&b, 162);
                else handled = 0;
                if (handled) { p = semi + 1; continue; }
            }
        }
        buf_putc(&b, *p++);
    }
    return b.data ? b.data : xstrdup("");
}
static const char *ci_find(const char *hay, const char *needle) {
    size_t nl = strlen(needle); if (!nl) return hay;
    for (const char *p = hay; *p; p++) {
        size_t i = 0; while (i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nl) return p;
    }
    return NULL;
}
static void style_parse_text(VM *vm, Value st, const char *text);
static int dom_is_hvml_tag(const char *name) {
    return name && (!strcasecmp(name, "hiview") || !strcasecmp(name, "hiparamlist") ||
        !strcasecmp(name, "hiparam") || !strcasecmp(name, "hipicker") ||
        !strcasecmp(name, "himeter") || !strcasecmp(name, "hihand") || !strcasecmp(name, "hiitem"));
}
static int dom_hvml_attr_kind(const char *tag, const char *an) {
    if (!tag || !an) return 0;
    if (!strcasecmp(tag, "hiview") || !strcasecmp(tag, "himeter")) {
        return (!strcasecmp(an, "width") || !strcasecmp(an, "height")) ? 1 : 0;
    }
    if (!strcasecmp(tag, "hipicker")) {
        if (!strcasecmp(an, "width") || !strcasecmp(an, "height") || !strcasecmp(an, "min") ||
            !strcasecmp(an, "max") || !strcasecmp(an, "step") || !strcasecmp(an, "selectedIndex")) return 1;
        return !strcasecmp(an, "endtoend") ? 2 : 0;
    }
    if (!strcasecmp(tag, "hihand")) {
        return (!strcasecmp(an, "value") || !strcasecmp(an, "min") || !strcasecmp(an, "max")) ? 1 : 0;
    }
    if (!strcasecmp(tag, "hiitem")) {
        if (!strcasecmp(an, "disabled") || !strcasecmp(an, "defaultSelected") || !strcasecmp(an, "selected")) return 2;
        return !strcasecmp(an, "index") ? 1 : 0;
    }
    return 0;
}
static void dom_apply_hvml_attr(Obj *node, const char *tag, const char *an, const char *av, Value avv) {
    int kind = dom_hvml_attr_kind(tag, an);
    if (kind == 1) obj_set(node, an, v_num(strtod(av ? av : "0", NULL)));
    else if (kind == 2) obj_set(node, an, v_bool(1));
    else obj_set(node, an, avv);
}
static Value dom_parse_html(VM *vm, const char *src, int xml_mode) {
    Obj *doc = obj_new(OBJ_OBJECT);
    if (vm->document_proto) doc->proto = xml_mode ? (vm->xmldoc_proto ? vm->xmldoc_proto : vm->document_proto) : (vm->htmldoc_proto ? vm->htmldoc_proto : vm->document_proto);
    obj_set(doc, "nodeType", v_num(9));
    obj_set(doc, "nodeName", v_str("#document"));
    obj_set(doc, "childNodes", v_obj(obj_new(OBJ_ARRAY)));
    obj_set(doc, "body", v_null());
    obj_set(doc, "head", v_null());
    obj_set(doc, "documentElement", v_null());
    def_native(doc, "getElementsByTagName", B_DOM_GETBYTAG);
    def_native(doc, "getElementById", B_DOM_GETBYID);
    def_native(doc, "createAttribute", B_DOC_CREATE_ATTR);
    def_native(doc, "createRange", B_DOC_CREATE_RANGE);
    def_native(doc, "createTreeWalker", B_DOC_CREATE_WALKER);
    def_native(doc, "createAttributeNS", B_DOC_ATTRNS);
    def_native(doc, "createExpression", B_DOC_XPATH); def_native(doc, "createNSResolver", B_DOC_XPATH); def_native(doc, "evaluate", B_DOC_XPATH);
    def_native(doc, "caretRangeFromPoint", B_DOC_CARET); def_native(doc, "getAnimations", B_DOM_GETANIM);
    def_native(doc, "startViewTransition", B_DOC_STARTVT); def_native(doc, "getBoxQuads", B_DOC_BOXQUADS);
    obj_set(doc, "adoptedStyleSheets", v_obj(obj_new(OBJ_ARRAY)));
    { Obj *fs = obj_new(OBJ_OBJECT); obj_set(fs, "status", v_str("loaded")); obj_set(fs, "size", v_num(0)); def_native(fs, "check", B_FONTSET_OP); def_native(fs, "load", B_FONTSET_LOAD); def_native(fs, "add", B_FONTSET_OP); def_native(fs, "delete", B_FONTSET_OP); def_native(fs, "clear", B_FONTSET_OP); obj_set(fs, "onloading", v_null()); obj_set(fs, "onloadingdone", v_null()); obj_set(fs, "onloadingerror", v_null()); Obj *fp = promise_new(vm); promise_settle(vm, fp, 1, v_obj(fs)); obj_set(fs, "ready", v_obj(fp)); obj_set(doc, "fonts", v_obj(fs)); }
    obj_define_accessor(doc, "styleSheets", make_native_value(B_DOC_STYLESHEETS, "get styleSheets"), v_undef()); obj_define_accessor(doc, "stylesheets", make_native_value(B_DOC_STYLESHEETS, "get stylesheets"), v_undef());
    def_native(doc, "elementFromPoint", B_DOC_EFP); def_native(doc, "elementsFromPoint", B_DOC_EFPS);
    def_native(doc, "exitFullscreen", B_DOC_EXITFS); def_native(doc, "exitPointerLock", B_DOC_EXITPL); def_native(doc, "exitPictureInPicture", B_DOM_NOOP); def_native(doc, "createDocumentType", B_DOC_CREATE_DOCTYPE);
    def_native(doc, "execCommand", B_DOC_EXECCMD); def_native(doc, "queryCommandSupported", B_DOC_EXECCMD); def_native(doc, "queryCommandEnabled", B_DOC_EXECCMD); def_native(doc, "queryCommandState", B_DOC_EXECCMD); def_native(doc, "queryCommandValue", B_DOC_EXECCMD);
    def_native(doc, "createEvent", B_DOC_CREATEEVENT);
    obj_define_accessor(doc, "all", make_native_value(B_DOC_ALL, "get all"), v_undef());
    def_native(doc, "createNodeIterator", B_DOC_CREATE_WALKER);
    def_native(doc, "importNode", B_DOC_IMPORT_NODE);
    def_native(doc, "adoptNode", B_DOC_IMPORT_NODE);
    def_native(doc, "getElementsByClassName", B_DOM_GETBYCLASS);
    def_native(doc, "getElementsByTagNameNS", B_DOM_GETBYTAG);
    def_native(doc, "getSelection", B_DOM_GETSELECTION);
    def_native(doc, "querySelector", B_DOM_QS);
    def_native(doc, "querySelectorAll", B_DOM_QSA);
    obj_set(doc, "__listeners", v_obj(obj_new(OBJ_ARRAY)));
    def_native(doc, "createElement", B_DOM_CREATE_ELEM);
    def_native(doc, "createTextNode", B_DOM_CREATE_TEXT);
    Value docv = v_obj(doc);
    Obj *stack[64]; int sp = 0; stack[0] = doc;
    const char *p = src;
    while (*p) {
        if (*p == '<') {
            if (!strncmp(p, "<!--", 4)) {
                const char *e = strstr(p + 4, "-->"); p = e ? e + 3 : p + strlen(p); continue;
            }
            if (p[1] == '!' || p[1] == '?') {
                const char *e = strchr(p, '>'); p = e ? e + 1 : p + strlen(p); continue;
            }
            if (p[1] == '/') {
                const char *q = p + 2; const char *st = q;
                while (*q && *q != '>' && !isspace((unsigned char)*q)) q++;
                char *name = xstrndup(st, (size_t)(q - st));
                const char *e = strchr(q, '>');
                p = e ? e + 1 : q + strlen(q);
                while (sp > 0) {
                    Value top = v_obj(stack[sp]);
                    Value tn = get_property(vm, top, "tagName");
                    char *tt = tn.t == V_STR ? xstrdup(tn.u.s ? tn.u.s : "") : xstrdup("");
                    int eq = dom_ci_eq(tt, name, strlen(name) + 1);
                    free(tt); free(name);
                    sp--; if (eq) break;
                }
                continue;
            }
            const char *q = p + 1; const char *st = q;
            while (*q && *q != '>' && !isspace((unsigned char)*q) && *q != '/') q++;
            char *name = xstrndup(st, (size_t)(q - st));
            if (!*name) { free(name); p++; continue; }
            int selfclose = 0;
            Value node = dom_new_node(1, name);
            Obj *attrs = obj_new(OBJ_OBJECT);
            attrs_init(attrs); attrs->attr_owner = node.u.o;
            obj_set(node.u.o, "attributes", v_obj(attrs));
            while (*q && *q != '>') {
                while (*q && isspace((unsigned char)*q)) q++;
                if (*q == '>') break;
                if (*q == '/') { if (q[1] == '>') { selfclose = 1; q++; break; } q++; continue; }
                const char *as = q;
                while (*q && *q != '=' && *q != '>' && !isspace((unsigned char)*q) && *q != '/') q++;
                if (q == as) { q++; continue; }
                char *an = xstrndup(as, (size_t)(q - as));
                while (*q && isspace((unsigned char)*q)) q++;
                char *av = xstrdup("");
                if (*q == '=') {
                    q++; while (*q && isspace((unsigned char)*q)) q++;
                    char quote = (*q == '"' || *q == '\'') ? *q++ : 0;
                    const char *vs = q;
                    if (quote) { while (*q && *q != quote) q++; }
                    else { while (*q && *q != '>' && !isspace((unsigned char)*q)) q++; }
                    free(av); av = xstrndup(vs, (size_t)(q - vs));
                    if (quote && *q == quote) q++;
                }
                char *avd = html_decode_entities(av); free(av); av = avd;
                Value avv = v_str(av);
                obj_set(attrs, an, avv);
                if (!strcmp(an, "id")) obj_set(node.u.o, "id", avv);
                else if (!strcmp(an, "class")) obj_set(node.u.o, "className", avv);
                else if (!strcmp(an, "style")) { Value stv = get_property(vm, node, "style"); if (stv.t == V_OBJ) { for (Prop *pp = stv.u.o->props; pp; pp = pp->next) if (!pp->accessor && pp->val.t == V_STR) pp->val = v_undef(); style_parse_text(vm, stv, av); } }
                else if (!strcmp(an, "value") || !strcmp(an, "type") || !strcmp(an, "name") || !strcmp(an, "src") || !strcmp(an, "href") || !strcmp(an, "title") || !strcmp(an, "placeholder") || !strcmp(an, "alt") || !strcmp(an, "rel") || !strcmp(an, "target") || !strcmp(an, "action") || !strcmp(an, "method") || !strcmp(an, "for") || !strcmp(an, "content")) obj_set(node.u.o, an, avv);
                else if (!strcmp(an, "disabled") || !strcmp(an, "checked") || !strcmp(an, "selected") || !strcmp(an, "hidden") || !strcmp(an, "readonly") || !strcmp(an, "required") || !strcmp(an, "multiple")) { char low[64]; size_t li=0; for (; an[li] && li<63; li++) low[li]=(char)tolower((unsigned char)an[li]); low[li]=0; if (!strcmp(low,"disabled")) obj_set(node.u.o,"disabled",v_bool(1)); else if (!strcmp(low,"checked")) obj_set(node.u.o,"checked",v_bool(1)); else if (!strcmp(low,"hidden")) obj_set(node.u.o,"hidden",v_bool(1)); else if (!strcmp(low,"readonly")) obj_set(node.u.o,"readOnly",v_bool(1)); else if (!strcmp(low,"required")) obj_set(node.u.o,"required",v_bool(1)); else if (!strcmp(low,"multiple")) obj_set(node.u.o,"multiple",v_bool(1)); }
                if (dom_is_hvml_tag(name)) dom_apply_hvml_attr(node.u.o, name, an, av, avv);
                free(an); free(av);
            }
            if (*q == '>') q++;
            p = q;
            Value parent = sp > 0 ? v_obj(stack[sp]) : docv;
            dom_append(parent, node);
            if (sp == 0) {
                if (get_property(vm, docv, "documentElement").t == V_NULL) obj_set(doc, "documentElement", node);
            } else if (sp == 1) {
                if (!strcmp(name, "html") || dom_ci_eq(name, "html", 5)) {}
            }
            if (!strcmp(name, "body") || dom_ci_eq(name, "body", 5)) obj_set(doc, "body", node);
            if (!strcmp(name, "head") || dom_ci_eq(name, "head", 5)) obj_set(doc, "head", node);
            if (!xml_mode && (!strcmp(name, "br") || !strcmp(name, "img") || !strcmp(name, "input") || !strcmp(name, "meta") || !strcmp(name, "link") || !strcmp(name, "hr"))) selfclose = 1;
            if (!selfclose && (!strcasecmp(name, "script") || !strcasecmp(name, "style"))) {
                char needle[64]; snprintf(needle, sizeof(needle), "</%s", name);
                const char *ce = ci_find(p, needle);
                const char *te = ce ? ce : p + strlen(p);
                char *raw = xstrndup(p, (size_t)(te - p));
                Value tn = dom_new_node(3, "#text"); obj_set(tn.u.o, "data", v_str(raw)); obj_set(tn.u.o, "textContent", v_str(raw)); free(raw);
                dom_append(node, tn);
                if (ce) { const char *gt = strchr(ce, '>'); p = gt ? gt + 1 : ce + strlen(ce); } else p = te;
                free(name);
                continue;
            }
            if (!selfclose && sp < 63) stack[++sp] = node.u.o;
            free(name);
        } else {
            const char *st = p;
            while (*p && *p != '<') p++;
            Value parent = sp > 0 ? v_obj(stack[sp]) : docv;
            Value txt = dom_new_node(3, "#text");
            char *raw = xstrndup(st, (size_t)(p - st));
            char *dec = html_decode_entities(raw);
            obj_set(txt.u.o, "data", v_str(dec));
            obj_set(txt.u.o, "textContent", v_str(dec));
            free(raw); free(dec);
            if (sp > 0) dom_append(parent, txt);
        }
    }
    return docv;
}
static int dom_class_has(const char *cls, const char *tok, size_t n) {
    if (!cls) return 0;
    const char *p = cls;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        const char *st = p; while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
        if ((size_t)(p - st) == n && !strncmp(st, tok, n)) return 1;
    }
    return 0;
}
static int dom_attr_value(VM *vm, Value node, const char *name, char *out, size_t cap) {
    if (node.t != V_OBJ) return 0;
    Value at = get_property(vm, node, "attributes");
    Value v = v_undef();
    if (at.t == V_OBJ) v = get_property(vm, at, name);
    if (v.t == V_UNDEF) v = get_property(vm, node, name);
    if (v.t == V_STR) { snprintf(out, cap, "%s", v.u.s ? v.u.s : ""); return 1; }
    if (v.t == V_NUM) { snprintf(out, cap, "%g", v.u.n); return 1; }
    if (v.t == V_BOOL) { snprintf(out, cap, "%s", v.u.b ? "true" : "false"); return 1; }
    return 0;
}
static int dom_match_simple(VM *vm, Value node, const char *sel, size_t len) {
    if (node.t != V_OBJ || len == 0) return 0;
    size_t i = 0;
    if (sel[0] != '.' && sel[0] != '#' && sel[0] != '[' && sel[0] != '*' && sel[0] != ':') {
        size_t ts = 0; while (i < len && sel[i] != '.' && sel[i] != '#' && sel[i] != '[' && sel[i] != ':') i++;
        ts = i;
        Value tn = get_property(vm, node, "tagName");
        if (tn.t != V_STR || !tn.u.s) return 0;
        if (ts != strlen(tn.u.s)) return 0;
        for (size_t j = 0; j < ts; j++) { char a = tn.u.s[j], b = sel[j]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) return 0; }
    } else if (sel[0] == '*') i = 1;
    while (i < len) {
        char c = sel[i];
        if (c == '.') {
            i++; size_t st = i; while (i < len && sel[i] != '.' && sel[i] != '#' && sel[i] != '[' && sel[i] != ':') i++;
            Value cv = get_property(vm, node, "className");
            if (cv.t != V_STR || !dom_class_has(cv.u.s, sel + st, i - st)) return 0;
        } else if (c == '#') {
            i++; size_t st = i; while (i < len && sel[i] != '.' && sel[i] != '#' && sel[i] != '[' && sel[i] != ':') i++;
            char idbuf[256]; if (!dom_attr_value(vm, node, "id", idbuf, sizeof(idbuf))) return 0;
            if (strlen(idbuf) != i - st || strncmp(idbuf, sel + st, i - st)) return 0;
        } else if (c == ':') {
            i++; size_t st = i; while (i < len && (isalnum((unsigned char)sel[i]) || sel[i] == '-' || sel[i] == '_')) i++;
            char pn[64]; size_t pnl = i - st; if (pnl >= sizeof(pn)) pnl = sizeof(pn) - 1; memcpy(pn, sel + st, pnl); pn[pnl] = 0;
            char arg[128] = "";
            if (i < len && sel[i] == '(') {
                i++; size_t as = i; int d2 = 1; while (i < len && d2) { if (sel[i] == '(') d2++; else if (sel[i] == ')') { d2--; if (!d2) break; } i++; }
                size_t al = i - as; if (al >= sizeof(arg)) al = sizeof(arg) - 1; memcpy(arg, sel + as, al); arg[al] = 0;
                if (i < len && sel[i] == ')') i++;
            }
            if (!strcmp(pn, "not")) { if (dom_match_simple(vm, node, arg, strlen(arg))) return 0; }
            else if (!strcmp(pn, "root")) { Value par = get_property(vm, node, "parentNode"); if (par.t != V_OBJ || get_property(vm, par, "nodeType").t != V_NUM || (int)get_property(vm, par, "nodeType").u.n != 9) return 0; }
            else if (!strcmp(pn, "empty")) {
                Value cn = get_property(vm, node, "childNodes");
                if (cn.t == V_OBJ && cn.u.o->type == OBJ_ARRAY && cn.u.o->len > 0) return 0;
            } else if (!strcmp(pn, "first-child") || !strcmp(pn, "last-child") || !strcmp(pn, "only-child") || !strcmp(pn, "nth-child") || !strcmp(pn, "first-of-type") || !strcmp(pn, "last-of-type")) {
                Value par = get_property(vm, node, "parentNode"); if (par.t != V_OBJ) return 0;
                Value cn = get_property(vm, par, "childNodes"); if (cn.t != V_OBJ || cn.u.o->type != OBJ_ARRAY) return 0;
                Obj *ca = cn.u.o; int idx = 0, total = 0, selfidx = -1;
                Value mytag = get_property(vm, node, "tagName");
                for (int k = 0; k < ca->len; k++) {
                    Value ch = ca->items[k]; if (ch.t != V_OBJ || ch.u.o->type != OBJ_OBJECT) continue;
                    Value nt = get_property(vm, ch, "nodeType"); if (nt.t != V_NUM || (int)nt.u.n != 1) continue;
                    int same = 1;
                    if (strstr(pn, "of-type")) { Value tg = get_property(vm, ch, "tagName"); same = (tg.t == V_STR && mytag.t == V_STR && !strcasecmp(tg.u.s ? tg.u.s : "", mytag.u.s ? mytag.u.s : "")); }
                    if (same) { total++; if (ch.u.o == node.u.o) selfidx = total; }
                }
                idx = selfidx;
                if (idx <= 0) return 0;
                if (!strcmp(pn, "first-child") || !strcmp(pn, "first-of-type")) return idx == 1;
                if (!strcmp(pn, "last-child") || !strcmp(pn, "last-of-type")) return idx == total;
                if (!strcmp(pn, "only-child")) return idx == 1 && total == 1;
                if (!strcmp(pn, "nth-child")) {
                    if (!strcmp(arg, "odd")) return (idx % 2) == 1;
                    if (!strcmp(arg, "even")) return (idx % 2) == 0;
                    int an = 0, bn = 0, ok = 1;
                    if (sscanf(arg, "%d", &an) == 1) { if (an == 0) ok = 0; }
                    else { an = 1; }
                    const char *plus = strchr(arg, '+'); const char *minus = strchr(arg + 1, '-');
                    if (plus) bn = atoi(plus + 1); else if (minus) { an = an ? an : 1; bn = atoi(minus); } else bn = 0;
                    if (!strcmp(arg, "n")) return 1;
                    if (!ok) return 0;
                    if (an == 0) return idx == bn;
                    int diff = idx - bn; if (diff % an != 0) return 0; return (diff / an) >= 0;
                }
            }
        } else if (c == '[') {
            i++; size_t st = i; while (i < len && sel[i] != ']' && sel[i] != '=') i++;
            char name[128]; size_t nl = i - st; if (nl >= sizeof(name)) nl = sizeof(name) - 1;
            memcpy(name, sel + st, nl); name[nl] = 0;
            char valbuf[512]; int has = dom_attr_value(vm, node, name, valbuf, sizeof(valbuf));
            if (i < len && sel[i] == '=') {
                i++; char quote = 0; if (i < len && (sel[i] == '"' || sel[i] == '\'')) quote = sel[i++];
                size_t vs = i; while (i < len && sel[i] != ']' && (!quote || sel[i] != quote)) i++;
                size_t vl = i - vs;
                if (!has || strlen(valbuf) != vl || strncmp(valbuf, sel + vs, vl)) return 0;
                if (quote && i < len && sel[i] == quote) i++;
            } else if (!has) return 0;
            if (i < len && sel[i] == ']') i++;
        } else {
            i++;
        }
    }
    return 1;
}
static int dom_match_complex(VM *vm, Value node, const char *sel, size_t len) {
    while (len > 0 && (*sel == ' ' || *sel == '\t' || *sel == '\n')) { sel++; len--; }
    while (len > 0 && (sel[len-1] == ' ' || sel[len-1] == '\t' || sel[len-1] == '\n' || sel[len-1] == '>')) len--;
    if (len == 0) return 0;
    size_t split = len;
    int depth = 0;
    for (size_t i = 0; i < len; i++) {
        char c = sel[i];
        if (c == '[' || c == '(') depth++;
        else if (c == ']' || c == ')') depth--;
        else if (depth == 0 && (c == ' ' || c == '\t' || c == '\n' || c == '>')) split = i;
    }
    if (split == len) return dom_match_simple(vm, node, sel, len);
    size_t tail = split; while (tail < len && (sel[tail] == ' ' || sel[tail] == '\t' || sel[tail] == '\n' || sel[tail] == '>')) tail++;
    if (!dom_match_simple(vm, node, sel + tail, len - tail)) return 0;
    Value p = get_property(vm, node, "parentNode");
    while (p.t == V_OBJ) {
        Value nt = get_property(vm, p, "nodeType");
        if (nt.t != V_NUM || (int)nt.u.n == 1) { if (dom_match_complex(vm, p, sel, split)) return 1; }
        p = get_property(vm, p, "parentNode");
    }
    return 0;
}
static int dom_matches(VM *vm, Value node, const char *sel) {
    if (node.t != V_OBJ || !sel || !*sel) return 0;
    char *copy = xstrdup(sel); int ok = 0; char *save = NULL;
    for (char *part = strtok_r(copy, ",", &save); part && !ok; part = strtok_r(NULL, ",", &save)) {
        if (dom_match_complex(vm, node, part, strlen(part))) ok = 1;
    }
    free(copy);
    return ok;
}
static void dom_collect_sel_rec(VM *vm, Value root, const char *sel, Obj *out, int depth) {
    if (depth > 64 || root.t != V_OBJ) return;
    if (root.u.o->type == OBJ_OBJECT) {
        if (depth > 0 && dom_matches(vm, root, sel)) array_push_raw(out, root);
        Value cn = obj_get(root.u.o, "childNodes");
        if (cn.t == V_OBJ && cn.u.o->type == OBJ_ARRAY)
            for (int i = 0; i < cn.u.o->len; i++) dom_collect_sel_rec(vm, cn.u.o->items[i], sel, out, depth + 1);
    }
}
static void dom_collect_sel(VM *vm, Value root, const char *sel, Obj *out, int depth) {
    dom_collect_sel_rec(vm, root, sel, out, depth);
}
static void dom_collect_class(VM *vm, Value root, const char *cls, Obj *out, int depth) {
    if (depth > 64 || root.t != V_OBJ) return;
    if (root.u.o->type == OBJ_OBJECT) {
        Value cv = get_property(vm, root, "className");
        if (cv.t == V_STR && cv.u.s) {
            const char *p = cv.u.s; size_t n = strlen(cls);
            while (*p) {
                while (*p == ' ') p++;
                const char *st = p; while (*p && *p != ' ') p++;
                if ((size_t)(p - st) == n && !strncmp(st, cls, n)) { array_push_raw(out, root); break; }
            }
        }
        Value cn = obj_get(root.u.o, "childNodes");
        if (cn.t == V_OBJ && cn.u.o->type == OBJ_ARRAY)
            for (int i = 0; i < cn.u.o->len; i++) dom_collect_class(vm, cn.u.o->items[i], cls, out, depth + 1);
    }
}
