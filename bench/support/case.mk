# Each case builds its own main.cc. The build tree caches dependencies and fixtures.
root := $(abspath ../../..)
format := $(notdir $(abspath ..))
case := $(notdir $(CURDIR))
target := $(format)_$(subst -,_,$(case))
input := $(case).$(format)
build := $(root)/build/bench

.PHONY: main clean
main:
ifdef HOSQ_BENCH_GLAZE_INCLUDE
	cmake -S ../.. -B "$(build)" -G Ninja -DCMAKE_BUILD_TYPE=Release \
	  -DHOSQ_BENCH_READ_DIR= \
	  -DYYJSON_SOURCE="$(YYJSON_SOURCE)" -DHOSQ_BENCH_GLAZE_INCLUDE="$(HOSQ_BENCH_GLAZE_INCLUDE)"
	cmake --build "$(build)" --target "$(target)"
	test -e "$(input)" || cp -n "$(build)/read/$(format)/$(case)/input.$(format)" "$(input)"
	ln -sfn "../../../build/bench/$(target)" main
else
	cd "$(root)" && nix develop .\#bench -c make -C "bench/$(format)/$(case)" main
endif

clean:
	$(RM) main
