#include "native_arcade_presentation.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, ...)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "FAIL: ");                                     \
            fprintf(stderr, __VA_ARGS__);                                   \
            fputc('\n', stderr);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

enum {
    PLAYER_0 = 0,
    STEELIE_0 = NATIVE_ARCADE_PLAYER_SLOTS,
    STEELIE_1 = NATIVE_ARCADE_PLAYER_SLOTS + 1,
    SLINKY_0 = NATIVE_ARCADE_PLAYER_SLOTS + NATIVE_ARCADE_STEELIE_SLOTS,
    SLINKY_1 = SLINKY_0 + 1,
    SLINKY_2 = SLINKY_0 + 2,
    SLINKY_3 = NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT - 1,
};

static int32_t flat_ground(void *context, int32_t x, int32_t y)
{
    (void)context;
    (void)x;
    (void)y;
    return INT32_C(0x01800000);
}

static void init_players(NativeArcadeBody *players)
{
    memset(players, 0, sizeof(*players) * NATIVE_ARCADE_PLAYER_SLOTS);
    players[0].index = 0;
    players[0].active = NATIVE_ARCADE_BODY_LIVE;
    players[0].state = NATIVE_ARCADE_MARBLE_NORMAL;
    players[0].support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    players[0].x = INT32_C(0x00123456);
    players[0].y = -INT32_C(0x00234567);
    players[0].z = INT32_C(0x01800000);
    players[0].velocity_x = INT32_C(0x00001111);
    players[0].velocity_y = -INT32_C(0x00002222);
    players[1].index = 1;
    players[1].active = NATIVE_ARCADE_BODY_LIVE;
    players[1].state = NATIVE_ARCADE_MARBLE_NORMAL;
    players[1].support = NATIVE_ARCADE_SUPPORT_AIRBORNE;
    players[1].x = INT32_C(0x00345678);
    players[1].y = INT32_C(0x00456789);
    players[1].z = INT32_C(0x01900000);
    players[1].velocity_z = -INT32_C(0x00003333);
}

static bool fixture(NativeArcadeActors *actors,
                    NativeArcadeBody *players,
                    NativeArcadePresentationTimers *timers)
{
    init_players(players);
    memset(timers, 0, sizeof(*timers));
    return native_arcade_actors_init(actors, NATIVE_ARCADE_RACE_BEGINNER,
                                     flat_ground, NULL);
}

static bool capture(const NativeArcadeBody *players,
                    size_t player_count,
                    const NativeArcadeActors *actors,
                    const NativeArcadePresentationTimers *timers,
                    NativeArcadePresentationSnapshot *snapshot)
{
    return native_arcade_presentation_capture(players, player_count, actors,
                                               timers, snapshot);
}

static void reseal(NativeArcadePresentationSnapshot *snapshot)
{
    snapshot->identity = native_arcade_presentation_identity(snapshot);
}

static void copy_entity_fields(NativeArcadePresentationEntity *target,
                               const NativeArcadePresentationEntity *source)
{
    target->render_identity.kind = source->render_identity.kind;
    target->render_identity.slot = source->render_identity.slot;
    target->render_identity.spawn_generation =
        source->render_identity.spawn_generation;
    target->present = source->present;
    target->visible = source->visible;
    target->mode = source->mode;
    target->source = source->source;
    target->active = source->active;
    target->state = source->state;
    target->layer = source->layer;
    target->support = source->support;
    target->surface_tag = source->surface_tag;
    target->tag_timer = source->tag_timer;
    target->x = source->x;
    target->y = source->y;
    target->z = source->z;
    target->velocity_x = source->velocity_x;
    target->velocity_y = source->velocity_y;
    target->velocity_z = source->velocity_z;
    target->animation = source->animation;
    target->animation_frame = source->animation_frame;
    target->frame_box.x = source->frame_box.x;
    target->frame_box.y = source->frame_box.y;
    target->frame_box.width = source->frame_box.width;
    target->frame_box.height = source->frame_box.height;
    target->shatter_tick = source->shatter_tick;
    target->shatter_frame = source->shatter_frame;
}

static void semantic_copy_with_padding(
    NativeArcadePresentationSnapshot *target,
    const NativeArcadePresentationSnapshot *source,
    unsigned char padding)
{
    size_t slot;
    memset(target, padding, sizeof(*target));
    target->identity = source->identity;
    target->generation = source->generation;
    target->schema_major = source->schema_major;
    target->schema_minor = source->schema_minor;
    target->race = source->race;
    target->player_count = source->player_count;
    target->reserved[0] = source->reserved[0];
    target->reserved[1] = source->reserved[1];
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        copy_entity_fields(&target->entities[slot], &source->entities[slot]);
    }
}

