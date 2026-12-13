/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors */
/*
 * rtl8814au._capture._fast: the optional C helper of the capture engine, built against CPython's limited
 * API (one binary serves 3.11 and every later version). Each function is the twin of the function of the
 * same name in rtl8814au/_capture/_py.py: same arguments, same result, same refusals. The work is in core.c;
 * this file only moves values between Python and it.
 *
 * A function takes the ring as a buffer, holds it for the length of the call and gives it back before it
 * returns, however it ends: nothing made here keeps a view of the ring.
 */
#define Py_LIMITED_API 0x030B0000
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#include "core.h"

/*
 * FrameBase: the storage of a frame the helper makes. Four values that are set once, here, and one place
 * for what the radiotap header was found to be when somebody asked. The class the capture hands out derives
 * from this and from the package's Frame, which has the behavior and no storage.
 *
 * A class made by a class statement is always under the cycle collector, so the frames a capture hands out
 * are too; this type tells the collector what it needs to know about them: _rtap is the one place that can
 * hold something that leads back to the frame (the other four are numbers and bytes).
 */
typedef struct {
	PyObject_HEAD
	PyObject *ts_ns;
	PyObject *len;
	PyObject *cap_len;
	PyObject *data;
	PyObject *rtap;
} FrameBase;

static PyMemberDef base_members[] = {
	{"ts_ns", T_OBJECT_EX, offsetof(FrameBase, ts_ns), READONLY, NULL},
	{"len", T_OBJECT_EX, offsetof(FrameBase, len), READONLY, NULL},
	{"cap_len", T_OBJECT_EX, offsetof(FrameBase, cap_len), READONLY, NULL},
	{"data", T_OBJECT_EX, offsetof(FrameBase, data), READONLY, NULL},
	{"_rtap", T_OBJECT_EX, offsetof(FrameBase, rtap), 0, NULL},
	{NULL, 0, 0, 0, NULL}
};

static int base_traverse(PyObject *self, visitproc visit, void *arg)
{
	Py_VISIT(((FrameBase *)self)->rtap);
	Py_VISIT(Py_TYPE(self));
	return 0;
}

static int base_clear(PyObject *self)
{
	Py_CLEAR(((FrameBase *)self)->rtap);
	return 0;
}

static void base_dealloc(PyObject *self)
{
	FrameBase *f = (FrameBase *)self;
	PyTypeObject *type = Py_TYPE(self);
	freefunc release = (freefunc)PyType_GetSlot(type, Py_tp_free);

	PyObject_GC_UnTrack(self);
	Py_XDECREF(f->ts_ns);
	Py_XDECREF(f->len);
	Py_XDECREF(f->cap_len);
	Py_XDECREF(f->data);
	Py_XDECREF(f->rtap);
	release(self);
	Py_DECREF(type);
}

static PyType_Slot base_slots[] = {
	{Py_tp_members, base_members},
	{Py_tp_dealloc, base_dealloc},
	{Py_tp_traverse, base_traverse},
	{Py_tp_clear, base_clear},
	{0, NULL}
};

static PyType_Spec base_spec = {
	"rtl8814au._capture._fast.FrameBase", sizeof(FrameBase), 0,
	Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC, base_slots
};

typedef struct {
	PyObject *frame_base;
} module_state;

/* Raise what the Python twin raises for *e. Call with no buffer held. */
static PyObject *raise_refusal(const struct cap_error *e)
{
	char text[160];
	PyObject *py, *cls, *error;

	cap_describe(e, text, sizeof(text));
	if (e->reason == CAP_TABLE) {
		PyErr_SetString(PyExc_ValueError, text);
		return NULL;
	}
	if (e->reason == CAP_RANGE) {
		PyErr_SetString(PyExc_OverflowError, text);
		return NULL;
	}
	/* the one class a caller catches, whichever implementation refused the block */
	py = PyImport_ImportModule("rtl8814au._capture._py");
	if (!py)
		return NULL;
	cls = PyObject_GetAttrString(py, "RingCorrupt");
	Py_DECREF(py);
	if (!cls)
		return NULL;
	error = PyObject_CallFunction(cls, "ss", cap_reason_name(e->reason), text);
	if (error) {
		PyErr_SetObject(cls, error);
		Py_DECREF(error);
	}
	Py_DECREF(cls);
	return NULL;
}

