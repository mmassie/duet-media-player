// today_seal.h — opens the encrypted "your day" file.
//
// Anyone may hold Duet's public key: it only locks. The private key that unlocks is made
// on the Inkplate and never leaves it.
//
//   "DUETBOX1" | sender's one-time public key (32) | nonce (12) | tag (16) | ciphertext
//   key = HKDF-SHA256(X25519 shared secret, salt = one-time key + Duet's key, "duet today v1")
//   AES-256-GCM, with "DUETBOX1" as additional data
//
// tools/publish-today.py writes this format.
#pragma once
#include <stdint.h>
#include <stddef.h>

const size_t SEAL_HEADER = 8 + 32 + 12 + 16;

typedef int (*SealRandom)(void* ctx, unsigned char* out, size_t len);
bool sealMakeKey(uint8_t priv[32], uint8_t pub[32], SealRandom rng);
bool sealPublicKey(const uint8_t priv[32], uint8_t pub[32], SealRandom rng);
// Unlocks `box` in place. On success the text starts at box + SEAL_HEADER, 0-terminated,
// and its length is returned; -1 if it isn't for this Duet or was damaged.
// `box` needs one spare byte after `len`.
int sealOpen(uint8_t* box, size_t len, const uint8_t priv[32], SealRandom rng);
