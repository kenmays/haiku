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

The helper deliberately separates FEC readiness from FEC enablement, matching
the AMD Display Core link sequence.

Prepare (before link training):
1. Read FEC capability and reject sinks without `DP_FEC_CAPABLE`.
2. Clear the sink's previous enabled/disabled detection flags.
3. Set sink `DP_FEC_READY`.
4. Configure the source encoder's FEC-ready state.

Enable (after link training):
1. Wait at least 7 microseconds after link-training completion (the AMD Linux
   implementation uses this to satisfy the 1000 link-layer-symbol minimum).
2. Enable source-side FEC.
3. Poll for `DP_FEC_DECODE_EN_DETECTED` with bounded retries.

Disable:
1. Clear both sink detection flags.
2. Disable source-side FEC if it was enabled.
3. Clear sink `DP_FEC_READY` and source encoder FEC-ready state.
4. If FEC had been enabled, poll for `DP_FEC_DECODE_DIS_DETECTED`.

The default polling budget is 20 reads at 10 ms intervals (approximately
200 ms). On enable failure, the helper attempts to disable source FEC, clear
source FEC-ready, and clear sink FEC_READY.

## Integration boundary

This is a tested DPCD/source-coordination helper, not a DCN401 FEC register
implementation. The caller must call Prepare before link training, EnableAfterTraining after
training completes, and Disable when shutting down the link. A Navi48 source implementation of
`DpFecSourceOps`, link-training integration, FEC error monitoring, and
physical UHBR compliance tests remain outstanding.

## Upstream references

- [Linux DisplayPort FEC DPCD definitions](https://github.com/torvalds/linux/blob/master/include/drm/display/drm_dp.h)
- [Intel sink FEC-ready and status-detection sequence](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_ddi.c)
