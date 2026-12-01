/***************************************************************************
* Copyright (c) 2021, Thorsten Beier                                       *                                                       *
* Copyright (c) 2021, QuantStack                                           *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                 *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software. *
****************************************************************************/

#include <algorithm>
#include <string>
#include <sstream>
#include <utility>
#include <vector>
#include <iostream>
#include <sstream>


#include "nlohmann/json.hpp"

#include "xeus/xhelper.hpp"
#include "xeus/xinterpreter.hpp"
#include "xeus-lua/xinterpreter.hpp"
#include "sol/sol.hpp"


namespace nl = nlohmann;

namespace xlua
{      

    std::vector<std::string> splitLines(const std::string& input) {
        std::vector<std::string> lines;
        std::istringstream stream(input);
        std::string line;

        while (std::getline(stream, line)) {
            lines.push_back(line);
        }

        return lines;
    }


    std::string trim_lines_at_end(const std::string& code) {
        // drop empty lines and comment lines at the end of the cell,
        // so that a trailing comment does not hide the last expression
        auto lines = splitLines(code);
        while (!lines.empty()) {
            const auto first = lines.back().find_first_not_of(" \t\r\n");
            if (first != std::string::npos && lines.back().compare(first, 2, "--") != 0) {
                break;
            }
            lines.pop_back();
        }
        std::ostringstream oss;
        for (size_t i = 0; i < lines.size(); ++i) {
            oss << lines[i];
            if (i != lines.size() - 1) {
                oss << "\n";
            }
        }
        return oss.str();
    }


    // has a semicolon at the end of the code? ignore all whitespace at the end
    bool ends_with_semicolon(std::string code) {
        const auto ends_with = [](const std::string & str) {
            const auto last = str.find_last_not_of(" \t\r\n");
            return last != std::string::npos && str[last] == ';';
        };
        if (ends_with(code)) {
            return true;
        }
        // `x; -- comment`: ignore a comment at the end of the last line
        const auto last_line = code.find_last_of('\n') + 1;
        const auto comment = code.rfind("--");
        return comment != std::string::npos && comment >= last_line && ends_with(code.substr(0, comment));
    }

    const std::string chunk_name = "=cell";

    // Compile a cell without running it.
    // If the cell ends with an expression (which may span several lines),
    // the compiled chunk returns the value of that expression and
    // `returns_value` is set. Otherwise the cell is compiled as it is.
    sol::load_result compile_cell(sol::state_view & lua, const std::string & code, bool & returns_value) {
        const auto lines = splitLines(code);
        std::string tail;
        for (std::size_t n_head = lines.size(); n_head-- > 0;) {
            tail = lines[n_head] + (tail.empty() ? "" : "\n") + tail;
            // the tail must be an expression on its own ...
            if (!lua.load("return " + tail, chunk_name).valid()) {
                continue;
            }
            // ... and the head a complete chunk on its own, otherwise the
            // `return` would end up inside a block of the head (e.g. a loop)
            std::string head;
            for (std::size_t i = 0; i < n_head; ++i) {
                head += lines[i] + "\n";
            }
            if (!lua.load(head, chunk_name).valid()) {
                continue;
            }
            // one chunk, so locals declared in the head are in scope for the tail
            returns_value = true;
            return lua.load(head + "return " + tail, chunk_name);
        }
        returns_value = false;
        return lua.load(code, chunk_name);
    }

    // lua reports code that just stops too early with an error at <eof>
    bool is_incomplete(sol::state_view & lua, const std::string & code) {
        sol::load_result chunk = lua.load(code, chunk_name);
        if (chunk.valid()) {
            return false;
        }
        const std::string msg = chunk.get<sol::error>().what();
        return msg.size() >= 7 && msg.find("<eof>", msg.size() - 7) != std::string::npos;
    }

    // helper function which calls 
    template<class CB, class T>
    auto handle_err(
        interpreter & interp,
        CB && cb,
        T & result, 
        const bool silent,
        std::string context
    ) {
        if (!result.valid()) {
            std::string error_msg = result.template get<sol::error>().what();
            auto kernel_res = xeus::create_error_reply("Execution error in " + context, error_msg, std::vector<std::string>(1,error_msg));
            if (!silent)
            {
                interp.publish_execution_error(error_msg,error_msg,std::vector<std::string>(1,error_msg));
            }
            cb(kernel_res);
            return true;
        }
        return false;
    };


