#include <algorithm>
#include <cstdlib>
#include <iostream>

#include "langao/secret_box.hpp"

int main() {
  using namespace langao;
  int failed = 0;
  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << '\n';
      ++failed;
    }
  };

  SecretBoxConfig cfg{
      .encryption_secret = "abcdefghijklmnopqrstuvwxyz012345",
      .legacy_secret = "",
      .auth_secret = "auth-secret-for-v1-ladder-tests-xx",
  };

  const std::string sealed = seal_secret("sk-test-key", "user-1", cfg);
  expect(is_sealed(sealed), "sealed prefix");
  expect(sealed.starts_with("enc:v2:"), "v2 prefix");
  // Node format: enc:v2:<b64url>:<b64url>:<b64url>
  expect(std::count(sealed.begin(), sealed.end(), ':') == 4, "three colon-separated fields after prefix");
  expect(open_secret(sealed, "user-1", cfg) == "sk-test-key", "roundtrip");
  expect(seal_secret("", "user-1", cfg).empty(), "empty plain stays empty");

  try {
    open_secret(sealed, "user-2", cfg);
    expect(false, "aad mismatch should fail");
  } catch (...) {
    expect(true, "aad mismatch blocked");
  }

  if (failed) {
    std::cerr << failed << " assertion(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "secret_box_test ok\n";
  return EXIT_SUCCESS;
}
