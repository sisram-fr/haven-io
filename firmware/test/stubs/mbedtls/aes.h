// haven-io : remplaçant minimal de « mbedtls/aes.h » pour les tests sur PC.
// Il s'appuie sur l'AES déjà présent dans le projet (crypto2Wutils.h / tiny-AES),
// vérifié dans les tests avec le vecteur officiel FIPS-197.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "protocol/crypto_2w_utils.h"

#define MBEDTLS_AES_ENCRYPT 1

typedef struct { AES_ctx ctx; } mbedtls_aes_context;

inline void mbedtls_aes_init(mbedtls_aes_context *c) { memset(c, 0, sizeof(*c)); }
inline void mbedtls_aes_free(mbedtls_aes_context *c) { memset(c, 0, sizeof(*c)); }
inline int mbedtls_aes_setkey_enc(mbedtls_aes_context *c, const unsigned char *key, unsigned int bits) {
    if (bits != 128) return -1;
    AES_init_ctx(&c->ctx, key);
    return 0;
}
inline int mbedtls_aes_crypt_ecb(mbedtls_aes_context *c, int, const unsigned char in[16], unsigned char out[16]) {
    uint8_t block[16];
    memcpy(block, in, 16);
    AES_ECB_encrypt(&c->ctx, block);
    memcpy(out, block, 16);
    return 0;
}
// Mode CFB128 (chiffrement), comme mbedtls.
inline int mbedtls_aes_crypt_cfb128(mbedtls_aes_context *c, int, size_t length, size_t *iv_off,
                                    unsigned char iv[16], const unsigned char *in, unsigned char *out) {
    size_t n = *iv_off;
    for (size_t i = 0; i < length; i++) {
        if (n == 0) AES_ECB_encrypt(&c->ctx, iv);
        out[i] = iv[n] = static_cast<unsigned char>(in[i] ^ iv[n]);
        n = (n + 1) & 0x0F;
    }
    *iv_off = n;
    return 0;
}
