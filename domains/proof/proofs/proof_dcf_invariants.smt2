; Formal Z3 QF_NIA Invariants for Desktop/Proof v2 (Productivity DCF & Dealer Anchor)
(set-logic QF_NIA)

; ---------------------------------------------------------------------------
; 1. DCF Corridor Ordering: cfLo <= cfHi, dfLo <= dfHi => vMin <= vMax
; ---------------------------------------------------------------------------
(push)
(declare-const cf_lo Int)
(declare-const cf_hi Int)
(declare-const df_lo Int)
(declare-const df_hi Int)
(assert (>= cf_lo 0))
(assert (>= df_lo 0))
(assert (<= cf_lo cf_hi))
(assert (<= df_lo df_hi))
(assert (> (* cf_lo df_lo) (* cf_hi df_hi)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 2. Bubble Leverage Cap: anchored_loan = min(mkt_px, v_max) <= v_max
; ---------------------------------------------------------------------------
(push)
(declare-const mkt_px Int)
(declare-const v_max Int)
(assert (>= mkt_px 0))
(assert (>= v_max 0))
(define-fun anchored_loan () Int (ite (<= mkt_px v_max) mkt_px v_max))
(assert (> anchored_loan v_max))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 3. Bubble Over-Lending Loss Elimination vs Fixed-Haircut Bank
; ---------------------------------------------------------------------------
(push)
(declare-const mkt_px Int)
(declare-const v_max Int)
(declare-const bank_ltv_bps Int)
(assert (> mkt_px 0))
(assert (>= v_max 0))
(assert (= bank_ltv_bps 8000)) ; 20% fixed haircut => 80% LTV on market price
; Bubble regime: 80% of market price exceeds fundamental ceiling v_max
(assert (> (* mkt_px bank_ltv_bps) (* (+ v_max 1) 10000)))
(define-fun bank_loan () Int (div (* mkt_px bank_ltv_bps) 10000))
(define-fun anchored_loan () Int (ite (<= mkt_px v_max) mkt_px v_max))
; If price collapses to v_max, bank_loss = bank_loan - v_max > 0, anchored_loss = 0
(assert (<= (- bank_loan v_max) (- anchored_loan v_max)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 4. Fire-Sale Spread Damping Under Intact Physical Cashflows
; ---------------------------------------------------------------------------
(push)
(declare-const base_sp Int)
(declare-const panic_widen Int)
(assert (>= base_sp 10))
(assert (>= panic_widen 20))
(define-fun pure_sp () Int (+ base_sp panic_widen))
(define-fun anch_sp () Int (+ base_sp (div panic_widen 2)))
(assert (>= anch_sp pure_sp))
(check-sat)
(pop)
