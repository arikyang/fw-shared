# make run T=測試檔：建置並執行一個測試
# 測試開頭寫「只在電腦上跑」的（例如 RAM 放不下），設了 HIL=1 也在電腦上跑，結果不能當成實機測過
ifneq ($(and $(HIL),$(if $(shell head -3 $(T) | grep 只在電腦上跑),,板子)),)
include hil/hil.mk
else
INC := -I. $(addprefix -I,$(wildcard modules/*))
run:
	@mkdir -p build && gcc -std=gnu11 -O1 -g -Wall -Wextra $(INC) $(T) $(wildcard modules/*/*.c) -o build/t && ./build/t
endif
