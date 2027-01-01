typedef struct Obj Obj;
typedef struct Env Env;
typedef struct VM VM;

typedef enum { V_UNDEF, V_NULL, V_BOOL, V_NUM, V_STR, V_OBJ } VType;
typedef struct {
    VType t;
    union {
        int b;
        double n;
        char *s;
        Obj *o;
    } u;
} Value;

typedef enum { OBJ_OBJECT, OBJ_ARRAY, OBJ_FUNC, OBJ_NATIVE, OBJ_ERROR, OBJ_MAP, OBJ_SET, OBJ_REGEXP, OBJ_DATE, OBJ_PROMISE, OBJ_PROXY, OBJ_SYMBOL } ObjType;
typedef Value (*NativeFn)(VM *, Value, int, Value *, int);

typedef struct Prop {
    char *key;
    Value val;
    Value getter, setter;
    int accessor;
    int enumerable, writable, configurable;
    struct Prop *next;
} Prop;

typedef struct PrivSlot {
    char *key;
    Value val;
    Value getter, setter;
    int accessor;
    int writable;
    struct PrivSlot *next;
} PrivSlot;

typedef struct PromiseHandler {
    Value onFulfilled, onRejected;
    Obj *result;
    Value cap_resolve, cap_reject;
    int finally_mode;
    struct PromiseHandler *next;
} PromiseHandler;
typedef struct {
    int state; /* 0 pending, 1 fulfilled, 2 rejected */
    Value value;
    PromiseHandler *handlers;
} PromiseData;
typedef struct Task {
    int id;
    Value fn;
    int argc;
    Value *argv;
    int repeat;
} Task;

typedef struct {
    Obj *promise;
    Value onFulfilled, onRejected;
    Obj *result;
    Value cap_resolve, cap_reject;
    int state;
    Value value;
    int finally_mode;
    int kind; /* 0 = reaction job, 1 = thenable resolution job */
    Value thenable;
    Value then_fn;
} Microtask;

typedef struct PromiseAgg {
    int kind; /* 0 all, 1 race, 2 allSettled, 3 any */
    Obj *result;
    Value cap_resolve, cap_reject;
    Obj *values;
    int remaining;
    int done;
    int in_setup;
} PromiseAgg;

typedef struct FinRegCell {
    Obj *target;
    Value held;
    Obj *token;
    struct FinRegCell *next;
} FinRegCell;
typedef struct FinCleanup {
    Value callback;
    Value held;
    struct FinCleanup *next;
} FinCleanup;

struct Obj {
    ObjType type;
    struct Obj *proto;
    Prop *props;
    /* boxed primitive value (Number/String/Boolean/Symbol/BigInt wrapper internal slot) */
    Value boxed_prim;
    int has_boxed_prim;
    /* array */
    Value *items;
    unsigned char *present;
    int len, cap;
    /* function */
    Node *fn_node;
    char *source_text; /* exact SourceText slice for Function.prototype.toString */
    Env *closure;
    /* native */
    NativeFn native;
    int native_id;
    char *name;
    char *symbol_key; /* unique property key for OBJ_SYMBOL; well-known keeps Symbol.* name */
    int symbol_has_desc;
    int symbol_registered; /* 1 for Symbol.for registry entries */
    /* class inheritance */
    Obj *super_ctor;
    Obj *home_super;
    Obj *home_object;
    int default_derived;
    int is_class;
    int extends_null;
    int not_ctor;
    PrivSlot *priv_slots;
    /* Map / Set entries */
    Value *keys, *vals;
    int entry_count, entry_cap;
    unsigned long long *entry_seq, entry_seq_next;
    /* bound function */
    Obj *bound_fn;
    Value bound_this;
    Value *bound_args;
    int bound_argc;
    /* RegExp */
    char *regex_pattern;
    char *regex_flags;
    regex_t regex;
    void *regex_prog;
    int regex_compiled;
    int regex_global;
    int last_index;
    int frozen;
    int sealed;
    int non_extensible;
    int proto_is_null_explicit;
    int is_module_namespace;
    int array_len_writable;
    Env *global_env;
    double date_ms;
    /* Promise */
    PromiseData *promise_data;
    struct Obj *promise_owner;
    struct Obj *promise_guard;
    int promise_reject;
    Value promise_pass_value;
    Value promise_cap_resolve;
    Value promise_cap_reject;
    Value promise_finally_cb;
    Value promise_finally_ctor;
    int promise_finally_reject;
    int promise_pass_state;
    PromiseAgg *agg;
    int agg_index;
    int agg_owner;
    /* Proxy */
    struct Obj *proxy_target;
    struct Obj *proxy_handler;
    struct Obj *proxy_revoke_target;
    int proxy_revoked;
    int proxy_callable;
    int proxy_constructable;
    struct Obj *dataset_owner;
    struct Obj *attr_owner;
    struct Obj *attr_cache;
    struct Obj *weak_ref_target; /* WeakRef target; intentionally not traced/pruned when dead */
    int is_weakref;
    struct FinRegCell *fin_cells;
    int is_finreg;
    Value fin_cleanup_cb;
    int is_weak;
    int ta_kind;
    struct Obj *ta_buffer;
    int ta_offset;
    int ta_length;
    int ta_esize;
    int is_arraybuffer;
    int is_dataview;
    struct Obj *dv_buffer;
    int dv_offset;
    int dv_length;
    int dv_fixed_length;
    int ta_fixed_length;
    int ta_auto_length;
    int ab_max_length;
    int ab_resizable;
    int ab_detached;
    int is_sharedarraybuffer;
    int sab_growable;
    int is_blob;
    int is_file;
    int is_formdata;
    int is_headers;
    int hd_guard; /* 0 none, 1 request, 2 request-no-cors, 3 response, 4 immutable */
    int is_usp;
    int is_url;
    int is_urlpattern;
    int is_textencoder;
    int is_textdecoder;
    int is_crypto;
    int is_subtle;
    int is_cryptokey;
    int is_domexception;
    int is_tes;
    int is_tds;
    int is_cs;
    int is_ds;
    int is_disposable;
    int disposable_async;
    int is_rs;
    int is_rs_ctl;
    int is_ws;
    int is_ws_ctl;
    int is_ts;
    int is_ts_ctl;
    int is_qs;
    int qs_kind;
    double qs_hwm;
    unsigned char *blob_data;
    size_t blob_size;
    char *blob_type;
    char *blob_name;
    double blob_last_modified;
    int ta_proto_kind;
    int collection_kind;
    int iter_index;
    int iterator_kind;
    int iterator_mode;
    int helper_kind;
    int helper_state;
    double helper_limit;
    double helper_counter;
    Value helper_fn;
    Value helper_inner;
    Value helper_inner_next;
    Value helper_items;
    Value iter_source;
    Value iter_next_method;
    unsigned long long iter_seq;
    void *gen_state;
    /* mapped sloppy arguments: bindings owned by arg_env */
    int is_arguments;
    Env *arg_env;
    struct Binding **arg_map;
    int arg_map_len;
    /* JSON.rawJSON internal slot */
    int is_rawjson;
    char *rawjson_text;
    /* WebAssembly.Tag / WebAssembly.Exception internal slots */
    int is_wasm_tag;
    int is_wasm_jstag;
    int is_wasm_exception;
    char **wasm_tag_types;
    int wasm_tag_count;
    struct Obj *wasm_exn_tag;
    Value *wasm_exn_values;
    int wasm_exn_count;
    /* WebAssembly.Memory / Table / Global internal slots */
    int is_wasm_memory;
    struct Obj *wasm_mem_buf;
    unsigned long wasm_mem_pages;
    unsigned long wasm_mem_max;
    int wasm_mem_shared;
    int wasm_mem_is64;
    int wasm_mem_i64_api;
    int wasm_mem_has_max;
    int is_wasm_table;
    struct Obj *wasm_table_elems;
    unsigned long wasm_table_max;
    int wasm_table_kind;
    int wasm_table_is64;
    int is_wasm_global;
    char *wasm_global_type;
    int wasm_global_mutable;
    Value wasm_global_value;
    /* WebAssembly.Module / Instance internal slots */
    int is_wasm_module;
    int is_wasm_instance;
    struct Obj *wasm_mod_imports;
    struct Obj *wasm_mod_exports;
    struct Obj *wasm_mod_custom;
    struct Obj *wasm_inst_module;
    struct Obj *wasm_inst_exports;
    struct Obj *wasm_inst_memory;
    struct Obj **wasm_inst_mems;
    uint32_t wasm_inst_nmems;
    struct Obj **wasm_inst_tables;
    uint32_t wasm_inst_ntables;
    struct Obj *wasm_inst_globals;
    struct Obj *wasm_inst_table;
    struct Obj *wasm_inst_funcs;
    struct Obj *wasm_inst_tags;
    /* WebAssembly compiled module data and exported function slots */
    void *wasm_comp;
    struct Obj *wasm_func_inst;
    uint32_t wasm_func_idx;
    /* GC bookkeeping (foundation) */
    unsigned gc_mark;
    struct Obj *gc_next;
};

static void wasm_comp_free(void *p);
static Obj *gc_objects = NULL;
static size_t gc_object_count = 0;
static int obj_internal_hidden_key(Obj *o, const char *key) {
    if (!o || !key) return 0;
    if (key[0] == '\001') return 1;
    if (o->is_arraybuffer && !strcmp(key, "__bytes")) return 1;
    if (o->is_formdata && !strcmp(key, "__fd_entries")) return 1;
    if (o->is_headers && !strcmp(key, "__headers")) return 1;
    if (o->is_usp && (!strcmp(key, "__usp_pairs") || !strcmp(key, "__usp") || !strcmp(key, "__url_owner"))) return 1;
    if (o->is_url && !strncmp(key, "__url_", 6)) return 1;
    if (o->is_urlpattern && (!strncmp(key, "__up_", 5) || !strcmp(key, "__pathname") || !strcmp(key, "__search") || !strcmp(key, "__hash"))) return 1;
    if (o->is_textdecoder && !strncmp(key, "__td_", 5)) return 1;
    if (o->is_crypto && !strncmp(key, "__cr_", 5)) return 1;
    if (o->is_subtle && !strncmp(key, "__su_", 5)) return 1;
    if (o->is_cryptokey && !strncmp(key, "__ck_", 5)) return 1;
    if (o->is_domexception && (!strcmp(key, "__de_name") || !strcmp(key, "__de_message") || !strcmp(key, "__de_code"))) return 1;
    if (o->is_tes && !strncmp(key, "__tes_", 6)) return 1;
    if (o->is_tds && !strncmp(key, "__tds_", 6)) return 1;
    if (o->is_cs && !strncmp(key, "__cs_", 5)) return 1;
    if (o->is_ds && !strncmp(key, "__ds_", 5)) return 1;
    if (o->is_rawjson && !strcmp(key, "__rawJSON")) return 1;
    if (o->is_module_namespace && !strcmp(key, "__module_ambig")) return 1;
    if (o->type == OBJ_ARRAY && (!strcmp(key, "__wasm_struct_type") || !strcmp(key, "__wasm_array_type"))) return 1;
    if (o->is_disposable && !strncmp(key, "__ds_", 5)) return 1;
    if ((o->is_rs || o->is_rs_ctl || o->is_ws || o->is_ws_ctl || o->is_ts || o->is_ts_ctl) && key[0] == '_' && key[1] == '_') return 1;
    return 0;
}
static Env *gc_envs = NULL;
static size_t gc_env_count = 0;

typedef struct Binding {
    char *name;
    Value val;
    int is_const;
    int is_lexical; /* lexical declaration (let/const/class) or hidden global lexical binding */
    int is_tdz;     /* lexical binding created but not yet initialized */
    int is_live;    /* ES module live import binding: read through live_ns[live_name] */
    Value live_ns;
    char *live_name;
    struct Binding *next;
} Binding;
typedef struct UsingResource {
    Value val;
    Value method;
    int is_async;
} UsingResource;

struct Env {
    Env *parent;
    Binding *vars;
    UsingResource *using_res;
    int using_count, using_cap;
    int is_function;
    int strict;
    int is_eval_root;       /* direct eval program environment wrapper */
    int eval_var_deletable; /* sloppy direct eval var/function globals are deletable */
    Obj *with_obj;
    unsigned gc_mark;
    struct Env *gc_next;
};

enum {
    XE_IDX_ERROR = 0, XE_IDX_TYPEERROR, XE_IDX_RANGEERROR, XE_IDX_SYNTAXERROR,
    XE_IDX_REFERENCEERROR, XE_IDX_EVALERROR, XE_IDX_URIERROR,
    XE_IDX_AGGREGATEERROR, XE_IDX_SUPPRESSEDERROR, XE_IDX_COUNT
};
static const char *const xc_error_names[XE_IDX_COUNT] = {
    "Error", "TypeError", "RangeError", "SyntaxError", "ReferenceError",
    "EvalError", "URIError", "AggregateError", "SuppressedError"
};
static int xc_error_slot_from_name(const char *name) {
    if (!name) return -1;
    for (int i = 0; i < XE_IDX_COUNT; i++)
        if (!strcmp(name, xc_error_names[i])) return i;
    return -1;
}

struct VM {
    Env *global;
    Obj *global_object;
    Obj *module_cache;
    Obj *current_module;
    char *entry_dir;
    Obj *intrinsic_error_ctors[XE_IDX_COUNT];
    Obj *intrinsic_error_protos[XE_IDX_COUNT];
    int cleared_ids[1024];
    int cleared_count;
    Obj *array_proto;
    Obj *ta_proto;
    Obj *ta_ctor;
    Obj *ta_protos[13];
    Obj *ta_ctors[13];
    Obj *coll_protos[4];
    Obj *event_target_proto;
    Obj *event_proto;
    Obj *custom_event_proto;
    Obj *abort_signal_proto;
    Obj *abort_controller_proto;
    Obj *iterator_proto;
    Obj *iterator_ctor;
    Obj *async_iterator_proto;
    Obj *async_iterator_ctor;
    Obj *async_wrap_iter_proto;
    Obj *async_iterator_helper_proto;
    Obj *formdata_iter_proto;
    Obj *headers_iter_proto;
    Obj *usp_iter_proto;
    Obj *wrap_iter_proto;
    Obj *iterator_helper_proto;
    Obj *map_iter_proto;
    Obj *set_iter_proto;
    Obj *array_iter_proto;
    Obj *string_iter_proto;
    Obj *regexp_iter_proto;
    Obj *css_rule_proto;
    Obj *css_style_rule_proto;
    Obj *css_rule_list_proto;
    Obj *css_style_sheet_proto;
    Obj *css_style_decl_proto;
    Obj *node_proto;
    Obj *element_proto;
    Obj *html_proto;
    Obj *text_proto;
    Obj *comment_proto;
    Obj *document_proto;
    Obj *htmldoc_proto;
    Obj *fragment_proto;
    Obj *shadow_proto;
    Obj *character_data_proto;
    Obj *attr_proto;
    Obj *doctype_proto;
    Obj *pi_proto;
    Obj *cdata_proto;
    Obj *xmldoc_proto;
    Obj *svgdoc_proto;
    Obj *svg_proto;
    Obj *mathml_proto;
    Obj *function_proto;
    Obj *map_proto;
    Obj *set_proto;
    Obj *weakmap_proto;
    Obj *weakset_proto;
    Obj *weakref_proto;
    Obj *finreg_proto;
    Obj *blob_proto;
    Obj *file_proto;
    Obj *filereader_proto;
    Obj *formdata_proto;
    Obj *headers_proto;
    Obj *request_proto;
    Obj *response_proto;
    Obj *usp_proto;
    Obj *url_proto;
    Obj *textencoder_proto;
    Obj *textdecoder_proto;
    Obj *crypto_proto;
    Obj *subtle_proto;
    Obj *cryptokey_proto;
    Obj *intl_nf_proto;
    Obj *intl_dtf_proto;
    Obj *intl_coll_proto;
    Obj *intl_pr_proto;
    Obj *intl_lf_proto;
    Obj *intl_dn_proto;
    Obj *intl_rtf_proto;
    Obj *intl_seg_proto;
    Obj *intl_segments_proto;
    Obj *intl_segiter_proto;
    Obj *intl_locale_proto;
    Obj *intl_durfmt_proto;
    Obj *dom_exception_proto;
    Obj *count_qs_proto;
    Obj *byte_qs_proto;
    Obj *regexp_proto;
    Obj *regexp_ctor;
    /* Annex B legacy RegExp static match info (empty string when unset). */
    char *re_static_input;
    char *re_static_last_match;
    char *re_static_last_paren;
    char *re_static_left_context;
    char *re_static_right_context;
    char *re_static_captures[9];
    Obj *date_proto;
    Obj *promise_proto;
    Obj *disposable_stack_proto;
    Obj *async_disposable_stack_proto;
    Obj *symbol_registry;
    Obj *symbol_identities; /* unique property key -> symbol object */
    Obj *wasm_ref_pool; /* shared WebAssembly reference handles (1-based; 0 = null) */
    Obj *symbol_proto;
    Obj *bigint_proto;
    Microtask *microtasks;
    int microtask_count, microtask_cap;
    FinCleanup *fin_cleanups, *fin_cleanups_tail;
    Task *tasks;
    int task_count, task_cap, next_task_id;
    Obj *string_proto;
    Obj *number_proto;
    Obj *boolean_proto;
    Obj *object_proto;
    Obj *generator_proto;
    Obj *generator_function_proto;
    Obj *generator_function_ctor;
    Obj *async_function_proto;
    Obj *async_function_ctor;
    Obj *async_generator_proto;
    Obj *async_generator_function_proto;
    Obj *async_generator_function_ctor;
    int failed;
    char err[512];
    int returning, breaking, continuing;
    char break_label[64], cont_label[64];
    Value ret;
    int throwing;
    Value thrown;
    int call_depth;
    const char *call_names[1001];
    Obj *call_objs[1001];
    int native_constructing;
    Obj *active_native;
    Value active_new_target;
    void *cur_gen;
    int gen_return_pending;
    int gc_requested;
    size_t gc_collected_last;
    size_t gc_collected_total;
    size_t gc_strings_last;
    size_t gc_strings_total;
    size_t gc_threshold;
    size_t gc_threshold_growth;
};

static Obj *xc_error_intrinsic_proto(VM *vm, int slot) {
    if (!vm || slot < 0 || slot >= XE_IDX_COUNT) return NULL;
    Obj *p = vm->intrinsic_error_protos[slot];
    return p ? p : vm->object_proto;
}
static Value v_undef(void) { Value v; v.t = V_UNDEF; v.u.n = 0; return v; }
static int obj_has_boxed_prim(Obj *o) { return o && o->has_boxed_prim; }
static Value obj_get_boxed_prim(Obj *o) { return (o && o->has_boxed_prim) ? o->boxed_prim : v_undef(); }
static void obj_set_boxed_prim(Obj *o, Value v) { if (o) { o->boxed_prim = v; o->has_boxed_prim = 1; } }
static Value v_null(void) { Value v; v.t = V_NULL; v.u.n = 0; return v; }
static Value v_bool(int b) { Value v; v.t = V_BOOL; v.u.b = !!b; return v; }
static Value v_num(double n) { Value v; v.t = V_NUM; v.u.n = n; return v; }
typedef struct GcStr {
    char *s;
    unsigned mark;
    struct GcStr *gc_next;
} GcStr;
static GcStr *gc_strings = NULL;
static size_t gc_string_count = 0;
static char *gc_str_track(char *s) {
    if (!s) s = xstrdup("");
    GcStr *n = xmalloc(sizeof(GcStr));
    n->s = s;
    n->mark = 0;
    n->gc_next = gc_strings;
    gc_strings = n;
    gc_string_count++;
    return s;
}
static Value v_str(const char *s) { Value v; v.t = V_STR; v.u.s = gc_str_track(string_wtf8_canonicalize(xstrdup(s ? s : ""))); return v; }
static Value v_str_take(char *s) { Value v; v.t = V_STR; v.u.s = gc_str_track(string_wtf8_canonicalize(s)); return v; }
static Value v_obj(Obj *o) { Value v; v.t = V_OBJ; v.u.o = o; return v; }
static int vm_stopped(VM *vm) { return vm->failed || vm->throwing; }

static void vm_error(VM *vm, const char *fmt, ...) {
    if (vm->failed) return;
    vm->failed = 1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(vm->err, sizeof(vm->err), fmt, ap);
    va_end(ap);
}

