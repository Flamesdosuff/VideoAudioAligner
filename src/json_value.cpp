/*
 * AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
 * Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * Implementacion del parser y serializador JSON RFC 8259 ordenado, con soporte completo
 * de UTF-8 y preservacion exacta de numeros originales para editar archivos .osp de forma segura.
 */

#include "json_value.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <sstream>

namespace vaa {

namespace {

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void append_escaped_string(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

class Parser {
public:
    explicit Parser(std::string_view input) : src_(input) {}

    bool parse_document(JsonValue& out, std::string& err) {
        if (src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEF &&
            static_cast<unsigned char>(src_[1]) == 0xBB &&
            static_cast<unsigned char>(src_[2]) == 0xBF) {
            pos_ = 3;
        }

        skip_ws();
        if (!parse_value(out, 0)) {
            err = error_;
            return false;
        }
        skip_ws();
        if (pos_ != src_.size()) {
            err = make_error("Caracteres inesperados despues del JSON raiz");
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 512;

    std::string make_error(const std::string& msg) const {
        std::ostringstream oss;
        oss << msg << " (offset " << pos_ << ")";
        return oss.str();
    }

    void skip_ws() {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(JsonValue& out, int depth) {
        if (depth > kMaxDepth) {
            error_ = make_error("Profundidad maxima de JSON excedida");
            return false;
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            error_ = make_error("Fin de archivo inesperado");
            return false;
        }

        const char c = src_[pos_];
        if (c == '{') return parse_object(out, depth + 1);
        if (c == '[') return parse_array(out, depth + 1);
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (c == 't') return parse_literal("true", JsonValue::make_bool(true), out);
        if (c == 'f') return parse_literal("false", JsonValue::make_bool(false), out);
        if (c == 'n') return parse_literal("null", JsonValue::make_null(), out);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);

        error_ = make_error(std::string("Token inesperado: '") + c + "'");
        return false;
    }

    bool parse_literal(std::string_view lit, JsonValue val, JsonValue& out) {
        if (src_.substr(pos_, lit.size()) != lit) {
            error_ = make_error("Se esperaba '" + std::string(lit) + "'");
            return false;
        }
        pos_ += lit.size();
        out = std::move(val);
        return true;
    }

    bool parse_hex4(std::uint32_t& out_val) {
        if (pos_ + 4 > src_.size()) {
            error_ = make_error("Secuencia \\uXXXX incompleta");
            return false;
        }
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = src_[pos_++];
            v <<= 4;
            if (ch >= '0' && ch <= '9') v |= static_cast<std::uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') v |= static_cast<std::uint32_t>(10 + ch - 'a');
            else if (ch >= 'A' && ch <= 'F') v |= static_cast<std::uint32_t>(10 + ch - 'A');
            else {
                error_ = make_error("Digito hexadecimal invalido en \\uXXXX");
                return false;
            }
        }
        out_val = v;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            error_ = make_error("Se esperaba '\"'");
            return false;
        }
        ++pos_;
        out.clear();

        while (pos_ < src_.size()) {
            const unsigned char c = static_cast<unsigned char>(src_[pos_++]);
            if (c == '"') {
                return true;
            }
            if (c < 0x20) {
                error_ = make_error("Caracter de control sin escapar en cadena JSON");
                return false;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    error_ = make_error("Escape incompleto en cadena JSON");
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"');  break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/');  break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!parse_hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                std::uint32_t low = 0;
                                if (!parse_hex4(low)) return false;
                                if (low >= 0xDC00 && low <= 0xDFFF) {
                                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                                }
                            }
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        error_ = make_error(std::string("Secuencia de escape invalida: \\") + esc);
                        return false;
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        error_ = make_error("Cadena JSON sin comilla de cierre");
        return false;
    }

    bool parse_number(JsonValue& out) {
        const std::size_t start = pos_;
        if (src_[pos_] == '-') {
            ++pos_;
            if (pos_ >= src_.size()) {
                error_ = make_error("Numero invalido");
                return false;
            }
        }

        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            error_ = make_error("Numero invalido");
            return false;
        }

        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                error_ = make_error("Parte decimal invalida en numero");
                return false;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }

        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                error_ = make_error("Exponente invalido en numero");
                return false;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
                ++pos_;
            }
        }

