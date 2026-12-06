#include <cstdlib>
#include <iostream>

#include "langao/whitelist.hpp"

int main() {
  using namespace langao;
  int failed = 0;

  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << '\n';
      ++failed;
    }
  };

  expect(listed_model_count() >= 40, "model count");
  expect(is_whitelisted("https://api.deepseek.com", "deepseek-flash"), "deepseek allow");
  expect(!is_whitelisted("https://api.deepseek.com", "no-such-model"), "deepseek deny model");
  expect(!is_whitelisted("http://api.deepseek.com", "deepseek-flash"), "http denied in normalize");

  const auto view = resolve_connection("https://api.deepseek.com", "deepseek-flash", true);
  expect(view.state == "ok", "connection ok");

  try {
    const auto url = public_chat_url("https://api.deepseek.com");
    expect(url == "https://api.deepseek.com/chat/completions", "chat url");
  } catch (...) {
    expect(false, "public_chat_url threw");
  }

  try {
    public_chat_url("https://127.0.0.1/v1");
    expect(false, "private host should throw");
  } catch (const std::exception&) {
    expect(true, "private host blocked");
  }

  if (failed) {
    std::cerr << failed << " assertion(s) failed\n";
    return EXIT_FAILURE;
  }
  std::cout << "whitelist_test ok\n";
  return EXIT_SUCCESS;
}
