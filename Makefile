export PATH := $(HOME)/.elan/bin:/opt/homebrew/opt/llvm/bin:/opt/homebrew/bin:/usr/local/bin:$(PATH)

ifeq ($(origin CC),default)
CC := clang
endif
CXX  ?= clang++
LEAN ?= lean
LEANCHECKER ?= $(or $(shell command -v leanchecker 2>/dev/null),$(HOME)/.elan/bin/leanchecker)
JOBS ?= 4

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
SHLIB_EXT   := dylib
SHLIB_FLAGS := -dynamiclib
else
SHLIB_EXT   := so
SHLIB_FLAGS := -shared
endif

FLOW_DIR         := $(abspath ../FLOW)
INFO_DIR         := $(abspath ../INFO)
QUA_DIR          := $(abspath ../QUA)
ELE_DIR          := $(abspath ../ELE)
FLOW_OLEAN_DIR   := $(FLOW_DIR)/build/lean
INFO_OLEAN_DIR   := $(INFO_DIR)/build/lean
QUA_OLEAN_DIR    := $(QUA_DIR)/build/lean
ELE_BUILD_DIR    := $(ELE_DIR)/build
FLOW_OLEAN       := $(FLOW_OLEAN_DIR)/Flow.olean
FLOW_BIN       := $(FLOW_DIR)/build/flow
FLOW_H         := $(FLOW_DIR)/core/flow.h
SEARU_H        := $(FLOW_DIR)/core/searu.h
FLOW_IR_H      := $(FLOW_DIR)/sdk/flow_ir.h
FLOW_IR_IO_H   := $(FLOW_DIR)/sdk/flow_ir_io.h
FLOW_INC_FLAGS := -I"$(FLOW_DIR)/core" -I"$(FLOW_DIR)/sdk"

ECON_CFLAGS  := -std=c17 -O3 -Wall -Wextra -Werror -Wpedantic -Wconversion -Iinclude $(FLOW_INC_FLAGS)
ECON_LDFLAGS := -lm -pthread
ECON_HDRS    := include/econ_cert.h include/econ_wire.h include/econ_fin.h include/econ_actuary.h include/econ_clearing.h include/econ_mech.h include/econ_agency.h include/econ_adverse.h include/econ_margin.h include/econ_inst.h include/econ_ring0.h include/econ_ibnr_asl_ring0.h
ECON_SRCS    := src/econ_cert.c src/econ_fin.c src/econ_actuary.c src/econ_clearing.c src/econ_mech.c src/econ_agency.c src/econ_adverse.c src/econ_margin.c src/econ_inst.c src/econ_ring0.c src/econ_ibnr_asl_ring0.c

NOGPR_FLAG   := $(shell $(CC) -mgeneral-regs-only -x c -c /dev/null -o /dev/null 2>/dev/null && echo -mgeneral-regs-only)
NOJT_FLAG    := $(shell $(CC) -fno-jump-tables -x c -c /dev/null -o /dev/null 2>/dev/null && echo -fno-jump-tables)
NOCHK_FLAG   := $(shell $(CC) -mstack-probe-size=65536 -x c -c /dev/null -o /dev/null 2>/dev/null && echo -mstack-probe-size=65536)
UBTRAP_FLAGS := $(shell $(CC) -fsanitize=signed-integer-overflow,shift-exponent,bounds,null,return,unreachable -fsanitize-trap=all -x c -c /dev/null -o /dev/null 2>/dev/null && echo "-fsanitize=signed-integer-overflow,shift-exponent,bounds,null,return,unreachable -fsanitize-trap=all")
CFLAGS_GPR   := -std=c17 $(NOGPR_FLAG) $(NOJT_FLAG) $(NOCHK_FLAG) $(UBTRAP_FLAGS) -O2 -Wall -Wextra -Wpedantic -Werror
CFLAGS_R0_OBJ := $(CFLAGS_GPR) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector -Wconversion

BUILD_DIR     := build
ECON_OLEAN    := $(BUILD_DIR)/Econ.olean
ECON_FLOW     := $(BUILD_DIR)/econ_taifex.flow
ECON_ABI_H    := $(BUILD_DIR)/econ_ring0_abi.h
ECON_FIR      := $(BUILD_DIR)/econ_bidask_arb.fir
RING0_OBJ     := $(BUILD_DIR)/econ_ring0.o
IBNR_ASL_OBJ  := $(BUILD_DIR)/econ_ibnr_asl_ring0.o
RING0_GATE_C  := $(BUILD_DIR)/econ_ring0_gate.c
RING0_GATE_O  := $(BUILD_DIR)/econ_ring0_gate.o
RING0_GATE    := $(BUILD_DIR)/econ_ring0_gate

