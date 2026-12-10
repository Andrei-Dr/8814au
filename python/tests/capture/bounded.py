# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A program run by a test, with bounds on what it may cost the test.

No run may wait for ever (a gate must end), and no run may fill the test's memory with what it prints: a
sanitizer runtime that faults inside its own signal handler prints its one-line report without end, and a
test that collected all of it grew until the kernel killed it. Here each stream is read as it comes, at most
`cap` bytes of it are kept, and the program is killed once a stream passes the cap or the time is up.
"""
import os
import selectors
import subprocess
import time


class Ran(object):
    """returncode, stdout and stderr (at most cap bytes each), and stopped: None when the program ended by
    itself, 'output' when it was killed because a stream passed the cap, 'time' when it was killed at the
    deadline."""
    __slots__ = ('returncode', 'stdout', 'stderr', 'stopped')

    def __init__(self, returncode, stdout, stderr, stopped):
        self.returncode = returncode
        self.stdout = stdout
        self.stderr = stderr
        self.stopped = stopped


def run(cmd, seconds, cap, env=None):
    """Run cmd for at most `seconds`, keeping at most `cap` bytes of each of its two streams (see Ran)."""
    proc = subprocess.Popen(cmd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    out, err = bytearray(), bytearray()
    kept = {proc.stdout.fileno(): out, proc.stderr.fileno(): err}
    deadline = time.monotonic() + seconds
    stopped = None
    try:
        with selectors.DefaultSelector() as sel:
            for f in (proc.stdout, proc.stderr):
                sel.register(f, selectors.EVENT_READ)
            while sel.get_map() and stopped is None:
                left = deadline - time.monotonic()
                if left <= 0:
                    stopped = 'time'
                    break
                for key, _ in sel.select(left):
                    chunk = os.read(key.fd, 65536)
                    if not chunk:
                        sel.unregister(key.fileobj)
                        continue
                    buf = kept[key.fd]
                    if len(buf) + len(chunk) > cap:
                        buf += chunk[:cap - len(buf)]
                        stopped = 'output'
                        break
                    buf += chunk
        if stopped is None:
            try:
                proc.wait(max(deadline - time.monotonic(), 0))
            except subprocess.TimeoutExpired:   # it closed its streams and went on
                stopped = 'time'
    finally:
        if proc.returncode is None:
            proc.kill()
            proc.wait()
        proc.stdout.close()
        proc.stderr.close()
    return Ran(proc.returncode, bytes(out), bytes(err), stopped)
