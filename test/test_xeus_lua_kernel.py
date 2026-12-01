#############################################################################
# Copyright (c) 2021, Thorsten Beier                                        #
# Copyright (c) 2021, QuantStack                                            #
#                                                                           #
# Distributed under the terms of the BSD 3-Clause License.                  #
#                                                                           #
# The full license is in the file LICENSE, distributed with this software.  #
#############################################################################

import tempfile
import unittest
import jupyter_kernel_test
import pytest
import json




class XeusLuaTests(jupyter_kernel_test.KernelTests):

    kernel_name = "xlua"
    language_name = "lua"

    code_hello_world = "print('hello, world')"

    # code_page_something = "?print"

    completion_samples = [
        {'text': 'pri', 'matches': {'print'}},
        {'text': 're', 'matches': {'repeat', 'require', 'return'}}
    ]

    complete_code_samples = [
        "print('hello, world')",
        "function foo() function bar() end end",
        "1+1",
        "x = 1\nx",
        "x = 1\nx -- comment",
    ]
    incomplete_code_samples = [
        "function foo(",
        "1 +",
        "x = {",
        "for i=1,3 do",
        "print('a'",
        "s = [[ a long string",
    ]
    invalid_code_samples = ["x = = 2", "a!=b)"]


    code_snippets = [
        R"""{
            a = 1,
            b = 2,
        }
        """,
        "",
        "-- this is a comment",
        R"""function add(a, b)
            return a + b
        end
        add(1, 1)""",
        R"""1+1""",
        R"""a = [[
            this is a multiline string
        ]]"""
    ]

    code_ends_with_expr = [
       R"""function add(a, b)
            return a + b
        end
        add(1, 1)""",
        R"""1+1""",
        R"""-- this is a comment
        1+1""",
        R"""1+1
        -- this is a comment""",
        R"""-- this is a comment
        1+1
        -- this is another comment""",
    ]
    
    code_does_not_end_with_expr = [
       R"""function add(a, b)
            return a + b
        end
        blub = add(1, 1)""",
        R"""1+1""",
        R"""-- this is a comment
        a = 1+1""",
        R"""b = 1+1
        -- this is a comment""",
        R"""-- this is a comment
        b = 1+1
        -- this is another comment""",
    ]


    def execute_helper(self, code, timeout=15, **kwargs):
        # like the one of jupyter_kernel_test, which cannot validate comm messages
        msg_id = self.kc.execute(code=code, **kwargs)
        while True:
            reply = self.kc.get_shell_msg(timeout=timeout)
            if reply["parent_header"].get("msg_id") == msg_id:
                break
        output_msgs = []
        while True:
            msg = self.kc.get_iopub_msg(timeout=timeout)
            if msg["msg_type"] == "status":
                if msg["content"]["execution_state"] == "idle":
                    return reply, output_msgs
            elif msg["msg_type"] != "execute_input":
                output_msgs.append(msg)

    def assertNormalizedEqualStr(self, actual, expected):
        # remove newline at end
        if actual.endswith('\n'):
            actual = actual[:-1]
        if expected.endswith('\n'):
            expected = expected[:-1]
        self.assertEqual(actual, expected)

    def test_code_snippets(self):
        self.flush_channels()
        for code in self.code_snippets:
            for add_comment_begin in [True, False]:
                for add_comment_end in [True, False]:
                    code_to_run = code
                    if add_comment_begin:
                        code_to_run = "-- this is a comment\n" + code_to_run
                    if add_comment_end:
                        code_to_run = code_to_run + "\n-- this is another comment"
                    reply, output_msgs = self.execute_helper(code=code_to_run)
                    self.assertEqual(reply["content"]["status"], "ok")

    def test_code_ends_with_expr(self):
        self.flush_channels()
        for code in self.code_ends_with_expr:
            reply, output_msgs = self.execute_helper(code=code)
            self.assertEqual(reply["content"]["status"], "ok")
            self.assertEqual(output_msgs[0]['msg_type'], 'execute_result')
            self.assertNormalizedEqualStr(output_msgs[0]['content']['data']['text/plain'], '2')

    

    def test_code_does_not_end_with_expr(self):
        self.flush_channels()
        for code in self.code_does_not_end_with_expr:
            reply, output_msgs = self.execute_helper(code=code)
            self.assertEqual(reply["content"]["status"], "ok")

    def test_print_orignal(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper('ilua.config.printer = "print"\nprint("hello", "world")')
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')
        self.assertEqual(output_msgs[0]['content']['text'], 'hello\tworld\n')


    def test_lua_io_write(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="io.write('3')")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')
        self.assertEqual(output_msgs[0]['content']['text'], '3')
    
    def test_lua_to_stdout(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="io.stdout:write('hello')")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')
        self.assertEqual(output_msgs[0]['content']['text'], 'hello')            
    
    def test_lua_to_stdout_with_previous_redirect(self):
        self.flush_channels()
        code = R"""
            -- open a tempfile for writing
            local tmpfile = io.open("_xeus_lua_test_temp_output.txt", "w")

            -- redirect stdout to the tempfile
            io.output(tmpfile)

            -- use io.write to write to the tempfile
            io.write("This should go to the tempfile")

            -- close the tempfile
            tmpfile:close() 

            -- reset stdout to the default
            io.stdout:write("first hello\n")
            io.output(io.stdout)



            io.write("second hello\n")
            io.stdout:flush();
        """
        reply, output_msgs = self.execute_helper(code=code)

        # find first stream message 


        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')
        self.assertEqual(output_msgs[0]['content']['text'], 'first hello\n')

        self.assertEqual(output_msgs[1]['msg_type'], 'stream')
        self.assertEqual(output_msgs[1]['content']['name'], 'stdout')
        self.assertEqual(output_msgs[1]['content']['text'], 'second hello\n')

    def test_lua_write_to_stderr(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="io.stderr:write('error')")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['name'], 'stderr')
        self.assertEqual(output_msgs[0]['content']['text'], 'error')

    def test_lua_stderr(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code='a!=b)')
        self.assertEqual(output_msgs[0]['msg_type'], 'error')

    
    def test_last_value_printing(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="1+1")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'execute_result')
        self.assertNormalizedEqualStr(output_msgs[0]['content']['data']['text/plain'], '2')


    def test_last_value_printing_multiline(self):
        self.flush_channels()
        code = R"""
            function add(a, b)
                return a + b
            end
            add(1, 1)
        """
        reply, output_msgs = self.execute_helper(code=code)
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'execute_result')
        self.assertNormalizedEqualStr(output_msgs[0]['content']['data']['text/plain'], '2')
    

    def test_last_value_sees_locals(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="local a = 1\nlocal b = 2\na + b")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'execute_result')
        self.assertNormalizedEqualStr(output_msgs[0]['content']['data']['text/plain'], '3')

    def test_error_before_silenced_last_value(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="error('boom')\n1;")
        self.assertEqual(reply["content"]["status"], "error")

    def test_last_value_mime_bundle(self):
        cases = [
            dict(
                code=R"""ilua.display.plain_text("hello")""",
                expected_mime="text/plain",
                expected_data="hello"
            ),
            dict(
                code=R"""ilua.display.html("<b>hello</b>")""",
                expected_mime="text/html",
                expected_data="<b>hello</b>"
            ),
            dict(
                code=R"""ilua.display.markdown("**hello**")""",
                expected_mime="text/markdown",
                expected_data="**hello**"
            ),
            # latex
            dict(
                code=R"""ilua.display.latex("\\frac{1}{2}")""",
                expected_mime="text/latex",
                expected_data="\\frac{1}{2}"
            ),
            # json
            dict(
                code=R"""ilua.display.json({key="value"})""",
                expected_mime="application/json",
                expected_data={"key":"value"}
            ),
        ]
        for case in cases:
            self.flush_channels()
            reply, output_msgs = self.execute_helper(code=case["code"])
            self.assertEqual(reply["content"]["status"], "ok")
            self.assertEqual(output_msgs[0]['msg_type'], 'execute_result')
            d = output_msgs[0]['content']['data']
            
            self.assertEqual(output_msgs[0]['content']['data'][case["expected_mime"]], case["expected_data"])
        
    def test_output_stream_replacement_detail(self):
        self.flush_channels()
        code = R"""
            -- open a tempfile for writing
            local tmpfile = io.open("_xeus_lua_test_temp_output.txt", "w")
            -- redirect stdout to the tempfile
            io.output(tmpfile)
            -- use io.write to write to the tempfile
            io.write("This should go to the tempfile")
            -- close the tempfile
            tmpfile:close()


            -- reset stdout to the default
            io.stdout:write("redirect1")
            io.stdout:flush()
            io.output(io.stdout)
            io.write("redirect2")
        """

        reply, output_msgs = self.execute_helper(code=code)
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['text'], 'redirect1')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')

        self.assertEqual(output_msgs[1]['msg_type'], 'stream')
        self.assertEqual(output_msgs[1]['content']['text'], 'redirect2')
        self.assertEqual(output_msgs[1]['content']['name'], 'stdout')
        # read the content of the tempfile and check if it contains the expected text
        with open("_xeus_lua_test_temp_output.txt", "r") as f:
            content = f.read()
            self.assertEqual(content, "This should go to the tempfile")
        
        # delete the tempfile
        import os
        os.remove("_xeus_lua_test_temp_output.txt")
    
    def test_output_stream_replacement(self):
        self.flush_channels()
        code = R"""
            -- open a tempfile for writing
            local tmpfile = io.open("_xeus_lua_test_temp_output.txt", "w")
            -- redirect stdout to the tempfile
            io.output(tmpfile)
            -- use io.write to write to the tempfile
            io.write("This should go to the tempfile")
            -- close the tempfile
            tmpfile:close()

            -- reset stdout to the default
            io.output(io.stdout)
            io.write("This should go to the default stdout")
        """

        reply, output_msgs = self.execute_helper(code=code)

        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'stream')
        self.assertEqual(output_msgs[0]['content']['text'], 'This should go to the default stdout')
        self.assertEqual(output_msgs[0]['content']['name'], 'stdout')
        # read the content of the tempfile and check if it contains the expected text
        with open("_xeus_lua_test_temp_output.txt", "r") as f:
            content = f.read()
            self.assertEqual(content, "This should go to the tempfile")
        
        # delete the tempfile
        import os
        os.remove("_xeus_lua_test_temp_output.txt")
    
    # ------------------------------------------------------------------
    # last value printing
    # ------------------------------------------------------------------

    def last_value(self, code):
        """Run code, return (reply, text of the execute_result or None)."""
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code=code)
        results = [m for m in output_msgs if m["msg_type"] == "execute_result"]
        self.assertLessEqual(len(results), 1)
        text = results[0]["content"]["data"]["text/plain"].rstrip("\n") if results else None
        return reply, text

    def test_last_value_is_shown(self):
        cases = [
            ("1+1", "2"),
            ("  1+1  ", "2"),
            ("1+1 -- trailing comment", "2"),
            ("1+1\n\n\n", "2"),
            ("1+1\n-- comment\n\n-- another comment\n", "2"),
            ('"hello"', "hello"),
            ("true", "true"),
            ("not true", "false"),
            ("#'abc'", "3"),
            ("2^10 == 1024", "true"),
            ("'a' .. 'b'", "ab"),
            ("x = 3\nx * 2", "6"),
            ("x = 3\n\nx * 2", "6"),
            ("x = 3 -- comment\nx * 2 -- comment", "6"),
            ("local a = 1\nlocal b = 2\na + b", "3"),
            ("function f() return 7 end\nf()", "7"),
            ("function f()\n    return 7\nend\nf()", "7"),
            ("(function() return 9 end)()", "9"),
            ("math.max(1, 5)", "5"),
            # the expression spans several lines
            ("math.max(\n    1,\n    5\n)", "5"),
            ("x = 2\nx +\n3", "5"),
            ("x = 2\nmath.max(\n    x,\n    1\n)", "2"),
            ("t = {1, 2, 3}\n#t", "3"),
            ("t = {a = {b = 5}}\nt.a.b", "5"),
            ("s = 'abc'\ns:upper()", "ABC"),
            # blocks before the expression
            ("n = 0\nfor i = 1, 3 do\n    n = n + i\nend\nn", "6"),
            ("if true then\n    y = 1\nelse\n    y = 2\nend\ny", "1"),
            ("do\n    local z = 4\n    w = z\nend\nw", "4"),
            ("s = [[\nline\n]]\n#s", "5"),
        ]
        for code, expected in cases:
            with self.subTest(code=code):
                reply, text = self.last_value(code)
                self.assertEqual(reply["content"]["status"], "ok")
                self.assertEqual(text, expected)

    def test_last_value_table(self):
        reply, text = self.last_value("{\n    a = 1,\n    b = 2,\n}")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertIn("a = 1", text)
        self.assertIn("b = 2", text)

    def test_last_value_is_not_shown(self):
        cases = [
            "",
            "-- only a comment",
            "x = 1",
            "local y = 2",
            "x = 1\ny = 2",
            # a semicolon silences the value
            "1+1;",
            "x = 1\nx;",
            "x = 1\nx;  -- comment",
            # nil and no value at all
            "nil",
            "some_undefined_variable",
            "(function() end)()",
            "return 5",
            # statements
            "function g()\n    return 1\nend",
            "for i = 1, 3 do\n    x = i\nend",
            "if true then\n    x = 1\nend",
            "x = {\n    1,\n    2\n}",
            "while false do end",
            "ilua.config.printer = 'print'",
        ]
        for code in cases:
            with self.subTest(code=code):
                reply, text = self.last_value(code)
                self.assertEqual(reply["content"]["status"], "ok")
                self.assertIsNone(text)

    def test_last_value_does_not_cut_blocks_short(self):
        # the last line of each cell is the end of a block: the cell
        # has to run as it is, without a `return` inside of the block
        cases = [
            ("c = 0\nfor i = 1, 3 do\nc = c + 1 end", "c", "3"),
            ("t = {}\nfor i = 1, 3 do\ntable.insert(t, i) end", "#t", "3"),
            ("c = 0\nwhile c < 5 do\nc = c + 1 end", "c", "5"),
            ("function h()\nlocal a = 1\nreturn a + 1 end", "h()", "2"),
        ]
        for code, check, expected in cases:
            with self.subTest(code=code):
                reply, text = self.last_value(code)
                self.assertEqual(reply["content"]["status"], "ok")
                self.assertIsNone(text)
                reply, text = self.last_value(check)
                self.assertEqual(text, expected)

    def test_last_value_runs_code_once(self):
        reply, text = self.last_value("counter = 0")
        reply, text = self.last_value("counter = counter + 1\ncounter")
        self.assertEqual(text, "1")
        reply, text = self.last_value("counter")
        self.assertEqual(text, "1")

    def test_last_value_leaves_no_globals(self):
        self.last_value("x = 1\nx")
        code = R"""
            for name in pairs(_G) do
                assert(not name:find("xeus"), name)
            end
        """
        reply, text = self.last_value(code)
        self.assertEqual(reply["content"]["status"], "ok")

    def test_last_value_auto_print_off(self):
        reply, text = self.last_value("ilua.config.auto_print = false")
        reply, text = self.last_value("1+1")
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertIsNone(text)
        reply, text = self.last_value("ilua.config.auto_print = true")
        reply, text = self.last_value("1+1")
        self.assertEqual(text, "2")

    def test_last_value_print_and_value(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code='ilua.config.printer = "print"\nprint("a")\n1+1')
        self.assertEqual([m["msg_type"] for m in output_msgs], ["stream", "execute_result"])
        self.assertEqual(output_msgs[0]["content"]["text"], "a\n")
        self.assertEqual(output_msgs[1]["content"]["data"]["text/plain"].rstrip("\n"), "2")

    def test_last_value_execution_count(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="1+1")
        self.assertEqual(output_msgs[0]["content"]["execution_count"], reply["content"]["execution_count"])

    def test_errors(self):
        cases = [
            "error('boom')",
            "1 +",
            "x = = 2",
            "x = 1\nx x",
            "undefined_function()",
            "local t = nil\nt.x",
            "x = 1\nerror('boom')\nx",
        ]
        for code in cases:
            with self.subTest(code=code):
                self.flush_channels()
                reply, output_msgs = self.execute_helper(code=code)
                self.assertEqual(reply["content"]["status"], "error")
                self.assertEqual([m["msg_type"] for m in output_msgs], ["error"])

    def test_error_line_number(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="x = 1\n\nerror('boom')\nx")
        self.assertEqual(reply["content"]["status"], "error")
        self.assertIn("cell:3: boom", output_msgs[0]["content"]["evalue"])

    def test_error_does_not_contain_code(self):
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code="marker_variable = 1\nerror('boom')")
        self.assertNotIn("marker_variable", output_msgs[0]["content"]["evalue"])

    # ------------------------------------------------------------------
    # lua side checks: every snippet has to run without an error
    # ------------------------------------------------------------------

    def test_lua_asserts(self):
        snippets = [
            # json
            """
            local t = ilua.json.decode('{"a": [1, 2, {"b": true}], "c": null, "d": 1.5, "e": "s"}')
            assert(#t.a == 3 and t.a[1] == 1 and t.a[3].b == true)
            assert(t.c == nil and t.d == 1.5 and t.e == "s")
            """,
            """
            assert(ilua.json.encode({key = "value"}) == '{"key":"value"}')
            assert(ilua.json.encode("a\\"b") == '"a\\\\"b"')
            assert(ilua.json.encode(true) == "true")
            assert(#ilua.json.decode(ilua.json.encode({1, 2, 3})) == 3)
            """,
            """
            assert(not pcall(ilua.json.encode, {[1] = 1, x = 2, [{}] = 3}))
            local t = {}
            t.self = t
            assert(not pcall(ilua.json.encode, t))
            assert(not pcall(ilua.json.decode, "{not json"))
            """,
            # time
            """
            local t0 = ilua.time.now()
            ilua.time.sleep_ms(20)
            assert(ilua.time.time_delta_ms(t0, ilua.time.now()) >= 15)
            assert(ilua.time.duration_ms(function() end) >= 0)
            """,
            # scheduling
            """
            local iters = {}
            local d = ilua.time.duration_ms(function()
                ilua.time.scheduled_ms(3, 10, function(iter) iters[#iters + 1] = iter end)
            end)
            assert(#iters == 3 and iters[3] == 3)
            assert(d >= 25)
            ilua.time.scheduled_fps(2, 100, function() end)
            assert(time_begin == nil and delta == nil and dd == nil)
            """,
            # pprint works on nested data
            """
            assert(type(pprint.pprint_str({a = {b = {1, 2}}})) == "string")
            """,
            # the standard libraries are there
            """
            for _, name in ipairs({"string", "table", "math", "os", "io", "coroutine", "debug", "package"}) do
                assert(type(_G[name]) == "table", name)
            end
            if _VERSION ~= "Lua 5.1" then
                assert(utf8.len("héllo") == 5)
            end
            """,
            # selection widgets, titles, media
            """
            local labels = {}
            local buttons = ilua.widgets.togglebuttons({options = {"a", "b"}})
            buttons:register_observer(function(label) table.insert(labels, label) end)
            buttons.index = 1
            assert(labels[1] == "b")
            local slider = ilua.widgets.selectionslider({options = {"low", "high"}, index = 1})
            assert(slider:selected() == "high")
            local accordion = ilua.widgets.accordion({children = {buttons, slider}})
            accordion:set_title(2, "second")
            assert(accordion.titles[1] == "" and accordion.titles[2] == "second")
            local audio = ilua.widgets.audio()
            audio.value = "\\1\\2\\3"
            assert(#audio.value.data == 3)
            """,
            # widgets: state on the lua side
            """
            local s = ilua.widgets.slider({min = 0, max = 10, value = 3})
            assert(s.value == 3 and s.min == 0 and s.max == 10)
            s.value = 7
            assert(s.value == 7 and s:get("value") == 7)
            local seen = {}
            s:observe("value", function(value, key, widget)
                assert(key == "value" and widget == s)
                table.insert(seen, value)
            end)
            s:observe(function(value, key) table.insert(seen, key) end)
            s.value = 8
            s.description = "d"
            assert(seen[1] == 8 and seen[2] == "value" and seen[3] == "description")
            assert(type(s:id()) == "string" and tostring(s):find("FloatSliderModel"))
            s:close()
            """,
            """
            local a = ilua.widgets.button({description = "a"})
            local b = ilua.widgets.label({value = "b"})
            local box = ilua.widgets.hbox({children = {a}})
            assert(#box.children == 1)
            box:add(b)
            assert(#box.children == 2 and box.children[2] == b)
            local tab = ilua.widgets.tab({children = {a, b}, titles = {"A", "B"}})
            assert(#tab.titles == 2)
            """,
            """
            local d = ilua.widgets.dropdown({options = {"x", "y", "z"}})
            assert(d.index == 0 and d:selected() == "x")
            d.index = 2
            assert(d:selected() == "z")
            """,
            """
            assert(not pcall(ilua.widgets.anywidget, {count = 1}))
            local w = ilua.widgets.anywidget({esm = "export default {}", css = ".a {}", count = 1})
            assert(w._esm == "export default {}" and w._css == ".a {}" and w.count == 1)
            w.count = w.count + 1
            assert(w.count == 2)
            """,
            # comms
            """
            local c = ilua.comm.open("some_target", {a = 1})
            assert(type(c.id) == "string" and ilua.comm.detail.comms[c.id] == c)
            c:send({b = 2}, {meta = true}, {"binary\\0data"})
            c:close()
            assert(ilua.comm.detail.comms[c.id] == nil)
            assert(not pcall(function() c:send({}) end))
            """,
        ]
        for code in snippets:
            with self.subTest(code=code):
                self.flush_channels()
                reply, output_msgs = self.execute_helper(code=code)
                self.assertEqual(reply["content"]["status"], "ok", output_msgs)
                self.assertNotIn("error", [m["msg_type"] for m in output_msgs])

    # ------------------------------------------------------------------
    # comms
    # ------------------------------------------------------------------

    def run_lua(self, code):
        """Run code that has to succeed, return the iopub messages."""
        self.flush_channels()
        reply, output_msgs = self.execute_helper(code=code)
        self.assertEqual(reply["content"]["status"], "ok", output_msgs)
        return reply, output_msgs

    def shell_request(self, msg_type, content, buffers=None):
        """Send a message on the shell channel, return the iopub messages it caused."""
        self.flush_channels()
        msg = self.kc.session.msg(msg_type, content)
        self.kc.session.send(self.kc.shell_channel.socket, msg, buffers=buffers)
        output_msgs = []
        while True:
            reply = self.kc.get_iopub_msg(timeout=10)
            if reply["msg_type"] == "status":
                if reply["content"]["execution_state"] == "idle":
                    return output_msgs
            else:
                output_msgs.append(reply)

    def comm_msg(self, comm_id, data, buffers=None):
        return self.shell_request("comm_msg", {"comm_id": comm_id, "data": data}, buffers)

    def comm_opens(self, output_msgs):
        return [m for m in output_msgs if m["msg_type"] == "comm_open"]

    def test_comm_open_from_kernel(self):
        code = R"""
            test_comm = ilua.comm.open("test_target", {a = 1, list = {1, 2}, nested = {x = "y"}}, {m = true})
            test_comm:send({b = 2.5})
            test_comm:send({with_buffers = true}, {}, {"\1\2\3", "abc"})
        """
        reply, output_msgs = self.run_lua(code)
        self.assertEqual([m["msg_type"] for m in output_msgs], ["comm_open", "comm_msg", "comm_msg"])
        comm_open = output_msgs[0]
        self.assertEqual(comm_open["content"]["target_name"], "test_target")
        self.assertEqual(comm_open["content"]["data"], {"a": 1, "list": [1, 2], "nested": {"x": "y"}})
        self.assertEqual(comm_open["metadata"], {"m": True})
        comm_id = comm_open["content"]["comm_id"]
        self.assertEqual(output_msgs[1]["content"], {"comm_id": comm_id, "data": {"b": 2.5}})
        self.assertEqual([bytes(b) for b in output_msgs[2]["buffers"]], [b"\x01\x02\x03", b"abc"])

        # messages from the frontend reach the handler
        self.run_lua("""
            test_comm:on_msg(function(data, metadata, buffers)
                test_comm:send({echo = data, n_buffers = #buffers, first = buffers[1]})
            end)
        """)
        output_msgs = self.comm_msg(comm_id, {"hello": [1, {"a": None}]}, buffers=[b"xyz"])
        self.assertEqual(len(output_msgs), 1)
        self.assertEqual(
            output_msgs[0]["content"]["data"],
            {"echo": {"hello": [1, {}]}, "n_buffers": 1, "first": "xyz"},
        )

        # closing from the kernel
        reply, output_msgs = self.run_lua("test_comm:close({bye = true})")
        self.assertEqual(output_msgs[0]["msg_type"], "comm_close")
        self.assertEqual(output_msgs[0]["content"], {"comm_id": comm_id, "data": {"bye": True}})

    def test_comm_open_from_frontend(self):
        self.run_lua("""
            ilua.comm.register_target("echo_target", function(comm, data, metadata, buffers)
                comm:send({opened_with = data})
                comm:on_msg(function(data) comm:send({echo = data}) end)
                comm:on_close(function(data) frontend_closed = true end)
            end)
        """)
        comm_id = "frontend-comm-1"
        output_msgs = self.shell_request(
            "comm_open", {"comm_id": comm_id, "target_name": "echo_target", "data": {"x": 1}}
        )
        self.assertEqual(len(output_msgs), 1)
        self.assertEqual(output_msgs[0]["content"], {"comm_id": comm_id, "data": {"opened_with": {"x": 1}}})

        output_msgs = self.comm_msg(comm_id, {"y": "z"})
        self.assertEqual(output_msgs[0]["content"]["data"], {"echo": {"y": "z"}})

        self.shell_request("comm_close", {"comm_id": comm_id, "data": {}})
        reply, text = self.last_value("frontend_closed")
        self.assertEqual(text, "true")

    def test_comm_handler_error_is_reported(self):
        reply, output_msgs = self.run_lua("""
            failing_comm = ilua.comm.open("failing_target", {})
            failing_comm:on_msg(function() error("handler failed") end)
        """)
        comm_id = output_msgs[0]["content"]["comm_id"]
        output_msgs = self.comm_msg(comm_id, {})
        self.assertEqual(output_msgs[0]["msg_type"], "stream")
        self.assertEqual(output_msgs[0]["content"]["name"], "stderr")
        self.assertIn("handler failed", output_msgs[0]["content"]["text"])
        # the kernel is still alive
        reply, text = self.last_value("1+1")
        self.assertEqual(text, "2")

    def test_comm_info(self):
        reply, output_msgs = self.run_lua('info_comm = ilua.comm.open("info_target", {})')
        comm_id = output_msgs[0]["content"]["comm_id"]
        self.flush_channels()
        msg_id = self.kc.comm_info(target_name="info_target")
        reply = self.kc.get_shell_msg(timeout=10)
        self.assertEqual(reply["content"]["comms"], {comm_id: {"target_name": "info_target"}})

    # ------------------------------------------------------------------
    # widgets
    # ------------------------------------------------------------------

    def create_widget(self, code):
        """Run code that creates widgets, return the comm_open of the last one."""
        reply, output_msgs = self.run_lua(code)
        comm_open = self.comm_opens(output_msgs)[-1]
        self.assertEqual(comm_open["content"]["target_name"], "jupyter.widget")
        self.assertEqual(comm_open["metadata"], {"version": "2.1.0"})
        return comm_open

    def test_widget_open(self):
        reply, output_msgs = self.run_lua("w_slider = ilua.widgets.slider({value = 3, max = 10})")
        opens = self.comm_opens(output_msgs)
        states = [m["content"]["data"]["state"] for m in opens]
        self.assertEqual(
            [s["_model_name"] for s in states], ["SliderStyleModel", "LayoutModel", "FloatSliderModel"]
        )
        slider = states[-1]
        self.assertEqual(slider["_model_module"], "@jupyter-widgets/controls")
        self.assertEqual(slider["_model_module_version"], "2.0.0")
        self.assertEqual(slider["_view_name"], "FloatSliderView")
        self.assertEqual(slider["value"], 3)
        self.assertEqual(slider["max"], 10)
        # other widgets are referenced by their model id
        self.assertEqual(slider["style"], "IPY_MODEL_" + opens[0]["content"]["comm_id"])
        self.assertEqual(slider["layout"], "IPY_MODEL_" + opens[1]["content"]["comm_id"])
        self.assertEqual(opens[-1]["content"]["data"]["buffer_paths"], [])
        self.assertEqual(states[1]["_model_module"], "@jupyter-widgets/base")
        self.assertEqual(states[0]["_view_name"], "StyleView")

    def test_widget_state_sync(self):
        comm_open = self.create_widget("""
            w_sync = ilua.widgets.slider({value = 3})
            ilua.config.printer = "print"
            w_sync:observe("value", function(value) print("observed", value) end)
        """)
        comm_id = comm_open["content"]["comm_id"]

        # kernel -> frontend
        reply, output_msgs = self.run_lua("w_sync.value = 7")
        updates = [m for m in output_msgs if m["msg_type"] == "comm_msg"]
        self.assertEqual(len(updates), 1)
        self.assertEqual(
            updates[0]["content"],
            {"comm_id": comm_id, "data": {"method": "update", "state": {"value": 7}, "buffer_paths": []}},
        )

        # frontend -> kernel
        output_msgs = self.comm_msg(comm_id, {"method": "update", "state": {"value": 5}, "buffer_paths": []})
        self.assertEqual(output_msgs[0]["msg_type"], "stream")
        self.assertEqual(output_msgs[0]["content"]["text"], "observed\t5\n")
        reply, text = self.last_value("w_sync.value")
        self.assertEqual(text, "5")

        # the frontend asks for the whole state
        output_msgs = self.comm_msg(comm_id, {"method": "request_state"})
        data = output_msgs[0]["content"]["data"]
        self.assertEqual(data["method"], "update")
        self.assertEqual(data["state"]["value"], 5)
        self.assertEqual(data["state"]["_model_name"], "FloatSliderModel")

    def test_widget_custom_messages(self):
        comm_open = self.create_widget("""
            ilua.config.printer = "print"
            w_button = ilua.widgets.button({description = "click me"})
            w_button:on_click(function(button) print("clicked", button.description) end)
            w_button:on_msg(function(content, buffers) print("message", content.event, #buffers) end)
        """)
        comm_id = comm_open["content"]["comm_id"]
        self.assertEqual(comm_open["content"]["data"]["state"]["description"], "click me")

        output_msgs = self.comm_msg(comm_id, {"method": "custom", "content": {"event": "click"}})
        text = "".join(m["content"]["text"] for m in output_msgs)
        self.assertEqual(text, "clicked\tclick me\nmessage\tclick\t0\n")

        # other events do not trigger on_click
        output_msgs = self.comm_msg(comm_id, {"method": "custom", "content": {"event": "other"}}, buffers=[b"b"])
        text = "".join(m["content"]["text"] for m in output_msgs)
        self.assertEqual(text, "message\tother\t1\n")

        # kernel -> frontend
        reply, output_msgs = self.run_lua('w_button:send({hello = "frontend"}, {"\\1\\2"})')
        self.assertEqual(
            output_msgs[0]["content"]["data"], {"method": "custom", "content": {"hello": "frontend"}}
        )
        self.assertEqual([bytes(b) for b in output_msgs[0]["buffers"]], [b"\x01\x02"])

    def test_widget_display(self):
        comm_open = self.create_widget("w_display = ilua.widgets.label({value = 'text'})")
        comm_id = comm_open["content"]["comm_id"]
        view = {"version_major": 2, "version_minor": 0, "model_id": comm_id}
        mime = "application/vnd.jupyter.widget-view+json"

        # as last value of a cell
        reply, output_msgs = self.run_lua("w_display")
        self.assertEqual(output_msgs[0]["msg_type"], "execute_result")
        self.assertEqual(output_msgs[0]["content"]["data"][mime], view)
        self.assertIn("LabelModel", output_msgs[0]["content"]["data"]["text/plain"])

        # explicitly
        for code in ["w_display:display()", "ilua.display.display(w_display)"]:
            reply, output_msgs = self.run_lua(code)
            self.assertEqual(output_msgs[0]["msg_type"], "display_data")
            self.assertEqual(output_msgs[0]["content"]["data"][mime], view)

    def test_widget_binary_state(self):
        comm_open = self.create_widget('w_image = ilua.widgets.image({value = "\\137PNG\\0\\1", format = "png"})')
        data = comm_open["content"]["data"]
        self.assertEqual(data["buffer_paths"], [["value"]])
        self.assertNotIn("value", data["state"])
        self.assertEqual(data["state"]["format"], "png")
        self.assertEqual([bytes(b) for b in comm_open["buffers"]], [b"\x89PNG\x00\x01"])

        # binary values from the frontend
        comm_id = comm_open["content"]["comm_id"]
        self.comm_msg(
            comm_id, {"method": "update", "state": {}, "buffer_paths": [["value"]]}, buffers=[b"\x00\xff"]
        )
        reply, text = self.last_value("#w_image.value.data")
        self.assertEqual(text, "2")

    def test_widget_containers_and_links(self):
        reply, output_msgs = self.run_lua("""
            w_a = ilua.widgets.slider()
            w_b = ilua.widgets.slider()
            w_empty = ilua.widgets.vbox()
            w_box = ilua.widgets.hbox({children = {w_a}})
            w_link = ilua.widgets.link(w_a, "value", w_b, "value")
        """)
        opens = {m["content"]["data"]["state"]["_model_name"]: m for m in self.comm_opens(output_msgs)}
        a = "IPY_MODEL_" + opens["FloatSliderModel"]["content"]["comm_id"]
        self.assertEqual(opens["VBoxModel"]["content"]["data"]["state"]["children"], [])
        children = opens["HBoxModel"]["content"]["data"]["state"]["children"]
        self.assertEqual(len(children), 1)
        self.assertTrue(children[0].startswith("IPY_MODEL_"))
        link = opens["LinkModel"]["content"]["data"]["state"]
        self.assertEqual(link["target"], [a, "value"])
        self.assertNotIn("_view_name", link)
        self.assertNotIn("layout", link)

        reply, output_msgs = self.run_lua("w_box:add(w_b)")
        children = output_msgs[0]["content"]["data"]["state"]["children"]
        self.assertEqual(len(children), 2)
        self.assertEqual(children[1], a)

    def test_widget_output_capture(self):
        comm_open = self.create_widget("w_output = ilua.widgets.output()")
        state = comm_open["content"]["data"]["state"]
        self.assertEqual(state["_model_module"], "@jupyter-widgets/output")
        self.assertEqual(state["msg_id"], "")

        reply, output_msgs = self.run_lua("w_output:captured(function() end)")
        msg_ids = [m["content"]["data"]["state"]["msg_id"] for m in output_msgs]
        self.assertEqual(msg_ids, [reply["parent_header"]["msg_id"], ""])

    def test_widget_close(self):
        comm_open = self.create_widget("w_closed = ilua.widgets.label()")
        comm_id = comm_open["content"]["comm_id"]
        reply, output_msgs = self.run_lua("w_closed:close()")
        self.assertEqual(output_msgs[0]["msg_type"], "comm_close")
        self.assertEqual(output_msgs[0]["content"]["comm_id"], comm_id)

    def test_widget_control_target(self):
        comm_open = self.create_widget('w_control = ilua.widgets.image({value = "\\1\\2", format = "gif"})')
        widget_id = comm_open["content"]["comm_id"]

        control_id = "control-comm-1"
        output_msgs = self.shell_request(
            "comm_open", {"comm_id": control_id, "target_name": "jupyter.widget.control", "data": {}}
        )
        self.assertEqual(output_msgs, [])
        output_msgs = self.comm_msg(control_id, {"method": "request_states"})
        self.assertEqual(len(output_msgs), 1)
        data = output_msgs[0]["content"]["data"]
        self.assertEqual(data["method"], "update_states")
        self.assertEqual(output_msgs[0]["metadata"], {"version": "2.1.0"})
        entry = data["states"][widget_id]
        self.assertEqual(entry["model_name"], "ImageModel")
        self.assertEqual(entry["model_module"], "@jupyter-widgets/controls")
        self.assertEqual(entry["model_module_version"], "2.0.0")
        self.assertEqual(entry["state"]["format"], "gif")
        # every binary value has its buffer
        self.assertEqual(len(data["buffer_paths"]), len(output_msgs[0]["buffers"]))
        index = data["buffer_paths"].index([widget_id, "state", "value"])
        self.assertEqual(bytes(output_msgs[0]["buffers"][index]), b"\x01\x02")

    def test_anywidget(self):
        comm_open = self.create_widget("""
            ilua.config.printer = "print"
            w_any = ilua.widgets.anywidget({
                esm = "export default { render({ model, el }) {} }",
                css = ".counter { color: red; }",
                count = 1,
            })
            w_any:observe("count", function(value) print("count", value) end)
            w_any:on_msg(function(content) w_any:send({answer = content.question .. "!"}) end)
        """)
        state = comm_open["content"]["data"]["state"]
        self.assertEqual(state["_model_name"], "AnyModel")
        self.assertEqual(state["_model_module"], "anywidget")
        self.assertEqual(state["_view_name"], "AnyView")
        self.assertEqual(state["_view_module"], "anywidget")
        self.assertEqual(state["_model_module_version"], state["_view_module_version"])
        self.assertEqual(state["_esm"], "export default { render({ model, el }) {} }")
        self.assertEqual(state["_css"], ".counter { color: red; }")
        self.assertEqual(state["count"], 1)
        self.assertTrue(state["layout"].startswith("IPY_MODEL_"))

        comm_id = comm_open["content"]["comm_id"]
        output_msgs = self.comm_msg(comm_id, {"method": "update", "state": {"count": 2}, "buffer_paths": []})
        self.assertEqual(output_msgs[0]["content"]["text"], "count\t2\n")

        output_msgs = self.comm_msg(comm_id, {"method": "custom", "content": {"question": "why"}})
        self.assertEqual(
            output_msgs[0]["content"]["data"], {"method": "custom", "content": {"answer": "why!"}}
        )

    def test_display_data_empty_metadata(self):
        self.flush_channels()
        code = R"""ilua.display.display_data(ilua.display.html('<b>bold</b>'), {}, {})"""
        reply, output_msgs = self.execute_helper(code=code)
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'display_data')
        self.assertEqual(output_msgs[0]['content']['metadata'], {})

    def test_display_data_metadata(self):
        self.flush_channels()
        code = R"""ilua.display.display_data(ilua.display.html('<b>bold</b>'), {display_id = "id1"}, {})"""
        reply, output_msgs = self.execute_helper(code=code)
        self.assertEqual(reply["content"]["status"], "ok")
        self.assertEqual(output_msgs[0]['msg_type'], 'display_data')
        self.assertEqual(output_msgs[0]['content']['metadata'], {"display_id": "id1"})

        

if __name__ == '__main__':
    unittest.main()