/* The ring argument as bytes. Returns 0 with *ring held, or -1 with an exception set. */
static int take_ring(PyObject *obj, Py_buffer *ring)
{
	if (PyObject_GetBuffer(obj, ring, PyBUF_SIMPLE) < 0)
		return -1;
	if (ring->itemsize != 1) {
		PyBuffer_Release(ring);
		PyErr_SetString(PyExc_TypeError, "the ring must be a buffer of bytes");
		return -1;
	}
	return 0;
}

/* A start or limit below zero, refused by its name as the twin refuses it. Returns 0, or -1 with ValueError set. */
static int at_least_zero(const char *name, long long value)
{
	if (value >= 0)
		return 0;
	PyErr_Format(PyExc_ValueError, "%s must be 0 or more, not %lld", name, value);
	return -1;
}

PyDoc_STRVAR(harvest_doc,
"harvest(ring, base, block_bytes, table) -> frames\n\n"
"Fill table (an array of unsigned 32-bit words, WORDS per frame) for the block at ring[base:] and return\n"
"the number of frames. Raises RingCorrupt for a block that is inconsistent, ValueError for a table too\n"
"small for the block's frames.");

static PyObject *fast_harvest(PyObject *self, PyObject *args)
{
	PyObject *ring_obj, *table_obj;
	long long base, block_bytes;
	Py_buffer ring, table;
	struct cap_error e;
	int64_t count;

	(void)self;
	if (!PyArg_ParseTuple(args, "OLLO:harvest", &ring_obj, &base, &block_bytes, &table_obj))
		return NULL;
	if (take_ring(ring_obj, &ring) < 0)
		return NULL;
	if (PyObject_GetBuffer(table_obj, &table, PyBUF_WRITABLE) < 0) {
		PyBuffer_Release(&ring);
		return NULL;
	}
	count = cap_harvest(ring.buf, (uint64_t)ring.len, base, block_bytes, table.buf,
			    table.itemsize > 0 ? (uint64_t)(table.len / table.itemsize) : 0,
			    (uint64_t)table.itemsize, &e);
	PyBuffer_Release(&table);
	PyBuffer_Release(&ring);
	if (count < 0)
		return raise_refusal(&e);
	return PyLong_FromLongLong(count);
}

/* a window end (never below zero) for a sequence of count items: past the end is the end */
static int64_t bound(long long at, int64_t count)
{
	return at > count ? count : at;
}

PyDoc_STRVAR(frames_doc,
"frames(ring, base, block_bytes, start, limit, cls) -> list\n\n"
"Frames start to start + limit of the block at ring[base:], as instances of cls (a subclass of FrameBase).\n"
"Each owns a copy of its stored bytes, so it stays valid when the block goes back to the kernel. Raises\n"
"RingCorrupt as harvest() does, and then makes no frame at all. Raises ValueError for a start or limit below\n"
"zero.");

