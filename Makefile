NAME := 3beans
BUILD := build
META := meta
SRCS := src src/core src/core/arm src/core/convert src/core/dsp src/core/gpu src/core/io src/core/memory src/desktop
LOG ?= 0
ARGS := -O3 -flto -std=c++11 -DLOG_LEVEL=$(LOG)
LIBS := $(shell pkg-config --libs portaudio-2.0 epoxy)
INCS := $(shell pkg-config --cflags portaudio-2.0 epoxy)

APPNAME := 3Beans
PKGNAME := com.hydra.threebeans
DESTDIR ?= /usr
CXX ?= g++

ifeq ($(OS),Windows_NT)
  ARGS += -static -DWINDOWS
  LIBS += $(shell wx-config-static --libs --gl-libs) -lole32 -lsetupapi -lwinmm
  INCS += $(shell wx-config-static --cxxflags)
else
  LIBS += $(shell wx-config --libs --gl-libs)
  INCS += $(shell wx-config --cxxflags)
  ifeq ($(shell uname -s),Darwin)
    ARGS += -DMACOS
    LIBS += -headerpad_max_install_names
  else
    ARGS += -no-pie
    LIBS += -lGL
  endif
endif

# Networking via libslirp is enabled automatically when it's installed (override with SLIRP=0 or SLIRP=1);
# the glue code currently supports Linux and macOS only
ifeq ($(OS),Windows_NT)
  SLIRP := 0
else
  SLIRP ?= $(shell pkg-config --exists slirp 2>/dev/null && echo 1 || echo 0)
endif

ifeq ($(SLIRP),1)
  ARGS += -DUSE_SLIRP
  LIBS += $(shell pkg-config --libs slirp)
  INCS += $(shell pkg-config --cflags slirp)
endif

CPPFILES := $(foreach dir,$(SRCS),$(wildcard $(dir)/*.cpp))
HFILES := $(foreach dir,$(SRCS),$(wildcard $(dir)/*.h))
OFILES := $(patsubst %.cpp,$(BUILD)/%.o,$(CPPFILES))

ifeq ($(OS),Windows_NT)
  OFILES += $(BUILD)/icon-windows.o
endif

all: $(NAME)

ifneq ($(OS),Windows_NT)
ifeq ($(uname -s),Darwin)

install: $(NAME)
	$(META)/mac-bundle.sh
	cp -r $(APPNAME).app /Applications/

uninstall:
	rm -rf /Applications/$(APPNAME).app

else

flatpak:
	flatpak-builder --repo=repo --force-clean build-flatpak $(META)/$(PKGNAME).yml
	flatpak build-bundle repo $(NAME).flatpak $(PKGNAME)

flatpak-clean:
	rm -rf .flatpak-builder
	rm -rf build-flatpak
	rm -rf repo
	rm -f $(NAME).flatpak

install: $(NAME)
	install -Dm755 $(NAME) "$(DESTDIR)/bin/$(NAME)"
	install -Dm644 $(META)/$(PKGNAME).desktop "$(DESTDIR)/share/applications/$(PKGNAME).desktop"
	install -Dm644 icon/linux.png "$(DESTDIR)/share/icons/hicolor/256x256/apps/$(PKGNAME).png"

uninstall:
	rm -f "$(DESTDIR)/bin/$(NAME)"
	rm -f "$(DESTDIR)/share/applications/$(PKGNAME).desktop"
	rm -f "$(DESTDIR)/share/icons/hicolor/256x256/apps/$(PKGNAME).png"

endif
endif

$(NAME): $(OFILES)
	$(CXX) -o $@ $(ARGS) $^ $(LIBS)

$(BUILD)/%.o: %.cpp $(HFILES) $(BUILD)
	$(CXX) -c -o $@ $(ARGS) $(INCS) $<

$(BUILD)/icon-windows.o:
	windres $(shell wx-config-static --cppflags) icon/windows.rc $@

$(BUILD):
	for dir in $(SRCS); do mkdir -p $(BUILD)/$$dir; done

clean:
	rm -rf $(BUILD)
	rm -f $(NAME)
