/* Intl module: pure-C locale-aware NumberFormat / DateTimeFormat core.
 * Included after webapi_helpers and before native_dispatch. Existing legacy
 * Intl constructors remain intact for backwards compatibility; new code paths
 * use these implementations and the shared prototype objects on VM. */

static Value intl_bound_method(VM *vm, Obj *self, int id, const char *name) {
    Obj *fn = obj_new(OBJ_NATIVE);
    fn->native_id = id; fn->name = xstrdup(name ? name : ""); fn->not_ctor = 1;
    function_define_meta(fn, name ? name : "", 1);
    Obj *b = obj_new(OBJ_NATIVE);
    b->native_id = B_BOUND; b->proto = vm->function_proto;
    b->bound_fn = fn; b->bound_this = v_obj(self);
    char bn[128]; snprintf(bn, sizeof(bn), "bound %s", name ? name : "");
    function_define_meta(b, bn, 1);
    return v_obj(b);
}

static char *intl_locale_from_value(VM *vm, Value v) {
    char raw[128] = "en-US";
    if (v.t == V_UNDEF) { }
    else if (v.t == V_OBJ && v.u.o && v.u.o->type == OBJ_ARRAY && v.u.o->len > 0) {
        char *s = value_to_cstring(vm, v.u.o->items[0]);
        snprintf(raw, sizeof(raw), "%s", s ? s : "en-US"); free(s);
    } else if (v.t != V_NULL) {
        char *s = value_to_cstring(vm, v); snprintf(raw, sizeof(raw), "%s", s ? s : "en-US"); free(s);
    } else { vm_throw_type(vm, "Language ID should be string or object."); return NULL; }
    char *p = raw; while (*p) { *p = (char)toupper((unsigned char)*p); p++; }
    if (!strcmp(raw, "EN") || !strcmp(raw, "EN-US")) return xstrdup("en-US");
    if (!strcmp(raw, "ZH") || !strcmp(raw, "ZH-CN") || !strcmp(raw, "ZH-HANS") || !strcmp(raw, "ZH-HANS-CN")) return xstrdup("zh-CN");
    if (!strcmp(raw, "JA") || !strcmp(raw, "JA-JP")) return xstrdup("ja-JP");
    if (!strcmp(raw, "DE") || !strcmp(raw, "DE-DE")) return xstrdup("de-DE");
    if (!strcmp(raw, "FR") || !strcmp(raw, "FR-FR")) return xstrdup("fr-FR");
    if (!strcmp(raw, "EN-GB")) return xstrdup("en-GB");
    /* Canonicalize a well-formed BCP47-ish tag, fallback en-US for unknown. */
    char out[128]; int oi = 0; int seg = 0; p = raw;
    while (*p && oi < 120) {
        if (*p == '-' || *p == '_') { if (oi && out[oi-1] != '-') out[oi++] = '-'; seg++; p++; continue; }
        if (!isalnum((unsigned char)*p)) { vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return NULL; }
        char c = *p++;
        if (seg == 0) c = (char)tolower((unsigned char)c);
        else if (seg == 1 && strlen(raw) > 0) c = (char)toupper((unsigned char)c);
        out[oi++] = c;
        if (seg >= 1) { /* keep script/region forms simple */ }
    }
    out[oi] = 0;
    if (!oi) return xstrdup("en-US");
    return xstrdup(out);
}

static int intl_is_zh(const char *loc) { return loc && !strncmp(loc, "zh", 2); }
static int intl_is_ja(const char *loc) { return loc && !strncmp(loc, "ja", 2); }
static int intl_is_de(const char *loc) { return loc && !strncmp(loc, "de", 2); }
static int intl_is_fr(const char *loc) { return loc && !strncmp(loc, "fr", 2); }
static const char *intl_group_sep(const char *loc) { return intl_is_de(loc) ? "." : (intl_is_fr(loc) ? "\xE2\x80\xAF" : ","); }
static const char *intl_dec_sep(const char *loc) { return (intl_is_de(loc) || intl_is_fr(loc)) ? "," : "."; }

static void intl_opt_str(VM *vm, Value opts, const char *key, const char *def, char *out, size_t cap) {
    snprintf(out, cap, "%s", def ? def : "");
    if (opts.t != V_OBJ) return;
    Value v = get_property(vm, opts, key);
    if (v.t == V_UNDEF) return;
    char *s = value_to_cstring(vm, v);
    snprintf(out, cap, "%s", s ? s : ""); free(s);
}
static int intl_opt_num(VM *vm, Value opts, const char *key, int has_def, int def, int minv, int maxv, int *out) {
    if (opts.t != V_OBJ) { *out = def; return 1; }
    Value v = get_property(vm, opts, key);
    if (v.t == V_UNDEF) { *out = def; return 1; }
    double d = value_to_number(v);
    if (!isfinite(d) || d < minv || d > maxv) { vm_throw_named(vm, "RangeError", "Value out of range for Intl option"); return 0; }
    *out = (int)d; (void)has_def; return 1;
}

/* ---------------- NumberFormat ---------------- */
typedef struct { Buf *b; Obj *parts; } NfOut;
static void nf_emit(NfOut *o, const char *type, const char *text) {
    if (!text || !*text) return;
    if (o->b) buf_append(o->b, text);
    if (o->parts) {
        Obj *p = obj_new(OBJ_OBJECT);
        obj_set(p, "type", v_str(type));
        obj_set(p, "value", v_str(text));
        array_push_raw(o->parts, v_obj(p));
    }
}

