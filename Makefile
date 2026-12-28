CC      ?= cc
CFLAGS  ?= -O2 -g
override CFLAGS += -D_POSIX_C_SOURCE=200809L -pthread -std=c11 -Wall -Wextra -Werror -Iinclude -Isrc -Ikernels
BUILD   ?= build

SRC   := $(wildcard src/*.c src/kernels/*.c src/front/*.c src/observe/*.c)
OBJ   := $(SRC:src/%.c=$(BUILD)/obj/%.o)
# The standard set of kernels (ADR 0029): a library of its own, and no part of libquad.a.
KSRC  := $(wildcard kernels/*.c)
KOBJ  := $(KSRC:kernels/%.c=$(BUILD)/obj/std/%.o)
TSRC  := $(wildcard tests/*.c)
TOBJ  := $(TSRC:tests/%.c=$(BUILD)/obj/tests/%.o)
HDR   := $(wildcard include/quad/*.h) $(wildcard src/*.h) $(wildcard src/front/*.h) $(wildcard src/observe/*.h) $(wildcard tests/*.h) tests/tests.def \
         $(wildcard kernels/*.h)

.PHONY: all test asan clean

all: $(BUILD)/libquad.a $(BUILD)/libquadkernels.a $(BUILD)/test $(BUILD)/quad

$(BUILD)/obj/%.o: src/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/obj/tests/%.o: tests/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Itests -MMD -MP -c $< -o $@

$(BUILD)/obj/std/%.o: kernels/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/libquad.a: $(OBJ)
	ar rcs $@ $^

$(BUILD)/libquadkernels.a: $(KOBJ)
	ar rcs $@ $^

$(BUILD)/test: $(TOBJ) $(BUILD)/libquadkernels.a $(BUILD)/libquad.a
	$(CC) $(CFLAGS) $(TOBJ) $(BUILD)/libquadkernels.a $(BUILD)/libquad.a -lm -o $@

$(BUILD)/legacy-client: tests/clients/legacy.c $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) tests/clients/legacy.c $(BUILD)/libquad.a -lm -o $@

# The command-line tool: quad check, quad ir, quad run.
$(BUILD)/quad: tools/quad.c tools/plan_cli.c tools/time_cli.c tools/commit_cli.c tools/symbolic_cli.c tools/plan_cli.h $(BUILD)/libquadkernels.a $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) tools/quad.c tools/plan_cli.c tools/time_cli.c tools/commit_cli.c tools/symbolic_cli.c $(BUILD)/libquadkernels.a $(BUILD)/libquad.a -lm -o $@

.PHONY: production-test
production-test: $(BUILD)/test $(BUILD)/quad $(BUILD)/legacy-client $(BUILD)/observer-example $(BUILD)/observer-bench $(BUILD)/plan-bench $(BUILD)/plan-memory $(BUILD)/profile-bench
	./$(BUILD)/test
	sh tests/production.sh ./$(BUILD)/quad
	sh tests/workers.sh ./$(BUILD)/quad
	sh tests/combined.sh ./$(BUILD)/quad
	sh tests/integration.sh ./$(BUILD)/quad
	sh tests/compat.sh ./$(BUILD)/quad ./$(BUILD)/legacy-client
	sh tests/adoption.sh ./$(BUILD)/quad ./$(BUILD)/observer-example
	sh tests/serial.sh ./$(BUILD)/quad ./$(BUILD)/observer-bench
	sh tests/scale.sh ./$(BUILD)/plan-memory ./$(BUILD)/plan-bench ./$(BUILD)/profile-bench

test: production-test research

# The same tests with the address and undefined-behaviour sanitizers.
asan:
	$(MAKE) BUILD=build/asan CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all" test

clean:
	rm -rf build

# Run the finite semantic checks alone or as part of the normal test suite.
.PHONY: research
RESEARCH := $(wildcard proto/semantics/*.c)
$(BUILD)/research: $(RESEARCH) proto/semantics/lab.h $(BUILD)/libquad.a
	$(CC) $(CFLAGS) $(RESEARCH) $(BUILD)/libquad.a -lm -o $@

research: $(BUILD)/research observations interfaces plan-test
	./$(BUILD)/research

# Second research series. Reuse the stateless test clock for boundary checks.
.PHONY: observations observation-bench
OBS_SRC := $(wildcard proto/observations/*.c) proto/semantics/commit.c
$(BUILD)/observations: $(OBS_SRC) $(wildcard proto/observations/*.h) proto/semantics/lab.h $(BUILD)/libquad.a
	$(CC) $(CFLAGS) $(OBS_SRC) $(BUILD)/libquad.a -lm -o $@

observations: $(BUILD)/observations
	./$(BUILD)/observations

observation-bench: $(BUILD)/observations
	QUAD_OBS_BENCH=1 ./$(BUILD)/observations

.PHONY: dynamic dynamic-bench
dynamic: $(BUILD)/observations
	QUAD_DYNAMIC_ONLY=1 ./$(BUILD)/observations

dynamic-bench: $(BUILD)/observations
	QUAD_DYNAMIC_ONLY=1 QUAD_DYNAMIC_BENCH=1 ./$(BUILD)/observations

.PHONY: nonlinear nonlinear-bench
nonlinear: $(BUILD)/observations
	QUAD_NONLINEAR_ONLY=1 ./$(BUILD)/observations

nonlinear-bench: $(BUILD)/observations
	QUAD_NONLINEAR_ONLY=1 QUAD_NONLINEAR_BENCH=1 ./$(BUILD)/observations

.PHONY: moving moving-bench
moving: $(BUILD)/observations
	QUAD_MOVING_ONLY=1 ./$(BUILD)/observations

moving-bench: $(BUILD)/observations
	QUAD_MOVING_ONLY=1 QUAD_MOVING_BENCH=1 ./$(BUILD)/observations

.PHONY: infer
infer: export QUAD_LAW_NAME = $(LAW)
infer: export QUAD_LAW_FILE = $(LAW_FILE)
infer: $(BUILD)/observations
	QUAD_INFER_ONLY=1 ./$(BUILD)/observations

.PHONY: recovery
recovery: $(BUILD)/observations
	QUAD_RECOVERY_ONLY=1 ./$(BUILD)/observations

.PHONY: recovery-bench
recovery-bench: $(BUILD)/observations
	QUAD_RECOVERY_ONLY=1 QUAD_TRACE_BENCH=1 ./$(BUILD)/observations

.PHONY: history
history: $(BUILD)/observations
	QUAD_HISTORY_ONLY=1 ./$(BUILD)/observations

.PHONY: history-bench
history-bench: $(BUILD)/observations
	QUAD_HISTORY_ONLY=1 QUAD_HISTORY_BENCH=1 ./$(BUILD)/observations

.PHONY: restart
restart: $(BUILD)/observations
	QUAD_RESTART_ONLY=1 ./$(BUILD)/observations

.PHONY: affine
affine: $(BUILD)/observations
	QUAD_AFFINE_ONLY=1 ./$(BUILD)/observations

.PHONY: switching
switching: $(BUILD)/observations
	QUAD_SWITCH_ONLY=1 ./$(BUILD)/observations

.PHONY: precision
precision: $(BUILD)/observations $(BUILD)/test
	QUAD_WORD_SWEEP=1 ./$(BUILD)/test test_word_precision
	QUAD_INFER_ONLY=1 QUAD_PRECISION_SWEEP=1 ./$(BUILD)/observations

# Interaction and observation experiments use the same front end.
INTERFACE_SRC := $(wildcard proto/interfaces/*.c) proto/observations/source.c proto/observations/watch.c
$(BUILD)/interfaces: $(INTERFACE_SRC) $(wildcard proto/interfaces/*.h) proto/observations/check.h proto/observations/watch.h $(BUILD)/libquad.a
	$(CC) $(CFLAGS) $(INTERFACE_SRC) $(BUILD)/libquad.a -lm -o $@

INTERFACE_CASES := causal composition modes delivery measure operations publication cost early \
                   primitives recursion joint shape indexed trajectory interior
.PHONY: interfaces $(INTERFACE_CASES)
interfaces: $(BUILD)/interfaces
	./$(BUILD)/interfaces

$(INTERFACE_CASES): $(BUILD)/interfaces
	./$(BUILD)/interfaces $@

INTERFACE_BENCH := shape-bench indexed-bench interior-bench cost-bench
.PHONY: $(INTERFACE_BENCH)
$(INTERFACE_BENCH): $(BUILD)/interfaces
	QUAD_INTERFACE_BENCH=1 ./$(BUILD)/interfaces $(patsubst %-bench,%,$@)

# Source-driven observation planner. The production CLI is independent.
PLANNER := $(wildcard proto/plan/*.c) proto/interfaces/projection.c proto/observations/source.c \
           proto/interfaces/rules.c proto/interfaces/recursion.c \
           proto/observations/infer.c proto/observations/linear.c proto/observations/watch.c
PLAN_HEADERS := $(wildcard proto/plan/*.h) $(wildcard proto/observations/*.h) proto/interfaces/projection.h proto/interfaces/rules.h proto/interfaces/lab.h proto/observations/check.h \
                $(BUILD)/plan_schema.h

# Carry the role declarations with the executable. An input program
# can live anywhere and cannot replace the planner's schema by accident.
$(BUILD)/plan_schema.h: proto/plan/schema.quad
	@mkdir -p $(dir $@)
	@sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $< > $@.tmp && mv $@.tmp $@

$(BUILD)/quad-plan: $(PLANNER) $(PLAN_HEADERS) $(BUILD)/libquad.a
	$(CC) $(CFLAGS) -DQ_PLAN_ONLY -I$(BUILD) $(PLANNER) $(BUILD)/libquad.a -lm -o $@

.PHONY: plan
plan: $(BUILD)/quad-plan

PLAN_CORE := $(filter-out proto/plan/main.c,$(PLANNER))
PLAN_TESTS := $(wildcard proto/plan/tests/*.c)
$(BUILD)/plan-test: $(PLAN_CORE) $(PLAN_TESTS) $(PLAN_HEADERS) $(BUILD)/libquad.a
	$(CC) $(CFLAGS) -DQ_PLAN_ONLY -I$(BUILD) -Iproto/plan $(PLAN_CORE) $(PLAN_TESTS) $(BUILD)/libquad.a -lm -o $@

.PHONY: plan-test
plan-test: $(BUILD)/quad-plan $(BUILD)/plan-test
	sh proto/plan/test.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/compose.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/rules.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/symbolic.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/fidelity.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/authority.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/parallel.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/scale.sh ./$(BUILD)/quad-plan
	sh proto/plan/tests/combined.sh ./$(BUILD)/quad-plan
	./$(BUILD)/plan-test

.PHONY: plan-bench
plan-bench: $(BUILD)/quad-plan
	sh proto/plan/bench.sh ./$(BUILD)/quad-plan

.PHONY: plan-demo
plan-demo: $(BUILD)/quad-plan
	./$(BUILD)/quad-plan explain proto/plan/examples/shift.quad
	./$(BUILD)/quad-plan witness proto/plan/examples/shift.quad
	./$(BUILD)/quad-plan run proto/plan/examples/shift.quad proto/plan/examples/switch.trace --decisions --verify
	./$(BUILD)/quad-plan run proto/plan/examples/correlation.quad proto/plan/examples/narrow.trace --verify

.PHONY: components-bench
components-bench: $(BUILD)/quad-plan
	sh proto/plan/tests/components-bench.sh ./$(BUILD)/quad-plan

.PHONY: scale-bench
scale-bench: $(BUILD)/quad-plan
	sh proto/plan/scale-bench.sh ./$(BUILD)/quad-plan

-include $(OBJ:.o=.d) $(TOBJ:.o=.d) $(KOBJ:.o=.d)

$(BUILD)/observer-bench: tools/observer_bench.c $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) tools/observer_bench.c $(BUILD)/libquad.a -lm -o $@

.PHONY: serial-bench
serial-bench: $(BUILD)/observer-bench $(BUILD)/quad
	sh tests/serial.sh ./$(BUILD)/quad ./$(BUILD)/observer-bench
	./$(BUILD)/observer-bench

# Measure requested bytes separately. Only the accounting binary
# replaces the observer's allocator. The timing binary uses libquad.
BENCH_SRC = tools/plan_bench.c tools/plan_workload.c
METER_OBJ := $(patsubst src/observe/%.c,$(BUILD)/meter/%.o,$(wildcard src/observe/*.c))
$(BUILD)/meter/%.o: src/observe/%.c tools/bench_meter.h Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DQUAD_METER_ALLOCATIONS -include tools/bench_meter.h -MMD -MP -c $< -o $@

-include $(METER_OBJ:.o=.d)

$(BUILD)/plan-memory: $(BENCH_SRC) tools/plan_bench.h tools/bench_meter.c tools/bench_meter.h $(METER_OBJ) $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) -DQUAD_BENCH_MEMORY $(BENCH_SRC) tools/bench_meter.c $(METER_OBJ) $(BUILD)/libquad.a -lm -o $@

$(BUILD)/plan-bench: $(BENCH_SRC) tools/plan_bench.h tools/bench_meter.h tools/plan_oracle.c $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) $(BENCH_SRC) tools/plan_oracle.c $(BUILD)/libquad.a -lm -o $@

.PHONY: production-bench
production-bench: $(BUILD)/plan-bench $(BUILD)/plan-memory
	./$(BUILD)/plan-memory >$(BUILD)/plan-usage.txt
	./$(BUILD)/plan-bench <$(BUILD)/plan-usage.txt

$(BUILD)/profile-bench: tools/profile_bench.c tools/plan_bench.h tools/plan_workload.c $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) tools/profile_bench.c tools/plan_workload.c $(BUILD)/libquad.a -lm -o $@

.PHONY: profile-bench
profile-bench: $(BUILD)/profile-bench
	./$(BUILD)/profile-bench

$(BUILD)/observer-example: examples/observer.c $(BUILD)/libquad.a $(HDR)
	$(CC) $(CFLAGS) examples/observer.c $(BUILD)/libquad.a -lm -o $@

.PHONY: observer-example
observer-example: $(BUILD)/observer-example
	./$(BUILD)/observer-example

.PHONY: standalone-test tsan
standalone-test:
	sh tests/standalone.sh

tsan:
	$(MAKE) BUILD=build/tsan CC=clang CFLAGS="-O1 -g -fsanitize=thread -fno-omit-frame-pointer" production-test
