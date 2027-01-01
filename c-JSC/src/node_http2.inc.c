/* c-JSC Node http2 compatibility module (pure C99).
 * Provides Node's http2 API (Http2Server, Http2Session/ClientHttp2Session,
 * Http2Stream, Http2ServerRequest/Response, settings packing, constants) on
 * top of the in-process http/net implementation. */
static Value mht2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn);
static Obj *mht2_server_proto(VM *vm);
static Obj *mht2_stream_proto(VM *vm);
static Obj *mht2_req_proto(VM *vm);
static Obj *mht2_res_proto(VM *vm);
static Obj *mht2_session_proto(VM *vm);
static Obj *mht2_proto_from_mod_ev(VM *vm);

static char *mht2_str(VM *vm, Value v) {
    if (v.t == V_STR && v.u.s) return xstrdup(v.u.s);
    Value s = value_to_string(vm, v);
    if (vm_stopped(vm)) return xstrdup("");
    char *r = value_to_cstring(vm, s);
    return r ? r : xstrdup("");
}
static int mht2_is_obj(Value v) { return v.t == V_OBJ && v.u.o && !value_is_callable_value(v); }
static Obj *mht2_nullobj(void) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1; return o;
}
static void mht2_def(Obj *proto, const char *name) {
    modn_def(proto, name, 14901);
    Prop *p = obj_find_prop(proto, name);
    if (p) p->enumerable = 0;
}
static void mht2_emit(VM *vm, Value self, const char *ev, int argc, Value *argv) {
    net_emit(vm, self, ev, argc, argv);
}
static void mht2_add_listener(VM *vm, Value self, const char *ev, Value fn) {
    Value a[2] = { v_str(ev), fn };
    modn_events_method(vm, self, 2, a, 4001, "on");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
}
static Value mht2_task_fn(VM *vm, const char *name, double mode, Value data) {
    return modx_fn(vm, name, mode, data);
}
static void mht2_task(VM *vm, const char *name, double mode, Value data) {
    task_push_fn(vm, mht2_task_fn(vm, name, mode, data), 0, NULL);
}
static Obj *mht2_ctor(const char *name, double mode, Obj *proto) {
    Value fv = modn_new_fn(name, mode);
    Obj *f = fv.t == V_OBJ ? fv.u.o : NULL;
    if (!f || !proto) return f;
    obj_set(f, "prototype", v_obj(proto));
    Prop *pp = obj_find_prop(f, "prototype");
    if (pp) { pp->enumerable = 0; pp->writable = 0; }
    obj_set(proto, "constructor", v_obj(f));
    Prop *cp = obj_find_prop(proto, "constructor");
    if (cp) cp->enumerable = 0;
    return f;
}
static Value mht2_ctor_val(double mode, Obj *proto, const char *name) {
    if (proto) {
        Prop *cp = obj_find_prop(proto, "constructor");
        if (cp && value_is_callable_value(cp->val)) return cp->val;
    }
    return v_obj(mht2_ctor(name, mode, proto));
}
static Value mht2_state(VM *vm, Value v) {
    if (v.t == V_OBJ && v.u.o) return v.u.o->helper_items;
    return v_undef();
}
static Value mht2_get(VM *vm, Value o, const char *k) {
    Value v = get_property(vm, o, k);
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
    return v;
}
static void mht2_emit_ee_init(VM *vm, Obj *o) {
    obj_set(o, "_events", v_obj(mht2_nullobj()));
    obj_set(o, "_eventsCount", v_num(0));
}
static Value mht2_event_forward(VM *vm, const char *ev, int mode, Value target) {
    return mht2_task_fn(vm, ev, (double)mode, target);
}

