# Linux build. Windows builds with CMake (see CMakeLists.txt).
GATO_VERSION ?= 0.1.0
CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DGATO_VERSION=\"$(GATO_VERSION)\"
CORE := $(wildcard src/core/*.cpp) $(wildcard src/app/*.cpp) $(wildcard src/render/*.cpp)
LINUX := $(wildcard src/platform/linux/*.cpp)
BUILD := build

all: $(BUILD)/gato-de-mesa $(BUILD)/snapshot $(BUILD)/bench

$(BUILD)/gato-de-mesa: $(CORE:%.cpp=$(BUILD)/%.o) $(LINUX:%.cpp=$(BUILD)/%.o)
	$(CXX) $^ -o $@ -lX11 -lXext -pthread

$(BUILD)/snapshot: $(CORE:%.cpp=$(BUILD)/%.o) $(BUILD)/src/tools/snapshot.o
	$(CXX) $^ -o $@ -pthread

$(BUILD)/src/tools/snapshot.o: src/tools/snapshot.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -DASSET_DIR='"$(CURDIR)/assets"' -MMD -c $< -o $@

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
.PHONY: all clean

$(BUILD)/bench: $(CORE:%.cpp=$(BUILD)/%.o) $(BUILD)/src/tools/bench.o
	$(CXX) $^ -o $@ -pthread

$(BUILD)/src/tools/bench.o: src/tools/bench.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -DASSET_DIR='"$(CURDIR)/assets"' -MMD -c $< -o $@

# make install PREFIX=~/.local : the program, its sprites, the browser extension and a menu entry with the icon
PREFIX ?= $(HOME)/.local
install: $(BUILD)/gato-de-mesa
	install -Dm755 $(BUILD)/gato-de-mesa $(PREFIX)/bin/gato-de-mesa
	mkdir -p $(PREFIX)/share/gato-de-mesa
	rm -rf $(PREFIX)/share/gato-de-mesa/assets $(PREFIX)/share/gato-de-mesa/extension
	cp -r assets $(PREFIX)/share/gato-de-mesa/assets
	cp -r ../extension $(PREFIX)/share/gato-de-mesa/extension
	install -Dm644 assets/icon.png $(PREFIX)/share/icons/hicolor/512x512/apps/gato-de-mesa.png
	sed 's|@BIN@|$(PREFIX)/bin/gato-de-mesa|' packaging/linux/gato-de-mesa.desktop > /tmp/gato-de-mesa.desktop
	install -Dm644 /tmp/gato-de-mesa.desktop $(PREFIX)/share/applications/gato-de-mesa.desktop
	rm -f /tmp/gato-de-mesa.desktop
	@update-desktop-database $(PREFIX)/share/applications 2>/dev/null || true
	@gtk-update-icon-cache -q $(PREFIX)/share/icons/hicolor 2>/dev/null || true

uninstall:
	rm -rf $(PREFIX)/bin/gato-de-mesa $(PREFIX)/share/gato-de-mesa $(PREFIX)/share/applications/gato-de-mesa.desktop $(PREFIX)/share/icons/hicolor/512x512/apps/gato-de-mesa.png

.PHONY: install uninstall
