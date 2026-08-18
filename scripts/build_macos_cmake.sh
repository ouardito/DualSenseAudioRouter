#!/usr/bin/env bash
set -euo pipefail

cmake --preset macos-xcode
cmake --build --preset macos-debug
