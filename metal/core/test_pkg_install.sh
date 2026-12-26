#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NVGMetal package 8 (installation): the host test of make_bundle.sh and nvgmetal_install.sh (no GPU, no root).
here=$(cd "$(dirname "$0")" && pwd)
exec bash "$here/../install/test_install.sh"
