"""Exact IEEE-754 binary32 emulator (RNE) using Fraction arithmetic.
Same methodology validated against the C fmaf in the cross-product session."""
import math, struct
from fractions import Fraction

ONE = Fraction(1)

def rne32(x: Fraction) -> int:
    """Round exact Fraction x to nearest binary32, ties-to-even. Returns bits."""
    if x == 0:
        return 0
    sign = 0
    if x < 0:
        sign = 1
        x = -x
    # floor(log2(x))
    e = x.numerator.bit_length() - x.denominator.bit_length()
    T = Fraction(2)
    while T ** e > x:
        e -= 1
    while T ** (e + 1) <= x:
        e += 1
    if e < -126:  # subnormal result
        M = x * Fraction(1 << 149)  # candidate integer mantissa in 2^-149 ulps
        fl = int(M)
        frac = M - fl
        if frac > Fraction(1, 2) or (frac == Fraction(1, 2) and fl & 1):
            fl += 1
        bits = ((sign << 31) | fl)
    else:
        m = x / T ** e - 1  # in [0,1)
        M = m * (1 << 23)
        fl = int(M)
        frac = M - fl
        if frac > Fraction(1, 2) or (frac == Fraction(1, 2) and fl & 1):
            fl += 1
        if fl >= (1 << 23):
            fl >>= 1
            e += 1
        bits = (sign << 31) | ((e + 127) << 23) | fl
    return bits

def unbits(u: int) -> Fraction:
    sign = (u >> 31) & 1
    exp = (u >> 23) & 0xff
    man = u & 0x7fffff
    if exp == 0:
        v = Fraction(man) * Fraction(2) ** -149
    elif exp == 0xff:
        raise ValueError("inf/nan not supported")
    else:
        v = (1 + Fraction(man, 1 << 23)) * Fraction(2) ** (exp - 127)
    return -v if sign else v

def fadd32(a, b): return rne32(unbits(a) + unbits(b))
def fsub32(a, b): return rne32(unbits(a) - unbits(b))
def fmul32(a, b): return rne32(unbits(a) * unbits(b))
def fdiv32(a, b): return rne32(unbits(a) / unbits(b))
def fneg32(a): return a ^ 0x80000000
def fma32(a, b, c): return rne32(unbits(a) * unbits(b) + unbits(c))
def fabs32(a): return a & 0x7fffffff

def _inc(u, up):
    m = (u >> 23) & 0xff
    if m == 0:  # subnormal: just step the raw mantissa
        return u + (1 if up else -1)
    if m == 255:
        raise ValueError("inf/nan")
    return u + (1 if up else -1)

def fsqrt32(a: int) -> int:
    x = unbits(a)
    if x == 0:
        return a
    from decimal import Decimal, getcontext
    getcontext().prec = 120
    approx = float((Decimal(x.numerator) / Decimal(x.denominator)).sqrt())
    c0 = rne32(Fraction(approx))  # float64 value -> exact Fraction -> f32
    # true result is c0 or within a couple of ulps; find bracketing pair
    lo, hi = c0, c0
    while unbits(_inc(lo, up=False)) ** 2 >= x:
        lo = _inc(lo, up=False)
    hi = _inc(lo, up=True)
    while hi ** 0 if False else False:
        pass
    # exact decision
    d_lo = x - unbits(lo) ** 2   # >= 0
    d_hi = unbits(hi) ** 2 - x   # >= 0
    if d_lo == 0:
        return lo
    if d_hi == 0:
        return hi
    if d_lo < d_hi:
        return lo
    if d_hi < d_lo:
        return hi
    # tie -> even mantissa
    return lo if (lo & 1) == 0 else hi

def f32(s):  # C-style float literal from python float (double) -> bits
    return rne32(Fraction(s))

def bits(x):  # convenience: python float -> f32 bits
    return rne32(Fraction(x))

# ── the three port sequences ─────────────────────────────────────────────
def dot_arm(x, y, z):
    # acc = x*x (vmul); acc = vmla(z,z,acc); acc = vmla(y,y,acc)
    t = fmul32(x, x)
    t = fma32(z, z, t)
    t = fma32(y, y, t)
    return t

