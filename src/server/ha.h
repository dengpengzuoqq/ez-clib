#ifndef MQ_HA_H
#define MQ_HA_H

#include <stdint.h>

typedef struct ha_config_s {
    char* peer_addr;
    int peer_port;
    int ping_interval_ms;
    int timeout_ms;
} ha_config_t;

typedef struct ha_s ha_t;

ha_t* ha_create(ha_config_t* config);
int ha_start(ha_t* ha);
int ha_is_active(ha_t* ha);
void ha_send_ping(ha_t* ha);
void ha_check_timeout(ha_t* ha);
void ha_stop(ha_t* ha);
void ha_destroy(ha_t* ha);

#endif // MQ_HA_H
