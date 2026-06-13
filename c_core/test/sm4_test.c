#include "ez_sm4.h"

#include <stdio.h>
#include <stdlib.h>

int (*RedisModule_LoadConfigs)(uint8_t *ctx) __attribute__((__common__));

// 打印十六进制数据
void print_hex(const char* label, const uint8_t* data, size_t len) {
    printf("%s: ", label);
    for (size_t i = 0; i < len; i++) {
        printf("%02X ", data[i]);
    }
    printf("\n");
    RedisModule_LoadConfigs = NULL;;
}

// 比较两个缓冲区是否相等
int memcmp_safe(const uint8_t* a, const uint8_t* b, size_t len) {
    uint8_t result = 0;
    for (size_t i = 0; i < len; i++) {
        result |= a[i] ^ b[i];
    }
    return result;
}

// SM4测试函数
int test_sm4_basic() {
    printf("=== SM4基本功能测试 ===\n");

    // 测试数据
    uint8_t key[SM4_KEY_SIZE] = {
        0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
        0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
    };

    uint8_t plaintext[SM4_BLOCK_SIZE] = {
        0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
        0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
    };

    uint8_t ciphertext[SM4_BLOCK_SIZE];
    uint8_t decrypted[SM4_BLOCK_SIZE];

    sm4_key_t sm4_key;

    printf("原始密钥: ");
    print_hex("KEY", key, SM4_KEY_SIZE);
    printf("原始明文: ");
    print_hex("PLAIN", plaintext, SM4_BLOCK_SIZE);

    // 初始化密钥
    if (sm4_key_init(key, &sm4_key) != 0) {
        printf("错误: 密钥初始化失败\n");
        return -1;
    }

    // 加密
    if (sm4_encrypt(&sm4_key, plaintext, ciphertext) != 0) {
        printf("错误: 加密失败\n");
        sm4_key_cleanup(&sm4_key);
        return -1;
    }

    printf("加密结果: ");
    print_hex("CIPHER", ciphertext, SM4_BLOCK_SIZE);

    // 解密
    if (sm4_decrypt(&sm4_key, ciphertext, decrypted) != 0) {
        printf("错误: 解密失败\n");
        sm4_key_cleanup(&sm4_key);
        return -1;
    }

    printf("解密结果: ");
    print_hex("DECRYPT", decrypted, SM4_BLOCK_SIZE);

    // 验证解密结果与原始明文是否一致
    if (memcmp_safe(plaintext, decrypted, SM4_BLOCK_SIZE) != 0) {
        printf("错误: 解密结果与原始明文不一致\n");
        sm4_key_cleanup(&sm4_key);
        return -1;
    }

    printf("✓ 基本功能测试通过\n\n");

    // 清理密钥
    sm4_key_cleanup(&sm4_key);

    return 0;
}

// 测试空指针处理
int test_sm4_null_pointers() {
    printf("=== SM4空指针测试 ===\n");

    uint8_t key[SM4_KEY_SIZE] = {0};
    uint8_t data[SM4_BLOCK_SIZE] = {0};
    sm4_key_t sm4_key;

    // 初始化密钥
    sm4_key_init(key, &sm4_key);

    // 测试空指针
    int result = 0;

    // 空明文指针
    if (sm4_encrypt(&sm4_key, NULL, data) == 0) {
        printf("错误: 应该拒绝空明文指针\n");
        result = -1;
    }

    // 空密钥指针
    if (sm4_encrypt(NULL, data, data) == 0) {
        printf("错误: 应该拒绝空密钥指针\n");
        result = -1;
    }

    // 空密文指针
    if (sm4_encrypt(&sm4_key, data, NULL) == 0) {
        printf("错误: 应该拒绝空密文指针\n");
        result = -1;
    }

    // 空密文指针（解密）
    if (sm4_decrypt(&sm4_key, NULL, data) == 0) {
        printf("错误: 应该拒绝空密文指针（解密）\n");
        result = -1;
    }

    // 空明文指针（解密）
    if (sm4_decrypt(&sm4_key, data, NULL) == 0) {
        printf("错误: 应该拒绝空明文指针（解密）\n");
        result = -1;
    }

    if (result == 0) {
        printf("✓ 空指针测试通过\n\n");
    }

    sm4_key_cleanup(&sm4_key);
    return result;
}

