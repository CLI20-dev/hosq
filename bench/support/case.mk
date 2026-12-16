format := $(notdir $(abspath ..))
case := $(notdir $(CURDIR))
target := $(format)_$(subst -,_,$(case))
build := ../../../build/bench

.PHONY: main clean
main:
	../../setup.sh "$(target)"
	ln -sfn "$(build)/$(target)" main

clean:
	$(RM) main
