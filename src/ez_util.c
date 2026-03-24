#include "ez_util.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#include "ez_log.h"
#include "ez_malloc.h"

int64_t ustime(void) {
    struct timeval tv;
    int64_t ust;

    gettimeofday(&tv, NULL);
    ust = ((int64_t) tv.tv_sec) * 1000000;
    ust += tv.tv_usec;
    return ust;
}

int64_t mstime(void) { return ustime() / 1000; }

void ez_localtime_r(const time_t *_time_t, struct tm *_tm) {
#if defined(__linux__) || defined(linux)
    localtime_r(_time_t, _tm);
#elif defined(__APPLE__) || defined(__FreeBSD__)
    localtime_r(_time_t, _tm);
#else
#error "localtime_r not defined."
#endif
}

int ez_atoi(uint8_t *line, size_t n) {
    int64_t value;

    if (n == 0) {
        return -1;
    }

    for (value = 0; n--; line++) {
        if (*line < '0' || *line > '9') {
            return -1;
        }
        if (value > (INT64_MAX - (*line - '0')) / 10) {
            return -1;
        }
        value = value * 10 + (*line - '0');
    }

    if (value > INT64_MAX) {
        return -1;
    }

    return (int)value;
}

static void ez_skip_space(const char **str, size_t *len) {
    while (*len > 0 && isspace(**str)) {
        (*str)++;
        (*len)--;
    }
}

bool ez_strtoull_len(const char *str, uint64_t *out, size_t len) {
    *out = 0ULL;

    ez_skip_space(&str, &len);

    while (len > 0 && (*str) >= '0' && (*str) <= '9') {
        if (*out >= UINT64_MAX / 10) {
            /*
             * At this point the integer is considered out of range,
             * by doing so we convert integers up to (UINT64_MAX - 6)
             */
            return false;
        }
        *out = *out * 10 + *str - '0';
        str++;
        len--;
    }

    ez_skip_space(&str, &len);

    if (len == 0) {
        return true;
    } else {
        return false;
    }
}

bool ez_strtoull(const char *str, uint64_t *out) {
    char *endptr;
    unsigned long long ull;

    errno = 0;
    *out = 0ULL;

    ull = strtoull(str, &endptr, 10);

    if (errno == ERANGE) {
        return false;
    }

    if (isspace(*endptr) || (*endptr == '\0' && endptr != str)) {
        if ((long long) ull < 0) {
            /*
             * Only check for negative signs in the uncommon case when
             * the unsigned number is so big that it's negative is a
             * signed number
             */
            if (strchr(str, '-') != NULL) {
                return false;
            }
        }

        *out = ull;

        return true;
    }

    return false;
}

bool ez_strtoll(const char *str, int64_t *out) {
    char *endptr;
    long long ll;

    errno = 0;
    *out = 0LL;

    ll = strtoll(str, &endptr, 10);

    if (errno == ERANGE) {
        return false;
    }

    if (isspace(*endptr) || (*endptr == '\0' && endptr != str)) {
        *out = ll;
        return true;
    }

    return false;
}

bool ez_strtoul(const char *str, uint32_t *out) {
    char *endptr;
    unsigned long l;

    errno = 0;
    *out = 0UL;

    l = strtoul(str, &endptr, 10);

    if (errno == ERANGE) {
        return false;
    }

    if (isspace(*endptr) || (*endptr == '\0' && endptr != str)) {
        if ((long) l < 0) {
            /*
             * Only check for negative signs in the uncommon case when
             * the unsigned number is so big that it's negative as a
             * signed number
             */
            if (strchr(str, '-') != NULL) {
                return false;
            }
        }

        *out = l;

        return true;
    }

    return false;
}

bool ez_strtol(const char *str, int32_t *out) {
    char *endptr;
    long l;

    *out = 0L;
    errno = 0;

    l = strtol(str, &endptr, 10);

    if (errno == ERANGE) {
        return false;
    }

    if (isspace(*endptr) || (*endptr == '\0' && endptr != str)) {
        *out = l;
        return true;
    }

    return false;
}

bool ez_str2oct(const char *str, int32_t *out) {
    char *endptr;
    long l;

    *out = 0L;
    errno = 0;

    l = strtol(str, &endptr, 8);

    if (errno == ERANGE) {
        return false;
    }

    if (isspace(*endptr) || (*endptr == '\0' && endptr != str)) {
        *out = l;
        return true;
    }

    return false;
}

size_t ez_read_file(const char *file_name, uint8_t *buf, size_t len) {
    ssize_t size = 0;
    int fd = open(file_name, O_RDONLY, 0644);
    if (fd > 0) {
        size = read(fd, buf, len);
        if (size == 0) {
            log_warn("read file %s 0 bits.", file_name);
        } else if (size < 0) {
            log_error("read file %s error:[%s]", file_name, strerror(errno));
            size = 0;
        }
        // 打开成功后,关闭文件句柄.
        close(fd);
    } else {
        log_error("open file %s failed:[%s]", file_name, strerror(errno));
        size = 0;
    }
    return size;
}

static __inline uint8_t hex2int(char c) {
    switch (c) {
        case '0':
            return 0;
        case '1':
            return 1;
        case '2':
            return 2;
        case '3':
            return 3;
        case '4':
            return 4;
        case '5':
            return 5;
        case '6':
            return 6;
        case '7':
            return 7;
        case '8':
            return 8;
        case '9':
            return 9;
        case 'a':
        case 'A':
            return 0x0A;
        case 'b':
        case 'B':
            return 0x0B;
        case 'c':
        case 'C':
            return 0x0C;
        case 'd':
        case 'D':
            return 0x0D;
        case 'e':
        case 'E':
            return 0x0E;
        case 'f':
        case 'F':
            return 0x0F;
        default:
            return 0;
    }
}

static __inline char byte2char(const uint8_t c) {
    if (c >= 0 && c < 10) {
        return '0' + c;
    }
    if (c >= 10 && c < 16) {
        return 'a' + (c - 10);
    }
    return '.';
}

size_t ez_hexstr_to_bytes(const char *hex, size_t hex_size, uint8_t *out, size_t len) {
    if (hex == NULL || out == NULL) {
        return 0;
    }

    if (hex_size % 2 != 0) {
        return 0;
    }

    size_t max_bytes = hex_size / 2;
    size_t end = (max_bytes < len) ? max_bytes : len;

    for (size_t i = 0; i < end; i++) {
        uint8_t h = hex2int(hex[i * 2]);
        uint8_t l = hex2int(hex[i * 2 + 1]);

        out[i] = (h << 4) | l;
    }

    return end;
}

size_t ez_bytes_to_hexstr(uint8_t *in, size_t len, char *hex, size_t hex_size) {
    if (in == NULL || hex == NULL) {
        return 0;
    }

    if (hex_size % 2 != 0) {
        return 0;
    }

    size_t max_size = len * 2;
    size_t end = (max_size <= hex_size) ? len : hex_size / 2;

    for (size_t i = 0; i < end; i++) {
        uint8_t b = in[i];
        hex[i * 2] = byte2char((b >> 4) & 0xf);
        hex[i * 2 + 1] = byte2char(b & 0xf);
    }
    return end;
}
