#!/usr/bin/env bash
set -Eeuo pipefail

PYTHON_VERSION="3.15.3"
PYTHON_SHA256="56662f9aa410e0477977b21dcda5f81884e5e0083c915e7259d2f4ccde4fb1a8"
WORK_DIR="${GITHUB_WORKSPACE:-$(pwd)}/build/cpython-work"
SOURCE_DIR="$WORK_DIR/Python-$PYTHON_VERSION"
TARGET_DIR="$WORK_DIR/ps4"
ARCHIVE="$WORK_DIR/Python-$PYTHON_VERSION.tar.xz"

: "${OO_PS4_TOOLCHAIN:?OO_PS4_TOOLCHAIN is required}"
: "${PYTHON_FOR_BUILD:?PYTHON_FOR_BUILD must point to the matching CPython build interpreter}"

mkdir -p "$WORK_DIR" "$TARGET_DIR"

# OpenOrbis ships the PS4 headers, libraries and packaging tools, not a
# compiler. Use the host LLVM tools with the PS4 sysroot.
for tool in clang clang++ ld.lld llvm-ar llvm-ranlib llvm-nm; do
  command -v "$tool" >/dev/null 2>&1 || {
    echo "Missing host tool: $tool (install clang, lld and llvm)." >&2
    exit 1
  }
done

"$PYTHON_FOR_BUILD" -c 'import sys; assert sys.version_info[:3] == (3, 15, 3), sys.version'
echo "Build interpreter: $("$PYTHON_FOR_BUILD" --version)"
echo "Host compiler: $(clang --version | head -n 1)"
echo "OpenOrbis sysroot: $OO_PS4_TOOLCHAIN"

if [ ! -s "$ARCHIVE" ]; then
  curl -fL --retry 3 --retry-delay 2 \
    "https://www.python.org/ftp/python/$PYTHON_VERSION/Python-$PYTHON_VERSION.tar.xz" \
    -o "$ARCHIVE"
fi
echo "$PYTHON_SHA256  $ARCHIVE" | sha256sum --check

if [ ! -f "$SOURCE_DIR/configure" ]; then
  tar -xJf "$ARCHIVE" -C "$WORK_DIR"
fi

# CPython 3.15 does not yet identify FreeBSD as a supported cross-build host
# in both generated configure files. Orbis uses the FreeBSD-derived ABI.
python3 - "$SOURCE_DIR" <<'PY'
from pathlib import Path
import sys

root = Path(sys.argv[1])

def replace_once(path, old, new):
    data = path.read_text()
    if new in data:
        return
    if old not in data:
        raise SystemExit(f"Expected CPython configure pattern missing: {path.name}")
    path.write_text(data.replace(old, new, 1))

replace_once(
    root / "configure.ac",
    "\t*-*-vxworks*)\n\t\t_host_ident=$host_cpu\n\t\t;;\n\t*-*-emscripten)",
    "\t*-*-vxworks*)\n\t\t_host_ident=$host_cpu\n\t\t;;\n"
    "\t*-*-freebsd*)\n\t\t_host_ident=$host_cpu\n\t\t;;\n"
    "\t*-*-emscripten)",
)
replace_once(
    root / "configure",
    "\t*-gnu)\n\t\tac_sys_system=GNU\n\t\t;;",
    "\t*-*-freebsd*)\n\t\tac_sys_system=FreeBSD\n\t\t;;\n"
    "\t*-gnu)\n\t\tac_sys_system=GNU\n\t\t;;",
)
replace_once(
    root / "configure",
    "\t*-gnu)\n\t\t_host_ident=$host_cpu\n\t\t;;",
    "\t*-*-freebsd*)\n\t\t_host_ident=$host_cpu\n\t\t;;\n"
    "\t*-gnu)\n\t\t_host_ident=$host_cpu\n\t\t;;",
)
replace_once(
    root / "Include/pythread.h",
    """|| defined(__FreeBSD__) || defined(__FreeBSD_kernel__) \
""",
    """|| (defined(__FreeBSD__) && !defined(__ORBIS__)) \
     || defined(__FreeBSD_kernel__) \
""",
)
# CPython 3.15.3 uses sysctl only on BSD platforms. Orbis is FreeBSD-derived,
# but the OpenOrbis SDK does not expose sys/sysctl.h or sysctl(2).
posix = root / "Modules/posixmodule.c"
posix_data = posix.read_text()
# OpenOrbis ships a broken stropts.h declaration of ioctl() that conflicts
# with sys/ioctl.h. CPython does not need this optional header on Orbis.
dirent_old = "            d_ino = direntp->d_ino;"
dirent_new = """#ifdef __ORBIS__
            /* OpenOrbis exposes d_fileno; its compatibility macro maps
               d_fileno to the absent d_ino member. */
#undef d_fileno
            d_ino = direntp->d_fileno;
#else
            d_ino = direntp->d_ino;
#endif"""
if dirent_new not in posix_data:
    if dirent_old not in posix_data:
        raise SystemExit("Could not locate CPython scandir inode access")
    posix_data = posix_data.replace(dirent_old, dirent_new, 1)