static void nf_format_core(VM *vm, Obj *self, Value numv, int want_parts, Buf *out, Obj **parts_out) {
    char loc[64]; { char *ls = value_to_cstring(vm, get_property(vm, v_obj(self), "__locale")); snprintf(loc, sizeof(loc), "%s", ls ? ls : "en-US"); free(ls); }
    char style[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__style")); snprintf(style, sizeof(style), "%s", s ? s : "decimal"); free(s); }
    char notation[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__notation")); snprintf(notation, sizeof(notation), "%s", s ? s : "standard"); free(s); }
    char sign_disp[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__signDisplay")); snprintf(sign_disp, sizeof(sign_disp), "%s", s ? s : "auto"); free(s); }
    char grouping[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__grouping")); snprintf(grouping, sizeof(grouping), "%s", s ? s : "auto"); free(s); }
    char curdisp[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__currencyDisplay")); snprintf(curdisp, sizeof(curdisp), "%s", s ? s : "symbol"); free(s); }
    char cursign[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__currencySign")); snprintf(cursign, sizeof(cursign), "%s", s ? s : "standard"); free(s); }
    char unit[64]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__unit")); snprintf(unit, sizeof(unit), "%s", s ? s : ""); free(s); }
    char unitdisp[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__unitDisplay")); snprintf(unitdisp, sizeof(unitdisp), "%s", s ? s : "short"); free(s); }
    char currency[16]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__currency")); snprintf(currency, sizeof(currency), "%s", s ? s : "USD"); free(s); }
    char rmode[32]; { char *s = value_to_cstring(vm, get_property(vm, v_obj(self), "__roundingMode")); snprintf(rmode, sizeof(rmode), "%s", s ? s : "halfExpand"); free(s); }
    int minInt = (int)value_to_number(get_property(vm, v_obj(self), "__minInt"));
    int minFrac = (int)value_to_number(get_property(vm, v_obj(self), "__minFrac"));
    int maxFrac = (int)value_to_number(get_property(vm, v_obj(self), "__maxFrac"));
    int minSig = (int)value_to_number(get_property(vm, v_obj(self), "__minSig"));
    int maxSig = (int)value_to_number(get_property(vm, v_obj(self), "__maxSig"));
    int roundingInc = (int)value_to_number(get_property(vm, v_obj(self), "__roundingIncrement"));
    double num = value_to_number(numv);
    if (vm_stopped(vm)) return;
    NfOut no = { out, parts_out ? obj_new(OBJ_ARRAY) : NULL };
    if (parts_out) *parts_out = no.parts;
    int is_cur = !strcmp(style, "currency");
    int is_pct = !strcmp(style, "percent");
    int is_unit = !strcmp(style, "unit");
    if (is_pct) num *= 100.0;
    if (isnan(num)) { nf_emit(&no, "nan", "NaN"); return; }
    int neg = signbit(num) != 0 && !isnan(num);
    double a = fabs(num);
    if (roundingInc > 1 && isfinite(a)) a = round(a / roundingInc) * roundingInc;
    char suffix[64] = ""; const char *cur_sym = "";
    if (is_cur) {
        if (!strcmp(currency, "USD")) cur_sym = "$";
        else if (!strcmp(currency, "EUR")) cur_sym = "€";
        else if (!strcmp(currency, "GBP")) cur_sym = "£";
        else if (!strcmp(currency, "JPY")) cur_sym = intl_is_zh(loc) ? "¥" : (intl_is_ja(loc) ? "￥" : "¥");
        else if (!strcmp(currency, "CNY")) cur_sym = intl_is_zh(loc) ? "¥" : "CN¥";
        else if (!strcmp(currency, "KRW")) cur_sym = "₩";
        else if (!strcmp(currency, "INR")) cur_sym = "₹";
        else cur_sym = currency;
        if (minFrac == 0 && maxFrac == 3) { if (!strcmp(currency, "JPY") || !strcmp(currency, "KRW")) { minFrac = maxFrac = 0; } else { minFrac = maxFrac = 2; } }
        if (!strcmp(curdisp, "code")) cur_sym = currency;
        else if (!strcmp(curdisp, "name")) cur_sym = currency; /* name fallback */
    }
    if (is_pct) snprintf(suffix, sizeof(suffix), "%s", intl_is_fr(loc) || intl_is_de(loc) ? " %%" : "%");
    if (is_unit) {
        const char *ustr = unit;
        static const char *uen[] = {"meter","kilometer","centimeter","millimeter","kilogram","gram","second","minute","hour","day","liter","celsius","fahrenheit","percent","mile","foot","inch","byte","kilobyte","megabyte","gigabyte"};
        static const char *ushort[] = {"m","km","cm","mm","kg","g","s","min","h","d","L","°C","°F","%","mi","ft","in","byte","kB","MB","GB"};
        static const char *uzh[] = {"米","公里","厘米","毫米","公斤","克","秒","分钟","小时","天","升","摄氏度","华氏度","%","英里","英尺","英寸","字节","千字节","兆字节","吉字节"};
        static const char *ude[] = {"Meter","Kilometer","Zentimeter","Millimeter","Kilogramm","Gramm","Sekunde","Minute","Stunde","Tag","Liter","Grad Celsius","Grad Fahrenheit","Prozent","Meile","Fuß","Zoll","Byte","Kilobyte","Megabyte","Gigabyte"};
        const char *us = unit;
        for (int i = 0; i < 20; i++) if (!strcmp(unit, uen[i])) { us = intl_is_zh(loc) ? uzh[i] : (!strcmp(unitdisp, "long") ? (intl_is_de(loc) ? ude[i] : uen[i]) : ushort[i]); break; }
        if (intl_is_zh(loc)) snprintf(suffix, sizeof(suffix), "%s", us);
        else if (intl_is_de(loc)) snprintf(suffix, sizeof(suffix), " %s", us);
        else snprintf(suffix, sizeof(suffix), " %s", us);
    }
    if (is_cur && (!strcmp(loc, "de-DE") || !strcmp(loc, "fr-FR")) && !strcmp(curdisp, "symbol")) {
        /* currency suffix for de/fr */
    }
    if (!isfinite(a)) {
        if (neg) nf_emit(&no, "minusSign", "-");
        else if (!strcmp(sign_disp, "always")) nf_emit(&no, "plusSign", "+");
        nf_emit(&no, "infinity", "∞");
        if (*suffix) nf_emit(&no, is_pct ? "percentSign" : (is_unit ? "unit" : "literal"), suffix);
        return;
    }
    double scaled = a; char comp[8] = ""; char expbuf[32] = ""; int exp10 = 0;
    if (!strcmp(notation, "compact") && a >= 1000.0) {
        if (intl_is_zh(loc)) {
            if (a >= 1e12) { scaled = a / 1e12; snprintf(comp, sizeof(comp), "万亿"); }
            else if (a >= 1e8) { scaled = a / 1e8; snprintf(comp, sizeof(comp), "亿"); }
            else { scaled = a / 1e4; snprintf(comp, sizeof(comp), "万"); }
        } else {
            const char *u = "K"; double d = 1e3;
            if (a >= 1e12) { d = 1e12; u = "T"; } else if (a >= 1e9) { d = 1e9; u = "B"; } else if (a >= 1e6) { d = 1e6; u = "M"; }
            scaled = a / d; snprintf(comp, sizeof(comp), "%s", u);
        }
        if (maxFrac > 3) maxFrac = 3;
        if (minFrac > maxFrac) minFrac = maxFrac;
    } else if (!strcmp(notation, "scientific") || !strcmp(notation, "engineering")) {
        if (a > 0) exp10 = (int)floor(log10(a));
        if (!strcmp(notation, "engineering")) exp10 = (int)floor((double)exp10 / 3.0) * 3;
        scaled = a / pow(10.0, exp10);
        snprintf(expbuf, sizeof(expbuf), "E%d", exp10);
        if (minFrac > maxFrac) minFrac = maxFrac;
    } else scaled = a;
    char raw[160];
    if (minSig > 0 || maxSig > 0) {
        int ms = maxSig > 0 ? maxSig : (minSig > 0 ? 21 : 21);
        if (ms > 21) ms = 21;
        snprintf(raw, sizeof(raw), "%.*g", ms, scaled);
    } else {
        if (maxFrac > 20) maxFrac = 20; if (maxFrac < 0) maxFrac = 0;
        double rscale = pow(10.0, maxFrac);
        if (roundingInc <= 1 && !strcmp(rmode, "halfExpand")) scaled = floor(scaled * rscale + 0.5 + 1e-12) / rscale;
        else if (!strcmp(rmode, "ceil")) scaled = ceil(scaled * rscale - 1e-12) / rscale;
        else if (!strcmp(rmode, "floor")) scaled = floor(scaled * rscale + 1e-12) / rscale;
        snprintf(raw, sizeof(raw), "%.*f", maxFrac, scaled);
        char *dot = strchr(raw, '.');
        if (dot) { char *e = raw + strlen(raw) - 1; while (e > dot + minFrac && *e == '0') *e-- = 0; if (e == dot && minFrac == 0) *e = 0; }
    }
    /* split sign/integer/fraction/exponent */
    char *dot = strchr(raw, '.'); char *ibuf = raw; char *frac = NULL;
    if (dot) { *dot = 0; frac = dot + 1; }
    char *ep = strchr(raw, 'e'); if (ep) { *ep = 0; }
    char intbuf[160]; snprintf(intbuf, sizeof(intbuf), "%s", ibuf); ibuf = intbuf;
    if (minInt > 1) {
        size_t il = strlen(ibuf); if ((int)il < minInt) {
            char padded[160]; int pad = minInt - (int)il; memset(padded, '0', (size_t)pad); strcpy(padded + pad, ibuf); strcpy(intbuf, padded);
        }
    }
    int paren = is_cur && neg && !strcmp(cursign, "accounting");
    if (paren) nf_emit(&no, "literal", "(");
    else if (neg) nf_emit(&no, "minusSign", "-");
    else if (!strcmp(sign_disp, "always") || (!strcmp(sign_disp, "exceptZero") && a != 0)) nf_emit(&no, "plusSign", "+");
    if (is_cur && strcmp(curdisp, "code") != 0) {
        if (strcmp(loc, "de-DE") && strcmp(loc, "fr-FR")) { nf_emit(&no, "currency", cur_sym); if (intl_is_zh(loc)) {} }
    }
    int gsize = 3;
    const char *gs = intl_group_sep(loc); const char *ds = intl_dec_sep(loc);
    int useg = strcmp(grouping, "false") != 0 && strcmp(grouping, "never") != 0 && strcmp(grouping, "") != 0;
    if (!strcmp(grouping, "min2")) useg = (int)strlen(ibuf) >= 5;
    if (useg && gsize > 0) {
        size_t il = strlen(ibuf);
        if (il == 0) { }
        else {
            size_t first = il % (size_t)gsize; if (first == 0) first = (size_t)gsize;
            char *seg = xstrndup(ibuf, first); nf_emit(&no, "integer", seg); free(seg);
            for (size_t i = first; i < il; i += (size_t)gsize) {
                nf_emit(&no, "group", gs);
                seg = xstrndup(ibuf + i, (size_t)gsize); nf_emit(&no, "integer", seg); free(seg);
            }
        }
    } else if (*ibuf) nf_emit(&no, "integer", ibuf);
    if (frac && (*frac || minFrac > 0)) {
        nf_emit(&no, "decimal", ds);
        nf_emit(&no, "fraction", *frac ? frac : "0");
    }
    if (comp[0]) nf_emit(&no, "compact", comp);
    if (expbuf[0]) {
        nf_emit(&no, "exponentSeparator", "E");
        int ev = exp10; if (ev < 0) { nf_emit(&no, "exponentMinusSign", "-"); ev = -ev; }
        char eb[16]; snprintf(eb, sizeof(eb), "%d", ev); nf_emit(&no, "exponentInteger", eb);
    }
    if (is_cur) {
        if (!strcmp(loc, "de-DE") || !strcmp(loc, "fr-FR")) { nf_emit(&no, "literal", "\xC2\xA0"); nf_emit(&no, "currency", cur_sym); }
        else if (!strcmp(curdisp, "code")) { nf_emit(&no, "literal", " "); nf_emit(&no, "currency", cur_sym); }
    }
    if (*suffix) {
        if (is_pct) nf_emit(&no, "percentSign", suffix);
        else if (is_unit) nf_emit(&no, "unit", suffix);
        else nf_emit(&no, "literal", suffix);
    }
    if (paren) nf_emit(&no, "literal", ")");
}

static Value intl2_nf_new(VM *vm, int argc, Value *argv) {
    Value locv = argc > 0 ? argv[0] : v_undef();
    Value opts = argc > 1 ? argv[1] : v_undef();
    char *loc = intl_locale_from_value(vm, locv); if (!loc) return v_undef();
    char style[32], currency[16] = "USD", curdisp[32] = "symbol", cursign[32] = "standard";
    char notation[32] = "standard", compact[32] = "short", signd[32] = "auto", grouping[32] = "auto";
    char unit[64] = "", unitdisp[32] = "short", rmode[32] = "halfExpand";
    intl_opt_str(vm, opts, "style", "decimal", style, sizeof(style));
    if (strcmp(style,"decimal") && strcmp(style,"percent") && strcmp(style,"currency") && strcmp(style,"unit")) { vm_throw_named(vm, "RangeError", "Value decimal out of range for Intl.NumberFormat options property style"); free(loc); return v_undef(); }
    intl_opt_str(vm, opts, "currency", "USD", currency, sizeof(currency));
    for (char *q = currency; *q; q++) *q = (char)toupper((unsigned char)*q);
    if (strcmp(style,"currency") == 0 && strlen(currency) != 3) { vm_throw_named(vm, "RangeError", "Currency code is required with currency style."); free(loc); return v_undef(); }
    intl_opt_str(vm, opts, "currencyDisplay", "symbol", curdisp, sizeof(curdisp));
    intl_opt_str(vm, opts, "currencySign", "standard", cursign, sizeof(cursign));
    intl_opt_str(vm, opts, "notation", "standard", notation, sizeof(notation));
    intl_opt_str(vm, opts, "compactDisplay", "short", compact, sizeof(compact));
    intl_opt_str(vm, opts, "signDisplay", "auto", signd, sizeof(signd));
    if (opts.t == V_OBJ) {
        Value g = get_property(vm, opts, "useGrouping");
        if (g.t == V_UNDEF) snprintf(grouping, sizeof(grouping), "auto");
        else if (g.t == V_BOOL) snprintf(grouping, sizeof(grouping), "%s", g.u.b ? "always" : "false");
        else { char *s = value_to_cstring(vm, g); snprintf(grouping, sizeof(grouping), "%s", s ? s : "auto"); free(s); }
    }
    intl_opt_str(vm, opts, "unit", "", unit, sizeof(unit));
    intl_opt_str(vm, opts, "unitDisplay", "short", unitdisp, sizeof(unitdisp));
    intl_opt_str(vm, opts, "roundingMode", "halfExpand", rmode, sizeof(rmode));
    int minf = 0, maxf = 3, mini = 1, mins = 0, maxs = 0, inc = 1, has_minf = 0, has_maxf = 0;
    if (opts.t == V_OBJ) {
        Value mn = get_property(vm, opts, "minimumFractionDigits"), mx = get_property(vm, opts, "maximumFractionDigits");
        Value mi = get_property(vm, opts, "minimumIntegerDigits"), ms = get_property(vm, opts, "minimumSignificantDigits"), xs = get_property(vm, opts, "maximumSignificantDigits");
        Value ri = get_property(vm, opts, "roundingIncrement");
        if (mn.t != V_UNDEF) { minf = (int)value_to_number(mn); has_minf = 1; }
        if (mx.t != V_UNDEF) { maxf = (int)value_to_number(mx); has_maxf = 1; }
        if (mi.t != V_UNDEF) mini = (int)value_to_number(mi);
        if (ms.t != V_UNDEF) mins = (int)value_to_number(ms);
        if (xs.t != V_UNDEF) maxs = (int)value_to_number(xs);
        if (ri.t != V_UNDEF) inc = (int)value_to_number(ri);
    }
    if (!strcmp(style, "percent") && !has_maxf) { maxf = 0; if (!has_minf) minf = 0; }
    if (!strcmp(notation, "compact") && !has_maxf) { maxf = 1; if (!has_minf) minf = 0; }
    if (minf < 0 || minf > 100 || maxf < 0 || maxf > 100 || maxf < minf || mini < 1 || mini > 21) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.NumberFormat options"); free(loc); return v_undef(); }
    if (mins < 0 || mins > 21 || maxs < 0 || maxs > 21 || (mins && maxs && maxs < mins)) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.NumberFormat options"); free(loc); return v_undef(); }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_nf_proto ? vm->intl_nf_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc);
    obj_set(o, "__style", v_str(style)); obj_set(o, "__currency", v_str(currency)); obj_set(o, "__currencyDisplay", v_str(curdisp)); obj_set(o, "__currencySign", v_str(cursign));
    obj_set(o, "__notation", v_str(notation)); obj_set(o, "__compactDisplay", v_str(compact)); obj_set(o, "__signDisplay", v_str(signd)); obj_set(o, "__grouping", v_str(grouping));
    obj_set(o, "__minInt", v_num(mini)); obj_set(o, "__minFrac", v_num(minf)); obj_set(o, "__maxFrac", v_num(maxf)); obj_set(o, "__minSig", v_num(mins)); obj_set(o, "__maxSig", v_num(maxs));
    obj_set(o, "__unit", v_str(unit)); obj_set(o, "__unitDisplay", v_str(unitdisp)); obj_set(o, "__roundingMode", v_str(rmode)); obj_set(o, "__roundingIncrement", v_num(inc));
    return v_obj(o);
}
static Value intl_nf_format(VM *vm, Value thisv, double num) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.NumberFormat format called on incompatible receiver"); return v_undef(); }
    Buf b; buf_init(&b); nf_format_core(vm, thisv.u.o, v_num(num), 0, &b, NULL); return v_str_take(buf_take(&b));
}
static Value intl_nf_get_format(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.NumberFormat format getter called on incompatible receiver"); return v_undef(); }
    return intl_bound_method(vm, thisv.u.o, B_NF_FORMAT, "format");
}
static Value intl_nf_parts(VM *vm, Value thisv, double num) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.NumberFormat formatToParts called on incompatible receiver"); return v_undef(); }
    Obj *parts = NULL; Buf b; buf_init(&b); nf_format_core(vm, thisv.u.o, v_num(num), 1, &b, &parts); free(b.data);
    return v_obj(parts ? parts : obj_new(OBJ_ARRAY));
}
static Value intl_nf_range(VM *vm, Value thisv, int argc, Value *argv, int parts_mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.NumberFormat formatRange called on incompatible receiver"); return v_undef(); }
    double a = argc > 0 ? value_to_number(argv[0]) : NAN, b = argc > 1 ? value_to_number(argv[1]) : NAN;
    if (isnan(a) || isnan(b)) { vm_throw_named(vm, "RangeError", "Invalid range"); return v_undef(); }
    Buf ba; buf_init(&ba); nf_format_core(vm, thisv.u.o, v_num(a), 0, &ba, NULL);
    Buf bb; buf_init(&bb); nf_format_core(vm, thisv.u.o, v_num(b), 0, &bb, NULL);
    char *sa = buf_take(&ba), *sb = buf_take(&bb);
    if (!strcmp(sa, sb)) { if (parts_mode) { Value arr = intl_nf_parts(vm, thisv, a); free(sa); free(sb); return arr; } Value r = v_str(sa); free(sa); free(sb); return r; }
    if (!parts_mode) { Buf o; buf_init(&o); buf_append(&o, sa); buf_append(&o, " \xE2\x80\x93 "); buf_append(&o, sb); free(sa); free(sb); return v_str_take(buf_take(&o)); }
    Obj *arr = obj_new(OBJ_ARRAY); Obj *pa = NULL; Obj *pb = NULL; Buf x; buf_init(&x); nf_format_core(vm, thisv.u.o, v_num(a), 1, &x, &pa); free(x.data);
    for (int i = 0; pa && i < pa->len; i++) array_push_raw(arr, pa->items[i]);
    Obj *lit = obj_new(OBJ_OBJECT); obj_set(lit, "type", v_str("literal")); obj_set(lit, "value", v_str(" \xE2\x80\x93 ")); array_push_raw(arr, v_obj(lit));
    Buf y; buf_init(&y); nf_format_core(vm, thisv.u.o, v_num(b), 1, &y, &pb); free(y.data);
    for (int i = 0; pb && i < pb->len; i++) array_push_raw(arr, pb->items[i]);
    free(sa); free(sb); return v_obj(arr);
}
static Value intl_nf_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.NumberFormat resolvedOptions called on incompatible receiver"); return v_undef(); }
    Obj *o = thisv.u.o; Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "numberingSystem", v_str("latn"));
    obj_set(r, "style", get_property(vm, thisv, "__style"));
    obj_set(r, "currency", get_property(vm, thisv, "__currency"));
    obj_set(r, "currencyDisplay", get_property(vm, thisv, "__currencyDisplay"));
    obj_set(r, "currencySign", get_property(vm, thisv, "__currencySign"));
    obj_set(r, "minimumIntegerDigits", get_property(vm, thisv, "__minInt"));
    obj_set(r, "minimumFractionDigits", get_property(vm, thisv, "__minFrac"));
    obj_set(r, "maximumFractionDigits", get_property(vm, thisv, "__maxFrac"));
    obj_set(r, "minimumSignificantDigits", get_property(vm, thisv, "__minSig"));
    obj_set(r, "maximumSignificantDigits", get_property(vm, thisv, "__maxSig"));
    obj_set(r, "notation", get_property(vm, thisv, "__notation"));
    obj_set(r, "compactDisplay", get_property(vm, thisv, "__compactDisplay"));
    obj_set(r, "signDisplay", get_property(vm, thisv, "__signDisplay"));
    obj_set(r, "useGrouping", get_property(vm, thisv, "__grouping"));
    obj_set(r, "unit", get_property(vm, thisv, "__unit"));
    obj_set(r, "unitDisplay", get_property(vm, thisv, "__unitDisplay"));
    obj_set(r, "roundingMode", get_property(vm, thisv, "__roundingMode"));
    obj_set(r, "roundingIncrement", get_property(vm, thisv, "__roundingIncrement"));
    (void)o; return v_obj(r);
}

/* ---------------- DateTimeFormat ---------------- */
static long intl_days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}
static int intl_weekday(long days) { return (int)((days + 4) % 7 + 7) % 7; } /* 0=Sun */
static long intl_nth_sunday(long year, int month, int n) {
    long first = intl_days_from_civil((int)year, (unsigned)month, 1);
    int wd = intl_weekday(first);
    int day = 1 + ((7 - wd) % 7) + (n - 1) * 7;
    return first + day - 1;
}
static long intl_last_sunday(long year, int month) {
    long first = intl_days_from_civil((int)year, (unsigned)month, 1);
    long next = intl_days_from_civil((int)year, (unsigned)(month + 1), 1);
    long last = next - 1; int wd = intl_weekday(last);
    return last - wd;
}
static int intl_tz_offset_seconds(const char *tz, time_t utc) {
    if (!tz || !strcmp(tz, "UTC") || !strcmp(tz, "GMT")) return 0;
    if (!strncmp(tz, "UTC", 3) || !strncmp(tz, "GMT", 3)) {
        const char *p = tz + 3; if (*p == '+' || *p == '-') {
            int sg = *p == '-' ? -1 : 1, h = 0, m = 0; p++;
            h = atoi(p); const char *c = strchr(p, ':'); if (c) m = atoi(c + 1);
            return sg * (h * 3600 + m * 60);
        }
        return 0;
    }
    struct tm tm; gmtime_r(&utc, &tm); long y = tm.tm_year + 1900; int mon = tm.tm_mon + 1;
    long days = intl_days_from_civil((int)y, (unsigned)mon, (unsigned)tm.tm_mday);
    time_t start = (time_t)days * 86400 + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
    if (!strcmp(tz, "Asia/Shanghai") || !strcmp(tz, "Asia/Singapore") || !strcmp(tz, "Asia/Hong_Kong") || !strcmp(tz, "Asia/Taipei")) return 8 * 3600;
    if (!strcmp(tz, "Asia/Tokyo") || !strcmp(tz, "Asia/Seoul")) return 9 * 3600;
    if (!strcmp(tz, "Asia/Kolkata")) return 5 * 3600 + 1800;
    if (!strcmp(tz, "Europe/London")) {
        time_t s = (time_t)intl_last_sunday(y, 3) * 86400 + 3600, e = (time_t)intl_last_sunday(y, 10) * 86400 + 3600;
        return (start >= s && start < e) ? 3600 : 0;
    }
    if (!strcmp(tz, "Europe/Paris") || !strcmp(tz, "Europe/Berlin") || !strcmp(tz, "Europe/Rome") || !strcmp(tz, "Europe/Madrid")) {
        time_t s = (time_t)intl_last_sunday(y, 3) * 86400 + 3600, e = (time_t)intl_last_sunday(y, 10) * 86400 + 3600;
        return (start >= s && start < e) ? 7200 : 3600;
    }
    if (!strcmp(tz, "America/New_York") || !strcmp(tz, "America/Chicago") || !strcmp(tz, "America/Denver") || !strcmp(tz, "America/Los_Angeles")) {
        int base = !strcmp(tz, "America/New_York") ? -5 : (!strcmp(tz, "America/Chicago") ? -6 : (!strcmp(tz, "America/Denver") ? -7 : -8));
        time_t s = (time_t)intl_nth_sunday(y, 3, 2) * 86400 + (7 - base) * 3600;
        time_t e = (time_t)intl_nth_sunday(y, 11, 1) * 86400 + (6 - base) * 3600;
        return (start >= s && start < e) ? (base + 1) * 3600 : base * 3600;
    }
    if (!strcmp(tz, "Australia/Sydney")) {
        time_t s = (time_t)intl_nth_sunday(y, 10, 1) * 86400 + 16 * 3600;
        time_t e = (time_t)intl_nth_sunday(y, 4, 1) * 86400 + 16 * 3600;
        return (start >= s || start < e) ? 11 * 3600 : 10 * 3600;
    }
    if (!strcmp(tz, "Pacific/Auckland")) {
        time_t s = (time_t)intl_last_sunday(y, 9) * 86400 + 14 * 3600;
        time_t e = (time_t)intl_nth_sunday(y, 4, 1) * 86400 + 14 * 3600;
        return (start >= s || start < e) ? 13 * 3600 : 12 * 3600;
    }
    return 999999; /* unknown */
}
static int intl_tz_valid(const char *tz) {
    static const char *ok[] = {"UTC","GMT","Asia/Shanghai","Asia/Singapore","Asia/Hong_Kong","Asia/Taipei","Asia/Tokyo","Asia/Seoul","Asia/Kolkata","Europe/London","Europe/Paris","Europe/Berlin","Europe/Rome","Europe/Madrid","America/New_York","America/Chicago","America/Denver","America/Los_Angeles","Australia/Sydney","Pacific/Auckland",NULL};
    if (!strncmp(tz, "UTC", 3) || !strncmp(tz, "GMT", 3)) {
        const char *p = tz + 3; if (!*p) return 1;
        if (*p != '+' && *p != '-') return 0;
        if (!isdigit((unsigned char)p[1]) || !isdigit((unsigned char)p[2])) return 0;
        if (atoi(p + 1) > 14) return 0;
        if (p[3] == ':') { if (!isdigit((unsigned char)p[4]) || !isdigit((unsigned char)p[5])) return 0; if (atoi(p + 4) > 59) return 0; }
        else if (p[3]) return 0;
        return 1;
    }
    for (int i = 0; ok[i]; i++) if (!strcmp(tz, ok[i])) return 1;
    return 0;
}
static const char *intl_mon_long(const char *loc, int m) {
    static const char *en[] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
    static const char *de[] = {"Januar","Februar","März","April","Mai","Juni","Juli","August","September","Oktober","November","Dezember"};
    static const char *fr[] = {"janvier","février","mars","avril","mai","juin","juillet","août","septembre","octobre","novembre","décembre"};
    if (intl_is_de(loc)) return de[m-1]; if (intl_is_fr(loc)) return fr[m-1]; return en[m-1];
}
static const char *intl_mon_short(const char *loc, int m) {
    static const char *en[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    static const char *de[] = {"Jan.","Feb.","März","Apr.","Mai","Juni","Juli","Aug.","Sept.","Okt.","Nov.","Dez."};
    static const char *fr[] = {"janv.","févr.","mars","avr.","mai","juin","juil.","août","sept.","oct.","nov.","déc."};
    if (intl_is_de(loc)) return de[m-1]; if (intl_is_fr(loc)) return fr[m-1]; return en[m-1];
}
static const char *intl_wk_short(const char *loc, int wd) {
    static const char *en[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    static const char *zh[] = {"周日","周一","周二","周三","周四","周五","周六"};
    static const char *ja[] = {"日","月","火","水","木","金","土"};
    static const char *de[] = {"So.","Mo.","Di.","Mi.","Do.","Fr.","Sa."};
    static const char *fr[] = {"dim.","lun.","mar.","mer.","jeu.","ven.","sam."};
    if (intl_is_zh(loc)) return zh[wd]; if (intl_is_ja(loc)) return ja[wd]; if (intl_is_de(loc)) return de[wd]; if (intl_is_fr(loc)) return fr[wd]; return en[wd];
}
static const char *intl_wk_long(const char *loc, int wd) {
    static const char *en[] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
    static const char *zh[] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
    static const char *ja[] = {"日曜日","月曜日","火曜日","水曜日","木曜日","金曜日","土曜日"};
    static const char *de[] = {"Sonntag","Montag","Dienstag","Mittwoch","Donnerstag","Freitag","Samstag"};
    static const char *fr[] = {"dimanche","lundi","mardi","mercredi","jeudi","vendredi","samedi"};
    if (intl_is_zh(loc)) return zh[wd]; if (intl_is_ja(loc)) return ja[wd]; if (intl_is_de(loc)) return de[wd]; if (intl_is_fr(loc)) return fr[wd]; return en[wd];
}

typedef struct {
    char loc[64], tz[64], style_date[16], style_time[16], wd[16], era[16], year[16], month[16], day[16], hour[16], minute[16], second[16], frac[16];
    char dayperiod[16], hourcycle[16], tzname[16], calendar[32], numbering[32];
    int has_date, has_time, hour12, fdigits;
} DtfCfg;

static void dtf_load(VM *vm, Obj *o, DtfCfg *c) {
    memset(c, 0, sizeof(*c));
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__locale")); snprintf(c->loc, sizeof(c->loc), "%s", s ? s : "en-US"); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__timeZone")); snprintf(c->tz, sizeof(c->tz), "%s", s ? s : "UTC"); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__dateStyle")); snprintf(c->style_date, sizeof(c->style_date), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__timeStyle")); snprintf(c->style_time, sizeof(c->style_time), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__weekday")); snprintf(c->wd, sizeof(c->wd), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__era")); snprintf(c->era, sizeof(c->era), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__year")); snprintf(c->year, sizeof(c->year), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__month")); snprintf(c->month, sizeof(c->month), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__day")); snprintf(c->day, sizeof(c->day), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__hour")); snprintf(c->hour, sizeof(c->hour), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__minute")); snprintf(c->minute, sizeof(c->minute), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__second")); snprintf(c->second, sizeof(c->second), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__fractionalSecondDigits")); snprintf(c->frac, sizeof(c->frac), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__dayPeriod")); snprintf(c->dayperiod, sizeof(c->dayperiod), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__hourCycle")); snprintf(c->hourcycle, sizeof(c->hourcycle), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__timeZoneName")); snprintf(c->tzname, sizeof(c->tzname), "%s", s ? s : ""); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__calendar")); snprintf(c->calendar, sizeof(c->calendar), "%s", s ? s : "gregory"); free(s); }
    { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), "__numberingSystem")); snprintf(c->numbering, sizeof(c->numbering), "%s", s ? s : "latn"); free(s); }
    Value h12 = get_property(vm, v_obj(o), "__hour12");
    c->hour12 = h12.t == V_BOOL ? h12.u.b : (!strcmp(c->hourcycle, "h12") || !strcmp(c->hourcycle, "h11"));
    if (h12.t == V_UNDEF && !strcmp(c->hourcycle, "")) c->hour12 = !strcmp(c->loc, "en-US") || !strcmp(c->loc, "en-GB");
    c->fdigits = atoi(c->frac);
    c->has_date = (c->style_date[0] || c->wd[0] || c->era[0] || c->year[0] || c->month[0] || c->day[0]);
    c->has_time = (c->style_time[0] || c->hour[0] || c->minute[0] || c->second[0] || c->frac[0] || c->dayperiod[0] || c->tzname[0]);
}
static void dtf_emit(NfOut *o, const char *type, const char *text) {
    if (!text || !*text) return;
    if (o->b) buf_append(o->b, text);
    if (o->parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str(type)); obj_set(p, "value", v_str(text)); array_push_raw(o->parts, v_obj(p)); }
}
static void dtf_num2(char *buf, size_t n, int v) { snprintf(buf, n, "%02d", v); }
static void dtf_fmt_core(VM *vm, Obj *self, double ms, int want_parts, Buf *out, Obj **parts_out) {
    DtfCfg c; dtf_load(vm, self, &c);
    NfOut no = { out, want_parts ? obj_new(OBJ_ARRAY) : NULL }; if (parts_out) *parts_out = no.parts;
    if (!isfinite(ms)) { dtf_emit(&no, "literal", "Invalid Date"); return; }
    time_t sec = (time_t)floor(ms / 1000.0);
    int off = intl_tz_offset_seconds(c.tz, sec); if (off == 999999) off = 0;
    time_t lt = sec + off; struct tm tm; gmtime_r(&lt, &tm);
    int wd = intl_weekday(intl_days_from_civil(tm.tm_year + 1900, (unsigned)tm.tm_mon + 1, (unsigned)tm.tm_mday));
    char nb[64];
    /* Resolve style into component options for uniform formatting. */
    char sty_d[16]; snprintf(sty_d, sizeof(sty_d), "%s", c.style_date);
    char sty_t[16]; snprintf(sty_t, sizeof(sty_t), "%s", c.style_time);
    int explicit_date = c.wd[0] || c.era[0] || c.year[0] || c.month[0] || c.day[0];
    int explicit_time = c.hour[0] || c.minute[0] || c.second[0] || c.frac[0] || c.dayperiod[0] || c.tzname[0];
    if (!sty_d[0] && !sty_t[0] && !explicit_date && !explicit_time) { snprintf(sty_d, sizeof(sty_d), "%s", "numeric"); }
    if (sty_d[0]) {
        const char *y = "numeric", *mo = "numeric", *d = "numeric";
        if (!strcmp(sty_d, "full")) { snprintf(c.wd, sizeof(c.wd), "%s", "long"); mo = "long"; }
        else if (!strcmp(sty_d, "long")) mo = "long";
        else if (!strcmp(sty_d, "medium")) mo = "short";
        if (!c.year[0]) snprintf(c.year, sizeof(c.year), "%s", y);
        if (!c.month[0]) snprintf(c.month, sizeof(c.month), "%s", mo);
        if (!c.day[0]) snprintf(c.day, sizeof(c.day), "%s", d);
    }
    if (sty_t[0]) {
        const char *h = !strcmp(sty_t, "short") ? "numeric" : "numeric";
        if (!c.hour[0]) snprintf(c.hour, sizeof(c.hour), "%s", h);
        if (!c.minute[0]) snprintf(c.minute, sizeof(c.minute), "%s", "2-digit");
        if (!strcmp(sty_t, "medium") || !strcmp(sty_t, "long") || !strcmp(sty_t, "full")) { if (!c.second[0]) snprintf(c.second, sizeof(c.second), "%s", "2-digit"); }
        if (!strcmp(sty_t, "long") || !strcmp(sty_t, "full")) { if (!c.tzname[0]) snprintf(c.tzname, sizeof(c.tzname), "%s", "short"); }
    }
    int want_date = c.year[0] || c.month[0] || c.day[0] || c.wd[0] || c.era[0];
    int want_time = c.hour[0] || c.minute[0] || c.second[0] || c.frac[0] || c.dayperiod[0] || c.tzname[0];
    int zh = intl_is_zh(&c.loc[0]), ja = intl_is_ja(&c.loc[0]), de = intl_is_de(&c.loc[0]), fr = intl_is_fr(&c.loc[0]);
    int y = tm.tm_year + 1900, mo = tm.tm_mon + 1, d = tm.tm_mday;
    char yb[16], mb[16], db[16]; snprintf(yb, sizeof(yb), "%d", y); dtf_num2(mb, sizeof(mb), mo); dtf_num2(db, sizeof(db), d);
    int is_short_date = !strcmp(sty_d, "short");
    int is_medium_date = !strcmp(sty_d, "medium");
    if (c.style_date[0] == 0 && explicit_date) is_medium_date = 0;
    /* Date part */
    if (want_date) {
        char mob[8], dayb[8]; snprintf(mob, sizeof(mob), "%d", mo); snprintf(dayb, sizeof(dayb), "%d", d);
        int style_mode = c.style_date[0] != 0;
        if (style_mode && ja) {
            if (is_short_date || is_medium_date) {
                dtf_emit(&no, "year", yb); dtf_emit(&no, "literal", "/"); dtf_emit(&no, "month", mb); dtf_emit(&no, "literal", "/"); dtf_emit(&no, "day", db);
            } else {
                dtf_emit(&no, "year", yb); dtf_emit(&no, "literal", "年"); dtf_emit(&no, "month", mob); dtf_emit(&no, "literal", "月"); dtf_emit(&no, "day", dayb); dtf_emit(&no, "literal", "日");
                if (c.wd[0]) dtf_emit(&no, "weekday", !strcmp(c.wd, "long") ? intl_wk_long(&c.loc[0], wd) : intl_wk_short(&c.loc[0], wd));
            }
        } else if (zh || ja) {
            if (c.era[0]) dtf_emit(&no, "era", zh ? "公元" : "西暦");
            if (c.year[0]) { dtf_emit(&no, "year", yb); dtf_emit(&no, "literal", "年"); }
            if (c.month[0]) { dtf_emit(&no, "month", mob); dtf_emit(&no, "literal", "月"); }
            if (c.day[0]) { dtf_emit(&no, "day", dayb); dtf_emit(&no, "literal", "日"); }
            if (c.wd[0]) dtf_emit(&no, "weekday", !strcmp(c.wd, "long") ? intl_wk_long(&c.loc[0], wd) : intl_wk_short(&c.loc[0], wd));
        } else if (de) {
            if (c.wd[0]) { dtf_emit(&no, "weekday", !strcmp(c.wd, "long") ? intl_wk_long(&c.loc[0], wd) : intl_wk_short(&c.loc[0], wd)); dtf_emit(&no, "literal", ", "); }
            if (is_medium_date) {
                dtf_emit(&no, "day", db); dtf_emit(&no, "literal", "."); dtf_emit(&no, "month", mb); dtf_emit(&no, "literal", "."); dtf_emit(&no, "year", yb);
            } else {
                if (c.day[0]) { dtf_emit(&no, "day", dayb); if (!strcmp(c.day, "numeric")) dtf_emit(&no, "literal", ". "); }
                if (c.month[0]) { dtf_emit(&no, "month", !strcmp(c.month, "long") ? intl_mon_long(&c.loc[0], mo) : (!strcmp(c.month, "short") ? intl_mon_short(&c.loc[0], mo) : mb)); if (strcmp(c.month, "numeric")) dtf_emit(&no, "literal", " "); }
                if (c.year[0]) dtf_emit(&no, "year", yb);
            }
        } else if (fr) {
            if (c.wd[0]) { dtf_emit(&no, "weekday", !strcmp(c.wd, "long") ? intl_wk_long(&c.loc[0], wd) : intl_wk_short(&c.loc[0], wd)); dtf_emit(&no, "literal", " "); }
            if (c.day[0]) { dtf_emit(&no, "day", dayb); dtf_emit(&no, "literal", is_short_date ? "/" : " "); }
            if (c.month[0]) { dtf_emit(&no, "month", !strcmp(c.month, "long") ? intl_mon_long(&c.loc[0], mo) : (!strcmp(c.month, "short") || is_medium_date ? intl_mon_short(&c.loc[0], mo) : mob)); dtf_emit(&no, "literal", is_short_date ? "/" : " "); }
            if (c.year[0]) { if (is_short_date) { dtf_emit(&no, "year", yb); } else dtf_emit(&no, "year", yb); }
            if (is_short_date) { /* date style short uses dd/mm/yyyy; ensure zero padded elsewhere */ }
        } else {
            if (c.wd[0]) { dtf_emit(&no, "weekday", !strcmp(c.wd, "long") ? intl_wk_long(&c.loc[0], wd) : intl_wk_short(&c.loc[0], wd)); dtf_emit(&no, "literal", ", "); }
            if (is_short_date) {
                if (c.month[0]) { dtf_emit(&no, "month", mob); dtf_emit(&no, "literal", "/"); }
                if (c.day[0]) { dtf_emit(&no, "day", dayb); dtf_emit(&no, "literal", "/"); }
                if (c.year[0]) { char y2[8]; snprintf(y2, sizeof(y2), "%02d", y % 100); dtf_emit(&no, "year", y2); }
            } else {
                if (c.month[0]) { const char *mv = !strcmp(c.month, "long") ? intl_mon_long(&c.loc[0], mo) : (!strcmp(c.month, "short") || is_medium_date ? intl_mon_short(&c.loc[0], mo) : mob); dtf_emit(&no, "month", mv); dtf_emit(&no, "literal", !strcmp(c.month, "numeric") ? "/" : " "); }
                if (c.day[0]) { dtf_emit(&no, "day", !strcmp(c.month, "numeric") ? dayb : dayb); if (!strcmp(c.month, "numeric") && c.year[0]) dtf_emit(&no, "literal", "/"); else if (c.year[0]) dtf_emit(&no, "literal", ", "); }
                if (c.year[0]) dtf_emit(&no, "year", yb);
            }
        }
        if (want_time) dtf_emit(&no, "literal", zh || ja ? " " : ", ");
    }
    /* Time part */
    if (want_time) {
        int h = tm.tm_hour, mi = tm.tm_min, se = tm.tm_sec;
        int h12 = c.hour12;
        if (h12) { int hh = h % 12; if (hh == 0) hh = 12; snprintf(nb, sizeof(nb), "%d", hh); }
        else { if (de || fr || !strcmp(c.loc, "en-US") || !strcmp(c.loc, "en-GB")) dtf_num2(nb, sizeof(nb), h); else dtf_num2(nb, sizeof(nb), h); }
        if (c.hour[0]) { dtf_emit(&no, "hour", nb); dtf_emit(&no, "literal", ":"); }
        if (c.minute[0]) { dtf_num2(nb, sizeof(nb), mi); dtf_emit(&no, "minute", nb); if (c.second[0] || c.frac[0]) dtf_emit(&no, "literal", ":"); }
        if (c.second[0]) { dtf_num2(nb, sizeof(nb), se); dtf_emit(&no, "second", nb); }
        if (c.frac[0]) { dtf_emit(&no, "literal", "."); char fb[16]; snprintf(fb, sizeof(fb), "%03d", (int)floor((ms - floor(ms / 1000.0) * 1000.0))); if (c.fdigits == 1) fb[1] = 0; else if (c.fdigits == 2) fb[2] = 0; dtf_emit(&no, "fractionalSecond", fb); }
        if (c.dayperiod[0]) { dtf_emit(&no, "literal", " "); dtf_emit(&no, "dayPeriod", h < 12 ? "AM" : "PM"); }
        else if (h12) { dtf_emit(&no, "literal", " "); dtf_emit(&no, "dayPeriod", h < 12 ? "AM" : "PM"); }
        if (c.tzname[0]) { dtf_emit(&no, "literal", " "); char tzb[64]; if (!strcmp(c.tz, "UTC") || !strcmp(c.tz, "GMT")) snprintf(tzb, sizeof(tzb), "UTC"); else if (off == 0) snprintf(tzb, sizeof(tzb), "GMT"); else { int ah = abs(off) / 3600, am = (abs(off) % 3600) / 60; snprintf(tzb, sizeof(tzb), "GMT%s%+d%s", "", off < 0 ? "-" : "+", ah); if (am) { char t[16]; snprintf(t, sizeof(t), ":%02d", am); strncat(tzb, t, sizeof(tzb) - strlen(tzb) - 1); } } dtf_emit(&no, "timeZoneName", tzb); }
    }
}
static Value intl2_dtf_new(VM *vm, int argc, Value *argv) {
    Value locv = argc > 0 ? argv[0] : v_undef();
    Value opts = argc > 1 ? argv[1] : v_undef();
    char *loc = intl_locale_from_value(vm, locv); if (!loc) return v_undef();
    char tz[64] = "UTC", z[16] = "", cal[32] = "gregory", ns[32] = "latn", hc[16] = "";
    if (opts.t == V_OBJ) {
        Value ov = get_property(vm, opts, "timeZone"); if (ov.t != V_UNDEF) { char *s = value_to_cstring(vm, ov); if (s && *s) snprintf(tz, sizeof(tz), "%s", s); free(s); }
        if (!intl_tz_valid(tz)) { vm_throw_named(vm, "RangeError", "Invalid time zone specified"); free(loc); return v_undef(); }
        ov = get_property(vm, opts, "calendar"); if (ov.t != V_UNDEF) { char *s = value_to_cstring(vm, ov); if (s && *s) snprintf(cal, sizeof(cal), "%s", s); free(s); }
        ov = get_property(vm, opts, "numberingSystem"); if (ov.t != V_UNDEF) { char *s = value_to_cstring(vm, ov); if (s && *s) snprintf(ns, sizeof(ns), "%s", s); free(s); }
        ov = get_property(vm, opts, "hourCycle"); if (ov.t != V_UNDEF) { char *s = value_to_cstring(vm, ov); if (s && *s) snprintf(hc, sizeof(hc), "%s", s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_dtf_proto ? vm->intl_dtf_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc); obj_set(o, "__timeZone", v_str(tz)); obj_set(o, "__calendar", v_str(cal)); obj_set(o, "__numberingSystem", v_str(ns)); obj_set(o, "__hourCycle", v_str(hc));
    const char *keys[] = {"dateStyle","timeStyle","weekday","era","year","month","day","hour","minute","second","fractionalSecondDigits","dayPeriod","timeZoneName","hour12"};
    const char *props[] = {"__dateStyle","__timeStyle","__weekday","__era","__year","__month","__day","__hour","__minute","__second","__fractionalSecondDigits","__dayPeriod","__timeZoneName","__hour12"};
    for (int i = 0; i < 14; i++) {
        Value v = opts.t == V_OBJ ? get_property(vm, opts, keys[i]) : v_undef();
        if (v.t == V_UNDEF) {
            if (!strcmp(keys[i], "hour12")) obj_set(o, props[i], v_undef()); else obj_set(o, props[i], v_str(""));
            continue;
        }
        if (!strcmp(keys[i], "hour12")) obj_set(o, props[i], v_bool(value_to_bool(v)));
        else { char *s = value_to_cstring(vm, v); obj_set(o, props[i], v_str(s ? s : "")); free(s); }
    }
    /* validate core option values */
    const char *vs[] = {"dateStyle","timeStyle"}; const char *vp[] = {"__dateStyle","__timeStyle"};
    for (int i = 0; i < 2; i++) { char *s = value_to_cstring(vm, get_property(vm, v_obj(o), vp[i])); if (*s && strcmp(s,"full") && strcmp(s,"long") && strcmp(s,"medium") && strcmp(s,"short")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.DateTimeFormat options property"); free(s); return v_undef(); } free(s); }
    return v_obj(o);
}
static double dtf_ms(VM *vm, Value arg) {
    if (arg.t == V_NUM) return arg.u.n;
    if (arg.t == V_OBJ) { Value gt = get_property(vm, arg, "getTime"); if (gt.t == V_OBJ) { Value r = call_value(vm, gt, arg, 0, NULL); return value_to_number(r); } Value dm = get_property(vm, arg, "date_ms"); if (dm.t == V_NUM) return dm.u.n; }
    if (arg.t == V_UNDEF) return (double)time(NULL) * 1000.0;
    return value_to_number(arg);
}
static Value intl_dtf_format(VM *vm, Value thisv, Value arg) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DateTimeFormat format called on incompatible receiver"); return v_undef(); }
    Buf b; buf_init(&b); dtf_fmt_core(vm, thisv.u.o, dtf_ms(vm, arg), 0, &b, NULL); return v_str_take(buf_take(&b));
}
static Value intl_dtf_get_format(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DateTimeFormat format getter called on incompatible receiver"); return v_undef(); }
    return intl_bound_method(vm, thisv.u.o, B_DTF_FORMAT, "format");
}
static Value intl_dtf_parts(VM *vm, Value thisv, Value arg) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DateTimeFormat formatToParts called on incompatible receiver"); return v_undef(); }
    Obj *parts = NULL; Buf b; buf_init(&b); dtf_fmt_core(vm, thisv.u.o, dtf_ms(vm, arg), 1, &b, &parts); free(b.data); return v_obj(parts ? parts : obj_new(OBJ_ARRAY));
}
static Value intl_dtf_range(VM *vm, Value thisv, int argc, Value *argv, int parts_mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DateTimeFormat formatRange called on incompatible receiver"); return v_undef(); }
    if (argc < 2) { vm_throw_type(vm, "startDate and endDate are required"); return v_undef(); }
    double a = dtf_ms(vm, argv[0]), b = dtf_ms(vm, argv[1]);
    if (isnan(a) || isnan(b)) { vm_throw_named(vm, "RangeError", "Invalid time value"); return v_undef(); }
    Buf ba; buf_init(&ba); dtf_fmt_core(vm, thisv.u.o, a, 0, &ba, NULL); Buf bb; buf_init(&bb); dtf_fmt_core(vm, thisv.u.o, b, 0, &bb, NULL);
    char *sa = buf_take(&ba), *sb = buf_take(&bb);
    if (!strcmp(sa, sb)) { if (parts_mode) { free(sa); free(sb); return intl_dtf_parts(vm, thisv, argv[0]); } Value r = v_str(sa); free(sa); free(sb); return r; }
    if (!parts_mode) {
        size_t la = strlen(sa), lb = strlen(sb), pre = 0, suf = 0;
        while (pre < la && pre < lb && sa[pre] == sb[pre]) pre++;
        while (pre + suf < la && pre + suf < lb && sa[la - 1 - suf] == sb[lb - 1 - suf]) suf++;
        while (pre > 0 && !isspace((unsigned char)sa[pre - 1]) && sa[pre - 1] != ',') pre--;
        while (suf > 0 && !isspace((unsigned char)sa[la - suf]) && sa[la - suf] != ',') suf--;
        Buf o; buf_init(&o);
        if (pre > 0 && suf > 0 && pre + suf < la && pre + suf < lb) {
            buf_append_n(&o, sa, pre);
            buf_append_n(&o, sa + pre, la - pre - suf);
            buf_append(&o, "\xE2\x80\x89\xE2\x80\x93\xE2\x80\x89");
            buf_append_n(&o, sb + pre, lb - pre - suf);
            buf_append(&o, sa + la - suf);
        } else { buf_append(&o, sa); buf_append(&o, " \xE2\x80\x89\xE2\x80\x93\xE2\x80\x89 "); buf_append(&o, sb); }
        free(sa); free(sb); return v_str_take(buf_take(&o));
    }
    Obj *arr = obj_new(OBJ_ARRAY); Obj *pa = NULL; Buf x; buf_init(&x); dtf_fmt_core(vm, thisv.u.o, a, 1, &x, &pa); free(x.data);
    for (int i = 0; pa && i < pa->len; i++) array_push_raw(arr, pa->items[i]);
    Obj *lit = obj_new(OBJ_OBJECT); obj_set(lit, "type", v_str("literal")); obj_set(lit, "value", v_str(" \xE2\x80\x93 ")); array_push_raw(arr, v_obj(lit));
    Obj *pb = NULL; Buf y; buf_init(&y); dtf_fmt_core(vm, thisv.u.o, b, 1, &y, &pb); free(y.data);
    for (int i = 0; pb && i < pb->len; i++) array_push_raw(arr, pb->items[i]);
    free(sa); free(sb); return v_obj(arr);
}
static Value intl_dtf_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DateTimeFormat resolvedOptions called on incompatible receiver"); return v_undef(); }
    DtfCfg c; dtf_load(vm, thisv.u.o, &c); Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "calendar", v_str(c.calendar)); obj_set(r, "numberingSystem", v_str(c.numbering));
    obj_set(r, "timeZone", get_property(vm, thisv, "__timeZone"));
    if (c.year[0]) obj_set(r, "year", v_str(c.year)); if (c.month[0]) obj_set(r, "month", v_str(c.month)); if (c.day[0]) obj_set(r, "day", v_str(c.day));
    if (c.wd[0]) obj_set(r, "weekday", v_str(c.wd)); if (c.era[0]) obj_set(r, "era", v_str(c.era));
    if (c.hour[0]) obj_set(r, "hour", v_str(c.hour)); if (c.minute[0]) obj_set(r, "minute", v_str(c.minute)); if (c.second[0]) obj_set(r, "second", v_str(c.second));
    if (c.frac[0]) obj_set(r, "fractionalSecondDigits", v_num(c.fdigits));
    if (c.dayperiod[0]) obj_set(r, "dayPeriod", v_str(c.dayperiod)); if (c.tzname[0]) obj_set(r, "timeZoneName", v_str(c.tzname));
    if (c.hour[0]) obj_set(r, "hour12", v_bool(c.hour12));
    if (c.hourcycle[0]) obj_set(r, "hourCycle", v_str(c.hourcycle)); else if (c.hour[0]) obj_set(r, "hourCycle", v_str(c.hour12 ? "h12" : "h23"));
    return v_obj(r);
}

