CC      ?= cc
CFLAGS  ?= -O2 -g
override CFLAGS += -std=c11 -Wall -Wextra -Werror -Iinclude -Isrc -Ikernels
BUILD   ?= build

SRC   := $(wildcard src/*.c src/kernels/*.c src/front/*.c)
OBJ   := $(SRC:src/%.c=$(BUILD)/obj/%.o)
# The standard set of kernels (ADR 0029): a library of its own, and no part of libquad.a.
KSRC  := $(wildcard kernels/*.c)
KOBJ  := $(KSRC:kernels/%.c=$(BUILD)/obj/std/%.o)
TSRC  := $(wildcard tests/*.c)
TOBJ  := $(TSRC:tests/%.c=$(BUILD)/obj/tests/%.o)
HDR   := $(wildcard include/quad/*.h) $(wildcard src/*.h) $(wildcard src/front/*.h) $(wildcard tests/*.h) tests/tests.def \
         $(wildcard kernels/*.h)

.PHONY: all test asan clean

all: $(BUILD)/libquad.a $(BUILD)/libquadkernels.a $(BUILD)/test $(BUILD)/quad

$(BUILD)/obj/%.o: src/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/obj/tests/%.o: tests/%.c $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Itests -c $< -o $@

# The library of a standard kernel (ADR 0029, decision 13): kernels/NAME.quad becomes a C string, and the kernel
# carries it. Each line of the source is one string with a line end.
.PRECIOUS: $(BUILD)/obj/std/%.quad.inc
$(BUILD)/obj/std/%.quad.inc: kernels/%.quad
	@mkdir -p $(dir $@)
	sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $< > $@

$(BUILD)/obj/std/%.o: kernels/%.c $(BUILD)/obj/std/%.quad.inc $(HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -I$(BUILD)/obj/std -c $< -o $@

$(BUILD)/libquad.a: $(OBJ)
	ar rcs $@ $^

$(BUILD)/libquadkernels.a: $(KOBJ)
	ar rcs $@ $^

$(BUILD)/test: $(TOBJ) $(BUILD)/libquadkernels.a $(BUILD)/libquad.a
	$(CC) $(CFLAGS) $(TOBJ) $(BUILD)/libquadkernels.a $(BUILD)/libquad.a -o $@

# The command-line tool: quad check, quad ir, quad run.
$(BUILD)/quad: tools/quad.c $(BUILD)/libquadkernels.a $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) tools/quad.c $(BUILD)/libquadkernels.a $(BUILD)/libquad.a -o $@

test: $(BUILD)/test
	./$(BUILD)/test

# The same tests with the address and undefined-behaviour sanitizers.
asan:
	$(MAKE) BUILD=build/asan CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all" test

clean:
	rm -rf build
