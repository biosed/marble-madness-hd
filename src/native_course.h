#ifndef MARBLE_NATIVE_COURSE_H
#define MARBLE_NATIVE_COURSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Immutable arcade-course format, version 1.0.
 *
 * Source geometry uses signed Q24.8 world coordinates.  Runtime sampling
 * converts those integers to doubles/floats, but never mutates or owns the
 * arrays referenced by NativeCourseAsset.
 */
enum {
    /* Integer spelling of ASCII "MCRS"; generated C uses this exact value. */
    NATIVE_COURSE_MAGIC = 0x4d435253,
    NATIVE_COURSE_VERSION_MAJOR = 1,
    NATIVE_COURSE_VERSION_MINOR = 0,
    NATIVE_COURSE_VERSION_MINOR_EXTENDED = 1,
    NATIVE_COURSE_Q_SHIFT = 8,
    NATIVE_COURSE_Q_ONE = 1 << NATIVE_COURSE_Q_SHIFT,
    NATIVE_COURSE_V1_CELL_SIZE_Q = 64,
    NATIVE_COURSE_MIN_UNDERPASS_CLEARANCE_Q = 384,
    NATIVE_COURSE_MAX_PATCHES = 64,
    NATIVE_COURSE_MAX_PATCH_DIMENSION = 512,
    NATIVE_COURSE_MAX_CELLS = 262144,
    NATIVE_COURSE_MAX_ANCHORS = 512,
    /* Conservative preview threshold: four raw height units. */
    NATIVE_COURSE_ARCADE_RISER_MIN_Q = 32,
};

#define NATIVE_COURSE_INVALID_ID UINT32_MAX

typedef enum NativeCourseId {
    NATIVE_COURSE_ID_PRACTICE = 1,
    NATIVE_COURSE_ID_BEGINNER = 2,
    NATIVE_COURSE_ID_INTERMEDIATE = 3,
    NATIVE_COURSE_ID_AERIAL = 4,
    NATIVE_COURSE_ID_SILLY = 5,
    NATIVE_COURSE_ID_ULTIMATE = 6,
} NativeCourseId;

typedef enum NativeCourseFeature {
    NATIVE_COURSE_FEATURE_LAYERED_PATCHES = UINT32_C(1) << 0,
    NATIVE_COURSE_FEATURE_EXPLICIT_WALLS  = UINT32_C(1) << 1,
    NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE = UINT32_C(1) << 2,
    NATIVE_COURSE_FEATURE_CELL_CORNERS    = UINT32_C(1) << 3,
    NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 = UINT32_C(1) << 4,
    NATIVE_COURSE_FEATURE_RENDER_MASKS     = UINT32_C(1) << 5,
    NATIVE_COURSE_FEATURE_ZERO_SENTINEL    = UINT32_C(1) << 6,
    NATIVE_COURSE_FEATURE_TERRAIN_RISERS   = UINT32_C(1) << 7,
    NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES = UINT32_C(1) << 8,
    NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS = UINT32_C(1) << 9,
} NativeCourseFeature;

#define NATIVE_COURSE_SUPPORTED_FEATURES                                 \
    (NATIVE_COURSE_FEATURE_LAYERED_PATCHES |                              \
     NATIVE_COURSE_FEATURE_EXPLICIT_WALLS |                               \
     NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE |                              \
     NATIVE_COURSE_FEATURE_CELL_CORNERS |                               \
     NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |                           \
     NATIVE_COURSE_FEATURE_RENDER_MASKS |                               \
     NATIVE_COURSE_FEATURE_ZERO_SENTINEL |                              \
     NATIVE_COURSE_FEATURE_TERRAIN_RISERS |                             \
     NATIVE_COURSE_FEATURE_WALL_COLLISION_BOXES |                       \
     NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS)

