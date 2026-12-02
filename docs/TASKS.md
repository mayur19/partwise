# Partwise tasks

Everything still to build, grouped into milestones. Sizes are rough relative effort:
**S** small, **M** medium, **L** large, **XL** very large. Task ids appear in the code wherever a stub
throws `NotImplemented`, so `grep -rn PW-301` takes you straight to where the work goes.

A task is done only when its "done when" line is true and the bars in SPEC §11 that it touches
still hold. The reference resolver is never changed to make the engine pass.

| milestone | tasks |
|---|---|
| M01 · Structure store | 12 |
| M02 · Indexes | 14 |
| M03 · Fast resolver | 16 |
| M04 · Semantics hardening | 10 |
| M05 · Supersession and alternates | 8 |
| M06 · Snapshots | 12 |
| M07 · Updates and durability | 12 |
| M08 · Concurrency harness | 10 |
| M09 · Performance at full scale | 14 |
| M10 · Where-used and analysis | 10 |
| M11 · Server | 10 |
| M12 · Browser UI | 12 |
| M13 · Generator and data | 10 |
| M14 · Tooling | 8 |
| **total** | **158** |

By size: 13 S, 96 M, 40 L, 9 XL.

## M01 · Structure store

An on-disk layout the engine can query without loading 2.3 GB of raw lines into ordinary heap structures.

### PW-101 · L · Line store sorted by parent

Build a segment file holding every line sorted by (parent, find, from, id) in fixed-size pages, written from a `.pwc` file.

**Done when:** a full-scale catalogue converts in one pass, every line is present exactly once (count and checksum compared to the source file), and lines of one parent are contiguous.

### PW-102 · M · Page format with checksums

Define the page header (magic, format version, page number, record count, checksum) and refuse pages that fail any check.

**Done when:** flipping any single byte in a test segment is reported as `E_CORRUPT` naming the page.

### PW-103 · L · External sort within a memory cap

Sort 51M lines in runs that fit a configurable memory cap (default 4 GiB), then merge with a k-way merge, using up to 4 threads for run generation.

**Done when:** peak resident memory during the sort stays under the cap at full scale and the output equals an in-memory sort at scale 0.05.

### PW-104 · M · Parent adjacency table

Per part, store the offset and count of its lines in the line store (CSR layout) so children of any parent are found with one lookup.

**Done when:** random parent lookups at full scale cost one array access plus one page read, measured in a microbenchmark.

### PW-105 · M · Supersession table

Store supersessions sorted by (old_part, from, serial_from, id) with an index from part to range.

**Done when:** all supersessions of a part are found with one lookup; unit test against a linear scan on scale 0.01.

### PW-106 · M · Memory-mapped reader

Read segments through mmap with sequential and random access hints, falling back to pread when mapping fails.

**Done when:** the same query results come back with mmap disabled by option, and a test forces the fallback.

### PW-107 · M · Compact line encoding

Delta-encode find numbers and dates inside a parent's run and use variable-length integers for quantities and serial bounds.

**Done when:** the full-scale line store is at most 45% of the raw `.pwc` lines section and decoding stays under 2 ns per line in the microbenchmark.

### PW-108 · S · Store manifest

Write a manifest naming every segment file, the source catalogue checksum, generator seed and scale, and the format version.

**Done when:** `pw-inspect` (new) prints the manifest; a missing segment is reported by name.

### PW-109 · M · Stale index detection

On open, compare the catalogue checksum in the manifest with the source file and rebuild when they differ.

**Done when:** editing one byte of the source catalogue triggers a rebuild; an unchanged file does not.

### PW-110 · L · Crash-safe index build

Build into a temporary directory, fsync every file and the directory, then rename into place, so a killed build is never picked up.

**Done when:** killing the build at 20 random points never leaves an index that opens; the next open rebuilds cleanly.

### PW-111 · M · Page cache with a byte budget

Cache decoded pages within `EngineOptions::cache_bytes` using clock eviction, shared safely by reader threads.

**Done when:** resident memory stays within budget plus a fixed overhead while 4 threads run mixed queries for 10 minutes.

### PW-112 · M · Store tests at scale 0.01

