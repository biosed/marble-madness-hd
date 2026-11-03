#include "native_arcade_presentation.h"

#include <string.h>

_Static_assert(NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT == 8,
               "unexpected arcade presentation slot count");

enum {
    NATIVE_ARCADE_PRESENTATION_SLINKY_SOURCE_COUNT = 3,
    NATIVE_ARCADE_PRESENTATION_SHATTER_BODY_TICKS = 2,
    NATIVE_ARCADE_PRESENTATION_SHATTER_FRAMES = 32,
};

static uint64_t hash_byte(uint64_t hash, uint8_t value)
{
    return (hash ^ value) * UINT64_C(1099511628211);
}

static uint64_t hash_u16(uint64_t hash, uint16_t value)
{
    hash = hash_byte(hash, (uint8_t)value);
    return hash_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t hash_u32(uint64_t hash, uint32_t value)
{
    hash = hash_u16(hash, (uint16_t)value);
    return hash_u16(hash, (uint16_t)(value >> 16));
}

static uint64_t hash_u64(uint64_t hash, uint64_t value)
{
    hash = hash_u32(hash, (uint32_t)value);
    return hash_u32(hash, (uint32_t)(value >> 32));
}

static uint64_t hash_domain(uint64_t hash, const char *domain)
{
    while (*domain != '\0') {
        hash = hash_byte(hash, (uint8_t)*domain);
        ++domain;
    }
    return hash;
}

static size_t player_flat(size_t slot)
{
    return slot;
}

static size_t steelie_flat(size_t slot)
{
    return NATIVE_ARCADE_PLAYER_SLOTS + slot;
}

static size_t slinky_flat(size_t slot)
{
    return NATIVE_ARCADE_PLAYER_SLOTS + NATIVE_ARCADE_STEELIE_SLOTS + slot;
}

static bool draw_suppressed(const NativeArcadeBody *body, uint8_t tag_timer)
{
    return body->surface_tag != 0 && body->surface_tag != UINT8_C(0x0a) &&
           tag_timer != UINT8_C(0xff) && body->state != UINT8_C(9) &&
           body->state != UINT8_C(10) && body->state != UINT8_C(11);
}

static NativeArcadePresentationMode player_mode(
    const NativeArcadeBody *body, uint8_t tag_timer)
{
    if (body->active == NATIVE_ARCADE_BODY_ABSENT) {
        return NATIVE_ARCADE_PRESENTATION_ABSENT;
    }
    if (body->state == NATIVE_ARCADE_MARBLE_SWALLOWED) {
        return NATIVE_ARCADE_PRESENTATION_SWALLOWED;
    }
    if (body->state == NATIVE_ARCADE_MARBLE_SHATTERING) {
        return NATIVE_ARCADE_PRESENTATION_SHATTER;
    }
    if (draw_suppressed(body, tag_timer)) {
        return NATIVE_ARCADE_PRESENTATION_HIDDEN;
    }
    return NATIVE_ARCADE_PRESENTATION_LIVE;
}

static NativeArcadePresentationMode steelie_mode(
    const NativeArcadeBody *body, uint8_t tag_timer)
{
    if (body->active == NATIVE_ARCADE_BODY_ABSENT) {
        return NATIVE_ARCADE_PRESENTATION_ABSENT;
    }
    if (body->active == NATIVE_ARCADE_BODY_DYING ||
        body->state == NATIVE_ARCADE_STEELIE_SHATTER) {
        return NATIVE_ARCADE_PRESENTATION_SHATTER;
    }
    if (draw_suppressed(body, tag_timer)) {
        return NATIVE_ARCADE_PRESENTATION_HIDDEN;
    }
    return NATIVE_ARCADE_PRESENTATION_LIVE;
}

static bool mode_visible(NativeArcadePresentationMode mode)
{
    return mode == NATIVE_ARCADE_PRESENTATION_LIVE ||
           mode == NATIVE_ARCADE_PRESENTATION_SHATTER;
}

static void capture_body(NativeArcadePresentationEntity *entity,
                         NativeArcadePresentationKind kind,
                         uint8_t slot,
                         uint8_t source,
                         const NativeArcadeBody *body,
                         uint8_t tag_timer,
                         NativeArcadePresentationMode mode)
{
    entity->render_identity.kind = (uint8_t)kind;
    entity->render_identity.slot = slot;
    if (body->active == NATIVE_ARCADE_BODY_ABSENT) return;
    entity->present = 1;
    entity->visible = mode_visible(mode) ? UINT8_C(1) : UINT8_C(0);
    entity->mode = (uint8_t)mode;
    entity->source = source;
    entity->active = body->active;
    entity->state = body->state;
    entity->layer = body->layer;
    entity->support = body->support;
    entity->surface_tag = body->surface_tag;
    entity->tag_timer = tag_timer;
    entity->x = body->x;
    entity->y = body->y;
    entity->z = body->z;
    entity->velocity_x = body->velocity_x;
    entity->velocity_y = body->velocity_y;
    entity->velocity_z = body->velocity_z;
}

static void capture_player(NativeArcadePresentationEntity *entity,
                           uint8_t slot,
                           const NativeArcadeBody *body,
                           uint8_t tag_timer)
{
    capture_body(entity, NATIVE_ARCADE_PRESENTATION_PLAYER, slot, slot,
                 body, tag_timer, player_mode(body, tag_timer));
}

static void capture_steelie(NativeArcadePresentationEntity *entity,
                            uint8_t slot,
                            const NativeArcadeSteelie *steelie,
                            uint8_t tag_timer)
{
    capture_body(entity, NATIVE_ARCADE_PRESENTATION_STEELIE, slot,
                 steelie->graph, &steelie->body, tag_timer,
                 steelie_mode(&steelie->body, tag_timer));
    if (entity->mode == NATIVE_ARCADE_PRESENTATION_SHATTER) {
        entity->shatter_tick = steelie->shatter_tick;
        entity->shatter_frame = steelie->shatter_frame;
    }
}

static void capture_slinky(NativeArcadePresentationEntity *entity,
                           uint8_t slot,
                           const NativeArcadeSlinky *slinky)
{
    NativeArcadeSlinkyBox box;
    entity->render_identity.kind = NATIVE_ARCADE_PRESENTATION_SLINKY;
    entity->render_identity.slot = slot;
    if (slinky->active == 0) return;
    box = native_arcade_slinky_box(slinky);
    entity->present = 1;
    entity->visible = 1;
    entity->mode = NATIVE_ARCADE_PRESENTATION_LIVE;
    entity->source = slinky->path;
    entity->active = slinky->active;
    entity->state = slinky->state;
    entity->layer = slinky->layer;
    entity->x = slinky->x;
    entity->y = slinky->y;
    entity->z = slinky->z;
    entity->velocity_x = slinky->velocity_x;
    entity->velocity_y = slinky->velocity_y;
    entity->animation = slinky->anim;
    entity->animation_frame = slinky->anim_cursor;
    entity->frame_box = box;
}

static uint64_t hash_entity(uint64_t hash,
                            const NativeArcadePresentationEntity *entity)
{
    hash = hash_byte(hash, entity->render_identity.kind);
    hash = hash_byte(hash, entity->render_identity.slot);
    hash = hash_u64(hash, entity->render_identity.spawn_generation);
    hash = hash_byte(hash, entity->present);
    hash = hash_byte(hash, entity->visible);
    hash = hash_byte(hash, entity->mode);
    hash = hash_byte(hash, entity->source);
    hash = hash_byte(hash, entity->active);
    hash = hash_byte(hash, entity->state);
    hash = hash_byte(hash, entity->layer);
    hash = hash_byte(hash, entity->support);
    hash = hash_byte(hash, entity->surface_tag);
    hash = hash_byte(hash, entity->tag_timer);
    hash = hash_u32(hash, (uint32_t)entity->x);
    hash = hash_u32(hash, (uint32_t)entity->y);
    hash = hash_u32(hash, (uint32_t)entity->z);
    hash = hash_u32(hash, (uint32_t)entity->velocity_x);
    hash = hash_u32(hash, (uint32_t)entity->velocity_y);
    hash = hash_u32(hash, (uint32_t)entity->velocity_z);
    hash = hash_byte(hash, entity->animation);
    hash = hash_u16(hash, (uint16_t)entity->animation_frame);
    hash = hash_byte(hash, (uint8_t)entity->frame_box.x);
    hash = hash_byte(hash, (uint8_t)entity->frame_box.y);
    hash = hash_byte(hash, (uint8_t)entity->frame_box.width);
    hash = hash_byte(hash, (uint8_t)entity->frame_box.height);
    hash = hash_byte(hash, entity->shatter_tick);
    return hash_byte(hash, entity->shatter_frame);
}

uint64_t native_arcade_presentation_identity(
    const NativeArcadePresentationSnapshot *snapshot)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t slot;
    if (snapshot == NULL) return 0;
    hash = hash_domain(hash, "native-arcade-presentation-v2");
    hash = hash_u64(hash, snapshot->generation);
    hash = hash_u16(hash, snapshot->schema_major);
    hash = hash_u16(hash, snapshot->schema_minor);
    hash = hash_byte(hash, snapshot->race);
    hash = hash_byte(hash, snapshot->player_count);
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        hash = hash_entity(hash, &snapshot->entities[slot]);
    }
    return hash;
}