typedef enum NativeCourseTypeFlag {
    NATIVE_COURSE_TYPE_RENDER_TOP     = UINT32_C(1) << 0,
    NATIVE_COURSE_TYPE_TOP_COLLISION  = UINT32_C(1) << 1,
    NATIVE_COURSE_TYPE_LETHAL_ACID    = UINT32_C(1) << 2,
    NATIVE_COURSE_TYPE_GOAL           = UINT32_C(1) << 3,
    NATIVE_COURSE_TYPE_FALL_RESET     = UINT32_C(1) << 4,
    NATIVE_COURSE_TYPE_WALL_COLUMN    = UINT32_C(1) << 5,
    NATIVE_COURSE_TYPE_WALL_COLLISION = UINT32_C(1) << 6,
} NativeCourseTypeFlag;

#define NATIVE_COURSE_TYPE_FLAG_MASK                                     \
    (NATIVE_COURSE_TYPE_RENDER_TOP | NATIVE_COURSE_TYPE_TOP_COLLISION |   \
     NATIVE_COURSE_TYPE_LETHAL_ACID | NATIVE_COURSE_TYPE_GOAL |          \
     NATIVE_COURSE_TYPE_FALL_RESET | NATIVE_COURSE_TYPE_WALL_COLUMN |    \
     NATIVE_COURSE_TYPE_WALL_COLLISION)

typedef enum NativeCourseCellFlag {
    NATIVE_COURSE_CELL_CHECKPOINT_SAFE = UINT16_C(1) << 0,
    NATIVE_COURSE_CELL_RESPAWN_SAFE    = UINT16_C(1) << 1,
    NATIVE_COURSE_CELL_RAIL_WEST       = UINT16_C(1) << 2,
    NATIVE_COURSE_CELL_RAIL_EAST       = UINT16_C(1) << 3,
    NATIVE_COURSE_CELL_RAIL_SOUTH      = UINT16_C(1) << 4,
    NATIVE_COURSE_CELL_RAIL_NORTH      = UINT16_C(1) << 5,
    NATIVE_COURSE_CELL_ONE_WAY         = UINT16_C(1) << 6,
} NativeCourseCellFlag;

#define NATIVE_COURSE_CELL_FLAG_MASK                                     \
    (NATIVE_COURSE_CELL_CHECKPOINT_SAFE |                                 \
     NATIVE_COURSE_CELL_RESPAWN_SAFE | NATIVE_COURSE_CELL_RAIL_WEST |    \
     NATIVE_COURSE_CELL_RAIL_EAST | NATIVE_COURSE_CELL_RAIL_SOUTH |      \
     NATIVE_COURSE_CELL_RAIL_NORTH | NATIVE_COURSE_CELL_ONE_WAY)

typedef enum NativeCoursePatchFlag {
    NATIVE_COURSE_PATCH_SOLID_UNDERSIDE = UINT16_C(1) << 0,
    NATIVE_COURSE_PATCH_NO_FASCIA       = UINT16_C(1) << 1,
    /* Four independent int16 deltas per cell override the shared grid. */
    NATIVE_COURSE_PATCH_CELL_CORNERS    = UINT16_C(1) << 2,
    /* Four independent int32 deltas per cell; mutually exclusive with i16. */
    NATIVE_COURSE_PATCH_CELL_CORNERS_I32 = UINT16_C(1) << 3,
} NativeCoursePatchFlag;

#define NATIVE_COURSE_PATCH_FLAG_MASK                                    \
    (NATIVE_COURSE_PATCH_SOLID_UNDERSIDE |                                \
     NATIVE_COURSE_PATCH_NO_FASCIA | NATIVE_COURSE_PATCH_CELL_CORNERS | \
     NATIVE_COURSE_PATCH_CELL_CORNERS_I32)

typedef enum NativeCourseWallFlag {
    NATIVE_COURSE_WALL_TWO_SIDED = UINT16_C(1) << 0,
    NATIVE_COURSE_WALL_COLLIDABLE = UINT16_C(1) << 1,
} NativeCourseWallFlag;

#define NATIVE_COURSE_WALL_FLAG_MASK                                     \
    (NATIVE_COURSE_WALL_TWO_SIDED | NATIVE_COURSE_WALL_COLLIDABLE)

