#include "native_arcade_contact_plan_private.h"
#include "levels_arcade_preview.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                              \
    do {                                                                   \
        if (!(condition)) {                                                \
            fprintf(stderr, "FAIL: ");                                    \
            fprintf(stderr, __VA_ARGS__);                                  \
            fputc('\n', stderr);                                           \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

typedef struct Fixture {
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePlayerLifecycle
        lifecycles[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal journal;
    NativeArcadePlayerBodyResult body_result;
    NativeArcadeContactBinding binding;
    NativeArcadeContactCallbackContext context;
    NativeArcadeContactPlan plan;
    NativeArcadeContactResult result;
    size_t player_count;
} Fixture;

typedef struct StagedState {
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePlayerLifecycle
        lifecycles[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal journal;
} StagedState;

static int32_t flat_ground(void *context, int32_t x, int32_t y)
{
    (void)context;
    (void)x;
    (void)y;
    return 0;
}

static NativeArcadeBody marble(unsigned index, int32_t x, int32_t y)
{
    NativeArcadeBody body;
    memset(&body, 0, sizeof(body));
    body.x = x;
    body.y = y;
    body.z = 0;
    body.previous_x = x;
    body.previous_y = y;
    body.previous_z = 0;
    body.active = NATIVE_ARCADE_BODY_LIVE;
    body.index = (uint8_t)index;
    body.state = NATIVE_ARCADE_MARBLE_NORMAL;
    body.layer = 1;
    body.support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    return body;
}

static NativeArcadeBarrierBody barrier_of(const NativeArcadeBody *body)
{
    NativeArcadeBarrierBody result;
    result.x = body->x;
    result.y = body->y;
    result.z = body->z;
    result.velocity_x = body->velocity_x;
    result.velocity_y = body->velocity_y;
    result.velocity_z = body->velocity_z;
    result.body_start_x = body->previous_x;
    result.body_start_y = body->previous_y;
    result.body_start_z = body->previous_z;
    return result;
}

static void configure_swallow_owner(NativeArcadeActors *actors,
                                    size_t slot,
                                    int target)
{
    NativeArcadeSlinky *slinky = &actors->slinkies[slot];
    slinky->active = 1;
    slinky->state = NATIVE_ARCADE_SLINKY_SWALLOW;
    slinky->target = (int16_t)target;
    slinky->anim = NATIVE_ARCADE_SLINKY_ANIM_SWALLOW;
    slinky->anim_cursor = 0;
    slinky->anim_tick = 0;
    slinky->anim_rate = 1;
    slinky->anim_direction = 1;
}

static bool fixture_init(Fixture *fixture, unsigned race, size_t player_count)
{
    size_t player;
    memset(fixture, 0, sizeof(*fixture));
    fixture->player_count = player_count;
    if (!native_arcade_actors_init(
            &fixture->actors, race, flat_ground, NULL)) {
        return false;
    }
    for (player = 0; player < player_count; ++player) {
        fixture->players[player] =
            marble((unsigned)player, INT32_C(20) << 16,
                   INT32_C(20) << 16);
        native_arcade_player_lifecycle_init(&fixture->lifecycles[player]);
    }
    native_arcade_event_journal_power_on(&fixture->journal);
    native_arcade_contact_storage_init(
        &fixture->binding, &fixture->context, &fixture->plan,
        &fixture->result);
    return true;
}

static bool bind_fixture(Fixture *fixture,
                         NativeArcadeContactMoverKind kind,
                         uint8_t slot)
{
    return native_arcade_contact_binding_init(
               &fixture->actors, fixture->players, fixture->lifecycles,
               fixture->player_count, &fixture->journal, kind, slot,
               &fixture->body_result, &fixture->plan, &fixture->result,
               &fixture->context, &fixture->binding) ==
           NATIVE_ARCADE_CONTACT_BINDING_OK;
}

static bool prepare(Fixture *fixture, NativeArcadeBarrierBody *body)
{
    return native_arcade_contact_plan_prepare_whitebox(
        &fixture->binding, body, &fixture->plan, &fixture->result);
}

static bool inspect_staged(const Fixture *fixture, StagedState *staged)
{
    memset(staged, 0, sizeof(*staged));
    return native_arcade_contact_plan_inspect_whitebox(
        &fixture->binding, &fixture->plan, &staged->actors,
        staged->players, staged->lifecycles, &staged->journal);
}

static void spawn_both_steelies(Fixture *fixture)
{
    NativeArcadeActorEvents events;
    memset(&events, 0, sizeof(events));
    CHECK(native_arcade_actors_stream(
              &fixture->actors, -1, 0, &events),
          "spawn B1");
    memset(&events, 0, sizeof(events));
    CHECK(native_arcade_actors_stream(
              &fixture->actors, 14, 15, &events),
          "spawn B0");
}

static bool event_is(const NativeArcadeActorEvents *events,
                     size_t index,
                     uint8_t type,
                     uint8_t value)
{
    return index < events->count && events->items[index].type == type &&
           events->items[index].value == value;
}

static void test_player_ordinary_and_finalize(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;
    NativeArcadeContactPlan prepared_plan;
    NativeArcadeContactResult prepared_result;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "ordinary init");
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "ordinary bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body), "ordinary prepare");
    CHECK(fixture.result.hit == 1 && fixture.result.events.count == 1 &&
              event_is(&fixture.result.events, 0,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x37),
          "ordinary event");
    CHECK(fixture.players[0].velocity_x == 0 &&
              fixture.players[1].velocity_x == 0 &&
              fixture.journal.count == 0,
          "ordinary prepare is unpublished");
    fixture.body_result.state.body = fixture.result.staged_mover;
    fixture.body_result.state.body.x = INT32_C(30000) << 16;
    fixture.body_result.state.body.velocity_x = INT32_C(0x76543210);
    prepared_plan = fixture.plan;
    prepared_result = fixture.result;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "caller-forged OK/start/final body cannot arm finalize");
    CHECK(memcmp(&fixture.plan, &prepared_plan,
                 sizeof(prepared_plan)) == 0 &&
              memcmp(&fixture.result, &prepared_result,
                     sizeof(prepared_result)) == 0 &&
              fixture.players[0].x !=
                  fixture.body_result.state.body.x &&
              fixture.journal.count == 0,
          "skipped body call leaves all publication slots unchanged");
}

static void test_swallowed_ordinary_and_crush(void)
{
    Fixture ordinary;
    Fixture crush;
    NativeArcadeBarrierBody body;
    StagedState staged;

    CHECK(fixture_init(&ordinary, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "state7 ordinary init");
    ordinary.players[1].state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    configure_swallow_owner(&ordinary.actors, 2, 1);
    CHECK(bind_fixture(&ordinary, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "state7 ordinary bind");
    body = barrier_of(&ordinary.players[0]);
    CHECK(prepare(&ordinary, &body), "state7 ordinary prepare");
    CHECK(ordinary.result.events.count == 1,
          "state7 ordinary one event");
    CHECK(inspect_staged(&ordinary, &staged),
          "state7 ordinary inspect");
    CHECK(staged.players[1].state == NATIVE_ARCADE_MARBLE_SWALLOWED &&
              staged.actors.slinkies[2].state ==
                  NATIVE_ARCADE_SLINKY_SWALLOW,
          "state7 ordinary retains 7/5");

    CHECK(fixture_init(&crush, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "state7 crush init");
    crush.players[1].state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    configure_swallow_owner(&crush.actors, 3, 1);
    crush.players[0].support = NATIVE_ARCADE_SUPPORT_EDGE;
    CHECK(bind_fixture(&crush, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "state7 crush bind");
    body = barrier_of(&crush.players[0]);
    CHECK(prepare(&crush, &body), "state7 crush prepare");
    CHECK(crush.result.events.count == 5 &&
              event_is(&crush.result.events, 0,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x37) &&
              event_is(&crush.result.events, 1,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x3A) &&
              event_is(&crush.result.events, 2,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x3B) &&
              event_is(&crush.result.events, 3,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x38) &&
              crush.result.events.items[4].type ==
                  NATIVE_ARCADE_ACTOR_EVENT_MARBLE_SHATTER,
          "state7 crush event chronology");
    CHECK(inspect_staged(&crush, &staged),
          "state7 crush inspect");
    CHECK(staged.players[1].state == NATIVE_ARCADE_MARBLE_SHATTERING &&
              staged.players[1].counter_56 == 2 &&
              staged.players[1].velocity_x == 0 &&
              staged.players[1].velocity_y == 0 &&
              staged.lifecycles[1].animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER &&
              staged.lifecycles[1].animation_cursor == 0 &&
              staged.lifecycles[1].animation_tick == 0 &&
              staged.lifecycles[1].animation_rate == 2 &&
              staged.actors.slinkies[3].state ==
                  NATIVE_ARCADE_SLINKY_SWALLOW,
          "state7 crush publishes lifecycle-backed 2/5");
}

static void test_steelie_crush_and_return(void)
{
    Fixture fixture;
    NativeArcadeSteelie *steelie;
    NativeArcadeBarrierBody body;
    StagedState staged;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 1),
          "steelie init");
    spawn_both_steelies(&fixture);
    steelie = &fixture.actors.steelies[1];
    fixture.players[0].x = steelie->body.x;
    fixture.players[0].y = steelie->body.y;
    fixture.players[0].z = steelie->body.z;
    fixture.players[0].previous_x = fixture.players[0].x;
    fixture.players[0].previous_y = fixture.players[0].y;
    fixture.players[0].previous_z = fixture.players[0].z;
    steelie->body.support = NATIVE_ARCADE_SUPPORT_EDGE;
    steelie->body.previous_x = steelie->body.x;
    steelie->body.previous_y = steelie->body.y;
    steelie->body.previous_z = steelie->body.z;
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_STEELIE, 1),
          "steelie bind");
    body = barrier_of(&steelie->body);
    CHECK(prepare(&fixture, &body), "steelie prepare");
    CHECK(fixture.result.events.count == 5 &&
              event_is(&fixture.result.events, 0,
                       NATIVE_ARCADE_ACTOR_EVENT_SOUND, 0x32),
          "steelie crush chronology starts mixed");
    CHECK(inspect_staged(&fixture, &staged), "steelie inspect");
    CHECK(staged.players[0].state == NATIVE_ARCADE_MARBLE_SHATTERING &&
              staged.lifecycles[0].animation ==
                  NATIVE_ARCADE_PLAYER_ANIMATION_SHATTER &&
              staged.actors.steelies[1].timer == 150 &&
              staged.actors.steelies[1].body.counter_56 == 20 &&
              staged.actors.steelies[1].body.state ==
                  NATIVE_ARCADE_STEELIE_RETURN &&
              staged.actors.steelies[1].node == 0 &&
              staged.actors.steelies[1].steer_speed == 0x70000,
          "steelie timer/c56/state23/node/speed and player lifecycle");

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 1),
          "steelie wrap init");
    spawn_both_steelies(&fixture);
    steelie = &fixture.actors.steelies[0];
    fixture.players[0].x = steelie->body.x;
    fixture.players[0].y = steelie->body.y;
    fixture.players[0].z = steelie->body.z;
    steelie->body.counter_56 = 120;
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_STEELIE, 0),
          "steelie wrap bind");
    body = barrier_of(&steelie->body);
    CHECK(prepare(&fixture, &body) &&
              inspect_staged(&fixture, &staged) &&
              staged.actors.steelies[0].body.counter_56 == -116,
          "steelie c56 wraps signed byte after +20");
}

