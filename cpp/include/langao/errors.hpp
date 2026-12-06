#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

namespace langao {

inline constexpr std::string_view kAccountGone = "ACCOUNT_GONE";
inline constexpr std::string_view kAccountGoneText = "账号已注销";
inline constexpr std::string_view kSignupConfirmError =
    "请确认已年满 18 周岁并同意《用户协议》《隐私政策》";

class AppError : public std::runtime_error {
 public:
  AppError(std::string_view message, std::string_view code = "")
      : std::runtime_error(std::string(message)), code_(code) {}
  const std::string& code() const { return code_; }

 private:
  std::string code_;
};

}  // namespace langao
