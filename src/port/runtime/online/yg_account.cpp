// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_account.h"
#include <nlohmann/json.hpp>
#include "yg_auth.h"

namespace online::yg::account {

Account fetch() {
  Account a;
  const http::Reply r = auth::call("GET", "/api/multiplayer/code");
  if (r.status == 401 || (r.status == 0 && !auth::has_saved_sign_in())) {
    a.signed_out = true;
    a.error = "not signed in to YouGame";
    return a;
  }
  if (r.status != 200) {
    a.error = r.status ? "YouGame answered " + std::to_string(r.status) : r.error;
    return a;
  }
  const nlohmann::json j = nlohmann::json::parse(r.body, nullptr, false);
  if (!j.is_object() || !j.count("code") || !j["code"].is_string()) { a.error = "YouGame's answer had no connect code"; return a; }
  a.code = j["code"].get<std::string>();
  if (j.count("account") && j["account"].is_string()) a.id = j["account"].get<std::string>();
  if (j.count("name") && j["name"].is_string()) a.name = j["name"].get<std::string>();
  if (j.count("username") && j["username"].is_string()) a.username = j["username"].get<std::string>();
  a.ok = true;
  return a;
}

}  // namespace online::yg::account
