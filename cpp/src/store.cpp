#include "langao/store.hpp"

#include <array>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <vector>

#include <openssl/rand.h>

#include "langao/catalog.hpp"
#include "langao/errors.hpp"
#include "langao/utf8.hpp"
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
  std::array<unsigned char, 9> buf{};
  if (RAND_bytes(buf.data(), static_cast<int>(buf.size())) != 1) {
    throw AppError("随机数失败");
  }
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

void ensure_write(Database& db) {
  if (!db.last_ok()) throw AppError("没有写入");
}

bool known_genre(std::string_view genre) {
  for (const auto& g : genres()) {
    if (g == genre) return true;
  }
  return false;
}

OutlineNode map_node(const Database::Row& row) {
  OutlineNode node;
  if (row.cols.size() < 7) return node;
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
  return node;
}

Chapter map_chapter(const Database::Row& row) {
  Chapter ch;
  if (row.cols.size() < 7) return ch;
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
  return ch;
}

Character map_character(const Database::Row& row) {
  Character person;
  if (row.cols.size() < 4) return person;
  person.id = row.cols[0];
  person.name = row.cols[1];
  person.role = row.cols[2];
  person.bio = row.cols[3];
  return person;
}

}  // namespace

Store::Store(Database& db, SecretBoxConfig secrets) : db_(db), secrets_(std::move(secrets)) {}

Novel Store::map_novel_row(const Database::Row& row) const {
  Novel n;
  if (row.cols.size() < 10) return n;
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
  return n;
}

void Store::ensure_account(std::string_view user_id) {
  if (!db_.connected()) return;
  const std::string uid{user_id};
  auto alive = db_.query("select id from \"user\" where id = $1 limit 1", {uid});
  if (alive.empty()) throw AppError(kAccountGoneText, kAccountGone);
  db_.query(
      "insert into profiles (user_id, provider, base_url, model, api_key, skills, plugins) "
      "values ($1, 'custom', '', '', '', $2, $3) on conflict (user_id) do nothing",
      {uid, join_csv(default_skill_ids()), join_csv(default_plugin_ids())});
  db_.query(
      "insert into voice_docs (user_id, portrait_md, touch_md, preference_md) "
      "values ($1, $2, $3, $4) on conflict (user_id) do nothing",
      {uid, empty_voice().portrait, empty_voice().touch, empty_voice().preference});
}

void Store::touch_novel(std::string_view user_id, std::string_view novel_id) {
  if (!db_.connected()) return;
  db_.query("update novels set updated_at = now() where id = $1 and user_id = $2",
            {std::string(novel_id), std::string(user_id)});
  ensure_write(db_);
}

