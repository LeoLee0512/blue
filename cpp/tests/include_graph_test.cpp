#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "langao/graph.hpp"

namespace {

std::string read_all(const std::filesystem::path& path) {
  std::ifstream in(path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

int main() {
  using namespace langao;
  const std::filesystem::path root{LANGAO_ROOT};
  std::vector<std::string> nodes;
  std::vector<IncludeEdge> edges;
  auto consider = [&](const std::filesystem::path& file) {
    const auto name = file.filename().string();
    nodes.push_back(name);
    const auto text = read_all(file);
    const std::string needle = "#include \"langao/";
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
      pos += needle.size();
      const auto end = text.find('"', pos);
      if (end == std::string::npos) break;
      edges.push_back({name, text.substr(pos, end - pos)});
      pos = end;
    }
  };
  for (const auto& entry : std::filesystem::directory_iterator(root / "src")) {
    if (entry.path().extension() == ".cpp") consider(entry.path());
  }
  for (const auto& entry : std::filesystem::directory_iterator(root / "include" / "langao")) {
    if (entry.path().extension() == ".hpp") consider(entry.path());
  }
  if (auto cycle = include_cycle(edges)) {
    std::cerr << "include cycle at " << *cycle << '\n';
    return EXIT_FAILURE;
  }
  if (include_topo(nodes, edges).empty()) {
    std::cerr << "include graph is not a DAG over the scanned files\n";
    return EXIT_FAILURE;
  }
  std::cout << "include_graph ok (" << nodes.size() << " files, " << edges.size() << " edges)\n";
  return EXIT_SUCCESS;
}
