# Short names for the scripts in Scripts/. `make` alone lists the targets.
#   make run MAP=Sella      game without editor on one world (default: menu)
#   make test TESTS=Wattlands.Hud
#   make check MAPS="Sella Stelvio"
#   make content MAPS=Sella
#   make demovideo [DEMO_LANG=en] [CLIPS="City Jungle"]   -> Saved/Demo/wattlands-demo-v<version>-<lang>.mp4
# Windows: only `make release` (build, chunked cook, packs to Dist\Content\windows, Windows installer) / `make test`
# (GNU make, e.g. `winget install GnuWin32.Make`); the rest is Mac.
UE    ?= $(or $(UE_ROOT),/Users/Shared/Epic Games/UE_5.9)
EDITOR = "$(UE)/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
PROJECT = "$(CURDIR)/Wattlands.uproject"
MAP   ?= Menu
TESTS ?= Wattlands
MAPS  ?=
PS     = powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/windows.ps1

ifeq ($(OS),Windows_NT)
# cmd has no awk/tr; the project version from the ini via PowerShell (powershell, not pwsh: 5.1 is on every Windows)
VERSION = $(shell powershell -NoProfile -Command "(Select-String -Path Config\DefaultGame.ini -Pattern '^ProjectVersion=' | Select-Object -First 1).Line -replace '^ProjectVersion=','' -replace '[;\#].*$$',''")
else
VERSION = $(shell awk -F= '/^ProjectVersion=/{print $$2}' Config/DefaultGame.ini | tr -d ' \r')
endif

.PHONY: help build run editor test py check content release release-mac release-win clean sourcearchive demovideo

help:
	@sed -n '2,8p' Makefile | cut -c3-
	@echo "targets: build run editor test py check content release release-mac release-win clean sourcearchive demovideo"

# Build output only. Kept: RawAssets/ (downloads), Content/ (hours of build_all.sh), Saved/ profile,
# rides and logs, Dist/ videos.
clean:
	@! pgrep -x UnrealEditor >/dev/null || { echo "clean: an UnrealEditor is running, close it first" >&2; exit 1; }
	rm -rf Binaries Intermediate DerivedDataCache Saved/StagedBuilds Saved/Cooked Dist/Mac Dist/dmg Dist/Windows Dist/.wattlands-*.dmg Dist/Wattlands.notarize.entitlements Dist/wattlands-*.zip Dist/wattlands-*.dmg Dist/wattlands-*-setup.exe

# Committed state (HEAD) plus Content/ for building on Windows (Docs/aufbau-windows.md, sections 2-4).
sourcearchive:
	@git diff --quiet HEAD || echo "sourcearchive: note, uncommitted changes are not included (HEAD only)" >&2
	@test -d Content/Maps || { echo "sourcearchive: Content/ missing, run make content first" >&2; exit 1; }
	mkdir -p Dist
	rm -f Dist/wattlands-$(VERSION)-src.zip.tmp
	git archive --format=zip -o Dist/wattlands-$(VERSION)-src.zip.tmp HEAD
# bsdtar with a UTF-8 locale, not zip: macOS zip does not mark names as UTF-8, Windows then garbles the Cyrillic
# texture names of Fab/Models/boat_motor and the cook misses them
	LC_ALL=en_US.UTF-8 bsdtar --format zip --exclude .DS_Store -cf Dist/wattlands-$(VERSION)-src.zip.part \
		@Dist/wattlands-$(VERSION)-src.zip.tmp Content $(wildcard Plugins/Worlds/*/Content)
	rm -f Dist/wattlands-$(VERSION)-src.zip.tmp
	mv -f Dist/wattlands-$(VERSION)-src.zip.part Dist/wattlands-$(VERSION)-src.zip
	@echo "Dist/wattlands-$(VERSION)-src.zip"

build:
	"$(UE)/Engine/Build/BatchFiles/Mac/Build.sh" WattlandsEditor Mac Development -project=$(PROJECT)

run: build
	$(EDITOR) $(PROJECT) $(shell python3 -I Scripts/world_path.py map $(MAP)) -game -DisablePython -windowed -ResX=1600 -ResY=900

editor: build
	$(EDITOR) $(PROJECT) &

ifeq ($(OS),Windows_NT)
test:
	$(PS) check -Tests $(TESTS)
release: release-win
else
test:
	./Scripts/check.sh --fast --tests $(TESTS)
release: release-mac
endif

py:
	./Scripts/check.sh --py

check:
	./Scripts/check.sh $(MAPS)

content:
	WL_MAPS=$(shell echo $(MAPS) | tr ' ' ',') ./Scripts/build_all.sh

demovideo:
	DEMO_LANG="$(or $(DEMO_LANG),de)" CLIPS="$(CLIPS)" ./Scripts/make_demo_video.sh

release-mac:
	./Scripts/package_mac.sh

# UE cannot cross-compile Win64 from a Mac: run this on the Windows machine.
release-win:
ifeq ($(OS),Windows_NT)
	$(PS) package
else
	@echo "release-win: run 'make release' on Windows (Scripts/windows.ps1 package); UE builds Win64 only there" >&2; exit 1
endif