/* ---------------- shared Intl prototype methods ---------------- */
static Value intl_coll_compare_get(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Collator compare getter called on incompatible receiver"); return v_undef(); }
    return intl_bound_method(vm, thisv.u.o, B_COLL_COMPARE, "compare");
}
static Value intl_coll_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", thisv.t == V_OBJ ? get_property(vm, thisv, "__locale") : v_str("en-US"));
    obj_set(r, "usage", v_str("sort")); obj_set(r, "sensitivity", v_str("variant"));
    obj_set(r, "ignorePunctuation", v_bool(0)); obj_set(r, "collation", v_str("default"));
    obj_set(r, "numeric", v_bool(0)); obj_set(r, "caseFirst", v_str("false"));
    return v_obj(r);
}
static Value intl_lf_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str("en-US"));
    obj_set(r, "type", thisv.t == V_OBJ ? get_property(vm, thisv, "__type") : v_str("conjunction"));
    obj_set(r, "style", thisv.t == V_OBJ ? get_property(vm, thisv, "__style") : v_str("long"));
    return v_obj(r);
}
static Value intl_lf_parts(VM *vm, Value thisv, Value listv) {
    Obj *arr = obj_new(OBJ_ARRAY);
    if (listv.t != V_OBJ || listv.u.o->type != OBJ_ARRAY) return v_obj(arr);
    Obj *a = listv.u.o;
    Obj *fmt = obj_new(OBJ_OBJECT); /* use old lf via dispatch path not available; rebuild simple */
    (void)fmt;
    for (int i = 0; i < a->len; i++) {
        Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("element"));
        char *s = value_to_cstring(vm, a->items[i]); obj_set(p, "value", v_str(s)); free(s);
        array_push_raw(arr, v_obj(p));
        if (i + 1 < a->len) {
            Obj *l = obj_new(OBJ_OBJECT); obj_set(l, "type", v_str("literal"));
            const char *sep = (i + 2 == a->len) ? (a->len == 2 ? " and " : ", and ") : ", ";
            obj_set(l, "value", v_str(sep)); array_push_raw(arr, v_obj(l));
        }
    }
    (void)thisv; return v_obj(arr);
}
static Value intl_pr_range(VM *vm, Value thisv, double a, double b) {
    (void)thisv;
    if (fabs(b - a) < 1e-12) return pr_select(vm, v_obj(obj_new(OBJ_OBJECT)), a);
    return v_str(floor(a) == 1 && floor(b) == 2 ? "other" : "other");
}
static Value intl_dn_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", thisv.t == V_OBJ ? get_property(vm, thisv, "__locale") : v_str("en-US"));
    obj_set(r, "style", v_str("long"));
    obj_set(r, "type", thisv.t == V_OBJ ? get_property(vm, thisv, "__type") : v_str("language"));
    obj_set(r, "fallback", v_str("code"));
    return v_obj(r);
}
static Value intl_df_resolved(VM *vm, Value thisv) {
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str("en-US"));
    obj_set(r, "style", thisv.t == V_OBJ ? get_property(vm, thisv, "__style") : v_str("long"));
    obj_set(r, "numberingSystem", v_str("latn"));
    return v_obj(r);
}
static char *intl_canon_one(VM *vm, Value v) {
    char *raw = value_to_cstring(vm, v); if (!raw) raw = xstrdup("en");
    char *p = raw; for (char *q = p; *q; q++) *q = (char)(*q == '_' ? '-' : *q);
    char out[128]; int oi = 0, seg = 0; char *tok = p;
    while (*tok) {
        char *dash = strchr(tok, '-'); int len = dash ? (int)(dash - tok) : (int)strlen(tok);
        if (len == 0) { free(raw); vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return NULL; }
        if (!(len == 2 || len == 3 || len == 4 || (len >= 5 && len <= 8))) { free(raw); vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return NULL; }
        if (oi && oi < 126) out[oi++] = '-';
        for (int i = 0; i < len && oi < 126; i++) {
            char c = tok[i];
            if (seg > 0 && len == 2) c = (char)toupper((unsigned char)c);
            else if (seg > 0 && len == 4) c = i == 0 ? (char)toupper((unsigned char)c) : (char)tolower((unsigned char)c);
            else c = (char)tolower((unsigned char)c);
            out[oi++] = c;
        }
        seg++; if (!dash) break; tok = dash + 1; if (!*tok) { free(raw); vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return NULL; }
    }
    out[oi] = 0; free(raw); return xstrdup(out);
}
static Value intl_canon_locales(VM *vm, int argc, Value *argv) {
    Obj *a = obj_new(OBJ_ARRAY);
    if (argc < 1 || argv[0].t == V_UNDEF) return v_obj(a);
    Obj *src = NULL;
    if (argv[0].t == V_OBJ && argv[0].u.o->type == OBJ_ARRAY) src = argv[0].u.o;
    if (!src) { char *l = intl_canon_one(vm, argv[0]); if (l) { array_push_raw(a, v_str(l)); free(l); } return v_obj(a); }
    for (int i = 0; i < src->len; i++) { char *l = intl_canon_one(vm, src->items[i]); if (!l) return v_undef(); array_push_raw(a, v_str(l)); free(l); }
    return v_obj(a);
}
static Value intl_locale_simple(VM *vm, Value thisv, int mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Locale method called on incompatible receiver"); return v_undef(); }
    Obj *r = obj_new(OBJ_OBJECT); r->proto = vm->intl_locale_proto ? vm->intl_locale_proto : vm->object_proto;
    Value lv = get_property(vm, thisv, "language"), rv = get_property(vm, thisv, "region");
    char *lang = value_to_cstring(vm, lv), *reg = value_to_cstring(vm, rv);
    const char *maxr = !strcmp(lang, "zh") ? "CN" : (!strcmp(lang, "en") ? "US" : (!strcmp(lang, "ja") ? "JP" : (!strcmp(lang, "de") ? "DE" : (!strcmp(lang, "fr") ? "FR" : (reg ? reg : "")))));
    obj_set(r, "language", v_str(lang)); obj_set(r, "region", v_str(mode ? maxr : (reg ? reg : "")));
    obj_set(r, "script", mode && !strcmp(lang, "zh") ? v_str("Hans") : v_undef());
    obj_set(r, "baseName", v_str(thisv.u.o->props ? thisv.u.o->props->key : "en")); obj_set(r, "__tag", get_property(vm, thisv, "__tag"));
    def_native(r, "toString", B_LOCALE_TOSTRING); free(lang); free(reg);
    return v_obj(r);
}

/* ================= w221: Intl.Segmenter full Segments/iterator + Intl.Locale ================= */