typedef enum NativeCourseAnchorFlag {
    NATIVE_COURSE_ANCHOR_ALLOW_VOID = UINT16_C(1) << 0,
    NATIVE_COURSE_ANCHOR_INACTIVE   = UINT16_C(1) << 1,
} NativeCourseAnchorFlag;

#define NATIVE_COURSE_ANCHOR_FLAG_MASK                                   \
    (NATIVE_COURSE_ANCHOR_ALLOW_VOID | NATIVE_COURSE_ANCHOR_INACTIVE)

typedef enum NativeCourseRouteFlag {
    NATIVE_COURSE_ROUTE_START      = UINT16_C(1) << 0,
    NATIVE_COURSE_ROUTE_GOAL       = UINT16_C(1) << 1,
    NATIVE_COURSE_ROUTE_CHECKPOINT = UINT16_C(1) << 2,
    NATIVE_COURSE_ROUTE_CAMERA_CUT = UINT16_C(1) << 3,
} NativeCourseRouteFlag;

#define NATIVE_COURSE_ROUTE_FLAG_MASK                                    \
    (NATIVE_COURSE_ROUTE_START | NATIVE_COURSE_ROUTE_GOAL |               \
     NATIVE_COURSE_ROUTE_CHECKPOINT | NATIVE_COURSE_ROUTE_CAMERA_CUT)

typedef enum NativeCourseAnchorKind {
    NATIVE_COURSE_ANCHOR_UNKNOWN = 0,
    NATIVE_COURSE_ANCHOR_BUMPER,
    NATIVE_COURSE_ANCHOR_MUNCHER,
    NATIVE_COURSE_ANCHOR_STEELIE,
    NATIVE_COURSE_ANCHOR_POPUP,
    NATIVE_COURSE_ANCHOR_ACID_SOURCE,
    NATIVE_COURSE_ANCHOR_GATE,
    NATIVE_COURSE_ANCHOR_HAMMER,
    NATIVE_COURSE_ANCHOR_MOVING_PART,
    NATIVE_COURSE_ANCHOR_KIND_COUNT,
} NativeCourseAnchorKind;

typedef enum NativeCourseFaceKind {
    NATIVE_COURSE_FACE_TOP = 0,
    NATIVE_COURSE_FACE_UNDERSIDE,
    NATIVE_COURSE_FACE_EXPLICIT_WALL,
    /* Reserved for a later derived deck-edge/fascia iterator. */
    NATIVE_COURSE_FACE_FASCIA,
    /* Derived vertical sides of NATIVE_COURSE_TYPE_WALL_COLUMN cells. */
    NATIVE_COURSE_FACE_WALL_COLUMN,
    /* Derived one-sided face where adjacent collidable tops step down. */
    NATIVE_COURSE_FACE_TERRAIN_RISER,
} NativeCourseFaceKind;

typedef enum NativeCourseFaceFlag {
    NATIVE_COURSE_FACE_COLLIDABLE = UINT32_C(1) << 0,
    NATIVE_COURSE_FACE_TWO_SIDED  = UINT32_C(1) << 1,
    NATIVE_COURSE_FACE_LETHAL     = UINT32_C(1) << 2,
    NATIVE_COURSE_FACE_GOAL       = UINT32_C(1) << 3,
    NATIVE_COURSE_FACE_CHECKPOINT = UINT32_C(1) << 4,
} NativeCourseFaceFlag;

typedef struct NativeCourseType {
    uint16_t id;
    uint16_t material_id;
    uint16_t render_style_id;
    int16_t wall_height_q;
    uint32_t flags;
} NativeCourseType;

/*
 * triangle_mask bits 0 and 1 enable the canonical two triangles.
 * diagonal 0: 00,10,11 and 00,11,01.
 * diagonal 1: 00,10,01 and 10,11,01.
 * Type 0 is canonical VOID and must have triangle_mask == 0.
 */
