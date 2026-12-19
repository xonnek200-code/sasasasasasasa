#include "netclient.h"
#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(HW_RVL) || defined(GEKKO)
#  define NC_WII 1
#  include <network.h>
#  include <errno.h>
/* libogc's network.h does not export the poll flags on every release: use the lwIP/libogc values */
#  ifndef POLLIN
#    define POLLIN  0x0001
#  endif
#  ifndef POLLERR
#    define POLLERR 0x0008
#  endif
#  ifndef POLLHUP
#    define POLLHUP 0x0010
#  endif
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <unistd.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <sys/socket.h>
#endif

#define RX_SLOTS 64
#define TX_SLOTS 32
#define LINE_MAX_LEN 120
#define NC_STACK (48 * 1024)
#define CONNECT_TIMEOUT_MS 10000

typedef struct Ctx {
    char host[64]; int port;
    volatile int state, cancel, done;
    char err[64];
    char rx[RX_SLOTS][LINE_MAX_LEN]; volatile unsigned rx_w, rx_r;
    char tx[TX_SLOTS][LINE_MAX_LEN]; volatile unsigned tx_w, tx_r;
    lwp_t th; void *stack;
    struct Ctx *next;
} Ctx;

static Ctx *cur;          /* connection the UI is talking to */
static Ctx *orphans;      /* cancelled connections whose thread has not finished yet */

#define BARRIER() __sync_synchronize()

/* ------------------------------------------------------------ socket layer */
#ifdef NC_WII
static int net_is_up;                                    /* net_init() only once per run */
static int sk_global_init(void)
{
    if (net_is_up) return 1;
    for (int i = 0; i < 5; i++) { if (net_init() >= 0) { net_is_up = 1; return 1; } }
    return 0;
}
static int sk_connect(Ctx *c)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_len = 8; sa.sin_family = AF_INET; sa.sin_port = htons((u16)c->port);
    if (!inet_aton(c->host, &sa.sin_addr)) {
        struct hostent *he = net_gethostbyname(c->host);
        if (!he || he->h_addrtype != AF_INET || !he->h_addr_list || !he->h_addr_list[0]) { snprintf(c->err, sizeof c->err, "Cannot resolve %s", c->host); return -1; }
        memcpy(&sa.sin_addr, he->h_addr_list[0], 4);
    }
    s32 s = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) { snprintf(c->err, sizeof c->err, "No socket (%d)", (int)s); return -1; }
    if (net_connect(s, (struct sockaddr *)&sa, sizeof sa) < 0) { net_close(s); snprintf(c->err, sizeof c->err, "Cannot reach %s:%d", c->host, c->port); return -1; }
    return (int)s;
}
static int sk_readable(int s, int ms)
{
    struct pollsd p; p.socket = s; p.events = POLLIN; p.revents = 0;
    int r = net_poll(&p, 1, ms);
    return r > 0 && p.revents != 0;
}
static int sk_send_all(int s, const char *b, int n)
{
    while (n > 0) { int w = net_send(s, b, n, 0); if (w <= 0) return -1; b += w; n -= w; }
    return 0;
}
static int sk_recv(int s, char *b, int n) { return net_recv(s, b, n, 0); }       /* >0 data, 0 closed, <0 error */
static void sk_close(int s) { net_close(s); }
#else
static int sk_global_init(void) { return 1; }
static int sk_connect(Ctx *c)
{
    struct addrinfo hints, *res = NULL; char port[16];
    memset(&hints, 0, sizeof hints); hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    snprintf(port, sizeof port, "%d", c->port);
    if (getaddrinfo(c->host, port, &hints, &res) || !res) { snprintf(c->err, sizeof c->err, "Cannot resolve %s", c->host); return -1; }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
    int r = connect(s, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) { close(s); snprintf(c->err, sizeof c->err, "Cannot reach %s:%d", c->host, c->port); return -1; }
    for (int waited = 0; r < 0; waited += 50) {                         /* wait for the connect, honouring cancel */
        struct pollfd p = { s, POLLOUT, 0 };
        if (poll(&p, 1, 50) > 0) {
            int e = 0; socklen_t l = sizeof e; getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &l);
            if (e) { close(s); snprintf(c->err, sizeof c->err, "Cannot reach %s:%d", c->host, c->port); return -1; }
            break;
        }
        if (c->cancel || waited > CONNECT_TIMEOUT_MS) { close(s); snprintf(c->err, sizeof c->err, "Connection timed out"); return -1; }
    }
    int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    return s;
}
static int sk_readable(int s, int ms) { struct pollfd p = { s, POLLIN, 0 }; return poll(&p, 1, ms) > 0 && (p.revents & (POLLIN | POLLHUP | POLLERR)); }
static int sk_send_all(int s, const char *b, int n)
{
    while (n > 0) { int w = (int)send(s, b, n, MSG_NOSIGNAL); if (w <= 0) { if (w < 0 && (errno == EAGAIN || errno == EINTR)) continue; return -1; } b += w; n -= w; }
    return 0;
}
static int sk_recv(int s, char *b, int n) { int r = (int)recv(s, b, n, 0); if (r < 0 && (errno == EAGAIN || errno == EINTR)) return -2; return r; }
static void sk_close(int s) { close(s); }
#endif

