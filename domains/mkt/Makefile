export PATH := $(HOME)/.elan/bin:/opt/homebrew/opt/llvm/bin:/opt/homebrew/bin:/usr/local/bin:$(PATH)

FLOW_DIR ?= ../../../FLOW
MATH_DIR ?= ../../../MATH
CC       ?= clang
CXX      ?= clang++
LEAN_BIN ?= lean
LEANCHECKER ?= leanchecker

CFLAGS   := -std=c17 -O3 -Wall -Wextra -Werror -Iinclude -I$(FLOW_DIR)/core
RING0_CF := -std=c17 -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
            -mgeneral-regs-only -fno-jump-tables -Wall -Wextra -Werror -O2 \
            -Iinclude -I$(FLOW_DIR)/core

BUILD    := build
TARGET   := $(BUILD)/mkt_cli
RING0_O  := $(BUILD)/mkt_ring0.o
LEAN_DIR := $(BUILD)/lean
LEAN_MOD := $(LEAN_DIR)/MktTheory.olean

RING0_HDRS := include/mkt_amm_ring0.h include/mkt_conformal_ring0.h \
              include/mkt_polytope_ring0.h include/mkt_manifold_ring0.h \
              include/mkt_micro_ring0.h include/mkt_surface_ring0.h

FLOW_BIN ?= $(FLOW_DIR)/build/flow
AUDITOR_BIN ?= $(HOME)/.local/bin/auditor

.PHONY: all ring0 check-headers formal test demo clean

all: $(TARGET) ring0 check-headers formal

$(BUILD):
	mkdir -p $(BUILD)

$(LEAN_DIR): | $(BUILD)
	mkdir -p $(LEAN_DIR)

$(RING0_O): src/mkt_ring0.c $(RING0_HDRS) $(MATH_DIR)/include/math_polytope_ring0.h $(FLOW_DIR)/core/flow.h $(FLOW_DIR)/core/flow_opt_params.h $(FLOW_DIR)/core/flow_cholesky_sdd.h | $(BUILD)
	$(CC) $(RING0_CF) -c src/mkt_ring0.c -o $@

ring0: $(RING0_O)
	@echo "=== [MKT Ring-0 Gate] Pure-GPR Freestanding Audit (0 undef, 0 udiv, 0 FPU/SIMD, 0 br/blr) ==="
	@test -z "$$(nm -u $(RING0_O))" || (echo "ERROR: Undefined external symbols in $(RING0_O):" && nm -u $(RING0_O) && exit 1)
	@! objdump -d $(RING0_O) | grep -Eq '[[:space:]](udiv|sdiv|divq?|idivq?|blr|br)[[:space:]]' || \
		(echo "ERROR: Division or indirect branch/call leaked into $(RING0_O)!" && objdump -d $(RING0_O) && exit 1)
	@! objdump -d $(RING0_O) | grep -Eq '([[:space:]]|%)(fadd|fsub|fmul|fdiv|scvtf|ucvtf|fcvtzs|fcvtzu|fcmp|fmov|addsd|subsd|mulsd|divsd|cvtsi2sd|cvttsd2si|xmm[0-9]|ymm[0-9]|zmm[0-9])' || \
		(echo "ERROR: FPU/SIMD instruction leaked into $(RING0_O)!" && objdump -d $(RING0_O) && exit 1)
	@echo "  [PASS] $(RING0_O): zero undefined symbols, zero udiv/sdiv/blr, zero FPU/SIMD"

check-headers:
	$(CC) -std=c17 -Wall -Wextra -Werror -Wno-unused-function -I$(FLOW_DIR)/core -Iinclude -fsyntax-only $(RING0_HDRS)
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Wno-unused-function -iquote $(FLOW_DIR)/core -iquote include -x c++-header -fsyntax-only $(RING0_HDRS)
	@echo "  [PASS] mkt_{amm,conformal,polytope,manifold,micro,surface}_ring0.h clean under C17 + C++20"

