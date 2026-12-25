# HIL=1 make run T=測試檔：同一個測試，編譯成 nRF52833 韌體，燒到板子上執行，再收回輸出與結束碼。
# 需要環境變數 HIL_PY（Windows 的 python，要有 pyserial）、HIL_CC（arm-none-eabi-gcc 的 Windows 路徑）、HIL_SN（J-Link 序號），
# 並用 WSLENV=HIL_PY:HIL_CC:HIL_SN 傳給 Windows。暫存目錄要放在 Linux 端
H := $(dir $(lastword $(MAKEFILE_LIST)))
MODS := $(wildcard $(H)../modules/*)
HSRC := $(wildcard src/*.c vendor/hil.c) $(foreach m,$(MODS),$(wildcard $(m)/*.c)) $(H)start.c $(H)sim.c
HINC := $(addprefix -I,$(wildcard vendor include src tests) $(H) $(H)include $(H).. $(MODS))
# 重播要抹除 Flash 幾千次，會磨壞晶片也跑不完，改用 RAM
HDEF := $(if $(findstring replay,$(T)),-DHIL_NV_RAM)
ID := $(shell od -An -N4 -tx4 /dev/urandom | tr -d ' ')
run:
	@rm -rf build && mkdir -p build
	@"$(HIL_PY)" $(H)run.py $(ID) -std=gnu11 -O1 -g -Wall -Wextra -Wno-format -Wno-pedantic -mcpu=cortex-m4 -mthumb -ffunction-sections -fdata-sections -fno-common \
	  -DHIL_ID=0x$(ID)u $(HDEF) $(HINC) $(T) $(HSRC) -nostartfiles -T $(H)nrf52833.ld -Wl,--gc-sections