static VM *g_vm;
static Prop *obj_find_prop(Obj *o, const char *key);
static void obj_set(Obj *o, const char *key, Value v);
static void obj_define_data(Obj *o, const char *key, Value v, int writable, int enumerable, int configurable);
static Value get_property_receiver(VM *vm, Value base, const char *key, Value receiver);
static void vm_throw_type(VM *vm, const char *msg);
static void vm_throw_named(VM *vm, const char *name, const char *msg);
static int desc_has_property(VM *vm, Value v, const char *key);
static Value get_property(VM *vm, Value base, const char *key);
static int value_to_bool(Value v);
static int set_property_receiver(VM *vm, Value base, const char *key, Value v, Value receiver);
static Env *env_new(Env *parent) {
    Env *e = xmalloc(sizeof(Env));
    e->parent = parent;
    e->vars = NULL;
    e->is_function = 0;
    e->strict = parent ? parent->strict : 0;
    e->is_eval_root = 0;
    e->eval_var_deletable = parent ? parent->eval_var_deletable : 0;
    e->with_obj = NULL;
    e->using_res = NULL;
    e->using_count = 0;
    e->using_cap = 0;
    e->gc_mark = 0;
    e->gc_next = gc_envs;
    gc_envs = e;
    gc_env_count++;
    return e;
}
static Env *env_var_scope(Env *e) {
    while (e && e->parent && !e->is_function) e = e->parent;
    return e;
}
static Binding *env_find_local(Env *e, const char *name) {
    for (Binding *b = e->vars; b; b = b->next)
        if (!strcmp(b->name, name)) return b;
    return NULL;
}
static Binding *env_find(Env *e, const char *name) {
    for (; e; e = e->parent) {
        Binding *b = env_find_local(e, name);
        if (b) return b;
    }
    return NULL;
}
static void env_define(Env *e, const char *name, Value v) {
    Binding *b = env_find_local(e, name);
    if (b) { b->val = v; b->is_tdz = 0; return; }
    b = xmalloc(sizeof(Binding));
    b->name = xstrdup(name);
    b->val = v;
    b->is_const = 0;
    b->is_lexical = 0;
    b->is_tdz = 0;
    b->is_live = 0; b->live_ns = v_undef(); b->live_name = NULL;
    b->next = e->vars;
    e->vars = b;
}
static void env_predeclare_lexical(Env *e, const char *name) {
    if (!e || !name) return;
    Binding *b = env_find_local(e, name);
    if (!b) {
        b = xmalloc(sizeof(Binding));
        b->name = xstrdup(name);
        b->next = e->vars;
        e->vars = b;
        b->is_live = 0; b->live_ns = v_undef(); b->live_name = NULL;
    }
    b->val = v_undef();
    b->is_const = 0;
    b->is_lexical = 1;
    b->is_tdz = 1;
}
static void env_predeclare_mutable(Env *e, const char *name) {
    if (!e || !name) return;
    Binding *b = env_find_local(e, name);
    if (!b) {
        b = xmalloc(sizeof(Binding));
        b->name = xstrdup(name);
        b->next = e->vars;
        e->vars = b;
        b->is_live = 0; b->live_ns = v_undef(); b->live_name = NULL;
    }
    b->val = v_undef();
    b->is_const = 0;
    b->is_lexical = 0;
    b->is_tdz = 1;
}
static void env_define_const(Env *e, const char *name, Value v) {
    env_define(e, name, v);
    Binding *b = env_find_local(e, name);
    if (b) b->is_const = 1;
}
static void env_define_live(Env *e, const char *name, Value ns, const char *live_name) {
    env_define_const(e, name, v_undef());
    Binding *b = env_find_local(e, name);
    if (!b) return;
    b->is_lexical = 1;
    b->is_live = 1;
    b->live_ns = ns;
    free(b->live_name);
    b->live_name = xstrdup(live_name ? live_name : "");
}
static void env_mark_const(Env *e, const char *name) {
    Binding *b = env_find_local(e, name);
    if (b) b->is_const = 1;
}
static Env *env_clone(Env *src) {
    Env *e = env_new(src->parent);
    e->is_function = src->is_function;
    e->strict = src->strict;
    e->with_obj = src->with_obj;
    for (Binding *b = src->vars; b; b = b->next) {
        if (b->is_const) env_define_const(e, b->name, b->val);
        else env_define(e, b->name, b->val);
        Binding *nb = env_find_local(e, b->name);
        if (nb) { nb->is_lexical = b->is_lexical; nb->is_tdz = b->is_tdz; }
    }
    return e;
}
static void env_copy_back(Env *dst, Env *src) {
    for (Binding *b = src->vars; b; b = b->next) {
        if (b->is_const) continue;
        Binding *d = env_find_local(dst, b->name);
        if (d) d->val = b->val;
    }
}
static int with_env_has(Env *e, const char *name) {
    if (!e || !e->with_obj || !g_vm || !name) return 0;
    Value ov = v_obj(e->with_obj);
    if (!desc_has_property(g_vm, ov, name)) return 0;
    Value un = get_property(g_vm, ov, "Symbol.\037unscopables");
    if (g_vm->failed || g_vm->throwing) return 1;
    if (un.t == V_OBJ && un.u.o && desc_has_property(g_vm, un, name)) {
        Value blocked = get_property(g_vm, un, name);
        if (value_to_bool(blocked)) return 0;
    }
    return 1;
}
static int global_object_has_name_chain(Obj *o, const char *name) {
    for (; o; o = o->proto) if (obj_find_prop(o, name)) return 1;
    return 0;
}
static int env_has_binding(Env *e, const char *name) {
    for (; e; e = e->parent) {
        if (env_find_local(e, name)) return 1;
        if (e->with_obj && with_env_has(e, name)) return 1;
    }
    if (g_vm && g_vm->global_object && global_object_has_name_chain(g_vm->global_object, name)) return 1;
    return 0;
}
static void global_env_sync_value(VM *vm, const char *name, Value v) {
    if (!vm || !vm->global_object || !vm->global || !name) return;
    for (Binding *b = vm->global->vars; b; b = b->next) {
        if (b->name && !strcmp(b->name, name)) {
            if (!b->is_lexical) b->val = v;
            return;
        }
    }
}
static void global_env_remove_binding(VM *vm, const char *name) {
    if (!vm || !vm->global || !name) return;
    Binding **pp = &vm->global->vars;
    while (*pp) {
        Binding *b = *pp;
        if (b->name && !strcmp(b->name, name) && !b->is_lexical) {
            *pp = b->next;
            free(b->name);
            free(b);
            return;
        }
        pp = &b->next;
    }
}
static Obj *env_with_binding(Env *e, const char *name) {
    for (; e; e = e->parent) {
        if (env_find_local(e, name)) return NULL;
        if (e->with_obj && with_env_has(e, name)) return e->with_obj;
    }
    return NULL;
}
static Value env_get(Env *e, const char *name) {
    for (; e; e = e->parent) {
        Binding *b = env_find_local(e, name);
        if (b) {
            if (b->is_tdz) {
                char msg[512];
                snprintf(msg, sizeof(msg), "Cannot access '%s' before initialization", name ? name : "");
                vm_throw_named(g_vm, "ReferenceError", msg);
                return v_undef();
            }
            if (b->is_live) return get_property(g_vm, b->live_ns, b->live_name ? b->live_name : "");
            if (e == g_vm->global && !b->is_lexical && g_vm && g_vm->global_object) {
                Obj *go = g_vm->global_object;
                if (global_object_has_name_chain(go, name))
                    return get_property_receiver(g_vm, v_obj(go), name, v_obj(go));
            }
            return b->val;
        }
        if (e->with_obj && with_env_has(e, name))
            return get_property(g_vm, v_obj(e->with_obj), name);
    }
    if (g_vm && g_vm->global_object && global_object_has_name_chain(g_vm->global_object, name))
        return get_property_receiver(g_vm, v_obj(g_vm->global_object), name, v_obj(g_vm->global_object));
    return v_undef();
}
static Value env_get_checked(Env *e, const char *name, int allow_unresolved) {
    for (; e; e = e->parent) {
        Binding *b = env_find_local(e, name);
        if (b) {
            if (b->is_tdz) {
                char msg[512];
                snprintf(msg, sizeof(msg), "Cannot access '%s' before initialization", name ? name : "");
                vm_throw_named(g_vm, "ReferenceError", msg);
                return v_undef();
            }
            if (b->is_live) return get_property(g_vm, b->live_ns, b->live_name ? b->live_name : "");
            if (e == g_vm->global && !b->is_lexical && g_vm && g_vm->global_object) {
                Obj *go = g_vm->global_object;
                if (global_object_has_name_chain(go, name))
                    return get_property_receiver(g_vm, v_obj(go), name, v_obj(go));
            }
            return b->val;
        }
        if (e->with_obj && with_env_has(e, name))
            return get_property(g_vm, v_obj(e->with_obj), name);
    }
    if (g_vm && g_vm->global_object && global_object_has_name_chain(g_vm->global_object, name))
        return get_property_receiver(g_vm, v_obj(g_vm->global_object), name, v_obj(g_vm->global_object));
    if (!allow_unresolved) {
        char msg[512];
        snprintf(msg, sizeof(msg), "Can't find variable: %s", name ? name : "");
        if (g_vm) vm_throw_named(g_vm, "ReferenceError", msg);
    }
    return v_undef();
}
static void env_set(Env *e, const char *name, Value v) {
    int strict = e ? e->strict : 0;
    for (Env *cur = e; cur; cur = cur->parent) {
        Binding *b = env_find_local(cur, name);
        if (b) {
            if (b->is_tdz) {
                char msg[512];
                snprintf(msg, sizeof(msg), "Cannot access '%s' before initialization", name ? name : "");
                if (g_vm) vm_throw_named(g_vm, "ReferenceError", msg);
                return;
            }
            if (b->is_const) { if (g_vm) vm_throw_type(g_vm, "assignment to constant variable"); return; }
            if (cur == g_vm->global && g_vm->global_object && !b->is_lexical &&
                global_object_has_name_chain(g_vm->global_object, name)) {
                int ok = set_property_receiver(g_vm, v_obj(g_vm->global_object), name, v, v_obj(g_vm->global_object));
                if (!ok && !vm_stopped(g_vm) && strict)
                    vm_throw_type(g_vm, "cannot assign to read only property in strict mode");
                return;
            }
            if (cur == g_vm->global && g_vm->global_object && !b->is_lexical) { b->val = v; return; }
            b->val = v; return;
        }
        if (cur->with_obj && with_env_has(cur, name)) {
            if (!g_vm) return;
            int ok = set_property_receiver(g_vm, v_obj(cur->with_obj), name, v, v_obj(cur->with_obj));
            if (!ok && !vm_stopped(g_vm) && strict)
                vm_throw_type(g_vm, "cannot assign to read only property in strict mode");
            return;
        }
    }
    /* Unqualified assignment reaches the global object environment record. */
    Env *root = e;
    while (root && root->parent) root = root->parent;
    if (root == g_vm->global && g_vm && g_vm->global_object) {
        Obj *go = g_vm->global_object;
        if (global_object_has_name_chain(go, name)) {
            int ok = set_property_receiver(g_vm, v_obj(go), name, v, v_obj(go));
            if (!ok && !vm_stopped(g_vm) && strict)
                vm_throw_type(g_vm, "cannot assign to read only property in strict mode");
            return;
        }
        if (go->non_extensible || go->frozen) return;
        obj_set(go, name, v);
        return;
    }
    if (root) env_define(root, name, v);
}
static int is_array_index(const char *s, unsigned *out);
static Binding *args_map_binding(Obj *o, unsigned idx) {
    if (!o || (!o->is_arguments && o->type != OBJ_ARRAY) || !o->arg_map || idx >= (unsigned)o->arg_map_len) return NULL;
    return o->arg_map[idx];
}
static Value args_prop_value(Obj *o, const char *key, Value fallback) {
    unsigned idx;
    if (o && o->is_arguments && key && is_array_index(key, &idx)) {
        Binding *b = args_map_binding(o, idx);
        if (b) return b->val;
    }
    return fallback;
}
static void args_map_unmap(Obj *o, unsigned idx) {
    if (!o || !o->arg_map || idx >= (unsigned)o->arg_map_len) return;
    o->arg_map[idx] = NULL;
}
static void args_map_update(Obj *o, unsigned idx, Value v) {
    Binding *b = args_map_binding(o, idx);
    if (b && !b->is_const) b->val = v;
}
static Obj *obj_new(ObjType type) {
    Obj *o = xmalloc(sizeof(Obj));
    memset(o, 0, sizeof(*o));
    o->type = type;
    if (type == OBJ_NATIVE && g_vm && g_vm->function_proto) o->proto = g_vm->function_proto;
    if (type == OBJ_ARRAY) o->array_len_writable = 1;
    o->gc_next = gc_objects;
    gc_objects = o;
    gc_object_count++;
    return o;
}
static Value obj_get(Obj *o, const char *key);
static void obj_set(Obj *o, const char *key, Value v);
static int obj_proto_chain_has(Obj *o, Obj *proto) {
    if (!o || !proto) return 0;
    for (Obj *p = o->proto; p; p = p->proto) if (p == proto) return 1;
    return 0;
}
static int obj_has(Obj *o, const char *key);
static int obj_is_string_wrapper(VM *vm, Obj *o) {
    (void)vm;
    if (!o || !obj_has_boxed_prim(o)) return 0;
    return obj_get_boxed_prim(o).t == V_STR;
}

static int is_array_index(const char *s, unsigned *out) {
    if (!s || !*s) return 0;
    if (s[0] == '0' && s[1] != 0) return 0;
    unsigned long v = 0;
    for (const char *p = s; *p; p++) {
        if (!isdigit((unsigned char)*p)) return 0;
        v = v * 10 + (unsigned long)(*p - '0');
        if (v > 2147483647UL) return 0;
    }
    if (out) *out = (unsigned)v;
    return 1;
}

static void array_ensure_present(Obj *a) {
    if (!a || a->present) return;
    int cap = a->cap > 0 ? a->cap : 8;
    a->present = xmalloc((size_t)cap);
    memset(a->present, 0, (size_t)cap);
    for (int i = 0; i < a->len; i++) a->present[i] = 1;
}
static void array_reserve(Obj *a, int need) {
    if (need <= a->cap) return;
    int nc = a->cap ? a->cap : 8;
    while (nc < need) nc *= 2;
    a->items = xrealloc(a->items, sizeof(Value) * (size_t)nc);
    if (a->present) a->present = xrealloc(a->present, (size_t)nc);
    a->cap = nc;
}
static int array_slot_present(Obj *o, unsigned idx) {
    if (!o || o->type != OBJ_ARRAY || idx >= (unsigned)o->len) return 0;
    if (!o->present) return 1;
    return o->present[idx] != 0;
}
static void array_push_raw(Obj *a, Value v) {
    array_reserve(a, a->len + 1);
    if (a->present) a->present[a->len] = 1;
    a->items[a->len++] = v;
}
static void array_push_hole_raw(Obj *a) {
    array_ensure_present(a);
    array_reserve(a, a->len + 1);
    a->items[a->len] = v_undef();
    a->present[a->len] = 0;
    a->len++;
}
static void array_set_slot_raw(Obj *a, unsigned idx, Value v) {
    while ((int)idx >= a->len) array_push_hole_raw(a);
    array_ensure_present(a);
    a->items[idx] = v;
    a->present[idx] = 1;
}
static void array_clear_slot_raw(Obj *a, unsigned idx) {
    if (!a || idx >= (unsigned)a->len) return;
    array_ensure_present(a);
    a->present[idx] = 0;
    a->items[idx] = v_undef();
}
static Prop *array_index_prop(Obj *o, unsigned idx) {
    if (!o || o->type != OBJ_ARRAY) return NULL;
    for (Prop *p = o->props; p; p = p->next) {
        unsigned ix;
        if (is_array_index(p->key, &ix) && ix == idx) return p;
    }
    return NULL;
}
static int array_set_length_raw(Obj *o, int nl) {
    if (nl < 0) nl = 0;
    if (nl < o->len) {
        int eff = nl;
        for (int i = o->len - 1; i >= nl; i--) {
            char kb[32]; snprintf(kb, sizeof(kb), "%d", i);
            Prop **pp = &o->props;
            Prop *hit = NULL;
            while (*pp) {
                if (!strcmp((*pp)->key, kb)) { hit = *pp; break; }
                pp = &(*pp)->next;
            }
            if (hit && !hit->configurable) { eff = i + 1; break; }
            if (hit) { *pp = hit->next; }
        }
        if (o->present) for (int i = eff; i < o->len; i++) o->present[i] = 0;
        if (o->arg_map) for (int i = eff; i < o->arg_map_len; i++) o->arg_map[i] = NULL;
        o->len = eff;
    } else {
        while (o->len < nl) array_push_hole_raw(o);
    }
    return o->len == nl;
}
static Value obj_get(Obj *o, const char *key) {
    if (o->is_arguments) {
        unsigned idx;
        if (is_array_index(key, &idx)) {
            Binding *mb = args_map_binding(o, idx);
            if (mb) return mb->val;
        }
    }
    if (o->type == OBJ_ARRAY) {
        if (!strcmp(key, "length")) return v_num(o->len);
        unsigned idx;
        if (is_array_index(key, &idx)) {
            Binding *mb = args_map_binding(o, idx);
            if (mb) return mb->val;
            Prop *ap = array_index_prop(o, idx);
            if (ap) return ap->accessor ? v_undef() : ap->val;
            if (idx < (unsigned)o->len) return o->items[idx];
            return v_undef();
        }
    }
    for (Prop *p = o->props; p; p = p->next)
        if (!strcmp(p->key, key)) return p->val;
    return v_undef();
}
static Value error_make_stack(VM *vm, const char *name, const char *msg) {
    size_t cap = 256, len = 0;
    char *buf = (char *)xmalloc(cap);
    if (!buf) return v_str("");
    #define ERR_STACK_APPEND(str) do { \
        const char *_s = (str); size_t _n = strlen(_s); \
        while (len + _n + 1 > cap) { cap *= 2; buf = (char *)xrealloc(buf, cap); } \
        memcpy(buf + len, _s, _n); len += _n; buf[len] = 0; \
    } while (0)
    buf[0] = 0;
    ERR_STACK_APPEND(name && *name ? name : "Error");
    if (msg && *msg) { ERR_STACK_APPEND(": "); ERR_STACK_APPEND(msg); }
    int frames = 0;
    int limit = 10;
    if (vm && vm->intrinsic_error_ctors[XE_IDX_ERROR]) {
        Prop *lp = obj_find_prop(vm->intrinsic_error_ctors[XE_IDX_ERROR], "stackTraceLimit");
        if (lp && !lp->accessor && lp->val.t == V_NUM) {
            double lim = lp->val.u.n;
            if (lim >= 0) limit = lim > 1000 ? 1000 : (int)lim;
            else limit = 0;
        }
    }
    int maxdepth = vm ? vm->call_depth : 0;
    if (maxdepth > 1000) maxdepth = 1000;
    for (int i = maxdepth - 1; i >= 0 && frames < limit; i--) {
        const char *fn = vm->call_names[i];
        if (!fn || !*fn) continue;
        ERR_STACK_APPEND("\n    at ");
        ERR_STACK_APPEND(fn);
        frames++;
    }
    if (frames == 0 && maxdepth == 0) ERR_STACK_APPEND("\n    at <anonymous>");
    #undef ERR_STACK_APPEND
    return v_str_take(buf);
}
static void vm_throw_named(VM *vm, const char *name, const char *msg) {
    if (vm_stopped(vm)) return;
    Obj *e = obj_new(OBJ_ERROR);
    int eslot = xc_error_slot_from_name(name);
    if (eslot < 0) eslot = XE_IDX_ERROR;
    Obj *eproto = xc_error_intrinsic_proto(vm, eslot);
    if (eproto) e->proto = eproto;
    int proto_has_name = 0;
    for (Obj *pq = e->proto; pq; pq = pq->proto) {
        Prop *np = obj_find_prop(pq, "name");
        if (np && !np->accessor && np->val.t == V_STR && np->val.u.s && !strcmp(np->val.u.s, name)) { proto_has_name = 1; break; }
    }
    if (!proto_has_name) obj_define_data(e, "name", v_str(name), 1, 0, 1);
    obj_define_data(e, "message", v_str(msg), 1, 0, 1);
    obj_define_data(e, "stack", error_make_stack(vm, name, msg), 1, 0, 1);
    vm->thrown = v_obj(e);
    vm->throwing = 1;
}
static void vm_throw_type(VM *vm, const char *msg) { vm_throw_named(vm, "TypeError", msg); }
static const char *const dom_exception_names[25] = {
    "INDEX_SIZE_ERR", "DOMSTRING_SIZE_ERR", "HIERARCHY_REQUEST_ERR", "WRONG_DOCUMENT_ERR",
    "INVALID_CHARACTER_ERR", "NO_DATA_ALLOWED_ERR", "NO_MODIFICATION_ALLOWED_ERR", "NOT_FOUND_ERR",
    "NOT_SUPPORTED_ERR", "INUSE_ATTRIBUTE_ERR", "INVALID_STATE_ERR", "SYNTAX_ERR",
    "INVALID_MODIFICATION_ERR", "NAMESPACE_ERR", "INVALID_ACCESS_ERR", "VALIDATION_ERR",
    "TYPE_MISMATCH_ERR", "SECURITY_ERR", "NETWORK_ERR", "ABORT_ERR",
    "URL_MISMATCH_ERR", "QUOTA_EXCEEDED_ERR", "TIMEOUT_ERR", "INVALID_NODE_TYPE_ERR", "DATA_CLONE_ERR"
};
static int dom_exception_code_for_name(const char *name) {
    /* WebIDL legacy exception code table: obsolete names (2, 6, 16) map to 0. */
    static const char *const names[25] = {
        "IndexSizeError", "DOMStringSizeError", "HierarchyRequestError", "WrongDocumentError",
        "InvalidCharacterError", "NoDataAllowedError", "NoModificationAllowedError", "NotFoundError",
        "NotSupportedError", "InUseAttributeError", "InvalidStateError", "SyntaxError",
        "InvalidModificationError", "NamespaceError", "InvalidAccessError", "ValidationError",
        "TypeMismatchError", "SecurityError", "NetworkError", "AbortError",
        "URLMismatchError", "QuotaExceededError", "TimeoutError", "InvalidNodeTypeError", "DataCloneError"
    };
    static const int codes[25] = {1, 0, 3, 4, 5, 0, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 17, 18, 19, 20, 21, 22, 23, 24, 25};
    if (!name) return 0;
    for (int i = 0; i < 25; i++) if (!strcmp(name, names[i])) return codes[i];
    return 0;
}
static Obj *dom_exception_alloc(VM *vm, const char *msg, const char *name) {
    Obj *e = obj_new(OBJ_OBJECT);
    e->is_domexception = 1;
    if (vm && vm->dom_exception_proto) e->proto = vm->dom_exception_proto;
    else if (vm) {
        Obj *ep = xc_error_intrinsic_proto(vm, XE_IDX_ERROR);
        if (ep) e->proto = ep;
    }
    obj_set(e, "__de_name", v_str(name ? name : "Error"));
    obj_set(e, "__de_message", v_str(msg ? msg : ""));
    obj_set(e, "__de_code", v_num((double)dom_exception_code_for_name(name)));
    return e;
}
static void vm_throw_dom_exception(VM *vm, const char *name, const char *msg) {
    if (vm_stopped(vm)) return;
    Obj *e = dom_exception_alloc(vm, msg, name);
    vm->thrown = v_obj(e);
    vm->throwing = 1;
}

static int is_symbol_key(const char *k);
static int prop_key_category(const char *key) {
    if (!key) return 1;
    if (is_symbol_key(key)) return 2;
    unsigned ix;
    if (is_array_index(key, &ix)) return 0;
    return 1;
}
static int prop_key_before(const char *a, const char *b) {
    int ca = prop_key_category(a), cb = prop_key_category(b);
    if (ca != cb) return ca < cb;
    if (ca == 0) {
        unsigned ia = 0, ib = 0;
        is_array_index(a, &ia); is_array_index(b, &ib);
        return ia < ib;
    }
    return 0;
}
static void prop_insert_ordered(Obj *o, Prop *p) {
    p->next = NULL;
    if (!o->props || prop_key_before(p->key, o->props->key)) {
        p->next = o->props;
        o->props = p;
        return;
    }
    Prop *cur = o->props;
    while (cur->next && !prop_key_before(p->key, cur->next->key)) cur = cur->next;
    p->next = cur->next;
    cur->next = p;
}
static void obj_set(Obj *o, const char *key, Value v) {
    if (o->frozen) return;
    if (o->non_extensible) {
        int exists = 0;
        if (o->type == OBJ_ARRAY) {
            if (!strcmp(key, "length")) exists = 1;
            else { unsigned ix; if (is_array_index(key, &ix) && ix < (unsigned)o->len) exists = 1; }
        }
        for (Prop *pp = o->props; !exists && pp; pp = pp->next) if (!strcmp(pp->key, key)) exists = 1;
        if (!exists) return;
    }
    if (o->type == OBJ_ARRAY) {
        if (!strcmp(key, "length")) {
            if (!o->array_len_writable) return;
            int nl = (int)v.u.n;
            if (nl < 0) nl = 0;
            array_set_length_raw(o, nl);
            return;
        }
        unsigned idx;
        if (is_array_index(key, &idx)) {
            Prop *ap = array_index_prop(o, idx);
            if (ap) { if (ap->accessor || !ap->writable) return; ap->val = v; if (idx < (unsigned)o->len) { array_ensure_present(o); o->items[idx] = v; o->present[idx] = 1; } return; }
            array_set_slot_raw(o, idx, v);
            args_map_update(o, idx, v);
            return;
        }
    }
    for (Prop *p = o->props; p; p = p->next) {
        if (!strcmp(p->key, key)) {
            if (!p->accessor && p->writable) {
                p->val = v;
                if (o->is_arguments) { unsigned aix; if (is_array_index(key, &aix)) args_map_update(o, aix, v); }
                if (o->global_env && g_vm) global_env_sync_value(g_vm, key, v);
            }
            return;
        }
    }
    Prop *p = xmalloc(sizeof(Prop));
    memset(p, 0, sizeof(*p));
    p->key = xstrdup(key);
    p->val = v;
    p->getter = v_undef(); p->setter = v_undef();
    p->accessor = 0;
    p->enumerable = 1; p->writable = 1; p->configurable = 1;
    prop_insert_ordered(o, p);
    if (o->global_env && g_vm) global_env_sync_value(g_vm, key, v);
}
static void obj_define_data(Obj *o, const char *key, Value v, int writable, int enumerable, int configurable) {
    obj_set(o, key, v);
    Prop *p = obj_find_prop(o, key);
    if (p) {
        p->accessor = 0;
        p->writable = writable;
        p->enumerable = enumerable;
        p->configurable = configurable;
    }
}
static void function_define_meta(Obj *f, const char *name, double length) {
    if (!f) return;
    if (name && (!f->name || strcmp(f->name, name))) {
        free(f->name);
        f->name = xstrdup(name);
    }
    obj_define_data(f, "length", v_num(length), 0, 0, 1);
    obj_define_data(f, "name", v_str(f->name ? f->name : ""), 0, 0, 1);
}
static void function_reorder_meta(Obj *f) {
    if (!f) return;
    Prop *len = NULL, *nm = NULL, *rest = NULL, **tail = &rest;
    for (Prop *p = f->props; p; ) {
        Prop *nx = p->next;
        if (!strcmp(p->key, "length")) { len = p; p->next = NULL; }
        else if (!strcmp(p->key, "name")) { nm = p; p->next = NULL; }
        else { p->next = NULL; *tail = p; tail = &p->next; }
        p = nx;
    }
    f->props = NULL;
    tail = &f->props;
    if (len) { *tail = len; tail = &len->next; }
    if (nm) { *tail = nm; tail = &nm->next; }
    *tail = rest;
}
static Prop *obj_find_prop(Obj *o, const char *key) {
    for (Prop *p = o->props; p; p = p->next)
        if (!strcmp(p->key, key)) return p;
    return NULL;
}
static int is_symbol_key(const char *k) {
    if (!k) return 0;
    if (!strncmp(k, "Symbol.\037", 8)) {
        static const char *known[] = {
            "iterator", "hasInstance", "isConcatSpreadable",
            "species", "toPrimitive", "unscopables",
            "match", "replace", "search", "split",
            "matchAll", "dispose", "asyncDispose",
            "toStringTag", "asyncIterator", "metadata", NULL
        };
        for (int i = 0; known[i]; i++) if (!strcmp(k + 8, known[i])) return 1;
        return 0;
    }
    if (strncmp(k, "Symbol(", 7)) return 0;
    const char *u = strchr(k, '\037');
    if (!u || !u[1]) return 0;
    for (const char *q = u + 1; *q; q++) if (!isdigit((unsigned char)*q)) return 0;
    return 1;
}
static void obj_define_accessor(Obj *o, const char *key, Value getter, Value setter) {
    Prop *p = obj_find_prop(o, key);
    if (!p) {
        p = xmalloc(sizeof(Prop));
        memset(p, 0, sizeof(*p));
        p->key = xstrdup(key);
        p->val = v_undef();
        p->getter = v_undef(); p->setter = v_undef();
        p->enumerable = 1; p->writable = 0; p->configurable = 1;
        p->next = NULL;
        prop_insert_ordered(o, p);
    }
    p->accessor = 1;
    p->writable = 0;
    if (getter.t != V_UNDEF) p->getter = getter;
    if (setter.t != V_UNDEF) p->setter = setter;
    p->val = v_undef();
}
static int obj_has(Obj *o, const char *key);
static int value_to_bool(Value v);
static double value_to_number(Value v);
static void obj_define_from_desc(Obj *o, const char *key, Value desc) {
    Obj *d = desc.t == V_OBJ ? desc.u.o : NULL;
    if (o->type == OBJ_ARRAY) {
        int has_val = d && obj_has(d, "value");
        int has_wr = d && obj_has(d, "writable");
        int has_get = d && obj_has(d, "get");
        int has_set = d && obj_has(d, "set");
        int has_enum = d && obj_has(d, "enumerable");
        int has_conf = d && obj_has(d, "configurable");
        if (!strcmp(key, "length")) {
            if (has_val) array_set_length_raw(o, (int)value_to_number(obj_get(d, "value")));
            if (has_wr) o->array_len_writable = value_to_bool(obj_get(d, "writable"));
            return;
        }
        unsigned idx;
        if (is_array_index(key, &idx)) {
            Binding *mb = args_map_binding(o, idx);
            Prop *p = array_index_prop(o, idx);
            int existed = p != NULL || array_slot_present(o, idx);
            if (mb) {
                if (has_get || has_set) args_map_unmap(o, idx);
                else {
                    Value cur = mb->val;
                    if (has_val) { cur = obj_get(d, "value"); if (mb && !mb->is_const) mb->val = cur; }
                    if (idx < (unsigned)o->len) { array_ensure_present(o); o->items[idx] = cur; o->present[idx] = 1; }
                    if (has_wr && !value_to_bool(obj_get(d, "writable"))) args_map_unmap(o, idx);
                }
            }
            if (!p) {
                p = xmalloc(sizeof(Prop));
                memset(p, 0, sizeof(*p));
                p->key = xstrdup(key);
                p->val = (idx < (unsigned)o->len) ? o->items[idx] : v_undef();
                p->getter = v_undef(); p->setter = v_undef();
                p->writable = existed ? !(o->frozen || o->sealed) : 1;
                p->enumerable = existed ? 1 : 0;
                p->configurable = existed ? !(o->frozen || o->sealed) : 0;
                prop_insert_ordered(o, p);
            }
            if (has_get || has_set) {
                p->accessor = 1;
                p->writable = 0;
                p->getter = has_get ? obj_get(d, "get") : (existed && p->accessor ? p->getter : v_undef());
                p->setter = has_set ? obj_get(d, "set") : (existed && p->accessor ? p->setter : v_undef());
                p->val = v_undef();
            } else {
                p->accessor = 0;
                if (has_val) p->val = obj_get(d, "value");
                if (has_wr) p->writable = value_to_bool(obj_get(d, "writable"));
                if (!existed && !has_wr) p->writable = 0;
            }
            if (has_enum) p->enumerable = value_to_bool(obj_get(d, "enumerable"));
            else if (!existed) p->enumerable = 0;
            if (has_conf) p->configurable = value_to_bool(obj_get(d, "configurable"));
            else if (!existed) p->configurable = 0;
            if (idx >= (unsigned)o->len) {
                while ((int)idx >= o->len) array_push_hole_raw(o);
            }
            array_ensure_present(o);
            if (!p->accessor) { o->items[idx] = p->val; o->present[idx] = 1; }
            else { o->items[idx] = v_undef(); o->present[idx] = 0; }
            return;
        }
    }
    Prop *old = obj_find_prop(o, key);
    int has_val = d && obj_has(d, "value");
    int has_wr = d && obj_has(d, "writable");
    int has_get = d && obj_has(d, "get");
    int has_set = d && obj_has(d, "set");
    int has_enum = d && obj_has(d, "enumerable");
    int has_conf = d && obj_has(d, "configurable");
    int is_acc = has_get || has_set || (old && old->accessor && !has_val && !has_wr);
    unsigned args_ix = 0; Binding *args_mb = NULL;
    if (o->is_arguments && is_array_index(key, &args_ix)) args_mb = args_map_binding(o, args_ix);
    if (args_mb) {
        if (is_acc) args_map_unmap(o, args_ix);
        else {
            if (has_val) { Value nv = obj_get(d, "value"); if (!args_mb->is_const) args_mb->val = nv; }
            if (has_wr && !value_to_bool(obj_get(d, "writable")) && old) {
                if (!has_val) old->val = args_mb->val;
                args_map_unmap(o, args_ix);
            }
        }
    }
    if (is_acc) {
        Value g = has_get ? obj_get(d, "get") : (old && old->accessor ? old->getter : v_undef());
        Value st = has_set ? obj_get(d, "set") : (old && old->accessor ? old->setter : v_undef());
        obj_define_accessor(o, key, g, st);
        Prop *p = obj_find_prop(o, key);
        if (p) {
            p->enumerable = has_enum ? value_to_bool(obj_get(d, "enumerable")) : (old ? old->enumerable : 0);
            p->configurable = has_conf ? value_to_bool(obj_get(d, "configurable")) : (old ? old->configurable : 0);
            p->writable = 0;
        }
        return;
    }
    Prop *p = old;
    if (!p) {
        obj_set(o, key, has_val ? obj_get(d, "value") : v_undef());
        p = obj_find_prop(o, key);
    }
    if (p) {
        p->accessor = 0;
        if (has_val) p->val = obj_get(d, "value");
        if (has_wr) p->writable = value_to_bool(obj_get(d, "writable"));
        else if (!old) p->writable = 0;
        if (has_enum) p->enumerable = value_to_bool(obj_get(d, "enumerable"));
        else if (!old) p->enumerable = 0;
        if (has_conf) p->configurable = value_to_bool(obj_get(d, "configurable"));
        else if (!old) p->configurable = 0;
    }
}
static int obj_has(Obj *o, const char *key) {
    if (o->type == OBJ_ARRAY) {
        if (!strcmp(key, "length")) return 1;
        unsigned idx;
        if (is_array_index(key, &idx)) return array_index_prop(o, idx) != NULL || array_slot_present(o, idx);
    }
    for (Prop *p = o->props; p; p = p->next)
        if (!strcmp(p->key, key)) return 1;
    return 0;
}

