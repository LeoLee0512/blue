#include <cstdlib>
#include <iostream>
#include <string>

#include "langao/billing.hpp"

int main() {
  using namespace langao;
  int failed = 0;
  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << '\n';
      ++failed;
    }
  };

  const auto free_now = effective_seat("free", 0, 1'700'000'000);
  expect(free_now.id == "free" && free_now.novel_limit == 1 && !free_now.learn, "free seat");

  const auto expired = effective_seat("night", 1'700'000'000, 1'700'000'000);
  expect(expired.id == "free" && expired.until_unix == 0, "expiry is inclusive of now");

  const auto missing = effective_seat("night", 0, 1'700'000'000);
  expect(missing.id == "free", "missing until is not a permanent night");

  const auto garbage = effective_seat("gold", 1'800'000'000, 1'700'000'000);
  expect(garbage.id == "free", "unknown plan is free");

  const auto live = effective_seat("cup", 1'800'000'000, 1'700'000'000);
  expect(live.id == "cup" && live.novel_limit < 0 && live.repeat_review && !live.learn, "live cup");

  const std::int64_t now = 1'700'000'000;
  const auto bought = grant_seat(free_now, "cup", now);
  expect(bought.id == "cup" && bought.until_unix == now + 30LL * 86400, "cup from free adds 30 days");
  expect(find_offer("cup") && find_offer("cup")->amount_fen == 1800, "cup is 1800 fen");
  expect(find_offer("night") && find_offer("night")->amount_fen == 6800, "night is 6800 fen");
  expect(find_offer("ink") == nullptr, "ink is not for sale");

  const auto kept = grant_seat(effective_seat("night", now + 10 * 86400, now), "cup", now);
  expect(kept.id == "night" && kept.until_unix == now + 40LL * 86400, "cup purchase keeps night and extends");

  const auto upgraded = grant_seat(live, "night", now);
  expect(upgraded.id == "night" && upgraded.learn && upgraded.until_unix == live.until_unix + 30LL * 86400,
         "night upgrades cup from its existing expiry");

  expect(payment_effect("open") == PayEffect::Grant, "open grants");
  expect(payment_effect("granted") == PayEffect::Replay, "granted replays");
  expect(payment_effect("void") == PayEffect::Reject, "void rejects");
  expect(payment_effect("paid") == PayEffect::Reject, "unknown state rejects");

  const std::string secret = "billing-secret-16b";
  expect(billing_secret_matches(secret, secret), "matching billing secret");
  expect(!billing_secret_matches("billing-secret-16c", secret), "wrong billing secret");
  expect(!billing_secret_matches(secret, "short"), "short configured secret fails closed");
  expect(!billing_secret_matches("", secret), "empty provided secret fails");

  if (failed) return EXIT_FAILURE;
  std::cout << "billing_test ok\n";
  return EXIT_SUCCESS;
}
