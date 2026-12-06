#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "langao/types.hpp"

namespace langao {

struct Offer {
  std::string_view sku;
  std::string_view title;
  std::string_view detail;
  int amount_fen{0};
  int days{0};
  int rank{0};
};

const std::vector<Offer>& offers();
const Offer* find_offer(std::string_view sku);

/** Stored plan is honored only while `until_unix > now`. Anything else is free. */
Seat effective_seat(std::string_view stored_plan, std::int64_t until_unix, std::int64_t now_unix);

/**
 * Extend time from the later of the current expiry and `now`.
 * Rank never decreases. `current` must already be an effective seat.
 * Unknown sku returns `current` unchanged.
 */
Seat grant_seat(const Seat& current, std::string_view sku, std::int64_t now_unix);

enum class PayEffect { Grant, Replay, Reject };

PayEffect payment_effect(std::string_view order_state);

/** Fail closed when the configured secret is shorter than 16 bytes. Comparison is on SHA-256 digests. */
bool billing_secret_matches(std::string_view provided, std::string_view configured);

}  // namespace langao
