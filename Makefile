# Names and Paths
BUILD_DIR    := build
CONFIG_DIR   := config
TOOLS_DIR    := tools
OBJDIFF_DIR  := $(TOOLS_DIR)/objdiff
EXPECTED_DIR := expected
DOCKERFILE   := ./Dockerfile
DOCKER       := $(shell sh -c 'command -v docker || true')
OBJDIFF      := $(OBJDIFF_DIR)/objdiff
# prefer the repo venv when it is runnable on this host (inside the container it is not)
PYTHON       := $(shell sh -c 'test -x .venv/bin/python3 && .venv/bin/python3 -c "" 2>/dev/null && echo .venv/bin/python3 || echo python3')
SHA256SUM    := $(shell sh -c 'command -v sha256sum || echo "shasum -a 256"')
# CACHE=1: take cc1, maspsx and as outputs from the cache every clone shares
# (tools/scripts/fastbuild.py). objdiff-config and parks default to it, check does not.
CACHE        ?= 0
CACHE_DIR    := $(HOME)/xw/cache/build
# only allocate a TTY for the container when we have one (CI / agents often do not)
DOCKER_TTY   := $(shell sh -c '[ -t 0 ] && echo -it || echo -i')

# Detect host OS and architecture
uname_S := $(shell sh -c 'uname -s 2>/dev/null || echo not')
uname_M := $(shell sh -c 'uname -m 2>/dev/null || echo not')

# Tools
# The binary tools in this repo require linux/x86_64 -- if we're on that platform,
# use prebuilt Gears and do build directly on the host.
# Edge-cases may require building Gears from source on linux/x86_64 (ex: mismatched GLIBC version)
# so we default to the locally built binary if it is present
ifeq ($(uname_S)-$(uname_M),Linux-x86_64)
	GEARS_LOCAL  := $(TOOLS_DIR)/gears/target/release/gears
ifneq (,$(shell sh -c '$(GEARS_LOCAL) --version 2>/dev/null || true'))
	GEARS        := $(GEARS_LOCAL)
ifneq (,$(shell sh -c 'command -v cargo || true'))
	# keeps the local build up to date with its "sources" for convenience, if cargo is available
	# (not actual versioning, just file mod_date for now)
	NEED_GEARS := true
else
	NEED_GEARS := false
endif
else
	GEARS        := $(TOOLS_DIR)/gears/prebuilt/gears
	NEED_GEARS := false
endif
	NEED_DOCKER := false
else
	# Use the compiled version of Gears
	GEARS        := $(TOOLS_DIR)/gears/target/release/gears
	# flag used below to run build in a docker container
	NEED_DOCKER := true
	# flag used below to trigger gears build automatically
	NEED_GEARS := true
endif

# Settings
ifeq ($(uname_S),Linux)
	NUMPROC ?= $(shell nproc)
endif
ifeq ($(uname_S),Darwin)
	NUMPROC ?= $(shell sysctl -n hw.logicalcpu)
endif

# Rules
default: all

all: build