ECONCERT_OLN  := $(BUILD_DIR)/EconCert.olean
IBNR_ASL_OLN     := $(BUILD_DIR)/EconIbnrAsl.olean
BRIDGE_OLN       := $(BUILD_DIR)/EconEmergenceBridge.olean
BRIDGE_LEAN_PATH := $(FLOW_OLEAN_DIR):$(INFO_OLEAN_DIR):$(ELE_BUILD_DIR):$(QUA_OLEAN_DIR):$(BUILD_DIR)
ECON_LIB      := $(BUILD_DIR)/libecon.$(SHLIB_EXT)
ECON_CLI      := $(BUILD_DIR)/econ_cli
CERT_DIR      := $(BUILD_DIR)/certs
CERT_MODS     := CertEconArbBidAsk CertEconSniperUpgrade CertEconMotSos CertEconRiskDro CertEconCopulaObs CertEconClearing CertEconMechVcg CertEconMsDeficit CertEconFisherEq CertEconAgency CertEconAdverse CertEconMargin CertEconInstRaw CertEconInstRepaired

.DEFAULT_GOAL := all
.PHONY: all hygiene-gate flow-dep bridge-dep ring0-gate econ-build econ-benchmarks econ-gate domains-verify fast-lean fast-verify test verify clean

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

hygiene-gate: | $(BUILD_DIR)
	@echo "=== [Gate 1] ECON SSOT Hygiene, Thin Econ.lean (<=150 lines, 0 Theorems) & C++20 ABI Probe ==="
	@! test -d flow || (echo "ERROR: Vendored flow/ directory detected!" >&2 && exit 1)
	@! grep -Eq '^[[:space:]]*((theorem|lemma|axiom)[[:space:]]|@\[extern)' Econ.lean || \
		(echo "ERROR: Econ.lean violates SSOT pure-config rule!" >&2 && exit 1)
	@econ_lines="$$(wc -l < Econ.lean | tr -d '[:space:]')"; \
	if [ "$$econ_lines" -gt 150 ]; then echo "ERROR: Econ.lean exceeds 150 lines ($$econ_lines)" >&2; exit 1; fi
	@! grep -Eq '^[[:space:]]*axiom[[:space:]]|\bsorry\b|native_decide' lean/EconCert.lean lean/EconIbnrAsl.lean lean/EconEmergenceBridge.lean || \
		(echo "ERROR: lean/ contains sorry, axiom, or native_decide!" >&2 && exit 1)
	@printf '#include "econ_cert.h"\n#include "econ_wire.h"\n#include "econ_fin.h"\n#include "econ_actuary.h"\n#include "econ_clearing.h"\n#include "econ_mech.h"\n#include "econ_agency.h"\n#include "econ_adverse.h"\n#include "econ_margin.h"\n#include "econ_inst.h"\n#include "econ_ring0.h"\n#include "econ_ibnr_asl_ring0.h"\nint econ_cpp20_probe(void){ return (int)(sizeof(econ_cert_record_t) + sizeof(econ_wire_cert_t) + sizeof(econ_r0_xol_req_t) + sizeof(econ_r0_ibnr_asl_req_t)); }\n' | \
		$(CXX) -x c++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -Iinclude $(FLOW_INC_FLAGS) -c - -o $(BUILD_DIR)/.cpp_probe.o
	@rm -f $(BUILD_DIR)/.cpp_probe.o
	@echo "  [PASS] Hygiene + Thin Econ.lean (<=150 lines, 0 theorems) + C++20 Header Cleanliness"

flow-dep:
	@test -f "$(FLOW_OLEAN)" && test -f "$(FLOW_OLEAN_DIR)/Flow/Schema.olean" && test -f "$(FLOW_OLEAN_DIR)/Flow/Interval.olean" && test -f "$(FLOW_OLEAN_DIR)/Flow/CholeskySDD.olean" && test -x "$(FLOW_BIN)" || \
		$(MAKE) -C "$(FLOW_DIR)" all lean

bridge-dep: flow-dep
	@test -f "$(INFO_OLEAN_DIR)/Info/Bounds.olean" || $(MAKE) -C "$(INFO_DIR)" fast-lean
	@test -f "$(QUA_OLEAN_DIR)/Qua/HolographicMagicTheory.olean" || $(MAKE) -C "$(QUA_DIR)" lean
	@test -f "$(ELE_BUILD_DIR)/OpenSystemDecoherence.olean" || $(MAKE) -C "$(ELE_DIR)" lean

$(FLOW_OLEAN):
	$(MAKE) -C "$(FLOW_DIR)" all lean

$(ECON_OLEAN): Econ.lean $(FLOW_OLEAN) | $(BUILD_DIR) hygiene-gate flow-dep
	LEAN_PATH="$(FLOW_OLEAN_DIR)" $(LEAN) -DwarningAsError=true -o $@ Econ.lean

