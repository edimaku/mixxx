#include "server.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "page.h"

#define MAX_CLIENTS 24
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_volume, g_mute, g_mic, g_clients;
static time_t g_alive;
static char g_key[32];

static time_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + 100; // never 0
}

void pilot_receive_cc(int cc, int value) {
    pthread_mutex_lock(&g_lock);
    if (cc == CC_VOLUME) g_volume = value;
    if (cc == CC_MUTE) g_mute = value > 0;
    if (cc == CC_MIC) g_mic = value > 0;
    if (cc >= CC_VOLUME && cc <= CC_ALIVE) g_alive = now();
    pthread_mutex_unlock(&g_lock);
}

static void send_all(int fd, const char* p, size_t n) {
    while (n > 0) {
        ssize_t w = send(fd, p, n, 0);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return;
        p += w;
        n -= (size_t)w;
    }
}

static void reply(int fd, const char* status, const char* type, const char* body, size_t n) {
    char h[256];
    int len = snprintf(h, sizeof h,
            "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
            "Cache-Control: no-store\r\nX-Frame-Options: DENY\r\nConnection: close\r\n\r\n",
            status, type, n);
    send_all(fd, h, (size_t)len);
    send_all(fd, body, n);
}

static void reply_state(int fd) {
    char b[96];
    pthread_mutex_lock(&g_lock);
    int ok = g_alive && now() - g_alive <= 3;
    int n = snprintf(b, sizeof b, "{\"v\":%d,\"mute\":%d,\"mic\":%d,\"ok\":%d}",
            g_volume, g_mute, g_mic, ok);
    pthread_mutex_unlock(&g_lock);
    reply(fd, "200 OK", "application/json", b, (size_t)n);
}

// Finds a header value; copies it to out. Returns 1 if present.
static int header(const char* req, const char* name, char* out, size_t cap) {
    size_t nl = strlen(name);
    for (const char* l = strstr(req, "\r\n"); l; l = strstr(l, "\r\n")) {
        l += 2;
        if (strncasecmp(l, name, nl) == 0 && l[nl] == ':') {
            l += nl + 1;
            while (*l == ' ') l++;
            size_t n = strcspn(l, "\r\n");
            if (n >= cap) return 0;
            memcpy(out, l, n);
            out[n] = 0;
            return 1;
        }
    }
    return 0;
}

static void handle(int fd) {
    char buf[8192];
    size_t have = 0;
    char* end = NULL;
    while (have < sizeof buf - 1 && !end) {
        ssize_t r = recv(fd, buf + have, sizeof buf - 1 - have, 0);
        if (r <= 0) return;
        have += (size_t)r;
        buf[have] = 0;
        end = strstr(buf, "\r\n\r\n");
    }
    if (!end) return;
    end[2] = 0;
    char* body = end + 4;
    if (strncmp(buf, "GET / ", 6) == 0) {
        reply(fd, "200 OK", "text/html; charset=utf-8", (const char*)page_html, page_html_len);
        return;
    }
    int get = strncmp(buf, "GET /s ", 7) == 0, post = strncmp(buf, "POST /c ", 8) == 0;
    if (!get && !post) {
        reply(fd, "404 Not Found", "text/plain", "404", 3);
        return;
    }
    char v[64];
    if (!header(buf, "X-Key", v, sizeof v) || strcmp(v, g_key) != 0) {
        usleep(700000); // slows down guessing
        reply(fd, "403 Forbidden", "text/plain", "403", 3);
        return;
    }
    if (post) {
        long want = header(buf, "Content-Length", v, sizeof v) ? strtol(v, NULL, 10) : 0;
        if (want < 1 || want > 32) goto bad;
        while ((long)(buf + have - body) < want) {
            ssize_t r = recv(fd, buf + have, sizeof buf - 1 - have, 0);
            if (r <= 0) return;
            have += (size_t)r;
        }
        body[want] = 0;
        int x;
        char extra;
        if (sscanf(body, "v=%d%c", &x, &extra) == 1 && x >= 0 && x <= 127) {
            pilot_send_cc(CC_VOLUME, x);
        } else if (sscanf(body, "mute=%d%c", &x, &extra) == 1 && (x == 0 || x == 1)) {
            pilot_send_cc(CC_MUTE, x * 127);
        } else if (sscanf(body, "mic=%d%c", &x, &extra) == 1 && (x == 0 || x == 1)) {
            pilot_send_cc(CC_MIC, x * 127);
        } else {
            goto bad;
        }
    }
    reply_state(fd);
    return;
bad:
    reply(fd, "400 Bad Request", "text/plain", "400", 3);
}

static void* client(void* arg) {
    int fd = (int)(long)arg;
    handle(fd);
    shutdown(fd, SHUT_WR);
    close(fd);
    pthread_mutex_lock(&g_lock);
    g_clients--;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

static void* serve(void* arg) {
    int s = (int)(long)arg;
    for (;;) {
        int fd = accept(s, NULL, NULL);
        if (fd < 0) {
            usleep(20000);
            continue;
        }
        struct timeval tv = {3, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        pthread_mutex_lock(&g_lock);
        int full = g_clients >= MAX_CLIENTS;
        if (!full) g_clients++;
        pthread_mutex_unlock(&g_lock);
        pthread_t t;
        if (full) {
            close(fd);
        } else if (pthread_create(&t, NULL, client, (void*)(long)fd) == 0) {
            pthread_detach(t);
        } else {
            close(fd);
            pthread_mutex_lock(&g_lock);
            g_clients--;
            pthread_mutex_unlock(&g_lock);
        }
    }
    return NULL;
}

int pilot_start(int port, const char* key) {
    signal(SIGPIPE, SIG_IGN);
    snprintf(g_key, sizeof g_key, "%s", key);
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    if (s < 0) return errno;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((unsigned short)port);
    if (bind(s, (struct sockaddr*)&a, sizeof a) != 0 || listen(s, 16) != 0) {
        int e = errno;
        close(s);
        return e;
    }
    pthread_t t;
    int e = pthread_create(&t, NULL, serve, (void*)(long)s);
    if (e == 0) pthread_detach(t);
    return e;
}
