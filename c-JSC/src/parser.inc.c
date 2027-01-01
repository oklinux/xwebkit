/* ============================ Lexer ============================ */

typedef enum { TK_EOF, TK_NUM, TK_STR, TK_IDENT, TK_PUNCT, TK_TEMPLATE } TokType;
typedef struct {
    TokType type;
    double num;
    int biglit;
    int legacy;
    int escaped;
    int plain;
    char *str;
    size_t pos;
} Token;

typedef struct {
    const char *src;
    size_t pos;
    size_t prev_end;
    Token cur;
    int failed;
    int in_gen;
    int in_async;
    int allow_top_await;
    int no_lex_decl;
    int func_depth;
    int is_module;
    int static_block_depth;
    int static_block_base;
    int super_prop_ok;
    int super_call_ok;
    int no_in;
    int allow_new_target;
    char err[256];
} Parser;

static void parse_error(Parser *p, const char *fmt, ...) {
    if (p->failed) return;
    p->failed = 1;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->err, sizeof(p->err), fmt, ap);
    va_end(ap);
}

static void skip_ws(Parser *p) {
    /* Hashbang comment is allowed only at the very start of a Script source. */
    if (p->pos == 0 && p->src[0] == '#' && p->src[1] == '!') {
        p->pos = 2;
        while (p->src[p->pos] && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') p->pos++;
    }
    for (;;) {
        char c = p->src[p->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            p->pos++;
            continue;
        }
        if (c == '/' && p->src[p->pos + 1] == '/') {
            p->pos += 2;
            while (p->src[p->pos] && p->src[p->pos] != '\n') p->pos++;
            continue;
        }
        if (c == '/' && p->src[p->pos + 1] == '*') {
            p->pos += 2;
            while (p->src[p->pos] && !(p->src[p->pos] == '*' && p->src[p->pos + 1] == '/')) p->pos++;
            if (p->src[p->pos]) p->pos += 2;
            continue;
        }
        break;
    }
}

static int is_ident_start(char c) { return isalpha((unsigned char)c) || c == '_' || c == '$'; }
static int is_ident_part(char c) { return isalnum((unsigned char)c) || c == '_' || c == '$'; }

static void utf8_encode(Buf *b, unsigned cp) {
    if (cp <= 0x7f) buf_putc(b, (char)cp);
    else if (cp <= 0x7ff) {
        buf_putc(b, (char)(0xc0 | (cp >> 6)));
        buf_putc(b, (char)(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        buf_putc(b, (char)(0xe0 | (cp >> 12)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3f)));
        buf_putc(b, (char)(0x80 | (cp & 0x3f)));
    } else if (cp <= 0x10ffff) {
        buf_putc(b, (char)(0xf0 | (cp >> 18)));
        buf_putc(b, (char)(0x80 | ((cp >> 12) & 0x3f)));
        buf_putc(b, (char)(0x80 | ((cp >> 6) & 0x3f)));
        buf_putc(b, (char)(0x80 | (cp & 0x3f)));
    }
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int num_base_val(char c, int base) {
    int v = hexval(c);
    return (v >= 0 && v < base) ? v : -1;
}

/* Scan digits in the given base, allowing '_' separators between digits.
 * Invalid separator placement is reported through *bad while scanning still
 * advances so malformed literals are consumed as a single numeric token. */
static int scan_num_digits(const char *s, size_t *pp, int base, int allow_sep, int *bad) {
    size_t p = *pp;
    int any = 0;
    for (;;) {
        if (num_base_val(s[p], base) >= 0) {
            any = 1;
            p++;
            continue;
        }
        if (s[p] == '_') {
            if (!allow_sep || !any || num_base_val(s[p + 1], base) < 0) *bad = 1;
            p++;
            continue;
        }
        break;
    }
    *pp = p;
    return any;
}

static int num_follow_bad(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$';
}

static char *xstrndup_num(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] != '_') p[j++] = s[i];
    }
    p[j] = 0;
    return p;
}

/* Decode a Unicode escape sequence beginning at s[upos] == 'u'. Supports
 * \uXXXX and \u{...}; returns 1 on success and stores the index just past
 * the escape sequence in *next. */
static int decode_u_escape(const char *s, size_t n, size_t upos, unsigned *cp, size_t *next) {
    if (upos >= n || s[upos] != 'u' || upos + 1 >= n) return 0;
    if (s[upos + 1] == '{') {
        size_t j = upos + 2;
        unsigned v = 0;
        int digits = 0, overflow = 0;
        while (j < n && hexval(s[j]) >= 0) {
            if (v > 0x10ffffu / 16u) overflow = 1;
            v = (v << 4) | (unsigned)hexval(s[j]);
            j++; digits++;
        }
        if (digits == 0 || overflow || v > 0x10ffffu || j >= n || s[j] != '}') return 0;
        *cp = v;
        *next = j + 1;
        return 1;
    }
    if (upos + 5 > n) return 0;
    unsigned v = 0;
    for (size_t k = 1; k <= 4; k++) {
        int h = hexval(s[upos + k]);
        if (h < 0) return 0;
        v = (v << 4) | (unsigned)h;
    }
    *cp = v;
    *next = upos + 5;
    return 1;
}

/* Combine a decoded high surrogate with an immediately following \u escape
 * that decodes to a low surrogate, producing the UTF-8 scalar value. Lone
 * surrogates are left untouched (WTF-8) for String API compatibility. */
static int combine_surrogate_pair(const char *s, size_t n, size_t pos, unsigned hi, unsigned *cp, size_t *next) {
    if (hi < 0xD800u || hi > 0xDBFFu) return 0;
    if (pos + 1 >= n || s[pos] != '\\' || s[pos + 1] != 'u') return 0;
    unsigned lo = 0;
    size_t n2 = 0;
    if (!decode_u_escape(s, n, pos + 1, &lo, &n2)) return 0;
    if (lo < 0xDC00u || lo > 0xDFFFu) return 0;
    *cp = 0x10000u + ((hi - 0xD800u) << 10) + (lo - 0xDC00u);
    *next = n2;
    return 1;
}

/* Unicode identifier classification using the generated Unicode tables.
 * ECMAScript IdentifierStart/IdentifierPart build on ID_Start/ID_Continue,
 * plus '$', '_', and for IdentifierPart ZWNJ/ZWJ. */
static int rx_u_range_has(const RxURange *r, int n, unsigned cp) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (cp < r[mid].lo) hi = mid - 1;
        else if (cp > r[mid].hi) lo = mid + 1;
        else return 1;
    }
    return 0;
}
static int u_id_prop_has(const char *prop, unsigned cp) {
    static const RxURange *rs = NULL;
    static const RxURange *rc = NULL;
    static int ns = 0, nc = 0;
    if (!rs) rx_unicode_lookup(NULL, "ID_Start", &rs, &ns);
    if (!rc) rx_unicode_lookup(NULL, "ID_Continue", &rc, &nc);
    if (!strcmp(prop, "ID_Start")) return rx_u_range_has(rs, ns, cp);
    return rx_u_range_has(rc, nc, cp);
}
static int is_ident_start_cp(unsigned cp) {
    if (cp < 0x80) return is_ident_start((char)cp);
    return u_id_prop_has("ID_Start", cp);
}
static int is_ident_part_cp(unsigned cp) {
    if (cp < 0x80) return is_ident_part((char)cp);
    if (cp == 0x200C || cp == 0x200D) return 1;
    return u_id_prop_has("ID_Continue", cp);
}
/* Decode one well-formed UTF-8 scalar at s[pos]. */
static int decode_utf8_scalar(const char *s, size_t n, size_t pos, unsigned *cp, size_t *next) {
    const unsigned char *u = (const unsigned char *)s;
    if (pos >= n) return 0;
    unsigned b0 = u[pos];
    if (b0 < 0x80) {
        *cp = b0;
        *next = pos + 1;
        return 1;
    }
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        if (pos + 1 >= n || (u[pos + 1] & 0xC0) != 0x80) return 0;
        *cp = ((b0 & 0x1F) << 6) | (u[pos + 1] & 0x3F);
        *next = pos + 2;
        return 1;
    }
    if (b0 >= 0xE0 && b0 <= 0xEF) {
        if (pos + 2 >= n || (u[pos + 1] & 0xC0) != 0x80 || (u[pos + 2] & 0xC0) != 0x80) return 0;
        if (b0 == 0xE0 && u[pos + 1] < 0xA0) return 0;
        if (b0 == 0xED && u[pos + 1] >= 0xA0) return 0;
        *cp = ((b0 & 0x0F) << 12) | ((u[pos + 1] & 0x3F) << 6) | (u[pos + 2] & 0x3F);
        *next = pos + 3;
        return 1;
    }
    if (b0 >= 0xF0 && b0 <= 0xF4) {
        if (pos + 3 >= n || (u[pos + 1] & 0xC0) != 0x80 || (u[pos + 2] & 0xC0) != 0x80 || (u[pos + 3] & 0xC0) != 0x80) return 0;
        if (b0 == 0xF0 && u[pos + 1] < 0x90) return 0;
        if (b0 == 0xF4 && u[pos + 1] >= 0x90) return 0;
        *cp = ((b0 & 0x07) << 18) | ((u[pos + 1] & 0x3F) << 12) | ((u[pos + 2] & 0x3F) << 6) | (u[pos + 3] & 0x3F);
        *next = pos + 4;
        return 1;
    }
    return 0;
}
/* Decode one IdentifierStart/IdentifierPart character, either raw UTF-8 or a
 * Unicode escape (\uXXXX / \u{...}). Returns 1 on success, sets *escaped when
 * the character came from an escape and *next to the index after it. */
static int ident_char_at(const char *s, size_t n, size_t pos, int is_start, int *escaped, unsigned *cp, size_t *next) {
    if (pos >= n) return 0;
    if (s[pos] == '\\') {
        if (!decode_u_escape(s, n, pos + 1, cp, next)) return 0;
        if (is_start ? !is_ident_start_cp(*cp) : !is_ident_part_cp(*cp)) return 0;
        if (escaped) *escaped = 1;
        return 1;
    }
    if (!decode_utf8_scalar(s, n, pos, cp, next)) return 0;
    if (is_start ? !is_ident_start_cp(*cp) : !is_ident_part_cp(*cp)) return 0;
    return 1;
}
/* Scan an IdentifierName (optional leading '#') starting at start. Returns -1
 * on success or 0 on error after reporting it. */
static int scan_identifier(Parser *p, size_t start, int allow_hash, char **out, int *escaped_out, size_t *end_out) {
    size_t n = strlen(p->src), pos = start;
    int escaped = 0;
    if (allow_hash && p->src[pos] == '#') pos++;
    Buf b; buf_init(&b);
    if (allow_hash && p->src[start] == '#') buf_putc(&b, '#');
    unsigned cp = 0; size_t nxt = 0;
    if (!ident_char_at(p->src, n, pos, 1, &escaped, &cp, &nxt)) {
        free(b.data);
        return 0;
    }
    if (p->src[pos] == '\\') utf8_encode(&b, cp);
    else buf_append_n(&b, p->src + pos, nxt - pos);
    pos = nxt;
    for (;;) {
        int e2 = 0;
        if (!ident_char_at(p->src, n, pos, 0, &e2, &cp, &nxt)) {
            if (p->src[pos] == '\\') { free(b.data); return 0; }
            break;
        }
        if (e2) escaped = 1;
        if (p->src[pos] == '\\') utf8_encode(&b, cp);
        else buf_append_n(&b, p->src + pos, nxt - pos);
        pos = nxt;
    }
    *out = buf_take(&b);
    if (escaped_out) *escaped_out = escaped;
    if (end_out) *end_out = pos;
    return 1;
}
static int is_reserved_word_str(const char *s) {
    if (!s) return 0;
    static const char *const kws[] = {
        "break", "case", "catch", "class", "const", "continue", "debugger",
        "default", "delete", "do", "else", "enum", "export", "extends",
        "false", "finally", "for", "function", "if", "import", "in",
        "instanceof", "new", "null", "return", "super", "switch", "this",
        "throw", "true", "try", "typeof", "var", "void", "while", "with",
        "enum", NULL
    };
    for (int i = 0; kws[i]; i++) if (!strcmp(s, kws[i])) return 1;
    return 0;
}
/* Reserved in every context, whether written literally or via a Unicode escape. */
static int token_reserved_word(Parser *p) {
    return p->cur.type == TK_IDENT && is_reserved_word_str(p->cur.str);
}
static int is_strict_reserved_word_str(const char *s) {
    if (!s) return 0;
    static const char *const kws[] = {
        "implements", "interface", "let", "package", "private", "protected",
        "public", "static", "yield", NULL
    };
    for (int i = 0; kws[i]; i++) if (!strcmp(s, kws[i])) return 1;
    return 0;
}

static int regexp_flags_syntax_ok(const char *s) {
    const char *order = "dgimsuvy";
    int seen[256]; memset(seen, 0, sizeof(seen));
    if (!s) return 1;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (!strchr(order, (int)c) || seen[c]) return 0;
        seen[c] = 1;
    }
    if (seen[(unsigned char)'u'] && seen[(unsigned char)'v']) return 0;
    return 1;
}

static int template_regex_allowed(const char *s, size_t start, size_t pos) {
    size_t i = pos;
    while (i > start && (s[i - 1] == ' ' || s[i - 1] == '\t' || s[i - 1] == '\r' || s[i - 1] == '\n')) i--;
    if (i <= start) return 1;
    char c = s[i - 1];
    if (strchr("([{,:;=!&|?+-*%^~<>", c)) return 1;
    if (isalpha((unsigned char)c) || c == '_' || c == '$') {
        size_t j = i;
        while (j > start && (isalnum((unsigned char)s[j - 1]) || s[j - 1] == '_' || s[j - 1] == '$')) j--;
        char w[24];
        size_t wl = i - j;
        if (wl >= sizeof(w)) return 0;
        memcpy(w, s + j, wl); w[wl] = 0;
        return !strcmp(w, "return") || !strcmp(w, "typeof") || !strcmp(w, "void") || !strcmp(w, "delete") ||
               !strcmp(w, "in") || !strcmp(w, "of") || !strcmp(w, "instanceof") || !strcmp(w, "new") ||
               !strcmp(w, "case") || !strcmp(w, "do") || !strcmp(w, "else") || !strcmp(w, "yield") ||
               !strcmp(w, "await") || !strcmp(w, "throw");
    }
    return 0;
}

static size_t skip_regex_literal(const char *s, size_t i, size_t n) {
    if (i >= n || s[i] != '/') return i;
    i++;
    int in_class = 0;
    while (i < n) {
        char c = s[i++];
        if (c == '\\') { if (i < n) i++; continue; }
        if (c == '[') { in_class = 1; continue; }
        if (c == ']') { in_class = 0; continue; }
        if (c == '/' && !in_class) {
            while (i < n && isalpha((unsigned char)s[i])) i++;
            return i;
        }
        if (c == '\n' || c == '\r') return i - 1;
    }
    return i;
}

static size_t skip_template_literal(const char *s, size_t i, size_t n) {
    if (i >= n || s[i] != '`') return i;
    i++;
    while (i < n) {
        char c = s[i];
        if (c == '\\') { i += (i + 1 < n) ? 2 : 1; continue; }
        if (c == '`') return i + 1;
        if (c == '$' && i + 1 < n && s[i + 1] == '{') {
            i += 2;
            size_t startpos = i;
            int depth = 1;
            while (i < n && depth > 0) {
                char d = s[i];
                if (d == '\'' || d == '"') {
                    char q = d; i++;
                    while (i < n) {
                        if (s[i] == '\\' && i + 1 < n) { i += 2; continue; }
                        if (s[i] == q) { i++; break; }
                        i++;
                    }
                } else if (d == '`') {
                    i = skip_template_literal(s, i, n);
                } else if (d == '/' && !(i + 1 < n && (s[i + 1] == '/' || s[i + 1] == '*')) && template_regex_allowed(s, startpos, i)) {
                    i = skip_regex_literal(s, i, n);
                } else if (d == '/' && i + 1 < n && s[i + 1] == '/') {
                    i += 2;
                    while (i < n && s[i] != '\n' && s[i] != '\r') i++;
                } else if (d == '/' && i + 1 < n && s[i + 1] == '*') {
                    i += 2;
                    while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
                    if (i + 1 < n) i += 2;
                } else if (d == '{') { depth++; i++; }
                else if (d == '}') { depth--; i++; }
                else i++;
            }
            continue;
        }
        i++;
    }
    return i;
}

