# CuteCraft - a voxel builder for the R36S (RK3326 / Mali-G31 / OpenGL ES 2.0)
#
#   make            host binary (SDL2 + EGL + GLES2)
#   make check      headless run that writes a PNG of the last frame
#   make asan       sanitizer build
#   make device     cross-compiled aarch64 binary + port folder (see docs/PORT-R36S.md)
#   make clean

NAME    := cutecraft
BUILD   := build
SRCS    := $(sort $(wildcard src/*.c))

HOST_CC ?= cc
CSTD    := -std=c11 -D_GNU_SOURCE
WARN    := -Wall -Wextra -Wshadow -Wno-unused-parameter -Wno-unused-function
OPT     ?= -O2 -g
INC     := -Isrc
PKGS    := sdl2 egl glesv2

HOST_CFLAGS := $(CSTD) $(WARN) $(OPT) $(INC) $(shell pkg-config --cflags $(PKGS))
HOST_LIBS   := $(shell pkg-config --libs $(PKGS)) -lm

OBJDIR  ?= $(BUILD)/host
HOST_OBJ := $(patsubst src/%.c,$(OBJDIR)/%.o,$(SRCS))
DEPS     := $(HOST_OBJ:.o=.d)
BIN      := $(BUILD)/$(NAME)

.PHONY: all run check asan clean device portsim

all: $(BIN)

$(OBJDIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -MMD -MP -c $< -o $@

$(BIN): $(HOST_OBJ)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_OBJ) -o $@ $(OPT) $(HOST_LIBS)

# Software-rendered smoke test: no window, no host GPU, real pixels.
# The llvmpipe override keeps the test off the host graphics card.
SWRAST  := __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json EGL_PLATFORM=surfaceless GALLIUM_DRIVER=llvmpipe
check: $(BIN)
	@mkdir -p $(BUILD)/shots
	$(SWRAST) ./$(BIN) --headless --frames 3 --screenshot $(BUILD)/shots/latest.ppm --savedir $(BUILD)
	@python3 tools/ppm2png.py $(BUILD)/shots/latest.ppm $(BUILD)/shots/latest.png

run: $(BIN)
	./$(BIN)

asan:
	@$(MAKE) -s BIN=$(BUILD)/$(NAME)-asan OBJDIR=$(BUILD)/asan \
	    OPT="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
	@echo "sanitizer build at $(BUILD)/$(NAME)-asan"

# Device build lives in its own script because it needs generated link stubs.
device:
	@sh tools/build-device.sh

clean:
	rm -rf $(BUILD) device/stubs

-include $(DEPS)
