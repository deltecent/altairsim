#include "util/json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace altair {

size_t utf8Length(const std::string& s, size_t i, bool surrogates) {
    const unsigned char c   = (unsigned char)s[i];
    const size_t        len = (c > 0xF4) ? 0 : (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC2) ? 2 : 0;
    if (len == 0 || i + len > s.size()) return 0;
    for (size_t k = 1; k < len; ++k)
        if (((unsigned char)s[i + k] & 0xC0) != 0x80) return 0;
    // The bounds on the byte after the lead keep out the overlong forms, the surrogates and
    // anything above U+10FFFF.
    const unsigned char next = (unsigned char)s[i + 1];
    const unsigned char lo   = (c == 0xE0) ? 0xA0 : (c == 0xF0) ? 0x90 : 0x80;
    const unsigned char hi   = (c == 0xED && !surrogates) ? 0x9F : (c == 0xF4) ? 0x8F : 0xBF;
    return (next < lo || next > hi) ? 0 : len;
}

static void escapeByte(unsigned char c, std::string& o) {
    char b[8];
    std::snprintf(b, sizeof b, "\\u%04x", c);
    o += b;
}

static void escape(const std::string& s, std::string& o) {
    o += '"';
    const size_t n = s.size();
    for (size_t i = 0; i < n;) {
        const unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"':  o += "\\\""; ++i; continue;
        case '\\': o += "\\\\"; ++i; continue;
        case '\n': o += "\\n"; ++i; continue;
        case '\r': o += "\\r"; ++i; continue;
        case '\t': o += "\\t"; ++i; continue;
        }
        if (c < 0x20) { escapeByte(c, o); ++i; continue; }  // other control chars
        if (c < 0x80) { o += (char)c; ++i; continue; }      // plain ASCII

        // A high byte: JSON must be valid UTF-8, and the strings passing through here
        // are two kinds at once -- a host path that really is UTF-8, and 8-bit-clean
        // bytes off a serial line that are not text at all (a guest terminal can print
        // any byte). So pass a WELL-FORMED multibyte sequence through untouched, and
        // write every byte of anything else as \u00XX, which is never invalid JSON.
        const size_t len = utf8Length(s, i);
        if (len) { o.append(s, i, len); i += len; }
        else     { escapeByte(c, o); ++i; }
    }
    o += '"';
}

std::string Json::dump() const {
    std::string o;
    switch (t_) {
    case T::Null: o = "null"; break;
    case T::Bool: o = num_ != 0 ? "true" : "false"; break;
    case T::Num: {
        // A number that was parsed goes out as it came in (json.h).
        if (!str_.empty()) {
            o = str_;
            break;
        }
        // Whole and inside 64 bits (2^63): every digit. Anything else: 17 digits, which is
        // enough to read back the same double.
        char b[40];
        if (num_ == std::floor(num_) && std::fabs(num_) < 9223372036854775808.0)
            std::snprintf(b, sizeof b, "%lld", (long long)num_);
        else
            std::snprintf(b, sizeof b, "%.17g", num_);
        o = b;
        break;
    }
    case T::Str: escape(str_, o); break;
    case T::Arr: {
        o = "[";
        bool first = true;
        for (const auto& v : arr_) {
            if (!first) o += ",";
            first = false;
            o += v.dump();
        }
        o += "]";
        break;
    }
    case T::Obj: {
        o = "{";
        bool first = true;
        for (const auto& [k, v] : obj_) {
            if (!first) o += ",";
            first = false;
            escape(k, o);
            o += ":";
            o += v.dump();
        }
        o += "}";
        break;
    }
    }
    return o;
}

namespace {

struct P {
    const std::string& s;
    size_t i = 0;
    std::string err;

    void ws() {
        while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
    }
    bool lit(const char* t) {
        size_t n = std::strlen(t);
        if (s.compare(i, n, t) == 0) {
            i += n;
            return true;
        }
        return false;
    }
    bool value(Json& out);

    // The four digits of a \uXXXX escape, starting at `at`. The caller checks the length.
    int hex4(size_t at) const {
        return (int)std::strtol(s.substr(at, 4).c_str(), nullptr, 16);
    }

