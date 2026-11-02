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

$(BUILD)/hd_gpu.o: src/hd_gpu.c src/hd_gpu.h src/render_view.h $(BUILD)/shaders_embedded.h | $(BUILD)
$(BUILD)/native_render.o: src/native_render.c src/native_render.h src/hd_gpu.h src/render_view.h | $(BUILD)

NATIVE_OBJECTS += $(BUILD)/hd_gpu.o
$(BUILD)/marble-hd: $(BUILD)/hd_gpu.o

.PHONY: render-dist

render-dist: dist-core $(SHADER_SPVS)
	mkdir -p $(DIST_ROOT)/shaders
	cp -f $(SHADER_SPVS) $(DIST_ROOT)/shaders/

dist: render-dist
