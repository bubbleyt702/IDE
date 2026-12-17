#!/usr/bin/env bash
set -euo pipefail

PYTHON_VERSION="3.15.3"
PYTHON_SHA256="56662f9aa410e0477977b21dcda5f81884e5e0083c915e7259d2f4ccde4fb1a8"
WORK_DIR="${GITHUB_WORKSPACE:-$(pwd)}/build/cpython-work"
SOURCE_DIR="$WORK_DIR/Python-$PYTHON_VERSION"
HOST_DIR="$WORK_DIR/host"
TARGET_DIR="$WORK_DIR/ps4"
ARCHIVE="$WORK_DIR/Python-$PYTHON_VERSION.tar.xz"

: "${OO_PS4_TOOLCHAIN:?OO_PS4_TOOLCHAIN is required}"
mkdir -p "$WORK_DIR"

if [ ! -s "$ARCHIVE" ]; then
  curl -fL --retry 3 "https://www.python.org/ftp/python/$PYTHON_VERSION/Python-$PYTHON_VERSION.tar.xz" -o "$ARCHIVE"
fi
echo "$PYTHON_SHA256  $ARCHIVE" | sha256sum --check

if [ ! -f "$SOURCE_DIR/configure" ]; then
  tar -xJf "$ARCHIVE" -C "$WORK_DIR"
fi

# CPython's cross-build system requires a build-host interpreter of the
# same Python release as the target interpreter.
if [ ! -x "$HOST_DIR/python" ]; then
  mkdir -p "$HOST_DIR"
  cd "$HOST_DIR"
  "$SOURCE_DIR/configure" --without-ensurepip --disable-shared \
    --without-readline --without-tkinter --without-curses \
    --without-sqlite3 --without-ssl --without-bz2 --without-lzma \
    --without-gdbm --disable-test-modules
  make -j2 python
  test -x python
fi

SDK="$OO_PS4_TOOLCHAIN"
BIN="$SDK/bin/linux"
CC="$BIN/clang"
CXX="$BIN/clang++"
AR="$BIN/llvm-ar"
RANLIB="$BIN/llvm-ranlib"

test -x "$CC"
test -x "$CXX"
test -x "$AR"
test -x "$RANLIB"

mkdir -p "$TARGET_DIR"
cd "$TARGET_DIR"

export CC="$CC --target=x86_64-pc-freebsd12-elf -isysroot $SDK"
export CXX="$CXX --target=x86_64-pc-freebsd12-elf -isysroot $SDK"
export AR RANLIB
export CFLAGS="-O2 -fPIC -funwind-tables"
export CPPFLAGS="-I$SDK/include"
export LDFLAGS="-fuse-ld=lld -L$SDK/lib -Wl,--script=$SDK/link.x"
export LIBS="-lc -lkernel -lSceLibcInternal -lm"

"$SOURCE_DIR/configure" \
  --build=x86_64-pc-linux-gnu \
  --host=x86_64-unknown-freebsd12.0 \
  --with-build-python="$HOST_DIR/python" \
  --disable-shared \
  --without-ensurepip \
  --disable-test-modules

make -j2 libpython3.15.a
test -s libpython3.15.a

mkdir -p "$GITHUB_WORKSPACE/build/cpython/include"
cp -a "$SOURCE_DIR/Include/." "$GITHUB_WORKSPACE/build/cpython/include/"
cp pyconfig.h "$GITHUB_WORKSPACE/build/cpython/include/"
cp libpython3.15.a "$GITHUB_WORKSPACE/build/cpython/"
echo "CPython $PYTHON_VERSION static library built for the OpenOrbis target."
