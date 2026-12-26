#!/bin/bash
set -euo pipefail
T="$OO_PS4_TOOLCHAIN"; B="$T/bin/linux"; S="$T/samples/hello_world"
ID=IV0000-IDEE00001_00-IDE0000000000000
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
chmod +x "$B"/*
rm -rf build && mkdir -p build/sce_sys/about build/sce_module
# Public-domain bitmap font, pinned to one commit.
curl -fsSL -o build/font8x8_basic.h \
  https://raw.githubusercontent.com/dhepper/font8x8/8e279d2d864e79128e96188a6b9526cfa3fbfef9/font8x8_basic.h
clang --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -Wall -Wextra -Werror \
  -Wno-constant-conversion -Ibuild \
  -isysroot "$T" -isystem "$T/include" -c src/main.c -o build/main.o
ld.lld -m elf_x86_64 -pie --script "$T/link.x" --eh-frame-hdr -L"$T/lib" \
  -o build/ide.elf "$T/lib/crt1.o" build/main.o -lc -lkernel -lSceVideoOut -lSceSystemService \
  -lSceUserService -lScePad
cp "$S/sce_sys/about/right.sprx" build/sce_sys/about/
cp "$S/sce_sys/icon0.png" build/sce_sys/
cp "$S"/sce_module/* build/sce_module/
cd build
"$B/create-fself" -in=ide.elf -out=ide.oelf --eboot eboot.bin --paid 0x3800000000000011
P="$B/PkgTool.Core"; F=sce_sys/param.sfo
"$P" sfo_new $F
set_int() { "$P" sfo_setentry $F "$1" --type Integer --maxsize 4 --value "$2"; }
set_str() { "$P" sfo_setentry $F "$1" --type Utf8 --maxsize "$2" --value "$3"; }
set_int APP_TYPE 1; set_int ATTRIBUTE 0; set_int DOWNLOAD_DATA_SIZE 0; set_int SYSTEM_VER 0
set_str APP_VER 8 01.00; set_str VERSION 8 01.00; set_str CATEGORY 4 gd
set_str CONTENT_ID 48 $ID; set_str TITLE_ID 12 IDEE00001; set_str TITLE 128 IDE
"$B/create-gp4" -out pkg.gp4 --content-id=$ID \
  --files "eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png $(echo sce_module/*)"
"$P" pkg_build pkg.gp4 .
