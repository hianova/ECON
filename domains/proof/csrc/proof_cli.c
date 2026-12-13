/* SPDX-License-Identifier: MIT */
#include "proof_uom_ring0.h"
#include "proof_dcf_ring0.h"

#include "flow_sha256_io.h"
#include "info.h"
#include "econ_ring0.h"
#include "mkt_micro_ring0.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Minimal Deterministic I/O & Hex Helpers
 * ============================================================================ */

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz < 0 || sz > (16L * 1024L * 1024L)) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t nr = fread(buf, 1U, (size_t)sz, fp);
    fclose(fp);
    if (nr != (size_t)sz) {
        free(buf);
        return NULL;
    }
    buf[nr] = '\0';
    if (out_len) {
        *out_len = nr;
    }
    return buf;
}

static void bytes_to_hex(const uint8_t *in, size_t len, char *out) {
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0U; i < len; ++i) {
        out[2U * i] = hx[(in[i] >> 4U) & 0xFU];
        out[2U * i + 1U] = hx[in[i] & 0xFU];
    }
    out[2U * len] = '\0';
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_to_bytes(const char *hex, size_t hex_len, uint8_t *out, size_t cap, size_t *out_len) {
    if (!hex || !out || (hex_len % 2U) != 0U) {
        return false;
    }
    size_t need = hex_len / 2U;
    if (need > cap) {
        return false;
    }
    for (size_t i = 0U; i < need; ++i) {
        int hi = hex_nibble(hex[2U * i]);
        int lo = hex_nibble(hex[2U * i + 1U]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    if (out_len) {
        *out_len = need;
    }
    return true;
}

/* ============================================================================
 * Minimal Strict JSON Field Extractors (Zero External Deps)
 * ============================================================================ */

static const char *find_json_key(const char *json, const char *key) {
    char pat[128];
    int n = snprintf(pat, sizeof(pat), "\"%s\"", key);
    if (n <= 0 || (size_t)n >= sizeof(pat)) {
        return NULL;
    }
    const char *p = json;
    while ((p = strstr(p, pat)) != NULL) {
        const char *after = p + (size_t)n;
        while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') {
            after++;
        }
        if (*after == ':') {
            after++;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') {
                after++;
            }
            return after;
        }
        p += (size_t)n;
    }
    return NULL;
}

static bool json_get_u64(const char *json, const char *key, uint64_t *out) {
    const char *v = find_json_key(json, key);
    if (!v || !isdigit((unsigned char)*v)) {
        return false;
    }
    char *endp = NULL;
    unsigned long long val = strtoull(v, &endp, 10);
    if (endp == v) {
        return false;
    }
    *out = (uint64_t)val;
    return true;
}

static bool json_get_string(const char *json, const char *key, char *out, size_t cap) {
    const char *v = find_json_key(json, key);
    if (!v || *v != '"') {
        return false;
    }
    v++;
    size_t i = 0U;
    while (*v != '\0' && *v != '"') {
        if (*v == '\\' && v[1] != '\0') {
            v++;
        }
        if (i + 1U >= cap) {
            return false;
        }
        out[i++] = *v++;
    }
    if (*v != '"') {
        return false;
    }
    out[i] = '\0';
    return true;
}

static bool json_get_u64_array(const char *json, const char *key, uint64_t *arr, size_t max_n, size_t *out_n) {
    const char *v = find_json_key(json, key);
    if (!v || *v != '[') {
        return false;
    }
    v++;
    size_t cnt = 0U;
    while (*v != '\0') {
        while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n' || *v == ',') {
            v++;
        }
        if (*v == ']') {
            *out_n = cnt;
            return true;
        }
        if (!isdigit((unsigned char)*v) || cnt >= max_n) {
            return false;
        }
        char *endp = NULL;
        arr[cnt++] = (uint64_t)strtoull(v, &endp, 10);
        if (endp == v) {
            return false;
        }
        v = endp;
    }
    return false;
}

static bool json_get_i64_array(const char *json, const char *key, int64_t *arr, size_t max_n, size_t *out_n) {
    const char *v = find_json_key(json, key);
    if (!v || *v != '[') {
        return false;
    }
    v++;
    size_t cnt = 0U;
    while (*v != '\0') {
        while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n' || *v == ',') {
            v++;
        }
        if (*v == ']') {
            *out_n = cnt;
            return true;
        }
        if ((!isdigit((unsigned char)*v) && *v != '-') || cnt >= max_n) {
            return false;
        }
        char *endp = NULL;
        arr[cnt++] = (int64_t)strtoll(v, &endp, 10);
        if (endp == v) {
            return false;
        }
        v = endp;
    }
    return false;
}

static bool json_get_u64_matrix4(const char *json, const char *key,
                                 uint64_t mat[PROOF_MAX_HIST][PROOF_NUM_PILLARS],
                                 size_t *out_rows) {
    const char *v = find_json_key(json, key);
    if (!v || *v != '[') {
        return false;
    }
    v++;
    size_t r = 0U;
    while (*v != '\0') {
        while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n' || *v == ',') {
            v++;
        }
        if (*v == ']') {
            *out_rows = r;
            return true;
        }
        if (*v != '[' || r >= PROOF_MAX_HIST) {
            return false;
        }
        v++;
        for (size_t c = 0U; c < PROOF_NUM_PILLARS; ++c) {
            while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n' || *v == ',') {
                v++;
            }
            if (!isdigit((unsigned char)*v)) {
                return false;
            }
            char *endp = NULL;
            mat[r][c] = (uint64_t)strtoull(v, &endp, 10);
            if (endp == v) {
                return false;
            }
            v = endp;
        }
        while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n') {
            v++;
        }
        if (*v != ']') {
            return false;
        }
        v++;
        r++;
    }
    return false;
}

