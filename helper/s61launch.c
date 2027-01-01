// s61launch: a tiny library the S61 controller script loads with package.loadlib(path, "*").
// Loading it runs start_helper() once, which starts the helper from the same folder as a separate
// process and returns at once: s61helper in the 32-bit build, s61helper64 in the 64-bit build.
// It does nothing else inside the MPC software. It gives the helper execute permission first, so
// the files can reach the MPC by any route, including ones that drop that permission.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <limits.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

enum {
    ENV_VARS_MAX = 1024,
    ENV_VARS_SCAN_MAX = 4096,
    LD_PRELOAD_PREFIX_LEN = 11
};

_Static_assert(ENV_VARS_MAX > 1, "ENV_VARS_MAX must hold at least one entry plus NULL");
_Static_assert(ENV_VARS_SCAN_MAX >= ENV_VARS_MAX, "scan bound must cover ENV_VARS_MAX");
_Static_assert(PATH_MAX >= 256, "PATH_MAX must be large enough for helper paths");

// Object symbol inside this shared library so dladdr() avoids ISO C function-to-object casts.
static const int launch_anchor = 0;

// MPC's environment without LD_PRELOAD. MPC preloads the libraries of its add-ins that way, and
// the helper must not load them too. Falls back to the environment as it is if it exceeds bounds.
static char **build_environment(char *copy[ENV_VARS_MAX]) {
    if (environ == NULL || copy == NULL) {
        return environ;
    }
    size_t kept = 0;
    size_t index = 0;
    while (index < ENV_VARS_SCAN_MAX && environ[index] != NULL) {
        if (strncmp(environ[index], "LD_PRELOAD=", LD_PRELOAD_PREFIX_LEN) != 0) {
            if (kept >= ENV_VARS_MAX - 1) {
                return environ;
            }
            copy[kept] = environ[index];
            kept++;
        }
        index++;
    }
    if (index == ENV_VARS_SCAN_MAX && environ[index] != NULL) {
        return environ;
    }
    copy[kept] = NULL;
    return copy;
}

static int resolve_helper_path(char path[PATH_MAX]) {
    Dl_info info;
    if (dladdr(&launch_anchor, &info) == 0 || info.dli_fname == NULL) {
        return 0;
    }
    size_t len = strlen(info.dli_fname);
    if (len == 0 || len >= PATH_MAX) {
        return 0;
    }
    memcpy(path, info.dli_fname, len + 1);
    char *slash = strrchr(path, '/');
    if (slash == NULL) {
        return 0;
    }
#if defined(__aarch64__)
    const char exe[] = "s61helper64";  // Gen 2 MPCs: 64-bit only
#else
    const char exe[] = "s61helper";    // Gen 1 MPCs: 32-bit
#endif
    size_t prefix_len = (size_t)(slash + 1 - path);
    if (prefix_len + sizeof(exe) > PATH_MAX) {
        return 0;
    }
    memcpy(slash + 1, exe, sizeof(exe));
    return 1;
}

static void spawn_helper(char path[PATH_MAX]) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return;
    }
    if ((st.st_mode & 0111) != 0111) {
        (void)chmod(path, (st.st_mode & 07777) | 0755);
    }

    posix_spawnattr_t attr;
    if (posix_spawnattr_init(&attr) != 0) {
        return;
    }

    sigset_t none;
    sigset_t all;
    (void)sigemptyset(&none);
    (void)sigfillset(&all);
    (void)posix_spawnattr_setsigmask(&attr, &none);
    (void)posix_spawnattr_setsigdefault(&attr, &all);

    struct sched_param sp = {0};
    (void)posix_spawnattr_setschedpolicy(&attr, SCHED_OTHER);
    (void)posix_spawnattr_setschedparam(&attr, &sp);
    (void)posix_spawnattr_setflags(
        &attr,
        POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF |
            POSIX_SPAWN_SETSCHEDULER | POSIX_SPAWN_SETSID);

    char *argv[] = {path, "--detach", NULL};
    char *env_copy[ENV_VARS_MAX];
    char **env = build_environment(env_copy);
    pid_t pid = -1;
    if (posix_spawn(&pid, path, NULL, &attr, argv, env) == 0 && pid > 0) {
        (void)waitpid(pid, NULL, 0);  // helper forks and this first process exits right away
    }
    (void)posix_spawnattr_destroy(&attr);
}

__attribute__((constructor)) static void start_helper(void) {
    char path[PATH_MAX];
    if (!resolve_helper_path(path)) {
        return;
    }
    spawn_helper(path);
}
