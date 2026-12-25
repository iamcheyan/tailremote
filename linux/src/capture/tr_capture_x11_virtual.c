#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "tr_capture_x11_virtual.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* One virtual desktop, matching the host's single headless lease. Never attach
 * to, resize, or terminate an X server not spawned and reaped here. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t error_traps_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static struct {
    pid_t server, wm, terminal;
    char directory[128], authority[160], display[32], id[64];
    unsigned char cookie[16];
    bool owns_directory;
    int width, height, fps, refs;
    float scale;
} desktop;
static struct { Display *display; bool owned; } connections[128];

typedef struct { _Atomic(Display *) display; atomic_bool failed; } x_error_trap_t;
static x_error_trap_t error_traps[32];
static int (*previous_x_error_handler)(Display *, XErrorEvent *);

static int dispatch_x_error(Display *display, XErrorEvent *event) {
    for (size_t i = 0; i < sizeof(error_traps) / sizeof(error_traps[0]); ++i) {
        if (atomic_load_explicit(&error_traps[i].display, memory_order_acquire) == display) {
            atomic_store_explicit(&error_traps[i].failed, true, memory_order_release);
            return 0;
        }
    }
    return previous_x_error_handler ? previous_x_error_handler(display, event) : 0;
}

/* Xlib calls exit(1) after an I/O error when no handlers are installed.
 * Keep the long-lived host alive if an Xvfb/XRDP display disappears; callers
 * observe failed requests and tear down or reconnect their own display. */
static int dispatch_x_io_error(Display *display) {
    fprintf(stderr, "[x11] connection to display lost\n");
    (void)display;
    return 0;
}

static void dispatch_x_io_exit(Display *display, void *userdata) {
    (void)display;
    (void)userdata;
    /* Returning from this hook overrides Xlib's default exit(1). */
}


static bool executable_path(const char *name, char *result, size_t capacity) {
    const char *path = getenv("PATH");
    char *copy = strdup(path ? path : "/usr/bin:/bin");
    if (!copy) return false;
    char *save = NULL;
    bool found = false;
    for (char *p = strtok_r(copy, ":", &save); p; p = strtok_r(NULL, ":", &save)) {
        char full[4096];
        if (snprintf(full, sizeof(full), "%s/%s", p, name) < (int)sizeof(full) &&
            access(full, X_OK) == 0) {
            if (strlen(full) < capacity) { snprintf(result, capacity, "%s", full); found = true; }
            break;
        }
    }
    free(copy);
    return found;
}

static bool executable(const char *name) {
    char path[4096];
    return executable_path(name, path, sizeof(path));
}

bool tr_x11_virtual_available(void) {
    return executable("Xvfb") && executable("xfwm4") && executable("xterm") &&
           executable("dbus-run-session");
}

bool tr_x11_virtual_id(const char *id) {
    return id && strncmp(id, "tailremote-xvfb-", 16) == 0;
}

