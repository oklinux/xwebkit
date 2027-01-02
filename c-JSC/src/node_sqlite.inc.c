/* c-JSC Node sqlite compatibility module (pure C99, no external libs).
 * Provides DatabaseSync / StatementSync with an in-memory SQL engine and a
 * small on-disk persistence format for file-backed databases. */
#include <strings.h>
#include <stddef.h>
struct SqStmt;
static void sq_stmt_free(struct SqStmt *s);
static void *sq_calloc(size_t n, size_t sz) { void *p = xmalloc(n ? n * sz : 1); memset(p, 0, n ? n * sz : 1); return p; }

enum { SQ_NULL = 0, SQ_INT = 1, SQ_REAL = 2, SQ_TEXT = 3, SQ_BLOB = 4 };
typedef struct {
    int t;
    long long i;
    double r;
    char *s;
    unsigned char *b;
    int len;
} SqVal;

static void sqval_free(SqVal *v) {
    if (!v) return;
    if (v->t == SQ_TEXT) { free(v->s); v->s = NULL; }
    else if (v->t == SQ_BLOB) { free(v->b); v->b = NULL; }
    v->t = SQ_NULL; v->len = 0;
}
static void sqval_copy(SqVal *dst, const SqVal *src) {
    memset(dst, 0, sizeof(*dst));
    dst->t = src->t; dst->i = src->i; dst->r = src->r; dst->len = src->len;
    if (src->t == SQ_TEXT && src->s) {
        dst->s = (char *)malloc((size_t)src->len + 1);
        memcpy(dst->s, src->s, (size_t)src->len); dst->s[src->len] = 0;
    } else if (src->t == SQ_BLOB && src->b) {
        dst->b = (unsigned char *)malloc((size_t)src->len + 1);
        memcpy(dst->b, src->b, (size_t)src->len); dst->b[src->len] = 0;
    }
}
static void sqval_null(SqVal *v) { memset(v, 0, sizeof(*v)); v->t = SQ_NULL; }
static void sqval_int(SqVal *v, long long i) { memset(v, 0, sizeof(*v)); v->t = SQ_INT; v->i = i; v->r = (double)i; }
static void sqval_real(SqVal *v, double r) { memset(v, 0, sizeof(*v)); v->t = SQ_REAL; v->r = r; v->i = (long long)r; }
static void sqval_text(SqVal *v, const char *s, int len) {
    memset(v, 0, sizeof(*v));
    if (!s) s = "";
    if (len < 0) len = (int)strlen(s);
    v->t = SQ_TEXT; v->len = len;
    v->s = (char *)malloc((size_t)len + 1);
    memcpy(v->s, s, (size_t)len); v->s[len] = 0;
    v->i = strtoll(v->s, NULL, 10); v->r = strtod(v->s, NULL);
}
static void sqval_blob(SqVal *v, const unsigned char *b, int len) {
    memset(v, 0, sizeof(*v));
    if (len < 0) len = 0;
    v->t = SQ_BLOB; v->len = len;
    v->b = (unsigned char *)malloc((size_t)len + 1);
    if (len > 0 && b) memcpy(v->b, b, (size_t)len);
    v->b[len] = 0;
}
static double sqval_num(const SqVal *v) {
    switch (v->t) {
        case SQ_NULL: return 0;
        case SQ_INT: return (double)v->i;
        case SQ_REAL: return v->r;
        case SQ_TEXT: return v->s ? strtod(v->s, NULL) : 0;
        case SQ_BLOB: return 0;
    }
    return 0;
}
static long long sqval_i64(const SqVal *v) {
    switch (v->t) {
        case SQ_INT: return v->i;
        case SQ_REAL: return (long long)v->r;
        case SQ_TEXT: return v->s ? strtoll(v->s, NULL, 10) : 0;
        case SQ_BLOB: return 0;
        default: return 0;
    }
}
static int sqval_truth(const SqVal *v) {
    if (v->t == SQ_NULL) return 0;
    if (v->t == SQ_INT) return v->i != 0;
    if (v->t == SQ_REAL) return v->r != 0 && !isnan(v->r);
    if (v->t == SQ_TEXT) {
        if (!v->s || !v->s[0]) return 0;
        const char *q = v->s;
        while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r' || *q == '\f' || *q == '\v') q++;
        const char *st = q;
        if (*q == '+' || *q == '-') q++;
        int dig = 0;
        while (*q >= '0' && *q <= '9') { q++; dig++; }
        if (*q == '.') { q++; while (*q >= '0' && *q <= '9') { q++; dig++; } }
        if (!dig) return 0;
        if (*q == 'e' || *q == 'E') {
            const char *save = q; q++;
            if (*q == '+' || *q == '-') q++;
            int ed = 0; while (*q >= '0' && *q <= '9') { q++; ed++; }
            if (!ed) q = save;
        }
        int n = (int)(q - st);
        char tmp[128];
        if (n >= (int)sizeof(tmp)) n = (int)sizeof(tmp) - 1;
        memcpy(tmp, st, (size_t)n); tmp[n] = 0;
        double d = strtod(tmp, NULL);
        return d != 0 && !isnan(d);
    }
    return 1;
}
/* SQLite-like shortest round-trip REAL to TEXT formatting (with .0 / e notation rules) */
static void sq_real_fmt(double x, char *out, size_t cap) {
    if (isnan(x)) { snprintf(out, cap, "NaN"); return; }
    if (isinf(x)) { snprintf(out, cap, x < 0 ? "-Inf" : "Inf"); return; }
    if (x == 0) { snprintf(out, cap, "0.0"); return; }
    char neg[2]; neg[0] = 0;
    if (x < 0) { neg[0] = '-'; neg[1] = 0; x = -x; }
    char sci[64]; int sig;
    for (sig = 1; sig <= 17; sig++) {
        snprintf(sci, sizeof(sci), "%.*e", sig - 1, x);
        char *ep = NULL; double y = strtod(sci, &ep);
        if (ep && *ep == 0 && y == x) break;
    }
    if (sig > 17) snprintf(sci, sizeof(sci), "%.17e", x);
    char *ep = strchr(sci, 'e');
    if (!ep) ep = strchr(sci, 'E');
    int e10 = ep ? atoi(ep + 1) : 0;
    char digits[32]; int nd = 0;
    for (char *q = sci; *q && *q != 'e' && *q != 'E'; q++) if (*q >= '0' && *q <= '9') digits[nd++] = *q;
    while (nd > 1 && digits[nd - 1] == '0') nd--;
    digits[nd] = 0;
    char *o = out; size_t left = cap;
    if (neg[0] && left > 1) { *o++ = '-'; left--; }
    if (e10 < -4 || e10 > 16) {
        if (left > 1) { *o++ = digits[0]; left--; }
        if (left > 1) { *o++ = '.'; left--; }
        for (int i = 1; i < nd && left > 1; i++) { *o++ = digits[i]; left--; }
        if (nd == 1 && left > 1) { *o++ = '0'; left--; }
        int ae = e10 < 0 ? -e10 : e10;
        snprintf(o, left, "e%c%02d", e10 < 0 ? '-' : '+', ae);
        return;
    }
    if (e10 >= 0) {
        int intlen = e10 + 1;
        if (intlen >= nd) {
            for (int i = 0; i < nd && left > 1; i++) { *o++ = digits[i]; left--; }
            for (int i = nd; i < intlen && left > 1; i++) { *o++ = '0'; left--; }
            if (left > 2) { *o++ = '.'; *o++ = '0'; left -= 2; }
        } else {
            for (int i = 0; i < intlen && left > 1; i++) { *o++ = digits[i]; left--; }
            if (left > 1) { *o++ = '.'; left--; }
            for (int i = intlen; i < nd && left > 1; i++) { *o++ = digits[i]; left--; }
        }
    } else {
        if (left > 2) { *o++ = '0'; *o++ = '.'; left -= 2; }
        for (int i = 0; i < -e10 - 1 && left > 1; i++) { *o++ = '0'; left--; }
        for (int i = 0; i < nd && left > 1; i++) { *o++ = digits[i]; left--; }
    }
    if (left > 0) *o = 0;
}
static int sq_num_text_parse(const char *s, int len, long long *iv, double *dv, int *isint) {
    *iv = 0; *dv = 0; *isint = 0;
    if (!s || len <= 0) return 0;
    int a = 0, b = len;
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r' || s[a] == '\f' || s[a] == '\v')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r' || s[b - 1] == '\f' || s[b - 1] == '\v')) b--;
    if (a >= b) return 0;
    int n = b - a;
    char *tmp = (char *)xmalloc((size_t)n + 1);
    memcpy(tmp, s + a, (size_t)n); tmp[n] = 0;
    int ok = 1, has_digit = 0, has_dot = 0, has_exp = 0, q = 0;
    if (tmp[q] == '+' || tmp[q] == '-') q++;
    while (tmp[q] >= '0' && tmp[q] <= '9') { q++; has_digit = 1; }
    if (tmp[q] == '.') { has_dot = 1; q++; while (tmp[q] >= '0' && tmp[q] <= '9') { q++; has_digit = 1; } }
    if (!has_digit) ok = 0;
    if (ok && (tmp[q] == 'e' || tmp[q] == 'E')) {
        has_exp = 1; q++;
        if (tmp[q] == '+' || tmp[q] == '-') q++;
        int ed = 0; while (tmp[q] >= '0' && tmp[q] <= '9') { q++; ed = 1; }
        if (!ed) ok = 0;
    }
    if (ok && tmp[q] != 0) ok = 0;
    if (ok) {
        if (!has_dot && !has_exp) {
            errno = 0; char *ep = NULL; long long x = strtoll(tmp, &ep, 10);
            if (ep && *ep == 0 && errno != ERANGE) { *iv = x; *dv = (double)x; *isint = 1; ok = 1; }
            else { *dv = strtod(tmp, NULL); *iv = (long long)*dv; }
        } else {
            char *ep = NULL; double d = strtod(tmp, &ep);
            if (!ep || *ep != 0) ok = 0;
            else { *dv = d; *iv = (long long)d; }
        }
    }
    free(tmp);
    return ok;
}
enum { SQ_AFF_NONE = 0, SQ_AFF_BLOB = 1, SQ_AFF_TEXT = 2, SQ_AFF_NUMERIC = 3, SQ_AFF_INTEGER = 4, SQ_AFF_REAL = 5 };
static int sq_type_affinity(const char *ty) {
    if (!ty || !ty[0]) return SQ_AFF_BLOB;
    if (strcasestr(ty, "INT")) return SQ_AFF_INTEGER;
    if (strcasestr(ty, "CHAR") || strcasestr(ty, "CLOB") || strcasestr(ty, "TEXT")) return SQ_AFF_TEXT;
    if (strcasestr(ty, "BLOB")) return SQ_AFF_BLOB;
    if (strcasestr(ty, "REAL") || strcasestr(ty, "FLOA") || strcasestr(ty, "DOUB")) return SQ_AFF_REAL;
    return SQ_AFF_NUMERIC;
}
static void sqval_numeric_aff(SqVal *v, int real_only) {
    if (!v) return;
    if (v->t == SQ_INT) {
        if (real_only) { double d = (double)v->i; sqval_free(v); sqval_real(v, d); }
        return;
    }
    if (v->t == SQ_REAL) {
        if (real_only) return;
        if (isfinite(v->r) && v->r >= -9223372036854775808.0 && v->r < 9223372036854775808.0 && floor(v->r) == v->r) {
            long long x = (long long)v->r; sqval_free(v); sqval_int(v, x);
        }
        return;
    }
    if (v->t == SQ_TEXT && v->s) {
        long long iv; double dv; int isint;
        if (!sq_num_text_parse(v->s, v->len, &iv, &dv, &isint)) return;
        if (real_only) { sqval_free(v); sqval_real(v, dv); return; }
        if (isint) { sqval_free(v); sqval_int(v, iv); return; }
        if (isfinite(dv) && dv >= -9223372036854775808.0 && dv < 9223372036854775808.0 && floor(dv) == dv) { sqval_free(v); sqval_int(v, (long long)dv); }
        else { sqval_free(v); sqval_real(v, dv); }
    }
}
static void sqval_text_aff(SqVal *v) {
    if (!v) return;
    if (v->t == SQ_INT) { char b[64]; snprintf(b, sizeof(b), "%lld", v->i); sqval_free(v); sqval_text(v, b, -1); }
    else if (v->t == SQ_REAL) { char b[64]; sq_real_fmt(v->r, b, sizeof(b)); sqval_free(v); sqval_text(v, b, -1); }
}
static char *sqval_text_dup(const SqVal *v) {
    if (v->t == SQ_TEXT && v->s) {
        char *r = (char *)malloc((size_t)v->len + 1);
        memcpy(r, v->s, (size_t)v->len); r[v->len] = 0; return r;
    }
    if (v->t == SQ_INT) { char b[64]; snprintf(b, sizeof(b), "%lld", v->i); return xstrdup(b); }
    if (v->t == SQ_REAL) { char b[64]; sq_real_fmt(v->r, b, sizeof(b)); return xstrdup(b); }
    if (v->t == SQ_BLOB) return xstrdup("");
    return xstrdup("");
}
/* SQLite storage-class ordering: NULL < numbers < text < blob */
static int sq_coll_ascii_lower(unsigned char c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int sqval_cmp_coll(const SqVal *a, const SqVal *b, int *isnull, const char *coll) {
    *isnull = 0;
    if (a->t == SQ_NULL || b->t == SQ_NULL) {
        if (a->t == SQ_NULL && b->t == SQ_NULL) return 0;
        *isnull = 1;
        return a->t == SQ_NULL ? -1 : 1;
    }
    int an = a->t == SQ_INT || a->t == SQ_REAL;
    int bn = b->t == SQ_INT || b->t == SQ_REAL;
    if (an && bn) {
        if (a->t == SQ_INT && b->t == SQ_INT) return a->i < b->i ? -1 : (a->i > b->i ? 1 : 0);
        double x = sqval_num(a), y = sqval_num(b);
        return x < y ? -1 : (x > y ? 1 : 0);
    }
    if (a->t == SQ_TEXT && b->t == SQ_TEXT) {
        int al = a->len, bl = b->len;
        if (coll && !strcasecmp(coll, "RTRIM")) {
            while (al > 0 && a->s[al - 1] == ' ') al--;
            while (bl > 0 && b->s[bl - 1] == ' ') bl--;
        }
        int n = al < bl ? al : bl;
        int c = 0;
        if (coll && !strcasecmp(coll, "NOCASE")) {
            for (int i = 0; i < n; i++) {
                int x = sq_coll_ascii_lower((unsigned char)a->s[i]);
                int y = sq_coll_ascii_lower((unsigned char)b->s[i]);
                if (x != y) { c = x < y ? -1 : 1; break; }
            }
        } else if (n > 0) {
            c = memcmp(a->s, b->s, (size_t)n);
            c = c < 0 ? -1 : (c > 0 ? 1 : 0);
        }
        if (c) return c;
        return al < bl ? -1 : (al > bl ? 1 : 0);
    }
    if (an && b->t == SQ_TEXT) return -1;
    if (a->t == SQ_TEXT && bn) return 1;
    if (a->t == SQ_BLOB && b->t != SQ_BLOB) return 1;
    if (a->t != SQ_BLOB && b->t == SQ_BLOB) return -1;
    if (a->t == SQ_BLOB && b->t == SQ_BLOB) {
        int n = a->len < b->len ? a->len : b->len;
        int c = n > 0 ? memcmp(a->b, b->b, (size_t)n) : 0;
        if (c) return c < 0 ? -1 : 1;
        return a->len < b->len ? -1 : (a->len > b->len ? 1 : 0);
    }
    return 0;
}
static int sqval_cmp(const SqVal *a, const SqVal *b, int *isnull) {
    return sqval_cmp_coll(a, b, isnull, NULL);
}

/* ---------- database/table store ---------- */
typedef struct {
    char *name;
    char *type;
    char *coll;
    int pk;
    int notnull;
    int unique;
    int autoincrement;
    int pk_desc;
    int has_default;
    int generated;
    int gen_stored;
    char *gen_expr;
    void *gen_ast;
    SqVal def;
} SqCol;
typedef struct {
    SqVal *vals;
    long long rowid;
    long long *jrowids;
    int njrowids;
    unsigned int jrowid_mask;
} SqRow;
typedef struct {
    int is_pk;
    int ncols;
    int *cols;
} SqTableCons;
typedef struct {
    char *name;
    char *expr;
    int col;
    void *ast;
} SqCheck;
typedef struct {
    char *name;
    int nfrom;
    char **from;
    char *ref_table;
    int nto;
    char **to;
    int on_update, on_delete, match;
    int deferrable, initially_deferred;
} SqFKDef;
typedef struct {
    int nfrom;
    int *from;
    char *ref_table;
    int nto;
    char **to;
    int on_update, on_delete;
    int deferrable, initially_deferred;
} SqFK;
/* FTS5 tokenizer configuration (unicode61 / ascii / trigram / porter). */
#define SQ_FTS_CAT_COUNT 30
#define SQ_FTS_CAT_DEFAULT (((1u << 11) - 1u) | (1u << 28))
typedef struct {
    int porter, trigram, trigram_cs, trigram_rd;
    int ascii, rd, has_cats;
    unsigned cat_mask;
    unsigned tchars[32], seps[32];
    int ntchars, nseps;
} SqFtsCfg;
typedef struct {
    char *name;
    int ncol;
    SqCol *cols;
    SqTableCons *cons;
    SqCheck *checks;
    SqFK *fks;
    int nfks, fkcap;
    int nchecks, checkcap;
    int ncons, concap;
    SqRow **rows;
    int nrow, cap;
    long long seq;
    char *sql;
    int order;
    int temp;
    int wr;
    int strict;
    int fts;
    int fts_porter;
    int fts_trigram;
    int fts_trigram_cs;
    int fts_trigram_rd;
    int fts_ascii;
    int fts_rd;
    int fts_has_cats;
    unsigned fts_cat_mask;
    unsigned fts_tchars[32], fts_seps[32];
    int n_fts_tchars, n_fts_seps;
    unsigned long long fts_unidx;
    int fts_contentless;
    int fts_contentless_delete;
    char *fts_content;
    char *fts_content_rowid;
    int vocab;
    char *vocab_target;
    char *vocab_mode;
    char **col_orig_tables;
    char **col_orig_columns;
    char **col_orig_dbs;
} SqTable;
typedef struct SqFunc {
    char *name;
    int nargs;
    int aggregate;
    Value fn;
    Value start;
    Value inverse;
    Value result;
    struct SqFunc *next;
} SqFunc;
typedef struct SqIndex {
    char *name;
    char *table;
    int unique;
    int partial;
    char **cols;
    char **colls;
    int *desc;
    struct SqExpr **exprs;
    int ncols;
    char *sql;
    int order;
    int temp;
    struct SqExpr *partial_expr;
} SqIndex;
typedef struct SqView {
    char *name;
    struct SqStmt *query;
    char **cols;
    int ncols;
    char *sql;
    int order;
    int temp;
} SqView;
typedef struct SqTrigger {
    char *name;
    char *table;
    int timing; /* 0 BEFORE, 1 AFTER, 2 INSTEAD OF */
    int event;  /* 1 INSERT, 2 UPDATE, 3 DELETE */
    char **update_cols;
    int nupdate_cols;
    struct SqExpr *when;
    struct SqStmt **stmts;
    int nstmts;
    int firing;
    char *sql;
    int order;
    int temp;
} SqTrigger;
typedef struct {
    char *sql;
    char *schema;
    int order;
    int temp;
    int kind; /* 1 view, 2 index, 3 trigger */
} SqTxDdl;
typedef struct SqSchemaVer {
    int user_version;
    int application_id;
    int schema_version;
} SqSchemaVer;
typedef struct SqSavepoint {
    char *name;
    SqTable **tables;
    int ntables;
    SqTxDdl *ddl;
    int nddl;
    int schema_seq;
    int schema_version;
    int user_version;
    int application_id;
    int temp_schema_version;
    int temp_user_version;
    int temp_application_id;
    SqSchemaVer *vers;
    int nvers;
} SqSavepoint;
typedef struct SqSchema {
    char *name;
    char *path;
    int seq;
    int user_version;
    int application_id;
    int schema_version;
} SqSchema;
typedef struct {
    char *path;
    int open;
    int tx;
    SqTxDdl *txddl;
    int ntxddl;
    int tx_schema_seq;
    int tx_schema_version;
    int tx_user_version;
    int tx_application_id;
    int tx_implicit_sp;
    SqSavepoint *savepoints;
    int nsavepoints, savecap;
    SqTable **tables;
    int ntables, cap;
    SqTable **snap;
    int nsnap;
    long long last_insert_rowid;
    long long last_changes;
    long long total_changes;
    SqFunc *funcs;
    int bind_refs;
    SqView *views;
    int nviews, viewcap;
    SqIndex *indexes;
    int nindexes, indexcap;
    SqTrigger *triggers;
    int ntriggers, triggercap;
    int user_version, application_id, foreign_keys, defer_fk, schema_version;
    int temp_schema_version, temp_user_version, temp_application_id;
    SqSchemaVer *tx_vers;
    int tx_nvers;
    int tx_temp_schema_version, tx_temp_user_version, tx_temp_application_id;
    char journal_mode[16];
    int recursive_triggers;
    char *view_stack[32];
    int nview_stack;
    SqTable *trig_table;
    SqRow *trig_old, *trig_new;
    int trig_depth;
    int trig_ignore;
    int trig_raise_mode;
    int master_active;
    int schema_seq;
    int loading;
    int temp_used;
    int cache_size, busy_timeout, synchronous, temp_store, trusted_schema, query_only;
    long long max_page_count;
    int auto_vacuum, journal_size_limit, read_uncommitted, reverse_unordered_selects;
    int cell_size_check, checkpoint_fullfsync, fullfsync;
    int ignore_check_constraints, legacy_alter_table, writable_schema, full_column_names;
    int short_column_names, count_changes, empty_result_callbacks, wal_autocheckpoint;
    int threads, soft_heap_limit, hard_heap_limit, secure_delete, automatic_index, cache_spill;
    int analysis_limit, locking_excl;
    int read_only;
    int opt_allow_bare, opt_allow_unknown, opt_read_bigints, opt_return_arrays;
    SqSchema *schemas;
    int nschemas, schemacap;
} SqDb;
static void sq_db_free(SqDb *db);
static void sq_db_clear_views(SqDb *db);
static void sq_db_clear_indexes(SqDb *db);
static void sq_db_clear_triggers(SqDb *db);
static void sq_tx_ddl_capture(SqDb *db);
static void sq_tx_ddl_clear(SqDb *db);
static void sq_tx_ddl_restore(SqDb *db);
static void sq_savepoints_clear(SqDb *db);
static void sq_savepoint_push(SqDb *db, const char *name);
static void sq_savepoint_restore_to(SqDb *db, int idx);
static void sq_schema_vers_capture(SqDb *db, SqSchemaVer **out, int *outn) {
    *out = NULL; *outn = 0;
    if (!db || db->nschemas <= 0) return;
    SqSchemaVer *v = (SqSchemaVer *)xmalloc(sizeof(SqSchemaVer) * (size_t)db->nschemas);
    for (int i = 0; i < db->nschemas; i++) {
        v[i].user_version = db->schemas[i].user_version;
        v[i].application_id = db->schemas[i].application_id;
        v[i].schema_version = db->schemas[i].schema_version;
    }
    *out = v; *outn = db->nschemas;
}
static void sq_schema_vers_restore(SqDb *db, SqSchemaVer *v, int n) {
    if (!db || !v) return;
    int lim = n < db->nschemas ? n : db->nschemas;
    for (int i = 0; i < lim; i++) {
        db->schemas[i].user_version = v[i].user_version;
        db->schemas[i].application_id = v[i].application_id;
        db->schemas[i].schema_version = v[i].schema_version;
    }
}
static void sq_schema_version_bump(SqDb *db, const char *objname, int temp) {
    if (!db) return;
    if (temp) { db->temp_schema_version++; return; }
    if (objname) {
        const char *dot = strchr(objname, '.');
        if (dot) {
            size_t plen = (size_t)(dot - objname);
            if (plen == 4 && !strncasecmp(objname, "main", 4)) { db->schema_version++; return; }
            if (plen == 4 && !strncasecmp(objname, "temp", 4)) { db->temp_schema_version++; return; }
            for (int i = 0; i < db->nschemas; i++) {
                SqSchema *sc = &db->schemas[i];
                if (sc->name && strlen(sc->name) == plen && !strncasecmp(sc->name, objname, plen)) { sc->schema_version++; return; }
            }
        }
    }
    db->schema_version++;
}

static SqDb **g_sqdb = NULL;
static int g_sqdb_count = 0;
static int g_sqdb_cap = 0;
static Obj *g_sqdb_proto = NULL;
static Obj *g_sqstmt_proto = NULL;
static Obj *g_sqiter_proto = NULL;
static Value g_sqdb_ctor = { V_UNDEF };
static Value g_sqstmt_ctor = { V_UNDEF };
static VM *g_sqvm = NULL;

static void sq_check_ast_release(void *p);
static void sq_table_free(SqTable *t) {
    if (!t) return;
    free(t->name); free(t->sql); free(t->vocab_target); free(t->vocab_mode); free(t->fts_content); free(t->fts_content_rowid);
    for (int i = 0; i < t->ncol; i++) { free(t->cols[i].name); free(t->cols[i].type); free(t->cols[i].coll); free(t->cols[i].gen_expr); sq_check_ast_release(t->cols[i].gen_ast); sqval_free(&t->cols[i].def); if (t->col_orig_tables) free(t->col_orig_tables[i]); if (t->col_orig_columns) free(t->col_orig_columns[i]); if (t->col_orig_dbs) free(t->col_orig_dbs[i]); }
    free(t->col_orig_tables); free(t->col_orig_columns); free(t->col_orig_dbs);
    free(t->cols);
    for (int i = 0; i < t->ncons; i++) free(t->cons[i].cols);
    free(t->cons);
    for (int i = 0; i < t->nchecks; i++) { free(t->checks[i].name); free(t->checks[i].expr); sq_check_ast_release(t->checks[i].ast); }
    free(t->checks);
    for (int i = 0; i < t->nfks; i++) { free(t->fks[i].from); free(t->fks[i].ref_table); for (int k = 0; k < t->fks[i].nto; k++) free(t->fks[i].to[k]); free(t->fks[i].to); }
    free(t->fks);
    for (int i = 0; i < t->nrow; i++) {
        if (!t->rows[i]) continue;
        for (int j = 0; j < t->ncol; j++) sqval_free(&t->rows[i]->vals[j]);
        free(t->rows[i]->vals); free(t->rows[i]);
    }
    free(t->rows); free(t);
}
static SqTable *sq_table_clone(const SqTable *t) {
    SqTable *n = (SqTable *)xmalloc(sizeof(SqTable));
    memset(n, 0, sizeof(*n));
    n->name = xstrdup(t->name); n->ncol = t->ncol; n->seq = t->seq;
    n->sql = t->sql ? xstrdup(t->sql) : NULL; n->order = t->order; n->temp = t->temp;
    n->wr = t->wr; n->strict = t->strict; n->fts = t->fts; n->fts_porter = t->fts_porter; n->fts_trigram = t->fts_trigram; n->fts_trigram_cs = t->fts_trigram_cs; n->fts_trigram_rd = t->fts_trigram_rd; n->fts_ascii = t->fts_ascii; n->fts_rd = t->fts_rd; n->fts_has_cats = t->fts_has_cats; n->fts_cat_mask = t->fts_cat_mask; memcpy(n->fts_tchars, t->fts_tchars, sizeof(n->fts_tchars)); memcpy(n->fts_seps, t->fts_seps, sizeof(n->fts_seps)); n->n_fts_tchars = t->n_fts_tchars; n->n_fts_seps = t->n_fts_seps; n->fts_unidx = t->fts_unidx; n->fts_contentless = t->fts_contentless; n->fts_contentless_delete = t->fts_contentless_delete; n->fts_content = t->fts_content ? xstrdup(t->fts_content) : NULL; n->fts_content_rowid = t->fts_content_rowid ? xstrdup(t->fts_content_rowid) : NULL;
    n->vocab = t->vocab; n->vocab_target = t->vocab_target ? xstrdup(t->vocab_target) : NULL; n->vocab_mode = t->vocab_mode ? xstrdup(t->vocab_mode) : NULL;
    n->cols = (SqCol *)xmalloc(sizeof(SqCol) * (size_t)(n->ncol ? n->ncol : 1));
    memset(n->cols, 0, sizeof(SqCol) * (size_t)(n->ncol ? n->ncol : 1));
    if (t->col_orig_tables) { n->col_orig_tables = (char **)sq_calloc((size_t)(n->ncol ? n->ncol : 1), sizeof(char *)); for (int i = 0; i < n->ncol; i++) n->col_orig_tables[i] = t->col_orig_tables[i] ? xstrdup(t->col_orig_tables[i]) : NULL; }
    if (t->col_orig_columns) { n->col_orig_columns = (char **)sq_calloc((size_t)(n->ncol ? n->ncol : 1), sizeof(char *)); for (int i = 0; i < n->ncol; i++) n->col_orig_columns[i] = t->col_orig_columns[i] ? xstrdup(t->col_orig_columns[i]) : NULL; }
    if (t->col_orig_dbs) { n->col_orig_dbs = (char **)sq_calloc((size_t)(n->ncol ? n->ncol : 1), sizeof(char *)); for (int i = 0; i < n->ncol; i++) n->col_orig_dbs[i] = t->col_orig_dbs[i] ? xstrdup(t->col_orig_dbs[i]) : NULL; }
    for (int i = 0; i < n->ncol; i++) {
        n->cols[i].name = xstrdup(t->cols[i].name);
        n->cols[i].type = xstrdup(t->cols[i].type ? t->cols[i].type : "");
        n->cols[i].coll = t->cols[i].coll ? xstrdup(t->cols[i].coll) : NULL;
        n->cols[i].pk = t->cols[i].pk; n->cols[i].notnull = t->cols[i].notnull;
        n->cols[i].unique = t->cols[i].unique; n->cols[i].autoincrement = t->cols[i].autoincrement; n->cols[i].pk_desc = t->cols[i].pk_desc; n->cols[i].has_default = t->cols[i].has_default;
        n->cols[i].generated = t->cols[i].generated; n->cols[i].gen_stored = t->cols[i].gen_stored;
        n->cols[i].gen_expr = t->cols[i].gen_expr ? xstrdup(t->cols[i].gen_expr) : NULL; n->cols[i].gen_ast = NULL;
        sqval_copy(&n->cols[i].def, &t->cols[i].def);
    }
    if (t->nchecks > 0) {
        n->checks = (SqCheck *)sq_calloc((size_t)t->nchecks, sizeof(SqCheck));
        n->nchecks = t->nchecks; n->checkcap = t->nchecks;
        for (int i = 0; i < t->nchecks; i++) {
            n->checks[i].name = t->checks[i].name ? xstrdup(t->checks[i].name) : NULL;
            n->checks[i].expr = t->checks[i].expr ? xstrdup(t->checks[i].expr) : NULL;
            n->checks[i].col = t->checks[i].col;
        }
    }
    if (t->nfks > 0) {
        n->fks = (SqFK *)sq_calloc((size_t)t->nfks, sizeof(SqFK));
        n->nfks = t->nfks; n->fkcap = t->nfks;
        for (int i = 0; i < t->nfks; i++) {
            n->fks[i].nfrom = t->fks[i].nfrom;
            n->fks[i].from = (int *)xmalloc(sizeof(int) * (size_t)(n->fks[i].nfrom ? n->fks[i].nfrom : 1));
            for (int k = 0; k < n->fks[i].nfrom; k++) n->fks[i].from[k] = t->fks[i].from[k];
            n->fks[i].ref_table = t->fks[i].ref_table ? xstrdup(t->fks[i].ref_table) : NULL;
            n->fks[i].nto = t->fks[i].nto;
            n->fks[i].to = (char **)xmalloc(sizeof(char *) * (size_t)(n->fks[i].nto ? n->fks[i].nto : 1));
            for (int k = 0; k < n->fks[i].nto; k++) n->fks[i].to[k] = t->fks[i].to[k] ? xstrdup(t->fks[i].to[k]) : NULL;
            n->fks[i].on_update = t->fks[i].on_update; n->fks[i].on_delete = t->fks[i].on_delete; n->fks[i].deferrable = t->fks[i].deferrable; n->fks[i].initially_deferred = t->fks[i].initially_deferred;
        }
    }
    if (t->ncons > 0) {
        n->cons = (SqTableCons *)sq_calloc((size_t)t->ncons, sizeof(SqTableCons));
        n->ncons = t->ncons; n->concap = t->ncons;
        for (int i = 0; i < t->ncons; i++) {
            n->cons[i].is_pk = t->cons[i].is_pk;
            n->cons[i].ncols = t->cons[i].ncols;
            if (t->cons[i].ncols > 0) {
                n->cons[i].cols = (int *)xmalloc(sizeof(int) * (size_t)t->cons[i].ncols);
                for (int k = 0; k < t->cons[i].ncols; k++) n->cons[i].cols[k] = t->cons[i].cols[k];
            }
        }
    }
    n->cap = t->nrow;
    n->rows = n->cap ? (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)n->cap) : NULL;
    for (int i = 0; i < t->nrow; i++) {
        SqRow *r = (SqRow *)xmalloc(sizeof(SqRow));
        r->rowid = t->rows[i]->rowid; r->jrowids = NULL; r->njrowids = 0; r->jrowid_mask = 0;
        r->vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(n->ncol ? n->ncol : 1));
        for (int j = 0; j < n->ncol; j++) sqval_copy(&r->vals[j], &t->rows[i]->vals[j]);
        n->rows[i] = r;
    }
    n->nrow = t->nrow;
    return n;
}
static SqTable **sq_tables_clone(SqTable **src, int n) {
    if (!src || n <= 0) return NULL;
    SqTable **r = (SqTable **)xmalloc(sizeof(SqTable *) * (size_t)n);
    for (int i = 0; i < n; i++) r[i] = sq_table_clone(src[i]);
    return r;
}
static void sq_tables_free(SqTable **ts, int n) {
    if (!ts) return;
    for (int i = 0; i < n; i++) sq_table_free(ts[i]);
    free(ts);
}
static int sq_db_id(SqDb *db) {
    for (int i = 0; i < g_sqdb_count; i++) if (g_sqdb[i] == db) return i + 1;
    return 0;
}
static int sq_schema_find(SqDb *db, const char *name) {
    if (!db || !name) return -1;
    for (int i = 0; i < db->nschemas; i++) if (db->schemas[i].name && !strcasecmp(db->schemas[i].name, name)) return i;
    return -1;
}
static const char *sq_name_local(const char *name) { const char *d = name ? strchr(name, '.') : NULL; return d ? d + 1 : name; }
static int sq_name_schema_prefix(const char *name, char *out, size_t osz) {
    const char *d = name ? strchr(name, '.') : NULL;
    if (!d || (size_t)(d - name) >= osz) return 0;
    memcpy(out, name, (size_t)(d - name)); out[d - name] = 0; return 1;
}
static int sq_table_in_schema(SqTable *t, const char *oname, int otemp) {
    if (!t || !t->name) return 0;
    const char *tp = strchr(t->name, '.');
    if (t->temp) return otemp && !tp;
    if (otemp) return 0;
    const char *op = oname ? strchr(oname, '.') : NULL;
    if (!tp) return !op;
    if (!op) return 0;
    size_t tpl = (size_t)(tp - t->name), opl = (size_t)(op - oname);
    return tpl == opl && !strncasecmp(t->name, oname, tpl);
}
static int sq_obj_local_eq(const char *oname, const char *local) {
    return oname && local && !strcasecmp(sq_name_local(oname), local);
}
static void sq_reset_local_name(char **pdst, const char *src_for_prefix, const char *newlocal) {
    char b[320];
    const char *dot = src_for_prefix ? strchr(src_for_prefix, '.') : NULL;
    if (dot) {
        size_t pl = (size_t)(dot - src_for_prefix);
        if (pl > sizeof(b) - strlen(newlocal) - 2) pl = sizeof(b) - strlen(newlocal) - 2;
        memcpy(b, src_for_prefix, pl); b[pl] = '.';
        snprintf(b + pl + 1, sizeof(b) - pl - 1, "%s", newlocal);
    } else snprintf(b, sizeof(b), "%s", newlocal);
    free(*pdst); *pdst = xstrdup(b);
}
static int sq_rename_name_conflict(SqDb *db, SqTable *t, const char *newname) {
    for (int i = 0; i < db->ntables; i++) {
        SqTable *ct = db->tables[i];
        if (ct && ct != t && sq_table_in_schema(t, ct->name, ct->temp) && sq_obj_local_eq(ct->name, newname)) return 1;
    }
    for (int i = 0; i < db->nviews; i++) {
        SqView *v = &db->views[i];
        if (sq_table_in_schema(t, v->name, v->temp) && sq_obj_local_eq(v->name, newname)) return 1;
    }
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *ix = &db->indexes[i];
        if (sq_table_in_schema(t, ix->name, ix->temp) && sq_obj_local_eq(ix->name, newname)) return 1;
    }
    return 0;
}
static char *sq_norm_obj_name(SqDb *db, const char *name, int *is_temp) {
    if (!name) return NULL;
    if (is_temp) *is_temp = 0;
    const char *d = strchr(name, '.');
    if (!d) return xstrdup(name);
    size_t pl = (size_t)(d - name);
    if (pl == 4 && !strncasecmp(name, "main", 4)) return xstrdup(d + 1);
    if (pl == 4 && !strncasecmp(name, "temp", 4)) {
        if (is_temp) *is_temp = 1;
        if (!strcasecmp(d + 1, "sqlite_master") || !strcasecmp(d + 1, "sqlite_schema")) return xstrdup(name);
        return xstrdup(d + 1);
    }
    (void)db; return xstrdup(name);
}
/* explicit schema prefix: -2 unqualified, 0 main, 1 temp, -1 other schema */
static int sq_ns_of_name(const char *name, const char **local) {
    if (local) *local = name;
    if (!name) return -2;
    const char *d = strchr(name, '.');
    if (!d) return -2;
    if (local) *local = d + 1;
    size_t pl = (size_t)(d - name);
    if (pl == 4 && !strncasecmp(name, "main", 4)) return 0;
    if (pl == 4 && !strncasecmp(name, "temp", 4)) return 1;
    return -1;
}
static SqTable *sq_find_table_ns(SqDb *db, const char *name, int want_temp) {
    if (!db || !name) return NULL;
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (t && t->name && !strchr(t->name, '.') && t->temp == want_temp && !strcasecmp(t->name, name)) return t;
    }
    return NULL;
}
static SqView *sq_find_view_ns(SqDb *db, const char *name, int want_temp) {
    if (!db || !name) return NULL;
    for (int i = 0; i < db->nviews; i++) {
        SqView *v = &db->views[i];
        if (v->name && !strchr(v->name, '.') && v->temp == want_temp && !strcasecmp(v->name, name)) return v;
    }
    return NULL;
}
static SqIndex *sq_find_index_ns(SqDb *db, const char *name, int want_temp) {
    if (!db || !name) return NULL;
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *x = &db->indexes[i];
        if (x->name && !strchr(x->name, '.') && x->temp == want_temp && !strcasecmp(x->name, name)) return x;
    }
    return NULL;
}
static SqTrigger *sq_find_trigger_ns(SqDb *db, const char *name, int want_temp) {
    if (!db || !name) return NULL;
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *x = &db->triggers[i];
        if (x->name && !strchr(x->name, '.') && x->temp == want_temp && !strcasecmp(x->name, name)) return x;
    }
    return NULL;
}
static void sq_db_remove_table_ptr(SqDb *db, SqTable *target) {
    if (!db || !target) return;
    int out = 0;
    for (int i = 0; i < db->ntables; i++) {
        if (db->tables[i] == target) { sq_table_free(target); continue; }
        db->tables[out++] = db->tables[i];
    }
    db->ntables = out;
}
static SqTable *sq_find_table(SqDb *db, const char *name) {
    if (!db || !name) return NULL;
    const char *loc = name; int ns = sq_ns_of_name(name, &loc);
    char *nn = sq_norm_obj_name(db, name, NULL); const char *nm = nn ? nn : name;
    SqTable *r = NULL;
    if (strchr(nm, '.')) {
        for (int i = 0; i < db->ntables; i++) if (db->tables[i] && !strcasecmp(db->tables[i]->name, nm)) { r = db->tables[i]; break; }
    } else if (ns == 1) {
        r = sq_find_table_ns(db, nm, 1);
    } else if (ns == 0) {
        r = sq_find_table_ns(db, nm, 0);
    } else if (ns == -2) {
        r = sq_find_table_ns(db, nm, 1);
        if (!r) r = sq_find_table_ns(db, nm, 0);
        if (!r) for (int i = 0; i < db->ntables; i++) { SqTable *t = db->tables[i]; if (t && t->name && strchr(t->name, '.') && !strcasecmp(sq_name_local(t->name), nm)) { r = t; break; } }
    } else {
        for (int i = 0; i < db->ntables; i++) if (db->tables[i] && !strcasecmp(db->tables[i]->name, nm)) { r = db->tables[i]; break; }
    }
    free(nn); return r;
}
static SqTable *sq_add_table(SqDb *db, const char *name) {
    if (db->ntables + 1 > db->cap) {
        db->cap = db->cap ? db->cap * 2 : 8;
        db->tables = (SqTable **)xrealloc(db->tables, sizeof(SqTable *) * (size_t)db->cap);
    }
    SqTable *t = (SqTable *)xmalloc(sizeof(SqTable));
    memset(t, 0, sizeof(*t)); t->name = xstrdup(name);
    db->tables[db->ntables++] = t;
    return t;
}
static void sq_db_remove_table(SqDb *db, const char *name) {
    for (int i = 0; i < db->ntables; i++) {
        if (db->tables[i] && !strcasecmp(db->tables[i]->name, name)) {
            sq_table_free(db->tables[i]);
            for (int j = i; j + 1 < db->ntables; j++) db->tables[j] = db->tables[j + 1];
            db->ntables--;
            return;
        }
    }
}
static int sq_table_col(SqTable *t, const char *name) {
    if (!t || !name) return -1;
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].name && !strcasecmp(t->cols[i].name, name)) return i;
    return -1;
}
static int sq_is_rowid_name(const char *name) {
    return name && (!strcasecmp(name, "rowid") || !strcasecmp(name, "_rowid_") || !strcasecmp(name, "oid"));
}
static int sq_rowid_alias_idx(const char *name) {
    if (!name) return 0;
    if (!strcasecmp(name, "_rowid_")) return 1;
    if (!strcasecmp(name, "oid")) return 2;
    return 0;
}
static int sq_rowid_alias_col(SqTable *t) {
    if (!t || t->wr) return -1;
    if (t->ncons > 0) {
        for (int i = 0; i < t->ncons; i++) {
            if (!t->cons[i].is_pk) continue;
            if (t->cons[i].ncols != 1) return -1;
            int ci = t->cons[i].cols[0];
            return (ci >= 0 && ci < t->ncol && t->cols[ci].type && !strcasecmp(t->cols[ci].type, "INTEGER") && !t->cols[ci].pk_desc) ? ci : -1;
        }
        return -1;
    }
    if (t->ncol == 1 && t->cols[0].pk && t->cols[0].type && !strcasecmp(t->cols[0].type, "INTEGER") && !t->cols[0].pk_desc) return 0;
    return -1;
}
static long long sq_row_rowid(SqTable *t, SqRow *row) {
    if (!row) return 0;
    int ac = sq_rowid_alias_col(t);
    if (ac >= 0 && ac < t->ncol && row->vals[ac].t == SQ_INT) return row->vals[ac].i;
    return row->rowid;
}
static int sq_table_pk_ord(SqTable *t, int ci) {
    if (!t) return 0;
    if (t->ncons > 0) {
        for (int i = 0; i < t->ncons; i++) {
            if (!t->cons[i].is_pk) continue;
            for (int k = 0; k < t->cons[i].ncols; k++) if (t->cons[i].cols[k] == ci) return k + 1;
            return 0;
        }
        return 0;
    }
    return (ci >= 0 && ci < t->ncol && t->cols[ci].pk) ? 1 : 0;
}
static void sq_table_append(SqTable *t, SqRow *r);
static int sq_wr_row_cmp(SqTable *t, const SqRow *a, const SqRow *b) {
    if (t->ncons > 0) {
        for (int i = 0; i < t->ncons; i++) {
            if (!t->cons[i].is_pk) continue;
            for (int k = 0; k < t->cons[i].ncols; k++) {
                int ci = t->cons[i].cols[k];
                if (ci < 0 || ci >= t->ncol) continue;
                int isn = 0;
                int c = sqval_cmp_coll(&a->vals[ci], &b->vals[ci], &isn, t->cols[ci].coll);
                if (isn) c = 0;
                if (c) return t->cols[ci].pk_desc ? -c : c;
            }
            return 0;
        }
    }
    return a->rowid < b->rowid ? -1 : (a->rowid > b->rowid ? 1 : 0);
}
static void sq_wr_insert_sorted(SqTable *t, SqRow *r) {
    if (!t->wr) {
        long long rr = sq_row_rowid(t, r);
        if (t->nrow == 0 || !t->rows[t->nrow - 1] || sq_row_rowid(t, t->rows[t->nrow - 1]) <= rr) { sq_table_append(t, r); return; }
        int pos = t->nrow;
        while (pos > 0 && t->rows[pos - 1] && sq_row_rowid(t, t->rows[pos - 1]) > rr) pos--;
        if (t->nrow + 1 > t->cap) { t->cap = t->cap ? t->cap * 2 : 16; t->rows = (SqRow **)xrealloc(t->rows, sizeof(SqRow *) * (size_t)t->cap); }
        for (int i = t->nrow; i > pos; i--) t->rows[i] = t->rows[i - 1];
        t->rows[pos] = r; t->nrow++; return;
    }
    int pos = 0;
    while (pos < t->nrow && t->rows[pos] && sq_wr_row_cmp(t, t->rows[pos], r) <= 0) pos++;
    if (t->nrow + 1 > t->cap) { t->cap = t->cap ? t->cap * 2 : 16; t->rows = (SqRow **)xrealloc(t->rows, sizeof(SqRow *) * (size_t)t->cap); }
    for (int i = t->nrow; i > pos; i--) t->rows[i] = t->rows[i - 1];
    t->rows[pos] = r; t->nrow++;
}
static void sq_wr_sort(SqTable *t) {
    if (!t || !t->wr || t->nrow < 2) return;
    for (int i = 1; i < t->nrow; i++) {
        SqRow *key = t->rows[i]; int j = i - 1;
        while (j >= 0 && sq_wr_row_cmp(t, t->rows[j], key) > 0) { t->rows[j + 1] = t->rows[j]; j--; }
        t->rows[j + 1] = key;
    }
}
static void sq_fts_sort_rows(SqTable *t) {
    if (!t || t->wr || t->nrow < 2) return;
    for (int i = 1; i < t->nrow; i++) {
        SqRow *key = t->rows[i]; if (!key) continue; long long kr = sq_row_rowid(t, key); int j = i - 1;
        while (j >= 0 && t->rows[j] && sq_row_rowid(t, t->rows[j]) > kr) { t->rows[j + 1] = t->rows[j]; j--; }
        t->rows[j + 1] = key;
    }
}
static int sq_table_has_unique_cons(SqTable *t) {
    if (!t) return 0;
    if (t->ncons > 0) {
        for (int i = 0; i < t->ncons; i++) if (t->cons[i].is_pk || t->cons[i].ncols > 0) return 1;
        return 0;
    }
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].pk || t->cols[i].unique) return 1;
    return 0;
}
static int sq_is_id_start(unsigned char c);
static int sq_is_id_char(unsigned char c);
static char *sq_rewrite_ddl_ident(const char *sql, const char *oldn, const char *newn) {
    if (!sql || !oldn || !newn) return sql ? xstrdup(sql) : NULL;
    Buf b; buf_init(&b);
    size_t n = strlen(sql), olen = strlen(oldn);
    for (size_t i = 0; i < n; ) {
        unsigned char c = (unsigned char)sql[i];
        if (c == '\'') {
            buf_putc(&b, sql[i++]);
            while (i < n) {
                buf_putc(&b, sql[i]);
                if (sql[i] == '\'') { if (i + 1 < n && sql[i + 1] == '\'') { buf_putc(&b, sql[++i]); i++; continue; } i++; break; }
                i++;
            }
            continue;
        }
        if (c == '-' && i + 1 < n && sql[i + 1] == '-') { while (i < n) { buf_putc(&b, sql[i]); if (sql[i++] == '\n') break; } continue; }
        if (c == '/' && i + 1 < n && sql[i + 1] == '*') {
            buf_append(&b, "/*"); i += 2;
            while (i < n) { buf_putc(&b, sql[i]); if (sql[i] == '*' && i + 1 < n && sql[i + 1] == '/') { buf_putc(&b, '/'); i += 2; break; } i++; }
            continue;
        }
        if (c == '"' || c == '`' || c == '[') {
            char close = c == '[' ? ']' : (char)c;
            size_t st = i + 1, j = st;
            while (j < n) {
                if (sql[j] == close) {
                    if (close != ']' && j + 1 < n && sql[j + 1] == close) { j += 2; continue; }
                    break;
                }
                j++;
            }
            Buf q; buf_init(&q);
            for (size_t k = st; k < j && k < n; k++) { if (close != ']' && sql[k] == close && k + 1 < j && sql[k + 1] == close) k++; buf_putc(&q, sql[k]); }
            char *qid = (char *)buf_take(&q);
            if (qid && !strcasecmp(qid, oldn)) buf_append(&b, newn);
            else buf_append(&b, sql + i);
            free(qid);
            i = (j < n) ? j + 1 : n;
            continue;
        }
        if (sq_is_id_start(c)) {
            size_t st = i;
            while (i < n && sq_is_id_char((unsigned char)sql[i])) i++;
            size_t len = i - st;
            if (len == olen && strncasecmp(sql + st, oldn, len) == 0) buf_append(&b, newn);
            else for (size_t k = st; k < i; k++) buf_putc(&b, sql[k]);
            continue;
        }
        buf_putc(&b, sql[i++]);
    }
    char *r = (char *)buf_take(&b);
    return r ? r : xstrdup("");
}

static void sq_ddl_skip_quoted(const char *s, size_t n, size_t *io) {
    size_t i = *io; char c = s[i];
    if (c != '\'' && c != '"' && c != '`' && c != '[') return;
    char close = c == '[' ? ']' : c;
    i++;
    while (i < n) {
        if (s[i] == close) { if (close != ']' && i + 1 < n && s[i + 1] == close) { i += 2; continue; } i++; break; }
        i++;
    }
    *io = i;
}
static int sq_ddl_seg_colname(const char *s, size_t a, size_t b, char *out, size_t outsz) {
    size_t i = a; while (i < b && isspace((unsigned char)s[i])) i++;
    if (i >= b) return 0;
    if (s[i] == '\'' || s[i] == '"' || s[i] == '`' || s[i] == '[') {
        char q = s[i], close = q == '[' ? ']' : q; i++; size_t o = 0;
        while (i < b && s[i] != close) { if (close != ']' && s[i] == close && i + 1 < b && s[i + 1] == close) i++; if (o + 1 < outsz) out[o++] = s[i]; i++; }
        out[o] = 0; return o > 0 ? 1 : 0;
    }
    size_t o = 0;
    while (i < b && (isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '$' || (unsigned char)s[i] >= 0x80)) { if (o + 1 < outsz) out[o++] = s[i]; i++; }
    out[o] = 0; return o > 0 ? 1 : 0;
}
static char *sq_ddl_add_column(const char *sql, const char *coldef) {
    if (!sql || !coldef || !coldef[0]) return sql ? xstrdup(sql) : NULL;
    size_t n = strlen(sql), open = n;
    int depth = 0; size_t i = 0;
    for (; i < n; i++) {
        if (sql[i] == '\'' || sql[i] == '"' || sql[i] == '`' || sql[i] == '[') { size_t j = i; sq_ddl_skip_quoted(sql, n, &j); i = j - 1; continue; }
        if (sql[i] == '(') { if (depth == 0) open = i; depth++; }
        else if (sql[i] == ')') { depth--; if (depth == 0) break; }
    }
    if (open >= n || i >= n) return xstrdup(sql);
    size_t close = i;
    int empty = 1; for (size_t k = open + 1; k < close; k++) if (!isspace((unsigned char)sql[k])) { empty = 0; break; }
    char *pre = (char *)xmalloc(close + 1); memcpy(pre, sql, close); pre[close] = 0;
    Buf out; buf_init(&out); buf_append(&out, pre); free(pre);
    if (!empty) buf_append(&out, ", ");
    buf_append(&out, coldef);
    buf_append(&out, sql + close);
    char *r = (char *)buf_take(&out); return r ? r : xstrdup(sql);
}
static char *sq_ddl_drop_column(const char *sql, const char *colname) {
    if (!sql || !colname) return sql ? xstrdup(sql) : NULL;
    size_t n = strlen(sql), open = n, close = n; int depth = 0;
    for (size_t i = 0; i < n; i++) {
        if (sql[i] == '\'' || sql[i] == '"' || sql[i] == '`' || sql[i] == '[') { size_t j = i; sq_ddl_skip_quoted(sql, n, &j); i = j - 1; continue; }
        if (sql[i] == '(') { if (depth == 0) open = i; depth++; }
        else if (sql[i] == ')') { depth--; if (depth == 0 && open < n) { close = i; break; } }
    }
    if (open >= n || close >= n) return xstrdup(sql);
    size_t seg_s = open + 1, prev_comma = (size_t)-1;
    int pdepth = 0;
    for (size_t i = open + 1; i <= close; i++) {
        if (i < close && (sql[i] == '\'' || sql[i] == '"' || sql[i] == '`' || sql[i] == '[')) { size_t j = i; sq_ddl_skip_quoted(sql, n, &j); i = j - 1; continue; }
        if (i < close && (sql[i] == '(' || sql[i] == ')')) { if (sql[i] == '(') pdepth++; else if (pdepth > 0) pdepth--; continue; }
        if (i == close || (sql[i] == ',' && pdepth == 0)) {
            size_t seg_e = i;
            char cn[128]; int is_col = sq_ddl_seg_colname(sql, seg_s, seg_e, cn, sizeof(cn));
            int is_cons = !strcasecmp(cn, "PRIMARY") || !strcasecmp(cn, "UNIQUE") || !strcasecmp(cn, "CHECK") || !strcasecmp(cn, "FOREIGN") || !strcasecmp(cn, "CONSTRAINT");
            if (is_col && !is_cons && !strcasecmp(cn, colname)) {
                size_t cut_s = seg_s, cut_e = seg_e;
                if (i < close) cut_e = i + 1; /* include following comma */
                else if (prev_comma != (size_t)-1) cut_s = prev_comma;
                Buf out; buf_init(&out);
                for (size_t k = 0; k < cut_s; k++) buf_putc(&out, sql[k]);
                for (size_t k = cut_e; k < n; k++) buf_putc(&out, sql[k]);
                char *r = (char *)buf_take(&out); return r ? r : xstrdup(sql);
            }
            if (i < close) { prev_comma = i; seg_s = i + 1; }
        }
    }
    return xstrdup(sql);
}
static char *sq_alter_extract_coldef(const char *src) {
    if (!src) return NULL;
    size_t n = strlen(src), i = 0;
    while (i < n) {
        if (isspace((unsigned char)src[i]) || src[i] == ';') { i++; continue; }
        if (src[i] == '\'' || src[i] == '"' || src[i] == '`' || src[i] == '[') { size_t j = i; sq_ddl_skip_quoted(src, n, &j); i = j; continue; }
        if (isalpha((unsigned char)src[i]) || src[i] == '_') {
            size_t st = i; while (i < n && (isalnum((unsigned char)src[i]) || src[i] == '_')) i++; size_t len = i - st;
            if (len == 3 && !strncasecmp(src + st, "ADD", 3)) {
                while (i < n && isspace((unsigned char)src[i])) i++;
                if (i + 7 <= n && !strncasecmp(src + i, "COLUMN", 6) && !(isalnum((unsigned char)src[i + 6]) || src[i + 6] == '_')) { i += 6; while (i < n && isspace((unsigned char)src[i])) i++; }
                while (i < n && isspace((unsigned char)src[i])) i++;
                size_t a = i; while (a < n && isspace((unsigned char)src[a])) a++;
                size_t b = n; while (b > a && (isspace((unsigned char)src[b - 1]) || src[b - 1] == ';')) b--;
                if (b > a) { char *r = (char *)xmalloc(b - a + 1); memcpy(r, src + a, b - a); r[b - a] = 0; return r; }
                return NULL;
            }
            continue;
        }
        i++;
    }
    return NULL;
}
static SqRow *sq_row_new(int ncol) {
    SqRow *r = (SqRow *)xmalloc(sizeof(SqRow));
    r->rowid = 0;
    r->jrowids = NULL; r->njrowids = 0; r->jrowid_mask = 0;
    r->vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(ncol ? ncol : 1));
    memset(r->vals, 0, sizeof(SqVal) * (size_t)(ncol ? ncol : 1));
    for (int i = 0; i < ncol; i++) sqval_null(&r->vals[i]);
    return r;
}
static void sq_row_free(SqRow *r, int ncol) {
    if (!r) return;
    for (int i = 0; i < ncol; i++) sqval_free(&r->vals[i]);
    free(r->vals); free(r->jrowids); free(r);
}
static void sq_row_join_rowids(SqRow *r, int n) {
    if (!r) return;
    free(r->jrowids); r->jrowids = NULL; r->njrowids = 0; r->jrowid_mask = 0;
    if (n > 0) { r->jrowids = (long long *)sq_calloc((size_t)n, sizeof(long long)); r->njrowids = n; }
}
static void sq_table_append(SqTable *t, SqRow *r) {
    if (t->nrow + 1 > t->cap) {
        t->cap = t->cap ? t->cap * 2 : 16;
        t->rows = (SqRow **)xrealloc(t->rows, sizeof(SqRow *) * (size_t)t->cap);
    }
    t->rows[t->nrow++] = r;
}
static void sq_throw_sql(VM *vm, const char *msg);
/* ---------- FTS5 external content helpers ---------- */
static SqTable *sq_fts_ext_ct(SqDb *db, SqTable *ft) {
    if (!ft || !ft->fts || !ft->fts_content || !ft->fts_content[0]) return NULL;
    return sq_find_table(db, ft->fts_content);
}
static int sq_fts_ext_rid_col(SqTable *ct, SqTable *ft) {
    const char *nm = (ft->fts_content_rowid && ft->fts_content_rowid[0]) ? ft->fts_content_rowid : "rowid";
    if (sq_is_rowid_name(nm)) return -2;
    return sq_table_col(ct, nm);
}
static long long sq_fts_ext_rowid(SqTable *ct, int rc, SqRow *cr) {
    if (rc == -2) return sq_row_rowid(ct, cr);
    if (rc < 0 || !cr || cr->vals[rc].t == SQ_NULL) return 0;
    return sqval_i64(&cr->vals[rc]);
}
static SqRow *sq_fts_ext_find(SqTable *ct, int rc, long long rid, int *oindex) {
    if (!ct || rc < -2) return NULL;
    for (int i = 0; i < ct->nrow; i++) {
        if (!ct->rows[i]) continue;
        if (sq_fts_ext_rowid(ct, rc, ct->rows[i]) == rid) { if (oindex) *oindex = i; return ct->rows[i]; }
    }
    return NULL;
}
static int sq_fts_ext_col(SqTable *ct, SqTable *ft, int ci) {
    if (!ct || !ft || ci < 0 || ci >= ft->ncol) return -1;
    return sq_table_col(ct, ft->cols[ci].name);
}
static SqRow *sq_fts_ext_for(SqDb *db, SqTable *ft, const SqRow *fr, int *rcout, int *found_out) {
    SqTable *ct = sq_fts_ext_ct(db, ft);
    if (found_out) *found_out = 0;
    if (!ct || !fr) return NULL;
    int rc = sq_fts_ext_rid_col(ct, ft);
    if (rcout) *rcout = rc;
    if (rc == -1) return NULL;
    long long rid = sq_row_rowid(ft, (SqRow *)fr);
    SqRow *cr = sq_fts_ext_find(ct, rc, rid, NULL);
    if (cr && found_out) *found_out = 1;
    return cr;
}
static int sq_fts_rebuild_ext(VM *vm, SqDb *db, SqTable *t) {
    SqTable *ct = sq_fts_ext_ct(db, t);
    if (!ct) {
        char m[260]; snprintf(m, sizeof(m), "no such table: main.%s", t->fts_content ? t->fts_content : ""); sq_throw_sql(vm, m); return 0;
    }
    int rc = sq_fts_ext_rid_col(ct, t);
    if (rc == -1) {
        const char *nm = (t->fts_content_rowid && t->fts_content_rowid[0]) ? t->fts_content_rowid : "rowid";
        char m[260]; snprintf(m, sizeof(m), "no such column: T.%s", nm); sq_throw_sql(vm, m); return 0;
    }
    int *map = (int *)xmalloc(sizeof(int) * (size_t)(t->ncol ? t->ncol : 1));
    for (int i = 0; i < t->ncol; i++) {
        map[i] = sq_fts_ext_col(ct, t, i);
        if (map[i] < 0) {
            char m[260]; snprintf(m, sizeof(m), "no such column: T.%s", t->cols[i].name ? t->cols[i].name : ""); free(map); sq_throw_sql(vm, m); return 0;
        }
    }
    for (int i = 0; i < t->nrow; i++) if (t->rows[i]) sq_row_free(t->rows[i], t->ncol);
    t->nrow = 0;
    for (int ri = 0; ri < ct->nrow; ri++) {
        SqRow *cr = ct->rows[ri]; if (!cr) continue;
        long long rid = sq_fts_ext_rowid(ct, rc, cr);
        SqRow *nr = sq_row_new(t->ncol);
        nr->rowid = rid;
        for (int ci = 0; ci < t->ncol; ci++) sqval_copy(&nr->vals[ci], &cr->vals[map[ci]]);
        sq_table_append(t, nr);
    }
    free(map);
    return 1;
}
static int sq_fts_ext_getcol(VM *vm, SqDb *db, SqTable *st, SqRow *row, int ci, SqVal *out) {
    SqTable *ct = sq_fts_ext_ct(db, st);
    if (!ct) { char m[260]; snprintf(m, sizeof(m), "no such table: main.%s", st->fts_content ? st->fts_content : ""); sq_throw_sql(vm, m); return 0; }
    int rc = sq_fts_ext_rid_col(ct, st);
    if (rc == -1) { const char *nm = (st->fts_content_rowid && st->fts_content_rowid[0]) ? st->fts_content_rowid : "rowid"; char m[260]; snprintf(m, sizeof(m), "no such column: T.%s", nm); sq_throw_sql(vm, m); return 0; }
    int sci = sq_fts_ext_col(ct, st, ci);
    if (sci < 0) { char m[260]; snprintf(m, sizeof(m), "no such column: T.%s", (ci >= 0 && ci < st->ncol && st->cols[ci].name) ? st->cols[ci].name : ""); sq_throw_sql(vm, m); return 0; }
    long long rid = sq_row_rowid(st, row);
    SqRow *cr = sq_fts_ext_find(ct, rc, rid, NULL);
    if (!cr) { char m[300]; snprintf(m, sizeof(m), "fts5: missing row %lld from content table 'main'.'%s'", rid, ct->name); sq_throw_sql(vm, m); return 0; }
    sqval_copy(out, &cr->vals[sci]);
    return 1;
}
static void sq_ensure_sequence(SqDb *db) {
    if (!db || sq_find_table(db, "sqlite_sequence")) return;
    SqTable *st = sq_add_table(db, "sqlite_sequence");
    st->ncol = 2;
    st->cols = (SqCol *)sq_calloc(2, sizeof(SqCol));
    st->cols[0].name = xstrdup("name"); st->cols[0].type = xstrdup(""); sqval_null(&st->cols[0].def);
    st->cols[1].name = xstrdup("seq"); st->cols[1].type = xstrdup(""); sqval_null(&st->cols[1].def);
    st->sql = xstrdup("CREATE TABLE sqlite_sequence(name,seq)");
    st->order = ++db->schema_seq;
}
static int sq_table_is_autoinc(SqTable *t) {
    if (!t) return 0;
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].autoincrement) return 1;
    return 0;
}
static void sq_sequence_update(SqDb *db, SqTable *t, long long val) {
    if (!db || !t) return;
    sq_ensure_sequence(db);
    SqTable *st = sq_find_table(db, "sqlite_sequence");
    if (!st || st->ncol < 2) return;
    for (int r = 0; r < st->nrow; r++) {
        if (!st->rows[r]) continue;
        if (st->rows[r]->vals[0].t == SQ_TEXT && st->rows[r]->vals[0].s && !strcmp(st->rows[r]->vals[0].s, t->name)) {
            if (st->rows[r]->vals[1].t != SQ_INT || st->rows[r]->vals[1].i < val) {
                sqval_free(&st->rows[r]->vals[1]); sqval_int(&st->rows[r]->vals[1], val);
            }
            return;
        }
    }
    SqRow *nr = sq_row_new(2);
    sqval_text(&nr->vals[0], t->name, -1); sqval_int(&nr->vals[1], val);
    sq_table_append(st, nr);
}
static void sq_sequence_remove(SqDb *db, const char *name) {
    if (!db || !name) return;
    SqTable *st = sq_find_table(db, "sqlite_sequence");
    if (!st) return;
    for (int r = 0; r < st->nrow; ) {
        SqRow *row = st->rows[r];
        if (row && row->vals[0].t == SQ_TEXT && row->vals[0].s && !strcmp(row->vals[0].s, name)) {
            sq_row_free(row, st->ncol);
            for (int j = r; j + 1 < st->nrow; j++) st->rows[j] = st->rows[j + 1];
            st->nrow--;
        } else r++;
    }
}
typedef struct { int order; int kind; void *ptr; } SqMasterEnt;
static int sq_master_cmp(const void *a, const void *b) {
    const SqMasterEnt *x = (const SqMasterEnt *)a, *y = (const SqMasterEnt *)b;
    if (x->order != y->order) return x->order < y->order ? -1 : 1;
    return x->kind - y->kind;
}
static int sq_is_master_name(const char *n) {
    if (!n) return 0; const char *d = strchr(n, '.'); if (d) n = d + 1;
    return (!strcasecmp(n, "sqlite_master") || !strcasecmp(n, "sqlite_schema") ||
            !strcasecmp(n, "sqlite_temp_master") || !strcasecmp(n, "sqlite_temp_schema"));
}
static int sq_ddl_wordch(unsigned char c) { return isalnum(c) || c == '_' || c == '$' || c >= 0x80; }
static char *sq_norm_ddl_sql(const char *sql) {
    if (!sql) return NULL;
    Buf b; buf_init(&b); const char *p = sql;
    while (*p) {
        if (p == sql || !sq_ddl_wordch((unsigned char)p[-1])) {
            int tkw = 0;
            if (!strncasecmp(p, "TEMP", 4) && !sq_ddl_wordch((unsigned char)p[4])) tkw = 4;
            else if (!strncasecmp(p, "TEMPORARY", 9) && !sq_ddl_wordch((unsigned char)p[9])) tkw = 9;
            if (tkw) {
                int k = (int)b.len - 1; while (k >= 0 && b.data[k] == ' ') k--;
                int e = k + 1; while (k >= 0 && isalpha((unsigned char)b.data[k])) k--;
                if (e - k - 1 == 6 && !strncasecmp(b.data + k + 1, "CREATE", 6)) {
                    const char *q = p + tkw; while (isspace((unsigned char)*q)) q++;
                    while (b.len > 0 && b.data[b.len - 1] == ' ') b.len--;
                    buf_putc(&b, ' '); p = q; continue;
                }
            }
        }
        if ((p == sql || !sq_ddl_wordch((unsigned char)p[-1])) && !strncasecmp(p, "IF", 2) && !sq_ddl_wordch((unsigned char)p[2])) {
            const char *q = p + 2; while (isspace((unsigned char)*q)) q++;
            if (!strncasecmp(q, "NOT", 3) && !sq_ddl_wordch((unsigned char)q[3])) {
                q += 3; while (isspace((unsigned char)*q)) q++;
                if (!strncasecmp(q, "EXISTS", 6) && !sq_ddl_wordch((unsigned char)q[6])) {
                    q += 6; while (isspace((unsigned char)*q)) q++;
                    while (b.len > 0 && b.data[b.len - 1] == ' ') b.len--;
                    buf_putc(&b, ' '); p = q; continue;
                }
            }
        }
        buf_putc(&b, *p++);
    }
    char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
}
static char *sq_strip_schema_ddl(SqDb *db, char *sql) {
    if (!sql) return NULL;
    char pats[16][160]; int np = 0;
    snprintf(pats[np++], 160, "main."); snprintf(pats[np++], 160, "temp.");
    for (int si = 0; db && si < db->nschemas && np < 16; si++) { snprintf(pats[np], 160, "%s.", db->schemas[si].name); np++; }
    for (int pi = 0; pi < np; pi++) {
        size_t pl = strlen(pats[pi]);
        for (size_t i = 0; sql[i]; i++) {
            if (i > 0 && (isalnum((unsigned char)sql[i-1]) || sql[i-1] == '_')) continue;
            if (!strncasecmp(sql + i, pats[pi], pl)) {
                char nxt = sql[i + pl];
                if (!isalnum((unsigned char)nxt) && nxt != '_') continue;
                memmove(sql + i, sql + i + pl, strlen(sql + i + pl) + 1);
                return sql;
            }
        }
    }
    return sql;
}
static char *sq_norm_obj_ddl(SqDb *db, const char *src) {
    char *x = src ? sq_norm_ddl_sql(src) : NULL;
    return sq_strip_schema_ddl(db, x);
}
typedef struct { int is_pk, ncols; int *cols; } SqAutoTmp;
static void sq_auto_tmp_free(SqAutoTmp *a, int n) {
    if (!a) return;
    for (int i = 0; i < n; i++) free(a[i].cols);
    free(a);
}
static SqAutoTmp *sq_table_auto_build(SqTable *t, int *out_n) {
    *out_n = 0;
    if (!t) return NULL;
    SqAutoTmp *v = NULL; int nv = 0, cap = 0;
    int ns = t->ncons > 0 ? t->ncons : t->ncol;
    for (int si = 0; si < ns; si++) {
        int is_pk = 0, nc = 0; const int *cols = NULL;
        if (t->ncons > 0) {
            is_pk = t->cons[si].is_pk; nc = t->cons[si].ncols; cols = t->cons[si].cols;
        } else {
            SqCol *c = &t->cols[si];
            if (!(c->pk || c->unique)) continue;
            is_pk = c->pk;
            int one = si;
            nc = 1; cols = &one;
        }
        if (nc <= 0) continue;
        int same_pk = -1, same_uq = -1;
        for (int i = 0; i < nv; i++) {
            if (v[i].ncols != nc) continue;
            int same = 1;
            for (int k = 0; k < nc; k++) if (v[i].cols[k] != cols[k]) { same = 0; break; }
            if (!same) continue;
            if (v[i].is_pk) same_pk = i; else same_uq = i;
        }
        int rowidpk = (!t->wr && nc == 1 && cols[0] >= 0 && cols[0] < t->ncol && t->cols[cols[0]].type && !strcasecmp(t->cols[cols[0]].type, "INTEGER") && !t->cols[cols[0]].pk_desc);
        if (is_pk) {
            if (same_pk >= 0) continue;
            if (rowidpk) continue;
            if (same_uq >= 0) { v[same_uq].is_pk = 1; continue; }
        } else {
            if (same_uq >= 0) continue;
            if (same_pk >= 0 && !(v[same_pk].ncols == 1 && t->cols[v[same_pk].cols[0]].type && !strcasecmp(t->cols[v[same_pk].cols[0]].type, "INTEGER"))) continue;
        }
        if (nv + 1 > cap) { cap = cap ? cap * 2 : 8; v = (SqAutoTmp *)xrealloc(v, sizeof(SqAutoTmp) * (size_t)cap); }
        v[nv].is_pk = is_pk; v[nv].ncols = nc;
        v[nv].cols = (int *)xmalloc(sizeof(int) * (size_t)nc);
        for (int k = 0; k < nc; k++) v[nv].cols[k] = cols[k];
        nv++;
    }
    *out_n = nv;
    return v;
}
static int sq_auto_is_rowid_pk(SqTable *t, const SqAutoTmp *a) {
    if (!a || !a->is_pk || a->ncols != 1) return 0;
    int ci = a->cols[0];
    if (ci < 0 || ci >= t->ncol) return 0;
    SqCol *c = &t->cols[ci];
    if (t->wr || c->pk_desc) return 0;
    return c->type && !strcasecmp(c->type, "INTEGER");
}
static int sq_table_autoindex_count(SqTable *t) {
    int ns = 0; SqAutoTmp *v = sq_table_auto_build(t, &ns);
    int n = 0;
    for (int i = 0; i < ns; i++) if (!sq_auto_is_rowid_pk(t, &v[i])) n++;
    sq_auto_tmp_free(v, ns);
    return n;
}
static int sq_table_autoindex_info(SqTable *t, int num, int *cols_out, int *ncols_out, int *is_pk) {
    int ns = 0; SqAutoTmp *v = sq_table_auto_build(t, &ns);
    int n = 0, found = -1;
    for (int i = 0; i < ns; i++) {
        if (sq_auto_is_rowid_pk(t, &v[i])) continue;
        n++;
        if (n == num) { found = i; break; }
    }
    if (found < 0) { sq_auto_tmp_free(v, ns); return -1; }
    if (ncols_out) *ncols_out = v[found].ncols;
    if (is_pk) *is_pk = v[found].is_pk ? 1 : 0;
    if (cols_out) for (int k = 0; k < v[found].ncols; k++) cols_out[k] = v[found].cols[k];
    sq_auto_tmp_free(v, ns);
    return 0;
}
static int sq_table_autoindex_col(SqTable *t, int num, int *is_pk) {
    int tmp[64];
    if (sq_table_autoindex_info(t, num, tmp, NULL, is_pk) < 0) return -1;
    return tmp[0];
}
static int sq_find_autoindex(SqDb *db, const char *name, int want_temp, const char *schema, SqTable **out_t, int *out_num) {
    if (!db || !name) return 0;
    const char *lname = sq_name_local(name);
    if (strncmp(lname, "sqlite_autoindex_", 17)) return 0;
    const char *rest = lname + 17;
    const char *us = strrchr(rest, '_');
    if (!us || us == rest || !us[1]) return 0;
    int num = 0;
    for (const char *q = us + 1; *q; q++) { if (*q < '0' || *q > '9') return 0; num = num * 10 + (*q - '0'); if (num > 100000) return 0; }
    if (num < 1) return 0;
    size_t tl = (size_t)(us - rest);
    size_t sl = schema ? strlen(schema) : 0;
    int npass = (want_temp < 0 && !schema) ? 3 : 1;
    for (int pass = 0; pass < npass; pass++) {
        for (int i = 0; i < db->ntables; i++) {
            SqTable *t = db->tables[i];
            if (!t || !t->name) continue;
            const char *dot = strchr(t->name, '.');
            if (schema) {
                if (!dot || (size_t)(dot - t->name) != sl || strncasecmp(t->name, schema, sl) || t->temp) continue;
            } else if (npass > 1) {
                if (pass == 0 && !(t->temp && !dot)) continue;
                if (pass == 1 && !(!t->temp && !dot)) continue;
                if (pass == 2 && !(!t->temp && dot)) continue;
            } else {
                if (dot) continue;
                if (want_temp >= 0 && t->temp != want_temp) continue;
            }
            const char *loc = sq_name_local(t->name);
            if (strlen(loc) != tl || strncasecmp(loc, rest, tl)) continue;
            if (num <= sq_table_autoindex_count(t)) {
                if (out_t) *out_t = t; if (out_num) *out_num = num; return 1;
            }
        }
    }
    return 0;
}
static int sq_master_ent_match(const char *nm, int is_temp, int want_temp, const char *schema) {
    if (!nm || is_temp != want_temp || sq_is_master_name(nm) || !strncmp(nm, "__", 2)) return 0;
    const char *d = strchr(nm, '.');
    if (schema) { size_t sl = strlen(schema); return d && (size_t)(d - nm) == sl && !strncasecmp(nm, schema, sl); }
    return d == NULL;
}
static const char *sq_master_local_name(const char *schema, const char *nm) {
    if (!schema || !nm) return nm;
    size_t sl = strlen(schema);
    return (!strncasecmp(nm, schema, sl) && nm[sl] == '.') ? nm + sl + 1 : nm;
}
static void sq_master_remove(SqDb *db) {
    if (!db) return;
    sq_db_remove_table(db, "sqlite_master"); sq_db_remove_table(db, "sqlite_schema");
    sq_db_remove_table(db, "sqlite_temp_master"); sq_db_remove_table(db, "sqlite_temp_schema");
    sq_db_remove_table(db, "temp.sqlite_master"); sq_db_remove_table(db, "temp.sqlite_schema");
    for (int si = 0; si < db->nschemas; si++) {
        char bn[160]; snprintf(bn, sizeof(bn), "%s.sqlite_master", db->schemas[si].name); sq_db_remove_table(db, bn);
        snprintf(bn, sizeof(bn), "%s.sqlite_schema", db->schemas[si].name); sq_db_remove_table(db, bn);
    }
    db->master_active = 0;
}
static void sq_master_build_one(SqDb *db, int want_temp, const char *schema, const char *mname, const char *sname) {
    SqTable *mt = sq_add_table(db, mname);
    mt->ncol = 5;
    mt->cols = (SqCol *)sq_calloc(5, sizeof(SqCol));
    const char *cn[5] = {"type","name","tbl_name","rootpage","sql"};
    const char *ct[5] = {"TEXT","TEXT","TEXT","INT","TEXT"};
    for (int i = 0; i < 5; i++) { mt->cols[i].name = xstrdup(cn[i]); mt->cols[i].type = xstrdup(ct[i]); sqval_null(&mt->cols[i].def); }
    int cap = db->ntables + db->nviews + db->nindexes + db->ntriggers + 8;
    SqMasterEnt *ents = (SqMasterEnt *)sq_calloc((size_t)cap, sizeof(SqMasterEnt));
    int ne = 0, seqp = 0;
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (!t || !sq_master_ent_match(t->name, t->temp, want_temp, schema)) continue;
        if (ne < cap) { ents[ne].order = t->order ? t->order : seqp; ents[ne].kind = 0; ents[ne].ptr = t; ne++; }
        seqp++;
    }
    for (int i = 0; i < db->nviews; i++) if (sq_master_ent_match(db->views[i].name, db->views[i].temp, want_temp, schema) && ne < cap) { ents[ne].order = db->views[i].order ? db->views[i].order : seqp; ents[ne].kind = 1; ents[ne].ptr = &db->views[i]; ne++; seqp++; }
    for (int i = 0; i < db->nindexes; i++) if (sq_master_ent_match(db->indexes[i].name, db->indexes[i].temp, want_temp, schema) && ne < cap) { ents[ne].order = db->indexes[i].order ? db->indexes[i].order : seqp; ents[ne].kind = 2; ents[ne].ptr = &db->indexes[i]; ne++; seqp++; }
    for (int i = 0; i < db->ntriggers; i++) if (sq_master_ent_match(db->triggers[i].name, db->triggers[i].temp, want_temp, schema) && ne < cap) { ents[ne].order = db->triggers[i].order ? db->triggers[i].order : seqp; ents[ne].kind = 3; ents[ne].ptr = &db->triggers[i]; ne++; seqp++; }
    qsort(ents, (size_t)ne, sizeof(SqMasterEnt), sq_master_cmp);
    int root = 2;
    for (int e = 0; e < ne; e++) {
        const char *ty = NULL, *name = NULL, *tbl = NULL, *sql = NULL;
        int rp = 0;
        if (ents[e].kind == 0) {
            SqTable *t = (SqTable *)ents[e].ptr; ty = "table"; name = sq_master_local_name(schema, t->name); tbl = name; rp = root++; sql = t->sql;
            if (!sql) { char *b = (char *)xmalloc(strlen(name) + 32); sprintf(b, "CREATE TABLE %s", name); sql = b; }
        } else if (ents[e].kind == 1) {
            SqView *v = (SqView *)ents[e].ptr; ty = "view"; name = sq_master_local_name(schema, v->name); tbl = name; sql = v->sql;
        } else if (ents[e].kind == 2) {
            SqIndex *ix = (SqIndex *)ents[e].ptr; ty = "index"; name = sq_master_local_name(schema, ix->name); tbl = sq_master_local_name(schema, ix->table); rp = root++; sql = ix->sql;
        } else {
            SqTrigger *tr = (SqTrigger *)ents[e].ptr; ty = "trigger"; name = sq_master_local_name(schema, tr->name); tbl = sq_master_local_name(schema, tr->table); sql = tr->sql;
        }
        SqRow *row = sq_row_new(5);
        sqval_text(&row->vals[0], ty ? ty : "", -1);
        sqval_text(&row->vals[1], name ? name : "", -1);
        sqval_text(&row->vals[2], tbl ? tbl : "", -1);
        sqval_int(&row->vals[3], rp);
        if (sql) sqval_text(&row->vals[4], sql, -1); else sqval_null(&row->vals[4]);
        if (ents[e].kind == 0 && !((SqTable *)ents[e].ptr)->sql) free((void *)sql);
        sq_table_append(mt, row);
        if (ents[e].kind == 0) {
            SqTable *at = (SqTable *)ents[e].ptr;
            int nai = sq_table_autoindex_count(at);
            for (int ai = 1; ai <= nai; ai++) {
                int ispk = 0;
                sq_table_autoindex_info(at, ai, NULL, NULL, &ispk);
                if (at->wr && ispk) continue;
                char ixname[256];
                const char *anm = sq_master_local_name(schema, at->name);
                snprintf(ixname, sizeof(ixname), "sqlite_autoindex_%s_%d", anm, ai);
                SqRow *ar = sq_row_new(5);
                sqval_text(&ar->vals[0], "index", -1); sqval_text(&ar->vals[1], ixname, -1); sqval_text(&ar->vals[2], anm, -1);
                sqval_int(&ar->vals[3], root++);
                sqval_null(&ar->vals[4]);
                sq_table_append(mt, ar);
            }
        }
    }
    free(ents);
    if (db->ntables + 1 > db->cap) {
        db->cap = db->cap ? db->cap * 2 : 8;
        db->tables = (SqTable **)xrealloc(db->tables, sizeof(SqTable *) * (size_t)db->cap);
    }
    SqTable *sc = sq_table_clone(mt);
    free(sc->name); sc->name = xstrdup(sname);
    db->tables[db->ntables++] = sc;
}
static void sq_master_materialize(SqDb *db) {
    if (!db || sq_find_table(db, "sqlite_master")) return;
    sq_master_build_one(db, 0, NULL, "sqlite_master", "sqlite_schema");
    sq_master_build_one(db, 1, NULL, "sqlite_temp_master", "sqlite_temp_schema");
    sq_master_build_one(db, 1, NULL, "temp.sqlite_master", "temp.sqlite_schema");
    for (int si = 0; si < db->nschemas; si++) {
        char mn[160], sn[160];
        snprintf(mn, sizeof(mn), "%s.sqlite_master", db->schemas[si].name);
        snprintf(sn, sizeof(sn), "%s.sqlite_schema", db->schemas[si].name);
        sq_master_build_one(db, 0, db->schemas[si].name, mn, sn);
    }
}
static void sq_func_free(SqFunc *f) {
    while (f) { SqFunc *n = f->next; free(f->name); free(f); f = n; }
}

/* ---------- persistence ---------- */
static int sq_replay_ddl_obj(SqDb *db, const char *sql, int kind, int order, const char *schema);
static void sq_table_load_checks(SqTable *t);
static void sq_table_load_generated(SqTable *t);
static void sq_table_load_fks(SqTable *t);
static void sq_table_restore_fts(SqTable *t);
typedef struct { char *sql; int len; int order; } SqReplayEnt;
static void sq_put_u32(FILE *fp, uint32_t v) { fwrite(&v, 4, 1, fp); }
static void sq_put_i64(FILE *fp, long long v) { fwrite(&v, 8, 1, fp); }
static int sq_get_u32(FILE *fp, uint32_t *v) { return fread(v, 4, 1, fp) == 1; }
static int sq_get_i64(FILE *fp, long long *v) { return fread(v, 8, 1, fp) == 1; }
static void sq_put_str(FILE *fp, const char *s, int len) {
    sq_put_u32(fp, (uint32_t)len);
    if (len > 0 && s) fwrite(s, 1, (size_t)len, fp);
}
static char *sq_get_str(FILE *fp, int *outlen) {
    uint32_t n = 0;
    if (!sq_get_u32(fp, &n) || n > 64u * 1024u * 1024u) return NULL;
    char *s = (char *)malloc((size_t)n + 1);
    if (!s) return NULL;
    if (n > 0 && fread(s, 1, n, fp) != n) { free(s); return NULL; }
    s[n] = 0; if (outlen) *outlen = (int)n; return s;
}
static void sq_put_val(FILE *fp, const SqVal *v) {
    sq_put_u32(fp, (uint32_t)v->t);
    if (v->t == SQ_INT) sq_put_i64(fp, v->i);
    else if (v->t == SQ_REAL) fwrite(&v->r, 8, 1, fp);
    else if (v->t == SQ_TEXT) sq_put_str(fp, v->s, v->len);
    else if (v->t == SQ_BLOB) { sq_put_u32(fp, (uint32_t)v->len); if (v->len > 0) fwrite(v->b, 1, (size_t)v->len, fp); }
}
static int sq_get_val(FILE *fp, SqVal *v) {
    memset(v, 0, sizeof(*v));
    uint32_t vt = 0;
    if (!sq_get_u32(fp, &vt) || vt > 4) return 0;
    if (vt == SQ_INT) { long long x = 0; if (!sq_get_i64(fp, &x)) return 0; sqval_int(v, x); }
    else if (vt == SQ_REAL) { double d = 0; if (fread(&d, 8, 1, fp) != 1) return 0; sqval_real(v, d); }
    else if (vt == SQ_TEXT) { int l = 0; char *t = sq_get_str(fp, &l); if (!t) return 0; sqval_text(v, t, l); free(t); }
    else if (vt == SQ_BLOB) {
        uint32_t bl = 0; if (!sq_get_u32(fp, &bl) || bl > 256u * 1024u * 1024u) return 0;
        unsigned char *b = (unsigned char *)malloc((size_t)bl + 1); if (!b) return 0;
        if (bl > 0 && fread(b, 1, bl, fp) != bl) { free(b); return 0; }
        b[bl] = 0; sqval_blob(v, b, (int)bl); free(b);
    } else sqval_null(v);
    return 1;
}
static int sq_save_sel(const char *name, const char *prefix) {
    if (!name) return 0;
    if (!prefix) return !strchr(name, '.');
    size_t pl = strlen(prefix);
    return !strncmp(name, prefix, pl) && name[pl] && !strchr(name + pl, '.');
}
static const char *sq_save_local_name(const char *name, const char *prefix) {
    if (!prefix) return name;
    const char *d = strchr(name, '.');
    return d ? d + 1 : name;
}
static int sq_db_save_scope(SqDb *db, const char *path, const char *prefix) {
    if (!db || db->loading || !path || !path[0] || !strcmp(path, ":memory:")) return 1;
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    fwrite("CJSCSQL1", 1, 8, fp);
    int nt = 0;
    for (int ti = 0; ti < db->ntables; ti++) if (!db->tables[ti]->temp && sq_save_sel(db->tables[ti]->name, prefix)) nt++;
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        const char *wn = sq_save_local_name(t->name, prefix);
        int nl = (int)strlen(wn); sq_put_str(fp, wn, nl);
        sq_put_u32(fp, (uint32_t)t->ncol); sq_put_i64(fp, t->seq);
        for (int ci = 0; ci < t->ncol; ci++) {
            SqCol *c = &t->cols[ci];
            sq_put_str(fp, c->name, (int)strlen(c->name));
            sq_put_str(fp, c->type ? c->type : "", c->type ? (int)strlen(c->type) : 0);
            sq_put_u32(fp, (uint32_t)(c->pk | (c->notnull << 1) | (c->unique << 2) | (c->autoincrement << 3) | (c->pk_desc << 4)));
        }
        sq_put_u32(fp, (uint32_t)t->nrow);
        for (int ri = 0; ri < t->nrow; ri++) {
            SqRow *r = t->rows[ri];
            for (int ci = 0; ci < t->ncol; ci++) sq_put_val(fp, &r->vals[ci]);
        }
    }
    fwrite("CJSCDDL2", 1, 8, fp);
    int s_uv = db->user_version, s_aid = db->application_id, s_sv = db->schema_version;
    if (prefix) {
        for (int si = 0; si < db->nschemas; si++) {
            SqSchema *sc = &db->schemas[si];
            if (sc->name && !strncmp(prefix, sc->name, strlen(sc->name)) && prefix[strlen(sc->name)] == '.') {
                s_uv = sc->user_version; s_aid = sc->application_id; s_sv = sc->schema_version; break;
            }
        }
    }
    sq_put_u32(fp, (uint32_t)db->schema_seq);
    sq_put_u32(fp, (uint32_t)s_sv);
    sq_put_u32(fp, (uint32_t)s_uv);
    sq_put_u32(fp, (uint32_t)s_aid);
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)t->temp); sq_put_u32(fp, (uint32_t)t->order);
        sq_put_str(fp, t->sql ? t->sql : "", t->sql ? (int)strlen(t->sql) : 0);
        sq_put_u32(fp, (uint32_t)t->ncol);
        for (int ci = 0; ci < t->ncol; ci++) {
            sq_put_u32(fp, (uint32_t)(t->cols[ci].has_default ? 1 : 0));
            if (t->cols[ci].has_default) sq_put_val(fp, &t->cols[ci].def);
        }
    }
    int nv = 0, ni = 0, ntr = 0;
    for (int i = 0; i < db->nviews; i++) if (!db->views[i].temp && db->views[i].sql && sq_save_sel(db->views[i].name, prefix)) nv++;
    for (int i = 0; i < db->nindexes; i++) if (!db->indexes[i].temp && db->indexes[i].sql && sq_save_sel(db->indexes[i].name, prefix)) ni++;
    for (int i = 0; i < db->ntriggers; i++) if (!db->triggers[i].temp && db->triggers[i].sql && sq_save_sel(db->triggers[i].name, prefix)) ntr++;
    sq_put_u32(fp, (uint32_t)nv);
    for (int i = 0; i < db->nviews; i++) {
        SqView *v = &db->views[i]; if (v->temp || !v->sql || !sq_save_sel(v->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)v->order); sq_put_str(fp, v->sql, (int)strlen(v->sql));
    }
    sq_put_u32(fp, (uint32_t)ni);
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *x = &db->indexes[i]; if (x->temp || !x->sql || !sq_save_sel(x->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)x->order); sq_put_str(fp, x->sql, (int)strlen(x->sql));
    }
    sq_put_u32(fp, (uint32_t)ntr);
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *x = &db->triggers[i]; if (x->temp || !x->sql || !sq_save_sel(x->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)x->order); sq_put_str(fp, x->sql, (int)strlen(x->sql));
    }
    fwrite("CJSCCONS1", 1, 8, fp);
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)t->ncons);
        for (int q = 0; q < t->ncons; q++) {
            sq_put_u32(fp, (uint32_t)t->cons[q].is_pk);
            sq_put_u32(fp, (uint32_t)t->cons[q].ncols);
            for (int k = 0; k < t->cons[q].ncols; k++) sq_put_u32(fp, (uint32_t)t->cons[q].cols[k]);
        }
    }
    fwrite("CJSCColl1", 1, 8, fp);
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        for (int ci = 0; ci < t->ncol; ci++) {
            const char *cl = t->cols[ci].coll ? t->cols[ci].coll : "";
            sq_put_str(fp, cl, (int)strlen(cl));
        }
    }
    fwrite("CJSCRowid1", 1, 8, fp);
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        for (int ri = 0; ri < t->nrow; ri++) sq_put_i64(fp, t->rows[ri]->rowid);
    }
    fwrite("CJSCWR1", 1, 8, fp);
    sq_put_u32(fp, (uint32_t)nt);
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (t->temp || !sq_save_sel(t->name, prefix)) continue;
        sq_put_u32(fp, (uint32_t)((t->wr ? 1 : 0) | (t->strict ? 2 : 0)));
    }
    fwrite("CJSCJM1", 1, 8, fp);
    {
        const char *jmod = (db->journal_mode[0] ? db->journal_mode : "delete");
        sq_put_str(fp, jmod, (int)strlen(jmod));
    }
    int wok = !ferror(fp);
    fclose(fp);
    return wok;
}
static int sq_db_save(SqDb *db) {
    if (!db || db->loading || !db->path || !strcmp(db->path, ":memory:") || !db->path[0]) return 1;
    if (!sq_db_save_scope(db, db->path, NULL)) return 0;
    for (int i = 0; i < db->nschemas; i++) {
        SqSchema *sc = &db->schemas[i];
        if (!sc->name || !sc->path || !sc->path[0] || !strcmp(sc->path, ":memory:")) continue;
        size_t nl = strlen(sc->name); char *pre = (char *)xmalloc(nl + 2);
        memcpy(pre, sc->name, nl); pre[nl] = '.'; pre[nl + 1] = 0;
        int ok = sq_db_save_scope(db, sc->path, pre);
        free(pre);
        if (!ok) return 0;
    }
    return 1;
}
static int sq_read_replay_list(FILE *fp, SqReplayEnt **out, int *outn) {
    *out = NULL; *outn = 0;
    uint32_t n = 0;
    if (!sq_get_u32(fp, &n) || n > 100000) return 0;
    SqReplayEnt *arr = n ? (SqReplayEnt *)xmalloc(sizeof(SqReplayEnt) * (size_t)n) : NULL;
    if (n) memset(arr, 0, sizeof(SqReplayEnt) * (size_t)n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t ord = 0;
        if (!sq_get_u32(fp, &ord)) { for (uint32_t j = 0; j < i; j++) free(arr[j].sql); free(arr); return 0; }
        int len = 0; char *sql = sq_get_str(fp, &len);
        if (!sql) { for (uint32_t j = 0; j < i; j++) free(arr[j].sql); free(arr); return 0; }
        arr[i].sql = sql; arr[i].len = len; arr[i].order = (int)ord;
    }
    *out = arr; *outn = (int)n; return 1;
}
static void sq_replay_list_free(SqReplayEnt *arr, int n) {
    if (!arr) return;
    for (int i = 0; i < n; i++) free(arr[i].sql);
    free(arr);
}
static int sq_db_load(SqDb *db) {
    if (!db || !db->path || !strcmp(db->path, ":memory:") || !db->path[0]) return 1;
    FILE *fp = fopen(db->path, "rb");
    if (!fp) return 1;
    char magic[8]; size_t got = fread(magic, 1, 8, fp);
    if (got == 0) { fclose(fp); return 1; }
    if (got != 8 || memcmp(magic, "CJSCSQL1", 8) != 0) { fclose(fp); return 0; }
    uint32_t nt = 0;
    if (!sq_get_u32(fp, &nt) || nt > 100000) { fclose(fp); return 0; }
    for (uint32_t ti = 0; ti < nt; ti++) {
        int nlen = 0; char *tn = sq_get_str(fp, &nlen);
        if (!tn) { fclose(fp); return 0; }
        uint32_t nc = 0; long long seq = 0;
        if (!sq_get_u32(fp, &nc) || !sq_get_i64(fp, &seq) || nc > 10000) { free(tn); fclose(fp); return 0; }
        SqTable *t = sq_add_table(db, tn); free(tn);
        t->ncol = (int)nc; t->seq = seq;
        t->cols = (SqCol *)xmalloc(sizeof(SqCol) * (nc ? nc : 1)); memset(t->cols, 0, sizeof(SqCol) * (nc ? nc : 1));
        for (uint32_t ci = 0; ci < nc; ci++) {
            t->cols[ci].name = sq_get_str(fp, NULL);
            t->cols[ci].type = sq_get_str(fp, NULL);
            uint32_t fl = 0; if (!sq_get_u32(fp, &fl)) { fclose(fp); return 0; }
            t->cols[ci].pk = fl & 1; t->cols[ci].notnull = (fl >> 1) & 1; t->cols[ci].unique = (fl >> 2) & 1; t->cols[ci].autoincrement = (fl >> 3) & 1; t->cols[ci].pk_desc = (fl >> 4) & 1;
            if (!t->cols[ci].name || !t->cols[ci].type) { fclose(fp); return 0; }
        }
        uint32_t nr = 0; if (!sq_get_u32(fp, &nr) || nr > 10000000) { fclose(fp); return 0; }
        for (uint32_t ri = 0; ri < nr; ri++) {
            SqRow *r = sq_row_new((int)nc);
            r->rowid = (long long)ri + 1;
            for (uint32_t ci = 0; ci < nc; ci++) {
                if (!sq_get_val(fp, &r->vals[ci])) { sq_row_free(r, (int)nc); fclose(fp); return 0; }
            }
            sq_table_append(t, r);
        }
    }
    int nextc = fgetc(fp);
    if (nextc == EOF) { fclose(fp); return 1; }
    ungetc(nextc, fp);
    char em[8];
    if (fread(em, 1, 8, fp) != 8 || memcmp(em, "CJSCDDL2", 8) != 0) { fclose(fp); return 0; }
    uint32_t seq = 0, ver = 0, uv = 0, aid = 0, nmt = 0;
    if (!sq_get_u32(fp, &seq) || !sq_get_u32(fp, &ver) || !sq_get_u32(fp, &uv) || !sq_get_u32(fp, &aid) || !sq_get_u32(fp, &nmt) || nmt != nt) { fclose(fp); return 0; }
    SqReplayEnt *rv = NULL, *ri = NULL, *rt = NULL; int nrv = 0, nri = 0, nrt = 0;
    for (uint32_t ti = 0; ti < nt; ti++) {
        SqTable *t = db->tables[ti];
        uint32_t tp = 0, ord = 0, dnc = 0;
        char *sql = NULL; int slen = 0;
        if (!sq_get_u32(fp, &tp) || !sq_get_u32(fp, &ord)) goto load_ext_fail;
        sql = sq_get_str(fp, &slen);
        if (!sql) goto load_ext_fail;
        if (!sq_get_u32(fp, &dnc) || dnc != (uint32_t)t->ncol) { free(sql); goto load_ext_fail; }
        free(t->sql); t->sql = slen > 0 ? sql : NULL; if (slen == 0) free(sql);
        if (t->sql && strcasestr(t->sql, "VIRTUAL") && strcasestr(t->sql, "fts5")) t->fts = 1;
        t->temp = (int)tp; t->order = (int)ord;
        for (uint32_t ci = 0; ci < dnc; ci++) {
            uint32_t hd = 0;
            if (!sq_get_u32(fp, &hd)) goto load_ext_fail;
            if (hd) {
                SqVal v;
                if (!sq_get_val(fp, &v)) goto load_ext_fail;
                t->cols[ci].has_default = 1; t->cols[ci].def = v;
            }
        }
    }
    if (!sq_read_replay_list(fp, &rv, &nrv)) goto load_ext_fail;
    if (!sq_read_replay_list(fp, &ri, &nri)) goto load_ext_fail;
    if (!sq_read_replay_list(fp, &rt, &nrt)) goto load_ext_fail;
    {
        char cm[8]; size_t cg = fread(cm, 1, 8, fp);
        if (cg == 8 && memcmp(cm, "CJSCCONS1", 8) == 0) {
            uint32_t ntc = 0;
            if (!sq_get_u32(fp, &ntc) || ntc != nt) goto load_ext_fail;
            for (uint32_t ti = 0; ti < nt; ti++) {
                SqTable *t = db->tables[ti];
                uint32_t nc = 0;
                if (!sq_get_u32(fp, &nc) || nc > 100000) goto load_ext_fail;
                if (nc > 0) {
                    t->cons = (SqTableCons *)sq_calloc((size_t)nc, sizeof(SqTableCons));
                    t->ncons = 0; t->concap = (int)nc;
                    for (uint32_t q = 0; q < nc; q++) {
                        uint32_t ipk = 0, ncl = 0;
                        if (!sq_get_u32(fp, &ipk) || !sq_get_u32(fp, &ncl) || ncl > 10000) goto load_ext_fail;
                        t->cons[q].is_pk = (int)ipk; t->cons[q].ncols = (int)ncl;
                        if (ncl > 0) {
                            t->cons[q].cols = (int *)xmalloc(sizeof(int) * (size_t)ncl);
                            for (uint32_t k = 0; k < ncl; k++) {
                                uint32_t cv = 0;
                                if (!sq_get_u32(fp, &cv) || cv > (uint32_t)t->ncol) goto load_ext_fail;
                                t->cons[q].cols[k] = (int)cv;
                            }
                        }
                        t->ncons = (int)q + 1;
                    }
                }
            }
        } else if (cg != 0 && cg != 8) goto load_ext_fail;
        else if (cg == 8) goto load_ext_fail;
        if (cg == 8) {
            char lm[8]; size_t lg = fread(lm, 1, 8, fp);
            if (lg == 8 && memcmp(lm, "CJSCColl1", 8) == 0) {
                uint32_t ntc = 0;
                if (!sq_get_u32(fp, &ntc) || ntc != nt) goto load_ext_fail;
                for (uint32_t ti = 0; ti < nt; ti++) {
                    SqTable *t = db->tables[ti];
                    for (int ci = 0; ci < t->ncol; ci++) {
                        char *cl = sq_get_str(fp, NULL);
                        if (!cl) goto load_ext_fail;
                        free(t->cols[ci].coll);
                        t->cols[ci].coll = cl[0] ? cl : NULL;
                        if (!cl[0]) free(cl);
                    }
                }
            } else if (lg != 0) goto load_ext_fail;
            if (lg == 8) {
                char rm[8]; size_t rg = fread(rm, 1, 8, fp);
                if (rg == 8 && memcmp(rm, "CJSCRowid1", 8) == 0) {
                    uint32_t ntr = 0;
                    if (!sq_get_u32(fp, &ntr) || ntr != nt) goto load_ext_fail;
                    for (uint32_t ti = 0; ti < nt; ti++) {
                        SqTable *t = db->tables[ti];
                        for (int ri = 0; ri < t->nrow; ri++) {
                            long long rv = 0;
                            if (!sq_get_i64(fp, &rv)) goto load_ext_fail;
                            t->rows[ri]->rowid = rv;
                        }
                    }
                    if (rg == 8) {
                        char wm[8]; size_t wg = fread(wm, 1, 8, fp);
                        if (wg == 8 && memcmp(wm, "CJSCWR1", 8) == 0) {
                            uint32_t ntw = 0;
                            if (!sq_get_u32(fp, &ntw) || ntw != nt) goto load_ext_fail;
                            for (uint32_t ti = 0; ti < nt; ti++) {
                                uint32_t fl = 0;
                                if (!sq_get_u32(fp, &fl)) goto load_ext_fail;
                                SqTable *t = db->tables[ti];
                                t->wr = (fl & 1) ? 1 : 0; t->strict = (fl & 2) ? 1 : 0;
                            }
                            char jm[8]; size_t jgm = fread(jm, 1, 8, fp);
                            if (jgm == 8 && memcmp(jm, "CJSCJM1", 8) == 0) {
                                char *jv = sq_get_str(fp, NULL);
                                if (!jv) goto load_ext_fail;
                                snprintf(db->journal_mode, sizeof(db->journal_mode), "%s", jv);
                                free(jv);
                            } else if (jgm != 0) goto load_ext_fail;
                        } else if (wg != 0) goto load_ext_fail;
                    }
                } else if (rg != 0) goto load_ext_fail;
            }
        }
    }
    fclose(fp); fp = NULL;
    db->loading = 1;
    int ok = 1;
    for (int i = 0; i < nrv && ok; i++) if (rv[i].len > 0 && !sq_replay_ddl_obj(db, rv[i].sql, 1, rv[i].order, NULL)) ok = 0;
    for (int i = 0; i < nri && ok; i++) if (ri[i].len > 0 && !sq_replay_ddl_obj(db, ri[i].sql, 2, ri[i].order, NULL)) ok = 0;
    for (int i = 0; i < nrt && ok; i++) if (rt[i].len > 0 && !sq_replay_ddl_obj(db, rt[i].sql, 3, rt[i].order, NULL)) ok = 0;
    db->loading = 0;
    if (ok) {
        db->schema_seq = (int)seq; db->schema_version = (int)ver;
        db->user_version = (int)uv; db->application_id = (int)aid;
    }
    sq_replay_list_free(rv, nrv); sq_replay_list_free(ri, nri); sq_replay_list_free(rt, nrt);
    if (!ok) {
        sq_db_clear_views(db); sq_db_clear_indexes(db); sq_db_clear_triggers(db);
        return 0;
    }
    for (int ti = 0; ti < db->ntables; ti++) { sq_table_load_generated(db->tables[ti]); sq_table_load_checks(db->tables[ti]); sq_table_load_fks(db->tables[ti]); sq_table_restore_fts(db->tables[ti]); }
    return 1;
load_ext_fail:
    if (fp) fclose(fp);
    sq_replay_list_free(rv, nrv); sq_replay_list_free(ri, nri); sq_replay_list_free(rt, nrt);
    return 0;
}
static int sq_db_append_table_ptr(SqDb *db, SqTable *t) {
    if (db->ntables + 1 > db->cap) {
        db->cap = db->cap ? db->cap * 2 : 8;
        db->tables = (SqTable **)xrealloc(db->tables, sizeof(SqTable *) * (size_t)db->cap);
    }
    db->tables[db->ntables++] = t; return 1;
}
static char *sq_qualify_obj(char *name, const char *schema) {
    if (!name || strchr(name, '.')) return name;
    size_t sl = strlen(schema), nl = strlen(name);
    char *r = (char *)xmalloc(sl + nl + 2);
    memcpy(r, schema, sl); r[sl] = '.'; memcpy(r + sl + 1, name, nl + 1); free(name); return r;
}
static void sq_attach_tmp_dispose(SqDb *tmp) {
    if (!tmp) return;
    for (int i = 0; i < tmp->nschemas; i++) { free(tmp->schemas[i].name); free(tmp->schemas[i].path); }
    free(tmp->schemas);
    sq_tables_free(tmp->tables, tmp->ntables);
    sq_tables_free(tmp->snap, tmp->nsnap);
    sq_savepoints_clear(tmp);
    sq_func_free(tmp->funcs);
    sq_db_clear_views(tmp);
    sq_db_clear_indexes(tmp);
    sq_db_clear_triggers(tmp);
    sq_tx_ddl_clear(tmp);
}
static int sq_attach_load_file(SqDb *db, const char *schema, const char *path) {
    if (!path || !path[0] || !strcmp(path, ":memory:")) return 1;
    SqDb tmp; memset(&tmp, 0, sizeof(tmp)); tmp.path = (char *)path; tmp.open = 1;
    if (!sq_db_load(&tmp)) { sq_attach_tmp_dispose(&tmp); return 0; }
    for (int i = 0; i < tmp.ntables; i++) {
        SqTable *t = tmp.tables[i];
        t->name = sq_qualify_obj(t->name, schema); t->temp = 0;
        sq_db_append_table_ptr(db, t);
    }
    free(tmp.tables); tmp.tables = NULL; tmp.ntables = 0; tmp.cap = 0;
    if (tmp.nviews) {
        db->views = (SqView *)xrealloc(db->views, sizeof(SqView) * (size_t)(db->nviews + tmp.nviews));
        for (int i = 0; i < tmp.nviews; i++) {
            SqView *v = &tmp.views[i]; v->name = sq_qualify_obj(v->name, schema); v->temp = 0;
            db->views[db->nviews++] = *v;
        }
        free(tmp.views); tmp.views = NULL; tmp.nviews = tmp.viewcap = 0;
    }
    if (tmp.nindexes) {
        db->indexes = (SqIndex *)xrealloc(db->indexes, sizeof(SqIndex) * (size_t)(db->nindexes + tmp.nindexes));
        for (int i = 0; i < tmp.nindexes; i++) {
            SqIndex *x = &tmp.indexes[i];
            x->name = sq_qualify_obj(x->name, schema); x->table = sq_qualify_obj(x->table, schema); x->temp = 0;
            db->indexes[db->nindexes++] = *x;
        }
        free(tmp.indexes); tmp.indexes = NULL; tmp.nindexes = tmp.indexcap = 0;
    }
    if (tmp.ntriggers) {
        db->triggers = (SqTrigger *)xrealloc(db->triggers, sizeof(SqTrigger) * (size_t)(db->ntriggers + tmp.ntriggers));
        for (int i = 0; i < tmp.ntriggers; i++) {
            SqTrigger *tr = &tmp.triggers[i];
            tr->name = sq_qualify_obj(tr->name, schema); tr->table = sq_qualify_obj(tr->table, schema); tr->temp = 0;
            db->triggers[db->ntriggers++] = *tr;
        }
        free(tmp.triggers); tmp.triggers = NULL; tmp.ntriggers = tmp.triggercap = 0;
    }
    for (int i = 0; i < db->nschemas; i++) {
        if (db->schemas[i].name && !strcmp(db->schemas[i].name, schema)) {
            db->schemas[i].user_version = tmp.user_version;
            db->schemas[i].application_id = tmp.application_id;
            db->schemas[i].schema_version = tmp.schema_version;
            break;
        }
    }
    sq_attach_tmp_dispose(&tmp);
    return 1;
}
static void sq_db_free(SqDb *db) {
    if (!db) return;
    for (int i = 0; i < db->nschemas; i++) { free(db->schemas[i].name); free(db->schemas[i].path); }
    free(db->schemas);
    free(db->path);
    sq_tables_free(db->tables, db->ntables);
    sq_tables_free(db->snap, db->nsnap);
    sq_savepoints_clear(db);
    sq_func_free(db->funcs);
    sq_db_clear_views(db);
    sq_db_clear_indexes(db);
    sq_db_clear_triggers(db);
    sq_tx_ddl_clear(db);
    free(db);
}

/* ---------- tokenizer ---------- */
enum { SQ_TK_EOF = 0, SQ_TK_ID = 1, SQ_TK_STR = 2, SQ_TK_INT = 3, SQ_TK_REAL = 4, SQ_TK_BLOB = 5, SQ_TK_PARAM = 6, SQ_TK_OP = 7, SQ_TK_PUNCT = 8 };
typedef struct {
    int kind;
    char *s;
    int len;
    long long i;
    double r;
    unsigned char *blob;
    int blen;
    int param_idx;
    int has_name;
    char param_prefix;
    int pos;
} SqTok;
typedef struct {
    SqTok *t;
    int n, cap;
    int err;
    char errmsg[256];
    int qcount;
} SqTokList;
static int g_sq_tok_pos = 0;
static void sq_tok_add(SqTokList *tl, SqTok tok) {
    tok.pos = g_sq_tok_pos;
    if (tl->n + 1 > tl->cap) {
        tl->cap = tl->cap ? tl->cap * 2 : 32;
        tl->t = (SqTok *)xrealloc(tl->t, sizeof(SqTok) * (size_t)tl->cap);
    }
    tl->t[tl->n++] = tok;
}
static void sq_tok_free(SqTokList *tl) {
    for (int i = 0; i < tl->n; i++) { free(tl->t[i].s); free(tl->t[i].blob); }
    free(tl->t); memset(tl, 0, sizeof(*tl));
}
static int sq_is_id_start(unsigned char c) { return isalpha(c) || c == '_' || c >= 0x80; }
static int sq_is_id_char(unsigned char c) { return isalnum(c) || c == '_' || c == '$' || c >= 0x80; }
static int sq_hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void sq_tokenize(const char *sql, SqTokList *tl) {
    memset(tl, 0, sizeof(*tl));
    const unsigned char *p = (const unsigned char *)(sql ? sql : "");
    while (*p) {
        if (isspace(*p)) { p++; continue; }
        if (p[0] == '-' && p[1] == '-') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) p++; if (*p) p += 2; continue; }
        g_sq_tok_pos = (int)(p - (const unsigned char *)(sql ? sql : ""));
        if (p[0] == 'x' || p[0] == 'X') {
            if (p[1] == '\'') {
                p += 2; Buf b; buf_init(&b);
                while (*p && *p != '\'') {
                    int h1 = sq_hexval(p[0]), h2 = sq_hexval(p[1]);
                    if (h1 < 0 || h2 < 0) { tl->err = 1; snprintf(tl->errmsg, sizeof(tl->errmsg), "malformed blob literal"); break; }
                    buf_putc(&b, (char)((h1 << 4) | h2)); p += 2;
                }
                if (*p == '\'') p++;
                SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_BLOB; tk.blen = (int)b.len; tk.blob = (unsigned char *)buf_take(&b);
                if (!tk.blob && tk.blen == 0) tk.blob = (unsigned char *)calloc(1, 1);
                sq_tok_add(tl, tk); continue;
            }
        }
        if (sq_is_id_start(*p)) {
            const unsigned char *st = p;
            while (sq_is_id_char(*p)) p++;
            int n = (int)(p - st);
            SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_ID; tk.s = (char *)malloc((size_t)n + 1);
            memcpy(tk.s, st, (size_t)n); tk.s[n] = 0; tk.len = n;
            sq_tok_add(tl, tk); continue;
        }
        if (*p == '\'' || *p == '"' || *p == '`') {
            int q = *p++;
            Buf b; buf_init(&b);
            while (*p) {
                if (*p == (unsigned char)q) {
                    if (p[1] == (unsigned char)q) { buf_putc(&b, (char)q); p += 2; continue; }
                    p++; break;
                }
                buf_putc(&b, (char)*p++);
            }
            SqTok tk; memset(&tk, 0, sizeof(tk));
            tk.kind = q == '\'' ? SQ_TK_STR : SQ_TK_ID;
            tk.len = (int)b.len; tk.s = (char *)buf_take(&b);
            if (!tk.s) { tk.s = xstrdup(""); tk.len = 0; }
            sq_tok_add(tl, tk); continue;
        }
        if (*p == '[') {
            p++; Buf b; buf_init(&b);
            while (*p && *p != ']') buf_putc(&b, (char)*p++);
            if (*p == ']') p++;
            SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_ID;
            tk.len = (int)b.len; tk.s = (char *)buf_take(&b);
            if (!tk.s) { tk.s = xstrdup(""); tk.len = 0; }
            sq_tok_add(tl, tk); continue;
        }
        if (isdigit(*p) || (*p == '.' && isdigit(p[1]))) {
            const char *st = (const char *)p;
            int isreal = 0;
            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
                p += 2; const char *hs = (const char *)p;
                while (isxdigit(*p) || (p > (const unsigned char *)hs && *p == '_' && isxdigit(p[1]))) p++;
                if (p == (const unsigned char *)hs || *p == '_' || isalpha(*p)) {
                    const unsigned char *bs = st;
                    while (isalnum(*p) || *p == '_') p++;
                    char *bt = (char *)malloc((size_t)(p - bs) + 1);
                    memcpy(bt, bs, (size_t)(p - bs)); bt[p - bs] = 0;
                    tl->err = 1; snprintf(tl->errmsg, sizeof(tl->errmsg), "unrecognized token: \"%s\"", bt);
                    free(bt); break;
                }
                char *tmp = (char *)malloc((size_t)(p - (const unsigned char *)hs) + 1);
                int tw = 0; for (const unsigned char *q = hs; q < p; q++) if (*q != '_') tmp[tw++] = (char)*q; tmp[tw] = 0;
                SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_INT; tk.i = strtoll(tmp, NULL, 16); tk.r = (double)tk.i;
                tk.len = (int)(p - (const unsigned char *)st); tk.s = (char *)malloc((size_t)tk.len + 1); memcpy(tk.s, st, (size_t)tk.len); tk.s[tk.len] = 0; free(tmp);
                sq_tok_add(tl, tk); continue;
            }
            while (isdigit(*p) || (*p == '_' && isdigit(p[1]))) p++;
            if (*p == '.') { isreal = 1; p++; while (isdigit(*p) || (*p == '_' && isdigit(p[1]))) p++; }
            if (*p == 'e' || *p == 'E') {
                isreal = 1; p++; if (*p == '+' || *p == '-') p++;
                if (!isdigit(*p)) {
                    const unsigned char *bs = st;
                    while (isalnum(*p) || *p == '_') p++;
                    char *bt = (char *)malloc((size_t)(p - bs) + 1);
                    memcpy(bt, bs, (size_t)(p - bs)); bt[p - bs] = 0;
                    tl->err = 1; snprintf(tl->errmsg, sizeof(tl->errmsg), "unrecognized token: \"%s\"", bt);
                    free(bt); break;
                }
                while (isdigit(*p) || (*p == '_' && isdigit(p[1]))) p++;
            }
            if (*p == '_' || isalpha(*p)) {
                const unsigned char *bs = st;
                while (isalnum(*p) || *p == '_') p++;
                char *bt = (char *)malloc((size_t)(p - bs) + 1);
                memcpy(bt, bs, (size_t)(p - bs)); bt[p - bs] = 0;
                tl->err = 1; snprintf(tl->errmsg, sizeof(tl->errmsg), "unrecognized token: \"%s\"", bt);
                free(bt); break;
            }
            char *tmp = (char *)malloc((size_t)(p - (const unsigned char *)st) + 1);
            int tw2 = 0; for (const unsigned char *q = st; q < p; q++) if (*q != '_') tmp[tw2++] = (char)*q; tmp[tw2] = 0;
            SqTok tk; memset(&tk, 0, sizeof(tk));
            if (isreal) { tk.kind = SQ_TK_REAL; tk.r = strtod(tmp, NULL); tk.i = (long long)tk.r; }
            else { tk.kind = SQ_TK_INT; errno = 0; char *ep = NULL; long long v = strtoll(tmp, &ep, 10); if (errno == ERANGE || (ep && *ep)) { tk.kind = SQ_TK_REAL; tk.r = strtod(tmp, NULL); tk.i = (long long)tk.r; } else { tk.i = v; tk.r = (double)v; } }
            tk.len = (int)(p - (const unsigned char *)st); tk.s = (char *)malloc((size_t)tk.len + 1); memcpy(tk.s, st, (size_t)tk.len); tk.s[tk.len] = 0;
            free(tmp); sq_tok_add(tl, tk); continue;
        }
        if (*p == '?') {
            p++;
            SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_PARAM;
            if (isdigit(*p)) { long long v = 0; while (isdigit(*p)) { v = v * 10 + (*p - '0'); p++; } tk.param_idx = (int)v; }
            else { tl->qcount++; tk.param_idx = tl->qcount; }
            sq_tok_add(tl, tk); continue;
        }
        if (*p == ':' || *p == '@' || *p == '$') {
            if (p[1] && (sq_is_id_start(p[1]) || isdigit(p[1]) || p[1] == ':')) {
                unsigned char pfx = *p; p++;
                const unsigned char *st = p;
                while (sq_is_id_char(*p) || *p == ':') p++;
                int n = (int)(p - st);
                SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_PARAM; tk.has_name = 1; tk.param_idx = 0; tk.param_prefix = (char)pfx;
                tk.s = (char *)malloc((size_t)n + 1); memcpy(tk.s, st, (size_t)n); tk.s[n] = 0; tk.len = n;
                sq_tok_add(tl, tk); continue;
            }
        }
        /* multi-char operators */
        static const char *ops[] = {"->>", "->", "||", "<=", ">=", "!=", "<>", "==", "<<", ">>", NULL};
        int matched = 0;
        for (int oi = 0; ops[oi]; oi++) {
            size_t ol = strlen(ops[oi]);
            if (!strncmp((const char *)p, ops[oi], ol)) {
                SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_OP; tk.s = xstrdup(ops[oi]); tk.len = (int)ol;
                sq_tok_add(tl, tk); p += ol; matched = 1; break;
            }
        }
        if (matched) continue;
        if (strchr("()", *p)) {
            SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = SQ_TK_PUNCT; tk.s = (char *)malloc(2); tk.s[0] = (char)*p; tk.s[1] = 0; tk.len = 1;
            sq_tok_add(tl, tk); p++; continue;
        }
        if (strchr("=<>+-*/%,.;", *p)) {
            SqTok tk; memset(&tk, 0, sizeof(tk)); tk.kind = (*p == ';' || *p == ',' || *p == '.' || *p == '(' || *p == ')') ? SQ_TK_PUNCT : SQ_TK_OP;
            tk.s = (char *)malloc(2); tk.s[0] = (char)*p; tk.s[1] = 0; tk.len = 1;
            sq_tok_add(tl, tk); p++; continue;
        }
        tl->err = 1; snprintf(tl->errmsg, sizeof(tl->errmsg), "unrecognized token: \"%c\"", *p);
        break;
    }
    g_sq_tok_pos = (int)(p - (const unsigned char *)(sql ? sql : ""));
    SqTok eof; memset(&eof, 0, sizeof(eof)); eof.kind = SQ_TK_EOF; sq_tok_add(tl, eof);
}

static char *sq_stmt_src_slice(const char *sql, SqTokList *tl, int p0, int p1) {
    if (!sql || !tl || p0 < 0 || p0 >= tl->n || p1 < 0 || p1 >= tl->n) return NULL;
    int st = tl->t[p0].pos;
    int en = tl->t[p1].pos;
    if (en < st) en = st;
    while (en > st && (sql[en - 1] == ' ' || sql[en - 1] == '\t' || sql[en - 1] == '\r' || sql[en - 1] == '\n')) en--;
    int len = en - st;
    if (len < 0) len = 0;
    char *r = (char *)xmalloc((size_t)len + 1);
    if (len > 0) memcpy(r, sql + st, (size_t)len);
    r[len] = 0; return r;
}

/* ---------- AST ---------- */
enum {
    EX_LIT = 1, EX_PARAM, EX_COL, EX_STAR, EX_UNARY, EX_BINARY,
    EX_FUNC, EX_CASE, EX_IN, EX_BETWEEN, EX_LIKE, EX_ISNULL, EX_IS, EX_CAST,
    EX_SUBQUERY, EX_EXISTS, EX_RAISE, EX_ROW, EX_ROWCOL
};
enum {
    SQ_OP_EQ = 1, SQ_OP_NE, SQ_OP_LT, SQ_OP_LE, SQ_OP_GT, SQ_OP_GE,
    SQ_OP_ADD, SQ_OP_SUB, SQ_OP_MUL, SQ_OP_DIV, SQ_OP_MOD, SQ_OP_CONCAT,
    SQ_OP_AND, SQ_OP_OR, SQ_OP_NOT, SQ_OP_NEG, SQ_OP_POS, SQ_OP_BITNOT,
    SQ_OP_BITAND, SQ_OP_BITOR, SQ_OP_SHL, SQ_OP_SHR, SQ_OP_ARROW, SQ_OP_ARROW2
};
typedef struct SqExpr SqExpr;
struct SqStmt;
static void sq_stmt_free(struct SqStmt *s);
typedef struct { SqExpr *e; int desc; int nulls; const char *coll; } SqWinOrd;
struct SqExpr {
    int kind;
    int op;
    int neg;
    int distinct;
    int star_merge;
    int rowcol, rowcols, subs_shared;
    SqVal lit;
    int pidx;
    int has_name;
    char param_prefix;
    char *name;
    char *table;
    SqExpr *a, *b, *c;
    SqExpr **args;
    int nargs;
    SqExpr **when_e;
    SqExpr **then_e;
    SqExpr *else_e;
    int ncase;
    struct SqStmt *subquery;
    /* window function OVER clause (is_window != 0) */
    int is_window;
    SqExpr **wparts;
    int nwparts;
    SqWinOrd *worder;
    int nworder;
    SqWinOrd *aorder;
    int naorder;
    int frame_unit; /* 0 default, 1 ROWS, 2 RANGE, 3 GROUPS */
    int fstart_type, fend_type; /* 0 UNBOUNDED PRECEDING, 1 N PRECEDING, 2 CURRENT ROW, 3 N FOLLOWING, 4 UNBOUNDED FOLLOWING */
    SqExpr *fstart_expr, *fend_expr;
    char *src_text;
    int frame_exclude; /* 0 NO OTHERS/default, 1 CURRENT ROW, 2 GROUP, 3 TIES */
    /* named window reference (resolved after WINDOW clause parsing) */
    char *wname;
    char *wlabel;
    int w_has_part, w_has_order, w_has_frame, w_paren_ref;
    int w_resolved, w_resolving;
    /* FILTER (WHERE expr) on aggregate/window function */
    SqExpr *filter;
    char *coll; /* COLLATE clause attached to this expression */
};
static int sq_expr_has_match(SqExpr *e) {
    if (!e) return 0;
    if (e->kind == EX_LIKE && e->op == 2) return 1;
    if (sq_expr_has_match(e->a) || sq_expr_has_match(e->b) || sq_expr_has_match(e->c)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_expr_has_match(e->args[i])) return 1;
    for (int i = 0; i < e->ncase; i++) if (sq_expr_has_match(e->when_e ? e->when_e[i] : NULL) || sq_expr_has_match(e->then_e ? e->then_e[i] : NULL)) return 1;
    if (sq_expr_has_match(e->else_e)) return 1;
    return 0;
}
static SqExpr *sq_expr_new(int kind) {
    SqExpr *e = (SqExpr *)xmalloc(sizeof(SqExpr)); memset(e, 0, sizeof(*e)); e->kind = kind; return e;
}
static void sq_expr_free(SqExpr *e) {
    if (!e) return;
    sqval_free(&e->lit);
    free(e->name); free(e->table); free(e->coll); free(e->wname); free(e->wlabel);
    sq_expr_free(e->a); sq_expr_free(e->b); sq_expr_free(e->c);
    for (int i = 0; i < e->nargs; i++) sq_expr_free(e->args[i]);
    free(e->args);
    for (int i = 0; i < e->ncase; i++) { sq_expr_free(e->when_e[i]); sq_expr_free(e->then_e[i]); }
    free(e->when_e); free(e->then_e);
    sq_expr_free(e->else_e);
    if (e->subquery && !e->subs_shared) sq_stmt_free(e->subquery);
    for (int i = 0; i < e->nwparts; i++) sq_expr_free(e->wparts[i]);
    free(e->wparts);
    for (int i = 0; i < e->nworder; i++) sq_expr_free(e->worder[i].e);
    free(e->worder);
    for (int i = 0; i < e->naorder; i++) sq_expr_free(e->aorder[i].e);
    free(e->aorder);
    sq_expr_free(e->fstart_expr); sq_expr_free(e->fend_expr);
    sq_expr_free(e->filter);
    free(e->src_text);
    free(e);
}
enum {
    ST_SELECT = 1, ST_INSERT, ST_UPDATE, ST_DELETE, ST_CREATE_TABLE,
    ST_DROP_TABLE, ST_BEGIN, ST_COMMIT, ST_ROLLBACK, ST_NOOP, ST_ALTER_TABLE,
    ST_CREATE_VIEW, ST_DROP_VIEW, ST_PRAGMA, ST_CREATE_INDEX, ST_DROP_INDEX,
    ST_CREATE_TRIGGER, ST_DROP_TRIGGER, ST_SAVEPOINT, ST_RELEASE, ST_ROLLBACK_TO, ST_ATTACH, ST_DETACH, ST_VACUUM_INTO, ST_ANALYZE, ST_REINDEX
};
typedef struct {
    SqExpr *e;
    char *alias;
} SqSelItem;
typedef struct {
    SqExpr *e;
    int desc;
    int nulls; /* 0 default, 1 FIRST, 2 LAST */
    const char *coll; /* resolved collation name, non-owning */
} SqOrder;
typedef struct {
    int left;
    int right;
    int full;
    int natural;
    int has_using;
    char **using_cols;
    int nusing;
    char *table;
    char *alias;
    struct SqStmt *derived;
    char *idx_hint;
    int not_indexed;
    SqExpr *on;
} SqJoin;
typedef struct SqCte {
    char *name;
    char **colnames;
    int ncolnames;
    struct SqStmt *query;
} SqCte;
typedef struct {
    int is_pk;
    int ncols;
    char **names;
    int *descs;
} SqConsDef;
typedef struct SqWinDef {
    char *name;
    SqExpr *spec;
} SqWinDef;
typedef struct SqStmt {
    int kind;
    SqWinDef *wdefs;
    int nwdefs;
    char *table;
    char *alias;
    char *idx_hint;
    int not_indexed;
    char *tvf_name;
    SqExpr **tvf_args;
    int ntvf_args;
    struct SqStmt *derived;
    int distinct;
    SqJoin *joins;
    int njoins, njoincap;
    struct SqStmt **compound;
    int ncompound, compoundcap;
    int *compound_all;
    int *compound_op;
    SqCte *ctes;
    int nctes;
    int is_values;
    SqSelItem *items;
    int nitems, icap;
    SqExpr **group;
    int ngroup, gcap;
    SqExpr *having;
    SqOrder *order;
    int norder, ocap;
    SqExpr *limit, *offset;
    SqExpr *where;
    /* insert */
    char **icols;
    int nic;
    SqExpr ***iexprs;
    int nirows, irowcap;
    int *irow_n;
    struct SqStmt *insert_select;
    int or_replace, or_ignore;
    int default_values;
    int upsert_nothing, has_upsert;
    char **upsert_cols;
    int nupsert_cols;
    SqExpr **upsert_exprs;
    SqExpr *upsert_where;
    char **upsert_set_cols;
    SqExpr **upsert_set_exprs;
    int nupsert_set;
    /* update */
    char **set_cols;
    SqExpr **set_exprs;
    int nset;
    char **from_tables;
    char **from_aliases;
    char **from_idx_hints;
    int *from_not_indexed;
    struct SqStmt **from_queries;
    SqExpr **from_joins;
    int *from_jtypes;
    int nfrom;
    int returning;
    /* alter table */
    int alter_action; /* 1 RENAME TO, 2 ADD COLUMN, 3 RENAME COLUMN, 4 DROP COLUMN */
    char *alter_col;
    char *alter_type;
    char *alter_coll;
    int alter_notnull, alter_unique;
    SqExpr *alter_def;
    char *alter_gen_expr;
    int alter_gen_stored;
    /* create table */
    char **cnames;
    char **ctypes;
    char **ccoll;
    int *cpk, *cnotnull, *cunique, *cautoin, *cdef_idx, *cpk_desc;
    SqExpr **cdef_exprs;
    char **cgen_expr;
    int *cgen_stored;
    SqConsDef *pcons;
    int npcons, pconscap;
    int ncols;
    int create_as;
    struct SqStmt *as_query;
    char *src_sql;
    char **ccheck_names;
    char **ccheck_exprs;
    int *ccheck_cols;
    int ncchecks, ccheckcap;
    SqFKDef *fks;
    int nfks, fkcap;
    int create_temp;
    int create_without_rowid;
    int create_strict;
    int create_fts;
    int fts_porter;
    int fts_trigram;
    int fts_trigram_cs;
    int fts_trigram_rd;
    int fts_ascii;
    int fts_rd;
    int fts_has_cats;
    unsigned fts_cat_mask;
    unsigned fts_tchars[32], fts_seps[32];
    int n_fts_tchars, n_fts_seps;
    int fts_contentless;
    int fts_contentless_delete;
    char *fts_content;
    char *fts_content_rowid;
    int create_vocab;
    char *vocab_target;
    char *vocab_mode;
    int vocab_argc;
    int *cunidx;
    int auto_col;
    int if_not_exists, if_exists;
    int idx_unique, idx_partial;
    SqExpr *idx_partial_expr;
    char **icolls;
    int *idesc;
    SqExpr **vexprs;
    /* create view */
    struct SqStmt *view_query;
    char **vcols;
    int nvcols;
    /* pragma */
    char *pragma_arg;
    int pragma_has_arg, pragma_has_val;
    /* create trigger */
    int trig_timing, trig_event;
    char **trig_update_cols;
    int ntrig_update_cols;
    SqExpr *trig_when;
    struct SqStmt **trig_stmts;
    int ntrig_stmts;
    char *attach_path;
} SqStmt;

typedef struct {
    SqTokList tl;
    const char *src;
    int pos;
    int err;
    char errmsg[256];
} SqParser;
static SqTok *sq_cur(SqParser *p) { return p->pos < p->tl.n ? &p->tl.t[p->pos] : &p->tl.t[p->tl.n - 1]; }
static SqTok *sq_peek(SqParser *p, int off) { int i = p->pos + off; return i < p->tl.n ? &p->tl.t[i] : &p->tl.t[p->tl.n - 1]; }
static void sq_perr(SqParser *p, const char *msg) { if (!p->err) { p->err = 1; snprintf(p->errmsg, sizeof(p->errmsg), "%s", msg); } }
static const char *sq_fts_cat_names[SQ_FTS_CAT_COUNT] = {
    "Lu","Ll","Lt","Lm","Lo","Mn","Mc","Me","Nd","Nl","No",
    "Pc","Pd","Ps","Pe","Pi","Pf","Po","Sm","Sc","Sk","So",
    "Zs","Zl","Zp","Cc","Cf","Cs","Co","Cn"
};
static int sq_fts_cat_pattern(const char *nm, unsigned *bits) {
    int n = (int)strlen(nm);
    if (n == 2 && nm[1] == '*') {
        switch (nm[0]) {
        case 'L': *bits = (1u << 5) - 1u; return 1;
        case 'M': *bits = ((1u << 3) - 1u) << 5; return 1;
        case 'N': *bits = ((1u << 3) - 1u) << 8; return 1;
        case 'P': *bits = ((1u << 7) - 1u) << 11; return 1;
        case 'S': *bits = ((1u << 4) - 1u) << 18; return 1;
        case 'Z': *bits = ((1u << 3) - 1u) << 22; return 1;
        case 'C': *bits = ((1u << 5) - 1u) << 25; return 1;
        }
        return 0;
    }
    if (n == 2 && nm[0] == 'L' && nm[1] == 'C') { *bits = 7u; return 1; }
    if (n == 2) {
        for (int i = 0; i < SQ_FTS_CAT_COUNT; i++) {
            if (nm[0] == sq_fts_cat_names[i][0] && nm[1] == sq_fts_cat_names[i][1]) { *bits = 1u << i; return 1; }
        }
    }
    return 0;
}
static int sq_fts_cfg_next(const char **pp, char *out, int outsz) {
    const char *p = *pp;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (!*p) return 0;
    int n = 0;
    if (*p == '\'') {
        p++;
        while (*p) {
            if (*p == '\'') {
                if (p[1] == '\'') { if (n + 1 < outsz) out[n++] = '\''; p += 2; continue; }
                p++; break;
            }
            if (n + 1 < outsz) out[n++] = *p;
            p++;
        }
    } else {
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            if (n + 1 < outsz) out[n++] = *p;
            p++;
        }
    }
    out[n] = 0; *pp = p; return 1;
}
static int sq_fts_cfg_parse(const char *cfg, SqFtsCfg *c, char *emsg, int esz) {
    memset(c, 0, sizeof(*c));
    c->rd = 1; c->cat_mask = SQ_FTS_CAT_DEFAULT;
    const char *p = cfg ? cfg : "";
    char tok[256];
    int seen = 0;
    while (sq_fts_cfg_next(&p, tok, (int)sizeof(tok))) {
        if (!strcasecmp(tok, "porter")) { c->porter = 1; continue; }
        if (!seen) {
            seen = 1;
            if (!strcasecmp(tok, "unicode61")) { c->ascii = 0; continue; }
            if (!strcasecmp(tok, "ascii")) { c->ascii = 1; continue; }
            if (!strcasecmp(tok, "trigram")) { c->trigram = 1; continue; }
            snprintf(emsg, (size_t)esz, "no such tokenizer: %s", tok);
            return 0;
        }
        if (!strcasecmp(tok, "unicode61") && !c->ascii && !c->trigram) continue;
        if (!strcasecmp(tok, "ascii") && c->ascii && !c->trigram) continue;
        if (strchr(tok, '=') != NULL) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
        if (c->trigram) {
            if (!strcasecmp(tok, "case_sensitive") || !strcasecmp(tok, "remove_diacritics")) {
                int iscs = !strcasecmp(tok, "case_sensitive");
                char val[64];
                if (!sq_fts_cfg_next(&p, val, (int)sizeof(val))) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
                char *ep = NULL; long iv = strtol(val, &ep, 10);
                if (val[0] == 0 || (ep && *ep) || iv < 0 || iv > (iscs ? 1 : 2)) {
                    snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0;
                }
                if (iscs) c->trigram_cs = (int)iv; else c->trigram_rd = (int)iv;
                continue;
            }
            snprintf(emsg, (size_t)esz, "error in tokenizer constructor");
            return 0;
        }
        if (!strcasecmp(tok, "remove_diacritics")) {
            if (c->ascii) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
            char val[64];
            if (!sq_fts_cfg_next(&p, val, (int)sizeof(val))) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
            char *ep = NULL; long iv = strtol(val, &ep, 10);
            if (val[0] == 0 || (ep && *ep) || iv < 0 || iv > 2) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
            c->rd = (int)iv; continue;
        }
        if (!strcasecmp(tok, "tokenchars")) {
            char val[256];
            if (!sq_fts_cfg_next(&p, val, (int)sizeof(val))) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
            size_t vi = 0, vl = strlen(val);
            while (vi < vl) {
                unsigned cp = 0; size_t used = 1;
                if (!string_decode_wtf8((const unsigned char *)val + vi, vl - vi, &cp, &used)) { cp = (unsigned char)val[vi]; used = 1; }
                if (c->ascii && cp >= 0x80u) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
                if (cp) {
                    for (int i = 0; i < c->nseps; i++) if (c->seps[i] == cp) { for (int j = i + 1; j < c->nseps; j++) c->seps[j - 1] = c->seps[j]; c->nseps--; break; }
                    int dup = 0; for (int i = 0; i < c->ntchars; i++) if (c->tchars[i] == cp) dup = 1;
                    if (!dup && c->ntchars < 32) c->tchars[c->ntchars++] = cp;
                }
                vi += used;
            }
            continue;
        }
        if (!strcasecmp(tok, "separators")) {
            char val[256];
            if (!sq_fts_cfg_next(&p, val, (int)sizeof(val))) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
            size_t vi = 0, vl = strlen(val);
            while (vi < vl) {
                unsigned cp = 0; size_t used = 1;
                if (!string_decode_wtf8((const unsigned char *)val + vi, vl - vi, &cp, &used)) { cp = (unsigned char)val[vi]; used = 1; }
                if (c->ascii && cp >= 0x80u) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
                for (int i = 0; i < c->ntchars; i++) if (c->tchars[i] == cp) { for (int j = i + 1; j < c->ntchars; j++) c->tchars[j - 1] = c->tchars[j]; c->ntchars--; break; }
                int dup = 0; for (int i = 0; i < c->nseps; i++) if (c->seps[i] == cp) dup = 1;
                if (!dup && c->nseps < 32) c->seps[c->nseps++] = cp;
                vi += used;
            }
            continue;
        }
        if (!strcasecmp(tok, "categories")) {
            if (c->ascii) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
            char val[256];
            if (!sq_fts_cfg_next(&p, val, (int)sizeof(val))) { snprintf(emsg, (size_t)esz, "parse error in tokenize directive"); return 0; }
            unsigned mask = 0; char *q = val;
            while (*q) {
                while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
                if (!*q) break;
                char nm[16]; int ni = 0;
                while (*q && *q != ' ' && *q != '\t' && *q != '\r' && *q != '\n') { if (ni < 15) nm[ni++] = *q; q++; }
                nm[ni] = 0; unsigned b = 0;
                if (!sq_fts_cat_pattern(nm, &b)) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
                mask |= b;
            }
            c->has_cats = 1; c->cat_mask = mask; continue;
        }
        snprintf(emsg, (size_t)esz, "error in tokenizer constructor");
        return 0;
    }
    if (!seen) { snprintf(emsg, (size_t)esz, "error in tokenizer constructor"); return 0; }
    return 1;
}
static SqTok *sq_next(SqParser *p) { SqTok *t = sq_cur(p); if (p->pos < p->tl.n - 1) p->pos++; return t; }
static int sq_is_kw(SqTok *t, const char *kw) { return t && t->kind == SQ_TK_ID && t->s && !strcasecmp(t->s, kw); }
static int sq_accept_kw(SqParser *p, const char *kw) { if (sq_is_kw(sq_cur(p), kw)) { sq_next(p); return 1; } return 0; }
static int sq_expect_kw(SqParser *p, const char *kw) { if (sq_accept_kw(p, kw)) return 1; char m[128]; snprintf(m, sizeof(m), "near \"%s\": syntax error (expected %s)", sq_cur(p)->s ? sq_cur(p)->s : "", kw); sq_perr(p, m); return 0; }
static int sq_is_ch(SqTok *t, const char *ch) { return t && (t->kind == SQ_TK_PUNCT || t->kind == SQ_TK_OP) && t->s && !strcmp(t->s, ch); }
static int sq_accept_ch(SqParser *p, const char *ch) { if (sq_is_ch(sq_cur(p), ch)) { sq_next(p); return 1; } return 0; }
static int sq_expect_ch(SqParser *p, const char *ch) { if (sq_accept_ch(p, ch)) return 1; char m[128]; snprintf(m, sizeof(m), "near \"%s\": syntax error (expected '%s')", sq_cur(p)->s ? sq_cur(p)->s : "", ch); sq_perr(p, m); return 0; }
static char *sq_take_id(SqParser *p);
static int sq_coll_supported(const char *c) {
    return c && (!strcasecmp(c, "BINARY") || !strcasecmp(c, "NOCASE") || !strcasecmp(c, "RTRIM"));
}
static char *sq_parse_coll_name(SqParser *p) {
    char *x = sq_take_id(p);
    if (x && !sq_coll_supported(x)) {
        char m[128]; snprintf(m, sizeof(m), "no such collation sequence: %s", x);
        sq_perr(p, m); free(x); return NULL;
    }
    return x;
}
static char *sq_take_id(SqParser *p) {
    SqTok *t = sq_cur(p);
    if (!t || t->kind != SQ_TK_ID) { sq_perr(p, "near syntax error: expected identifier"); return NULL; }
    char *s = xstrdup(t->s ? t->s : ""); sq_next(p); return s;
}
static char *sq_take_alias_name(SqParser *p) {
    SqTok *t = sq_cur(p);
    if (!t || (t->kind != SQ_TK_ID && t->kind != SQ_TK_STR)) { sq_perr(p, "near syntax error: expected identifier"); return NULL; }
    char *s = xstrdup(t->s ? t->s : ""); sq_next(p); return s;
}
static char *sq_take_qname(SqParser *p) {
    char *a = sq_take_id(p); if (!a) return NULL;
    if (!sq_accept_ch(p, ".")) return a;
    char *b = sq_take_id(p); if (!b) { free(a); return NULL; }
    size_t la = strlen(a), lb = strlen(b); char *r = (char *)xmalloc(la + lb + 2);
    memcpy(r, a, la); r[la] = '.'; memcpy(r + la + 1, b, lb + 1); free(a); free(b); return r;
}
static SqExpr *sq_parse_expr(SqParser *p);
static SqStmt *sq_parse_query(SqParser *p);
static SqStmt *sq_parse_stmt(SqParser *p);

static void sq_expr_add_arg(SqExpr *e, SqExpr *a) {
    e->args = (SqExpr **)xrealloc(e->args, sizeof(SqExpr *) * (size_t)(e->nargs + 1));
    e->args[e->nargs++] = a;
}
static SqExpr *sq_make_bin(int op, SqExpr *a, SqExpr *b) {
    SqExpr *e = sq_expr_new(EX_BINARY); e->op = op; e->a = a; e->b = b; return e;
}
static SqExpr *sq_parse_unary(SqParser *p);
static int sq_parse_frame_bound(SqParser *p, SqExpr **num_out) {
    *num_out = NULL;
    if (sq_accept_kw(p, "UNBOUNDED")) {
        if (sq_accept_kw(p, "PRECEDING")) return 0;
        if (sq_accept_kw(p, "FOLLOWING")) return 4;
        sq_perr(p, "near \"UNBOUNDED\": syntax error"); return -1;
    }
    if (sq_accept_kw(p, "CURRENT")) {
        if (!sq_expect_kw(p, "ROW")) return -1;
        return 2;
    }
    SqExpr *n = sq_parse_expr(p);
    if (!n) { sq_perr(p, "near \"frame bound\": syntax error"); return -1; }
    if (sq_accept_kw(p, "PRECEDING")) { *num_out = n; return 1; }
    if (sq_accept_kw(p, "FOLLOWING")) { *num_out = n; return 3; }
    sq_expr_free(n); sq_perr(p, "near \"frame bound\": syntax error (expected PRECEDING or FOLLOWING)");
    return -1;
}
static int sq_parse_window_body(SqParser *p, SqExpr *e) {
    SqTok *t = sq_cur(p);
    if (t && t->kind == SQ_TK_ID && !sq_is_kw(t, "PARTITION") && !sq_is_kw(t, "ORDER") &&
        !sq_is_kw(t, "ROWS") && !sq_is_kw(t, "RANGE") && !sq_is_kw(t, "GROUPS") && !sq_is_ch(t, ")")) {
        char *wn = sq_take_id(p);
        if (wn) { free(e->wname); e->wname = wn; e->w_paren_ref = 1; }
    }
    if (sq_accept_kw(p, "PARTITION")) {
        sq_expect_kw(p, "BY");
        for (;;) {
            SqExpr *pe = sq_parse_expr(p);
            if (!pe) break;
            e->wparts = (SqExpr **)xrealloc(e->wparts, sizeof(SqExpr *) * (size_t)(e->nwparts + 1));
            e->wparts[e->nwparts++] = pe;
            if (!sq_accept_ch(p, ",")) break;
        }
    }
    if (sq_accept_kw(p, "ORDER")) {
        sq_expect_kw(p, "BY");
        for (;;) {
            SqWinOrd o; memset(&o, 0, sizeof(o));
            o.e = sq_parse_expr(p);
            if (!o.e) break;
            o.coll = o.e->coll;
            if (sq_accept_kw(p, "DESC")) o.desc = 1; else sq_accept_kw(p, "ASC");
            if (sq_accept_kw(p, "NULLS")) {
                if (sq_accept_kw(p, "FIRST")) o.nulls = 1;
                else if (sq_accept_kw(p, "LAST")) o.nulls = 2;
            }
            e->worder = (SqWinOrd *)xrealloc(e->worder, sizeof(SqWinOrd) * (size_t)(e->nworder + 1));
            e->worder[e->nworder++] = o;
            if (!sq_accept_ch(p, ",")) break;
        }
    }
    if (sq_accept_kw(p, "ROWS")) e->frame_unit = 1;
    else if (sq_accept_kw(p, "RANGE")) e->frame_unit = 2;
    else if (sq_accept_kw(p, "GROUPS")) e->frame_unit = 3;
    if (e->frame_unit) {
        if (sq_accept_kw(p, "BETWEEN")) {
            e->fstart_type = sq_parse_frame_bound(p, &e->fstart_expr);
            sq_expect_kw(p, "AND");
            e->fend_type = sq_parse_frame_bound(p, &e->fend_expr);
        } else {
            e->fstart_type = sq_parse_frame_bound(p, &e->fstart_expr);
            e->fend_type = 2;
        }
        if (sq_accept_kw(p, "EXCLUDE")) {
            if (sq_accept_kw(p, "CURRENT")) { sq_expect_kw(p, "ROW"); e->frame_exclude = 1; }
            else if (sq_accept_kw(p, "GROUP")) e->frame_exclude = 2;
            else if (sq_accept_kw(p, "TIES")) e->frame_exclude = 3;
            else if (sq_accept_kw(p, "NO")) { sq_expect_kw(p, "OTHERS"); e->frame_exclude = 0; }
            else { char m[128]; snprintf(m, sizeof(m), "near \"%s\": syntax error", sq_cur(p)->s ? sq_cur(p)->s : ""); sq_perr(p, m); }
        }
    }
    /* record which clauses were explicitly present in this spec */
    e->w_has_part = e->nwparts > 0;
    e->w_has_order = e->nworder > 0;
    e->w_has_frame = e->frame_unit != 0;
    return !p->err;
}
static void sq_parse_over_clause(SqParser *p, SqExpr *e) {
    e->is_window = 1;
    if (e->distinct) { sq_perr(p, "DISTINCT is not supported for window functions"); return; }
    if (!sq_expect_ch(p, "(")) return;
    sq_parse_window_body(p, e);
    sq_expect_ch(p, ")");
}
static void sq_expr_rename_col(SqExpr *e, const char *tbl, const char *oldn, const char *newn) {
    if (!e) return;
    if (e->kind == EX_COL && e->name && !strcasecmp(e->name, oldn) && (!e->table || !tbl || !strcasecmp(e->table, tbl))) {
        char *nn = xstrdup(newn); free(e->name); e->name = nn;
    }
    sq_expr_rename_col(e->a, tbl, oldn, newn);
    sq_expr_rename_col(e->b, tbl, oldn, newn);
    sq_expr_rename_col(e->c, tbl, oldn, newn);
    for (int i = 0; i < e->nargs; i++) sq_expr_rename_col(e->args ? e->args[i] : NULL, tbl, oldn, newn);
    for (int i = 0; i < e->ncase; i++) {
        sq_expr_rename_col(e->when_e ? e->when_e[i] : NULL, tbl, oldn, newn);
        sq_expr_rename_col(e->then_e ? e->then_e[i] : NULL, tbl, oldn, newn);
    }
    sq_expr_rename_col(e->else_e, tbl, oldn, newn);
    sq_expr_rename_col(e->filter, tbl, oldn, newn);
    for (int i = 0; i < e->nwparts; i++) sq_expr_rename_col(e->wparts ? e->wparts[i] : NULL, tbl, oldn, newn);
    for (int i = 0; i < e->nworder; i++) sq_expr_rename_col(e->worder[i].e, tbl, oldn, newn);
    for (int i = 0; i < e->naorder; i++) sq_expr_rename_col(e->aorder[i].e, tbl, oldn, newn);
    sq_expr_rename_col(e->fstart_expr, tbl, oldn, newn);
    sq_expr_rename_col(e->fend_expr, tbl, oldn, newn);
}
static void sq_expr_rename_table(SqExpr *e, const char *oldn, const char *newn) {
    if (!e) return;
    if (e->kind == EX_COL && e->table && !strcasecmp(e->table, oldn)) {
        char *nn = xstrdup(newn); free(e->table); e->table = nn;
    }
    sq_expr_rename_table(e->a, oldn, newn);
    sq_expr_rename_table(e->b, oldn, newn);
    sq_expr_rename_table(e->c, oldn, newn);
    for (int i = 0; i < e->nargs; i++) sq_expr_rename_table(e->args ? e->args[i] : NULL, oldn, newn);
    for (int i = 0; i < e->ncase; i++) {
        sq_expr_rename_table(e->when_e ? e->when_e[i] : NULL, oldn, newn);
        sq_expr_rename_table(e->then_e ? e->then_e[i] : NULL, oldn, newn);
    }
    sq_expr_rename_table(e->else_e, oldn, newn);
    sq_expr_rename_table(e->filter, oldn, newn);
    for (int i = 0; i < e->nwparts; i++) sq_expr_rename_table(e->wparts ? e->wparts[i] : NULL, oldn, newn);
    for (int i = 0; i < e->nworder; i++) sq_expr_rename_table(e->worder[i].e, oldn, newn);
    for (int i = 0; i < e->naorder; i++) sq_expr_rename_table(e->aorder[i].e, oldn, newn);
    sq_expr_rename_table(e->fstart_expr, oldn, newn);
    sq_expr_rename_table(e->fend_expr, oldn, newn);
}
static SqExpr *sq_expr_find_col_ref(SqExpr *e, const char *tbl, const char *col) {
    if (!e) return NULL;
    if (e->kind == EX_COL && e->name && !strcasecmp(e->name, col) && (!e->table || !tbl || !strcasecmp(e->table, tbl))) return e;
    SqExpr *r = sq_expr_find_col_ref(e->a, tbl, col);
    if (!r) r = sq_expr_find_col_ref(e->b, tbl, col);
    if (!r) r = sq_expr_find_col_ref(e->c, tbl, col);
    for (int i = 0; i < e->nargs && !r; i++) r = sq_expr_find_col_ref(e->args ? e->args[i] : NULL, tbl, col);
    for (int i = 0; i < e->ncase && !r; i++) {
        r = sq_expr_find_col_ref(e->when_e ? e->when_e[i] : NULL, tbl, col);
        if (!r) r = sq_expr_find_col_ref(e->then_e ? e->then_e[i] : NULL, tbl, col);
    }
    if (!r) r = sq_expr_find_col_ref(e->else_e, tbl, col);
    if (!r) r = sq_expr_find_col_ref(e->filter, tbl, col);
    for (int i = 0; i < e->nwparts && !r; i++) r = sq_expr_find_col_ref(e->wparts ? e->wparts[i] : NULL, tbl, col);
    for (int i = 0; i < e->nworder && !r; i++) r = sq_expr_find_col_ref(e->worder[i].e, tbl, col);
    for (int i = 0; i < e->naorder && !r; i++) r = sq_expr_find_col_ref(e->aorder[i].e, tbl, col);
    if (!r) r = sq_expr_find_col_ref(e->fstart_expr, tbl, col);
    if (!r) r = sq_expr_find_col_ref(e->fend_expr, tbl, col);
    return r;
}
static int sq_expr_refs_col(SqExpr *e, const char *tbl, const char *col) { return sq_expr_find_col_ref(e, tbl, col) != NULL; }
static SqExpr *sq_expr_dup(const SqExpr *s) {
    if (!s) return NULL;
    SqExpr *d = sq_expr_new(s->kind);
    d->op = s->op; d->neg = s->neg; d->distinct = s->distinct; d->star_merge = s->star_merge;
    d->rowcol = s->rowcol; d->rowcols = s->rowcols; d->subs_shared = s->subs_shared;
    sqval_copy(&d->lit, &s->lit);
    d->pidx = s->pidx; d->has_name = s->has_name; d->param_prefix = s->param_prefix;
    if (s->name) d->name = xstrdup(s->name);
    if (s->table) d->table = xstrdup(s->table);
    if (s->coll) d->coll = xstrdup(s->coll);
    if (s->wname) d->wname = xstrdup(s->wname);
    if (s->wlabel) d->wlabel = xstrdup(s->wlabel);
    d->a = sq_expr_dup(s->a); d->b = sq_expr_dup(s->b); d->c = sq_expr_dup(s->c);
    d->nargs = s->nargs;
    if (d->nargs > 0) { d->args = (SqExpr **)sq_calloc((size_t)d->nargs, sizeof(SqExpr *)); for (int i = 0; i < d->nargs; i++) d->args[i] = sq_expr_dup(s->args[i]); }
    d->ncase = s->ncase;
    if (d->ncase > 0) {
        d->when_e = (SqExpr **)sq_calloc((size_t)d->ncase, sizeof(SqExpr *)); d->then_e = (SqExpr **)sq_calloc((size_t)d->ncase, sizeof(SqExpr *));
        for (int i = 0; i < d->ncase; i++) { d->when_e[i] = sq_expr_dup(s->when_e[i]); d->then_e[i] = sq_expr_dup(s->then_e[i]); }
    }
    d->else_e = sq_expr_dup(s->else_e);
    d->is_window = s->is_window; d->frame_unit = s->frame_unit; d->fstart_type = s->fstart_type; d->fend_type = s->fend_type; d->frame_exclude = s->frame_exclude;
    d->w_has_part = s->w_has_part; d->w_has_order = s->w_has_order; d->w_has_frame = s->w_has_frame; d->w_paren_ref = s->w_paren_ref;
    d->nwparts = s->nwparts;
    if (d->nwparts > 0) { d->wparts = (SqExpr **)sq_calloc((size_t)d->nwparts, sizeof(SqExpr *)); for (int i = 0; i < d->nwparts; i++) d->wparts[i] = sq_expr_dup(s->wparts[i]); }
    d->nworder = s->nworder;
    if (d->nworder > 0) {
        d->worder = (SqWinOrd *)sq_calloc((size_t)d->nworder, sizeof(SqWinOrd));
        for (int i = 0; i < d->nworder; i++) { d->worder[i] = s->worder[i]; d->worder[i].e = sq_expr_dup(s->worder[i].e); d->worder[i].coll = NULL; }
    }
    d->fstart_expr = sq_expr_dup(s->fstart_expr); d->fend_expr = sq_expr_dup(s->fend_expr);
    d->filter = sq_expr_dup(s->filter);
    d->naorder = s->naorder;
    if (d->naorder > 0) {
        d->aorder = (SqWinOrd *)sq_calloc((size_t)d->naorder, sizeof(SqWinOrd));
        for (int i = 0; i < d->naorder; i++) { d->aorder[i] = s->aorder[i]; d->aorder[i].e = sq_expr_dup(s->aorder[i].e); d->aorder[i].coll = NULL; }
    }
    /* subqueries are not cloned (not valid inside window specs) */
    d->subquery = NULL;
    return d;
}
static SqWinDef *sq_find_windef(SqStmt *s, const char *name) {
    for (int i = s->nwdefs - 1; i >= 0; i--) if (s->wdefs[i].name && !strcasecmp(s->wdefs[i].name, name)) return &s->wdefs[i];
    return NULL;
}
static void sq_win_move_clauses(SqExpr *dst, SqExpr *base) {
    if (!dst->nwparts && base->nwparts) {
        dst->wparts = (SqExpr **)sq_calloc((size_t)base->nwparts, sizeof(SqExpr *));
        for (int i = 0; i < base->nwparts; i++) dst->wparts[i] = sq_expr_dup(base->wparts[i]);
        dst->nwparts = base->nwparts;
    }
    if (!dst->nworder && base->nworder) {
        dst->worder = (SqWinOrd *)sq_calloc((size_t)base->nworder, sizeof(SqWinOrd));
        for (int i = 0; i < base->nworder; i++) { dst->worder[i] = base->worder[i]; dst->worder[i].e = sq_expr_dup(base->worder[i].e); dst->worder[i].coll = NULL; }
        dst->nworder = base->nworder;
    }
    if (!dst->frame_unit && base->frame_unit) {
        dst->frame_unit = base->frame_unit; dst->fstart_type = base->fstart_type; dst->fend_type = base->fend_type; dst->frame_exclude = base->frame_exclude;
        dst->fstart_expr = sq_expr_dup(base->fstart_expr); dst->fend_expr = sq_expr_dup(base->fend_expr);
    }
}
static int sq_resolve_window_ref(SqParser *p, SqStmt *s, SqExpr *e);
static int sq_resolve_window_spec(SqParser *p, SqStmt *s, SqExpr *spec) {
    if (!spec || !spec->wname || spec->w_resolved) return 1;
    if (spec->w_resolving) { spec->w_resolved = 1; return 1; }
    char *base = xstrdup(spec->wname);
    SqWinDef *def = sq_find_windef(s, base);
    if (!def) { char m[200]; snprintf(m, sizeof(m), "no such window: %s", base); sq_perr(p, m); free(base); return 0; }
    if (def->spec == spec) { /* self reference resolves to empty base */ free(spec->wname); spec->wname = NULL; spec->w_resolved = 1; free(base); return 1; }
    int curidx = -1, baseidx = -1;
    for (int i = 0; i < s->nwdefs; i++) { if (&s->wdefs[i] == def) baseidx = i; if (s->wdefs[i].spec == spec) curidx = i; }
    int forward = curidx >= 0 && baseidx > curidx;
    if (forward) { /* forward base window reference: base spec is ignored */
        free(spec->wname); spec->wname = NULL; spec->w_resolved = 1; free(base); return 1;
    }
    if (def->spec && def->spec->w_resolving) { char m[200]; snprintf(m, sizeof(m), "circular reference in window definition: %s", base); sq_perr(p, m); free(base); return 0; }
    spec->w_resolving = 1;
    int ok = sq_resolve_window_spec(p, s, def->spec);
    if (ok && !forward && spec->w_has_part) { char m[200]; snprintf(m, sizeof(m), "cannot override PARTITION clause of window: %s", base); sq_perr(p, m); ok = 0; }
    if (ok && !forward && (spec->w_has_frame || spec->w_paren_ref) && def->spec && def->spec->frame_unit) { char m[200]; snprintf(m, sizeof(m), "cannot override frame specification of window: %s", base); sq_perr(p, m); ok = 0; }
    if (ok && !forward && spec->w_has_order && def->spec && def->spec->worder) { char m[200]; snprintf(m, sizeof(m), "cannot override ORDER BY clause of window: %s", base); sq_perr(p, m); ok = 0; }
    if (ok) sq_win_move_clauses(spec, def->spec);
    spec->w_resolving = 0;
    spec->w_resolved = 1;
    free(spec->wname); spec->wname = NULL;
    free(base);
    return ok;
}
static int sq_resolve_window_ref(SqParser *p, SqStmt *s, SqExpr *e) {
    if (!e || p->err) return !p->err;
    if (e->is_window && e->wname && !e->w_resolved) {
        if (!sq_resolve_window_spec(p, s, e)) return 0;
    }
    if (!sq_resolve_window_ref(p, s, e->a) || !sq_resolve_window_ref(p, s, e->b) || !sq_resolve_window_ref(p, s, e->c)) return 0;
    for (int i = 0; i < e->nargs; i++) if (!sq_resolve_window_ref(p, s, e->args[i])) return 0;
    for (int i = 0; i < e->ncase; i++) if (!sq_resolve_window_ref(p, s, e->when_e[i]) || !sq_resolve_window_ref(p, s, e->then_e[i])) return 0;
    if (!sq_resolve_window_ref(p, s, e->else_e)) return 0;
    if (!sq_resolve_window_ref(p, s, e->filter)) return 0;
    /* subqueries own their WINDOW scope; do not descend */
    return 1;
}
static SqExpr *sq_parse_primary_atom(SqParser *p) {
    SqTok *t = sq_cur(p);
    if (!t) { sq_perr(p, "unexpected end of input"); return NULL; }
    if (sq_is_ch(t, "(")) {
        sq_next(p);
        if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES") || sq_is_kw(sq_cur(p), "WITH")) { SqExpr *e = sq_expr_new(EX_SUBQUERY); e->subquery = sq_parse_stmt(p); sq_expect_ch(p, ")"); return e; }
        SqExpr *e = sq_parse_expr(p);
        if (sq_accept_ch(p, ",")) {
            SqExpr *row = sq_expr_new(EX_ROW);
            sq_expr_add_arg(row, e);
            for (;;) {
                sq_expr_add_arg(row, sq_parse_expr(p));
                if (sq_accept_ch(p, ",")) continue;
                sq_expect_ch(p, ")"); break;
            }
            return row;
        }
        sq_expect_ch(p, ")"); return e;
    }
    if (sq_is_kw(t, "EXISTS") && sq_is_ch(sq_peek(p, 1), "(") && (sq_is_kw(sq_peek(p, 2), "SELECT") || sq_is_kw(sq_peek(p, 2), "VALUES") || sq_is_kw(sq_peek(p, 2), "WITH"))) {
        sq_next(p); sq_next(p); SqExpr *e = sq_expr_new(EX_EXISTS); e->subquery = sq_parse_stmt(p); sq_expect_ch(p, ")"); return e;
    }
    if (t->kind == SQ_TK_INT) { SqExpr *e = sq_expr_new(EX_LIT); sqval_int(&e->lit, t->i); sq_next(p); return e; }
    if (t->kind == SQ_TK_REAL) { SqExpr *e = sq_expr_new(EX_LIT); sqval_real(&e->lit, t->r); sq_next(p); return e; }
    if (t->kind == SQ_TK_STR) { SqExpr *e = sq_expr_new(EX_LIT); sqval_text(&e->lit, t->s, t->len); sq_next(p); return e; }
    if (t->kind == SQ_TK_BLOB) { SqExpr *e = sq_expr_new(EX_LIT); sqval_blob(&e->lit, t->blob, t->blen); sq_next(p); return e; }
    if (t->kind == SQ_TK_PARAM) {
        SqExpr *e = sq_expr_new(EX_PARAM); e->pidx = t->param_idx; e->has_name = t->has_name; e->param_prefix = t->param_prefix;
        if (t->s) e->name = xstrdup(t->s);
        sq_next(p); return e;
    }
    if (sq_is_kw(t, "NULL")) { SqExpr *e = sq_expr_new(EX_LIT); sqval_null(&e->lit); sq_next(p); return e; }
    if (sq_is_kw(t, "TRUE")) { SqExpr *e = sq_expr_new(EX_LIT); sqval_int(&e->lit, 1); sq_next(p); return e; }
    if (sq_is_kw(t, "FALSE")) { SqExpr *e = sq_expr_new(EX_LIT); sqval_int(&e->lit, 0); sq_next(p); return e; }
    if (sq_is_kw(t, "CURRENT_TIMESTAMP") || sq_is_kw(t, "CURRENT_DATE") || sq_is_kw(t, "CURRENT_TIME")) {
        SqExpr *e = sq_expr_new(EX_LIT); char b[64]; time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv);
        if (sq_is_kw(t, "CURRENT_DATE")) strftime(b, sizeof(b), "%Y-%m-%d", &tmv);
        else if (sq_is_kw(t, "CURRENT_TIME")) strftime(b, sizeof(b), "%H:%M:%S", &tmv);
        else strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &tmv);
        sqval_text(&e->lit, b, -1); sq_next(p); return e;
    }
    if (sq_is_kw(t, "CAST")) {
        sq_next(p); sq_expect_ch(p, "(");
        SqExpr *e = sq_expr_new(EX_CAST); e->a = sq_parse_expr(p);
        sq_expect_kw(p, "AS");
        char *ty = sq_take_id(p);
        if (ty) { e->name = ty; if (sq_accept_ch(p, "(")) { int depth = 1; while (!p->err && depth > 0 && sq_cur(p)->kind != SQ_TK_EOF) { if (sq_accept_ch(p, "(")) depth++; else if (sq_accept_ch(p, ")")) depth--; else sq_next(p); } } }
        sq_expect_ch(p, ")");
        return e;
    }
    if (sq_is_kw(t, "CASE")) {
        sq_next(p);
        SqExpr *e = sq_expr_new(EX_CASE);
        if (!sq_is_kw(sq_cur(p), "WHEN")) e->a = sq_parse_expr(p);
        while (sq_accept_kw(p, "WHEN")) {
            SqExpr *w = sq_parse_expr(p);
            sq_expect_kw(p, "THEN");
            SqExpr *r = sq_parse_expr(p);
            e->when_e = (SqExpr **)xrealloc(e->when_e, sizeof(SqExpr *) * (size_t)(e->ncase + 1));
            e->then_e = (SqExpr **)xrealloc(e->then_e, sizeof(SqExpr *) * (size_t)(e->ncase + 1));
            e->when_e[e->ncase] = w; e->then_e[e->ncase] = r; e->ncase++;
        }
        if (sq_accept_kw(p, "ELSE")) e->else_e = sq_parse_expr(p);
        sq_expect_kw(p, "END");
        return e;
    }
    if (sq_is_kw(t, "RAISE") && sq_is_ch(sq_peek(p, 1), "(")) {
        sq_next(p); sq_next(p);
        SqExpr *e = sq_expr_new(EX_RAISE);
        if (sq_accept_kw(p, "IGNORE")) e->op = 1;
        else if (sq_accept_kw(p, "ABORT")) e->op = 2;
        else if (sq_accept_kw(p, "FAIL")) e->op = 3;
        else if (sq_accept_kw(p, "ROLLBACK")) e->op = 4;
        else { sq_perr(p, "near syntax error: expected RAISE action"); return NULL; }
        if (e->op > 1) {
            if (!sq_expect_ch(p, ",")) { sq_expr_free(e); return NULL; }
            e->a = sq_parse_expr(p);
        }
        if (!sq_expect_ch(p, ")")) { sq_expr_free(e); return NULL; }
        return e;
    }
    if (t->kind == SQ_TK_ID) {
        char *name = xstrdup(t->s ? t->s : ""); sq_next(p);
        if (sq_accept_ch(p, ".")) {
            SqTok *nt = sq_cur(p);
            if (sq_is_ch(nt, "*")) { sq_next(p); SqExpr *e = sq_expr_new(EX_STAR); e->table = name; return e; }
            char *col = sq_take_id(p);
            SqExpr *e = sq_expr_new(EX_COL); e->table = name; e->name = col; return e;
        }
        if (sq_accept_ch(p, "(")) {
            SqExpr *e = sq_expr_new(EX_FUNC); e->name = name;
            if (!sq_accept_ch(p, ")")) {
                if (sq_accept_kw(p, "DISTINCT")) {
                    e->distinct = 1;
                    if (sq_is_ch(sq_cur(p), "*")) { sq_perr(p, "near \"*\": syntax error"); sq_expr_free(e); return NULL; }
                }
                for (;;) {
                    if (sq_is_ch(sq_cur(p), "*")) { sq_next(p); sq_expr_add_arg(e, sq_expr_new(EX_STAR)); }
                    else sq_expr_add_arg(e, sq_parse_expr(p));
                    if (sq_accept_kw(p, "ORDER")) {
                        sq_expect_kw(p, "BY");
                        for (;;) {
                            SqWinOrd o; memset(&o, 0, sizeof(o));
                            o.e = sq_parse_expr(p);
                            if (!o.e) break;
                            o.coll = o.e->coll;
                            if (sq_accept_kw(p, "DESC")) o.desc = 1; else sq_accept_kw(p, "ASC");
                            if (sq_accept_kw(p, "NULLS")) {
                                if (sq_accept_kw(p, "FIRST")) o.nulls = 1;
                                else if (sq_accept_kw(p, "LAST")) o.nulls = 2;
                            }
                            e->aorder = (SqWinOrd *)xrealloc(e->aorder, sizeof(SqWinOrd) * (size_t)(e->naorder + 1));
                            e->aorder[e->naorder++] = o;
                            if (!sq_accept_ch(p, ",")) break;
                        }
                        break;
                    }
                    if (sq_accept_ch(p, ",")) continue;
                    break;
                }
                sq_expect_ch(p, ")");
            }
            if (sq_accept_kw(p, "FILTER")) {
                if (sq_expect_ch(p, "(") && sq_expect_kw(p, "WHERE")) {
                    e->filter = sq_parse_expr(p);
                    sq_expect_ch(p, ")");
                }
            }
            if (sq_is_kw(sq_cur(p), "OVER")) {
                int ovp = p->pos;
                sq_next(p);
                if (sq_cur(p)->kind == SQ_TK_ID) { e->is_window = 1; if (e->distinct) sq_perr(p, "DISTINCT is not supported for window functions"); else e->wname = sq_take_id(p); }
                else sq_parse_over_clause(p, e);
                if (!p->err && p->pos > ovp) e->wlabel = sq_stmt_src_slice(p->src, &p->tl, ovp, p->pos);
                if (!p->err && e->naorder > 0) { char wm[200]; snprintf(wm, sizeof(wm), "ORDER BY may not be used with non-aggregate %s()", e->name ? e->name : ""); sq_perr(p, wm); }
            }
            return e;
        }
        SqExpr *e = sq_expr_new(EX_COL); e->name = name; return e;
    }
    char m[128]; snprintf(m, sizeof(m), "near \"%s\": syntax error", t->s ? t->s : "");
    sq_perr(p, m);
    return NULL;
}
static SqExpr *sq_parse_primary(SqParser *p) {
    SqExpr *e = sq_parse_primary_atom(p);
    while (e && sq_accept_kw(p, "COLLATE")) {
        char *cn = sq_parse_coll_name(p);
        if (!cn) break;
        free(e->coll); e->coll = cn;
    }
    return e;
}
static SqExpr *sq_parse_unary(SqParser *p) {
    if (sq_accept_ch(p, "-")) { SqExpr *e = sq_expr_new(EX_UNARY); e->op = SQ_OP_NEG; e->a = sq_parse_unary(p); return e; }
    if (sq_accept_ch(p, "+")) { SqExpr *e = sq_expr_new(EX_UNARY); e->op = SQ_OP_POS; e->a = sq_parse_unary(p); return e; }
    if (sq_accept_kw(p, "NOT")) { SqExpr *e = sq_expr_new(EX_UNARY); e->op = SQ_OP_NOT; e->a = sq_parse_unary(p); return e; }
    SqExpr *a = sq_parse_primary(p);
    for (;;) {
        int op = 0;
        if (sq_accept_ch(p, "->>")) op = SQ_OP_ARROW2;
        else if (sq_accept_ch(p, "->")) op = SQ_OP_ARROW;
        if (!op) break;
        SqExpr *b = sq_parse_primary(p);
        a = sq_make_bin(op, a, b);
    }
    return a;
}
static SqExpr *sq_parse_mul(SqParser *p) {
    SqExpr *a = sq_parse_unary(p);
    for (;;) {
        int op = 0;
        if (sq_accept_ch(p, "*")) op = SQ_OP_MUL;
        else if (sq_accept_ch(p, "/")) op = SQ_OP_DIV;
        else if (sq_accept_ch(p, "%")) op = SQ_OP_MOD;
        if (!op) break;
        SqExpr *b = sq_parse_unary(p); a = sq_make_bin(op, a, b);
    }
    return a;
}
static SqExpr *sq_parse_add(SqParser *p) {
    SqExpr *a = sq_parse_mul(p);
    for (;;) {
        int op = 0;
        if (sq_accept_ch(p, "+")) op = SQ_OP_ADD;
        else if (sq_accept_ch(p, "-")) op = SQ_OP_SUB;
        else if (sq_accept_ch(p, "||")) op = SQ_OP_CONCAT;
        if (!op) break;
        SqExpr *b = sq_parse_mul(p); a = sq_make_bin(op, a, b);
    }
    return a;
}
static int sq_tok_kw_at(SqParser *p, int off, const char *kw) { return sq_is_kw(sq_peek(p, off), kw); }
static SqExpr *sq_parse_cmp(SqParser *p) {
    SqExpr *a = sq_parse_add(p);
    for (;;) {
        int op = 0, neg = 0;
        if (sq_accept_ch(p, "=") || sq_accept_ch(p, "==")) op = SQ_OP_EQ;
        else if (sq_accept_ch(p, "!=") || sq_accept_ch(p, "<>")) op = SQ_OP_NE;
        else if (sq_accept_ch(p, "<=")) op = SQ_OP_LE;
        else if (sq_accept_ch(p, ">=")) op = SQ_OP_GE;
        else if (sq_accept_ch(p, "<")) op = SQ_OP_LT;
        else if (sq_accept_ch(p, ">")) op = SQ_OP_GT;
        if (op) { SqExpr *b = sq_parse_add(p); a = sq_make_bin(op, a, b); continue; }
        if (sq_accept_kw(p, "IS")) {
            if (sq_accept_kw(p, "NOT")) neg = 1;
            if (sq_accept_kw(p, "DISTINCT")) {
                if (!sq_expect_kw(p, "FROM")) break;
                neg = neg ? 0 : 1;
                SqExpr *b = sq_parse_add(p); SqExpr *e = sq_expr_new(EX_IS); e->a = a; e->b = b; e->neg = neg; a = e; continue;
            }
            if (sq_accept_kw(p, "NULL")) { SqExpr *e = sq_expr_new(EX_ISNULL); e->a = a; e->neg = neg; a = e; continue; }
            SqExpr *b = sq_parse_add(p); SqExpr *e = sq_expr_new(EX_IS); e->a = a; e->b = b; e->neg = neg; a = e; continue;
        }
        if (sq_accept_kw(p, "ISNULL")) { SqExpr *e = sq_expr_new(EX_ISNULL); e->a = a; e->neg = 0; a = e; continue; }
        if (sq_accept_kw(p, "NOTNULL")) { SqExpr *e = sq_expr_new(EX_ISNULL); e->a = a; e->neg = 1; a = e; continue; }
        if (sq_tok_kw_at(p, 0, "NOT") && sq_tok_kw_at(p, 1, "NULL")) {
            sq_next(p); sq_next(p);
            SqExpr *e = sq_expr_new(EX_ISNULL); e->a = a; e->neg = 1; a = e; continue;
        }
        int saw_not = 0;
        if (sq_tok_kw_at(p, 0, "NOT") && (sq_tok_kw_at(p, 1, "IN") || sq_tok_kw_at(p, 1, "BETWEEN") || sq_tok_kw_at(p, 1, "LIKE") || sq_tok_kw_at(p, 1, "GLOB"))) { sq_next(p); saw_not = 1; }
        if (sq_accept_kw(p, "IN")) {
            sq_expect_ch(p, "(");
            SqExpr *e = sq_expr_new(EX_IN); e->a = a; e->neg = saw_not;
            if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES") || sq_is_kw(sq_cur(p), "WITH")) {
                e->subquery = sq_parse_stmt(p); sq_expect_ch(p, ")");
            } else if (!sq_accept_ch(p, ")")) {
                for (;;) { sq_expr_add_arg(e, sq_parse_expr(p)); if (sq_accept_ch(p, ",")) continue; sq_expect_ch(p, ")"); break; }
            }
            a = e; continue;
        }
        if (sq_accept_kw(p, "BETWEEN")) {
            SqExpr *e = sq_expr_new(EX_BETWEEN); e->a = a; e->neg = saw_not; e->b = sq_parse_add(p);
            sq_expect_kw(p, "AND");
            e->c = sq_parse_add(p); a = e; continue;
        }
        if (sq_accept_kw(p, "LIKE")) {
            SqExpr *e = sq_expr_new(EX_LIKE); e->a = a; e->neg = saw_not; e->b = sq_parse_add(p);
            if (sq_accept_kw(p, "ESCAPE")) e->c = sq_parse_add(p);
            a = e; continue;
        }
        if (sq_accept_kw(p, "GLOB")) {
            SqExpr *e = sq_expr_new(EX_LIKE); e->op = 1; e->a = a; e->neg = saw_not; e->b = sq_parse_add(p); a = e; continue;
        }
        if (sq_accept_kw(p, "MATCH")) {
            SqExpr *e = sq_expr_new(EX_LIKE); e->op = 2; e->a = a; e->neg = saw_not; e->b = sq_parse_add(p); a = e; continue;
        }
        break;
    }
    return a;
}
static SqExpr *sq_parse_not(SqParser *p) {
    if (sq_accept_kw(p, "NOT")) { SqExpr *e = sq_expr_new(EX_UNARY); e->op = SQ_OP_NOT; e->a = sq_parse_not(p); return e; }
    return sq_parse_cmp(p);
}
static SqExpr *sq_parse_and(SqParser *p) {
    SqExpr *a = sq_parse_not(p);
    while (sq_accept_kw(p, "AND")) { SqExpr *b = sq_parse_not(p); a = sq_make_bin(SQ_OP_AND, a, b); }
    return a;
}
static SqExpr *sq_parse_expr(SqParser *p) {
    int sp = p->pos;
    SqExpr *a = sq_parse_and(p);
    while (sq_accept_kw(p, "OR")) { SqExpr *b = sq_parse_and(p); a = sq_make_bin(SQ_OP_OR, a, b); }
    if (a && p->src && p->tl.t && !p->err && sp < p->pos && sp < p->tl.n) {
        int st = p->tl.t[sp].pos;
        int en = p->pos < p->tl.n ? p->tl.t[p->pos].pos : (int)strlen(p->src);
        while (en > st && (p->src[en-1] == ' ' || p->src[en-1] == '\t' || p->src[en-1] == '\r' || p->src[en-1] == '\n')) en--;
        if (en > st) {
            free(a->src_text);
            a->src_text = (char *)xmalloc((size_t)(en - st) + 1);
            memcpy(a->src_text, p->src + st, (size_t)(en - st));
            a->src_text[en - st] = 0;
        }
    }
    return a;
}
static int sq_is_clause_kw(SqTok *t) {
    if (!t || t->kind != SQ_TK_ID) return 0;
    static const char *kws[] = {"FROM","WHERE","GROUP","ORDER","LIMIT","HAVING","OFFSET","UNION","INTERSECT","EXCEPT","JOIN","LEFT","RIGHT","INNER","OUTER","CROSS","NATURAL","FULL","USING","ON","SET","VALUES","WHEN","THEN","ELSE","END","AND","OR","RETURNING","WINDOW","SELECT","WITH","INDEXED","NOT",NULL};
    for (int i = 0; kws[i]; i++) if (!strcasecmp(t->s, kws[i])) return 1;
    return 0;
}
static void sq_skip_until_terminator(SqParser *p) {
    int depth = 0;
    while (sq_cur(p)->kind != SQ_TK_EOF) {
        if (sq_is_ch(sq_cur(p), "(")) depth++;
        else if (sq_is_ch(sq_cur(p), ")")) { if (depth > 0) depth--; }
        else if (depth == 0 && sq_is_ch(sq_cur(p), ";")) break;
        sq_next(p);
    }
}
static void sq_stmt_add_check(SqStmt *s, const char *name, const char *expr, int col) {
    if (s->ncchecks + 1 > s->ccheckcap) {
        s->ccheckcap = s->ccheckcap ? s->ccheckcap * 2 : 4;
        s->ccheck_names = (char **)xrealloc(s->ccheck_names, sizeof(char *) * (size_t)s->ccheckcap);
        s->ccheck_exprs = (char **)xrealloc(s->ccheck_exprs, sizeof(char *) * (size_t)s->ccheckcap);
        s->ccheck_cols = (int *)xrealloc(s->ccheck_cols, sizeof(int) * (size_t)s->ccheckcap);
    }
    int ci = s->ncchecks++;
    s->ccheck_names[ci] = (name && name[0]) ? xstrdup(name) : NULL;
    s->ccheck_exprs[ci] = xstrdup(expr ? expr : "");
    s->ccheck_cols[ci] = col;
}
/* Foreign key action: 0 NO ACTION, 1 RESTRICT, 2 CASCADE, 3 SET NULL, 4 SET DEFAULT */
static int sq_parse_fk_action(SqParser *p) {
    if (sq_accept_kw(p, "CASCADE")) return 2;
    if (sq_accept_kw(p, "RESTRICT")) return 1;
    if (sq_accept_kw(p, "SET")) {
        if (sq_accept_kw(p, "NULL")) return 3;
        if (sq_accept_kw(p, "DEFAULT")) return 4;
        return 0;
    }
    if (sq_accept_kw(p, "NO")) { sq_accept_kw(p, "ACTION"); return 0; }
    return 0;
}
static SqFKDef *sq_stmt_add_fk(SqStmt *s, const char *name) {
    if (s->nfks + 1 > s->fkcap) {
        s->fkcap = s->fkcap ? s->fkcap * 2 : 4;
        s->fks = (SqFKDef *)xrealloc(s->fks, sizeof(SqFKDef) * (size_t)s->fkcap);
    }
    SqFKDef *f = &s->fks[s->nfks++];
    memset(f, 0, sizeof(*f)); f->name = (name && name[0]) ? xstrdup(name) : NULL;
    return f;
}
static void sq_fk_add_from(SqFKDef *f, const char *n) { f->from = (char **)xrealloc(f->from, sizeof(char *) * (size_t)(f->nfrom + 1)); f->from[f->nfrom++] = xstrdup(n); }
static void sq_fk_add_to(SqFKDef *f, const char *n) { f->to = (char **)xrealloc(f->to, sizeof(char *) * (size_t)(f->nto + 1)); f->to[f->nto++] = xstrdup(n); }
static int sq_parse_fk_tail(SqParser *p, SqFKDef *f) {
    f->ref_table = sq_take_id(p);
    if (!f->ref_table) return 0;
    if (sq_accept_ch(p, "(")) {
        for (;;) {
            char *nm = sq_take_id(p); if (!nm) return 0;
            sq_fk_add_to(f, nm); free(nm);
            if (sq_accept_ch(p, ",")) continue;
            if (!sq_expect_ch(p, ")")) return 0;
            break;
        }
    }
    for (;;) {
        if (sq_accept_kw(p, "ON")) {
            int is_del = 0;
            if (sq_accept_kw(p, "DELETE")) is_del = 1;
            else if (sq_accept_kw(p, "UPDATE")) is_del = 0;
            else break;
            int act = sq_parse_fk_action(p);
            if (is_del) f->on_delete = act; else f->on_update = act;
        } else if (sq_accept_kw(p, "MATCH")) {
            char *nm = sq_take_id(p); free(nm); f->match = 1;
        } else if (sq_accept_kw(p, "NOT")) {
            sq_accept_kw(p, "DEFERRABLE"); f->deferrable = 0; f->initially_deferred = 0;
        } else if (sq_accept_kw(p, "DEFERRABLE")) {
            f->deferrable = 1;
        } else if (sq_accept_kw(p, "INITIALLY")) {
            if (sq_accept_kw(p, "DEFERRED")) { if (f->deferrable) f->initially_deferred = 1; }
            else if (sq_accept_kw(p, "IMMEDIATE")) f->initially_deferred = 0;
            else { char *nm = sq_take_id(p); free(nm); }
        } else break;
    }
    return 1;
}
static SqStmt *sq_stmt_new(int kind) {
    SqStmt *s = (SqStmt *)xmalloc(sizeof(SqStmt)); memset(s, 0, sizeof(*s)); s->kind = kind; s->auto_col = -1; s->fts_rd = 1; s->fts_cat_mask = SQ_FTS_CAT_DEFAULT; return s;
}
static SqConsDef *sq_stmt_add_cons(SqStmt *s, int is_pk) {
    if (s->npcons + 1 > s->pconscap) {
        s->pconscap = s->pconscap ? s->pconscap * 2 : 4;
        s->pcons = (SqConsDef *)xrealloc(s->pcons, sizeof(SqConsDef) * (size_t)s->pconscap);
    }
    SqConsDef *c = &s->pcons[s->npcons++];
    memset(c, 0, sizeof(*c)); c->is_pk = is_pk;
    return c;
}
static void sq_stmt_cons_add_name_desc(SqConsDef *c, const char *name, int desc) {
    c->names = (char **)xrealloc(c->names, sizeof(char *) * (size_t)(c->ncols + 1));
    c->descs = (int *)xrealloc(c->descs, sizeof(int) * (size_t)(c->ncols + 1));
    c->names[c->ncols] = xstrdup(name);
    c->descs[c->ncols] = desc;
    c->ncols++;
}
static void sq_stmt_cons_add_name(SqConsDef *c, const char *name) {
    sq_stmt_cons_add_name_desc(c, name, 0);
}
static void sq_skip_table_constraint(SqParser *p) {
    int d = 0;
    while (sq_cur(p)->kind != SQ_TK_EOF) {
        if (sq_is_ch(sq_cur(p), "(")) d++;
        else if (sq_is_ch(sq_cur(p), ")")) { if (d == 0) break; d--; }
        else if (sq_is_ch(sq_cur(p), ",") && d == 0) break;
        sq_next(p);
    }
}
static int sq_parse_table_cons(SqParser *p, SqStmt *s) {
    char *cname = NULL;
    if (sq_accept_kw(p, "CONSTRAINT")) { cname = sq_take_id(p); if (!cname) return 0; }
    if (sq_accept_kw(p, "CHECK")) {
        if (!sq_expect_ch(p, "(")) { free(cname); return 0; }
        int e0 = p->pos;
        SqExpr *ce = sq_parse_expr(p);
        if (!ce || p->err) { sq_expr_free(ce); free(cname); return 0; }
        int e1 = p->pos;
        char *etxt = sq_stmt_src_slice(p->src, &p->tl, e0, e1 < p->tl.n ? e1 : e0);
        sq_stmt_add_check(s, cname, etxt ? etxt : "", -1);
        free(etxt); sq_expr_free(ce); free(cname);
        if (!sq_expect_ch(p, ")")) return 0;
        while (sq_cur(p)->kind != SQ_TK_EOF && !sq_is_ch(sq_cur(p), ",") && !sq_is_ch(sq_cur(p), ")")) sq_next(p);
        return 1;
    }
    if (sq_accept_kw(p, "PRIMARY")) {
        free(cname); cname = NULL;
        if (!sq_expect_kw(p, "KEY")) return 0;
        if (!sq_expect_ch(p, "(")) return 0;
        SqConsDef *c = sq_stmt_add_cons(s, 1);
        for (;;) {
            char *nm = sq_take_id(p);
            if (!nm) { sq_perr(p, "near syntax error: expected column name"); return 0; }
            if (sq_accept_kw(p, "COLLATE")) { char *x = sq_take_id(p); free(x); }
            int dsc = 0;
            if (sq_accept_kw(p, "ASC")) dsc = 0;
            else if (sq_accept_kw(p, "DESC")) dsc = 1;
            sq_stmt_cons_add_name_desc(c, nm, dsc); free(nm);
            if (sq_accept_ch(p, ",")) continue;
            if (!sq_expect_ch(p, ")")) return 0;
            break;
        }
        while (sq_cur(p)->kind != SQ_TK_EOF && !sq_is_ch(sq_cur(p), ",") && !sq_is_ch(sq_cur(p), ")")) sq_next(p);
        return 1;
    }
    if (sq_accept_kw(p, "UNIQUE")) {
        free(cname); cname = NULL;
        if (!sq_expect_ch(p, "(")) return 0;
        SqConsDef *c = sq_stmt_add_cons(s, 0);
        for (;;) {
            char *nm = sq_take_id(p);
            if (!nm) { sq_perr(p, "near syntax error: expected column name"); return 0; }
            sq_stmt_cons_add_name(c, nm); free(nm);
            if (sq_accept_kw(p, "COLLATE")) { char *x = sq_take_id(p); free(x); }
            if (!sq_accept_kw(p, "ASC")) sq_accept_kw(p, "DESC");
            if (sq_accept_ch(p, ",")) continue;
            if (!sq_expect_ch(p, ")")) return 0;
            break;
        }
        while (sq_cur(p)->kind != SQ_TK_EOF && !sq_is_ch(sq_cur(p), ",") && !sq_is_ch(sq_cur(p), ")")) sq_next(p);
        return 1;
    }
    if (sq_accept_kw(p, "FOREIGN")) {
        if (!sq_expect_kw(p, "KEY") || !sq_expect_ch(p, "(")) { free(cname); return 0; }
        SqFKDef *f = sq_stmt_add_fk(s, cname);
        for (;;) {
            char *nm = sq_take_id(p); if (!nm) { free(cname); return 0; }
            sq_fk_add_from(f, nm); free(nm);
            if (sq_accept_ch(p, ",")) continue;
            if (!sq_expect_ch(p, ")")) { free(cname); return 0; }
            break;
        }
        if (!sq_expect_kw(p, "REFERENCES") || !sq_parse_fk_tail(p, f)) { free(cname); return 0; }
        while (sq_cur(p)->kind != SQ_TK_EOF && !sq_is_ch(sq_cur(p), ",") && !sq_is_ch(sq_cur(p), ")")) sq_next(p);
        free(cname);
        return 1;
    }
    free(cname);
    sq_skip_table_constraint(p);
    return 1;
}
static void sq_stmt_free(SqStmt *s) {
    if (!s) return;
    for (int i = 0; i < s->nwdefs; i++) { free(s->wdefs[i].name); sq_expr_free(s->wdefs[i].spec); }
    free(s->wdefs);
    free(s->table); free(s->alias); free(s->idx_hint);
    free(s->tvf_name);
    for (int ti = 0; ti < s->ntvf_args; ti++) sq_expr_free(s->tvf_args[ti]);
    free(s->tvf_args);
    if (s->derived) sq_stmt_free(s->derived);
    for (int i = 0; i < s->njoins; i++) { free(s->joins[i].table); free(s->joins[i].alias); free(s->joins[i].idx_hint); if (s->joins[i].derived) sq_stmt_free(s->joins[i].derived); sq_expr_free(s->joins[i].on); for (int u = 0; u < s->joins[i].nusing; u++) free(s->joins[i].using_cols[u]); free(s->joins[i].using_cols); }
    free(s->joins);
    for (int i = 0; i < s->ncompound; i++) sq_stmt_free(s->compound[i]);
    free(s->compound); free(s->compound_all); free(s->compound_op);
    for (int i = 0; i < s->nctes; i++) {
        free(s->ctes[i].name);
        for (int j = 0; j < s->ctes[i].ncolnames; j++) free(s->ctes[i].colnames[j]);
        free(s->ctes[i].colnames);
        sq_stmt_free(s->ctes[i].query);
    }
    free(s->ctes);
    for (int i = 0; i < s->nitems; i++) { sq_expr_free(s->items[i].e); free(s->items[i].alias); }
    free(s->items);
    for (int i = 0; i < s->ngroup; i++) sq_expr_free(s->group[i]);
    free(s->group); sq_expr_free(s->having);
    for (int i = 0; i < s->norder; i++) sq_expr_free(s->order[i].e);
    free(s->order); sq_expr_free(s->limit); sq_expr_free(s->offset); sq_expr_free(s->where);
    for (int i = 0; i < s->nic; i++) free(s->icols[i]);
    free(s->icols);
    for (int r = 0; r < s->nirows; r++) { for (int i = 0; i < s->irow_n[r]; i++) sq_expr_free(s->iexprs[r][i]); free(s->iexprs[r]); }
    free(s->iexprs); free(s->irow_n);
    if (s->insert_select) sq_stmt_free(s->insert_select);
    if (s->as_query) sq_stmt_free(s->as_query);
    free(s->src_sql);
    for (int i = 0; i < s->ncchecks; i++) { free(s->ccheck_names[i]); free(s->ccheck_exprs[i]); }
    free(s->ccheck_names); free(s->ccheck_exprs); free(s->ccheck_cols);
    for (int i = 0; i < s->nfks; i++) { free(s->fks[i].name); for (int k = 0; k < s->fks[i].nfrom; k++) free(s->fks[i].from[k]); free(s->fks[i].from); free(s->fks[i].ref_table); for (int k = 0; k < s->fks[i].nto; k++) free(s->fks[i].to[k]); free(s->fks[i].to); }
    free(s->fks);
    free(s->cunidx);
    free(s->vocab_target); free(s->vocab_mode); free(s->fts_content); free(s->fts_content_rowid);
    for (int i = 0; i < s->nset; i++) { free(s->set_cols[i]); sq_expr_free(s->set_exprs[i]); }
    free(s->set_cols); free(s->set_exprs);
    for (int i = 0; i < s->nfrom; i++) { free(s->from_tables[i]); free(s->from_aliases[i]); if (s->from_idx_hints) free(s->from_idx_hints[i]); if (s->from_queries && s->from_queries[i]) sq_stmt_free(s->from_queries[i]); if (s->from_joins) sq_expr_free(s->from_joins[i]); }
    free(s->from_tables); free(s->from_aliases); free(s->from_idx_hints); free(s->from_not_indexed); free(s->from_queries); free(s->from_joins); free(s->from_jtypes);
    free(s->alter_col); free(s->alter_gen_expr); sq_expr_free(s->alter_def);
    for (int i = 0; i < s->nupsert_cols; i++) free(s->upsert_cols[i]);
    free(s->upsert_cols);
    if (s->upsert_exprs) { for (int i = 0; i < s->nupsert_cols; i++) sq_expr_free(s->upsert_exprs[i]); free(s->upsert_exprs); }
    sq_expr_free(s->upsert_where);
    for (int i = 0; i < s->nupsert_set; i++) { free(s->upsert_set_cols[i]); sq_expr_free(s->upsert_set_exprs[i]); }
    free(s->upsert_set_cols); free(s->upsert_set_exprs);
    for (int i = 0; i < s->ncols; i++) { free(s->cnames[i]); free(s->ctypes[i]); if (s->ccoll) free(s->ccoll[i]); if (s->cdef_exprs) sq_expr_free(s->cdef_exprs[i]); }
    if (s->icolls) { for (int i = 0; i < s->nvcols; i++) free(s->icolls[i]); free(s->icolls); }
    sq_expr_free(s->idx_partial_expr);
    if (s->cgen_expr) for (int i = 0; i < s->ncols; i++) free(s->cgen_expr[i]);
    free(s->cnames); free(s->ctypes); free(s->ccoll); free(s->alter_coll); free(s->cpk); free(s->cnotnull); free(s->cunique); free(s->cautoin); free(s->cdef_idx); free(s->cpk_desc); free(s->cdef_exprs); free(s->cgen_expr); free(s->cgen_stored);
    for (int i = 0; i < s->npcons; i++) { for (int k = 0; k < s->pcons[i].ncols; k++) free(s->pcons[i].names[k]); free(s->pcons[i].names); free(s->pcons[i].descs); }
    free(s->pcons);
    if (s->view_query) sq_stmt_free(s->view_query);
    for (int i = 0; i < s->nvcols; i++) free(s->vcols[i]);
    free(s->vcols);
    if (s->vexprs) { for (int i = 0; i < s->nvcols; i++) sq_expr_free(s->vexprs[i]); free(s->vexprs); }
    free(s->idesc);
    free(s->pragma_arg);
    free(s->attach_path);
    for (int i = 0; i < s->ntrig_update_cols; i++) free(s->trig_update_cols[i]);
    free(s->trig_update_cols);
    sq_expr_free(s->trig_when);
    for (int i = 0; i < s->ntrig_stmts; i++) sq_stmt_free(s->trig_stmts[i]);
    free(s->trig_stmts);
    free(s);
}
static void sq_db_clear_views(SqDb *db) {
    if (!db) return;
    for (int i = 0; i < db->nviews; i++) {
        free(db->views[i].name); free(db->views[i].sql);
        for (int c = 0; c < db->views[i].ncols; c++) free(db->views[i].cols[c]);
        free(db->views[i].cols);
        if (db->views[i].query) sq_stmt_free(db->views[i].query);
    }
    free(db->views); db->views = NULL; db->nviews = 0; db->viewcap = 0;
}
static void sq_db_clear_indexes(SqDb *db) {
    if (!db) return;
    for (int i = 0; i < db->nindexes; i++) {
        free(db->indexes[i].name); free(db->indexes[i].table); free(db->indexes[i].sql);
        for (int c = 0; c < db->indexes[i].ncols; c++) { free(db->indexes[i].cols[c]); if (db->indexes[i].colls) free(db->indexes[i].colls[c]); if (db->indexes[i].exprs) sq_expr_free(db->indexes[i].exprs[c]); }
        free(db->indexes[i].cols); free(db->indexes[i].colls); free(db->indexes[i].desc); free(db->indexes[i].exprs);
        sq_expr_free(db->indexes[i].partial_expr);
    }
    free(db->indexes); db->indexes = NULL; db->nindexes = 0; db->indexcap = 0;
}
static void sq_trigger_free_fields(SqTrigger *tr) {
    if (!tr) return;
    free(tr->name); free(tr->table); free(tr->sql);
    for (int i = 0; i < tr->nupdate_cols; i++) free(tr->update_cols[i]);
    free(tr->update_cols);
    sq_expr_free(tr->when);
    for (int i = 0; i < tr->nstmts; i++) sq_stmt_free(tr->stmts[i]);
    free(tr->stmts);
    memset(tr, 0, sizeof(*tr));
}
static void sq_db_clear_triggers(SqDb *db) {
    if (!db) return;
    for (int i = 0; i < db->ntriggers; i++) sq_trigger_free_fields(&db->triggers[i]);
    free(db->triggers); db->triggers = NULL; db->ntriggers = 0; db->triggercap = 0;
}
static SqTrigger *sq_find_trigger(SqDb *db, const char *name) {
    if (!db || !name) return NULL;
    const char *loc = name; int ns = sq_ns_of_name(name, &loc);
    char *nn = sq_norm_obj_name(db, name, NULL); const char *nm = nn ? nn : name; SqTrigger *r = NULL;
    if (strchr(nm, '.')) {
        for (int i = 0; i < db->ntriggers; i++) if (db->triggers[i].name && !strcasecmp(db->triggers[i].name, nm)) { r = &db->triggers[i]; break; }
    } else if (ns == 1 || ns == 0) {
        r = sq_find_trigger_ns(db, nm, ns == 1);
    } else if (ns == -2) {
        r = sq_find_trigger_ns(db, nm, 1);
        if (!r) r = sq_find_trigger_ns(db, nm, 0);
        if (!r) for (int i = 0; i < db->ntriggers; i++) if (db->triggers[i].name && strchr(db->triggers[i].name, '.') && !strcasecmp(sq_name_local(db->triggers[i].name), nm)) { r = &db->triggers[i]; break; }
    } else {
        for (int i = 0; i < db->ntriggers; i++) if (db->triggers[i].name && !strcasecmp(db->triggers[i].name, nm)) { r = &db->triggers[i]; break; }
    }
    free(nn); return r;
}
static void sq_remove_triggers_for_table(SqDb *db, const char *table, int want_temp) {
    if (!db || !table) return;
    int out = 0;
    for (int i = 0; i < db->ntriggers; i++) {
        if (db->triggers[i].temp == want_temp && !strcasecmp(db->triggers[i].table, table)) sq_trigger_free_fields(&db->triggers[i]);
        else { if (out != i) db->triggers[out] = db->triggers[i]; out++; }
    }
    db->ntriggers = out;
}
static SqIndex *sq_find_index(SqDb *db, const char *name) {
    if (!db || !name) return NULL;
    const char *loc = name; int ns = sq_ns_of_name(name, &loc);
    char *nn = sq_norm_obj_name(db, name, NULL); const char *nm = nn ? nn : name; SqIndex *r = NULL;
    if (strchr(nm, '.')) {
        for (int i = 0; i < db->nindexes; i++) if (db->indexes[i].name && !strcasecmp(db->indexes[i].name, nm)) { r = &db->indexes[i]; break; }
    } else if (ns == 1 || ns == 0) {
        r = sq_find_index_ns(db, nm, ns == 1);
    } else if (ns == -2) {
        r = sq_find_index_ns(db, nm, 1);
        if (!r) r = sq_find_index_ns(db, nm, 0);
        if (!r) for (int i = 0; i < db->nindexes; i++) if (db->indexes[i].name && strchr(db->indexes[i].name, '.') && !strcasecmp(sq_name_local(db->indexes[i].name), nm)) { r = &db->indexes[i]; break; }
    } else {
        for (int i = 0; i < db->nindexes; i++) if (db->indexes[i].name && !strcasecmp(db->indexes[i].name, nm)) { r = &db->indexes[i]; break; }
    }
    free(nn); return r;
}
static void sq_remove_indexes_for_table(SqDb *db, const char *table, int want_temp) {
    if (!db || !table) return;
    int out = 0;
    for (int i = 0; i < db->nindexes; i++) {
        if (db->indexes[i].temp == want_temp && !strcasecmp(db->indexes[i].table, table)) {
            free(db->indexes[i].name); free(db->indexes[i].table); free(db->indexes[i].sql);
            for (int c = 0; c < db->indexes[i].ncols; c++) { free(db->indexes[i].cols[c]); if (db->indexes[i].colls) free(db->indexes[i].colls[c]); if (db->indexes[i].exprs) sq_expr_free(db->indexes[i].exprs[c]); }
            free(db->indexes[i].cols); free(db->indexes[i].colls); free(db->indexes[i].desc); free(db->indexes[i].exprs);
            sq_expr_free(db->indexes[i].partial_expr);
        } else {
            if (out != i) db->indexes[out] = db->indexes[i];
            out++;
        }
    }
    db->nindexes = out;
}
static SqView *sq_find_view(SqDb *db, const char *name) {
    if (!db || !name) return NULL;
    const char *loc = name; int ns = sq_ns_of_name(name, &loc);
    char *nn = sq_norm_obj_name(db, name, NULL); const char *nm = nn ? nn : name; SqView *r = NULL;
    if (strchr(nm, '.')) {
        for (int i = 0; i < db->nviews; i++) if (db->views[i].name && !strcmp(db->views[i].name, nm)) { r = &db->views[i]; break; }
        if (!r) for (int i = 0; i < db->nviews; i++) if (db->views[i].name && !strcasecmp(db->views[i].name, nm)) { r = &db->views[i]; break; }
    } else if (ns == 1 || ns == 0) {
        r = sq_find_view_ns(db, nm, ns == 1);
    } else if (ns == -2) {
        r = sq_find_view_ns(db, nm, 1);
        if (!r) r = sq_find_view_ns(db, nm, 0);
        if (!r) for (int i = 0; i < db->nviews; i++) if (db->views[i].name && strchr(db->views[i].name, '.') && !strcasecmp(sq_name_local(db->views[i].name), nm)) { r = &db->views[i]; break; }
    } else {
        for (int i = 0; i < db->nviews; i++) if (db->views[i].name && !strcasecmp(db->views[i].name, nm)) { r = &db->views[i]; break; }
    }
    free(nn); return r;
}
/* Resolve table/view with SQLite schema precedence: temp > main > attached. */
static int sq_resolve_relation(SqDb *db, const char *name, SqTable **ot, SqView **ov) {
    if (ot) *ot = NULL;
    if (ov) *ov = NULL;
    if (!db || !name) return 0;
    SqTable *t = NULL; SqView *v = NULL;
    int ns = sq_ns_of_name(name, NULL);
    char *nn = sq_norm_obj_name(db, name, NULL); const char *nm = nn ? nn : name;
    if (strchr(nm, '.')) {
        for (int i = 0; i < db->ntables; i++) if (db->tables[i] && !strcasecmp(db->tables[i]->name, nm)) { t = db->tables[i]; break; }
        if (!t) for (int i = 0; i < db->nviews; i++) if (db->views[i].name && !strcasecmp(db->views[i].name, nm)) { v = &db->views[i]; break; }
    } else if (ns == 1) {
        t = sq_find_table_ns(db, nm, 1); if (!t) v = sq_find_view_ns(db, nm, 1);
    } else if (ns == 0) {
        t = sq_find_table_ns(db, nm, 0); if (!t) v = sq_find_view_ns(db, nm, 0);
    } else if (ns == -2) {
        t = sq_find_table_ns(db, nm, 1);
        if (!t) v = sq_find_view_ns(db, nm, 1);
        if (!t && !v) t = sq_find_table_ns(db, nm, 0);
        if (!t && !v) v = sq_find_view_ns(db, nm, 0);
        if (!t && !v) for (int i = 0; i < db->ntables; i++) { SqTable *ct = db->tables[i]; if (ct && ct->name && strchr(ct->name, '.') && !strcasecmp(sq_name_local(ct->name), nm)) { t = ct; break; } }
        if (!t && !v) for (int i = 0; i < db->nviews; i++) { SqView *cv = &db->views[i]; if (cv->name && strchr(cv->name, '.') && !strcasecmp(sq_name_local(cv->name), nm)) { v = cv; break; } }
    }
    free(nn);
    if (ot) *ot = t;
    if (ov) *ov = v;
    return (t || v) ? 1 : 0;
}
static int sq_is_pragma_tvf_name(const char *n) {
    if (!n || strncasecmp(n, "pragma_", 7)) return 0;
    const char *pn = n + 7;
    static const char *names[] = {"table_info","table_xinfo","table_list","index_list","index_info","index_xinfo","foreign_key_list","database_list","foreign_keys","defer_foreign_keys","recursive_triggers","journal_mode","user_version","application_id","schema_version","encoding","page_size","integrity_check","quick_check","collation_list",NULL};
    for (int i = 0; names[i]; i++) if (!strcasecmp(pn, names[i])) return 1;
    if (!strcmp(pn, "function_list") || !strcmp(pn, "module_list") || !strcmp(pn, "compile_options") || !strcmp(pn, "foreign_key_check") || !strcmp(pn, "optimize") || !strcmp(pn, "shrink_memory") || !strcmp(pn, "freelist_count") || !strcmp(pn, "page_count") || !strcmp(pn, "cache_size") || !strcmp(pn, "busy_timeout") || !strcmp(pn, "pragma_list")) return 1;
    return 0;
}
static int sq_parse_index_hint(SqParser *p, char **hint, int *not_indexed) {
    *hint = NULL; *not_indexed = 0;
    if (sq_accept_kw(p, "INDEXED")) {
        if (!sq_expect_kw(p, "BY")) return 0;
        char *nm = sq_take_id(p);
        if (!nm) { sq_perr(p, "near syntax error: expected index name"); return 0; }
        *hint = nm;
        return 1;
    }
    if (sq_accept_kw(p, "NOT")) {
        if (!sq_expect_kw(p, "INDEXED")) return 0;
        *not_indexed = 1;
        return 1;
    }
    return 1;
}
static int sq_check_index_hint(VM *vm, SqDb *db, const char *hint, const char *tbl) {
    if (!hint) return 1;
    SqIndex *ix = sq_find_index(db, hint);
    if (!ix || !tbl || !ix->table || strcasecmp(ix->table, tbl)) {
        char m[220]; snprintf(m, sizeof(m), "no such index: %s", hint);
        sq_throw_sql(vm, m);
        return 0;
    }
    return 1;
}
static void sq_parse_select(SqParser *p, SqStmt *s) {
    s->kind = ST_SELECT;
    if (sq_accept_kw(p, "DISTINCT")) s->distinct = 1; else sq_accept_kw(p, "ALL");
    for (;;) {
        SqSelItem it; memset(&it, 0, sizeof(it));
        if (sq_is_ch(sq_cur(p), "*")) { sq_next(p); it.e = sq_expr_new(EX_STAR); }
        else if (sq_cur(p)->kind == SQ_TK_ID && sq_is_ch(sq_peek(p, 1), ".") && sq_is_ch(sq_peek(p, 2), "*")) { char *tn = xstrdup(sq_cur(p)->s); sq_next(p); sq_next(p); sq_next(p); it.e = sq_expr_new(EX_STAR); it.e->table = tn; }
        else it.e = sq_parse_expr(p);
        if (sq_accept_kw(p, "AS")) it.alias = sq_take_alias_name(p);
        else if ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p)))) { it.alias = sq_take_alias_name(p); }
        s->items = (SqSelItem *)xrealloc(s->items, sizeof(SqSelItem) * (size_t)(s->nitems + 1));
        s->items[s->nitems++] = it;
        if (sq_accept_ch(p, ",")) continue;
        break;
    }
    if (sq_accept_kw(p, "FROM")) {
        if (sq_cur(p)->kind == SQ_TK_ID && sq_is_ch(sq_peek(p, 1), "(")) {
            s->tvf_name = xstrdup(sq_cur(p)->s);
            sq_next(p); sq_next(p);
            if (!sq_is_ch(sq_cur(p), ")")) {
                for (;;) {
                    SqExpr *a = sq_parse_expr(p);
                    if (!a) break;
                    s->tvf_args = (SqExpr **)xrealloc(s->tvf_args, sizeof(SqExpr *) * (size_t)(s->ntvf_args + 1));
                    s->tvf_args[s->ntvf_args++] = a;
                    if (sq_accept_ch(p, ",")) continue;
                    break;
                }
            }
            sq_expect_ch(p, ")");
            int had_as_t = sq_accept_kw(p, "AS");
            if (had_as_t || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) s->alias = sq_take_alias_name(p);
        } else if (sq_cur(p)->kind == SQ_TK_ID && sq_is_pragma_tvf_name(sq_cur(p)->s) && !sq_is_ch(sq_peek(p, 1), ".")) {
            s->tvf_name = xstrdup(sq_cur(p)->s);
            sq_next(p);
            int had_as_p = sq_accept_kw(p, "AS");
            if (had_as_p || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) s->alias = sq_take_alias_name(p);
        } else if (sq_is_ch(sq_cur(p), "(")) {
            sq_next(p);
            if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES") || sq_is_kw(sq_cur(p), "WITH")) s->derived = sq_parse_stmt(p);
            else sq_perr(p, "near syntax error: expected SELECT");
            sq_expect_ch(p, ")");
            int had_as = sq_accept_kw(p, "AS");
            if (had_as || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) s->alias = sq_take_alias_name(p);
        } else {
        s->table = sq_take_qname(p);
        if (!s->table) return;
        int had_as = sq_accept_kw(p, "AS");
        if (had_as || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) s->alias = sq_take_alias_name(p);
        if (!sq_parse_index_hint(p, &s->idx_hint, &s->not_indexed)) return;
        }
        for (;;) {
            int left = 0, right = 0, full = 0, comma_join = 0, natural = 0, has_using = 0, nusing = 0;
            char **using_cols = NULL;
            if (sq_accept_kw(p, "NATURAL")) natural = 1;
            if (sq_accept_ch(p, ",")) comma_join = 1;
            else if (sq_accept_kw(p, "LEFT")) { left = 1; sq_accept_kw(p, "OUTER"); }
            else if (sq_accept_kw(p, "RIGHT")) { right = 1; sq_accept_kw(p, "OUTER"); }
            else if (sq_accept_kw(p, "FULL")) { full = 1; sq_accept_kw(p, "OUTER"); }
            else if (sq_accept_kw(p, "INNER") || sq_accept_kw(p, "CROSS")) { }
            else if (!natural && !sq_is_kw(sq_cur(p), "JOIN")) break;
            if (!comma_join && !sq_expect_kw(p, "JOIN")) break;
            char *jt = NULL, *ja = NULL, *jh = NULL; int jnot = 0; SqStmt *jd = NULL;
            if (sq_is_ch(sq_cur(p), "(")) {
                sq_next(p);
                if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES") || sq_is_kw(sq_cur(p), "WITH")) jd = sq_parse_stmt(p);
                else sq_perr(p, "near syntax error: expected SELECT");
                if (!sq_expect_ch(p, ")")) { if (jd) sq_stmt_free(jd); for (int u = 0; u < nusing; u++) free(using_cols[u]); free(using_cols); return; }
                int jas = sq_accept_kw(p, "AS");
                if (jas || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) ja = sq_take_alias_name(p);
            } else {
                jt = sq_take_qname(p);
                if (!jt) break;
                int jas = sq_accept_kw(p, "AS");
                if (jas || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) ja = sq_take_alias_name(p);
                if (!sq_parse_index_hint(p, &jh, &jnot)) { free(jt); free(ja); return; }
            }
            SqExpr *on = NULL;
            if (natural) {
                if (sq_is_kw(sq_cur(p), "ON") || sq_is_kw(sq_cur(p), "USING")) { sq_perr(p, "a NATURAL join may not have an ON or USING clause"); free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); return; }
            } else if (sq_accept_kw(p, "USING")) {
                if (!sq_expect_ch(p, "(")) { free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); return; }
                if (sq_is_ch(sq_cur(p), ")")) { char em[96]; snprintf(em, sizeof(em), "near \"%s\": syntax error", sq_cur(p)->s ? sq_cur(p)->s : ")"); sq_perr(p, em); free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); return; }
                for (;;) {
                    char *uc = sq_take_id(p);
                    if (!uc) { sq_perr(p, "syntax error in USING column list"); free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); for (int u = 0; u < nusing; u++) free(using_cols[u]); free(using_cols); return; }
                    using_cols = (char **)xrealloc(using_cols, sizeof(char *) * (size_t)(nusing + 1));
                    using_cols[nusing++] = uc;
                    if (sq_accept_ch(p, ",")) continue;
                    break;
                }
                if (!sq_expect_ch(p, ")")) { free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); for (int u = 0; u < nusing; u++) free(using_cols[u]); free(using_cols); return; }
                has_using = 1;
            }
            if (!natural && sq_is_kw(sq_cur(p), "ON")) {
                if (has_using) { sq_perr(p, "near \"ON\": syntax error"); free(jt); free(ja); free(jh); if (jd) sq_stmt_free(jd); for (int u = 0; u < nusing; u++) free(using_cols[u]); free(using_cols); return; }
                sq_next(p); on = sq_parse_expr(p);
            }
            if (s->njoins + 1 > s->njoincap) { s->njoincap = s->njoincap ? s->njoincap * 2 : 4; s->joins = (SqJoin *)xrealloc(s->joins, sizeof(SqJoin) * (size_t)s->njoincap); }
            s->joins[s->njoins].left = left; s->joins[s->njoins].right = right; s->joins[s->njoins].full = full; s->joins[s->njoins].table = jt; s->joins[s->njoins].alias = ja; s->joins[s->njoins].derived = jd; s->joins[s->njoins].idx_hint = jh; s->joins[s->njoins].not_indexed = jnot; s->joins[s->njoins].on = on;
            s->joins[s->njoins].natural = natural; s->joins[s->njoins].has_using = has_using; s->joins[s->njoins].using_cols = using_cols; s->joins[s->njoins].nusing = nusing; s->njoins++;
        }
    }
    if (sq_accept_kw(p, "WHERE")) s->where = sq_parse_expr(p);
    if (sq_accept_kw(p, "GROUP")) {
        sq_expect_kw(p, "BY");
        for (;;) {
            s->group = (SqExpr **)xrealloc(s->group, sizeof(SqExpr *) * (size_t)(s->ngroup + 1));
            s->group[s->ngroup++] = sq_parse_expr(p);
            if (!sq_accept_ch(p, ",")) break;
        }
    }
    if (sq_accept_kw(p, "HAVING")) s->having = sq_parse_expr(p);
    if (sq_accept_kw(p, "WINDOW")) {
        for (;;) {
            char *wn = sq_take_id(p);
            if (!wn) break;
            if (!sq_expect_kw(p, "AS")) { free(wn); break; }
            if (!sq_expect_ch(p, "(")) { free(wn); break; }
            SqExpr *spec = sq_expr_new(EX_FUNC); spec->is_window = 1; spec->name = xstrdup("");
            sq_parse_window_body(p, spec);
            if (!sq_expect_ch(p, ")")) { sq_expr_free(spec); free(wn); break; }
            s->wdefs = (SqWinDef *)xrealloc(s->wdefs, sizeof(SqWinDef) * (size_t)(s->nwdefs + 1));
            s->wdefs[s->nwdefs].name = wn;
            s->wdefs[s->nwdefs].spec = spec;
            s->nwdefs++;
            if (!sq_accept_ch(p, ",")) break;
        }
    }
    if (sq_accept_kw(p, "ORDER")) {
        sq_expect_kw(p, "BY");
        for (;;) {
            SqOrder o; memset(&o, 0, sizeof(o)); o.e = sq_parse_expr(p);
            o.coll = o.e ? o.e->coll : NULL;
            if (sq_accept_kw(p, "DESC")) o.desc = 1; else sq_accept_kw(p, "ASC");
            if (sq_accept_kw(p, "NULLS")) {
                if (sq_accept_kw(p, "FIRST")) o.nulls = 1;
                else if (sq_accept_kw(p, "LAST")) o.nulls = 2;
            }
            s->order = (SqOrder *)xrealloc(s->order, sizeof(SqOrder) * (size_t)(s->norder + 1));
            s->order[s->norder++] = o;
            if (!sq_accept_ch(p, ",")) break;
        }
    }
    if (sq_accept_kw(p, "LIMIT")) {
        s->limit = sq_parse_expr(p);
        if (sq_accept_kw(p, "OFFSET")) s->offset = sq_parse_expr(p);
        else if (sq_accept_ch(p, ",")) { s->offset = s->limit; s->limit = sq_parse_expr(p); }
    }
    if (!p->err) {
        for (int wi = 0; wi < s->nwdefs && !p->err; wi++) sq_resolve_window_spec(p, s, s->wdefs[wi].spec);
        for (int i = 0; i < s->nitems && !p->err; i++) sq_resolve_window_ref(p, s, s->items[i].e);
        for (int i = 0; i < s->njoins && !p->err; i++) sq_resolve_window_ref(p, s, s->joins[i].on);
        for (int i = 0; i < s->ngroup && !p->err; i++) sq_resolve_window_ref(p, s, s->group[i]);
        sq_resolve_window_ref(p, s, s->having);
        for (int i = 0; i < s->norder && !p->err; i++) sq_resolve_window_ref(p, s, s->order[i].e);
        sq_resolve_window_ref(p, s, s->where); sq_resolve_window_ref(p, s, s->limit); sq_resolve_window_ref(p, s, s->offset);
    }
}
static SqStmt *sq_parse_query_term(SqParser *p) {
    if (sq_is_kw(sq_cur(p), "SELECT")) {
        SqStmt *s = sq_stmt_new(ST_SELECT);
        sq_expect_kw(p, "SELECT"); sq_parse_select(p, s);
        return s;
    }
    if (sq_accept_kw(p, "VALUES")) {
        SqStmt *s = sq_stmt_new(ST_SELECT); s->is_values = 1;
        for (;;) {
            if (!sq_expect_ch(p, "(")) { sq_stmt_free(s); return NULL; }
            int cap = 4, n = 0; SqExpr **exprs = (SqExpr **)xmalloc(sizeof(SqExpr *) * (size_t)cap);
            if (!sq_accept_ch(p, ")")) {
                for (;;) {
                    SqExpr *e = sq_parse_expr(p);
                    if (!e) break;
                    if (n + 1 > cap) { cap *= 2; exprs = (SqExpr **)xrealloc(exprs, sizeof(SqExpr *) * (size_t)cap); }
                    exprs[n++] = e;
                    if (sq_accept_ch(p, ",")) continue;
                    sq_expect_ch(p, ")"); break;
                }
            }
            s->iexprs = (SqExpr ***)xrealloc(s->iexprs, sizeof(SqExpr **) * (size_t)(s->nirows + 1));
            s->irow_n = (int *)xrealloc(s->irow_n, sizeof(int) * (size_t)(s->nirows + 1));
            s->iexprs[s->nirows] = exprs; s->irow_n[s->nirows] = n; s->nirows++;
            if (sq_accept_ch(p, ",")) continue;
            break;
        }
        return s;
    }
    sq_perr(p, "near syntax error: expected SELECT");
    return NULL;
}
static SqStmt *sq_parse_query(SqParser *p) {
    SqStmt *s = sq_parse_query_term(p);
    if (!s) return NULL;
    for (;;) {
        int op = 0, all = 0;
        if (sq_accept_kw(p, "UNION")) {
            all = sq_accept_kw(p, "ALL"); if (!all) sq_accept_kw(p, "DISTINCT");
        } else if (sq_accept_kw(p, "INTERSECT")) {
            op = 1; sq_accept_kw(p, "DISTINCT");
        } else if (sq_accept_kw(p, "EXCEPT")) {
            op = 2; sq_accept_kw(p, "DISTINCT");
        } else break;
        SqStmt *ns = sq_parse_query_term(p);
        if (!ns) { sq_stmt_free(s); return NULL; }
        if (s->ncompound + 1 > s->compoundcap) {
            s->compoundcap = s->compoundcap ? s->compoundcap * 2 : 4;
            s->compound = (SqStmt **)xrealloc(s->compound, sizeof(SqStmt *) * (size_t)s->compoundcap);
            s->compound_all = (int *)xrealloc(s->compound_all, sizeof(int) * (size_t)s->compoundcap);
            s->compound_op = (int *)xrealloc(s->compound_op, sizeof(int) * (size_t)s->compoundcap);
        }
        s->compound_all[s->ncompound] = all; s->compound_op[s->ncompound] = op;
        s->compound[s->ncompound++] = ns;
    }
    return s;
}
static void sq_parse_returning(SqParser *p, SqStmt *s) {
    s->returning = 1;
    for (;;) {
        SqSelItem it; memset(&it, 0, sizeof(it));
        if (sq_is_ch(sq_cur(p), "*")) { sq_next(p); it.e = sq_expr_new(EX_STAR); }
        else it.e = sq_parse_expr(p);
        if (sq_accept_kw(p, "AS")) it.alias = sq_take_id(p);
        else if (sq_cur(p)->kind == SQ_TK_ID && !sq_is_clause_kw(sq_cur(p))) it.alias = sq_take_id(p);
        s->items = (SqSelItem *)xrealloc(s->items, sizeof(SqSelItem) * (size_t)(s->nitems + 1));
        s->items[s->nitems++] = it;
        if (sq_accept_ch(p, ",")) continue;
        break;
    }
}
static int sq_parse_pragma_arg(SqParser *p, char **out) {
    SqTok *t = sq_cur(p);
    int neg = 0, sign = 0;
    if (sq_is_ch(t, "-") || sq_is_ch(t, "+")) { neg = t->s && t->s[0] == '-'; sign = 1; sq_next(p); t = sq_cur(p); }
    if (t->kind == SQ_TK_STR || t->kind == SQ_TK_ID) {
        if (sign) return 0;
        *out = xstrdup(t->s ? t->s : ""); sq_next(p); return 1;
    }
    if (t->kind == SQ_TK_INT) {
        char b[64]; snprintf(b, sizeof(b), "%s%lld", neg ? "-" : "", t->i);
        *out = xstrdup(b); sq_next(p); return 1;
    }
    if (t->kind == SQ_TK_REAL) {
        char b[64]; snprintf(b, sizeof(b), "%s%.17g", neg ? "-" : "", t->r);
        *out = xstrdup(b); sq_next(p); return 1;
    }
    return 0;
}
static int sq_parse_update_from_item(SqParser *p, SqStmt *s) {
    char *ft = NULL, *fa = NULL, *fh = NULL; int fnot = 0; SqStmt *fq = NULL;
    if (sq_is_ch(sq_cur(p), "(")) {
        sq_next(p);
        if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES") || sq_is_kw(sq_cur(p), "WITH")) fq = sq_parse_stmt(p);
        else sq_perr(p, "near syntax error: expected SELECT");
        if (!fq || !sq_expect_ch(p, ")")) { if (fq) sq_stmt_free(fq); return 0; }
        int fas = sq_accept_kw(p, "AS");
        if ((fas || (sq_cur(p)->kind == SQ_TK_ID && !sq_is_clause_kw(sq_cur(p)) && !sq_is_kw(sq_cur(p), "JOIN") &&
                     !sq_is_kw(sq_cur(p), "INNER") && !sq_is_kw(sq_cur(p), "CROSS") && !sq_is_kw(sq_cur(p), "LEFT") &&
                     !sq_is_kw(sq_cur(p), "RIGHT") && !sq_is_kw(sq_cur(p), "FULL"))) && sq_cur(p)->kind == SQ_TK_ID)
            fa = sq_take_id(p);
    } else {
        ft = sq_take_qname(p); if (!ft) return 0;
        int fas = sq_accept_kw(p, "AS");
        if ((fas || (sq_cur(p)->kind == SQ_TK_ID && !sq_is_clause_kw(sq_cur(p)) && !sq_is_kw(sq_cur(p), "JOIN") &&
                     !sq_is_kw(sq_cur(p), "INNER") && !sq_is_kw(sq_cur(p), "CROSS") && !sq_is_kw(sq_cur(p), "LEFT") &&
                     !sq_is_kw(sq_cur(p), "RIGHT") && !sq_is_kw(sq_cur(p), "FULL"))) && sq_cur(p)->kind == SQ_TK_ID)
            fa = sq_take_id(p);
        if (!sq_parse_index_hint(p, &fh, &fnot)) { free(ft); free(fa); return 0; }
    }
    s->from_tables = (char **)xrealloc(s->from_tables, sizeof(char *) * (size_t)(s->nfrom + 1));
    s->from_aliases = (char **)xrealloc(s->from_aliases, sizeof(char *) * (size_t)(s->nfrom + 1));
    s->from_idx_hints = (char **)xrealloc(s->from_idx_hints, sizeof(char *) * (size_t)(s->nfrom + 1));
    s->from_not_indexed = (int *)xrealloc(s->from_not_indexed, sizeof(int) * (size_t)(s->nfrom + 1));
    s->from_queries = (SqStmt **)xrealloc(s->from_queries, sizeof(SqStmt *) * (size_t)(s->nfrom + 1));
    s->from_joins = (SqExpr **)xrealloc(s->from_joins, sizeof(SqExpr *) * (size_t)(s->nfrom + 1));
    s->from_jtypes = (int *)xrealloc(s->from_jtypes, sizeof(int) * (size_t)(s->nfrom + 1));
    s->from_tables[s->nfrom] = ft; s->from_aliases[s->nfrom] = fa; s->from_idx_hints[s->nfrom] = fh; s->from_not_indexed[s->nfrom] = fnot; s->from_queries[s->nfrom] = fq; s->from_joins[s->nfrom] = NULL; s->from_jtypes[s->nfrom] = 0; s->nfrom++;
    return 1;
}
static SqStmt *sq_parse_stmt(SqParser *p) {
    SqStmt *s = NULL;
    if (sq_accept_kw(p, "ATTACH")) {
        s = sq_stmt_new(ST_ATTACH);
        sq_accept_kw(p, "DATABASE");
        SqTok *pt = sq_cur(p);
        int dqs = (pt->kind == SQ_TK_ID && p->src && p->src[pt->pos] == '"');
        if (pt->kind == SQ_TK_STR || dqs) { s->attach_path = xstrdup(pt->s ? pt->s : ""); sq_next(p); }
        else { sq_perr(p, "near syntax error: expected database filename"); sq_stmt_free(s); return NULL; }
        if (!sq_expect_kw(p, "AS")) { sq_stmt_free(s); return NULL; }
        s->table = sq_take_id(p); if (!s->table) { sq_stmt_free(s); return NULL; }
        return s;
    }
    if (sq_accept_kw(p, "DETACH")) {
        s = sq_stmt_new(ST_DETACH);
        sq_accept_kw(p, "DATABASE");
        s->table = sq_take_id(p); if (!s->table) { sq_stmt_free(s); return NULL; }
        return s;
    }
    if (sq_accept_kw(p, "WITH")) {
        sq_accept_kw(p, "RECURSIVE");
        SqCte *ctes = NULL; int nctes = 0;
        for (;;) {
            char *name = sq_take_id(p);
            if (!name) break;
            char **cnames = NULL; int ncnames = 0;
            if (sq_accept_ch(p, "(")) {
                for (;;) {
                    char *cn = sq_take_id(p); if (!cn) break;
                    cnames = (char **)xrealloc(cnames, sizeof(char *) * (size_t)(ncnames + 1));
                    cnames[ncnames++] = cn;
                    if (sq_accept_ch(p, ",")) continue;
                    sq_expect_ch(p, ")"); break;
                }
            }
            if (!sq_expect_kw(p, "AS")) { free(name); for (int j = 0; j < ncnames; j++) free(cnames[j]); free(cnames); break; }
            if (sq_accept_kw(p, "NOT")) sq_expect_kw(p, "MATERIALIZED");
            else sq_accept_kw(p, "MATERIALIZED");
            if (!sq_expect_ch(p, "(")) { free(name); for (int j = 0; j < ncnames; j++) free(cnames[j]); free(cnames); break; }
            SqStmt *q = (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES")) ? sq_parse_query(p) : NULL;
            if (!sq_expect_ch(p, ")")) { free(name); for (int j = 0; j < ncnames; j++) free(cnames[j]); free(cnames); sq_stmt_free(q); break; }
            ctes = (SqCte *)xrealloc(ctes, sizeof(SqCte) * (size_t)(nctes + 1));
            ctes[nctes].name = name; ctes[nctes].colnames = cnames; ctes[nctes].ncolnames = ncnames; ctes[nctes].query = q; nctes++;
            if (sq_accept_ch(p, ",")) continue;
            break;
        }
        if (!p->err && (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES"))) s = sq_parse_query(p);
        else if (!p->err && (sq_is_kw(sq_cur(p), "INSERT") || sq_is_kw(sq_cur(p), "UPDATE") || sq_is_kw(sq_cur(p), "DELETE") || sq_is_kw(sq_cur(p), "WITH"))) s = sq_parse_stmt(p);
        if (s) { s->ctes = ctes; s->nctes = nctes; }
        else { for (int i = 0; i < nctes; i++) { free(ctes[i].name); for (int j = 0; j < ctes[i].ncolnames; j++) free(ctes[i].colnames[j]); free(ctes[i].colnames); sq_stmt_free(ctes[i].query); } free(ctes); }
        return s;
    }
    if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "VALUES")) return sq_parse_query(p);
    int is_replace_stmt = 0;
    if (sq_accept_kw(p, "REPLACE")) is_replace_stmt = 1;
    else if (!sq_accept_kw(p, "INSERT")) is_replace_stmt = -1;
    if (is_replace_stmt >= 0) {
        s = sq_stmt_new(ST_INSERT);
        if (is_replace_stmt) s->or_replace = 1;
        else if (sq_accept_kw(p, "OR")) { if (sq_accept_kw(p, "REPLACE")) s->or_replace = 1; else if (sq_accept_kw(p, "IGNORE")) s->or_ignore = 1; }
        if (!sq_expect_kw(p, "INTO")) { sq_stmt_free(s); return NULL; }
        s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
        if (sq_accept_ch(p, "(")) {
            for (;;) { char *cn = sq_take_id(p); if (!cn) break; s->icols = (char **)xrealloc(s->icols, sizeof(char *) * (size_t)(s->nic + 1)); s->icols[s->nic++] = cn; if (sq_accept_ch(p, ",")) continue; sq_expect_ch(p, ")"); break; }
        }
        if (sq_is_kw(sq_cur(p), "SELECT") || sq_is_kw(sq_cur(p), "WITH")) {
            s->insert_select = sq_parse_stmt(p);
            if (!s->insert_select) { sq_stmt_free(s); return NULL; }
        } else {
            if (sq_accept_kw(p, "DEFAULT")) { sq_expect_kw(p, "VALUES"); s->default_values = 1; }
            else {
            if (!sq_expect_kw(p, "VALUES")) { sq_stmt_free(s); return NULL; }
            for (;;) {
                if (!sq_expect_ch(p, "(")) break;
                int cap = 8, n = 0; SqExpr **exprs = (SqExpr **)xmalloc(sizeof(SqExpr *) * (size_t)cap);
                if (!sq_accept_ch(p, ")")) {
                    for (;;) {
                        SqExpr *e = sq_parse_expr(p);
                        if (n + 1 > cap) { cap *= 2; exprs = (SqExpr **)xrealloc(exprs, sizeof(SqExpr *) * (size_t)cap); }
                        exprs[n++] = e;
                        if (sq_accept_ch(p, ",")) continue;
                        sq_expect_ch(p, ")"); break;
                    }
                }
                s->iexprs = (SqExpr ***)xrealloc(s->iexprs, sizeof(SqExpr **) * (size_t)(s->nirows + 1));
                s->irow_n = (int *)xrealloc(s->irow_n, sizeof(int) * (size_t)(s->nirows + 1));
                s->iexprs[s->nirows] = exprs; s->irow_n[s->nirows] = n; s->nirows++;
                if (sq_accept_ch(p, ",")) continue;
                break;
            }
            }
        }
        if (sq_accept_kw(p, "ON")) {
            if (sq_expect_kw(p, "CONFLICT")) {
                s->has_upsert = 1;
                if (sq_accept_ch(p, "(")) {
                    for (;;) {
                        SqExpr *ue = sq_parse_expr(p);
                        if (!ue) { sq_stmt_free(s); return NULL; }
                        char *uc = NULL;
                        if (ue->kind == EX_COL && !ue->table) { uc = xstrdup(ue->name ? ue->name : ""); sq_expr_free(ue); ue = NULL; }
                        s->upsert_cols = (char **)xrealloc(s->upsert_cols, sizeof(char *) * (size_t)(s->nupsert_cols + 1));
                        s->upsert_exprs = (SqExpr **)xrealloc(s->upsert_exprs, sizeof(SqExpr *) * (size_t)(s->nupsert_cols + 1));
                        int ui = s->nupsert_cols++;
                        s->upsert_cols[ui] = uc; s->upsert_exprs[ui] = ue;
                        if (sq_accept_ch(p, ",")) continue;
                        sq_expect_ch(p, ")");
                        break;
                    }
                }
                if (sq_accept_kw(p, "WHERE")) { s->upsert_where = sq_parse_expr(p); if (!s->upsert_where) { sq_stmt_free(s); return NULL; } }
                if (!sq_expect_kw(p, "DO")) { sq_stmt_free(s); return NULL; }
                if (sq_accept_kw(p, "NOTHING")) s->upsert_nothing = 1;
                else if (sq_accept_kw(p, "UPDATE")) {
                    if (!sq_expect_kw(p, "SET")) { sq_stmt_free(s); return NULL; }
                    for (;;) {
                        char *cn = sq_take_id(p); if (!cn) break;
                        if (!sq_expect_ch(p, "=")) { free(cn); sq_stmt_free(s); return NULL; }
                        SqExpr *e = sq_parse_expr(p);
                        s->upsert_set_cols = (char **)xrealloc(s->upsert_set_cols, sizeof(char *) * (size_t)(s->nupsert_set + 1));
                        s->upsert_set_exprs = (SqExpr **)xrealloc(s->upsert_set_exprs, sizeof(SqExpr *) * (size_t)(s->nupsert_set + 1));
                        s->upsert_set_cols[s->nupsert_set] = cn; s->upsert_set_exprs[s->nupsert_set] = e; s->nupsert_set++;
                        if (!sq_accept_ch(p, ",")) break;
                    }
                    if (sq_accept_kw(p, "WHERE")) s->where = sq_parse_expr(p);
                } else { sq_stmt_free(s); return NULL; }
            }
        }
        if (sq_accept_kw(p, "RETURNING")) sq_parse_returning(p, s);
        return s;
    }
    if (sq_accept_kw(p, "UPDATE")) {
        s = sq_stmt_new(ST_UPDATE);
        if (sq_accept_kw(p, "OR")) {
            if (sq_accept_kw(p, "IGNORE")) s->or_ignore = 1;
            else if (sq_accept_kw(p, "REPLACE")) s->or_replace = 1;
            else if (sq_accept_kw(p, "ROLLBACK") || sq_accept_kw(p, "ABORT") || sq_accept_kw(p, "FAIL")) { }
            else { sq_perr(p, "near syntax error: expected IGNORE, REPLACE, ROLLBACK, ABORT or FAIL"); sq_stmt_free(s); return NULL; }
        }
        s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
        int had_as_u = sq_accept_kw(p, "AS");
        if (had_as_u || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || (!sq_is_clause_kw(sq_cur(p)) && !sq_is_kw(sq_cur(p), "SET"))))) s->alias = sq_take_alias_name(p);
        if (!sq_parse_index_hint(p, &s->idx_hint, &s->not_indexed)) { sq_stmt_free(s); return NULL; }
        if (!sq_expect_kw(p, "SET")) { sq_stmt_free(s); return NULL; }
        for (;;) {
            if (sq_accept_ch(p, "(")) {
                char *rc[64]; int rn = 0, rbad = 0;
                for (;;) {
                    char *cn = sq_take_id(p);
                    if (!cn || rn >= 64) { free(cn); rbad = 1; break; }
                    rc[rn++] = cn;
                    if (sq_accept_ch(p, ",")) continue;
                    if (!sq_expect_ch(p, ")")) rbad = 1;
                    break;
                }
                if (rbad || !sq_expect_ch(p, "=")) { for (int k = 0; k < rn; k++) free(rc[k]); sq_stmt_free(s); return NULL; }
                SqExpr *rhs = sq_parse_expr(p);
                int isrow = rhs && rhs->kind == EX_ROW;
                int issub = rhs && rhs->kind == EX_SUBQUERY && rhs->subquery;
                if (!rhs || (isrow && rhs->nargs != rn) || (!isrow && !issub && rn != 1)) {
                    int nv = isrow ? rhs->nargs : 1;
                    char mm[96]; snprintf(mm, sizeof(mm), "%d columns assigned %d values", rn, nv);
                    if (rhs) sq_expr_free(rhs);
                    for (int k = 0; k < rn; k++) free(rc[k]);
                    sq_perr(p, mm); sq_stmt_free(s); return NULL;
                }
                if (isrow) {
                    for (int k = 0; k < rn; k++) {
                        s->set_cols = (char **)xrealloc(s->set_cols, sizeof(char *) * (size_t)(s->nset + 1));
                        s->set_exprs = (SqExpr **)xrealloc(s->set_exprs, sizeof(SqExpr *) * (size_t)(s->nset + 1));
                        s->set_cols[s->nset] = rc[k]; s->set_exprs[s->nset] = rhs->args[k]; rhs->args[k] = NULL; s->nset++;
                    }
                    free(rhs->args); rhs->args = NULL; rhs->nargs = 0; sq_expr_free(rhs);
                } else if (!issub) {
                    s->set_cols = (char **)xrealloc(s->set_cols, sizeof(char *) * (size_t)(s->nset + 1));
                    s->set_exprs = (SqExpr **)xrealloc(s->set_exprs, sizeof(SqExpr *) * (size_t)(s->nset + 1));
                    s->set_cols[s->nset] = rc[0]; s->set_exprs[s->nset] = rhs; s->nset++;
                } else {
                    for (int k = 0; k < rn; k++) {
                        SqExpr *rp = sq_expr_new(EX_ROWCOL);
                        rp->subquery = rhs->subquery; rp->subs_shared = (k > 0);
                        rp->rowcol = k; rp->rowcols = rn;
                        s->set_cols = (char **)xrealloc(s->set_cols, sizeof(char *) * (size_t)(s->nset + 1));
                        s->set_exprs = (SqExpr **)xrealloc(s->set_exprs, sizeof(SqExpr *) * (size_t)(s->nset + 1));
                        s->set_cols[s->nset] = rc[k]; s->set_exprs[s->nset] = rp; s->nset++;
                    }
                    rhs->subquery = NULL; sq_expr_free(rhs);
                }
            } else {
                char *cn = sq_take_id(p); if (!cn) break;
                if (!sq_expect_ch(p, "=")) { free(cn); break; }
                SqExpr *e = sq_parse_expr(p);
                s->set_cols = (char **)xrealloc(s->set_cols, sizeof(char *) * (size_t)(s->nset + 1));
                s->set_exprs = (SqExpr **)xrealloc(s->set_exprs, sizeof(SqExpr *) * (size_t)(s->nset + 1));
                s->set_cols[s->nset] = cn; s->set_exprs[s->nset] = e; s->nset++;
            }
            if (!sq_accept_ch(p, ",")) break;
        }
        if (sq_accept_kw(p, "FROM")) {
            for (;;) {
                if (!sq_parse_update_from_item(p, s)) break;
                for (;;) {
                    int jt = 0;
                    if (sq_accept_kw(p, "JOIN")) { jt = 1; }
                    else if (sq_accept_kw(p, "INNER")) { if (!sq_expect_kw(p, "JOIN")) break; jt = 1; }
                    else if (sq_accept_kw(p, "CROSS")) { if (!sq_expect_kw(p, "JOIN")) break; jt = 0; }
                    else if (sq_accept_kw(p, "LEFT")) { sq_accept_kw(p, "OUTER"); if (!sq_expect_kw(p, "JOIN")) break; jt = 2; }
                    else if (sq_accept_kw(p, "RIGHT")) { sq_accept_kw(p, "OUTER"); if (!sq_expect_kw(p, "JOIN")) break; jt = 3; }
                    else if (sq_accept_kw(p, "FULL")) { sq_accept_kw(p, "OUTER"); if (!sq_expect_kw(p, "JOIN")) break; jt = 4; }
                    else break;
                    if (!sq_parse_update_from_item(p, s)) break;
                    s->from_jtypes[s->nfrom - 1] = jt;
                    if (sq_accept_kw(p, "ON")) s->from_joins[s->nfrom - 1] = sq_parse_expr(p);
                }
                if (sq_accept_ch(p, ",")) continue;
                break;
            }
        }
        if (sq_accept_kw(p, "WHERE")) s->where = sq_parse_expr(p);
        if (sq_accept_kw(p, "RETURNING")) sq_parse_returning(p, s);
        return s;
    }
    if (sq_accept_kw(p, "DELETE")) {
        s = sq_stmt_new(ST_DELETE);
        if (!sq_expect_kw(p, "FROM")) { sq_stmt_free(s); return NULL; }
        s->table = sq_take_qname(p);
        int had_as = sq_accept_kw(p, "AS");
        if (had_as || ((sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) && (sq_cur(p)->kind != SQ_TK_ID || !sq_is_clause_kw(sq_cur(p))))) s->alias = sq_take_alias_name(p);
        if (!sq_parse_index_hint(p, &s->idx_hint, &s->not_indexed)) { sq_stmt_free(s); return NULL; }
        if (sq_accept_kw(p, "WHERE")) s->where = sq_parse_expr(p);
        if (sq_accept_kw(p, "RETURNING")) sq_parse_returning(p, s);
        return s;
    }
    if (sq_accept_kw(p, "ALTER")) {
        s = sq_stmt_new(ST_ALTER_TABLE);
        if (!sq_expect_kw(p, "TABLE")) { sq_stmt_free(s); return NULL; }
        s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
        if (sq_accept_kw(p, "RENAME")) {
            if (sq_accept_kw(p, "TO")) { s->alias = sq_take_id(p); s->alter_action = 1; }
            else if (sq_accept_kw(p, "COLUMN")) {
                s->alter_col = sq_take_id(p);
                if (sq_expect_kw(p, "TO")) s->alias = sq_take_id(p);
                s->alter_action = 3;
            } else sq_perr(p, "near syntax error: expected TO or COLUMN");
        } else if (sq_accept_kw(p, "ADD")) {
            sq_accept_kw(p, "COLUMN");
            s->alter_action = 2;
            s->alter_col = sq_take_id(p);
            char tybuf[128]; tybuf[0] = 0;
            if (sq_cur(p)->kind == SQ_TK_ID && !sq_is_kw(sq_cur(p), "PRIMARY") && !sq_is_kw(sq_cur(p), "NOT") &&
                !sq_is_kw(sq_cur(p), "NULL") && !sq_is_kw(sq_cur(p), "UNIQUE") && !sq_is_kw(sq_cur(p), "DEFAULT") &&
                !sq_is_kw(sq_cur(p), "CHECK") && !sq_is_kw(sq_cur(p), "REFERENCES") && !sq_is_kw(sq_cur(p), "COLLATE") && !sq_is_kw(sq_cur(p), "CONSTRAINT") &&
                !sq_is_kw(sq_cur(p), "GENERATED") && !sq_is_kw(sq_cur(p), "AS") && !sq_is_kw(sq_cur(p), "STORED") && !sq_is_kw(sq_cur(p), "VIRTUAL")) {
                char *ty = sq_take_id(p);
                if (ty) { snprintf(tybuf, sizeof(tybuf), "%s", ty); free(ty); }
                if (sq_accept_ch(p, "(")) { int d = 1; while (sq_cur(p)->kind != SQ_TK_EOF && d > 0) { if (sq_is_ch(sq_cur(p), "(")) d++; else if (sq_is_ch(sq_cur(p), ")")) d--; sq_next(p); } }
            }
            s->alter_type = xstrdup(tybuf);
            char *acname = NULL;
            for (;;) {
                if (sq_accept_kw(p, "CONSTRAINT")) { free(acname); acname = sq_take_id(p); if (!acname) break; continue; }
                if (sq_accept_kw(p, "NOT")) { free(acname); acname = NULL; sq_expect_kw(p, "NULL"); s->alter_notnull = 1; }
                else if (sq_accept_kw(p, "NULL")) { free(acname); acname = NULL; }
                else if (sq_accept_kw(p, "UNIQUE")) { free(acname); acname = NULL; s->alter_unique = 1; }
                else if (sq_accept_kw(p, "DEFAULT")) { free(acname); acname = NULL; sq_expr_free(s->alter_def); s->alter_def = sq_parse_expr(p); }
                else if (sq_accept_kw(p, "COLLATE")) { free(acname); acname = NULL; free(s->alter_coll); s->alter_coll = sq_parse_coll_name(p); }
                else if (sq_accept_kw(p, "GENERATED") || sq_is_kw(sq_cur(p), "AS")) {
                    free(acname); acname = NULL;
                    if (sq_is_kw(sq_cur(p), "AS") || sq_accept_kw(p, "ALWAYS")) { }
                    if (!sq_accept_kw(p, "AS")) break;
                    if (!sq_expect_ch(p, "(")) break;
                    int ge0 = p->pos;
                    SqExpr *ge = sq_parse_expr(p);
                    if (!ge || p->err) { sq_expr_free(ge); break; }
                    int ge1 = p->pos;
                    free(s->alter_gen_expr);
                    s->alter_gen_expr = sq_stmt_src_slice(p->src, &p->tl, ge0, ge1 < p->tl.n ? ge1 : ge0);
                    if (!s->alter_gen_expr) s->alter_gen_expr = xstrdup("");
                    sq_expr_free(ge);
                    if (!sq_expect_ch(p, ")")) break;
                    if (sq_accept_kw(p, "STORED")) s->alter_gen_stored = 1;
                    else { sq_accept_kw(p, "VIRTUAL"); s->alter_gen_stored = 0; }
                }
                else if (sq_accept_kw(p, "CHECK")) {
                    if (!sq_expect_ch(p, "(")) break;
                    int e0 = p->pos;
                    SqExpr *ce = sq_parse_expr(p);
                    if (!ce || p->err) { sq_expr_free(ce); break; }
                    char *etxt = sq_stmt_src_slice(p->src, &p->tl, e0, p->pos);
                    sq_stmt_add_check(s, acname, etxt ? etxt : "", -1);
                    free(etxt); sq_expr_free(ce); free(acname); acname = NULL;
                    if (!sq_expect_ch(p, ")")) break;
                }
                else break;
            }
            free(acname);
        } else if (sq_accept_kw(p, "DROP")) {
            sq_accept_kw(p, "COLUMN");
            s->alter_action = 4;
            s->alter_col = sq_take_id(p);
        } else sq_perr(p, "near syntax error: expected RENAME, ADD or DROP");
        return s;
    }
    if (sq_accept_kw(p, "CREATE")) {
        int create_temp_flag = 0;
        if (sq_accept_kw(p, "TEMP") || sq_accept_kw(p, "TEMPORARY")) create_temp_flag = 1;
        int create_unique = sq_accept_kw(p, "UNIQUE");
        int create_virtual = sq_accept_kw(p, "VIRTUAL");
        if (sq_accept_kw(p, "TABLE")) {
            s = sq_stmt_new(ST_CREATE_TABLE);
            s->create_temp = create_temp_flag;
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "NOT"); sq_expect_kw(p, "EXISTS"); s->if_not_exists = 1; }
            s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
            if (create_virtual) {
                if (!sq_expect_kw(p, "USING")) { sq_stmt_free(s); return NULL; }
                char *mod = sq_take_id(p);
                if (!mod || (strcasecmp(mod, "fts5") && strcasecmp(mod, "fts5vocab"))) {
                    char vm[200]; snprintf(vm, sizeof(vm), "no such module: %s", mod ? mod : ""); free(mod);
                    sq_perr(p, vm); sq_stmt_free(s); return NULL;
                }
                int is_vocab_mod = !strcasecmp(mod, "fts5vocab");
                free(mod);
                if (is_vocab_mod) {
                    s->create_vocab = 1;
                    if (!sq_expect_ch(p, "(")) { sq_stmt_free(s); return NULL; }
                    while (!p->err && sq_cur(p)->kind != SQ_TK_EOF) {
                        if (sq_accept_ch(p, ")")) break;
                        if (sq_cur(p)->kind == SQ_TK_ID || sq_cur(p)->kind == SQ_TK_STR) {
                            char *av = xstrdup(sq_cur(p)->s ? sq_cur(p)->s : "");
                            if (s->vocab_argc == 0) s->vocab_target = av;
                            else if (s->vocab_argc == 1) s->vocab_mode = av;
                            else free(av);
                            s->vocab_argc++; sq_next(p);
                        } else { sq_next(p); }
                        if (sq_accept_ch(p, ",")) continue;
                        if (sq_accept_ch(p, ")")) break;
                    }
                    return s;
                }
                s->create_fts = 1;
                if (!sq_expect_ch(p, "(")) { sq_stmt_free(s); return NULL; }
                int segstart = 1;
                while (!p->err && sq_cur(p)->kind != SQ_TK_EOF) {
                    if (sq_accept_ch(p, ")")) break;
                    if (segstart) {
                        if (sq_cur(p)->kind == SQ_TK_ID) {
                            const char *nm = sq_cur(p)->s;
                            int opt = !strcasecmp(nm,"tokenize")||!strcasecmp(nm,"content")||!strcasecmp(nm,"prefix")||!strcasecmp(nm,"content_rowid")||!strcasecmp(nm,"contentless_delete")||!strcasecmp(nm,"columnsize")||!strcasecmp(nm,"detail")||!strcasecmp(nm,"rank")||!strcasecmp(nm,"locale");
                            int eq = sq_is_ch(sq_peek(p,1), "=");
                            if (!opt && !eq) {
                                char *cn = sq_take_id(p);
                                s->cnames = (char **)xrealloc(s->cnames, sizeof(char *) * (size_t)(s->ncols + 1));
                                s->ctypes = (char **)xrealloc(s->ctypes, sizeof(char *) * (size_t)(s->ncols + 1));
                                s->ccoll = (char **)xrealloc(s->ccoll, sizeof(char *) * (size_t)(s->ncols + 1));
                                s->cpk = (int *)xrealloc(s->cpk, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cpk_desc = (int *)xrealloc(s->cpk_desc, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cnotnull = (int *)xrealloc(s->cnotnull, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cunique = (int *)xrealloc(s->cunique, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cautoin = (int *)xrealloc(s->cautoin, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cdef_idx = (int *)xrealloc(s->cdef_idx, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cdef_exprs = (SqExpr **)xrealloc(s->cdef_exprs, sizeof(SqExpr *) * (size_t)(s->ncols + 1));
                                s->cunidx = (int *)xrealloc(s->cunidx, sizeof(int) * (size_t)(s->ncols + 1));
                                s->cunidx[s->ncols] = 0;
                                s->cnames[s->ncols] = cn; s->ctypes[s->ncols] = xstrdup(""); s->ccoll[s->ncols] = NULL;
                                s->cpk[s->ncols] = 0; s->cpk_desc[s->ncols] = 0; s->cnotnull[s->ncols] = 0; s->cunique[s->ncols] = 0; s->cautoin[s->ncols] = 0; s->cdef_idx[s->ncols] = -1; s->cdef_exprs[s->ncols] = NULL;
                                s->ncols++;
                            }
                        }
                        if (s->create_fts && sq_cur(p)->kind == SQ_TK_ID && sq_cur(p)->s && !strcasecmp(sq_cur(p)->s, "tokenize") && sq_is_ch(sq_peek(p,1), "=")) {
                            sq_next(p); sq_next(p);
                            if ((sq_cur(p)->kind == SQ_TK_STR || sq_cur(p)->kind == SQ_TK_ID) && sq_cur(p)->s) {
                                SqFtsCfg cfg; char em[160] = "";
                                if (!sq_fts_cfg_parse(sq_cur(p)->s, &cfg, em, (int)sizeof(em))) {
                                    sq_perr(p, em[0] ? em : "error in tokenizer constructor");
                                } else {
                                    s->fts_porter = cfg.porter; s->fts_trigram = cfg.trigram;
                                    s->fts_trigram_cs = cfg.trigram_cs; s->fts_trigram_rd = cfg.trigram_rd;
                                    s->fts_ascii = cfg.ascii; s->fts_rd = cfg.rd; s->fts_has_cats = cfg.has_cats; s->fts_cat_mask = cfg.cat_mask;
                                    memcpy(s->fts_tchars, cfg.tchars, sizeof(s->fts_tchars));
                                    memcpy(s->fts_seps, cfg.seps, sizeof(s->fts_seps));
                                    s->n_fts_tchars = cfg.ntchars; s->n_fts_seps = cfg.nseps;
                                }
                                sq_next(p);
                            }
                        }
                        if (s->create_fts && sq_cur(p)->kind == SQ_TK_ID && sq_cur(p)->s && sq_is_ch(sq_peek(p,1), "=")) {
                            const char *onm = sq_cur(p)->s;
                            if (!strcasecmp(onm, "content") || !strcasecmp(onm, "contentless_delete") || !strcasecmp(onm, "content_rowid")) {
                                sq_next(p); sq_next(p);
                                int ival = 0;
                                const char *sv = NULL;
                                if (sq_cur(p)->kind == SQ_TK_INT) ival = (int)sq_cur(p)->i;
                                else if (sq_cur(p)->kind == SQ_TK_STR || sq_cur(p)->kind == SQ_TK_ID) sv = sq_cur(p)->s;
                                if (!strcasecmp(onm, "content_rowid")) {
                                    free(s->fts_content_rowid); s->fts_content_rowid = sv ? xstrdup(sv) : NULL;
                                } else {
                                    if (sv) ival = atoi(sv);
                                    if (!strcasecmp(onm, "content")) {
                                        free(s->fts_content); s->fts_content = NULL;
                                        if (sv && sv[0]) { s->fts_contentless = 0; s->fts_content = xstrdup(sv); }
                                        else s->fts_contentless = 1;
                                    } else s->fts_contentless_delete = ival ? 1 : 0;
                                }
                                sq_next(p);
                            }
                        }
                        segstart = 0;
                        continue;
                    } else if (s->ncols > 0 && sq_cur(p)->kind == SQ_TK_ID && sq_cur(p)->s && !strcasecmp(sq_cur(p)->s, "UNINDEXED")) {
                        s->cunidx[s->ncols - 1] = 1;
                    }
                    if (sq_accept_ch(p, ",")) { segstart = 1; continue; }
                    sq_next(p);
                }
                return s;
            }
            if (sq_accept_kw(p, "AS")) {
                if (!sq_is_kw(sq_cur(p), "SELECT") && !sq_is_kw(sq_cur(p), "VALUES") && !sq_is_kw(sq_cur(p), "WITH")) { sq_perr(p, "near syntax error: expected SELECT"); sq_stmt_free(s); return NULL; }
                s->as_query = sq_parse_stmt(p);
                if (!s->as_query) { sq_stmt_free(s); return NULL; }
                s->create_as = 1;
                return s;
            }
            if (!sq_expect_ch(p, "(")) { sq_stmt_free(s); return NULL; }
            int depth = 0;
            while (!p->err && sq_cur(p)->kind != SQ_TK_EOF) {
                if (depth == 0 && sq_is_ch(sq_cur(p), ")")) { sq_next(p); break; }
                if (depth == 0 && (sq_is_kw(sq_cur(p), "PRIMARY") || sq_is_kw(sq_cur(p), "UNIQUE") || sq_is_kw(sq_cur(p), "CHECK") || sq_is_kw(sq_cur(p), "FOREIGN") || sq_is_kw(sq_cur(p), "CONSTRAINT"))) {
                    if (!sq_parse_table_cons(p, s)) { sq_stmt_free(s); return NULL; }
                    continue;
                }
                if (sq_cur(p)->kind != SQ_TK_ID) { sq_next(p); continue; }
                char *cn = sq_take_id(p);
                char tybuf[128]; tybuf[0] = 0;
                if (sq_cur(p)->kind == SQ_TK_ID && !sq_is_kw(sq_cur(p), "PRIMARY") && !sq_is_kw(sq_cur(p), "NOT") && !sq_is_kw(sq_cur(p), "NULL") && !sq_is_kw(sq_cur(p), "UNIQUE") && !sq_is_kw(sq_cur(p), "DEFAULT") && !sq_is_kw(sq_cur(p), "CHECK") && !sq_is_kw(sq_cur(p), "REFERENCES") && !sq_is_kw(sq_cur(p), "COLLATE") && !sq_is_kw(sq_cur(p), "GENERATED") && !sq_is_kw(sq_cur(p), "AS") && !sq_is_kw(sq_cur(p), "STORED") && !sq_is_kw(sq_cur(p), "VIRTUAL")) {
                    int t0 = p->pos;
                    while (sq_cur(p)->kind == SQ_TK_ID &&
                           !sq_is_kw(sq_cur(p), "PRIMARY") && !sq_is_kw(sq_cur(p), "NOT") && !sq_is_kw(sq_cur(p), "NULL") &&
                           !sq_is_kw(sq_cur(p), "UNIQUE") && !sq_is_kw(sq_cur(p), "DEFAULT") && !sq_is_kw(sq_cur(p), "CHECK") &&
                           !sq_is_kw(sq_cur(p), "REFERENCES") && !sq_is_kw(sq_cur(p), "COLLATE") && !sq_is_kw(sq_cur(p), "GENERATED") &&
                           !sq_is_kw(sq_cur(p), "AS") && !sq_is_kw(sq_cur(p), "STORED") && !sq_is_kw(sq_cur(p), "VIRTUAL")) {
                        sq_next(p);
                        if (sq_accept_ch(p, "(")) { int d = 1; while (sq_cur(p)->kind != SQ_TK_EOF && d > 0) { if (sq_is_ch(sq_cur(p), "(")) d++; else if (sq_is_ch(sq_cur(p), ")")) d--; sq_next(p); } }
                    }
                    if (p->pos > t0) {
                        char *ty = sq_stmt_src_slice(p->src, &p->tl, t0, p->pos < p->tl.n ? p->pos : p->tl.n - 1);
                        if (ty) {
                            /* SQLite canonicalizes bare built-in type keywords to upper case. */
                            if (!strcasecmp(ty, "int")) snprintf(tybuf, sizeof(tybuf), "INT");
                            else if (!strcasecmp(ty, "integer")) snprintf(tybuf, sizeof(tybuf), "INTEGER");
                            else if (!strcasecmp(ty, "text")) snprintf(tybuf, sizeof(tybuf), "TEXT");
                            else if (!strcasecmp(ty, "blob")) snprintf(tybuf, sizeof(tybuf), "BLOB");
                            else if (!strcasecmp(ty, "real")) snprintf(tybuf, sizeof(tybuf), "REAL");
                            else snprintf(tybuf, sizeof(tybuf), "%s", ty);
                            free(ty);
                        }
                    }
                }
                int pk = 0, nn = 0, uq = 0, autoin = 0, pk_desc = 0;
                char *genexpr = NULL; int genstored = 0;
                SqExpr *defexpr = NULL;
                char *colcoll = NULL;
                char *ccname = NULL;
                for (;;) {
                    if (sq_accept_kw(p, "CONSTRAINT")) { free(ccname); ccname = sq_take_id(p); if (!ccname) break; continue; }
                    if (sq_accept_kw(p, "PRIMARY")) { free(ccname); ccname = NULL; sq_expect_kw(p, "KEY"); pk = 1; if (sq_accept_kw(p, "ASC")) pk_desc = 0; else if (sq_accept_kw(p, "DESC")) pk_desc = 1; }
                    else if (sq_accept_kw(p, "AUTOINCREMENT")) { free(ccname); ccname = NULL; autoin = 1; }
                    else if (sq_accept_kw(p, "NOT")) { free(ccname); ccname = NULL; sq_expect_kw(p, "NULL"); nn = 1; }
                    else if (sq_accept_kw(p, "NULL")) { free(ccname); ccname = NULL; }
                    else if (sq_accept_kw(p, "UNIQUE")) { free(ccname); ccname = NULL; uq = 1; }
                    else if (sq_accept_kw(p, "DEFAULT")) {
                        free(ccname); ccname = NULL;
                        sq_expr_free(defexpr);
                        defexpr = sq_parse_expr(p);
                    } else if (sq_accept_kw(p, "GENERATED") || sq_is_kw(sq_cur(p), "AS")) {
                        if (sq_is_kw(sq_cur(p), "AS") || sq_accept_kw(p, "ALWAYS")) { /* ok */ }
                        if (!sq_accept_kw(p, "AS")) { break; }
                        if (!sq_expect_ch(p, "(")) break;
                        int ge0 = p->pos;
                        SqExpr *ge = sq_parse_expr(p);
                        if (!ge || p->err) { sq_expr_free(ge); break; }
                        int ge1 = p->pos;
                        free(genexpr);
                        genexpr = sq_stmt_src_slice(p->src, &p->tl, ge0, ge1 < p->tl.n ? ge1 : ge0);
                        if (!genexpr) genexpr = xstrdup("");
                        sq_expr_free(ge);
                        if (!sq_expect_ch(p, ")")) break;
                        if (sq_accept_kw(p, "STORED")) genstored = 1;
                        else { sq_accept_kw(p, "VIRTUAL"); genstored = 0; }
                        free(ccname); ccname = NULL;
                    } else if (sq_accept_kw(p, "CHECK")) {
                        if (!sq_expect_ch(p, "(")) break;
                        int e0 = p->pos;
                        SqExpr *ce = sq_parse_expr(p);
                        if (!ce || p->err) { sq_expr_free(ce); break; }
                        int e1 = p->pos;
                        char *etxt = sq_stmt_src_slice(p->src, &p->tl, e0, e1 < p->tl.n ? e1 : e0);
                        sq_stmt_add_check(s, ccname, etxt ? etxt : "", s->ncols);
                        free(etxt); sq_expr_free(ce); free(ccname); ccname = NULL;
                        if (!sq_expect_ch(p, ")")) break;
                    } else if (sq_accept_kw(p, "COLLATE")) { free(ccname); ccname = NULL; free(colcoll); colcoll = sq_parse_coll_name(p); }
                    else if (sq_accept_kw(p, "REFERENCES")) {
                        SqFKDef *f = sq_stmt_add_fk(s, ccname); sq_fk_add_from(f, cn);
                        if (!sq_parse_fk_tail(p, f)) { free(ccname); ccname = NULL; break; }
                        free(ccname); ccname = NULL;
                    }
                    else break;
                }
                free(ccname);
                s->cnames = (char **)xrealloc(s->cnames, sizeof(char *) * (size_t)(s->ncols + 1));
                s->ctypes = (char **)xrealloc(s->ctypes, sizeof(char *) * (size_t)(s->ncols + 1));
                s->ccoll = (char **)xrealloc(s->ccoll, sizeof(char *) * (size_t)(s->ncols + 1));
                s->cpk = (int *)xrealloc(s->cpk, sizeof(int) * (size_t)(s->ncols + 1));
                s->cpk_desc = (int *)xrealloc(s->cpk_desc, sizeof(int) * (size_t)(s->ncols + 1));
                s->cnotnull = (int *)xrealloc(s->cnotnull, sizeof(int) * (size_t)(s->ncols + 1));
                s->cunique = (int *)xrealloc(s->cunique, sizeof(int) * (size_t)(s->ncols + 1));
                s->cautoin = (int *)xrealloc(s->cautoin, sizeof(int) * (size_t)(s->ncols + 1));
                s->cdef_idx = (int *)xrealloc(s->cdef_idx, sizeof(int) * (size_t)(s->ncols + 1));
                s->cdef_exprs = (SqExpr **)xrealloc(s->cdef_exprs, sizeof(SqExpr *) * (size_t)(s->ncols + 1));
                s->cdef_exprs[s->ncols] = defexpr;
                s->cgen_expr = (char **)xrealloc(s->cgen_expr, sizeof(char *) * (size_t)(s->ncols + 1));
                s->cgen_stored = (int *)xrealloc(s->cgen_stored, sizeof(int) * (size_t)(s->ncols + 1));
                s->cgen_expr[s->ncols] = genexpr; s->cgen_stored[s->ncols] = genstored;
                s->cnames[s->ncols] = cn; s->ctypes[s->ncols] = xstrdup(tybuf);
                s->ccoll[s->ncols] = colcoll;
                s->cpk[s->ncols] = pk; s->cnotnull[s->ncols] = nn; s->cunique[s->ncols] = uq;
                s->cpk_desc[s->ncols] = pk_desc;
                s->cautoin[s->ncols] = autoin; s->cdef_idx[s->ncols] = -1;
                if (pk && autoin) s->auto_col = s->ncols;
                if (pk || uq) {
                    SqConsDef *cd = sq_stmt_add_cons(s, pk ? 1 : 0);
                    sq_stmt_cons_add_name(cd, cn);
                    s->cpk[s->ncols] = pk; s->cunique[s->ncols] = uq;
                }
                s->ncols++;
                if (sq_accept_ch(p, ",")) continue;
                sq_expect_ch(p, ")"); break;
            }
            for (;;) {
                if (sq_accept_kw(p, "WITHOUT")) {
                    if (!sq_expect_kw(p, "ROWID")) { sq_stmt_free(s); return NULL; }
                    s->create_without_rowid = 1;
                } else if (sq_accept_kw(p, "STRICT")) {
                    s->create_strict = 1;
                } else break;
                sq_accept_ch(p, ",");
            }
            return s;
        }
        if (sq_accept_kw(p, "VIEW")) {
            s = sq_stmt_new(ST_CREATE_VIEW);
            s->create_temp = create_temp_flag;
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "NOT"); sq_expect_kw(p, "EXISTS"); s->if_not_exists = 1; }
            s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
            if (sq_accept_ch(p, "(")) {
                for (;;) {
                    char *cn = sq_take_id(p); if (!cn) break;
                    s->vcols = (char **)xrealloc(s->vcols, sizeof(char *) * (size_t)(s->nvcols + 1));
                    s->vcols[s->nvcols++] = cn;
                    if (sq_accept_ch(p, ",")) continue;
                    if (!sq_expect_ch(p, ")")) { sq_stmt_free(s); return NULL; }
                    break;
                }
            }
            if (!sq_expect_kw(p, "AS")) { sq_stmt_free(s); return NULL; }
            int qstart = p->pos;
            if (!sq_is_kw(sq_cur(p), "SELECT") && !sq_is_kw(sq_cur(p), "VALUES") && !sq_is_kw(sq_cur(p), "WITH")) { sq_perr(p, "near \"\": syntax error (expected SELECT)"); sq_stmt_free(s); return NULL; }
            s->view_query = sq_parse_stmt(p);
            if (!s->view_query || p->err || s->view_query->kind != ST_SELECT) {
                if (!p->err) sq_perr(p, "near syntax error: views may only be created on SELECT");
                sq_stmt_free(s); return NULL;
            }
            for (int ti = qstart; ti < p->pos && ti < p->tl.n; ti++) {
                if (p->tl.t[ti].kind == SQ_TK_PARAM) { sq_perr(p, "parameters are not allowed in views"); sq_stmt_free(s); return NULL; }
            }
            return s;
        }
        if (sq_accept_kw(p, "INDEX")) {
            if (create_temp_flag) { sq_perr(p, "near \"INDEX\": syntax error"); return NULL; }
            s = sq_stmt_new(ST_CREATE_INDEX);
            s->create_temp = create_temp_flag;
            s->idx_unique = create_unique;
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "NOT"); sq_expect_kw(p, "EXISTS"); s->if_not_exists = 1; }
            s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
            if (!sq_expect_kw(p, "ON")) { sq_stmt_free(s); return NULL; }
            s->alias = sq_take_qname(p); if (!s->alias) { sq_stmt_free(s); return NULL; }
            if (!sq_expect_ch(p, "(")) { sq_stmt_free(s); return NULL; }
            for (;;) {
                char *cn = NULL; SqExpr *kex = NULL; char *icoll = NULL;
                if (sq_cur(p)->kind == SQ_TK_ID) {
                    int save = p->pos;
                    cn = sq_take_id(p);
                    SqTok *nt = sq_cur(p);
                    int simple = sq_is_ch(nt, ",") || sq_is_ch(nt, ")") || sq_is_kw(nt, "COLLATE") || sq_is_kw(nt, "ASC") || sq_is_kw(nt, "DESC");
                    if (!simple) { free(cn); cn = NULL; p->pos = save; kex = sq_parse_expr(p); if (!kex) { sq_stmt_free(s); return NULL; } }
                } else {
                    kex = sq_parse_expr(p); if (!kex) { sq_stmt_free(s); return NULL; }
                }
                if (sq_accept_kw(p, "COLLATE")) {
                    icoll = sq_parse_coll_name(p);
                    if (kex && !icoll) { sq_expr_free(kex); sq_stmt_free(s); return NULL; }
                    if (kex && icoll) { free(kex->coll); kex->coll = xstrdup(icoll); }
                }
                int idesc = 0;
                if (sq_accept_kw(p, "DESC")) idesc = 1; else sq_accept_kw(p, "ASC");
                s->vcols = (char **)xrealloc(s->vcols, sizeof(char *) * (size_t)(s->nvcols + 1));
                s->icolls = (char **)xrealloc(s->icolls, sizeof(char *) * (size_t)(s->nvcols + 1));
                s->idesc = (int *)xrealloc(s->idesc, sizeof(int) * (size_t)(s->nvcols + 1));
                s->vexprs = (SqExpr **)xrealloc(s->vexprs, sizeof(SqExpr *) * (size_t)(s->nvcols + 1));
                s->vcols[s->nvcols] = cn; s->icolls[s->nvcols] = icoll; s->idesc[s->nvcols] = idesc; s->vexprs[s->nvcols] = kex; s->nvcols++;
                if (sq_accept_ch(p, ",")) continue;
                if (!sq_expect_ch(p, ")")) { sq_stmt_free(s); return NULL; }
                break;
            }
            if (sq_accept_kw(p, "WHERE")) { s->idx_partial = 1; s->idx_partial_expr = sq_parse_expr(p); if (!s->idx_partial_expr) { sq_stmt_free(s); return NULL; } }
            return s;
        }
        if (sq_accept_kw(p, "TRIGGER")) {
            s = sq_stmt_new(ST_CREATE_TRIGGER);
            s->create_temp = create_temp_flag;
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "NOT"); sq_expect_kw(p, "EXISTS"); s->if_not_exists = 1; }
            s->table = sq_take_qname(p); if (!s->table) { sq_stmt_free(s); return NULL; }
            if (sq_accept_kw(p, "BEFORE")) s->trig_timing = 0;
            else if (sq_accept_kw(p, "AFTER")) s->trig_timing = 1;
            else if (sq_accept_kw(p, "INSTEAD")) { sq_expect_kw(p, "OF"); s->trig_timing = 2; }
            else s->trig_timing = 0;
            if (sq_accept_kw(p, "DELETE")) s->trig_event = 3;
            else if (sq_accept_kw(p, "INSERT")) s->trig_event = 1;
            else if (sq_accept_kw(p, "UPDATE")) {
                s->trig_event = 2;
                if (sq_accept_kw(p, "OF")) {
                    for (;;) {
                        char *cn = sq_take_id(p); if (!cn) { sq_stmt_free(s); return NULL; }
                        s->trig_update_cols = (char **)xrealloc(s->trig_update_cols, sizeof(char *) * (size_t)(s->ntrig_update_cols + 1));
                        s->trig_update_cols[s->ntrig_update_cols++] = cn;
                        if (!sq_accept_ch(p, ",")) break;
                    }
                }
            } else { sq_perr(p, "near syntax error: expected INSERT, UPDATE or DELETE"); sq_stmt_free(s); return NULL; }
            if (!sq_expect_kw(p, "ON")) { sq_stmt_free(s); return NULL; }
            s->alias = sq_take_qname(p); if (!s->alias) { sq_stmt_free(s); return NULL; }
            if (sq_accept_kw(p, "FOR")) { sq_expect_kw(p, "EACH"); sq_expect_kw(p, "ROW"); }
            if (sq_accept_kw(p, "WHEN")) { s->trig_when = sq_parse_expr(p); if (!s->trig_when) { sq_stmt_free(s); return NULL; } }
            if (!sq_expect_kw(p, "BEGIN")) { sq_stmt_free(s); return NULL; }
            for (;;) {
                while (sq_accept_ch(p, ";")) { }
                if (p->err) { sq_stmt_free(s); return NULL; }
                if (sq_is_kw(sq_cur(p), "END")) { sq_next(p); break; }
                if (sq_cur(p)->kind == SQ_TK_EOF) { sq_perr(p, "incomplete input"); sq_stmt_free(s); return NULL; }
                SqStmt *bs = sq_parse_stmt(p);
                if (!bs || p->err) { sq_stmt_free(bs); sq_stmt_free(s); return NULL; }
                s->trig_stmts = (SqStmt **)xrealloc(s->trig_stmts, sizeof(SqStmt *) * (size_t)(s->ntrig_stmts + 1));
                s->trig_stmts[s->ntrig_stmts++] = bs;
                sq_accept_ch(p, ";");
            }
            return s;
        }
        s = sq_stmt_new(ST_NOOP); sq_skip_until_terminator(p); return s;
    }
    if (sq_accept_kw(p, "DROP")) {
        if (sq_accept_kw(p, "TABLE")) {
            s = sq_stmt_new(ST_DROP_TABLE);
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "EXISTS"); s->if_exists = 1; }
            s->table = sq_take_qname(p);
            return s;
        }
        if (sq_accept_kw(p, "INDEX")) {
            s = sq_stmt_new(ST_DROP_INDEX);
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "EXISTS"); s->if_exists = 1; }
            s->table = sq_take_qname(p);
            return s;
        }
        if (sq_accept_kw(p, "VIEW")) {
            s = sq_stmt_new(ST_DROP_VIEW);
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "EXISTS"); s->if_exists = 1; }
            s->table = sq_take_qname(p);
            return s;
        }
        if (sq_accept_kw(p, "TRIGGER")) {
            s = sq_stmt_new(ST_DROP_TRIGGER);
            if (sq_accept_kw(p, "IF")) { sq_expect_kw(p, "EXISTS"); s->if_exists = 1; }
            s->table = sq_take_qname(p);
            return s;
        }
        sq_skip_until_terminator(p);
        return sq_stmt_new(ST_NOOP);
    }
    if (sq_accept_kw(p, "BEGIN")) { sq_accept_kw(p, "DEFERRED"); sq_accept_kw(p, "IMMEDIATE"); sq_accept_kw(p, "EXCLUSIVE"); sq_accept_kw(p, "TRANSACTION"); return sq_stmt_new(ST_BEGIN); }
    if (sq_accept_kw(p, "COMMIT") || sq_accept_kw(p, "END")) { sq_accept_kw(p, "TRANSACTION"); return sq_stmt_new(ST_COMMIT); }
    if (sq_accept_kw(p, "ROLLBACK")) {
        sq_accept_kw(p, "TRANSACTION");
        if (sq_accept_kw(p, "TO")) {
            sq_accept_kw(p, "SAVEPOINT");
            s = sq_stmt_new(ST_ROLLBACK_TO);
            s->table = sq_take_id(p);
            if (!s->table) { sq_stmt_free(s); return NULL; }
            return s;
        }
        sq_skip_until_terminator(p); return sq_stmt_new(ST_ROLLBACK);
    }
    if (sq_accept_kw(p, "SAVEPOINT")) {
        s = sq_stmt_new(ST_SAVEPOINT);
        s->table = sq_take_id(p);
        if (!s->table) { sq_stmt_free(s); return NULL; }
        return s;
    }
    if (sq_accept_kw(p, "RELEASE")) {
        sq_accept_kw(p, "SAVEPOINT");
        s = sq_stmt_new(ST_RELEASE);
        s->table = sq_take_id(p);
        if (!s->table) { sq_stmt_free(s); return NULL; }
        return s;
    }
    if (sq_accept_kw(p, "PRAGMA")) {
        s = sq_stmt_new(ST_PRAGMA);
        s->table = sq_take_id(p);
        if (!s->table) { sq_perr(p, "near syntax error: expected pragma name"); sq_stmt_free(s); return NULL; }
        if (sq_accept_ch(p, ".")) { char *t2 = sq_take_id(p); if (!t2) { sq_stmt_free(s); return NULL; } size_t l1 = strlen(s->table), l2 = strlen(t2); char *qq = (char *)xmalloc(l1 + l2 + 2); memcpy(qq, s->table, l1); qq[l1] = '.'; memcpy(qq + l1 + 1, t2, l2 + 1); free(s->table); free(t2); s->table = qq; }
        if (sq_accept_ch(p, "(")) {
            char *arg = NULL;
            if (sq_parse_pragma_arg(p, &arg)) { s->pragma_arg = arg; s->pragma_has_arg = 1; }
            else { sq_perr(p, "near syntax error: expected pragma argument"); sq_stmt_free(s); return NULL; }
            if (!sq_expect_ch(p, ")")) { sq_stmt_free(s); return NULL; }
        } else if (sq_accept_ch(p, "=")) {
            char *arg = NULL;
            if (sq_parse_pragma_arg(p, &arg)) { s->pragma_arg = arg; s->pragma_has_arg = 1; s->pragma_has_val = 1; }
            else { sq_perr(p, "near syntax error: expected pragma value"); sq_stmt_free(s); return NULL; }
        }
        return s;
    }
    if (sq_is_kw(sq_cur(p), "VACUUM")) {
        SqParser save = *p;
        sq_next(p);
        char *vsch = NULL;
        if (!sq_is_kw(sq_cur(p), "INTO")) vsch = sq_take_id(p);
        if (sq_accept_kw(p, "INTO")) {
            SqTok *pt = sq_cur(p);
            if (pt->kind != SQ_TK_STR && pt->kind != SQ_TK_ID) { free(vsch); *p = save; sq_skip_until_terminator(p); return sq_stmt_new(ST_NOOP); }
            s = sq_stmt_new(ST_VACUUM_INTO);
            s->table = vsch;
            s->attach_path = xstrdup(pt->s ? pt->s : "");
            sq_next(p);
            return s;
        }
        free(vsch);
        *p = save;
        sq_skip_until_terminator(p); return sq_stmt_new(ST_NOOP);
    }
    if (sq_is_kw(sq_cur(p), "ANALYZE") || sq_is_kw(sq_cur(p), "REINDEX")) {
        int is_analyze = sq_is_kw(sq_cur(p), "ANALYZE");
        sq_next(p);
        s = sq_stmt_new(is_analyze ? ST_ANALYZE : ST_REINDEX);
        if (sq_cur(p)->kind != SQ_TK_EOF && !sq_is_ch(sq_cur(p), ";")) {
            s->table = sq_take_qname(p);
            if (!s->table) { sq_stmt_free(s); return NULL; }
        }
        sq_skip_until_terminator(p);
        return s;
    }
    char m[160]; snprintf(m, sizeof(m), "near \"%s\": syntax error", sq_cur(p)->s ? sq_cur(p)->s : "");
    sq_perr(p, m);
    return NULL;
}
/* ---------- binding and JS conversion ---------- */
typedef struct {
    int argc;
    Value *argv;
    int named;
    Obj *obj;
    int pos;
    int allow_bare;
    int allow_unknown;
    int read_bigints;
    char *used[128];
    int nused;
} SqBind;

static void sq_throw_code(VM *vm, const char *type, const char *code, const char *msg) {
    if (vm_stopped(vm)) return;
    Value e = modx_make_error(vm, type, msg ? msg : "", code);
    vm->thrown = e;
    vm->throwing = 1;
}
static void sq_throw_sql(VM *vm, const char *msg) {
    sq_throw_code(vm, "Error", "ERR_SQLITE_ERROR", msg);
    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
        obj_set(vm->thrown.u.o, "errcode", v_num(1));
        obj_set(vm->thrown.u.o, "errstr", v_str(msg ? msg : ""));
    }
}
static int sq_val_to_js(VM *vm, const SqVal *v, int as_bigint, Value *out) {
    switch (v->t) {
        case SQ_NULL: *out = v_null(); return 1;
        case SQ_INT:
            if (as_bigint) {
                char b[64]; snprintf(b, sizeof(b), "%lld", v->i); int ok = 0;
                Value bi = bigint_from_cstr(vm, b, &ok);
                if (vm_stopped(vm)) return 0;
                *out = bi; return 1;
            }
            *out = v_num((double)v->i); return 1;
        case SQ_REAL: *out = v_num(v->r); return 1;
        case SQ_TEXT: *out = v_str(v->s ? v->s : ""); return 1;
        case SQ_BLOB: *out = cs_ta_from_buf(vm, v->b ? v->b : (const unsigned char *)"", (size_t)(v->len > 0 ? v->len : 0)); return !vm_stopped(vm);
    }
    *out = v_null(); return 1;
}
static int sq_js_to_val(VM *vm, Value v, int pnum, int read_bigints, SqVal *out) {
    sqval_null(out);
    if (v.t == V_NULL) return 1;
    if (v.t == V_UNDEF || v.t == V_BOOL) {
        char m[160]; snprintf(m, sizeof(m), "Provided value cannot be bound to SQLite parameter %d.", pnum > 0 ? pnum : 1);
        sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", m); return 0;
    }
    if (v.t == V_NUM) {
        double d = v.u.n;
        /* node:sqlite binds every JavaScript Number as a double (NaN becomes NULL). */
        if (isnan(d)) return 1;
        sqval_real(out, d);
        return 1;
    }
    if (v.t == V_STR) {
        const char *s = v.u.s ? v.u.s : "";
        /* decode WTF-8 / UTF-8 text as-is (lone surrogates replaced) */
        sqval_text(out, s, (int)strlen(s));
        return 1;
    }
    if (v.t == V_OBJ && v.u.o) {
        Obj *o = v.u.o;
        if (obj_has(o, "__bigint")) {
            Value bv = obj_get(o, "__bigint");
            const char *bs = bv.t == V_STR && bv.u.s ? bv.u.s : "0";
            char *ep = NULL; errno = 0; long long x = strtoll(bs, &ep, 10);
            if (errno == ERANGE) {
                sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_VALUE", "BigInt value is too large to bind.");
                return 0;
            }
            if (!read_bigints && (x > 9007199254740991LL || x < -9007199254740991LL)) {
                char m[192]; snprintf(m, sizeof(m), "Value is too large to be represented as a JavaScript number: %s", bs);
                sq_throw_code(vm, "RangeError", "ERR_OUT_OF_RANGE", m);
                return 0;
            }
            sqval_int(out, x); return 1;
        }
        if (o->type == OBJ_SYMBOL) {
            char m[160]; snprintf(m, sizeof(m), "Provided value cannot be bound to SQLite parameter %d.", pnum > 0 ? pnum : 1);
            sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", m); return 0;
        }
        unsigned char *p = NULL; int n = 0;
        if (modb_get_ta_bytes(vm, v, &p, &n)) {
            sqval_blob(out, p ? p : (const unsigned char *)"", n);
            free(p); return 1;
        }
        char m[160]; snprintf(m, sizeof(m), "Provided value cannot be bound to SQLite parameter %d.", pnum > 0 ? pnum : 1);
        sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", m);
        return 0;
    }
    char m[160]; snprintf(m, sizeof(m), "Provided value cannot be bound to SQLite parameter %d.", pnum > 0 ? pnum : 1);
    sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", m);
    return 0;
}
static int sq_bind_mark(SqBind *b, const char *key) {
    for (int i = 0; i < b->nused; i++) if (!strcmp(b->used[i], key)) return 0;
    if (b->nused < 128) { b->used[b->nused++] = xstrdup(key); return 1; }
    return 0;
}
static int sq_bind_named_lookup(VM *vm, SqBind *b, const char *name, int mark, Value *out) {
    if (!b || !b->named || !b->obj || !name) return 0;
    const char *keys[6]; int nk = 0; char k1[128], k2[128], k3[128];
    snprintf(k1, sizeof(k1), ":%s", name); snprintf(k2, sizeof(k2), "@%s", name); snprintf(k3, sizeof(k3), "$%s", name);
    if (b->allow_bare) keys[nk++] = name;
    keys[nk++] = k1; keys[nk++] = k2; keys[nk++] = k3; keys[nk] = NULL;
    for (int i = 0; keys[i]; i++) {
        if (obj_has(b->obj, keys[i])) {
            Prop *pr = obj_find_prop(b->obj, keys[i]);
            if (pr && pr->accessor) {
                Value rv = get_property(vm, v_obj(b->obj), keys[i]);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
                *out = rv;
            } else *out = pr ? pr->val : obj_get(b->obj, keys[i]);
            if (mark) sq_bind_mark(b, keys[i]);
            return 1;
        }
    }
    return 0;
}
static int sq_bind_get(VM *vm, SqBind *b, int pidx, int has_name, const char *name, SqVal *out, int mark) {
    sqval_null(out);
    if (has_name && name && *name) {
        if (b && b->named && b->obj) {
            Value v;
            if (sq_bind_named_lookup(vm, b, name, mark, &v)) {
                if (vm_stopped(vm)) return 0;
                return sq_js_to_val(vm, v, pidx > 0 ? pidx : 1, b ? b->read_bigints : 0, out);
            }
            if (!b->allow_bare) {
                char k[160]; snprintf(k, sizeof(k), ":%s", name);
                if (obj_has(b->obj, k)) {
                    Value v = get_property(vm, v_obj(b->obj), k);
                    if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
                    if (mark) sq_bind_mark(b, k);
                    return sq_js_to_val(vm, v, pidx > 0 ? pidx : 1, b ? b->read_bigints : 0, out);
                }
            }
            return 1; /* missing named parameter binds NULL */
        }
        if (b && !b->named) {
            int idx = pidx > 0 ? pidx - 1 : b->pos;
            if (idx >= 0 && idx < b->argc) {
                if (idx == b->pos) b->pos++;
                Value v = b->argv[idx];
                return sq_js_to_val(vm, v, idx + 1, b ? b->read_bigints : 0, out);
            }
        }
        return 1;
    }
    if (b && b->named && b->obj) {
        if (pidx > 0 && b->pos < b->argc) {
            Value v = b->argv[b->pos++]; return sq_js_to_val(vm, v, b->pos, b ? b->read_bigints : 0, out);
        }
        return 1;
    }
    if (b && !b->named) {
        int idx = pidx > 0 ? pidx - 1 : b->pos;
        if (idx >= 0 && idx < b->argc) {
            if (idx == b->pos) b->pos++;
            Value v = b->argv[idx];
            return sq_js_to_val(vm, v, idx + 1, b ? b->read_bigints : 0, out);
        }
    }
    return 1;
}
static int sq_bind_finish(VM *vm, SqBind *b) {
    if (!vm_stopped(vm) && b && b->named && b->obj && !b->allow_unknown) {
        for (Prop *pr = b->obj->props; pr; pr = pr->next) {
            if (!pr->key || pr->key[0] == '\001' || !pr->enumerable) continue;
            if (!strncmp(pr->key, "Symbol.", 7)) continue;
            int used = 0;
            for (int i = 0; i < b->nused; i++) if (!strcmp(b->used[i], pr->key)) { used = 1; break; }
            if (!used) {
                char msg[200]; snprintf(msg, sizeof(msg), "Unknown named parameter '%s'", pr->key);
                sq_throw_code(vm, "TypeError", "ERR_INVALID_STATE", msg);
                return 0;
            }
        }
    }
    return !vm_stopped(vm);
}
static void sq_bind_clear(SqBind *b) {
    for (int i = 0; i < b->nused; i++) free(b->used[i]);
    b->nused = 0;
}

/* ---------- expression evaluator ---------- */
typedef struct SqEvalTag {
    VM *vm;
    SqDb *db;
    SqBind *bind;
    SqTable *table;
    const char *alias;
    SqRow *row;
    SqRow **grows;
    int ngrows;
    SqTable *tables[16];
    const char *aliases[16];
    int offsets[16];
    unsigned char *hidden[16];
    int nsources;
    char **out_names;
    SqVal *out_vals;
    int nout;
    struct SqEvalTag *outer;
    SqVal *excl_vals;
    int excl_ncol;
    struct SqWinCol *wincols;
    int nwincols;
    int win_row;
    int prefer_target; /* resolve unqualified ambiguous columns to target (source 0) */
    int nmerge;
    int mleft[64], mright[64];
} SqEval;
static SqEval *g_sq_eval_outer = NULL;
static const char *sq_expr_coll_ctx(SqEval *ctx, SqExpr *e) {
    if (!e) return NULL;
    if (e->coll) return e->coll;
    if (e->kind == EX_COL && e->name) {
        if (ctx->nsources > 0) {
            for (int si = 0; si < ctx->nsources; si++) {
                SqTable *st = ctx->tables[si];
                if (!st) continue;
                if (e->table && strcasecmp(e->table, ctx->aliases[si])) continue;
                int ci = sq_table_col(st, e->name);
                if (ci >= 0) return st->cols[ci].coll;
            }
        } else if (ctx->table) {
            if (!e->table || !strcasecmp(e->table, ctx->alias ? ctx->alias : ctx->table->name)) {
                int ci = sq_table_col(ctx->table, e->name);
                if (ci >= 0) return ctx->table->cols[ci].coll;
            }
        }
        if (ctx->outer) return sq_expr_coll_ctx(ctx->outer, e);
        if (ctx->out_names && ctx->out_vals) {
            for (int oi = 0; oi < ctx->nout; oi++) if (ctx->out_names[oi] && !strcasecmp(ctx->out_names[oi], e->name)) return NULL;
        }
    }
    return NULL;
}
static const char *sq_pair_coll(SqEval *ctx, SqExpr *a, SqExpr *b) {
    if (a && a->coll) return a->coll;
    if (b && b->coll) return b->coll;
    const char *ac = sq_expr_coll_ctx(ctx, a);
    if (ac) return ac;
    return sq_expr_coll_ctx(ctx, b);
}

static int sq_expr_aff(SqEval *ctx, SqExpr *e);
static int sq_subquery_col_aff(SqDb *db, struct SqStmt *sub, int idx) {
    if (!sub || !sub->items || idx < 0 || idx >= sub->nitems) return SQ_AFF_BLOB;
    SqEval tmp; memset(&tmp, 0, sizeof(tmp)); tmp.db = db;
    if (sub->table && !sub->derived) {
        SqTable *t = sq_find_table(db, sub->table);
        if (t && tmp.nsources < 16) {
            tmp.tables[tmp.nsources] = t;
            tmp.aliases[tmp.nsources] = sub->alias ? sub->alias : t->name;
            tmp.nsources++;
        }
    } else if (sub->derived && sub->nitems > idx) {
        return sq_subquery_col_aff(db, sub->derived, idx);
    }
    for (int j = 0; j < sub->njoins && tmp.nsources < 16; j++) {
        SqJoin *jn = &sub->joins[j];
        if (jn->derived) continue;
        if (!jn->table) continue;
        SqTable *t = sq_find_table(db, jn->table);
        if (!t) continue;
        tmp.tables[tmp.nsources] = t;
        tmp.aliases[tmp.nsources] = jn->alias ? jn->alias : t->name;
        tmp.nsources++;
    }
    return sq_expr_aff(&tmp, sub->items[idx].e);
}
static int sq_expr_aff(SqEval *ctx, SqExpr *e) {
    if (!e || !ctx) return SQ_AFF_BLOB;
    if (e->kind == EX_CAST) return sq_type_affinity(e->name);
    if (e->kind == EX_SUBQUERY) return sq_subquery_col_aff(ctx->db, e->subquery, 0);
    if (e->kind == EX_COL && e->name) {
        if (e->table && ctx->db && ctx->db->trig_table && (!strcasecmp(e->table, "new") || !strcasecmp(e->table, "old"))) {
            int ci = sq_table_col(ctx->db->trig_table, e->name);
            if (ci >= 0) return sq_type_affinity(ctx->db->trig_table->cols[ci].type);
        }
        if (e->table && ctx->excl_vals && ctx->table && !strcasecmp(e->table, "excluded")) {
            int ci = sq_table_col(ctx->table, e->name);
            if (ci >= 0) return sq_type_affinity(ctx->table->cols[ci].type);
        }
        if (ctx->nsources > 0) {
            for (int si = 0; si < ctx->nsources; si++) {
                SqTable *st = ctx->tables[si];
                if (!st) continue;
                if (e->table && strcasecmp(e->table, ctx->aliases[si])) continue;
                int ci = sq_table_col(st, e->name);
                if (ci >= 0) return sq_type_affinity(st->cols[ci].type);
            }
        } else if (ctx->table) {
            if (!e->table || !strcasecmp(e->table, ctx->alias ? ctx->alias : ctx->table->name)) {
                int ci = sq_table_col(ctx->table, e->name);
                if (ci >= 0) return sq_type_affinity(ctx->table->cols[ci].type);
            }
        }
        if (ctx->outer) return sq_expr_aff(ctx->outer, e);
    }
    return SQ_AFF_BLOB;
}
static int sq_aff_is_num(int a) { return a == SQ_AFF_NUMERIC || a == SQ_AFF_INTEGER || a == SQ_AFF_REAL; }
static void sq_cmp_aff_values(int a1, int a2, SqVal *a, SqVal *b) {
    if (!a || !b || a->t == SQ_NULL || b->t == SQ_NULL) return;
    if (a1 == SQ_AFF_NONE) a1 = SQ_AFF_BLOB;
    if (a2 == SQ_AFF_NONE) a2 = SQ_AFF_BLOB;
    if (sq_aff_is_num(a1) && (a2 == SQ_AFF_TEXT || a2 == SQ_AFF_BLOB)) { if (b->t == SQ_TEXT) sqval_numeric_aff(b, 0); }
    else if (sq_aff_is_num(a2) && (a1 == SQ_AFF_TEXT || a1 == SQ_AFF_BLOB)) { if (a->t == SQ_TEXT) sqval_numeric_aff(a, 0); }
    else if (a1 == SQ_AFF_TEXT && a2 == SQ_AFF_BLOB) sqval_text_aff(b);
    else if (a2 == SQ_AFF_TEXT && a1 == SQ_AFF_BLOB) sqval_text_aff(a);
}

static int sq_eval(SqEval *ctx, SqExpr *e, SqVal *out);
static int sq_eval_subquery_scalar(SqEval *ctx, struct SqStmt *sub, SqVal *out);
static int sq_eval_subquery_exists(SqEval *ctx, struct SqStmt *sub, SqVal *out);
static int sq_eval_subquery_in(SqEval *ctx, SqVal a, struct SqStmt *sub, int neg, SqVal *out, const char *coll, int aff_a, int aff_b);
static int sq_eval_row(SqEval *ctx, SqRow *row, SqExpr *e, SqVal *out) {
    SqRow **saved_g = ctx->grows; int saved_n = ctx->ngrows; SqRow *saved_r = ctx->row;
    ctx->grows = NULL; ctx->ngrows = 0; ctx->row = row;
    int ok = sq_eval(ctx, e, out);
    ctx->grows = saved_g; ctx->ngrows = saved_n; ctx->row = saved_r;
    return ok;
}
static int sq_eval_error(VM *vm, const char *msg) { sq_throw_sql(vm, msg); return 0; }
static int sq_is_agg_name(const char *n) {
    return n && (!strcasecmp(n,"count") || !strcasecmp(n,"sum") || !strcasecmp(n,"total") || !strcasecmp(n,"avg") ||
                 !strcasecmp(n,"min") || !strcasecmp(n,"max") || !strcasecmp(n,"group_concat") ||
                 !strcasecmp(n,"string_agg") || !strcasecmp(n,"json_group_array") || !strcasecmp(n,"json_group_object") ||
                 !strcasecmp(n,"jsonb_group_array") || !strcasecmp(n,"jsonb_group_object"));
}
static SqFunc *sq_find_func(SqDb *db, const char *name) {
    for (SqFunc *f = db ? db->funcs : NULL; f; f = f->next) if (!strcasecmp(f->name, name)) return f;
    return NULL;
}
static int sq_expr_has_agg(SqDb *db, SqExpr *e) {
    if (!e) return 0;
    if (e->is_window) return 0;
    if (e->filter) return 1;
    if (e->kind == EX_FUNC) {
        if (sq_is_agg_name(e->name)) return 1;
        SqFunc *f = sq_find_func(db, e->name); if (f && f->aggregate) return 1;
    }
    if (sq_expr_has_agg(db, e->a) || sq_expr_has_agg(db, e->b) || sq_expr_has_agg(db, e->c)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_expr_has_agg(db, e->args[i])) return 1;
    for (int i = 0; i < e->ncase; i++) if (sq_expr_has_agg(db, e->when_e[i]) || sq_expr_has_agg(db, e->then_e[i])) return 1;
    if (sq_expr_has_agg(db, e->else_e)) return 1;
    return 0;
}
static int sq_like_rec_esc(const char *s, const char *p, int esc) {
    while (*p) {
        if (esc && *p == esc) {
            p++;
            if (!*p) return *s == 0;
            int a = tolower((unsigned char)*s), b = tolower((unsigned char)*p);
            if (!*s || a != b) return 0;
            s++; p++; continue;
        }
        if (*p == '%') {
            while (*p == '%') p++;
            if (!*p) return 1;
            while (*s) { if (sq_like_rec_esc(s, p, esc)) return 1; s++; }
            return 0;
        }
        if (!*s) return 0;
        if (*p != '_') {
            int a = tolower((unsigned char)*s), b = tolower((unsigned char)*p);
            if (a != b) return 0;
        }
        s++; p++;
    }
    return *s == 0;
}
static int sq_like_rec(const char *s, const char *p) { return sq_like_rec_esc(s, p, 0); }
/* SQLite GLOB matcher: * ? [...] (with ^ negation; '-' is a literal member) */
static int sq_glob_rec(const char *s, const char *p) {
    while (*p) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return 1;
            for (const char *t = s;; t++) {
                if (sq_glob_rec(t, p)) return 1;
                if (!*t) break;
            }
            return 0;
        }
        if (!*s) return 0;
        if (*p == '?') { s++; p++; continue; }
        if (*p == '[') {
            const char *q = p + 1; int neg = 0, first = 1;
            if (*q == '^') { neg = 1; q++; }
            int matched = 0;
            while (*q && (*q != ']' || first)) {
                first = 0;
                unsigned char c1 = (unsigned char)*q; q++;
                if (*q == '-' && q[1] && q[1] != ']') {
                    unsigned char c2 = (unsigned char)q[1];
                    if ((unsigned char)*s >= c1 && (unsigned char)*s <= c2) matched = 1;
                    q += 2;
                } else if (c1 == (unsigned char)*s) matched = 1;
            }
            if (*q == ']') {
                if (neg) matched = !matched;
                if (!matched) return 0;
                s++; p = q + 1; continue;
            }
            if (*s != '[') return 0;
            s++; p++; continue;
        }
        if (*s != *p) return 0;
        s++; p++;
    }
    return *s == 0;
}

/* ---------- minimal JSON1 support ---------- */
typedef struct SqJVal SqJVal;
struct SqJVal {
    int t; /* 0 null, 1 bool, 2 number, 3 string, 4 array, 5 object */
    int isint; long long i; double d; int b;
    char *s; int slen; int rawtext;
    char *raw; int rawlen; unsigned char rawtype; /* JSONB raw payload: 3/4/5/6 numeric, 8/9 string */
    SqJVal **items; char **keys; char **keyraw; unsigned char *keytype; int n, cap;
};
static void sqj_free(SqJVal *v) {
    if (!v) return;
    if (v->t == 3) free(v->s);
    free(v->raw);
    for (int i = 0; i < v->n; i++) { sqj_free(v->items[i]); if (v->keys) free(v->keys[i]); if (v->keyraw) free(v->keyraw[i]); }
    free(v->items); free(v->keys); free(v->keyraw); free(v->keytype); free(v);
}
static SqJVal *sqj_new(int t) { SqJVal *v = (SqJVal *)calloc(1, sizeof(SqJVal)); v->t = t; return v; }
static void sqj_push(SqJVal *v, char *key, SqJVal *child) {
    if (v->n >= v->cap) {
        v->cap = v->cap ? v->cap * 2 : 4;
        v->items = (SqJVal **)realloc(v->items, sizeof(SqJVal *) * (size_t)v->cap);
        if (v->t == 5) {
            v->keys = (char **)realloc(v->keys, sizeof(char *) * (size_t)v->cap);
            v->keyraw = (char **)realloc(v->keyraw, sizeof(char *) * (size_t)v->cap);
            v->keytype = (unsigned char *)realloc(v->keytype, (size_t)v->cap);
        }
    }
    if (v->t == 5) { v->keys[v->n] = key; v->keyraw[v->n] = NULL; v->keytype[v->n] = 0; }
    v->items[v->n++] = child;
}
static void sqj_set_raw(SqJVal *v, const char *p, int len, int type) {
    free(v->raw); v->raw = (char *)malloc((size_t)len + 1);
    if (len > 0) memcpy(v->raw, p, (size_t)len);
    v->raw[len] = 0; v->rawlen = len; v->rawtype = (unsigned char)type;
}
static void sqj_key_set_raw(SqJVal *o, int idx, const char *p, int len, int type) {
    if (o->t != 5 || idx < 0 || idx >= o->n) return;
    free(o->keyraw[idx]); o->keyraw[idx] = (char *)malloc((size_t)len + 1);
    if (len > 0) memcpy(o->keyraw[idx], p, (size_t)len);
    o->keyraw[idx][len] = 0; o->keytype[idx] = (unsigned char)type;
}
static int sqj_json5_mode = 1;
static void sqj_ws(const char **pp) {
    const char *p = *pp;
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\f' || *p == '\v') p++;
        if (sqj_json5_mode && p[0] == '/' && p[1] == '/') {
            p += 2; while (*p && *p != '\n' && *p != '\r') p++; continue;
        }
        if (sqj_json5_mode && p[0] == '/' && p[1] == '*') {
            p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) p++;
            if (*p) p += 2;
            continue;
        }
        break;
    }
    *pp = p;
}
static void sqj_utf8(Buf *b, unsigned cp) {
    if (cp < 0x80) buf_putc(b, (char)cp);
    else if (cp < 0x800) { buf_putc(b, (char)(0xC0 | (cp >> 6))); buf_putc(b, (char)(0x80 | (cp & 63))); }
    else if (cp < 0x10000) { buf_putc(b, (char)(0xE0 | (cp >> 12))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 63))); buf_putc(b, (char)(0x80 | (cp & 63))); }
    else { buf_putc(b, (char)(0xF0 | (cp >> 18))); buf_putc(b, (char)(0x80 | ((cp >> 12) & 63))); buf_putc(b, (char)(0x80 | ((cp >> 6) & 63))); buf_putc(b, (char)(0x80 | (cp & 63))); }
}
static int sqj_hex4(const char *s, unsigned *out) {
    unsigned x = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i]; x <<= 4;
        if (c >= '0' && c <= '9') x |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') x |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') x |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = x; return 1;
}
static int sqj_hex2(const char *s, unsigned *out) {
    unsigned x = 0;
    for (int i = 0; i < 2; i++) {
        char c = s[i]; x <<= 4;
        if (c >= '0' && c <= '9') x |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') x |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') x |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = x; return 1;
}
static char *sqj_parse_str(const char **pp, int *outlen) {
    const char *p = *pp;
    char quote = *p;
    if (quote != '"' && !(sqj_json5_mode && quote == '\'')) return NULL;
    p++;
    Buf b; buf_init(&b);
    while (*p && *p != quote) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\') {
            char e = *p++; if (!e) { free(b.data); return NULL; }
            switch (e) {
                case '"': case '\\': case '/': buf_putc(&b, e); break;
                case '\'': if (sqj_json5_mode) { buf_putc(&b, e); break; } free(b.data); return NULL;
                case 'b': buf_putc(&b, '\b'); break; case 'f': buf_putc(&b, '\f'); break;
                case 'n': buf_putc(&b, '\n'); break; case 'r': buf_putc(&b, '\r'); break; case 't': buf_putc(&b, '\t'); break;
                case 'v': if (sqj_json5_mode) { buf_putc(&b, '\v'); break; } free(b.data); return NULL;
                case '0': if (sqj_json5_mode) { buf_putc(&b, '\0'); break; } free(b.data); return NULL;
                case 'x': if (sqj_json5_mode) {
                        unsigned cp = 0; if (!sqj_hex2(p, &cp)) { free(b.data); return NULL; } p += 2;
                        sqj_utf8(&b, cp); break;
                    } free(b.data); return NULL;
                case '\n': if (sqj_json5_mode) { if (*p == '\r') p++; break; } free(b.data); return NULL;
                case '\r': if (sqj_json5_mode) { if (*p == '\n') p++; break; } free(b.data); return NULL;
                case 'u': {
                    unsigned cp = 0; if (!sqj_hex4(p, &cp)) { free(b.data); return NULL; } p += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                        unsigned lo = 0; if (sqj_hex4(p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
                    }
                    sqj_utf8(&b, cp); break;
                }
                default: free(b.data); return NULL;
            }
        } else if (c < 0x20) { free(b.data); return NULL; }
        else buf_putc(&b, (char)c);
    }
    if (*p != quote) { free(b.data); return NULL; }
    p++; *pp = p;
    if (outlen) *outlen = (int)b.len;
    if (!b.data) { char *z = (char *)malloc(1); z[0] = 0; return z; }
    buf_putc(&b, 0); return b.data;
}
static int sqj_raw_str_type(const char *p, int len) {
    int esc = 0;
    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c == '"' || c < 0x20) return 9;
        if (c != '\\') continue;
        esc = 1; i++;
        if (i >= len) return 9;
        char e = p[i];
        if (e == 'u') { unsigned cp; if (i + 5 > len || !sqj_hex4(p + i + 1, &cp)) return 9; i += 4; }
        else if (!strchr("\"\\/bfnrt", e)) return 9;
    }
    return esc ? 8 : 0;
}
static char *sqj_decode_raw_inner(const char *p, int len, int json5, int *outlen) {
    int saved = sqj_json5_mode; sqj_json5_mode = json5;
    Buf b; buf_init(&b); int i = 0, ok = 1;
    while (i < len) {
        unsigned char c = (unsigned char)p[i++];
        if (c == '\\') {
            if (i >= len) { ok = 0; break; }
            char e = p[i++];
            switch (e) {
                case '"': case '\\': case '/': buf_putc(&b, e); break;
                case '\'': if (json5) { buf_putc(&b, e); break; } ok = 0; break;
                case 'b': buf_putc(&b, '\b'); break; case 'f': buf_putc(&b, '\f'); break;
                case 'n': buf_putc(&b, '\n'); break; case 'r': buf_putc(&b, '\r'); break; case 't': buf_putc(&b, '\t'); break;
                case 'v': if (json5) { buf_putc(&b, '\v'); break; } ok = 0; break;
                case '0': if (json5) { buf_putc(&b, '\0'); break; } ok = 0; break;
                case 'x': if (json5 && i + 2 <= len) { unsigned cp = 0; if (sqj_hex2(p + i, &cp)) { i += 2; sqj_utf8(&b, cp); break; } } ok = 0; break;
                case '\n': if (json5) { if (i < len && p[i] == '\r') i++; break; } ok = 0; break;
                case '\r': if (json5) { if (i < len && p[i] == '\n') i++; break; } ok = 0; break;
                case 'u': {
                    unsigned cp = 0; if (i + 4 <= len && sqj_hex4(p + i, &cp)) {
                        i += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= len && p[i] == '\\' && p[i + 1] == 'u') {
                            unsigned lo = 0; if (sqj_hex4(p + i + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                        }
                        sqj_utf8(&b, cp); break;
                    }
                    ok = 0; break;
                }
                default: ok = 0; break;
            }
            if (!ok) break;
        } else if (c < 0x20 && !(json5 && (c == '\n' || c == '\r'))) { ok = 0; break; }
        else buf_putc(&b, (char)c);
    }
    sqj_json5_mode = saved;
    if (!ok) { free(b.data); return NULL; }
    if (outlen) *outlen = (int)b.len;
    if (!b.data) { char *z = (char *)malloc(1); z[0] = 0; return z; }
    buf_putc(&b, 0); return b.data;
}
static SqJVal *sqj_parse_value(const char **pp);
static int sqj_is_id_start(unsigned char c) { return isalpha(c) || c == '_' || c == '$' || c >= 0x80; }
static int sqj_is_id_char(unsigned char c) { return isalnum(c) || c == '_' || c == '$' || c >= 0x80; }
static SqJVal *sqj_parse_value(const char **pp) {
    sqj_ws(pp); const char *p = *pp;
    if (*p == '"' || (sqj_json5_mode && *p == '\'')) {
        const char *st = p + 1; SqJVal *v = sqj_new(3); v->s = sqj_parse_str(pp, &v->slen);
        if (!v->s) { free(v); return NULL; }
        int rl = (int)((*pp - 1) - st); if (rl > 0) { int rt = sqj_raw_str_type(st, rl); if (rt) sqj_set_raw(v, st, rl, rt); }
        return v;
    }
    if (*p == '[') {
        p++; SqJVal *v = sqj_new(4); sqj_ws(&p);
        if (*p == ']') { *pp = p + 1; return v; }
        for (;;) {
            const char *q = p; SqJVal *it = sqj_parse_value(&q); if (!it) { sqj_free(v); return NULL; }
            sqj_push(v, NULL, it); p = q; sqj_ws(&p);
            if (*p == ',') { p++; if (sqj_json5_mode) { sqj_ws(&p); if (*p == ']') { p++; break; } } continue; }
            if (*p == ']') { p++; break; }
            sqj_free(v); return NULL;
        }
        *pp = p; return v;
    }
    if (*p == '{') {
        p++; SqJVal *v = sqj_new(5); sqj_ws(&p);
        if (*p == '}') { *pp = p + 1; return v; }
        for (;;) {
            sqj_ws(&p);
            int kl = 0, krawtype = 0; const char *krawp = NULL; int krawlen = 0;
            char *k = NULL;
            if (*p == '"' || (sqj_json5_mode && *p == '\'')) {
                const char *kst = p + 1; k = sqj_parse_str(&p, &kl);
                if (k) { krawp = kst; krawlen = (int)((p - 1) - kst); if (krawlen > 0) krawtype = sqj_raw_str_type(krawp, krawlen); }
            }
            else if (sqj_json5_mode && sqj_is_id_start((unsigned char)*p)) {
                const char *st = p; p++; while (sqj_is_id_char((unsigned char)*p)) p++;
                kl = (int)(p - st); k = (char *)malloc((size_t)kl + 1); memcpy(k, st, (size_t)kl); k[kl] = 0;
            }
            if (!k) { sqj_free(v); return NULL; }
            sqj_ws(&p); if (*p != ':') { free(k); sqj_free(v); return NULL; } p++;
            const char *q = p; SqJVal *it = sqj_parse_value(&q); if (!it) { free(k); sqj_free(v); return NULL; }
            sqj_push(v, k, it); if (krawtype) sqj_key_set_raw(v, v->n - 1, krawp, krawlen, krawtype); p = q; sqj_ws(&p);
            if (*p == ',') { p++; if (sqj_json5_mode) { sqj_ws(&p); if (*p == '}') { p++; break; } } continue; }
            if (*p == '}') { p++; break; }
            sqj_free(v); return NULL;
        }
        *pp = p; return v;
    }
    if (!strncmp(p, "null", 4) && !sqj_is_id_char((unsigned char)p[4])) { *pp = p + 4; return sqj_new(0); }
    if (!strncmp(p, "true", 4) && !sqj_is_id_char((unsigned char)p[4])) { SqJVal *v = sqj_new(1); v->b = 1; *pp = p + 4; return v; }
    if (!strncmp(p, "false", 5) && !sqj_is_id_char((unsigned char)p[5])) { *pp = p + 5; return sqj_new(1); }
    if (sqj_json5_mode && !strncmp(p, "Infinity", 8) && !sqj_is_id_char((unsigned char)p[8])) {
        SqJVal *v = sqj_new(2); v->d = INFINITY; sqj_set_raw(v, "9e999", 5, 5); *pp = p + 8; return v;
    }
    if (sqj_json5_mode && !strncmp(p, "NaN", 3) && !sqj_is_id_char((unsigned char)p[3])) {
        *pp = p + 3; return sqj_new(0);
    }
    if (*p == '-' || *p == '+' || (*p >= '0' && *p <= '9') || (sqj_json5_mode && *p == '.')) {
        const char *q = p; int neg = 0;
        if (*q == '+' || *q == '-') { neg = (*q == '-'); if (*q == '+' && !sqj_json5_mode) return NULL; q++; }
        if (sqj_json5_mode && !strncmp(q, "Infinity", 8) && !sqj_is_id_char((unsigned char)q[8])) {
            SqJVal *v = sqj_new(2); v->d = neg ? -INFINITY : INFINITY;
            if (neg) sqj_set_raw(v, "-9e999", 6, 5); else sqj_set_raw(v, "9e999", 5, 5);
            *pp = q + 8; return v;
        }
        if (sqj_json5_mode && !strncmp(q, "NaN", 3) && !sqj_is_id_char((unsigned char)q[3])) return NULL;
        if (sqj_json5_mode && q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) {
            const char *h = q + 2; int hd = 0; unsigned long long uv = 0;
            while ((*h >= '0' && *h <= '9') || (*h >= 'a' && *h <= 'f') || (*h >= 'A' && *h <= 'F')) {
                int hv = (*h >= '0' && *h <= '9') ? *h - '0' : ((*h >= 'a' && *h <= 'f') ? *h - 'a' + 10 : *h - 'A' + 10);
                uv = uv * 16 + (unsigned long long)hv; h++; hd++;
            }
            if (!hd || sqj_is_id_char((unsigned char)*h)) return NULL;
            SqJVal *v = sqj_new(2); v->isint = 1; v->i = neg ? -(long long)uv : (long long)uv; v->d = (double)v->i;
            const char *rs = (p[0] == '+') ? p + 1 : p;
            sqj_set_raw(v, rs, (int)(h - rs), 4);
            *pp = h; return v;
        }
        const char *digs = q; int intd = 0; while (*q >= '0' && *q <= '9') { q++; intd++; }
        if (intd > 1 && digs[0] == '0') return NULL;
        int fracd = 0, isreal = 0, had_dot = 0;
        if (*q == '.') {
            if (!sqj_json5_mode && !intd) return NULL;
            isreal = 1; had_dot = 1; q++; while (*q >= '0' && *q <= '9') { q++; fracd++; }
            if (!sqj_json5_mode && !fracd) return NULL;
        }
        if (!intd && !fracd) {
            if (sqj_json5_mode && had_dot && p[0] == '+' ) return NULL;
            return NULL;
        }
        if (*q == 'e' || *q == 'E') {
            isreal = 1; q++; if (*q == '+' || *q == '-') q++; int ed = 0; while (*q >= '0' && *q <= '9') { q++; ed++; } if (!ed) return NULL;
        }
        if (sqj_is_id_char((unsigned char)*q)) return NULL;
        char *num = (char *)malloc((size_t)(q - p) + 1); memcpy(num, p, (size_t)(q - p)); num[q - p] = 0;
        double d = strtod(num, NULL); free(num);
        SqJVal *v = sqj_new(2); v->d = d;
        const char *rs = (p[0] == '+') ? p + 1 : p;
        if (!isreal) {
            char *num2 = (char *)malloc((size_t)(q - p) + 1); memcpy(num2, p, (size_t)(q - p)); num2[q - p] = 0;
            errno = 0; char *e2 = NULL; long long iv = strtoll(num2, &e2, 10);
            if (errno == 0 && e2 && *e2 == 0) {
                v->isint = 1; v->i = iv;
                if (strcmp(num2, "-0") == 0) sqj_set_raw(v, "-0", 2, 3);
            } else {
                sqj_set_raw(v, rs, (int)(q - rs), 3);
            }
            free(num2);
        } else {
            int dot5 = had_dot && (!intd || !fracd);
            sqj_set_raw(v, rs, (int)(q - rs), dot5 ? 6 : 5);
        }
        *pp = q; return v;
    }
    return NULL;
}
static SqJVal *sqj_parse_ex(const char *text, int len, int *oklen, int json5) {
    if (!text) return NULL;
    int saved = sqj_json5_mode; sqj_json5_mode = json5;
    char *tmp = (char *)malloc((size_t)len + 1); memcpy(tmp, text, (size_t)len); tmp[len] = 0;
    const char *p = tmp; SqJVal *v = sqj_parse_value(&p);
    if (v) { sqj_ws(&p); if (*p != 0) { sqj_free(v); v = NULL; } }
    if (oklen) *oklen = (int)(p - tmp);
    free(tmp); sqj_json5_mode = saved; return v;
}
static SqJVal *sqj_parse(const char *text, int len, int *oklen) {
    return sqj_parse_ex(text, len, oklen, 1);
}
static int sqj_err_str(const char **pp, const char **ep) {
    const char *p = *pp; char quote = *p;
    if (quote != '"' && !(sqj_json5_mode && quote == '\'')) { *ep = p; return 0; }
    p++;
    while (*p && *p != quote) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\') {
            char e = *p++;
            if (!e) { *ep = p - 1; return 0; }
            if (e == 'u') { unsigned cp; if (!sqj_hex4(p, &cp)) { *ep = p; return 0; } p += 4; }
            else if (e == 'x' && sqj_json5_mode) { unsigned cp; if (!sqj_hex2(p, &cp)) { *ep = p; return 0; } p += 2; }
            else if (e == '\n' || e == '\r') { if (sqj_json5_mode) { if (e == '\r' && *p == '\n') p++; } else { *ep = p - 1; return 0; } }
            else if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' || e == 'r' || e == 't') { }
            else if (sqj_json5_mode && (e == '\'' || e == 'v' || e == '0')) { }
            else { *ep = p - 1; return 0; }
        } else if (c < 0x20) { *ep = p - 1; return 0; }
    }
    if (*p != quote) { *ep = p; return 0; }
    *pp = p + 1; return 1;
}
static int sqj_err_value(const char **pp, const char **ep) {
    const char *p = *pp; sqj_ws(&p);
    if (*p == '"' || (sqj_json5_mode && *p == '\'')) { if (!sqj_err_str(&p, ep)) return 0; *pp = p; return 1; }
    if (*p == '[') {
        p++; sqj_ws(&p);
        if (*p == ']') { *pp = p + 1; return 1; }
        for (;;) {
            const char *q = p;
            if (!sqj_err_value(&q, ep)) { *pp = q; return 0; }
            p = q; sqj_ws(&p);
            if (*p == ',') { p++; sqj_ws(&p); if (sqj_json5_mode && *p == ']') { *pp = p + 1; return 1; } continue; }
            if (*p == ']') { *pp = p + 1; return 1; }
            *ep = p; return 0;
        }
    }
    if (*p == '{') {
        p++; sqj_ws(&p);
        if (*p == '}') { *pp = p + 1; return 1; }
        for (;;) {
            sqj_ws(&p);
            if (*p == '"' || (sqj_json5_mode && *p == '\'')) { if (!sqj_err_str(&p, ep)) return 0; }
            else if (sqj_json5_mode && sqj_is_id_start((unsigned char)*p)) { p++; while (sqj_is_id_char((unsigned char)*p)) p++; }
            else { *ep = p; return 0; }
            sqj_ws(&p);
            if (*p != ':') { *ep = p; return 0; }
            const char *colon = p; p++; sqj_ws(&p);
            const char *q = p;
            if (!sqj_err_value(&q, ep)) {
                if (p > colon + 1 && (*p == '}' || *p == ']' || *p == 0)) *ep = colon + 1;
                *pp = q; return 0;
            }
            p = q; sqj_ws(&p);
            if (*p == ',') { p++; sqj_ws(&p); if (sqj_json5_mode && *p == '}') { *pp = p + 1; return 1; } continue; }
            if (*p == '}') { *pp = p + 1; return 1; }
            *ep = p; return 0;
        }
    }
    if (!strncmp(p, "null", 4) && !sqj_is_id_char((unsigned char)p[4])) { *pp = p + 4; return 1; }
    if (!strncmp(p, "true", 4) && !sqj_is_id_char((unsigned char)p[4])) { *pp = p + 4; return 1; }
    if (!strncmp(p, "false", 5) && !sqj_is_id_char((unsigned char)p[5])) { *pp = p + 5; return 1; }
    if (sqj_json5_mode && !strncmp(p, "Infinity", 8) && !sqj_is_id_char((unsigned char)p[8])) { *pp = p + 8; return 1; }
    if (sqj_json5_mode && !strncmp(p, "NaN", 3) && !sqj_is_id_char((unsigned char)p[3])) { *pp = p + 3; return 1; }
    if (*p == '-' || *p == '+' || (*p >= '0' && *p <= '9') || (sqj_json5_mode && *p == '.')) {
        const char *q = p, *start = p;
        if (*q == '+' || *q == '-') { if (*q == '+' && !sqj_json5_mode) { *ep = q; return 0; } q++; }
        if (sqj_json5_mode && !strncmp(q, "Infinity", 8) && !sqj_is_id_char((unsigned char)q[8])) { *pp = q + 8; return 1; }
        if (sqj_json5_mode && !strncmp(q, "NaN", 3) && !sqj_is_id_char((unsigned char)q[3])) { *pp = q + 3; return 1; }
        if (sqj_json5_mode && q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) {
            const char *h = q + 2; int hd = 0;
            while ((*h >= '0' && *h <= '9') || (*h >= 'a' && *h <= 'f') || (*h >= 'A' && *h <= 'F')) { h++; hd++; }
            if (!hd) { *ep = start; return 0; }
            if (sqj_is_id_char((unsigned char)*h)) { *ep = h; return 0; }
            *pp = h; return 1;
        }
        int intd = 0; const char *digs = q; while (*q >= '0' && *q <= '9') { q++; intd++; }
        if (intd > 1 && digs[0] == '0') { *ep = q - intd + 1; return 0; }
        int fracd = 0, had_dot = 0;
        if (*q == '.') { if (!sqj_json5_mode && !intd) { *ep = q; return 0; } had_dot = 1; q++; while (*q >= '0' && *q <= '9') { q++; fracd++; } if (!sqj_json5_mode && !fracd) { *ep = q; return 0; } }
        if (!intd && !fracd) {
            if (sqj_json5_mode && had_dot) { *ep = (start[0] == '+' || start[0] == '-') ? q : start; return 0; }
            *ep = start; return 0;
        }
        if (*q == 'e' || *q == 'E') {
            const char *e = q; q++; int sign = 0; if (*q == '+' || *q == '-') { sign = 1; q++; }
            int ed = 0; while (*q >= '0' && *q <= '9') { q++; ed++; }
            if (!ed) { *ep = sign ? q - 1 : e; return 0; }
        }
        if (sqj_is_id_char((unsigned char)*q)) { *ep = q; return 0; }
        *pp = q; return 1;
    }
    *ep = p; return 0;
}
static long long sqj_error_position(const char *s, int sl) {
    if (sqj_parse_ex(s, sl, NULL, 1)) return 0;
    {
        const char *bc = strstr(s, "/*");
        const char *ec = bc ? strstr(bc + 2, "*/") : NULL;
        if (bc && !ec) return 1;
    }
    int saved = sqj_json5_mode; sqj_json5_mode = 1;
    char *tmp = (char *)malloc((size_t)sl + 1); memcpy(tmp, s, (size_t)sl); tmp[sl] = 0;
    const char *p = tmp, *ep = NULL;
    int ok = sqj_err_value(&p, &ep);
    long long pos;
    if (ok) {
        sqj_ws(&p);
        if (*p == 0) pos = 0;
        else {
            /* Valid root followed by trailing junk. SQLite reports 1 for whitespace/brace junk,
               and 2 for a single directly adjacent non-brace trailing character. */
            if (p > tmp && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r' || *p == '}')) pos = 1;
            else pos = 2;
        }
    } else {
        long long idx = ep ? (long long)(ep - tmp) : sl;
        int allws = 1; for (int i = 0; i < sl; i++) if (tmp[i] != ' ' && tmp[i] != '\t' && tmp[i] != '\n' && tmp[i] != '\r') { allws = 0; break; }
        if (allws) pos = 1;
        else if (idx >= sl) pos = sl + 1;
        else pos = idx + 1;
    }
    free(tmp); sqj_json5_mode = saved; return pos;
}
static void sqj_dump_str(Buf *b, const char *s, int n) {
    buf_putc(b, '"');
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') buf_append(b, "\\\"");
        else if (c == '\\') buf_append(b, "\\\\");
        else if (c == '\b') buf_append(b, "\\b");
        else if (c == '\f') buf_append(b, "\\f");
        else if (c == '\n') buf_append(b, "\\n");
        else if (c == '\r') buf_append(b, "\\r");
        else if (c == '\t') buf_append(b, "\\t");
        else if (c < 0x20) { char z[8]; snprintf(z, sizeof(z), "\\u%04x", c); buf_append(b, z); }
        else buf_putc(b, (char)c);
    }
    buf_putc(b, '"');
}
static void sqj_dump_json5_raw(Buf *b, const char *raw, int n) {
    buf_putc(b, '"');
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '\\') {
            if (i + 1 >= n) break;
            char e = raw[++i];
            if (e == 'x' && i + 2 < n) { buf_append(b, "\\u00"); buf_putc(b, raw[i + 1]); buf_putc(b, raw[i + 2]); i += 2; }
            else if (e == 'v') buf_append(b, "\\u000b");
            else if (e == '0') buf_append(b, "\\u0000");
            else if (e == '\'') buf_putc(b, '\'');
            else if (e == '\n' || e == '\r') { if (e == '\r' && i + 1 < n && raw[i + 1] == '\n') i++; }
            else if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' || e == 'r' || e == 't' || e == 'u') { buf_putc(b, '\\'); buf_putc(b, e); }
            else buf_putc(b, e);
        } else if (c == '"') buf_append(b, "\\\"");
        else if (c < 0x20) { char z[8]; snprintf(z, sizeof(z), "\\u%04x", c); buf_append(b, z); }
        else buf_putc(b, (char)c);
    }
    buf_putc(b, '"');
}
static void sqj_dump_float5_raw(Buf *b, const char *r, int n) {
    int i = 0;
    if (n > 0 && r[0] == '-') { buf_putc(b, '-'); i = 1; }
    if (i >= n || r[i] == '.') buf_putc(b, '0');
    for (int k = i; k < n; k++) {
        char c = r[k];
        buf_putc(b, c);
        if (c == '.' && (k + 1 >= n || r[k + 1] == 'e' || r[k + 1] == 'E')) buf_putc(b, '0');
    }
}
static void sqj_dump(Buf *b, const SqJVal *v) {
    if (!v || v->t == 0) { buf_append(b, "null"); return; }
    if (v->t == 1) { buf_append(b, v->b ? "true" : "false"); return; }
    if (v->t == 2) {
        char z[64];
        if (v->raw && v->rawlen >= 0 && v->rawtype == 3) { buf_append_n(b, v->raw, v->rawlen); return; }
        if (v->raw && v->rawlen >= 0 && v->rawtype == 5) { buf_append_n(b, v->raw, v->rawlen); return; }
        if (v->raw && v->rawlen >= 0 && v->rawtype == 6) { sqj_dump_float5_raw(b, v->raw, v->rawlen); return; }
        if (v->isint) snprintf(z, sizeof(z), "%lld", v->i);
        else if (isnan(v->d)) { buf_append(b, "null"); return; }
        else if (isinf(v->d)) { buf_append(b, v->d < 0 ? "-9e999" : "9e999"); return; }
        else { snprintf(z, sizeof(z), "%.17g", v->d); if (!strchr(z, '.') && !strchr(z, 'e') && !strchr(z, 'E') && strcmp(z, "nan") && strcmp(z, "inf")) strcat(z, ".0"); }
        buf_append(b, z); return;
    }
    if (v->t == 3) {
        if (v->raw && v->rawtype == 8) { buf_putc(b, '"'); if (v->rawlen > 0) buf_append_n(b, v->raw, v->rawlen); buf_putc(b, '"'); }
        else if (v->raw && v->rawtype == 9) sqj_dump_json5_raw(b, v->raw, v->rawlen);
        else sqj_dump_str(b, v->s ? v->s : "", v->slen);
        return;
    }
    if (v->t == 4) {
        buf_putc(b, '[');
        for (int i = 0; i < v->n; i++) { if (i) buf_putc(b, ','); sqj_dump(b, v->items[i]); }
        buf_putc(b, ']'); return;
    }
    buf_putc(b, '{');
    for (int i = 0; i < v->n; i++) {
        if (i) buf_putc(b, ',');
        const char *k = v->keys[i] ? v->keys[i] : "";
        if (v->keyraw && v->keyraw[i] && v->keytype && v->keytype[i] == 8) {
            buf_putc(b, '"'); int krl = (int)strlen(v->keyraw[i]); if (krl > 0) buf_append_n(b, v->keyraw[i], krl); buf_putc(b, '"');
        } else if (v->keyraw && v->keyraw[i] && v->keytype && v->keytype[i] == 9) {
            sqj_dump_json5_raw(b, v->keyraw[i], (int)strlen(v->keyraw[i]));
        } else sqj_dump_str(b, k, (int)strlen(k));
        buf_putc(b, ':'); sqj_dump(b, v->items[i]);
    }
    buf_putc(b, '}');
}
static char *sqj_minify(const char *s, int len) {
    Buf b; buf_init(&b); int instr = 0, esc = 0;
    for (int i = 0; i < len; i++) {
        char c = s[i];
        if (instr) {
            buf_putc(&b, c);
            if (esc) esc = 0;
            else if (c == '\\') esc = 1;
            else if (c == '"') instr = 0;
        } else if (c == '"') { instr = 1; buf_putc(&b, c); }
        else if (c != ' ' && c != '\t' && c != '\n' && c != '\r') buf_putc(&b, c);
    }
    char *r = (char *)malloc(b.len + 1); if (b.len) memcpy(r, b.data, b.len); r[b.len] = 0; free(b.data); return r;
}
static int sqj_path(const SqJVal *root, const char *path, const SqJVal **out) {
    if (!path || path[0] != '$') return 0;
    const SqJVal *cur = root; const char *p = path + 1;
    while (*p) {
        if (*p == '.') {
            p++;
            if (cur->t != 5) return 0;
            char *key = NULL;
            if (*p == '"') { const char *q = p; key = sqj_parse_str(&q, NULL); if (!key) return 0; p = q; }
            else {
                const char *st = p; while (*p && *p != '.' && *p != '[') p++;
                if (p == st) return 0;
                key = (char *)malloc((size_t)(p - st) + 1); memcpy(key, st, (size_t)(p - st)); key[p - st] = 0;
            }
            int found = -1;
            for (int i = 0; i < cur->n; i++) if (cur->keys[i] && !strcmp(cur->keys[i], key)) { found = i; break; }
            free(key);
            if (found < 0) return 0;
            cur = cur->items[found];
        } else if (*p == '[') {
            p++; if (cur->t != 4) return 0;
            char *end = NULL; long idx = strtol(p, &end, 10);
            if (end == p || *end != ']') return 0;
            if (idx < 0) idx += cur->n;
            p = end + 1;
            if (idx < 0 || idx >= cur->n) return 0;
            cur = cur->items[idx];
        } else return 0;
    }
    *out = cur; return 1;
}
typedef struct { int isidx; char *key; int idx; } SqJPathSeg;
static void sqj_path_segs_free(SqJPathSeg *segs, int n) { for (int i = 0; i < n; i++) free(segs[i].key); free(segs); }
static SqJPathSeg *sqj_path_parse(const char *path, int *outn) {
    *outn = 0; if (!path || path[0] != '$') return NULL;
    SqJPathSeg *segs = NULL; int n = 0, cap = 0; const char *p = path + 1;
    while (*p) {
        if (*p == '.') {
            p++; char *key = NULL;
            if (*p == '"') { const char *q = p; key = sqj_parse_str(&q, NULL); if (!key) { sqj_path_segs_free(segs, n); return NULL; } p = q; }
            else { const char *st = p; while (*p && *p != '.' && *p != '[') p++; if (p == st) { sqj_path_segs_free(segs, n); return NULL; } key = (char *)malloc((size_t)(p - st) + 1); memcpy(key, st, (size_t)(p - st)); key[p - st] = 0; }
            if (n >= cap) { cap = cap ? cap * 2 : 4; segs = (SqJPathSeg *)realloc(segs, sizeof(SqJPathSeg) * (size_t)cap); }
            segs[n].isidx = 0; segs[n].key = key; segs[n].idx = 0; n++;
        } else if (*p == '[') {
            p++;
            if (*p == '#') { p++; if (*p != ']') { sqj_path_segs_free(segs, n); return NULL; } p++; if (n >= cap) { cap = cap ? cap * 2 : 4; segs = (SqJPathSeg *)realloc(segs, sizeof(SqJPathSeg) * (size_t)cap); } segs[n].isidx = 1; segs[n].key = NULL; segs[n].idx = -2; n++; continue; }
            char *end = NULL; long idx = strtol(p, &end, 10);
            if (end == p || *end != ']' || idx < 0) { sqj_path_segs_free(segs, n); return NULL; }
            p = end + 1;
            if (n >= cap) { cap = cap ? cap * 2 : 4; segs = (SqJPathSeg *)realloc(segs, sizeof(SqJPathSeg) * (size_t)cap); }
            segs[n].isidx = 1; segs[n].key = NULL; segs[n].idx = (int)idx; n++;
        } else { sqj_path_segs_free(segs, n); return NULL; }
    }
    *outn = n; return segs;
}
static SqJVal *sqj_clone_val(const SqJVal *v) {
    if (!v) return NULL;
    SqJVal *n = sqj_new(v->t); n->isint = v->isint; n->i = v->i; n->d = v->d; n->b = v->b; n->rawtext = v->rawtext;
    if (v->t == 3) { n->s = (char *)malloc((size_t)v->slen + 1); if (v->slen) memcpy(n->s, v->s, (size_t)v->slen); n->s[v->slen] = 0; n->slen = v->slen; }
    if (v->raw && v->rawlen >= 0) sqj_set_raw(n, v->raw, v->rawlen, v->rawtype);
    for (int i = 0; i < v->n; i++) {
        sqj_push(n, v->keys ? strdup(v->keys[i]) : NULL, sqj_clone_val(v->items[i]));
        if (n->t == 5 && v->keytype && v->keytype[i]) {
            if (v->keyraw && v->keyraw[i]) sqj_key_set_raw(n, i, v->keyraw[i], (int)strlen(v->keyraw[i]), v->keytype[i]);
            else n->keytype[i] = v->keytype[i];
        }
    }
    return n;
}
static SqJVal *sqj_obj_get(SqJVal *o, const char *key, int *idxout) {
    if (idxout) *idxout = -1;
    if (!o || o->t != 5 || !key) return NULL;
    for (int i = 0; i < o->n; i++) if (o->keys[i] && !strcmp(o->keys[i], key)) { if (idxout) *idxout = i; return o->items[i]; }
    return NULL;
}
static void sqj_obj_append(SqJVal *o, char *key, SqJVal *val) { sqj_push(o, key, val); if (o->keytype) o->keytype[o->n - 1] = 10; }
static int sqj_set_path(SqJVal *root, const char *path, SqJVal *val, int mode) {
    int n = 0; SqJPathSeg *segs = sqj_path_parse(path, &n);
    if (!segs) return 0;
    /* empty path (just "$") is not writable */
    if (n == 0) { sqj_path_segs_free(segs, n); return 0; }
    SqJVal *cur = root;
    for (int i = 0; i < n - 1; i++) {
        SqJPathSeg *sg = &segs[i];
        SqJVal *nx = NULL;
        if (sg->isidx) {
            if (cur->t != 4) { sqj_path_segs_free(segs, n); return 0; }
            if (sg->idx < cur->n) nx = cur->items[sg->idx];
        } else {
            if (cur->t != 5) { sqj_path_segs_free(segs, n); return 0; }
            nx = sqj_obj_get(cur, sg->key, NULL);
            if (!nx && mode != 2) { nx = sqj_new(segs[i + 1].isidx ? 4 : 5); sqj_obj_append(cur, strdup(sg->key), nx); }
        }
        if (!nx) { sqj_path_segs_free(segs, n); return 1; }
        cur = nx;
    }
    SqJPathSeg *last = &segs[n - 1];
    if (last->isidx) {
        if (cur->t != 4) { sqj_path_segs_free(segs, n); return 0; }
        int ix = last->idx == -2 ? cur->n : last->idx;
        if (mode == 3) {
            if (ix >= 0 && ix <= cur->n) {
                sqj_push(cur, NULL, val);
                for (int j = cur->n - 1; j > ix; j--) cur->items[j] = cur->items[j - 1];
                cur->items[ix] = val;
            } else sqj_free(val);
        }
        else if (ix == cur->n && last->idx == -2) { if (mode != 2) sqj_push(cur, NULL, val); }
        else if (ix >= 0 && ix < cur->n) { if (mode != 0) { sqj_free(cur->items[ix]); cur->items[ix] = val; } }
    } else {
        if (mode == 3) { sqj_path_segs_free(segs, n); return 0; }
        if (cur->t != 5) { sqj_path_segs_free(segs, n); return 0; }
        int ix = -1; SqJVal *old = sqj_obj_get(cur, last->key, &ix);
        if (old) { if (mode != 0) { sqj_free(cur->items[ix]); cur->items[ix] = val; } }
        else if (mode != 2) sqj_obj_append(cur, strdup(last->key), val);
    }
    sqj_path_segs_free(segs, n); return 1;
}
static int sqj_remove_path(SqJVal *root, const char *path) {
    int n = 0; SqJPathSeg *segs = sqj_path_parse(path, &n);
    if (!segs || n == 0) { sqj_path_segs_free(segs, n); return 0; }
    SqJVal *cur = root;
    for (int i = 0; i < n - 1; i++) {
        SqJPathSeg *sg = &segs[i];
        if (sg->isidx) { if (cur->t != 4 || sg->idx >= cur->n) { sqj_path_segs_free(segs, n); return 0; } cur = cur->items[sg->idx]; }
        else { if (cur->t != 5) { sqj_path_segs_free(segs, n); return 0; } cur = sqj_obj_get(cur, sg->key, NULL); if (!cur) { sqj_path_segs_free(segs, n); return 0; } }
    }
    SqJPathSeg *last = &segs[n - 1];
    if (last->isidx) {
        if (cur->t == 4 && last->idx >= 0 && last->idx < cur->n) {
            sqj_free(cur->items[last->idx]);
            for (int i = last->idx; i < cur->n - 1; i++) cur->items[i] = cur->items[i + 1];
            cur->n--;
        }
    } else if (cur->t == 5) {
        int ix = -1; if (sqj_obj_get(cur, last->key, &ix)) {
            sqj_free(cur->items[ix]); free(cur->keys[ix]); if (cur->keyraw) { free(cur->keyraw[ix]); cur->keyraw[ix] = NULL; }
            for (int i = ix; i < cur->n - 1; i++) {
                cur->items[i] = cur->items[i + 1]; cur->keys[i] = cur->keys[i + 1];
                if (cur->keyraw) cur->keyraw[i] = cur->keyraw[i + 1];
                if (cur->keytype) cur->keytype[i] = cur->keytype[i + 1];
            }
            cur->n--;
            if (cur->keyraw) cur->keyraw[cur->n] = NULL;
        }
    }
    sqj_path_segs_free(segs, n); return 1;
}
static void sqj_to_sqval(const SqJVal *v, SqVal *out) {
    if (!v || v->t == 0) { sqval_null(out); return; }
    if (v->t == 1) { sqval_int(out, v->b ? 1 : 0); return; }
    if (v->t == 2) { if (v->isint) sqval_int(out, v->i); else sqval_real(out, v->d); return; }
    if (v->t == 3) { sqval_text(out, v->s ? v->s : "", v->slen); return; }
    Buf b; buf_init(&b); sqj_dump(&b, v); sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data);
}
static const char *sqj_type_name(const SqJVal *v) {
    if (!v || v->t == 0) return "null";
    if (v->t == 1) return v->b ? "true" : "false";
    if (v->t == 2) return v->isint ? "integer" : "real";
    if (v->t == 3) return "text";
    if (v->t == 4) return "array";
    return "object";
}
static void sqj_sql_value_to_json(Buf *b, const SqVal *v) {
    if (v->t == SQ_NULL) { buf_append(b, "null"); return; }
    if (v->t == SQ_INT) { char z[64]; snprintf(z, sizeof(z), "%lld", v->i); buf_append(b, z); return; }
    if (v->t == SQ_REAL) { char z[64]; snprintf(z, sizeof(z), "%.17g", v->r); if (!strchr(z, '.') && !strchr(z, 'e') && !strchr(z, 'E')) strcat(z, ".0"); buf_append(b, z); return; }
    if (v->t == SQ_TEXT) { sqj_dump_str(b, v->s ? v->s : "", v->len); return; }
    buf_append(b, "null");
}

/* ---------- SQLite JSONB binary encoding/decoding ---------- */
static int sqjb_hdr(const unsigned char *p, size_t n, size_t *pos, int *type, size_t *sz) {
    if (n < 1) return 0;
    unsigned b = p[0]; *type = (int)(b & 0x0f); unsigned hi = b >> 4; size_t off = 1, v = 0;
    if (hi <= 11) v = hi;
    else {
        int nb = hi == 12 ? 1 : (hi == 13 ? 2 : (hi == 14 ? 4 : 8));
        if (n < 1 + (size_t)nb) return 0;
        for (int i = 0; i < nb; i++) v = (v << 8) | p[off++];
    }
    if (v > n - off) return 0;
    *pos = off; *sz = v; return 1;
}
static void sqjb_puthdr(Buf *b, int type, size_t sz) {
    if (sz <= 11) buf_putc(b, (char)((sz << 4) | (size_t)type));
    else if (sz <= 0xff) { buf_putc(b, (char)(0xC0 | type)); buf_putc(b, (char)sz); }
    else if (sz <= 0xffff) { buf_putc(b, (char)(0xD0 | type)); buf_putc(b, (char)(sz >> 8)); buf_putc(b, (char)(sz & 0xff)); }
    else { buf_putc(b, (char)(0xE0 | type)); buf_putc(b, (char)((sz >> 24) & 0xff)); buf_putc(b, (char)((sz >> 16) & 0xff)); buf_putc(b, (char)((sz >> 8) & 0xff)); buf_putc(b, (char)(sz & 0xff)); }
}
static SqJVal *sqjb_parse_rec(const unsigned char *p, size_t n, size_t *used, int depth);
static SqJVal *sqjb_parse_str_payload(int type, const unsigned char *p, size_t sz) {
    if (type == 7 || type == 10) {
        SqJVal *v = sqj_new(3); v->rawtext = type == 10;
        v->s = (char *)malloc(sz + 1); if (sz) memcpy(v->s, p, sz); v->s[sz] = 0; v->slen = (int)sz; return v;
    }
    int dl = 0; char *out = sqj_decode_raw_inner((const char *)p, (int)sz, type == 9, &dl);
    SqJVal *v = sqj_new(3);
    if (!out) return v;
    v->s = out; v->slen = dl;
    sqj_set_raw(v, (const char *)p, (int)sz, type == 9 ? 9 : 8);
    return v;
}
static SqJVal *sqjb_parse_rec(const unsigned char *p, size_t n, size_t *used, int depth) {
    if (depth > 1000) return NULL;
    size_t pos = 0, sz = 0; int type = 0;
    if (!sqjb_hdr(p, n, &pos, &type, &sz)) return NULL;
    const unsigned char *pl = p + pos;
    SqJVal *v = NULL;
    if (type == 0) v = sqj_new(0);
    else if (type == 1 || type == 2) { v = sqj_new(1); v->b = type == 1; }
    else if (type == 3 || type == 4) {
        char *tmp = (char *)malloc(sz + 1); if (sz) memcpy(tmp, pl, sz); tmp[sz] = 0;
        v = sqj_new(2); char *ep = NULL; errno = 0;
        long long iv = (type == 4 && (tmp[0] == '-' || tmp[0] == '+' || (tmp[0] == '0' && (tmp[1] == 'x' || tmp[1] == 'X')))) ? strtoll(tmp, &ep, 0) : strtoll(tmp, &ep, 10);
        if (ep && *ep == 0 && ep != tmp) { v->isint = 1; v->i = iv; v->d = (double)iv; }
        else { v->isint = 0; v->d = strtod(tmp, NULL); }
        if (type == 4) sqj_set_raw(v, tmp, (int)sz, 4);
        else sqj_set_raw(v, tmp, (int)sz, 3);
        free(tmp);
    } else if (type == 5 || type == 6) {
        char *tmp = (char *)malloc(sz + 1); if (sz) memcpy(tmp, pl, sz); tmp[sz] = 0;
        v = sqj_new(2); v->isint = 0; v->d = strtod(tmp, NULL); v->i = (long long)v->d;
        sqj_set_raw(v, tmp, (int)sz, type == 6 ? 6 : 5);
        free(tmp);
    } else if (type >= 7 && type <= 10) {
        v = sqjb_parse_str_payload(type, pl, sz);
    } else if (type == 11) {
        v = sqj_new(4); size_t off = 0;
        while (off < sz) {
            size_t u = 0; SqJVal *ch = sqjb_parse_rec(pl + off, sz - off, &u, depth + 1);
            if (!ch || !u) { sqj_free(ch); sqj_free(v); return NULL; }
            sqj_push(v, NULL, ch); off += u;
        }
        if (off != sz) { sqj_free(v); return NULL; }
    } else if (type == 12) {
        v = sqj_new(5); size_t off = 0;
        while (off < sz) {
            size_t u = 0; SqJVal *k = sqjb_parse_rec(pl + off, sz - off, &u, depth + 1);
            if (!k || !u || k->t != 3) { sqj_free(k); sqj_free(v); return NULL; }
            off += u; SqJVal *val = NULL;
            if (off >= sz) { sqj_free(k); sqj_free(v); return NULL; }
            val = sqjb_parse_rec(pl + off, sz - off, &u, depth + 1);
            if (!val || !u) { sqj_free(k); sqj_free(val); sqj_free(v); return NULL; }
            off += u; sqj_push(v, k->s ? strdup(k->s) : strdup(""), val);
            if (k->rawtext) v->keytype[v->n - 1] = 10;
            else if (k->raw && k->rawlen >= 0 && (k->rawtype == 8 || k->rawtype == 9)) sqj_key_set_raw(v, v->n - 1, k->raw, k->rawlen, k->rawtype);
            sqj_free(k);
        }
        if (off != sz) { sqj_free(v); return NULL; }
    } else { return NULL; }
    if (used) *used = pos + sz;
    return v;
}
static SqJVal *sqj_parse_jsonb(const unsigned char *p, size_t n) {
    if (!p) return NULL; size_t u = 0; SqJVal *v = sqjb_parse_rec(p, n, &u, 0);
    if (!v || u != n) { sqj_free(v); return NULL; }
    return v;
}
static void sqjb_dump_str_inner(Buf *b, const char *s, int n) {
    Buf q; buf_init(&q); sqj_dump_str(&q, s ? s : "", n);
    if (q.len >= 2) buf_append_n(b, q.data + 1, (int)q.len - 2);
    free(q.data);
}
static int sqj_str_needs_escape(const char *s, int n) {
    for (int i = 0; i < n; i++) { unsigned char c = (unsigned char)s[i]; if (c < 0x20 || c == '"' || c == '\\') return 1; }
    return 0;
}
static void sqjb_enc(const SqJVal *v, Buf *out);
static void sqjb_enc_child(const SqJVal *v, Buf *out) { sqjb_enc(v, out); }
static void sqjb_enc(const SqJVal *v, Buf *out) {
    if (!v || v->t == 0) { sqjb_puthdr(out, 0, 0); return; }
    if (v->t == 1) { sqjb_puthdr(out, v->b ? 1 : 2, 0); return; }
    if (v->t == 2) {
        char z[64]; Buf t; buf_init(&t);
        if (v->raw && v->rawlen >= 0 && (v->rawtype == 3 || v->rawtype == 4 || v->rawtype == 5 || v->rawtype == 6)) {
            sqjb_puthdr(out, v->rawtype, (size_t)v->rawlen);
            if (v->rawlen > 0) buf_append_n(out, v->raw, v->rawlen);
            return;
        }
        if (v->isint) { snprintf(z, sizeof(z), "%lld", v->i); sqjb_puthdr(out, 3, strlen(z)); buf_append(out, z); return; }
        if (isnan(v->d)) { sqjb_puthdr(out, 0, 0); return; }
        if (isinf(v->d)) { const char *s = v->d < 0 ? "-9e999" : "9e999"; sqjb_puthdr(out, 5, strlen(s)); buf_append(out, s); return; }
        snprintf(z, sizeof(z), "%.17g", v->d);
        if (!strchr(z, '.') && !strchr(z, 'e') && !strchr(z, 'E')) strcat(z, ".0");
        sqjb_puthdr(out, 5, strlen(z)); buf_append(out, z); free(t.data); return;
    }
    if (v->t == 3) {
        Buf p; buf_init(&p);
        if (v->rawtext) { if (v->s && v->slen) buf_append_n(&p, v->s, v->slen); sqjb_puthdr(out, 10, p.len); }
        else if (v->raw && v->rawlen >= 0 && (v->rawtype == 8 || v->rawtype == 9)) {
            if (v->rawlen > 0) buf_append_n(&p, v->raw, v->rawlen);
            sqjb_puthdr(out, v->rawtype, p.len);
        }
        else if (sqj_str_needs_escape(v->s, v->slen)) { sqjb_dump_str_inner(&p, v->s, v->slen); sqjb_puthdr(out, 8, p.len); }
        else { if (v->s && v->slen) buf_append_n(&p, v->s, v->slen); sqjb_puthdr(out, 7, p.len); }
        if (p.len) buf_append_n(out, p.data, (int)p.len); free(p.data); return;
    }
    if (v->t == 4) {
        Buf p; buf_init(&p); for (int i = 0; i < v->n; i++) sqjb_enc_child(v->items[i], &p);
        sqjb_puthdr(out, 11, p.len); if (p.len) buf_append_n(out, p.data, (int)p.len); free(p.data); return;
    }
    Buf p; buf_init(&p);
    for (int i = 0; i < v->n; i++) {
        SqJVal kv; memset(&kv, 0, sizeof(kv)); kv.t = 3; kv.s = v->keys ? v->keys[i] : ""; kv.slen = (int)strlen(kv.s);
        unsigned char kt = (v->keytype && v->keytype[i]) ? v->keytype[i] : 0;
        if (kt == 10) kv.rawtext = 1;
        else if ((kt == 8 || kt == 9) && v->keyraw && v->keyraw[i]) { kv.raw = v->keyraw[i]; kv.rawlen = (int)strlen(v->keyraw[i]); kv.rawtype = kt; }
        sqjb_enc_child(&kv, &p); sqjb_enc_child(v->items[i], &p);
    }
    sqjb_puthdr(out, 12, p.len); if (p.len) buf_append_n(out, p.data, (int)p.len); free(p.data);
}
static void sqj_emit_json(const SqJVal *root, int jsonb, SqVal *out) {
    if (jsonb) {
        Buf b; buf_init(&b); sqjb_enc(root, &b);
        sqval_blob(out, (const unsigned char *)(b.data ? b.data : ""), (int)b.len); free(b.data);
    } else {
        Buf b; buf_init(&b); sqj_dump(&b, root); sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data);
    }
}
static SqJVal *sqj_load_val(const SqVal *a) {
    if (!a) return NULL;
    if (a->t == SQ_BLOB) return sqj_parse_jsonb(a->b, (size_t)a->len);
    if (a->t == SQ_NULL) return NULL;
    char *s = sqval_text_dup(a); SqJVal *v = sqj_parse(s, (int)strlen(s), NULL); free(s); return v;
}
static SqJVal *sqj_from_sql(const SqVal *v) {
    if (!v || v->t == SQ_NULL) return sqj_new(0);
    if (v->t == SQ_INT) { SqJVal *r = sqj_new(2); r->isint = 1; r->i = v->i; r->d = (double)v->i; return r; }
    if (v->t == SQ_REAL) { SqJVal *r = sqj_new(2); r->isint = 0; r->d = v->r; r->i = (long long)v->r; return r; }
    if (v->t == SQ_BLOB) return sqj_parse_jsonb(v->b, (size_t)v->len);
    SqJVal *r = sqj_new(3); char *t = sqval_text_dup(v);
    r->slen = (int)strlen(t); r->s = (char *)malloc((size_t)r->slen + 1); memcpy(r->s, t, (size_t)r->slen + 1); free(t); return r;
}


/* ---------- SQLite scalar helper functions (printf/concat/iif/char/json patch/pretty) ---------- */
static int sqval_parse_number(const SqVal *v, int *isnum, long long *iv, double *dv) {
    *isnum = 0; *iv = 0; *dv = 0;
    if (v->t == SQ_NULL) return 0;
    if (v->t == SQ_INT) { *isnum = 1; *iv = v->i; *dv = (double)v->i; return 1; }
    if (v->t == SQ_REAL) { *isnum = 1; *dv = v->r; *iv = (long long)v->r; return 1; }
    if (v->t == SQ_TEXT && v->s) {
        char *e = NULL; double d = strtod(v->s, &e);
        if (e && e != v->s) { *isnum = 1; *dv = d; char *e2 = NULL; long long x = strtoll(v->s, &e2, 10); if (e2 == e) *iv = x; else *iv = (long long)d; return 1; }
    }
    return 0;
}
static void sq_printf_run(Buf *out, const char *fmt, SqVal *args, int na) {
    int ai = 0;
    const char *p = fmt;
    while (*p) {
        if (*p != '%') { buf_putc(out, *p++); continue; }
        p++;
        if (*p == '%') { buf_putc(out, '%'); p++; continue; }
        int alt2 = 0;
        if (*p == '!') { alt2 = 1; p++; }
        char flags[8]; int nf = 0;
        while (*p && strchr("-+ 0#'", *p) && nf < 6) flags[nf++] = *p++;
        flags[nf] = 0;
        int width = -1, prec = -1;
        if (*p == '*') { width = ai < na ? (int)sqval_i64(&args[ai]) : 0; ai++; p++; }
        else { int w = 0, any = 0; while (*p >= '0' && *p <= '9') { w = w * 10 + (*p - '0'); any = 1; p++; } if (any) width = w; }
        if (*p == '.') {
            p++; prec = 0;
            if (*p == '*') { prec = ai < na ? (int)sqval_i64(&args[ai]) : 0; ai++; p++; }
            else { while (*p >= '0' && *p <= '9') { prec = prec * 10 + (*p - '0'); p++; } }
        }
        while (*p == 'l' || *p == 'L' || *p == 'h') p++;
        char conv = *p ? *p++ : 0;
        if (!conv) break;
        SqVal *av = ai < na ? &args[ai] : NULL; ai++;
        if (conv == 'w' || conv == 'z') {
            if (!av || av->t == SQ_NULL) buf_append(out, conv == 'w' ? "(NULL)" : "");
            else { char *s = sqval_text_dup(av); buf_append(out, s); free(s); }
            continue;
        }
        if (conv == 'q' || conv == 'Q') {
            char *s = av ? sqval_text_dup(av) : xstrdup("");
            int isnull = !av || av->t == SQ_NULL;
            if (conv == 'Q' && !isnull) buf_putc(out, '\'');
            if (isnull) buf_append(out, "NULL");
            else for (char *q = s; *q; q++) { buf_putc(out, *q); if (*q == '\'') buf_putc(out, '\''); }
            if (conv == 'Q' && !isnull) buf_putc(out, '\'');
            free(s); continue;
        }
        if (conv == 'c') {
            char *s = av ? sqval_text_dup(av) : xstrdup("");
            if (s[0]) buf_putc(out, s[0]);
            free(s); continue;
        }
        int isfloatc = (conv == 'f' || conv == 'F' || conv == 'e' || conv == 'E' || conv == 'g' || conv == 'G');
        char cf[64]; int cl = 0; cf[cl++] = '%';
        for (int i = 0; i < nf; i++) {
            if (alt2 && isfloatc && (flags[i] == '-' || flags[i] == '0')) continue;
            cf[cl++] = flags[i];
        }
        if (width >= 0 && !alt2) { cl += snprintf(cf + cl, sizeof(cf) - (size_t)cl, "%d", width); }
        if (prec >= 0) { cl += snprintf(cf + cl, sizeof(cf) - (size_t)cl, ".%d", prec); }
        int isintc = (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'o' || conv == 'x' || conv == 'X');
        if (isintc) { cf[cl++] = 'l'; cf[cl++] = 'l'; }
        cf[cl++] = conv; cf[cl] = 0;
        char tmp[512];
        if (conv == 'd' || conv == 'i') {
            long long x = av ? sqval_i64(av) : 0;
            if (av && av->t == SQ_REAL) x = (long long)av->r;
            snprintf(tmp, sizeof(tmp), cf, x);
            buf_append(out, tmp);
        } else if (conv == 'u' || conv == 'o' || conv == 'x' || conv == 'X') {
            unsigned long long x = av ? (unsigned long long)sqval_i64(av) : 0;
            if (av && av->t == SQ_REAL) x = (unsigned long long)(long long)av->r;
            snprintf(tmp, sizeof(tmp), cf, x);
            buf_append(out, tmp);
        } else if (isfloatc) {
            double d = av ? sqval_num(av) : 0.0;
            if (av && av->t == SQ_TEXT) { char *tmp2 = sqval_text_dup(av); d = strtod(tmp2, NULL); free(tmp2); }
            snprintf(tmp, sizeof(tmp), cf, d);
            if (alt2) {
                char num[600]; int nl = 0;
                char *mant = tmp; int neg = 0; if (*mant == '+' || *mant == '-' || *mant == ' ') num[nl++] = *mant++;
                char *ep = strchr(mant, 'e'); if (!ep) ep = strchr(mant, 'E');
                int mlen = ep ? (int)(ep - mant) : (int)strlen(mant);
                char mbuf[520]; if (mlen > 500) mlen = 500; memcpy(mbuf, mant, (size_t)mlen); mbuf[mlen] = 0;
                char *dot = strchr(mbuf, '.');
                if (dot) {
                    int e2 = (int)strlen(mbuf) - 1;
                    while (e2 > (int)(dot - mbuf) + 1 && mbuf[e2] == '0') mbuf[e2--] = 0;
                    if (e2 == (int)(dot - mbuf)) { mbuf[e2 + 1] = 0; /* keep one digit after dot */ }
                } else {
                    size_t ml = strlen(mbuf); mbuf[ml] = '.'; mbuf[ml + 1] = '0'; mbuf[ml + 2] = 0;
                }
                for (int q = 0; mbuf[q]; q++) num[nl++] = mbuf[q];
                if (ep) for (char *q = ep; *q; q++) num[nl++] = *q;
                num[nl] = 0;
                int w = width > nl ? width : nl;
                int left = strchr(flags, '-') != NULL;
                int zero = strchr(flags, '0') != NULL;
                int pad = w - nl;
                if (left) {
                    buf_append_n(out, num, (size_t)nl);
                    for (int q = 0; q < pad; q++) buf_putc(out, ' ');
                } else if (zero) {
                    int sp = 0; if (num[0] == '+' || num[0] == '-' || num[0] == ' ') { buf_putc(out, num[0]); sp = 1; }
                    for (int q = 0; q < pad; q++) buf_putc(out, '0');
                    buf_append(out, num + sp);
                } else {
                    for (int q = 0; q < pad; q++) buf_putc(out, ' ');
                    buf_append_n(out, num, (size_t)nl);
                }
            } else buf_append(out, tmp);
        } else if (conv == 's') {
            char *s = av ? sqval_text_dup(av) : xstrdup("");
            if (av && av->t == SQ_NULL) { free(s); s = xstrdup(""); }
            int need = snprintf(NULL, 0, cf, s);
            if (need > 0) { char *buf = (char *)malloc((size_t)need + 1); snprintf(buf, (size_t)need + 1, cf, s); buf_append_n(out, buf, (size_t)need); free(buf); }
            free(s);
        } else {
            /* unknown conversion: SQLite emits nothing */
        }
    }
}
static void sqj_pretty_d(Buf *b, const SqJVal *v, const char *ind, int depth) {
    if (!v || v->t < 4 || v->n == 0) { sqj_dump(b, v); return; }
    int isarr = v->t == 4;
    buf_putc(b, isarr ? '[' : '{');
    buf_putc(b, '\n');
    for (int i = 0; i < v->n; i++) {
        for (int d = 0; d < depth + 1; d++) buf_append(b, ind);
        if (!isarr) {
            const char *k = v->keys[i] ? v->keys[i] : "";
            sqj_dump_str(b, k, (int)strlen(k));
            buf_append(b, ": ");
        }
        sqj_pretty_d(b, v->items[i], ind, depth + 1);
        if (i + 1 < v->n) buf_putc(b, ',');
        buf_putc(b, '\n');
    }
    for (int d = 0; d < depth; d++) buf_append(b, ind);
    buf_putc(b, isarr ? ']' : '}');
}
static SqJVal *sqj_patch_apply(SqJVal *target, const SqJVal *patch) {
    if (!patch || patch->t != 5) {
        sqj_free(target);
        return sqj_clone_val(patch);
    }
    if (!target || target->t != 5) { sqj_free(target); target = sqj_new(5); }
    for (int i = 0; i < patch->n; i++) {
        const char *k = patch->keys[i] ? patch->keys[i] : "";
        SqJVal *pv = patch->items[i];
        int ix = -1; sqj_obj_get(target, k, &ix);
        if (!pv || pv->t == 0) {
            if (ix >= 0) {
                sqj_free(target->items[ix]); free(target->keys[ix]);
                for (int j = ix; j < target->n - 1; j++) { target->items[j] = target->items[j + 1]; target->keys[j] = target->keys[j + 1]; }
                target->n--;
            }
        } else if (ix >= 0) {
            target->items[ix] = sqj_patch_apply(target->items[ix], pv);
        } else {
            target->keys = (char **)realloc(target->keys, sizeof(char *) * (size_t)(target->n + 1));
            target->items = (SqJVal **)realloc(target->items, sizeof(SqJVal *) * (size_t)(target->n + 1));
            target->keys[target->n] = strdup(k);
            target->items[target->n] = sqj_patch_apply(NULL, pv);
            target->n++; target->cap = target->n;
        }
    }
    return target;
}

/* ---------- SQLite date/time functions (date/time/datetime/julianday/unixepoch/strftime/timediff) ---------- */
#define SQ_DT_DAYMS 86400000LL
#define SQ_DT_JD_EPOCH_MS 210866760000000LL
#define SQ_DT_MIN_MS (-SQ_DT_JD_EPOCH_MS)
#define SQ_DT_MAX_MS 253402300799999LL
typedef struct { long long y; int m, d, h, mi, s, ms; long long days; } SqDTFields;

static long long sq_dt_floordiv(long long a, long long b) {
    long long q = a / b, r = a % b;
    if (r < 0) q--;
    return q;
}
static long long sq_dt_civil_days(long long y, int m, int d) {
    y -= (m <= 2);
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static void sq_dt_civil_from_days(long long z, long long *yo, int *mo, int *do_) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (int)((5 * doy + 2) / 153);
    int dd = (int)(doy - (153 * mp + 2) / 5 + 1);
    int mm = mp + (mp < 10 ? 3 : -9);
    y += (mm <= 2);
    *yo = y; *mo = mm; *do_ = dd;
}
static void sq_dt_split(long long ms, SqDTFields *f) {
    long long days = sq_dt_floordiv(ms, SQ_DT_DAYMS);
    long long rem = ms - days * SQ_DT_DAYMS;
    sq_dt_civil_from_days(days, &f->y, &f->m, &f->d);
    f->days = days;
    f->h = (int)(rem / 3600000LL); rem %= 3600000LL;
    f->mi = (int)(rem / 60000LL); rem %= 60000LL;
    f->s = (int)(rem / 1000LL); f->ms = (int)(rem % 1000LL);
}
static long long sq_dt_join(long long y, int m, int d, int h, int mi, int s, int ms) {
    long long days = sq_dt_civil_days(y, m, d);
    return days * SQ_DT_DAYMS + (long long)h * 3600000LL + (long long)mi * 60000LL + (long long)s * 1000LL + ms;
}
static int sq_dt_days_in_month(long long y, int m) {
    static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1) { y--; m += 12; } else if (m > 12) { y += m / 12; m %= 12; if (!m) m = 12; else y--; }
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[m - 1];
}
static int sq_dt_parse_i(const char **pp, int n, int *out) {
    const char *p = *pp; int v = 0;
    for (int i = 0; i < n; i++) { if (p[i] < '0' || p[i] > '9') return 0; v = v * 10 + (p[i] - '0'); }
    *pp = p + n; *out = v; return 1;
}
static int sq_dt_parse_hms(const char *p, int *h, int *mi, int *s, int *ms, const char **rest) {
    *h = 0; *mi = 0; *s = 0; *ms = 0;
    if (!sq_dt_parse_i(&p, 2, h)) return 0;
    if (*p != ':') return 0;
    p++;
    if (!sq_dt_parse_i(&p, 2, mi)) return 0;
    if (*p == ':') {
        p++;
        if (!sq_dt_parse_i(&p, 2, s)) return 0;
        if (*p == '.') {
            p++; int nd = 0; double fr = 0, base = 0.1;
            while (*p >= '0' && *p <= '9') { fr += (*p - '0') * base; base *= 0.1; nd++; p++; }
            if (nd == 0) return 0;
            *ms = (int)(fr * 1000.0 + 0.5);
        }
    }
    *rest = p; return 1;
}
static int sq_dt_parse_text(const char *src, int len, long long now_ms, long long *out_ms) {
    char *s = (char *)malloc((size_t)len + 1);
    memcpy(s, src, (size_t)len); s[len] = 0;
    char *p = s; while (*p == ' ' || *p == '\t') p++;
    char *e = p + strlen(p); while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--; *e = 0;
    if (!strcasecmp(p, "now")) { free(s); *out_ms = now_ms; return 1; }
    int ok = 0, has_date = 0; long long y = 2000; int mo = 1, d = 1;
    int h = 0, mi = 0, sec = 0, ms = 0;
    if (strlen(p) >= 10 && p[4] == '-' && p[7] == '-') {
        int yy = 0;
        if (!sq_dt_parse_i((const char **)&p, 4, &yy)) { free(s); return 0; }
        p++;
        if (!sq_dt_parse_i((const char **)&p, 2, &mo)) { free(s); return 0; }
        if (*p++ != '-') { free(s); return 0; }
        if (!sq_dt_parse_i((const char **)&p, 2, &d)) { free(s); return 0; }
        y = yy; has_date = 1;
        if (mo < 1 || mo > 12 || d < 1 || d > 31) { free(s); return 0; }
    }
    if (*p == 'T' || *p == 't' || *p == ' ') {
        p++;
        const char *rest = NULL;
        if (!sq_dt_parse_hms(p, &h, &mi, &sec, &ms, &rest)) { free(s); return 0; }
        p = (char *)rest;
    } else if (!has_date) {
        const char *rest = NULL;
        if (!sq_dt_parse_hms(p, &h, &mi, &sec, &ms, &rest)) { free(s); return 0; }
        p = (char *)rest;
    }
    if (h < 0 || h > 24 || mi < 0 || mi > 59 || sec < 0 || sec > 59 || (h == 24 && (mi || sec || ms))) { free(s); return 0; }
    long long tzoff = 0;
    if (*p == 'Z' || *p == 'z') { p++; }
    else if ((*p == '+' || *p == '-') && strlen(p) >= 6) {
        int sign = (*p == '+') ? 1 : -1; p++;
        int th = 0, tm = 0;
        if (!sq_dt_parse_i((const char **)&p, 2, &th) || *p++ != ':' || !sq_dt_parse_i((const char **)&p, 2, &tm)) { free(s); return 0; }
        if (th > 14 || tm > 59) { free(s); return 0; }
        tzoff = sign * ((long long)th * 60 + tm) * 60000LL;
    }
    if (*p) { free(s); return 0; }
    long long days = sq_dt_civil_days(y, mo, 1) + (d - 1);
    long long r = days * SQ_DT_DAYMS + (long long)h * 3600000LL + (long long)mi * 60000LL + (long long)sec * 1000LL + ms - tzoff;
    ok = 1; *out_ms = r;
    free(s); return ok;
}
static long long sq_dt_add_months(long long ms, long long months) {
    SqDTFields f; sq_dt_split(ms, &f);
    long long tot = f.y * 12 + (f.m - 1) + months;
    long long ny = sq_dt_floordiv(tot, 12);
    int nm = (int)(tot - ny * 12) + 1;
    long long ndays = sq_dt_civil_days(ny, nm, 1) + (f.d - 1);
    return ndays * SQ_DT_DAYMS + (long long)f.h * 3600000LL + (long long)f.mi * 60000LL + (long long)f.s * 1000LL + f.ms;
}
static long long sq_dt_add_years(long long ms, long long years) {
    SqDTFields f; sq_dt_split(ms, &f);
    long long ndays = sq_dt_civil_days(f.y + years, f.m, 1) + (f.d - 1);
    return ndays * SQ_DT_DAYMS + (long long)f.h * 3600000LL + (long long)f.mi * 60000LL + (long long)f.s * 1000LL + f.ms;
}
static long long sq_dt_tz_local(long long ms) {
    long long sec = sq_dt_floordiv(ms, 1000);
    int rem = (int)(ms - sec * 1000);
    struct tm lt; time_t tt = (time_t)sec;
    localtime_r(&tt, &lt);
    long long lms = sq_dt_civil_days((long long)lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday) * SQ_DT_DAYMS
        + (long long)lt.tm_hour * 3600000LL + (long long)lt.tm_min * 60000LL + (long long)lt.tm_sec * 1000LL + rem;
    return lms;
}
static long long sq_dt_tz_utc(long long ms) {
    SqDTFields f; sq_dt_split(ms, &f);
    struct tm lt; memset(&lt, 0, sizeof(lt));
    lt.tm_year = (int)(f.y - 1900); lt.tm_mon = f.m - 1; lt.tm_mday = f.d;
    lt.tm_hour = f.h; lt.tm_min = f.mi; lt.tm_sec = f.s; lt.tm_isdst = -1;
    time_t tt = mktime(&lt);
    if (tt == (time_t)-1) return ms;
    return (long long)tt * 1000LL + f.ms;
}
static int sq_dt_apply_mod(long long *pms, int *pfloor, const char *raw) {
    long long ms = *pms;
    char buf[128];
    if (!raw) return 0;
    size_t rl = strlen(raw);
    if (rl >= sizeof(buf)) return 0;
    memcpy(buf, raw, rl + 1);
    char *s = buf; while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
    if (!*s) return 0;
    if (!strcasecmp(s, "unixepoch") || !strcasecmp(s, "auto") || !strcasecmp(s, "subsec") || !strcasecmp(s, "subsecond") || !strcasecmp(s, "julianday")) return 1;
    if (!strcasecmp(s, "localtime")) { *pms = sq_dt_tz_local(ms); *pfloor = 0; return 1; }
    if (!strcasecmp(s, "utc")) { *pms = sq_dt_tz_utc(ms); *pfloor = 0; return 1; }
    if (!strcasecmp(s, "floor")) { if (*pfloor > 0) *pms = ms - (long long)(*pfloor) * SQ_DT_DAYMS; *pfloor = 0; return 1; }
    if (!strcasecmp(s, "ceiling")) { *pfloor = 0; return 1; }
    if (!strncasecmp(s, "end of ", 7)) {
        const char *u = s + 7; SqDTFields f; sq_dt_split(ms, &f);
        if (!strcasecmp(u, "day")) { *pms = sq_dt_join(f.y, f.m, f.d, 23, 59, 59, 999); *pfloor = 0; return 1; }
        if (!strcasecmp(u, "month")) { int nd = sq_dt_days_in_month(f.y, f.m); *pms = sq_dt_join(f.y, f.m, nd, 23, 59, 59, 999); *pfloor = 0; return 1; }
        if (!strcasecmp(u, "year")) { *pms = sq_dt_join(f.y, 12, 31, 23, 59, 59, 999); *pfloor = 0; return 1; }
        return 0;
    }
    if (!strncasecmp(s, "start of ", 9)) {
        const char *u = s + 9; SqDTFields f; sq_dt_split(ms, &f);
        if (!strcasecmp(u, "month")) { f.d = 1; f.h = f.mi = f.s = f.ms = 0; *pms = sq_dt_join(f.y, f.m, 1, 0, 0, 0, 0); *pfloor = 0; return 1; }
        if (!strcasecmp(u, "year")) { *pms = sq_dt_join(f.y, 1, 1, 0, 0, 0, 0); *pfloor = 0; return 1; }
        if (!strcasecmp(u, "day")) { *pms = sq_dt_join(f.y, f.m, f.d, 0, 0, 0, 0); *pfloor = 0; return 1; }
        return 0;
    }
    if (!strncasecmp(s, "weekday ", 8)) {
        const char *u = s + 8; while (*u == ' ' || *u == '\t') u++;
        char *ep = NULL; long wd = strtol(u, &ep, 10);
        if (ep == u || *ep || wd < 0 || wd > 6) return 0;
        long long days = sq_dt_floordiv(ms, SQ_DT_DAYMS);
        long long cur = (days + 4) % 7; if (cur < 0) cur += 7;
        long long delta = (wd - cur + 7) % 7;
        *pms = ms + delta * SQ_DT_DAYMS; *pfloor = 0; return 1;
    }
    /* timezone offset modifier [+-]HH:MM */
    if ((s[0] == '+' || s[0] == '-') && strlen(s) == 6 && s[3] == ':' && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[4]) && isdigit((unsigned char)s[5])) {
        int sign = s[0] == '-' ? -1 : 1;
        int hh = (s[1] - '0') * 10 + (s[2] - '0'), mm = (s[4] - '0') * 10 + (s[5] - '0');
        if (hh > 14 || mm > 59) return 0;
        *pms = ms + sign * ((long long)hh * 60 + mm) * 60000LL; return 1;
    }
    char *ep = NULL;
    double r = strtod(s, &ep);
    if (ep == s || isnan(r) || isinf(r)) return 0;
    while (*ep == ' ' || *ep == '\t') ep++;
    if (!*ep) return 0;
    char *u = ep; while (*ep) { *ep = (char)tolower((unsigned char)*ep); ep++; }
    if (!strcmp(u, "second") || !strcmp(u, "seconds") || !strcmp(u, "sec") || !strcmp(u, "secs")) { *pfloor = 0; *pms = ms + llround(r * 1000.0); return 1; }
    if (!strcmp(u, "minute") || !strcmp(u, "minutes") || !strcmp(u, "min") || !strcmp(u, "mins")) { *pfloor = 0; *pms = ms + llround(r * 60000.0); return 1; }
    if (!strcmp(u, "hour") || !strcmp(u, "hours")) { *pfloor = 0; *pms = ms + llround(r * 3600000.0); return 1; }
    if (!strcmp(u, "day") || !strcmp(u, "days")) { *pfloor = 0; *pms = ms + llround(r * (double)SQ_DT_DAYMS); return 1; }
    if (!strcmp(u, "month") || !strcmp(u, "months")) {
        double whole = trunc(r); double frac = r - whole;
        SqDTFields f; sq_dt_split(ms, &f);
        long long tot = f.y * 12 + (f.m - 1) + (long long)whole;
        long long ny = sq_dt_floordiv(tot, 12); int nm = (int)(tot - ny * 12) + 1;
        int nd = sq_dt_days_in_month(ny, nm);
        *pfloor = f.d > nd ? f.d - nd : 0;
        long long t = sq_dt_add_months(ms, (long long)whole);
        t += llround(frac * 30.0 * (double)SQ_DT_DAYMS);
        *pms = t; return 1;
    }
    if (!strcmp(u, "year") || !strcmp(u, "years")) {
        double whole = trunc(r); double frac = r - whole;
        SqDTFields f; sq_dt_split(ms, &f);
        int nd = sq_dt_days_in_month(f.y + (long long)whole, f.m);
        *pfloor = f.d > nd ? f.d - nd : 0;
        long long t = sq_dt_add_years(ms, (long long)whole);
        t += llround(frac * 365.0 * (double)SQ_DT_DAYMS);
        *pms = t; return 1;
    }
    return 0;
}
static void sq_dt_buf_year(Buf *b, long long y) {
    char z[32];
    if (y < 0) snprintf(z, sizeof(z), "-%04lld", -y);
    else snprintf(z, sizeof(z), "%04lld", y);
    buf_append(b, z);
}
static int sq_dt_parse_input(SqEval *ctx, SqExpr *e, SqVal *v, SqVal *mods, int nmods, int has_unix, int has_auto, int has_jd, long long *out_ms) {
    (void)ctx;
    if (v->t == SQ_INT || v->t == SQ_REAL) {
        double d = v->t == SQ_INT ? (double)v->i : v->r;
        if (isnan(d) || isinf(d)) return 0;
        if (has_unix) {
            *out_ms = llround(d * 1000.0); return 1;
        }
        if (has_auto && (d < 0.0 || d > 5373484.4999999)) {
            *out_ms = llround(d * 1000.0); return 1;
        }
        if (d < 0.0 || d > 5373484.4999999) return 0;
        *out_ms = llround(d * (double)SQ_DT_DAYMS) - SQ_DT_JD_EPOCH_MS;
        (void)e; (void)mods; (void)nmods; (void)has_jd;
        return 1;
    }
    if (v->t == SQ_TEXT) {
        if (has_jd) {
            const char *ss = v->s ? v->s : ""; char *ep = NULL; double d = strtod(ss, &ep);
            if (ep == ss || *ep) return 0;
            if (d < 0.0 || d > 5373484.4999999) return 0;
            *out_ms = llround(d * (double)SQ_DT_DAYMS) - SQ_DT_JD_EPOCH_MS;
            return 1;
        }
        if (has_auto && !has_jd) {
            const char *ss = v->s ? v->s : "";
            while (*ss && isspace((unsigned char)*ss)) ss++;
            if (*ss) {
                errno = 0; char *ep = NULL; double d = strtod(ss, &ep);
                if (ep != ss && errno != ERANGE && isfinite(d)) {
                    char *ee = ep; while (*ee && isspace((unsigned char)*ee)) ee++;
                    if (!*ee) {
                        if (d < 0.0 || d > 5373484.4999999) { *out_ms = llround(d * 1000.0); return 1; }
                        if (d < 0.0 || d > 5373484.4999999) return 0;
                        *out_ms = llround(d * (double)SQ_DT_DAYMS) - SQ_DT_JD_EPOCH_MS;
                        return 1;
                    }
                }
            }
        }
        long long now_ms = (long long)time(NULL) * 1000LL;
        return sq_dt_parse_text(v->s ? v->s : "", v->len, now_ms, out_ms);
    }
    return 0;
}
static void sq_dt_fmt_datetime(Buf *b, const SqDTFields *f, int with_date, int with_time, int subsec) {
    char z[64];
    if (with_date) {
        sq_dt_buf_year(b, f->y);
        snprintf(z, sizeof(z), "-%02d-%02d", f->m, f->d); buf_append(b, z);
    }
    if (with_date && with_time) buf_putc(b, ' ');
    if (with_time) {
        snprintf(z, sizeof(z), "%02d:%02d:%02d", f->h, f->mi, f->s); buf_append(b, z);
        if (subsec) { snprintf(z, sizeof(z), ".%03d", f->ms); buf_append(b, z); }
    }
}
static int sq_eval_datetime_builtin(SqEval *ctx, SqExpr *e, const char *fn, SqVal *out) {
    VM *vm = ctx->vm;
    int na = e->nargs;
    int is_date = !strcasecmp(fn, "date"), is_time = !strcasecmp(fn, "time");
    int is_dt = !strcasecmp(fn, "datetime"), is_jd = !strcasecmp(fn, "julianday");
    int is_unix = !strcasecmp(fn, "unixepoch"), is_fmt = !strcasecmp(fn, "strftime");
    int is_tdiff = !strcasecmp(fn, "timediff");
    if (!is_date && !is_time && !is_dt && !is_jd && !is_unix && !is_fmt && !is_tdiff) return -1;
    int minargs = is_fmt ? 1 : (is_tdiff ? 2 : 0);
    if (na < minargs) {
        char m[160]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", fn);
        return sq_eval_error(vm, m);
    }
    if (is_tdiff && na != 2) {
        char m[160]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", fn);
        return sq_eval_error(vm, m);
    }
    int first = is_fmt ? 1 : 0;
    SqVal *av = (SqVal *)sq_calloc((size_t)na + 2, sizeof(SqVal));
    int ok = 1;
    for (int i = 0; i < na; i++) {
        sqval_null(&av[i]);
        if (!sq_eval(ctx, e->args[i], &av[i])) { ok = 0; break; }
    }
    if (!ok) { for (int i = 0; i < na; i++) sqval_free(&av[i]); free(av); return 0; }
    int has_unix = 0, has_auto = 0, subsec = 0, has_jd = 0, jd_bad_pos = 0;
    for (int i = first + 1; !is_tdiff && i < na; i++) {
        if (av[i].t != SQ_TEXT) { ok = 0; break; }
        const char *m = av[i].s ? av[i].s : "";
        if (!strcasecmp(m, "unixepoch")) { if (has_jd || has_auto) jd_bad_pos = 0; has_unix = 1; }
        else if (!strcasecmp(m, "auto")) has_auto = 1;
        else if (!strcasecmp(m, "julianday")) { if (i != first + 1) jd_bad_pos = 1; else has_jd = 1; }
        else if (!strcasecmp(m, "subsec") || !strcasecmp(m, "subsecond")) subsec = 1;
    }
    if (is_fmt && na == 1) { /* strftime(fmt) uses now */ }
    int no_time = is_fmt ? (na == 1) : (na == 0);
    if (ok && !no_time && av[first].t == SQ_NULL) ok = 0;
    if (ok && jd_bad_pos) ok = 0;
    long long ms1 = no_time ? (long long)time(NULL) * 1000LL : 0, ms2 = 0;
    if (ok && !no_time) {
        if ((is_fmt || is_tdiff) && av[0].t == SQ_NULL) ok = 0;
        else {
            const char *jdm = (first + 1 < na && av[first + 1].t == SQ_TEXT) ? av[first + 1].s : NULL;
            int use_jd = jdm && !strcasecmp(jdm, "julianday");
            ok = sq_dt_parse_input(ctx, e->args[first], &av[first], av + first + 1, na - first - 1, has_unix, has_auto, use_jd, &ms1);
        }
    }
    if (ok && is_tdiff) {
        ok = sq_dt_parse_input(ctx, e->args[1], &av[1], NULL, 0, 0, 0, 0, &ms2);
        if (ok && (ms2 < SQ_DT_MIN_MS || ms2 > SQ_DT_MAX_MS)) ok = 0;
    } else if (ok) {
        int floor_pending = 0;
        for (int i = first + 1; i < na; i++) {
            if (!sq_dt_apply_mod(&ms1, &floor_pending, av[i].s)) { ok = 0; break; }
        }
        if (ok && (ms1 < SQ_DT_MIN_MS || ms1 > SQ_DT_MAX_MS)) ok = 0;
    }
    if (!ok) {
        sqval_null(out);
        for (int i = 0; i < na; i++) sqval_free(&av[i]);
        free(av); return 1;
    }
    if (is_tdiff) {
        SqDTFields d1, d2; sq_dt_split(ms1, &d1); sq_dt_split(ms2, &d2);
        char sign; int Y, M; long long diff = 0;
        if (ms1 >= ms2) {
            sign = '+'; SqDTFields a2 = d2; long long t2 = ms2;
            Y = (int)(d1.y - d2.y);
            if (Y) { a2.y = d1.y; t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms); }
            M = d1.m - a2.m;
            if (M < 0) { Y--; M += 12; }
            if (M != 0) { a2.m = d1.m; t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms); }
            while (ms1 < t2) {
                M--; if (M < 0) { M = 11; Y--; }
                a2.m--; if (a2.m < 1) { a2.m = 12; a2.y--; }
                t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms);
            }
            diff = ms1 - t2;
        } else {
            sign = '-'; SqDTFields a2 = d2; long long t2 = ms2;
            Y = (int)(d2.y - d1.y);
            if (Y) { a2.y = d1.y; t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms); }
            M = a2.m - d1.m;
            if (M < 0) { Y--; M += 12; }
            if (M != 0) { a2.m = d1.m; t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms); }
            while (ms1 > t2) {
                M--; if (M < 0) { M = 11; Y--; }
                a2.m++; if (a2.m > 12) { a2.m = 1; a2.y++; }
                t2 = sq_dt_join(a2.y, a2.m, a2.d, a2.h, a2.mi, a2.s, a2.ms);
            }
            diff = t2 - ms1;
        }
        long long D = diff / SQ_DT_DAYMS; long long rem = diff - D * SQ_DT_DAYMS;
        int hh = (int)(rem / 3600000LL); rem %= 3600000LL;
        int mm = (int)(rem / 60000LL); rem %= 60000LL;
        double sec = (double)rem / 1000.0;
        char bufout[160];
        snprintf(bufout, sizeof(bufout), "%c%04d-%02d-%02lld %02d:%02d:%06.3f", sign, Y, M, D, hh, mm, sec);
        sqval_text(out, bufout, -1);
    } else if (is_jd) {
        double jd = 2440587.5 + (double)ms1 / (double)SQ_DT_DAYMS;
        sqval_real(out, jd);
    } else if (is_unix) {
        if (subsec) sqval_real(out, (double)ms1 / 1000.0);
        else sqval_int(out, sq_dt_floordiv(ms1, 1000));
    } else if (is_fmt) {
        if (av[0].t != SQ_TEXT) { sqval_null(out); }
        else {
            const char *fmt = av[0].s ? av[0].s : "";
            SqDTFields f; sq_dt_split(ms1, &f);
            Buf ob; buf_init(&ob); int bad = 0;
            int doy = (int)(f.days - sq_dt_civil_days(f.y, 1, 1));
            int wday = (int)((f.days + 4) % 7); if (wday < 0) wday += 7;
            int iso_u = wday == 0 ? 7 : wday;
            long long thu_days = f.days + (4 - iso_u);
            long long iso_y; int iso_m, iso_d; sq_dt_civil_from_days(thu_days, &iso_y, &iso_m, &iso_d);
            long long jan1_iso = sq_dt_civil_days(iso_y, 1, 1);
            int iso_week = (int)((thu_days - jan1_iso) / 7) + 1;
            for (const char *q = fmt; *q; q++) {
                if (*q != '%') { buf_putc(&ob, *q); continue; }
                q++;
                if (!*q) { bad = 1; break; }
                char z[128];
                switch (*q) {
                    case '%': buf_putc(&ob, '%'); break;
                    case 'Y': sq_dt_buf_year(&ob, f.y); break;
                    case 'm': snprintf(z, sizeof(z), "%02d", f.m); buf_append(&ob, z); break;
                    case 'd': snprintf(z, sizeof(z), "%02d", f.d); buf_append(&ob, z); break;
                    case 'e': snprintf(z, sizeof(z), "%2d", f.d); buf_append(&ob, z); break;
                    case 'H': snprintf(z, sizeof(z), "%02d", f.h); buf_append(&ob, z); break;
                    case 'k': snprintf(z, sizeof(z), "%2d", f.h); buf_append(&ob, z); break;
                    case 'M': snprintf(z, sizeof(z), "%02d", f.mi); buf_append(&ob, z); break;
                    case 'S': snprintf(z, sizeof(z), "%02d", f.s); buf_append(&ob, z); break;
                    case 'f': snprintf(z, sizeof(z), "%02d.%03d", f.s, f.ms); buf_append(&ob, z); break;
                    case 'I': { int h12 = f.h % 12; if (!h12) h12 = 12; snprintf(z, sizeof(z), "%02d", h12); buf_append(&ob, z); break; }
                    case 'l': { int h12 = f.h % 12; if (!h12) h12 = 12; snprintf(z, sizeof(z), "%2d", h12); buf_append(&ob, z); break; }
                    case 'p': buf_append(&ob, f.h < 12 ? "AM" : "PM"); break;
                    case 'P': buf_append(&ob, f.h < 12 ? "am" : "pm"); break;
                    case 'F': snprintf(z, sizeof(z), "%04lld-%02d-%02d", f.y, f.m, f.d); buf_append(&ob, z); break;
                    case 'T': snprintf(z, sizeof(z), "%02d:%02d:%02d", f.h, f.mi, f.s); buf_append(&ob, z); break;
                    case 'R': snprintf(z, sizeof(z), "%02d:%02d", f.h, f.mi); buf_append(&ob, z); break;
                    case 's': snprintf(z, sizeof(z), "%lld", sq_dt_floordiv(ms1, 1000)); buf_append(&ob, z); break;
                    case 'j': snprintf(z, sizeof(z), "%03d", doy + 1); buf_append(&ob, z); break;
                    case 'J': { double jd = 2440587.5 + (double)ms1 / (double)SQ_DT_DAYMS; snprintf(z, sizeof(z), "%.16g", jd); buf_append(&ob, z); break; }
                    case 'w': snprintf(z, sizeof(z), "%d", wday); buf_append(&ob, z); break;
                    case 'u': snprintf(z, sizeof(z), "%d", iso_u); buf_append(&ob, z); break;
                    case 'W': snprintf(z, sizeof(z), "%02d", (doy + 7 - ((wday + 6) % 7)) / 7); buf_append(&ob, z); break;
                    case 'U': snprintf(z, sizeof(z), "%02d", (doy + 7 - wday) / 7); buf_append(&ob, z); break;
                    case 'V': snprintf(z, sizeof(z), "%02d", iso_week); buf_append(&ob, z); break;
                    case 'G': sq_dt_buf_year(&ob, iso_y); break;
                    case 'g': snprintf(z, sizeof(z), "%02d", (int)(((iso_y % 100) + 100) % 100)); buf_append(&ob, z); break;
                    default: bad = 1; break;
                }
                if (bad) break;
            }
            (void)iso_d;
            if (bad) sqval_null(out);
            else sqval_text(out, ob.data ? ob.data : "", (int)ob.len);
            free(ob.data);
            goto done_fmt;
        }
        done_fmt: ;
    } else {
        SqDTFields f; sq_dt_split(ms1, &f);
        Buf ob; buf_init(&ob);
        sq_dt_fmt_datetime(&ob, &f, is_date || is_dt, is_time || is_dt, subsec);
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len);
        free(ob.data);
    }
    for (int i = 0; i < na; i++) sqval_free(&av[i]);
    free(av); return 1;
}

#define SQ_MATH_PI 3.14159265358979323846
static int sq_math_text_int(const char *s, long long *out) {
    if (!s) return 0;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s) return 0;
    errno = 0; char *ep = NULL; long long x = strtoll(s, &ep, 10);
    if (ep == s || errno == ERANGE) return 0;
    while (*ep && isspace((unsigned char)*ep)) ep++;
    if (*ep) return 0;
    *out = x; return 1;
}
static int sq_eval_math_builtin(SqEval *ctx, SqExpr *e, const char *fn, SqVal *out) {
    /* SQLite math functions (SQLITE_ENABLE_MATH_FUNCTIONS). Returns 1 handled, 0 error, -1 not a math function. */
    int kind = -1;
    static const char *names[] = {
        "acos","acosh","asin","asinh","atan","atanh","atan2","ceil","ceiling","cos","cosh",
        "degrees","exp","floor","ln","log","log2","log10","mod","pi","pow","power",
        "radians","sin","sinh","sqrt","tan","tanh","trunc", NULL };
    for (int i = 0; names[i]; i++) if (!strcasecmp(fn, names[i])) { kind = i; break; }
    if (kind < 0) return -1;
    VM *vm = ctx->vm;
    int na = e->nargs;
    int need_min = (kind == 19) ? 0 /*pi*/ : (kind == 6 || kind == 18 || kind == 20 || kind == 21) ? 2 : 1;
    int need_max = (kind == 19) ? 0 : (kind == 6 || kind == 18 || kind == 20 || kind == 21) ? 2 : (kind == 15) ? 2 : 1;
    if (na < need_min || na > need_max) {
        char m[160]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", fn);
        return sq_eval_error(vm, m);
    }
    if (kind == 19) { sqval_real(out, SQ_MATH_PI); return 1; }
    SqVal av[2]; memset(av, 0, sizeof(av));
    int isnull = 0;
    for (int i = 0; i < na; i++) {
        if (!sq_eval(ctx, e->args[i], &av[i])) { for (int j = 0; j < i; j++) sqval_free(&av[j]); return 0; }
        if (av[i].t == SQ_NULL) isnull = 1;
    }
    if (isnull) { for (int i = 0; i < na; i++) sqval_free(&av[i]); sqval_null(out); return 1; }
    double x = sqval_num(&av[0]);
    double y = na > 1 ? sqval_num(&av[1]) : 0.0;
    double r = 0.0;
    int isnull_res = 0, keep_int = 0; long long iret = 0;
    switch (kind) {
        case 0: if (x < -1.0 || x > 1.0) isnull_res = 1; else r = acos(x); break;
        case 1: if (x < 1.0) isnull_res = 1; else r = acosh(x); break;
        case 2: if (x < -1.0 || x > 1.0) isnull_res = 1; else r = asin(x); break;
        case 3: r = asinh(x); break;
        case 4: r = atan(x); break;
        case 5: if (x <= -1.0 || x >= 1.0) isnull_res = 1; else r = atanh(x); break;
        case 6: r = atan2(x, y); break;
        case 7: case 8: /* ceil/ceiling */
            if (av[0].t == SQ_INT) { keep_int = 1; iret = av[0].i; }
            else { long long ti = 0; if (av[0].t == SQ_TEXT && sq_math_text_int(av[0].s, &ti)) { keep_int = 1; iret = ti; } else r = ceil(x); }
            break;
        case 9: r = cos(x); break;
        case 10: r = cosh(x); break;
        case 11: r = x * (180.0 / SQ_MATH_PI); break;
        case 12: r = exp(x); break;
        case 13: /* floor */
            if (av[0].t == SQ_INT) { keep_int = 1; iret = av[0].i; }
            else { long long ti = 0; if (av[0].t == SQ_TEXT && sq_math_text_int(av[0].s, &ti)) { keep_int = 1; iret = ti; } else r = floor(x); }
            break;
        case 14: if (x <= 0.0) isnull_res = 1; else r = log(x); break;
        case 15:
            if (na == 1) { if (x <= 0.0) isnull_res = 1; else r = log10(x); }
            else { if (x <= 1.0 || y <= 0.0) isnull_res = 1; else r = log(y) / log(x); }
            break;
        case 16: if (x <= 0.0) isnull_res = 1; else r = log2(x); break;
        case 17: if (x <= 0.0) isnull_res = 1; else r = log10(x); break;
        case 18: if (y == 0.0) isnull_res = 1; else r = fmod(x, y); break;
        case 19: r = SQ_MATH_PI; break;
        case 20: case 21: r = pow(x, y); break;
        case 22: r = x * (SQ_MATH_PI / 180.0); break;
        case 23: r = sin(x); break;
        case 24: r = sinh(x); break;
        case 25: if (x < 0.0) isnull_res = 1; else r = sqrt(x); break;
        case 26: r = tan(x); break;
        case 27: r = tanh(x); break;
        case 28: /* trunc */
            if (av[0].t == SQ_INT) { keep_int = 1; iret = av[0].i; }
            else { long long ti = 0; if (av[0].t == SQ_TEXT && sq_math_text_int(av[0].s, &ti)) { keep_int = 1; iret = ti; } else r = trunc(x); }
            break;
        default: break;
    }
    for (int i = 0; i < na; i++) sqval_free(&av[i]);
    if (isnull_res) { sqval_null(out); return 1; }
    if (keep_int) { sqval_int(out, iret); return 1; }
    if (isnan(r) || isinf(r)) { sqval_null(out); return 1; }
    if (r == 0.0) r = 0.0;
    sqval_real(out, r);
    return 1;
}
static char g_sq_fts_q[1024];
static char g_sq_fts_col[128];
static const SqTable *g_sq_fts_tab = NULL;
static const SqRow *g_sq_fts_row = NULL;
static int g_sq_fts_porter = 0;
static int g_sq_fts_trigram = 0;
static int g_sq_fts_trigram_cs = 0;
static int g_sq_fts_trigram_rd = 0;
static int g_sq_fts_ascii = 0;
static int g_sq_fts_rd = 1;
static int g_sq_fts_has_cats = 0;
static unsigned g_sq_fts_cat_mask = SQ_FTS_CAT_DEFAULT;
static unsigned g_sq_fts_tchars[32], g_sq_fts_seps[32];
static int g_sq_fts_ntchars = 0, g_sq_fts_nseps = 0;
static void sq_fts_set_tokenizer(const SqTable *t) {
    g_sq_fts_porter = (t && t->fts_porter) ? 1 : 0;
    g_sq_fts_trigram = (t && t->fts_trigram) ? 1 : 0;
    g_sq_fts_trigram_cs = t ? t->fts_trigram_cs : 0;
    g_sq_fts_trigram_rd = t ? t->fts_trigram_rd : 0;
    g_sq_fts_ascii = (t && t->fts_ascii) ? 1 : 0;
    g_sq_fts_rd = t ? t->fts_rd : 1;
    g_sq_fts_has_cats = (t && t->fts_has_cats) ? 1 : 0;
    g_sq_fts_cat_mask = t ? t->fts_cat_mask : SQ_FTS_CAT_DEFAULT;
    g_sq_fts_ntchars = (t && t->n_fts_tchars > 0) ? t->n_fts_tchars : 0;
    g_sq_fts_nseps = (t && t->n_fts_seps > 0) ? t->n_fts_seps : 0;
    memset(g_sq_fts_tchars, 0, sizeof(g_sq_fts_tchars)); memset(g_sq_fts_seps, 0, sizeof(g_sq_fts_seps));
    if (g_sq_fts_ntchars > 0) memcpy(g_sq_fts_tchars, t->fts_tchars, sizeof(unsigned) * (size_t)g_sq_fts_ntchars);
    if (g_sq_fts_nseps > 0) memcpy(g_sq_fts_seps, t->fts_seps, sizeof(unsigned) * (size_t)g_sq_fts_nseps);
}
static void sq_fts_reset_query(void) { g_sq_fts_q[0] = 0; g_sq_fts_tab = NULL; g_sq_fts_row = NULL; }
static int sq_fts_split(const char *str, char out[][64], int maxw);
static int sq_fts_row_match(const SqTable *t, const SqRow *row, const char *q, const char *col);
typedef struct SqHlRange { int s, e, pid; } SqHlRange;
static int sq_fts_hl_ranges(const SqTable *ft, int ci, const char *text, SqHlRange *out, int maxr);
static void sq_fts_highlight_column(Buf *b, const SqTable *ft, int ci, const char *text, const char *open, const char *close);
static void sq_fts_snippet_column(Buf *b, const SqTable *ft, int ci, const char *text, const char *open, const char *close, const char *ellip, long long max_tok);
static double sq_fts_bm25_score(const SqTable *ft, const SqRow *fr, const double *weights, int nw);
static int sq_eval_func_builtin(SqEval *ctx, SqExpr *e, SqVal *out) {
    VM *vm = ctx->vm;
    const char *fn = e->name ? e->name : "";
    int na = e->nargs;
    if (!strcasecmp(fn, "highlight") || !strcasecmp(fn, "snippet") || !strcasecmp(fn, "bm25")) {
        int isbm = !strcasecmp(fn, "bm25"), issnip = !strcasecmp(fn, "snippet");
        if (!isbm && na != (issnip ? 6 : 4)) {
            char mm[128]; snprintf(mm, sizeof(mm), "wrong number of arguments to function %s()", issnip ? "snippet" : "highlight");
            return sq_eval_error(vm, mm);
        }
        const SqTable *ft = g_sq_fts_tab;
        const SqRow *fr = ctx->row ? ctx->row : g_sq_fts_row;
        if (!ft && ctx->table && ctx->table->fts) ft = ctx->table;
        if (!ft && ctx->nsources > 0) { for (int si = 0; si < ctx->nsources; si++) if (ctx->tables[si] && ctx->tables[si]->fts) { ft = ctx->tables[si]; break; } }
        if (isbm && (!ft || !fr)) { sqval_real(out, 0.0); return 1; }
        if (!ft || !fr) { sqval_null(out); return 1; }
        if (isbm) {
            int nw = na > 1 ? na - 1 : 0;
            double *ws = nw > 0 ? (double *)xmalloc(sizeof(double) * (size_t)nw) : NULL;
            for (int wi = 0; wi < nw; wi++) {
                SqVal wv; sqval_real(&wv, 1.0);
                if (!sq_eval(ctx, e->args[wi + 1], &wv)) { free(ws); return 0; }
                ws[wi] = sqval_num(&wv); sqval_free(&wv);
            }
            double sc = sq_fts_bm25_score(ft, fr, ws, nw);
            free(ws); sqval_real(out, sc); return 1;
        }
        if (ft->fts_contentless) { sqval_null(out); return 1; }
        SqTable *ect = NULL; SqRow *ecrow = NULL; int erc = -3;
        if (ft->fts_content && ft->fts_content[0]) {
            ect = sq_fts_ext_ct(ctx->db, ft);
            if (ect) { erc = sq_fts_ext_rid_col(ect, ft); if (erc != -1) ecrow = sq_fts_ext_find(ect, erc, sq_row_rowid((SqTable *)ft, (SqRow *)fr), NULL); }
        }
        int ci = 0, ci_raw = 0;
        {
            SqVal cv; if (!sq_eval(ctx, e->args[1], &cv)) return 0;
            if (cv.t == SQ_TEXT && cv.s && cv.s[0]) {
                ci = -1;
                for (int k = 0; k < ft->ncol; k++) if (ft->cols[k].name && !strcasecmp(ft->cols[k].name, cv.s)) { ci = k; break; }
                if (ci < 0) { sqval_free(&cv); return sq_eval_error(vm, "no such column: invalid column number"); }
                ci_raw = ci;
            } else {
                ci_raw = (int)sqval_i64(&cv);
                ci = ci_raw < 0 ? 0 : ci_raw;
            }
            sqval_free(&cv);
        }
        if (ci_raw >= ft->ncol) { sqval_null(out); return 1; }
        if (issnip && ci_raw == -1) {
            int bestci = 0, bestsc = -1;
            sq_fts_set_tokenizer(ft);
            for (int k = 0; k + ci < ft->ncol && k < ft->ncol; k++) {
                const SqVal *vv = &fr->vals[k];
                if (ecrow) { int sci = sq_fts_ext_col(ect, (SqTable *)ft, k); if (sci >= 0) vv = &ecrow->vals[sci]; }
                if (vv->t != SQ_TEXT || !vv->s || !vv->s[0]) continue;
                SqHlRange tr[256];
                int tnr = sq_fts_hl_ranges(ft, k, vv->s, tr, 256);
                int seen[256]; memset(seen, 0, sizeof(seen)); int sc = 0;
                for (int j = 0; j < tnr; j++) { int pid = tr[j].pid; if (pid < 0) pid = 0; if (pid > 255) pid = 255; if (!seen[pid]) { seen[pid] = 1; sc++; } }
                if (sc > bestsc) { bestsc = sc; bestci = k; if (sc >= 64) break; }
            }
            ci = bestci;
        }
        char *open = NULL, *close = NULL, *ellip = NULL;
        {
            SqVal ov, clv;
            if (!sq_eval(ctx, e->args[2], &ov)) return 0;
            if (!sq_eval(ctx, e->args[3], &clv)) { sqval_free(&ov); return 0; }
            if (ov.t != SQ_NULL) open = sqval_text_dup(&ov);
            if (clv.t != SQ_NULL) close = sqval_text_dup(&clv);
            sqval_free(&ov); sqval_free(&clv);
            if (issnip) {
                SqVal ev;
                if (!sq_eval(ctx, e->args[4], &ev)) { free(open); free(close); return 0; }
                if (ev.t != SQ_NULL) ellip = sqval_text_dup(&ev);
                sqval_free(&ev);
            }
        }
        long long max_tok = 64;
        if (issnip) {
            SqVal nv; if (!sq_eval(ctx, e->args[5], &nv)) { free(open); free(close); free(ellip); return 0; }
            max_tok = (nv.t == SQ_NULL) ? 64 : sqval_i64(&nv); sqval_free(&nv);
        }
        const SqVal *v = &fr->vals[ci];
        if (ecrow) { int sci = sq_fts_ext_col(ect, (SqTable *)ft, ci); if (sci >= 0) v = &ecrow->vals[sci]; }
        char *txt = v->t == SQ_TEXT ? xstrdup(v->s ? v->s : "") : sqval_text_dup(v);
        Buf hb; buf_init(&hb);
        sq_fts_set_tokenizer(ft);
        if (issnip) sq_fts_snippet_column(&hb, ft, ci, txt, open, close, ellip, max_tok);
        else sq_fts_highlight_column(&hb, ft, ci, txt, open, close);
        sqval_text(out, hb.data ? hb.data : "", (int)hb.len);
        free(txt); free(hb.data); free(open); free(close); free(ellip); return 1;
    }
    { int dtr = sq_eval_datetime_builtin(ctx, e, fn, out); if (dtr >= 0) return dtr; }
    { int mth = sq_eval_math_builtin(ctx, e, fn, out); if (mth >= 0) return mth; }
    if (!strcasecmp(fn, "unistr_quote")) {
        if (na != 1) { char mm[96]; snprintf(mm, sizeof(mm), "wrong number of arguments to function unistr_quote()"); return sq_eval_error(vm, mm); }
        SqVal v; if (!sq_eval(ctx, e->args[0], &v)) return 0;
        if (v.t == SQ_NULL) { sqval_free(&v); sqval_text(out, "NULL", 4); return 1; }
        if (v.t != SQ_TEXT) {
            Buf qb; buf_init(&qb);
            if (v.t == SQ_INT) { char nb[32]; snprintf(nb, sizeof(nb), "%lld", (long long)v.i); buf_append(&qb, nb); }
            else if (v.t == SQ_REAL) { char nb[64]; snprintf(nb, sizeof(nb), "%.15g", v.r); buf_append(&qb, nb); }
            else { buf_append(&qb, "NULL"); }
            sqval_free(&v);
            sqval_text(out, qb.data ? qb.data : "", (int)qb.len); free(qb.data); return 1;
        }
        const char *ts = v.s ? v.s : ""; int tlen = v.len;
        int need_u = 0;
        for (int i = 0; i < tlen; i++) { unsigned char ch = (unsigned char)ts[i]; if (ch < 0x20 || ch == 0x7f) { need_u = 1; break; } }
        Buf qb; buf_init(&qb);
        if (need_u) buf_append(&qb, "unistr('");
        else buf_putc(&qb, '\'');
        for (int i = 0; i < tlen; i++) {
            unsigned char ch = (unsigned char)ts[i];
            if (ch == '\'') buf_append(&qb, "''");
            else if (ch == '\\') { if (need_u) buf_append(&qb, "\\\\"); else buf_putc(&qb, '\\'); }
            else if (need_u && (ch < 0x20 || ch == 0x7f)) { char ub[16]; snprintf(ub, sizeof(ub), "\\u%04x", (unsigned)ch); buf_append(&qb, ub); }
            else buf_putc(&qb, (char)ch);
        }
        if (need_u) buf_append(&qb, "')");
        else buf_putc(&qb, '\'');
        sqval_free(&v);
        sqval_text(out, qb.data ? qb.data : "", (int)qb.len); free(qb.data); return 1;
    }
    if (!strcasecmp(fn, "unistr")) {
        if (na != 1) { char mm[96]; snprintf(mm, sizeof(mm), "wrong number of arguments to function unistr()"); return sq_eval_error(vm, mm); }
        SqVal v; if (!sq_eval(ctx, e->args[0], &v)) return 0;
        if (v.t == SQ_NULL) { sqval_null(out); return 1; }
        char *in = sqval_text_dup(&v); sqval_free(&v);
        Buf ub; buf_init(&ub); const unsigned char *q = (const unsigned char *)in;
        int bad = 0;
        while (*q) {
            if (*q != '\\') { buf_putc(&ub, (char)*q++); continue; }
            q++;
            if (*q == '\\') { buf_putc(&ub, '\\'); q++; continue; }
            unsigned cp = 0; int nd = 0;
            if (*q == 'u') { q++; nd = 4; }
            else if (*q == 'U') { q++; nd = 8; }
            else if (*q == '+') { q++; nd = 6; }
            else if (q[0] && q[1] && q[2] && q[3]) { nd = 4; }
            else nd = 0;
            for (int k = 0; k < nd; k++) {
                unsigned char ch = q[k]; int hv;
                if (ch >= '0' && ch <= '9') hv = ch - '0';
                else if (ch >= 'a' && ch <= 'f') hv = ch - 'a' + 10;
                else if (ch >= 'A' && ch <= 'F') hv = ch - 'A' + 10;
                else { bad = 1; break; }
                cp = (cp << 4) | (unsigned)hv;
            }
            if (bad || nd == 0) { bad = 1; break; }
            q += nd;
            sqj_utf8(&ub, cp);
        }
        free(in);
        if (bad) { free(ub.data); return sq_eval_error(vm, "invalid Unicode escape"); }
        sqval_text(out, ub.data ? ub.data : "", (int)ub.len); free(ub.data); return 1;
    }
    if (!strcasecmp(fn, "coalesce") || !strcasecmp(fn, "ifnull")) {
        for (int i = 0; i < na; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) return 0;
            if (v.t != SQ_NULL) { *out = v; return 1; }
            sqval_free(&v);
        }
        sqval_null(out); return 1;
    }
    if (!strcasecmp(fn, "like") || !strcasecmp(fn, "glob")) {
        if (na < 2) { sqval_null(out); return 1; }
        SqVal pat, str; sqval_null(&pat); sqval_null(&str);
        if (!sq_eval(ctx, e->args[0], &pat)) return 0;
        if (!sq_eval(ctx, e->args[1], &str)) { sqval_free(&pat); return 0; }
        int esc = 0, ok = 1;
        if (!strcasecmp(fn, "like") && na >= 3) {
            SqVal ev; if (!sq_eval(ctx, e->args[2], &ev)) { sqval_free(&pat); sqval_free(&str); return 0; }
            if (ev.t == SQ_NULL) { sqval_free(&pat); sqval_free(&str); sqval_free(&ev); sqval_null(out); return 1; }
            char *es = sqval_text_dup(&ev); int el = (int)strlen(es), ncp = 0;
            for (int i = 0; i < el; i++) if (((unsigned char)es[i] & 0xC0) != 0x80) ncp++;
            if (ncp != 1) { free(es); sqval_free(&ev); sqval_free(&pat); sqval_free(&str); return sq_eval_error(vm, "ESCAPE expression must be a single character"); }
            esc = (unsigned char)es[0]; free(es); sqval_free(&ev);
        }
        if (pat.t == SQ_NULL || str.t == SQ_NULL) { sqval_free(&pat); sqval_free(&str); sqval_null(out); return 1; }
        char *ps = sqval_text_dup(&pat), *ss = sqval_text_dup(&str);
        int r = !strcasecmp(fn, "glob") ? sq_glob_rec(ss, ps) : sq_like_rec_esc(ss, ps, esc);
        free(ps); free(ss); sqval_free(&pat); sqval_free(&str); sqval_int(out, r); (void)ok; return 1;
    }
    if (!strcasecmp(fn, "unhex")) {
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; sqval_null(&a); if (!sq_eval(ctx, e->args[0], &a)) return 0;
        SqVal ig; sqval_null(&ig); int has_ig = 0;
        if (na >= 2) { if (!sq_eval(ctx, e->args[1], &ig)) { sqval_free(&a); return 0; } has_ig = 1; }
        if (a.t == SQ_NULL) { sqval_free(&a); sqval_free(&ig); sqval_null(out); return 1; }
        char *ign = has_ig && ig.t != SQ_NULL ? sqval_text_dup(&ig) : xstrdup("");
        const unsigned char *src = a.t == SQ_BLOB ? a.b : (const unsigned char *)sqval_text_dup(&a);
        char *srctmp = a.t == SQ_BLOB ? NULL : (char *)src;
        int sl = a.t == SQ_BLOB ? a.len : (src ? (int)strlen((const char *)src) : 0);
        Buf b; buf_init(&b); int hi = -1, bad = 0;
        for (int i = 0; i < sl; i++) {
            unsigned char c = src[i];
            int hv = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
            if (hv >= 0) {
                if (hi < 0) hi = hv;
                else { buf_putc(&b, (char)((hi << 4) | hv)); hi = -1; }
            } else if (ign && strchr(ign, (int)c)) {
                /* ignored character */
            } else { bad = 1; break; }
        }
        if (hi >= 0) bad = 1;
        if (bad) { sqval_null(out); free(b.data); }
        else sqval_blob(out, (const unsigned char *)(b.data ? b.data : ""), (int)b.len);
        free(b.data); free(ign); free(srctmp); sqval_free(&a); sqval_free(&ig); return 1;
    }
    if (!strcasecmp(fn, "nullif")) {
        SqVal a, b; if (!sq_eval(ctx, na > 0 ? e->args[0] : NULL, &a)) return 0;
        if (na > 1) { if (!sq_eval(ctx, e->args[1], &b)) { sqval_free(&a); return 0; } int isn = 0; int c = sqval_cmp(&a, &b, &isn); sqval_free(&b); if (!isn && c == 0) { sqval_free(&a); sqval_null(out); return 1; } }
        *out = a; return 1;
    }
    if (!strcasecmp(fn, "typeof")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        const char *ts = a.t == SQ_NULL ? "null" : a.t == SQ_INT ? "integer" : a.t == SQ_REAL ? "real" : a.t == SQ_TEXT ? "text" : "blob";
        sqval_text(out, ts, -1); sqval_free(&a); return 1;
    }
    if (!strcasecmp(fn, "length")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        long long r = 0;
        if (a.t == SQ_TEXT) { r = 0; for (int i = 0; i < a.len; i++) if (((unsigned char)a.s[i] & 0xC0) != 0x80) r++; }
        else if (a.t == SQ_BLOB) r = a.len;
        else if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
        else { char *s = sqval_text_dup(&a); r = (long long)strlen(s); free(s); }
        sqval_free(&a); sqval_int(out, r); return 1;
    }
    if (!strcasecmp(fn, "lower") || !strcasecmp(fn, "upper")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a); sqval_free(&a);
        for (char *p = s; *p; p++) *p = (char)(!strcasecmp(fn, "lower") ? tolower((unsigned char)*p) : toupper((unsigned char)*p));
        sqval_text(out, s, -1); free(s); return 1;
    }
    if (!strcasecmp(fn, "abs")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        if (a.t == SQ_INT) { sqval_int(out, a.i < 0 ? -a.i : a.i); sqval_free(&a); return 1; }
        double d = sqval_num(&a); if (d < 0) d = -d; if (a.t == SQ_TEXT) { sqval_free(&a); if (floor(d) == d) { sqval_int(out, (long long)d); return 1; } }
        sqval_free(&a); sqval_real(out, d); return 1;
    }
    if (!strcasecmp(fn, "round")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        long long nd = 0; if (na > 1) { SqVal b; if (!sq_eval(ctx, e->args[1], &b)) { sqval_free(&a); return 0; } nd = sqval_i64(&b); sqval_free(&b); }
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        double d = sqval_num(&a); sqval_free(&a);
        if (nd < 0) nd = 0; if (nd > 15) nd = 15;
        double p = pow(10.0, (double)nd); double r = round(d * p) / p;
        sqval_real(out, r); return 1;
    }
    if (!strcasecmp(fn, "substr") || !strcasecmp(fn, "substring")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        long long start = 1, len = 0; int has_len = 0;
        if (na > 1) { SqVal b; if (!sq_eval(ctx, e->args[1], &b)) { sqval_free(&a); return 0; } start = sqval_i64(&b); sqval_free(&b); }
        if (na > 2) { SqVal c; if (!sq_eval(ctx, e->args[2], &c)) { sqval_free(&a); return 0; } len = sqval_i64(&c); sqval_free(&c); has_len = 1; }
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a); sqval_free(&a); int sl = (int)strlen(s);
        int st = (int)start; if (st < 0) st = sl + st; else if (st > 0) st = st - 1;
        if (st < 0) st = 0; if (st > sl) st = sl;
        int en = has_len ? st + (int)len : sl;
        if (has_len && len < 0) en = sl + (int)len + 1;
        if (en < st) en = st; if (en > sl) en = sl;
        sqval_text(out, s + st, en - st); free(s); return 1;
    }
    if (!strcasecmp(fn, "trim") || !strcasecmp(fn, "ltrim") || !strcasecmp(fn, "rtrim")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a); sqval_free(&a);
        char *chars = NULL; if (na > 1) { SqVal b; if (!sq_eval(ctx, e->args[1], &b)) { free(s); return 0; } chars = sqval_text_dup(&b); sqval_free(&b); }
        const char *set = chars ? chars : " ";
        char *st = s, *en = s + strlen(s);
        if (strcasecmp(fn, "rtrim")) while (*st && strchr(set, *st)) st++;
        if (strcasecmp(fn, "ltrim")) while (en > st && strchr(set, en[-1])) en--;
        sqval_text(out, st, (int)(en - st)); free(s); free(chars); return 1;
    }
    if (!strcasecmp(fn, "replace")) {
        SqVal a, b, c; if (na < 3) { sqval_null(out); return 1; }
        if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (!sq_eval(ctx, e->args[1], &b)) { sqval_free(&a); return 0; }
        if (!sq_eval(ctx, e->args[2], &c)) { sqval_free(&a); sqval_free(&b); return 0; }
        if (a.t == SQ_NULL || b.t == SQ_NULL || c.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_free(&c); sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a); char *from = sqval_text_dup(&b); char *to = sqval_text_dup(&c);
        sqval_free(&a); sqval_free(&b); sqval_free(&c);
        Buf outb; buf_init(&outb); size_t fl = strlen(from); const char *p = s;
        if (fl == 0) { buf_append(&outb, s); }
        else { while (*p) { const char *q = strstr(p, from); if (!q) { buf_append(&outb, p); break; } buf_append_n(&outb, p, (size_t)(q - p)); buf_append(&outb, to); p = q + fl; } }
        sqval_text(out, outb.data ? outb.data : "", (int)outb.len); free(outb.data); free(s); free(from); free(to); return 1;
    }
    if (!strcasecmp(fn, "hex")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        char *s = (a.t == SQ_BLOB) ? (char *)a.b : (char *)sqval_text_dup(&a);
        int n = a.t == SQ_BLOB ? a.len : (s ? (int)strlen(s) : 0);
        Buf b; buf_init(&b); static const char hx[] = "0123456789ABCDEF";
        for (int i = 0; i < n; i++) { unsigned c = (unsigned char)s[i]; buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); }
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data);
        if (a.t != SQ_BLOB) free(s); sqval_free(&a); return 1;
    }
    if (!strcasecmp(fn, "quote")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_text(out, "NULL", -1); return 1; }
        if (a.t == SQ_INT) { char b[64]; snprintf(b, sizeof(b), "%lld", a.i); sqval_text(out, b, -1); return 1; }
        if (a.t == SQ_REAL) { char b[64]; snprintf(b, sizeof(b), "%.17g", a.r); sqval_text(out, b, -1); return 1; }
        if (a.t == SQ_BLOB) { Buf b; buf_init(&b); buf_append(&b, "X'"); static const char hx[] = "0123456789ABCDEF"; for (int i = 0; i < a.len; i++) { unsigned c = a.b[i]; buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); } buf_putc(&b, '\''); sqval_text(out, b.data, (int)b.len); free(b.data); sqval_free(&a); return 1; }
        Buf b; buf_init(&b); buf_putc(&b, '\''); for (int i = 0; i < a.len; i++) { buf_putc(&b, a.s[i]); if (a.s[i] == '\'') buf_putc(&b, '\''); } buf_putc(&b, '\''); sqval_text(out, b.data, (int)b.len); free(b.data); sqval_free(&a); return 1;
    }
    if (!strcasecmp(fn, "instr")) {
        SqVal a, b; if (na < 2) { sqval_null(out); return 1; }
        if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (!sq_eval(ctx, e->args[1], &b)) { sqval_free(&a); return 0; }
        if (a.t == SQ_NULL || b.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a), *q = sqval_text_dup(&b); sqval_free(&a); sqval_free(&b);
        char *f = strstr(s, q); sqval_int(out, f ? (long long)(f - s) + 1 : 0); free(s); free(q); return 1;
    }
    if (!strcasecmp(fn, "json_insert") || !strcasecmp(fn, "json_set") || !strcasecmp(fn, "json_replace") ||
        !strcasecmp(fn, "json_array_insert") ||
        !strcasecmp(fn, "jsonb_insert") || !strcasecmp(fn, "jsonb_set") || !strcasecmp(fn, "jsonb_replace") ||
        !strcasecmp(fn, "jsonb_array_insert")) {
        int isb = !strncmp(fn, "jsonb_", 6);
        const char *suf = fn + (isb ? 6 : 5);
        if (na < 1) { sqval_null(out); return 1; }
        if (na % 2 == 0) {
            char em[120]; snprintf(em, sizeof(em), "json_%s() needs an odd number of arguments", suf);
            return sq_eval_error(vm, em);
        }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
        SqJVal *root = sqj_load_val(&a); sqval_free(&a);
        if (!root) return sq_eval_error(vm, "malformed JSON");
        int mode = !strcasecmp(suf, "insert") ? 0 : (!strcasecmp(suf, "replace") ? 2 : (!strcasecmp(suf, "array_insert") ? 3 : 1));
        for (int i = 1; i + 1 < na; i += 2) {
            SqVal pv; if (!sq_eval(ctx, e->args[i], &pv)) { sqj_free(root); return 0; }
            char *ps = sqval_text_dup(&pv); sqval_free(&pv);
            SqVal vv; if (!sq_eval(ctx, e->args[i + 1], &vv)) { free(ps); sqj_free(root); return 0; }
            SqJVal *nv = NULL;
            int vtext = vv.t == SQ_TEXT;
            if (vv.t == SQ_BLOB) { nv = sqj_parse_jsonb(vv.b, (size_t)vv.len); sqval_free(&vv); }
            else {
                Buf vb; buf_init(&vb); sqj_sql_value_to_json(&vb, &vv); sqval_free(&vv);
                nv = sqj_parse(vb.data ? vb.data : "null", (int)vb.len, NULL); free(vb.data);
            }
            if (!nv) { free(ps); sqj_free(root); return sq_eval_error(vm, "malformed JSON"); }
            if (vtext) nv->rawtext = 1;
            if (!sqj_set_path(root, ps, nv, mode)) {
                sqj_free(nv);
                if (mode == 3) {
                    char em[300]; int pn = 0;
                    SqJPathSeg *chk = sqj_path_parse(ps, &pn);
                    int pathbad = !ps || ps[0] != '$' || (chk == NULL && ps[1] != 0);
                    sqj_path_segs_free(chk, pn);
                    if (pathbad) snprintf(em, sizeof(em), "bad JSON path: '%s'", ps ? ps : "");
                    else snprintf(em, sizeof(em), "not an array element: '%s'", ps);
                    free(ps); sqj_free(root); return sq_eval_error(vm, em);
                }
            }
            free(ps);
        }
        sqj_emit_json(root, isb, out); sqj_free(root); return 1;
    }
    if (!strcasecmp(fn, "json_remove") || !strcasecmp(fn, "jsonb_remove")) {
        int isb = !strncmp(fn, "jsonb_", 6);
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
        SqJVal *root = sqj_load_val(&a); sqval_free(&a);
        if (!root) return sq_eval_error(vm, "malformed JSON");
        for (int i = 1; i < na; i++) {
            SqVal pv; if (!sq_eval(ctx, e->args[i], &pv)) { sqj_free(root); return 0; }
            if (pv.t == SQ_NULL) { sqval_free(&pv); sqj_free(root); sqval_null(out); return 1; }
            char *ps = sqval_text_dup(&pv); sqval_free(&pv);
            sqj_remove_path(root, ps); free(ps);
        }
        sqj_emit_json(root, isb, out); sqj_free(root); return 1;
    }
    if (!strcasecmp(fn, "json_valid")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        long long flags = 1;
        if (na > 1) {
            SqVal fv; if (!sq_eval(ctx, e->args[1], &fv)) { sqval_free(&a); return 0; }
            flags = sqval_i64(&fv); sqval_free(&fv);
            if (flags < 1 || flags > 15) { sqval_free(&a); return sq_eval_error(vm, "FLAGS parameter to json_valid() must be between 1 and 15"); }
        }
        int ok = 0;
        if (a.t == SQ_BLOB) {
            if ((flags & 12) && sqj_parse_jsonb(a.b, (size_t)a.len)) ok = 1;
            if (!ok && (flags & 3)) {
                char *s = (char *)malloc((size_t)a.len + 1);
                if (a.len > 0 && a.b) memcpy(s, a.b, (size_t)a.len);
                s[a.len] = 0;
                if (flags & 1) ok = sqj_parse_ex(s, a.len, NULL, 0) != NULL;
                if (!ok && (flags & 2)) ok = sqj_parse_ex(s, a.len, NULL, 1) != NULL;
                free(s);
            }
        } else {
            char *s = sqval_text_dup(&a);
            ok = 0;
            if (flags & 1) ok = sqj_parse_ex(s, (int)strlen(s), NULL, 0) != NULL;
            if (!ok && (flags & 2)) ok = sqj_parse_ex(s, (int)strlen(s), NULL, 1) != NULL;
            free(s);
        }
        sqval_free(&a); sqval_int(out, ok); return 1;
    }
    if (!strcasecmp(fn, "json") || !strcasecmp(fn, "jsonb") || !strcasecmp(fn, "json_extract") || !strcasecmp(fn, "jsonb_extract") ||
        !strcasecmp(fn, "json_type") || !strcasecmp(fn, "json_array_length")) {
        int isb = !strcasecmp(fn, "jsonb") || !strcasecmp(fn, "jsonb_extract");
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
        int wasblob = a.t == SQ_BLOB;
        SqJVal *root = sqj_load_val(&a);
        char *orig_text = NULL;
        if (!wasblob && (!strcasecmp(fn, "json") || !strcasecmp(fn, "jsonb"))) orig_text = sqval_text_dup(&a);
        sqval_free(&a);
        if (!root) { free(orig_text); return sq_eval_error(vm, "malformed JSON"); }
        if (!strcasecmp(fn, "json") || !strcasecmp(fn, "jsonb")) {
            if (!isb && !wasblob && orig_text && sqj_parse_ex(orig_text, (int)strlen(orig_text), NULL, 0)) {
                char *mn = sqj_minify(orig_text, (int)strlen(orig_text)); sqval_text(out, mn, (int)strlen(mn)); free(mn);
            } else sqj_emit_json(root, isb, out);
            free(orig_text); sqj_free(root); return 1;
        }
        free(orig_text);
        if (!strcasecmp(fn, "json_type") || !strcasecmp(fn, "json_array_length")) {
            const SqJVal *target = root;
            if (na > 1) {
                SqVal pv; if (!sq_eval(ctx, e->args[1], &pv)) { sqj_free(root); return 0; }
                if (pv.t == SQ_NULL) { sqval_free(&pv); sqj_free(root); sqval_null(out); return 1; }
                char *ps = sqval_text_dup(&pv); sqval_free(&pv);
                if (!sqj_path(root, ps, &target)) { free(ps); sqj_free(root); sqval_null(out); return 1; }
                free(ps);
            }
            if (!strcasecmp(fn, "json_type")) sqval_text(out, sqj_type_name(target), -1);
            else if (target->t == 4) sqval_int(out, target->n); else sqval_int(out, 0);
            sqj_free(root); return 1;
        }
        if (na == 2) {
            SqVal pv; if (!sq_eval(ctx, e->args[1], &pv)) { sqj_free(root); return 0; }
            if (pv.t == SQ_NULL) { sqval_free(&pv); sqj_free(root); sqval_null(out); return 1; }
            char *ps = sqval_text_dup(&pv); sqval_free(&pv);
            const SqJVal *target = NULL;
            if (!sqj_path(root, ps, &target)) { free(ps); sqj_free(root); sqval_null(out); return 1; }
            free(ps);
            if (isb && target && (target->t == 4 || target->t == 5)) sqj_emit_json(target, 1, out);
            else sqj_to_sqval(target, out);
            sqj_free(root); return 1;
        }
        if (isb) {
            /* jsonb_extract with multiple paths returns a JSONB array of results */
            SqJVal *arr = sqj_new(4);
            for (int i = 1; i < na; i++) {
                SqVal pv; if (!sq_eval(ctx, e->args[i], &pv)) { sqj_free(arr); sqj_free(root); return 0; }
                if (pv.t == SQ_NULL) { sqj_push(arr, NULL, sqj_new(0)); continue; }
                char *ps = sqval_text_dup(&pv); sqval_free(&pv);
                const SqJVal *target = NULL;
                if (sqj_path(root, ps, &target)) sqj_push(arr, NULL, sqj_clone_val(target));
                else sqj_push(arr, NULL, sqj_new(0));
                free(ps);
            }
            sqj_emit_json(arr, 1, out); sqj_free(arr); sqj_free(root); return 1;
        }
        Buf b; buf_init(&b); buf_putc(&b, '[');
        for (int i = 1; i < na; i++) {
            if (i > 1) buf_putc(&b, ',');
            SqVal pv; if (!sq_eval(ctx, e->args[i], &pv)) { free(b.data); sqj_free(root); return 0; }
            if (pv.t == SQ_NULL) { sqval_free(&pv); buf_append(&b, "null"); continue; }
            char *ps = sqval_text_dup(&pv); sqval_free(&pv);
            const SqJVal *target = NULL;
            if (sqj_path(root, ps, &target)) sqj_dump(&b, target); else buf_append(&b, "null");
            free(ps);
        }
        buf_putc(&b, ']');
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); sqj_free(root); return 1;
    }
    if (!strcasecmp(fn, "json_quote")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_text(out, "null", -1); return 1; }
        if (a.t == SQ_BLOB) {
            SqJVal *jb = sqj_parse_jsonb(a.b, (size_t)a.len); sqval_free(&a);
            if (!jb) return sq_eval_error(vm, "JSON cannot hold BLOB values");
            Buf b; buf_init(&b); sqj_dump(&b, jb); sqval_text(out, b.data ? b.data : "", (int)b.len);
            free(b.data); sqj_free(jb); return 1;
        }
        Buf b; buf_init(&b); sqj_sql_value_to_json(&b, &a); sqval_free(&a);
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); return 1;
    }
    if (!strcasecmp(fn, "json_array") || !strcasecmp(fn, "jsonb_array") || !strcasecmp(fn, "json_object") || !strcasecmp(fn, "jsonb_object")) {
        const char *sufx = strchr(fn, '_'); sufx = sufx ? sufx + 1 : fn;
        int isobj = !strcasecmp(sufx, "object");
        int isb = fn[4] == 'b';
        if (isobj && (na % 2)) return sq_eval_error(vm, "json_object() requires an even number of arguments");
        SqJVal *root = sqj_new(isobj ? 5 : 4);
        for (int i = 0; i < na; i++) {
            char *key = NULL;
            if (isobj) {
                SqVal k; if (!sq_eval(ctx, e->args[i], &k)) { sqj_free(root); return 0; }
                if (k.t == SQ_NULL) { sqval_free(&k); sqj_free(root); return sq_eval_error(vm, "json_object() labels must be TEXT"); }
                key = sqval_text_dup(&k); sqval_free(&k);
            }
            SqVal v; if (!sq_eval(ctx, e->args[isobj ? i + 1 : i], &v)) { free(key); sqj_free(root); return 0; }
            SqJVal *nv = sqj_from_sql(&v); sqval_free(&v);
            if (!nv) { free(key); sqj_free(root); return sq_eval_error(vm, "malformed JSON"); }
            sqj_push(root, key, nv);
            if (isobj) i++;
        }
        sqj_emit_json(root, isb, out); sqj_free(root); return 1;
    }
    if (!strcasecmp(fn, "printf") || !strcasecmp(fn, "format")) {
        if (na < 1) { char msg[80]; snprintf(msg, sizeof(msg), "wrong number of arguments to function %s()", fn); return sq_eval_error(vm, msg); }
        SqVal *avs = (SqVal *)sq_calloc((size_t)na, sizeof(SqVal));
        int ok = 1;
        for (int i = 0; i < na; i++) { if (!sq_eval(ctx, e->args[i], &avs[i])) { ok = 0; break; } }
        if (!ok) { for (int i = 0; i < na; i++) sqval_free(&avs[i]); free(avs); return 0; }
        if (avs[0].t == SQ_NULL) { for (int i = 0; i < na; i++) sqval_free(&avs[i]); free(avs); sqval_null(out); return 1; }
        char *fmt = sqval_text_dup(&avs[0]);
        Buf ob; buf_init(&ob);
        sq_printf_run(&ob, fmt, avs + 1, na - 1);
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len);
        free(ob.data); free(fmt);
        for (int i = 0; i < na; i++) sqval_free(&avs[i]);
        free(avs); return 1;
    }
    if (!strcasecmp(fn, "concat")) {
        if (na < 1) return sq_eval_error(vm, "wrong number of arguments to function concat()");
        Buf ob; buf_init(&ob);
        for (int i = 0; i < na; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { free(ob.data); return 0; }
            if (v.t != SQ_NULL) { char *s = sqval_text_dup(&v); buf_append(&ob, s); free(s); }
            sqval_free(&v);
        }
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len); free(ob.data); return 1;
    }
    if (!strcasecmp(fn, "concat_ws")) {
        if (na < 1) return sq_eval_error(vm, "wrong number of arguments to function concat_ws()");
        SqVal sepv; if (!sq_eval(ctx, e->args[0], &sepv)) return 0;
        if (sepv.t == SQ_NULL) { sqval_null(out); return 1; }
        char *sep = sqval_text_dup(&sepv); sqval_free(&sepv);
        Buf ob; buf_init(&ob); int any = 0;
        for (int i = 1; i < na; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { free(sep); free(ob.data); return 0; }
            if (v.t != SQ_NULL) { if (any) buf_append(&ob, sep); char *s = sqval_text_dup(&v); buf_append(&ob, s); free(s); any = 1; }
            sqval_free(&v);
        }
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len); free(ob.data); free(sep); return 1;
    }
    if (!strcasecmp(fn, "iif") || !strcasecmp(fn, "if")) {
        if (na < 2) { char im[96]; snprintf(im, sizeof(im), "wrong number of arguments to function %s()", fn); return sq_eval_error(vm, im); }
        int i = 0;
        for (; i + 1 < na; i += 2) {
            SqVal c; if (!sq_eval(ctx, e->args[i], &c)) return 0;
            int t = c.t != SQ_NULL && sqval_truth(&c); sqval_free(&c);
            if (t) return sq_eval(ctx, e->args[i + 1], out);
        }
        if (i < na) return sq_eval(ctx, e->args[i], out);
        sqval_null(out); return 1;
    }
    if (!strcasecmp(fn, "char")) {
        Buf ob; buf_init(&ob);
        for (int i = 0; i < na; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { free(ob.data); return 0; }
            if (v.t != SQ_NULL) {
                long long cp = sqval_i64(&v);
                if (cp == 0) { /* SQLite char(0) emits a NUL byte */ }
                if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
                sqj_utf8(&ob, (unsigned)cp);
            }
            sqval_free(&v);
        }
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len); free(ob.data); return 1;
    }
    if (!strcasecmp(fn, "unicode")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        char *s = sqval_text_dup(&a); sqval_free(&a);
        if (!s[0]) { free(s); sqval_null(out); return 1; }
        unsigned char c0 = (unsigned char)s[0]; unsigned cp = c0;
        if ((c0 & 0xE0) == 0xC0 && s[1]) cp = ((unsigned)(c0 & 31) << 6) | ((unsigned char)s[1] & 63);
        else if ((c0 & 0xF0) == 0xE0 && s[1] && s[2]) cp = ((unsigned)(c0 & 15) << 12) | (((unsigned char)s[1] & 63) << 6) | ((unsigned char)s[2] & 63);
        else if ((c0 & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) cp = ((unsigned)(c0 & 7) << 18) | (((unsigned char)s[1] & 63) << 12) | (((unsigned char)s[2] & 63) << 6) | ((unsigned char)s[3] & 63);
        free(s); sqval_int(out, (long long)cp); return 1;
    }
    if (!strcasecmp(fn, "zeroblob") || !strcasecmp(fn, "randomblob")) {
        long long n = 0;
        if (na > 0) { SqVal v; if (!sq_eval(ctx, e->args[0], &v)) return 0; if (v.t != SQ_NULL) n = sqval_i64(&v); sqval_free(&v); }
        if (!strcasecmp(fn, "randomblob") && n < 1) n = 1;
        if (!strcasecmp(fn, "zeroblob") && n < 0) n = 0;
        if (n > 100000000LL) n = 100000000LL;
        unsigned char *b = (unsigned char *)malloc((size_t)n + 1);
        if (!strcasecmp(fn, "zeroblob")) memset(b, 0, (size_t)n);
        else for (long long i = 0; i < n; i++) b[i] = (unsigned char)(rand() & 255);
        b[n] = 0; sqval_blob(out, b, (int)n); free(b); return 1;
    }
    if (!strcasecmp(fn, "octet_length")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        long long r = 0;
        if (a.t == SQ_TEXT || a.t == SQ_BLOB) r = a.len;
        else { char *s = sqval_text_dup(&a); r = (long long)strlen(s); free(s); }
        sqval_free(&a); sqval_int(out, r); return 1;
    }
    if (!strcasecmp(fn, "sign")) {
        SqVal a; sqval_null(&a); if (na > 0 && !sq_eval(ctx, e->args[0], &a)) return 0;
        int isn = 0; long long iv = 0; double dv = 0;
        if (!sqval_parse_number(&a, &isn, &iv, &dv)) { sqval_free(&a); sqval_null(out); return 1; }
        sqval_free(&a);
        if (dv > 0) sqval_int(out, 1); else if (dv < 0) sqval_int(out, -1); else sqval_int(out, 0);
        return 1;
    }
    if (!strcasecmp(fn, "likely") || !strcasecmp(fn, "unlikely") || !strcasecmp(fn, "likelihood")) {
        if (na < 1) { sqval_null(out); return 1; }
        return sq_eval(ctx, e->args[0], out);
    }
    if (!strcasecmp(fn, "json_patch") || !strcasecmp(fn, "jsonb_patch") || !strcasecmp(fn, "json_pretty")) {
        int isbp = !strcasecmp(fn, "jsonb_patch");
        if (na < (!strcasecmp(fn, "json_pretty") ? 1 : 2)) return sq_eval_error(vm, "wrong number of arguments");
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
        SqJVal *root = sqj_load_val(&a); sqval_free(&a);
        if (!root) return sq_eval_error(vm, "malformed JSON");
        if (!strcasecmp(fn, "json_patch") || isbp) {
            SqVal b; if (!sq_eval(ctx, e->args[1], &b)) { sqj_free(root); return 0; }
            if (b.t == SQ_NULL) { sqval_free(&b); sqj_free(root); sqval_null(out); return 1; }
            SqJVal *patch = sqj_load_val(&b); sqval_free(&b);
            if (!patch) { sqj_free(root); return sq_eval_error(vm, "malformed JSON"); }
            root = sqj_patch_apply(root, patch);
            sqj_free(patch);
            sqj_emit_json(root, isbp, out); sqj_free(root); return 1;
        }
        char *ind = xstrdup("    ");
        if (na > 1) {
            SqVal iv; if (!sq_eval(ctx, e->args[1], &iv)) { sqj_free(root); free(ind); return 0; }
            if (iv.t != SQ_NULL) { free(ind); ind = sqval_text_dup(&iv); }
            sqval_free(&iv);
        }
        Buf ob; buf_init(&ob); sqj_pretty_d(&ob, root, ind, 0);
        sqval_text(out, ob.data ? ob.data : "", (int)ob.len);
        free(ob.data); free(ind); sqj_free(root); return 1;
    }
    if (!strcasecmp(fn, "sqlite_compileoption_used")) {
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        char *s = sqval_text_dup(&a); sqval_free(&a);
        int r = !strcasecmp(s, "ENABLE_FTS5") || !strcasecmp(s, "ENABLE_MATH_FUNCTIONS") || !strcasecmp(s, "DEFAULT_PAGE_SIZE") || !strcasecmp(s, "ENABLE_JSONB");
        free(s); sqval_int(out, r); return 1;
    }
    if (!strcasecmp(fn, "sqlite_compileoption_get")) {
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        long long idx = sqval_i64(&a); sqval_free(&a);
        static const char *opts[5] = {"COMPILER=c99","DEFAULT_PAGE_SIZE=4096","ENABLE_FTS5","ENABLE_JSONB","ENABLE_MATH_FUNCTIONS"};
        if (idx >= 0 && idx < 5) sqval_text(out, opts[idx], -1); else sqval_null(out);
        return 1;
    }
    if (!strcasecmp(fn, "subtype")) {
        for (int i = 0; i < na; i++) { SqVal a; if (!sq_eval(ctx, e->args[i], &a)) return 0; sqval_free(&a); }
        sqval_int(out, 0); return 1;
    }
    if (!strcasecmp(fn, "sqlite_log")) {
        for (int i = 0; i < na; i++) { SqVal a; if (!sq_eval(ctx, e->args[i], &a)) return 0; sqval_free(&a); }
        sqval_null(out); return 1;
    }
    if (!strcasecmp(fn, "total_changes")) { sqval_int(out, ctx->db ? ctx->db->total_changes : 0); return 1; }
    if (!strcasecmp(fn, "changes")) { sqval_int(out, ctx->db ? ctx->db->last_changes : 0); return 1; }
    if (!strcasecmp(fn, "last_insert_rowid")) { sqval_int(out, ctx->db ? ctx->db->last_insert_rowid : 0); return 1; }
    if (!strcasecmp(fn, "json_error_position")) {
        if (na < 1) { sqval_null(out); return 1; }
        SqVal a; if (!sq_eval(ctx, e->args[0], &a)) return 0;
        if (a.t == SQ_NULL) { sqval_null(out); return 1; }
        if (a.t == SQ_BLOB) { sqval_free(&a); sqval_int(out, 0); return 1; }
        char *s = sqval_text_dup(&a); int sl = (int)strlen(s); sqval_free(&a);
        long long pos = sqj_error_position(s, sl);
        free(s); sqval_int(out, pos); return 1;
    }
    if (!strcasecmp(fn, "sqlite_source_id")) { sqval_text(out, "2026-10-16 14:45:20 555e07ef33f69a0957d24d8e555b702464a131d6f1607f4c3c1e4551e8e6ca76", -1); return 1; }
    if (!strcasecmp(fn, "sqlite_version")) { sqval_text(out, "3.47.0", -1); return 1; }
    if (!strcasecmp(fn, "random")) { sqval_int(out, (long long)((unsigned)rand() | ((unsigned)rand() << 15))); return 1; }
    return -1;
}
typedef struct { SqVal *vals; int n, cap; } SqSeenVals;
static void sq_seen_free(SqSeenVals *s) {
    for (int i = 0; i < s->n; i++) sqval_free(&s->vals[i]);
    free(s->vals); s->vals = NULL; s->n = s->cap = 0;
}
static int sq_seen_add(SqSeenVals *s, const SqVal *v, const char *coll) {
    for (int i = 0; i < s->n; i++) { int isn = 0; if (sqval_cmp_coll(&s->vals[i], v, &isn, coll) == 0) return 0; }
    if (s->n >= s->cap) { s->cap = s->cap ? s->cap * 2 : 8; s->vals = (SqVal *)xrealloc(s->vals, sizeof(SqVal) * (size_t)s->cap); }
    sqval_copy(&s->vals[s->n++], v);
    return 1;
}
static int sq_agg_ord_cmp_val(const SqVal *va, const SqVal *vb, const SqWinOrd *o) {
    int an = va->t == SQ_NULL, bn = vb->t == SQ_NULL;
    if (an || bn) {
        if (an && bn) return 0;
        int null_first = (o->nulls == 1) || (o->nulls == 0 && !o->desc);
        return (an == null_first) ? -1 : 1;
    }
    int isn = 0; int c = sqval_cmp_coll(va, vb, &isn, o->coll);
    return o->desc ? -c : c;
}
static SqRow **sq_agg_order_rows(SqEval *ctx, SqExpr *e, SqRow **src, int ng) {
    int no = e->naorder;
    if (no <= 0 || ng <= 1) return NULL;
    SqVal *keys = (SqVal *)sq_calloc((size_t)ng * (size_t)no, sizeof(SqVal));
    for (int i = 0; i < ng; i++) {
        for (int k = 0; k < no; k++) {
            if (!sq_eval_row(ctx, src[i], e->aorder[k].e, &keys[i * no + k])) {
                for (int z = 0; z <= i; z++) for (int y = 0; y < no; y++) sqval_free(&keys[z * no + y]);
                free(keys); return NULL;
            }
        }
    }
    int *idx = (int *)xmalloc(sizeof(int) * (size_t)ng);
    for (int i = 0; i < ng; i++) idx[i] = i;
    for (int i = 1; i < ng; i++) {
        int cur = idx[i], j = i - 1;
        while (j >= 0) {
            int cmp = 0;
            for (int k = 0; k < no && cmp == 0; k++) cmp = sq_agg_ord_cmp_val(&keys[idx[j] * no + k], &keys[cur * no + k], &e->aorder[k]);
            if (cmp <= 0) break;
            idx[j + 1] = idx[j]; j--;
        }
        idx[j + 1] = cur;
    }
    SqRow **res = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)ng);
    for (int i = 0; i < ng; i++) res[i] = src[idx[i]];
    free(idx);
    for (int i = 0; i < ng * no; i++) sqval_free(&keys[i]);
    free(keys);
    return res;
}
static int sq_eval_agg(SqEval *ctx, SqExpr *e, SqVal *out) {
    const char *fn = e->name ? e->name : "";
    int na = e->nargs;
    SqRow **grows = ctx->grows; int ng = ctx->ngrows;
    SqRow **ordrows = NULL;
    if (e->naorder > 0 && ng > 1) {
        SqEval octx = *ctx;
        SqRow **ord = sq_agg_order_rows(&octx, e, grows, ng);
        if (!ord) return sq_eval_error(ctx->vm, "ORDER BY term does not match any column in the result set");
        ordrows = ord; grows = ord;
    }
    SqExpr *fe = e->filter;
    SqSeenVals seen; memset(&seen, 0, sizeof(seen));
    const char *aggcoll = sq_expr_coll_ctx(ctx, na > 0 ? e->args[0] : NULL);
    int use_dist = e->distinct != 0;
    if (use_dist && (na != 1 || (e->args[0] && e->args[0]->kind == EX_STAR))) {
        const char *m = (na == 1 && e->args[0] && e->args[0]->kind == EX_STAR) ? "near \"*\": syntax error" : "DISTINCT aggregates must have exactly one argument";
        return sq_eval_error(ctx->vm, m);
    }
    int bad_arity = 0;
    if (!strcasecmp(fn, "count")) bad_arity = na > 1;
    else if (!strcasecmp(fn, "group_concat") || !strcasecmp(fn, "string_agg")) bad_arity = na < 1 || na > 2;
    else if (!strcasecmp(fn, "json_group_array") || !strcasecmp(fn, "jsonb_group_array")) bad_arity = na != 1;
    else if (!strcasecmp(fn, "json_group_object") || !strcasecmp(fn, "jsonb_group_object")) bad_arity = na != 2;
    else bad_arity = na != 1;
    if (bad_arity) {
        char m[160]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", fn);
        return sq_eval_error(ctx->vm, m);
    }
    if (!strcasecmp(fn, "count")) {
        long long cnt = 0;
        if (na == 0 || (na > 0 && e->args[0]->kind == EX_STAR)) {
            if (!fe) cnt = ng;
            else for (int i = 0; i < ng; i++) {
                SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) return 0;
                if (sqval_truth(&fv)) cnt++;
                sqval_free(&fv);
            }
        } else {
            for (int i = 0; i < ng; i++) {
                if (fe) {
                    SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) return 0;
                    int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
                }
                SqVal v; if (!sq_eval_row(ctx, grows[i], e->args[0], &v)) { sq_seen_free(&seen); return 0; }
                if (v.t != SQ_NULL && (!use_dist || sq_seen_add(&seen, &v, aggcoll))) cnt++;
                sqval_free(&v);
            }
        }
        sq_seen_free(&seen);
        free(ordrows);
        sqval_int(out, cnt); return 1;
    }
    if (!strcasecmp(fn, "group_concat") || !strcasecmp(fn, "string_agg")) {
        char *sep = xstrdup(","); Buf b; buf_init(&b); int any = 0;
        if (na > 1) {
            SqVal sv; if (!sq_eval(ctx, e->args[1], &sv)) { free(sep); free(b.data); return 0; }
            char *tmp = sqval_text_dup(&sv); free(sep); sep = tmp; sqval_free(&sv);
        }
        for (int i = 0; i < ng; i++) {
            if (fe) {
                SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) { free(sep); free(b.data); sq_seen_free(&seen); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            SqVal v; if (!sq_eval_row(ctx, grows[i], e->args[0], &v)) { free(sep); free(b.data); sq_seen_free(&seen); return 0; }
            if (v.t == SQ_NULL) { sqval_free(&v); continue; }
            if (use_dist && !sq_seen_add(&seen, &v, aggcoll)) { sqval_free(&v); continue; }
            if (any) buf_append(&b, sep);
            char *ts = sqval_text_dup(&v); buf_append(&b, ts); free(ts); any = 1; sqval_free(&v);
        }
        free(sep); sq_seen_free(&seen);
        free(ordrows);
        if (!any) { free(b.data); sqval_null(out); return 1; }
        sqval_text(out, b.data, (int)b.len); free(b.data); return 1;
    }
    if (!strcasecmp(fn, "json_group_array") || !strcasecmp(fn, "jsonb_group_array")) {
        int isb = fn[4] == 'b';
        Buf b; buf_init(&b); buf_putc(&b, '[');
        int any = 0;
        for (int i = 0; i < ng; i++) {
            if (fe) {
                SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) { free(b.data); sq_seen_free(&seen); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            SqVal v; if (!sq_eval_row(ctx, grows[i], na > 0 ? e->args[0] : NULL, &v)) { free(b.data); sq_seen_free(&seen); return 0; }
            if (use_dist && !sq_seen_add(&seen, &v, aggcoll)) { sqval_free(&v); continue; }
            if (v.t == SQ_NULL) sqval_null(&v);
            if (any) buf_putc(&b, ',');
            if (v.t == SQ_BLOB) { sqval_free(&v); free(b.data); sq_seen_free(&seen); return sq_eval_error(ctx->vm, "JSON cannot hold BLOB values"); }
            sqj_sql_value_to_json(&b, &v); sqval_free(&v); any = 1;
        }
        buf_putc(&b, ']');
        sq_seen_free(&seen);
        free(ordrows);
        if (isb) { SqJVal *rb = sqj_parse(b.data ? b.data : "[]", (int)b.len, NULL); sqj_emit_json(rb, 1, out); sqj_free(rb); free(b.data); return 1; }
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); return 1;
    }
    if (!strcasecmp(fn, "json_group_object") || !strcasecmp(fn, "jsonb_group_object")) {
        int isb = fn[4] == 'b';
        if (na != 2) {
            char em[96]; snprintf(em, sizeof(em), "wrong number of arguments to function %s()", fn);
            return sq_eval_error(ctx->vm, em);
        }
        Buf b; buf_init(&b); buf_putc(&b, '{');
        int any = 0;
        if (na >= 2) for (int i = 0; i < ng; i++) {
            if (fe) {
                SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) { free(b.data); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            SqVal k; if (!sq_eval_row(ctx, grows[i], e->args[0], &k)) { free(b.data); return 0; }
            if (k.t == SQ_NULL) { sqval_free(&k); continue; }
            SqVal v; if (!sq_eval_row(ctx, grows[i], e->args[1], &v)) { sqval_free(&k); free(b.data); return 0; }
            if (k.t == SQ_BLOB || v.t == SQ_BLOB) { sqval_free(&k); sqval_free(&v); free(b.data); return sq_eval_error(ctx->vm, "JSON cannot hold BLOB values"); }
            if (any) buf_putc(&b, ',');
            char *ks = sqval_text_dup(&k); sqj_dump_str(&b, ks, (int)strlen(ks)); free(ks); buf_putc(&b, ':');
            sqj_sql_value_to_json(&b, &v); any = 1;
            sqval_free(&k); sqval_free(&v);
        }
        buf_putc(&b, '}');
        free(ordrows);
        if (isb) { SqJVal *rb = sqj_parse(b.data ? b.data : "{}", (int)b.len, NULL); sqj_emit_json(rb, 1, out); sqj_free(rb); free(b.data); return 1; }
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); return 1;
    }
    /* sum/total/avg/min/max */
    SqVal acc; sqval_null(&acc); int any = 0; double sum = 0; long long nnum = 0;
    for (int i = 0; i < ng; i++) {
        if (fe) {
            SqVal fv; if (!sq_eval_row(ctx, grows[i], fe, &fv)) { sqval_free(&acc); sq_seen_free(&seen); return 0; }
            int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
        }
        SqVal v; if (!sq_eval_row(ctx, grows[i], na > 0 ? e->args[0] : NULL, &v)) { sqval_free(&acc); sq_seen_free(&seen); return 0; }
        if (v.t == SQ_NULL) { sqval_free(&v); continue; }
        if (use_dist && !sq_seen_add(&seen, &v, aggcoll)) { sqval_free(&v); continue; }
        if (!strcasecmp(fn, "min") || !strcasecmp(fn, "max")) {
            if (!any) { acc = v; any = 1; continue; }
            int isn = 0; int c = sqval_cmp_coll(&v, &acc, &isn, aggcoll);
            if ((!strcasecmp(fn, "min") && c < 0) || (!strcasecmp(fn, "max") && c > 0)) { sqval_free(&acc); acc = v; }
            else sqval_free(&v);
        } else {
            sum += sqval_num(&v); any = 1; nnum++; sqval_free(&v);
        }
    }
    sq_seen_free(&seen);
    free(ordrows);
    if (!strcasecmp(fn, "min") || !strcasecmp(fn, "max")) { if (!any) { sqval_free(&acc); sqval_null(out); return 1; } *out = acc; return 1; }
    if (!strcasecmp(fn, "total")) { sqval_real(out, any ? sum : 0.0); return 1; }
    if (!any) { sqval_null(out); return 1; }
    if (!strcasecmp(fn, "sum")) { if (floor(sum) == sum && sum >= -9.2e18 && sum <= 9.2e18) sqval_int(out, (long long)sum); else sqval_real(out, sum); return 1; }
    if (!strcasecmp(fn, "avg")) { sqval_real(out, sum / (double)(nnum > 0 ? nnum : 1)); return 1; }
    return 0;
}

/* ---------- window functions (OVER clause) ---------- */
struct SqWinCol { SqExpr *e; SqVal *vals; int n; };
typedef struct { SqRow **rows; int n; } SqWinGrp;
typedef struct { int idx; SqVal *pk; SqVal *ok; } SqWinRow;
static SqWinRow *g_win_sort_rows = NULL;
static int g_win_sort_np = 0, g_win_sort_no = 0;
static SqWinOrd *g_win_sort_ord = NULL;
static const char *g_win_sort_pcoll[64], *g_win_sort_ocoll[64];
static int sq_win_val_cmp(const SqVal *a, const SqVal *b, int nulls_first, const char *coll) {
    int an = a->t == SQ_NULL, bn = b->t == SQ_NULL;
    if (an || bn) {
        if (an && bn) return 0;
        if (an) return nulls_first ? -1 : 1;
        return nulls_first ? 1 : -1;
    }
    int isn = 0; int c = sqval_cmp_coll(a, b, &isn, coll);
    if (isn) return 0;
    return c;
}
static int sq_win_part_cmp(const SqVal *a, const SqVal *b, const char *coll) {
    int an = a->t == SQ_NULL, bn = b->t == SQ_NULL;
    if (an || bn) { if (an && bn) return 0; return an ? -1 : 1; }
    int isn = 0; int c = sqval_cmp_coll(a, b, &isn, coll);
    return isn ? 0 : c;
}
static int sq_win_order_cmp(const SqVal *a, const SqVal *b, const SqWinOrd *o) {
    int nulls_first = o->nulls == 1 || (o->nulls == 0 && !o->desc);
    int c = sq_win_val_cmp(a, b, nulls_first, o->coll);
    if (nulls_first) {
        int an = a->t == SQ_NULL, bn = b->t == SQ_NULL;
        if (an || bn) return c ? (an ? -1 : 1) : 0;
    } else {
        int an = a->t == SQ_NULL, bn = b->t == SQ_NULL;
        if (an || bn) return c ? (an ? 1 : -1) : 0;
    }
    return o->desc ? -c : c;
}
static int sq_win_sort_cmp(const void *pa, const void *pb) {
    const SqWinRow *a = (const SqWinRow *)pa, *b = (const SqWinRow *)pb;
    for (int i = 0; i < g_win_sort_np; i++) {
        int c = sq_win_part_cmp(&a->pk[i], &b->pk[i], i < 64 ? g_win_sort_pcoll[i] : NULL);
        if (c) return c;
    }
    for (int i = 0; i < g_win_sort_no; i++) {
        int c = sq_win_order_cmp(&a->ok[i], &b->ok[i], &g_win_sort_ord[i]);
        if (c) return c;
    }
    return a->idx < b->idx ? -1 : (a->idx > b->idx ? 1 : 0);
}
static int sq_expr_has_window(SqExpr *e) {
    if (!e) return 0;
    if (e->is_window) return 1;
    if (sq_expr_has_window(e->a) || sq_expr_has_window(e->b) || sq_expr_has_window(e->c)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_expr_has_window(e->args[i])) return 1;
    for (int i = 0; i < e->ncase; i++) if (sq_expr_has_window(e->when_e[i]) || sq_expr_has_window(e->then_e[i])) return 1;
    if (sq_expr_has_window(e->else_e)) return 1;
    return 0;
}
static void sq_win_collect(SqExpr *e, struct SqWinCol **arr, int *n) {
    if (!e) return;
    if (e->is_window) {
        for (int i = 0; i < *n; i++) if ((*arr)[i].e == e) return;
        *arr = (struct SqWinCol *)xrealloc(*arr, sizeof(struct SqWinCol) * (size_t)(*n + 1));
        memset(&(*arr)[*n], 0, sizeof(struct SqWinCol));
        (*arr)[*n].e = e; (*n)++;
        return;
    }
    sq_win_collect(e->a, arr, n); sq_win_collect(e->b, arr, n); sq_win_collect(e->c, arr, n);
    for (int i = 0; i < e->nargs; i++) sq_win_collect(e->args[i], arr, n);
    for (int i = 0; i < e->ncase; i++) { sq_win_collect(e->when_e[i], arr, n); sq_win_collect(e->then_e[i], arr, n); }
    sq_win_collect(e->else_e, arr, n);
}
static void sq_win_rows_free(SqWinRow *wr, int n, int np, int no) {
    if (!wr) return;
    for (int i = 0; i < n; i++) {
        if (wr[i].pk) { for (int k = 0; k < np; k++) sqval_free(&wr[i].pk[k]); free(wr[i].pk); }
        if (wr[i].ok) { for (int k = 0; k < no; k++) sqval_free(&wr[i].ok[k]); free(wr[i].ok); }
    }
    free(wr);
}
static void sq_win_setrow(SqEval *c, const SqWinGrp *grp, SqRow *row) {
    c->row = row;
    c->grows = grp ? grp->rows : NULL;
    c->ngrows = grp ? grp->n : 0;
    c->wincols = NULL; c->nwincols = 0; c->win_row = 0;
}
static int sq_win_eval_at(SqEval *base, SqRow *row, const SqWinGrp *grp, SqExpr *e, SqVal *out) {
    SqEval c = *base;
    sq_win_setrow(&c, grp, row);
    return sq_eval(&c, e, out);
}
static int sq_win_num_eval(SqEval *base, SqRow *cur, const SqWinGrp *grp, SqExpr *e, long long *out) {
    if (!e) { *out = 0; return 1; }
    SqVal v;
    if (!sq_win_eval_at(base, cur, grp, e, &v)) return 0;
    if (v.t == SQ_NULL) *out = 0;
    else *out = sqval_i64(&v);
    sqval_free(&v);
    return 1;
}
static int sq_win_okey_eq(const SqVal *a, const SqVal *b, const char *coll) {
    if (a->t == SQ_NULL || b->t == SQ_NULL) return a->t == SQ_NULL && b->t == SQ_NULL;
    int isn = 0; return sqval_cmp_coll(a, b, &isn, coll) == 0;
}
static int sq_win_frame_bounds(SqEval *base, SqExpr *e, SqWinRow *run, int m, int j,
                               const int *peer_s, const int *peer_e,
                               const int *gid, const int *gstart, const int *gend, int ng,
                               const SqWinGrp *curgrp, int *out_s, int *out_e) {
    SqRow *cur = base->row;
    int unit = e->frame_unit;
    if (unit == 0) {
        *out_s = 0;
        *out_e = e->nworder > 0 ? peer_e[j] : (m - 1);
        return 1;
    }
    if (unit == 1) { /* ROWS */
        long long ns = 0, ne = 0;
        int ts = e->fstart_type, te = e->fend_type;
        if (!sq_win_num_eval(base, cur, curgrp, e->fstart_expr, &ns)) return 0;
        if (!sq_win_num_eval(base, cur, curgrp, e->fend_expr, &ne)) return 0;
        long long s, en;
        if (ts == 0) s = 0;
        else if (ts == 4) s = m;
        else if (ts == 1) s = (long long)j - ns;
        else if (ts == 3) s = (long long)j + ns;
        else s = j;
        if (te == 0) en = -1;
        else if (te == 4) en = m - 1;
        else if (te == 1) en = (long long)j - ne;
        else if (te == 3) en = (long long)j + ne;
        else en = j;
        if (s < 0) s = 0;
        if (s > m) s = m;
        if (en < -1) en = -1;
        if (en > m - 1) en = m - 1;
        *out_s = (int)s; *out_e = (int)en;
        return 1;
    }
    if (unit == 3) { /* GROUPS */
        int g = gid[j];
        long long ns = 0, ne = 0;
        int ts = e->fstart_type, te = e->fend_type;
        if (!sq_win_num_eval(base, cur, curgrp, e->fstart_expr, &ns)) return 0;
        if (!sq_win_num_eval(base, cur, curgrp, e->fend_expr, &ne)) return 0;
        long long s, en;
        if (ts == 0) s = 0;
        else if (ts == 4) s = m;
        else if (ts == 2) s = gstart[g];
        else if (ts == 1) { long long tg = (long long)g - ns; s = tg < 0 ? 0 : gstart[tg]; }
        else { long long tg = (long long)g + ns; s = tg >= ng ? m : gstart[tg]; }
        if (te == 0) en = -1;
        else if (te == 4) en = m - 1;
        else if (te == 2) en = gend[g];
        else if (te == 1) { long long tg = (long long)g - ne; en = tg < 0 ? -1 : gend[tg]; }
        else { long long tg = (long long)g + ne; en = tg >= ng ? m - 1 : gend[tg]; }
        if (s < 0) s = 0; if (s > m) s = m;
        if (en < -1) en = -1; if (en > m - 1) en = m - 1;
        *out_s = (int)s; *out_e = (int)en;
        return 1;
    }
    /* RANGE */
    int ts = e->fstart_type, te = e->fend_type;
    int has_off = (ts == 1 || ts == 3 || te == 1 || te == 3);
    if (e->nworder == 0) {
        if (has_off) {
            sq_throw_sql(base->vm, "RANGE with offset PRECEDING/FOLLOWING requires one ORDER BY expression");
            return 0;
        }
        int s = ts == 4 ? m : 0;
        int en = te == 0 ? -1 : (m - 1);
        if (s > en) { s = 0; en = -1; }
        *out_s = s; *out_e = en;
        return 1;
    }
    if (e->nworder != 1) {
        if (has_off) {
            sq_throw_sql(base->vm, "RANGE with offset PRECEDING/FOLLOWING requires one ORDER BY expression");
            return 0;
        }
        int s = ts == 2 ? peer_s[j] : (ts == 4 ? m : 0);
        int en = te == 2 ? peer_e[j] : (te == 0 ? -1 : (m - 1));
        if (s > en) { s = 0; en = -1; }
        *out_s = s; *out_e = en;
        return 1;
    }
    SqWinOrd *ord = &e->worder[0];
    SqVal *ck = &run[j].ok[0];
    long long ns = 0, ne = 0;
    if (ts == 1 || ts == 3) { if (!sq_win_num_eval(base, cur, curgrp, e->fstart_expr, &ns)) return 0; }
    if (te == 1 || te == 3) { if (!sq_win_num_eval(base, cur, curgrp, e->fend_expr, &ne)) return 0; }
    int cnull = ck->t == SQ_NULL;
    double curv = cnull ? 0.0 : sqval_num(ck);
    int s = m, en = -1;
    for (int p = 0; p < m; p++) {
        SqVal *vk = &run[p].ok[0];
        int vnull = vk->t == SQ_NULL;
        int in_s = 1, in_e = 1;
        if (ts == 0) in_s = 1;
        else if (ts == 4) in_s = 0;
        else if (ts == 2) in_s = 1;
        else {
            double off = ts == 1 ? -(double)ns : (double)ns;
            double target = curv + (ord->desc ? -off : off);
            int ge, le;
            if (cnull && vnull) { ge = 1; le = 1; }
            else if (cnull) { ge = 1; le = 0; }
            else if (vnull) { ge = 0; le = 1; }
            else { double v = sqval_num(vk); ge = v >= target - 1e-12; le = v <= target + 1e-12; }
            in_s = ord->desc ? le : ge;
        }
        if (te == 0) in_e = 0;
        else if (te == 4) in_e = 1;
        else if (te == 2) in_e = 1;
        else {
            double off = te == 1 ? -(double)ne : (double)ne;
            double target = curv + (ord->desc ? -off : off);
            int ge, le;
            if (cnull && vnull) { ge = 1; le = 1; }
            else if (cnull) { ge = 1; le = 0; }
            else if (vnull) { ge = 0; le = 1; }
            else { double v = sqval_num(vk); ge = v >= target - 1e-12; le = v <= target + 1e-12; }
            in_e = ord->desc ? ge : le;
        }
        if (in_s && s == m) s = p;
        if (in_e) en = p;
    }
    if (ts == 2) s = peer_s[j];
    if (te == 2) en = peer_e[j];
    if (ts == 0) s = 0;
    if (te == 4) en = m - 1;
    if (s > en) { s = 0; en = -1; }
    *out_s = s; *out_e = en;
    return 1;
}
static int sq_win_excl_pos(int excl, int pos, int curj, const int *peer_s, const int *peer_e) {
    if (!excl) return 0;
    if (excl == 1) return pos == curj;
    if (excl == 2) return pos >= peer_s[curj] && pos <= peer_e[curj];
    if (excl == 3) return pos >= peer_s[curj] && pos <= peer_e[curj] && pos != curj;
    return 0;
}
static int sq_win_agg_grp(SqEval *base, SqExpr *e, SqRow **filtered, const SqWinGrp *wgrps,
                          SqWinRow *wr, int ps, int fs, int fe, const SqWinGrp *curgrp, SqRow *cur,
                          int excl, int curj, const int *peer_s, const int *peer_e, SqVal *out) {
    const char *fn = e->name ? e->name : "";
    int na = e->nargs, cnt = fe >= fs ? fe - fs + 1 : 0;
    VM *vm = base->vm;
    if (!strcasecmp(fn, "count")) {
        long long c = 0;
        if (na == 0 || (na > 0 && e->args[0]->kind == EX_STAR)) {
            if (!e->filter && !excl) c = cnt;
            else for (int q = 0; q < cnt; q++) {
                int pos = fs + q;
                if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
                int idx = wr[ps + pos].idx; SqVal fv;
                if (!e->filter) { c++; continue; }
                if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->filter, &fv)) return 0;
                if (sqval_truth(&fv)) c++;
                sqval_free(&fv);
            }
        } else for (int q = 0; q < cnt; q++) {
            int pos = fs + q;
            if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
            int idx = wr[ps + pos].idx;
            if (e->filter) {
                SqVal fv;
                if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->filter, &fv)) return 0;
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            SqVal v;
            if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->args[0], &v)) return 0;
            if (v.t != SQ_NULL) c++;
            sqval_free(&v);
        }
        sqval_int(out, c); return 1;
    }
    if (!strcasecmp(fn, "group_concat") || !strcasecmp(fn, "string_agg")) {
        char *sep = xstrdup(","); Buf b; buf_init(&b); int any = 0;
        if (na > 1) {
            SqVal sv;
            if (!sq_win_eval_at(base, cur, curgrp, e->args[1], &sv)) { free(sep); free(b.data); return 0; }
            char *tmp = sqval_text_dup(&sv); free(sep); sep = tmp; sqval_free(&sv);
        }
        for (int q = 0; q < cnt; q++) {
            int pos = fs + q;
            if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
            int idx = wr[ps + pos].idx; SqVal v;
            if (e->filter) {
                SqVal fv;
                if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->filter, &fv)) { free(sep); free(b.data); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->args[0], &v)) { free(sep); free(b.data); return 0; }
            if (v.t == SQ_NULL) { sqval_free(&v); continue; }
            if (any) buf_append(&b, sep);
            char *ts = sqval_text_dup(&v); buf_append(&b, ts); free(ts); any = 1; sqval_free(&v);
        }
        free(sep);
        if (!any) { free(b.data); sqval_null(out); return 1; }
        sqval_text(out, b.data, (int)b.len); free(b.data); return 1;
    }
    if (!strcasecmp(fn, "json_group_array") || !strcasecmp(fn, "jsonb_group_array")) {
        int isb = fn[4] == 'b';
        Buf b; buf_init(&b); buf_putc(&b, '['); int any = 0;
        for (int q = 0; q < cnt; q++) {
            int pos = fs + q;
            if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
            int idx = wr[ps + pos].idx; SqVal v;
            if (e->filter) {
                SqVal fv;
                if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->filter, &fv)) { free(b.data); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, na > 0 ? e->args[0] : NULL, &v)) { free(b.data); return 0; }
            if (any) buf_putc(&b, ',');
            if (v.t == SQ_BLOB) { sqval_free(&v); free(b.data); return sq_eval_error(vm, "JSON cannot hold BLOB values"); }
            sqj_sql_value_to_json(&b, &v); sqval_free(&v); any = 1;
        }
        buf_putc(&b, ']');
        if (isb) { SqJVal *rb = sqj_parse(b.data ? b.data : "[]", (int)b.len, NULL); sqj_emit_json(rb, 1, out); sqj_free(rb); free(b.data); return 1; }
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); return 1;
    }
    if (!strcasecmp(fn, "json_group_object") || !strcasecmp(fn, "jsonb_group_object")) {
        int isb = fn[4] == 'b';
        Buf b; buf_init(&b); buf_putc(&b, '{'); int any = 0;
        if (na >= 2) for (int q = 0; q < cnt; q++) {
            int pos = fs + q;
            if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
            int idx = wr[ps + pos].idx; const SqWinGrp *g = wgrps ? &wgrps[idx] : NULL; SqVal k;
            if (e->filter) {
                SqVal fv;
                if (!sq_win_eval_at(base, filtered[idx], g, e->filter, &fv)) { free(b.data); return 0; }
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            if (!sq_win_eval_at(base, filtered[idx], g, e->args[0], &k)) { free(b.data); return 0; }
            if (k.t == SQ_NULL) { sqval_free(&k); continue; }
            SqVal v;
            if (!sq_win_eval_at(base, filtered[idx], g, e->args[1], &v)) { sqval_free(&k); free(b.data); return 0; }
            if (k.t == SQ_BLOB || v.t == SQ_BLOB) { sqval_free(&k); sqval_free(&v); free(b.data); return sq_eval_error(vm, "JSON cannot hold BLOB values"); }
            if (any) buf_putc(&b, ',');
            char *ks = sqval_text_dup(&k); sqj_dump_str(&b, ks, (int)strlen(ks)); free(ks); buf_putc(&b, ':');
            sqj_sql_value_to_json(&b, &v); any = 1;
            sqval_free(&k); sqval_free(&v);
        }
        buf_putc(&b, '}');
        if (isb) { SqJVal *rb = sqj_parse(b.data ? b.data : "{}", (int)b.len, NULL); sqj_emit_json(rb, 1, out); sqj_free(rb); free(b.data); return 1; }
        sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data); return 1;
    }
    SqVal acc; sqval_null(&acc); int any = 0; double sum = 0; long long nnum = 0;
    for (int q = 0; q < cnt; q++) {
        int pos = fs + q;
        if (sq_win_excl_pos(excl, pos, curj, peer_s, peer_e)) continue;
        int idx = wr[ps + pos].idx; SqVal v;
        if (e->filter) {
            SqVal fv;
            if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, e->filter, &fv)) { sqval_free(&acc); return 0; }
            int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
        }
        if (!sq_win_eval_at(base, filtered[idx], wgrps ? &wgrps[idx] : NULL, na > 0 ? e->args[0] : NULL, &v)) { sqval_free(&acc); return 0; }
        if (v.t == SQ_NULL) continue;
        if (!strcasecmp(fn, "min") || !strcasecmp(fn, "max")) {
            if (!any) { acc = v; any = 1; continue; }
            int isn = 0; int c = sqval_cmp_coll(&v, &acc, &isn, sq_expr_coll_ctx(base, na > 0 ? e->args[0] : NULL));
            if ((!strcasecmp(fn, "min") && c < 0) || (!strcasecmp(fn, "max") && c > 0)) { sqval_free(&acc); acc = v; }
            else sqval_free(&v);
        } else { sum += sqval_num(&v); any = 1; nnum++; sqval_free(&v); }
    }
    if (!strcasecmp(fn, "min") || !strcasecmp(fn, "max")) { if (!any) { sqval_free(&acc); sqval_null(out); return 1; } *out = acc; return 1; }
    if (!strcasecmp(fn, "total")) { sqval_real(out, any ? sum : 0.0); return 1; }
    if (!any) { sqval_null(out); return 1; }
    if (!strcasecmp(fn, "sum")) { if (floor(sum) == sum && sum >= -9.2e18 && sum <= 9.2e18) sqval_int(out, (long long)sum); else sqval_real(out, sum); return 1; }
    if (!strcasecmp(fn, "avg")) { sqval_real(out, sum / (double)(nnum > 0 ? nnum : 1)); return 1; }
    char m[200]; snprintf(m, sizeof(m), "%s() may not be used as a window function", fn);
    return sq_eval_error(vm, m);
}

static int sq_win_compute(SqEval *base, struct SqWinCol *wc, SqRow **filtered, int nf, const SqWinGrp *wgrps) {
    VM *vm = base->vm;
    SqExpr *e = wc->e;
    wc->n = nf;
    wc->vals = nf > 0 ? (SqVal *)xmalloc(sizeof(SqVal) * (size_t)nf) : NULL;
    for (int i = 0; i < nf; i++) sqval_null(&wc->vals[i]);
    if (nf <= 0) return 1;
    int np = e->nwparts, no = e->nworder;
    SqWinRow *wr = (SqWinRow *)sq_calloc((size_t)nf, sizeof(SqWinRow));
    for (int i = 0; i < nf; i++) {
        wr[i].idx = i;
        if (np > 0) {
            wr[i].pk = (SqVal *)sq_calloc((size_t)np, sizeof(SqVal));
            for (int k = 0; k < np; k++) {
                SqEval c = *base; sq_win_setrow(&c, wgrps ? &wgrps[i] : NULL, filtered[i]);
                if (!sq_eval(&c, e->wparts[k], &wr[i].pk[k])) { sq_win_rows_free(wr, nf, np, no); return 0; }
            }
        }
        if (no > 0) {
            wr[i].ok = (SqVal *)sq_calloc((size_t)no, sizeof(SqVal));
            for (int k = 0; k < no; k++) {
                SqEval c = *base; sq_win_setrow(&c, wgrps ? &wgrps[i] : NULL, filtered[i]);
                if (!sq_eval(&c, e->worder[k].e, &wr[i].ok[k])) { sq_win_rows_free(wr, nf, np, no); return 0; }
            }
        }
    }
    g_win_sort_rows = wr; g_win_sort_np = np; g_win_sort_no = no; g_win_sort_ord = e->worder;
    for (int k = 0; k < np && k < 64; k++) g_win_sort_pcoll[k] = sq_expr_coll_ctx(base, e->wparts[k]);
    for (int k = 0; k < no && k < 64; k++) { e->worder[k].coll = sq_expr_coll_ctx(base, e->worder[k].e); g_win_sort_ocoll[k] = e->worder[k].coll; }
    if (nf > 1) qsort(wr, (size_t)nf, sizeof(SqWinRow), sq_win_sort_cmp);
    const char *fn = e->name ? e->name : "";
    int is_agg = sq_is_agg_name(fn);
    int is_rank = !strcasecmp(fn, "row_number") || !strcasecmp(fn, "rank") || !strcasecmp(fn, "dense_rank") ||
                  !strcasecmp(fn, "percent_rank") || !strcasecmp(fn, "cume_dist") || !strcasecmp(fn, "ntile");
    int is_nav = !strcasecmp(fn, "lag") || !strcasecmp(fn, "lead");
    int is_val = !strcasecmp(fn, "first_value") || !strcasecmp(fn, "last_value") || !strcasecmp(fn, "nth_value");
    if (e->filter && !is_agg) {
        sq_win_rows_free(wr, nf, np, no);
        return sq_eval_error(vm, "FILTER clause may only be used with aggregate window functions");
    }
    if (!is_agg && !is_rank && !is_nav && !is_val) {
        char m[200]; snprintf(m, sizeof(m), "%s() may not be used as a window function", fn);
        sq_win_rows_free(wr, nf, np, no);
        return sq_eval_error(vm, m);
    }
    int i = 0;
    while (i < nf) {
        int ps = i;
        while (i < nf) {
            if (i > ps) {
                int same = 1;
                for (int k = 0; k < np; k++) if (sq_win_part_cmp(&wr[i].pk[k], &wr[i-1].pk[k], k < 64 ? g_win_sort_pcoll[k] : NULL) != 0) { same = 0; break; }
                if (!same) break;
            }
            i++;
        }
        int pe = i; /* [ps, pe) one partition */
        int m = pe - ps;
        int *peer_s = (int *)xmalloc(sizeof(int) * (size_t)m);
        int *peer_e = (int *)xmalloc(sizeof(int) * (size_t)m);
        int capg = 16, ng = 0; int *gstart = (int *)xmalloc(sizeof(int) * (size_t)capg);
        int *gend = (int *)xmalloc(sizeof(int) * (size_t)capg); int *gid = (int *)xmalloc(sizeof(int) * (size_t)m);
        if (no == 0) {
            for (int j = 0; j < m; j++) { peer_s[j] = 0; peer_e[j] = m - 1; gid[j] = 0; }
            gstart[0] = 0; gend[0] = m - 1; ng = 1;
        } else {
            int j = 0;
            while (j < m) {
                int k = j + 1;
                while (k < m) {
                    int eq = 1;
                    for (int q = 0; q < no; q++) if (!sq_win_okey_eq(&wr[ps + k].ok[q], &wr[ps + j].ok[q], q < 64 ? g_win_sort_ocoll[q] : NULL)) { eq = 0; break; }
                    if (!eq) break;
                    k++;
                }
                if (ng + 1 > capg) { capg *= 2; gstart = (int *)xrealloc(gstart, sizeof(int) * (size_t)capg); gend = (int *)xrealloc(gend, sizeof(int) * (size_t)capg); }
                gstart[ng] = j; gend[ng] = k - 1;
                for (int q = j; q < k; q++) { peer_s[q] = j; peer_e[q] = k - 1; gid[q] = ng; }
                ng++; j = k;
            }
        }
        for (int j = 0; j < m; j++) {
            SqVal res; sqval_null(&res);
            SqRow *cur = filtered[wr[ps + j].idx];
            const SqWinGrp *curgrp = wgrps ? &wgrps[wr[ps + j].idx] : NULL;
            int ok = 1;
            SqEval c = *base; sq_win_setrow(&c, curgrp, cur);
            if (!strcasecmp(fn, "row_number")) { sqval_int(&res, j + 1); }
            else if (!strcasecmp(fn, "rank")) { sqval_int(&res, peer_s[j] + 1); }
            else if (!strcasecmp(fn, "dense_rank")) { sqval_int(&res, gid[j] + 1); }
            else if (!strcasecmp(fn, "percent_rank")) {
                if (m <= 1) sqval_real(&res, 0.0); else sqval_real(&res, (double)peer_s[j] / (double)(m - 1));
            } else if (!strcasecmp(fn, "cume_dist")) {
                sqval_real(&res, (double)(peer_e[j] + 1) / (double)m);
            } else if (!strcasecmp(fn, "ntile")) {
                long long nb = 0;
                if (e->nargs < 1) { ok = sq_eval_error(vm, "wrong number of arguments to function ntile()"); }
                else if (!sq_win_num_eval(&c, cur, curgrp, e->args[0], &nb)) ok = 0;
                else if (nb < 1) ok = sq_eval_error(vm, "argument of ntile must be a positive integer");
                else {
                    long long base_sz = m / nb, rem = m % nb, bucket;
                    if (base_sz == 0) bucket = j + 1;
                    else if (j < rem * (base_sz + 1)) bucket = j / (base_sz + 1) + 1;
                    else bucket = rem + (j - rem * (base_sz + 1)) / base_sz + 1;
                    sqval_int(&res, bucket);
                }
            } else if (is_nav) {
                if (e->nargs < 1) { ok = sq_eval_error(vm, "wrong number of arguments to function lag/lead()"); }
                else {
                    long long off = 1;
                    if (e->nargs >= 2) { if (!sq_win_num_eval(&c, cur, curgrp, e->args[1], &off)) ok = 0; }
                    if (ok) {
                        long long tgt = !strcasecmp(fn, "lag") ? (long long)j - off : (long long)j + off;
                        if (tgt >= 0 && tgt < m) {
                            int tidx = wr[ps + (int)tgt].idx;
                            ok = sq_win_eval_at(&c, filtered[tidx], wgrps ? &wgrps[tidx] : NULL, e->args[0], &res);
                        } else if (e->nargs >= 3) {
                            ok = sq_win_eval_at(&c, cur, curgrp, e->args[2], &res);
                        }
                    }
                }
            } else if (is_val || is_agg) {
                int fs = 0, fe = -1;
                if (!sq_win_frame_bounds(&c, e, wr + ps, m, j, peer_s, peer_e, gid, gstart, gend, ng, curgrp, &fs, &fe)) ok = 0;
                if (ok) {
                    if (is_val) {
                        if (e->nargs < 1) { ok = sq_eval_error(vm, "wrong number of arguments"); }
                        else {
                            int pick = -1;
                            if (!strcasecmp(fn, "first_value")) {
                                for (int p = fs; p <= fe; p++) if (!sq_win_excl_pos(e->frame_exclude, p, j, peer_s, peer_e)) { pick = p; break; }
                            } else if (!strcasecmp(fn, "last_value")) {
                                for (int p = fe; p >= fs; p--) if (!sq_win_excl_pos(e->frame_exclude, p, j, peer_s, peer_e)) { pick = p; break; }
                            } else {
                                long long nth = 1;
                                if (e->nargs >= 2) { if (!sq_win_num_eval(&c, cur, curgrp, e->args[1], &nth)) ok = 0; }
                                if (ok && nth >= 1) {
                                    long long seen = 0;
                                    for (int p = fs; p <= fe; p++) {
                                        if (sq_win_excl_pos(e->frame_exclude, p, j, peer_s, peer_e)) continue;
                                        seen++; if (seen == nth) { pick = p; break; }
                                    }
                                }
                            }
                            if (ok && pick >= fs && pick <= fe && pick >= 0 && pick < m) {
                                int pidx = wr[ps + pick].idx;
                                ok = sq_win_eval_at(&c, filtered[pidx], wgrps ? &wgrps[pidx] : NULL, e->args[0], &res);
                            }
                            else if (ok) sqval_null(&res);
                        }
                    } else if (wgrps) {
                        ok = sq_win_agg_grp(&c, e, filtered, wgrps, wr, ps, fs, fe, curgrp, cur, e->frame_exclude, j, peer_s, peer_e, &res);
                    } else {
                        int cnt = fe >= fs ? fe - fs + 1 : 0;
                        SqRow **fr = cnt > 0 ? (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)cnt) : NULL;
                        int nfr = 0;
                        for (int q = 0; q < cnt; q++) {
                            int pos = fs + q;
                            if (sq_win_excl_pos(e->frame_exclude, pos, j, peer_s, peer_e)) continue;
                            fr[nfr++] = filtered[wr[ps + pos].idx];
                        }
                        SqEval ac = c; ac.row = cur; ac.grows = fr; ac.ngrows = nfr; ac.wincols = NULL; ac.nwincols = 0; ac.win_row = 0;
                        ok = sq_eval_agg(&ac, e, &res);
                        free(fr);
                    }
                }
            }
            if (!ok) { sqval_free(&res); free(peer_s); free(peer_e); free(gstart); free(gend); free(gid); sq_win_rows_free(wr, nf, np, no); return 0; }
            wc->vals[wr[ps + j].idx] = res;
        }
        free(peer_s); free(peer_e); free(gstart); free(gend); free(gid);
    }
    sq_win_rows_free(wr, nf, np, no);
    return 1;
}

static int sq_eval_func(SqEval *ctx, SqExpr *e, SqVal *out) {
    VM *vm = ctx->vm; const char *fn = e->name ? e->name : "";
    if (e->is_window) {
        if (ctx->wincols && ctx->win_row >= 0) {
            for (int wi = 0; wi < ctx->nwincols; wi++) {
                if (ctx->wincols[wi].e == e && ctx->win_row < ctx->wincols[wi].n) {
                    sqval_copy(out, &ctx->wincols[wi].vals[ctx->win_row]);
                    return 1;
                }
            }
        }
        char wm[200]; snprintf(wm, sizeof(wm), "misuse of window function %s()", fn);
        return sq_eval_error(vm, wm);
    }
    if ((!strcasecmp(fn, "min") || !strcasecmp(fn, "max")) && e->nargs > 1) {
        SqVal acc; int any = 0;
        for (int i = 0; i < e->nargs; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { if (any) sqval_free(&acc); return 0; }
            if (v.t == SQ_NULL) { sqval_free(&v); continue; }
            if (!any) { acc = v; any = 1; continue; }
            int isn = 0; int c = sqval_cmp_coll(&v, &acc, &isn, sq_expr_coll_ctx(ctx, e->args[i]));
            if ((!strcasecmp(fn, "min") && c < 0) || (!strcasecmp(fn, "max") && c > 0)) { sqval_free(&acc); acc = v; }
            else sqval_free(&v);
        }
        if (!any) { sqval_null(out); return 1; }
        *out = acc; return 1;
    }
    if (e->filter && !e->is_window) {
        SqFunc *ff = sq_find_func(ctx->db, fn);
        if (!sq_is_agg_name(fn) && !(ff && ff->aggregate)) {
            char fm[200]; snprintf(fm, sizeof(fm), "FILTER may not be used with non-aggregate %s()", fn);
            return sq_eval_error(vm, fm);
        }
    }
    if (sq_is_agg_name(fn) && ctx->grows) return sq_eval_agg(ctx, e, out);
    if (sq_is_agg_name(fn) && !ctx->grows) {
        /* aggregate outside grouping: evaluate as single-row group */
        SqRow *one = ctx->row; SqRow **arr = one ? &one : NULL;
        SqEval sub = *ctx; sub.grows = arr; sub.ngrows = one ? 1 : 0;
        return sq_eval_agg(&sub, e, out);
    }
    SqFunc *uf = sq_find_func(ctx->db, fn);
    if (uf && !uf->aggregate) {
        Value *jsargs = e->nargs ? (Value *)xmalloc(sizeof(Value) * (size_t)e->nargs) : NULL;
        int nj = 0, ok = 1;
        for (int i = 0; i < e->nargs; i++) {
            SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { ok = 0; break; }
            if (!sq_val_to_js(vm, &v, 0, &jsargs[nj])) { sqval_free(&v); ok = 0; break; }
            nj++; sqval_free(&v);
        }
        if (!ok) { free(jsargs); return 0; }
        Value rv = call_value(vm, uf->fn, v_undef(), nj, jsargs);
        free(jsargs);
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
        ok = sq_js_to_val(vm, rv, 0, 0, out);
        return ok;
    }
    if (uf && uf->aggregate && ctx->grows) {
        Value acc = v_undef();
        if (value_is_callable_value(uf->start)) {
            acc = call_value(vm, uf->start, v_undef(), 0, NULL);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
        } else if (uf->start.t != V_UNDEF) {
            acc = uf->start;
        }
        for (int i = 0; i < ctx->ngrows; i++) {
            if (e->filter) {
                SqVal fv; if (!sq_eval_row(ctx, ctx->grows[i], e->filter, &fv)) return 0;
                int tf = sqval_truth(&fv); sqval_free(&fv); if (!tf) continue;
            }
            Value *jsargs = e->nargs ? (Value *)xmalloc(sizeof(Value) * (size_t)e->nargs) : NULL;
            int nj = 0, ok = 1;
            for (int j = 0; j < e->nargs; j++) {
                SqVal v; if (!sq_eval_row(ctx, ctx->grows[i], e->args[j], &v)) { ok = 0; break; }
                if (!sq_val_to_js(vm, &v, 0, &jsargs[nj])) { sqval_free(&v); ok = 0; break; }
                nj++; sqval_free(&v);
            }
            if (!ok) { free(jsargs); return 0; }
            Value *stepargs = (Value *)xmalloc(sizeof(Value) * (size_t)(nj + 1));
            stepargs[0] = acc;
            for (int j = 0; j < nj; j++) stepargs[j + 1] = jsargs[j];
            Value rv = call_value(vm, uf->fn, v_undef(), nj + 1, stepargs);
            free(stepargs); free(jsargs);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
            if (rv.t != V_UNDEF) acc = rv;
        }
        Value res = acc;
        if (uf->result.t != V_UNDEF) {
            res = call_value(vm, uf->result, v_undef(), 1, &acc);
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); return 0; }
        }
        return sq_js_to_val(vm, res, 0, 0, out);
    }
    int br = sq_eval_func_builtin(ctx, e, out);
    if (br >= 0) return br;
    char msg[200]; snprintf(msg, sizeof(msg), "no such function: %s", fn);
    return sq_eval_error(vm, msg);
}

/* ---------- FTS5-style virtual table support (dynamic token scan) ---------- */
static int sq_fts_isword(unsigned char c) { return isalnum(c) || c >= 0x80; }
/* unicode61-style tokenizer: token characters are Unicode letters/numbers/private-use;
 * case folding uses the Unicode simple case fold table and Latin diacritics are stripped. */
static int sq_fts_cp_has_prop(unsigned cp, const char *prop) {
    const RxURange *rs = NULL; int rn = 0;
    if (!rx_unicode_lookup(NULL, prop, &rs, &rn)) return 0;
    int lo = 0, hi = rn;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (rs[mid].hi < cp) lo = mid + 1;
        else hi = mid;
    }
    return lo < rn && rs[lo].lo <= cp && cp <= rs[lo].hi;
}
static int sq_fts_cp_isword(unsigned cp) {
    if (cp < 0x80u) return isalnum((int)cp) != 0;
    if (cp >= 0x110000u) return 0;
    static const char *cats[9] = {"Lu","Ll","Lt","Lm","Lo","Nd","Nl","No","Co"};
    for (int i = 0; i < 9; i++) if (sq_fts_cp_has_prop(cp, cats[i])) return 1;
    return 0;
}
static int sq_fts_cp_cat_enabled(unsigned cp) {
    for (int i = 0; i < SQ_FTS_CAT_COUNT; i++) {
        if ((g_sq_fts_cat_mask & (1u << i)) && sq_fts_cp_has_prop(cp, sq_fts_cat_names[i])) return 1;
    }
    return 0;
}
static int sq_fts_cp_isword_cfg(unsigned cp) {
    for (int i = 0; i < g_sq_fts_nseps; i++) if (g_sq_fts_seps[i] == cp) return 0;
    for (int i = 0; i < g_sq_fts_ntchars; i++) if (g_sq_fts_tchars[i] == cp) return 1;
    if (g_sq_fts_ascii) return cp >= 0x80u ? 1 : (isalnum((int)cp) != 0);
    if (g_sq_fts_has_cats) return sq_fts_cp_cat_enabled(cp);
    return sq_fts_cp_isword(cp);
}
static unsigned sq_fts_fold_cp(unsigned cp) {
    cp = rx_simple_fold(cp);
    if (cp < 0x80u || g_sq_fts_rd <= 0) return cp;
    /* unicode61 remove_diacritics: strip combining accents from Latin letters. */
    if (!((cp >= 0xC0u && cp <= 0x2FFu) || (cp >= 0x1E00u && cp <= 0x1EFFu))) return cp;
    for (int depth = 0; depth < 4; depth++) {
        const NormDecompEntry *e = norm_decomp_lookup(norm_canon_tbl, sizeof(norm_canon_tbl)/sizeof(norm_canon_tbl[0]), cp);
        if (!e || !e->len) break;
        unsigned base = norm_canon_pool[e->off];
        if (base == cp || !sq_fts_cp_isword(base)) break;
        cp = base;
    }
    return cp;
}
static void sq_fts_append_cp(char *buf, int *len, int maxb, unsigned cp) {
    unsigned char tmp[4]; int n = 0;
    if (cp <= 0x7Fu) tmp[n++] = (unsigned char)cp;
    else if (cp <= 0x7FFu) { tmp[n++] = (unsigned char)(0xC0 | (cp >> 6)); tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F)); }
    else if (cp <= 0xFFFFu) { tmp[n++] = (unsigned char)(0xE0 | (cp >> 12)); tmp[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F)); tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F)); }
    else { tmp[n++] = (unsigned char)(0xF0 | (cp >> 18)); tmp[n++] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F)); tmp[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F)); tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F)); }
    if (*len + n > maxb) return;
    memcpy(buf + *len, tmp, (size_t)n);
    *len += n;
}
/* Porter (1980) stemmer applied after unicode61 folding when tokenize='porter ...' is configured. */
static int sq_porter_iscons(const char *w, int i) {
    char c = w[i];
    if (c=='a'||c=='e'||c=='i'||c=='o'||c=='u') return 0;
    if (c=='y') return i == 0 ? 1 : !sq_porter_iscons(w, i - 1);
    return 1;
}
static int sq_porter_m(const char *w, int len) {
    int n = 0, i = 0;
    while (i < len && sq_porter_iscons(w, i)) i++;
    while (i < len) {
        while (i < len && !sq_porter_iscons(w, i)) i++;
        if (i >= len) break;
        n++;
        while (i < len && sq_porter_iscons(w, i)) i++;
    }
    return n;
}
static int sq_porter_vowel_in_stem(const char *w, int len) {
    for (int i = 0; i < len; i++) if (!sq_porter_iscons(w, i)) return 1;
    return 0;
}
static int sq_porter_doublec(const char *w, int len) {
    if (len < 2) return 0;
    if (w[len-1] != w[len-2]) return 0;
    return sq_porter_iscons(w, len - 1);
}
static int sq_porter_cvc(const char *w, int len) {
    if (len < 3) return 0;
    int i = len - 1;
    if (!sq_porter_iscons(w, i) || sq_porter_iscons(w, i-1) || !sq_porter_iscons(w, i-2)) return 0;
    char c = w[i];
    return !(c=='w'||c=='x'||c=='y');
}
static int sq_porter_ends(const char *w, int len, const char *suf, int sl) {
    return len >= sl && memcmp(w + len - sl, suf, (size_t)sl) == 0;
}
static int sq_porter_apply_step2(char *w, int len) {
    if (len < 2) return len;
    int r = 0;
    struct { const char *a, *b; int *r; } dummy; (void)dummy;
    static const struct { const char *suf, *rep; } map[] = {
        {"ational","ate"},{"tional","tion"},{"enci","ence"},{"anci","ance"},{"izer","ize"},
        {"bli","ble"},{"alli","al"},{"entli","ent"},{"eli","e"},{"ousli","ous"},
        {"ization","ize"},{"ation","ate"},{"ator","ate"},{"alism","al"},{"iveness","ive"},
        {"fulness","ful"},{"ousness","ous"},{"aliti","al"},{"iviti","ive"},{"biliti","ble"},{"logi","log"}
    };
    for (int i = 0; i < (int)(sizeof(map)/sizeof(map[0])); i++) {
        int sl = (int)strlen(map[i].suf);
        if (sq_porter_ends(w, len, map[i].suf, sl)) {
            int m = sq_porter_m(w, len - sl);
            r = len - sl;
            if (m > 0) {
                int rl = (int)strlen(map[i].rep);
                memcpy(w + r, map[i].rep, (size_t)rl);
                r += rl;
                return r;
            }
            return len;
        }
    }
    return len;
}
static int sq_porter_stem(char *w) {
    for (char *q = w; *q; q++) if (*q < 'a' || *q > 'z') return (int)strlen(w);
    int len = (int)strlen(w);
    if (len <= 2) return len;
    /* step 1ab */
    if (sq_porter_ends(w, len, "sses", 4)) len -= 2;
    else if (sq_porter_ends(w, len, "ies", 3)) len -= 2;
    else if (sq_porter_ends(w, len, "ss", 2)) {}
    else if (sq_porter_ends(w, len, "s", 1) && !sq_porter_ends(w, len, "us", 2)) len -= 1;
    int stripped = 0;
    if (sq_porter_ends(w, len, "eed", 3)) {
        if (sq_porter_m(w, len - 3) > 0) len -= 1;
    } else if (sq_porter_ends(w, len, "ed", 2) && sq_porter_vowel_in_stem(w, len - 2)) {
        len -= 2; stripped = 1;
    } else if (sq_porter_ends(w, len, "ing", 3) && sq_porter_vowel_in_stem(w, len - 3)) {
        len -= 3; stripped = 1;
    }
    w[len] = 0;
    if (stripped) {
        if (sq_porter_ends(w, len, "at", 2) || sq_porter_ends(w, len, "bl", 2) || sq_porter_ends(w, len, "iz", 2)) {
            if (len < 62) { w[len++] = 'e'; w[len] = 0; }
        } else if (sq_porter_doublec(w, len)) {
            char c = w[len-1];
            if (c != 'l' && c != 's' && c != 'z') { len--; w[len] = 0; }
        } else if (sq_porter_m(w, len) == 1 && sq_porter_cvc(w, len)) {
            if (len < 62) { w[len++] = 'e'; w[len] = 0; }
        }
    }
    /* step 1c */
    if (len > 1 && w[len-1] == 'y' && sq_porter_vowel_in_stem(w, len - 1)) w[len-1] = 'i';
    /* step 2 */
    if (len > 2) len = sq_porter_apply_step2(w, len);
    w[len] = 0;
    /* step 3 */
    static const struct { const char *suf, *rep; } m3[] = {
        {"icate","ic"},{"ative",""},{"alize","al"},{"iciti","ic"},{"ical","ic"},{"ful",""},{"ness",""}
    };
    for (int i = 0; i < (int)(sizeof(m3)/sizeof(m3[0])); i++) {
        int sl = (int)strlen(m3[i].suf);
        if (sq_porter_ends(w, len, m3[i].suf, sl)) {
            if (sq_porter_m(w, len - sl) > 0) {
                int rl = (int)strlen(m3[i].rep);
                memcpy(w + len - sl, m3[i].rep, (size_t)rl);
                len = len - sl + rl;
                w[len] = 0;
            }
            break;
        }
    }
    /* step 4 */
    static const char *m4[] = {"al","ance","ence","er","ic","able","ible","ant","ement","ment","ent","ou","ism","ate","iti","ous","ive","ize"};
    for (int i = 0; i < (int)(sizeof(m4)/sizeof(m4[0])); i++) {
        int sl = (int)strlen(m4[i]);
        if (sq_porter_ends(w, len, m4[i], sl)) {
            if (sq_porter_m(w, len - sl) > 1) { len -= sl; w[len] = 0; }
            break;
        }
    }
    if (sq_porter_ends(w, len, "ion", 3)) {
        if (sq_porter_m(w, len - 3) > 1 && len >= 4 && (w[len-4] == 's' || w[len-4] == 't')) { len -= 3; w[len] = 0; }
    }
    /* step 5a */
    if (len > 1 && w[len-1] == 'e') {
        int m = sq_porter_m(w, len - 1);
        if (m > 1 || (m == 1 && !sq_porter_cvc(w, len - 1))) { len--; w[len] = 0; }
    }
    /* step 5b */
    if (len > 1 && w[len-1] == 'l' && sq_porter_doublec(w, len) && sq_porter_m(w, len) > 1) { len--; w[len] = 0; }
    return len;
}

/* trigram tokenizer: every window of 3 Unicode codepoints (including spaces and
 * punctuation) is a token. Defaults: case-insensitive, diacritics preserved;
 * options case_sensitive <0|1> and remove_diacritics <0|1|2>. */
static unsigned sq_fts_tri_fold(unsigned cp, int cs, int rd) {
    if (!cs) cp = rx_simple_fold(cp);
    if (rd <= 0 || cp < 0x80u) return cp;
    if (!((cp >= 0xC0u && cp <= 0x2FFu) || (cp >= 0x1E00u && cp <= 0x1EFFu))) return cp;
    for (int depth = 0; depth < 4; depth++) {
        const NormDecompEntry *e = norm_decomp_lookup(norm_canon_tbl, sizeof(norm_canon_tbl)/sizeof(norm_canon_tbl[0]), cp);
        if (!e || !e->len) break;
        unsigned base = norm_canon_pool[e->off];
        if (base == cp || !sq_fts_cp_isword(base)) break;
        cp = base;
    }
    return cp;
}
static int sq_fts_trigram_tokenize(const char *str, char out[][64], int *starts, int *ends, int maxw) {
    int n = 0;
    const char *p = str ? str : "";
    size_t len = strlen(p);
    if (!maxw) return 0;
    unsigned *cps = (unsigned *)xmalloc(sizeof(unsigned) * (len + 1));
    size_t *bos = (size_t *)xmalloc(sizeof(size_t) * (len + 1));
    size_t *beo = (size_t *)xmalloc(sizeof(size_t) * (len + 1));
    int cnt = 0;
    size_t i = 0;
    while (i < len) {
        unsigned cp = 0; size_t used = 1;
        int ok = string_decode_wtf8((const unsigned char *)p + i, len - i, &cp, &used);
        if (!ok) { used = 1; cp = 0xFFFDu; }
        if (g_sq_fts_trigram_rd > 0 && cp >= 0x80u && (sq_fts_cp_has_prop(cp, "Mn") || sq_fts_cp_has_prop(cp, "Mc") || sq_fts_cp_has_prop(cp, "Me"))) {
            if (cnt > 0) beo[cnt - 1] = i + used;
            i += used; continue;
        }
        cps[cnt] = cp; bos[cnt] = i; beo[cnt] = i + used; cnt++;
        i += used;
    }
    for (int ci = 0; ci + 3 <= cnt && n < maxw; ci++) {
        char tok[64]; int tl = 0;
        for (int k = 0; k < 3; k++) {
            unsigned f = sq_fts_tri_fold(cps[ci + k], g_sq_fts_trigram_cs, g_sq_fts_trigram_rd);
            sq_fts_append_cp(tok, &tl, 63, f);
        }
        tok[tl] = 0;
        if (tl > 0) {
            memcpy(out[n], tok, (size_t)tl + 1);
            if (starts) starts[n] = (int)bos[ci];
            if (ends) ends[n] = (int)beo[ci + 2];
            n++;
        }
    }
    free(cps); free(bos); free(beo);
    return n;
}
static int sq_fts_ascii_tokenize(const char *str, char out[][64], int *starts, int *ends, int maxw) {
    int n = 0;
    const char *p = str ? str : "";
    size_t len = strlen(p);
    int in_tok = 0, tl = 0, tstart = 0, tend = 0;
    char tok[256];
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)p[i];
        int is_sep = 0, is_tc = 0;
        for (int k = 0; k < g_sq_fts_nseps; k++) if (g_sq_fts_seps[k] == c) is_sep = 1;
        for (int k = 0; k < g_sq_fts_ntchars; k++) if (g_sq_fts_tchars[k] == c) is_tc = 1;
        int word = (c >= 0x80u || isalnum((int)c)) != 0;
        if (is_sep) word = 0; else if (is_tc) word = 1;
        if (word) {
            if (!in_tok) { in_tok = 1; tl = 0; tstart = (int)i; }
            if (tl < 63) tok[tl++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
            tend = (int)(i + 1);
        } else if (in_tok) {
            tok[tl] = 0;
            if (tl > 0 && n < maxw) {
                if (g_sq_fts_porter) tl = sq_porter_stem(tok);
                memcpy(out[n], tok, (size_t)tl + 1);
                if (starts) starts[n] = tstart;
                if (ends) ends[n] = tend;
                n++;
            }
            in_tok = 0; tl = 0;
        }
    }
    if (in_tok) {
        tok[tl] = 0;
        if (tl > 0 && n < maxw) {
            if (g_sq_fts_porter) tl = sq_porter_stem(tok);
            memcpy(out[n], tok, (size_t)tl + 1);
            if (starts) starts[n] = tstart;
            if (ends) ends[n] = tend;
            n++;
        }
    }
    return n;
}
static int sq_fts_tokenize(const char *str, char out[][64], int *starts, int *ends, int maxw) {
    if (g_sq_fts_trigram) return sq_fts_trigram_tokenize(str, out, starts, ends, maxw);
    if (g_sq_fts_ascii) return sq_fts_ascii_tokenize(str, out, starts, ends, maxw);
    int n = 0;
    const char *p = str ? str : "";
    size_t len = strlen(p), i = 0;
    int in_tok = 0, tl = 0, tstart = 0, tend = 0;
    char tok[256];
    while (i < len) {
        unsigned cp = 0; size_t used = 1;
        int ok = string_decode_wtf8((const unsigned char *)p + i, len - i, &cp, &used);
        if (!ok) { used = 1; cp = 0xFFFDu; }
        int is_sep = 0;
        if (ok) for (int k = 0; k < g_sq_fts_nseps; k++) if (g_sq_fts_seps[k] == cp) { is_sep = 1; break; }
        int is_mark = ok && cp >= 0x80u && (sq_fts_cp_has_prop(cp, "Mn") || sq_fts_cp_has_prop(cp, "Mc") || sq_fts_cp_has_prop(cp, "Me"));
        if (ok && is_mark && in_tok && !is_sep) {
            /* combining marks attach to the preceding token: kept verbatim with
             * remove_diacritics=0, dropped (but spanned) with remove_diacritics>=1. */
            if (g_sq_fts_rd == 0) sq_fts_append_cp(tok, &tl, 63, cp);
            tend = (int)(i + used);
        } else if (ok && sq_fts_cp_isword_cfg(cp) && !(is_mark && g_sq_fts_rd > 0)) {
            unsigned f = sq_fts_fold_cp(cp);
            if (!in_tok) { in_tok = 1; tl = 0; tstart = (int)i; }
            sq_fts_append_cp(tok, &tl, 63, f);
            tend = (int)(i + used);
        } else {
            if (in_tok) {
                tok[tl] = 0;
                if (tl > 0 && n < maxw) {
                    if (g_sq_fts_porter) tl = sq_porter_stem(tok);
                    memcpy(out[n], tok, (size_t)tl + 1);
                    if (starts) starts[n] = tstart;
                    if (ends) ends[n] = tend;
                    n++;
                }
                in_tok = 0; tl = 0;
            }
        }
        i += used;
    }
    if (in_tok) {
        tok[tl] = 0;
        if (tl > 0 && n < maxw) {
            if (g_sq_fts_porter) tl = sq_porter_stem(tok);
            memcpy(out[n], tok, (size_t)tl + 1);
            if (starts) starts[n] = tstart;
            if (ends) ends[n] = tend;
            n++;
        }
    }
    return n;
}
static int sq_fts_split(const char *str, char out[][64], int maxw) {
    return sq_fts_tokenize(str, out, NULL, NULL, maxw);
}
static int sq_fts_row_tokens(const SqVal *v, char out[][64], int maxw) {
    if (!v || v->t != SQ_TEXT) return 0;
    return sq_fts_split(v->s ? v->s : "", out, maxw);
}
/* ---------- fts5vocab virtual table support ---------- */
typedef struct { char term[64]; char col[64]; long long doc; int cnt; long long off; } SqVocEnt;
static int g_sq_vocab_sort_mode = 0;
static int sq_vocab_cmp(const void *pa, const void *pb) {
    const SqVocEnt *a = (const SqVocEnt *)pa, *b = (const SqVocEnt *)pb;
    int c = strcmp(a->term, b->term); if (c) return c;
    if (g_sq_vocab_sort_mode == 1) {
        c = strcmp(a->col, b->col); if (c) return c;
        return a->doc < b->doc ? -1 : (a->doc > b->doc ? 1 : 0);
    }
    if (g_sq_vocab_sort_mode == 2) {
        if (a->doc != b->doc) return a->doc < b->doc ? -1 : 1;
        c = strcmp(a->col, b->col); if (c) return c;
        return a->off < b->off ? -1 : (a->off > b->off ? 1 : 0);
    }
    return a->doc < b->doc ? -1 : (a->doc > b->doc ? 1 : 0);
}
static int sq_vocab_scan(const char *str, char out[][64], int *offs, int maxw) {
    int n = sq_fts_tokenize(str, out, NULL, NULL, maxw);
    for (int i = 0; i < n; i++) if (offs) offs[i] = i;
    return n;
}
static int sq_vocab_refresh(SqDb *db, SqTable *t, VM *vm) {
    if (!db || !t || !t->vocab) return 1;
    sq_fts_set_tokenizer(NULL);
    for (int i = 0; i < t->nrow; i++) {
        SqRow *r = t->rows[i];
        if (!r) continue;
        for (int c = 0; c < t->ncol; c++) sqval_free(&r->vals[c]);
        free(r->vals); free(r->jrowids); free(r);
    }
    t->nrow = 0;
    SqTable *ft = sq_find_table(db, t->vocab_target);
    if (!ft || !ft->fts) {
        char em[240]; snprintf(em, sizeof(em), "no such fts5 table: main.%s", t->vocab_target ? t->vocab_target : "");
        if (vm) sq_throw_sql(vm, em);
        return 0;
    }
    sq_fts_set_tokenizer(ft);
    int mode = !strcasecmp(t->vocab_mode, "col") ? 1 : (!strcasecmp(t->vocab_mode, "instance") ? 2 : 0);
    SqVocEnt *ents = NULL; int ne = 0, ecap = 0;
    char toks[1024][64]; int offs[1024];
    for (int ri = 0; ri < ft->nrow; ri++) {
        SqRow *fr = ft->rows[ri];
        if (!fr) continue;
        long long doc = fr->rowid;
        for (int ci = 0; ci < ft->ncol; ci++) {
            if (fr->vals[ci].t != SQ_TEXT) continue;
            int nt = sq_vocab_scan(fr->vals[ci].s ? fr->vals[ci].s : "", toks, offs, 1024);
            for (int k = 0; k < nt; k++) {
                if (ne + 1 > ecap) { ecap = ecap ? ecap * 2 : 32; ents = (SqVocEnt *)xrealloc(ents, sizeof(SqVocEnt) * (size_t)ecap); }
                SqVocEnt *e = &ents[ne++];
                memset(e, 0, sizeof(*e));
                snprintf(e->term, sizeof(e->term), "%s", toks[k]);
                snprintf(e->col, sizeof(e->col), "%s", ft->cols[ci].name ? ft->cols[ci].name : "");
                e->doc = doc; e->off = offs[k]; e->cnt = 1;
            }
        }
    }
    g_sq_vocab_sort_mode = mode;
    if (ne > 1) qsort(ents, (size_t)ne, sizeof(SqVocEnt), sq_vocab_cmp);
    int outn = 0; long long lastdoc = -1;
    for (int i = 0; i < ne; i++) {
        if (mode == 2) { ents[outn++] = ents[i]; continue; }
        int same = outn > 0 && !strcmp(ents[outn - 1].term, ents[i].term) && (mode == 0 || !strcmp(ents[outn - 1].col, ents[i].col));
        if (same) {
            if (ents[i].doc != lastdoc) { ents[outn - 1].doc++; lastdoc = ents[i].doc; }
            ents[outn - 1].cnt++;
        } else {
            long long origdoc = ents[i].doc;
            ents[outn] = ents[i]; ents[outn].doc = 1; ents[outn].cnt = 1; lastdoc = origdoc; outn++;
        }
    }
    for (int i = 0; i < outn; i++) {
        SqVocEnt *e = &ents[i];
        SqRow *r = sq_row_new(t->ncol);
        r->rowid = (long long)i + 1;
        if (mode == 0) {
            sqval_text(&r->vals[0], e->term, -1); sqval_int(&r->vals[1], e->doc); sqval_int(&r->vals[2], e->cnt);
        } else if (mode == 1) {
            sqval_text(&r->vals[0], e->term, -1); sqval_text(&r->vals[1], e->col, -1); sqval_int(&r->vals[2], e->doc); sqval_int(&r->vals[3], e->cnt);
        } else {
            sqval_text(&r->vals[0], e->term, -1); sqval_int(&r->vals[1], e->doc); sqval_text(&r->vals[2], e->col, -1); sqval_int(&r->vals[3], e->off);
        }
        sq_table_append(t, r);
    }
    free(ents);
    return 1;
}
typedef struct { char toks[64][64]; int ntok; int prefix; char col[64]; char colset[256]; } SqFtsPhrase;
static int sq_fts_colset_has(const char *set, const char *name) {
    if (!set || !set[0]) return 1;
    char pat[96]; snprintf(pat, sizeof(pat), "|%s|", name ? name : "");
    return strstr(set, pat) != NULL || strcasestr(set, pat) != NULL;
}
static int sq_fts_phrase_tok_match(const char *tok, const char *pat, int prefix) {
    return prefix ? strncmp(tok, pat, strlen(pat)) == 0 : strcmp(tok, pat) == 0;
}
static int sq_fts_split_phrase_raw(const char *raw, int prefix, const char *col, SqFtsPhrase *out) {
    memset(out, 0, sizeof(*out));
    char tw[512][64];
    int n = sq_fts_split(raw, tw, 512);
    if (n <= 0) return 0;
    if (n > 64) n = 64;
    out->ntok = n;
    out->prefix = prefix;
    if (col) snprintf(out->col, sizeof(out->col), "%s", col);
    for (int i = 0; i < n; i++) snprintf(out->toks[i], 64, "%s", tw[i]);
    return 1;
}
static int sq_fts_is_kw(const char *t) {
    return !strcasecmp(t, "and") || !strcasecmp(t, "or") || !strcasecmp(t, "not") || !strcasecmp(t, "near");
}
/* Scan a complete MATCH query into phrase descriptors for BM25 scoring. */
static int sq_fts_query_phrases(SqFtsPhrase *out, int maxn) {
    const char *p = g_sq_fts_q;
    int n = 0, depth = 0;
    char pending_col[256]; pending_col[0] = 0;
    char scope[16][256]; memset(scope, 0, sizeof(scope));
    while (*p && n < maxn) {
        while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
        if (!*p) break;
        if (*p == '(') {
            if (depth < 15) {
                snprintf(scope[depth + 1], sizeof(scope[0]), "%s", pending_col[0] ? pending_col : scope[depth]);
            }
            depth++;
            pending_col[0] = 0;
            p++;
            continue;
        }
        if (*p == ')') {
            if (depth > 0) depth--;
            pending_col[0] = 0;
            p++;
            continue;
        }
        const char *effcol = pending_col[0] ? pending_col : scope[depth < 16 ? depth : 0];
        if (*p == '"') {
            p++; char raw[1024]; int k = 0;
            while (*p) {
                if (*p == '"') { if (p[1] == '"') { if (k < 1022) raw[k++] = '"'; p += 2; continue; } p++; break; }
                if (k < 1022) raw[k++] = *p;
                p++;
            }
            raw[k] = 0;
            int prefix = 0; if (*p == '*') { prefix = 1; p++; }
            if (sq_fts_split_phrase_raw(raw, prefix, effcol && effcol[0] != '|' ? effcol : NULL, &out[n])) {
                if (effcol && effcol[0] == '|') snprintf(out[n].colset, sizeof(out[n].colset), "%s", effcol);
                n++;
            }
            pending_col[0] = 0;
            continue;
        }
        if (*p == '{') {
            p++;
            char pset[256]; pset[0] = 0;
            while (*p && *p != '}') {
                while (*p && !sq_fts_isword((unsigned char)*p)) p++;
                if (!*p || *p == '}') break;
                const char *cs = p;
                while (*p && sq_fts_isword((unsigned char)*p)) p++;
                int cl = (int)(p - cs); if (cl > 60) cl = 60;
                size_t cur = strlen(pset);
                if (cur + (size_t)cl + 2 < sizeof(pset)) { pset[cur] = '|'; memcpy(pset + cur + 1, cs, (size_t)cl); pset[cur + 1 + cl] = '|'; pset[cur + 2 + cl] = 0; }
            }
            if (*p == '}') p++;
            if (*p == ':') p++;
            snprintf(pending_col, sizeof(pending_col), "%s", pset);
            continue;
        }
        if (*p == '-' || *p == '+' || *p == '^' || *p == '}' || *p == '*') { p++; continue; }
        if (isdigit((unsigned char)*p) && depth > 0) {
            while (isdigit((unsigned char)*p)) p++;
            continue;
        }
        if (*p == ':') { p++; continue; }
        const char *st = p;
        while (*p && sq_fts_isword((unsigned char)*p)) p++;
        if (p == st) { p++; continue; }
        char tok[64]; int tl = (int)(p - st); if (tl > 63) tl = 63;
        char rawtok[68]; memcpy(rawtok, st, (size_t)tl); rawtok[tl] = 0;
        if (!g_sq_fts_trigram) { char tw[4][64]; int tn = sq_fts_split(rawtok, tw, 4); if (tn > 0) snprintf(tok, sizeof(tok), "%s", tw[0]); else tok[0] = 0; }
        else snprintf(tok, sizeof(tok), "%s", rawtok);
        if (*p == ':') { snprintf(pending_col, sizeof(pending_col), "%s", tok); p++; continue; }
        if (sq_fts_is_kw(tok)) continue;
        int prefix = 0; if (*p == '*') { prefix = 1; p++; }
        const char *ec = pending_col[0] ? pending_col : scope[depth < 16 ? depth : 0];
        SqFtsPhrase *ph = &out[n];
        memset(ph, 0, sizeof(*ph));
        if (g_sq_fts_trigram) {
            char tw[64][64]; int tn = sq_fts_split(rawtok, tw, 64);
            if (tn <= 0) continue;
            ph->ntok = tn; ph->prefix = prefix;
            for (int ti = 0; ti < tn; ti++) snprintf(ph->toks[ti], 64, "%s", tw[ti]);
        } else {
            ph->ntok = 1; ph->prefix = prefix; snprintf(ph->toks[0], 64, "%s", tok);
        }
        if (ec && ec[0] == '|') snprintf(ph->colset, sizeof(ph->colset), "%s", ec);
        else if (ec && ec[0]) snprintf(ph->col, sizeof(ph->col), "%s", ec);
        pending_col[0] = 0;
        n++;
    }
    return n;
}
static int sq_fts_phrase_occ(const char *text, const SqFtsPhrase *ph) {
    if (!ph || ph->ntok <= 0) return 0;
    char tt[1024][64];
    int nt = sq_fts_split(text ? text : "", tt, 1024);
    int cnt = 0;
    for (int i = 0; i + ph->ntok <= nt; i++) {
        int ok = 1;
        for (int k = 0; k < ph->ntok && ok; k++) {
            int last = (k == ph->ntok - 1);
            if (!sq_fts_phrase_tok_match(tt[i + k], ph->toks[k], last ? ph->prefix : 0)) ok = 0;
        }
        if (ok) { cnt++; i += ph->ntok - 1; }
    }
    return cnt;
}
static int sq_fts_tok_count(const SqVal *v, int *ntok, const char *term, int prefix, int *occ) {
    char tt[1024][64];
    int nt = v && v->t == SQ_TEXT ? sq_fts_split(v->s ? v->s : "", tt, 1024) : 0;
    if (ntok) *ntok = nt;
    int cnt = 0;
    if (term) {
        for (int i = 0; i < nt; i++) if (sq_fts_phrase_tok_match(tt[i], term, prefix)) cnt++;
    }
    if (occ) *occ = cnt;
    return cnt;
}
typedef struct { const SqTable *t; const SqRow *row; const char *p; } SqFtsCtx;
static int g_sq_fts_near_all = 0;
static unsigned long long g_sq_fts_near_mask = 0;
static int sq_fts_parse_or(SqFtsCtx *c, const char *colonly);
static double sq_fts_bm25_score(const SqTable *ft, const SqRow *fr, const double *weights, int nw) {
    if (!ft || !fr || !g_sq_fts_q[0]) return 0.0;
    sq_fts_set_tokenizer(ft);
    int near_mode = strstr(g_sq_fts_q, "NEAR") || strstr(g_sq_fts_q, "near");
    unsigned long long nmask = 0;
    if (near_mode) {
        g_sq_fts_near_all = 1; g_sq_fts_near_mask = 0;
        SqFtsCtx nctx; nctx.t = ft; nctx.row = fr; nctx.p = g_sq_fts_q;
        sq_fts_parse_or(&nctx, NULL);
        nmask = g_sq_fts_near_mask;
        g_sq_fts_near_all = 0;
    }
    SqFtsPhrase qp[64];
    int nq = sq_fts_query_phrases(qp, 64);
    if (nq <= 0) return 0.0;
    int nrow = 0;
    long long total_tok = 0;
    for (int r = 0; r < ft->nrow; r++) {
        SqRow *row = ft->rows ? ft->rows[r] : NULL;
        if (!row) continue;
        nrow++;
        for (int c = 0; c < ft->ncol && c < 63; c++) {
            if ((ft->fts_unidx >> c) & 1ULL) continue;
            int nt = 0; sq_fts_tok_count(&row->vals[c], &nt, NULL, 0, NULL);
            total_tok += nt;
        }
    }
    if (nrow <= 0) return 0.0;
    double avgdl = (double)total_tok / (double)nrow;
    if (avgdl <= 0.0) avgdl = 1.0;
    long long dl_i = 0;
    for (int c = 0; c < ft->ncol && c < 63; c++) {
        if ((ft->fts_unidx >> c) & 1ULL) continue;
        int nt = 0; sq_fts_tok_count(&fr->vals[c], &nt, NULL, 0, NULL);
        dl_i += nt;
    }
    double dl = (double)dl_i;
    const double k1 = 1.2, b = 0.75;
    double norm = k1 * (1.0 - b + b * dl / avgdl);
    double score = 0.0;
    for (int qi = 0; qi < nq; qi++) {
        const SqFtsPhrase *ph = &qp[qi];
        int allowed[64]; double wt[64]; int na = 0;
        for (int c = 0; c < ft->ncol && c < 63 && na < 64; c++) {
            if ((ft->fts_unidx >> c) & 1ULL) continue;
            if (ph->col[0] && (!ft->cols[c].name || strcasecmp(ft->cols[c].name, ph->col))) continue;
            if (ph->colset[0] && !sq_fts_colset_has(ph->colset, ft->cols[c].name)) continue;
            double w = 1.0;
            if (c < nw) w = weights[c];
            if (w == 0.0) continue;
            allowed[na] = c;
            wt[na] = w;
            na++;
        }
        if (na <= 0) continue;
        int nhit = 0;
        for (int r = 0; r < ft->nrow; r++) {
            SqRow *row = ft->rows ? ft->rows[r] : NULL;
            if (!row) continue;
            int hit = 0;
            for (int ai = 0; ai < na && !hit; ai++) {
                int c = allowed[ai];
                if (row->vals[c].t == SQ_TEXT && sq_fts_phrase_occ(row->vals[c].s ? row->vals[c].s : "", ph) > 0) hit = 1;
            }
            if (hit) nhit++;
        }
        double tf = 0.0;
        for (int ai = 0; ai < na; ai++) {
            int c = allowed[ai];
            if (near_mode && !((nmask >> c) & 1ULL)) continue;
            if (fr->vals[c].t != SQ_TEXT) continue;
            int occ = sq_fts_phrase_occ(fr->vals[c].s ? fr->vals[c].s : "", ph);
            if (occ > 0) tf += (double)occ * wt[ai];
        }
        if (tf == 0.0) continue;
        double idf = log(((double)nrow - (double)nhit + 0.5) / ((double)nhit + 0.5));
        if (idf <= 0.0) idf = 1e-6;
        if (tf < 0.0) { double a = -tf; score += idf * ((a * (k1 + 1.0)) / (a + norm)); }
        else score -= idf * ((tf * (k1 + 1.0)) / (tf + norm));
    }
    return score;
}
static int sq_fts_hit_text(const char *text, const char *term, int prefix) {
    char tt[512][64], tw[64][64];
    int nt = sq_fts_split(text, tt, 512), nq = sq_fts_split(term, tw, 64);
    if (nq <= 0) return 0;
    for (int i = 0; i + nq <= nt; i++) {
        int ok = 1;
        for (int k = 0; k < nq && ok; k++) {
            if (k == nq - 1 && prefix) { if (strncmp(tt[i + k], tw[k], strlen(tw[k])) != 0) ok = 0; }
            else if (strcmp(tt[i + k], tw[k]) != 0) ok = 0;
        }
        if (ok) return 1;
    }
    return 0;
}
static void sq_fts_skipws(SqFtsCtx *c) { while (*c->p && isspace((unsigned char)*c->p)) c->p++; }
static int sq_fts_peek_kw(SqFtsCtx *c, const char *kw) {
    sq_fts_skipws(c); size_t n = strlen(kw);
    if (strncasecmp(c->p, kw, n) != 0) return 0;
    unsigned char nx = (unsigned char)c->p[n];
    return !sq_fts_isword(nx);
}
static int sq_fts_consume_kw(SqFtsCtx *c, const char *kw) {
    if (!sq_fts_peek_kw(c, kw)) return 0;
    c->p += strlen(kw); return 1;
}
static const char *sq_fts_ident_end(const char *p) { while (*p && (sq_fts_isword((unsigned char)*p))) p++; return p; }
static int sq_fts_term_match(SqFtsCtx *c, const char *term, int prefix, const char *colonly) {
    if (!c->row) return 0;
    { char tw0[64][64]; int tn0 = sq_fts_split(term, tw0, 64); if (tn0 <= 0) return g_sq_fts_trigram ? -1 : 0; }
    for (int i = 0; i < c->t->ncol; i++) {
        if (i < 63 && ((c->t->fts_unidx >> i) & 1ULL)) continue;
        if (colonly && (!c->t->cols[i].name || strcasecmp(c->t->cols[i].name, colonly))) continue;
        if (!colonly && i < 63 && ((c->t->fts_unidx >> i) & 1ULL)) continue;
        const SqVal *v = &c->row->vals[i];
        if (v->t != SQ_TEXT) continue;
        if (sq_fts_hit_text(v->s ? v->s : "", term, prefix)) return 1;
    }
    return 0;
}
static int sq_fts_phrase_positions(const char *text, const SqFtsPhrase *ph, int *starts, int *ends, int max) {
    if (!ph || ph->ntok <= 0) return 0;
    char tt[1024][64];
    int nt = sq_fts_split(text ? text : "", tt, 1024);
    int n = 0;
    for (int i = 0; i + ph->ntok <= nt && n < max; i++) {
        int ok = 1;
        for (int k = 0; k < ph->ntok && ok; k++) {
            int last = (k == ph->ntok - 1);
            if (!sq_fts_phrase_tok_match(tt[i + k], ph->toks[k], last ? ph->prefix : 0)) ok = 0;
        }
        if (ok) { starts[n] = i; ends[n] = i + ph->ntok - 1; n++; }
    }
    return n;
}
typedef struct {
    int nph;
    int nocc[16];
    int st[16][32];
    int en[16][32];
    int near_n;
} SqFtsNearCtx;
static int sq_fts_near_rec(SqFtsNearCtx *nc, int idx, int max_start, int min_end, int have) {
    if (idx == nc->nph) {
        if (!have) return 0;
        return (max_start - min_end - 1) <= nc->near_n;
    }
    if (nc->nocc[idx] <= 0) return 0;
    for (int i = 0; i < nc->nocc[idx]; i++) {
        int ns = have && nc->st[idx][i] > max_start ? nc->st[idx][i] : max_start;
        int ne = have && nc->en[idx][i] < min_end ? nc->en[idx][i] : min_end;
        if (!have) { ns = nc->st[idx][i]; ne = nc->en[idx][i]; }
        if (have && ns - ne - 1 > nc->near_n) continue;
        if (sq_fts_near_rec(nc, idx + 1, ns, ne, 1)) return 1;
    }
    return 0;
}
static int sq_fts_near_eval(SqFtsCtx *c, const char *colonly) {
    const char *save = c->p;
    sq_fts_skipws(c);
    if (!sq_fts_consume_kw(c, "NEAR")) { c->p = save; return 0; }
    sq_fts_skipws(c);
    if (*c->p != '(') { c->p = save; return 0; }
    c->p++;
    SqFtsPhrase phs[16]; int nph = 0, near_n = 10;
    char pending_col[64]; pending_col[0] = 0;
    for (;;) {
        sq_fts_skipws(c);
        if (!*c->p) break;
        if (*c->p == ')' || *c->p == ',') break;
        if (nph >= 16) return 0;
        int prefix = 0;
        char raw[1024]; int k = 0;
        if (*c->p == '"') {
            c->p++;
            while (*c->p) {
                if (*c->p == '"') { if (c->p[1] == '"') { if (k < 1022) raw[k++] = '"'; c->p += 2; continue; } c->p++; break; }
                if (k < 1022) raw[k++] = *c->p;
                c->p++;
            }
            raw[k] = 0;
            if (*c->p == '*') { prefix = 1; c->p++; }
            if (sq_fts_split_phrase_raw(raw, prefix, pending_col, &phs[nph])) nph++;
            pending_col[0] = 0;
            continue;
        }
        if (*c->p == '-' || *c->p == '+' || *c->p == '^') { c->p++; continue; }
        if (!sq_fts_isword((unsigned char)*c->p) && *c->p != '*') { c->p++; continue; }
        const char *st = c->p;
        while (*c->p && sq_fts_isword((unsigned char)*c->p)) c->p++;
        char tok[64]; int tl = (int)(c->p - st); if (tl > 63) tl = 63;
        for (int i = 0; i < tl; i++) { unsigned char ch = (unsigned char)st[i]; if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch + 32); tok[i] = (char)ch; }
        tok[tl] = 0;
        if (*c->p == ':') { c->p++; snprintf(pending_col, sizeof(pending_col), "%s", tok); continue; }
        if (!tok[0]) { c->p++; continue; }
        if (*c->p == '*') { prefix = 1; c->p++; }
        SqFtsPhrase *ph = &phs[nph];
        memset(ph, 0, sizeof(*ph));
        ph->ntok = 1; ph->prefix = prefix;
        snprintf(ph->toks[0], 64, "%s", tok);
        snprintf(ph->col, sizeof(ph->col), "%s", pending_col);
        pending_col[0] = 0;
        nph++;
    }
    sq_fts_skipws(c);
    if (*c->p == ',') {
        c->p++; sq_fts_skipws(c);
        if (!isdigit((unsigned char)*c->p)) return 0;
        near_n = 0;
        while (isdigit((unsigned char)*c->p)) { near_n = near_n * 10 + (*c->p - '0'); c->p++; if (near_n > 1000000) near_n = 1000000; }
    }
    sq_fts_skipws(c);
    if (*c->p != ')') return 0;
    c->p++;
    if (nph <= 0 || !c->row) return 0;
    for (int ci = 0; ci < c->t->ncol && ci < 63; ci++) {
        if ((c->t->fts_unidx >> ci) & 1ULL) continue;
        if (colonly && (!c->t->cols[ci].name || strcasecmp(c->t->cols[ci].name, colonly))) continue;
        const SqVal *v = &c->row->vals[ci];
        if (v->t != SQ_TEXT) continue;
        const char *text = v->s ? v->s : "";
        SqFtsNearCtx nc; memset(&nc, 0, sizeof(nc));
        nc.nph = nph; nc.near_n = near_n;
        int any_missing = 0;
        for (int i = 0; i < nph; i++) {
            if (phs[i].col[0] && (!c->t->cols[ci].name || strcasecmp(c->t->cols[ci].name, phs[i].col))) { any_missing = 1; break; }
            nc.nocc[i] = sq_fts_phrase_positions(text, &phs[i], nc.st[i], nc.en[i], 32);
            if (nc.nocc[i] <= 0) { any_missing = 1; break; }
        }
        if (any_missing) continue;
        if (sq_fts_near_rec(&nc, 0, 0, 0, 0)) {
            g_sq_fts_near_mask |= 1ULL << ci;
            if (!g_sq_fts_near_all) return 1;
        }
    }
    if (g_sq_fts_near_all) return g_sq_fts_near_mask != 0;
    return 0;
}
static int sq_fts_parse_or(SqFtsCtx *c, const char *colonly);
static int sq_fts_parse_primary(SqFtsCtx *c, const char *colonly) {
    sq_fts_skipws(c);
    if (*c->p == '(') {
        c->p++; int r = sq_fts_parse_or(c, colonly);
        sq_fts_skipws(c); if (*c->p == ')') c->p++;
        return r;
    }
    if (sq_fts_consume_kw(c, "NOT")) { int v = sq_fts_parse_primary(c, colonly); return v < 0 ? -1 : !v; }
    if (*c->p == '-') { c->p++; int v = sq_fts_parse_primary(c, colonly); return v < 0 ? -1 : !v; }
    if (sq_fts_peek_kw(c, "NEAR")) {
        const char *nq = c->p + 4;
        while (*nq && isspace((unsigned char)*nq)) nq++;
        if (*nq == '(') return sq_fts_near_eval(c, colonly);
    }
    if (!colonly && *c->p == '{') {
        const char *save = c->p;
        c->p++;
        char cols[16][64]; int ncols = 0;
        for (;;) {
            sq_fts_skipws(c);
            if (*c->p == '}') { c->p++; break; }
            if (!sq_fts_isword((unsigned char)*c->p)) break;
            const char *st = c->p;
            while (*c->p && sq_fts_isword((unsigned char)*c->p)) c->p++;
            if (ncols < 16) {
                int len = (int)(c->p - st); if (len > 63) len = 63;
                memcpy(cols[ncols], st, (size_t)len); cols[ncols][len] = 0; ncols++;
            }
        }
        sq_fts_skipws(c);
        if (*c->p == ':') {
            c->p++;
            const char *after = c->p;
            int any = 0, parsed = 0;
            for (int i = 0; i < ncols; i++) {
                int found = 0;
                for (int j = 0; j < c->t->ncol; j++) if (c->t->cols[j].name && !strcasecmp(c->t->cols[j].name, cols[i])) { found = 1; break; }
                if (!found) continue;
                c->p = after;
                int r = sq_fts_parse_primary(c, cols[i]);
                parsed = 1;
                if (r) any = 1;
            }
            if (!parsed) { c->p = save; return 0; }
            return any;
        }
        c->p = save;
    }
    /* optional column filter: ident : expr */
    if (!colonly && (isalpha((unsigned char)*c->p) || *c->p == '_')) {
        const char *q = sq_fts_ident_end(c->p);
        const char *save = c->p;
        if (q > c->p) {
            const char *q2 = q; while (*q2 && isspace((unsigned char)*q2)) q2++;
            if (*q2 == ':') {
                char cn[128]; size_t len = (size_t)(q - c->p); if (len >= sizeof(cn)) len = sizeof(cn) - 1;
                memcpy(cn, c->p, len); cn[len] = 0;
                const char *after = q2 + 1;
                /* {col1 col2} group prefix not supported; plain col */
                c->p = after;
                int found = 0;
                for (int i = 0; i < c->t->ncol; i++) if (c->t->cols[i].name && !strcasecmp(c->t->cols[i].name, cn)) { found = 1; break; }
                if (found) return sq_fts_parse_primary(c, cn);
                /* unknown column: consume expression as false */
                (void)sq_fts_parse_primary(c, cn);
                return 0;
            }
        }
        c->p = save;
    }
    if (*c->p == '"') {
        c->p++; Buf b; buf_init(&b);
        while (*c->p) {
            if (*c->p == '"') {
                if (c->p[1] == '"') { buf_putc(&b, '"'); c->p += 2; continue; }
                c->p++; break;
            }
            buf_putc(&b, *c->p++);
        }
        int prefix = 0; if (*c->p == '*') { prefix = 1; c->p++; }
        buf_putc(&b, 0);
        int r = sq_fts_term_match(c, b.data ? b.data : "", prefix, colonly);
        free(b.data); return r;
    }
    const char *st = c->p;
    while (*c->p && !isspace((unsigned char)*c->p) && *c->p != ')' && *c->p != ',' && *c->p != '(') c->p++;
    if (c->p == st) { if (*c->p) c->p++; return 0; }
    int prefix = 0;
    if (c->p[-1] == '*') { prefix = 1; }
    char term[512]; size_t len = (size_t)(c->p - st); if (len >= sizeof(term)) len = sizeof(term) - 1;
    memcpy(term, st, len); term[len] = 0;
    if (prefix) term[len - 1] = 0;
    if (!strncasecmp(term, "^", 1)) memmove(term, term + 1, strlen(term));
    return sq_fts_term_match(c, term, prefix, colonly);
}
static int sq_fts_parse_and(SqFtsCtx *c, const char *colonly) {
    int res = 1, an = 0;
    for (;;) {
        sq_fts_skipws(c);
        if (!*c->p || *c->p == ')') break;
        if (sq_fts_peek_kw(c, "OR")) break;
        if (sq_fts_consume_kw(c, "AND")) continue;

        int v = sq_fts_parse_primary(c, colonly);
        if (v < 0) continue; /* trigram tokenizer: query terms shorter than 3 chars are ignored */
        an = 1;
        res = res && v;
        if (!res) {
            /* still consume rest of this AND-term to keep pointer consistent */
            while (*c->p) {
                sq_fts_skipws(c);
                if (*c->p == ')' || sq_fts_peek_kw(c, "OR")) break;
                sq_fts_parse_primary(c, colonly);
            }
            break;
        }
    }
    return an ? res : -1;
}
static int sq_fts_parse_or(SqFtsCtx *c, const char *colonly) {
    int any = sq_fts_parse_and(c, colonly);
    for (;;) {
        sq_fts_skipws(c);
        if (!sq_fts_consume_kw(c, "OR")) break;
        int v = sq_fts_parse_and(c, colonly);
        if (v < 0) continue;
        if (any < 0) any = v;
        else any = any || v;
    }
    return any;
}
static int sq_fts_row_match(const SqTable *t, const SqRow *row, const char *q, const char *col) {
    if (!t || !row || !q) return 0;
    sq_fts_set_tokenizer(t);
    SqFtsCtx c; c.t = t; c.row = row; c.p = q;
    int r = sq_fts_parse_or(&c, col);
    sq_fts_skipws(&c);
    if (r < 0) r = 0;
    if (col) {
        /* column filter restored? top-level column is scoped */
    }
    return r;
}

static void sq_fts_tri_add_run(const char *s, int len, char qw[][64], int *nq, int maxq) {
    if (len <= 0 || *nq >= maxq) return;
    char tmp[1024]; if (len > 1023) len = 1023;
    memcpy(tmp, s, (size_t)len); tmp[len] = 0;
    char tw[256][64];
    int cap = maxq - *nq; if (cap > 256) cap = 256;
    int n = sq_fts_tokenize(tmp, tw, NULL, NULL, cap);
    for (int i = 0; i < n; i++) {
        size_t l = strlen(tw[i]); if (l > 63) l = 63;
        memcpy(qw[*nq], tw[i], l); qw[*nq][l] = 0; (*nq)++;
    }
}
static int sq_fts_tri_kw(const char *s, int len) {
    return (len == 2 && !strncasecmp(s, "OR", 2)) || (len == 3 && !strncasecmp(s, "AND", 3)) ||
           (len == 3 && !strncasecmp(s, "NOT", 3)) || (len == 4 && !strncasecmp(s, "NEAR", 4));
}
static int sq_fts_tri_collect_query(char qw[][64], int maxq) {
    int nq = 0; const char *p = g_sq_fts_q;
    while (*p && nq < maxq) {
        while (*p && (isspace((unsigned char)*p) || strchr("(),:*", *p))) p++;
        if (!*p) break;
        if (*p == '"') {
            p++; char buf[1024]; int bl = 0;
            while (*p) {
                if (*p == '"') { if (p[1] == '"') { if (bl < 1022) buf[bl++] = '"'; p += 2; continue; } p++; break; }
                if (bl < 1022) buf[bl++] = *p;
                p++;
            }
            sq_fts_tri_add_run(buf, bl, qw, &nq, maxq);
            continue;
        }
        const char *st = p;
        while (*p && !isspace((unsigned char)*p) && !strchr("(),:*\"", *p)) p++;
        int len = (int)(p - st);
        while (len > 0 && (st[0] == '-' || st[0] == '+' || st[0] == '^')) { st++; len--; }
        if (len > 0 && st[len - 1] == '*') len--;
        if (len > 0 && !sq_fts_tri_kw(st, len)) sq_fts_tri_add_run(st, len, qw, &nq, maxq);
    }
    return nq;
}
static void sq_fts_tri_highlight(Buf *b, const char *text, const char *open, const char *close, int snippet_mode) {
    char qw[256][64]; int nq = sq_fts_tri_collect_query(qw, 256);
    char tw[2048][64]; int ts[2048], te[2048];
    int nt = sq_fts_tokenize(text, tw, ts, te, 2048);
    int ms[2048], me[2048], ns = 0;
    for (int t = 0; t < nt; t++) {
        int hit = 0;
        for (int k = 0; k < nq; k++) if (!strcmp(tw[t], qw[k])) { hit = 1; break; }
        if (!hit) continue;
        if (ns > 0 && ts[t] <= me[ns - 1]) { if (te[t] > me[ns - 1]) me[ns - 1] = te[t]; }
        else { ms[ns] = ts[t]; me[ns] = te[t]; ns++; }
    }
    int n = (int)strlen(text), start = 0, end = n;
    if (snippet_mode) {
        int first = ns > 0 ? ms[0] : 0;
        start = first > 20 ? first - 20 : 0;
        end = start + 80 < n ? start + 80 : n;
    }
    int i = start;
    for (int k = 0; k < ns && i < end; k++) {
        int ss = ms[k] > start ? ms[k] : start;
        int ee = me[k] < end ? me[k] : end;
        if (ee <= ss || ee <= i) continue;
        if (ss < i) ss = i;
        if (ss > i) buf_append_n(b, text + i, (size_t)(ss - i));
        buf_append(b, open ? open : "");
        buf_append_n(b, text + ss, (size_t)(ee - ss));
        buf_append(b, close ? close : "");
        i = ee;
    }
    if (i < end) buf_append_n(b, text + i, (size_t)(end - i));
}
static int sq_hl_range_cmp(const void *a, const void *b) {
    const SqHlRange *x = (const SqHlRange *)a, *y = (const SqHlRange *)b;
    if (x->s != y->s) return x->s < y->s ? -1 : 1;
    if (x->e != y->e) return x->e < y->e ? -1 : 1;
    return 0;
}
static void sq_hl_merge(SqHlRange *rs, int *nrs) {
    if (*nrs <= 1) return;
    qsort(rs, (size_t)*nrs, sizeof(SqHlRange), sq_hl_range_cmp);
    int out = 0;
    for (int i = 0; i < *nrs; i++) {
        if (out > 0 && rs[i].s <= rs[out - 1].e) {
            if (rs[i].e > rs[out - 1].e) rs[out - 1].e = rs[i].e;
        } else rs[out++] = rs[i];
    }
    *nrs = out;
}
static int sq_fts_tok_range_match(char tw[][64], int idx, const SqFtsPhrase *ph) {
    for (int k = 0; k < ph->ntok; k++) {
        int last = (k == ph->ntok - 1);
        if (last && ph->prefix) { if (strncmp(tw[idx + k], ph->toks[k], strlen(ph->toks[k])) != 0) return 0; }
        else if (strcmp(tw[idx + k], ph->toks[k]) != 0) return 0;
    }
    return 1;
}
static int sq_fts_hl_ranges(const SqTable *ft, int ci, const char *text, SqHlRange *out, int maxr) {
    if (!ft || !text || maxr <= 0) return 0;
    if (g_sq_fts_tab) sq_fts_set_tokenizer(ft);
    char tw[2048][64]; int tst[2048], ten[2048];
    int nt = sq_fts_tokenize(text, tw, tst, ten, 2048);
    if (nt <= 0) return 0;
    const char *cname = (ci >= 0 && ci < ft->ncol && ft->cols[ci].name) ? ft->cols[ci].name : "";
    int nr = 0;
    if (g_sq_fts_trigram) {
        char qw[256][64]; int nq = sq_fts_tri_collect_query(qw, 256);
        for (int t = 0; t < nt && nr < maxr; t++) {
            int hit = -1;
            for (int k = 0; k < nq; k++) if (!strcmp(tw[t], qw[k])) { hit = k; break; }
            if (hit >= 0) { out[nr].s = tst[t]; out[nr].e = ten[t]; out[nr].pid = hit; nr++; }
        }
        sq_hl_merge(out, &nr);
        return nr;
    }
    if (g_sq_fts_col[0] && (!cname[0] || strcasecmp(g_sq_fts_col, cname))) return 0;
    SqFtsPhrase qp[64]; int nq = sq_fts_query_phrases(qp, 64);
    for (int qi = 0; qi < nq && nr < maxr; qi++) {
        const SqFtsPhrase *ph = &qp[qi];
        if (ph->ntok <= 0) continue;
        if (ph->col[0] && (!cname[0] || strcasecmp(ph->col, cname))) continue;
        if (ph->colset[0] && (!cname[0] || !sq_fts_colset_has(ph->colset, cname))) continue;
        for (int i = 0; i + ph->ntok <= nt && nr < maxr; i++) {
            if (!sq_fts_tok_range_match(tw, i, ph)) continue;
            out[nr].s = tst[i]; out[nr].e = ten[i + ph->ntok - 1]; out[nr].pid = qi; nr++;
        }
    }
    sq_hl_merge(out, &nr);
    return nr;
}
static void sq_fts_render_ranges(Buf *b, const char *text, int from, int to, const SqHlRange *rs, int nrs, const char *open, const char *close) {
    if (!text || to < from) return;
    int i = from;
    for (int k = 0; k < nrs && i < to; k++) {
        int ss = rs[k].s > from ? rs[k].s : from;
        int ee = rs[k].e < to ? rs[k].e : to;
        if (ee <= ss || ee <= i) continue;
        if (ss < i) ss = i;
        if (ss > i) buf_append_n(b, text + i, (size_t)(ss - i));
        if (open) buf_append(b, open);
        buf_append_n(b, text + ss, (size_t)(ee - ss));
        if (close) buf_append(b, close);
        i = ee;
    }
    if (i < to) buf_append_n(b, text + i, (size_t)(to - i));
}
static void sq_fts_highlight_column(Buf *b, const SqTable *ft, int ci, const char *text, const char *open, const char *close) {
    if (!text) return;
    SqHlRange rs[256];
    int nr = sq_fts_hl_ranges(ft, ci, text, rs, 256);
    sq_fts_render_ranges(b, text, 0, (int)strlen(text), rs, nr, open, close);
}
static void sq_fts_snippet_column(Buf *b, const SqTable *ft, int ci, const char *text, const char *open, const char *close, const char *ellip, long long max_tok) {
    if (!text || !text[0]) return;
    if (g_sq_fts_tab) sq_fts_set_tokenizer(ft);
    char tw[2048][64]; int ts[2048], te[2048];
    int nt = sq_fts_tokenize(text, tw, ts, te, 2048);
    int tl = (int)strlen(text);
    if (nt <= 0) {
        if (max_tok > 0) buf_append(b, text);
        else if (ellip) buf_append(b, ellip);
        return;
    }
    SqHlRange rs[256];
    int nr = sq_fts_hl_ranges(ft, ci, text, rs, 256);
    int ha[256], hb[256];
    for (int k = 0; k < nr; k++) {
        ha[k] = 0; hb[k] = nt - 1;
        for (int t = 0; t < nt; t++) { if (ts[t] == rs[k].s) { ha[k] = t; break; } }
        for (int t = nt - 1; t >= 0; t--) { if (te[t] == rs[k].e) { hb[k] = t; break; } }
        if (hb[k] < ha[k]) hb[k] = ha[k];
    }
    int st = 0, en = nt - 1;
    if (max_tok <= 0) {
        if (nr <= 0) { if (ellip) buf_append(b, ellip); return; }
        st = 0; en = hb[0];
    } else if (max_tok < nt) {
        int n = (int)max_tok;
        int cands[1024]; int nc = 0;
        #define SQ_ADD_CAND(v) do { int _v = (v); if (_v < 0) _v = 0; if (_v > nt - n) _v = nt - n; int _dup = 0; for (int _j = 0; _j < nc; _j++) if (cands[_j] == _v) { _dup = 1; break; } if (!_dup && nc < 1024) cands[nc++] = _v; } while (0)
        SQ_ADD_CAND(0); SQ_ADD_CAND(nt - n);
        int shift = (n - 1) / 2;
        int desired = 0;
        if (nr > 0) { desired = (ha[0] < n) ? 0 : ha[0] - shift; if (desired < 0) desired = 0; if (desired > nt - n) desired = nt - n; }
        for (int k = 0; k < nr; k++) {
            SQ_ADD_CAND(ha[k]);
            SQ_ADD_CAND(hb[k] - n + 1);
            SQ_ADD_CAND(ha[k] - shift);
            SQ_ADD_CAND(hb[k] - shift);
        }
        int best = 0, bestcov = -1, bestdist = 0x7fffffff;
        for (int c = 0; c < nc; c++) {
            int s = cands[c], e = s + n - 1, cov = 0;
            unsigned char seen[256]; memset(seen, 0, sizeof(seen));
            for (int k = 0; k < nr; k++) if (ha[k] >= s && hb[k] <= e) {
                int pid = rs[k].pid; if (pid < 0) pid = 0; if (pid > 255) pid = 255;
                if (!seen[pid]) { seen[pid] = 1; cov++; }
            }
            int dist = s > desired ? s - desired : desired - s;
            if (cov > bestcov || (cov == bestcov && (dist < bestdist || (dist == bestdist && s < best)))) {
                best = s; bestcov = cov; bestdist = dist;
            }
        }
        st = best; en = best + n - 1;
        #undef SQ_ADD_CAND
    }
    int from = st == 0 ? 0 : ts[st];
    int to = en >= nt - 1 ? tl : te[en];
    if (from < 0) from = 0; if (to > tl) to = tl;
    if (st > 0 && ellip) buf_append(b, ellip);
    sq_fts_render_ranges(b, text, from, to, rs, nr, open, close);
    if ((max_tok <= 0 || en < nt - 1) && ellip) buf_append(b, ellip);
}
static void sq_rowvals_free(SqVal *v, int n) {
    if (!v) return;
    for (int i = 0; i < n; i++) sqval_free(&v[i]);
    free(v);
}
static int sq_eval_subquery_row(SqEval *ctx, struct SqStmt *sub, SqVal **vv, int *nn);
static int sq_eval_row_operand(SqEval *ctx, SqExpr *e, SqVal **vv, int *nn) {
    *vv = NULL; *nn = 0;
    if (e && e->kind == EX_SUBQUERY) return sq_eval_subquery_row(ctx, e->subquery, vv, nn);
    if (!e || e->kind != EX_ROW) {
        SqVal *one = (SqVal *)sq_calloc(1, sizeof(SqVal));
        if (!sq_eval(ctx, e, &one[0])) { free(one); return 0; }
        *vv = one; *nn = 1; return 1;
    }
    int n = e->nargs;
    SqVal *vals = (SqVal *)sq_calloc((size_t)(n ? n : 1), sizeof(SqVal));
    for (int i = 0; i < n; i++) if (!sq_eval(ctx, e->args[i], &vals[i])) { for (int k = 0; k < i; k++) sqval_free(&vals[k]); free(vals); return 0; }
    *vv = vals; *nn = n; return 1;
}
static int sq_rowvals_equal(SqEval *ctx, SqVal *av, int an, SqVal *bv, int bn, const char *coll, int *isnull_out) {
    *isnull_out = 0;
    if (an != bn) return -2;
    for (int i = 0; i < an; i++) {
        if (av[i].t == SQ_NULL || bv[i].t == SQ_NULL) {
            if (av[i].t == SQ_NULL && bv[i].t == SQ_NULL) continue;
            *isnull_out = 1; continue;
        }
        int isn = 0; int c = sqval_cmp_coll(&av[i], &bv[i], &isn, coll);
        if (isn) { *isnull_out = 1; continue; }
        if (c != 0) return 0;
    }
    if (*isnull_out) return -1;
    (void)ctx; return 1;
}
static int sq_row_compare_emit(SqEval *ctx, SqVal *av, int an, SqVal *bv, int bn, int op, SqVal *out) {
    if (an != bn) return sq_eval_error(ctx->vm, "row value misused");
    for (int i = 0; i < an; i++) {
        if (av[i].t == SQ_NULL || bv[i].t == SQ_NULL) { sqval_null(out); return 1; }
        int isn = 0; int c = sqval_cmp_coll(&av[i], &bv[i], &isn, NULL);
        if (isn) { sqval_null(out); return 1; }
        if (c != 0) {
            int r = 0;
            switch (op) { case SQ_OP_EQ: r = 0; break; case SQ_OP_NE: r = 1; break; case SQ_OP_LT: r = c < 0; break; case SQ_OP_LE: r = c < 0; break; case SQ_OP_GT: r = c > 0; break; case SQ_OP_GE: r = c > 0; break; }
            sqval_int(out, r); return 1;
        }
    }
    int r = 0;
    switch (op) { case SQ_OP_EQ: case SQ_OP_LE: case SQ_OP_GE: r = 1; break; default: r = 0; break; }
    sqval_int(out, r); return 1;
}
static int sq_row_is_emit(SqEval *ctx, SqVal *av, int an, SqVal *bv, int bn, int neg, SqVal *out) {
    if (an != bn) return sq_eval_error(ctx->vm, "row value misused");
    int eq = 1;
    for (int i = 0; i < an; i++) {
        int isn = 0; int c = sqval_cmp_coll(&av[i], &bv[i], &isn, NULL);
        if (isn) { eq = 0; break; }
        if (c != 0) { eq = 0; break; }
    }
    sqval_int(out, neg ? !eq : eq); return 1;
}
static int sq_eval_subquery_in_row(SqEval *ctx, SqVal *av, int an, struct SqStmt *sub, int neg, SqVal *out);
static int sq_eval_binary(SqEval *ctx, SqExpr *e, SqVal *out) {
    VM *vm = ctx->vm; int op = e->op;
    if (op == SQ_OP_AND || op == SQ_OP_OR) {
        SqVal a; if (!sq_eval(ctx, e->a, &a)) return 0;
        int at = a.t == SQ_NULL ? -1 : sqval_truth(&a); sqval_free(&a);
        if (op == SQ_OP_AND && at == 0) { sqval_int(out, 0); return 1; }
        if (op == SQ_OP_OR && at == 1) { sqval_int(out, 1); return 1; }
        SqVal b; if (!sq_eval(ctx, e->b, &b)) return 0;
        int bt = b.t == SQ_NULL ? -1 : sqval_truth(&b); sqval_free(&b);
        if (op == SQ_OP_AND) { if (bt == 0) { sqval_int(out, 0); return 1; } if (at == -1 || bt == -1) { sqval_null(out); return 1; } sqval_int(out, 1); return 1; }
        if (bt == 1) { sqval_int(out, 1); return 1; } if (at == -1 || bt == -1) { sqval_null(out); return 1; } sqval_int(out, 0); return 1;
    }
    if (op >= SQ_OP_EQ && op <= SQ_OP_GE && ((e->a && e->a->kind == EX_ROW) || (e->b && e->b->kind == EX_ROW))) {
        SqVal *av = NULL, *bv = NULL; int an = 0, bn = 0;
        if (!sq_eval_row_operand(ctx, e->a, &av, &an)) return 0;
        if (!sq_eval_row_operand(ctx, e->b, &bv, &bn)) { sq_rowvals_free(av, an); return 0; }
        int ok = sq_row_compare_emit(ctx, av, an, bv, bn, op, out);
        sq_rowvals_free(av, an); sq_rowvals_free(bv, bn); return ok;
    }
    SqVal a, b;
    if (!sq_eval(ctx, e->a, &a)) return 0;
    if (!sq_eval(ctx, e->b, &b)) { sqval_free(&a); return 0; }
    if (op == SQ_OP_ARROW || op == SQ_OP_ARROW2) {
        if (a.t == SQ_NULL || b.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
        SqJVal *root = sqj_load_val(&a); sqval_free(&a);
        if (!root) { sqval_free(&b); return sq_eval_error(vm, "malformed JSON"); }
        char pathbuf[256]; const char *path = NULL;
        if (b.t == SQ_INT) { snprintf(pathbuf, sizeof(pathbuf), "$[%lld]", b.i); path = pathbuf; }
        else { char *raw = sqval_text_dup(&b); if (raw[0] == '$') snprintf(pathbuf, sizeof(pathbuf), "%s", raw); else snprintf(pathbuf, sizeof(pathbuf), "$.%s", raw); free(raw); path = pathbuf; }
        sqval_free(&b);
        const SqJVal *target = NULL;
        if (!sqj_path(root, path, &target)) { sqj_free(root); sqval_null(out); return 1; }
        if (op == SQ_OP_ARROW2) sqj_to_sqval(target, out);
        else { Buf ob; buf_init(&ob); sqj_dump(&ob, target); sqval_text(out, ob.data ? ob.data : "", (int)ob.len); free(ob.data); }
        sqj_free(root); return 1;
    }
    if (op == SQ_OP_CONCAT) {
        if (a.t == SQ_NULL || b.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
        char *sa = sqval_text_dup(&a), *sb = sqval_text_dup(&b); Buf buf; buf_init(&buf); buf_append(&buf, sa); buf_append(&buf, sb);
        sqval_text(out, buf.data ? buf.data : "", (int)buf.len); free(buf.data); free(sa); free(sb); sqval_free(&a); sqval_free(&b); return 1;
    }
    if (op >= SQ_OP_EQ && op <= SQ_OP_GE) {
        if (a.t == SQ_NULL || b.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
        sq_cmp_aff_values(sq_expr_aff(ctx, e->a), sq_expr_aff(ctx, e->b), &a, &b);
        int isn = 0; int c = sqval_cmp_coll(&a, &b, &isn, sq_pair_coll(ctx, e->a, e->b));
        int r = 0;
        if (isn) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
        switch (op) { case SQ_OP_EQ: r = c == 0; break; case SQ_OP_NE: r = c != 0; break; case SQ_OP_LT: r = c < 0; break; case SQ_OP_LE: r = c <= 0; break; case SQ_OP_GT: r = c > 0; break; case SQ_OP_GE: r = c >= 0; break; }
        sqval_free(&a); sqval_free(&b); sqval_int(out, r); return 1;
    }
    int an = a.t == SQ_INT || a.t == SQ_REAL || a.t == SQ_TEXT;
    int bn = b.t == SQ_INT || b.t == SQ_REAL || b.t == SQ_TEXT;
    if (!an || !bn) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
    if (a.t == SQ_INT && b.t == SQ_INT && (op == SQ_OP_ADD || op == SQ_OP_SUB || op == SQ_OP_MUL || op == SQ_OP_MOD)) {
        long long x = a.i, y = b.i, r = 0;
        if (op == SQ_OP_ADD) r = x + y; else if (op == SQ_OP_SUB) r = x - y; else if (op == SQ_OP_MUL) r = x * y;
        else { if (y == 0) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; } r = x % y; }
        sqval_int(out, r); sqval_free(&a); sqval_free(&b); return 1;
    }
    double x = sqval_num(&a), y = sqval_num(&b), r = 0;
    if (op == SQ_OP_ADD) r = x + y; else if (op == SQ_OP_SUB) r = x - y; else if (op == SQ_OP_MUL) r = x * y;
    else if (op == SQ_OP_DIV) { if (y == 0) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; } r = x / y; }
    else if (op == SQ_OP_MOD) { if (y == 0) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; } long long xi = (long long)x, yi = (long long)y; sqval_free(&a); sqval_free(&b); sqval_int(out, xi % yi); return 1; }
    sqval_free(&a); sqval_free(&b);
    if (!isfinite(r)) { sqval_null(out); return 1; }
    if (op != SQ_OP_DIV && floor(r) == r && r >= -9007199254740992.0 && r <= 9007199254740992.0) sqval_int(out, (long long)r); else sqval_real(out, r);
    return 1;
}
static int sq_eval(SqEval *ctx, SqExpr *e, SqVal *out) {
    if (!e) { sqval_null(out); return 1; }
    VM *vm = ctx->vm;
    switch (e->kind) {
        case EX_LIT: sqval_copy(out, &e->lit); return 1;
        case EX_PARAM: return sq_bind_get(vm, ctx->bind, e->pidx, e->has_name, e->name, out, 1);
        case EX_COL: {
            {
                SqTable *ht = (ctx->table && ctx->table->fts) ? ctx->table : NULL;
                if (!ht && ctx->nsources > 0) { for (int si = 0; si < ctx->nsources; si++) if (ctx->tables[si] && ctx->tables[si]->fts) { ht = ctx->tables[si]; break; } }
                if (e->name && ht && sq_table_col(ht, e->name) < 0) {
                    if (!strcasecmp(e->name, "rank")) {
                        if (!g_sq_fts_q[0] || !ctx->row) { sqval_null(out); return 1; }
                        sqval_real(out, sq_fts_bm25_score(ht, ctx->row, NULL, 0)); return 1;
                    }
                    if (!strcasecmp(e->name, "table")) { sqval_text(out, ht->name, -1); return 1; }
                }
            }
            if (e->table && ctx->db && ctx->db->trig_table && (!strcasecmp(e->table, "new") || !strcasecmp(e->table, "old"))) {
                int isnew = !strcasecmp(e->table, "new");
                SqTable *tt = ctx->db->trig_table;
                SqRow *tr = isnew ? ctx->db->trig_new : ctx->db->trig_old;
                int ci = sq_table_col(tt, e->name);
                if (tr && ci >= 0) { sqval_copy(out, &tr->vals[ci]); return 1; }
                if (tr && ci < 0 && !tt->wr && sq_is_rowid_name(e->name)) { sqval_int(out, sq_row_rowid(tt, tr)); return 1; }
                char m[240];
                snprintf(m, sizeof(m), "no such column: %s.%s", isnew ? "NEW" : "OLD", e->name ? e->name : "");
                return sq_eval_error(vm, m);
            }
            if (e->table && ctx->excl_vals && ctx->table && !strcasecmp(e->table, "excluded")) {
                int eci = sq_table_col(ctx->table, e->name);
                if (eci >= 0 && eci < ctx->excl_ncol) { sqval_copy(out, &ctx->excl_vals[eci]); return 1; }
            }
            if (!e->table && ctx->out_names && ctx->out_vals) {
                for (int oi = 0; oi < ctx->nout; oi++) if (ctx->out_names[oi] && e->name && !strcasecmp(ctx->out_names[oi], e->name)) { sqval_copy(out, &ctx->out_vals[oi]); return 1; }
            }
            int matched_here = 1;
            if (ctx->nsources > 0) {
                for (int si = 0; si < ctx->nsources; si++) {
                    SqTable *st = ctx->tables[si];
                    if (!st || !st->fts) continue;
                    if (e->table && strcasecmp(e->table, ctx->aliases[si])) continue;
                    if (e->name && !strcasecmp(e->name, "rank") && sq_table_col(st, e->name) < 0) {
                        if (!g_sq_fts_q[0] || !ctx->row) { sqval_null(out); return 1; }
                        sqval_real(out, sq_fts_bm25_score(st, ctx->row, NULL, 0)); return 1;
                    }
                    if (e->name && !strcasecmp(e->name, "table") && sq_table_col(st, e->name) < 0) { sqval_text(out, st->name, -1); return 1; }
                }
                int found = -1, fci = -1, foff = 0;
                for (int pass = 0; pass < 2 && found < 0; pass++) {
                    for (int si = 0; si < ctx->nsources; si++) {
                        SqTable *st = ctx->tables[si];
                        if (!st) continue;
                        if (e->table && strcasecmp(e->table, ctx->aliases[si])) continue;
                        int ci = sq_table_col(st, e->name);
                        if (pass == 0 && ci >= 0 && !e->table && ctx->hidden[si] && ctx->hidden[si][ci]) ci = -1;
                        if (pass == 0) { if (ci < 0) continue; }
                        else { if (ci >= 0) continue; if (!(!st->wr && sq_is_rowid_name(e->name) && ctx->row && ctx->row->jrowids && si < ctx->row->njrowids)) continue; ci = -2; }
                        if (found >= 0 && found != si) {
                            if (!e->table && ctx->prefer_target) {
                                if (si == 0) { found = si; fci = ci; foff = ctx->offsets[si]; }
                                continue;
                            }
                            char m[240]; snprintf(m, sizeof(m), "ambiguous column name: %s", e->name ? e->name : ""); return sq_eval_error(vm, m);
                        }
                        found = si; fci = ci; foff = ctx->offsets[si];
                    }
                }
                if (found < 0) matched_here = 0;
                else {
                    if (!ctx->row) { sqval_null(out); return 1; }
                    if (fci == -2) {
                        if (found < ctx->row->njrowids && (ctx->row->jrowid_mask & (1u << found))) sqval_int(out, ctx->row->jrowids[found]);
                        else sqval_null(out);
                        return 1;
                    }
                    if (found < ctx->nsources && ctx->tables[found]->fts_contentless) { sqval_null(out); return 1; }
                    if (found < ctx->nsources && ctx->tables[found]->fts && ctx->tables[found]->fts_content && ctx->tables[found]->fts_content[0])
                        return sq_fts_ext_getcol(vm, ctx->db, ctx->tables[found], ctx->row, fci, out);
                    sqval_copy(out, &ctx->row->vals[foff + fci]);
                    if ((!e->table || e->star_merge) && ctx->nmerge > 0) {
                        for (int mk = 0; mk < ctx->nmerge; mk++) {
                            if (ctx->mleft[mk] != foff + fci) continue;
                            if (out->t == SQ_NULL) { sqval_free(out); sqval_copy(out, &ctx->row->vals[ctx->mright[mk]]); }
                        }
                    }
                    return 1;
                }
            } else if (!ctx->table) {
                matched_here = 0;
            } else if (e->table && strcasecmp(e->table, ctx->alias ? ctx->alias : ctx->table->name)) {
                matched_here = 0;
            } else {
                int ci = sq_table_col(ctx->table, e->name);
                if (ci < 0 && !ctx->table->wr && sq_is_rowid_name(e->name)) {
                    if (!ctx->row) { sqval_null(out); return 1; }
                    sqval_int(out, sq_row_rowid(ctx->table, ctx->row));
                    return 1;
                }
                if (ci < 0) matched_here = 0;
                else { if (!ctx->row) { sqval_null(out); return 1; } if (ctx->table->fts_contentless) { sqval_null(out); return 1; }
                    if (ctx->table->fts && ctx->table->fts_content && ctx->table->fts_content[0]) return sq_fts_ext_getcol(vm, ctx->db, ctx->table, ctx->row, ci, out);
                    sqval_copy(out, &ctx->row->vals[ci]); return 1; }
            }
            if (!matched_here && ctx->outer) return sq_eval(ctx->outer, e, out);
            char m[240];
            if (e->table) snprintf(m, sizeof(m), "no such column: %s.%s", e->table, e->name ? e->name : "");
            else snprintf(m, sizeof(m), "no such column: %s", e->name ? e->name : "");
            return sq_eval_error(vm, m);
        }
        case EX_UNARY: {
            SqVal a; if (!sq_eval(ctx, e->a, &a)) return 0;
            if (e->op == SQ_OP_NOT) { if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; } int r = !sqval_truth(&a); sqval_free(&a); sqval_int(out, r); return 1; }
            if (a.t == SQ_NULL) { sqval_free(&a); sqval_null(out); return 1; }
            if (e->op == SQ_OP_NEG) { if (a.t == SQ_INT) { sqval_int(out, -a.i); sqval_free(&a); return 1; } sqval_real(out, -sqval_num(&a)); sqval_free(&a); return 1; }
            if (e->op == SQ_OP_POS) { *out = a; return 1; }
            sqval_free(&a); sqval_null(out); return 1;
        }
        case EX_BINARY: return sq_eval_binary(ctx, e, out);
        case EX_RAISE: {
            if (e->op == 1) {
                if (ctx->db) ctx->db->trig_ignore = 1;
                sqval_null(out); return 1;
            }
            if (ctx->db) ctx->db->trig_raise_mode = e->op;
            char *msg = NULL;
            if (e->a) {
                SqVal m; if (!sq_eval(ctx, e->a, &m)) return 0;
                msg = sqval_text_dup(&m); sqval_free(&m);
            }
            sq_throw_sql(vm, msg ? msg : "abort");
            free(msg);
            return 0;
        }
        case EX_FUNC: return sq_eval_func(ctx, e, out);
        case EX_CASE: {
            SqVal base; int have_base = 0;
            if (e->a) { if (!sq_eval(ctx, e->a, &base)) return 0; have_base = 1; }
            int matched = 0;
            for (int i = 0; i < e->ncase && !matched; i++) {
                SqVal w; if (!sq_eval(ctx, e->when_e[i], &w)) { if (have_base) sqval_free(&base); return 0; }
                if (have_base) {
                    SqVal bv, wv; sqval_copy(&bv, &base); sqval_copy(&wv, &w);
                    sq_cmp_aff_values(sq_expr_aff(ctx, e->a), sq_expr_aff(ctx, e->when_e[i]), &bv, &wv);
                    int isn = 0; int c = sqval_cmp_coll(&bv, &wv, &isn, sq_pair_coll(ctx, e->a, e->when_e[i]));
                    sqval_free(&bv); sqval_free(&wv);
                    if (!isn && c == 0) matched = 1;
                } else matched = sqval_truth(&w);
                sqval_free(&w);
                if (matched) { if (have_base) sqval_free(&base); return sq_eval(ctx, e->then_e[i], out); }
            }
            if (have_base) sqval_free(&base);
            if (e->else_e) return sq_eval(ctx, e->else_e, out);
            sqval_null(out); return 1;
        }
        case EX_SUBQUERY: return sq_eval_subquery_scalar(ctx, e->subquery, out);
        case EX_ROWCOL: {
            SqVal *rv = NULL; int rn = 0;
            if (!sq_eval_subquery_row(ctx, e->subquery, &rv, &rn)) return 0;
            if (rn != e->rowcols) {
                char m[160]; snprintf(m, sizeof(m), "%d columns assigned %d values", e->rowcols, rn);
                sq_rowvals_free(rv, rn); sq_throw_sql(vm, m); return 0;
            }
            sqval_copy(out, &rv[e->rowcol]);
            sq_rowvals_free(rv, rn);
            return 1;
        }
        case EX_EXISTS: return sq_eval_subquery_exists(ctx, e->subquery, out);
        case EX_IN: {
            if (e->a && e->a->kind == EX_ROW) {
                SqVal *av = NULL; int an = 0;
                if (!sq_eval_row_operand(ctx, e->a, &av, &an)) return 0;
                if (e->subquery) {
                    int ok = sq_eval_subquery_in_row(ctx, av, an, e->subquery, e->neg, out);
                    sq_rowvals_free(av, an); return ok;
                }
                int found = 0, has_null = 0, err = 0;
                const char *coll = sq_expr_coll_ctx(ctx, e->a);
                for (int i = 0; i < e->nargs && !err; i++) {
                    SqVal *bv = NULL; int bn = 0;
                    if (!e->args[i] || e->args[i]->kind != EX_ROW || !sq_eval_row_operand(ctx, e->args[i], &bv, &bn)) {
                        if (bv) sq_rowvals_free(bv, bn);
                        if (!ctx->vm->throwing) sq_throw_sql(ctx->vm, "row value misused");
                        err = 1; break;
                    }
                    int isn = 0; int eq = sq_rowvals_equal(ctx, av, an, bv, bn, coll, &isn);
                    if (eq == -2) { sq_throw_sql(ctx->vm, "row value misused"); err = 1; }
                    else if (eq < 0) has_null = 1; else if (eq == 1) found = 1;
                    sq_rowvals_free(bv, bn);
                }
                sq_rowvals_free(av, an);
                if (err) return 0;
                if (e->neg) { if (found) { sqval_int(out, 0); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 1); return 1; }
                if (found) { sqval_int(out, 1); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 0); return 1;
            }
            SqVal a; if (!sq_eval(ctx, e->a, &a)) return 0;
            int aff_a = sq_expr_aff(ctx, e->a);
            if (e->subquery) return sq_eval_subquery_in(ctx, a, e->subquery, e->neg, out, sq_expr_coll_ctx(ctx, e->a), aff_a, sq_subquery_col_aff(ctx->db, e->subquery, 0));
            int found = 0, has_null = a.t == SQ_NULL;
            for (int i = 0; i < e->nargs; i++) {
                SqVal v; if (!sq_eval(ctx, e->args[i], &v)) { sqval_free(&a); return 0; }
                if (v.t == SQ_NULL) has_null = 1;
                else if (a.t != SQ_NULL) {
                    SqVal av, vv; sqval_copy(&av, &a); sqval_copy(&vv, &v);
                    sq_cmp_aff_values(aff_a, sq_expr_aff(ctx, e->args[i]), &av, &vv);
                    int isn = 0; int c = sqval_cmp_coll(&av, &vv, &isn, sq_pair_coll(ctx, e->a, e->args[i]));
                    sqval_free(&av); sqval_free(&vv);
                    if (!isn && c == 0) found = 1;
                }
                sqval_free(&v);
            }
            sqval_free(&a);
            if (e->neg) { if (found) { sqval_int(out, 0); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 1); return 1; }
            if (found) { sqval_int(out, 1); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 0); return 1;
        }
        case EX_BETWEEN: {
            if ((e->a && e->a->kind == EX_ROW) || (e->b && e->b->kind == EX_ROW) || (e->c && e->c->kind == EX_ROW)) {
                SqVal *av = NULL, *bv = NULL, *cv = NULL; int an = 0, bn = 0, cn = 0;
                if (!sq_eval_row_operand(ctx, e->a, &av, &an)) return 0;
                if (!sq_eval_row_operand(ctx, e->b, &bv, &bn)) { sq_rowvals_free(av, an); return 0; }
                if (!sq_eval_row_operand(ctx, e->c, &cv, &cn)) { sq_rowvals_free(av, an); sq_rowvals_free(bv, bn); return 0; }
                if (an != bn || an != cn) { int ok = sq_eval_error(vm, "row value misused"); sq_rowvals_free(av, an); sq_rowvals_free(bv, bn); sq_rowvals_free(cv, cn); return ok; }
                SqVal r1, r2; int ok = sq_row_compare_emit(ctx, av, an, bv, bn, SQ_OP_GE, &r1) && sq_row_compare_emit(ctx, av, an, cv, cn, SQ_OP_LE, &r2);
                sq_rowvals_free(av, an); sq_rowvals_free(bv, bn); sq_rowvals_free(cv, cn);
                if (!ok) return 0;
                int t1 = r1.t == SQ_NULL ? -1 : sqval_truth(&r1), t2 = r2.t == SQ_NULL ? -1 : sqval_truth(&r2);
                sqval_free(&r1); sqval_free(&r2);
                int res = (t1 == 0 || t2 == 0) ? 0 : ((t1 == -1 || t2 == -1) ? -1 : 1);
                if (res < 0) { sqval_null(out); return 1; }
                if (e->neg) res = !res;
                sqval_int(out, res); return 1;
            }
            SqVal a, b, c; if (!sq_eval(ctx, e->a, &a)) return 0;
            if (!sq_eval(ctx, e->b, &b)) { sqval_free(&a); return 0; }
            if (!sq_eval(ctx, e->c, &c)) { sqval_free(&a); sqval_free(&b); return 0; }
            if (a.t == SQ_NULL || b.t == SQ_NULL || c.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_free(&c); sqval_null(out); return 1; }
            int aff_a = sq_expr_aff(ctx, e->a);
            SqVal a1, b1; sqval_copy(&a1, &a); sqval_copy(&b1, &b);
            sq_cmp_aff_values(aff_a, sq_expr_aff(ctx, e->b), &a1, &b1);
            int isn = 0; int c1 = sqval_cmp_coll(&a1, &b1, &isn, sq_pair_coll(ctx, e->a, e->b));
            sqval_free(&a1); sqval_free(&b1);
            SqVal a2, c2v; sqval_copy(&a2, &a); sqval_copy(&c2v, &c);
            sq_cmp_aff_values(aff_a, sq_expr_aff(ctx, e->c), &a2, &c2v);
            int c2 = sqval_cmp_coll(&a2, &c2v, &isn, sq_pair_coll(ctx, e->a, e->c));
            sqval_free(&a2); sqval_free(&c2v);
            int r = c1 >= 0 && c2 <= 0; if (e->neg) r = !r;
            sqval_free(&a); sqval_free(&b); sqval_free(&c); sqval_int(out, r); return 1;
        }
        case EX_LIKE: {
            if (e->op == 2) {
                SqVal b; if (!sq_eval(ctx, e->b, &b)) return 0;
                if (b.t == SQ_NULL) { sqval_free(&b); return sq_eval_error(vm, "unable to use function MATCH in the requested context"); }
                const char *colonly = NULL;
                if (e->a && e->a->kind == EX_COL && e->a->name) {
                    if (ctx->table && e->a->name && (strcasecmp(e->a->name, ctx->table->name) == 0)) colonly = NULL;
                    else colonly = e->a->name;
                }
                SqTable *ft = NULL;
                if (ctx->table && ctx->table->fts) ft = ctx->table;
                else if (ctx->nsources > 0) { for (int si = 0; si < ctx->nsources; si++) if (ctx->tables[si] && ctx->tables[si]->fts) { ft = ctx->tables[si]; break; } }
                if (!ft) { sqval_free(&b); return sq_eval_error(vm, "unable to use function MATCH in the requested context"); }
                if (colonly) {
                    int hai = 0; for (int i = 0; i < ft->ncol; i++) if (ft->cols[i].name && !strcasecmp(ft->cols[i].name, colonly)) hai = 1;
                    if (!hai) { sqval_free(&b); return sq_eval_error(vm, "unable to use function MATCH in the requested context"); }
                }
                char *qs = sqval_text_dup(&b);
                snprintf(g_sq_fts_q, sizeof(g_sq_fts_q), "%s", qs);
                if (colonly) snprintf(g_sq_fts_col, sizeof(g_sq_fts_col), "%s", colonly); else g_sq_fts_col[0] = 0;
                g_sq_fts_tab = ft; g_sq_fts_row = ctx->row;
                int r = sq_fts_row_match(ft, ctx->row, qs, colonly);
                if (r && ft->fts_content && ft->fts_content[0]) {
                    SqTable *ect = sq_fts_ext_ct(ctx->db, ft);
                    if (!ect) { free(qs); sqval_free(&b); char mm[260]; snprintf(mm, sizeof(mm), "no such table: main.%s", ft->fts_content); return sq_eval_error(vm, mm); }
                    int erc = sq_fts_ext_rid_col(ect, ft);
                    long long erid = sq_row_rowid(ft, ctx->row);
                    if (erc == -1 || !sq_fts_ext_find(ect, erc, erid, NULL)) { free(qs); sqval_free(&b); char mm[300]; snprintf(mm, sizeof(mm), "fts5: missing row %lld from content table 'main'.'%s'", erid, ect->name); return sq_eval_error(vm, mm); }
                }
                if (e->neg) r = !r;
                free(qs); sqval_free(&b); sqval_int(out, r); return 1;
            }
            SqVal a, b; if (!sq_eval(ctx, e->a, &a)) return 0;
            if (!sq_eval(ctx, e->b, &b)) { sqval_free(&a); return 0; }
            if (a.t == SQ_NULL || b.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_null(out); return 1; }
            int esc = 0;
            if (e->op != 1 && e->c) {
                SqVal c; if (!sq_eval(ctx, e->c, &c)) { sqval_free(&a); sqval_free(&b); return 0; }
                if (c.t == SQ_NULL) { sqval_free(&a); sqval_free(&b); sqval_free(&c); sqval_null(out); return 1; }
                char *es = sqval_text_dup(&c); int el = (int)strlen(es);
                int ncp = 0; for (int i = 0; i < el; i++) if (((unsigned char)es[i] & 0xC0) != 0x80) ncp++;
                if (ncp != 1) { free(es); sqval_free(&c); sqval_free(&a); sqval_free(&b); return sq_eval_error(vm, "ESCAPE expression must be a single character"); }
                esc = (unsigned char)es[0]; free(es); sqval_free(&c);
            }
            char *s = sqval_text_dup(&a), *p = sqval_text_dup(&b);
            int r = e->op == 1 ? sq_glob_rec(s, p) : sq_like_rec_esc(s, p, esc);
            if (e->neg) r = !r;
            free(s); free(p); sqval_free(&a); sqval_free(&b); sqval_int(out, r); return 1;
        }
        case EX_ISNULL: {
            SqVal a; if (!sq_eval(ctx, e->a, &a)) return 0;
            int r = a.t == SQ_NULL; if (e->neg) r = !r;
            sqval_free(&a); sqval_int(out, r); return 1;
        }
        case EX_IS: {
            if ((e->a && e->a->kind == EX_ROW) || (e->b && e->b->kind == EX_ROW)) {
                SqVal *av = NULL, *bv = NULL; int an = 0, bn = 0;
                if (!sq_eval_row_operand(ctx, e->a, &av, &an)) return 0;
                if (!sq_eval_row_operand(ctx, e->b, &bv, &bn)) { sq_rowvals_free(av, an); return 0; }
                int ok = sq_row_is_emit(ctx, av, an, bv, bn, e->neg, out);
                sq_rowvals_free(av, an); sq_rowvals_free(bv, bn); return ok;
            }
            SqVal a, b; if (!sq_eval(ctx, e->a, &a)) return 0;
            if (!sq_eval(ctx, e->b, &b)) { sqval_free(&a); return 0; }
            sq_cmp_aff_values(sq_expr_aff(ctx, e->a), sq_expr_aff(ctx, e->b), &a, &b);
            int isn = 0; int c = sqval_cmp_coll(&a, &b, &isn, sq_pair_coll(ctx, e->a, e->b)); int r = c == 0; if (e->neg) r = !r;
            sqval_free(&a); sqval_free(&b); sqval_int(out, r); return 1;
        }
        case EX_ROW: return sq_eval_error(vm, "row value misused");
        case EX_CAST: {
            SqVal a; if (!sq_eval(ctx, e->a, &a)) return 0;
            const char *ty = e->name ? e->name : "";
            if (strcasestr(ty, "INT")) { if (a.t == SQ_NULL) { sqval_null(out); return 1; } sqval_int(out, sqval_i64(&a)); sqval_free(&a); return 1; }
            if (strcasestr(ty, "REAL") || strcasestr(ty, "FLOA") || strcasestr(ty, "DOUB")) { if (a.t == SQ_NULL) { sqval_null(out); return 1; } sqval_real(out, sqval_num(&a)); sqval_free(&a); return 1; }
            if (strcasestr(ty, "BLOB")) { if (a.t == SQ_NULL) { sqval_null(out); return 1; } if (a.t == SQ_BLOB) { *out = a; return 1; } char *s = sqval_text_dup(&a); sqval_blob(out, (const unsigned char *)s, (int)strlen(s)); free(s); sqval_free(&a); return 1; }
            if (a.t == SQ_NULL) { sqval_null(out); return 1; }
            char *s = sqval_text_dup(&a); sqval_text(out, s, -1); free(s); sqval_free(&a); return 1;
        }
    }
    sqval_null(out); return 1;
}

/* ---------- statement execution ---------- */
typedef struct {
    int ncol;
    char **names;
    char **tables;
    char **types;
    char **columns;
    char **databases;
    int nrow;
    SqVal **rows;
} SqResult;
static void sq_result_free(SqResult *r) {
    if (!r) return;
    for (int i = 0; i < r->ncol; i++) { free(r->names ? r->names[i] : NULL); free(r->tables ? r->tables[i] : NULL); free(r->types ? r->types[i] : NULL); free(r->columns ? r->columns[i] : NULL); free(r->databases ? r->databases[i] : NULL); }
    free(r->names); free(r->tables); free(r->types); free(r->columns); free(r->databases);
    for (int i = 0; i < r->nrow; i++) {
        if (!r->rows[i]) continue;
        for (int j = 0; j < r->ncol; j++) sqval_free(&r->rows[i][j]);
        free(r->rows[i]);
    }
    free(r->rows);
    memset(r, 0, sizeof(*r));
}
static int sq_exec_stmt(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out);
static int sq_subquery_exec(SqEval *ctx, struct SqStmt *sub, SqResult *r) {
    memset(r, 0, sizeof(*r));
    if (!sub) { sq_throw_sql(ctx->vm, "syntax error"); return 0; }
    SqEval *prev = g_sq_eval_outer; g_sq_eval_outer = ctx;
    int ok = sq_exec_stmt(ctx->vm, ctx->db, sub, ctx->bind, r, NULL, NULL);
    g_sq_eval_outer = prev;
    return ok;
}
static int sq_eval_subquery_scalar(SqEval *ctx, struct SqStmt *sub, SqVal *out) {
    SqResult r; if (!sq_subquery_exec(ctx, sub, &r)) return 0;
    if (r.nrow > 0 && r.ncol > 0) { sqval_copy(out, &r.rows[0][0]); }
    else sqval_null(out);
    sq_result_free(&r); return 1;
}
static int sq_eval_subquery_exists(SqEval *ctx, struct SqStmt *sub, SqVal *out) {
    SqResult r; if (!sq_subquery_exec(ctx, sub, &r)) return 0;
    sqval_int(out, r.nrow > 0 ? 1 : 0);
    sq_result_free(&r); return 1;
}
static int sq_eval_subquery_in(SqEval *ctx, SqVal a, struct SqStmt *sub, int neg, SqVal *out, const char *coll, int aff_a, int aff_b) {
    SqResult r; if (!sq_subquery_exec(ctx, sub, &r)) { sqval_free(&a); return 0; }
    int found = 0, has_null = a.t == SQ_NULL;
    for (int i = 0; i < r.nrow; i++) {
        if (r.ncol < 1) continue;
        SqVal *v = &r.rows[i][0];
        if (v->t == SQ_NULL) has_null = 1;
        else if (a.t != SQ_NULL) {
            SqVal av, vv; sqval_copy(&av, &a); sqval_copy(&vv, v);
            sq_cmp_aff_values(aff_a, aff_b, &av, &vv);
            int isn = 0; int c = sqval_cmp_coll(&av, &vv, &isn, coll);
            sqval_free(&av); sqval_free(&vv);
            if (!isn && c == 0) found = 1;
        }
    }
    sqval_free(&a); sq_result_free(&r);
    if (neg) { if (found) { sqval_int(out, 0); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 1); return 1; }
    if (found) { sqval_int(out, 1); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 0); return 1;
}
static int sq_eval_subquery_row(SqEval *ctx, struct SqStmt *sub, SqVal **vv, int *nn) {
    *vv = NULL; *nn = 0;
    SqResult r; if (!sq_subquery_exec(ctx, sub, &r)) return 0;
    if (r.ncol > 0) {
        int n = r.ncol;
        SqVal *vals = (SqVal *)sq_calloc((size_t)n, sizeof(SqVal));
        if (r.nrow > 0) for (int i = 0; i < n; i++) sqval_copy(&vals[i], &r.rows[0][i]);
        else for (int i = 0; i < n; i++) sqval_null(&vals[i]);
        *vv = vals; *nn = n;
    } else {
        SqVal *vals = (SqVal *)sq_calloc(1, sizeof(SqVal));
        sqval_null(&vals[0]); *vv = vals; *nn = 1;
    }
    sq_result_free(&r); return 1;
}
static int sq_eval_subquery_in_row(SqEval *ctx, SqVal *av, int an, struct SqStmt *sub, int neg, SqVal *out) {
    SqResult r; if (!sq_subquery_exec(ctx, sub, &r)) return 0;
    if (r.ncol != an) {
        char m[160]; snprintf(m, sizeof(m), "sub-select returns %d columns - expected %d", r.ncol, an);
        sq_result_free(&r); sq_throw_sql(ctx->vm, m); return 0;
    }
    int found = 0, has_null = 0;
    for (int i = 0; i < r.nrow; i++) {
        int isn = 0; int eq = sq_rowvals_equal(ctx, av, an, r.rows[i], an, NULL, &isn);
        if (eq == 1) found = 1;
        else if (isn) has_null = 1;
    }
    sq_result_free(&r);
    if (neg) { if (found) { sqval_int(out, 0); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 1); return 1; }
    if (found) { sqval_int(out, 1); return 1; } if (has_null) { sqval_null(out); return 1; } sqval_int(out, 0); return 1;
}
static char *sq_dup_str(const char *s) { return s ? xstrdup(s) : NULL; }
static void sq_affinity(const char *type, SqVal *v) {
    if (!v || v->t == SQ_NULL || v->t == SQ_BLOB) return;
    int aff = sq_type_affinity(type);
    if (aff == SQ_AFF_TEXT) sqval_text_aff(v);
    else if (aff == SQ_AFF_REAL) sqval_numeric_aff(v, 1);
    else if (aff == SQ_AFF_INTEGER || aff == SQ_AFF_NUMERIC) sqval_numeric_aff(v, 0);
}
static int sq_strict_type_ok(const char *ty) {
    if (!ty) return 0;
    return !strcasecmp(ty, "INT") || !strcasecmp(ty, "INTEGER") || !strcasecmp(ty, "REAL") ||
           !strcasecmp(ty, "TEXT") || !strcasecmp(ty, "BLOB") || !strcasecmp(ty, "ANY");
}
static const char *sq_val_type_name(const SqVal *v) {
    switch (v->t) {
        case SQ_INT: return "INTEGER";
        case SQ_REAL: return "REAL";
        case SQ_TEXT: return "TEXT";
        case SQ_BLOB: return "BLOB";
        default: return "NULL";
    }
}
static void sq_table_copy_fks(SqTable *t, SqStmt *s) {
    if (!t || !s || s->nfks <= 0) return;
    t->fks = (SqFK *)sq_calloc((size_t)s->nfks, sizeof(SqFK));
    t->nfks = 0; t->fkcap = s->nfks;
    for (int i = 0; i < s->nfks; i++) {
        SqFKDef *d = &s->fks[i];
        SqFK *f = &t->fks[t->nfks++];
        f->nfrom = d->nfrom;
        f->from = (int *)xmalloc(sizeof(int) * (size_t)(d->nfrom ? d->nfrom : 1));
        for (int k = 0; k < d->nfrom; k++) f->from[k] = sq_table_col(t, d->from[k]);
        f->ref_table = d->ref_table ? xstrdup(d->ref_table) : NULL;
        f->nto = d->nto;
        f->to = (char **)xmalloc(sizeof(char *) * (size_t)(d->nto ? d->nto : 1));
        for (int k = 0; k < d->nto; k++) f->to[k] = d->to[k] ? xstrdup(d->to[k]) : NULL;
        f->on_update = d->on_update; f->on_delete = d->on_delete; f->deferrable = d->deferrable; f->initially_deferred = d->initially_deferred;
    }
}
static void sq_table_restore_fts(SqTable *t) {
    if (!t || !t->sql || !strcasestr(t->sql, "VIRTUAL") || !strcasestr(t->sql, "fts5")) return;
    if (strcasestr(t->sql, "fts5vocab")) {
        t->fts = 0; t->vocab = 0;
        SqTokList vt; sq_tokenize(t->sql, &vt); if (vt.err) { sq_tok_free(&vt); return; }
        SqParser vp; memset(&vp, 0, sizeof(vp)); vp.tl = vt; vp.src = t->sql; vp.pos = 0;
        SqStmt *va = sq_parse_stmt(&vp);
        if (va && !vp.err && va->create_vocab) {
            t->vocab = 1;
            free(t->vocab_target); free(t->vocab_mode);
            t->vocab_target = va->vocab_target ? xstrdup(va->vocab_target) : NULL;
            t->vocab_mode = va->vocab_mode ? xstrdup(va->vocab_mode) : NULL;
        }
        sq_stmt_free(va); sq_tok_free(&vt);
        return;
    }
    t->fts = 1; t->fts_unidx = 0;
    SqTokList tl; sq_tokenize(t->sql, &tl); if (tl.err) { sq_tok_free(&tl); return; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = t->sql; p.pos = 0;
    int p0 = 0; SqStmt *ast = sq_parse_stmt(&p);
    if (ast && !p.err && ast->create_fts && ast->cunidx) {
        t->fts_porter = ast->fts_porter;
        t->fts_trigram = ast->fts_trigram; t->fts_trigram_cs = ast->fts_trigram_cs; t->fts_trigram_rd = ast->fts_trigram_rd;
        t->fts_ascii = ast->fts_ascii; t->fts_rd = ast->fts_rd; t->fts_has_cats = ast->fts_has_cats; t->fts_cat_mask = ast->fts_cat_mask;
        memcpy(t->fts_tchars, ast->fts_tchars, sizeof(t->fts_tchars)); memcpy(t->fts_seps, ast->fts_seps, sizeof(t->fts_seps));
        t->n_fts_tchars = ast->n_fts_tchars; t->n_fts_seps = ast->n_fts_seps;
        t->fts_contentless = ast->fts_contentless; t->fts_contentless_delete = ast->fts_contentless_delete; free(t->fts_content); free(t->fts_content_rowid); t->fts_content = ast->fts_content ? xstrdup(ast->fts_content) : NULL; t->fts_content_rowid = ast->fts_content_rowid ? xstrdup(ast->fts_content_rowid) : NULL;
        for (int i = 0; i < ast->ncols && i < 63; i++) if (ast->cunidx[i]) t->fts_unidx |= (1ULL << i);
    }
    if (!ast && p0) { }
    sq_stmt_free(ast); sq_tok_free(&tl);
}
static void sq_table_load_fks(SqTable *t) {
    if (!t || !t->sql || t->nfks > 0) return;
    if (strncasecmp(t->sql, "CREATE", 6) != 0) return;
    SqTokList tl; sq_tokenize(t->sql, &tl);
    if (tl.err) { sq_tok_free(&tl); return; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = t->sql; p.pos = 0;
    SqStmt *ast = sq_parse_stmt(&p);
    if (ast && !p.err && ast->kind == ST_CREATE_TABLE && ast->nfks > 0) sq_table_copy_fks(t, ast);
    sq_stmt_free(ast); sq_tok_free(&tl);
}
static void sq_table_load_generated(SqTable *t) {
    if (!t || !t->sql) return;
    int have = 0;
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].generated) { have = 1; break; }
    if (have) return;
    if (strncasecmp(t->sql, "CREATE", 6) != 0) return;
    SqTokList tl; sq_tokenize(t->sql, &tl);
    if (tl.err) { sq_tok_free(&tl); return; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = t->sql; p.pos = 0;
    SqStmt *ast = sq_parse_stmt(&p);
    if (ast && !p.err && ast->kind == ST_CREATE_TABLE && ast->ncols == t->ncol && ast->cgen_expr) {
        for (int i = 0; i < t->ncol; i++) if (ast->cgen_expr[i]) {
            t->cols[i].generated = 1;
            t->cols[i].gen_stored = ast->cgen_stored ? ast->cgen_stored[i] : 0;
            t->cols[i].gen_expr = xstrdup(ast->cgen_expr[i]);
            t->cols[i].gen_ast = NULL;
        }
    }
    sq_stmt_free(ast); sq_tok_free(&tl);
}
static void sq_table_load_checks(SqTable *t) {
    if (t && t->nfks == 0) sq_table_load_fks(t);
    if (!t || !t->sql || t->nchecks > 0) return;
    if (strncasecmp(t->sql, "CREATE", 6) != 0) return;
    int have_ct = 0;
    for (const char *q = t->sql; *q; q++) if (!strncasecmp(q, "TABLE", 5) && (q == t->sql || q[-1] == ' ' || q[-1] == '\t' || q[-1] == '\n')) { have_ct = 1; break; }
    (void)have_ct;
    SqTokList tl; sq_tokenize(t->sql, &tl);
    if (tl.err) { sq_tok_free(&tl); return; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = t->sql; p.pos = 0;
    SqStmt *ast = sq_parse_stmt(&p);
    if (ast && !p.err && ast->kind == ST_CREATE_TABLE && ast->ncchecks > 0) {
        t->checks = (SqCheck *)sq_calloc((size_t)ast->ncchecks, sizeof(SqCheck));
        t->nchecks = ast->ncchecks; t->checkcap = ast->ncchecks;
        for (int i = 0; i < ast->ncchecks; i++) {
            t->checks[i].name = ast->ccheck_names[i] ? xstrdup(ast->ccheck_names[i]) : NULL;
            t->checks[i].expr = xstrdup(ast->ccheck_exprs[i] ? ast->ccheck_exprs[i] : "");
            t->checks[i].col = ast->ccheck_cols[i];
        }
    }
    sq_stmt_free(ast); sq_tok_free(&tl);
}
static void sq_check_ast_release(void *p) {
    sq_expr_free((SqExpr *)p);
}
static int sq_check_expr_refs(SqExpr *e, const char *name) {
    if (!e) return 0;
    if (e->kind == EX_COL && e->name && !strcasecmp(e->name, name)) return 1;
    if (sq_check_expr_refs(e->a, name) || sq_check_expr_refs(e->b, name) || sq_check_expr_refs(e->c, name)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_check_expr_refs(e->args[i], name)) return 1;
    for (int i = 0; i < e->ncase; i++) if (sq_check_expr_refs(e->when_e[i], name) || sq_check_expr_refs(e->then_e[i], name)) return 1;
    if (sq_check_expr_refs(e->else_e, name)) return 1;
    if (sq_check_expr_refs(e->filter, name)) return 1;
    for (int i = 0; i < e->nwparts; i++) if (sq_check_expr_refs(e->wparts[i], name)) return 1;
    for (int i = 0; i < e->nworder; i++) if (sq_check_expr_refs(e->worder[i].e, name)) return 1;
    if (sq_check_expr_refs(e->fstart_expr, name) || sq_check_expr_refs(e->fend_expr, name)) return 1;
    return 0;
}
static int sq_fk_target_cols(SqDb *db, SqFK *f, const char **out, int max) {
    if (!f || !f->ref_table) return -1;
    if (f->nto > 0) {
        if (f->nto > max) return -1;
        for (int i = 0; i < f->nto; i++) out[i] = f->to[i];
        return f->nto;
    }
    SqTable *pt = sq_find_table(db, f->ref_table);
    if (!pt) return -1;
    int n = 0;
    for (int i = 0; i < pt->ncol && n < max; i++) if (pt->cols[i].pk) out[n++] = pt->cols[i].name;
    return n > 0 ? n : -1;
}
static int sq_fk_child_ok_pend(VM *vm, SqDb *db, SqTable *t, SqFK *f, SqVal *vals, SqRow *skip, SqVal *pendnew) {
    if (!f || f->nfrom <= 0) return 1;
    for (int k = 0; k < f->nfrom; k++) {
        if (f->from[k] < 0 || f->from[k] >= t->ncol) return 0;
        if (vals[f->from[k]].t == SQ_NULL) return 1; /* SQLite MATCH SIMPLE: any NULL passes */
    }
    SqTable *pt = sq_find_table(db, f->ref_table);
    const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
    if (!pt || nt != f->nfrom) return 0;
    int pcs[32];
    for (int k = 0; k < nt; k++) {
        pcs[k] = sq_table_col(pt, tcols[k]);
        if (pcs[k] < 0) return 0;
    }
    for (int r = 0; r < pt->nrow; r++) {
        SqRow *pr = pt->rows[r]; if (!pr) continue;
        if (pr == skip && !pendnew) continue;
        int match = 1;
        for (int k = 0; k < nt && match; k++) {
            const SqVal *cv = &vals[f->from[k]];
            const SqVal *pv = (pendnew && pr == skip) ? &pendnew[pcs[k]] : &pr->vals[pcs[k]];
            if (pv->t == SQ_NULL) { match = 0; break; }
            int isn = 0; int cmp = sqval_cmp(cv, pv, &isn);
            if (cmp != 0) match = 0;
        }
        if (match) return 1;
    }
    return 0;
}
static int sq_fk_child_ok(VM *vm, SqDb *db, SqTable *t, SqFK *f, SqVal *vals) {
    return sq_fk_child_ok_pend(vm, db, t, f, vals, NULL, NULL);
}
static int sq_fk_deferred(SqDb *db) { return db && db->foreign_keys && db->tx && db->defer_fk; }
static int sq_fk_def_f(SqDb *db, SqFK *f) { return sq_fk_deferred(db) || (db && db->foreign_keys && db->tx && f && f->initially_deferred); }
static int sq_db_has_deferred_fk(SqDb *db) {
    if (!db || !db->foreign_keys) return 0;
    if (db->defer_fk) return 1;
    if (!db->tx) return 0;
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti]; if (!t) continue;
        for (int i = 0; i < t->nfks; i++) if (sq_fk_def_f(db, &t->fks[i])) return 1;
    }
    return 0;
}
static int sq_fk_check_all(VM *vm, SqDb *db) {
    if (!db->foreign_keys) return 1;
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti]; if (!t || t->nfks == 0) continue;
        for (int r = 0; r < t->nrow; r++) {
            SqRow *row = t->rows[r]; if (!row) continue;
            for (int i = 0; i < t->nfks; i++) {
                if (!db->defer_fk && !t->fks[i].initially_deferred) continue;
                if (!sq_fk_child_ok(vm, db, t, &t->fks[i], row->vals)) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0; }
            }
        }
    }
    return 1;
}
static int sq_fk_check_row(VM *vm, SqDb *db, SqTable *t, SqVal *vals) {
    if (!db->foreign_keys || !t || t->nfks == 0) return 1;
    for (int i = 0; i < t->nfks; i++) {
        if (sq_fk_def_f(db, &t->fks[i])) continue;
        if (!sq_fk_child_ok(vm, db, t, &t->fks[i], vals)) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0; }
    }
    return 1;
}
/* Parent DELETE handling for each child table referencing p. Returns 1 ok, 0 error. */
static int sq_fk_parent_delete_d(VM *vm, SqDb *db, SqTable *p, SqVal *pvals, SqRow *pself, int depth) {
    if (!db->foreign_keys) return 1;
    if (depth > 64) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0; }
    for (int pass = 0; pass < 2; pass++) {
        for (int ti = 0; ti < db->ntables; ti++) {
            SqTable *c = db->tables[ti]; if (!c) continue;
            for (int fi = 0; fi < c->nfks; fi++) {
                SqFK *f = &c->fks[fi];
                if (!f->ref_table || strcasecmp(f->ref_table, p->name)) continue;
                int casc = (f->on_delete == 2), setn = (f->on_delete == 3), setd = (f->on_delete == 4);
                if (pass == 0 && !(casc || setn || setd)) continue;
                if (pass == 1 && (casc || setn || setd)) continue;
                const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
                if (nt != f->nfrom || nt <= 0) continue;
                int pcs[32];
                for (int k = 0; k < nt; k++) { pcs[k] = sq_table_col(p, tcols[k]); if (pcs[k] < 0) { nt = 0; break; } }
                if (nt <= 0) continue;
                int pnull = 0;
                for (int k = 0; k < nt; k++) if (pvals[pcs[k]].t == SQ_NULL) pnull = 1;
                if (pnull) continue;
                for (int r = 0; r < c->nrow; ) {
                    SqRow *cr = c->rows[r]; if (!cr) { r++; continue; }
                    if (c == p && cr == pself) { r++; continue; }
                    int match = 1;
                    for (int k = 0; k < nt && match; k++) {
                        if (f->from[k] < 0 || f->from[k] >= c->ncol) { match = 0; break; }
                        const SqVal *cv = &cr->vals[f->from[k]];
                        if (cv->t == SQ_NULL) { match = 0; break; }
                        int isn = 0; if (sqval_cmp(cv, &pvals[pcs[k]], &isn) != 0) match = 0;
                    }
                    if (!match) { r++; continue; }
                    if (casc) {
                        if (!sq_fk_parent_delete_d(vm, db, c, cr->vals, cr, depth + 1)) return 0;
                        sq_row_free(cr, c->ncol);
                        for (int q = r; q + 1 < c->nrow; q++) c->rows[q] = c->rows[q + 1];
                        c->nrow--; continue;
                    }
                    if (setn || setd) {
                        for (int k = 0; k < nt; k++) {
                            int ci = f->from[k];
                            if (ci < 0 || ci >= c->ncol) continue;
                            sqval_free(&cr->vals[ci]);
                            if (setn) sqval_null(&cr->vals[ci]);
                            else if (c->cols[ci].has_default) sqval_copy(&cr->vals[ci], &c->cols[ci].def);
                            else sqval_null(&cr->vals[ci]);
                        }
                        for (int k = 0; k < nt; k++) {
                            int ci = f->from[k];
                            if (ci >= 0 && ci < c->ncol && c->cols[ci].notnull && cr->vals[ci].t == SQ_NULL) {
                                char mb[256]; snprintf(mb, sizeof(mb), "NOT NULL constraint failed: %s.%s", c->name, c->cols[ci].name); sq_throw_sql(vm, mb); return 0;
                            }
                        }
                        if (!setn && !sq_fk_child_ok_pend(vm, db, c, f, cr->vals, p == sq_find_table(db, f->ref_table) ? pself : NULL, NULL)) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0; }
                        r++; continue;
                    }
                    if (sq_fk_def_f(db, f)) { r++; continue; }
                    sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0;
                }
            }
        }
    }
    return 1;
}
static int sq_fk_parent_delete(VM *vm, SqDb *db, SqTable *p, SqVal *pvals, SqRow *pself) {
    return sq_fk_parent_delete_d(vm, db, p, pvals, pself, 0);
}
/* Parent UPDATE handling: reject or propagate changed referenced key. */
static int sq_fk_parent_update(VM *vm, SqDb *db, SqTable *p, SqRow *pself, SqVal *ovals, SqVal *nvals) {
    if (!db->foreign_keys) return 1;
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *c = db->tables[ti]; if (!c || c == p) continue;
        for (int fi = 0; fi < c->nfks; fi++) {
            SqFK *f = &c->fks[fi];
            if (!f->ref_table || strcasecmp(f->ref_table, p->name)) continue;
            const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
            if (nt != f->nfrom || nt <= 0) continue;
            int pcs[32], changed = 0;
            for (int k = 0; k < nt; k++) { pcs[k] = sq_table_col(p, tcols[k]); if (pcs[k] < 0) { nt = 0; break; } }
            if (nt <= 0) continue;
            for (int k = 0; k < nt; k++) { int isn = 0; if (sqval_cmp(&ovals[pcs[k]], &nvals[pcs[k]], &isn) != 0) changed = 1; }
            if (!changed) continue;
            int onull = 0; for (int k = 0; k < nt; k++) if (ovals[pcs[k]].t == SQ_NULL) onull = 1;
            if (onull) continue;
            for (int r = 0; r < c->nrow; r++) {
                SqRow *cr = c->rows[r]; if (!cr) continue;
                int match = 1;
                for (int k = 0; k < nt && match; k++) {
                    if (f->from[k] < 0 || f->from[k] >= c->ncol) { match = 0; break; }
                    const SqVal *cv = &cr->vals[f->from[k]];
                    if (cv->t == SQ_NULL) { match = 0; break; }
                    int isn = 0; if (sqval_cmp(cv, &ovals[pcs[k]], &isn) != 0) match = 0;
                }
                if (!match) continue;
                if (f->on_update == 2) { /* CASCADE */
                    for (int k = 0; k < nt; k++) {
                        int ci = f->from[k]; sqval_free(&cr->vals[ci]); sqval_copy(&cr->vals[ci], &nvals[pcs[k]]);
                    }
                } else if (f->on_update == 3) { /* SET NULL */
                    for (int k = 0; k < nt; k++) {
                        int ci = f->from[k]; sqval_free(&cr->vals[ci]); sqval_null(&cr->vals[ci]);
                        if (ci >= 0 && ci < c->ncol && c->cols[ci].notnull) {
                            char mb[256]; snprintf(mb, sizeof(mb), "NOT NULL constraint failed: %s.%s", c->name, c->cols[ci].name); sq_throw_sql(vm, mb); return 0;
                        }
                    }
                } else if (f->on_update == 4) { /* SET DEFAULT */
                    for (int k = 0; k < nt; k++) {
                        int ci = f->from[k]; if (ci < 0 || ci >= c->ncol) continue;
                        sqval_free(&cr->vals[ci]);
                        if (c->cols[ci].has_default) sqval_copy(&cr->vals[ci], &c->cols[ci].def);
                        else sqval_null(&cr->vals[ci]);
                    }
                    for (int k = 0; k < nt; k++) {
                        int ci = f->from[k];
                        if (ci >= 0 && ci < c->ncol && c->cols[ci].notnull && cr->vals[ci].t == SQ_NULL) {
                            char mb[256]; snprintf(mb, sizeof(mb), "NOT NULL constraint failed: %s.%s", c->name, c->cols[ci].name); sq_throw_sql(vm, mb); return 0;
                        }
                    }
                    if (!sq_fk_child_ok_pend(vm, db, c, f, cr->vals, p == sq_find_table(db, f->ref_table) ? pself : NULL, nvals)) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0; }
                } else {
                    if (sq_fk_def_f(db, f)) continue;
                    sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return 0;
                }
            }
        }
    }
    return 1;
}
static int sq_table_compile_checks(SqTable *t) {
    if (!t) return 1;
    for (int i = 0; i < t->nchecks; i++) {
        if (t->checks[i].ast) continue;
        const char *ex = t->checks[i].expr ? t->checks[i].expr : "";
        SqTokList tl; sq_tokenize(ex, &tl);
        if (tl.err) { sq_tok_free(&tl); return 0; }
        SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = ex; p.pos = 0;
        SqExpr *ast = sq_parse_expr(&p);
        int ok = ast && !p.err && sq_cur(&p)->kind == SQ_TK_EOF;
        sq_tok_free(&tl);
        if (!ok) { sq_expr_free(ast); return 0; }
        t->checks[i].ast = ast;
    }
    return 1;
}
static int sq_table_compile_generated(SqTable *t) {
    if (!t) return 1;
    for (int i = 0; i < t->ncol; i++) {
        if (!t->cols[i].generated) continue;
        if (t->cols[i].gen_ast) continue;
        const char *ex = t->cols[i].gen_expr ? t->cols[i].gen_expr : "";
        SqTokList tl; sq_tokenize(ex, &tl);
        if (tl.err) { sq_tok_free(&tl); return 0; }
        SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = ex; p.pos = 0;
        SqExpr *ast = sq_parse_expr(&p);
        int ok = ast && !p.err && sq_cur(&p)->kind == SQ_TK_EOF;
        sq_tok_free(&tl);
        if (!ok) { sq_expr_free(ast); return 0; }
        t->cols[i].gen_ast = ast;
    }
    return 1;
}
static int sq_gen_compute_row(VM *vm, SqDb *db, SqTable *t, SqVal *vals) {
    if (!t) return 1;
    int ng = 0;
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].generated) ng++;
    if (ng == 0) return 1;
    if (!sq_table_compile_generated(t)) { sq_throw_sql(vm, "malformed database schema (generated column)"); return 0; }
    int *done = (int *)sq_calloc((size_t)t->ncol, sizeof(int));
    int left = ng, guard = 0, ok = 1;
    SqRow rr; memset(&rr, 0, sizeof(rr)); rr.vals = vals;
    while (left > 0 && guard++ <= ng) {
        int progress = 0;
        for (int i = 0; i < t->ncol && ok; i++) {
            if (!t->cols[i].generated || done[i]) continue;
            SqExpr *ge = (SqExpr *)t->cols[i].gen_ast;
            int wait = 0, self = 0;
            for (int j = 0; j < t->ncol; j++) {
                if (j == i || !t->cols[j].generated || done[j]) continue;
                if (sq_check_expr_refs(ge, t->cols[j].name)) {
                    if (j == i) self = 1;
                    else wait = 1;
                    break;
                }
            }
            if (sq_check_expr_refs(ge, t->cols[i].name)) self = 1;
            if (self) { char m[260]; snprintf(m, sizeof(m), "generated column \"%s\" recursively references itself", t->cols[i].name); sq_throw_sql(vm, m); ok = 0; break; }
            if (wait) continue;
            SqEval gc; memset(&gc, 0, sizeof(gc)); gc.vm = vm; gc.db = db; gc.table = t; gc.alias = t->name; gc.row = &rr;
            SqVal nv; sqval_null(&nv);
            if (!sq_eval(&gc, ge, &nv)) { ok = 0; break; }
            sqval_free(&vals[i]); vals[i] = nv; sq_affinity(t->cols[i].type, &vals[i]);
            done[i] = 1; left--; progress = 1;
        }
        if (!ok) break;
        if (!progress && left > 0) { sq_throw_sql(vm, "generated column cycle detected"); ok = 0; break; }
    }
    free(done);
    return ok;
}
static int sq_check_table_row(VM *vm, SqDb *db, SqTable *t, SqVal *vals, const char **label) {
    *label = NULL;
    if (!t || t->nchecks == 0) return 1;
    if (!sq_table_compile_checks(t)) { sq_throw_sql(vm, "malformed database schema (CHECK expression)"); return -1; }
    SqRow row; memset(&row, 0, sizeof(row)); row.vals = vals;
    SqEval ck; memset(&ck, 0, sizeof(ck)); ck.vm = vm; ck.db = db; ck.table = t; ck.alias = t->name; ck.row = &row;
    for (int i = 0; i < t->nchecks; i++) {
        SqVal v; sqval_null(&v);
        if (!sq_eval(&ck, (SqExpr *)t->checks[i].ast, &v)) { sqval_free(&v); return -1; }
        int bad = (v.t != SQ_NULL && !sqval_truth(&v));
        sqval_free(&v);
        if (bad) {
            *label = (t->checks[i].name && t->checks[i].name[0]) ? t->checks[i].name : (t->checks[i].expr ? t->checks[i].expr : "");
            return 0;
        }
    }
    return 1;
}
static int sq_strict_check_row(VM *vm, SqTable *t, SqVal *vals) {
    if (!t || !t->strict) return 1;
    for (int ci = 0; ci < t->ncol; ci++) {
        SqCol *c = &t->cols[ci];
        SqVal *v = &vals[ci];
        if (v->t == SQ_NULL) continue;
        const char *ty = c->type ? c->type : "";
        if (!strcasecmp(ty, "ANY")) continue;
        if (!strcasecmp(ty, "INT") || !strcasecmp(ty, "INTEGER")) {
            if (v->t != SQ_INT) goto bad;
        } else if (!strcasecmp(ty, "REAL")) {
            if (v->t == SQ_INT) { double d = (double)v->i; sqval_free(v); sqval_real(v, d); }
            else if (v->t == SQ_TEXT && v->s) {
                char *ep = NULL; errno = 0; double d = strtod(v->s, &ep);
                if (!(ep && ep != v->s && *ep == 0 && errno != ERANGE)) goto bad;
                sqval_free(v); sqval_real(v, d);
            } else if (v->t != SQ_REAL) goto bad;
        } else if (!strcasecmp(ty, "TEXT")) {
            if (v->t != SQ_TEXT) goto bad;
        } else if (!strcasecmp(ty, "BLOB")) {
            if (v->t != SQ_BLOB) goto bad;
        }
        continue;
bad:;
        char m[240];
        snprintf(m, sizeof(m), "cannot store %s value in %s column %s.%s", sq_val_type_name(v), ty, t->name, c->name ? c->name : "");
        sq_throw_sql(vm, m); return 0;
    }
    return 1;
}
static int sq_int_pk_col(SqTable *t) {
    if (t->wr) return -1;
    if (t->ncons > 0) {
        for (int i = 0; i < t->ncons; i++) {
            if (!t->cons[i].is_pk) continue;
            if (t->cons[i].ncols != 1) return -1;
            int ci = t->cons[i].cols[0];
            if (ci >= 0 && ci < t->ncol && t->cols[ci].type && !strcasecmp(t->cols[ci].type, "INTEGER") && !t->cols[ci].pk_desc) return ci;
            return -1;
        }
        return -1;
    }
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].pk && t->cols[i].type && strcasestr(t->cols[i].type, "INT") && !t->cols[i].pk_desc) return i;
    return -1;
}
static int sq_row_conflict_ex(SqTable *t, int skip_idx, SqVal *vals, int *which_col, int *which_cons) {
    if (which_cons) *which_cons = -1;
    if (t->ncons > 0) {
        for (int q = 0; q < t->ncons; q++) {
            SqTableCons *cs = &t->cons[q];
            int has_null = 0;
            for (int k = 0; k < cs->ncols; k++) { int ci = cs->cols[k]; if (ci < 0 || ci >= t->ncol || vals[ci].t == SQ_NULL) { has_null = 1; break; } }
            if (has_null) continue;
            for (int r = 0; r < t->nrow; r++) {
                if (r == skip_idx || !t->rows[r]) continue;
                int same = 1;
                for (int k = 0; k < cs->ncols; k++) {
                    int ci = cs->cols[k];
                    int isn = 0;
                    if (sqval_cmp_coll(&vals[ci], &t->rows[r]->vals[ci], &isn, t->cols[ci].coll) != 0 || isn) { same = 0; break; }
                }
                if (same) {
                    if (which_col) *which_col = cs->ncols > 0 ? cs->cols[0] : -1;
                    if (which_cons) *which_cons = q;
                    return r;
                }
            }
        }
        return -1;
    }
    for (int i = 0; i < t->ncol; i++) {
        if (!t->cols[i].pk && !t->cols[i].unique) continue;
        if (vals[i].t == SQ_NULL) continue;
        for (int r = 0; r < t->nrow; r++) {
            if (r == skip_idx) continue;
            int isn = 0; int c = sqval_cmp_coll(&vals[i], &t->rows[r]->vals[i], &isn, t->cols[i].coll);
            if (!isn && c == 0) { if (which_col) *which_col = i; return r; }
        }
    }
    return -1;
}
static int sq_row_conflict(SqTable *t, int skip_idx, SqVal *vals, int *which_col) {
    return sq_row_conflict_ex(t, skip_idx, vals, which_col, NULL);
}
static char *sq_conflict_error(SqTable *t, SqVal *vals, int skip_idx) {
    int which = -1, q = -1;
    int r = sq_row_conflict_ex(t, skip_idx, vals, &which, &q);
    if (r < 0) return NULL;
    Buf b; buf_init(&b); buf_append(&b, "UNIQUE constraint failed: ");
    if (q >= 0 && q < t->ncons) {
        SqTableCons *cs = &t->cons[q];
        for (int k = 0; k < cs->ncols; k++) {
            if (k) buf_append(&b, ", ");
            int ci = cs->cols[k];
            buf_append(&b, t->name); buf_putc(&b, '.');
            buf_append(&b, (ci >= 0 && ci < t->ncol && t->cols[ci].name) ? t->cols[ci].name : "rowid");
        }
    } else {
        buf_append(&b, t->name); buf_putc(&b, '.');
        buf_append(&b, (which >= 0 && which < t->ncol && t->cols[which].name) ? t->cols[which].name : "rowid");
    }
    return buf_take(&b);
}
static void sq_row_unlink(SqTable *t, int idx) {
    sq_row_free(t->rows[idx], t->ncol);
    for (int j = idx; j + 1 < t->nrow; j++) t->rows[j] = t->rows[j + 1];
    t->nrow--;
}
static char *sq_expr_label(SqExpr *e, const char *alias);
static char *sq_table_db_dup(SqTable *t, int ci);
static void sq_stmt_label_append(Buf *b, struct SqStmt *s) {
    if (!s) return;
    if (s->kind == ST_SELECT && s->is_values) {
        buf_append(b, "VALUES");
        for (int r = 0; r < s->nirows; r++) {
            buf_putc(b, '(');
            for (int c = 0; c < s->irow_n[r]; c++) {
                if (c) buf_putc(b, ',');
                char *al = sq_expr_label(s->iexprs[r][c], NULL); buf_append(b, al); free(al);
            }
            buf_putc(b, ')');
            if (r + 1 < s->nirows) buf_putc(b, ',');
        }
    } else if (s->kind == ST_SELECT) {
        buf_append(b, "SELECT");
    }
}
static char *sq_expr_label(SqExpr *e, const char *alias) {
    if (alias && *alias) return xstrdup(alias);
    if (!e) return xstrdup("");
    if (e->src_text && *e->src_text && e->kind != EX_COL) return xstrdup(e->src_text);
    if (e->coll) {
        SqExpr tmp = *e; tmp.coll = NULL;
        char *base = sq_expr_label(&tmp, NULL);
        Buf b; buf_init(&b); buf_append(&b, base); buf_append(&b, " COLLATE "); buf_append(&b, e->coll);
        free(base); char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_COL && e->name) return xstrdup(e->name);
    if (e->kind == EX_FUNC && e->name) {
        Buf b; buf_init(&b); buf_append(&b, e->name); buf_putc(&b, '(');
        if (e->distinct) buf_append(&b, "DISTINCT ");
        for (int i = 0; i < e->nargs; i++) {
            if (i) buf_putc(&b, ',');
            char *al = sq_expr_label(e->args[i], NULL);
            buf_append(&b, al); free(al);
        }
        buf_putc(&b, ')');
        if (e->filter) {
            buf_append(&b, " FILTER (WHERE ");
            char *fl = sq_expr_label(e->filter, NULL); buf_append(&b, fl); free(fl);
            buf_append(&b, ")");
        }
        if (e->is_window && e->wlabel) { buf_putc(&b, ' '); buf_append(&b, e->wlabel); }
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_STAR) return xstrdup("*");
    if (e->kind == EX_IN) {
        Buf b; buf_init(&b);
        char *la = sq_expr_label(e->a, NULL); buf_append(&b, la); free(la);
        buf_append(&b, e->neg ? " NOT IN " : " IN ");
        buf_putc(&b, '(');
        if (e->subquery) sq_stmt_label_append(&b, e->subquery);
        else {
            for (int i = 0; i < e->nargs; i++) { if (i) buf_putc(&b, ','); char *al = sq_expr_label(e->args[i], NULL); buf_append(&b, al); free(al); }
        }
        buf_putc(&b, ')');
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_ROW) {
        Buf b; buf_init(&b); buf_putc(&b, '(');
        for (int i = 0; i < e->nargs; i++) { if (i) buf_putc(&b, ','); char *al = sq_expr_label(e->args[i], NULL); buf_append(&b, al); free(al); }
        buf_putc(&b, ')'); char *r = (char *)buf_take(&b); return r ? r : xstrdup("()");
    }
    if (e->kind == EX_PARAM) {
        if (e->has_name && e->name && *e->name) { Buf b; buf_init(&b); if (e->param_prefix) buf_putc(&b, e->param_prefix); buf_append(&b, e->name); char *r = (char *)buf_take(&b); return r ? r : xstrdup("?"); }
        return xstrdup("?");
    }
    if (e->kind == EX_LIT) {
        if (e->lit.t == SQ_NULL) return xstrdup("NULL");
        if (e->lit.t == SQ_TEXT) {
            Buf b; buf_init(&b); buf_putc(&b, '\'');
            for (int i = 0; i < e->lit.len; i++) { buf_putc(&b, e->lit.s[i]); if (e->lit.s[i] == '\'') buf_putc(&b, '\''); }
            buf_putc(&b, '\''); char *r = (char *)buf_take(&b); return r ? r : xstrdup("''");
        }
        if (e->lit.t == SQ_BLOB) {
            Buf b; buf_init(&b); buf_append(&b, "X'"); static const char hx[] = "0123456789ABCDEF";
            for (int i = 0; i < e->lit.len; i++) { unsigned c = e->lit.b[i]; buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); }
            buf_putc(&b, '\''); char *r = (char *)buf_take(&b); return r ? r : xstrdup("X''");
        }
        return sqval_text_dup(&e->lit);
    }
    if (e->kind == EX_UNARY && e->op == SQ_OP_NEG) {
        char *al = sq_expr_label(e->a, NULL); Buf b; buf_init(&b); buf_putc(&b, '-'); buf_append(&b, al); free(al);
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("-");
    }
    if (e->kind == EX_CAST && e->name) {
        char *al = sq_expr_label(e->a, NULL); Buf b; buf_init(&b); buf_append(&b, "CAST("); buf_append(&b, al); buf_append(&b, " AS "); buf_append(&b, e->name); buf_putc(&b, ')'); free(al);
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_IS && e->a && e->b) {
        Buf b; buf_init(&b); char *la = sq_expr_label(e->a, NULL), *lb = sq_expr_label(e->b, NULL);
        buf_append(&b, la); buf_append(&b, e->neg ? " IS NOT " : " IS "); buf_append(&b, lb); free(la); free(lb);
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_BETWEEN && e->a && e->b && e->c) {
        Buf b; buf_init(&b); char *la = sq_expr_label(e->a, NULL), *lb = sq_expr_label(e->b, NULL), *lc = sq_expr_label(e->c, NULL);
        buf_append(&b, la); buf_append(&b, e->neg ? " NOT BETWEEN " : " BETWEEN "); buf_append(&b, lb); buf_append(&b, " AND "); buf_append(&b, lc);
        free(la); free(lb); free(lc); char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    if (e->kind == EX_BINARY && e->a && e->b) {
        const char *op = "?";
        switch (e->op) { case SQ_OP_EQ: op = "="; break; case SQ_OP_NE: op = "<>"; break; case SQ_OP_LT: op = "<"; break; case SQ_OP_LE: op = "<="; break; case SQ_OP_GT: op = ">"; break; case SQ_OP_GE: op = ">="; break; case SQ_OP_ADD: op = "+"; break; case SQ_OP_SUB: op = "-"; break; case SQ_OP_MUL: op = "*"; break; case SQ_OP_DIV: op = "/"; break; case SQ_OP_MOD: op = "%"; break; case SQ_OP_CONCAT: op = "||"; break; case SQ_OP_AND: op = " AND "; break; case SQ_OP_OR: op = " OR "; break; }
        char rowop[16];
        if (e->a->kind == EX_ROW || e->b->kind == EX_ROW || e->a->kind == EX_SUBQUERY || e->b->kind == EX_SUBQUERY) {
            if (e->op >= SQ_OP_EQ && e->op <= SQ_OP_GE) { snprintf(rowop, sizeof(rowop), " %s ", op); op = rowop; }
        }
        char *la = sq_expr_label(e->a, NULL), *lb = sq_expr_label(e->b, NULL); Buf b; buf_init(&b); buf_append(&b, la); buf_append(&b, op); buf_append(&b, lb); free(la); free(lb);
        char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
    }
    return xstrdup("expr");
}
static int sq_ret_init(SqTable *t, SqStmt *s, SqResult *res) {
    memset(res, 0, sizeof(*res));
    for (int i = 0; i < s->nitems; i++) {
        SqExpr *e = s->items[i].e;
        if (e && e->kind == EX_STAR) {
            for (int ci = 0; ci < t->ncol; ci++) {
                res->names = (char **)xrealloc(res->names, sizeof(char *) * (size_t)(res->ncol + 1));
                res->names[res->ncol++] = xstrdup(t->cols[ci].name ? t->cols[ci].name : "");
            }
        } else {
            res->names = (char **)xrealloc(res->names, sizeof(char *) * (size_t)(res->ncol + 1));
            if (!(s->items[i].alias && s->items[i].alias[0]) && e && e->kind == EX_COL && e->name && !t->wr && sq_table_col(t, e->name) < 0 && sq_is_rowid_name(e->name)) {
                int rac = sq_rowid_alias_col(t);
                res->names[res->ncol++] = xstrdup(rac >= 0 && t && rac < t->ncol ? t->cols[rac].name : "rowid");
            } else {
                res->names[res->ncol++] = sq_expr_label(e, s->items[i].alias);
            }
        }
    }
    res->tables = (char **)sq_calloc((size_t)(res->ncol ? res->ncol : 1), sizeof(char *));
    res->types = (char **)sq_calloc((size_t)(res->ncol ? res->ncol : 1), sizeof(char *));
    res->columns = (char **)sq_calloc((size_t)(res->ncol ? res->ncol : 1), sizeof(char *));
    return 1;
}
static int sq_ret_row(SqEval *ctx, SqTable *t, SqStmt *s, SqResult *res) {
    SqVal *row = (SqVal *)sq_calloc((size_t)(res->ncol ? res->ncol : 1), sizeof(SqVal));
    int k = 0;
    for (int i = 0; i < s->nitems; i++) {
        SqExpr *e = s->items[i].e;
        if (e && e->kind == EX_STAR) {
            for (int ci = 0; ci < t->ncol; ci++) {
                if (ctx->row) sqval_copy(&row[k], &ctx->row->vals[ci]); else sqval_null(&row[k]);
                k++;
            }
        } else {
            if (!sq_eval(ctx, e, &row[k])) {
                for (int j = 0; j < k; j++) sqval_free(&row[j]);
                free(row); return 0;
            }
            k++;
        }
    }
    res->rows = (SqVal **)xrealloc(res->rows, sizeof(SqVal *) * (size_t)(res->nrow + 1));
    res->rows[res->nrow++] = row;
    return 1;
}
typedef struct { char *name, *table, *type, *column, *database; SqExpr *e; int owned_expr; } SqOutCol;
typedef struct { SqVal *vals; SqVal *okeys; } SqOutRow;
typedef struct { SqRow **rows; int n, cap; SqVal *keys; } SqGroup;
typedef struct { SqOutRow **p; int n; } SqSortCtx;
static SqOrder *g_sq_sort_order = NULL;
static int g_sq_sort_norder = 0;
static int sq_order_val_cmp(const SqVal *a, const SqVal *b, const SqOrder *o) {
    int an = a->t == SQ_NULL, bn = b->t == SQ_NULL;
    if (an || bn) {
        if (an && bn) return 0;
        int first = o->nulls == 1 ? 1 : (o->nulls == 2 ? 0 : !o->desc);
        if (an) return first ? -1 : 1;
        return first ? 1 : -1;
    }
    int isn = 0; int c = sqval_cmp_coll(a, b, &isn, o->coll);
    if (o->desc) c = -c;
    return c;
}
static int sq_sort_cmp(const void *pa, const void *pb) {
    SqOutRow *a = *(SqOutRow *const *)pa, *b = *(SqOutRow *const *)pb;
    for (int i = 0; i < g_sq_sort_norder; i++) {
        int c = sq_order_val_cmp(&a->okeys[i], &b->okeys[i], &g_sq_sort_order[i]);
        if (c) return c;
    }
    return 0;
}
static int sq_order_alias_index(SqStmt *s, SqOutCol *cols, int ncol, SqExpr *oe, int *out_idx) {
    if (!oe) return 0;
    if (oe->kind == EX_LIT && oe->lit.t == SQ_INT) { long long k = oe->lit.i; if (k >= 1 && k <= ncol) { *out_idx = (int)k - 1; return 1; } }
    if (oe->kind == EX_COL && !oe->table && oe->name) {
        for (int i = 0; i < ncol; i++) if (cols[i].name && !strcasecmp(cols[i].name, oe->name)) { *out_idx = i; return 1; }
    }
    (void)s;
    return 0;
}
static void sq_join_meta_free(unsigned char **h, int **ul, int **ur) {
    for (int i = 0; i < 16; i++) { free(h[i]); free(ul[i]); free(ur[i]); }
}
static int sq_exec_select(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res) {
    SqTable *tbl = s->table ? sq_find_table(db, s->table) : NULL;
    if (s->table && !tbl) { char m[240]; snprintf(m, sizeof(m), "no such table: %s", s->table); sq_throw_sql(vm, m); return 0; }
    if (tbl && tbl->vocab && !sq_vocab_refresh(db, tbl, vm)) return 0;
    SqTable *src_tables[16]; const char *src_aliases[16]; int src_offsets[16]; int ns = 0;
    int joined = s->njoins > 0;
    if (joined) {
        if (!tbl) { sq_throw_sql(vm, "no tables specified"); return 0; }
        src_tables[ns] = tbl; src_aliases[ns] = s->alias ? s->alias : sq_name_local(tbl->name); src_offsets[ns] = 0; ns++;
        int off = tbl->ncol;
        for (int ji = 0; ji < s->njoins; ji++) {
            SqTable *jt = sq_find_table(db, s->joins[ji].table);
            if (!jt) { char m[240]; snprintf(m, sizeof(m), "no such table: %s", s->joins[ji].table); sq_throw_sql(vm, m); return 0; }
            if (jt->vocab && !sq_vocab_refresh(db, jt, vm)) return 0;
            if (ns >= 16) { sq_throw_sql(vm, "at most 16 tables in a join"); return 0; }
            src_tables[ns] = jt; src_aliases[ns] = s->joins[ji].alias ? s->joins[ji].alias : sq_name_local(jt->name); src_offsets[ns] = off; off += jt->ncol; ns++;
        }
    }
    unsigned char *jm_hidden[16] = {0}; int *jm_uli[16] = {0}; int *jm_uri[16] = {0}; int jm_nu[16] = {0};
    if (joined) {
        for (int si = 0; si < ns; si++) {
            jm_hidden[si] = (unsigned char *)sq_calloc((size_t)(src_tables[si]->ncol > 0 ? src_tables[si]->ncol : 1), 1);
            jm_uli[si] = (int *)sq_calloc((size_t)(src_tables[si]->ncol + 17), sizeof(int));
            jm_uri[si] = (int *)sq_calloc((size_t)(src_tables[si]->ncol + 17), sizeof(int));
        }
        for (int ji = 0; ji < s->njoins; ji++) {
            SqJoin *jj = &s->joins[ji];
            SqTable *jt = src_tables[ji + 1];
            int roff = src_offsets[ji + 1];
            if (jj->natural) {
                for (int ci = 0; ci < jt->ncol; ci++) {
                    int lsi = -1, lci = -1, amb = 0;
                    for (int si = 0; si <= ji; si++) {
                        int c = sq_table_col(src_tables[si], jt->cols[ci].name);
                        if (c >= 0 && !jm_hidden[si][c]) { if (lsi >= 0) amb = 1; else { lsi = si; lci = c; } }
                    }
                    if (lsi >= 0 && !amb) { jm_uli[ji][jm_nu[ji]] = src_offsets[lsi] + lci; jm_uri[ji][jm_nu[ji]] = roff + ci; jm_nu[ji]++; jm_hidden[ji + 1][ci] = 1; }
                }
            } else if (jj->has_using) {
                for (int ui = 0; ui < jj->nusing; ui++) {
                    const char *cn = jj->using_cols[ui];
                    int rci = sq_table_col(jt, cn);
                    int lsi = -1, lci = -1, amb = 0;
                    for (int si = 0; si <= ji; si++) {
                        int c = sq_table_col(src_tables[si], cn);
                        if (c >= 0 && !jm_hidden[si][c]) { if (lsi >= 0) amb = 1; else { lsi = si; lci = c; } }
                    }
                    if (rci < 0 || lsi < 0) {
                        char em[240]; snprintf(em, sizeof(em), "cannot join using column %s - column not present in both tables", cn);
                        sq_join_meta_free(jm_hidden, jm_uli, jm_uri); sq_throw_sql(vm, em); return 0;
                    }
                    if (amb) {
                        char em[240]; snprintf(em, sizeof(em), "ambiguous column name: %s", cn);
                        sq_join_meta_free(jm_hidden, jm_uli, jm_uri); sq_throw_sql(vm, em); return 0;
                    }
                    jm_uli[ji][jm_nu[ji]] = src_offsets[lsi] + lci; jm_uri[ji][jm_nu[ji]] = roff + rci; jm_nu[ji]++; jm_hidden[ji + 1][rci] = 1;
                }
            }
        }
    }
    /* helper resolve column in sources */
    int (*dummy)(void) = NULL; (void)dummy;
    /* expand select list */
    SqOutCol *cols = NULL; int ncol = 0;
    for (int i = 0; i < s->nitems; i++) {
        SqExpr *e = s->items[i].e;
        if (!e) continue;
        if (e->kind == EX_STAR) {
            if (!tbl) { free(cols); sq_throw_sql(vm, "no tables specified"); return 0; }
            int s0 = 0, s1 = joined ? ns : 1;
            for (int si = s0; si < s1; si++) {
                SqTable *st = joined ? src_tables[si] : tbl;
                const char *sa = joined ? src_aliases[si] : s->alias;
                if (e->table && strcasecmp(e->table, st->name) && (!sa || strcasecmp(e->table, sa))) continue;
                for (int ci = 0; ci < st->ncol; ci++) {
                    if (joined && !e->table && jm_hidden[si][ci]) continue;
                    cols = (SqOutCol *)xrealloc(cols, sizeof(SqOutCol) * (size_t)(ncol + 1));
                    memset(&cols[ncol], 0, sizeof(SqOutCol));
                    SqExpr *ne = sq_expr_new(EX_COL); ne->name = xstrdup(st->cols[ci].name);
                    if (joined) { ne->table = xstrdup(sa); ne->star_merge = 1; }
                    cols[ncol].name = xstrdup(st->cols[ci].name);
                    cols[ncol].table = sq_dup_str(st->col_orig_tables ? st->col_orig_tables[ci] : st->name);
                    {
                        int vsyn = !strncmp(st->name ? st->name : "", "__view_", 7);
                        int vexpr = vsyn && st->col_orig_columns && !st->col_orig_columns[ci];
                        cols[ncol].type = (vexpr && (!st->cols[ci].type || !st->cols[ci].type[0])) ? NULL : xstrdup(st->cols[ci].type ? st->cols[ci].type : "");
                    }
                    cols[ncol].column = sq_dup_str(st->col_orig_columns ? st->col_orig_columns[ci] : st->cols[ci].name);
                    cols[ncol].database = sq_table_db_dup(st, ci);
                    cols[ncol].e = ne; cols[ncol].owned_expr = 1; ncol++;
                }
            }
            if (ncol == 0 && e->table) { sq_join_meta_free(jm_hidden, jm_uli, jm_uri); free(cols); sq_throw_sql(vm, "no such table"); return 0; }
            continue;
        }
        cols = (SqOutCol *)xrealloc(cols, sizeof(SqOutCol) * (size_t)(ncol + 1));
        memset(&cols[ncol], 0, sizeof(SqOutCol));
        cols[ncol].e = e;
        int fsi = -1, fci = -1, amb = 0, p_rowid = 0;
        int trig_alias = (e->kind == EX_COL && e->table && (!strcasecmp(e->table, "new") || !strcasecmp(e->table, "old")));
        if (e->kind == EX_COL && !trig_alias) {
            if (joined) {
                int pfsi = -1, pfci = -1, pamb = 0;
                for (int si = 0; si < ns; si++) {
                    SqTable *st = src_tables[si];
                    if (e->table && strcasecmp(e->table, src_aliases[si])) continue;
                    int ci = sq_table_col(st, e->name);
                    if (ci >= 0 && !e->table && jm_hidden[si][ci]) ci = -1;
                    if (ci >= 0) { if (fsi >= 0 && fsi != si) amb = 1; fsi = si; fci = ci; }
                }
                if (fsi < 0 && !amb) {
                    for (int si = 0; si < ns; si++) {
                        SqTable *st = src_tables[si];
                        if (e->table && strcasecmp(e->table, src_aliases[si])) continue;
                        if (!st->wr && sq_is_rowid_name(e->name)) { if (pfsi >= 0 && pfsi != si) pamb = 1; pfsi = si; pfci = -2; }
                    }
                    if (pamb) { amb = 1; fsi = -1; fci = -1; }
                    else if (pfsi >= 0) { fsi = pfsi; fci = pfci; p_rowid = 1; }
                }
            } else if (tbl) {
                if (e->table && strcasecmp(e->table, s->alias ? s->alias : sq_name_local(tbl->name))) fsi = -1;
                else { fsi = 0; fci = sq_table_col(tbl, e->name); if (fci < 0 && !tbl->wr && sq_is_rowid_name(e->name)) { fci = -2; p_rowid = 1; } }
            }
        }
        int fts_hidden = 0;
        if (e->kind == EX_COL && !trig_alias && !amb && e->name && (joined || tbl)) {
            if (!joined) { if (tbl && tbl->fts && sq_table_col(tbl, e->name) < 0 && (!strcasecmp(e->name, "rank") || !strcasecmp(e->name, "table"))) { fsi = 0; fci = -3; fts_hidden = 1; } }
            else if (fsi < 0) {
                for (int si = 0; si < ns; si++) {
                    SqTable *st = src_tables[si];
                    if (e->table && strcasecmp(e->table, src_aliases[si])) continue;
                    if (st && st->fts && sq_table_col(st, e->name) < 0 && (!strcasecmp(e->name, "rank") || !strcasecmp(e->name, "table"))) { fsi = si; fci = -3; fts_hidden = 1; break; }
                }
            }
        }
        if (e->kind == EX_COL && !trig_alias && (joined || tbl) && !fts_hidden && (fsi < 0 || (fci < 0 && !p_rowid) || amb)) {
            int can_outer = !amb && g_sq_eval_outer && !(e->table && fsi >= 0 && fci < 0);
            if (!can_outer) {
                char m[240];
                if (amb) snprintf(m, sizeof(m), "ambiguous column name: %s", e->name ? e->name : "");
                else if (e->table && e->name) snprintf(m, sizeof(m), "no such column: %s.%s", e->table, e->name);
                else snprintf(m, sizeof(m), "no such column: %s", e->name ? e->name : "");
                for (int k = 0; k < ncol; k++) { free(cols[k].name); free(cols[k].table); free(cols[k].type); free(cols[k].column); free(cols[k].database); if (cols[k].owned_expr) sq_expr_free(cols[k].e); }
                free(cols); sq_join_meta_free(jm_hidden, jm_uli, jm_uri); sq_throw_sql(vm, m); return 0;
            }
        }
        if (e->kind == EX_COL && fsi >= 0 && (fci >= 0 || p_rowid)) {
            SqTable *st = joined ? src_tables[fsi] : tbl;
            cols[ncol].name = sq_expr_label(e, s->items[i].alias);
            int rac = p_rowid ? sq_rowid_alias_col(st) : -1;
            if (p_rowid && !(s->items[i].alias && s->items[i].alias[0])) {
                free(cols[ncol].name); cols[ncol].name = xstrdup(rac >= 0 && rac < st->ncol ? st->cols[rac].name : "rowid");
            }
            cols[ncol].table = sq_dup_str(p_rowid ? st->name : (st->col_orig_tables ? st->col_orig_tables[fci] : st->name));
            {
                int vsyn = !strncmp(st->name ? st->name : "", "__view_", 7);
                int vexpr = vsyn && st->col_orig_columns && !st->col_orig_columns[fci];
                cols[ncol].type = xstrdup(p_rowid ? "INTEGER" : ((vexpr && (!st->cols[fci].type || !st->cols[fci].type[0])) ? "" : (st->cols[fci].type ? st->cols[fci].type : "")));
                if (!p_rowid && vexpr && (!st->cols[fci].type || !st->cols[fci].type[0])) { free(cols[ncol].type); cols[ncol].type = NULL; }
            }
            cols[ncol].column = sq_dup_str(p_rowid ? (rac >= 0 && rac < st->ncol ? st->cols[rac].name : "rowid") : (st->col_orig_columns ? st->col_orig_columns[fci] : st->cols[fci].name));
            cols[ncol].database = p_rowid ? sq_table_db_dup(st, -1) : sq_table_db_dup(st, fci);
        } else {
            cols[ncol].name = sq_expr_label(e, s->items[i].alias);
            cols[ncol].table = NULL; cols[ncol].type = NULL; cols[ncol].column = NULL;
        }
        ncol++;
    }
    int anyagg = 0;
    for (int i = 0; i < ncol; i++) if (sq_expr_has_agg(db, cols[i].e)) anyagg = 1;
    if (sq_expr_has_agg(db, s->having)) anyagg = 1;
    for (int i = 0; i < s->norder && !anyagg; i++) if (sq_expr_has_agg(db, s->order[i].e)) anyagg = 1;
    SqRow **filtered = NULL; int nf = 0, fcap = 0;
    SqRow **extrows = NULL; int extn = 0;
    struct SqWinCol *wincols = NULL; int nwin = 0;
    SqGroup *groups = NULL; int ng = 0, gcap = 0;
    SqExpr **gexpr = NULL;
    SqEval ctx; memset(&ctx, 0, sizeof(ctx));
    ctx.vm = vm; ctx.db = db; ctx.bind = bind; ctx.outer = g_sq_eval_outer; ctx.table = tbl; ctx.alias = s->alias ? s->alias : (tbl ? sq_name_local(tbl->name) : NULL);
    if (joined) { ctx.nsources = ns; for (int si = 0; si < ns; si++) { ctx.tables[si] = src_tables[si]; ctx.aliases[si] = src_aliases[si]; ctx.offsets[si] = src_offsets[si]; ctx.hidden[si] = jm_hidden[si]; }
        for (int ji = 0; ji < s->njoins; ji++) if ((s->joins[ji].right || s->joins[ji].full) && jm_nu[ji] > 0) {
            for (int u = 0; u < jm_nu[ji] && ctx.nmerge < 64; u++) { ctx.mleft[ctx.nmerge] = jm_uli[ji][u]; ctx.mright[ctx.nmerge] = jm_uri[ji][u]; ctx.nmerge++; }
        }
    }
    int totalcols = 0;
    if (joined) for (int si = 0; si < ns; si++) { totalcols += src_tables[si]->ncol; sq_fts_sort_rows(src_tables[si]); }
    else if (tbl) sq_fts_sort_rows(tbl);
    if (!tbl) {
        fcap = 1; filtered = (SqRow **)xmalloc(sizeof(SqRow *));
        SqVal w; if (s->where) { if (!sq_eval(&ctx, s->where, &w)) goto fail; int tr = sqval_truth(&w); sqval_free(&w); if (tr) filtered[nf++] = NULL; }
        else filtered[nf++] = NULL;
    } else if (!joined) {
        if (tbl->fts && tbl->fts_content && tbl->fts_content[0] && !sq_expr_has_match(s->where)) {
            SqTable *ct = sq_fts_ext_ct(db, tbl);
            if (!ct) { char mm[260]; snprintf(mm, sizeof(mm), "no such table: main.%s", tbl->fts_content); sq_throw_sql(vm, mm); goto fail; }
            int erc = sq_fts_ext_rid_col(ct, tbl);
            if (erc == -1) { const char *nm = (tbl->fts_content_rowid && tbl->fts_content_rowid[0]) ? tbl->fts_content_rowid : "rowid"; char mm[260]; snprintf(mm, sizeof(mm), "no such column: T.%s", nm); sq_throw_sql(vm, mm); goto fail; }
            int *emap = (int *)xmalloc(sizeof(int) * (size_t)(tbl->ncol ? tbl->ncol : 1));
            for (int i = 0; i < tbl->ncol; i++) {
                emap[i] = sq_fts_ext_col(ct, tbl, i);
                if (emap[i] < 0) { char mm[260]; snprintf(mm, sizeof(mm), "no such column: T.%s", tbl->cols[i].name ? tbl->cols[i].name : ""); free(emap); sq_throw_sql(vm, mm); goto fail; }
            }
            extrows = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)(ct->nrow > 0 ? ct->nrow : 1));
            fcap = ct->nrow > 0 ? ct->nrow : 1;
            filtered = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)fcap);
            for (int ri = 0; ri < ct->nrow; ri++) {
                SqRow *cr = ct->rows[ri]; if (!cr) continue;
                SqRow *nr = sq_row_new(tbl->ncol);
                nr->rowid = sq_fts_ext_rowid(ct, erc, cr);
                for (int ci = 0; ci < tbl->ncol; ci++) sqval_copy(&nr->vals[ci], &cr->vals[emap[ci]]);
                ctx.row = nr; ctx.grows = NULL; ctx.ngrows = 0;
                if (s->where) {
                    SqVal w; if (!sq_eval(&ctx, s->where, &w)) { free(emap); sq_row_free(nr, tbl->ncol); goto fail; }
                    int tr = sqval_truth(&w); sqval_free(&w);
                    if (!tr) { sq_row_free(nr, tbl->ncol); continue; }
                }
                extrows[extn++] = nr;
                filtered[nf++] = nr;
            }
            free(emap);
        } else {
        fcap = tbl->nrow > 0 ? tbl->nrow : 1;
        filtered = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)fcap);
        for (int ri = 0; ri < tbl->nrow; ri++) {
            ctx.row = tbl->rows[ri]; ctx.grows = NULL; ctx.ngrows = 0;
            if (s->where) {
                SqVal w; if (!sq_eval(&ctx, s->where, &w)) goto fail;
                int tr = sqval_truth(&w); sqval_free(&w);
                if (!tr) continue;
            }
            if (nf + 1 > fcap) { fcap = fcap ? fcap * 2 : 16; filtered = (SqRow **)xrealloc(filtered, sizeof(SqRow *) * (size_t)fcap); }
            filtered[nf++] = tbl->rows[ri];
        }
        }
    } else {
        /* build joined combinations iteratively */
        SqRow **cur = NULL; int ncur = 0, ccap = 0;
        for (int ri = 0; ri < tbl->nrow; ri++) {
            SqRow *r = sq_row_new(totalcols);
            sq_row_join_rowids(r, ns);
            r->jrowids[0] = sq_row_rowid(tbl, tbl->rows[ri]); r->jrowid_mask = 1u;
            for (int ci = 0; ci < tbl->ncol; ci++) sqval_copy(&r->vals[ci], &tbl->rows[ri]->vals[ci]);
            if (ncur + 1 > ccap) { ccap = ccap ? ccap * 2 : 16; cur = (SqRow **)xrealloc(cur, sizeof(SqRow *) * (size_t)ccap); }
            cur[ncur++] = r;
        }
        for (int ji = 0; ji < s->njoins; ji++) {
            SqTable *jt = src_tables[ji + 1];
            int off = src_offsets[ji + 1];
            SqRow **nxt = NULL; int nnxt = 0, ncap = 0;
            int jrgt = s->joins[ji].right || s->joins[ji].full;
            unsigned char *rmatched = jrgt ? (unsigned char *)xmalloc((size_t)(jt->nrow > 0 ? jt->nrow : 1)) : NULL;
            if (rmatched) memset(rmatched, 0, (size_t)(jt->nrow > 0 ? jt->nrow : 1));
            for (int ci = 0; ci < ncur; ci++) {
                int matched = 0;
                for (int ri = 0; ri < jt->nrow; ri++) {
                    SqRow *nr = sq_row_new(totalcols);
                    sq_row_join_rowids(nr, ns);
                    if (cur[ci]->jrowids) for (int k = 0; k < ns && k < cur[ci]->njrowids; k++) nr->jrowids[k] = cur[ci]->jrowids[k];
                    nr->jrowid_mask = cur[ci]->jrowid_mask | (1u << (ji + 1));
                    nr->jrowids[ji + 1] = sq_row_rowid(jt, jt->rows[ri]);
                    for (int k = 0; k < totalcols; k++) { sqval_free(&nr->vals[k]); sqval_copy(&nr->vals[k], &cur[ci]->vals[k]); }
                    for (int k = 0; k < jt->ncol; k++) { sqval_free(&nr->vals[off + k]); sqval_copy(&nr->vals[off + k], &jt->rows[ri]->vals[k]); }
                    ctx.row = nr; ctx.grows = NULL; ctx.ngrows = 0;
                    SqVal ov; sqval_int(&ov, 1);
                    int tr = 0;
                    if (jm_nu[ji] > 0) {
                        tr = 1;
                        for (int u = 0; u < jm_nu[ji]; u++) {
                            SqVal *va = &nr->vals[jm_uli[ji][u]], *vb = &nr->vals[jm_uri[ji][u]];
                            if (va->t == SQ_NULL || vb->t == SQ_NULL) { tr = 0; break; }
                            int isn = 0; if (sqval_cmp_coll(va, vb, &isn, NULL) != 0 || isn) { tr = 0; break; }
                        }
                        sqval_free(&ov);
                    } else {
                        if (s->joins[ji].on) { if (!sq_eval(&ctx, s->joins[ji].on, &ov)) { sq_row_free(nr, totalcols); for (int z = 0; z < nnxt; z++) sq_row_free(nxt[z], totalcols); free(nxt); for (int z = ci; z < ncur; z++) sq_row_free(cur[z], totalcols); free(cur); goto fail; } }
                        tr = sqval_truth(&ov); sqval_free(&ov);
                    }
                    if (tr) {
                        matched = 1;
                        if (rmatched) rmatched[ri] = 1;
                        if (nnxt + 1 > ncap) { ncap = ncap ? ncap * 2 : 16; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                        nxt[nnxt++] = nr;
                    } else sq_row_free(nr, totalcols);
                }
                if (!matched && (s->joins[ji].left || s->joins[ji].full)) {
                    SqRow *nr = sq_row_new(totalcols);
                    sq_row_join_rowids(nr, ns);
                    if (cur[ci]->jrowids) for (int k = 0; k < ns && k < cur[ci]->njrowids; k++) nr->jrowids[k] = cur[ci]->jrowids[k];
                    nr->jrowid_mask = cur[ci]->jrowid_mask;
                    for (int k = 0; k < totalcols; k++) { sqval_free(&nr->vals[k]); sqval_copy(&nr->vals[k], &cur[ci]->vals[k]); }
                    if (nnxt + 1 > ncap) { ncap = ncap ? ncap * 2 : 16; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                    nxt[nnxt++] = nr;
                }
                sq_row_free(cur[ci], totalcols);
            }
            if (jrgt) {
                for (int ri = 0; ri < jt->nrow; ri++) {
                    if (rmatched[ri]) continue;
                    SqRow *nr = sq_row_new(totalcols);
                    sq_row_join_rowids(nr, ns);
                    nr->jrowid_mask = (1u << (ji + 1));
                    nr->jrowids[ji + 1] = sq_row_rowid(jt, jt->rows[ri]);
                    for (int k = 0; k < jt->ncol; k++) { sqval_free(&nr->vals[off + k]); sqval_copy(&nr->vals[off + k], &jt->rows[ri]->vals[k]); }
                    if (nnxt + 1 > ncap) { ncap = ncap ? ncap * 2 : 16; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                    nxt[nnxt++] = nr;
                }
                free(rmatched);
            }
            free(cur); cur = nxt; ncur = nnxt; ccap = ncap;
        }
        fcap = ncur > 0 ? ncur : 1; filtered = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)fcap);
        for (int ci = 0; ci < ncur; ci++) {
            ctx.row = cur[ci]; ctx.grows = NULL; ctx.ngrows = 0;
            if (s->where) {
                SqVal w; if (!sq_eval(&ctx, s->where, &w)) { for (int z = ci; z < ncur; z++) sq_row_free(cur[z], totalcols); free(cur); goto fail; }
                int tr = sqval_truth(&w); sqval_free(&w);
                if (!tr) { sq_row_free(cur[ci], totalcols); continue; }
            }
            filtered[nf++] = cur[ci];
        }
        free(cur);
    }
    const char *gcoll[64]; const char *gexpl[64];
    for (int gi = 0; gi < 64; gi++) { gcoll[gi] = NULL; gexpl[gi] = NULL; }
    if (s->ngroup > 0) {
        gexpr = (SqExpr **)xmalloc(sizeof(SqExpr *) * (size_t)s->ngroup);
        for (int gi = 0; gi < s->ngroup; gi++) {
            SqExpr *ge = s->group[gi];
            const char *origcoll = ge ? ge->coll : NULL;
            if (gi < 64) gexpl[gi] = origcoll;
            int is_ord = 0; long long ordk = 0;
            if (ge && ge->kind == EX_LIT && ge->lit.t == SQ_INT) { is_ord = 1; ordk = ge->lit.i; }
            else if (ge && ge->kind == EX_UNARY && ge->op == SQ_OP_NEG && ge->a && ge->a->kind == EX_LIT && ge->a->lit.t == SQ_INT) { is_ord = 1; ordk = -ge->a->lit.i; }
            if (is_ord) {
                long long k = ordk;
                if (k < 1 || k > ncol) {
                    int nn = gi + 1, m100 = nn % 100, m10 = nn % 10;
                    const char *suf = (m100 >= 11 && m100 <= 13) ? "th" : (m10 == 1 ? "st" : (m10 == 2 ? "nd" : (m10 == 3 ? "rd" : "th")));
                    char em[180]; snprintf(em, sizeof(em), "%d%s GROUP BY term out of range - should be between 1 and %d", nn, suf, ncol);
                    free(gexpr); gexpr = NULL; sq_throw_sql(vm, em); goto fail;
                }
                ge = cols[k - 1].e;
            } else if (ge && ge->kind == EX_COL && !ge->table && ge->name) {
                int exists = 0;
                if (joined) { for (int si = 0; si < ns; si++) if (sq_table_col(src_tables[si], ge->name) >= 0) { exists = 1; break; } }
                else if (tbl && sq_table_col(tbl, ge->name) >= 0) exists = 1;
                if (!exists) {
                    for (int ci = 0; ci < ncol; ci++) if (cols[ci].name && !strcasecmp(cols[ci].name, ge->name)) { ge = cols[ci].e; break; }
                }
            }
            if (sq_expr_has_agg(db, ge)) { free(gexpr); gexpr = NULL; sq_throw_sql(vm, "aggregate functions are not allowed in the GROUP BY clause"); goto fail; }
            gexpr[gi] = ge;
            if (gi < 64) { if (gexpl[gi]) gcoll[gi] = gexpl[gi]; else gcoll[gi] = sq_expr_coll_ctx(&ctx, ge); }
        }
    }
    if (s->ngroup > 0 || anyagg) {
        if (s->ngroup > 0) {
            for (int ri = 0; ri < nf; ri++) {
                ctx.row = filtered[ri]; ctx.grows = NULL; ctx.ngrows = 0;
                SqVal *keys = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)s->ngroup);
                for (int gi = 0; gi < s->ngroup; gi++) { if (!sq_eval(&ctx, gexpr ? gexpr[gi] : s->group[gi], &keys[gi])) { for (int k = 0; k < gi; k++) sqval_free(&keys[k]); free(keys); goto fail; } }
                int found = -1;
                for (int g = 0; g < ng && found < 0; g++) {
                    int same = 1;
                    for (int gi = 0; gi < s->ngroup; gi++) { int isn = 0; int c = sqval_cmp_coll(&keys[gi], &groups[g].keys[gi], &isn, gi < 64 ? gcoll[gi] : NULL); if (isn || c != 0) { same = 0; break; } }
                    if (same) found = g;
                }
                if (found < 0) {
                    if (ng + 1 > gcap) { gcap = gcap ? gcap * 2 : 8; groups = (SqGroup *)xrealloc(groups, sizeof(SqGroup) * (size_t)gcap); memset(&groups[ng], 0, sizeof(SqGroup)); }
                    SqGroup *gr = &groups[ng++]; gr->keys = keys; gr->rows = NULL; gr->n = 0; gr->cap = 0; found = ng - 1;
                } else {
                    for (int gi = 0; gi < s->ngroup; gi++) sqval_free(&keys[gi]); free(keys);
                }
                SqGroup *gr = &groups[found];
                if (gr->n + 1 > gr->cap) { gr->cap = gr->cap ? gr->cap * 2 : 4; gr->rows = (SqRow **)xrealloc(gr->rows, sizeof(SqRow *) * (size_t)gr->cap); }
                gr->rows[gr->n++] = filtered[ri];
            }
        } else {
            ng = 1; groups = (SqGroup *)xmalloc(sizeof(SqGroup)); memset(groups, 0, sizeof(SqGroup));
            groups[0].n = nf; groups[0].cap = nf; groups[0].rows = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)(nf > 0 ? nf : 1));
            for (int i = 0; i < nf; i++) groups[0].rows[i] = filtered[i];
        }
    }
    int ngrouped = (s->ngroup > 0 || anyagg);
    int anywin = 0;
    for (int i = 0; i < ncol; i++) if (sq_expr_has_window(cols[i].e)) anywin = 1;
    for (int i = 0; i < s->norder; i++) if (sq_expr_has_window(s->order[i].e)) anywin = 1;
    if (anywin) {
        for (int i = 0; i < ncol; i++) sq_win_collect(cols[i].e, &wincols, &nwin);
        for (int i = 0; i < s->norder; i++) sq_win_collect(s->order[i].e, &wincols, &nwin);
        SqRow **winrows = filtered; int nwinrows = nf;
        SqWinGrp *wgrp = NULL;
        if (ngrouped) {
            nwinrows = ng;
            winrows = ng > 0 ? (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)ng) : NULL;
            wgrp = ng > 0 ? (SqWinGrp *)xmalloc(sizeof(SqWinGrp) * (size_t)ng) : NULL;
            for (int gi = 0; gi < ng; gi++) {
                winrows[gi] = groups[gi].n > 0 ? groups[gi].rows[0] : NULL;
                wgrp[gi].rows = groups[gi].rows; wgrp[gi].n = groups[gi].n;
            }
        }
        int wok = 1;
        for (int wi = 0; wi < nwin && wok; wi++) wok = sq_win_compute(&ctx, &wincols[wi], winrows, nwinrows, wgrp);
        if (ngrouped) { free(winrows); free(wgrp); }
        if (!wok) goto fail;
        ctx.wincols = wincols; ctx.nwincols = nwin; ctx.win_row = 0;
    }
    SqOutRow **orows = NULL; int nor = 0, ocap = 0;
    int niter = ngrouped ? ng : nf;
    for (int it = 0; it < niter; it++) {
        SqGroup *gr = ngrouped ? &groups[it] : NULL;
        ctx.grows = gr ? gr->rows : NULL; ctx.ngrows = gr ? gr->n : 0; ctx.row = gr ? (gr->n > 0 ? gr->rows[0] : NULL) : filtered[it]; ctx.win_row = it;
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(ncol > 0 ? ncol : 1)); memset(vals, 0, sizeof(SqVal) * (size_t)(ncol > 0 ? ncol : 1));
        int ok = 1;
        for (int ci = 0; ci < ncol; ci++) { if (!sq_eval(&ctx, cols[ci].e, &vals[ci])) { ok = 0; break; } }
        if (!ok) { for (int ci = 0; ci < ncol; ci++) sqval_free(&vals[ci]); free(vals); goto fail; }
        if (s->having) {
            char **on = (char **)xmalloc(sizeof(char *) * (size_t)(ncol ? ncol : 1));
            for (int ci = 0; ci < ncol; ci++) on[ci] = cols[ci].name;
            ctx.out_names = on; ctx.out_vals = vals; ctx.nout = ncol;
            SqVal hv; int hok = sq_eval(&ctx, s->having, &hv);
            ctx.out_names = NULL; ctx.out_vals = NULL; ctx.nout = 0; free(on);
            if (!hok) { for (int ci = 0; ci < ncol; ci++) sqval_free(&vals[ci]); free(vals); goto fail; }
            int tr = sqval_truth(&hv); sqval_free(&hv);
            if (!tr) { for (int ci = 0; ci < ncol; ci++) sqval_free(&vals[ci]); free(vals); continue; }
        }
        SqVal *okeys = NULL;
        if (s->norder > 0) {
            okeys = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)s->norder); memset(okeys, 0, sizeof(SqVal) * (size_t)s->norder);
            for (int oi = 0; oi < s->norder; oi++) {
                int aidx = -1;
                if (sq_order_alias_index(s, cols, ncol, s->order[oi].e, &aidx)) { sqval_copy(&okeys[oi], &vals[aidx]); }
                else if (!sq_eval(&ctx, s->order[oi].e, &okeys[oi])) {
                    for (int k = 0; k < oi; k++) sqval_free(&okeys[k]); free(okeys);
                    for (int ci = 0; ci < ncol; ci++) sqval_free(&vals[ci]); free(vals); goto fail;
                }
            }
        }
        int dup = 0;
        if (s->distinct) {
            for (int r = 0; r < nor && !dup; r++) {
                int same = 1;
                for (int ci = 0; ci < ncol; ci++) { int isn = 0; int c = sqval_cmp_coll(&vals[ci], &orows[r]->vals[ci], &isn, sq_expr_coll_ctx(&ctx, cols[ci].e)); if (isn || c != 0) { same = 0; break; } }
                if (same) dup = 1;
            }
        }
        if (dup) { for (int ci = 0; ci < ncol; ci++) sqval_free(&vals[ci]); free(vals); if (okeys) { for (int oi = 0; oi < s->norder; oi++) sqval_free(&okeys[oi]); free(okeys); } continue; }
        if (nor + 1 > ocap) { ocap = ocap ? ocap * 2 : 16; orows = (SqOutRow **)xrealloc(orows, sizeof(SqOutRow *) * (size_t)ocap); }
        SqOutRow *or = (SqOutRow *)xmalloc(sizeof(SqOutRow)); or->vals = vals; or->okeys = okeys; orows[nor++] = or;
    }
    if (s->norder > 0) {
        for (int oi = 0; oi < s->norder; oi++) {
            SqExpr *oe = s->order[oi].e; int aidx = -1;
            if (oe && oe->coll) s->order[oi].coll = oe->coll;
            else if (sq_order_alias_index(s, cols, ncol, oe, &aidx)) s->order[oi].coll = sq_expr_coll_ctx(&ctx, cols[aidx].e);
            else s->order[oi].coll = sq_expr_coll_ctx(&ctx, oe);
        }
    }
    if (s->norder > 0 && nor > 1) {
        g_sq_sort_order = s->order; g_sq_sort_norder = s->norder;
        qsort(orows, (size_t)nor, sizeof(SqOutRow *), sq_sort_cmp);
    }
    long long lim = -1, off = 0;
    if (s->limit) {
        SqEval ectx = ctx; ectx.table = NULL; ectx.row = NULL; ectx.grows = NULL; ectx.ngrows = 0;
        SqVal lv; if (!sq_eval(&ectx, s->limit, &lv)) goto fail; lim = sqval_i64(&lv); sqval_free(&lv);
        if (s->offset) { if (!sq_eval(&ectx, s->offset, &lv)) goto fail; off = sqval_i64(&lv); sqval_free(&lv); }
        if (off < 0) off = 0;
    }
    res->ncol = ncol;
    res->names = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->tables = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->types = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->columns = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->databases = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    for (int ci = 0; ci < ncol; ci++) {
        res->names[ci] = sq_dup_str(cols[ci].name);
        res->tables[ci] = sq_dup_str(cols[ci].table);
        res->types[ci] = sq_dup_str(cols[ci].type);
        res->columns[ci] = sq_dup_str(cols[ci].column);
        res->databases[ci] = sq_dup_str(cols[ci].database);
    }
    int start = (int)off, count = 0;
    for (int i = start; i < nor && (lim < 0 || count < (int)lim); i++) count++;
    res->rows = count > 0 ? (SqVal **)xmalloc(sizeof(SqVal *) * (size_t)count) : NULL;
    int outi = 0;
    for (int i = start; i < nor && (lim < 0 || outi < (int)lim); i++) {
        res->rows[outi++] = orows[i]->vals; orows[i]->vals = NULL;
    }
    res->nrow = outi;
    for (int i = 0; i < nor; i++) {
        if (orows[i]->vals) { for (int ci = 0; ci < ncol; ci++) sqval_free(&orows[i]->vals[ci]); free(orows[i]->vals); }
        if (orows[i]->okeys) { for (int oi = 0; oi < s->norder; oi++) sqval_free(&orows[i]->okeys[oi]); free(orows[i]->okeys); }
        free(orows[i]);
    }
    free(orows);
    for (int g = 0; g < ng; g++) {
        if (groups[g].keys) { for (int gi = 0; gi < s->ngroup; gi++) sqval_free(&groups[g].keys[gi]); free(groups[g].keys); }
        free(groups[g].rows);
    }
    free(groups);
    if (joined) { for (int i = 0; i < nf; i++) if (filtered[i]) sq_row_free(filtered[i], totalcols); }
    if (extrows) { for (int i = 0; i < extn; i++) sq_row_free(extrows[i], tbl->ncol); free(extrows); }
    free(filtered);
    for (int wi = 0; wi < nwin; wi++) { for (int k = 0; k < wincols[wi].n; k++) sqval_free(&wincols[wi].vals[k]); free(wincols[wi].vals); }
    free(wincols);
    for (int ci = 0; ci < ncol; ci++) { free(cols[ci].name); free(cols[ci].table); free(cols[ci].type); free(cols[ci].column); free(cols[ci].database); if (cols[ci].owned_expr) sq_expr_free(cols[ci].e); }
    free(cols);
    free(gexpr);
    sq_join_meta_free(jm_hidden, jm_uli, jm_uri);
    return 1;
fail:
    for (int g = 0; g < ng; g++) { if (groups[g].keys) { for (int gi = 0; gi < s->ngroup; gi++) sqval_free(&groups[g].keys[gi]); free(groups[g].keys); } free(groups[g].rows); }
    free(groups);
    if (joined) { for (int i = 0; i < nf; i++) if (filtered[i]) sq_row_free(filtered[i], totalcols); }
    if (extrows) { for (int i = 0; i < extn; i++) sq_row_free(extrows[i], tbl->ncol); free(extrows); }
    free(filtered);
    for (int wi = 0; wi < nwin; wi++) { for (int k = 0; k < wincols[wi].n; k++) sqval_free(&wincols[wi].vals[k]); free(wincols[wi].vals); }
    free(wincols);
    for (int ci = 0; ci < ncol; ci++) { free(cols[ci].name); free(cols[ci].table); free(cols[ci].type); free(cols[ci].column); free(cols[ci].database); if (cols[ci].owned_expr) sq_expr_free(cols[ci].e); }
    free(cols);
    free(gexpr);
    sq_join_meta_free(jm_hidden, jm_uli, jm_uri);
    return 0;
}
static int sq_exec_stmt(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out);
static int sq_compound_key_idx(SqResult *r, SqExpr *e) {
    if (!e) return -1;
    if (e->kind == EX_LIT && e->lit.t == SQ_INT) { long long k = e->lit.i; if (k >= 1 && k <= r->ncol) return (int)k - 1; return -1; }
    if (e->kind == EX_COL && !e->table && e->name) {
        for (int i = 0; i < r->ncol; i++) if (r->names[i] && !strcasecmp(r->names[i], e->name)) return i;
    }
    return -1;
}
static int sq_compound_row_eq(SqVal *a, SqVal *b, int ncol) {
    for (int c = 0; c < ncol; c++) {
        int an = a[c].t == SQ_NULL, bn = b[c].t == SQ_NULL;
        if (an || bn) { if (an != bn) return 0; continue; }
        int isn = 0; if (sqval_cmp(&a[c], &b[c], &isn) != 0 || isn) return 0;
    }
    return 1;
}
static int sq_compound_has_row(SqVal **rows, int nr, SqVal *cand, int ncol) {
    for (int r = 0; r < nr; r++) if (sq_compound_row_eq(rows[r], cand, ncol)) return 1;
    return 0;
}
static void sq_compound_row_free(SqVal *row, int ncol) {
    if (!row) return;
    for (int c = 0; c < ncol; c++) sqval_free(&row[c]);
    free(row);
}
static SqVal *sq_compound_row_copy(SqVal *src, int ncol) {
    SqVal *rv = (SqVal *)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(SqVal));
    for (int c = 0; c < ncol; c++) sqval_copy(&rv[c], &src[c]);
    return rv;
}
static int sq_exec_compound(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res) {
    SqStmt *last = s->ncompound ? s->compound[s->ncompound - 1] : s;
    SqOrder *gorder = last->order; int gnorder = last->norder;
    SqExpr *glimit = last->limit, *goffset = last->offset;
    SqResult base; memset(&base, 0, sizeof(base));
    long long ch = 0, lid = 0;
    int saved_nc = s->ncompound; SqStmt **saved_cp = s->compound; int *saved_all = s->compound_all; int *saved_op = s->compound_op;
    s->ncompound = 0; s->compound = NULL; s->compound_all = NULL; s->compound_op = NULL;
    int ok = sq_exec_stmt(vm, db, s, bind, &base, &ch, &lid);
    s->ncompound = saved_nc; s->compound = saved_cp; s->compound_all = saved_all; s->compound_op = saved_op;
    if (!ok) { sq_result_free(&base); return 0; }
    int ncol = base.ncol;
    SqVal **rows = NULL; int nr = 0, cap = 0;
    int first_op = (s->ncompound > 0 && s->compound_op) ? s->compound_op[0] : 0;
    int first_all = (s->ncompound > 0 && first_op == 0) ? s->compound_all[0] : 0;
    for (int i = 0; i < base.nrow; i++) {
        if (!first_all) {
            if (sq_compound_has_row(rows, nr, base.rows[i], ncol)) continue;
        }
        if (nr + 1 > cap) { cap = cap ? cap * 2 : 16; rows = (SqVal **)xrealloc(rows, sizeof(SqVal *) * (size_t)cap); }
        rows[nr++] = sq_compound_row_copy(base.rows[i], ncol);
    }
    for (int pi = 0; pi < s->ncompound; pi++) {
        SqResult pr; memset(&pr, 0, sizeof(pr));
        SqStmt tmp = *s->compound[pi];
        if (pi == s->ncompound - 1) { tmp.order = NULL; tmp.norder = 0; tmp.limit = NULL; tmp.offset = NULL; }
        if (!sq_exec_stmt(vm, db, &tmp, bind, &pr, &ch, &lid)) {
            for (int i = 0; i < nr; i++) sq_compound_row_free(rows[i], ncol);
            free(rows); sq_result_free(&base); return 0;
        }
        int op = s->compound_op ? s->compound_op[pi] : 0;
        int all = s->compound_all[pi];
        if (pr.ncol != ncol) {
            sq_result_free(&pr);
            for (int i = 0; i < nr; i++) sq_compound_row_free(rows[i], ncol);
            free(rows); sq_result_free(&base);
            char m[200];
            snprintf(m, sizeof(m), "SELECTs to the left and right of %s do not have the same number of result columns",
                     op == 1 ? "INTERSECT" : (op == 2 ? "EXCEPT" : "UNION"));
            sq_throw_sql(vm, m); return 0;
        }
        if (op == 1 || op == 2) {
            SqVal **keep = NULL; int nk = 0, kcap = 0;
            for (int i = 0; i < nr; i++) {
                int inr = 0;
                for (int j = 0; j < pr.nrow && !inr; j++) if (pr.rows[j] && sq_compound_row_eq(rows[i], pr.rows[j], ncol)) inr = 1;
                int take = (op == 1) ? inr : !inr;
                if (take && !sq_compound_has_row(keep, nk, rows[i], ncol)) {
                    if (nk + 1 > kcap) { kcap = kcap ? kcap * 2 : 16; keep = (SqVal **)xrealloc(keep, sizeof(SqVal *) * (size_t)kcap); }
                    keep[nk++] = rows[i];
                } else {
                    sq_compound_row_free(rows[i], ncol);
                }
            }
            free(rows); rows = keep; nr = nk; cap = kcap;
            sq_result_free(&pr);
            continue;
        }
        for (int i = 0; i < pr.nrow; i++) {
            if (!pr.rows[i]) continue;
            if (!all && sq_compound_has_row(rows, nr, pr.rows[i], ncol)) continue;
            if (nr + 1 > cap) { cap = cap ? cap * 2 : 16; rows = (SqVal **)xrealloc(rows, sizeof(SqVal *) * (size_t)cap); }
            rows[nr++] = sq_compound_row_copy(pr.rows[i], ncol);
        }
        sq_result_free(&pr);
    }
    /* sort by compound ORDER BY if present */
    if (gorder && gnorder > 0 && nr > 1) {
        int *kidxs = (int *)xmalloc(sizeof(int) * (size_t)gnorder);
        for (int oi = 0; oi < gnorder; oi++) kidxs[oi] = sq_compound_key_idx(&base, gorder[oi].e);
        for (int i = 1; i < nr; i++) {
            SqVal *key = rows[i]; int j = i - 1;
            while (j >= 0) {
                int cmpv = 0;
                for (int oi = 0; oi < gnorder; oi++) {
                    int k = kidxs[oi]; if (k < 0) continue;
                    int c = sq_order_val_cmp(&rows[j][k], &key[k], &gorder[oi]);
                    if (c) { cmpv = c; break; }
                }
                if (cmpv <= 0) break;
                rows[j + 1] = rows[j]; j--;
            }
            rows[j + 1] = key;
        }
        free(kidxs);
    }
    long long lim = -1, off = 0;
    if (glimit) {
        SqEval ectx; memset(&ectx, 0, sizeof(ectx)); ectx.vm = vm; ectx.db = db; ectx.bind = bind;
        SqVal lv; if (!sq_eval(&ectx, glimit, &lv)) { for (int i = 0; i < nr; i++) sq_compound_row_free(rows[i], ncol); free(rows); sq_result_free(&base); return 0; }
        lim = sqval_i64(&lv); sqval_free(&lv);
        if (goffset) { if (!sq_eval(&ectx, goffset, &lv)) { for (int i = 0; i < nr; i++) sq_compound_row_free(rows[i], ncol); free(rows); sq_result_free(&base); return 0; } off = sqval_i64(&lv); sqval_free(&lv); }
        if (off < 0) off = 0;
    }
    res->ncol = ncol;
    res->names = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->tables = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->types = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->columns = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->databases = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    for (int c = 0; c < ncol; c++) { res->names[c] = sq_dup_str(base.names ? base.names[c] : NULL); res->tables[c] = sq_dup_str(base.tables ? base.tables[c] : NULL); res->types[c] = sq_dup_str(base.types ? base.types[c] : NULL); res->columns[c] = sq_dup_str(base.columns ? base.columns[c] : NULL); res->databases[c] = sq_dup_str(base.databases ? base.databases[c] : NULL); }
    int start = (int)off, cnt = 0;
    for (int i = start; i < nr && (lim < 0 || cnt < (int)lim); i++) cnt++;
    res->rows = cnt > 0 ? (SqVal **)xmalloc(sizeof(SqVal *) * (size_t)cnt) : NULL;
    int oi = 0;
    for (int i = start; i < nr && (lim < 0 || oi < (int)lim); i++) res->rows[oi++] = rows[i];
    res->nrow = oi;
    for (int i = 0; i < nr; i++) {
        int taken = 0; for (int k = 0; k < oi; k++) if (res->rows[k] == rows[i]) { taken = 1; break; }
        if (!taken) sq_compound_row_free(rows[i], ncol);
    }
    free(rows); sq_result_free(&base);
    return 1;
}
static const char *sqj_tvf_type(const SqJVal *v) {
    if (!v) return "null";
    switch (v->t) {
        case 0: return "null";
        case 1: return v->b ? "true" : "false";
        case 2: return v->isint ? "integer" : "real";
        case 3: return "text";
        case 4: return "array";
        case 5: return "object";
    }
    return "null";
}
static void sqj_tvf_val(const SqJVal *v, SqVal *out) {
    if (!v || v->t == 0) { sqval_null(out); return; }
    if (v->t == 1) { sqval_int(out, v->b ? 1 : 0); return; }
    if (v->t == 2) {
        if (v->isint) sqval_int(out, v->i);
        else sqval_real(out, v->d);
        return;
    }
    if (v->t == 3) { sqval_text(out, v->s ? v->s : "", v->slen); return; }
    Buf b; buf_init(&b); sqj_dump(&b, v);
    sqval_text(out, b.data ? b.data : "", (int)b.len); free(b.data);
}
static void sqj_tvf_key_append(Buf *b, const char *base, const char *key) {
    buf_append(b, base);
    int simple = key && key[0] && sqj_is_id_start((unsigned char)key[0]);
    if (simple) for (const char *p = key + 1; *p; p++) if (!sqj_is_id_char((unsigned char)*p)) { simple = 0; break; }
    if (simple) { buf_putc(b, '.'); buf_append(b, key); }
    else {
        buf_append(b, ".\"");
        for (const char *p = key ? key : ""; *p; p++) {
            if (*p == '"' || *p == '\\') { buf_putc(b, '\\'); buf_putc(b, *p); }
            else if ((unsigned char)*p < 0x20) { char z[8]; snprintf(z, sizeof(z), "\\u%04x", (unsigned char)*p); buf_append(b, z); }
            else buf_putc(b, *p);
        }
        buf_putc(b, '"');
    }
}
static void sqj_tvf_idx_append(Buf *b, const char *base, int idx) {
    buf_append(b, base); char z[32]; snprintf(z, sizeof(z), "[%d]", idx); buf_append(b, z);
}
static void sqj_tvf_emit(SqTable *t, const SqVal *key, const SqJVal *v, long long id, int has_parent, long long parent, const char *fullkey, const char *path) {
    SqRow *r = sq_row_new(t->ncol);
    if (key) sqval_copy(&r->vals[0], key); else sqval_null(&r->vals[0]);
    sqj_tvf_val(v, &r->vals[1]);
    sqval_text(&r->vals[2], sqj_tvf_type(v), -1);
    if (v && v->t != 4 && v->t != 5) sqj_tvf_val(v, &r->vals[3]); else sqval_null(&r->vals[3]);
    sqval_int(&r->vals[4], id);
    if (has_parent) sqval_int(&r->vals[5], parent); else sqval_null(&r->vals[5]);
    sqval_text(&r->vals[6], fullkey, -1);
    sqval_text(&r->vals[7], path, -1);
    sq_table_append(t, r);
}
static size_t sqjb_elem_size(const unsigned char *b, size_t n, size_t off, size_t *hdrpos, int *type, size_t *payload) {
    if (off >= n) return 0;
    size_t hp = 0, sz = 0; int ty = 0;
    if (!sqjb_hdr(b + off, n - off, &hp, &ty, &sz)) return 0;
    if (hdrpos) *hdrpos = hp;
    if (type) *type = ty;
    if (payload) *payload = sz;
    return hp + sz;
}
static int sqjb_path_offsets(const SqJVal *root, const unsigned char *b, size_t n, SqJPathSeg *segs, int np, size_t *valout, size_t *entryout) {
    size_t cur = 0, entry = 0; const SqJVal *v = root;
    for (int i = 0; i < np; i++) {
        size_t hp = 0; int ty = 0; size_t pay = 0;
        if (!sqjb_elem_size(b, n, cur, &hp, &ty, &pay)) return 0;
        size_t off = cur + hp; int found = 0;
        if (v && v->t == 4 && segs[i].isidx && segs[i].idx >= 0 && segs[i].idx < v->n) {
            for (int j = 0; j < v->n; j++) {
                size_t chp = 0, cpay = 0; int cty = 0;
                size_t csz = sqjb_elem_size(b, n, off, &chp, &cty, &cpay);
                if (!csz) return 0;
                if (j == segs[i].idx) { cur = off; entry = off; v = v->items[j]; found = 1; break; }
                off += csz;
            }
        } else if (v && v->t == 5 && !segs[i].isidx) {
            for (int j = 0; j < v->n; j++) {
                size_t khp = 0, kpay = 0; int kty = 0;
                size_t ksz = sqjb_elem_size(b, n, off, &khp, &kty, &kpay);
                if (!ksz) return 0;
                size_t voff = off + ksz, vhp = 0, vpay = 0; int vty = 0;
                size_t vsz = sqjb_elem_size(b, n, voff, &vhp, &vty, &vpay);
                if (!vsz) return 0;
                if (v->keys[j] && segs[i].key && !strcmp(v->keys[j], segs[i].key)) {
                    entry = off; cur = voff; v = v->items[j]; found = 1; break;
                }
                off = voff + vsz;
            }
        }
        if (!found) return 0;
    }
    if (valout) *valout = cur;
    if (entryout) *entryout = entry;
    return 1;
}
static void sqj_tvf_tree_walk(SqTable *t, const SqJVal *v, const SqVal *key, const char *fullkey, const char *path, long long id, int has_parent, long long parent, const unsigned char *jb, size_t jblen, size_t valbase) {
    sqj_tvf_emit(t, key, v, id, has_parent, parent, fullkey, path);
    if (!v) return;
    size_t hp = 0; int ty = 0; size_t pay = 0;
    if (!sqjb_elem_size(jb, jblen, valbase, &hp, &ty, &pay)) return;
    size_t off = valbase + hp;
    if (v->t == 4) {
        for (int i = 0; i < v->n; i++) {
            size_t chp = 0, cpay = 0; int cty = 0;
            size_t csz = sqjb_elem_size(jb, jblen, off, &chp, &cty, &cpay);
            if (!csz) break;
            Buf fb; buf_init(&fb); sqj_tvf_idx_append(&fb, fullkey, i); buf_putc(&fb, 0);
            SqVal kv; sqval_int(&kv, i);
            sqj_tvf_tree_walk(t, v->items[i], &kv, fb.data, fullkey, (long long)off, 1, id, jb, jblen, off);
            sqval_free(&kv); free(fb.data); off += csz;
        }
    } else if (v->t == 5) {
        for (int i = 0; i < v->n; i++) {
            size_t khp = 0, kpay = 0; int kty = 0;
            size_t ksz = sqjb_elem_size(jb, jblen, off, &khp, &kty, &kpay);
            if (!ksz) break;
            size_t voff = off + ksz, vhp = 0, vpay = 0; int vty = 0;
            size_t vsz = sqjb_elem_size(jb, jblen, voff, &vhp, &vty, &vpay);
            if (!vsz) break;
            Buf fb; buf_init(&fb); sqj_tvf_key_append(&fb, fullkey, v->keys[i] ? v->keys[i] : ""); buf_putc(&fb, 0);
            SqVal kv; sqval_text(&kv, v->keys[i] ? v->keys[i] : "", -1);
            sqj_tvf_tree_walk(t, v->items[i], &kv, fb.data, fullkey, (long long)off, 1, id, jb, jblen, voff);
            sqval_free(&kv); free(fb.data); off = voff + vsz;
        }
    }
}
static int sq_exec_pragma_tvf(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out);
static int sq_exec_tvf(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out) {
    static int tvf_seq = 0;
    if (!strncmp(s->tvf_name, "pragma_", 7)) return sq_exec_pragma_tvf(vm, db, s, bind, res, changes_out, lastid_out);
    if (strcasecmp(s->tvf_name, "json_each") && strcasecmp(s->tvf_name, "json_tree")) {
        char m[220]; snprintf(m, sizeof(m), "no such table: %s", s->tvf_name);
        sq_throw_sql(vm, m); return 0;
    }
    if (s->ntvf_args < 1 || s->ntvf_args > 2) {
        char m[160]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", s->tvf_name);
        sq_throw_sql(vm, m); return 0;
    }
    SqEval ectx; memset(&ectx, 0, sizeof(ectx)); ectx.vm = vm; ectx.db = db; ectx.bind = bind; ectx.outer = g_sq_eval_outer;
    SqVal a0; sqval_null(&a0);
    if (!sq_eval(&ectx, s->tvf_args[0], &a0)) return 0;
    SqVal a1; sqval_null(&a1); int has_path = 0;
    if (s->ntvf_args == 2) {
        if (!sq_eval(&ectx, s->tvf_args[1], &a1)) { sqval_free(&a0); return 0; }
        has_path = 1;
    }
    char tname[160];
    snprintf(tname, sizeof(tname), "%s", s->tvf_name);
    if (sq_find_table(db, tname)) { tvf_seq++; snprintf(tname, sizeof(tname), "__c_jsc_tvf_%d", tvf_seq); }
    SqTable *t = sq_add_table(db, tname);
    static const char *cn[8] = {"key","value","type","atom","id","parent","fullkey","path"};
    static const char *ct[8] = {"","","text","","integer","integer","text","text"};
    t->ncol = 8; t->cols = (SqCol *)sq_calloc(8, sizeof(SqCol));
    for (int i = 0; i < 8; i++) { t->cols[i].name = xstrdup(cn[i]); t->cols[i].type = xstrdup(ct[i]); sqval_null(&t->cols[i].def); }
    int rc = 0;
    if (a0.t == SQ_NULL || (has_path && a1.t == SQ_NULL)) { sqval_free(&a0); sqval_free(&a1); goto run; }
    SqJVal *root = sqj_load_val(&a0);
    if (!root) { sqval_free(&a0); sqval_free(&a1); sq_db_remove_table(db, tname); sq_throw_sql(vm, "malformed JSON"); return 0; }
    Buf jb; buf_init(&jb); sqjb_enc(root, &jb);
    const unsigned char *jbp = (const unsigned char *)(jb.data ? jb.data : ""); size_t jbn = jb.len;
    char *path = has_path ? sqval_text_dup(&a1) : xstrdup("$");
    const SqJVal *target = root; int found = 1;
    if (has_path) found = sqj_path(root, path, &target);
    if (found) {
        int np = 0; SqJPathSeg *segs = has_path ? sqj_path_parse(path, &np) : NULL;
        size_t valoff = 0, entryoff = 0; int haveoff = sqjb_path_offsets(root, jbp, jbn, segs, np, &valoff, &entryoff);
        if (!strcasecmp(s->tvf_name, "json_each")) {
            if (target->t == 4 && haveoff) {
                size_t hp = 0, pay = 0; int ty = 0; sqjb_elem_size(jbp, jbn, valoff, &hp, &ty, &pay);
                size_t off = valoff + hp;
                for (int i = 0; i < target->n; i++) {
                    size_t chp = 0, cpay = 0; int cty = 0; size_t csz = sqjb_elem_size(jbp, jbn, off, &chp, &cty, &cpay);
                    if (!csz) break;
                    Buf fb; buf_init(&fb); sqj_tvf_idx_append(&fb, path, i); buf_putc(&fb, 0);
                    SqVal kv; sqval_int(&kv, i);
                    sqj_tvf_emit(t, &kv, target->items[i], (long long)off, 0, 0, fb.data, path);
                    sqval_free(&kv); free(fb.data); off += csz;
                }
            } else if (target->t == 5 && haveoff) {
                size_t hp = 0, pay = 0; int ty = 0; sqjb_elem_size(jbp, jbn, valoff, &hp, &ty, &pay);
                size_t off = valoff + hp;
                for (int i = 0; i < target->n; i++) {
                    size_t khp = 0, kpay = 0; int kty = 0; size_t ksz = sqjb_elem_size(jbp, jbn, off, &khp, &kty, &kpay);
                    if (!ksz) break;
                    size_t voff = off + ksz, vhp = 0, vpay = 0; int vty = 0; size_t vsz = sqjb_elem_size(jbp, jbn, voff, &vhp, &vty, &vpay);
                    if (!vsz) break;
                    Buf fb; buf_init(&fb); sqj_tvf_key_append(&fb, path, target->keys[i] ? target->keys[i] : ""); buf_putc(&fb, 0);
                    SqVal kv; sqval_text(&kv, target->keys[i] ? target->keys[i] : "", -1);
                    sqj_tvf_emit(t, &kv, target->items[i], (long long)off, 0, 0, fb.data, path);
                    sqval_free(&kv); free(fb.data); off = voff + vsz;
                }
            } else {
                sqj_tvf_emit(t, NULL, target, haveoff ? (long long)entryoff : 0, 0, 0, path, path);
            }
        } else {
            SqVal rootkey; int haskey = 0;
            char rootpath[512]; strncpy(rootpath, "$", sizeof(rootpath) - 1); rootpath[sizeof(rootpath)-1] = 0;
            if (np > 0) {
                SqJPathSeg *sg = &segs[np - 1];
                if (sg->isidx) { sqval_int(&rootkey, sg->idx); haskey = 1; }
                else { sqval_text(&rootkey, sg->key ? sg->key : "", -1); haskey = 1; }
                Buf pb; buf_init(&pb); buf_putc(&pb, '$');
                for (int i = 0; i < np - 1; i++) {
                    if (segs[i].isidx) sqj_tvf_idx_append(&pb, "", segs[i].idx);
                    else sqj_tvf_key_append(&pb, "", segs[i].key ? segs[i].key : "");
                }
                buf_putc(&pb, 0);
                if (pb.data) { strncpy(rootpath, pb.data, sizeof(rootpath) - 1); rootpath[sizeof(rootpath)-1] = 0; }
                free(pb.data);
            }
            long long rootid = has_path ? (long long)entryoff : 0;
            size_t rootbase = has_path ? valoff : 0;
            sqj_tvf_tree_walk(t, target, haskey ? &rootkey : NULL, path, rootpath, rootid, 0, 0, jbp, jbn, rootbase);
            if (haskey) sqval_free(&rootkey);
        }
        sqj_path_segs_free(segs, np);
    }
    free(jb.data); free(path); sqj_free(root);
    sqval_free(&a0); sqval_free(&a1);
run:
    {
        SqStmt tmp = *s;
        tmp.tvf_name = NULL; tmp.tvf_args = NULL; tmp.ntvf_args = 0;
        tmp.table = tname; tmp.alias = s->alias;
        rc = sq_exec_stmt(vm, db, &tmp, bind, res, changes_out, lastid_out);
    }
    sq_db_remove_table(db, tname);
    return rc;
}
static int sq_exec_values(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res) {
    int ncol = s->nirows > 0 ? s->irow_n[0] : 0;
    for (int r = 0; r < s->nirows; r++) if (s->irow_n[r] != ncol) { sq_throw_sql(vm, "all VALUES must have the same number of terms"); return 0; }
    res->ncol = ncol;
    res->names = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->tables = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->types = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    res->columns = (char **)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(char *));
    for (int c = 0; c < ncol; c++) { char nm[64]; snprintf(nm, sizeof(nm), "column%d", c + 1); res->names[c] = xstrdup(nm); }
    if (s->nirows <= 0) return 1;
    res->rows = (SqVal **)xmalloc(sizeof(SqVal *) * (size_t)s->nirows);
    res->nrow = s->nirows;
    SqEval ctx; memset(&ctx, 0, sizeof(ctx)); ctx.vm = vm; ctx.db = db; ctx.bind = bind; ctx.outer = g_sq_eval_outer;
    for (int r = 0; r < s->nirows; r++) {
        SqVal *row = (SqVal *)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(SqVal));
        res->rows[r] = row;
        for (int c = 0; c < ncol; c++) {
            SqVal v; sqval_null(&v);
            if (!sq_eval(&ctx, s->iexprs[r][c], &v)) {
                sqval_free(&v);
                for (int j = 0; j < ncol; j++) sqval_free(&row[j]);
                for (int k = 0; k < r; k++) { for (int j = 0; j < ncol; j++) sqval_free(&res->rows[k][j]); free(res->rows[k]); }
                free(res->rows); res->rows = NULL; res->nrow = 0;
                return 0;
            }
            row[c] = v;
        }
    }
    return 1;
}
static SqRow *sq_rs_row_copy(const SqRow *src, int ncol) {
    SqRow *r = sq_row_new(ncol);
    r->rowid = src ? src->rowid : 0;
    if (src && src->jrowids && src->njrowids > 0) {
        sq_row_join_rowids(r, src->njrowids);
        for (int k = 0; k < src->njrowids; k++) r->jrowids[k] = src->jrowids[k];
        r->jrowid_mask = src->jrowid_mask;
    }
    for (int c = 0; c < ncol; c++) sqval_copy(&r->vals[c], &src->vals[c]);
    return r;
}
static SqRow *sq_row_from_result_row(SqResult *res, int i, int ncol) {
    SqRow *r = sq_row_new(ncol);
    if (res->rows && res->rows[i]) for (int c = 0; c < ncol; c++) sqval_copy(&r->vals[c], &res->rows[i][c]);
    return r;
}
static int sq_rs_row_eq(const SqRow *a, const SqRow *b, int ncol) {
    for (int c = 0; c < ncol; c++) {
        int an = a->vals[c].t == SQ_NULL, bn = b->vals[c].t == SQ_NULL;
        if (an || bn) { if (an != bn) return 0; continue; }
        int isn = 0; if (sqval_cmp(&a->vals[c], &b->vals[c], &isn) != 0 || isn) return 0;
    }
    return 1;
}
static void sq_rs_rows_free(SqRow **rows, int n, int ncol) {
    if (!rows) return;
    for (int i = 0; i < n; i++) sq_row_free(rows[i], ncol);
    free(rows);
}
static int sq_rs_add_result(SqRow ***list, int *n, int *cap, SqResult *r, int ncol, int distinct) {
    if (r->ncol != ncol) { sq_throw_sql(g_sqvm, "SELECTs to the left and right of UNION do not have the same number of result columns"); return 0; }
    for (int i = 0; i < r->nrow; i++) {
        SqRow *nr = sq_row_from_result_row(r, i, ncol);
        if (distinct) {
            int dup = 0;
            for (int k = 0; k < *n && !dup; k++) if (sq_rs_row_eq((*list)[k], nr, ncol)) dup = 1;
            if (dup) { sq_row_free(nr, ncol); continue; }
        }
        if (*n + 1 > *cap) { *cap = *cap ? *cap * 2 : 16; *list = (SqRow **)xrealloc(*list, sizeof(SqRow *) * (size_t)*cap); }
        (*list)[(*n)++] = nr;
    }
    return 1;
}
static int sq_cte_define_table(VM *vm, SqTable *t, SqResult *r, SqCte *cte) {
    int ncol = r->ncol;
    if (cte && cte->ncolnames > 0 && cte->ncolnames != ncol) {
        char m[200]; snprintf(m, sizeof(m), "table %s has %d values for %d columns", cte->name, ncol, cte->ncolnames);
        sq_throw_sql(vm, m); return 0;
    }
    t->ncol = ncol;
    t->cols = (SqCol *)sq_calloc((size_t)(ncol ? ncol : 1), sizeof(SqCol));
    for (int c = 0; c < ncol; c++) {
        const char *nm;
        if (cte && c < cte->ncolnames && cte->colnames[c]) nm = cte->colnames[c];
        else nm = (r->names && r->names[c] && r->names[c][0]) ? r->names[c] : "column";
        t->cols[c].name = xstrdup(nm);
        const char *ty = (r->types && r->types[c]) ? r->types[c] : "";
        if (!ty[0]) { int allint = 1, any = 0; for (int rr = 0; rr < r->nrow; rr++) { if (!r->rows[rr]) continue; any = 1; if (r->rows[rr][c].t != SQ_INT) { allint = 0; break; } } ty = any && allint ? "INTEGER" : (any ? "TEXT" : ""); }
        t->cols[c].type = xstrdup(ty);
        t->cols[c].notnull = 0; t->cols[c].unique = 0; t->cols[c].has_default = 0; sqval_null(&t->cols[c].def);
        if (!strcasecmp(nm, "rowid")) t->cols[c].pk = 1;
    }
    return 1;
}
static int sq_stmt_direct_ref_count(SqStmt *s, const char *name) {
    int n = 0;
    if (s->table && !strcasecmp(s->table, name)) n++;
    for (int i = 0; i < s->njoins; i++) if (s->joins[i].table && !strcasecmp(s->joins[i].table, name)) n++;
    return n;
}
static int sq_stmt_has_derived_joins(SqStmt *s) {
    if (!s || s->kind != ST_SELECT) return 0;
    for (int i = 0; i < s->njoins; i++) if (s->joins[i].derived) return 1;
    return 0;
}
static int sq_materialize_result_table(VM *vm, SqDb *db, const char *tname, SqResult *r, SqTable **out) {
    if (out) *out = NULL;
    SqTable *t = sq_add_table(db, tname);
    if (!sq_cte_define_table(vm, t, r, NULL)) { sq_db_remove_table(db, tname); return 0; }
    t->col_orig_tables = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    t->col_orig_columns = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    t->col_orig_dbs = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    for (int c = 0; c < t->ncol; c++) {
        if (r->tables && r->tables[c]) t->col_orig_tables[c] = xstrdup(r->tables[c]);
        if (r->columns && r->columns[c]) t->col_orig_columns[c] = xstrdup(r->columns[c]);
        if (r->databases && r->databases[c]) t->col_orig_dbs[c] = xstrdup(r->databases[c]);
    }
    for (int c = 0; c < t->ncol; c++) {
        const char *base = t->cols[c].name ? t->cols[c].name : "";
        int dup = 0;
        for (int j = 0; j < c; j++) if (t->cols[j].name && !strcasecmp(t->cols[j].name, base)) { dup = 1; break; }
        if (dup) {
            char nb[300]; int n = 1;
            for (;;) {
                snprintf(nb, sizeof(nb), "%s:%d", base, n);
                int used = 0;
                for (int j = 0; j < c; j++) if (t->cols[j].name && !strcasecmp(t->cols[j].name, nb)) { used = 1; break; }
                if (!used) break;
                n++;
            }
            free(t->cols[c].name); t->cols[c].name = xstrdup(nb);
        }
    }
    for (int rr = 0; rr < r->nrow; rr++) {
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
        for (int c = 0; c < t->ncol; c++) { if (r->rows[rr]) sqval_copy(&vals[c], &r->rows[rr][c]); else sqval_null(&vals[c]); }
        SqRow *row = (SqRow *)xmalloc(sizeof(SqRow)); row->jrowids = NULL; row->njrowids = 0; row->jrowid_mask = 0; row->vals = vals;
        sq_table_append(t, row);
    }
    if (out) *out = t;
    return 1;
}
static int sq_stmt_deep_refs(SqStmt *s, const char *name);
static int sq_expr_has_subquery_ref(SqExpr *e, const char *name) {
    if (!e) return 0;
    if (e->subquery && sq_stmt_deep_refs(e->subquery, name)) return 1;
    if (sq_expr_has_subquery_ref(e->a, name) || sq_expr_has_subquery_ref(e->b, name) || sq_expr_has_subquery_ref(e->c, name)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_expr_has_subquery_ref(e->args[i], name)) return 1;
    for (int i = 0; i < e->ncase; i++) if (sq_expr_has_subquery_ref(e->when_e[i], name) || sq_expr_has_subquery_ref(e->then_e[i], name)) return 1;
    if (sq_expr_has_subquery_ref(e->else_e, name)) return 1;
    for (int i = 0; i < e->nwparts; i++) if (sq_expr_has_subquery_ref(e->wparts[i], name)) return 1;
    for (int i = 0; i < e->nworder; i++) if (sq_expr_has_subquery_ref(e->worder[i].e, name)) return 1;
    if (sq_expr_has_subquery_ref(e->fstart_expr, name) || sq_expr_has_subquery_ref(e->fend_expr, name)) return 1;
    return 0;
}
static int sq_term_expr_refs(SqStmt *s, const char *name) {
    if (!s) return 0;
    if (s->derived && sq_stmt_deep_refs(s->derived, name)) return 1;
    for (int i = 0; i < s->ntvf_args; i++) if (sq_expr_has_subquery_ref(s->tvf_args[i], name)) return 1;
    for (int i = 0; i < s->njoins; i++) { if (s->joins[i].derived && sq_stmt_deep_refs(s->joins[i].derived, name)) return 1; if (sq_expr_has_subquery_ref(s->joins[i].on, name)) return 1; }
    for (int i = 0; i < s->nitems; i++) if (sq_expr_has_subquery_ref(s->items[i].e, name)) return 1;
    if (sq_expr_has_subquery_ref(s->where, name)) return 1;
    for (int i = 0; i < s->ngroup; i++) if (sq_expr_has_subquery_ref(s->group[i], name)) return 1;
    if (sq_expr_has_subquery_ref(s->having, name)) return 1;
    for (int i = 0; i < s->norder; i++) if (sq_expr_has_subquery_ref(s->order[i].e, name)) return 1;
    if (sq_expr_has_subquery_ref(s->limit, name) || sq_expr_has_subquery_ref(s->offset, name)) return 1;
    for (int r = 0; r < s->nirows; r++) for (int j = 0; j < s->irow_n[r]; j++) if (sq_expr_has_subquery_ref(s->iexprs[r][j], name)) return 1;
    for (int i = 0; i < s->nset; i++) if (sq_expr_has_subquery_ref(s->set_exprs[i], name)) return 1;
    for (int i = 0; i < s->nupsert_set; i++) if (sq_expr_has_subquery_ref(s->upsert_set_exprs[i], name)) return 1;
    return 0;
}
static int sq_stmt_deep_refs(SqStmt *s, const char *name) {
    if (!s) return 0;
    if (sq_stmt_direct_ref_count(s, name) > 0) return 1;
    if (sq_term_expr_refs(s, name)) return 1;
    for (int i = 0; i < s->ncompound; i++) if (sq_stmt_deep_refs(s->compound[i], name)) return 1;
    for (int i = 0; i < s->nctes; i++) if (sq_stmt_deep_refs(s->ctes[i].query, name)) return 1;
    return 0;
}
static int sq_recursive_term_has_agg(SqDb *db, SqStmt *s) {
    if (!s) return 0;
    if (s->ngroup > 0 || s->having) return 1;
    for (int i = 0; i < s->nitems; i++) if (sq_expr_has_agg(db, s->items[i].e)) return 1;
    for (int i = 0; i < s->norder; i++) if (sq_expr_has_agg(db, s->order[i].e)) return 1;
    return 0;
}

/* ---------- views and PRAGMA helpers ---------- */
static int g_sq_view_seq = 0;
static int sq_view_exec_result(VM *vm, SqDb *db, SqView *v, SqResult *out) {
    for (int i = 0; i < db->nview_stack; i++) {
        if (db->view_stack[i] && !strcasecmp(db->view_stack[i], v->name)) {
            char m[240]; snprintf(m, sizeof(m), "view %s is circularly defined", v->name);
            sq_throw_sql(vm, m); return 0;
        }
    }
    if (db->nview_stack >= 32) { sq_throw_sql(vm, "view nesting too deep"); return 0; }
    db->view_stack[db->nview_stack++] = v->name;
    SqBind vb; memset(&vb, 0, sizeof(vb)); vb.allow_bare = 1;
    int ok = sq_exec_stmt(vm, db, v->query, &vb, out, NULL, NULL);
    db->nview_stack--;
    return ok;
}
static char *sq_table_db_dup(SqTable *t, int ci) {
    if (t && t->col_orig_dbs && ci >= 0 && ci < t->ncol) return t->col_orig_dbs[ci] ? xstrdup(t->col_orig_dbs[ci]) : NULL;
    if (t && t->temp) return xstrdup("temp");
    if (t && t->name) {
        const char *dot = strchr(t->name, '.');
        if (dot && dot != t->name && strncmp(t->name, "__", 2)) {
            char b[96]; size_t n = (size_t)(dot - t->name); if (n >= sizeof(b)) n = sizeof(b) - 1;
            memcpy(b, t->name, n); b[n] = 0; return xstrdup(b);
        }
    }
    return xstrdup("main");
}
static int sq_view_materialize(VM *vm, SqDb *db, SqView *v, char out[96], int *seq) {
    SqResult r; memset(&r, 0, sizeof(r));
    if (!sq_view_exec_result(vm, db, v, &r)) { sq_result_free(&r); return 0; }
    if (v->ncols > 0 && v->ncols != r.ncol) {
        char m[240]; snprintf(m, sizeof(m), "expected %d columns for %s but got %d", v->ncols, v->name, r.ncol);
        sq_throw_sql(vm, m); sq_result_free(&r); return 0;
    }
    snprintf(out, 96, "__view_%d_%p", ++(*seq), (void *)v);
    SqTable *t = sq_add_table(db, out);
    t->ncol = r.ncol;
    t->cols = (SqCol *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqCol));
    for (int c = 0; c < t->ncol; c++) {
        const char *nm;
        if (v->ncols > 0 && c < v->ncols && v->cols && v->cols[c]) nm = v->cols[c];
        else if (r.names && r.names[c] && r.names[c][0]) nm = r.names[c];
        else nm = "column";
        t->cols[c].name = xstrdup(nm);
        const char *ty = (r.types && r.types[c]) ? r.types[c] : "";
        /* Direct references to an untyped table column report BLOB in view metadata
           (SQLite fills the declared type slot from the referenced column). */
        if ((!ty || !ty[0]) && r.columns && r.columns[c] && r.columns[c][0]) ty = "BLOB";
        t->cols[c].type = xstrdup(ty);
        t->cols[c].pk = 0; t->cols[c].notnull = 0; t->cols[c].unique = 0;
        t->cols[c].has_default = 0; sqval_null(&t->cols[c].def);
    }
    t->col_orig_tables = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    t->col_orig_columns = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    t->col_orig_dbs = (char **)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(char *));
    for (int c = 0; c < t->ncol; c++) {
        if (r.tables && r.tables[c]) t->col_orig_tables[c] = xstrdup(r.tables[c]);
        if (r.columns && r.columns[c]) t->col_orig_columns[c] = xstrdup(r.columns[c]);
        if (r.databases && r.databases[c]) t->col_orig_dbs[c] = xstrdup(r.databases[c]);
    }
    for (int rr = 0; rr < r.nrow; rr++) {
        SqRow *row = sq_row_new(t->ncol);
        for (int c = 0; c < t->ncol; c++) { if (r.rows && r.rows[rr]) { sqval_free(&row->vals[c]); sqval_copy(&row->vals[c], &r.rows[rr][c]); } }
        sq_table_append(t, row);
    }
    sq_result_free(&r);
    return 1;
}
static void sq_res_init_cols(SqResult *res, const char *const *names, int n) {
    memset(res, 0, sizeof(*res));
    res->ncol = n;
    res->names = (char **)sq_calloc((size_t)(n ? n : 1), sizeof(char *));
    res->tables = (char **)sq_calloc((size_t)(n ? n : 1), sizeof(char *));
    res->types = (char **)sq_calloc((size_t)(n ? n : 1), sizeof(char *));
    res->columns = (char **)sq_calloc((size_t)(n ? n : 1), sizeof(char *));
    for (int i = 0; i < n; i++) res->names[i] = sq_dup_str(names[i]);
}
static void sq_res_push_row(SqResult *res, SqVal *vals) {
    res->rows = (SqVal **)xrealloc(res->rows, sizeof(SqVal *) * (size_t)(res->nrow + 1));
    res->rows[res->nrow++] = vals;
}
static char *sq_default_literal_text(const SqVal *v) {
    if (!v) return xstrdup("NULL");
    if (v->t == SQ_NULL) return xstrdup("NULL");
    if (v->t == SQ_INT) { char b[64]; snprintf(b, sizeof(b), "%lld", v->i); return xstrdup(b); }
    if (v->t == SQ_REAL) { char b[64]; snprintf(b, sizeof(b), "%.17g", v->r); return xstrdup(b); }
    if (v->t == SQ_TEXT) {
        Buf b; buf_init(&b); buf_putc(&b, '\'');
        for (int i = 0; i < v->len; i++) { buf_putc(&b, v->s[i]); if (v->s[i] == '\'') buf_putc(&b, '\''); }
        buf_putc(&b, '\''); char *r = (char *)buf_take(&b); return r ? r : xstrdup("''");
    }
    if (v->t == SQ_BLOB) {
        Buf b; buf_init(&b); buf_append(&b, "X'"); static const char hx[] = "0123456789ABCDEF";
        for (int i = 0; i < v->len; i++) { unsigned c = v->b[i]; buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); }
        buf_putc(&b, '\''); char *r = (char *)buf_take(&b); return r ? r : xstrdup("X''");
    }
    return xstrdup("NULL");
}
static int sq_pragma_truth_arg(const char *arg) {
    if (!arg) return 0;
    if (!strcasecmp(arg, "on") || !strcasecmp(arg, "true") || !strcasecmp(arg, "yes")) return 1;
    if (!strcasecmp(arg, "off") || !strcasecmp(arg, "false") || !strcasecmp(arg, "no")) return 0;
    return atoll(arg) != 0;
}
static int sq_index_key_val(VM *vm, SqDb *db, SqTable *t, SqIndex *ix, int k, SqRow *row, SqVal *out) {
    sqval_null(out);
    if (ix->exprs && ix->exprs[k]) {
        SqEval ctx; memset(&ctx, 0, sizeof(ctx));
        ctx.vm = vm; ctx.db = db; ctx.table = t; ctx.alias = t->name; ctx.row = row;
        if (!sq_eval_row(&ctx, row, ix->exprs[k], out)) { sqval_free(out); return 0; }
        return 1;
    }
    if (!ix->cols || !ix->cols[k]) return 0;
    int ci = sq_table_col(t, ix->cols[k]);
    if (ci < 0) return 0;
    sqval_copy(out, &row->vals[ci]);
    return 1;
}
static int sq_index_dup_row(VM *vm, SqDb *db, SqTable *t, SqIndex *ix, SqRow *a, SqRow *b) {
    for (int k = 0; k < ix->ncols; k++) {
        SqVal va, vb;
        if (!sq_index_key_val(vm, db, t, ix, k, a, &va)) return 0;
        if (!sq_index_key_val(vm, db, t, ix, k, b, &vb)) { sqval_free(&va); return 0; }
        if (va.t == SQ_NULL || vb.t == SQ_NULL) { sqval_free(&va); sqval_free(&vb); return 0; }
        int is_expr = ix->exprs && ix->exprs[k];
        int ci = is_expr ? -1 : sq_table_col(t, ix->cols[k]);
        const char *cl = (ix->colls && ix->colls[k]) ? ix->colls[k] : ((!is_expr && ci >= 0) ? t->cols[ci].coll : NULL);
        int isn = 0; int cmp = sqval_cmp_coll(&va, &vb, &isn, cl);
        sqval_free(&va); sqval_free(&vb);
        if (cmp != 0) return 0;
    }
    return 1;
}
static int sq_index_where_active(VM *vm, SqDb *db, SqTable *t, SqIndex *ix, SqRow *row) {
    if (!ix->partial) return 1;
    if (!ix->partial_expr) return 1;
    SqEval ctx; memset(&ctx, 0, sizeof(ctx));
    ctx.vm = vm; ctx.db = db; ctx.table = t; ctx.alias = t->name; ctx.row = row;
    SqVal w; sqval_null(&w);
    if (!sq_eval_row(&ctx, row, ix->partial_expr, &w)) { sqval_free(&w); return 0; }
    int tr = w.t != SQ_NULL && sqval_truth(&w);
    sqval_free(&w);
    return tr;
}
static int sq_index_bad_expr_mode(SqExpr *e, char *msg, size_t cap, int is_expr) {
    if (!e) return 0;
    if (e->kind == EX_SUBQUERY || e->kind == EX_EXISTS || e->subquery) { snprintf(msg, cap, "%s", is_expr ? "subqueries prohibited in index expressions" : "subqueries prohibited in partial index WHERE clauses"); return 1; }
    if (e->kind == EX_FUNC && e->name) {
        if (e->is_window) { snprintf(msg, cap, "misuse of window function %s()", e->name); return 1; }
        if (sq_is_agg_name(e->name) || !strncasecmp(e->name, "json_group_", 11) || !strncasecmp(e->name, "jsonb_group_", 12)) { snprintf(msg, cap, "misuse of aggregate function %s()", e->name); return 1; }
        if (!strcasecmp(e->name, "random") || !strcasecmp(e->name, "randomblob") || !strcasecmp(e->name, "changes") || !strcasecmp(e->name, "total_changes") || !strcasecmp(e->name, "last_insert_rowid") || !strcasecmp(e->name, "load_extension")) { snprintf(msg, cap, "%s", is_expr ? "non-deterministic functions prohibited in index expressions" : "non-deterministic functions prohibited in partial index WHERE clauses"); return 1; }
    }
    if (sq_index_bad_expr_mode(e->a, msg, cap, is_expr) || sq_index_bad_expr_mode(e->b, msg, cap, is_expr) || sq_index_bad_expr_mode(e->c, msg, cap, is_expr)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_index_bad_expr_mode(e->args ? e->args[i] : NULL, msg, cap, is_expr)) return 1;
    for (int i = 0; i < e->ncase; i++) { if (sq_index_bad_expr_mode(e->when_e ? e->when_e[i] : NULL, msg, cap, is_expr) || sq_index_bad_expr_mode(e->then_e ? e->then_e[i] : NULL, msg, cap, is_expr)) return 1; }
    if (sq_index_bad_expr_mode(e->else_e, msg, cap, is_expr) || sq_index_bad_expr_mode(e->filter, msg, cap, is_expr)) return 1;
    for (int i = 0; i < e->nwparts; i++) if (sq_index_bad_expr_mode(e->wparts ? e->wparts[i] : NULL, msg, cap, is_expr)) return 1;
    for (int i = 0; i < e->nworder; i++) if (sq_index_bad_expr_mode(e->worder[i].e, msg, cap, is_expr)) return 1;
    if (sq_index_bad_expr_mode(e->fstart_expr, msg, cap, is_expr) || sq_index_bad_expr_mode(e->fend_expr, msg, cap, is_expr)) return 1;
    for (int i = 0; i < e->naorder; i++) if (sq_index_bad_expr_mode(e->aorder[i].e, msg, cap, is_expr)) return 1;
    return 0;
}
static int sq_index_bad_expr(SqExpr *e, char *msg, size_t cap) { return sq_index_bad_expr_mode(e, msg, cap, 0); }
static SqExpr *sq_index_find_bad_col(SqTable *t, SqExpr *e) {
    if (!e) return NULL;
    if (e->kind == EX_COL) {
        int has = e->name && sq_table_col(t, e->name) >= 0;
        if (!has && e->name && !t->wr && sq_is_rowid_name(e->name)) has = 1;
        if (!has || (e->table && strcasecmp(e->table, t->name))) return e;
    }
    SqExpr *bad = sq_index_find_bad_col(t, e->a);
    if (!bad) bad = sq_index_find_bad_col(t, e->b);
    if (!bad) bad = sq_index_find_bad_col(t, e->c);
    for (int i = 0; i < e->nargs && !bad; i++) bad = sq_index_find_bad_col(t, e->args ? e->args[i] : NULL);
    for (int i = 0; i < e->ncase && !bad; i++) {
        bad = sq_index_find_bad_col(t, e->when_e ? e->when_e[i] : NULL);
        if (!bad) bad = sq_index_find_bad_col(t, e->then_e ? e->then_e[i] : NULL);
    }
    if (!bad) bad = sq_index_find_bad_col(t, e->else_e);
    if (!bad) bad = sq_index_find_bad_col(t, e->filter);
    return bad;
}
static int sq_expr_same(SqExpr *a, SqExpr *b) {
    if (!a || !b) return a == b;
    if (a->kind != b->kind) return 0;
    if (a->coll && b->coll && strcasecmp(a->coll, b->coll)) return 0;
    switch (a->kind) {
        case EX_LIT: { int isn = 0; return sqval_cmp(&a->lit, &b->lit, &isn) == 0 && !isn; }
        case EX_COL: return a->name && b->name && !strcasecmp(a->name, b->name);
        case EX_UNARY: return a->op == b->op && sq_expr_same(a->a, b->a);
        case EX_BINARY: return a->op == b->op && sq_expr_same(a->a, b->a) && sq_expr_same(a->b, b->b);
        case EX_FUNC:
            if (!a->name || !b->name || strcasecmp(a->name, b->name) || a->nargs != b->nargs || a->distinct != b->distinct) return 0;
            for (int i = 0; i < a->nargs; i++) if (!sq_expr_same(a->args ? a->args[i] : NULL, b->args ? b->args[i] : NULL)) return 0;
            return 1;
        case EX_CAST:
            if (!a->name || !b->name || strcasecmp(a->name, b->name)) return 0;
            return sq_expr_same(a->a, b->a);
        case EX_ISNULL: return a->neg == b->neg && sq_expr_same(a->a, b->a);
        case EX_IS: return a->neg == b->neg && sq_expr_same(a->a, b->a) && sq_expr_same(a->b, b->b);
        case EX_ROW: {
            if (a->nargs != b->nargs) return 0;
            for (int i = 0; i < a->nargs; i++) if (!sq_expr_same(a->args[i], b->args[i])) return 0;
            return 1;
        }
        case EX_LIKE: return a->op == b->op && a->neg == b->neg && sq_expr_same(a->a, b->a) && sq_expr_same(a->b, b->b) && sq_expr_same(a->c, b->c);
        case EX_BETWEEN: return a->neg == b->neg && sq_expr_same(a->a, b->a) && sq_expr_same(a->b, b->b) && sq_expr_same(a->c, b->c);
        case EX_CASE:
            if (a->ncase != b->ncase || !sq_expr_same(a->a, b->a) || !sq_expr_same(a->else_e, b->else_e)) return 0;
            for (int i = 0; i < a->ncase; i++) if (!sq_expr_same(a->when_e ? a->when_e[i] : NULL, b->when_e ? b->when_e[i] : NULL) || !sq_expr_same(a->then_e ? a->then_e[i] : NULL, b->then_e ? b->then_e[i] : NULL)) return 0;
            return 1;
        default: return 0;
    }
}
static int sq_upsert_target_find(SqDb *db, SqTable *t, SqStmt *s, SqIndex **out_ix) {
    *out_ix = NULL;
    if (!s || s->nupsert_cols <= 0) return 1;
    for (int ui = 0; ui < s->nupsert_cols; ui++) {
        if (!s->upsert_exprs || !s->upsert_exprs[ui]) continue;
        if (s->upsert_exprs[ui]->kind != EX_COL) continue;
        int tc = sq_table_col(t, s->upsert_exprs[ui]->name);
        if (tc < 0 && (t->wr || !sq_is_rowid_name(s->upsert_exprs[ui]->name))) return 0;
    }
    int has_expr = 0;
    for (int ui = 0; ui < s->nupsert_cols; ui++) if (s->upsert_exprs && s->upsert_exprs[ui]) has_expr = 1;
    if (!has_expr) {
        if (s->nupsert_cols == 1) {
            const char *uc = s->upsert_cols[0];
            int tc = sq_table_col(t, uc);
            if (tc >= 0 && (t->cols[tc].pk || t->cols[tc].unique)) return 1;
            if (tc == sq_rowid_alias_col(t)) return 1;
            if (tc < 0 && !t->wr && sq_is_rowid_name(uc)) return 1;
            for (int k = 0; k < t->ncons; k++) {
                if (t->cons[k].ncols != 1) continue;
                if (t->cons[k].cols[0] == tc) return 1;
            }
        } else {
            for (int k = 0; k < t->ncons; k++) {
                if (t->cons[k].ncols != s->nupsert_cols) continue;
                unsigned char *used = (unsigned char *)xmalloc((size_t)s->nupsert_cols);
                memset(used, 0, (size_t)s->nupsert_cols);
                int ok = 1;
                for (int ui = 0; ui < s->nupsert_cols && ok; ui++) {
                    int tc = sq_table_col(t, s->upsert_cols[ui]); int found = -1;
                    for (int q = 0; q < t->cons[k].ncols; q++) if (!used[q] && t->cons[k].cols[q] == tc) { found = q; break; }
                    if (found < 0) ok = 0; else used[found] = 1;
                }
                free(used);
                if (ok) return 1;
            }
        }
    }
    for (int ii = 0; ii < db->nindexes; ii++) {
        SqIndex *ix = &db->indexes[ii];
        if (!ix->unique || strcasecmp(ix->table, t->name) || ix->ncols != s->nupsert_cols) continue;
        if (ix->partial) {
            if (!s->upsert_where || !ix->partial_expr || !sq_expr_same(s->upsert_where, ix->partial_expr)) continue;
        }
        unsigned char *used = (unsigned char *)xmalloc((size_t)ix->ncols);
        memset(used, 0, (size_t)ix->ncols);
        int ok = 1;
        for (int ui = 0; ui < s->nupsert_cols && ok; ui++) {
            SqExpr *ue = (s->upsert_exprs ? s->upsert_exprs[ui] : NULL);
            const char *uc = s->upsert_cols ? s->upsert_cols[ui] : NULL;
            int found = -1;
            for (int c = 0; c < ix->ncols; c++) {
                if (used[c]) continue;
                if (ix->exprs && ix->exprs[c]) {
                    if (ue && sq_expr_same(ue, ix->exprs[c])) { found = c; break; }
                } else if (uc && ix->cols && ix->cols[c] && !strcasecmp(uc, ix->cols[c])) { found = c; break; }
            }
            if (found < 0) ok = 0; else used[found] = 1;
        }
        free(used);
        if (ok) { *out_ix = ix; return 1; }
    }
    return 0;
}
static int sq_check_unique_indexes(VM *vm, SqDb *db, SqTable *t, SqRow *cand, int skip_row, int *which_col) {
    for (int ii = 0; ii < db->nindexes; ii++) {
        SqIndex *ix = &db->indexes[ii];
        if (!ix->unique || strcasecmp(ix->table, t->name)) continue;
        if (!sq_index_where_active(vm, db, t, ix, cand)) continue;
        for (int ri = 0; ri < t->nrow; ri++) {
            if (ri == skip_row || !t->rows[ri]) continue;
            if (!sq_index_where_active(vm, db, t, ix, t->rows[ri])) continue;
            if (sq_index_dup_row(vm, db, t, ix, cand, t->rows[ri])) {
                if (which_col) *which_col = (ix->exprs && ix->exprs[0]) ? -1 : sq_table_col(t, ix->cols[0]);
                return 0;
            }
        }
    }
    return 1;
}
static char *sq_unique_index_error(VM *vm, SqTable *t, SqDb *db, SqRow *cand, int skip_row) {
    for (int ii = 0; ii < db->nindexes; ii++) {
        SqIndex *ix = &db->indexes[ii];
        if (!ix->unique || strcasecmp(ix->table, t->name)) continue;
        if (!sq_index_where_active(vm, db, t, ix, cand)) continue;
        for (int ri = 0; ri < t->nrow; ri++) {
            if (ri == skip_row || !t->rows[ri]) continue;
            if (!sq_index_where_active(vm, db, t, ix, t->rows[ri])) continue;
            if (sq_index_dup_row(vm, db, t, ix, cand, t->rows[ri])) {
                Buf b; buf_init(&b); buf_append(&b, "UNIQUE constraint failed: ");
                int has_expr = 0; for (int k = 0; k < ix->ncols; k++) if (ix->exprs && ix->exprs[k]) has_expr = 1;
                if (has_expr) { buf_append(&b, "index '"); buf_append(&b, ix->name ? ix->name : ""); buf_putc(&b, '\''); }
                else for (int k = 0; k < ix->ncols; k++) { if (k) buf_append(&b, ", "); buf_append(&b, t->name); buf_putc(&b, '.'); buf_append(&b, ix->cols[k] ? ix->cols[k] : ""); }
                return buf_take(&b);
            }
        }
    }
    return NULL;
}
static int sq_replace_find_conflict(VM *vm, SqTable *t, SqDb *db, SqVal *vals, long long cand_rowid, int skip_idx) {
    int which = -1;
    int r = sq_row_conflict(t, skip_idx, vals, &which);
    if (r >= 0) return r;
    if (db->nindexes > 0) {
        SqRow cr; memset(&cr, 0, sizeof(cr)); cr.vals = vals; cr.rowid = cand_rowid;
        for (int ii = 0; ii < db->nindexes; ii++) {
            SqIndex *ix = &db->indexes[ii];
            if (!ix->unique || strcasecmp(ix->table, t->name)) continue;
            if (!sq_index_where_active(vm, db, t, ix, &cr)) continue;
            for (int rr = 0; rr < t->nrow; rr++) {
                if (rr == skip_idx || !t->rows[rr]) continue;
                if (!sq_index_where_active(vm, db, t, ix, t->rows[rr])) continue;
                if (sq_index_dup_row(vm, db, t, ix, &cr, t->rows[rr])) return rr;
            }
        }
    }
    return -1;
}
static void sq_pragma_add_info(SqResult *res, const char *name, int builtin, const char *type, int narg, int flags) {
    const char *cn[6] = {"name","builtin","type","enc","narg","flags"};
    if (!res->names) sq_res_init_cols(res, cn, 6);
    SqVal *v = (SqVal *)xmalloc(sizeof(SqVal) * 6);
    sqval_text(&v[0], name, -1); sqval_int(&v[1], builtin); sqval_text(&v[2], type, -1);
    sqval_text(&v[3], "utf8", -1); sqval_int(&v[4], narg); sqval_int(&v[5], flags);
    sq_res_push_row(res, v);
}
typedef struct { const char *name; char type; int narg; int flags; } SqPragmaFn;
static const SqPragmaFn g_sq_pragma_fns[] = {
    {"abs",'s',1,2099200},{"acos",'s',1,2099200},{"acosh",'s',1,2099200},
    {"asin",'s',1,2099200},{"asinh",'s',1,2099200},{"atan",'s',1,2099200},
    {"atan2",'s',2,2099200},{"atanh",'s',1,2099200},{"avg",'w',1,2097152},
    {"bm25",'s',-1,0},{"ceil",'s',1,2099200},{"ceiling",'s',1,2099200},
    {"changes",'s',0,2097152},{"char",'s',-1,2099200},{"coalesce",'s',-4,2099200},
    {"concat",'s',-3,2099200},{"concat_ws",'s',-4,2099200},{"cos",'s',1,2099200},
    {"cosh",'s',1,2099200},{"count",'w',0,2097152},{"count",'w',1,2097152},
    {"cume_dist",'w',0,2097152},{"current_date",'s',0,2097152},{"current_time",'s',0,2097152},
    {"current_timestamp",'s',0,2097152},{"date",'s',-1,2099200},{"datetime",'s',-1,2099200},
    {"degrees",'s',1,2099200},{"dense_rank",'w',0,2097152},{"exp",'s',1,2099200},
    {"first_value",'w',1,2097152},{"floor",'s',1,2099200},{"format",'s',-1,2099200},
    {"glob",'s',2,2099200},{"group_concat",'w',1,2097152},{"group_concat",'w',2,2097152},
    {"hex",'s',1,2099200},{"highlight",'s',-1,0},{"if",'s',-4,2099200},{"ifnull",'s',2,2099200},
    {"iif",'s',-4,2099200},{"instr",'s',2,2099200},{"json",'s',1,2099200},
    {"json_array",'s',-1,3147776},{"json_array_insert",'s',-1,3147776},
    {"json_array_length",'s',1,2099200},{"json_array_length",'s',2,2099200},
    {"json_error_position",'s',1,2099200},{"json_extract",'s',-1,2099200},
    {"json_group_array",'w',1,3147776},{"json_group_object",'w',2,3147776},
    {"json_insert",'s',-1,3147776},{"json_object",'s',-1,3147776},
    {"json_patch",'s',2,2099200},{"json_pretty",'s',1,2099200},{"json_pretty",'s',2,2099200},
    {"json_quote",'s',1,3147776},{"json_remove",'s',-1,2099200},{"json_replace",'s',-1,3147776},
    {"json_set",'s',-1,3147776},{"json_type",'s',1,2099200},{"json_type",'s',2,2099200},
    {"json_valid",'s',1,2099200},{"json_valid",'s',2,2099200},{"jsonb",'s',1,2099200},
    {"jsonb_array",'s',-1,3147776},{"jsonb_array_insert",'s',-1,3147776},
    {"jsonb_extract",'s',-1,2099200},{"jsonb_group_array",'w',1,3147776},
    {"jsonb_group_object",'w',2,3147776},{"jsonb_insert",'s',-1,3147776},
    {"jsonb_object",'s',-1,3147776},{"jsonb_patch",'s',2,2099200},
    {"jsonb_remove",'s',-1,2099200},{"jsonb_replace",'s',-1,3147776},
    {"jsonb_set",'s',-1,3147776},{"julianday",'s',-1,2099200},
    {"lag",'w',1,2097152},{"lag",'w',2,2097152},{"lag",'w',3,2097152},
    {"last_insert_rowid",'s',0,2097152},{"last_value",'w',1,2097152},
    {"lead",'w',1,2097152},{"lead",'w',2,2097152},{"lead",'w',3,2097152},
    {"length",'s',1,2099200},{"likelihood",'s',2,2099200},{"like",'s',2,2099200},
    {"like",'s',3,2099200},{"ln",'s',1,2099200},{"log",'s',1,2099200},
    {"log",'s',2,2099200},{"log10",'s',1,2099200},{"log2",'s',1,2099200},
    {"lower",'s',1,2099200},{"ltrim",'s',1,2099200},{"ltrim",'s',2,2099200},
    {"max",'s',-3,2099200},{"max",'w',1,2097152},{"min",'s',-3,2099200},
    {"min",'w',1,2097152},{"mod",'s',2,2099200},{"nth_value",'w',2,2097152},
    {"ntile",'w',1,2097152},{"nullif",'s',2,2099200},{"octet_length",'s',1,2099200},
    {"percent_rank",'w',0,2097152},{"pi",'s',0,2099200},{"pow",'s',2,2099200},
    {"power",'s',2,2099200},{"printf",'s',-1,2099200},{"quote",'s',1,2099200},
    {"radians",'s',1,2099200},{"random",'s',0,2097152},{"randomblob",'s',1,2097152},
    {"rank",'w',0,2097152},{"replace",'s',3,2099200},{"round",'s',1,2099200},
    {"round",'s',2,2099200},{"row_number",'w',0,2097152},{"rtrim",'s',1,2099200},
    {"rtrim",'s',2,2099200},{"sign",'s',1,2099200},{"sin",'s',1,2099200},
    {"sinh",'s',1,2099200},{"snippet",'s',-1,0},{"sqrt",'s',1,2099200},
    {"sqlite_compileoption_get",'s',1,2097152},{"sqlite_compileoption_used",'s',1,2097152},{"sqlite_log",'s',2,524288},{"sqlite_source_id",'s',0,2097152},
    {"sqlite_version",'s',0,2097152},{"strftime",'s',-1,2099200},{"string_agg",'w',2,2097152},
    {"substr",'s',2,2099200},{"substr",'s',3,2099200},{"substring",'s',2,2099200},
    {"substring",'s',3,2099200},{"subtype",'s',1,3147776},{"sum",'w',1,2097152},{"tan",'s',1,2099200},
    {"tanh",'s',1,2099200},{"time",'s',-1,2099200},{"timediff",'s',2,2099200},
    {"total",'w',1,2097152},{"total_changes",'s',0,2097152},{"trim",'s',1,2099200},
    {"trim",'s',2,2099200},{"trunc",'s',1,2099200},{"typeof",'s',1,2099200},
    {"unhex",'s',1,2099200},{"unhex",'s',2,2099200},{"unicode",'s',1,2099200},{"unixepoch",'s',-1,2099200},
    {"unistr",'s',1,2099200},{"unlikely",'s',1,2099200},{"upper",'s',1,2099200},
    {"unistr_quote",'s',1,2099200},
    {"likely",'s',1,2099200},
    {"zeroblob",'s',1,2099200},{"->",'s',2,2099200},{"->>",'s',2,2099200}
};
static const char *const g_sq_pragma_names[] = {
    "analysis_limit","application_id","auto_vacuum","automatic_index","busy_timeout",
    "cache_size","cache_spill","case_sensitive_like","cell_size_check","checkpoint_fullfsync",
    "collation_list","compile_options","count_changes","data_version",
    "database_list","default_cache_size","defer_foreign_keys","empty_result_callbacks","encoding","foreign_key_check",
    "foreign_key_list","foreign_keys","freelist_count","full_column_names","fullfsync","function_list",
    "hard_heap_limit","ignore_check_constraints","incremental_vacuum","index_info","index_list","index_xinfo",
    "integrity_check","journal_mode","journal_size_limit","legacy_alter_table","locking_mode",
    "max_page_count","mmap_size","module_list","optimize","page_count","page_size","pragma_list",
    "query_only","quick_check","read_uncommitted","recursive_triggers","reverse_unordered_selects",
    "schema_version","secure_delete","short_column_names","shrink_memory","soft_heap_limit",
    "synchronous","table_info","table_list","table_xinfo","temp_store","temp_store_directory","threads","trusted_schema",
    "user_version","wal_autocheckpoint","wal_checkpoint","writable_schema"
};
static int sq_expr_unknown_func(SqDb *db, SqExpr *e, char *msg, size_t cap) {
    if (!e) return 0;
    if (e->kind == EX_FUNC && e->name) {
        int known = 0;
        size_t nf = sizeof(g_sq_pragma_fns) / sizeof(g_sq_pragma_fns[0]);
        for (size_t i = 0; i < nf; i++) if (!strcasecmp(g_sq_pragma_fns[i].name, e->name)) { known = 1; break; }
        if (!known) for (SqFunc *uf = db ? db->funcs : NULL; uf; uf = uf->next) if (uf->name && !strcasecmp(uf->name, e->name)) { known = 1; break; }
        if (!known && !strcasecmp(e->name, "if")) known = 1;
        if (!known) { snprintf(msg, cap, "no such function: %s", e->name); return 1; }
    }
    if (sq_expr_unknown_func(db, e->a, msg, cap) || sq_expr_unknown_func(db, e->b, msg, cap) || sq_expr_unknown_func(db, e->c, msg, cap)) return 1;
    for (int i = 0; i < e->nargs; i++) if (sq_expr_unknown_func(db, e->args ? e->args[i] : NULL, msg, cap)) return 1;
    for (int i = 0; i < e->ncase; i++) { if (sq_expr_unknown_func(db, e->when_e ? e->when_e[i] : NULL, msg, cap) || sq_expr_unknown_func(db, e->then_e ? e->then_e[i] : NULL, msg, cap)) return 1; }
    if (sq_expr_unknown_func(db, e->else_e, msg, cap) || sq_expr_unknown_func(db, e->filter, msg, cap)) return 1;
    for (int i = 0; i < e->nwparts; i++) if (sq_expr_unknown_func(db, e->wparts ? e->wparts[i] : NULL, msg, cap)) return 1;
    for (int i = 0; i < e->nworder; i++) if (sq_expr_unknown_func(db, e->worder[i].e, msg, cap)) return 1;
    if (sq_expr_unknown_func(db, e->fstart_expr, msg, cap) || sq_expr_unknown_func(db, e->fend_expr, msg, cap)) return 1;
    for (int i = 0; i < e->naorder; i++) if (sq_expr_unknown_func(db, e->aorder[i].e, msg, cap)) return 1;
    return 0;
}
static SqTable *sq_table_for_index(SqDb *db, SqIndex *ix) {
    if (!db || !ix) return NULL;
    if (ix->temp) return sq_find_table_ns(db, ix->table, 1);
    if (ix->table && strchr(ix->table, '.')) return sq_find_table(db, ix->table);
    return sq_find_table_ns(db, ix->table, 0);
}
static SqIndex *sq_pragma_find_index(SqDb *db, const char *pschema, const char *arg) {
    if (pschema && !strcasecmp(pschema, "main")) return sq_find_index_ns(db, arg, 0);
    if (pschema && !strcasecmp(pschema, "temp")) return sq_find_index_ns(db, arg, 1);
    return sq_find_index(db, arg);
}
static int sq_pragma_optimize(VM *vm, SqDb *db, const char *arg);
static double sq_db_struct_pages(SqDb *db) {
    if (!db) return 0.0;
    int nt = 0, ni = 0, nai = 0, nv = 0, ntr = 0;
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (!t || !t->name || t->temp || strchr(t->name, '.')) continue;
        nt++; nai += sq_table_autoindex_count(t);
    }
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *x = &db->indexes[i];
        if (x->name && x->sql && !x->temp && !strchr(x->name, '.')) ni++;
    }
    for (int i = 0; i < db->nviews; i++) {
        SqView *v = &db->views[i];
        if (v->name && v->sql && !v->temp && !strchr(v->name, '.')) nv++;
    }
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *x = &db->triggers[i];
        if (x->name && x->sql && !x->temp && !strchr(x->name, '.')) ntr++;
    }
    if (!nt && !ni && !nv && !ntr) return 0.0;
    return (double)(1 + nt + ni + nai);
}
static int sq_exec_pragma(VM *vm, SqDb *db, SqStmt *s, SqResult *res) {
    const char *name = s->table ? s->table : "";
    const char *arg = s->pragma_has_arg ? s->pragma_arg : NULL;
    const char *pdot = name ? strchr(name, '.') : NULL;
    char pschema_buf[128]; const char *pschema = NULL;
    char *parg_alloc = NULL;
    if (pdot) {
        size_t pl = (size_t)(pdot - name); char pre[128];
        if (pl < sizeof(pre)) { memcpy(pre, name, pl); pre[pl] = 0;
            if (strcasecmp(pre, "main") && strcasecmp(pre, "temp") && sq_schema_find(db, pre) < 0) {
                char m[200]; snprintf(m, sizeof(m), "unknown database %s", pre); sq_throw_sql(vm, m); return 0;
            }
            snprintf(pschema_buf, sizeof(pschema_buf), "%s", pre); pschema = pschema_buf;
            name = pdot + 1;
            if (arg && arg[0] && !strchr(arg, '.') && strcasecmp(pre, "main") && strcasecmp(pre, "temp") &&
                (!strcasecmp(name, "table_info") || !strcasecmp(name, "table_xinfo") || !strcasecmp(name, "index_list") ||
                 !strcasecmp(name, "index_info") || !strcasecmp(name, "index_xinfo") || !strcasecmp(name, "foreign_key_list"))) {
                parg_alloc = (char *)xmalloc(pl + 1 + strlen(arg) + 1); sprintf(parg_alloc, "%s.%s", pre, arg); arg = parg_alloc;
            }
        }
    }
    sq_res_init_cols(res, NULL, 0);
    if (!strcasecmp(name, "table_info") || !strcasecmp(name, "table_xinfo")) {
        int xinfo = !strcasecmp(name, "table_xinfo");
        const char *cn[6] = {"cid","name","type","notnull","dflt_value","pk"};
        const char *cxi[7] = {"cid","name","type","notnull","dflt_value","pk","hidden"};
        sq_result_free(res); sq_res_init_cols(res, xinfo ? cxi : cn, xinfo ? 7 : 6);
        if (!arg) return 1;
        SqTable *t;
        if (pschema && !strcasecmp(pschema, "main")) t = sq_find_table_ns(db, arg, 0);
        else if (pschema && !strcasecmp(pschema, "temp")) t = sq_find_table_ns(db, arg, 1);
        else {
            t = sq_find_table(db, arg);
            if (t && pschema) {
                char ppre[128];
                if (sq_name_schema_prefix(t->name, ppre, sizeof(ppre)) && strcasecmp(ppre, pschema)) t = NULL;
                else if (!strchr(t->name, '.') && !t->temp) t = NULL;
            }
        }
        char vtmp[96]; int vmade = 0; int mtmp = 0;
        if (!t && sq_is_master_name(arg)) { sq_master_materialize(db); t = sq_find_table(db, arg); mtmp = 1; }
        if (!t) {
            SqView *v = NULL;
            if (pschema && !strcasecmp(pschema, "main")) v = strchr(arg, '.') ? sq_find_view(db, arg) : sq_find_view_ns(db, arg, 0);
            else if (pschema && !strcasecmp(pschema, "temp")) v = sq_find_view_ns(db, sq_name_local(arg), 1);
            else v = sq_find_view(db, arg);
            if (v) {
                if (!sq_view_materialize(vm, db, v, vtmp, &g_sq_view_seq)) return 0;
                t = sq_find_table(db, vtmp); vmade = 1;
            }
        }
        if (t) {
            int nc = t->ncol;
            for (int i = 0; i < nc; i++) {
                int nf = xinfo ? 7 : 6;
                SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)nf);
                sqval_int(&vals[0], i);
                sqval_text(&vals[1], t->cols[i].name ? t->cols[i].name : "", -1);
                sqval_text(&vals[2], t->cols[i].type ? t->cols[i].type : "", -1);
                sqval_int(&vals[3], t->cols[i].notnull ? 1 : 0);
                if (t->cols[i].has_default) { char *dt = sq_default_literal_text(&t->cols[i].def); sqval_text(&vals[4], dt, -1); free(dt); }
                else sqval_null(&vals[4]);
                sqval_int(&vals[5], sq_table_pk_ord(t, i));
                if (xinfo) sqval_int(&vals[6], t->cols[i].generated ? (t->cols[i].gen_stored ? 3 : 2) : 0);
                if (xinfo || !t->cols[i].generated) sq_res_push_row(res, vals); else { for (int z = 0; z < nf; z++) sqval_free(&vals[z]); free(vals); }
            }
        }
        if (vmade) sq_db_remove_table(db, vtmp);
        if (mtmp) sq_master_remove(db);
        return 1;
    }
    if (!strcasecmp(name, "table_list")) {
        const char *cn[6] = {"schema","name","type","ncol","wr","strict"};
        sq_result_free(res); sq_res_init_cols(res, cn, 6);
        for (int i = 0; i < db->ntables; i++) {
            SqTable *t = db->tables[i];
            const char *sch = t->temp ? "temp" : "main"; const char *lnm = t->name; char sbuf[128];
            if (!t->temp && t->name && strchr(t->name, '.')) { const char *d = strchr(t->name, '.'); size_t l = (size_t)(d - t->name); if (l >= sizeof(sbuf)) l = sizeof(sbuf) - 1; memcpy(sbuf, t->name, l); sbuf[l] = 0; sch = sbuf; lnm = d + 1; }
            if (pschema && strcasecmp(pschema, sch)) continue;
            if (arg && arg[0] && strcasecmp(arg, lnm) && strcasecmp(arg, t->name)) continue;
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
            sqval_text(&vals[0], sch, -1); sqval_text(&vals[1], lnm, -1); sqval_text(&vals[2], (t->fts || t->vocab) ? "virtual" : "table", -1);
            sqval_int(&vals[3], t->ncol); sqval_int(&vals[4], t->wr ? 1 : 0); sqval_int(&vals[5], t->strict ? 1 : 0);
            sq_res_push_row(res, vals);
        }
        for (int i = 0; i < db->nviews; i++) {
            SqView *vw = &db->views[i]; const char *sch = vw->temp ? "temp" : "main"; const char *lnm = vw->name; char sbuf[128];
            if (!vw->temp && vw->name && strchr(vw->name, '.')) { size_t l = (size_t)(strchr(vw->name, '.') - vw->name); if (l >= sizeof(sbuf)) l = sizeof(sbuf) - 1; memcpy(sbuf, vw->name, l); sbuf[l] = 0; sch = sbuf; lnm = strchr(vw->name, '.') + 1; }
            if (pschema && strcasecmp(pschema, sch)) continue;
            if (arg && arg[0] && strcasecmp(arg, lnm) && strcasecmp(arg, vw->name)) continue;
            int vnc = vw->ncols;
            if (vnc == 0 && vw->query) {
                SqResult vr; memset(&vr, 0, sizeof(vr));
                if (sq_view_exec_result(vm, db, vw, &vr)) vnc = vr.ncol;
                sq_result_free(&vr);
            }
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
            sqval_text(&vals[0], sch, -1); sqval_text(&vals[1], lnm, -1); sqval_text(&vals[2], "view", -1);
            sqval_int(&vals[3], vnc); sqval_int(&vals[4], 0); sqval_int(&vals[5], 0);
            sq_res_push_row(res, vals);
        }
        if ((!pschema || !strcasecmp(pschema, "main")) && (!arg || !arg[0] || !strcasecmp(arg, "sqlite_schema"))) {
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
            sqval_text(&vals[0], "main", -1); sqval_text(&vals[1], "sqlite_schema", -1); sqval_text(&vals[2], "table", -1);
            sqval_int(&vals[3], 5); sqval_int(&vals[4], 0); sqval_int(&vals[5], 0); sq_res_push_row(res, vals);
        }
        if ((!pschema || !strcasecmp(pschema, "temp")) && (!arg || !arg[0] || !strcasecmp(arg, "sqlite_temp_schema"))) {
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
            sqval_text(&vals[0], "temp", -1); sqval_text(&vals[1], "sqlite_temp_schema", -1); sqval_text(&vals[2], "table", -1);
            sqval_int(&vals[3], 5); sqval_int(&vals[4], 0); sqval_int(&vals[5], 0); sq_res_push_row(res, vals);
        }
        for (int si = 0; si < db->nschemas; si++) {
            const char *sn = db->schemas[si].name;
            if (pschema && strcasecmp(pschema, sn)) continue;
            if (arg && arg[0] && strcasecmp(arg, "sqlite_schema")) continue;
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
            sqval_text(&vals[0], sn, -1); sqval_text(&vals[1], "sqlite_schema", -1); sqval_text(&vals[2], "table", -1);
            sqval_int(&vals[3], 5); sqval_int(&vals[4], 0); sqval_int(&vals[5], 0); sq_res_push_row(res, vals);
        }
        return 1;
    }
    if (!strcasecmp(name, "index_list")) {
        const char *cn[5] = {"seq","name","unique","origin","partial"};
        sq_result_free(res); sq_res_init_cols(res, cn, 5);
        if (arg) {
            int seq = 0;
            int want_temp = -1;
            SqTable *at;
            if (pschema && !strcasecmp(pschema, "main")) at = sq_find_table_ns(db, arg, 0);
            else if (pschema && !strcasecmp(pschema, "temp")) at = sq_find_table_ns(db, arg, 1);
            else {
                at = sq_find_table(db, arg);
                if (pschema && at) {
                    char ppre[128];
                    if (sq_name_schema_prefix(at->name, ppre, sizeof(ppre)) && strcasecmp(ppre, pschema)) at = NULL;
                    else if (!strchr(at->name, '.') && !at->temp) at = NULL;
                }
            }
            if (at) want_temp = at->temp ? 1 : 0;
            else if (!pschema && !strchr(arg, '.')) want_temp = 0;
            for (int ii = db->nindexes - 1; ii >= 0; ii--) {
                SqIndex *ix = &db->indexes[ii];
                if (!sq_obj_local_eq(ix->table, arg)) continue;
                if (at) { if (!sq_table_in_schema(at, ix->name, ix->temp)) continue; }
                else if (want_temp >= 0 && ix->temp != want_temp) continue;
                SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 5);
                sqval_int(&vals[0], seq++); sqval_text(&vals[1], sq_name_local(ix->name), -1); sqval_int(&vals[2], ix->unique ? 1 : 0);
                sqval_text(&vals[3], "c", -1); sqval_int(&vals[4], ix->partial ? 1 : 0);
                sq_res_push_row(res, vals);
            }
            if (at) {
                int nai = sq_table_autoindex_count(at);
                for (int ai = nai; ai >= 1; ai--) {
                    int is_pk = 0;
                    if (sq_table_autoindex_col(at, ai, &is_pk) < 0) continue;
                    char aname[256]; snprintf(aname, sizeof(aname), "sqlite_autoindex_%s_%d", sq_name_local(at->name), ai);
                    SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 5);
                    sqval_int(&vals[0], seq++); sqval_text(&vals[1], aname, -1); sqval_int(&vals[2], 1);
                    sqval_text(&vals[3], is_pk ? "pk" : "u", -1); sqval_int(&vals[4], 0);
                    sq_res_push_row(res, vals);
                }
            }
        }
        return 1;
    }
    if (!strcasecmp(name, "index_info")) {
        const char *cn[3] = {"seqno","cid","name"};
        sq_result_free(res); sq_res_init_cols(res, cn, 3);
        if (arg) {
            SqIndex *ix = sq_pragma_find_index(db, pschema, arg);
            SqTable *t = ix ? sq_table_for_index(db, ix) : NULL;
            if (ix && t) {
                for (int k = 0; k < ix->ncols; k++) {
                    SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 3);
                    int is_expr = ix->exprs && ix->exprs[k];
                    sqval_int(&vals[0], k); sqval_int(&vals[1], is_expr ? -2 : sq_table_col(t, ix->cols[k]));
                    if (is_expr) sqval_null(&vals[2]); else sqval_text(&vals[2], ix->cols[k] ? ix->cols[k] : "", -1);
                    sq_res_push_row(res, vals);
                }
            } else {
                SqTable *at = NULL; int anum = 0;
                int ai_wt = -1; const char *ai_sch = NULL;
                if (pschema) {
                    if (!strcasecmp(pschema, "main")) ai_wt = 0;
                    else if (!strcasecmp(pschema, "temp")) ai_wt = 1;
                    else ai_sch = pschema;
                }
                if (sq_find_autoindex(db, arg, ai_wt, ai_sch, &at, &anum)) {
                    int acols[64], anc = 0, ais_pk = 0;
                    if (sq_table_autoindex_info(at, anum, acols, &anc, &ais_pk) >= 0) {
                        for (int k = 0; k < anc; k++) {
                            int ci = acols[k];
                            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 3);
                            sqval_int(&vals[0], k); sqval_int(&vals[1], ci);
                            sqval_text(&vals[2], (ci >= 0 && ci < at->ncol && at->cols[ci].name) ? at->cols[ci].name : "", -1);
                            sq_res_push_row(res, vals);
                        }
                    }
                }
            }
        }
        return 1;
    }
    if (!strcasecmp(name, "index_xinfo")) {
        const char *cn[6] = {"seqno","cid","name","desc","coll","key"};
        sq_result_free(res); sq_res_init_cols(res, cn, 6);
        if (arg) {
            SqIndex *ix = sq_pragma_find_index(db, pschema, arg);
            SqTable *t = ix ? sq_table_for_index(db, ix) : NULL;
            int seq = 0;
            if (ix && t) {
                for (int k = 0; k < ix->ncols; k++) {
                    SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
                    int is_expr = ix->exprs && ix->exprs[k];
                    sqval_int(&vals[0], seq++); sqval_int(&vals[1], is_expr ? -2 : sq_table_col(t, ix->cols[k]));
                    if (is_expr) sqval_null(&vals[2]); else sqval_text(&vals[2], ix->cols[k] ? ix->cols[k] : "", -1);
                    sqval_int(&vals[3], ix->desc && ix->desc[k] ? 1 : 0);
                    int xci = is_expr ? -1 : sq_table_col(t, ix->cols[k]);
                    const char *xcl = (ix->colls && ix->colls[k]) ? ix->colls[k] : ((xci >= 0 && t->cols[xci].coll) ? t->cols[xci].coll : "BINARY");
                    sqval_text(&vals[4], xcl, -1); sqval_int(&vals[5], 1);
                    sq_res_push_row(res, vals);
                }
                SqVal *aux = (SqVal *)xmalloc(sizeof(SqVal) * 6);
                sqval_int(&aux[0], seq); sqval_int(&aux[1], -1); sqval_null(&aux[2]);
                sqval_int(&aux[3], 0); sqval_text(&aux[4], "BINARY", -1); sqval_int(&aux[5], 0);
                sq_res_push_row(res, aux);
            } else {
                SqTable *at = NULL; int anum = 0;
                int ai_wt = -1; const char *ai_sch = NULL;
                if (pschema) {
                    if (!strcasecmp(pschema, "main")) ai_wt = 0;
                    else if (!strcasecmp(pschema, "temp")) ai_wt = 1;
                    else ai_sch = pschema;
                }
                if (sq_find_autoindex(db, arg, ai_wt, ai_sch, &at, &anum)) {
                    int acols[64], anc = 0, ais_pk = 0;
                    if (sq_table_autoindex_info(at, anum, acols, &anc, &ais_pk) >= 0) {
                        int xseq = 0;
                        for (int k = 0; k < anc; k++) {
                            int ci = acols[k];
                            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
                            sqval_int(&vals[0], xseq++); sqval_int(&vals[1], ci);
                            sqval_text(&vals[2], (ci >= 0 && ci < at->ncol && at->cols[ci].name) ? at->cols[ci].name : "", -1);
                            sqval_int(&vals[3], 0);
                            sqval_text(&vals[4], (ci >= 0 && ci < at->ncol && at->cols[ci].coll) ? at->cols[ci].coll : "BINARY", -1); sqval_int(&vals[5], 1);
                            sq_res_push_row(res, vals);
                        }
                        if (at->wr) {
                            int pkcols[64], npk = 0;
                            if (!ais_pk) {
                                int nai2 = sq_table_autoindex_count(at);
                                for (int ai2 = 1; ai2 <= nai2; ai2++) {
                                    int p2 = 0;
                                    if (sq_table_autoindex_info(at, ai2, pkcols, &npk, &p2) >= 0 && p2) break;
                                    npk = 0;
                                }
                            }
                            for (int ci = 0; ci < at->ncol; ci++) {
                                int seen = 0; for (int k = 0; k < anc; k++) if (acols[k] == ci) seen = 1;
                                if (ais_pk) { } else { int inpk = 0; for (int k = 0; k < npk; k++) if (pkcols[k] == ci) inpk = 1; if (!inpk) continue; }
                                if (seen) continue;
                                SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 6);
                                sqval_int(&vals[0], xseq++); sqval_int(&vals[1], ci);
                                sqval_text(&vals[2], at->cols[ci].name ? at->cols[ci].name : "", -1);
                                sqval_int(&vals[3], 0);
                                sqval_text(&vals[4], at->cols[ci].coll ? at->cols[ci].coll : "BINARY", -1); sqval_int(&vals[5], 0);
                                sq_res_push_row(res, vals);
                            }
                        } else {
                            SqVal *aux = (SqVal *)xmalloc(sizeof(SqVal) * 6);
                            sqval_int(&aux[0], xseq); sqval_int(&aux[1], -1); sqval_null(&aux[2]);
                            sqval_int(&aux[3], 0); sqval_text(&aux[4], "BINARY", -1); sqval_int(&aux[5], 0);
                            sq_res_push_row(res, aux);
                        }
                    }
                }
            }
        }
        return 1;
    }
    if (!strcasecmp(name, "foreign_key_list")) {
        const char *cn[8] = {"id","seq","table","from","to","on_update","on_delete","match"};
        sq_result_free(res); sq_res_init_cols(res, cn, 8);
        static const char *anames[] = {"NO ACTION","RESTRICT","CASCADE","SET NULL","SET DEFAULT"};
        SqTable *ft = NULL;
        if (arg) {
            if (pschema && !strcasecmp(pschema, "main")) ft = strchr(arg, '.') ? sq_find_table(db, arg) : sq_find_table_ns(db, arg, 0);
            else if (pschema && !strcasecmp(pschema, "temp")) ft = sq_find_table_ns(db, sq_name_local(arg), 1);
            else ft = sq_find_table(db, arg);
        }
        if (ft && arg) {
            for (int i = 0; i < ft->ncol; i++) if (!strcasecmp(ft->cols[i].name, arg)) { int isc = 0; for (int j = 0; j < i; j++) if (!strcasecmp(ft->cols[j].name, arg)) isc = 1; if (!isc || arg) {} }
        }
        if (ft) {
            int id = 0;
            for (int fi = ft->nfks - 1; fi >= 0; fi--) {
                SqFK *f = &ft->fks[fi];
                const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
                if (nt < 0) nt = 0;
                for (int k = 0; k < f->nfrom; k++) {
                    SqVal *v = (SqVal *)xmalloc(sizeof(SqVal) * 8);
                    sqval_int(&v[0], id); sqval_int(&v[1], k); sqval_text(&v[2], f->ref_table ? f->ref_table : "", -1);
                    sqval_text(&v[3], (f->from[k] >= 0 && f->from[k] < ft->ncol && ft->cols[f->from[k]].name) ? ft->cols[f->from[k]].name : "", -1);
                    if (f->nto > 0 && k < nt && tcols[k]) sqval_text(&v[4], tcols[k], -1); else sqval_null(&v[4]);
                    sqval_text(&v[5], anames[f->on_update >= 0 && f->on_update <= 5 ? f->on_update : 0], -1);
                    sqval_text(&v[6], anames[f->on_delete >= 0 && f->on_delete <= 5 ? f->on_delete : 0], -1);
                    sqval_text(&v[7], "NONE", -1);
                    sq_res_push_row(res, v);
                }
                id++;
            }
        }
        return 1;
    }
    if (!strcasecmp(name, "foreign_key_check")) {
        const char *cn[4] = {"table","rowid","parent","fkid"};
        sq_result_free(res); sq_res_init_cols(res, cn, 4);
        for (int ti = 0; ti < db->ntables; ti++) {
            SqTable *ct = db->tables[ti];
            if (!ct || ct->nfks == 0) continue;
            if (arg && arg[0] && strcasecmp(arg, ct->name)) continue;
            int id = 0;
            for (int fi = ct->nfks - 1; fi >= 0; fi--) {
                SqFK *f = &ct->fks[fi];
                for (int r = 0; r < ct->nrow; r++) {
                    SqRow *row = ct->rows[r]; if (!row) continue;
                    if (!sq_fk_child_ok(vm, db, ct, f, row->vals)) {
                        SqVal *v = (SqVal *)xmalloc(sizeof(SqVal) * 4);
                        sqval_text(&v[0], ct->name, -1); sqval_int(&v[1], sq_row_rowid(ct, row));
                        sqval_text(&v[2], f->ref_table ? f->ref_table : "", -1); sqval_int(&v[3], id);
                        sq_res_push_row(res, v);
                    }
                }
                id++;
            }
        }
        return 1;
    }
    if (!strcasecmp(name, "database_list")) {
        const char *cn[3] = {"seq","name","file"};
        sq_result_free(res); sq_res_init_cols(res, cn, 3);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 3);
        sqval_int(&vals[0], 0); sqval_text(&vals[1], "main", -1);
        if (!db->path || !db->path[0] || !strcmp(db->path, ":memory:")) sqval_text(&vals[2], "", 0); else sqval_text(&vals[2], db->path, -1);
        sq_res_push_row(res, vals);
        if (db->temp_used) {
            SqVal *tv = (SqVal *)xmalloc(sizeof(SqVal) * 3);
            sqval_int(&tv[0], 1); sqval_text(&tv[1], "temp", -1); sqval_text(&tv[2], "", 0);
            sq_res_push_row(res, tv);
        }
        for (int si = 0; si < db->nschemas; si++) {
            SqVal *sv = (SqVal *)xmalloc(sizeof(SqVal) * 3);
            sqval_int(&sv[0], 2 + si); sqval_text(&sv[1], db->schemas[si].name, -1);
            const char *sp = db->schemas[si].path;
            if (sp && (!strcmp(sp, ":memory:") || !sp[0])) sp = "";
            sqval_text(&sv[2], sp ? sp : "", -1);
            sq_res_push_row(res, sv);
        }
        return 1;
    }
    if (!strcasecmp(name, "foreign_keys")) {
        if (arg) { if (!db->tx) db->foreign_keys = sq_pragma_truth_arg(arg); return 1; }
        const char *cn[1] = {"foreign_keys"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_int(&vals[0], db->foreign_keys ? 1 : 0); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "defer_foreign_keys")) {
        if (arg) { db->defer_fk = sq_pragma_truth_arg(arg); return 1; }
        const char *cn[1] = {"defer_foreign_keys"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_int(&vals[0], db->defer_fk ? 1 : 0); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "recursive_triggers")) {
        if (arg) { db->recursive_triggers = sq_pragma_truth_arg(arg); return 1; }
        const char *cn[1] = {"recursive_triggers"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_int(&vals[0], db->recursive_triggers ? 1 : 0); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "journal_mode")) {
        int ismem = !db->path || !db->path[0] || !strcmp(db->path, ":memory:");
        char low[64]; low[0] = 0;
        if (arg) {
            snprintf(low, sizeof(low), "%s", arg); for (char *q = low; *q; q++) if (*q >= 'A' && *q <= 'Z') *q = (char)(*q - 'A' + 'a');
            if (strcmp(low, "delete") && strcmp(low, "truncate") && strcmp(low, "persist") && strcmp(low, "memory") && strcmp(low, "wal") && strcmp(low, "off")) {
                sq_throw_sql(vm, "unknown journal mode"); return 0;
            }
        }
        if (!ismem) {
            if (arg && low[0]) {
                snprintf(db->journal_mode, sizeof(db->journal_mode), "%s", low);
                if (!db->tx) sq_db_save(db);
            } else if (!db->journal_mode[0]) snprintf(db->journal_mode, sizeof(db->journal_mode), "delete");
        }
        const char *cn[1] = {"journal_mode"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal));
        const char *jm = ismem ? "memory" : (db->journal_mode[0] ? db->journal_mode : "delete");
        sqval_text(&vals[0], jm, -1); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "user_version") || !strcasecmp(name, "application_id")) {
        int is_uv = !strcasecmp(name, "user_version");
        SqSchema *usc = NULL;
        int is_temp_sch = (pschema && !strcasecmp(pschema, "temp"));
        if (pschema && strcasecmp(pschema, "main") && !is_temp_sch) {
            int usi = sq_schema_find(db, pschema);
            if (usi >= 0) usc = &db->schemas[usi];
        }
        if (arg) {
            int val = (int)atoll(arg);
            if (usc) { if (is_uv) usc->user_version = val; else usc->application_id = val; }
            else if (is_temp_sch) { if (is_uv) db->temp_user_version = val; else db->temp_application_id = val; }
            else { if (is_uv) db->user_version = val; else db->application_id = val; }
            if (!db->tx) sq_db_save(db);
            return 1;
        }
        const char *cn[1] = {is_uv ? "user_version" : "application_id"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal));
        int outv;
        if (usc) outv = is_uv ? usc->user_version : usc->application_id;
        else if (is_temp_sch) outv = is_uv ? db->temp_user_version : db->temp_application_id;
        else outv = is_uv ? db->user_version : db->application_id;
        sqval_int(&vals[0], outv); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "schema_version")) {
        int is_temp_sch = (pschema && !strcasecmp(pschema, "temp"));
        int svi = (pschema && strcasecmp(pschema, "main") && !is_temp_sch) ? sq_schema_find(db, pschema) : -1;
        if (arg) {
            int sv = (int)atoll(arg);
            if (svi >= 0) db->schemas[svi].schema_version = sv;
            else if (is_temp_sch) db->temp_schema_version = sv;
            else db->schema_version = sv;
            if (!db->tx) sq_db_save(db);
            return 1;
        }
        const char *cn[1] = {"schema_version"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal));
        int outv = svi >= 0 ? db->schemas[svi].schema_version : (is_temp_sch ? db->temp_schema_version : db->schema_version);
        sqval_int(&vals[0], outv); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "encoding")) {
        const char *cn[1] = {"encoding"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_text(&vals[0], "UTF-8", -1); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "page_size")) {
        const char *cn[1] = {"page_size"}; sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_int(&vals[0], 4096); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "integrity_check") || !strcasecmp(name, "quick_check")) {
        const char *cn[1] = {!strcasecmp(name, "integrity_check") ? "integrity_check" : "quick_check"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal)); sqval_text(&vals[0], "ok", -1); sq_res_push_row(res, vals); return 1;
    }
    if (!strcasecmp(name, "collation_list")) {
        const char *cn[2] = {"seq","name"}; sq_result_free(res); sq_res_init_cols(res, cn, 2);
        const char *cols[3] = {"RTRIM","NOCASE","BINARY"};
        for (int i = 0; i < 3; i++) { SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * 2); sqval_int(&vals[0], i); sqval_text(&vals[1], cols[i], -1); sq_res_push_row(res, vals); }
        return 1;
    }
    if (!strcasecmp(name, "function_list")) {
        const char *cn[6] = {"name","builtin","type","enc","narg","flags"};
        sq_result_free(res); sq_res_init_cols(res, cn, 6);
        size_t nf = sizeof(g_sq_pragma_fns) / sizeof(g_sq_pragma_fns[0]);
        for (size_t i = 0; i < nf; i++) {
            const SqPragmaFn *f = &g_sq_pragma_fns[i];
            char tb[2] = { f->type, 0 };
            sq_pragma_add_info(res, f->name, 1, tb, f->narg, f->flags);
        }
        for (SqFunc *uf = db->funcs; uf; uf = uf->next) {
            sq_pragma_add_info(res, uf->name ? uf->name : "", 0, uf->aggregate ? "a" : "s", uf->nargs, 0);
        }
        return 1;
    }
    if (!strcasecmp(name, "module_list")) {
        const char *cn[1] = {"name"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        const char *mods[4] = {"fts5", "fts5vocab", "json_each", "json_tree"};
        for (int i = 0; i < 4; i++) {
            SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
            sqval_text(&v[0], mods[i], -1); sq_res_push_row(res, v);
        }
        return 1;
    }
    {
        static const struct { const char *name; size_t off; int isll; } pm[] = {
            {"cache_size", offsetof(SqDb, cache_size), 0}, {"busy_timeout", offsetof(SqDb, busy_timeout), 0},
            {"synchronous", offsetof(SqDb, synchronous), 0}, {"temp_store", offsetof(SqDb, temp_store), 0},
            {"trusted_schema", offsetof(SqDb, trusted_schema), 0}, {"query_only", offsetof(SqDb, query_only), 0},
            {"max_page_count", offsetof(SqDb, max_page_count), 1}, {"auto_vacuum", offsetof(SqDb, auto_vacuum), 0},
            {"journal_size_limit", offsetof(SqDb, journal_size_limit), 0}, {"read_uncommitted", offsetof(SqDb, read_uncommitted), 0},
            {"reverse_unordered_selects", offsetof(SqDb, reverse_unordered_selects), 0}, {"ignore_check_constraints", offsetof(SqDb, ignore_check_constraints), 0},
            {"legacy_alter_table", offsetof(SqDb, legacy_alter_table), 0}, {"writable_schema", offsetof(SqDb, writable_schema), 0},
            {"full_column_names", offsetof(SqDb, full_column_names), 0}, {"short_column_names", offsetof(SqDb, short_column_names), 0},
            {"count_changes", offsetof(SqDb, count_changes), 0}, {"empty_result_callbacks", offsetof(SqDb, empty_result_callbacks), 0},
            {"wal_autocheckpoint", offsetof(SqDb, wal_autocheckpoint), 0}, {"threads", offsetof(SqDb, threads), 0},
            {"soft_heap_limit", offsetof(SqDb, soft_heap_limit), 0}, {"hard_heap_limit", offsetof(SqDb, hard_heap_limit), 0},
            {"secure_delete", offsetof(SqDb, secure_delete), 0}, {"automatic_index", offsetof(SqDb, automatic_index), 0},
            {"cache_spill", offsetof(SqDb, cache_spill), 0}, {"analysis_limit", offsetof(SqDb, analysis_limit), 0},
            {"cell_size_check", offsetof(SqDb, cell_size_check), 0}, {"checkpoint_fullfsync", offsetof(SqDb, checkpoint_fullfsync), 0},
            {"fullfsync", offsetof(SqDb, fullfsync), 0}
        };
        for (size_t pi = 0; pi < sizeof(pm)/sizeof(pm[0]); pi++) {
            if (strcasecmp(name, pm[pi].name)) continue;
            unsigned char *fp = (unsigned char *)db + pm[pi].off;
            if (arg) {
                long long nv = 0;
                if (!strcasecmp(name, "synchronous")) {
                    if (!strcasecmp(arg, "off")) nv = 0; else if (!strcasecmp(arg, "normal")) nv = 1;
                    else if (!strcasecmp(arg, "full")) nv = 2; else if (!strcasecmp(arg, "extra")) nv = 3;
                    else nv = atoll(arg);
                } else if (!strcasecmp(name, "temp_store")) {
                    if (!strcasecmp(arg, "default")) nv = 0; else if (!strcasecmp(arg, "file")) nv = 1;
                    else if (!strcasecmp(arg, "memory")) nv = 2; else nv = atoll(arg);
                } else nv = atoll(arg);
                if (pm[pi].isll) *(long long *)fp = nv;
                else *(int *)fp = (int)nv;
                return 1;
            }
            const char *col = !strcasecmp(name, "busy_timeout") ? "timeout" : pm[pi].name;
            const char *cn[1] = { col };
            sq_result_free(res); sq_res_init_cols(res, cn, 1);
            SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
            if (pm[pi].isll) sqval_int(&v[0], *(long long *)fp); else sqval_int(&v[0], *(int *)fp);
            sq_res_push_row(res, v);
            return 1;
        }
    }
    if (!strcasecmp(name, "locking_mode")) {
        if (arg) { db->locking_excl = !strcasecmp(arg, "exclusive") ? 1 : 0; return 1; }
        const char *cn[1] = {"locking_mode"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
        sqval_text(&v[0], db->locking_excl ? "exclusive" : "normal", -1); sq_res_push_row(res, v);
        return 1;
    }
    if (!strcasecmp(name, "page_count") || !strcasecmp(name, "freelist_count") || !strcasecmp(name, "data_version")) {
        const char *cn[1] = { name };
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
        long long val = !strcasecmp(name, "data_version") ? (long long)(db->schema_seq ? db->schema_seq : 1) : (!strcasecmp(name, "page_count") ? (long long)sq_db_struct_pages(db) : 0);
        sqval_int(&v[0], val); sq_res_push_row(res, v);
        return 1;
    }
    if (!strcasecmp(name, "pragma_list")) {
        const char *cn[1] = {"name"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        size_t np = sizeof(g_sq_pragma_names) / sizeof(g_sq_pragma_names[0]);
        for (size_t i = 0; i < np; i++) {
            SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
            sqval_text(&v[0], g_sq_pragma_names[i], -1); sq_res_push_row(res, v);
        }
        return 1;
    }
    if (!strcasecmp(name, "optimize")) {
        if (!sq_pragma_optimize(vm, db, arg)) return 0;
        return 1;
    }
    if (!strcasecmp(name, "compile_options")) {
        const char *cn[1] = {"compile_options"};
        sq_result_free(res); sq_res_init_cols(res, cn, 1);
        const char *opts[5] = {"COMPILER=c99","DEFAULT_PAGE_SIZE=4096","ENABLE_FTS5","ENABLE_JSONB","ENABLE_MATH_FUNCTIONS"};
        for (int i = 0; i < 5; i++) {
            SqVal *v = (SqVal *)xmalloc(sizeof(SqVal));
            sqval_text(&v[0], opts[i], -1); sq_res_push_row(res, v);
        }
        return 1;
    }
    sq_result_free(res);
    return 1;
}

static int sq_exec_pragma_tvf(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out) {
    if (!sq_is_pragma_tvf_name(s->tvf_name)) {
        char m[200]; snprintf(m, sizeof(m), "no such table: %s", s->tvf_name);
        sq_throw_sql(vm, m); return 0;
    }
    const char *pn = s->tvf_name + 7;
    if (s->ntvf_args > 1) {
        char m[180]; snprintf(m, sizeof(m), "wrong number of arguments to function %s()", s->tvf_name);
        sq_throw_sql(vm, m); return 0;
    }
    SqStmt ps; memset(&ps, 0, sizeof(ps));
    ps.kind = ST_PRAGMA;
    char namebuf[128]; snprintf(namebuf, sizeof(namebuf), "%s", pn);
    ps.table = namebuf;
    char *argstr = NULL;
    if (s->ntvf_args == 1) {
        SqEval ectx; memset(&ectx, 0, sizeof(ectx)); ectx.vm = vm; ectx.db = db; ectx.bind = bind; ectx.outer = g_sq_eval_outer;
        SqVal a; sqval_null(&a);
        if (!sq_eval(&ectx, s->tvf_args[0], &a)) { sqval_free(&a); return 0; }
        if (a.t != SQ_NULL) argstr = sqval_text_dup(&a);
        else argstr = xstrdup("");
        sqval_free(&a);
        ps.pragma_arg = argstr; ps.pragma_has_arg = 1;
    }
    SqResult pr; memset(&pr, 0, sizeof(pr));
    if (!sq_exec_pragma(vm, db, &ps, &pr)) { free(argstr); sq_result_free(&pr); return 0; }
    free(argstr);
    static int pseq = 0;
    char tname[160];
    snprintf(tname, sizeof(tname), "%s", s->tvf_name);
    if (sq_find_table(db, tname)) snprintf(tname, sizeof(tname), "__c_jsc_ptvf_%d", ++pseq);
    SqTable *t = sq_add_table(db, tname);
    t->ncol = pr.ncol;
    t->cols = (SqCol *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqCol));
    for (int c = 0; c < t->ncol; c++) {
        t->cols[c].name = xstrdup(pr.names && pr.names[c] ? pr.names[c] : "column");
        t->cols[c].type = xstrdup(pr.types && pr.types[c] ? pr.types[c] : "");
        t->cols[c].has_default = 0; sqval_null(&t->cols[c].def);
    }
    for (int r = 0; r < pr.nrow; r++) {
        SqRow *row = sq_row_new(t->ncol);
        if (pr.rows && pr.rows[r]) for (int c = 0; c < t->ncol; c++) sqval_copy(&row->vals[c], &pr.rows[r][c]);
        sq_table_append(t, row);
    }
    sq_result_free(&pr);
    SqStmt tmp = *s;
    tmp.tvf_name = NULL; tmp.tvf_args = NULL; tmp.ntvf_args = 0;
    tmp.table = tname; tmp.alias = s->alias;
    int rc = sq_exec_stmt(vm, db, &tmp, bind, res, changes_out, lastid_out);
    sq_db_remove_table(db, tname);
    return rc;
}
static int sq_dml_table_missing(VM *vm, SqDb *db, const char *name) {
    if (sq_find_view(db, name)) {
        char m[240]; snprintf(m, sizeof(m), "cannot modify %s because it is a view", name);
        sq_throw_sql(vm, m);
    } else {
        char m[240]; snprintf(m, sizeof(m), "no such table: %s", name);
        sq_throw_sql(vm, m);
    }
    return 0;
}


static int sq_validate_trig_expr(VM *vm, SqTable *t, SqExpr *e) {
    if (!e) return 1;
    if (e->kind == EX_COL && e->table && (!strcasecmp(e->table, "new") || !strcasecmp(e->table, "old"))) {
        if (sq_table_col(t, e->name) < 0 && (t->wr || !sq_is_rowid_name(e->name))) {
            char m[240]; snprintf(m, sizeof(m), "no such column: %s.%s", !strcasecmp(e->table, "new") ? "NEW" : "OLD", e->name ? e->name : "");
            sq_throw_sql(vm, m); return 0;
        }
    }
    if (!sq_validate_trig_expr(vm, t, e->a)) return 0;
    if (!sq_validate_trig_expr(vm, t, e->b)) return 0;
    if (!sq_validate_trig_expr(vm, t, e->c)) return 0;
    for (int i = 0; i < e->nargs; i++) if (!sq_validate_trig_expr(vm, t, e->args[i])) return 0;
    for (int i = 0; i < e->ncase; i++) { if (!sq_validate_trig_expr(vm, t, e->when_e[i])) return 0; if (!sq_validate_trig_expr(vm, t, e->then_e[i])) return 0; }
    if (!sq_validate_trig_expr(vm, t, e->else_e)) return 0;
    for (int i = 0; i < e->nwparts; i++) if (!sq_validate_trig_expr(vm, t, e->wparts[i])) return 0;
    for (int i = 0; i < e->nworder; i++) if (!sq_validate_trig_expr(vm, t, e->worder[i].e)) return 0;
    if (!sq_validate_trig_expr(vm, t, e->fstart_expr)) return 0;
    if (!sq_validate_trig_expr(vm, t, e->fend_expr)) return 0;
    if (!sq_validate_trig_expr(vm, t, e->filter)) return 0;
    if (e->subquery) {
        SqStmt *ss = e->subquery;
        for (int i = 0; i < ss->nitems; i++) if (!sq_validate_trig_expr(vm, t, ss->items[i].e)) return 0;
        if (!sq_validate_trig_expr(vm, t, ss->where)) return 0;
        if (!sq_validate_trig_expr(vm, t, ss->having)) return 0;
        for (int i = 0; i < ss->ngroup; i++) if (!sq_validate_trig_expr(vm, t, ss->group[i])) return 0;
        for (int i = 0; i < ss->norder; i++) if (!sq_validate_trig_expr(vm, t, ss->order[i].e)) return 0;
        if (!sq_validate_trig_expr(vm, t, ss->limit)) return 0;
        if (!sq_validate_trig_expr(vm, t, ss->offset)) return 0;
        for (int r = 0; r < ss->nirows; r++) for (int i = 0; i < ss->irow_n[r]; i++) if (!sq_validate_trig_expr(vm, t, ss->iexprs[r][i])) return 0;
        for (int i = 0; i < ss->nset; i++) if (!sq_validate_trig_expr(vm, t, ss->set_exprs[i])) return 0;
        for (int i = 0; i < ss->njoins; i++) { if (!sq_validate_trig_expr(vm, t, ss->joins[i].on)) return 0; if (ss->joins[i].derived) { for (int j = 0; j < ss->joins[i].derived->nitems; j++) if (!sq_validate_trig_expr(vm, t, ss->joins[i].derived->items[j].e)) return 0; if (!sq_validate_trig_expr(vm, t, ss->joins[i].derived->where)) return 0; } }
    }
    return 1;
}
static int sq_validate_table_triggers_named(VM *vm, SqDb *db, SqTable *t, const char *match_name, int event) {
    if (!db || !t || db->ntriggers == 0) return 1;
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *tr = &db->triggers[i];
        if (!tr->table || strcasecmp(tr->table, match_name) || tr->event != event) continue;
        if (tr->when && !sq_validate_trig_expr(vm, t, tr->when)) return 0;
        for (int bi = 0; bi < tr->nstmts; bi++) {
            SqStmt *bs = tr->stmts[bi];
            if (!bs) continue;
            for (int i = 0; i < bs->nitems; i++) if (!sq_validate_trig_expr(vm, t, bs->items[i].e)) return 0;
            if (!sq_validate_trig_expr(vm, t, bs->where)) return 0;
            if (!sq_validate_trig_expr(vm, t, bs->having)) return 0;
            for (int i = 0; i < bs->ngroup; i++) if (!sq_validate_trig_expr(vm, t, bs->group[i])) return 0;
            for (int i = 0; i < bs->norder; i++) if (!sq_validate_trig_expr(vm, t, bs->order[i].e)) return 0;
            if (!sq_validate_trig_expr(vm, t, bs->limit)) return 0;
            if (!sq_validate_trig_expr(vm, t, bs->offset)) return 0;
            for (int i = 0; i < bs->njoins; i++) { if (!sq_validate_trig_expr(vm, t, bs->joins[i].on)) return 0; if (bs->joins[i].derived) { for (int j = 0; j < bs->joins[i].derived->nitems; j++) if (!sq_validate_trig_expr(vm, t, bs->joins[i].derived->items[j].e)) return 0; if (!sq_validate_trig_expr(vm, t, bs->joins[i].derived->where)) return 0; } }
            for (int r = 0; r < bs->nirows; r++) for (int i = 0; i < bs->irow_n[r]; i++) if (!sq_validate_trig_expr(vm, t, bs->iexprs[r][i])) return 0;
            for (int i = 0; i < bs->nset; i++) if (!sq_validate_trig_expr(vm, t, bs->set_exprs[i])) return 0;
            for (int i = 0; i < bs->nupsert_set; i++) if (!sq_validate_trig_expr(vm, t, bs->upsert_set_exprs[i])) return 0;
            if (bs->insert_select) {
                SqStmt *ss = bs->insert_select;
                for (int i = 0; i < ss->nitems; i++) if (!sq_validate_trig_expr(vm, t, ss->items[i].e)) return 0;
                if (!sq_validate_trig_expr(vm, t, ss->where)) return 0;
                for (int i = 0; i < ss->njoins; i++) if (!sq_validate_trig_expr(vm, t, ss->joins[i].on)) return 0;
            }
            if (bs->derived) {
                for (int i = 0; i < bs->derived->nitems; i++) if (!sq_validate_trig_expr(vm, t, bs->derived->items[i].e)) return 0;
                if (!sq_validate_trig_expr(vm, t, bs->derived->where)) return 0;
            }
            for (int i = 0; i < bs->nctes; i++) if (bs->ctes[i].query) {
                SqStmt *ss = bs->ctes[i].query;
                for (int j = 0; j < ss->nitems; j++) if (!sq_validate_trig_expr(vm, t, ss->items[j].e)) return 0;
                if (!sq_validate_trig_expr(vm, t, ss->where)) return 0;
            }
            for (int i = 0; i < bs->ncompound; i++) if (bs->compound[i]) {
                SqStmt *ss = bs->compound[i];
                for (int j = 0; j < ss->nitems; j++) if (!sq_validate_trig_expr(vm, t, ss->items[j].e)) return 0;
                if (!sq_validate_trig_expr(vm, t, ss->where)) return 0;
            }
        }
    }
    return 1;
}

static int sq_validate_table_triggers(VM *vm, SqDb *db, SqTable *t, int event) {
    return sq_validate_table_triggers_named(vm, db, t, t ? t->name : "", event);
}
static int sq_fire_triggers_named(VM *vm, SqDb *db, SqTable *t, const char *match_name, int event, int timing, SqRow *oldrow, SqRow *newrow, const int *upd_cols, int nupd_cols) {
    if (!db || !t || db->ntriggers == 0) return 1;
    SqTable *save_table = db->trig_table;
    SqRow *save_old = db->trig_old, *save_new = db->trig_new;
    int save_depth = db->trig_depth;
    int count = db->ntriggers;
    for (int ti = count - 1; ti >= 0; ti--) {
        if (ti >= db->ntriggers) continue;
        SqTrigger *tr = &db->triggers[ti];
        if (!tr->table || strcasecmp(tr->table, match_name)) continue;
        if (tr->timing != timing || tr->event != event) continue;
        if (tr->firing && !db->recursive_triggers) continue;
        if (event == 2 && tr->nupdate_cols > 0) {
            int hit = 0;
            for (int ui = 0; ui < tr->nupdate_cols && !hit; ui++) {
                int ci = sq_table_col(t, tr->update_cols[ui]);
                if (ci < 0 && !t->wr && sq_is_rowid_name(tr->update_cols[ui])) {
                    int ac = sq_rowid_alias_col(t);
                    ci = ac >= 0 ? ac : t->ncol + sq_rowid_alias_idx(tr->update_cols[ui]);
                }
                if (ci < 0) continue;
                if (upd_cols) {
                    for (int k = 0; k < nupd_cols; k++) if (upd_cols[k] == ci) { hit = 1; break; }
                } else if (oldrow && newrow) {
                    if (ci >= t->ncol) { if (sq_row_rowid(t, oldrow) != sq_row_rowid(t, newrow)) hit = 1; }
                    else { int isn = 0; if (sqval_cmp(&oldrow->vals[ci], &newrow->vals[ci], &isn) != 0 || isn) hit = 1; }
                } else hit = 1;
            }
            if (!hit) continue;
        }
        db->trig_table = t; db->trig_old = oldrow; db->trig_new = newrow;
        int skip = 0;
        if (tr->when) {
            SqEval wc; memset(&wc, 0, sizeof(wc)); wc.vm = vm; wc.db = db;
            SqBind wb; memset(&wb, 0, sizeof(wb)); wc.bind = &wb;
            SqVal w; if (!sq_eval(&wc, tr->when, &w)) { skip = 1; }
            else { skip = !sqval_truth(&w); sqval_free(&w); }
        }
        if (!skip) {
            if (db->trig_depth >= 1000) {
                db->trig_table = save_table; db->trig_old = save_old; db->trig_new = save_new; db->trig_depth = save_depth;
                sq_throw_sql(vm, "too many levels of trigger recursion");
                return 0;
            }
            tr->firing = 1;
            db->trig_depth = save_depth + 1;
            for (int bi = 0; bi < tr->nstmts; bi++) {
                SqResult br; memset(&br, 0, sizeof(br));
                SqBind bb; memset(&bb, 0, sizeof(bb));
                int ok = sq_exec_stmt(vm, db, tr->stmts[bi], &bb, &br, NULL, NULL);
                sq_result_free(&br);
                if (!ok) {
                    tr->firing = 0;
                    db->trig_table = save_table; db->trig_old = save_old; db->trig_new = save_new; db->trig_depth = save_depth;
                    return 0;
                }
                if (db->trig_ignore) break;
            }
            tr->firing = 0;
        }
        db->trig_table = save_table; db->trig_old = save_old; db->trig_new = save_new; db->trig_depth = save_depth;
        if (db->trig_ignore) break;
    }
    db->trig_table = save_table; db->trig_old = save_old; db->trig_new = save_new; db->trig_depth = save_depth;
    return 1;
}
static int sq_fire_triggers(VM *vm, SqDb *db, SqTable *t, int event, int timing, SqRow *oldrow, SqRow *newrow, const int *upd_cols, int nupd_cols) {
    return sq_fire_triggers_named(vm, db, t, t ? t->name : "", event, timing, oldrow, newrow, upd_cols, nupd_cols);
}
static int sq_view_trigger_applicable(SqDb *db, const char *viewname, int event, char **set_cols, int nset) {
    if (!db || !viewname) return 0;
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *tr = &db->triggers[i];
        if (!tr->table || strcasecmp(tr->table, viewname) || tr->timing != 2 || tr->event != event) continue;
        if (event == 2 && tr->nupdate_cols > 0) {
            int hit = 0;
            for (int c = 0; c < tr->nupdate_cols && !hit; c++) {
                for (int k = 0; k < nset; k++) if (set_cols && set_cols[k] && !strcasecmp(tr->update_cols[c], set_cols[k])) { hit = 1; break; }
            }
            if (!hit) continue;
        }
        return 1;
    }
    return 0;
}

static int sq_exec_view_dml(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out) {
    SqView *v = sq_find_view(db, s->table);
    if (!v) return sq_dml_table_missing(vm, db, s->table);
    int event = s->kind == ST_INSERT ? 1 : (s->kind == ST_UPDATE ? 2 : 3);
    if (!sq_view_trigger_applicable(db, v->name, event, event == 2 ? s->set_cols : NULL, event == 2 ? s->nset : 0))
        return sq_dml_table_missing(vm, db, s->table);
    char vtmp[96]; int seq = g_sq_view_seq;
    if (!sq_view_materialize(vm, db, v, vtmp, &seq)) return 0;
    g_sq_view_seq = seq;
    SqTable *vt = sq_find_table(db, vtmp);
    if (!vt) { sq_db_remove_table(db, vtmp); return sq_dml_table_missing(vm, db, s->table); }
    vt->wr = 1; /* views have no rowid pseudo-column for NEW/OLD validation */
    int rc = 0;
    const char *alias = NULL;
    SqEval ctx; memset(&ctx, 0, sizeof(ctx)); ctx.vm = vm; ctx.db = db; ctx.bind = bind; ctx.table = vt; ctx.alias = alias;
    if (!sq_validate_table_triggers_named(vm, db, vt, v->name, event)) goto done;
    if (s->returning) sq_ret_init(vt, s, res);
    if (event == 1) {
        int *target = NULL; int nt = 0;
        if (s->nic > 0) {
            target = (int *)xmalloc(sizeof(int) * (size_t)s->nic);
            for (int i = 0; i < s->nic; i++) {
                int ci = sq_table_col(vt, s->icols[i]);
                if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "table %s has no column named %s", v->name, s->icols[i]); sq_throw_sql(vm, m); free(target); target = NULL; goto done; }
                target[i] = ci;
            }
            nt = s->nic;
        } else {
            nt = vt->ncol; target = (int *)xmalloc(sizeof(int) * (size_t)(nt ? nt : 1));
            for (int i = 0; i < nt; i++) target[i] = i;
        }
        SqResult insel; memset(&insel, 0, sizeof(insel));
        int has_insel = s->insert_select ? 1 : 0;
        if (has_insel) {
            if (!sq_exec_stmt(vm, db, s->insert_select, bind, &insel, NULL, NULL)) { sq_result_free(&insel); free(target); goto done; }
            if (insel.ncol != nt) {
                char m[120]; snprintf(m, sizeof(m), "%d values for %d columns", insel.ncol, nt);
                sq_throw_sql(vm, m); sq_result_free(&insel); free(target); goto done;
            }
        }
        int total_rows = has_insel ? insel.nrow : (s->default_values ? 1 : s->nirows);
        for (int r = 0; r < total_rows; r++) {
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(vt->ncol ? vt->ncol : 1));
            memset(vals, 0, sizeof(SqVal) * (size_t)(vt->ncol ? vt->ncol : 1));
            for (int ci = 0; ci < vt->ncol; ci++) sqval_null(&vals[ci]);
            int ok = 1;
            if (has_insel) {
                for (int i = 0; i < nt && ok; i++) {
                    SqVal tv; sqval_copy(&tv, &insel.rows[r][i]);
                    int ci = target[i]; sqval_free(&vals[ci]); vals[ci] = tv;
                }
            } else if (!s->default_values) {
                int nr = s->irow_n[r];
                if (nr != nt) {
                    char m[140]; snprintf(m, sizeof(m), "table %s has %d columns but %d values were supplied", v->name, nt, nr);
                    sq_throw_sql(vm, m); ok = 0;
                }
                SqEval ictx = ctx; ictx.table = NULL; ictx.alias = NULL; ictx.row = NULL;
                for (int i = 0; i < nr && ok; i++) {
                    SqVal tv; if (!sq_eval(&ictx, s->iexprs[r][i], &tv)) { ok = 0; break; }
                    int ci = target[i]; sqval_free(&vals[ci]); vals[ci] = tv;
                    if (ci < vt->ncol) sq_affinity(vt->cols[ci].type, &vals[ci]);
                }
            }
            if (!ok) {
                for (int k = 0; k < vt->ncol; k++) sqval_free(&vals[k]);
                free(vals); sq_result_free(&insel); free(target); goto done;
            }
            SqRow nr; memset(&nr, 0, sizeof(nr)); nr.vals = vals;
            if (s->returning) {
                SqEval rctx = ctx; rctx.table = vt; rctx.alias = alias; rctx.row = &nr; rctx.grows = NULL; rctx.ngrows = 0; rctx.nsources = 0; rctx.excl_vals = NULL; rctx.prefer_target = 1;
                if (!sq_ret_row(&rctx, vt, s, res)) {
                    for (int k = 0; k < vt->ncol; k++) sqval_free(&vals[k]);
                    free(vals); sq_result_free(&insel); free(target); goto done;
                }
            }
            db->trig_ignore = 0;
            if (!sq_fire_triggers_named(vm, db, vt, v->name, 1, 2, NULL, &nr, NULL, 0)) {
                for (int k = 0; k < vt->ncol; k++) sqval_free(&vals[k]);
                free(vals); sq_result_free(&insel); free(target); goto done;
            }
            if (db->trig_ignore) db->trig_ignore = 0;
            for (int k = 0; k < vt->ncol; k++) sqval_free(&vals[k]);
            free(vals);
        }
        sq_result_free(&insel); free(target); rc = 1;
    } else if (event == 2) {
        int *tcols = (int *)xmalloc(sizeof(int) * (size_t)(s->nset ? s->nset : 1));
        for (int i = 0; i < s->nset; i++) {
            int ci = sq_table_col(vt, s->set_cols[i]);
            if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "no such column: %s", s->set_cols[i]); sq_throw_sql(vm, m); free(tcols); goto done; }
            tcols[i] = ci;
        }
        if (s->nfrom > 0) { free(tcols); sq_dml_table_missing(vm, db, s->table); goto done; }
        for (int ri = 0; ri < vt->nrow; ri++) {
            SqRow *row = vt->rows[ri]; ctx.row = row; ctx.grows = NULL; ctx.ngrows = 0;
            if (s->where) { SqVal w; if (!sq_eval(&ctx, s->where, &w)) { free(tcols); goto done; } int tr = sqval_truth(&w); sqval_free(&w); if (!tr) continue; }
            SqVal *nv = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(s->nset ? s->nset : 1));
            memset(nv, 0, sizeof(SqVal) * (size_t)(s->nset ? s->nset : 1));
            int ok = 1;
            for (int i = 0; i < s->nset; i++) if (!sq_eval(&ctx, s->set_exprs[i], &nv[i])) { ok = 0; break; }
            if (!ok) { for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); free(tcols); goto done; }
            SqRow *oldcopy = sq_row_new(vt->ncol), *unew = sq_row_new(vt->ncol);
            for (int k = 0; k < vt->ncol; k++) { sqval_copy(&oldcopy->vals[k], &row->vals[k]); sqval_copy(&unew->vals[k], &row->vals[k]); }
            for (int i = 0; i < s->nset; i++) { int ci = tcols[i]; sqval_free(&unew->vals[ci]); sqval_copy(&unew->vals[ci], &nv[i]); sq_affinity(vt->cols[ci].type, &unew->vals[ci]); }
            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]);
            free(nv);
            if (s->returning) {
                SqEval rctx = ctx; rctx.table = vt; rctx.alias = alias; rctx.row = unew; rctx.grows = NULL; rctx.ngrows = 0; rctx.nsources = 0; rctx.excl_vals = NULL; rctx.prefer_target = 1;
                if (!sq_ret_row(&rctx, vt, s, res)) { sq_row_free(oldcopy, vt->ncol); sq_row_free(unew, vt->ncol); free(tcols); goto done; }
            }
            db->trig_ignore = 0;
            if (!sq_fire_triggers_named(vm, db, vt, v->name, 2, 2, oldcopy, unew, tcols, s->nset)) { sq_row_free(oldcopy, vt->ncol); sq_row_free(unew, vt->ncol); free(tcols); goto done; }
            if (db->trig_ignore) db->trig_ignore = 0;
            sq_row_free(oldcopy, vt->ncol); sq_row_free(unew, vt->ncol);
        }
        free(tcols); rc = 1;
    } else {
        for (int ri = 0; ri < vt->nrow; ri++) {
            SqRow *row = vt->rows[ri]; ctx.row = row; ctx.grows = NULL; ctx.ngrows = 0;
            if (s->where) { SqVal w; if (!sq_eval(&ctx, s->where, &w)) goto done; int tr = sqval_truth(&w); sqval_free(&w); if (!tr) continue; }
            SqRow *oldcopy = sq_row_new(vt->ncol);
            for (int k = 0; k < vt->ncol; k++) sqval_copy(&oldcopy->vals[k], &row->vals[k]);
            if (s->returning) {
                SqEval rctx = ctx; rctx.table = vt; rctx.alias = alias; rctx.row = oldcopy; rctx.grows = NULL; rctx.ngrows = 0; rctx.nsources = 0; rctx.excl_vals = NULL; rctx.prefer_target = 1;
                if (!sq_ret_row(&rctx, vt, s, res)) { sq_row_free(oldcopy, vt->ncol); goto done; }
            }
            db->trig_ignore = 0;
            if (!sq_fire_triggers_named(vm, db, vt, v->name, 3, 2, oldcopy, NULL, NULL, 0)) { sq_row_free(oldcopy, vt->ncol); goto done; }
            if (db->trig_ignore) db->trig_ignore = 0;
            sq_row_free(oldcopy, vt->ncol);
        }
        rc = 1;
    }
done:
    sq_db_remove_table(db, vtmp);
    if (rc) {
        db->last_changes = 0;
        if (changes_out) *changes_out = 0;
        if (lastid_out) *lastid_out = db->last_insert_rowid;
        return sq_bind_finish(vm, bind);
    }
    return 0;
}

static int sq_update_check_expr_cols(SqTable *t, const char *talias, SqTable **ft, const char **fa, int nfrom, SqExpr *e, int allow_target, char *err, size_t cap) {
    if (!e || e->kind == EX_SUBQUERY) return 1;
    if (e->kind == EX_COL && e->name) {
        int found = 0; int table_named = 0;
        int tmatch = allow_target && (!e->table || (talias && !strcasecmp(e->table, talias)) || (t->name && !strcasecmp(e->table, t->name)));
        if (tmatch) {
            table_named = 1;
            if (sq_table_col(t, e->name) >= 0) found = 1;
            else if (!t->wr && sq_is_rowid_name(e->name)) found = 1;
        }
        for (int fi = 0; fi < nfrom && !found; fi++) {
            int smatch = !e->table || (fa[fi] && fa[fi][0] && !strcasecmp(e->table, fa[fi])) || (ft[fi]->name && !strcasecmp(e->table, ft[fi]->name));
            if (!smatch) continue;
            if (e->table) table_named = 1;
            for (int ci = 0; ci < ft[fi]->ncol; ci++) if (ft[fi]->cols[ci].name && !strcasecmp(e->name, ft[fi]->cols[ci].name)) { found = 1; break; }
            if (!found && !ft[fi]->wr && sq_is_rowid_name(e->name)) found = 1;
        }
        if (e->table && !table_named) {
            snprintf(err, cap, "no such column: %s.%s", e->table, e->name);
            return 0;
        }
        if (!found) {
            if (e->table) snprintf(err, cap, "no such column: %s.%s", e->table, e->name);
            else snprintf(err, cap, "no such column: %s", e->name);
            return 0;
        }
        return 1;
    }
    if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->a, allow_target, err, cap)) return 0;
    if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->b, allow_target, err, cap)) return 0;
    if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->c, allow_target, err, cap)) return 0;
    for (int i = 0; i < e->nargs; i++) if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->args[i], allow_target, err, cap)) return 0;
    for (int i = 0; i < e->ncase; i++) {
        if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->when_e[i], allow_target, err, cap)) return 0;
        if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->then_e[i], allow_target, err, cap)) return 0;
    }
    if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->else_e, allow_target, err, cap)) return 0;
    if (!sq_update_check_expr_cols(t, talias, ft, fa, nfrom, e->filter, allow_target, err, cap)) return 0;
    return 1;
}
static int sq_view_reparse_sql(SqView *v, char *newsql) {
    if (!v || !newsql) { free(newsql); return 0; }
    SqTokList tl; sq_tokenize(newsql, &tl);
    if (tl.err) { sq_tok_free(&tl); free(newsql); return 0; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = newsql; p.pos = 0;
    while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
    SqStmt *st = sq_parse_stmt(&p);
    int ok = st && !p.err && st->kind == ST_CREATE_VIEW && st->view_query &&
             (sq_is_ch(sq_cur(&p), ";") || sq_cur(&p)->kind == SQ_TK_EOF);
    if (ok) {
        if (v->query) sq_stmt_free(v->query);
        v->query = st->view_query; st->view_query = NULL;
        free(v->sql); v->sql = newsql; newsql = NULL;
    }
    sq_stmt_free(st); sq_tok_free(&tl); free(newsql);
    return ok;
}
static int sq_trigger_reparse_sql(SqTrigger *tr, char *newsql) {
    if (!tr || !newsql) { free(newsql); return 0; }
    SqTokList tl; sq_tokenize(newsql, &tl);
    if (tl.err) { sq_tok_free(&tl); free(newsql); return 0; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = newsql; p.pos = 0;
    while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
    SqStmt *st = sq_parse_stmt(&p);
    int ok = st && !p.err && st->kind == ST_CREATE_TRIGGER &&
             (sq_is_ch(sq_cur(&p), ";") || sq_cur(&p)->kind == SQ_TK_EOF);
    if (ok) {
        free(tr->sql); tr->sql = newsql; newsql = NULL;
        for (int i = 0; i < tr->nupdate_cols; i++) free(tr->update_cols[i]);
        free(tr->update_cols);
        sq_expr_free(tr->when);
        for (int i = 0; i < tr->nstmts; i++) sq_stmt_free(tr->stmts[i]);
        free(tr->stmts);
        tr->timing = st->trig_timing; tr->event = st->trig_event;
        tr->update_cols = st->trig_update_cols; tr->nupdate_cols = st->ntrig_update_cols;
        st->trig_update_cols = NULL; st->ntrig_update_cols = 0;
        tr->when = st->trig_when; st->trig_when = NULL;
        tr->stmts = st->trig_stmts; tr->nstmts = st->ntrig_stmts;
        st->trig_stmts = NULL; st->ntrig_stmts = 0;
    }
    sq_stmt_free(st); sq_tok_free(&tl); free(newsql);
    return ok;
}
static const char *sq_name_attached_prefix(SqDb *db, const char *name, char *buf, size_t bsz) {
    if (!name || !strchr(name, '.')) return NULL;
    if (!sq_name_schema_prefix(name, buf, bsz)) return NULL;
    if (!strcasecmp(buf, "main") || !strcasecmp(buf, "temp")) return NULL;
    return sq_schema_find(db, buf) >= 0 ? buf : NULL;
}
static int sq_prepare_create_name(VM *vm, SqDb *db, char **pnm, int *ptemp) {
    if (!pnm || !*pnm) return 1;
    char pre[128];
    if (!sq_name_schema_prefix(*pnm, pre, sizeof(pre))) return 1;
    const char *local = strchr(*pnm, '.') + 1;
    if (!strcasecmp(pre, "main")) { char *cp = xstrdup(local); free(*pnm); *pnm = cp; return 1; }
    if (!strcasecmp(pre, "temp")) { char *cp = xstrdup(local); free(*pnm); *pnm = cp; if (ptemp) *ptemp = 1; return 1; }
    if (sq_schema_find(db, pre) < 0) {
        char m[200]; snprintf(m, sizeof(m), "unknown database %s", pre); sq_throw_sql(vm, m); return 0;
    }
    return 1;
}

/* ---------- ANALYZE statistics generation ---------- */
typedef struct { SqVal *v; } SqAnKey;
static const char *sq_an_coll(SqTable *t, SqIndex *ix, int *acols, int k) {
    if (ix) {
        if (ix->colls && ix->colls[k] && ix->colls[k][0]) return ix->colls[k];
        if (ix->exprs && ix->exprs[k]) return NULL;
        int ci = (ix->cols && ix->cols[k]) ? sq_table_col(t, ix->cols[k]) : -1;
        return (ci >= 0 && ci < t->ncol) ? t->cols[ci].coll : NULL;
    }
    int ci = acols ? acols[k] : -1;
    return (ci >= 0 && ci < t->ncol) ? t->cols[ci].coll : NULL;
}
static int sq_an_key_get(VM *vm, SqDb *db, SqTable *t, SqIndex *ix, int *acols, int k, SqRow *row, SqVal *out) {
    if (!ix) {
        int ci = acols ? acols[k] : -1;
        if (ci < 0 || ci >= t->ncol) { sqval_null(out); return 1; }
        sqval_copy(out, &row->vals[ci]);
        return 1;
    }
    return sq_index_key_val(vm, db, t, ix, k, row, out);
}
static int sq_an_cmp(SqTable *t, SqIndex *ix, int *acols, int klen, const SqVal *a, const SqVal *b) {
    for (int k = 0; k < klen; k++) {
        int isn = 0;
        int c = sqval_cmp_coll(&a[k], &b[k], &isn, sq_an_coll(t, ix, acols, k));
        if (c) return c;
    }
    return 0;
}
static void sq_an_msort(SqAnKey *a, SqAnKey *tmp, int lo, int hi, SqTable *t, SqIndex *ix, int *acols, int ncol) {
    if (hi - lo <= 1) return;
    int mid = lo + (hi - lo) / 2;
    sq_an_msort(a, tmp, lo, mid, t, ix, acols, ncol);
    sq_an_msort(a, tmp, mid, hi, t, ix, acols, ncol);
    int i = lo, j = mid, k = lo;
    while (i < mid && j < hi) {
        if (sq_an_cmp(t, ix, acols, ncol, a[i].v, a[j].v) <= 0) tmp[k++] = a[i++];
        else tmp[k++] = a[j++];
    }
    while (i < mid) tmp[k++] = a[i++];
    while (j < hi) tmp[k++] = a[j++];
    for (int q = lo; q < hi; q++) a[q] = tmp[q];
}
static void sq_an_stat_add(SqTable *stat, const char *tbl, const char *idx, const char *st) {
    SqRow *r = sq_row_new(stat->ncol);
    r->rowid = ++stat->seq;
    sqval_text(&r->vals[0], tbl ? tbl : "", -1);
    if (idx) sqval_text(&r->vals[1], idx, -1); else sqval_null(&r->vals[1]);
    sqval_text(&r->vals[2], st ? st : "", -1);
    sq_table_append(stat, r);
}
static void sq_an_clear_rows(SqTable *stat, const char *tbl) {
    if (!stat) return;
    int out = 0;
    for (int i = 0; i < stat->nrow; i++) {
        SqRow *r = stat->rows[i];
        int hit = 0;
        if (!tbl) hit = 1;
        else if (r && r->vals[0].t == SQ_TEXT && r->vals[0].s && !strcasecmp(r->vals[0].s, tbl)) hit = 1;
        if (hit) sq_row_free(r, stat->ncol);
        else stat->rows[out++] = r;
    }
    stat->nrow = out;
}
static SqTable *sq_an_ensure_stat(SqDb *db, const char *schema, int temp) {
    char nm[256];
    if (temp) snprintf(nm, sizeof(nm), "sqlite_stat1");
    else if (schema) snprintf(nm, sizeof(nm), "%s.sqlite_stat1", schema);
    else snprintf(nm, sizeof(nm), "sqlite_stat1");
    SqTable *st = temp ? sq_find_table_ns(db, "sqlite_stat1", 1)
                       : (schema ? sq_find_table(db, nm) : sq_find_table_ns(db, "sqlite_stat1", 0));
    if (st) return st;
    SqTable *nt = sq_add_table(db, nm);
    nt->temp = temp; if (temp) db->temp_used = 1;
    nt->sql = xstrdup("CREATE TABLE sqlite_stat1(tbl,idx,stat)");
    nt->order = ++db->schema_seq; nt->ncol = 3;
    nt->cols = (SqCol *)sq_calloc(3, sizeof(SqCol));
    const char *cns[3] = {"tbl","idx","stat"};
    for (int ci = 0; ci < 3; ci++) { nt->cols[ci].name = xstrdup(cns[ci]); nt->cols[ci].type = xstrdup(""); sqval_null(&nt->cols[ci].def); }
    sq_schema_version_bump(db, nm, temp);
    return nt;
}
static SqTable *sq_an_stat_for_table(SqDb *db, SqTable *t) {
    if (t->temp) return sq_find_table_ns(db, "sqlite_stat1", 1);
    const char *dot = strchr(t->name, '.');
    if (dot) {
        char nm[256];
        size_t pl = (size_t)(dot - t->name);
        if (pl > sizeof(nm) - 20) pl = sizeof(nm) - 20;
        memcpy(nm, t->name, pl); memcpy(nm + pl, ".sqlite_stat1", 15);
        return sq_find_table(db, nm);
    }
    return sq_find_table_ns(db, "sqlite_stat1", 0);
}

static int sq_an_index_stats(VM *vm, SqDb *db, SqTable *t, SqTable *stat, const char *tbl, SqIndex *ix, int *acols, const char *idxname, int ncols) {
    int n = 0;
    for (int i = 0; i < t->nrow; i++) {
        SqRow *row = t->rows[i];
        if (!row) continue;
        if (ix && !sq_index_where_active(vm, db, t, ix, row)) continue;
        n++;
    }
    SqAnKey *arr = n > 0 ? (SqAnKey *)sq_calloc((size_t)n, sizeof(SqAnKey)) : NULL;
    SqAnKey *tmp = n > 1 ? (SqAnKey *)sq_calloc((size_t)n, sizeof(SqAnKey)) : NULL;
    int filled = 0;
    for (int i = 0; i < t->nrow; i++) {
        SqRow *row = t->rows[i];
        if (!row) continue;
        if (ix && !sq_index_where_active(vm, db, t, ix, row)) continue;
        SqVal *kv = (SqVal *)sq_calloc((size_t)ncols, sizeof(SqVal));
        for (int k = 0; k < ncols; k++) {
            if (!sq_an_key_get(vm, db, t, ix, acols, k, row, &kv[k])) {
                for (int q = 0; q < k; q++) sqval_free(&kv[q]);
                free(kv);
                for (int q = 0; q < filled; q++) { for (int j = 0; j < ncols; j++) sqval_free(&arr[q].v[j]); free(arr[q].v); }
                free(arr); free(tmp);
                return 0;
            }
        }
        arr[filled++].v = kv;
    }
    if (n > 1 && tmp) sq_an_msort(arr, tmp, 0, n, t, ix, acols, ncols);
    Buf b; buf_init(&b); char z[64];
    snprintf(z, sizeof(z), "%d", n); buf_append(&b, z);
    for (int k = 1; k <= ncols; k++) {
        int d = 0;
        for (int i = 0; i < n; i++) {
            if (i == 0 || sq_an_cmp(t, ix, acols, k, arr[i].v, arr[i - 1].v) != 0) d++;
        }
        long long term = d > 0 ? ((long long)n + d - 1) / d : 0;
        buf_putc(&b, ' '); snprintf(z, sizeof(z), "%lld", term); buf_append(&b, z);
    }
    char *st = buf_take(&b);
    sq_an_stat_add(stat, tbl, idxname, st ? st : "0");
    free(st);
    for (int i = 0; i < filled; i++) { for (int j = 0; j < ncols; j++) sqval_free(&arr[i].v[j]); free(arr[i].v); }
    free(arr); free(tmp);
    return 1;
}
static int sq_an_table_stats(VM *vm, SqDb *db, SqTable *t, SqTable *stat) {
    if (!t || !stat || t->nrow == 0) return 1;
    const char *tbl = sq_name_local(t->name);
    int any_full = 0;
    for (int ii = db->nindexes - 1; ii >= 0; ii--) {
        SqIndex *ix = &db->indexes[ii];
        if (!ix->name || !ix->table || !sq_table_in_schema(t, ix->name, ix->temp)) continue;
        if (!sq_obj_local_eq(ix->table, tbl)) continue;
        if (ix->ncols <= 0 || (!ix->cols && !ix->exprs)) continue;
        if (!ix->partial) any_full = 1;
        if (!sq_an_index_stats(vm, db, t, stat, tbl, ix, NULL, sq_name_local(ix->name), ix->ncols)) return 0;
    }
    int nai = sq_table_autoindex_count(t);
    for (int num = nai; num >= 1; num--) {
        int cols[128]; int nc = 0, ispk = 0;
        if (sq_table_autoindex_info(t, num, cols, &nc, &ispk) < 0) continue;
        if (nc <= 0 || nc > 128) continue;
        any_full = 1;
        char aname[256];
        if (t->wr && ispk) snprintf(aname, sizeof(aname), "%s", tbl);
        else snprintf(aname, sizeof(aname), "sqlite_autoindex_%s_%d", tbl, num);
        if (!sq_an_index_stats(vm, db, t, stat, tbl, NULL, cols, aname, nc)) return 0;
    }
    if (!any_full) {
        char nbuf[64]; snprintf(nbuf, sizeof(nbuf), "%d", t->nrow);
        sq_an_stat_add(stat, tbl, NULL, nbuf);
    }
    return 1;
}
static int sq_table_is_in_an_schema(SqTable *t, const char *schema, int temp) {
    if (!t || !t->name) return 0;
    const char *dot = strchr(t->name, '.');
    if (temp) return t->temp && !dot;
    if (t->temp) return 0;
    if (!schema) return !dot;
    size_t sl = strlen(schema);
    return dot && (size_t)(dot - t->name) == sl && !strncasecmp(t->name, schema, sl);
}
static int sq_an_populate_schema(VM *vm, SqDb *db, const char *schema, int temp) {
    SqTable *stat = sq_an_ensure_stat(db, schema, temp);
    if (!stat) return 1;
    sq_an_clear_rows(stat, NULL);
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (!t || t == stat || !sq_table_is_in_an_schema(t, schema, temp)) continue;
        const char *loc = sq_name_local(t->name);
        if (!loc) continue;
        if (sq_is_master_name(loc)) continue;
        if (!strncmp(loc, "sqlite_", 7)) continue;
        if (!sq_an_table_stats(vm, db, t, stat)) return 0;
    }
    return 1;
}
static int sq_an_stat_has_tbl(SqTable *stat, const char *tbl) {
    if (!stat) return 0;
    for (int i = 0; i < stat->nrow; i++) {
        SqRow *r = stat->rows[i];
        if (r && r->vals[0].t == SQ_TEXT && r->vals[0].s && !strcasecmp(r->vals[0].s, tbl)) return 1;
    }
    return 0;
}
static int sq_an_table_has_index(SqDb *db, SqTable *t) {
    const char *tbl = sq_name_local(t->name);
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *ix = &db->indexes[i];
        if (ix->name && ix->table && sq_table_in_schema(t, ix->name, ix->temp) && sq_obj_local_eq(ix->table, tbl)) return 1;
    }
    return sq_table_autoindex_count(t) > 0;
}
static int sq_an_optimize_schema(VM *vm, SqDb *db, const char *schema, int temp, int *changed) {
    char snmbuf[256];
    SqTable *stat;
    if (temp) stat = sq_find_table_ns(db, "sqlite_stat1", 1);
    else if (schema) { snprintf(snmbuf, sizeof(snmbuf), "%s.sqlite_stat1", schema); stat = sq_find_table(db, snmbuf); }
    else stat = sq_find_table_ns(db, "sqlite_stat1", 0);
    int any = 0;
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (!t || !sq_table_is_in_an_schema(t, schema, temp)) continue;
        const char *loc = sq_name_local(t->name);
        if (!loc || sq_is_master_name(loc) || !strncmp(loc, "sqlite_", 7)) continue;
        if (t->nrow <= 0) continue;
        if (stat && sq_an_stat_has_tbl(stat, loc)) continue;
        if (!sq_an_table_has_index(db, t)) continue;
        any = 1;
        break;
    }
    if (!any) return 1;
    if (!stat) {
        stat = sq_an_ensure_stat(db, schema, temp);
        *changed = 1;
    }
    for (int i = 0; i < db->ntables; i++) {
        SqTable *t = db->tables[i];
        if (!t || !sq_table_is_in_an_schema(t, schema, temp)) continue;
        const char *loc = sq_name_local(t->name);
        if (!loc || sq_is_master_name(loc) || !strncmp(loc, "sqlite_", 7)) continue;
        if (t->nrow <= 0) continue;
        if (sq_an_stat_has_tbl(stat, loc)) continue;
        if (!sq_an_table_has_index(db, t)) continue;
        if (!sq_an_table_stats(vm, db, t, stat)) return 0;
        *changed = 1;
    }
    return 1;
}
static int sq_pragma_optimize(VM *vm, SqDb *db, const char *arg) {
    if (arg && arg[0]) {
        char *end = NULL;
        long long mask = strtoll(arg, &end, 0);
        if (end == arg || (mask & 0xffff) != 2) return 1;
    }
    int changed = 0;
    if (!sq_an_optimize_schema(vm, db, NULL, 1, &changed)) return 0;
    if (!sq_an_optimize_schema(vm, db, NULL, 0, &changed)) return 0;
    for (int i = 0; i < db->nschemas; i++) {
        if (!sq_an_optimize_schema(vm, db, db->schemas[i].name, 0, &changed)) return 0;
    }
    if (changed && !db->tx) sq_db_save(db);
    return 1;
}
static int sq_exec_stmt_inner(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out) {
    if (res) memset(res, 0, sizeof(*res));
    if (changes_out) *changes_out = 0; if (lastid_out) *lastid_out = 0;
    if (!db || !db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return 0; }
    if (db->read_only) {
        int mut = (s->kind == ST_INSERT || s->kind == ST_UPDATE || s->kind == ST_DELETE || s->kind == ST_CREATE_TABLE ||
                   s->kind == ST_DROP_TABLE || s->kind == ST_ALTER_TABLE || s->kind == ST_CREATE_VIEW || s->kind == ST_DROP_VIEW ||
                   s->kind == ST_CREATE_INDEX || s->kind == ST_DROP_INDEX || s->kind == ST_CREATE_TRIGGER || s->kind == ST_DROP_TRIGGER ||
                   (s->kind == ST_PRAGMA && s->pragma_has_val));
        if (mut) { sq_throw_sql(vm, "attempt to write a readonly database"); return 0; }
    }
    if ((s->kind == ST_UPDATE || s->kind == ST_DELETE) && s->idx_hint && !sq_check_index_hint(vm, db, s->idx_hint, s->table)) return 0;
    if (s->nctes > 0) {
        int n = s->nctes; if (n > 32) { sq_throw_sql(vm, "too many CTEs"); return 0; }
        int saved_flag[32];
        for (int i = 0; i < n; i++) saved_flag[i] = 0;
        int ok = 1;
        for (int i = 0; i < n && ok; i++) {
            SqCte *cte = &s->ctes[i];
            SqStmt *q = cte->query;
            if (!q) { sq_throw_sql(vm, "syntax error"); ok = 0; break; }
            int recursive = 0, last_idx = q->ncompound - 1;
            if (q->kind == ST_SELECT && !q->is_values) {
                int baseref = sq_stmt_direct_ref_count(q, cte->name) > 0 || sq_term_expr_refs(q, cte->name);
                if (baseref) {
                    char m[220]; snprintf(m, sizeof(m), "circular reference: %s", cte->name);
                    sq_throw_sql(vm, m); ok = 0; break;
                }
            }
            if (q->kind == ST_SELECT && q->ncompound > 0) {
                SqStmt *last = q->compound[last_idx];
                int lastdirect = sq_stmt_direct_ref_count(last, cte->name);
                int lastexpr = sq_term_expr_refs(last, cte->name);
                int lastref = lastdirect > 0 || lastexpr;
                int anyotherref = 0;
                for (int ci = 0; ci < last_idx; ci++) {
                    SqStmt *ct = q->compound[ci];
                    if (sq_stmt_direct_ref_count(ct, cte->name) > 0 || sq_term_expr_refs(ct, cte->name)) anyotherref = 1;
                }
                if (lastref || anyotherref) {
                    if (!lastref || anyotherref || lastexpr) {
                        char m[220]; snprintf(m, sizeof(m), "circular reference: %s", cte->name);
                        sq_throw_sql(vm, m); ok = 0; break;
                    }
                    if (lastdirect > 1) {
                        char m[240]; snprintf(m, sizeof(m), "multiple references to recursive table: %s", cte->name);
                        sq_throw_sql(vm, m); ok = 0; break;
                    }
                    if (sq_recursive_term_has_agg(db, last)) {
                        sq_throw_sql(vm, "recursive aggregate queries not supported"); ok = 0; break;
                    }
                    recursive = 1;
                }
            }
            if (recursive) {
                SqResult base; memset(&base, 0, sizeof(base));
                int save_nc = q->ncompound; SqStmt **save_cp = q->compound; int *save_all = q->compound_all; int *save_op = q->compound_op;
                q->ncompound = 0; q->compound = NULL; q->compound_all = NULL; q->compound_op = NULL;
                int bok = sq_exec_stmt(vm, db, q, bind, &base, NULL, NULL);
                q->ncompound = save_nc; q->compound = save_cp; q->compound_all = save_all; q->compound_op = save_op;
                if (!bok) { sq_result_free(&base); ok = 0; break; }
                int ncol = base.ncol;
                SqRow **accrows = NULL; int nacc = 0, capacc = 0;
                if (save_nc > 0 && save_all[0] == 0) sq_rs_add_result(&accrows, &nacc, &capacc, &base, ncol, 1);
                else sq_rs_add_result(&accrows, &nacc, &capacc, &base, ncol, 0);
                for (int ci = 0; ci < last_idx && ok; ci++) {
                    SqResult pr; memset(&pr, 0, sizeof(pr));
                    SqStmt tmp = *q->compound[ci];
                    if (!sq_exec_stmt(vm, db, &tmp, bind, &pr, NULL, NULL)) { sq_result_free(&pr); ok = 0; break; }
                    if (pr.ncol != ncol) {
                        sq_throw_sql(vm, "SELECTs to the left and right of UNION do not have the same number of result columns");
                        sq_result_free(&pr); ok = 0; break;
                    }
                    sq_rs_add_result(&accrows, &nacc, &capacc, &pr, ncol, save_all[ci] == 0);
                    sq_result_free(&pr);
                }
                if (!ok) { sq_rs_rows_free(accrows, nacc, ncol); sq_result_free(&base); break; }
                SqTable *old = sq_find_table(db, cte->name);
                if (old) { char h[96]; snprintf(h, sizeof(h), "__cte_saved_%d_%p", i, (void *)old); free(old->name); old->name = xstrdup(h); saved_flag[i] = 1; }
                SqTable *t = sq_add_table(db, cte->name);
                if (!sq_cte_define_table(vm, t, &base, cte)) { ok = 0; sq_rs_rows_free(accrows, nacc, ncol); sq_result_free(&base); break; }
                sq_result_free(&base);
                SqRow **queue = NULL; int nq = 0, cq = 0;
                for (int j = 0; j < nacc; j++) {
                    if (nq + 1 > cq) { cq = cq ? cq * 2 : 16; queue = (SqRow **)xrealloc(queue, sizeof(SqRow *) * (size_t)cq); }
                    queue[nq++] = sq_rs_row_copy(accrows[j], ncol);
                }
                int all = save_all[last_idx];
                long long reclimit = -1;
                SqStmt *rlast = q->compound[last_idx];
                if (rlast->limit) {
                    SqEval lctx; memset(&lctx, 0, sizeof(lctx)); lctx.vm = vm; lctx.db = db; lctx.bind = bind;
                    SqVal lv; sqval_null(&lv);
                    if (!sq_eval(&lctx, rlast->limit, &lv)) { sqval_free(&lv); ok = 0; sq_rs_rows_free(accrows, nacc, ncol); sq_rs_rows_free(queue, nq, ncol); break; }
                    reclimit = sqval_i64(&lv); sqval_free(&lv);
                    if (reclimit < 0) reclimit = -1;
                    if (reclimit >= 0 && nacc > reclimit) {
                        for (int z = (int)reclimit; z < nacc; z++) sq_row_free(accrows[z], ncol);
                        nacc = (int)reclimit;
                        if (nq > nacc) { for (int z = nacc; z < nq; z++) sq_row_free(queue[z], ncol); nq = nacc; }
                    }
                }
                int stop_rec = (reclimit >= 0 && nacc >= reclimit);
                for (int iter = 0; nq > 0 && !stop_rec; iter++) {
                    if (iter >= 50000 || nacc >= 1000000) { sq_throw_sql(vm, "recursive query limit exceeded"); ok = 0; break; }
                    for (int r = 0; r < t->nrow; r++) sq_row_free(t->rows[r], ncol);
                    t->nrow = 0;
                    for (int j = 0; j < nq; j++) sq_table_append(t, sq_rs_row_copy(queue[j], ncol));
                    SqResult pr; memset(&pr, 0, sizeof(pr));
                    SqStmt tmp = *q->compound[last_idx];
                    tmp.limit = NULL; tmp.offset = NULL;
                    if (!sq_exec_stmt(vm, db, &tmp, bind, &pr, NULL, NULL)) { sq_result_free(&pr); ok = 0; break; }
                    if (pr.ncol != ncol) {
                        sq_throw_sql(vm, "SELECTs to the left and right of UNION do not have the same number of result columns");
                        sq_result_free(&pr); ok = 0; break;
                    }
                    SqRow **next = NULL; int nn = 0, cn = 0;
                    for (int r = 0; r < pr.nrow; r++) {
                        SqRow *nr = sq_row_from_result_row(&pr, r, ncol);
                        if (!all) {
                            int dup = 0;
                            for (int k = 0; k < nacc && !dup; k++) if (sq_rs_row_eq(accrows[k], nr, ncol)) dup = 1;
                            for (int k = 0; k < nn && !dup; k++) if (sq_rs_row_eq(next[k], nr, ncol)) dup = 1;
                            if (dup) { sq_row_free(nr, ncol); continue; }
                        }
                        if (nn + 1 > cn) { cn = cn ? cn * 2 : 16; next = (SqRow **)xrealloc(next, sizeof(SqRow *) * (size_t)cn); }
                        next[nn++] = nr;
                        if (nacc + 1 > capacc) { capacc = capacc ? capacc * 2 : 16; accrows = (SqRow **)xrealloc(accrows, sizeof(SqRow *) * (size_t)capacc); }
                        accrows[nacc++] = sq_rs_row_copy(nr, ncol);
                        if (reclimit >= 0 && nacc >= reclimit) { stop_rec = 1; break; }
                    }
                    sq_result_free(&pr);
                    sq_rs_rows_free(queue, nq, ncol);
                    queue = next; nq = nn; cq = cn;
                }
                sq_rs_rows_free(queue, nq, ncol);
                if (ok) {
                    for (int r = 0; r < t->nrow; r++) sq_row_free(t->rows[r], ncol);
                    t->nrow = 0;
                    for (int j = 0; j < nacc; j++) sq_table_append(t, accrows[j]);
                    free(accrows);
                } else {
                    sq_rs_rows_free(accrows, nacc, ncol);
                }
                continue;
            }
            SqResult r; memset(&r, 0, sizeof(r));
            if (!sq_exec_stmt(vm, db, q, bind, &r, NULL, NULL)) { ok = 0; sq_result_free(&r); break; }
            SqTable *old = sq_find_table(db, cte->name);
            if (old) { char h[96]; snprintf(h, sizeof(h), "__cte_saved_%d_%p", i, (void *)old); free(old->name); old->name = xstrdup(h); saved_flag[i] = 1; }
            SqTable *t = sq_add_table(db, cte->name);
            if (!sq_cte_define_table(vm, t, &r, cte)) { ok = 0; sq_result_free(&r); break; }
            for (int rr = 0; rr < r.nrow; rr++) {
                SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
                for (int c = 0; c < t->ncol; c++) { if (r.rows[rr]) sqval_copy(&vals[c], &r.rows[rr][c]); else sqval_null(&vals[c]); }
                SqRow *row = (SqRow *)xmalloc(sizeof(SqRow)); row->jrowids = NULL; row->njrowids = 0; row->jrowid_mask = 0; row->vals = vals; sq_table_append(t, row);
            }
            sq_result_free(&r);
        }
        int saved_n = s->nctes; SqCte *saved_c = s->ctes; s->nctes = 0; s->ctes = NULL;
        int rc = 0;
        if (ok) rc = sq_exec_stmt(vm, db, s, bind, res, changes_out, lastid_out);
        s->nctes = saved_n; s->ctes = saved_c;
        for (int i = n - 1; i >= 0; i--) {
            SqTable *t = sq_find_table(db, s->ctes[i].name);
            if (t) sq_db_remove_table(db, s->ctes[i].name);
            if (saved_flag[i]) {
                char h[96]; snprintf(h, sizeof(h), "__cte_saved_%d_", i);
                for (int j = 0; j < db->ntables; j++) if (!strncmp(db->tables[j]->name, h, strlen(h))) { free(db->tables[j]->name); db->tables[j]->name = xstrdup(s->ctes[i].name); break; }
            }
        }
        return rc;
    }
    if (sq_stmt_has_derived_joins(s)) {
        int nj = s->njoins;
        SqJoin *tj = (SqJoin *)xmalloc(sizeof(SqJoin) * (size_t)(nj > 0 ? nj : 1));
        memcpy(tj, s->joins, sizeof(SqJoin) * (size_t)nj);
        char **tn = (char **)sq_calloc((size_t)(nj > 0 ? nj : 1), sizeof(char *));
        int ok = 1;
        for (int i = 0; i < nj && ok; i++) {
            if (!s->joins[i].derived) continue;
            SqResult dr; memset(&dr, 0, sizeof(dr));
            if (!sq_exec_stmt(vm, db, s->joins[i].derived, bind, &dr, NULL, NULL)) { ok = 0; sq_result_free(&dr); break; }
            static int jderived_seq = 0;
            char tname[112]; snprintf(tname, sizeof(tname), "__jderived_%d_%p_%d", ++jderived_seq, (void *)s, i);
            SqTable *dt = NULL;
            if (!sq_materialize_result_table(vm, db, tname, &dr, &dt)) { ok = 0; sq_result_free(&dr); break; }
            sq_result_free(&dr);
            tn[i] = xstrdup(tname);
            tj[i].table = tn[i]; tj[i].derived = NULL;
        }
        int rc = 0;
        if (ok) {
            SqStmt tmp = *s; tmp.joins = tj;
            rc = sq_exec_stmt(vm, db, &tmp, bind, res, changes_out, lastid_out);
        }
        for (int i = 0; i < nj; i++) if (tn[i]) { sq_db_remove_table(db, tn[i]); free(tn[i]); }
        free(tn); free(tj);
        return rc;
    }
    if (s->kind == ST_SELECT && s->ncompound > 0) {
        int mowner = 0;
        if (!db->master_active) { db->master_active = 1; mowner = 1; sq_master_materialize(db); }
        int mrc = sq_exec_compound(vm, db, s, bind, res);
        if (mowner) sq_master_remove(db);
        return mrc;
    }
    if (s->kind == ST_SELECT && s->is_values) {
        if (!sq_exec_values(vm, db, s, bind, res)) return 0;
        if (!sq_bind_finish(vm, bind)) return 0;
        return 1;
    }
    if (s->kind == ST_SELECT && s->derived) {
        static int derived_seq = 0;
        SqResult dr; memset(&dr, 0, sizeof(dr));
        if (!sq_exec_stmt(vm, db, s->derived, bind, &dr, NULL, NULL)) { sq_result_free(&dr); return 0; }
        char tname[96]; snprintf(tname, sizeof(tname), "__derived_%d_%p", ++derived_seq, (void *)s);
        SqTable *dt = NULL;
        if (!sq_materialize_result_table(vm, db, tname, &dr, &dt)) { sq_result_free(&dr); return 0; }
        sq_result_free(&dr);
        SqStmt tmp = *s;
        tmp.derived = NULL; tmp.table = tname; tmp.alias = s->alias;
        int rc = sq_exec_stmt(vm, db, &tmp, bind, res, changes_out, lastid_out);
        sq_db_remove_table(db, tmp.table);
        return rc;
    }
    SqEval ctx; memset(&ctx, 0, sizeof(ctx)); ctx.vm = vm; ctx.db = db; ctx.bind = bind;
    if (s->kind == ST_SELECT && s->tvf_name) return sq_exec_tvf(vm, db, s, bind, res, changes_out, lastid_out);
    if (s->kind == ST_NOOP) { return 1; }
    if (s->kind == ST_REINDEX) {
        if (!s->table || !s->table[0]) return 1;
        char pre[128]; int has_pre = sq_name_schema_prefix(s->table, pre, sizeof(pre));
        const char *loc = has_pre ? strchr(s->table, '.') + 1 : s->table;
        if (has_pre) {
            if (strcasecmp(pre, "main") && strcasecmp(pre, "temp") && sq_schema_find(db, pre) < 0) {
                char m[200]; snprintf(m, sizeof(m), "unknown database %s", pre); sq_throw_sql(vm, m); return 0;
            }
            int ok = sq_find_index(db, s->table) != NULL || sq_find_table(db, s->table) != NULL;
            if (!ok) { sq_throw_sql(vm, "unable to identify the object to be reindexed"); return 0; }
            return 1;
        }
        if (sq_find_index(db, loc) || sq_find_table(db, loc)) return 1;
        if (!strcasecmp(loc, "BINARY") || !strcasecmp(loc, "NOCASE") || !strcasecmp(loc, "RTRIM")) return 1;
        sq_throw_sql(vm, "unable to identify the object to be reindexed"); return 0;
    }
    if (s->kind == ST_ANALYZE) {
        int target_all = 0, target_temp = 0, has_pre = 0;
        const char *tpre = NULL; char prebuf[128]; const char *tloc = NULL;
        if (!s->table || !s->table[0]) { target_all = 1; }
        else if (!strcasecmp(s->table, "main")) { has_pre = 1; tpre = NULL; }
        else if (!strcasecmp(s->table, "temp")) { has_pre = 1; tpre = "temp"; target_temp = 1; }
        else if (sq_name_schema_prefix(s->table, prebuf, sizeof(prebuf))) {
            has_pre = 1;
            if (!strcasecmp(prebuf, "main")) { tpre = NULL; }
            else if (!strcasecmp(prebuf, "temp")) { tpre = "temp"; target_temp = 1; }
            else if (sq_schema_find(db, prebuf) >= 0) { tpre = prebuf; }
            else { char m[200]; snprintf(m, sizeof(m), "unknown database %s", prebuf); sq_throw_sql(vm, m); return 0; }
            tloc = strchr(s->table, '.') + 1;
        } else if (sq_schema_find(db, s->table) >= 0 && !sq_find_table(db, s->table)) {
            tpre = s->table; tloc = NULL;
        } else { tloc = s->table; }
        SqTable *found_t = NULL;
        if (tloc) {
            if (target_temp) {
                found_t = sq_find_table_ns(db, tloc, 1);
            } else if (tpre) {
                char full[256]; snprintf(full, sizeof(full), "%s.%s", tpre, tloc);
                found_t = sq_find_table(db, full);
            } else if (has_pre) {
                found_t = sq_find_table_ns(db, tloc, 0);
            } else {
                found_t = sq_find_table(db, tloc);
            }
            if (!found_t) { char m[220]; snprintf(m, sizeof(m), "no such table: %s", tloc); sq_throw_sql(vm, m); return 0; }
        }
        if (target_all) {
            int has_temp = 0;
            for (int i = 0; i < db->ntables; i++) if (sq_table_is_in_an_schema(db->tables[i], NULL, 1)) { has_temp = 1; break; }
            if (has_temp && !sq_an_populate_schema(vm, db, NULL, 1)) return 0;
            if (!sq_an_populate_schema(vm, db, NULL, 0)) return 0;
            for (int si = 0; si < db->nschemas; si++) {
                if (!sq_an_populate_schema(vm, db, db->schemas[si].name, 0)) return 0;
            }
        } else if (!tloc) {
            if (target_temp) { if (!sq_an_populate_schema(vm, db, NULL, 1)) return 0; }
            else { if (!sq_an_populate_schema(vm, db, tpre, 0)) return 0; }
        } else if (found_t) {
            char sch[160]; const char *schp = NULL; int tmp = found_t->temp;
            const char *dot = strchr(found_t->name, '.');
            if (dot && !tmp) {
                size_t n = (size_t)(dot - found_t->name);
                if (n >= sizeof(sch)) n = sizeof(sch) - 1;
                memcpy(sch, found_t->name, n); sch[n] = 0; schp = sch;
            }
            SqTable *stat = sq_an_stat_for_table(db, found_t);
            if (!stat) stat = sq_an_ensure_stat(db, schp, tmp);
            sq_an_clear_rows(stat, sq_name_local(found_t->name));
            if (!sq_an_table_stats(vm, db, found_t, stat)) return 0;
        }
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_VACUUM_INTO) {
        if (!s->attach_path || !s->attach_path[0]) { sq_throw_sql(vm, "near syntax error"); return 0; }
        if (db->tx) { sq_throw_sql(vm, "cannot VACUUM from within a transaction"); return 0; }
        char vpre[130]; const char *vprefix = NULL;
        if (s->table && !strcasecmp(s->table, "main")) vprefix = NULL;
        else if (s->table && !strcasecmp(s->table, "temp")) return 1;
        else if (s->table && s->table[0]) {
            if (sq_schema_find(db, s->table) < 0) { char vm2[200]; snprintf(vm2, sizeof(vm2), "unknown database %s", s->table); sq_throw_sql(vm, vm2); return 0; }
            snprintf(vpre, sizeof(vpre), "%s.", s->table); vprefix = vpre;
        }
        struct stat vst;
        if (stat(s->attach_path, &vst) == 0) { sq_throw_sql(vm, "output file already exists"); return 0; }
        if (!sq_db_save_scope(db, s->attach_path, vprefix)) { sq_throw_sql(vm, "unable to open database file"); return 0; }
        return 1;
    }
    if (s->kind == ST_ATTACH) {
        if (!s->table || !s->table[0]) { sq_throw_sql(vm, "near attach: syntax error"); return 0; }
        if (!strcasecmp(s->table, "main") || !strcasecmp(s->table, "temp") || sq_schema_find(db, s->table) >= 0) {
            char m[200]; snprintf(m, sizeof(m), "database %s is already in use", s->table); sq_throw_sql(vm, m); return 0;
        }
        if (db->nschemas >= 10) { sq_throw_sql(vm, "too many attached databases - max 10"); return 0; }
        if (db->nschemas + 1 > db->schemacap) {
            db->schemacap = db->schemacap ? db->schemacap * 2 : 4;
            db->schemas = (SqSchema *)xrealloc(db->schemas, sizeof(SqSchema) * (size_t)db->schemacap);
        }
        SqSchema *sc = &db->schemas[db->nschemas++];
        memset(sc, 0, sizeof(*sc)); sc->name = xstrdup(s->table); sc->path = xstrdup(s->attach_path ? s->attach_path : ""); sc->seq = db->nschemas;
        if (!sq_attach_load_file(db, sc->name, sc->path)) {
            free(sc->name); free(sc->path); db->nschemas--;
            sq_throw_sql(vm, "file is not a database"); return 0;
        }
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_DETACH) {
        if (!s->table) { sq_throw_sql(vm, "near detach: syntax error"); return 0; }
        if (!strcasecmp(s->table, "main") || !strcasecmp(s->table, "temp")) {
            char m[200]; snprintf(m, sizeof(m), "cannot detach database %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        int si = sq_schema_find(db, s->table);
        if (si < 0) { char m[200]; snprintf(m, sizeof(m), "no such database: %s", s->table); sq_throw_sql(vm, m); return 0; }
        if (db->tx) { char m[200]; snprintf(m, sizeof(m), "database %s is locked", s->table); sq_throw_sql(vm, m); return 0; }
        size_t pl = strlen(s->table); char *pre = (char *)xmalloc(pl + 2); memcpy(pre, s->table, pl); pre[pl] = '.'; pre[pl + 1] = 0;
        int out = 0;
        for (int i = 0; i < db->ntables; i++) { SqTable *t = db->tables[i]; if (t && t->name && !strncasecmp(t->name, pre, pl + 1)) sq_table_free(t); else db->tables[out++] = t; }
        db->ntables = out; out = 0;
        for (int i = 0; i < db->nviews; i++) { SqView *v = &db->views[i]; if (v->name && !strncasecmp(v->name, pre, pl + 1)) { free(v->name); free(v->sql); for (int c = 0; c < v->ncols; c++) free(v->cols[c]); free(v->cols); if (v->query) sq_stmt_free(v->query); } else db->views[out++] = *v; }
        db->nviews = out; out = 0;
        for (int i = 0; i < db->nindexes; i++) { SqIndex *x = &db->indexes[i]; if (x->name && !strncasecmp(x->name, pre, pl + 1)) { free(x->name); free(x->table); free(x->sql); for (int c = 0; c < x->ncols; c++) { free(x->cols[c]); if (x->colls) free(x->colls[c]); if (x->exprs) sq_expr_free(x->exprs[c]); } free(x->cols); free(x->colls); free(x->desc); free(x->exprs); sq_expr_free(x->partial_expr); } else db->indexes[out++] = *x; }
        db->nindexes = out; out = 0;
        for (int i = 0; i < db->ntriggers; i++) { SqTrigger *tr = &db->triggers[i]; if (tr->name && !strncasecmp(tr->name, pre, pl + 1)) sq_trigger_free_fields(tr); else db->triggers[out++] = *tr; }
        db->ntriggers = out; free(pre);
        free(db->schemas[si].name); free(db->schemas[si].path);
        for (int i = si; i + 1 < db->nschemas; i++) db->schemas[i] = db->schemas[i + 1];
        db->nschemas--;
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_PRAGMA) return sq_exec_pragma(vm, db, s, res);
    if (s->kind == ST_CREATE_INDEX) {
        if (!s->table || !s->alias) { sq_throw_sql(vm, "syntax error"); return 0; }
        int idx_tmp = 0;
        if (!sq_prepare_create_name(vm, db, &s->table, &idx_tmp)) return 0;
        char ipre[128];
        if (sq_name_attached_prefix(db, s->table, ipre, sizeof(ipre)) && !strchr(s->alias, '.')) {
            char *ta = (char *)xmalloc(strlen(ipre) + strlen(s->alias) + 2); sprintf(ta, "%s.%s", ipre, s->alias); free(s->alias); s->alias = ta;
        }
        if (!sq_prepare_create_name(vm, db, &s->alias, NULL)) return 0;
        SqTable *t = sq_find_table(db, s->alias);
        if (!t) { char m[220]; snprintf(m, sizeof(m), "no such table: main.%s", s->alias); sq_throw_sql(vm, m); return 0; }
        SqIndex *ex = sq_find_index_ns(db, s->table, t->temp);
        if (!ex) ex = sq_find_index_ns(db, s->table, idx_tmp);
        if (ex) {
            if (s->if_not_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "index %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        for (int k = 0; k < s->nvcols; k++) {
            if (s->vexprs && s->vexprs[k]) {
                char emsg[256];
                if (sq_index_bad_expr_mode(s->vexprs[k], emsg, sizeof(emsg), 1)) { sq_throw_sql(vm, emsg); return 0; }
                if (sq_expr_unknown_func(db, s->vexprs[k], emsg, sizeof(emsg))) { sq_throw_sql(vm, emsg); return 0; }
                SqExpr *bc = sq_index_find_bad_col(t, s->vexprs[k]);
                if (bc) {
                    Buf b; buf_init(&b); buf_append(&b, "no such column: ");
                    if (bc->table) { buf_append(&b, bc->table); buf_putc(&b, '.'); }
                    buf_append(&b, bc->name ? bc->name : "");
                    char *msg = buf_take(&b); sq_throw_sql(vm, msg ? msg : "no such column"); free(msg); return 0;
                }
                continue;
            }
            if (!s->vcols[k] || sq_table_col(t, s->vcols[k]) < 0) {
                char m[220]; snprintf(m, sizeof(m), "no such column: %s", s->vcols[k] ? s->vcols[k] : ""); sq_throw_sql(vm, m); return 0;
            }
        }
        if (s->idx_partial_expr) {
            char pmsg[256];
            if (sq_index_bad_expr(s->idx_partial_expr, pmsg, sizeof(pmsg))) { sq_throw_sql(vm, pmsg); return 0; }
            if (sq_expr_unknown_func(db, s->idx_partial_expr, pmsg, sizeof(pmsg))) { sq_throw_sql(vm, pmsg); return 0; }
            SqExpr *bc = sq_index_find_bad_col(t, s->idx_partial_expr);
            if (bc) {
                Buf b; buf_init(&b); buf_append(&b, "no such column: ");
                if (bc->table) { buf_append(&b, bc->table); buf_putc(&b, '.'); }
                buf_append(&b, bc->name ? bc->name : "");
                char *msg = buf_take(&b); sq_throw_sql(vm, msg ? msg : "no such column"); free(msg); return 0;
            }
        }
        if (s->idx_unique && s->nvcols > 0) {
            SqIndex tmpix; memset(&tmpix, 0, sizeof(tmpix));
            tmpix.table = t->name; tmpix.name = s->table; tmpix.unique = 1; tmpix.cols = s->vcols; tmpix.colls = s->icolls; tmpix.exprs = s->vexprs; tmpix.ncols = s->nvcols;
            tmpix.partial = s->idx_partial; tmpix.partial_expr = s->idx_partial_expr;
            for (int r = 0; r < t->nrow; r++) {
                if (!t->rows[r] || !sq_index_where_active(vm, db, t, &tmpix, t->rows[r])) continue;
                for (int q = r + 1; q < t->nrow; q++) {
                    if (!t->rows[q] || !sq_index_where_active(vm, db, t, &tmpix, t->rows[q])) continue;
                    if (sq_index_dup_row(vm, db, t, &tmpix, t->rows[r], t->rows[q])) {
                        Buf b; buf_init(&b); buf_append(&b, "UNIQUE constraint failed: ");
                        int has_expr = 0; for (int k = 0; k < s->nvcols; k++) if (s->vexprs && s->vexprs[k]) has_expr = 1;
                        if (has_expr) { buf_append(&b, "index '"); buf_append(&b, s->table ? s->table : ""); buf_putc(&b, '\''); }
                        else for (int k = 0; k < s->nvcols; k++) { if (k) buf_append(&b, ", "); buf_append(&b, t->name); buf_putc(&b, '.'); buf_append(&b, s->vcols[k] ? s->vcols[k] : ""); }
                        char *msg = buf_take(&b); sq_throw_sql(vm, msg ? msg : "UNIQUE constraint failed"); free(msg); return 0;
                    }
                }
            }
        }
        if (db->nindexes + 1 > db->indexcap) {
            db->indexcap = db->indexcap ? db->indexcap * 2 : 8;
            db->indexes = (SqIndex *)xrealloc(db->indexes, sizeof(SqIndex) * (size_t)db->indexcap);
        }
        SqIndex *ix = &db->indexes[db->nindexes++];
        memset(ix, 0, sizeof(*ix));
        ix->name = xstrdup(s->table); ix->table = xstrdup(s->alias);
        ix->sql = s->src_sql ? sq_norm_obj_ddl(db, s->src_sql) : NULL; ix->order = ++db->schema_seq; ix->temp = t->temp;
        ix->unique = s->idx_unique; ix->partial = s->idx_partial; ix->partial_expr = s->idx_partial_expr ? sq_expr_dup(s->idx_partial_expr) : NULL; ix->ncols = s->nvcols;
        if (ix->ncols > 0) {
            ix->cols = (char **)xmalloc(sizeof(char *) * (size_t)ix->ncols);
            ix->colls = (char **)sq_calloc((size_t)ix->ncols, sizeof(char *));
            ix->desc = (int *)sq_calloc((size_t)ix->ncols, sizeof(int));
            for (int k = 0; k < ix->ncols; k++) ix->desc[k] = s->idesc ? s->idesc[k] : 0;
            if (s->vexprs) { int any_expr = 0; for (int k = 0; k < ix->ncols; k++) if (s->vexprs[k]) any_expr = 1; if (any_expr) ix->exprs = (SqExpr **)sq_calloc((size_t)ix->ncols, sizeof(SqExpr *)); }
            for (int k = 0; k < ix->ncols; k++) {
                if (s->vexprs && s->vexprs[k]) { ix->cols[k] = NULL; ix->exprs[k] = sq_expr_dup(s->vexprs[k]); }
                else ix->cols[k] = xstrdup(s->vcols[k]);
                if (s->icolls && s->icolls[k]) ix->colls[k] = xstrdup(s->icolls[k]);
            }
        }
        sq_schema_version_bump(db, ix->name, ix->temp);
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_DROP_INDEX) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        int ii = -1;
        SqIndex *dix = sq_find_index(db, s->table);
        if (dix) ii = (int)(dix - db->indexes);
        if (ii < 0) {
            if (sq_find_autoindex(db, s->table, -1, NULL, NULL, NULL)) { sq_throw_sql(vm, "index associated with UNIQUE or PRIMARY KEY constraint cannot be dropped"); return 0; }
            if (s->if_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "no such index: %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        sq_schema_version_bump(db, db->indexes[ii].name, db->indexes[ii].temp);
        free(db->indexes[ii].name); free(db->indexes[ii].table); free(db->indexes[ii].sql);
        for (int c = 0; c < db->indexes[ii].ncols; c++) { free(db->indexes[ii].cols[c]); if (db->indexes[ii].colls) free(db->indexes[ii].colls[c]); if (db->indexes[ii].exprs) sq_expr_free(db->indexes[ii].exprs[c]); }
        free(db->indexes[ii].cols); free(db->indexes[ii].colls); free(db->indexes[ii].desc); free(db->indexes[ii].exprs);
        sq_expr_free(db->indexes[ii].partial_expr);
        for (int i = ii; i + 1 < db->nindexes; i++) db->indexes[i] = db->indexes[i + 1];
        db->nindexes--;
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_CREATE_VIEW) {
        if (!s->table || !s->view_query) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (!sq_prepare_create_name(vm, db, &s->table, &s->create_temp)) return 0;
        if (sq_find_table_ns(db, s->table, s->create_temp)) {
            char m[220]; snprintf(m, sizeof(m), "table %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        SqView *exist = sq_find_view_ns(db, s->table, s->create_temp);
        if (exist) {
            if (s->if_not_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "view %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        if (db->nviews + 1 > db->viewcap) {
            db->viewcap = db->viewcap ? db->viewcap * 2 : 8;
            db->views = (SqView *)xrealloc(db->views, sizeof(SqView) * (size_t)db->viewcap);
        }
        SqView *v = &db->views[db->nviews++];
        memset(v, 0, sizeof(*v));
        v->name = xstrdup(s->table); v->query = s->view_query; s->view_query = NULL;
        v->sql = s->src_sql ? sq_norm_obj_ddl(db, s->src_sql) : NULL; v->order = ++db->schema_seq; v->temp = s->create_temp; if (v->temp) db->temp_used = 1;
        v->ncols = s->nvcols;
        if (v->ncols > 0) {
            v->cols = (char **)xmalloc(sizeof(char *) * (size_t)v->ncols);
            for (int i = 0; i < v->ncols; i++) v->cols[i] = xstrdup(s->vcols[i]);
        }
        sq_schema_version_bump(db, v->name, v->temp);
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_DROP_VIEW) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (sq_find_table(db, s->table)) {
            char m[220]; snprintf(m, sizeof(m), "use DROP TABLE to delete table %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        int vi = -1;
        SqView *dv = sq_find_view(db, s->table);
        if (dv) vi = (int)(dv - db->views);
        if (vi < 0) {
            if (s->if_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "no such view: %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        sq_schema_version_bump(db, db->views[vi].name, db->views[vi].temp);
        free(db->views[vi].name); free(db->views[vi].sql);
        for (int c = 0; c < db->views[vi].ncols; c++) free(db->views[vi].cols[c]);
        free(db->views[vi].cols);
        if (db->views[vi].query) sq_stmt_free(db->views[vi].query);
        for (int i = vi; i + 1 < db->nviews; i++) db->views[i] = db->views[i + 1];
        db->nviews--;
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_CREATE_TRIGGER) {
        if (!s->table || !s->alias || s->trig_event == 0) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (!sq_prepare_create_name(vm, db, &s->table, NULL)) return 0;
        char tpre[128];
        if (sq_name_attached_prefix(db, s->table, tpre, sizeof(tpre)) && !strchr(s->alias, '.')) {
            char *ta = (char *)xmalloc(strlen(tpre) + strlen(s->alias) + 2); sprintf(ta, "%s.%s", tpre, s->alias); free(s->alias); s->alias = ta;
        }
        if (!sq_prepare_create_name(vm, db, &s->alias, NULL)) return 0;
        SqTable *trtbl = sq_find_table(db, s->alias);
        SqView *trview = sq_find_view(db, s->alias);
        int tr_want_temp = s->create_temp || (trtbl && trtbl->temp) || (trview && trview->temp);
        SqTrigger *ex = sq_find_trigger_ns(db, s->table, tr_want_temp);
        if (ex) {
            if (s->if_not_exists) { return 1; }
            char m[240]; snprintf(m, sizeof(m), "trigger %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        if (s->trig_timing == 2 && !trview) {
            if (trtbl) { char m[240]; snprintf(m, sizeof(m), "cannot create INSTEAD OF trigger on table: %s", s->alias); sq_throw_sql(vm, m); return 0; }
            char m[240]; snprintf(m, sizeof(m), "no such table: main.%s", s->alias); sq_throw_sql(vm, m); return 0;
        }
        if (s->trig_timing != 2 && trview) {
            char m[240]; snprintf(m, sizeof(m), "cannot create %s trigger on view: %s", s->trig_timing == 0 ? "BEFORE" : "AFTER", s->alias); sq_throw_sql(vm, m); return 0;
        }
        if (!trtbl && !trview) { char m[240]; snprintf(m, sizeof(m), "no such table: main.%s", s->alias); sq_throw_sql(vm, m); return 0; }
        if (db->ntriggers + 1 > db->triggercap) {
            db->triggercap = db->triggercap ? db->triggercap * 2 : 8;
            db->triggers = (SqTrigger *)xrealloc(db->triggers, sizeof(SqTrigger) * (size_t)db->triggercap);
        }
        SqTrigger *tr = &db->triggers[db->ntriggers++];
        memset(tr, 0, sizeof(*tr));
        tr->name = xstrdup(s->table); tr->table = xstrdup(s->alias);
        tr->sql = s->src_sql ? sq_norm_obj_ddl(db, s->src_sql) : NULL; tr->order = ++db->schema_seq; tr->temp = s->create_temp || (trtbl && trtbl->temp) || (trview && trview->temp); if (tr->temp) db->temp_used = 1;
        tr->timing = s->trig_timing; tr->event = s->trig_event;
        tr->update_cols = s->trig_update_cols; tr->nupdate_cols = s->ntrig_update_cols;
        s->trig_update_cols = NULL; s->ntrig_update_cols = 0;
        tr->when = s->trig_when; s->trig_when = NULL;
        tr->stmts = s->trig_stmts; tr->nstmts = s->ntrig_stmts;
        s->trig_stmts = NULL; s->ntrig_stmts = 0;
        sq_schema_version_bump(db, tr->name, tr->temp);
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_DROP_TRIGGER) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        int ti = -1;
        SqTrigger *dtr = sq_find_trigger(db, s->table);
        if (dtr) ti = (int)(dtr - db->triggers);
        if (ti < 0) {
            if (s->if_exists) { return 1; }
            char m[240]; snprintf(m, sizeof(m), "no such trigger: %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        sq_schema_version_bump(db, db->triggers[ti].name, db->triggers[ti].temp);
        sq_trigger_free_fields(&db->triggers[ti]);
        for (int i = ti; i + 1 < db->ntriggers; i++) db->triggers[i] = db->triggers[i + 1];
        db->ntriggers--;
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_BEGIN) {
        if (db->tx) { sq_throw_sql(vm, "cannot start a transaction within a transaction"); return 0; }
        db->snap = sq_tables_clone(db->tables, db->ntables); db->nsnap = db->ntables;
        db->tx_schema_seq = db->schema_seq; db->tx_schema_version = db->schema_version;
        db->tx_user_version = db->user_version; db->tx_application_id = db->application_id;
        db->tx_temp_schema_version = db->temp_schema_version; db->tx_temp_user_version = db->temp_user_version; db->tx_temp_application_id = db->temp_application_id;
        sq_schema_vers_capture(db, &db->tx_vers, &db->tx_nvers);
        sq_tx_ddl_capture(db);
        db->tx = 1; db->tx_implicit_sp = 0;
         return 1;
    }
    if (s->kind == ST_COMMIT) {
        if (!db->tx) { sq_throw_sql(vm, "cannot commit - no transaction is active"); return 0; }
        if (sq_db_has_deferred_fk(db) && !sq_fk_check_all(vm, db)) return 0;
        db->defer_fk = 0;
        sq_savepoints_clear(db);
        free(db->tx_vers); db->tx_vers = NULL; db->tx_nvers = 0;
        sq_tables_free(db->snap, db->nsnap); db->snap = NULL; db->nsnap = 0; sq_tx_ddl_clear(db); db->tx = 0;
        if (!sq_db_save(db)) { sq_throw_sql(vm, "unable to write database file"); return 0; }
         return 1;
    }
    if (s->kind == ST_ROLLBACK) {
        if (!db->tx) { sq_throw_sql(vm, "cannot rollback - no transaction is active"); return 0; }
        sq_savepoints_clear(db);
        sq_tables_free(db->tables, db->ntables); db->tables = db->snap; db->ntables = db->nsnap; db->cap = db->nsnap; db->snap = NULL; db->nsnap = 0;
        sq_tx_ddl_restore(db); sq_tx_ddl_clear(db); db->tx = 0;
        db->user_version = db->tx_user_version; db->application_id = db->tx_application_id;
        db->temp_schema_version = db->tx_temp_schema_version; db->temp_user_version = db->tx_temp_user_version; db->temp_application_id = db->tx_temp_application_id;
        sq_schema_vers_restore(db, db->tx_vers, db->tx_nvers);
        free(db->tx_vers); db->tx_vers = NULL; db->tx_nvers = 0;
        db->defer_fk = 0;
         return 1;
    }
    if (s->kind == ST_SAVEPOINT) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (!db->tx) {
            db->snap = sq_tables_clone(db->tables, db->ntables); db->nsnap = db->ntables;
            db->tx_schema_seq = db->schema_seq; db->tx_schema_version = db->schema_version;
            db->tx_user_version = db->user_version; db->tx_application_id = db->application_id;
            db->tx_temp_schema_version = db->temp_schema_version; db->tx_temp_user_version = db->temp_user_version; db->tx_temp_application_id = db->temp_application_id;
            sq_schema_vers_capture(db, &db->tx_vers, &db->tx_nvers);
            sq_tx_ddl_capture(db);
            db->tx = 1; db->tx_implicit_sp = 1;
        }
        sq_savepoint_push(db, s->table);
         return 1;
    }
    if (s->kind == ST_ROLLBACK_TO) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        int spi = -1;
        if (db->tx) for (int i = db->nsavepoints - 1; i >= 0; i--) {
            if (db->savepoints[i].name && !strcasecmp(db->savepoints[i].name, s->table)) { spi = i; break; }
        }
        if (spi < 0) { char m[240]; snprintf(m, sizeof(m), "no such savepoint: %s", s->table); sq_throw_sql(vm, m); return 0; }
        sq_savepoint_restore_to(db, spi);
         return 1;
    }
    if (s->kind == ST_RELEASE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        int spi = -1;
        if (db->tx) for (int i = db->nsavepoints - 1; i >= 0; i--) {
            if (db->savepoints[i].name && !strcasecmp(db->savepoints[i].name, s->table)) { spi = i; break; }
        }
        if (spi < 0) { char m[240]; snprintf(m, sizeof(m), "no such savepoint: %s", s->table); sq_throw_sql(vm, m); return 0; }
        for (int i = db->nsavepoints - 1; i >= spi; i--) {
            SqSavepoint *sp = &db->savepoints[i];
            free(sp->name);
            sq_tables_free(sp->tables, sp->ntables);
            for (int k = 0; k < sp->nddl; k++) free(sp->ddl[k].sql);
            free(sp->ddl);
            free(sp->vers);
        }
        db->nsavepoints = spi;
        if (db->nsavepoints == 0 && db->tx_implicit_sp) {
            db->tx_implicit_sp = 0;
            sq_tables_free(db->snap, db->nsnap); db->snap = NULL; db->nsnap = 0;
            free(db->tx_vers); db->tx_vers = NULL; db->tx_nvers = 0;
            sq_tx_ddl_clear(db); db->tx = 0;
            if (!sq_db_save(db)) { sq_throw_sql(vm, "unable to write database file"); return 0; }
        }
         return 1;
    }
    if (s->kind == ST_CREATE_TABLE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (!sq_prepare_create_name(vm, db, &s->table, &s->create_temp)) return 0;
        if (sq_find_table_ns(db, s->table, s->create_temp)) {
            if (s->if_not_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "table %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        if (!s->create_as && sq_find_view_ns(db, s->table, s->create_temp)) {
            if (s->if_not_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "view %s already exists", s->table); sq_throw_sql(vm, m); return 0;
        }
        if (s->create_as) {
            if (sq_find_view_ns(db, s->table, s->create_temp)) {
                if (s->if_not_exists) { return 1; }
                char m[220]; snprintf(m, sizeof(m), "view %s already exists", s->table); sq_throw_sql(vm, m); return 0;
            }
            if (!s->as_query) { sq_throw_sql(vm, "syntax error"); return 0; }
            SqResult cr; memset(&cr, 0, sizeof(cr));
            if (!sq_exec_stmt(vm, db, s->as_query, bind, &cr, NULL, NULL)) { sq_result_free(&cr); return 0; }
            SqTable *ct = sq_add_table(db, s->table);
            ct->sql = s->src_sql ? sq_strip_schema_ddl(db, xstrdup(s->src_sql)) : NULL; ct->order = ++db->schema_seq; ct->temp = s->create_temp; if (ct->temp) db->temp_used = 1;
            ct->ncol = cr.ncol;
            ct->cols = (SqCol *)sq_calloc((size_t)(ct->ncol ? ct->ncol : 1), sizeof(SqCol));
            char **names = (char **)xmalloc(sizeof(char *) * (size_t)(ct->ncol ? ct->ncol : 1));
            memset(names, 0, sizeof(char *) * (size_t)(ct->ncol ? ct->ncol : 1));
            for (int i = 0; i < ct->ncol; i++) {
                const char *base = (cr.names && cr.names[i]) ? cr.names[i] : "";
                char cand[256]; snprintf(cand, sizeof(cand), "%s", base);
                int suffix = 1;
                for (;;) {
                    int clash = 0;
                    for (int j = 0; j < i; j++) if (names[j] && !strcasecmp(names[j], cand)) { clash = 1; break; }
                    if (!clash) break;
                    snprintf(cand, sizeof(cand), "%s:%d", base, suffix++);
                }
                names[i] = xstrdup(cand);
                ct->cols[i].name = xstrdup(cand);
                const char *raw = (cr.types && cr.types[i]) ? cr.types[i] : "";
                const char *ty = "";
                if (s->as_query->kind == ST_SELECT && !s->as_query->is_values && i < s->as_query->nitems) {
                    SqExpr *ie = s->as_query->items[i].e;
                    if (ie && ie->kind == EX_CAST) raw = ie->name ? ie->name : "";
                }
                if (raw[0]) {
                    if (strcasestr(raw, "INT")) ty = "INT";
                    else if (strcasestr(raw, "CHAR") || strcasestr(raw, "CLOB") || strcasestr(raw, "TEXT")) ty = "TEXT";
                    else if (strcasestr(raw, "BLOB")) ty = "";
                    else if (strcasestr(raw, "REAL") || strcasestr(raw, "FLOA") || strcasestr(raw, "DOUB")) ty = "REAL";
                    else ty = "NUM";
                }
                ct->cols[i].type = xstrdup(ty);
                ct->cols[i].has_default = 0; sqval_null(&ct->cols[i].def);
            }
            {
                Buf sb; buf_init(&sb); buf_append(&sb, "CREATE TABLE "); buf_append(&sb, ct->name); buf_putc(&sb, '(');
                for (int i = 0; i < ct->ncol; i++) {
                    if (i) buf_putc(&sb, ',');
                    buf_append(&sb, ct->cols[i].name ? ct->cols[i].name : "");
                    if (ct->cols[i].type && ct->cols[i].type[0]) { buf_putc(&sb, ' '); buf_append(&sb, ct->cols[i].type); }
                }
                buf_putc(&sb, ')');
                char *sx = (char *)buf_take(&sb); free(ct->sql); ct->sql = sx ? sx : xstrdup("CREATE TABLE");
            }
            free(names);
            if (cr.nrow > 0) {
                ct->cap = cr.nrow; ct->rows = (SqRow **)xmalloc(sizeof(SqRow *) * (size_t)ct->cap);
                for (int r = 0; r < cr.nrow; r++) {
                    SqRow *row = sq_row_new(ct->ncol);
                    for (int c = 0; c < ct->ncol; c++) {
                        sqval_copy(&row->vals[c], &cr.rows[r][c]);
                        sq_affinity(ct->cols[c].type, &row->vals[c]);
                    }
                    ct->rows[ct->nrow++] = row;
                }
            }
            db->last_changes = cr.nrow;
            cr.nrow = 0; sq_result_free(&cr);
            sq_schema_version_bump(db, ct->name, ct->temp);
            if (!db->tx) sq_db_save(db);
            return 1;
        }
        if (s->create_fts && s->fts_content && s->fts_content[0] && s->fts_contentless_delete) {
            sq_throw_sql(vm, "contentless_delete=1 requires a contentless table"); return 0;
        }
        if (s->create_vocab) {
            if (s->vocab_argc != 2 || !s->vocab_target || !s->vocab_mode) { sq_throw_sql(vm, "wrong number of vtable arguments"); return 0; }
            if (strcasecmp(s->vocab_mode, "row") && strcasecmp(s->vocab_mode, "col") && strcasecmp(s->vocab_mode, "instance")) {
                char em[220]; snprintf(em, sizeof(em), "fts5vocab: unknown table type: '%s'", s->vocab_mode); sq_throw_sql(vm, em); return 0;
            }
            SqTable *t = sq_add_table(db, s->table);
            if (s->src_sql && !strncasecmp(s->src_sql, "create", 6)) {
                const char *cp = s->src_sql + 6; while (isspace((unsigned char)*cp)) cp++;
                if (!strncasecmp(cp, "virtual", 7)) { cp += 7; while (isspace((unsigned char)*cp)) cp++; if (!strncasecmp(cp, "table", 5)) { cp += 5; Buf vb; buf_init(&vb); buf_append(&vb, "CREATE VIRTUAL TABLE"); buf_append(&vb, cp); t->sql = (char *)buf_take(&vb); } }
            }
            if (!t->sql) t->sql = s->src_sql ? sq_norm_obj_ddl(db, s->src_sql) : NULL;
            t->order = ++db->schema_seq; t->temp = s->create_temp; if (t->temp) db->temp_used = 1;
            t->vocab = 1; t->vocab_target = xstrdup(s->vocab_target); t->vocab_mode = xstrdup(s->vocab_mode);
            int is_row = !strcasecmp(s->vocab_mode, "row"), is_col = !strcasecmp(s->vocab_mode, "col");
            t->ncol = is_row ? 3 : 4;
            t->cols = (SqCol *)sq_calloc((size_t)t->ncol, sizeof(SqCol));
            if (is_row) { t->cols[0].name = xstrdup("term"); t->cols[0].type = xstrdup("TEXT"); t->cols[1].name = xstrdup("doc"); t->cols[1].type = xstrdup("INTEGER"); t->cols[2].name = xstrdup("cnt"); t->cols[2].type = xstrdup("INTEGER"); }
            else if (is_col) { t->cols[0].name = xstrdup("term"); t->cols[0].type = xstrdup("TEXT"); t->cols[1].name = xstrdup("col"); t->cols[1].type = xstrdup("TEXT"); t->cols[2].name = xstrdup("doc"); t->cols[2].type = xstrdup("INTEGER"); t->cols[3].name = xstrdup("cnt"); t->cols[3].type = xstrdup("INTEGER"); }
            else { t->cols[0].name = xstrdup("term"); t->cols[0].type = xstrdup("TEXT"); t->cols[1].name = xstrdup("doc"); t->cols[1].type = xstrdup("INTEGER"); t->cols[2].name = xstrdup("col"); t->cols[2].type = xstrdup("TEXT"); t->cols[3].name = xstrdup("offset"); t->cols[3].type = xstrdup("INTEGER"); }
            for (int i = 0; i < t->ncol; i++) sqval_null(&t->cols[i].def);
            if (!db->tx) sq_db_save(db);
            return 1;
        }
        SqTable *t = sq_add_table(db, s->table);
        t->sql = s->src_sql ? sq_norm_obj_ddl(db, s->src_sql) : NULL; t->order = ++db->schema_seq; t->temp = s->create_temp; if (t->temp) db->temp_used = 1;
        t->wr = s->create_without_rowid; t->strict = s->create_strict;
        if (s->create_fts) { t->fts = 1; t->fts_porter = s->fts_porter; t->fts_trigram = s->fts_trigram; t->fts_trigram_cs = s->fts_trigram_cs; t->fts_trigram_rd = s->fts_trigram_rd; t->fts_ascii = s->fts_ascii; t->fts_rd = s->fts_rd; t->fts_has_cats = s->fts_has_cats; t->fts_cat_mask = s->fts_cat_mask; memcpy(t->fts_tchars, s->fts_tchars, sizeof(t->fts_tchars)); memcpy(t->fts_seps, s->fts_seps, sizeof(t->fts_seps)); t->n_fts_tchars = s->n_fts_tchars; t->n_fts_seps = s->n_fts_seps; t->fts_contentless = s->fts_contentless; t->fts_contentless_delete = s->fts_contentless_delete; t->fts_content = s->fts_content ? xstrdup(s->fts_content) : NULL; t->fts_content_rowid = s->fts_content_rowid ? xstrdup(s->fts_content_rowid) : NULL; for (int fi = 0; fi < s->ncols && fi < 63; fi++) if (s->cunidx && s->cunidx[fi]) t->fts_unidx |= (1ULL << fi); }
        t->ncol = s->ncols;
        t->cols = (SqCol *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqCol));
        for (int i = 0; i < t->ncol; i++) {
            t->cols[i].name = xstrdup(s->cnames[i]);
            t->cols[i].type = xstrdup(s->ctypes[i] ? s->ctypes[i] : "");
            t->cols[i].coll = (s->ccoll && s->ccoll[i]) ? xstrdup(s->ccoll[i]) : NULL;
            t->cols[i].pk = s->cpk[i]; t->cols[i].notnull = s->cnotnull[i]; t->cols[i].unique = s->cunique[i]; t->cols[i].autoincrement = s->cautoin ? s->cautoin[i] : 0;
            t->cols[i].pk_desc = s->cpk_desc ? s->cpk_desc[i] : 0;
            t->cols[i].has_default = 0; sqval_null(&t->cols[i].def);
            if (s->cgen_expr && s->cgen_expr[i]) { t->cols[i].generated = 1; t->cols[i].gen_stored = s->cgen_stored ? s->cgen_stored[i] : 0; t->cols[i].gen_expr = xstrdup(s->cgen_expr[i]); }
            if (s->cdef_exprs && s->cdef_exprs[i]) {
                SqEval dctx; memset(&dctx, 0, sizeof(dctx)); dctx.vm = vm; dctx.db = db;
                SqVal dv; sqval_null(&dv);
                if (!sq_eval(&dctx, s->cdef_exprs[i], &dv)) { sqval_free(&dv); return 0; }
                t->cols[i].has_default = 1; sqval_free(&t->cols[i].def); t->cols[i].def = dv;
            }
        }
        {
            int ng = 0;
            for (int i = 0; i < t->ncol; i++) if (t->cols[i].generated) ng++;
            for (int i = 0; i < t->ncol; i++) if (t->cols[i].generated) {
                if (t->cols[i].pk) { sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, "generated columns cannot be part of the PRIMARY KEY"); return 0; }
                if (t->cols[i].unique) { sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, "cannot use UNIQUE on a generated column"); return 0; }
                if (t->cols[i].has_default) { sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, "cannot use DEFAULT on a generated column"); return 0; }
            }
            if (ng > 0 && ng == t->ncol) { sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, "must have at least one non-generated column"); return 0; }
            if (ng > 1 && sq_table_compile_generated(t)) {
                for (int i = 0; i < t->ncol; i++) {
                    if (!t->cols[i].generated) continue;
                    SqExpr *ge = (SqExpr *)t->cols[i].gen_ast;
                    for (int j = 0; j < t->ncol; j++) if (j != i && t->cols[j].generated && sq_check_expr_refs(ge, t->cols[j].name)) {
                        SqExpr *gj = (SqExpr *)t->cols[j].gen_ast;
                        if (sq_check_expr_refs(gj, t->cols[i].name)) {
                            char mb[260]; snprintf(mb, sizeof(mb), "generated column loop on \"%s\"", t->cols[j].name);
                            sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, mb); return 0;
                        }
                    }
                }
            }
        }
        if (s->ncchecks > 0) {
            t->checks = (SqCheck *)sq_calloc((size_t)s->ncchecks, sizeof(SqCheck));
            t->nchecks = s->ncchecks; t->checkcap = s->ncchecks;
            for (int ci = 0; ci < s->ncchecks; ci++) {
                t->checks[ci].name = s->ccheck_names[ci] ? xstrdup(s->ccheck_names[ci]) : NULL;
                t->checks[ci].expr = xstrdup(s->ccheck_exprs[ci] ? s->ccheck_exprs[ci] : "");
                t->checks[ci].col = s->ccheck_cols[ci];
            }
        }
        if (s->nfks > 0) sq_table_copy_fks(t, s);
        if (t->nchecks > 0) {
            SqVal *nulls = (SqVal *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqVal));
            const char *cl = NULL;
            int cr = sq_check_table_row(vm, db, t, nulls, &cl);
            for (int k = 0; k < t->ncol; k++) sqval_free(&nulls[k]);
            free(nulls);
            if (cr < 0) { sq_db_remove_table_ptr(db, t); return 0; }
        }
        if (s->npcons > 0) {
            int npk = 0;
            for (int pi = 0; pi < s->npcons; pi++) if (s->pcons[pi].is_pk) npk++;
            if (npk > 1) { char m[220]; snprintf(m, sizeof(m), "table \"%s\" has more than one primary key", s->table); sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, m); return 0; }
            t->cons = (SqTableCons *)sq_calloc((size_t)s->npcons, sizeof(SqTableCons));
            t->ncons = 0; t->concap = s->npcons;
            for (int pi = 0; pi < s->npcons; pi++) {
                SqConsDef *cd = &s->pcons[pi];
                int nc = cd->ncols;
                int *idxs = (int *)xmalloc(sizeof(int) * (size_t)(nc ? nc : 1));
                int ok = 1;
                for (int k = 0; k < nc; k++) {
                    int ci = -1;
                    for (int j = 0; j < s->ncols; j++) if (!strcasecmp(s->cnames[j], cd->names[k])) { ci = j; break; }
                    if (ci < 0) {
                        char m[220]; snprintf(m, sizeof(m), "no such column: %s", cd->names[k]);
                        sq_throw_sql(vm, m); ok = 0; break;
                    }
                    idxs[k] = ci;
                }
                if (!ok) {
                    free(idxs);
                    for (int q = 0; q < t->ncons; q++) free(t->cons[q].cols);
                    t->ncons = 0;
                    sq_db_remove_table_ptr(db, t);
                    return 0;
                }
                t->cons[t->ncons].is_pk = cd->is_pk; t->cons[t->ncons].ncols = nc; t->cons[t->ncons].cols = idxs;
                if (cd->is_pk) for (int k = 0; k < nc; k++) {
                    t->cols[idxs[k]].pk = 1;
                    if (cd->descs && cd->descs[k]) t->cols[idxs[k]].pk_desc = 1;
                    if (t->wr) t->cols[idxs[k]].notnull = 1;
                }
                t->ncons++;
            }
        }
        if (t->wr) {
            int haspk = 0;
            for (int q = 0; q < t->ncons; q++) if (t->cons[q].is_pk) haspk = 1;
            if (!haspk) {
                char m[220]; snprintf(m, sizeof(m), "PRIMARY KEY missing on table %s", s->table);
                sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, m); return 0;
            }
            for (int ci = 0; ci < t->ncol; ci++) if (t->cols[ci].autoincrement) {
                sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, "AUTOINCREMENT not allowed on WITHOUT ROWID tables"); return 0;
            }
        }
        if (t->strict) {
            for (int ci = 0; ci < t->ncol; ci++) {
                const char *ty = t->cols[ci].type ? t->cols[ci].type : "";
                if (!sq_strict_type_ok(ty)) {
                    char m[240]; snprintf(m, sizeof(m), "unknown datatype for %s.%s: \"%s\"", s->table, t->cols[ci].name ? t->cols[ci].name : "", ty);
                    sq_db_remove_table_ptr(db, t); sq_throw_sql(vm, m); return 0;
                }
            }
        }
        if (sq_table_is_autoinc(t) && !t->temp) sq_ensure_sequence(db);
        sq_schema_version_bump(db, t->name, t->temp);
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_DROP_TABLE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (!strcasecmp(s->table, "sqlite_sequence")) { sq_throw_sql(vm, "table sqlite_sequence may not be dropped"); return 0; }
        SqTable *dt = sq_find_table(db, s->table);
        if (!dt) {
            if (sq_find_view(db, s->table)) {
                char m[220]; snprintf(m, sizeof(m), "use DROP VIEW to delete view %s", s->table); sq_throw_sql(vm, m); return 0;
            }
            if (s->if_exists) { return 1; }
            char m[220]; snprintf(m, sizeof(m), "no such table: %s", s->table); sq_throw_sql(vm, m); return 0;
        }
        sq_remove_indexes_for_table(db, dt->name, dt->temp);
        sq_remove_triggers_for_table(db, dt->name, dt->temp);
        if (!dt->temp && !strchr(dt->name, '.')) sq_sequence_remove(db, dt->name);
        sq_schema_version_bump(db, dt->name, dt->temp);
        sq_db_remove_table_ptr(db, dt);
        if (!db->tx) sq_db_save(db);
        return 1;
    }
    if (s->kind == ST_ALTER_TABLE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        SqTable *t = sq_find_table(db, s->table);
        if (!t) { char m[220]; snprintf(m, sizeof(m), "no such table: %s", s->table); sq_throw_sql(vm, m); return 0; }
        if (s->alter_action == 1) {
            if (!s->alias) { sq_throw_sql(vm, "syntax error"); return 0; }
            if (sq_rename_name_conflict(db, t, s->alias)) { char m[240]; snprintf(m, sizeof(m), "there is already another table or index with this name: %s", s->alias); sq_throw_sql(vm, m); return 0; }
            const char *oldlocal = sq_name_local(t->name);
            char aliasq[320]; snprintf(aliasq, sizeof(aliasq), "\"%s\"", s->alias);
            char oldfull[256]; snprintf(oldfull, sizeof(oldfull), "%s", t->name);
            char newfull[256]; {
                const char *od = strchr(t->name, '.');
                if (od) { size_t opl = (size_t)(od - t->name); if (opl > sizeof(newfull) - strlen(s->alias) - 2) opl = sizeof(newfull) - strlen(s->alias) - 2; memcpy(newfull, t->name, opl); newfull[opl] = '.'; snprintf(newfull + opl + 1, sizeof(newfull) - opl - 1, "%s", s->alias); }
                else snprintf(newfull, sizeof(newfull), "%s", s->alias);
            }
            for (int ti = 0; ti < db->ntriggers; ti++) {
                SqTrigger *tr = &db->triggers[ti];
                if (!tr->table || !sq_obj_local_eq(tr->table, oldlocal) || !sq_table_in_schema(t, tr->name, tr->temp)) continue;
                sq_reset_local_name(&tr->table, tr->table, s->alias);
                if (tr->sql) { char *ns = sq_rewrite_ddl_ident(tr->sql, oldlocal, aliasq); sq_trigger_reparse_sql(tr, ns); }
            }
            for (int vi = 0; vi < db->nviews; vi++) {
                SqView *vw = &db->views[vi];
                if (!vw->sql || !sq_table_in_schema(t, vw->name, vw->temp)) continue;
                char *ns = sq_rewrite_ddl_ident(vw->sql, oldlocal, aliasq);
                if (!strcmp(ns, vw->sql)) free(ns); else sq_view_reparse_sql(vw, ns);
            }
            for (int ii = 0; ii < db->nindexes; ii++) {
                SqIndex *ix = &db->indexes[ii];
                if (!ix->table || !sq_obj_local_eq(ix->table, oldlocal) || !sq_table_in_schema(t, ix->name, ix->temp)) continue;
                sq_reset_local_name(&ix->table, ix->table, s->alias);
                if (ix->sql) { char *ns = sq_rewrite_ddl_ident(ix->sql, oldlocal, aliasq); free(ix->sql); ix->sql = ns; }
                if (ix->partial_expr) sq_expr_rename_table(ix->partial_expr, oldlocal, s->alias);
                if (ix->exprs) for (int kk = 0; kk < ix->ncols; kk++) if (ix->exprs[kk]) sq_expr_rename_table(ix->exprs[kk], oldlocal, s->alias);
            }
            if (t->sql) { char *nsql = sq_rewrite_ddl_ident(t->sql, oldlocal, aliasq); free(t->sql); t->sql = nsql; }
            for (int ti = 0; ti < db->ntables; ti++) {
                SqTable *ct = db->tables[ti]; if (!ct || !sq_table_in_schema(t, ct->name, ct->temp)) continue;
                for (int fi = 0; fi < ct->nfks; fi++) if (ct->fks[fi].ref_table && sq_obj_local_eq(ct->fks[fi].ref_table, oldlocal)) sq_reset_local_name(&ct->fks[fi].ref_table, ct->fks[fi].ref_table, s->alias);
            }
            (void)oldfull;
            sq_reset_local_name(&t->name, oldfull, s->alias);
        } else if (s->alter_action == 3) {
            int ci = s->alter_col ? sq_table_col(t, s->alter_col) : -1;
            if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "no such column: \"%s\"", s->alter_col ? s->alter_col : ""); sq_throw_sql(vm, m); return 0; }
            if (!s->alias) { sq_throw_sql(vm, "syntax error"); return 0; }
            if (sq_table_col(t, s->alias) >= 0) { char m[220]; snprintf(m, sizeof(m), "duplicate column name: %s", s->alias); sq_throw_sql(vm, m); return 0; }
            if (t->sql) { char *nsql = sq_rewrite_ddl_ident(t->sql, t->cols[ci].name, s->alias); free(t->sql); t->sql = nsql; }
            for (int ii = 0; ii < db->nindexes; ii++) {
                SqIndex *ix = &db->indexes[ii];
                if (!ix->table || !sq_obj_local_eq(ix->table, t->name) || !sq_table_in_schema(t, ix->name, ix->temp)) continue;
                for (int k = 0; k < ix->ncols; k++) if (ix->cols[k] && !strcasecmp(ix->cols[k], t->cols[ci].name)) { free(ix->cols[k]); ix->cols[k] = xstrdup(s->alias); }
                if (ix->sql) { char *nsql = sq_rewrite_ddl_ident(ix->sql, t->cols[ci].name, s->alias); free(ix->sql); ix->sql = nsql; }
                if (ix->partial_expr) sq_expr_rename_col(ix->partial_expr, sq_name_local(t->name), t->cols[ci].name, s->alias);
                if (ix->exprs) for (int k = 0; k < ix->ncols; k++) if (ix->exprs[k]) sq_expr_rename_col(ix->exprs[k], sq_name_local(t->name), t->cols[ci].name, s->alias);
            }
            for (int vi = 0; vi < db->nviews; vi++) if (db->views[vi].sql && sq_table_in_schema(t, db->views[vi].name, db->views[vi].temp)) { char *ns = sq_rewrite_ddl_ident(db->views[vi].sql, t->cols[ci].name, s->alias); if (!strcmp(ns, db->views[vi].sql)) free(ns); else sq_view_reparse_sql(&db->views[vi], ns); }
            for (int ti = 0; ti < db->ntriggers; ti++) if (db->triggers[ti].sql && sq_table_in_schema(t, db->triggers[ti].name, db->triggers[ti].temp)) { char *ns = sq_rewrite_ddl_ident(db->triggers[ti].sql, t->cols[ci].name, s->alias); if (!strcmp(ns, db->triggers[ti].sql)) free(ns); else sq_trigger_reparse_sql(&db->triggers[ti], ns); }
            for (int qi = 0; qi < t->nchecks; qi++) {
                if (t->checks[qi].expr) {
                    char *ne = sq_rewrite_ddl_ident(t->checks[qi].expr, t->cols[ci].name, s->alias);
                    free(t->checks[qi].expr); t->checks[qi].expr = ne;
                }
                sq_check_ast_release(t->checks[qi].ast); t->checks[qi].ast = NULL;
            }
            for (int qi = 0; qi < t->ncol; qi++) if (t->cols[qi].gen_expr) {
                char *ne = sq_rewrite_ddl_ident(t->cols[qi].gen_expr, t->cols[ci].name, s->alias);
                free(t->cols[qi].gen_expr); t->cols[qi].gen_expr = ne;
                sq_check_ast_release(t->cols[qi].gen_ast); t->cols[qi].gen_ast = NULL;
            }
            for (int ti = 0; ti < db->ntables; ti++) {
                SqTable *ct = db->tables[ti]; if (!ct || !sq_table_in_schema(t, ct->name, ct->temp)) continue;
                for (int fi = 0; fi < ct->nfks; fi++) {
                    SqFK *fk = &ct->fks[fi];
                    if (!fk->ref_table || !sq_obj_local_eq(fk->ref_table, t->name)) continue;
                    for (int k = 0; k < fk->nto; k++) if (fk->to[k] && !strcasecmp(fk->to[k], t->cols[ci].name)) { free(fk->to[k]); fk->to[k] = xstrdup(s->alias); }
                }
            }
            free(t->cols[ci].name); t->cols[ci].name = xstrdup(s->alias);
        } else if (s->alter_action == 2) {
            if (!s->alter_col) { sq_throw_sql(vm, "syntax error"); return 0; }
            if (s->alter_unique) { sq_throw_sql(vm, "Cannot add a UNIQUE column"); return 0; }
            if (s->alter_gen_expr) {
                if (s->alter_gen_stored) { sq_throw_sql(vm, "cannot add a STORED column"); return 0; }
                if (s->alter_notnull) { /* allowed by SQLite */ }
                if (s->alter_def) { sq_throw_sql(vm, "cannot use DEFAULT on a generated column"); return 0; }
            }
            if (sq_table_col(t, s->alter_col) >= 0) { char m[220]; snprintf(m, sizeof(m), "duplicate column name: %s", s->alter_col); sq_throw_sql(vm, m); return 0; }
            if (s->alter_notnull && !s->alter_def && t->nrow > 0) { sq_throw_sql(vm, "Cannot add a NOT NULL column with default value NULL"); return 0; }
            SqVal dv; sqval_null(&dv); int has_def = 0;
            if (s->alter_def) {
                SqEval dctx; memset(&dctx, 0, sizeof(dctx)); dctx.vm = vm; dctx.db = db;
                if (!sq_eval(&dctx, s->alter_def, &dv)) { sqval_free(&dv); return 0; }
                has_def = 1;
            }
            int oc = t->ncol, nc = oc + 1;
            t->cols = (SqCol *)xrealloc(t->cols, sizeof(SqCol) * (size_t)nc);
            memset(&t->cols[oc], 0, sizeof(SqCol));
            t->cols[oc].name = xstrdup(s->alter_col);
            t->cols[oc].type = xstrdup(s->alter_type ? s->alter_type : "");
            t->cols[oc].coll = s->alter_coll ? xstrdup(s->alter_coll) : NULL;
            t->cols[oc].notnull = s->alter_notnull; t->cols[oc].unique = s->alter_unique;
            t->cols[oc].has_default = has_def; sqval_null(&t->cols[oc].def);
            if (has_def) sqval_copy(&t->cols[oc].def, &dv);
            if (s->alter_gen_expr) { t->cols[oc].generated = 1; t->cols[oc].gen_stored = 0; t->cols[oc].gen_expr = xstrdup(s->alter_gen_expr); }
            if (s->alter_gen_expr && !sq_table_compile_generated(t)) { sq_throw_sql(vm, "malformed generated column expression"); free(t->cols[oc].name); free(t->cols[oc].type); free(t->cols[oc].coll); free(t->cols[oc].gen_expr); sqval_free(&t->cols[oc].def); memset(&t->cols[oc], 0, sizeof(SqCol)); return 0; }
            for (int ri = 0; ri < t->nrow; ri++) {
                SqRow *row = t->rows[ri];
                if (!row) continue;
                SqVal *nv = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)nc);
                for (int c = 0; c < oc; c++) { memset(&nv[c], 0, sizeof(SqVal)); sqval_copy(&nv[c], &row->vals[c]); }
                memset(&nv[oc], 0, sizeof(SqVal)); sqval_null(&nv[oc]);
                if (has_def) sqval_copy(&nv[oc], &dv);
                for (int c = 0; c < oc; c++) sqval_free(&row->vals[c]);
                free(row->vals); row->vals = nv;
            }
            sqval_free(&dv);
            t->ncol = nc;
            if (s->alter_gen_expr) {
                for (int ri = 0; ri < t->nrow; ri++) if (t->rows[ri]) {
                    if (!sq_gen_compute_row(vm, db, t, t->rows[ri]->vals)) {
                        for (int rj = 0; rj < t->nrow; rj++) { SqRow *rr = t->rows[rj]; if (!rr) continue; sqval_free(&rr->vals[oc]); rr->vals = (SqVal *)xrealloc(rr->vals, sizeof(SqVal) * (size_t)(oc ? oc : 1)); }
                        free(t->cols[oc].name); free(t->cols[oc].type); free(t->cols[oc].coll); free(t->cols[oc].gen_expr); sq_check_ast_release(t->cols[oc].gen_ast); sqval_free(&t->cols[oc].def); memset(&t->cols[oc], 0, sizeof(SqCol));
                        t->ncol = oc; return 0;
                    }
                }
            }
            if (s->ncchecks > 0) {
                int before = t->nchecks;
                int cap2 = t->checkcap;
                if (before + s->ncchecks > cap2) { cap2 = cap2 ? cap2 * 2 : 4; while (cap2 < before + s->ncchecks) cap2 *= 2; t->checks = (SqCheck *)xrealloc(t->checks, sizeof(SqCheck) * (size_t)cap2); t->checkcap = cap2; }
                memset(&t->checks[before], 0, sizeof(SqCheck) * (size_t)s->ncchecks);
                for (int qi = 0; qi < s->ncchecks; qi++) {
                    t->checks[before + qi].name = s->ccheck_names[qi] ? xstrdup(s->ccheck_names[qi]) : NULL;
                    t->checks[before + qi].expr = xstrdup(s->ccheck_exprs[qi] ? s->ccheck_exprs[qi] : "");
                    t->checks[before + qi].col = oc;
                }
                t->nchecks = before + s->ncchecks;
                int aok = 1;
                for (int ri = 0; ri < t->nrow && aok; ri++) {
                    const char *cl = NULL;
                    int cr = sq_check_table_row(vm, db, t, t->rows[ri]->vals, &cl);
                    if (cr == 0) { sq_throw_sql(vm, "CHECK constraint failed"); aok = 0; }
                    else if (cr < 0) aok = 0;
                }
                if (!aok) {
                    for (int qi = before; qi < t->nchecks; qi++) { free(t->checks[qi].name); free(t->checks[qi].expr); sq_check_ast_release(t->checks[qi].ast); }
                    memset(&t->checks[before], 0, sizeof(SqCheck) * (size_t)(t->nchecks - before));
                    t->nchecks = before;
                    for (int ri = 0; ri < t->nrow; ri++) { SqRow *rr = t->rows[ri]; if (!rr) continue; sqval_free(&rr->vals[oc]); rr->vals = (SqVal *)xrealloc(rr->vals, sizeof(SqVal) * (size_t)(oc ? oc : 1)); }
                    free(t->cols[oc].name); free(t->cols[oc].type); free(t->cols[oc].coll); free(t->cols[oc].gen_expr); sq_check_ast_release(t->cols[oc].gen_ast); sqval_free(&t->cols[oc].def); memset(&t->cols[oc], 0, sizeof(SqCol));
                    t->ncol = oc;
                    return 0;
                }
            }
            if (t->sql) {
                char *cd = sq_alter_extract_coldef(s->src_sql);
                if (!cd) {
                    Buf db; buf_init(&db); buf_append(&db, s->alter_col); buf_putc(&db, ' ');
                    buf_append(&db, s->alter_type ? s->alter_type : "");
                    if (s->alter_notnull) buf_append(&db, " NOT NULL");
                    cd = (char *)buf_take(&db);
                }
                char *ns = sq_ddl_add_column(t->sql, cd ? cd : s->alter_col);
                free(t->sql); t->sql = ns; free(cd);
            }
        } else if (s->alter_action == 4) {
            int ci = s->alter_col ? sq_table_col(t, s->alter_col) : -1;
            if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "no such column: \"%s\"", s->alter_col ? s->alter_col : ""); sq_throw_sql(vm, m); return 0; }
            if (t->ncol <= 1) { char m[240]; snprintf(m, sizeof(m), "cannot drop column \"%s\": no other columns exist", s->alter_col ? s->alter_col : ""); sq_throw_sql(vm, m); return 0; }
            if (!sq_table_compile_checks(t)) { sq_throw_sql(vm, "malformed database schema (CHECK expression)"); return 0; }
            if (sq_table_compile_generated(t)) for (int qi = 0; qi < t->ncol; qi++) if (qi != ci && t->cols[qi].generated && sq_check_expr_refs((SqExpr *)t->cols[qi].gen_ast, s->alter_col)) {
                char m[320]; snprintf(m, sizeof(m), "error in table %s after drop column: no such column: %s", t->name, s->alter_col ? s->alter_col : "");
                sq_throw_sql(vm, m); return 0;
            }
            int chout = 0;
            for (int qi = 0; qi < t->nchecks; qi++) {
                if (t->checks[qi].col == ci) {
                    free(t->checks[qi].name); free(t->checks[qi].expr);
                    sq_check_ast_release(t->checks[qi].ast);
                    continue;
                }
                if (chout != qi) t->checks[chout] = t->checks[qi];
                chout++;
            }
            t->nchecks = chout;
            for (int qi = 0; qi < t->nchecks; qi++) {
                if (sq_check_expr_refs((SqExpr *)t->checks[qi].ast, s->alter_col)) {
                    char m[320]; snprintf(m, sizeof(m), "error in table %s after drop column: no such column: %s", t->name, s->alter_col ? s->alter_col : "");
                    sq_throw_sql(vm, m); return 0;
                }
            }
            for (int q = 0; q < t->ncons; q++) {
                int hit = 0;
                for (int k = 0; k < t->cons[q].ncols; k++) if (t->cons[q].cols[k] == ci) { hit = 1; break; }
                if (hit) {
                    char m[260];
                    if (t->cons[q].is_pk) snprintf(m, sizeof(m), "cannot drop PRIMARY KEY column: \"%s\"", s->alter_col);
                    else snprintf(m, sizeof(m), "cannot drop UNIQUE column: \"%s\"", s->alter_col);
                    sq_throw_sql(vm, m); return 0;
                }
            }
            for (int ii = 0; ii < db->nindexes; ii++) {
                SqIndex *ix = &db->indexes[ii];
                if (!ix->table || !sq_obj_local_eq(ix->table, t->name) || !sq_table_in_schema(t, ix->name, ix->temp)) continue;
                for (int k = 0; k < ix->ncols; k++) if (ix->cols[k] && !strcasecmp(ix->cols[k], s->alter_col)) {
                    char m[300]; snprintf(m, sizeof(m), "error in index %s after drop column: no such column: %s", ix->name ? ix->name : "", s->alter_col);
                    sq_throw_sql(vm, m); return 0;
                }
                SqExpr *rcol = ix->partial_expr ? sq_expr_find_col_ref(ix->partial_expr, t->name, s->alter_col) : NULL;
                if (!rcol && ix->exprs) for (int k = 0; k < ix->ncols && !rcol; k++) if (ix->exprs[k]) rcol = sq_expr_find_col_ref(ix->exprs[k], t->name, s->alter_col);
                if (rcol) {
                    char m[300]; Buf cb; buf_init(&cb);
                    if (rcol->table) { buf_append(&cb, rcol->table); buf_putc(&cb, '.'); }
                    buf_append(&cb, rcol->name ? rcol->name : s->alter_col);
                    char *cn = (char *)buf_take(&cb);
                    snprintf(m, sizeof(m), "error in index %s after drop column: no such column: %s", ix->name ? ix->name : "", cn ? cn : s->alter_col);
                    free(cn); sq_throw_sql(vm, m); return 0;
                }
            }
            int oc = t->ncol, nc = oc - 1;
            for (int ri = 0; ri < t->nrow; ri++) {
                SqRow *row = t->rows[ri];
                if (!row) continue;
                SqVal *nv = nc > 0 ? (SqVal *)xmalloc(sizeof(SqVal) * (size_t)nc) : NULL;
                int k = 0;
                for (int c = 0; c < oc; c++) {
                    if (c == ci) { sqval_free(&row->vals[c]); continue; }
                    if (k < nc) { memset(&nv[k], 0, sizeof(SqVal)); sqval_copy(&nv[k], &row->vals[c]); }
                    k++;
                }
                for (int c = 0; c < oc; c++) sqval_free(&row->vals[c]);
                free(row->vals); row->vals = nv;
            }
            if (t->ncons == 0 && (t->cols[ci].pk || t->cols[ci].unique)) {
                char m[260];
                if (t->cols[ci].pk) snprintf(m, sizeof(m), "cannot drop PRIMARY KEY column: \"%s\"", s->alter_col);
                else snprintf(m, sizeof(m), "cannot drop UNIQUE column: \"%s\"", s->alter_col);
                sq_throw_sql(vm, m); return 0;
            }
            free(t->cols[ci].name); free(t->cols[ci].type); free(t->cols[ci].coll); free(t->cols[ci].gen_expr); sq_check_ast_release(t->cols[ci].gen_ast); sqval_free(&t->cols[ci].def);
            for (int c = ci; c < oc - 1; c++) t->cols[c] = t->cols[c + 1];
            for (int q = 0; q < t->ncons; q++) for (int k = 0; k < t->cons[q].ncols; k++) if (t->cons[q].cols[k] > ci) t->cons[q].cols[k]--;
            t->ncol = nc;
            if (t->sql && s->alter_col) { char *ns = sq_ddl_drop_column(t->sql, s->alter_col); free(t->sql); t->sql = ns; }
        } else { sq_throw_sql(vm, "syntax error"); return 0; }
        sq_schema_version_bump(db, t->name, t->temp);
        if (!db->tx) sq_db_save(db);
        return sq_bind_finish(vm, bind);
    }
    if (s->kind == ST_INSERT) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (sq_is_master_name(s->table)) { char m[240]; snprintf(m, sizeof(m), "table %s may not be modified", s->table); sq_throw_sql(vm, m); return 0; }
        SqTable *t = NULL; SqView *relv = NULL;
        sq_resolve_relation(db, s->table, &t, &relv);
        if (!t) { if (relv) return sq_exec_view_dml(vm, db, s, bind, res, changes_out, lastid_out); return sq_dml_table_missing(vm, db, s->table); }
        if (t->vocab) { char vm2[240]; snprintf(vm2, sizeof(vm2), "table %s may not be modified", t->name); sq_throw_sql(vm, vm2); return 0; }
        if (t->fts && s->nic > 0 && s->icols && s->icols[0] && !strcasecmp(s->icols[0], t->name)) {
            if (s->nirows != 1 || s->irow_n[0] != s->nic) {
                char m[160]; int nv = s->nirows == 1 ? s->irow_n[0] : 0;
                snprintf(m, sizeof(m), "%d values for %d columns", nv, 1);
                sq_throw_sql(vm, m); return 0;
            }
            SqVal cmd; if (!sq_eval(&ctx, s->iexprs[0][0], &cmd)) return 0;
            char *cs = sqval_text_dup(&cmd); sqval_free(&cmd);
            if (!strcasecmp(cs, "delete-all")) {
                if (!t->fts_contentless && !(t->fts_content && t->fts_content[0])) {
                    free(cs); sq_throw_sql(vm, "'delete-all' may only be used with a contentless or external content fts5 table"); return 0;
                }
                for (int ri = 0; ri < t->nrow; ri++) if (t->rows[ri]) sq_row_free(t->rows[ri], t->ncol);
                t->nrow = 0;
                free(cs); db->last_changes = 1; db->total_changes += 1; db->last_insert_rowid = 0;
                if (!db->tx) sq_db_save(db);
                return sq_bind_finish(vm, bind);
            } else if (!strcasecmp(cs, "delete")) {
                if (t->fts_contentless && t->fts_contentless_delete) { free(cs); sq_throw_sql(vm, "'delete' may not be used with a contentless_delete=1 table"); return 0; }
                long long rid = 0;
                if (s->nic >= 2) { SqVal rv; if (!sq_eval(&ctx, s->iexprs[0][1], &rv)) { free(cs); return 0; } rid = sqval_i64(&rv); sqval_free(&rv); }
                long long ch = 0;
                for (int ri = 0; ri < t->nrow; ) {
                    if (t->rows[ri] && sq_row_rowid(t, t->rows[ri]) == rid) { sq_row_free(t->rows[ri], t->ncol); for (int k = ri + 1; k < t->nrow; k++) t->rows[k - 1] = t->rows[k]; t->nrow--; ch++; }
                    else ri++;
                }
                free(cs); db->last_changes = ch; db->total_changes += ch;
                if (!db->tx) sq_db_save(db);
                return sq_bind_finish(vm, bind);
            } else if (!strcasecmp(cs, "rebuild")) {
                if (t->fts_contentless) { free(cs); sq_throw_sql(vm, "'rebuild' may not be used with a contentless fts5 table"); return 0; }
                free(cs);
                if (t->fts_content && t->fts_content[0]) {
                    if (!sq_fts_rebuild_ext(vm, db, t)) return 0;
                    db->last_changes = 1; db->total_changes += 1;
                    if (!db->tx) sq_db_save(db);
                    return sq_bind_finish(vm, bind);
                }
                db->last_changes = 0; return sq_bind_finish(vm, bind);
            } else if (!strcasecmp(cs, "optimize") || !strcasecmp(cs, "integrity-check") || !strcasecmp(cs, "merge")) {
                free(cs); db->last_changes = 0; return sq_bind_finish(vm, bind);
            }
            free(cs); sq_throw_sql(vm, "SQL logic error"); return 0;
        }
        if (!sq_validate_table_triggers(vm, db, t, 1)) return 0;
        for (int ui = 0; ui < s->nupsert_set; ui++) {
            int uc = sq_table_col(t, s->upsert_set_cols[ui]);
            if (uc >= 0 && uc < t->ncol && t->cols[uc].generated) { char m[240]; snprintf(m, sizeof(m), "cannot UPDATE generated column \"%s\"", t->cols[uc].name); sq_throw_sql(vm, m); return 0; }
        }
        SqIndex *upsert_tix = NULL;
        int upsert_rowid_t = 0;
        if (s->has_upsert && s->nupsert_cols > 0) {
            if (s->nupsert_cols == 1 && s->upsert_cols && s->upsert_cols[0] && !(s->upsert_exprs && s->upsert_exprs[0])) {
                const char *uc0 = s->upsert_cols[0];
                int tc0 = sq_table_col(t, uc0);
                if ((tc0 < 0 && !t->wr && sq_is_rowid_name(uc0)) || (tc0 >= 0 && tc0 == sq_rowid_alias_col(t))) upsert_rowid_t = 1;
            }
            for (int ui = 0; ui < s->nupsert_cols; ui++) {
                const char *uc = s->upsert_cols ? s->upsert_cols[ui] : NULL;
                if (!uc) continue;
                int tc = sq_table_col(t, uc);
                if (tc < 0 && (t->wr || !sq_is_rowid_name(uc))) { char m[220]; snprintf(m, sizeof(m), "no such column: %s", uc); sq_throw_sql(vm, m); return 0; }
            }
            if (!sq_upsert_target_find(db, t, s, &upsert_tix)) {
                sq_throw_sql(vm, "ON CONFLICT clause does not match any PRIMARY KEY or UNIQUE constraint"); return 0;
            }
        }
        int *target = NULL; int nt = 0;
        if (s->nic > 0) {
            target = (int *)xmalloc(sizeof(int) * (size_t)s->nic);
            for (int i = 0; i < s->nic; i++) {
                int ci = sq_table_col(t, s->icols[i]);
                if (ci < 0 && !t->wr && sq_is_rowid_name(s->icols[i])) {
                    int ac = sq_rowid_alias_col(t);
                    ci = ac >= 0 ? ac : t->ncol;
                }
                if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "table %s has no column named %s", t->name, s->icols[i]); free(target); sq_throw_sql(vm, m); return 0; }
                if (ci < t->ncol && t->cols[ci].generated) { char m[240]; snprintf(m, sizeof(m), "cannot INSERT into generated column \"%s\"", t->cols[ci].name); free(target); sq_throw_sql(vm, m); return 0; }
                target[i] = ci;
            }
            nt = s->nic;
        } else {
            nt = 0; for (int i = 0; i < t->ncol; i++) if (!t->cols[i].generated) nt++;
            target = (int *)xmalloc(sizeof(int) * (size_t)(nt ? nt : 1));
            int tk = 0; for (int i = 0; i < t->ncol; i++) if (!t->cols[i].generated) target[tk++] = i;
        }
        SqResult insel; memset(&insel, 0, sizeof(insel));
        int has_insel = s->insert_select ? 1 : 0;
        if (has_insel) {
            if (!sq_exec_stmt(vm, db, s->insert_select, bind, &insel, NULL, NULL)) { sq_result_free(&insel); free(target); return 0; }
            if (insel.ncol != nt) {
                char m[120]; snprintf(m, sizeof(m), "%d values for %d columns", insel.ncol, nt);
                sq_throw_sql(vm, m); sq_result_free(&insel); free(target); return 0;
            }
        }
        int total_rows = has_insel ? insel.nrow : (s->default_values ? 1 : s->nirows);
        long long changes = 0, lastid = db->last_insert_rowid;
        int pkcol = sq_int_pk_col(t);
        if (s->returning) sq_ret_init(t, s, res);
        for (int r = 0; r < total_rows; r++) {
            SqVal *vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
            memset(vals, 0, sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
            for (int ci = 0; ci < t->ncol; ci++) {
                if (t->cols[ci].has_default) sqval_copy(&vals[ci], &t->cols[ci].def);
                else sqval_null(&vals[ci]);
            }
            int ok = 1, has_explicit_rowid = 0; long long explicit_rowid = 0;
            if (has_insel) {
                for (int i = 0; i < nt && ok; i++) {
                    SqVal v; sqval_copy(&v, &insel.rows[r][i]);
                    int ci = target[i];
                    if (ci >= t->ncol) { if (v.t != SQ_NULL) { explicit_rowid = sqval_i64(&v); has_explicit_rowid = 1; } sqval_free(&v); continue; }
                    sqval_free(&vals[ci]); vals[ci] = v;
                }
            } else if (!s->default_values) {
                int nr = s->irow_n[r];
                if (nr != nt) {
                    char m[120]; snprintf(m, sizeof(m), "table %s has %d columns but %d values were supplied", t->name, nt, nr);
                    sq_throw_sql(vm, m); ok = 0;
                }
                for (int i = 0; i < nr && ok; i++) {
                    SqVal v; if (!sq_eval(&ctx, s->iexprs[r][i], &v)) { ok = 0; break; }
                    int ci = target[i];
                    if (ci >= t->ncol) { if (v.t != SQ_NULL) { explicit_rowid = sqval_i64(&v); has_explicit_rowid = 1; } sqval_free(&v); continue; }
                    sqval_free(&vals[ci]); vals[ci] = v;
                }
            }
            if (!ok) { for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; } }
            if (!sq_gen_compute_row(vm, db, t, vals)) { for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; } }
            long long rowid = 0; int rowid_is_auto = 0;
            if (has_explicit_rowid) {
                rowid = explicit_rowid;
                if (rowid > t->seq) t->seq = rowid;
            } else if (pkcol >= 0) {
                if (vals[pkcol].t == SQ_NULL) {
                    rowid_is_auto = 1;
                    if (sq_table_is_autoinc(t)) { rowid = t->seq + 1; t->seq = rowid; }
                    else {
                        long long mx = 0;
                        for (int ri = 0; ri < t->nrow; ri++) if (t->rows[ri] && t->rows[ri]->vals[pkcol].t == SQ_INT && t->rows[ri]->vals[pkcol].i > mx) mx = t->rows[ri]->vals[pkcol].i;
                        rowid = mx + 1; if (rowid > t->seq) t->seq = rowid;
                    }
                    sqval_free(&vals[pkcol]); sqval_int(&vals[pkcol], rowid);
                }
                else { rowid = sqval_i64(&vals[pkcol]); if (rowid > t->seq) t->seq = rowid; }
            } else if (sq_table_is_autoinc(t)) { rowid_is_auto = 1; rowid = ++t->seq; }
            else {
                rowid_is_auto = 1;
                long long mx = 0; int any = 0;
                for (int ri = 0; ri < t->nrow; ri++) if (t->rows[ri]) {
                    long long rid = sq_row_rowid(t, t->rows[ri]);
                    if (!any || rid > mx) { mx = rid; any = 1; }
                }
                rowid = any ? mx + 1 : 1;
                if (rowid > t->seq) t->seq = rowid;
            }
            for (int ci = 0; ci < t->ncol; ci++) sq_affinity(t->cols[ci].type, &vals[ci]);
            if (!sq_strict_check_row(vm, t, vals)) { for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; } }
            {
                int nnskip = 0;
                for (int ci = 0; ci < t->ncol; ci++) if (t->cols[ci].notnull && vals[ci].t == SQ_NULL) {
                    if (s->or_ignore) { nnskip = 1; break; }
                    if (s->or_replace && t->cols[ci].has_default) {
                        sqval_free(&vals[ci]); sqval_copy(&vals[ci], &t->cols[ci].def); sq_affinity(t->cols[ci].type, &vals[ci]);
                    }
                    if (vals[ci].t == SQ_NULL) {
                        if (s->or_ignore) { nnskip = 1; break; }
                        char m[220]; snprintf(m, sizeof(m), "NOT NULL constraint failed: %s.%s", t->name, t->cols[ci].name);
                        sq_throw_sql(vm, m); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                }
                if (nnskip) { for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue; }
            }
            if (t->nchecks > 0) {
                const char *cl = NULL;
                int cr = sq_check_table_row(vm, db, t, vals, &cl);
                if (cr == 0 && s->or_ignore) { for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue; }
                if (cr <= 0) {
                    if (cr == 0) { char m[400]; snprintf(m, sizeof(m), "CHECK constraint failed: %s", cl ? cl : ""); sq_throw_sql(vm, m); }
                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                }
            }
            if (t->nfks > 0 && db->foreign_keys && !sq_fk_check_row(vm, db, t, vals)) {
                for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
            }
            if (db->ntriggers > 0) {
                SqRow nctx; memset(&nctx, 0, sizeof(nctx)); nctx.vals = vals; nctx.rowid = rowid_is_auto ? -1 : rowid;
                if (rowid_is_auto && pkcol >= 0) { sqval_free(&vals[pkcol]); sqval_int(&vals[pkcol], -1); }
                db->trig_ignore = 0;
                int fok = sq_fire_triggers(vm, db, t, 1, 0, NULL, &nctx, NULL, 0);
                if (rowid_is_auto && pkcol >= 0) { sqval_free(&vals[pkcol]); sqval_int(&vals[pkcol], rowid); }
                if (!fok) {
                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                }
                if (db->trig_ignore) {
                    db->trig_ignore = 0;
                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue;
                }
            }
            int which = -1; int conflict = -1;
            if (!t->wr && sq_rowid_alias_col(t) < 0) {
                int rowid_conflict = -1;
                for (int r = 0; r < t->nrow; r++) if (t->rows[r] && sq_row_rowid(t, t->rows[r]) == rowid) { rowid_conflict = r; break; }
                if (rowid_conflict >= 0) {
                    if (s->or_ignore) { for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue; }
                    if (s->or_replace) sq_row_unlink(t, rowid_conflict);
                    else if (s->has_upsert && s->upsert_nothing && (s->nupsert_cols == 0 || upsert_rowid_t)) { for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue; }
                    else if (s->has_upsert && (s->nupsert_cols == 0 || upsert_rowid_t)) { conflict = rowid_conflict; which = -1; }
                    else {
                        int rac = sq_rowid_alias_col(t);
                        char m[220]; snprintf(m, sizeof(m), "UNIQUE constraint failed: %s.%s", t->name, rac >= 0 && rac < t->ncol ? t->cols[rac].name : "rowid"); sq_throw_sql(vm, m);
                        for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                }
            }
            if (s->has_upsert && s->nupsert_cols > 0 && upsert_tix) {
                SqRow ucl; memset(&ucl, 0, sizeof(ucl)); ucl.vals = vals; ucl.rowid = rowid;
                if (!sq_index_where_active(vm, db, t, upsert_tix, &ucl))
                    for (int r = 0; r < t->nrow; r++) if (t->rows[r] && sq_index_where_active(vm, db, t, upsert_tix, t->rows[r]) && sq_index_dup_row(vm, db, t, upsert_tix, &ucl, t->rows[r])) { conflict = r; which = (upsert_tix->exprs || !upsert_tix->cols || !upsert_tix->cols[0]) ? -1 : sq_table_col(t, upsert_tix->cols[0]); break; }
                if (conflict < 0) {
                    int w2 = -1; int rr = sq_row_conflict(t, -1, vals, &w2);
                    if (rr >= 0) {
                        char *cm = sq_conflict_error(t, vals, -1);
                        sq_throw_sql(vm, cm ? cm : "UNIQUE constraint failed"); free(cm);
                        for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                }
            } else if (s->has_upsert && s->nupsert_cols > 0 && !upsert_rowid_t) {
                int rconf = sq_row_conflict(t, -1, vals, &which);
                if (rconf >= 0) {
                    int allmatch = 1;
                    for (int ui = 0; ui < s->nupsert_cols; ui++) {
                        int tc = sq_table_col(t, s->upsert_cols[ui]);
                        if (tc < 0) { allmatch = 0; break; }
                        int isn = 0; int cmp = sqval_cmp(&vals[tc], &t->rows[rconf]->vals[tc], &isn);
                        if (isn || cmp != 0) { allmatch = 0; break; }
                    }
                    if (allmatch) conflict = rconf;
                    else {
                        char *cm = sq_conflict_error(t, vals, -1);
                        sq_throw_sql(vm, cm ? cm : "UNIQUE constraint failed"); free(cm);
                        for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                } else {
                    for (int r = 0; r < t->nrow && conflict < 0; r++) {
                        int allmatch = 1;
                        for (int ui = 0; ui < s->nupsert_cols; ui++) {
                            int tc = sq_table_col(t, s->upsert_cols[ui]);
                            if (tc < 0) { allmatch = 0; break; }
                            int isn = 0; int cmp = sqval_cmp(&vals[tc], &t->rows[r]->vals[tc], &isn);
                            if (isn || cmp != 0) { allmatch = 0; break; }
                        }
                        if (allmatch) { conflict = r; which = sq_table_col(t, s->upsert_cols[0]); }
                    }
                }
            } else if (s->has_upsert && s->nupsert_cols > 0 && upsert_rowid_t) {
                int rconf2 = -1;
                for (int r = 0; r < t->nrow; r++) if (t->rows[r] && sq_row_rowid(t, t->rows[r]) == rowid) { rconf2 = r; break; }
                if (rconf2 >= 0) { conflict = rconf2; which = -1; }
                else {
                    int w2 = -1; int rr = sq_row_conflict(t, -1, vals, &w2);
                    if (rr >= 0) {
                        char *cm = sq_conflict_error(t, vals, -1);
                        sq_throw_sql(vm, cm ? cm : "UNIQUE constraint failed"); free(cm);
                        for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                    conflict = -1;
                }
            } else conflict = sq_row_conflict(t, -1, vals, &which);
            if (conflict < 0 && db->nindexes > 0) {
                SqRow cr; memset(&cr, 0, sizeof(cr)); cr.vals = vals; cr.rowid = rowid;
                if (!sq_check_unique_indexes(vm, db, t, &cr, -1, &which)) {
                    char *um = sq_unique_index_error(vm, t, db, &cr, -1);
                    conflict = -2; /* handled below using unique error */
                    if (!s->or_ignore && !s->or_replace && !s->has_upsert) {
                        sq_throw_sql(vm, um ? um : "UNIQUE constraint failed");
                        free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                    if (s->or_replace) {
                        /* replace conflicting row(s) for unique index */
                        for (int ii = 0; ii < db->nindexes; ii++) {
                            SqIndex *ix = &db->indexes[ii];
                            if (!ix->unique || strcasecmp(ix->table, t->name)) continue;
                            if (!sq_index_where_active(vm, db, t, ix, &cr)) continue;
                            for (int r = 0; r < t->nrow; ) {
                                if (t->rows[r] && sq_index_where_active(vm, db, t, ix, t->rows[r]) && sq_index_dup_row(vm, db, t, ix, &cr, t->rows[r])) { sq_row_unlink(t, r); } else r++;
                            }
                        }
                        conflict = -1;
                    } else if (s->or_ignore) {
                        free(um);
                        for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]);
                        free(vals);
                        continue;
                    } else if (s->has_upsert && s->upsert_nothing) {
                        int target_hit = (s->nupsert_cols == 0);
                        if (upsert_tix) {
                            if (sq_index_where_active(vm, db, t, upsert_tix, &cr))
                                for (int r = 0; r < t->nrow; r++) if (t->rows[r] && sq_index_where_active(vm, db, t, upsert_tix, t->rows[r]) && sq_index_dup_row(vm, db, t, upsert_tix, &cr, t->rows[r])) { target_hit = 1; break; }
                        }
                        if (target_hit) {
                            free(um);
                            for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]);
                            free(vals);
                            continue;
                        }
                        sq_throw_sql(vm, um ? um : "UNIQUE constraint failed");
                        free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    } else if (s->has_upsert) {
                        int matched_ix = -1;
                        if (upsert_tix) {
                            for (int ii = 0; ii < db->nindexes; ii++) if (&db->indexes[ii] == upsert_tix) { matched_ix = ii; break; }
                        } else {
                            for (int ii = 0; ii < db->nindexes; ii++) {
                                SqIndex *ix = &db->indexes[ii];
                                if (!ix->unique || strcasecmp(ix->table, t->name)) continue;
                                if (ix->exprs || ix->ncols != s->nupsert_cols) continue;
                                int same = 1;
                                for (int c = 0; c < ix->ncols && same; c++) {
                                    int found = 0;
                                    if (!ix->cols || !ix->cols[c]) { same = 0; break; }
                                    for (int ui = 0; ui < s->nupsert_cols; ui++) if (s->upsert_cols[ui] && !strcasecmp(ix->cols[c], s->upsert_cols[ui])) { found = 1; break; }
                                    if (!found) same = 0;
                                }
                                if (same) { matched_ix = ii; break; }
                            }
                        }
                        if (matched_ix >= 0) {
                            SqIndex *ix = &db->indexes[matched_ix];
                            if (sq_index_where_active(vm, db, t, ix, &cr))
                                for (int r = 0; r < t->nrow; r++) if (t->rows[r] && sq_index_where_active(vm, db, t, ix, t->rows[r]) && sq_index_dup_row(vm, db, t, ix, &cr, t->rows[r])) { conflict = r; break; }
                            if (conflict >= 0) which = (ix->exprs || !ix->cols || !ix->cols[0]) ? -1 : sq_table_col(t, ix->cols[0]);
                        }
                        if (conflict < 0) {
                            sq_throw_sql(vm, um ? um : "UNIQUE constraint failed");
                            free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                        }
                    } else {
                        sq_throw_sql(vm, um ? um : "UNIQUE constraint failed");
                        free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                    }
                    free(um);
                }
            }
            if (conflict >= 0) {
                if (s->has_upsert) {
                    if (s->upsert_nothing) { for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); continue; }
                    SqRow *orow = t->rows[conflict];
                    ctx.table = t; ctx.alias = s->alias; ctx.row = orow; ctx.grows = NULL; ctx.ngrows = 0; ctx.excl_vals = vals; ctx.excl_ncol = t->ncol;
                    int do_upd = 1;
                    if (s->where) { SqVal w; if (!sq_eval(&ctx, s->where, &w)) { ctx.excl_vals = NULL; ctx.row = NULL; ctx.table = NULL; for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; } } do_upd = sqval_truth(&w); sqval_free(&w); }
                    if (do_upd) {
                        int nups = s->nupsert_set;
                        int *ucols = (int *)xmalloc(sizeof(int) * (size_t)(nups ? nups : 1));
                        SqVal *unvs = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(nups ? nups : 1));
                        memset(unvs, 0, sizeof(SqVal) * (size_t)(nups ? nups : 1));
                        int eval_ok = 1;
                        for (int ui = 0; ui < nups && eval_ok; ui++) {
                            int col = sq_table_col(t, s->upsert_set_cols[ui]);
                            if (col < 0) { char m[220]; snprintf(m, sizeof(m), "no such column: %s", s->upsert_set_cols[ui]); sq_throw_sql(vm, m); eval_ok = 0; break; }
                            if (col < t->ncol && t->cols[col].generated) { char m[240]; snprintf(m, sizeof(m), "cannot UPDATE generated column \"%s\"", t->cols[col].name); sq_throw_sql(vm, m); eval_ok = 0; break; }
                            ucols[ui] = col;
                            if (!sq_eval(&ctx, s->upsert_set_exprs[ui], &unvs[ui])) { eval_ok = 0; break; }
                        }
                        ctx.excl_vals = NULL; ctx.row = NULL; ctx.table = NULL;
                        if (!eval_ok) {
                            for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]);
                            free(unvs); free(ucols);
                            for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                        }
                        SqRow *oldcopy = NULL, *unew = NULL;
                        if (db->ntriggers > 0 || db->nindexes > 0) {
                            oldcopy = sq_row_new(t->ncol); unew = sq_row_new(t->ncol);
                            oldcopy->rowid = orow->rowid; unew->rowid = orow->rowid;
                            for (int k = 0; k < t->ncol; k++) { sqval_copy(&oldcopy->vals[k], &orow->vals[k]); sqval_copy(&unew->vals[k], &orow->vals[k]); }
                            for (int ui = 0; ui < nups; ui++) { int col = ucols[ui]; sqval_free(&unew->vals[col]); sqval_copy(&unew->vals[col], &unvs[ui]); sq_affinity(t->cols[col].type, &unew->vals[col]); }
                            if (!sq_gen_compute_row(vm, db, t, unew->vals)) {
                                sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol);
                                for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols);
                                for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                            }
                            if (db->ntriggers > 0) {
                                db->trig_ignore = 0;
                                if (!sq_fire_triggers(vm, db, t, 2, 0, oldcopy, unew, ucols, nups)) {
                                    sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol);
                                    for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols);
                                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                                }
                                if (db->trig_ignore) {
                                    db->trig_ignore = 0;
                                    sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol);
                                    for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols);
                                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); continue;
                                }
                            }
                            if (db->nindexes > 0) {
                                int oi = -1; int curconf = -1;
                                for (int k = 0; k < t->nrow; k++) if (t->rows[k] == orow) { curconf = k; break; }
                                oi = curconf;
                                char *um = sq_unique_index_error(vm, t, db, unew, oi);
                                if (um) {
                                    sq_throw_sql(vm, um); free(um);
                                    sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol);
                                    for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols);
                                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                                }
                            }
                        }
                        {
                            SqVal *sc = (SqVal *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqVal));
                            for (int k = 0; k < t->ncol; k++) sqval_copy(&sc[k], &orow->vals[k]);
                            for (int ui = 0; ui < nups; ui++) { int col = ucols[ui]; sqval_free(&sc[col]); sqval_copy(&sc[col], &unvs[ui]); sq_affinity(t->cols[col].type, &sc[col]); }
                            int vok = sq_gen_compute_row(vm, db, t, sc);
                            if (t->strict && !sq_strict_check_row(vm, t, sc)) vok = 0;
                            if (vok) for (int k = 0; k < t->ncol; k++) if (t->cols[k].notnull && sc[k].t == SQ_NULL) {
                                char m[220]; snprintf(m, sizeof(m), "NOT NULL constraint failed: %s.%s", t->name, t->cols[k].name);
                                sq_throw_sql(vm, m); vok = 0; break;
                            }
                            if (vok && t->nchecks > 0) {
                                const char *cl = NULL; int cr = sq_check_table_row(vm, db, t, sc, &cl);
                                if (cr == 0) { char m[400]; snprintf(m, sizeof(m), "CHECK constraint failed: %s", cl ? cl : ""); sq_throw_sql(vm, m); vok = 0; }
                                else if (cr < 0) vok = 0;
                            }
                            if (vok && t->nfks > 0 && db->foreign_keys) { if (!sq_fk_check_row(vm, db, t, sc)) vok = 0; }
                            for (int k = 0; k < t->ncol; k++) sqval_free(&sc[k]);
                            free(sc);
                            if (!vok) {
                                if (oldcopy) { sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol); }
                                for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols);
                                for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                            }
                        }
                        for (int ui = 0; ui < nups; ui++) { int col = ucols[ui]; sqval_free(&orow->vals[col]); sqval_copy(&orow->vals[col], &unvs[ui]); sq_affinity(t->cols[col].type, &orow->vals[col]); }
                        if (!sq_gen_compute_row(vm, db, t, orow->vals)) { if (oldcopy) { sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol); } for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]); free(unvs); free(ucols); for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); if (has_insel) sq_result_free(&insel); return 0; }
                        for (int ui = 0; ui < nups; ui++) sqval_free(&unvs[ui]);
                        free(unvs);
                        changes++; if (!t->wr) lastid = rowid;
                        if (s->returning) {
                            SqEval rctx = ctx; rctx.table = t; rctx.alias = s->alias; rctx.row = orow; rctx.grows = NULL; rctx.ngrows = 0; rctx.nsources = 0; rctx.excl_vals = NULL; rctx.prefer_target = 1;
                            if (!sq_ret_row(&rctx, t, s, res)) {
                                if (oldcopy) { sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol); }
                                free(ucols); if (has_insel) sq_result_free(&insel); free(target); return 0;
                            }
                        }
                        if (oldcopy) {
                            db->trig_ignore = 0;
                            if (!sq_fire_triggers(vm, db, t, 2, 1, oldcopy, unew, ucols, nups)) {
                                sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol); free(ucols);
                                for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                            }
                            if (db->trig_ignore) db->trig_ignore = 0;
                            sq_row_free(oldcopy, t->ncol); sq_row_free(unew, t->ncol);
                        }
                        free(ucols);
                        for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals);
                        continue;
                    }
                    ctx.excl_vals = NULL; ctx.row = NULL; ctx.table = NULL;
                    for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); continue;
                }
                if (s->or_ignore) { for (int ci = 0; ci < t->ncol; ci++) sqval_free(&vals[ci]); free(vals); continue; }
                if (s->or_replace) {
                    while (conflict >= 0) { sq_row_unlink(t, conflict); conflict = sq_row_conflict(t, -1, vals, &which); }
                } else {
                    char *cm = sq_conflict_error(t, vals, -1);
                    sq_throw_sql(vm, cm ? cm : "UNIQUE constraint failed"); free(cm);
                    for (int k = 0; k < t->ncol; k++) sqval_free(&vals[k]); free(vals); free(target); { if (has_insel) sq_result_free(&insel); return 0; }
                }
            }
            SqRow *row = (SqRow *)xmalloc(sizeof(SqRow)); row->rowid = rowid; row->jrowids = NULL; row->njrowids = 0; row->jrowid_mask = 0; row->vals = vals; sq_wr_insert_sorted(t, row);
            if (pkcol >= 0 && sq_table_is_autoinc(t) && !t->temp) sq_sequence_update(db, t, rowid);
            changes++; if (!t->wr) lastid = rowid;
            if (s->returning) {
                SqEval rctx = ctx; rctx.table = t; rctx.alias = s->alias; rctx.row = row; rctx.grows = NULL; rctx.ngrows = 0; rctx.nsources = 0; rctx.excl_vals = NULL; rctx.prefer_target = 1;
                if (!sq_ret_row(&rctx, t, s, res)) { if (has_insel) sq_result_free(&insel); free(target); return 0; }
            }
            if (db->ntriggers > 0) {
                SqRow nctx; memset(&nctx, 0, sizeof(nctx)); nctx.vals = row->vals; nctx.rowid = row->rowid;
                db->trig_ignore = 0;
                if (!sq_fire_triggers(vm, db, t, 1, 1, NULL, &nctx, NULL, 0)) {
                    int rpos = -1; for (int k = 0; k < t->nrow; k++) if (t->rows[k] == row) { rpos = k; break; }
                    if (rpos >= 0) { for (int k = rpos; k + 1 < t->nrow; k++) t->rows[k] = t->rows[k + 1]; t->nrow--; sq_row_free(row, t->ncol); }
                    changes--; free(target); if (has_insel) sq_result_free(&insel); return 0;
                }
                if (db->trig_ignore) db->trig_ignore = 0;
            }
        }
        sq_result_free(&insel);
        free(target);
        db->last_changes = changes; db->total_changes += changes; db->last_insert_rowid = lastid;
        if (changes_out) *changes_out = changes; if (lastid_out) *lastid_out = lastid;
        if (!db->tx) sq_db_save(db);
        return sq_bind_finish(vm, bind);
    }
    if (s->kind == ST_UPDATE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (sq_is_master_name(s->table)) { char m[240]; snprintf(m, sizeof(m), "table %s may not be modified", s->table); sq_throw_sql(vm, m); return 0; }
        SqTable *t = NULL; SqView *relv = NULL;
        sq_resolve_relation(db, s->table, &t, &relv);
        if (!t) { if (relv) return sq_exec_view_dml(vm, db, s, bind, res, changes_out, lastid_out); return sq_dml_table_missing(vm, db, s->table); }
        if (t->vocab) { char vm2[240]; snprintf(vm2, sizeof(vm2), "table %s may not be modified", t->name); sq_throw_sql(vm, vm2); return 0; }
        if (t->fts && t->fts_contentless && !t->fts_contentless_delete) { char vm2[240]; snprintf(vm2, sizeof(vm2), "cannot UPDATE contentless fts5 table: %s", t->name); sq_throw_sql(vm, vm2); return 0; }
        if (!sq_validate_table_triggers(vm, db, t, 2)) return 0;
        sq_fts_sort_rows(t);
        int *tcols = (int *)xmalloc(sizeof(int) * (size_t)(s->nset ? s->nset : 1));
        for (int i = 0; i < s->nset; i++) {
            int ci = sq_table_col(t, s->set_cols[i]);
            if (ci < 0 && !t->wr && sq_is_rowid_name(s->set_cols[i])) {
                int ac = sq_rowid_alias_col(t);
                ci = ac >= 0 ? ac : t->ncol + sq_rowid_alias_idx(s->set_cols[i]);
            }
            if (ci < 0) { char m[220]; snprintf(m, sizeof(m), "no such column: %s", s->set_cols[i]); free(tcols); sq_throw_sql(vm, m); return 0; }
            if (ci < t->ncol && t->cols[ci].generated) { char m[240]; snprintf(m, sizeof(m), "cannot UPDATE generated column \"%s\"", t->cols[ci].name); free(tcols); sq_throw_sql(vm, m); return 0; }
            tcols[i] = ci;
        }
        if (t->fts && t->fts_contentless && t->fts_contentless_delete) {
            int nsetvis = 0;
            for (int i = 0; i < s->nset; i++) {
                if (tcols[i] >= t->ncol) continue;
                int dup = 0; for (int j = 0; j < i; j++) if (tcols[j] == tcols[i]) dup = 1;
                if (!dup) nsetvis++;
            }
            if (nsetvis < t->ncol) { char m[280]; snprintf(m, sizeof(m), "cannot UPDATE a subset of columns on fts5 contentless-delete table: %s", t->name); free(tcols); sq_throw_sql(vm, m); return 0; }
        }
        ctx.table = t; ctx.alias = s->alias;
        if (s->returning) sq_ret_init(t, s, res);
        int nfrom = s->nfrom;
        SqTable *ft[16]; const char *fa[16]; int foff[16]; int srctotal = 0;
        SqTable *dft[16]; for (int di = 0; di < 16; di++) dft[di] = NULL;
        if (nfrom > 16) { free(tcols); sq_throw_sql(vm, "at most 16 tables in a join"); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } }
        for (int fi = 0; fi < nfrom; fi++) {
            if (s->from_idx_hints && s->from_idx_hints[fi] && !sq_check_index_hint(vm, db, s->from_idx_hints[fi], s->from_tables[fi])) {
                for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                free(tcols); return 0;
            }
            if (s->from_queries && s->from_queries[fi]) {
                SqResult qr; memset(&qr, 0, sizeof(qr)); long long qch = 0, qlast = 0;
                if (!sq_exec_stmt(vm, db, s->from_queries[fi], bind, &qr, &qch, &qlast)) {
                    sq_result_free(&qr);
                    for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                    free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                }
                SqTable *nt = (SqTable *)sq_calloc(1, sizeof(SqTable));
                if (!sq_cte_define_table(vm, nt, &qr, NULL)) {
                    sq_result_free(&qr); sq_table_free(nt);
                    for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                    free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                }
                nt->nrow = qr.nrow; nt->cap = qr.nrow;
                nt->rows = qr.nrow ? (SqRow **)sq_calloc((size_t)qr.nrow, sizeof(SqRow *)) : NULL;
                for (int rr = 0; rr < qr.nrow; rr++) {
                    SqRow *nr = sq_row_new(nt->ncol); nr->rowid = rr + 1;
                    if (qr.rows && qr.rows[rr]) for (int cc = 0; cc < nt->ncol; cc++) sqval_copy(&nr->vals[cc], &qr.rows[rr][cc]);
                    nt->rows[rr] = nr;
                }
                sq_result_free(&qr);
                dft[fi] = nt; ft[fi] = nt;
                fa[fi] = s->from_aliases[fi] ? s->from_aliases[fi] : "";
            } else {
                ft[fi] = sq_find_table(db, s->from_tables[fi]);
                if (!ft[fi]) {
                    char m[220]; snprintf(m, sizeof(m), "no such table: %s", s->from_tables[fi] ? s->from_tables[fi] : "");
                    for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                    free(tcols); sq_throw_sql(vm, m); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                }
                fa[fi] = s->from_aliases[fi] ? s->from_aliases[fi] : ft[fi]->name;
            }
            foff[fi] = srctotal; srctotal += ft[fi]->ncol;
        }
        if (nfrom > 0) {
            char verr[260]; verr[0] = 0;
            for (int i = 0; i < s->nset; i++) if (!sq_update_check_expr_cols(t, s->alias, ft, fa, nfrom, s->set_exprs[i], 1, verr, sizeof(verr))) {
                for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                free(tcols); sq_throw_sql(vm, verr); return 0;
            }
            for (int fi = 0; fi < nfrom; fi++) if (s->from_joins && s->from_joins[fi] && !sq_update_check_expr_cols(t, s->alias, ft, fa, nfrom, s->from_joins[fi], 0, verr, sizeof(verr))) {
                for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                free(tcols); sq_throw_sql(vm, verr); return 0;
            }
            if (!sq_update_check_expr_cols(t, s->alias, ft, fa, nfrom, s->where, 1, verr, sizeof(verr))) {
                for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                free(tcols); sq_throw_sql(vm, verr); return 0;
            }
            if (s->returning) for (int i = 0; i < s->nitems; i++) {
                if (s->items[i].e && s->items[i].e->kind == EX_STAR) continue;
                if (!sq_update_check_expr_cols(t, s->alias, ft, fa, nfrom, s->items[i].e, 1, verr, sizeof(verr))) {
                    for (int di = 0; di < 16; di++) if (dft[di]) sq_table_free(dft[di]);
                    free(tcols); sq_throw_sql(vm, verr); return 0;
                }
            }
        }
        long long changes = 0;
        for (int ri = 0; ri < t->nrow; ri++) {
            SqRow *row = t->rows[ri]; ctx.row = row; ctx.grows = NULL; ctx.ngrows = 0;
            if (nfrom == 0) {
                if (s->where) { SqVal w; if (!sq_eval(&ctx, s->where, &w)) { free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } } int tr = sqval_truth(&w); sqval_free(&w); if (!tr) continue; }
                SqVal *nv = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(s->nset ? s->nset : 1));
                for (int i = 0; i < s->nset; i++) { if (!sq_eval(&ctx, s->set_exprs[i], &nv[i])) { for (int k = 0; k < i; k++) sqval_free(&nv[k]); free(nv); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } } }
                if (s->or_replace) {
                    for (int i = 0; i < s->nset; i++) {
                        int ci = tcols[i];
                        if (ci < t->ncol && t->cols[ci].notnull && nv[i].t == SQ_NULL && t->cols[ci].has_default) {
                            sqval_free(&nv[i]); sqval_copy(&nv[i], &t->cols[ci].def); sq_affinity(t->cols[ci].type, &nv[i]);
                        }
                    }
                }
                SqRow *uold = NULL, *unew = NULL;
                if (db->ntriggers > 0) {
                    uold = sq_row_new(t->ncol); unew = sq_row_new(t->ncol);
                    uold->rowid = row->rowid; unew->rowid = row->rowid;
                    for (int k = 0; k < t->ncol; k++) { sqval_copy(&uold->vals[k], &row->vals[k]); sqval_copy(&unew->vals[k], &row->vals[k]); }
                    for (int i = 0; i < s->nset; i++) { int ci = tcols[i]; if (ci >= t->ncol) { unew->rowid = sqval_i64(&nv[i]); continue; } sqval_free(&unew->vals[ci]); sqval_copy(&unew->vals[ci], &nv[i]); sq_affinity(t->cols[ci].type, &unew->vals[ci]); }
                    if (!sq_gen_compute_row(vm, db, t, unew->vals)) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } }
                    db->trig_ignore = 0;
                    if (!sq_fire_triggers(vm, db, t, 2, 0, uold, unew, tcols, s->nset)) {
                        sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol);
                        for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                    }
                    if (db->trig_ignore) {
                        db->trig_ignore = 0; sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol);
                        for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); continue;
                    }
                }
                long long cand_rid = row->rowid;
                for (int i = 0; i < s->nset; i++) if (tcols[i] >= t->ncol) cand_rid = sqval_i64(&nv[i]);
                if (db->nindexes > 0 || sq_table_has_unique_cons(t)) {
                    SqRow cand; memset(&cand, 0, sizeof(cand)); cand.rowid = cand_rid;
                    cand.vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
                    for (int k = 0; k < t->ncol; k++) { memset(&cand.vals[k], 0, sizeof(SqVal)); sqval_copy(&cand.vals[k], &row->vals[k]); }
                    for (int i = 0; i < s->nset; i++) { int ci = tcols[i]; if (ci >= t->ncol) continue; sqval_free(&cand.vals[ci]); sqval_copy(&cand.vals[ci], &nv[i]); sq_affinity(t->cols[ci].type, &cand.vals[ci]); }
                    if (!sq_gen_compute_row(vm, db, t, cand.vals)) { for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals); if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); } for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } }
                    char *um = sq_unique_index_error(vm, t, db, &cand, ri);
                    if (!um) um = sq_conflict_error(t, cand.vals, ri);
                    if (um) {
                        if (s->or_ignore || s->or_replace) {
                            free(um);
                            if (s->or_ignore) {
                                for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                                if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                                for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); continue;
                            }
                        } else {
                            sq_throw_sql(vm, um); free(um);
                            for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                            if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                        }
                    }
                    for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                }
                int rid_set = 0; long long rid_new = 0;
                for (int i = 0; i < s->nset; i++) if (tcols[i] >= t->ncol) { rid_new = sqval_i64(&nv[i]); rid_set = 1; }
                if (rid_set && !t->wr && sq_rowid_alias_col(t) < 0) {
                    int dup = 0;
                    for (int rj = 0; rj < t->nrow; rj++) if (rj != ri && t->rows[rj] && sq_row_rowid(t, t->rows[rj]) == rid_new) { dup = 1; break; }
                    if (dup) {
                        if (s->or_ignore) {
                            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv);
                            if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                            continue;
                        }
                        if (!s->or_replace) {
                            char m[220]; snprintf(m, sizeof(m), "UNIQUE constraint failed: %s.rowid", t->name); sq_throw_sql(vm, m);
                            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv);
                            if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                            free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                        }
                    }
                }
                {
                    SqVal *sc = (SqVal *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqVal));
                    for (int k = 0; k < t->ncol; k++) sqval_copy(&sc[k], &row->vals[k]);
                    for (int i = 0; i < s->nset; i++) { int ci = tcols[i]; if (ci < t->ncol) { sqval_free(&sc[ci]); sqval_copy(&sc[ci], &nv[i]); sq_affinity(t->cols[ci].type, &sc[ci]); } }
                    int vok = sq_gen_compute_row(vm, db, t, sc);
                    int strict_fail = 0;
                    if (t->strict && !sq_strict_check_row(vm, t, sc)) { vok = 0; strict_fail = 1; }
                    if (vok) for (int k = 0; k < t->ncol; k++) if (t->cols[k].notnull && sc[k].t == SQ_NULL) {
                        char m[220]; snprintf(m, sizeof(m), "NOT NULL constraint failed: %s.%s", t->name, t->cols[k].name);
                        if (!s->or_ignore) sq_throw_sql(vm, m); vok = 0; break;
                    }
                    if (vok && t->nchecks > 0) {
                        const char *cl = NULL; int cr = sq_check_table_row(vm, db, t, sc, &cl);
                        if (cr == 0) { char m[400]; snprintf(m, sizeof(m), "CHECK constraint failed: %s", cl ? cl : ""); if (!s->or_ignore) sq_throw_sql(vm, m); vok = 0; }
                        else if (cr < 0) vok = 0;
                    }
                    if (vok && t->nfks > 0 && db->foreign_keys) { if (!sq_fk_check_row(vm, db, t, sc)) vok = 0; }
                    if (vok && db->foreign_keys) { if (!sq_fk_parent_update(vm, db, t, row, row->vals, sc)) vok = 0; }
                    if (!vok && s->or_ignore && !strict_fail) { if (vm_stopped(vm)) { vm->throwing = 0; vm->failed = 0; vm->thrown = v_undef(); } }
                    if (vok && s->or_replace) {
                        for (;;) {
                            int cr = sq_replace_find_conflict(vm, t, db, sc, cand_rid, ri);
                            if (cr < 0 && rid_set && !t->wr && sq_rowid_alias_col(t) < 0) {
                                for (int rj = 0; rj < t->nrow; rj++) if (rj != ri && t->rows[rj] && sq_row_rowid(t, t->rows[rj]) == rid_new) { cr = rj; break; }
                            }
                            if (cr < 0) break;
                            sq_row_unlink(t, cr);
                            if (cr < ri) ri--;
                        }
                    }
                    for (int k = 0; k < t->ncol; k++) sqval_free(&sc[k]);
                    free(sc);
                    if (!vok) {
                        for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv);
                        if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                        if (s->or_ignore && !strict_fail) continue;
                        free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                    }
                }
                for (int i = 0; i < s->nset; i++) {
                    int ci = tcols[i];
                    if (ci >= t->ncol) { row->rowid = sqval_i64(&nv[i]); sqval_free(&nv[i]); continue; }
                    sqval_free(&row->vals[ci]); row->vals[ci] = nv[i]; sq_affinity(t->cols[ci].type, &row->vals[ci]);
                }
                if (!sq_gen_compute_row(vm, db, t, row->vals)) { if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); } free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } }
                free(nv); changes++;
                if (s->returning) { SqEval rctx = ctx; rctx.prefer_target = 1; if (!sq_ret_row(&rctx, t, s, res)) { if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); } free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } } }
                if (uold) {
                    db->trig_ignore = 0;
                    if (!sq_fire_triggers(vm, db, t, 2, 1, uold, unew, tcols, s->nset)) {
                        sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; }
                    }
                    if (db->trig_ignore) db->trig_ignore = 0;
                    sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol);
                }
                continue;
            }
            SqRow **comb = (SqRow **)xmalloc(sizeof(SqRow *));
            comb[0] = NULL; int ncomb = 1;
            for (int fi = 0; fi < nfrom; fi++) {
                SqRow **nxt = NULL; int nn = 0, ncap = 0;
                int jt = s->from_jtypes ? s->from_jtypes[fi] : 0;
                SqExpr *onj = s->from_joins ? s->from_joins[fi] : NULL;
                unsigned char *rmatched = ft[fi]->nrow > 0 ? (unsigned char *)calloc((size_t)ft[fi]->nrow, 1) : NULL;
                unsigned char *lmatched = ncomb > 0 ? (unsigned char *)calloc((size_t)ncomb, 1) : NULL;
                for (int ci = 0; ci < ncomb; ci++) {
                    for (int rj = 0; rj < ft[fi]->nrow; rj++) {
                        SqRow *nr = sq_row_new(foff[fi] + ft[fi]->ncol);
                        sq_row_join_rowids(nr, nfrom);
                        if (comb[ci] && comb[ci]->jrowids) {
                            for (int k = 0; k < nfrom && k < comb[ci]->njrowids; k++) nr->jrowids[k] = comb[ci]->jrowids[k];
                            nr->jrowid_mask = comb[ci]->jrowid_mask;
                        }
                        nr->jrowids[fi] = sq_row_rowid(ft[fi], ft[fi]->rows[rj]); nr->jrowid_mask |= (1u << fi);
                        if (foff[fi] > 0 && comb[ci]) for (int k = 0; k < foff[fi]; k++) sqval_copy(&nr->vals[k], &comb[ci]->vals[k]);
                        for (int k = 0; k < ft[fi]->ncol; k++) sqval_copy(&nr->vals[foff[fi] + k], &ft[fi]->rows[rj]->vals[k]);
                        int jpass = 1;
                        if (onj) {
                            SqRow *pv = sq_row_new(t->ncol + foff[fi] + ft[fi]->ncol);
                            for (int k = 0; k < t->ncol; k++) sqval_copy(&pv->vals[k], &row->vals[k]);
                            for (int k = 0; k < foff[fi] + ft[fi]->ncol; k++) sqval_copy(&pv->vals[t->ncol + k], &nr->vals[k]);
                            SqEval jctx = ctx;
                            jctx.nsources = fi + 1;
                            for (int k = 0; k <= fi; k++) { jctx.tables[k] = ft[k]; jctx.aliases[k] = fa[k]; jctx.offsets[k] = t->ncol + foff[k]; }
                            jctx.row = pv;
                            SqVal jv;
                            if (!sq_eval(&jctx, onj, &jv)) { jpass = 0; }
                            else { jpass = sqval_truth(&jv); sqval_free(&jv); }
                            sq_row_free(pv, t->ncol + foff[fi] + ft[fi]->ncol);
                        }
                        if (jpass) {
                            if (nn + 1 > ncap) { ncap = ncap ? ncap * 2 : 8; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                            nxt[nn++] = nr;
                            lmatched[ci] = 1;
                            if (rmatched) rmatched[rj] = 1;
                        } else sq_row_free(nr, foff[fi] + ft[fi]->ncol);
                    }
                }
                if (jt == 2 || jt == 4) {
                    for (int ci = 0; ci < ncomb; ci++) if (!lmatched[ci]) {
                        SqRow *nr = sq_row_new(foff[fi] + ft[fi]->ncol);
                        sq_row_join_rowids(nr, nfrom);
                        if (comb[ci] && comb[ci]->jrowids) {
                            for (int k = 0; k < nfrom && k < comb[ci]->njrowids; k++) nr->jrowids[k] = comb[ci]->jrowids[k];
                            nr->jrowid_mask = comb[ci]->jrowid_mask;
                        }
                        if (foff[fi] > 0 && comb[ci]) for (int k = 0; k < foff[fi]; k++) sqval_copy(&nr->vals[k], &comb[ci]->vals[k]);
                        if (nn + 1 > ncap) { ncap = ncap ? ncap * 2 : 8; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                        nxt[nn++] = nr;
                    }
                }
                if (jt == 3 || jt == 4) {
                    for (int rj = 0; rj < ft[fi]->nrow; rj++) if (rmatched && !rmatched[rj]) {
                        SqRow *nr = sq_row_new(foff[fi] + ft[fi]->ncol);
                        sq_row_join_rowids(nr, nfrom);
                        nr->jrowids[fi] = sq_row_rowid(ft[fi], ft[fi]->rows[rj]); nr->jrowid_mask |= (1u << fi);
                        for (int k = 0; k < ft[fi]->ncol; k++) sqval_copy(&nr->vals[foff[fi] + k], &ft[fi]->rows[rj]->vals[k]);
                        if (nn + 1 > ncap) { ncap = ncap ? ncap * 2 : 8; nxt = (SqRow **)xrealloc(nxt, sizeof(SqRow *) * (size_t)ncap); }
                        nxt[nn++] = nr;
                    }
                }
                free(rmatched); free(lmatched);
                for (int ci = 0; ci < ncomb; ci++) if (comb[ci]) sq_row_free(comb[ci], foff[fi]);
                free(comb); comb = nxt; ncomb = nn;
            }
            int updated = 0, eval_ok = 1, counted = 0;
            for (int ci = 0; ci < ncomb; ci++) {
                int did_update = 0;
                SqRow *combined = sq_row_new(t->ncol + srctotal);
                sq_row_join_rowids(combined, 1 + nfrom);
                combined->jrowids[0] = sq_row_rowid(t, row); combined->jrowid_mask = 1u;
                if (comb[ci] && comb[ci]->jrowids) {
                    for (int k = 0; k < nfrom && k < comb[ci]->njrowids; k++) combined->jrowids[1 + k] = comb[ci]->jrowids[k];
                    combined->jrowid_mask |= (comb[ci]->jrowid_mask << 1);
                }
                for (int k = 0; k < t->ncol; k++) sqval_copy(&combined->vals[k], &row->vals[k]);
                for (int k = 0; k < srctotal; k++) sqval_copy(&combined->vals[t->ncol + k], &comb[ci]->vals[k]);
                SqEval c2 = ctx;
                c2.nsources = 1 + nfrom;
                c2.tables[0] = t; c2.aliases[0] = s->alias ? s->alias : t->name; c2.offsets[0] = 0;
                for (int fi = 0; fi < nfrom; fi++) { c2.tables[fi + 1] = ft[fi]; c2.aliases[fi + 1] = fa[fi]; c2.offsets[fi + 1] = t->ncol + foff[fi]; }
                c2.row = combined;
                int match = 1;
                if (eval_ok && match && s->where) {
                    SqVal w;
                    if (!sq_eval(&c2, s->where, &w)) { match = 0; eval_ok = 0; }
                    else { if (!sqval_truth(&w)) match = 0; sqval_free(&w); }
                }
                if (eval_ok && match) {
                    SqVal *nv = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(s->nset ? s->nset : 1));
                    int nv_ok = 1;
                    for (int i = 0; i < s->nset && nv_ok; i++) { if (!sq_eval(&c2, s->set_exprs[i], &nv[i])) { for (int k = 0; k < i; k++) sqval_free(&nv[k]); eval_ok = 0; nv_ok = 0; break; } }
                    if (nv_ok) {
                        if (s->or_replace) {
                            for (int i = 0; i < s->nset; i++) {
                                int ci2 = tcols[i];
                                if (ci2 < t->ncol && t->cols[ci2].notnull && nv[i].t == SQ_NULL && t->cols[ci2].has_default) {
                                    sqval_free(&nv[i]); sqval_copy(&nv[i], &t->cols[ci2].def); sq_affinity(t->cols[ci2].type, &nv[i]);
                                }
                            }
                        }
                        SqRow *uold = NULL, *unew = NULL;
                        int trig_abort = 0;
                        if (db->ntriggers > 0) {
                            uold = sq_row_new(t->ncol); unew = sq_row_new(t->ncol);
                            uold->rowid = row->rowid; unew->rowid = row->rowid;
                            for (int k = 0; k < t->ncol; k++) { sqval_copy(&uold->vals[k], &row->vals[k]); sqval_copy(&unew->vals[k], &row->vals[k]); }
                            for (int i = 0; i < s->nset; i++) { int ci2 = tcols[i]; if (ci2 >= t->ncol) { unew->rowid = sqval_i64(&nv[i]); continue; } sqval_free(&unew->vals[ci2]); sqval_copy(&unew->vals[ci2], &nv[i]); sq_affinity(t->cols[ci2].type, &unew->vals[ci2]); }
                            if (!sq_gen_compute_row(vm, db, t, unew->vals)) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); eval_ok = 0; trig_abort = 1; }
                            if (!trig_abort) db->trig_ignore = 0;
                            if (!sq_fire_triggers(vm, db, t, 2, 0, uold, unew, tcols, s->nset)) { trig_abort = 1; eval_ok = 0; }
                            else if (db->trig_ignore) {
                                db->trig_ignore = 0; sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); uold = NULL; unew = NULL;
                                free(nv); nv = NULL; updated = 1;
                            }
                        }
                        if (!trig_abort && nv) {
                            int rid_set2 = 0; long long rid_new2 = 0;
                            for (int i = 0; i < s->nset; i++) if (tcols[i] >= t->ncol) { rid_new2 = sqval_i64(&nv[i]); rid_set2 = 1; }
                            if (rid_set2 && !t->wr && sq_rowid_alias_col(t) < 0) {
                                int dup2 = 0;
                                for (int rj = 0; rj < t->nrow; rj++) if (rj != ri && t->rows[rj] && sq_row_rowid(t, t->rows[rj]) == rid_new2) { dup2 = 1; break; }
                                if (dup2) {
                                    if (s->or_ignore) {
                                        for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; updated = 1; trig_abort = 1;
                                    } else if (!s->or_replace) {
                                        char m[220]; snprintf(m, sizeof(m), "UNIQUE constraint failed: %s.rowid", t->name); sq_throw_sql(vm, m);
                                        for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; eval_ok = 0; trig_abort = 1;
                                    }
                                }
                            }
                            if (nv && (db->nindexes > 0 || sq_table_has_unique_cons(t))) {
                                SqRow cand; memset(&cand, 0, sizeof(cand)); cand.rowid = rid_set2 ? rid_new2 : row->rowid;
                                cand.vals = (SqVal *)xmalloc(sizeof(SqVal) * (size_t)(t->ncol ? t->ncol : 1));
                                for (int k = 0; k < t->ncol; k++) { memset(&cand.vals[k], 0, sizeof(SqVal)); sqval_copy(&cand.vals[k], &row->vals[k]); }
                                for (int i = 0; i < s->nset; i++) { int ci2 = tcols[i]; if (ci2 >= t->ncol) continue; sqval_free(&cand.vals[ci2]); sqval_copy(&cand.vals[ci2], &nv[i]); sq_affinity(t->cols[ci2].type, &cand.vals[ci2]); }
                                if (!sq_gen_compute_row(vm, db, t, cand.vals)) { for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals); for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; eval_ok = 0; trig_abort = 1; }
                                else {
                                    char *um = sq_unique_index_error(vm, t, db, &cand, ri);
                                    if (!um) um = sq_conflict_error(t, cand.vals, ri);
                                    if (um) {
                                        if (s->or_ignore) {
                                            free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                                            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; updated = 1; trig_abort = 1;
                                        } else if (s->or_replace) {
                                            free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                                        } else {
                                            sq_throw_sql(vm, um); free(um); for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals);
                                            for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; eval_ok = 0; trig_abort = 1;
                                        }
                                    } else { for (int k = 0; k < t->ncol; k++) sqval_free(&cand.vals[k]); free(cand.vals); }
                                }
                            }
                            if (nv) {
                            {
                                int ig_ok = 0;
                                SqVal *sc = (SqVal *)sq_calloc((size_t)(t->ncol ? t->ncol : 1), sizeof(SqVal));
                                for (int k = 0; k < t->ncol; k++) sqval_copy(&sc[k], &row->vals[k]);
                                for (int i = 0; i < s->nset; i++) { int ci2 = tcols[i]; if (ci2 < t->ncol) { sqval_free(&sc[ci2]); sqval_copy(&sc[ci2], &nv[i]); sq_affinity(t->cols[ci2].type, &sc[ci2]); } }
                                int vok = sq_gen_compute_row(vm, db, t, sc);
                                if (t->strict && !sq_strict_check_row(vm, t, sc)) vok = 0;
                                if (vok) for (int k = 0; k < t->ncol; k++) if (t->cols[k].notnull && sc[k].t == SQ_NULL) {
                                    if (s->or_ignore) { ig_ok = 1; vok = 0; break; }
                                    char m[220]; snprintf(m, sizeof(m), "NOT NULL constraint failed: %s.%s", t->name, t->cols[k].name);
                                    sq_throw_sql(vm, m); vok = 0; break;
                                }
                                if (vok && t->nchecks > 0) {
                                    const char *cl = NULL; int cr = sq_check_table_row(vm, db, t, sc, &cl);
                                    if (cr == 0) { if (s->or_ignore) { ig_ok = 1; vok = 0; } else { char m[400]; snprintf(m, sizeof(m), "CHECK constraint failed: %s", cl ? cl : ""); sq_throw_sql(vm, m); vok = 0; } }
                                    else if (cr < 0) vok = 0;
                                }
                                if (vok && t->nfks > 0 && db->foreign_keys) { if (!sq_fk_check_row(vm, db, t, sc)) { vok = 0; if (s->or_ignore) { ig_ok = 1; if (vm_stopped(vm)) { vm->throwing = 0; vm->failed = 0; vm->thrown = v_undef(); } } } }
                                if (vok && db->foreign_keys) { if (!sq_fk_parent_update(vm, db, t, row, row->vals, sc)) { vok = 0; if (s->or_ignore) { ig_ok = 1; if (vm_stopped(vm)) { vm->throwing = 0; vm->failed = 0; vm->thrown = v_undef(); } } } }
                                if (vok && s->or_replace) {
                                    for (;;) {
                                        int cr2 = sq_replace_find_conflict(vm, t, db, sc, rid_set2 ? rid_new2 : row->rowid, ri);
                                        if (cr2 < 0 && rid_set2 && !t->wr && sq_rowid_alias_col(t) < 0) {
                                            for (int rj = 0; rj < t->nrow; rj++) if (rj != ri && t->rows[rj] && sq_row_rowid(t, t->rows[rj]) == rid_new2) { cr2 = rj; break; }
                                        }
                                        if (cr2 < 0) break;
                                        sq_row_unlink(t, cr2);
                                        if (cr2 < ri) ri--;
                                    }
                                }
                                for (int k = 0; k < t->ncol; k++) sqval_free(&sc[k]);
                                free(sc);
                                if (!vok) {
                                    for (int i = 0; i < s->nset; i++) sqval_free(&nv[i]); free(nv); nv = NULL; trig_abort = 1;
                                    if (ig_ok && s->or_ignore) updated = 1; else eval_ok = 0;
                                }
                            }
                            if (nv) {
                            for (int i = 0; i < s->nset; i++) {
                                int ci2 = tcols[i];
                                if (ci2 >= t->ncol) { row->rowid = sqval_i64(&nv[i]); sqval_free(&nv[i]); continue; }
                                sqval_free(&row->vals[ci2]); row->vals[ci2] = nv[i]; sq_affinity(t->cols[ci2].type, &row->vals[ci2]);
                            }
                            if (!sq_gen_compute_row(vm, db, t, row->vals)) eval_ok = 0;
                            else did_update = 1;
                            free(nv); nv = NULL; if (!counted) { changes++; counted = 1; } updated = 1;
                            }
                            }
                            if (s->returning && did_update) {
                                for (int k = 0; k < t->ncol; k++) { sqval_free(&combined->vals[k]); sqval_copy(&combined->vals[k], &row->vals[k]); }
                                SqEval rctx = c2; rctx.prefer_target = 1;
                                if (!sq_ret_row(&rctx, t, s, res)) eval_ok = 0;
                            }
                            if (uold) {
                                if (did_update) {
                                    db->trig_ignore = 0;
                                    if (!sq_fire_triggers(vm, db, t, 2, 1, uold, unew, tcols, s->nset)) eval_ok = 0;
                                    else if (db->trig_ignore) db->trig_ignore = 0;
                                }
                                sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol);
                            }
                        } else if (trig_abort) {
                            if (uold) { sq_row_free(uold, t->ncol); sq_row_free(unew, t->ncol); }
                            if (nv) free(nv);
                        }
                    }
                }
                sq_row_free(combined, t->ncol + srctotal);
                if (!eval_ok) break;
            }
            for (int ci = 0; ci < ncomb; ci++) if (comb[ci]) sq_row_free(comb[ci], srctotal);
            free(comb);
            if (!eval_ok) { free(tcols); { for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; } return 0; } }
        }
        if (t->wr) sq_wr_sort(t); else sq_fts_sort_rows(t);
        free(tcols);
        db->last_changes = changes; db->total_changes += changes;
        if (changes_out) *changes_out = changes;
        if (!db->tx) sq_db_save(db);
        for (int di = 0; di < 16; di++) if (dft[di]) { sq_table_free(dft[di]); dft[di] = NULL; }
        return sq_bind_finish(vm, bind);
    }
    if (s->kind == ST_DELETE) {
        if (!s->table) { sq_throw_sql(vm, "syntax error"); return 0; }
        if (sq_is_master_name(s->table)) { char m[240]; snprintf(m, sizeof(m), "table %s may not be modified", s->table); sq_throw_sql(vm, m); return 0; }
        SqTable *t = NULL; SqView *relv = NULL;
        sq_resolve_relation(db, s->table, &t, &relv);
        if (!t) { if (relv) return sq_exec_view_dml(vm, db, s, bind, res, changes_out, lastid_out); return sq_dml_table_missing(vm, db, s->table); }
        if (t->vocab) { char vm2[240]; snprintf(vm2, sizeof(vm2), "table %s may not be modified", t->name); sq_throw_sql(vm, vm2); return 0; }
        if (t->fts && t->fts_contentless && !t->fts_contentless_delete) { char vm2[240]; snprintf(vm2, sizeof(vm2), "cannot DELETE from contentless fts5 table: %s", t->name); sq_throw_sql(vm, vm2); return 0; }
        if (!sq_validate_table_triggers(vm, db, t, 3)) return 0;
        sq_fts_sort_rows(t);
        ctx.table = t; ctx.alias = s->alias;
        if (s->returning) sq_ret_init(t, s, res);
        long long changes = 0; int out = 0;
        for (int ri = 0; ri < t->nrow; ri++) {
            SqRow *row = t->rows[ri]; ctx.row = row; ctx.grows = NULL; ctx.ngrows = 0;
            int match = 1;
            if (s->where) { SqVal w; if (!sq_eval(&ctx, s->where, &w)) return 0; match = sqval_truth(&w); sqval_free(&w); }
            if (match) {
                SqRow *dold = NULL;
                if (db->ntriggers > 0) {
                    dold = sq_row_new(t->ncol); dold->rowid = row->rowid;
                    for (int k = 0; k < t->ncol; k++) sqval_copy(&dold->vals[k], &row->vals[k]);
                    db->trig_ignore = 0;
                    if (!sq_fire_triggers(vm, db, t, 3, 0, dold, NULL, NULL, 0)) { sq_row_free(dold, t->ncol); return 0; }
                    if (db->trig_ignore) { db->trig_ignore = 0; sq_row_free(dold, t->ncol); t->rows[out++] = row; continue; }
                }
                if (s->returning) {
                    SqEval rctx = ctx; rctx.prefer_target = 1;
                    if (!sq_ret_row(&rctx, t, s, res)) {
                    sq_row_free(dold, t->ncol);
                    sq_row_free(row, t->ncol);
                    for (int k = ri + 1; k < t->nrow; k++) t->rows[out++] = t->rows[k];
                    t->nrow = out;
                    return 0;
                    }
                }
                if (db->ntriggers > 0) {
                    db->trig_ignore = 0;
                    if (!sq_fire_triggers(vm, db, t, 3, 1, dold, NULL, NULL, 0)) { sq_row_free(dold, t->ncol); return 0; }
                    if (db->trig_ignore) db->trig_ignore = 0;
                    sq_row_free(dold, t->ncol);
                }
                if (t->nfks > 0 || db->foreign_keys) { if (!sq_fk_parent_delete(vm, db, t, row->vals, row)) { return 0; } }
                sq_row_free(row, t->ncol); changes++;
            }
            else t->rows[out++] = row;
        }
        t->nrow = out;
        db->last_changes = changes; db->total_changes += changes;
        if (changes_out) *changes_out = changes;
        if (!db->tx) sq_db_save(db);
        return sq_bind_finish(vm, bind);
    }
    if (s->kind == ST_SELECT) {
        if (s->idx_hint && !sq_check_index_hint(vm, db, s->idx_hint, s->table)) return 0;
        for (int hi = 0; hi < s->njoins; hi++) {
            if (s->joins[hi].idx_hint && !sq_check_index_hint(vm, db, s->joins[hi].idx_hint, s->joins[hi].table)) return 0;
        }
        int master_owner = 0;
        if (!db->master_active) { db->master_active = 1; master_owner = 1; sq_master_materialize(db); }
        SqStmt tmp = *s;
        SqJoin *jcopy = NULL;
        char *temps[24]; int ntemps = 0;
        char *alloc_table = NULL;
        char **alloc_join_tables = NULL;
        int fail = 0;
        if (s->table) {
            SqTable *mt = NULL; SqView *mv = NULL;
            sq_resolve_relation(db, s->table, &mt, &mv);
            if (mv) {
                char tn[96];
                if (ntemps >= 24 || !sq_view_materialize(vm, db, mv, tn, &g_sq_view_seq)) fail = 1;
                else {
                    temps[ntemps++] = xstrdup(tn);
                    alloc_table = xstrdup(tn);
                    tmp.table = alloc_table;
                    if (!s->alias) tmp.alias = s->table;
                }
            }
        }
        if (!fail && s->njoins > 0) {
            jcopy = (SqJoin *)xmalloc(sizeof(SqJoin) * (size_t)s->njoins);
            memcpy(jcopy, s->joins, sizeof(SqJoin) * (size_t)s->njoins);
            tmp.joins = jcopy;
            alloc_join_tables = (char **)sq_calloc((size_t)s->njoins, sizeof(char *));
            for (int ji = 0; ji < s->njoins && !fail; ji++) {
                SqTable *jt = NULL; SqView *jv = NULL;
                sq_resolve_relation(db, jcopy[ji].table, &jt, &jv);
                if (!jt && jv) {
                    char tn[96];
                    int seq = g_sq_view_seq;
                    if (ntemps >= 24 || !sq_view_materialize(vm, db, jv, tn, &seq)) fail = 1;
                    else {
                        g_sq_view_seq = seq;
                        temps[ntemps++] = xstrdup(tn);
                        alloc_join_tables[ji] = xstrdup(tn);
                        if (!jcopy[ji].alias) jcopy[ji].alias = jcopy[ji].table;
                        jcopy[ji].table = alloc_join_tables[ji];
                    }
                }
            }
        }
        if (fail) {
            free(alloc_table); if (jcopy) { for (int ji = 0; ji < s->njoins; ji++) free(alloc_join_tables[ji]); free(alloc_join_tables); free(jcopy); }
            for (int ti = 0; ti < ntemps; ti++) { sq_db_remove_table(db, temps[ti]); free(temps[ti]); }
            if (master_owner) sq_master_remove(db);
            return 0;
        }
        int rc = sq_exec_select(vm, db, &tmp, bind, res);
        free(alloc_table);
        if (jcopy) { for (int ji = 0; ji < s->njoins; ji++) free(alloc_join_tables[ji]); free(alloc_join_tables); free(jcopy); }
        for (int ti = 0; ti < ntemps; ti++) { sq_db_remove_table(db, temps[ti]); free(temps[ti]); }
        if (master_owner) sq_master_remove(db);
        if (!rc) return 0;
        if (!sq_bind_finish(vm, bind)) return 0;
        return 1;
    }
    return 1;
}

static void sq_sess_note_stmt(SqDb *db, SqTable **snap, int nsnap);
static int sq_exec_stmt(VM *vm, SqDb *db, SqStmt *s, SqBind *bind, SqResult *res, long long *changes_out, long long *lastid_out) {
    int need_snap = db && s && db->trig_depth == 0 &&
        (s->kind == ST_INSERT || s->kind == ST_UPDATE || s->kind == ST_DELETE);
    SqTable **snap = NULL; int nsnap = 0;
    long long sc = 0, st = 0, sli = 0;
    if (need_snap) {
        snap = sq_tables_clone(db->tables, db->ntables); nsnap = db->ntables;
        sc = db->last_changes; st = db->total_changes; sli = db->last_insert_rowid;
        db->trig_raise_mode = 0;
    }
    int rc = sq_exec_stmt_inner(vm, db, s, bind, res, changes_out, lastid_out);
    if (need_snap) {
        if (!rc) {
            int mode = db->trig_raise_mode;
            if (mode == 3) {
                sq_tables_free(snap, nsnap);
            } else if (mode == 4 && db->tx) {
                sq_tables_free(db->tables, db->ntables);
                db->tables = db->snap; db->ntables = db->nsnap; db->cap = db->nsnap;
                db->snap = NULL; db->nsnap = 0;
                sq_savepoints_clear(db);
                sq_tx_ddl_restore(db); sq_tx_ddl_clear(db); db->tx = 0;
                db->user_version = db->tx_user_version; db->application_id = db->tx_application_id;
                sq_tables_free(snap, nsnap);
                db->last_changes = sc; db->total_changes = st; db->last_insert_rowid = sli;
            } else {
                sq_tables_free(db->tables, db->ntables);
                db->tables = snap; db->ntables = nsnap; db->cap = nsnap;
                db->last_changes = sc; db->total_changes = st; db->last_insert_rowid = sli;
            }
            db->trig_ignore = 0;
        } else {
            if (rc) sq_sess_note_stmt(db, snap, nsnap);
            sq_tables_free(snap, nsnap);
        }
        db->trig_raise_mode = 0;
    } else if (db && s && rc && db->trig_depth == 0) {
        db->trig_raise_mode = 0;
    }
    return rc;
}

/* ---------- JS API ---------- */
typedef struct {
    int db_id;
    char *sql;
    SqStmt *ast;
    int allow_bare;
    int allow_unknown;
    int read_bigints;
    int return_arrays;
    int max_param;
} SqStatement;
static SqStatement **g_sqstmt = NULL;
static int g_sqstmt_count = 0, g_sqstmt_cap = 0;
static SqStatement *sq_stmt_get(Value v, int *out_id) {
    if (v.t != V_OBJ || !v.u.o || v.u.o->helper_items.t != V_NUM) return NULL;
    int id = (int)v.u.o->helper_items.u.n;
    if (id < 1 || id > g_sqstmt_count) return NULL;
    if (out_id) *out_id = id;
    return g_sqstmt[id - 1];
}
static SqDb *sq_db_get_this(Value v) {
    if (v.t != V_OBJ || !v.u.o || v.u.o->helper_items.t != V_NUM) return NULL;
    int id = (int)v.u.o->helper_items.u.n;
    if (id < 1 || id > g_sqdb_count) return NULL;
    return g_sqdb[id - 1];
}
static int sq_add_db(SqDb *db) {
    if (g_sqdb_count + 1 > g_sqdb_cap) {
        g_sqdb_cap = g_sqdb_cap ? g_sqdb_cap * 2 : 32;
        g_sqdb = (SqDb **)xrealloc(g_sqdb, sizeof(SqDb *) * (size_t)g_sqdb_cap);
    }
    g_sqdb[g_sqdb_count++] = db; return g_sqdb_count;
}
static int sq_check_open(VM *vm, Value thisv, SqDb **out) {
    SqDb *db = sq_db_get_this(thisv);
    if (!db || !db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return 0; }
    *out = db; return 1;
}
static int sq_add_stmt(SqStatement *st) {
    if (g_sqstmt_count + 1 > g_sqstmt_cap) {
        g_sqstmt_cap = g_sqstmt_cap ? g_sqstmt_cap * 2 : 32;
        g_sqstmt = (SqStatement **)xrealloc(g_sqstmt, sizeof(SqStatement *) * (size_t)g_sqstmt_cap);
    }
    g_sqstmt[g_sqstmt_count++] = st; return g_sqstmt_count;
}
static char *sq_quoted_literal(const SqVal *v) {
    Buf b; buf_init(&b);
    if (v->t == SQ_NULL) buf_append(&b, "NULL");
    else if (v->t == SQ_INT) { char x[64]; snprintf(x, sizeof(x), "%lld.0", v->i); buf_append(&b, x); }
    else if (v->t == SQ_REAL) { char x[80]; snprintf(x, sizeof(x), "%.17g", v->r); if (!strchr(x, '.') && !strchr(x, 'e') && !strchr(x, 'E') && strcmp(x, "inf") && strcmp(x, "-inf") && strcmp(x, "nan")) strncat(x, ".0", sizeof(x) - strlen(x) - 1); buf_append(&b, x); }
    else if (v->t == SQ_TEXT) { buf_putc(&b, '\''); for (int i = 0; i < v->len; i++) { buf_putc(&b, v->s[i]); if (v->s[i] == '\'') buf_putc(&b, '\''); } buf_putc(&b, '\''); }
    else if (v->t == SQ_BLOB) { buf_append(&b, "X'"); static const char hx[] = "0123456789ABCDEF"; for (int i = 0; i < v->len; i++) { unsigned c = v->b[i]; buf_putc(&b, hx[c >> 4]); buf_putc(&b, hx[c & 15]); } buf_putc(&b, '\''); }
    else buf_append(&b, "NULL");
    char *r = (char *)buf_take(&b); return r ? r : xstrdup("NULL");
}
static int sq_is_name_start(unsigned char c) { return isalpha(c) || c == '_' || c >= 0x80; }
static int sq_is_name_char(unsigned char c) { return isalnum(c) || c == '_' || c >= 0x80; }
static char *sq_expand_sql(VM *vm, const char *sql, SqBind *bind) {
    Buf b; buf_init(&b);
    const unsigned char *p = (const unsigned char *)(sql ? sql : "");
    SqBind tmp = *bind; tmp.pos = 0; tmp.nused = 0;
    while (*p) {
        if (*p == '\'' || *p == '"' || *p == '`') {
            int q = *p; buf_putc(&b, (char)*p++);
            while (*p) { buf_putc(&b, (char)*p); if (*p == q) { if (p[1] == (unsigned char)q) { buf_putc(&b, (char)p[1]); p += 2; continue; } p++; break; } p++; }
            continue;
        }
        if (*p == '-' && p[1] == '-') { while (*p && *p != '\n') buf_putc(&b, (char)*p++); continue; }
        if (*p == '/' && p[1] == '*') { buf_putc(&b, (char)*p++); buf_putc(&b, (char)*p++); while (*p && !(p[0] == '*' && p[1] == '/')) buf_putc(&b, (char)*p++); if (*p) { buf_putc(&b, '*'); buf_putc(&b, '/'); p += 2; } continue; }
        if (*p == '?') {
            p++; int idx = 0; int numbered = 0;
            if (isdigit(*p)) { numbered = 1; while (isdigit(*p)) { idx = idx * 10 + (*p - '0'); p++; } }
            SqVal v; sqval_null(&v);
            if (numbered) {
                int save = tmp.pos; tmp.pos = idx - 1; if (!sq_bind_get(vm, &tmp, idx, 0, NULL, &v, 0)) { sqval_free(&v); sqval_null(&v); } tmp.pos = save;
            } else {
                int pn = tmp.pos + 1;
                if (tmp.named) { sqval_null(&v); }
                else if (tmp.pos < tmp.argc) { Value av = tmp.argv[tmp.pos++]; if (!sq_js_to_val(vm, av, pn, tmp.read_bigints, &v)) { vm->throwing = 0; vm->thrown = v_undef(); sqval_null(&v); } }
            }
            char *lit = sq_quoted_literal(&v); buf_append(&b, lit); free(lit); sqval_free(&v); continue;
        }
        if (*p == ':' || *p == '@' || *p == '$') {
            if (p[1] && (sq_is_name_start(p[1]) || isdigit(p[1]) || p[1] == ':')) {
                unsigned char prefix = *p++; const unsigned char *st = p;
                while (sq_is_name_char(*p) || *p == ':') p++;
                int n = (int)(p - st); char name[128]; if (n > 120) n = 120; memcpy(name, st, (size_t)n); name[n] = 0;
                SqVal v; sqval_null(&v);
                if (tmp.named && tmp.obj) {
                    Value got;
                    if (sq_bind_named_lookup(vm, &tmp, name, 0, &got)) { if (!vm_stopped(vm)) sq_js_to_val(vm, got, 1, tmp.read_bigints, &v); else { vm->throwing = 0; vm->thrown = v_undef(); } }
                } else if (tmp.pos < tmp.argc) { Value av = tmp.argv[tmp.pos++]; sq_js_to_val(vm, av, tmp.pos, tmp.read_bigints, &v); }
                (void)prefix;
                char *lit = sq_quoted_literal(&v); buf_append(&b, lit); free(lit); sqval_free(&v); continue;
            }
        }
        buf_putc(&b, (char)*p++);
    }
    char *r = (char *)buf_take(&b); return r ? r : xstrdup("");
}
static Obj *sq_row_to_js(VM *vm, SqStatement *st, SqResult *res, int ri) {
    int n = res->ncol;
    Value *cv = n > 0 ? (Value *)xmalloc(sizeof(Value) * (size_t)n) : NULL;
    for (int i = 0; i < n; i++) { if (!sq_val_to_js(vm, &res->rows[ri][i], st ? st->read_bigints : 0, &cv[i])) { free(cv); return NULL; } }
    if (vm_stopped(vm)) { free(cv); return NULL; }
    if (st && st->return_arrays) {
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < n; i++) array_push_raw(arr, cv[i]);
        free(cv); return arr;
    }
    Obj *o = obj_new(OBJ_OBJECT); o->proto = NULL; o->proto_is_null_explicit = 1;
    for (int i = 0; i < n; i++) obj_set(o, res->names[i] ? res->names[i] : "", cv[i]);
    free(cv); return o;
}
static Obj *sq_stmt_iter_proto_get(VM *vm) {
    if (g_sqiter_proto) return g_sqiter_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    p->proto = vm->iterator_proto ? vm->iterator_proto : vm->object_proto;
    obj_set(p, "next", modn_new_fn("next", 15160));
    obj_set(p, "return", modn_new_fn("return", 15161));
    if (!vm->iterator_proto) obj_set(p, "Symbol.\037iterator", modn_new_fn("[Symbol.iterator]", 15159));
    Value ctor = modx_fn(vm, "StatementSyncIterator", 15120, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "StatementSyncIterator", 0);
    obj_set(p, "constructor", ctor);
    g_sqiter_proto = p;
    return p;
}
static Value sq_make_iter(VM *vm, Obj *rows_arr) {
    Obj *it = obj_new(OBJ_OBJECT); it->proto = sq_stmt_iter_proto_get(vm);
    obj_set(it, "\001rows", v_obj(rows_arr));
    obj_set(it, "\001idx", v_num(0));
    return v_obj(it);
}
static char *sq_name_schema_dup(const char *name) {
    if (!name) return NULL;
    const char *d = strchr(name, '.');
    if (!d || d == name) return NULL;
    size_t n = (size_t)(d - name);
    char *r = (char *)xmalloc(n + 1);
    memcpy(r, name, n); r[n] = 0;
    return r;
}
static char *sq_ddl_qualify_object(const char *sql, const char *schema) {
    if (!sql || !schema || !schema[0]) return NULL;
    const char *p = sql;
    while (*p && isspace((unsigned char)*p)) p++;
    if (strncasecmp(p, "CREATE", 6)) return NULL;
    p += 6; while (*p && isspace((unsigned char)*p)) p++;
    if (!strncasecmp(p, "UNIQUE", 6) && !sq_ddl_wordch((unsigned char)p[6])) { p += 6; while (*p && isspace((unsigned char)*p)) p++; }
    int kw = 0;
    if (!strncasecmp(p, "INDEX", 5) && !sq_ddl_wordch((unsigned char)p[5])) kw = 5;
    else if (!strncasecmp(p, "VIEW", 4) && !sq_ddl_wordch((unsigned char)p[4])) kw = 4;
    else if (!strncasecmp(p, "TRIGGER", 7) && !sq_ddl_wordch((unsigned char)p[7])) kw = 7;
    if (!kw) return NULL;
    p += kw; while (*p && isspace((unsigned char)*p)) p++;
    const char *q = p;
    if (*q == '"') { q++; while (*q) { if (*q == '"') { if (q[1] == '"') { q += 2; continue; } q++; break; } q++; } }
    else if (*q == '`') { q++; while (*q && *q != '`') q++; if (*q) q++; }
    else if (*q == '[') { q++; while (*q && *q != ']') q++; if (*q) q++; }
    else { while (*q && !isspace((unsigned char)*q) && *q != '(' && *q != '.') q++; if (*q == '.') return NULL; }
    if (q == p) return NULL;
    size_t pre = (size_t)(p - sql);
    size_t sl = strlen(schema), rest = strlen(p);
    char *out = (char *)xmalloc(pre + sl + 1 + rest + 1);
    memcpy(out, sql, pre); memcpy(out + pre, schema, sl); out[pre + sl] = '.';
    memcpy(out + pre + sl + 1, p, rest + 1);
    return out;
}
static int sq_replay_ddl_obj(SqDb *db, const char *sql, int kind, int order, const char *schema) {
    VM *vm = g_sqvm;
    if (!vm || !sql || !sql[0]) return 0;
    char *qsql = schema ? sq_ddl_qualify_object(sql, schema) : NULL;
    const char *use = qsql ? qsql : sql;
    SqTokList tl; sq_tokenize(use, &tl);
    if (tl.err) { sq_tok_free(&tl); free(qsql); return 0; }
    SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = use; p.pos = 0;
    while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
    int p0 = p.pos;
    SqStmt *ast = sq_parse_stmt(&p);
    int ok = ast && !p.err;
    if (ok) { ast->src_sql = sq_stmt_src_slice(use, &tl, p0, p.pos < tl.n ? p.pos : tl.n - 1); }
    if (ok) { while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p); if (sq_cur(&p)->kind != SQ_TK_EOF) ok = 0; }
    sq_tok_free(&tl);
    if (!ok) { free(qsql); sq_stmt_free(ast); return 0; }
    SqBind b; memset(&b, 0, sizeof(b)); b.allow_bare = 1;
    SqResult res; memset(&res, 0, sizeof(res));
    int saved_open = db->open; db->open = 1;
    int rc = sq_exec_stmt(vm, db, ast, &b, &res, NULL, NULL);
    db->open = saved_open;
    sq_result_free(&res); sq_stmt_free(ast); free(qsql);
    if (!rc || vm_stopped(vm)) {
        if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        return 0;
    }
    if (kind == 1 && db->nviews > 0) { db->views[db->nviews - 1].temp = 0; db->views[db->nviews - 1].order = order; }
    else if (kind == 2 && db->nindexes > 0) { db->indexes[db->nindexes - 1].temp = 0; db->indexes[db->nindexes - 1].order = order; }
    else if (kind == 3 && db->ntriggers > 0) { db->triggers[db->ntriggers - 1].temp = 0; db->triggers[db->ntriggers - 1].order = order; }
    return 1;
}
static void sq_tx_ddl_free_arr(SqTxDdl *arr, int n) {
    if (!arr) return;
    for (int i = 0; i < n; i++) { free(arr[i].sql); free(arr[i].schema); }
    free(arr);
}
static void sq_tx_ddl_clear(SqDb *db) {
    if (!db) return;
    sq_tx_ddl_free_arr(db->txddl, db->ntxddl);
    db->txddl = NULL; db->ntxddl = 0;
}
static void sq_tx_ddl_capture_into(SqDb *db, SqTxDdl **out, int *outn) {
    *out = NULL; *outn = 0;
    if (!db) return;
    int total = db->nviews + db->nindexes + db->ntriggers;
    if (total <= 0) return;
    SqTxDdl *arr = (SqTxDdl *)sq_calloc((size_t)total, sizeof(SqTxDdl));
    int n = 0;
    for (int i = 0; i < db->nviews; i++) {
        SqView *v = &db->views[i];
        if (!v->sql) continue;
        arr[n].sql = xstrdup(v->sql); arr[n].schema = v->temp ? NULL : sq_name_schema_dup(v->name); arr[n].order = v->order; arr[n].temp = v->temp; arr[n].kind = 1; n++;
    }
    for (int i = 0; i < db->nindexes; i++) {
        SqIndex *x = &db->indexes[i];
        if (!x->sql) continue;
        arr[n].sql = xstrdup(x->sql); arr[n].schema = x->temp ? NULL : sq_name_schema_dup(x->name); arr[n].order = x->order; arr[n].temp = x->temp; arr[n].kind = 2; n++;
    }
    for (int i = 0; i < db->ntriggers; i++) {
        SqTrigger *x = &db->triggers[i];
        if (!x->sql) continue;
        arr[n].sql = xstrdup(x->sql); arr[n].schema = x->temp ? NULL : sq_name_schema_dup(x->name); arr[n].order = x->order; arr[n].temp = x->temp; arr[n].kind = 3; n++;
    }
    /* stable insertion sort by original DDL order; views stay replayable before triggers */
    for (int i = 1; i < n; i++) {
        SqTxDdl key = arr[i];
        int j = i - 1;
        while (j >= 0 && arr[j].order > key.order) { arr[j + 1] = arr[j]; j--; }
        arr[j + 1] = key;
    }
    *out = arr; *outn = n;
}
static void sq_tx_ddl_capture(SqDb *db) {
    if (!db) return;
    sq_tx_ddl_clear(db);
    sq_tx_ddl_capture_into(db, &db->txddl, &db->ntxddl);
}
static void sq_tx_ddl_restore_from(SqDb *db, SqTxDdl *saved, int saved_n, int saved_seq, int saved_ver) {
    if (!db) return;
    sq_db_clear_views(db);
    sq_db_clear_indexes(db);
    sq_db_clear_triggers(db);
    db->schema_seq = saved_seq;
    db->schema_version = saved_ver;
    db->master_active = 0;
    int old_loading = db->loading;
    db->loading = 1;
    VM *rvm = g_sqvm;
    int s_throwing = rvm ? rvm->throwing : 0;
    int s_failed = rvm ? rvm->failed : 0;
    Value s_thrown = rvm ? rvm->thrown : v_undef();
    if (rvm) { rvm->throwing = 0; rvm->failed = 0; rvm->thrown = v_undef(); }
    for (int i = 0; i < saved_n; i++) {
        SqTxDdl *e = &saved[i];
        if (!e->sql || !e->sql[0]) continue;
        if (!sq_replay_ddl_obj(db, e->sql, e->kind, e->order, e->schema)) continue;
        if (e->kind == 1 && db->nviews > 0) { db->views[db->nviews - 1].temp = e->temp; db->views[db->nviews - 1].order = e->order; }
        else if (e->kind == 2 && db->nindexes > 0) { db->indexes[db->nindexes - 1].temp = e->temp; db->indexes[db->nindexes - 1].order = e->order; }
        else if (e->kind == 3 && db->ntriggers > 0) { db->triggers[db->ntriggers - 1].temp = e->temp; db->triggers[db->ntriggers - 1].order = e->order; }
    }
    if (rvm) { rvm->throwing = s_throwing; rvm->failed = s_failed; rvm->thrown = s_thrown; }
    db->loading = old_loading;
    db->schema_seq = saved_seq;
    db->schema_version = saved_ver;
}
static void sq_tx_ddl_restore(SqDb *db) {
    if (!db) return;
    int saved_seq = db->tx_schema_seq, saved_ver = db->tx_schema_version;
    SqTxDdl *saved = db->txddl;
    int saved_n = db->ntxddl;
    db->txddl = NULL; db->ntxddl = 0;
    sq_tx_ddl_restore_from(db, saved, saved_n, saved_seq, saved_ver);
    sq_tx_ddl_free_arr(saved, saved_n);
}
static void sq_savepoints_clear(SqDb *db) {
    if (!db) return;
    for (int i = 0; i < db->nsavepoints; i++) {
        SqSavepoint *sp = &db->savepoints[i];
        free(sp->name);
        sq_tables_free(sp->tables, sp->ntables);
        sq_tx_ddl_free_arr(sp->ddl, sp->nddl);
        free(sp->vers);
    }
    free(db->savepoints);
    db->savepoints = NULL; db->nsavepoints = 0; db->savecap = 0;
    db->tx_implicit_sp = 0;
}
static void sq_savepoint_push(SqDb *db, const char *name) {
    if (!db || !name) return;
    if (db->nsavepoints + 1 > db->savecap) {
        db->savecap = db->savecap ? db->savecap * 2 : 4;
        db->savepoints = (SqSavepoint *)xrealloc(db->savepoints, sizeof(SqSavepoint) * (size_t)db->savecap);
    }
    SqSavepoint *sp = &db->savepoints[db->nsavepoints++];
    memset(sp, 0, sizeof(*sp));
    sp->name = xstrdup(name);
    sp->tables = sq_tables_clone(db->tables, db->ntables);
    sp->ntables = db->ntables;
    sq_tx_ddl_capture_into(db, &sp->ddl, &sp->nddl);
    sp->schema_seq = db->schema_seq;
    sp->schema_version = db->schema_version;
    sp->user_version = db->user_version;
    sp->application_id = db->application_id;
    sp->temp_schema_version = db->temp_schema_version;
    sp->temp_user_version = db->temp_user_version;
    sp->temp_application_id = db->temp_application_id;
    sq_schema_vers_capture(db, &sp->vers, &sp->nvers);
}
static void sq_savepoint_restore_to(SqDb *db, int idx) {
    if (!db || idx < 0 || idx >= db->nsavepoints) return;
    SqSavepoint *sp = &db->savepoints[idx];
    SqTable **nt = sq_tables_clone(sp->tables, sp->ntables);
    int nn = sp->ntables;
    sq_tables_free(db->tables, db->ntables);
    db->tables = nt; db->ntables = nn; db->cap = nn;
    sq_tx_ddl_restore_from(db, sp->ddl, sp->nddl, sp->schema_seq, sp->schema_version);
    db->user_version = sp->user_version;
    db->application_id = sp->application_id;
    db->temp_schema_version = sp->temp_schema_version;
    db->temp_user_version = sp->temp_user_version;
    db->temp_application_id = sp->temp_application_id;
    sq_schema_vers_restore(db, sp->vers, sp->nvers);
    for (int i = db->nsavepoints - 1; i > idx; i--) {
        SqSavepoint *q = &db->savepoints[i];
        free(q->name);
        sq_tables_free(q->tables, q->ntables);
        sq_tx_ddl_free_arr(q->ddl, q->nddl);
        free(q->vers);
    }
    db->nsavepoints = idx + 1;
}

static int sq_stmt_args_bind(VM *vm, SqStatement *st, int argc, Value *argv, SqBind *b) {
    memset(b, 0, sizeof(*b));
    b->allow_bare = st->allow_bare; b->allow_unknown = st->allow_unknown; b->read_bigints = st->read_bigints;
    if (argc <= 0) return 1;
    Obj *o = argv[0].t == V_OBJ ? argv[0].u.o : NULL;
    int plain_obj = o && o->type == OBJ_OBJECT && o->ta_kind == 0 && !o->is_arraybuffer && !o->is_dataview && !obj_has(o, "__bigint");
    if (plain_obj) {
        b->named = 1; b->obj = o; b->argc = argc; b->argv = argv;
        if (argc > 1) {
            sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "Provided value cannot be bound to SQLite parameter 2.");
            return 0;
        }
    } else {
        if (argc > st->max_param) {
            sq_throw_code(vm, "Error", "ERR_SQLITE_ERROR", "column index out of range");
            return 0;
        }
        b->argc = argc; b->argv = argv; b->pos = 0;
    }
    (void)vm;
    return 1;
}
static Value sq_run_stmt_mode(VM *vm, Value thisv, int argc, Value *argv, int mode) {
    SqStatement *st = sq_stmt_get(thisv, NULL);
    if (!st) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
    SqDb *db = (st->db_id >= 1 && st->db_id <= g_sqdb_count) ? g_sqdb[st->db_id - 1] : NULL;
    if (!db || !db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return v_undef(); }
    sq_fts_reset_query();
    if (mode >= 15126 && mode <= 15129) {
        const char *an = mode == 15126 ? "allowBareNamedParameters" : mode == 15127 ? "enabled" : mode == 15128 ? "readBigInts" : "returnArrays";
        if (argc < 1 || argv[0].t != V_BOOL) {
            char em[160]; snprintf(em, sizeof(em), "The \"%s\" argument must be a boolean.", an);
            sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", em);
            return v_undef();
        }
        int val = argv[0].u.b ? 1 : 0;
        if (mode == 15126) st->allow_bare = val;
        else if (mode == 15127) st->allow_unknown = val;
        else if (mode == 15128) st->read_bigints = val;
        else st->return_arrays = val;
        return v_undef();
    }
    if (mode == 15125) { /* columns */
        Obj *arr = obj_new(OBJ_ARRAY);
        if (!st->ast) return v_obj(arr);
        if (st->ast->kind == ST_SELECT) {
            SqBind b; memset(&b, 0, sizeof(b)); b.allow_bare = 1;
            SqResult res; memset(&res, 0, sizeof(res));
            if (!sq_exec_stmt(vm, db, st->ast, &b, &res, NULL, NULL)) { sq_result_free(&res); return v_undef(); }
            for (int i = 0; i < res.ncol; i++) {
                Obj *c = obj_new(OBJ_OBJECT); c->proto = NULL; c->proto_is_null_explicit = 1;
                obj_set(c, "column", res.columns[i] ? v_str(res.columns[i]) : v_null());
                obj_set(c, "database", (res.databases && res.databases[i]) ? v_str(res.databases[i]) : (res.columns[i] ? v_str("main") : v_null()));
                obj_set(c, "name", v_str(res.names[i] ? res.names[i] : ""));
                obj_set(c, "table", res.tables[i] ? v_str(res.tables[i]) : v_null());
                obj_set(c, "type", res.types[i] ? v_str(res.types[i]) : v_null());
                array_push_raw(arr, v_obj(c));
            }
            sq_result_free(&res);
            return v_obj(arr);
        }
        if (st->ast->kind == ST_PRAGMA) {
            SqBind b; memset(&b, 0, sizeof(b)); b.allow_bare = 1;
            SqResult res; memset(&res, 0, sizeof(res));
            if (!sq_exec_stmt(vm, db, st->ast, &b, &res, NULL, NULL)) { sq_result_free(&res); return v_undef(); }
            for (int i = 0; i < res.ncol; i++) {
                Obj *c = obj_new(OBJ_OBJECT); c->proto = NULL; c->proto_is_null_explicit = 1;
                obj_set(c, "column", v_null());
                obj_set(c, "database", v_null());
                obj_set(c, "name", v_str(res.names[i] ? res.names[i] : ""));
                obj_set(c, "table", v_null());
                obj_set(c, "type", v_null());
                array_push_raw(arr, v_obj(c));
            }
            sq_result_free(&res);
            return v_obj(arr);
        }
        if ((st->ast->kind == ST_INSERT || st->ast->kind == ST_UPDATE || st->ast->kind == ST_DELETE) &&
            st->ast->returning && st->ast->table) {
            SqTable *t = sq_find_table(db, st->ast->table);
            if (t) {
                const char *dbname = t->temp ? "temp" : "main";
                for (int i = 0; i < st->ast->nitems; i++) {
                    SqSelItem *it = &st->ast->items[i];
                    SqExpr *e = it->e;
                    if (e && e->kind == EX_STAR) {
                        for (int ci = 0; ci < t->ncol; ci++) {
                            Obj *c = obj_new(OBJ_OBJECT); c->proto = NULL; c->proto_is_null_explicit = 1;
                            const char *cn = t->cols[ci].name ? t->cols[ci].name : "";
                            obj_set(c, "column", v_str(cn));
                            obj_set(c, "database", v_str(dbname));
                            obj_set(c, "name", v_str(cn));
                            obj_set(c, "table", v_str(t->name ? t->name : ""));
                            obj_set(c, "type", (t->cols[ci].type && t->cols[ci].type[0]) ? v_str(t->cols[ci].type) : v_null());
                            array_push_raw(arr, v_obj(c));
                        }
                        continue;
                    }
                    char *nm = NULL; int ci = -1, pseudo = 0;
                    int alias_set = (it->alias && it->alias[0]);
                    if (alias_set) nm = xstrdup(it->alias);
                    if (e && e->kind == EX_COL && e->name) {
                        ci = sq_table_col(t, e->name);
                        if (ci < 0 && !t->wr && sq_is_rowid_name(e->name)) {
                            int ac = sq_rowid_alias_col(t);
                            if (ac >= 0) {
                                ci = ac;
                                if (!nm) nm = xstrdup(t->cols[ac].name ? t->cols[ac].name : e->name);
                            } else {
                                pseudo = 1;
                                if (!nm) nm = xstrdup("rowid");
                            }
                        } else if (ci >= 0 && !nm) nm = xstrdup(e->name);
                    }
                    if (!nm) nm = sq_expr_label(e, it->alias);
                    Obj *c = obj_new(OBJ_OBJECT); c->proto = NULL; c->proto_is_null_explicit = 1;
                    if (pseudo) {
                        obj_set(c, "column", v_str("rowid"));
                        obj_set(c, "database", v_str(dbname));
                        obj_set(c, "name", v_str(nm));
                        obj_set(c, "table", v_str(t->name ? t->name : ""));
                        obj_set(c, "type", v_str("INTEGER"));
                    } else if (ci >= 0 && ci < t->ncol) {
                        obj_set(c, "column", v_str(t->cols[ci].name ? t->cols[ci].name : ""));
                        obj_set(c, "database", v_str(dbname));
                        obj_set(c, "name", v_str(nm));
                        obj_set(c, "table", v_str(t->name ? t->name : ""));
                        obj_set(c, "type", (t->cols[ci].type && t->cols[ci].type[0]) ? v_str(t->cols[ci].type) : v_null());
                    } else {
                        obj_set(c, "column", v_null());
                        obj_set(c, "database", v_null());
                        obj_set(c, "name", v_str(nm));
                        obj_set(c, "table", v_null());
                        obj_set(c, "type", v_null());
                    }
                    free(nm);
                    array_push_raw(arr, v_obj(c));
                }
            }
        }
        return v_obj(arr);
    }
    SqBind bind;
    if (!sq_stmt_args_bind(vm, st, argc, argv, &bind)) return v_undef();
    char *exp = sq_expand_sql(vm, st->sql, &bind);
    if (thisv.t == V_OBJ && thisv.u.o) obj_set(thisv.u.o, "expandedSQL", v_str(exp));
    free(exp);
    bind.pos = 0; bind.nused = 0;
    SqResult res; memset(&res, 0, sizeof(res));
    long long changes = 0, lastid = 0;
    int ok = sq_exec_stmt(vm, db, st->ast, &bind, &res, &changes, &lastid);
    if (ok) ok = sq_bind_finish(vm, &bind);
    sq_bind_clear(&bind);
    if (!ok) { sq_result_free(&res); return v_undef(); }
    Value out = v_undef();
    if (mode == 15122) { /* all */
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < res.nrow; i++) {
            Obj *ro = sq_row_to_js(vm, st, &res, i);
            if (!ro || vm_stopped(vm)) { arr = NULL; break; }
            array_push_raw(arr, v_obj(ro));
        }
        if (arr && !vm_stopped(vm)) out = v_obj(arr);
    } else if (mode == 15123) { /* get */
        if (res.nrow > 0) {
            Obj *ro = sq_row_to_js(vm, st, &res, 0);
            if (ro && !vm_stopped(vm)) out = v_obj(ro);
        }
    } else if (mode == 15121) { /* iterate */
        Obj *arr = obj_new(OBJ_ARRAY);
        for (int i = 0; i < res.nrow; i++) {
            Obj *ro = sq_row_to_js(vm, st, &res, i);
            if (!ro || vm_stopped(vm)) { arr = NULL; break; }
            array_push_raw(arr, v_obj(ro));
        }
        if (arr && !vm_stopped(vm)) out = sq_make_iter(vm, arr);
    } else if (mode == 15124) { /* run */
        Obj *o = obj_new(OBJ_OBJECT); o->proto = vm->object_proto;
        obj_set(o, "lastInsertRowid", st->read_bigints ? bigint_from_cstr(vm, "0", NULL) : v_num((double)db->last_insert_rowid));
        if (st->read_bigints) { char b[64]; snprintf(b, sizeof(b), "%lld", db->last_insert_rowid); obj_set(o, "lastInsertRowid", bigint_from_cstr(vm, b, NULL)); }
        obj_set(o, "changes", st->read_bigints ? bigint_from_cstr(vm, "0", NULL) : v_num((double)db->last_changes));
        if (st->read_bigints) { char b[64]; snprintf(b, sizeof(b), "%lld", db->last_changes); obj_set(o, "changes", bigint_from_cstr(vm, b, NULL)); }
        out = v_obj(o);
    }
    sq_result_free(&res);
    return out;
}
static Obj *sq_db_proto_get(VM *vm);
static Obj *sq_stmt_proto_get(VM *vm);
static int sq_backup_main_obj(const char *name, int temp, const char *sql) {
    return name && sql && !temp && !strchr(name, '.');
}
static void sq_backup_shallow_free(SqDb *tmp) {
    if (tmp->tables) sq_tables_free(tmp->tables, tmp->ntables);
    for (int i = 0; i < tmp->nviews; i++) { free(tmp->views[i].name); free(tmp->views[i].sql); }
    free(tmp->views);
    for (int i = 0; i < tmp->nindexes; i++) { free(tmp->indexes[i].name); free(tmp->indexes[i].sql); }
    free(tmp->indexes);
    for (int i = 0; i < tmp->ntriggers; i++) { free(tmp->triggers[i].name); free(tmp->triggers[i].sql); }
    free(tmp->triggers);
    memset(tmp, 0, sizeof(*tmp));
}
static void sq_backup_prepare(SqDb *tmp, SqDb *src, const char *path) {
    memset(tmp, 0, sizeof(*tmp));
    tmp->path = (char *)path; tmp->open = 1;
    tmp->tables = sq_tables_clone(src->tables, src->ntables); tmp->ntables = src->ntables; tmp->cap = src->ntables;
    tmp->schema_seq = src->schema_seq; tmp->schema_version = src->schema_version;
    tmp->user_version = src->user_version; tmp->application_id = src->application_id;
    snprintf(tmp->journal_mode, sizeof(tmp->journal_mode), "%s", src->journal_mode);
    int nv = 0, ni = 0, ntr = 0;
    for (int i = 0; i < src->nviews; i++) if (sq_backup_main_obj(src->views[i].name, src->views[i].temp, src->views[i].sql)) nv++;
    for (int i = 0; i < src->nindexes; i++) if (sq_backup_main_obj(src->indexes[i].name, src->indexes[i].temp, src->indexes[i].sql)) ni++;
    for (int i = 0; i < src->ntriggers; i++) if (sq_backup_main_obj(src->triggers[i].name, src->triggers[i].temp, src->triggers[i].sql)) ntr++;
    tmp->views = nv ? (SqView *)sq_calloc((size_t)nv, sizeof(SqView)) : NULL; tmp->viewcap = nv;
    for (int i = 0; i < src->nviews; i++) {
        SqView *v = &src->views[i];
        if (!sq_backup_main_obj(v->name, v->temp, v->sql)) continue;
        SqView *d = &tmp->views[tmp->nviews++];
        d->name = xstrdup(v->name); d->sql = xstrdup(v->sql); d->order = v->order;
    }
    tmp->indexes = ni ? (SqIndex *)sq_calloc((size_t)ni, sizeof(SqIndex)) : NULL; tmp->indexcap = ni;
    for (int i = 0; i < src->nindexes; i++) {
        SqIndex *x = &src->indexes[i];
        if (!sq_backup_main_obj(x->name, x->temp, x->sql)) continue;
        SqIndex *d = &tmp->indexes[tmp->nindexes++];
        d->name = xstrdup(x->name); d->sql = xstrdup(x->sql); d->order = x->order;
    }
    tmp->triggers = ntr ? (SqTrigger *)sq_calloc((size_t)ntr, sizeof(SqTrigger)) : NULL; tmp->triggercap = ntr;
    for (int i = 0; i < src->ntriggers; i++) {
        SqTrigger *x = &src->triggers[i];
        if (!sq_backup_main_obj(x->name, x->temp, x->sql)) continue;
        SqTrigger *d = &tmp->triggers[tmp->ntriggers++];
        d->name = xstrdup(x->name); d->sql = xstrdup(x->sql); d->order = x->order;
    }
}

/* ---------- SQLite session / changeset / patchset support (node:sqlite) ---------- */
typedef struct SqSession {
    SqDb *db;
    int closed;
    SqTable **base;
    int nbase;
    char **order;
    int norder, ordercap;
} SqSession;
static SqSession *g_sqsess[128];
static int g_sqsess_n = 0;
static Obj *g_sqsess_proto = NULL;
static Value g_sqsess_ctor = { V_UNDEF };
static Obj *sq_sess_proto_get(VM *vm);
static SqSession *sq_sess_get_this(Value thisv);

static void sqcs_put_be64(Buf *b, uint64_t u) {
    for (int i = 7; i >= 0; i--) buf_putc(b, (char)((u >> (i * 8)) & 0xffu));
}
static void sqcs_put_varint(Buf *b, uint64_t v) {
    if (v <= 0x7fULL) { buf_putc(b, (char)v); return; }
    if (v <= 0x00ffffffffffffffULL) {
        unsigned char t[10]; int n = 0;
        do { t[n++] = (unsigned char)(v & 0x7fULL); v >>= 7; } while (v);
        for (int i = n - 1; i >= 0; i--) buf_putc(b, (char)(i ? (t[i] | 0x80u) : t[i]));
        return;
    }
    unsigned char a[9];
    a[8] = (unsigned char)(v & 0xffULL); v >>= 8;
    for (int i = 7; i >= 0; i--) { a[i] = (unsigned char)((v & 0x7fULL) | 0x80u); v >>= 7; }
    for (int i = 0; i < 9; i++) buf_putc(b, (char)a[i]);
}
static int sqcs_get_varint(const unsigned char *d, size_t n, size_t *pos, uint64_t *out) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        if (*pos >= n) return 0;
        unsigned char c = d[(*pos)++];
        v = (v << 7) | (uint64_t)(c & 0x7fu);
        if (!(c & 0x80u)) { *out = v; return 1; }
    }
    if (*pos >= n) return 0;
    unsigned char c = d[(*pos)++];
    v = (v << 8) | (uint64_t)c;
    *out = v;
    return 1;
}
static int sqcs_val_same(const SqVal *a, const SqVal *b) {
    if (!a || !b) return a == b;
    if (a->t != b->t) return 0;
    switch (a->t) {
        case SQ_NULL: return 1;
        case SQ_INT: return a->i == b->i;
        case SQ_REAL: { uint64_t x, y; memcpy(&x, &a->r, 8); memcpy(&y, &b->r, 8); return x == y; }
        case SQ_TEXT: return a->len == b->len && (a->len <= 0 || memcmp(a->s ? a->s : "", b->s ? b->s : "", (size_t)a->len) == 0);
        case SQ_BLOB: return a->len == b->len && (a->len <= 0 || memcmp(a->b ? a->b : (const unsigned char *)"", b->b ? b->b : (const unsigned char *)"", (size_t)a->len) == 0);
    }
    return 0;
}
static void sqcs_put_val(Buf *b, const SqVal *v) {
    if (!v || v->t < 0) { buf_putc(b, 0); return; }
    if (v->t == SQ_NULL) { buf_putc(b, 5); return; }
    if (v->t == SQ_INT) { buf_putc(b, 1); sqcs_put_be64(b, (uint64_t)v->i); return; }
    if (v->t == SQ_REAL) { uint64_t u; memcpy(&u, &v->r, 8); buf_putc(b, 2); sqcs_put_be64(b, u); return; }
    if (v->t == SQ_TEXT) {
        buf_putc(b, 3); int len = v->len > 0 ? v->len : 0;
        sqcs_put_varint(b, (uint64_t)len);
        if (len > 0 && v->s) buf_append_n(b, v->s, (size_t)len);
        return;
    }
    if (v->t == SQ_BLOB) {
        buf_putc(b, 4); int len = v->len > 0 ? v->len : 0;
        sqcs_put_varint(b, (uint64_t)len);
        if (len > 0 && v->b) buf_append_n(b, (const char *)v->b, (size_t)len);
        return;
    }
    buf_putc(b, 5);
}
static int sqcs_get_val(const unsigned char *d, size_t n, size_t *pos, SqVal *out) {
    memset(out, 0, sizeof(*out)); out->t = -1;
    uint64_t tag = 0;
    if (!sqcs_get_varint(d, n, pos, &tag)) return 0;
    if (tag == 0) { out->t = -1; return 1; }
    if (tag == 5) { sqval_null(out); return 1; }
    if (tag == 1) {
        if (*pos + 8 > n) return 0;
        uint64_t u = 0;
        for (int i = 0; i < 8; i++) u = (u << 8) | (uint64_t)d[(*pos)++];
        sqval_int(out, (long long)(int64_t)u);
        return 1;
    }
    if (tag == 2) {
        if (*pos + 8 > n) return 0;
        uint64_t u = 0;
        for (int i = 0; i < 8; i++) u = (u << 8) | (uint64_t)d[(*pos)++];
        double r; memcpy(&r, &u, 8);
        sqval_real(out, r);
        return 1;
    }
    if (tag == 3 || tag == 4) {
        uint64_t len = 0;
        if (!sqcs_get_varint(d, n, pos, &len)) return 0;
        if (len > 0x7fffffffULL || len > (uint64_t)(n - *pos)) return 0;
        if (tag == 3) sqval_text(out, (const char *)(d + *pos), (int)len);
        else sqval_blob(out, d + *pos, (int)len);
        *pos += (size_t)len;
        return 1;
    }
    return 0;
}
static int sq_sess_same_pk_rows(SqTable *t, const SqRow *a, const SqRow *b) {
    if (!a || !b) return 0;
    for (int ci = 0; ci < t->ncol; ci++) {
        if (sq_table_pk_ord(t, ci) <= 0) continue;
        int isn = 0;
        int c = sqval_cmp_coll(&a->vals[ci], &b->vals[ci], &isn, t->cols[ci].coll);
        if (isn) { if (a->vals[ci].t != b->vals[ci].t) return 0; }
        else if (c != 0) return 0;
    }
    return 1;
}
static int sq_sess_rows_differ(SqTable *t, const SqRow *a, const SqRow *b) {
    for (int ci = 0; ci < t->ncol; ci++) if (!sqcs_val_same(&a->vals[ci], &b->vals[ci])) return 1;
    return 0;
}
typedef struct { int op; const SqRow *oldr; const SqRow *newr; } SqSessRec;
static const SqRow *sq_sess_sort_row(const SqSessRec *r) {
    if (r->oldr) return r->oldr;
    return r->newr;
}
static int sq_sess_rec_cmp(SqTable *t, const SqSessRec *a, const SqSessRec *b) {
    const SqRow *ra = sq_sess_sort_row(a);
    const SqRow *rb = sq_sess_sort_row(b);
    if (!ra || !rb) return ra ? -1 : (rb ? 1 : 0);
    for (int ord = 1; ord <= t->ncol + 2; ord++) {
        int ci = -1;
        for (int i = 0; i < t->ncol; i++) if (sq_table_pk_ord(t, i) == ord) { ci = i; break; }
        if (ci < 0) break;
        int isn = 0;
        int c = sqval_cmp_coll(&ra->vals[ci], &rb->vals[ci], &isn, t->cols[ci].coll);
        if (isn) c = ra->vals[ci].t == SQ_NULL ? (rb->vals[ci].t == SQ_NULL ? 0 : -1) : 1;
        if (c) return t->cols[ci].pk_desc ? -c : c;
    }
    if (a->op != b->op) {
        if (a->op == 0x09 && b->op == 0x12) return -1;
        if (a->op == 0x12 && b->op == 0x09) return 1;
    }
    return 0;
}
static int sq_sess_nonpk_same(SqTable *t, const SqRow *a, const SqRow *b) {
    for (int ci = 0; ci < t->ncol; ci++) {
        if (sq_table_pk_ord(t, ci) > 0) continue;
        if (!sqcs_val_same(&a->vals[ci], &b->vals[ci])) return 0;
    }
    return 1;
}
static void sq_sess_add_rec(SqSessRec **rs, int *n, int *cap, int op, const SqRow *oldr, const SqRow *newr) {
    if (*n + 1 > *cap) { *cap = *cap ? *cap * 2 : 4; *rs = (SqSessRec *)xrealloc(*rs, sizeof(SqSessRec) * (size_t)*cap); }
    (*rs)[*n].op = op; (*rs)[*n].oldr = oldr; (*rs)[*n].newr = newr; (*n)++;
}
static void sq_sess_collect(SqTable *old, SqTable *cur, SqSessRec **out, int *nout) {
    *out = NULL; *nout = 0;
    if (!cur || (old && old->ncol != cur->ncol)) return;
    int oldn = old ? old->nrow : 0;
    int n = 0, cap = 4;
    SqSessRec *rs = (SqSessRec *)xmalloc(sizeof(SqSessRec) * (size_t)cap);
    char *om = (char *)sq_calloc((size_t)(oldn ? oldn : 1), 1);
    char *cm = (char *)sq_calloc((size_t)(cur->nrow ? cur->nrow : 1), 1);
    for (int i = 0; i < cur->nrow; i++) {
        const SqRow *nrow = cur->rows[i];
        for (int j = 0; j < oldn; j++) {
            if (sq_sess_same_pk_rows(cur, old->rows[j], nrow)) {
                om[j] = 1; cm[i] = 1;
                if (sq_sess_rows_differ(cur, old->rows[j], nrow))
                    sq_sess_add_rec(&rs, &n, &cap, 0x17, old->rows[j], nrow);
                break;
            }
        }
    }
    for (int j = 0; j < oldn; j++) {
        if (om[j]) continue;
        for (int i = 0; i < cur->nrow; i++) {
            if (cm[i]) continue;
            if (sq_sess_nonpk_same(cur, old->rows[j], cur->rows[i])) {
                om[j] = 1; cm[i] = 1;
                sq_sess_add_rec(&rs, &n, &cap, 0x09, old->rows[j], NULL);
                sq_sess_add_rec(&rs, &n, &cap, 0x12, old->rows[j], cur->rows[i]);
                break;
            }
        }
    }
    /* A PK-changing UPDATE that also changes a non-PK column leaves one old
     * and one new row unmatched.  SQLite still emits DELETE(old)+INSERT(new)
     * in that order; pair the sole remaining rows so sorting keeps the pair
     * adjacent with DELETE first. */
    {
        int ro = 0, rn = 0, lo = -1, ln = -1;
        for (int j = 0; j < oldn; j++) if (!om[j]) { ro++; lo = j; }
        for (int i = 0; i < cur->nrow; i++) if (!cm[i]) { rn++; ln = i; }
        if (ro == 1 && rn == 1 && lo >= 0 && ln >= 0) {
            om[lo] = 1; cm[ln] = 1;
            sq_sess_add_rec(&rs, &n, &cap, 0x09, old->rows[lo], NULL);
            sq_sess_add_rec(&rs, &n, &cap, 0x12, old->rows[lo], cur->rows[ln]);
        }
    }
    for (int j = 0; j < oldn; j++) if (!om[j]) sq_sess_add_rec(&rs, &n, &cap, 0x09, old->rows[j], NULL);
    for (int i = 0; i < cur->nrow; i++) if (!cm[i]) sq_sess_add_rec(&rs, &n, &cap, 0x12, NULL, cur->rows[i]);
    free(om); free(cm);
    for (int i = 1; i < n; i++) {
        SqSessRec key = rs[i]; int j = i - 1;
        while (j >= 0 && sq_sess_rec_cmp(cur, &rs[j], &key) > 0) { rs[j + 1] = rs[j]; j--; }
        rs[j + 1] = key;
    }
    *out = rs; *nout = n;
}
static void sq_sess_order_add(SqSession *ss, const char *name) {
    if (!ss || !name) return;
    for (int i = 0; i < ss->norder; i++) if (!strcmp(ss->order[i], name)) return;
    if (ss->norder + 1 > ss->ordercap) {
        ss->ordercap = ss->ordercap ? ss->ordercap * 2 : 8;
        ss->order = (char **)xrealloc(ss->order, sizeof(char *) * (size_t)ss->ordercap);
    }
    ss->order[ss->norder++] = xstrdup(name);
}
static void sq_sess_note_stmt(SqDb *db, SqTable **snap, int nsnap) {
    if (!db || g_sqsess_n <= 0) return;
    for (int si = 0; si < g_sqsess_n; si++) {
        SqSession *ss = g_sqsess[si];
        if (!ss || ss->closed || ss->db != db) continue;
        for (int ti = 0; ti < db->ntables; ti++) {
            SqTable *t = db->tables[ti];
            if (!t || !t->name || t->temp || strchr(t->name, '.') || !strncmp(t->name, "sqlite_", 7)) continue;
            int haspk = 0;
            for (int ci = 0; ci < t->ncol; ci++) if (sq_table_pk_ord(t, ci) > 0) { haspk = 1; break; }
            if (!haspk) continue;
            SqTable *old = NULL;
            for (int i = 0; i < nsnap; i++) if (snap[i] && snap[i]->name && !strcmp(snap[i]->name, t->name)) { old = snap[i]; break; }
            if (!old) { if (t->nrow > 0) sq_sess_order_add(ss, t->name); continue; }
            SqSessRec *rs = NULL; int nr = 0;
            sq_sess_collect(old, t, &rs, &nr);
            free(rs);
            if (nr > 0) sq_sess_order_add(ss, t->name);
        }
    }
}
static void sq_sess_emit_table(Buf *b, SqTable *t, const char *name, int patch, const SqSessRec *rs, int nr) {
    if (nr <= 0) return;
    buf_putc(b, patch ? 'P' : 'T');
    sqcs_put_varint(b, (uint64_t)t->ncol);
    for (int i = 0; i < t->ncol; i++) buf_putc(b, (char)(sq_table_pk_ord(t, i) & 0xff));
    if (name) buf_append(b, name);
    buf_putc(b, 0);
    for (int k = 0; k < nr; k++) {
        const SqSessRec *rc = &rs[k];
        if (rc->op == 0x12) {
            buf_putc(b, 0x12); buf_putc(b, 0);
            for (int i = 0; i < t->ncol; i++) sqcs_put_val(b, &rc->newr->vals[i]);
        } else if (rc->op == 0x09) {
            buf_putc(b, 0x09); buf_putc(b, 0);
            for (int i = 0; i < t->ncol; i++) {
                if (patch && sq_table_pk_ord(t, i) <= 0) continue;
                sqcs_put_val(b, &rc->oldr->vals[i]);
            }
        } else if (rc->op == 0x17) {
            buf_putc(b, 0x17); buf_putc(b, 0);
            if (!patch) {
                for (int i = 0; i < t->ncol; i++) {
                    if (sq_table_pk_ord(t, i) > 0 || !sqcs_val_same(&rc->oldr->vals[i], &rc->newr->vals[i]))
                        sqcs_put_val(b, &rc->oldr->vals[i]);
                    else buf_putc(b, 0);
                }
                for (int i = 0; i < t->ncol; i++) {
                    if (sq_table_pk_ord(t, i) > 0 || sqcs_val_same(&rc->oldr->vals[i], &rc->newr->vals[i])) buf_putc(b, 0);
                    else sqcs_put_val(b, &rc->newr->vals[i]);
                }
            } else {
                for (int i = 0; i < t->ncol; i++) {
                    if (sq_table_pk_ord(t, i) > 0 || !sqcs_val_same(&rc->oldr->vals[i], &rc->newr->vals[i]))
                        sqcs_put_val(b, &rc->newr->vals[i]);
                    else buf_putc(b, 0);
                }
            }
        }
    }
}
static SqTable *sq_sess_find_base(SqSession *ss, const char *name) {
    if (!ss || !name) return NULL;
    for (int i = 0; i < ss->nbase; i++) {
        SqTable *t = ss->base[i];
        if (t && t->name && !strcmp(t->name, name)) return t;
    }
    return NULL;
}
static Value sq_sess_serialize(VM *vm, SqSession *ss, int patch) {
    Buf buf; buf_init(&buf);
    SqDb *db = ss->db;
    if (db && db->open) {
        int pass;
        for (pass = 0; pass < 2; pass++) {
            int limit = pass == 0 ? ss->norder : db->ntables;
            for (int oi = 0; oi < limit; oi++) {
                const char *want = pass == 0 ? ss->order[oi] : NULL;
                SqTable *t = NULL;
                if (pass == 0) {
                    for (int ti = 0; ti < db->ntables; ti++) if (db->tables[ti] && db->tables[ti]->name && !strcmp(db->tables[ti]->name, want)) { t = db->tables[ti]; break; }
                    if (!t) continue;
                } else {
                    t = db->tables[oi];
                    int in_order = 0;
                    if (t && t->name) for (int k = 0; k < ss->norder; k++) if (ss->order[k] && !strcmp(ss->order[k], t->name)) { in_order = 1; break; }
                    if (in_order) continue;
                }
                if (!t || !t->name) continue;
                if (t->temp || strchr(t->name, '.') || !strncmp(t->name, "sqlite_", 7)) continue;
                int haspk = 0;
                for (int ci = 0; ci < t->ncol; ci++) if (sq_table_pk_ord(t, ci) > 0) { haspk = 1; break; }
                if (!haspk) continue;
                SqTable *old = sq_sess_find_base(ss, t->name);
                SqSessRec *rs = NULL; int nr = 0;
                sq_sess_collect(old, t, &rs, &nr);
                sq_sess_emit_table(&buf, t, t->name, patch, rs, nr);
                free(rs);
            }
        }
    }
    Value out = cs_ta_from_buf(vm, (const unsigned char *)(buf.data ? buf.data : ""), buf.len);
    free(buf.data);
    return out;
}


static void sqcs_vfree_arr(SqVal *a, int n) {
    if (!a) return;
    for (int i = 0; i < n; i++) sqval_free(&a[i]);
    free(a);
}
static int sq_apply_val_eq(const SqVal *a, const SqVal *b) {
    if (a->t == SQ_NULL || b->t == SQ_NULL) return a->t == b->t;
    int isn = 0;
    int c = sqval_cmp_coll(a, b, &isn, NULL);
    return !isn && c == 0;
}
static int sq_apply_find_pk(SqTable *t, const SqVal *key) {
    for (int ci = 0; ci < t->ncol; ci++) if (sq_table_pk_ord(t, ci) > 0 && key[ci].t < 0) return -1;
    for (int r = 0; r < t->nrow; r++) {
        SqRow *row = t->rows[r]; if (!row) continue;
        int same = 1;
        for (int ci = 0; ci < t->ncol; ci++) {
            if (sq_table_pk_ord(t, ci) <= 0) continue;
            if (!sq_apply_val_eq(&key[ci], &row->vals[ci])) { same = 0; break; }
        }
        if (same) return r;
    }
    return -1;
}
static int sq_apply_row_matches_old(SqTable *t, const SqRow *row, const SqVal *oldv) {
    if (!oldv) return 1;
    for (int i = 0; i < t->ncol; i++) {
        if (oldv[i].t < 0) continue;
        if (!sq_apply_val_eq(&oldv[i], &row->vals[i])) return 0;
    }
    return 1;
}
static SqRow *sq_apply_put_row(SqTable *t, const SqVal *vals, long long rid_pref) {
    SqRow *r = sq_row_new(t->ncol);
    for (int i = 0; i < t->ncol; i++) sqval_copy(&r->vals[i], &vals[i]);
    if (t->wr) { sq_wr_insert_sorted(t, r); return r; }
    long long rid = 0;
    int ac = sq_rowid_alias_col(t);
    if (ac >= 0 && r->vals[ac].t == SQ_INT) rid = r->vals[ac].i;
    else if (rid_pref > 0) rid = rid_pref;
    else {
        rid = 1;
        for (int i = 0; i < t->nrow; i++) if (t->rows[i] && t->rows[i]->rowid >= rid) rid = t->rows[i]->rowid + 1;
    }
    r->rowid = rid;
    sq_table_append(t, r);
    if (rid > t->seq) t->seq = rid;
    return r;
}
static long long sq_apply_peek_rid(SqTable *t, const SqVal *vals) {
    if (t->wr) return 0;
    int ac = sq_rowid_alias_col(t);
    if (ac >= 0 && ac < t->ncol && vals[ac].t == SQ_INT) return vals[ac].i;
    long long rid = 1;
    for (int i = 0; i < t->nrow; i++) if (t->rows[i] && t->rows[i]->rowid >= rid) rid = t->rows[i]->rowid + 1;
    return rid;
}
static SqRow *sq_cs_row_snapshot(SqTable *t, const SqVal *vals, long long rid) {
    SqRow *r = sq_row_new(t->ncol);
    r->rowid = rid;
    for (int i = 0; i < t->ncol; i++) sqval_copy(&r->vals[i], &vals[i]);
    return r;
}
/* Fire applyChangeset triggers. Returns 1 ok (with *ign set for RAISE(IGNORE)
 * or *conf4 set when RAISE(ABORT/FAIL/ROLLBACK) is treated as a constraint
 * conflict(4)), 0 on other errors (VM has the exception). Trigger DML runs
 * with immediate FK enforcement suspended; the apply-level FK snapshot check
 * reports any resulting foreign key violations. */
static void sq_cs_restore(SqDb *db, SqTable **backup, int nbackup);
static int sq_cs_fire_trig(VM *vm, SqDb *db, SqTable *t, int event, int timing, SqRow *oldr, SqRow *newr,
                           int *ucols, int nucols, int *ign, int *conf4) {
    if (!db || db->ntriggers <= 0) return 1;
    SqTable **snap = sq_tables_clone(db->tables, db->ntables); int nsnap = db->ntables;
    if (!sq_validate_table_triggers(vm, db, t, event)) { sq_tables_free(snap, nsnap); return 0; }
    int save_fk = db->foreign_keys;
    db->foreign_keys = 0;
    db->trig_ignore = 0; db->trig_raise_mode = 0;
    int ok = sq_fire_triggers(vm, db, t, event, timing, oldr, newr, ucols, nucols);
    int mode = db->trig_raise_mode; db->trig_raise_mode = 0;
    int was_ign = db->trig_ignore; db->trig_ignore = 0;
    db->foreign_keys = save_fk;
    if (!ok) {
        sq_cs_restore(db, snap, nsnap);
        if (mode >= 2) {
            if (vm_stopped(vm)) { vm->throwing = 0; vm->failed = 0; vm->thrown = v_undef(); }
            *conf4 = 1;
            return 1;
        }
        return 0;
    }
    if (was_ign) {
        sq_tables_free(snap, nsnap);
        *ign = 1;
        return 1;
    }
    sq_tables_free(snap, nsnap);
    return 1;
}
/* Return 0 when row is valid, 3 for a primary-key conflict, 4 for any other constraint conflict. */
static int sq_apply_new_check(VM *vm, SqDb *db, SqTable *t, SqVal *vals, int skip_idx, int *crow_out) {
    *crow_out = -1;
    int wc = -1, wq = -1;
    int cr = sq_row_conflict_ex(t, skip_idx, vals, &wc, &wq);
    if (cr >= 0) {
        *crow_out = cr;
        int ispk = (wq >= 0 && wq < t->ncons && t->cons[wq].is_pk) ||
                   (wq < 0 && wc >= 0 && wc < t->ncol && t->cols[wc].pk);
        return ispk ? 3 : 4;
    }
    for (int i = 0; i < t->ncol; i++) if (t->cols[i].notnull && vals[i].t == SQ_NULL) return 4;
    if (t->nchecks > 0) {
        const char *label = NULL;
        int ck = sq_check_table_row(vm, db, t, vals, &label);
        if (ck == 0) return 4;
        if (ck < 0) {
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            return 4;
        }
    }
    return 0;
}
static int sq_cs_ask(VM *vm, Value onconf, int has_onconf, int ctype, int *res_out, int *threw_out, int *misuse_out) {
    if (!has_onconf) { *res_out = 2; return 1; }
    Value arg = v_num((double)ctype);
    Value rv = call_value(vm, onconf, v_undef(), 1, &arg);
    if (vm_stopped(vm)) { *threw_out = 1; return 0; }
    if (rv.t != V_NUM || isnan(rv.u.n) || (rv.u.n != 0.0 && rv.u.n != 1.0 && rv.u.n != 2.0)) {
        *misuse_out = 1;
        return 0;
    }
    *res_out = (int)rv.u.n;
    return 1;
}
static int sq_cs_resolve_conf(VM *vm, Value onconf, int has_onconf, int ctype,
                              int *res_out, int *threw_out, int *misuse_out) {
    int res = 0;
    if (!sq_cs_ask(vm, onconf, has_onconf, ctype, &res, threw_out, misuse_out)) return 0;
    if (res == 2) { *res_out = 0; return 0; }
    if (res == 0) return 1;
    *misuse_out = 1;
    return 0;
}
/* Foreign-key referential actions during applyChangeset(). DELETE rows (and
 * PK-changing UPDATE records, which SQLite applies as DELETE+INSERT) run
 * ON DELETE CASCADE/SET NULL/SET DEFAULT; non-PK key updates run ON UPDATE
 * actions. NO ACTION/RESTRICT are left for the post-apply FK check. */
static int sq_cs_fk_after_delete(VM *vm, SqDb *db, SqTable *p, SqVal *pvals, SqRow *pself, int depth) {
    if (!db || !db->foreign_keys) return 1;
    if (depth > 64) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return -1; }
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *c = db->tables[ti]; if (!c) continue;
        for (int fi = 0; fi < c->nfks; fi++) {
            SqFK *f = &c->fks[fi];
            if (!f->ref_table || strcasecmp(f->ref_table, p->name)) continue;
            int act = f->on_delete;
            if (act != 2 && act != 3 && act != 4) continue;
            const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
            if (nt != f->nfrom || nt <= 0) continue;
            int pcs[32], okc = 1;
            for (int k = 0; k < nt; k++) { pcs[k] = sq_table_col(p, tcols[k]); if (pcs[k] < 0) { okc = 0; break; } }
            if (!okc) continue;
            int pnull = 0;
            for (int k = 0; k < nt; k++) if (pvals[pcs[k]].t == SQ_NULL) pnull = 1;
            if (pnull) continue;
            for (int r = 0; r < c->nrow; ) {
                SqRow *cr = c->rows[r]; if (!cr) { r++; continue; }
                if (c == p && cr == pself) { r++; continue; }
                int match = 1;
                for (int k = 0; k < nt && match; k++) {
                    if (f->from[k] < 0 || f->from[k] >= c->ncol) { match = 0; break; }
                    const SqVal *cv = &cr->vals[f->from[k]];
                    if (cv->t == SQ_NULL) { match = 0; break; }
                    int isn = 0; if (sqval_cmp(cv, &pvals[pcs[k]], &isn) != 0) match = 0;
                }
                if (!match) { r++; continue; }
                if (act == 2) {
                    SqRow *cdold = NULL;
                    int cncol = c->ncol;
                    if (db->ntriggers > 0) {
                        cdold = sq_cs_row_snapshot(c, cr->vals, cr->rowid);
                        int ti_ign = 0, ti_c4 = 0;
                        if (!sq_cs_fire_trig(vm, db, c, 3, 0, cdold, NULL, NULL, 0, &ti_ign, &ti_c4)) { sq_row_free(cdold, cncol); return -1; }
                        if (ti_c4) { sq_row_free(cdold, cncol); return 0; }
                        if (ti_ign) { sq_row_free(cdold, cncol); r++; continue; }
                    }
                    int sub = sq_cs_fk_after_delete(vm, db, c, cr->vals, cr, depth + 1);
                    if (sub != 1) { if (cdold) sq_row_free(cdold, cncol); return sub; }
                    sq_row_unlink(c, r);
                    if (cdold) {
                        int ai_ign = 0, ai_c4 = 0;
                        if (!sq_cs_fire_trig(vm, db, c, 3, 1, cdold, NULL, NULL, 0, &ai_ign, &ai_c4)) { sq_row_free(cdold, cncol); return -1; }
                        if (ai_c4) { sq_row_free(cdold, cncol); return 0; }
                        sq_row_free(cdold, cncol);
                    }
                    continue;
                }
                for (int k = 0; k < nt; k++) {
                    int ci = f->from[k]; if (ci < 0 || ci >= c->ncol) continue;
                    sqval_free(&cr->vals[ci]);
                    if (act == 3) sqval_null(&cr->vals[ci]);
                    else if (c->cols[ci].has_default) sqval_copy(&cr->vals[ci], &c->cols[ci].def);
                    else sqval_null(&cr->vals[ci]);
                }
                for (int k = 0; k < nt; k++) {
                    int ci = f->from[k];
                    if (ci >= 0 && ci < c->ncol && c->cols[ci].notnull && cr->vals[ci].t == SQ_NULL) return 0;
                }
                r++;
            }
        }
    }
    return 1;
}
static int sq_cs_fk_after_update(VM *vm, SqDb *db, SqTable *p, SqRow *pself, SqVal *ovals, SqVal *nvals, int depth) {
    if (!db || !db->foreign_keys) return 1;
    if (depth > 64) { sq_throw_sql(vm, "FOREIGN KEY constraint failed"); return -1; }
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *c = db->tables[ti]; if (!c) continue;
        for (int fi = 0; fi < c->nfks; fi++) {
            SqFK *f = &c->fks[fi];
            if (!f->ref_table || strcasecmp(f->ref_table, p->name)) continue;
            int act = f->on_update;
            if (act != 2 && act != 3 && act != 4) continue;
            const char *tcols[32]; int nt = sq_fk_target_cols(db, f, tcols, 32);
            if (nt != f->nfrom || nt <= 0) continue;
            int pcs[32], okc = 1, changed = 0;
            for (int k = 0; k < nt; k++) { pcs[k] = sq_table_col(p, tcols[k]); if (pcs[k] < 0) { okc = 0; break; } }
            if (!okc) continue;
            for (int k = 0; k < nt; k++) { int isn = 0; if (sqval_cmp(&ovals[pcs[k]], &nvals[pcs[k]], &isn) != 0) changed = 1; }
            if (!changed) continue;
            int onull = 0;
            for (int k = 0; k < nt; k++) if (ovals[pcs[k]].t == SQ_NULL) onull = 1;
            if (onull) continue;
            for (int r = 0; r < c->nrow; r++) {
                SqRow *cr = c->rows[r]; if (!cr) continue;
                if (c == p && cr == pself) continue;
                int match = 1;
                for (int k = 0; k < nt && match; k++) {
                    if (f->from[k] < 0 || f->from[k] >= c->ncol) { match = 0; break; }
                    const SqVal *cv = &cr->vals[f->from[k]];
                    if (cv->t == SQ_NULL) { match = 0; break; }
                    int isn = 0; if (sqval_cmp(cv, &ovals[pcs[k]], &isn) != 0) match = 0;
                }
                if (!match) continue;
                SqVal *cold = (SqVal *)sq_calloc((size_t)c->ncol, sizeof(SqVal));
                for (int ci = 0; ci < c->ncol; ci++) sqval_copy(&cold[ci], &cr->vals[ci]);
                for (int k = 0; k < nt; k++) {
                    int ci = f->from[k]; if (ci < 0 || ci >= c->ncol) continue;
                    sqval_free(&cr->vals[ci]);
                    if (act == 2) sqval_copy(&cr->vals[ci], &nvals[pcs[k]]);
                    else if (act == 3) sqval_null(&cr->vals[ci]);
                    else if (c->cols[ci].has_default) sqval_copy(&cr->vals[ci], &c->cols[ci].def);
                    else sqval_null(&cr->vals[ci]);
                }
                for (int k = 0; k < nt; k++) {
                    int ci = f->from[k];
                    if (ci >= 0 && ci < c->ncol && c->cols[ci].notnull && cr->vals[ci].t == SQ_NULL) { sqcs_vfree_arr(cold, c->ncol); return 0; }
                }
                SqRow *cuold = NULL; int *cucols = NULL; int ncucols = 0; long long crid = cr->rowid; int cncol = c->ncol;
                if (db->ntriggers > 0) {
                    cuold = sq_cs_row_snapshot(c, cold, crid);
                    cucols = (int *)xmalloc(sizeof(int) * (size_t)(cncol ? cncol : 1));
                    for (int k = 0; k < nt; k++) {
                        int ci = f->from[k]; if (ci < 0 || ci >= cncol) continue;
                        int isn = 0;
                        if (sqval_cmp(&cold[ci], &cr->vals[ci], &isn) == 0 && !isn) continue;
                        int dup = 0; for (int u = 0; u < ncucols; u++) if (cucols[u] == ci) dup = 1;
                        if (!dup) cucols[ncucols++] = ci;
                    }
                    SqRow unew; memset(&unew, 0, sizeof(unew)); unew.vals = cr->vals; unew.rowid = crid;
                    int tign = 0, tc4 = 0;
                    if (!sq_cs_fire_trig(vm, db, c, 2, 0, cuold, &unew, cucols, ncucols, &tign, &tc4)) { free(cucols); sq_row_free(cuold, cncol); sqcs_vfree_arr(cold, cncol); return -1; }
                    if (tc4) { free(cucols); sq_row_free(cuold, cncol); sqcs_vfree_arr(cold, cncol); return 0; }
                    if (tign) { for (int ci = 0; ci < cncol; ci++) { sqval_free(&cr->vals[ci]); sqval_copy(&cr->vals[ci], &cold[ci]); } free(cucols); sq_row_free(cuold, cncol); sqcs_vfree_arr(cold, cncol); r++; continue; }
                }
                int sub = sq_cs_fk_after_update(vm, db, c, cr, cold, cr->vals, depth + 1);
                if (sub == 1 && cuold) {
                    SqRow unew; memset(&unew, 0, sizeof(unew)); unew.vals = cr->vals; unew.rowid = crid;
                    int tign2 = 0, tc4b = 0;
                    if (!sq_cs_fire_trig(vm, db, c, 2, 1, cuold, &unew, cucols, ncucols, &tign2, &tc4b)) { free(cucols); sq_row_free(cuold, cncol); sqcs_vfree_arr(cold, cncol); return -1; }
                    if (tc4b) { free(cucols); sq_row_free(cuold, cncol); sqcs_vfree_arr(cold, cncol); return 0; }
                }
                free(cucols); if (cuold) sq_row_free(cuold, cncol);
                sqcs_vfree_arr(cold, cncol);
                if (sub != 1) return sub;
            }
        }
    }
    return 1;
}
static void sq_cs_restore(SqDb *db, SqTable **backup, int nbackup);
static int sq_cs_has_fk_actions(SqDb *db, SqTable *p, int for_update) {
    if (!db || !p) return 0;
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *c = db->tables[ti]; if (!c) continue;
        for (int fi = 0; fi < c->nfks; fi++) {
            SqFK *f = &c->fks[fi];
            if (!f->ref_table || strcasecmp(f->ref_table, p->name)) continue;
            int act = for_update ? f->on_update : f->on_delete;
            if (act >= 2 && act <= 4) return 1;
        }
    }
    return 0;
}
static int sq_cs_apply_record(VM *vm, SqDb *db, SqTable *t, unsigned char op, int patch,
                              SqVal *oldv, SqVal *newv, int ncol,
                              Value onconf, int has_onconf,
                              int *res_out, int *threw_out, int *misuse_out) {
    if (op == 0x12) {
        int crow = -1;
        int ctype = sq_apply_new_check(vm, db, t, newv, -1, &crow);
        if (!ctype) {
            if (db->ntriggers > 0) {
                SqTable **stmt_snap = sq_tables_clone(db->tables, db->ntables); int stmt_n = db->ntables;
                SqRow nctx; memset(&nctx, 0, sizeof(nctx)); nctx.vals = newv; nctx.rowid = sq_apply_peek_rid(t, newv);
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 1, 0, NULL, &nctx, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                if (ign) { sq_tables_free(stmt_snap, stmt_n); return 1; }
                SqRow *ins = sq_apply_put_row(t, newv, 0);
                nctx.rowid = ins ? ins->rowid : nctx.rowid;
                if (!sq_cs_fire_trig(vm, db, t, 1, 1, NULL, &nctx, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                if (ign) { sq_tables_free(stmt_snap, stmt_n); return 1; }
                sq_tables_free(stmt_snap, stmt_n);
                return 1;
            }
            sq_apply_put_row(t, newv, 0); return 1;
        }
        /* SQLite runs a BEFORE INSERT trigger before PK conflict resolution for
         * an INSERT.  If it raises IGNORE the INSERT is skipped without calling
         * the conflict callback; any trigger side effects stay.  Probe on a
         * cloned table set and discard side effects unless IGNORE fired. */
        if (ctype == 3 && db->ntriggers > 0) {
            char ptm[128]; snprintf(ptm, sizeof(ptm), "%s", t->name);
            SqTable **orig = db->tables; int on = db->ntables, ocap = db->cap;
            db->tables = sq_tables_clone(orig, on); db->ntables = on; db->cap = on;
            SqTable *tt = sq_find_table(db, ptm);
            SqRow pctx; memset(&pctx, 0, sizeof(pctx)); pctx.vals = newv; pctx.rowid = tt ? sq_apply_peek_rid(tt, newv) : 0;
            int pig = 0, pc4 = 0;
            int pok = tt ? sq_cs_fire_trig(vm, db, tt, 1, 0, NULL, &pctx, NULL, 0, &pig, &pc4) : 1;
            if (pok && pig && !pc4) { sq_tables_free(orig, on); return 1; }
            sq_tables_free(db->tables, db->ntables);
            db->tables = orig; db->ntables = on; db->cap = ocap;
            if (!pok) { *threw_out = 1; *res_out = 0; return 0; }
        }
        int res = 0;
        if (!sq_cs_ask(vm, onconf, has_onconf, ctype, &res, threw_out, misuse_out)) return *threw_out ? 0 : 1;
        if (res == 2) { *res_out = 0; return 0; }
        if (res == 0) return 1;
        if (ctype != 3) { *misuse_out = 1; return 1; }
        if (crow >= 0 && crow < t->nrow && db->ntriggers > 0) {
            int tncol = t->ncol; char tnm[128];
            snprintf(tnm, sizeof(tnm), "%s", t->name);
            SqTable **sna = sq_tables_clone(db->tables, db->ntables); int nsna = db->ntables;
            SqRow *drow = sq_cs_row_snapshot(t, t->rows[crow]->vals, t->rows[crow]->rowid);
            SqRow nctx; memset(&nctx, 0, sizeof(nctx)); nctx.vals = newv; nctx.rowid = sq_apply_peek_rid(t, newv);
            int ign = 0, c4 = 0, bdretry = 0;
            /* REPLACE conflict resolution deletes the conflicting row first,
             * firing BEFORE/AFTER DELETE triggers, then inserts the new row.
             * If BEFORE DELETE raises IGNORE the delete is skipped, trigger
             * side effects remain and SQLite retries the conflict resolution
             * (twice as INSERT PK conflict, then once as constraint conflict). */
            for (;;) {
                ign = 0; c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 3, 0, drow, NULL, NULL, 0, &ign, &c4)) {
                    sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *threw_out = 1; *res_out = 0; return 0;
                }
                if (c4) {
                    sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                    sq_throw_sql(vm, "constraint failed");
                    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                        obj_set(vm->thrown.u.o, "errcode", v_num(19));
                        obj_set(vm->thrown.u.o, "errstr", v_undef());
                    }
                    *threw_out = 1; *res_out = 0; return 0;
                }
                if (!ign) break;
                int ct2 = bdretry >= 2 ? 4 : 3;
                int rr2 = 0;
                if (!sq_cs_ask(vm, onconf, has_onconf, ct2, &rr2, threw_out, misuse_out)) {
                    sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                    return *threw_out ? 0 : 1;
                }
                if (rr2 == 2) { sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *res_out = 0; return 0; }
                if (rr2 == 0) { sq_tables_free(sna, nsna); sq_row_free(drow, tncol); return 1; }
                if (ct2 == 4) { sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *misuse_out = 1; return 1; }
                bdretry++;
            }
            int di = sq_apply_find_pk(t, newv);
            if (di < 0 && crow < t->nrow) di = crow;
            if (di >= 0 && di < t->nrow && db->foreign_keys && sq_cs_has_fk_actions(db, t, 0)) {
                int fr = sq_cs_fk_after_delete(vm, db, t, t->rows[di]->vals, t->rows[di], 0);
                if (fr != 1) {
                    sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                    if (fr < 0) { *threw_out = 1; *res_out = 0; return 0; }
                    sq_throw_sql(vm, "constraint failed");
                    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                        obj_set(vm->thrown.u.o, "errcode", v_num(19));
                        obj_set(vm->thrown.u.o, "errstr", v_undef());
                    }
                    *threw_out = 1; *res_out = 0; return 0;
                }
            }
            if (di >= 0 && di < t->nrow) sq_row_unlink(t, di);
            if (!sq_cs_fire_trig(vm, db, t, 3, 1, drow, NULL, NULL, 0, &ign, &c4)) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *threw_out = 1; *res_out = 0; return 0;
            }
            if (c4) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                sq_throw_sql(vm, "constraint failed");
                if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                    obj_set(vm->thrown.u.o, "errcode", v_num(19));
                    obj_set(vm->thrown.u.o, "errstr", v_undef());
                }
                *threw_out = 1; *res_out = 0; return 0;
            }
            ign = 0; c4 = 0;
            if (!sq_cs_fire_trig(vm, db, t, 1, 0, NULL, &nctx, NULL, 0, &ign, &c4)) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *threw_out = 1; *res_out = 0; return 0;
            }
            if (c4) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                int r2 = 0;
                if (!sq_cs_ask(vm, onconf, has_onconf, 4, &r2, threw_out, misuse_out)) return *threw_out ? 0 : 1;
                if (r2 == 0) {
                    SqTable *tr = sq_find_table(db, tnm);
                    if (tr) {
                        int ci2 = sq_apply_find_pk(tr, newv);
                        if (ci2 >= 0 && ci2 < tr->nrow) sq_row_unlink(tr, ci2);
                    }
                    return 1;
                }
                if (r2 == 2) { *res_out = 0; return 0; }
                *misuse_out = 1; return 1;
            }
            if (ign) {
                /* REPLACE's delete is undone when BEFORE INSERT raises IGNORE;
                 * replay that trigger on the restored state so its side effects
                 * (before the IGNORE) persist as in SQLite. */
                sq_cs_restore(db, sna, nsna);
                sq_row_free(drow, tncol);
                SqTable *tr = sq_find_table(db, tnm);
                if (tr) {
                    SqRow rc2; memset(&rc2, 0, sizeof(rc2)); rc2.vals = newv; rc2.rowid = sq_apply_peek_rid(tr, newv);
                    int ig2 = 0, c42 = 0;
                    if (!sq_cs_fire_trig(vm, db, tr, 1, 0, NULL, &rc2, NULL, 0, &ig2, &c42)) { *threw_out = 1; *res_out = 0; return 0; }
                }
                return 1;
            }
            SqRow *nr = sq_apply_put_row(t, newv, 0);
            nctx.rowid = nr ? nr->rowid : nctx.rowid;
            ign = 0; c4 = 0;
            if (!sq_cs_fire_trig(vm, db, t, 1, 1, NULL, &nctx, NULL, 0, &ign, &c4)) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol); *threw_out = 1; *res_out = 0; return 0;
            }
            if (c4) {
                sq_cs_restore(db, sna, nsna); sq_row_free(drow, tncol);
                int r2 = 0;
                if (!sq_cs_ask(vm, onconf, has_onconf, 4, &r2, threw_out, misuse_out)) return *threw_out ? 0 : 1;
                if (r2 == 0) {
                    SqTable *tr = sq_find_table(db, tnm);
                    if (tr) {
                        int ci2 = sq_apply_find_pk(tr, newv);
                        if (ci2 >= 0 && ci2 < tr->nrow) sq_row_unlink(tr, ci2);
                    }
                    return 1;
                }
                if (r2 == 2) { *res_out = 0; return 0; }
                *misuse_out = 1; return 1;
            }
            sq_tables_free(sna, nsna); sq_row_free(drow, tncol);
            return 1;
        }
        if (crow >= 0 && crow < t->nrow) {
            if (db->foreign_keys && sq_cs_has_fk_actions(db, t, 0)) {
                SqTable **fkb = sq_tables_clone(db->tables, db->ntables); int nfkb = db->ntables;
                int fr = sq_cs_fk_after_delete(vm, db, t, t->rows[crow]->vals, t->rows[crow], 0);
                if (fr != 1) {
                    sq_cs_restore(db, fkb, nfkb);
                    if (fr < 0) { *threw_out = 1; *res_out = 0; return 0; }
                    sq_throw_sql(vm, "constraint failed");
                    if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                        obj_set(vm->thrown.u.o, "errcode", v_num(19));
                        obj_set(vm->thrown.u.o, "errstr", v_undef());
                    }
                    *threw_out = 1; *res_out = 0; return 0;
                }
                sq_tables_free(fkb, nfkb);
            }
            sq_row_unlink(t, crow);
        }
        sq_apply_put_row(t, newv, 0);
        return 1;
    }
    if (op == 0x09) {
        int idx = sq_apply_find_pk(t, oldv);
        int ctype = idx < 0 ? 2 : (!sq_apply_row_matches_old(t, t->rows[idx], oldv) ? 1 : 0);
        if (!ctype) {
            int tncol = t->ncol;
            SqTable **stmt_snap = NULL; int stmt_n = 0;
            if (db->ntriggers > 0) { stmt_snap = sq_tables_clone(db->tables, db->ntables); stmt_n = db->ntables; }
            SqRow *dold = NULL;
            if (db->ntriggers > 0) {
                dold = sq_cs_row_snapshot(t, t->rows[idx]->vals, t->rows[idx]->rowid);
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 3, 0, dold, NULL, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(dold, tncol); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    sq_row_free(dold, tncol);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                if (ign) {
                    sq_tables_free(stmt_snap, stmt_n);
                    sq_row_free(dold, tncol);
                    int res = 0;
                    if (!sq_cs_ask(vm, onconf, has_onconf, 1, &res, threw_out, misuse_out)) return *threw_out ? 0 : 1;
                    if (res == 2) { *res_out = 0; return 0; }
                    if (res == 0) return 1;
                    *misuse_out = 1; return 1;
                }
            }
            if (db->foreign_keys && sq_cs_has_fk_actions(db, t, 0)) {
                SqTable **fkb = sq_tables_clone(db->tables, db->ntables); int nfkb = db->ntables;
                int fr = sq_cs_fk_after_delete(vm, db, t, t->rows[idx]->vals, t->rows[idx], 0);
                if (fr != 1) {
                    if (stmt_snap) { sq_tables_free(fkb, nfkb); sq_cs_restore(db, stmt_snap, stmt_n); stmt_snap = NULL; }
                    else sq_cs_restore(db, fkb, nfkb);
                    if (dold) sq_row_free(dold, tncol);
                    if (fr < 0) { *threw_out = 1; *res_out = 0; return 0; }
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                sq_tables_free(fkb, nfkb);
            }
            sq_row_unlink(t, idx);
            if (dold) {
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 3, 1, dold, NULL, NULL, 0, &ign, &c4)) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    sq_row_free(dold, tncol); *threw_out = 1; *res_out = 0; return 0;
                }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n); stmt_snap = NULL;
                    sq_row_free(dold, tncol);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                sq_row_free(dold, tncol);
            }
            if (stmt_snap) sq_tables_free(stmt_snap, stmt_n);
            return 1;
        }
        int res = 0;
        if (!sq_cs_ask(vm, onconf, has_onconf, ctype, &res, threw_out, misuse_out)) return *threw_out ? 0 : 1;
        if (res == 2) { *res_out = 0; return 0; }
        if (res == 0) return 1;
        *misuse_out = 1;
        return 1;
    }
    /* 0x17 UPDATE */
    int idx = sq_apply_find_pk(t, oldv ? oldv : newv);
    SqVal *cand = NULL;
    if (idx >= 0) {
        cand = (SqVal *)sq_calloc((size_t)ncol, sizeof(SqVal));
        for (int i = 0; i < ncol; i++) {
            cand[i].t = -1;
            sqval_copy(&cand[i], &t->rows[idx]->vals[i]);
        }
        for (int i = 0; i < ncol; i++) {
            if (newv[i].t < 0) continue;
            sqval_free(&cand[i]);
            sqval_copy(&cand[i], &newv[i]);
        }
    }
    int ctype = 0, crow = -1, pk_changed = 0;
    if (idx < 0) ctype = 2;
    else if (!sq_apply_row_matches_old(t, t->rows[idx], oldv)) ctype = 1;
    else {
        for (int i = 0; i < ncol; i++) {
            if (sq_table_pk_ord(t, i) <= 0) continue;
            if (!sq_apply_val_eq(&cand[i], &t->rows[idx]->vals[i])) { pk_changed = 1; break; }
        }
        ctype = sq_apply_new_check(vm, db, t, cand, idx, &crow);
    }
    if (!ctype) {
        long long oid = t->rows[idx]->rowid;
        int tncol = t->ncol;
        SqTable **stmt_snap = NULL; int stmt_n = 0;
        if (db->ntriggers > 0) { stmt_snap = sq_tables_clone(db->tables, db->ntables); stmt_n = db->ntables; }
        SqRow *uold = NULL; int *ucols = NULL; int nucols = 0;
        if (db->ntriggers > 0) {
            uold = sq_cs_row_snapshot(t, t->rows[idx]->vals, oid);
            SqRow unew; memset(&unew, 0, sizeof(unew)); unew.vals = cand; unew.rowid = oid;
            if (pk_changed) {
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 3, 0, uold, NULL, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                if (ign) { sq_tables_free(stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); return 1; }
            } else {
                ucols = (int *)xmalloc(sizeof(int) * (size_t)(ncol ? ncol : 1));
                for (int i = 0; i < ncol; i++) if (newv[i].t >= 0) ucols[nucols++] = i;
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 2, 0, uold, &unew, ucols, nucols, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); free(ucols); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n);
                    free(ucols); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                if (ign) {
                    sq_tables_free(stmt_snap, stmt_n);
                    free(ucols); sq_row_free(uold, tncol);
                    int res = 0;
                    if (!sq_cs_ask(vm, onconf, has_onconf, 1, &res, threw_out, misuse_out)) { sqcs_vfree_arr(cand, ncol); return *threw_out ? 0 : 1; }
                    if (res == 2) { sqcs_vfree_arr(cand, ncol); *res_out = 0; return 0; }
                    if (res == 0) { sqcs_vfree_arr(cand, ncol); return 1; }
                    sqcs_vfree_arr(cand, ncol); *misuse_out = 1; return 1;
                }
            }
        }
        if (db->foreign_keys && sq_cs_has_fk_actions(db, t, pk_changed ? 0 : 1)) {
            SqTable **fkb = sq_tables_clone(db->tables, db->ntables); int nfkb = db->ntables;
            int fr;
            if (pk_changed) fr = sq_cs_fk_after_delete(vm, db, t, t->rows[idx]->vals, t->rows[idx], 0);
            else fr = sq_cs_fk_after_update(vm, db, t, t->rows[idx], t->rows[idx]->vals, cand, 0);
            if (fr != 1) {
                if (stmt_snap) { sq_tables_free(fkb, nfkb); sq_cs_restore(db, stmt_snap, stmt_n); stmt_snap = NULL; }
                else sq_cs_restore(db, fkb, nfkb);
                free(ucols); if (uold) sq_row_free(uold, tncol);
                sqcs_vfree_arr(cand, ncol);
                if (fr < 0) { *threw_out = 1; *res_out = 0; return 0; }
                return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
            }
            sq_tables_free(fkb, nfkb);
        }
        sq_row_unlink(t, idx);
        if (pk_changed && uold) {
            int ign = 0, c4 = 0;
            if (!sq_cs_fire_trig(vm, db, t, 3, 1, uold, NULL, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
            if (c4) {
                sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
            }
            SqRow nctx; memset(&nctx, 0, sizeof(nctx)); nctx.vals = cand; nctx.rowid = oid;
            ign = 0; c4 = 0;
            if (!sq_cs_fire_trig(vm, db, t, 1, 0, NULL, &nctx, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
            if (c4) {
                sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
            }
            if (ign) { sq_tables_free(stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); return 1; }
            SqRow *ins = sq_apply_put_row(t, cand, oid);
            nctx.rowid = ins ? ins->rowid : oid;
            ign = 0; c4 = 0;
            if (!sq_cs_fire_trig(vm, db, t, 1, 1, NULL, &nctx, NULL, 0, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
            if (c4) {
                sq_cs_restore(db, stmt_snap, stmt_n); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
            }
            sq_tables_free(stmt_snap, stmt_n);
            sq_row_free(uold, tncol);
        } else {
            sq_apply_put_row(t, cand, oid);
            if (uold) {
                SqRow unew; memset(&unew, 0, sizeof(unew)); unew.vals = cand; unew.rowid = oid;
                int ign = 0, c4 = 0;
                if (!sq_cs_fire_trig(vm, db, t, 2, 1, uold, &unew, ucols, nucols, &ign, &c4)) { sq_cs_restore(db, stmt_snap, stmt_n); free(ucols); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol); *threw_out = 1; *res_out = 0; return 0; }
                if (c4) {
                    sq_cs_restore(db, stmt_snap, stmt_n); free(ucols); sq_row_free(uold, tncol); sqcs_vfree_arr(cand, ncol);
                    return sq_cs_resolve_conf(vm, onconf, has_onconf, 4, res_out, threw_out, misuse_out);
                }
                free(ucols); sq_row_free(uold, tncol);
            }
            if (stmt_snap) sq_tables_free(stmt_snap, stmt_n);
        }
        sqcs_vfree_arr(cand, ncol);
        return 1;
    }
    int res = 0;
    if (!sq_cs_ask(vm, onconf, has_onconf, ctype, &res, threw_out, misuse_out)) { sqcs_vfree_arr(cand, ncol); return *threw_out ? 0 : 1; }
    if (res == 2) { sqcs_vfree_arr(cand, ncol); *res_out = 0; return 0; }
    if (res == 0) {
        if (ctype == 3 && pk_changed && idx >= 0) sq_row_unlink(t, idx);
        sqcs_vfree_arr(cand, ncol);
        return 1;
    }
    /* REPLACE */
    if (ctype == 3 && idx >= 0) {
        int crow2 = -1;
        int c2 = sq_apply_new_check(vm, db, t, cand, idx, &crow2);
        if (c2 == 0) {
            if (crow2 >= 0 && crow2 < t->nrow && crow2 != idx) {
                sq_row_unlink(t, crow2);
                if (crow2 < idx) idx--;
            }
            long long oid = t->rows[idx]->rowid;
            sq_row_unlink(t, idx);
            sq_apply_put_row(t, cand, oid);
            sqcs_vfree_arr(cand, ncol);
            return 1;
        }
        sqcs_vfree_arr(cand, ncol);
        *misuse_out = 1;
        return 1;
    }
    if (ctype == 1 && idx >= 0) {
        int crow2 = -1;
        int c2 = sq_apply_new_check(vm, db, t, cand, idx, &crow2);
        if (c2 != 0) { sqcs_vfree_arr(cand, ncol); *misuse_out = 1; return 1; }
        long long oid = t->rows[idx]->rowid;
        sq_row_unlink(t, idx);
        sq_apply_put_row(t, cand, oid);
        sqcs_vfree_arr(cand, ncol);
        return 1;
    }
    sqcs_vfree_arr(cand, ncol);
    *misuse_out = 1;
    return 1;
}
/* Foreign-key violation key snapshots for applyChangeset(). SQLite checks
 * foreign keys after all changeset records have been applied and reports
 * SQLITE_CHANGESET_FOREIGN_KEY (5) only for violations introduced by the
 * changeset, not for pre-existing violations. */
typedef struct { char *p; size_t n, cap; } SqSb;
static void sq_sb_put(SqSb *b, const void *d, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 256;
        while (nc < b->n + n + 1) nc *= 2;
        b->p = (char *)xrealloc(b->p, nc); b->cap = nc;
    }
    if (n) memcpy(b->p + b->n, d, n);
    b->n += n; b->p[b->n] = 0;
}
static void sq_sb_puts(SqSb *b, const char *s) { sq_sb_put(b, s, strlen(s)); }
static void sq_sb_putv(SqSb *b, const SqVal *v) {
    char tag[80];
    switch (v->t) {
        case SQ_NULL: sq_sb_puts(b, "N;"); break;
        case SQ_INT: snprintf(tag, sizeof(tag), "I%lld;", v->i); sq_sb_puts(b, tag); break;
        case SQ_REAL: snprintf(tag, sizeof(tag), "R%.17g;", v->r); sq_sb_puts(b, tag); break;
        case SQ_TEXT: {
            int len = v->len > 0 ? v->len : 0;
            snprintf(tag, sizeof(tag), "T%d:", len); sq_sb_puts(b, tag);
            if (len) sq_sb_put(b, v->s ? v->s : "", (size_t)len);
            sq_sb_puts(b, ";"); break;
        }
        case SQ_BLOB: {
            int len = v->len > 0 ? v->len : 0;
            snprintf(tag, sizeof(tag), "B%d:", len); sq_sb_puts(b, tag);
            if (len) sq_sb_put(b, v->b ? (const void *)v->b : (const void *)"", (size_t)len);
            sq_sb_puts(b, ";"); break;
        }
        default: sq_sb_puts(b, "?;"); break;
    }
}
typedef struct { char **keys; int n, cap; } SqFkList;
static void sq_fk_list_add(SqFkList *l, char *k) {
    if (l->n >= l->cap) { l->cap = l->cap ? l->cap * 2 : 8; l->keys = (char **)xrealloc(l->keys, sizeof(char *) * (size_t)l->cap); }
    l->keys[l->n++] = k;
}
static int sq_fk_list_has(const SqFkList *l, const char *k) {
    for (int i = 0; i < l->n; i++) if (!strcmp(l->keys[i], k)) return 1;
    return 0;
}
static void sq_fk_list_free(SqFkList *l) {
    for (int i = 0; i < l->n; i++) free(l->keys[i]);
    free(l->keys); l->keys = NULL; l->n = l->cap = 0;
}
static void sq_fk_viol_keys(SqDb *db, SqFkList *out) {
    if (!db) return;
    for (int ti = 0; ti < db->ntables; ti++) {
        SqTable *t = db->tables[ti];
        if (!t || t->nfks <= 0) continue;
        for (int r = 0; r < t->nrow; r++) {
            SqRow *row = t->rows[r]; if (!row) continue;
            for (int fi = 0; fi < t->nfks; fi++) {
                if (sq_fk_child_ok(NULL, db, t, &t->fks[fi], row->vals)) continue;
                SqSb b; memset(&b, 0, sizeof(b));
                char hdr[160];
                snprintf(hdr, sizeof(hdr), "%d:%s|r%lld|f%d|", t->temp ? 1 : 0, t->name ? t->name : "", row->rowid, fi);
                sq_sb_puts(&b, hdr);
                for (int ci = 0; ci < t->ncol; ci++) sq_sb_putv(&b, &row->vals[ci]);
                sq_fk_list_add(out, b.p ? b.p : xstrdup(""));
            }
        }
    }
}
static void sq_cs_restore(SqDb *db, SqTable **backup, int nbackup) {
    sq_tables_free(db->tables, db->ntables);
    db->tables = backup; db->ntables = nbackup; db->cap = nbackup;
}
static int sq_cs_apply(VM *vm, SqDb *db, const unsigned char *data, size_t n,
                       Value filter, int has_filter, Value onconf, int has_onconf,
                       int *res_out, int *malformed_out, int *threw_out, int *misuse_out, int *fkerr_out) {
    *res_out = 1; *malformed_out = 0; *threw_out = 0; *misuse_out = 0; *fkerr_out = 0;
    if (!db || !data || n == 0) return *res_out;
    SqTable **backup = sq_tables_clone(db->tables, db->ntables);
    int nbackup = db->ntables;
    int check_fk = db->foreign_keys;
    SqFkList fk_before; memset(&fk_before, 0, sizeof(fk_before));
    if (check_fk) sq_fk_viol_keys(db, &fk_before);
    size_t pos = 0;
    int malformed = 0, stop = 0;
    while (pos < n && !malformed && !stop && !*misuse_out) {
        unsigned char hdr = data[pos++];
        int patch;
        if (hdr == 'T') patch = 0;
        else if (hdr == 'P') patch = 1;
        else { malformed = 1; break; }
        uint64_t ncv = 0;
        if (!sqcs_get_varint(data, n, &pos, &ncv) || ncv < 1 || ncv > 10000) { malformed = 1; break; }
        int ncol = (int)ncv;
        if (pos + (size_t)ncol > n) { malformed = 1; break; }
        unsigned char *flags = (unsigned char *)xmalloc((size_t)ncol);
        memcpy(flags, data + pos, (size_t)ncol); pos += (size_t)ncol;
        size_t nm0 = pos;
        while (pos < n && data[pos]) pos++;
        if (pos >= n) { free(flags); malformed = 1; break; }
        size_t nlen = pos - nm0; pos++;
        char *tname = (char *)xmalloc(nlen + 1);
        memcpy(tname, data + nm0, nlen); tname[nlen] = 0;
        int active = 1;
        if (has_filter) {
            Value arg = v_str(tname);
            Value fr = call_value(vm, filter, v_undef(), 1, &arg);
            if (vm_stopped(vm)) { free(tname); free(flags); *threw_out = 1; stop = 1; break; }
            active = value_to_bool(fr);
        }
        SqTable *t = active ? sq_find_table(db, tname) : NULL;
        if (t && t->ncol != ncol) t = NULL;
        while (pos < n && data[pos] != 'T' && data[pos] != 'P' && !malformed && !stop && !*misuse_out) {
            if (active) { t = sq_find_table(db, tname); if (t && t->ncol != ncol) t = NULL; }
            unsigned char op = data[pos++];
            if (op != 0x09 && op != 0x12 && op != 0x17) { malformed = 1; break; }
            uint64_t lead = 0;
            if (!sqcs_get_varint(data, n, &pos, &lead)) { malformed = 1; break; }
            (void)lead;
            SqVal *oldv = NULL, *newv = NULL;
            if (op == 0x09) {
                oldv = (SqVal *)sq_calloc((size_t)ncol, sizeof(SqVal));
                for (int i = 0; i < ncol; i++) oldv[i].t = -1;
                if (patch) {
                    for (int i = 0; i < ncol; i++) {
                        if (!flags[i]) continue;
                        if (!sqcs_get_val(data, n, &pos, &oldv[i])) { malformed = 1; break; }
                    }
                } else {
                    for (int i = 0; i < ncol; i++) if (!sqcs_get_val(data, n, &pos, &oldv[i])) { malformed = 1; break; }
                }
                if (!malformed && t) {
                    if (!sq_cs_apply_record(vm, db, t, op, patch, oldv, NULL, ncol, onconf, has_onconf, res_out, threw_out, misuse_out)) stop = 1;
                }
                sqcs_vfree_arr(oldv, ncol);
            } else if (op == 0x12) {
                newv = (SqVal *)sq_calloc((size_t)ncol, sizeof(SqVal));
                for (int i = 0; i < ncol; i++) newv[i].t = -1;
                for (int i = 0; i < ncol; i++) if (!sqcs_get_val(data, n, &pos, &newv[i])) { malformed = 1; break; }
                if (!malformed && t) {
                    if (!sq_cs_apply_record(vm, db, t, op, patch, NULL, newv, ncol, onconf, has_onconf, res_out, threw_out, misuse_out)) stop = 1;
                }
                sqcs_vfree_arr(newv, ncol);
            } else {
                newv = (SqVal *)sq_calloc((size_t)ncol, sizeof(SqVal));
                for (int i = 0; i < ncol; i++) newv[i].t = -1;
                if (!patch) {
                    oldv = (SqVal *)sq_calloc((size_t)ncol, sizeof(SqVal));
                    for (int i = 0; i < ncol; i++) oldv[i].t = -1;
                    for (int i = 0; i < ncol; i++) if (!sqcs_get_val(data, n, &pos, &oldv[i])) { malformed = 1; break; }
                }
                if (!malformed) {
                    for (int i = 0; i < ncol; i++) if (!sqcs_get_val(data, n, &pos, &newv[i])) { malformed = 1; break; }
                }
                if (!malformed && t) {
                    if (!sq_cs_apply_record(vm, db, t, op, patch, oldv, newv, ncol, onconf, has_onconf, res_out, threw_out, misuse_out)) stop = 1;
                }
                if (oldv) sqcs_vfree_arr(oldv, ncol);
                sqcs_vfree_arr(newv, ncol);
            }
        }
        free(tname); free(flags);
    }
    if (malformed || stop || *misuse_out) {
        sq_cs_restore(db, backup, nbackup);
        sq_fk_list_free(&fk_before);
        if (malformed) { *malformed_out = 1; *res_out = 0; }
        if (stop && !malformed) *res_out = 0;
        return 0;
    }
    if (check_fk && fk_before.n >= 0) {
        SqFkList fk_after; memset(&fk_after, 0, sizeof(fk_after));
        sq_fk_viol_keys(db, &fk_after);
        int newfk = 0;
        for (int i = 0; i < fk_after.n && !newfk; i++) {
            if (!sq_fk_list_has(&fk_before, fk_after.keys[i])) newfk = 1;
        }
        sq_fk_list_free(&fk_after);
        if (newfk) {
            int omit = 0;
            if (has_onconf) {
                Value arg = v_num(5);
                Value rv = call_value(vm, onconf, v_undef(), 1, &arg);
                if (vm_stopped(vm)) {
                    sq_cs_restore(db, backup, nbackup);
                    sq_fk_list_free(&fk_before);
                    *threw_out = 1; *res_out = 0;
                    return 0;
                }
                if (rv.t == V_NUM && !isnan(rv.u.n) && rv.u.n == 0.0) omit = 1;
            }
            if (!omit) {
                sq_cs_restore(db, backup, nbackup);
                sq_fk_list_free(&fk_before);
                *fkerr_out = 1; *res_out = 0;
                return 0;
            }
        }
    }
    sq_fk_list_free(&fk_before);
    sq_tables_free(backup, nbackup);
    if (db->path && db->path[0] && strcmp(db->path, ":memory:") != 0) sq_db_save(db);
    *res_out = 1;
    return 1;
}

static Value sq_global_sym(VM *vm, const char *desc);
static Value msql_native(VM *vm, Value thisv, int argc, Value *argv, double mode, const char *name, Obj *fn) {
    (void)fn;
    if (mode == 15100) { /* DatabaseSync constructor */
        if (!vm->native_constructing) { sq_throw_code(vm, "TypeError", "ERR_CONSTRUCT_CALL_REQUIRED", "Cannot call constructor without `new`"); return v_undef(); }
        if (argc < 1 || argv[0].t != V_STR) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"path\" argument must be of type string."); return v_undef(); }
        char *path = xstrdup(argv[0].u.s ? argv[0].u.s : "");
        int do_open = 1;
        int opt_fk = -1; int opt_timeout = -1; int opt_ro = 0;
        int opt_bare = 1, opt_unknown = 0, opt_bigint = 0, opt_arrays = 0;
        if (argc > 1 && argv[1].t == V_OBJ && argv[1].u.o) {
            Value ov = get_property(vm, argv[1], "open"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (ov.t != V_UNDEF) do_open = value_to_bool(ov);
            Value fv = get_property(vm, argv[1], "enableForeignKeyConstraints"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (fv.t != V_UNDEF) opt_fk = value_to_bool(fv);
            Value tv = get_property(vm, argv[1], "timeout"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (tv.t != V_UNDEF) opt_timeout = (int)value_to_number(tv);
            Value rv = get_property(vm, argv[1], "readOnly"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
            else if (rv.t != V_UNDEF) opt_ro = value_to_bool(rv);
            const char *optnames[4] = {"allowBareNamedParameters", "allowUnknownNamedParameters", "readBigInts", "returnArrays"};
            int *optptrs[4] = {&opt_bare, &opt_unknown, &opt_bigint, &opt_arrays};
            for (int oi = 0; oi < 4; oi++) {
                Value qv = get_property(vm, argv[1], optnames[oi]);
                if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
                else if (qv.t != V_UNDEF) *optptrs[oi] = value_to_bool(qv);
            }
        }
        SqDb *db = (SqDb *)xmalloc(sizeof(SqDb)); memset(db, 0, sizeof(*db));
        db->path = path; db->open = 0; db->tx = 0; db->foreign_keys = opt_fk >= 0 ? opt_fk : 1;
        db->read_only = opt_ro;
        db->opt_allow_bare = opt_bare; db->opt_allow_unknown = opt_unknown;
        db->opt_read_bigints = opt_bigint; db->opt_return_arrays = opt_arrays;
        db->cache_size = -2000; db->busy_timeout = opt_timeout >= 0 ? opt_timeout : 0; db->synchronous = 2; db->temp_store = 0;
        db->trusted_schema = 1; db->query_only = 0; db->max_page_count = 4294967294LL;
        db->auto_vacuum = 0; db->journal_size_limit = -1; db->read_uncommitted = 0;
        db->reverse_unordered_selects = 0; db->ignore_check_constraints = 0; db->legacy_alter_table = 0;
        db->writable_schema = 0; db->full_column_names = 0; db->short_column_names = 1;
        db->count_changes = 0; db->empty_result_callbacks = 0; db->wal_autocheckpoint = 1000;
        db->threads = 0; db->soft_heap_limit = 0; db->hard_heap_limit = 0; db->secure_delete = 0;
        db->automatic_index = 1; db->cache_spill = 483; db->analysis_limit = 0; db->locking_excl = 0;
        snprintf(db->journal_mode, sizeof(db->journal_mode), "delete");
        if (do_open) {
            if (path[0] && strcmp(path, ":memory:")) {
                if (!sq_db_load(db)) { sq_db_free(db); sq_throw_sql(vm, "file is not a database"); return v_undef(); }
                struct stat st; if (stat(path, &st) != 0) sq_db_save(db);
            }
            db->open = 1;
        }
        int id = sq_add_db(db);
        if (!id) { sq_db_free(db); sq_throw_sql(vm, "out of database slots"); return v_undef(); }
        Obj *o = obj_new(OBJ_OBJECT); o->proto = sq_db_proto_get(vm); o->helper_items = v_num(id);
        Value g1 = modx_fn(vm, "isOpen", 15110, v_undef()); obj_define_accessor(o, "isOpen", g1, v_undef());
        Value g2 = modx_fn(vm, "isTransaction", 15110, v_undef()); obj_define_accessor(o, "isTransaction", g2, v_undef());
        { Prop *op1 = obj_find_prop(o, "isOpen"); if (op1) op1->configurable = 0;
          Prop *op2 = obj_find_prop(o, "isTransaction"); if (op2) op2->configurable = 0; }
        {
            Value stv = sq_global_sym(vm, "sqlite-type");
            char *stk = value_to_property_key(vm, stv);
            obj_set(o, stk, v_str("node:sqlite"));
            free(stk);
        }
        /* keep key order isOpen,isTransaction */
        return v_obj(o);
    }
    if (mode == 15120) { if (!vm->native_constructing) sq_throw_code(vm, "TypeError", "ERR_ILLEGAL_CONSTRUCTOR", "Illegal constructor"); else sq_throw_code(vm, "TypeError", "ERR_ILLEGAL_CONSTRUCTOR", "Illegal constructor"); return v_undef(); }
    if (mode == 15110) {
        SqDb *db = sq_db_get_this(thisv);
        if (!db) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
        if (name && strstr(name, "isTransaction")) return v_bool(db->tx ? 1 : 0);
        return v_bool(db->open ? 1 : 0);
    }
    if (mode >= 15101 && mode < 15120) {
        SqDb *db = NULL;
        if (mode != 15101 && mode != 15102 && mode != 15103 && mode != 15104 && mode != 15105 && mode != 15106 && mode != 15107 && mode != 15108 && mode != 15109 && mode != 15111 && mode != 15112 && mode != 15113) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
        if (mode == 15101) { /* open */
            db = sq_db_get_this(thisv); if (!db) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
            if (db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is already open"); return v_undef(); }
            if (db->path[0] && strcmp(db->path, ":memory:")) { if (!sq_db_load(db)) { sq_throw_sql(vm, "file is not a database"); return v_undef(); } }
            db->open = 1; return v_undef();
        }
        if (mode == 15106) { /* location */
            db = sq_db_get_this(thisv); if (!db) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
            if (!db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return v_undef(); }
            if (!db->path || !db->path[0] || !strcmp(db->path, ":memory:")) return v_null();
            return v_str(db->path);
        }
        if (mode == 15102) { /* close */
            db = sq_db_get_this(thisv); if (!db) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
            if (!db->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return v_undef(); }
            if (db->tx) db->tx = 0;
            sq_savepoints_clear(db);
            sq_db_save(db);
            sq_tables_free(db->tables, db->ntables); db->tables = NULL; db->ntables = 0; db->cap = 0;
            sq_tables_free(db->snap, db->nsnap); db->snap = NULL; db->nsnap = 0;
            sq_func_free(db->funcs); db->funcs = NULL;
            sq_db_clear_views(db);
            sq_db_clear_indexes(db);
            sq_db_clear_triggers(db);
            sq_tx_ddl_clear(db);
            db->schema_seq = 0; db->master_active = 0; db->temp_used = 0;
            db->open = 0; return v_undef();
        }
        if (mode == 15113) { /* [Symbol.for('nodejs.dispose')](): close, ignoring errors */
            db = sq_db_get_this(thisv);
            if (!db || !db->open) return v_undef();
            if (db->tx) db->tx = 0;
            sq_savepoints_clear(db);
            sq_db_save(db);
            sq_tables_free(db->tables, db->ntables); db->tables = NULL; db->ntables = 0; db->cap = 0;
            sq_tables_free(db->snap, db->nsnap); db->snap = NULL; db->nsnap = 0;
            sq_func_free(db->funcs); db->funcs = NULL;
            sq_db_clear_views(db);
            sq_db_clear_indexes(db);
            sq_db_clear_triggers(db);
            sq_tx_ddl_clear(db);
            db->schema_seq = 0; db->master_active = 0; db->temp_used = 0;
            db->open = 0; return v_undef();
        }
        if (mode == 15103) { /* prepare */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            if (argc < 1 || argv[0].t != V_STR) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"sql\" argument must be of type string."); return v_undef(); }
            const char *sql = argv[0].u.s ? argv[0].u.s : "";
            SqTokList tl; sq_tokenize(sql, &tl);
            if (tl.err) { char m[300]; snprintf(m, sizeof(m), "%s", tl.errmsg); sq_tok_free(&tl); sq_throw_sql(vm, m); return v_undef(); }
            SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = sql; p.pos = 0;
            while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
            if (sq_cur(&p)->kind == SQ_TK_EOF) { sq_tok_free(&tl); sq_throw_sql(vm, "SQL string cannot be empty"); return v_undef(); }
            int p0 = p.pos;
            SqStmt *ast = sq_parse_stmt(&p);
            if (ast && !p.err) ast->src_sql = sq_stmt_src_slice(sql, &tl, p0, p.pos < tl.n ? p.pos : tl.n - 1);
            if (!ast || p.err) {
                char m[320]; snprintf(m, sizeof(m), "near \"%s\": syntax error", p.errmsg[0] ? p.errmsg : "syntax error");
                if (p.errmsg[0]) snprintf(m, sizeof(m), "%s", p.errmsg);
                sq_stmt_free(ast); sq_tok_free(&tl); sq_throw_sql(vm, m); return v_undef();
            }
            if (sq_is_ch(sq_cur(&p), ";")) { /* sqlite3_prepare compiles first statement, tail is ignored */ }
            else if (sq_cur(&p)->kind != SQ_TK_EOF) {
                SqTok *lt = sq_cur(&p); char rem[260];
                snprintf(rem, sizeof(rem), "near \"%s\": syntax error", lt->s ? lt->s : "");
                sq_stmt_free(ast); sq_tok_free(&tl); sq_throw_sql(vm, rem); return v_undef();
            }
            int maxparam = 0;
            for (int ti = 0; ti < tl.n; ti++) if (tl.t[ti].kind == SQ_TK_PARAM) maxparam++;
            sq_tok_free(&tl);
            SqStatement *st = (SqStatement *)xmalloc(sizeof(SqStatement)); memset(st, 0, sizeof(*st));
            st->db_id = sq_db_id(db); st->sql = xstrdup(sql); st->ast = ast; st->max_param = maxparam;
            st->allow_bare = db->opt_allow_bare; st->allow_unknown = db->opt_allow_unknown;
            st->read_bigints = db->opt_read_bigints; st->return_arrays = db->opt_return_arrays;
            int id = sq_add_stmt(st);
            Obj *so = obj_new(OBJ_OBJECT); so->proto = sq_stmt_proto_get(vm); so->helper_items = v_num(id);
            obj_set(so, "sourceSQL", v_str(sql));
            { SqBind eb; memset(&eb, 0, sizeof(eb)); char *e0 = sq_expand_sql(vm, sql, &eb); obj_set(so, "expandedSQL", v_str(e0)); free(e0); }
            return v_obj(so);
        }
        if (mode == 15104) { /* exec */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            if (argc < 1 || argv[0].t != V_STR) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"sql\" argument must be of type string."); return v_undef(); }
            SqTokList tl; sq_tokenize(argv[0].u.s ? argv[0].u.s : "", &tl);
            if (tl.err) { char m[300]; snprintf(m, sizeof(m), "%s", tl.errmsg); sq_tok_free(&tl); sq_throw_sql(vm, m); return v_undef(); }
            SqParser p; memset(&p, 0, sizeof(p)); p.tl = tl; p.src = argv[0].u.s ? argv[0].u.s : ""; p.pos = 0;
            while (!vm_stopped(vm) && sq_cur(&p)->kind != SQ_TK_EOF) {
                while (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
                if (sq_cur(&p)->kind == SQ_TK_EOF) break;
                int p0 = p.pos;
                SqStmt *ast = sq_parse_stmt(&p);
                if (ast && !p.err) ast->src_sql = sq_stmt_src_slice(argv[0].u.s ? argv[0].u.s : "", &tl, p0, p.pos < tl.n ? p.pos : tl.n - 1);
                if (!ast || p.err) { sq_stmt_free(ast); char m[320]; snprintf(m, sizeof(m), "%s", p.errmsg[0] ? p.errmsg : "syntax error"); sq_throw_sql(vm, m); break; }
                if (!sq_is_ch(sq_cur(&p), ";") && sq_cur(&p)->kind != SQ_TK_EOF) { sq_stmt_free(ast); char m[200]; snprintf(m, sizeof(m), "near \"%s\": syntax error", sq_cur(&p)->s ? sq_cur(&p)->s : ""); sq_throw_sql(vm, m); break; }
                if (sq_is_ch(sq_cur(&p), ";")) sq_next(&p);
                SqBind b; memset(&b, 0, sizeof(b)); b.allow_bare = 1;
                SqResult res; memset(&res, 0, sizeof(res));
                sq_fts_reset_query();
                int ok = sq_exec_stmt(vm, db, ast, &b, &res, NULL, NULL);
                sq_result_free(&res); sq_stmt_free(ast);
                if (!ok) break;
            }
            sq_tok_free(&tl);
            return v_undef();
        }
        if (mode == 15105 || mode == 15107) { /* function / aggregate */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            if (argc < 2 || argv[0].t != V_STR) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"name\" argument must be of type string."); return v_undef(); }
            char *fname = xstrdup(argv[0].u.s ? argv[0].u.s : "");
            if (mode == 15105) {
                Value fnv = argc >= 3 ? argv[2] : argv[1];
                if (!value_is_callable_value(fnv)) { free(fname); sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"function\" argument must be of type function."); return v_undef(); }
                int varargs = 0;
                if (argc >= 3 && argv[1].t == V_OBJ && argv[1].u.o) { Value vv = get_property(vm, argv[1], "varargs"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (vv.t != V_UNDEF) varargs = value_to_bool(vv); }
                SqFunc *f = (SqFunc *)xmalloc(sizeof(SqFunc)); memset(f, 0, sizeof(*f)); f->name = fname; f->fn = fnv; f->aggregate = 0;
                Value lv = get_property(vm, fnv, "length"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); lv = v_num(0); }
                f->nargs = varargs ? -1 : (int)value_to_number(lv);
                /* replace existing */
                SqFunc **pp = &db->funcs; while (*pp) { if (!strcasecmp((*pp)->name, fname)) { SqFunc *old = *pp; *pp = old->next; free(old->name); free(old); } else pp = &(*pp)->next; }
                f->next = db->funcs; db->funcs = f;
                return v_undef();
            } else {
                Value opts = argv[1];
                if (opts.t != V_OBJ || !opts.u.o) { free(fname); sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be of type object."); return v_undef(); }
                Value step = get_property(vm, opts, "step"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); step = v_undef(); }
                if (!value_is_callable_value(step)) { free(fname); sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.step\" argument must be of type function."); return v_undef(); }
                Value start = get_property(vm, opts, "start"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); start = v_undef(); }
                Value result = get_property(vm, opts, "result"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); result = v_undef(); }
                Value inverse = get_property(vm, opts, "inverse"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); inverse = v_undef(); }
                int varargs = 0; Value vv = get_property(vm, opts, "varargs"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); } else if (vv.t != V_UNDEF) varargs = value_to_bool(vv);
                SqFunc *f = (SqFunc *)xmalloc(sizeof(SqFunc)); memset(f, 0, sizeof(*f)); f->name = fname; f->fn = step; f->start = start; f->result = result; f->inverse = inverse; f->aggregate = 1;
                Value lv = get_property(vm, step, "length"); if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); lv = v_num(0); }
                f->nargs = varargs ? -1 : (int)value_to_number(lv);
                SqFunc **pp = &db->funcs; while (*pp) { if (!strcasecmp((*pp)->name, fname)) { SqFunc *old = *pp; *pp = old->next; free(old->name); free(old); } else pp = &(*pp)->next; }
                f->next = db->funcs; db->funcs = f;
                return v_undef();
            }
        }
        if (mode == 15108) { /* createSession */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            if (argc >= 1 && argv[0].t != V_UNDEF) {
                if (argv[0].t != V_OBJ || !argv[0].u.o) {
                    sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be an object.");
                    return v_undef();
                }
            }
            if (g_sqsess_n >= 128) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "too many sessions"); return v_undef(); }
            SqSession *ss = (SqSession *)sq_calloc(1, sizeof(SqSession));
            ss->db = db; ss->closed = 0;
            ss->base = sq_tables_clone(db->tables, db->ntables);
            ss->nbase = db->ntables;
            g_sqsess[g_sqsess_n++] = ss;
            Obj *so = obj_new(OBJ_OBJECT);
            so->proto = sq_sess_proto_get(vm);
            so->helper_items = v_num((double)g_sqsess_n);
            return v_obj(so);
        }
        if (mode == 15109) { /* applyChangeset */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            if (argc < 1 || argv[0].t != V_OBJ || !argv[0].u.o || argv[0].u.o->ta_kind <= 0 ||
                ta_id_of_kind(argv[0].u.o->ta_kind) != B_UINT8ARRAY) {
                sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"changeset\" argument must be a Uint8Array.");
                return v_undef();
            }
            Value filter = v_undef(), onconf = v_undef();
            int has_filter = 0, has_onconf = 0;
            if (argc >= 2 && argv[1].t != V_UNDEF) {
                if (argv[1].t != V_OBJ || !argv[1].u.o) {
                    sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be an object.");
                    return v_undef();
                }
                Value fv = get_property(vm, argv[1], "filter");
                if (vm_stopped(vm)) return v_undef();
                if (fv.t != V_UNDEF) {
                    if (!value_is_callable_value(fv)) {
                        sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.filter\" argument must be a function.");
                        return v_undef();
                    }
                    filter = fv; has_filter = 1;
                }
                Value ov = get_property(vm, argv[1], "onConflict");
                if (vm_stopped(vm)) return v_undef();
                if (ov.t != V_UNDEF) {
                    if (!value_is_callable_value(ov)) {
                        sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.onConflict\" argument must be a function.");
                        return v_undef();
                    }
                    onconf = ov; has_onconf = 1;
                }
            }
            Obj *ta = argv[0].u.o;
            int len = ta->ta_length > 0 ? ta->ta_length : 0;
            unsigned char *data = len > 0 ? (unsigned char *)xmalloc((size_t)len) : NULL;
            int bad = 0;
            for (int i = 0; i < len; i++) {
                double dv = 0;
                if (!ta_view_get_num(ta, i, &dv)) { bad = 1; break; }
                data[i] = (unsigned char)((long long)dv & 0xff);
            }
            int result = 0, malformed = 0, threw = 0, misuse = 0, fkerr = 0;
            if (!bad) sq_cs_apply(vm, db, data, (size_t)len, filter, has_filter, onconf, has_onconf, &result, &malformed, &threw, &misuse, &fkerr);
            else malformed = 1;
            free(data);
            if (threw) return v_undef();
            if (fkerr) {
                sq_throw_code(vm, "Error", "ERR_SQLITE_ERROR", "constraint failed");
                if (vm->thrown.t == V_OBJ && vm->thrown.u.o) {
                    obj_set(vm->thrown.u.o, "errcode", v_num(787));
                    obj_set(vm->thrown.u.o, "errstr", v_str("constraint failed"));
                }
                return v_undef();
            }
            if (misuse) {
                sq_throw_code(vm, "Error", "ERR_SQLITE_ERROR", "bad parameter or other API misuse");
                if (vm->thrown.t == V_OBJ && vm->thrown.u.o) obj_set(vm->thrown.u.o, "errcode", v_num(21));
                return v_undef();
            }
            if (malformed) {
                sq_throw_code(vm, "Error", "ERR_SQLITE_ERROR", "database disk image is malformed");
                return v_undef();
            }
            return v_bool(result);
        }
        if (mode == 15111) { /* enableLoadExtension */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            return v_undef();
        }
        if (mode == 15112) { /* loadExtension */
            if (!sq_check_open(vm, thisv, &db)) return v_undef();
            sq_throw_sql(vm, "not authorized");
            return v_undef();
        }
        return v_undef();
    }
    if (mode >= 15121 && mode <= 15129) return sq_run_stmt_mode(vm, thisv, argc, argv, (int)mode);
    if (mode == 15159) return thisv; /* iterator[Symbol.iterator] */
    if (mode == 15160 || mode == 15161) { /* iterator.next() / iterator.return() */
        Value rows = (thisv.t == V_OBJ && thisv.u.o) ? obj_get(thisv.u.o, "\001rows") : v_undef();
        if (rows.t != V_OBJ || !rows.u.o || rows.u.o->type != OBJ_ARRAY) { vm_throw_named(vm, "TypeError", "Illegal invocation"); return v_undef(); }
        Value idxv = obj_get(thisv.u.o, "\001idx");
        int idx = (int)value_to_number(idxv);
        Obj *res = obj_new(OBJ_OBJECT); res->proto = vm->object_proto;
        if (mode == 15160 && rows.t == V_OBJ && rows.u.o && rows.u.o->type == OBJ_ARRAY && idx < rows.u.o->len) {
            obj_set(res, "done", v_bool(0));
            obj_set(res, "value", rows.u.o->items[idx]);
            obj_set(thisv.u.o, "\001idx", v_num(idx + 1));
        } else {
            if (mode == 15161 || (rows.t == V_OBJ && rows.u.o && idx < rows.u.o->len)) obj_set(thisv.u.o, "\001idx", v_num(0x3fffffff));
            obj_set(res, "done", v_bool(1));
            obj_set(res, "value", v_null());
        }
        return v_obj(res);
    }
    if (mode == 15170) { /* backup */
        if (argc < 1) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"sourceDb\" argument must be an instance of DatabaseSync."); return v_undef(); }
        SqDb *src = sq_db_get_this(argv[0]);
        if (!src) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"sourceDb\" argument must be an instance of DatabaseSync."); return v_undef(); }
        if (!src->open) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "database is not open"); return v_undef(); }
        if (argc < 2 || argv[1].t != V_STR) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"destination\" argument must be a string."); return v_undef(); }
        const char *path = argv[1].u.s ? argv[1].u.s : "";
        int rate = 200, has_progress = 0; Value progress = v_undef();
        if (argc >= 3 && argv[2].t != V_UNDEF) {
            if (argv[2].t != V_OBJ || !argv[2].u.o) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options\" argument must be an object."); return v_undef(); }
            Value rv = get_property(vm, argv[2], "rate");
            if (vm_stopped(vm)) return v_undef();
            if (rv.t != V_UNDEF) {
                double rd = rv.t == V_NUM ? rv.u.n : 0.0;
                if (rv.t != V_NUM || isnan(rd) || isinf(rd) || rd != floor(rd) || rd > 2147483647.0 || rd < -2147483647.0) {
                    sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.rate\" argument must be an integer.");
                    return v_undef();
                }
                rate = (int)rd;
            }
            Value pv = get_property(vm, argv[2], "progress");
            if (vm_stopped(vm)) return v_undef();
            if (pv.t != V_UNDEF) {
                if (!value_is_callable_value(pv)) { sq_throw_code(vm, "TypeError", "ERR_INVALID_ARG_TYPE", "The \"options.progress\" argument must be a function."); return v_undef(); }
                has_progress = 1; progress = pv;
            }
        }
        double pages = sq_db_struct_pages(src);
        SqDb tmp; sq_backup_prepare(&tmp, src, path);
        int ok = sq_db_save(&tmp);
        sq_backup_shallow_free(&tmp);
        Obj *p = promise_new(vm);
        if (!ok) {
            promise_settle(vm, p, 2, modx_make_error(vm, "Error", "unable to open database file", "ERR_SQLITE_ERROR"));
            return v_obj(p);
        }
        if (has_progress && rate > 0 && pages > 0) {
            for (double done = (double)rate; done < pages; done += (double)rate) {
                Obj *po = obj_new(OBJ_OBJECT); po->proto = vm->object_proto;
                obj_set(po, "totalPages", v_num(pages));
                obj_set(po, "remainingPages", v_num(pages - done));
                Value pa = v_obj(po);
                call_value(vm, progress, v_undef(), 1, &pa);
                if (vm_stopped(vm)) { break; }
            }
        }
        promise_settle(vm, p, 1, v_num(pages));
        return v_obj(p);
    }
    if (mode == 15180) {
        sq_throw_code(vm, "TypeError", "ERR_ILLEGAL_CONSTRUCTOR", "Illegal constructor");
        return v_undef();
    }
    if (mode >= 15181 && mode <= 15183) {
        SqSession *ss = sq_sess_get_this(thisv);
        if (!ss) { sq_throw_code(vm, "TypeError", "ERR_INVALID_THIS", "Illegal invocation"); return v_undef(); }
        if (ss->closed) { sq_throw_code(vm, "Error", "ERR_INVALID_STATE", "session is not open"); return v_undef(); }
        if (mode == 15182) {
            sq_tables_free(ss->base, ss->nbase); ss->base = NULL; ss->nbase = 0;
            for (int oi = 0; oi < ss->norder; oi++) free(ss->order[oi]);
            free(ss->order); ss->order = NULL; ss->norder = ss->ordercap = 0;
            ss->closed = 1;
            return v_undef();
        }
        return sq_sess_serialize(vm, ss, mode == 15183);
    }
    return v_undef();
}

static Obj *sq_stmt_proto_get(VM *vm) {
    if (g_sqstmt_proto) return g_sqstmt_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    const char *ms[] = {"iterate", "all", "get", "run", "columns", "setAllowBareNamedParameters", "setAllowUnknownNamedParameters", "setReadBigInts", "setReturnArrays"};
    double modes[] = {15121, 15122, 15123, 15124, 15125, 15126, 15127, 15128, 15129};
    for (int i = 0; i < 9; i++) obj_set(p, ms[i], modn_new_fn(ms[i], modes[i]));
    Value ctor = modx_fn(vm, "StatementSync", 15120, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "StatementSync", 0);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    g_sqstmt_ctor = ctor;
    obj_set(p, "constructor", ctor);
    g_sqstmt_proto = p;
    return p;
}
static Value sq_global_sym(VM *vm, const char *desc) {
    if (!vm->symbol_registry) vm->symbol_registry = obj_new(OBJ_OBJECT);
    Prop *pr = obj_find_prop(vm->symbol_registry, desc);
    if (pr) return pr->val;
    char nm[96]; snprintf(nm, sizeof(nm), "Symbol(%s)", desc);
    Obj *sym = obj_new(OBJ_SYMBOL);
    sym->name = xstrdup(nm); sym->symbol_has_desc = 1; sym->symbol_registered = 1;
    symbol_assign_key(vm, sym); symbol_attach_proto(vm, sym);
    obj_set(vm->symbol_registry, desc, v_obj(sym));
    return v_obj(sym);
}
static Obj *sq_db_proto_get(VM *vm) {
    if (g_sqdb_proto) return g_sqdb_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    const char *ms[] = {"open", "close", "prepare", "exec", "function", "location", "aggregate", "createSession", "applyChangeset", "enableLoadExtension", "loadExtension"};
    double modes[] = {15101, 15102, 15103, 15104, 15105, 15106, 15107, 15108, 15109, 15111, 15112};
    for (int i = 0; i < 11; i++) obj_set(p, ms[i], modn_new_fn(ms[i], modes[i]));
    {
        Value dsym = sq_global_sym(vm, "nodejs.dispose");
        char *dkey = value_to_property_key(vm, dsym);
        Value dfn = modn_new_fn("", 15113);
        if (dfn.t == V_OBJ && dfn.u.o) function_define_meta(dfn.u.o, "", 0);
        obj_set(p, dkey, dfn);
        free(dkey);
    }
    Value ctor = modx_fn(vm, "DatabaseSync", 15100, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "DatabaseSync", 0);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    g_sqdb_ctor = ctor;
    obj_set(p, "constructor", ctor);
    g_sqdb_proto = p;
    return p;
}
static SqSession *sq_sess_get_this(Value thisv) {
    if (thisv.t != V_OBJ || !thisv.u.o) return NULL;
    if (g_sqsess_proto && thisv.u.o->proto != g_sqsess_proto) return NULL;
    int id = (int)value_to_number(thisv.u.o->helper_items);
    if (id <= 0 || id > g_sqsess_n) return NULL;
    SqSession *ss = g_sqsess[id - 1];
    return ss;
}
static Obj *sq_sess_proto_get(VM *vm) {
    if (g_sqsess_proto) return g_sqsess_proto;
    Obj *p = obj_new(OBJ_OBJECT);
    const char *ms[] = {"changeset", "close", "patchset"};
    double modes[] = {15181, 15182, 15183};
    for (int i = 0; i < 3; i++) obj_set(p, ms[i], modn_new_fn(ms[i], modes[i]));
    Value ctor = modx_fn(vm, "Session", 15180, v_undef());
    function_define_meta(ctor.t == V_OBJ ? ctor.u.o : NULL, "Session", 0);
    if (ctor.t == V_OBJ && ctor.u.o) obj_set(ctor.u.o, "prototype", v_obj(p));
    g_sqsess_ctor = ctor;
    obj_set(p, "constructor", ctor);
    g_sqsess_proto = p;
    return p;
}
static void msqlite_gc_mark(void) {
    if (g_sqdb_proto) gc_mark_obj(g_sqdb_proto);
    if (g_sqstmt_proto) gc_mark_obj(g_sqstmt_proto);
    if (g_sqiter_proto) gc_mark_obj(g_sqiter_proto);
    if (g_sqsess_proto) gc_mark_obj(g_sqsess_proto);
    if (g_sqdb_ctor.t == V_OBJ && g_sqdb_ctor.u.o) gc_mark_obj(g_sqdb_ctor.u.o);
    if (g_sqstmt_ctor.t == V_OBJ && g_sqstmt_ctor.u.o) gc_mark_obj(g_sqstmt_ctor.u.o);
    if (g_sqsess_ctor.t == V_OBJ && g_sqsess_ctor.u.o) gc_mark_obj(g_sqsess_ctor.u.o);
    for (int i = 0; i < g_sqdb_count; i++) {
        SqDb *db = g_sqdb[i];
        if (!db) continue;
        for (SqFunc *f = db->funcs; f; f = f->next) {
            gc_mark_value(f->fn); gc_mark_value(f->start); gc_mark_value(f->inverse); gc_mark_value(f->result);
        }
    }
}
static Obj *msql_make_module(VM *vm) {
    g_sqvm = vm;
    Obj *m = obj_new(OBJ_OBJECT);
    Obj *dp = sq_db_proto_get(vm);
    Obj *sp = sq_stmt_proto_get(vm);
    (void)sq_sess_proto_get(vm);
    obj_set(m, "DatabaseSync", g_sqdb_ctor);
    obj_set(m, "StatementSync", g_sqstmt_ctor);
    Obj *c = obj_new(OBJ_OBJECT);
    obj_set(c, "SQLITE_CHANGESET_OMIT", v_num(0));
    obj_set(c, "SQLITE_CHANGESET_REPLACE", v_num(1));
    obj_set(c, "SQLITE_CHANGESET_ABORT", v_num(2));
    obj_set(c, "SQLITE_CHANGESET_DATA", v_num(1));
    obj_set(c, "SQLITE_CHANGESET_NOTFOUND", v_num(2));
    obj_set(c, "SQLITE_CHANGESET_CONFLICT", v_num(3));
    obj_set(c, "SQLITE_CHANGESET_CONSTRAINT", v_num(4));
    obj_set(c, "SQLITE_CHANGESET_FOREIGN_KEY", v_num(5));
    obj_set(m, "constants", v_obj(c));
    Value bk = modx_fn(vm, "backup", 15170, v_undef());
    if (bk.t == V_OBJ && bk.u.o) {
        function_define_meta(bk.u.o, "backup", 2);
        Obj *bp = obj_new(OBJ_OBJECT);
        obj_set(bp, "constructor", bk);
        obj_set(bk.u.o, "prototype", v_obj(bp));
    }
    obj_set(m, "backup", bk);
    (void)dp; (void)sp;
    return m;
}