static bool entity_zero_except_identity(
    const NativeArcadePresentationEntity *entity)
{
    return entity->present == 0 && entity->visible == 0 &&
           entity->render_identity.spawn_generation == 0 &&
           entity->mode == NATIVE_ARCADE_PRESENTATION_ABSENT &&
           entity->source == 0 && entity->active == 0 && entity->state == 0 &&
           entity->layer == 0 && entity->support == 0 &&
           entity->surface_tag == 0 && entity->tag_timer == 0 &&
           entity->x == 0 && entity->y == 0 && entity->z == 0 &&
           entity->velocity_x == 0 && entity->velocity_y == 0 &&
           entity->velocity_z == 0 && entity->animation == 0 &&
           entity->animation_frame == 0 && entity->frame_box.x == 0 &&
           entity->frame_box.y == 0 && entity->frame_box.width == 0 &&
           entity->frame_box.height == 0 && entity->shatter_tick == 0 &&
           entity->shatter_frame == 0;
}

static bool entity_header_valid(
    const NativeArcadePresentationEntity *entity,
    NativeArcadePresentationKind kind,
    uint8_t slot)
{
    return entity->render_identity.kind == (uint8_t)kind &&
           entity->render_identity.slot == slot &&
           entity->present <= 1 && entity->visible <= 1 &&
           entity->mode <= NATIVE_ARCADE_PRESENTATION_SHATTER;
}

