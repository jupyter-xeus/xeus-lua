/***************************************************************************
* Copyright (c) 2021, Thorsten Beier                                       *
* Copyright (c) 2021, QuantStack                                           *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                 *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software. *
****************************************************************************/

#ifndef XLUA_JSON_HPP
#define XLUA_JSON_HPP

#include "nlohmann/json.hpp"
#include "sol/sol.hpp"

namespace xlua
{
    // lua value -> json.
    // A table is an array if it is marked with ilua.json.array or has a
    // non-empty sequence part, otherwise it is an object.
    nlohmann::json lua_to_json(const sol::object& object);

    // json -> lua value (null becomes nil)
    sol::object json_to_lua(lua_State* L, const nlohmann::json& j);
}

#endif
