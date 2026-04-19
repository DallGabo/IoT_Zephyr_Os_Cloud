SECTION_PROLOGUE(.mbedtls_heap,,)
{
    . = ALIGN(8);
    __mbedtls_heap_start = .;
    *(.mbedtls_heap)
    *(.mbedtls_heap*)
    __mbedtls_heap_end = .;
} > SRAM1