static PyObject *fast_frames(PyObject *self, PyObject *args)
{
	module_state *state = PyModule_GetState(self);
	PyObject *ring_obj, *cls, *out = NULL;
	long long base, block_bytes, start, limit, end;
	Py_buffer ring;
	struct cap_error e;
	struct cap_walk w;
	struct cap_frame f;
	allocfunc alloc;
	uint32_t count;
	int64_t lo, hi;
	int got, refused = 0;

	if (!state)
		return NULL;
	if (!PyArg_ParseTuple(args, "OLLLLO:frames", &ring_obj, &base, &block_bytes, &start, &limit, &cls))
		return NULL;
	if (at_least_zero("start", start) < 0 || at_least_zero("limit", limit) < 0)
		return NULL;
	if (!PyType_Check(cls) || !PyType_IsSubtype((PyTypeObject *)cls, (PyTypeObject *)state->frame_base)) {
		PyErr_SetString(PyExc_TypeError, "cls must be a subclass of FrameBase");
		return NULL;
	}
	alloc = (allocfunc)PyType_GetSlot((PyTypeObject *)cls, Py_tp_alloc);
	if (take_ring(ring_obj, &ring) < 0)
		return NULL;
	if (cap_peek(ring.buf, (uint64_t)ring.len, base, block_bytes, &count, &e) < 0 ||
	    cap_open(&w, ring.buf, (uint64_t)ring.len, base, block_bytes, &e) < 0) {
		refused = 1;
		goto done;
	}
	/* the window start..start + limit as a slice of the block's frames would take it */
	end = start > LLONG_MAX - limit ? LLONG_MAX : start + limit;
	lo = bound(start, w.count);
	hi = bound(end, w.count);               /* end >= start, so hi >= lo */
	out = PyList_New((Py_ssize_t)(hi - lo));
	if (!out)
		goto done;
	/* every frame of the block is checked, also those outside the window: a block that lies anywhere
	 * makes no frame */
	while ((got = cap_next(&w, &f, &e)) > 0) {
		FrameBase *frame;
		int64_t i = (int64_t)w.i - 1;

		if (i < lo || i >= hi)
			continue;
		frame = (FrameBase *)alloc((PyTypeObject *)cls, 0);
		if (!frame)
			goto failed;
		/* the list owns the frame from here on: whatever fails below, dropping the list drops it */
		PyList_SetItem(out, (Py_ssize_t)(i - lo), (PyObject *)frame);
		frame->ts_ns = PyLong_FromUnsignedLongLong((unsigned long long)f.sec * 1000000000ULL + f.nsec);
		frame->len = PyLong_FromUnsignedLong(f.wire);
		frame->cap_len = PyLong_FromUnsignedLong(f.cap);
		frame->data = PyBytes_FromStringAndSize((const char *)ring.buf + f.data, (Py_ssize_t)f.cap);
		if (!frame->ts_ns || !frame->len || !frame->cap_len || !frame->data)
			goto failed;
	}
	if (got < 0) {
		refused = 1;
		goto failed;
	}
	goto done;
failed:
	Py_CLEAR(out);
done:
	PyBuffer_Release(&ring);
	if (refused)
		return raise_refusal(&e);
	return out;
}

PyDoc_STRVAR(write_records_doc,
"write_records(fd, ring, base, block_bytes, kind, limit, room)\n"
"    -> (frames, bytes, cut, malformed, no_signal, no_signal_ampdu)\n\n"
"Write the frames of the block at ring[base:] to the file descriptor fd as records of kind (0 pcap, 1\n"
"pcapng), from the block's first frame on: at most limit frames, and at most room bytes, stopping before\n"
"the record that would cross it. The frame bytes go from the ring to the file without a copy (writev),\n"
"and the interpreter is not held while the file is written. Raises ValueError for a limit below zero,\n"
"RingCorrupt as harvest() does, before a byte is written, and OSError when a write fails: how much of the\n"
"block reached the file is then unknown.");

#define BATCH_PIECES 1024
#define BATCH_FRAMES (BATCH_PIECES / CAP_PIECES_PER_FRAME)

