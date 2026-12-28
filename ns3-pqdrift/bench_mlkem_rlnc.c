#include <oqs/oqs.h>
#include <openssl/hmac.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* GF(2^8) arithmetic with primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11D) */
static uint8_t gf_exp[512];
static uint8_t gf_log[256];

static void gf_init(void) {
    uint16_t x = 1;
    for (int i = 0; i < 255; i++) {
        gf_exp[i] = (uint8_t)x;
        gf_log[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100) x ^= 0x11D;
    }
    for (int i = 255; i < 512; i++) gf_exp[i] = gf_exp[i - 255];
    gf_log[0] = 0;
}

static inline uint8_t gf_mul(uint8_t a, uint8_t b) {
    if (a == 0 || b == 0) return 0;
    return gf_exp[(int)gf_log[a] + (int)gf_log[b]];
}

static inline uint8_t gf_inv(uint8_t a) {
    return gf_exp[255 - gf_log[a]];
}

/* Deterministic PRNG for RLNC coding vector g_i from (epoch, sym_id) */
static void gen_coding_vec(uint16_t epoch, uint16_t sym_id, int K, uint8_t *g) {
    memset(g, 0, K);
    if (sym_id < K) {
        /* Systematic symbol */
        g[sym_id] = 1;
        return;
    }
    uint32_t state = ((uint32_t)epoch << 16) ^ ((uint32_t)sym_id * 2654435761u) ^ 0x9e3779b9u;
    for (int j = 0; j < K; j++) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        uint8_t v = (uint8_t)(state & 0xFF);
        g[j] = (v == 0) ? 1 : v;
    }
}

/* Encode one coded symbol c_i = sum_j g[j] * src[j] over GF(2^8) */
static void rlnc_encode_sym(const uint8_t *src, int K, int sym_len, const uint8_t *g, uint8_t *out) {
    memset(out, 0, sym_len);
    for (int j = 0; j < K; j++) {
        uint8_t coeff = g[j];
        if (coeff == 0) continue;
        const uint8_t *row = src + j * sym_len;
        if (coeff == 1) {
            for (int b = 0; b < sym_len; b++) out[b] ^= row[b];
        } else {
            int lc = gf_log[coeff];
            for (int b = 0; b < sym_len; b++) {
                uint8_t v = row[b];
                if (v) out[b] ^= gf_exp[lc + gf_log[v]];
            }
        }
    }
}

/* Gaussian elimination over GF(2^8): solves M (K x K) * X (K x sym_len) = Y (K x sym_len) */
static int rlnc_decode(uint8_t *M, uint8_t *Y, int K, int sym_len) {
    for (int col = 0; col < K; col++) {
        int piv = -1;
        for (int r = col; r < K; r++) {
            if (M[r * K + col] != 0) { piv = r; break; }
        }
        if (piv < 0) return -1; /* rank deficient */
        if (piv != col) {
            for (int c = 0; c < K; c++) {
                uint8_t tmp = M[col * K + c];
                M[col * K + c] = M[piv * K + c];
                M[piv * K + c] = tmp;
            }
            for (int b = 0; b < sym_len; b++) {
                uint8_t tmp = Y[col * sym_len + b];
                Y[col * sym_len + b] = Y[piv * sym_len + b];
                Y[piv * sym_len + b] = tmp;
            }
        }
        uint8_t inv = gf_inv(M[col * K + col]);
        if (inv != 1) {
            for (int c = col; c < K; c++) M[col * K + c] = gf_mul(M[col * K + c], inv);
            for (int b = 0; b < sym_len; b++) Y[col * sym_len + b] = gf_mul(Y[col * sym_len + b], inv);
        }
        for (int r = 0; r < K; r++) {
            if (r == col) continue;
            uint8_t factor = M[r * K + col];
            if (factor == 0) continue;
            for (int c = col; c < K; c++) {
                M[r * K + c] ^= gf_mul(factor, M[col * K + c]);
            }
            int lf = gf_log[factor];
            for (int b = 0; b < sym_len; b++) {
                uint8_t v = Y[col * sym_len + b];
                if (v) Y[r * sym_len + b] ^= gf_exp[lf + gf_log[v]];
            }
        }
    }
    return 0;
}

static double now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec * 1e-3;
}

