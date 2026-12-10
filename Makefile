
ifeq ($(shell type cygpath > /dev/null && echo true),true)
FIXPATH = cygpath -ma
else
FIXPATH = realpath
endif

# Detect OS and set default PRESET accordingly
ifeq ($(OS),Windows_NT)
	PRESET?=x64-windows
else
	UNAME_S := $(shell uname -s)
	ifeq ($(UNAME_S),Linux)
		PRESET?=x64-linux
	else ifeq ($(UNAME_S),Darwin)
		ifeq ($(shell uname -m),arm64)
			PRESET?=arm64-macos
		else
			PRESET?=x64-macos
		endif
	else
		PRESET?=x64-windows
	endif
endif

BUILD_TYPE?=Release
CMAKEOPT?=
INSTALL_PREFIX?=install

export BUILD_TYPE

BUILD_PATH=$(shell cmake --preset $(PRESET) -N | grep BUILD_DIR | sed 's/.*BUILD_DIR="\(.*\)"/\1/')

.PHONY: build  prebuild

all: build

# cmake 処理実行
# CMAKEOPT で引数定義追加
prebuild:
	cmake --preset $(PRESET) $(CMAKEOPT)

# ビルド実行
build:
	cmake --build $(BUILD_PATH) --config $(BUILD_TYPE)

clean:
	cmake --build $(BUILD_PATH) --config $(BUILD_TYPE) --target clean

install:
	cmake --install $(BUILD_PATH) --config $(BUILD_TYPE) --prefix $(INSTALL_PREFIX)


ifeq (windows,$(findstring windows,$(PRESET)))

EXEFILE=$(BUILD_PATH)/$(BUILD_TYPE)/jsengine.exe

$(EXEFILE): build

run: $(EXEFILE)
	$(EXEFILE)

# リリース zip を作る (exe + dll + data + samples + README.md + manual*.js + docs/pocketjs_guide.md)。
# VERSION=1.2.3 で版を明示可能 (省略時は VERSION ファイル → git describe → "dev")。
# 例: make package VERSION=1.0.0
package: $(EXEFILE)
	pwsh -NoProfile -File tools/package_win.ps1 -Version "$(VERSION)" -Config $(BUILD_TYPE) -BuildDir "$(BUILD_PATH)"

.PHONY: run package

else

# Linux / macOS
EXEFILE=$(BUILD_PATH)/$(BUILD_TYPE)/jsengine

$(EXEFILE): build

run: $(EXEFILE)
	$(EXEFILE)

.PHONY: run

endif

# バージョンを一括更新 (VERSION ファイル + vcpkg.json)。 CMakeLists は VERSION を読む。
# 例: make bump VERSION=0.2.0
bump:
	pwsh -NoProfile -File tools/bump_version.ps1 -Version "$(VERSION)"

.PHONY: bump