static PyObject *fast_write_records(PyObject *self, PyObject *args)
{
	PyObject *ring_obj, *kind_obj, *number;
	long long base, block_bytes, limit, room;
	Py_buffer ring;
	struct cap_error e;
	struct cap_walk w;
	struct cap_frame f;
	struct cap_records r;
	struct cap_piece pieces[BATCH_PIECES];
	struct iovec iov[BATCH_PIECES];
	uint8_t scratch[BATCH_FRAMES * CAP_SCRATCH_PER_FRAME];
	uint64_t bytes;
	uint32_t count;
	long most;
	int fd, kind, got, n, first, i, max_pieces = BATCH_PIECES, refused = 0, failed = 0;

	(void)self;
	if (!PyArg_ParseTuple(args, "iOLLOLL:write_records", &fd, &ring_obj, &base, &block_bytes, &kind_obj, &limit,
			      &room))
		return NULL;
	/* kind is one of the two, compared as Python compares numbers */
	for (kind = CAP_PCAP; kind <= CAP_PCAPNG; kind++) {
		number = PyLong_FromLong(kind);
		if (!number)
			return NULL;
		got = PyObject_RichCompareBool(kind_obj, number, Py_EQ);
		Py_DECREF(number);
		if (got < 0)
			return NULL;
		if (got)
			break;
	}
	if (kind > CAP_PCAPNG) {
		PyErr_Format(PyExc_ValueError, "kind must be PCAP or PCAPNG, not %R", kind_obj);
		return NULL;
	}
	if (at_least_zero("limit", limit) < 0)
		return NULL;
	cap_records_begin(&r, kind, limit, room);
	most = sysconf(_SC_IOV_MAX);
	if (most >= CAP_PIECES_PER_FRAME && most < max_pieces)
		max_pieces = (int)most;
	if (take_ring(ring_obj, &ring) < 0)
		return NULL;
	/* the whole block is checked before a byte is written */
	if (cap_peek(ring.buf, (uint64_t)ring.len, base, block_bytes, &count, &e) < 0 ||
	    cap_open(&w, ring.buf, (uint64_t)ring.len, base, block_bytes, &e) < 0) {
		refused = 1;
		goto done;
	}
	while ((got = cap_next(&w, &f, &e)) > 0)
		;
	if (got < 0) {
		refused = 1;
		goto done;
	}
	cap_open(&w, ring.buf, (uint64_t)ring.len, base, block_bytes, &e);
	for (;;) {
		n = cap_records_next(&w, &r, pieces, max_pieces, scratch, sizeof(scratch), &bytes, &e);
		if (n < 0) {
			refused = 1;            /* the block changed under the walk: the caller cuts the file back */
			goto done;
		}
		if (n == 0)
			break;
		for (first = 0; first < n;) {
			ssize_t sent;
			int error;

			for (i = first; i < n; i++) {
				iov[i].iov_base = (void *)pieces[i].base;       /* writev only reads it */
				iov[i].iov_len = pieces[i].len;
			}
			Py_BEGIN_ALLOW_THREADS
			sent = writev(fd, iov + first, n - first);
			error = errno;
			Py_END_ALLOW_THREADS
			if (sent < 0) {
				/* a signal: let its handler run (it may raise), then go on writing */
				if (error == EINTR && PyErr_CheckSignals() == 0)
					continue;
				if (error != EINTR) {
					errno = error;
					PyErr_SetFromErrno(PyExc_OSError);
				}
				failed = 1;
				goto done;
			}
			first = cap_pieces_sent(pieces, first, n, (size_t)sent);
			/* a write that took only a part was cut short by a signal or a slow reader: a handler
			 * that is waiting runs now, as it would between two write calls of the Python twin */
			if (first < n && PyErr_CheckSignals() < 0) {
				failed = 1;
				goto done;
			}
		}
	}
done:
	PyBuffer_Release(&ring);
	if (refused)
		return raise_refusal(&e);
	if (failed)
		return NULL;
	return Py_BuildValue("(KKKKKK)", (unsigned long long)r.frames, (unsigned long long)r.bytes,
			     (unsigned long long)r.cut, (unsigned long long)r.malformed,
			     (unsigned long long)r.no_signal, (unsigned long long)r.no_signal_ampdu);
}

PyDoc_STRVAR(apply_doc,
"apply(table, buf, off, avail) -> tuple\n\n"
"The raw radiotap record of the header at buf[off:], of which avail bytes are there: one value per slot of\n"
"the layout table (radiotap.py packs one per header shape), None for a slot the layout does not have. It\n"
"reads where the table says and knows no radiotap rule. ValueError for a table that is not one, and for a\n"
"value that lies beyond avail.");

