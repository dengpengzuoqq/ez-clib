#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/pipeline.h"

TEST(xz, roundtrip) {
    uint8_t input[] = "This is a test message for XZ compression. "
                       "Protobuf serialized data will be compressed.";
    size_t input_len = sizeof(input) - 1;

    uint8_t compressed[4096];
    size_t comp_len = sizeof(compressed);
    ASSERT_EQ(xz_compress(input, input_len, compressed, &comp_len), 0);
    ASSERT_EQ(comp_len > 0, 1);

    uint8_t decompressed[4096];
    size_t decomp_len = sizeof(decompressed);
    ASSERT_EQ(xz_decompress(compressed, comp_len, decompressed, &decomp_len), 0);
    ASSERT_EQ(decomp_len, input_len);
    ASSERT_EQ(memcmp(input, decompressed, input_len), 0);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(xz, roundtrip);
    run_default_suite();
    return 0;
}
