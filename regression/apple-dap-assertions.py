"""Exercise Apple's DAP adapter against MR's six native debugger languages."""
import json
import os
import platform
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

# The same OS threads and call order are used by every frontend.
DRIVER = """
#include <pthread.h>
#include <stdlib.h>
typedef void (*marker)(int);
struct trial { marker call; };
static void *worker(void *arg) {
    struct trial *trial = arg;
    trial->call(49);
    trial->call(48);
    return NULL;
}
void run_trial(marker call) {
    pthread_t thread;
    struct trial trial = {call};
    call(48);
    if (pthread_create(&thread, NULL, worker, &trial)) abort();
    if (pthread_join(thread, NULL)) abort();
    call(48);
}
void observe(int value) { if (value != 48 && value != 49) abort(); }
"""

C = """
#ifdef __cplusplus
extern "C" {
#endif
void observe(int);
void run_trial(void (*)(int));
#ifdef __cplusplus
}
#endif
struct Row { char workerid[7]; };
void marker(int value) {
    struct Row row = {{0}};
    struct Row *data = &row;
    data->workerid[6] = (char)value;
    observe(data->workerid[6]); /* PROBE */
#ifdef __cplusplus
    if ((static_cast<char>(data->workerid[6]) == '0') != (value == 48)) __builtin_abort();
#else
    if ((data->workerid[6] == '0') != (value == 48)) __builtin_abort();
#endif
}
int main(void) { run_trial(marker); }
"""
RUST = """
#[repr(C)]
struct Row { workerid: [u8; 7] }
extern "C" { fn observe(n: i32); fn run_trial(call: extern "C" fn(i32)); }
extern "C" fn marker(value: i32) {
    let data = Row { workerid: [value as u8; 7] };
    unsafe { observe(data.workerid[6] as i32); } // PROBE
    assert_eq!(data.workerid[6] == b'0', value == 48);
}
fn main() { unsafe { run_trial(marker); } }
"""
GO = """
package main
/*
#cgo LDFLAGS: -L${SRCDIR} -ltrial
extern void observe(int);
extern void run_trial(void (*)(int));
extern void marker(int);
static inline void beginTrial(void) { run_trial(marker); }
*/
import "C"
import "runtime"
func init() { runtime.LockOSThread() }
type Row struct { workerid [7]byte }
//export marker
func marker(value C.int) {
    data := Row{}
    data.workerid[6] = byte(value)
    C.observe(C.int(data.workerid[6])) // PROBE
    if (data.workerid[6] == byte('0')) != (value == 48) { panic("fixture") }
}
func main() { C.beginTrial() }
"""
PASCAL = """
program sample;
{$mode objfpc}
{$link driver.o}
type TRow = record workerid: array[0..6] of Char end;
type TMarker = procedure(value: LongInt); cdecl;
procedure run_trial(call: TMarker); cdecl; external;
procedure observe(value: LongInt); cdecl; external;
procedure marker(value: LongInt); cdecl;
var data: TRow;
begin
  data.workerid[6] := Chr(value);
  observe(Ord(data.workerid[6])); { PROBE }
  if (data.workerid[6] = '0') <> (value = 48) then begin
    WriteLn('DATA CHANGED: input=', value, ' observed=', Ord(data.workerid[6]));
    Halt(1);
  end;
end;
begin run_trial(@marker); end.
"""
BASIC = """
#inclib "trial"
Type Row
    workerid(0 To 6) As UByte
End Type
Declare Sub observe Cdecl Alias "observe" (ByVal value As Long)
Declare Sub run_trial Cdecl Alias "run_trial" (ByVal cb As Sub Cdecl (ByVal As Long))
Sub marker Cdecl (ByVal value As Long)
    Dim sampleRow As Row
    sampleRow.workerid(6) = value
    observe(sampleRow.workerid(6)) ' PROBE
    If (sampleRow.workerid(6) = Asc("0")) <> (value = 48) Then End 1
End Sub
run_trial(@marker)
"""
# This is an isolated test of one translation, not a general expression parser.
# Evaluate the language operand even on main as an independent negative control.
CALLBACK = """
import json
def on_hit(frame, location, session):
    thread = frame.GetThread()
    if USE_CALLER:
        frame = thread.GetFrameAtIndex(1)
    index = thread.GetIndexID()
    result = frame.EvaluateExpression(EXPR)
    error = result.GetError()
    value = result.GetValueAsUnsigned(0) if error.Success() else None
    record = dict(index=index, tid=thread.GetThreadID(), value=value,
                  raw=result.GetValue(), error=str(error) if error.Fail() else '',
                  line=frame.GetLineEntry().GetLine(), function=frame.GetFunctionName())
    with open(TRACE, 'a') as log:
        print(json.dumps(record), file=log)
    return value is not None and value != 0 and index != 1
"""