/* ---------- constants ---------- */
static Value mht2_make_constants(VM *vm) {
    Obj *c = mht2_nullobj();
    obj_set(c, "NGHTTP2_ERR_FRAME_SIZE_ERROR", v_num(-522));
    obj_set(c, "NGHTTP2_SESSION_SERVER", v_num(0));
    obj_set(c, "NGHTTP2_SESSION_CLIENT", v_num(1));
    obj_set(c, "NGHTTP2_STREAM_STATE_IDLE", v_num(1));
    obj_set(c, "NGHTTP2_STREAM_STATE_OPEN", v_num(2));
    obj_set(c, "NGHTTP2_STREAM_STATE_RESERVED_LOCAL", v_num(3));
    obj_set(c, "NGHTTP2_STREAM_STATE_RESERVED_REMOTE", v_num(4));
    obj_set(c, "NGHTTP2_STREAM_STATE_HALF_CLOSED_LOCAL", v_num(5));
    obj_set(c, "NGHTTP2_STREAM_STATE_HALF_CLOSED_REMOTE", v_num(6));
    obj_set(c, "NGHTTP2_STREAM_STATE_CLOSED", v_num(7));
    obj_set(c, "NGHTTP2_FLAG_NONE", v_num(0));
    obj_set(c, "NGHTTP2_FLAG_END_STREAM", v_num(1));
    obj_set(c, "NGHTTP2_FLAG_END_HEADERS", v_num(4));
    obj_set(c, "NGHTTP2_FLAG_ACK", v_num(1));
    obj_set(c, "NGHTTP2_FLAG_PADDED", v_num(8));
    obj_set(c, "NGHTTP2_FLAG_PRIORITY", v_num(32));
    obj_set(c, "DEFAULT_SETTINGS_HEADER_TABLE_SIZE", v_num(4096));
    obj_set(c, "DEFAULT_SETTINGS_ENABLE_PUSH", v_num(1));
    obj_set(c, "DEFAULT_SETTINGS_MAX_CONCURRENT_STREAMS", v_num(4294967295));
    obj_set(c, "DEFAULT_SETTINGS_INITIAL_WINDOW_SIZE", v_num(65535));
    obj_set(c, "DEFAULT_SETTINGS_MAX_FRAME_SIZE", v_num(16384));
    obj_set(c, "DEFAULT_SETTINGS_MAX_HEADER_LIST_SIZE", v_num(65535));
    obj_set(c, "DEFAULT_SETTINGS_ENABLE_CONNECT_PROTOCOL", v_num(0));
    obj_set(c, "MAX_MAX_FRAME_SIZE", v_num(16777215));
    obj_set(c, "MIN_MAX_FRAME_SIZE", v_num(16384));
    obj_set(c, "MAX_INITIAL_WINDOW_SIZE", v_num(2147483647));
    obj_set(c, "NGHTTP2_SETTINGS_HEADER_TABLE_SIZE", v_num(1));
    obj_set(c, "NGHTTP2_SETTINGS_ENABLE_PUSH", v_num(2));
    obj_set(c, "NGHTTP2_SETTINGS_MAX_CONCURRENT_STREAMS", v_num(3));
    obj_set(c, "NGHTTP2_SETTINGS_INITIAL_WINDOW_SIZE", v_num(4));
    obj_set(c, "NGHTTP2_SETTINGS_MAX_FRAME_SIZE", v_num(5));
    obj_set(c, "NGHTTP2_SETTINGS_MAX_HEADER_LIST_SIZE", v_num(6));
    obj_set(c, "NGHTTP2_SETTINGS_ENABLE_CONNECT_PROTOCOL", v_num(8));
    obj_set(c, "PADDING_STRATEGY_NONE", v_num(0));
    obj_set(c, "PADDING_STRATEGY_ALIGNED", v_num(1));
    obj_set(c, "PADDING_STRATEGY_MAX", v_num(2));
    obj_set(c, "PADDING_STRATEGY_CALLBACK", v_num(1));
    obj_set(c, "NGHTTP2_NO_ERROR", v_num(0));
    obj_set(c, "NGHTTP2_PROTOCOL_ERROR", v_num(1));
    obj_set(c, "NGHTTP2_INTERNAL_ERROR", v_num(2));
    obj_set(c, "NGHTTP2_FLOW_CONTROL_ERROR", v_num(3));
    obj_set(c, "NGHTTP2_SETTINGS_TIMEOUT", v_num(4));
    obj_set(c, "NGHTTP2_STREAM_CLOSED", v_num(5));
    obj_set(c, "NGHTTP2_FRAME_SIZE_ERROR", v_num(6));
    obj_set(c, "NGHTTP2_REFUSED_STREAM", v_num(7));
    obj_set(c, "NGHTTP2_CANCEL", v_num(8));
    obj_set(c, "NGHTTP2_COMPRESSION_ERROR", v_num(9));
    obj_set(c, "NGHTTP2_CONNECT_ERROR", v_num(10));
    obj_set(c, "NGHTTP2_ENHANCE_YOUR_CALM", v_num(11));
    obj_set(c, "NGHTTP2_INADEQUATE_SECURITY", v_num(12));
    obj_set(c, "NGHTTP2_HTTP_1_1_REQUIRED", v_num(13));
    obj_set(c, "NGHTTP2_DEFAULT_WEIGHT", v_num(16));
    obj_set(c, "HTTP2_HEADER_STATUS", v_str(":status"));
    obj_set(c, "HTTP2_HEADER_METHOD", v_str(":method"));
    obj_set(c, "HTTP2_HEADER_AUTHORITY", v_str(":authority"));
    obj_set(c, "HTTP2_HEADER_SCHEME", v_str(":scheme"));
    obj_set(c, "HTTP2_HEADER_PATH", v_str(":path"));
    obj_set(c, "HTTP2_HEADER_PROTOCOL", v_str(":protocol"));
    obj_set(c, "HTTP2_HEADER_ACCEPT_ENCODING", v_str("accept-encoding"));
    obj_set(c, "HTTP2_HEADER_ACCEPT_LANGUAGE", v_str("accept-language"));
    obj_set(c, "HTTP2_HEADER_ACCEPT_RANGES", v_str("accept-ranges"));
    obj_set(c, "HTTP2_HEADER_ACCEPT", v_str("accept"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_ALLOW_CREDENTIALS", v_str("access-control-allow-credentials"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_ALLOW_HEADERS", v_str("access-control-allow-headers"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_ALLOW_METHODS", v_str("access-control-allow-methods"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_ALLOW_ORIGIN", v_str("access-control-allow-origin"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_EXPOSE_HEADERS", v_str("access-control-expose-headers"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_REQUEST_HEADERS", v_str("access-control-request-headers"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_REQUEST_METHOD", v_str("access-control-request-method"));
    obj_set(c, "HTTP2_HEADER_AGE", v_str("age"));
    obj_set(c, "HTTP2_HEADER_AUTHORIZATION", v_str("authorization"));
    obj_set(c, "HTTP2_HEADER_CACHE_CONTROL", v_str("cache-control"));
    obj_set(c, "HTTP2_HEADER_CONNECTION", v_str("connection"));
    obj_set(c, "HTTP2_HEADER_CONTENT_DISPOSITION", v_str("content-disposition"));
    obj_set(c, "HTTP2_HEADER_CONTENT_ENCODING", v_str("content-encoding"));
    obj_set(c, "HTTP2_HEADER_CONTENT_LENGTH", v_str("content-length"));
    obj_set(c, "HTTP2_HEADER_CONTENT_TYPE", v_str("content-type"));
    obj_set(c, "HTTP2_HEADER_COOKIE", v_str("cookie"));
    obj_set(c, "HTTP2_HEADER_DATE", v_str("date"));
    obj_set(c, "HTTP2_HEADER_ETAG", v_str("etag"));
    obj_set(c, "HTTP2_HEADER_FORWARDED", v_str("forwarded"));
    obj_set(c, "HTTP2_HEADER_HOST", v_str("host"));
    obj_set(c, "HTTP2_HEADER_IF_MODIFIED_SINCE", v_str("if-modified-since"));
    obj_set(c, "HTTP2_HEADER_IF_NONE_MATCH", v_str("if-none-match"));
    obj_set(c, "HTTP2_HEADER_IF_RANGE", v_str("if-range"));
    obj_set(c, "HTTP2_HEADER_LAST_MODIFIED", v_str("last-modified"));
    obj_set(c, "HTTP2_HEADER_LINK", v_str("link"));
    obj_set(c, "HTTP2_HEADER_LOCATION", v_str("location"));
    obj_set(c, "HTTP2_HEADER_RANGE", v_str("range"));
    obj_set(c, "HTTP2_HEADER_REFERER", v_str("referer"));
    obj_set(c, "HTTP2_HEADER_SERVER", v_str("server"));
    obj_set(c, "HTTP2_HEADER_SET_COOKIE", v_str("set-cookie"));
    obj_set(c, "HTTP2_HEADER_STRICT_TRANSPORT_SECURITY", v_str("strict-transport-security"));
    obj_set(c, "HTTP2_HEADER_TRANSFER_ENCODING", v_str("transfer-encoding"));
    obj_set(c, "HTTP2_HEADER_TE", v_str("te"));
    obj_set(c, "HTTP2_HEADER_UPGRADE_INSECURE_REQUESTS", v_str("upgrade-insecure-requests"));
    obj_set(c, "HTTP2_HEADER_UPGRADE", v_str("upgrade"));
    obj_set(c, "HTTP2_HEADER_USER_AGENT", v_str("user-agent"));
    obj_set(c, "HTTP2_HEADER_VARY", v_str("vary"));
    obj_set(c, "HTTP2_HEADER_X_CONTENT_TYPE_OPTIONS", v_str("x-content-type-options"));
    obj_set(c, "HTTP2_HEADER_X_FRAME_OPTIONS", v_str("x-frame-options"));
    obj_set(c, "HTTP2_HEADER_KEEP_ALIVE", v_str("keep-alive"));
    obj_set(c, "HTTP2_HEADER_PROXY_CONNECTION", v_str("proxy-connection"));
    obj_set(c, "HTTP2_HEADER_X_XSS_PROTECTION", v_str("x-xss-protection"));
    obj_set(c, "HTTP2_HEADER_ALT_SVC", v_str("alt-svc"));
    obj_set(c, "HTTP2_HEADER_CONTENT_SECURITY_POLICY", v_str("content-security-policy"));
    obj_set(c, "HTTP2_HEADER_EARLY_DATA", v_str("early-data"));
    obj_set(c, "HTTP2_HEADER_EXPECT_CT", v_str("expect-ct"));
    obj_set(c, "HTTP2_HEADER_ORIGIN", v_str("origin"));
    obj_set(c, "HTTP2_HEADER_PURPOSE", v_str("purpose"));
    obj_set(c, "HTTP2_HEADER_TIMING_ALLOW_ORIGIN", v_str("timing-allow-origin"));
    obj_set(c, "HTTP2_HEADER_X_FORWARDED_FOR", v_str("x-forwarded-for"));
    obj_set(c, "HTTP2_HEADER_PRIORITY", v_str("priority"));
    obj_set(c, "HTTP2_HEADER_ACCEPT_CHARSET", v_str("accept-charset"));
    obj_set(c, "HTTP2_HEADER_ACCESS_CONTROL_MAX_AGE", v_str("access-control-max-age"));
    obj_set(c, "HTTP2_HEADER_ALLOW", v_str("allow"));
    obj_set(c, "HTTP2_HEADER_CONTENT_LANGUAGE", v_str("content-language"));
    obj_set(c, "HTTP2_HEADER_CONTENT_LOCATION", v_str("content-location"));
    obj_set(c, "HTTP2_HEADER_CONTENT_MD5", v_str("content-md5"));
    obj_set(c, "HTTP2_HEADER_CONTENT_RANGE", v_str("content-range"));
    obj_set(c, "HTTP2_HEADER_DNT", v_str("dnt"));
    obj_set(c, "HTTP2_HEADER_EXPECT", v_str("expect"));
    obj_set(c, "HTTP2_HEADER_EXPIRES", v_str("expires"));
    obj_set(c, "HTTP2_HEADER_FROM", v_str("from"));
    obj_set(c, "HTTP2_HEADER_IF_MATCH", v_str("if-match"));
    obj_set(c, "HTTP2_HEADER_IF_UNMODIFIED_SINCE", v_str("if-unmodified-since"));
    obj_set(c, "HTTP2_HEADER_MAX_FORWARDS", v_str("max-forwards"));
    obj_set(c, "HTTP2_HEADER_PREFER", v_str("prefer"));
    obj_set(c, "HTTP2_HEADER_PROXY_AUTHENTICATE", v_str("proxy-authenticate"));
    obj_set(c, "HTTP2_HEADER_PROXY_AUTHORIZATION", v_str("proxy-authorization"));
    obj_set(c, "HTTP2_HEADER_REFRESH", v_str("refresh"));
    obj_set(c, "HTTP2_HEADER_RETRY_AFTER", v_str("retry-after"));
    obj_set(c, "HTTP2_HEADER_TRAILER", v_str("trailer"));
    obj_set(c, "HTTP2_HEADER_TK", v_str("tk"));
    obj_set(c, "HTTP2_HEADER_VIA", v_str("via"));
    obj_set(c, "HTTP2_HEADER_WARNING", v_str("warning"));
    obj_set(c, "HTTP2_HEADER_WWW_AUTHENTICATE", v_str("www-authenticate"));
    obj_set(c, "HTTP2_HEADER_HTTP2_SETTINGS", v_str("http2-settings"));
    obj_set(c, "HTTP2_METHOD_ACL", v_str("ACL"));
    obj_set(c, "HTTP2_METHOD_BASELINE_CONTROL", v_str("BASELINE-CONTROL"));
    obj_set(c, "HTTP2_METHOD_BIND", v_str("BIND"));
    obj_set(c, "HTTP2_METHOD_CHECKIN", v_str("CHECKIN"));
    obj_set(c, "HTTP2_METHOD_CHECKOUT", v_str("CHECKOUT"));
    obj_set(c, "HTTP2_METHOD_CONNECT", v_str("CONNECT"));
    obj_set(c, "HTTP2_METHOD_COPY", v_str("COPY"));
    obj_set(c, "HTTP2_METHOD_DELETE", v_str("DELETE"));
    obj_set(c, "HTTP2_METHOD_GET", v_str("GET"));
    obj_set(c, "HTTP2_METHOD_HEAD", v_str("HEAD"));
    obj_set(c, "HTTP2_METHOD_LABEL", v_str("LABEL"));
    obj_set(c, "HTTP2_METHOD_LINK", v_str("LINK"));
    obj_set(c, "HTTP2_METHOD_LOCK", v_str("LOCK"));
    obj_set(c, "HTTP2_METHOD_MERGE", v_str("MERGE"));
    obj_set(c, "HTTP2_METHOD_MKACTIVITY", v_str("MKACTIVITY"));
    obj_set(c, "HTTP2_METHOD_MKCALENDAR", v_str("MKCALENDAR"));
    obj_set(c, "HTTP2_METHOD_MKCOL", v_str("MKCOL"));
    obj_set(c, "HTTP2_METHOD_MKREDIRECTREF", v_str("MKREDIRECTREF"));
    obj_set(c, "HTTP2_METHOD_MKWORKSPACE", v_str("MKWORKSPACE"));
    obj_set(c, "HTTP2_METHOD_MOVE", v_str("MOVE"));
    obj_set(c, "HTTP2_METHOD_OPTIONS", v_str("OPTIONS"));
    obj_set(c, "HTTP2_METHOD_ORDERPATCH", v_str("ORDERPATCH"));
    obj_set(c, "HTTP2_METHOD_PATCH", v_str("PATCH"));
    obj_set(c, "HTTP2_METHOD_POST", v_str("POST"));
    obj_set(c, "HTTP2_METHOD_PRI", v_str("PRI"));
    obj_set(c, "HTTP2_METHOD_PROPFIND", v_str("PROPFIND"));
    obj_set(c, "HTTP2_METHOD_PROPPATCH", v_str("PROPPATCH"));
    obj_set(c, "HTTP2_METHOD_PUT", v_str("PUT"));
    obj_set(c, "HTTP2_METHOD_REBIND", v_str("REBIND"));
    obj_set(c, "HTTP2_METHOD_REPORT", v_str("REPORT"));
    obj_set(c, "HTTP2_METHOD_SEARCH", v_str("SEARCH"));
    obj_set(c, "HTTP2_METHOD_TRACE", v_str("TRACE"));
    obj_set(c, "HTTP2_METHOD_UNBIND", v_str("UNBIND"));
    obj_set(c, "HTTP2_METHOD_UNCHECKOUT", v_str("UNCHECKOUT"));
    obj_set(c, "HTTP2_METHOD_UNLINK", v_str("UNLINK"));
    obj_set(c, "HTTP2_METHOD_UNLOCK", v_str("UNLOCK"));
    obj_set(c, "HTTP2_METHOD_UPDATE", v_str("UPDATE"));
    obj_set(c, "HTTP2_METHOD_UPDATEREDIRECTREF", v_str("UPDATEREDIRECTREF"));
    obj_set(c, "HTTP2_METHOD_VERSION_CONTROL", v_str("VERSION-CONTROL"));
    obj_set(c, "HTTP_STATUS_CONTINUE", v_num(100));
    obj_set(c, "HTTP_STATUS_SWITCHING_PROTOCOLS", v_num(101));
    obj_set(c, "HTTP_STATUS_PROCESSING", v_num(102));
    obj_set(c, "HTTP_STATUS_EARLY_HINTS", v_num(103));
    obj_set(c, "HTTP_STATUS_OK", v_num(200));
    obj_set(c, "HTTP_STATUS_CREATED", v_num(201));
    obj_set(c, "HTTP_STATUS_ACCEPTED", v_num(202));
    obj_set(c, "HTTP_STATUS_NON_AUTHORITATIVE_INFORMATION", v_num(203));
    obj_set(c, "HTTP_STATUS_NO_CONTENT", v_num(204));
    obj_set(c, "HTTP_STATUS_RESET_CONTENT", v_num(205));
    obj_set(c, "HTTP_STATUS_PARTIAL_CONTENT", v_num(206));
    obj_set(c, "HTTP_STATUS_MULTI_STATUS", v_num(207));
    obj_set(c, "HTTP_STATUS_ALREADY_REPORTED", v_num(208));
    obj_set(c, "HTTP_STATUS_IM_USED", v_num(226));
    obj_set(c, "HTTP_STATUS_MULTIPLE_CHOICES", v_num(300));
    obj_set(c, "HTTP_STATUS_MOVED_PERMANENTLY", v_num(301));
    obj_set(c, "HTTP_STATUS_FOUND", v_num(302));
    obj_set(c, "HTTP_STATUS_SEE_OTHER", v_num(303));
    obj_set(c, "HTTP_STATUS_NOT_MODIFIED", v_num(304));
    obj_set(c, "HTTP_STATUS_USE_PROXY", v_num(305));
    obj_set(c, "HTTP_STATUS_TEMPORARY_REDIRECT", v_num(307));
    obj_set(c, "HTTP_STATUS_PERMANENT_REDIRECT", v_num(308));
    obj_set(c, "HTTP_STATUS_BAD_REQUEST", v_num(400));
    obj_set(c, "HTTP_STATUS_UNAUTHORIZED", v_num(401));
    obj_set(c, "HTTP_STATUS_PAYMENT_REQUIRED", v_num(402));
    obj_set(c, "HTTP_STATUS_FORBIDDEN", v_num(403));
    obj_set(c, "HTTP_STATUS_NOT_FOUND", v_num(404));
    obj_set(c, "HTTP_STATUS_METHOD_NOT_ALLOWED", v_num(405));
    obj_set(c, "HTTP_STATUS_NOT_ACCEPTABLE", v_num(406));
    obj_set(c, "HTTP_STATUS_PROXY_AUTHENTICATION_REQUIRED", v_num(407));
    obj_set(c, "HTTP_STATUS_REQUEST_TIMEOUT", v_num(408));
    obj_set(c, "HTTP_STATUS_CONFLICT", v_num(409));
    obj_set(c, "HTTP_STATUS_GONE", v_num(410));
    obj_set(c, "HTTP_STATUS_LENGTH_REQUIRED", v_num(411));
    obj_set(c, "HTTP_STATUS_PRECONDITION_FAILED", v_num(412));
    obj_set(c, "HTTP_STATUS_PAYLOAD_TOO_LARGE", v_num(413));
    obj_set(c, "HTTP_STATUS_URI_TOO_LONG", v_num(414));
    obj_set(c, "HTTP_STATUS_UNSUPPORTED_MEDIA_TYPE", v_num(415));
    obj_set(c, "HTTP_STATUS_RANGE_NOT_SATISFIABLE", v_num(416));
    obj_set(c, "HTTP_STATUS_EXPECTATION_FAILED", v_num(417));
    obj_set(c, "HTTP_STATUS_TEAPOT", v_num(418));
    obj_set(c, "HTTP_STATUS_MISDIRECTED_REQUEST", v_num(421));
    obj_set(c, "HTTP_STATUS_UNPROCESSABLE_ENTITY", v_num(422));
    obj_set(c, "HTTP_STATUS_LOCKED", v_num(423));
    obj_set(c, "HTTP_STATUS_FAILED_DEPENDENCY", v_num(424));
    obj_set(c, "HTTP_STATUS_TOO_EARLY", v_num(425));
    obj_set(c, "HTTP_STATUS_UPGRADE_REQUIRED", v_num(426));
    obj_set(c, "HTTP_STATUS_PRECONDITION_REQUIRED", v_num(428));
    obj_set(c, "HTTP_STATUS_TOO_MANY_REQUESTS", v_num(429));
    obj_set(c, "HTTP_STATUS_REQUEST_HEADER_FIELDS_TOO_LARGE", v_num(431));
    obj_set(c, "HTTP_STATUS_UNAVAILABLE_FOR_LEGAL_REASONS", v_num(451));
    obj_set(c, "HTTP_STATUS_INTERNAL_SERVER_ERROR", v_num(500));
    obj_set(c, "HTTP_STATUS_NOT_IMPLEMENTED", v_num(501));
    obj_set(c, "HTTP_STATUS_BAD_GATEWAY", v_num(502));
    obj_set(c, "HTTP_STATUS_SERVICE_UNAVAILABLE", v_num(503));
    obj_set(c, "HTTP_STATUS_GATEWAY_TIMEOUT", v_num(504));
    obj_set(c, "HTTP_STATUS_HTTP_VERSION_NOT_SUPPORTED", v_num(505));
    obj_set(c, "HTTP_STATUS_VARIANT_ALSO_NEGOTIATES", v_num(506));
    obj_set(c, "HTTP_STATUS_INSUFFICIENT_STORAGE", v_num(507));
    obj_set(c, "HTTP_STATUS_LOOP_DETECTED", v_num(508));
    obj_set(c, "HTTP_STATUS_BANDWIDTH_LIMIT_EXCEEDED", v_num(509));
    obj_set(c, "HTTP_STATUS_NOT_EXTENDED", v_num(510));
    obj_set(c, "HTTP_STATUS_NETWORK_AUTHENTICATION_REQUIRED", v_num(511));
    return v_obj(c);
}

/* ---------- settings ---------- */
static Value mht2_default_settings(VM *vm) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "headerTableSize", v_num(4096));
    obj_set(o, "enablePush", v_bool(1));
    obj_set(o, "initialWindowSize", v_num(65535));
    obj_set(o, "maxFrameSize", v_num(16384));
    obj_set(o, "maxConcurrentStreams", v_num(4294967295.0));
    obj_set(o, "maxHeaderSize", v_num(65535));
    obj_set(o, "maxHeaderListSize", v_num(65535));
    obj_set(o, "enableConnectProtocol", v_bool(0));
    return v_obj(o);
}
static Value mht2_pack_settings(VM *vm, Value settings) {
    unsigned char out[6 * 8]; int n = 0;
    static const char *keys[] = {"headerTableSize","enablePush","maxConcurrentStreams","initialWindowSize",
        "maxFrameSize","maxHeaderListSize","enableConnectProtocol",NULL};
    static const int ids[] = {1,2,3,4,5,6,8};
    for (int i = 0; keys[i]; i++) {
        if (!mht2_is_obj(settings)) break;
        Value v = mht2_get(vm, settings, keys[i]);
        if (vm_stopped(vm)) break;
        if (v.t == V_UNDEF || v.t == V_NULL) continue;
        unsigned int val = 0;
        if (v.t == V_BOOL) val = v.u.b ? 1 : 0;
        else if (v.t == V_NUM && v.u.n >= 0) val = (unsigned int)v.u.n;
        else continue;
        int id = ids[i];
        out[n++] = (unsigned char)((id >> 8) & 0xff); out[n++] = (unsigned char)(id & 0xff);
        out[n++] = (unsigned char)((val >> 24) & 0xff); out[n++] = (unsigned char)((val >> 16) & 0xff);
        out[n++] = (unsigned char)((val >> 8) & 0xff); out[n++] = (unsigned char)(val & 0xff);
    }
    return http_buf_val(vm, (const char *)out, n);
}
static Value mht2_unpack_settings(VM *vm, Value buf) {
    unsigned char *p = NULL; int n = 0;
    if (!modb_get_ta_bytes(vm, buf, &p, &n)) {
        Value bv = modb_from_value(vm, buf, 0, NULL);
        if (!vm_stopped(vm) && bv.t == V_OBJ) modb_get_ta_bytes(vm, bv, &p, &n);
    }
    Obj *o = obj_new(OBJ_OBJECT);
    if (!p) return v_obj(o);
    for (int i = 0; i + 6 <= n; i += 6) {
        int id = ((int)p[i] << 8) | p[i + 1];
        unsigned int val = ((unsigned int)p[i + 2] << 24) | ((unsigned int)p[i + 3] << 16) | ((unsigned int)p[i + 4] << 8) | p[i + 5];
        const char *k = NULL;
        switch (id) {
            case 1: k = "headerTableSize"; obj_set(o, k, v_num((double)(long long)(int)val)); break;
            case 2: k = "enablePush"; obj_set(o, k, v_bool(val != 0)); break;
            case 3: k = "maxConcurrentStreams"; obj_set(o, k, v_num((double)val)); break;
            case 4: k = "initialWindowSize"; obj_set(o, k, v_num((double)val)); break;
            case 5: k = "maxFrameSize"; obj_set(o, k, v_num((double)val)); break;
            case 6: k = "maxHeaderSize"; obj_set(o, k, v_num((double)val)); obj_set(o, "maxHeaderListSize", v_num((double)val)); break;
            case 8: k = "enableConnectProtocol"; obj_set(o, k, v_bool(val != 0)); break;
            default: break;
        }
    }
    free(p);
    return v_obj(o);
}

/* ---------- header conversion ---------- */
static Value mht2_headers_from_raw(VM *vm, Value raw, Value method, Value urlv, Value authority) {
    Obj *h = mht2_nullobj();
    if (method.t == V_STR) obj_set(h, ":method", method);
    if (urlv.t == V_STR) obj_set(h, ":path", urlv);
    if (authority.t == V_STR) obj_set(h, ":authority", authority);
    obj_set(h, ":scheme", v_str("http"));
    if (raw.t == V_OBJ && raw.u.o) {
        for (Prop *p = raw.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001') continue;
            if (!strcasecmp(p->key, "host") || !strcasecmp(p->key, "connection") ||
                !strcasecmp(p->key, "keep-alive") || !strcasecmp(p->key, "transfer-encoding") ||
                !strcasecmp(p->key, "upgrade")) continue;
            Value vv = mht2_get(vm, raw, p->key);
            if (vm_stopped(vm)) break;
            obj_set(h, p->key, vv);
        }
    }
    return v_obj(h);
}
static Value mht2_headers_for_http(VM *vm, Value headers) {
    Obj *h = obj_new(OBJ_OBJECT);
    if (headers.t == V_OBJ && headers.u.o) {
        for (Prop *p = headers.u.o->props; p; p = p->next) {
            if (!p->key || p->key[0] == '\001' || p->key[0] == ':') continue;
            Value vv = mht2_get(vm, headers, p->key);
            if (vm_stopped(vm)) break;
            obj_set(h, p->key, vv);
        }
    }
    return v_obj(h);
}

/* ---------- Http2ServerRequest ---------- */
static Obj *mht2_req_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    mht2_ctor("Http2ServerRequest", 14905, proto);
    static const char *ms[] = {"aborted","complete","stream","headers","rawHeaders","trailers","rawTrailers",
        "httpVersionMajor","httpVersionMinor","httpVersion","socket","connection","_read","read","method",
        "authority","scheme","url","setTimeout",NULL};
    for (int i = 0; ms[i]; i++) mht2_def(proto, ms[i]);
    return proto;
}
static Value mht2_make_req(VM *vm, Value rawReq, Value stream) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mht2_req_proto(vm);
    mht2_emit_ee_init(vm, o);
    Obj *st = obj_new(OBJ_OBJECT); o->helper_items = v_obj(st);
    obj_set(st, "raw", rawReq); obj_set(st, "stream", stream);
    Value method = mht2_get(vm, rawReq, "method");
    Value urlv = mht2_get(vm, rawReq, "url");
    Value rawH = mht2_get(vm, rawReq, "headers");
    Value host = mht2_get(vm, rawH, "host");
    Value hdrs = mht2_headers_from_raw(vm, rawH, method, urlv, host);
    obj_set(st, "headers", hdrs);
    obj_set(o, "headers", hdrs);
    Value rawhdr = mht2_get(vm, rawReq, "rawHeaders");
    if (vm_stopped(vm)) rawhdr = v_obj(obj_new(OBJ_ARRAY));
    obj_set(o, "rawHeaders", rawhdr);
    obj_set(o, "httpVersionMajor", v_num(2)); obj_set(o, "httpVersionMinor", v_num(0));
    obj_set(o, "httpVersion", v_str("2.0"));
    obj_set(o, "complete", v_bool(0)); obj_set(o, "aborted", v_bool(0));
    obj_set(o, "method", method); obj_set(o, "url", urlv);
    obj_set(o, "authority", host); obj_set(o, "scheme", v_str("http"));
    obj_set(o, "trailers", v_obj(obj_new(OBJ_OBJECT))); obj_set(o, "rawTrailers", v_obj(obj_new(OBJ_ARRAY)));
    Value sock = mht2_get(vm, rawReq, "socket");
    obj_set(o, "socket", sock); obj_set(o, "connection", sock);
    obj_set(o, "stream", stream);
    return v_obj(o);
}

/* ---------- Http2ServerResponse ---------- */
static Obj *mht2_res_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    mht2_ctor("Http2ServerResponse", 14906, proto);
    static const char *ms[] = {"constructor","_header","writableEnded","finished","socket","connection","stream",
        "headersSent","sendDate","statusCode","writableCorked","writableHighWaterMark","writableFinished",
        "writableLength","setTrailer","addTrailers","getHeader","getHeaderNames","getHeaders","hasHeader",
        "removeHeader","setHeader","appendHeader","statusMessage","flushHeaders","writeHead","cork","uncork",
        "write","end","destroy","setTimeout","createPushResponse","writeContinue","writeEarlyHints",NULL};
    for (int i = 0; ms[i]; i++) if (strcmp(ms[i], "constructor")) mht2_def(proto, ms[i]);
    {
        Value g = modn_new_fn("statusCode", 14907);
        Value stf = modn_new_fn("statusCode", 14908);
        obj_define_accessor(proto, "statusCode", g, stf);
        Prop *sp = obj_find_prop(proto, "statusCode");
        if (sp) sp->enumerable = 0;
    }
    return proto;
}
static Value mht2_make_res(VM *vm, Value rawRes, Value rawReq, Value stream) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mht2_res_proto(vm);
    mht2_emit_ee_init(vm, o);
    Obj *st = obj_new(OBJ_OBJECT); o->helper_items = v_obj(st);
    obj_set(st, "raw", rawRes); obj_set(st, "req", rawReq); obj_set(st, "stream", stream);
    obj_set(st, "statusCode", v_num(200)); obj_set(st, "headersSent", v_bool(0));
    obj_set(st, "writableEnded", v_bool(0)); obj_set(st, "finished", v_bool(0));
    obj_set(st, "sendDate", v_bool(0));
    obj_set(o, "req", rawReq);
    obj_set(o, "stream", stream);
    obj_set(o, "writable", v_bool(1));
    obj_set(o, "statusMessage", v_undef());
    obj_set(o, "headersSent", v_bool(0)); obj_set(o, "writableEnded", v_bool(0));
    obj_set(o, "finished", v_bool(0)); obj_set(o, "sendDate", v_bool(0));
    obj_set(o, "writableCorked", v_num(0)); obj_set(o, "writableHighWaterMark", v_num(16384)); obj_set(o, "writableLength", v_num(0));
    return v_obj(o);
}

