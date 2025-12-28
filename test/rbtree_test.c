#include <string.h>
#include <ez_bytebuf.h>
#include <ez_test.h>
#include <immintrin.h>
#include <ez_aes.h>
#include <ez_util.h>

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

TEST(test, hex) {
    uint8_t pk[16];
    ez_hexstr_to_bytes("2b7e151628aed2a6abf7158809cf4f3c", 32, pk, sizeof(pk));

    char hex[33];
    memset(hex, 0, 33);
    ez_bytes_to_hexstr(pk, AES_BLOCK_SIZE, hex, sizeof(hex) - 1);
}

int main(int argc, char **argv) {
    init_default_suite();
    SUITE_ADD_TEST(test, bg_rw);
    SUITE_ADD_TEST(test, le_rw);
    SUITE_ADD_TEST(test, simd);
    SUITE_ADD_TEST(test, hex);
    run_default_suite();
    return 0;
}
