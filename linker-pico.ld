ENTRY(_reset_handler)

MEMORY
{
    FLASH (rx) : ORIGIN = 0x10000000, LENGTH = 2048K
    RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 264K
}

SECTIONS
{
    .boot2 :
    {
        KEEP(*(.boot2))
    } > FLASH

    .text :
    {
        KEEP(*(.vectors))
        *(.text .text*)
        *(.rodata .rodata*)
    } > FLASH

    .data :
    {
        __data_start__ = .;
        *(.data .data*)
        __data_end__ = .;
    } > RAM AT > FLASH

    __data_load__ = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        __bss_start__ = .;
        *(.bss .bss*)
        *(COMMON)
        __bss_end__ = .;
    } > RAM

    __stack_top__ = ORIGIN(RAM) + LENGTH(RAM);
}
