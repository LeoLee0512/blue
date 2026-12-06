#pragma once

#include <string>
#include <string_view>

namespace langao {

struct SecretBoxConfig {
  std::string encryption_secret;
  std::string legacy_secret;
  std::string auth_secret;  // also tried for enc:v1 reads
};

bool is_sealed(std::string_view stored);

/** AES-256-GCM enc:v2 with AAD langao-user:{userId}. */
std::string seal_secret(std::string_view plain, std::string_view user_id, const SecretBoxConfig& cfg);

/** Open enc:v2 (dedicated key + AAD) or enc:v1 ladder. Throws std::runtime_error on failure. */
std::string open_secret(std::string_view stored, std::string_view user_id, const SecretBoxConfig& cfg);

}  // namespace langao
