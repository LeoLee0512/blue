#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace langao {

struct OutlineLink {
  std::string id;
  std::string parent_id;  // empty means ⊥
};

/** True when walking parent from `parent_id` reaches `node_id` (a cycle if that parent is assigned). */
bool parent_closes_cycle(const std::vector<OutlineLink>& nodes, std::string_view node_id,
                         std::string_view parent_id);

/** Descendant closure of `root`, including `root`. Empty if `root` is unknown. */
std::vector<std::string> descendant_closure(const std::vector<OutlineLink>& nodes, std::string_view root);

struct VersionNode {
  std::string id;
  std::string parent_id;
  std::string body;
  std::string fact;
};

struct VersionChain {
  std::vector<VersionNode> nodes;  // insertion order; last with no child is not required
  std::string head_id;
};

/** Append a version. Nullopt if head is missing or the parent walk cycles. Unchanged chain if body and fact match. */
std::optional<VersionChain> commit_version(VersionChain chain, std::string new_id, std::string_view body,
                                           std::string_view fact);

/** Append a restore node. Nullopt if target is not an ancestor of head. */
std::optional<VersionChain> restore_version(VersionChain chain, std::string new_id, std::string_view target_id);

struct ContinuityHit {
  std::string kind;  // drifted_name | stale_thread
  std::string detail;
};

struct ContinuityChapter {
  std::string title;
  std::string body;
};

/** Pre-write check. `proposed` is the virtual last chapter; pass empty body to only scan existing text. */
std::vector<ContinuityHit> continuity_check(const std::vector<std::string>& character_names,
                                            const std::vector<ContinuityChapter>& chapters,
                                            std::string_view ledger, std::string_view proposed_title,
                                            std::string_view proposed_body);

enum class AgentState { Idle, Packed, Streaming, ToolGate, Committing, Done, Failed };

enum class AgentSignal { Pack, OpenStream, Token, NeedTool, ToolDone, Stop, CommitOk, CommitErr, Fail };

struct AgentMachine {
  AgentState state{AgentState::Idle};
  int rounds{0};
};

/** One transition. `talk` blocks mutating tools. `mutating_tool` is only read for NeedTool. */
AgentMachine agent_step(AgentMachine machine, AgentSignal signal, bool talk, bool mutating_tool);

std::string_view agent_state_name(AgentState state);

struct IncludeEdge {
  std::string from;
  std::string to;
};

/** Edges are "file includes header". Returns a cycle member if any, else nullopt. */
std::optional<std::string> include_cycle(const std::vector<IncludeEdge>& edges);

/** Kahn order of nodes. Empty if the graph cycles or a node is missing from `nodes` but appears on an edge. */
std::vector<std::string> include_topo(const std::vector<std::string>& nodes, const std::vector<IncludeEdge>& edges);

enum class BuildState { Clean, Configured, Compiling, Linked, Tested, Failed };

enum class BuildSignal { Configure, StartCompile, UnitDone, Link, Test, Fail };

struct BuildMachine {
  BuildState state{BuildState::Clean};
  int units{0};
  int cursor{0};
};

/** Build lifecycle from CPP_THEORY.md §5. `unit_count` is read only for Configure. */
BuildMachine build_step(BuildMachine machine, BuildSignal signal, int unit_count);

std::string_view build_state_name(BuildState state);

}  // namespace langao
