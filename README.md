# ![xeus-lua](docs/source/xeus-lua.svg)

[![Build Status](https://github.com/jupyter-xeus/xeus-lua/actions/workflows/main.yml/badge.svg)](https://github.com/jupyter-xeus/xeus-lua/actions/workflows/main.yml)
[![Documentation Status](http://readthedocs.org/projects/xeus-lua/badge/?version=latest)](https://xeus-lua.readthedocs.io/en/latest/?badge=latest)
[![Binder](https://mybinder.org/badge_logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-lua/main?urlpath=/lab/tree/notebooks/game_of_life.ipynb)
[![Zulip](https://img.shields.io/badge/social_chat-zulip-blue.svg)](https://jupyter.zulipchat.com/#narrow/channel/539737-Jupyter-Kernels)

`xeus-lua` is a Jupyter kernel for Lua based on the native implementation of the
Jupyter protocol [xeus](https://github.com/jupyter-xeus/xeus).

## Installation

xeus-lua has  been packaged for the mamba (or conda) package manager.
To ensure that the installation works, it is preferable to install `xeus-lua` in a
fresh environment. It is also needed to use a
[miniforge](https://github.com/conda-forge/miniforge#mambaforge) or
[miniconda](https://conda.io/miniconda.html) installation because with the full
[anaconda](https://www.anaconda.com/) you may have a conflict with the `zeromq` library
which is already installed in the anaconda distribution.

The safest usage is to create an environment named `xeus-lua`

```bash
mamba create -n xeus-lua
source activate xeus-lua
```

### Installing from conda-forge

Then you can install in this environment `xeus-lua` and its dependencies

```bash
mamba install xeus-lua jupyterlab -c conda-forge
```

### Installing from source

The development setup uses [pixi](https://pixi.sh). To build the kernel, install it
into the pixi environment and run the tests:

```bash
pixi run test             # with Lua
pixi run -e luajit test   # with LuaJIT
pixi run lab              # JupyterLab with the example notebooks
```

### Building the WebAssembly kernel

The wasm kernel is built as a conda package against
[emscripten-forge](https://prefix.dev/channels/emscripten-forge/6x) and tested with
`xeus-tester` in node and in a headless browser:

```bash
pixi run -e wasm build-wasm32
pixi run -e wasm build-wasm64
```

The recipe lives in `recipe/`, together with the `xeus_test_*.lua` files that run
inside the wasm kernel.

To try the wasm kernel in the browser, build a JupyterLite site with the wasm32
package and the example notebooks and serve it on http://localhost:8000:

```bash
pixi run -e wasm build-wasm32
pixi run -e lite lite-serve
```

## Trying it online

To try out xeus-lua interactively in your web browser, just click on the binder link:

[![Binder](binder-logo.svg)](https://mybinder.org/v2/gh/jupyter-xeus/xeus-lua/main?urlpath=/lab/tree/notebooks/game_of_life.ipynb)

## Usage

Launch the Jupyter notebook with `jupyter notebook` or Jupyter lab with `jupyter lab`
and launch a new Python notebook by selecting the **xlua** kernel.

**Code execution and variable display**:

![Basic code execution](docs/source/execute.gif)

**Output streams**:

![Output streams](docs/source/streams.gif)

**Input streams**:

![Input streams](docs/source/input.gif)

**Error handling**:

![Error handling](docs/source/error.gif)

**Code completion**:

![Code completion](docs/source/completion.gif)

**Display Data**:

![Code completion](docs/source/display.gif)

**And of course widgets**:

![Code completion](docs/source/widgets.gif)

**Binary Buffers for Widgets**:
![Code completion](docs/source/buffers.gif)

## Documentation

To get started with using `xeus-lua`, check out the full documentation 

http://xeus-lua.readthedocs.io

## What are the advantages of using xeus-lua over other lua kernels?

There are several lua kernels available:
 
  * [lupyter](https://github.com/tomstitt/lupyter) A python based implementation of a lua
    jupyter kernel. The heavy lifiting is done in a C-extension.
  * [ILua](https://github.com/guysv/ilua): A feature rich implementation. Ilua
    is implemented in python and does the communication with Lua via IPC.
  * [IPyLua](https://github.com/pakozm/IPyLua): IPyLua is a pure Lua implementation.

While these implemetentations are feature rich and work very well, none of the above supports interactive widgets
or runs in the browser. `xeus-lua` is based on [xeus](https://github.com/jupyter-xeus/xeus), runs natively and as
WebAssembly in JupyterLite, and has Jupyter comms and widgets built in.

## Widgets

Widgets are implemented in Lua on top of Jupyter comms (`ilua.comm`):

- `ilua.widgets.anywidget({esm = ..., css = ..., <state>})` creates an [anywidget](https://anywidget.dev):
  the frontend code of the widget is a JavaScript module in your notebook. The frontend needs the `anywidget` extension.
- `ilua.widgets.slider`, `button`, `dropdown`, `hbox`, ... are the standard Jupyter widgets.

See `notebooks/anywidget.ipynb` and `notebooks/widgets.ipynb`.

## Dependencies

`xeus-lua` depends on

- [xeus](https://github.com/jupyter-xeus/xeus)
- [lua](https://www.lua.org/)


## Contributing

See [CONTRIBUTING.md](./CONTRIBUTING.md) to know how to contribute and set up a
development environment.

## License

We use a shared copyright model that enables all contributors to maintain the copyright
on their contributions.

This software is licensed under the BSD-3-Clause license. See the [LICENSE](LICENSE)
file for details.