static void test_all_mover_slots_and_races(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;
    NativeArcadeSteelie *steelie;
    StagedState staged;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_PRACTICE, 2),
          "Practice P1 init");
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 1),
          "Practice P1 bind");
    body = barrier_of(&fixture.players[1]);
    CHECK(prepare(&fixture, &body) &&
              inspect_staged(&fixture, &staged) &&
              staged.journal.count == 1 &&
              staged.journal.entries[0].producer ==
                  NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT &&
              staged.journal.entries[0].slot == 1,
          "Practice P1 publishes its exact producer/slot");

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 1),
          "Beginner B0 init");
    spawn_both_steelies(&fixture);
    steelie = &fixture.actors.steelies[0];
    fixture.players[0].x = steelie->body.x;
    fixture.players[0].y = steelie->body.y;
    fixture.players[0].z = steelie->body.z;
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_STEELIE, 0),
          "Beginner B0 bind");
    body = barrier_of(&steelie->body);
    CHECK(prepare(&fixture, &body) &&
              inspect_staged(&fixture, &staged) &&
              staged.journal.count == 1 &&
              staged.journal.entries[0].producer ==
                  NATIVE_ARCADE_RAW_STEELIE_MARBLE_CONTACT &&
              staged.journal.entries[0].slot == 0,
          "Beginner B0 publishes its exact producer/slot");
}

