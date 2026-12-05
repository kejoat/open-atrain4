// LD_PRELOAD shim for building on /mnt/c under WSL (used by build.sh, never shipped).
//
// On a Windows drive, Windows itself (e.g. Defender's on-access scan) briefly keeps files open that were just
// written, and while it does, renaming their folder fails with EACCES. vcpkg renames freshly extracted sources and
// freshly installed packages, so ports fail at random with "file RENAME failed ... Permission denied". This shim
// retries such renames for up to ~30 s and logs each retry to stderr; all other errors pass through unchanged.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <time.h>

typedef int (*rename_fn)(const char*, const char*);
typedef int (*renameat_fn)(int, const char*, int, const char*);

static void pause_ms(long ms) {
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

// Waits 0.1 s, 0.2 s, ... up to 2 s between tries, about 30 s in total.
static int keep_trying(int attempt, const char* from) {
    if (errno != EACCES && errno != EBUSY) {
        return 0;
    }
    if (attempt >= 25) {
        fprintf(stderr, "rename-retry: giving up on %s after %d tries\n", from, attempt);
        return 0;
    }
    fprintf(stderr, "rename-retry: %s locked (try %d), waiting\n", from, attempt + 1);
    pause_ms(attempt < 20 ? 100L * (attempt + 1) : 2000L);
    return 1;
}

int rename(const char* from, const char* to) {
    static rename_fn real = NULL;
    if (real == NULL) {
        real = (rename_fn)dlsym(RTLD_NEXT, "rename");
    }
    int rc = real(from, to);
    for (int attempt = 0; rc != 0 && keep_trying(attempt, from); ++attempt) {
        rc = real(from, to);
    }
    return rc;
}

int renameat(int from_dir, const char* from, int to_dir, const char* to) {
    static renameat_fn real = NULL;
    if (real == NULL) {
        real = (renameat_fn)dlsym(RTLD_NEXT, "renameat");
    }
    int rc = real(from_dir, from, to_dir, to);
    for (int attempt = 0; rc != 0 && keep_trying(attempt, from); ++attempt) {
        rc = real(from_dir, from, to_dir, to);
    }
    return rc;
}
