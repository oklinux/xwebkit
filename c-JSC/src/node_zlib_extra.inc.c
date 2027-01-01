/* c-JSC node:zlib extra APIs: full Node export surface, Brotli/Zstd,
 * Deflate/Inflate/Gzip/... stream classes and shared Zlib prototypes.
 * Pure C99; integrated with native modes 15600-15699. */

static Obj *mzx_transform_proto = NULL;
static Obj *mzx_zlibbase_proto = NULL;
static Obj *mzx_zlib_proto = NULL;
static Value mzx_ctors[12];
static Obj *mzx_protos[12];
static int mzx_inited = 0;

static const char *mzx_class_names[] = {
    "Deflate", "Inflate", "Gzip", "Gunzip", "DeflateRaw", "InflateRaw",
    "Unzip", "BrotliCompress", "BrotliDecompress", "ZstdCompress", "ZstdDecompress"
};
static const char *mzx_create_names[] = {
    "createDeflate", "createInflate", "createGzip", "createGunzip",
    "createDeflateRaw", "createInflateRaw", "createUnzip",
    "createBrotliCompress", "createBrotliDecompress",
    "createZstdCompress", "createZstdDecompress"
};

static void mzx_gc_mark(void) {
    if (mzx_transform_proto) gc_mark_obj(mzx_transform_proto);
    if (mzx_zlibbase_proto) gc_mark_obj(mzx_zlibbase_proto);
    if (mzx_zlib_proto) gc_mark_obj(mzx_zlib_proto);
    for (int i = 0; i < 12; i++) {
        if (mzx_protos[i]) gc_mark_obj(mzx_protos[i]);
        if (mzx_ctors[i].t == V_OBJ && mzx_ctors[i].u.o) gc_mark_obj(mzx_ctors[i].u.o);
    }
}

static Value mzx_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)thisv; (void)fn;
    if (mode >= 15600 && mode < 15601) {
        int idx = -1;
        for (int i = 0; mzx_class_names[i]; i++) if (!strcmp(name, mzx_class_names[i])) { idx = i; break; }
        if (idx < 0) return v_undef();
        Value res = zlib_create_stream(vm, argc, argv, mzx_create_names[idx]);
        if (res.t == V_OBJ && res.u.o && mzx_protos[idx]) res.u.o->proto = mzx_protos[idx];
        return res;
    }
    if (mode == 15601) return v_undef(); /* params */
    if (mode == 15602) return thisv; /* reset */
    if (mode == 15603) { /* flush(mode?, cb?) */
        Value cb = v_undef();
        for (int i = argc - 1; i >= 0; i--) if (value_is_callable_value(argv[i])) { cb = argv[i]; break; }
        Value fl = get_property(vm, thisv, "_flush");
        if (value_is_callable_value(fl)) {
            Value a[1]; a[0] = cb;
            int n = value_is_callable_value(cb) ? 1 : 0;
            if (n) return call_value(vm, fl, thisv, 1, a);
            return call_value(vm, fl, thisv, 0, NULL);
        }
        if (value_is_callable_value(cb)) return call_value(vm, cb, v_undef(), 0, NULL);
        return v_undef();
    }
    if (mode == 15604) { /* close */
        Value dv = get_property(vm, thisv, "destroy");
        if (value_is_callable_value(dv)) return call_value(vm, dv, thisv, 0, NULL);
        return v_undef();
    }
    if (mode == 15605) { /* _destroy(err, cb) */
        Value cb = argc > 1 ? argv[1] : v_undef();
        if (value_is_callable_value(cb)) {
            Value a[1];
            a[0] = (argc > 0) ? argv[0] : v_null();
            return call_value(vm, cb, v_undef(), 1, a);
        }
        return v_undef();
    }
    if (mode == 15606) { /* _final(cb) */
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (value_is_callable_value(cb)) return call_value(vm, cb, v_undef(), 0, NULL);
        return v_undef();
    }
    if (mode == 15607) { /* _transform -> delegate installed own helper if any */
        Value tr = get_property(vm, thisv, "\001_z_tr");
        if (value_is_callable_value(tr)) return call_value(vm, tr, thisv, argc, argv);
        Value cb = argc > 2 ? argv[2] : v_undef();
        if (value_is_callable_value(cb)) return call_value(vm, cb, v_undef(), 0, NULL);
        return v_undef();
    }
    if (mode == 15608) { /* _processChunk: return argument as-is / callback */
        if (argc > 1 && value_is_callable_value(argv[1])) {
            Value a[2]; a[0] = v_null(); a[1] = argv[0];
            return call_value(vm, argv[1], v_undef(), 2, a);
        }
        return argc > 0 ? argv[0] : v_undef();
    }
    if (mode == 15609) return v_bool(0); /* _closed */
    if (mode == 15610) return v_num(0); /* bytesRead */
    if (mode == 15611) { /* _flush(cb) -> zlib installed flush helper */
        Value fl = get_property(vm, thisv, "\001_z_fl");
        if (value_is_callable_value(fl)) return call_value(vm, fl, thisv, argc, argv);
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (value_is_callable_value(cb)) return call_value(vm, cb, v_undef(), 0, NULL);
        return v_undef();
    }
    if (mode == 15612 || mode == 15613) return v_undef();
    return v_undef();
}

