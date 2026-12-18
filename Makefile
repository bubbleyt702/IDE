# IDE - native PlayStation 4 application using SDL2
TITLE := IDE
VERSION ?= 01.00
TITLE_ID := ORBI00001
CONTENT_ID := IV0000-ORBI00001_00-IDE0000000000000

TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
PKGDIR := $(TOOLCHAIN)/bin/linux
INTDIR := build/ide
PKG := $(CONTENT_ID).pkg
CPYTHON_LIB := build/cpython/libpython3.15.a

CXX := clang++
LD := ld.lld

# SDL2 follows the official OpenOrbis SDL2 sample link set.
LIBS := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lSceAudioOut -lScePad -lSceSysmodule -lSceKeyboard -lSceFreeType -lSDL2 -lSceLibcInternal -lSceNet -lm
CXXFLAGS := --target=x86_64-pc-freebsd12-elf -D__ORBIS__ -DPS4 -fshort-wchar -fPIC -funwind-tables -c -O2 \
            -isysroot $(TOOLCHAIN) \
            -isystem $(TOOLCHAIN)/include \
            -isystem $(TOOLCHAIN)/include/c++/v1 \
            -I$(CURDIR)/build/cpython/include
LDFLAGS := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr \
           -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

SOURCES := $(wildcard src/*.cpp)
OBJECTS := $(patsubst src/%.cpp,$(INTDIR)/%.o,$(SOURCES))
MODULES := sce_module/libc.prx sce_module/libSceFios2.prx
PYTHON_FILES := $(shell find python -type f -print 2>/dev/null | sort)
PACKAGE_FILES := eboot.bin sce_sys/param.sfo sce_sys/icon0.png assets/fonts/font.ttf \
                 sce_sys/about/right.sprx $(MODULES)

.PHONY: all clean check-toolchain

all: $(PKG)

check-toolchain:
	@test -n "$(TOOLCHAIN)" || (echo "OO_PS4_TOOLCHAIN is not set."; exit 1)
	@test -f "$(TOOLCHAIN)/link.x" || (echo "OpenOrbis link.x was not found."; exit 1)
	@test -f "$(TOOLCHAIN)/lib/crt1.o" || (echo "OpenOrbis crt1.o was not found."; exit 1)
	@test -s "$(TOOLCHAIN)/lib/libSDL2.a" || (echo "OpenOrbis SDL2 static library was not found."; exit 1)
	@test -s "$(TOOLCHAIN)/include/SDL2/SDL.h" || (echo "OpenOrbis SDL2 headers were not found."; exit 1)
	@test -s "$(CPYTHON_LIB)" || (echo "CPython 3.15.3 static library was not built."; exit 1)
	@test -x "$(PKGDIR)/create-fself" || (echo "create-fself was not found."; exit 1)
	@test -x "$(PKGDIR)/create-gp4" || (echo "create-gp4 was not found."; exit 1)
	@test -x "$(PKGDIR)/PkgTool.Core" || (echo "PkgTool.Core was not found."; exit 1)
	@command -v "$(CXX)" >/dev/null || (echo "clang++ was not found."; exit 1)
	@command -v "$(LD)" >/dev/null || (echo "ld.lld was not found."; exit 1)

$(INTDIR):
	mkdir -p $(INTDIR)

$(INTDIR)/%.o: src/%.cpp | $(INTDIR) check-toolchain
	$(CXX) $(CXXFLAGS) -o $@ $<

eboot.bin: $(OBJECTS) $(CPYTHON_LIB) | check-toolchain
	$(LD) $(OBJECTS) $(CPYTHON_LIB) -o $(INTDIR)/IDE.elf $(LDFLAGS)
	$(PKGDIR)/create-fself -in=$(INTDIR)/IDE.elf -out=$(INTDIR)/IDE.oelf --eboot "eboot.bin" --paid 0x3800000000000011
	test -s eboot.bin
	rm -f $(INTDIR)/IDE.oelf

sce_sys/param.sfo: Makefile | check-toolchain
	mkdir -p sce_sys
	$(PKGDIR)/PkgTool.Core sfo_new $@
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(PKGDIR)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

pkg.gp4: $(PACKAGE_FILES) $(PYTHON_FILES) scripts/create-gp4.py | check-toolchain
	python3 scripts/create-gp4.py --output $@ --content-id=$(CONTENT_ID) --files $(PACKAGE_FILES) --include-dir python
	test -s $@

$(PKG): pkg.gp4
	$(PKGDIR)/PkgTool.Core pkg_build $< .
	test -s $@

clean:
	rm -rf $(INTDIR) eboot.bin pkg.gp4 sce_sys/param.sfo *.pkg
