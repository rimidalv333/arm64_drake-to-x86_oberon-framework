// SPDX-License-Identifier: Apache-2.0
// Switches from a text file beside the executable (docs/08-platform.md 8.2): one build answers "with and without", and a user can change a line without a computer science degree.
//
//   NAME=value            a line each; spaces around the name and the value do not count
//   # a remark            also behind a value:  NAME=1   # like this. A '#' inside a value needs no space before it:  COLOR=#ff0000
//   \r\n, a byte order mark, an empty file: all fine
//   the last line of a name wins. A line in the file wins over what is built in. A name nobody asked for is reported once: a typo is the most common "it does not work"
#pragma once
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

class Settings {
public:
    void parse(const std::string& text) {
        size_t at = text.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            line(text.substr(at, end - at));
            at = end + 1;
        }
    }
    const char* get(const std::string& name) {
        auto it = values.find(name);
        if (it == values.end()) return nullptr;
        it->second.asked = true;
        return it->second.value.c_str();
    }
    // on unless it says 0, off, no or false; `otherwise` where the file says nothing
    bool on(const std::string& name, bool otherwise) {
        const char* v = get(name);
        if (!v || !*v) return otherwise;
        const std::string s = v;
        return !(s == "0" || s == "off" || s == "OFF" || s == "no" || s == "false");
    }
    long number(const std::string& name, long otherwise, long low, long high) {   // (never trust a number from a file)
        const char* v = get(name);
        char* end = nullptr;
        const long n = v ? std::strtol(v, &end, 0) : 0;
        if (!v || end == v) return otherwise;
        return n < low ? low : n > high ? high : n;
    }
    // for the log's first line: what is set, and what nobody asked for (call it once everything has started)
    std::vector<std::string> unknown() const {
        std::vector<std::string> out;
        for (const auto& [n, v] : values) if (!v.asked) out.push_back(n);
        return out;
    }
private:
    struct Value { std::string value; bool asked = false; };
    std::unordered_map<std::string, Value> values;
    static std::string trimmed(const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }
    void line(const std::string& l) {
        const std::string t = trimmed(l);
        const size_t eq = t.find('=');
        if (t.empty() || t[0] == '#' || eq == std::string::npos || eq == 0) return;
        std::string v = t.substr(eq + 1);
        for (size_t k = 0; k < v.size(); k++)
            if (v[k] == '#' && (k == 0 ? v.size() > 1 && (v[1] == ' ' || v[1] == '\t') : v[k - 1] == ' ' || v[k - 1] == '\t')) { v.resize(k); break; }
        values[trimmed(t.substr(0, eq))] = {trimmed(v), false};
    }
};