/* ============================================================================
 * Deterministic FLOW HMAC-SHA256 Receipt Derivation & Verification
 * ============================================================================ */

static void derive_receipt_key(uint64_t tag, uint8_t key_out[32], uint8_t key_id_out[32]) {
    uint8_t material[16];
    flow_ir_wire_write_le64(material, UINT64_C(0x50524F4F46554F4D)); /* "PROOFUOM" */
    flow_ir_wire_write_le64(material + 8U, tag);

    flow_sha256_ctx_t kctx;
    flow_sha256_init(&kctx);
    flow_sha256_update(&kctx, material, sizeof(material));
    flow_sha256_final(&kctx, key_out);

    flow_sha256_init(&kctx);
    flow_sha256_update(&kctx, key_out, 32U);
    flow_sha256_final(&kctx, key_id_out);
}

static uint32_t ct_eq_32(const uint8_t a[32], const uint8_t b[32]) {
    uint8_t diff = 0U;
    for (size_t i = 0U; i < 32U; ++i) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return (diff == 0U) ? 1U : 0U;
}

static uint32_t verify_wire_receipt(
    uint64_t tag, const uint8_t *msg, size_t mlen, const uint8_t key_id[32], const uint8_t mac[32]) {
    uint8_t key[32], expected_id[32], expected_mac[32];
    derive_receipt_key(tag, key, expected_id);
    flow_hmac_sha256_bytes(key, 32U, msg, mlen, expected_mac);
    uint32_t id_ok = ct_eq_32(key_id, expected_id);
    uint32_t mac_ok = ct_eq_32(mac, expected_mac);
    memset(key, 0, sizeof(key));
    return id_ok & mac_ok;
}

static void sign_wire_receipt(
    const uint8_t *wire, size_t wire_len,
    uint8_t key_id_out[32],
    uint8_t mac_out[32],
    char sha256_hex_out[65],
    uint32_t *verify_ok_out) {
    uint8_t msg[32 + PROOF_WIRE_MAX_BYTES * 2U];
    char wire_hex[PROOF_WIRE_MAX_BYTES * 2U + 1U];
    bytes_to_hex(wire, wire_len, wire_hex);
    int mlen = snprintf((char *)msg, sizeof(msg), "PRF1:%s", wire_hex);

    flow_sha256_ctx_t sctx;
    uint8_t digest[32];
    flow_sha256_init(&sctx);
    flow_sha256_update(&sctx, msg, (size_t)mlen);
    flow_sha256_final(&sctx, digest);
    flow_sha256_digest_to_hex(digest, sha256_hex_out);

    uint8_t key[32];
    derive_receipt_key(UINT64_C(1), key, key_id_out);
    flow_hmac_sha256_bytes(key, 32U, msg, (size_t)mlen, mac_out);
    memset(key, 0, sizeof(key));
    *verify_ok_out = verify_wire_receipt(UINT64_C(1), msg, (size_t)mlen, key_id_out, mac_out);
}

/* ============================================================================
 * Subcommand 1: selftest
 * ============================================================================ */