/* ---------- Http2Stream ---------- */
static Obj *mht2_stream_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    proto = obj_new(OBJ_OBJECT); proto->proto = http_ee_proto(vm);
    mht2_ctor("Http2Stream", 14904, proto);
    static const char *ms[] = {"pushAllowed","pushStream","respond","respondWithFD","respondWithFile","additionalHeaders",
        "bufferSize","endAfterHeaders","sentHeaders","sentTrailers","sentInfoHeaders","pending","id","session",
        "_onTimeout","headersSent","aborted","headRequest","rstCode","state","_write","_writev","_final","_read",
        "read","sendTrailers","closed","close","_destroy","priority","setTimeout","write","cork","uncork",
        "setDefaultEncoding","end","destroy","writable","writableHighWaterMark","writableObjectMode","writableBuffer",
        "writableLength","writableFinished","writableCorked","writableEnded","writableNeedDrain","destroyed",NULL};
    for (int i = 0; ms[i]; i++) mht2_def(proto, ms[i]);
    return proto;
}
static Value mht2_make_stream(VM *vm, Value session, int id, int is_server, Value rawReq, Value rawRes) {
    Obj *o = obj_new(OBJ_OBJECT); o->proto = mht2_stream_proto(vm);
    mht2_emit_ee_init(vm, o);
    Obj *st = obj_new(OBJ_OBJECT); o->helper_items = v_obj(st);
    obj_set(st, "id", v_num(id)); obj_set(st, "session", session);
    obj_set(st, "is_server", v_bool(is_server));
    obj_set(st, "headersSent", v_bool(0)); obj_set(st, "closed", v_bool(0));
    obj_set(st, "aborted", v_bool(0)); obj_set(st, "destroyed", v_bool(0));
    obj_set(st, "rstCode", v_num(0)); obj_set(st, "state", v_num(2));
    obj_set(st, "rawReq", rawReq); obj_set(st, "rawRes", rawRes);
    obj_set(st, "sentHeaders", v_undef()); obj_set(st, "pending", v_bool(0));
    obj_set(o, "id", v_num(id)); obj_set(o, "session", session);
    obj_set(o, "headersSent", v_bool(0)); obj_set(o, "aborted", v_bool(0));
    obj_set(o, "rstCode", v_num(0)); obj_set(o, "state", v_num(2));
    obj_set(o, "pending", v_bool(0)); obj_set(o, "closed", v_bool(0)); obj_set(o, "destroyed", v_bool(0));
    obj_set(o, "bufferSize", v_num(0)); obj_set(o, "endAfterHeaders", v_bool(0));
    obj_set(o, "sentHeaders", v_undef()); obj_set(o, "headRequest", v_bool(0));
    return v_obj(o);
}

