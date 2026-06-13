#ifndef EZ_SM4_H
#define EZ_SM4_H

#include <stdint.h>
#include <stddef.h>

// SM4密钥和块大小常量
#define SM4_KEY_SIZE 16
#define SM4_BLOCK_SIZE 16

// SM4密钥结构
typedef struct
{
    uint8_t key[SM4_KEY_SIZE];
    uint32_t round_keys[32];
} sm4_key_t;

// SM4加密函数
// 参数:
//   plaintext: 明文数据（16字节）
//   key: SM4密钥结构
//   ciphertext: 输出密文（16字节）
// 返回值: 0表示成功，其他值表示失败
int sm4_encrypt(const sm4_key_t* key, const uint8_t* plaintext, uint8_t* ciphertext);

// SM4解密函数
// 参数:
//   ciphertext: 密文数据（16字节）
//   key: SM4密钥结构
//   plaintext: 输出明文（16字节）
// 返回值: 0表示成功，其他值表示失败
int sm4_decrypt(const sm4_key_t* key, const uint8_t* ciphertext, uint8_t* plaintext);

// 初始化SM4密钥
// 参数:
//   key_data: 原始密钥数据（16字节）
//   key: 输出SM4密钥结构
// 返回值: 0表示成功，其他值表示失败
int sm4_key_init(const uint8_t* key_data, sm4_key_t* key);

// 清理SM4密钥结构（安全删除密钥数据）
void sm4_key_cleanup(sm4_key_t* key);

#endif // EZ_SM4_H
