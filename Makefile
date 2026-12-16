CC ?= gcc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L
PREFIX ?= /usr/local
BINDIR := $(PREFIX)/bin

BUILD_DIR := build
DAEMON_SRC := src/prototype/gesture-sliderd.c
CTL_SRC := src/prototype/gesture-ctl.c
DAEMON_BIN := $(BUILD_DIR)/gesture-sliderd
CTL_BIN := $(BUILD_DIR)/gesture-ctl

DAEMON_CFLAGS := $(shell $(PKG_CONFIG) --cflags dbus-1 libpulse)
DAEMON_LIBS := $(shell $(PKG_CONFIG) --libs dbus-1 libpulse) -lm

.PHONY: all clean install uninstall

all: $(DAEMON_BIN) $(CTL_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(DAEMON_BIN): $(DAEMON_SRC) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(DAEMON_CFLAGS) $< -o $@ $(DAEMON_LIBS)

$(CTL_BIN): $(CTL_SRC) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -o $@

install: all
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 $(DAEMON_BIN) $(DESTDIR)$(BINDIR)/gesture-sliderd
	install -m 0755 $(CTL_BIN) $(DESTDIR)$(BINDIR)/gesture-ctl

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/gesture-sliderd $(DESTDIR)$(BINDIR)/gesture-ctl

clean:
	rm -rf $(BUILD_DIR)