static Value value_to_string(VM *vm, Value v);
static Value call_value(VM *vm, Value fn, Value thisv, int argc, Value *argv);
static Value get_property(VM *vm, Value base, const char *key);
static void format_date_iso(double ms, char *buf, size_t n);

static int value_is_symbol(VM *vm, Value v) {
    (void)vm;
    return v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_SYMBOL;
}
static int value_is_callable_value(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Obj *o = v.u.o;
    if (o->type == OBJ_FUNC || o->type == OBJ_NATIVE) return 1;
    if (o->type == OBJ_PROXY)
        return o->proxy_callable || (!o->proxy_revoked && o->proxy_target && value_is_callable_value(v_obj(o->proxy_target)));
    return 0;
}
static int value_is_primitive_value(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 1;
    if (v.u.o->type == OBJ_SYMBOL) return 1;
    if (obj_has(v.u.o, "__bigint")) return 1;
    return 0;
}
/* OrdinaryToPrimitive: tries valueOf/toString in spec order without consulting @@toPrimitive. */
static Value value_ordinary_to_primitive(VM *vm, Value v, int hint) {
    if (v.t != V_OBJ || !v.u.o) return v;
    int string_first = (hint == 2);
    const char *names[2] = { string_first ? "toString" : "valueOf", string_first ? "valueOf" : "toString" };
    for (int i = 0; i < 2; i++) {
        Value m = get_property(vm, v, names[i]);
        if (vm_stopped(vm)) return v_undef();
        if (m.t == V_UNDEF || m.t == V_NULL) continue;
        if (!value_is_callable_value(m)) {
            vm_throw_named(vm, "TypeError", "Cannot convert object to primitive value");
            return v_undef();
        }
        Value r = call_value(vm, m, v, 0, NULL);
        if (vm_stopped(vm)) return v_undef();
        if (value_is_primitive_value(r)) return r;
    }
    vm_throw_named(vm, "TypeError", "Cannot convert object to primitive value");
    return v_undef();
}
/* ECMAScript ToPrimitive.  hint: 0 = default, 1 = number, 2 = string. */
static Value value_to_primitive(VM *vm, Value v, int hint) {
    if (v.t != V_OBJ || !v.u.o) return v;
    Obj *o = v.u.o;
    if (o->type == OBJ_SYMBOL || obj_has(o, "__bigint")) return v;
    Value ex = get_property(vm, v, "Symbol.\037toPrimitive");
    if (vm_stopped(vm)) return v_undef();
    if (ex.t != V_UNDEF && ex.t != V_NULL) {
        if (!value_is_callable_value(ex)) {
            vm_throw_named(vm, "TypeError", "Symbol.toPrimitive is not a function");
            return v_undef();
        }
        Value harg = v_str(hint == 1 ? "number" : (hint == 2 ? "string" : "default"));
        Value r = call_value(vm, ex, v, 1, &harg);
        if (vm_stopped(vm)) return v_undef();
        if (!value_is_primitive_value(r)) {
            vm_throw_named(vm, "TypeError", "Cannot convert object to primitive value");
            return v_undef();
        }
        return r;
    }
    /* Default hint falls back to ordinary number hint; Date uses Date.prototype[@@toPrimitive]. */
    return value_ordinary_to_primitive(vm, v, hint == 2 ? 2 : 1);
}

static char *js_number_to_string_shortest(double n) {
    if (isnan(n)) return xstrdup("NaN");
    if (isinf(n)) return xstrdup(n < 0 ? "-Infinity" : "Infinity");
    if (n == 0) return xstrdup("0");
    int neg = n < 0;
    if (neg) n = -n;
    char raw[80], digits[40];
    for (int p = 1; p <= 17; p++) {
        snprintf(raw, sizeof(raw), "%.*e", p - 1, n);
        if (strtod(raw, NULL) == n) break;
        if (p == 17) snprintf(raw, sizeof(raw), "%.16e", n);
    }
    int di = 0;
    char *ep = strchr(raw, 'e');
    for (char *q = raw; q < ep && di < 30; q++) if (*q >= '0' && *q <= '9') digits[di++] = *q;
    while (di > 1 && digits[di - 1] == '0') di--;
    digits[di] = 0;
    int exp = ep ? atoi(ep + 1) : 0;
    int k = di, np = exp + 1;
    Buf b; buf_init(&b);
    if (neg) buf_putc(&b, '-');
    if (k <= np && np <= 21) {
        buf_append_n(&b, digits, (size_t)k);
        for (int i = k; i < np; i++) buf_putc(&b, '0');
    } else if (0 < np && np <= 21) {
        buf_append_n(&b, digits, (size_t)np);
        buf_putc(&b, '.');
        buf_append(&b, digits + np);
    } else if (-6 < np && np <= 0) {
        buf_append(&b, "0.");
        for (int i = 0; i < -np; i++) buf_putc(&b, '0');
        buf_append(&b, digits);
    } else {
        buf_putc(&b, digits[0]);
        if (k > 1) { buf_putc(&b, '.'); buf_append(&b, digits + 1); }
        buf_putc(&b, 'e');
        int e = np - 1;
        if (e >= 0) { buf_putc(&b, '+'); char t[16]; snprintf(t, sizeof(t), "%d", e); buf_append(&b, t); }
        else { char t[16]; snprintf(t, sizeof(t), "%d", e); buf_append(&b, t); }
    }
    return buf_take(&b);
}
static char *value_to_cstring(VM *vm, Value v) {
    /* Objects use ordinary ToPrimitive(string), honoring overridden @@toPrimitive/valueOf/toString. */
    if (v.t == V_OBJ && v.u.o && vm && !vm_stopped(vm) && !value_is_primitive_value(v)) {
        Value pv = value_to_primitive(vm, v, 2);
        if (vm_stopped(vm)) return xstrdup("");
        return value_to_cstring(vm, pv);
    }
    if (v.t == V_UNDEF) return xstrdup("undefined");
    if (v.t == V_NULL) return xstrdup("null");
    if (v.t == V_BOOL) return xstrdup(v.u.b ? "true" : "false");
    if (v.t == V_STR) return xstrdup(v.u.s ? v.u.s : "");
    if (v.t == V_NUM) {
        return js_number_to_string_shortest(v.u.n);
    }
    if (v.t == V_OBJ) {
        Obj *o = v.u.o;
        if (obj_has_boxed_prim(o)) { Value pv = obj_get_boxed_prim(o); if (pv.t != V_OBJ) return value_to_cstring(vm, pv); }
        if (o->type == OBJ_SYMBOL) return xstrdup(o->name ? o->name : "Symbol()");
        if (obj_has(o, "__bigint")) { Value bv = obj_get(o, "__bigint"); return xstrdup(bv.t == V_STR && bv.u.s ? bv.u.s : "0"); }
        if (o->type == OBJ_ARRAY) {
            Buf b; buf_init(&b);
            for (int i = 0; i < o->len; i++) {
                if (i) buf_putc(&b, ',');
                Binding *mb = args_map_binding(o, (unsigned)i);
                Value iv = mb ? mb->val : o->items[i];
                if (iv.t != V_UNDEF && iv.t != V_NULL) {
                    char *s = value_to_cstring(vm, iv);
                    buf_append(&b, s);
                    free(s);
                }
            }
            return buf_take(&b);
        }
        if (o->type == OBJ_FUNC || o->type == OBJ_NATIVE)
            return xstrdup("[object Function]");
        if (o->type == OBJ_ERROR) {
            Value nv = v_undef(), mv = v_undef();
            for (Obj *eq = o; eq; eq = eq->proto) {
                Prop *np = obj_find_prop(eq, "name");
                if (np && !np->accessor && nv.t == V_UNDEF) nv = np->val;
                Prop *mp = obj_find_prop(eq, "message");
                if (mp && !mp->accessor && mv.t == V_UNDEF) mv = mp->val;
            }
            const char *name = nv.t == V_STR ? (nv.u.s ? nv.u.s : "Error") : "Error";
            const char *msg = mv.t == V_STR ? (mv.u.s ? mv.u.s : "") : "";
            if (!msg[0]) return xstrdup(name);
            Buf b; buf_init(&b);
            buf_append(&b, name); buf_append(&b, ": "); buf_append(&b, msg);
            return buf_take(&b);
        }
        if (o->type == OBJ_DATE) {
            char buf[64];
            format_date_iso(o->date_ms, buf, sizeof(buf));
            if (!isnan(o->date_ms)) {
                for (char *q = buf; *q; q++) if (*q == 'T') *q = ' ';
                size_t l = strlen(buf);
                if (l && buf[l - 1] == 'Z') buf[l - 1] = 0;
            }
            return xstrdup(buf);
        }
        Value tf = obj_get(o, "toString");
        for (Obj *q = o->proto; q && tf.t != V_OBJ; q = q->proto) tf = obj_get(q, "toString");
        if (value_is_callable_value(tf)) {
            Value rv = call_value(vm, tf, v, 0, NULL);
            if (!vm_stopped(vm) && rv.t != V_OBJ) return value_to_cstring(vm, rv);
        }
        return xstrdup("[object Object]");
    }
    return xstrdup("[object Object]");
}
/* ECMAScript ToString: ToPrimitive(string) then reject Symbol. */
static char *value_to_ecma_string(VM *vm, Value v) {
    if (!vm || vm_stopped(vm)) return value_to_cstring(vm, v);
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_SYMBOL) {
        vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a string");
        return xstrdup("");
    }
    Value pv = value_to_primitive(vm, v, 2);
    if (vm_stopped(vm)) return xstrdup("");
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_SYMBOL) {
        vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a string");
        return xstrdup("");
    }
    return value_to_cstring(vm, pv);
}
static Value value_to_string(VM *vm, Value v) { return v_str_take(value_to_ecma_string(vm, v)); }

/* Symbol property keys: well-known symbols use their "Symbol.foo" name as a
 * stable property key; every dynamically created or registered symbol gets a
 * unique internal key derived from its display name so same-description symbols
 * remain distinct when used as property keys.  Display strings remain in name. */
static unsigned long long xcjs_symbol_key_seq = 0;
static const char *symbol_prop_key(Obj *o) {
    if (!o) return "Symbol()";
    if (o->symbol_key) return o->symbol_key;
    if (o->name) return o->name;
    return "Symbol()";
}
static void symbol_assign_key(VM *vm, Obj *sym) {
    if (!sym) return;
    const char *nm = sym->name ? sym->name : "Symbol()";
    if (!sym->symbol_key) {
        if (!strncmp(nm, "Symbol.", 7)) {
            size_t nl = strlen(nm);
            char *k = xmalloc(nl + 2);
            memcpy(k, "Symbol.\037", 8);
            memcpy(k + 8, nm + 7, nl - 7 + 1);
            sym->symbol_key = k;
        } else {
            size_t nl = strlen(nm);
            char *k = xmalloc(nl + 32);
            snprintf(k, nl + 32, "%s\037%llu", nm, ++xcjs_symbol_key_seq);
            sym->symbol_key = k;
        }
    }
    if (vm) {
        if (!vm->symbol_identities) vm->symbol_identities = obj_new(OBJ_OBJECT);
        obj_set(vm->symbol_identities, sym->symbol_key, v_obj(sym));
    }
}
static Value prop_symbol_value(VM *vm, const char *key) {
    if (!key) key = "Symbol()";
    if (vm && vm->symbol_identities) {
        Prop *pr = obj_find_prop(vm->symbol_identities, key);
        if (pr && pr->val.t == V_OBJ && pr->val.u.o && pr->val.u.o->type == OBJ_SYMBOL) return pr->val;
    }
    if (vm && vm->global && !strncmp(key, "Symbol.\037", 8)) {
        Value sc = env_get(vm->global, "Symbol");
        if (sc.t == V_OBJ && sc.u.o) {
            Value sv = obj_get(sc.u.o, key + 8);
            if (sv.t == V_OBJ && sv.u.o && sv.u.o->type == OBJ_SYMBOL) return sv;
        }
    }
    Obj *sym = obj_new(OBJ_SYMBOL);
    if (!strncmp(key, "Symbol.\037", 8)) {
        size_t kl = strlen(key);
        char *nm = xmalloc(kl + 2);
        memcpy(nm, "Symbol.", 7);
        memcpy(nm + 7, key + 8, kl - 8 + 1);
        sym->name = nm;
    } else sym->name = xstrdup(key);
    sym->symbol_key = xstrdup(key);
    sym->proto = vm ? vm->symbol_proto : NULL;
    sym->symbol_has_desc = 1;
    if (vm) {
        if (!vm->symbol_identities) vm->symbol_identities = obj_new(OBJ_OBJECT);
        obj_set(vm->symbol_identities, sym->symbol_key, v_obj(sym));
    }
    return v_obj(sym);
}
static char *value_to_property_key(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_SYMBOL)
        return xstrdup(symbol_prop_key(v.u.o));
    Value pv = v;
    if (v.t == V_OBJ && v.u.o && !value_is_primitive_value(v)) {
        pv = value_to_primitive(vm, v, 2);
        if (vm_stopped(vm)) return xstrdup("");
    }
    if (pv.t == V_OBJ && pv.u.o && pv.u.o->type == OBJ_SYMBOL)
        return xstrdup(symbol_prop_key(pv.u.o));
    return value_to_cstring(vm, pv);
}
static Value property_key_value(VM *vm, const char *key) {
    if (key && is_symbol_key(key)) return prop_symbol_value(vm, key);
    return v_str(key ? key : "");
}

static int ecma_ws_prefix_len(const unsigned char *p) {
    if (!p || !*p) return 0;
    if (*p == 0x20 || (*p >= 0x09 && *p <= 0x0D)) return 1;
    if (*p == 0xC2 && p[1] == 0xA0) return 2; /* U+00A0 */
    if (p[1] && p[2]) {
        if (p[0] == 0xE1 && p[1] == 0x9A && p[2] == 0x80) return 3; /* U+1680 */
        if (p[0] == 0xE2 && p[1] == 0x80 && ((p[2] >= 0x80 && p[2] <= 0x8A) || p[2] == 0xA8 || p[2] == 0xA9 || p[2] == 0xAF)) return 3; /* U+2000..U+200A, U+2028/9, U+202F */
        if (p[0] == 0xE2 && p[1] == 0x81 && p[2] == 0x9F) return 3; /* U+205F */
        if (p[0] == 0xE3 && p[1] == 0x80 && p[2] == 0x80) return 3; /* U+3000 */
        if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) return 3; /* U+FEFF */
    }
    return 0;
}
static const char *ecma_skip_ws(const char *s) {
    if (!s) return "";
    for (;;) { int w = ecma_ws_prefix_len((const unsigned char *)s); if (!w) break; s += w; }
    return s;
}
static double js_string_to_number(const char *s) {
    s = ecma_skip_ws(s);
    if (!*s) return 0;
    const char *start = s;
    if (*s == '+' || *s == '-') s++;
    if (!strncmp(s, "Infinity", 8)) {
        const char *q = ecma_skip_ws(s + 8);
        if (*q) return NAN;
        return *start == '-' ? -INFINITY : INFINITY;
    }
    /* radix prefixes are only recognized without a leading sign */
    if (start == s && s[0] == '0' && (s[1] == 'x' || s[1] == 'X' || s[1] == 'b' || s[1] == 'B' || s[1] == 'o' || s[1] == 'O')) {
        int base = (s[1] == 'x' || s[1] == 'X') ? 16 : ((s[1] == 'b' || s[1] == 'B') ? 2 : 8);
        const char *q = s + 2;
        int digits = 0;
        double d = 0;
        for (;; q++) {
            int v = num_base_val(*q, base);
            if (v < 0) break;
            d = d * base + v;
            digits++;
        }
        q = ecma_skip_ws(q);
        if (!digits || *q) return NAN;
        return d;
    }
    const char *q = s;
    int digits = 0;
    while (*q >= '0' && *q <= '9') { q++; digits++; }
    if (*q == '.') {
        q++;
        while (*q >= '0' && *q <= '9') { q++; digits++; }
    }
    if (digits == 0) return NAN;
    if (*q == 'e' || *q == 'E') {
        const char *ep = q + 1;
        if (*ep == '+' || *ep == '-') ep++;
        int ed = 0;
        while (*ep >= '0' && *ep <= '9') { ep++; ed++; }
        if (!ed) return NAN;
        q = ep;
    }
    const char *endws = q;
    if (*ecma_skip_ws(q)) return NAN;
    char *end = NULL;
    double d = strtod(start, &end);
    if (end != endws) return NAN;
    return d;
}
static double js_parse_float_prefix(const char *s) {
    s = ecma_skip_ws(s);
    const char *p = s;
    int neg = 0;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    if (!strncmp(p, "Infinity", 8)) return neg ? -INFINITY : INFINITY;
    const char *q = p;
    int digits = 0;
    while (*q >= '0' && *q <= '9') { q++; digits++; }
    if (*q == '.') { q++; while (*q >= '0' && *q <= '9') { q++; digits++; } }
    if (!digits) return NAN;
    if (*q == 'e' || *q == 'E') {
        const char *ep = q + 1;
        if (*ep == '+' || *ep == '-') ep++;
        const char *ed = ep;
        while (*ep >= '0' && *ep <= '9') ep++;
        if (ep > ed) q = ep;
    }
    size_t n = (size_t)(q - s);
    char *tmp = xmalloc(n + 1);
    memcpy(tmp, s, n); tmp[n] = 0;
    double d = strtod(tmp, NULL);
    free(tmp);
    return d;
}
/* Exact decimal big-integer accumulation for parseInt digit prefix; strtod gives correctly rounded double. */
static int js_parse_int_digit(char c, int base) {
    int v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'z') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'Z') v = c - 'A' + 10;
    else return -1;
    return v < base ? v : -1;
}
static double js_parse_int_digits_prefix(const char *p, int base, int *any) {
    const char *q = p;
    while (js_parse_int_digit(*q, base) >= 0) q++;
    size_t count = (size_t)(q - p);
    if (!count) { *any = 0; return NAN; }
    *any = 1;
    size_t cap = count / 5 + 16;
    uint32_t *limbs = xmalloc(cap * sizeof(uint32_t));
    memset(limbs, 0, cap * sizeof(uint32_t));
    size_t nl = 1;
    for (const char *r = p; r < q; r++) {
        uint64_t carry = (uint64_t)js_parse_int_digit(*r, base);
        for (size_t i = 0; i < nl; i++) {
            uint64_t cur = (uint64_t)limbs[i] * (uint64_t)base + carry;
            limbs[i] = (uint32_t)(cur % 1000000000ULL);
            carry = cur / 1000000000ULL;
        }
        if (carry) limbs[nl++] = (uint32_t)carry;
    }
    char hi[16];
    snprintf(hi, sizeof(hi), "%u", limbs[nl - 1]);
    size_t hlen = strlen(hi);
    size_t total = hlen + (nl - 1) * 9;
    char *dec = xmalloc(total + 1);
    memcpy(dec, hi, hlen);
    for (size_t i = nl - 1; i > 0; i--) {
        char part[16];
        snprintf(part, sizeof(part), "%09u", limbs[i - 1]);
        memcpy(dec + total - i * 9, part, 9);
    }
    dec[total] = 0;
    double d = strtod(dec, NULL);
    free(dec); free(limbs);
    return d;
}