/* ---------- state object helpers for server/client ---------- */
static Obj *mht2_make_state(VM *vm, Value raw) {
    Obj *st = obj_new(OBJ_OBJECT);
    obj_set(st, "raw", raw);
    obj_set(st, "streams", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(st, "nextStream", v_num(1));
    obj_set(st, "requests", v_num(0));
    obj_set(st, "sessions", v_num(0));
    obj_set(st, "closed", v_bool(0));
    return st;
}
static int mht2_next_id(VM *vm, Value state, int server) {
    Value nv = mht2_get(vm, state, "nextStream");
    int id = nv.t == V_NUM ? (int)nv.u.n : 1;
    if (id < 1) id = 1;
    obj_set(state.u.o, "nextStream", v_num(id + 2));
    (void)server; return id;
}

/* ---------- server ---------- */
static Value mht2_make_server(VM *vm, int argc, Value *argv) {
    Value listener = v_undef(), options = v_undef();
    for (int i = 0; i < argc; i++) {
        if (value_is_callable_value(argv[i]) && listener.t == V_UNDEF) listener = argv[i];
        else if (mht2_is_obj(argv[i]) && options.t == V_UNDEF) options = argv[i];
    }
    Value hm = mod_node_builtin_exports(vm, "http");
    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); hm = v_undef(); }
    Value raw = v_undef();
    if (hm.t == V_OBJ && hm.u.o) {
        Value cs = mht2_get(vm, hm, "createServer");
        if (value_is_callable_value(cs)) {
            raw = call_value(vm, cs, hm, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); raw = v_undef(); }
        }
    }
    if (raw.t != V_OBJ || !raw.u.o) raw = v_obj(obj_new(OBJ_OBJECT));
    Obj *s = obj_new(OBJ_OBJECT); s->proto = mht2_server_proto(vm);
    Value sv = v_obj(s);
    s->helper_items = v_obj(mht2_make_state(vm, raw));
    /* Node-compatible own fields */
    obj_set(s, "_events", v_obj(mht2_nullobj()));
    obj_set(s, "_eventsCount", v_num(0));
    obj_set(s, "_maxListeners", v_undef());
    obj_set(s, "_connections", v_num(0));
    obj_set(s, "_handle", v_null());
    obj_set(s, "_usingWorkers", v_bool(0));
    obj_set(s, "_workers", v_obj(obj_new(OBJ_OBJECT)));
    obj_set(s, "_unref", v_bool(0));
    obj_set(s, "_listeningId", v_num(0));
    obj_set(s, "allowHalfOpen", v_bool(1));
    obj_set(s, "pauseOnConnect", v_bool(0));
    obj_set(s, "noDelay", v_bool(1));
    obj_set(s, "keepAlive", v_bool(1));
    obj_set(s, "keepAliveInitialDelay", v_num(0));
    obj_set(s, "highWaterMark", v_num(16384));
    obj_set(s, "timeout", v_num(0));
    obj_set(s, "listening", v_bool(0));
    if (options.t == V_OBJ && options.u.o) {
        const char *keys[] = {"maxSessionMemory","maxDeflateDynamicTableSize","maxSettings","maxHeaderListPairs",
            "maxOutstandingPings","maxSendHeaderBlockLength","maxConcurrentStreams","maxHeaderSize","settings",
            "Http1IncomingMessage","Http1ServerResponse",NULL};
        for (int i = 0; keys[i]; i++) { Value v = mht2_get(vm, options, keys[i]); if (vm_stopped(vm)) break; if (v.t != V_UNDEF) obj_set(s, keys[i], v); }
    }
    const char *evs[] = {"listening","close","error","connection",NULL};
    for (int i = 0; evs[i]; i++) {
        Value cb = mht2_event_forward(vm, evs[i], 14921, sv);
        mht2_add_listener(vm, raw, evs[i], cb);
        if (vm_stopped(vm)) break;
    }
    Value onreq = mht2_event_forward(vm, "request", 14922, sv);
    mht2_add_listener(vm, raw, "request", onreq);
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("request"), listener };
        modn_events_method(vm, sv, 2, a, 4001, "on");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return sv;
}
static Obj *mht2_server_base_proto(VM *vm) {
    static Obj *bp = NULL;
    if (bp) return bp;
    Obj *base = mht2_proto_from_mod_ev(vm);
    bp = obj_new(OBJ_OBJECT); bp->proto = base;
    mht2_ctor("Http2Server", 14902, bp);
    static const char *ms[] = {"_listen2","listen","listening","address","getConnections","close",
        "_emitCloseIfDrained","_setupWorker","ref","unref",NULL};
    for (int i = 0; ms[i]; i++) mht2_def(bp, ms[i]);
    return bp;
}
static Obj *mht2_server_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *bp = mht2_server_base_proto(vm);
    proto = obj_new(OBJ_OBJECT); proto->proto = bp;
    mht2_ctor("Http2Server", 14902, proto);
    mht2_def(proto, "setTimeout");
    mht2_def(proto, "updateSettings");
    return proto;
}