    // helper to print last value
    template<class T>
    void print_last_value(
        interpreter & interp, 
        sol::state_view & lua,
        interpreter::send_reply_callback cb,
        const T & value, 
        const bool silent,
        int execution_count
    ) {


        std::string to_print;
        if (value.get_type() == sol::type::none || value.get_type() == sol::type::lua_nil) {
            // print nothing for nil
            return;
        }
            
        if (value.get_type() == sol::type::string) {
            to_print = value. template get<std::string>();
            interp.publish_execution_result(execution_count, nl::json({{"text/plain", to_print}}), nl::json::object());
        }
        else if ( lua["ilua"]["detail"]["__is_redirect_file"](value).template get<bool>() ) {
            // if the value is a redirect file, print nothing, as it is not useful information for the user and clutters the output
            return;
        }
        else {
            // get mimetype representation of the value
            sol::protected_function_result lua_json_str = lua["ilua"]["display"]["mime_bundle_repr"](value);
            const std::string json_str = lua_json_str. template get<std::string>();
            auto json_result = nl::json::parse(json_str);
            interp.publish_execution_result(execution_count, json_result, nl::json::object());
        }
        
    }

    inline void my_panic(sol::optional<std::string> maybe_msg)
    {
        auto & interpreter = xeus::get_interpreter();
        std::stringstream ss;
        std::cerr << "Lua is in a panic state and will now abort() the application" << std::endl;
        ss << "Lua is in a panic state and will now abort() the application" << std::endl;
        if (maybe_msg) {
            const std::string& msg = maybe_msg.value();
            std::cerr << "\terror message: " << msg << std::endl;
            ss << "\terror message: " << msg << std::endl;
        }
        // When this function exits, Lua will exhibit default behavior and abort()
        const auto error_str = ss.str();
        interpreter.publish_execution_error(error_str,error_str,std::vector<std::string>(1,error_str));
    }

    int my_exception_handler (lua_State* L, sol::optional<const std::exception&>, sol::string_view description)
    {
        // A C++ exception becomes a normal lua error with the message of the
        // exception. It is not published here: lua code may catch it with pcall,
        // and uncaught errors are published when the cell fails.
        return sol::stack::push(L, description);
    }

    // implemented in xextend.cpp
    void extend(sol::state_view & lua);
    // implemented in xcomplete.cpp
    int complete(sol::state_view & lua, const std::string & start,int cursor_pos, nl::json & matches);
    // implemented in xio.cpp
    void setup_io(sol::state_view & lua, interpreter & interp);
    // implemented in xdisplay.cpp
    void setup_display(sol::state_view & lua, interpreter & interp);
    // implemented in xjson.cpp
    void setup_json(sol::state_view & lua, interpreter & interp);

    // implemented in xtime.cpp
    void setup_xtime(sol::state_view & lua);
    // implemented in xcomm.cpp
    void setup_comm(sol::state_view & lua);
    void configure_comm();
    // implemented in xwidgets.cpp
    void setup_widgets(sol::state_view & lua);

    interpreter::interpreter()
    : m_allow_stdin(true)
    {
        //L = lua;
        L = luaL_newstate();
        sol::state_view lua(L);

        xeus::register_interpreter(this);

        //luaL_openlibs(L);
        lua.open_libraries(
            sol::lib::base,
            sol::lib::package,
            sol::lib::coroutine,
            sol::lib::string,
            sol::lib::os,
            sol::lib::math,
            sol::lib::table,
            sol::lib::debug,
            sol::lib::bit32,
            sol::lib::utf8,
            sol::lib::io
            #ifndef __EMSCRIPTEN__ 
            ,
            sol::lib::ffi,
            sol::lib::jit 
            #endif
        );

        lua.set_exception_handler(&my_exception_handler);
        lua.set_panic(sol::c_call<decltype(&my_panic), &my_panic>);

        // install pure lua modules
        extend(lua);

        // replace / monkeypatch functions like
        // io.read / io.write / io.flush print 
        setup_io(lua, *this);

        // json helper functions
        setup_json(lua, *this);

        // add functions to display data
        setup_display(lua, *this);

        setup_xtime(lua);

        // add package path only do this for emscripten
        #ifdef __EMSCRIPTEN__
            const std::string script = R""""(package.path =  "/asset_dir/lua_packages/?.lua;/asset_dir/lua_packages/?/init.lua")"""";
            lua.script(script);  
        #endif

        // comms and the widgets built on top of them
        setup_comm(lua);
        setup_widgets(lua);
    }

