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
 * Declaracion de la estructura DOM JSON ordenada y sin perdida para leer, modificar
 * y serializar proyectos OpenShot (.osp) conservando orden de claves y precision numerica.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vaa {

class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    JsonValue() = default;

    static JsonValue make_null();
    static JsonValue make_bool(bool b);
    static JsonValue make_int(std::int64_t n);
    static JsonValue make_number(double v, int max_decimals = 6);
    static JsonValue make_raw_number(std::string raw, double numeric_val);
    static JsonValue make_string(std::string s);
    static JsonValue make_array(Array arr = {});
    static JsonValue make_object(Object obj = {});

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool(bool fallback = false) const;
    double as_double(double fallback = 0.0) const;
    std::int64_t as_int64(std::int64_t fallback = 0) const;
    const std::string& as_string() const;
    const std::string& raw_number() const { return raw_number_; }

    Array& as_array() { return array_val_; }
    const Array& as_array() const { return array_val_; }

    Object& as_object() { return object_val_; }
    const Object& as_object() const { return object_val_; }

    bool has_key(std::string_view key) const;
    JsonValue* find(std::string_view key);
    const JsonValue* find(std::string_view key) const;
    void set(const std::string& key, JsonValue value);
    bool erase(std::string_view key);

    static bool parse(std::string_view text, JsonValue& out, std::string& error_out);
    std::string dump(int indent_spaces = 1) const;

private:
    void dump_impl(std::string& out, int indent_spaces, int depth) const;

    Type type_ = Type::Null;
    bool bool_val_ = false;
    double number_val_ = 0.0;
    std::string raw_number_;
    std::string string_val_;
    Array array_val_;
    Object object_val_;
};

}