static bool body_entity_valid(
    const NativeArcadePresentationEntity *entity,
    NativeArcadePresentationKind kind)
{
    NativeArcadePresentationMode expected;
    NativeArcadeBody body = {0};
    if (entity->present == 0) return entity_zero_except_identity(entity);
    if (entity->active == 0 ||
        entity->support > NATIVE_ARCADE_SUPPORT_AIRBORNE ||
        entity->animation != 0 ||
        entity->animation_frame != 0 || entity->frame_box.x != 0 ||
        entity->frame_box.y != 0 || entity->frame_box.width != 0 ||
        entity->frame_box.height != 0) {
        return false;
    }
    body.active = entity->active;
    body.state = entity->state;
    body.surface_tag = entity->surface_tag;
    expected = kind == NATIVE_ARCADE_PRESENTATION_PLAYER
                   ? player_mode(&body, entity->tag_timer)
                   : steelie_mode(&body, entity->tag_timer);
    if (entity->mode != (uint8_t)expected ||
        entity->visible != (mode_visible(expected) ? UINT8_C(1) : UINT8_C(0))) {
        return false;
    }
    if (kind == NATIVE_ARCADE_PRESENTATION_PLAYER) {
        return entity->source == entity->render_identity.slot &&
               entity->active <= NATIVE_ARCADE_BODY_STATE_3 &&
               entity->shatter_tick == 0 &&
               entity->shatter_frame == 0;
    }
    if (entity->source >= NATIVE_ARCADE_STEELIE_SLOTS) return false;
    if (expected == NATIVE_ARCADE_PRESENTATION_SHATTER) {
        return entity->active == NATIVE_ARCADE_BODY_DYING &&
               entity->state == NATIVE_ARCADE_STEELIE_SHATTER &&
               entity->shatter_tick <
                   NATIVE_ARCADE_PRESENTATION_SHATTER_BODY_TICKS &&
               entity->shatter_frame <
                   NATIVE_ARCADE_PRESENTATION_SHATTER_FRAMES;
    }
    return entity->active == NATIVE_ARCADE_BODY_LIVE &&
           entity->state >= NATIVE_ARCADE_STEELIE_PATROL &&
           entity->state <= NATIVE_ARCADE_STEELIE_STUNNED &&
           entity->shatter_tick == 0 && entity->shatter_frame == 0;
}

