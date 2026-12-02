# Partwise specification

This document is the contract. The reference resolver (`src/reference.cpp`) is
this text turned into code, and the engine has to agree with it byte for byte.
If the two ever disagree, fix whichever one is wrong. Never relax the
comparison to make them agree.

## 1. Purpose

Given a catalogue of parts and structure lines, return the exact multi-level
structure of any part as it was, is or will be built on a given date,
optionally for one serial number. "Exact" means the same rows in the same
order with the same quantities, whatever the engine does internally.

## 2. Catalogue

### 2.1 Parts

| field | meaning |
|---|---|
| `id` | dense from 0 |
| `kind` | `assembly` (may have lines) or `component` (never has lines) |
| `level` | nominal level, 0 to 14 for assemblies, 15 for components. Informational only: resolution never reads it. |
| `rev` | revision letter index, informational |

The part number shown to users is `P` followed by the id, zero-padded to
seven digits (`P0001234`).

### 2.2 Structure lines

A line says: under `parent`, at position `find`, use `qty` of `child`, between
two dates, for a band of serials.

| field | meaning |
|---|---|
| `id` | dense from 1, in insertion order |
| `parent` | an assembly |
| `child` | any part other than the parent |
| `qty` | integer, at least 1 |
| `find` | find number: the position under the parent, at least 1 |
| `from`, `to` | date range, `from` inclusive, `to` exclusive, `from < to`. `to` may be *forever*. |
| `lo`, `hi` | serial range, both inclusive. `lo = 0, hi = 4294967295` means every serial (an *all-serial* line). |
| `alt_group`, `alt_rank` | alternate set under this parent (0 = none) and preference (lower is preferred) |

Dates are whole days counted from 2000-01-01 (day 0). Valid calendar dates run
from 2000-01-01 to 2199-12-31.

### 2.3 Supersessions

A supersession says: from date `from` (inclusive), and for serials
`>= serial_from` when `serial_from > 0`, wherever `old_part` is used, use
`new_part` instead.

| field | meaning |
|---|---|
| `id` | dense from 1 |
| `old_part`, `new_part` | different parts |
| `from` | first day it applies |
| `serial_from` | 0 = every serial, otherwise the first serial it applies to |

## 3. Queries

A query is `(root, date)` or `(root, date, serial)`.

* The root is returned as given. Supersessions never replace the root.
* A query with no serial asks for the structure that holds for *every* serial
  on that date. Lines and supersessions limited to a band of serials do not
  apply to it.

## 4. Resolution

Resolution is these five steps, in order.

**Step 1: applicable lines.** A line applies to query `(d, s?)` when
`from <= d < to` and either

* the query has serial `s` and `lo <= s <= hi`, or
* the query has no serial and the line is all-serial.

**Step 2: one line per position.** Group the applicable lines by
`(parent, find)`. The winner of each group is the line that

1. has the narrowest serial range (`hi - lo`, smaller wins), then
2. has the latest `from`, then
3. has the highest `id`.

A narrower serial range always wins, so a serial-specific line beats an
all-serial line whatever their dates. Two overlapping date versions of the
same position resolve to the one that started later.

**Step 3: alternates.** Under each parent, the winners are ordered by
`(find, id)`. Winners sharing a non-zero `alt_group` form an alternate set.
The member with the lowest `(alt_rank, id)` is *chosen*. The other members are
*listed*: they appear in the output with flag `A` and are never expanded. An
alternate set needs no particular number of members. If the preferred member
does not apply on the date, the next one is chosen.

**Step 4: supersession.** For every output row, the part actually used is
found by starting at the line's `child` and repeating:

* among supersessions with `old_part` equal to the current part that apply
  (`d >= from`, and `serial_from = 0` or the query has a serial
  `>= serial_from`), pick the one with the latest `from`, then the highest
  `serial_from`, then the highest `id`;
* if there is one, move to its `new_part`. If that part was already visited in
  this chain, fail with `E_SUPERSESSION_CYCLE`.

Stop when no supersession applies.

**Step 5: expansion.** Output starts with the root row. Then, depth first, in
`(find, id)` order, each winner under the current part produces one row. A
chosen or ordinary line is then expanded with the part from step 4 as the new
parent. Expansion fails with:

* `E_CYCLE` if a part would be expanded inside itself (it is already on the
  path from the root);
* `E_QTY_OVERFLOW` if an extended quantity does not fit in 64 unsigned bits;
* `E_TOO_LARGE` if the output would exceed 5,000,000 rows;
* `E_DEPTH` past 64 levels. With the cycle check this cannot happen, but the
  limit is part of the contract.

An error replaces the whole result: no partial rows are returned.

## 5. Output

Each row has:

| column | meaning |
|---|---|
| `level` | 0 for the root, parent level + 1 below |
| `path` | find numbers from the root joined with `.`, `-` for the root |
| `line` | line id, 0 for the root |
| `child` | part named on the line (the root for the root row) |
| `part` | part actually used after step 4 |
| `qty` | line quantity (1 for the root) |
| `ext` | extended quantity: the product of `qty` from the root down to this row |
| `flag` | `R` root, `P` used line, `A` listed alternate |

The canonical form is one row per text line, columns in the order above,
separated by single tabs, each line ending in `\n`, numbers in plain decimal.
An error is the single line `ERROR <code>\n`. Two results are equal when their
canonical forms are byte-identical. The result hash is FNV-1a 64 of the
canonical form.