static void check_mode(const NativeArcadeBody *player,
                       const NativeArcadeActors *actors,
                       uint8_t timer,
                       NativeArcadePresentationMode expected,
                       bool visible,
                       const char *name)
{
    NativeArcadePresentationTimers timers = {0};
    NativeArcadePresentationSnapshot snapshot;
    timers.players[0] = timer;
    CHECK(capture(player, 1, actors, &timers, &snapshot),
          "%s capture", name);
    CHECK(snapshot.entities[PLAYER_0].mode == (uint8_t)expected,
          "%s mode", name);
    CHECK(snapshot.entities[PLAYER_0].visible == (visible ? 1 : 0),
          "%s visibility", name);
}

static void test_exact_visibility(void)
{
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot snapshot;
    NativeArcadeBody player;

    CHECK(fixture(&actors, players, &timers), "visibility fixture");
    player = players[0];
    player.state = 3; /* Exact hold state; its state number alone does not hide. */
    player.surface_tag = UINT8_C(0x12);
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_HIDDEN, false,
               "state-3 hold");

    player.surface_tag = 0;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "zero surface tag exception");
    player.surface_tag = UINT8_C(0x0a);
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "surface tag 0x0a exception");
    player.surface_tag = UINT8_C(0x12);
    check_mode(&player, &actors, UINT8_C(0xff),
               NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "tag timer 0xff exception");
    player.state = 9;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "state 9 exception");
    player.state = 10;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "state 10 exception");
    player.state = 11;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_LIVE, true,
               "state 11 exception");

    player.state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_SWALLOWED,
               false, "swallowed player");
    player.state = NATIVE_ARCADE_MARBLE_SHATTERING;
    check_mode(&player, &actors, 0, NATIVE_ARCADE_PRESENTATION_SHATTER, true,
               "shattering player");

    player = players[0];
    player.active = NATIVE_ARCADE_BODY_ABSENT;
    player.x = 123;
    player.surface_tag = UINT8_C(0x12);
    CHECK(capture(&player, 1, &actors, &timers, &snapshot),
          "absent player capture");
    CHECK(snapshot.entities[PLAYER_0].mode == NATIVE_ARCADE_PRESENTATION_ABSENT &&
              snapshot.entities[PLAYER_0].present == 0 &&
              snapshot.entities[PLAYER_0].x == 0,
          "absent player is canonical and invisible");
}

static void test_actor_visibility_and_slots(void)
{
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot snapshot;
    NativeArcadeSlinkyBox box;

    CHECK(fixture(&actors, players, &timers), "actor fixture");
    CHECK(native_arcade_actors_stream(&actors, -1, 0, NULL),
          "spawn Steelie");
    CHECK(native_arcade_actors_stream(&actors, 4, 5, NULL),
          "spawn Slinkies");
    CHECK(capture(players, 2, &actors, &timers, &snapshot),
          "spawn capture");
    CHECK(snapshot.entities[STEELIE_1].present == 1 &&
              snapshot.entities[STEELIE_1].visible == 1 &&
              snapshot.entities[STEELIE_1].source == 0,
          "spawned Steelie occupies fixed slot 1");
    CHECK(snapshot.entities[SLINKY_3].present == 1 &&
              snapshot.entities[SLINKY_3].visible == 1 &&
              snapshot.entities[SLINKY_3].render_identity.slot == 3 &&
              snapshot.entities[SLINKY_3].source == 0 &&
              snapshot.entities[SLINKY_2].render_identity.slot == 2 &&
              snapshot.entities[SLINKY_2].source == 1,
          "physical Slinky slots remain distinct from path sources");
    CHECK(snapshot.entities[STEELIE_0].present == 0 &&
              snapshot.entities[SLINKY_0].present == 0,
          "unused fixed slots stay absent");

    actors.steelies[1].body.active = NATIVE_ARCADE_BODY_DYING;
    actors.steelies[1].body.state = NATIVE_ARCADE_STEELIE_SHATTER;
    actors.steelies[1].shatter_tick = 1;
    actors.steelies[1].shatter_frame = 9;
    actors.slinkies[3].state = NATIVE_ARCADE_SLINKY_SWALLOW;
    actors.slinkies[3].anim = NATIVE_ARCADE_SLINKY_ANIM_SWALLOW;
    actors.slinkies[3].anim_cursor = 0;
    players[0].state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    box = native_arcade_slinky_box(&actors.slinkies[3]);
    CHECK(capture(players, 2, &actors, &timers, &snapshot),
          "effect capture");
    CHECK(snapshot.entities[STEELIE_1].mode ==
                  NATIVE_ARCADE_PRESENTATION_SHATTER &&
              snapshot.entities[STEELIE_1].visible == 1 &&
              snapshot.entities[STEELIE_1].shatter_tick == 1 &&
              snapshot.entities[STEELIE_1].shatter_frame == 9,
          "Steelie shatter stays present with effect counters");
    CHECK(snapshot.entities[SLINKY_3].state == NATIVE_ARCADE_SLINKY_SWALLOW &&
              snapshot.entities[SLINKY_3].visible == 1 &&
              snapshot.entities[SLINKY_3].animation ==
                  NATIVE_ARCADE_SLINKY_ANIM_SWALLOW &&
              snapshot.entities[SLINKY_3].frame_box.width == box.width &&
              snapshot.entities[SLINKY_3].frame_box.height == box.height,
          "Slinky remains visible through swallow with exact frame box");
    CHECK(snapshot.entities[PLAYER_0].mode ==
                  NATIVE_ARCADE_PRESENTATION_SWALLOWED &&
              snapshot.entities[PLAYER_0].visible == 0,
          "post-Slinky transaction hides captured player but not Slinky");

    CHECK(native_arcade_actors_stream(&actors, 15, 16, NULL),
          "despawn Steelie");
    CHECK(native_arcade_actors_stream(&actors, 5, 4, NULL),
          "despawn Slinkies");
    CHECK(capture(players, 2, &actors, &timers, &snapshot),
          "despawn capture");
    CHECK(snapshot.entities[STEELIE_1].present == 0 &&
              snapshot.entities[SLINKY_3].present == 0,
          "despawn clears presentation slots");
}