static bool slinky_entity_valid(
    const NativeArcadePresentationEntity *entity)
{
    NativeArcadeSlinky probe = {0};
    NativeArcadeSlinkyBox expected;

    if (entity->present == 0) return entity_zero_except_identity(entity);
    if (entity->visible != 1 ||
        entity->mode != NATIVE_ARCADE_PRESENTATION_LIVE ||
        entity->source >= NATIVE_ARCADE_PRESENTATION_SLINKY_SOURCE_COUNT ||
        entity->active != 1 ||
        entity->state > NATIVE_ARCADE_SLINKY_MISS || entity->support != 0 ||
        entity->surface_tag != 0 || entity->tag_timer != 0 ||
        entity->velocity_z != 0 || entity->shatter_tick != 0 ||
        entity->shatter_frame != 0 ||
        entity->animation >= NATIVE_ARCADE_SLINKY_ANIM_COUNT ||
        entity->animation_frame < 0) {
        return false;
    }
    probe.anim = entity->animation;
    probe.anim_cursor = entity->animation_frame;
    expected = native_arcade_slinky_box(&probe);
    return entity->frame_box.x == expected.x &&
           entity->frame_box.y == expected.y &&
           entity->frame_box.width == expected.width &&
           entity->frame_box.height == expected.height &&
           expected.width != 0 && expected.height != 0;
}

static bool snapshot_spawn_generations_valid(
    const NativeArcadePresentationSnapshot *snapshot)
{
    size_t slot;

    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        const NativeArcadePresentationEntity *entity =
            &snapshot->entities[slot];
        if (snapshot->generation == 0) {
            if (entity->render_identity.spawn_generation != 0) return false;
        } else if ((entity->present != 0) !=
                   (entity->render_identity.spawn_generation != 0)) {
            return false;
        }
    }
    return true;
}

bool native_arcade_presentation_snapshot_valid(
    const NativeArcadePresentationSnapshot *snapshot)
{
    size_t slot;
    if (snapshot == NULL || snapshot->identity == 0 ||
        snapshot->schema_major != NATIVE_ARCADE_PRESENTATION_SCHEMA_MAJOR ||
        snapshot->schema_minor != NATIVE_ARCADE_PRESENTATION_SCHEMA_MINOR ||
        snapshot->race > NATIVE_ARCADE_RACE_BEGINNER ||
        snapshot->player_count < 1 ||
        snapshot->player_count > NATIVE_ARCADE_PLAYER_SLOTS ||
        snapshot->reserved[0] != 0 || snapshot->reserved[1] != 0) {
        return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_PLAYER_SLOTS; ++slot) {
        const NativeArcadePresentationEntity *entity =
            &snapshot->entities[player_flat(slot)];
        if (!entity_header_valid(entity, NATIVE_ARCADE_PRESENTATION_PLAYER,
                                 (uint8_t)slot) ||
            !body_entity_valid(entity, NATIVE_ARCADE_PRESENTATION_PLAYER) ||
            (slot >= snapshot->player_count && entity->present != 0)) {
            return false;
        }
    }
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        const NativeArcadePresentationEntity *entity =
            &snapshot->entities[steelie_flat(slot)];
        if (!entity_header_valid(entity, NATIVE_ARCADE_PRESENTATION_STEELIE,
                                 (uint8_t)slot) ||
            !body_entity_valid(entity, NATIVE_ARCADE_PRESENTATION_STEELIE)) {
            return false;
        }
    }
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        const NativeArcadePresentationEntity *entity =
            &snapshot->entities[slinky_flat(slot)];
        if (!entity_header_valid(entity, NATIVE_ARCADE_PRESENTATION_SLINKY,
                                 (uint8_t)slot) ||
            !slinky_entity_valid(entity)) {
            return false;
        }
    }
    return snapshot_spawn_generations_valid(snapshot) &&
           native_arcade_presentation_identity(snapshot) == snapshot->identity;
}