$(TARGET): src/mkt_cli.c $(RING0_HDRS) $(MATH_DIR)/include/math_polytope_ring0.h $(FLOW_DIR)/core/flow.h $(FLOW_DIR)/core/flow_cholesky_sdd.h | $(BUILD)
	$(CC) $(CFLAGS) src/mkt_cli.c -lm -o $@

$(LEAN_MOD): lean/MktTheory.lean | $(LEAN_DIR)
	$(LEAN_BIN) -DwarningAsError=true --root=lean -o $@ $<

formal: $(RING0_O) $(LEAN_MOD)
	@echo "=== [MKT v4.0 Formal Gate] Lean 4 + leanchecker, ArenaSchema, FIR Miter Equiv, Z3 Falsification & NSW-0 ==="
	@mkdir -p $(BUILD)
	LEAN_PATH=$(LEAN_DIR) $(LEANCHECKER) MktTheory
	@! grep -E '\bsorry\b|\bnative_decide\b' lean/MktTheory.lean || (echo "ERROR: forbidden sorry/native_decide in lean/MktTheory.lean" >&2 && exit 1)
	@python3 -c 'import re; thms=re.findall(r"^\s*theorem\s+(\S+)", open("lean/MktTheory.lean").read(), re.M); assert len(thms) >= 12, f"Expected >=12 Lean theorems, got {len(thms)}"; open("$(BUILD)/AxiomAudit.lean","w").write("import MktTheory\n" + "".join(f"#print axioms MktTheory.{t}\n" for t in thms)); print(f"  [LEAN-AUDIT] {len(thms)} theorems queued for axiom check")'
	@ax="$$(LEAN_PATH=$(LEAN_DIR) $(LEAN_BIN) -DwarningAsError=true $(BUILD)/AxiomAudit.lean)" && \
		! printf '%s\n' "$$ax" | grep -qE 'sorryAx|Lean\.ofReduceBool|Lean\.trustCompiler' || \
		(echo "ERROR: sorryAx or native_decide axiom detected!" >&2 && exit 1)
	@echo "  [PASS] lean/MktTheory.lean verified with lean + leanchecker (0 sorryAx, 0 native_decide)"
	"$(FLOW_BIN)" schema check ir/mkt_wire.fspec
	"$(FLOW_BIN)" schema emit c17 ir/mkt_wire.fspec $(BUILD)/mkt_wire.h
	"$(FLOW_BIN)" schema emit smt2 ir/mkt_wire.fspec $(BUILD)/mkt_wire_schema.smt2
	@test "$$(z3 -T:5 $(BUILD)/mkt_wire_schema.smt2 | head -n 1)" = "unsat"
	"$(FLOW_BIN)" fir asm ir/mkt_box_width_a.fasm $(BUILD)/mkt_box_a.fir
	"$(FLOW_BIN)" fir asm ir/mkt_box_width_b.fasm $(BUILD)/mkt_box_b.fir
	"$(FLOW_BIN)" fir equiv $(BUILD)/mkt_box_a.fir $(BUILD)/mkt_box_b.fir $(BUILD)/mkt_box_equiv.smt2
	@test "$$(z3 -T:5 $(BUILD)/mkt_box_equiv.smt2 | head -n 1)" = "unsat"
	@z3 -T:5 proofs/mkt_falsify.smt2 > $(BUILD)/mkt_falsify.out
	@! grep -qiE "(timeout|unknown|unsupported|\(error)" $(BUILD)/mkt_falsify.out
	@test "$$(grep -cxE "sat|unsat" $(BUILD)/mkt_falsify.out)" -eq 8
	@if [ -x "$(AUDITOR_BIN)" ]; then "$(AUDITOR_BIN)" bug src/mkt_ring0.c -Iinclude -I$(FLOW_DIR)/core --check-nsw --strict; fi

test: $(TARGET) ring0 check-headers formal
	./$(TARGET) selftest

demo: test
	@if [ ! -f data/time_blind_events.csv ]; then python3 tools/export_time_events.py; fi
	./$(TARGET) demo --csv data/time_blind_events.csv --bin data/time_blind_events.mktt --report MKT_VERIFICATION_REPORT.md
	python3 oracles/mkt_oracle.py

clean:
	rm -rf $(BUILD)