static int cmd_selftest(void) {
    proof_uom_req_t req;
    memset(&req, 0, sizeof(req));
    req.as_of_ts = UINT64_C(20241231);
    req.mode = PROOF_MODE_CAUSAL_MDL;
    req.n_hist = 4U;
    for (uint32_t i = 0U; i < 4U; ++i) {
        req.pillar_q16[i] = PROOF_Q16_ONE + (uint64_t)(i + 1U) * UINT64_C(4096);
        req.pillar_ts[i] = UINT64_C(20241231);
    }
    for (uint32_t t = 0U; t < 4U; ++t) {
        req.hist_ts[t] = UINT64_C(20211231) + (uint64_t)t * UINT64_C(10000);
        req.hist_q16[t][0] = PROOF_Q16_ONE + (uint64_t)t * UINT64_C(1200);
        req.hist_q16[t][1] = PROOF_Q16_ONE + (uint64_t)t * UINT64_C(600);
        req.hist_q16[t][2] = PROOF_Q16_ONE + (uint64_t)t * UINT64_C(900);
        req.hist_q16[t][3] = PROOF_Q16_ONE + (uint64_t)t * UINT64_C(2400);
    }

    proof_uom_res_t res;
    if (proof_r0_calibrate_uom(&req, &res) != PROOF_R0_OK ||
        res.weights_ok != 1U || res.bounds_ok != 1U || res.causal_ok != 1U) {
        fprintf(stderr, "FAIL: calibrate selftest\n");
        return 1;
    }

    /* Future-leak test must strictly fail */
    req.pillar_ts[0] = UINT64_C(20250101);
    proof_uom_res_t bad_res;
    if (proof_r0_calibrate_uom(&req, &bad_res) != PROOF_R0_ERR_FUTURE) {
        fprintf(stderr, "FAIL: future leak not rejected\n");
        return 1;
    }

    /* PRF1 wire roundtrip & tamper rejection */
    uint8_t wire[PROOF_WIRE_MAX_BYTES];
    size_t wlen = 0U;
    if (proof_r0_pack_wire(&res, wire, sizeof(wire), &wlen) != PROOF_R0_OK) {
        fprintf(stderr, "FAIL: pack_wire\n");
        return 1;
    }
    proof_uom_res_t rt;
    if (proof_r0_unpack_wire(wire, (uint32_t)wlen, &rt) != PROOF_R0_OK ||
        rt.u_q32 != res.u_q32 || rt.u_q16 != res.u_q16) {
        fprintf(stderr, "FAIL: unpack_wire roundtrip\n");
        return 1;
    }
    wire[wlen - 1U] ^= UINT8_C(0xFF);
    if (proof_r0_unpack_wire(wire, (uint32_t)wlen, &rt) != PROOF_R0_ERR_WIRE) {
        fprintf(stderr, "FAIL: tampered wire accepted\n");
        return 1;
    }
    wire[wlen - 1U] ^= UINT8_C(0xFF);

    /* INFO Joint MDL test */
    info_codec_ws_t *ws = (info_codec_ws_t *)calloc(1U, sizeof(info_codec_ws_t));
    if (!ws) {
        fprintf(stderr, "FAIL: OOM info_codec_ws_t\n");
        return 1;
    }
    const uint8_t s0[] = "AAAABBBBCCCCDDDDAAAABBBBCCCCDDDD";
    const uint8_t s1[] = "AAAABBBBCCCCDDDDAAAABBBBCCCCDDDD";
    const uint8_t *streams[2] = {s0, s1};
    const size_t lens[2] = {sizeof(s0) - 1U, sizeof(s1) - 1U};
    info_joint_mdl_t jmdl;
    info_eval_joint_mdl(ws, streams, lens, 2U, NULL, 0U, 0U, &jmdl);
    free(ws);
    if (jmdl.seq_joint_bits_q12 == 0U || jmdl.seq_joint_bits_q12 > jmdl.sum_indep_bits_q12) {
        fprintf(stderr, "FAIL: INFO joint MDL invalid\n");
        return 1;
    }

    /* ECON Eisenberg-Noe Narrow vs Fractional test */
    econ_r0_clearing_req_t creq;
    econ_r0_clearing_res_t cres;
    memset(&creq, 0, sizeof(creq));
    creq.n_banks = 2U;
    creq.ext_assets[0] = 10000;
    creq.ext_assets[1] = 10000;
    creq.L[0 * 2U + 1U] = 10000;
    creq.L[1 * 2U + 0U] = 10000;
    if (econ_r0_clearing_solve(&creq, &cres) != ECON_R0_OK ||
        cres.systemic_shortfall_lo != 0 || cres.conservation_ok != 1U) {
        fprintf(stderr, "FAIL: ECON narrow clearing\n");
        return 1;
    }

    /* FLOW HMAC-SHA256 Receipt check + 1-bit tamper check */
    uint8_t key_id[32], mac[32];
    char sha_hex[65];
    uint32_t vok = 0U;
    sign_wire_receipt(wire, wlen, key_id, mac, sha_hex, &vok);
    if (vok != 1U) {
        fprintf(stderr, "FAIL: FLOW HMAC-SHA256 receipt sign/verify\n");
        return 1;
    }
    /* Flip 1 byte in MAC & verify rejection */
    mac[0] ^= UINT8_C(0x01);
    char wire_hex[PROOF_WIRE_MAX_BYTES * 2U + 1U];
    uint8_t msg[32 + PROOF_WIRE_MAX_BYTES * 2U];
    bytes_to_hex(wire, wlen, wire_hex);
    int mlen = snprintf((char *)msg, sizeof(msg), "PRF1:%s", wire_hex);
    uint32_t tamper_ok = verify_wire_receipt(UINT64_C(1), msg, (size_t)mlen, key_id, mac);
    if (tamper_ok != 0U) {
        fprintf(stderr, "FAIL: tampered receipt MAC accepted\n");
        return 1;
    }

    /* v2 Real DCF Corridor + Dealer Anchor + MKT GLT cross-check */
    proof_dcf_req_t dreq = {
        UINT64_C(20241231), UINT64_C(20241231), 5U, 300U, 200U, 150U,
        UINT64_C(1000), UINT64_C(1200), 60000U, 80000U, UINT64_C(999999)
    };
    proof_dcf_res_t dres;
    if (proof_r0_real_dcf_corridor(&dreq, &dres) != PROOF_DCF_OK ||
        dres.v_min_u == UINT64_C(0) || dres.v_min_u > dres.v_max_u) {
        fprintf(stderr, "FAIL: DCF corridor selftest\n");
        return 1;
    }
    proof_dealer_req_t dlreq = {dres, dres.v_max_u * UINT64_C(2), 2000U, 40U, 300U, 5000U, 250U, 1U};
    proof_dealer_res_t dlres;
    if (proof_r0_dealer_compare(&dlreq, &dlres) != PROOF_DCF_OK ||
        dlres.anchored_overlend_u != UINT64_C(0) || dlres.bank_bubble_overlend_u == UINT64_C(0)) {
        fprintf(stderr, "FAIL: Dealer bubble cap selftest\n");
        return 1;
    }
    mkt_as_cfg_t mcfg = {MKT_Q16_ONE, MKT_Q16_ONE * 2, MKT_Q16_ONE / 10, MKT_Q16_ONE,
                         MKT_Q16_ONE * 10, 64, MKT_Q16_ONE / 4, MKT_Q16_ONE / 4, MKT_Q16_ONE / 2};
    mkt_mm_quote_t mq = mkt_glt_toxic_quote_ring0(MKT_Q16_ONE * 100, MKT_Q16_ONE * 2,
                                                  MKT_Q16_ONE / 3, 64, 0, 0, &mcfg);
    if (mq.ask_q16 <= mq.bid_q16) {
        fprintf(stderr, "FAIL: MKT GLT cross-check\n");
        return 1;
    }

    printf("SELFTEST PASS: ring0=OK wire_bytes=%zu info_joint_bits_q12=%" PRIu64
           " econ_shortfall=%" PRId64 " flow_hmac_sha256_ok=1 dcf_corridor=[%" PRIu64 ",%" PRIu64
           "] mkt_spread_q16=%" PRId64 " sha256=%s\n",
           wlen, jmdl.seq_joint_bits_q12, cres.systemic_shortfall_lo,
           dres.v_min_u, dres.v_max_u, (int64_t)(mq.ask_q16 - mq.bid_q16), sha_hex);
    return 0;
}

/* ============================================================================
 * Subcommand 2: calibrate
 * ============================================================================ */