std::optional<Novel> Store::owned_novel(std::string_view user_id, std::string_view novel_id) {
  if (!db_.connected()) return std::nullopt;
  auto rows = db_.query(
      "select id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
      "updated_at::text from novels where id = $1 and user_id = $2 limit 1",
      {std::string(novel_id), std::string(user_id)});
  if (rows.empty()) {
    ensure_write(db_);
    return std::nullopt;
  }
  return map_novel_row(rows[0]);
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
    snap.novels.push_back(map_novel_row(row));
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
    snap.settings.has_key = !c[3].empty();
    snap.settings.skills = known_skill_ids(split_csv(c[4], default_skill_ids()));
    snap.settings.plugins = known_plugin_ids(split_csv(c[5], default_plugin_ids()));
    snap.settings.wild = c[6] == "1" || c[6] == "t" || c[6] == "true";
    snap.settings.web = c[7] == "1" || c[7] == "t" || c[7] == "true";
    snap.settings.thinking = c[8].empty() ? "mid" : c[8];
    try {
      snap.settings.context_used = std::stoi(c[9]);
    } catch (...) {
    }
    snap.settings.connection =
        resolve_connection(snap.settings.base_url, snap.settings.model, snap.settings.has_key);
    snap.settings.usable =
        snap.settings.connection.state == "ok" || snap.settings.connection.state == "needs_key";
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
    snap.sources.push_back(SourceNote{row.cols[0], row.cols[1], row.cols[2], row.cols[3]});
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
  auto novel = owned_novel(user_id, novel_id);
  if (!novel) return std::nullopt;
  NovelDetail detail;
  detail.novel = *novel;
  const std::string uid{user_id};
  const std::string nid_str{novel_id};

  for (const auto& row : db_.query(
           "select id, parent_id, kind, title, summary, sort_order, status from outline_nodes "
           "where user_id = $1 and novel_id = $2 order by sort_order, title",
           {uid, nid_str})) {
    detail.outline.push_back(map_node(row));
  }
  for (const auto& row : db_.query(
           "select id, node_id, title, body, fact, sort_order, updated_at::text from chapters "
           "where user_id = $1 and novel_id = $2 order by sort_order, updated_at",
           {uid, nid_str})) {
    detail.chapters.push_back(map_chapter(row));
  }
  for (const auto& row : db_.query(
           "select id, name, role, bio from characters where user_id = $1 and novel_id = $2 "
           "order by sort_order, name",
           {uid, nid_str})) {
    detail.characters.push_back(map_character(row));
  }
  for (const auto& row : db_.query(
           "select id, role, content, tool_name, created_at::text from messages "
           "where user_id = $1 and novel_id = $2 order by created_at limit 80",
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
  // FREE_FOR_ALL currently forces plan=night in Node; do not enforce free seat limit here.
  const std::string clipped_title = clip_text(title, 80);
  if (clipped_title.empty()) throw AppError("请写一个书名");
  const std::string g = known_genre(genre) ? std::string(genre) : genres().front();
  const std::string log = clip_text(logline, 400);
  Novel novel;
  novel.id = nid("n");
  novel.title = clipped_title;
  novel.genre = g;
  novel.logline = log;

  if (!db_.connected()) {
    novel.updated_at = "";
    return novel;
  }
  auto rows = db_.query(
      "insert into novels (id, user_id, title, genre, logline) values ($1, $2, $3, $4, $5) "
      "returning id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
      "updated_at::text",
      {novel.id, std::string(user_id), novel.title, novel.genre, novel.logline});
  if (rows.empty()) throw AppError(db_.last_ok() ? "创建作品失败" : "没有写入");
  return map_novel_row(rows[0]);
}

std::optional<Novel> Store::update_novel(std::string_view user_id, const NovelUpdate& input) {
  ensure_account(user_id);
  const std::string title = clip_text(input.title, 80);
  if (title.empty()) throw AppError("书名不能空");
  const std::string genre = known_genre(input.genre) ? input.genre : "";
  auto rows = db_.query(
      "update novels set title = $1, genre = $2, logline = $3, premise = $4, style_notes = $5, "
      "so_far = $6, ledger = $7, updated_at = now() "
      "where id = $8 and user_id = $9 "
      "returning id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
      "updated_at::text",
      {title, genre, clip_text(input.logline, 400), clip_text(input.premise, 6000),
       clip_text(input.style_notes, 2400), clip_text(input.so_far, 2400), clip_text(input.ledger, 8000),
       input.id, std::string(user_id)});
  if (rows.empty()) {
    ensure_write(db_);
    return std::nullopt;
  }
  return map_novel_row(rows[0]);
}

bool Store::delete_novel(std::string_view user_id, std::string_view novel_id) {
  if (!owned_novel(user_id, novel_id)) return false;
  const std::string uid{user_id};
  const std::string nid_str{novel_id};
  db_.query("delete from messages where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from characters where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from chapters where user_id = $1 and novel_id = $2", {uid, nid_str});
  db_.query("delete from outline_nodes where user_id = $1 and novel_id = $2", {uid, nid_str});
  auto rows = db_.query("delete from novels where user_id = $1 and id = $2 returning id", {uid, nid_str});
  ensure_write(db_);
  return !rows.empty();
}

std::optional<OutlineNode> Store::save_outline_node(std::string_view user_id, const OutlineInput& input) {
  if (!owned_novel(user_id, input.novel_id)) return std::nullopt;
  const std::string kind = to_string(node_kind_from(input.kind));
  const std::string title = clip_text(input.title, 80).empty() ? "未命名" : clip_text(input.title, 80);
  const std::string summary = clip_text(input.summary, 500);
  std::string parent_id = input.parent_id ? clip_text(*input.parent_id, 40) : "";
  if (!parent_id.empty()) {
    auto parent = db_.query(
        "select id from outline_nodes where id = $1 and novel_id = $2 and user_id = $3",
        {parent_id, input.novel_id, std::string(user_id)});
    if (parent.empty()) parent_id.clear();
  }

  if (input.id) {
    auto rows = db_.query(
        "update outline_nodes set parent_id = nullif($1, ''), kind = $2, title = $3, summary = $4 "
        "where id = $5 and novel_id = $6 and user_id = $7 "
        "returning id, parent_id, kind, title, summary, sort_order, status",
        {parent_id, kind, title, summary, *input.id, input.novel_id, std::string(user_id)});
    if (rows.empty()) {
      ensure_write(db_);
      return std::nullopt;
    }
    touch_novel(user_id, input.novel_id);
    return map_node(rows[0]);
  }

  auto order_rows = db_.query(
      "select coalesce(max(sort_order), 0) + 1 from outline_nodes where novel_id = $1 and user_id = $2",
      {input.novel_id, std::string(user_id)});
  const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
  const std::string id = nid("o");
  auto rows = db_.query(
      "insert into outline_nodes (id, novel_id, user_id, parent_id, kind, title, summary, sort_order) "
      "values ($1, $2, $3, nullif($4, ''), $5, $6, $7, $8) "
      "returning id, parent_id, kind, title, summary, sort_order, status",
      {id, input.novel_id, std::string(user_id), parent_id, kind, title, summary, next});
  ensure_write(db_);
  touch_novel(user_id, input.novel_id);
  if (rows.empty()) return std::nullopt;
  return map_node(rows[0]);
}

bool Store::delete_outline_node(std::string_view user_id, std::string_view novel_id,
                                std::string_view node_id) {
  auto rows = db_.query(
      "select id, coalesce(parent_id, '') from outline_nodes where novel_id = $1 and user_id = $2",
      {std::string(novel_id), std::string(user_id)});
  std::unordered_map<std::string, std::vector<std::string>> children;
  bool found = false;
  for (const auto& row : rows) {
    if (row.cols.size() < 2) continue;
    if (row.cols[0] == node_id) found = true;
    if (!row.cols[1].empty()) children[row.cols[1]].push_back(row.cols[0]);
  }
  if (!found) return false;
  std::unordered_set<std::string> drop;
  std::vector<std::string> stack{std::string(node_id)};
  while (!stack.empty()) {
    auto cur = stack.back();
    stack.pop_back();
    if (!drop.insert(cur).second) continue;
    for (const auto& child : children[cur]) stack.push_back(child);
  }
  for (const auto& id : drop) {
    db_.query("delete from outline_nodes where id = $1 and user_id = $2", {id, std::string(user_id)});
    ensure_write(db_);
  }
  touch_novel(user_id, novel_id);
  return true;
}

std::optional<std::string> Store::apply_template(std::string_view user_id, std::string_view novel_id,
                                                 bool force) {
  if (!owned_novel(user_id, novel_id)) return std::string("找不到这部作品");
  auto existing = db_.query(
      "select id from outline_nodes where novel_id = $1 and user_id = $2 limit 1",
      {std::string(novel_id), std::string(user_id)});
  if (!existing.empty() && !force) return std::string("大纲里已经有内容");
  db_.query("delete from outline_nodes where novel_id = $1 and user_id = $2",
            {std::string(novel_id), std::string(user_id)});
  std::unordered_map<std::string, std::string> ids;
  int order = 1;
  for (const auto& node : empty_acts()) {
    const std::string id = nid("o");
    ids[node.ref] = id;
    const std::string parent = node.parent.empty() ? "" : ids[node.parent];
    db_.query(
        "insert into outline_nodes (id, novel_id, user_id, parent_id, kind, title, summary, sort_order) "
        "values ($1, $2, $3, nullif($4, ''), $5, $6, $7, $8)",
        {id, std::string(novel_id), std::string(user_id), parent, to_string(node.kind), node.title,
         node.summary, std::to_string(order)});
    ensure_write(db_);
    ++order;
  }
  touch_novel(user_id, novel_id);
  return std::nullopt;
}

std::optional<Chapter> Store::save_chapter(std::string_view user_id, const ChapterInput& input) {
  if (!owned_novel(user_id, input.novel_id)) return std::nullopt;
  std::string title = clip_text(input.title, 80);
  if (title.empty()) title = "未命名章节";
  const std::string body = clip_text(input.body, 20000);
  std::string node_id = input.node_id ? clip_text(*input.node_id, 40) : "";
  if (!node_id.empty()) {
    auto node = db_.query(
        "select id from outline_nodes where id = $1 and novel_id = $2 and user_id = $3",
        {node_id, input.novel_id, std::string(user_id)});
    if (node.empty()) node_id.clear();
  }

  if (input.id) {
    auto rows = db_.query(
        "update chapters set title = $1, body = $2, node_id = nullif($3, ''), updated_at = now() "
        "where id = $4 and novel_id = $5 and user_id = $6 "
        "returning id, node_id, title, body, fact, sort_order, updated_at::text",
        {title, body, node_id, *input.id, input.novel_id, std::string(user_id)});
    if (rows.empty()) {
      ensure_write(db_);
      return std::nullopt;
    }
    touch_novel(user_id, input.novel_id);
    return map_chapter(rows[0]);
  }

  auto order_rows = db_.query(
      "select coalesce(max(sort_order), 0) + 1 from chapters where novel_id = $1 and user_id = $2",
      {input.novel_id, std::string(user_id)});
  const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
  const std::string id = nid("c");
  auto rows = db_.query(
      "insert into chapters (id, novel_id, user_id, node_id, title, body, sort_order) "
      "values ($1, $2, $3, nullif($4, ''), $5, $6, $7) "
      "returning id, node_id, title, body, fact, sort_order, updated_at::text",
      {id, input.novel_id, std::string(user_id), node_id, title, body, next});
  ensure_write(db_);
  touch_novel(user_id, input.novel_id);
  if (rows.empty()) return std::nullopt;
  return map_chapter(rows[0]);
}

bool Store::delete_chapter(std::string_view user_id, std::string_view novel_id,
                           std::string_view chapter_id) {
  auto rows = db_.query(
      "delete from chapters where id = $1 and novel_id = $2 and user_id = $3 returning id",
      {std::string(chapter_id), std::string(novel_id), std::string(user_id)});
  ensure_write(db_);
  if (rows.empty()) return false;
  touch_novel(user_id, novel_id);
  return true;
}

std::optional<Character> Store::save_character(std::string_view user_id, const CharacterInput& input) {
  if (!owned_novel(user_id, input.novel_id)) return std::nullopt;
  const std::string name = clip_text(input.name, 40);
  if (name.empty()) throw AppError("人物需要一个名字");
  const std::string role = clip_text(input.role, 80);
  const std::string bio = clip_text(input.bio, 2400);

  if (input.id) {
    auto rows = db_.query(
        "update characters set name = $1, role = $2, bio = $3 "
        "where id = $4 and novel_id = $5 and user_id = $6 "
        "returning id, name, role, bio",
        {name, role, bio, *input.id, input.novel_id, std::string(user_id)});
    if (rows.empty()) {
      ensure_write(db_);
      return std::nullopt;
    }
    touch_novel(user_id, input.novel_id);
    return map_character(rows[0]);
  }

  auto same = db_.query(
      "select id from characters where novel_id = $1 and user_id = $2 and name = $3 limit 1",
      {input.novel_id, std::string(user_id), name});
  if (!same.empty()) {
    auto rows = db_.query(
        "update characters set role = $1, bio = $2 where id = $3 and user_id = $4 "
        "returning id, name, role, bio",
        {role, bio, same[0].cols[0], std::string(user_id)});
    if (rows.empty()) {
      ensure_write(db_);
      return std::nullopt;
    }
    touch_novel(user_id, input.novel_id);
    return map_character(rows[0]);
  }

  auto order_rows = db_.query(
      "select coalesce(max(sort_order), 0) + 1 from characters where novel_id = $1 and user_id = $2",
      {input.novel_id, std::string(user_id)});
  const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
  const std::string id = nid("p");
  auto rows = db_.query(
      "insert into characters (id, novel_id, user_id, name, role, bio, sort_order) "
      "values ($1, $2, $3, $4, $5, $6, $7) returning id, name, role, bio",
      {id, input.novel_id, std::string(user_id), name, role, bio, next});
  ensure_write(db_);
  if (rows.empty()) return std::nullopt;
  touch_novel(user_id, input.novel_id);
  return map_character(rows[0]);
}

bool Store::delete_character(std::string_view user_id, std::string_view novel_id,
                             std::string_view character_id) {
  auto rows = db_.query(
      "delete from characters where id = $1 and novel_id = $2 and user_id = $3 returning id",
      {std::string(character_id), std::string(novel_id), std::string(user_id)});
  ensure_write(db_);
  if (rows.empty()) return false;
  touch_novel(user_id, novel_id);
  return true;
}

}  // namespace langao
