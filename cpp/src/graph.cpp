#include "langao/graph.hpp"

#include <cctype>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace langao {
namespace {

const std::string kCommon =
    "的一是不了人我在有他这为之大来以个中上们到说时要就出会可也你对生能而子那得于着下自之年过发后作里用道行所然家种事成方多"
    "经么去法学如都同现当没动面起看定天分还进好小部其些主样理心她本前开但因只从想实日者意无力它与长把机十民第公此已工使情"
    "明性知全三又关点正业外将两高间由问很最重并物手应战向头文体政美相见被利什二等产或新己制身果加西月话合回特代内信表化老"
    "给世位次度门任常先海通教儿原东声提立及比员解水名真论处走义各入几口认条平系气题活尔更别打女变四神总何电数安少报才结反"
    "受目太量再感建务做接必场件计管期市直德资命山金指克许统区保至队形社便空决治展马科司五基眼识劳色光";

std::vector<char32_t> utf8_codepoints(std::string_view text); 

bool is_common_char(char32_t cp) {
  static const std::unordered_set<char32_t> commons = [] {
    std::unordered_set<char32_t> set;
    for (char32_t c : utf8_codepoints(kCommon)) set.insert(c);
    return set;
  }();
  return commons.count(cp) != 0;
}

std::vector<char32_t> utf8_codepoints(std::string_view text) {
  std::vector<char32_t> out;
  for (std::size_t i = 0; i < text.size();) {
    const auto c = static_cast<unsigned char>(text[i]);
    char32_t cp = 0;
    std::size_t width = 1;
    if ((c & 0x80) == 0) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) {
      width = 2;
      cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3F);
    } else if ((c & 0xF0) == 0xE0 && i + 2 < text.size()) {
      width = 3;
      cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(text[i + 2]) & 0x3F);
    } else if ((c & 0xF8) == 0xF0 && i + 3 < text.size()) {
      width = 4;
      cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(text[i + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(text[i + 3]) & 0x3F);
    } else {
      ++i;
      continue;
    }
    out.push_back(cp);
    i += width;
  }
  return out;
}

std::string utf8_from(const std::vector<char32_t>& cps) {
  std::string out;
  for (char32_t cp : cps) {
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

bool uncommon_swap(const std::vector<char32_t>& gram, const std::vector<char32_t>& name) {
  if (gram.size() != name.size()) return false;
  int diff = 0;
  for (std::size_t i = 0; i < gram.size(); ++i) {
    if (gram[i] == name[i]) continue;
    ++diff;
    if (diff > 1 || is_common_char(gram[i]) || is_common_char(name[i])) return false;
  }
  return diff == 1;
}

std::string near_name(std::string_view text, const std::vector<char32_t>& name,
                      const std::unordered_set<std::string>& taken) {
  if (name.size() < 2 || name.size() > 4) return {};
  const std::string name_s = utf8_from(name);
  auto consider = [&](const std::vector<char32_t>& run) -> std::string {
    if (run.size() < name.size()) return {};
    for (std::size_t i = 0; i + name.size() <= run.size(); ++i) {
      std::vector<char32_t> gram(run.begin() + static_cast<std::ptrdiff_t>(i),
                                 run.begin() + static_cast<std::ptrdiff_t>(i + name.size()));
      const std::string gram_s = utf8_from(gram);
      if (gram_s == name_s || taken.count(gram_s)) continue;
      if (uncommon_swap(gram, name)) return gram_s;
    }
    return {};
  };
  std::vector<char32_t> run;
  const auto cps = utf8_codepoints(text);
  for (char32_t cp : cps) {
    if (cp >= 0x4E00 && cp <= 0x9FFF) {
      run.push_back(cp);
      continue;
    }
    if (auto hit = consider(run); !hit.empty()) return hit;
    run.clear();
  }
  return consider(run);
}

std::vector<std::string> thread_things(std::string_view ledger) {
  const auto at = ledger.find("未收的线");
  if (at == std::string_view::npos) return {};
  auto slice = ledger.substr(at);
  for (std::string_view stop : {"\n作者知道", "\n人物此刻"}) {
    const auto cut = slice.find(stop);
    if (cut != std::string_view::npos) slice = slice.substr(0, cut);
  }
  std::vector<std::string> things;
  std::string line;
  auto flush = [&] {
    std::size_t b = 0;
    while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) ++b;
    if (b < line.size() && (line[b] == '-' || line[b] == '*')) {
      ++b;
      while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) ++b;
      std::string rest = line.substr(b);
      const auto bar = rest.find("｜");
      std::string thing = bar == std::string::npos ? rest : rest.substr(0, bar);
      while (!thing.empty() && (thing.back() == ' ' || thing.back() == '\t')) thing.pop_back();
      const auto cps = utf8_codepoints(thing);
      if (cps.size() >= 2 && cps.size() <= 12 && thing != "未收的线") things.push_back(thing);
    }
    line.clear();
  };
  for (char c : slice) {
    if (c == '\n') flush();
    else line.push_back(c);
  }
  flush();
  return things;
}