static double value_to_number(Value v) {
    if (v.t == V_NUM) return v.u.n;
    if (v.t == V_OBJ && obj_has_boxed_prim(v.u.o)) { Value pv = obj_get_boxed_prim(v.u.o); if (pv.t != V_OBJ) return value_to_number(pv); }
    if (v.t == V_OBJ && obj_has(v.u.o, "__bigint")) { Value bv = obj_get(v.u.o, "__bigint"); return bv.t == V_STR && bv.u.s ? strtod(bv.u.s, NULL) : 0; }
    if (v.t == V_BOOL) return v.u.b ? 1 : 0;
    if (v.t == V_NULL) return 0;
    if (v.t == V_UNDEF) return NAN;
    if (v.t == V_STR) {
        return js_string_to_number(v.u.s ? v.u.s : "");
    }
    return NAN;
}
static int value_to_ecma_number(VM *vm, Value v, double *out) {
    Value pv = value_to_primitive(vm, v, 1);
    if (vm_stopped(vm)) return 0;
    if (pv.t == V_OBJ && pv.u.o) {
        if (pv.u.o->type == OBJ_SYMBOL) {
            vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number");
            return 0;
        }
        if (obj_has(pv.u.o, "__bigint")) {
            vm_throw_named(vm, "TypeError", "Cannot convert a BigInt value to a number");
            return 0;
        }
    }
    *out = value_to_number(pv);
    return 1;
}
static int value_to_bool(Value v) {
    switch (v.t) {
    case V_UNDEF: case V_NULL: return 0;
    case V_BOOL: return v.u.b;
    case V_NUM: return v.u.n != 0 && !isnan(v.u.n);
    case V_STR: return v.u.s && v.u.s[0];
    case V_OBJ:
        if (v.u.o && obj_has(v.u.o, "__bigint")) {
            Value bv = obj_get(v.u.o, "__bigint");
            return bv.t == V_STR && bv.u.s && bv.u.s[0] && strcmp(bv.u.s, "0") != 0;
        }
        return 1;
    }
    return 0;
}
static int32_t to_int32(double d) {
    if (!isfinite(d) || d == 0) return 0;
    double t = trunc(d);
    t = fmod(t, 4294967296.0);
    if (t < 0) t += 4294967296.0;
    uint32_t u = (uint32_t)t;
    return (int32_t)u;
}
static int big_is(Value v);
static int proxy_call_trap(VM *vm, Obj *proxy, const char *name, int argc, Value *argv, Value *out);
static int proxy_key_is_symbolish(Value v);
static int proxy_validate_own_keys(VM *vm, Obj *proxy, Value keysv);
static void proxy_validate_gopd(VM *vm, Obj *proxy, const char *key, Value desc);
static void proxy_validate_get(VM *vm, Obj *proxy, const char *key, Value got);
static void proxy_validate_set(VM *vm, Obj *proxy, const char *key, Value v, int ok);
static void proxy_validate_has(VM *vm, Obj *proxy, const char *key, int result);
static void proxy_validate_delete(VM *vm, Obj *proxy, const char *key, int result);
static void proxy_validate_getproto(VM *vm, Obj *proxy, Value out);
static void proxy_validate_setproto(VM *vm, Obj *proxy, Value proto, int ok);
static void proxy_validate_isext(VM *vm, Obj *proxy, int reported);
static void proxy_validate_preventext(VM *vm, Obj *proxy, int ok);
static void proxy_validate_define(VM *vm, Obj *proxy, const char *key, Value desc);
static Value construct_value(VM *vm, Value callee, int argc, Value *argv, Value new_target);
static Value get_property(VM *vm, Value base, const char *key);
static Value get_property_receiver(VM *vm, Value base, const char *key, Value receiver);
static int set_property_receiver(VM *vm, Value base, const char *key, Value v, Value receiver);
static Value bigint_from_cstr(VM *vm, const char *src, int *ok);
static int strict_eq(Value a, Value b) {
    if (a.t != b.t) return 0;
    switch (a.t) {
    case V_UNDEF: case V_NULL: return 1;
    case V_BOOL: return a.u.b == b.u.b;
    case V_NUM: return a.u.n == b.u.n;
    case V_STR: return string_utf16_compare(a.u.s, b.u.s) == 0;
    case V_OBJ:
        if (big_is(a) && big_is(b)) { Value x = obj_get(a.u.o, "__bigint"), y = obj_get(b.u.o, "__bigint"); return !strcmp(x.u.s ? x.u.s : "", y.u.s ? y.u.s : ""); }
        return a.u.o == b.u.o;
    }
    return 0;
}
static int loose_eq(Value a, Value b) {
    if (strict_eq(a, b)) return 1;
    if ((a.t == V_NULL && b.t == V_UNDEF) || (a.t == V_UNDEF && b.t == V_NULL)) return 1;
    if (a.t == V_BOOL) return loose_eq(v_num(a.u.b ? 1 : 0), b);
    if (b.t == V_BOOL) return loose_eq(a, v_num(b.u.b ? 1 : 0));
    if ((a.t == V_NUM && b.t == V_STR) || (a.t == V_STR && b.t == V_NUM)) {
        double x = value_to_number(a), y = value_to_number(b);
        return x == y;
    }
    if (big_is(a) || big_is(b)) {
        Value bi = big_is(a) ? a : b;
        Value ob = big_is(a) ? b : a;
        if (ob.t == V_NUM) { double d = ob.u.n; if (!isfinite(d) || trunc(d) != d) return 0; char buf[64]; snprintf(buf, sizeof(buf), "%.0f", d); Value n = bigint_from_cstr(NULL, buf, NULL); return strict_eq(bi, n); }
        if (ob.t == V_STR) {
            const char *q = ob.u.s ? ob.u.s : "";
            while (*q && isspace((unsigned char)*q)) q++;
            if (!*q) { Value n = bigint_from_cstr(NULL, "0", NULL); return strict_eq(bi, n); }
            int ok = 0;
            Value n = bigint_from_cstr(NULL, q, &ok);
            if (!ok) return 0;
            return strict_eq(bi, n);
        }
        return 0;
    }
    return 0;
}
static int loose_eq_vm(VM *vm, Value a, Value b) {
    if (a.t == V_BOOL) return loose_eq_vm(vm, v_num(a.u.b ? 1 : 0), b);
    if (b.t == V_BOOL) return loose_eq_vm(vm, a, v_num(b.u.b ? 1 : 0));
    int aobj = a.t == V_OBJ && a.u.o && a.u.o->type != OBJ_SYMBOL && !obj_has(a.u.o, "__bigint");
    int bobj = b.t == V_OBJ && b.u.o && b.u.o->type != OBJ_SYMBOL && !obj_has(b.u.o, "__bigint");
    if (aobj && !bobj && b.t != V_NULL && b.t != V_UNDEF) {
        a = value_to_primitive(vm, a, 0);
        if (vm_stopped(vm)) return 0;
        return loose_eq_vm(vm, a, b);
    }
    if (bobj && !aobj && a.t != V_NULL && a.t != V_UNDEF) {
        b = value_to_primitive(vm, b, 0);
        if (vm_stopped(vm)) return 0;
        return loose_eq_vm(vm, a, b);
    }
    return loose_eq(a, b);
}

static int big_is(Value v) { return v.t == V_OBJ && v.u.o && obj_has(v.u.o, "__bigint"); }
static char *big_norm(const char *src) {
    if (!src) return xstrdup("0");
    int neg = 0; const char *p = src;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
    while (*p == '0') p++;
    if (!*p) { neg = 0; p = "0"; }
    size_t n = strlen(p); char *r = xmalloc(n + 2); size_t k = 0;
    if (neg) r[k++] = '-';
    memcpy(r + k, p, n + 1);
    return r;
}
static int big_cmp_abs(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    if (la != lb) return la < lb ? -1 : 1;
    int c = strcmp(a, b); return c < 0 ? -1 : (c > 0 ? 1 : 0);
}
static char *big_add_abs(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b), n = (la > lb ? la : lb) + 1;
    char *r = xmalloc(n + 1); r[n] = 0; int carry = 0;
    for (size_t i = 0; i < n; i++) {
        int da = i < la ? a[la - 1 - i] - '0' : 0;
        int db = i < lb ? b[lb - 1 - i] - '0' : 0;
        int v = da + db + carry; r[n - 1 - i] = (char)('0' + v % 10); carry = v / 10;
    }
    return big_norm(r);
}
static char *big_sub_abs(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    char *r = xmalloc(la + 1); r[la] = 0; int borrow = 0;
    for (size_t i = 0; i < la; i++) {
        int da = a[la - 1 - i] - '0' - borrow;
        int db = i < lb ? b[lb - 1 - i] - '0' : 0;
        if (da < db) { da += 10; borrow = 1; } else borrow = 0;
        r[la - 1 - i] = (char)('0' + da - db);
    }
    return big_norm(r);
}
static char *big_mul_abs(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    if (!strcmp(a, "0") || !strcmp(b, "0")) return xstrdup("0");
    int *tmp = calloc(la + lb, sizeof(int));
    for (size_t i = 0; i < la; i++) for (size_t j = 0; j < lb; j++)
        tmp[i + j + 1] += (a[i] - '0') * (b[j] - '0');
    for (size_t k = la + lb - 1; k > 0; k--) { tmp[k - 1] += tmp[k] / 10; tmp[k] %= 10; }
    char *r = xmalloc(la + lb + 1); size_t k = 0;
    for (size_t i = 0; i < la + lb; i++) if (k || tmp[i]) r[k++] = (char)('0' + tmp[i]);
    if (!k) r[k++] = '0'; r[k] = 0; free(tmp);
    return big_norm(r);
}
static char *big_divmod_abs(const char *a, const char *b, char **rem_out) {
    if (!strcmp(b, "0")) return NULL;
    size_t la = strlen(a);
    char *q = xmalloc(la + 1); q[0] = 0; size_t qn = 0;
    char *rem = xstrdup("0");
    for (size_t i = 0; i < la; i++) {
        size_t rl = strlen(rem);
        char *nr = xmalloc(rl + 2);
        if (!strcmp(rem, "0")) { nr[0] = a[i]; nr[1] = 0; }
        else { memcpy(nr, rem, rl); nr[rl] = a[i]; nr[rl + 1] = 0; }
        free(rem); rem = big_norm(nr); free(nr);
        int d = 0;
        while (big_cmp_abs(rem, b) >= 0) { char *t = big_sub_abs(rem, b); free(rem); rem = t; d++; }
        if (qn || d) q[qn++] = (char)('0' + d);
    }
    if (!qn) q[qn++] = '0'; q[qn] = 0;
    char *qq = big_norm(q); free(q);
    if (rem_out) *rem_out = rem; else free(rem);
    return qq;
}
static Value bigint_from_cstr(VM *vm, const char *src, int *ok);
static Value bigint_apply(VM *vm, int op, Value l, Value r, int *handled);
static Value bigint_rel_compare(VM *vm, int op, Value l, Value r, int *done);
static int dataset_has_member(VM *vm, Obj *o, const char *key);
static int desc_has_property(VM *vm, Value v, const char *key);
static int ordinary_has_instance(VM *vm, Value c, Value o);
static int instanceof_operator(VM *vm, Value o, Value c, int *res);
static Value apply_binop(VM *vm, int op, Value l, Value r) {
    int is_rel = (op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE);
    int is_numop = (op == OP_SUB || op == OP_MUL || op == OP_DIV || op == OP_MOD || op == OP_POW ||
                    op == OP_SHL || op == OP_SHR || op == OP_USHR || op == OP_BAND || op == OP_BOR || op == OP_BXOR);
    if (op == OP_ADD) {
        l = value_to_primitive(vm, l, 0);
        if (vm_stopped(vm)) return v_undef();
        r = value_to_primitive(vm, r, 0);
        if (vm_stopped(vm)) return v_undef();
        if (value_is_symbol(vm, l) || value_is_symbol(vm, r)) {
            vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a string");
            return v_undef();
        }
        if (l.t == V_STR || r.t == V_STR) {
            char *ls = value_to_cstring(vm, l);
            char *rs = value_to_cstring(vm, r);
            Buf b; buf_init(&b);
            buf_append(&b, ls); buf_append(&b, rs);
            free(ls); free(rs);
            return v_str_take(buf_take(&b));
        }
    } else if (is_rel || is_numop) {
        l = value_to_primitive(vm, l, 1);
        if (vm_stopped(vm)) return v_undef();
        r = value_to_primitive(vm, r, 1);
        if (vm_stopped(vm)) return v_undef();
    }
    if (is_rel) {
        if (l.t == V_STR && r.t == V_STR) {
            int c = string_utf16_compare(l.u.s, r.u.s);
            if (op == OP_LT) return v_bool(c < 0);
            if (op == OP_GT) return v_bool(c > 0);
            if (op == OP_LE) return v_bool(c <= 0);
            return v_bool(c >= 0);
        }
        if (big_is(l) || big_is(r)) {
            int done = 0;
            Value br = bigint_rel_compare(vm, op, l, r, &done);
            if (done) return br;
        }
        if (value_is_symbol(vm, l) || value_is_symbol(vm, r)) {
            vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number");
            return v_undef();
        }
        double x = value_to_number(l), y = value_to_number(r);
        if (isnan(x) || isnan(y)) return v_bool(0);
        if (op == OP_LT) return v_bool(x < y);
        if (op == OP_GT) return v_bool(x > y);
        if (op == OP_LE) return v_bool(x <= y);
        return v_bool(x >= y);
    }
    if ((big_is(l) || big_is(r)) && op != OP_EQ && op != OP_NE) {
        int handled = 0;
        Value br = bigint_apply(vm, op, l, r, &handled);
        if (handled) return br;
    }
    switch (op) {
    case OP_ADD:
        if (value_is_symbol(vm, l) || value_is_symbol(vm, r)) {
            vm_throw_named(vm, "TypeError", "Cannot convert a Symbol value to a number");
            return v_undef();
        }
        return v_num(value_to_number(l) + value_to_number(r));
    case OP_SUB: return v_num(value_to_number(l) - value_to_number(r));
    case OP_MUL: return v_num(value_to_number(l) * value_to_number(r));
    case OP_DIV: return v_num(value_to_number(l) / value_to_number(r));
    case OP_MOD: return v_num(fmod(value_to_number(l), value_to_number(r)));
    case OP_POW: return v_num(pow(value_to_number(l), value_to_number(r)));
    case OP_SHL: return v_num((double)(to_int32(value_to_number(l)) << (to_int32(value_to_number(r)) & 31)));
    case OP_SHR: return v_num((double)(to_int32(value_to_number(l)) >> (to_int32(value_to_number(r)) & 31)));
    case OP_USHR: return v_num((double)(((uint32_t)to_int32(value_to_number(l))) >> (to_int32(value_to_number(r)) & 31)));
    case OP_BAND: return v_num((double)(to_int32(value_to_number(l)) & to_int32(value_to_number(r))));
    case OP_BOR: return v_num((double)(to_int32(value_to_number(l)) | to_int32(value_to_number(r))));
    case OP_BXOR: return v_num((double)(to_int32(value_to_number(l)) ^ to_int32(value_to_number(r))));
    case OP_EQ: return v_bool(loose_eq_vm(vm, l, r));
    case OP_NE: return v_bool(!loose_eq_vm(vm, l, r));
    case OP_SEQ: return v_bool(strict_eq(l, r));
    case OP_SNEQ: return v_bool(!strict_eq(l, r));
    case OP_LT: case OP_GT: case OP_LE: case OP_GE: {
        if (l.t == V_STR && r.t == V_STR) {
            int c = string_utf16_compare(l.u.s, r.u.s);
            if (op == OP_LT) return v_bool(c < 0);
            if (op == OP_GT) return v_bool(c > 0);
            if (op == OP_LE) return v_bool(c <= 0);
            return v_bool(c >= 0);
        }
        double x = value_to_number(l), y = value_to_number(r);
        if (isnan(x) || isnan(y)) return v_bool(0);
        if (op == OP_LT) return v_bool(x < y);
        if (op == OP_GT) return v_bool(x > y);
        if (op == OP_LE) return v_bool(x <= y);
        return v_bool(x >= y);
    }
    case OP_INSTANCEOF: {
        int res = 0;
        if (!instanceof_operator(vm, l, r, &res)) return v_undef();
        return v_bool(res);
    }
    case OP_IN: {
        if (r.t != V_OBJ || !r.u.o) { vm_throw_type(vm, "Cannot use 'in' operator to search for a property in a non-object"); return v_undef(); }
        char *in_key = value_to_property_key(vm, l);
        if (vm_stopped(vm)) { free(in_key); return v_undef(); }
        int in_has = desc_has_property(vm, r, in_key);
        free(in_key);
        return vm_stopped(vm) ? v_undef() : v_bool(in_has);
    }
    default:
        return v_undef();
    }
}

static Value get_property(VM *vm, Value base, const char *key);
static void set_property(VM *vm, Value base, const char *key, Value v);
static Value call_value(VM *vm, Value fn, Value thisv, int argc, Value *argv);

#include "native_ids.inc.c"

static int xc_error_slot_from_native_id(int id) {
    switch (id) {
    case B_ERROR: return XE_IDX_ERROR;
    case B_TYPEERROR: return XE_IDX_TYPEERROR;
    case B_RANGEERROR: return XE_IDX_RANGEERROR;
    case B_SYNTAXERROR: return XE_IDX_SYNTAXERROR;
    case B_REFERENCEERROR: return XE_IDX_REFERENCEERROR;
    case B_EVALERROR: return XE_IDX_EVALERROR;
    case B_URIERROR: return XE_IDX_URIERROR;
    case B_AGGREGATEERROR: return XE_IDX_AGGREGATEERROR;
    case B_SUPPRESSEDERROR: return XE_IDX_SUPPRESSEDERROR;
    default: return -1;
    }
}

static int instanceof_operator(VM *vm, Value o, Value c, int *res) {
    *res = 0;
    if (c.t != V_OBJ || !c.u.o || value_is_primitive_value(c)) {
        vm_throw_named(vm, "TypeError", "Right-hand side of 'instanceof' is not an object");
        return 0;
    }
    Value hi = get_property(vm, c, "Symbol.\037hasInstance");
    if (vm_stopped(vm)) return 0;
    if (hi.t != V_UNDEF && hi.t != V_NULL) {
        if (!value_is_callable_value(hi)) {
            vm_throw_named(vm, "TypeError", "Symbol.hasInstance is not a function");
            return 0;
        }
        Value arg = o;
        Value rv = call_value(vm, hi, c, 1, &arg);
        if (vm_stopped(vm)) return 0;
        *res = value_to_bool(rv);
        return 1;
    }
    if (!value_is_callable_value(c)) {
        vm_throw_named(vm, "TypeError", "Right-hand side of 'instanceof' is not callable");
        return 0;
    }
    *res = ordinary_has_instance(vm, c, o);
    return vm_stopped(vm) ? 0 : 1;
}

static int ordinary_has_instance(VM *vm, Value c, Value o) {
    if (!value_is_callable_value(c)) return 0;
    if (c.u.o->type == OBJ_NATIVE && c.u.o->native_id == B_BOUND && c.u.o->bound_fn) {
        int res = 0;
        if (!instanceof_operator(vm, o, v_obj(c.u.o->bound_fn), &res)) return 0;
        return res;
    }
    if (o.t != V_OBJ || !o.u.o) return 0;
    Value pv = get_property(vm, c, "prototype");
    if (vm_stopped(vm)) return 0;
    if (pv.t != V_OBJ || !pv.u.o) {
        char *ps = value_to_cstring(vm, pv);
        if (vm_stopped(vm)) { free(ps); return 0; }
        Buf b; buf_init(&b);
        buf_append(&b, "Function has non-object prototype '"); buf_append(&b, ps ? ps : ""); buf_append(&b, "' in instanceof check");
        free(ps);
        char *msg = buf_take(&b);
        vm_throw_named(vm, "TypeError", msg ? msg : "Function has non-object prototype in instanceof check");
        free(msg);
        return 0;
    }
    Obj *cur = o.u.o;
    for (int depth = 0; cur && depth < 1000; depth++) {
        if (cur->type == OBJ_PROXY) {
            Value out;
            if (proxy_call_trap(vm, cur, "getPrototypeOf", 1, (Value[]){ v_obj(cur->proxy_target) }, &out)) {
                if (vm_stopped(vm)) return 0;
                if (out.t != V_OBJ && out.t != V_NULL) {
                    vm_throw_named(vm, "TypeError", "getPrototypeOf trap must return object or null");
                    return 0;
                }
                proxy_validate_getproto(vm, cur, out);
                if (vm_stopped(vm)) return 0;
                if (out.t == V_NULL) return 0;
                if (out.u.o == pv.u.o) return 1;
                cur = out.u.o;
                continue;
            }
            if (!cur->proxy_target) return 0;
            cur = cur->proxy_target;
        }
        cur = cur->proto;
        if (cur == pv.u.o) return 1;
    }
    return 0;
}