$(ECON_FLOW): Econ.lean $(ECON_OLEAN) | $(BUILD_DIR) flow-dep
	LEAN_PATH="$(FLOW_OLEAN_DIR)" $(LEAN) -DwarningAsError=true --run Econ.lean $(BUILD_DIR)
	@sz="$$(wc -c < $(ECON_FLOW) | tr -d '[:space:]')" && test "$$sz" -eq 320
	"$(FLOW_BIN)" verify $(ECON_FLOW) > /dev/null

$(ECON_ABI_H) $(ECON_FIR): $(ECON_FLOW)
	@test -f "$@"

$(RING0_OBJ): src/econ_ring0.c include/econ_ring0.h | $(BUILD_DIR)
	@$(CC) $(CFLAGS_R0_OBJ) -Iinclude $(FLOW_INC_FLAGS) -c src/econ_ring0.c -o $@
	@test -z "$$(nm -u $@)" || (echo "ERROR: Undefined symbols in $@" >&2 && nm -u $@ >&2 && exit 1)
	@! objdump -d $@ | grep -Eq '[[:space:]](blr|br|udiv|sdiv|divq?|idivq?)[[:space:]]' || \
		(echo "ERROR: Forbidden br/blr/div instruction in $@!" >&2 && exit 1)
	@! objdump -d $@ | grep -Eq '([[:space:]]|%)(fadd|fsub|fmul|fdiv|scvtf|ucvtf|fcvtzs|fcvtzu|fcmp|fmov)' || \
		(echo "ERROR: FPU/SIMD instruction leaked into $@!" >&2 && exit 1)
	@if command -v auditor >/dev/null 2>&1; then auditor bug src/econ_ring0.c -Iinclude $(FLOW_INC_FLAGS) --check-nsw --strict; fi

$(IBNR_ASL_OBJ): src/econ_ibnr_asl_ring0.c include/econ_ibnr_asl_ring0.h | $(BUILD_DIR)
	@$(CC) $(CFLAGS_R0_OBJ) -Iinclude $(FLOW_INC_FLAGS) -c src/econ_ibnr_asl_ring0.c -o $@
	@test -z "$$(nm -u $@)" || (echo "ERROR: Undefined symbols in $@" >&2 && nm -u $@ >&2 && exit 1)
	@! objdump -d $@ | grep -Eq '[[:space:]](blr|br|udiv|sdiv|divq?|idivq?)[[:space:]]' || \
		(echo "ERROR: Forbidden br/blr/div instruction in $@!" >&2 && exit 1)
	@! objdump -d $@ | grep -Eq '([[:space:]]|%)(fadd|fsub|fmul|fdiv|scvtf|ucvtf|fcvtzs|fcvtzu|fcmp|fmov)' || \
		(echo "ERROR: FPU/SIMD instruction leaked into $@!" >&2 && exit 1)
	@if command -v auditor >/dev/null 2>&1; then auditor bug src/econ_ibnr_asl_ring0.c -Iinclude $(FLOW_INC_FLAGS) --check-nsw --strict; fi

