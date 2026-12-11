#ifndef VERUS_RPC_COMMON_HPP
#define VERUS_RPC_COMMON_HPP

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace verusgui {

struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object };

    Type type = Null;
    bool bool_val = false;
    double num_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::vector<std::pair<std::string, JsonValue>> obj_val;

    bool is_null() const { return type == Null; }
    bool is_bool() const { return type == Bool; }
    bool is_number() const { return type == Number; }
    bool is_string() const { return type == String; }
    bool is_array() const { return type == Array; }
    bool is_object() const { return type == Object; }

    static JsonValue make_null() { return JsonValue{}; }
    static JsonValue make_bool(bool b) {
        JsonValue v; v.type = Bool; v.bool_val = b; return v;
    }
    static JsonValue make_number(double n) {
        JsonValue v; v.type = Number; v.num_val = n; return v;
    }
    static JsonValue make_string(std::string s) {
        JsonValue v; v.type = String; v.str_val = std::move(s); return v;
    }
    static JsonValue make_array(std::vector<JsonValue> a = {}) {
        JsonValue v; v.type = Array; v.arr_val = std::move(a); return v;
    }
    static JsonValue make_object(std::vector<std::pair<std::string, JsonValue>> o = {}) {
        JsonValue v; v.type = Object; v.obj_val = std::move(o); return v;
    }

    const JsonValue* find(const std::string& key) const {
        if (type != Object) return nullptr;
        for (const auto& kv : obj_val) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    std::string get_string(const std::string& key, const std::string& def = "") const {
        const JsonValue* v = find(key);
        if (!v) return def;
        if (v->type == String) return v->str_val;
        if (v->type == Number) {
            std::ostringstream oss;
            oss << v->num_val;
            return oss.str();
        }
        if (v->type == Bool) return v->bool_val ? "true" : "false";
        return def;
    }

    double get_double(const std::string& key, double def = 0.0) const {
        const JsonValue* v = find(key);
        if (!v) return def;
        if (v->type == Number) return v->num_val;
        if (v->type == String) {
            try { return std::stod(v->str_val); } catch (...) { return def; }
        }
        return def;
    }

    int64_t get_int64(const std::string& key, int64_t def = 0) const {
        const JsonValue* v = find(key);
        if (!v) return def;
        if (v->type == Number) return static_cast<int64_t>(v->num_val);
        if (v->type == String) {
            try { return std::stoll(v->str_val); } catch (...) { return def; }
        }
        return def;
    }

    bool get_bool(const std::string& key, bool def = false) const {
        const JsonValue* v = find(key);
        if (!v) return def;
        if (v->type == Bool) return v->bool_val;
        if (v->type == Number) return v->num_val != 0.0;
        return def;
    }
};

inline std::string json_escape(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
    return out;
}

inline std::string json_dump(const JsonValue& v, int indent = -1, int level = 0) {
    switch (v.type) {
        case JsonValue::Null: return "null";
        case JsonValue::Bool: return v.bool_val ? "true" : "false";
        case JsonValue::Number: {
            if (!std::isfinite(v.num_val)) return "null";
            std::ostringstream oss;
            double intpart;
            if (std::modf(v.num_val, &intpart) == 0.0 && std::fabs(v.num_val) < 9e15) {
                oss << static_cast<long long>(intpart);
            } else {
                oss << std::setprecision(10) << v.num_val;
            }
            return oss.str();
        }
        case JsonValue::String: return json_escape(v.str_val);
        case JsonValue::Array: {
            if (v.arr_val.empty()) return "[]";
            std::string out = "[";
            if (indent >= 0) out += "\n";
            for (size_t i = 0; i < v.arr_val.size(); ++i) {
                if (indent >= 0) out.append((level + 1) * indent, ' ');
                out += json_dump(v.arr_val[i], indent, level + 1);
                if (i + 1 < v.arr_val.size()) out += ",";
                if (indent >= 0) out += "\n";
            }
            if (indent >= 0) out.append(level * indent, ' ');
            out += "]";
            return out;
        }
        case JsonValue::Object: {
            if (v.obj_val.empty()) return "{}";
            std::string out = "{";
            if (indent >= 0) out += "\n";
            for (size_t i = 0; i < v.obj_val.size(); ++i) {
                if (indent >= 0) out.append((level + 1) * indent, ' ');
                out += json_escape(v.obj_val[i].first);
                out += (indent >= 0) ? ": " : ":";
                out += json_dump(v.obj_val[i].second, indent, level + 1);
                if (i + 1 < v.obj_val.size()) out += ",";
                if (indent >= 0) out += "\n";
            }
            if (indent >= 0) out.append(level * indent, ' ');
            out += "}";
            return out;
        }
    }
    return "null";
}

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src), pos_(0) {}

    bool parse(JsonValue& out, std::string& err) {
        skip_ws();
        if (!parse_value(out, err)) return false;
        skip_ws();
        if (pos_ != src_.size()) {
            err = "Caratteri extra dopo il JSON";
            return false;
        }
        return true;
    }

