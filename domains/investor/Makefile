export PATH := $(HOME)/.elan/bin:$(HOME)/.local/bin:/opt/homebrew/opt/llvm/bin:/opt/homebrew/bin:/usr/local/bin:$(PATH)

CC          ?= clang
CXX         ?= clang++
Z3          ?= $(shell command -v z3 || echo /opt/homebrew/bin/z3)
CFLAGS      := -std=c17 -O3 -Wall -Wextra -Werror -Wpedantic -Wconversion -Iinclude
RING0_CF    := -std=c17 -O2 -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
               -mgeneral-regs-only -fno-jump-tables -mstack-probe-size=65536 \
               -Wall -Wextra -Werror -Wpedantic -Wconversion -Iinclude
LEAN        ?= $(shell command -v lean || echo $(HOME)/.elan/bin/lean)
LEANCHECKER ?= $(shell command -v leanchecker || echo $(HOME)/.elan/bin/leanchecker)
AUDITOR     ?= $(shell command -v auditor || echo $(HOME)/.local/bin/auditor)
OBJDUMP     ?= $(shell command -v objdump || echo /usr/bin/objdump)
PYTHON      ?= python3

BUILD       := build
RING0_O     := $(BUILD)/investor_ring0.o
RING0_OBJS  := $(RING0_O)
TARGET      := $(BUILD)/investor_cli
OLEAN       := $(BUILD)/lean/Investor/BuffettTheory.olean
SMT_PROOFS  := proofs/investor_invariants.smt2

.PHONY: all ring0 check-headers fetch-data selftest test lean z3 oracle report audit verify clean

all: $(TARGET) ring0 check-headers

$(BUILD):
	@mkdir -p $(BUILD)

$(RING0_O): csrc/investor_ring0.c include/investor_ring0.h | $(BUILD)
	$(CC) $(RING0_CF) -c csrc/investor_ring0.c -o $@

ring0: $(RING0_OBJS)
	@for obj in $(RING0_OBJS); do \
		test -z "$$(nm -u "$$obj")" || (echo "ERROR: Undefined symbols in $$obj" && nm -u "$$obj" && exit 1); \
		! $(OBJDUMP) -d "$$obj" | grep -Eq '\b(udiv|sdiv|blr|br|fadd|fsub|fmul|fdiv|scvtf|ucvtf)\b' || \
			(echo "ERROR: Forbidden FPU/SIMD/div/indirect branch in $$obj" && exit 1); \
	done
	@echo "RING0_OBJECT_PASS: $(RING0_OBJS) zero undef, zero heap, zero FPU/div/blr, pure-GPR freestanding"

check-headers:
	$(CC) -std=c17 -Wall -Wextra -Werror -Wpedantic -Wconversion -Iinclude -fsyntax-only include/investor_ring0.h
	$(CXX) -std=c++20 -Wall -Wextra -Werror -Iinclude -x c++-header -fsyntax-only include/investor_ring0.h
	@echo "HEADER_CHECK_PASS: include/investor_ring0.h clean under C17 + C++20"

$(TARGET): csrc/investor_cli.c $(RING0_O) include/investor_ring0.h | $(BUILD)
	$(CC) $(CFLAGS) csrc/investor_cli.c $(RING0_O) -o $@

fetch-data:
	$(PYTHON) adapters/fetch_investor_data.py --out-dir data

selftest: $(TARGET)
	@test -z "$$(./$(TARGET) --help 2>&1 >/dev/null)" || (echo "ERROR: --help emitted stderr" && exit 1)
	@test -z "$$(./$(TARGET) -h 2>&1 >/dev/null)" || (echo "ERROR: -h emitted stderr" && exit 1)
	./$(TARGET) selftest
	./$(TARGET) analyze data/investor_packed.bin

test: selftest oracle

$(OLEAN): theory/lean/Investor/BuffettTheory.lean
	@mkdir -p $(BUILD)/lean/Investor
	$(LEAN) -DwarningAsError=true -o $@ $<

lean: $(OLEAN)
	LEAN_PATH=$(BUILD)/lean $(LEANCHECKER) Investor.BuffettTheory
	@! grep -Eq '\bsorry\b|\bnative_decide\b|\baxiom\b' theory/lean/Investor/BuffettTheory.lean
	@$(PYTHON) -c 'import re; txt=open("theory/lean/Investor/BuffettTheory.lean").read(); thms=re.findall(r"^\s*theorem\s+(\S+)", txt, re.M); assert len(thms)>=14, f"Expected >=14 theorems, got {len(thms)}"; open("$(BUILD)/AxiomAudit.lean","w").write("import Investor.BuffettTheory\n" + "".join(f"#print axioms Investor.BuffettTheory.{t}\n" for t in thms)); print(f"LEAN_AXIOM_AUDIT: {len(thms)} theorems")'
	@ax_out="$$(LEAN_PATH=$(BUILD)/lean $(LEAN) -DwarningAsError=true $(BUILD)/AxiomAudit.lean)"; \
		! printf '%s\n' "$$ax_out" | grep -Eq 'sorryAx|Lean\.ofReduceBool|Lean\.trustCompiler'
	@echo "LEAN_PROOFS_PASS (Investor.BuffettTheory: zero holes, zero custom axioms, leanchecker verified)"

z3: $(SMT_PROOFS)
	@z3_out="$$($(Z3) $(SMT_PROOFS))"; \
		printf '%s\n' "$$z3_out"; \
		test "$$(printf '%s\n' "$$z3_out" | tr '\n' ' ')" = "sat unsat unsat unsat unsat unsat unsat unsat unsat "
	@echo "Z3_QF_NIA_PASS (1 sat anti-vacuity + 8/8 unsat)"

oracle: $(TARGET)
	$(PYTHON) oracles/verify_investor_oracle.py

report: $(TARGET)
	$(PYTHON) experiments/run_buffett_empirical.py

audit: ring0
	$(AUDITOR) scan -C . --bugs --include-untracked --strict
	$(AUDITOR) bug csrc/investor_ring0.c -Iinclude --check-nsw --strict
	$(AUDITOR) bug csrc/investor_cli.c -Iinclude --check-nsw --strict

verify: all selftest lean z3 oracle report audit
	@echo "INVESTOR_VERIFY_ALL_PASS"

clean:
	rm -rf $(BUILD)
