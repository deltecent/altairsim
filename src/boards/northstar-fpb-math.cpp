// The North Star FPB-A arithmetic. See northstar-fpb-math.h, and §7 of
// reference/NorthStar FPB-A Manual.md for the steps each routine follows.
#include "boards/northstar-fpb-math.h"

namespace altair {

namespace {

uint64_t pow10(int n) {
    uint64_t p = 1;
    while (n-- > 0) p *= 10;
    return p;
}

// One value, unpacked. exp is the EXP field (excess 64), frac is the P digits as an
// integer, most significant digit highest.
struct Num {
    bool     neg  = false;
    int      exp  = 0;
    uint64_t frac = 0;
};

bool isZero(const FpbValue& v) { return (v[0] & 0x7F) == 0; }

Num unpack(const FpbValue& v, int P) {
    Num n;
    n.neg = (v[0] & 0x80) != 0;
    n.exp = v[0] & 0x7F;
    for (int k = P / 2; k >= 1; --k)  // the most significant pair is the last byte
        n.frac = n.frac * 100 + (uint64_t)((v[k] >> 4) * 10 + (v[k] & 0x0F));
    return n;
}

FpbValue pack(const Num& n, int P) {
    FpbValue v{};
    v[0] = (uint8_t)((n.neg ? 0x80 : 0) | (n.exp & 0x7F));
    uint64_t f = n.frac;
    for (int k = 1; k <= P / 2; ++k) {  // the least significant pair goes first
        unsigned two = (unsigned)(f % 100);
        f /= 100;
        v[k] = (uint8_t)(((two / 10) << 4) | (two % 10));
    }
    return v;
}

FpbResult zero(uint8_t flags = 0) {
    FpbResult r;
    r.flags = flags;
    return r;
}

FpbResult value(const Num& n, int P) {
    if (n.exp == 0) return zero();  // zero is 00, whatever the sign was
    FpbResult r;
    r.value = pack(n, P);
    return r;
}

// Round half up on the one rounding digit, then the range test that every routine ends
// with: an exponent out of range returns ZERO with OF or UF set.
FpbResult finish(bool neg, int exp, uint64_t frac, unsigned round, int P) {
    if (round >= 5 && ++frac == pow10(P)) {  // 0.99..9 + 1 carries out: shift right
        frac = pow10(P - 1);
        ++exp;
    }
    if (exp > 0x7F) return zero(kFpbOverflow);
    if (exp < 0x01) return zero(kFpbUnderflow);
    Num n;
    n.neg = neg;
    n.exp = exp;
    n.frac = frac;
    return value(n, P);
}

// Add (§7). Subtract is this with the right argument's sign complemented.
FpbResult add(const Num& L, const Num& R, int P) {
    if (L.exp == 0) return value(R, P);
    if (R.exp == 0) return value(L, P);

    int d = L.exp - R.exp;
    if (d > P) return value(L, P);   // the smaller one would shift out entirely
    if (-d > P) return value(R, P);

    // The fractions with their extra low digit. The smaller one shifts right by the
    // exponent difference, and the digits that pass the extra digit are lost.
    uint64_t a = L.frac * 10, b = R.frac * 10;
    int exp;
    if (d >= 0) { b /= pow10(d);  exp = L.exp; }
    else        { a /= pow10(-d); exp = R.exp; }

    uint64_t s;
    bool neg;
    if (L.neg == R.neg) {
        s = a + b;
        neg = L.neg;
        if (s >= pow10(P + 1)) {  // the overflow digit is set: shift right one digit
            s /= 10;
            ++exp;
        }
    } else {
        // Left minus right. If the right was larger, the result is complemented, and
        // it takes the right argument's sign.
        if (a >= b) { s = a - b; neg = L.neg; }
        else        { s = b - a; neg = R.neg; }
        if (s == 0) return zero();
        while (s < pow10(P)) {  // shift left once for each leading zero digit
            s *= 10;
            --exp;
        }
    }
    return finish(neg, exp, s / 10, (unsigned)(s % 10), P);
}

// Multiply (§7). Right = multiplicand, left = multiplier. The register holds P + 2
// digits: the overflow digit, the P digits and the rounding digit. For each multiplier
// digit, least significant first, the register shifts right one digit and the
// multiplicand is added that digit's number of times. The last digit's add is not
// shifted out, so the overflow digit is the product's first digit when the product is
// 0.1 or more (northstar-fpb-math.h says why this is the reading).
FpbResult mul(const Num& L, const Num& R, int P) {
    if (L.exp == 0 || R.exp == 0) return zero();

    const uint64_t m = R.frac * 10;  // the multiplicand, placed below the overflow digit
    uint64_t acc = 0, q = L.frac;
    for (int k = 0; k < P; ++k) {
        unsigned digit = (unsigned)(q % 10);
        q /= 10;
        acc /= 10;
        acc += digit * m;
    }

    int exp = L.exp + R.exp - 64;  // the sum of the two exponents
    if (acc < pow10(P + 1)) {      // the overflow digit is zero: shift left one digit
        acc *= 10;
        --exp;
    }
    return finish(L.neg != R.neg, exp, acc / 100, (unsigned)((acc / 10) % 10), P);
}

// Divide (§7). Left / right. Each result digit is the count of times the divisor goes
// into the dividend; then the dividend shifts left. The first digit is the units digit,
// so P + 2 digits give P digits and the rounding digit even when it is zero.
FpbResult div(const Num& L, const Num& R, int P) {
    if (R.exp == 0) return zero(kFpbDivZero);
    if (L.exp == 0) return zero();

    uint64_t rem = L.frac, q = rem / R.frac;
    rem %= R.frac;
    for (int k = 0; k < P + 1; ++k) {
        rem *= 10;
        q = q * 10 + rem / R.frac;
        rem %= R.frac;
    }

    // A units digit means the quotient is 0.q0q1... x 10^(EXPL - EXPR + 1).
    int exp = L.exp - R.exp + 64 + 1;
    if (q < pow10(P + 1)) {  // the first result digit is zero: shift left one digit
        q *= 10;
        --exp;
    }
    return finish(L.neg != R.neg, exp, q / 100, (unsigned)((q / 10) % 10), P);
}

} // namespace

int fpbDigits(uint8_t command) { return (command >> 4) & 0x0E; }

int fpbBytes(uint8_t command) { return 1 + fpbDigits(command) / 2; }

FpbResult fpbOperate(uint8_t command, const FpbValue& left, const FpbValue& right) {
    const int P = fpbDigits(command);
    if (P == 0) return zero();  // no fraction digits: not a defined precision

    Num L = unpack(left, P), R = unpack(right, P);
    if (isZero(left))  L.exp = 0;
    if (isZero(right)) R.exp = 0;

    switch (command & 0x0F) {
    case kFpbAdd: return add(L, R, P);
    case kFpbSub: R.neg = !R.neg; return add(L, R, P);
    case kFpbMul: return mul(L, R, P);
    case kFpbDiv: return div(L, R, P);
    default:      return zero();  // OPER 0 and 5-F are not defined
    }
}

} // namespace altair
