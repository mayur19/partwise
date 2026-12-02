#include "pw/engine.h"

#include <utility>

namespace pw {

Engine::Engine(EngineOptions opts) : opts_(std::move(opts)) {}
Engine::~Engine() = default;

void Engine::open(const std::string&) {
  throw NotImplemented("PW-201", "building structure indexes from a catalogue file");
}

void Engine::load(const Catalog&) {
  throw NotImplemented("PW-202", "building structure indexes from an in-memory catalogue");
}

Result Engine::resolve(const Query&) {
  throw NotImplemented("PW-301", "indexed structure resolution");
}

Snapshot Engine::snapshot() {
  throw NotImplemented("PW-601", "snapshot read views");
}

Result Engine::resolve_at(const Query&, const Snapshot&) {
  throw NotImplemented("PW-604", "resolution against a snapshot");
}

uint64_t Engine::commit(const Commit&) {
  throw NotImplemented("PW-701", "atomic catalogue commits");
}

}  // namespace pw
