.DEFAULT_GOAL := build
AMIGA_CC ?= m68k-amigaos-gcc
AMIGA_FLAGS ?= -m68000 -noixemul -std=gnu89 -Os -Wall -Wextra
STACK = src/stack.c
INCLUDES = -ISDK -Isrc
VERSION := $(shell cat VERSION)
HEADERS = $(wildcard SDK/*.h src/*.h) VERSION
AMIGA_VERSION = -DAN_RELEASE_VERSION=\"$(VERSION)\"
SDK = SDK/aminotis.c
NATIVE = src/native.c
SETTINGS = src/settings.c
STARTUP = src/startup.c
BIN = build/Amiga

all: $(addprefix $(BIN)/,AmiNotisService AmiNotisNotify AmiNotisLog)

$(BIN):
	mkdir -p $@

$(BIN)/AmiNotisService: src/service.c src/adapter.c src/store.c src/command.c $(NATIVE) $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisLog: src/log.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisNotify: src/notify.c src/command.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

.PHONY: all

all: $(BIN)/AmiNotisDashboard $(BIN)/AmiNotisPrefs

$(BIN)/AmiNotisDashboard: src/dashboard.c src/clipboard.c src/chooser.c src/transfer.c $(NATIVE) $(SETTINGS) $(STARTUP) $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisPrefs: src/dashboard.c src/clipboard.c src/chooser.c src/transfer.c $(NATIVE) $(SETTINGS) $(STARTUP) $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -DAN_PREFS -o $@ $(filter %.c,$^)

all: $(BIN)/AmiNotisExample $(BIN)/AmiNotisSubscriber $(BIN)/AmiNotisActionExample

$(BIN)/AmiNotisActionExample: SDK/action_example.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisSubscriber: SDK/subscriber.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisExample: SDK/example.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisNativeQA: tests/native.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisRocketQA: tests/rocket_native.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

build/store-test: tests/store_test.c src/store.c $(HEADERS)
	mkdir -p build
	$(CC) -std=c89 -pedantic -Wall -Wextra -Werror -DAN_HOST $(INCLUDES) -o $@ $(filter %.c,$^)

check: build/store-test
	./build/store-test

native-qa: $(BIN)/AmiNotisNativeQA $(BIN)/AmiNotisRocketQA

.PHONY: check native-qa

all: $(BIN)/AmiNotisPresenter

$(BIN)/AmiNotisPresenter: src/presenter.c src/chooser.c $(NATIVE) $(SETTINGS) $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

all: $(BIN)/AmiNotisHistoryWriter $(BIN)/AmiNotisInstall $(BIN)/StartInstaller

$(BIN)/AmiNotisHistoryWriter: src/presenter.c src/chooser.c $(NATIVE) $(SETTINGS) $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -DAN_HISTORY_WRITER -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisInstall: src/install.c $(NATIVE) $(STARTUP) $(SETTINGS) $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/StartInstaller: src/startinstaller.c $(STACK) VERSION Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

LHA ?= lha
PYTHON ?= python3
RELEASE_OUTPUT ?= dist
BUILDS_DIR ?= $(HOME)/Development/builds
RUNTIME = AmiNotisActionExample AmiNotisDashboard AmiNotisExample AmiNotisHistoryWriter AmiNotisInstall AmiNotisLog AmiNotisNotify AmiNotisPrefs AmiNotisPresenter AmiNotisService AmiNotisSubscriber StartInstaller

release-tool = AMIGA_CC="$(AMIGA_CC)" AMIGA_FLAGS="$(AMIGA_FLAGS)" CC="$(CC)" LHA="$(LHA)" $(PYTHON) tools/release.py

release-plan:
	$(release-tool) plan --output "$(RELEASE_OUTPUT)"

build archives release:
	$(release-tool) build --output "$(RELEASE_OUTPUT)" $(if $(strip $(BUILDS_DIR)),--builds "$(BUILDS_DIR)")

stage-builds:
	$(release-tool) stage --output "$(RELEASE_OUTPUT)" --builds "$(BUILDS_DIR)"

release-verify:
	$(release-tool) check --output "$(RELEASE_OUTPUT)"

release-prepare:
	$(release-tool) prepare --output "$(RELEASE_OUTPUT)"

release-runtime:
	@printf '%s\n' $(RUNTIME)

.PHONY: build archives release stage-builds release-plan release-verify release-prepare release-runtime

native-qa: $(BIN)/AmiNotisBench

$(BIN)/AmiNotisBench: tests/bench_native.c $(SDK) $(NATIVE) $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisPersistQA

$(BIN)/AmiNotisPersistQA: tests/persist_native.c $(SDK) $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisSoak $(BIN)/AmiNotisUIQA

$(BIN)/AmiNotisSoak: tests/soak_native.c $(SDK) $(NATIVE) $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

$(BIN)/AmiNotisUIQA: tests/ui_native.c src/clipboard.c $(SDK) $(NATIVE) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisLiveQA

$(BIN)/AmiNotisLiveQA: tests/live_native.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisAdvancedQA

$(BIN)/AmiNotisAdvancedQA: tests/advanced_native.c $(SDK) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisTransferQA

$(BIN)/AmiNotisTransferQA: tests/transfer_native.c src/transfer.c $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -DAN_TRANSFER_QA -o $@ $(filter %.c,$^)

native-qa: $(BIN)/AmiNotisRecoveryQA

$(BIN)/AmiNotisRecoveryQA: tests/recovery_native.c $(SDK) $(NATIVE) $(SETTINGS) $(STACK) $(HEADERS) Makefile | $(BIN)
	$(AMIGA_CC) $(AMIGA_FLAGS) $(AMIGA_VERSION) $(INCLUDES) -o $@ $(filter %.c,$^)
