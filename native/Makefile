# SPDX-License-Identifier: GPL-2.0-or-later
# d1native - standalone loader for the Destiny 1 PS4 executable (Linux x86-64 only)
#
#   make                                  build ./d1native
#   make -j6 d1native-dev                 incremental debug build without LTO or PGO
#   make NAMES=../emulator/src/core/aerolib/aerolib.inl
#                                         ...with readable function names in the logs
#   ./d1native /path/to/CUSA00219         run against your own copy of the game
#   make PGO=gen                          instrumented build (profile written to PGO_DIR=$D1_PGO_DIR)
#   make PGO=use                          rebuild optimised with that profile
#   ./gcndis <capture dir>                disassemble a frame capture's shaders (also built by make)

CC ?= gcc
CFLAGS ?= -O3 -g
CFLAGS += -fPIE -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-missing-field-initializers -mstackrealign -fno-omit-frame-pointer -Ibuild -Isrc
LDFLAGS += -pthread -pie -ldl -lm
NAMES ?=
SRCS := src/loader.c src/fsr.c src/d1rate.c src/detour.c src/d1guard.c src/d1ammo.c src/settings.c src/ui.c src/d1mouse.c src/d1tele.c src/d1prompts.c src/shadnet.c src/gcn_tile.c src/hle_kernel.c src/hle_system.c src/hle_av.c src/hle_gpu.c src/drawq.c src/input.c src/hle_net.c src/gpu_capture.c \
        src/vk.c src/draw.c src/render.c src/gcn.c src/gcn_translate.c src/spirv.c

SRCS += src/d1interp.c src/d1mods.c src/d1discord.c src/d1xr.c src/d1xrinput.c src/d1vr.c src/d1vrfx.c src/d1hud.c src/d1vrgun.c src/d1body.c src/d1bodyik.c src/d1carry.c src/d1carry_game.c src/d1vrcarry.c src/d1auto.c

# mods (../mods/runtime, C with quickjs-ng): linked into the game; the rules are at the end
MODS := ../mods/runtime
QJS := $(MODS)/third_party/quickjs-ng
MOD_OBJS := build/mods/d1mod.o build/mods/d1mod_os.o build/mods/quickjs.o
CFLAGS += -I$(MODS)

all: d1native gcndis gcnxlate

d1native d1native-dev: src/d1preview.h src/input_timing.h src/d1pacer.h