static void lex_next(Parser *p) {
    p->prev_end = p->pos;
    skip_ws(p);
    memset(&p->cur, 0, sizeof(p->cur));
    p->cur.pos = p->pos;
    char c = p->src[p->pos];
    if (!c) { p->cur.type = TK_EOF; return; }

    if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)p->src[p->pos + 1]))) {
        size_t start = p->pos;
        int bad = 0;
        if (c == '0' && (p->src[p->pos + 1] == 'b' || p->src[p->pos + 1] == 'B' || p->src[p->pos + 1] == 'o' || p->src[p->pos + 1] == 'O')) {
            int base = (p->src[p->pos + 1] == 'b' || p->src[p->pos + 1] == 'B') ? 2 : 8;
            p->pos += 2;
            int any = scan_num_digits(p->src, &p->pos, base, 1, &bad);
            if (!any) bad = 1;
            if (p->src[p->pos] == 'n') {
                p->pos++;
                if (num_follow_bad(p->src[p->pos])) bad = 1;
                if (bad) {
                    parse_error(p, "invalid numeric literal");
                } else {
                    p->cur.biglit = 1;
                    p->cur.str = xstrndup_num(p->src + start, p->pos - start - 1);
                }
                p->cur.type = TK_NUM;
                return;
            }
            if (num_follow_bad(p->src[p->pos])) bad = 1;
            if (bad) {
                parse_error(p, "invalid numeric literal");
                p->cur.type = TK_NUM;
                return;
            }
            char *tmp = xstrndup_num(p->src + start, p->pos - start);
            p->cur.num = (double)strtoul(tmp + 2, NULL, base);
            free(tmp);
        } else if (c == '0' && (p->src[p->pos + 1] == 'x' || p->src[p->pos + 1] == 'X')) {
            p->pos += 2;
            int any = scan_num_digits(p->src, &p->pos, 16, 1, &bad);
            if (!any) bad = 1;
            if (p->src[p->pos] == 'n') {
                p->pos++;
                if (num_follow_bad(p->src[p->pos])) bad = 1;
                if (bad) {
                    parse_error(p, "invalid numeric literal");
                } else {
                    p->cur.biglit = 1;
                    p->cur.str = xstrndup_num(p->src + start, p->pos - start - 1);
                }
                p->cur.type = TK_NUM;
                return;
            }
            if (num_follow_bad(p->src[p->pos])) bad = 1;
            if (bad) {
                parse_error(p, "invalid numeric literal");
                p->cur.type = TK_NUM;
                return;
            }
            char *tmp = xstrndup_num(p->src + start, p->pos - start);
            p->cur.num = (double)strtoull(tmp + 2, NULL, 16);
            free(tmp);
        } else if (c == '0' && isdigit((unsigned char)p->src[p->pos + 1])) {
            size_t q = p->pos;
            int had89 = 0;
            while (isdigit((unsigned char)p->src[q])) {
                if (p->src[q] == '8' || p->src[q] == '9') had89 = 1;
                q++;
            }
            if (p->src[q] == '_') {
                parse_error(p, "invalid numeric separator in legacy octal literal");
                p->pos = q;
                p->cur.type = TK_NUM;
                return;
            }
            int is_float = (p->src[q] == '.' || p->src[q] == 'e' || p->src[q] == 'E');
            p->pos = q;
            p->cur.legacy = 1;
            if (p->src[p->pos] == 'n') {
                parse_error(p, "invalid BigInt literal with leading zero");
                p->cur.type = TK_NUM;
                return;
            }
            if (is_float) {
                if (p->src[p->pos] == '.') {
                    p->pos++;
                    while (isdigit((unsigned char)p->src[p->pos])) p->pos++;
                    if (p->src[p->pos] == '_') {
                        parse_error(p, "invalid numeric separator");
                        p->cur.type = TK_NUM;
                        return;
                    }
                }
                if (p->src[p->pos] == 'e' || p->src[p->pos] == 'E') {
                    p->pos++;
                    if (p->src[p->pos] == '+' || p->src[p->pos] == '-') p->pos++;
                    if (p->src[p->pos] == '_') {
                        parse_error(p, "invalid numeric separator");
                        p->cur.type = TK_NUM;
                        return;
                    }
                    if (!isdigit((unsigned char)p->src[p->pos])) {
                        parse_error(p, "invalid exponent");
                        p->cur.type = TK_NUM;
                        return;
                    }
                    while (isdigit((unsigned char)p->src[p->pos])) p->pos++;
                    if (p->src[p->pos] == '_') {
                        parse_error(p, "invalid numeric separator");
                        p->cur.type = TK_NUM;
                        return;
                    }
                }
                char *tmp = xstrndup(p->src + start, p->pos - start);
                p->cur.num = strtod(tmp, NULL);
                free(tmp);
            } else {
                char *tmp = xstrndup(p->src + start, p->pos - start);
                p->cur.num = (double)strtoul(tmp + 1, NULL, had89 ? 10 : 8);
                free(tmp);
            }
        } else {
            if (c == '0' && p->src[p->pos + 1] == '_') bad = 1;
            scan_num_digits(p->src, &p->pos, 10, 1, &bad);
            int has_dot = 0, has_exp = 0;
            if (p->src[p->pos] == '.') {
                has_dot = 1;
                p->pos++;
                scan_num_digits(p->src, &p->pos, 10, 1, &bad);
            }
            if (p->src[p->pos] == 'e' || p->src[p->pos] == 'E') {
                has_exp = 1;
                p->pos++;
                if (p->src[p->pos] == '+' || p->src[p->pos] == '-') p->pos++;
                if (p->src[p->pos] == '_') bad = 1;
                int eany = scan_num_digits(p->src, &p->pos, 10, 1, &bad);
                if (!eany) bad = 1;
            }
            if (p->src[p->pos] == 'n') {
                p->pos++;
                if (num_follow_bad(p->src[p->pos])) bad = 1;
                if (bad || has_dot || has_exp) {
                    parse_error(p, "invalid BigInt literal");
                    p->cur.type = TK_NUM;
                    return;
                }
                p->cur.biglit = 1;
                p->cur.str = xstrndup_num(p->src + start, p->pos - start - 1);
                p->cur.type = TK_NUM;
                return;
            }
            if (num_follow_bad(p->src[p->pos])) bad = 1;
            if (bad) {
                parse_error(p, "invalid numeric literal");
                p->cur.type = TK_NUM;
                return;
            }
            char *tmp = xstrndup_num(p->src + start, p->pos - start);
            p->cur.num = strtod(tmp, NULL);
            free(tmp);
        }
        p->cur.type = TK_NUM;
        return;
    }
    if (c == '`') {
        p->pos++;
        Buf b; buf_init(&b);
        while ((c = p->src[p->pos]) != 0 && c != '`') {
            if (c == '\\') {
                buf_putc(&b, c);
                p->pos++;
                if (p->src[p->pos]) { buf_putc(&b, p->src[p->pos]); p->pos++; }
                continue;
            }
            if (c == '$' && p->src[p->pos + 1] == '{') {
                buf_append(&b, "${");
                p->pos += 2;
                size_t startpos = p->pos;
                int depth = 1;
                while (p->src[p->pos] && depth > 0) {
                    char d = p->src[p->pos];
                    if (d == '\'' || d == '"') {
                        char q = d;
                        buf_putc(&b, d); p->pos++;
                        while (p->src[p->pos]) {
                            char e = p->src[p->pos];
                            buf_putc(&b, e); p->pos++;
                            if (e == '\\' && p->src[p->pos]) { buf_putc(&b, p->src[p->pos]); p->pos++; continue; }
                            if (e == q) break;
                        }
                    } else if (d == '`') {
                        size_t endp = skip_template_literal(p->src, p->pos, strlen(p->src));
                        while (p->pos < endp) buf_putc(&b, p->src[p->pos++]);
                    } else if (d == '/' && !(p->src[p->pos + 1] == '/' || p->src[p->pos + 1] == '*') && template_regex_allowed(p->src, startpos, p->pos)) {
                        size_t endp = skip_regex_literal(p->src, p->pos, strlen(p->src));
                        while (p->pos < endp) buf_putc(&b, p->src[p->pos++]);
                    } else if (d == '/') {
                        buf_putc(&b, d); p->pos++;
                        if (p->src[p->pos] == '/') {
                            while (p->src[p->pos] && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') buf_putc(&b, p->src[p->pos++]);
                        } else if (p->src[p->pos] == '*') {
                            buf_putc(&b, p->src[p->pos++]);
                            while (p->src[p->pos]) {
                                char e = p->src[p->pos]; buf_putc(&b, e); p->pos++;
                                if (e == '*' && p->src[p->pos] == '/') { buf_putc(&b, p->src[p->pos++]); break; }
                            }
                        }
                    } else if (d == '{') {
                        depth++; buf_putc(&b, d); p->pos++;
                    } else if (d == '}') {
                        depth--;
                        buf_putc(&b, d); p->pos++;
                        if (depth == 0) break;
                    } else {
                        buf_putc(&b, d); p->pos++;
                    }
                }
                continue;
            }
            buf_putc(&b, c);
            p->pos++;
        }
        if (p->src[p->pos] != '`') {
            parse_error(p, "unterminated template literal");
            p->cur.type = TK_EOF;
            return;
        }
        p->pos++;
        p->cur.type = TK_TEMPLATE;
        p->cur.str = buf_take(&b);
        return;
    }

    if (c == '"' || c == '\'') {
        char quote = c;
        int had_escape = 0;
        p->pos++;
        Buf b;
        buf_init(&b);
        while ((c = p->src[p->pos]) && c != quote) {
            if (c == '\n' || c == '\r') {
                parse_error(p, "unterminated string literal");
                free(b.data);
                p->cur.type = TK_EOF;
                return;
            }
            if (c == '\\') {
                had_escape = 1;
                p->pos++;
                char e = p->src[p->pos];
                /* LineContinuation: backslash followed by LineTerminatorSequence contributes nothing.
                   U+2028/U+2029 are UTF-8 E2 80 A8/A9 and are allowed unescaped inside strings. */
                if ((unsigned char)e == 0xE2 && (unsigned char)p->src[p->pos + 1] == 0x80 &&
                    ((unsigned char)p->src[p->pos + 2] == 0xA8 || (unsigned char)p->src[p->pos + 2] == 0xA9)) {
                    p->pos += 3;
                    continue;
                }
                switch (e) {
                case 'n': buf_putc(&b, '\n'); p->pos++; break;
                case 't': buf_putc(&b, '\t'); p->pos++; break;
                case 'r': buf_putc(&b, '\r'); p->pos++; break;
                case 'b': buf_putc(&b, '\b'); p->pos++; break;
                case 'f': buf_putc(&b, '\f'); p->pos++; break;
                case 'v': buf_putc(&b, '\v'); p->pos++; break;
                case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
                    if (e == '0' && !isdigit((unsigned char)p->src[p->pos + 1])) {
                        buf_putc(&b, '\0');
                        p->pos++;
                        break;
                    }
                    p->cur.legacy = 1;
                    int v = 0, cnt = 0, maxd = (e <= '3') ? 3 : 2;
                    while (cnt < maxd && p->src[p->pos] >= '0' && p->src[p->pos] <= '7') {
                        v = v * 8 + (p->src[p->pos] - '0');
                        p->pos++;
                        cnt++;
                    }
                    buf_putc(&b, (char)v);
                    break;
                }
                case '8': case '9':
                    p->cur.legacy = 1;
                    buf_putc(&b, e);
                    p->pos++;
                    break;
                case '\\': case '"': case '\'': buf_putc(&b, e); p->pos++; break;
                case '\n': p->pos++; break;
                case '\r': p->pos++; if (p->src[p->pos] == '\n') p->pos++; break;
                case 'x': {
                    int h1 = hexval(p->src[p->pos + 1]), h2 = hexval(p->src[p->pos + 2]);
                    if (h1 >= 0 && h2 >= 0) { buf_putc(&b, (char)((h1 << 4) | h2)); p->pos += 3; }
                    else {
                        parse_error(p, "invalid hexadecimal escape sequence");
                        free(b.data);
                        p->cur.type = TK_EOF;
                        return;
                    }
                    break;
                }
                case 'u': {
                    size_t srclen = strlen(p->src);
                    unsigned cp = 0;
                    size_t nxt = 0;
                    if (!decode_u_escape(p->src, srclen, (size_t)p->pos, &cp, &nxt)) {
                        parse_error(p, "invalid unicode escape sequence");
                        free(b.data);
                        p->cur.type = TK_EOF;
                        return;
                    }
                    unsigned pair_cp = 0;
                    size_t pair_next = 0;
                    if (combine_surrogate_pair(p->src, srclen, nxt, cp, &pair_cp, &pair_next)) {
                        cp = pair_cp; nxt = pair_next;
                    }
                    utf8_encode(&b, cp);
                    p->pos = (int)nxt;
                    break;
                }
                default: buf_putc(&b, e); p->pos++; break;
                }
            } else {
                buf_putc(&b, c);
                p->pos++;
            }
        }
        if (p->src[p->pos] != quote) {
            parse_error(p, "unterminated string");
            p->cur.type = TK_EOF;
            return;
        }
        p->pos++;
        p->cur.type = TK_STR;
        p->cur.plain = !had_escape;
        p->cur.str = buf_take(&b);
        return;
    }

    {
        size_t nsrc = strlen(p->src);
        size_t start = p->pos;
        int esc = 0; unsigned first_cp = 0; size_t first_nxt = 0;
        int is_ident_token = 0, private_hash = 0;
        size_t scan_start = start;
        if (c == '#' && p->src[start + 1] && (p->src[start + 1] == '\\' || (unsigned char)p->src[start + 1] >= 0x80 || is_ident_start(p->src[start + 1]))) {
            private_hash = 1;
            scan_start = start + 1;
            if (!ident_char_at(p->src, nsrc, scan_start, 1, &esc, &first_cp, &first_nxt)) {
                if (p->src[scan_start] == '\\') {
                    parse_error(p, "invalid Unicode escape in identifier at byte %zu", scan_start);
                    p->cur.type = TK_EOF;
                    return;
                }
            } else is_ident_token = 1;
        } else if (c == '\\') {
            if (!ident_char_at(p->src, nsrc, start, 1, &esc, &first_cp, &first_nxt)) {
                parse_error(p, "invalid Unicode escape in identifier at byte %zu", start);
                p->cur.type = TK_EOF;
                return;
            }
            is_ident_token = 1;
        } else if (is_ident_start(c) || (unsigned char)c >= 0x80) {
            if (ident_char_at(p->src, nsrc, start, 1, &esc, &first_cp, &first_nxt)) is_ident_token = 1;
        }
        if (is_ident_token) {
            char *name = NULL; int escaped = 0; size_t endp = 0;
            (void)private_hash;
            if (!scan_identifier(p, start, private_hash, &name, &escaped, &endp)) {
                parse_error(p, "invalid Unicode escape in identifier at byte %zu", scan_start);
                p->cur.type = TK_EOF;
                return;
            }
            p->pos = endp;
            p->cur.type = TK_IDENT;
            p->cur.str = name;
            p->cur.escaped = escaped;
            return;
        }
    }

    static const char *multi[] = {
        ">>>=", "===", "!==", ">>>", "<<=", ">>=", "**=", "&&=", "||=", "?\?=", "?.",
        "...", "=>", "==", "!=", "<=", ">=", "++", "--", "+=", "-=", "*=", "/=",
        "%=", "&=", "|=", "^=", "**", "&&", "||", "?\?", "<<", ">>", NULL
    };
    for (int i = 0; multi[i]; i++) {
        size_t n = strlen(multi[i]);
        if (!strncmp(p->src + p->pos, multi[i], n)) {
            p->cur.type = TK_PUNCT;
            p->cur.str = xstrdup(multi[i]);
            p->pos += n;
            return;
        }
    }
    if (strchr("+-*/%<>=!&|^~?:;,.(){}[]", c)) {
        p->cur.type = TK_PUNCT;
        p->cur.str = xstrndup(&p->src[p->pos], 1);
        p->pos++;
        return;
    }
    parse_error(p, "unexpected character '%c' at byte %zu", c, p->pos);
    p->cur.type = TK_EOF;
}

static int is_word(Parser *p, const char *w) {
    return p->cur.type == TK_IDENT && !p->cur.escaped && p->cur.str && !strcmp(p->cur.str, w);
}
static int is_punct(Parser *p, const char *s) {
    return p->cur.type == TK_PUNCT && p->cur.str && !strcmp(p->cur.str, s);
}
static int match_word(Parser *p, const char *w) {
    if (is_word(p, w)) { lex_next(p); return 1; }
    return 0;
}
static int match_punct(Parser *p, const char *s) {
    if (is_punct(p, s)) { lex_next(p); return 1; }
    return 0;
}
static void expect_punct(Parser *p, const char *s) {
    if (!match_punct(p, s)) {
        parse_error(p, "expected '%s' at byte %zu", s, p->cur.pos);
    }
}
static int has_line_terminator_between(const char *s, size_t a, size_t b) {
    if (b < a) return 0;
    for (size_t i = a; i < b; i++) {
        if (s[i] == '\n' || s[i] == '\r') return 1;
        if ((unsigned char)s[i] == 0xE2 && i + 2 < b && (unsigned char)s[i + 1] == 0x80 &&
            ((unsigned char)s[i + 2] == 0xA8 || (unsigned char)s[i + 2] == 0xA9)) return 1;
    }
    return 0;
}
static int asi_terminator_ok(Parser *p) {
    if (p->cur.type == TK_EOF || is_punct(p, "}")) return 1;
    return has_line_terminator_between(p->src, p->prev_end, p->cur.pos);
}
/* Look past a contextual 'let' token to see whether it begins a lexical
 * declaration (BindingIdentifier, '{' or '['), as opposed to being used as a
 * sloppy-mode identifier expression. */
static int let_starts_decl(Parser *p) {
    if (!is_word(p, "let")) return 0;
    Parser look = *p;
    lex_next(&look);
    if (is_punct(&look, "{") || is_punct(&look, "[")) return 1;
    return look.cur.type == TK_IDENT && !token_reserved_word(&look);
}

/* ============================ AST ============================ */

typedef struct Node Node;
typedef struct {
    Node **items;
    int len, cap;
} NodeList;

typedef enum {
    N_NUM, N_BIGINT, N_STR, N_BOOL, N_NULL, N_UNDEF, N_THIS, N_IDENT,
    N_ARRAY, N_OBJECT, N_PROP, N_FUNC,
    N_UNARY, N_BINARY, N_ASSIGN, N_UPDATE, N_TERNARY, N_CALL, N_NEW,
    N_MEMBER, N_INDEX,
    N_VAR, N_DECL, N_EXPRSTMT, N_BLOCK, N_IF, N_WHILE, N_FOR,
    N_RETURN, N_BREAK, N_CONTINUE, N_EMPTY, N_PROGRAM,
    N_DOWHILE, N_SWITCH, N_CASE, N_FORIN, N_FOROF, N_THROW, N_TRY, N_CLASS, N_WITH,
    N_TEMPLATE, N_TAGGED_TEMPLATE, N_PAT_ID, N_PAT_ARR, N_PAT_OBJ, N_REGEX, N_SPREAD, N_LABEL, N_YIELD,
    N_NEW_TARGET, N_IMPORT_DECL, N_EXPORT_DECL, N_IMPORT_META, N_DYNAMIC_IMPORT
} NodeKind;

typedef enum {
    OP_NONE = 0,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_POW,
    OP_SHL, OP_SHR, OP_USHR,
    OP_LT, OP_GT, OP_LE, OP_GE, OP_EQ, OP_NE, OP_SEQ, OP_SNEQ,
    OP_BAND, OP_BOR, OP_BXOR, OP_AND, OP_OR, OP_NULLISH,
    OP_IN, OP_INSTANCEOF, OP_COMMA,
    OP_NOT, OP_BITNOT, OP_NEG, OP_POS, OP_TYPEOF, OP_VOID, OP_DELETE,
    OP_INC, OP_DEC, OP_AWAIT
} OpKind;

struct Node {
    NodeKind kind;
    int op;
    int flags; /* 1=postfix, 2=const */
    double num;
    char *str;
    char *label;
    Node *a, *b, *c, *d;
    NodeList list;
    NodeList raw;
    NodeList label_list;
    int tag_id;
    int paren; /* expression was parenthesized (used for assignment-pattern early errors) */
    char *source_text; /* exact source slice for function/class SourceText */
};
static int template_site_seq = 0;

static void list_push(NodeList *l, Node *n) {
    if (l->len == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 4;
        l->items = xrealloc(l->items, sizeof(Node *) * (size_t)l->cap);
    }
    l->items[l->len++] = n;
}
static Node *node_new(NodeKind k) {
    Node *n = xmalloc(sizeof(Node));
    memset(n, 0, sizeof(*n));
    n->kind = k;
    return n;
}
static Node *node_bin(OpKind op, Node *a, Node *b) {
    Node *n = node_new(N_BINARY);
    n->op = op; n->a = a; n->b = b;
    return n;
}
static char *src_slice(Parser *p, size_t start, size_t end) {
    if (end < start) end = start;
    size_t len = end - start;
    char *s = xmalloc(len + 1);
    memcpy(s, p->src + start, len);
    s[len] = 0;
    return s;
}

/* ============================ Parser ============================ */

static Node *mod_parse_import_decl(Parser *p);
static Node *mod_parse_export_decl(Parser *p);
static Node *parse_statement(Parser *p);
static Node *parse_substatement(Parser *p);
static Node *parse_binary(Parser *p, int min_prec);
static Node *parse_template(Parser *p, const char *raw, NodeList *raws);
static Node *parse_expression(Parser *p);
static Node *parse_assignment(Parser *p);
static Node *parse_primary(Parser *p);
static Node *parse_function(Parser *p, int declaration, int is_async, size_t start_pos);
static Node *parse_pattern(Parser *p);
static Node *parse_method_body(Parser *p, int isgen, int is_async, int super_call, size_t start_pos);

static Node *parse_block(Parser *p) {
    expect_punct(p, "{");
    Node *n = node_new(N_BLOCK);
    int old_no_lex = p->no_lex_decl;
    p->no_lex_decl = 0;
    while (!p->failed && p->cur.type != TK_EOF && !is_punct(p, "}")) {
        Node *st = parse_statement(p);
        if (st) list_push(&n->list, st);
    }
    p->no_lex_decl = old_no_lex;
    expect_punct(p, "}");
    return n;
}
static Node *parse_substatement(Parser *p) {
    int old_no_lex = p->no_lex_decl;
    p->no_lex_decl = 1;
    Node *n = parse_statement(p);
    p->no_lex_decl = old_no_lex;
    return n;
}
static Node *parse_annexb_substatement(Parser *p) {
    int old_no_lex = p->no_lex_decl;
    p->no_lex_decl = 2;
    Node *n = parse_statement(p);
    p->no_lex_decl = old_no_lex;
    return n;
}

