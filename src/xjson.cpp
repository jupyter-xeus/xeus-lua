/***************************************************************************
* Copyright (c) 2021, Thorsten Beier                                       *                                                       *
* Copyright (c) 2021, QuantStack                                           *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                 *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software. *
****************************************************************************/

#include <vector>
#include <string>
#include <iostream>

#include <cmath>

#include "sol/sol.hpp"
#include "xeus-lua/xinterpreter.hpp"
#include "nlohmann/json.hpp"
#include "xjson.hpp"
namespace nl = nlohmann;

namespace xlua
{

nl::json lua_to_json(const sol::object& object)
{
    switch (object.get_type())
    {
        case sol::type::boolean:
            return object.as<bool>();
        case sol::type::number:
        {
            // whole numbers are sent as integers
            const double d = object.as<double>();
            if (d == std::floor(d) && std::abs(d) < 9007199254740992.0)
            {
                return static_cast<std::int64_t>(d);
            }
            return d;
        }
        case sol::type::string:
            return object.as<std::string>();
        case sol::type::table:
        {
            sol::table table = object;
            bool is_array = table.size() > 0;
            sol::optional<sol::table> metatable = table[sol::metatable_key];
            if (metatable)
            {
                is_array = is_array || (*metatable)["__jsontype"].get_or(std::string()) == "array";
            }
            if (is_array)
            {
                nl::json j = nl::json::array();
                for (std::size_t i = 1; i <= table.size(); ++i)
                {
                    j.push_back(lua_to_json(table[i]));
                }
                return j;
            }
            nl::json j = nl::json::object();
            for (const auto& kv : table)
            {
                if (kv.first.get_type() != sol::type::string)
                {
                    throw std::runtime_error("json: only string keys are allowed in objects");
                }
                j[kv.first.as<std::string>()] = lua_to_json(kv.second);
            }
            return j;
        }
        case sol::type::lua_nil:
        case sol::type::none:
            return nullptr;
        default:
            throw std::runtime_error("json: cannot convert a lua value of this type");
    }
}

sol::object json_to_lua(lua_State* L, const nl::json& j)
{
    sol::state_view lua(L);
    switch (j.type())
    {
        case nl::json::value_t::boolean:
            return sol::make_object(L, j.get<bool>());
        case nl::json::value_t::number_integer:
        case nl::json::value_t::number_unsigned:
            return sol::make_object(L, j.get<std::int64_t>());
        case nl::json::value_t::number_float:
            return sol::make_object(L, j.get<double>());
        case nl::json::value_t::string:
            return sol::make_object(L, j.get<std::string>());
        case nl::json::value_t::array:
        {
            sol::table table = lua.create_table();
            for (std::size_t i = 0; i < j.size(); ++i)
            {
                table[i + 1] = json_to_lua(L, j[i]);
            }
            return table;
        }
        case nl::json::value_t::object:
        {
            sol::table table = lua.create_table();
            for (auto it = j.begin(); it != j.end(); ++it)
            {
                table[it.key()] = json_to_lua(L, it.value());
            }
            return table;
        }
        default:
            return sol::make_object(L, sol::lua_nil);
    }
}

void setup_json(
  sol::state_view & lua,
  interpreter & //interp
)
{
    // get display table
    sol::table ilua_table = lua["ilua"];
    sol::table json_table = ilua_table["json"];
    sol::table detail_table = json_table["detail"];

    // json string -> lua value
    json_table.set_function("decode", [](sol::this_state L, const std::string & encoded){
        return json_to_lua(L, nl::json::parse(encoded));
    });

    // mark a table as json array, needed for empty arrays
    lua.safe_script(R"(
        function ilua.json.array(t)
            return setmetatable(t or {}, {__jsontype = "array"})
        end
    )");

    detail_table.set_function("string_encoder",[](
        const std::string & unencoded
    ){
        nl::json j = unencoded;
        std::string s = j.dump();
        return s;
    });

    detail_table.set_function("number_encoder",[](
        const double & unencoded
    ){
        nl::json j = unencoded;
        std::string s = j.dump();
        return s;
    });

    std::string script = R""""(
local is_array
local stringify_encoded_dict
local stringify_encoded_array
local key_to_string
local json_encoder_impl
local table_encoder
local encode_kv_pair

is_array = function(t)
  if #t == 0 then 
    return false 
  end
  local i = 0
  for _ in pairs(t) do
      i = i + 1
      if t[i] == nil then return false end
  end
  return true
end

stringify_encoded_array = function(t)
    return "[" .. table.concat(t, ",") .. "]"
end

stringify_encoded_dict = function(t)
    return "{" .. table.concat(t, ",") .. "}"
end

key_to_string = function(key)
    if type(key) ~= "string" then
        error("json_encoder error: only string keys are allowed" .. type(key))
    else
        return key
    end
end


encode_kv_pair = function(key, value, cycle_detection)
    local str_key = key_to_string(key)
    return json_encoder_impl(str_key, cycle_detection) .. ":" .. json_encoder_impl(value, cycle_detection)
end

table_encoder = function(t, cycle_detection)
    if cycle_detection[t] then 
        error("json_encoder error: detected cyclic reference") 
    end
    cycle_detection[t] = true
    local ret = {}
    if is_array(t) then
        for i, v in ipairs(t) do
          table.insert(ret, json_encoder_impl(v, cycle_detection))
        end
        cycle_detection[t] = false
        return stringify_encoded_array(ret)
    else
        for key,val in pairs(t) do           
            table.insert(ret, encode_kv_pair(key, val, cycle_detection))
        end
        cycle_detection[t] = false
        return stringify_encoded_dict(ret)
    end

end


local encoder_registry = {
  boolean = tostring,
  string = ilua.json.detail.string_encoder,
  number = ilua.json.detail.number_encoder,
  table = table_encoder
}

json_encoder_impl =  function(object, cycle_detection)
    cycle_detection = cycle_detection or {}
    local type_of_object = type(object)
    local encoder = encoder_registry[type_of_object]
    if type_of_object == "table" then
        return encoder(object, cycle_detection)
    elseif encoder ~=nil then
        return encoder(object)
    else
        error(string.format("cannot json_encode an object of type: %s",type_of_object))
    end
end

function ilua.json.encode(object)
    local cycle_detection = {}
    return json_encoder_impl(object, cycle_detection)
end

    )"""";
    sol::protected_function_result code_result  = lua.safe_script(script, &sol::script_pass_on_error);
    if (!code_result.valid()) {
        sol::error err = code_result;
        std::cerr << "failed to load string-based script into the program for xjson" << err.what() << std::endl;
        throw std::runtime_error(err.what());
    }

}

}
