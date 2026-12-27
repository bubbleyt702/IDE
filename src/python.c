/* Runs Python source and returns what it printed, or its traceback. */
#include <Python.h>
#include <stdio.h>
#include <time.h>

#define LOG "/data/python.log"

static char failure[1024]; /* why startup failed; empty if it has not */
static int logOpen;

/* Puts the error and the end of Python's log into failure. The Output
 * panel keeps the last lines, which is where a traceback names its cause. */
static void explain(const char *msg) {
    char tail[601];
    size_t n = 0;
    fflush(stderr);
    FILE *f = fopen(LOG, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long len = ftell(f);
        fseek(f, len > 600 ? len - 600 : 0, SEEK_SET);
        n = fread(tail, 1, 600, f);
        fclose(f);
    }
    while (n && tail[n - 1] == '\n') n--;
    tail[n] = 0;
    /* Keep only the last five lines. */
    char *from = tail + n;
    for (int lines = 0; from > tail; from--)
        if (from[-1] == '\n' && ++lines == 5) break;
    snprintf(failure, sizeof failure, "Python failed: %.60s\n%s", msg,
             n ? from : logOpen ? "(python.log is empty)" : "(cannot write python.log)");
}

/* Returns 0 once Python is running. */
static int start(void) {
    logOpen = freopen(LOG, "w", stderr) != NULL;

    PyConfig c;
    PyConfig_InitIsolatedConfig(&c);
    c.site_import = 0;
    c.write_bytecode = 0;
    c.install_signal_handlers = 0;
    /* The system random call fails here, so supply the hash seed. */
    c.use_hash_seed = 1;
    c.hash_seed = (unsigned long)time(NULL) & 0xffffffffUL;
    c.module_search_paths_set = 1;

    /* Give every path, so Python has nothing to search for. */
    PyStatus s = PyConfig_SetString(&c, &c.home, L"/app0");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.program_name, L"/app0/eboot.bin");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.executable, L"/app0/eboot.bin");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.base_executable, L"/app0/eboot.bin");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.prefix, L"/app0");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.exec_prefix, L"/app0");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.base_prefix, L"/app0");
    if (!PyStatus_Exception(s)) s = PyConfig_SetString(&c, &c.base_exec_prefix, L"/app0");
    if (!PyStatus_Exception(s))
        s = PyWideStringList_Append(&c.module_search_paths, L"/app0/stdlib.zip");
    if (!PyStatus_Exception(s))
        s = Py_InitializeFromConfig(&c);
    PyConfig_Clear(&c);
    if (!PyStatus_Exception(s)) return 0;

    explain(s.err_msg ? s.err_msg : "no message");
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
