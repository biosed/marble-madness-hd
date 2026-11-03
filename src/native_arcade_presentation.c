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
    entity->kind = (uint8_t)kind;
    entity->slot = slot;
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
    entity->kind = NATIVE_ARCADE_PRESENTATION_SLINKY;
    entity->slot = slot;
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
    hash = hash_byte(hash, entity->kind);
    hash = hash_byte(hash, entity->slot);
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
    hash = hash_domain(hash, "native-arcade-presentation-v1");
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
    return entity->kind == (uint8_t)kind && entity->slot == slot &&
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
    if (entity->active == 0 || entity->animation != 0 ||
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
        return entity->source == entity->slot && entity->shatter_tick == 0 &&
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
    return native_arcade_presentation_identity(snapshot) == snapshot->identity;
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
        entity->kind = NATIVE_ARCADE_PRESENTATION_PLAYER;
        entity->slot = (uint8_t)slot;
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

static bool published_timeline_valid(
    const NativeArcadePresentationTimeline *timeline)
{
    if (timeline == NULL || !timeline->initialized ||
        !native_arcade_presentation_snapshot_valid(&timeline->previous) ||
        !native_arcade_presentation_snapshot_valid(&timeline->current) ||
        timeline->previous.generation == 0 ||
        timeline->current.generation == 0 ||
        timeline->previous.race != timeline->current.race ||
        timeline->previous.player_count != timeline->current.player_count ||
        timeline->previous.generation > timeline->current.generation) {
        return false;
    }
    if (timeline->previous.generation == timeline->current.generation) {
        return memcmp(&timeline->previous, &timeline->current,
                      sizeof(timeline->previous)) == 0;
    }
    return timeline->current.generation - timeline->previous.generation == 1;
}

static bool publish_candidate(
    NativeArcadePresentationSnapshot *publication,
    const NativeArcadePresentationSnapshot *candidate,
    uint64_t generation)
{
    if (publication == NULL || candidate == NULL || generation == 0 ||
        candidate->generation != 0 ||
        !native_arcade_presentation_snapshot_valid(candidate)) {
        return false;
    }
    *publication = *candidate;
    publication->generation = generation;
    publication->identity = native_arcade_presentation_identity(publication);
    return native_arcade_presentation_snapshot_valid(publication);
}

bool native_arcade_presentation_timeline_reset(
    NativeArcadePresentationTimeline *timeline,
    const NativeArcadePresentationSnapshot *snapshot)
{
    NativeArcadePresentationTimeline next;
    NativeArcadePresentationSnapshot publication;
    uint64_t generation;
    if (timeline == NULL || snapshot == NULL || snapshot->generation != 0 ||
        !native_arcade_presentation_snapshot_valid(snapshot)) {
        return false;
    }
    if (timeline->initialized) {
        if (!published_timeline_valid(timeline) ||
            timeline->current.generation == UINT64_MAX) {
            return false;
        }
        generation = timeline->current.generation + 1;
    } else {
        generation = 1;
    }
    if (!publish_candidate(&publication, snapshot, generation)) return false;
    memset(&next, 0, sizeof(next));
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
    if (!published_timeline_valid(timeline) || snapshot == NULL ||
        snapshot->generation != 0 ||
        !native_arcade_presentation_snapshot_valid(snapshot) ||
        timeline->current.generation == UINT64_MAX ||
        snapshot->race != timeline->current.race ||
        snapshot->player_count != timeline->current.player_count) {
        return false;
    }
    if (!publish_candidate(&publication, snapshot,
                           timeline->current.generation + 1)) {
        return false;
    }
    next = *timeline;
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
    NativeArcadePresentationPose pose = {
        entity->present,
        entity->visible,
        entity->mode,
        entity->source,
        entity->x,
        entity->y,
        entity->z,
    };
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
                      previous->source == current->source;
    if (!next.continuous) next.previous = next.current;
    *pair = next;
    return true;
}