static int native_name_arity(const char *name, int id) {
    if (!name) return 0;
    if (!strcmp(name, "compileStreaming") || !strcmp(name, "instantiateStreaming")) return 1;
    switch (id) {
    case B_NODE_BUILTIN: {
        if (!strcmp(name, "join") || !strcmp(name, "resolve")) return 0;
        if (!strcmp(name, "cwd") || !strcmp(name, "uptime") || !strcmp(name, "tmpdir") || !strcmp(name, "homedir") || !strcmp(name, "hostname") || !strcmp(name, "platform") || !strcmp(name, "arch") || !strcmp(name, "type") || !strcmp(name, "release") || !strcmp(name, "version") || !strcmp(name, "cpus") || !strcmp(name, "totalmem") || !strcmp(name, "freemem") || !strcmp(name, "loadavg") || !strcmp(name, "networkInterfaces") || !strcmp(name, "constants") || !strcmp(name, "userInfo")) return 0;
        if (!strcmp(name, "relative") || !strcmp(name, "basename") || !strcmp(name, "writeFileSync") || !strcmp(name, "appendFileSync") || !strcmp(name, "renameSync") || !strcmp(name, "copyFileSync") || !strcmp(name, "symlinkSync")) return 2;
        return 1;
    }
    case B_UP_TEST: case B_UP_EXEC: return 0;
    case B_CRYPTO_RANDOM: return 1;
    case B_CRYPTO_UUID: return 0;
    case B_SUBTLE_DIGEST: return 2;
    case B_SUBTLE_ENC: case B_SUBTLE_DEC: case B_SUBTLE_SIGN: return 3;
    case B_FUNC_HASINSTANCE: return 1;
    case B_SUBTLE_VERIFY: return 4;
    case B_CJS_REQUIRE: case B_CJS_REQUIRE_RESOLVE: return 1;
    case B_SUBTLE_GENKEY: case B_SUBTLE_DERIVE: return 3;
    case B_SUBTLE_IMPORT: case B_SUBTLE_DERIVEKEY: return 5;
    case B_SUBTLE_EXPORT: return 2;
    case B_SUBTLE_WRAP: return 4;
    case B_SUBTLE_UNWRAP: return 7;
    case B_REFLECT_GET: case B_REFLECT_HAS: case B_REFLECT_DELETE: case B_REFLECT_GETOWNDESC: case B_REFLECT_SETPROTO: return 2;
    case B_REFLECT_SET: case B_REFLECT_DEFINE: case B_REFLECT_APPLY: return 3;
    case B_REFLECT_OWNKEYS: case B_REFLECT_GETPROTO: case B_REFLECT_ISEXT: case B_REFLECT_PREVENTEXT: return 1;
    case B_REFLECT_CONSTRUCT: return 2;
    case B_PROXY_REVOCABLE: return 2;
    case B_PROXY_REVOKE: return 0;
    case B_TA_SET: return 1;
    case B_DATE_UTC: return 7;
    case B_AB_ISVIEW: case B_AB_RESIZE: case B_ARRAY_FROMASYNC: return 1;
    case B_TA_SUBARRAY: return 2;
    case B_ARRAY_KEYS: case B_ARRAY_VALUES: case B_ARRAY_ENTRIES:
    case B_MAP_KEYS: case B_MAP_VALUES: case B_MAP_ENTRIES:
    case B_SET_VALUES: case B_SET_ENTRIES: case B_MAP_ITER: case B_SET_ITER:
    case B_TA_KEYS: case B_TA_VALUES: case B_TA_ENTRIES:
    case B_HD_ENTRIES: case B_HD_KEYS: case B_HD_VALUES:
    case B_FD_ENTRIES: case B_FD_KEYS: case B_FD_VALUES:
    case B_USP_ENTRIES: case B_USP_KEYS: case B_USP_VALUES:
    case B_DTL_ENTRIES: case B_DTL_KEYS: case B_DTL_VALUES:
    case B_NAVIGATE_ENTRIES: return 0;
    case B_DS_USE: case B_ADS_USE: case B_DS_DEFER: case B_ADS_DEFER: return 1;
    case B_DS_ADOPT: case B_ADS_ADOPT: return 2;
    case B_BIGINT_ASINTN: case B_BIGINT_ASUINTN: return 2;
    case B_BIGINT_TOSTRING: case B_BIGINT_LOCALE: return 0;
    case B_ATOMICS_LOAD: return 2;
    case B_ATOMICS_STORE: case B_ATOMICS_ADD: case B_ATOMICS_SUB: case B_ATOMICS_AND: case B_ATOMICS_OR: case B_ATOMICS_XOR: case B_ATOMICS_XCHG: return 3;
    case B_ATOMICS_CMPXCHG: case B_ATOMICS_WAIT: case B_ATOMICS_WAITASYNC: return 4;
    case B_ATOMICS_ISLOCKFREE: return 1;
    case B_ATOMICS_NOTIFY: return 3;
    case B_ATOMICS_PAUSE: return 0;
    case B_ATOMICS_WAKE: return 1;
    case B_DV_GETI8: case B_DV_GETU8: case B_DV_GETI16: case B_DV_GETU16: case B_DV_GETI32: case B_DV_GETU32: case B_DV_GETF16: case B_DV_GETF32: case B_DV_GETF64: case B_DV_GETBIG64: case B_DV_GETBIGU64: return 1;
    case B_DV_SETBIG64: case B_DV_SETBIGU64: case B_DV_SETF16: case B_DV_SETI8: case B_DV_SETU8: case B_DV_SETI16: case B_DV_SETU16: case B_DV_SETI32: case B_DV_SETU32: case B_DV_SETF32: case B_DV_SETF64: return 2;
    case B_DATE_SETUTCMILLISECONDS: case B_DATE_SETUTCDATE: case B_DATE_SETTIME: case B_DATE_SETYEAR: case B_DATE_SETMILLISECONDS: case B_DATE_SETDATE: return 1;
    case B_DATE_SETUTCSECONDS: case B_DATE_SETUTCMONTH: case B_DATE_SETSECONDS: case B_DATE_SETMONTH: return 2;
    case B_DATE_SETUTCMINUTES: case B_DATE_SETUTCFULLYEAR: case B_DATE_SETMINUTES: case B_DATE_SETFULLYEAR: return 3;
    case B_DATE_SETUTCHOURS: case B_DATE_SETHOURS: return 4;
    case B_DATE_GETTIMEZONE: return 0;
    case B_ERROR_CAPTURE: return 2;
    case B_ERROR_ISERROR: return 1;
    case B_FINREG_REGISTER: return 2;
    case B_FINREG_UNREGISTER: return 1;
    case B_INTL_DISPLAYNAMES: return 2;
    case B_INTL_LOCALE: case B_INTL_SUPPORTED: return 1;
    case B_IH_TAKE: case B_IH_DROP: return 1;
    case B_JSON_RAWJSON: case B_JSON_ISRAWJSON: return 1;
    case B_RE_STATIC_SET: return 1;
    case B_WASM_COMPILEERROR: case B_WASM_LINKERROR: case B_WASM_RUNTIMEERROR:
    case B_WASM_TAG: case B_WASM_EXCEPTION: case B_WASM_IS:
    case B_WASM_MEMORY: case B_WASM_TABLE: case B_WASM_GLOBAL:
    case B_WASM_MEM_GROW: case B_WASM_TABLE_GROW: case B_WASM_TABLE_GET: case B_WASM_TABLE_SET: return 1;
    case B_WASM_GLOBAL_VALUE_SET: return 1;
    case B_WASM_MEM_BUFFER_GET: case B_WASM_TABLE_LENGTH_GET: case B_WASM_GLOBAL_VALUEOF:
    case B_WASM_GLOBAL_VALUE_GET: return 0;
    case B_WASM_MODULE_CTOR: case B_WASM_INSTANCE_CTOR: case B_WASM_MODULE_EXPORTS:
    case B_WASM_MODULE_IMPORTS: case B_WASM_VALIDATE: case B_WASM_COMPILE: case B_WASM_INSTANTIATE: return 1;
    case B_WASM_MODULE_CUSTOMSECTIONS: return 2;
    case B_WASM_INSTANCE_EXPORTS_GET: return 0;
    case B_WASM_GETARG: return 2;
    case B_AITER_FROM: case B_AITER_TAKE: case B_AITER_DROP: case B_AITER_REDUCE: return 1;
    case B_AITER_CTOR_SET: case B_AITER_TAG_SET: return 1;
    case B_AITER_CTOR_GET: case B_AITER_TAG_GET: case B_AITER_TOARRAY: case B_AITER_TOASYNC: return 0;
    case B_MATH_F16: return 1;
    case B_NUMBER_ISINTEGER: return 1;
    case B_SAB_GROW: return 1;
    case B_SET_UNION: case B_SET_INTERSECTION: case B_SET_DIFFERENCE: case B_SET_SYMDIFF: case B_SET_ISSUBSET: case B_SET_ISSUPERSET: case B_SET_ISDISJOINT: return 1;
    case B_SYMBOL_FOR: case B_SYMBOL_KEYFOR: return 1;
    case B_STRING_ANCHOR: case B_STRING_FONTCOLOR: case B_STRING_FONTSIZE: case B_STRING_LINK: return 1;
    case B_ARRAY_TOARRAY: return 0;
    default: break;
    }
    if (!strcmp(name, "toString")) return id == B_NUMBER_TOSTRING ? 1 : 0;
    if (!strcmp(name, "valueOf")) return 0;
    if (!strcmp(name, "hasOwnProperty") || !strcmp(name, "propertyIsEnumerable") || !strcmp(name, "isPrototypeOf") || !strcmp(name, "__lookupGetter__") || !strcmp(name, "__lookupSetter__")) return 1;
    if (!strcmp(name, "__defineGetter__") || !strcmp(name, "__defineSetter__")) return 2;
    if (!strcmp(name, "call") || !strcmp(name, "bind")) return 1;
    if (!strcmp(name, "apply")) return 2;
    if (!strcmp(name, "assign") || !strcmp(name, "create")) return 2;
    if (!strcmp(name, "defineProperty")) return 3;
    if (!strcmp(name, "defineProperties")) return 2;
    if (!strcmp(name, "getOwnPropertyDescriptor")) return 2;
    if (!strcmp(name, "getPrototypeOf") || !strcmp(name, "setPrototypeOf")) return !strcmp(name, "setPrototypeOf") ? 2 : 1;
    if (!strcmp(name, "is") || !strcmp(name, "hasOwn")) return 2;
    if (!strcmp(name, "isSafeInteger")) return 1;
    if (!strcmp(name, "with")) return 2;
    if (!strcmp(name, "keys") || !strcmp(name, "values") || !strcmp(name, "entries") || !strcmp(name, "getOwnPropertyNames") || !strcmp(name, "getOwnPropertySymbols") || !strcmp(name, "getOwnPropertyDescriptors") || !strcmp(name, "fromEntries") || !strcmp(name, "freeze") || !strcmp(name, "seal") || !strcmp(name, "preventExtensions") || !strcmp(name, "isFrozen") || !strcmp(name, "isSealed") || !strcmp(name, "isExtensible")) return 1;
    if (!strcmp(name, "groupBy")) return 2;
    if (!strcmp(name, "parse")) return id == B_DATE_PARSE ? 1 : 2;
    if (!strcmp(name, "stringify")) return 3;
    if (!strcmp(name, "eval") || !strcmp(name, "isNaN") || !strcmp(name, "isFinite") || !strcmp(name, "escape") || !strcmp(name, "unescape") || !strcmp(name, "encodeURI") || !strcmp(name, "encodeURIComponent") || !strcmp(name, "decodeURI") || !strcmp(name, "decodeURIComponent") || !strcmp(name, "parseFloat")) return 1;
    if (!strcmp(name, "parseInt")) return 2;
    if (!strcmp(name, "structuredClone")) return 2;
    if (!strcmp(name, "from") || !strcmp(name, "isArray") || !strcmp(name, "raw") || !strcmp(name, "fromCharCode") || !strcmp(name, "fromCodePoint") || !strcmp(name, "btoa") || !strcmp(name, "atob") || !strcmp(name, "fromHex") || !strcmp(name, "fromBase64") || !strcmp(name, "setFromHex") || !strcmp(name, "setFromBase64")) return 1;
    if (!strcmp(name, "of")) return 0;
    if (!strcmp(name, "setTimeout") || !strcmp(name, "setInterval") || !strcmp(name, "queueMicrotask") || !strcmp(name, "requestAnimationFrame")) return 1;
    if (!strcmp(name, "clearTimeout") || !strcmp(name, "clearInterval") || !strcmp(name, "cancelAnimationFrame") || !strcmp(name, "random") || !strcmp(name, "now")) return 0;
    if (!strcmp(name, "max") || !strcmp(name, "min") || !strcmp(name, "pow") || !strcmp(name, "atan2") || !strcmp(name, "hypot") || !strcmp(name, "imul")) return 2;
    if (!strcmp(name, "abs") || !strcmp(name, "floor") || !strcmp(name, "ceil") || !strcmp(name, "round") || !strcmp(name, "sqrt") || !strcmp(name, "trunc") || !strcmp(name, "sign") || !strcmp(name, "log") || !strcmp(name, "exp") || !strcmp(name, "sin") || !strcmp(name, "cos") || !strcmp(name, "tan") || !strcmp(name, "cbrt") || !strcmp(name, "log2") || !strcmp(name, "log10") || !strcmp(name, "asin") || !strcmp(name, "acos") || !strcmp(name, "atan") || !strcmp(name, "sinh") || !strcmp(name, "cosh") || !strcmp(name, "tanh") || !strcmp(name, "asinh") || !strcmp(name, "acosh") || !strcmp(name, "atanh") || !strcmp(name, "expm1") || !strcmp(name, "log1p") || !strcmp(name, "fround") || !strcmp(name, "clz32")) return 1;
    if (!strcmp(name, "push") || !strcmp(name, "unshift") || !strcmp(name, "join") || !strcmp(name, "indexOf") || !strcmp(name, "lastIndexOf") || !strcmp(name, "includes") || !strcmp(name, "forEach") || !strcmp(name, "map") || !strcmp(name, "filter") || !strcmp(name, "some") || !strcmp(name, "every") || !strcmp(name, "find") || !strcmp(name, "findIndex") || !strcmp(name, "findLast") || !strcmp(name, "findLastIndex") || !strcmp(name, "flatMap") || !strcmp(name, "fill") || !strcmp(name, "sort") || !strcmp(name, "concat") || !strcmp(name, "at") || !strcmp(name, "toSorted") || !strcmp(name, "charAt") || !strcmp(name, "charCodeAt") || !strcmp(name, "codePointAt") || !strcmp(name, "startsWith") || !strcmp(name, "endsWith") || !strcmp(name, "repeat") || !strcmp(name, "padStart") || !strcmp(name, "padEnd") || !strcmp(name, "match") || !strcmp(name, "matchAll") || !strcmp(name, "search") || !strcmp(name, "localeCompare") || !strcmp(name, "get") || !strcmp(name, "has") || !strcmp(name, "delete") || !strcmp(name, "add") || !strcmp(name, "reverse") || !strcmp(name, "flat")) return (!strcmp(name, "flat") || !strcmp(name, "reverse")) ? 0 : 1;
    if (!strcmp(name, "slice") || !strcmp(name, "splice") || !strcmp(name, "copyWithin") || !strcmp(name, "toSpliced") || !strcmp(name, "substring") || !strcmp(name, "substr") || !strcmp(name, "split") || !strcmp(name, "replace") || !strcmp(name, "replaceAll")) return 2;
    if (!strcmp(name, "reduce") || !strcmp(name, "reduceRight")) return 1;
    if (!strcmp(name, "set")) return id == B_REFLECT_SET ? 3 : 2;
    if (!strcmp(name, "getOrInsert") || !strcmp(name, "getOrInsertComputed")) return 2;
    if (!strcmp(name, "then")) return 2;
    if (!strcmp(name, "catch") || !strcmp(name, "finally") || !strcmp(name, "resolve") || !strcmp(name, "reject") || !strcmp(name, "all") || !strcmp(name, "allSettled") || !strcmp(name, "race") || !strcmp(name, "any") || !strcmp(name, "try")) return 1;
    if (!strcmp(name, "withResolvers")) return 0;
    if (!strcmp(name, "test") || !strcmp(name, "exec") || !strcmp(name, "compile")) return !strcmp(name, "compile") ? 2 : 1;
    if (!strcmp(name, "toFixed") || !strcmp(name, "toPrecision") || !strcmp(name, "toExponential") || !strcmp(name, "toJSON")) return 1;
    if (!strcmp(name, "ownKeys") || !strcmp(name, "isExtensible") || !strcmp(name, "preventExtensions") || !strcmp(name, "deleteProperty") || !strcmp(name, "getOwnPropertyDescriptor")) return !strcmp(name, "deleteProperty") ? 2 : (!strcmp(name, "getOwnPropertyDescriptor") ? 2 : 1);
    if (!strcmp(name, "defineProperty")) return 3;
    if (!strcmp(name, "apply") || !strcmp(name, "setPrototypeOf")) return !strcmp(name, "apply") ? 3 : 2;
    if (!strcmp(name, "construct")) return 2;
    if (!strcmp(name, "Object") || !strcmp(name, "Function") || !strcmp(name, "Array") || !strcmp(name, "Number") || !strcmp(name, "String") || !strcmp(name, "Boolean") || !strcmp(name, "BigInt") || !strcmp(name, "Symbol") || !strcmp(name, "Error") || !strcmp(name, "TypeError") || !strcmp(name, "RangeError") || !strcmp(name, "SyntaxError") || !strcmp(name, "ReferenceError") || !strcmp(name, "EvalError") || !strcmp(name, "URIError")) return !strcmp(name, "Symbol") ? 0 : 1;
    if (!strcmp(name, "AggregateError")) return 2;
    if (!strcmp(name, "SuppressedError")) return 3;
    if (!strcmp(name, "Date")) return 7;
    if (!strcmp(name, "RegExp")) return 2;
    if (!strcmp(name, "Map") || !strcmp(name, "Set") || !strcmp(name, "WeakMap") || !strcmp(name, "WeakSet") || !strcmp(name, "Proxy")) return !strcmp(name, "Proxy") ? 2 : 0;
    if (!strcmp(name, "Promise")) return 1;
    if (!strcmp(name, "ArrayBuffer") || !strcmp(name, "SharedArrayBuffer") || !strcmp(name, "DataView") || !strcmp(name, "WeakRef") || !strcmp(name, "FinalizationRegistry")) return 1;
    if (!strcmp(name, "TypedArray") || !strcmp(name, "Uint8Array") || !strcmp(name, "Int8Array") || !strcmp(name, "Uint8ClampedArray") || !strcmp(name, "Int16Array") || !strcmp(name, "Uint16Array") || !strcmp(name, "Int32Array") || !strcmp(name, "Uint32Array") || !strcmp(name, "Float16Array") || !strcmp(name, "Float32Array") || !strcmp(name, "Float64Array") || !strcmp(name, "BigInt64Array") || !strcmp(name, "BigUint64Array")) return 3;
    if (!strcmp(name, "Event") || !strcmp(name, "CustomEvent") || !strcmp(name, "DOMException") || !strcmp(name, "URL") || !strcmp(name, "Request") || !strcmp(name, "WebSocket") || !strcmp(name, "MutationObserver") || !strcmp(name, "ResizeObserver") || !strcmp(name, "IntersectionObserver") || !strcmp(name, "PerformanceObserver") || !strcmp(name, "BroadcastChannel") || !strcmp(name, "MessageChannel")) return !strcmp(name, "MessageChannel") ? 0 : 1;
    if (!strcmp(name, "EventTarget") || !strcmp(name, "AbortController") || !strcmp(name, "AbortSignal") || !strcmp(name, "Headers") || !strcmp(name, "Response") || !strcmp(name, "Blob") || !strcmp(name, "FormData") || !strcmp(name, "URLSearchParams") || !strcmp(name, "FileReader") || !strcmp(name, "TextEncoder") || !strcmp(name, "TextDecoder") || !strcmp(name, "DOMParser") || !strcmp(name, "XPathEvaluator") || !strcmp(name, "XMLHttpRequest")) return 0;
    if (!strcmp(name, "File")) return 2;
    if (!strcmp(name, "AbortSignal")) return 0;
    return 0;
}

static Value make_native_value(int id, const char *name) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = id;
    f->name = xstrdup(name);
    function_define_meta(f, name, native_name_arity(name, id));
    return v_obj(f);
}
static void def_native(Obj *o, const char *name, int id) {
    obj_set(o, name, make_native_value(id, name));
    Prop *p = obj_find_prop(o, name);
    if (p) p->enumerable = 0;
}
static void def_global_native(Env *e, const char *name, int id) {
    env_define(e, name, make_native_value(id, name));
}

static Obj *make_iter_result(VM *vm, Obj *a) {
    obj_set(a, "next", make_native_value(B_ITER_NEXT, "next"));
    obj_set(a, "Symbol.\037iterator", make_native_value(B_ITER_SELF, "[Symbol.iterator]"));
    a->iter_index = 0;
    return a;
}
typedef struct JSrcNode {
    size_t start, end;
    Value orig;
    int is_container;
    char *key;
    char *source;
    struct JSrcNode *first, *last, *next;
} JSrcNode;
static void jsrc_free(JSrcNode *n) {
    if (!n) return;
    JSrcNode *c = n->first;
    while (c) { JSrcNode *nx = c->next; jsrc_free(c); c = nx; }
    free(n->key);
    free(n->source);
    free(n);
}
static void jsrc_add_child(JSrcNode *parent, JSrcNode *child, const char *key) {
    if (!parent || !child) return;
    if (key) {
        for (JSrcNode *c = parent->first; c; c = c->next) {
            if (c->key && !strcmp(c->key, key)) {
                JSrcNode *oldc = c->first;
                while (oldc) { JSrcNode *nx = oldc->next; jsrc_free(oldc); oldc = nx; }
                c->start = child->start; c->end = child->end; c->orig = child->orig;
                c->is_container = child->is_container; c->first = child->first; c->last = child->last;
                free(c->source); c->source = child->source; child->source = NULL;
                free(child->key); free(child);
                return;
            }
        }
        child->key = xstrdup(key);
    }
    if (parent->last) parent->last->next = child; else parent->first = child;
    parent->last = child;
}
static JSrcNode *jsrc_find_key(JSrcNode *parent, const char *key) {
    if (!parent || !key) return NULL;
    for (JSrcNode *c = parent->first; c; c = c->next)
        if (c->key && !strcmp(c->key, key)) return c;
    return NULL;
}
static JSrcNode *jsrc_find_index(JSrcNode *parent, int idx) {
    if (!parent || idx < 0) return NULL;
    int i = 0;
    for (JSrcNode *c = parent->first; c; c = c->next, i++)
        if (i == idx) return c;
    return NULL;
}
static int jsrc_value_matches(Value a, Value b) {
    if (a.t != b.t) return 0;
    switch (a.t) {
    case V_UNDEF: case V_NULL: return 1;
    case V_BOOL: return a.u.b == b.u.b;
    case V_NUM:
        if (isnan(a.u.n) && isnan(b.u.n)) return 1;
        if (a.u.n != b.u.n) return 0;
        if (a.u.n == 0) return signbit(a.u.n) == signbit(b.u.n);
        return 1;
    case V_STR: return string_utf16_compare(a.u.s, b.u.s) == 0;
    case V_OBJ: return a.u.o == b.u.o;
    default: return 0;
    }
}
typedef struct {
    const char *s;
    size_t pos;
    VM *vm;
    int failed;
    int track_src;
} JParser;

static void jp_skip(JParser *jp) {
    while (jp->s[jp->pos] == ' ' || jp->s[jp->pos] == '\t' || jp->s[jp->pos] == '\n' || jp->s[jp->pos] == '\r') jp->pos++;
}
static Value jp_value(JParser *jp, JSrcNode **out_node);
static char *jp_string(JParser *jp) {
    if (jp->s[jp->pos] != '"') { jp->failed = 1; return NULL; }
    jp->pos++;
    Buf b; buf_init(&b);
    while (jp->s[jp->pos] && jp->s[jp->pos] != '"') {
        char c = jp->s[jp->pos++];
        if ((unsigned char)c < 0x20) { jp->failed = 1; return NULL; }
        if (c == '\\') {
            char e = jp->s[jp->pos++];
            switch (e) {
            case 'n': buf_putc(&b, '\n'); break;
            case 'r': buf_putc(&b, '\r'); break;
            case 't': buf_putc(&b, '\t'); break;
            case 'b': buf_putc(&b, '\b'); break;
            case 'f': buf_putc(&b, '\f'); break;
            case '"': buf_putc(&b, '"'); break;
            case '\\': buf_putc(&b, '\\'); break;
            case '/': buf_putc(&b, '/'); break;
            case 'u': {
                int v = 0;
                for (int i = 0; i < 4; i++) {
                    int h = hexval(jp->s[jp->pos + (size_t)i]);
                    if (h < 0) { jp->failed = 1; return NULL; }
                    v = (v << 4) | h;
                }
                jp->pos += 4;
                if (v >= 0xD800 && v <= 0xDBFF && jp->s[jp->pos] == '\\' && jp->s[jp->pos + 1] == 'u') {
                    int v2 = 0, ok = 1;
                    for (int i = 0; i < 4; i++) {
                        int h = hexval(jp->s[jp->pos + 2 + (size_t)i]);
                        if (h < 0) { ok = 0; break; }
                        v2 = (v2 << 4) | h;
                    }
                    if (ok && v2 >= 0xDC00 && v2 <= 0xDFFF) {
                        unsigned scalar = 0x10000u + (((unsigned)v - 0xD800u) << 10) + ((unsigned)v2 - 0xDC00u);
                        utf8_encode(&b, scalar);
                        jp->pos += 6;
                        break;
                    }
                }
                utf8_encode(&b, (unsigned)v);
                break;
            }
            default: jp->failed = 1; return NULL;
            }
        } else buf_putc(&b, c);
    }
    if (jp->s[jp->pos] != '"') { jp->failed = 1; return NULL; }
    jp->pos++;
    return buf_take(&b);
}
static Value jp_value(JParser *jp, JSrcNode **out_node) {
    if (out_node) *out_node = NULL;
    jp_skip(jp);
    size_t start = jp->pos;
    JSrcNode *node = NULL;
    if (jp->track_src) {
        node = xmalloc(sizeof(*node));
        memset(node, 0, sizeof(*node));
        node->start = start;
    }
    char c = jp->s[jp->pos];
    if (!c) { jp->failed = 1; jsrc_free(node); return v_undef(); }
    Value ret = v_undef();
    if (c == '"') {
        char *str = jp_string(jp);
        if (!str) { jsrc_free(node); return v_undef(); }
        ret = v_str_take(str);
        goto done;
    }
    if (c == '{') {
        jp->pos++;
        Obj *o = obj_new(OBJ_OBJECT);
        if (jp->vm && jp->vm->object_proto) o->proto = jp->vm->object_proto;
        if (node) node->is_container = 1;
        jp_skip(jp);
        if (jp->s[jp->pos] == '}') { jp->pos++; ret = v_obj(o); goto done; }
        while (!jp->failed) {
            jp_skip(jp);
            char *key = jp_string(jp);
            if (!key) { jp->failed = 1; break; }
            jp_skip(jp);
            if (jp->s[jp->pos] != ':') { jp->failed = 1; free(key); break; }
            jp->pos++;
            JSrcNode *child = NULL;
            Value v = jp_value(jp, &child);
            jsrc_add_child(node, child, key);
            obj_set(o, key, v);
            free(key);
            jp_skip(jp);
            if (jp->s[jp->pos] == ',') { jp->pos++; continue; }
            if (jp->s[jp->pos] == '}') { jp->pos++; break; }
            jp->failed = 1;
        }
        ret = v_obj(o);
        goto done;
    }
    if (c == '[') {
        jp->pos++;
        Obj *a = obj_new(OBJ_ARRAY);
        if (jp->vm && jp->vm->array_proto) a->proto = jp->vm->array_proto;
        if (node) node->is_container = 1;
        jp_skip(jp);
        if (jp->s[jp->pos] == ']') { jp->pos++; ret = v_obj(a); goto done; }
        while (!jp->failed) {
            JSrcNode *child = NULL;
            Value v = jp_value(jp, &child);
            jsrc_add_child(node, child, NULL);
            array_push_raw(a, v);
            jp_skip(jp);
            if (jp->s[jp->pos] == ',') { jp->pos++; continue; }
            if (jp->s[jp->pos] == ']') { jp->pos++; break; }
            jp->failed = 1;
        }
        ret = v_obj(a);
        goto done;
    }
    if (!strncmp(jp->s + jp->pos, "true", 4)) { jp->pos += 4; ret = v_bool(1); goto done; }
    if (!strncmp(jp->s + jp->pos, "false", 5)) { jp->pos += 5; ret = v_bool(0); goto done; }
    if (!strncmp(jp->s + jp->pos, "null", 4)) { jp->pos += 4; ret = v_null(); goto done; }
    if (c == '-' || isdigit((unsigned char)c)) {
        const char *startp = jp->s + jp->pos;
        const char *q = startp;
        if (*q == '-') q++;
        if (*q == '0') q++;
        else if (*q >= '1' && *q <= '9') { while (*q >= '0' && *q <= '9') q++; }
        else { jp->failed = 1; ret = v_undef(); goto done; }
        if (*q == '.') {
            q++;
            if (!(*q >= '0' && *q <= '9')) { jp->failed = 1; ret = v_undef(); goto done; }
            while (*q >= '0' && *q <= '9') q++;
        }
        if (*q == 'e' || *q == 'E') {
            q++;
            if (*q == '+' || *q == '-') q++;
            if (!(*q >= '0' && *q <= '9')) { jp->failed = 1; ret = v_undef(); goto done; }
            while (*q >= '0' && *q <= '9') q++;
        }
        char *end = NULL;
        double d = strtod(startp, &end);
        if (end != q) { jp->failed = 1; ret = v_undef(); goto done; }
        jp->pos = (size_t)(q - jp->s);
        ret = v_num(d);
        goto done;
    }
    jp->failed = 1;
    ret = v_undef();
done:
    if (node) {
        node->end = jp->pos;
        node->orig = ret;
        if (ret.t != V_OBJ && jp->s) {
            size_t n = node->end >= node->start ? node->end - node->start : 0;
            node->source = xmalloc(n + 1);
            memcpy(node->source, jp->s + node->start, n);
            node->source[n] = '\0';
        }
        if (out_node) *out_node = node;
        else jsrc_free(node);
    }
    return ret;
}
static void json_escape(Buf *b, const char *s) {
    buf_putc(b, '"');
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t n = strlen((const char *)p), i = 0;
    while (i < n) {
        unsigned char c = p[i];
        if (c == '"') { buf_append(b, "\\\""); i++; continue; }
        if (c == '\\') { buf_append(b, "\\\\"); i++; continue; }
        if (c == '\n') { buf_append(b, "\\n"); i++; continue; }
        if (c == '\r') { buf_append(b, "\\r"); i++; continue; }
        if (c == '\t') { buf_append(b, "\\t"); i++; continue; }
        if (c == '\b') { buf_append(b, "\\b"); i++; continue; }
        if (c == '\f') { buf_append(b, "\\f"); i++; continue; }
        if (c < 0x20) {
            char tmp[8]; snprintf(tmp, sizeof(tmp), "\\u%04x", c); buf_append(b, tmp); i++; continue;
        }
        unsigned cp = 0; size_t used = 0;
        if (!string_decode_wtf8(p + i, n - i, &cp, &used)) {
            buf_putc(b, (char)c); i++; continue;
        }
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            unsigned lo = 0; size_t used2 = 0;
            if (i + used < n && string_decode_wtf8(p + i + used, n - i - used, &lo, &used2) &&
                lo >= 0xDC00u && lo <= 0xDFFFu) {
                utf8_encode(b, 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u));
                i += used + used2; continue;
            }
            char tmp[8]; snprintf(tmp, sizeof(tmp), "\\u%04x", cp); buf_append(b, tmp);
            i += used; continue;
        }
        if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            char tmp[8]; snprintf(tmp, sizeof(tmp), "\\u%04x", cp); buf_append(b, tmp);
            i += used; continue;
        }
        buf_append_n(b, (const char *)(p + i), used);
        i += used;
    }
    buf_putc(b, '"');
}

static void json_indent(Buf *b, const char *gap, int depth) {
    if (!gap || !*gap) return;
    buf_putc(b, '\n');
    for (int i = 0; i < depth; i++) buf_append(b, gap);
}
static void dataset_collect_keys(VM *vm, Obj *ds, Obj *out);
static int copy_own_keys_collect(VM *vm, Obj *o, Obj *out);
static int copy_own_descriptor(VM *vm, Value src, Value keyv, const char *key, int *exists, int *enumerable);

/* JSON.stringify: a spec-shaped recursive serializer carrying the holder,
 * replacer function / property list, gap and active-object cycle stack. */
typedef struct {
    VM *vm;
    const char *gap;
    Value replacer_fn;
    Obj *plist;
    Obj **stack;
    int stack_len, stack_cap;
} JsonState;