    bool string(std::string& out) {
        if (i >= s.size() || s[i] != '"') {
            err = "expected string";
            return false;
        }
        ++i;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                ++i;
                switch (s[i]) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    if (i + 4 >= s.size()) {
                        err = "bad \\u";
                        return false;
                    }
                    int cp = hex4(i + 1);
                    i += 4;
                    // A character above U+FFFF is two escapes, a high surrogate and then a
                    // low one. A surrogate with no partner decodes on its own, to 3 bytes.
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < s.size() &&
                        s[i + 1] == '\\' && s[i + 2] == 'u') {
                        const int low = hex4(i + 3);
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            i += 6;
                        }
                    }
                    if (cp < 0x80) out += (char)cp;
                    else if (cp < 0x800) {
                        out += (char)(0xC0 | (cp >> 6));
                        out += (char)(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out += (char)(0xE0 | (cp >> 12));
                        out += (char)(0x80 | ((cp >> 6) & 0x3F));
                        out += (char)(0x80 | (cp & 0x3F));
                    } else {
                        out += (char)(0xF0 | (cp >> 18));
                        out += (char)(0x80 | ((cp >> 12) & 0x3F));
                        out += (char)(0x80 | ((cp >> 6) & 0x3F));
                        out += (char)(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                default: out += s[i];
                }
                ++i;
            } else {
                out += s[i++];
            }
        }
        if (i >= s.size()) {
            err = "unterminated string";
            return false;
        }
        ++i;
        return true;
    }
};

// Is `t` a number as JSON writes one (RFC 8259)? strtod() reads more than that: a hex
// number, a leading '+' or 0, "nan" and "inf".
bool isJsonNumber(const std::string& t) {
    size_t i      = 0;
    auto   digits = [&] {
        const size_t from = i;
        while (i < t.size() && t[i] >= '0' && t[i] <= '9') ++i;
        return i > from;
    };
    if (i < t.size() && t[i] == '-') ++i;
    if (i < t.size() && t[i] == '0') ++i;
    else if (!digits()) return false;
    if (i < t.size() && t[i] == '.') {
        ++i;
        if (!digits()) return false;
    }
    if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
        ++i;
        if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
        if (!digits()) return false;
    }
    return i == t.size();
}

bool P::value(Json& out) {
    ws();
    if (i >= s.size()) {
        err = "unexpected end";
        return false;
    }
    char c = s[i];

    if (c == '{') {
        ++i;
        out = Json::obj();
        ws();
        if (i < s.size() && s[i] == '}') {
            ++i;
            return true;
        }
        for (;;) {
            ws();
            std::string k;
            if (!string(k)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') {
                err = "expected ':'";
                return false;
            }
            ++i;
            Json v;
            if (!value(v)) return false;
            out[k] = v;
            ws();
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            err = "expected ',' or '}'";
            return false;
        }
    }
    if (c == '[') {
        ++i;
        out = Json::arr();
        ws();
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        for (;;) {
            Json v;
            if (!value(v)) return false;
            out.push(v);
            ws();
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            err = "expected ',' or ']'";
            return false;
        }
    }
    if (c == '"') {
        std::string v;
        if (!string(v)) return false;
        out = Json(v);
        return true;
    }
    if (lit("true")) {
        out = Json(true);
        return true;
    }
    if (lit("false")) {
        out = Json(false);
        return true;
    }
    if (lit("null")) {
        out = Json();
        return true;
    }
    {
        char* end = nullptr;
        double d = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) {
            err = "bad value";
            return false;
        }
        const size_t from = i;
        i = (size_t)(end - s.c_str());
        std::string text = s.substr(from, i - from);
        if (isJsonNumber(text)) {
            out = Json::number(d, std::move(text));
            return true;
        }
        // Lenient about the rest (0x10, +5), except a value that JSON cannot write back.
        if (!std::isfinite(d)) {
            err = "bad value";
            return false;
        }
        out = Json(d);
        return true;
    }
}

} // namespace

bool Json::parse(const std::string& text, Json& out, std::string& err) {
    P p{text, 0, {}};
    if (!p.value(out)) {
        err = p.err;
        return false;
    }
    return true;
}

} // namespace altair
