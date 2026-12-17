# IDE - OpenOrbis PS4 native application bootstrap
# Requires OO_PS4_TOOLCHAIN to point to an installed OpenOrbis toolchain.

TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
PROJDIR   := src
BUILDDIR  := build
TARGET    := eboot.bin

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
ELF     := $(BUILDDIR)/IDE.elf

.PHONY: all clean check-toolchain

all: $(TARGET)

check-toolchain:
	@test -x "$(TOOLCHAIN)/bin/$(CDIR)/create-fself" || (echo "OpenOrbis create-fself was not found."; exit 1)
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

clean:
	rm -rf $(BUILDDIR) $(TARGET)