static int json_callable(Value v) {
    return value_is_callable_value(v);
}
static int json_is_array(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Obj *o = v.u.o;
    if (o->type == OBJ_ARRAY) return 1;
    if (o->type == OBJ_PROXY && !o->proxy_revoked && o->proxy_target) return json_is_array(v_obj(o->proxy_target));
    return 0;
}
static void json_append_number(Buf *b, double n) {
    if (!isfinite(n)) { buf_append(b, "null"); return; }
    if (n == 0) { buf_putc(b, '0'); return; }
    char best[64];
    best[0] = 0;
    for (int prec = 1; prec <= 17; prec++) {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%.*g", prec, n);
        if (strtod(tmp, NULL) == n) { strcpy(best, tmp); break; }
    }
    if (!best[0]) snprintf(best, sizeof(best), "%.17g", n);
    char *ep = strchr(best, 'e');
    if (!ep) ep = strchr(best, 'E');
    double an = fabs(n);
    if (ep && an >= 1e-6 && an < 1e21) {
        /* convert shortest scientific form into plain decimal notation */
        char mant[64];
        size_t ml = (size_t)(ep - best);
        if (ml >= sizeof(mant)) ml = sizeof(mant) - 1;
        memcpy(mant, best, ml); mant[ml] = 0;
        int exp = atoi(ep + 1);
        int neg = mant[0] == '-';
        const char *mp = mant + neg;
        char digits[64]; int nd = 0;
        const char *dot = NULL;
        for (const char *q = mp; *q; q++) {
            if (*q == '.') { dot = q; continue; }
            if (*q >= '0' && *q <= '9' && nd < 60) digits[nd++] = *q;
        }
        digits[nd] = 0;
        int int_digits = dot ? (int)(dot - mp) : (int)strlen(mp);
        int decpos = int_digits + exp;
        Buf t; buf_init(&t);
        if (neg) buf_putc(&t, '-');
        if (decpos <= 0) {
            buf_append(&t, "0.");
            for (int i = 0; i < -decpos; i++) buf_putc(&t, '0');
            buf_append(&t, digits);
        } else if (decpos >= nd) {
            buf_append(&t, digits);
            for (int i = nd; i < decpos; i++) buf_putc(&t, '0');
        } else {
            buf_append_n(&t, digits, (size_t)decpos);
            buf_putc(&t, '.');
            buf_append(&t, digits + decpos);
        }
        buf_append(b, t.data ? t.data : "");
        free(t.data);
        return;
    }
    if (ep) {
        /* normalise exponent digits: 1e-07 -> 1e-7, keep sign */
        char out[80]; size_t oi = 0;
        for (char *q = best; *q && oi + 2 < sizeof(out); q++) {
            if (*q == 'e' || *q == 'E') {
                out[oi++] = 'e';
                char *r = q + 1;
                if (*r == '+' || *r == '-') out[oi++] = *r++;
                while (*r == '0' && r[1]) r++;
                while (*r && oi + 1 < sizeof(out)) out[oi++] = *r++;
                break;
            }
            out[oi++] = *q;
        }
        out[oi] = 0;
        buf_append(b, out);
        return;
    }
    buf_append(b, best);
}
static int json_stack_push(JsonState *st, Obj *o) {
    for (int i = 0; i < st->stack_len; i++) {
        if (st->stack[i] == o) return 0;
    }
    if (st->stack_len >= st->stack_cap) {
        st->stack_cap = st->stack_cap ? st->stack_cap * 2 : 16;
        st->stack = (Obj **)xrealloc(st->stack, (size_t)st->stack_cap * sizeof(Obj *));
    }
    st->stack[st->stack_len++] = o;
    return 1;
}
static void json_stack_pop(JsonState *st) { if (st->stack_len > 0) st->stack_len--; }
static int json_value(JsonState *st, Value v, int depth, Buf *b);
static int json_property(JsonState *st, const char *key, Value holder, int depth, Buf *b) {
    VM *vm = st->vm;
    Value val = get_property(vm, holder, key);
    if (vm_stopped(vm)) return -1;
    if ((val.t == V_OBJ && !value_is_symbol(vm, val)) || big_is(val)) {
        Value tj = get_property(vm, val, "toJSON");
        if (vm_stopped(vm)) return -1;
        if (json_callable(tj)) {
            Value ka = v_str(key);
            val = call_value(vm, tj, val, 1, &ka);
            if (vm_stopped(vm)) return -1;
        }
    }
    if (json_callable(st->replacer_fn)) {
        Value args[2] = { v_str(key), val };
        val = call_value(vm, st->replacer_fn, holder, 2, args);
        if (vm_stopped(vm)) return -1;
    }
    if (val.t == V_OBJ && val.u.o) {
        Obj *o = val.u.o;
        if (obj_has_boxed_prim(o)) {
            Value pv = obj_get_boxed_prim(o);
            /* Only Number/String/Boolean/BigInt wrappers expose their internal slot;
             * boxed Symbol remains an ordinary object for JSON purposes. */
            if (pv.t == V_STR || pv.t == V_NUM || pv.t == V_BOOL || big_is(pv)) val = pv;
        }
    }
    if (big_is(val)) {
        vm_throw_named(vm, "TypeError", "Do not know how to serialize a BigInt");
        return -1;
    }
    return json_value(st, val, depth, b);
}
static int json_plain_value(JsonState *st, Value v, int depth, Buf *b) {
    VM *vm = st->vm;
    int out = 1;
    switch (v.t) {
    case V_UNDEF: return 0;
    case V_NULL: buf_append(b, "null"); break;
    case V_BOOL: buf_append(b, v.u.b ? "true" : "false"); break;
    case V_NUM: json_append_number(b, v.u.n); break;
    case V_STR: json_escape(b, v.u.s); break;
    case V_OBJ: {
        Obj *o = v.u.o;
        if (!o) { buf_append(b, "null"); break; }
        if (o->type == OBJ_SYMBOL) return 0;
        if (json_callable(v)) return 0;
        if (big_is(v) || obj_has(o, "__bigint")) { vm_throw_named(vm, "TypeError", "Do not know how to serialize a BigInt"); return -1; }
        if (o->type == OBJ_OBJECT && o->is_rawjson && o->rawjson_text) {
            buf_append(b, o->rawjson_text);
            break;
        }
        if (!json_stack_push(st, o)) { vm_throw_named(vm, "TypeError", "Converting circular structure to JSON"); return -1; }
        const char *gap = st->gap;
        if (json_is_array(v)) {
            Value lv = get_property(vm, v, "length");
            if (vm_stopped(vm)) { json_stack_pop(st); return -1; }
            double ld = value_to_number(lv);
            if (!(ld > 0) || isnan(ld)) ld = 0;
            if (ld > 9007199254740991.0) ld = 9007199254740991.0;
            long long len = (long long)floor(ld);
            buf_putc(b, '[');
            for (long long i = 0; i < len; i++) {
                if (i) buf_putc(b, ',');
                if (gap && *gap) json_indent(b, gap, depth + 1);
                char ik[32]; snprintf(ik, sizeof(ik), "%lld", i);
                Buf child; buf_init(&child);
                int r = json_property(st, ik, v, depth + 1, &child);
                if (r < 0) { free(child.data); json_stack_pop(st); return -1; }
                if (r == 0) buf_append(b, "null");
                else { if (child.data) buf_append_n(b, child.data, child.len); free(child.data); }
            }
            if (len > 0 && gap && *gap) json_indent(b, gap, depth);
            buf_putc(b, ']');
        } else {
            Obj *own = obj_new(OBJ_ARRAY);
            if (st->plist) {
                for (int pi = 0; pi < st->plist->len; pi++) array_push_raw(own, st->plist->items[pi]);
            } else {
                Obj *keys = obj_new(OBJ_ARRAY);
                if (!copy_own_keys_collect(vm, o, keys)) { json_stack_pop(st); return -1; }
                for (int i = 0; i < keys->len; i++) {
                    Value kv = keys->items[i];
                    if (kv.t != V_STR || !kv.u.s || is_symbol_key(kv.u.s)) continue;
                    int exists = 0, enumerable = 0;
                    if (!copy_own_descriptor(vm, v, kv, kv.u.s, &exists, &enumerable)) { json_stack_pop(st); return -1; }
                    if (exists && enumerable) array_push_raw(own, kv);
                }
            }
            buf_putc(b, '{');
            int first = 1;
            for (int oi = 0; oi < own->len && !vm_stopped(vm); oi++) {
                const char *k = own->items[oi].u.s;
                Buf child; buf_init(&child);
                int r = json_property(st, k, v, depth + 1, &child);
                if (r < 0) { free(child.data); json_stack_pop(st); return -1; }
                if (r == 0) { free(child.data); continue; }
                if (!first) buf_putc(b, ',');
                if (gap && *gap) json_indent(b, gap, depth + 1);
                first = 0;
                json_escape(b, k);
                buf_putc(b, ':');
                if (gap && *gap) buf_putc(b, ' ');
                if (child.data) buf_append_n(b, child.data, child.len);
                free(child.data);
            }
            if (vm_stopped(vm)) { json_stack_pop(st); return -1; }
            if (!first && gap && *gap) json_indent(b, gap, depth);
            buf_putc(b, '}');
        }
        json_stack_pop(st);
        break;
    }
    }
    return out;
}
static int json_value(JsonState *st, Value v, int depth, Buf *b) {
    return json_plain_value(st, v, depth, b);
}
static Value json_stringify(VM *vm, Value target, Value replacer, Value space) {
    JsonState st;
    memset(&st, 0, sizeof(st));
    st.vm = vm;
    st.replacer_fn = v_undef();
    char *gap_mem = NULL;
    const char *gap = "";
    if (json_callable(replacer)) {
        st.replacer_fn = replacer;
    } else if (replacer.t == V_OBJ && replacer.u.o && json_is_array(replacer)) {
        Obj *plist = obj_new(OBJ_ARRAY);
        Value lv = get_property(vm, replacer, "length");
        if (vm_stopped(vm)) return v_undef();
        double ld = value_to_number(lv);
        if (!(ld > 0) || isnan(ld)) ld = 0;
        if (ld > 1000000) ld = 1000000;
        long long len = (long long)floor(ld);
        for (long long i = 0; i < len && !vm_stopped(vm); i++) {
            char ik[32]; snprintf(ik, sizeof(ik), "%lld", i);
            Value item = get_property(vm, replacer, ik);
            if (vm_stopped(vm)) return v_undef();
            Value kv = v_undef();
            if (item.t == V_STR) kv = item;
            else if (item.t == V_NUM) kv = value_to_string(vm, item);
            else if (item.t == V_OBJ && item.u.o && obj_has_boxed_prim(item.u.o)) {
                Value p = obj_get_boxed_prim(item.u.o);
                if (p.t == V_STR) kv = p;
                else if (p.t == V_NUM) kv = value_to_string(vm, p);
            }
            if (vm_stopped(vm)) return v_undef();
            if (kv.t != V_STR || !kv.u.s) continue;
            int dup = 0;
            for (int j = 0; j < plist->len; j++) {
                if (plist->items[j].t == V_STR && plist->items[j].u.s && !strcmp(plist->items[j].u.s, kv.u.s)) { dup = 1; break; }
            }
            if (!dup) array_push_raw(plist, v_str(kv.u.s));
        }
        st.plist = plist;
    }
    Value sp = space;
    if (sp.t == V_OBJ && sp.u.o && obj_has_boxed_prim(sp.u.o)) {
        Value p = obj_get_boxed_prim(sp.u.o);
        if (p.t == V_NUM || p.t == V_STR) sp = p;
        else sp = v_undef();
    }
    if (sp.t == V_NUM) {
        double d = sp.u.n;
        int n = 0;
        if (d > 0) {
            if (isinf(d)) d = 10;
            else {
                d = floor(d);
                if (d > 10) d = 10;
            }
            n = (int)d;
        }
        if (n > 0) {
            gap_mem = (char *)xmalloc((size_t)n + 1);
            memset(gap_mem, ' ', (size_t)n);
            gap_mem[n] = 0;
            gap = gap_mem;
        }
    } else if (sp.t == V_STR) {
        const char *src = sp.u.s ? sp.u.s : "";
        char *gs = string_utf16_slice(src, 0, 10);
        if (gs && gs[0]) { gap_mem = gs; gap = gap_mem; }
        else free(gs);
    }
    st.gap = gap;
    Obj *root = obj_new(OBJ_OBJECT);
    obj_set(root, "", target);
    Buf b; buf_init(&b);
    int r = json_property(&st, "", v_obj(root), 0, &b);
    free(st.stack);
    free(gap_mem);
    if (vm_stopped(vm) || r < 0) {
        free(b.data);
        return v_undef();
    }
    if (r == 0) { free(b.data); return v_undef(); }
    return v_str_take(buf_take(&b));
}
static Value array_from_slice(Obj *a, int start, int end) {
    Obj *r = obj_new(OBJ_ARRAY);
    if (start < 0) start = 0;
    if (end > a->len) end = a->len;
    for (int i = start; i < end; i++) array_push_raw(r, a->items[i]);
    return v_obj(r);
}

static int key_equal(Value a, Value b) {
    if (a.t == V_NUM && b.t == V_NUM && isnan(a.u.n) && isnan(b.u.n)) return 1;
    return strict_eq(a, b);
}
static int map_find(Obj *o, Value key) {
    for (int i = 0; i < o->entry_count; i++)
        if (key_equal(o->keys[i], key)) return i;
    return -1;
}
static void map_entry_push(Obj *o, Value key, Value val) {
    if (o->entry_count == o->entry_cap) {
        o->entry_cap = o->entry_cap ? o->entry_cap * 2 : 8;
        o->keys = xrealloc(o->keys, sizeof(Value) * (size_t)o->entry_cap);
        o->vals = xrealloc(o->vals, sizeof(Value) * (size_t)o->entry_cap);
        o->entry_seq = xrealloc(o->entry_seq, sizeof(unsigned long long) * (size_t)o->entry_cap);
    }
    o->keys[o->entry_count] = key;
    o->vals[o->entry_count] = val;
    o->entry_seq[o->entry_count] = ++o->entry_seq_next;
    o->entry_count++;
}