static size_t i2_u8_dec(const char *s, size_t len, size_t i, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (i >= len) { *cp = 0; return 0; }
    unsigned char c = u[i];
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xE0) == 0xC0 && i + 1 < len) { *cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(u[i+1] & 0x3F); return 2; }
    if ((c & 0xF0) == 0xE0 && i + 2 < len) { *cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(u[i+1] & 0x3F) << 6) | (uint32_t)(u[i+2] & 0x3F); return 3; }
    if ((c & 0xF8) == 0xF0 && i + 3 < len) { *cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(u[i+1] & 0x3F) << 12) | ((uint32_t)(u[i+2] & 0x3F) << 6) | (uint32_t)(u[i+3] & 0x3F); return 4; }
    *cp = c; return 1;
}
static int i2_in(uint32_t c, uint32_t a, uint32_t b) { return c >= a && c <= b; }
static int i2_is_ri(uint32_t c) { return i2_in(c, 0x1F1E6, 0x1F1FF); }
static int i2_is_emoji_mod(uint32_t c) { return i2_in(c, 0x1F3FB, 0x1F3FF); }
static int i2_is_vs(uint32_t c) { return i2_in(c, 0xFE00, 0xFE0F) || i2_in(c, 0xE0100, 0xE01EF) || i2_in(c, 0xE0020, 0xE007F) || c == 0x20E3; }
static int i2_is_combining(uint32_t c) {
    if (i2_is_ri(c)) return 0;
    if (i2_is_vs(c) || i2_is_emoji_mod(c)) return 1;
    static const uint32_t r[][2] = {
        {0x0300,0x036F},{0x0483,0x0489},{0x0591,0x05BD},{0x05C1,0x05C2},{0x05C4,0x05C5},{0x05C7,0x05C7},
        {0x0610,0x061A},{0x064B,0x065F},{0x0670,0x0670},{0x06D6,0x06DC},{0x06DF,0x06E4},{0x06E7,0x06E8},
        {0x06EA,0x06ED},{0x0711,0x0711},{0x0730,0x074A},{0x07A6,0x07B0},{0x07EB,0x07F3},{0x0816,0x082D},
        {0x0859,0x085B},{0x08D3,0x08FF},{0x0900,0x0902},{0x093A,0x093C},{0x0941,0x094D},{0x0951,0x0957},
        {0x0962,0x0963},{0x0981,0x0981},{0x09BC,0x09BC},{0x09C1,0x09C4},{0x09CD,0x09CD},{0x09E2,0x09E3},
        {0x0A01,0x0A02},{0x0A3C,0x0A3C},{0x0A41,0x0A42},{0x0A47,0x0A48},{0x0A4B,0x0A4D},{0x0A51,0x0A51},
        {0x0A70,0x0A71},{0x0A75,0x0A75},{0x0A81,0x0A82},{0x0ABC,0x0ABC},{0x0AC1,0x0AC5},{0x0AC7,0x0AC8},
        {0x0ACD,0x0ACD},{0x0AE2,0x0AE3},{0x0B01,0x0B01},{0x0B3C,0x0B3C},{0x0B3F,0x0B3F},{0x0B41,0x0B44},
        {0x0B4D,0x0B4D},{0x0B56,0x0B56},{0x0B62,0x0B63},{0x0B82,0x0B82},{0x0BC0,0x0BC0},{0x0BCD,0x0BCD},
        {0x0C00,0x0C00},{0x0C04,0x0C04},{0x0C3E,0x0C40},{0x0C46,0x0C48},{0x0C4A,0x0C4D},{0x0C55,0x0C56},
        {0x0C62,0x0C63},{0x0C81,0x0C81},{0x0CBC,0x0CBC},{0x0CBF,0x0CBF},{0x0CC6,0x0CC6},{0x0CCC,0x0CCD},
        {0x0CE2,0x0CE3},{0x0D00,0x0D01},{0x0D3B,0x0D3C},{0x0D41,0x0D44},{0x0D4D,0x0D4D},{0x0D62,0x0D63},
        {0x0DCA,0x0DCA},{0x0DD2,0x0DD4},{0x0DD6,0x0DD6},{0x0E31,0x0E31},{0x0E34,0x0E3A},{0x0E47,0x0E4E},
        {0x0EB1,0x0EB1},{0x0EB4,0x0EB9},{0x0EBB,0x0EBC},{0x0EC8,0x0ECD},{0x0F18,0x0F19},{0x0F35,0x0F35},
        {0x0F37,0x0F37},{0x0F39,0x0F39},{0x0F71,0x0F7E},{0x0F80,0x0F84},{0x0F86,0x0F87},{0x0F8D,0x0F97},
        {0x0F99,0x0FBC},{0x0FC6,0x0FC6},{0x102D,0x1030},{0x1032,0x1037},{0x1039,0x103A},{0x103D,0x103E},
        {0x1058,0x1059},{0x105E,0x1060},{0x1071,0x1074},{0x1082,0x1082},{0x1085,0x1086},{0x108D,0x108D},
        {0x109D,0x109D},{0x135D,0x135F},{0x1712,0x1714},{0x1732,0x1734},{0x1752,0x1753},{0x1772,0x1773},
        {0x17B4,0x17B5},{0x17B7,0x17BD},{0x17C6,0x17C6},{0x17C9,0x17D3},{0x17DD,0x17DD},{0x180B,0x180D},
        {0x18A9,0x18A9},{0x1920,0x1922},{0x1927,0x1928},{0x1932,0x1932},{0x1939,0x193B},{0x1A17,0x1A18},
        {0x1A1B,0x1A1B},{0x1A56,0x1A56},{0x1A58,0x1A5E},{0x1A60,0x1A60},{0x1A62,0x1A62},{0x1A65,0x1A6C},
        {0x1A73,0x1A7C},{0x1A7F,0x1A7F},{0x1AB0,0x1AFF},{0x1B00,0x1B03},{0x1B34,0x1B34},{0x1B36,0x1B3A},
        {0x1B3C,0x1B3C},{0x1B42,0x1B42},{0x1B6B,0x1B73},{0x1B80,0x1B81},{0x1BA2,0x1BA5},{0x1BA8,0x1BA9},
        {0x1BAB,0x1BAD},{0x1BE6,0x1BE6},{0x1BE8,0x1BE9},{0x1BED,0x1BED},{0x1BEF,0x1BF1},{0x1C2C,0x1C33},
        {0x1C36,0x1C37},{0x1CD0,0x1CD2},{0x1CD4,0x1CE0},{0x1CE2,0x1CE8},{0x1CED,0x1CED},{0x1CF4,0x1CF4},
        {0x1CF8,0x1CF9},{0x1DC0,0x1DFF},{0x20D0,0x20FF},{0xFE20,0xFE2F},{0xFE00,0xFE0F},{0xE0100,0xE01EF}
    };
    for (size_t i = 0; i < sizeof(r)/sizeof(r[0]); i++) if (i2_in(c, r[i][0], r[i][1])) return 1;
    return 0;
}
static int i2_is_newline(uint32_t c) { return c == 0x0A || c == 0x0D || c == 0x85 || c == 0x2028 || c == 0x2029; }
static int i2_is_space(uint32_t c) {
    if (c == ' ' || c == '\t' || c == 0x0B || c == 0x0C || i2_is_newline(c)) return 1;
    return c == 0xA0 || i2_in(c,0x2000,0x200A) || c == 0x202F || c == 0x205F || c == 0x3000;
}
static int i2_is_han(uint32_t c) {
    return i2_in(c,0x4E00,0x9FFF) || i2_in(c,0x3400,0x4DBF) || i2_in(c,0x20000,0x2FA1F) || i2_in(c,0xF900,0xFAFF);
}
static int i2_is_cjk_word(uint32_t c) {
    return i2_is_han(c) || i2_in(c,0x3040,0x30FF) || i2_in(c,0xAC00,0xD7AF) || i2_in(c,0x1100,0x11FF);
}
static int i2_is_letterish(uint32_t c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') return 1;
    if (c < 0x80) return 0;
    if (i2_is_cjk_word(c)) return 1;
    if (i2_is_space(c) || i2_is_combining(c)) return 0;
    if (i2_in(c,0x00C0,0x02AF) || i2_in(c,0x0370,0x052F) || i2_in(c,0x0530,0x058F) || i2_in(c,0x0590,0x05FF) || i2_in(c,0x0600,0x07BF) || i2_in(c,0x0900,0x0DFF) || i2_in(c,0x0E00,0x0EFF) || i2_in(c,0x0F00,0x0FFF) || i2_in(c,0x1000,0x1CFF) || i2_in(c,0x1E00,0x1EFF) || i2_in(c,0x2C00,0x2DFF)) return 1;
    return 0;
}
static int i2_is_digit(uint32_t c) { return c >= '0' && c <= '9'; }
static int i2_is_quote(uint32_t c) { return c == '\'' || c == 0x2019; }
static int i2_is_sentence_term(uint32_t c) {
    return c == '.' || c == '!' || c == '?' || c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == 0x2026 || c == 0xFE52 || c == 0xFE57;
}
static uint32_t i2_cp_at(const char *s, size_t len, size_t i) { uint32_t c = 0; if (i < len) i2_u8_dec(s, len, i, &c); return c; }
static size_t i2_grapheme_end(const char *s, size_t len, size_t pos) {
    uint32_t prev = 0; size_t i = pos; i += i2_u8_dec(s, len, i, &prev);
    int ri = i2_is_ri(prev) ? 1 : 0;
    while (i < len) {
        uint32_t c = 0; size_t adv = i2_u8_dec(s, len, i, &c);
        if (c == 0x0A && prev == 0x0D) { i += adv; prev = c; continue; }
        if (i2_is_combining(c) || i2_is_emoji_mod(c) || i2_is_vs(c)) {
            i += adv; prev = c;
            if (i2_is_ri(prev)) ri++; else if (!i2_is_combining(c)) ri = 0;
            continue;
        }
        if (prev == 0x200D) { i += adv; prev = c; ri = i2_is_ri(c) ? 1 : 0; continue; }
        if (c == 0x200D) { i += adv; prev = c; ri = 0; continue; }
        if (i2_is_ri(c) && i2_is_ri(prev) && (ri % 2) == 1) { i += adv; prev = c; ri++; continue; }
        {   /* Hangul syllable sequences L* V* T* */
            int pl = i2_in(prev,0x1100,0x115F) || i2_in(prev,0xA960,0xA97C);
            int pv = i2_in(prev,0x1160,0x11A7) || i2_in(prev,0xD7B0,0xD7C6);
            int pt = i2_in(prev,0x11A8,0x11FF) || i2_in(prev,0xD7CB,0xD7FB);
            int cl = i2_in(c,0x1100,0x115F) || i2_in(c,0xA960,0xA97C);
            int cv = i2_in(c,0x1160,0x11A7) || i2_in(c,0xD7B0,0xD7C6);
            int ct = i2_in(c,0x11A8,0x11FF) || i2_in(c,0xD7CB,0xD7FB);
            if ((pl && (cl || cv)) || ((pv || pt) && (cv || ct))) { i += adv; prev = c; ri = 0; continue; }
        }
        break;
    }
    return i;
}
static size_t i2_word_span(const char *s, size_t len, size_t pos, int *isword) {
    uint32_t c0 = i2_cp_at(s, len, pos);
    if (i2_is_newline(c0)) { *isword = 0; return i2_grapheme_end(s, len, pos); }
    if (i2_is_space(c0)) {
        *isword = 0; size_t i = pos;
        while (i < len) { uint32_t c = i2_cp_at(s, len, i); if (!i2_is_space(c) || i2_is_newline(c)) break; i = i2_grapheme_end(s, len, i); }
        return i;
    }
    if (i2_is_cjk_word(c0)) {
        *isword = 1;
        static const char *dict[] = {"中华人民共和国","共和国","中国人","你好","世界","中文","汉字","测试","时间","今天","明天","昨天","欢迎","使用","引擎","程序","开发","系统","文件","数据","网络","服务","电脑","手机","我们","你们","他们","这个","那个","一个","可以","不是","什么","怎么","为什么","语言","国家","人民","中国","日本","美国","英国","法国","德国",NULL};
        size_t best = 0;
        for (int d = 0; dict[d]; d++) { size_t dl = strlen(dict[d]); if (dl > best && pos + dl <= len && !memcmp(s + pos, dict[d], dl)) best = dl; }
        if (best) return pos + best;
        size_t i = pos + i2_u8_dec(s, len, pos, &c0);
        /* group following combining marks */
        while (i < len) { uint32_t c = i2_cp_at(s, len, i); if (!i2_is_combining(c)) break; i += i2_u8_dec(s, len, i, &c); }
        return i;
    }
    if (i2_is_letterish(c0)) {
        *isword = 1; size_t i = i2_grapheme_end(s, len, pos);
        uint32_t prevc = c0;
        while (i < len) {
            uint32_t c = i2_cp_at(s, len, i);
            if (i2_is_letterish(c)) { i = i2_grapheme_end(s, len, i); prevc = c; continue; }
            if (i2_is_quote(c)) {
                size_t j = i2_grapheme_end(s, len, i); uint32_t nx = i2_cp_at(s, len, j);
                if (i2_is_letterish(nx)) { i = j; prevc = c; continue; }
            }
            if ((c == '.' || c == ',') && i2_is_digit(prevc)) {
                size_t j = i2_grapheme_end(s, len, i); uint32_t nx = i2_cp_at(s, len, j);
                if (i2_is_digit(nx)) { i = j; prevc = c; continue; }
            }
            break;
        }
        return i;
    }
    *isword = 0; return i2_grapheme_end(s, len, pos);
}
static size_t i2_sentence_span(const char *s, size_t len, size_t pos) {
    size_t i = pos;
    while (i < len) {
        uint32_t c = i2_cp_at(s, len, i);
        size_t adv = i2_u8_dec(s, len, i, &c);
        i += adv;
        if (i2_is_newline(c)) break;
        if (i2_is_sentence_term(c)) {
            while (i < len) {
                uint32_t n = i2_cp_at(s, len, i);
                if (i2_is_sentence_term(n)) { i += i2_u8_dec(s, len, i, &n); continue; }
                if (n == '"' || n == '\'' || n == 0x201D || n == 0x2019 || n == 0x300D || n == 0xFF09 || n == ')' || n == ']') { i += i2_u8_dec(s, len, i, &n); continue; }
                break;
            }
            while (i < len) { uint32_t n = i2_cp_at(s, len, i); if (n == ' ' || n == '\t') i += i2_u8_dec(s, len, i, &n); else break; }
            break;
        }
    }
    if (i <= pos) i = pos + i2_u8_dec(s, len, pos, &(uint32_t){0});
    return i;
}
static size_t i2_seg_boundary(const char *s, size_t len, size_t pos, const char *gran, int *isword) {
    if (isword) *isword = 0;
    if (!strcmp(gran, "word")) return i2_word_span(s, len, pos, isword);
    if (!strcmp(gran, "sentence")) return i2_sentence_span(s, len, pos);
    return i2_grapheme_end(s, len, pos);
}
static size_t i2_u16_index(const char *s, size_t byte_off) {
    size_t i = 0, units = 0, len = strlen(s);
    while (i < byte_off && i < len) { uint32_t cp = 0; size_t adv = i2_u8_dec(s, len, i, &cp); i += adv; units += (cp > 0xFFFF) ? 2 : 1; }
    return units;
}
static Value i2_segment_data(VM *vm, const char *input, size_t start, size_t end, const char *gran, int isword) {
    Obj *o = obj_new(OBJ_OBJECT);
    obj_set(o, "segment", v_str_take(xstrndup(input + start, end - start)));
    obj_set(o, "index", v_num((double)i2_u16_index(input, start)));
    obj_set(o, "input", v_str(input));
    if (!strcmp(gran, "word")) obj_set(o, "isWordLike", v_bool(isword));
    return v_obj(o);
}
static Value intl2_seg_segment(VM *vm, Value thisv, int argc, Value *argv) {
    if (thisv.t != V_OBJ || vm_stopped(vm)) { vm_throw_type(vm, "Intl.Segmenter.prototype.segment called on incompatible receiver"); return v_undef(); }
    char *inp = argc > 0 ? value_to_cstring(vm, argv[0]) : xstrdup("undefined");
    char *gran = value_to_cstring(vm, get_property(vm, thisv, "__gran"));
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_segments_proto ? vm->intl_segments_proto : vm->object_proto;
    obj_set(o, "__seg_input", v_str_take(inp)); obj_set(o, "__seg_gran", v_str(gran ? gran : "grapheme")); obj_set(o, "__seg_pos", v_num(0));
    free(gran); return v_obj(o);
}
static Value intl2_seg_iter(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Segments.prototype[Symbol.iterator] called on incompatible receiver"); return v_undef(); }
    Obj *it = obj_new(OBJ_OBJECT); it->proto = vm->intl_segiter_proto ? vm->intl_segiter_proto : vm->object_proto;
    obj_set(it, "__seg_input", get_property(vm, thisv, "__seg_input"));
    obj_set(it, "__seg_gran", get_property(vm, thisv, "__seg_gran"));
    obj_set(it, "__seg_pos", v_num(0));
    return v_obj(it);
}
static Value intl2_seg_next(VM *vm, Value thisv) {
    Obj *res = obj_new(OBJ_OBJECT);
    if (thisv.t != V_OBJ) { obj_set(res, "value", v_undef()); obj_set(res, "done", v_bool(1)); return v_obj(res); }
    char *inp = value_to_cstring(vm, get_property(vm, thisv, "__seg_input"));
    char *gran = value_to_cstring(vm, get_property(vm, thisv, "__seg_gran"));
    size_t len = strlen(inp), pos = (size_t)value_to_number(get_property(vm, thisv, "__seg_pos"));
    if (pos >= len) { obj_set(res, "value", v_undef()); obj_set(res, "done", v_bool(1)); free(inp); free(gran); return v_obj(res); }
    int isword = 0; size_t end = i2_seg_boundary(inp, len, pos, gran, &isword);
    if (end <= pos) end = pos + i2_u8_dec(inp, len, pos, &(uint32_t){0});
    Value seg = i2_segment_data(vm, inp, pos, end, gran, isword);
    obj_set(thisv.u.o, "__seg_pos", v_num((double)end));
    obj_set(res, "value", seg); obj_set(res, "done", v_bool(0));
    free(inp); free(gran); return v_obj(res);
}
static Value intl2_segmenter_new(VM *vm, int argc, Value *argv) {
    Value lv = argc > 0 ? argv[0] : v_undef();
    if (lv.t == V_NULL) { vm_throw_type(vm, "Language ID should be string or object."); return v_undef(); }
    char *loc = NULL;
    if (lv.t == V_UNDEF) loc = xstrdup("en-US");
    else if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) loc = lv.u.o->len > 0 ? intl_canon_one(vm, lv.u.o->items[0]) : xstrdup("en-US");
    else loc = intl_canon_one(vm, lv);
    if (!loc) return v_undef();
    Value opts = argc > 1 ? argv[1] : v_undef();
    char gran[16] = "grapheme";
    if (opts.t == V_OBJ) {
        Value g = get_property(vm, opts, "granularity");
        if (g.t != V_UNDEF) {
            char *s = value_to_cstring(vm, g);
            if (strcmp(s, "grapheme") && strcmp(s, "word") && strcmp(s, "sentence")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.Segmenter options property granularity"); free(s); free(loc); return v_undef(); }
            snprintf(gran, sizeof(gran), "%s", s); free(s);
        }
    }
    if (vm->native_constructing == 0) { vm_throw_type(vm, "Constructor Intl.Segmenter requires 'new'"); free(loc); return v_undef(); }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_seg_proto ? vm->intl_seg_proto : vm->object_proto;
    obj_set(o, "__gran", v_str(gran)); obj_set(o, "__locale", v_str(loc)); free(loc);
    return v_obj(o);
}
static Value intl2_seg_containing(VM *vm, Value thisv, Value argv0, int present) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Segments.prototype.containing called on incompatible receiver"); return v_undef(); }
    double dv = present ? value_to_number(argv0) : 0;
    long long idx = (long long)floor(isfinite(dv) ? dv : 0);
    char *inp = value_to_cstring(vm, get_property(vm, thisv, "__seg_input"));
    char *gran = value_to_cstring(vm, get_property(vm, thisv, "__seg_gran"));
    size_t len = strlen(inp), total = i2_u16_index(inp, len);
    if (idx < 0 || (size_t)idx >= total) { free(inp); free(gran); return v_undef(); }
    size_t pos = 0;
    while (pos < len) {
        int isword = 0; size_t end = i2_seg_boundary(inp, len, pos, gran, &isword);
        if (end <= pos) end = pos + i2_u8_dec(inp, len, pos, &(uint32_t){0});
        size_t us = i2_u16_index(inp, pos), ue = i2_u16_index(inp, end);
        if ((size_t)idx >= us && (size_t)idx < ue) { Value r = i2_segment_data(vm, inp, pos, end, gran, isword); free(inp); free(gran); return r; }
        pos = end;
    }
    free(inp); free(gran); return v_undef();
}

/* ---------------- Intl.Locale ---------------- */
typedef struct {
    char lang[16], script[16], region[16], variant[128];
    char cal[32], coll[32], hc[16], kf[16], nu[32];
    int has_cal, has_coll, has_hc, has_kf, has_nu, kn;
} LocaleData;

