CXX      := clang++
OBJCXX   := clang++
CXXFLAGS := -std=c++20 -O3 -Wall -Wextra -Wno-deprecated-declarations -DACCELERATE_NEW_LAPACK
FRAMEWORKS_CORE := -framework Accelerate

BUILD_DIR := build
CORE_SRCS := src/core/Mesh3D.cpp src/core/FemSolver.cpp src/core/RealTimeSynth.cpp
CORE_OBJS := $(patsubst src/core/%.cpp,$(BUILD_DIR)/%.o,$(CORE_SRCS))

.PHONY: all dirs core test cli au studio clean install-au

all: dirs test cli au studio

dirs:
	@mkdir -p $(BUILD_DIR) renders samples

$(BUILD_DIR)/%.o: src/core/%.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/formantforge_tests: $(CORE_OBJS) tests/test_physics.cpp
	$(CXX) $(CXXFLAGS) $(CORE_OBJS) tests/test_physics.cpp $(FRAMEWORKS_CORE) -o $@

test: dirs $(BUILD_DIR)/formantforge_tests
	./$(BUILD_DIR)/formantforge_tests

$(BUILD_DIR)/formantforge_cli: $(CORE_OBJS) src/cli/main.cpp
	$(CXX) $(CXXFLAGS) $(CORE_OBJS) src/cli/main.cpp $(FRAMEWORKS_CORE) -o $@

cli: dirs $(BUILD_DIR)/formantforge_cli

# Native macOS Audio Unit v2 Instrument (.component)
AU_BUNDLE := $(BUILD_DIR)/FormantForge.component
AU_BIN    := $(AU_BUNDLE)/Contents/MacOS/FormantForge
au: dirs $(CORE_OBJS) src/au/FormantForgeAU.mm src/au/Info.plist
	@mkdir -p $(AU_BUNDLE)/Contents/MacOS
	$(OBJCXX) $(CXXFLAGS) -bundle -fobjc-arc \
		$(CORE_OBJS) src/au/FormantForgeAU.mm \
		-framework Accelerate -framework AudioToolbox -framework AudioUnit -framework CoreAudio -framework CoreFoundation -framework Foundation \
		-o $(AU_BIN)
	cp src/au/Info.plist $(AU_BUNDLE)/Contents/Info.plist
	codesign --force --deep --sign - $(AU_BUNDLE) 2>/dev/null || true
	@echo "Built Audio Unit plugin: $(AU_BUNDLE)"

install-au: au
	@mkdir -p ~/Library/Audio/Plug-Ins/Components
	rm -rf ~/Library/Audio/Plug-Ins/Components/FormantForge.component
	cp -R $(AU_BUNDLE) ~/Library/Audio/Plug-Ins/Components/FormantForge.component
	@echo "Installed to ~/Library/Audio/Plug-Ins/Components/FormantForge.component"

# Standalone Interactive 3D Studio App (.app)
APP_BUNDLE := $(BUILD_DIR)/FormantForgeStudio.app
APP_BIN    := $(APP_BUNDLE)/Contents/MacOS/FormantForgeStudio
studio: dirs $(CORE_OBJS) src/studio/StudioApp.mm src/studio/Info.plist src/studio/ui.html
	@mkdir -p $(APP_BUNDLE)/Contents/MacOS $(APP_BUNDLE)/Contents/Resources
	$(OBJCXX) $(CXXFLAGS) -fobjc-arc \
		$(CORE_OBJS) src/studio/StudioApp.mm \
		-framework Accelerate -framework AudioToolbox -framework AudioUnit -framework CoreAudio -framework Cocoa -framework WebKit -framework Foundation \
		-o $(APP_BIN)
	cp src/studio/Info.plist $(APP_BUNDLE)/Contents/Info.plist
	cp src/studio/ui.html $(APP_BUNDLE)/Contents/Resources/ui.html
	codesign --force --deep --sign - $(APP_BUNDLE) 2>/dev/null || true
	@echo "Built Studio App: $(APP_BUNDLE)"

clean:
	rm -rf $(BUILD_DIR)
