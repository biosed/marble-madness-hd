# Dormant native Silly type-0F pool

`NativeArcadeSillyType0fPool` is the ROM-free owner of the second Silly
authority only: ten `0x38`-byte records at arcade RAM `$4019F8..$401C27`.
The numeric type `0x0F` is the only proved identity, so this module does not
assign a species name. It is deliberately absent from `NATIVE_OBJECTS` and
has no renderer, audio, runtime, dispatcher, or live-course binding.

## Evidence boundary

The canonical source is `main68k.bin` with SHA-256
`847381b14a38d02170187ff21b63c0604915cd6416c694546d716a132b8c0684`.
The decoded owner and projection routines are pinned independently:

| ROM span | Bytes | SHA-256 |
| --- | ---: | --- |
| `$19A40..$19BAA` | 362 | `8452f0fc17401e01b2aebc8ae090efd5c3a5e64a8622db858592107d9f1116c7` |
| `$19BAA..$19D94` | 490 | `4f4159e155e0c7ea688f585c98789ff14af1fa87b75c94ccc40f61433368759c` |
| `$19D94..$19E42` | 174 | `7a26d4eb7dc607d8822b0d495b98dc1dafcf5dc83264d93279a650ac9ae7e453` |
| `$19E42..$19F04` | 194 | `4bc48f035bcbedba0766b984675f060a73dd5be36b57a0a6b979d421ced947b1` |

The compiled module embeds only the required immutable evidence, not the ROM:

| ROM span | Bytes | SHA-256 |
| --- | ---: | --- |
| slot pointer directory `$1F0BA..$1F0E2` | 40 | `e27fac8a2e588cc424c804a75a41262f94a9ce193151e3675cfed0f2c9050220` |
| five source coordinates and raw-command pointers `$244F6..$24514` | 30 | `0568f3a73fd249a8deda67bc3aa055650a84c078d6d88164c954418b4f8db94c` |
| animation lists `$224CA..$2255A` | 144 | `88f3131fbce4a774c502a0037d776048552107648700b44ce480c9683781f158` |

The ten immutable physical IDs map to `$4019F8`, `$401A30`, `$401A68`,
`$401AA0`, `$401AD8`, `$401B10`, `$401B48`, `$401B80`, `$401BB8`, and
`$401BF0`. Tests pin every semantic field offset, including the three
six-byte auxiliary records at `+0x26`, `+0x2C`, and `+0x32`.

## Exact behavior represented

The body accepts the already-derived `$400762` spawn-gate byte, race,
32-bit body counter, and camera height actually consumed by `FUN_19BAA`.
The future enclosing scheduler owns the external camera-band transition:
band `[3,0x1B]` produces gate 1 and leaving it produces gate 0. Leaving the
band prevents later spawns but does not despawn existing records. This owner
does not duplicate the external `$144E4` band authority or retain a second
band state. Gate values other than exact byte 0 or 1 reject.

On race 4, gate 1, and `(body_counter & 7) == 0`, the two-pass spawner uses
these fixed `(cell X, cell Y, raw command)` sources in order:

1. `(0x39,0x3F,0x54)`
2. `(0x37,0x3F,0x55)`
3. `(0x31,0x3A,0x56)`
4. `(0x2F,0x3A,0x57)`
5. `(0x29,0x3A,0x58)`

Pass 0 requires no active actor at the source X. Pass 1 permits one only when
`candidate_y_cell - existing_y_cell >= 4`. Each pass takes the first source
and first free physical slot. Spawning never consumes RNG. Registry and raw
event requirements are preflighted as one transaction: the arcade's silent
partial failure is deliberately converted into atomic fail-closed rejection.
The shared registry is represented as its exact 31-entry ordered authority;
local entries are slot IDs `0..9`, foreign occupied entries are opaque unique
tokens `0x80..0xFE`, and `0xFF` is the suffix sentinel.

State 1 plays `$224CA`, then enters state 0 at `$224D6`, selects slow motion
and a `rng(2)+1` dwell. At each state-0 animation terminator, dwell decrements.
On zero dwell, a slow actor with no active same-X actor at a numerically
smaller Y enters fast motion (`-0x40000`, divisor 1, `rng(2)+4`); every other
case enters slow motion (`-0x20000`, divisor 4, `rng(2)+1`). The 16-bit RNG
recurrence and 32-bit Y integration both preserve exact wrap semantics.

The injected terrain sampler runs after state-0 Y integration. A height
strictly greater than actor Z restores `old_y & 0xFFFC0000`, selects `$224E2`,
and enters state 2. A single sticky flag is cleared before the ascending slot
loop; after the first impact, every qualifying current/later slot with X cell
below `0x35` and packed screen Y in `[0,0xF0)` emits raw `0x59`. This preserves
the arcade's suffix ordering rather than treating `0x59` as a per-impact cue.
State-2 animation termination clears active state and removes the exact local
registry entry.

Projection uses signed high words and 16-bit wrapping:

```text
cross = wrap16(y - x + 0x88)
down  = wrap16(z + camera_height + 0x54 - arithmetic_shift((x + y), 1))
packed_screen = (uint16(cross) << 16) | uint16(down)
```

Auxiliary decomposition is injected only for X cells `0x39`, `0x31`, or
`0x29` with signed Y cell at least `0x34`. Otherwise only the leading word of
each six-byte auxiliary record is cleared; the other four bytes are retained.

Player collision scans slots in ascending order and accepts active state 0
only. Its signed 16-bit, wrapping rectangle is
`object_x-6 <= player_x < object_x+6` and
`object_y-4 <= player_y < object_y+8`. Every overlap transitions independently
to hit animation `$22546`, sets the target player state to `0x0B` and byte 57
to `0x66`, and appends raw `0x3E`. Overlapping actors therefore multi-hit in
slot order. No clock or score field exists in this owner because type `0x0F`
grants no reward.

## Publication contract and holds

Prepare operates on complete local copies, invokes terrain/projection only on
those copies, validates exact snapshots again, and seals an address-bound
opaque plan. Commit requires the original plan, state, player range, event
sink, input, and result addresses plus byte-identical source snapshots, then
publishes state, players, events, and result atomically. Stale, copied,
rebound, aliased, tampered, exhausted, callback-failed, or sequence-exhausted
transactions publish nothing and the original valid plan remains retryable.
The event sink capacity is 19, the independently audited maximum for the
future enclosing collision/body transaction, and all events retain their raw
command and ascending arcade order.

Pool A (the separate nine-record types 7/8/9 bonus authority), raw-command
interpretation, rewards, species identity, audio, rendering, runtime
composition, and live hookup remain outside this module. A future enclosing
transaction must preserve per-player Pool A then Pool B collision order,
followed by Pool A body then Pool B body. None of those holds is weakened by
this dormant owner.

Run the focused gate with:

```sh
make native-arcade-silly-type0f-pool-check
```

The suite pins all five sources and all ten slots, both spawn passes and gap
boundary, gate enter/exit fixtures, all 65,536 RNG seeds, intro/slow/fast and
same-X transitions, Y/projection wrapping, terrain equality/impact/suffix
order, auxiliary retain/clear behavior, both despawn animations, strict
collision boundaries, ten-way multi-hit, two-player ordering, registry and
event exhaustion, the 19-event maximum, and stale/copy/alias/tamper/retry/
rollback behavior.
