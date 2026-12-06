#include "langao/store.hpp"

#include <array>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <vector>

#include <openssl/rand.h>

#include "langao/billing.hpp"
#include "langao/catalog.hpp"
#include "langao/errors.hpp"
#include "langao/graph.hpp"
#include "langao/secret_box.hpp"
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

void insert_version(Database& db, const std::string& id, const std::string& parent, const std::string& chapter_id,
                    const std::string& novel_id, const std::string& user_id, const std::string& title,
                    const std::string& body, const std::string& fact) {
  auto rows = db.query(
      "insert into chapter_versions (id, chapter_id, novel_id, user_id, parent_id, title, body, fact) "
      "values ($1, $2, $3, $4, nullif($5, ''), $6, $7, $8) returning id",
      {id, chapter_id, novel_id, user_id, parent, title, body, fact});
  if (rows.empty()) throw AppError("没有写入");
}

const VersionNode* find_version(const VersionChain& chain, std::string_view id) {
  for (const auto& node : chain.nodes) {
    if (node.id == id) return &node;
  }
  return nullptr;
}

/** Persist a new head. Returns the fact that must be stored on the chapter row. */
std::string record_version(Database& db, const std::string& user_id, const std::string& novel_id,
                           const std::string& chapter_id, const std::string& old_title, const std::string& new_title,
                           const std::string& old_body, const std::string& old_fact, const std::string& new_body,
                           std::string_view incoming_fact) {
  auto latest = db.query(
      "select id, body, fact from chapter_versions where chapter_id = $1 and user_id = $2 "
      "order by seq desc limit 1",
      {chapter_id, user_id});
  if (!db.last_ok()) throw AppError("没有写入");

  VersionChain chain;
  bool seed_unwritten = false;
  std::string seed_title;
  if (!latest.empty() && latest[0].cols.size() >= 3) {
    VersionNode head;
    head.id = latest[0].cols[0];
    head.body = latest[0].cols[1];
    head.fact = latest[0].cols[2];
    chain.nodes.push_back(head);
    chain.head_id = head.id;
  } else if (!old_body.empty() || !old_fact.empty()) {
    VersionNode seed;
    seed.id = nid("ver");
    seed.body = old_body;
    seed.fact = old_fact;
    chain.nodes.push_back(seed);
    chain.head_id = seed.id;
    seed_unwritten = true;
    seed_title = old_title.empty() ? new_title : old_title;
  }

  const std::string previous_head = chain.head_id;
  auto next = commit_version(std::move(chain), nid("ver"), new_body, clip_text(incoming_fact, 400));
  if (!next) throw AppError("版本链坏了");
  const auto* head = find_version(*next, next->head_id);
  if (!head) throw AppError("版本链坏了");

  if (seed_unwritten) {
    insert_version(db, previous_head, "", chapter_id, novel_id, user_id, seed_title, old_body, old_fact);
  }
  if (head->id != previous_head) {
    insert_version(db, head->id, head->parent_id, chapter_id, novel_id, user_id, new_title, head->body, head->fact);
  }
  return head->fact;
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
      "context_used, plan, coalesce(extract(epoch from plan_until)::bigint::text, ''), "
      "extract(epoch from now())::bigint::text from profiles where user_id = $1 limit 1",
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
    if (c.size() >= 13) {
      std::int64_t until = 0;
      std::int64_t now = 0;
      try {
        if (!c[11].empty()) until = std::stoll(c[11]);
        if (!c[12].empty()) now = std::stoll(c[12]);
      } catch (...) {
        until = 0;
        now = 0;
      }
      snap.seat = effective_seat(c[10], until, now);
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

namespace {

struct ClockSeat {
  Seat seat;
  std::int64_t now{0};
};

std::int64_t parse_i64(std::string_view text) {
  if (text.empty()) return 0;
  try {
    return std::stoll(std::string(text));
  } catch (...) {
    return 0;
  }
}

ClockSeat load_clock_seat(Database& db, const std::string& user_id) {
  ClockSeat clock;
  auto now_rows = db.query("select extract(epoch from now())::bigint::text");
  if (!db.last_ok()) throw AppError("没有写入");
  if (!now_rows.empty() && !now_rows[0].cols.empty()) clock.now = parse_i64(now_rows[0].cols[0]);
  auto rows = db.query(
      "select plan, coalesce(extract(epoch from plan_until)::bigint::text, '') "
      "from profiles where user_id = $1",
      {user_id});
  if (!db.last_ok()) throw AppError("没有写入");
  std::string plan = "free";
  std::int64_t until = 0;
  if (!rows.empty() && rows[0].cols.size() >= 2) {
    plan = rows[0].cols[0];
    until = parse_i64(rows[0].cols[1]);
  }
  clock.seat = effective_seat(plan, until, clock.now);
  return clock;
}

}  // namespace

Novel Store::create_novel(std::string_view user_id, std::string_view title, std::string_view genre,
                          std::string_view logline) {
  ensure_account(user_id);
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
  std::optional<Novel> saved;
  const std::string uid{user_id};
  const bool ok = db_.run_tx([&](Database&) {
    db_.query("select user_id from profiles where user_id = $1 for update", {uid});
    if (!db_.last_ok()) return false;
    const ClockSeat clock = load_clock_seat(db_, uid);
    auto count_rows = db_.query("select count(*)::bigint::text from novels where user_id = $1", {uid});
    if (!db_.last_ok() || count_rows.empty() || count_rows[0].cols.empty()) return false;
    const auto count = parse_i64(count_rows[0].cols[0]);
    if (clock.seat.novel_limit >= 0 && count >= clock.seat.novel_limit) {
      throw AppError("第二本书，要先坐下来。一杯咖啡，一个月。");
    }
    auto rows = db_.query(
        "insert into novels (id, user_id, title, genre, logline) values ($1, $2, $3, $4, $5) "
        "returning id, title, genre, logline, premise, style_notes, so_far, ledger, commentary, "
        "updated_at::text",
        {novel.id, uid, novel.title, novel.genre, novel.logline});
    if (rows.empty()) return false;
    saved = map_novel_row(rows[0]);
    return true;
  });
  if (!ok || !saved) throw AppError("没有写入");
  return *saved;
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
  bool missing = false;
  const bool ok = db_.run_tx([&](Database&) {
    db_.query("delete from messages where user_id = $1 and novel_id = $2", {uid, nid_str});
    ensure_write(db_);
    db_.query("delete from characters where user_id = $1 and novel_id = $2", {uid, nid_str});
    ensure_write(db_);
    db_.query("delete from chapter_versions where user_id = $1 and novel_id = $2", {uid, nid_str});
    ensure_write(db_);
    db_.query("delete from chapters where user_id = $1 and novel_id = $2", {uid, nid_str});
    ensure_write(db_);
    db_.query("delete from outline_nodes where user_id = $1 and novel_id = $2", {uid, nid_str});
    ensure_write(db_);
    auto rows = db_.query("delete from novels where user_id = $1 and id = $2 returning id", {uid, nid_str});
    if (!db_.last_ok()) return false;
    if (rows.empty()) {
      missing = true;
      return false;
    }
    return true;
  });
  if (missing) return false;
  if (!ok) throw AppError("没有写入");
  return true;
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
  if (!parent_id.empty() && input.id) {
    auto link_rows = db_.query(
        "select id, coalesce(parent_id, '') from outline_nodes where novel_id = $1 and user_id = $2",
        {input.novel_id, std::string(user_id)});
    std::vector<OutlineLink> links;
    links.reserve(link_rows.size());
    for (const auto& row : link_rows) {
      if (row.cols.size() < 2) continue;
      links.push_back(OutlineLink{row.cols[0], row.cols[1]});
    }
    if (parent_closes_cycle(links, *input.id, parent_id)) throw AppError("大纲不能绕回自己");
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
  const std::string incoming_fact = input.fact ? *input.fact : "";
  std::string node_id = input.node_id ? clip_text(*input.node_id, 40) : "";
  if (!node_id.empty()) {
    auto node = db_.query(
        "select id from outline_nodes where id = $1 and novel_id = $2 and user_id = $3",
        {node_id, input.novel_id, std::string(user_id)});
    if (node.empty()) node_id.clear();
  }

  std::optional<Chapter> saved;
  bool missing = false;
  const std::string uid{user_id};
  const bool ok = db_.run_tx([&](Database&) {
    if (input.id) {
      auto cur = db_.query(
          "select body, fact, title from chapters where id = $1 and novel_id = $2 and user_id = $3",
          {*input.id, input.novel_id, uid});
      if (!db_.last_ok()) return false;
      if (cur.empty() || cur[0].cols.size() < 3) {
        missing = true;
        return false;
      }
      const std::string fact = record_version(db_, uid, input.novel_id, *input.id, cur[0].cols[2], title,
                                              cur[0].cols[0], cur[0].cols[1], body, incoming_fact);
      auto rows = db_.query(
          "update chapters set title = $1, body = $2, fact = $3, node_id = nullif($4, ''), updated_at = now() "
          "where id = $5 and novel_id = $6 and user_id = $7 "
          "returning id, node_id, title, body, fact, sort_order, updated_at::text",
          {title, body, fact, node_id, *input.id, input.novel_id, uid});
      if (rows.empty()) return false;
      saved = map_chapter(rows[0]);
    } else {
      auto order_rows = db_.query(
          "select coalesce(max(sort_order), 0) + 1 from chapters where novel_id = $1 and user_id = $2",
          {input.novel_id, uid});
      if (!db_.last_ok()) return false;
      const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
      const std::string id = nid("c");
      auto inserted = db_.query(
          "insert into chapters (id, novel_id, user_id, node_id, title, body, sort_order) "
          "values ($1, $2, $3, nullif($4, ''), $5, $6, $7) returning id",
          {id, input.novel_id, uid, node_id, title, body, next});
      if (inserted.empty()) return false;
      const std::string fact =
          record_version(db_, uid, input.novel_id, id, "", title, "", "", body, incoming_fact);
      auto rows = db_.query(
          "update chapters set fact = $1, updated_at = now() where id = $2 and user_id = $3 "
          "returning id, node_id, title, body, fact, sort_order, updated_at::text",
          {fact, id, uid});
      if (rows.empty()) return false;
      saved = map_chapter(rows[0]);
    }
    touch_novel(uid, input.novel_id);
    return true;
  });
  if (missing) return std::nullopt;
  if (!ok || !saved) throw AppError("没有写入");
  return saved;
}

bool Store::delete_chapter(std::string_view user_id, std::string_view novel_id,
                           std::string_view chapter_id) {
  bool missing = false;
  const std::string uid{user_id};
  const bool ok = db_.run_tx([&](Database&) {
    db_.query("delete from chapter_versions where chapter_id = $1 and user_id = $2",
              {std::string(chapter_id), uid});
    ensure_write(db_);
    auto rows = db_.query(
        "delete from chapters where id = $1 and novel_id = $2 and user_id = $3 returning id",
        {std::string(chapter_id), std::string(novel_id), uid});
    if (!db_.last_ok()) return false;
    if (rows.empty()) {
      missing = true;
      return false;
    }
    touch_novel(uid, novel_id);
    return true;
  });
  if (missing) return false;
  if (!ok) throw AppError("没有写入");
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

std::optional<std::vector<ChapterVersionView>> Store::list_versions(std::string_view user_id,
                                                                   std::string_view novel_id,
                                                                   std::string_view chapter_id) {
  if (!db_.connected()) throw AppError("数据库未连接");
  auto chapter = db_.query(
      "select id from chapters where id = $1 and novel_id = $2 and user_id = $3",
      {std::string(chapter_id), std::string(novel_id), std::string(user_id)});
  if (!db_.last_ok()) throw AppError("没有写入");
  if (chapter.empty()) return std::nullopt;
  auto rows = db_.query(
      "select id, coalesce(parent_id, ''), title, body, fact, created_at::text "
      "from chapter_versions where chapter_id = $1 and user_id = $2 order by seq asc",
      {std::string(chapter_id), std::string(user_id)});
  if (!db_.last_ok()) throw AppError("没有写入");
  std::vector<ChapterVersionView> out;
  out.reserve(rows.size());
  for (const auto& row : rows) {
    if (row.cols.size() < 6) continue;
    ChapterVersionView view;
    view.id = row.cols[0];
    view.parent_id = row.cols[1];
    view.title = row.cols[2];
    view.body = row.cols[3];
    view.fact = row.cols[4];
    view.created_at = row.cols[5];
    out.push_back(std::move(view));
  }
  if (!out.empty()) out.back().head = true;
  return out;
}

std::optional<Chapter> Store::restore_chapter(std::string_view user_id, std::string_view novel_id,
                                              std::string_view chapter_id, std::string_view version_id) {
  if (!owned_novel(user_id, novel_id)) return std::nullopt;
  std::optional<Chapter> saved;
  bool missing_chapter = false;
  bool not_ancestor = false;
  const std::string uid{user_id};
  const bool ok = db_.run_tx([&](Database&) {
    auto chapter = db_.query(
        "select title from chapters where id = $1 and novel_id = $2 and user_id = $3",
        {std::string(chapter_id), std::string(novel_id), uid});
    if (!db_.last_ok()) return false;
    if (chapter.empty()) {
      missing_chapter = true;
      return false;
    }
    auto rows = db_.query(
        "select id, coalesce(parent_id, ''), title, body, fact from chapter_versions "
        "where chapter_id = $1 and user_id = $2 order by seq asc",
        {std::string(chapter_id), uid});
    if (!db_.last_ok()) return false;
    if (rows.empty()) {
      not_ancestor = true;
      return false;
    }
    VersionChain chain;
    std::string target_title;
    for (const auto& row : rows) {
      if (row.cols.size() < 5) continue;
      VersionNode node;
      node.id = row.cols[0];
      node.parent_id = row.cols[1];
      node.body = row.cols[3];
      node.fact = row.cols[4];
      if (node.id == version_id) target_title = row.cols[2];
      chain.nodes.push_back(std::move(node));
    }
    if (chain.nodes.empty()) {
      not_ancestor = true;
      return false;
    }
    chain.head_id = chain.nodes.back().id;
    auto next = restore_version(std::move(chain), nid("ver"), version_id);
    if (!next) {
      not_ancestor = true;
      return false;
    }
    const VersionNode* head = nullptr;
    for (const auto& node : next->nodes) {
      if (node.id == next->head_id) head = &node;
    }
    if (!head) return false;
    insert_version(db_, head->id, head->parent_id, std::string(chapter_id), std::string(novel_id), uid,
                   target_title.empty() ? chapter[0].cols[0] : target_title, head->body, head->fact);
    auto updated = db_.query(
        "update chapters set title = $1, body = $2, fact = $3, updated_at = now() "
        "where id = $4 and novel_id = $5 and user_id = $6 "
        "returning id, node_id, title, body, fact, sort_order, updated_at::text",
        {target_title.empty() ? chapter[0].cols[0] : target_title, head->body, head->fact,
         std::string(chapter_id), std::string(novel_id), uid});
    if (updated.empty()) return false;
    saved = map_chapter(updated[0]);
    touch_novel(uid, novel_id);
    return true;
  });
  if (missing_chapter) return std::nullopt;
  if (not_ancestor) throw AppError("这一版不在当前历史上");
  if (!ok || !saved) throw AppError("没有写入");
  return saved;
}

std::vector<ContinuityHit> Store::check_continuity(std::string_view user_id, std::string_view novel_id,
                                                   std::string_view proposed_title, std::string_view proposed_body) {
  if (!db_.connected()) throw AppError("数据库未连接");
  auto novel = owned_novel(user_id, novel_id);
  if (!novel) throw AppError("找不到这部作品");
  std::vector<std::string> names;
  for (const auto& row : db_.query(
           "select name from characters where novel_id = $1 and user_id = $2 order by sort_order asc",
           {std::string(novel_id), std::string(user_id)})) {
    if (!row.cols.empty() && !row.cols[0].empty()) names.push_back(row.cols[0]);
  }
  std::vector<ContinuityChapter> chapters;
  for (const auto& row : db_.query(
           "select title, body from chapters where novel_id = $1 and user_id = $2 order by sort_order asc",
           {std::string(novel_id), std::string(user_id)})) {
    if (row.cols.size() < 2) continue;
    chapters.push_back(ContinuityChapter{row.cols[0], row.cols[1]});
  }
  return continuity_check(names, chapters, novel->ledger, proposed_title, proposed_body);
}

ModelDoor Store::open_model(std::string_view user_id) {
  ModelDoor door;
  ensure_account(user_id);
  auto rows = db_.query(
      "select base_url, model, api_key, thinking from profiles where user_id = $1 limit 1",
      {std::string(user_id)});
  if (!db_.last_ok()) {
    door.error = "没有写入";
    return door;
  }
  if (rows.empty() || rows[0].cols.size() < 4 || rows[0].cols[0].empty() || rows[0].cols[1].empty()) {
    door.error = "还没有连接模型";
    return door;
  }
  if (rows[0].cols[2].empty()) {
    door.error = "还没有密钥";
    return door;
  }
  try {
    door.url = public_chat_url(rows[0].cols[0]);
  } catch (const std::exception& err) {
    door.error = err.what();
    return door;
  }
  try {
    door.api_key = open_secret(rows[0].cols[2], user_id, secrets_);
  } catch (const std::exception&) {
    door.error = "密钥打不开";
    return door;
  }
  if (door.api_key.empty()) {
    door.error = "还没有密钥";
    return door;
  }
  door.model = rows[0].cols[1];
  door.ok = true;
  return door;
}

bool Store::commit_staged(std::string_view user_id, std::string_view novel_id, const StagedWrites& staged) {
  if (!staged.chapter && !staged.ledger && staged.characters.empty()) return true;
  if (!owned_novel(user_id, novel_id)) return false;
  const std::string uid{user_id};
  const std::string novel{novel_id};
  return db_.run_tx([&](Database&) {
    if (staged.chapter) {
      const std::string title = clip_text(staged.chapter->title, 80);
      if (title.empty()) throw AppError("请写一个章名");
      const std::string body = clip_text(staged.chapter->body, 20000);
      const std::string so_far = clip_text(staged.chapter->so_far, 2400);
      auto found = db_.query(
          "select id, body, fact, title from chapters where novel_id = $1 and user_id = $2 and title = $3 limit 1",
          {novel, uid, title});
      if (!db_.last_ok()) return false;
      if (!found.empty() && found[0].cols.size() >= 4) {
        const std::string fact = record_version(db_, uid, novel, found[0].cols[0], found[0].cols[3], title,
                                                found[0].cols[1], found[0].cols[2], body, staged.chapter->fact);
        auto updated = db_.query(
            "update chapters set body = $1, fact = $2, updated_at = now() "
            "where id = $3 and user_id = $4 returning id",
            {body, fact, found[0].cols[0], uid});
        if (updated.empty()) return false;
      } else {
        auto order_rows = db_.query(
            "select coalesce(max(sort_order), 0) + 1 from chapters where novel_id = $1 and user_id = $2",
            {novel, uid});
        if (!db_.last_ok()) return false;
        const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
        const std::string id = nid("c");
        auto inserted = db_.query(
            "insert into chapters (id, novel_id, user_id, title, body, sort_order) "
            "values ($1, $2, $3, $4, $5, $6) returning id",
            {id, novel, uid, title, body, next});
        if (inserted.empty()) return false;
        const std::string fact = record_version(db_, uid, novel, id, "", title, "", "", body, staged.chapter->fact);
        auto updated = db_.query("update chapters set fact = $1 where id = $2 and user_id = $3 returning id",
                                 {fact, id, uid});
        if (updated.empty()) return false;
      }
      if (!so_far.empty()) {
        db_.query("update novels set so_far = $1 where id = $2 and user_id = $3", {so_far, novel, uid});
        ensure_write(db_);
      }
    }
    if (staged.ledger) {
      db_.query("update novels set ledger = $1 where id = $2 and user_id = $3",
                {clip_text(*staged.ledger, 8000), novel, uid});
      ensure_write(db_);
    }
    for (const auto& person : staged.characters) {
      const std::string name = clip_text(person.name, 40);
      if (name.empty()) throw AppError("人物需要一个名字");
      const std::string role = clip_text(person.role, 80);
      const std::string bio = clip_text(person.bio, 2400);
      auto same = db_.query(
          "select id from characters where novel_id = $1 and user_id = $2 and name = $3 limit 1",
          {novel, uid, name});
      if (!db_.last_ok()) return false;
      if (!same.empty()) {
        auto updated = db_.query(
            "update characters set role = $1, bio = $2 where id = $3 and user_id = $4 returning id",
            {role, bio, same[0].cols[0], uid});
        if (updated.empty()) return false;
      } else {
        auto order_rows = db_.query(
            "select coalesce(max(sort_order), 0) + 1 from characters where novel_id = $1 and user_id = $2",
            {novel, uid});
        if (!db_.last_ok()) return false;
        const std::string next = order_rows.empty() || order_rows[0].cols.empty() ? "1" : order_rows[0].cols[0];
        auto inserted = db_.query(
            "insert into characters (id, novel_id, user_id, name, role, bio, sort_order) "
            "values ($1, $2, $3, $4, $5, $6, $7) returning id",
            {nid("p"), novel, uid, name, role, bio, next});
        if (inserted.empty()) return false;
      }
    }
    touch_novel(uid, novel);
    return true;
  });
}

Seat Store::read_seat(std::string_view user_id) {
  if (!db_.connected()) throw AppError("数据库未连接");
  ensure_account(user_id);
  return load_clock_seat(db_, std::string(user_id)).seat;
}

OrderView Store::open_billing_order(std::string_view user_id, std::string_view sku) {
  const Offer* offer = find_offer(sku);
  if (!offer) throw AppError("没有这个座位");
  if (!db_.connected()) throw AppError("数据库未连接");
  ensure_account(user_id);
  OrderView opened;
  bool duplicate = false;
  const std::string uid{user_id};
  const std::string id = nid("bill");
  const bool ok = db_.run_tx([&](Database&) {
    auto existing = db_.query(
        "select id from billing_orders where user_id = $1 and state = 'open' limit 1", {uid});
    if (!db_.last_ok()) return false;
    if (!existing.empty()) {
      duplicate = true;
      return false;
    }
    auto rows = db_.query(
        "insert into billing_orders (id, user_id, sku, amount_fen, state) "
        "values ($1, $2, $3, $4, 'open') returning id, sku, amount_fen::text, state",
        {id, uid, std::string(offer->sku), std::to_string(offer->amount_fen)});
    if (rows.empty()) {
      if (db_.last_error().find("billing_orders_one_open") != std::string::npos) duplicate = true;
      return false;
    }
    if (rows[0].cols.size() < 4) return false;
    opened.id = rows[0].cols[0];
    opened.sku = rows[0].cols[1];
    opened.amount_fen = static_cast<int>(parse_i64(rows[0].cols[2]));
    opened.state = rows[0].cols[3];
    return opened.amount_fen == offer->amount_fen;
  });
  if (duplicate) throw AppError("还有一张未结的单");
  if (!ok || opened.id.empty()) throw AppError("没有写入");
  return opened;
}

bool Store::void_billing_order(std::string_view user_id, std::string_view order_id) {
  if (!db_.connected()) throw AppError("数据库未连接");
  auto rows = db_.query(
      "update billing_orders set state = 'void' where id = $1 and user_id = $2 and state = 'open' returning id",
      {std::string(order_id), std::string(user_id)});
  if (!db_.last_ok()) throw AppError("没有写入");
  return !rows.empty();
}

ConfirmOutcome Store::confirm_billing_order(std::string_view order_id) {
  if (!db_.connected()) throw AppError("数据库未连接");
  ConfirmOutcome outcome;
  bool reject = false;
  std::string reject_msg;
  const bool ok = db_.run_tx([&](Database&) {
    auto rows = db_.query(
        "select user_id, sku, state, amount_fen::text from billing_orders where id = $1 for update",
        {std::string(order_id)});
    if (!db_.last_ok()) return false;
    if (rows.empty() || rows[0].cols.size() < 4) {
      reject = true;
      reject_msg = "找不到这张单";
      return false;
    }
    const std::string user = rows[0].cols[0];
    const std::string sku = rows[0].cols[1];
    const auto effect = payment_effect(rows[0].cols[2]);
    if (effect == PayEffect::Reject) {
      reject = true;
      reject_msg = "这张单已经作废";
      return false;
    }
    if (effect == PayEffect::Replay) {
      outcome.replay = true;
      outcome.seat = load_clock_seat(db_, user).seat;
      return true;
    }
    const Offer* offer = find_offer(sku);
    const int amount = static_cast<int>(parse_i64(rows[0].cols[3]));
    if (!offer || amount <= 0) {
      reject = true;
      reject_msg = "金额不对";
      return false;
    }
    db_.query("select user_id from profiles where user_id = $1 for update", {user});
    if (!db_.last_ok()) return false;
    const ClockSeat clock = load_clock_seat(db_, user);
    const Seat granted = grant_seat(clock.seat, sku, clock.now);
    if (granted.id == clock.seat.id && granted.until_unix == clock.seat.until_unix) {
      reject = true;
      reject_msg = "没有这个座位";
      return false;
    }
    auto profile = db_.query(
        "update profiles set plan = $1, plan_until = to_timestamp($2::double precision) "
        "where user_id = $3 returning user_id",
        {granted.id, std::to_string(granted.until_unix), user});
    if (profile.empty()) {
      reject = true;
      reject_msg = "没有这个座位";
      return false;
    }
    auto marked = db_.query(
        "update billing_orders set state = 'granted', granted_at = clock_timestamp(), "
        "seat_until = to_timestamp($2::double precision) where id = $1 and state = 'open' returning id",
        {std::string(order_id), std::to_string(granted.until_unix)});
    if (marked.empty()) return false;
    outcome.seat = granted;
    return true;
  });
  if (reject) throw AppError(reject_msg.empty() ? "不能结账" : reject_msg);
  if (!ok) throw AppError("没有写入");
  return outcome;
}

}  // namespace langao
