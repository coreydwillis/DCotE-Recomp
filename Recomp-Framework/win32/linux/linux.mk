# DCoTE Recomp for Linux, from the folder win32:
#   linux/deps.sh ../../deps          SDL 3, FFmpeg, DXVK, and the compiler of the app
#   make -f linux/linux.mk app        the app: build/linux/DCoTE_Recomp
#   make -f linux/linux.mk test       converts and runs a small Windows program (it needs no game)
#
# Needs clang, lld, pkg-config, and MinGW for the test. Capstone is in ../third_party (capstone.mk).
BUILD  ?= build
DEPS   ?= ../../deps
GAME   ?= ../../CoC-Recomp
CC      = clang
MINGW  ?= i686-w64-mingw32-gcc
OUT     = $(BUILD)/linux
APP     = $(OUT)/DCoTE_Recomp
LLVM    = $(DEPS)/llvm
LLVM_RESOURCE = $(LLVM)/lib/clang/23

PKGCONFIG = PKG_CONFIG_PATH=$(DEPS)/lib/pkgconfig pkg-config
PKGS    = sdl3 libavformat libavcodec libswscale libswresample libavutil
CAPSTONE_SRC = ../third_party/capstone-5.0.7
CAPSTONE_FLAGS = -DCAPSTONE_HAS_X86 -DCAPSTONE_USE_SYS_DYN_MEM -DCAPSTONE_X86_ATT_DISABLE -I$(CAPSTONE_SRC)/include -I$(CAPSTONE_SRC)
CFLAGS  = -O1 -g -fPIC -Wall -Wextra -Wno-unused-parameter -DRT_GAME_LIBRARY -include linux/compat.h -Ilinux/include -Iruntime \
          $(shell $(PKGCONFIG) --cflags $(PKGS))
LIBS    = $(shell $(PKGCONFIG) --libs $(PKGS)) -lm -ldl -lpthread
# -rdynamic: the game code finds the runtime's functions in the program. The libraries are in ../lib, also for each other
LINK    = $(CC)++ -rdynamic -fuse-ld=lld -Wl,--disable-new-dtags,-rpath,'$$ORIGIN/../lib'

RUNTIME = rt32 convert32 imports kernel32 crt user32 misc registry com32 dinput8 steam32 wmvcore xaudio2_9 fmodex dshow d3dx9
HOST    = host_sdl audio_sdl paths
CAPSTONE = cs Mapping MCInst MCInstrDesc MCRegisterInfo SStream utils $(addprefix arch/X86/X86,Disassembler DisassemblerDecoder \
          IntelInstPrinter InstPrinterCommon Mapping Module)