static void test_three_candidate_event_bound(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;
    size_t slot;
    StagedState staged;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "max init");
    spawn_both_steelies(&fixture);
    fixture.players[0].support = NATIVE_ARCADE_SUPPORT_EDGE;
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        fixture.actors.steelies[slot].body.x = fixture.players[0].x;
        fixture.actors.steelies[slot].body.y = fixture.players[0].y;
        fixture.actors.steelies[slot].body.z = fixture.players[0].z;
        fixture.actors.steelies[slot].body.previous_x =
            fixture.actors.steelies[slot].body.x;
        fixture.actors.steelies[slot].body.previous_y =
            fixture.actors.steelies[slot].body.y;
        fixture.actors.steelies[slot].body.previous_z =
            fixture.actors.steelies[slot].body.z;
    }
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "max bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body), "max prepare");
    CHECK(fixture.result.events.count == NATIVE_ARCADE_CONTACT_MAX_EVENTS,
          "three candidates emit exact 15, got %zu",
          fixture.result.events.count);
    CHECK(inspect_staged(&fixture, &staged), "max inspect");
    CHECK(staged.journal.count == NATIVE_ARCADE_CONTACT_MAX_EVENTS &&
              staged.actors.steelies[0].body.active ==
                  NATIVE_ARCADE_BODY_DYING &&
              staged.actors.steelies[1].body.active ==
                  NATIVE_ARCADE_BODY_DYING,
          "maximum batch publishes atomically");
}

static void test_boundaries_and_resample_flag(void)
{
    Fixture same;
    Fixture cross;
    Fixture excluded;
    NativeArcadeBarrierBody body;

    CHECK(fixture_init(&same, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "same init");
    same.players[0].x += INT32_C(0x1000);
    same.players[0].previous_x += INT32_C(0x0800);
    same.players[1].x = same.players[0].x;
    CHECK(bind_fixture(&same, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "same bind");
    body = barrier_of(&same.players[0]);
    CHECK(prepare(&same, &body) &&
              same.result.resample_required == 0,
          "same-cell restore needs no resample");

    CHECK(fixture_init(&cross, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "cross init");
    cross.players[0].x = INT32_C(21) << 16;
    cross.players[0].previous_x = INT32_C(20) << 16;
    cross.players[1].x = cross.players[0].x;
    CHECK(bind_fixture(&cross, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "cross bind");
    body = barrier_of(&cross.players[0]);
    CHECK(prepare(&cross, &body) &&
              cross.result.resample_required == 1,
          "cross-cell restore requests one resample");

    CHECK(fixture_init(&excluded, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "excluded init");
    excluded.players[0].surface_tag = 0x0A;
    CHECK(bind_fixture(&excluded, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "excluded bind");
    body = barrier_of(&excluded.players[0]);
    CHECK(prepare(&excluded, &body) && excluded.result.hit == 0 &&
              excluded.result.events.count == 0,
          "surface 0A excludes contact");
}

static void test_exact_contact_boundaries(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_PRACTICE, 2),
          "dx6 init");
    fixture.players[1].x = fixture.players[0].x +
                            (INT32_C(6) << 16);
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "dx6 bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body) && fixture.result.hit == 1,
          "octagon dx=6 is included");

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_PRACTICE, 2),
          "dx7 init");
    fixture.players[1].x = fixture.players[0].x +
                            (INT32_C(7) << 16);
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "dx7 bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body) && fixture.result.hit == 0,
          "octagon dx=7 is excluded");

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_PRACTICE, 2),
          "dz14 init");
    fixture.players[1].z = fixture.players[0].z +
                            (INT32_C(14) << 16);
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "dz14 bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body) && fixture.result.hit == 1,
          "dz=14 is included");

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_PRACTICE, 2),
          "dz15 init");
    fixture.players[1].z = fixture.players[0].z +
                            (INT32_C(15) << 16);
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "dz15 bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body) && fixture.result.hit == 0,
          "dz=15 is excluded");
}