static void reap(pid_t *pid) {
    if (*pid <= 0) return;
    /* A child PID cannot be reused until it is reaped. */
    if (waitpid(*pid, NULL, WNOHANG) == 0) {
        kill(-*pid, SIGTERM);
        for (int i = 0; i < 50; ++i) {
            if (waitpid(*pid, NULL, WNOHANG) != 0) { *pid = 0; return; }
            usleep(10000);
        }
        kill(-*pid, SIGKILL);
        while (waitpid(*pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    *pid = 0;
}

static void remove_private_tree(const char *path, int depth) {
    struct stat st;
    if (depth > 16 || lstat(path, &st) != 0) return;
    if (!S_ISDIR(st.st_mode)) { unlink(path); return; }
    DIR *directory = opendir(path);
    if (!directory) return;
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[4096];
        if (snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) < (int)sizeof(child))
            remove_private_tree(child, depth + 1);
    }
    closedir(directory);
    rmdir(path);
}

static void clear_locked(void) {
    reap(&desktop.terminal);
    reap(&desktop.wm);
    reap(&desktop.server);
    if (desktop.authority[0]) unlink(desktop.authority);
    if (desktop.owns_directory) {
        /* D-Bus activated settings helpers can recreate/flush once after the
         * bus exits. Require the directory to stay gone for a short quiet
         * period rather than accepting the first transient ENOENT. */
        int absent_checks = 0;
        for (int attempt = 0; attempt < 800; ++attempt) {
            struct stat remaining;
            remove_private_tree(desktop.directory, 0);
            if (lstat(desktop.directory, &remaining) != 0 && errno == ENOENT) {
                if (++absent_checks >= 25) break;
            } else {
                absent_checks = 0;
            }
            usleep(10000);
        }
    }
    memset(&desktop, 0, sizeof(desktop));
}

static void cleanup(void) {
    pthread_mutex_lock(&mu);
    clear_locked();
    pthread_mutex_unlock(&mu);
}
static void initialize(void) {
    XInitThreads();
    previous_x_error_handler = XSetErrorHandler(dispatch_x_error);
    (void)XSetIOErrorHandler(dispatch_x_io_error);
    atexit(cleanup);
}

bool tr_x11_error_trap_begin(Display *display) {
    if (!display) return false;
    pthread_once(&once, initialize);
    pthread_mutex_lock(&error_traps_mu);
    for (size_t i = 0; i < sizeof(error_traps) / sizeof(error_traps[0]); ++i) {
        if (atomic_load_explicit(&error_traps[i].display, memory_order_relaxed) == display) {
            pthread_mutex_unlock(&error_traps_mu);
            return false;
        }
    }
    for (size_t i = 0; i < sizeof(error_traps) / sizeof(error_traps[0]); ++i) {
        if (!atomic_load_explicit(&error_traps[i].display, memory_order_relaxed)) {
            atomic_store_explicit(&error_traps[i].failed, false, memory_order_relaxed);
            atomic_store_explicit(&error_traps[i].display, display, memory_order_release);
            pthread_mutex_unlock(&error_traps_mu);
            return true;
        }
    }
    pthread_mutex_unlock(&error_traps_mu);
    return false;
}

bool tr_x11_error_trap_end(Display *display) {
    if (!display) return true;
    XSync(display, False);
    bool found = false, failed = false;
    pthread_mutex_lock(&error_traps_mu);
    for (size_t i = 0; i < sizeof(error_traps) / sizeof(error_traps[0]); ++i) {
        if (atomic_load_explicit(&error_traps[i].display, memory_order_acquire) == display) {
            failed = atomic_load_explicit(&error_traps[i].failed, memory_order_acquire);
            atomic_store_explicit(&error_traps[i].display, NULL, memory_order_release);
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&error_traps_mu);
    return found && !failed;
}


static bool field(FILE *file, const void *bytes, unsigned n) {
    return fputc((n >> 8) & 255, file) != EOF && fputc(n & 255, file) != EOF &&
           (!n || fwrite(bytes, 1, n, file) == n);
}

static bool write_authority(const char *number) {
    int fd = open(desktop.authority, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    FILE *file = fdopen(fd, "wb");
    if (!file) { close(fd); return false; }
    /* FamilyWild; the display number is still matched by Xauthority clients. */
    bool ok = fputc(255, file) != EOF && fputc(255, file) != EOF &&
        field(file, "", 0) && field(file, number, (unsigned)strlen(number)) &&
        field(file, "MIT-MAGIC-COOKIE-1", 18) && field(file, desktop.cookie, 16);
    return fclose(file) == 0 && ok;
}

static pid_t launch(const char *program, const char *argument, bool with_bus) {
    char executable[4096], display_env[64], auth_env[192];
    char config_env[192], cache_env[192], data_env[192];
    if (!executable_path(with_bus ? "dbus-run-session" : program, executable, sizeof(executable))) return -1;
    snprintf(display_env, sizeof(display_env), "DISPLAY=%s", desktop.display);
    snprintf(auth_env, sizeof(auth_env), "XAUTHORITY=%s", desktop.authority);
    snprintf(config_env, sizeof(config_env), "XDG_CONFIG_HOME=%s/config", desktop.directory);
    snprintf(cache_env, sizeof(cache_env), "XDG_CACHE_HOME=%s/cache", desktop.directory);
    snprintf(data_env, sizeof(data_env), "XDG_DATA_HOME=%s/data", desktop.directory);
    extern char **environ;
    size_t count = 0;
    while (environ[count]) ++count;
    char **env = calloc(count + 6, sizeof(*env));
    if (!env) return -1;
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *e = environ[i];
        if (strncmp(e, "DISPLAY=", 8) && strncmp(e, "XAUTHORITY=", 11) &&
            strncmp(e, "SESSION_MANAGER=", 16) && strncmp(e, "WAYLAND_DISPLAY=", 16) &&
            strncmp(e, "DBUS_SESSION_BUS_ADDRESS=", 25) &&
            (!with_bus || (strncmp(e, "XDG_CONFIG_HOME=", 16) &&
                           strncmp(e, "XDG_CACHE_HOME=", 15) && strncmp(e, "XDG_DATA_HOME=", 14))))
            env[n++] = environ[i];
    }
    env[n++] = display_env;
    env[n++] = auth_env;
    if (with_bus) {
        env[n++] = config_env;
        env[n++] = cache_env;
        env[n++] = data_env;
    }
    char *const direct[] = {(char *)program, (char *)argument, NULL};
    char *const bus[] = {"dbus-run-session", "--", (char *)program, (char *)argument, NULL};
    pid_t parent = getpid(), pid = fork();
    if (pid != 0) {
        if (pid > 0) setpgid(pid, pid);
        free(env);
        return pid;
    }
    setpgid(0, 0);
    /* Do not use PR_SET_PDEATHSIG: Linux ties it to the thread that called
     * fork(), and HTTP request threads exit while this desktop is still live.
     * Normal shutdown uses our atexit cleanup; the user service's cgroup owns
     * all descendants and also cleans them up on a crash/restart. */
    if (getppid() != parent) _exit(127);
    int null = open("/dev/null", O_RDWR);
    if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
    execve(executable, with_bus ? bus : direct, env);
    _exit(127);
}

/* Called with mu held; do not let another project Xlib connection observe
 * the custom cookie. Restore default authorization immediately afterward. */
static Display *open_locked(const char *name, bool owned) {
    if (owned) XSetAuthorization("MIT-MAGIC-COOKIE-1", 18, (char *)desktop.cookie, 16);
    Display *display = XOpenDisplay(name);
    if (owned) XSetAuthorization(NULL, 0, NULL, 0);
    if (display) XSetIOErrorExitHandler(display, dispatch_x_io_exit, NULL);
    return display;
}

Display *tr_x11_open_display(const char *output) {
    pthread_once(&once, initialize);
    pthread_mutex_lock(&mu);
    bool owned = tr_x11_virtual_id(output);
    if (owned && (!desktop.server || strcmp(output, desktop.id) != 0)) {
        pthread_mutex_unlock(&mu);
        return NULL;
    }
    int slot = 0;
    while (slot < 128 && connections[slot].display) ++slot;
    Display *display = slot < 128 ? open_locked(owned ? desktop.display : NULL, owned) : NULL;
    if (display) {
        connections[slot].display = display;
        connections[slot].owned = owned;
        if (owned) ++desktop.refs;
    }
    pthread_mutex_unlock(&mu);
    return display;
}

void tr_x11_close_display(Display *display) {
    if (!display) return;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 128; ++i) if (connections[i].display == display) {
        if (connections[i].owned) --desktop.refs;
        connections[i].display = NULL;
        break;
    }
    XCloseDisplay(display);
    pthread_mutex_unlock(&mu);
}

int tr_x11_display_environment(Display *display, char *name, size_t name_capacity,
                               char *authority, size_t authority_capacity) {
    if (!display || !name || !authority) return -1;
    pthread_mutex_lock(&mu);
    int rc = -1;
    for (int i = 0; i < 128; ++i) if (connections[i].display == display && connections[i].owned) {
        if (strlen(desktop.display) < name_capacity && strlen(desktop.authority) < authority_capacity) {
            snprintf(name, name_capacity, "%s", desktop.display);
            snprintf(authority, authority_capacity, "%s", desktop.authority);
            rc = 0;
        }
        break;
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

int tr_x11_virtual_list(tr_display_t *out, int capacity) {
    if (!out || capacity <= 0) return 0;
    pthread_mutex_lock(&mu);
    int count = 0;
    if (desktop.server) {
        memset(out, 0, sizeof(*out));
        snprintf(out->id, sizeof(out->id), "%s", desktop.id);
        snprintf(out->name, sizeof(out->name), "TailRemote virtual desktop (%s)", desktop.display);
        out->width = desktop.width; out->height = desktop.height;
        out->refresh_hz = desktop.fps; out->scale = desktop.scale;
        out->headless = true;
        count = 1;
    }
    pthread_mutex_unlock(&mu);
    return count;
}

int tr_x11_virtual_ensure(int width, int height, int fps, float scale,
                         char *name, size_t capacity) {
    if (width < 640 || height < 480 || width > 7680 || height > 4320 ||
        fps < 1 || fps > 240 || !isfinite(scale) || scale < 1 || scale > 4 ||
        !name || capacity < 64 || !tr_x11_virtual_available()) return -1;
    pthread_once(&once, initialize);
    pthread_mutex_lock(&mu);
    if (desktop.server && desktop.width == width && desktop.height == height) {
        desktop.fps = fps; desktop.scale = scale;
        snprintf(name, capacity, "%s", desktop.id);
        pthread_mutex_unlock(&mu);
        return 0;
    }
    if (desktop.refs) { pthread_mutex_unlock(&mu); return -1; }
    clear_locked();
    snprintf(desktop.directory, sizeof(desktop.directory), "/tmp/tailremote-xvfb-XXXXXX");
    if (!mkdtemp(desktop.directory)) goto fail;
    desktop.owns_directory = true;
    snprintf(desktop.authority, sizeof(desktop.authority), "%s/Xauthority", desktop.directory);
    if (getrandom(desktop.cookie, 16, 0) != 16 || !write_authority("0")) goto fail;
    char xvfb_path[4096];
    if (!executable_path("Xvfb", xvfb_path, sizeof(xvfb_path))) goto fail;
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC) != 0) goto fail;
    char geometry[64], fdarg[24];
    snprintf(geometry, sizeof(geometry), "%dx%dx24", width, height);
    snprintf(fdarg, sizeof(fdarg), "%d", pipefd[1]);
    pid_t parent = getpid();
    desktop.server = fork();
    if (desktop.server == 0) {
        setpgid(0, 0);
        /* See launch(): request-thread exit is not host-process exit. */
        if (getppid() != parent) _exit(127);
        close(pipefd[0]);
        fcntl(pipefd[1], F_SETFD, 0);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
        execl(xvfb_path, "Xvfb", "-displayfd", fdarg, "-screen", "0", geometry,
               "-nolisten", "tcp", "-auth", desktop.authority, "-noreset", (char *)NULL);
        _exit(127);
    }
    if (desktop.server > 0) setpgid(desktop.server, desktop.server);
    close(pipefd[1]);
    struct pollfd ready = {.fd = pipefd[0], .events = POLLIN};
    char number[24] = {0};
    ssize_t n = poll(&ready, 1, 5000) > 0 ? read(pipefd[0], number, sizeof(number) - 1) : -1;
    close(pipefd[0]);
    if (desktop.server < 0 || n <= 0) goto fail;
    char *end = NULL;
    long display_number = strtol(number, &end, 10);
    if (end == number || (*end != '\n' && *end != '\0') || display_number < 0 || display_number > 65535) goto fail;
    snprintf(number, sizeof(number), "%ld", display_number);
    snprintf(desktop.display, sizeof(desktop.display), ":%s", number);
    /* Include the child PID so delete/recreate IDs cannot alias stale clients. */
    snprintf(desktop.id, sizeof(desktop.id), "tailremote-xvfb-%ld-%ld", (long)desktop.server, display_number);
    if (!write_authority(number)) goto fail;
    Display *probe = open_locked(desktop.display, true);
    if (!probe) goto fail;
    bool geometry_ok = DisplayWidth(probe, DefaultScreen(probe)) == width &&
                       DisplayHeight(probe, DefaultScreen(probe)) == height;
    XCloseDisplay(probe);
    if (!geometry_ok) goto fail;
    desktop.width = width; desktop.height = height; desktop.fps = fps; desktop.scale = scale;
    desktop.wm = launch("xfwm4", "--compositor=off", true);
    desktop.terminal = launch("xterm", "-ls", false);
    usleep(250000);
    int wm_status = 0, terminal_status = 0;
    pid_t wm_exit = desktop.wm > 0 ? waitpid(desktop.wm, &wm_status, WNOHANG) : -1;
    pid_t terminal_exit = desktop.terminal > 0 ? waitpid(desktop.terminal, &terminal_status, WNOHANG) : -1;
    if (desktop.wm <= 0 || desktop.terminal <= 0 || wm_exit != 0 || terminal_exit != 0) {
        fprintf(stderr, "[x11] virtual desktop startup failed (wm=%ld status=%d, terminal=%ld status=%d)\n",
                (long)wm_exit, wm_status, (long)terminal_exit, terminal_status);
        goto fail;
    }
    snprintf(name, capacity, "%s", desktop.id);
    pthread_mutex_unlock(&mu);
    return 0;
fail:
    clear_locked();
    pthread_mutex_unlock(&mu);
    return -1;
}

int tr_x11_virtual_remove(const char *id) {
    pthread_mutex_lock(&mu);
    if (!desktop.server || !id || strcmp(id, desktop.id) != 0 || desktop.refs) {
        pthread_mutex_unlock(&mu);
        return -1;
    }
    clear_locked();
    pthread_mutex_unlock(&mu);
    return 0;
}
