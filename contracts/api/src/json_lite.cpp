// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_lite.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <locale>
#include <sstream>

namespace sonora::api::json_lite {

namespace {

struct Parser {
    const std::string& s;
    std::size_t i = 0;
    std::string& why;

    bool fail(const char* what) {
        why = std::string(what) + " at byte " + std::to_string(i);
        return false;
    }
    void skip_ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool literal(const char* word) {
        const std::size_t n = std::strlen(word);
        if (s.compare(i, n, word) != 0) return false;
        i += n;
        return true;
    }

    bool hex4(unsigned& cp) {
        if (i + 4 > s.size()) return fail("short \\u escape");
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= unsigned(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }

    static void put_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        } else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }

    bool string(std::string& out) {
        ++i;   // the opening quote
        out.clear();
        while (i < s.size()) {
            const unsigned char c = static_cast<unsigned char>(s[i++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("control byte in string");
            if (c != '\\') {
                out += char(c);
                continue;
            }
            if (i >= s.size()) break;
            const char e = s[i++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00) {
                        unsigned lo = 0;
                        if (!literal("\\u") || !hex4(lo) || lo < 0xDC00 || lo >= 0xE000)
                            return fail("lone surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp < 0xE000) {
                        return fail("lone surrogate");
                    }
                    put_utf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }

    bool number(double& out) {
        const std::size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i])))
            return fail("bad number");
        if (s[i] == '0') ++i;
        else while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i])))
                return fail("bad number");
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i])))
                return fail("bad number");
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        }
        // The C locale, whatever the process set: a "," decimal would split.
        std::istringstream in(s.substr(start, i - start));
        in.imbue(std::locale::classic());
        in >> out;
        if (in.fail() || !std::isfinite(out)) return fail("number out of range");
        return true;
    }

    bool value(Value& v, int depth) {
        if (depth < 0) return fail("nested too deep");
        skip_ws();
        if (i >= s.size()) return fail("unexpected end");
        const char c = s[i];
        if (c == '{') return object(v, depth);
        if (c == '[') return array(v, depth);
        if (c == '"') {
            v.type = Value::Type::String;
            return string(v.text);
        }
        if (literal("true")) { v.type = Value::Type::Bool; v.boolean = true; return true; }
        if (literal("false")) { v.type = Value::Type::Bool; v.boolean = false; return true; }
        if (literal("null")) { v.type = Value::Type::Null; return true; }
        v.type = Value::Type::Number;
        return number(v.number);
    }

    bool array(Value& v, int depth) {
        v.type = Value::Type::Array;
        ++i;
        skip_ws();
        if (i < s.size() && s[i] == ']') { ++i; return true; }
        for (;;) {
            v.items.emplace_back();
            if (!value(v.items.back(), depth - 1)) return false;
            skip_ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == ']') { ++i; return true; }
            return fail("expected , or ]");
        }
    }

    bool object(Value& v, int depth) {
        v.type = Value::Type::Object;
        ++i;
        skip_ws();
        if (i < s.size() && s[i] == '}') { ++i; return true; }
        for (;;) {
            skip_ws();
            if (i >= s.size() || s[i] != '"') return fail("expected key");
            std::string key;
            if (!string(key)) return false;
            for (const auto& m : v.members)
                if (m.first == key) return fail(("repeated key \"" + key + "\"").c_str());
            skip_ws();
            if (i >= s.size() || s[i] != ':') return fail("expected :");
            ++i;
            v.members.emplace_back(std::move(key), Value{});
            if (!value(v.members.back().second, depth - 1)) return false;
            skip_ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            return fail("expected , or }");
        }
    }
};

}  // namespace

bool parse(const std::string& text, Value& out, std::string& why, int max_depth) {
    out = Value{};
    Parser p{text, 0, why};
    if (!p.value(out, max_depth)) return false;
    p.skip_ws();
    if (p.i != text.size()) return p.fail("trailing bytes");
    return true;
}

void write_string(std::string& out, const std::string& s) {
    out += '"';
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        } else {
            out += ch;
        }
    }
    out += '"';
}

void write_number(std::string& out, double v) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(17);
    o << v;
    out += o.str();
}

}  // namespace sonora::api::json_lite