#define CHECK_HASH_FIELD(statement, label)                                  \
    do {                                                                    \
        NativeArcadePresentationSnapshot changed = snapshot;                \
        statement;                                                          \
        CHECK(native_arcade_presentation_identity(&changed) !=              \
                  snapshot.identity,                                        \
              "identity omits %s", label);                                 \
    } while (0)

static void test_identity_and_validation(void)
{
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot snapshot;
    NativeArcadePresentationSnapshot padded_a;
    NativeArcadePresentationSnapshot padded_b;
    NativeArcadePresentationSnapshot invalid;
    size_t slot;

    CHECK(fixture(&actors, players, &timers), "identity fixture");
    CHECK(native_arcade_actors_stream(&actors, -1, 0, NULL),
          "identity Steelie spawn");
    CHECK(native_arcade_actors_stream(&actors, 4, 5, NULL),
          "identity Slinky spawn");
    timers.players[0] = 7;
    timers.steelies[1] = 8;
    CHECK(capture(players, 2, &actors, &timers, &snapshot),
          "identity capture");
    CHECK(native_arcade_presentation_snapshot_valid(&snapshot),
          "captured snapshot validates");
    CHECK(snapshot.identity == UINT64_C(0x50d468117d3020ca),
          "candidate field-wise identity golden");

    CHECK_HASH_FIELD(changed.generation ^= 1, "generation");
    CHECK_HASH_FIELD(changed.schema_major ^= 1, "schema major");
    CHECK_HASH_FIELD(changed.schema_minor ^= 1, "schema minor");
    CHECK_HASH_FIELD(changed.race ^= 1, "race");
    CHECK_HASH_FIELD(changed.player_count ^= 1, "player count");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].render_identity.kind ^= 1,
                     "kind");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].render_identity.slot ^= 1,
                     "slot");
    CHECK_HASH_FIELD(
        changed.entities[PLAYER_0].render_identity.spawn_generation ^= 1,
        "spawn generation");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].present ^= 1, "present");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].visible ^= 1, "visible");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].mode ^= 1, "mode");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].source ^= 1, "source");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].active ^= 1, "active");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].state ^= 1, "state");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].layer ^= 1, "layer");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].support ^= 1, "support");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].surface_tag ^= 1,
                     "surface tag");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].tag_timer ^= 1, "tag timer");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].x ^= 1, "x");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].y ^= 1, "y");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].z ^= 1, "z");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].velocity_x ^= 1,
                     "velocity x");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].velocity_y ^= 1,
                     "velocity y");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].velocity_z ^= 1,
                     "velocity z");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].animation ^= 1, "animation");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].animation_frame ^= 1,
                     "animation frame");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].frame_box.x ^= 1,
                     "frame box x");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].frame_box.y ^= 1,
                     "frame box y");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].frame_box.width ^= 1,
                     "frame box width");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].frame_box.height ^= 1,
                     "frame box height");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].shatter_tick ^= 1,
                     "shatter tick");
    CHECK_HASH_FIELD(changed.entities[PLAYER_0].shatter_frame ^= 1,
                     "shatter frame");

    semantic_copy_with_padding(&padded_a, &snapshot, UINT8_C(0x55));
    semantic_copy_with_padding(&padded_b, &snapshot, UINT8_C(0xaa));
    CHECK(native_arcade_presentation_identity(&padded_a) == snapshot.identity &&
              native_arcade_presentation_identity(&padded_b) ==
                  snapshot.identity,
          "identity ignores object padding");
    CHECK(native_arcade_presentation_snapshot_valid(&padded_a) &&
              native_arcade_presentation_snapshot_valid(&padded_b),
          "validation ignores object padding");

    invalid = snapshot;
    invalid.generation = 1;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "nonzero publication generation rejects all-zero live spawn identities");
    invalid = snapshot;
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        if (invalid.entities[slot].present != 0) {
            invalid.entities[slot].render_identity.spawn_generation = slot + 1;
        }
    }
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "zero candidate generation rejects publication spawn identities");
    invalid = snapshot;
    invalid.entities[PLAYER_0].render_identity.spawn_generation = 1;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "mixed candidate/publication spawn generations rejected");
    invalid = snapshot;
    invalid.entities[STEELIE_0].x = 1;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "absent payload rejected");
    invalid = snapshot;
    invalid.entities[PLAYER_0].render_identity.kind =
        NATIVE_ARCADE_PRESENTATION_SLINKY;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "wrong fixed-slot kind rejected");
    invalid = snapshot;
    invalid.entities[STEELIE_1].source = NATIVE_ARCADE_STEELIE_SLOTS;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "bad Steelie source rejected");
    invalid = snapshot;
    invalid.entities[STEELIE_1].support = UINT8_MAX;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "unknown caller-owned Steelie support value rejected");
    invalid = snapshot;
    invalid.entities[PLAYER_0].active = 4;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "unknown caller-owned player active value rejected");
    invalid = snapshot;
    invalid.entities[PLAYER_0].support = 3;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "unknown caller-owned player support value rejected");
    invalid = snapshot;
    invalid.entities[PLAYER_0].state = UINT8_MAX;
    reseal(&invalid);
    CHECK(native_arcade_presentation_snapshot_valid(&invalid),
          "raw caller-owned player state byte deliberately remains open");
    invalid = snapshot;
    invalid.entities[SLINKY_3].frame_box.width ^= 1;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "non-table Slinky box rejected");
    invalid = snapshot;
    invalid.reserved[0] = 1;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "reserved byte rejected");
    invalid = snapshot;
    ++invalid.schema_major;
    reseal(&invalid);
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "unknown schema rejected");
    invalid = snapshot;
    invalid.identity ^= 1;
    CHECK(!native_arcade_presentation_snapshot_valid(&invalid),
          "identity mismatch rejected");
}

