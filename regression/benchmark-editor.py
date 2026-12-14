"""Compare two native MR builds in fresh 120 x 40 pseudoterminals."""

import argparse
import errno
import fcntl
import json
import math
import os
from pathlib import Path
import pty
import re
import select
import statistics
import struct
import subprocess
import tempfile
import termios
import time


CSI = re.compile(rb"\x1b\[[0-?]*[ -/]*[@-~]")
ALT_X = b"\x1b[27;3;120~"


def expect(terminal, marker):
    output = b""
    deadline = time.monotonic() + 15
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([terminal], [], [], remaining)[0]:
            raise TimeoutError(f"Missing {marker!r}, last output {output[-180:]!r}")
        chunk = os.read(terminal, 65536)
        if not chunk:
            raise RuntimeError(f"Editor exited before displaying {marker!r}")
        output = (output + chunk)[-131072:]
        if marker in CSI.sub(b"", output):
            return time.perf_counter_ns()


def drain_redraw(terminal):
    """Let TVision finish a field change before sending the next keystroke."""
    deadline = time.monotonic() + 5
    while select.select([terminal], [], [], 0.15)[0]:
        if not os.read(terminal, 65536) or time.monotonic() > deadline:
            raise TimeoutError("Dialog redraw did not settle")


def close_editor(editor, terminal, search):
    deadline = time.monotonic() + 8
    retry = 0
    if search:
        # Drain the remaining list and dialog redraws before requesting exit.
        time.sleep(0.04)
        os.write(terminal, b"\x1b")
        retry = time.monotonic() + 0.4
    while editor.poll() is None and time.monotonic() < deadline:
        if time.monotonic() >= retry:
            os.write(terminal, ALT_X)
            retry = time.monotonic() + 0.6
        if select.select([terminal], [], [], 0.1)[0]:
            try:
                if not os.read(terminal, 65536):
                    break
            except OSError as error:
                if error.errno != errno.EIO:
                    raise
                break
    if editor.wait(timeout=2) != 0:
        raise RuntimeError(f"Editor exit status {editor.returncode}")


def trial(binary, document, case):
    with tempfile.TemporaryDirectory(prefix="mr-trial-") as home:
        config = Path(home) / "mr"
        (config / "macros").mkdir(parents=True)
        env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=home,
                   TERM="xterm-256color", TVISION_USE_STDIO="1")
        terminal, slave = pty.openpty()
        editor = None
        try:
            fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 40, 120, 0, 0))
            start = time.perf_counter_ns()
            editor = subprocess.Popen([binary, document], cwd=home, env=env,
                                      stdin=slave, stdout=slave, stderr=slave,
                                      start_new_session=True)
            os.close(slave)
            slave = None
            expect(terminal, b"MR_FIRST_ROW")
            if case == "find":
                os.write(terminal, b"\x1b[27;3;115~t")
                expect(terminal, b"SEARCH")
                os.write(terminal, b"needle\x1b[27;3;105~")
                time.sleep(0.075)
                start = time.perf_counter_ns()
                os.write(terminal, b"\r")
                end = expect(terminal, b"FOUND LIST")
            elif case == "replace":
                os.write(terminal, b"\x1b[27;3;115~r")
                expect(terminal, b"SEARCH AND REPLACE")
                drain_redraw(terminal)
                os.write(terminal, b"needle")
                drain_redraw(terminal)
                # A tab in a pasted string becomes a space in the search field.
                os.write(terminal, b"\t")
                drain_redraw(terminal)
                os.write(terminal, b"NEW\x1b[27;3;97~")
                expect(terminal, b"NEW")
                time.sleep(0.075)
                start = time.perf_counter_ns()
                os.write(terminal, b"\r")
                end = expect(terminal, b"NEW 0123456789")
                os.write(terminal, b"\x1bOQ")
                time.sleep(0.1)
            else:
                os.write(terminal, b"\x1b[1;5F")
                expect(terminal, b"UNIQUE_LAST_LINE")
                os.write(terminal, b"\x1b[1;5H")
                end = expect(terminal, b"MR_FIRST_ROW")
            close_editor(editor, terminal, case == "find")
            if not (config / "settings.mrmac").is_file():
                raise RuntimeError("Missing settings after exit")
            return (end - start) / 1e6
        finally:
            if slave is not None:
                os.close(slave)
            if editor is not None and editor.poll() is None:
                editor.kill()
                editor.wait()
            os.close(terminal)


def compare(binaries, runs, case):
    row = b"ABCDEFGH needle 0123456789-------------------------------------\n"
    body = row * 4096 if case != "open" else (b"a" * 80 + b"\n") * (16 * 1024 * 1024 // 81)
    data = b"MR_FIRST_ROW\n" + body + b"UNIQUE_LAST_LINE\n"
    expected = data.replace(b"needle", b"NEW") if case == "replace" else data
    samples = [[], []]
    with tempfile.TemporaryDirectory(prefix="mr-input-") as directory:
        document = Path(directory) / "plain.txt"
        for pair in range(-2, runs):
            for index in (pair % 2, 1 - pair % 2):
                document.write_bytes(data)
                elapsed = trial(binaries[index], document, case)
                if document.read_bytes() != expected:
                    raise RuntimeError(f"Unexpected file content after {case} with {binaries[index]}")
                if pair >= 0:
                    samples[index].append(elapsed)
    medians = [statistics.median(values) for values in samples]
    return dict(bytes=len(data), median_ms=medians, speedup=medians[0] / medians[1],
                p95_ms=[sorted(values)[math.ceil(0.95 * runs) - 1] for values in samples],
                samples_ms=samples)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--runs", type=int, default=21, help="Timed pairs after two warmup pairs")
    parser.add_argument("--case", choices=("open", "find", "replace"), help="Run one workload")
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    binaries = [str(path.resolve(strict=True)) for path in (args.reference, args.candidate)]
    workloads = {"find": "enter_to_found_list", "open": "launch_to_end_and_back",
                 "replace": "replace_all_to_first_redraw"}
    for case, label in workloads.items():
        if args.case and args.case != case:
            continue
        print(json.dumps(dict(test=label, binaries=binaries, **compare(binaries, args.runs, case))),
              flush=True)


if __name__ == "__main__":
    main()
