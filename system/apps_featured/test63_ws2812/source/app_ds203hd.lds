MEMORY
{
/*  rom (rx)  : ORIGIN = 0x0801ed00, LENGTH = 60K*/
  /* stay low: DS203HD HW 2.72 has 256 KB flash (STM32F103VC), HW 2.8x keeps
     the FPGA bitstream in flash from 0x0805C800;
     firmware with USB pipe ends below 0x08014000 */
  rom (rx) : ORIGIN = 0x08014100, LENGTH = 80K

  ram (rwx) : ORIGIN = 0x20004800, LENGTH = 16K
  null (rwx): ORIGIN = 0x00001000, LENGTH = 4K
}

/* _estack = ORIGIN(ram)+LENGTH(ram)-0x100; */

SECTIONS
  {
    .text : {
      *(.entry)
      *(.text*)        /* Program code */
      *(.rodata*)      /* Read only data */
    } >rom

    .data : {
      *(.data*)        /* Data memory */
/*      *(.dynamic*) */
    } >ram AT >rom

  .bss : {
    *(.bss*)         /* Zero-filled run time allocate data memory */
    } >ram

  .rel.plt : { *(.rel.plt)  } > rom
  .plt : { *(.plt) } > rom
  .got : { *(.got.plt) *(.got) } > ram /* relocation fixed by memory write! */
  .dynsym : { *(.dynsym) } > null
  .dynstr : { *(.dynstr) } > null

  }  