static void mark_strict_directive(NodeList *list, Node *owner) {
    for (int i = 0; i < list->len; i++) {
        Node *st = list->items[i];
        if (!st || st->kind != N_EXPRSTMT || !(st->flags & 1) || !st->a || st->a->kind != N_STR) break;
        if ((st->flags & 2) && st->a->str && !strcmp(st->a->str, "use strict")) {
            owner->flags |= 32;
            return;
        }
    }
}

static Node *parse_pattern(Parser *p) {
    if (is_punct(p, "{")) {
        lex_next(p);
        Node *pat = node_new(N_PAT_OBJ);
        while (!p->failed && !is_punct(p, "}")) {
            Node *prop = node_new(N_PROP);
            if (match_punct(p, "...")) {
                prop->flags = 1;
                if (p->cur.type != TK_IDENT || token_reserved_word(p))
                    parse_error(p, "expected binding identifier after rest at byte %zu", p->cur.pos);
                Node *rid = node_new(N_PAT_ID);
                if (p->cur.type == TK_IDENT) rid->str = p->cur.str;
                lex_next(p);
                prop->a = rid;
                list_push(&pat->list, prop);
                break;
            }
            if (is_punct(p, "[")) {
                lex_next(p);
                Node *kexpr = parse_assignment(p);
                expect_punct(p, "]");
                prop->flags = 16;
                prop->b = kexpr;
                if (!match_punct(p, ":")) {
                    parse_error(p, "expected : after computed destructuring property at byte %zu", p->cur.pos);
                    break;
                }
                prop->a = parse_pattern(p);
                if (match_punct(p, "=")) prop->a->a = parse_assignment(p);
                list_push(&pat->list, prop);
                if (!match_punct(p, ",")) break;
                continue;
            }
            char *key = NULL;
            int key_legacy = p->cur.legacy;
            int key_is_ident = (p->cur.type == TK_IDENT);
            int key_escaped = (p->cur.type == TK_IDENT && p->cur.escaped);
            if (p->cur.type == TK_IDENT || p->cur.type == TK_STR || p->cur.type == TK_NUM) {
                if (p->cur.type == TK_NUM) {
                    char tmp[64]; snprintf(tmp, sizeof(tmp), "%.15g", p->cur.num);
                    key = xstrdup(tmp);
                } else key = p->cur.str;
                lex_next(p);
            } else {
                parse_error(p, "expected destructuring property at byte %zu", p->cur.pos);
                break;
            }
            prop->str = key;
            if (key_legacy) prop->flags |= 64;
            if (match_punct(p, ":")) {
                prop->a = parse_pattern(p);
            } else {
                if (!key_is_ident)
                    parse_error(p, "expected : after property name at byte %zu", p->cur.pos);
                if (is_reserved_word_str(key)) {
                    if (key_escaped) parse_error(p, "escaped reserved word '%s' cannot be a binding identifier", key);
                    else parse_error(p, "reserved word '%s' cannot be a binding identifier", key);
                }
                Node *id = node_new(N_PAT_ID);
                id->str = key;
                prop->a = id;
            }
            if (match_punct(p, "=")) prop->a->a = parse_assignment(p);
            list_push(&pat->list, prop);
            if (!match_punct(p, ",")) break;
        }
        expect_punct(p, "}");
        return pat;
    }
    if (is_punct(p, "[")) {
        lex_next(p);
        Node *pat = node_new(N_PAT_ARR);
        while (!p->failed && !is_punct(p, "]")) {
            if (is_punct(p, ",")) {
                Node *hole = node_new(N_PAT_ID);
                list_push(&pat->list, hole);
                lex_next(p);
                continue;
            }
            Node *el = NULL;
            int is_rest = 0;
            if (match_punct(p, "...")) {
                el = parse_pattern(p);
                el->flags |= 1;
                is_rest = 1;
            } else {
                el = parse_pattern(p);
                if (match_punct(p, "=")) el->a = parse_assignment(p);
            }
            list_push(&pat->list, el);
            if (!match_punct(p, ",")) break;
            if (is_rest) {
                parse_error(p, "rest element must be last at byte %zu", p->cur.pos);
                break;
            }
        }
        expect_punct(p, "]");
        return pat;
    }
    if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
        Node *pat = node_new(N_PAT_ID);
        pat->str = p->cur.str;
        lex_next(p);
        return pat;
    }
    parse_error(p, "expected binding pattern at byte %zu", p->cur.pos);
    return node_new(N_PAT_ID);
}

static int pattern_binds_name(Node *pat, const char *name) {
    if (!pat || !name) return 0;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID)
        return pat->str && !strcmp(pat->str, name);
    if (pat->kind == N_PAT_OBJ || pat->kind == N_PAT_ARR || pat->kind == N_OBJECT || pat->kind == N_ARRAY) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *el = pat->list.items[i];
            if (!el) continue;
            if (el->kind == N_PROP) { if (pattern_binds_name(el->a, name)) return 1; }
            else if (pattern_binds_name(el, name)) return 1;
        }
        return 0;
    }
    if (pat->kind == N_ASSIGN || pat->kind == N_SPREAD || pat->kind == N_PROP)
        return pattern_binds_name(pat->a, name);
    return 0;
}

static Node *parse_var_decl(Parser *p, int consume_semi, int kind) {
    /* var/let/const already consumed by caller. */
    Node *n = node_new(N_VAR);
    n->flags = kind;
    for (;;) {
        Node *decl = node_new(N_DECL);
        if (kind == 3 || kind == 4) {
            if (p->cur.type != TK_IDENT || token_reserved_word(p)) {
                parse_error(p, "expected identifier in using declaration at byte %zu", p->cur.pos);
                return n;
            }
            decl->str = p->cur.str;
            lex_next(p);
            if (!match_punct(p, "="))
                parse_error(p, "missing initializer in using declaration at byte %zu", p->cur.pos);
            else
                decl->a = parse_assignment(p);
            list_push(&n->list, decl);
            if (!match_punct(p, ",")) break;
            continue;
        }
        if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
            if ((kind == 1 || kind == 2) && !strcmp(p->cur.str, "let"))
                parse_error(p, "'let' cannot be a lexical binding name at byte %zu", p->cur.pos);
            decl->str = p->cur.str;
            lex_next(p);
        } else if (is_punct(p, "{") || is_punct(p, "[")) {
            decl->b = parse_pattern(p);
            if ((kind == 1 || kind == 2) && pattern_binds_name(decl->b, "let"))
                parse_error(p, "'let' cannot be a lexical binding name at byte %zu", p->cur.pos);
        } else {
            parse_error(p, "expected variable name at byte %zu", p->cur.pos);
            return n;
        }
        if (match_punct(p, "=")) decl->a = parse_assignment(p);
        list_push(&n->list, decl);
        if (!match_punct(p, ",")) break;
    }
    if (consume_semi) {
        if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
            parse_error(p, "missing semicolon after declaration at byte %zu", p->cur.pos);
    }
    return n;
}

static int params_are_simple_node(Node *fn) {
    if (!fn) return 1;
    for (int i = 0; i < fn->list.len; i++) {
        Node *pr = fn->list.items[i];
        if (!pr || pr->kind != N_IDENT || (pr->flags & 1) || pr->a) return 0;
    }
    return 1;
}
static void check_use_strict_params(Parser *p, Node *fn) {
    if (!p->failed && fn && (fn->flags & 32) && !params_are_simple_node(fn))
        parse_error(p, "Illegal 'use strict' directive in function with non-simple parameter list at byte %zu", p->cur.pos);
}
static Node *parse_function(Parser *p, int declaration, int is_async, size_t start_pos) {
    /* 'function' already consumed. */
    int old_gen = p->in_gen, old_async = p->in_async, old_top_await = p->allow_top_await;
    int old_super_prop = p->super_prop_ok, old_super_call = p->super_call_ok;
    int old_allow_nt = p->allow_new_target;
    p->in_gen = 0; p->in_async = 0; p->allow_top_await = 0;
    p->super_prop_ok = 0; p->super_call_ok = 0;
    p->allow_new_target = 1;
    int isgen = match_punct(p, "*");
    char *name = NULL;
    if (p->cur.type == TK_IDENT && !token_reserved_word(p) && !is_punct(p, "(")) {
        name = p->cur.str;
        lex_next(p);
    } else if (declaration) {
        parse_error(p, "function declaration requires a name at byte %zu", p->cur.pos);
        return node_new(N_UNDEF);
    }
    expect_punct(p, "(");
    Node *fn = node_new(N_FUNC);
    if (declaration) fn->flags |= 2;
    if (declaration && p->no_lex_decl) {
        if (is_async)
            parse_error(p, "async function declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
        else if (isgen)
            parse_error(p, "generator declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
        else if (p->no_lex_decl == 1)
            parse_error(p, "function declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
        else
            fn->flags |= 128;
    }
    fn->str = name;
    while (!p->failed && !is_punct(p, ")")) {
        Node *param = NULL;
        if (is_punct(p, "...")) {
            lex_next(p);
            param = parse_pattern(p);
            param->flags |= 1;
        } else if (is_punct(p, "{") || is_punct(p, "[")) {
            param = parse_pattern(p);
        } else if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
            param = node_new(N_IDENT);
            param->str = p->cur.str;
            lex_next(p);
        } else {
            parse_error(p, "expected parameter name at byte %zu", p->cur.pos);
            break;
        }
        if (!(param->flags & 1) && match_punct(p, "=")) {
            Node *def = node_new(N_DECL);
            def->str = param->str;
            def->a = parse_assignment(p);
            /* wrap default on param via a synthetic pattern node when needed */
            param->a = def->a;
        }
        list_push(&fn->list, param);
        if (!match_punct(p, ",")) break;
        if (param->flags & 1) {
            parse_error(p, "rest parameter must be last formal parameter at byte %zu", p->cur.pos);
            break;
        }
    }
    expect_punct(p, ")");
    if (isgen) fn->flags |= 16;
    if (is_async) fn->flags |= 8;
    p->in_gen = isgen;
    p->in_async = is_async;
    p->func_depth++;
    fn->a = parse_block(p);
    p->func_depth--;
    p->in_gen = old_gen;
    p->in_async = old_async;
    p->allow_top_await = old_top_await;
    p->super_prop_ok = old_super_prop; p->super_call_ok = old_super_call;
    p->allow_new_target = old_allow_nt;
    if (fn->a && fn->a->kind == N_BLOCK) mark_strict_directive(&fn->a->list, fn);
    check_use_strict_params(p, fn);
    fn->source_text = src_slice(p, start_pos, p->prev_end);
    return fn;
}

static int parse_property_key(Parser *p, char **name_out, Node **expr_out, int *legacy_out) {
    *name_out = NULL;
    *expr_out = NULL;
    if (legacy_out) *legacy_out = 0;
    if (is_punct(p, "[")) {
        lex_next(p);
        *expr_out = parse_assignment(p);
        expect_punct(p, "]");
        return 1;
    }
    if (p->cur.type == TK_IDENT || p->cur.type == TK_STR || p->cur.type == TK_NUM) {
        if (legacy_out) *legacy_out = p->cur.legacy;
        if (p->cur.type == TK_NUM) {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%.15g", p->cur.num);
            *name_out = xstrdup(tmp);
        } else {
            *name_out = p->cur.str;
        }
        lex_next(p);
        return 1;
    }
    return 0;
}

static int token_starts_property_key(Parser *p) {
    if (p->cur.type == TK_IDENT || p->cur.type == TK_STR || p->cur.type == TK_NUM) return 1;
    return is_punct(p, "[");
}

static Node *parse_object(Parser *p) {
    int saved_no_in = p->no_in; p->no_in = 0;
    expect_punct(p, "{");
    Node *n = node_new(N_OBJECT);
    int proto_setter_count = 0;
    while (!p->failed && !is_punct(p, "}")) {
        size_t member_start = p->cur.pos;
        if (match_punct(p, "...")) {
            Node *sp = node_new(N_PROP);
            sp->flags = 2;
            sp->a = parse_assignment(p);
            if (is_punct(p, ",")) sp->flags |= 128;
            list_push(&n->list, sp);
            if (!match_punct(p, ",")) break;
            continue;
        }
        int is_gen = 0, is_async = 0, is_get = 0, is_set = 0;
        if (match_punct(p, "*")) {
            is_gen = 1;
        } else if (is_word(p, "async")) {
            Parser look = *p;
            lex_next(p);
            if (is_punct(p, "*")) {
                is_async = 1;
                is_gen = 1;
                lex_next(p);
            } else if (token_starts_property_key(p)) {
                is_async = 1;
            } else {
                *p = look;
            }
        }
        if (!is_gen && !is_async && (is_word(p, "get") || is_word(p, "set"))) {
            int want_set = is_word(p, "set");
            Parser look = *p;
            lex_next(p);
            if (token_starts_property_key(p)) {
                if (want_set) is_set = 1;
                else is_get = 1;
            } else {
                *p = look;
            }
        }
        char *key = NULL;
        Node *kexpr = NULL;
        int key_legacy = 0;
        int key_is_ident = (p->cur.type == TK_IDENT);
        int key_escaped_token = (p->cur.type == TK_IDENT && p->cur.escaped);
        if (!parse_property_key(p, &key, &kexpr, &key_legacy)) {
            parse_error(p, "expected property name at byte %zu", p->cur.pos);
            break;
        }
        int computed = kexpr != NULL;
        if (is_get || is_set) {
            if (!is_punct(p, "(")) {
                parse_error(p, "expected ( after accessor name at byte %zu", p->cur.pos);
                break;
            }
            Node *fn = parse_method_body(p, 0, 0, 0, member_start);
            if (is_get && fn->list.len != 0)
                parse_error(p, "getter must not have any formal parameters at byte %zu", p->cur.pos);
            if (is_set && (fn->list.len != 1 || (fn->list.items[0] && (fn->list.items[0]->flags & 1))))
                parse_error(p, "setter must have exactly one formal parameter at byte %zu", p->cur.pos);
            fn->str = key;
            fn->flags |= 64 | (is_get ? 256 : 512);
            Node *acc = node_new(N_PROP);
            acc->str = key;
            if (computed) acc->b = kexpr;
            acc->flags = (is_get ? 4 : 8) | (computed ? 16 : 0);
            if (key_legacy) acc->flags |= 64;
            acc->a = fn;
            list_push(&n->list, acc);
            if (!match_punct(p, ",")) break;
            continue;
        }
        Node *prop = node_new(N_PROP);
        prop->str = key;
        if (computed) { prop->flags |= 16; prop->b = kexpr; }
        if (key_legacy) prop->flags |= 64;
        if (is_punct(p, "(")) {
            Node *fn = parse_method_body(p, is_gen, is_async, 0, member_start);
            fn->str = key;
            fn->flags |= 64;
            if (is_gen) fn->flags |= 16;
            if (is_async) fn->flags |= 8;
            prop->a = fn;
        } else if (computed) {
            if (match_punct(p, ":")) { prop->a = parse_assignment(p); prop->flags |= 1; }
            else {
                parse_error(p, "expected : or ( after computed property at byte %zu", p->cur.pos);
                break;
            }
        } else if (match_punct(p, ":")) {
            prop->flags |= 1;
            if (key && !strcmp(key, "__proto__")) {
                proto_setter_count++;
                if (proto_setter_count > 1)
                    parse_error(p, "Duplicate __proto__ fields are not allowed in object literals");
            }
            prop->a = parse_assignment(p);
        } else if (is_gen || is_async) {
            parse_error(p, "expected ( after method name at byte %zu", p->cur.pos);
            break;
        } else {
            /* shorthand {a} or cover-grammar initializer {a = expr} */
            if (!key_is_ident) {
                parse_error(p, "expected : after property name at byte %zu", p->cur.pos);
                break;
            }
            if (is_reserved_word_str(key)) {
                if (key_escaped_token) parse_error(p, "escaped reserved word '%s' cannot be an identifier", key);
                else parse_error(p, "reserved word '%s' cannot be an identifier", key);
            }
            Node *id = node_new(N_IDENT);
            id->str = key;
            prop->a = id;
            if (match_punct(p, "=")) {
                Node *def = parse_assignment(p);
                Node *as = node_new(N_ASSIGN);
                as->op = OP_NONE; as->a = id; as->b = def;
                prop->a = as;
                prop->flags |= 32; /* shorthand default: valid only as assignment pattern */
            }
        }
        list_push(&n->list, prop);
        if (!match_punct(p, ",")) break;
    }
    expect_punct(p, "}");
    p->no_in = saved_no_in;
    return n;
}

static Node *parse_array(Parser *p) {
    int saved_no_in = p->no_in; p->no_in = 0;
    expect_punct(p, "[");
    Node *n = node_new(N_ARRAY);
    while (!p->failed && !is_punct(p, "]")) {
        if (is_punct(p, ",")) {
            Node *hole = node_new(N_UNDEF); hole->flags = 3;
            list_push(&n->list, hole);
            lex_next(p);
            continue;
        }
        if (match_punct(p, "...")) {
            Node *sp = node_new(N_SPREAD);
            sp->a = parse_assignment(p);
            if (is_punct(p, ",")) sp->flags |= 128;
            list_push(&n->list, sp);
        } else list_push(&n->list, parse_assignment(p));
        if (!match_punct(p, ",")) break;
    }
    expect_punct(p, "]");
    p->no_in = saved_no_in;
    return n;
}

static char *decode_template_segment(const char *s, size_t n, int *valid) {
    Buf b; buf_init(&b);
    if (valid) *valid = 1;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c != '\\') { buf_putc(&b, c); continue; }
        if (++i >= n) { if (valid) *valid = 0; break; }
        char e = s[i];
        switch (e) {
        case 'n': buf_putc(&b, '\n'); break;
        case 't': buf_putc(&b, '\t'); break;
        case 'r': buf_putc(&b, '\r'); break;
        case 'b': buf_putc(&b, '\b'); break;
        case 'f': buf_putc(&b, '\f'); break;
        case 'v': buf_putc(&b, '\v'); break;
        case '0':
            if (i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9') { if (valid) *valid = 0; i = n; break; }
            buf_putc(&b, '\0'); break;
        case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
            if (valid) *valid = 0; i = n; break;
        case 'x': {
            int h1 = (i + 2 < n) ? hexval(s[i + 1]) : -1;
            int h2 = (i + 2 < n) ? hexval(s[i + 2]) : -1;
            if (h1 >= 0 && h2 >= 0) { buf_putc(&b, (char)((h1 << 4) | h2)); i += 2; }
            else { if (valid) *valid = 0; i = n; }
            break;
        }
        case 'u': {
            unsigned cp = 0;
            size_t nxt = 0;
            if (decode_u_escape(s, n, i, &cp, &nxt)) {
                unsigned pair_cp = 0;
                size_t pair_next = 0;
                if (combine_surrogate_pair(s, n, nxt, cp, &pair_cp, &pair_next)) {
                    cp = pair_cp; nxt = pair_next;
                }
                utf8_encode(&b, cp);
                i = nxt - 1;
            } else {
                if (valid) *valid = 0;
                i = n;
            }
            break;
        }
        case '\r': if (i + 1 < n && s[i + 1] == '\n') i++; break;
        case '\n': break;
        case '`': buf_putc(&b, '`'); break;
        case '$': buf_putc(&b, '$'); break;
        case '\\': buf_putc(&b, '\\'); break;
        case '\'': buf_putc(&b, '\''); break;
        case '"': buf_putc(&b, '"'); break;
        default: buf_putc(&b, e); break;
        }
    }
    if (!valid || *valid) return buf_take(&b);
    return NULL;
}

static Node *parse_template(Parser *p, const char *raw, NodeList *raws) {
    Node *n = node_new(N_TEMPLATE);
    size_t i = 0, len = strlen(raw ? raw : "");
    Buf text; buf_init(&text);
    while (i < len) {
        if (raw[i] == '\r') {
            if (i + 1 < len && raw[i + 1] == '\n') i++;
            buf_putc(&text, '\n');
            i++;
            continue;
        }
        if (raw[i] == '\\' && i + 1 < len) {
            unsigned char ne = (unsigned char)raw[i + 1];
            if (ne == '\r') {
                buf_putc(&text, '\\');
                buf_putc(&text, '\n');
                i += (i + 2 < len && raw[i + 2] == '\n') ? 3 : 2;
                continue;
            }
            buf_putc(&text, raw[i]);
            buf_putc(&text, raw[i + 1]);
            i += 2;
            continue;
        }
        if (raw[i] == '$' && i + 1 < len && raw[i + 1] == '{') {
            Node *tn = node_new(N_STR);
            int dec_ok = 1;
            tn->str = decode_template_segment(text.data ? text.data : "", text.len, &dec_ok);
            if (!dec_ok) {
                if (!raws) parse_error(p, "Invalid escape sequence in template literal");
                else { tn->str = NULL; tn->flags = 3; }
            }
            list_push(&n->list, tn);
            if (raws) { Node *rn = node_new(N_STR); rn->str = xstrndup(text.data ? text.data : "", text.len); list_push(raws, rn); }
            text.len = 0; if (text.data) text.data[0] = 0;
            i += 2;
            size_t start = i;
            int depth = 1;
            while (i < len && depth > 0) {
                char d = raw[i];
                if (d == '\'' || d == '"') {
                    char q = d; i++;
                    while (i < len) {
                        if (raw[i] == '\\' && i + 1 < len) { i += 2; continue; }
                        if (raw[i] == q) { i++; break; }
                        i++;
                    }
                } else if (d == '`') {
                    i = skip_template_literal(raw, i, len);
                } else if (d == '/' && !(i + 1 < len && (raw[i + 1] == '/' || raw[i + 1] == '*')) && template_regex_allowed(raw, start, i)) {
                    i = skip_regex_literal(raw, i, len);
                } else if (d == '/' && i + 1 < len && raw[i + 1] == '/') {
                    i += 2;
                    while (i < len && raw[i] != '\n' && raw[i] != '\r') i++;
                } else if (d == '/' && i + 1 < len && raw[i + 1] == '*') {
                    i += 2;
                    while (i + 1 < len && !(raw[i] == '*' && raw[i + 1] == '/')) i++;
                    if (i + 1 < len) i += 2;
                } else if (d == '{') { depth++; i++; }
                else if (d == '}') {
                    depth--;
                    if (depth == 0) break;
                    i++;
                } else i++;
            }
            if (depth != 0) { parse_error(p, "unterminated template interpolation"); break; }
            char *expr_src = xstrndup(raw + start, i - start);
            Parser sub; memset(&sub, 0, sizeof(sub));
            sub.in_gen = p->in_gen;
            sub.func_depth = p->func_depth;
            sub.static_block_depth = p->static_block_depth;
            sub.static_block_base = p->static_block_base;
            sub.super_prop_ok = p->super_prop_ok;
            sub.super_call_ok = p->super_call_ok;
            sub.src = expr_src;
            lex_next(&sub);
            Node *expr = parse_expression(&sub);
            if (sub.failed) parse_error(p, "template expression: %s", sub.err);
            list_push(&n->list, expr);
            free(expr_src);
            i++; /* skip } */
            continue;
        }
        buf_putc(&text, raw[i]);
        i++;
    }
    Node *tn = node_new(N_STR);
    int dec_ok = 1;
    tn->str = decode_template_segment(text.data ? text.data : "", text.len, &dec_ok);
    if (!dec_ok) {
        if (!raws) parse_error(p, "Invalid escape sequence in template literal");
        else { tn->str = NULL; tn->flags = 3; }
    }
    list_push(&n->list, tn);
    if (raws) { Node *rn = node_new(N_STR); rn->str = xstrndup(text.data ? text.data : "", text.len); list_push(raws, rn); }
    return n;
}

static Node *parse_method_body(Parser *p, int isgen, int is_async, int super_call, size_t start_pos) {
    int old_gen = p->in_gen, old_async = p->in_async, old_top_await = p->allow_top_await;
    int old_super_prop = p->super_prop_ok, old_super_call = p->super_call_ok;
    int old_allow_nt = p->allow_new_target;
    p->in_gen = 0; p->in_async = 0; p->allow_top_await = 0;
    p->super_prop_ok = 1; p->super_call_ok = super_call;
    p->allow_new_target = 1;
    expect_punct(p, "(");
    Node *fn = node_new(N_FUNC);
    while (!p->failed && !is_punct(p, ")")) {
        Node *param = NULL;
        if (is_punct(p, "...")) {
            lex_next(p);
            param = parse_pattern(p);
            param->flags |= 1;
        } else if (is_punct(p, "{") || is_punct(p, "[")) {
            param = parse_pattern(p);
        } else if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
            param = node_new(N_IDENT);
            param->str = p->cur.str;
            lex_next(p);
        } else {
            parse_error(p, "expected parameter name at byte %zu", p->cur.pos);
            break;
        }
        if (!(param->flags & 1) && match_punct(p, "=")) param->a = parse_assignment(p);
        list_push(&fn->list, param);
        if (!match_punct(p, ",")) break;
        if (param->flags & 1) {
            parse_error(p, "rest parameter must be last formal parameter at byte %zu", p->cur.pos);
            break;
        }
    }
    expect_punct(p, ")");
    if (isgen) fn->flags |= 16;
    if (is_async) fn->flags |= 8;
    p->in_gen = isgen;
    p->in_async = is_async;
    p->func_depth++;
    fn->a = parse_block(p);
    p->func_depth--;
    p->in_gen = old_gen;
    p->in_async = old_async;
    p->allow_top_await = old_top_await;
    p->super_prop_ok = old_super_prop; p->super_call_ok = old_super_call;
    p->allow_new_target = old_allow_nt;
    if (fn->a && fn->a->kind == N_BLOCK) mark_strict_directive(&fn->a->list, fn);
    check_use_strict_params(p, fn);
    fn->source_text = src_slice(p, start_pos, p->prev_end);
    return fn;
}

