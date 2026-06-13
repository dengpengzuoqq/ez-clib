#ifndef MQ_BACKUP_H
#define MQ_BACKUP_H

#include <stdint.h>

typedef struct backup_config_s {
    char* minio_endpoint;
    char* minio_access_key;
    char* minio_secret_key;
    char* minio_bucket;
    char* data_dir;
} backup_config_t;

typedef struct backup_s backup_t;

backup_t* backup_create(backup_config_t* config);
int backup_trigger(backup_t* b, int days_before);
int backup_status(backup_t* b);
void backup_destroy(backup_t* b);

#endif // MQ_BACKUP_H