const VersionNode* find_node(const VersionChain& chain, std::string_view id) {
  for (const auto& node : chain.nodes) {
    if (node.id == id) return &node;
  }
  return nullptr;
}

bool walk_reaches(const VersionChain& chain, std::string start, std::string_view target, bool* cyclic) {
  std::unordered_set<std::string> seen;
  std::string cur = std::move(start);
  while (!cur.empty()) {
    if (cur == target) return true;
    if (!seen.insert(cur).second) {
      if (cyclic) *cyclic = true;
      return false;
    }
    const auto* node = find_node(chain, cur);
    if (!node) return false;
    cur = node->parent_id;
  }
  return false;
}

}  // namespace

bool parent_closes_cycle(const std::vector<OutlineLink>& nodes, std::string_view node_id,
                         std::string_view parent_id) {
  if (parent_id.empty()) return false;
  if (parent_id == node_id) return true;
  std::unordered_map<std::string, std::string> parent;
  for (const auto& node : nodes) parent[node.id] = node.parent_id;
  std::unordered_set<std::string> seen;
  std::string cur{parent_id};
  while (!cur.empty()) {
    if (cur == node_id) return true;
    if (!seen.insert(cur).second) return true;
    auto it = parent.find(cur);
    if (it == parent.end()) return false;
    cur = it->second;
  }
  return false;
}

std::vector<std::string> descendant_closure(const std::vector<OutlineLink>& nodes, std::string_view root) {
  std::unordered_map<std::string, std::vector<std::string>> children;
  bool known = false;
  for (const auto& node : nodes) {
    if (node.id == root) known = true;
    if (!node.parent_id.empty()) children[node.parent_id].push_back(node.id);
  }
  if (!known) return {};
  std::vector<std::string> out;
  std::vector<std::string> stack{std::string(root)};
  std::unordered_set<std::string> seen;
  while (!stack.empty()) {
    auto cur = stack.back();
    stack.pop_back();
    if (!seen.insert(cur).second) continue;
    out.push_back(cur);
    for (const auto& child : children[cur]) stack.push_back(child);
  }
  return out;
}

std::optional<VersionChain> commit_version(VersionChain chain, std::string new_id, std::string_view body,
                                           std::string_view fact) {
  if (chain.head_id.empty()) {
    if (!chain.nodes.empty()) return std::nullopt;
    VersionNode node;
    node.id = std::move(new_id);
    node.body = std::string(body);
    node.fact = std::string(fact);
    chain.head_id = node.id;
    chain.nodes.push_back(std::move(node));
    return chain;
  }
  std::unordered_set<std::string> seen;
  std::string cur = chain.head_id;
  while (!cur.empty()) {
    if (!seen.insert(cur).second) return std::nullopt;
    const auto* node = find_node(chain, cur);
    if (!node) return std::nullopt;
    cur = node->parent_id;
  }
  const auto* head = find_node(chain, chain.head_id);
  if (!head) return std::nullopt;
  const std::string kept = head->fact.empty() ? std::string(fact) : head->fact;
  if (head->body == body && head->fact == kept) return chain;
  VersionNode node;
  node.id = std::move(new_id);
  node.parent_id = head->id;
  node.body = std::string(body);
  node.fact = kept;
  chain.head_id = node.id;
  chain.nodes.push_back(std::move(node));
  return chain;
}