ring0-gate: hygiene-gate flow-dep $(ECON_FLOW) $(ECON_ABI_H) $(ECON_FIR) $(RING0_OBJ) $(IBNR_ASL_OBJ)
	@echo "=== [Gate 2] Ring-0 320B FLOW + Pure-GPR Bid-Ask Arbitrage .fir + Actuarial/Clearing/IBNR-ASL Kernels ==="
	@"$(FLOW_BIN)" verify $(ECON_FLOW)
	@printf '#include "econ_ring0_abi.h"\n#include "econ_wire.h"\n#include "econ_ring0.h"\n#include "econ_ibnr_asl_ring0.h"\n#include "flow_ir.h"\nint r0_cpp(void){ return (int)(sizeof(econ_wire_frame_t) + sizeof(econ_manifold_state_t) + sizeof(econ_wire_cert_t) + sizeof(econ_r0_clearing_res_t) + sizeof(econ_r0_ibnr_asl_res_t)); }\n' | \
		$(CXX) -x c++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -Iinclude $(FLOW_INC_FLAGS) -I$(BUILD_DIR) -c - -o $(BUILD_DIR)/.r0_cpp.o
	@rm -f $(BUILD_DIR)/.r0_cpp.o
	@printf '%s\n' \
		'#include "econ_ring0_abi.h"' \
		'#include "econ_wire.h"' \
		'#include "econ_ring0.h"' \
		'#include "econ_ibnr_asl_ring0.h"' \
		'#include "flow_ir_io.h"' \
		'#include <stdio.h>' \
		'static flow_ir_prog_t g_prog;' \
		'static uint8_t g_buf[FLOW_IR_MAX_FILE_BYTES];' \
		'static int r0_is_help(const char *s) {' \
		'  if (!s) return 0;' \
		'  if (s[0] == '\''-'\'' && s[1] == '\''h'\'' && s[2] == '\''\0'\'') return 1;' \
		'  if (s[0] == '\''-'\'' && s[1] == '\''-'\'' && s[2] == '\''h'\'' && s[3] == '\''e'\'' &&' \
		'      s[4] == '\''l'\'' && s[5] == '\''p'\'' && s[6] == '\''\0'\'') return 1;' \
		'  return 0;' \
		'}' \
		'int main(int argc, char **argv) {' \
		'  if (argc >= 2 && r0_is_help(argv[1])) {' \
		'    printf("Usage: econ_ring0_gate [--help|-h]\n");' \
		'    printf("  Verifies WireFrame64, ECN2/EIBA wire codecs, %s, and Ring-0 XoL/Clearing/TVaR/IBNR-ASL (Pure-GPR).\n", "$(ECON_FIR)");' \
		'    return 0;' \
		'  }' \
		'  if (ECON_TOTAL_CELLS != 2U) return 1;' \
		'  econ_wire_frame_t wf = {UINT64_C(0x45434F4E57495231), 1ULL, 2ULL, 3ULL, 4ULL, INT64_C(22500) * FLOW_Q16_ONE, 1U, 3U, 9ULL};' \
		'  uint8_t wire[64]; econ_wire_frame_pack_bytes(wire, &wf);' \
		'  econ_wire_frame_t wf2 = {0}; econ_wire_frame_unpack_bytes(wire, &wf2);' \
		'  if (wf2.magic != wf.magic || wf2.strike_q16 != wf.strike_q16 || wf2.seq_no != 9ULL) return 2;' \
		'  econ_wire_cert_t ec = {0}; ec.pillar_id = ECON_WIRE_PILLAR_INST; ec.kind_id = ECON_WIRE_KIND_INST;' \
		'  ec.status_code = ECON_WIRE_STATUS_VETOED; ec.weakest_dim = ECON_WIRE_WEAK_DRO;' \
		'  ec.flags = ECON_WIRE_FLAG_HAS_INST; ec.scale = 10000; ec.m_inc = -7400; ec.m_dro = -34785;' \
		'  ec.m_sys = -5063; ec.m_star = -34785; ec.target_bps = 500; ec.repair_cost = 6750310;' \
		'  uint8_t ecn2[ECON_WIRE_MAX_BYTES]; size_t ecn2_len = 0U;' \
		'  if (econ_wire_encode_cert(&ec, ecn2, sizeof(ecn2), &ecn2_len) != 0) return 9;' \
		'  econ_wire_cert_t ec_dec = {0};' \
		'  if (econ_wire_decode_cert(ecn2, ecn2_len, &ec_dec) != 0 || ec_dec.m_star != -34785) return 10;' \
		'  if (econ_wire_decode_cert(ecn2, ecn2_len - 1U, &ec_dec) == 0) return 11;' \
		'  if (!flow_ir_load_file(&g_prog, "$(ECON_FIR)", g_buf, sizeof(g_buf))) return 3;' \
		'  if (!flow_ir_admits_unitary(&g_prog)) return 4;' \
		'  int64_t Q = FLOW_Q16_ONE;' \
		'  uint64_t out[4] = {0};' \
		'  /* Case A: SNIPER False Positive (mid_res = +2.5 >= 2.0, wide spread/cost rejects conversion/reversal) */' \
		'  uint64_t in_fp[8] = {(uint64_t)(22500*Q), (uint64_t)(498*Q), (uint64_t)(506*Q), (uint64_t)(496*Q), (uint64_t)(504*Q), (uint64_t)(22496*Q), (uint64_t)(22504*Q), (uint64_t)(2*Q)};' \
		'  if (!flow_ir_eval_u64(&g_prog, in_fp, out)) return 5;' \
		'  if ((int64_t)out[0] > 0 || (int64_t)out[1] > 0) return 6;' \
		'  /* Case B: Genuine Conversion Arbitrage (fut_bid=22510 > 22500 + 502 - 498 + 2 = 22506 -> edge=+4) */' \
		'  uint64_t in_conv[8] = {(uint64_t)(22500*Q), (uint64_t)(500*Q), (uint64_t)(502*Q), (uint64_t)(498*Q), (uint64_t)(500*Q), (uint64_t)(22510*Q), (uint64_t)(22512*Q), (uint64_t)(2*Q)};' \
		'  if (!flow_ir_eval_u64(&g_prog, in_conv, out) || (int64_t)out[0] != 4 * Q) return 7;' \
		'  /* Case C: Genuine Reversal Arbitrage (22500 + 510 - 500 = 22510 > fut_ask=22502 + 2 -> edge=+6) */' \
		'  uint64_t in_rev[8] = {(uint64_t)(22500*Q), (uint64_t)(510*Q), (uint64_t)(512*Q), (uint64_t)(498*Q), (uint64_t)(500*Q), (uint64_t)(22500*Q), (uint64_t)(22502*Q), (uint64_t)(2*Q)};' \
		'  if (!flow_ir_eval_u64(&g_prog, in_rev, out) || (int64_t)out[1] != 6 * Q) return 8;' \
		'  econ_r0_xol_req_t xr = {125000, 2U, 0U, {{10000, 25000}, {35000, 50000}}};' \
		'  econ_r0_xol_res_t xres = {0};' \
		'  if (econ_r0_xol_tower(&xr, &xres) != ECON_R0_OK || xres.total_reinsurer != 75000 || xres.total_cedent != 50000 || xres.conservation_ok != 1U) return 12;' \
		'  econ_r0_clearing_req_t cr = {0}; cr.n_banks = 3U; cr.ext_assets[0] = 5; cr.ext_assets[1] = 15; cr.ext_assets[2] = 20;' \
		'  cr.L[0*3+1] = 60; cr.L[0*3+2] = 40; cr.L[1*3+2] = 60; cr.L[2*3+0] = 60;' \
		'  econ_r0_clearing_res_t cres = {0};' \
		'  if (econ_r0_clearing_solve(&cr, &cres) != ECON_R0_OK || !cres.conservation_ok || !cres.priority_and_liability_ok) return 13;' \
		'  econ_r0_tvar_req_t tr = {4U, 0U, 5000, 10000, 850, {900, 100, 800, 200}};' \
		'  econ_r0_tvar_res_t tres = {0};' \
		'  if (econ_r0_tvar_gate(&tr, &tres) != ECON_R0_OK || tres.tvar_ceil != 850 || !tres.solvency_ok) return 14;' \
		'  econ_r0_ibnr_asl_req_t jr = {0};' \
		'  jr.ibnr.n_years = 3U; jr.ibnr.case_included_in_tri = 1U; jr.ibnr.require_monotone_ldf = 1U;' \
		'  jr.ibnr.factor_scale = ECON_IBNR_FACTOR_SCALE; jr.ibnr.tail_factor_scaled = 1050000;' \
		'  jr.ibnr.ldf_min_scaled = 1000000; jr.ibnr.ldf_max_scaled = 2500000;' \
		'  jr.ibnr.tri[0] = 100; jr.ibnr.tri[1] = 150; jr.ibnr.tri[2] = 180;' \
		'  jr.ibnr.tri[3] = 200; jr.ibnr.tri[4] = 300; jr.ibnr.tri[6] = 250;' \
		'  jr.ibnr.paid_to_date[0] = 180; jr.ibnr.paid_to_date[1] = 200; jr.ibnr.paid_to_date[2] = 150;' \
		'  jr.ibnr.case_reserve[1] = 100; jr.ibnr.case_reserve[2] = 100;' \
		'  jr.ibnr.earned_premium[0] = 300; jr.ibnr.earned_premium[1] = 500; jr.ibnr.earned_premium[2] = 700;' \
		'  jr.ibnr.elr_scaled[0] = 650000; jr.ibnr.elr_scaled[1] = 700000; jr.ibnr.elr_scaled[2] = 700000;' \
		'  jr.ibnr.ibnr_held = 350;' \
		'  jr.asl.n_perils = 2U; jr.asl.deduct_retained_from_surplus = 1U;' \
		'  jr.asl.attachment_point = 500; jr.asl.limit = 400; jr.asl.surplus = 800; jr.asl.required_reserve = 200;' \
		'  jr.asl.peril_gross[0] = 400; jr.asl.peril_gross[1] = 350;' \
		'  econ_r0_ibnr_asl_res_t jres = {0};' \
		'  if (econ_r0_ibnr_asl_guardrail(&jr, &jres) != ECON_IBNR_OK || !jres.guardrail_ok || !jres.asl.conservation_ok) return 15;' \
		'  uint8_t eiba[160]; size_t eiba_len = 0U; econ_ibnr_asl_wire_summary_t esum = {0};' \
		'  if (econ_r0_ibnr_asl_pack_summary(20241231U, &jres, eiba, sizeof(eiba), &eiba_len) != ECON_IBNR_OK) return 16;' \
		'  if (econ_r0_ibnr_asl_unpack_summary(eiba, eiba_len, &esum) != ECON_IBNR_OK || esum.ceded_agg_loss != 250) return 17;' \
		'  printf("  [ECON-GPR] WireFrame64 64B + ECN2 (%zuB) + EIBA (%zuB) + econ_bidask_arb.fir + XoL/Clear/TVaR/IBNR-ASL 0-ULP PASS\n", ecn2_len, eiba_len);' \
		'  return 0;' \
		'}' > $(RING0_GATE_C)
	@$(CC) $(CFLAGS_GPR) -Iinclude $(FLOW_INC_FLAGS) -I$(BUILD_DIR) -c $(RING0_GATE_C) -o $(RING0_GATE_O)
	@! objdump -d $(RING0_GATE_O) | grep -Eq '[[:space:]](blr|br|udiv|sdiv)[[:space:]]' || \
		(echo "ERROR: Forbidden br/blr/div instruction in econ_ring0_gate.o!" >&2 && exit 1)
	@! objdump -d $(RING0_GATE_O) | grep -Eq '([[:space:]]|%)(fadd|fsub|fmul|fdiv|scvtf|ucvtf|fcvtzs|fcvtzu|fcmp|fmov)' || \
		(echo "ERROR: FPU/SIMD instruction leaked into econ_ring0_gate.o!" >&2 && exit 1)
	@$(CC) $(CFLAGS_GPR) $(RING0_GATE_O) $(RING0_OBJ) $(IBNR_ASL_OBJ) -o $(RING0_GATE)
	@$(RING0_GATE)
	@if [ -x "$(ELE_DIR)/build/ele_bootstrap" ] && [ -f "$(ELE_DIR)/build/pdk_sky130.flow" ]; then \
		"$(ELE_DIR)/build/ele_bootstrap" --fir-synth $(ECON_FIR) -o $(BUILD_DIR)/econ_bidask_arb.sv --pdk "$(ELE_DIR)/build/pdk_sky130.flow" --gds-out $(BUILD_DIR)/econ_bidask_arb_sky130.gds --verify-fir; \
	fi

