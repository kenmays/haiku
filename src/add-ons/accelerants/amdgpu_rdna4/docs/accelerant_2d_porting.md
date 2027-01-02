# Haiku accelerant 2D adapter

The portable adapter in `renderer/accelerant_2d.cpp` implements the legacy
accelerant parameter conventions on top of the CPU renderer. It does not
submit GPU commands and does not imply that the current app_server calls these
hooks.

## Parameter conventions

- Fill and invert rectangle parameters use inclusive `left`, `top`,
  `right`, and `bottom` coordinates. The adapter converts the right and
  bottom edges to exclusive bounds before calling the renderer.
- Screen blit `width` and `height` are coordinate differences; the copied
  pixel dimensions are therefore each field plus one. The adapter performs
  overlap-safe copies through `CopyRect()`. Transparent blits use the same
  bounds and overlap direction rules, skipping pixels matching the color key.
- Fill-span records are triples in the order `y, left, right`, with inclusive
  horizontal endpoints. This is consistent with the legacy Haiku Mach64
  accelerant implementation. The adapter rejects inverted spans and guards
  the triple-index multiplication against 32-bit overflow.
- The legacy color word is unpacked as AARRGGBB into the renderer's RGBA
  channel structure. Opaque framebuffer formats ignore the source alpha as
  appropriate for their pixel format.

## Compatibility warning

Haiku's app_server removed its legacy 2D hardware-acceleration calls in the
2024 change titled `app_server: drop legacy 2D hardware acceleration`.
Consequently, these hooks are retained as a compatibility surface and can be
used by other clients or test harnesses, but they are not a path to enabling
the current app_server's drawing acceleration. The supported display driver
must still provide correct CPU rendering and framebuffer access. GPU command
submission requires a separate, explicitly supported path.

## References

- Haiku `headers/os/add-ons/graphics/Accelerant.h`: legacy hook IDs,
  including `B_FILL_RECTANGLE`, `B_INVERT_RECTANGLE`, `B_FILL_SPAN` and
  `B_SCREEN_TO_SCREEN_BLIT`.
- Haiku `src/add-ons/accelerants/ati/mach64_draw.cpp`: inclusive rectangle
  edges, fill-span `y, x, right` records and blit width/height difference
  semantics.
- Haiku app_server change `app_server: drop legacy 2D hardware acceleration`
  (2024): current app_server no longer consumes these legacy drawing hooks.