typedef struct NativeCourseCell {
    uint16_t region_id;
    uint16_t type_id;
    uint16_t flags;
    uint8_t triangle_mask;
    uint8_t diagonal;
} NativeCourseCell;

typedef struct NativeCoursePatch {
    uint32_t id;
    int16_t layer;
    uint16_t columns;
    uint16_t rows;
    uint16_t cell_size_q;
    uint16_t deck_thickness_q;
    uint16_t style_id;
    uint16_t flags;
    int32_t origin_x_q;
    int32_t origin_y_q;
    int32_t origin_z_q;
    uint32_t height_offset;
    uint32_t height_count;
    uint32_t corner_height_offset;
    uint32_t corner_height_count;
    uint32_t cell_offset;
    uint32_t cell_count;
} NativeCoursePatch;

typedef struct NativeCourseWall {
    uint32_t id;
    uint32_t patch_id;
    uint16_t type_id;
    uint16_t region_id;
    uint16_t flags;
    uint8_t winding;
    uint8_t reserved;
    int32_t x0_q;
    int32_t y0_q;
    int32_t x1_q;
    int32_t y1_q;
    int32_t bottom0_q;
    int32_t bottom1_q;
    int32_t top0_q;
    int32_t top1_q;
} NativeCourseWall;

typedef struct NativeCourseAnchor {
    uint32_t id;
    uint32_t patch_id;
    uint16_t source_type;
    uint16_t kind;
    uint16_t region_id;
    uint16_t yaw_turn_q;
    uint16_t flags;
    uint16_t reserved;
    int32_t x_q;
    int32_t y_q;
    int32_t z_q;
    int32_t parameters[4];
} NativeCourseAnchor;

typedef struct NativeCourseRouteNode {
    uint32_t patch_id;
    uint16_t region_id;
    uint16_t radius_q;
    uint16_t flags;
    uint16_t reserved;
    int32_t x_q;
    int32_t y_q;
    int32_t z_q;
} NativeCourseRouteNode;

typedef enum NativeCoursePatchExtensionFlag {
    NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL = UINT16_C(1) << 0,
} NativeCoursePatchExtensionFlag;

typedef struct NativeCoursePatchExtension {
    int32_t zero_sentinel_delta_q;
    uint16_t flags;
    uint16_t reserved;
} NativeCoursePatchExtension;

/* Exclusive marble-centre bounds used by the arcade proxy-box handlers. */
typedef struct NativeCourseWallCollisionBox {
    int32_t min_x_q;
    int32_t min_y_q;
    int32_t max_x_q;
    int32_t max_y_q;
} NativeCourseWallCollisionBox;

typedef struct NativeCourseExtension {
    uint32_t byte_size;
    uint32_t reserved;
    const int32_t *cell_corner_deltas_q32;
    size_t cell_corner_delta_q32_count;
    const uint8_t *render_triangle_masks;
    size_t render_triangle_mask_count;
    const NativeCoursePatchExtension *patch_extensions;
    size_t patch_extension_count;
    const NativeCourseWallCollisionBox *wall_collision_boxes;
    size_t wall_collision_box_count;
} NativeCourseExtension;

typedef struct NativeCourseAsset {
    uint32_t magic;
    uint16_t version_major;
    uint16_t version_minor;
    uint16_t q_shift;
    uint16_t region_count;
    uint32_t required_features;
    uint32_t course_id;
    uint64_t content_hash;
    const char *name;
    size_t name_length;
    int32_t bounds_min_x_q;
    int32_t bounds_min_y_q;
    int32_t bounds_min_z_q;
    int32_t bounds_max_x_q;
    int32_t bounds_max_y_q;
    int32_t bounds_max_z_q;

    const NativeCourseType *types;
    size_t type_count;
    const NativeCoursePatch *patches;
    size_t patch_count;
    const int16_t *height_deltas_q;
    size_t height_delta_count;
    /* Present only for FEATURE_CELL_CORNERS; order is cell-major 00,10,01,11. */
    const int16_t *cell_corner_deltas_q;
    size_t cell_corner_delta_count;
    const NativeCourseCell *cells;
    size_t cell_count;
    const NativeCourseWall *walls;
    size_t wall_count;
    const NativeCourseAnchor *anchors;
    size_t anchor_count;
    const NativeCourseRouteNode *route;
    size_t route_count;
    /* Optional v1.1 tail; absent for byte/hash-compatible v1.0 assets. */
    const NativeCourseExtension *extension;
} NativeCourseAsset;