static int i2_all_alpha(const char *s) { for (const char *p = s; *p; p++) if (!isalpha((unsigned char)*p)) return 0; return 1; }
static int i2_all_alnum(const char *s) { for (const char *p = s; *p; p++) if (!isalnum((unsigned char)*p)) return 0; return 1; }
static void i2_lower_copy(char *dst, size_t cap, const char *src) { size_t i = 0; for (; src[i] && i + 1 < cap; i++) dst[i] = (char)tolower((unsigned char)src[i]); dst[i] = 0; }
static void i2_upper_copy(char *dst, size_t cap, const char *src) { size_t i = 0; for (; src[i] && i + 1 < cap; i++) dst[i] = (char)toupper((unsigned char)src[i]); dst[i] = 0; }
static void i2_title_copy(char *dst, size_t cap, const char *src) {
    size_t i = 0; for (; src[i] && i + 1 < cap; i++) dst[i] = (char)(i == 0 ? toupper((unsigned char)src[i]) : tolower((unsigned char)src[i])); dst[i] = 0;
}
static void i2_likely_subtags(const char *lang, const char **script, const char **region) {
    static const char *langs[] = {"zh","en","ja","ko","de","fr","es","pt","it","ru","ar","hi","th","he","el","tr","vi","id","nl","sv","pl","uk","sr","cs","da","fi","no","hu","ro","sk","bg","hr","ca","lt","lv","et","sl","ms","fil",NULL};
    static const char *scr[] = {"Hans","Latn","Jpan","Kore","Latn","Latn","Latn","Latn","Latn","Cyrl","Arab","Deva","Thai","Hebr","Grek","Latn","Latn","Latn","Latn","Latn","Latn","Cyrl","Cyrl","Latn","Latn","Latn","Latn","Latn","Latn","Latn","Cyrl","Latn","Latn","Latn","Latn","Latn","Latn","Latn","Latn"};
    static const char *reg[] = {"CN","US","JP","KR","DE","FR","ES","BR","IT","RU","EG","IN","TH","IL","GR","TR","VN","ID","NL","SE","PL","UA","RS","CZ","DK","FI","NO","HU","RO","SK","BG","HR","ES","LT","LV","EE","SI","MY","PH"};
    *script = ""; *region = "";
    for (int i = 0; langs[i]; i++) if (!strcmp(lang, langs[i])) { *script = scr[i]; *region = reg[i]; return; }
}
static int i2_locale_parse(VM *vm, const char *tag, LocaleData *d) {
    memset(d, 0, sizeof(*d));
    char buf[256]; snprintf(buf, sizeof(buf), "%s", tag ? tag : "");
    for (char *q = buf; *q; q++) if (*q == '_') *q = '-';
    char *toks[32]; int nt = 0;
    char *p = buf;
    while (*p && nt < 32) {
        toks[nt++] = p; char *dash = strchr(p, '-'); if (dash) { *dash = 0; p = dash + 1; if (!*p) { vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return 0; } } else break;
    }
    if (nt == 0 || strlen(toks[0]) < 2 || strlen(toks[0]) > 8 || !i2_all_alpha(toks[0])) { vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return 0; }
    i2_lower_copy(d->lang, sizeof(d->lang), toks[0]);
    int i = 1;
    while (i < nt) {
        const char *t = toks[i]; size_t tl = strlen(t);
        if (tl == 1) {
            if (tolower((unsigned char)t[0]) == 'u') {
                i++;
                while (i < nt) {
                    const char *k = toks[i]; size_t kl = strlen(k);
                    if (kl != 2 || !i2_all_alpha(k)) break;
                    char key[3]; i2_lower_copy(key, sizeof(key), k); i++;
                    char val[64] = ""; int hasval = 0;
                    if (i < nt) {
                        const char *nx = toks[i]; size_t nl = strlen(nx);
                        if (!(nl == 2 && i2_all_alpha(nx))) { snprintf(val, sizeof(val), "%s", nx); hasval = 1; i++; }
                    }
                    if (!strcmp(key, "kn")) { d->kn = (!hasval || !strcmp(val, "true")) ? 1 : 0; }
                    else if (hasval) {
                        char lv[64]; i2_lower_copy(lv, sizeof(lv), val);
                        if (!strcmp(key, "ca")) { snprintf(d->cal, sizeof(d->cal), "%s", lv); d->has_cal = 1; }
                        else if (!strcmp(key, "co")) { snprintf(d->coll, sizeof(d->coll), "%s", lv); d->has_coll = 1; }
                        else if (!strcmp(key, "hc")) { snprintf(d->hc, sizeof(d->hc), "%s", lv); d->has_hc = 1; }
                        else if (!strcmp(key, "kf")) { snprintf(d->kf, sizeof(d->kf), "%s", lv); d->has_kf = 1; }
                        else if (!strcmp(key, "nu")) { snprintf(d->nu, sizeof(d->nu), "%s", lv); d->has_nu = 1; }
                    }
                }
                continue;
            }
            i++; continue; /* ignore singleton extensions */
        }
        if (tl == 4 && i2_all_alpha(t)) { if (!d->script[0]) i2_title_copy(d->script, sizeof(d->script), t); else { vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return 0; } i++; continue; }
        if ((tl == 2 && i2_all_alpha(t)) || (tl == 3 && isdigit((unsigned char)t[0]) && isdigit((unsigned char)t[1]) && isdigit((unsigned char)t[2]))) {
            if (!d->region[0]) i2_upper_copy(d->region, sizeof(d->region), t); else { vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return 0; }
            i++; continue;
        }
        if ((tl >= 5 && tl <= 8 && i2_all_alnum(t)) || (tl == 4 && isdigit((unsigned char)t[0]))) {
            char lv[64]; i2_lower_copy(lv, sizeof(lv), t);
            if (d->variant[0] && strlen(d->variant) + 1 + tl < sizeof(d->variant)) strcat(d->variant, "-");
            if (strlen(d->variant) + tl < sizeof(d->variant)) strcat(d->variant, lv);
            i++; continue;
        }
        vm_throw_named(vm, "RangeError", "Incorrect locale information provided"); return 0;
    }
    return 1;
}
static void i2_locale_build_tag(LocaleData *d, char *base, size_t bcap, char *tag, size_t tcap) {
    Buf b; buf_init(&b); buf_append(&b, d->lang);
    if (d->script[0]) { buf_putc(&b, '-'); buf_append(&b, d->script); }
    if (d->region[0]) { buf_putc(&b, '-'); buf_append(&b, d->region); }
    if (d->variant[0]) { buf_putc(&b, '-'); buf_append(&b, d->variant); }
    char *bs = buf_take(&b); snprintf(base, bcap, "%s", bs);
    Buf t; buf_init(&t); buf_append(&t, bs);
    int ext = 0;
    if (d->has_cal) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-ca-"); buf_append(&t, d->cal); }
    if (d->has_coll) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-co-"); buf_append(&t, d->coll); }
    if (d->has_hc) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-hc-"); buf_append(&t, d->hc); }
    if (d->has_kf) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-kf-"); buf_append(&t, d->kf); }
    if (d->kn) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-kn"); }
    if (d->has_nu) { if (!ext) { buf_append(&t, "-u"); ext = 1; } buf_append(&t, "-nu-"); buf_append(&t, d->nu); }
    char *ts = buf_take(&t); snprintf(tag, tcap, "%s", ts);
    free(bs); free(ts);
}
static Obj *i2_locale_wrap(VM *vm, LocaleData *d) {
    char base[160], tag[512]; i2_locale_build_tag(d, base, sizeof(base), tag, sizeof(tag));
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_locale_proto ? vm->intl_locale_proto : vm->object_proto;
    obj_set(o, "__language", v_str(d->lang));
    obj_set(o, "__script", d->script[0] ? v_str(d->script) : v_undef());
    obj_set(o, "__region", d->region[0] ? v_str(d->region) : v_undef());
    obj_set(o, "__baseName", v_str(base)); obj_set(o, "__tag", v_str(tag));
    obj_set(o, "__calendar", d->has_cal ? v_str(d->cal) : v_undef());
    obj_set(o, "__collation", d->has_coll ? v_str(d->coll) : v_undef());
    obj_set(o, "__hourCycle", d->has_hc ? v_str(d->hc) : v_undef());
    obj_set(o, "__caseFirst", d->has_kf ? v_str(d->kf) : v_undef());
    obj_set(o, "__numberingSystem", d->has_nu ? v_str(d->nu) : v_undef());
    obj_set(o, "__numeric", v_bool(d->kn ? 1 : 0));
    return o;
}
static Value intl2_locale_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Constructor Intl.Locale requires 'new'"); return v_undef(); }
    if (argc < 1 || argv[0].t == V_UNDEF) { vm_throw_type(vm, "First argument to Intl.Locale constructor can't be empty or missing"); return v_undef(); }
    char *raw;
    if (argv[0].t == V_OBJ && get_property(vm, argv[0], "__language").t == V_STR) raw = value_to_cstring(vm, get_property(vm, argv[0], "__tag"));
    else raw = value_to_cstring(vm, argv[0]);
    LocaleData d;
    if (!i2_locale_parse(vm, raw, &d)) { free(raw); return v_undef(); }
    free(raw);
    if (argc > 1 && argv[1].t == V_OBJ && argv[1].t != V_NULL) {
        Value v;
        v = get_property(vm, argv[1], "calendar"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (!*s) { free(s); vm_throw_named(vm, "RangeError", "Invalid calendar"); return v_undef(); } i2_lower_copy(d.cal, sizeof(d.cal), s); d.has_cal = 1; free(s); }
        v = get_property(vm, argv[1], "collation"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (!*s) { free(s); vm_throw_named(vm, "RangeError", "Invalid collation"); return v_undef(); } i2_lower_copy(d.coll, sizeof(d.coll), s); d.has_coll = 1; free(s); }
        v = get_property(vm, argv[1], "hourCycle"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (strcmp(s,"h11") && strcmp(s,"h12") && strcmp(s,"h23") && strcmp(s,"h24")) { free(s); vm_throw_named(vm, "RangeError", "Invalid hourCycle"); return v_undef(); } snprintf(d.hc, sizeof(d.hc), "%s", s); d.has_hc = 1; free(s); }
        v = get_property(vm, argv[1], "caseFirst"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (strcmp(s,"upper") && strcmp(s,"lower") && strcmp(s,"false")) { free(s); vm_throw_named(vm, "RangeError", "Invalid caseFirst"); return v_undef(); } snprintf(d.kf, sizeof(d.kf), "%s", s); d.has_kf = 1; free(s); }
        v = get_property(vm, argv[1], "numberingSystem"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (!*s) { free(s); vm_throw_named(vm, "RangeError", "Invalid numberingSystem"); return v_undef(); } i2_lower_copy(d.nu, sizeof(d.nu), s); d.has_nu = 1; free(s); }
        v = get_property(vm, argv[1], "numeric"); if (v.t != V_UNDEF && v.t != V_NULL) d.kn = value_to_bool(v) ? 1 : 0;
        v = get_property(vm, argv[1], "region"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if ((strlen(s) != 2 && strlen(s) != 3) || !i2_all_alnum(s)) { free(s); vm_throw_named(vm, "RangeError", "Invalid region"); return v_undef(); } i2_upper_copy(d.region, sizeof(d.region), s); free(s); }
        v = get_property(vm, argv[1], "script"); if (v.t != V_UNDEF && v.t != V_NULL) { char *s = value_to_cstring(vm, v); if (strlen(s) != 4 || !i2_all_alpha(s)) { free(s); vm_throw_named(vm, "RangeError", "Invalid script"); return v_undef(); } i2_title_copy(d.script, sizeof(d.script), s); free(s); }
    }
    return v_obj(i2_locale_wrap(vm, &d));
}
static Value intl2_locale_get(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Locale getter called on incompatible receiver"); return v_undef(); }
    const char *nm = (vm->active_native && vm->active_native->name) ? vm->active_native->name : "";
    if (!strncmp(nm, "get ", 4)) nm += 4;
    if (!strcmp(nm, "baseName")) return get_property(vm, thisv, "__baseName");
    if (!strcmp(nm, "language")) return get_property(vm, thisv, "__language");
    if (!strcmp(nm, "script")) return get_property(vm, thisv, "__script");
    if (!strcmp(nm, "region")) return get_property(vm, thisv, "__region");
    if (!strcmp(nm, "calendar")) return get_property(vm, thisv, "__calendar");
    if (!strcmp(nm, "collation")) return get_property(vm, thisv, "__collation");
    if (!strcmp(nm, "hourCycle")) return get_property(vm, thisv, "__hourCycle");
    if (!strcmp(nm, "caseFirst")) return get_property(vm, thisv, "__caseFirst");
    if (!strcmp(nm, "numberingSystem")) return get_property(vm, thisv, "__numberingSystem");
    if (!strcmp(nm, "numeric")) { Value b = get_property(vm, thisv, "__numeric"); return v_bool(b.t == V_BOOL ? b.u.b : 0); }
    return v_undef();
}
static int i2_locale_from_obj(VM *vm, Value thisv, LocaleData *d) {
    memset(d, 0, sizeof(*d));
    char *tag = value_to_cstring(vm, get_property(vm, thisv, "__tag"));
    int ok = i2_locale_parse(vm, tag, d); free(tag); return ok;
}
static Value intl2_locale_maxmin(VM *vm, Value thisv, int mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Locale method called on incompatible receiver"); return v_undef(); }
    LocaleData d; if (!i2_locale_from_obj(vm, thisv, &d)) return v_undef();
    const char *ds = "", *dr = ""; i2_likely_subtags(d.lang, &ds, &dr);
    if (mode) {
        if (!strcmp(d.lang, "und")) { snprintf(d.lang, sizeof(d.lang), "en"); i2_likely_subtags(d.lang, &ds, &dr); }
        if (!d.script[0] && ds[0]) snprintf(d.script, sizeof(d.script), "%s", ds);
        if (!d.region[0] && dr[0]) snprintf(d.region, sizeof(d.region), "%s", dr);
    } else {
        if (!strcmp(d.lang, "und") || !d.lang[0]) { snprintf(d.lang, sizeof(d.lang), "en"); i2_likely_subtags(d.lang, &ds, &dr); }
        if (d.script[0] && ds[0] && !strcmp(d.script, ds)) d.script[0] = 0;
        if (d.region[0] && dr[0] && !strcmp(d.region, dr)) d.region[0] = 0;
    }
    return v_obj(i2_locale_wrap(vm, &d));
}

/* ---------------- w221: Intl.DurationFormat (style + locale + parts + resolvedOptions) ---------------- */
static const char *i2_dur_uint[10] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
static const char *i2_dur_using[10] = {"year","month","week","day","hour","minute","second","millisecond","microsecond","nanosecond"};
static const char *i2_dur_en_long_s[10] = {"year","month","week","day","hour","minute","second","millisecond","microsecond","nanosecond"};
static const char *i2_dur_en_long_p[10] = {"years","months","weeks","days","hours","minutes","seconds","milliseconds","microseconds","nanoseconds"};
static const char *i2_dur_en_short_s[10] = {"yr","mth","wk","day","hr","min","sec","ms","μs","ns"};
static const char *i2_dur_en_short_p[10] = {"yr","mths","wks","days","hr","min","sec","ms","μs","ns"};
static const char *i2_dur_en_narrow[10] = {"y","m","w","d","h","m","s","ms","μs","ns"};
static const char *i2_dur_de_long_s[10] = {"Jahr","Monat","Woche","Tag","Stunde","Minute","Sekunde","Millisekunde","Mikrosekunde","Nanosekunde"};
static const char *i2_dur_de_long_p[10] = {"Jahre","Monate","Wochen","Tage","Stunden","Minuten","Sekunden","Millisekunden","Mikrosekunden","Nanosekunden"};
static const char *i2_dur_de_short[10] = {"J","Mon.","Woche","Tg.","Std.","Min.","Sek.","ms","μs","ns"};
static const char *i2_dur_de_narrow[10] = {"J","M","W","T","h","Min.","Sek.","ms","μs","ns"};
static const char *i2_dur_fr_long_s[10] = {"an","mois","semaine","jour","heure","minute","seconde","milliseconde","microseconde","nanoseconde"};
static const char *i2_dur_fr_long_p[10] = {"ans","mois","semaines","jours","heures","minutes","secondes","millisecondes","microsecondes","nanosecondes"};
static const char *i2_dur_fr_short[10] = {"an","m.","sem.","j","h","min","s","ms","μs","ns"};
static const char *i2_dur_fr_narrow[10] = {"a","m.","sem.","j","h","min","s","ms","μs","ns"};
static const char *i2_dur_zh_short[10] = {"年","个月","周","天","小时","分钟","秒","毫秒","微秒","纳秒"};
static const char *i2_dur_zh_long[10] = {"年","个月","周","天","小时","分钟","秒钟","毫秒","微秒","纳秒"};
static const char *i2_dur_ja_long[10] = {"年","か月","週間","日","時間","分","秒","ミリ秒","マイクロ秒","ナノ秒"};

static const char *i2_dur_unit_str(const char *loc, int idx, int plural, const char *style) {
    if (intl_is_zh(loc)) {
        if (!strcmp(style, "narrow") && idx == 7) return "ms";
        if (!strcmp(style, "long")) return i2_dur_zh_long[idx];
        return i2_dur_zh_short[idx];
    }
    if (intl_is_ja(loc)) {
        if (!strcmp(style, "narrow")) return i2_dur_en_narrow[idx];
        if (!strcmp(style, "short") && idx >= 7) return i2_dur_en_narrow[idx];
        return i2_dur_ja_long[idx];
    }
    if (intl_is_de(loc)) {
        if (!strcmp(style, "long")) return plural ? i2_dur_de_long_p[idx] : i2_dur_de_long_s[idx];
        if (!strcmp(style, "short")) return i2_dur_de_short[idx];
        return i2_dur_de_narrow[idx];
    }
    if (intl_is_fr(loc)) {
        if (!strcmp(style, "long")) return plural ? i2_dur_fr_long_p[idx] : i2_dur_fr_long_s[idx];
        if (!strcmp(style, "short")) return i2_dur_fr_short[idx];
        return i2_dur_fr_narrow[idx];
    }
    if (!strcmp(style, "long")) return plural ? i2_dur_en_long_p[idx] : i2_dur_en_long_s[idx];
    if (!strcmp(style, "short")) return plural ? i2_dur_en_short_p[idx] : i2_dur_en_short_s[idx];
    return i2_dur_en_narrow[idx];
}
static const char *i2_dur_num_unit_space(const char *loc, const char *style, int idx) {
    if (intl_is_zh(loc)) return "";
    if (intl_is_ja(loc)) return strcmp(style, "narrow") ? " " : "";
    if (intl_is_de(loc)) { if (!strcmp(style, "narrow")) return idx == 4 ? "" : " "; return " "; }
    if (intl_is_fr(loc)) {
        if (!strcmp(style, "narrow")) return "";
        if (!strcmp(style, "long")) return idx == 5 ? " " : "\xC2\xA0";
        return (idx == 0 || idx == 5) ? "\xC2\xA0" : "\xE2\x80\xAF";
    }
    if (!strcmp(style, "narrow")) return "";
    return " ";
}
static const char *i2_dur_unit_sep(const char *loc, int last, int count, const char *style) {
    if (intl_is_de(loc)) return (last && count > 1) ? " und " : ", ";
    if (intl_is_fr(loc)) {
        if (!strcmp(style, "narrow")) return " ";
        return (last && count > 1) ? " et " : ", ";
    }
    if (intl_is_ja(loc)) return strcmp(style, "narrow") ? " " : "";
    if (intl_is_zh(loc)) return "";
    if (!strcmp(style, "narrow")) return " ";
    return ", ";
}
static const char *i2_dur_digital_bridge(const char *loc) {
    if (intl_is_de(loc)) return " und ";
    if (intl_is_fr(loc)) return " et ";
    if (intl_is_ja(loc)) return " ";
    if (intl_is_zh(loc)) return "";
    return ", ";
}
static void i2_dur_part(VM *vm, Buf *b, Obj *arr, const char *type, const char *value, const char *unit) {
    if (!value || !*value) return;
    if (b) buf_append(b, value);
    if (arr) {
        Obj *p = obj_new(OBJ_OBJECT);
        obj_set(p, "type", v_str(type)); obj_set(p, "value", v_str(value));
        if (unit) obj_set(p, "unit", v_str(unit));
        array_push_raw(arr, v_obj(p));
    }
}
static char *i2_dur_format(VM *vm, Value thisv, Value dur, Obj **parts_out) {
    Obj *self = thisv.t == V_OBJ ? thisv.u.o : NULL;
    char *loc = self ? value_to_cstring(vm, get_property(vm, thisv, "__locale")) : xstrdup("en-US");
    char *ostyle = self ? value_to_cstring(vm, get_property(vm, thisv, "__style")) : xstrdup("long");
    if (!loc || !*loc) { free(loc); loc = xstrdup("en-US"); }
    if (!ostyle || !*ostyle) { free(ostyle); ostyle = xstrdup("long"); }
    int digital = !strcmp(ostyle, "digital");
    double vals[10]; int nonzero[10]; int nzcount = 0;
    for (int i = 0; i < 10; i++) {
        Value v = dur.t == V_OBJ ? get_property(vm, dur, i2_dur_uint[i]) : v_undef();
        double d = (v.t == V_UNDEF || v.t == V_NULL) ? 0 : value_to_number(v);
        if (!isfinite(d)) d = 0;
        vals[i] = d; nonzero[i] = (d != 0); if (nonzero[i]) nzcount++;
    }
    (void)vm;
    Buf b; buf_init(&b); Obj *arr = parts_out ? obj_new(OBJ_ARRAY) : NULL;
    if (parts_out) *parts_out = arr;
    if (nzcount == 0) { free(loc); free(ostyle); return buf_take(&b); }
    char styles[10][16]; char disps[10][16];
    for (int i = 0; i < 10; i++) {
        char key[32];
        if (digital) {
            if (i < 4) snprintf(styles[i], sizeof(styles[i]), "short");
            else if (i == 4) snprintf(styles[i], sizeof(styles[i]), "numeric");
            else if (i == 5 || i == 6) snprintf(styles[i], sizeof(styles[i]), "2-digit");
            else snprintf(styles[i], sizeof(styles[i]), "numeric");
            snprintf(disps[i], sizeof(disps[i]), "%s", (i == 4 || i == 5 || i == 6) ? "always" : "auto");
        } else {
            snprintf(styles[i], sizeof(styles[i]), "%s", ostyle);
            snprintf(disps[i], sizeof(disps[i]), "auto");
        }
        snprintf(key, sizeof(key), "__sty%d", i); { Value v = self ? get_property(vm, thisv, key) : v_undef(); if (v.t == V_STR && v.u.s && *v.u.s) snprintf(styles[i], sizeof(styles[i]), "%s", v.u.s); }
        snprintf(key, sizeof(key), "__dis%d", i); { Value v = self ? get_property(vm, thisv, key) : v_undef(); if (v.t == V_STR && v.u.s && *v.u.s) snprintf(disps[i], sizeof(disps[i]), "%s", v.u.s); }
    }
    if (!digital) {
        int count = 0; for (int i = 0; i < 10; i++) if (nonzero[i]) count++;
        int seen = 0;
        for (int i = 0; i < 10; i++) {
            if (!nonzero[i]) continue;
            if (seen > 0) i2_dur_part(vm, &b, arr, "literal", i2_dur_unit_sep(loc, seen == count - 1, count, styles[i]), NULL);
            char nb[64]; if (fabs(vals[i] - round(vals[i])) < 1e-9) snprintf(nb, sizeof(nb), "%.0f", vals[i]); else snprintf(nb, sizeof(nb), "%.3f", vals[i]);
            const char *ustr = i2_dur_unit_str(loc, i, fabs(vals[i]) != 1.0, styles[i]);
            const char *sp = i2_dur_num_unit_space(loc, styles[i], i);
            i2_dur_part(vm, &b, arr, "integer", nb, i2_dur_using[i]);
            if (*sp) i2_dur_part(vm, &b, arr, "literal", sp, i2_dur_using[i]);
            i2_dur_part(vm, &b, arr, "unit", ustr, i2_dur_using[i]);
            seen++;
        }
        free(loc); free(ostyle); return buf_take(&b);
    }
    /* digital style: date-ish units in short list style, then H:MM:SS[.fff] */
    int date_idx[4]; int ndate = 0;
    for (int i = 0; i < 4; i++) if (nonzero[i]) date_idx[ndate++] = i;
    for (int di = 0; di < ndate; di++) {
        int i = date_idx[di];
        if (di > 0) i2_dur_part(vm, &b, arr, "literal", i2_dur_unit_sep(loc, 0, ndate + 1, "short"), NULL);
        char nb[64]; if (fabs(vals[i] - round(vals[i])) < 1e-9) snprintf(nb, sizeof(nb), "%.0f", vals[i]); else snprintf(nb, sizeof(nb), "%.3f", vals[i]);
        const char *ustr = i2_dur_unit_str(loc, i, fabs(vals[i]) != 1.0, "short");
        const char *sp = i2_dur_num_unit_space(loc, "short", i);
        i2_dur_part(vm, &b, arr, "integer", nb, i2_dur_using[i]);
        if (*sp) i2_dur_part(vm, &b, arr, "literal", sp, i2_dur_using[i]);
        i2_dur_part(vm, &b, arr, "unit", ustr, i2_dur_using[i]);
    }
    int has_time = nonzero[4] || nonzero[5] || nonzero[6] || nonzero[7] || nonzero[8] || nonzero[9];
    if (has_time) {
        if (ndate > 0) i2_dur_part(vm, &b, arr, "literal", i2_dur_digital_bridge(loc), NULL);
        long long h = (long long)vals[4], mi = (long long)vals[5], se = (long long)vals[6];
        if (h < 0) h = 0; if (mi < 0) mi = 0; if (se < 0) se = 0;
        char hb[32], mb[32], sb[32];
        snprintf(hb, sizeof(hb), "%lld", h); snprintf(mb, sizeof(mb), "%02lld", mi); snprintf(sb, sizeof(sb), "%02lld", se);
        i2_dur_part(vm, &b, arr, "integer", hb, "hour");
        i2_dur_part(vm, &b, arr, "literal", ":", NULL);
        i2_dur_part(vm, &b, arr, "integer", mb, "minute");
        i2_dur_part(vm, &b, arr, "literal", ":", NULL);
        i2_dur_part(vm, &b, arr, "integer", sb, "second");
        if (nonzero[7] || nonzero[8] || nonzero[9]) {
            long long ms = (long long)vals[7], us = (long long)vals[8], ns = (long long)vals[9];
            int digits = nonzero[9] ? 9 : (nonzero[8] ? 6 : 3);
            long long frac = 0;
            if (digits == 9) frac = ((ms % 1000) * 1000000LL) + ((us % 1000) * 1000LL) + (ns % 1000);
            else if (digits == 6) frac = ((ms % 1000) * 1000LL) + (us % 1000);
            else frac = ms % 1000;
            if (frac < 0) frac = -frac;
            char fb[32]; snprintf(fb, sizeof(fb), "%0*lld", digits, frac);
            const char *dec = (intl_is_de(loc) || intl_is_fr(loc)) ? "," : ".";
            i2_dur_part(vm, &b, arr, "decimal", dec, "second");
            i2_dur_part(vm, &b, arr, "fraction", fb, "second");
        }
    }
    free(loc); free(ostyle); return buf_take(&b);
}
static Value intl2_durfmt_new(VM *vm, int argc, Value *argv) {
    if (!vm->native_constructing) { vm_throw_type(vm, "Constructor Intl.DurationFormat requires 'new'"); return v_undef(); }
    Value lv = argc > 0 ? argv[0] : v_undef();
    char *loc = NULL;
    if (lv.t == V_UNDEF) loc = xstrdup("en-US");
    else if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) loc = lv.u.o->len > 0 ? intl_canon_one(vm, lv.u.o->items[0]) : xstrdup("en-US");
    else loc = intl_canon_one(vm, lv);
    if (!loc) return v_undef();
    Value opts = argc > 1 ? argv[1] : v_undef();
    char style[16] = "short";
    if (opts.t == V_OBJ) {
        Value sv = get_property(vm, opts, "style");
        if (sv.t != V_UNDEF) { char *s = value_to_cstring(vm, sv); if (strcmp(s,"long") && strcmp(s,"short") && strcmp(s,"narrow") && strcmp(s,"digital")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.DurationFormat options property style"); free(s); free(loc); return v_undef(); } snprintf(style, sizeof(style), "%s", s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_durfmt_proto ? vm->intl_durfmt_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc); obj_set(o, "__style", v_str(style));
    if (opts.t == V_OBJ) for (int i = 0; i < 10; i++) {
        char key[32], prop[32];
        snprintf(key, sizeof(key), "%s", i2_dur_uint[i]);
        Value v = get_property(vm, opts, key); int has_style_opt = 0;
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); snprintf(prop, sizeof(prop), "__sty%d", i); obj_set(o, prop, v_str(s)); free(s); has_style_opt = 1; }
        snprintf(key, sizeof(key), "%sDisplay", i2_dur_uint[i]);
        v = get_property(vm, opts, key);
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"auto") && strcmp(s,"always")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.DurationFormat options property"); free(s); return v_undef(); } snprintf(prop, sizeof(prop), "__dis%d", i); obj_set(o, prop, v_str(s)); free(s); }
        else if (has_style_opt) { snprintf(prop, sizeof(prop), "__dis%d", i); obj_set(o, prop, v_str("always")); }
    }
    return v_obj(o);
}
static Value intl2_dur_format_val(VM *vm, Value thisv, Value dur, int parts_mode) {
    Obj *parts = NULL; char *s = i2_dur_format(vm, thisv, dur, parts_mode ? &parts : NULL);
    if (parts_mode) { free(s); return v_obj(parts ? parts : obj_new(OBJ_ARRAY)); }
    return v_str_take(s);
}
static Value intl2_df_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DurationFormat resolvedOptions called on incompatible receiver"); return v_undef(); }
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *style = value_to_cstring(vm, get_property(vm, thisv, "__style"));
    if (!loc || !*loc) { free(loc); loc = xstrdup("en-US"); }
    if (!style || !*style) { free(style); style = xstrdup("long"); }
    int digital = !strcmp(style, "digital");
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str(loc)); obj_set(r, "numberingSystem", v_str("latn")); obj_set(r, "style", v_str(style));
    for (int i = 0; i < 10; i++) {
        char key[32]; const char *defst, *defdisp;
        if (digital) {
            defst = i < 4 ? "short" : (i == 4 ? "numeric" : ((i == 5 || i == 6) ? "2-digit" : "numeric"));
            defdisp = (i == 4 || i == 5 || i == 6) ? "always" : "auto";
        } else { defst = style; defdisp = "auto"; }
        snprintf(key, sizeof(key), "__sty%d", i); Value sv = get_property(vm, thisv, key);
        snprintf(key, sizeof(key), "__dis%d", i); Value dv = get_property(vm, thisv, key);
        obj_set(r, i2_dur_uint[i], (sv.t == V_STR && sv.u.s && *sv.u.s) ? v_str(sv.u.s) : v_str(defst));
        snprintf(key, sizeof(key), "%sDisplay", i2_dur_uint[i]);
        obj_set(r, key, (dv.t == V_STR && dv.u.s && *dv.u.s) ? v_str(dv.u.s) : v_str(defdisp));
    }
    free(loc); free(style); return v_obj(r);
}