$(ECONCERT_OLN): lean/EconCert.lean $(FLOW_OLEAN) | $(BUILD_DIR) flow-dep
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEAN) -DwarningAsError=true -o $@ $<

$(IBNR_ASL_OLN): lean/EconIbnrAsl.lean $(FLOW_OLEAN) | $(BUILD_DIR) flow-dep
	LEAN_PATH="$(FLOW_OLEAN_DIR)" $(LEAN) -DwarningAsError=true -o $@ $<

$(BRIDGE_OLN): lean/EconEmergenceBridge.lean $(ECONCERT_OLN) | $(BUILD_DIR) bridge-dep
	LEAN_PATH="$(BRIDGE_LEAN_PATH)" $(LEAN) -DwarningAsError=true -o $@ $<

$(ECON_LIB): $(ECON_SRCS) $(ECON_HDRS) $(FLOW_H) $(SEARU_H) | $(BUILD_DIR)
	$(CC) $(ECON_CFLAGS) -fPIC $(SHLIB_FLAGS) $(ECON_SRCS) $(ECON_LDFLAGS) -o $@

$(ECON_CLI): src/econ_cli.c $(ECON_SRCS) $(ECON_HDRS) $(FLOW_H) $(SEARU_H) | $(BUILD_DIR)
	$(CC) $(ECON_CFLAGS) src/econ_cli.c $(ECON_SRCS) $(ECON_LDFLAGS) -o $@

