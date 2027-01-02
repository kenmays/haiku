#!/bin/sh
# Run the bounded ATOMBIOS GPIO pin LUT v2.1 tests.
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
DRIVER_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

"${CXX:-c++}" ${CXXFLAGS:-} -std=c++17 -Wall -Wextra -Werror -O2 \
	-I"$DRIVER_DIR/kernel" \
	"$DRIVER_DIR/kernel/atom_gpio_pin_lut.cpp" \
	"$SCRIPT_DIR/atom_gpio_pin_lut_test.cpp" \
	-o "$BUILD_DIR/atom_gpio_pin_lut_test"

"$BUILD_DIR/atom_gpio_pin_lut_test"
echo "ATOMBIOS GPIO pin LUT tests passed."
