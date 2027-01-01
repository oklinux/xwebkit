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
#include <sys/wait.h>
#include <signal.h>
#include <poll.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <sys/utsname.h>
#include <sys/resource.h>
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
static Value mod_cjs_require_native(VM *vm, int argc, Value *argv);
static Value mod_cjs_require_resolve_native(VM *vm, int argc, Value *argv);
static Value mod_node_builtin_native(VM *vm, Value thisv, int argc, Value *argv);
static int mod_is_node_builtin(const char *spec);
static Value mod_node_builtin_exports(VM *vm, const char *spec);
static Value mod_node_builtin_esm(VM *vm, const char *spec);
static void mod_node_init_process(VM *vm);
#include "src/native_dispatch.inc.c"
#include "src/interpreter.inc.c"
#include "src/builtins.inc.c"
#include "src/modules.inc.c"
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s [--module] [--conditions=<name>|-C <name>] <script.js|script.mjs>\n", argv[0]);
        return 2;
    }
    const char *file = NULL;
    const char *extra_args[256];
    int extra_argc = 0;
    int force_module = 0;
    for (int ai = 1; ai < argc; ai++) {
        const char *arg = argv[ai];
        if (!strcmp(arg, "--module")) { force_module = 1; continue; }
        if (!strcmp(arg, "--conditions") || !strcmp(arg, "-C")) {
            if (ai + 1 >= argc) {
                fprintf(stderr, "c-JSC: missing condition name after %s\n", arg);
                return 2;
            }
            mod_add_condition(argv[++ai]);
            continue;
        }
        if (!strncmp(arg, "--conditions=", 13)) { mod_add_condition(arg + 13); continue; }
        if (!strncmp(arg, "-C", 2) && arg[2]) { mod_add_condition(arg + 2); continue; }
        if (!strcmp(arg, "--")) {
            if (ai + 1 < argc) file = argv[++ai];
            break;
        }
        if (arg[0] == '-' && arg[1]) {
            fprintf(stderr, "c-JSC: unknown option %s\n", arg);
            return 2;
        }
        if (!file) file = arg;
        else if (extra_argc < 256) extra_args[extra_argc++] = arg;
    }
    if (!file) {
        fprintf(stderr, "usage: %s [--module] [--conditions=<name>|-C <name>] <script.js|script.mjs>\n", argv[0]);
        return 2;
    }
    size_t flen = strlen(file);
    int is_module = force_module || (flen >= 4 && !strcmp(file + flen - 4, ".mjs"));
    int is_cjs = !is_module && flen >= 4 && !strcmp(file + flen - 4, ".cjs");
    char *src = read_file(file);
    if (!src) {
        fprintf(stderr, "c-JSC: cannot read %s: %s\n", file, strerror(errno));
        return 2;
    }
    Node *program = NULL;
    if (!is_module && !is_cjs) {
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
        Value pv = env_get(vm->global, "process");
        if (pv.t == V_OBJ && pv.u.o) {
            Obj *av = obj_new(OBJ_ARRAY);
            array_push_raw(av, v_str("c-JSC"));
            array_push_raw(av, v_str(file));
            for (int ai = 0; ai < extra_argc; ai++) array_push_raw(av, v_str(extra_args[ai]));
            obj_set(pv.u.o, "argv", v_obj(av));
        }
    }
    {
        char epath[PATH_MAX];
        if (realpath(file, epath)) vm->entry_dir = mod_path_dirname(epath);
        else vm->entry_dir = xstrdup(".");
    }
    if (is_module || is_cjs) {
        char abs[PATH_MAX];
        if (!realpath(file, abs)) {
            fprintf(stderr, "c-JSC: cannot resolve module %s: %s\n", file, strerror(errno));
            return 2;
        }
        if (is_module) module_load_spec(vm, abs, NULL);
        else module_run_cjs_main(vm, abs);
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
    {
        Value pv = env_get(vm->global, "process");
        if (!vm_stopped(vm) && pv.t == V_OBJ && pv.u.o) {
            Value ec = get_property(vm, pv, "exitCode");
            if (!vm_stopped(vm) && ec.t == V_NUM && ec.u.n != 0) return (int)ec.u.n;
            if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
        } else if (vm_stopped(vm)) { vm->throwing = 0; vm->thrown = v_undef(); }
    }
    return 0;
}
