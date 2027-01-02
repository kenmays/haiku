#!/bin/sh
# Run the bounds-checked ATOMBIOS v1.7 command-table lookup tests.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atom_bios_command_table.cpp" \
	"$SCRIPT_DIR/atom_bios_command_table_test.cpp" \
	-o "$BUILD_DIR/atom_bios_command_table_test"

"$BUILD_DIR/atom_bios_command_table_test"
echo "ATOMBIOS v1.7 command-table lookup tests passed."
