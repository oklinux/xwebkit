#define _GNU_SOURCE
/*
 * c-JSC - JavaScriptCore-compatible engine written in C99.
 *
 * Modular single-translation-unit build:
 *   util / parser / runtime_core / gc / runtime_helpers / dom /
 *   webapi_helpers / native_dispatch / interpreter / builtins.
 * All previously implemented language, DOM and Web API behavior is preserved.
 * Memory management: object registry + mark/sweep staged in gc.inc.c;
 * conservative C-stack scanning plus safe-point collection via gc().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <ctype.h>
#include <stdint.h>
#include <errno.h>
#include <limits.h>
#include <regex.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ucontext.h>

#include "src/util.inc.c"
#include "src/unicode_props.inc.c"
#include "src/unicode_norm.inc.c"
#include "src/unicode_string_props.inc.c"
#include "src/unicode_case.inc.c"
#include "src/rx_engine.inc.c"
#include "src/parser.inc.c"
#include "src/runtime_core.inc.c"
#include "src/gc.inc.c"
#include "src/runtime_helpers.inc.c"
#include "src/dom.inc.c"
#include "src/hvml.inc.c"
#include "src/webapi_helpers.inc.c"
#include "src/intl.inc.c"
static Value module_meta_resolve(VM *vm, Obj *rec, Value spec);
#include "src/native_dispatch.inc.c"
#include "src/interpreter.inc.c"
#include "src/builtins.inc.c"
#include "src/modules.inc.c"
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s [--module] <script.js|script.mjs>\n", argv[0]);
        return 2;
    }
    const char *file = argv[1];
    int force_module = 0;
    if (!strcmp(argv[1], "--module")) {
        if (argc < 3) { fprintf(stderr, "usage: %s --module <script.mjs>\n", argv[0]); return 2; }
        force_module = 1;
        file = argv[2];
    }
    size_t flen = strlen(file);
    int is_module = force_module || (flen >= 4 && !strcmp(file + flen - 4, ".mjs"));
    char *src = read_file(file);
    if (!src) {
        fprintf(stderr, "c-JSC: cannot read %s: %s\n", file, strerror(errno));
        return 2;
    }
    Node *program = NULL;
    if (!is_module) {
        Parser p;
        memset(&p, 0, sizeof(p));
        p.src = src;
        program = parse_program(&p);
        if (p.failed) {
            fprintf(stderr, "SyntaxError: %s\n", p.err);
            return 1;
        }
    }
    char gc_stack_marker;
    gc_set_stack_base(&gc_stack_marker);
    VM *vm = vm_new();
    {
        char epath[PATH_MAX];
        if (realpath(file, epath)) vm->entry_dir = mod_path_dirname(epath);
        else vm->entry_dir = xstrdup(".");
    }
    if (is_module) {
        char abs[PATH_MAX];
        if (!realpath(file, abs)) {
            fprintf(stderr, "c-JSC: cannot resolve module %s: %s\n", file, strerror(errno));
            return 2;
        }
        module_load_spec(vm, abs, NULL);
    } else eval_stmt(vm, vm->global, program);
    if (vm->gc_requested && !vm->throwing) gc_collect(vm);
    if (!vm->failed) promise_drain(vm);
    if (vm->gc_requested && !vm->throwing) gc_collect(vm);
    if (!vm->failed && !vm->throwing) run_tasks(vm);
    if (vm->gc_requested && !vm->throwing) gc_collect(vm);
    if (vm->throwing) {
        char *msg = value_to_cstring(vm, vm->thrown);
        fprintf(stderr, "Uncaught: %s\n", msg);
        free(msg);
        return 1;
    }
    if (vm->failed) {
        fprintf(stderr, "RuntimeError: %s\n", vm->err);
        return 1;
    }
    if (getenv("XCJS_GC_DEBUG")) gc_debug_report(vm);
    return 0;
}
