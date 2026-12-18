CC ?= gcc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic -std=c11 -D_POSIX_C_SOURCE=200809L
CPPFLAGS += -Iinclude
LDFLAGS ?=
PREFIX ?= /usr/local
BINDIR := $(PREFIX)/bin
DATADIR := $(PREFIX)/share/precislide
MANDIR ?= $(PREFIX)/share/man
SYSTEMD_USER_DIR ?= $(PREFIX)/lib/systemd/user
AUTOSTART_DIR ?= $(if $(filter /usr,$(PREFIX)),/etc/xdg/autostart,$(if $(XDG_CONFIG_HOME),$(XDG_CONFIG_HOME)/autostart,$(HOME)/.config/autostart))
UDEV_RULES_DIR ?= /etc/udev/rules.d

WITH_DBUS     ?= $(shell $(PKG_CONFIG) --exists dbus-1 && echo 1 || echo 0)
WITH_PIPEWIRE ?= $(shell $(PKG_CONFIG) --exists libpipewire-0.3 && echo 1 || echo 0)
WITH_PULSE    ?= $(shell $(PKG_CONFIG) --exists libpulse && echo 1 || echo 0)
WITH_ALSA     ?= $(shell $(PKG_CONFIG) --exists alsa && echo 1 || echo 0)
WITH_UDEV     ?= $(shell $(PKG_CONFIG) --exists libudev && echo 1 || echo 0)
WITH_EVDEV    ?= $(shell $(PKG_CONFIG) --exists libevdev && echo 1 || echo 0)
WITH_DDCUTIL  ?= 1

BACKEND_CFLAGS :=
BACKEND_LIBS := -lm -pthread

ifeq ($(WITH_DBUS),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_DBUS=1 $(shell $(PKG_CONFIG) --cflags dbus-1)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs dbus-1)
endif

ifeq ($(WITH_PIPEWIRE),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_PIPEWIRE=1 $(shell $(PKG_CONFIG) --cflags libpipewire-0.3)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs libpipewire-0.3)
endif

ifeq ($(WITH_PULSE),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_PULSE=1 $(shell $(PKG_CONFIG) --cflags libpulse)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs libpulse)
endif

ifeq ($(WITH_ALSA),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_ALSA=1 $(shell $(PKG_CONFIG) --cflags alsa)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs alsa)
endif

ifeq ($(WITH_UDEV),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_UDEV=1 $(shell $(PKG_CONFIG) --cflags libudev)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs libudev)
endif

ifeq ($(WITH_EVDEV),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_EVDEV=1 $(shell $(PKG_CONFIG) --cflags libevdev)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs libevdev)
endif

ifeq ($(WITH_DDCUTIL),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_DDCUTIL=1
endif

BUILD_DIR := build

CORE_SRCS := \
	src/core/log.c \
	src/core/curve.c \
	src/core/filter.c \
	src/core/worker.c \
	src/config/config.c \
	src/input/evdev_input.c \
	src/gesture/matcher.c \
	src/gesture/classifier.c \
	src/actions/uinput_device.c \
	src/actions/mpris.c \
	src/actions/exec_custom.c \
	src/ipc/ipc.c \
	src/backends/dbus_common.c \
	src/backends/ctx/ctx.c \
	src/backends/audio/audio_pipewire.c \
	src/backends/audio/audio_pulse.c \
	src/backends/audio/audio_alsa.c \
	src/backends/audio/audio_registry.c \
	src/backends/bright/bright_sysfs_common.c \
	src/backends/bright/bright_kde.c \
	src/backends/bright/bright_gnome.c \
	src/backends/bright/bright_logind.c \
	src/backends/bright/bright_ddc.c \
	src/backends/bright/bright_kbd.c \
	src/backends/bright/bright_sysfs.c \
	src/backends/bright/bright_registry.c \
	src/backends/osd/osd_kde.c \
	src/backends/osd/osd_gnome.c \
	src/backends/osd/osd_swayosd.c \
	src/backends/osd/osd_wob.c \
	src/backends/osd/osd_notify.c \
	src/backends/osd/osd_registry.c

DAEMON_SRCS := $(CORE_SRCS) src/daemon/main.c
DAEMON_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(DAEMON_SRCS))
CTL_OBJ := $(BUILD_DIR)/obj/ctl/precislide_ctl.o
DAEMON_DEPS := $(DAEMON_OBJS:.o=.d) $(CTL_OBJ:.o=.d)