include_old = "#if defined(__DragonFly__) || \\\n    defined(__OpenBSD__)   || \\\n    defined(__FreeBSD__)   || \\\n    defined(__NetBSD__)    || \\\n    defined(__APPLE__)"
include_new = "#if defined(__DragonFly__) || \\\n    defined(__OpenBSD__)   || \\\n    (defined(__FreeBSD__) && !defined(__ORBIS__)) || \\\n    defined(__NetBSD__)    || \\\n    defined(__APPLE__)"
cpu_old = "      defined(__FreeBSD__)   || \\\n      defined(__NetBSD__)    || \\\n      defined(__APPLE__)"
cpu_new = "      (defined(__FreeBSD__) && !defined(__ORBIS__)) || \\\n      defined(__NetBSD__)    || \\\n      defined(__APPLE__)"
if include_new not in posix_data:
    if include_old not in posix_data:
        raise SystemExit("Could not locate CPython 3.15.3 sysctl include condition")
    posix_data = posix_data.replace(include_old, include_new, 1)
if cpu_new not in posix_data:
    if cpu_old not in posix_data:
        raise SystemExit("Could not locate CPython 3.15.3 CPU-count sysctl condition")
    posix_data = posix_data.replace(cpu_old, cpu_new, 1)
posix.write_text(posix_data)
replace_once(
    root / "Python/thread_pthread.h",
    """#elif defined(__FreeBSD__)
#   include <pthread_np.h>      /* pthread_getthreadid_np() */""",
    """#elif defined(__FreeBSD__) && !defined(__ORBIS__)
#   include <pthread_np.h>      /* pthread_getthreadid_np() */""",
)
print("Applied FreeBSD/Orbis cross-configure support.")
PY

SDK="$OO_PS4_TOOLCHAIN"
CLANG_RESOURCE_DIR="$(clang -print-resource-dir)"
mkdir -p "$TARGET_DIR"
cd "$TARGET_DIR"

TARGET_TRIPLE="x86_64-pc-freebsd12-elf"
HOST_TRIPLE="x86_64-unknown-freebsd12"

export CC="clang --target=$TARGET_TRIPLE -isysroot $SDK"
export CXX="clang++ --target=$TARGET_TRIPLE -isysroot $SDK"
export AR="llvm-ar"
export RANLIB="llvm-ranlib"
export CFLAGS="-O2 -fPIC -fshort-wchar -fno-builtin-wcslen -funwind-tables"
export CXXFLAGS="$CFLAGS"
export CPPFLAGS="-D__ORBIS__ -DPS4 -D_BSD_SOURCE -isystem $SDK/include -isystem $CLANG_RESOURCE_DIR/include"
export LDFLAGS="-nostdlib -fuse-ld=lld -pie -Wl,-m,elf_x86_64 -Wl,--script,$SDK/link.x -Wl,--eh-frame-hdr -L$SDK/lib"

# OpenOrbis libc's getaddrinfo implementation resolves through libSceNet
# and libSceSysmodule. They must be present during configure's link probes
# as well as in the final CPython link.
export LIBS="-lc -lkernel -lSceLibcInternal -lSceNet -lSceSysmodule -lc++ -lm"

cat > "$WORK_DIR/orbis-config.site" <<'EOF'
ac_cv_file__dev_ptmx=no
ac_cv_file__dev_ptc=no
ac_cv_header_stropts_h=no
ac_cv_func_pthread_getname_np=no
ac_cv_func_pthread_get_name_np=no
ac_cv_func_pthread_setname_np=no
ac_cv_func_pthread_set_name_np=yes
ac_cv_func_pthread_getthreadid_np=no
ac_cv_func_chflags=no
ac_cv_func_memfd_create=no
# The target-side getaddrinfo behavior probe cannot execute during a cross-build.
# Keep the link-time symbol check enabled; use CPython's cross-build cache override.
ac_cv_buggy_getaddrinfo=no
EOF

CONFIG_SITE="$WORK_DIR/orbis-config.site" \
"$SOURCE_DIR/configure" \
  --build=x86_64-pc-linux-gnu \
  --host="$HOST_TRIPLE" \
  --with-build-python="$PYTHON_FOR_BUILD" \
  --disable-shared \
  --without-ensurepip \
  --disable-test-modules \
  --without-mimalloc

make -j2 libpython3.15.a
test -s libpython3.15.a

mkdir -p "$GITHUB_WORKSPACE/build/cpython/include"
cp -a "$SOURCE_DIR/Include/." "$GITHUB_WORKSPACE/build/cpython/include/"
cp pyconfig.h "$GITHUB_WORKSPACE/build/cpython/include/"
cp libpython3.15.a "$GITHUB_WORKSPACE/build/cpython/"
echo "CPython $PYTHON_VERSION static library created for the OpenOrbis target."
