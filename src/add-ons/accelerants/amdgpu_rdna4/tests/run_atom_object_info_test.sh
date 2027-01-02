#!/bin/sh
# Run the bounded ATOMBIOS display-object-info parser tests.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atom_object_info.cpp" \
	"$DRIVER_DIR/kernel/atombios_topology.cpp" \
	"$SCRIPT_DIR/atom_object_info_test.cpp" \
	-o "$BUILD_DIR/atom_object_info_test"

"$BUILD_DIR/atom_object_info_test"
echo "ATOMBIOS object-info tests passed."
