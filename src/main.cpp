#include <Python.h>
#include <cstdio>
#include <orbis/libkernel.h>

static void report_python_status(const PyStatus& status)
{
    if (PyStatus_Exception(status)) {
        std::printf("CPython startup error: %s\n",
                    status.err_msg ? status.err_msg : "unknown error");
    }
}

int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);

    std::printf("\n");
    std::printf("========================================\n");
    std::printf("                 IDE                    \n");
    std::printf("       Native PlayStation 4 app         \n");
    std::printf("========================================\n");
    std::printf("Starting embedded CPython 3.15.3...\n");

    PyConfig config;
    PyConfig_InitPythonConfig(&config);
    config.parse_argv = 0;
    config.install_signal_handlers = 0;
    config.write_bytecode = 0;
    config.user_site_directory = 0;
    config.module_search_paths_set = 1;

    PyStatus status = PyConfig_SetString(&config, &config.program_name, L"/app0/IDE");
    if (!PyStatus_Exception(status)) {
        status = PyConfig_SetString(&config, &config.home, L"/app0/python");
    }
    if (!PyStatus_Exception(status)) {
        status = PyWideStringList_Append(
            &config.module_search_paths,
            L"/app0/python/lib/python3.15");
    }

    if (!PyStatus_Exception(status)) {
        status = Py_InitializeFromConfig(&config);
    }

    report_python_status(status);
    PyConfig_Clear(&config);

    if (PyStatus_Exception(status)) {
        std::printf("Python runtime did not start.\n");
    } else {
        std::printf("CPython runtime initialized.\n");
        PyRun_SimpleString(
            "import sys\n"
            "print('CPython', sys.version)\n"
            "print('IDE Python runtime is ready.')\n"
            "print('Standard library path:', sys.path)\n"
        );
    }

    for (;;) {
        sceKernelUsleep(1000000);
    }

    return 0;
}