std::optional<VersionChain> restore_version(VersionChain chain, std::string new_id, std::string_view target_id) {
  const auto* head = find_node(chain, chain.head_id);
  const auto* target = find_node(chain, target_id);
  if (!head || !target) return std::nullopt;
  bool cyclic = false;
  const bool ancestor = target_id == chain.head_id || walk_reaches(chain, head->parent_id, target_id, &cyclic);
  if (cyclic || !ancestor) return std::nullopt;
  const std::string kept = head->fact.empty() ? target->fact : head->fact;
  VersionNode node;
  node.id = std::move(new_id);
  node.parent_id = head->id;
  node.body = target->body;
  node.fact = kept;
  chain.head_id = node.id;
  chain.nodes.push_back(std::move(node));
  return chain;
}

std::vector<ContinuityHit> continuity_check(const std::vector<std::string>& character_names,
                                            const std::vector<ContinuityChapter>& chapters,
                                            std::string_view ledger, std::string_view proposed_title,
                                            std::string_view proposed_body) {
  std::vector<ContinuityChapter> all = chapters;
  if (!proposed_title.empty() || !proposed_body.empty()) {
    all.push_back(ContinuityChapter{std::string(proposed_title), std::string(proposed_body)});
  }
  std::vector<ContinuityHit> hits;
  std::unordered_set<std::string> taken;
  std::vector<std::vector<char32_t>> names;
  for (const auto& name : character_names) {
    auto cps = utf8_codepoints(name);
    if (cps.size() < 2 || cps.size() > 4) continue;
    names.push_back(cps);
    taken.insert(utf8_from(cps));
  }
  for (const auto& name : names) {
    const std::string name_s = utf8_from(name);
    for (const auto& chapter : all) {
      const std::string blob = chapter.title + chapter.body;
      if (auto hit = near_name(blob, name, taken); !hit.empty()) {
        hits.push_back({"drifted_name", "正文里写过「" + hit + "」，人物是" + name_s + "。"});
        break;
      }
    }
  }
  const auto things = thread_things(ledger);
  std::string best;
  int gap = 2;
  for (const auto& thing : things) {
    int last = -1;
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
      if ((all[static_cast<std::size_t>(i)].title + "\n" + all[static_cast<std::size_t>(i)].body).find(thing) !=
          std::string::npos) {
        last = i;
      }
    }
    if (last < 0) continue;
    const int after = static_cast<int>(all.size()) - 1 - last;
    if (after > gap) {
      gap = after;
      const auto title = all[static_cast<std::size_t>(last)].title.empty() ? "前面" : all[static_cast<std::size_t>(last)].title;
      best = thing + "从《" + title + "》后再没出现。";
    }
  }
  if (!best.empty()) hits.push_back({"stale_thread", best});
  return hits;
}

AgentMachine agent_step(AgentMachine machine, AgentSignal signal, bool talk, bool mutating_tool) {
  if (machine.state == AgentState::Done || machine.state == AgentState::Failed) return machine;
  if (signal == AgentSignal::Fail || signal == AgentSignal::CommitErr) {
    machine.state = AgentState::Failed;
    return machine;
  }
  switch (machine.state) {
    case AgentState::Idle:
      if (signal == AgentSignal::Pack) machine.state = AgentState::Packed;
      else machine.state = AgentState::Failed;
      break;
    case AgentState::Packed:
      if (signal == AgentSignal::OpenStream) machine.state = AgentState::Streaming;
      else machine.state = AgentState::Failed;
      break;
    case AgentState::Streaming:
      if (signal == AgentSignal::Token) {
        break;
      }
      if (signal == AgentSignal::NeedTool) {
        if (talk && mutating_tool) break;
        if (machine.rounds >= 3) machine.state = AgentState::Failed;
        else {
          machine.rounds += 1;
          machine.state = AgentState::ToolGate;
        }
        break;
      }
      if (signal == AgentSignal::Stop) machine.state = AgentState::Committing;
      else machine.state = AgentState::Failed;
      break;
    case AgentState::ToolGate:
      if (signal == AgentSignal::ToolDone) machine.state = AgentState::Streaming;
      else machine.state = AgentState::Failed;
      break;
    case AgentState::Committing:
      if (signal == AgentSignal::CommitOk) machine.state = AgentState::Done;
      else machine.state = AgentState::Failed;
      break;
    case AgentState::Done:
    case AgentState::Failed:
      break;
  }
  return machine;
}