OBJ     = $(RUNTIME:%=$(OUT)/%.o) $(HOST:%=$(OUT)/%.o) $(OUT)/d3d9_bridge.o $(OUT)/translate32.o $(CAPSTONE:%=$(OUT)/capstone/%.o)
GAME_OBJ = $(patsubst $(GAME)/%.c,$(OUT)/game/%.o,$(wildcard $(GAME)/*.c))
HEADERS = $(wildcard runtime/*.h linux/*.h convert/*.h $(GAME)/*.h) $(shell find linux/include -name '*.h')

all: $(OUT)/run $(OUT)/DCoTERecomp

$(OUT)/%.o: runtime/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/%.o: linux/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/run.o: linux/tests/run.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/game/%.o: $(GAME)/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/d3d9_bridge.o: runtime/d3d9_bridge.cpp $(HEADERS)
	@mkdir -p $(@D)
	$(CC)++ -std=c++17 $(CFLAGS) -Wno-missing-field-initializers -isystem $(DEPS)/dxvk/usr/include/dxvk -c $< -o $@
$(OUT)/translate32.o: convert/translate32.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) -O2 $(CFLAGS) $(CAPSTONE_FLAGS) -c $< -o $@
$(OUT)/capstone/%.o: $(CAPSTONE_SRC)/%.c
	@mkdir -p $(@D)
	$(CC) -O2 -fPIC -w $(CAPSTONE_FLAGS) -c $< -o $@

$(OUT)/run: $(OBJ) $(OUT)/run.o
	$(LINK) -Wl,-rpath,$(abspath $(DEPS))/lib $^ $(LIBS) -o $@
	cp -L $(DEPS)/dxvk/usr/lib/libdxvk_d3d9.so.0 $(@D)/
$(OUT)/DCoTERecomp: $(OBJ) $(GAME_OBJ)
	$(LINK) $^ $(LIBS) -o $@

# the app: bin, lib, the compiler in Helpers, and the conversion and the licenses in Resources (game.c, app_paths)
app: $(OUT)/DCoTERecomp
	rm -rf $(APP) && mkdir -p $(APP)/bin $(APP)/lib $(APP)/Helpers $(APP)/Resources/licenses
	strip -g $< -o $(APP)/bin/DCoTERecomp
	for l in SDL3 avformat avcodec swscale swresample avutil; do \
	    n=$$(objdump -p $(DEPS)/lib/lib$$l.so | awk '$$1 == "SONAME" { print $$2 }') && cp -L $(DEPS)/lib/$$n $(APP)/lib/ || exit 1; done
	cp -L $(DEPS)/dxvk/usr/lib/libdxvk_d3d9.so.0 $(APP)/lib/
	cp $(LLVM)/bin/clang $(LLVM)/bin/ld.lld $(APP)/Helpers/
	sh linux/conversion.sh $(OUT)/DCoTERecomp $(APP)/Resources/conversion $(LLVM_RESOURCE) $(GAME)/patches.txt
	cd $(APP)/Resources/licenses && cp $(abspath ../LICENSE) Recomp-Framework-MIT.txt && cp $(abspath $(GAME)/CoCFix-MIT.txt) . && \
	    cp $(abspath $(DEPS)/SDL3-license.txt) SDL3-zlib.txt && cp $(abspath $(DEPS)/FFmpeg-license.txt) FFmpeg-LGPL-2.1.txt && \
	    cp $(abspath $(DEPS)/dxvk/LICENSE) DXVK-zlib.txt && cp $(abspath $(LLVM)/LICENSE.TXT) LLVM-Apache-2.0-with-LLVM-exception.txt && \
	    cp $(abspath $(CAPSTONE_SRC)/LICENSE.TXT) Capstone-BSD.txt && cp $(abspath $(CAPSTONE_SRC)/LICENSE_LLVM.TXT) Capstone-LLVM-parts.txt && \
	    cp $(abspath linux/notice_font_LICENSE.txt) DejaVu-Fonts-Bitstream-Vera.txt

# the test
$(OUT)/test/guest.exe: linux/tests/guest.c
	@mkdir -p $(@D)/Data && printf 'hello' > $(@D)/Data/Hello.txt
	$(MINGW) -O1 -msse2 -fno-builtin -fno-asynchronous-unwind-tables -fno-stack-protector -falign-functions=16 -nostdlib -s \
	    -Wl,-e,_start,--disable-dynamicbase,--disable-reloc-section,--image-base,0x400000 $< -lkernel32 -luser32 -ld3d9 -o $@
$(OUT)/test/audio: linux/tests/audio.c linux/audio_sdl.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) linux/tests/audio.c linux/audio_sdl.c -Wl,-rpath,$(abspath $(DEPS))/lib $(LIBS) -o $@
$(OUT)/test/xml: linux/tests/xml.c $(GAME)/xmltext.h $(GAME)/fixes.h
	@mkdir -p $(@D)
	$(CC) -O1 -g -fsanitize=address,undefined -Wall -Wextra linux/tests/xml.c -o $@
$(OUT)/test/look: linux/tests/look.c $(GAME)/look.h
	@mkdir -p $(@D)
	$(CC) -O1 -Wall -Wextra linux/tests/look.c -lm -o $@
test: $(OUT)/run $(OUT)/test/guest.exe $(OUT)/test/audio $(OUT)/test/xml $(OUT)/test/look
	$(OUT)/test/xml
	$(OUT)/test/look
	$(OUT)/test/audio
	rm -f $(OUT)/test/results.txt
	sh linux/conversion.sh $(OUT)/run $(OUT)/test/conversion $(LLVM_RESOURCE)
	RT_HEADLESS=1 RT_MUTE=1 RT_VERBOSE=1 RT_INPUT=1:W timeout 90 $(OUT)/run $(OUT)/test/conversion $(LLVM)/bin $(OUT)/test/guest.exe; \
	    echo "exit status $$?"; cat $(OUT)/test/results.txt
	grep -q passed $(OUT)/test/results.txt
	# the same in a window on Wayland, as a player has it
	rm -f $(OUT)/test/results.txt
	mkdir -p -m 700 $(OUT)/test/wayland
	export XDG_RUNTIME_DIR=$(abspath $(OUT)/test/wayland); \
	    weston --backend=headless --width=1920 --height=1080 --socket=test --idle-time=0 > $(OUT)/test/weston.log 2>&1 & \
	    for i in 1 2 3 4 5 6 7 8 9 10; do [ -S $(OUT)/test/wayland/test ] || sleep 1; done; \
	    XDG_RUNTIME_DIR=$(abspath $(OUT)/test/wayland) WAYLAND_DISPLAY=test SDL_VIDEO_DRIVER=wayland RT_MUTE=1 RT_VERBOSE=1 RT_INPUT=1:W \
	    timeout 90 $(OUT)/run $(OUT)/test/conversion $(LLVM)/bin $(OUT)/test/guest.exe; \
	    echo "exit status $$?"; kill $$!; cat $(OUT)/test/weston.log $(OUT)/test/results.txt
	grep -q passed $(OUT)/test/results.txt
	# without a graphics driver the player gets the reason
	VK_DRIVER_FILES=/nowhere.json RT_HEADLESS=1 RT_MUTE=1 timeout 90 $(OUT)/run $(OUT)/test/conversion $(LLVM)/bin $(OUT)/test/guest.exe \
	    > $(OUT)/test/no-vulkan.log 2>&1; echo "exit status $$?"; tail -n 5 $(OUT)/test/no-vulkan.log
	grep -q 'fatal: The game needs a graphics driver with Vulkan' $(OUT)/test/no-vulkan.log

.PHONY: all app test
