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
