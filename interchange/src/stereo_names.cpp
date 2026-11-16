// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/interchange/stereo_names.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <sstream>
#include <vector>

namespace sonora::interchange {
namespace {

enum class Side { None, Left, Right, Conflict };

Side side_of(char c) {
    const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return u == 'L' ? Side::Left : u == 'R' ? Side::Right : Side::None;
}

Side merge(Side a, Side b) {
    if (a == Side::None) return b;
    if (b == Side::None || a == b) return a;
    return Side::Conflict;
}

struct Marked {
    std::string stem;  // the name with its marker(s) taken off
    Side side = Side::None;
};

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

// A standalone "L" or "R" word, or a word that ends in a capital L or R
// ("XL", "distL").
Side word_marker(const std::string& w, std::string& rest) {
    rest = w;
    if (w.size() == 1) {
        const Side s = side_of(w[0]);
        if (s != Side::None) rest.clear();
        return s;
    }
    const char last = w.back();
    if (std::isupper(static_cast<unsigned char>(last)) && side_of(last) != Side::None &&
        std::isalpha(static_cast<unsigned char>(w[w.size() - 2]))) {
        rest = w.substr(0, w.size() - 1);
        return side_of(last);
    }
    return Side::None;
}

Marked mark(std::string name) {
    Marked m;
    if (name.size() > 2 && name[name.size() - 2] == '.') {
        m.side = side_of(name.back());
        if (m.side != Side::None) name.resize(name.size() - 2);
    }
    // Only the last word can carry an attached marker; a standalone one may
    // sit anywhere ("Guit L 2").
    std::vector<std::string> ws = words(name);
    std::string out;
    for (std::size_t i = 0; i < ws.size(); ++i) {
        std::string rest = ws[i];
        const bool standalone = ws[i].size() == 1;
        if (standalone || i + 1 == ws.size()) {
            const Side s = word_marker(ws[i], rest);
            m.side = merge(m.side, s);
        }
        if (rest.empty()) continue;
        if (!out.empty()) out += ' ';
        out += rest;
    }
    m.stem = out;
    return m;
}

std::string key_of(const std::string& s) {
    std::string k;
    for (unsigned char c : s)
        if (std::isalnum(c)) k += static_cast<char>(std::tolower(c));
    return k;
}

// Equal, or one character inserted, dropped or changed.
bool within_one(const std::string& a, const std::string& b) {
    if (a == b) return true;
    const std::size_t n = std::min(a.size(), b.size());
    if (a.size() > b.size() + 1 || b.size() > a.size() + 1) return false;
    std::size_t i = 0;
    while (i < n && a[i] == b[i]) ++i;
    if (a.size() == b.size()) return a.compare(i + 1, std::string::npos, b, i + 1, std::string::npos) == 0;
    const std::string& longer = a.size() > b.size() ? a : b;
    const std::string& shorter = a.size() > b.size() ? b : a;
    return longer.compare(i + 1, std::string::npos, shorter, i, std::string::npos) == 0;
}

}  // namespace

bool stereo_names_pair(const std::string& left, const std::string& right, std::string& stem) {
    if (left.empty()) return false;
    if (left == right) {
        stem = left;
        return true;
    }
    const Marked l = mark(left), r = mark(right);
    if (l.side != Side::Left || r.side != Side::Right) return false;
    const std::string lk = key_of(l.stem), rk = key_of(r.stem);
    // One character of slack only on stems long enough that it is a typo and
    // not a different name ("X" and "Y").
    if (lk.empty() || (lk != rk && (std::min(lk.size(), rk.size()) < 6 || !within_one(lk, rk)))) {
        return false;
    }
    stem = l.stem.size() >= r.stem.size() ? l.stem : r.stem;
    return true;
}

}  // namespace sonora::interchange