static Obj *mht2_proto_from_mod_ev(VM *vm) {
    Value ev = mod_node_builtin_exports(vm, "events");
    if (ev.t == V_OBJ && ev.u.o) {
        Value ee = mht2_get(vm, ev, "EventEmitter");
        if (ee.t == V_OBJ && ee.u.o) {
            Value p = mht2_get(vm, ee, "prototype");
            if (p.t == V_OBJ && p.u.o) return p.u.o;
        }
    }
    return vm->object_proto;
}

/* ---------- client session ---------- */
static Obj *mht2_session_base_proto(VM *vm) {
    static Obj *bp = NULL;
    if (bp) return bp;
    bp = obj_new(OBJ_OBJECT); bp->proto = mht2_proto_from_mod_ev(vm);
    static const char *ms[] = {"close","destroy","ref","unref","setTimeout","ping","settings","rstStream",
        "goaway","disablePing","enablePing",NULL};
    for (int i = 0; ms[i]; i++) mht2_def(bp, ms[i]);
    return bp;
}
static Obj *mht2_session_proto(VM *vm) {
    static Obj *proto = NULL;
    if (proto) return proto;
    Obj *bp = mht2_session_base_proto(vm);
    proto = obj_new(OBJ_OBJECT); proto->proto = bp;
    mht2_ctor("ClientHttp2Session", 14903, proto);
    mht2_def(proto, "request");
    return proto;
}
static Value mht2_make_session(VM *vm, Value authority, Value options, Value listener) {
    char *auth = mht2_str(vm, authority);
    if (vm_stopped(vm)) { free(auth); auth = xstrdup("http://localhost:80"); }
    const char *p = auth;
    int secure = 0;
    if (!strncasecmp(p, "http://", 7)) p += 7;
    else if (!strncasecmp(p, "https://", 8)) { p += 8; secure = 1; }
    const char *slash = strchr(p, '/');
    size_t hn = slash ? (size_t)(slash - p) : strlen(p);
    char hostbuf[256]; if (hn >= sizeof(hostbuf)) hn = sizeof(hostbuf) - 1;
    memcpy(hostbuf, p, hn); hostbuf[hn] = 0;
    int port = secure ? 443 : 80;
    char *colon = strrchr(hostbuf, ':');
    if (colon && strchr(hostbuf, ']') != colon + 1) { int pp = atoi(colon + 1); if (pp > 0) port = pp; *colon = 0; }
    if (!hostbuf[0]) snprintf(hostbuf, sizeof(hostbuf), "localhost");
    Obj *s = obj_new(OBJ_OBJECT); s->proto = mht2_session_proto(vm);
    mht2_emit_ee_init(vm, s);
    Value sv = v_obj(s);
    Obj *st = mht2_make_state(vm, v_undef());
    obj_set(st, "authority", v_str(auth));
    obj_set(st, "host", v_str(hostbuf));
    obj_set(st, "port", v_num(port));
    obj_set(st, "scheme", v_str(secure ? "https" : "http"));
    obj_set(st, "nextStream", v_num(1));
    obj_set(st, "remoteSettings", mht2_default_settings(vm));
    obj_set(st, "localSettings", mht2_default_settings(vm));
    if (options.t == V_OBJ && options.u.o) {
        Value set = mht2_get(vm, options, "settings");
        if (set.t == V_OBJ && set.u.o) obj_set(st, "localSettings", set);
    }
    s->helper_items = v_obj(st);
    if (value_is_callable_value(listener)) {
        Value a[2] = { v_str("connect"), listener };
        modn_events_method(vm, sv, 2, a, 4001, "once");
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    mht2_task(vm, "h2Connect", 14925, sv);
    free(auth);
    return sv;
}
static Value mht2_session_request(VM *vm, Value thisv, int argc, Value *argv) {
    Value headers = argc > 0 ? argv[0] : v_undef();
    Value options = argc > 1 ? argv[1] : v_undef();
    Value st = mht2_state(vm, thisv);
    if (st.t != V_OBJ || !st.u.o) return v_undef();
    Value closed = mht2_get(vm, st, "closed");
    if (closed.t == V_BOOL && closed.u.b) {
        modn_throw_code(vm, "Error", "ERR_HTTP2_INVALID_SESSION", "The Http2Session is closed");
        return v_undef();
    }
    if (!mht2_is_obj(headers)) headers = v_obj(mht2_nullobj());
    Value mv = mht2_get(vm, headers, ":method");
    Value pv = mht2_get(vm, headers, ":path");
    Value av = mht2_get(vm, headers, ":authority");
    char *method = (mv.t == V_STR && mv.u.s) ? mht2_str(vm, mv) : xstrdup("GET");
    char *path = (pv.t == V_STR && pv.u.s) ? mht2_str(vm, pv) : xstrdup("/");
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "method", v_str(method)); obj_set(o, "path", v_str(path));
    obj_set(o, "hostname", mht2_get(vm, st, "host"));
    obj_set(o, "port", mht2_get(vm, st, "port"));
    obj_set(o, "protocol", v_str("http:"));
    if (av.t == V_STR && av.u.s) obj_set(o, "host", av);
    Value rh = mht2_headers_for_http(vm, headers);
    obj_set(o, "headers", rh);
    int id = mht2_next_id(vm, st, 0);
    Value stream = mht2_make_stream(vm, thisv, id, 0, v_undef(), v_undef());
    Value sstate = mht2_state(vm, stream);
    obj_set(sstate.u.o, "server", v_bool(0));
    Value cb = mht2_task_fn(vm, "h2CliResp", 14923, stream);
    Value hm = mod_node_builtin_exports(vm, "http");
    Value reqfn = v_undef();
    if (hm.t == V_OBJ && hm.u.o) reqfn = mht2_get(vm, hm, "request");
    Value rawReq = v_undef();
    if (value_is_callable_value(reqfn)) {
        Value a[2] = { v_obj(o), cb };
        rawReq = call_value(vm, reqfn, hm, 2, a);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); rawReq = v_undef(); }
    }
    if (rawReq.t == V_OBJ && rawReq.u.o) obj_set(sstate.u.o, "rawReq", rawReq);
    else { rawReq = v_obj(obj_new(OBJ_OBJECT)); obj_set(sstate.u.o, "rawReq", rawReq); }
    Value streams = mht2_get(vm, st, "streams");
    if (streams.t == V_OBJ && streams.u.o) { char k[32]; snprintf(k, sizeof(k), "%d", id); obj_set(streams.u.o, k, stream); }
    Value reqCount = mht2_get(vm, st, "requests");
    obj_set(st.u.o, "requests", v_num((reqCount.t == V_NUM ? reqCount.u.n : 0) + 1));
    int end_stream = 0;
    if (options.t == V_OBJ && options.u.o) {
        Value es = mht2_get(vm, options, "endStream");
        if (es.t == V_BOOL) end_stream = es.u.b ? 1 : 0;
    }
    int auto_end = end_stream;
    if (options.t != V_OBJ || !options.u.o || mht2_get(vm, options, "endStream").t == V_UNDEF) {
        if (!strcmp(method, "GET") || !strcmp(method, "HEAD")) auto_end = 1;
    }
    if (auto_end) {
        Value em = mht2_get(vm, rawReq, "end");
        if (value_is_callable_value(em)) call_value(vm, em, rawReq, 0, NULL);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        obj_set(sstate.u.o, "ended", v_bool(1));
    }
    free(method); free(path);
    return stream;
}

