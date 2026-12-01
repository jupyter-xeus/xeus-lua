/***************************************************************************
* Copyright (c) 2021, Thorsten Beier                                       *
* Copyright (c) 2021, QuantStack                                           *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                 *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software. *
****************************************************************************/

// Jupyter comms for lua: `ilua.comm`
//
//   local comm = ilua.comm.open("my_target", {some = "data"})
//   comm:send({more = "data"})
//   comm:on_msg(function(data, metadata, buffers) ... end)
//   comm:on_close(function(data) ... end)
//   comm:close()
//
//   -- comms opened by the frontend
//   ilua.comm.register_target("my_target", function(comm, data, metadata, buffers) ... end)
//
// data and metadata are lua tables, buffers is a list of (binary) strings.

#include <map>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "sol/sol.hpp"
#include "xeus/xcomm.hpp"
#include "xeus/xinterpreter.hpp"

#include "xjson.hpp"

namespace nl = nlohmann;

namespace xlua
{

namespace
{
    // These are never destroyed: a comm unregisters itself from the comm
    // manager when it is destroyed, and the manager may be gone at exit.
    std::map<std::string, xeus::xcomm>& comms()
    {
        static auto* instance = new std::map<std::string, xeus::xcomm>();
        return *instance;
    }

    // targets registered from lua before the comm manager exists
    std::vector<std::string>& pending_targets()
    {
        static auto* instance = new std::vector<std::string>();
        return *instance;
    }

    lua_State* lua_state = nullptr;
    bool configured = false;

    xeus::buffer_sequence to_buffers(const sol::table& table)
    {
        xeus::buffer_sequence buffers;
        for (std::size_t i = 1; i <= table.size(); ++i)
        {
            const std::string buffer = table[i];
            buffers.emplace_back(buffer.begin(), buffer.end());
        }
        return buffers;
    }

    sol::table from_buffers(const xeus::buffer_sequence& buffers)
    {
        sol::table table = sol::state_view(lua_state).create_table();
        for (std::size_t i = 0; i < buffers.size(); ++i)
        {
            table[i + 1] = std::string(buffers[i].begin(), buffers[i].end());
        }
        return table;
    }

    // call ilua.comm.detail.<name>(...), errors go to stderr of the frontend
    template <class... Args>
    void call_lua(const char* name, Args&&... args)
    {
        sol::state_view lua(lua_state);
        sol::protected_function function = lua["ilua"]["comm"]["detail"][name];
        sol::protected_function_result result = function(std::forward<Args>(args)...);
        if (!result.valid())
        {
            const std::string msg = result.get<sol::error>().what();
            xeus::get_interpreter().publish_stream("stderr", "error in comm handler: " + msg + "\n");
        }
    }

    sol::object message_data(const xeus::xmessage& msg)
    {
        return json_to_lua(lua_state, msg.content().value("data", nl::json::object()));
    }

    void install_handlers(xeus::xcomm& comm)
    {
        const std::string id = comm.id();
        comm.on_message([id](xeus::xmessage msg) {
            call_lua("on_msg", id, message_data(msg), json_to_lua(lua_state, msg.metadata()), from_buffers(msg.buffers()));
        });
        comm.on_close([id](xeus::xmessage msg) {
            call_lua("on_close", id, message_data(msg));
        });
    }

    void register_target(const std::string& name)
    {
        if (!configured)
        {
            pending_targets().push_back(name);
            return;
        }
        // called when the frontend opens a comm
        xeus::get_interpreter().comm_manager().register_comm_target(name, [name](xeus::xcomm&& comm, xeus::xmessage msg) {
            const std::string id = comm.id();
            auto it = comms().emplace(id, std::move(comm)).first;
            install_handlers(it->second);
            call_lua("on_open", name, id, message_data(msg), json_to_lua(lua_state, msg.metadata()), from_buffers(msg.buffers()));
        });
    }

