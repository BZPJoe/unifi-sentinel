#pragma once
#include <Arduino.h>
#include <openssl/evp.h>

// Hash the actual bytes delivered to the updater using the host crypto library.
using mbedtls_sha256_context = EVP_MD_CTX*;
inline void mbedtls_sha256_init(EVP_MD_CTX** ctx) { *ctx = EVP_MD_CTX_new(); }
inline int mbedtls_sha256_starts_ret(EVP_MD_CTX** ctx, int) {
  return EVP_DigestInit_ex(*ctx, EVP_sha256(), nullptr) == 1 ? 0 : -1;
}
inline int mbedtls_sha256_update_ret(EVP_MD_CTX** ctx, const uint8_t* p, size_t n) {
  if (fake::io.hashError) return -1;
  return EVP_DigestUpdate(*ctx, p, n) == 1 ? 0 : -1;
}
inline int mbedtls_sha256_finish_ret(EVP_MD_CTX** ctx, uint8_t* digest) {
  return EVP_DigestFinal_ex(*ctx, digest, nullptr) == 1 ? 0 : -1;
}
inline void mbedtls_sha256_free(EVP_MD_CTX** ctx) { EVP_MD_CTX_free(*ctx); }