Round-trip and corruption tests for every segment type, run in the unit suite.

**Done when:** `pw-tests store` passes and covers each segment type with at least one corruption case.

## M02 · Indexes

Everything the resolver needs to answer step 1 to step 4 of SPEC §4 without scanning the catalogue.

### PW-201 · XL · Engine::open from a catalogue file

Implement `Engine::open`: build (or reuse) the store and every index in this milestone from a `.pwc` file.

**Done when:** `pw-bench --catalog data/full.pwc` gets past open on the reference machine within the S03 budget, and `pw-conform --catalog` runs against the opened engine.

**Builds on:** PW-101–111

### PW-202 · L · Engine::load from memory

Implement `Engine::load` for in-memory catalogues (tests, harness), sharing the build code with open.

**Done when:** `pw-fixtures` and `pw-conform` reach the resolver instead of failing on load.

**Builds on:** PW-201

### PW-203 · L · Per-position version index

For each (parent, find), keep all-serial versions sorted by start so the versions live on a date are found by binary search.

**Done when:** stabbing queries match a linear scan for every position of a scale 0.01 catalogue over 1,000 random dates.

### PW-204 · L · Serial band index

For positions with serial-limited lines, index the bands so the narrowest applicable band for (date, serial) is found without scanning.

**Done when:** matches the reference's step 2 for every position and 10,000 random (date, serial) points at scale 0.01, including width ties.

### PW-205 · M · All-serial winner timeline

Precompute, per position, the piecewise-constant map from date to winning all-serial line (overlaps resolved at build time).

**Done when:** timeline lookups agree with step 2 on every change point and between change points; the total timeline size is reported.

### PW-206 · XL · Date × serial winner partition

Precompute, per position with serial lines, a partition of the (date, serial) plane into rectangles with a single winner, answering a point query in logarithmic time.

**Done when:** agrees with the reference step 2 at every rectangle corner and 100,000 random points at scale 0.05; build time at full scale under 60 s on 4 threads.

**Builds on:** PW-204

### PW-207 · M · Alternate set index

Group lines by (parent, alt_group) with members in (rank, id) order so step 3 is a short walk.

**Done when:** step 3 outputs match the reference for all alternate sets at scale 0.01 on 500 random dates.

### PW-208 · M · Supersession timeline per part

For all-serial queries, precompute per part the date ranges in which each chain end applies.

**Done when:** chain ends agree with the reference's step 4 for every superseded part at 1,000 random dates.

### PW-209 · L · Serial-dependent supersession resolution

Extend the supersession index to answer chains that depend on the serial (serial_from > 0), including cycles that exist only for some serials or dates.

**Done when:** agrees with the reference for 100,000 random (part, date, serial) triples, including the cycle error.

**Builds on:** PW-208

### PW-210 · M · Where-used index

Reverse index from child part to the lines that use it, needed by where-used (PW-1001) and cache invalidation (PW-608).

**Done when:** for 1,000 random parts the index returns exactly the lines a scan finds.

### PW-211 · M · Index statistics

Count positions, versions, serial bands, alternate sets and supersessions per index and expose them in `/api/info`.

**Done when:** numbers agree with `pw-gen` output for the same catalogue.

### PW-212 · L · Parallel index build

Build independent indexes on up to 4 threads with byte-identical output to the single-threaded build.

**Done when:** a diff of index files from 1- and 4-thread builds is empty; the 4-thread build is at least 2.5x faster at scale 0.1.

### PW-213 · M · Index format versions

Store a format version in every index file; refuse unknown versions and rebuild on known-old ones.

**Done when:** a test writes an old-version index and sees it rebuilt.

### PW-214 · M · Index memory accounting

Track bytes held by every index structure so S02 can be explained, not just measured.

**Done when:** `/api/info` reports a per-index byte breakdown that sums to within 5% of resident memory after open.

## M03 · Fast resolver

The core of the project: exact answers in under 500 ms at full scale.

### PW-301 · XL · Engine::resolve

Indexed resolution following SPEC §4 exactly: winners from M02, alternates, supersession and depth-first expansion.

