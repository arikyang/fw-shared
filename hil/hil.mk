# HIL=1 make run T=測試檔：同一個測試，編譯成 nRF52833 韌體，燒到板子上執行，再收回輸出與結束碼。
# 用法、支援的板子與環境變數：python3 shared/hil/run.py --help
H := $(dir $(lastword $(MAKEFILE_LIST)))
ifndef HIL_PY
$(error 沒有設定 HIL_PY，用法執行 python3 $(H)run.py --help)
endif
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
