; ECON v2.1.0 — Pure QF_NIA IBNR Development Triangle & Multi-Peril ASL Guardrail Proofs
(set-logic QF_NIA)

; ============================================================================
; CHECK 1: Anti-Vacuity SAT Witness (3-year CL/BF Triangle + Multi-Peril ASL)
; ============================================================================
(push)
(declare-const S Int)
(declare-const c00 Int) (declare-const c01 Int) (declare-const c02 Int)
(declare-const c10 Int) (declare-const c11 Int) (declare-const c20 Int)
(declare-const lmin Int) (declare-const lmax Int)
(declare-const tail_f Int)
(declare-const paid Int) (declare-const case_res Int) (declare-const ibnr_held Int)
(declare-const g1 Int) (declare-const g2 Int) (declare-const att Int) (declare-const lim Int)
(declare-const ceded Int) (declare-const retained Int) (declare-const surplus Int) (declare-const req_res Int)

(assert (= S 1000000))
(assert (= lmin 1000000))
(assert (= lmax 3000000))
(assert (= tail_f 1050000))
(assert (and (= c00 100) (= c01 150) (= c02 180) (= c10 200) (= c11 300) (= c20 250)))
; Link ratio 0: (150+300)/(100+200) = 1.5; Link ratio 1: 180/150 = 1.2 -> monotone & bounded
(assert (>= (* (+ c01 c11) c01) (* c02 (+ c00 c10))))
(assert (and (<= (* lmin (+ c00 c10)) (* (+ c01 c11) S)) (<= (* (+ c01 c11) S) (* lmax (+ c00 c10)))))
(assert (and (<= (* lmin c01) (* c02 S)) (<= (* c02 S) (* lmax c01))))
; Carried vs conservative ultimate lower bound
(assert (and (= paid 500) (= case_res 230) (= ibnr_held 400)))
(assert (>= (+ paid case_res ibnr_held) 900))
; Multi-peril ASL
(assert (and (= g1 300) (= g2 400) (= att 500) (= lim 300)))
(assert (= ceded (ite (<= (- (+ g1 g2) att) 0) 0 (ite (<= (- (+ g1 g2) att) lim) (- (+ g1 g2) att) lim))))
(assert (= retained (- (+ g1 g2) ceded)))
(assert (and (= surplus 1200) (= req_res 200)))
(assert (>= (- surplus retained) req_res))
(check-sat)
(pop)

; ============================================================================
; CHECK 2: UNSAT — Exact Cross-Multiplied Link-Ratio Bound & Monotonicity
; ============================================================================
(push)
(declare-const num0 Int) (declare-const den0 Int)
(declare-const num1 Int) (declare-const den1 Int)
(declare-const scale Int) (declare-const lmin Int) (declare-const lmax Int)
(declare-const q0 Int) (declare-const q1 Int)

(assert (and (> den0 0) (> den1 0) (> scale 0) (>= num0 0) (>= num1 0)))
(assert (<= (* lmin den0) (* num0 scale)))
(assert (<= (* num0 scale) (* lmax den0)))
(assert (>= (* num0 den1) (* num1 den0)))
(assert (= q0 (div (* num0 scale) den0)))
(assert (= q1 (div (* num1 scale) den1)))
; Try to violate q0 >= lmin, q0 <= lmax, or q0 >= q1
(assert (or (< q0 lmin) (> q0 lmax) (< q0 q1)))
(check-sat)
(pop)

; ============================================================================
; CHECK 3: UNSAT — Exact CL = BF Coincidence When C * CDF = A_priori * Scale
; ============================================================================
(push)
(declare-const c_diag Int) (declare-const apriori Int)
(declare-const cdf Int) (declare-const scale Int)
(assert (and (> scale 0) (>= cdf scale) (>= c_diag 0) (>= apriori 0)))
(assert (= (* c_diag cdf) (* apriori scale)))
; Exact rational BF ultimate * cdf == apriori * cdf; assert negation -> UNSAT
(assert (not (= (+ (* c_diag cdf) (* apriori (- cdf scale))) (* apriori cdf))))
(check-sat)
(pop)

; ============================================================================
; CHECK 4: UNSAT — Multi-Peril ASL Conservation & Bounds (Within Limit)
; ============================================================================
(push)
(declare-const g_a Int) (declare-const g_b Int) (declare-const g_c Int)
(declare-const gross Int) (declare-const att Int) (declare-const lim Int)
(declare-const excess Int) (declare-const ceded Int) (declare-const spill Int)
(declare-const prim Int) (declare-const ret Int)

(assert (and (>= g_a 0) (>= g_b 0) (>= g_c 0) (>= att 0) (>= lim 0)))
(assert (= gross (+ g_a g_b g_c)))
(assert (= prim (ite (<= gross att) gross att)))
(assert (= excess (ite (> gross att) (- gross att) 0)))
(assert (= ceded (ite (< excess lim) excess lim)))
(assert (= spill (ite (> excess lim) (- excess lim) 0)))
(assert (= ret (- gross ceded)))

(assert (or
  (not (= (+ ceded ret) gross))
  (not (= (+ prim ceded spill) gross))
  (< ceded 0) (> ceded lim)
  (< prim 0) (> prim att)
  (and (<= gross (+ att lim)) (or (not (= spill 0)) (> ret att)))
))
(check-sat)
(pop)

; ============================================================================
; CHECK 5: UNSAT — ASL Monotonicity & Hard Solvency Veto Under Reserve Deficit
; ============================================================================
(push)
(declare-const g1 Int) (declare-const g2 Int) (declare-const att Int) (declare-const lim Int)
(declare-const c1 Int) (declare-const c2 Int) (declare-const r1 Int) (declare-const r2 Int)
(declare-const surplus Int) (declare-const req_tail Int) (declare-const env_lo Int) (declare-const carried Int)
(declare-const req_res Int) (declare-const eff_surplus Int) (declare-const gate_ok Bool)

(assert (and (<= 0 g1) (<= g1 g2) (>= att 0) (>= lim 0) (>= req_tail 0)))
(assert (= c1 (ite (<= (- g1 att) 0) 0 (ite (<= (- g1 att) lim) (- g1 att) lim))))
(assert (= c2 (ite (<= (- g2 att) 0) 0 (ite (<= (- g2 att) lim) (- g2 att) lim))))
(assert (= r1 (- g1 c1)))
(assert (= r2 (- g2 c2)))
(assert (= req_res (ite (>= req_tail (ite (> env_lo carried) (- env_lo carried) 0))
                         req_tail
                         (ite (> env_lo carried) (- env_lo carried) 0))))
(assert (= eff_surplus (- surplus r1)))
(assert (= gate_ok (and (>= carried env_lo) (>= eff_surplus req_res))))

; Assert either monotonicity failure OR gate passing despite surplus < req_res OR carried < env_lo
(assert (or
  (> c1 c2)
  (> r1 r2)
  (and gate_ok (or (< eff_surplus req_tail) (< carried env_lo)))
))
(check-sat)
(pop)