typedef struct NativeCoursePointQ {
    int32_t x;
    int32_t y;
    int32_t z;
} NativeCoursePointQ;

typedef struct NativeCourseVec3 {
    float x;
    float y;
    float z;
} NativeCourseVec3;

typedef struct NativeFaceRef {
    uint32_t patch_id;
    /* Patch-local row-major cell index, or stable NativeCourseWall.id. */
    uint32_t cell_index;
    uint16_t face_kind;
    /* Triangle 0/1, or wall-column cardinal side * 2 + triangle. */
    uint16_t subindex;
} NativeFaceRef;

typedef struct NativeCourseFace {
    NativeFaceRef ref;
    NativeCoursePointQ vertices_q[3];
    uint16_t region_id;
    uint16_t type_id;
    uint16_t cell_flags;
    uint16_t reserved;
    uint32_t flags;
} NativeCourseFace;

typedef struct NativeCourseFaceIterator {
    size_t patch_index;
    uint32_t cell_index;
    uint8_t subindex;
    uint8_t phase;
    uint16_t reserved;
    size_t wall_index;
} NativeCourseFaceIterator;

typedef struct NativeCourseTopSample {
    NativeFaceRef ref;
    NativeCourseVec3 position;
    NativeCourseVec3 normal;
    double height;
    uint16_t region_id;
    uint16_t type_id;
    uint16_t cell_flags;
    uint16_t reserved;
    uint32_t type_flags;
} NativeCourseTopSample;

/* probe_z is the desired contact-plane Z, not a sphere-center Z. */
typedef struct NativeCourseSupportQuery {
    double x;
    double y;
    double probe_z;
    double max_above;
    double max_below;
    double preferred_skin;
    NativeFaceRef preferred;
    uint32_t forbidden_type_flags;
} NativeCourseSupportQuery;

typedef enum NativeCourseCornerOverlayResult {
    NATIVE_COURSE_CORNER_UNBOUND = 0,
    NATIVE_COURSE_CORNER_VALUE = 1,
    /* A binding exists, but the current raw word has no proved decode. */
    NATIVE_COURSE_CORNER_UNRESOLVED = 2,
} NativeCourseCornerOverlayResult;

typedef NativeCourseCornerOverlayResult (*NativeCourseCornerOverlayLookup)(
    const void *context, uint32_t patch_id, uint32_t cell_index,
    uint8_t corner_index, int32_t *delta_q);

typedef struct NativeCourseCornerOverlay NativeCourseCornerOverlay;

/*
 * Placement-floor users require a live, asset-bound current snapshot.  This
 * validator lets the overlay owner prove that context, lookup, identity and
 * generation still describe that snapshot without exposing its runtime type.
 */
typedef bool (*NativeCourseCornerOverlayCurrentValidator)(
    const NativeCourseCornerOverlay *overlay,
    const NativeCourseAsset *asset);

/*
 * A borrowed immutable view over mutable course corners.  The asset remains
 * immutable; callers choose current or previous runtime state by selecting a
 * different overlay view.  identity is semantic and never a pointer hash.
 */
struct NativeCourseCornerOverlay {
    const void *context;
    NativeCourseCornerOverlayLookup lookup;
    uint64_t identity;
    uint64_t generation;
    NativeCourseCornerOverlayCurrentValidator validate_current;
};

