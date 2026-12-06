#include <cstdlib>
#include <iostream>
#include <string>

#include "langao/graph.hpp"

int main() {
  using namespace langao;
  int failed = 0;
  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << '\n';
      ++failed;
    }
  };

  std::vector<OutlineLink> tree = {{"v1", ""}, {"c1", "v1"}, {"b1", "c1"}};
  expect(!parent_closes_cycle(tree, "c1", "v1"), "legal parent");
  expect(parent_closes_cycle(tree, "v1", "b1"), "descendant parent cycles");
  expect(parent_closes_cycle(tree, "c1", "c1"), "self parent cycles");
  auto drop = descendant_closure(tree, "c1");
  expect(drop.size() == 2, "closure size");

  VersionChain chain;
  auto first = commit_version(chain, "v1", "甲", "");
  expect(first && first->head_id == "v1", "first version");
  auto second = commit_version(*first, "v2", "乙", "事实一");
  expect(second && second->nodes.size() == 2 && second->nodes.back().fact == "事实一", "fact set");
  auto third = commit_version(*second, "v3", "丙", "别的事实");
  expect(third && third->nodes.back().fact == "事实一", "fact monotone");
  expect(third->nodes[1].body == "乙", "old body persists");
  auto same = commit_version(*third, "v4", "丙", "别的事实");
  expect(same && same->nodes.size() == third->nodes.size(), "identical commit is a no-op");
  auto back = restore_version(*third, "v4", "v1");
  expect(back && back->nodes.size() == 4 && back->nodes.back().body == "甲", "restore appends");
  expect(back->nodes.back().fact == "事实一", "restore keeps frozen fact");
  expect(!restore_version(*third, "vx", "missing"), "unknown target");

  std::vector<ContinuityChapter> chapters = {{"日常", "铜钥匙放在抽屉里。"}, {"裂口", "他出了门。"}, {"深入", "雨下了一夜。"},
                                            {"代价", "屋里没人。"}, {"对决", "灯灭了。"}};
  const char* ledger = "作者知道\n无\n\n未收的线\n- 铜钥匙｜抽屉｜结局\n\n人物此刻\n在门外";
  auto stale = continuity_check({}, chapters, ledger, "", "");
  expect(!stale.empty() && stale[0].kind == "stale_thread", "stale thread");

  auto drift = continuity_check({"林晚"}, {{"日常", "林挽站在门口。"}}, "", "", "");
  expect(!drift.empty() && drift[0].kind == "drifted_name", "near name");
  auto clean = continuity_check({"林晚"}, {{"日常", "林晚站在门口。"}}, "", "", "");
  expect(clean.empty(), "exact name is not drift");

  AgentMachine m;
  m = agent_step(m, AgentSignal::Pack, false, false);
  m = agent_step(m, AgentSignal::OpenStream, false, false);
  m = agent_step(m, AgentSignal::Token, false, false);
  m = agent_step(m, AgentSignal::NeedTool, false, true);
  expect(m.state == AgentState::ToolGate && m.rounds == 1, "first tool");
  m = agent_step(m, AgentSignal::ToolDone, false, false);
  m = agent_step(m, AgentSignal::NeedTool, false, true);
  m = agent_step(m, AgentSignal::ToolDone, false, false);
  m = agent_step(m, AgentSignal::NeedTool, false, true);
  m = agent_step(m, AgentSignal::ToolDone, false, false);
  m = agent_step(m, AgentSignal::NeedTool, false, true);
  expect(m.state == AgentState::Failed, "fourth tool fails");

  AgentMachine talk;
  talk = agent_step(talk, AgentSignal::Pack, true, false);
  talk = agent_step(talk, AgentSignal::OpenStream, true, false);
  talk = agent_step(talk, AgentSignal::NeedTool, true, true);
  expect(talk.state == AgentState::Streaming && talk.rounds == 0, "talk blocks mutating tool");
  talk = agent_step(talk, AgentSignal::Stop, true, false);
  talk = agent_step(talk, AgentSignal::CommitOk, true, false);
  expect(talk.state == AgentState::Done, "commit after stop");

  AgentMachine bad;
  bad = agent_step(bad, AgentSignal::Token, false, false);
  expect(bad.state == AgentState::Failed, "token before pack");

  std::vector<IncludeEdge> dag = {{"store.cpp", "graph.hpp"}, {"graph.hpp", "types.hpp"}};
  expect(!include_cycle(dag), "dag has no cycle");
  auto order = include_topo({"store.cpp", "graph.hpp", "types.hpp"}, dag);
  expect(order.size() == 3, "topo size");
  expect(include_cycle({{"a.hpp", "b.hpp"}, {"b.hpp", "a.hpp"}}).has_value(), "cycle detected");

  std::vector<ContinuityChapter> both_chapters = {{"日常", "林挽把铜钥匙放好。"},
                                                  {"裂口", "他出了门。"},
                                                  {"深入", "雨下了一夜。"},
                                                  {"代价", "屋里没人。"}};
  auto both = continuity_check({"林晚"}, both_chapters, ledger, "", "");
  bool saw_name = false;
  bool saw_stale = false;
  for (const auto& hit : both) {
    if (hit.kind == "drifted_name") saw_name = true;
    if (hit.kind == "stale_thread") saw_stale = true;
  }
  expect(saw_name && saw_stale, "name drift does not hide a stale thread");

  BuildMachine build;
  build = build_step(build, BuildSignal::Configure, 2);
  build = build_step(build, BuildSignal::StartCompile, 0);
  build = build_step(build, BuildSignal::Link, 0);
  expect(build.state == BuildState::Failed, "link before units finishes");
  BuildMachine built;
  built = build_step(built, BuildSignal::Configure, 1);
  built = build_step(built, BuildSignal::StartCompile, 0);
  built = build_step(built, BuildSignal::UnitDone, 0);
  built = build_step(built, BuildSignal::Link, 0);
  built = build_step(built, BuildSignal::Test, 0);
  expect(built.state == BuildState::Tested && built.cursor == 1, "lifecycle reaches tested");

  if (failed) return EXIT_FAILURE;
  std::cout << "graph_test ok\n";
  return EXIT_SUCCESS;
}