DAEMON_BIN := $(BUILD_DIR)/precislided
CTL_BIN := $(BUILD_DIR)/precislide-ctl
STUDIO_BIN := studio/target/release/precislide-studio
CARGO ?= $(shell command -v cargo 2>/dev/null || echo $(HOME)/.cargo/bin/cargo)

TEST_BINS := \
	$(BUILD_DIR)/test_curve \
	$(BUILD_DIR)/test_config \
	$(BUILD_DIR)/test_input \
	$(BUILD_DIR)/test_ipc_v2 \
	$(BUILD_DIR)/test_replay \
	$(BUILD_DIR)/test_osd_dbus \
	$(BUILD_DIR)/fuzz_config_test \
	$(BUILD_DIR)/fuzz_evdev_test \
	$(BUILD_DIR)/fuzz_ipc_test

FUZZ_CC ?= clang
FUZZ_SECONDS ?= 5
FUZZ_CFLAGS ?= -O1 -g -fno-omit-frame-pointer -fsanitize=fuzzer,address,undefined -Wall -Wextra -Wpedantic -Wshadow -Werror -std=c11 -D_POSIX_C_SOURCE=200809L

DBUS_TEST_CFLAGS := $(if $(filter 1,$(WITH_DBUS)),-DPRECISLIDE_HAVE_DBUS=1 $(shell $(PKG_CONFIG) --cflags dbus-1))
DBUS_TEST_LIBS := $(if $(filter 1,$(WITH_DBUS)),$(shell $(PKG_CONFIG) --libs dbus-1))

.PHONY: all test bench fuzz e2e studio studio-test install install-studio install-all install-udev uninstall clean

all: $(DAEMON_BIN) $(CTL_BIN)

$(BUILD_DIR)/obj/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(BACKEND_CFLAGS) -MMD -MP -c $< -o $@

-include $(DAEMON_DEPS)