/* ------------------------------------------------------------ the thread */
static void rx_push(Ctx *c, const char *line)
{
    if (c->rx_w - c->rx_r >= RX_SLOTS) return;                                /* UI is not keeping up: drop */
    strncpy(c->rx[c->rx_w % RX_SLOTS], line, LINE_MAX_LEN - 1);
    c->rx[c->rx_w % RX_SLOTS][LINE_MAX_LEN - 1] = 0;
    BARRIER(); c->rx_w++;
}

static void *nc_thread(void *arg)
{
    Ctx *c = (Ctx *)arg;
    c->state = NC_STARTING;
    if (!sk_global_init()) { snprintf(c->err, sizeof c->err, "Network not available (check Wii connection settings)"); c->state = NC_FAILED; c->done = 1; return NULL; }
    c->state = NC_CONNECTING;
    int s = sk_connect(c);
    if (s < 0 || c->cancel) { if (s >= 0) sk_close(s); if (!c->err[0]) strcpy(c->err, "Cancelled"); c->state = NC_FAILED; c->done = 1; return NULL; }
    c->state = NC_ONLINE;

    char acc[256]; int na = 0, closed = 0;
    while (!c->cancel && !closed) {
        while (c->tx_r != c->tx_w) {                                          /* outgoing */
            char out[LINE_MAX_LEN + 2]; int n = snprintf(out, sizeof out, "%s\n", c->tx[c->tx_r % TX_SLOTS]);
            if (sk_send_all(s, out, n) < 0) { closed = 1; break; }
            BARRIER(); c->tx_r++;
        }
        if (closed || !sk_readable(s, 25)) continue;
        char buf[128]; int n = sk_recv(s, buf, sizeof buf);
        if (n == -2) continue;
        if (n <= 0) { closed = 1; break; }
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                acc[na] = 0; if (na && acc[na - 1] == '\r') acc[--na] = 0;
                if (!strcmp(acc, "PING")) { /* keep-alive: answer right here (this thread owns the socket) */
                    if (sk_send_all(s, "PONG\n", 5) < 0) closed = 1;
                } else if (na) rx_push(c, acc);
                na = 0;
            } else if (na < (int)sizeof acc - 1) acc[na++] = buf[i];
        }
    }
    sk_close(s);
    if (!c->cancel) { strcpy(c->err, "Connection lost"); c->state = NC_CLOSED; } else c->state = NC_CLOSED;
    c->done = 1;
    return NULL;
}

/* ------------------------------------------------------------ public API */
static void reap(void)
{
    for (Ctx **pp = &orphans; *pp;) {
        Ctx *c = *pp;
        if (c->done) { void *r; LWP_JoinThread(c->th, &r); free(c->stack); *pp = c->next; free(c); }
        else pp = &c->next;
    }
}

void nc_close(void)
{
    if (!cur) return;
    cur->cancel = 1;
    cur->next = orphans; orphans = cur; cur = NULL;
    reap();
}

void nc_open(const char *host, int port)
{
    nc_close();
    reap();
    Ctx *c = (Ctx *)calloc(1, sizeof(Ctx));
    strncpy(c->host, host, sizeof c->host - 1); c->port = port;
    c->state = NC_STARTING;
    c->stack = memalign(32, NC_STACK);
    cur = c;
    LWP_CreateThread(&c->th, nc_thread, c, c->stack, NC_STACK, 64);
}

NcState nc_state(void) { return cur ? (NcState)cur->state : NC_IDLE; }
const char *nc_error(void) { return cur ? cur->err : ""; }

int nc_send(const char *line)
{
    if (!cur || cur->state != NC_ONLINE) return 0;
    if (cur->tx_w - cur->tx_r >= TX_SLOTS) return 0;
    strncpy(cur->tx[cur->tx_w % TX_SLOTS], line, LINE_MAX_LEN - 1);
    cur->tx[cur->tx_w % TX_SLOTS][LINE_MAX_LEN - 1] = 0;
    BARRIER(); cur->tx_w++;
    return 1;
}

int nc_recv(char *out, int cap)
{
    if (!cur || cur->rx_r == cur->rx_w) return 0;
    strncpy(out, cur->rx[cur->rx_r % RX_SLOTS], cap - 1); out[cap - 1] = 0;
    BARRIER(); cur->rx_r++;
    return 1;
}
