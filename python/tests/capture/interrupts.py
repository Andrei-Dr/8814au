# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Interrupts for the tests: KeyboardInterrupt raised inside chosen files at a chosen place, one place per run.

A test counts the places of a scenario with Trap(files, -1), then runs the scenario once per place n with
Trap(files, n) and checks after each run what must hold however the scenario ends.

Two kinds of place:

    'line'      the start of every line. Coarse, and more than can happen: CPython does not look for an
                interrupt at every line. One kind of line is left out, the one whose first instruction does
                nothing (a `try:` line compiles to such an instruction): nothing can be raised there, and
                CPython therefore puts no handler around it.

    'arrival'   exactly where CPython lets an interrupt in:
                - when a call into C code returns. The interrupt is raised before the call's result is
                  stored anywhere, so the result is dropped. This is the place where `x = call()` loses
                  what the call returned, a descriptor or a counter that the kernel cleared when it was read;
                - at a backward jump, once per loop iteration;
                - at the entry of a Python function.
                A call from C code into C code (list.extend running a map over a C function) has no such
                place inside it: that is what makes such a call safe for a result that must not be lost.
"""
import dis
import sys

NOP = dis.opmap['NOP']
BACKWARD = frozenset(op for name, op in dis.opmap.items() if 'JUMP_BACKWARD' in name and 'NO_INTERRUPT' not in name)


class Trap(object):
    def __init__(self, files, n, where='line'):
        assert where in ('line', 'arrival'), where
        self.files = files
        self.n = n
        self.where = where
        self.count = 0
        self.fired = None

    def __enter__(self):
        if self.where == 'arrival':
            # CPython 3.12 decides which events it sends when settrace is called: say first that somebody
            # wants instruction events
            sys._getframe().f_trace_opcodes = True
            sys.setprofile(self._profile)
        sys.settrace(self._enter)
        return self

    def __exit__(self, *exc):
        sys.settrace(None)
        sys.setprofile(None)

    def _tick(self, frame, what):
        if self.count == self.n:
            self.count += 1
            # 3.11 gives an instruction with no line of its own (the jump back of a loop whose body ends in an
            # if) the line None
            self.fired = '%s:%s %s' % (frame.f_code.co_name, frame.f_lineno, what)
            raise KeyboardInterrupt(self.fired)         # raising also switches the tracing off
        self.count += 1

    def _profile(self, frame, event, arg):
        if event == 'c_return' and frame.f_code.co_filename in self.files:
            what = 'after %s()' % getattr(arg, '__name__', '?')
            # arg is the function that returned; for a method it holds the object it was called on. This
            # frame stays alive in the traceback of the interrupt, and must not keep that object alive with it
            # (a slice of the ring, say): a real interrupt has no such frame.
            arg = None
            self._tick(frame, what)

    def _enter(self, frame, event, arg):
        if frame.f_code.co_filename not in self.files:
            return None
        if self.where == 'arrival':
            frame.f_trace = self._inside        # 3.13 and later send instruction events only to a frame that
            frame.f_trace_opcodes = True        # already has its trace function
            self._tick(frame, 'entry')
        return self._inside

    def _inside(self, frame, event, arg):
        if self.where == 'line':
            if event == 'line' and frame.f_code.co_code[frame.f_lasti] != NOP:
                self._tick(frame, 'line')
        elif event == 'opcode' and frame.f_code.co_code[frame.f_lasti] in BACKWARD:
            self._tick(frame, 'backward jump')
        return self._inside


def places(files, where, run):
    """How many places of this kind a run of the scenario has."""
    with Trap(files, -1, where) as trap:
        run()
    return trap.count