econ-build: hygiene-gate $(ECONCERT_OLN) $(IBNR_ASL_OLN) $(BRIDGE_OLN) $(ECON_LIB) $(ECON_CLI)

econ-benchmarks:
	python3 oracles/gen_benchmarks.py

$(BUILD_DIR)/Econ.checked: $(ECON_OLEAN)
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEANCHECKER) Econ && touch $@

$(BUILD_DIR)/EconCert.checked: $(ECONCERT_OLN)
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEANCHECKER) EconCert && touch $@

$(BUILD_DIR)/EconIbnrAsl.checked: $(IBNR_ASL_OLN)
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEANCHECKER) EconIbnrAsl && touch $@

$(BUILD_DIR)/AxiomAuditIbnr.checked: $(BUILD_DIR)/EconIbnrAsl.checked
	@python3 -c 'import re; txt=open("lean/EconIbnrAsl.lean").read(); thms=re.findall(r"^\s*theorem\s+(\S+)", txt, re.M); assert len(thms)>=10; open("$(BUILD_DIR)/AxiomAuditIbnr.lean","w").write("import EconIbnrAsl\n" + "".join(f"#print axioms EconIbnrAsl.{t}\n" for t in thms))'
	@ax_ibnr="$$(LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEAN) -DwarningAsError=true $(BUILD_DIR)/AxiomAuditIbnr.lean)"; \
		! printf '%s\n' "$$ax_ibnr" | grep -Eq 'sorryAx|Lean\.ofReduceBool|Lean\.trustCompiler'
	@touch $@

$(BUILD_DIR)/EconEmergenceBridge.checked: $(BRIDGE_OLN)
	LEAN_PATH="$(BRIDGE_LEAN_PATH)" $(LEANCHECKER) EconEmergenceBridge && touch $@

