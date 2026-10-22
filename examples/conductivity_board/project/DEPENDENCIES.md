# Build baseline

The fully linked GNU firmware is checked against:

- TI MSPM0 SDK **2.11.00.07**.
- TI's SDK Git revision **20807db79aa17b49f87ab8ec87f6b6d63ee2cb32**.
- SDK-supplied FreeRTOS Kernel **11.2.0**, GCC `ARM_CM0` port, MPU disabled.
- GNU Arm Embedded **14.2.Rel1**, `arm-none-eabi-gcc 14.2.1`.
- Native C11 compiler for the portable host tests.

Install the SDK from [TI](https://www.ti.com/tool/MSPM0-SDK), or use the
[official source repository](https://github.com/TexasInstruments/mspm0-sdk)
at the revision above. Set `SDK` in the Make invocation to that checkout or
installation. No SDK path or tool installation path is stored in project C
sources.

The Makefile compiles the required SDK source directly and uses its startup
vector table. It does not link TI's preconfigured RTOS binary library, copy
the SDK/FreeRTOS into this repository, or assume the L1117 linker allocation
is appropriate for the L1116. The custom L1116 script is part of this example.

Application/device-driver files in this example use the repository license.
External DriverLib/startup sources retain TI's license and FreeRTOS retains
its MIT license in the installed SDK. Preserve those licenses if you later
vendor or redistribute the dependencies.

Application sources are compiled with `-Wall -Wextra -Werror`. SDK sources use
warnings without `-Werror`: GCC 14 reports upstream maybe-uninitialized
warnings in unused timer capture/compare functions. Those sections are removed
by linker garbage collection; the one-shot timer mode is used here.
