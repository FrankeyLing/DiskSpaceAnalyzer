CXX ?= g++
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
CXXFLAGS ?= -O2

APP_ID := io.github.FrankeyLing.DiskSpaceAnalyzer
APP := build/disk-space-analyzer
OBJECTS := $(patsubst src/linux/%.cpp,build/%.o,$(wildcard src/linux/*.cpp))
TESTS := build/scanner_test build/file_ops_test
PACKAGES := 'gtk+-3.0 >= 3.24' gio-unix-2.0
ifneq ($(MAKECMDGOALS),clean)
GTK_CFLAGS := $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
ifneq ($(.SHELLSTATUS),0)
$(error Install pkg-config and the GTK 3 development files)
endif
GTK_LIBS := $(shell $(PKG_CONFIG) --libs $(PACKAGES))
endif

.PHONY: all check install deb clean
all: $(APP)

build:
	mkdir -p $@

vpath %.cpp src/linux tests/linux
build/%.o: %.cpp | build
	$(CXX) $(CPPFLAGS) -Isrc/linux $(GTK_CFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wpedantic -pthread -MMD -MP -c $< -o $@

$(APP): $(OBJECTS)
build/scanner_test: build/scanner_test.o build/Scanner.o
build/file_ops_test: build/file_ops_test.o build/FileOps.o

$(APP) $(TESTS):
	$(CXX) $(LDFLAGS) -pthread $^ $(GTK_LIBS) $(LDLIBS) -o $@

check: $(APP) $(TESTS)
	build/scanner_test
	build/file_ops_test
	bash tests/linux/gui_test.sh $(APP)

# Keep the staging directory out of the launcher's installed executable path.
define install_files
install -Dm755 $(APP) "$(1)$(2)/bin/disk-space-analyzer"; \
install -Dm644 data/$(APP_ID).desktop "$(1)$(2)/share/applications/$(APP_ID).desktop"; \
sed -i 's|^Exec=disk-space-analyzer |Exec="$(2)/bin/disk-space-analyzer" |' "$(1)$(2)/share/applications/$(APP_ID).desktop"; \
install -Dm644 data/$(APP_ID).svg "$(1)$(2)/share/icons/hicolor/scalable/apps/$(APP_ID).svg"
endef

install: $(APP)
	set -e; $(call install_files,$(DESTDIR),$(PREFIX))

deb: $(APP)
	set -e; work=$$(mktemp -d build/deb.XXXXXXXX); \
	trap 'rm -rf -- "$$work"' EXIT; \
	$(call install_files,$$work/root,/usr); \
	bash tools/package-deb.sh "$$work"

clean:
	$(RM) $(APP) $(TESTS) $(OBJECTS) $(TESTS:=.o) $(OBJECTS:.o=.d) $(TESTS:=.d) $(APP)_*.deb

-include $(OBJECTS:.o=.d) $(TESTS:=.d)
