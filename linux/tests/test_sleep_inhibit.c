#include "tr_omarchy.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void write_fake(const char *path, const char *body) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0700);
    assert(fd >= 0);
    size_t len = strlen(body);
    assert(write(fd, body, len) == (ssize_t)len);
    assert(close(fd) == 0);
    assert(chmod(path, 0700) == 0);
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--live") == 0) {
        tr_sleep_inhibit_t live;
        tr_sleep_inhibit_init(&live);
        tr_sleep_inhibit_set(&live, true);
        assert(live.pid > 0 && live.pipe_fd >= 0);
        puts("live inhibitor acquired");
        fflush(stdout);
        sleep(4);
        tr_sleep_inhibit_set(&live, false);
        assert(live.pid == -1 && live.pipe_fd == -1);
        puts("live inhibitor released");
        return 0;
    }
    assert(argc == 1);
    char dir[] = "/tmp/tailremote-inhibit-test.XXXXXX";
    assert(mkdtemp(dir));
    char executable[512];
    assert(snprintf(executable, sizeof(executable), "%s/systemd-inhibit", dir) > 0);
    char path_env[1024];
    assert(snprintf(path_env, sizeof(path_env), "%s:/usr/bin:/bin", dir) > 0);
    assert(setenv("PATH", path_env, 1) == 0);

    write_fake(executable,
        "#!/bin/sh\n"
        "[ \"$1\" = --no-ask-password ] || exit 41\n"
        "shift\n"
        "while [ \"$1\" != /bin/sh ]; do shift; done\n"
        "shift\n"
        "exec /bin/sh \"$@\"\n");
    tr_sleep_inhibit_t inh;
    tr_sleep_inhibit_init(&inh);
    tr_sleep_inhibit_set(&inh, true);
    assert(inh.pid > 0 && inh.pipe_fd >= 0);
    tr_sleep_inhibit_set(&inh, true);
    assert(inh.pid > 0);
    tr_sleep_inhibit_set(&inh, false);
    assert(inh.pid == -1 && inh.pipe_fd == -1);

    write_fake(executable, "#!/bin/sh\n[ \"$1\" = --no-ask-password ] || exit 42\nexit 1\n");
    tr_sleep_inhibit_set(&inh, true);
    assert(inh.pid == -1 && inh.pipe_fd == -1);
    tr_sleep_inhibit_set(&inh, false);

    assert(unlink(executable) == 0);
    assert(rmdir(dir) == 0);
    puts("sleep inhibitor acquisition, idempotence, release, and authorization failure tests passed");
    return 0;
}
