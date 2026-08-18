#!/usr/bin/env bash
set -euo pipefail

if ! command -v premake5 >/dev/null 2>&1; then
    echo "premake5 was not found in PATH."
    echo "Install/download Premake 5 and make premake5 executable available in PATH."
    exit 1
fi

premake5 xcode4

echo
echo "Generated Xcode files in build/premake"
