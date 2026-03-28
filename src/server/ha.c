#include "server/ha.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

struct ha_s {
    ha_config_t config;
    int is_active;
    time_t last_pong;
    int running;
};

ha_t* ha_create(ha_config_t* config) {
    ha_t* ha = calloc(1, sizeof(ha_t));
    if (ha && config) {
        memcpy(&ha->config, config, sizeof(ha_config_t));
        ha->is_active = 1; // Default to active
        ha->last_pong = time(NULL);
    }
    return ha;
}

int ha_start(ha_t* ha) {
    if (!ha) return -1;
    ha->running = 1;
    // TODO: Start heartbeat thread or timer
    return 0;
}

int ha_is_active(ha_t* ha) {
    if (!ha) return 0;

    // Check if last pong is within timeout
    time_t now = time(NULL);
    if (ha->config.timeout_ms > 0) {
        int elapsed_ms = (now - ha->last_pong) * 1000;
        if (elapsed_ms > ha->config.timeout_ms) {
            ha->is_active = 1; // Peer is down, we become active
        }
    }
    return ha->is_active;
}

void ha_stop(ha_t* ha) {
    if (ha) ha->running = 0;
}

void ha_destroy(ha_t* ha) {
    if (ha) free(ha);
}