static void test_capture_failures_are_atomic(void)
{
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot output;
    NativeArcadePresentationSnapshot before;

    CHECK(fixture(&actors, players, &timers), "atomic fixture");
    memset(&output, UINT8_C(0xa5), sizeof(output));
    before = output;
#define CHECK_CAPTURE_FAIL(call, label)                                     \
    do {                                                                    \
        CHECK(!(call), "%s rejected", label);                              \
        CHECK(memcmp(&output, &before, sizeof(output)) == 0,                 \
              "%s leaves output untouched", label);                        \
    } while (0)
    CHECK_CAPTURE_FAIL(capture(NULL, 1, &actors, &timers, &output),
                       "null players");
    CHECK_CAPTURE_FAIL(capture(players, 1, NULL, &timers, &output),
                       "null actors");
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, NULL, &output),
                       "null timers");
    CHECK_CAPTURE_FAIL(capture(players, 0, &actors, &timers, &output),
                       "zero players");
    players[0].index = 1;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "wrong player index");
    players[0].index = 0;
    players[0].active = 4;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "unknown player active value");
    players[0].active = NATIVE_ARCADE_BODY_LIVE;
    players[0].support = 3;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "unknown player support value");
    players[0].support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    actors.slinkies[0].path = UINT8_C(0xff);
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "invalid actor pool");
    actors.slinkies[0].path = 0;
    actors.slinkies[0].anim_cursor = INT16_MAX;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "invalid Slinky animation cursor");
    CHECK(fixture(&actors, players, &timers), "reset atomic fixture");
    CHECK(native_arcade_actors_stream(&actors, -1, 0, NULL),
          "atomic Steelie spawn");
    actors.steelies[1].body.support = UINT8_MAX;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "unknown Steelie support value");
    actors.steelies[1].body.support = NATIVE_ARCADE_SUPPORT_GROUNDED;
    actors.steelies[1].body.state = UINT8_C(0x7f);
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "invalid Steelie state");
    actors.steelies[1].body.active = NATIVE_ARCADE_BODY_DYING;
    actors.steelies[1].body.state = NATIVE_ARCADE_STEELIE_SHATTER;
    actors.steelies[1].shatter_frame = 32;
    CHECK_CAPTURE_FAIL(capture(players, 1, &actors, &timers, &output),
                       "out-of-lifetime Steelie shatter frame");
#undef CHECK_CAPTURE_FAIL
}

static bool pose_equal(const NativeArcadePresentationPose *first,
                       const NativeArcadePresentationPose *second)
{
    return first->render_identity.kind == second->render_identity.kind &&
           first->render_identity.slot == second->render_identity.slot &&
           first->render_identity.spawn_generation ==
               second->render_identity.spawn_generation &&
           first->present == second->present &&
           first->visible == second->visible && first->mode == second->mode &&
           first->source == second->source && first->x == second->x &&
           first->y == second->y && first->z == second->z;
}