    bool interpreter::allow_stdin()const
    {
        return m_allow_stdin;
    }

    interpreter::~interpreter()
    {
        lua_close(L);
    }

    void interpreter::configure_impl()
    {
        // the comm manager only exists from here on
        configure_comm();
    }

    void interpreter::execute_request_impl(send_reply_callback cb,
                                               int execution_count,
                                               const std::string& raw_code,
                                               xeus::execute_request_config config,
                                               nl::json user_expressions)
    {

        // some pre-processing on the code: trim empty lines and comments at the end, this allows users to put a comment at the end of the code without breaking the last value printing
        std::string code = trim_lines_at_end(raw_code);


        sol::state_view lua(L);
        m_allow_stdin = config.allow_stdin;
   
        // reset  payload
        nl::json kernel_res = xeus::create_successful_reply();

        sol::table ilua_table = lua["ilua"];
        sol::table config_table = ilua_table["config"];

        bool auto_print = config_table["auto_print"];


        bool returns_value = false;
        sol::load_result chunk = compile_cell(lua, code, returns_value);
        if(handle_err(*this, cb, chunk, config.silent, "syntax error")) {
            return;
        }

        sol::protected_function function = chunk;
        sol::protected_function_result result = function();
        if(handle_err(*this, cb, result, config.silent, "runtime error")) {
            return;
        }

        // the value of the last expression is shown unless the cell ends with a semicolon
        if(returns_value && auto_print && !config.silent && !ends_with_semicolon(code)) {
            print_last_value(*this, lua, cb, result, config.silent, execution_count);
        }

        cb(xeus::create_successful_reply());
    }

    nl::json interpreter::complete_request_impl(
        const std::string& code,
        int cursor_pos)
    {
        sol::state_view lua(L);
        nl::json matches = nl::json::array();

        int cursor_start = complete(lua, code.c_str(), cursor_pos, matches);

        nl::json result = xeus::create_complete_reply(matches, cursor_start, cursor_pos);
        return result;
    }

    nl::json interpreter::inspect_request_impl(const std::string& /*code*/,
                                               int /*cursor_pos*/,
                                               int /*detail_level*/)
    {
        nl::json jresult = xeus::create_inspect_reply();
        return jresult;
    }

    nl::json interpreter::is_complete_request_impl(const std::string& code)
    {
        sol::state_view lua(L);
        bool returns_value = false;
        if (compile_cell(lua, trim_lines_at_end(code), returns_value).valid())
        {
            return xeus::create_is_complete_reply("complete");
        }
        // an unfinished statement (`function foo(`) or expression (`1 +`)
        if (is_incomplete(lua, code) || is_incomplete(lua, "return " + code))
        {
            return xeus::create_is_complete_reply("incomplete");
        }
        return xeus::create_is_complete_reply("invalid");
    }

    nl::json interpreter::kernel_info_request_impl()
    {
        sol::state_view lua(L);
        // _VERSION is e.g. "Lua 5.4"
        std::string lua_version = lua["_VERSION"].get_or(std::string("Lua"));
        lua_version.erase(0, lua_version.find(' ') + 1);

        nl::json result = xeus::create_info_reply(
            "xlua",
            XEUS_LUA_VERSION,
            "lua",
            lua_version,
            "text/x-lua",
            ".lua"
        );
        result["banner"] = "xlua";
        return result;
    }

    nl::json interpreter::shutdown_request_impl(bool /*restart*/)
    {
        return xeus::create_shutdown_reply(false);
    }

    nl::json interpreter::interrupt_request_impl()
    {
        return xeus::create_interrupt_reply();
    }
}