def run(args):
    print('+', *args, flush=True)
    subprocess.run(args, check=True, timeout=150)


def read_message(stream):
    headers = {}
    while True:
        line = stream.readline()
        if not line:
            raise EOFError('Adapter closed its output')
        if line == b'\r\n':
            break
        key, value = line.decode().split(':', 1)
        headers[key.lower()] = value.strip()
    return json.loads(stream.read(int(headers['content-length'])))


def debug(source, line, expression, use_caller=False, forced_stop=False):
    trace = Path('caller.jsonl' if use_caller else 'hits.jsonl').resolve()
    trace.unlink(missing_ok=True)
    module = Path('trialcallback.py').resolve()
    module.write_text(f'EXPR={expression!r}\nTRACE={str(trace)!r}\nUSE_CALLER={use_caller!r}\n' + CALLBACK)
    env = {k: v for k, v in os.environ.items() if k not in ('PYTHONHOME', 'PYTHONPATH')}
    with subprocess.Popen(['xcrun', 'lldb-dap'], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, env=env) as dap:
        seq = 0
        pending = set()
        def send(command, **args):
            nonlocal seq
            seq += 1
            body = json.dumps(dict(seq=seq, type='request', command=command, arguments=args)).encode()
            dap.stdin.write(f'Content-Length: {len(body)}\r\n\r\n'.encode() + body)
            dap.stdin.flush()
            pending.add(seq)
        try:
            send('initialize', adapterID='lldb', linesStartAt1=True, columnsStartAt1=True, pathFormat='path')
            stops = []
            exit_code = None
            while True:
                msg = read_message(dap.stdout)
                if msg['type'] == 'response':
                    pending.remove(msg['request_seq'])
                    if not msg['success']:
                        if forced_stop and msg['command'] == 'evaluate':
                            print('Forced Go expression error:', msg.get('message'), flush=True)
                            send('disconnect', terminateDebuggee=True)
                            continue
                        raise RuntimeError(msg)
                    if msg['command'] == 'initialize':
                        send('launch', program=str(Path('sample').resolve()), cwd=os.getcwd(),
                             preRunCommands=[] if forced_stop else ['command script import ' + str(module),
                                             ('breakpoint set --name observe' if use_caller else
                                              f'breakpoint set --file {source.name} --line {line}'),
                                             'breakpoint command add -F trialcallback.on_hit 1'])
                    elif msg['command'] == 'stackTrace':
                        frames = msg['body']['stackFrames']
                        print('Forced-stop frames:', [f['name'] for f in frames], flush=True)
                        frame = next(f for f in frames if f['name'] == 'main.marker')
                        send('evaluate', frameId=frame['id'], context='watch', expression=expression)
                    elif msg['command'] == 'evaluate':
                        print('Forced Go expression result:', msg['body'], flush=True)
                        send('disconnect', terminateDebuggee=True)
                    elif msg['command'] == 'disconnect':
                        break
                elif msg.get('event') == 'initialized':
                    send('configurationDone')
                elif msg.get('event') == 'stopped':
                    body = msg['body']
                    stops.append((body.get('reason'), body.get('threadId')))
                    if forced_stop:
                        send('stackTrace', threadId=body['threadId'])
                        continue
                    if len(stops) > 5:
                        raise RuntimeError('Repeated unexpected stops: ' + str(stops))
                    send('continue', threadId=body['threadId'])
                elif msg.get('event') == 'exited':
                    exit_code = msg['body']['exitCode']
                elif msg.get('event') == 'terminated' and (not forced_stop or not stops):
                    send('disconnect', terminateDebuggee=True)
                elif msg.get('event') == 'output':
                    print(msg['body']['output'].rstrip(), flush=True)
        finally:
            dap.stdin.close()
            try:
                dap.wait(timeout=5)
            except subprocess.TimeoutExpired:
                dap.kill()
    if forced_stop:
        return
    hits = [json.loads(row) for row in trace.read_text().splitlines()] if trace.exists() else []
    for i, hit in enumerate(hits, 1):
        print('hit', i, json.dumps(hit), flush=True)
    print('DAP stops:', stops, 'exit:', exit_code, flush=True)
    if len(hits) != 4 or exit_code != 0:
        raise ValueError('Fixture did not reach the requested location four times and exit normally')
    if not use_caller and any(h['line'] != line for h in hits):
        raise ValueError('Source breakpoint moved to a different line')
    indices = [h['index'] for h in hits]
    if not (indices[0] == indices[3] == 1 and indices[1] == indices[2] > 1):
        raise ValueError('Unexpected thread index sequence: ' + str(indices))
    if any(h['error'] for h in hits):
        raise ValueError('LLDB failed to evaluate the language expression')
    if [bool(h['value']) for h in hits] != [True, False, True, True]:
        raise ValueError('Incorrect language operand values')
    if stops != [('breakpoint', hits[2]['tid'])]:
        raise ValueError('Incorrect visible breakpoint hits')


