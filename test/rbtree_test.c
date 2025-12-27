#include <ez_bytebuf.h>
#include <ez_test.h>
#include <immintrin.h>
#include <ez_aes.h>
#include <ez_log.h>
#include <string.h>

void add_arrays_avx256(int len, int64_t *a, int64_t *b, int64_t *result) {
    int end = len & (~3);
    int i = 0;
    for (; i < end; i += 4) {
        // 加载数组到512位向量寄存器
        __m256i vec_a = _mm256_loadu_si256((const __m256i *) (a + i));
        __m256i vec_b = _mm256_loadu_si256((const __m256i *) (b + i));

        // 执行向量加法
        __m256i vec_result = _mm256_add_epi64(vec_a, vec_b);

        // 将结果存储到result数组
        _mm256_storeu_si256((__m256i *) (result + i), vec_result);
    }
    for (; i < len; i++) {
        result[i] = a[i] + b[i];
    }
}

TEST(test, simd) {
    int64_t a[] = {1, 2, 3, 4, 5, 6, 7, 8};
    int64_t b[] = {8, 7, 6, 5, 4, 3, 2, 1};
    int64_t c[8];
    add_arrays_avx256(sizeof(a) / sizeof(a[0]), &a[0], &b[0], &c[0]);
    ASSERT_EQ(c[0], 9);
}

TEST(test, bg_rw) {
    bytebuf_t *buf = new_bytebuf(64);
    bytebuf_write_int8(buf, 0x1f);
    bytebuf_write_int16(buf, 0x2f3f);
    bytebuf_write_int32(buf, 0x4f5f6f7f);
    bytebuf_write_int64(buf, 0x8f9f00008f9f0000);
    int8_t a = 0;
    bytebuf_read_int8(buf, &a);
    ASSERT_EQ(a, 0x1f);

    int16_t b = 0;
    bytebuf_read_int16(buf, &b);
    ASSERT_EQ(b, 0x2f3f);

    int32_t c = 0;
    bytebuf_read_int32(buf, &c);
    ASSERT_EQ(c, 0x4f5f6f7f);

    int64_t d = 0;
    bytebuf_read_int64(buf, &d);
    ASSERT_EQ(d, 0x8f9f00008f9f0000);

    free_bytebuf(buf);
}

TEST(test, le_rw) {
    bytebuf_t *buf = new_bytebuf(64);
    bytebuf_write_int16_le(buf, 0x2f3f);
    bytebuf_write_int32_le(buf, 0x4f5f6f7f);
    bytebuf_write_int64_le(buf, 0x8f9f00008f9f0000);

    for (int i = 0; i < 10; ++i) {
        int16_t a = 0;
        bytebuf_read_int16_le(buf, &a);
        ASSERT_EQ(a, 0x2f3f);

        int32_t c = 0;
        bytebuf_read_int32_le(buf, &c);
        ASSERT_EQ(c, 0x4f5f6f7f);

        int64_t d = 0;
        bytebuf_read_int64_le(buf, &d);
        ASSERT_EQ(d, 0x8f9f00008f9f0000);

        bytebuf_reset_reader_index(buf);
        bytebuf_resize(buf, buf->cap * 2);
    }

    bytebuf_reset_writer_index(buf);
    while (bytebuf_is_writeable(buf)) {
        bytebuf_write_int8(buf, 'a');
    }

    free_bytebuf(buf);
}

int hex_str_to_bytes(const char *hex, uint8_t *out, size_t outLen) {
    size_t i = 0;
    while (*hex) {
        /* 高 4 位 */
        unsigned char h = 0;
        if (hex[0] >= '0' && hex[0] <= '9') h = hex[0] - '0';
        else if (hex[0] >= 'a' && hex[0] <= 'f') h = hex[0] - 'a' + 10;
        else if (hex[0] >= 'A' && hex[0] <= 'F') h = hex[0] - 'A' + 10;
        else return -1;

        /* 低 4 位 */
        unsigned char l = 0;
        if (hex[1] >= '0' && hex[1] <= '9') l = hex[1] - '0';
        else if (hex[1] >= 'a' && hex[1] <= 'f') l = hex[1] - 'a' + 10;
        else if (hex[1] >= 'A' && hex[1] <= 'F') l = hex[1] - 'A' + 10;
        else return -1;

        if (i >= outLen) /* 缓冲区不足 */
            return -1;

        out[i++] = (h << 4) | l;
        hex += 2;
    }
    return (int) i; /* 返回实际写入的字节数 */
}

TEST(test, aes) {
    log_init(LOG_DEBUG, NULL);

    uint8_t pk[AES_BLOCK_SIZE];
    hex_str_to_bytes("2b7e151628aed2a6abf7158809cf4f3c", &pk[0], AES_BLOCK_SIZE);

    uint8_t src[32];
    hex_str_to_bytes("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51", &src[0], sizeof(src));
    log_hexdump(LOG_INFO, src, sizeof(src), "SRC");

    AES_KEY key;
    if (aes_ni_is_supported()) {
        log_info("AES-NI instructions are available and will be used for optimization");

        aes_ni_128_set_encrypt_key(&key, pk, AES128_KEY_SIZE);
        log_hexdump(LOG_INFO, key.rk, sizeof(key.rk)/sizeof(key.rk[0]), "AES_ni_encrypt_KEY");

        uint8_t dst[32];
        aes_ni_128_encrypt(&key, src, dst);
        log_hexdump(LOG_INFO, dst, sizeof(dst), "DST");

        memset(&key, 0, sizeof(AES_KEY));
        aes_ni_128_set_decrypt_key(&key, pk, AES128_KEY_SIZE);
        log_hexdump(LOG_INFO, key.rk, sizeof(key.rk)/sizeof(key.rk[0]), "AES_ni_decrpt_KEY");

        aes_ni_128_decrypt(&key, dst, src);
        log_hexdump(LOG_INFO, src, sizeof(src), "SRC");
    } else {
        log_info("AES-NI instructions not available, using software implementation");
        aes_set_encrypt_key(&key, pk, AES128_KEY_SIZE);
        log_hexdump(LOG_INFO, key.rk, sizeof(key.rk)/sizeof(key.rk[0]), "AES_encrypt_KEY");

        uint8_t dst[32];
        aes_encrypt(&key, src, dst);
        log_hexdump(LOG_INFO, dst, sizeof(dst), "DST");

        memset(&key, 0, sizeof(AES_KEY));
        aes_set_decrypt_key(&key, pk, AES128_KEY_SIZE);
        log_hexdump(LOG_INFO, key.rk, sizeof(key.rk)/sizeof(key.rk[0]), "AES_decrpt_KEY");

        aes_decrypt(&key, dst, src);
        log_hexdump(LOG_INFO, src, sizeof(src), "SRC");
    }


    /*
    https://www.toolhelper.cn/SymmetricEncryption/AES

    AES/ECB/128
    ----------
      key:
        2b7e151628aed2a6abf7158809cf4f3c

      plain-text:
        6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51
        30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710

      resulting cipher
        3ad77bb40d7a3660a89ecaf32466ef97f5d3d58503b9699de785895a96fdbaaf
        43b1cd7f598ece23881b00e3ed0306887b0c785e27e8ad3f8223207104725dd4
    */
}

int main(int argc, char **argv) {
    init_default_suite();
    SUITE_ADD_TEST(test, bg_rw);
    SUITE_ADD_TEST(test, le_rw);
    SUITE_ADD_TEST(test, simd);
    SUITE_ADD_TEST(test, aes);
    run_default_suite();
    return 0;
}