static void fill_journal(NativeArcadeEventJournal *journal, size_t count)
{
    NativeArcadeActorEvents events;
    while (count != 0) {
        size_t batch = count;
        size_t i;
        if (batch > NATIVE_ARCADE_ACTOR_EVENT_CAPACITY) {
            batch = NATIVE_ARCADE_ACTOR_EVENT_CAPACITY;
        }
        memset(&events, 0, sizeof(events));
        events.count = batch;
        for (i = 0; i < batch; ++i) {
            events.items[i].type = NATIVE_ARCADE_ACTOR_EVENT_SOUND;
            events.items[i].value = 1;
        }
        CHECK(native_arcade_event_journal_append_actor(
                  journal, NATIVE_ARCADE_RAW_PLAYER_MARBLE_CONTACT,
                  0, &events),
              "fill journal batch %zu", batch);
        count -= batch;
    }
}

static void test_capacity_sequence_and_rollback(void)
{
    Fixture capacity;
    Fixture sequence;
    NativeArcadeBarrierBody body;
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadeActors actors_before;
    NativeArcadeBody players_before[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePlayerLifecycle
        lifecycles_before[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal journal_before;

    CHECK(fixture_init(&capacity, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "capacity init");
    capacity.players[0].support = NATIVE_ARCADE_SUPPORT_EDGE;
    fill_journal(&capacity.journal,
                 NATIVE_ARCADE_EVENT_JOURNAL_CAPACITY - 4);
    CHECK(bind_fixture(&capacity, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "capacity bind");
    body = barrier_of(&capacity.players[0]);
    plan_before = capacity.plan;
    result_before = capacity.result;
    actors_before = capacity.actors;
    memcpy(players_before, capacity.players, sizeof(players_before));
    memcpy(lifecycles_before, capacity.lifecycles,
           sizeof(lifecycles_before));
    journal_before = capacity.journal;
    CHECK(!prepare(&capacity, &body) &&
              memcmp(&capacity.plan, &plan_before,
                     sizeof(plan_before)) == 0 &&
              memcmp(&capacity.result, &result_before,
                     sizeof(result_before)) == 0 &&
              memcmp(&capacity.actors, &actors_before,
                     sizeof(actors_before)) == 0 &&
              memcmp(capacity.players, players_before,
                     sizeof(players_before)) == 0 &&
              memcmp(capacity.lifecycles, lifecycles_before,
                     sizeof(lifecycles_before)) == 0 &&
              memcmp(&capacity.journal, &journal_before,
                     sizeof(journal_before)) == 0,
          "capacity shortage by one is total rollback");

    CHECK(fixture_init(&sequence, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "sequence init");
    native_arcade_event_journal_reset(&sequence.journal, UINT64_MAX);
    CHECK(bind_fixture(&sequence, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "sequence bind");
    body = barrier_of(&sequence.players[0]);
    CHECK(!prepare(&sequence, &body) &&
              sequence.journal.last_sequence == UINT64_MAX,
          "sequence exhaustion is total rollback");

}

static void test_capability_and_alias_adversaries(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;
    NativeArcadeContactBinding copied_binding;
    NativeArcadeContactPlan copied_plan;
    NativeArcadeContactResult copied_result;
    NativeArcadeContactBinding binding_before;
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadeContactCallbackContext copied_context;
    NativeArcadePlayerBodyExternalScratch scratch;
    NativeArcadePlayerBodyExternalScratch scratch_before;
    NativeArcadeContactBindingStatus status;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "capability init");
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "capability bind");
    body = barrier_of(&fixture.players[0]);
    copied_binding = fixture.binding;
    CHECK(!native_arcade_contact_plan_prepare_whitebox(
              &copied_binding, &body, &fixture.plan, &fixture.result),
          "copied binding rejected");
    binding_before = fixture.binding;
    fixture.binding.opaque[64] ^= UINT8_C(1);
    CHECK(!native_arcade_contact_plan_prepare_whitebox(
              &fixture.binding, &body, &fixture.plan, &fixture.result),
          "tampered sealed binding rejected");
    fixture.binding = binding_before;
    copied_context = fixture.context;
    memset(&scratch, 0, sizeof(scratch));
    scratch_before = scratch;
    CHECK(!native_arcade_contact_plan_callback(
              &copied_context, NULL, &scratch) &&
              memcmp(&scratch, &scratch_before, sizeof(scratch)) == 0,
          "copied callback capability is inert");
    CHECK(prepare(&fixture, &body), "capability prepare");
    fixture.body_result.state.body = fixture.result.staged_mover;
    copied_plan = fixture.plan;
    copied_result = fixture.result;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &copied_plan, &copied_result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "copied plan/result rejected");

    plan_before = fixture.plan;
    result_before = fixture.result;
    fixture.plan.opaque[512] ^= UINT8_C(1);
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "tampered sealed plan rejected");
    fixture.plan = plan_before;
    fixture.result.hit ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "tampered prepared result rejected");
    fixture.result = result_before;
    CHECK(memcmp(&fixture.plan, &plan_before, sizeof(plan_before)) == 0 &&
              !native_arcade_contact_plan_finalize(
                  &fixture.binding, &fixture.plan, &fixture.result,
                  NATIVE_ARCADE_PLAYER_BODY_OK),
          "untampered whitebox plan still lacks body-owner completion");

    {
        Fixture overlap;
        NativeArcadeContactPlan *aliased_plan;
        CHECK(fixture_init(&overlap, NATIVE_ARCADE_RACE_BEGINNER, 2),
              "overlap init");
        aliased_plan = (NativeArcadeContactPlan *)(void *)&overlap.actors;
        status = native_arcade_contact_binding_init(
            &overlap.actors, overlap.players, overlap.lifecycles,
            overlap.player_count, &overlap.journal,
            NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0,
            &overlap.body_result, aliased_plan, &overlap.result,
            &overlap.context, &overlap.binding);
        CHECK(status == NATIVE_ARCADE_CONTACT_BINDING_STORAGE_OVERLAP,
              "exact slot alias rejected");

        native_arcade_contact_storage_init(
            &overlap.binding, &overlap.context, &overlap.plan,
            &overlap.result);
        aliased_plan = (NativeArcadeContactPlan *)(void *)
            ((unsigned char *)&overlap.journal + 1);
        status = native_arcade_contact_binding_init(
            &overlap.actors, overlap.players, overlap.lifecycles,
            overlap.player_count, &overlap.journal,
            NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0,
            &overlap.body_result, aliased_plan, &overlap.result,
            &overlap.context, &overlap.binding);
        CHECK(status == NATIVE_ARCADE_CONTACT_BINDING_STORAGE_OVERLAP,
              "partial slot alias rejected");

        native_arcade_contact_storage_init(
            &overlap.binding, &overlap.context, &overlap.plan,
            &overlap.result);
        status = native_arcade_contact_binding_init(
            (NativeArcadeActors *)(uintptr_t)(UINTPTR_MAX - 1u),
            overlap.players, overlap.lifecycles, overlap.player_count,
            &overlap.journal, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0,
            &overlap.body_result, &overlap.plan, &overlap.result,
            &overlap.context, &overlap.binding);
        CHECK(status == NATIVE_ARCADE_CONTACT_BINDING_STORAGE_OVERLAP,
              "overflowing authority range rejected before dereference");
    }

    {
        Fixture malformed;
        CHECK(fixture_init(&malformed, NATIVE_ARCADE_RACE_BEGINNER, 2),
              "malformed journal init");
        fill_journal(&malformed.journal, 1);
        malformed.journal.entries[0].type = UINT8_MAX;
        malformed.journal.identity =
            native_arcade_event_journal_identity(&malformed.journal);
        status = native_arcade_contact_binding_init(
            &malformed.actors, malformed.players, malformed.lifecycles,
            malformed.player_count, &malformed.journal,
            NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0,
            &malformed.body_result, &malformed.plan, &malformed.result,
            &malformed.context, &malformed.binding);
        CHECK(status == NATIVE_ARCADE_CONTACT_BINDING_INVALID_STATE,
              "malformed journal event rejected");
    }
}

static void test_body_failure_and_snapshot_tamper(void)
{
    Fixture fixture;
    NativeArcadeBarrierBody body;
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadeActors actors_before;
    NativeArcadeBody players_before[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadeEventJournal journal_before;

    CHECK(fixture_init(&fixture, NATIVE_ARCADE_RACE_BEGINNER, 2),
          "body failure init");
    CHECK(bind_fixture(&fixture, NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0),
          "body failure bind");
    body = barrier_of(&fixture.players[0]);
    CHECK(prepare(&fixture, &body), "body failure prepare");
    fixture.body_result.state.body = fixture.result.staged_mover;
    plan_before = fixture.plan;
    result_before = fixture.result;
    actors_before = fixture.actors;
    memcpy(players_before, fixture.players, sizeof(players_before));
    journal_before = fixture.journal;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT) &&
              memcmp(&fixture.plan, &plan_before, sizeof(plan_before)) == 0 &&
              memcmp(&fixture.result, &result_before,
                     sizeof(result_before)) == 0 &&
              memcmp(&fixture.actors, &actors_before,
                     sizeof(actors_before)) == 0 &&
              memcmp(fixture.players, players_before,
                     sizeof(players_before)) == 0 &&
              memcmp(&fixture.journal, &journal_before,
                     sizeof(journal_before)) == 0,
          "body failure publishes no prefix");

    fixture.body_result.state.body.body_start_x ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "body-result start tamper rejected");
    fixture.body_result.state.body.body_start_x ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.binding, &fixture.plan, &fixture.result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "matching forged body-result still cannot authorize publish");
}

