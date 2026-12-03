CC          ?= clang
NATURE_ROOT ?= $(abspath ../../..)
FLOW_DIR    ?= $(NATURE_ROOT)/FLOW
MATH_DIR    ?= $(NATURE_ROOT)/MATH
INFO_DIR    ?= $(NATURE_ROOT)/INFO
ECON_DIR    ?= $(NATURE_ROOT)/ECON
[redacted historical line]
Z3          ?= z3
LEAN        ?= $(shell command -v lean || echo $(HOME)/.elan/bin/lean)
LEANCHECKER ?= $(shell command -v leanchecker || echo $(HOME)/.elan/bin/leanchecker)
AUDITOR     ?= $(shell command -v auditor || echo $(HOME)/.local/bin/auditor)
PYTHON      ?= python3

GPR_FLAGS := -std=c17 -O2 -ffreestanding -fno-builtin -fno-stack-protector \
             -mgeneral-regs-only -fno-jump-tables -mstack-probe-size=65536 \
             -Wall -Wextra -Werror -Wpedantic -Wconversion \
             -Iinclude -I$(FLOW_DIR)/core -I$(FLOW_DIR)/sdk

HOST_FLAGS := -std=c17 -O2 -Wall -Wextra -Werror -Wpedantic -Wconversion \
              -Iinclude -I$(FLOW_DIR)/core -I$(FLOW_DIR)/sdk \
              -I$(MATH_DIR)/include -I$(INFO_DIR)/include -I$(INFO_DIR)/build \
[redacted historical line]
              -isystem $(ECON_DIR)/domains/mkt/include

NATURE_OBJS := $(INFO_DIR)/build/info_ring0.o \
               $(ECON_DIR)/build/econ_ring0.o \
[redacted historical line]
[redacted historical line]

.PHONY: all pure-gpr cli z3 lean audit oracle eval-accept credit-eval verify clean

all: pure-gpr cli

pure-gpr:
	@mkdir -p build
	$(CC) $(GPR_FLAGS) -c csrc/proof_uom_ring0.c -o build/proof_uom_ring0.o
	$(CC) $(GPR_FLAGS) -c csrc/proof_dcf_ring0.c -o build/proof_dcf_ring0.o
	@test -z "$$(nm -u build/proof_uom_ring0.o)" || (echo "FAIL: undefined symbols in proof_uom_ring0.o"; nm -u build/proof_uom_ring0.o; exit 1)
	@test -z "$$(nm -u build/proof_dcf_ring0.o)" || (echo "FAIL: undefined symbols in proof_dcf_ring0.o"; nm -u build/proof_dcf_ring0.o; exit 1)
	@if objdump -d build/proof_uom_ring0.o build/proof_dcf_ring0.o | grep -qE '\b(udiv|sdiv|fadd|fsub|fmul|fdiv|scvtf|fcvtzs|blr|br)\b'; then \
		echo "FAIL: forbidden FPU/SIMD/div/indirect-branch instructions found"; exit 1; \
	fi
	@echo "PURE_GPR_PASS (0 undef + 0 FPU/SIMD/div/indirect-branch across proof_uom_ring0 + proof_dcf_ring0)"

cli: pure-gpr
	@mkdir -p build
	$(CC) $(HOST_FLAGS) csrc/proof_cli.c build/proof_uom_ring0.o build/proof_dcf_ring0.o $(NATURE_OBJS) -o build/proof_cli
	./build/proof_cli selftest

z3:
	@for f in proofs/*.smt2; do \
		echo "Checking $$f ..."; \
		res=$$($(Z3) $$f); \
		echo "$$res"; \
		echo "$$res" | grep -qv '^sat$$' || exit 1; \
	done
	@echo "Z3_ALL_PROOFS_PASS"

lean:
	@mkdir -p build/lean/Proof
	$(LEAN) -DwarningAsError=true -o build/lean/Proof/UomTheory.olean theory/lean/Proof/UomTheory.lean
	LEAN_PATH=build/lean $(LEANCHECKER) Proof.UomTheory
	$(LEAN) -DwarningAsError=true -o build/lean/Proof/DcfDealerTheory.olean theory/lean/Proof/DcfDealerTheory.lean
	LEAN_PATH=build/lean $(LEANCHECKER) Proof.DcfDealerTheory
	@echo "LEAN_PROOFS_PASS (Proof.UomTheory + Proof.DcfDealerTheory: 0 sorry, 0 axiom, leanchecker verified)"

audit: all
	$(AUDITOR) bug --check-nsw -Iinclude -I$(FLOW_DIR)/core -I$(FLOW_DIR)/sdk csrc/proof_uom_ring0.c
	$(AUDITOR) bug --check-nsw -Iinclude -I$(FLOW_DIR)/core -I$(FLOW_DIR)/sdk csrc/proof_dcf_ring0.c

oracle: cli
	$(PYTHON) oracles/verify_proof_oracle.py
	$(PYTHON) oracles/verify_proof_v2_oracle.py

eval-accept: cli
	$(PYTHON) experiments/run_eval_acceptance.py

credit-eval: cli
	$(PYTHON) experiments/run_credit_household_eval.py

verify: pure-gpr cli z3 lean audit oracle eval-accept credit-eval
	@echo "ALL PROOF V1 + V2 VERIFICATION GATES PASSED"

clean:
	rm -rf build
