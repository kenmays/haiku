#!/bin/sh
# Run the integrated ATOMBIOS connector route-input tests.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atom_connector_route.cpp" \
	"$DRIVER_DIR/kernel/atom_object_info.cpp" \
	"$DRIVER_DIR/kernel/atom_object_id.cpp" \
	"$DRIVER_DIR/kernel/atom_gpio_pin_lut.cpp" \
	"$SCRIPT_DIR/atom_connector_route_test.cpp" \
	-o "$BUILD_DIR/atom_connector_route_test"

"$BUILD_DIR/atom_connector_route_test"
echo "ATOMBIOS integrated connector route-input tests passed."