bool native_arcade_presentation_capture(
    const NativeArcadeBody *players,
    size_t player_count,
    const NativeArcadeActors *actors,
    const NativeArcadePresentationTimers *timers,
    NativeArcadePresentationSnapshot *output)
{
    NativeArcadePresentationSnapshot snapshot = {0};
    size_t slot;
    if (players == NULL || actors == NULL || timers == NULL || output == NULL ||
        player_count < 1 ||
        player_count > NATIVE_ARCADE_PLAYER_SLOTS ||
        !native_arcade_actors_valid(actors)) {
        return false;
    }
    for (slot = 0; slot < player_count; ++slot) {
        if (players[slot].index != slot) return false;
    }
    snapshot.schema_major = NATIVE_ARCADE_PRESENTATION_SCHEMA_MAJOR;
    snapshot.schema_minor = NATIVE_ARCADE_PRESENTATION_SCHEMA_MINOR;
    snapshot.race = actors->race;
    snapshot.player_count = (uint8_t)player_count;
    for (slot = 0; slot < NATIVE_ARCADE_PLAYER_SLOTS; ++slot) {
        NativeArcadePresentationEntity *entity =
            &snapshot.entities[player_flat(slot)];
        entity->render_identity.kind = NATIVE_ARCADE_PRESENTATION_PLAYER;
        entity->render_identity.slot = (uint8_t)slot;
        if (slot < player_count) {
            capture_player(entity, (uint8_t)slot, &players[slot],
                           timers->players[slot]);
        }
    }
    for (slot = 0; slot < NATIVE_ARCADE_STEELIE_SLOTS; ++slot) {
        capture_steelie(&snapshot.entities[steelie_flat(slot)],
                        (uint8_t)slot, &actors->steelies[slot],
                        timers->steelies[slot]);
    }
    for (slot = 0; slot < NATIVE_ARCADE_SLINKY_SLOTS; ++slot) {
        capture_slinky(&snapshot.entities[slinky_flat(slot)],
                       (uint8_t)slot, &actors->slinkies[slot]);
    }
    snapshot.identity = native_arcade_presentation_identity(&snapshot);
    if (!native_arcade_presentation_snapshot_valid(&snapshot)) return false;
    *output = snapshot;
    return true;
}

void native_arcade_presentation_timeline_power_on(
    NativeArcadePresentationTimeline *timeline)
{
    if (timeline == NULL) return;
    memset(timeline, 0, sizeof(*timeline));
}

static bool render_identity_equal(
    const NativeArcadePresentationRenderIdentity *first,
    const NativeArcadePresentationRenderIdentity *second)
{
    return first->kind == second->kind && first->slot == second->slot &&
           first->spawn_generation == second->spawn_generation;
}

static bool entity_semantically_equal(
    const NativeArcadePresentationEntity *first,
    const NativeArcadePresentationEntity *second)
{
    return render_identity_equal(&first->render_identity,
                                 &second->render_identity) &&
           first->present == second->present &&
           first->visible == second->visible && first->mode == second->mode &&
           first->source == second->source && first->active == second->active &&
           first->state == second->state && first->layer == second->layer &&
           first->support == second->support &&
           first->surface_tag == second->surface_tag &&
           first->tag_timer == second->tag_timer && first->x == second->x &&
           first->y == second->y && first->z == second->z &&
           first->velocity_x == second->velocity_x &&
           first->velocity_y == second->velocity_y &&
           first->velocity_z == second->velocity_z &&
           first->animation == second->animation &&
           first->animation_frame == second->animation_frame &&
           first->frame_box.x == second->frame_box.x &&
           first->frame_box.y == second->frame_box.y &&
           first->frame_box.width == second->frame_box.width &&
           first->frame_box.height == second->frame_box.height &&
           first->shatter_tick == second->shatter_tick &&
           first->shatter_frame == second->shatter_frame;
}

