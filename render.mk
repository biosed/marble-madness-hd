# Renderer build fragment (Antigravity-owned, included by Makefile).

GLSLC ?= glslc
PYTHON ?= python3

CPPFLAGS += -I$(BUILD)

SHADER_NAMES := \
	shadow.vert shadow.frag \
	course.vert course.frag \
	marble.vert marble.frag \
	post.vert post.frag \
	ui.vert ui.frag

SHADER_SPVS := $(patsubst %,$(BUILD)/shaders/%.spv,$(SHADER_NAMES))
RENDER_DIST_SHADERS := $(SHADER_SPVS)
RENDER_DIST_ASSETS := $(wildcard assets/hd/*.png assets/hd/*.bmp)

$(BUILD)/shaders:
	mkdir -p $@

$(BUILD)/shaders/%.spv: shaders/% | $(BUILD)/shaders
	$(GLSLC) $< -o $@

$(BUILD)/shaders_embedded.h: tools/pack_shaders.py $(SHADER_SPVS)
	$(PYTHON) tools/pack_shaders.py $@ $(SHADER_SPVS)

$(BUILD)/hd_gpu.o: src/hd_gpu.c src/hd_gpu.h src/render_view.h \
		src/screen_basis.h $(BUILD)/shaders_embedded.h | $(BUILD)
$(BUILD)/native_render.o: src/native_render.c src/native_render.h src/hd_gpu.h src/render_view.h | $(BUILD)

NATIVE_OBJECTS += $(BUILD)/hd_gpu.o
$(BUILD)/marble-hd: $(BUILD)/hd_gpu.o

HD_GPU_OVERLAY_TEST_OBJECTS := $(BUILD)/hd_gpu_overlay_test.o \
	$(BUILD)/hd_gpu.o $(BUILD)/native_game.o $(BUILD)/levels.o \
	$(BUILD)/levels_beginner_intermediate.o $(BUILD)/levels_aerial_silly.o \
	$(BUILD)/levels_ultimate.o $(BUILD)/levels_arcade_preview.o \
	$(BUILD)/native_course_arcade_preview_practice.o \
	$(BUILD)/native_course_arcade_preview_beginner.o \
	$(BUILD)/native_course.o \
	$(BUILD)/native_course_dynamic.o $(BUILD)/arcade_physics.o

$(BUILD)/hd_gpu_overlay_test.o: tests/hd_gpu_overlay_test.c \
		src/hd_gpu.h src/render_view.h src/native_game.h \
		src/levels_arcade_preview.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/hd-gpu-overlay-test: $(HD_GPU_OVERLAY_TEST_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

.PHONY: render-overlay-check
check: render-overlay-check
render-overlay-check: $(BUILD)/hd-gpu-overlay-test
	$(BUILD)/hd-gpu-overlay-test

.PHONY: render-dist

render-dist: dist-core $(SHADER_SPVS)
	mkdir -p $(DIST_ROOT)/shaders
	cp -f $(SHADER_SPVS) $(DIST_ROOT)/shaders/

dist: render-dist