$(BUILD_DIR)/AxiomAuditBridge.checked: $(BUILD_DIR)/EconEmergenceBridge.checked
	@python3 -c 'import re; txt=open("lean/EconEmergenceBridge.lean").read(); code=re.sub(r"/-[\s\S]*?-/", "", txt); code=re.sub(r"--.*", "", code); bad=re.findall(r"\b(sorry|axiom|native_decide|set_option)\b", code); assert not bad, f"Forbidden tokens: {bad}"; thms=re.findall(r"^\s*theorem\s+(\S+)", code, re.M); assert len(thms)>=8, f"Expected >=8 theorems, got {len(thms)}"; open("$(BUILD_DIR)/AxiomAuditBridge.lean","w").write("import EconEmergenceBridge\n" + "".join(f"#print axioms EconEmergenceBridge.{t}\n" for t in thms)); print(f"  [ECON] Auditing {len(thms)} EconEmergenceBridge theorems...")'
	@ax_bridge="$$(LEAN_PATH="$(BRIDGE_LEAN_PATH)" $(LEAN) -DwarningAsError=true $(BUILD_DIR)/AxiomAuditBridge.lean)"; \
		! printf '%s\n' "$$ax_bridge" | grep -Eq 'sorryAx|Lean\.ofReduceBool|Lean\.trustCompiler'
	@touch $@

fast-lean: hygiene-gate $(BUILD_DIR)/Econ.checked $(BUILD_DIR)/EconCert.checked $(BUILD_DIR)/AxiomAuditIbnr.checked $(BUILD_DIR)/AxiomAuditBridge.checked
	@echo "=== [ECON Incremental fast-lean] PASS (Econ + EconCert + EconIbnrAsl + EconEmergenceBridge leanchecker + axiom audit) ==="

