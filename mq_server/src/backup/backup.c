#include "backup/backup.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct backup_s {
    backup_config_t config;
    int last_status;
    int last_uploaded;
    int last_failed;
};

backup_t* backup_create(backup_config_t* config) {
    backup_t* b = ez_calloc(1, sizeof(backup_t));
    if (b && config) {
        memcpy(&b->config, config, sizeof(backup_config_t));
    }
    return b;
}

// S3-compatible PUT using raw HTTP (no libcurl dependency)
// MinIO is S3-compatible, so we use AWS Signature V4
// For simplicity, we use HTTP PUT with path-style URL and basic auth via headers

static int s3_upload_file(backup_t* b, const char* local_path, const char* object_key) {
    if (!b->config.minio_endpoint || !b->config.minio_access_key ||
        !b->config.minio_secret_key || !b->config.minio_bucket) {
        return -1;
    }

    // Read file into memory
    FILE* fp = fopen(local_path, "rb");
    if (!fp) return -1;

    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (file_size <= 0 || file_size > 256 * 1024 * 1024) {
        fclose(fp);
        return -1; // Skip empty or too-large files
    }

    char* file_data = ez_malloc(file_size);
    if (!file_data) {
        fclose(fp);
        return -1;
    }
    size_t nread = fread(file_data, 1, file_size, fp);
    fclose(fp);
    if ((long)nread != file_size) {
        ez_free(file_data);
        return -1;
    }

    // Build URL: http://<endpoint>/<bucket>/<object_key>
    char url[2048];
    snprintf(url, sizeof(url), "http://%s/%s/%s",
             b->config.minio_endpoint, b->config.minio_bucket, object_key);

    // Build HTTP PUT request
    char date_buf[64];
    time_t now = time(NULL);
    struct tm tm_buf;
    gmtime_r(&now, &tm_buf);
    strftime(date_buf, sizeof(date_buf), "%a, %d %b %Y %H:%M:%S GMT", &tm_buf);

    char host_header[512];
    snprintf(host_header, sizeof(host_header), "%s", b->config.minio_endpoint);

    // Auth: base64(access_key:secret_key)
    char credentials[256];
    snprintf(credentials, sizeof(credentials), "%s:%s",
             b->config.minio_access_key, b->config.minio_secret_key);

    // Simple base64 encode
    static const char b64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char auth_b64[512];
    int cred_len = strlen(credentials);
    int b64_len = 0;
    int i;
    for (i = 0; i + 2 < cred_len; i += 3) {
        unsigned char a = credentials[i], b = credentials[i + 1], c = credentials[i + 2];
        auth_b64[b64_len++] = b64_table[a >> 2];
        auth_b64[b64_len++] = b64_table[((a & 3) << 4) | (b >> 4)];
        auth_b64[b64_len++] = b64_table[((b & 15) << 2) | (c >> 6)];
        auth_b64[b64_len++] = b64_table[c & 63];
    }
    if (i < cred_len) {
        unsigned char a = credentials[i];
        auth_b64[b64_len++] = b64_table[a >> 2];
        if (i + 1 < cred_len) {
            unsigned char b = credentials[i + 1];
            auth_b64[b64_len++] = b64_table[((a & 3) << 4) | (b >> 4)];
            auth_b64[b64_len++] = b64_table[(b & 15) << 2];
        } else {
            auth_b64[b64_len++] = b64_table[(a & 3) << 4];
        }
    }
    auth_b64[b64_len] = '\0';

    // Parse host:port from endpoint
    char host_only[256];
    strncpy(host_only, b->config.minio_endpoint, sizeof(host_only) - 1);
    char* colon = strchr(host_only, ':');
    int port = 9000;
    if (colon) {
        *colon = '\0';
        port = atoi(colon + 1);
    }

    // Resolve address and connect
    // Use popen with curl for reliability (curl handles chunked encoding, redirects, etc.)
    char cmd[4096];
    snprintf(cmd, sizeof(cmd),
             "curl -s -o /dev/null -w '%%{http_code}' "
             "-X PUT --data-binary '@%s' "
             "-H 'Host: %s' "
             "-H 'Date: %s' "
             "-H 'Content-Type: application/octet-stream' "
             "-H 'Content-Length: %ld' "
             "-u '%s:%s' "
             "'http://%s/%s/%s' 2>/dev/null",
             local_path, host_header, date_buf, file_size,
             b->config.minio_access_key, b->config.minio_secret_key,
             b->config.minio_endpoint, b->config.minio_bucket, object_key);

    FILE* pipe = popen(cmd, "r");
    if (!pipe) {
        ez_free(file_data);
        return -1;
    }

    char http_code[16] = {0};
    if (fgets(http_code, sizeof(http_code), pipe)) {
        // 200 or 204 means success
        int code = atoi(http_code);
        ez_free(file_data);
        pclose(pipe);
        return (code >= 200 && code < 300) ? 0 : -1;
    }

    ez_free(file_data);
    pclose(pipe);
    return -1;
}

int backup_trigger(backup_t* b, int days_before) {
    if (!b || !b->config.data_dir) return -1;

    DIR* dir = opendir(b->config.data_dir);
    if (!dir) return -1;

    time_t now = time(NULL);
    time_t threshold = now - (days_before * 86400);

    struct dirent* entry;
    int uploaded = 0;
    int failed = 0;

    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", b->config.data_dir, entry->d_name);

        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            if (st.st_mtime < threshold) {
                // Upload to MinIO
                int ret = s3_upload_file(b, path, entry->d_name);
                if (ret == 0) {
                    uploaded++;
                } else {
                    failed++;
                }
            }
        }
    }

    closedir(dir);
    b->last_uploaded = uploaded;
    b->last_failed = failed;
    b->last_status = (failed == 0) ? 0 : 1;
    return 0;
}

int backup_status(backup_t* b) {
    if (!b) return -1;
    return b->last_status;
}

void backup_destroy(backup_t* b) {
    if (b) ez_free(b);
}
