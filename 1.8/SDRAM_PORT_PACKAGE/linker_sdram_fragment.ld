/* Add to MEMORY in both *_FLASH.ld and *_RAM.ld */
SDRAM (xrw) : ORIGIN = 0xC0000000, LENGTH = 32M

/* Add to SECTIONS before /DISCARD/ in both *_FLASH.ld and *_RAM.ld */
.RAM_SDRAM (NOLOAD) :
{
  . = ALIGN(4);
  *(.RAM_SDRAM)
  *(.RAM_SDRAM*)
  . = ALIGN(4);
} >SDRAM