static Node *parse_class(Parser *p, int declaration, size_t start_pos) {
    Node *n = node_new(N_CLASS);
    n->flags = declaration ? 1 : 0;
    if (p->cur.type == TK_IDENT && !token_reserved_word(p) && !is_word(p, "extends")) {
        n->str = p->cur.str;
        lex_next(p);
    } else if (declaration) {
        parse_error(p, "class declaration requires a name at byte %zu", p->cur.pos);
        return node_new(N_UNDEF);
    }
    if (match_word(p, "extends")) {
        n->a = parse_binary(p, 1);
    }
    expect_punct(p, "{");
    int ctor_count = 0;
    while (!p->failed && !is_punct(p, "}")) {
        if (is_punct(p, ";")) { lex_next(p); continue; }
        int is_static = 0, is_async = 0, is_get = 0, is_set = 0, is_gen = 0;
        if (is_word(p, "static")) {
            Parser look = *p;
            lex_next(p);
            if (is_punct(p, "{")) {
                Node *sb = node_new(N_PROP);
                sb->flags = 256;
                int old_sbd = p->static_block_depth, old_sbb = p->static_block_base;
                int old_sp = p->super_prop_ok, old_sc = p->super_call_ok;
                int old_ant = p->allow_new_target;
                p->static_block_depth = old_sbd + 1;
                p->static_block_base = p->func_depth;
                p->super_prop_ok = 1; p->super_call_ok = 0;
                p->allow_new_target = 1;
                sb->a = parse_block(p);
                p->static_block_depth = old_sbd;
                p->static_block_base = old_sbb;
                p->super_prop_ok = old_sp; p->super_call_ok = old_sc;
                p->allow_new_target = old_ant;
                list_push(&n->list, sb);
                continue;
            }
            if (!is_punct(p, "(") && !is_punct(p, "=") && !is_punct(p, ";") && !is_punct(p, "}")) is_static = 1;
            else *p = look;
        }
        size_t member_start = p->cur.pos;
        if (is_word(p, "async")) {
            Parser look = *p;
            lex_next(p);
            if (token_starts_property_key(p) || is_punct(p, "*")) is_async = 1;
            else *p = look;
        }
        if (match_punct(p, "*")) is_gen = 1;
        if (!is_gen && !is_async && (is_word(p, "get") || is_word(p, "set"))) {
            int is_getter = is_word(p, "get");
            Parser look = *p;
            lex_next(p);
            if (token_starts_property_key(p)) { if (is_getter) is_get = 1; else is_set = 1; }
            else *p = look;
        }
        char *mname = NULL;
        Node *kexpr = NULL;
        int key_legacy = 0;
        if (!parse_property_key(p, &mname, &kexpr, &key_legacy)) {
            parse_error(p, "expected class member name at byte %zu", p->cur.pos);
            break;
        }
        int computed = kexpr != NULL;
        if (!computed && mname && mname[0] == '#') {
            if (!strcmp(mname, "#constructor")) parse_error(p, "private name #constructor is not allowed at byte %zu", p->cur.pos);
        }
        int literal_ctor = !computed && mname && !strcmp(mname, "constructor");
        if (is_static && !computed && mname && !strcmp(mname, "prototype"))
            parse_error(p, "class may not have a static property named 'prototype' at byte %zu", p->cur.pos);
        if (!is_get && !is_set && !is_async && !is_gen && !is_punct(p, "(")) {
            if (literal_ctor)
                parse_error(p, "class fields may not be named 'constructor' at byte %zu", p->cur.pos);
            Node *prop = node_new(N_PROP);
            prop->str = mname;
            prop->b = kexpr;
            prop->flags = (is_static ? 1 : 0) | 16 | (computed ? 128 : 0);
            if (key_legacy) prop->flags |= 64;
            if (match_punct(p, "=")) {
                int old_sp = p->super_prop_ok, old_sc = p->super_call_ok;
                int old_ant = p->allow_new_target;
                p->super_prop_ok = 1; p->super_call_ok = 0;
                p->allow_new_target = 1;
                prop->a = parse_expression(p);
                p->super_prop_ok = old_sp; p->super_call_ok = old_sc;
                p->allow_new_target = old_ant;
            } else prop->a = node_new(N_UNDEF);
            list_push(&n->list, prop);
            if (is_punct(p, ";")) lex_next(p);
            else if (!asi_terminator_ok(p))
                parse_error(p, "missing semicolon after class field at byte %zu", p->cur.pos);
            continue;
        }
        if (literal_ctor && !is_static) {
            if (is_get || is_set || is_async || is_gen)
                parse_error(p, "class constructor may not be an accessor, generator, or async at byte %zu", p->cur.pos);
            else {
                ctor_count++;
                if (ctor_count > 1)
                    parse_error(p, "class may only have one constructor at byte %zu", p->cur.pos);
            }
        }
        int is_ctor = !computed && !is_static && !is_get && !is_set && !is_async && !is_gen && !strcmp(mname, "constructor");
        int is_derived = n->a != NULL;
        Node *fn = parse_method_body(p, is_gen, is_async, is_ctor && is_derived ? 1 : 0, member_start);
        if (is_get && fn->list.len != 0)
            parse_error(p, "getter must not have any formal parameters at byte %zu", p->cur.pos);
        if (is_set && (fn->list.len != 1 || (fn->list.items[0] && (fn->list.items[0]->flags & 1))))
            parse_error(p, "setter must have exactly one formal parameter at byte %zu", p->cur.pos);
        fn->str = mname;
        fn->flags |= 32;
        if (is_get) fn->flags |= 256;
        if (is_set) fn->flags |= 512;
        if (is_async) fn->flags |= 8;
        if (is_gen) fn->flags |= 16;
        if (!is_ctor) fn->flags |= 64;
        Node *prop = node_new(N_PROP);
        prop->str = mname;
        prop->b = kexpr;
        prop->flags = (is_static ? 1 : 0) | (is_get ? 4 : 0) | (is_set ? 8 : 0) | (computed ? 128 : 0);
        if (key_legacy) prop->flags |= 64;
        prop->a = fn;
        list_push(&n->list, prop);
    }
    for (int i = 0; i < n->list.len && !p->failed; i++) {
        Node *a = n->list.items[i];
        if (!a->str || a->str[0] != '#' || (a->flags & 128)) continue;
        for (int j = 0; j < i; j++) {
            Node *b = n->list.items[j];
            if (!b->str || b->str[0] != '#' || (b->flags & 128) || strcmp(a->str, b->str)) continue;
            int ak = (a->flags & 16) ? 1 : (a->flags & 4) ? 2 : (a->flags & 8) ? 3 : 4;
            int bk = (b->flags & 16) ? 1 : (b->flags & 4) ? 2 : (b->flags & 8) ? 3 : 4;
            int okpair = (ak == 2 && bk == 3) || (ak == 3 && bk == 2);
            if (!okpair) parse_error(p, "duplicate private name %s at byte %zu", a->str, p->cur.pos);
        }
    }
    expect_punct(p, "}");
    n->source_text = src_slice(p, start_pos, p->prev_end);
    return n;
}

static Node *parse_primary(Parser *p) {
    if (p->failed) return node_new(N_UNDEF);
    if (p->cur.type == TK_PUNCT && (!strcmp(p->cur.str, "/") || !strcmp(p->cur.str, "/="))) {
        Buf pat; buf_init(&pat);
        if (!strcmp(p->cur.str, "/=")) buf_putc(&pat, '=');
        size_t i = p->pos;
        int in_class = 0;
        while (p->src[i]) {
            char rc = p->src[i];
            if (rc == '\n' || rc == '\r') break;
            if (rc == '\\') {
                if (!p->src[i + 1]) { i++; break; }
                buf_putc(&pat, p->src[i]);
                buf_putc(&pat, p->src[i + 1]);
                i += 2;
            } else {
                if (rc == '[') in_class = 1;
                else if (rc == ']') in_class = 0;
                else if (rc == '/' && !in_class) break;
                buf_putc(&pat, rc);
                i++;
            }
        }
        if (p->src[i] != '/') {
            parse_error(p, "unterminated regular expression");
            return node_new(N_UNDEF);
        }
        i++;
        Buf fl; buf_init(&fl);
        while (isalpha((unsigned char)p->src[i])) buf_putc(&fl, p->src[i++]);
        char *flstr = buf_take(&fl);
        if (!regexp_flags_syntax_ok(flstr)) parse_error(p, "Invalid regular expression flags");
        p->pos = i;
        lex_next(p);
        Node *n = node_new(N_REGEX);
        n->str = buf_take(&pat);
        Node *f = node_new(N_STR);
        f->str = flstr;
        n->a = f;
        return n;
    }
    if (p->cur.type == TK_TEMPLATE) {
        Node *n = parse_template(p, p->cur.str, NULL);
        lex_next(p);
        return n;
    }
    if (p->cur.type == TK_NUM) {
        Node *n;
        if (p->cur.biglit) { n = node_new(N_BIGINT); n->str = p->cur.str; }
        else { n = node_new(N_NUM); n->num = p->cur.num; }
        if (p->cur.legacy) n->flags |= 64;
        lex_next(p);
        return n;
    }
    if (p->cur.type == TK_STR) {
        Node *n = node_new(N_STR);
        n->str = p->cur.str;
        if (p->cur.legacy) n->flags |= 64;
        lex_next(p);
        return n;
    }
    if (is_word(p, "import")) {
        lex_next(p);
        if (is_punct(p, ".")) {
            lex_next(p);
            if (!p->is_module) parse_error(p, "Cannot use 'import.meta' outside a module");
            if (!is_word(p, "meta")) parse_error(p, "expected 'meta' after import. at byte %zu", p->cur.pos);
            else lex_next(p);
            return node_new(N_IMPORT_META);
        }
        if (is_punct(p, "(")) {
            lex_next(p);
            Node *n = node_new(N_DYNAMIC_IMPORT);
            n->a = parse_assignment(p);
            if (match_punct(p, ",")) {
                if (!is_punct(p, ")")) n->b = parse_assignment(p);
                if (match_punct(p, ",")) { if (!is_punct(p, ")")) parse_error(p, "dynamic import accepts at most two arguments at byte %zu", p->cur.pos); }
            }
            expect_punct(p, ")");
            return n;
        }
        parse_error(p, "Unexpected token after import at byte %zu", p->cur.pos);
        return node_new(N_UNDEF);
    }
    if (is_word(p, "true") || is_word(p, "false")) {
        Node *n = node_new(N_BOOL);
        n->num = is_word(p, "true");
        lex_next(p);
        return n;
    }
    if (is_word(p, "null")) { lex_next(p); return node_new(N_NULL); }
    if (is_word(p, "this")) { lex_next(p); return node_new(N_THIS); }
    if (is_word(p, "async")) {
        size_t async_start = p->cur.pos;
        Parser next = *p;
        lex_next(&next);
        int has_lt = has_line_terminator_between(p->src, p->pos, next.cur.pos);
        if (is_punct(&next, "=>")) {
            /* 'async =>' is an ordinary arrow whose parameter is named async. */
        } else {
            if (!has_lt && is_word(&next, "function")) {
                lex_next(p); /* async */
                lex_next(p); /* function */
                return parse_function(p, 0, 1, async_start);
            }
            if (!has_lt) {
                Parser trial = next;
                trial.in_async = 1;
                Node *fn = parse_primary(&trial);
                if (!trial.failed && fn && fn->kind == N_FUNC && (fn->flags & 4)) {
                    *p = trial;
                    fn->flags |= 8;
                    fn->source_text = src_slice(p, async_start, p->prev_end);
                    return fn;
                }
            }
            Node *n = node_new(N_IDENT);
            n->str = p->cur.str;
            lex_next(p);
            return n;
        }
    }
    if (is_word(p, "function")) { size_t start = p->cur.pos; lex_next(p); return parse_function(p, 0, 0, start); }
    if (is_word(p, "class")) { size_t start = p->cur.pos; lex_next(p); return parse_class(p, 0, start); }
    if (is_word(p, "super")) {
        Node *n = node_new(N_IDENT);
        n->str = p->cur.str;
        lex_next(p);
        if (is_punct(p, "?.")) {
            parse_error(p, "'super' cannot be used with optional chaining at byte %zu", p->cur.pos);
        } else if (is_punct(p, "(")) {
            if (!p->super_call_ok)
                parse_error(p, "'super()' is only valid in a derived class constructor at byte %zu", p->cur.pos);
        } else if (is_punct(p, ".") || is_punct(p, "[")) {
            if (!p->super_prop_ok)
                parse_error(p, "'super' property access is not allowed here at byte %zu", p->cur.pos);
        } else {
            parse_error(p, "'super' keyword unexpected here at byte %zu", p->cur.pos);
        }
        return n;
    }
    if (is_punct(p, "(")) {
        /* Try arrow function: (a, b) => expr/block */
        size_t arrow_start = p->cur.pos;
        int outer_no_in = p->no_in;
        p->no_in = 0;
        Parser saved = *p;
        NodeList params; memset(&params, 0, sizeof(params));
        lex_next(p);
        int ok = 1;
        if (!is_punct(p, ")")) {
            for (;;) {
                Node *param = NULL;
                if (is_punct(p, "...")) {
                    lex_next(p);
                    param = parse_pattern(p);
                    param->flags |= 1;
                } else if (is_punct(p, "{") || is_punct(p, "[")) {
                    param = parse_pattern(p);
                } else if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
                    param = node_new(N_IDENT);
                    param->str = p->cur.str;
                    lex_next(p);
                } else { ok = 0; break; }
                if (!(param->flags & 1) && match_punct(p, "=")) param->a = parse_assignment(p);
                list_push(&params, param);
                if (is_punct(p, ",")) {
                    if (param->flags & 1) {
                        parse_error(p, "rest parameter must be last formal parameter at byte %zu", p->cur.pos);
                        ok = 0; break;
                    }
                    lex_next(p); continue;
                }
                break;
            }
        }
        if (ok && is_punct(p, ")")) {
            Parser after_rparen = *p;
            lex_next(p); /* ) */
            if (is_punct(p, "=>")) {
                lex_next(p); /* => */
                Node *fn = node_new(N_FUNC);
                fn->flags = 4;
                fn->list = params;
                int old_top_await = p->allow_top_await;
                p->allow_top_await = 0;
                if (is_punct(p, "{")) {
                    p->func_depth++; fn->a = parse_block(p); p->func_depth--;
                    if (fn->a && fn->a->kind == N_BLOCK) mark_strict_directive(&fn->a->list, fn);
                    check_use_strict_params(p, fn);
                } else {
                    Node *blk = node_new(N_BLOCK);
                    Node *ret = node_new(N_RETURN);
                    ret->a = parse_assignment(p);
                    list_push(&blk->list, ret);
                    fn->a = blk;
                }
                p->allow_top_await = old_top_await;
                p->no_in = outer_no_in;
                fn->source_text = src_slice(p, arrow_start, p->prev_end);
                return fn;
            }
            *p = after_rparen;
        }
        *p = saved;
        p->no_in = 0;
        lex_next(p);
        Node *e = parse_expression(p);
        expect_punct(p, ")");
        p->no_in = outer_no_in;
        if (e) e->paren = 1;
        return e;
    }
    if (is_punct(p, "[")) return parse_array(p);
    if (is_punct(p, "{")) return parse_object(p);
    if (p->cur.type == TK_IDENT) {
        if (token_reserved_word(p)) {
            if (p->cur.escaped) parse_error(p, "escaped reserved word '%s' cannot be an identifier", p->cur.str);
            else parse_error(p, "reserved word '%s' cannot be an identifier", p->cur.str);
            lex_next(p);
            return node_new(N_UNDEF);
        }
        char *ident = p->cur.str;
        size_t ident_start = p->cur.pos;
        /* Lookahead for single-parameter arrow function. */
        {
            Parser saved = *p;
            lex_next(p);
            if (is_punct(p, "=>")) {
                lex_next(p);
                Node *fn = node_new(N_FUNC);
                fn->flags = 4;
                Node *param = node_new(N_IDENT);
                param->str = ident;
                list_push(&fn->list, param);
                int old_top_await = p->allow_top_await;
                p->allow_top_await = 0;
                if (is_punct(p, "{")) {
                    p->func_depth++; fn->a = parse_block(p); p->func_depth--;
                    if (fn->a && fn->a->kind == N_BLOCK) mark_strict_directive(&fn->a->list, fn);
                    check_use_strict_params(p, fn);
                } else {
                    Node *blk = node_new(N_BLOCK);
                    Node *ret = node_new(N_RETURN);
                    ret->a = parse_assignment(p);
                    list_push(&blk->list, ret);
                    fn->a = blk;
                }
                p->allow_top_await = old_top_await;
                fn->source_text = src_slice(p, ident_start, p->prev_end);
                return fn;
            }
            *p = saved;
        }
        Node *n = node_new(N_IDENT);
        n->str = ident;
        lex_next(p);
        return n;
    }
    parse_error(p, "unexpected token at byte %zu", p->cur.pos);
    lex_next(p);
    return node_new(N_UNDEF);
}

