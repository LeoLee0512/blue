#include "langao/billing.hpp"

#include <openssl/crypto.h>
#include <openssl/sha.h>

namespace langao {
namespace {

constexpr int kFreeRank = 0;

int rank_of(std::string_view plan) {
  if (plan == "night") return 2;
  if (plan == "cup") return 1;
  return kFreeRank;
}

Seat seat_from_rank(int rank, std::int64_t until_unix) {
  Seat seat;
  if (rank >= 2) {
    seat.id = "night";
    seat.until_unix = until_unix;
    seat.novel_limit = -1;
    seat.learn = true;
    seat.repeat_review = true;
    return seat;
  }
  if (rank == 1) {
    seat.id = "cup";
    seat.until_unix = until_unix;
    seat.novel_limit = -1;
    seat.learn = false;
    seat.repeat_review = true;
    return seat;
  }
  seat.id = "free";
  seat.until_unix = 0;
  seat.novel_limit = 1;
  seat.learn = false;
  seat.repeat_review = false;
  return seat;
}

}  // namespace

const std::vector<Offer>& offers() {
  static const std::vector<Offer> catalog = {
      {"cup", "一杯", "三十天。习作只有一本，一杯不限本书，评书可以再听。", 1800, 30, 1},
      {"night", "长夜", "三十天，含一杯的全部。可以把你写过的交给蓝稿。", 6800, 30, 2},
  };
  return catalog;
}

const Offer* find_offer(std::string_view sku) {
  for (const auto& offer : offers()) {
    if (offer.sku == sku) return &offer;
  }
  return nullptr;
}

Seat effective_seat(std::string_view stored_plan, std::int64_t until_unix, std::int64_t now_unix) {
  const int rank = rank_of(stored_plan);
  if (rank == kFreeRank || until_unix <= now_unix) return seat_from_rank(kFreeRank, 0);
  return seat_from_rank(rank, until_unix);
}

Seat grant_seat(const Seat& current, std::string_view sku, std::int64_t now_unix) {
  const Offer* offer = find_offer(sku);
  if (!offer || offer->days <= 0 || offer->amount_fen <= 0) return current;
  const std::int64_t base = current.until_unix > now_unix ? current.until_unix : now_unix;
  const int rank = std::max(rank_of(current.id), offer->rank);
  return seat_from_rank(rank, base + static_cast<std::int64_t>(offer->days) * 86400);
}

PayEffect payment_effect(std::string_view order_state) {
  if (order_state == "open") return PayEffect::Grant;
  if (order_state == "granted") return PayEffect::Replay;
  return PayEffect::Reject;
}

bool billing_secret_matches(std::string_view provided, std::string_view configured) {
  if (configured.size() < 16) return false;
  unsigned char left[SHA256_DIGEST_LENGTH];
  unsigned char right[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const unsigned char*>(provided.data()), provided.size(), left);
  SHA256(reinterpret_cast<const unsigned char*>(configured.data()), configured.size(), right);
  return CRYPTO_memcmp(left, right, SHA256_DIGEST_LENGTH) == 0;
}

}  // namespace langao