typedef enum NativeCourseValidationCode {
    NATIVE_COURSE_VALID = 0,
    NATIVE_COURSE_INVALID_NULL,
    NATIVE_COURSE_INVALID_VERSION,
    NATIVE_COURSE_INVALID_FEATURES,
    NATIVE_COURSE_INVALID_BOUNDS,
    NATIVE_COURSE_INVALID_ARRAY,
    NATIVE_COURSE_INVALID_TYPE,
    NATIVE_COURSE_INVALID_PATCH,
    NATIVE_COURSE_INVALID_HEIGHT,
    NATIVE_COURSE_INVALID_CELL,
    NATIVE_COURSE_INVALID_SLOPE,
    NATIVE_COURSE_INVALID_OVERLAP,
    NATIVE_COURSE_INVALID_WALL,
    NATIVE_COURSE_INVALID_ANCHOR,
    NATIVE_COURSE_INVALID_ROUTE,
    NATIVE_COURSE_INVALID_GOAL,
    NATIVE_COURSE_INVALID_HASH,
} NativeCourseValidationCode;

typedef struct NativeCourseValidationResult {
    NativeCourseValidationCode code;
    uint32_t index;
    uint32_t detail;
} NativeCourseValidationResult;

double native_course_q_to_double(int32_t value_q);
float native_course_q_to_float(int32_t value_q);
bool native_course_double_to_q(double value, int32_t *value_q);

NativeFaceRef native_course_invalid_face_ref(void);
bool native_course_face_ref_valid(NativeFaceRef ref);
int native_course_face_ref_compare(NativeFaceRef a, NativeFaceRef b);
uint8_t native_course_effective_render_mask(const NativeCourseAsset *asset,
                                            const NativeCoursePatch *patch,
                                            uint32_t cell_index);
uint8_t native_course_effective_render_mask_with_overlay(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch,
    uint32_t cell_index, const NativeCourseCornerOverlay *overlay);
bool native_course_patch_requires_authored_fascia(
    const NativeCourseAsset *asset, const NativeCoursePatch *patch);
bool native_course_face_is_visible(const NativeCourseAsset *asset,
                                   NativeFaceRef ref);
bool native_course_face_is_visible_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref);

/*
 * Standard semantic FNV-1a-64 (offset basis 14695981039346656037). Integers
 * are fed least-significant byte first, array
 * counts are unsigned 64-bit, the name contributes exactly name_length UTF-8
 * bytes, and arrays are hashed in declared order.  content_hash itself,
 * pointers, reserved fields, C padding, and terminating name NUL are excluded.
 */
uint64_t native_course_content_hash(const NativeCourseAsset *asset);
bool native_course_validate(const NativeCourseAsset *asset,
                            NativeCourseValidationResult *result);

void native_course_face_iterator_init(NativeCourseFaceIterator *iterator);
bool native_course_face_next(const NativeCourseAsset *asset,
                             NativeCourseFaceIterator *iterator,
                             NativeCourseFace *face);
bool native_course_face_next_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseFaceIterator *iterator, NativeCourseFace *face);
bool native_course_face_from_ref(const NativeCourseAsset *asset,
                                 NativeFaceRef ref,
                                 NativeCourseFace *face);
bool native_course_face_from_ref_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref, NativeCourseFace *face);

/*
 * Builds one of the eight possible derived wall-column side triangles.
 * subindex is cardinal side * 2 + triangle, where sides are South, East,
 * North, West.  This is the canonical collision-mask geometry builder;
 * absent/buried sides return false.  Renderer adoption remains separate
 * because v1.1 visual masks may intentionally differ from collision masks.
 */
bool native_course_wall_column_face(const NativeCourseAsset *asset,
                                    uint32_t patch_id,
                                    uint32_t cell_index,
                                    uint16_t subindex,
                                    NativeCourseFace *face);
bool native_course_wall_column_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    uint32_t patch_id, uint32_t cell_index, uint16_t subindex,
    NativeCourseFace *face);
