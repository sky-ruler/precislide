CC ?= gcc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic -std=c11 -D_POSIX_C_SOURCE=200809L
CPPFLAGS += -Iinclude
LDFLAGS ?=
PREFIX ?= /usr/local
BINDIR := $(PREFIX)/bin
DATADIR := $(PREFIX)/share/precislide
SYSTEMD_USER_DIR ?= $(PREFIX)/lib/systemd/user
UDEV_RULES_DIR ?= /etc/udev/rules.d

WITH_DBUS  ?= $(shell $(PKG_CONFIG) --exists dbus-1 && echo 1 || echo 0)
WITH_PULSE ?= $(shell $(PKG_CONFIG) --exists libpulse && echo 1 || echo 0)
WITH_ALSA  ?= $(shell $(PKG_CONFIG) --exists alsa && echo 1 || echo 0)

BACKEND_CFLAGS :=
BACKEND_LIBS := -lm

ifeq ($(WITH_DBUS),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_DBUS=1 $(shell $(PKG_CONFIG) --cflags dbus-1)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs dbus-1)
endif

ifeq ($(WITH_PULSE),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_PULSE=1 $(shell $(PKG_CONFIG) --cflags libpulse)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs libpulse)
endif

ifeq ($(WITH_ALSA),1)
  BACKEND_CFLAGS += -DPRECISLIDE_HAVE_ALSA=1 $(shell $(PKG_CONFIG) --cflags alsa)
  BACKEND_LIBS   += $(shell $(PKG_CONFIG) --libs alsa)
endif

BUILD_DIR := build

CORE_SRCS := \
	src/core/log.c \
	src/core/curve.c \
	src/config/config.c \
	src/input/evdev_input.c \
	src/ipc/ipc.c \
	src/backends/dbus_common.c \
	src/backends/audio/audio_pulse.c \
	src/backends/audio/audio_alsa.c \
	src/backends/audio/audio_registry.c \
	src/backends/bright/bright_sysfs_common.c \
	src/backends/bright/bright_kde.c \
	src/backends/bright/bright_gnome.c \
	src/backends/bright/bright_logind.c \
	src/backends/bright/bright_sysfs.c \
	src/backends/bright/bright_registry.c \
	src/backends/osd/osd_kde.c \
	src/backends/osd/osd_gnome.c \
	src/backends/osd/osd_notify.c \
	src/backends/osd/osd_registry.c

DAEMON_SRCS := $(CORE_SRCS) src/daemon/main.c
CORE_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(CORE_SRCS))
DAEMON_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(DAEMON_SRCS))
CTL_OBJ := $(BUILD_DIR)/obj/ctl/precislide_ctl.o

DAEMON_BIN := $(BUILD_DIR)/precislided
CTL_BIN := $(BUILD_DIR)/precislide-ctl

TEST_BINS := \
	$(BUILD_DIR)/test_curve \
	$(BUILD_DIR)/test_config \
	$(BUILD_DIR)/test_input

.PHONY: all test prototype install uninstall clean

all: $(DAEMON_BIN) $(CTL_BIN)

$(BUILD_DIR)/obj/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(BACKEND_CFLAGS) -c $< -o $@

$(DAEMON_BIN): $(DAEMON_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(BACKEND_LIBS)

$(CTL_BIN): $(CTL_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(BUILD_DIR)/test_curve: tests/test_curve.c src/core/curve.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_config: tests/test_config.c src/config/config.c src/core/curve.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@ -lm

$(BUILD_DIR)/test_input: tests/test_input.c src/input/evdev_input.c src/ipc/ipc.c src/core/log.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@

test: $(TEST_BINS)
	./$(BUILD_DIR)/test_curve
	./$(BUILD_DIR)/test_config
	./$(BUILD_DIR)/test_input

prototype: $(BUILD_DIR)/gesture-sliderd $(BUILD_DIR)/gesture-ctl

$(BUILD_DIR)/gesture-sliderd: src/prototype/gesture-sliderd.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $(shell $(PKG_CONFIG) --cflags dbus-1 libpulse) $< -o $@ $(shell $(PKG_CONFIG) --libs dbus-1 libpulse) -lm

$(BUILD_DIR)/gesture-ctl: src/prototype/gesture-ctl.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -o $@

install: all
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(DATADIR) $(DESTDIR)$(SYSTEMD_USER_DIR)
	install -m 0755 $(DAEMON_BIN) $(DESTDIR)$(BINDIR)/precislided
	install -m 0755 $(CTL_BIN) $(DESTDIR)$(BINDIR)/precislide-ctl
	install -m 0644 presets/config.toml.example $(DESTDIR)$(DATADIR)/config.toml.example
	install -m 0644 packaging/systemd/precislided.service $(DESTDIR)$(SYSTEMD_USER_DIR)/precislided.service

install-udev:
	install -d $(DESTDIR)$(UDEV_RULES_DIR)
	install -m 0644 packaging/udev/90-precislide.rules $(DESTDIR)$(UDEV_RULES_DIR)/90-precislide.rules

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/precislided $(DESTDIR)$(BINDIR)/precislide-ctl
	rm -f $(DESTDIR)$(SYSTEMD_USER_DIR)/precislided.service
	rm -rf $(DESTDIR)$(DATADIR)

clean:
	rm -rf $(BUILD_DIR)
