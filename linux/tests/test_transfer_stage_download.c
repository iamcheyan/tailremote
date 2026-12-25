#include "tr_input.h"
#include "transfer/tr_transfer.h"

#undef NDEBUG
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int tr_clipboard_read(char *mime_out, size_t mime_cap, uint8_t **data_out, size_t *len_out) {
    (void)mime_out; (void)mime_cap; (void)data_out; (void)len_out;
    return -1;
}
int tr_clipboard_write(const char *mime, const uint8_t *data, size_t len) {
    (void)mime; (void)data; (void)len;
    return 0;
}

int main(void) {
    char home_template[] = "/tmp/tr-stage-download-XXXXXX";
    char *home = mkdtemp(home_template);
    assert(home != NULL);
    assert(setenv("HOME", home, 1) == 0);

    tr_transfer_t *transfer = tr_transfer_create();
    assert(transfer != NULL);
    static const uint8_t png_bytes[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a, 0x01, 0x02};
    char token[64] = {0};
    char name[256] = {0};
    assert(tr_transfer_stage_download_data(transfer, png_bytes, sizeof(png_bytes),
                                           "clipboard-image.png", token, sizeof(token),
                                           name, sizeof(name)));
    assert(strcmp(name, "clipboard-image.png") == 0);

    char path[1024] = {0};
    char registered_name[256] = {0};
    assert(tr_transfer_lookup_download(transfer, token, path, sizeof(path),
                                       registered_name, sizeof(registered_name)));
    assert(strcmp(registered_name, name) == 0);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    assert(fd >= 0);
    uint8_t got[sizeof(png_bytes)];
    assert(read(fd, got, sizeof(got)) == (ssize_t)sizeof(got));
    close(fd);
    assert(memcmp(got, png_bytes, sizeof(got)) == 0);

    tr_transfer_destroy(transfer);
    assert(unlink(path) == 0);
    char drops[1024], tailremote[1024], cache[1024];
    snprintf(drops, sizeof(drops), "%s/.cache/tailremote/drops", home);
    snprintf(tailremote, sizeof(tailremote), "%s/.cache/tailremote", home);
    snprintf(cache, sizeof(cache), "%s/.cache", home);
    assert(rmdir(drops) == 0);
    assert(rmdir(tailremote) == 0);
    assert(rmdir(cache) == 0);
    assert(rmdir(home) == 0);
    puts("test_transfer_stage_download: PASS");
    return 0;
}
