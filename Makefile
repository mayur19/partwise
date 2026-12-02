# Convenience targets. Everything goes through CMake; see README.md.
BUILD ?= build
JOBS  ?= 4
SCALE ?= 0.001

.PHONY: all build test fixtures conform concurrent bench data-dev data-full ui serve bars clean

all: build

build:
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release >/dev/null
	cmake --build $(BUILD) -j $(JOBS)

test: build
	$(BUILD)/pw-tests
	$(BUILD)/pw-fixtures tests/fixtures

fixtures: build
	$(BUILD)/pw-fixtures tests/fixtures

conform: build
	$(BUILD)/pw-conform --scale $(SCALE) --queries 2000

concurrent: build
	$(BUILD)/pw-concurrent

data-dev: build
	mkdir -p data
	$(BUILD)/pw-gen --scale 0.01 --out data/dev.pwc

data-full: build
	mkdir -p data
	$(BUILD)/pw-gen --scale 1 --out data/full.pwc

bench: build
	$(BUILD)/pw-bench --catalog $(or $(CATALOG),data/full.pwc)

ui:
	cd ui && npx tsc -p .

serve: build ui
	$(BUILD)/pw-serve --scale $(SCALE) --web ui

# Every bar in one go: hand-worked cases, random queries, concurrency, budgets.
bars: build
	$(BUILD)/pw-fixtures tests/fixtures
	$(BUILD)/pw-conform --scale $(SCALE) --queries 2000
	$(BUILD)/pw-concurrent
	$(BUILD)/pw-bench --catalog $(or $(CATALOG),data/full.pwc)

clean:
	rm -rf $(BUILD) reports ui/dist