static int cmd_calibrate(int argc, char **argv) {
    const char *in_path = NULL;
    const char *cert_path = NULL;
    const char *mode_str = "causal-mdl";
    uint64_t cli_as_of = 0U;

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            in_path = argv[++i];
        } else if (strcmp(argv[i], "--as-of") == 0 && i + 1 < argc) {
            cli_as_of = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            mode_str = argv[++i];
        } else if (strcmp(argv[i], "--cert") == 0 && i + 1 < argc) {
            cert_path = argv[++i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: proof_cli calibrate --input <json> [--as-of YYYYMMDD] [--mode fixed|causal-mdl] [--cert out.proofcert.json]\n");
        return 2;
    }

    char *json = read_entire_file(in_path, NULL);
    if (!json) {
        fprintf(stderr, "ERROR: cannot read %s\n", in_path);
        return 2;
    }

    proof_uom_req_t req;
    memset(&req, 0, sizeof(req));
    uint64_t file_as_of = 0U;
    if (!json_get_u64(json, "as_of_ts", &file_as_of)) {
        file_as_of = cli_as_of;
    }
    req.as_of_ts = (cli_as_of != 0U) ? cli_as_of : file_as_of;

    if (strcmp(mode_str, "fixed") == 0) {
        req.mode = PROOF_MODE_FIXED;
    } else if (strcmp(mode_str, "causal-mdl") == 0) {
        req.mode = PROOF_MODE_CAUSAL_MDL;
    } else {
        free(json);
        fprintf(stderr, "ERROR: unknown mode %s\n", mode_str);
        return 2;
    }

    size_t np = 0U, nts = 0U;
    if (!json_get_u64_array(json, "pillar_q16", req.pillar_q16, PROOF_NUM_PILLARS, &np) ||
        np != PROOF_NUM_PILLARS ||
        !json_get_u64_array(json, "pillar_ts", req.pillar_ts, PROOF_NUM_PILLARS, &nts) ||
        nts != PROOF_NUM_PILLARS) {
        free(json);
        fprintf(stderr, "ERROR: invalid pillar_q16 or pillar_ts\n");
        return 2;
    }

    size_t nh_rows = 0U, nht = 0U;
    if (find_json_key(json, "hist_q16") != NULL) {
        if (!json_get_u64_matrix4(json, "hist_q16", req.hist_q16, &nh_rows) ||
            !json_get_u64_array(json, "hist_ts", req.hist_ts, PROOF_MAX_HIST, &nht) ||
            nh_rows != nht) {
            free(json);
            fprintf(stderr, "ERROR: invalid hist_q16 or hist_ts\n");
            return 2;
        }
        req.n_hist = (uint32_t)nh_rows;
    }
    free(json);

    proof_uom_res_t res;
    int32_t rc = proof_r0_calibrate_uom(&req, &res);
    if (rc != PROOF_R0_OK) {
        fprintf(stderr, "REJECTED calibrate rc=%d (%s)\n", rc,
                (rc == PROOF_R0_ERR_FUTURE) ? "FUTURE_LEAK_VIOLATION" : "INVALID_OR_BOUNDS");
        return 3;
    }

    uint8_t wire[PROOF_WIRE_MAX_BYTES];
    size_t wlen = 0U;
    if (proof_r0_pack_wire(&res, wire, sizeof(wire), &wlen) != PROOF_R0_OK) {
        fprintf(stderr, "ERROR: pack_wire failed\n");
        return 3;
    }
    char wire_hex[PROOF_WIRE_MAX_BYTES * 2U + 1U];
    bytes_to_hex(wire, wlen, wire_hex);

    uint8_t key_id[32], mac[32];
    char key_id_hex[65], mac_hex[65], sha_hex[65];
    uint32_t vok = 0U;
    sign_wire_receipt(wire, wlen, key_id, mac, sha_hex, &vok);
    bytes_to_hex(key_id, sizeof(key_id), key_id_hex);
    bytes_to_hex(mac, sizeof(mac), mac_hex);

    char out_json[8192];
    snprintf(out_json, sizeof(out_json),
             "{\n"
             "  \"wire_magic\": \"PRF1\",\n"
             "  \"as_of_ts\": %" PRIu64 ",\n"
             "  \"mode\": \"%s\",\n"
             "  \"weights_bps\": [%u, %u, %u, %u],\n"
             "  \"u_q32\": %" PRIu64 ",\n"
             "  \"u_q16\": %" PRIu64 ",\n"
             "  \"u_float_approx\": %.6f,\n"
             "  \"min_pillar_q16\": %" PRIu64 ",\n"
             "  \"max_pillar_q16\": %" PRIu64 ",\n"
             "  \"causal_disp_q16\": %" PRIu64 ",\n"
             "  \"wire_bytes\": %zu,\n"
             "  \"wire_hex\": \"%s\",\n"
             "  \"payload_sha256\": \"%s\",\n"
             "  \"receipt_scheme\": \"FLOW_HMAC_SHA256\",\n"
             "  \"receipt_verify_ok\": %s,\n"
             "  \"receipt_key_id_hex\": \"%s\",\n"
             "  \"receipt_mac_hex\": \"%s\"\n"
             "}\n",
             res.as_of_ts,
             (res.mode == PROOF_MODE_FIXED) ? "fixed" : "causal-mdl",
             res.weights_bps[0], res.weights_bps[1], res.weights_bps[2], res.weights_bps[3],
             res.u_q32, res.u_q16, (double)res.u_q32 / 4294967296.0,
             res.min_pillar_q16, res.max_pillar_q16, res.causal_disp_q16,
             wlen, wire_hex, sha_hex,
             (vok == 1U) ? "true" : "false",
             key_id_hex, mac_hex);

    if (cert_path) {
        FILE *cf = fopen(cert_path, "wb");
        if (!cf) {
            fprintf(stderr, "ERROR: cannot write %s\n", cert_path);
            return 4;
        }
        fputs(out_json, cf);
        fclose(cf);
    }

    printf("%s", out_json);
    return (vok == 1U) ? 0 : 4;
}