static bool dynamic_fixture_init_for(
    const NativeLevel **level,
    NativeCourseDynamicRuntime *dynamic,
    NativeArcadePreviewLevel preview)
{
    NativeCourseDynamicInput input = {0};
    *level = native_arcade_preview_level(preview);
    if (*level == NULL || (*level)->course == NULL ||
        (*level)->arcade_runtime == NULL ||
        (*level)->arcade_runtime->dynamic == NULL) {
        return false;
    }
    input.stream_position_valid = true;
    input.stream_position = 0;
    native_course_dynamic_power_on(dynamic);
    return native_course_dynamic_setup(
        dynamic, (*level)->course, (*level)->arcade_runtime->dynamic,
        input);
}

static bool dynamic_fixture_init(
    const NativeLevel **level,
    NativeCourseDynamicRuntime *dynamic)
{
    return dynamic_fixture_init_for(
        level, dynamic, NATIVE_ARCADE_PREVIEW_BEGINNER);
}

static NativeArcadePlayerBodyState body_state_at(int32_t x,
                                                 int32_t velocity_x)
{
    NativeArcadePlayerBodyState state;
    memset(&state, 0, sizeof(state));
    state.body.x = x;
    state.body.y = INT32_C(496) << 16;
    state.body.z = INT32_C(16220) << 16;
    state.body.velocity_x = velocity_x;
    state.support.state = ARCADE_SUPPORT_GROUNDED;
    state.grounded_z = state.body.z;
    state.progress.live_layer = 3;
    state.progress.saved_layer = 3;
    return state;
}

