#include <cstdio>
#include <orbis/libkernel.h>

int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);

    std::printf("\n");
    std::printf("========================================\n");
    std::printf("                 IDE                    \n");
    std::printf("       Native PlayStation 4 app         \n");
    std::printf("========================================\n");
    std::printf("OpenOrbis application bootstrap started.\n");
    std::printf("CPython runtime: not integrated yet.\n");
    std::printf("This build validates the native app entry point.\n");

    for (;;)
    {
        sceKernelUsleep(1000000);
    }

    return 0;
}
