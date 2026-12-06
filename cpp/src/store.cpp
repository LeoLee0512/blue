#include "langao/store.hpp"

#include <array>
#include <chrono>
#include <sstream>

#include <openssl/rand.h>

#include "langao/catalog.hpp"
#include "langao/whitelist.hpp"

namespace langao {
namespace {

std::string to_hex(const unsigned char* data, std::size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out(len * 2, '\0');
  for (std::size_t i = 0; i < len; ++i) {
    out[i * 2] = kHex[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = kHex[data[i] & 0xf];
  }
  return out;
}

std::string nid(std::string_view prefix) {
  std::array<unsigned char, 8> buf{};
  RAND_bytes(buf.data(), static_cast<int>(buf.size()));
  return std::string(prefix) + "_" + to_hex(buf.data(), buf.size());
}

std::string join_csv(const std::vector<std::string>& ids) {
  std::ostringstream ss;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (i) ss << ',';
    ss << ids[i];
  }
  return ss.str();
}

std::vector<std::string> split_csv(std::string_view raw, const std::vector<std::string>& fallback) {
  if (raw.empty()) return fallback;
  std::vector<std::string> out;
  std::string cur;
  for (char c : raw) {
    if (c == ',') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
    } else if (c != ' ') {
      cur.push_back(c);
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out.empty() ? fallback : out;
}

}  // namespace

Store::Store(Database& db, SecretBoxConfig secrets) : db_(db), secrets_(std::move(secrets)) {}

void Store::ensure_account(std::string_view user_id) {
  if (!db_.connected()) return;
  const std::string uid{user_id};
  db_.query(
      "insert into profiles (user_id, provider, base_url, model, api_key, skills, plugins) "
      "values ($1, 'custom', '', '', '', $2, $3) on conflict (user_id) do nothing",
      {uid, join_csv(default_skill_ids()), join_csv(default_plugin_ids())});
  db_.query(
      "insert into voice_docs (user_id, portrait_md, touch_md, preference_md) "
      "values ($1, $2, $3, $4) on conflict (user_id) do nothing",
      {uid, empty_voice().portrait, empty_voice().touch, empty_voice().preference});
}

AccountSnapshot Store::read_account(std::string_view user_id) {
  ensure_account(user_id);
  AccountSnapshot snap;
  snap.voice = empty_voice();
  snap.settings.skills = default_skill_ids();
  snap.settings.plugins = default_plugin_ids();

  if (!db_.connected()) return snap;
  const std::string uid{user_id};

  for (const auto& row : db_.query(
           "select id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
           "updated_at::text from novels where user_id = $1 order by updated_at desc",
           {uid})) {
    if (row.cols.size() < 10) continue;
    Novel n;
    n.id = row.cols[0];
    n.title = row.cols[1];
    n.genre = row.cols[2];
    n.logline = row.cols[3];
    n.premise = row.cols[4];
    n.style_notes = row.cols[5];
    n.so_far = row.cols[6];
    n.ledger = row.cols[7];
    n.commentary = row.cols[8];
    n.updated_at = row.cols[9];
    snap.novels.push_back(std::move(n));
  }

  auto profiles = db_.query(
      "select provider, base_url, model, api_key, skills, plugins, wild, web_on, thinking, "
      "context_used from profiles where user_id = $1 limit 1",
      {uid});
  if (!profiles.empty() && profiles[0].cols.size() >= 10) {
    const auto& c = profiles[0].cols;
    snap.settings.provider = c[0].empty() ? "custom" : c[0];
    snap.settings.base_url = c[1];
    snap.settings.model = c[2];
    const std::string& stored_key = c[3];
    snap.settings.has_key = !stored_key.empty();
    snap.settings.skills = known_skill_ids(split_csv(c[4], default_skill_ids()));
    snap.settings.plugins = known_plugin_ids(split_csv(c[5], default_plugin_ids()));
    snap.settings.wild = c[6] == "1" || c[6] == "t" || c[6] == "true";
    snap.settings.web = c[7] == "1" || c[7] == "t" || c[7] == "true";
    snap.settings.thinking = c[8].empty() ? "mid" : c[8];
    try {
      snap.settings.context_used = std::stoi(c[9]);
    } catch (...) {
      snap.settings.context_used = 0;
    }
    snap.settings.connection = resolve_connection(snap.settings.base_url, snap.settings.model, snap.settings.has_key);
    snap.settings.usable = snap.settings.connection.state == "ok" || snap.settings.connection.state == "needs_key";
    if (snap.settings.has_key) snap.settings.key_mask = "••••••••";
  }

  auto voices = db_.query(
      "select portrait_md, touch_md, preference_md from voice_docs where user_id = $1 limit 1", {uid});
  if (!voices.empty() && voices[0].cols.size() >= 3) {
    snap.voice.portrait = voices[0].cols[0];
    snap.voice.touch = voices[0].cols[1];
    snap.voice.preference = voices[0].cols[2];
  }

  for (const auto& row : db_.query(
           "select id, kind, title, created_at::text from source_texts where user_id = $1 "
           "order by created_at desc",
           {uid})) {
    if (row.cols.size() < 4) continue;
    SourceNote note;
    note.id = row.cols[0];
    note.kind = row.cols[1];
    note.title = row.cols[2];
    note.created_at = row.cols[3];
    snap.sources.push_back(std::move(note));
  }

  for (const auto& row : db_.query(
           "select day, tokens, user_chars, ai_chars from usage_days where user_id = $1 "
           "order by day desc limit 60",
           {uid})) {
    if (row.cols.size() < 4) continue;
    UsageDay day;
    day.day = row.cols[0];
    try {
      day.tokens = std::stoi(row.cols[1]);
      day.user_chars = std::stoi(row.cols[2]);
      day.ai_chars = std::stoi(row.cols[3]);
    } catch (...) {
    }
    snap.usage.push_back(std::move(day));
  }

  return snap;
}

std::optional<NovelDetail> Store::read_detail(std::string_view user_id, std::string_view novel_id) {
  if (!db_.connected()) return std::nullopt;
  const std::string uid{user_id};
  const std::string nid_str{novel_id};
  auto novels = db_.query(
      "select id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
      "updated_at::text from novels where user_id = $1 and id = $2 limit 1",
      {uid, nid_str});
  if (novels.empty() || novels[0].cols.size() < 10) return std::nullopt;

  NovelDetail detail;
  const auto& c = novels[0].cols;
  detail.novel.id = c[0];
  detail.novel.title = c[1];
  detail.novel.genre = c[2];
  detail.novel.logline = c[3];
  detail.novel.premise = c[4];
  detail.novel.style_notes = c[5];
  detail.novel.so_far = c[6];
  detail.novel.ledger = c[7];
  detail.novel.commentary = c[8];
  detail.novel.updated_at = c[9];

  for (const auto& row : db_.query(
           "select id, parent_id, kind, title, summary, sort_order, status from outline_nodes "
           "where user_id = $1 and novel_id = $2 order by sort_order",
           {uid, nid_str})) {
    if (row.cols.size() < 7) continue;
    OutlineNode node;
    node.id = row.cols[0];
    if (!row.cols[1].empty()) node.parent_id = row.cols[1];
    node.kind = node_kind_from(row.cols[2]);
    node.title = row.cols[3];
    node.summary = row.cols[4];
    try {
      node.sort_order = std::stoi(row.cols[5]);
    } catch (...) {
    }
    node.status = row.cols[6];
    detail.outline.push_back(std::move(node));
  }

  for (const auto& row : db_.query(
           "select id, node_id, title, body, fact, sort_order, updated_at::text from chapters "
           "where user_id = $1 and novel_id = $2 order by sort_order",
           {uid, nid_str})) {
    if (row.cols.size() < 7) continue;
    Chapter ch;
    ch.id = row.cols[0];
    if (!row.cols[1].empty()) ch.node_id = row.cols[1];
    ch.title = row.cols[2];
    ch.body = row.cols[3];
    ch.fact = row.cols[4];
    try {
      ch.sort_order = std::stoi(row.cols[5]);
    } catch (...) {
    }
    ch.updated_at = row.cols[6];
    detail.chapters.push_back(std::move(ch));
  }

  for (const auto& row : db_.query(
           "select id, name, role, bio from characters where user_id = $1 and novel_id = $2 "
           "order by sort_order",
           {uid, nid_str})) {
    if (row.cols.size() < 4) continue;
    Character person;
    person.id = row.cols[0];
    person.name = row.cols[1];
    person.role = row.cols[2];
    person.bio = row.cols[3];
    detail.characters.push_back(std::move(person));
  }

  for (const auto& row : db_.query(
           "select id, role, content, tool_name, created_at::text from messages "
           "where user_id = $1 and novel_id = $2 order by created_at",
           {uid, nid_str})) {
    if (row.cols.size() < 5) continue;
    ChatMessage msg;
    msg.id = row.cols[0];
    msg.role = row.cols[1];
    msg.content = row.cols[2];
    if (!row.cols[3].empty()) msg.tool_name = row.cols[3];
    msg.created_at = row.cols[4];
    detail.messages.push_back(std::move(msg));
  }

  return detail;
}

Novel Store::create_novel(std::string_view user_id, std::string_view title, std::string_view genre,
                          std::string_view logline) {
  ensure_account(user_id);
  Novel novel;
  novel.id = nid("n");
  novel.title = std::string(title).substr(0, 120);
  novel.genre = std::string(genre).substr(0, 40);
  novel.logline = std::string(logline).substr(0, 400);
  novel.updated_at = "now";

  if (db_.connected()) {
    db_.query(
        "insert into novels (id, user_id, title, genre, logline) values ($1, $2, $3, $4, $5)",
        {novel.id, std::string(user_id), novel.title, novel.genre, novel.logline});
  }
  return novel;
}

bool Store::delete_novel(std::string_view user_id, std::string_view novel_id) {
  if (!db_.connected()) return false;
  const std::string uid{user_id};
  const std::string nid_str{novel_id};
  db_.query("delete from messages where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from characters where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from chapters where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from outline_nodes where user_id = $1 and novel_id = $2", {uid, nid_str});
  auto rows = db_.query("delete from novels where user_id = $1 and id = $2 returning id", {uid, nid_str});
  return !rows.empty();
}

}  // namespace langao