typedef struct AuthenticatedFixture {
    Fixture contact;
    const NativeLevel *level;
    NativeCourseDynamicRuntime dynamic;
    NativeArcadePlayerBodyState state;
    NativeArcadePlayerBodyBinding body_binding;
} AuthenticatedFixture;

static bool authenticated_fixture_init_for(
    AuthenticatedFixture *fixture,
    NativeArcadePlayerBodyState state,
    bool collide,
    NativeArcadePreviewLevel preview,
    unsigned race)
{
    NativeArcadeBody player;
    int32_t attempted_x = state.body.x + state.body.velocity_x;
    int32_t attempted_y = state.body.y + state.body.velocity_y;
    int32_t attempted_z = state.body.z + state.body.velocity_z;
    memset(fixture, 0, sizeof(*fixture));
    if (!fixture_init(&fixture->contact, race, 2) ||
        !(preview == NATIVE_ARCADE_PREVIEW_BEGINNER
              ? dynamic_fixture_init(
                    &fixture->level, &fixture->dynamic)
              : dynamic_fixture_init_for(
                    &fixture->level, &fixture->dynamic, preview))) {
        return false;
    }
    player = marble(0, state.body.x, state.body.y);
    player.z = state.body.z;
    player.previous_x = player.x;
    player.previous_y = player.y;
    player.previous_z = player.z;
    fixture->contact.players[0] = player;
    fixture->contact.players[1] = player;
    fixture->contact.players[1].index = 1;
    fixture->contact.players[1].x =
        collide ? attempted_x : attempted_x + (INT32_C(100) << 16);
    fixture->contact.players[1].y = attempted_y;
    fixture->contact.players[1].z = attempted_z;
    fixture->contact.players[1].previous_x =
        fixture->contact.players[1].x;
    fixture->contact.players[1].previous_y =
        fixture->contact.players[1].y;
    fixture->contact.players[1].previous_z =
        fixture->contact.players[1].z;
    if (!bind_fixture(&fixture->contact,
                      NATIVE_ARCADE_CONTACT_MOVER_PLAYER, 0)) {
        return false;
    }
    fixture->state = state;
    return native_arcade_player_body_binding_init(
               fixture->level->course,
               fixture->level->arcade_runtime,
               &fixture->dynamic, &fixture->state,
               &fixture->contact.context,
               sizeof(fixture->contact.context),
               &fixture->contact.body_result,
               &fixture->body_binding) ==
           NATIVE_ARCADE_PLAYER_BODY_BINDING_OK;
}

static bool authenticated_fixture_init(
    AuthenticatedFixture *fixture,
    NativeArcadePlayerBodyState state,
    bool collide)
{
    return authenticated_fixture_init_for(
        fixture, state, collide, NATIVE_ARCADE_PREVIEW_BEGINNER,
        NATIVE_ARCADE_RACE_BEGINNER);
}

static void run_callback_resample_case(bool cross_cell)
{
    AuthenticatedFixture fixture;
    NativeArcadePlayerBodyStatus status;
    int32_t start_x = INT32_C(523) << 16;
    int32_t velocity_x = cross_cell ? INT32_C(0x10000)
                                    : INT32_C(0x01000);

    CHECK(authenticated_fixture_init(
              &fixture, body_state_at(start_x, velocity_x), true),
          "callback authenticated fixture init");
    status = native_arcade_contact_plan_body_transaction(
        &fixture.contact.binding, &fixture.body_binding, &fixture.state);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_OK,
          "callback %s-cell transaction status %d",
          cross_cell ? "cross" : "same", (int)status);
    if (status != NATIVE_ARCADE_PLAYER_BODY_OK) return;
    CHECK(fixture.contact.result.phase ==
              NATIVE_ARCADE_CONTACT_RESULT_PREPARED &&
              fixture.contact.result.resample_required ==
                  (cross_cell ? 1u : 0u) &&
              fixture.contact.result.post_contact_resamples ==
                  (cross_cell ? 1u : 0u),
          "callback %s-cell resample %u/%u",
          cross_cell ? "cross" : "same",
          fixture.contact.result.resample_required,
          fixture.contact.result.post_contact_resamples);
    CHECK(fixture.contact.players[0].x == start_x &&
              fixture.contact.journal.count == 0,
          "callback remains unpublished before finalize");
    CHECK(native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, status),
          "callback finalize");
    CHECK(fixture.contact.players[0].x == start_x &&
              fixture.contact.journal.count == 1,
          "callback contact restore and journal publish");
    {
        NativeArcadeContactPlan finalized_plan = fixture.contact.plan;
        NativeArcadeContactResult finalized_result = fixture.contact.result;
        CHECK(!native_arcade_contact_plan_finalize(
                  &fixture.contact.binding, &fixture.contact.plan,
                  &fixture.contact.result, status) &&
                  memcmp(&fixture.contact.plan, &finalized_plan,
                         sizeof(finalized_plan)) == 0 &&
                  memcmp(&fixture.contact.result, &finalized_result,
                         sizeof(finalized_result)) == 0,
              "authenticated double finalize is inert");
    }
}