static int regexp_normalize_flags(const char *flags, char *out, size_t cap) {
    const char *order = "dgimsuvy";
    if (!flags) flags = "";
    int seen[256]; memset(seen, 0, sizeof(seen));
    for (const char *p = flags; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!strchr(order, (int)c) || c == 0) return 0;
        if (seen[c]) return 0;
        seen[c] = 1;
    }
    if (seen[(unsigned char)'u'] && seen[(unsigned char)'v']) return 0;
    size_t n = 0;
    for (const char *o = order; *o; o++) {
        if (seen[(unsigned char)*o] && n + 1 < cap) out[n++] = *o;
    }
    out[n] = 0;
    return 1;
}
static void regexp_define_last_index(Obj *re) {
    obj_set(re, "lastIndex", v_num(0));
    Prop *lp = obj_find_prop(re, "lastIndex");
    if (lp) { lp->writable = 1; lp->enumerable = 0; lp->configurable = 0; }
}
static Obj *make_regexp(VM *vm, const char *pattern, const char *flags) {
    Obj *re = obj_new(OBJ_REGEXP);
    re->proto = vm->regexp_proto;
    re->regex_pattern = xstrdup(pattern ? pattern : "");
    char norm[32];
    if (!regexp_normalize_flags(flags, norm, sizeof(norm))) {
        re->regex_flags = xstrdup("");
        re->regex_global = 0;
        re->regex_compiled = 0;
        regexp_define_last_index(re);
        vm_throw_named(vm, "SyntaxError", "Invalid regular expression flags");
        return re;
    }
    re->regex_flags = xstrdup(norm);
    re->regex_global = strchr(re->regex_flags, 'g') != NULL;
    char errbuf[80]; errbuf[0] = 0;
    re->regex_prog = NULL;
    if (!rx_compile(re->regex_pattern, re->regex_flags, (RxProg **)&re->regex_prog, errbuf, sizeof(errbuf))) {
        vm_throw_named(vm, "SyntaxError", errbuf[0] ? errbuf : "invalid regular expression");
        re->regex_compiled = 0;
    } else re->regex_compiled = 1;
    regexp_define_last_index(re);
    return re;
}
static int regexp_has_flag(Obj *re, char c) {
    return re && re->regex_flags && strchr(re->regex_flags, c) != NULL;
}
static int regex_search_at(Obj *re, const char *s, int start, regmatch_t *pm, int nmatch) {
    if (!re || !re->regex_compiled || !re->regex_prog || start < 0) return 0;
    return rx_search((RxProg *)re->regex_prog, s, start, pm, nmatch);
}
static double regexp_read_last_index(VM *vm, Obj *re) {
    Value lv = get_property(vm, v_obj(re), "lastIndex");
    double d = 0;
    if (vm_stopped(vm)) return 0;
    if (!value_to_ecma_number(vm, lv, &d) || vm_stopped(vm)) return 0;
    if (isnan(d) || d <= 0) return 0;
    if (isinf(d)) return 1e18;
    return floor(d);
}
static void regexp_write_last_index(VM *vm, Obj *re, double v) {
    if (vm_stopped(vm)) return;
    set_property(vm, v_obj(re), "lastIndex", v_num(v));
}
static int regexp_ncap(Obj *re) {
    int n = re->regex_prog ? rx_ncap((RxProg *)re->regex_prog) : 0;
    if (n > RX_MAX_CAPS) n = RX_MAX_CAPS;
    return n;
}
static void regexp_static_assign(char **slot, const char *s) {
    char *nv = xstrdup(s ? s : "");
    free(*slot);
    *slot = nv;
}
static char *regexp_slice_or_empty(const char *s, int ms, int me, int valid) {
    if (!valid || ms < 0 || me < 0) return xstrdup("");
    return string_utf16_slice(s, (size_t)ms, (size_t)me);
}
static void regexp_update_legacy_statics(VM *vm, const char *s, int ms, int me,
                                         int slen, regmatch_t *pm, int ncap) {
    regexp_static_assign(&vm->re_static_input, s);
    char *tmp;
    tmp = regexp_slice_or_empty(s, ms, me, 1); regexp_static_assign(&vm->re_static_last_match, tmp); free(tmp);
    tmp = regexp_slice_or_empty(s, 0, ms, 1); regexp_static_assign(&vm->re_static_left_context, tmp); free(tmp);
    tmp = regexp_slice_or_empty(s, me, slen, 1); regexp_static_assign(&vm->re_static_right_context, tmp); free(tmp);
    for (int i = 1; i <= 9; i++) {
        if (i <= ncap && pm[i].rm_so >= 0 && pm[i].rm_eo >= 0)
            tmp = string_utf16_slice(s, (size_t)(pm[i].rm_so + (ms - pm[0].rm_so)),
                                     (size_t)(pm[i].rm_eo + (ms - pm[0].rm_so)));
        else tmp = xstrdup("");
        regexp_static_assign(&vm->re_static_captures[i - 1], tmp);
        free(tmp);
    }
    /* Annex B LastParen is the last capture group in the pattern, or empty if
       that group did not participate. */
    if (ncap > 0 && pm[ncap].rm_so >= 0 && pm[ncap].rm_eo >= 0)
        tmp = string_utf16_slice(s, (size_t)(pm[ncap].rm_so + (ms - pm[0].rm_so)),
                                 (size_t)(pm[ncap].rm_eo + (ms - pm[0].rm_so)));
    else tmp = xstrdup("");
    regexp_static_assign(&vm->re_static_last_paren, tmp);
    free(tmp);
}
static Value regexp_exec_impl(VM *vm, Obj *re, const char *s) {
    if (!re->regex_compiled) return v_null();
    int global = regexp_has_flag(re, 'g');
    int sticky = regexp_has_flag(re, 'y');
    int unicode = regexp_has_flag(re, 'u') || regexp_has_flag(re, 'v');
    int slen = (int)string_utf16_length(s);
    double ldi = (global || sticky) ? regexp_read_last_index(vm, re) : 0;
    if (vm_stopped(vm)) return v_undef();
    if (ldi > (double)slen) {
        if (global || sticky) regexp_write_last_index(vm, re, 0);
        return v_null();
    }
    int start = (int)ldi;
    int ncap = regexp_ncap(re);
    regmatch_t pm[RX_MAX_CAPS + 1];
    if (!regex_search_at(re, s, start, pm, ncap + 1) || (sticky && pm[0].rm_so != 0)) {
        if (global || sticky) regexp_write_last_index(vm, re, 0);
        return v_null();
    }
    int ms = start + (int)pm[0].rm_so, me = start + (int)pm[0].rm_eo;
    regexp_update_legacy_statics(vm, s, ms, me, slen, pm, ncap);
    Obj *a = obj_new(OBJ_ARRAY);
    array_push_raw(a, v_str_take(string_utf16_slice(s, (size_t)ms, (size_t)me)));
    for (int i = 1; i <= ncap; i++) {
        if (pm[i].rm_so < 0) array_push_raw(a, v_undef());
        else array_push_raw(a, v_str_take(string_utf16_slice(s, (size_t)(start + pm[i].rm_so), (size_t)(start + pm[i].rm_eo))));
    }
    obj_set(a, "index", v_num(ms));
    obj_set(a, "input", v_str(s));
    int has_groups = 0;
    Value groups_val = v_undef();
    Obj *groups_obj = NULL;
    RxProg *rp = (RxProg *)re->regex_prog;
    if (rp && rx_name_count(rp) > 0) {
        has_groups = 1;
        groups_obj = obj_new(OBJ_OBJECT);
        groups_obj->proto = NULL;
        groups_obj->proto_is_null_explicit = 1;
        for (int ni = 0; ni < rx_name_count(rp); ni++) {
            int gcap = 0; const char *gname = rx_name_at(rp, ni, &gcap);
            if (!gname) gname = "";
            int dup_before = 0;
            for (int pj = 0; pj < ni; pj++) { int pc = 0; const char *pn = rx_name_at(rp, pj, &pc); if (pn && !strcmp(pn, gname)) { dup_before = 1; break; } }
            if (dup_before) continue;
            int chosen = 0;
            for (int nj = ni; nj < rx_name_count(rp); nj++) {
                int cc = 0; const char *cn = rx_name_at(rp, nj, &cc);
                if (cn && !strcmp(cn, gname) && cc > 0 && cc <= ncap && pm[cc].rm_so >= 0) { chosen = cc; break; }
            }
            if (!chosen) obj_set(groups_obj, gname, v_undef());
            else obj_set(groups_obj, gname, v_str_take(string_utf16_slice(s, (size_t)(start + pm[chosen].rm_so), (size_t)(start + pm[chosen].rm_eo))));
        }
        groups_val = v_obj(groups_obj);
    }
    obj_set(a, "groups", groups_val);
    if (regexp_has_flag(re, 'd')) {
        Obj *ix = obj_new(OBJ_ARRAY);
        for (int i = 0; i <= ncap; i++) {
            if (pm[i].rm_so < 0) array_push_raw(ix, v_undef());
            else {
                Obj *pair = obj_new(OBJ_ARRAY);
                array_push_raw(pair, v_num(start + pm[i].rm_so));
                array_push_raw(pair, v_num(start + pm[i].rm_eo));
                array_push_raw(ix, v_obj(pair));
            }
        }
        if (has_groups) {
            Obj *ig = obj_new(OBJ_OBJECT);
            ig->proto = NULL;
            ig->proto_is_null_explicit = 1;
            for (int ni = 0; ni < rx_name_count(rp); ni++) {
                int gcap = 0; const char *gname = rx_name_at(rp, ni, &gcap);
                if (!gname) gname = "";
                int dup_before = 0;
                for (int pj = 0; pj < ni; pj++) { int pc = 0; const char *pn = rx_name_at(rp, pj, &pc); if (pn && !strcmp(pn, gname)) { dup_before = 1; break; } }
                if (dup_before) continue;
                int chosen = 0;
                for (int nj = ni; nj < rx_name_count(rp); nj++) {
                    int cc = 0; const char *cn = rx_name_at(rp, nj, &cc);
                    if (cn && !strcmp(cn, gname) && cc > 0 && cc <= ncap && pm[cc].rm_so >= 0) { chosen = cc; break; }
                }
                if (!chosen) obj_set(ig, gname, v_undef());
                else {
                    Obj *pair = obj_new(OBJ_ARRAY);
                    array_push_raw(pair, v_num(start + pm[chosen].rm_so));
                    array_push_raw(pair, v_num(start + pm[chosen].rm_eo));
                    obj_set(ig, gname, v_obj(pair));
                }
            }
            obj_set(ix, "groups", v_obj(ig));
        } else obj_set(ix, "groups", v_undef());
        obj_set(a, "indices", v_obj(ix));
    }
    if (global || sticky) {
        double next = (double)me;
        (void)unicode;
        regexp_write_last_index(vm, re, next);
    }
    return v_obj(a);
}
static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
static double date_time_clip(double t) {
    if (!isfinite(t) || fabs(t) > 8.64e15) return NAN;
    return trunc(t) + 0.0;
}
static double date_days_from_civil(double y, double m, double d) {
    y -= (m <= 2.0) ? 1.0 : 0.0;
    double era = floor(y / 400.0);
    double yoe = y - era * 400.0;
    double mp = m + (m > 2.0 ? -3.0 : 9.0);
    double doy = floor((153.0 * mp + 2.0) / 5.0) + d - 1.0;
    double doe = yoe * 365.0 + floor(yoe / 4.0) - floor(yoe / 100.0) + doy;
    return era * 146097.0 + doe - 719468.0;
}
static int date_weekday_from_fields(int Y, int Mo, int D) {
    double days = date_days_from_civil((double)Y, (double)Mo + 1.0, (double)D);
    int w = (int)fmod(days + 4.0, 7.0);
    if (w < 0) w += 7;
    return w;
}
static double date_make_raw_ms(double y, double mo, double d, double h, double mi, double se, double ms) {
    if (!isfinite(y) || !isfinite(mo) || !isfinite(d) || !isfinite(h) || !isfinite(mi) || !isfinite(se) || !isfinite(ms)) return NAN;
    y = trunc(y); mo = trunc(mo); d = trunc(d); h = trunc(h); mi = trunc(mi); se = trunc(se); ms = trunc(ms);
    double ym = y + floor(mo / 12.0);
    double m0 = mo - floor(mo / 12.0) * 12.0;
    double days = date_days_from_civil(ym, m0 + 1.0, 1.0) + (d - 1.0);
    return days * 86400000.0 + h * 3600000.0 + mi * 60000.0 + se * 1000.0 + ms;
}
static double date_make_utc_ms(double y, double mo, double d, double h, double mi, double se, double ms) {
    return date_time_clip(date_make_raw_ms(y, mo, d, h, mi, se, ms));
}
/* Host local time zone offset east of UTC at a UTC instant, in milliseconds. */
static double date_tza_utc(double utc_ms) {
    if (!isfinite(utc_ms)) return 0.0;
    double secd = floor(utc_ms / 1000.0);
    if (secd < -9.0e15 || secd > 9.0e15) return 0.0;
    time_t t = (time_t)secd;
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    if (!localtime_r(&t, &tm)) return 0.0;
    return (double)tm.tm_gmtoff * 1000.0;
}
/* UTC(local_ms): interpret local_ms as wall-clock fields and resolve to UTC. */
static double date_utc_from_local(double local_ms) {
    if (!isfinite(local_ms)) return NAN;
    double secd = floor(local_ms / 1000.0);
    double frac = local_ms - secd * 1000.0;
    double fallback = date_time_clip(local_ms - date_tza_utc(local_ms));
    if (secd < -9.0e15 || secd > 9.0e15) return fallback;
    time_t t = (time_t)secd;
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    if (!gmtime_r(&t, &tm)) return fallback;
    tm.tm_isdst = -1;
    errno = 0;
    time_t lt = mktime(&tm);
    if (lt == (time_t)-1 && errno != 0) return fallback;
    return date_time_clip((double)lt * 1000.0 + frac);
}
static double date_make_local_ms(double y, double mo, double d, double h, double mi, double se, double ms) {
    double raw = date_make_raw_ms(y, mo, d, h, mi, se, ms);
    if (isnan(raw)) return NAN;
    return date_utc_from_local(raw);
}
static int date_require_slot(VM *vm, Value thisv, Obj **out) {
    if (thisv.t != V_OBJ || !thisv.u.o || thisv.u.o->type != OBJ_DATE) {
        vm_throw_named(vm, "TypeError", "Date.prototype method called on incompatible receiver");
        return 0;
    }
    *out = thisv.u.o;
    return 1;
}
static void date_utc_parts(double ms, int *Y, int *Mo, int *D, int *h, int *mi, int *se, int *milli) {
    time_t t = (time_t)floor(ms / 1000.0);
    double rem = ms - (double)t * 1000.0;
    int m = (int)rem;
    if (m < 0) { m += 1000; t -= 1; }
    struct tm tm;
    gmtime_r(&t, &tm);
    if (Y) *Y = tm.tm_year + 1900;
    if (Mo) *Mo = tm.tm_mon;
    if (D) *D = tm.tm_mday;
    if (h) *h = tm.tm_hour;
    if (mi) *mi = tm.tm_min;
    if (se) *se = tm.tm_sec;
    if (milli) *milli = m;
}
static void date_local_parts(double ms, int *Y, int *Mo, int *D, int *h, int *mi, int *se, int *milli) {
    if (isnan(ms)) {
        if (Y) *Y = 0;
        if (Mo) *Mo = 0;
        if (D) *D = 1;
        if (h) *h = 0;
        if (mi) *mi = 0;
        if (se) *se = 0;
        if (milli) *milli = 0;
        return;
    }
    date_utc_parts(ms + date_tza_utc(ms), Y, Mo, D, h, mi, se, milli);
}
static int parse_iso_date(const char *s, double *out_ms) {
    if (!s) return 0;
    const char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    int neg = 0;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    int ydig = 0;
    double year = 0.0;
    while (*p >= '0' && *p <= '9') { year = year * 10.0 + (*p - '0'); p++; ydig++; }
    if (ydig < 4 || ydig > 6) return 0;
    if (neg) year = -year;
    int month = 1, day = 1;
    if (*p == '-') {
        p++;
        if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
        month = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
        if (month < 1 || month > 12) return 0;
        if (*p == '-') {
            p++;
            if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
            day = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
            if (day < 1 || day > 31) return 0;
        }
    }
    int has_time = 0, hh = 0, mm = 0, ss = 0, ms = 0;
    if (*p == 'T' || *p == 't' || *p == ' ') {
        p++; has_time = 1;
        if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
        hh = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
        if (*p != ':') return 0;
        p++;
        if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
        mm = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
        if (hh > 24 || mm > 59) return 0;
        if (*p == ':') {
            p++;
            if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
            ss = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
            if (ss > 59) return 0;
            if (*p == '.') {
                p++;
                int fd = 0, val = 0;
                while (*p >= '0' && *p <= '9') {
                    if (fd < 3) val = val * 10 + (*p - '0');
                    fd++; p++;
                }
                if (fd == 0) return 0;
                if (fd == 1) ms = val * 100; else if (fd == 2) ms = val * 10; else ms = val;
            }
        }
        if (hh == 24 && (mm != 0 || ss != 0 || ms != 0)) return 0;
    }
    int tzmode = 0, tzmin = 0;
    if (*p == 'Z' || *p == 'z') { p++; tzmode = 1; }
    else if (*p == '+' || *p == '-') {
        int sign = (*p == '+') ? 1 : -1; p++;
        if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
        int th = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
        if (*p == ':') p++;
        if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9')) return 0;
        int tm = (p[0] - '0') * 10 + (p[1] - '0'); p += 2;
        if (th > 23 || tm > 59) return 0;
        tzmode = 2; tzmin = sign * (th * 60 + tm);
    }
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p) return 0;
    double raw = date_make_raw_ms(year, (double)(month - 1), (double)day, (double)hh, (double)mm, (double)ss, (double)ms);
    if (isnan(raw)) return 0;
    double utc;
    if (!has_time || tzmode == 1) utc = raw;
    else if (tzmode == 2) utc = raw - (double)tzmin * 60000.0;
    else utc = date_utc_from_local(raw);
    *out_ms = date_time_clip(utc);
    return 1;
}
/* Lower-case copy helper for the legacy (non-ISO) Date.parse fallback. */
static void date_lower_copy(const char *src, char *dst, size_t n) {
    size_t i = 0;
    if (!n) return;
    for (; src && src[i] && i + 1 < n; i++) {
        unsigned char c = (unsigned char)src[i];
        dst[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : (char)c;
    }
    dst[i] = 0;
}
static int date_month_from_name(const char *t) {
    static const char *names[12] = {
        "january", "february", "march", "april", "may", "june",
        "july", "august", "september", "october", "november", "december"
    };
    char lo[32];
    date_lower_copy(t, lo, sizeof(lo));
    size_t n = strlen(lo);
    if (n == 3) {
        for (int i = 0; i < 12; i++) if (!strncmp(lo, names[i], 3)) return i;
        return -1;
    }
    for (int i = 0; i < 12; i++) if (!strcmp(lo, names[i])) return i;
    return -1;
}
/* Parse a time token H:MM[:SS[.frac]] plus optional attached am/pm. */
static int date_parse_time_token(const char *t, int *hh, int *mi, int *ss, int *milli) {
    const char *p = t;
    int h = 0, m = 0, s = 0, ms = 0, nd = 0;
    while (*p >= '0' && *p <= '9' && nd < 2) { h = h * 10 + (*p - '0'); p++; nd++; }
    if (nd == 0 || *p != ':') return 0;
    p++;
    nd = 0;
    while (*p >= '0' && *p <= '9' && nd < 2) { m = m * 10 + (*p - '0'); p++; nd++; }
    if (nd == 0) return 0;
    if (*p == ':') {
        p++; nd = 0;
        while (*p >= '0' && *p <= '9' && nd < 2) { s = s * 10 + (*p - '0'); p++; nd++; }
        if (nd == 0) return 0;
        if (*p == '.' || *p == ',') {
            p++;
            int fd = 0, val = 0;
            while (*p >= '0' && *p <= '9') {
                if (fd < 3) val = val * 10 + (*p - '0');
                fd++; p++;
            }
            if (!fd) return 0;
            if (fd == 1) ms = val * 100; else if (fd == 2) ms = val * 10; else ms = val;
        }
    }
    while (*p == ' ') p++;
    if (p[0] == 'a' || p[0] == 'A') {
        if ((p[1] == 'm' || p[1] == 'M') && !p[2]) {
            if (h < 1 || h > 12) return 0;
            if (h == 12) h = 0;
            p += 2;
        }
    } else if (p[0] == 'p' || p[0] == 'P') {
        if ((p[1] == 'm' || p[1] == 'M') && !p[2]) {
            if (h < 1 || h > 12) return 0;
            if (h < 12) h += 12;
            p += 2;
        }
    }
    if (*p) return 0;
    if (h > 24 || m > 59 || s > 59) return 0;
    if (h == 24 && (m || s || ms)) return 0;
    *hh = h; *mi = m; *ss = s; *milli = ms;
    return 1;
}
static int date_parse_offset(const char *p, int *out_min) {
    if (*p != '+' && *p != '-') return 0;
    int sign = (*p == '+') ? 1 : -1;
    p++;
    if (!(p[0] >= '0' && p[0] <= '9') || !(p[1] >= '0' && p[1] <= '9')) return 0;
    int hh = (p[0] - '0') * 10 + (p[1] - '0');
    p += 2;
    if (*p == ':') p++;
    if (!(p[0] >= '0' && p[0] <= '9') || !(p[1] >= '0' && p[1] <= '9')) return 0;
    int mm = (p[0] - '0') * 10 + (p[1] - '0');
    p += 2;
    if (*p || hh > 23 || mm > 59) return 0;
    *out_min = sign * (hh * 60 + mm);
    return 1;
}
static int date_parse_uint_token(const char *t, long *val, int *digits) {
    const char *p = t;
    long v = 0;
    int d = 0;
    while (*p >= '0' && *p <= '9') {
        if (d < 9) v = v * 10 + (*p - '0');
        d++; p++;
    }
    if (!d) return 0;
    /* Accept English ordinal suffixes such as 1st/22nd/3rd/4th. */
    if ((!strcmp(p, "st") || !strcmp(p, "nd") || !strcmp(p, "rd") || !strcmp(p, "th")) && d <= 2) p += 2;
    if (*p) return 0;
    *val = v; *digits = d;
    return 1;
}
/* Lenient fallback for common human-readable date strings (RFC/Date string,
   month-name forms, slash dates). ISO strings are handled by parse_iso_date
   first; this path mirrors the formats accepted by JSC's Date.parse for the
   default Date/toString/UTCString output and common web inputs. */
static int parse_legacy_date(const char *s, double *out_ms) {
    if (!s) return 0;
    char buf[512];
    size_t bi = 0;
    int depth = 0;
    for (const char *p = s; *p && bi + 1 < sizeof(buf); p++) {
        if (*p == '(') { depth++; buf[bi++] = ' '; continue; }
        if (*p == ')' && depth > 0) { depth--; buf[bi++] = ' '; continue; }
        if (depth > 0) continue;
        buf[bi++] = (*p == ',' || *p == '/') ? ' ' : *p;
    }
    buf[bi] = 0;
    int has_slash = strchr(s, '/') != NULL;
    int has_dash_legacy = 0;
    for (const char *p = s; *p; p++) if (*p == '-' && p != s) { has_dash_legacy = 1; break; }
    char *save = NULL;
    char *tok = strtok_r(buf, " \t\r\n", &save);
    int month = -1, day = 1, year = -999999, year_set = 0;
    int hh = 0, mi = 0, ss = 0, milli = 0, has_time = 0;
    int tz_known = 0, tzmin = 0;
    int have_ampm = 0, ampm = 0;
    long nums[8] = {0};
    int ndig[8] = {0};
    int nn = 0;
    while (tok) {
        char lo[64];
        date_lower_copy(tok, lo, sizeof(lo));
        int mon = date_month_from_name(lo);
        if (mon >= 0) { month = mon; tok = strtok_r(NULL, " \t\r\n", &save); continue; }
        if (!strcmp(lo, "am") || !strcmp(lo, "a.m.")) { have_ampm = 1; ampm = 0; tok = strtok_r(NULL, " \t\r\n", &save); continue; }
        if (!strcmp(lo, "pm") || !strcmp(lo, "p.m.")) { have_ampm = 1; ampm = 1; tok = strtok_r(NULL, " \t\r\n", &save); continue; }
        if (!strcmp(lo, "z") || !strcmp(lo, "utc") || !strcmp(lo, "ut") || !strcmp(lo, "gmt")) {
            tz_known = 1; tzmin = 0;
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        if (!strncmp(lo, "gmt", 3) && (lo[3] == '+' || lo[3] == '-')) {
            if (!date_parse_offset(lo + 3, &tzmin)) return 0;
            tz_known = 1;
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        if ((lo[0] == '+' || lo[0] == '-') && strchr(lo, ':') != NULL) {
            if (!date_parse_offset(lo, &tzmin)) return 0;
            tz_known = 1;
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        if (strchr(tok, ':') != NULL) {
            if (!date_parse_time_token(tok, &hh, &mi, &ss, &milli)) return 0;
            has_time = 1;
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        if ((tok[0] == '+' || tok[0] == '-') && strlen(tok) >= 5) {
            if (!date_parse_offset(tok, &tzmin)) return 0;
            tz_known = 1;
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        long v = 0; int d = 0;
        if (date_parse_uint_token(lo, &v, &d)) {
            if (nn < 8) { nums[nn] = v; ndig[nn] = d; nn++; }
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        /* Ignore weekday names and common zone abbreviations. */
        if (!strcmp(lo, "sun") || !strcmp(lo, "mon") || !strcmp(lo, "tue") || !strcmp(lo, "wed") ||
            !strcmp(lo, "thu") || !strcmp(lo, "fri") || !strcmp(lo, "sat") ||
            !strcmp(lo, "sunday") || !strcmp(lo, "monday") || !strcmp(lo, "tuesday") || !strcmp(lo, "wednesday") ||
            !strcmp(lo, "thursday") || !strcmp(lo, "friday") || !strcmp(lo, "saturday")) {
            tok = strtok_r(NULL, " \t\r\n", &save); continue;
        }
        return 0;
    }
    if (nn == 0) return 0;
    if (month >= 0) {
        if (nn > 2) return 0;
        if (nn >= 2) {
            long a = nums[0], b = nums[1];
            if (ndig[0] >= 4 || a > 31) { year = (int)a; year_set = 1; day = (int)b; }
            else { day = (int)a; year = (int)b; year_set = 1; }
        } else if (nn == 1) {
            if (ndig[0] >= 4 || nums[0] > 31) { year = (int)nums[0]; year_set = 1; day = 1; }
            else return 0;
        }
    } else if (nn == 1) {
        if (ndig[0] >= 4 || nums[0] > 31) {
            year = (int)nums[0]; year_set = 1; month = 0; day = 1;
            /* JSC parses a lone year as UTC midnight (e.g. Date.parse("2020")). */
            tz_known = 1; tzmin = 0;
        }
        else return 0;
    } else if (nn == 3 && (has_slash || has_dash_legacy)) {
        if (ndig[0] >= 4 || nums[0] > 31) {
            year = (int)nums[0]; month = (int)nums[1] - 1; day = (int)nums[2];
        } else if (has_slash && (ndig[2] >= 4 || nums[2] > 31)) {
            month = (int)nums[0] - 1; day = (int)nums[1]; year = (int)nums[2];
        } else if (has_slash) {
            month = (int)nums[0] - 1; day = (int)nums[1];
            year = nums[2] <= 49 ? (int)nums[2] + 2000 : (int)nums[2] + 1900;
        } else return 0;
        year_set = 1;
    } else return 0;
    if (!year_set || month < 0 || month > 11 || day < 1 || day > 31) return 0;
    if (year >= 0 && year <= 99) year += (year <= 49) ? 2000 : 1900;
    if (have_ampm) {
        if (!has_time) return 0;
        if (hh < 1 || hh > 12) return 0;
        if (hh == 12) hh = 0;
        if (ampm) hh += 12;
    } else if (has_time && hh > 24) return 0;
    if (hh == 24 && (mi || ss || milli)) return 0;
    double raw = date_make_raw_ms((double)year, (double)month, (double)day,
                                  (double)hh, (double)mi, (double)ss, (double)milli);
    if (isnan(raw)) return 0;
    double utc = tz_known ? raw - (double)tzmin * 60000.0 : date_utc_from_local(raw);
    *out_ms = date_time_clip(utc);
    return 1;
}
static int parse_date_string(const char *s, double *out_ms) {
    if (parse_iso_date(s, out_ms)) return 1;
    return parse_legacy_date(s, out_ms);
}
static void format_date_iso(double ms, char *buf, size_t n) {
    if (isnan(ms)) { snprintf(buf, n, "Invalid Date"); return; }
    time_t t = (time_t)floor(ms / 1000.0);
    int milli = (int)(ms - (double)t * 1000.0);
    if (milli < 0) { milli += 1000; t -= 1; }
    struct tm tm;
    gmtime_r(&t, &tm);
    int year = tm.tm_year + 1900;
    if (year >= 0 && year <= 9999)
        snprintf(buf, n, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                 year, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec, milli);
    else
        snprintf(buf, n, "%+07d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                 year, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec, milli);
}
static void format_date_year(int Y, char *buf, size_t n) {
    if (Y >= 0 && Y <= 9999) snprintf(buf, n, "%04d", Y);
    else if (Y < 0 && -Y <= 9999) snprintf(buf, n, "-%04d", -Y);
    else snprintf(buf, n, "%d", Y);
}
static void date_zone_strings(double ms, char *offbuf, size_t offn, char *zone, size_t zn) {
    double offms = date_tza_utc(ms);
    int offmin = (int)trunc(offms / 60000.0);
    char sgn = offmin < 0 ? '-' : '+';
    int aom = offmin < 0 ? -offmin : offmin;
    snprintf(offbuf, offn, "GMT%c%02d%02d", sgn, aom / 60, aom % 60);
    zone[0] = 0;
    double secd = floor(ms / 1000.0);
    if (secd >= -9.0e15 && secd <= 9.0e15) {
        time_t zt = (time_t)secd;
        struct tm ztm;
        memset(&ztm, 0, sizeof(ztm));
        if (localtime_r(&zt, &ztm) && ztm.tm_zone && ztm.tm_zone[0])
            snprintf(zone, zn, "%s", ztm.tm_zone);
    }
    if (!zone[0]) snprintf(zone, zn, "UTC");
}
static void format_date_local(double ms, char *buf, size_t n) {
    if (isnan(ms)) { snprintf(buf, n, "Invalid Date"); return; }
    static const char *wd[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int Y, Mo, D, h, mi, se, milli;
    date_local_parts(ms, &Y, &Mo, &D, &h, &mi, &se, &milli);
    int wday = date_weekday_from_fields(Y, Mo, D);
    char ybuf[32], off[24], zone[64];
    format_date_year(Y, ybuf, sizeof(ybuf));
    date_zone_strings(ms, off, sizeof(off), zone, sizeof(zone));
    snprintf(buf, n, "%s %s %02d %s %02d:%02d:%02d %.15s (%.47s)",
             wd[wday], mo[Mo % 12], D, ybuf, h, mi, se, off, zone);
}
/* mode 0: toLocaleString, 1: toLocaleDateString, 2: toLocaleTimeString.
   Default en-US style matching JavaScriptCore's default locale output. */
static void format_date_locale(double ms, int mode, char *buf, size_t n) {
    if (isnan(ms)) { snprintf(buf, n, "Invalid Date"); return; }
    int Y, Mo, D, h, mi, se, milli;
    date_local_parts(ms, &Y, &Mo, &D, &h, &mi, &se, &milli);
    int hr = h % 12;
    if (hr == 0) hr = 12;
    const char *ampm = h < 12 ? "AM" : "PM";
    if (mode == 1) snprintf(buf, n, "%d/%d/%d", Mo + 1, D, Y);
    else if (mode == 2) snprintf(buf, n, "%d:%02d:%02d %s", hr, mi, se, ampm);
    else snprintf(buf, n, "%d/%d/%d, %d:%02d:%02d %s", Mo + 1, D, Y, hr, mi, se, ampm);
}
/* Date.prototype setter helper. which: 0 ms, 1 sec, 2 min, 3 hour, 4 date,
   5 month, 6 fullYear, 7 Annex B setYear. local selects local-time base
   fields and UTC() result conversion vs UTC fields. All present arguments
   are converted with strict ToNumber left-to-right before computing the time
   value; NaN bases stay NaN for ordinary setters while fullYear/setYear
   anchor to the epoch wall fields. */
static double date_apply_set_fields(VM *vm, Obj *o, int which, int argc, Value *argv, int local) {
    int maxa = (which == 3) ? 4 : (which == 2 || which == 6) ? 3 : (which == 1 || which == 5) ? 2 : 1;
    int n = argc < maxa ? argc : maxa;
    double a[4] = { NAN, NAN, NAN, NAN };
    for (int i = 0; i < n; i++) {
        if (!value_to_ecma_number(vm, argv[i], &a[i])) return NAN;
    }
    int Y, Mo, D, h, mi, se, milli;
    if (isnan(o->date_ms)) {
        if (which != 6 && which != 7) return NAN;
        Y = 1970; Mo = 0; D = 1; h = 0; mi = 0; se = 0; milli = 0;
    } else if (local) {
        date_local_parts(o->date_ms, &Y, &Mo, &D, &h, &mi, &se, &milli);
    } else {
        date_utc_parts(o->date_ms, &Y, &Mo, &D, &h, &mi, &se, &milli);
    }
    double ms_part = (which == 0) ? (n > 0 ? a[0] : (double)milli)
                   : (which == 1) ? (n > 1 ? a[1] : (double)milli)
                   : (which == 2) ? (n > 2 ? a[2] : (double)milli)
                   : (which == 3) ? (n > 3 ? a[3] : (double)milli)
                   : (double)milli;
    double se_part = (which == 1) ? (n > 0 ? a[0] : (double)se)
                   : (which == 2) ? (n > 1 ? a[1] : (double)se)
                   : (which == 3) ? (n > 2 ? a[2] : (double)se)
                   : (double)se;
    double mi_part = (which == 2) ? (n > 0 ? a[0] : (double)mi)
                   : (which == 3) ? (n > 1 ? a[1] : (double)mi)
                   : (double)mi;
    double h_part = (which == 3) ? (n > 0 ? a[0] : (double)h) : (double)h;
    double year_part = (which == 6 || which == 7) ? (n > 0 ? a[0] : (double)Y) : (double)Y;
    double mo_part = (which == 5) ? (n > 0 ? a[0] : (double)Mo)
                   : (which == 6) ? (n > 1 ? a[1] : (double)Mo)
                   : (double)Mo;
    double day_part = (which == 4) ? (n > 0 ? a[0] : (double)D)
                    : (which == 5) ? (n > 1 ? a[1] : (double)D)
                    : (which == 6) ? (n > 2 ? a[2] : (double)D)
                    : (double)D;
    if (which == 7) {
        if (n == 0 || isnan(year_part)) { o->date_ms = NAN; return NAN; }
        double yi = trunc(year_part);
        if (yi >= 0.0 && yi <= 99.0) year_part = yi + 1900.0;
        else year_part = yi;
    }
    double raw = date_make_raw_ms(year_part, mo_part, day_part, h_part, mi_part, se_part, ms_part);
    double r = local ? date_utc_from_local(raw) : date_time_clip(raw);
    o->date_ms = r;
    return r;
}
static Value make_date(VM *vm, double ms) {
    Obj *o = obj_new(OBJ_DATE);
    o->proto = vm->date_proto;
    o->date_ms = ms;
    return v_obj(o);
}

static Obj *promise_new(VM *vm) {
    Obj *p = obj_new(OBJ_PROMISE);
    p->proto = vm->promise_proto;
    PromiseData *d = xmalloc(sizeof(PromiseData));
    memset(d, 0, sizeof(*d));
    d->value = v_undef();
    p->promise_data = d;
    return p;
}
static void microtask_push(VM *vm, Obj *promise, Value onF, Value onR, Obj *result, int state, Value value, int finally_mode) {
    if (vm->microtask_count == vm->microtask_cap) {
        vm->microtask_cap = vm->microtask_cap ? vm->microtask_cap * 2 : 8;
        vm->microtasks = xrealloc(vm->microtasks, sizeof(Microtask) * (size_t)vm->microtask_cap);
    }
    Microtask *m = &vm->microtasks[vm->microtask_count++];
    memset(m, 0, sizeof(*m));
    m->promise = promise; m->onFulfilled = onF; m->onRejected = onR; m->result = result;
    m->state = state; m->value = value; m->finally_mode = finally_mode;
}
static void promise_settle(VM *vm, Obj *p, int state, Value v) {
    if (!p || p->type != OBJ_PROMISE || !p->promise_data) return;
    PromiseData *d = p->promise_data;
    if (d->state != 0) return;
    d->state = state; d->value = v;
    PromiseHandler *h = d->handlers;
    d->handlers = NULL;
    while (h) {
        PromiseHandler *next = h->next;
        microtask_push(vm, p, h->onFulfilled, h->onRejected, h->result, state, v, h->finally_mode);
        Microtask *mt = &vm->microtasks[vm->microtask_count - 1];
        mt->cap_resolve = h->cap_resolve; mt->cap_reject = h->cap_reject;
        h = next;
    }
}
static void promise_resolve_value(VM *vm, Obj *p, Value v);
static Value promise_type_error_value(VM *vm, const char *msg) {
    int st = vm->throwing; Value sv = vm->thrown;
    vm->throwing = 0; vm->thrown = v_undef();
    vm_throw_type(vm, msg);
    Value ex = vm->thrown;
    vm->throwing = st; vm->thrown = sv;
    return ex;
}
static Obj *promise_guard_new(VM *vm, Obj *p) {
    Obj *g = obj_new(OBJ_OBJECT);
    obj_set(g, "__pt_done", v_bool(0));
    obj_set(g, "__pt_promise", v_obj(p));
    return g;
}
static int promise_guard_take(Obj *g) {
    if (!g) return 1;
    if (value_to_bool(obj_get(g, "__pt_done"))) return 0;
    obj_set(g, "__pt_done", v_bool(1));
    return 1;
}
static Obj *make_promise_callback_guard(VM *vm, Obj *owner, int reject, Obj *guard) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = reject ? B_PROMISE_REJECT_FN : B_PROMISE_RESOLVE_FN;
    function_define_meta(f, "", 1);
    f->promise_owner = owner;
    f->promise_guard = guard;
    f->promise_reject = reject;
    f->proto = vm->function_proto;
    return f;
}
static Obj *make_promise_callback(VM *vm, Obj *owner, int reject) {
    return make_promise_callback_guard(vm, owner, reject, NULL);
}
static void promise_queue_thenable(VM *vm, Obj *p, Value thenable, Value then_fn) {
    if (vm->microtask_count == vm->microtask_cap) {
        vm->microtask_cap = vm->microtask_cap ? vm->microtask_cap * 2 : 8;
        vm->microtasks = xrealloc(vm->microtasks, sizeof(Microtask) * (size_t)vm->microtask_cap);
    }
    Microtask *m = &vm->microtasks[vm->microtask_count++];
    memset(m, 0, sizeof(*m));
    m->kind = 1; m->promise = p; m->thenable = thenable; m->then_fn = then_fn;
}
static int promise_then_callable(Value thenv) {
    return value_is_callable_value(thenv);
}
static void promise_settle_with_cap(VM *vm, Obj *result, Value cres, Value crej, int state, Value v) {
    Value fn = state == 1 ? cres : crej;
    if (promise_then_callable(fn)) {
        Value arg = v;
        call_value(vm, fn, v_undef(), 1, &arg);
    } else if (result) {
        promise_settle(vm, result, state, v);
    }
}
static void promise_resolve_value(VM *vm, Obj *p, Value v) {
    if (!p || p->type != OBJ_PROMISE || !p->promise_data || p->promise_data->state != 0) return;
    if (v.t == V_OBJ && v.u.o) {
        if (v.u.o == p) {
            promise_settle(vm, p, 2, promise_type_error_value(vm, "Chaining cycle detected for promise"));
            return;
        }
        if (!value_is_primitive_value(v)) {
            Value thenv = get_property(vm, v, "then");
            if (vm->throwing) {
                Value ex = vm->thrown;
                vm->throwing = 0; vm->thrown = v_undef();
                if (p->promise_data->state == 0) promise_settle(vm, p, 2, ex);
                return;
            }
            if (promise_then_callable(thenv)) {
                promise_queue_thenable(vm, p, v, thenv);
                return;
            }
        }
    }
    promise_settle(vm, p, 1, v);
}
static void promise_adopt(VM *vm, Obj *p, Value v) {
    promise_resolve_value(vm, p, v);
}
static Value promise_await_value(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_PROMISE) return v;
    if (v.t == V_OBJ && v.u.o && !value_is_primitive_value(v)) {
        Obj *p = promise_new(vm);
        promise_resolve_value(vm, p, v);
        if (vm_stopped(vm)) return v_undef();
        return v_obj(p);
    }
    return v;
}
static int promise_is_ctor_local(Value v) {
    if (v.t != V_OBJ || !v.u.o) return 0;
    Obj *o = v.u.o;
    if (o->type == OBJ_PROXY) return o->proxy_constructable || (!o->proxy_revoked && o->proxy_target && promise_is_ctor_local(v_obj(o->proxy_target)));
    if (o->type == OBJ_FUNC) return !(o->fn_node && (o->fn_node->flags & (4 | 8 | 16 | 64)));
    if (o->type == OBJ_NATIVE) {
        if (o->native_id == B_BOUND && o->bound_fn) return promise_is_ctor_local(v_obj(o->bound_fn));
        return !o->not_ctor;
    }
    return 0;
}
static int promise_is_default_ctor(VM *vm, Value ctor) {
    Value d = env_get(vm->global, "Promise");
    return ctor.t == V_OBJ && ctor.u.o && d.t == V_OBJ && d.u.o && ctor.u.o == d.u.o;
}
static int promise_species_ctor(VM *vm, Obj *p, Value *out) {
    Value c = get_property(vm, v_obj(p), "constructor");
    if (vm->throwing) return 0;
    if (c.t == V_UNDEF) { *out = env_get(vm->global, "Promise"); return 1; }
    if (c.t != V_OBJ || !c.u.o) { vm_throw_type(vm, "Promise constructor property is not an object"); return 0; }
    Value sp = get_property(vm, c, "Symbol.\037species");
    if (vm->throwing) return 0;
    if (sp.t == V_UNDEF || sp.t == V_NULL) { *out = env_get(vm->global, "Promise"); return 1; }
    if (!promise_is_ctor_local(sp)) { vm_throw_type(vm, "Promise species is not a constructor"); return 0; }
    *out = sp;
    return 1;
}
static int promise_capability_new(VM *vm, Value ctor, Obj **out_p, Value *out_res, Value *out_rej) {
    if (!promise_is_ctor_local(ctor)) { vm_throw_type(vm, "Promise constructor is not a constructor"); return 0; }
    Obj *cap = obj_new(OBJ_OBJECT);
    obj_set(cap, "__called", v_bool(0));
    Obj *ex = obj_new(OBJ_NATIVE);
    ex->native_id = B_PROMISE_CAP_FN;
    function_define_meta(ex, "", 2);
    ex->promise_owner = cap;
    ex->proto = vm->function_proto;
    Value argv[1] = { v_obj(ex) };
    Value rv = construct_value(vm, ctor, 1, argv, ctor);
    if (vm->throwing) return 0;
    if (!value_to_bool(obj_get(cap, "__called"))) {
        vm_throw_type(vm, "Promise constructor did not invoke its executor");
        return 0;
    }
    Value res = obj_get(cap, "__resolve"), rej = obj_get(cap, "__reject");
    if (!promise_then_callable(res) || !promise_then_callable(rej)) {
        vm_throw_type(vm, "Promise constructor did not provide callable resolve and reject functions");
        return 0;
    }
    if (rv.t != V_OBJ || !rv.u.o) {
        vm_throw_type(vm, "Promise constructor did not return an object");
        return 0;
    }
    *out_p = rv.u.o;
    if (out_res) *out_res = res;
    if (out_rej) *out_rej = rej;
    return 1;
}
static Obj *promise_attach_ex(VM *vm, Obj *p, Value onF, Value onR, int finally_mode) {
    Obj *result = NULL;
    Value cap_res = v_undef(), cap_rej = v_undef();
    int has_cap = 0;
    if (p && p->type == OBJ_PROMISE && p->promise_data) {
        Value ctor = v_undef();
        if (!promise_species_ctor(vm, p, &ctor)) return promise_new(vm);
        if (promise_is_default_ctor(vm, ctor)) {
            result = promise_new(vm);
        } else {
            Value res = v_undef(), rej = v_undef();
            if (!promise_capability_new(vm, ctor, &result, &res, &rej)) return promise_new(vm);
            cap_res = res; cap_rej = rej; has_cap = 1;
        }
    } else {
        result = promise_new(vm);
        if (p && p->proto) result->proto = p->proto;
    }
    if (!p || p->type != OBJ_PROMISE || !p->promise_data) return result;
    PromiseData *d = p->promise_data;
    PromiseHandler *h = xmalloc(sizeof(PromiseHandler));
    memset(h, 0, sizeof(*h));
    h->onFulfilled = onF; h->onRejected = onR; h->result = result; h->finally_mode = finally_mode; h->next = NULL;
    if (has_cap) { h->cap_resolve = cap_res; h->cap_reject = cap_rej; }
    if (d->state == 0) {
        PromiseHandler **tail = &d->handlers;
        while (*tail) tail = &(*tail)->next;
        *tail = h;
    } else {
        microtask_push(vm, p, onF, onR, result, d->state, d->value, finally_mode);
        if (has_cap) {
            Microtask *mt = &vm->microtasks[vm->microtask_count - 1];
            mt->cap_resolve = cap_res; mt->cap_reject = cap_rej;
        }
        free(h);
    }
    return result;
}
static Obj *promise_attach(VM *vm, Obj *p, Value onF, Value onR) {
    return promise_attach_ex(vm, p, onF, onR, 0);
}
static int promise_resolve_ctor_value(VM *vm, Value ctor, Value v, Value *out) {
    if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_PROMISE) {
        Value cv = get_property(vm, v, "constructor");
        if (vm->throwing) return 0;
        if (ctor.t == V_OBJ && ctor.u.o && cv.t == V_OBJ && cv.u.o == ctor.u.o) {
            *out = v;
            return 1;
        }
    }
    if (promise_is_default_ctor(vm, ctor)) {
        Obj *p = promise_new(vm);
        promise_resolve_value(vm, p, v);
        if (vm->throwing) return 0;
        *out = v_obj(p);
        return 1;
    }
    Obj *p = NULL;
    Value res = v_undef(), rej = v_undef();
    if (!promise_capability_new(vm, ctor, &p, &res, &rej)) return 0;
    Value arg = v;
    call_value(vm, res, v_undef(), 1, &arg);
    if (vm->throwing) return 0;
    *out = v_obj(p);
    return 1;
}
static Obj *make_promise_finally_closure(VM *vm, Value onFinally, Value ctor, int reject) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = B_PROMISE_FINALLY_FN;
    function_define_meta(f, "", 1);
    f->promise_finally_cb = onFinally;
    f->promise_finally_ctor = ctor;
    f->promise_finally_reject = reject;
    f->proto = vm->function_proto;
    return f;
}
static Obj *make_promise_finally_thunk(VM *vm, Value v, int reject) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = B_PROMISE_FINALLY_THUNK_FN;
    function_define_meta(f, "", 0);
    f->promise_pass_value = v;
    f->promise_reject = reject;
    f->proto = vm->function_proto;
    return f;
}
static Value promise_finally_closure_call(VM *vm, Obj *fn, Value arg) {
    if (!fn) return v_undef();
    Value r = call_value(vm, fn->promise_finally_cb, v_undef(), 0, NULL);
    if (vm->throwing || vm_stopped(vm)) return v_undef();
    (void)r;
    Value temp = v_undef();
    if (!promise_resolve_ctor_value(vm, fn->promise_finally_ctor, r, &temp)) return v_undef();
    Value thenv = get_property(vm, temp, "then");
    if (vm->throwing) return v_undef();
    if (!promise_then_callable(thenv)) {
        vm_throw_type(vm, "Promise resolve result has no callable then method");
        return v_undef();
    }
    Value thunk = v_obj(make_promise_finally_thunk(vm, arg, fn->promise_finally_reject));
    return call_value(vm, thenv, temp, 1, &thunk);
}
static Value promise_invoke_then(VM *vm, Value promise, Value onF, Value onR) {
    Value thenv = get_property(vm, promise, "then");
    if (vm->throwing) return v_undef();
    if (!promise_then_callable(thenv)) {
        vm_throw_type(vm, "Promise then is not a function");
        return v_undef();
    }
    Value args[2] = { onF, onR };
    return call_value(vm, thenv, promise, 2, args);
}
static Value promise_finally_run(VM *vm, Obj *p, Value onFinally) {
    Value ctor = v_undef();
    if (!promise_species_ctor(vm, p, &ctor)) return v_undef();
    Value thenF = onFinally, catchF = onFinally;
    if (promise_then_callable(onFinally)) {
        thenF = v_obj(make_promise_finally_closure(vm, onFinally, ctor, 0));
        catchF = v_obj(make_promise_finally_closure(vm, onFinally, ctor, 1));
    }
    return promise_invoke_then(vm, v_obj(p), thenF, catchF);
}
static Obj *make_promise_pass_callback(VM *vm, Obj *result, Value cres, Value crej, int state, Value value, int reject) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = B_PROMISE_PASS_FN;
    f->name = xstrdup(reject ? "finallyReject" : "finallyContinue");
    f->promise_owner = result;
    f->promise_cap_resolve = cres;
    f->promise_cap_reject = crej;
    f->promise_reject = reject;
    f->promise_pass_state = state;
    f->promise_pass_value = value;
    f->proto = vm->function_proto;
    return f;
}
static void promise_finally_wait(VM *vm, Obj *result, Value cres, Value crej, Value r, int state, Value value) {
    Obj *wp = promise_new(vm);
    promise_resolve_value(vm, wp, r);
    if (vm->failed) return;
    Value onF = v_obj(make_promise_pass_callback(vm, result, cres, crej, state, value, 0));
    Value onR = v_obj(make_promise_pass_callback(vm, result, cres, crej, state, value, 1));
    PromiseData *d = wp->promise_data;
    if (d->state == 0) {
        PromiseHandler *h = xmalloc(sizeof(PromiseHandler));
        h->onFulfilled = onF; h->onRejected = onR; h->result = NULL; h->finally_mode = 0; h->next = NULL;
        PromiseHandler **tail = &d->handlers;
        while (*tail) tail = &(*tail)->next;
        *tail = h;
    } else {
        microtask_push(vm, wp, onF, onR, NULL, d->state, d->value, 0);
    }
}
static Obj *make_agg_callback(VM *vm, PromiseAgg *agg, int index, int reject, Obj *guard) {
    Obj *f = obj_new(OBJ_NATIVE);
    f->native_id = B_PROMISE_AGG_FN;
    function_define_meta(f, "", 1);
    f->agg = agg;
    f->agg_index = index;
    f->promise_reject = reject;
    f->promise_guard = guard;
    f->proto = vm->function_proto;
    return f;
}
static Value make_promise_aggregate_error(VM *vm, Obj *values) {
    Obj *err = obj_new(OBJ_ERROR);
    err->type = OBJ_ERROR;
    Obj *ep = xc_error_intrinsic_proto(vm, XE_IDX_AGGREGATEERROR);
    if (ep) err->proto = ep;
    obj_define_data(err, "message", v_str("All promises were rejected"), 1, 0, 1);
    Value errs = v_obj(values);
    obj_define_data(err, "errors", errs, 1, 0, 1);
    obj_set(err, "errors", errs);
    return v_obj(err);
}
static void promise_agg_settle(VM *vm, PromiseAgg *agg, int state, Value v) {
    promise_settle_with_cap(vm, agg->result, agg->cap_resolve, agg->cap_reject, state, v);
}
static void promise_agg_handle(VM *vm, Obj *f, Value v) {
    PromiseAgg *agg = f ? f->agg : NULL;
    if (!agg) return;
    int reject = f->promise_reject;
    int idx = f->agg_index;
    if (agg->kind == 0) { /* all */
        if (reject) { promise_agg_settle(vm, agg, 2, v); return; }
        if (f->promise_guard && !promise_guard_take(f->promise_guard)) return;
        if (idx >= 0 && idx < agg->values->len) agg->values->items[idx] = v;
        agg->remaining--;
        if (!agg->in_setup && agg->remaining <= 0) promise_agg_settle(vm, agg, 1, v_obj(agg->values));
    } else if (agg->kind == 1) { /* race */
        promise_agg_settle(vm, agg, reject ? 2 : 1, v);
    } else if (agg->kind == 2) { /* allSettled */
        if (f->promise_guard && !promise_guard_take(f->promise_guard)) return;
        Obj *entry = obj_new(OBJ_OBJECT);
        if (reject) { obj_set(entry, "status", v_str("rejected")); obj_set(entry, "reason", v); }
        else { obj_set(entry, "status", v_str("fulfilled")); obj_set(entry, "value", v); }
        if (idx >= 0 && idx < agg->values->len) agg->values->items[idx] = v_obj(entry);
        agg->remaining--;
        if (!agg->in_setup && agg->remaining <= 0) promise_agg_settle(vm, agg, 1, v_obj(agg->values));
    } else { /* any */
        if (!reject) { promise_agg_settle(vm, agg, 1, v); return; }
        if (f->promise_guard && !promise_guard_take(f->promise_guard)) return;
        if (idx >= 0 && idx < agg->values->len) agg->values->items[idx] = v;
        agg->remaining--;
        if (!agg->in_setup && agg->remaining <= 0) promise_agg_settle(vm, agg, 2, make_promise_aggregate_error(vm, agg->values));
    }
}
static Value promise_aggregate(VM *vm, int kind, Value input, Obj *pre_result, Value cap_resolve, Value cap_reject, Value ctor, Value resolve_method, int custom) {
    Obj *result = pre_result ? pre_result : promise_new(vm);
    PromiseAgg *agg = xmalloc(sizeof(PromiseAgg));
    memset(agg, 0, sizeof(*agg));
    agg->kind = kind; agg->result = result;
    agg->cap_resolve = cap_resolve; agg->cap_reject = cap_reject;
    result->agg = agg; result->agg_owner = 1;
    Obj *values = obj_new(OBJ_ARRAY);
    agg->values = values;
    int total = 0;
    agg->in_setup = 1;
    if (input.t == V_UNDEF || input.t == V_NULL || vm_stopped(vm)) {
        if (!vm_stopped(vm)) {
            vm_throw_type(vm, "Promise combinator input is not iterable");
            Value ex = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
            agg->done = 1; promise_agg_settle(vm, agg, 2, ex);
        }
        agg->in_setup = 0;
        return v_obj(result);
    }
    Value itf = get_property(vm, input, "Symbol.\037iterator");
    Value it = v_undef(), nextf = v_undef();
    if (!vm->throwing) {
        if (!promise_then_callable(itf)) vm_throw_type(vm, "Promise combinator input is not iterable");
        else {
            it = call_value(vm, itf, input, 0, NULL);
            if (!vm->throwing && it.t != V_OBJ) vm_throw_type(vm, "iterator must be an object");
        }
    }
    if (custom && !vm->throwing && !promise_then_callable(resolve_method)) {
        vm_throw_type(vm, "Promise resolve is not a function");
    }
    if (!vm->throwing && it.t == V_OBJ) {
        nextf = get_property(vm, it, "next");
        if (!vm->throwing && !promise_then_callable(nextf)) vm_throw_type(vm, "iterator next is not a function");
    }
    for (int guard = 0; !vm->throwing && !vm_stopped(vm) && guard < 1000000; guard++) {
        Value step = call_value(vm, nextf, it, 0, NULL);
        if (vm->throwing) break;
        if (step.t != V_OBJ) { vm_throw_type(vm, "iterator result is not an object"); break; }
        Value donev = get_property(vm, step, "done");
        if (vm->throwing) break;
        if (value_to_bool(donev)) { total = total; break; }
        Value item = get_property(vm, step, "value");
        if (vm->throwing) break;
        array_push_raw(values, v_undef());
        int idx = total;
        Obj *eg = NULL;
        if (kind == 0 || kind == 2 || kind == 3) {
            eg = obj_new(OBJ_OBJECT);
            obj_set(eg, "__pt_done", v_bool(0));
        }
        Value onF = v_obj(make_agg_callback(vm, agg, idx, 0, eg));
        Value onR = v_obj(make_agg_callback(vm, agg, idx, 1, eg));
        agg->remaining++;
        if (custom) {
            Value np = call_value(vm, resolve_method, ctor, 1, &item);
            if (vm->throwing) break;
            Value thenv = get_property(vm, np, "then");
            if (vm->throwing) break;
            if (!promise_then_callable(thenv)) {
                vm_throw_type(vm, "Promise resolve result has no callable then method");
                break;
            }
            Value targs[2] = { onF, onR };
            call_value(vm, thenv, np, 2, targs);
            if (vm->throwing) break;
        } else {
            Obj *itemp = NULL;
            if (item.t == V_OBJ && item.u.o && item.u.o->type == OBJ_PROMISE && item.u.o->promise_data) itemp = item.u.o;
            else {
                itemp = promise_new(vm);
                promise_resolve_value(vm, itemp, item);
                if (vm_stopped(vm)) break;
            }
            PromiseData *d = itemp->promise_data;
            if (d->state == 0) {
                PromiseHandler *h = xmalloc(sizeof(PromiseHandler));
                memset(h, 0, sizeof(*h));
                h->onFulfilled = onF; h->onRejected = onR;
                PromiseHandler **tail = &d->handlers;
                while (*tail) tail = &(*tail)->next;
                *tail = h;
            } else {
                microtask_push(vm, itemp, onF, onR, NULL, d->state, d->value, 0);
            }
        }
        total++;
    }
    if (vm->throwing) {
        Value ex = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
        if (!agg->done) { agg->done = 1; promise_agg_settle(vm, agg, 2, ex); }
    } else if (!agg->done && !vm_stopped(vm) && total >= 1000000) {
        vm_throw_type(vm, "iterator did not terminate");
        Value ex = vm->thrown; vm->throwing = 0; vm->thrown = v_undef();
        agg->done = 1; promise_agg_settle(vm, agg, 2, ex);
    }
    agg->in_setup = 0;
    if (total == 0) {
        if (kind == 0 || kind == 2) promise_agg_settle(vm, agg, 1, v_obj(values));
        else if (kind == 3) promise_agg_settle(vm, agg, 2, make_promise_aggregate_error(vm, values));
    } else if ((kind == 0 || kind == 2 || kind == 3) && agg->remaining <= 0) {
        if (kind == 0 || kind == 2) promise_agg_settle(vm, agg, 1, v_obj(values));
        else promise_agg_settle(vm, agg, 2, make_promise_aggregate_error(vm, values));
    }
    return v_obj(result);
}

static void finalization_drain(VM *vm) {
    while (vm->fin_cleanups && !vm->failed) {
        FinCleanup *c = vm->fin_cleanups;
        vm->fin_cleanups = c->next;
        if (!vm->fin_cleanups) vm->fin_cleanups_tail = NULL;
        Value cb = c->callback;
        Value held = c->held;
        free(c);
        call_value(vm, cb, v_undef(), 1, &held);
        if (vm->throwing) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
}

static void promise_drain(VM *vm) {
    for (;;) {
        if (vm->fin_cleanups) {
            finalization_drain(vm);
            if (vm->failed) break;
        }
        while (vm->microtask_count > 0 && !vm->failed) {
            Microtask m = vm->microtasks[0];
            if (--vm->microtask_count > 0)
                memmove(vm->microtasks, vm->microtasks + 1, sizeof(Microtask) * (size_t)vm->microtask_count);
            if (m.kind == 1) {
                Obj *tp = m.promise;
                if (tp && tp->type == OBJ_PROMISE && tp->promise_data && tp->promise_data->state == 0) {
                    Obj *guard = promise_guard_new(vm, tp);
                    Value args[2] = {
                        v_obj(make_promise_callback_guard(vm, tp, 0, guard)),
                        v_obj(make_promise_callback_guard(vm, tp, 1, guard))
                    };
                    call_value(vm, m.then_fn, m.thenable, 2, args);
                    if (vm->throwing) {
                        Value ex = vm->thrown;
                        vm->throwing = 0; vm->thrown = v_undef();
                        if (promise_guard_take(guard) && tp->promise_data->state == 0)
                            promise_settle(vm, tp, 2, ex);
                    }
                }
                if (vm->failed) break;
                continue;
            }
            int state = m.state;
            Value value = m.value;
            Value cb = state == 1 ? m.onFulfilled : m.onRejected;
            Obj *result = m.result;
            Value cres = m.cap_resolve, crej = m.cap_reject;
            int has_cap = promise_then_callable(cres) || promise_then_callable(crej);
            int handled = 0;
            if (m.finally_mode) {
                if (promise_then_callable(cb)) {
                    handled = 1;
                    Value r = call_value(vm, cb, v_undef(), 0, NULL);
                    if (vm->throwing) {
                        Value ex = vm->thrown;
                        vm->throwing = 0; vm->thrown = v_undef();
                        if (result || has_cap) promise_settle_with_cap(vm, result, cres, crej, 2, ex);
                    } else if (!vm->failed && (result || has_cap)) {
                        promise_finally_wait(vm, result, cres, crej, r, state, value);
                    }
                }
            } else if (promise_then_callable(cb)) {
                handled = 1;
                Value arg = value;
                Value r = call_value(vm, cb, v_undef(), 1, &arg);
                if (vm->throwing) {
                    Value ex = vm->thrown;
                    vm->throwing = 0; vm->thrown = v_undef();
                    if (result || has_cap) promise_settle_with_cap(vm, result, cres, crej, 2, ex);
                } else if (!vm->failed) {
                    if (has_cap) promise_settle_with_cap(vm, result, cres, crej, 1, r);
                    else if (result) promise_adopt(vm, result, r);
                }
            }
            if (!handled && (result || has_cap)) {
                if (has_cap) promise_settle_with_cap(vm, result, cres, crej, state, value);
                else if (result) promise_settle(vm, result, state, value);
            }
            if (vm->failed) break;
        }
        if (vm->failed) break;
        if (vm->fin_cleanups) continue;
        if (vm->microtask_count == 0) break;
    }
}

static int cjsc_wait_any_open(VM *vm);
static int cjsc_wait_once(VM *vm);
static void await_pump(VM *vm, PromiseData *pd) {
    int guard = 0;
    promise_drain(vm);
    while (pd && pd->state == 0 && !vm->failed && !vm->throwing && guard++ < 200000) {
        if (vm->task_count == 0) {
            if (!cjsc_wait_any_open(vm)) break;
            cjsc_wait_once(vm);
            promise_drain(vm);
            if (pd->state != 0 && vm->task_count == 0) break;
            continue;
        }
        Task t = vm->tasks[0];
        if (vm->task_count > 1) memmove(vm->tasks, vm->tasks + 1, sizeof(Task) * (size_t)(vm->task_count - 1));
        vm->task_count--;
        if (promise_then_callable(t.fn))
            call_value(vm, t.fn, v_undef(), t.argc, t.argv);
        promise_drain(vm);
        if (t.repeat && !vm->failed && vm->task_count < 2000) {
            if (vm->task_count == vm->task_cap) { vm->task_cap = vm->task_cap ? vm->task_cap * 2 : 8; vm->tasks = xrealloc(vm->tasks, sizeof(Task) * (size_t)vm->task_cap); }
            Task copy = t; copy.argv = t.argc ? xmalloc(sizeof(Value) * (size_t)t.argc) : NULL;
            for (int i = 0; i < t.argc; i++) copy.argv[i] = t.argv[i];
            vm->tasks[vm->task_count++] = copy;
        }
        free(t.argv);
    }
    promise_drain(vm);
}