    xeus::xcomm& get_comm(const std::string& id)
    {
        auto it = comms().find(id);
        if (it == comms().end())
        {
            throw std::runtime_error("unknown comm: " + id);
        }
        return it->second;
    }
}

void configure_comm()
{
    configured = true;
    for (const auto& name : pending_targets())
    {
        register_target(name);
    }
    pending_targets().clear();
}

void setup_comm(sol::state_view& lua)
{
    lua_state = lua.lua_state();

    sol::table ilua_table = lua["ilua"];
    sol::table comm_table = ilua_table["comm"];
    sol::table detail_table = comm_table["detail"];

    detail_table.set_function("__register_target", &register_target);

    detail_table.set_function("__open", [](const std::string& target_name, sol::object data, sol::object metadata, sol::table buffers) {
        if (!configured)
        {
            throw std::runtime_error("comms cannot be opened before the kernel is started");
        }
        const xeus::xtarget* target = xeus::get_interpreter().comm_manager().target(target_name);
        xeus::xcomm comm(target);
        const std::string id = comm.id();
        auto it = comms().emplace(id, std::move(comm)).first;
        install_handlers(it->second);
        it->second.open(lua_to_json(metadata), lua_to_json(data), to_buffers(buffers));
        return id;
    });

    detail_table.set_function("__send", [](const std::string& id, sol::object data, sol::object metadata, sol::table buffers) {
        get_comm(id).send(lua_to_json(metadata), lua_to_json(data), to_buffers(buffers));
    });

    detail_table.set_function("__close", [](const std::string& id, sol::object data, sol::object metadata, sol::table buffers) {
        get_comm(id).close(lua_to_json(metadata), lua_to_json(data), to_buffers(buffers));
        comms().erase(id);
    });

    // id of the message that is currently handled, e.g. the execute request
    detail_table.set_function("__parent_msg_id", []() {
        return xeus::get_interpreter().parent_header().value("msg_id", std::string());
    });

    const std::string script = R""""(
local comm = ilua.comm
local detail = comm.detail

detail.comms = {}     -- id -> comm
detail.targets = {}   -- target name -> function called when the frontend opens a comm

local Comm = {}
Comm.__index = Comm

local function new_comm(id)
    local self = setmetatable({id = id}, Comm)
    detail.comms[id] = self
    return self
end

function comm.open(target_name, data, metadata, buffers)
    if detail.targets[target_name] == nil then
        comm.register_target(target_name, function() end)
    end
    return new_comm(detail.__open(target_name, data or {}, metadata or {}, buffers or {}))
end

function comm.register_target(target_name, on_open)
    if detail.targets[target_name] == nil then
        detail.__register_target(target_name)
    end
    detail.targets[target_name] = on_open
end

function Comm:send(data, metadata, buffers)
    detail.__send(self.id, data or {}, metadata or {}, buffers or {})
end

function Comm:close(data, metadata, buffers)
    detail.__close(self.id, data or {}, metadata or {}, buffers or {})
    detail.comms[self.id] = nil
end

function Comm:on_msg(callback)
    self._on_msg = callback
end

function Comm:on_close(callback)
    self._on_close = callback
end

-- called from C++
function detail.on_open(target_name, id, data, metadata, buffers)
    detail.targets[target_name](new_comm(id), data, metadata, buffers)
end

function detail.on_msg(id, data, metadata, buffers)
    local self = detail.comms[id]
    if self and self._on_msg then
        self._on_msg(data, metadata, buffers)
    end
end

function detail.on_close(id, data)
    local self = detail.comms[id]
    detail.comms[id] = nil
    if self and self._on_close then
        self._on_close(data)
    end
end
    )"""";

    sol::protected_function_result result = lua.safe_script(script, &sol::script_pass_on_error);
    if (!result.valid())
    {
        sol::error err = result;
        throw std::runtime_error(std::string("failed to set up ilua.comm: ") + err.what());
    }
}

}
