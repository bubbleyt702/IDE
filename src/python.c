/* Runs Python source and returns what it printed, or its traceback. */
#include <Python.h>
#include <stdio.h>
#include <time.h>

#define ZIP "/app0/stdlib.zip"

static char failure[1024]; /* why startup failed; empty if it has not */

/* Returns 0 once Python is running. */
static int start(void) {
    long size = -1;
    FILE *f = fopen(ZIP, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fclose(f);
    }
    freopen("/data/python.log", "w", stderr);

    PyConfig c;
    PyConfig_InitIsolatedConfig(&c);
    c.site_import = 0;
    c.write_bytecode = 0;
    c.install_signal_handlers = 0;
    /* The system random call fails here, so supply the hash seed. */
    c.use_hash_seed = 1;
    c.hash_seed = (unsigned long)time(NULL) & 0xffffffffUL;
    c.module_search_paths_set = 1;
    PyStatus s = PyConfig_SetString(&c, &c.home, L"/app0");
    if (!PyStatus_Exception(s))
        s = PyWideStringList_Append(&c.module_search_paths, L"/app0/stdlib.zip");
    if (!PyStatus_Exception(s))
        s = Py_InitializeFromConfig(&c);
    PyConfig_Clear(&c);
    if (!PyStatus_Exception(s)) return 0;

    /* Short lines, so each fits the Output panel. */
    snprintf(failure, sizeof failure,
             "Python failed to start\nstdlib.zip bytes: %ld\nin: %.60s\n%.75s\n%.75s",
             size, s.func ? s.func : "?",
             s.err_msg ? s.err_msg : "no message",
             s.err_msg && strlen(s.err_msg) > 75 ? s.err_msg + 75 : "");
    fflush(stderr);
    return -1;
}

int py_run(const char *source, char *out, size_t size) {
    static const char *runner =
        "import sys, io, traceback\n"
        "buf = io.StringIO()\n"
        "sys.stdout = sys.stderr = buf\n"
        "try:\n"
        "    exec(compile(SOURCE, 'untitled.py', 'exec'), {'__name__': '__main__'})\n"
        "except BaseException:\n"
        "    traceback.print_exc()\n"
        "RESULT = buf.getvalue()\n";
    /* A failed startup cannot safely be retried in the same process. */
    if (failure[0] || (!Py_IsInitialized() && start() != 0)) {
        snprintf(out, size, "%s", failure);
        return -1;
    }
    PyObject *g = PyDict_New();
    PyObject *src = PyUnicode_FromString(source);
    PyDict_SetItemString(g, "__builtins__", PyEval_GetBuiltins());
    PyDict_SetItemString(g, "SOURCE", src);
    PyObject *r = PyRun_String(runner, Py_file_input, g, g);
    PyObject *text = r ? PyDict_GetItemString(g, "RESULT") : NULL;
    const char *utf8 = text ? PyUnicode_AsUTF8(text) : NULL;
    snprintf(out, size, "%s", utf8 ? utf8 : "Python runner error");
    PyErr_Clear();
    Py_XDECREF(r);
    Py_XDECREF(src);
    Py_DECREF(g);
    return utf8 ? 0 : -1;
}
