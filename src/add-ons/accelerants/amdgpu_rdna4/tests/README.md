# RDNA4 portable display tests

Compile and run the helpers on a host before integrating them into Haiku. A
GitHub Actions workflow now builds and runs all five portable test programs:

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
  src/add-ons/accelerants/amdgpu_rdna4/display/hdmi/frl_link.cpp \
  src/add-ons/accelerants/amdgpu_rdna4/tests/hdmi_frl_link_test.cpp -o hdmi_frl_link_test
./hdmi_frl_link_test
```

c++ -std=c++17 -Wall -Wextra -Werror \\
  src/add-ons/accelerants/amdgpu_rdna4/display/dp21/dp_aux.cpp \\
  src/add-ons/accelerants/amdgpu_rdna4/tests/dp_aux_test.cpp -o dp_aux_test
./dp_aux_test

These commands are not evidence that tests have been run. The HDMI Forum
parser accepts one complete CTA vendor-specific data block (including its
header), validates its declared length and OUI, and caps sink FRL capability
at the driver's current FRL12 limit. Hardware bring-up
requires the DCN401 AUX/PHY backends, training, FEC, and physical validation.
Run sanitizer builds when a suitable host toolchain is available.
