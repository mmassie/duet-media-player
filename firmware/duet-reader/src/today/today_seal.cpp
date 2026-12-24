#include "today_seal.h"
#include <string.h>
#include "mbedtls/ecp.h"
#include "mbedtls/gcm.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"

// out = priv * point (point = nullptr: the curve's base point), all little-endian as in RFC 7748
static bool x25519(const uint8_t priv[32], const uint8_t* point, uint8_t out[32], SealRandom rng) {
  mbedtls_ecp_group g; mbedtls_ecp_point p, r; mbedtls_mpi d;
  mbedtls_ecp_group_init(&g); mbedtls_ecp_point_init(&p); mbedtls_ecp_point_init(&r); mbedtls_mpi_init(&d);
  uint8_t k[32];
  memcpy(k, priv, 32);
  k[0] &= 248; k[31] &= 127; k[31] |= 64;
  size_t n = 0;
  bool ok = mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
            mbedtls_mpi_read_binary_le(&d, k, 32) == 0 &&
            (!point || mbedtls_ecp_point_read_binary(&g, &p, point, 32) == 0) &&
            mbedtls_ecp_mul(&g, &r, &d, point ? &p : &g.G, rng, nullptr) == 0 &&
            mbedtls_ecp_point_write_binary(&g, &r, MBEDTLS_ECP_PF_UNCOMPRESSED, &n, out, 32) == 0 && n == 32;
  mbedtls_platform_zeroize(k, sizeof(k));
  mbedtls_ecp_group_free(&g); mbedtls_ecp_point_free(&p); mbedtls_ecp_point_free(&r); mbedtls_mpi_free(&d);
  return ok;
}

bool sealPublicKey(const uint8_t priv[32], uint8_t pub[32], SealRandom rng) { return x25519(priv, nullptr, pub, rng); }

bool sealMakeKey(uint8_t priv[32], uint8_t pub[32], SealRandom rng) {
  return rng(nullptr, priv, 32) == 0 && sealPublicKey(priv, pub, rng);
}

int sealOpen(uint8_t* box, size_t len, const uint8_t priv[32], SealRandom rng) {
  if (len < SEAL_HEADER || memcmp(box, "DUETBOX1", 8) != 0) return -1;
  uint8_t pub[32], shared[32], salt[64], key[32];
  if (!sealPublicKey(priv, pub, rng) || !x25519(priv, box + 8, shared, rng)) return -1;
  memcpy(salt, box + 8, 32);
  memcpy(salt + 32, pub, 32);
  const char* info = "duet today v1";
  bool ok = mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), salt, 64, shared, 32, (const uint8_t*)info, strlen(info), key, 32) == 0;
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  size_t n = len - SEAL_HEADER;
  ok = ok && mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
       mbedtls_gcm_auth_decrypt(&gcm, n, box + 40, 12, box, 8, box + 52, 16, box + SEAL_HEADER, box + SEAL_HEADER) == 0;
  mbedtls_gcm_free(&gcm);
  mbedtls_platform_zeroize(shared, sizeof(shared));
  mbedtls_platform_zeroize(key, sizeof(key));
  if (!ok) return -1;
  box[SEAL_HEADER + n] = 0;
  return (int)n;
}