/* ============================================================================
 * Subcommand 3: verify-cert
 * ============================================================================ */

static int cmd_verify_cert(int argc, char **argv) {
    const char *cert_path = NULL;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--cert") == 0 && i + 1 < argc) {
            cert_path = argv[++i];
        }
    }
    if (!cert_path) {
        fprintf(stderr, "Usage: proof_cli verify-cert --cert <file.proofcert.json>\n");
        return 2;
    }
    char *json = read_entire_file(cert_path, NULL);
    if (!json) {
        fprintf(stderr, "ERROR: cannot read %s\n", cert_path);
        return 2;
    }

    char wire_hex[PROOF_WIRE_MAX_BYTES * 2U + 1U];
    char sha_claimed[65];
    char key_id_hex[65], mac_hex[65];
    uint8_t key_id[32], mac[32];

    if (!json_get_string(json, "wire_hex", wire_hex, sizeof(wire_hex)) ||
        !json_get_string(json, "payload_sha256", sha_claimed, sizeof(sha_claimed)) ||
        !json_get_string(json, "receipt_key_id_hex", key_id_hex, sizeof(key_id_hex)) ||
        !json_get_string(json, "receipt_mac_hex", mac_hex, sizeof(mac_hex))) {
        free(json);
        fprintf(stderr, "REJECTED: missing fields in cert\n");
        return 3;
    }
    free(json);

    uint8_t wire[PROOF_WIRE_MAX_BYTES];
    size_t wlen = 0U, idlen = 0U, maclen = 0U;
    if (!hex_to_bytes(wire_hex, strlen(wire_hex), wire, sizeof(wire), &wlen) ||
        !hex_to_bytes(key_id_hex, strlen(key_id_hex), key_id, sizeof(key_id), &idlen) ||
        idlen != sizeof(key_id) ||
        !hex_to_bytes(mac_hex, strlen(mac_hex), mac, sizeof(mac), &maclen) ||
        maclen != sizeof(mac)) {
        fprintf(stderr, "REJECTED: invalid hex lengths\n");
        return 3;
    }

    proof_uom_res_t res;
    if (proof_r0_unpack_wire(wire, (uint32_t)wlen, &res) != PROOF_R0_OK) {
        fprintf(stderr, "REJECTED: invalid PRF1 wire binary\n");
        return 3;
    }

    uint8_t msg[32 + PROOF_WIRE_MAX_BYTES * 2U];
    int mlen = snprintf((char *)msg, sizeof(msg), "PRF1:%s", wire_hex);
    flow_sha256_ctx_t sctx;
    uint8_t digest[32];
    char sha_got[65];
    flow_sha256_init(&sctx);
    flow_sha256_update(&sctx, msg, (size_t)mlen);
    flow_sha256_final(&sctx, digest);
    flow_sha256_digest_to_hex(digest, sha_got);
    if (strcmp(sha_got, sha_claimed) != 0) {
        fprintf(stderr, "REJECTED: sha256 mismatch\n");
        return 3;
    }

    uint32_t vok = verify_wire_receipt(UINT64_C(1), msg, (size_t)mlen, key_id, mac);
    if (vok != 1U) {
        fprintf(stderr, "REJECTED: FLOW HMAC-SHA256 receipt invalid\n");
        return 3;
    }

    printf("{\"verify_ok\": true, \"as_of_ts\": %" PRIu64 ", \"u_q32\": %" PRIu64 ", \"u_q16\": %" PRIu64 "}\n",
           res.as_of_ts, res.u_q32, res.u_q16);
    return 0;
}

/* ============================================================================
 * Subcommand 4: compare-mdl (using INFO Ring-0 Joint MDL)
 * ============================================================================ */

static int cmd_compare_mdl(int argc, char **argv) {
    const char *in_path = NULL;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            in_path = argv[++i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: proof_cli compare-mdl --input <mdl_streams.json>\n");
        return 2;
    }
    char *json = read_entire_file(in_path, NULL);
    if (!json) {
        fprintf(stderr, "ERROR: cannot read %s\n", in_path);
        return 2;
    }

    static const char *CANDS[] = {"U_t_fixed", "U_t_mdl", "USD", "LCU", "CPI", "Equity", "BTC"};
    const size_t n_cands = sizeof(CANDS) / sizeof(CANDS[0]);

    info_codec_ws_t *ws = (info_codec_ws_t *)calloc(1U, sizeof(info_codec_ws_t));
    if (!ws) {
        free(json);
        return 4;
    }

    printf("{\n  \"results\": [\n");
    int printed = 0;
    for (size_t c = 0U; c < n_cands; ++c) {
        char stream_buf[64][512];
        const uint8_t *ptrs[64];
        size_t lens[64];
        size_t n_streams = 0U;

        const char *k = find_json_key(json, CANDS[c]);
        if (!k || *k != '[') {
            continue;
        }
        k++;
        while (*k != '\0') {
            while (*k == ' ' || *k == '\t' || *k == '\r' || *k == '\n' || *k == ',') {
                k++;
            }
            if (*k == ']') {
                break;
            }
            if (*k != '"' || n_streams >= 64U) {
                break;
            }
            k++;
            size_t sl = 0U;
            while (*k != '\0' && *k != '"') {
                if (sl + 1U < sizeof(stream_buf[0])) {
                    stream_buf[n_streams][sl++] = *k;
                }
                k++;
            }
            if (*k == '"') k++;
            stream_buf[n_streams][sl] = '\0';
            ptrs[n_streams] = (const uint8_t *)stream_buf[n_streams];
            lens[n_streams] = sl;
            n_streams++;
        }
        if (n_streams == 0U) {
            continue;
        }

        info_joint_mdl_t jmdl;
        info_eval_joint_mdl(ws, ptrs, lens, (uint32_t)n_streams, NULL, 0U, INFO_CODEC_FLAG_ALG, &jmdl);
        size_t tot_bytes = 0U;
        for (size_t i = 0U; i < n_streams; ++i) tot_bytes += lens[i];

        if (printed > 0) printf(",\n");
        printf("    {\"numeraire\": \"%s\", \"streams\": %zu, \"total_bytes\": %zu, "
               "\"sum_indep_bits_q12\": %" PRIu64 ", \"seq_joint_bits_q12\": %" PRIu64 ", "
               "\"seq_joint_bits\": %.4f, \"bits_per_byte\": %.4f}",
               CANDS[c], n_streams, tot_bytes,
               jmdl.sum_indep_bits_q12, jmdl.seq_joint_bits_q12,
               (double)jmdl.seq_joint_bits_q12 / 4096.0,
               (tot_bytes > 0U) ? ((double)jmdl.seq_joint_bits_q12 / 4096.0 / (double)tot_bytes) : 0.0);
        printed++;
    }
    printf("\n  ]\n}\n");
    free(ws);
    free(json);
    return 0;
}

