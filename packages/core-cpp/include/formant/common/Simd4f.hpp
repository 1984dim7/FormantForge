#pragma once

#include <cstdint>

#if defined(__ARM_NEON) || defined(__aarch64__)
    #include <arm_neon.h>
    #define FORMANT_SIMD_NEON 1
#elif defined(__wasm_simd128__)
    #include <wasm_simd128.h>
    #define FORMANT_SIMD_WASM 1
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    #include <emmintrin.h>
    #define FORMANT_SIMD_SSE2 1
#else
    #define FORMANT_SIMD_SCALAR 1
#endif

namespace ff::simd {

struct alignas(16) Float4 {
#if defined(FORMANT_SIMD_NEON)
    float32x4_t v;
    static Float4 load(const float* p) { return {vld1q_f32(p)}; }
    void store(float* p) const { vst1q_f32(p, v); }
    static Float4 splat(float x) { return {vdupq_n_f32(x)}; }
    static Float4 zero() { return {vdupq_n_f32(0.0f)}; }

    Float4 operator+(Float4 o) const { return {vaddq_f32(v, o.v)}; }
    Float4 operator-(Float4 o) const { return {vsubq_f32(v, o.v)}; }
    Float4 operator*(Float4 o) const { return {vmulq_f32(v, o.v)}; }

    static Float4 mulAdd(Float4 acc, Float4 a, Float4 b) {
        return {vfmaq_f32(acc.v, a.v, b.v)};
    }
    static Float4 negMulAdd(Float4 acc, Float4 a, Float4 b) {
        return {vfmsq_f32(acc.v, a.v, b.v)};
    }
    float hsum() const {
        return vaddvq_f32(v);
    }

#elif defined(FORMANT_SIMD_WASM)
    v128_t v;
    static Float4 load(const float* p) { return {wasm_v128_load(p)}; }
    void store(float* p) const { wasm_v128_store(p, v); }
    static Float4 splat(float x) { return {wasm_f32x4_splat(x)}; }
    static Float4 zero() { return {wasm_f32x4_splat(0.0f)}; }

    Float4 operator+(Float4 o) const { return {wasm_f32x4_add(v, o.v)}; }
    Float4 operator-(Float4 o) const { return {wasm_f32x4_sub(v, o.v)}; }
    Float4 operator*(Float4 o) const { return {wasm_f32x4_mul(v, o.v)}; }

    static Float4 mulAdd(Float4 acc, Float4 a, Float4 b) {
        return {wasm_f32x4_add(acc.v, wasm_f32x4_mul(a.v, b.v))};
    }
    static Float4 negMulAdd(Float4 acc, Float4 a, Float4 b) {
        return {wasm_f32x4_sub(acc.v, wasm_f32x4_mul(a.v, b.v))};
    }
    float hsum() const {
        v128_t shuf = wasm_i32x4_shuffle(v, v, 2, 3, 0, 1);
        v128_t sums = wasm_f32x4_add(v, shuf);
        shuf = wasm_i32x4_shuffle(sums, sums, 1, 0, 3, 2);
        sums = wasm_f32x4_add(sums, shuf);
        return wasm_f32x4_extract_lane(sums, 0);
    }

#elif defined(FORMANT_SIMD_SSE2)
    __m128 v;
    static Float4 load(const float* p) { return {_mm_load_ps(p)}; }
    void store(float* p) const { _mm_store_ps(p, v); }
    static Float4 splat(float x) { return {_mm_set1_ps(x)}; }
    static Float4 zero() { return {_mm_setzero_ps()}; }

    Float4 operator+(Float4 o) const { return {_mm_add_ps(v, o.v)}; }
    Float4 operator-(Float4 o) const { return {_mm_sub_ps(v, o.v)}; }
    Float4 operator*(Float4 o) const { return {_mm_mul_ps(v, o.v)}; }

    static Float4 mulAdd(Float4 acc, Float4 a, Float4 b) {
        return {_mm_add_ps(acc.v, _mm_mul_ps(a.v, b.v))};
    }
    static Float4 negMulAdd(Float4 acc, Float4 a, Float4 b) {
        return {_mm_sub_ps(acc.v, _mm_mul_ps(a.v, b.v))};
    }
    float hsum() const {
        __m128 shuf = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1));
        __m128 sums = _mm_add_ps(v, shuf);
        shuf = _mm_movehl_ps(shuf, sums);
        sums = _mm_add_ss(sums, shuf);
        return _mm_cvtss_f32(sums);
    }

#else
    float f[4];
    static Float4 load(const float* p) { return {{p[0], p[1], p[2], p[3]}}; }
    void store(float* p) const { p[0] = f[0]; p[1] = f[1]; p[2] = f[2]; p[3] = f[3]; }
    static Float4 splat(float x) { return {{x, x, x, x}}; }
    static Float4 zero() { return {{0.0f, 0.0f, 0.0f, 0.0f}}; }

    Float4 operator+(Float4 o) const { return {{f[0] + o.f[0], f[1] + o.f[1], f[2] + o.f[2], f[3] + o.f[3]}}; }
    Float4 operator-(Float4 o) const { return {{f[0] - o.f[0], f[1] - o.f[1], f[2] - o.f[2], f[3] - o.f[3]}}; }
    Float4 operator*(Float4 o) const { return {{f[0] * o.f[0], f[1] * o.f[1], f[2] * o.f[2], f[3] * o.f[3]}}; }

    static Float4 mulAdd(Float4 acc, Float4 a, Float4 b) {
        return {{acc.f[0] + a.f[0] * b.f[0],
                 acc.f[1] + a.f[1] * b.f[1],
                 acc.f[2] + a.f[2] * b.f[2],
                 acc.f[3] + a.f[3] * b.f[3]}};
    }
    static Float4 negMulAdd(Float4 acc, Float4 a, Float4 b) {
        return {{acc.f[0] - a.f[0] * b.f[0],
                 acc.f[1] - a.f[1] * b.f[1],
                 acc.f[2] - a.f[2] * b.f[2],
                 acc.f[3] - a.f[3] * b.f[3]}};
    }
    float hsum() const { return f[0] + f[1] + f[2] + f[3]; }
#endif
};

inline const char* activeSimdBackend() {
#if defined(FORMANT_SIMD_NEON)
    return "ARM_NEON";
#elif defined(FORMANT_SIMD_WASM)
    return "WASM_SIMD128";
#elif defined(FORMANT_SIMD_SSE2)
    return "X86_SSE2";
#else
    return "SCALAR";
#endif
}

} // namespace ff::simd
