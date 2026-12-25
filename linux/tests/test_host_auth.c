#include "host/tr_host_internal.h"
#include "host/tr_tailscale_proxy_peer.h"
#include "tr_settings.h"

#undef NDEBUG
#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool g_trusted_proxy = true;

bool tr_tailscale_is_trusted_loopback_proxy(const char *peer_ip, uint16_t peer_port,
                                            uint16_t server_port) {
    (void)peer_ip;
    (void)peer_port;
    (void)server_port;
    return g_trusted_proxy;
}

uint64_t tr_host_now_ms(void) { return 1000; }
bool tr_host_generate_random_hex(char *out, size_t nbytes) {
    if (!out || nbytes != 16) return false;
    snprintf(out, nbytes * 2 + 1, "%s", "0011223344556677" "8899aabbccddeeff");
    return true;
}
void tr_host_refresh_idle_inhibit_locked(tr_host_t *host) { (void)host; }
bool tr_host_detach_session_locked(tr_host_t *host, tr_session_t *s) { (void)host; (void)s; return false; }
void tr_host_wake_reaper(tr_host_t *host) { (void)host; }
bool tr_host_update_idle_state_locked(tr_host_t *host) { (void)host; return false; }
void tr_host_teardown_session_resources(tr_session_t *s) { (void)s; }