/* ============================================================================
 * Subcommand 5: clear-compare (ECON Eisenberg-Noe + Proof Ring-0 + FLOW HMAC)
 * ============================================================================ */

static int cmd_clear_compare(int argc, char **argv) {
    const char *in_path = NULL;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            in_path = argv[++i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: proof_cli clear-compare --input <clear.json>\n");
        return 2;
    }
    char *json = read_entire_file(in_path, NULL);
    if (!json) {
        fprintf(stderr, "ERROR: cannot read %s\n", in_path);
        return 2;
    }

    uint64_t n_banks64 = 0U, n_peers64 = 1000U, dur_gap64 = 30U;
    uint64_t pow_relay_q16 = 655U, local_verify_q16 = 655U;
    json_get_u64(json, "n_banks", &n_banks64);
    json_get_u64(json, "n_peers", &n_peers64);
    json_get_u64(json, "frac_duration_gap_days", &dur_gap64);
    json_get_u64(json, "pow_per_peer_relay_q16", &pow_relay_q16);
    json_get_u64(json, "local_verify_q16", &local_verify_q16);

    if (n_banks64 < 2U || n_banks64 > ECON_R0_MAX_BANKS) {
        free(json);
        fprintf(stderr, "ERROR: n_banks out of bounds\n");
        return 2;
    }
    uint32_t nb = (uint32_t)n_banks64;

    int64_t frac_assets[ECON_R0_MAX_BANKS] = {0};
    int64_t narrow_assets[ECON_R0_MAX_BANKS] = {0};
    int64_t liab[ECON_R0_MAX_BANKS * ECON_R0_MAX_BANKS] = {0};
    size_t na1 = 0U, na2 = 0U, nl = 0U;

    if (!json_get_i64_array(json, "frac_ext_assets", frac_assets, ECON_R0_MAX_BANKS, &na1) || na1 != nb ||
        !json_get_i64_array(json, "narrow_ext_assets", narrow_assets, ECON_R0_MAX_BANKS, &na2) || na2 != nb ||
        !json_get_i64_array(json, "L", liab, ECON_R0_MAX_BANKS * ECON_R0_MAX_BANKS, &nl) ||
        nl != (size_t)nb * (size_t)nb) {
        free(json);
        fprintf(stderr, "ERROR: invalid clearing arrays\n");
        return 2;
    }
    free(json);

    econ_r0_clearing_req_t req_frac, req_narrow;
    econ_r0_clearing_res_t res_frac, res_narrow;
    memset(&req_frac, 0, sizeof(req_frac));
    memset(&req_narrow, 0, sizeof(req_narrow));
    req_frac.n_banks = nb;
    req_narrow.n_banks = nb;
    for (uint32_t i = 0U; i < nb; ++i) {
        req_frac.ext_assets[i] = frac_assets[i];
        req_narrow.ext_assets[i] = narrow_assets[i];
    }
    for (size_t k = 0U; k < (size_t)nb * (size_t)nb; ++k) {
        req_frac.L[k] = liab[k];
        req_narrow.L[k] = liab[k];
    }

    if (econ_r0_clearing_solve(&req_frac, &res_frac) != ECON_R0_OK ||
        econ_r0_clearing_solve(&req_narrow, &res_narrow) != ECON_R0_OK) {
        fprintf(stderr, "ERROR: econ_r0_clearing_solve failed\n");
        return 3;
    }

    uint64_t sum_narrow_assets = 0U, sum_frac_assets = 0U, sum_liab = 0U;
    for (uint32_t i = 0U; i < nb; ++i) {
        if (narrow_assets[i] > 0) sum_narrow_assets += (uint64_t)narrow_assets[i];
        if (frac_assets[i] > 0) sum_frac_assets += (uint64_t)frac_assets[i];
    }
    for (size_t k = 0U; k < (size_t)nb * (size_t)nb; ++k) {
        if (liab[k] > 0) sum_liab += (uint64_t)liab[k];
    }

    proof_clear_arch_req_t arch_n = {sum_narrow_assets, sum_liab, 0U, (uint32_t)n_peers64, local_verify_q16, UINT64_C(0)};
    proof_clear_arch_req_t arch_f = {sum_frac_assets, sum_liab, (uint32_t)dur_gap64, 1U, local_verify_q16, UINT64_C(0)};
    proof_clear_arch_req_t arch_p = {sum_liab, sum_liab, 0U, (uint32_t)n_peers64, local_verify_q16, pow_relay_q16};

    proof_clear_arch_res_t r_n, r_f, r_p;
    proof_r0_eval_clear_arch(&arch_n, &r_n);
    proof_r0_eval_clear_arch(&arch_f, &r_f);
    proof_r0_eval_clear_arch(&arch_p, &r_p);

    /* Compute and verify an O(1) 32-byte FLOW HMAC-SHA256 receipt covering the narrow settlement summary */
    uint8_t receipt_payload[32];
    flow_ir_wire_write_le64(receipt_payload + 0U, (uint64_t)res_narrow.total_paid_lo);
    flow_ir_wire_write_le64(receipt_payload + 8U, (uint64_t)res_narrow.systemic_shortfall_lo);
    flow_ir_wire_write_le64(receipt_payload + 16U, (uint64_t)res_narrow.conservation_ok);
    flow_ir_wire_write_le64(receipt_payload + 24U, (uint64_t)nb);

    uint8_t rkey[32], rkey_id[32], rmac[32];
    derive_receipt_key(UINT64_C(2), rkey, rkey_id);
    flow_hmac_sha256_bytes(rkey, 32U, receipt_payload, sizeof(receipt_payload), rmac);
    memset(rkey, 0, sizeof(rkey));
    uint32_t receipt_ok = verify_wire_receipt(
        UINT64_C(2), receipt_payload, sizeof(receipt_payload), rkey_id, rmac);

    printf("{\n"
           "  \"n_banks\": %u,\n"
           "  \"n_peers\": %" PRIu64 ",\n"
           "  \"narrow_ut\": {\n"
           "    \"default_count\": %u,\n"
           "    \"systemic_shortfall\": %" PRId64 ",\n"
           "    \"total_paid\": %" PRId64 ",\n"
           "    \"verify_entropy_q16\": %" PRIu64 ",\n"
           "    \"externality_cost_q16\": %" PRIu64 ",\n"
           "    \"info_insensitive_ok\": %s,\n"
           "    \"receipt_bytes\": %u,\n"
           "    \"receipt_verify_ok\": %s\n"
           "  },\n"
           "  \"fractional_bank\": {\n"
           "    \"default_count\": %u,\n"
           "    \"contagion_count\": %u,\n"
           "    \"systemic_shortfall\": %" PRId64 ",\n"
           "    \"total_paid\": %" PRId64 ",\n"
           "    \"verify_entropy_q16\": %" PRIu64 ",\n"
           "    \"info_insensitive_ok\": %s\n"
           "  },\n"
           "  \"pow_global_broadcast\": {\n"
           "    \"systemic_shortfall\": 0,\n"
           "    \"verify_entropy_q16\": %" PRIu64 ",\n"
           "    \"externality_cost_q16\": %" PRIu64 ",\n"
           "    \"total_friction_q16\": %" PRIu64 "\n"
           "  }\n"
           "}\n",
           nb, n_peers64,
           res_narrow.default_count_lo, res_narrow.systemic_shortfall_lo, res_narrow.total_paid_lo,
           r_n.verify_entropy_q16, r_n.externality_cost_q16,
           (r_n.info_insensitive_ok == 1U) ? "true" : "false",
           (unsigned)sizeof(rmac), (receipt_ok == 1U) ? "true" : "false",
           res_frac.default_count_lo, res_frac.contagion_count_lo,
           res_frac.systemic_shortfall_lo, res_frac.total_paid_lo,
           r_f.verify_entropy_q16,
           (r_f.info_insensitive_ok == 1U) ? "true" : "false",
           r_p.verify_entropy_q16, r_p.externality_cost_q16, r_p.total_friction_q16);
    return (receipt_ok == 1U) ? 0 : 4;
}

