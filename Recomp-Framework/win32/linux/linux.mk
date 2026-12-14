# The win32 target on Linux. So far: the runtime, and a test that translates and runs a small Windows
# program. From this folder's parent: make -f linux/linux.mk test
#
# Needs clang, lld, pkg-config, SDL 3, FFmpeg's libraries, Capstone (capstone.mk), MinGW for the test program, and DXVK's
# build for Linux: DXVK is its folder, with include/dxvk and lib.
DXVK   ?= ../../dxvk/usr
BUILD  ?= build
CC      = clang
MINGW  ?= i686-w64-mingw32-gcc
W32     = .
ARCH    =
PKGS    = sdl3 libavformat libavcodec libswscale libswresample libavutil
OUT     = $(BUILD)/linux

CFLAGS  = -O1 -g -fPIC -Wall -Wextra -Wno-unused-parameter -DRT_GAME_LIBRARY -include linux/compat.h -Ilinux/include -Iruntime \
          $(shell pkg-config --cflags $(PKGS))
# the same flags as on the player's Mac (win32.mk GEN_FLAGS), for the processor of this computer
GEN_CFLAGS = -O2 -fPIC -nostdlibinc -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-label -Wno-parentheses-equality \
             -Wno-tautological-constant-out-of-range-compare -isystem gen_include -Iruntime
LIBS    = $(shell pkg-config --libs $(PKGS)) -lm -ldl -lpthread

RUNTIME = rt32 imports kernel32 crt user32 misc registry com32 dinput8 steam32 wmvcore xaudio2_9 fmodex dshow d3dx9
HOST    = host_sdl audio_sdl paths
OBJ     = $(RUNTIME:%=$(OUT)/%.o) $(HOST:%=$(OUT)/%.o) $(OUT)/d3d9_bridge.o

all: $(OUT)/run
$(OUT)/%.o: runtime/%.c $(wildcard runtime/*.h) linux/compat.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/%.o: linux/%.c $(wildcard runtime/*.h) linux/compat.h linux/include/AudioToolbox/AudioToolbox.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/d3d9_bridge.o: runtime/d3d9_bridge.cpp linux/d3d9_linux.h $(wildcard runtime/*.h)
	@mkdir -p $(@D)
	$(CC)++ -std=c++17 $(CFLAGS) -Wno-missing-field-initializers -isystem $(DXVK)/include/dxvk -c $< -o $@
$(OUT)/run.o: linux/tests/run.c $(wildcard runtime/*.h) linux/compat.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
# -rdynamic: the translated program finds the runtime's functions in this one
$(OUT)/run: $(OBJ) $(OUT)/run.o
	$(CC)++ -rdynamic -fuse-ld=lld $^ $(LIBS) -o $@
	cp -L $(DXVK)/lib/libdxvk_d3d9.so.0 $(@D)/
$(OUT)/provided.txt: $(OUT)/run
	nm -g --defined-only $< | awk '$$3 ~ /^I_/ { print $$3 }' | sort > $@

# the translator
CAPSTONE_SRC = ../third_party/capstone-5.0.7
CAPSTONE_C = cs.c Mapping.c MCInst.c MCInstrDesc.c MCRegisterInfo.c SStream.c utils.c $(addprefix arch/X86/X86,Disassembler.c \
             DisassemblerDecoder.c IntelInstPrinter.c InstPrinterCommon.c Mapping.c Module.c)
$(OUT)/translate32: convert/translate32.c convert/translate32_main.c convert/translate32.h
	@mkdir -p $(@D)
	$(CC) -O2 -w -include linux/compat.h -DCAPSTONE_HAS_X86 -DCAPSTONE_USE_SYS_DYN_MEM -DCAPSTONE_X86_ATT_DISABLE -I$(CAPSTONE_SRC)/include -I$(CAPSTONE_SRC) \
	    convert/translate32.c convert/translate32_main.c $(CAPSTONE_C:%=$(CAPSTONE_SRC)/%) -lm -lpthread -o $@

# the test
$(OUT)/test/guest.exe: linux/tests/guest.c
	@mkdir -p $(@D)/Data && printf 'hello' > $(@D)/Data/Hello.txt
	$(MINGW) -O1 -msse2 -fno-builtin -fno-asynchronous-unwind-tables -fno-stack-protector -falign-functions=16 -nostdlib -s \
	    -Wl,-e,_start,--disable-dynamicbase,--disable-reloc-section,--image-base,0x400000 $< -lkernel32 -luser32 -ld3d9 -o $@
$(OUT)/test/game.so: $(OUT)/test/guest.exe $(OUT)/translate32 $(OUT)/provided.txt $(wildcard runtime/*.h)
	rm -rf $(OUT)/test/gen && $(OUT)/translate32 $< $(OUT)/test/gen --provided $(OUT)/provided.txt
	$(CC) $(GEN_CFLAGS) -shared -fuse-ld=lld $(OUT)/test/gen/*.c -o $@
test: $(OUT)/run $(OUT)/test/game.so
	rm -f $(OUT)/test/results.txt
	RT_HEADLESS=1 RT_MUTE=1 RT_VERBOSE=1 RT_INPUT=1:W timeout 60 $(OUT)/run $(OUT)/test/game.so $(OUT)/test/guest.exe; echo "exit status $$?"; cat $(OUT)/test/results.txt
	grep -q passed $(OUT)/test/results.txt

.PHONY: all test