static void check_pair(const NativeArcadePresentationTimeline *timeline,
                       NativeArcadePresentationKind kind,
                       uint8_t slot,
                       bool continuous,
                       const char *name)
{
    NativeArcadePresentationPosePair pair;
    CHECK(native_arcade_presentation_pose_pair(timeline, kind, slot, &pair),
          "%s pair", name);
    CHECK(pair.continuous == continuous, "%s continuity", name);
    if (!continuous) {
        CHECK(pose_equal(&pair.previous, &pair.current),
              "%s snaps previous to current", name);
    }
}

static bool publish_and_pin(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *candidate,
    const char *name)
{
    NativeArcadePresentationTimeline before = *timeline;
    size_t slot;
    bool published = native_arcade_presentation_timeline_publish(timeline,
                                                                  candidate);
    CHECK(published, "%s publication", name);
    if (!published) return false;
    CHECK(candidate->generation == 0,
          "%s leaves candidate generation unowned", name);
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        CHECK(candidate->entities[slot].render_identity.spawn_generation == 0,
              "%s leaves candidate slot %zu spawn generation zero", name,
              slot);
    }
    CHECK(timeline->previous.identity == before.current.identity &&
              timeline->previous.generation == before.current.generation,
          "%s moves exact old current to previous", name);
    CHECK(timeline->current.generation == before.current.generation + 1,
          "%s timeline owns next generation", name);
    return true;
}