void tr_host_handle_status(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_index_html(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r,
                               bool d, bool i, const char *e) {
    (void)h; (void)r; (void)d; (void)i; (void)e;
    tailhttp_send_bytes(c, 200, "text/html", "", 0, NULL);
}
void tr_host_handle_device(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{\"device\":true}", 15, NULL);
}
void tr_host_handle_wake(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d, bool l) {
    (void)h; (void)r; (void)d; (void)l;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_offer(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d, uint64_t g) {
    (void)h; (void)r; (void)d; (void)g;
    tailhttp_send_error(c, 400, "stub", NULL, false);
}
void tr_host_handle_control_state(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_json(c, 200, "{}", 2, NULL);
}
void tr_host_handle_session_routes(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_displays(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_drop_target(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_clipboard(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r, bool d) {
    (void)h; (void)r; (void)d;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_upload(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}
void tr_host_handle_download(tr_host_t *h, tailhttp_conn_t *c, const tailhttp_req_t *r) {
    (void)h; (void)r;
    tailhttp_send_error(c, 404, "stub", NULL, false);
}

static int send_http_status(uint16_t port, const char *raw_req, char *body, size_t body_cap) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    assert(inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1);
    assert(connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);

    size_t len = strlen(raw_req);
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, raw_req + off, len - off);
        assert(n > 0);
        off += (size_t)n;
    }

    char buf[8192];
    size_t total = 0;
    while (total + 1 < sizeof(buf)) {
        ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
        if (n <= 0) break;
        total += (size_t)n;
    }
    buf[total] = '\0';
    close(fd);

    int status = 0;
    char *sp = strchr(buf, ' ');
    if (sp) status = atoi(sp + 1);
    if (body && body_cap > 0) {
        body[0] = '\0';
        char *sep = strstr(buf, "\r\n\r\n");
        if (sep) snprintf(body, body_cap, "%s", sep + 4);
    }
    return status;
}

static void expect_local(uint16_t port, const char *extra_header, int want) {
    char req[512];
    snprintf(req, sizeof(req),
             "GET /api/device HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "%s"
             "Connection: close\r\n\r\n",
             (unsigned)port, extra_header ? extra_header : "");
    assert(send_http_status(port, req, NULL, 0) == want);
}

static void expect_tailnet(uint16_t port, const char *xff, const char *extra, int want) {
    char req[512];
    snprintf(req, sizeof(req),
             "GET /api/device HTTP/1.1\r\n"
             "Host: linux.ts.net:7443\r\n"
             "X-Forwarded-For: %s\r\n"
             "%s"
             "Connection: close\r\n\r\n",
             xff, extra ? extra : "");
    assert(send_http_status(port, req, NULL, 0) == want);
}

int main(void) {
    char tmpl[] = "/tmp/tr-host-auth-XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);
    char settings_path[512];
    snprintf(settings_path, sizeof(settings_path), "%s/settings.json", dir);
    assert(setenv("TAILREMOTE_SETTINGS_PATH", settings_path, 1) == 0);

    tr_host_t *host = (tr_host_t *)calloc(1, sizeof(*host));
    assert(host != NULL);
    pthread_mutex_init(&host->mu, NULL);
    pthread_mutex_init(&host->direct_ctrl_mu, NULL);
    snprintf(host->local_key, sizeof(host->local_key),
             "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    snprintf(host->direct_token, sizeof(host->direct_token), "A3K9M7");
    host->ts.running = true;
    snprintf(host->ts.url, sizeof(host->ts.url), "https://linux.ts.net:7443");

    assert(tr_host_start_http(host) == 0);
    uint16_t main_port = tailhttp_port(host->http);
    assert(main_port > 0);
    host->direct_http = tr_host_start_direct_listener(host, 0);
    assert(host->direct_http != NULL);
    uint16_t direct_port = tailhttp_port(host->direct_http);
    assert(direct_port > 0);

    char local_header[160];
    snprintf(local_header, sizeof(local_header), "X-TailRemote-Local: %s\r\n", host->local_key);

    /* Local management requests require the per-run capability key. */
    expect_local(main_port, NULL, 403);
    expect_local(main_port, "X-TailRemote-Local: 0000000000000000000000000000000000000000000000000000000000000000\r\n", 403);
    expect_local(main_port, local_header, 200);

    /* Tailnet requests require a root-owned loopback Tailscale proxy peer. */
    expect_tailnet(main_port, "100.64.0.99", NULL, 200);
    g_trusted_proxy = false;
    expect_tailnet(main_port, "100.64.0.99", NULL, 403);
    g_trusted_proxy = true;

    /* Funnel requests and non-tailnet forwarded addresses remain rejected. */
    expect_tailnet(main_port, "100.64.0.99", "Tailscale-Funnel-Request: ?1\r\n", 403);
    expect_tailnet(main_port, "192.168.1.50", NULL, 403);

    char req[512];
    snprintf(req, sizeof(req),
             "GET /api/device HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Cookie: tr_auth=A3K9M7\r\n"
             "Connection: close\r\n\r\n",
             (unsigned)direct_port);
    assert(send_http_status(direct_port, req, NULL, 0) == 200);

    snprintf(req, sizeof(req),
             "GET /api/device HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Connection: close\r\n\r\n",
             (unsigned)direct_port);
    assert(send_http_status(direct_port, req, NULL, 0) == 401);

    /* Direct Mode authentication allows five failures per window, then 429. */
    for (int attempt = 0; attempt < 5; ++attempt) {
        snprintf(req, sizeof(req),
                 "POST /api/auth HTTP/1.1\r\n"
                 "Host: 127.0.0.1:%u\r\n"
                 "Origin: http://127.0.0.1:%u\r\n"
                 "Content-Type: application/json\r\n"
                 "Content-Length: 15\r\n"
                 "Connection: close\r\n\r\n{\"token\":\"bad\"}",
                 (unsigned)direct_port, (unsigned)direct_port);
        assert(send_http_status(direct_port, req, NULL, 0) == 401);
    }
    snprintf(req, sizeof(req),
             "POST /api/auth HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Origin: http://127.0.0.1:%u\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: 15\r\n"
             "Connection: close\r\n\r\n{\"token\":\"bad\"}",
             (unsigned)direct_port, (unsigned)direct_port);
    assert(send_http_status(direct_port, req, NULL, 0) == 429);

    snprintf(req, sizeof(req),
             "POST /api/direct HTTP/1.1\r\n"
             "Host: 127.0.0.1:%u\r\n"
             "Origin: http://127.0.0.1:%u\r\n"
             "Content-Type: application/json\r\n"
             "Content-Length: 2\r\n"
             "Connection: close\r\n\r\n{}",
             (unsigned)main_port, (unsigned)main_port);
    assert(send_http_status(main_port, req, NULL, 0) == 403);

    tailhttp_stop(host->direct_http);
    tailhttp_destroy(host->direct_http);
    tailhttp_stop(host->http);
    tailhttp_destroy(host->http);
    pthread_mutex_destroy(&host->direct_ctrl_mu);
    pthread_mutex_destroy(&host->mu);
    free(host);

    (void)unlink(settings_path);
    (void)rmdir(dir);
    unsetenv("TAILREMOTE_SETTINGS_PATH");

    printf("test_host_auth: PASS\n");
    return 0;
}
