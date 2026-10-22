ENTRY(Reset_Handler)

/* L1116: two 32KB flash banks with a gap, 16KB SRAM. Keep all executable
 * sections in bank0 so settings erase/program in bank1 cannot stall ISRs. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 32K
    SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 16K
}

__StackTop = ORIGIN(SRAM) + LENGTH(SRAM);
__StackLimit = __StackTop - 1024; /* Dedicated MSP/interrupt stack. */
__cb_storage_a__ = 0x00017800;
__cb_storage_b__ = 0x00017C00;

SECTIONS
{
    .intvecs : ALIGN(256) { KEEP(*(.intvecs)) } > FLASH
    .text : ALIGN(4) { *(.text .text.*) *(.rodata .rodata.*) } > FLASH
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
    .ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } > FLASH
    .data : ALIGN(4)
    {
        __data_start__ = .;
        *(.data .data.*)
        . = ALIGN(4);
        __data_end__ = .;
    } > SRAM AT> FLASH
    __data_load__ = LOADADDR(.data);
    .ramfunc : ALIGN(4)
    {
        __ramfunct_start__ = .;
        *(.ramfunc .ramfunc.*)
        . = ALIGN(4);
        __ramfunct_end__ = .;
    } > SRAM AT> FLASH
    __ramfunct_load__ = LOADADDR(.ramfunc);
    .bss (NOLOAD) : ALIGN(8)
    {
        __bss_start__ = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(8);
        __bss_end__ = .;
    } > SRAM
    .noinit (NOLOAD) : ALIGN(8) { *(.noinit .noinit.*) } > SRAM
    __end__ = .;
    /DISCARD/ : { *(.comment) *(.note*) }
}

ASSERT(__end__ <= __StackLimit, "Static RAM overlaps the 1KB interrupt stack")
ASSERT(__cb_storage_b__ + 1024 == 0x00018000, "Invalid L1116 settings region")
