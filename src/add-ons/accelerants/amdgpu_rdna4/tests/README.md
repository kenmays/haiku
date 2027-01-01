# RDNA4 portable display tests

Compile and run the helpers on a host before integrating them into Haiku. A
GitHub Actions workflow builds and runs all nine portable test programs.

```sh
c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/dp21_caps.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/dp21_caps_test.cpp -o dp21_caps_test
./dp21_caps_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/dp21_caps.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/dp21_link.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/dp21_link_test.cpp -o dp21_link_test
./dp21_link_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/dp_aux.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/dp_aux_test.cpp -o dp_aux_test
./dp_aux_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/edid_parser.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/edid_parser_test.cpp -o edid_parser_test
./edid_parser_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/edid_parser.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/display/mode_policy.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/mode_policy_test.cpp -o mode_policy_test
./mode_policy_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/hdmi/frl_link.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/hdmi_frl_link_test.cpp -o hdmi_frl_link_test
./hdmi_frl_link_test

c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/display/hdmi/hdmi_forum_caps.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/hdmi_forum_caps_test.cpp -o hdmi_forum_caps_test
./hdmi_forum_caps_test
```

The DP AUX helper uses a hardware backend interface, chunks transfers to the
16-byte AUX payload limit, retries bounded DEFER responses, rejects NACK and
short transfers, and reads checksummed 128-byte E-EDID blocks through I2C-over-AUX,
including the extension count and E-DDC segment pointer. The EDID parser
extracts detailed timings and CTA Video Data Block VIC/native flags. The mode
policy filters and orders detailed timings against caller-supplied hardware limits.

The HDMI Forum parser accepts one complete CTA vendor-specific data block
(including its header), validates its declared length and OUI, and caps sink
FRL capability at the driver's current FRL12 limit.

GitHub Actions run #55 passed all seven portable test programs, including strict
`-Wall -Wextra -Werror` compilation. Hardware bring-up still requires the DCN401
AUX/PHY backend, link training, FEC, and physical validation.

The AMD XCC ACPI `_DSM` parser is also covered by a bounded external-object
validation test. It checks integer results, TMR packages, nested pointer
bounds, alignment, overflow, and PF PCI mapping extraction:

```sh
c++ -std=c++17 -Wall -Wextra -Werror \
  src/add-ons/accelerants/amdgpu_rdna4/kernel/xcc_dsm.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/xcc_dsm_test.cpp \
  -o xcc_dsm_test
./xcc_dsm_test
```

The Haiku adapter uses the ACPI module's caller-owned `acpi_data` output
buffer and is included in the kernel add-on syntax check. The probe driver
optionally queries XCC TMR metadata by PCI domain/BDF; it does not map or read
system-memory TMR until a kernel reserved-range verification/lease exists.