std::string_view agent_state_name(AgentState state) {
  switch (state) {
    case AgentState::Idle:
      return "Idle";
    case AgentState::Packed:
      return "Packed";
    case AgentState::Streaming:
      return "Streaming";
    case AgentState::ToolGate:
      return "ToolGate";
    case AgentState::Committing:
      return "Committing";
    case AgentState::Done:
      return "Done";
    case AgentState::Failed:
      return "Failed";
  }
  return "Failed";
}

std::optional<std::string> include_cycle(const std::vector<IncludeEdge>& edges) {
  std::unordered_map<std::string, std::vector<std::string>> adj;
  for (const auto& edge : edges) adj[edge.from].push_back(edge.to);
  enum class Color { White, Gray, Black };
  std::unordered_map<std::string, Color> color;
  std::optional<std::string> hit;
  auto dfs = [&](auto&& self, const std::string& node) -> bool {
    color[node] = Color::Gray;
    for (const auto& next : adj[node]) {
      if (color[next] == Color::Gray) {
        hit = next;
        return true;
      }
      if (color[next] == Color::White && self(self, next)) return true;
    }
    color[node] = Color::Black;
    return false;
  };
  for (const auto& edge : edges) {
    if (color[edge.from] == Color::White && dfs(dfs, edge.from)) return hit;
    if (color[edge.to] == Color::White && dfs(dfs, edge.to)) return hit;
  }
  return std::nullopt;
}

std::vector<std::string> include_topo(const std::vector<std::string>& nodes, const std::vector<IncludeEdge>& edges) {
  std::unordered_map<std::string, int> indeg;
  std::unordered_map<std::string, std::vector<std::string>> adj;
  for (const auto& node : nodes) indeg[node] = 0;
  for (const auto& edge : edges) {
    if (!indeg.count(edge.from) || !indeg.count(edge.to)) return {};
    adj[edge.from].push_back(edge.to);
    indeg[edge.to] += 1;
  }
  std::queue<std::string> q;
  for (const auto& node : nodes) {
    if (indeg[node] == 0) q.push(node);
  }
  std::vector<std::string> order;
  while (!q.empty()) {
    auto cur = q.front();
    q.pop();
    order.push_back(cur);
    for (const auto& next : adj[cur]) {
      if (--indeg[next] == 0) q.push(next);
    }
  }
  if (order.size() != nodes.size()) return {};
  return order;
}

BuildMachine build_step(BuildMachine machine, BuildSignal signal, int unit_count) {
  if (machine.state == BuildState::Failed || machine.state == BuildState::Tested) return machine;
  if (signal == BuildSignal::Fail) {
    machine.state = BuildState::Failed;
    return machine;
  }
  switch (machine.state) {
    case BuildState::Clean:
      if (signal == BuildSignal::Configure && unit_count >= 0) {
        machine.state = BuildState::Configured;
        machine.units = unit_count;
        machine.cursor = 0;
      } else {
        machine.state = BuildState::Failed;
      }
      break;
    case BuildState::Configured:
      if (signal == BuildSignal::StartCompile) machine.state = BuildState::Compiling;
      else machine.state = BuildState::Failed;
      break;
    case BuildState::Compiling:
      if (signal == BuildSignal::UnitDone) {
        if (machine.cursor >= machine.units) machine.state = BuildState::Failed;
        else machine.cursor += 1;
      } else if (signal == BuildSignal::Link) {
        machine.state = machine.cursor == machine.units ? BuildState::Linked : BuildState::Failed;
      } else {
        machine.state = BuildState::Failed;
      }
      break;
    case BuildState::Linked:
      if (signal == BuildSignal::Test) machine.state = BuildState::Tested;
      else machine.state = BuildState::Failed;
      break;
    case BuildState::Tested:
    case BuildState::Failed:
      break;
  }
  return machine;
}

std::string_view build_state_name(BuildState state) {
  switch (state) {
    case BuildState::Clean:
      return "Clean";
    case BuildState::Configured:
      return "Configured";
    case BuildState::Compiling:
      return "Compiling";
    case BuildState::Linked:
      return "Linked";
    case BuildState::Tested:
      return "Tested";
    case BuildState::Failed:
      return "Failed";
  }
  return "Failed";
}

}  // namespace langao