static Obj *mzx_get_transform_proto(VM *vm) {
    if (mzx_transform_proto) return mzx_transform_proto;
    Value sv = mod_node_builtin_exports(vm, "stream");
    Value tv = get_property(vm, sv, "Transform");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); tv = v_undef(); }
    Value pv = (tv.t == V_OBJ && tv.u.o) ? get_property(vm, tv, "prototype") : v_undef();
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); pv = v_undef(); }
    Obj *tp = (pv.t == V_OBJ && pv.u.o) ? pv.u.o : vm->object_proto;
    mzx_transform_proto = tp;
    return tp;
}

/* Builds the Node v22 shaped zlib module: 47 enumerable exports, constants/codes,
 * plus all zlib numeric constants as non-enumerable read-only module properties. */
static Obj *mzx_build_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    if (vm->object_proto) m->proto = vm->object_proto;
    Obj *tp = mzx_get_transform_proto(vm);
    /* Shared internal prototype chain: class.prototype -> Zlib.prototype -> ZlibBase.prototype -> Transform.prototype */
    if (!mzx_zlibbase_proto) {
        Obj *zbb = obj_new(OBJ_OBJECT); zbb->proto = tp;
        obj_set(zbb, "constructor", v_undef());
        Value c0 = modx_fn(vm, "ZlibBase", 15612, v_undef());
        obj_set(zbb, "constructor", c0);
        function_define_meta(c0.t == V_OBJ ? c0.u.o : NULL, "ZlibBase", 0);
        obj_define_accessor(zbb, "_closed", modn_new_fn("get _closed", 15609), v_undef());
        obj_define_accessor(zbb, "bytesRead", modn_new_fn("get bytesRead", 15610), v_undef());
        obj_set(zbb, "reset", modn_new_fn("reset", 15602));
        obj_set(zbb, "_flush", modn_new_fn("_flush", 15611));
        obj_set(zbb, "_final", modn_new_fn("_final", 15606));
        obj_set(zbb, "flush", modn_new_fn("flush", 15603));
        obj_set(zbb, "close", modn_new_fn("close", 15604));
        obj_set(zbb, "_destroy", modn_new_fn("_destroy", 15605));
        obj_set(zbb, "_transform", modn_new_fn("_transform", 15607));
        obj_set(zbb, "_processChunk", modn_new_fn("_processChunk", 15608));
        mzx_zlibbase_proto = zbb;
    }
    if (!mzx_zlib_proto) {
        Obj *zp = obj_new(OBJ_OBJECT); zp->proto = mzx_zlibbase_proto;
        Value c1 = modx_fn(vm, "Zlib", 15613, v_undef());
        obj_set(zp, "constructor", c1);
        function_define_meta(c1.t == V_OBJ ? c1.u.o : NULL, "Zlib", 0);
        obj_set(zp, "params", modn_new_fn("params", 15601));
        mzx_zlib_proto = zp;
    }
    if (!mzx_inited) {
        for (int i = 0; mzx_class_names[i]; i++) {
            Obj *cp = obj_new(OBJ_OBJECT); cp->proto = mzx_zlib_proto;
            Value ctor = modx_fn(vm, mzx_class_names[i], 15600, v_undef());
            function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, mzx_class_names[i], 1);
            if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(cp));
            obj_set(cp, "constructor", ctor);
            mzx_ctors[i] = ctor;
            mzx_protos[i] = cp;
        }
        mzx_inited = 1;
    }
    /* Build constants/codes objects with full Node v22 tables. */
    Obj *ctab = nconst_rows_obj(vm, nconst_zlib_rows);
    Obj *codetab = nconst_rows_obj(vm, nconst_zcodes_rows);

    /* Enumerable export order aligned with Node v22 zlib. */
    struct { const char *key; int kind; int idx; } exp[] = {
        {"crc32", 3, 0},
        {"Deflate", 0, 0}, {"Inflate", 0, 1}, {"Gzip", 0, 2}, {"Gunzip", 0, 3},
        {"DeflateRaw", 0, 4}, {"InflateRaw", 0, 5}, {"Unzip", 0, 6},
        {"BrotliCompress", 0, 7}, {"BrotliDecompress", 0, 8},
        {"ZstdCompress", 0, 9}, {"ZstdDecompress", 0, 10},
        {"deflate", 2, 1}, {"deflateSync", 1, 1}, {"gzip", 2, 2}, {"gzipSync", 1, 2},
        {"deflateRaw", 2, 3}, {"deflateRawSync", 1, 3}, {"unzip", 2, 4}, {"unzipSync", 1, 4},
        {"inflate", 2, 5}, {"inflateSync", 1, 5}, {"gunzip", 2, 6}, {"gunzipSync", 1, 6},
        {"inflateRaw", 2, 7}, {"inflateRawSync", 1, 7},
        {"brotliCompress", 2, 8}, {"brotliCompressSync", 1, 8},
        {"brotliDecompress", 2, 9}, {"brotliDecompressSync", 1, 9},
        {"zstdCompress", 2, 10}, {"zstdCompressSync", 1, 10},
        {"zstdDecompress", 2, 11}, {"zstdDecompressSync", 1, 11},
        {"createDeflate", 4, 0}, {"createInflate", 4, 1}, {"createDeflateRaw", 4, 2},
        {"createInflateRaw", 4, 3}, {"createGzip", 4, 4}, {"createGunzip", 4, 5},
        {"createUnzip", 4, 6}, {"createBrotliCompress", 4, 7},
        {"createBrotliDecompress", 4, 8}, {"createZstdCompress", 4, 9},
        {"createZstdDecompress", 4, 10},
        {NULL, 0, 0}
    };
    for (int i = 0; exp[i].key; i++) {
        if (exp[i].kind == 0) {
            Obj *p = mzx_protos[exp[i].idx];
            Value cv = get_property(vm, v_obj(p), "constructor");
            obj_set(m, exp[i].key, cv);
        } else if (exp[i].kind == 1) {
            Value f = modn_new_fn(exp[i].key, 9000);
            obj_set(m, exp[i].key, f);
        } else if (exp[i].kind == 2) {
            Value f = modn_new_fn(exp[i].key, 9001);
            obj_set(m, exp[i].key, f);
        } else if (exp[i].kind == 3) {
            Value f = modn_new_fn("crc32", 9003);
            obj_set(m, "crc32", f);
        } else if (exp[i].kind == 4) {
            Value f = modn_new_fn(exp[i].key, 9002);
            obj_set(m, exp[i].key, f);
        }
    }
    obj_set(m, "constants", v_obj(ctab));
    obj_set(m, "codes", v_obj(codetab));
    /* Expose zlib constants on module as non-enumerable immutable properties. */
    for (int i = 0; nconst_zlib_rows[i].name; i++) {
        const NConstRow *r = &nconst_zlib_rows[i];
        Value v = r->sval ? v_str(r->sval) : v_num(r->val);
        obj_set(m, r->name, v);
        Prop *pr = obj_find_prop(m, r->name);
        if (pr) { pr->enumerable = 0; pr->writable = 0; pr->configurable = 0; }
    }
    return m;
}
