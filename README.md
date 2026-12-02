# Partwise

Partwise answers one question, and it has to get it exactly right: *what goes
into this product, on this date, for this serial number?*

A real catalogue doesn't hold one clean tree per product. The same position
under an assembly has a stack of versions with overlapping dates. Some
versions apply only to a band of serial numbers. Some positions offer
alternates. Old parts get superseded by new ones from a given date, sometimes
only from a given serial onwards. Ask for the structure of a truck as built on
3 March 2027 for serial 481,220 and every one of those rules has to land the
same way every time, across 15 levels and tens of thousands of rows.

Partwise is a bill-of-materials resolver built for that. The target is a
catalogue of **5 million parts and about 51 million structure lines, 15 levels
deep, with serial effectivity across a million serials**. Any structure has to
come back in **under 500 ms**, match a slow, obviously correct reference
resolver row for row, and keep doing both while the catalogue is being edited
underneath it.

It is early. The groundwork is in: the rules, the reference resolver,
hand-worked test cases, a generator for the full-size catalogue, and the
harnesses that will judge the engine. The engine itself is still to be
written.

## Stack

| | |
|---|---|
| Engine and tools | C++20, CMake 3.20+, standard library only (no third-party code) |
| Storage | own catalogue file format today; own page store and indexes planned (see TASKS M01–M02) |
| Tests | small built-in test runner, CTest, hand-written fixture files |
| UI | TypeScript compiled with `tsc` (the only dev dependency), plain DOM, no framework |
| Server | small single-threaded HTTP server on POSIX sockets, bound to 127.0.0.1 |
| Target machine | Linux, 4 cores, 16 GB RAM, offline |

## Where things stand

| Area | Done | Pending |
|---|---|---|
| Rules (`docs/SPEC.md`) | Exact semantics for effectivity, serial bands, overlaps, alternates, supersession, expansion, errors and output format | Where-used, diff and change-point semantics (M10) |
| Reference resolver | Complete and readable: full scan per query, then the five steps from SPEC §4 | Nothing. It stays slow on purpose |
| Hand-worked cases | 12 fixture files, 54 queries, all worked out by hand; reference passes 54/54 | More edge cases (M04) |
| Generator | Seeded, byte-reproducible, full scale in about 6 s (5M parts, 51.2M lines, 6.6M serial-band lines, 0.9M alternates, 119k supersessions) | Adversarial and option-heavy profiles, commit streams (M13) |
| Catalogue file | Streamed writer and checked reader with per-section checksums | Engine-side page store (M01) |
| Engine | Interface only; every method throws "not implemented" with its task id | Indexes, fast resolver, snapshots, commits, durability (M01–M07) |
| Random-query runner (`pw-conform`) | Done; compares canonical output byte for byte | Engine to compare against |
| Concurrency harness (`pw-concurrent`) | 16 scenarios, run log, checker that replays commits and re-resolves every read; proven on a locked reference store (16/16) and against deliberately broken stores | Engine snapshots and commits (M06–M07); stricter real-time checks (M08) |
| Budgets (`pw-bench`) | 12 written budgets for the full-scale catalogue on 4 cores; harness reports MET, MISSED, NOT ELIGIBLE or BLOCKED | Measuring loops (PW-905) and an engine fast enough to meet them (M09) |
| Server and UI | Local server (reference-backed) and a collapsible structure browser | Engine backing, streaming, search, diff, where-used, commit editor (M11–M12) |

Current numbers:

| Bar | Today |
|---|---|
| Hand-worked queries, reference | 54 / 54 |
| Hand-worked queries, engine | 0 / 54 |
| Random queries, engine vs reference (2,000 at scale 0.001) | 0 / 2,000 |
| Concurrency scenarios, engine | 0 / 16 |
| Concurrency scenarios, locked reference store (harness check) | 16 / 16 |
| Budgets met at full scale | 0 / 12 |

For a sense of the gap: the reference resolver takes about **2.8 s per query**
at full scale on a laptop, and 3 ms at scale 0.001. The budget is 500 ms at the
99th percentile on 4 cores, with exactly the same answers.

There are 158 tasks in [`docs/TASKS.md`](docs/TASKS.md) (13 S, 96 M, 40 L,
9 XL).

## Building

```sh
make build          # cmake + compile into build/
make test           # unit tests and hand-worked fixtures
```

## The bars

All four are runnable today, and all four print a score:

```sh
build/pw-fixtures tests/fixtures              # hand-worked cases
build/pw-conform --scale 0.001 --queries 2000 # random queries, engine vs reference
build/pw-concurrent                           # 16 commit-while-reading scenarios
make data-full && build/pw-bench --catalog data/full.pwc   # budgets
```

`pw-concurrent --store locked-reference` runs the same scenarios against a
store that is correct by construction (one big lock around the reference). It
exists to show that the harness and checker are sound. Only the engine store
counts.

Budget rule: a number only counts when it is measured on the full-scale
catalogue (scale 1, seed 1) on a 4-core machine, and every answer in the run
matches the reference. Anything smaller is reported as NOT ELIGIBLE.

## Generating data

```sh
build/pw-gen --scale 0.01 --out data/dev.pwc        # 50k parts, ~0.5M lines
build/pw-gen --scale 1 --out data/full.pwc          # 5M parts, ~51M lines, 2.3 GB
build/pw-gen --scale 1 --layout --out data/full.pwc # also print parts per level
```

Same seed and scale, same bytes, on any machine.

## Trying the browser

```sh
make ui                                   # compile ui/src to ui/dist
build/pw-serve --scale 0.001 --web ui     # http://127.0.0.1:8080/
```

Pick a root part (0 is a product), a date and optionally a serial. The server
answers with the reference resolver for now, so keep catalogues small.

## Layout

```
include/pw/   public headers (catalogue, resolver, engine, generator, harness)
src/          library code; reference.cpp is the oracle
tools/        pw-gen, pw-conform, pw-fixtures, pw-concurrent, pw-bench, pw-serve
tests/        unit tests and tests/fixtures/*.pwt hand-worked cases
bench/        budgets.json
ui/           TypeScript structure browser
docs/         SPEC.md (the contract), TASKS.md (the work)
```

## Licence

MIT. See [LICENSE](LICENSE).
