#!/bin/sh
# Run the AtomBIOS object-ID / DCN401 transmitter mapping tests.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atom_object_id.cpp" \
	"$SCRIPT_DIR/atom_object_id_test.cpp" \
	-o "$BUILD_DIR/atom_object_id_test"

"$BUILD_DIR/atom_object_id_test"
echo "ATOMBIOS object-ID tests passed."
