# Practice/Beginner placement layer no-op

Status: dormant exact `FUN_13966` owner for the two currently bound arcade
races. It is absent from `NATIVE_OBJECTS` and has no game, renderer, event,
sound, RNG, registry, script-slot or mutable dynamic dependency.

The decoded mode-4 order is placement prefix and projection refresh,
`FUN_13966`, then cue selection, semantic `$5A` clear, state 4 and wrapping
`$D2`. For Practice race 0 and Beginner race 1, `FUN_13966` reads only the
canonical race byte, fails both later-race gates and returns without
dereferencing the player. The result is identical for either player, every
target source and layer, occupied retry and prior state 7.

`native_arcade_player_layer_noop_bind()` validates the complete canonical
Practice/Beginner partial runtime and course authority. Its opaque,
address-bound storage is proved disjoint from the full transitive course,
dynamic and table graph before publication. The placement plan separately
certifies that binding as its fixed callback-context slot.

`native_arcade_player_layer_noop()` accepts only a placement/retry prepared
view whose sealed race, runtime identity and table identity match the bound
authority. It validates boolean representations before conversion and changes
no byte, including its context. A copied, stale, cross-race or modified binding
fails closed.

Silly and Aerial are not no-ops. Their latch, timer, RNG, pool, registry,
script-slot, grid-scratch and event transaction remains a separate six-race
owner; this module must never be widened to accept those races.