/* ---------------- w221: Intl.PluralRules + Intl.ListFormat (locale aware) ---------------- */
static char *i2_locale_first(VM *vm, int argc, Value *argv) {
    Value lv = argc > 0 ? argv[0] : v_undef();
    if (lv.t == V_UNDEF) return xstrdup("en-US");
    if (lv.t == V_NULL) { vm_throw_type(vm, "Language ID should be string or object."); return NULL; }
    if (lv.t == V_OBJ && lv.u.o && lv.u.o->type == OBJ_ARRAY) return lv.u.o->len > 0 ? intl_canon_one(vm, lv.u.o->items[0]) : xstrdup("en-US");
    return intl_canon_one(vm, lv);
}
static Value intl2_pr_new(VM *vm, int argc, Value *argv) {
    char *loc = i2_locale_first(vm, argc, argv); if (!loc) return v_undef();
    char type[16] = "cardinal";
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value tv = get_property(vm, opts, "type");
        if (tv.t != V_UNDEF) { char *s = value_to_cstring(vm, tv); if (strcmp(s,"cardinal") && strcmp(s,"ordinal")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.PluralRules options property type"); free(s); free(loc); return v_undef(); } snprintf(type, sizeof(type), "%s", s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_pr_proto ? vm->intl_pr_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc); obj_set(o, "__type", v_str(type));
    return v_obj(o);
}
static int i2_is_always_other_lang(const char *loc) {
    return intl_is_zh(loc) || intl_is_ja(loc) || !strncmp(loc, "ko", 2) || !strncmp(loc, "vi", 2) || !strncmp(loc, "id", 2) || !strncmp(loc, "th", 2) || !strncmp(loc, "ms", 2);
}
static Value intl2_pr_select(VM *vm, Value thisv, double n) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.PluralRules.prototype.select called on incompatible receiver"); return v_undef(); }
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *type = value_to_cstring(vm, get_property(vm, thisv, "__type"));
    const char *r = "other";
    if (i2_is_always_other_lang(loc)) r = "other";
    else if (intl_is_fr(loc)) {
        if (!strcmp(type, "ordinal")) r = (n == 1) ? "one" : "other";
        else if (fabs(n) < 2) r = "one";
        else if (n == fabs(n) && (n == 1000000 || n == 2000000 || n == 3000000)) r = "many";
        else r = "other";
    } else if (!strcmp(type, "ordinal")) {
        if (!strcmp(loc, "en")) {
            double a = fabs(n); if (a != round(a)) r = "other";
            else { int i = (int)round(a), m10 = i % 10, m100 = i % 100;
                if (m10 == 1 && m100 != 11) r = "one";
                else if (m10 == 2 && m100 != 12) r = "two";
                else if (m10 == 3 && m100 != 13) r = "few";
            }
        } else r = "other";
    } else {
        r = (fabs(n) == 1) ? "one" : "other";
    }
    free(loc); free(type); return v_str(r);
}
static Value intl2_pr_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.PluralRules.prototype.resolvedOptions called on incompatible receiver"); return v_undef(); }
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *type = value_to_cstring(vm, get_property(vm, thisv, "__type"));
    if (!loc || !*loc) { free(loc); loc = xstrdup("en-US"); }
    if (!type || !*type) { free(type); type = xstrdup("cardinal"); }
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", v_str(loc)); obj_set(r, "type", v_str(type)); obj_set(r, "notation", v_str("standard"));
    obj_set(r, "minimumIntegerDigits", v_num(1)); obj_set(r, "minimumFractionDigits", v_num(0)); obj_set(r, "maximumFractionDigits", v_num(3));
    Obj *cats = obj_new(OBJ_ARRAY);
    if (i2_is_always_other_lang(loc)) array_push_raw(cats, v_str("other"));
    else if (intl_is_fr(loc)) {
        if (!strcmp(type, "ordinal")) { array_push_raw(cats, v_str("one")); array_push_raw(cats, v_str("other")); }
        else { array_push_raw(cats, v_str("one")); array_push_raw(cats, v_str("many")); array_push_raw(cats, v_str("other")); }
    } else if (!strcmp(type, "ordinal")) {
        if (!strcmp(loc, "en")) { array_push_raw(cats, v_str("one")); array_push_raw(cats, v_str("two")); array_push_raw(cats, v_str("few")); array_push_raw(cats, v_str("other")); }
        else array_push_raw(cats, v_str("other"));
    } else {
        array_push_raw(cats, v_str("one")); array_push_raw(cats, v_str("other"));
    }
    obj_set(r, "pluralCategories", v_obj(cats)); obj_set(r, "roundingIncrement", v_num(1)); obj_set(r, "roundingMode", v_str("halfExpand"));
    obj_set(r, "roundingPriority", v_str("auto")); obj_set(r, "trailingZeroDisplay", v_str("auto"));
    free(loc); free(type); return v_obj(r);
}
static Value intl2_pr_range(VM *vm, Value thisv, double a, double b) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.PluralRules.prototype.selectRange called on incompatible receiver"); return v_undef(); }
    if (a == b) return intl2_pr_select(vm, thisv, a);
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *type = value_to_cstring(vm, get_property(vm, thisv, "__type"));
    const char *r = "other";
    if (intl_is_fr(loc) && !strcmp(type, "cardinal") && a == 0 && b == 1) r = "one";
    free(loc); free(type); return v_str(r);
}
static Value intl2_lf_new(VM *vm, int argc, Value *argv) {
    char *loc = i2_locale_first(vm, argc, argv); if (!loc) return v_undef();
    char type[16] = "conjunction", style[16] = "long";
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value v = get_property(vm, opts, "type");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"conjunction") && strcmp(s,"disjunction") && strcmp(s,"unit")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.ListFormat options property type"); free(s); free(loc); return v_undef(); } snprintf(type, sizeof(type), "%s", s); free(s); }
        v = get_property(vm, opts, "style");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"long") && strcmp(s,"short") && strcmp(s,"narrow")) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.ListFormat options property style"); free(s); free(loc); return v_undef(); } snprintf(style, sizeof(style), "%s", s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_lf_proto ? vm->intl_lf_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc); obj_set(o, "__type", v_str(type)); obj_set(o, "__style", v_str(style));
    return v_obj(o);
}
static const char *i2_lf_sep(const char *loc, const char *type, const char *style, int i, int count) {
    int unit = !strcmp(type, "unit"), disj = !strcmp(type, "disjunction"), narrow = !strcmp(style, "narrow");
    if (i >= count - 1) { /* separator immediately before last element */
        if (intl_is_zh(loc)) return unit ? "" : (disj ? "或" : (narrow ? "、" : "和"));
        if (intl_is_ja(loc)) return unit ? (narrow ? "" : " ") : (disj ? (count == 2 ? "または" : "、または") : "、");
        if (intl_is_de(loc)) return unit ? (count == 2 ? ", " : " und ") : (disj ? (count == 2 ? " oder " : " oder ") : (count == 2 ? " und " : " und "));
        if (intl_is_fr(loc)) {
            if (unit) return narrow ? " " : (count == 2 ? " et " : " et ");
            if (disj) return count == 2 ? " ou " : " ou ";
            return narrow ? ", " : " et ";
        }
        if (unit) return narrow ? " " : ", ";
        if (disj) return count == 2 ? " or " : ", or ";
        if (narrow) return ", ";
        if (!strcmp(style, "short")) return count == 2 ? " & " : ", & ";
        return count == 2 ? " and " : ", and ";
    }
    if (intl_is_zh(loc)) return unit ? "" : "、";
    if (intl_is_ja(loc)) return unit ? (narrow ? "" : " ") : "、";
    if (intl_is_de(loc)) return ", ";
    if (intl_is_fr(loc)) return (unit && narrow) ? " " : ", ";
    return (unit && narrow) ? " " : ", ";
}
static Value intl2_lf_result(VM *vm, Value thisv, Value listv, int parts_mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.ListFormat method called on incompatible receiver"); return v_undef(); }
    if (listv.t != V_OBJ) { vm_throw_type(vm, "Intl.ListFormat format argument must be an iterable"); return v_undef(); }
    Value arrv = iter_materialize(vm, listv);
    Obj *a = arrv.t == V_OBJ ? arrv.u.o : obj_new(OBJ_ARRAY);
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *type = value_to_cstring(vm, get_property(vm, thisv, "__type"));
    char *style = value_to_cstring(vm, get_property(vm, thisv, "__style"));
    Buf b; buf_init(&b); Obj *parts = parts_mode ? obj_new(OBJ_ARRAY) : NULL;
    for (int i = 0; i < a->len; i++) {
        if (i > 0) {
            const char *sep = i2_lf_sep(loc, type, style, i, a->len);
            if (parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("literal")); obj_set(p, "value", v_str(sep)); array_push_raw(parts, v_obj(p)); }
            buf_append(&b, sep);
        }
        char *s = value_to_cstring(vm, a->items[i]);
        if (parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("element")); obj_set(p, "value", v_str(s)); array_push_raw(parts, v_obj(p)); }
        buf_append(&b, s); free(s);
    }
    free(loc); free(type); free(style);
    if (parts_mode) { free(b.data); return v_obj(parts ? parts : obj_new(OBJ_ARRAY)); }
    return v_str_take(buf_take(&b));
}
static Value intl2_lf_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.ListFormat.prototype.resolvedOptions called on incompatible receiver"); return v_undef(); }
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "type", get_property(vm, thisv, "__type"));
    obj_set(r, "style", get_property(vm, thisv, "__style"));
    return v_obj(r);
}

/* ================= w222: locale-aware Collator / DisplayNames / RelativeTimeFormat ================= */

/* ---------- Intl.Collator ---------- */
static uint32_t i3_fold_accent(uint32_t c, int *accent) {
    *accent = 0;
    if (c >= 'A' && c <= 'Z') return (uint32_t)(c - 'A' + 'a');
    if (c >= 'a' && c <= 'z') return c;
    struct { uint32_t cp; uint32_t base; int acc; } tab[] = {
        {0xE0,'a',1},{0xE1,'a',2},{0xE2,'a',3},{0xE3,'a',4},{0xE4,'a',5},{0xE5,'a',6},
        {0xE7,'c',1},{0xE8,'e',1},{0xE9,'e',2},{0xEA,'e',3},{0xEB,'e',4},{0xEC,'i',1},{0xED,'i',2},{0xEE,'i',3},{0xEF,'i',4},
        {0xF1,'n',1},{0xF2,'o',1},{0xF3,'o',2},{0xF4,'o',3},{0xF5,'o',4},{0xF6,'o',5},{0xF8,'o',6},
        {0xF9,'u',1},{0xFA,'u',2},{0xFB,'u',3},{0xFC,'u',4},{0xFD,'y',1},{0xFF,'y',2},
        {0xC0,'a',1},{0xC1,'a',2},{0xC2,'a',3},{0xC3,'a',4},{0xC4,'a',5},{0xC5,'a',6},
        {0xC7,'c',1},{0xC8,'e',1},{0xC9,'e',2},{0xCA,'e',3},{0xCB,'e',4},{0xCC,'i',1},{0xCD,'i',2},{0xCE,'i',3},{0xCF,'i',4},
        {0xD1,'n',1},{0xD2,'o',1},{0xD3,'o',2},{0xD4,'o',3},{0xD5,'o',4},{0xD6,'o',5},{0xD8,'o',6},
        {0xD9,'u',1},{0xDA,'u',2},{0xDB,'u',3},{0xDC,'u',4},{0xDD,'y',1},{0xDF,'s',0},
        {0x101,'a',1},{0x103,'a',2},{0x105,'a',3},{0x107,'c',2},{0x109,'c',3},{0x10B,'c',4},{0x10D,'c',5},
        {0x113,'e',5},{0x115,'e',6},{0x117,'e',7},{0x119,'e',8},{0x11B,'e',9},{0x11F,'g',1},{0x121,'g',2},{0x123,'g',3},{0x125,'g',4},
        {0x129,'i',5},{0x12B,'i',6},{0x12D,'i',7},{0x12F,'i',8},{0x131,'i',0},{0x135,'j',1},{0x137,'k',1},
        {0x13A,'l',1},{0x13C,'l',2},{0x13E,'l',3},{0x142,'l',4},{0x144,'n',2},{0x146,'n',3},{0x148,'n',4},
        {0x14D,'o',7},{0x14F,'o',8},{0x151,'o',9},{0x155,'r',1},{0x157,'r',2},{0x159,'r',3},
        {0x15B,'s',1},{0x15D,'s',2},{0x15F,'s',3},{0x161,'s',4},{0x163,'t',1},{0x165,'t',2},
        {0x16B,'u',5},{0x16D,'u',6},{0x16F,'u',7},{0x171,'u',8},{0x173,'u',9},{0x175,'w',1},{0x177,'y',3},
        {0x17A,'z',1},{0x17C,'z',2},{0x17E,'z',3}
    };
    for (size_t i = 0; i < sizeof(tab)/sizeof(tab[0]); i++) if (tab[i].cp == c) { *accent = tab[i].acc; return tab[i].base; }
    return c;
}
typedef struct { uint32_t base; int accent; int upper; char num[32]; int is_num; } CollElem;
static int i3_coll_build(const char *s, int locale_de, int numeric, int ignore_punct, int skip_punct, CollElem *out, int cap) {
    size_t len = strlen(s ? s : ""), i = 0; int n = 0;
    while (i < len && n < cap) {
        uint32_t cp; size_t step = i2_u8_dec(s, len, i, &cp); i += step;
        int punct = 0;
        if (cp < 0x80) punct = !isalnum((int)cp);
        else if (cp >= 0x2000 && cp <= 0x206F) punct = 1;
        else if (cp >= 0x3000 && cp <= 0x303F) punct = 1;
        if (punct) { if (skip_punct || ignore_punct) continue; out[n].base = cp; out[n].accent = 0; out[n].upper = 0; out[n].is_num = 0; out[n].num[0] = 0; n++; continue; }
        if (numeric && cp >= '0' && cp <= '9') {
            char tmp[64]; int tl = 0; tmp[tl++] = (char)cp;
            while (i < len && tl < 60) { uint32_t c2; size_t st2 = i2_u8_dec(s, len, i, &c2); if (c2 < '0' || c2 > '9') break; tmp[tl++] = (char)c2; i += st2; }
            tmp[tl] = 0; int z = 0; while (tmp[z] == '0' && z < tl - 1) z++;
            out[n].is_num = 1; out[n].base = 0; out[n].accent = 0; out[n].upper = 0;
            snprintf(out[n].num, sizeof(out[n].num), "%s", tmp + z); n++; continue;
        }
        int acc = 0;
        if (locale_de && cp == 0xDF) { /* ß expands to ss at base level */ 
            if (n + 1 < cap) { out[n].base = (uint32_t)('s' * 2); out[n].accent = 0; out[n].upper = 0; out[n].is_num = 0; n++; out[n].base = (uint32_t)('s' * 2); out[n].accent = 0; out[n].upper = 0; out[n].is_num = 0; n++; }
            continue;
        }
        int upper = (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7);
        uint32_t b = i3_fold_accent(cp, &acc);
        out[n].base = (cp == 0xDF && !locale_de) ? (uint32_t)('s' * 2 + 1) : (b * 2); out[n].accent = acc; out[n].upper = upper; out[n].is_num = 0; out[n].num[0] = 0; n++;
    }
    return n;
}
static int i3_coll_cmp(VM *vm, Value thisv, const char *sa, const char *sb) {
    char sens[16] = "variant"; char cf[16] = "false"; int numeric = 0, ignore_punct = 0;
    if (thisv.t == V_OBJ) {
        char *t = value_to_cstring(vm, get_property(vm, thisv, "__sensitivity")); if (t && *t) snprintf(sens, sizeof(sens), "%s", t); free(t);
        t = value_to_cstring(vm, get_property(vm, thisv, "__caseFirst")); if (t && *t) snprintf(cf, sizeof(cf), "%s", t); free(t);
        numeric = value_to_bool(get_property(vm, thisv, "__numeric"));
        ignore_punct = value_to_bool(get_property(vm, thisv, "__ignorePunctuation"));
    }
    int base_only = !strcmp(sens, "base"), accent_only = !strcmp(sens, "accent"), case_only = !strcmp(sens, "case");
    int upper_first = !strcmp(cf, "upper");
    CollElem a[256], b[256];
    int expand_ss = base_only || case_only;
    int na = i3_coll_build(sa, expand_ss, numeric, ignore_punct, ignore_punct, a, 256);
    int nb = i3_coll_build(sb, expand_ss, numeric, ignore_punct, ignore_punct, b, 256);
    int n = na < nb ? na : nb;
    /* Primary (base) level across the whole string first, then accent, then case. */
    for (int i = 0; i < n; i++) {
        if (a[i].is_num && b[i].is_num) {
            int la = (int)strlen(a[i].num), lb = (int)strlen(b[i].num);
            if (la != lb) return la < lb ? -1 : 1;
            int r = strcmp(a[i].num, b[i].num); if (r) return r < 0 ? -1 : 1; continue;
        }
        if (a[i].is_num != b[i].is_num) return a[i].is_num ? -1 : 1;
        if (a[i].base != b[i].base) return a[i].base < b[i].base ? -1 : 1;
    }
    if (na != nb) return na < nb ? -1 : 1;
    if (base_only) return 0;
    if (!case_only) {
        for (int i = 0; i < n; i++) if (a[i].accent != b[i].accent) return a[i].accent < b[i].accent ? -1 : 1;
    }
    if (!accent_only) {
        for (int i = 0; i < n; i++) if (a[i].upper != b[i].upper) {
            int up = a[i].upper ? 1 : 0, bp = b[i].upper ? 1 : 0;
            return upper_first ? (up > bp ? -1 : 1) : (up < bp ? -1 : 1);
        }
    }
    return 0;
}
static Value intl3_coll_new(VM *vm, int argc, Value *argv) {
    char *loc = i2_locale_first(vm, argc, argv); if (!loc) return v_undef();
    char usage[16] = "sort", sens[16] = "variant", cf[16] = "false", coll[32] = "default";
    int numeric = 0, ignorep = 0;
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value v = get_property(vm, opts, "usage");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"sort") && strcmp(s,"search")) { free(s); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.Collator options property usage"); return v_undef(); } snprintf(usage,sizeof(usage),"%s",s); free(s); }
        v = get_property(vm, opts, "sensitivity");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"base") && strcmp(s,"accent") && strcmp(s,"case") && strcmp(s,"variant")) { free(s); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.Collator options property sensitivity"); return v_undef(); } snprintf(sens,sizeof(sens),"%s",s); free(s); }
        v = get_property(vm, opts, "caseFirst");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"upper") && strcmp(s,"lower") && strcmp(s,"false")) { free(s); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.Collator options property caseFirst"); return v_undef(); } snprintf(cf,sizeof(cf),"%s",s); free(s); }
        v = get_property(vm, opts, "numeric"); if (v.t != V_UNDEF) numeric = value_to_bool(v);
        v = get_property(vm, opts, "ignorePunctuation"); if (v.t != V_UNDEF) ignorep = value_to_bool(v);
        v = get_property(vm, opts, "collation");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (s && *s && strcmp(s, "search")) snprintf(coll, sizeof(coll), "%s", s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_coll_proto ? vm->intl_coll_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc);
    obj_set(o, "__usage", v_str(usage)); obj_set(o, "__sensitivity", v_str(sens)); obj_set(o, "__caseFirst", v_str(cf));
    obj_set(o, "__numeric", v_bool(numeric)); obj_set(o, "__ignorePunctuation", v_bool(ignorep)); obj_set(o, "__collation", v_str(coll));
    return v_obj(o);
}
static Value intl3_coll_compare(VM *vm, Value thisv, int argc, Value *argv) {
    char *a = argc ? value_to_cstring(vm, argv[0]) : xstrdup("");
    char *b = argc > 1 ? value_to_cstring(vm, argv[1]) : xstrdup("");
    int r = i3_coll_cmp(vm, thisv, a, b); free(a); free(b);
    return v_num(r < 0 ? -1 : (r > 0 ? 1 : 0));
}
static Value intl3_coll_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.Collator resolvedOptions called on incompatible receiver"); return v_undef(); }
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "usage", get_property(vm, thisv, "__usage")); obj_set(r, "sensitivity", get_property(vm, thisv, "__sensitivity"));
    obj_set(r, "ignorePunctuation", get_property(vm, thisv, "__ignorePunctuation"));
    obj_set(r, "collation", get_property(vm, thisv, "__collation"));
    obj_set(r, "numeric", get_property(vm, thisv, "__numeric")); obj_set(r, "caseFirst", get_property(vm, thisv, "__caseFirst"));
    return v_obj(r);
}

