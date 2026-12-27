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
# -fshort-wchar: the toolchain headers define a 16-bit wchar_t.
# -U__FreeBSD__: the headers are not FreeBSD's, so skip FreeBSD-only code.
# -Dd_ino=d_fileno: struct dirent uses the BSD field name.
cat > "$WORK/ps4-cc" <<EOF
#!/bin/bash
flags=(--target=x86_64-pc-freebsd12-elf -U__FreeBSD__ -Dd_ino=d_fileno -fPIC -funwind-tables -fshort-wchar -isysroot "$T" -isystem "$T/include")
for a in "\$@"; do
  case "\$a" in -c|-E|-S|--version|-v|-V|-qversion|-print*|-dump*) exec clang "\${flags[@]}" "\$@";; esac
done
exec clang "\${flags[@]}" -nostdlib -fuse-ld=lld -Wl,-m,elf_x86_64 -pie \\
  -Wl,--script,"$T/link.x" -Wl,--eh-frame-hdr -L"$T/lib" "$T/lib/crt1.o" "\$@" -lc -lkernel
EOF
chmod +x "$WORK/ps4-cc"

# Modules that need libraries or OS features the PS4 build does not have yet.
skip=()
for m in zlib _bz2 _lzma _zstd readline _ctypes _uuid _sqlite3 _ssl _hashlib \
         _curses _curses_panel _dbm _gdbm _tkinter syslog grp pwd resource termios \
         _posixshmem _multiprocessing _socket mmap fcntl; do
  skip+=("py_cv_module_$m=n/a")
done

# Functions that link but are missing, or declared differently, in the headers.
for f in explicit_bzero pthread_getname_np pthread_set_name_np sysctlbyname \
         sendfile chflags; do
  skip+=("ac_cv_func_$f=no")
done
# stropts.h declares ioctl differently from the rest of the toolchain.
skip+=(ac_cv_have_chflags=no ac_cv_header_stropts_h=no)

cd "$WORK/Python-$VER"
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
  grep -E 'error:' "$WORK/make.log" | sed "s|$WORK/Python-$VER/||" | sort -u | head -60
  cp "$WORK/make.log" "$WORK/Python-$VER/config.log" "$OUT/"
  exit 1
fi

cp "libpython${VER%.*}.a" pyconfig.h "$OUT/"
cp -r Include "$OUT/include"
(cd Lib && zip -qr "$OUT/stdlib.zip" . -x 'test/*' '*/__pycache__/*')
echo "CPython $VER built"