static PyObject *fast_apply(PyObject *self, PyObject *args)
{
	PyObject *table_obj, *buf_obj, *out = NULL, *number;
	long long off, avail;
	Py_buffer table, buf;
	const char *wrong = NULL;
	int slots, values, i, slot, got;
	int64_t value;

	(void)self;
	if (!PyArg_ParseTuple(args, "OOLL:apply", &table_obj, &buf_obj, &off, &avail))
		return NULL;
	if (PyObject_GetBuffer(table_obj, &table, PyBUF_SIMPLE) < 0)
		return NULL;
	if (take_ring(buf_obj, &buf) < 0) {
		PyBuffer_Release(&table);
		return NULL;
	}
	if (table.itemsize != 1 || cap_layout(table.buf, (uint64_t)table.len, &slots, &values) < 0)
		wrong = "the layout table is not one";
	else if (off < 0 || avail < 0 || off > buf.len || avail > buf.len - off)
		wrong = "the header does not lie inside the buffer";
	else
		out = PyTuple_New(slots);
	if (out) {
		for (i = 0; i < slots; i++) {
			Py_INCREF(Py_None);
			PyTuple_SetItem(out, i, Py_None);
		}
		for (i = 0; i < values; i++) {
			got = cap_value(table.buf, i, slots, (const uint8_t *)buf.buf + off, (uint64_t)avail, &slot,
					&value);
			if (got < 0) {
				wrong = got == -1 ? "the layout table is not one" :
					"a value of the layout lies beyond the bytes of the header";
				break;
			}
			number = PyLong_FromLongLong(value);
			if (!number || PyTuple_SetItem(out, slot, number) < 0) {
				Py_CLEAR(out);
				break;
			}
		}
	}
	PyBuffer_Release(&buf);
	PyBuffer_Release(&table);
	if (wrong) {
		Py_CLEAR(out);
		PyErr_SetString(PyExc_ValueError, wrong);
	}
	return out;
}

static PyMethodDef fast_methods[] = {
	{"apply", fast_apply, METH_VARARGS, apply_doc},
	{"harvest", fast_harvest, METH_VARARGS, harvest_doc},
	{"frames", fast_frames, METH_VARARGS, frames_doc},
	{"write_records", fast_write_records, METH_VARARGS, write_records_doc},
	{NULL, NULL, 0, NULL}
};

static int fast_exec(PyObject *module)
{
	module_state *state = PyModule_GetState(module);

	if (!state)
		return -1;
	state->frame_base = PyType_FromModuleAndSpec(module, &base_spec, NULL);
	if (!state->frame_base)
		return -1;
	if (PyModule_AddObjectRef(module, "FrameBase", state->frame_base) < 0)
		return -1;
	if (PyModule_AddIntConstant(module, "ABI", CAP_ABI) < 0)
		return -1;
	if (PyModule_AddIntConstant(module, "WORDS", CAP_WORDS) < 0)
		return -1;
	if (PyModule_AddStringConstant(module, "VERSION", CAP_VERSION) < 0)
		return -1;
	return 0;
}

static int fast_traverse(PyObject *module, visitproc visit, void *arg)
{
	module_state *state = PyModule_GetState(module);

	if (state)
		Py_VISIT(state->frame_base);
	return 0;
}

static int fast_clear(PyObject *module)
{
	module_state *state = PyModule_GetState(module);

	if (state)
		Py_CLEAR(state->frame_base);
	return 0;
}

static void fast_free(void *module)
{
	fast_clear((PyObject *)module);
}

static PyModuleDef_Slot fast_slots[] = {
	{Py_mod_exec, fast_exec},
	{0, NULL}
};

static struct PyModuleDef fast_module = {
	PyModuleDef_HEAD_INIT,
	"rtl8814au._capture._fast",
	"The C helper of the rtl8814au capture engine: the twins of _py.harvest, _py.frames and _py.write_records,\n"
	"and apply, which reads a radiotap header's raw record where a layout of radiotap.py says.",
	sizeof(module_state),
	fast_methods,
	fast_slots,
	fast_traverse,
	fast_clear,
	fast_free
};

PyMODINIT_FUNC PyInit__fast(void)
{
	return PyModuleDef_Init(&fast_module);
}