static bool finish_after_direct_contact(
    void *context,
    const NativeArcadePlayerBodySampler *sampler,
    NativeArcadePlayerBodyExternalScratch *scratch)
{
    if (!native_arcade_contact_plan_callback(context, sampler, scratch)) {
        return false;
    }
    scratch->halt = NATIVE_ARCADE_PLAYER_EXTERNAL_FINISHED;
    return true;
}

static void test_body_owner_suffix_failures(void)
{
    static const struct {
        NativeArcadeContactBodyFaultWhitebox fault;
        NativeArcadePlayerBodyStatus status;
        const char *name;
    } cases[] = {
        {NATIVE_ARCADE_CONTACT_BODY_FAULT_FINISHED,
         NATIVE_ARCADE_PLAYER_BODY_EXTERNAL_HOLD, "FINISHED"},
        {NATIVE_ARCADE_CONTACT_BODY_FAULT_INVALID_GRID,
         NATIVE_ARCADE_PLAYER_BODY_CALLBACK_INVALID, "invalid grid"},
        {NATIVE_ARCADE_CONTACT_BODY_FAULT_STALE_SNAPSHOT,
         NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT, "stale snapshot"},
    };
    size_t index;
    for (index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        AuthenticatedFixture fixture;
        NativeArcadeContactPlan plan_before;
        NativeArcadeContactResult result_before;
        NativeArcadePlayerBodyResult body_result_before;
        NativeArcadeActors actors_before;
        NativeArcadeBody players_before[NATIVE_ARCADE_PLAYER_SLOTS];
        NativeArcadePlayerLifecycle
            lifecycles_before[NATIVE_ARCADE_PLAYER_SLOTS];
        NativeArcadeEventJournal journal_before;
        NativeCourseDynamicRuntime dynamic_before;
        NativeArcadePlayerBodyStatus status;

        CHECK(authenticated_fixture_init(
                  &fixture,
                  body_state_at(INT32_C(523) << 16, INT32_C(0x1000)),
                  true),
              "%s fixture init", cases[index].name);
        plan_before = fixture.contact.plan;
        result_before = fixture.contact.result;
        body_result_before = fixture.contact.body_result;
        actors_before = fixture.contact.actors;
        memcpy(players_before, fixture.contact.players,
               sizeof(players_before));
        memcpy(lifecycles_before, fixture.contact.lifecycles,
               sizeof(lifecycles_before));
        journal_before = fixture.contact.journal;
        dynamic_before = fixture.dynamic;
        status = native_arcade_contact_plan_body_transaction_whitebox(
            &fixture.contact.binding, &fixture.body_binding,
            &fixture.state, cases[index].fault, &fixture.dynamic);
        CHECK(status == cases[index].status,
              "%s post-contact status %d", cases[index].name,
              (int)status);
        CHECK(memcmp(&fixture.contact.plan, &plan_before,
                     sizeof(plan_before)) == 0 &&
                  memcmp(&fixture.contact.result, &result_before,
                         sizeof(result_before)) == 0 &&
                  memcmp(&fixture.contact.body_result,
                         &body_result_before,
                         sizeof(body_result_before)) == 0 &&
                  memcmp(&fixture.contact.actors, &actors_before,
                         sizeof(actors_before)) == 0 &&
                  memcmp(fixture.contact.players, players_before,
                         sizeof(players_before)) == 0 &&
                  memcmp(fixture.contact.lifecycles, lifecycles_before,
                         sizeof(lifecycles_before)) == 0 &&
                  memcmp(&fixture.contact.journal, &journal_before,
                         sizeof(journal_before)) == 0 &&
                  memcmp(&fixture.dynamic, &dynamic_before,
                         sizeof(dynamic_before)) == 0,
              "%s leaves every public/source byte unchanged",
              cases[index].name);
        status = native_arcade_contact_plan_body_transaction(
            &fixture.contact.binding, &fixture.body_binding,
            &fixture.state);
        CHECK(status == NATIVE_ARCADE_PLAYER_BODY_OK,
              "%s exact retry succeeds", cases[index].name);
    }
}

static void test_direct_callback_cannot_leak(void)
{
    AuthenticatedFixture fixture;
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadePlayerBodyResult body_result_before;
    NativeArcadePlayerBodyStatus status;

    CHECK(authenticated_fixture_init(
              &fixture,
              body_state_at(INT32_C(523) << 16, INT32_C(0x1000)), true),
          "direct callback fixture init");
    plan_before = fixture.contact.plan;
    result_before = fixture.contact.result;
    body_result_before = fixture.contact.body_result;
    status = native_arcade_player_body_transaction(
        &fixture.body_binding, &fixture.state, finish_after_direct_contact,
        &fixture.contact.context, sizeof(fixture.contact.context),
        &fixture.contact.body_result);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_CALLBACK_VETO &&
              memcmp(&fixture.contact.plan, &plan_before,
                     sizeof(plan_before)) == 0 &&
              memcmp(&fixture.contact.result, &result_before,
                     sizeof(result_before)) == 0 &&
              memcmp(&fixture.contact.body_result, &body_result_before,
                     sizeof(body_result_before)) == 0,
          "callback cannot publish outside body-owner composition");
    CHECK(native_arcade_contact_plan_body_transaction(
              &fixture.contact.binding, &fixture.body_binding,
              &fixture.state) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "body-owner retry after direct callback veto succeeds");
}