def dot_xy(z, y, x):
    # old order: acc = x*x; acc = vmla(y,y,acc); acc = vmla(z,z,acc)
    t = fmul32(x, x)
    t = fma32(y, y, t)
    t = fma32(z, z, t)
    return t

def dot_naive(x, y, z):
    # double rounding: R(R(R(x*x)+R(z*z))+R(y*y))  (old port: x,z,y left-to-right)
    t = fmul32(x, x)
    t = fadd32(t, fmul32(z, z))
    t = fadd32(t, fmul32(y, y))
    return t

def normalize_arm(x, y, z):
    # len = sqrt(vm x², vmla z², vmla y²); inv = 1/len; dst = inv * a (vmul)
    t = fmul32(x, x)
    t = fma32(z, z, t)
    t = fma32(y, y, t)
    ln = fsqrt32(t)
    inv = fdiv32(0x3f800000, ln)
    return fmul32(inv, x), fmul32(inv, y), fmul32(inv, z)

def normalize_naive(x, y, z):
    # old port: len = sqrt(x*x + z*z + y*y) all double-rounded; inv = 1/len
    t = fmul32(x, x)
    t = fadd32(t, fmul32(z, z))
    t = fadd32(t, fmul32(y, y))
    ln = fsqrt32(t)
    inv = fdiv32(0x3f800000, ln)
    return fmul32(inv, x), fmul32(inv, y), fmul32(inv, z)

def gauss_jordan(m):
    """m: 4x4 list of f32 bits, row-major. ARM sequence (fused elimination)."""
    tmp = [row[:] for row in m]
    dst = [[0x3f800000 if r == c else 0x00000000 for c in range(4)] for r in range(4)]
    for k in range(4):
        pivot = k
        maxabs = 0x00000000
        for row in range(k, 4):
            ab = fabs32(tmp[row][k])
            if unbits(ab) > unbits(maxabs):
                pivot = row
            maxabs = ab if unbits(ab) > unbits(maxabs) else maxabs
        if maxabs == 0x00000000:
            return None
        if pivot != k:
            for c in range(4):
                tmp[k][c], tmp[pivot][c] = tmp[pivot][c], tmp[k][c]
                dst[k][c], dst[pivot][c] = dst[pivot][c], dst[k][c]
        invp = fdiv32(0x3f800000, tmp[k][k])
        for c in range(4):
            tmp[k][c] = fmul32(tmp[k][c], invp)
            dst[k][c] = fmul32(dst[k][c], invp)
        for r in range(4):
            if r == k:
                continue
            factor = tmp[r][k]
            for c in range(4):
                tmp[r][c] = fma32(fneg32(factor), tmp[k][c], tmp[r][c])
                dst[r][c] = fma32(fneg32(factor), dst[k][c], dst[r][c])
    return dst

def gauss_jordan_naive(m):
    """Same but elimination uses double rounding: v -= factor*w (old port)."""
    tmp = [row[:] for row in m]
    dst = [[0x3f800000 if r == c else 0x00000000 for c in range(4)] for r in range(4)]
    for k in range(4):
        pivot = k
        maxabs = 0x00000000
        for row in range(k, 4):
            ab = fabs32(tmp[row][k])
            if unbits(ab) > unbits(maxabs):
                pivot = row
            maxabs = ab if unbits(ab) > unbits(maxabs) else maxabs
        if maxabs == 0x00000000:
            return None
        if pivot != k:
            for c in range(4):
                tmp[k][c], tmp[pivot][c] = tmp[pivot][c], tmp[k][c]
                dst[k][c], dst[pivot][c] = dst[pivot][c], dst[k][c]
        invp = fdiv32(0x3f800000, tmp[k][k])
        for c in range(4):
            tmp[k][c] = fmul32(tmp[k][c], invp)
            dst[k][c] = fmul32(dst[k][c], invp)
        for r in range(4):
            if r == k:
                continue
            factor = tmp[r][k]
            for c in range(4):
                tmp[r][c] = fsub32(tmp[r][c], fmul32(factor, tmp[k][c]))
                dst[r][c] = fsub32(dst[r][c], fmul32(factor, dst[k][c]))
    return dst