$(DAEMON_BIN): $(DAEMON_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(BACKEND_LIBS)

$(CTL_BIN): $(CTL_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(BUILD_DIR)/test_curve: tests/test_curve.c src/core/curve.c src/core/filter.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_config: tests/test_config.c src/config/config.c src/core/curve.c src/core/log.c src/actions/uinput_device.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_input: tests/test_input.c src/input/evdev_input.c src/gesture/matcher.c src/gesture/classifier.c src/config/config.c src/core/curve.c src/core/filter.c src/core/log.c src/actions/uinput_device.c src/ipc/ipc.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_ipc_v2: tests/test_ipc_v2.c src/ipc/ipc.c src/backends/audio/audio_registry.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_replay: tests/test_replay.c src/input/evdev_input.c src/gesture/matcher.c src/gesture/classifier.c src/config/config.c src/core/curve.c src/core/filter.c src/core/log.c src/actions/uinput_device.c src/ipc/ipc.c src/backends/osd/osd_wob.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_osd_dbus: tests/test_osd_dbus.c src/backends/osd/osd_swayosd.c src/backends/bright/bright_gnome.c src/backends/dbus_common.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(DBUS_TEST_CFLAGS) $(LDFLAGS) $^ -o $@ -lm $(DBUS_TEST_LIBS)

$(BUILD_DIR)/fuzz_config_test: tests/fuzz/fuzz_driver.c tests/fuzz/fuzz_config.c src/config/config.c src/core/curve.c src/core/log.c src/actions/uinput_device.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/fuzz_evdev_test: tests/fuzz/fuzz_driver.c tests/fuzz/fuzz_evdev.c src/input/evdev_input.c src/gesture/matcher.c src/gesture/classifier.c src/config/config.c src/core/curve.c src/core/filter.c src/core/log.c src/actions/uinput_device.c src/ipc/ipc.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/fuzz_ipc_test: tests/fuzz/fuzz_driver.c tests/fuzz/fuzz_ipc.c src/ipc/ipc.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) $^ -o $@ -lm

test: $(TEST_BINS)
	./$(BUILD_DIR)/test_curve
	./$(BUILD_DIR)/test_config
	./$(BUILD_DIR)/test_input
	./$(BUILD_DIR)/test_ipc_v2
	./$(BUILD_DIR)/test_replay
	./$(BUILD_DIR)/test_osd_dbus
	./$(BUILD_DIR)/fuzz_config_test tests/fuzz/corpus/config/*
	./$(BUILD_DIR)/fuzz_evdev_test tests/fuzz/corpus/evdev/*
	./$(BUILD_DIR)/fuzz_ipc_test tests/fuzz/corpus/ipc/*

fuzz:
	@mkdir -p $(BUILD_DIR)/fuzz_out/config $(BUILD_DIR)/fuzz_out/evdev $(BUILD_DIR)/fuzz_out/ipc
	$(FUZZ_CC) $(FUZZ_CFLAGS) $(CPPFLAGS) tests/fuzz/fuzz_config.c src/config/config.c src/core/curve.c src/core/log.c src/actions/uinput_device.c -lm -o $(BUILD_DIR)/fuzz_config
	$(FUZZ_CC) $(FUZZ_CFLAGS) $(CPPFLAGS) tests/fuzz/fuzz_evdev.c src/input/evdev_input.c src/gesture/matcher.c src/gesture/classifier.c src/config/config.c src/core/curve.c src/core/filter.c src/core/log.c src/actions/uinput_device.c src/ipc/ipc.c -lm -o $(BUILD_DIR)/fuzz_evdev
	$(FUZZ_CC) $(FUZZ_CFLAGS) $(CPPFLAGS) tests/fuzz/fuzz_ipc.c src/ipc/ipc.c src/core/log.c -lm -o $(BUILD_DIR)/fuzz_ipc
	./$(BUILD_DIR)/fuzz_config -artifact_prefix=$(BUILD_DIR)/fuzz_out/crash_cfg_ -max_total_time=$(FUZZ_SECONDS) $(BUILD_DIR)/fuzz_out/config tests/fuzz/corpus/config
	./$(BUILD_DIR)/fuzz_evdev -artifact_prefix=$(BUILD_DIR)/fuzz_out/crash_evdev_ -max_total_time=$(FUZZ_SECONDS) $(BUILD_DIR)/fuzz_out/evdev tests/fuzz/corpus/evdev
	./$(BUILD_DIR)/fuzz_ipc -artifact_prefix=$(BUILD_DIR)/fuzz_out/crash_ipc_ -max_total_time=$(FUZZ_SECONDS) $(BUILD_DIR)/fuzz_out/ipc tests/fuzz/corpus/ipc

bench: $(DAEMON_BIN)
	./$(DAEMON_BIN) --bench 100000

e2e: all
	bash ./tests/test_everyday_user.sh

studio:
	$(CARGO) build --release --manifest-path studio/Cargo.toml

studio-test:
	$(CARGO) test --manifest-path studio/Cargo.toml

install-studio: studio
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(PREFIX)/share/applications
	install -m 0755 $(STUDIO_BIN) $(DESTDIR)$(BINDIR)/precislide-studio
	install -m 0644 packaging/xdg/precislide-studio.desktop $(DESTDIR)$(PREFIX)/share/applications/precislide-studio.desktop

install-all: install install-studio

install: all
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(DATADIR) $(DESTDIR)$(SYSTEMD_USER_DIR) $(DESTDIR)$(AUTOSTART_DIR)
	install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps $(DESTDIR)$(PREFIX)/share/metainfo
	install -d $(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(MANDIR)/man5 $(DESTDIR)$(MANDIR)/man8
	install -d $(DESTDIR)$(PREFIX)/share/bash-completion/completions $(DESTDIR)$(PREFIX)/share/zsh/site-functions $(DESTDIR)$(PREFIX)/share/fish/vendor_completions.d
	install -m 0755 $(DAEMON_BIN) $(DESTDIR)$(BINDIR)/precislided
	install -m 0755 $(CTL_BIN) $(DESTDIR)$(BINDIR)/precislide-ctl
	install -m 0755 scripts/precislide-setup.sh $(DESTDIR)$(BINDIR)/precislide-setup
	install -m 0755 scripts/precislide-cli.sh $(DESTDIR)$(BINDIR)/precislide
	install -m 0644 presets/config.toml.example $(DESTDIR)$(DATADIR)/config.toml.example
	install -m 0644 packaging/xdg/io.github.sky_ruler.precislide.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg
	install -m 0644 packaging/xdg/io.github.sky_ruler.precislide.metainfo.xml $(DESTDIR)$(PREFIX)/share/metainfo/io.github.sky_ruler.precislide.metainfo.xml
	install -m 0644 packaging/man/precislide.1 $(DESTDIR)$(MANDIR)/man1/precislide.1
	install -m 0644 packaging/man/precislide.toml.5 $(DESTDIR)$(MANDIR)/man5/precislide.toml.5
	install -m 0644 packaging/man/precislided.8 $(DESTDIR)$(MANDIR)/man8/precislided.8
	install -m 0644 packaging/completions/precislide.bash $(DESTDIR)$(PREFIX)/share/bash-completion/completions/precislide
	install -m 0644 packaging/completions/_precislide $(DESTDIR)$(PREFIX)/share/zsh/site-functions/_precislide
	install -m 0644 packaging/completions/precislide.fish $(DESTDIR)$(PREFIX)/share/fish/vendor_completions.d/precislide.fish
	sed 's|@BINDIR@|$(BINDIR)|g' packaging/systemd/precislided.service > $(BUILD_DIR)/precislided.service
	install -m 0644 $(BUILD_DIR)/precislided.service $(DESTDIR)$(SYSTEMD_USER_DIR)/precislided.service
	sed 's|@BINDIR@|$(BINDIR)|g' packaging/xdg/precislide-daemon.desktop > $(BUILD_DIR)/precislide-daemon.desktop
	install -m 0644 $(BUILD_DIR)/precislide-daemon.desktop $(DESTDIR)$(AUTOSTART_DIR)/precislide-daemon.desktop

install-udev:
	install -d $(DESTDIR)$(UDEV_RULES_DIR)
	rm -f $(DESTDIR)$(UDEV_RULES_DIR)/90-precislide.rules
	install -m 0644 packaging/udev/60-precislide.rules $(DESTDIR)$(UDEV_RULES_DIR)/60-precislide.rules

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/precislide $(DESTDIR)$(BINDIR)/precislided $(DESTDIR)$(BINDIR)/precislide-ctl $(DESTDIR)$(BINDIR)/precislide-setup $(DESTDIR)$(BINDIR)/precislide-studio
	rm -f $(DESTDIR)$(SYSTEMD_USER_DIR)/precislided.service $(DESTDIR)$(AUTOSTART_DIR)/precislide-daemon.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/applications/precislide-studio.desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/io.github.sky_ruler.precislide.svg
	rm -f $(DESTDIR)$(PREFIX)/share/metainfo/io.github.sky_ruler.precislide.metainfo.xml
	rm -f $(DESTDIR)$(MANDIR)/man1/precislide.1 $(DESTDIR)$(MANDIR)/man5/precislide.toml.5 $(DESTDIR)$(MANDIR)/man8/precislided.8
	rm -f $(DESTDIR)$(PREFIX)/share/bash-completion/completions/precislide $(DESTDIR)$(PREFIX)/share/zsh/site-functions/_precislide $(DESTDIR)$(PREFIX)/share/fish/vendor_completions.d/precislide.fish
	rm -rf $(DESTDIR)$(DATADIR)

clean:
	rm -rf $(BUILD_DIR)