.PHONY: check-interp
check-interp: build/interp_test build/preview_test build/input_latency_test build/display_pacer_test build/display_cap_test build/normalized_test build/event_queue_test build/kernel_hle_test build/render_guard_test build/stage_key_test build/audio_port_lifetime_test build/np_id_test build/sysevent_test build/swapchain_test build/video_gamma_test build/earlyz_test build/controls_replay_test build/sdl_lookup_test build/mouse_device_test build/win_compat_test build/wx_trampoline_test build/mods_glue_test
	./build/win_compat_test
	./build/wx_trampoline_test
	./build/controls_replay_test
	./build/mods_glue_test
	./build/sdl_lookup_test
	./build/mouse_device_test
	./build/interp_test
	./build/preview_test
	./build/input_latency_test
	./build/display_pacer_test
	./build/stage_key_test
	./build/audio_port_lifetime_test
	./build/swapchain_test
	env -u D1_GCN_UNORM_PACK ./build/normalized_test
	D1_GCN_UNORM_PACK=1 ./build/normalized_test unsigned
	./build/event_queue_test
	./build/kernel_hle_test
	./build/np_id_test
	./build/sysevent_test
	./build/video_gamma_test
	./build/render_guard_test
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	    env -u D1_NO_EARLYZ_OPT ./build/earlyz_test --dump "$$tmp"; \
	    D1_NO_EARLYZ_OPT=1 ./build/earlyz_test no-earlyz --dump "$$tmp"; \
	    if command -v spirv-val >/dev/null 2>&1; then \
	        for f in "$$tmp"/*.spv; do spirv-val --target-env vulkan1.2 "$$f"; done; \
	    fi
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	    env -i ./build/display_cap_test "$$tmp"

build/win_compat_test: tools/win_compat_test.c src/guest_fmt.h src/guest_time.h src/d1_ticks.h $(wildcard src/hle_*.c)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -o $@ $<

build/wx_trampoline_test: tools/wx_trampoline_test.c src/detour.c src/d1interp.c src/d1tele.c src/d1body.c src/d1bodyik.c src/trampoline.h src/d1rules.h src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1tele.c src/d1vr.c src/d1body.c src/d1bodyik.c -pthread -lm

build/event_queue_test: tools/event_queue_test.c src/hle_kernel.c src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c -pthread -lm

build/kernel_hle_test: tools/kernel_hle_test.c src/hle_kernel.c src/d1.h src/guest_time.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c -pthread -lm

build/np_id_test: tools/np_id_test.c src/hle_net.c src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< -pthread -ldl -lm

build/sysevent_test: tools/sysevent_test.c src/hle_system.c src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< -pthread -ldl -lm

build/video_gamma_test: tools/video_gamma_test.c src/hle_gpu.c src/d1.h src/render_int.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< -pthread -lm

build/render_guard_test: tools/render_guard_test.c src/loader.c src/d1guard.c src/detour.c src/trampoline.h src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c src/detour.c -pthread -ldl -lm

build/display_cap_test: tools/display_cap_test.c src/settings.c src/settings.h src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -o $@ $< src/settings.c -lm

build/stage_key_test: tools/stage_key_test.c src/render_int.h src/d1.h src/gcn_translate.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -o $@ $<

build/display_pacer_test: tools/display_pacer_test.c src/d1rate.c src/d1ticks.h src/detour.c src/d1pacer.h src/d1rules.h src/d1.h src/settings.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< -pthread -lm

build/input_latency_test: tools/input_latency_test.c src/d1mouse.c
build/interp_test: tools/interp_test.c
build/audio_port_lifetime_test: tools/audio_port_lifetime_test.c src/hle_av.c
build/interp_test build/input_latency_test build/audio_port_lifetime_test build/wx_trampoline_test build/controls_replay_test build/mouse_device_test: src/d1vr.c src/d1vr.h src/d1vrroom.h
build/interp_test build/input_latency_test build/audio_port_lifetime_test: src/d1interp.c src/d1body.c src/d1bodyik.c src/d1body.h src/d1bodyik.h src/trampoline.h src/d1.h src/d1preview.h src/input_timing.h src/settings.h src/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ tools/$(@F).c src/d1vr.c src/d1body.c src/d1bodyik.c -pthread -lm

build/preview_test: tools/preview_test.c src/d1preview.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -o $@ $< -lm

gcndis: tools/gcndis.c src/gcn.c src/gcn.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -o $@ tools/gcndis.c src/gcn.c

XLATE = src/gcn_translate.c src/spirv.c src/gcn.c
gcnxlate: tools/gcnxlate.c $(XLATE) src/gcn_translate.h src/spirv.h src/gcn.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -o $@ tools/gcnxlate.c $(XLATE) -lm

# One object per source (make -jN builds them side by side; headers are tracked by -MMD), linked
# with link-time optimisation so small helpers inline across files (memory checks in draw
# recording, for one). LTO= (empty) turns it off.
LTO ?= -flto=auto
PGO ?=
PGO_DIR ?= $(D1_PGO_DIR)
ifeq ($(PGO),gen)
PGOFLAGS := -fprofile-generate=$(abspath $(PGO_DIR)) -DD1_PGO_GEN
else ifeq ($(PGO),use)
# threads update the counters without locks; code the run never reached stays optimised for speed
PGOFLAGS := -fprofile-use=$(abspath $(PGO_DIR)) -fprofile-correction -fprofile-partial-training -Wno-coverage-mismatch
endif
ifneq ($(PGO),)
ifeq ($(PGO_DIR),)
$(error PGO=$(PGO) needs PGO_DIR or D1_PGO_DIR, the profile folder)
endif
endif
# rewritten only when the mode changes: a gen, use or plain build then recompiles everything, at the
# same object paths (gcc names the profile files after them)
$(shell mkdir -p build; echo '$(PGOFLAGS)' | cmp -s - build/pgo-mode || echo '$(PGOFLAGS)' > build/pgo-mode)

# Switching targets must not mix debug and optimised objects. Both builds
# use the same generated tables and uninstrumented mod runtime.
OBJS := $(SRCS:src/%.c=build/obj/%.o)
DEV_OBJS := $(SRCS:src/%.c=build/dev/%.o)
$(OBJS): build/obj/%.o: src/%.c
$(DEV_OBJS): build/dev/%.o: src/%.c
$(OBJS) $(DEV_OBJS): | build/hle_table.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(NATIVE_OPT) -MMD -MP -c -o $@ $<

OBJS += build/obj/hle_table.o build/obj/nid_names.o build/obj/stub.o
DEV_OBJS += build/dev/hle_table.o build/dev/nid_names.o build/dev/stub.o
NATIVE_OPT = $(LTO) $(PGOFLAGS)
$(DEV_OBJS) d1native-dev: private NATIVE_OPT := -Og

build/obj/hle_table.o build/dev/hle_table.o: build/hle_table.c  # no LTO: it only takes addresses (declared loosely)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c -o $@ $<
build/obj/nid_names.o build/dev/nid_names.o: build/hle_table.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(NATIVE_OPT) -c -o $@ build/nid_names.c
build/obj/stub.o build/dev/stub.o: src/stub.S
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJS): build/pgo-mode

d1native: $(OBJS) $(MOD_OBJS)
d1native-dev: $(DEV_OBJS) $(MOD_OBJS)
d1native d1native-dev:
	$(CC) $(CFLAGS) $(NATIVE_OPT) -o $@ $(filter %.o,$^) $(LDFLAGS)

-include $(wildcard build/obj/*.d build/dev/*.d)

build/hle_table.c: gen_hle.py $(SRCS)
	@mkdir -p build
	python3 gen_hle.py build $(SRCS) $(if $(NAMES),--names $(NAMES))

# Run the launcher adapter with a settings-only executable in an empty directory.
.PHONY: check-settings
check-settings: build/settings_test
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
	cp d1native-emu.sh "$$tmp/"; cp $< "$$tmp/d1native"; \
	for phase in save reload; do \
	    env -i PATH="$$PATH" HOME="$$tmp" D1_GAMEMODE=0 D1_FPS=60 D1_FPS60=1 D1_USER_NAME=test \
	        SETTINGS_TEST=$$phase bash "$$tmp/d1native-emu.sh" -g "$$tmp/eboot.bin"; \
	done
	bash tools/gamemode_test.sh

build/settings_test: tools/settings_test.c src/settings.c src/ui.c src/settings.h src/ui.h src/d1.h $(MOD_OBJS)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/settings.c $(MOD_OBJS) $(LDFLAGS)

# needs the Vulkan headers/loader (Fedora: vulkan-loader-devel)
xlate_vktest: tools/xlate_vktest.c $(XLATE) src/gcn_translate.h src/spirv.h src/gcn.h
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -o $@ tools/xlate_vktest.c $(XLATE) -lvulkan -lm

build/controls_replay_test: tools/controls_replay_test.c src/input.c src/d1mouse.c src/settings.c src/d1.h src/settings.h src/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c src/d1vr.c -pthread -ldl -lm

build/mods_glue_test: tools/mods_glue_test.c src/input.c src/d1mouse.c src/settings.c src/d1mods.c src/d1mods.h src/ui.h $(MOD_OBJS)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -DD1MOD_DEV -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c $(MOD_OBJS) -pthread -ldl -lm

build/mouse_device_test: tools/mouse_device_test.c src/d1mouse.c src/d1.h src/settings.h src/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1vr.c -pthread -lm

build/sdl_lookup_test: tools/sdl_lookup_test.c src/input.c src/d1.h src/settings.h src/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< src/d1auto.c -pthread -ldl -lm

build/swapchain_test: tools/swapchain_test.c src/vk.c src/vk_int.h src/d1.h src/settings.h src/ui.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $< -pthread -ldl -lm

# A test room in the headset (D1_VR=2 without the game); needs the OpenXR headers, a headset and its runtime.
# Windows: make vr_room.exe CC=gcc CPPFLAGS="-I<Vulkan headers> -I<OpenXR headers>"
VR_ROOM := tools/vr_room.c src/d1vr.c src/d1xr.c src/d1xrinput.c src/d1vrcarry.c src/d1carry.c
vr_room: $(VR_ROOM) src/d1vrcarry.h src/d1carry.h src/d1vr.h src/d1vrroom.h src/d1vrscreen.h src/d1vrpad.h src/d1xr.h src/d1xrinput.h src/vk_int.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -fopenmp -o $@ $(VR_ROOM) -pthread -ldl -lm
vr_room.exe: $(VR_ROOM) src/d1vrcarry.h src/d1carry.h src/d1vr.h src/d1vrroom.h src/d1vrscreen.h src/d1vrpad.h src/d1xr.h src/d1xrinput.h src/vk_int.h src/win32.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc/win32 -include d1_win.h -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wl,--gc-sections \
	    -fopenmp -static -o $@ $(VR_ROOM) src/win32.c -pthread -lshell32 -lws2_32 -lm

# needs a Vulkan device (lavapipe works), so not part of check-interp
fsr_test: tools/fsr_test.c src/fsr.c src/spirv.c src/fsr.h src/spirv.h
	$(CC) $(CPPFLAGS) -O2 -g -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -o $@ tools/fsr_test.c src/fsr.c src/spirv.c -lvulkan -lm

clean:
	rm -rf build d1native d1native-dev gcndis gcnxlate xlate_vktest fsr_test

.PHONY: all clean

# Discover offline programs by convention. New standalone tests need no registration;
# add a build rule for extra sources or a run rule for a special fixture. longjmp_test
# requires a private libc.prx. lock_test and udp_reset_test check Win32 semantics.
CHECK_TESTS := $(notdir $(basename $(wildcard tools/*test.c)))
# run by check-interp and check-settings on Linux, with rules of their own above
CHECK_INTERP := audio_port_lifetime_test controls_replay_test display_cap_test display_pacer_test earlyz_test event_queue_test input_latency_test interp_test \
    kernel_hle_test mods_glue_test mouse_device_test normalized_test np_id_test preview_test sysevent_test render_guard_test sdl_lookup_test settings_test stage_key_test swapchain_test video_gamma_test win_compat_test wx_trampoline_test
CHECK_PLATFORM ?= $(if $(filter Windows_NT,$(OS)),windows,linux)
ifeq ($(CHECK_PLATFORM),windows)
# These tests use Linux interfaces/adapters or a Vulkan software device on Linux CI.
# clock_hooks_test maps the executable at its own address, which a test program on Windows doesn't get.
CHECK_SKIP := longjmp_test net_bind_test fsr_test xlate_vktest settings_path_test cvars_test http_body_test shader_lookup_test shader_reuse_test button_picture_test clock_hooks_test pass_merge_test direct_vsharp_test staging_spill_test copy_spare_test draw_shortcuts_test shader_epoch_test $(filter-out kernel_hle_test preview_test win_compat_test,$(CHECK_INTERP))
CHECK_SUFFIX := .exe
CHECK_WIN_FLAGS := -Isrc/win32 -include d1_win.h
CHECK_WIN_LIBS := -pthread -lshell32 -lws2_32
else ifeq ($(CHECK_PLATFORM),linux)
CHECK_SKIP := longjmp_test lock_test udp_reset_test $(CHECK_INTERP)
else
$(error unsupported CHECK_PLATFORM=$(CHECK_PLATFORM))
endif

CHECK_NAMES := $(filter-out $(CHECK_SKIP),$(CHECK_TESTS))
CHECK_RUNS := $(addprefix run-offline-,$(CHECK_NAMES))
.PHONY: check $(CHECK_RUNS)
ifeq ($(CHECK_PLATFORM),linux)
# Link a small existing Vulkan test first so a missing loader fails early.
# Leave the test run in its usual place and respect the selected test set.
check: $(if $(filter fsr_test,$(CHECK_NAMES)),build/check/fsr_test) check-interp check-settings
endif
check: $(CHECK_RUNS)
$(filter-out run-offline-xlate_vktest run-offline-settings_path_test run-offline-eyes_vktest run-offline-vr_icons_test,$(CHECK_RUNS)): run-offline-%: build/check/%$(CHECK_SUFFIX)
	./$<

run-offline-eyes_vktest: build/check/eyes_vktest$(CHECK_SUFFIX)
	./$<
	./$< one
	./$< late

run-offline-xlate_vktest: xlate_vktest
	./$<
	D1_DIRECT_VSHARP=1 ./$<
	D1_DIRECT_VSHARP=1 X8=1 ./$<
	D1_DIRECT_VSHARP=1 VERTEX=1 ./$<
	D1_SHADER_IFS=0 ./$<

run-offline-vr_icons_test: build/check/vr_icons_test$(CHECK_SUFFIX)
	./$<
	./$< left

run-offline-settings_path_test: build/check/settings_path_test
	@set -eu; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; env -i ./$< "$$tmp"

# Share the translator across offline tests. Keep the platform flags and assertions
# separate from the LTO/PGO objects linked into d1native and the standalone tools.
TEST_XLATE := $(patsubst src/%.c,build/check/$(CHECK_PLATFORM)/%.o,$(XLATE))
$(TEST_XLATE): build/check/$(CHECK_PLATFORM)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG $(CHECK_WIN_FLAGS) -MMD -MP -c -o $@ $<
-include $(TEST_XLATE:.o=.d)

build/normalized_test build/earlyz_test: build/%: tools/%.c $(TEST_XLATE)
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -o $@ $^ -lm

# Changes to embedded implementation files must rebuild the corresponding tests.
build/check/http_body_test: src/hle_net.c
build/check/shader_lookup_test: src/render.c
build/check/pad_select_test$(CHECK_SUFFIX): src/pad_select.h
build/check/geo_slots_test$(CHECK_SUFFIX): src/geo_slots.h
build/check/clock_test$(CHECK_SUFFIX): src/d1clock.h
build/check/clock_hooks_test$(CHECK_SUFFIX): src/d1clock.h src/d1rate.c src/d1ticks.h src/d1pacer.h src/detour.c src/d1.h
build/check/clock_hooks_test$(CHECK_SUFFIX): CHECK_SOURCES := src/detour.c
build/check/clock_hooks_test$(CHECK_SUFFIX): CHECK_EXTRA := -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
build/check/clock_hooks_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread -lm
build/check/rate_pacer_test$(CHECK_SUFFIX): src/d1clock.h
build/check/staging_spill_test$(CHECK_SUFFIX): src/tex_stage.h src/vk_int.h src/d1.h
build/check/rate_pacer_test$(CHECK_SUFFIX): src/d1rate.c src/d1ticks.h src/d1pacer.h src/detour.c src/d1.h
build/check/rate_pacer_test$(CHECK_SUFFIX): CHECK_SOURCES := src/detour.c
build/check/rate_pacer_test$(CHECK_SUFFIX): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
build/check/rate_pacer_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread -lm
ifeq ($(CHECK_PLATFORM),windows)
build/check/rate_pacer_test.exe: CHECK_SOURCES := src/detour.c src/win32.c
endif
build/check/button_picture_test: src/d1prompts.c src/d1vrart.h src/d1vrpad.h src/d1xrinput.h src/d1.h src/settings.h
build/check/pass_merge_test build/check/direct_vsharp_test build/check/copy_spare_test build/check/draw_shortcuts_test: src/draw.c src/render_int.h src/vk_int.h src/spirv.h src/gcn_tile.h src/d1.h src/eyes.h src/d1vr.h
# Same-translation-unit tests retain only the offline functions they exercise.
build/check/button_picture_test build/check/http_body_test build/check/net_bind_test build/check/pass_merge_test build/check/direct_vsharp_test build/check/copy_spare_test build/check/draw_shortcuts_test build/check/render_guard_test build/check/shader_lookup_test build/check/shader_reuse_test build/check/shader_epoch_test: CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections
build/check/pass_merge_test build/check/direct_vsharp_test build/check/copy_spare_test build/check/draw_shortcuts_test: CHECK_LIBS := -pthread
# the flat loads take 40-bit pointers: the test's tables must lie low
build/check/direct_vsharp_test: CHECK_EXTRA += -fno-pie -no-pie
build/check/discord_test$(CHECK_SUFFIX): src/d1discord.c src/d1.h
build/check/discord_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread
build/check/code_poke_test$(CHECK_SUFFIX): src/detour.c src/trampoline.h src/d1.h
build/check/code_poke_test$(CHECK_SUFFIX): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
build/check/code_poke_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread
ifeq ($(CHECK_PLATFORM),windows)
build/check/code_poke_test.exe: CHECK_SOURCES := src/win32.c
endif
build/check/kernel_hle_test.exe: src/hle_kernel.c src/d1.h src/guest_time.h src/win32.c
build/check/kernel_hle_test.exe: CHECK_EXTRA := -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
build/check/kernel_hle_test.exe: CHECK_SOURCES := src/win32.c src/d1auto.c
build/check/render_guard_test: CHECK_SOURCES := src/detour.c src/d1auto.c
build/check/render_guard_test: CHECK_LIBS := -pthread -ldl
build/check/render_guard_test: src/loader.c src/d1guard.c src/detour.c src/d1.h
build/check/shader_reuse_test build/check/shader_epoch_test: CHECK_LIBS := -pthread
build/check/shader_reuse_test build/check/shader_epoch_test: src/render.c src/render_int.h src/d1.h
XLATE_TESTS := build/check/shader_reuse_test build/check/shader_epoch_test build/check/gcn_features_test$(CHECK_SUFFIX) build/check/gcn_image_test$(CHECK_SUFFIX) build/check/eye_trace_test$(CHECK_SUFFIX)
$(XLATE_TESTS): CHECK_SOURCES := $(TEST_XLATE)
$(XLATE_TESTS): src/eye_trace.h src/gcn.h src/gcn_translate.h src/spirv.h $(TEST_XLATE)
build/check/gcn_tile_test$(CHECK_SUFFIX): CHECK_EXTRA := -DGCN_TILE_REFERENCE
build/check/gcn_tile_test$(CHECK_SUFFIX): CHECK_SOURCES := src/gcn_tile.c
build/check/gcn_tile_test$(CHECK_SUFFIX): src/gcn_tile.c src/gcn_tile.h
# gcc 15 stops with an internal error (choose_baseaddr) on this one's realigned stack plus unwind tables (build-win.ps1)
build/check/win_compat_test.exe: CHECK_EXTRA := -fno-asynchronous-unwind-tables
build/check/udp_reset_test.exe: CHECK_SOURCES := src/win_net.c
build/check/udp_reset_test.exe: src/win_net.c src/win32/netcompat.h
build/check/rules_test$(CHECK_SUFFIX): src/d1rules.h
VR_TESTS := $(addprefix build/check/,$(addsuffix $(CHECK_SUFFIX),xr_screen_test xr_input_test vr_stereo_test vr_gun_test vr_carry_test vr_warp_test vr_effects_test vr_follow_test hud_test hud_parts_test body_test auto_test))
build/check/auto_test$(CHECK_SUFFIX): src/d1auto.c src/d1auto.h
$(VR_TESTS): src/d1vrcarry.c src/d1vrcarry.h src/d1carry.c src/d1carry.h src/ui.h src/d1vrgun.c src/d1vrgun.h src/d1xr.c src/d1xr.h src/d1xrinput.c src/d1xrinput.h src/d1vr.c src/d1vr.h src/d1vrpad.h src/d1vrroom.h src/d1vrscreen.h src/eyes.h src/vk_int.h src/d1.h
build/check/vr_warp_test$(CHECK_SUFFIX): src/d1interp.c src/d1mouse.c
build/check/vr_effects_test$(CHECK_SUFFIX): src/d1vrfx.c
build/check/hud_test$(CHECK_SUFFIX): src/d1hud.c src/d1hudparts.h src/ui.h
build/check/hud_parts_test$(CHECK_SUFFIX): src/d1hudparts.h
build/check/body_test$(CHECK_SUFFIX) build/check/body_ik_test$(CHECK_SUFFIX): src/d1body.c src/d1body.h src/d1bodyik.c src/d1bodyik.h tools/body_made_up.h
HOOK_TESTS := build/check/vr_effects_test$(CHECK_SUFFIX) build/check/hud_test$(CHECK_SUFFIX) build/check/body_test$(CHECK_SUFFIX)
$(HOOK_TESTS): tools/game_code.h src/detour.c src/trampoline.h
build/check/eyes_test$(CHECK_SUFFIX): src/eyes.h
# The renderer with a device of its own: it says SKIP where there is none that can draw two views at once.
EYES_VK := build/check/eyes_vktest$(CHECK_SUFFIX)
$(EYES_VK): src/eye_trace.h src/draw.c src/d1hudparts.h src/render.c src/d1vr.c src/drawq.c src/gcn_tile.c $(XLATE) src/eyes.h src/d1vr.h src/render_int.h src/vk_int.h src/tex_stage.h src/target_pick.h src/d1.h
$(EYES_VK): CHECK_SOURCES := src/render.c src/d1vr.c src/drawq.c src/gcn_tile.c $(XLATE)
$(EYES_VK): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables -Wno-unused-function -Wno-address
$(EYES_VK): CHECK_LIBS := -pthread -ldl
ifeq ($(CHECK_PLATFORM),windows)
$(EYES_VK): CHECK_SOURCES += src/win32.c
$(EYES_VK): CHECK_LIBS := -pthread
endif
$(VR_TESTS): CHECK_LIBS := -pthread
$(VR_TESTS): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections
$(HOOK_TESTS): CHECK_SOURCES := src/detour.c
build/check/vr_gun_test: CHECK_SOURCES := src/d1vr.c
build/check/vr_carry_test: CHECK_SOURCES := src/d1carry.c
build/check/xr_input_test: CHECK_SOURCES := src/d1carry.c
ifeq ($(CHECK_PLATFORM),windows)
$(VR_TESTS): CHECK_SOURCES := src/win32.c
build/check/vr_gun_test.exe: CHECK_SOURCES := src/d1vr.c src/win32.c
build/check/vr_carry_test.exe: CHECK_SOURCES := src/d1carry.c src/win32.c
build/check/xr_input_test.exe: CHECK_SOURCES := src/d1carry.c src/win32.c
$(VR_TESTS): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
$(HOOK_TESTS): CHECK_SOURCES := src/detour.c src/win32.c
endif
# the pictures of the controllers' buttons; vr_icons_test <file>.ppm draws them all
build/check/vr_icons_test$(CHECK_SUFFIX): src/d1prompts.c src/d1vrart.h src/d1vrpad.h src/d1xrinput.c src/d1xrinput.h src/d1vr.c src/d1vr.h src/d1.h src/settings.h
build/check/vr_icons_test$(CHECK_SUFFIX): CHECK_SOURCES := src/d1xrinput.c src/d1vr.c $(if $(filter windows,$(CHECK_PLATFORM)),src/win32.c)
build/check/vr_icons_test$(CHECK_SUFFIX): CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections $(if $(filter windows,$(CHECK_PLATFORM)),-fno-asynchronous-unwind-tables)
build/check/vr_icons_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread
# The hands and the weapons (src/d1carry.c): a made-up player and a stand-in for the game. D1_EBOOT=<your eboot.bin> also looks up the
# places src/d1carry_game.c uses in the executable. carry_session prints what the hands do, also for a recording.
build/check/carry_test$(CHECK_SUFFIX): tools/carry_play.h src/d1carry.c src/d1carry.h src/d1vr.h src/d1.h
build/check/carry_game_test$(CHECK_SUFFIX): src/d1carry_game.c src/d1carry.h src/d1vr.h src/d1.h
build/check/carry_game_test$(CHECK_SUFFIX): CHECK_LIBS := -pthread
ifeq ($(CHECK_PLATFORM),windows)
build/check/carry_game_test.exe: CHECK_SOURCES := src/win32.c
build/check/carry_game_test.exe: CHECK_EXTRA := -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-asynchronous-unwind-tables
endif
.PHONY: carry_session
carry_session: build/carry_session$(CHECK_SUFFIX)
build/carry_session$(CHECK_SUFFIX): tools/carry_session.c tools/carry_play.h src/d1carry.c src/d1carry.h src/d1vr.h src/d1.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CHECK_WIN_FLAGS) -o $@ $< -lm
build/check/net_bind_test: src/hle_net.c src/d1.h src/d1_moved.h
build/check/net_moved_test$(CHECK_SUFFIX): src/d1_moved.h
build/check/net_bind_test: CHECK_LIBS := -pthread -ldl
build/check/drawq_test: CHECK_LIBS := -pthread
build/check/drawq_test$(CHECK_SUFFIX): src/drawq.c src/drawq.h src/d1.h
build/check/settings_path_test: CHECK_SOURCES := src/settings.c
build/check/settings_path_test: src/settings.c src/settings.h
build/check/cvars_test: CHECK_SOURCES := src/settings.c
build/check/cvars_test: src/settings.c src/settings.h
build/check/fsr_test: CHECK_SOURCES := src/fsr.c src/spirv.c
build/check/fsr_test: CHECK_LIBS := -lvulkan
build/check/fsr_test: src/fsr.c src/spirv.c

build/check/%$(CHECK_SUFFIX): tools/%.c
	@mkdir -p build/check
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG $(CHECK_WIN_FLAGS) $(CHECK_EXTRA) -o $@ $< $(CHECK_SOURCES) $(CHECK_LIBS) $(CHECK_WIN_LIBS) -lm

# The mod runtime both games link (../mods/runtime): its objects, its headless host and its tests
# (make mods, and part of make check).
MOD_CFLAGS := -fPIE -O2 -g -std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -I$(MODS) -I$(QJS)
MOD_LIBS := -pthread -lm $(if $(filter linux,$(CHECK_PLATFORM)),-ldl)
MODRUN := build/mods/modrun$(CHECK_SUFFIX)
MODS_TEST := build/mods/mods_test$(CHECK_SUFFIX)

build/mods/quickjs.o: $(QJS)/quickjs-amalgam.c
	@mkdir -p build/mods
	$(CC) -fPIE -O2 -g -std=gnu11 -w -D_GNU_SOURCE -c -o $@ $<
build/mods/%.o: $(MODS)/%.c $(MODS)/d1mod.h $(MODS)/d1mod_os.h $(MODS)/d1mod_js.h
	@mkdir -p build/mods
	$(CC) $(MOD_CFLAGS) -c -o $@ $<
$(MODRUN): $(MODS)/tools/modrun.c $(MOD_OBJS)
	$(CC) $(MOD_CFLAGS) -o $@ $^ $(MOD_LIBS)
$(MODS_TEST): $(MODS)/tests/mods_test.c $(MODS)/d1mod_js.h $(MOD_OBJS)
	$(CC) $(MOD_CFLAGS) -o $@ $< $(MOD_OBJS) $(MOD_LIBS)

.PHONY: mods run-mods
mods: $(MODRUN)
run-mods: $(MODS_TEST) $(MODRUN)
	rm -rf build/mods/tmp
	./$(MODS_TEST) ../mods build/mods/tmp src/settings.c
	./$(MODRUN) ../mods/chat ../mods/chat/events.txt > build/mods/chat-session.txt
check: run-mods
