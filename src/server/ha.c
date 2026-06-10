#include "server/ha.h"
#include "ez_malloc.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>

// HA heartbeat protocol: UDP ping/pong with 1-byte payload
// Ping: 'P' (0x50)
// Pong: 'O' (0x4F)

#define HA_PING  'P'
#define HA_PONG  'O'

struct ha_s {
    ha_config_t config;
    volatile int is_active;
    volatile int running;
    int ping_fd;       // UDP socket for sending pings
    int pong_fd;       // UDP socket for receiving pongs
    time_t last_pong;
    pthread_t pong_thread;
    pthread_t ping_thread;
};

static void* ha_pong_thread(void* arg);
static void* ha_ping_thread(void* arg);

ha_t* ha_create(ha_config_t* config) {
    ha_t* ha = ez_calloc(1, sizeof(ha_t));
    if (ha && config) {
        memcpy(&ha->config, config, sizeof(ha_config_t));
        ha->is_active = 1;
        ha->last_pong = time(NULL);
        ha->ping_fd = -1;
        ha->pong_fd = -1;
    }
    return ha;
}

int ha_start(ha_t* ha) {
    if (!ha || !ha->config.peer_addr) return -1;

    // Create UDP socket for sending pings
    ha->ping_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (ha->ping_fd < 0) return -1;

    // Create UDP socket for receiving pongs (bind to any port)
    ha->pong_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (ha->pong_fd < 0) {
        close(ha->ping_fd);
        ha->ping_fd = -1;
        return -1;
    }

    // Bind pong socket to a port so peer can reply
    struct sockaddr_in pong_addr;
    memset(&pong_addr, 0, sizeof(pong_addr));
    pong_addr.sin_family = AF_INET;
    pong_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    pong_addr.sin_port = htons(ha->config.peer_port); // pong port = peer_port
    if (bind(ha->pong_fd, (struct sockaddr*)&pong_addr, sizeof(pong_addr)) < 0) {
        // Try another port
        pong_addr.sin_port = 0;
        bind(ha->pong_fd, (struct sockaddr*)&pong_addr, sizeof(pong_addr));
    }

    ha->running = 1;

    // Start pong receiver thread
    pthread_create(&ha->pong_thread, NULL, ha_pong_thread, ha);

    // Start ping sender thread
    pthread_create(&ha->ping_thread, NULL, ha_ping_thread, ha);

    return 0;
}

// Send a ping to the peer
void ha_send_ping(ha_t* ha) {
    if (!ha || !ha->running || ha->ping_fd < 0) return;

    struct sockaddr_in peer;
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port = htons(ha->config.peer_port);
    inet_pton(AF_INET, ha->config.peer_addr, &peer.sin_addr);

    char msg = HA_PING;
    sendto(ha->ping_fd, &msg, 1, 0, (struct sockaddr*)&peer, sizeof(peer));
}

// Check timeout and update is_active status
void ha_check_timeout(ha_t* ha) {
    if (!ha) return;
    time_t now = time(NULL);
    if (ha->config.timeout_ms > 0) {
        int elapsed_ms = (int)((now - ha->last_pong) * 1000);
        if (elapsed_ms > ha->config.timeout_ms) {
            ha->is_active = 1; // Peer timed out, we become active
        } else {
            ha->is_active = 0; // Peer is alive, we are standby
        }
    }
}

int ha_is_active(ha_t* ha) {
    if (!ha) return 0;
    ha_check_timeout(ha);
    return ha->is_active;
}

void ha_stop(ha_t* ha) {
    if (!ha) return;
    ha->running = 0;
    if (ha->pong_fd >= 0) {
        shutdown(ha->pong_fd, SHUT_RDWR);
        close(ha->pong_fd);
        ha->pong_fd = -1;
    }
    if (ha->ping_fd >= 0) {
        close(ha->ping_fd);
        ha->ping_fd = -1;
    }
}

void ha_destroy(ha_t* ha) {
    if (!ha) return;
    ha_stop(ha);
    pthread_join(ha->pong_thread, NULL);
    pthread_join(ha->ping_thread, NULL);
    ez_free(ha);
}

// Ping sender thread
static void* ha_ping_thread(void* arg) {
    ha_t* ha = (ha_t*)arg;
    if (!ha) return NULL;

    while (ha->running) {
        ha_send_ping(ha);
        usleep(ha->config.ping_interval_ms * 1000);
    }
    return NULL;
}

// Pong receiver thread
static void* ha_pong_thread(void* arg) {
    ha_t* ha = (ha_t*)arg;
    if (!ha || ha->pong_fd < 0) return NULL;

    char buf[16];
    while (ha->running) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t n = recvfrom(ha->pong_fd, buf, sizeof(buf), 0,
                              (struct sockaddr*)&from, &from_len);
        if (n <= 0) {
            if (!ha->running) break;
            if (errno == EINTR) continue;
            usleep(100000); // 100ms
            continue;
        }

        // Verify it's a ping from our peer
        if (n == 1 && buf[0] == HA_PING) {
            ha->last_pong = time(NULL);
            if (ha->is_active) {
                // Peer came back online, demote self
                ha->is_active = 0;
            }
        }
    }
    return NULL;
}
