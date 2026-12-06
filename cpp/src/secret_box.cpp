#include "langao/secret_box.hpp"

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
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

std::string to_base64url(const unsigned char* data, std::size_t len) {
  static constexpr char kTable[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve((len + 2) / 3 * 4);
  std::size_t i = 0;
  while (i + 3 <= len) {
    const unsigned int n = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
    out.push_back(kTable[(n >> 6) & 63]);
    out.push_back(kTable[n & 63]);
    i += 3;
  }
  const std::size_t rem = len - i;
  if (rem == 1) {
    const unsigned int n = data[i] << 16;
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
  } else if (rem == 2) {
    const unsigned int n = (data[i] << 16) | (data[i + 1] << 8);
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
    out.push_back(kTable[(n >> 6) & 63]);
  }
  return out;
}

int b64url_value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '-') return 62;
  if (c == '_') return 63;
  return -1;
}

std::vector<unsigned char> from_base64url(std::string_view in) {
  std::vector<unsigned char> out;
  out.reserve(in.size() * 3 / 4);
  int val = 0;
  int valb = -8;
  for (char c : in) {
    if (c == '=') break;
    const int d = b64url_value(c);
    if (d < 0) return {};
    val = (val << 6) | d;
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<unsigned char>((val >> valb) & 0xff));
      valb -= 8;
    }
  }
  return out;
}

std::vector<unsigned char> user_aad(std::string_view user_id) {
  const std::string aad = "langao-user:" + std::string(user_id);
  return {aad.begin(), aad.end()};
}

struct CipherParts {
  std::vector<unsigned char> iv;
  std::vector<unsigned char> tag;
  std::vector<unsigned char> body;
};

std::optional<CipherParts> parse_parts(std::string_view stored, std::string_view prefix) {
  if (!stored.starts_with(prefix)) return std::nullopt;
  const auto payload = stored.substr(prefix.size());
  std::vector<std::string_view> pieces;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= payload.size(); ++i) {
    if (i == payload.size() || payload[i] == ':') {
      pieces.push_back(payload.substr(start, i - start));
      start = i + 1;
    }
  }
  if (pieces.size() != 3) return std::nullopt;
  CipherParts decoded;
  decoded.iv = from_base64url(pieces[0]);
  decoded.tag = from_base64url(pieces[1]);
  decoded.body = from_base64url(pieces[2]);
  // Match Node: iv=12, tag=16, body non-empty.
  if (decoded.iv.size() != 12 || decoded.tag.size() != 16 || decoded.body.empty()) return std::nullopt;
  return decoded;
}

std::optional<std::string> decrypt_gcm(const std::vector<unsigned char>& key, const CipherParts& parts,
                                       const std::vector<unsigned char>* aad) {
  if (key.size() != 32) return std::nullopt;

  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return std::nullopt;

  std::string plain(parts.body.size(), '\0');
  int len = 0;
  int total = 0;
  bool ok = false;

  if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1 &&
      EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), parts.iv.data()) == 1 &&
      (!aad || aad->empty() ||
       EVP_DecryptUpdate(ctx, nullptr, &len, aad->data(), static_cast<int>(aad->size())) == 1) &&
      EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(plain.data()), &len, parts.body.data(),
                        static_cast<int>(parts.body.size())) == 1 &&
      (total = len, true) &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char*>(parts.tag.data())) == 1 &&
      EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(plain.data()) + total, &len) == 1) {
    total += len;
    plain.resize(static_cast<std::size_t>(total));
    ok = true;
  }

  EVP_CIPHER_CTX_free(ctx);
  if (!ok) return std::nullopt;
  return plain;
}

}  // namespace

bool is_sealed(std::string_view stored) {
  return stored.starts_with(kV2) || stored.starts_with(kV1);
}

std::string seal_secret(std::string_view plain, std::string_view user_id, const SecretBoxConfig& cfg) {
  if (plain.empty()) return "";
  if (cfg.encryption_secret.size() < 32) {
    throw std::runtime_error("KEY_ENCRYPTION_SECRET too short");
  }
  const auto key_arr = digest_key(cfg.encryption_secret);
  const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
  std::vector<unsigned char> iv(12);
  if (RAND_bytes(iv.data(), static_cast<int>(iv.size())) != 1) {
    throw std::runtime_error("RAND_bytes failed");
  }

  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  if (!ctx) throw std::runtime_error("seal failed");

  const auto aad = user_aad(user_id);
  std::vector<unsigned char> body(plain.size() + 16);
  std::array<unsigned char, 16> tag{};
  int len = 0;
  int total = 0;
  bool ok = false;

  if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1 &&
      EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) == 1 &&
      EVP_EncryptUpdate(ctx, nullptr, &len, aad.data(), static_cast<int>(aad.size())) == 1 &&
      EVP_EncryptUpdate(ctx, body.data(), &len, reinterpret_cast<const unsigned char*>(plain.data()),
                        static_cast<int>(plain.size())) == 1 &&
      (total = len, true) &&
      EVP_EncryptFinal_ex(ctx, body.data() + total, &len) == 1 &&
      (total += len, true) &&
      EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag.data()) == 1) {
    body.resize(static_cast<std::size_t>(total));
    ok = true;
  }
  EVP_CIPHER_CTX_free(ctx);
  if (!ok) throw std::runtime_error("seal failed");

  return std::string(kV2) + to_base64url(iv.data(), iv.size()) + ":" + to_base64url(tag.data(), tag.size()) +
         ":" + to_base64url(body.data(), body.size());
}

std::string open_secret(std::string_view stored, std::string_view user_id, const SecretBoxConfig& cfg) {
  if (stored.empty()) return "";
  if (!is_sealed(stored)) return std::string(stored);

  const bool v2 = stored.starts_with(kV2);
  const auto decoded = parse_parts(stored, v2 ? kV2 : kV1);
  if (!decoded) throw std::runtime_error("坏密文");

  if (v2) {
    const auto key_arr = digest_key(cfg.encryption_secret);
    const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
    const auto aad = user_aad(user_id);
    if (auto plain = decrypt_gcm(key, *decoded, &aad)) return *plain;
    throw std::runtime_error("无法解密密钥");
  }

  // enc:v1 ladder matches Node: dedicated → auth → legacy.
  std::vector<std::string> secrets;
  std::unordered_set<std::string> seen;
  auto push = [&](const std::string& secret) {
    if (secret.empty() || seen.count(secret)) return;
    seen.insert(secret);
    secrets.push_back(secret);
  };
  push(cfg.encryption_secret);
  push(cfg.auth_secret);
  push(cfg.legacy_secret);
  if (secrets.empty()) throw std::runtime_error("未配置只读旧密钥");

  for (const auto& secret : secrets) {
    const auto key_arr = digest_key(secret);
    const std::vector<unsigned char> key(key_arr.begin(), key_arr.end());
    if (auto plain = decrypt_gcm(key, *decoded, nullptr)) return *plain;
  }
  throw std::runtime_error("无法解密密钥");
}

}  // namespace langao
