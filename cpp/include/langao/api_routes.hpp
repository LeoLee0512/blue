#pragma once

#include <string_view>

namespace langao::routes {

// Frozen P1 surface — keep in sync with http_server.cpp and docs/CPP_REWRITE.md

inline constexpr std::string_view kHealth = "GET /health";
inline constexpr std::string_view kMeta = "GET /api/v1/meta";

inline constexpr std::string_view kRegister = "POST /api/v1/auth/register";
inline constexpr std::string_view kLogin = "POST /api/v1/auth/login";
inline constexpr std::string_view kLogout = "POST /api/v1/auth/logout";
inline constexpr std::string_view kMe = "GET /api/v1/auth/me";

inline constexpr std::string_view kBootstrap = "GET /api/v1/bootstrap";
inline constexpr std::string_view kCreateNovel = "POST /api/v1/novels";
inline constexpr std::string_view kGetNovel = "GET /api/v1/novels/:id";
inline constexpr std::string_view kPatchNovel = "PATCH /api/v1/novels/:id";
inline constexpr std::string_view kDeleteNovel = "DELETE /api/v1/novels/:id";

inline constexpr std::string_view kSaveOutline = "POST /api/v1/novels/:id/outline";
inline constexpr std::string_view kDeleteOutline = "DELETE /api/v1/novels/:id/outline/:nodeId";
inline constexpr std::string_view kApplyTemplate = "POST /api/v1/novels/:id/outline/template";

inline constexpr std::string_view kSaveChapter = "POST /api/v1/novels/:id/chapters";
inline constexpr std::string_view kDeleteChapter = "DELETE /api/v1/novels/:id/chapters/:chapterId";
inline constexpr std::string_view kListVersions = "GET /api/v1/novels/:id/chapters/:chapterId/versions";
inline constexpr std::string_view kRestoreVersion = "POST /api/v1/novels/:id/chapters/:chapterId/restore";
inline constexpr std::string_view kContinuity = "POST /api/v1/novels/:id/continuity";

inline constexpr std::string_view kSaveCharacter = "POST /api/v1/novels/:id/characters";
inline constexpr std::string_view kDeleteCharacter = "DELETE /api/v1/novels/:id/characters/:characterId";

inline constexpr std::string_view kAgent = "POST /api/v1/novels/:id/agent";
inline constexpr std::string_view kAgentStream = "POST /api/v1/novels/:id/agent/stream";

inline constexpr std::string_view kOffers = "GET /api/v1/billing/offers";
inline constexpr std::string_view kSeat = "GET /api/v1/billing/seat";
inline constexpr std::string_view kOpenOrder = "POST /api/v1/billing/orders";
inline constexpr std::string_view kVoidOrder = "POST /api/v1/billing/orders/:id/void";
inline constexpr std::string_view kConfirmOrder = "POST /api/v1/billing/orders/:id/confirm";

}  // namespace langao::routes
