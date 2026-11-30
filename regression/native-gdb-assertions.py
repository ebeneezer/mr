"""Compare the actual MR session on Linux and on a native Darwin GDB."""
import os
import platform
import runpy
import subprocess
import sys
import tempfile
from pathlib import Path

fixtures = runpy.run_path(str(Path(__file__).with_name('apple-dap-assertions.py')))
mac = platform.system() == 'Darwin'
probe = str(Path(sys.argv[1]).resolve())
driver = fixtures['DRIVER'].replace('#include <stdlib.h>', '''#include <stdlib.h>
#include <stdio.h>
static void record(const char *path, int n) {
    FILE *file = fopen(path, "a");
    if (!file || fprintf(file, "%d\\n", n) < 0 || fclose(file)) abort();
}''')
for value in (48, 49):
    call = f'trial->call({value});'
    driver = driver.replace(call, f'record("calls", {value}); ' + call)
driver = driver.replace('    call(48);', '    record("calls", 48); call(48);')
driver = driver.replace('if (value != 48', 'record("observed", value); if (value != 48')
expected = ['48', '49', '48', '48']


def run(args):
    print('+', *args, flush=True)
    subprocess.run(args, check=True, timeout=120)


def test(language):
    lib = str(Path('libtrial.dylib' if mac else 'libtrial.so').resolve())
    Path('driver.c').write_text(driver)
    run(['clang', '-fPIC', '-pthread', '-c', 'driver.c', '-o', 'driver.o'])
    run(['clang', *(['-dynamiclib', '-install_name', lib] if mac else ['-shared']), '-pthread', 'driver.o', '-o', lib])
    if not mac:
        os.environ['LD_LIBRARY_PATH'] = os.getcwd()
    key, ext, flags, condition = {
        'C': ('C', 'c', ['clang', '-std=c18', '-g', '-O0'], "($_thread != 1) && (data->workerid[6] == '0')"),
        'C++': ('C', 'cpp', ['clang++', '-std=c++20', '-g', '-O0'], "($_thread != 1) && (static_cast<char>(data->workerid[6]) == '0')"),
        'Rust': ('RUST', 'rs', ['rustc', '-g', '-C', 'opt-level=0'], "($_thread != 1) && (data.workerid[6] == b'0')"),
        'Go': ('GO', 'go', ['go', 'build', '-gcflags=all=-N -l', '-o', 'sample'], "($_thread != 1) && (data.workerid[6] == byte('0'))"),
        'Pascal': ('PASCAL', 'pas', ['fpc', '-gl', '-gw3', '-O-', '-osample', *([] if mac else ['-k-lpthread', '-k-lc'])], "($_thread <> 1) and (data.workerid[6] = '0')"),
        'FreeBASIC': ('BASIC', 'bas', ['fbc', '-g', '-exx', '-O', '0', '-p', os.getcwd(), '-x', 'sample'], '(($_thread <> 1) AndAlso (sampleRow.workerid(6) = Asc("0")))'),
    }[language]
    code = fixtures[key]
    source = Path('trial.' + ext).resolve()
    source.write_text(code)
    line = next(i for i, s in enumerate(code.splitlines(), 1) if 'PROBE' in s)
    link = []
    if key in ('C', 'RUST'):
        link = ['-L', '.', '-l', 'trial', '-o', 'sample']
    run([*flags, str(source), *link])
    if not mac and language == 'Pascal':
        # FPC 3.2.2 can emit /lib/ld64.so.1 when linking the pthread driver.
        run(['patchelf', '--set-interpreter', '/lib64/ld-linux-x86-64.so.2', 'sample'])
    run(['file', 'sample'])
    if mac:
        if subprocess.check_output(['lipo','-archs','sample'], text=True).strip() != 'arm64':
            raise ValueError('Wrong Darwin architecture')
        # Only the locally compiled fixture opts in to being debugged.
        Path('target.plist').write_text('<plist version="1.0"><dict><key>com.apple.security.get-task-allow</key><true/></dict></plist>')
        run(['codesign','--force','--sign','-','--entitlements','target.plist','sample'])
    for case in (('direct', 'control') if mac else ('direct', 'control', 'mixed')):
        for name in ('calls', 'observed'):
            Path(name).unlink(missing_ok=True)
        command = ['./sample'] if case == 'direct' else [probe, str(Path('sample').resolve()), str(source), str(line), condition if case == 'mixed' else '']
        print('CASE', case, flush=True)
        # A missing control breakpoint still warrants an independent conditional attempt.
        try:
            run(command)
            if any(Path(name).read_text().splitlines() != expected for name in ('calls', 'observed')):
                raise ValueError('Unexpected call or observed value sequence')
            print('PASS', language, case, flush=True)
        except (OSError, ValueError, subprocess.SubprocessError) as e:
            for name in ('calls', 'observed'):
                print(name, Path(name).read_text().splitlines() if Path(name).exists() else [], flush=True)
            print('FAIL', language, case, str(e), flush=True)
            if case == 'direct':
                raise
            failures.add((language,case))


failures = set()
for lang in sys.argv[2:]:
    print('LANGUAGE', lang, flush=True)
    with tempfile.TemporaryDirectory() as temp:
        previous = os.getcwd()
        try:
            os.chdir(temp)
            test(lang)
        except (OSError, ValueError, subprocess.SubprocessError) as err:
            print('FAIL', lang, 'fixture', err, flush=True)
            failures.add((lang,'fixture'))
        finally:
            os.chdir(previous)
print('FAILED CASES', sorted(failures), flush=True)
sys.exit(bool(failures))
