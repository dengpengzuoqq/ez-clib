#include "ez_string.h"
#include "ez_test.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

TEST(ez_string, utf8_encode_basic) {
    const wchar_t* input = L"Hello";
    uint8_t output[64] = {0};
    size_t len = ez_utf8_encode(output, input, 5);

    ASSERT_EQ(5, len);
    for (int i = 0; i < 5; i++) {
        ASSERT_EQ(input[i], output[i]);
    }
}

TEST(ez_string, utf8_encode_chinese) {
    const wchar_t* input = L"你好";
    uint8_t output[64] = {0};
    size_t len = ez_utf8_encode(output, input, 2);

    ASSERT_EQ(6, len);
    ASSERT_EQ(0xE4, output[0]);
    ASSERT_EQ(0xBD, output[1]);
    ASSERT_EQ(0xA0, output[2]);
    ASSERT_EQ(0xE5, output[3]);
    ASSERT_EQ(0xA5, output[4]);
    ASSERT_EQ(0xBD, output[5]);
}

TEST(ez_string, utf8_encode_mixed) {
    const wchar_t* input = L"Hi 你";
    uint8_t output[64] = {0};
    size_t len = ez_utf8_encode(output, input, 4);

    ASSERT_EQ(6, len);
    ASSERT_EQ('H', output[0]);
    ASSERT_EQ('i', output[1]);
    ASSERT_EQ(' ', output[2]);
    ASSERT_EQ(0xE4, output[3]);
    ASSERT_EQ(0xBD, output[4]);
    ASSERT_EQ(0xA0, output[5]);
}

TEST(ez_string, utf8_decode_basic) {
    const uint8_t input[] = {'H', 'e', 'l', 'l', 'o'};
    wchar_t output[64] = {0};
    size_t len = ez_utf8_decode(output, input, 5);

    ASSERT_EQ(5, len);
    ASSERT_EQ(L'H', output[0]);
    ASSERT_EQ(L'e', output[1]);
    ASSERT_EQ(L'l', output[2]);
    ASSERT_EQ(L'l', output[3]);
    ASSERT_EQ(L'o', output[4]);
}

TEST(ez_string, utf8_decode_chinese) {
    const uint8_t input[] = {0xE4, 0xBD, 0xA0, 0xE5, 0xA5, 0xBD};
    wchar_t output[64] = {0};
    size_t len = ez_utf8_decode(output, input, 6);

    ASSERT_EQ(2, len);
    ASSERT_EQ(0x4F60, output[0]);
    ASSERT_EQ(0x597D, output[1]);
}

TEST(ez_string, utf8_roundtrip) {
    const wchar_t* original = L"Test 测试 123";
    uint8_t encoded[128] = {0};
    wchar_t decoded[64] = {0};

    size_t enc_len = ez_utf8_encode(encoded, original, 11);
    size_t dec_len = ez_utf8_decode(decoded, encoded, enc_len);

    ASSERT_EQ(11, dec_len);
    ASSERT_EQ(L'T', decoded[0]);
    ASSERT_EQ(L'e', decoded[1]);
    ASSERT_EQ(L's', decoded[2]);
    ASSERT_EQ(L't', decoded[3]);
    ASSERT_EQ(L' ', decoded[4]);
    ASSERT_EQ(0x6D4B, decoded[5]);
    ASSERT_EQ(0x8BD5, decoded[6]);
    ASSERT_EQ(L' ', decoded[7]);
    ASSERT_EQ(L'1', decoded[8]);
    ASSERT_EQ(L'2', decoded[9]);
    ASSERT_EQ(L'3', decoded[10]);
}

int main(int argc, char **argv) {
    init_default_suite();
    SUITE_ADD_TEST(ez_string, utf8_encode_basic);
    SUITE_ADD_TEST(ez_string, utf8_encode_chinese);
    SUITE_ADD_TEST(ez_string, utf8_encode_mixed);
    SUITE_ADD_TEST(ez_string, utf8_decode_basic);
    SUITE_ADD_TEST(ez_string, utf8_decode_chinese);
    SUITE_ADD_TEST(ez_string, utf8_roundtrip);
    run_default_suite();
    return 0;
}