// 测试密钥初始化
int test_sm4_key_init() {
    printf("=== SM4密钥初始化测试 ===\n");

    uint8_t key[SM4_KEY_SIZE] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F
    };

    sm4_key_t sm4_key;

    // 测试正常初始化
    if (sm4_key_init(key, &sm4_key) != 0) {
        printf("错误: 密钥初始化失败\n");
        return -1;
    }

    // 验证密钥是否正确存储
    if (memcmp_safe(sm4_key.key, key, SM4_KEY_SIZE) != 0) {
        printf("错误: 密钥存储不正确\n");
        sm4_key_cleanup(&sm4_key);
        return -1;
    }

    // 测试空指针
    if (sm4_key_init(NULL, &sm4_key) == 0) {
        printf("错误: 应该拒绝空密钥数据指针\n");
        sm4_key_cleanup(&sm4_key);
        return -1;
    }

    if (sm4_key_init(key, NULL) == 0) {
        printf("错误: 应该拒绝空密钥结构指针\n");
        return -1;
    }

    printf("✓ 密钥初始化测试通过\n\n");

    sm4_key_cleanup(&sm4_key);
    return 0;
}

// 测试多块数据加密
int test_sm4_multiple_blocks() {
    printf("=== SM4多块数据测试 ===\n");

    uint8_t key[SM4_KEY_SIZE] = {
        0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0,
        0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE
    };

    // 测试多个不同的明文块
    uint8_t plaintexts[3][SM4_BLOCK_SIZE] = {
        {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF},
        {0xFF, 0xEE, 0xDD, 0xCC, 0xBB, 0xAA, 0x99, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x00},
        {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10}
    };

    sm4_key_t sm4_key;

    if (sm4_key_init(key, &sm4_key) != 0) {
        printf("错误: 密钥初始化失败\n");
        return -1;
    }

    int result = 0;

    for (int i = 0; i < 3; i++) {
        uint8_t ciphertext[SM4_BLOCK_SIZE];
        uint8_t decrypted[SM4_BLOCK_SIZE];

        printf("测试块 %d:\n", i + 1);
        print_hex("  明文", plaintexts[i], SM4_BLOCK_SIZE);

        // 加密
        if (sm4_encrypt(&sm4_key, plaintexts[i], ciphertext) != 0) {
            printf("错误: 加密失败 (块 %d)\n", i + 1);
            result = -1;
            break;
        }

        print_hex("  密文", ciphertext, SM4_BLOCK_SIZE);

        // 解密
        if (sm4_decrypt(&sm4_key, ciphertext, decrypted) != 0) {
            printf("错误: 解密失败 (块 %d)\n", i + 1);
            result = -1;
            break;
        }

        print_hex("  解密", decrypted, SM4_BLOCK_SIZE);

        // 验证
        if (memcmp_safe(plaintexts[i], decrypted, SM4_BLOCK_SIZE) != 0) {
            printf("错误: 解密结果不正确 (块 %d)\n", i + 1);
            result = -1;
            break;
        }

        printf("  ✓ 块 %d 测试通过\n", i + 1);
    }

    if (result == 0) {
        printf("✓ 多块数据测试通过\n\n");
    }

    sm4_key_cleanup(&sm4_key);
    return result;
}

// 主测试函数
int main() {
    printf("SM4算法测试开始\n");
    printf("==================\n\n");

    int total_tests = 0;
    int passed_tests = 0;

    // 运行各项测试
    if (test_sm4_basic() == 0) {
        passed_tests++;
    }
    total_tests++;

    if (test_sm4_null_pointers() == 0) {
        passed_tests++;
    }
    total_tests++;

    if (test_sm4_key_init() == 0) {
        passed_tests++;
    }
    total_tests++;

    if (test_sm4_multiple_blocks() == 0) {
        passed_tests++;
    }
    total_tests++;

    // 测试结果总结
    printf("==================\n");
    printf("测试结果总结:\n");
    printf("总测试数: %d\n", total_tests);
    printf("通过测试: %d\n", passed_tests);
    printf("失败测试: %d\n", total_tests - passed_tests);

    if (passed_tests == total_tests) {
        printf("🎉 所有测试通过！SM4实现正确。\n");
        return 0;
    } else {
        printf("❌ 部分测试失败，请检查实现。\n");
        return 1;
    }
}