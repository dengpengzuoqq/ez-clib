#include <ez_test.h>
#include <ez_bytebuf.h>
#include <immintrin.h>

#define ARRAY_SIZE 16
#define FLOAT_BITS (sizeof(float) * 8)

void add_arrays_avx256(int len, float* a, float* b, float* result)
{

    int j = len / (256 / FLOAT_BITS);

    for (int i = 0; i < j; i++) {
        // 加载数组到512位向量寄存器
        __m256 vec_a = _mm256_loadu_ps(a);
        __m256 vec_b = _mm256_loadu_ps(b);

        // 执行向量加法
        __m256 vec_result = _mm256_add_ps(vec_a, vec_b);

        // 将结果存储到result数组
        _mm256_storeu_ps(result, vec_result);
        a += (256 / FLOAT_BITS);
        b += (256 / FLOAT_BITS);
        result += (256 / FLOAT_BITS);
    }
}

TEST(test, simd)
{
    float a[ARRAY_SIZE] = { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0 };
    float b[ARRAY_SIZE] = { 15.0, 14.0, 13.0, 12.0, 11.0, 10.0, 9.0, 8.0, 7.0, 6.0, 5.0, 4.0, 3.0, 2.0, 1.0, 0.0 };
    float result[ARRAY_SIZE] = { 0.0 };
    add_arrays_avx256(ARRAY_SIZE, &a[0], &b[0], &result[0]);
    ASSERT_EQ(result[0], 15);
    ASSERT_EQ(result[1], 15);
    ASSERT_EQ(result[3], 15);
}

TEST(test, bg_rw)
{
    bytebuf_t* buf = new_bytebuf(64);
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

TEST(test, le_rw)
{
    bytebuf_t* buf = new_bytebuf(64);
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

int main(int argc, char** argv)
{
    init_default_suite();
    SUITE_ADD_TEST(test, bg_rw);
    SUITE_ADD_TEST(test, le_rw);
    SUITE_ADD_TEST(test, simd);
    run_default_suite();
    return 0;
}