static void test_timeline_transitions(void)
{
    NativeArcadeActors actors;
    NativeArcadeActors practice;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot absent;
    NativeArcadePresentationSnapshot spawned;
    NativeArcadePresentationSnapshot moved;
    NativeArcadePresentationSnapshot hidden;
    NativeArcadePresentationSnapshot unhidden;
    NativeArcadePresentationSnapshot swallowed;
    NativeArcadePresentationSnapshot respawned;
    NativeArcadePresentationSnapshot reused;
    NativeArcadePresentationSnapshot despawned;
    NativeArcadePresentationSnapshot same_source_respawn;
    NativeArcadePresentationSnapshot numbered;
    NativeArcadePresentationSnapshot two_players;
    NativeArcadePresentationSnapshot practice_snapshot;
    NativeArcadePresentationTimeline timeline;
    NativeArcadePresentationTimeline before;
    NativeArcadePresentationTimeline wrapped;
    NativeArcadePresentationPosePair pair;
    uint64_t generation_before_reset;
    uint64_t player_spawn;
    uint64_t steelie_spawn;

    CHECK(fixture(&actors, players, &timers), "timeline fixture");
    CHECK(capture(players, 1, &actors, &timers, &absent),
          "capture absent generation");
    native_arcade_presentation_timeline_power_on(&timeline);
    CHECK(!timeline.initialized, "power-on timeline is uninitialized");
    CHECK(!native_arcade_presentation_pose_pair(
              &timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, &pair),
          "uninitialized timeline has no pair");
    CHECK(native_arcade_presentation_timeline_reset(&timeline, &absent),
          "timeline reset");
    CHECK(absent.generation == 0 && timeline.previous.generation == 1 &&
              timeline.current.generation == 1 &&
              timeline.previous.identity == timeline.current.identity,
          "first reset publishes generation 1 into both owned values");
    player_spawn = timeline.current.entities[PLAYER_0]
                       .render_identity.spawn_generation;
    CHECK(player_spawn == 1 && timeline.spawn_counters[PLAYER_0] == 1,
          "first present player receives timeline-owned spawn generation 1");
    CHECK(timeline.current.entities[STEELIE_1]
                  .render_identity.spawn_generation == 0 &&
              timeline.spawn_counters[STEELIE_1] == 0,
          "absent Steelie starts with canonical zero identity and counter");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, true,
               "reset live player");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, false,
               "reset absent Steelie");

    CHECK(native_arcade_actors_stream(&actors, -1, 0, NULL),
          "timeline Steelie spawn");
    CHECK(capture(players, 1, &actors, &timers, &spawned),
          "capture spawned generation");
    CHECK(publish_and_pin(&timeline, &spawned, "spawn"),
          "spawn publish helper");
    steelie_spawn = timeline.current.entities[STEELIE_1]
                        .render_identity.spawn_generation;
    CHECK(steelie_spawn == 1 && timeline.spawn_counters[STEELIE_1] == 1 &&
              timeline.current.entities[PLAYER_0]
                      .render_identity.spawn_generation == player_spawn,
          "absent-to-live allocates only the spawned Steelie identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, false,
               "spawn discontinuity");

    actors.steelies[1].body.x += INT32_C(0x00001000);
    CHECK(capture(players, 1, &actors, &timers, &moved),
          "capture moved generation");
    CHECK(publish_and_pin(&timeline, &moved, "movement"),
          "movement publish helper");
    CHECK(timeline.current.entities[STEELIE_1]
                  .render_identity.spawn_generation == steelie_spawn &&
              timeline.spawn_counters[STEELIE_1] == steelie_spawn,
          "movement retains a stable Steelie lifetime identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, true,
               "same-instance movement");

    timers.players[0] = 0;
    players[0].state = 3;
    players[0].surface_tag = UINT8_C(0x12);
    CHECK(capture(players, 1, &actors, &timers, &hidden),
          "capture hidden generation");
    CHECK(publish_and_pin(&timeline, &hidden, "hide"),
          "hide publish helper");
    CHECK(timeline.current.entities[PLAYER_0]
                  .render_identity.spawn_generation == player_spawn,
          "hidden state retains the player lifetime identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, false,
               "hide discontinuity");

    players[0].surface_tag = 0;
    CHECK(capture(players, 1, &actors, &timers, &unhidden),
          "capture unhidden generation");
    CHECK(publish_and_pin(&timeline, &unhidden, "unhide"),
          "unhide publish helper");
    CHECK(timeline.current.entities[PLAYER_0]
                  .render_identity.spawn_generation == player_spawn,
          "unhide retains the player lifetime identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, false,
               "unhide discontinuity");

    players[0].state = NATIVE_ARCADE_MARBLE_SWALLOWED;
    CHECK(capture(players, 1, &actors, &timers, &swallowed),
          "capture swallowed generation");
    CHECK(publish_and_pin(&timeline, &swallowed, "swallow"),
          "swallow publish helper");
    CHECK(timeline.current.entities[PLAYER_0]
                  .render_identity.spawn_generation == player_spawn,
          "swallowed visibility retains the player lifetime identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, false,
               "swallow discontinuity");

    players[0].state = NATIVE_ARCADE_MARBLE_NORMAL;
    CHECK(capture(players, 1, &actors, &timers, &respawned),
          "capture respawned generation");
    CHECK(publish_and_pin(&timeline, &respawned, "respawn"),
          "respawn publish helper");
    CHECK(timeline.current.entities[PLAYER_0]
                  .render_identity.spawn_generation == player_spawn,
          "state-only respawn retains the same player lifetime identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, false,
               "respawn discontinuity");

    actors.steelies[1].graph = 1;
    CHECK(capture(players, 1, &actors, &timers, &reused),
          "capture reused slot generation");
    CHECK(publish_and_pin(&timeline, &reused, "slot reuse"),
          "slot reuse publish helper");
    ++steelie_spawn;
    CHECK(timeline.current.entities[STEELIE_1]
                  .render_identity.spawn_generation == steelie_spawn &&
              timeline.spawn_counters[STEELIE_1] == steelie_spawn,
          "direct source-changing reuse allocates a new identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, false,
               "source change discontinuity");

    actors.steelies[1].body.active = NATIVE_ARCADE_BODY_ABSENT;
    CHECK(capture(players, 1, &actors, &timers, &despawned),
          "capture despawned generation");
    CHECK(publish_and_pin(&timeline, &despawned, "despawn"),
          "despawn publish helper");
    CHECK(timeline.current.entities[STEELIE_1]
                  .render_identity.spawn_generation == 0 &&
              timeline.spawn_counters[STEELIE_1] == steelie_spawn,
          "absence clears render identity but retains the slot counter");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, false,
               "despawn discontinuity");

    actors.steelies[1].body.active = NATIVE_ARCADE_BODY_LIVE;
    actors.steelies[1].body.state = NATIVE_ARCADE_STEELIE_PATROL;
    CHECK(capture(players, 1, &actors, &timers, &same_source_respawn),
          "capture same-source respawn");
    CHECK(publish_and_pin(&timeline, &same_source_respawn,
                          "same-source respawn"),
          "same-source respawn publish helper");
    ++steelie_spawn;
    CHECK(timeline.current.entities[STEELIE_1]
                  .render_identity.spawn_generation == steelie_spawn &&
              timeline.spawn_counters[STEELIE_1] == steelie_spawn,
          "same-source absent-to-live allocates a fresh identity");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_STEELIE, 1, false,
               "same-source absent-to-live discontinuity");

    before = timeline;
    numbered = despawned;
    numbered.generation = UINT64_C(44);
    reseal(&numbered);
    CHECK(!native_arcade_presentation_timeline_publish(&timeline, &numbered),
          "caller-numbered candidate rejected");
    CHECK(memcmp(&timeline, &before, sizeof(timeline)) == 0,
          "failed publication is atomic");
    CHECK(capture(players, 2, &actors, &timers, &two_players),
          "capture player-count change");
    CHECK(!native_arcade_presentation_timeline_publish(&timeline,
                                                       &two_players),
          "player-count change requires reset");

    CHECK(native_arcade_actors_init(&practice, NATIVE_ARCADE_RACE_PRACTICE,
                                    flat_ground, NULL),
          "practice fixture");
    CHECK(capture(players, 1, &practice, &timers, &practice_snapshot),
          "capture level change");
    CHECK(!native_arcade_presentation_timeline_publish(&timeline,
                                                       &practice_snapshot),
          "level change requires reset");
    generation_before_reset = timeline.current.generation;
    CHECK(native_arcade_presentation_timeline_reset(&timeline,
                                                    &practice_snapshot),
          "level-change reset");
    CHECK(practice_snapshot.generation == 0 &&
              timeline.current.generation == generation_before_reset + 1 &&
              timeline.previous.generation == timeline.current.generation &&
              timeline.previous.identity == timeline.current.identity,
          "level reset advances and owns identical previous/current values");
    ++player_spawn;
    CHECK(timeline.current.entities[PLAYER_0]
                  .render_identity.spawn_generation == player_spawn &&
              timeline.spawn_counters[PLAYER_0] == player_spawn &&
              timeline.current.entities[STEELIE_1]
                      .render_identity.spawn_generation == 0 &&
              timeline.spawn_counters[STEELIE_1] == steelie_spawn,
          "level reset allocates present identities and retains absent counters");
    check_pair(&timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, true,
               "post-level-reset player");

    CHECK(!native_arcade_presentation_pose_pair(
              &timeline, NATIVE_ARCADE_PRESENTATION_STEELIE,
              NATIVE_ARCADE_STEELIE_SLOTS, &pair),
          "out-of-range pose slot rejected");

    wrapped = timeline;
    wrapped.previous.generation = UINT64_MAX - 1;
    reseal(&wrapped.previous);
    wrapped.current.generation = UINT64_MAX;
    reseal(&wrapped.current);
    before = wrapped;
    CHECK(!native_arcade_presentation_timeline_publish(&wrapped,
                                                       &practice_snapshot),
          "generation wrap publication rejected");
    CHECK(memcmp(&wrapped, &before, sizeof(wrapped)) == 0,
          "generation wrap publication is atomic");
    CHECK(!native_arcade_presentation_timeline_reset(&wrapped,
                                                     &practice_snapshot),
          "generation wrap reset rejected");
    CHECK(memcmp(&wrapped, &before, sizeof(wrapped)) == 0,
          "generation wrap reset is atomic");
}