static void test_region_suffix_failure(void)
{
    AuthenticatedFixture fixture;
    NativeArcadePlayerBodyState state = body_state_at(
        INT32_C(588) << 16, 0);
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadePlayerBodyResult body_result_before;
    NativeArcadePlayerBodyStatus status;

    state.body.y = INT32_C(511) << 16;
    state.body.z = INT32_C(17000) << 16;
    state.body.velocity_y = INT32_C(1) << 16;
    state.grounded_z = state.body.z;
    CHECK(authenticated_fixture_init_for(
              &fixture, state, false, NATIVE_ARCADE_PREVIEW_PRACTICE,
              NATIVE_ARCADE_RACE_PRACTICE),
          "region finish fixture init");
    plan_before = fixture.contact.plan;
    result_before = fixture.contact.result;
    body_result_before = fixture.contact.body_result;
    status = native_arcade_contact_plan_body_transaction(
        &fixture.contact.binding, &fixture.body_binding, &fixture.state);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD &&
              memcmp(&fixture.contact.plan, &plan_before,
                     sizeof(plan_before)) == 0 &&
              memcmp(&fixture.contact.result, &result_before,
                     sizeof(result_before)) == 0 &&
              memcmp(&fixture.contact.body_result, &body_result_before,
                     sizeof(body_result_before)) == 0,
          "post-callback region finish status %d leaves no prepared state",
          (int)status);
    status = native_arcade_contact_plan_body_transaction(
        &fixture.contact.binding, &fixture.body_binding, &fixture.state);
    CHECK(status == NATIVE_ARCADE_PLAYER_BODY_FINISH_HOLD,
          "identical region-finish retry status %d remains deterministic",
          (int)status);
}

static void test_authenticated_finalize_adversaries(void)
{
    AuthenticatedFixture fixture;
    NativeArcadeContactPlan copied_plan;
    NativeArcadeContactResult copied_result;
    NativeArcadeContactPlan plan_before;
    NativeArcadeContactResult result_before;
    NativeArcadePlayerBodyResult body_result_before;
    NativeArcadePlayerBodyBinding body_binding_before;
    NativeArcadePlayerBodyState input_before;
    NativeArcadeBody source_player_before;

    CHECK(authenticated_fixture_init(
              &fixture,
              body_state_at(INT32_C(523) << 16, INT32_C(0x1000)), true),
          "authenticated adversary fixture init");
    CHECK(native_arcade_contact_plan_body_transaction(
              &fixture.contact.binding, &fixture.body_binding,
              &fixture.state) == NATIVE_ARCADE_PLAYER_BODY_OK,
          "authenticated adversary body suffix");
    plan_before = fixture.contact.plan;
    result_before = fixture.contact.result;
    body_result_before = fixture.contact.body_result;
    body_binding_before = fixture.body_binding;
    input_before = fixture.state;
    source_player_before = fixture.contact.players[1];

    copied_plan = fixture.contact.plan;
    copied_result = fixture.contact.result;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &copied_plan, &copied_result,
              NATIVE_ARCADE_PLAYER_BODY_OK),
          "copied/rebound plan and result rejected");
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &copied_result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "copied/rebound result slot rejected");
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &copied_plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "wrong plan slot rejected");

    fixture.contact.body_result.state.body.x ^= INT32_C(0x10000);
    fixture.contact.body_result.state.body.velocity_x ^=
        INT32_C(0x76543210);
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "forged final body rejected despite matching start");
    fixture.contact.body_result = body_result_before;
    fixture.contact.body_result.state.body.body_start_x ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "forged body start rejected");
    fixture.contact.body_result = body_result_before;

    fixture.body_binding.opaque[64] ^= UINT8_C(1);
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "tampered completion body binding rejected");
    fixture.body_binding = body_binding_before;
    fixture.state.body.x ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "stale body input snapshot rejected");
    fixture.state = input_before;
    fixture.contact.players[1].x ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "stale contact source snapshot rejected");
    fixture.contact.players[1] = source_player_before;
    fixture.contact.result.hit ^= 1;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "tampered prepared result rejected after completion");
    fixture.contact.result = result_before;
    CHECK(!native_arcade_contact_plan_finalize(
              &fixture.contact.binding, &fixture.contact.plan,
              &fixture.contact.result,
              NATIVE_ARCADE_PLAYER_BODY_STALE_SNAPSHOT),
          "forged non-success status cannot publish");
    CHECK(memcmp(&fixture.contact.plan, &plan_before,
                 sizeof(plan_before)) == 0 &&
              native_arcade_contact_plan_finalize(
                  &fixture.contact.binding, &fixture.contact.plan,
                  &fixture.contact.result, NATIVE_ARCADE_PLAYER_BODY_OK),
          "exact authenticated retry publishes once");
}

static void test_real_callback_resample_counts(void)
{
    run_callback_resample_case(false);
    run_callback_resample_case(true);
    test_body_owner_suffix_failures();
    test_direct_callback_cannot_leak();
    test_region_suffix_failure();
    test_authenticated_finalize_adversaries();
}

int main(void)
{
    test_player_ordinary_and_finalize();
    test_swallowed_ordinary_and_crush();
    test_steelie_crush_and_return();
    test_all_mover_slots_and_races();
    test_three_candidate_event_bound();
    test_boundaries_and_resample_flag();
    test_exact_contact_boundaries();
    test_capacity_sequence_and_rollback();
    test_capability_and_alias_adversaries();
    test_body_failure_and_snapshot_tamper();
    test_real_callback_resample_counts();
    if (failures != 0) {
        fprintf(stderr, "%d contact-plan checks failed\n", failures);
        return 1;
    }
    puts("native arcade sealed shared-contact plan tests passed");
    return 0;
}
