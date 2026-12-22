# Don't Be Nervous Talking To Girls: native port.
CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -ffp-contract=off
BUILD := build
FFMPEG_CFLAGS := $(shell pkg-config --cflags libavformat libavcodec libavutil libswresample)
FFMPEG_LIBS := $(shell pkg-config --libs libavformat libavcodec libavutil libswresample)

ASSET_SRC := src/pkg.c src/lzx.c src/xnb.c

all: $(BUILD)/dbntg $(BUILD)/dbntg-test $(BUILD)/assetcheck $(BUILD)/scriptdump $(BUILD)/audiocheck $(BUILD)/videocheck

$(BUILD)/assetcheck: tools/assetcheck.c $(ASSET_SRC) src/*.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/assetcheck.c $(ASSET_SRC)

$(BUILD)/scriptdump: tools/scriptdump.c src/pkg.c src/script.c src/*.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/scriptdump.c src/pkg.c src/script.c

$(BUILD)/audiocheck: tools/audiocheck.c src/pkg.c src/audio.c src/*.h | $(BUILD)
	$(CC) $(CFLAGS) $(FFMPEG_CFLAGS) -o $@ tools/audiocheck.c src/pkg.c src/audio.c $(FFMPEG_LIBS) -lm

$(BUILD)/videocheck: tools/videocheck.c src/pkg.c src/lzx.c src/xnb.c src/video.c src/*.h | $(BUILD)
	$(CC) $(CFLAGS) $(FFMPEG_CFLAGS) -o $@ tools/videocheck.c src/pkg.c src/lzx.c src/xnb.c src/video.c $(FFMPEG_LIBS)

GAME_SRC := src/game.c src/assets.c src/sprite.c src/media.c src/audio.c src/pkg.c src/lzx.c src/xnb.c src/script.c

$(BUILD)/dbntg-test: src/testmain.c src/harness.c $(GAME_SRC) src/*.h | $(BUILD)
	$(CC) $(CFLAGS) $(FFMPEG_CFLAGS) -o $@ src/testmain.c src/harness.c $(GAME_SRC) $(FFMPEG_LIBS) -lm

# The program: SDL3, Vulkan, FFmpeg. Shaders compile to SPIR-V headers at build time.
# SDL3: built from third_party/SDL3-3.4.18.tar.gz into third_party/native and shipped beside the
# program in lib/ when that tarball is there; otherwise the system's SDL3 (pkg-config sdl3).
# SDL=system forces the system one.
NATIVE := third_party/native
SDL_TARBALL := third_party/SDL3-3.4.18.tar.gz
ifeq ($(wildcard $(SDL_TARBALL)),)
SDL := system
endif
ifeq ($(SDL),system)
SDL_LIB :=
SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
SDL_LIBS := $(shell pkg-config --libs sdl3)
SDL_COPY := true
else
SDL_LIB := $(NATIVE)/lib/libSDL3.so.0
SDL_CFLAGS := -I$(NATIVE)/include
SDL_LIBS := -L$(NATIVE)/lib -lSDL3 -Wl,-rpath,'$$ORIGIN/lib'
SDL_COPY := mkdir -p $(BUILD)/lib && cp -a $(NATIVE)/lib/libSDL3.so* $(BUILD)/lib/
endif
PROG_SRC := src/main.c src/harness.c src/vk.c src/input.c src/padtest.c src/guide.c src/options.c src/out.c src/video.c $(GAME_SRC)
SHADERS := $(BUILD)/shaders/sprite_vert.h $(BUILD)/shaders/sprite_frag.h

ifneq ($(SDL_LIB),)
$(SDL_LIB):
	tools/build-sdl3.sh
endif

$(BUILD)/shaders/%_vert.h: src/shaders/%.vert | $(BUILD)
	mkdir -p $(BUILD)/shaders
	glslangValidator -V --vn $*_vert_spv -o $@ $<

$(BUILD)/shaders/%_frag.h: src/shaders/%.frag | $(BUILD)
	mkdir -p $(BUILD)/shaders
	glslangValidator -V --vn $*_frag_spv -o $@ $<

$(BUILD)/dbntg: $(PROG_SRC) src/*.h $(SHADERS) $(SDL_LIB) | $(BUILD)
	$(SDL_COPY)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -I$(BUILD)/shaders $(FFMPEG_CFLAGS) -o $@ $(PROG_SRC) \
		$(SDL_LIBS) -lvulkan $(FFMPEG_LIBS) -lm

$(BUILD)/padcheck: tools/padcheck.c src/padtest.c src/input.c src/*.h $(SDL_LIB) | $(BUILD)
	$(SDL_COPY)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc -o $@ tools/padcheck.c src/padtest.c src/input.c $(SDL_LIBS) -lm

$(BUILD)/padlive: tools/padlive.c src/input.c src/*.h $(SDL_LIB) | $(BUILD)
	$(SDL_COPY)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -Isrc -o $@ tools/padlive.c src/input.c $(SDL_LIBS) -lm

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