        std::string raw(src_.substr(start, pos_ - start));
        double val = 0.0;
        const auto res = std::from_chars(raw.data(), raw.data() + raw.size(), val);
        if (res.ec != std::errc{}) {
            char* endp = nullptr;
            val = std::strtod(raw.c_str(), &endp);
            if (!endp || endp == raw.c_str()) {
                error_ = make_error("No se pudo convertir numero: " + raw);
                return false;
            }
        }
        out = JsonValue::make_raw_number(std::move(raw), val);
        return true;
    }

    bool parse_array(JsonValue& out, int depth) {
        ++pos_;
        JsonValue::Array arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out = JsonValue::make_array(std::move(arr));
            return true;
        }
        while (pos_ < src_.size()) {
            JsonValue elem;
            if (!parse_value(elem, depth)) return false;
            arr.push_back(std::move(elem));
            skip_ws();
            if (pos_ >= src_.size()) {
                error_ = make_error("Array sin cierre ']'");
                return false;
            }
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                out = JsonValue::make_array(std::move(arr));
                return true;
            }
            error_ = make_error("Se esperaba ',' o ']' en array");
            return false;
        }
        error_ = make_error("Array sin cierre ']'");
        return false;
    }

    bool parse_object(JsonValue& out, int depth) {
        ++pos_;
        JsonValue::Object obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out = JsonValue::make_object(std::move(obj));
            return true;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                error_ = make_error("Se esperaba ':' despues de la clave '" + key + "'");
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!parse_value(val, depth)) return false;
            obj.emplace_back(std::move(key), std::move(val));
            skip_ws();
            if (pos_ >= src_.size()) {
                error_ = make_error("Objeto sin cierre '}'");
                return false;
            }
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                out = JsonValue::make_object(std::move(obj));
                return true;
            }
            error_ = make_error("Se esperaba ',' o '}' en objeto");
            return false;
        }
        error_ = make_error("Objeto sin cierre '}'");
        return false;
    }

    std::string_view src_;
    std::size_t pos_ = 0;
    std::string error_;
};

}

JsonValue JsonValue::make_null() {
    return JsonValue{};
}

JsonValue JsonValue::make_bool(bool b) {
    JsonValue v;
    v.type_ = Type::Bool;
    v.bool_val_ = b;
    return v;
}

JsonValue JsonValue::make_int(std::int64_t n) {
    JsonValue v;
    v.type_ = Type::Number;
    v.number_val_ = static_cast<double>(n);
    v.raw_number_ = std::to_string(n);
    return v;
}

JsonValue JsonValue::make_number(double val, int max_decimals) {
    JsonValue v;
    v.type_ = Type::Number;
    if (!std::isfinite(val) || std::abs(val) < 1e-12) {
        val = 0.0;
    }
    v.number_val_ = val;

    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(max_decimals) << val;
    std::string s = oss.str();

    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') {
            s.pop_back();
        }
        if (!s.empty() && s.back() == '.') {
            s.pop_back();
        }
    }
    if (s == "-0" || s.empty()) {
        s = "0";
    }
    v.raw_number_ = std::move(s);
    return v;
}

JsonValue JsonValue::make_raw_number(std::string raw, double numeric_val) {
    JsonValue v;
    v.type_ = Type::Number;
    v.raw_number_ = std::move(raw);
    v.number_val_ = numeric_val;
    return v;
}

JsonValue JsonValue::make_string(std::string s) {
    JsonValue v;
    v.type_ = Type::String;
    v.string_val_ = std::move(s);
    return v;
}

JsonValue JsonValue::make_array(Array arr) {
    JsonValue v;
    v.type_ = Type::Array;
    v.array_val_ = std::move(arr);
    return v;
}

