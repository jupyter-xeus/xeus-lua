/***************************************************************************
* Copyright (c) 2021, Thorsten Beier                                       *
* Copyright (c) 2021, QuantStack                                           *
*                                                                          *
* Distributed under the terms of the BSD 3-Clause License.                 *
*                                                                          *
* The full license is in the file LICENSE, distributed with this software. *
****************************************************************************/

// Jupyter widgets in pure lua on top of `ilua.comm`: `ilua.widgets`
//
//   -- anywidget: the frontend code comes from the kernel
//   local w = ilua.widgets.anywidget({esm = "export default { render({model, el}) {...} }", count = 0})
//
//   -- the standard ipywidgets controls
//   local s = ilua.widgets.slider({min = 0, max = 10, value = 3})
//
//   w.count = 5                                    -- synced to the frontend
//   w:observe("count", function(value) ... end)    -- changes from the frontend
//   w:send({some = "message"})                     -- custom messages
//   w:on_msg(function(content, buffers) ... end)
//   w:display()                                    -- or make it the last value of a cell

#include <stdexcept>
#include <string>

#include "sol/sol.hpp"

namespace xlua
{

namespace
{
    // the widget base and anywidget
    const char* const widget_script = R""""(
local widgets = ilua.widgets
local json_array = ilua.json.array

local PROTOCOL_VERSION = "2.1.0"
local BASE = "@jupyter-widgets/base"

-- accepted versions of the anywidget frontend extension (a semver range)
widgets.anywidget_version = "*"

-- all open widgets: model id -> widget
local registry = {}

-- binary values are sent as buffers instead of json: widgets.bytes(some_string)
local bytes_mt = {}
function widgets.bytes(data)
    return setmetatable({data = data}, bytes_mt)
end
local function is_bytes(value)
    return getmetatable(value) == bytes_mt
end

local function is_widget(value)
    return type(value) == "table" and rawget(value, "_model_id") ~= nil
end

-- widgets inside of a state are sent as reference to their model
local function serialize(value)
    if type(value) ~= "table" or is_bytes(value) then
        return value
    elseif is_widget(value) then
        return "IPY_MODEL_" .. value._model_id
    end
    local result = setmetatable({}, getmetatable(value))
    for k, v in pairs(value) do
        result[k] = serialize(v)
    end
    return result
end

-- split a state into the json part and the binary buffers
local function pack_state(state)
    local packed, paths, buffers = {}, json_array(), {}
    for k, v in pairs(state) do
        v = serialize(v)
        if is_bytes(v) then
            paths[#paths + 1] = {k}
            buffers[#buffers + 1] = v.data
        else
            packed[k] = v
        end
    end
    return packed, paths, buffers
end

local Widget = {}

local widget_mt = {
    -- methods first, then the state: `slider.value`
    __index = function(self, key)
        local method = Widget[key]
        if method ~= nil then
            return method
        end
        return rawget(self, "_state")[key]
    end,
    -- `slider.value = 3` updates the state, functions become methods of this widget
    __newindex = function(self, key, value)
        if type(value) == "function" then
            rawset(self, key, value)
        else
            self:set(key, value)
        end
    end,
    __tostring = function(self)
        return string.format("%s(%s)", rawget(self, "_state")._model_name, self._model_id)
    end
}

-- Create a widget from its full state. The state has to contain
-- _model_name, _model_module, _model_module_version and, for
-- widgets that can be displayed, _view_name, _view_module, _view_module_version.
function widgets.widget(state)
    local self = setmetatable({}, widget_mt)
    rawset(self, "_state", state)
    rawset(self, "_observers", {})
    rawset(self, "_msg_handlers", {})

    local packed, paths, buffers = pack_state(state)
    local comm = ilua.comm.open("jupyter.widget",
        {state = packed, buffer_paths = paths}, {version = PROTOCOL_VERSION}, buffers)
    rawset(self, "_comm", comm)
    rawset(self, "_model_id", comm.id)
    registry[comm.id] = self

    comm:on_msg(function(data, metadata, buffers)
        self:_handle_msg(data, buffers)
    end)
    comm:on_close(function()
        registry[self._model_id] = nil
    end)
    return self
end

function Widget:id()
    return self._model_id
end

function Widget:get(key)
    return self._state[key]
end

function Widget:set(key, value)
    self._state[key] = value
    local packed, paths, buffers = pack_state({[key] = value})
    self._comm:send({method = "update", state = packed, buffer_paths = paths}, {}, buffers)
    self:_notify(key, value)
end

function Widget:_notify(key, value)
    for _, observer in ipairs(self._observers) do
        if observer.key == nil or observer.key == key then
            observer.callback(value, key, self)
        end
    end
end

-- observe(callback) or observe(key, callback): callback(value, key, widget)
function Widget:observe(key, callback)
    if callback == nil then
        key, callback = nil, key
    end
    table.insert(self._observers, {key = key, callback = callback})
end

-- changes of `value`
function Widget:register_observer(callback)
    self:observe("value", callback)
end

-- custom messages from the frontend: callback(content, buffers, widget)
function Widget:on_msg(callback)
    table.insert(self._msg_handlers, callback)
end

-- send a custom message to the frontend
function Widget:send(content, buffers)
    self._comm:send({method = "custom", content = content}, {}, buffers or {})
end

function Widget:_send_state()
    local packed, paths, buffers = pack_state(self._state)
    self._comm:send({method = "update", state = packed, buffer_paths = paths}, {}, buffers)
end

function Widget:_handle_msg(data, buffers)
    if data.method == "update" then
        local state = data.state or {}
        for i, path in ipairs(data.buffer_paths or {}) do
            if #path == 1 then
                state[path[1]] = widgets.bytes(buffers[i])
            end
        end
        for key, value in pairs(state) do
            self._state[key] = value
        end
        for key, value in pairs(state) do
            self:_notify(key, value)
        end
    elseif data.method == "request_state" then
        self:_send_state()
    elseif data.method == "custom" then
        for _, handler in ipairs(self._msg_handlers) do
            handler(data.content, buffers, self)
        end
    end
end

function Widget:mime_bundle_repr()
    return {
        ["text/plain"] = tostring(self),
        ["application/vnd.jupyter.widget-view+json"] = {
            version_major = 2, version_minor = 0, model_id = self._model_id
        }
    }
end

function Widget:display()
    ilua.display.display(self)
end

function Widget:close()
    registry[self._model_id] = nil
    self._comm:close()
end

local function merge(...)
    local result = {}
    for _, t in ipairs({...}) do
        for k, v in pairs(t) do
            result[k] = v
        end
    end
    return result
end
widgets.detail = {merge = merge}

function widgets.layout(state)
    return widgets.widget(merge({
        _model_name = "LayoutModel", _model_module = BASE, _model_module_version = "2.0.0",
        _view_name = "LayoutView", _view_module = BASE, _view_module_version = "2.0.0"
    }, state or {}))
end

-- a widget that can be displayed, it has a layout
function widgets.dom_widget(state)
    state.layout = state.layout or widgets.layout()
    return widgets.widget(state)
end

-- anywidget: `esm` is the javascript module of the widget, `css` its optional
-- stylesheet, every other option is part of the synced state
function widgets.anywidget(options)
    local state = {
        _model_name = "AnyModel", _model_module = "anywidget",
        _model_module_version = widgets.anywidget_version,
        _view_name = "AnyView", _view_module = "anywidget",
        _view_module_version = widgets.anywidget_version
    }
    for key, value in pairs(options or {}) do
        if key == "esm" or key == "css" then
            key = "_" .. key
        end
        state[key] = value
    end
    if state._esm == nil then
        error("anywidget needs the javascript module of the widget: {esm = ...}")
    end
    return widgets.dom_widget(state)
end

-- the frontend opens comms on this target to restore widgets
ilua.comm.register_target("jupyter.widget", function() end)

-- the frontend asks for the state of all widgets at once
ilua.comm.register_target("jupyter.widget.control", function(comm)
    comm:on_msg(function(data)
        if data.method ~= "request_states" then
            return
        end
        local states, paths, buffers = {}, json_array(), {}
        for id, widget in pairs(registry) do
            local packed, widget_paths, widget_buffers = pack_state(widget._state)
            states[id] = {
                model_name = packed._model_name,
                model_module = packed._model_module,
                model_module_version = packed._model_module_version,
                state = packed
            }
            for i, path in ipairs(widget_paths) do
                paths[#paths + 1] = {id, "state", path[1]}
                buffers[#buffers + 1] = widget_buffers[i]
            end
        end
        comm:send({method = "update_states", states = states, buffer_paths = paths},
            {version = PROTOCOL_VERSION}, buffers)
    end)
end)
    )"""";