static bool snapshot_semantically_equal(
    const NativeArcadePresentationSnapshot *first,
    const NativeArcadePresentationSnapshot *second)
{
    size_t slot;

    if (first->identity != second->identity ||
        first->generation != second->generation ||
        first->schema_major != second->schema_major ||
        first->schema_minor != second->schema_minor ||
        first->race != second->race ||
        first->player_count != second->player_count ||
        first->reserved[0] != second->reserved[0] ||
        first->reserved[1] != second->reserved[1]) {
        return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        if (!entity_semantically_equal(&first->entities[slot],
                                       &second->entities[slot])) {
            return false;
        }
    }
    return true;
}

static bool capture_candidate_valid(
    const NativeArcadePresentationSnapshot *candidate)
{
    size_t slot;

    if (candidate == NULL || candidate->generation != 0 ||
        !native_arcade_presentation_snapshot_valid(candidate)) {
        return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        if (candidate->entities[slot].render_identity.spawn_generation != 0) {
            return false;
        }
    }
    return true;
}

static bool publication_snapshot_valid(
    const NativeArcadePresentationSnapshot *publication)
{
    size_t slot;

    if (publication == NULL || publication->generation == 0 ||
        !native_arcade_presentation_snapshot_valid(publication)) {
        return false;
    }
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        const NativeArcadePresentationEntity *entity =
            &publication->entities[slot];
        if ((entity->present != 0) !=
            (entity->render_identity.spawn_generation != 0)) {
            return false;
        }
    }
    return true;
}

static bool timeline_spawn_state_valid(
    const NativeArcadePresentationTimeline *timeline)
{
    size_t slot;

    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        const NativeArcadePresentationEntity *previous =
            &timeline->previous.entities[slot];
        const NativeArcadePresentationEntity *current =
            &timeline->current.entities[slot];
        uint64_t counter = timeline->spawn_counters[slot];

        if (current->present != 0 &&
            current->render_identity.spawn_generation != counter) {
            return false;
        }
        if (current->present == 0 && previous->present != 0 &&
            previous->render_identity.spawn_generation != counter) {
            return false;
        }
        if (previous->present != 0 && current->present != 0) {
            uint64_t previous_generation =
                previous->render_identity.spawn_generation;
            uint64_t current_generation =
                current->render_identity.spawn_generation;
            if (previous->source == current->source) {
                if (previous_generation != current_generation) return false;
            } else if (previous_generation == UINT64_MAX ||
                       current_generation != previous_generation + 1) {
                return false;
            }
        }
    }
    return true;
}

static bool published_timeline_valid(
    const NativeArcadePresentationTimeline *timeline)
{
    if (timeline == NULL || !timeline->initialized ||
        !publication_snapshot_valid(&timeline->previous) ||
        !publication_snapshot_valid(&timeline->current) ||
        timeline->previous.race != timeline->current.race ||
        timeline->previous.player_count != timeline->current.player_count ||
        timeline->previous.generation > timeline->current.generation ||
        !timeline_spawn_state_valid(timeline)) {
        return false;
    }
    if (timeline->previous.generation == timeline->current.generation) {
        return snapshot_semantically_equal(&timeline->previous,
                                           &timeline->current);
    }
    return timeline->current.generation - timeline->previous.generation == 1;
}

static bool allocate_spawn_generation(
    NativeArcadePresentationTimeline *timeline,
    size_t slot,
    NativeArcadePresentationEntity *entity)
{
    if (timeline->spawn_counters[slot] == UINT64_MAX) return false;
    ++timeline->spawn_counters[slot];
    entity->render_identity.spawn_generation =
        timeline->spawn_counters[slot];
    return true;
}

static bool seal_publication(
    NativeArcadePresentationSnapshot *publication,
    uint64_t generation)
{
    if (publication == NULL || generation == 0) return false;
    publication->generation = generation;
    publication->identity = native_arcade_presentation_identity(publication);
    return publication_snapshot_valid(publication);
}