/* Fix postfix ++/-- handling: parse_postfix uses lookahead instead of match_punct. */
static Node *parse_unary(Parser *p);

static int word_binop(Parser *p, int *prec, int *right_assoc, OpKind *op) {
    *right_assoc = 0;
    if (p->cur.type == TK_PUNCT) {
        const char *s = p->cur.str;
        if (!strcmp(s, "||")) { *prec = 1; *op = OP_OR; return 1; }
        if (!strcmp(s, "?\?")) { *prec = 1; *op = OP_NULLISH; return 1; }
        if (!strcmp(s, "&&")) { *prec = 2; *op = OP_AND; return 1; }
        if (!strcmp(s, "|")) { *prec = 3; *op = OP_BOR; return 1; }
        if (!strcmp(s, "^")) { *prec = 4; *op = OP_BXOR; return 1; }
        if (!strcmp(s, "&")) { *prec = 5; *op = OP_BAND; return 1; }
        if (!strcmp(s, "==")) { *prec = 6; *op = OP_EQ; return 1; }
        if (!strcmp(s, "!=")) { *prec = 6; *op = OP_NE; return 1; }
        if (!strcmp(s, "===")) { *prec = 6; *op = OP_SEQ; return 1; }
        if (!strcmp(s, "!==")) { *prec = 6; *op = OP_SNEQ; return 1; }
        if (!strcmp(s, "<")) { *prec = 7; *op = OP_LT; return 1; }
        if (!strcmp(s, ">")) { *prec = 7; *op = OP_GT; return 1; }
        if (!strcmp(s, "<=")) { *prec = 7; *op = OP_LE; return 1; }
        if (!strcmp(s, ">=")) { *prec = 7; *op = OP_GE; return 1; }
        if (!strcmp(s, "<<")) { *prec = 8; *op = OP_SHL; return 1; }
        if (!strcmp(s, ">>")) { *prec = 8; *op = OP_SHR; return 1; }
        if (!strcmp(s, ">>>")) { *prec = 8; *op = OP_USHR; return 1; }
        if (!strcmp(s, "+")) { *prec = 9; *op = OP_ADD; return 1; }
        if (!strcmp(s, "-")) { *prec = 9; *op = OP_SUB; return 1; }
        if (!strcmp(s, "*")) { *prec = 10; *op = OP_MUL; return 1; }
        if (!strcmp(s, "/")) { *prec = 10; *op = OP_DIV; return 1; }
        if (!strcmp(s, "%")) { *prec = 10; *op = OP_MOD; return 1; }
        if (!strcmp(s, "**")) { *prec = 11; *op = OP_POW; *right_assoc = 1; return 1; }
        return 0;
    }
    if (is_word(p, "in")) { if (p->no_in) return 0; *prec = 7; *op = OP_IN; return 1; }
    if (is_word(p, "instanceof")) { *prec = 7; *op = OP_INSTANCEOF; return 1; }
    return 0;
}

static Node *parse_binary(Parser *p, int min_prec) {
    Node *left = parse_unary(p);
    if (min_prec <= 7 && left && left->kind == N_IDENT && left->str && left->str[0] == '#' && !p->no_in && is_word(p, "in")) {
        lex_next(p);
        Node *right = parse_binary(p, 8);
        Node *lit = node_new(N_STR); lit->str = left->str; lit->flags |= 128;
        return node_bin(OP_IN, lit, right);
    }
    for (;;) {
        int prec, ra;
        OpKind op;
        if (!word_binop(p, &prec, &ra, &op) || prec < min_prec) break;
        lex_next(p);
        Node *right = parse_binary(p, ra ? prec : prec + 1);
        left = node_bin(op, left, right);
    }
    return left;
}

static Node *parse_conditional(Parser *p) {
    Node *e = parse_binary(p, 1);
    if (match_punct(p, "?")) {
        Node *n = node_new(N_TERNARY);
        n->a = e;
        n->b = parse_assignment(p);
        expect_punct(p, ":");
        n->c = parse_assignment(p);
        return n;
    }
    return e;
}

static int assignment_op(const char *s) {
    if (!strcmp(s, "=")) return OP_NONE;
    if (!strcmp(s, "+=")) return OP_ADD;
    if (!strcmp(s, "-=")) return OP_SUB;
    if (!strcmp(s, "*=")) return OP_MUL;
    if (!strcmp(s, "/=")) return OP_DIV;
    if (!strcmp(s, "%=")) return OP_MOD;
    if (!strcmp(s, "**=")) return OP_POW;
    if (!strcmp(s, "<<=")) return OP_SHL;
    if (!strcmp(s, ">>=")) return OP_SHR;
    if (!strcmp(s, ">>>=")) return OP_USHR;
    if (!strcmp(s, "&=")) return OP_BAND;
    if (!strcmp(s, "|=")) return OP_BOR;
    if (!strcmp(s, "^=")) return OP_BXOR;
    if (!strcmp(s, "&&=")) return OP_AND;
    if (!strcmp(s, "||=")) return OP_OR;
    if (!strcmp(s, "?\?=")) return OP_NULLISH;
    return -1;
}

static int is_simple_assign_target(Node *n) {
    if (!n) return 0;
    if (n->kind == N_IDENT) return 1;
    if (n->kind == N_MEMBER || n->kind == N_INDEX || n->kind == N_CALL)
        return (n->flags & 2) == 0; /* optional chains are not assignment targets */
    return 0;
}
static int is_assign_pattern_target(Node *n);
static int is_rest_simple_target(Node *n) {
    if (!n) return 0;
    return n->kind == N_IDENT || n->kind == N_MEMBER || n->kind == N_INDEX;
}
static int is_assign_pattern_element(Node *el) {
    if (!el) return 0;
    if (el->kind == N_UNDEF && (el->flags & 3) == 3) return 1; /* array hole */
    if (el->kind == N_SPREAD) {
        if (el->paren || !el->a) return 0;
        if (is_rest_simple_target(el->a)) return 1;
        return (el->a->kind == N_ARRAY || el->a->kind == N_OBJECT) &&
               is_assign_pattern_target(el->a);
    }
    if (el->kind == N_ASSIGN) return !el->paren && el->a && is_assign_pattern_target(el->a);
    return is_assign_pattern_target(el);
}
static int is_assign_pattern_target(Node *n) {
    if (!n) return 0;
    if ((n->kind == N_ARRAY || n->kind == N_OBJECT) && n->paren) return 0;
    if (is_simple_assign_target(n)) return 1;
    if (n->kind == N_ARRAY) {
        for (int i = 0; i < n->list.len; i++) {
            Node *el = n->list.items[i];
            if (!is_assign_pattern_element(el)) return 0;
            if (el && el->kind == N_SPREAD) {
                if (i != n->list.len - 1) return 0;
                if (el->flags & 128) return 0; /* trailing comma after rest */
            }
        }
        return 1;
    }
    if (n->kind == N_OBJECT) {
        for (int i = 0; i < n->list.len; i++) {
            Node *prop = n->list.items[i];
            if (!prop || !prop->a) return 0;
            if (prop->flags & 2) { /* object rest must be last and have no trailing comma */
                if (prop->flags & 128) return 0;
                if (i != n->list.len - 1) return 0;
                if (!is_rest_simple_target(prop->a)) return 0;
                continue;
            }
            if (!is_assign_pattern_element(prop->a)) return 0;
        }
        return 1;
    }
    return 0;
}
static Node *parse_assignment(Parser *p) {
    Node *left = parse_conditional(p);
    if (p->cur.type == TK_PUNCT) {
        int op = assignment_op(p->cur.str);
        if (op >= 0) {
            lex_next(p);
            Node *right = parse_assignment(p);
            int ok = (op == OP_NONE)
                ? (is_simple_assign_target(left) || is_assign_pattern_target(left))
                : is_simple_assign_target(left);
            if (!ok)
                parse_error(p, "invalid assignment target at byte %zu", p->cur.pos);
            Node *n = node_new(N_ASSIGN);
            n->op = op; n->a = left; n->b = right;
            return n;
        }
    }
    return left;
}

static Node *parse_expression(Parser *p) {
    Node *left = parse_assignment(p);
    while (match_punct(p, ",")) left = node_bin(OP_COMMA, left, parse_assignment(p));
    return left;
}

static void parse_call_args(Parser *p, NodeList *out) {
    /* '(' already consumed */
    int saved_no_in = p->no_in; p->no_in = 0;
    while (!p->failed && !is_punct(p, ")")) {
        Node *arg;
        if (match_punct(p, "...")) {
            arg = node_new(N_SPREAD);
            arg->a = parse_assignment(p);
        } else arg = parse_assignment(p);
        list_push(out, arg);
        if (!match_punct(p, ",")) break;
    }
    expect_punct(p, ")");
    p->no_in = saved_no_in;
}

static Node *parse_new_tail(Parser *p);

static Node *parse_new_member(Parser *p) {
    Node *callee;
    if (is_word(p, "new")) {
        lex_next(p);
        callee = parse_new_tail(p);
    } else {
        callee = parse_primary(p);
    }
    if (callee && callee->kind == N_IDENT && callee->str && !strcmp(callee->str, "super") && is_punct(p, "("))
        parse_error(p, "'new super()' is not allowed at byte %zu", p->cur.pos);
    for (;;) {
        if (is_punct(p, ".")) {
            lex_next(p);
            if (p->cur.type != TK_IDENT) { parse_error(p, "expected property name at byte %zu", p->cur.pos); break; }
            Node *m = node_new(N_MEMBER); m->a = callee; m->str = p->cur.str;
            lex_next(p); callee = m;
        } else if (match_punct(p, "[")) {
            int saved_no_in = p->no_in; p->no_in = 0;
            Node *ix = node_new(N_INDEX); ix->a = callee; ix->b = parse_expression(p);
            p->no_in = saved_no_in;
            expect_punct(p, "]"); callee = ix;
        } else if (p->cur.type == TK_TEMPLATE) {
            Node *tt = node_new(N_TAGGED_TEMPLATE);
            tt->a = callee;
            tt->b = parse_template(p, p->cur.str, &tt->raw);
            tt->tag_id = ++template_site_seq;
            lex_next(p);
            callee = tt;
        } else break;
    }
    return callee;
}

static Node *parse_new_tail(Parser *p) {
    if (match_punct(p, ".")) {
        if (!is_word(p, "target")) {
            parse_error(p, "expected target after new. at byte %zu", p->cur.pos);
            return node_new(N_NEW_TARGET);
        }
        if (!p->allow_new_target)
            parse_error(p, "new.target expression is not allowed here at byte %zu", p->cur.pos);
        lex_next(p);
        return node_new(N_NEW_TARGET);
    }
    Node *callee = parse_new_member(p);
    Node *n = node_new(N_NEW);
    n->a = callee;
    if (match_punct(p, "(")) parse_call_args(p, &n->list);
    return n;
}

static Node *parse_unary_inner(Parser *p, int allow_yield) {
    if (p->failed) return node_new(N_UNDEF);
    if ((p->in_async || p->allow_top_await) && is_word(p, "await")) {
        lex_next(p);
        Node *n = node_new(N_UNARY); n->op = OP_AWAIT; n->a = parse_unary_inner(p, 0); return n;
    }
    if (match_punct(p, "!")) {
        Node *n = node_new(N_UNARY); n->op = OP_NOT; n->a = parse_unary_inner(p, 0); return n;
    }
    if (match_punct(p, "~")) {
        Node *n = node_new(N_UNARY); n->op = OP_BITNOT; n->a = parse_unary_inner(p, 0); return n;
    }
    if (match_punct(p, "+")) {
        Node *n = node_new(N_UNARY); n->op = OP_POS; n->a = parse_unary_inner(p, 0); return n;
    }
    if (match_punct(p, "-")) {
        Node *n = node_new(N_UNARY); n->op = OP_NEG; n->a = parse_unary_inner(p, 0); return n;
    }
    if (is_word(p, "typeof")) {
        lex_next(p);
        Node *n = node_new(N_UNARY); n->op = OP_TYPEOF; n->a = parse_unary_inner(p, 0); return n;
    }
    if (is_word(p, "void")) {
        lex_next(p);
        Node *n = node_new(N_UNARY); n->op = OP_VOID; n->a = parse_unary_inner(p, 0); return n;
    }
    if (match_word(p, "delete")) {
        Node *n = node_new(N_UNARY); n->op = OP_DELETE; n->a = parse_unary_inner(p, 0);
        if (n->a && n->a->kind == N_MEMBER && n->a->str && n->a->str[0] == '#') parse_error(p, "private fields cannot be deleted at byte %zu", p->cur.pos);
        return n;
    }
    if (is_punct(p, "++") || is_punct(p, "--")) {
        int inc = is_punct(p, "++");
        lex_next(p);
        Node *n = node_new(N_UPDATE);
        n->op = inc ? OP_INC : OP_DEC;
        n->a = parse_unary_inner(p, 0);
        if (!is_simple_assign_target(n->a))
            parse_error(p, "invalid update target at byte %zu", p->cur.pos);
        return n;
    }
    if (!allow_yield && p->in_gen && is_word(p, "yield")) {
        parse_error(p, "yield expression cannot be used directly as a unary operand at byte %zu", p->cur.pos);
        return node_new(N_UNDEF);
    }
    if (allow_yield && p->in_gen && is_word(p, "yield")) {
        lex_next(p);
        Node *yn = node_new(N_YIELD);
        if (match_punct(p, "*")) yn->flags |= 1;
        if (!p->failed && p->cur.type != TK_EOF) {
            int can = 1;
            if (p->cur.type == TK_PUNCT) {
                const char *ps = p->cur.str ? p->cur.str : "";
                if (!strcmp(ps, ";") || !strcmp(ps, "}") || !strcmp(ps, ")") || !strcmp(ps, "]") || !strcmp(ps, ",") || !strcmp(ps, ":")) can = 0;
            }
            if (can) yn->a = parse_assignment(p);
        }
        return yn;
    }
    Node *e;
    if (match_word(p, "new")) {
        e = parse_new_tail(p);
    } else {
        e = parse_primary(p);
    }
    /* postfix chain */
    int opt_chain = 0;
    for (;;) {
        if (is_punct(p, "?.")) {
            lex_next(p);
            opt_chain = 1;
            if (is_punct(p, "(")) {
                lex_next(p);
                Node *n = node_new(N_CALL);
                n->a = e;
                n->flags |= 2;
                parse_call_args(p, &n->list);
                e = n;
            } else if (is_punct(p, "[")) {
                lex_next(p);
                Node *n = node_new(N_INDEX);
                n->a = e; n->b = parse_expression(p);
                n->flags |= 2;
                expect_punct(p, "]");
                e = n;
            } else if (p->cur.type == TK_IDENT) {
                Node *n = node_new(N_MEMBER);
                n->a = e; n->str = p->cur.str;
                n->flags |= 2;
                lex_next(p);
                e = n;
            } else {
                parse_error(p, "expected property or call after ?. at byte %zu", p->cur.pos);
                break;
            }
        } else if (match_punct(p, ".")) {
            if (p->cur.type != TK_IDENT) {
                parse_error(p, "expected property name at byte %zu", p->cur.pos);
                break;
            }
            if (p->cur.str && p->cur.str[0] == '#' && e && e->kind == N_IDENT && e->str && !strcmp(e->str, "super"))
                parse_error(p, "private fields cannot be accessed on super at byte %zu", p->cur.pos);
            Node *n = node_new(N_MEMBER);
            n->a = e; n->str = p->cur.str;
            if (opt_chain) n->flags |= 2;
            lex_next(p);
            e = n;
        } else if (match_punct(p, "[")) {
            int saved_no_in = p->no_in; p->no_in = 0;
            Node *n = node_new(N_INDEX);
            n->a = e; n->b = parse_expression(p);
            p->no_in = saved_no_in;
            if (opt_chain) n->flags |= 2;
            expect_punct(p, "]");
            e = n;
        } else if (match_punct(p, "(")) {
            Node *n = node_new(N_CALL);
            n->a = e;
            if (opt_chain) n->flags |= 2;
            parse_call_args(p, &n->list);
            e = n;
        } else if (p->cur.type == TK_TEMPLATE) {
            if (opt_chain) parse_error(p, "tagged template cannot be used with optional chaining at byte %zu", p->cur.pos);
            Node *n = node_new(N_TAGGED_TEMPLATE);
            n->a = e;
            n->b = parse_template(p, p->cur.str, &n->raw);
            n->tag_id = ++template_site_seq;
            lex_next(p);
            e = n;
        } else if (is_punct(p, "++") || is_punct(p, "--")) {
            int inc = is_punct(p, "++");
            lex_next(p);
            Node *n = node_new(N_UPDATE);
            n->op = inc ? OP_INC : OP_DEC;
            n->flags = 1;
            n->a = e;
            if (!is_simple_assign_target(e))
                parse_error(p, "invalid update target at byte %zu", p->cur.pos);
            e = n;
        } else {
            break;
        }
    }
    return e;
}