/* ---------- method implementation ---------- */
static Value mht2_stream_method(VM *vm, Value thisv, Value st, int argc, Value *argv, const char *nm) {
    Value rawReq = mht2_get(vm, st, "rawReq"), rawRes = mht2_get(vm, st, "rawRes");
    int is_server = 0;
    Value is = mht2_get(vm, st, "is_server"); if (is.t == V_BOOL) is_server = is.u.b;
    if (!strcmp(nm, "respond")) {
        Value headers = argc > 0 ? argv[0] : v_undef();
        Value raw = rawRes;
        if (raw.t != V_OBJ || !raw.u.o) return v_undef();
        int status = 200;
        Value hv = mht2_headers_for_http(vm, headers);
        if (headers.t == V_OBJ && headers.u.o) {
            Value sv = mht2_get(vm, headers, ":status");
            if (sv.t == V_NUM) status = (int)sv.u.n;
            else if (sv.t == V_STR && sv.u.s) status = atoi(sv.u.s);
            Prop *hp = obj_find_prop(hv.u.o, "status") ; (void)hp;
            Value setH = mht2_get(vm, raw, "setHeader");
            for (Prop *p = hv.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') {
                Value vv = mht2_get(vm, hv, p->key);
                if (value_is_callable_value(setH)) { Value a[2] = { v_str(p->key), vv }; call_value(vm, setH, raw, 2, a); }
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); break; }
            }
        }
        obj_set(raw.u.o, "statusCode", v_num(status));
        obj_set(st.u.o, "headersSent", v_bool(1));
        Obj *sent = mht2_nullobj();
        if (headers.t == V_OBJ && headers.u.o) for (Prop *p = headers.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') obj_set(sent, p->key, mht2_get(vm, headers, p->key));
        obj_set(sent, ":status", v_num(status));
        obj_set(st.u.o, "sentHeaders", v_obj(sent));
        return v_undef();
    }
    if (!strcmp(nm, "write")) {
        if (is_server) {
            if (rawRes.t == V_OBJ && rawRes.u.o) {
                Value wm = mht2_get(vm, rawRes, "write");
                if (value_is_callable_value(wm)) { Value r = call_value(vm, wm, rawRes, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
            }
            return v_bool(1);
        }
        if (rawReq.t == V_OBJ && rawReq.u.o) {
            Value wm = mht2_get(vm, rawReq, "write");
            if (value_is_callable_value(wm)) { Value r = call_value(vm, wm, rawReq, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
        }
        obj_set(st.u.o, "ended", v_bool(0));
        return v_bool(1);
    }
    if (!strcmp(nm, "end")) {
        if (is_server) {
            if (rawRes.t == V_OBJ && rawRes.u.o) {
                Value em = mht2_get(vm, rawRes, "end");
                if (value_is_callable_value(em)) { Value r = call_value(vm, em, rawRes, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
            }
            obj_set(st.u.o, "ended", v_bool(1)); obj_set(st.u.o, "closed", v_bool(1));
            return thisv;
        }
        if (rawReq.t == V_OBJ && rawReq.u.o) {
            Value em = mht2_get(vm, rawReq, "end");
            if (value_is_callable_value(em)) { call_value(vm, em, rawReq, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } }
        }
        obj_set(st.u.o, "ended", v_bool(1));
        return thisv;
    }
    if (!strcmp(nm, "destroy") || !strcmp(nm, "close")) {
        if (!strcmp(nm, "close") && argc > 0 && argv[0].t == V_NUM) obj_set(st.u.o, "rstCode", argv[0]);
        obj_set(st.u.o, "closed", v_bool(1)); obj_set(st.u.o, "destroyed", v_bool(1));
        Value target = is_server ? rawRes : rawReq;
        if (target.t == V_OBJ && target.u.o) {
            Value dm = mht2_get(vm, target, "destroy");
            if (value_is_callable_value(dm)) call_value(vm, dm, target, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        mht2_emit(vm, thisv, "close", 0, NULL);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return thisv;
    }
    if (!strcmp(nm, "sendTrailers")) {
        Value tr = argc > 0 ? argv[0] : v_undef();
        obj_set(st.u.o, "sentTrailers", tr);
        if (is_server && rawRes.t == V_OBJ && rawRes.u.o) {
            Value am = mht2_get(vm, rawRes, "addTrailers");
            if (value_is_callable_value(am)) call_value(vm, am, rawRes, 1, &tr);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        return v_undef();
    }
    if (!strcmp(nm, "pushAllowed")) return v_bool(0);
    if (!strcmp(nm, "pushStream")) return v_undef();
    if (!strcmp(nm, "respondWithFD") || !strcmp(nm, "respondWithFile")) {
        if (argc >= 2 && value_is_callable_value(argv[1])) { Value z = v_undef(); call_value(vm, argv[1], v_undef(), 1, &z); }
        return v_undef();
    }
    if (!strcmp(nm, "additionalHeaders")) return thisv;
    if (!strcmp(nm, "setTimeout")) return thisv;
    if (!strcmp(nm, "priority")) return v_undef();
    if (!strcmp(nm, "cork") || !strcmp(nm, "uncork") || !strcmp(nm, "setDefaultEncoding")) return thisv;
    if (!strcmp(nm, "read")) return v_null();
    return thisv;
}
static Value mht2_server_method(VM *vm, Value thisv, Value st, int argc, Value *argv, const char *nm) {
    Value raw = mht2_get(vm, st, "raw");
    if (!strcmp(nm, "setTimeout")) {
        obj_set(thisv.u.o, "timeout", argc > 0 ? argv[0] : v_num(0));
        return thisv;
    }
    if (!strcmp(nm, "updateSettings")) {
        Value settings = argc > 0 ? argv[0] : v_undef();
        Value def = mht2_default_settings(vm);
        Value out = v_obj(def.u.o);
        if (settings.t == V_OBJ && settings.u.o) for (Prop *p = settings.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') obj_set(def.u.o, p->key, mht2_get(vm, settings, p->key));
        obj_set(st.u.o, "localSettings", out);
        return out;
    }
    if (!strcmp(nm, "listening")) {
        Value lv = mht2_get(vm, raw, "listening");
        if (lv.t != V_UNDEF) return lv;
        return v_bool(0);
    }
    if (!strcmp(nm, "getConnections")) {
        if (argc > 0 && value_is_callable_value(argv[0])) {
            Value args[2] = { v_null(), v_num(0) };
            Value r = call_value(vm, argv[0], v_undef(), 2, args);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r;
        }
        Value rv = mht2_get(vm, st, "requests");
        return rv.t == V_NUM ? rv : v_num(0);
    }
    if (!strcmp(nm, "close")) {
        obj_set(st.u.o, "closed", v_bool(1));
        if (raw.t == V_OBJ && raw.u.o) {
            Value cm = mht2_get(vm, raw, "close");
            if (value_is_callable_value(cm)) { Value r = call_value(vm, cm, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
        }
        return thisv;
    }
    if (!strcmp(nm, "_emitCloseIfDrained") || !strcmp(nm, "_setupWorker")) return v_undef();
    if (raw.t == V_OBJ && raw.u.o) {
        Value fn = mht2_get(vm, raw, nm);
        if (value_is_callable_value(fn)) {
            Value r = call_value(vm, fn, raw, argc, argv);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r;
        }
    }
    if (!strcmp(nm, "ref") || !strcmp(nm, "unref") || !strcmp(nm, "listen") || !strcmp(nm, "address")) return thisv;
    return v_undef();
}
static Value mht2_session_method(VM *vm, Value thisv, Value st, int argc, Value *argv, const char *nm) {
    if (!strcmp(nm, "request")) return mht2_session_request(vm, thisv, argc, argv);
    if (!strcmp(nm, "close") || !strcmp(nm, "destroy")) {
        obj_set(st.u.o, "closed", v_bool(1));
        mht2_emit(vm, thisv, "close", 0, NULL);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return v_undef();
    }
    if (!strcmp(nm, "ref") || !strcmp(nm, "unref") || !strcmp(nm, "setTimeout")) return thisv;
    if (!strcmp(nm, "ping")) {
        if (argc > 0 && value_is_callable_value(argv[0])) {
            Value r = call_value(vm, argv[0], v_undef(), 2, (Value[]){ v_null(), v_num(0) });
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r;
        } else mht2_task(vm, "h2Ping", 14925, thisv);
        return v_bool(1);
    }
    if (!strcmp(nm, "settings")) {
        Value s = mht2_get(vm, st, "localSettings");
        if (argc > 0) {
            if (s.t == V_OBJ && s.u.o && argv[0].t == V_OBJ && argv[0].u.o) for (Prop *p = argv[0].u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') obj_set(s.u.o, p->key, mht2_get(vm, argv[0], p->key));
        } else mht2_emit(vm, thisv, "remoteSettings", 1, &s);
        return v_undef();
    }
    if (!strcmp(nm, "rstStream") || !strcmp(nm, "goaway") || !strcmp(nm, "disablePing")) return v_undef();
    if (!strcmp(nm, "enablePing")) return v_undef();
    return v_undef();
}
static Value mht2_req_method(VM *vm, Value thisv, Value st, int argc, Value *argv, const char *nm) {
    Value raw = mht2_get(vm, st, "raw");
    if (!strcmp(nm, "read") || !strcmp(nm, "setEncoding") || !strcmp(nm, "pause") || !strcmp(nm, "resume") || !strcmp(nm, "destroy") || !strcmp(nm, "pipe") || !strcmp(nm, "setTimeout") || !strcmp(nm, "_read")) {
        if (raw.t == V_OBJ && raw.u.o) {
            Value fn = mht2_get(vm, raw, nm);
            if (value_is_callable_value(fn)) { Value r = call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
        }
        return thisv;
    }
    if (!strcmp(nm, "complete") || !strcmp(nm, "headers") || !strcmp(nm, "rawHeaders") || !strcmp(nm, "trailers") || !strcmp(nm, "rawTrailers") || !strcmp(nm, "httpVersionMajor") || !strcmp(nm, "httpVersionMinor") || !strcmp(nm, "httpVersion") || !strcmp(nm, "socket") || !strcmp(nm, "connection") || !strcmp(nm, "method") || !strcmp(nm, "authority") || !strcmp(nm, "scheme") || !strcmp(nm, "url") || !strcmp(nm, "aborted") || !strcmp(nm, "stream")) {
        Value v = mht2_get(vm, thisv, nm);
        if (v.t != V_UNDEF) return v;
    }
    if (raw.t == V_OBJ && raw.u.o) {
        Value fn = mht2_get(vm, raw, nm);
        if (value_is_callable_value(fn)) { Value r = call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
    }
    return thisv;
}
static Value mht2_res_method(VM *vm, Value thisv, Value st, int argc, Value *argv, const char *nm) {
    Value raw = mht2_get(vm, st, "raw");
    if (thisv.t == V_OBJ && thisv.u.o) obj_set(st.u.o, "__self", thisv);
    if (!strcmp(nm, "setHeader")) {
        if (argc >= 2) {
            Value key = argv[0];
            if (key.t == V_STR && key.u.s && key.u.s[0] == ':') {
                if (!strcmp(key.u.s, ":status")) {
                    int code = argv[1].t == V_NUM ? (int)argv[1].u.n : atoi(argv[1].u.s ? argv[1].u.s : "200");
                    obj_set(st.u.o, "statusCode", v_num(code));
                    if (raw.t == V_OBJ && raw.u.o) obj_set(raw.u.o, "statusCode", v_num(code));
                }
                return thisv;
            }
            if (raw.t == V_OBJ && raw.u.o) {
                Value fn = mht2_get(vm, raw, nm);
                if (value_is_callable_value(fn)) { call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } }
            }
        }
        return thisv;
    }
    if (!strcmp(nm, "writeHead")) {
        if (argc > 0 && argv[0].t == V_NUM) { obj_set(st.u.o, "statusCode", argv[0]); if (raw.t == V_OBJ && raw.u.o) obj_set(raw.u.o, "statusCode", argv[0]); }
        for (int i = 1; i < argc; i++) if (argv[i].t == V_OBJ && argv[i].u.o) {
            Obj *h = argv[i].u.o;
            Value setH = mht2_get(vm, raw, "setHeader");
            for (Prop *p = h->props; p; p = p->next) if (p->key && p->key[0] != '\001' && p->key[0] != ':') {
                Value vv = mht2_get(vm, argv[i], p->key);
                if (value_is_callable_value(setH)) { Value a[2] = { v_str(p->key), vv }; call_value(vm, setH, raw, 2, a); }
            }
        }
        return thisv;
    }
    if (!strcmp(nm, "statusCode")) { Value v = mht2_get(vm, st, "statusCode"); return v.t == V_UNDEF ? v_num(200) : v; }
    if (!strcmp(nm, "appendHeader")) {
        if (argc >= 2 && raw.t == V_OBJ && raw.u.o) {
            Value fn = mht2_get(vm, raw, "appendHeader");
            if (!value_is_callable_value(fn)) fn = mht2_get(vm, raw, "setHeader");
            if (value_is_callable_value(fn)) { call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } }
        }
        return thisv;
    }
    if (!strcmp(nm, "createPushResponse")) {
        Value cb = argc > 0 ? argv[0] : v_undef();
        if (value_is_callable_value(cb)) {
            Value err = v_undef(); Value r = call_value(vm, cb, v_undef(), 2, (Value[]){ err, v_undef() });
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r;
        }
        return v_undef();
    }
    if (!strcmp(nm, "cork") || !strcmp(nm, "uncork") || !strcmp(nm, "writeContinue") || !strcmp(nm, "writeEarlyHints") || !strcmp(nm, "setTimeout")) return thisv;
    if (!strcmp(nm, "headersSent") || !strcmp(nm, "writableEnded") || !strcmp(nm, "finished") || !strcmp(nm, "sendDate")) {
        if (!strcmp(nm, "headersSent")) { Value v = mht2_get(vm, raw, "headersSent"); if (v.t == V_BOOL && v.u.b) return v_bool(1); }
        else if (!strcmp(nm, "writableEnded") || !strcmp(nm, "finished")) { Value v = mht2_get(vm, raw, nm); if (v.t == V_BOOL && v.u.b) return v_bool(1); }
        Value v = mht2_get(vm, st, nm); if (v.t != V_UNDEF) return v;
        return v_bool(0);
    }
    if (!strcmp(nm, "socket") || !strcmp(nm, "connection")) { Value s = mht2_get(vm, raw, "socket"); return s; }
    if (!strcmp(nm, "stream")) { Value s = mht2_get(vm, st, "stream"); return s; }
    if (!strcmp(nm, "getHeader") || !strcmp(nm, "getHeaders") || !strcmp(nm, "getHeaderNames") || !strcmp(nm, "hasHeader") || !strcmp(nm, "removeHeader") || !strcmp(nm, "setTrailer") || !strcmp(nm, "addTrailers")) {
        if (raw.t == V_OBJ && raw.u.o) {
            Value fn = mht2_get(vm, raw, nm);
            if (value_is_callable_value(fn)) { Value r = call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
        }
        return !strcmp(nm, "hasHeader") ? v_bool(0) : (!strcmp(nm, "getHeaders") ? v_obj(obj_new(OBJ_OBJECT)) : (!strcmp(nm, "getHeaderNames") ? v_obj(obj_new(OBJ_ARRAY)) : v_undef()));
    }
    if (!strcmp(nm, "write") || !strcmp(nm, "end") || !strcmp(nm, "flushHeaders") || !strcmp(nm, "destroy")) {
        if (raw.t == V_OBJ && raw.u.o) {
            Value fn = mht2_get(vm, raw, nm);
            if (value_is_callable_value(fn)) { Value r = call_value(vm, fn, raw, argc, argv); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else return r; }
        }
        if (!strcmp(nm, "end")) { obj_set(st.u.o, "writableEnded", v_bool(1)); obj_set(st.u.o, "finished", v_bool(1)); if (thisv.t == V_OBJ && thisv.u.o) { obj_set(thisv.u.o, "writableEnded", v_bool(1)); obj_set(thisv.u.o, "finished", v_bool(1)); } }
        return thisv;
    }
    if (!strcmp(nm, "writableCorked") || !strcmp(nm, "writableHighWaterMark") || !strcmp(nm, "writableLength") || !strcmp(nm, "statusMessage") || !strcmp(nm, "_header")) {
        Value v = mht2_get(vm, st, nm); if (v.t != V_UNDEF) return v;
        return !strcmp(nm, "writableLength") || !strcmp(nm, "writableCorked") ? v_num(0) : v_undef();
    }
    return v_undef();
}

/* ---------- native dispatch ---------- */
static Value mht2_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    const char *nm = name ? name : "";
    Value data = modx_fn_data(vm, fn);
    if (mode >= 14920 && mode < 14921) { /* generic raw event forwarding */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        if (!strcmp(nm, "end")) {
            Value st = mht2_state(vm, data);
            if (st.t == V_OBJ && st.u.o) { obj_set(st.u.o, "closed", v_bool(1)); obj_set(st.u.o, "destroyed", v_bool(1)); }
            mht2_emit(vm, data, "end", argc, argv);
            if (!vm_stopped(vm)) mht2_emit(vm, data, "close", 0, NULL);
        } else mht2_emit(vm, data, nm, argc, argv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return v_undef();
    }
    if (mode >= 14921 && mode < 14922) { /* raw http server events -> Http2Server */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        if (!strcmp(nm, "listening")) obj_set(data.u.o, "listening", v_bool(1));
        if (!strcmp(nm, "close")) { obj_set(data.u.o, "listening", v_bool(0)); Value st = mht2_state(vm, data); if (st.t == V_OBJ && st.u.o) obj_set(st.u.o, "closed", v_bool(1)); }
        if (!strcmp(nm, "error")) {
            Value evv = mht2_get(vm, data, "_events");
            Value ls = evv.t == V_OBJ ? mht2_get(vm, evv, "error") : v_undef();
            if (ls.t == V_OBJ || ls.t == V_UNDEF) mht2_emit(vm, data, "error", argc, argv);
            return v_undef();
        }
        mht2_emit(vm, data, nm, argc, argv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return v_undef();
    }
    if (mode >= 14922 && mode < 14923) { /* raw http request -> stream + request/response wrappers */
        if (data.t != V_OBJ || !data.u.o || argc < 2) return v_undef();
        Value rawReq = argv[0], rawRes = argv[1];
        Value st = mht2_state(vm, data);
        if (st.t != V_OBJ || !st.u.o) return v_undef();
        int id = mht2_next_id(vm, st, 1);
        Value stream = mht2_make_stream(vm, data, id, 1, rawReq, rawRes);
        Value req = mht2_make_req(vm, rawReq, stream);
        Value res = mht2_make_res(vm, rawRes, rawReq, stream);
        Value sstate = mht2_state(vm, stream);
        obj_set(sstate.u.o, "req", req); obj_set(sstate.u.o, "res", res);
        Value streams = mht2_get(vm, st, "streams");
        if (streams.t == V_OBJ && streams.u.o) { char k[32]; snprintf(k, sizeof(k), "%d", id); obj_set(streams.u.o, k, stream); }
        Value rc = mht2_get(vm, st, "requests");
        obj_set(st.u.o, "requests", v_num((rc.t == V_NUM ? rc.u.n : 0) + 1));
        Value ondata = mht2_event_forward(vm, "data", 14924, req);
        mht2_add_listener(vm, rawReq, "data", ondata);
        Value onend = mht2_event_forward(vm, "end", 14924, req);
        mht2_add_listener(vm, rawReq, "end", onend);
        Value rawH = mht2_get(vm, rawReq, "headers");
        Value method = mht2_get(vm, rawReq, "method");
        Value urlv = mht2_get(vm, rawReq, "url");
        Value host = mht2_get(vm, rawH, "host");
        Value hdrs = mht2_headers_from_raw(vm, rawH, method, urlv, host);
        Value evargs[2] = { stream, hdrs };
        mht2_emit(vm, data, "stream", 2, evargs);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        Value rargs[2] = { req, res };
        mht2_emit(vm, data, "request", 2, rargs);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return v_undef();
    }
    if (mode >= 14923 && mode < 14924) { /* client raw response */
        if (data.t != V_OBJ || !data.u.o || argc < 1) return v_undef();
        Value rawResp = argv[0];
        Value st = mht2_state(vm, data);
        if (st.t != V_OBJ || !st.u.o) return v_undef();
        obj_set(st.u.o, "rawRes", rawResp);
        Obj *hdrs = mht2_nullobj();
        Value sc = mht2_get(vm, rawResp, "statusCode");
        obj_set(hdrs, ":status", sc.t == V_NUM ? sc : v_num(200));
        Value rawH = mht2_get(vm, rawResp, "headers");
        if (rawH.t == V_OBJ && rawH.u.o) for (Prop *p = rawH.u.o->props; p; p = p->next) if (p->key && p->key[0] != '\001') obj_set(hdrs, p->key, mht2_get(vm, rawH, p->key));
        Value hv = v_obj(hdrs);
        obj_set(st.u.o, "responseHeaders", hv);
        obj_set(st.u.o, "headersSent", v_bool(1));
        mht2_emit(vm, data, "response", 1, &hv);
        if (!vm_stopped(vm)) mht2_emit(vm, data, "headers", 1, &hv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
        Value ondata = mht2_event_forward(vm, "data", 14920, data);
        mht2_add_listener(vm, rawResp, "data", ondata);
        Value onend = mht2_event_forward(vm, "end", 14920, data);
        mht2_add_listener(vm, rawResp, "end", onend);
        return v_undef();
    }
    if (mode >= 14924 && mode < 14925) { /* raw request events -> Http2ServerRequest */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        if (!strcmp(nm, "end")) { obj_set(data.u.o, "complete", v_bool(1)); mht2_emit(vm, data, "end", 0, NULL); }
        else mht2_emit(vm, data, nm, argc, argv);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return v_undef();
    }
    if (mode >= 14925 && mode < 14926) { /* async session connect / ping */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        if (!strcmp(nm, "h2Connect")) {
            Value st = mht2_state(vm, data);
            if (st.t != V_OBJ || !st.u.o) return v_undef();
            obj_set(st.u.o, "connecting", v_bool(0));
            mht2_emit(vm, data, "connect", 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            Value rs = mht2_get(vm, st, "remoteSettings");
            if (rs.t != V_UNDEF) mht2_emit(vm, data, "remoteSettings", 1, &rs);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return v_undef(); }
            mht2_emit(vm, data, "ready", 0, NULL);
        } else if (!strcmp(nm, "h2Ping")) {
            Value evargs[2] = { v_null(), v_num(0) };
            mht2_emit(vm, data, "ping", 2, evargs);
        }
        return v_undef();
    }
    if (mode >= 14926 && mode < 14927) { /* deferred endStream for client request */
        if (data.t != V_OBJ || !data.u.o) return v_undef();
        Value st = mht2_state(vm, data);
        if (st.t != V_OBJ || !st.u.o) return v_undef();
        Value ended = mht2_get(vm, st, "ended");
        if (ended.t == V_BOOL && ended.u.b) return v_undef();
        Value rawReq = mht2_get(vm, st, "rawReq");
        if (rawReq.t == V_OBJ && rawReq.u.o) {
            Value em = mht2_get(vm, rawReq, "end");
            if (value_is_callable_value(em)) call_value(vm, em, rawReq, 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        }
        obj_set(st.u.o, "ended", v_bool(1));
        return v_undef();
    }
    if (mode >= 14907 && mode < 14909) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Value st = mht2_state(vm, thisv);
        if (st.t != V_OBJ || !st.u.o) return v_undef();
        if (mode >= 14907 && mode < 14908) {
            if (!strcmp(nm, "statusCode")) { Value v = mht2_get(vm, st, "statusCode"); return v.t == V_UNDEF ? v_num(200) : v; }
            return mht2_get(vm, thisv, nm);
        }
        if (!strcmp(nm, "statusCode")) {
            Value v = argc > 0 ? argv[0] : v_num(200);
            obj_set(st.u.o, "statusCode", v);
            Value raw = mht2_get(vm, st, "raw");
            if (raw.t == V_OBJ && raw.u.o) obj_set(raw.u.o, "statusCode", v);
            return v_bool(1);
        }
        if (thisv.u.o) obj_set(thisv.u.o, nm, argc > 0 ? argv[0] : v_undef());
        return v_bool(1);
    }
    if (mode >= 14901 && mode < 14902) {
        if (thisv.t != V_OBJ || !thisv.u.o) return v_undef();
        Value st = mht2_state(vm, thisv);
        if (st.t != V_OBJ || !st.u.o) return v_undef();
        if (mht2_get(vm, st, "is_server").t != V_UNDEF) return mht2_stream_method(vm, thisv, st, argc, argv, nm);
        if (mht2_get(vm, st, "headers").t != V_UNDEF) return mht2_req_method(vm, thisv, st, argc, argv, nm);
        if (mht2_get(vm, st, "req").t != V_UNDEF) return mht2_res_method(vm, thisv, st, argc, argv, nm);
        if (mht2_get(vm, st, "nextStream").t != V_UNDEF && mht2_get(vm, st, "authority").t == V_UNDEF) return mht2_server_method(vm, thisv, st, argc, argv, nm);
        if (mht2_get(vm, st, "authority").t != V_UNDEF) return mht2_session_method(vm, thisv, st, argc, argv, nm);
        return v_undef();
    }
    if (mode >= 14910 && mode < 14911) {
        if (!strcmp(nm, "createServer") || !strcmp(nm, "createSecureServer")) return mht2_make_server(vm, argc, argv);
        if (!strcmp(nm, "connect")) {
            Value auth = argc > 0 ? argv[0] : v_str("http://localhost:80");
            Value opts = v_undef(), lis = v_undef();
            for (int i = 1; i < argc; i++) {
                if (value_is_callable_value(argv[i])) lis = argv[i];
                else if (mht2_is_obj(argv[i]) && opts.t == V_UNDEF) opts = argv[i];
            }
            if (!strcmp(auth.t == V_STR ? "s" : "", "") && (auth.t == V_UNDEF || auth.t == V_NULL)) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"authority\" argument must be of type string or an instance of URL");
                return v_undef();
            }
            return mht2_make_session(vm, auth, opts, lis);
        }
        if (!strcmp(nm, "getDefaultSettings")) return mht2_default_settings(vm);
        if (!strcmp(nm, "getPackedSettings")) return mht2_pack_settings(vm, argc > 0 ? argv[0] : v_undef());
        if (!strcmp(nm, "getUnpackedSettings")) return mht2_unpack_settings(vm, argc > 0 ? argv[0] : v_undef());
        if (!strcmp(nm, "performServerHandshake")) {
            if (argc < 1 || argv[0].t != V_OBJ) {
                modn_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"stream\" argument must be an instance of Duplex");
                return v_undef();
            }
            return mht2_make_session(vm, v_str("http://localhost:80"), v_undef(), v_undef());
        }
        return v_undef();
    }
    if (mode >= 14902 && mode < 14903) return mht2_make_server(vm, argc, argv);
    if (mode >= 14903 && mode < 14904) {
        Value auth = argc > 0 ? argv[0] : v_str("http://localhost:80");
        Value opts = argc > 1 ? argv[1] : v_undef();
        Value lis = argc > 2 ? argv[2] : v_undef();
        return mht2_make_session(vm, auth, opts, lis);
    }
    if (mode >= 14904 && mode < 14905) return mht2_make_stream(vm, v_undef(), 1, 0, v_undef(), v_undef());
    if (mode >= 14905 && mode < 14906) return mht2_make_req(vm, v_obj(obj_new(OBJ_OBJECT)), v_undef());
    if (mode >= 14906 && mode < 14907) return mht2_make_res(vm, v_obj(obj_new(OBJ_OBJECT)), v_obj(obj_new(OBJ_OBJECT)), v_undef());
    return v_undef();
}

static Value g_mht2_sensitive;
static int g_mht2_sensitive_init = 0;
static Obj *mht2_make_module(VM *vm) {
    Obj *m = obj_new(OBJ_OBJECT);
    modn_def(m, "connect", 14910);
    Obj *c = mht2_make_constants(vm).u.o;
    obj_set(m, "constants", v_obj(c));
    modn_def(m, "createServer", 14910);
    modn_def(m, "createSecureServer", 14910);
    modn_def(m, "getDefaultSettings", 14910);
    modn_def(m, "getPackedSettings", 14910);
    modn_def(m, "getUnpackedSettings", 14910);
    modn_def(m, "performServerHandshake", 14910);
    if (!g_mht2_sensitive_init) { g_mht2_sensitive = mhe_symbol(vm, "sensitiveHeaders"); g_mht2_sensitive_init = 1; }
    obj_set(m, "sensitiveHeaders", g_mht2_sensitive);
    obj_set(m, "Http2ServerRequest", mht2_ctor_val(14905, mht2_req_proto(vm), "Http2ServerRequest"));
    obj_set(m, "Http2ServerResponse", mht2_ctor_val(14906, mht2_res_proto(vm), "Http2ServerResponse"));
    return m;
}
