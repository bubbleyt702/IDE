#!/bin/bash
# Step 1: cross-compile CPython as a static library for the PS4.
set -euo pipefail
VER=3.15.3
T="$OO_PS4_TOOLCHAIN"
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$HERE/work"; OUT="$HERE/out"
rm -rf "$WORK" "$OUT"; mkdir -p "$WORK/shim" "$OUT"
curl -fsSL "https://www.python.org/ftp/python/$VER/Python-$VER.tgz" | tar -xz -C "$WORK"

# The toolchain's stropts.h redeclares ioctl with a different type.
# An empty header placed first on the include path hides it.
: > "$WORK/shim/stropts.h"

# Compiler wrapper: configure needs one command that can also link.
# -fshort-wchar: the toolchain headers define a 16-bit wchar_t.
# -U__FreeBSD__: the headers are not FreeBSD's, so skip FreeBSD-only code.
cat > "$WORK/ps4-cc" <<EOF
#!/bin/bash
flags=(--target=x86_64-pc-freebsd12-elf -U__FreeBSD__ -fPIC -funwind-tables -fshort-wchar -isysroot "$T" -isystem "$WORK/shim" -isystem "$T/include")
for a in "\$@"; do
  case "\$a" in -c|-E|-S|--version|-v|-V|-qversion|-print*|-dump*) exec clang "\${flags[@]}" "\$@";; esac
done
exec clang "\${flags[@]}" -nostdlib -fuse-ld=lld -Wl,-m,elf_x86_64 -pie \\
  -Wl,--script,"$T/link.x" -Wl,--eh-frame-hdr -L"$T/lib" "$T/lib/crt1.o" "\$@" -lc -lkernel
EOF
chmod +x "$WORK/ps4-cc"

# Modules that need libraries or OS features the PS4 build does not have yet.\n# The bundled hash and Expat extensions also require HACL/Expat objects that\n# are not included in this cross-build's libpython archive.
skip=()
for m in zlib _bz2 _lzma _zstd readline _ctypes _uuid _sqlite3 _ssl _hashlib \
         _curses _curses_panel _dbm _gdbm _tkinter syslog grp pwd resource termios \
         _posixshmem _multiprocessing _socket mmap fcntl \
         _blake2 _hmac _md5 _sha1 _sha2 _sha3 pyexpat; do
  skip+=("py_cv_module_$m=n/a")
done

# Functions that link but are missing, or declared differently, in the headers.
for f in explicit_bzero pthread_getname_np pthread_set_name_np sysctlbyname \
         sendfile chflags; do
  skip+=("ac_cv_func_$f=no")
done
skip+=(ac_cv_have_chflags=no ac_cv_header_stropts_h=no)

cd "$WORK/Python-$VER"
# struct dirent has no d_ino here, so os.scandir reports inode 0.
sed -i 's/direntp->d_ino/0/g' Modules/posixmodule.c

# PKG_CONFIG=false stops configure picking up the build machine's libraries.
./configure --host=x86_64-pc-linux-musl --build=x86_64-pc-linux-gnu \
  --with-build-python="$(command -v python3)" \
  --disable-shared --disable-ipv6 --disable-test-modules --without-ensurepip \
  --without-mimalloc --with-libm= --with-libc= \
  CC="$WORK/ps4-cc" AR=llvm-ar RANLIB=llvm-ranlib READELF=llvm-readelf \
  PKG_CONFIG=false MODULE_BUILDTYPE=static "${skip[@]}" \
  ac_cv_file__dev_ptmx=no ac_cv_file__dev_ptc=no ac_cv_buggy_getaddrinfo=no

# -k keeps going after an error, so one run lists every problem.
if ! make -k -j"$(nproc)" "libpython${VER%.*}.a" > "$WORK/make.log" 2>&1; then
  echo "===== ERRORS ====="
  # Include the lines around each error: they name the file that caused it.
  grep -B4 -A2 -E 'error:' "$WORK/make.log" | grep -vE 'ps4-cc -c' | sed "s|$WORK/Python-$VER/||" | head -60
  cp "$WORK/make.log" "$WORK/Python-$VER/config.log" "$OUT/"
  exit 1
fi

cp "libpython${VER%.*}.a" pyconfig.h "$OUT/"
cp -r Include "$OUT/include"
(cd Lib && zip -qr "$OUT/stdlib.zip" . -x 'test/*' '*/__pycache__/*')
echo "CPython $VER built"