**Done when:** `pw-conform` reports 2,000/2,000 at scales 0.001, 0.01 and 0.1 for seeds 1–3, and `pw-fixtures` reports every engine query passing.

**Builds on:** PW-202–209

### PW-302 · L · Iterative expansion

Replace recursion with an explicit stack and build paths incrementally without reallocating per row.

**Done when:** a 15-level, 100,000-row structure resolves without recursion; allocation count per row is reported by a counting allocator and is below 1.

### PW-303 · M · Constant-time cycle check

Detect a part reappearing on the current path in O(1) per row (epoch marks instead of a vector search).

**Done when:** `E_CYCLE` fixtures pass and a 64-level synthetic chain costs no more per row than a 3-level one.

### PW-304 · M · Exact extended quantities

Checked 64-bit multiplication with the same overflow behaviour and error as the reference.

**Done when:** the overflow fixture passes and a random test of 10,000 quantity chains matches the reference.

### PW-305 · XL · Subtree result cache

Cache the resolved rows of a (part, date window, serial band) subtree and splice them under any parent with the right extended quantity multiplier and path prefix.

**Done when:** resolving all 250 products on one date at full scale is at least 5x faster with the cache on; results stay byte-identical to cache off on 2,000 random queries.

**Builds on:** PW-306

### PW-306 · L · Validity windows

For a resolved subtree, compute the widest date interval and serial band over which its result cannot change, so cache entries can be reused across nearby queries.

**Done when:** a property test resolves random queries inside each reported window and always gets the same subtree.

### PW-307 · M · Row arena and direct canonical output

Write rows into an arena and produce the canonical text without building per-row strings.

**Done when:** resolver allocations drop by at least 90% on the Q01 query set; output is byte-identical.

### PW-308 · M · Early too-large detection

Use precomputed subtree sizes to fail with `E_TOO_LARGE` before doing the work, while keeping the reference's error priority.

**Done when:** a synthetic exponential catalogue fails in under 10 ms with the same error as the reference.

### PW-309 · XL · Parallel expansion of large subtrees

Split very large structures across up to 4 threads and stitch the pieces back in exact depth-first order, including the right error when several pieces fail.

**Done when:** the largest full-scale product resolves at least 2.5x faster on 4 threads than on 1, byte-identical, including on catalogues with planted cycles.

### PW-310 · M · Error priority

When a structure contains several problems, the reported error must be the one the reference meets first in depth-first order.

**Done when:** a fixture set with two to four planted errors per structure passes on the engine.

### PW-311 · M · Trivial-query fast path

Components and childless assemblies answer without touching the indexes.

**Done when:** covered by fixtures; median latency of such queries under 10 µs.

### PW-312 · M · Resolver microbenchmarks

Benchmarks for each step (winner lookup, alternates, supersession, expansion) at full scale.

**Done when:** `pw-bench --micro` prints per-step nanoseconds; numbers recorded in docs/PERF.md.

### PW-313 · L · Streaming results

An iterator API that yields rows as they are produced, used by the server for huge results.

**Done when:** a 1,000,000-row synthetic structure streams with peak memory under 64 MiB.

### PW-314 · M · Differential fuzzing on tiny catalogues

Generate random catalogues of at most 30 lines with dense overlaps, ties and loops, and compare engine against reference.

**Done when:** 100,000 random cases run in under 5 minutes with zero mismatches.

### PW-315 · M · Boundary dates and serials

Tests at day 0, the last valid date, `forever`, serial 0 and serial 4294967295.

**Done when:** new fixtures in `tests/fixtures/13_boundaries.pwt` pass on reference and engine.

### PW-316 · S · Incremental result hash

Compute the FNV-1a result hash while rows are produced, without building the canonical text.

**Done when:** hash equals `result_hash` on 2,000 random queries.

## M04 · Semantics hardening

Make sure the contract is airtight before the engine starts relying on it.

### PW-401 · M · Equal-width band ties

Fixtures for serial bands of equal width with the same start date, where only the id decides.

**Done when:** fixtures pass on the reference and are worked out by hand.

### PW-402 · M · Serial 0 and the top serial

Specify and test queries carrying serial 0 and serial 4294967295.

