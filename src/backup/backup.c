#include "backup/backup.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

struct backup_s {
    backup_config_t config;
    int last_status;
};

backup_t* backup_create(backup_config_t* config) {
    backup_t* b = calloc(1, sizeof(backup_t));
    if (b && config) {
        memcpy(&b->config, config, sizeof(backup_config_t));
    }
    return b;
}

int backup_trigger(backup_t* b, int days_before) {
    if (!b || !b->config.data_dir) return -1;

    DIR* dir = opendir(b->config.data_dir);
    if (!dir) return -1;

    time_t now = time(NULL);
    time_t threshold = now - (days_before * 86400);

    struct dirent* entry;
    int count = 0;

    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", b->config.data_dir, entry->d_name);

        struct stat st;
        if (stat(path, &st) == 0) {
            if (st.st_mtime < threshold) {
                // TODO: Upload to MinIO using S3 API
                // For now, just count files
                count++;
            }
        }
    }

    closedir(dir);
    b->last_status = count;
    return 0;
}

int backup_status(backup_t* b) {
    if (!b) return -1;
    return b->last_status;
}

void backup_destroy(backup_t* b) {
    if (b) free(b);
}
