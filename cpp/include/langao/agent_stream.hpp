#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "langao/engine.hpp"
#include "langao/store.hpp"

namespace langao {

/** Run the agent automaton. `emit` receives one SSE frame (`data: …\n\n`). Writes happen only in Committing. */
void stream_agent(Store& store, std::string tool_schema, std::string_view user_id, const AgentInput& input,
                  const std::function<bool(std::string_view)>& emit);

}  // namespace langao