econ-gate: econ-build econ-benchmarks $(BUILD_DIR)/AxiomAuditBridge.checked
	@echo "=== [Gate 3] ECON v2.0.0 8-Pillar Engine, Zero-FP-Trust __int128 Certs & Lean 4 Audits ==="
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEANCHECKER) EconCert
	LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEANCHECKER) EconIbnrAsl
	LEAN_PATH="$(BRIDGE_LEAN_PATH)" $(LEANCHECKER) EconEmergenceBridge
	@python3 -c 'import re; txt=open("lean/EconIbnrAsl.lean").read(); thms=re.findall(r"^\s*theorem\s+(\S+)", txt, re.M); assert len(thms)>=10; open("$(BUILD_DIR)/AxiomAuditIbnr.lean","w").write("import EconIbnrAsl\n" + "".join(f"#print axioms EconIbnrAsl.{t}\n" for t in thms))'
	@ax_ibnr="$$(LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" $(LEAN) -DwarningAsError=true $(BUILD_DIR)/AxiomAuditIbnr.lean)"; \
		! printf '%s\n' "$$ax_ibnr" | grep -Eq 'sorryAx|Lean\.ofReduceBool|Lean\.trustCompiler'
	@if command -v z3 >/dev/null 2>&1; then \
		z3_out="$$(z3 proofs/econ_ibnr_asl_ring0.smt2)"; \
		test "$$z3_out" = "$$(printf 'sat\nunsat\nunsat\nunsat\nunsat')" || (echo "ERROR: Z3 QF_NIA proof mismatch: $$z3_out" >&2 && exit 1); \
		z3 proofs/econ_falsify.smt2 >/dev/null; \
		echo "  [Z3 PASS] proofs/econ_ibnr_asl_ring0.smt2 (QF_NIA: 1 sat + 4 unsat) & proofs/econ_falsify.smt2 PASS"; \
	fi
	@test -z "$$(./$(ECON_CLI) --help 2>&1 >/dev/null)" || (echo "ERROR: --help emitted stderr" >&2 && exit 1)
	@test -z "$$(./$(ECON_CLI) -h 2>&1 >/dev/null)" || (echo "ERROR: -h emitted stderr" >&2 && exit 1)
	./$(ECON_CLI) selftest
	@mkdir -p $(CERT_DIR)
	./$(ECON_CLI) bench --dir benchmarks --out $(BUILD_DIR)/econ_bench.json --cert-dir $(CERT_DIR)
	./$(ECON_CLI) arb-scan benchmarks/fin/taifex_txo_arb_butterfly.csv --emit-lean $(CERT_DIR)/CertEconArbBidAsk.lean --name CertEconArbBidAsk
	./$(ECON_CLI) arb-scan benchmarks/fin/taifex_txo_clean.csv --emit-lean $(CERT_DIR)/CertEconSniperUpgrade.lean --name CertEconSniperUpgrade
	./$(ECON_CLI) mot-bound benchmarks/fin/spx_2period_skew.csv --emit-lean $(CERT_DIR)/CertEconMotSos.lean --name CertEconMotSos
	./$(ECON_CLI) risk-dro benchmarks/actuary/danish_fire_heavy_tail.json --emit-lean $(CERT_DIR)/CertEconRiskDro.lean --name CertEconRiskDro
	./$(ECON_CLI) ruin-bound benchmarks/actuary/copula_obstruction_2d.json --emit-lean $(CERT_DIR)/CertEconCopulaObs.lean --name CertEconCopulaObs
	./$(ECON_CLI) clear-net benchmarks/clearing/ring_network_6.json --searu --emit-lean $(CERT_DIR)/CertEconClearing.lean --name CertEconClearing
	./$(ECON_CLI) mech-verify benchmarks/mech/spectrum_comb_auction.json --emit-lean $(CERT_DIR)/CertEconMechVcg.lean --name CertEconMechVcg
	./$(ECON_CLI) bilateral-ms --K 6 --second-best --emit-lean $(CERT_DIR)/CertEconMsDeficit.lean --name CertEconMsDeficit
	./$(ECON_CLI) fisher-eq benchmarks/mech/fisher_4agent_3good.json --emit-lean $(CERT_DIR)/CertEconFisherEq.lean --name CertEconFisherEq
	./$(ECON_CLI) agency-audit benchmarks/agency/fund_2and20_clawback.json --emit-lean $(CERT_DIR)/CertEconAgency.lean --name CertEconAgency
	./$(ECON_CLI) adverse-audit benchmarks/adverse/platform_marketplace.json --emit-lean $(CERT_DIR)/CertEconAdverse.lean --name CertEconAdverse
	./$(ECON_CLI) margin-audit benchmarks/margin/exchange_perp_8acct.json --emit-lean $(CERT_DIR)/CertEconMargin.lean --name CertEconMargin
	./$(ECON_CLI) audit-inst benchmarks/inst/inst_fund_kpi_raw.json --emit-lean $(CERT_DIR)/CertEconInstRaw.lean --name CertEconInstRaw
	./$(ECON_CLI) audit-inst benchmarks/inst/inst_fund_kpi_repaired.json --emit-lean $(CERT_DIR)/CertEconInstRepaired.lean --name CertEconInstRepaired
	@for c in $(CERT_DIR)/*.econcert.json; do ./$(ECON_CLI) cert-verify "$$c" || exit 1; done
	@printf '%s\n' $(CERT_MODS) | xargs -P $(JOBS) -I {} sh -c 'LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" "$(LEAN)" -DwarningAsError=true -o "$(BUILD_DIR)/$$1.olean" "$(CERT_DIR)/$$1.lean" > "$(CERT_DIR)/$$1.axioms.txt" && LEAN_PATH="$(FLOW_OLEAN_DIR):$(BUILD_DIR)" "$(LEANCHECKER)" "$$1" || exit 255' _ {}
	python3 oracles/verify_econ_oracle.py --bench $(BUILD_DIR)/econ_bench.json --bench-dir benchmarks --cert-dir $(CERT_DIR) --report ECON_VERIFICATION_REPORT.md
	python3 oracles/verify_ibnr_asl_oracle.py --cli ./$(ECON_CLI)
	python3 oracles/test_tools.py

all: hygiene-gate ring0-gate econ-build

test: ring0-gate econ-gate
	@echo "================================================================================"
	@echo "   ALL ECON v2.0.0 RING-0, LEAN 4 (58 THMS), Z3 QF_NIA & INSTITUTIONAL GATES PASS"
	@echo "================================================================================"

verify: test domains-verify

fast-verify: fast-lean ring0-gate $(ECON_CLI)
	@test -z "$$(./$(ECON_CLI) --help 2>&1 >/dev/null)" || (echo "ERROR: --help emitted stderr" >&2 && exit 1)
	@test -z "$$(./$(ECON_CLI) -h 2>&1 >/dev/null)" || (echo "ERROR: -h emitted stderr" >&2 && exit 1)
	./$(ECON_CLI) selftest
	python3 oracles/test_tools.py --bridge-only
	@echo "=== ECON v2.0.0 — INCREMENTAL FAST-VERIFY PASSED ==="

domains-verify: $(RING0_OBJ)
	@echo "=== [Domains Gate 1/3] Verifying ECON/domains/mkt ==="
	$(MAKE) -j$(JOBS) -C domains/mkt test
	./domains/mkt/build/mkt_cli demo --csv domains/mkt/data/time_blind_events.csv --bin domains/mkt/build/time_blind_events.mktt --report domains/mkt/build/MKT_VERIFICATION_REPORT.md
	python3 domains/mkt/oracles/mkt_oracle.py
	@echo "=== [Domains Gate 2/3] Verifying ECON/domains/investor ==="
	$(MAKE) -j$(JOBS) -C domains/investor all selftest lean z3 oracle audit
	@echo "=== [Domains Gate 3/3] Verifying ECON/domains/proof ==="
	$(MAKE) -j$(JOBS) -C domains/proof pure-gpr cli z3 lean audit oracle
	@echo "================================================================================"
	@echo "   ALL 3 ABSORBED ECON DOMAINS (mkt, investor, proof) VERIFIED CLEANLY"
	@echo "================================================================================"

clean:
	rm -rf $(BUILD_DIR)
	$(MAKE) -C domains/mkt clean
	$(MAKE) -C domains/investor clean
	$(MAKE) -C domains/proof clean
