#!/usr/bin/env bash
set -eu
# Build the published October 2025 series at its matching solib.c revision.
base=5f71957b2331b754fb5c4fb0a35fa4bc3efd85ab
cd "$RUNNER_TEMP"
curl -fsSL --retry 3 "https://codeload.github.com/RTEMS/sourceware-mirror-binutils-gdb/tar.gz/$base" -o gdb-source.tgz
curl -fsSL --retry 3 https://sourceware.org/pipermail/gdb-patches/2025-October.txt.gz -o posts.gz
echo 'ce746770e8665ce010e237b41c4a50d4204386e5dc9ea0a5cef0ce3f2172e043  gdb-source.tgz' | shasum -a 256 -c -
echo '0f6615da8bc465217abc6c98c5734938952044a7c192ef35018b7b7503ce45e2  posts.gz' | shasum -a 256 -c -
tar xzf gdb-source.tgz
src="$RUNNER_TEMP/sourceware-mirror-binutils-gdb-$base"
gzip -dc posts.gz > posts
python3 - "$src" <<'PY'
import mailbox, pathlib, subprocess, sys
series = {}
for msg in mailbox.mbox('posts'):
    if '20251029200227.91464-' in str(msg.get('Message-ID')) and msg['From'].startswith('canacar') and '[PATCH ' in msg['Subject']:
        n = int(msg['Subject'].split('[PATCH ')[1].split('/')[0])
        if n:
            body = msg.get_payload(decode=True)
            series[n] = body[body.index(b'diff --git'):].split(b'\n-- \n')[0] + b'\n'
assert sorted(series) == list(range(1, 16))
for n in sorted(series):
    subprocess.run(['git', 'apply', '--whitespace=nowarn', '-'], input=series[n], cwd=sys.argv[1], check=True)
PY
mkdir -p gdb-build
cd gdb-build
export PATH="$(brew --prefix make)/libexec/gnubin:$(brew --prefix texinfo)/bin:$PATH"
# Some Apple linkers accept a weak reference even when libc has no pipe2.
if ! python3 -c 'import ctypes; ctypes.CDLL(None).pipe2' 2>/dev/null; then
    export ac_cv_func_pipe2=no
fi
"$src/configure" --prefix="$RUNNER_TEMP/probe-gdb" --disable-werror --disable-binutils --disable-gas --disable-ld --disable-gprof --disable-sim --disable-gprofng --without-python --without-guile --without-debuginfod --disable-nls --with-gmp="$(brew --prefix gmp)" --with-mpfr="$(brew --prefix mpfr)" CFLAGS='-O1 -g0' CXXFLAGS='-O1 -g0'
if ! gmake -j"$(sysctl -n hw.logicalcpu)" MAKEINFO=true all-gdb > build.log 2>&1; then
    grep -m5 'error:' build.log || tail -30 build.log
    grep -q "redefinition of 'fixup_offset_for_shared_cache'" build.log || exit 1
    echo 'Diagnostic build: remove the duplicate definition introduced by patches 10 and 11.'
    python3 - "$src/bfd/mach-o.c" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
s = path.read_text()
a, b = re.finditer(r'static int64_t\nfixup_offset_for_shared_cache \(bfd \*abfd, uint64_t offset\)\n\{.*?\n\}', s, re.S)
assert a[0] == b[0].replace('  uint64_t val;', '  int64_t val;')
path.write_text(s[:b.start()] + s[b.end():])
PY
    gmake -j"$(sysctl -n hw.logicalcpu)" MAKEINFO=true all-gdb > retry.log 2>&1 || { grep -m10 'error:' retry.log || tail -30 retry.log; exit 1; }
fi
gmake MAKEINFO=true install-gdb > install.log 2>&1 || { tail -35 install.log; exit 1; }
bin="$RUNNER_TEMP/probe-gdb/bin/gdb"
codesign --force --sign - --entitlements "$src/gdb/gdb.entitlements" "$bin"
codesign --verify --strict "$bin"
file "$bin"
"$bin" --version
"$bin" -nx -batch -ex 'show configuration' -ex 'help target native'
echo "$RUNNER_TEMP/probe-gdb/bin" >> "$GITHUB_PATH"