JsonValue JsonValue::make_object(Object obj) {
    JsonValue v;
    v.type_ = Type::Object;
    v.object_val_ = std::move(obj);
    return v;
}

bool JsonValue::as_bool(bool fallback) const {
    return (type_ == Type::Bool) ? bool_val_ : fallback;
}

double JsonValue::as_double(double fallback) const {
    return (type_ == Type::Number) ? number_val_ : fallback;
}

std::int64_t JsonValue::as_int64(std::int64_t fallback) const {
    if (type_ != Type::Number) {
        return fallback;
    }
    return static_cast<std::int64_t>(std::llround(number_val_));
}

const std::string& JsonValue::as_string() const {
    static const std::string kEmpty;
    return (type_ == Type::String) ? string_val_ : kEmpty;
}

bool JsonValue::has_key(std::string_view key) const {
    return find(key) != nullptr;
}

JsonValue* JsonValue::find(std::string_view key) {
    if (type_ != Type::Object) return nullptr;
    for (auto& [k, v] : object_val_) {
        if (k == key) return &v;
    }
    return nullptr;
}

const JsonValue* JsonValue::find(std::string_view key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& [k, v] : object_val_) {
        if (k == key) return &v;
    }
    return nullptr;
}

void JsonValue::set(const std::string& key, JsonValue value) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        object_val_.clear();
    }
    for (auto& [k, v] : object_val_) {
        if (k == key) {
            v = std::move(value);
            return;
        }
    }
    object_val_.emplace_back(key, std::move(value));
}

bool JsonValue::erase(std::string_view key) {
    if (type_ != Type::Object) return false;
    for (auto it = object_val_.begin(); it != object_val_.end(); ++it) {
        if (it->first == key) {
            object_val_.erase(it);
            return true;
        }
    }
    return false;
}

bool JsonValue::parse(std::string_view text, JsonValue& out, std::string& error_out) {
    Parser parser(text);
    return parser.parse_document(out, error_out);
}

std::string JsonValue::dump(int indent_spaces) const {
    std::string out;
    out.reserve(4096);
    dump_impl(out, indent_spaces, 0);
    out.push_back('\n');
    return out;
}

void JsonValue::dump_impl(std::string& out, int indent_spaces, int depth) const {
    switch (type_) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += (bool_val_ ? "true" : "false");
            break;
        case Type::Number:
            out += (raw_number_.empty() ? "0" : raw_number_);
            break;
        case Type::String:
            append_escaped_string(out, string_val_);
            break;
        case Type::Array: {
            if (array_val_.empty()) {
                out += "[]";
                break;
            }
            out += "[\n";
            const int child_indent = (depth + 1) * indent_spaces;
            for (std::size_t i = 0; i < array_val_.size(); ++i) {
                out.append(static_cast<std::size_t>(child_indent), ' ');
                array_val_[i].dump_impl(out, indent_spaces, depth + 1);
                if (i + 1 < array_val_.size()) {
                    out.push_back(',');
                }
                out.push_back('\n');
            }
            out.append(static_cast<std::size_t>(depth * indent_spaces), ' ');
            out.push_back(']');
            break;
        }
        case Type::Object: {
            if (object_val_.empty()) {
                out += "{}";
                break;
            }
            out += "{\n";
            const int child_indent = (depth + 1) * indent_spaces;
            for (std::size_t i = 0; i < object_val_.size(); ++i) {
                out.append(static_cast<std::size_t>(child_indent), ' ');
                append_escaped_string(out, object_val_[i].first);
                out += ": ";
                object_val_[i].second.dump_impl(out, indent_spaces, depth + 1);
                if (i + 1 < object_val_.size()) {
                    out.push_back(',');
                }
                out.push_back('\n');
            }
            out.append(static_cast<std::size_t>(depth * indent_spaces), ' ');
            out.push_back('}');
            break;
        }
    }
}

}
