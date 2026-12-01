.. Copyright (c) 2017, Martin Renou, Johan Mabille, Sylvain Corlay, and
   Wolf Vollprecht

   Distributed under the terms of the BSD 3-Clause License.

   The full license is in the file LICENSE, distributed with this software.

Build and configuration
=======================

General Build Options
---------------------

``xeus-lua`` build supports the following options:

- ``XEUS_LUA_BUILD_SHARED``: Build the xeus-lua shared library. **Enabled by default**.
- ``XEUS_LUA_BUILD_STATIC``: Build the xeus-lua static library. **Disabled by default**.
- ``XEUS_LUA_BUILD_EXECUTABLE``: Build the ``xlua`` kernel executable. **Enabled by default**.
- ``XEUS_LUA_USE_LUAJIT``: Use LuaJIT instead of Lua. **Disabled by default**.

The ``xlua`` executable links with the shared library if it is built, otherwise
with the static library.

When building with emscripten, the static library is built and linked into the
WebAssembly kernel ``xlua.js`` / ``xlua.wasm``.
