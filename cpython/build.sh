#!/bin/bash
# Step 1: cross-compile CPython as a static library for the PS4.
set -euo pipefail
VER=3.15.3
T="$OO_PS4_TOOLCHAIN"
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$HERE/work"; OUT="$HERE/out"
rm -rf "$WORK" "$OUT"; mkdir -p "$WORK" "$OUT"
curl -fsSL "https://www.python.org/ftp/python/$VER/Python-$VER.tgz" | tar -xz -C "$WORK"

# Compiler wrapper: configure needs one command that can also link.
cat > "$WORK/ps4-cc" <<EOF
#!/bin/bash
flags=(--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -isysroot "$T" -isystem "$T/include")
for a in "\$@"; do
  case "\$a" in -c|-E|-S|--version|-v|-V|-qversion|-print*|-dump*) exec clang "\${flags[@]}" "\$@";; esac
done
exec clang "\${flags[@]}" -nostdlib -fuse-ld=lld -Wl,-m,elf_x86_64 -pie \\
  -Wl,--script,"$T/link.x" -Wl,--eh-frame-hdr -L"$T/lib" "$T/lib/crt1.o" "\$@" -lc -lkernel
EOF
chmod +x "$WORK/ps4-cc"

cd "$WORK/Python-$VER"
./configure --host=x86_64-pc-linux-musl --build=x86_64-pc-linux-gnu \
  --with-build-python="$(command -v python3)" \
  --disable-shared --disable-ipv6 --disable-test-modules --without-ensurepip \
  --with-libm= --with-libc= \
  CC="$WORK/ps4-cc" AR=llvm-ar RANLIB=llvm-ranlib READELF=llvm-readelf \
  MODULE_BUILDTYPE=static \
  ac_cv_file__dev_ptmx=no ac_cv_file__dev_ptc=no ac_cv_buggy_getaddrinfo=no
make -j"$(nproc)" "libpython${VER%.*}.a"

cp "libpython${VER%.*}.a" pyconfig.h "$OUT/"
cp -r Include "$OUT/include"
(cd Lib && zip -qr "$OUT/stdlib.zip" . -x 'test/*' '*/__pycache__/*')
echo "CPython $VER built"
