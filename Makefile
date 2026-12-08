VERSION ?= 0.1.0
CC ?= gcc
PKG_CONFIG ?= pkg-config

PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share/blurred_settings
APPDIR ?= $(PREFIX)/share/applications

CFLAGS ?= -O2 -g
WARN_FLAGS := -std=c17 -Wall -Wextra -Wpedantic
GTK_CFLAGS := $(shell $(PKG_CONFIG) --cflags gtk4 gio-2.0)
GTK_LIBS := $(shell $(PKG_CONFIG) --libs gtk4 gio-2.0) -lm

ALL_CFLAGS := $(CFLAGS) $(WARN_FLAGS) $(GTK_CFLAGS) -DDATADIR=\"$(DATADIR)\"

TARGET := blurred_settings
TEST_TARGET := test_settings

LIB_SRCS := src/settings_theme.c \
            src/settings_wayfire.c \
            src/settings_squircle.c \
            src/settings_ui.c \
            src/settings_display.c \
            src/settings_wallpaper.c src/settings_oklch.c \
            src/settings_icons.c src/settings_dock.c src/settings_panel.c src/settings_sound.c src/settings_system.c

APP_SRCS := src/main.c $(LIB_SRCS)
TEST_SRCS := tests/test_main.c $(LIB_SRCS)

.PHONY: all sanitize test install uninstall clean

all: $(TARGET)

$(TARGET): $(APP_SRCS) src/settings.h
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(APP_SRCS) $(GTK_LIBS)

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" \
	        LDFLAGS="-fsanitize=address,undefined" \
	        $(TARGET) $(TEST_TARGET)

$(TEST_TARGET): $(TEST_SRCS) src/settings.h
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(TEST_SRCS) $(GTK_LIBS)

test: $(TEST_TARGET)
	LSAN_OPTIONS=suppressions=tests/lsan.supp G_SLICE=always-malloc xvfb-run -a ./$(TEST_TARGET)

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -Dm644 src/settings.css $(DESTDIR)$(DATADIR)/settings.css
	install -Dm644 blurred_settings.desktop $(DESTDIR)$(APPDIR)/blurred_settings.desktop
	install -Dm644 blurred_settings.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/blurred_settings.svg

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)
	rm -rf $(DESTDIR)$(DATADIR)
	rm -f $(DESTDIR)$(APPDIR)/blurred_settings.desktop

clean:
	rm -f $(TARGET) $(TEST_TARGET)