static Node *parse_unary(Parser *p) {
    return parse_unary_inner(p, 1);
}

static Node *parse_statement(Parser *p);


static char *mod_parse_specifier(Parser *p) {
    if (p->cur.type != TK_STR) {
        parse_error(p, "expected module specifier string at byte %zu", p->cur.pos);
        return NULL;
    }
    char *sp = p->cur.str ? xstrdup(p->cur.str) : xstrdup("");
    lex_next(p);
    return sp;
}
static void mod_parse_attrs(Parser *p, Node *decl) {
    if (!decl) return;
    if (!is_word(p, "with") && !is_word(p, "assert")) return;
    lex_next(p);
    if (!is_punct(p, "{")) { parse_error(p, "expected '{' after import attributes at byte %zu", p->cur.pos); return; }
    lex_next(p);
    while (!p->failed && !is_punct(p, "}")) {
        char *key = NULL;
        if (p->cur.type == TK_IDENT) { key = xstrdup(p->cur.str); lex_next(p); }
        else if (p->cur.type == TK_STR) { key = xstrdup(p->cur.str ? p->cur.str : ""); lex_next(p); }
        else { parse_error(p, "expected import attribute name at byte %zu", p->cur.pos); free(key); return; }
        if (!is_punct(p, ":")) { parse_error(p, "expected ':' in import attributes at byte %zu", p->cur.pos); free(key); return; }
        lex_next(p);
        if (p->cur.type != TK_STR) { parse_error(p, "import attribute value must be a string at byte %zu", p->cur.pos); free(key); return; }
        char *val = xstrdup(p->cur.str ? p->cur.str : "");
        lex_next(p);
        int dup_attr = 0;
        for (int ai = 0; ai < decl->raw.len; ai++) {
            Node *ap = decl->raw.items[ai];
            if (ap && ap->label && !strcmp(ap->label, key)) { dup_attr = 1; break; }
        }
        if (dup_attr) {
            char msg[256];
            snprintf(msg, sizeof(msg), "Duplicate import attribute \"%s\"", key);
            parse_error(p, msg);
            free(key); free(val);
            return;
        }
        Node *apr = node_new(N_PROP);
        apr->label = xstrdup(key);
        apr->str = xstrdup(val);
        list_push(&decl->raw, apr);
        if (!strcmp(key, "type")) {
            if (!decl->b) decl->b = node_new(N_STR);
            free(decl->b->str);
            decl->b->str = xstrdup(val);
        }
        free(key); free(val);
        if (!match_punct(p, ",")) break;
    }
    expect_punct(p, "}");
}
static int mod_is_binding_ident(Parser *p) {
    return p->cur.type == TK_IDENT && !token_reserved_word(p);
}
static Node *mod_parse_import_decl(Parser *p) {
    Node *n = node_new(N_IMPORT_DECL);
    lex_next(p); /* import */
    if (p->cur.type == TK_STR) {
        n->str = mod_parse_specifier(p);
        mod_parse_attrs(p, n);
        if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
            parse_error(p, "missing semicolon after import at byte %zu", p->cur.pos);
        return n;
    }
    int need_from = 0;
    if (mod_is_binding_ident(p)) {
        Node *e = node_new(N_PROP);
        e->label = xstrdup(p->cur.str);
        e->flags = 1; /* default */
        list_push(&n->list, e);
        lex_next(p);
        need_from = 1;
        if (match_punct(p, ",")) { if (!is_punct(p, "{") && !is_punct(p, "*")) parse_error(p, "expected import clause after comma at byte %zu", p->cur.pos); }
    }
    if (is_punct(p, "*")) {
        lex_next(p);
        if (!is_word(p, "as")) parse_error(p, "expected 'as' after import * at byte %zu", p->cur.pos);
        else lex_next(p);
        if (!mod_is_binding_ident(p)) parse_error(p, "expected binding identifier at byte %zu", p->cur.pos);
        Node *e = node_new(N_PROP);
        e->label = xstrdup(p->cur.str ? p->cur.str : "");
        e->flags = 2; /* namespace */
        list_push(&n->list, e);
        if (mod_is_binding_ident(p)) lex_next(p);
        need_from = 1;
    } else if (is_punct(p, "{")) {
        lex_next(p);
        while (!p->failed && !is_punct(p, "}")) {
            char *imp = NULL;
            if (p->cur.type == TK_STR) { imp = xstrdup(p->cur.str); lex_next(p); }
            else if (p->cur.type == TK_IDENT && !p->cur.escaped) { imp = xstrdup(p->cur.str); lex_next(p); }
            else { parse_error(p, "expected import name at byte %zu", p->cur.pos); break; }
            char *loc = NULL;
            if (is_word(p, "as")) {
                lex_next(p);
                if (!mod_is_binding_ident(p)) { parse_error(p, "expected local binding after 'as' at byte %zu", p->cur.pos); break; }
                loc = xstrdup(p->cur.str); lex_next(p);
            } else loc = xstrdup(imp);
            if (!mod_is_binding_ident(p) && p->cur.type == TK_IDENT && !strcmp(imp, loc)) { /* already consumed identifier above */ }
            Node *e = node_new(N_PROP);
            e->str = imp; e->label = loc; e->flags = 0;
            list_push(&n->list, e);
            if (!match_punct(p, ",")) break;
        }
        expect_punct(p, "}");
        need_from = 1;
    }
    if (need_from) {
        if (!is_word(p, "from")) parse_error(p, "expected 'from' in import declaration at byte %zu", p->cur.pos);
        else lex_next(p);
        n->str = mod_parse_specifier(p);
        mod_parse_attrs(p, n);
    }
    if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
        parse_error(p, "missing semicolon after import at byte %zu", p->cur.pos);
    return n;
}
static Node *mod_parse_export_decl(Parser *p) {
    Node *n = node_new(N_EXPORT_DECL);
    lex_next(p); /* export */
    if (match_word(p, "default")) {
        n->flags = 2;
        size_t start = p->cur.pos;
        if (is_word(p, "function")) { lex_next(p); n->a = parse_function(p, 0, 0, start); }
        else if (is_word(p, "class")) { lex_next(p); n->a = parse_class(p, 0, start); }
        else {
            n->a = parse_assignment(p);
            if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
                parse_error(p, "missing semicolon after export default at byte %zu", p->cur.pos);
        }
        return n;
    }
    if (is_punct(p, "*")) {
        lex_next(p);
        n->flags = 4 | 1;
        if (is_word(p, "as")) {
            lex_next(p);
            n->flags |= 8;
            if (p->cur.type == TK_IDENT && !p->cur.escaped) { n->label = xstrdup(p->cur.str); lex_next(p); }
            else parse_error(p, "expected namespace name after export * as at byte %zu", p->cur.pos);
        }
        if (!is_word(p, "from")) parse_error(p, "expected 'from' after export * at byte %zu", p->cur.pos);
        else lex_next(p);
        n->str = mod_parse_specifier(p);
        mod_parse_attrs(p, n);
        if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
            parse_error(p, "missing semicolon after export at byte %zu", p->cur.pos);
        return n;
    }
    if (is_punct(p, "{")) {
        lex_next(p);
        while (!p->failed && !is_punct(p, "}")) {
            char *loc = NULL, *exp = NULL;
            if (p->cur.type == TK_STR) { loc = xstrdup(p->cur.str); lex_next(p); }
            else if (p->cur.type == TK_IDENT) { loc = xstrdup(p->cur.str); lex_next(p); }
            else { parse_error(p, "expected export name at byte %zu", p->cur.pos); break; }
            if (is_word(p, "as")) {
                lex_next(p);
                if (p->cur.type == TK_STR) { exp = xstrdup(p->cur.str); lex_next(p); }
                else if (p->cur.type == TK_IDENT) { exp = xstrdup(p->cur.str); lex_next(p); }
                else { parse_error(p, "expected exported name at byte %zu", p->cur.pos); break; }
            } else exp = xstrdup(loc);
            Node *e = node_new(N_PROP);
            e->str = loc; e->label = exp;
            list_push(&n->list, e);
            if (!match_punct(p, ",")) break;
        }
        expect_punct(p, "}");
        if (is_word(p, "from")) {
            lex_next(p);
            n->flags |= 1;
            n->str = mod_parse_specifier(p);
            mod_parse_attrs(p, n);
        }
        if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
            parse_error(p, "missing semicolon after export at byte %zu", p->cur.pos);
        return n;
    }
    int kind = -1;
    if (match_word(p, "var")) kind = 0;
    else if (let_starts_decl(p)) { lex_next(p); kind = 1; }
    else if (match_word(p, "const")) kind = 2;
    if (kind >= 0) {
        n->a = parse_var_decl(p, 1, kind);
        return n;
    }
    if (is_word(p, "function")) { size_t st = p->cur.pos; lex_next(p); n->a = parse_function(p, 1, 0, st); return n; }
    if (is_word(p, "class")) { size_t st = p->cur.pos; lex_next(p); n->a = parse_class(p, 1, st); return n; }
    parse_error(p, "unexpected token after export at byte %zu", p->cur.pos);
    return n;
}

static Node *parse_statement(Parser *p) {
    if (p->failed) return node_new(N_EMPTY);
    if (match_punct(p, ";")) return node_new(N_EMPTY);
    if (is_punct(p, "{")) return parse_block(p);
    if (p->cur.type == TK_IDENT) {
        Parser saved = *p; char *lab = p->cur.str;
        int lab_escaped = p->cur.escaped;
        lex_next(p);
        if (match_punct(p, ":")) {
            if (is_reserved_word_str(lab)) {
                if (lab_escaped) parse_error(p, "escaped reserved word '%s' cannot be a label", lab);
                else parse_error(p, "reserved word '%s' cannot be a label", lab);
            }
            Node *body = parse_annexb_substatement(p);
            if (p->no_lex_decl && body && body->kind == N_FUNC && (body->flags & 2))
                parse_error(p, "labelled function declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
            if (body && (body->kind == N_WHILE || body->kind == N_FOR || body->kind == N_DOWHILE || body->kind == N_FORIN || body->kind == N_FOROF)) {
                if (!body->label) body->label = lab;
                else {
                    Node *extra = node_new(N_LABEL);
                    extra->str = lab;
                    list_push(&body->label_list, extra);
                }
                return body;
            }
            Node *ln = node_new(N_LABEL); ln->str = lab; ln->a = body; return ln;
        }
        *p = saved;
    }
    if (is_word(p, "import")) {
        Parser nx = *p; lex_next(&nx);
        if (!is_punct(&nx, "(") && !is_punct(&nx, ".")) {
            if (!p->is_module) parse_error(p, "Cannot use import statement outside a module");
            else if (p->func_depth > 0) parse_error(p, "'import' may only appear at top level of a module");
            else return mod_parse_import_decl(p);
            return node_new(N_EMPTY);
        }
    }
    if (is_word(p, "export")) {
        if (!p->is_module) parse_error(p, "Unexpected token 'export'");
        else if (p->func_depth > 0) parse_error(p, "'export' may only appear at top level of a module");
        else return mod_parse_export_decl(p);
        return node_new(N_EMPTY);
    }

    if (is_word(p, "async")) {
        size_t async_start = p->cur.pos;
        Parser next = *p;
        lex_next(&next);
        int has_lt = has_line_terminator_between(p->src, p->pos, next.cur.pos);
        if (!has_lt && is_word(&next, "function")) {
            lex_next(p); /* async */
            lex_next(p); /* function */
            return parse_function(p, 1, 1, async_start);
        }
    }
    {
        int decl_kind = -1;
        if (match_word(p, "var")) decl_kind = 0;
        else if (let_starts_decl(p)) { lex_next(p); decl_kind = 1; }
        else if (match_word(p, "const")) decl_kind = 2;
        else if (is_word(p, "using")) {
            Parser nx = *p;
            lex_next(&nx);
            if (!has_line_terminator_between(p->src, p->pos, nx.cur.pos) &&
                nx.cur.type == TK_IDENT && !token_reserved_word(&nx)) {
                Parser nx2 = nx;
                lex_next(&nx2);
                if (is_punct(&nx2, "=")) { lex_next(p); decl_kind = 3; }
            }
        } else if (is_word(p, "await")) {
            Parser nx = *p;
            lex_next(&nx);
            if (!has_line_terminator_between(p->src, p->pos, nx.cur.pos) && is_word(&nx, "using")) {
                Parser nx2 = nx;
                lex_next(&nx2);
                if (!has_line_terminator_between(p->src, nx.cur.pos, nx2.cur.pos) &&
                    nx2.cur.type == TK_IDENT && !token_reserved_word(&nx2)) {
                    Parser nx3 = nx2;
                    lex_next(&nx3);
                    if (is_punct(&nx3, "=")) { lex_next(p); lex_next(p); decl_kind = 4; }
                }
            }
        }
        if (decl_kind >= 0) {
            if (p->no_lex_decl && (decl_kind >= 1 && decl_kind <= 4))
                parse_error(p, "lexical declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
            return parse_var_decl(p, 1, decl_kind);
        }
    }
    if (is_word(p, "function")) { size_t start = p->cur.pos; lex_next(p); return parse_function(p, 1, 0, start); }
    if (is_word(p, "class")) {
        size_t start = p->cur.pos;
        lex_next(p);
        if (p->no_lex_decl)
            parse_error(p, "class declaration cannot appear in a single-statement context at byte %zu", p->cur.pos);
        return parse_class(p, 1, start);
    }

    if (match_word(p, "if")) {
        Node *n = node_new(N_IF);
        expect_punct(p, "(");
        n->a = parse_expression(p);
        expect_punct(p, ")");
        n->b = parse_annexb_substatement(p);
        if (match_word(p, "else")) n->c = parse_annexb_substatement(p);
        return n;
    }
    if (match_word(p, "with")) {
        Node *n = node_new(N_WITH);
        expect_punct(p, "(");
        n->a = parse_expression(p);
        expect_punct(p, ")");
        n->b = parse_substatement(p);
        return n;
    }
    if (match_word(p, "while")) {
        Node *n = node_new(N_WHILE);
        expect_punct(p, "(");
        n->a = parse_expression(p);
        expect_punct(p, ")");
        n->b = parse_substatement(p);
        return n;
    }
    if (match_word(p, "do")) {
        Node *n = node_new(N_DOWHILE);
        n->a = parse_substatement(p);
        if (!match_word(p, "while")) parse_error(p, "expected 'while' after do body");
        expect_punct(p, "(");
        n->b = parse_expression(p);
        expect_punct(p, ")");
        match_punct(p, ";");
        return n;
    }
    if (match_word(p, "switch")) {
        Node *n = node_new(N_SWITCH);
        expect_punct(p, "(");
        n->a = parse_expression(p);
        expect_punct(p, ")");
        expect_punct(p, "{");
        int old_switch_no_lex = p->no_lex_decl;
        p->no_lex_decl = 0;
        while (!p->failed && !is_punct(p, "}")) {
            Node *c = node_new(N_CASE);
            if (match_word(p, "case")) {
                c->a = parse_expression(p);
                expect_punct(p, ":");
            } else if (match_word(p, "default")) {
                expect_punct(p, ":");
            } else {
                parse_error(p, "expected case/default in switch at byte %zu", p->cur.pos);
                break;
            }
            while (!p->failed && !is_punct(p, "}") && p->cur.type != TK_EOF &&
                   !is_word(p, "case") && !is_word(p, "default")) {
                Node *st = parse_statement(p);
                if (st) list_push(&c->list, st);
            }
            list_push(&n->list, c);
        }
        p->no_lex_decl = old_switch_no_lex;
        expect_punct(p, "}");
        return n;
    }
    if (match_word(p, "for")) {
        int is_for_await = 0;
        if (match_word(p, "await")) is_for_await = 1;
        expect_punct(p, "(");
        Parser head = *p;
        int is_forin = 0, is_forof = 0;
        int loop_kind = -1;
        char *var_name = NULL;
        Node *for_pat = NULL;
        Node *for_init = NULL;
        Node *for_target = NULL;
        if (match_word(p, "var")) loop_kind = 0;
        else if (let_starts_decl(p)) { lex_next(p); loop_kind = 1; }
        else if (match_word(p, "const")) loop_kind = 2;
        else if (is_word(p, "using")) {
            Parser nx = *p; lex_next(&nx);
            if (!has_line_terminator_between(p->src, p->pos, nx.cur.pos) &&
                nx.cur.type == TK_IDENT && !token_reserved_word(&nx)) {
                Parser nx2 = nx; lex_next(&nx2);
                if (is_word(&nx2, "in") || is_word(&nx2, "of")) { lex_next(p); loop_kind = 3; }
            }
        } else if (is_word(p, "await")) {
            Parser nx = *p; lex_next(&nx);
            if (!has_line_terminator_between(p->src, p->pos, nx.cur.pos) && is_word(&nx, "using")) {
                Parser nx2 = nx; lex_next(&nx2);
                if (!has_line_terminator_between(p->src, nx.cur.pos, nx2.cur.pos) &&
                    nx2.cur.type == TK_IDENT && !token_reserved_word(&nx2)) {
                    Parser nx3 = nx2; lex_next(&nx3);
                    if (is_word(&nx3, "in") || is_word(&nx3, "of")) { lex_next(p); lex_next(p); loop_kind = 4; }
                }
            }
        }
        if (loop_kind >= 0) {
            if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
                char *nm = p->cur.str;
                lex_next(p);
                if (is_word(p, "in")) { is_forin = 1; var_name = nm; lex_next(p); }
                else if (is_word(p, "of")) { is_forof = 1; var_name = nm; lex_next(p); }
                else if (loop_kind == 0 && is_punct(p, "=")) {
                    /* Annex B: for (var BindingIdentifier Initializer in Expr)
                     * is accepted in sloppy mode; strict validation rejects it. */
                    lex_next(p);
                    int old_no_in = p->no_in; p->no_in = 1;
                    Node *ini = parse_assignment(p);
                    p->no_in = old_no_in;
                    if (!p->failed && is_word(p, "in")) {
                        is_forin = 1; var_name = nm; for_init = ini; lex_next(p);
                    }
                }
            } else if (is_punct(p, "{") || is_punct(p, "[")) {
                Parser psave = *p;
                Node *pat = parse_pattern(p);
                if (is_word(p, "in")) { is_forin = 1; for_pat = pat; lex_next(p); }
                else if (is_word(p, "of")) { is_forof = 1; for_pat = pat; lex_next(p); }
                else *p = psave;
            }
        } else if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
            char *nm = p->cur.str;
            lex_next(p);
            if (is_word(p, "in")) { is_forin = 1; var_name = nm; lex_next(p); }
            else if (is_word(p, "of")) { is_forof = 1; var_name = nm; lex_next(p); }
        } else if (is_punct(p, "{") || is_punct(p, "[")) {
            Parser psave = *p;
            Node *pat = parse_pattern(p);
            if (is_word(p, "in")) { is_forin = 1; for_pat = pat; lex_next(p); }
            else if (is_word(p, "of")) { is_forof = 1; for_pat = pat; lex_next(p); }
            else *p = psave;
        }
        if (loop_kind < 0 && !is_forin && !is_forof) {
            /* Non-declaration for-in/of targets: member expressions and
             * assignment patterns such as for (o.x in obj) / for ([a.b] of xs). */
            *p = head;
            int old_no_in = p->no_in; p->no_in = 1;
            Node *lhs = parse_assignment(p);
            p->no_in = old_no_in;
            if (!p->failed && (is_word(p, "in") || is_word(p, "of"))) {
                int of = is_word(p, "of");
                int valid = (lhs && (lhs->kind == N_ARRAY || lhs->kind == N_OBJECT))
                    ? is_assign_pattern_target(lhs) : is_simple_assign_target(lhs);
                if (!valid)
                    parse_error(p, "invalid for-%s loop target at byte %zu", of ? "of" : "in", p->cur.pos);
                if (of) is_forof = 1; else is_forin = 1;
                for_target = lhs;
                lex_next(p);
            }
        }
        if (is_forin || is_forof) {
            if (is_for_await && !is_forof)
                parse_error(p, "for await loop requires of at byte %zu", p->cur.pos);
            Node *n = node_new(is_forof ? N_FOROF : N_FORIN);
            n->flags = (loop_kind + 1) | (is_for_await ? 8 : 0) | (for_init ? 16 : 0);
            n->str = var_name;
            n->c = for_pat;
            n->d = for_init ? for_init : for_target;
            n->a = parse_expression(p);
            expect_punct(p, ")");
            n->b = parse_substatement(p);
            return n;
        }
        *p = head;
        Node *n = node_new(N_FOR);
        int fkind = -1;
        if (match_word(p, "var")) fkind = 0;
        else if (let_starts_decl(p)) { lex_next(p); fkind = 1; }
        else if (match_word(p, "const")) fkind = 2;
        if (fkind >= 0) n->a = parse_var_decl(p, 0, fkind);
        else if (!is_punct(p, ";"))
            n->a = parse_expression(p);
        expect_punct(p, ";");
        if (!is_punct(p, ";")) n->b = parse_expression(p);
        expect_punct(p, ";");
        if (!is_punct(p, ")")) n->c = parse_expression(p);
        expect_punct(p, ")");
        n->d = parse_substatement(p);
        return n;
    }
    if (match_word(p, "throw")) {
        Node *n = node_new(N_THROW);
        n->a = parse_expression(p);
        match_punct(p, ";");
        return n;
    }
    if (match_word(p, "try")) {
        Node *n = node_new(N_TRY);
        n->a = parse_block(p);
        if (match_word(p, "catch")) {
            n->flags |= 1;
            if (match_punct(p, "(")) {
                if (p->cur.type == TK_IDENT && !token_reserved_word(p)) {
                    n->str = p->cur.str;
                    lex_next(p);
                } else if (is_punct(p, "{") || is_punct(p, "[")) {
                    n->d = parse_pattern(p);
                } else {
                    parse_error(p, "expected catch parameter");
                }
                expect_punct(p, ")");
            }
            n->b = parse_block(p);
        }
        if (match_word(p, "finally")) {
            n->flags |= 2;
            n->c = parse_block(p);
        }
        if (!(n->flags & 3)) parse_error(p, "try requires catch or finally");
        return n;
    }
    if (match_word(p, "return")) {
        if (p->func_depth == 0)
            parse_error(p, "illegal return statement at top level at byte %zu", p->cur.pos);
        else if (p->static_block_depth > 0 && p->func_depth == p->static_block_base)
            parse_error(p, "illegal return statement in class static block at byte %zu", p->cur.pos);
        Node *n = node_new(N_RETURN);
        if (!is_punct(p, ";") && !is_punct(p, "}") && p->cur.type != TK_EOF)
            n->a = parse_expression(p);
        match_punct(p, ";");
        return n;
    }
    if (match_word(p, "break")) {
        Node *n = node_new(N_BREAK);
        if (p->cur.type == TK_IDENT) {
            if (token_reserved_word(p)) parse_error(p, "reserved word cannot be a label");
            n->str = p->cur.str; lex_next(p);
        }
        match_punct(p, ";");
        return n;
    }
    if (match_word(p, "continue")) {
        Node *n = node_new(N_CONTINUE);
        if (p->cur.type == TK_IDENT) {
            if (token_reserved_word(p)) parse_error(p, "reserved word cannot be a label");
            n->str = p->cur.str; lex_next(p);
        }
        match_punct(p, ";");
        return n;
    }
    int directive_candidate = (p->cur.type == TK_STR);
    int directive_plain = (p->cur.type == TK_STR && p->cur.plain);
    Node *n = node_new(N_EXPRSTMT);
    n->a = parse_expression(p);
    if (directive_candidate && n->a && n->a->kind == N_STR && !(n->a->flags & 128)) {
        n->flags |= 1;
        if (directive_plain) n->flags |= 2;
    }
    if (!match_punct(p, ";") && !p->failed && !asi_terminator_ok(p))
        parse_error(p, "missing semicolon after expression at byte %zu", p->cur.pos);
    return n;
}