bool native_course_terrain_riser_face(const NativeCourseAsset *asset,
                                      uint32_t patch_id,
                                      uint32_t cell_index,
                                      uint16_t subindex,
                                      NativeCourseFace *face);
bool native_course_terrain_riser_face_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    uint32_t patch_id, uint32_t cell_index, uint16_t subindex,
    NativeCourseFace *face);

/*
 * The arcade's terrain edge rule for one marble position, evaluated from
 * effective cell corners and the marble's Z only (ROM 0x1C676, 0x1B5C2,
 * 0x160F6). Words are the ROM's: 8 position words per cell, and absolute raw
 * heights with 0x4000 at the course origin and 0 for a corner with no floor.
 * Only the low 16 bits of each input and each effective corner are used,
 * compared as signed words, and height arithmetic wraps modulo 2^16, as the
 * 68010's does. The course's support query takes the marble's previous cell
 * for the lip from its preferred face.
 */
enum {
    NATIVE_COURSE_STEP_WEST = 0,
    NATIVE_COURSE_STEP_NORTH = 1,
    NATIVE_COURSE_STEP_EAST = 2,
    NATIVE_COURSE_STEP_SOUTH = 3,
};

typedef struct NativeCourseTerrainStepEval {
    /* 0 flush; 1,2 neighbour high; 3,4 this cell high; even: neighbour flat. */
    uint8_t edge_flag[4];
    /* Edge height relative to z_word, valid where edge_flag is nonzero. */
    int16_t edge_height[4];
    /* Bits 0..3 a diagonal cell's corner is highest, bits 4..7 this cell's. */
    uint8_t corner_bits;
    /* Corner heights H4..H7 relative to z_word, valid where a bit selects them. */
    int16_t corner_height[4];
    /* +1 forces velocity >= 0, -1 forces velocity <= 0, 0 leaves it alone. */
    int8_t x_rule;
    int8_t y_rule;
    /* Cardinal lip bits of 0x160F6: West 1, North 2, East 4, South 8. */
    uint8_t lip_bits;
    /* Where lip_bits is nonzero: the Z word the lip holds the marble at. */
    int16_t lip_z_word;
} NativeCourseTerrainStepEval;

/*
 * Exact integer evidence consumed by the arcade support resolver.  floor_z is
 * the absolute signed 16.16 contact plane returned by ROM FUN_1CC62.  A zero
 * corner is a literal ROM no-floor value, not a missing-data marker here.
 */
typedef struct NativeCourseArcadeSupportEvidence {
    NativeCourseTerrainStepEval terrain;
    int32_t floor_z;
    int16_t gradient_x;
    int16_t gradient_y;
} NativeCourseArcadeSupportEvidence;

enum {
    NATIVE_COURSE_BARRIER_AXIS_X = 1u << 0,
    NATIVE_COURSE_BARRIER_AXIS_Y = 1u << 1,
};

/*
 * Per-call details that a completed physics update may need to preserve.
 * terrain_step_axes contains only axes stopped by the arcade terrain-step
 * rule; authored walls and the other barrier families never set these bits.
 */
typedef struct NativeCourseBarrierResult {
    uint8_t terrain_step_axes;
    NativeCourseVec3 terrain_step_position;
} NativeCourseBarrierResult;

bool native_course_terrain_step_eval(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int32_t x_word, int32_t y_word,
    int32_t previous_x_word, int32_t previous_y_word,
    int32_t z_word, NativeCourseTerrainStepEval *eval);

/*
 * Exact 0x1CC62 floor at a signed arcade position word.  A non-NULL overlay
 * must validate as the asset-bound current snapshot.  Failure never writes
 * floor_z_q16.
 */
bool native_course_arcade_floor_z(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int16_t x_word, int16_t y_word, int32_t *floor_z_q16);

/* Fails closed if any bound dynamic corner has no proved current decode. */
bool native_course_arcade_support_evidence(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    int32_t x_word, int32_t y_word,
    int32_t body_start_x_word, int32_t body_start_y_word,
    int32_t z_word, NativeCourseArcadeSupportEvidence *evidence);