## 6. Changes

### 6.1 Operations

A commit is a list of operations applied atomically: all or none.

| op | effect |
|---|---|
| `AddLine` | appends a line; its id is the next dense id at apply time |
| `EndLine(target, day)` | sets `to = day` on an existing line; `day` must be after its `from` |
| `SetQty(target, qty)` | sets the quantity, at least 1 |
| `AddSupersession` | appends a supersession; its id is the next dense id |

### 6.2 Sequence numbers

Commits get sequence numbers 1, 2, 3, … in the order they take effect, with
no gaps and no duplicates. New line and supersession ids are assigned in that
same order.

### 6.3 Snapshots

A read sees exactly the commits with sequence number up to some `n` and none
after, and reports `n`. The concurrency checker (`src/harness.cpp`):

1. sorts commits by reported sequence number and checks they are exactly
   1..N;
2. replays them in that order onto the base catalogue;
3. for every read, resolves the same query with the reference resolver on the
   catalogue as of the reported `n`, and compares hashes.

Any mismatch fails the scenario. A read that reports `n` beyond the last
commit fails too. The checker does not care how the engine provides
snapshots, only that every answer is exactly right for the snapshot it
claims.

## 7. Error codes

| code | when |
|---|---|
| `E_NO_PART` | root id does not exist |
| `E_CYCLE` | structural loop on the query date |
| `E_SUPERSESSION_CYCLE` | supersession chain loops on the query date |
| `E_QTY_OVERFLOW` | extended quantity overflows 64 bits |
| `E_TOO_LARGE` | more than 5,000,000 rows |
| `E_DEPTH` | more than 64 levels |
| `E_DATE` | malformed date |
| `E_CATALOG` | catalogue breaks a rule in §2 |
| `E_COMMIT` | commit breaks a rule in §6.1 (nothing applied) |
| `E_CORRUPT`, `E_IO` | catalogue file problems |

## 8. Catalogue file (`.pwc`)

Little-endian throughout.

```
header   64 bytes   "PWCAT001", u32 version=1, u32 0, u64 seed, f64 scale,
                    u64 parts, u64 lines, u64 supersessions, 8 bytes zero
parts    8 bytes    u32 id, u8 level, u8 kind, u16 rev
lines    44 bytes   u32 id, parent, child, qty, find, from, to, lo, hi, alt_group, alt_rank
supers   20 bytes   u32 id, old, new, from, serial_from
footer   32 bytes   u64 FNV-1a of each section (parts, lines, supersessions), "PWEND001"
```

A full-scale file is about 2.3 GB. This is an interchange format. The engine
is free to build whatever on-disk layout it likes from it (see TASKS M01–M02).

## 9. Fixture format (`tests/fixtures/*.pwt`)

```
part <id> assembly|component
line <id> <parent> <child> qty=<n> find=<n> [from=<date>|-] [to=<date>|-] [serial=<lo>-<hi>] [alt=<group>/<rank>]
super <id> <old> <new> from=<date> [serial=<n>]
query root=<id> date=<date> [serial=<n>]
expect
<level> <path> <line> <child> <part> <qty> <ext> <flag>
end
expect-error <CODE>
```

`#` starts a comment. Ids must be listed densely. A missing `from` means
2000-01-01 and a missing `to` means forever. Every expected row in the fixture
files was worked out by hand from §4, not copied from program output.

## 10. Generator

`pw-gen --scale S --seed N` produces the same bytes on every machine.

| quantity | at scale 1 |
|---|---|
| parts | 5,000,000 |
| assemblies | 250,000 (5%), over levels 0–14 with 1.25× more per level |
| products (level 0) | 250 |
| positions per assembly | 20–80 |
| versions per position | 1–6, back to back, 10% overlapping, 3% with a gap |
| serial breaks | 15% of versions get an overriding serial-band line (serials 1–1,000,000) |
| alternates | 5% of component positions have 1–2 alternates |
| sub-assembly positions | 8 / 6 / 4 at levels 0 / 1 / 2, then 1–2 per assembly |
| supersessions | 2% of components, 25% of those superseded twice |
| structure lines | about 51,000,000 |

Sub-assemblies always sit on a deeper level than their parent, so generated
catalogues never contain structural loops. Component choice is skewed so a
few parts appear almost everywhere, which is what makes where-used and
caching interesting. A full-scale product resolves to up to roughly 100,000
rows.

`generate_queries` draws roots 40% from products, 40% from levels 1–3 and 20%
from any assembly. Dates are uniform over 2000–2032, and half the queries
carry a serial.

## 11. Bars

1. **Hand-worked cases**: every fixture query matches (`pw-fixtures`).
2. **Random queries**: the engine matches the reference on every generated
   query (`pw-conform`, 2,000 queries per run, several seeds and scales).
3. **Concurrency**: all 16 scenarios in `src/harness.cpp` pass with the
   engine store (`pw-concurrent`).
4. **Budgets**: every entry in `bench/budgets.json` is met on the full-scale
   catalogue on a 4-core machine (`pw-bench`). Under 500 ms per query is the
   headline. A run on a smaller catalogue is NOT ELIGIBLE, whatever the
   numbers say.