bool native_arcade_presentation_timeline_reset(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *snapshot)
{
    NativeArcadePresentationTimeline next;
    NativeArcadePresentationSnapshot publication;
    uint64_t generation;
    size_t slot;
    if (timeline == NULL || !capture_candidate_valid(snapshot)) {
        return false;
    }
    if (timeline->initialized) {
        if (!published_timeline_valid(timeline) ||
            timeline->current.generation == UINT64_MAX) {
            return false;
        }
        generation = timeline->current.generation + 1;
        next = *timeline;
    } else {
        generation = 1;
        memset(&next, 0, sizeof(next));
    }
    publication = *snapshot;
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        if (publication.entities[slot].present != 0 &&
            !allocate_spawn_generation(&next, slot,
                                       &publication.entities[slot])) {
            return false;
        }
    }
    if (!seal_publication(&publication, generation)) return false;
    next.previous = publication;
    next.current = publication;
    next.initialized = true;
    *timeline = next;
    return true;
}

bool native_arcade_presentation_timeline_publish(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *snapshot)
{
    NativeArcadePresentationTimeline next;
    NativeArcadePresentationSnapshot publication;
    size_t slot;
    if (!published_timeline_valid(timeline) ||
        !capture_candidate_valid(snapshot) ||
        timeline->current.generation == UINT64_MAX ||
        snapshot->race != timeline->current.race ||
        snapshot->player_count != timeline->current.player_count) {
        return false;
    }
    next = *timeline;
    publication = *snapshot;
    for (slot = 0; slot < NATIVE_ARCADE_PRESENTATION_ENTITY_COUNT; ++slot) {
        NativeArcadePresentationEntity *entity = &publication.entities[slot];
        const NativeArcadePresentationEntity *current =
            &timeline->current.entities[slot];
        if (entity->present == 0) continue;
        if (current->present != 0 && current->source == entity->source) {
            entity->render_identity.spawn_generation =
                current->render_identity.spawn_generation;
        } else if (!allocate_spawn_generation(&next, slot, entity)) {
            return false;
        }
    }
    if (!seal_publication(&publication,
                          timeline->current.generation + 1)) {
        return false;
    }
    next.previous = timeline->current;
    next.current = publication;
    *timeline = next;
    return true;
}

static bool entity_index(NativeArcadePresentationKind kind,
                         uint8_t slot,
                         size_t *index)
{
    if (index == NULL) return false;
    if (kind == NATIVE_ARCADE_PRESENTATION_PLAYER &&
        slot < NATIVE_ARCADE_PLAYER_SLOTS) {
        *index = player_flat(slot);
        return true;
    }
    if (kind == NATIVE_ARCADE_PRESENTATION_STEELIE &&
        slot < NATIVE_ARCADE_STEELIE_SLOTS) {
        *index = steelie_flat(slot);
        return true;
    }
    if (kind == NATIVE_ARCADE_PRESENTATION_SLINKY &&
        slot < NATIVE_ARCADE_SLINKY_SLOTS) {
        *index = slinky_flat(slot);
        return true;
    }
    return false;
}

static NativeArcadePresentationPose pose_of(
    const NativeArcadePresentationEntity *entity)
{
    NativeArcadePresentationPose pose = {0};
    pose.render_identity = entity->render_identity;
    pose.present = entity->present;
    pose.visible = entity->visible;
    pose.mode = entity->mode;
    pose.source = entity->source;
    pose.x = entity->x;
    pose.y = entity->y;
    pose.z = entity->z;
    return pose;
}

bool native_arcade_presentation_pose_pair(
    const NativeArcadePresentationTimeline *timeline,
    NativeArcadePresentationKind kind,
    uint8_t slot,
    NativeArcadePresentationPosePair *pair)
{
    NativeArcadePresentationPosePair next;
    const NativeArcadePresentationEntity *previous;
    const NativeArcadePresentationEntity *current;
    size_t index;
    if (pair == NULL || !published_timeline_valid(timeline) ||
        !entity_index(kind, slot, &index)) {
        return false;
    }
    previous = &timeline->previous.entities[index];
    current = &timeline->current.entities[index];
    next.previous = pose_of(previous);
    next.current = pose_of(current);
    next.continuous = previous->present != 0 && current->present != 0 &&
                      previous->visible != 0 && current->visible != 0 &&
                      render_identity_equal(&previous->render_identity,
                                            &current->render_identity);
    if (!next.continuous) next.previous = next.current;
    *pair = next;
    return true;
}