private:
    const std::string& src_;
    size_t pos_;

    void skip_ws() {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\r' || src_[pos_] == '\n')) {
            ++pos_;
        }
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out += static_cast<char>(cp);
        } else if (cp <= 0x7FF) {
            out += static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
            out += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parse_hex4(uint32_t& val) {
        if (pos_ + 4 > src_.size()) return false;
        val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parse_string(std::string& out, std::string& err) {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            err = "Atteso '\"'";
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) { err = "Escape troncato"; return false; }
                char e = src_[pos_++];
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
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) { err = "Sequenza \\u non valida"; return false; }
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() &&
                            src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t lo = 0;
                            if (!parse_hex4(lo)) { err = "Surrogate \\u non valido"; return false; }
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: err = "Carattere di escape non valido"; return false;
                }
            } else {
                out += c;
            }
        }
        err = "Stringa non terminata";
        return false;
    }

    bool parse_number(JsonValue& out, std::string& err) {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err = "Numero non valido";
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "Decimale non valido";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "Esponente non valido";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        std::string sub = src_.substr(start, pos_ - start);
        char* endptr = nullptr;
        double d = std::strtod(sub.c_str(), &endptr);
        out = JsonValue::make_number(d);
        return true;
    }

    bool parse_value(JsonValue& out, std::string& err) {
        skip_ws();
        if (pos_ >= src_.size()) { err = "Fine input inattesa"; return false; }
        char c = src_[pos_];
        if (c == '"') {
            std::string s;
            if (!parse_string(s, err)) return false;
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (c == '{') {
            ++pos_;
            skip_ws();
            std::vector<std::pair<std::string, JsonValue>> items;
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                out = JsonValue::make_object(std::move(items));
                return true;
            }
            while (true) {
                skip_ws();
                std::string k;
                if (!parse_string(k, err)) return false;
                skip_ws();
                if (pos_ >= src_.size() || src_[pos_] != ':') { err = "Atteso ':'"; return false; }
                ++pos_;
                JsonValue v;
                if (!parse_value(v, err)) return false;
                items.emplace_back(std::move(k), std::move(v));
                skip_ws();
                if (pos_ < src_.size() && src_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < src_.size() && src_[pos_] == '}') { ++pos_; break; }
                err = "Atteso ',' o '}'";
                return false;
            }
            out = JsonValue::make_object(std::move(items));
            return true;
        }
        if (c == '[') {
            ++pos_;
            skip_ws();
            std::vector<JsonValue> items;
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out = JsonValue::make_array(std::move(items));
                return true;
            }
            while (true) {
                JsonValue v;
                if (!parse_value(v, err)) return false;
                items.push_back(std::move(v));
                skip_ws();
                if (pos_ < src_.size() && src_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < src_.size() && src_[pos_] == ']') { ++pos_; break; }
                err = "Atteso ',' o ']'";
                return false;
            }
            out = JsonValue::make_array(std::move(items));
            return true;
        }
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = JsonValue::make_bool(true);
            return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = JsonValue::make_bool(false);
            return true;
        }
        if (src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = JsonValue::make_null();
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_number(out, err);
        }
        err = std::string("Token JSON non valido: ") + c;
        return false;
    }
};

inline bool parse_json(const std::string& src, JsonValue& out, std::string& err) {
    JsonParser p(src);
    return p.parse(out, err);
}