def trial(language):
    root = str(Path.cwd())
    src, code, expr, command = {
        'C': ('trial.c', C, "data->workerid[6] == '0'", ['clang', '-std=c18', '-g', '-O0', '-fno-eliminate-unused-debug-types', '-Wall', '-Wextra', 'trial.c', '-L.', '-ltrial', '-o', 'sample']),
        'C++': ('trial.cpp', C, "static_cast<char>(data->workerid[6]) == '0'", ['clang++', '-std=c++20', '-g', '-O0', '-fno-eliminate-unused-debug-types', '-Wall', '-Wextra', 'trial.cpp', '-L.', '-ltrial', '-o', 'sample']),
        'Rust': ('trial.rs', RUST, "data.workerid[6] == b'0'", ['rustc', '-g', '-C', 'opt-level=0', 'trial.rs', '-L', '.', '-l', 'trial', '-o', 'sample']),
        'Go': ('trial.go', GO, "data.workerid[6] == byte('0')", ['go', 'build', '-gcflags=all=-N -l', '-o', 'sample', 'trial.go']),
        'Pascal': ('trial.pas', PASCAL, "data.workerid[6] = '0'", ['fpc', '-gl', '-gw3', '-O-', '-Fl'+root, '-osample', 'trial.pas']),
        'FreeBASIC': ('trial.bas', BASIC, 'sampleRow.workerid(6) = Asc("0")', ['fbc', '-g', '-exx', '-O', '0', '-p', root, 'trial.bas', '-x', 'sample']),
    }[language]
    Path('driver.c').write_text(DRIVER)
    library = str(Path('libtrial.dylib').resolve())
    run(['clang', '-mmacosx-version-min=11.0', '-dynamiclib', '-install_name', library, '-o', library, 'driver.c'])
    if language == 'Pascal':
        run(['clang', '-mmacosx-version-min=11.0', '-c', 'driver.c', '-o', 'driver.o'])
    source = Path(src)
    source.write_text(code)
    line = next(n for n, text in enumerate(code.splitlines(), 1) if 'PROBE' in text)
    print('Predicate: thread index != 1 AND', expr, 'at', src, line, flush=True)
    run(command)
    run(['file', 'sample'])
    arch = subprocess.check_output(['lipo', '-archs', 'sample'], text=True).strip()
    if arch != 'arm64':
        raise ValueError('Unexpected executable architecture: ' + arch)
    run(['./sample'])
    try:
        debug(source, line, expr)
    except ValueError:
        if language in ('Go', 'FreeBASIC'):
            print('Diagnostic: rebuild with accessible DWARF, retaining the original test verdict.', flush=True)
            if language == 'Go':
                run([*command[:2], '-ldflags=-compressdwarf=false', *command[2:]])
            else:
                run([command[0], '-C', '-R', *command[1:]])
                run(['xcrun', 'dsymutil', 'sample'])
            try:
                debug(source, line, expr)
            except ValueError:
                if language == 'Go':
                    print('Diagnostic: force a runtime stop to evaluate the Go operand in main.marker.', flush=True)
                    source.write_text(code.replace('    C.observe', '    if value == 49 { runtime.Breakpoint() }\n    C.observe'))
                    run([*command[:2], '-ldflags=-compressdwarf=false', *command[2:]])
                    debug(source, line, expr, forced_stop=True)
                raise
        else:
            print('Diagnostic: evaluate the same predicate in the caller of observe.', flush=True)
            debug(source, line, expr, use_caller=True)
        raise


if __name__ == '__main__':
    if platform.system() != 'Darwin' or platform.machine() != 'arm64':
        sys.exit('Apple Silicon runner required')
    with tempfile.TemporaryDirectory(prefix='mr-dap-') as directory:
        os.chdir(directory)
        def timeout(signum, frame):
            raise TimeoutError('Language trial timed out')
        signal.signal(signal.SIGALRM, timeout)
        signal.alarm(210)
        trial(sys.argv[1])
    print('PASS:', sys.argv[1])
