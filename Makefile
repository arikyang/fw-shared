# make run T=測試檔：建置並執行一個測試
ifdef HIL
include hil/hil.mk
else
INC := -I. $(addprefix -I,$(wildcard modules/*))
run:
	@mkdir -p build && gcc -std=gnu11 -O1 -g -Wall -Wextra $(INC) $(T) $(wildcard modules/*/*.c) -o build/t && ./build/t
endif
