#include <cstdlib>
#include <iostream>

#include "langao/auth.hpp"

int main() {
  using namespace langao;
  int failed = 0;
  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << '\n';
      ++failed;
    }
  };

  const auto exact = extract_cookie("a=1; langao_session=good; b=2", kSessionCookie);
  expect(exact && *exact == "good", "exact cookie");

  const auto evil = extract_cookie("evil_langao_session=bad; x=1", kSessionCookie);
  expect(!evil, "reject substring cookie name");

  const std::string hashed = hash_password("password123");
  expect(hashed.starts_with("pbkdf2_sha256$"), "hash prefix");
  expect(verify_password("password123", hashed), "verify ok");
  expect(!verify_password("wrong-password", hashed), "verify reject");

  if (failed) return EXIT_FAILURE;
  std::cout << "auth_cookie_test ok\n";
  return EXIT_SUCCESS;
}