    // the ipywidgets controls
    const char* const controls_script = R""""(
local widgets = ilua.widgets
local json_array = ilua.json.array
local merge = widgets.detail.merge

local BASE = "@jupyter-widgets/base"
local CONTROLS = "@jupyter-widgets/controls"
local VERSION = "2.0.0"

local function model(name, view, module, version)
    return {
        _model_name = name .. "Model", _model_module = module or CONTROLS,
        _model_module_version = version or VERSION,
        _view_name = view and (view .. "View"), _view_module = view and (module or CONTROLS),
        _view_module_version = view and (version or VERSION)
    }
end

local function style(name)
    local state = model(name)
    state._view_name, state._view_module, state._view_module_version = "StyleView", BASE, VERSION
    return widgets.widget(state)
end

-- Define a control: ilua.widgets.<name>(options)
--   style:    name of the style model, if the control has one
--   defaults: default state
--   setup:    function(widget) to add methods
local function control(name, model_name, style_name, defaults, setup)
    widgets[name] = function(options)
        local state = merge(model(model_name, model_name), defaults or {}, options or {})
        if style_name and state.style == nil then
            state.style = style(style_name)
        end
        local widget = widgets.dom_widget(state)
        if setup then
            setup(widget)
        end
        return widget
    end
end

-- on_<event>(callback) for events the frontend sends as custom message
local function on_event(event)
    return function(self, callback)
        self:on_msg(function(content)
            if content.event == event then
                callback(self)
            end
        end)
    end
end

-- binary values can be given as plain strings
local function media_control(name, model_name, defaults)
    widgets[name] = function(options)
        local state = merge(model(model_name, model_name), defaults, options or {})
        if type(state.value) == "string" then
            state.value = widgets.bytes(state.value)
        end
        local widget = widgets.dom_widget(state)
        local set = widget.set
        widget.set = function(self, key, value)
            if key == "value" and type(value) == "string" then
                value = widgets.bytes(value)
            end
            set(self, key, value)
        end
        return widget
    end
end

-- containers: children are widgets, add(...) appends more
local function container(widget)
    widget.add = function(self, ...)
        local children = json_array()
        for _, child in ipairs(self.children) do
            children[#children + 1] = child
        end
        for _, child in ipairs({...}) do
            children[#children + 1] = child
        end
        self.children = children
    end
end
local function container_defaults()
    return {children = json_array()}
end

control("button", "Button", "ButtonStyle", {description = "", disabled = false}, function(widget)
    widget.on_click = on_event("click")
end)

control("slider", "FloatSlider", "SliderStyle", {value = 0, min = 0, max = 100, step = 1, description = ""})
control("int_slider", "IntSlider", "SliderStyle", {value = 0, min = 0, max = 100, step = 1, description = ""})
control("progress", "FloatProgress", "ProgressStyle", {value = 0, min = 0, max = 100, description = ""})
widgets.progress = (function(create)
    return function(options)
        -- the view of the progress bar is not named after its model
        return create(merge({_view_name = "ProgressView"}, options or {}))
    end
end)(widgets.progress)
control("play", "Play", "DescriptionStyle", {value = 0, min = 0, max = 100, step = 1, interval = 100})

control("checkbox", "Checkbox", "CheckboxStyle", {value = false, description = ""})
control("togglebutton", "ToggleButton", "ToggleButtonStyle", {value = false, description = ""})
control("valid", "Valid", "DescriptionStyle", {value = false, description = ""})

control("text", "Text", "TextStyle", {value = "", description = ""}, function(widget)
    widget.on_submit = on_event("submit")
end)
control("textarea", "Textarea", "TextStyle", {value = "", description = ""})
control("password", "Password", "TextStyle", {value = "", description = ""})
control("label", "Label", "LabelStyle", {value = ""})
control("html", "HTML", "HTMLStyle", {value = ""})
control("color_picker", "ColorPicker", "DescriptionStyle", {value = "black", description = ""})

-- Selection widgets: `options` are the labels, `index` is the selected one
-- (starting at 0, as in the widget protocol). selected() is the selected label,
-- register_observer(callback) calls callback(label) when the selection changes.
local function selection(widget)
    widget.selected = function(self)
        return self.index and self._options_labels[self.index + 1]
    end
    widget.register_observer = function(self, callback)
        self:observe("index", function() callback(self:selected()) end)
    end
end
local function selection_control(name, model_name, style_name)
    control(name, model_name, style_name, {description = ""}, selection)
    local create = widgets[name]
    widgets[name] = function(options)
        options = merge(options or {})
        options._options_labels = json_array(options.options or options._options_labels or {})
        options.options = nil
        if options.index == nil and #options._options_labels > 0 then
            options.index = 0
        end
        return create(options)
    end
end
selection_control("dropdown", "Dropdown", "DescriptionStyle")
selection_control("selectionslider", "SelectionSlider", "SliderStyle")
selection_control("togglebuttons", "ToggleButtons", "ToggleButtonsStyle")

media_control("image", "Image", {format = "png"})
media_control("audio", "Audio", {format = "mp3"})
media_control("video", "Video", {format = "mp4"})

control("hbox", "HBox", nil, nil, container)
control("vbox", "VBox", nil, nil, container)
control("tab", "Tab", nil, nil, container)
control("accordion", "Accordion", nil, nil, container)
for _, name in ipairs({"hbox", "vbox", "tab", "accordion"}) do
    local create = widgets[name]
    widgets[name] = function(options)
        options = merge(options or {})
        options.children = json_array(options.children or {})
        options.titles = json_array(options.titles or {})
        local widget = create(options)
        -- title of the i-th child (starting at 1)
        widget.set_title = function(self, i, title)
            local titles = json_array()
            for k = 1, math.max(i, #self.titles) do
                titles[k] = self.titles[k] or ""
            end
            titles[i] = title
            self.titles = titles
        end
        return widget
    end
end

-- everything printed while the output widget captures goes into the widget
widgets.output = function(options)
    local state = merge(model("Output", "Output", "@jupyter-widgets/output", "1.0.0"),
        {msg_id = "", outputs = json_array()}, options or {})
    local widget = widgets.dom_widget(state)
    widget.capture = function(self)
        self.msg_id = ilua.comm.detail.__parent_msg_id()
    end
    widget.release = function(self)
        self.msg_id = ""
    end
    widget.captured = function(self, callback)
        self:capture()
        local ok, err = pcall(callback)
        self:release()
        if not ok then
            error(err, 0)
        end
    end
    return widget
end

-- keep a property of two widgets in sync in the frontend
local function link(model_name)
    return function(source, source_key, target, target_key)
        return widgets.widget(merge(model(model_name), {
            source = {source, source_key}, target = {target, target_key}
        }))
    end
end
widgets.link = link("Link")
widgets.directional_link = link("DirectionalLink")
    )"""";

    void run(sol::state_view& lua, const char* script, const char* name)
    {
        sol::protected_function_result result = lua.safe_script(script, &sol::script_pass_on_error);
        if (!result.valid())
        {
            sol::error err = result;
            throw std::runtime_error(std::string("failed to set up ") + name + ": " + err.what());
        }
    }
}

void setup_widgets(sol::state_view& lua)
{
    run(lua, widget_script, "ilua.widgets");
    run(lua, controls_script, "ilua.widgets controls");
}

}
