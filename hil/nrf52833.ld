/* nRF52833：最後兩頁 Flash 留給設定保存。 */
MEMORY { FLASH (rx) : ORIGIN = 0, LENGTH = 0x7E000   RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 128K }
ENTRY(Reset_Handler)
_top = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini)) . = ALIGN(4); } > FLASH
  .ARM.exidx : { *(.ARM.exidx*) . = ALIGN(4); } > FLASH
  _sidata = LOADADDR(.data);
  .data : { . = ALIGN(8); _sdata = .; *(.ramfunc*) *(.data*) . = ALIGN(4); _edata = .; } > RAM AT > FLASH
  .bss (NOLOAD) : { _sbss = .; *(.bss*) *(COMMON) . = ALIGN(8); _ebss = .; _heap = .; . += 3K; _eheap = .; } > RAM
  .simbss (NOLOAD) : { _ssim = .; *(.simbss*) . = ALIGN(8); _esim = .; } > RAM
  .noinit (NOLOAD) : { *(.noinit*) . = ALIGN(8); _end_ram = .; } > RAM
  ASSERT(_top - _end_ram >= 8K, "RAM 不夠：堆疊少於 8K")
}