static void bench_scheme(const char *alg_name, int sf, int sym_len, int iters) {
    OQS_KEM *kem = OQS_KEM_new(alg_name);
    if (!kem) {
        fprintf(stderr, "ERROR: OQS_KEM_new(%s) failed\n", alg_name);
        exit(1);
    }
    uint8_t *pk = malloc(kem->length_public_key);
    uint8_t *sk = malloc(kem->length_secret_key);
    uint8_t *ct = malloc(kem->length_ciphertext);
    uint8_t *ss_enc = malloc(kem->length_shared_secret);
    uint8_t *ss_dec = malloc(kem->length_shared_secret);

    int K = (int)((kem->length_ciphertext + sym_len - 1) / sym_len);
    uint8_t *padded = calloc(K, sym_len);
    uint8_t *M = malloc(K * K);
    uint8_t *Y = malloc(K * sym_len);
    uint8_t *g = malloc(K);
    uint8_t *sym = malloc(sym_len);
    uint8_t epoch_key[32] = {0x42};
    uint8_t mac_out[32];
    unsigned int mac_len = 0;

    double t_kg = 0, t_enc = 0, t_dec = 0, t_rlnc_enc = 0, t_rlnc_dec = 0, t_mac = 0;
    int bit_exact_ok = 0;

    for (int it = 0; it < iters; it++) {
        double t0 = now_us();
        OQS_KEM_keypair(kem, pk, sk);
        double t1 = now_us();
        OQS_KEM_encaps(kem, ct, ss_enc, pk);
        double t2 = now_us();

        /* Copy ct into K systematic blocks */
        memset(padded, 0, K * sym_len);
        memcpy(padded, ct, kem->length_ciphertext);

        /* Simulate 20% erasure: drop every 5th systematic symbol, replace with coded symbols */
        int rec = 0;
        uint16_t sid = 0;
        double te0 = now_us();
        while (rec < K) {
            gen_coding_vec(1, sid, K, g);
            rlnc_encode_sym(padded, K, sym_len, g, sym);
            /* Compute 4-byte HMAC-SHA256 anti-DCE tag */
            double tm0 = now_us();
            HMAC(EVP_sha256(), epoch_key, 32, sym, sym_len, mac_out, &mac_len);
            t_mac += (now_us() - tm0);
            /* Drop ~20% of packets (sid % 5 == 1) to force RLNC repair symbols */
            if (sid % 5 != 1) {
                memcpy(M + rec * K, g, K);
                memcpy(Y + rec * sym_len, sym, sym_len);
                rec++;
            }
            sid++;
        }
        double te1 = now_us();

        double td0 = now_us();
        int rc = rlnc_decode(M, Y, K, sym_len);
        double td1 = now_us();

        double t3 = now_us();
        OQS_KEM_decaps(kem, ss_dec, Y, sk);
        double t4 = now_us();

        if (rc == 0 && memcmp(ss_enc, ss_dec, kem->length_shared_secret) == 0 &&
            memcmp(ct, Y, kem->length_ciphertext) == 0) {
            bit_exact_ok++;
        }

        t_kg += (t1 - t0);
        t_enc += (t2 - t1);
        t_dec += (t4 - t3);
        t_rlnc_enc += (te1 - te0);
        t_rlnc_dec += (td1 - td0);
    }

    printf("%s,SF%d,%zu,%zu,%zu,%zu,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d/%d\n",
           alg_name, sf,
           kem->length_public_key, kem->length_secret_key,
           kem->length_ciphertext, kem->length_shared_secret,
           sym_len, K,
           t_kg / iters, t_enc / iters, t_dec / iters,
           t_rlnc_enc / iters, t_rlnc_dec / iters, t_mac / iters,
           bit_exact_ok, iters);

    free(pk); free(sk); free(ct); free(ss_enc); free(ss_dec);
    free(padded); free(M); free(Y); free(g); free(sym);
    OQS_KEM_free(kem);
}

int main(void) {
    gf_init();
    OQS_init();
    printf("scheme,sf,pk_bytes,sk_bytes,ct_bytes,ss_bytes,sym_len,K,keygen_us,encaps_us,decaps_us,rlnc_enc_us,rlnc_dec_us,hmac_total_us,bit_exact\n");
    bench_scheme(OQS_KEM_alg_ml_kem_512, 7, 215, 200);
    bench_scheme(OQS_KEM_alg_ml_kem_512, 12, 44, 200);
    bench_scheme(OQS_KEM_alg_ml_kem_1024, 7, 215, 200);
    bench_scheme(OQS_KEM_alg_ml_kem_1024, 12, 44, 200);
    OQS_destroy();
    return 0;
}