static void test_all_slot_spawn_generations_and_padding(void)
{
    NativeArcadeActors actors;
    NativeArcadeBody players[NATIVE_ARCADE_PLAYER_SLOTS];
    NativeArcadePresentationTimers timers;
    NativeArcadePresentationSnapshot candidate;
    NativeArcadePresentationSnapshot moved;
    NativeArcadePresentationSnapshot relocated;
    NativeArcadePresentationSnapshot poisoned;
    NativeArcadePresentationSnapshot spawn_candidate;
    NativeArcadePresentationTimeline timeline;
    NativeArcadePresentationTimeline before;
    NativeArcadePresentationTimeline reset_wrapped;
    NativeArcadePresentationPosePair pair;
    uint64_t stable[NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT];
    size_t slot;

    CHECK(fixture(&actors, players, &timers), "all-slot fixture");
    CHECK(native_arcade_actors_stream(&actors, -1, 0, NULL),
          "all-slot graph 0 spawn");
    CHECK(native_arcade_actors_stream(&actors, 14, 15, NULL),
          "all-slot graph 1 spawn");
    CHECK(native_arcade_actors_stream(&actors, 4, 5, NULL),
          "all-slot paths 0 and 1 spawn");
    CHECK(native_arcade_actors_stream(&actors, 5, 6, NULL),
          "all-slot path 2 spawn");
    CHECK(capture(players, 2, &actors, &timers, &candidate),
          "all-slot candidate capture");
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        CHECK(candidate.entities[slot].render_identity.spawn_generation == 0,
              "candidate slot %zu has canonical zero spawn generation", slot);
    }

    native_arcade_presentation_timeline_power_on(&timeline);
    CHECK(native_arcade_presentation_timeline_reset(&timeline, &candidate),
          "all-slot first reset");
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        bool present = slot != SLINKY_0;
        CHECK((timeline.current.entities[slot].present != 0) == present,
              "first reset slot %zu presence", slot);
        CHECK(timeline.current.entities[slot]
                      .render_identity.spawn_generation ==
                  (present ? UINT64_C(1) : UINT64_C(0)),
              "first reset slot %zu identity", slot);
        CHECK(timeline.spawn_counters[slot] ==
                  (present ? UINT64_C(1) : UINT64_C(0)),
              "first reset slot %zu retained counter", slot);
        stable[slot] = timeline.current.entities[slot]
                           .render_identity.spawn_generation;
    }
    CHECK(timeline.current.entities[SLINKY_3].render_identity.slot == 3 &&
              timeline.current.entities[SLINKY_3].source == 0 &&
              timeline.current.entities[SLINKY_3]
                      .render_identity.spawn_generation == 1,
          "fourth physical Slinky slot keeps path 0 and its own identity");

    ++players[0].x;
    ++players[1].x;
    ++actors.steelies[0].body.x;
    ++actors.steelies[1].body.x;
    ++actors.slinkies[1].x;
    ++actors.slinkies[2].x;
    ++actors.slinkies[3].x;
    CHECK(capture(players, 2, &actors, &timers, &moved),
          "all-slot movement capture");
    CHECK(publish_and_pin(&timeline, &moved, "all-slot movement"),
          "all-slot movement publish helper");
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        CHECK(timeline.current.entities[slot]
                      .render_identity.spawn_generation == stable[slot] &&
                  timeline.spawn_counters[slot] == stable[slot],
              "slot %zu lifetime identity is stable through movement", slot);
    }

    actors.slinkies[0] = actors.slinkies[1];
    actors.slinkies[1].active = 0;
    CHECK(capture(players, 2, &actors, &timers, &relocated),
          "relocated physical Slinky capture");
    CHECK(publish_and_pin(&timeline, &relocated,
                          "relocated physical Slinky"),
          "relocated physical Slinky publish helper");
    CHECK(timeline.current.entities[SLINKY_0].present == 1 &&
              timeline.current.entities[SLINKY_0].source == 2 &&
              timeline.current.entities[SLINKY_0]
                      .render_identity.spawn_generation == 1 &&
              timeline.current.entities[SLINKY_1].present == 0 &&
              timeline.current.entities[SLINKY_1]
                      .render_identity.spawn_generation == 0,
          "last physical slot allocates while vacated slot becomes canonical");
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        CHECK(timeline.spawn_counters[slot] == 1,
              "every fixed slot %zu has retained one allocation", slot);
    }

    CHECK(native_arcade_presentation_timeline_reset(&timeline, &relocated),
          "same-level explicit epoch reset");
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        bool present = slot != SLINKY_1;
        CHECK(timeline.current.entities[slot]
                      .render_identity.spawn_generation ==
                  (present ? UINT64_C(2) : UINT64_C(0)),
              "epoch reset slot %zu identity", slot);
        CHECK(timeline.spawn_counters[slot] ==
                  (present ? UINT64_C(2) : UINT64_C(1)),
              "epoch reset slot %zu counter", slot);
    }

    semantic_copy_with_padding(&poisoned, &timeline.current, UINT8_C(0xa5));
    CHECK(memcmp(&timeline.previous, &poisoned, sizeof(poisoned)) != 0,
          "poisoned timeline fixture differs only in object padding");
    timeline.current = poisoned;
    CHECK(memcmp(&timeline.previous, &timeline.current,
                 sizeof(timeline.current)) != 0,
          "public timeline holds semantically equal snapshots with distinct padding");
    CHECK(native_arcade_presentation_pose_pair(
              &timeline, NATIVE_ARCADE_PRESENTATION_PLAYER, 0, &pair),
          "public timeline validation ignores poisoned snapshot padding");
    CHECK(pair.continuous,
          "poisoned-padding reset publication remains continuous");
    CHECK(publish_and_pin(&timeline, &relocated, "poisoned padding"),
          "publication accepts semantically equal poisoned padding");

    reset_wrapped = timeline;
    reset_wrapped.spawn_counters[PLAYER_0] = UINT64_MAX;
    reset_wrapped.previous.entities[PLAYER_0]
        .render_identity.spawn_generation = UINT64_MAX;
    reset_wrapped.current.entities[PLAYER_0]
        .render_identity.spawn_generation = UINT64_MAX;
    reseal(&reset_wrapped.previous);
    reseal(&reset_wrapped.current);
    before = reset_wrapped;
    CHECK(!native_arcade_presentation_timeline_reset(&reset_wrapped,
                                                     &relocated),
          "epoch reset rejects per-slot spawn generation wrap");
    CHECK(memcmp(&reset_wrapped, &before, sizeof(before)) == 0,
          "spawn-generation wrap reset is atomic");

    timeline.spawn_counters[SLINKY_1] = UINT64_MAX;
    before = timeline;
    actors.slinkies[1] = actors.slinkies[0];
    actors.slinkies[0].active = 0;
    CHECK(capture(players, 2, &actors, &timers, &spawn_candidate),
          "wrapped absent-to-live candidate capture");
    CHECK(!native_arcade_presentation_timeline_publish(&timeline,
                                                       &spawn_candidate),
          "absent-to-live rejects per-slot spawn generation wrap");
    CHECK(memcmp(&timeline, &before, sizeof(before)) == 0,
          "spawn-generation wrap publication is atomic");
}

int main(void)
{
    test_exact_visibility();
    test_actor_visibility_and_slots();
    test_identity_and_validation();
    test_capture_failures_are_atomic();
    test_timeline_transitions();
    test_all_slot_spawn_generations_and_padding();
    if (failures != 0) {
        fprintf(stderr, "%d native arcade presentation test(s) failed\n",
                failures);
        return 1;
    }
    puts("native arcade presentation tests passed");
    return 0;
}