**Done when:** SPEC §3 says what happens and fixtures cover both.

### PW-403 · M · Superseded chosen alternate that is an assembly

When the chosen alternate is superseded into an assembly, expansion continues under the replacement.

**Done when:** fixture worked out by hand passes on both resolvers.

### PW-404 · L · Adversarial generator profile

A generator profile with dense overlaps, many equal-width bands, tie storms and long supersession chains, added to the conformance seeds.

**Done when:** `pw-conform --profile adversarial` runs at scale 0.002; its statistics show at least 5x the overlap rate of the default profile.

### PW-405 · M · Same find number in an alternate set

Document that alternates must use different find numbers (same find collapses in step 2) and test that case explicitly.

**Done when:** SPEC §4 step 3 mentions it and a fixture shows the collapse.

### PW-406 · M · Shared sub-assemblies on different dates

Products sharing sub-assemblies whose content differs by date, aimed at future caches.

**Done when:** 10 fixtures pass on both resolvers.

### PW-407 · L · Conformance matrix

Run conformance over 20 seeds and scales 0.0005, 0.002 and 0.01, 2,000 queries each, as one command.

**Done when:** `make conform-matrix` prints a 20 x 3 table; it is part of `make check`.

### PW-408 · M · Too-large fixtures

A tiny catalogue with exponential fan-out that exceeds 5,000,000 rows.

**Done when:** `E_TOO_LARGE` fixture passes on the reference in under 5 s.

### PW-409 · S · Reference runtime notes

Document how slow the reference is at each scale and why it must stay that way.

**Done when:** table in docs/REFERENCE.md with measured numbers.

### PW-410 · M · Property checks on the reference

Invariant checks that catch reference bugs: row count of a serial query never drops a position that has only all-serial lines, extended quantities are products, paths are prefix-closed.

**Done when:** property tests run on 5,000 random queries per CI run.

## M05 · Supersession and alternates

Engine-side features and reports around replacements.

### PW-501 · L · Serial-dependent supersession in the engine

Wire PW-209 into the resolver.

**Done when:** all supersession fixtures pass on the engine and a supersession-heavy conformance run is 2,000/2,000.

**Builds on:** PW-209, PW-301

### PW-502 · M · Supersession cycle parity

The engine reports `E_SUPERSESSION_CYCLE` in exactly the situations the reference does.

**Done when:** fixtures and 10,000 fuzzed chains agree.

### PW-503 · M · Supersession explanations

An API that lists which supersession records fired for a row and why the others did not.

**Done when:** `/api/explain?line=..` returns the chain; unit tests on fixture 07.

### PW-504 · L · Alternate usage report

For a product and date range, list which alternates are chosen when, with change dates.

**Done when:** report matches a brute-force day-by-day reference on scale 0.01.

### PW-505 · M · Interchangeability report

List positions where a supersession changes the part used within a date range.

**Done when:** matches a brute-force reference on 200 random products.

### PW-506 · M · Superseded assemblies

Fixtures where assemblies, not just components, are superseded.

**Done when:** fixtures pass on both resolvers.

### PW-507 · L · Generator: superseded assemblies

Generator option to supersede assemblies with acyclic guarantees, included in conformance seeds.

**Done when:** default output unchanged (digest pinned); new option exercised by `pw-conform --profile assemblies`.

### PW-508 · M · Alternates meeting supersessions

