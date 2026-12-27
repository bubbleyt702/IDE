/* Runs Python source and returns what it printed, or its traceback.
 * Not called by the editor yet: this step only proves CPython links. */
#include <Python.h>
#include <stdio.h>

static int start(void) {
    PyConfig c;
    PyConfig_InitIsolatedConfig(&c);
    c.site_import = 0;
    c.write_bytecode = 0;
    c.install_signal_handlers = 0;
    c.module_search_paths_set = 1;
    PyWideStringList_Append(&c.module_search_paths, L"/app0/stdlib.zip");
    PyConfig_SetString(&c, &c.home, L"/app0");
    PyStatus s = Py_InitializeFromConfig(&c);
    PyConfig_Clear(&c);
    return PyStatus_Exception(s) ? -1 : 0;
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
    if (!Py_IsInitialized() && start() != 0) {
        snprintf(out, size, "Python failed to start");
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