static int strict_reserved_binding_name(const char *s) {
    return s && (!strcmp(s, "eval") || !strcmp(s, "arguments") || is_strict_reserved_word_str(s));
}
static int reserved_in_context(const char *s, int strict, int in_gen, int in_async) {
    if (!s) return 0;
    if (strict && strict_reserved_binding_name(s)) return 1;
    if (in_gen && !strcmp(s, "yield")) return 1;
    if (in_async && !strcmp(s, "await")) return 1;
    return 0;
}
static int strict_reference_reserved(const char *s, int strict, int in_gen, int in_async) {
    if (!s) return 0;
    if (strict && is_strict_reserved_word_str(s)) return 1;
    if (in_gen && !strcmp(s, "yield")) return 1;
    if (in_async && !strcmp(s, "await")) return 1;
    return 0;
}
static void strict_check_pattern(Node *pat, Parser *p, int strict, int in_gen, int in_async) {
    if (!pat || p->failed) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (reserved_in_context(pat->str, strict, in_gen, in_async))
            parse_error(p, "invalid identifier '%s' in this context", pat->str ? pat->str : "");
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len && !p->failed; i++) {
            Node *pr = pat->list.items[i];
            if (pr && pr->kind == N_PROP) strict_check_pattern(pr->a, p, strict, in_gen, in_async);
        }
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len && !p->failed; i++) {
            Node *el = pat->list.items[i];
            if (el) strict_check_pattern(el, p, strict, in_gen, in_async);
        }
        return;
    }
    if (pat->kind == N_ARRAY || pat->kind == N_OBJECT) {
        for (int i = 0; i < pat->list.len && !p->failed; i++) {
            Node *el = pat->list.items[i];
            if (!el) continue;
            if (el->kind == N_PROP) strict_check_pattern(el->a, p, strict, in_gen, in_async);
            else if (el->kind == N_SPREAD || el->kind == N_ASSIGN) strict_check_pattern(el->a, p, strict, in_gen, in_async);
            else strict_check_pattern(el, p, strict, in_gen, in_async);
        }
        return;
    }
    if (pat->kind == N_ASSIGN || pat->kind == N_SPREAD) strict_check_pattern(pat->a, p, strict, in_gen, in_async);
    if (pat->kind == N_PROP) strict_check_pattern(pat->a, p, strict, in_gen, in_async);
}
static void validate_strict_ast(Node *n, int strict, int in_gen, int in_async, Parser *p) {
    if (!n || p->failed) return;
    if (n->kind == N_CLASS) strict = 1;
    if (strict && (n->flags & 64) &&
        (n->kind == N_NUM || n->kind == N_BIGINT || n->kind == N_STR || n->kind == N_PROP)) {
        if (n->kind == N_NUM || n->kind == N_BIGINT)
            parse_error(p, "Legacy octal literals are not allowed in strict mode");
        else if (n->kind == N_STR)
            parse_error(p, "Octal escape sequences are not allowed in strict mode");
        else
            parse_error(p, "Octal literals and escape sequences are not allowed in strict mode");
    }
    if (n->kind == N_FUNC) {
        if (strict && (n->flags & 128) && (n->flags & 2))
            parse_error(p, "function declaration cannot appear in single-statement context in strict mode");
        int arrow = (n->flags & 4) != 0;
        int s2 = strict || ((n->flags & 32) != 0);
        int child_gen = arrow ? in_gen : ((n->flags & 16) != 0);
        int child_async = arrow ? (in_async || ((n->flags & 8) != 0)) : ((n->flags & 8) != 0);
        if (!(n->flags & 64) && n->str) {
            if (s2 && strict_reserved_binding_name(n->str))
                parse_error(p, "invalid function name '%s' in strict mode", n->str);
            else if ((n->flags & 2) && ((in_gen && !strcmp(n->str, "yield")) || (in_async && !strcmp(n->str, "await"))))
                parse_error(p, "invalid function name '%s' in this context", n->str);
        }
        int nparams = n->list.len;
        for (int i = 0; i < nparams; i++) {
            Node *pi = n->list.items[i];
            if (!pi) continue;
            strict_check_pattern(pi, p, s2, child_gen, child_async);
            if (s2 && pi->kind == N_IDENT && pi->str) {
                for (int j = 0; j < i; j++) {
                    Node *pj = n->list.items[j];
                    if (pj && pj->kind == N_IDENT && pj->str && !strcmp(pi->str, pj->str))
                        parse_error(p, "duplicate parameter name '%s' in strict mode", pi->str);
                }
            }
            validate_strict_ast(pi ? pi->a : NULL, s2, child_gen, child_async, p);
        }
        validate_strict_ast(n->a, s2, child_gen, child_async, p);
        return;
    }
    if (n->kind == N_IDENT && n->str && strict_reference_reserved(n->str, strict, in_gen, in_async))
        parse_error(p, "invalid identifier '%s' in this context", n->str);
    if (strict && n->kind == N_FORIN && (n->flags & 16))
        parse_error(p, "for-in loop variable declaration may not have an initializer in strict mode");
    if (strict || in_gen || in_async) {
        if (n->kind == N_VAR) {
            for (int i = 0; i < n->list.len && !p->failed; i++) {
                Node *d = n->list.items[i];
                if (!d) continue;
                if (reserved_in_context(d->str, strict, in_gen, in_async))
                    parse_error(p, "invalid binding name '%s' in this context", d->str ? d->str : "");
                if (d->b) strict_check_pattern(d->b, p, strict, in_gen, in_async);
            }
        } else if (n->kind == N_TRY) {
            if (n->str && reserved_in_context(n->str, strict, in_gen, in_async))
                parse_error(p, "invalid catch binding name '%s' in this context", n->str);
            if (n->d) strict_check_pattern(n->d, p, strict, in_gen, in_async);
        } else if (n->kind == N_CLASS && n->str && reserved_in_context(n->str, strict, in_gen, in_async)) {
            parse_error(p, "invalid class name '%s' in this context", n->str);
        } else if (n->kind == N_ASSIGN || n->kind == N_UPDATE) {
            strict_check_pattern(n->a, p, strict, in_gen, in_async);
        } else if (n->kind == N_FORIN || n->kind == N_FOROF) {
            if (n->str && reserved_in_context(n->str, strict, in_gen, in_async))
                parse_error(p, "invalid loop target '%s' in this context", n->str);
            if (n->c) strict_check_pattern(n->c, p, strict, in_gen, in_async);
        } else if ((n->kind == N_LABEL || n->kind == N_BREAK || n->kind == N_CONTINUE) && n->str &&
                   strict_reference_reserved(n->str, strict, in_gen, in_async)) {
            parse_error(p, "invalid label '%s' in this context", n->str);
        } else if ((n->kind == N_WHILE || n->kind == N_FOR || n->kind == N_DOWHILE ||
                    n->kind == N_FORIN || n->kind == N_FOROF) && n->label &&
                   strict_reference_reserved(n->label, strict, in_gen, in_async)) {
            parse_error(p, "invalid label '%s' in this context", n->label);
        } else if ((n->kind == N_WHILE || n->kind == N_FOR || n->kind == N_DOWHILE ||
                    n->kind == N_FORIN || n->kind == N_FOROF)) {
            for (int li = 0; li < n->label_list.len && !p->failed; li++) {
                Node *lx = n->label_list.items[li];
                if (lx && lx->str && strict_reference_reserved(lx->str, strict, in_gen, in_async))
                    parse_error(p, "invalid label '%s' in this context", lx->str);
            }
        } else if (strict && n->kind == N_UNARY && n->op == OP_DELETE && n->a && n->a->kind == N_IDENT) {
            parse_error(p, "delete of unqualified identifier in strict mode");
        } else if (strict && n->kind == N_WITH) {
            parse_error(p, "Strict mode code may not include a with statement");
        }
    }
    if (n->a) validate_strict_ast(n->a, strict, in_gen, in_async, p);
    if (n->b) validate_strict_ast(n->b, strict, in_gen, in_async, p);
    if (n->c) validate_strict_ast(n->c, strict, in_gen, in_async, p);
    if (n->d) validate_strict_ast(n->d, strict, in_gen, in_async, p);
    for (int i = 0; i < n->list.len && !p->failed; i++)
        validate_strict_ast(n->list.items[i], strict, in_gen, in_async, p);
}


/* CoverInitializedName ({a = expr}) is only valid when the containing object
 * literal is converted to an assignment pattern.  parse_object marks such
 * properties with flag 32; this pass rejects them in ordinary expressions. */
static void validate_cover_init_ast(Node *n, int in_pattern, Parser *p) {
    if (!n || p->failed) return;
    if (n->kind == N_PAT_OBJ) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *prop = n->list.items[i];
            if (!prop) continue;
            if (prop->flags & 16) validate_cover_init_ast(prop->b, 0, p);
            if (prop->a) {
                validate_cover_init_ast(prop->a, 1, p);
                if (prop->a->a) validate_cover_init_ast(prop->a->a, 0, p);
            }
        }
        return;
    }
    if (n->kind == N_PAT_ARR) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *el = n->list.items[i];
            if (!el) continue;
            validate_cover_init_ast(el, 1, p);
            if (el->a) validate_cover_init_ast(el->a, 0, p);
        }
        return;
    }
    if (n->kind == N_PAT_ID) {
        if (n->a) validate_cover_init_ast(n->a, 0, p);
        return;
    }
    if (n->kind == N_OBJECT) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *prop = n->list.items[i];
            if (!prop) continue;
            if ((prop->flags & 32) && !in_pattern) {
                parse_error(p, "Invalid shorthand property initializer at byte %zu", p->cur.pos);
                return;
            }
            if (prop->flags & 16) validate_cover_init_ast(prop->b, 0, p);
            if (!prop->a) continue;
            if (in_pattern) {
                if (prop->a->kind == N_ASSIGN && prop->a->op == OP_NONE) {
                    validate_cover_init_ast(prop->a->a, 1, p);
                    validate_cover_init_ast(prop->a->b, 0, p);
                } else {
                    validate_cover_init_ast(prop->a, 1, p);
                }
            } else {
                validate_cover_init_ast(prop->a, 0, p);
            }
        }
        return;
    }
    if (n->kind == N_ARRAY) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *el = n->list.items[i];
            if (!el) continue;
            if (in_pattern) {
                if (el->kind == N_ASSIGN && el->op == OP_NONE) {
                    validate_cover_init_ast(el->a, 1, p);
                    validate_cover_init_ast(el->b, 0, p);
                } else {
                    validate_cover_init_ast(el, 1, p);
                }
            } else {
                validate_cover_init_ast(el, 0, p);
            }
        }
        return;
    }
    if (n->kind == N_SPREAD) {
        validate_cover_init_ast(n->a, in_pattern, p);
        return;
    }
    if (n->kind == N_ASSIGN) {
        validate_cover_init_ast(n->a, n->op == OP_NONE, p);
        validate_cover_init_ast(n->b, 0, p);
        return;
    }
    if (n->kind == N_FORIN || n->kind == N_FOROF) {
        int kind = n->flags & 7;
        int annexb_init = (n->kind == N_FORIN) && (n->flags & 16) && n->d;
        if (n->a) validate_cover_init_ast(n->a, 0, p);
        if (n->b) validate_cover_init_ast(n->b, 0, p);
        if (n->c) validate_cover_init_ast(n->c, 1, p);
        if (n->d) {
            /* non-declaration loop target (kind 0, no c/str) is a pattern */
            int target_ctx = kind == 0 && !annexb_init && !n->c && !n->str;
            validate_cover_init_ast(n->d, target_ctx, p);
        }
        for (int i = 0; i < n->label_list.len && !p->failed; i++)
            validate_cover_init_ast(n->label_list.items[i], 0, p);
        return;
    }
    if (n->kind == N_FUNC) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *param = n->list.items[i];
            validate_cover_init_ast(param, 1, p);
            if (param && param->a) validate_cover_init_ast(param->a, 0, p);
        }
        validate_cover_init_ast(n->a, 0, p);
        return;
    }
    if (n->kind == N_VAR) {
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *d = n->list.items[i];
            if (!d) continue;
            validate_cover_init_ast(d->a, 0, p);
            validate_cover_init_ast(d->b, 1, p);
        }
        return;
    }
    if (n->kind == N_TRY) {
        if (n->d) validate_cover_init_ast(n->d, 1, p);
        validate_cover_init_ast(n->a, 0, p);
        validate_cover_init_ast(n->b, 0, p);
        validate_cover_init_ast(n->c, 0, p);
        return;
    }
    if (n->kind == N_CLASS) {
        if (n->a) validate_cover_init_ast(n->a, 0, p);
        for (int i = 0; i < n->list.len && !p->failed; i++) {
            Node *prop = n->list.items[i];
            if (!prop) continue;
            if (prop->flags & 128) validate_cover_init_ast(prop->b, 0, p);
            validate_cover_init_ast(prop->a, 0, p);
        }
        return;
    }
    if (n->a) validate_cover_init_ast(n->a, 0, p);
    if (n->b) validate_cover_init_ast(n->b, 0, p);
    if (n->c) validate_cover_init_ast(n->c, 0, p);
    if (n->d) validate_cover_init_ast(n->d, 0, p);
    for (int i = 0; i < n->list.len && !p->failed; i++)
        validate_cover_init_ast(n->list.items[i], 0, p);
}

/* ---- Early binding-scope checks (duplicate lexical/var declarations) ---- */
typedef struct ScopeNameSet {
    char **items;
    int len, cap;
} ScopeNameSet;

