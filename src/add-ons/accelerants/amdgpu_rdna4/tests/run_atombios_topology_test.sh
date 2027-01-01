#!/bin/sh
# Run the portable ATOMBIOS/DCN401 route resolver tests with the host C++ compiler.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atombios_topology.cpp" \
	"$SCRIPT_DIR/atombios_topology_test.cpp" \
	-o "$BUILD_DIR/atombios_topology_test"

"$BUILD_DIR/atombios_topology_test"
echo "ATOMBIOS topology tests passed."
