# DisplayPort FEC bring-up notes

The portable `display/dp21/dp_fec.h/.cpp` helper coordinates the sink's DPCD
FEC registers with an injected source-side hardware operation.

## DPCD registers

| Register | Address | Fields |
| --- | ---: | --- |
| FEC Capability | 0x090 | `DP_FEC_CAPABLE`, bit 0 |
| FEC Configuration | 0x120 | `DP_FEC_READY`, bit 0 |
| FEC Status | 0x280 | `DP_FEC_DECODE_EN_DETECTED`, bit 0; `DP_FEC_DECODE_DIS_DETECTED`, bit 1 |

The two FEC detected flags are write-one-to-clear. The helper clears both
before enabling, then waits for the expected transition. Both detected flags
being set simultaneously is treated as an invalid sink status.

## Sequence

Enable:
1. Read FEC capability and reject sinks without `DP_FEC_CAPABLE`.
2. Set sink `DP_FEC_READY`.
3. Clear the sink's previous enabled/disabled detection flags.
4. Enable source-side FEC through `DpFecSourceOps`.
5. Poll for `DP_FEC_DECODE_EN_DETECTED` with bounded retries.

Disable:
1. Disable source-side FEC.
2. Clear sink `DP_FEC_READY`.
3. Poll for `DP_FEC_DECODE_DIS_DETECTED`.

The default polling budget is 20 reads at 10 ms intervals (approximately
200 ms). On enable failure, the helper attempts to disable source FEC and
clear sink FEC_READY.

## Integration boundary

This is a tested DPCD/source-coordination helper, not a DCN401 FEC register
implementation. The caller must invoke it at the correct point after link
training and before enabling the stream. A Navi48 source implementation of
`DpFecSourceOps`, link-training integration, FEC error monitoring, and
physical UHBR compliance tests remain outstanding.

## Upstream references

- [Linux DisplayPort FEC DPCD definitions](https://github.com/torvalds/linux/blob/master/include/drm/display/drm_dp.h)
- [Intel sink FEC-ready and status-detection sequence](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_ddi.c)
