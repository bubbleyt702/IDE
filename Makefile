# IDE - OpenOrbis PS4 native application
# Builds a fake SELF and packages it as an installable homebrew PKG.

TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
PROJDIR   := src
BUILDDIR  := build
ELF       := $(BUILDDIR)/IDE.elf
TARGET    := eboot.bin
PKG       := IV0000-IDE000001_00-IDE0000000000000.pkg
TITLE     := IDE
VERSION   := 0.1
TITLE_ID  := IDE000001
CONTENT_ID := IV0000-IDE000001_00-IDE0000000000000

ifeq ($(strip $(TOOLCHAIN)),)
$(error OO_PS4_TOOLCHAIN is not set. Point it to your OpenOrbis toolchain directory.)
endif

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
    CXX  := clang++
    LD   := ld.lld
    CDIR := linux
else ifeq ($(UNAME_S),Darwin)
    CXX  := /usr/local/opt/llvm/bin/clang++
    LD   := /usr/local/opt/llvm/bin/ld.lld
    CDIR := macos
else
    $(error Unsupported build host: $(UNAME_S))
endif

CXXFLAGS := --target=x86_64-pc-freebsd12-elf -std=c++17 -fPIC -funwind-tables -c \
            -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include \
            -isystem $(TOOLCHAIN)/include/c++/v1

LDFLAGS := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr \
           -L$(TOOLCHAIN)/lib -lc -lkernel -lc++ $(TOOLCHAIN)/lib/crt1.o

SOURCES := $(wildcard $(PROJDIR)/*.cpp)
OBJECTS := $(patsubst $(PROJDIR)/%.cpp,$(BUILDDIR)/%.o,$(SOURCES))

.PHONY: all clean check-toolchain

all: $(PKG)

check-toolchain:
	@test -x "$(TOOLCHAIN)/bin/$(CDIR)/create-fself" || (echo "OpenOrbis create-fself was not found."; exit 1)
	@test -x "$(TOOLCHAIN)/bin/$(CDIR)/create-gp4" || (echo "OpenOrbis create-gp4 was not found."; exit 1)
	@test -x "$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core" || (echo "PkgTool.Core was not found."; exit 1)
	@test -f "$(TOOLCHAIN)/link.x" || (echo "OpenOrbis linker script was not found."; exit 1)
	@test -f "$(TOOLCHAIN)/lib/crt1.o" || (echo "OpenOrbis crt1.o was not found."; exit 1)
	@command -v "$(CXX)" >/dev/null || (echo "clang++ was not found in PATH."; exit 1)
	@command -v "$(LD)" >/dev/null || (echo "ld.lld was not found in PATH."; exit 1)

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

$(BUILDDIR)/%.o: $(PROJDIR)/%.cpp | $(BUILDDIR) check-toolchain
	$(CXX) $(CXXFLAGS) -o $@ $<

$(ELF): $(OBJECTS)
	$(LD) $(OBJECTS) -o $@ $(LDFLAGS)

$(TARGET): $(ELF)
	$(TOOLCHAIN)/bin/$(CDIR)/create-fself -in=$(ELF) -out=$(TARGET) --eboot "eboot.bin" --paid 0x3800000000000011

sce_sys/param.sfo: Makefile | check-toolchain
	mkdir -p sce_sys
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_new $@
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

pkg.gp4: $(TARGET) sce_sys/param.sfo | check-toolchain
	$(TOOLCHAIN)/bin/$(CDIR)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$^"

$(PKG): pkg.gp4
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core pkg_build $< .

clean:
	rm -rf $(BUILDDIR) $(TARGET) $(PKG) pkg.gp4 sce_sys/param.sfo