Fixtures where alternates and supersessions interact (listed alternate superseded, chosen alternate superseded into another alternate's part).

**Done when:** fixtures pass on both resolvers.

## M06 · Snapshots

Readers must see a single consistent catalogue while writers change it.

### PW-601 · L · Engine::snapshot

Return a cheap handle to the latest committed state.

**Done when:** U02 is met: under 100 µs at the 99th percentile with 4 query threads running.

### PW-602 · XL · Versioned overlay on immutable indexes

Keep the built indexes immutable and layer committed changes on top as versioned deltas, so any snapshot can be read without copying the base.

**Done when:** resolution at any of the last 10,000 snapshots matches the reference replayed to that snapshot.

**Builds on:** PW-601

### PW-603 · L · Version garbage collection

Drop delta versions that no live snapshot can see.

**Done when:** memory returns to baseline within 1 s after the last old snapshot is released in a 1-hour soak test.

### PW-604 · L · Engine::resolve_at

Resolve against a snapshot, combining base indexes and the overlay.

**Done when:** all 16 concurrency scenarios pass with the engine store.

**Builds on:** PW-602

### PW-605 · M · Snapshot leak detection

Debug counters for live snapshots and a warning when one is held past a threshold.

**Done when:** a test that leaks a snapshot triggers the warning.

### PW-606 · XL · Background compaction

Merge the overlay into new base indexes in the background and switch atomically without blocking readers or losing commits.

**Done when:** a scenario with continuous commits and reads across three compactions passes the checker, and no read waits more than 5 ms for the switch.

### PW-607 · M · Cache invalidation on commit

Invalidate subtree cache entries (PW-305) affected by a commit and nothing else.

**Done when:** hit rate stays above 80% under the Q05 commit load while every answer matches the reference.

### PW-608 · L · Ancestor sets for invalidation

Compute which cached subtrees can contain a changed parent, using the where-used index with bounded cost.

**Done when:** invalidating a commit that touches a popular fastener takes under 5 ms at full scale.

### PW-609 · M · All-or-nothing visibility tests

Scenario variants where every commit touches several parents, checking that no read ever sees half of a commit.

**Done when:** new scenarios added to the table and passing on the engine.

### PW-610 · M · Long readers during compaction

A reader holding one snapshot for minutes while compactions run.

**Done when:** scenario passes; the reader's answers never change.

### PW-611 · S · Snapshot documentation

Explain the snapshot model and its costs in docs/SNAPSHOTS.md.

**Done when:** document exists and matches the code.

### PW-612 · M · Read your own writes

After `commit` returns sequence n, a snapshot taken by the same thread sees at least n.

**Done when:** test with 4 writer threads checks it 10,000 times.

## M07 · Updates and durability

Commits that survive crashes and keep their order.

### PW-701 · L · Engine::commit

Validate and apply a commit atomically with dense sequence numbers and ids, exactly as `apply_commit` does.

**Done when:** error cases match `apply_commit` one for one; harness scenarios C01–C08 pass.

### PW-702 · L · Change log

Append each commit to a checksummed log with group fsync before acknowledging.

**Done when:** a commit acknowledged to the caller is never lost in the crash tests of PW-704.

### PW-703 · L · Recovery from the change log

Replay the log on open after a crash, stopping cleanly at a torn tail.

**Done when:** the state after recovery equals the reference replay of every acknowledged commit.

### PW-704 · L · Crash tests at every write point

Name every write point in the store and log, kill the process at each, reopen and compare.

**Done when:** a `pw-crash` runner reports all write points passing on a scale 0.002 catalogue.

### PW-705 · M · Concurrent writers

Many writer threads with short critical sections and correct ordering.

**Done when:** U01 is met: 5-op commits under 50 ms at the 99th percentile with 32 writers.

### PW-706 · L · Group commit throughput

Batch commits into shared fsyncs while keeping per-commit atomicity.

**Done when:** U03 is met: at least 200 commits/s sustained with 4 query threads running.

### PW-707 · M · Validation parity

Every `E_COMMIT` condition in `apply_commit` is enforced identically by the engine.

**Done when:** a table-driven test of invalid commits passes on both.

### PW-708 · M · Fold the log into new indexes

After a rebuild, drop log records already reflected in the base.

**Done when:** log size returns to near zero after compaction; recovery still correct.

### PW-709 · M · Commit import tool

Apply commits from a text file to an engine directory.

**Done when:** `pw-apply` imports 100,000 generated commits and the result matches the reference.

### PW-710 · S · Commit text format

Document the text format used by `pw-apply` and the server.

**Done when:** docs/COMMITS.md with examples that `pw-apply` accepts.

### PW-711 · M · Bulk changes

Commits with tens of thousands of operations, with progress and memory bounds.

**Done when:** a 50,000-op commit applies atomically with resident memory growth under 256 MiB.

### PW-712 · L · Checkpoints

Persist the overlay periodically so recovery time is bounded regardless of log length.

**Done when:** recovery after 1,000,000 commits takes under 10 s.

## M08 · Concurrency harness

The harness works today against the locked reference store. These tasks make it stricter.

### PW-801 · M · Latency recording

Record per-read latency in the harness so Q05 can be measured under commit load.

**Done when:** reports include percentiles per scenario.

### PW-802 · M · Rate-controlled writers

Writers that commit at a target rate (for example 200 commits/s) instead of as fast as possible.

**Done when:** the achieved rate is within 5% of the target over 60 s.

### PW-803 · L · Real-time order check

A read must report a snapshot at least as new as every commit acknowledged before the read started, and no newer than the commits acknowledged by the time it finished.

**Done when:** checker enforces it; a deliberately lagging store fails.

### PW-804 · M · Timestamps in run logs

Record start and end times of every commit and read with a monotonic clock.

**Done when:** logs include them and PW-803 uses them.

### PW-805 · M · Concurrency report file

Write `reports/concurrency.json` with per-scenario results.

**Done when:** file produced by `pw-concurrent`.

### PW-806 · L · Sampled checking on bigger catalogues

Scenarios at scale 0.01 that check a deterministic 10% sample of reads to keep runtime bounded.

**Done when:** four new scenarios run in under 10 minutes with the locked-reference store.

### PW-807 · M · Interleaving stress

Debug build hooks that inject yields at internal points to shake out races.

**Done when:** stress mode runs all scenarios 20 times without a mismatch.

### PW-808 · M · Order-dependent commits

Generate commits that edit lines added by earlier commits, with clear rules for what happens when they land in another order.

**Done when:** scenarios with dependent commits pass the checker on the locked-reference store.

### PW-809 · M · Thread sanitizer target

A build with ThreadSanitizer and a clean run of the whole harness.

**Done when:** `make tsan` exits clean.

### PW-810 · S · Scenario table in the docs

List every scenario with its parameters in README and SPEC.

**Done when:** tables match `scenarios()`.

## M09 · Performance at full scale

Meet every budget in `bench/budgets.json` on the 4-core machine.

### PW-901 · L · Profile at full scale

Profile the engine on Q01–Q04 at full scale and write down where the time goes.

**Done when:** docs/PERF.md with profiles and the three biggest costs.

### PW-902 · L · Date-only latency

Meet Q01 (median 150 ms) and Q02 (99th percentile 500 ms).

**Done when:** pw-bench shows both MET on the full-scale catalogue.

### PW-903 · L · Serial query latency

Meet Q03 (99th percentile 500 ms).

**Done when:** pw-bench shows MET.

### PW-904 · L · Four-thread throughput

Meet Q04 and Q06 on 4 threads.

**Done when:** pw-bench shows both MET.

### PW-905 · M · Measuring loops in pw-bench

Implement the measurement for every budget: percentiles, throughput, resident memory, open and build time, commit and snapshot latency.

**Done when:** each budget prints a measured value instead of BLOCKED once the engine pieces exist.

### PW-906 · M · Answer checks during benchmarks

Every benchmark run verifies a sample of answers against the reference (about 3 s per query at full scale) and fails the run on any mismatch.

**Done when:** a deliberately wrong engine build fails the benchmark.

### PW-907 · L · Latency under commit load

Meet Q05 with 200 commits/s landing.

**Done when:** pw-bench shows MET.

### PW-908 · M · Fast open

Meet S01 (open to first answer in 20 s) with lazy loading.

**Done when:** pw-bench shows MET.

### PW-909 · M · Memory ceiling

Meet S02 (12 GiB resident after open).

**Done when:** pw-bench shows MET.

### PW-910 · L · Index build time

Meet S03 (240 s to build all indexes on 4 threads).

**Done when:** pw-bench shows MET.

### PW-911 · M · Benchmark history

Append each pw-bench run to `reports/bench-history.jsonl` and flag regressions over 10%.

**Done when:** two runs produce a comparison table.

### PW-912 · M · Thread placement options

Options to pin worker threads and set thread counts, with notes on the effect.

**Done when:** documented in docs/PERF.md with numbers.

### PW-913 · M · Cold-cache procedure

A documented, scripted way to measure with a cold page cache on Linux.

**Done when:** script in bench/ and numbers in docs/PERF.md.

### PW-914 · S · Generated budget table

Generate the README budget table from the latest report.

**Done when:** `make readme-budgets` updates the table.

## M10 · Where-used and analysis

The questions engineers ask after "what is in it".

### PW-1001 · XL · Where-used

For a part, date and optional serial, list every path from every product down to that part, with extended quantities, under the same effectivity rules. Write the exact semantics into SPEC first.

**Done when:** SPEC section, reference implementation, fixtures, indexed version, and `/api/where-used` answering in under 500 ms for the 100 most-used fasteners at full scale (new budget W01).

**Builds on:** PW-210

### PW-1002 · M · Where-used reference

The slow reference for where-used, by resolving every product.

**Done when:** fixtures pass; used by the where-used conformance runner.

### PW-1003 · L · Indexed where-used

Reverse expansion over the where-used index with effectivity.

**Done when:** 2,000 random where-used queries match the reference at scale 0.01.

### PW-1004 · L · Structure diff

Rows added, removed and changed between two dates or two serials, with exact rules for what counts as changed.

**Done when:** SPEC section, reference, fixtures and engine version agree.

### PW-1005 · M · Diff API

`/api/diff` returning the diff as JSON.

**Done when:** API test covers all change kinds.

### PW-1006 · L · Change points

List the dates on which a product's resolved structure changes, exactly.

**Done when:** matches a brute-force day-by-day reference on 50 products at scale 0.005.

### PW-1007 · M · Flattened quantities

Total quantity of each part in a structure, summed exactly.

**Done when:** reference, fixtures and engine version agree.

### PW-1008 · M · Serial impact

For a product and date, the serial bands that resolve differently.

**Done when:** matches a brute-force reference that resolves each band boundary.

### PW-1009 · L · Fast change points

Change points at full scale in under 2 s per product.

**Done when:** pw-bench extra entry shows it.

### PW-1010 · M · Conformance for analysis queries

Extend pw-conform to where-used, diff and flattened quantities.

**Done when:** each reports pass counts.

## M11 · Server

The local HTTP server behind the browser UI.

### PW-1101 · M · Serve from the engine

Answer from the engine, keeping the reference behind a flag for debugging.

**Done when:** `/api/info` reports `engine`; the UI works against the full-scale catalogue.

### PW-1102 · L · Concurrent server

Worker pool, keep-alive and bounded request queue.

**Done when:** 50 concurrent clients get correct answers with no dropped connections.

### PW-1103 · M · Streamed JSON

Stream large results with chunked encoding.

**Done when:** a 100,000-row result streams with flat server memory.

### PW-1104 · M · Part number search

Prefix search on part numbers backed by an index.

**Done when:** results within 20 ms at full scale.

### PW-1105 · M · Commit endpoint

`POST /api/commit` with validation errors reported per op.

**Done when:** API tests cover each error.

### PW-1106 · M · Pinned snapshots

Pin a snapshot for a client with a time limit, so pages of one result come from the same state.

**Done when:** test pages through a result while commits land and sees no change.

### PW-1107 · M · Result paging

Fetch row ranges of a result against a pinned snapshot.

**Done when:** pages concatenate to the full result.

### PW-1108 · M · Request log

Log method, path, status and time per request.

**Done when:** log lines visible in tests.

### PW-1109 · M · API tests

HTTP-level tests for every endpoint.

**Done when:** `pw-tests api` passes.

### PW-1110 · S · API reference

docs/API.md listing endpoints, parameters and errors.

**Done when:** matches the server.

## M12 · Browser UI

The structure browser in `ui/`.

### PW-1201 · M · Virtual scrolling

Render only visible rows so 100,000-row structures stay smooth.

**Done when:** scrolling a 100,000-row result keeps frames under 16 ms in Chrome.

### PW-1202 · M · Part search box

Typeahead backed by PW-1104.

**Done when:** Playwright test finds a part by prefix.

### PW-1203 · M · Effectivity details

Show date range, serial band and supersession chain per row.

**Done when:** tooltips match the API.

### PW-1204 · M · Date scrubbing

A slider that re-resolves as you drag, marking change points.

**Done when:** no request storm: at most one request in flight.

### PW-1205 · L · Diff view

Side-by-side comparison of two dates or serials.

**Done when:** Playwright test checks added, removed and changed rows.

### PW-1206 · M · Where-used panel

Show where a selected part is used.

**Done when:** Playwright test.

### PW-1207 · M · Flattened quantities tab

Sortable flattened view with CSV export.

**Done when:** export matches the API.

### PW-1208 · M · Commit editor

Forms for the four commit operations.

**Done when:** a Playwright test commits a change and sees it in the structure.

### PW-1209 · M · Keyboard navigation

Arrow keys move, left and right collapse and expand.

**Done when:** Playwright test.

### PW-1210 · M · Playwright smoke suite

Load, resolve, collapse, diff.

**Done when:** `npm test` in ui/ passes headless.

### PW-1211 · S · Loading and error states

Clear states for slow and failed requests.

**Done when:** visible in the smoke suite.

### PW-1212 · M · Accessibility

Tree-grid roles, focus order, labels.

**Done when:** axe-style checks in Playwright pass.

## M13 · Generator and data

Data for every bar, at every scale.

### PW-1301 · M · Multi-threaded generator

Generate assemblies in parallel with byte-identical output.

**Done when:** digest equal to the single-threaded run at scale 0.1.

### PW-1302 · M · Benchmark commit stream

A full-scale commit stream for Q05 and U03 (200 commits/s for 10 minutes).

**Done when:** `pw-gen --commits` writes it deterministically.

### PW-1303 · M · Adversarial profile parameters

Document the parameters of the PW-404 profile.

**Done when:** SPEC §10 has a second table.

### PW-1304 · XL · Product families with options

Variants and options that create many serial bands per product, closer to real configure-to-order catalogues.

**Done when:** new profile at full scale keeps the 51M-line total within 10% and at least doubles serial bands per product.

### PW-1305 · M · Golden query sets

Store expected hashes for fixed query sets at dev scales for fast regression checks.

**Done when:** `pw-conform --golden` runs in under 10 s.

### PW-1306 · M · Generator statistics check

Compare generated statistics with the SPEC §10 table.

**Done when:** `pw-gen --check` fails when a quantity is off by more than 5%.

### PW-1307 · S · Pinned full-scale digest

Pin the digest of the scale 1 seed 1 catalogue in docs.

**Done when:** `make data-full` verifies it.

### PW-1308 · M · Subtree export

Export one product's subtree as a `.pwt` file for debugging.

**Done when:** exported file loads and gives the same result.

### PW-1309 · M · Scale ladder

Timing table for scales 0.001, 0.01, 0.1 and 1.

**Done when:** table in docs/PERF.md.

### PW-1310 · M · Planted errors

Generator option planting structural and supersession cycles at controlled rates.

**Done when:** conformance covers error results.

## M14 · Tooling

Keep the bars running.

### PW-1401 · M · make check

One command: unit tests, fixtures, conformance on three seeds, concurrency on the locked-reference store.

**Done when:** exits non-zero on any failure.

### PW-1402 · M · Sanitizer builds

AddressSanitizer and UndefinedBehaviorSanitizer targets.

**Done when:** `make asan` and `make ubsan` pass.

### PW-1403 · S · clang-tidy

Config and a clean run.

**Done when:** no warnings in src/.

### PW-1404 · M · Install target

Install tools and add man pages.

**Done when:** `cmake --install` produces a usable prefix.

### PW-1405 · S · Contributor guide

How to build, test and add fixtures.

**Done when:** CONTRIBUTING.md.

### PW-1406 · M · Cross-compiler reproducibility

Generator output identical between gcc and clang builds on Linux.

**Done when:** digests match.

### PW-1407 · M · Target machine run

Build and run every bar on the 4-core Linux target and record the numbers.

**Done when:** docs/PERF.md has a dated table.

### PW-1408 · S · Changelog

Start CHANGELOG.md.

**Done when:** exists.
