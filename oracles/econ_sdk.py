#!/usr/bin/env python3
"""Pure Python stdlib SDK & in-process ctypes session wrapper for ECON v2.0.0."""

from __future__ import annotations

import ctypes
import hashlib
import json
import os
import subprocess
import sys
import tempfile


def _fnv1a64(text: str) -> int:
    h = 0xCBF29CE484222325
    for b in text.encode("utf-8"):
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def _sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


class EconEngine:
    """Thin Python wrapper over `build/econ_cli` returning parsed JSON outputs."""

    def __init__(self, cli_path: str = "build/econ_cli"):
        self.cli_path = cli_path

    def _run_json(self, sub_args: list[str]) -> dict:
        with tempfile.NamedTemporaryFile(suffix=".json", delete=False) as tf:
            jp = tf.name
        try:
            cmd = [self.cli_path] + sub_args + ["--json", jp]
            subprocess.run(cmd, check=True, capture_output=True, text=True)
            with open(jp, "r") as f:
                return json.load(f)
        finally:
            if os.path.exists(jp):
                os.remove(jp)

    def selftest(self) -> int:
        res = subprocess.run([self.cli_path, "selftest"], capture_output=True, text=True)
        return res.returncode

    def arb_scan(self, csv_path: str, cert_path: str | None = None, lean_path: str | None = None, mod_name: str = "CertArb") -> dict:
        args = ["arb-scan", csv_path]
        if cert_path:
            args += ["--cert", cert_path]
        if lean_path:
            args += ["--emit-lean", lean_path, "--name", mod_name]
        return self._run_json(args)

    def mot_bound(self, csv_path: str, payoff: str = "fwd_start", param: float = 1.0, cert_path: str | None = None) -> dict:
        args = ["mot-bound", csv_path, "--payoff", payoff, "--param", str(param)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def risk_dro(self, json_path: str, alpha: float | None = None, cert_path: str | None = None) -> dict:
        args = ["risk-dro", json_path]
        if alpha is not None:
            args += ["--alpha", str(alpha)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def ruin_bound(self, json_path: str, target_ruin: float = 0.005, cert_path: str | None = None) -> dict:
        args = ["ruin-bound", json_path, "--target-ruin", str(target_ruin)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def clear_net(self, json_path: str, alpha_fire: float | None = None, searu: bool = False, cert_path: str | None = None) -> dict:
        args = ["clear-net", json_path]
        if alpha_fire is not None:
            args += ["--alpha-fire", str(alpha_fire)]
        if searu:
            args += ["--searu"]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def mech_verify(self, json_path: str, cert_path: str | None = None) -> dict:
        args = ["mech-verify", json_path]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def bilateral_ms(self, K: int, second_best: bool = False, cert_path: str | None = None) -> dict:
        args = ["bilateral-ms", "--K", str(K)]
        if second_best:
            args += ["--second-best"]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def fisher_eq(self, json_path: str, cert_path: str | None = None) -> dict:
        args = ["fisher-eq", json_path]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def agency_audit(self, json_path: str, beta: float | None = None, cert_path: str | None = None) -> dict:
        args = ["agency-audit", json_path]
        if beta is not None:
            args += ["--beta", str(beta)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def adverse_audit(self, json_path: str, take_rate: float | None = None, cert_path: str | None = None) -> dict:
        args = ["adverse-audit", json_path]
        if take_rate is not None:
            args += ["--take-rate", str(take_rate)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def margin_audit(self, json_path: str, theta: float | None = None, alpha: float | None = None, cert_path: str | None = None) -> dict:
        args = ["margin-audit", json_path]
        if theta is not None:
            args += ["--theta", str(theta)]
        if alpha is not None:
            args += ["--alpha", str(alpha)]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def supply_audit(self, json_path: str, tau: float | None = None, searu: bool = True, cert_path: str | None = None) -> dict:
        args = ["supply-audit", json_path]
        if tau is not None:
            args += ["--tau", str(tau)]
        if searu:
            args += ["--searu"]
        if cert_path:
            args += ["--cert", cert_path]
        return self._run_json(args)

    def audit_inst(self, json_path: str, cert_path: str | None = None, lean_path: str | None = None, mod_name: str = "CertInst") -> dict:
        args = ["audit-inst", json_path]
        if cert_path:
            args += ["--cert", cert_path]
        if lean_path:
            args += ["--emit-lean", lean_path, "--name", mod_name]
        return self._run_json(args)

    def cert_verify(self, cert_path: str, check_hash: bool = True) -> bool:
        args = [self.cli_path, "cert-verify", cert_path]
        if not check_hash:
            args.append("--no-hash")
        res = subprocess.run(args, capture_output=True, text=True)
        return res.returncode == 0

    def pack_wire(self, in_path: str, out_path: str) -> str:
        res = subprocess.run(
            [self.cli_path, "pack-wire", in_path, out_path],
            check=True, capture_output=True, text=True,
        )
        return res.stdout

    def unpack_wire(self, in_path: str) -> dict:
        return self._run_json(["unpack-wire", in_path])

    def xol_tower(self, json_path: str, gross_loss: int | None = None) -> dict:
        args = ["xol-tower", json_path]
        if gross_loss is not None:
            args += ["--gross", str(gross_loss)]
        return self._run_json(args)

    def clear_r0(self, json_path: str, scale: int = 1000) -> dict:
        return self._run_json(["clear-r0", json_path, "--scale", str(scale)])

    def tvar_gate(
        self,
        json_path: str,
        capital: int | None = None,
        alpha_num: int | None = None,
        alpha_den: int | None = None,
    ) -> dict:
        args = ["tvar-gate", json_path]
        if capital is not None:
            args += ["--capital", str(capital)]
        if alpha_num is not None and alpha_den is not None:
            args += ["--alpha-num", str(alpha_num), "--alpha-den", str(alpha_den)]
        return self._run_json(args)

    def ibnr_gate(self, json_path: str, ibnr_held: int | None = None) -> dict:
        args = ["ibnr-gate", json_path]
        if ibnr_held is not None:
            args += ["--ibnr-held", str(ibnr_held)]
        return self._run_json(args)

    def asl_gate(
        self,
        json_path: str,
        surplus: int | None = None,
        attach: int | None = None,
        limit: int | None = None,
    ) -> dict:
        args = ["asl-gate", json_path]
        if surplus is not None:
            args += ["--surplus", str(surplus)]
        if attach is not None:
            args += ["--attach", str(attach)]
        if limit is not None:
            args += ["--limit", str(limit)]
        return self._run_json(args)

    def ibnr_asl(
        self,
        json_path: str,
        ibnr_held: int | None = None,
        surplus: int | None = None,
        attach: int | None = None,
        limit: int | None = None,
    ) -> dict:
        args = ["ibnr-asl", json_path]
        if ibnr_held is not None:
            args += ["--ibnr-held", str(ibnr_held)]
        if surplus is not None:
            args += ["--surplus", str(surplus)]
        if attach is not None:
            args += ["--attach", str(attach)]
        if limit is not None:
            args += ["--limit", str(limit)]
        return self._run_json(args)


class EconFastSession:
    """In-process persistent ctypes clearing & MS session over build/libecon.{dylib,so}."""

    _LIB_CACHE: dict[str, ctypes.CDLL] = {}
    _LIB_META: dict[str, dict[str, str | int]] = {}
    EXPECTED_ABI_SCHEMA = (
        "econ:v=2.0.0:wire=1:sz_cert=37528:sz_net=8480:sz_wire=152:"
        "syms=econ_clear_session_create,econ_clear_session_destroy,"
        "econ_clear_session_sweep,econ_fast_ms_eval,econ_fast_agency_eval,"
        "econ_fast_adverse_eval,econ_fast_margin_eval,econ_fast_supply_eval"
    )
    EXPECTED_ABI_SEAL = _fnv1a64(EXPECTED_ABI_SCHEMA)
    REQUIRED_SYMBOLS = (
        "econ_ffi_abi_seal",
        "econ_ffi_abi_schema",
        "econ_clear_session_create",
        "econ_clear_session_destroy",
        "econ_clear_session_sweep",
        "econ_fast_ms_eval",
        "econ_fast_agency_eval",
        "econ_fast_adverse_eval",
        "econ_fast_margin_eval",
        "econ_fast_supply_eval",
    )

    @classmethod
    def _default_lib_path(cls) -> str:
        ext = "dylib" if sys.platform == "darwin" else "so"
        return os.path.join("build", f"libecon.{ext}")

    @classmethod
    def abi_info(cls, lib_path: str | None = None) -> dict[str, str | int]:
        if lib_path is None:
            lib_path = cls._default_lib_path()
        key = os.path.abspath(lib_path)
        cls._load_lib(key)
        return dict(cls._LIB_META[key])

    @classmethod
    def _load_lib(cls, lib_path: str | None = None, expected_sha256: str | None = None) -> ctypes.CDLL:
        if lib_path is None:
            lib_path = cls._default_lib_path()
        key = os.path.abspath(lib_path)
        if not os.path.isfile(key):
            raise FileNotFoundError(f"ECON shared library not found: {key}")
        lib_sha256 = _sha256_file(key)
        pinned_sha = expected_sha256 or os.environ.get("ECON_LIB_SHA256")
        if pinned_sha and lib_sha256.lower() != pinned_sha.strip().lower():
            raise RuntimeError(
                f"ECON shared library SHA-256 mismatch for {key}: "
                f"got {lib_sha256}, expected {pinned_sha.strip().lower()}"
            )
        if key not in cls._LIB_CACHE:
            lib = ctypes.CDLL(key)
            missing = [sym for sym in cls.REQUIRED_SYMBOLS if not hasattr(lib, sym)]
            if missing:
                raise RuntimeError(
                    f"ECON shared library {key} failed ABI symbol check (missing: {', '.join(missing)})"
                )
            lib.econ_ffi_abi_seal.argtypes = []
            lib.econ_ffi_abi_seal.restype = ctypes.c_uint64
            lib.econ_ffi_abi_schema.argtypes = []
            lib.econ_ffi_abi_schema.restype = ctypes.c_char_p

            raw_schema = lib.econ_ffi_abi_schema()
            got_schema = raw_schema.decode("utf-8") if raw_schema else ""
            got_seal = int(lib.econ_ffi_abi_seal())
            if got_schema != cls.EXPECTED_ABI_SCHEMA or got_seal != cls.EXPECTED_ABI_SEAL or _fnv1a64(got_schema) != got_seal:
                raise RuntimeError(
                    f"ECON FFI ABI seal mismatch for {key}: "
                    f"got seal=0x{got_seal:016x} schema='{got_schema}', "
                    f"expected seal=0x{cls.EXPECTED_ABI_SEAL:016x} schema='{cls.EXPECTED_ABI_SCHEMA}'"
                )

            lib.econ_clear_session_create.argtypes = [ctypes.c_char_p]
            lib.econ_clear_session_create.restype = ctypes.c_void_p
            lib.econ_clear_session_destroy.argtypes = [ctypes.c_void_p]
            lib.econ_clear_session_destroy.restype = None
            lib.econ_clear_session_sweep.argtypes = [
                ctypes.c_void_p, ctypes.c_double, ctypes.c_double, ctypes.c_double,
                ctypes.POINTER(ctypes.c_double),
            ]
            lib.econ_clear_session_sweep.restype = ctypes.c_int
            lib.econ_fast_ms_eval.argtypes = [
                ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_double)
            ]
            lib.econ_fast_ms_eval.restype = ctypes.c_int
            lib.econ_fast_agency_eval.argtypes = [
                ctypes.c_char_p, ctypes.c_double, ctypes.c_double, ctypes.POINTER(ctypes.c_double)
            ]
            lib.econ_fast_agency_eval.restype = ctypes.c_int
            lib.econ_fast_adverse_eval.argtypes = [
                ctypes.c_char_p, ctypes.c_double, ctypes.POINTER(ctypes.c_double)
            ]
            lib.econ_fast_adverse_eval.restype = ctypes.c_int
            lib.econ_fast_margin_eval.argtypes = [
                ctypes.c_char_p, ctypes.c_double, ctypes.c_double, ctypes.c_double, ctypes.POINTER(ctypes.c_double)
            ]
            lib.econ_fast_margin_eval.restype = ctypes.c_int
            lib.econ_fast_supply_eval.argtypes = [
                ctypes.c_char_p, ctypes.c_double, ctypes.POINTER(ctypes.c_double)
            ]
            lib.econ_fast_supply_eval.restype = ctypes.c_int
            cls._LIB_META[key] = {
                "path": key,
                "abi_seal": got_seal,
                "abi_schema": got_schema,
                "lib_sha256": lib_sha256,
            }
            cls._LIB_CACHE[key] = lib
        return cls._LIB_CACHE[key]

    def __init__(self, net_json_path: str | None = None, lib_path: str | None = None):
        self._lib = self._load_lib(lib_path)
        self._sess = None
        if net_json_path is not None:
            self._sess = self._lib.econ_clear_session_create(net_json_path.encode("utf-8"))
            if not self._sess:
                raise RuntimeError(f"Failed to create EconClearingSession for {net_json_path}")

    def close(self) -> None:
        if getattr(self, "_sess", None):
            self._lib.econ_clear_session_destroy(self._sess)
            self._sess = None

    def __del__(self) -> None:
        self.close()

    def sweep_clearing(self, alpha_fire: float, beta_def: float = 0.85, shock_scale: float = 1.0) -> dict:
        if not self._sess:
            raise RuntimeError("No clearing network loaded in EconFastSession")
        buf = (ctypes.c_double * 6)()
        rc = self._lib.econ_clear_session_sweep(
            self._sess, float(alpha_fire), float(beta_def), float(shock_scale), buf
        )
        if rc != 0:
            raise RuntimeError("econ_clear_session_sweep failed")
        return {
            "paid_upper": buf[0],
            "paid_lower": buf[1],
            "multi_eq_gap": buf[2],
            "defaults_lower": int(round(buf[3])),
            "systemic_shortfall": buf[4],
            "min_bailout": buf[5],
        }

    def eval_ms(self, K: int, second_best: bool = True) -> dict:
        buf = (ctypes.c_double * 5)()
        rc = self._lib.econ_fast_ms_eval(int(K), 1 if second_best else 0, buf)
        if rc != 0:
            raise RuntimeError(f"econ_fast_ms_eval failed for K={K}")
        return {
            "K": K,
            "efficient_welfare": buf[0],
            "min_rent": buf[1],
            "max_budget_surplus": buf[2],
            "norm_surplus_ratio": buf[3],
            "second_best_eff_pct": buf[4],
        }

    def eval_agency(self, json_path: str, alpha: float, beta: float) -> dict:
        buf = (ctypes.c_double * 6)()
        rc = self._lib.econ_fast_agency_eval(json_path.encode("utf-8"), float(alpha), float(beta), buf)
        if rc != 0:
            raise RuntimeError(f"econ_fast_agency_eval failed for {json_path}")
        return {
            "ic_margin": buf[0],
            "beta_star": buf[1],
            "sys_ev_gap": buf[2],
            "cantelli_safe": buf[3],
            "cantelli_risk": buf[4],
            "amp_ratio": buf[5],
        }

    def eval_adverse(self, json_path: str, take_rate: float) -> dict:
        buf = (ctypes.c_double * 6)()
        rc = self._lib.econ_fast_adverse_eval(json_path.encode("utf-8"), float(take_rate), buf)
        if rc != 0:
            raise RuntimeError(f"econ_fast_adverse_eval failed for {json_path}")
        return {
            "k_eq": int(round(buf[0])),
            "surviving_mass_frac": buf[1],
            "eq_pool_price": buf[2],
            "platform_revenue": buf[3],
            "critical_r_star": buf[4],
            "safety_margin_r": buf[5],
        }

    def eval_margin(self, json_path: str, theta_mm: float, alpha_impact: float, shock_pct: float = 0.0) -> dict:
        buf = (ctypes.c_double * 6)()
        rc = self._lib.econ_fast_margin_eval(
            json_path.encode("utf-8"), float(theta_mm), float(alpha_impact), float(shock_pct), buf
        )
        if rc != 0:
            raise RuntimeError(f"econ_fast_margin_eval failed for {json_path}")
        return {
            "P_eq": buf[0],
            "bad_debt": buf[1],
            "liquidated_count": int(round(buf[2])),
            "liquidated_units": buf[3],
            "macro_safety_margin": buf[4],
            "theta_opt": buf[5],
        }

    def eval_supply(self, json_path: str, tau: float) -> dict:
        buf = (ctypes.c_double * 6)()
        rc = self._lib.econ_fast_supply_eval(json_path.encode("utf-8"), float(tau), buf)
        if rc != 0:
            raise RuntimeError(f"econ_fast_supply_eval failed for {json_path}")
        return {
            "core_wc_apparent_gain": buf[0],
            "shock_horizon_margin": buf[1],
            "uniform_shortfall": buf[2],
            "searu_shortfall": buf[3],
            "min_bailout_total": buf[4],
            "systemic_safety_margin": buf[5],
        }