inline std::string trim_copy(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

struct RpcConfig {
    std::string host = "127.0.0.1";
    uint16_t port = 27486;
    std::string user;
    std::string password;
    bool has_workqueue = false;
    bool has_threads = false;
};

inline RpcConfig parse_vrsc_conf(const std::string& content) {
    RpcConfig cfg;
    std::istringstream iss(content);
    std::string line;
    while (std::getline(iss, line)) {
        size_t hash_pos = line.find('#');
        if (hash_pos != std::string::npos) line = line.substr(0, hash_pos);
        line = trim_copy(line);
        if (line.empty()) continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim_copy(line.substr(0, eq));
        std::string val = trim_copy(line.substr(eq + 1));
        if (key == "rpcuser") cfg.user = val;
        else if (key == "rpcpassword") cfg.password = val;
        else if (key == "rpcconnect" && !val.empty()) cfg.host = val;
        else if (key == "rpcworkqueue" && !val.empty()) cfg.has_workqueue = true;
        else if (key == "rpcthreads" && !val.empty()) cfg.has_threads = true;
        else if (key == "rpcport") {
            long p = std::strtol(val.c_str(), nullptr, 10);
            if (p > 0 && p <= 65535) cfg.port = static_cast<uint16_t>(p);
        }
    }
    return cfg;
}

inline std::string base64_encode(const std::string& in) {
    static const char* kTable = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0;
    int valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kTable[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kTable[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

inline std::string format_vrsc(double amount) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(8) << amount;
    std::string s = oss.str();
    size_t dot = s.find('.');
    if (dot != std::string::npos) {
        while (s.size() > dot + 3 && s.back() == '0') s.pop_back();
    }
    return s;
}

inline std::string build_rpc_payload(const std::string& method, const std::vector<JsonValue>& params) {
    JsonValue req = JsonValue::make_object({
        {"jsonrpc", JsonValue::make_string("1.0")},
        {"id", JsonValue::make_string("verus-win-gui")},
        {"method", JsonValue::make_string(method)},
        {"params", JsonValue::make_array(params)}
    });
    return json_dump(req);
}

inline bool parse_cli_command(const std::string& input,
                              std::string& method_out,
                              std::vector<JsonValue>& params_out,
                              std::string& err) {
    params_out.clear();
    method_out.clear();
    std::vector<std::string> tokens;
    std::vector<bool> was_quoted;

    size_t i = 0;
    while (i < input.size()) {
        while (i < input.size() && std::isspace(static_cast<unsigned char>(input[i]))) ++i;
        if (i >= input.size()) break;

        if (input[i] == '"' || input[i] == '\'') {
            char quote = input[i++];
            std::string tok;
            bool closed = false;
            while (i < input.size()) {
                char c = input[i++];
                if (c == quote) { closed = true; break; }
                if (c == '\\' && i < input.size()) {
                    char next = input[i++];
                    switch (next) {
                        case 'n': tok += '\n'; break;
                        case 'r': tok += '\r'; break;
                        case 't': tok += '\t'; break;
                        default: tok += next; break;
                    }
                } else {
                    tok += c;
                }
            }
            if (!closed) {
                err = "Virgolette non chiuse nel comando.";
                return false;
            }
            tokens.push_back(std::move(tok));
            was_quoted.push_back(true);
        } else {
            std::string tok;
            int brace_depth = 0;
            int bracket_depth = 0;
            bool in_str = false;
            while (i < input.size()) {
                char c = input[i];
                if (in_str) {
                    tok += c;
                    if (c == '\\' && i + 1 < input.size()) {
                        tok += input[++i];
                    } else if (c == '"') {
                        in_str = false;
                    }
                    ++i;
                    continue;
                }
                if (c == '"') { in_str = true; tok += c; ++i; continue; }
                if (c == '{') ++brace_depth;
                else if (c == '}') --brace_depth;
                else if (c == '[') ++bracket_depth;
                else if (c == ']') --bracket_depth;
                else if (std::isspace(static_cast<unsigned char>(c)) && brace_depth <= 0 && bracket_depth <= 0) {
                    break;
                }
                tok += c;
                ++i;
            }
            tokens.push_back(std::move(tok));
            was_quoted.push_back(false);
        }
    }

    if (tokens.empty()) {
        err = "Inserisci un comando RPC (es: getblockchaininfo).";
        return false;
    }

    method_out = tokens[0];
    for (size_t idx = 1; idx < tokens.size(); ++idx) {
        const std::string& t = tokens[idx];
        if (was_quoted[idx]) {
            JsonValue parsed;
            std::string jerr;
            if (!t.empty() && (t[0] == '{' || t[0] == '[') && parse_json(t, parsed, jerr)) {
                params_out.push_back(std::move(parsed));
            } else {
                params_out.push_back(JsonValue::make_string(t));
            }
            continue;
        }
        if (t == "true") {
            params_out.push_back(JsonValue::make_bool(true));
        } else if (t == "false") {
            params_out.push_back(JsonValue::make_bool(false));
        } else if (t == "null") {
            params_out.push_back(JsonValue::make_null());
        } else if (!t.empty() && (t[0] == '{' || t[0] == '[')) {
            JsonValue parsed;
            std::string jerr;
            if (parse_json(t, parsed, jerr)) {
                params_out.push_back(std::move(parsed));
            } else {
                params_out.push_back(JsonValue::make_string(t));
            }
        } else {
            char* endptr = nullptr;
            double d = std::strtod(t.c_str(), &endptr);
            if (!t.empty() && endptr != nullptr && *endptr == '\0' && std::isfinite(d)) {
                params_out.push_back(JsonValue::make_number(d));
            } else {
                params_out.push_back(JsonValue::make_string(t));
            }
        }
    }
    return true;
}

} // namespace verusgui

#endif