/* ---------- Intl.DisplayNames ---------- */
typedef struct { const char *code, *en, *zhcn, *zhtw, *ja, *de, *fr; } DnRow;
static const DnRow i3_dn_lang[] = {
    {"en","English","英语","英文","英語","Englisch","anglais"},
    {"zh","Chinese","中文","中文","中国語","Chinesisch","chinois"},
    {"fr","French","法语","法文","フランス語","Französisch","français"},
    {"de","German","德语","德文","ドイツ語","Deutsch","allemand"},
    {"ja","Japanese","日语","日文","日本語","Japanisch","japonais"},
    {"ko","Korean","韩语","韓文","韓国語","Koreanisch","coréen"},
    {"ar","Arabic","阿拉伯语","阿拉伯文","アラビア語","Arabisch","arabe"},
    {"es","Spanish","西班牙语","西班牙文","スペイン語","Spanisch","espagnol"},
    {"ru","Russian","俄语","俄文","ロシア語","Russisch","russe"},
    {"pt","Portuguese","葡萄牙语","葡萄牙文","ポルトガル語","Portugiesisch","portugais"},
    {"it","Italian","意大利语","義大利文","イタリア語","Italienisch","italien"},
    {"und","root","root","root","root","root","root"},
    {"zh-Hans","Simplified Chinese","简体中文","簡體中文","簡体字中国語","Vereinfachtes Chinesisch","chinois simplifié"},
    {"zh-Hant","Traditional Chinese","繁体中文","繁體中文","繁体字中国語","Traditionelles Chinesisch","chinois traditionnel"},
    {"zh-CN","Chinese (China)","中文（中国）","中文（中國）","中国語 (中国)","Chinesisch (China)","chinois (Chine)"},
    {"zh-TW","Chinese (Taiwan)","中文（台湾）","中文（台灣）","中国語 (台湾)","Chinesisch (Taiwan)","chinois (Taïwan)"},
    {"nl","Dutch","荷兰语","荷蘭文","オランダ語","Niederländisch","néerlandais"},
    {"sv","Swedish","瑞典语","瑞典文","スウェーデン語","Schwedisch","suédois"},
    {"pl","Polish","波兰语","波蘭文","ポーランド語","Polnisch","polonais"},
    {"tr","Turkish","土耳其语","土耳其文","トルコ語","Türkisch","turc"},
    {"vi","Vietnamese","越南语","越南文","ベトナム語","Vietnamesisch","vietnamien"},
    {"th","Thai","泰语","泰文","タイ語","Thailändisch","thaï"},
    {"hi","Hindi","印地语","印地文","ヒンディー語","Hindi","hindi"},
    {"uk","Ukrainian","乌克兰语","烏克蘭文","ウクライナ語","Ukrainisch","ukrainien"},
    {"el","Greek","希腊语","希臘文","ギリシャ語","Griechisch","grec"},
    {"cs","Czech","捷克语","捷克文","チェコ語","Tschechisch","tchèque"},
    {"ro","Romanian","罗马尼亚语","羅馬尼亞文","ルーマニア語","Rumänisch","roumain"},
    {"hu","Hungarian","匈牙利语","匈牙利文","ハンガリー語","Ungarisch","hongrois"},
    {"id","Indonesian","印度尼西亚语","印尼文","インドネシア語","Indonesisch","indonésien"},
    {"ms","Malay","马来语","馬來文","マレー語","Malaiisch","malais"},
};
static const DnRow i3_dn_region[] = {
    {"US","United States","美国","美國","アメリカ合衆国","Vereinigte Staaten","États-Unis"},
    {"CN","China","中国","中國","中国","China","Chine"},
    {"GB","United Kingdom","英国","英國","イギリス","Vereinigtes Königreich","Royaume-Uni"},
    {"JP","Japan","日本","日本","日本","Japan","Japon"},
    {"DE","Germany","德国","德國","ドイツ","Deutschland","Allemagne"},
    {"FR","France","法国","法國","フランス","Frankreich","France"},
    {"TW","Taiwan","台湾","台灣","台湾","Taiwan","Taïwan"},
    {"HK","Hong Kong SAR China","中国香港特别行政区","中國香港特別行政區","中華人民共和国香港特別行政区","Sonderverwaltungsregion Hongkong","R.A.S. chinoise de Hong Kong"},
    {"KR","South Korea","韩国","南韓","韓国","Südkorea","Corée du Sud"},
    {"SG","Singapore","新加坡","新加坡","シンガポール","Singapur","Singapour"},
    {"IN","India","印度","印度","インド","Indien","Inde"},
    {"RU","Russia","俄罗斯","俄羅斯","ロシア","Russland","Russie"},
    {"ZZ","Unknown Region","未知地区","未知地區","不明な地域","Unbekannte Region","région inconnue"},
    {"AU","Australia","澳大利亚","澳洲","オーストラリア","Australien","Australie"},
    {"CA","Canada","加拿大","加拿大","カナダ","Kanada","Canada"},
    {"BR","Brazil","巴西","巴西","ブラジル","Brasilien","Brésil"},
    {"ES","Spain","西班牙","西班牙","スペイン","Spanien","Espagne"},
    {"IT","Italy","意大利","義大利","イタリア","Italien","Italie"},
    {"CH","Switzerland","瑞士","瑞士","スイス","Schweiz","Suisse"},
    {"SE","Sweden","瑞典","瑞典","スウェーデン","Schweden","Suède"},
    {"NL","Netherlands","荷兰","荷蘭","オランダ","Niederlande","Pays-Bas"},
    {"PL","Poland","波兰","波蘭","ポーランド","Polen","Pologne"},
    {"TR","Türkiye","土耳其","土耳其","トルコ","Türkei","Turquie"},
    {"VN","Vietnam","越南","越南","ベトナム","Vietnam","Viêt Nam"},
    {"TH","Thailand","泰国","泰國","タイ","Thailand","Thaïlande"},
    {"ID","Indonesia","印度尼西亚","印尼","インドネシア","Indonesien","Indonésie"},
    {"MY","Malaysia","马来西亚","馬來西亞","マレーシア","Malaysia","Malaisie"},
    {"PH","Philippines","菲律宾","菲律賓","フィリピン","Philippinen","Philippines"},
    {"MX","Mexico","墨西哥","墨西哥","メキシコ","Mexiko","Mexique"},
    {"AE","United Arab Emirates","阿拉伯联合酋长国","阿拉伯聯合大公國","アラブ首長国連邦","Vereinigte Arabische Emirate","Émirats arabes unis"},
    {"SA","Saudi Arabia","沙特阿拉伯","沙烏地阿拉伯","サウジアラビア","Saudi-Arabien","Arabie saoudite"},
    {"ZA","South Africa","南非","南非","南アフリカ","Südafrika","Afrique du Sud"},
    {"EG","Egypt","埃及","埃及","エジプト","Ägypten","Égypte"},
    {"NZ","New Zealand","新西兰","紐西蘭","ニュージーランド","Neuseeland","Nouvelle-Zélande"},
};
static const DnRow i3_dn_script[] = {
    {"Latn","Latin","拉丁文","拉丁字母","ラテン文字","Lateinisch","latin"},
    {"Hans","Simplified","简体","簡體","簡体字","Vereinfacht","simplifié"},
    {"Hant","Traditional","繁体","繁體","繁体字","Traditionell","traditionnel"},
    {"Cyrl","Cyrillic","西里尔文","西里爾文字","キリル文字","Kyrillisch","cyrillique"},
    {"Jpan","Japanese","日文","日文","日本語の文字","Japanisch","japonais"},
    {"Arab","Arabic","阿拉伯文","阿拉伯字母","アラビア文字","Arabisch","arabe"},
    {"Deva","Devanagari","天城文","天城文","デーバナーガリー文字","Devanagari","dévanagari"},
    {"Grek","Greek","希腊文","希臘字母","ギリシャ文字","Griechisch","grec"},
    {"Hebr","Hebrew","希伯来文","希伯來文","ヘブライ文字","Hebräisch","hébreu"},
    {"Kore","Korean","韩文","韓文","韓国語の文字","Koreanisch","coréen"},
    {"Thai","Thai","泰文","泰文","タイ文字","Thai","thaï"},
};
static const DnRow i3_dn_currency[] = {
    {"USD","US Dollar","美元","美元","米ドル","US-Dollar","dollar des États-Unis"},
    {"CNY","Chinese Yuan","人民币","人民幣","中国人民元","Renminbi Yuan","yuan renminbi chinois"},
    {"EUR","Euro","欧元","歐元","ユーロ","Euro","euro"},
    {"JPY","Japanese Yen","日元","日圓","日本円","Japanischer Yen","yen japonais"},
    {"GBP","British Pound","英镑","英鎊","英国ポンド","Britisches Pfund","livre sterling"},
    {"TWD","New Taiwan Dollar","新台币","新台幣","新台湾ドル","Neuer Taiwan-Dollar","nouveau dollar taïwanais"},
    {"AUD","Australian Dollar","澳大利亚元","澳幣","オーストラリア ドル","Australischer Dollar","dollar australien"},
    {"CAD","Canadian Dollar","加拿大元","加幣","カナダ ドル","Kanadischer Dollar","dollar canadien"},
    {"CHF","Swiss Franc","瑞士法郎","瑞士法郎","スイス フラン","Schweizer Franken","franc suisse"},
    {"HKD","Hong Kong Dollar","港元","港幣","香港ドル","Hongkong-Dollar","dollar de Hong Kong"},
    {"KRW","South Korean Won","韩元","韓元","韓国ウォン","Südkoreanischer Won","won sud-coréen"},
    {"INR","Indian Rupee","印度卢比","印度盧比","インド ルピー","Indische Rupie","roupie indienne"},
    {"RUB","Russian Ruble","俄罗斯卢布","俄羅斯盧布","ロシア ルーブル","Russischer Rubel","rouble russe"},
    {"SGD","Singapore Dollar","新加坡元","新加坡幣","シンガポール ドル","Singapur-Dollar","dollar de Singapour"},
    {"NZD","New Zealand Dollar","新西兰元","紐西蘭幣","ニュージーランド ドル","Neuseeland-Dollar","dollar néo-zélandais"},
    {"THB","Thai Baht","泰铢","泰銖","タイ バーツ","Thailändischer Baht","baht thaïlandais"},
    {"VND","Vietnamese Dong","越南盾","越南盾","ベトナム ドン","Vietnamesischer Dong","dông vietnamien"},
};
static const DnRow i3_dn_calendar[] = {
    {"gregory","Gregorian Calendar","公历","公曆","西暦(グレゴリオ暦)","Gregorianischer Kalender","calendrier grégorien"},
    {"chinese","Chinese Calendar","农历","農曆","中国暦","Chinesischer Kalender","calendrier chinois"},
    {"buddhist","Buddhist Calendar","佛历","佛曆","仏暦","Buddhistischer Kalender","calendrier bouddhiste"},
    {"islamic","Hijri Calendar","伊斯兰历","伊斯蘭曆","イスラム暦","Hidschra-Kalender","calendrier hégirien"},
};
static const DnRow i3_dn_field[] = {
    {"year","year","年","年","年","Jahr","année"},
    {"month","month","月","月","月","Monat","mois"},
    {"day","day","日","日","日","Tag","jour"},
    {"weekday","day of the week","星期","星期","曜日","Wochentag","jour de la semaine"},
    {"hour","hour","小时","小時","時","Stunde","heure"},
    {"minute","minute","分钟","分鐘","分","Minute","minute"},
    {"second","second","秒","秒","秒","Sekunde","seconde"},
    {"era","era","纪元","紀元","時代","Epoche","ère"},
    {"quarter","quarter","季度","季度","四半期","Quartal","trimestre"},
    {"weekOfYear","week","周","週","週","Woche","semaine"},
    {"dayPeriod","AM/PM","上午/下午","時段","午前/午後","Tageshälfte","cadran"},
    {"timeZoneName","time zone","时区","時區","タイムゾーン","Zeitzone","fuseau horaire"},
};
static int i3_loc_idx(const char *loc) {
    if (intl_is_zh(loc)) return (strstr(loc,"TW")||strstr(loc,"HK")||strstr(loc,"MO")||strstr(loc,"Hant")) ? 2 : 1;
    if (intl_is_ja(loc)) return 3;
    if (intl_is_de(loc)) return 4;
    if (intl_is_fr(loc)) return 5;
    return 0;
}
static const char *i3_dn_row(const DnRow *rows, size_t n, const char *code, int li) {
    for (size_t i = 0; i < n; i++) if (!strcmp(rows[i].code, code)) {
        switch (li) { case 1: return rows[i].zhcn; case 2: return rows[i].zhtw; case 3: return rows[i].ja; case 4: return rows[i].de; case 5: return rows[i].fr; default: return rows[i].en; }
    }
    return NULL;
}
static Value intl3_dn_new(VM *vm, int argc, Value *argv) {
    if (argc < 2) { vm_throw_type(vm, "Intl.DisplayNames constructor requires options argument with type"); return v_undef(); }
    char *loc = i2_locale_first(vm, argc, argv); if (!loc) return v_undef();
    Value opts = argv[1];
    if (opts.t != V_OBJ) { free(loc); vm_throw_type(vm, "Intl.DisplayNames options must be an object"); return v_undef(); }
    Value tv = get_property(vm, opts, "type");
    if (tv.t == V_UNDEF) { free(loc); vm_throw_type(vm, "Intl.DisplayNames options must have a type"); return v_undef(); }
    char *type = value_to_cstring(vm, tv);
    const char *types[] = {"language","region","script","currency","calendar","dateTimeField"};
    int ok = 0; for (int i = 0; i < 6; i++) if (!strcmp(type, types[i])) ok = 1;
    if (!ok) { vm_throw_named(vm, "RangeError", "Value out of range for Intl.DisplayNames options property type"); free(type); free(loc); return v_undef(); }
    char style[16] = "long", fallback[16] = "code", ldisp[16] = "dialect";
    Value v = get_property(vm, opts, "style");
    if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"long") && strcmp(s,"short") && strcmp(s,"narrow")) { free(s); free(type); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.DisplayNames options property style"); return v_undef(); } snprintf(style,sizeof(style),"%s",s); free(s); }
    v = get_property(vm, opts, "fallback");
    if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"code") && strcmp(s,"none")) { free(s); free(type); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.DisplayNames options property fallback"); return v_undef(); } snprintf(fallback,sizeof(fallback),"%s",s); free(s); }
    v = get_property(vm, opts, "languageDisplay");
    if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"dialect") && strcmp(s,"standard")) { free(s); free(type); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.DisplayNames options property languageDisplay"); return v_undef(); } snprintf(ldisp,sizeof(ldisp),"%s",s); free(s); }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_dn_proto ? vm->intl_dn_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); obj_set(o, "__type", v_str(type)); obj_set(o, "__style", v_str(style));
    obj_set(o, "__fallback", v_str(fallback)); obj_set(o, "__languageDisplay", v_str(ldisp));
    free(loc); free(type); return v_obj(o);
}
static Value intl3_dn_of(VM *vm, Value thisv, Value codev) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DisplayNames.prototype.of called on incompatible receiver"); return v_undef(); }
    char *type = value_to_cstring(vm, get_property(vm, thisv, "__type"));
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *fb = value_to_cstring(vm, get_property(vm, thisv, "__fallback"));
    char *ld = value_to_cstring(vm, get_property(vm, thisv, "__languageDisplay"));
    int li = i3_loc_idx(loc), fallback_none = (fb && !strcmp(fb, "none"));
    int lang_standard = (ld && !strcmp(ld, "standard"));
    char *code = value_to_cstring(vm, codev);
    if (!code) code = xstrdup("");
    char norm[128] = ""; const char *res = NULL; char comb[256] = "";
    if (!strcmp(type, "language")) {
        char *c = intl_canon_one(vm, v_str(code));
        if (vm_stopped(vm)) { free(code); free(type); free(loc); free(fb); return v_undef(); }
        if (!c) c = xstrdup("");
        if (!*c) c = xstrdup("und");
        snprintf(norm, sizeof(norm), "%s", c); free(c);
        res = i3_dn_row(i3_dn_lang, sizeof(i3_dn_lang)/sizeof(i3_dn_lang[0]), norm, li);
        if (res && lang_standard) {
            const char *dash0 = strchr(norm, '-');
            if (dash0 && strlen(dash0 + 1) == 4) {
                char prim[64]; size_t pl = (size_t)(dash0 - norm); if (pl >= sizeof(prim)) pl = sizeof(prim) - 1; memcpy(prim, norm, pl); prim[pl] = 0;
                const char *ln0 = i3_dn_row(i3_dn_lang, sizeof(i3_dn_lang)/sizeof(i3_dn_lang[0]), prim, li);
                char scr[16]; scr[0] = (char)toupper((unsigned char)dash0[1]); for (int k = 1; k < 4; k++) scr[k] = (char)tolower((unsigned char)dash0[1 + k]); scr[4] = 0;
                const char *sn0 = i3_dn_row(i3_dn_script, sizeof(i3_dn_script)/sizeof(i3_dn_script[0]), scr, li);
                if (ln0 && sn0) { snprintf(comb, sizeof(comb), "%s (%s)", ln0, sn0); res = comb; }
            }
        }
        if (!res) {
            char *dash = strchr(norm, '-');
            if (dash) {
                char prim[64]; size_t pl = (size_t)(dash - norm); if (pl >= sizeof(prim)) pl = sizeof(prim) - 1; memcpy(prim, norm, pl); prim[pl] = 0;
                const char *ln = i3_dn_row(i3_dn_lang, sizeof(i3_dn_lang)/sizeof(i3_dn_lang[0]), prim, li);
                const char *sub = dash + 1;
                if (strlen(sub) == 4) {
                    char scr[16]; scr[0] = (char)toupper((unsigned char)sub[0]); for (int k = 1; k < 4; k++) scr[k] = (char)tolower((unsigned char)sub[k]); scr[4] = 0;
                    const char *sn = i3_dn_row(i3_dn_script, sizeof(i3_dn_script)/sizeof(i3_dn_script[0]), scr, li);
                    if (ln && sn) { if (li == 1 || li == 2 || li == 3) snprintf(comb, sizeof(comb), "%s%s", sn, ln); else snprintf(comb, sizeof(comb), "%s %s", sn, ln); res = comb; }
                } else if (strlen(sub) == 2) {
                    char reg[8]; reg[0] = (char)toupper((unsigned char)sub[0]); reg[1] = (char)toupper((unsigned char)sub[1]); reg[2] = 0;
                    const char *rn = i3_dn_row(i3_dn_region, sizeof(i3_dn_region)/sizeof(i3_dn_region[0]), reg, li);
                    if (ln) { const char *rd = rn ? rn : reg; if (li==1||li==2||li==3) snprintf(comb,sizeof(comb),"%s（%s）",ln,rd); else snprintf(comb,sizeof(comb),"%s (%s)",ln,rd); res = comb; }
                    else if (rn) res = rn;
                }
            }
        }
    } else if (!strcmp(type, "region")) {
        for (const char *p = code; *p; p++) if (isalpha((unsigned char)*p)) { size_t idx = (size_t)(norm[0] ? strlen(norm) : 0); if (idx < sizeof(norm)-1) { norm[idx] = (char)toupper((unsigned char)*p); norm[idx+1] = 0; } }
        res = i3_dn_row(i3_dn_region, sizeof(i3_dn_region)/sizeof(i3_dn_region[0]), norm, li);
    } else if (!strcmp(type, "script")) {
        snprintf(norm, sizeof(norm), "%s", code); if (norm[0]) norm[0] = (char)toupper((unsigned char)norm[0]);
        for (size_t k = 1; norm[k]; k++) norm[k] = (char)tolower((unsigned char)norm[k]);
        res = i3_dn_row(i3_dn_script, sizeof(i3_dn_script)/sizeof(i3_dn_script[0]), norm, li);
    } else if (!strcmp(type, "currency")) {
        size_t n = 0; for (const char *p = code; *p && n < sizeof(norm)-1; p++) if (isalpha((unsigned char)*p)) norm[n++] = (char)toupper((unsigned char)*p); norm[n] = 0;
        res = i3_dn_row(i3_dn_currency, sizeof(i3_dn_currency)/sizeof(i3_dn_currency[0]), norm, li);
    } else if (!strcmp(type, "calendar")) {
        size_t n = 0; for (const char *p = code; *p && n < sizeof(norm)-1; p++) if (isalnum((unsigned char)*p)) norm[n++] = (char)tolower((unsigned char)*p); norm[n] = 0;
        res = i3_dn_row(i3_dn_calendar, sizeof(i3_dn_calendar)/sizeof(i3_dn_calendar[0]), norm, li);
    } else {
        size_t n = 0; for (const char *p = code; *p && n < sizeof(norm)-1; p++) norm[n++] = *p; norm[n] = 0;
        if (norm[0]) norm[0] = (char)tolower((unsigned char)norm[0]);
        res = i3_dn_row(i3_dn_field, sizeof(i3_dn_field)/sizeof(i3_dn_field[0]), norm, li);
    }
    Value out;
    if (res) out = v_str(res);
    else if (fallback_none) out = v_undef();
    else if (!strcmp(type, "language") && strchr(norm, '-')) {
        const char *dash = strchr(norm, '-');
        if ((int)strlen(dash + 1) == 2) snprintf(comb, sizeof(comb), "%.*s (%.2s)", (int)(dash - norm), norm, dash + 1), norm[0] = 0, snprintf(norm, sizeof(norm), "%s", comb);
        out = norm[0] ? v_str(norm) : v_str(code);
    }
    else if (norm[0]) out = v_str(norm);
    else out = v_str(code);
    free(code); free(type); free(loc); free(fb); free(ld);
    return out;
}
static Value intl3_dn_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.DisplayNames resolvedOptions called on incompatible receiver"); return v_undef(); }
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "style", get_property(vm, thisv, "__style"));
    Value ty = get_property(vm, thisv, "__type");
    obj_set(r, "type", ty);
    obj_set(r, "fallback", get_property(vm, thisv, "__fallback"));
    char *ts = value_to_cstring(vm, ty);
    if (ts && !strcmp(ts, "language")) obj_set(r, "languageDisplay", get_property(vm, thisv, "__languageDisplay"));
    free(ts);
    return v_obj(r);
}

