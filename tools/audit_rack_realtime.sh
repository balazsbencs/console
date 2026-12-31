#!/bin/sh
# Linux/glibc audit of the host integration suite's process callbacks.
set -eu
plugin=${1:-build-release/RetroStudyColorRackNative.clap}
case "$plugin" in
  /*) ;;
  *) plugin="$PWD/$plugin" ;;
esac
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$repo"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cat > "$work/audit.c" <<'EOF'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

extern void *__libc_malloc(size_t);
extern void *__libc_calloc(size_t, size_t);
extern void *__libc_realloc(void *, size_t);
extern void __libc_free(void *);
static _Thread_local int processing;
void audit_processing(int active) { processing = active; }
#define CHECK(name) do { if (processing) { static const char message[] = name " in process\n"; write(2, message, sizeof(message)-1); _exit(99); } } while (0)
void *malloc(size_t n) { CHECK("malloc"); return __libc_malloc(n); }
void *calloc(size_t n, size_t size) { CHECK("calloc"); return __libc_calloc(n,size); }
void *realloc(void *old, size_t n) { CHECK("realloc"); return __libc_realloc(old,n); }
void free(void *old) { CHECK("free"); __libc_free(old); }
FILE *fopen(const char *path, const char *mode) {
    CHECK("fopen");
    FILE *(*next)(const char *, const char *) = dlsym(RTLD_NEXT, "fopen");
    return next(path, mode);
}
int pthread_mutex_lock(pthread_mutex_t *mutex) {
    CHECK("pthread_mutex_lock");
    int (*next)(pthread_mutex_t *) = dlsym(RTLD_NEXT,"pthread_mutex_lock");
    return next(mutex);
}
EOF
${CC:-cc} -shared -fPIC "$work/audit.c" -ldl -o "$work/audit.so"
python3 - "$work" <<'PYTHON'
from pathlib import Path
import sys
host = Path('tests/color_rack_host.c').read_text()
needle = '        assert(p->process(p,&process)==CLAP_PROCESS_CONTINUE);at+=n;'
assert host.count(needle) == 1
host = 'void audit_processing(int active);\n' + host.replace(
    needle,
    '        audit_processing(1);\n'
    '        assert(p->process(p,&process)==CLAP_PROCESS_CONTINUE);\n'
    '        audit_processing(0);\n'
    '        at+=n;',
)
Path(sys.argv[1], 'host.c').write_text(host)
PYTHON
${CC:-cc} -DRETRO_RACK_NATIVE=1 -O2 -std=c11 -Isrc/clap -Ithird_party/clap/include \
  "$work/host.c" "$work/audit.so" -ldl -lm -o "$work/host"
"$work/host" "$plugin"