ifeq ($(NEED_GEARS),true)
# add make targets to build Gears, and add dependencies.
GEARS_SRC := $(TOOLS_DIR)/gears/Cargo.toml $(TOOLS_DIR)/gears/Cargo.lock $(wildcard $(TOOLS_DIR)/gears/src/*.rs)
$(GEARS): $(GEARS_SRC)
	cd $(TOOLS_DIR)/gears && cargo build --release
	#timestamp trick (sorry, have not yet found a better way to do this)
	touch $@

ifneq ($(NEED_DOCKER), true)
build: $(GEARS)
endif
clean: $(GEARS)
endif

ifeq ($(NEED_DOCKER),true)
# provide a useful error for non-linux/x86_64 platforms
ifeq (,$(DOCKER))
$(error Docker is required for platform $(uname_S)/$(uname_M))
endif

# make target to build the container
# Built once and then left alone: the base tag floats, so an implicit rebuild can pull a
# newer binutils under a matching build. After editing the Dockerfile or requirements.txt,
# `docker rmi ethos:latest` and run any target.
docker:
	@docker image inspect ethos:latest >/dev/null 2>&1 || docker build --platform linux/amd64 . -t ethos:latest --quiet
# These targets run inside the container; files get written to the host
# filesystem (the repo is bind-mounted), not the container filesystem.
# BUILD_TIMEOUT bounds the run: a step has been seen to hang at 0% CPU under
# Rosetta (splat split, for hours), and a deadline turns that into a failure.
BUILD_TIMEOUT ?= 1800
build objdiff-config report parks shiftable shiftable-check shift-test: docker
	@mkdir -p $(CACHE_DIR)
	docker run --rm $(DOCKER_TTY) --platform=linux/amd64 -v$(PWD):/xenogears-decomp -v$(CACHE_DIR):/xeno-cache -eXENO_CACHE=/xeno-cache ethos:latest /bin/bash -c '. /.venv/bin/activate && timeout -k 10 $(BUILD_TIMEOUT) make $@ PAD="$(PAD)" $(if $(filter command line,$(origin CACHE)),CACHE=$(CACHE))'
# Open a shell in the build container with the repo mounted, for running ninja /
# objdiff / objdump by hand.
shell: docker
	docker run --rm -it --platform=linux/amd64 -v$(PWD):/xenogears-decomp ethos:latest /bin/bash -c '. /.venv/bin/activate && exec bash'
else
COMPILE = if [ "$(CACHE)" = 1 ]; then $(PYTHON) tools/scripts/fastbuild.py compile; else ninja -j$(NUMPROC); fi

build: configure
	$(COMPILE)

# Everything a matching build needs ahead of ninja.
configure:
	tools/scripts/patch_maspsx.sh
	$(MAKE) clean; \
	$(PYTHON) tools/scripts/fastbuild.py gears $(GEARS) matching; \
	$(PYTHON) tools/scripts/host_syms.py; \
	ninja -t clean

objdiff-config: CACHE = 1
objdiff-config:
	tools/scripts/patch_maspsx.sh
	$(MAKE) clean; \
	$(PYTHON) tools/scripts/fastbuild.py gears $(GEARS) report; \
	$(PYTHON) tools/scripts/host_syms.py; \
	sed -i 's/ -DNON_MATCHING -DSKIP_ASM / -DSKIP_ASM /' build.ninja; \
	ninja -t clean; \
	$(COMPILE); \
	mkdir -p $(EXPECTED_DIR); \
	mv build/asm $(EXPECTED_DIR)/asm; \
	$(PYTHON) $(OBJDIFF_DIR)/objdiff_generate.py $(OBJDIFF_DIR)/config.yaml

# The shiftable build: the matching build's objects relinked into build/shift/out so
# that code and data may change size. tools/scripts/shiftable.py says how; build/out is
# left as the matching link made it. Run it once on unmodified sources before modding
# (it records the original layout in shift_layout.tsv).
shiftable:
	$(MAKE) configure
	$(PYTHON) tools/scripts/shiftable.py $(foreach p,$(PAD),--pad $(p))

# With unmodified sources the two builds must be identical, which this requires.
shiftable-check:
	$(MAKE) build
	$(PYTHON) tools/scripts/shiftable.py --verify

# Insert padding, relink, and report every address that did not follow (build/shift/).
shift-test:
	$(MAKE) build
	$(PYTHON) tools/scripts/shift_test.py

# check first: verified.py may only credit live C in binaries whose checksum passed
report: check objdiff-config
	@$(OBJDIFF) report generate > $(BUILD_DIR)/progress.json
	$(PYTHON) tools/progress/verified.py $(BUILD_DIR)/progress.json

# Compile every parked body (NON_MATCHING) and score it: reports/parks.tsv.
parks: objdiff-config
	$(PYTHON) tools/scripts/parks_report.py
endif

# Matched functions that hold a compiler-steering probe: reports/probes.tsv.
probes:
	$(PYTHON) tools/scripts/probes.py

# Placeholder names still owed a real one: reports/placeholders.tsv.
placeholders:
	$(PYTHON) tools/scripts/placeholders.py

check: clean build
	@$(SHA256SUM) --check $(CONFIG_DIR)/checksum.sha
	@$(PYTHON) tools/scripts/memory_map.py
	@$(PYTHON) tools/scripts/not_c.py --check & not_c=$$!; \
	$(PYTHON) tools/scripts/lint_sources.py -q; \
	wait $$not_c

# Static progress site (build/progress-site/index.html) from the objdiff report.
progress: report
	$(PYTHON) tools/progress/render.py --report $(BUILD_DIR)/progress.json --out $(BUILD_DIR)/progress-site
	@echo "progress site: $(BUILD_DIR)/progress-site/index.html"

# Render and push the progress site (with history) to the gh-pages branch.
# Also refreshes reports/progress.json, which CI publishes on every push (CI
# cannot build: the game binaries are not in the repo).
# The rebuild behind the report prints ~1600 lines of splat/ninja/compiler noise,
# so it goes to a temp log that is shown (tail) only when it fails.
progress-publish:
	@log="$$(mktemp -t progress-publish.XXXXXX)"; \
	echo "progress-publish: rebuilding for the objdiff report (~1 min)"; \
	if $(MAKE) --no-print-directory report > "$$log" 2>&1; then \
		rm -f "$$log"; \
	else \
		grep -m5 -A6 '^FAILED:' "$$log" || tail -n 40 "$$log"; \
		echo "progress-publish: report failed; full log: $$log"; \
		exit 1; \
	fi
	@mkdir -p reports
	@cp $(BUILD_DIR)/progress.json reports/progress.json
	@echo "report snapshot: reports/progress.json"
	@tools/progress/publish.sh $(BUILD_DIR)/progress.json

# Committed copy of the report, the input to the CI publisher.
snapshot: report
	@mkdir -p reports
	@cp $(BUILD_DIR)/progress.json reports/progress.json
	@echo "report snapshot: reports/progress.json"

clean:
	@$(GEARS) clean; \
	rm -rf $(EXPECTED_DIR)

# Pull SLUS_006.64 and the overlays out of a raw MODE2/2352 disc 1 image into disc/.
# Usage: make extract DISC=/path/to/Xenogears\ \(USA\)\ \(Disc\ 1\).bin
# Defaults to the first .bin found under disc/disc1/.
DISC ?= $(shell sh -c 'ls disc/disc1/*/*.bin disc/disc1/*.bin 2>/dev/null | head -1')
extract:
	@test -n "$(DISC)" || { echo "DISC=<path to disc 1 .bin> is required"; exit 1; }
	$(PYTHON) tools/scripts/extract_exe.py "$(DISC)"
	$(PYTHON) tools/scripts/extract_overlays.py "$(DISC)"
	$(PYTHON) tools/scripts/verify_disc.py

# Write a disc image holding build/out (run `make build` first): a copy of the original
# with the built binaries in place, byte-identical to it when the build matches.
# Usage: make disc [DISC=<original .bin of either disc>] [BUILT=build/shift/out];
# output goes to build/disc/.
disc:
	$(PYTHON) tools/scripts/build_disc.py $(if $(DISC),"$(DISC)") $(if $(BUILT),--built $(BUILT))

# Write a disc image from the shiftable build and boot it in PCSX-Redux, on the host
# (tools/scripts/boot_test.py). PAD=slus_006.64=0x1000 (bytes ahead of that binary's code;
# several may be given) boots a build in which everything behind the padding has moved.
# BOOT=field plays from power-on into the first field map; BOOT=full also visits the other
# game states from there, forced. The default stops at the opening movie.
BOOT_BUILT = $(BUILD_DIR)/shift/$(if $(PAD),padded/,)out
boot-test:
	$(MAKE) $(if $(PAD),shiftable,shiftable-check) PAD="$(PAD)"
	$(PYTHON) tools/scripts/build_disc.py $(if $(DISC),"$(DISC)") --built $(BOOT_BUILT) -o $(BUILD_DIR)/disc/boot-test.bin
	$(PYTHON) tools/scripts/boot_test.py $(BUILD_DIR)/disc/boot-test.cue --elfs $(BOOT_BUILT) $(if $(BOOT),--mode $(BOOT))

# Build and boot the modifications under tools/modtest/ in a scratch copy of the tree, and
# check in RAM that each took effect (tools/modtest/run.py). Needs both disc images and
# PCSX-Redux; MODTEST="--only field-code" picks some.
mod-test:
	$(PYTHON) tools/modtest/run.py $(MODTEST)

# A mod of mods/ built into build/mods/<name>/disc{1,2}.bin (tools/scripts/mod.py), and its
# boot test. MOD=hints; DISC1= and DISC2= name the original images if not under disc/disc<N>/.
# BOOT_DISC=2 boots disc 2's image in the test.
mod:
	@test -n "$(MOD)" || { echo "MOD=<a directory of mods/> is required"; exit 1; }
	$(PYTHON) tools/scripts/mod.py $(MOD) $(if $(DISC1),--disc1 "$(DISC1)") $(if $(DISC2),--disc2 "$(DISC2)")

mod-boot-test: mod
	$(PYTHON) mods/$(MOD)/test.py $(if $(BOOT_DISC),--disc $(BOOT_DISC))

# The checks that need no disc, and so run in CI (.github/workflows/checks.yaml).
lint:
	$(PYTHON) tools/scripts/lint_repo.py
	$(PYTHON) tools/scripts/lint_sources.py -q
	$(PYTHON) tools/scripts/probes.py --check

# Differential tests of portable/ against the retail routines. They need the built
# binaries (build/out) and say so and pass when there are none.
portable-test:
	$(PYTHON) portable/test/run.py

# maspsx with this repo's patches and gears (needs cargo) need no disc.
test: portable-test
	tools/scripts/patch_maspsx.sh
	cd tools/maspsx && PYTHONDONTWRITEBYTECODE=1 python3 -m unittest
	cd tools/gears && cargo test --locked

help:
	@printf '  %-20s %s\n' \
		build "matching build of all 25 binaries (also the default)" \
		check "clean build, then checksums, memory map, not_c and source lint" \
		"check CACHE=1" "the same, compiles from the cache in ~/xw/cache/build" \
		portable-test "portable/ C against the retail assembly (after a build)" \
		extract "DISC=<disc 1 .bin>: binaries from the disc into disc/" \
		objdiff-config "report-mode build and objdiff.json, for diff_func.sh" \
		report "check, then build/progress.json" \
		parks "score parked bodies into reports/parks.tsv" \
		probes "rewrite reports/probes.tsv" \
		placeholders "rewrite reports/placeholders.tsv" \
		shiftable "relink so that code and data may change size" \
		shiftable-check "shiftable build of unmodified sources equals the matching one" \
		shift-test "insert padding and report what did not follow" \
		disc "[DISC=<original .bin>]: disc image holding build/out" \
		mod-test "build and boot modified games (tools/modtest)" \
		mod "MOD=<name> [DISC1=... DISC2=...]: disc images with a mod of mods/" \
		mod-boot-test "[BOOT_DISC=2] the same, then the mod's boot test in PCSX-Redux" \
		boot-test "[DISC=...] [PAD=<bin>=<bytes>]: boot the shiftable build in PCSX-Redux" \
		lint "repository checks that need no disc" \
		test "maspsx and gears tests" \
		progress "render the progress site into build/progress-site" \
		progress-publish "render it and push to gh-pages" \
		snapshot "copy the report to reports/progress.json" \
		shell "shell in the build container (not on linux/x86_64)" \
		clean "remove generated files" \
		help "this list"

.PHONY: lint test portable-test help boot-test mod-test mod mod-boot-test

### Settings
.SECONDARY:
.PHONY: all clean default extract disc docker shell configure build check objdiff-config report parks shiftable shiftable-check shift-test boot-test probes placeholders snapshot progress progress-publish
SHELL = /bin/bash -e -o pipefail

# The field script disassembler (tools/scripts/field_scripts.py); part of `make test`
.PHONY: field-scripts-test
test: field-scripts-test
field-scripts-test:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools/scripts -p test_field_scripts.py

# The voice line manifest and script (tools/scripts/voice_*.py); part of `make test`
.PHONY: voice-script-test
test: voice-script-test
voice-script-test:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools/scripts -p 'test_voice_*.py'