bool native_course_arcade_support_available(const NativeCourseAsset *asset);

/* Samples an enabled, upward-facing top triangle at world-space X/Y. */
bool native_course_sample_top(const NativeCourseAsset *asset,
                              NativeFaceRef ref, double x, double y,
                              NativeCourseTopSample *sample);
bool native_course_sample_top_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeFaceRef ref, double x, double y, NativeCourseTopSample *sample);

/*
 * Finds the highest rendered top triangle at world-space X/Y.  Unlike the
 * support query this is a presentation query: render masks are authoritative,
 * TOP_COLLISION is irrelevant, and a hidden higher collision face does not
 * suppress a visible lower face.  Equal-height candidates retain stable
 * NativeFaceRef ordering.
 */
bool native_course_find_visible_top(
    const NativeCourseAsset *asset, double x, double y,
    NativeCourseTopSample *sample);
bool native_course_find_visible_top_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    double x, double y, NativeCourseTopSample *sample);

/* Z-aware top support lookup. Full swept-sphere collision is a later stage. */
bool native_course_find_support(const NativeCourseAsset *asset,
                                const NativeCourseSupportQuery *query,
                                NativeCourseTopSample *sample);
bool native_course_find_support_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseSupportQuery *query, NativeCourseTopSample *sample);

/* Resolve a moving sphere against authored explicit walls in stable ID order. */
bool native_course_resolve_sphere_walls(const NativeCourseAsset *asset,
                                        NativeCourseVec3 *position,
                                        NativeCourseVec3 *velocity,
                                        float radius);

/*
 * Resolve solid undersides, derived wall-column sides and arcade-height
 * terrain risers in a fixed order, then authored explicit walls. Reserved
 * visual fascia geometry is not included.
 *
 * With NATIVE_COURSE_FEATURE_ARCADE_TERRAIN_STEPS the arcade's terrain edge
 * rule runs first: each axis it stops restores to its earlier coordinate and
 * reverses that velocity, with no radius, end cap or lower Z limit. This legacy
 * call has no earlier position, so it steps back one 1/120 s tick.
 */
bool native_course_resolve_sphere_barriers(const NativeCourseAsset *asset,
                                           NativeCourseVec3 *position,
                                           NativeCourseVec3 *velocity,
                                           float radius);
bool native_course_resolve_sphere_barriers_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseVec3 *position, NativeCourseVec3 *velocity, float radius);
bool native_course_resolve_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    NativeCourseVec3 *position, NativeCourseVec3 *velocity, float radius,
    NativeCourseBarrierResult *result);

/*
 * Arcade preview response: wall columns and terrain risers reverse normal
 * speed while preserving tangent speed; terrain-riser endpoints use the
 * arcade's axis-expanded marble-centre footprint. Box-backed proxy walls use
 * exclusive marble-centre bounds, restore every crossed XY axis to its prior
 * coordinate, negate those velocity components, and intentionally ignore Z.
 */
bool native_course_resolve_arcade_sphere_barriers_with_overlay(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius);
bool native_course_resolve_arcade_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius,
    NativeCourseBarrierResult *result);

/*
 * Exact-support arcade response. The integer terrain-step rule is the sole
 * authority for visible-neighbour height changes; ordinary derived risers are
 * skipped, while raw-zero confinement remains because it has no floor word.
 * exact_contact_z_word is the authoritative signed high word of the arcade
 * contact-plane Q16 position; it is used only by the terrain-step evaluator.
 * If the asset cannot provide exact support evidence this behaves like the
 * ordinary arcade response.
 */
bool native_course_resolve_exact_arcade_sphere_barriers_with_overlay_result(
    const NativeCourseAsset *asset, const NativeCourseCornerOverlay *overlay,
    const NativeCourseVec3 *previous_position, NativeCourseVec3 *position,
    NativeCourseVec3 *velocity, float radius, int16_t exact_contact_z_word,
    NativeCourseBarrierResult *result);

#endif
