// pw-fixtures: run the hand-worked cases against the reference resolver and
// the engine.
//
//   pw-fixtures [tests/fixtures]
#include <cstdio>

#include "pw/engine.h"
#include "pw/fixture.h"

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "tests/fixtures";
  size_t total = 0, ref_pass = 0, eng_pass = 0;
  try {
    for (const std::string& path : pw::list_fixtures(dir)) {
      pw::Fixture fx = pw::load_fixture(path);
      pw::ReferenceResolver ref(fx.catalog);
      pw::Engine engine(pw::EngineOptions{});
      std::string load_error;
      try {
        engine.load(fx.catalog);
      } catch (const std::exception& e) {
        load_error = e.what();
      }
      for (const pw::FixtureQuery& fq : fx.queries) {
        ++total;
        std::string got = pw::canonical(ref.resolve(fq.query));
        if (got == fq.expected) {
          ++ref_pass;
        } else {
          std::printf("REFERENCE FAIL %s:%d %s\n--- expected\n%s--- got\n%s", fx.name.c_str(), fq.line_no,
                      pw::describe(fq.query).c_str(), fq.expected.c_str(), got.c_str());
        }
        if (load_error.empty()) {
          try {
            if (pw::canonical(engine.resolve(fq.query)) == fq.expected) ++eng_pass;
          } catch (const std::exception&) {
          }
        }
      }
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pw-fixtures: %s\n", e.what());
    return 1;
  }
  std::printf("reference: %zu/%zu hand-worked queries\n", ref_pass, total);
  std::printf("engine:    %zu/%zu hand-worked queries\n", eng_pass, total);
  return ref_pass == total ? 0 : 1;
}