/* ============================================================================
 * Subcommand 6: dcf-dealer (Proof v2 Real DCF Corridor + Dealer Anchor + MKT)
 * ============================================================================ */

static int cmd_dcf_dealer(int argc, char **argv) {
    const char *in_path = NULL;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            in_path = argv[++i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: proof_cli dcf-dealer --input <dcf_dealer.json>\n");
        return 2;
    }
    char *json = read_entire_file(in_path, NULL);
    if (!json) {
        fprintf(stderr, "ERROR: cannot read %s\n", in_path);
        return 2;
    }

    proof_dcf_req_t dreq;
    memset(&dreq, 0, sizeof(dreq));
    uint64_t tmp64 = 0U;
    if (!json_get_u64(json, "event_ts", &dreq.event_ts) ||
        !json_get_u64(json, "as_of_ts", &dreq.as_of_ts) ||
        !json_get_u64(json, "horizon_yrs", &tmp64)) {
        free(json);
        fprintf(stderr, "ERROR: missing required DCF timestamps/horizon\n");
        return 2;
    }
    dreq.horizon_yrs = (uint32_t)tmp64;

    if (json_get_u64(json, "r_real_bps", &tmp64)) dreq.r_real_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "obs_risk_bps", &tmp64)) dreq.obs_risk_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "disp_spread_bps", &tmp64)) dreq.disp_spread_bps = (uint32_t)tmp64;
    if (!json_get_u64(json, "cf_lo_u", &dreq.cf_lo_u) ||
        !json_get_u64(json, "cf_hi_u", &dreq.cf_hi_u)) {
        free(json);
        fprintf(stderr, "ERROR: missing cf_lo_u or cf_hi_u\n");
        return 2;
    }
    dreq.term_mult_lo_bps = 40000U;
    dreq.term_mult_hi_bps = 60000U;
    if (json_get_u64(json, "term_mult_lo_bps", &tmp64)) dreq.term_mult_lo_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "term_mult_hi_bps", &tmp64)) dreq.term_mult_hi_bps = (uint32_t)tmp64;
    json_get_u64(json, "book_debt_ignored", &dreq.book_debt_ignored);

    proof_dealer_req_t dlreq;
    memset(&dlreq, 0, sizeof(dlreq));
    dlreq.bank_haircut_bps = 2000U;
    dlreq.base_spread_bps = 50U;
    dlreq.vpin_bps = 200U;
    dlreq.inv_ratio_bps = 5000U;
    dlreq.toxic_vpin_bps = 350U;
    dlreq.phys_intact = 1U;
    if (!json_get_u64(json, "mkt_px_u", &dlreq.mkt_px_u)) {
        free(json);
        fprintf(stderr, "ERROR: missing mkt_px_u\n");
        return 2;
    }
    if (json_get_u64(json, "bank_haircut_bps", &tmp64)) dlreq.bank_haircut_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "base_spread_bps", &tmp64)) dlreq.base_spread_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "vpin_bps", &tmp64)) dlreq.vpin_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "inv_ratio_bps", &tmp64)) dlreq.inv_ratio_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "toxic_vpin_bps", &tmp64)) dlreq.toxic_vpin_bps = (uint32_t)tmp64;
    if (json_get_u64(json, "phys_intact", &tmp64)) dlreq.phys_intact = (uint32_t)tmp64;
    free(json);

    proof_dcf_res_t dres;
    int32_t rc = proof_r0_real_dcf_corridor(&dreq, &dres);
    if (rc != PROOF_DCF_OK) {
        fprintf(stderr, "REJECTED dcf corridor rc=%d\n", rc);
        return 3;
    }
    dlreq.dcf = dres;
    proof_dealer_res_t dlres;
    rc = proof_r0_dealer_compare(&dlreq, &dlres);
    if (rc != PROOF_DCF_OK) {
        fprintf(stderr, "REJECTED dealer compare rc=%d\n", rc);
        return 3;
    }

    /* Cross-check MKT GLT toxic quote spread in Q16 bps */
    int64_t mid_q16 = MKT_Q16_ONE * 100;
    int64_t inv_q16 = (int64_t)((uint64_t)dlreq.inv_ratio_bps * (uint64_t)MKT_Q16_ONE / UINT64_C(1000));
    int64_t vpin_q16 = (int64_t)((uint64_t)dlreq.vpin_bps * (uint64_t)MKT_Q16_ONE / UINT64_C(10000));
    mkt_as_cfg_t mcfg = {MKT_Q16_ONE, MKT_Q16_ONE * 2, MKT_Q16_ONE / 10, MKT_Q16_ONE,
                         MKT_Q16_ONE * 10, (int64_t)dlreq.base_spread_bps * 6,
                         MKT_Q16_ONE * 2, MKT_Q16_ONE, (int64_t)dlreq.toxic_vpin_bps * 6};
    mkt_mm_quote_t mq = mkt_glt_toxic_quote_ring0(mid_q16, inv_q16, vpin_q16, 0, 0, 0, &mcfg);

    static const char *REGIMES[] = {"INSIDE_CORRIDOR", "BUBBLE_CAP", "FIRESALE_DAMP"};
    const char *reg_name = (dlres.regime_code < 3U) ? REGIMES[dlres.regime_code] : "UNKNOWN";

    printf("{\n"
           "  \"v_min_u\": %" PRIu64 ",\n"
           "  \"v_max_u\": %" PRIu64 ",\n"
           "  \"mult_lo_q32\": %" PRIu64 ",\n"
           "  \"mult_hi_q32\": %" PRIu64 ",\n"
           "  \"regime\": \"%s\",\n"
           "  \"bank_max_loan_u\": %" PRIu64 ",\n"
           "  \"bank_bubble_overlend_u\": %" PRIu64 ",\n"
           "  \"anchored_max_loan_u\": %" PRIu64 ",\n"
           "  \"anchored_overlend_u\": %" PRIu64 ",\n"
           "  \"anchored_haircut_bps\": %u,\n"
           "  \"pure_spread_bps\": %u,\n"
           "  \"anchored_spread_bps\": %u,\n"
           "  \"spread_saved_bps\": %u,\n"
           "  \"pure_liquidity_cliff\": %s,\n"
           "  \"anchored_liquidity_cliff\": %s,\n"
           "  \"mkt_glt_half_spread_q16\": %" PRId64 ",\n"
           "  \"mkt_glt_toxic_guard\": %u\n"
           "}\n",
           dres.v_min_u, dres.v_max_u, dres.mult_lo_q32, dres.mult_hi_q32, reg_name,
           dlres.bank_max_loan_u, dlres.bank_bubble_overlend_u,
           dlres.anchored_max_loan_u, dlres.anchored_overlend_u,
           dlres.anchored_haircut_bps,
           dlres.pure_spread_bps, dlres.anchored_spread_bps, dlres.spread_saved_bps,
           (dlres.pure_liquidity_cliff == 1U) ? "true" : "false",
           (dlres.anchored_liquidity_cliff == 1U) ? "true" : "false",
           (int64_t)((mq.ask_q16 - mq.bid_q16) / 2), mq.toxic_guard);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: proof_cli <selftest|calibrate|verify-cert|compare-mdl|clear-compare|dcf-dealer>\n");
        return 2;
    }
    if (strcmp(argv[1], "selftest") == 0) {
        return cmd_selftest();
    }
    if (strcmp(argv[1], "calibrate") == 0) {
        return cmd_calibrate(argc, argv);
    }
    if (strcmp(argv[1], "verify-cert") == 0) {
        return cmd_verify_cert(argc, argv);
    }
    if (strcmp(argv[1], "compare-mdl") == 0) {
        return cmd_compare_mdl(argc, argv);
    }
    if (strcmp(argv[1], "clear-compare") == 0) {
        return cmd_clear_compare(argc, argv);
    }
    if (strcmp(argv[1], "dcf-dealer") == 0) {
        return cmd_dcf_dealer(argc, argv);
    }
    fprintf(stderr, "Unknown subcommand: %s\n", argv[1]);
    return 2;
}
