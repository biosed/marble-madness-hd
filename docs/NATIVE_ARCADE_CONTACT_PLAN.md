# Sealed shared-contact plan

`native_arcade_contact_plan` is the dormant owner for the shared marble-contact
span of one P0, P1, B0, or B1 body. It is intentionally absent from
`NATIVE_OBJECTS`; no live scheduler calls it.

The binding is an address-bound capability over the exact actor, player,
lifecycle, raw-journal, body-result, plan, result, callback-context, and binding
slots. Binding validates every range and pairwise separation, including range
overflow, and accepts only a valid actor/player/lifecycle/journal snapshot.
The opaque plan is address-bound and sealed over its complete representation.

The body-owner composition function invokes the exact player-body transaction
and exact contact callback itself. The callback composes the existing
post-terrain physical continuation, then performs `native_arcade_marble_contact`
against copies in the arcade's existing candidate order. It imports exactly one
post-physical mover and stages all resulting actor, player, lifecycle, and
raw-event-journal changes. A player newly crushed into shatter state receives
the canonical, eventless SHATTER lifecycle (`cursor=0`, `tick=0`, `rate=2`,
recovery inactive). The existing raw actor-event batch is appended under the
mover's player- or Steelie-contact producer and exact slot. Only the staged
mover body and event batch are exposed.

Callback staging lives in thread-local, stack-owned attempt storage. It is not
copied into the public plan/result slots until the enclosing body transaction
has completed region, finish, support, terrain push, and final snapshot checks.
A direct callback call has no active body-owner attempt and fails closed. Every
suffix failure restores the body-result slot and leaves plan/result and all
contact sources byte-identical, so the exact body transaction can be retried.

If contact restores a high coordinate word, the callback performs exactly one
borrowed grid resample. Same-cell restores perform none. The surrounding body
transaction still owns region, finish, support, terrain push, and its final
snapshot check.

After that suffix succeeds, the body owner seals a private completion receipt
over the exact address-bound body binding, input snapshot, contact plan,
callback result, body-result slot, and complete final body result.
`native_arcade_contact_plan_finalize` requires this receipt in addition to
unchanged contact-source snapshots, plan, and result. Caller-written `OK`, start
coordinates, or final-body bytes grant no authority. Finalize merges the
authenticated suffix body into the staged mover and publishes actors, players,
lifecycles, and raw journal as one already-validated commit. Failure never
consumes the pending plan, so the exact operation is retryable after restoring
stale source, input, binding, result, or body-result bytes.

This module does not own a full external stage, multi-body publication,
dispatch, placement, finish handling, Slinky contact, event routing, rendering,
or audio.
