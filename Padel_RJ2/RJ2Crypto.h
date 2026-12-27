#pragma once
#include <Arduino.h>
#include <esp_random.h>
#include <esp_arduino_version.h>

#if ESP_ARDUINO_VERSION_MAJOR >= 4
#include <psa/crypto.h>
#else
#include <mbedtls/sha256.h>
#include <mbedtls/gcm.h>
#endif

// Same SHA-256 bytes on each core, both for pairing and for streamed OTA images.
namespace rj2 {
class Sha256 {
#if ESP_ARDUINO_VERSION_MAJOR >= 4
  psa_hash_operation_t ctx = PSA_HASH_OPERATION_INIT;
#else
  mbedtls_sha256_context ctx;
#endif
  bool ok;
public:
  Sha256() {
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    ok = psa_crypto_init() == PSA_SUCCESS &&
         psa_hash_setup(&ctx, PSA_ALG_SHA_256) == PSA_SUCCESS;
#else
    mbedtls_sha256_init(&ctx);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ok = mbedtls_sha256_starts(&ctx, 0) == 0;
#else
    ok = mbedtls_sha256_starts_ret(&ctx, 0) == 0;
#endif
#endif
  }
  Sha256(const Sha256 &) = delete;
  Sha256 &operator=(const Sha256 &) = delete;
  ~Sha256() {
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    psa_hash_abort(&ctx);
#else
    mbedtls_sha256_free(&ctx);
#endif
  }
  bool add(const uint8_t *p, size_t size) {
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    ok = ok && psa_hash_update(&ctx, p, size) == PSA_SUCCESS;
#elif ESP_ARDUINO_VERSION_MAJOR >= 3
    ok = ok && mbedtls_sha256_update(&ctx, p, size) == 0;
#else
    ok = ok && mbedtls_sha256_update_ret(&ctx, p, size) == 0;
#endif
    return ok;
  }
  bool finish(uint8_t out[32]) {
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    size_t length = 0;
    return ok && psa_hash_finish(&ctx, out, 32, &length) == PSA_SUCCESS && length == 32;
#elif ESP_ARDUINO_VERSION_MAJOR >= 3
    return ok && mbedtls_sha256_finish(&ctx, out) == 0;
#else
    return ok && mbedtls_sha256_finish_ret(&ctx, out) == 0;
#endif
  }
};

inline bool hash(const String &text, uint8_t out[32]) {
  Sha256 hash;
  return hash.add(reinterpret_cast<const uint8_t*>(text.c_str()), text.length()) && hash.finish(out);
}

// Preserve the dashboard wire format: 12-byte nonce, ciphertext, 16-byte GCM tag.
inline bool seal(const uint8_t key[32], const String &topic, const String &text,
                 uint8_t *packet, size_t capacity) {
  if (capacity < text.length() + 28) return false;
  esp_fill_random(packet, 12);
  const auto *aad = reinterpret_cast<const uint8_t*>(topic.c_str());
  const auto *data = reinterpret_cast<const uint8_t*>(text.c_str());
#if ESP_ARDUINO_VERSION_MAJOR >= 4
  if (psa_crypto_init() != PSA_SUCCESS) return false;
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attributes, 256);
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_ENCRYPT);
  psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
  psa_key_id_t id = PSA_KEY_ID_NULL;
  psa_status_t status = psa_import_key(&attributes, key, 32, &id);
  psa_reset_key_attributes(&attributes);
  if (status != PSA_SUCCESS) return false;
  size_t length = 0;
  status = psa_aead_encrypt(id, PSA_ALG_GCM, packet, 12, aad, topic.length(),
                            data, text.length(), packet + 12, capacity - 12, &length);
  psa_destroy_key(id);
  return status == PSA_SUCCESS && length == text.length() + 16;
#else
  mbedtls_gcm_context ctx;
  mbedtls_gcm_init(&ctx);
  int status = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
  if (!status) status = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT,
      text.length(), packet, 12, aad, topic.length(), data, packet + 12,
      16, packet + 12 + text.length());
  mbedtls_gcm_free(&ctx);
  return status == 0;
#endif
}
} // namespace rj2
