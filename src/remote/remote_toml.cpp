#include "remote_toml.hpp"

#include <cctype>
#include <cstdlib>
#include <vector>

namespace ngb::remote {
namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool split_key(const std::string& dotted, std::string* section, std::string* key) {
    const std::size_t dot = dotted.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 == dotted.size()) return false;
    *section = dotted.substr(0, dot);
    *key = dotted.substr(dot + 1);
    for (char c : dotted)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-')) return false;
    return true;
}

std::vector<std::string> lines_of(const std::string& t) {
    std::vector<std::string> v;
    std::size_t at = 0;
    while (at < t.size()) {
        const std::size_t nl = t.find('\n', at);
        v.push_back(t.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    return v;
}

// "[section]" -> "section" (empty when the line is not a header).
std::string header_of(const std::string& line) {
    const std::string t = trim(line);
    if (t.size() < 3 || t.front() != '[' || t.back() != ']' || t[1] == '[') return std::string();
    return trim(t.substr(1, t.size() - 2));
}

// "key = value # c" -> key; false when the line is not an assignment.
bool assignment_key(const std::string& line, std::string* key, std::string* value) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == '#' || t[0] == '[') return false;
    const std::size_t eq = t.find('=');
    if (eq == std::string::npos) return false;
    *key = trim(t.substr(0, eq));
    std::string v = trim(t.substr(eq + 1));
    if (!v.empty() && v[0] == '"') {   // a basic string: up to its closing quote (escapes skipped), comment dropped
        std::size_t i = 1;
        while (i < v.size() && v[i] != '"') i += (v[i] == '\\' ? 2 : 1);
        if (i < v.size()) v = v.substr(0, i + 1);
    } else {
        const std::size_t hash = v.find('#');
        if (hash != std::string::npos) v = trim(v.substr(0, hash));
    }
    *value = v;
    return true;
}

}  // namespace

bool toml_get(const std::string& text, const std::string& dotted, std::string* value) {
    std::string sec, key;
    if (!split_key(dotted, &sec, &key)) return false;
    std::string cur;
    for (const std::string& l : lines_of(text)) {
        const std::string h = header_of(l);
        if (!h.empty()) {
            cur = h;
            continue;
        }
        std::string k, v;
        if (cur == sec && assignment_key(l, &k, &v) && k == key) {
            *value = v;
            return true;
        }
    }
    return false;
}

bool toml_set(const std::string& text, const std::string& dotted, const std::string& value, std::string* out) {
    std::string sec, key;
    if (!split_key(dotted, &sec, &key) || value.find('\n') != std::string::npos) return false;
    std::vector<std::string> ls = lines_of(text);
    std::string cur;
    int sec_end = -1;   // the line after the section's last line
    for (int i = 0; i < static_cast<int>(ls.size()); ++i) {
        const std::string h = header_of(ls[i]);
        if (!h.empty()) {
            cur = h;
            if (cur == sec) sec_end = i + 1;
            continue;
        }
        std::string k, v;
        if (cur == sec) {
            if (assignment_key(ls[i], &k, &v) && k == key) {
                ls[i] = key + " = " + value;
                sec_end = -2;
                break;
            }
            if (!trim(ls[i]).empty()) sec_end = i + 1;
        }
    }
    if (sec_end == -1) {
        if (!ls.empty() && !trim(ls.back()).empty()) ls.push_back("");
        ls.push_back("[" + sec + "]");
        ls.push_back(key + " = " + value);
    } else if (sec_end >= 0) {
        ls.insert(ls.begin() + sec_end, key + " = " + value);
    }
    while (!ls.empty() && trim(ls.back()).empty()) ls.pop_back();
    out->clear();
    for (const std::string& l : ls) *out += l + "\n";
    return true;
}

std::string toml_value_literal(const std::string& v) {
    if (v.empty()) return "\"\"";
    if (v == "true" || v == "false" || (v.front() == '"' && v.back() == '"' && v.size() >= 2)) return v;
    char* end = nullptr;
    std::strtod(v.c_str(), &end);
    if (end && *end == '\0') return v;
    std::string q = "\"";
    for (char c : v) {
        if (c == '"' || c == '\\') q += '\\';
        q += c;
    }
    return q + "\"";
}

}  // namespace ngb::remote
