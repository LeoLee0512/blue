#include "langao/secret_box.hpp"

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

namespace langao {
namespace {

constexpr std::string_view kV2 = "enc:v2:";
constexpr std::string_view kV1 = "enc:v1:";

std::array<unsigned char, 32> digest_key(std::string_view secret) {
  std::array<unsigned char, 32> out{};
  SHA256(reinterpret_cast<const unsigned char*>(secret.data()), secret.size(), out.data());
  return out;
}

std::string to_hex(const unsigned char* data, std::size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out(len * 2, '\0');
  for (std::size_t i = 0; i < len; ++i) {
    out[i * 2] = kHex[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = kHex[data[i] & 0xf];
  }
  return out;
}

std::vector<unsigned char> from_hex(std::string_view hex) {
  if (hex.size() % 2 != 0) return {};
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  std::vector<unsigned char> out(hex.size() / 2);
  for (std::size_t i = 0; i < out.size(); ++i) {
    const int hi = nibble(hex[i * 2]);
    const int lo = nibble(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return {};
    out[i] = static_cast<unsigned char>((hi << 4) | lo);
  }
  return out;
}

std::vector<unsigned char> user_aad(std::string_view user_id) {
  const std::string aad = "langao-user:" + std::string(user_id);
  return {aad.begin(), aad.end()};
}

std::optional<std::string> decrypt_gcm(const std::vector<unsigned char>& key,
                                       const std::vector<unsigned char>& iv,
                                       const std::vector<unsigned char>& tag,
                                       const std::vector<unsigned char>& body,
                                       const std::vector<unsigned char>* aad) {
  if (key.size() != 32 || iv.size() != 12 || tag.size() != 16) return std::nullopt;

  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return std::nullopt;

  std::string plain(body.size(), '\0');
  int len = 0;
  int total = 0;
  bool ok = false;

  if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv.size()), nullptr) == 1 &&
      EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) == 1 &&
      (!aad || aad->empty() ||
       EVP_DecryptUpdate(ctx, nullptr, &len, aad->data(), static_cast<int>(aad->size())) == 1) &&
      (body.empty() ||
       EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(plain.data()), &len, body.data(),
                         static_cast<int>(body.size())) == 1) &&
      (total = body.empty() ? 0 : len, true) &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, static_cast<int>(tag.size()),
                          const_cast<unsigned char*>(tag.data())) == 1 &&
      EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(plain.data()) + total, &len) == 1) {
    total += len;
    plain.resize(static_cast<std::size_t>(total));
    ok = true;
  }

  EVP_CIPHER_CTX_free(ctx);
  if (!ok) return std::nullopt;
  return plain;
}

std::string encrypt_gcm(const std::vector<unsigned char>& key, const std::vector<unsigned char>& iv,
                        std::string_view plain, const std::vector<unsigned char>& aad,
                        std::array<unsigned char, 16>& tag_out) {
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) throw std::runtime_error("seal failed");

  std::vector<unsigned char> body(plain.size() + 16);
  int len = 0;
  int total = 0;
  bool ok = false;

  if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1 &&
      EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) == 1 &&
      EVP_EncryptUpdate(ctx, nullptr, &len, aad.data(), static_cast<int>(aad.size())) == 1 &&
      (plain.empty() ||
       EVP_EncryptUpdate(ctx, body.data(), &len, reinterpret_cast<const unsigned char*>(plain.data()),
                         static_cast<int>(plain.size())) == 1) &&
      (total = plain.empty() ? 0 : len, true) &&
      EVP_EncryptFinal_ex(ctx, body.data() + total, &len) == 1 &&
      (total += len, true) &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag_out.data()) == 1) {
    body.resize(static_cast<std::size_t>(total));
    ok = true;
  }

  EVP_CIPHER_CTX_free(ctx);
  if (!ok) throw std::runtime_error("seal failed");
  return std::string(reinterpret_cast<const char*>(body.data()), body.size());
}

}  // namespace

bool is_sealed(std::string_view stored) {
  return stored.starts_with(kV2) || stored.starts_with(kV1);
}

std::string seal_secret(std::string_view plain, std::string_view user_id, const SecretBoxConfig& cfg) {
  if (cfg.encryption_secret.size() < 32) {
    throw std::runtime_error("KEY_ENCRYPTION_SECRET too short");
  }
  const auto key_arr = digest_key(cfg.encryption_secret);
  const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
  std::vector<unsigned char> iv(12);
  if (RAND_bytes(iv.data(), static_cast<int>(iv.size())) != 1) {
    throw std::runtime_error("RAND_bytes failed");
  }

  std::array<unsigned char, 16> tag{};
  const auto body = encrypt_gcm(key, iv, plain, user_aad(user_id), tag);
  return std::string(kV2) + to_hex(iv.data(), iv.size()) + to_hex(tag.data(), tag.size()) +
         to_hex(reinterpret_cast<const unsigned char*>(body.data()), body.size());
}

std::string open_secret(std::string_view stored, std::string_view user_id, const SecretBoxConfig& cfg) {
  if (stored.starts_with(kV2)) {
    const auto hex = stored.substr(kV2.size());
    if (hex.size() < (12 + 16) * 2) throw std::runtime_error("坏密文");
    const auto raw = from_hex(hex);
    if (raw.size() < 28) throw std::runtime_error("坏密文");
    const std::vector<unsigned char> iv(raw.begin(), raw.begin() + 12);
    const std::vector<unsigned char> tag(raw.begin() + 12, raw.begin() + 28);
    const std::vector<unsigned char> body(raw.begin() + 28, raw.end());
    const auto key_arr = digest_key(cfg.encryption_secret);
    const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
    const auto aad = user_aad(user_id);
    if (auto plain = decrypt_gcm(key, iv, tag, body, &aad)) return *plain;
    throw std::runtime_error("无法解密密钥");
  }

  if (stored.starts_with(kV1)) {
    const auto hex = stored.substr(kV1.size());
    if (hex.size() < (12 + 16) * 2) throw std::runtime_error("坏密文");
    const auto raw = from_hex(hex);
    if (raw.size() < 28) throw std::runtime_error("坏密文");
    const std::vector<unsigned char> iv(raw.begin(), raw.begin() + 12);
    const std::vector<unsigned char> tag(raw.begin() + 12, raw.begin() + 28);
    const std::vector<unsigned char> body(raw.begin() + 28, raw.end());

    std::vector<std::string> secrets;
    if (!cfg.legacy_secret.empty()) secrets.push_back(cfg.legacy_secret);
    if (!cfg.auth_secret.empty()) secrets.push_back(cfg.auth_secret);
    if (secrets.empty()) throw std::runtime_error("未配置只读旧密钥");

    for (const auto& secret : secrets) {
      const auto key_arr = digest_key(secret);
      const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
      if (auto plain = decrypt_gcm(key, iv, tag, body, nullptr)) return *plain;
    }
    throw std::runtime_error("无法解密密钥");
  }

  return std::string(stored);
}

}  // namespace langao