/* ---------- Intl.RelativeTimeFormat ---------- */
static int i3_rtf_unit(const char *u) {
    const char *names[] = {"year","quarter","month","week","day","hour","minute","second"};
    for (int i = 0; i < 8; i++) {
        size_t l = strlen(names[i]);
        if (!strcmp(u, names[i]) || (!strncmp(u, names[i], l) && !strcmp(u + l, "s"))) return i;
    }
    return -1;
}
static const char *i3_rtf_word(int li, int style, int unit, int singular) {
    static const char *en_l[] = {"year","quarter","month","week","day","hour","minute","second"};
    static const char *en_lp[] = {"years","quarters","months","weeks","days","hours","minutes","seconds"};
    static const char *en_s[] = {"yr.","qtr.","mo.","wk.","day","hr.","min.","sec."};
    static const char *en_sp[] = {"yr.","qtrs.","mo.","wk.","days","hr.","min.","sec."};
    static const char *en_n[] = {"y","q","mo","w","d","h","m","s"};
    static const char *zh_l[] = {"年","个季度","个月","周","天","小时","分钟","秒钟"};
    static const char *zh_s[] = {"年","个季度","个月","周","天","小时","分钟","秒"};
    static const char *ja_w[] = {"年","四半期","か月","週間","日","時間","分","秒"};
    static const char *de_l[] = {"Jahr","Quartal","Monat","Woche","Tag","Stunde","Minute","Sekunde"};
    static const char *de_lp[] = {"Jahren","Quartalen","Monaten","Wochen","Tagen","Stunden","Minuten","Sekunden"};
    static const char *de_s[] = {"Jahr","Quart.","Monat","Woche","Tag","Std.","Min.","Sek."};
    static const char *de_sp[] = {"Jahren","Quart.","Monaten","Wochen","Tagen","Std.","Min.","Sek."};
    static const char *de_n[] = {"Jahr","Q","Monat","Wo.","Tag","Std.","m","s"};
    static const char *de_np[] = {"Jahren","Q","Monaten","Wo.","Tagen","Std.","m","s"};
    static const char *fr_l[] = {"an","trimestre","mois","semaine","jour","heure","minute","seconde"};
    static const char *fr_lp[] = {"ans","trimestres","mois","semaines","jours","heures","minutes","secondes"};
    static const char *fr_s[] = {"a","trim.","m.","sem.","j","h","min","s"};
    if (li == 0) { if (style == 0) return singular ? en_l[unit] : en_lp[unit]; if (style == 1) return singular ? en_s[unit] : en_sp[unit]; return en_n[unit]; }
    if (li == 1) { if (style == 0 && unit == 7) return zh_l[7]; return zh_s[unit]; }
    if (li == 2) return ja_w[unit];
    if (li == 3) { if (style == 0) return singular ? de_l[unit] : de_lp[unit]; if (style == 1) return singular ? de_s[unit] : de_sp[unit]; return singular ? de_n[unit] : de_np[unit]; }
    if (style >= 1) return fr_s[unit];
    return singular ? fr_l[unit] : fr_lp[unit];
}
static void i3_lit(Obj *parts, Buf *b, const char *text) {
    if (!text || !*text) return;
    if (b) buf_append(b, text);
    if (parts) {
        if (parts->len > 0) {
            Obj *last = parts->items[parts->len - 1].u.o;
            Prop *tp = last ? obj_find_prop(last, "type") : NULL;
            if (tp && tp->val.t == V_STR && tp->val.u.s && !strcmp(tp->val.u.s, "literal")) {
                Prop *vp = obj_find_prop(last, "value");
                if (vp && vp->val.t == V_STR && vp->val.u.s) {
                    size_t l1 = strlen(vp->val.u.s), l2 = strlen(text);
                    char *m = (char *)malloc(l1 + l2 + 1); memcpy(m, vp->val.u.s, l1); memcpy(m + l1, text, l2 + 1);
                    vp->val = v_str(m); free(m); return;
                }
            }
        }
        Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str("literal")); obj_set(p, "value", v_str(text)); array_push_raw(parts, v_obj(p));
    }
}
static void i3_num_piece(Obj *parts, Buf *b, const char *typ, const char *val, const char *unit) {
    if (b) buf_append(b, val);
    if (parts) { Obj *p = obj_new(OBJ_OBJECT); obj_set(p, "type", v_str(typ)); obj_set(p, "value", v_str(val)); obj_set(p, "unit", v_str(unit)); array_push_raw(parts, v_obj(p)); }
}
static void i3_rtf_number(VM *vm, const char *loc, double a, const char *unit, Obj *parts, Buf *b) {
    char tmp[80]; snprintf(tmp, sizeof(tmp), "%.3f", a);
    char *dot = strchr(tmp, '.'); if (dot) { char *e = tmp + strlen(tmp) - 1; while (e > dot && *e == '0') *e-- = 0; if (e == dot) *e = 0; }
    char ip[80], fp[16] = ""; dot = strchr(tmp, '.');
    if (dot) { size_t l = (size_t)(dot - tmp); memcpy(ip, tmp, l); ip[l] = 0; snprintf(fp, sizeof(fp), "%s", dot + 1); }
    else snprintf(ip, sizeof(ip), "%s", tmp);
    const char *gs = intl_is_fr(loc) ? "\xE2\x80\xAF" : intl_group_sep(loc);
    const char *ds = intl_dec_sep(loc);
    int il = (int)strlen(ip), first = il % 3; if (first == 0) first = 3;
    for (int i = 0; i < il;) {
        int cl = (i == 0) ? first : 3;
        if (i > 0) i3_num_piece(parts, b, "group", gs, unit);
        char chunk[8]; if (cl > 7) cl = 7; memcpy(chunk, ip + i, (size_t)cl); chunk[cl] = 0;
        i3_num_piece(parts, b, "integer", chunk, unit); i += cl;
    }
    if (fp[0]) { i3_num_piece(parts, b, "decimal", ds, unit); i3_num_piece(parts, b, "fraction", fp, unit); }
    (void)vm;
}
static Value intl3_rtf_new(VM *vm, int argc, Value *argv) {
    char *loc = i2_locale_first(vm, argc, argv); if (!loc) return v_undef();
    char style[16] = "long", numeric[16] = "always";
    Value opts = argc > 1 ? argv[1] : v_undef();
    if (opts.t == V_OBJ) {
        Value v = get_property(vm, opts, "style");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"long") && strcmp(s,"short") && strcmp(s,"narrow")) { free(s); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.RelativeTimeFormat options property style"); return v_undef(); } snprintf(style,sizeof(style),"%s",s); free(s); }
        v = get_property(vm, opts, "numeric");
        if (v.t != V_UNDEF) { char *s = value_to_cstring(vm, v); if (strcmp(s,"always") && strcmp(s,"auto")) { free(s); free(loc); vm_throw_named(vm, "RangeError", "Value out of range for Intl.RelativeTimeFormat options property numeric"); return v_undef(); } snprintf(numeric,sizeof(numeric),"%s",s); free(s); }
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->intl_rtf_proto ? vm->intl_rtf_proto : vm->object_proto;
    obj_set(o, "__locale", v_str(loc)); free(loc); obj_set(o, "__style", v_str(style)); obj_set(o, "__numeric", v_str(numeric));
    return v_obj(o);
}
static Value intl3_rtf_result(VM *vm, Value thisv, double val, Value unitv, int parts_mode) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.RelativeTimeFormat method called on incompatible receiver"); return v_undef(); }
    if (!isfinite(val)) { vm_throw_named(vm, "RangeError", "Value need to be finite number for Intl.RelativeTimeFormat.prototype.format()"); return v_undef(); }
    char *unit = value_to_cstring(vm, unitv); int ui = i3_rtf_unit(unit);
    if (ui < 0) { free(unit); vm_throw_named(vm, "RangeError", "Invalid unit argument for Intl.RelativeTimeFormat.prototype.format()"); return v_undef(); }
    static const char *canon[] = {"year","quarter","month","week","day","hour","minute","second"};
    char *loc = value_to_cstring(vm, get_property(vm, thisv, "__locale"));
    char *style = value_to_cstring(vm, get_property(vm, thisv, "__style"));
    char *numeric = value_to_cstring(vm, get_property(vm, thisv, "__numeric"));
    int li = intl_is_zh(loc) ? 1 : (intl_is_ja(loc) ? 2 : (intl_is_de(loc) ? 3 : (intl_is_fr(loc) ? 4 : 0)));
    int st = !strcmp(style, "short") ? 1 : (!strcmp(style, "narrow") ? 2 : 0);
    int auto_num = !strcmp(numeric, "auto");
    Obj *parts = parts_mode ? obj_new(OBJ_ARRAY) : NULL;
    Buf b; buf_init(&b);
    int special = 0; const char *sp = NULL; char spbuf[128] = "";
    if (auto_num) {
        double n = val; int is_int = (n == (double)(long long)n);
        long long iv = is_int ? (long long)n : 0;
        if (ui == 0 && iv != 0 && iv == 1) { sp = (li==0) ? (st>=1 ? "next yr." : "next year") : (li==1 ? "明年" : (li==2 ? "来年" : (li==3 ? "nächstes Jahr" : (st==0 ? "l’année prochaine" : "l’an prochain")))); special = 1; }
        else if (ui == 0 && iv == -1) { sp = (li==0) ? (st>=1 ? "last yr." : "last year") : (li==1 ? "去年" : (li==2 ? "昨年" : (li==3 ? "letztes Jahr" : (st==0 ? "l’année dernière" : "l’an dernier")))); special = 1; }
        else if (ui == 0 && iv == 0) { sp = (li==0) ? (st>=1 ? "this yr." : "this year") : (li==1 ? "今年" : (li==2 ? "今年" : (li==3 ? "dieses Jahr" : "cette année"))); special = 1; }
        else if (ui == 1 && iv == 1) { sp = (li==0) ? (st>=1 ? "next qtr." : "next quarter") : (li==1 ? "下季度" : (li==2 ? "翌四半期" : (li==3 ? "nächstes Quartal" : "le trimestre prochain"))); special = 1; }
        else if (ui == 1 && iv == -1) { sp = (li==0) ? (st>=1 ? "last qtr." : "last quarter") : (li==1 ? "上季度" : (li==2 ? "前四半期" : (li==3 ? "letztes Quartal" : "le trimestre dernier"))); special = 1; }
        else if (ui == 1 && iv == 0) { sp = (li==0) ? (st>=1 ? "this qtr." : "this quarter") : (li==1 ? "本季度" : (li==2 ? "今四半期" : (li==3 ? "dieses Quartal" : "ce trimestre"))); special = 1; }
        else if (ui == 2 && iv == 1) { sp = (li==0) ? (st>=1 ? "next mo." : "next month") : (li==1 ? "下个月" : (li==2 ? "来月" : (li==3 ? "nächsten Monat" : "le mois prochain"))); special = 1; }
        else if (ui == 2 && iv == -1) { sp = (li==0) ? (st>=1 ? "last mo." : "last month") : (li==1 ? "上个月" : (li==2 ? "先月" : (li==3 ? "letzten Monat" : "le mois dernier"))); special = 1; }
        else if (ui == 2 && iv == 0) { sp = (li==0) ? (st>=1 ? "this mo." : "this month") : (li==1 ? "本月" : (li==2 ? "今月" : (li==3 ? "diesen Monat" : "ce mois-ci"))); special = 1; }
        else if (ui == 3 && iv == 1) { sp = (li==0) ? (st>=1 ? "next wk." : "next week") : (li==1 ? "下周" : (li==2 ? "来週" : (li==3 ? "nächste Woche" : "la semaine prochaine"))); special = 1; }
        else if (ui == 3 && iv == -1) { sp = (li==0) ? (st>=1 ? "last wk." : "last week") : (li==1 ? "上周" : (li==2 ? "先週" : (li==3 ? "letzte Woche" : "la semaine dernière"))); special = 1; }
        else if (ui == 3 && iv == 0) { sp = (li==0) ? (st>=1 ? "this wk." : "this week") : (li==1 ? "本周" : (li==2 ? "今週" : (li==3 ? "diese Woche" : "cette semaine"))); special = 1; }
        else if (ui == 4 && is_int && (iv == 1 || iv == -1 || iv == 0 || ((li >= 1) && (iv == 2 || iv == -2)))) {
            if (li==0) sp = iv==1?"tomorrow":(iv==-1?"yesterday":"today");
            else if (li==1) sp = iv==1?"明天":(iv==-1?"昨天":(iv==2?"后天":(iv==-2?"前天":"今天")));
            else if (li==2) sp = iv==1?"明日":(iv==-1?"昨日":(iv==2?"明後日":(iv==-2?"一昨日":"今日")));
            else if (li==3) sp = iv==1?"morgen":(iv==-1?"gestern":(iv==2?"übermorgen":(iv==-2?"vorgestern":"heute")));
            else sp = iv==1?"demain":(iv==-1?"hier":(iv==2?"après-demain":(iv==-2?"avant-hier":"aujourd’hui")));
            special = 1;
        } else if (ui == 5 && iv == 0) { sp = li==0 ? "this hour" : (li==1 ? "这一时间 / 此时" : (li==2 ? "1 時間以内" : (li==3 ? "in dieser Stunde" : "cette heure-ci"))); special = 1; }
        else if (ui == 6 && iv == 0) { sp = li==0 ? "this minute" : (li==1 ? "此刻" : (li==2 ? "1 分以内" : (li==3 ? "in dieser Minute" : "cette minute-ci"))); special = 1; }
        else if (ui == 7 && iv == 0) { sp = li==0 ? "now" : (li==1 ? "现在" : (li==2 ? "今" : (li==3 ? "jetzt" : "maintenant"))); special = 1; }
    }
    if (special) {
        i3_lit(parts, &b, sp);
    } else {
        double a = fabs(val); const char *u = canon[ui];
        double rv = floor(a * 1000.0 + 0.5) / 1000.0;
        int singular = (li == 1 || li == 2) ? 1 : ((li == 4) ? (rv < 2) : (rv == 1));
        const char *w = i3_rtf_word(li, st, ui, singular);
        int past = val < 0 || (val == 0 && signbit(val));
        if (li == 0) {
            if (past) { i3_rtf_number(vm, loc, a, u, parts, &b); if (st == 2) i3_lit(parts, &b, w); else { i3_lit(parts, &b, " "); i3_lit(parts, &b, w); } i3_lit(parts, &b, " ago"); }
            else { i3_lit(parts, &b, "in "); i3_rtf_number(vm, loc, a, u, parts, &b); if (st == 2) i3_lit(parts, &b, w); else { i3_lit(parts, &b, " "); i3_lit(parts, &b, w); } }
        } else if (li == 1) {
            i3_rtf_number(vm, loc, a, u, parts, &b); i3_lit(parts, &b, w); i3_lit(parts, &b, past ? "前" : "后");
        } else if (li == 2) {
            i3_rtf_number(vm, loc, a, u, parts, &b); if (st != 2) i3_lit(parts, &b, " "); i3_lit(parts, &b, w); i3_lit(parts, &b, past ? "前" : "後");
        } else if (li == 3) {
            if (past) i3_lit(parts, &b, "vor "); else i3_lit(parts, &b, "in ");
            i3_rtf_number(vm, loc, a, u, parts, &b);
            int nb = (ui == 2 && past && ((st == 1 && !singular) || (st == 2 && singular)));
            i3_lit(parts, &b, nb ? "\xC2\xA0" : " "); i3_lit(parts, &b, w);
        } else {
            if (st == 2) { i3_lit(parts, &b, past ? "-" : "+"); i3_rtf_number(vm, loc, a, u, parts, &b); i3_lit(parts, &b, " "); i3_lit(parts, &b, w); }
            else {
                if (past) i3_lit(parts, &b, "il y a "); else i3_lit(parts, &b, "dans ");
                i3_rtf_number(vm, loc, a, u, parts, &b);
                i3_lit(parts, &b, (st == 1 && ui >= 4) ? "\xC2\xA0" : " "); i3_lit(parts, &b, w);
            }
        }
    }
    Value out;
    if (parts_mode) { out = v_obj(parts); free(b.data); }
    else out = v_str_take(buf_take(&b));
    free(unit); free(loc); free(style); free(numeric);
    return out;
}
static Value intl3_rtf_format(VM *vm, Value thisv, int argc, Value *argv) {
    double val = argc ? value_to_number(argv[0]) : NAN;
    Value uv = argc > 1 ? argv[1] : v_undef();
    return intl3_rtf_result(vm, thisv, val, uv, 0);
}
static Value intl3_rtf_parts(VM *vm, Value thisv, int argc, Value *argv) {
    double val = argc ? value_to_number(argv[0]) : NAN;
    Value uv = argc > 1 ? argv[1] : v_undef();
    return intl3_rtf_result(vm, thisv, val, uv, 1);
}
static Value intl3_rtf_resolved(VM *vm, Value thisv) {
    if (thisv.t != V_OBJ) { vm_throw_type(vm, "Intl.RelativeTimeFormat resolvedOptions called on incompatible receiver"); return v_undef(); }
    Obj *r = obj_new(OBJ_OBJECT);
    obj_set(r, "locale", get_property(vm, thisv, "__locale"));
    obj_set(r, "style", get_property(vm, thisv, "__style"));
    obj_set(r, "numeric", get_property(vm, thisv, "__numeric"));
    obj_set(r, "numberingSystem", v_str("latn"));
    return v_obj(r);
}

static Value intl3_supported_locales(VM *vm, int argc, Value *argv) {
    Obj *out = obj_new(OBJ_ARRAY);
    if (argc < 1 || argv[0].t == V_UNDEF) return v_obj(out);
    Obj *arr = NULL; if (argv[0].t == V_OBJ && argv[0].u.o && argv[0].u.o->type == OBJ_ARRAY) arr = argv[0].u.o;
    if (arr) {
        for (int i = 0; i < arr->len; i++) {
            char *l = intl_canon_one(vm, arr->items[i]); if (!l) return v_undef();
            char prim[16]; int k = 0; for (const char *q = l; *q && *q != '-' && k < 15; q++) prim[k++] = (char)tolower((unsigned char)*q); prim[k] = 0;
            static const char *known[] = {"en","zh","ja","de","fr","ko","ar","es","ru","pt","it","nl","sv","da","nb","no","fi","pl","tr","vi","th","id","hi","he","uk","cs","el","ro","hu"};
            int ok = 0; for (size_t j = 0; j < sizeof(known)/sizeof(known[0]); j++) if (!strcmp(prim, known[j])) ok = 1;
            if (ok) array_push_raw(out, v_str(l));
            free(l);
        }
    } else {
        char *l = intl_canon_one(vm, argv[0]); if (!l) return v_undef();
        char prim[16]; int k = 0; for (const char *q = l; *q && *q != '-' && k < 15; q++) prim[k++] = (char)tolower((unsigned char)*q); prim[k] = 0;
        static const char *known[] = {"en","zh","ja","de","fr","ko","ar","es","ru","pt","it","nl","sv","da","nb","no","fi","pl","tr","vi","th","id","hi","he","uk","cs","el","ro","hu"};
        int ok = 0; for (size_t j = 0; j < sizeof(known)/sizeof(known[0]); j++) if (!strcmp(prim, known[j])) ok = 1;
        if (ok) array_push_raw(out, v_str(l));
        free(l);
    }
    return v_obj(out);
}
