# Contributing to Xeus-lua

Xeus and xeus-lua are subprojects of Project Jupyter and subject to the
[Jupyter governance](https://github.com/jupyter/governance) and
[Code of conduct](https://github.com/jupyter/governance/blob/master/conduct/code_of_conduct.md).

## General Guidelines

For general documentation about contributing to Jupyter projects, see the
[Project Jupyter Contributor Documentation](https://jupyter.readthedocs.io/en/latest/contributor/content-contributor.html).

## Community

The Xeus team organizes public video meetings. The schedule for future meetings and
minutes of past meetings can be found on our
[team compass](https://jupyter-xeus.github.io/).

## Setting up a development environment

First, you need to fork the project and install [pixi](https://pixi.sh). Then:

```bash
# download xeus-lua from your GitHub fork
git clone https://github.com/<your-github-username>/xeus-lua.git
cd xeus-lua
```

## Building, installing and testing xeus-lua

```bash
# build the kernel, install it into the pixi environment and run the tests
pixi run test

# build and test the WebAssembly kernel
pixi run -e wasm build-wasm32
pixi run -e wasm build-wasm64
```