static int scope_names_has(ScopeNameSet *s, const char *name) {
    if (!s || !name) return 0;
    for (int i = 0; i < s->len; i++)
        if (s->items[i] && !strcmp(s->items[i], name)) return 1;
    return 0;
}
static void scope_names_push(ScopeNameSet *s, const char *name) {
    if (!s || !name) return;
    if (s->len == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 8;
        s->items = xrealloc(s->items, sizeof(char *) * (size_t)s->cap);
    }
    s->items[s->len++] = xstrdup(name);
}
static void scope_names_add_unique(ScopeNameSet *s, const char *name) {
    if (!name || scope_names_has(s, name)) return;
    scope_names_push(s, name);
}
static void scope_names_free(ScopeNameSet *s) {
    if (!s) return;
    for (int i = 0; i < s->len; i++) free(s->items[i]);
    free(s->items);
    s->items = NULL; s->len = s->cap = 0;
}
static void scope_add_lex_name(ScopeNameSet *lex, const char *name, Parser *p) {
    if (!name || p->failed) return;
    if (scope_names_has(lex, name)) {
        parse_error(p, "Identifier '%s' has already been declared", name);
        return;
    }
    scope_names_push(lex, name);
}
static void collect_pattern_lex_names(Node *pat, ScopeNameSet *lex, Parser *p) {
    if (!pat || p->failed) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) scope_add_lex_name(lex, pat->str, p);
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) scope_add_lex_name(lex, pat->str, p);
        if (pat->b) collect_pattern_lex_names(pat->b, lex, p);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len && !p->failed; i++)
            collect_pattern_lex_names(pat->list.items[i], lex, p);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len && !p->failed; i++) {
            Node *pr = pat->list.items[i];
            if (pr) collect_pattern_lex_names(pr->a, lex, p);
        }
        return;
    }
}
static void collect_pattern_var_names(Node *pat, ScopeNameSet *vars) {
    if (!pat) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) scope_names_add_unique(vars, pat->str);
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) scope_names_add_unique(vars, pat->str);
        if (pat->b) collect_pattern_var_names(pat->b, vars);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len; i++)
            collect_pattern_var_names(pat->list.items[i], vars);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len; i++) {
            Node *pr = pat->list.items[i];
            if (pr) collect_pattern_var_names(pr->a, vars);
        }
        return;
    }
}
static void collect_var_stmt_names(Node *st, ScopeNameSet *vars) {
    if (!st) return;
    switch (st->kind) {
    case N_VAR:
        if (st->flags == 0) {
            for (int i = 0; i < st->list.len; i++) {
                Node *d = st->list.items[i];
                if (!d) continue;
                if (d->b) collect_pattern_var_names(d->b, vars);
                else if (d->str) scope_names_add_unique(vars, d->str);
            }
        }
        return;
    case N_BLOCK:
        for (int i = 0; i < st->list.len; i++) collect_var_stmt_names(st->list.items[i], vars);
        return;
    case N_IF:
        collect_var_stmt_names(st->b, vars);
        collect_var_stmt_names(st->c, vars);
        return;
    case N_WHILE:
        collect_var_stmt_names(st->b, vars);
        return;
    case N_DOWHILE:
        collect_var_stmt_names(st->a, vars);
        return;
    case N_FOR:
        if (st->a && st->a->kind == N_VAR) collect_var_stmt_names(st->a, vars);
        collect_var_stmt_names(st->d, vars);
        return;
    case N_FORIN:
    case N_FOROF:
        if ((st->flags & 7) == 1) {
            if (st->str) scope_names_add_unique(vars, st->str);
            else if (st->c) collect_pattern_var_names(st->c, vars);
        }
        collect_var_stmt_names(st->b, vars);
        return;
    case N_SWITCH:
        for (int i = 0; i < st->list.len; i++) {
            Node *c = st->list.items[i];
            if (!c) continue;
            for (int j = 0; j < c->list.len; j++) collect_var_stmt_names(c->list.items[j], vars);
        }
        return;
    case N_TRY:
        collect_var_stmt_names(st->a, vars);
        collect_var_stmt_names(st->b, vars);
        collect_var_stmt_names(st->c, vars);
        return;
    case N_WITH:
        collect_var_stmt_names(st->b, vars);
        return;
    case N_LABEL:
        collect_var_stmt_names(st->a, vars);
        return;
    default:
        return; /* do not cross function/class bodies */
    }
}
static void validate_var_decl_scope(Node *n, Parser *p, ScopeNameSet *lex) {
    if (!n || n->kind != N_VAR || p->failed) return;
    if (n->flags != 1 && n->flags != 2) return;
    for (int i = 0; i < n->list.len && !p->failed; i++) {
        Node *d = n->list.items[i];
        if (!d) continue;
        if (n->flags == 2 && !d->a) {
            parse_error(p, "missing initializer in const declaration");
            return;
        }
        if (d->b) collect_pattern_lex_names(d->b, lex, p);
        else if (d->str) scope_add_lex_name(lex, d->str, p);
    }
}
static void validate_block_like_scope(NodeList *list, Parser *p, int is_var_scope, ScopeNameSet *forbid_lex) {
    if (!list || p->failed) return;
    ScopeNameSet lex; memset(&lex, 0, sizeof(lex));
    ScopeNameSet vars; memset(&vars, 0, sizeof(vars));
    for (int i = 0; i < list->len && !p->failed; i++) {
        Node *st = list->items[i];
        if (!st) continue;
        if (st->kind == N_VAR && (st->flags == 1 || st->flags == 2)) {
            validate_var_decl_scope(st, p, &lex);
        } else if (st->kind == N_CLASS && (st->flags & 1) && st->str) {
            scope_add_lex_name(&lex, st->str, p);
        } else if (st->kind == N_FUNC && st->str) {
            if (is_var_scope) scope_names_add_unique(&vars, st->str);
            else scope_add_lex_name(&lex, st->str, p);
        }
    }
    for (int i = 0; i < list->len; i++) collect_var_stmt_names(list->items[i], &vars);
    for (int i = 0; i < lex.len && !p->failed; i++) {
        if (scope_names_has(&vars, lex.items[i]))
            parse_error(p, "Identifier '%s' has already been declared", lex.items[i]);
        else if (forbid_lex && scope_names_has(forbid_lex, lex.items[i]))
            parse_error(p, "Identifier '%s' has already been declared", lex.items[i]);
    }
    scope_names_free(&lex);
    scope_names_free(&vars);
}
static void collect_param_bound_names_checked(Node *pat, ScopeNameSet *seen, Parser *p) {
    if (!pat || p->failed) return;
    if (pat->kind == N_IDENT || pat->kind == N_PAT_ID) {
        if (pat->str) {
            if (scope_names_has(seen, pat->str))
                parse_error(p, "Duplicate parameter name '%s' not allowed in this context", pat->str);
            else scope_names_push(seen, pat->str);
        }
        return;
    }
    if (pat->kind == N_DECL) {
        if (pat->str) {
            if (scope_names_has(seen, pat->str))
                parse_error(p, "Duplicate parameter name '%s' not allowed in this context", pat->str);
            else scope_names_push(seen, pat->str);
        }
        if (pat->b) collect_param_bound_names_checked(pat->b, seen, p);
        return;
    }
    if (pat->kind == N_PAT_ARR) {
        for (int i = 0; i < pat->list.len && !p->failed; i++)
            collect_param_bound_names_checked(pat->list.items[i], seen, p);
        return;
    }
    if (pat->kind == N_PAT_OBJ) {
        for (int i = 0; i < pat->list.len && !p->failed; i++) {
            Node *pr = pat->list.items[i];
            if (pr) collect_param_bound_names_checked(pr->a, seen, p);
        }
    }
}
static void validate_binding_scopes_ast(Node *n, Parser *p, int strict);
static void validate_binding_scope_children(Node *n, Parser *p, int strict) {
    if (!n || p->failed) return;
    if (n->a) validate_binding_scopes_ast(n->a, p, strict);
    if (n->b) validate_binding_scopes_ast(n->b, p, strict);
    if (n->c) validate_binding_scopes_ast(n->c, p, strict);
    if (n->d) validate_binding_scopes_ast(n->d, p, strict);
    for (int i = 0; i < n->list.len && !p->failed; i++)
        validate_binding_scopes_ast(n->list.items[i], p, strict);
}
static void validate_binding_scopes_ast(Node *n, Parser *p, int strict) {
    if (!n || p->failed) return;
    int s = strict || ((n->flags & 32) != 0);
    if (n->kind == N_CLASS) s = 1;
    switch (n->kind) {
    case N_PROGRAM:
        validate_block_like_scope(&n->list, p, 1, NULL);
        break;
    case N_FUNC: {
        int simple_params = 1;
        for (int i = 0; i < n->list.len; i++) {
            Node *param = n->list.items[i];
            if (!param || param->kind != N_IDENT || (param->flags & 1) || param->a) { simple_params = 0; break; }
        }
        int unique_params = s || (n->flags & (4 | 64)) || !simple_params;
        if (unique_params) {
            ScopeNameSet seen; memset(&seen, 0, sizeof(seen));
            for (int i = 0; i < n->list.len && !p->failed; i++)
                collect_param_bound_names_checked(n->list.items[i], &seen, p);
            scope_names_free(&seen);
            if (p->failed) return;
        }
        ScopeNameSet params; memset(&params, 0, sizeof(params));
        for (int i = 0; i < n->list.len; i++) {
            Node *param = n->list.items[i];
            if (param) collect_pattern_var_names(param, &params);
        }
        if (n->a && n->a->kind == N_BLOCK) {
            validate_block_like_scope(&n->a->list, p, 1, &params);
            /* Function body top-level is a var scope, not an ordinary nested block. */
            for (int i = 0; i < n->list.len && !p->failed; i++)
                validate_binding_scopes_ast(n->list.items[i], p, s);
            for (int i = 0; i < n->a->list.len && !p->failed; i++)
                validate_binding_scopes_ast(n->a->list.items[i], p, s);
            scope_names_free(&params);
            return;
        }
        scope_names_free(&params);
        break;
    }
    case N_BLOCK:
        validate_block_like_scope(&n->list, p, 0, NULL);
        if (!s && !p->failed) {
            for (int i = 0; i < n->list.len; i++) {
                Node *st = n->list.items[i];
                if (st && st->kind == N_FUNC && (st->flags & 2) && !(st->flags & (8 | 16)))
                    st->flags |= 256;
            }
        }
        break;
    case N_SWITCH: {
        NodeList all; memset(&all, 0, sizeof(all));
        for (int i = 0; i < n->list.len; i++) {
            Node *c = n->list.items[i];
            if (!c) continue;
            for (int j = 0; j < c->list.len; j++) list_push(&all, c->list.items[j]);
        }
        validate_block_like_scope(&all, p, 0, NULL);
        if (!s && !p->failed) {
            for (int i = 0; i < n->list.len; i++) {
                Node *c = n->list.items[i];
                if (!c) continue;
                for (int j = 0; j < c->list.len; j++) {
                    Node *st = c->list.items[j];
                    if (st && st->kind == N_FUNC && (st->flags & 2) && !(st->flags & (8 | 16)))
                        st->flags |= 256;
                }
            }
        }
        free(all.items);
        break;
    }
    case N_TRY:
        if ((n->flags & 1) && (n->str || n->d) && n->b && n->b->kind == N_BLOCK) {
            ScopeNameSet extra; memset(&extra, 0, sizeof(extra));
            if (n->str) scope_names_push(&extra, n->str);
            if (n->d) {
                collect_pattern_lex_names(n->d, &extra, p);
                ScopeNameSet vars; memset(&vars, 0, sizeof(vars));
                collect_var_stmt_names(n->b, &vars);
                for (int i = 0; i < extra.len && !p->failed; i++)
                    if (scope_names_has(&vars, extra.items[i]))
                        parse_error(p, "Identifier '%s' has already been declared", extra.items[i]);
                scope_names_free(&vars);
            }
            validate_block_like_scope(&n->b->list, p, 0, &extra);
            scope_names_free(&extra);
        }
        break;
    case N_VAR: {
        ScopeNameSet tmp; memset(&tmp, 0, sizeof(tmp));
        validate_var_decl_scope(n, p, &tmp);
        scope_names_free(&tmp);
        break;
    }
    case N_FOR:
        if (n->a && n->a->kind == N_VAR && (n->a->flags == 1 || n->a->flags == 2)) {
            ScopeNameSet lex; memset(&lex, 0, sizeof(lex));
            validate_var_decl_scope(n->a, p, &lex);
            ScopeNameSet bodyvars; memset(&bodyvars, 0, sizeof(bodyvars));
            collect_var_stmt_names(n->d, &bodyvars);
            for (int i = 0; i < lex.len && !p->failed; i++)
                if (scope_names_has(&bodyvars, lex.items[i]))
                    parse_error(p, "Identifier '%s' has already been declared", lex.items[i]);
            scope_names_free(&lex); scope_names_free(&bodyvars);
        }
        break;
    case N_FORIN:
    case N_FOROF:
        if ((n->flags & 7) == 2 || (n->flags & 7) == 3) {
            ScopeNameSet lex; memset(&lex, 0, sizeof(lex));
            if (n->str) scope_add_lex_name(&lex, n->str, p);
            else if (n->c) collect_pattern_lex_names(n->c, &lex, p);
            ScopeNameSet bodyvars; memset(&bodyvars, 0, sizeof(bodyvars));
            collect_var_stmt_names(n->b, &bodyvars);
            for (int i = 0; i < lex.len && !p->failed; i++)
                if (scope_names_has(&bodyvars, lex.items[i]))
                    parse_error(p, "Identifier '%s' has already been declared", lex.items[i]);
            scope_names_free(&lex); scope_names_free(&bodyvars);
        }
        break;
    default:
        break;
    }
    validate_binding_scope_children(n, p, s);
}

typedef struct CfLabel {
    const char *name;
    int iteration;
    struct CfLabel *prev;
} CfLabel;

static CfLabel *cf_push_label(CfLabel *labels, const char *name, int iteration, Parser *p) {
    if (name) {
        for (CfLabel *f = labels; f; f = f->prev) {
            if (f->name && !strcmp(f->name, name)) {
                parse_error(p, "Label '%s' has already been declared", name);
                break;
            }
        }
    }
    CfLabel *fr = xmalloc(sizeof(*fr));
    fr->name = name;
    fr->iteration = iteration;
    fr->prev = labels;
    return fr;
}
static void cf_pop_labels(CfLabel *cur, CfLabel *base) {
    while (cur != base) {
        CfLabel *prev = cur->prev;
        free(cur);
        cur = prev;
    }
}
static int cf_label_is_iteration(CfLabel *labels, const char *name) {
    for (CfLabel *f = labels; f; f = f->prev)
        if (f->name && !strcmp(f->name, name)) return f->iteration ? 2 : 1;
    return 0;
}
static CfLabel *cf_loop_push_labels(Node *n, CfLabel *labels, Parser *p) {
    CfLabel *cur = labels;
    if (n->label) cur = cf_push_label(cur, n->label, 1, p);
    for (int i = 0; i < n->label_list.len && !p->failed; i++) {
        Node *lx = n->label_list.items[i];
        if (lx && lx->str) cur = cf_push_label(cur, lx->str, 1, p);
    }
    return cur;
}
static void validate_control_flow_ast(Node *n, int loop, int sw, CfLabel *labels, Parser *p) {
    if (!n || p->failed) return;
    if (n->kind == N_FUNC) {
        for (int i = 0; i < n->list.len && !p->failed; i++)
            validate_control_flow_ast(n->list.items[i], 0, 0, NULL, p);
        validate_control_flow_ast(n->a, 0, 0, NULL, p);
        return;
    }
    if (n->kind == N_CLASS) {
        if (n->a) validate_control_flow_ast(n->a, 0, 0, NULL, p);
        if (n->b) validate_control_flow_ast(n->b, 0, 0, NULL, p);
        if (n->c) validate_control_flow_ast(n->c, 0, 0, NULL, p);
        if (n->d) validate_control_flow_ast(n->d, 0, 0, NULL, p);
        for (int i = 0; i < n->list.len && !p->failed; i++)
            validate_control_flow_ast(n->list.items[i], 0, 0, NULL, p);
        return;
    }
    if (n->kind == N_BREAK) {
        if (n->str) {
            if (!cf_label_is_iteration(labels, n->str))
                parse_error(p, "Undefined label '%s'", n->str);
        } else if (loop == 0 && sw == 0) {
            parse_error(p, "Illegal break statement");
        }
        return;
    }
    if (n->kind == N_CONTINUE) {
        if (n->str) {
            int kind = cf_label_is_iteration(labels, n->str);
            if (kind == 0) parse_error(p, "Undefined label '%s'", n->str);
            else if (kind == 1) parse_error(p, "Illegal continue statement: '%s' does not denote an iteration statement", n->str);
        } else if (loop == 0) {
            parse_error(p, "Illegal continue statement");
        }
        return;
    }
    if (n->kind == N_LABEL) {
        CfLabel *fr = cf_push_label(labels, n->str, 0, p);
        validate_control_flow_ast(n->a, loop, sw, fr, p);
        cf_pop_labels(fr, labels);
        return;
    }
    if (n->kind == N_WHILE || n->kind == N_FOR || n->kind == N_DOWHILE || n->kind == N_FORIN || n->kind == N_FOROF) {
        CfLabel *cur = cf_loop_push_labels(n, labels, p);
        if (n->a) validate_control_flow_ast(n->a, loop + 1, sw, cur, p);
        if (n->b) validate_control_flow_ast(n->b, loop + 1, sw, cur, p);
        if (n->c) validate_control_flow_ast(n->c, loop + 1, sw, cur, p);
        if (n->d) validate_control_flow_ast(n->d, loop + 1, sw, cur, p);
        for (int i = 0; i < n->list.len && !p->failed; i++)
            validate_control_flow_ast(n->list.items[i], loop + 1, sw, cur, p);
        cf_pop_labels(cur, labels);
        return;
    }
    int sw2 = sw + (n->kind == N_SWITCH ? 1 : 0);
    if (n->a) validate_control_flow_ast(n->a, loop, sw2, labels, p);
    if (n->b) validate_control_flow_ast(n->b, loop, sw2, labels, p);
    if (n->c) validate_control_flow_ast(n->c, loop, sw2, labels, p);
    if (n->d) validate_control_flow_ast(n->d, loop, sw2, labels, p);
    for (int i = 0; i < n->list.len && !p->failed; i++)
        validate_control_flow_ast(n->list.items[i], loop, sw2, labels, p);
}

static Node *parse_program(Parser *p) {
    Node *prog = node_new(N_PROGRAM);
    p->allow_top_await = 1;
    lex_next(p);
    while (!p->failed && p->cur.type != TK_EOF) {
        Node *st = parse_statement(p);
        if (st) list_push(&prog->list, st);
    }
    mark_strict_directive(&prog->list, prog);
    if (p->is_module) prog->flags |= 32;
    if (!p->failed) validate_strict_ast(prog, (prog->flags & 32) != 0, 0, 0, p);
    if (!p->failed) validate_cover_init_ast(prog, 0, p);
    if (!p->failed) validate_binding_scopes_ast(prog, p, (prog->flags & 32) != 0);
    if (!p->failed) validate_control_flow_ast(prog, 0, 0, NULL, p);
    return prog;
}

static Node *parse_eval_program(Parser *p, int strict_caller) {
    Node *prog = parse_program(p);
    if (!p->failed && strict_caller) {
        prog->flags |= 32;
        validate_strict_ast(prog, 1, 0, 0, p);
        if (!p->failed) validate_binding_scopes_ast(prog, p, 1);
    }
    return prog;
}

/* ============================ Runtime ============================ */
