# Cascadia UI -- the build.
#
#   make                       ARMv7 (armhf), static, into build/cascadia-ui
#   make CROSS= NEON=0         this machine's own compiler (a desktop build
#                              against a framebuffer, for development)
#
# scripts/build.sh runs this inside the project's build image (devices/a5's
# cascadia-build: arm-linux-gnueabihf-gcc); LVGL comes from
# scripts/fetch-lvgl.sh, pinned, into build/lvgl.

CROSS   ?= arm-linux-gnueabihf-
CC      := $(CROSS)gcc
NEON    ?= 1
STATIC  ?= 1

B       := build
LVGL    := $(B)/lvgl
OBJ     := $(B)/obj
BIN     := $(B)/cascadia-ui

ARCHFLAGS := $(if $(CROSS),-march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=hard,)
CFLAGS  ?= -O2
CFLAGS  += $(ARCHFLAGS) -g0 -ffunction-sections -fdata-sections \
           -DLV_CONF_INCLUDE_SIMPLE -DCASCADIA_NEON=$(NEON) \
           -I. -I$(LVGL) -Isrc -I$(B)/gen -D_GNU_SOURCE
WARN    := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
LDFLAGS += -Wl,--gc-sections $(if $(filter 1,$(STATIC)),-static,) -lm

VERSION := $(shell git describe --always --dirty 2>/dev/null || echo unknown)

APP_SRC  := $(shell find src -name '*.c' | sort)
# icons and logo, made by scripts/make-assets.py (build.sh runs it first)
GEN_SRC  := $(B)/gen/icons.c $(B)/gen/logo.c
LVGL_SRC := $(shell find $(LVGL)/src -name '*.c' 2>/dev/null | sort)
LVGL_ASM := $(if $(filter 1,$(NEON)),$(shell find $(LVGL)/src -name '*.S' 2>/dev/null | sort),)

APP_OBJ  := $(APP_SRC:%.c=$(OBJ)/%.o) $(GEN_SRC:$(B)/gen/%.c=$(OBJ)/gen/%.o) $(OBJ)/mono/monocypher.o
LVGL_OBJ := $(LVGL_SRC:$(LVGL)/%.c=$(OBJ)/lvgl/%.o) $(LVGL_ASM:$(LVGL)/%.S=$(OBJ)/lvgl/%.o)

MONO    := $(B)/third_party/monocypher/monocypher-4.0.2/src
VERIFY  := $(B)/slate-verify
ADMIN   := $(B)/slate-admin
IMAGE   := $(B)/slate-image
TRANSFER := $(B)/slate-transfer
STB     := $(B)/third_party/stb

SPLASH  := $(B)/slate-splash
RUNAS   := $(B)/slate-runas
LISTEN  := $(B)/aura-listen
PSD     := $(B)/third_party/pocketsphinx
PSS     := $(PSD)/pocketsphinx-5.0.4
PS_SRC  := $(shell cat $(PSD)/sources.txt 2>/dev/null)
PS_OBJ  := $(PS_SRC:$(PSS)/%.c=$(OBJ)/ps/%.o)

all: $(BIN) $(VERIFY) $(ADMIN) $(IMAGE) $(TRANSFER) $(SPLASH) $(RUNAS) $(LISTEN)

# AURA's offline speech recognition (tools/aura-listen.c, PocketSphinx 5.0.4)
$(OBJ)/ps/%.o: $(PSS)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -DHAVE_CONFIG_H -I$(PSD)/cfg -I$(PSD)/cfg/include -I$(PSS)/src -I$(PSS)/include -c $< -o $@
$(LISTEN): tools/aura-listen.c $(PS_OBJ)
	$(CC) $(CFLAGS) $(WARN) -I$(PSD)/cfg/include -I$(PSS)/include tools/aura-listen.c $(PS_OBJ) -o $@ $(LDFLAGS) -lm
	$(CROSS)strip $@

# a program as an app (uid, groups, no_new_privs) inside another root: the
# web runtime's (tools/slate-runas.c, target/slate-web-session)
$(RUNAS): tools/slate-runas.c
	$(CC) $(CFLAGS) $(WARN) tools/slate-runas.c -o $@ $(LDFLAGS)
	$(CROSS)strip $@

# the boot splash and shutdown screen (tools/slate-splash.c; its pictures
# from scripts/make-assets.py)
$(SPLASH): tools/slate-splash.c $(B)/gen/splash_assets.h
	$(CC) $(CFLAGS) $(WARN) -I$(B)/gen tools/slate-splash.c -o $@ $(LDFLAGS) -lm
	$(CROSS)strip $@

# pictures, checked and decoded, as the user slate (tools/slate-image.c, stb_image)
$(IMAGE): tools/slate-image.c $(STB)/stb_image.h
	$(CC) $(CFLAGS) -Wall -I$(STB) tools/slate-image.c -o $@ $(LDFLAGS) -lm
	$(CROSS)strip $@

# the Wi-Fi transfer page (tools/slate-transfer.c), as the user slate
$(TRANSFER): tools/slate-transfer.c
	$(CC) $(CFLAGS) $(WARN) tools/slate-transfer.c -o $@ $(LDFLAGS)
	$(CROSS)strip $@

# the administrator password from a shell (tools/slate-admin.c, src/sys/admin.c)
$(ADMIN): tools/slate-admin.c src/sys/admin.c src/sys/admin.h $(MONO)/monocypher.c
	$(CC) $(CFLAGS) $(WARN) -Isrc -I$(MONO) tools/slate-admin.c src/sys/admin.c $(MONO)/monocypher.c -o $@ $(LDFLAGS)
	$(CROSS)strip $@

# the Store's signature check (tools/slate-verify.c, Monocypher's Ed25519)
$(VERIFY): tools/slate-verify.c $(MONO)/monocypher.c $(MONO)/optional/monocypher-ed25519.c
	$(CC) $(CFLAGS) $(WARN) -I$(MONO) -I$(MONO)/optional $^ -o $@ $(LDFLAGS)
	$(CROSS)strip $@

$(LVGL)/lvgl.h:
	@echo "no LVGL in $(LVGL): scripts/fetch-lvgl.sh" >&2; exit 1

$(OBJ)/src/%.o: src/%.c lv_conf.h $(wildcard src/*.h src/*/*.h) | $(LVGL)/lvgl.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) -I$(MONO) -DCASCADIA_VERSION='"$(VERSION)"' -c $< -o $@

# Argon2 for the administrator password (src/sys/admin.c)
$(OBJ)/mono/monocypher.o: $(MONO)/monocypher.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -c $< -o $@

$(OBJ)/gen/%.o: $(B)/gen/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -c $< -o $@

$(OBJ)/lvgl/%.o: $(LVGL)/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -w -c $< -o $@

$(OBJ)/lvgl/%.o: $(LVGL)/%.S lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

$(BIN): $(APP_OBJ) $(LVGL_OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	$(CROSS)strip $@
	@ls -l $@

clean:
	rm -rf $(OBJ) $(BIN)

.PHONY: all clean
