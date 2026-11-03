#include "native_course_dynamic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static int failures;
#define CHECK(c, m) do { if (!(c)) {                                        \
    fprintf(stderr, "FAIL: %s (%s:%d)\n", m, __FILE__, __LINE__);          \
    ++failures;                                                             \
} } while (0)

/* Compare semantic fields only: NativeCourseTopSample has padding before Z. */
static bool top_samples_equal(const NativeCourseTopSample *a,
                              const NativeCourseTopSample *b)
{
    return a->ref.patch_id == b->ref.patch_id &&
           a->ref.cell_index == b->ref.cell_index &&
           a->ref.face_kind == b->ref.face_kind &&
           a->ref.subindex == b->ref.subindex &&
           a->position.x == b->position.x &&
           a->position.y == b->position.y &&
           a->position.z == b->position.z &&
           a->normal.x == b->normal.x &&
           a->normal.y == b->normal.y &&
           a->normal.z == b->normal.z &&
           a->height == b->height &&
           a->region_id == b->region_id &&
           a->type_id == b->type_id &&
           a->cell_flags == b->cell_flags &&
           a->reserved == b->reserved &&
           a->type_flags == b->type_flags;
}

static const NativeCourseType types[] = {
    {0,0,0,0,0},
    {1,0,0,0,NATIVE_COURSE_TYPE_RENDER_TOP |
             NATIVE_COURSE_TYPE_TOP_COLLISION},
    {2,0,0,64,NATIVE_COURSE_TYPE_RENDER_TOP |
               NATIVE_COURSE_TYPE_TOP_COLLISION |
               NATIVE_COURSE_TYPE_WALL_COLUMN |
               NATIVE_COURSE_TYPE_WALL_COLLISION},
};
static const NativeCourseCell cells[] = {
    {1,1,0,3,0}, {1,2,0,3,0},
};
static const NativeCoursePatch patches[] = {{
    .id=7,.columns=2,.rows=1,.cell_size_q=64,.deck_thickness_q=32,
    .flags=NATIVE_COURSE_PATCH_SOLID_UNDERSIDE |
           NATIVE_COURSE_PATCH_CELL_CORNERS_I32,
    .corner_height_count=8,.cell_count=2,
}};
static const int32_t static_corners[] =
    {-100,-100,-100,-100,-100,-100,-100,-100};
static const uint8_t render_masks[] = {3,3};
static const NativeCoursePatchExtension patch_ext[] = {
    {-100,NATIVE_COURSE_PATCH_EXT_ZERO_SENTINEL,0},
};
static const NativeCourseExtension extension = {
    .byte_size=sizeof(NativeCourseExtension),
    .cell_corner_deltas_q32=static_corners,
    .cell_corner_delta_q32_count=COUNT(static_corners),
    .render_triangle_masks=render_masks,.render_triangle_mask_count=2,
    .patch_extensions=patch_ext,.patch_extension_count=1,
};
static NativeCourseAsset asset = {
    .magic=NATIVE_COURSE_MAGIC,.version_major=NATIVE_COURSE_VERSION_MAJOR,
    .version_minor=NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .q_shift=NATIVE_COURSE_Q_SHIFT,.region_count=1,
    .required_features=NATIVE_COURSE_FEATURE_CELL_CORNERS_I32 |
        NATIVE_COURSE_FEATURE_RENDER_MASKS |
        NATIVE_COURSE_FEATURE_ZERO_SENTINEL |
        NATIVE_COURSE_FEATURE_SOLID_UNDERSIDE,
    .course_id=NATIVE_COURSE_ID_PRACTICE,.name="DYNAMIC TEST",
    .name_length=12,.bounds_min_z_q=-132,.bounds_max_x_q=128,
    .bounds_max_y_q=64,.bounds_max_z_q=320,
    .types=types,.type_count=COUNT(types),.patches=patches,.patch_count=1,
    .cells=cells,.cell_count=2,.extension=&extension,
};

#define WORDS(name, ...) static const uint16_t name[] = {__VA_ARGS__};      \
    static const NativeCourseDynamicWordSpan name##_span[] = {             \
        {0,(uint16_t)COUNT(name),name}                                      \
    }
WORDS(p0,61504,61504,61504,61504,61504,61504,61504,61504,61504);
WORDS(p1,8386,61504,61504,24770,61504,61504,16578,61504,61504);
WORDS(p2,8773,61504,61504,25157,61504,61504,16965,61504,61504);
WORDS(p3,9290,61504,61504,25674,61504,61504,17482,61504,61504);
WORDS(p4,9550,12740,61504,25934,61508,61504,17742,49604,61504);
WORDS(p5,9680,12998,12482,26064,61510,61506,17872,49862,49346);
static const NativeCourseDynamicStatePatch practice_states[] = {
    {p0_span,1},{p1_span,1},{p2_span,1},{p3_span,1},{p4_span,1},{p5_span,1},
};
static const NativeCourseDynamicStep practice_steps[] = {
    {.op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=150},
    {.op=NATIVE_COURSE_DYNAMIC_TRIGGER_ONCE},
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,.first_state=0,.last_state=5,
     .rate_bodies=2},
    {.op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=45},
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,
     .flags=NATIVE_COURSE_DYNAMIC_REPEAT_START,
     .first_state=5,.last_state=0,.rate_bodies=10},
    {.op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=5},
    {.op=NATIVE_COURSE_DYNAMIC_DELETE},
};
static const NativeCourseDynamicProgram practice_programs[] = {{
    .id=0x11,.activation=NATIVE_COURSE_DYNAMIC_SETUP_STREAMED_OWNER,
    .stream_min=0,.stream_max=13,.trigger_x=16,.trigger_y=16,
    .trigger_width=3,.trigger_height=3,
    .states=practice_states,.state_count=COUNT(practice_states),
    .steps=practice_steps,.step_count=COUNT(practice_steps),
}};

WORDS(b0,61384,61512,28616,61512,28616,61512,28616,39496,61512,39496,39496,39496);
WORDS(b1,112,12619,28618,61514,28617,61513,28617,116,61513,52,56,56);
WORDS(b2,44,12877,28620,61516,28618,61514,28617,48,61513,39628,52,56);
WORDS(b3,120,13264,28622,61518,28620,61516,28618,124,61514,128,39628,52);
WORDS(b4,60,13394,28624,61520,28621,61517,28619,64,61515,39760,68,72);
WORDS(b5,132,136,28626,61522,28623,61519,28620,140,61516,144,148,39628);
WORDS(b6,76,13784,28628,61524,28624,61520,28620,80,61516,39892,39760,39628);
static const NativeCourseDynamicStatePatch beginner_states[] = {
    {b0_span,1},{b1_span,1},{b2_span,1},{b3_span,1},
    {b4_span,1},{b5_span,1},{b6_span,1},
};
static const NativeCourseDynamicStep beginner_steps[] = {
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,.first_state=0,.last_state=6,
     .rate_bodies=2},
    {.op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=15},
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,
     .flags=NATIVE_COURSE_DYNAMIC_REPEAT_START,
     .first_state=6,.last_state=0,.rate_bodies=2},
    {.op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=30},
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,
     .flags=NATIVE_COURSE_DYNAMIC_REPEAT_START,
     .first_state=0,.last_state=6,.rate_bodies=2},
    {.op=NATIVE_COURSE_DYNAMIC_JUMP,.target_step=1},
};
static const NativeCourseDynamicProgram beginner_programs[] = {{
    .id=3,.activation=NATIVE_COURSE_DYNAMIC_STREAMED_OWNER,
    .stream_min=13,.stream_max=40,
    .states=beginner_states,.state_count=COUNT(beginner_states),
    .steps=beginner_steps,.step_count=COUNT(beginner_steps),
}};
static NativeCourseDynamicSidecar practice_sidecar = {
    .course_id=NATIVE_COURSE_ID_PRACTICE,
    .asset_version_major=NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor=NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .programs=practice_programs,.program_count=1,
};
static NativeCourseDynamicSidecar beginner_sidecar = {
    .course_id=NATIVE_COURSE_ID_BEGINNER,
    .asset_version_major=NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor=NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .programs=beginner_programs,.program_count=1,
};

static void body(NativeCourseDynamicRuntime *runtime)
{
    for (int i=0;i<4;++i) CHECK(native_course_dynamic_tick_120hz(runtime)==(i==3),
                                 "four 120 Hz ticks per object body");
}
static void finish_sidecar(NativeCourseDynamicSidecar *sidecar,
                           const NativeCourseAsset *bound_asset)
{
    sidecar->asset_content_hash=bound_asset->content_hash;
    sidecar->identity=native_course_dynamic_sidecar_hash(sidecar);
    CHECK(native_course_dynamic_validate_sidecar(sidecar),"sidecar validates");
}

static void test_practice(void)
{
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicInput input={0};
    uint64_t apex;
    native_course_dynamic_power_on(&runtime);
    finish_sidecar(&practice_sidecar,&asset);
    CHECK(native_course_dynamic_setup(&runtime,&asset,&practice_sidecar,input),
          "Practice setup");
    CHECK(runtime.owners[0].applied_state==0 &&
          memcmp(runtime.words,p0,sizeof(p0))==0,"setup drains P0");
    CHECK(memcmp(runtime.previous_words,p0,sizeof(p0))==0 &&
              runtime.previous_generation==runtime.generation &&
              runtime.previous_geometry_epoch==runtime.geometry_epoch &&
              runtime.geometry_epoch==0,
          "setup P0 starts with coherent motion snapshots");
    input.player_position_valid[1]=true;
    input.player_x[1]=17; input.player_y[1]=17;
    native_course_dynamic_set_input(&runtime,input);
    for(int i=0;i<150;++i) body(&runtime);
    CHECK(runtime.owners[0].applied_state==0,"P0 hold 150");
    body(&runtime); body(&runtime);
    CHECK(runtime.owners[0].pending_valid && runtime.owners[0].pending_state==1,
          "second player triggers rate-2 P1 queue");
    body(&runtime);
    CHECK(runtime.owners[0].applied_state==1,"prior patch drains P1");
    while(runtime.owners[0].applied_state!=5) body(&runtime);
    apex=runtime.body_count;
    while(runtime.owners[0].applied_state!=4) body(&runtime);
    CHECK(runtime.body_count-apex==65,"P5 to P4 interval is 65 bodies");
    while(runtime.owners[0].applied_state!=0) body(&runtime);
    for(int i=0;i<7 && runtime.owners[0].active;++i) body(&runtime);
    CHECK(!runtime.owners[0].active && runtime.owners[0].applied_state==0,
          "final P0 freezes after deletion");
    CHECK(runtime.generation>0 && runtime.geometry_epoch==0,
          "publications with no corner bindings never advance geometry epoch");

    native_course_dynamic_power_on(&runtime);
    CHECK(native_course_dynamic_setup(&runtime,&asset,&practice_sidecar,
                                      (NativeCourseDynamicInput){0}),
          "Practice outside-trigger setup");
    for(int i=0;i<150;++i) body(&runtime);
    body(&runtime);
    CHECK(!runtime.owners[0].active,"Practice proximity test is one-shot");
}

static void test_beginner(void)
{
    NativeCourseAsset beginner_asset=asset;
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicInput input={0};
    uint64_t apex;
    bool left=false;
    beginner_asset.course_id=NATIVE_COURSE_ID_BEGINNER;
    beginner_asset.content_hash=0;
    beginner_asset.content_hash=native_course_content_hash(&beginner_asset);
    finish_sidecar(&beginner_sidecar,&beginner_asset);
    native_course_dynamic_power_on(&runtime);
    CHECK(native_course_dynamic_setup(&runtime,&beginner_asset,&beginner_sidecar,
                                      input),"Beginner zero setup");
    CHECK(!runtime.owners[0].active &&
          memcmp(runtime.words,(uint16_t[12]){0},12*sizeof(uint16_t))==0,
          "direct Beginner power-on stays zero before stream-in");
    native_course_dynamic_power_on(&runtime);
    memcpy(runtime.words,p0,sizeof(p0));
    CHECK(native_course_dynamic_setup(&runtime,&beginner_asset,&beginner_sidecar,
                                      input),"Beginner setup");
    CHECK(!runtime.owners[0].active &&
          memcmp(runtime.words,p0,sizeof(p0))==0 &&
          runtime.words[9]==0 && runtime.words[10]==0 && runtime.words[11]==0,
          "Beginner preactivation preserves stale Practice P0");
    body(&runtime);
    CHECK(memcmp(runtime.words,p0,sizeof(p0))==0 && runtime.words[9]==0,
          "invalid stream input makes no change");
    input.stream_position_valid=true; input.stream_position=13;
    native_course_dynamic_set_input(&runtime,input);
    body(&runtime);
    CHECK(runtime.owners[0].active && runtime.owners[0].pending_state==0 &&
          memcmp(runtime.words,p0,sizeof(p0))==0 && runtime.words[9]==0,
          "stream-in queues B0 after drain");
    body(&runtime);
    CHECK(runtime.owners[0].applied_state==0 &&
          memcmp(runtime.words,b0,sizeof(b0))==0,"next body applies B0");
    {
        uint64_t at_b0=runtime.body_count;
        while(runtime.owners[0].applied_state!=1) body(&runtime);
        CHECK(runtime.body_count-at_b0==2,"first B0 to B1 is two bodies");
    }
    while(runtime.owners[0].applied_state!=6) body(&runtime);
    apex=runtime.body_count;
    while(runtime.owners[0].applied_state!=5) body(&runtime);
    CHECK(runtime.body_count-apex==19,"B6 to B5 interval is 19 bodies");
    for(;;){
        body(&runtime);
        if(runtime.owners[0].applied_state!=6) left=true;
        if(left && runtime.owners[0].applied_state==6) break;
    }
    CHECK(runtime.body_count-apex==73,"Beginner apex cycle is 73 bodies");

    while(runtime.owners[0].applied_state!=3) body(&runtime);
    while(!runtime.owners[0].pending_valid) body(&runtime);
    CHECK(native_course_dynamic_stream_owner(&runtime,0,false),
          "latch stream-out");
    {
        uint16_t queued=runtime.owners[0].pending_state;
        body(&runtime);
        CHECK(!runtime.owners[0].active &&
              runtime.owners[0].applied_state==queued,
              "prior pending drains before stream deletion");
        CHECK(memcmp(runtime.words,beginner_states[queued].spans[0].words,
                     sizeof(b0))==0,"stream-out freezes arbitrary B state");
    }
    input.stream_position_valid=false;
    native_course_dynamic_set_input(&runtime,input);
    CHECK(native_course_dynamic_stream_owner(&runtime,0,true),"latch re-entry");
    body(&runtime);
    CHECK(runtime.owners[0].pending_valid && runtime.owners[0].pending_state==0,
          "residency edge respawns once at B0");
    body(&runtime);
    CHECK(runtime.owners[0].applied_state==0,"re-entry overwrites B0");

    for(uint16_t frozen=0;frozen<7;++frozen){
        native_course_dynamic_power_on(&runtime);
        input=(NativeCourseDynamicInput){0};
        CHECK(native_course_dynamic_setup(&runtime,&beginner_asset,
                                          &beginner_sidecar,input),
              "freeze-sweep setup");
        input.stream_position_valid=true; input.stream_position=13;
        native_course_dynamic_set_input(&runtime,input);
        do { body(&runtime); } while(!runtime.owners[0].applied_valid ||
                                    runtime.owners[0].applied_state!=frozen);
        input.stream_position_valid=false;
        native_course_dynamic_set_input(&runtime,input);
        CHECK(native_course_dynamic_stream_owner(&runtime,0,false),
              "freeze-sweep stream-out request");
        body(&runtime);
        CHECK(!runtime.owners[0].active &&
              runtime.owners[0].applied_state==frozen &&
              memcmp(runtime.words,beginner_states[frozen].spans[0].words,
                     sizeof(b0))==0,
              "stream-out freezes every B0..B6 state");
    }
}

static void check_stream_window_boundaries(
    const NativeCourseAsset *bound_asset,
    NativeCourseDynamicSidecar *sidecar, int16_t minimum, int16_t maximum)
{
    static const bool expected[] = {false,true,true,false};
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicInput input={0};
    int16_t sectors[] = {
        (int16_t)(minimum-1), minimum, maximum, (int16_t)(maximum+1),
    };

    finish_sidecar(sidecar,bound_asset);
    for(size_t i=0;i<COUNT(sectors);++i){
        native_course_dynamic_power_on(&runtime);
        input=(NativeCourseDynamicInput){0};
        input.stream_position_valid=true;
        input.stream_position=sectors[i];
        CHECK(native_course_dynamic_setup(&runtime,bound_asset,sidecar,input),
              "stream-boundary direct setup");
        CHECK(runtime.owners[0].stream_resident==expected[i] &&
                  runtime.owners[0].active==expected[i],
              "direct setup uses inclusive stream bounds");
    }

    native_course_dynamic_power_on(&runtime);
    input=(NativeCourseDynamicInput){0};
    input.stream_position_valid=true;
    input.stream_position=(int16_t)(minimum-1);
    CHECK(native_course_dynamic_setup(&runtime,bound_asset,sidecar,input) &&
              !runtime.owners[0].stream_resident &&
              !runtime.owners[0].active,
          "ordinary-boundary setup starts outside");
    body(&runtime);
    CHECK(!runtime.owners[0].active,
          "minimum-minus-one remains streamed out");

    input.stream_position=minimum;
    native_course_dynamic_set_input(&runtime,input);
    body(&runtime);
    CHECK(runtime.owners[0].stream_resident && runtime.owners[0].active &&
              runtime.owners[0].pending_valid &&
              runtime.owners[0].pending_state==0,
          "inclusive minimum streams in and queues initial state");
    body(&runtime);
    CHECK(runtime.owners[0].applied_valid &&
              runtime.owners[0].applied_state==0,
          "initial state applies on the body after stream-in");

    input.stream_position=maximum;
    native_course_dynamic_set_input(&runtime,input);
    body(&runtime);
    CHECK(runtime.owners[0].stream_resident && runtime.owners[0].active,
          "inclusive maximum remains resident");

    input.stream_position=(int16_t)(maximum+1);
    native_course_dynamic_set_input(&runtime,input);
    body(&runtime);
    CHECK(!runtime.owners[0].stream_resident && !runtime.owners[0].active &&
              runtime.owners[0].applied_valid,
          "maximum-plus-one drains prior patch then streams out");
    {
        uint16_t frozen[NATIVE_COURSE_DYNAMIC_WORD_COUNT];
        memcpy(frozen,runtime.words,sizeof(frozen));
        body(&runtime);
        CHECK(memcmp(frozen,runtime.words,sizeof(frozen))==0,
              "outside stream window preserves frozen words");
    }

    input.stream_position=maximum;
    native_course_dynamic_set_input(&runtime,input);
    body(&runtime);
    CHECK(runtime.owners[0].stream_resident && runtime.owners[0].active &&
              runtime.owners[0].pending_valid &&
              runtime.owners[0].pending_state==0,
          "inclusive maximum re-entry queues initial state");
}

static void test_stream_window_boundaries(void)
{
    NativeCourseAsset beginner_asset=asset;
    beginner_asset.course_id=NATIVE_COURSE_ID_BEGINNER;
    beginner_asset.content_hash=0;
    beginner_asset.content_hash=native_course_content_hash(&beginner_asset);
    check_stream_window_boundaries(&asset,&practice_sidecar,0,13);
    check_stream_window_boundaries(&beginner_asset,&beginner_sidecar,13,40);
}

WORDS(o0,100); WORDS(o1,200);
static const NativeCourseDynamicStatePatch overlay_states[] =
    {{o0_span,1},{o1_span,1}};
static const NativeCourseDynamicStep overlay_steps[] = {
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,.first_state=0,.last_state=1,
     .rate_bodies=1},
    {.op=NATIVE_COURSE_DYNAMIC_DELETE},
};
static const NativeCourseDynamicProgram overlay_programs[] = {{
    .id=1,.activation=NATIVE_COURSE_DYNAMIC_SETUP_OWNER,
    .states=overlay_states,.state_count=2,
    .steps=overlay_steps,.step_count=2,
}};
static NativeCourseDynamicCornerVariant variants[24];
static NativeCourseDynamicCornerBinding bindings[8];
static NativeCourseDynamicSidecar overlay_sidecar = {
    .course_id=NATIVE_COURSE_ID_PRACTICE,
    .asset_version_major=NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor=NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .programs=overlay_programs,.program_count=1,
    .bindings=bindings,.binding_count=COUNT(bindings),
    .variants=variants,.variant_count=COUNT(variants),
};

static void prepare_overlay(void)
{
    static const uint8_t lane[4]={1,0,2,3};
    for(size_t i=0;i<COUNT(bindings);++i){
        uint8_t corner=(uint8_t)(i&3u);
        bindings[i]=(NativeCourseDynamicCornerBinding){
            7,(uint32_t)(i/4),0,corner,lane[corner],(uint32_t)(i*3),3,0};
        variants[i*3]=(NativeCourseDynamicCornerVariant){0,0,-100};
        variants[i*3+1]=(NativeCourseDynamicCornerVariant){100,0,0};
        variants[i*3+2]=(NativeCourseDynamicCornerVariant){200,0,64};
    }
    finish_sidecar(&overlay_sidecar,&asset);
}

static void test_overlay(void)
{
    NativeCourseDynamicRuntime runtime;
    NativeCourseCornerOverlay current,previous,stale;
    NativeCourseTopSample sample;
    NativeCourseFace face;
    int32_t floor_z=INT32_C(0x12345678);
    NativeCourseSupportQuery query={
        .x=.125,.y=.125,.probe_z=0,.max_above=1,.max_below=1,
        .preferred={NATIVE_COURSE_INVALID_ID,NATIVE_COURSE_INVALID_ID,
                    UINT16_MAX,UINT16_MAX},
    };
    uint64_t immutable_hash=native_course_content_hash(&asset);
    prepare_overlay();
    native_course_dynamic_power_on(&runtime);
    CHECK(native_course_dynamic_setup(&runtime,&asset,&overlay_sidecar,
                                      (NativeCourseDynamicInput){0}),
          "overlay setup");
    current=native_course_dynamic_overlay_current(&runtime);
    stale=current;
    CHECK(native_course_arcade_floor_z(
              &asset,&current,1,1,&floor_z) &&
              floor_z==INT32_C(0x40000000),
          "current overlay validates for exact placement floor");
    CHECK(native_course_effective_render_mask_with_overlay(
              &asset,&patches[0],0,&current)==3,"live render mask visible");
    runtime.words[0]=0;
    CHECK(native_course_effective_render_mask_with_overlay(
              &asset,&patches[0],0,&current)==0,"sentinel render mask hidden");
    runtime.words[0]=100;
    CHECK(native_course_find_support_with_overlay(&asset,&current,&query,&sample)
          && fabs(sample.height)<.00001,"support uses overlay");
    CHECK(native_course_face_from_ref_with_overlay(
              &asset,&current,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_UNDERSIDE,0},
              &face) && face.vertices_q[0].z==-32,"underside uses overlay");
    CHECK(native_course_wall_column_face_with_overlay(
              &asset,&current,7,1,6,&face),"wall column uses overlay");
    {
        NativeCourseVec3 pos={.125f,.125f,-.15f},vel={0,0,1};
        CHECK(native_course_resolve_sphere_barriers_with_overlay(
                  &asset,&current,&pos,&vel,.08f),"barrier uses overlay");
    }
    body(&runtime);
    CHECK(runtime.owners[0].pending_valid,"transition is queued");
    body(&runtime);
    current=native_course_dynamic_overlay_current(&runtime);
    previous=native_course_dynamic_overlay_previous(&runtime);
    CHECK(current.generation!=previous.generation,"overlay generation dirties cache");
    CHECK(native_course_arcade_floor_z(
              &asset,&current,1,1,&floor_z) &&
              floor_z==INT32_C(0x40080000),
          "new current epoch supplies the moved placement floor");
    floor_z=INT32_C(0x12345678);
    CHECK(!native_course_arcade_floor_z(
              &asset,&previous,1,1,&floor_z) &&
              floor_z==INT32_C(0x12345678),
          "previous overlay is never accepted as current placement geometry");
    CHECK(!native_course_arcade_floor_z(
              &asset,&stale,1,1,&floor_z) &&
              floor_z==INT32_C(0x12345678),
          "a stale current epoch fails without touching placement output");
    CHECK(native_course_sample_top_with_overlay(
              &asset,&previous,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
              .125,.125,&sample) && fabs(sample.height)<.00001,
          "previous 120 Hz support is preserved");
    CHECK(native_course_sample_top_with_overlay(
              &asset,&current,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
              .125,.125,&sample) && fabs(sample.height-.25)<.00001,
          "current support uses newly applied state");
    CHECK(native_course_content_hash(&asset)==immutable_hash,
          "overlay leaves immutable asset hash stable");
    runtime.words[0]=999;
    CHECK(!native_course_sample_top_with_overlay(
              &asset,&current,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
              .125,.125,&sample),"unknown raw word fails closed");
    CHECK(!native_course_arcade_floor_z(
              &asset,&current,1,1,&floor_z) &&
              floor_z==INT32_C(0x12345678),
          "unresolved current geometry fails the placement floor closed");
    native_course_dynamic_power_on(&runtime);
    CHECK(runtime.words[0]==0 && runtime.sidecar==NULL && runtime.generation==0 &&
              runtime.geometry_epoch==0 && runtime.previous_geometry_epoch==0,
          "power-on is full reset");
}

WORDS(e0,10); WORDS(e1,10); WORDS(e2,11);
WORDS(e3,12); WORDS(e4,99); WORDS(e5,98); WORDS(e6,13);
static const NativeCourseDynamicStatePatch epoch_states[] = {
    {e0_span,1},{e1_span,1},{e2_span,1},
    {e3_span,1},{e4_span,1},{e5_span,1},{e6_span,1},
};
static const NativeCourseDynamicStep epoch_steps[] = {
    {.op=NATIVE_COURSE_DYNAMIC_ANIMATE,.first_state=0,.last_state=6,
     .rate_bodies=1},
    {.op=NATIVE_COURSE_DYNAMIC_DELETE},
};
static const NativeCourseDynamicProgram epoch_programs[] = {{
    .id=0x450,.activation=NATIVE_COURSE_DYNAMIC_SETUP_OWNER,
    .states=epoch_states,.state_count=COUNT(epoch_states),
    .steps=epoch_steps,.step_count=COUNT(epoch_steps),
}};
static const NativeCourseDynamicCornerBinding epoch_bindings[] = {
    {7,0,0,0,1,0,4,0},
};
static const NativeCourseDynamicCornerVariant epoch_variants[] = {
    {10,0,0},{11,0,0},{12,0,64},{13,0,-100},
};
static NativeCourseDynamicSidecar epoch_sidecar = {
    .course_id=NATIVE_COURSE_ID_PRACTICE,
    .asset_version_major=NATIVE_COURSE_VERSION_MAJOR,
    .asset_version_minor=NATIVE_COURSE_VERSION_MINOR_EXTENDED,
    .programs=epoch_programs,.program_count=COUNT(epoch_programs),
    .bindings=epoch_bindings,.binding_count=COUNT(epoch_bindings),
    .variants=epoch_variants,.variant_count=COUNT(epoch_variants),
};

static void test_geometry_epoch(void)
{
    NativeCourseDynamicRuntime a,b;
    NativeCourseDynamicProgram distinct_program=epoch_programs[0];
    NativeCourseDynamicSidecar distinct=epoch_sidecar;
    NativeCourseCornerOverlay current,previous;
    uint64_t original_identity;
    uint64_t setup_epoch;
    uint64_t publication_generation;
    int32_t delta=0;

    finish_sidecar(&epoch_sidecar,&asset);
    original_identity=epoch_sidecar.identity;
    distinct=epoch_sidecar;
    distinct_program.id++;
    distinct.programs=&distinct_program;
    distinct.identity=native_course_dynamic_sidecar_hash(&distinct);
    CHECK(distinct.identity!=original_identity &&
              native_course_dynamic_validate_sidecar(&distinct),
          "semantic sidecar identity changes independently of geometry");

    native_course_dynamic_power_on(&a);
    CHECK(native_course_dynamic_setup(&a,&asset,&epoch_sidecar,
                                      (NativeCourseDynamicInput){0}),
          "geometry epoch setup");
    CHECK(a.geometry_epoch==1 &&
              a.previous_geometry_epoch==a.geometry_epoch &&
              memcmp(a.previous_words,a.words,sizeof(a.words))==0,
          "setup drain changes geometry once then synchronizes snapshots");
    setup_epoch=a.geometry_epoch;
    CHECK(native_course_dynamic_setup(&a,&asset,&distinct,
                                      (NativeCourseDynamicInput){0}),
          "same-geometry semantic sidecar re-setup");
    CHECK(a.sidecar_identity!=original_identity &&
              a.geometry_epoch==setup_epoch &&
              a.previous_geometry_epoch==setup_epoch,
          "layout identity distinguishes sidecars without inventing an epoch");
    current=native_course_dynamic_overlay_current(&a);
    CHECK(current.identity==distinct.identity &&
              current.generation==a.geometry_epoch,
          "overlay key exposes semantic identity plus geometry epoch");
    publication_generation=a.generation;

    body(&a);
    CHECK(a.generation==publication_generation &&
              a.geometry_epoch==setup_epoch,
          "queued animation does not publish early");
    body(&a);
    CHECK(a.generation==publication_generation+1 && a.words[0]==10 &&
              a.geometry_epoch==setup_epoch,
          "identical raw republish preserves geometry epoch");
    body(&a);
    CHECK(a.generation==publication_generation+2 && a.words[0]==11 &&
              a.geometry_epoch==setup_epoch,
          "different raw word with identical delta preserves geometry epoch");
    body(&a);
    current=native_course_dynamic_overlay_current(&a);
    previous=native_course_dynamic_overlay_previous(&a);
    CHECK(a.generation==publication_generation+3 && a.words[0]==12 &&
              a.geometry_epoch==setup_epoch+1 &&
              a.previous_geometry_epoch==setup_epoch &&
              current.generation==setup_epoch+1 &&
              previous.generation==setup_epoch,
          "resolved delta change advances once with coherent prior snapshot");
    body(&a);
    current=native_course_dynamic_overlay_current(&a);
    CHECK(a.words[0]==99 && a.geometry_epoch==setup_epoch+2 &&
              current.lookup(current.context,7,0,0,&delta)==
                  NATIVE_COURSE_CORNER_UNRESOLVED,
          "resolved-to-unresolved transition advances geometry epoch");
    body(&a);
    current=native_course_dynamic_overlay_current(&a);
    CHECK(a.words[0]==98 && a.geometry_epoch==setup_epoch+2 &&
              current.lookup(current.context,7,0,0,&delta)==
                  NATIVE_COURSE_CORNER_UNRESOLVED,
          "unresolved-to-unresolved publication preserves geometry epoch");
    body(&a);
    current=native_course_dynamic_overlay_current(&a);
    CHECK(a.words[0]==13 && a.geometry_epoch==setup_epoch+3 &&
              current.lookup(current.context,7,0,0,&delta)==
                  NATIVE_COURSE_CORNER_VALUE && delta==-100,
          "unresolved-to-sentinel transition advances geometry epoch");

    native_course_dynamic_power_on(&b);
    CHECK(native_course_dynamic_setup(&b,&asset,&epoch_sidecar,
                                      (NativeCourseDynamicInput){0}) &&
              native_course_dynamic_setup(&b,&asset,&distinct,
                                          (NativeCourseDynamicInput){0}),
          "deterministic epoch replay setup");
    for(int i=0;i<7;++i) body(&b);
    CHECK(native_course_dynamic_state_hash(&a)==
              native_course_dynamic_state_hash(&b),
          "geometry epochs participate deterministically in state replay hash");
}

static void test_hash_validation_and_legacy_wrappers(void)
{
    NativeCourseDynamicRuntime a,b;
    NativeCourseDynamicSidecar same=practice_sidecar;
    NativeCourseDynamicSidecar malformed=practice_sidecar;
    NativeCourseDynamicProgram bad_program=practice_programs[0];
    NativeCourseAsset wrong_asset=asset;
    NativeCourseFace legacy_face,wrapped_face;
    NativeCourseTopSample legacy_sample,wrapped_sample;
    NativeCourseSupportQuery query={
        .x=.125,.y=.125,.probe_z=0,.max_above=2,.max_below=2,
        .preferred={NATIVE_COURSE_INVALID_ID,NATIVE_COURSE_INVALID_ID,
                    UINT16_MAX,UINT16_MAX},
    };
    native_course_dynamic_power_on(&a);
    native_course_dynamic_power_on(&b);
    CHECK(native_course_dynamic_setup(&a,&asset,&practice_sidecar,
                                      (NativeCourseDynamicInput){0}) &&
          native_course_dynamic_setup(&b,&asset,&same,
                                      (NativeCourseDynamicInput){0}),
          "identical sidecars at different addresses set up");
    CHECK(native_course_dynamic_state_hash(&a)==
          native_course_dynamic_state_hash(&b),
          "state hash excludes sidecar pointer identity");
#define HASH_FIELD(field,value,message) do {                               \
    NativeCourseDynamicRuntime changed=a; changed.field=(value);           \
    CHECK(native_course_dynamic_state_hash(&changed)!=                     \
          native_course_dynamic_state_hash(&a),message);                   \
} while(0)
    HASH_FIELD(words[111],9,"hash includes all global words");
    HASH_FIELD(previous_words[111],9,"hash includes previous words");
    HASH_FIELD(generation,a.generation+1,"hash includes generation");
    HASH_FIELD(previous_generation,a.previous_generation+1,
               "hash includes previous generation");
    HASH_FIELD(geometry_epoch,a.geometry_epoch+1,
               "hash includes geometry epoch");
    HASH_FIELD(previous_geometry_epoch,a.previous_geometry_epoch+1,
               "hash includes previous geometry epoch");
    HASH_FIELD(tick_phase,1,"hash includes 120 Hz sub-tick");
    HASH_FIELD(sidecar_identity,a.sidecar_identity+1,"hash includes sidecar identity");
#undef HASH_FIELD
    {
        NativeCourseDynamicRuntime changed=a;
        changed.owners[0].step_body_count++;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes timers");
        changed=a; changed.owners[0].active=!changed.owners[0].active;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes activity");
        changed=a; changed.owners[0].stream_resident=
            !changed.owners[0].stream_resident;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes residency");
        changed=a; changed.owners[0].stream_request_valid=true;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes stream request");
        changed=a; changed.owners[0].pending_valid=true;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes pending state");
        changed=a; changed.owners[0].applied_valid=false;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes applied state");
        changed=a; changed.input.player_position_valid[0]=true;
        changed.input.player_x[0]=17;
        CHECK(native_course_dynamic_state_hash(&changed)!=
              native_course_dynamic_state_hash(&a),"hash includes dynamic input");
    }

    malformed.identity++;
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "semantic hash mismatch is rejected");
    malformed=practice_sidecar; malformed.programs=NULL;
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "NULL program array is rejected before hashing");
    malformed=practice_sidecar; malformed.program_count=SIZE_MAX;
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "hostile program count is rejected before hashing");
    bad_program.states=NULL;
    malformed=practice_sidecar; malformed.programs=&bad_program;
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "NULL nested state array is rejected before hashing");
    bad_program=practice_programs[0];
    bad_program.stream_min=7; bad_program.stream_max=7;
    malformed=practice_sidecar; malformed.programs=&bad_program;
    malformed.identity=native_course_dynamic_sidecar_hash(&malformed);
    CHECK(native_course_dynamic_validate_sidecar(&malformed),
          "single-sector inclusive stream window validates");
    bad_program.stream_min=8;
    malformed.identity=native_course_dynamic_sidecar_hash(&malformed);
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "reversed inclusive stream window is rejected");
    malformed=overlay_sidecar; malformed.bindings=NULL;
    CHECK(!native_course_dynamic_validate_sidecar(&malformed),
          "NULL binding array is rejected before hashing");
    malformed=overlay_sidecar; malformed.bindings=bindings;
    {
        NativeCourseDynamicCornerBinding bad_binding=bindings[0];
        bad_binding.variant_offset=UINT32_MAX;
        malformed.bindings=&bad_binding;
        CHECK(!native_course_dynamic_validate_sidecar(&malformed),
              "out-of-range variant span is rejected before hashing");
    }
    wrong_asset.content_hash++;
    CHECK(!native_course_dynamic_setup(&a,&wrong_asset,&practice_sidecar,
                                       (NativeCourseDynamicInput){0}),
          "sidecar cannot bind the wrong immutable asset hash");
    {
        NativeCourseDynamicCornerBinding invalid_bindings[8];
        NativeCourseDynamicSidecar invalid_target=overlay_sidecar;
        memcpy(invalid_bindings,bindings,sizeof(bindings));
        invalid_bindings[0].patch_id=999;
        invalid_target.bindings=invalid_bindings;
        invalid_target.identity=native_course_dynamic_sidecar_hash(&invalid_target);
        CHECK(native_course_dynamic_validate_sidecar(&invalid_target) &&
              !native_course_dynamic_setup(&a,&asset,&invalid_target,
                                           (NativeCourseDynamicInput){0}),
              "valid sidecar with nonexistent binding target is rejected at bind");
    }

    CHECK(native_course_effective_render_mask(&asset,&patches[0],0)==
              native_course_effective_render_mask_with_overlay(
                  &asset,&patches[0],0,NULL),
          "legacy render-mask wrapper equals NULL-overlay API");
    CHECK(native_course_face_is_visible(
              &asset,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0})==
              native_course_face_is_visible_with_overlay(
                  &asset,NULL,
                  (NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0}),
          "legacy visibility wrapper equals NULL-overlay API");
    {
        NativeCourseFaceIterator legacy_iterator,wrapped_iterator;
        native_course_face_iterator_init(&legacy_iterator);
        native_course_face_iterator_init(&wrapped_iterator);
        for (;;) {
            bool legacy_found=native_course_face_next(
                &asset,&legacy_iterator,&legacy_face);
            bool wrapped_found=native_course_face_next_with_overlay(
                &asset,NULL,&wrapped_iterator,&wrapped_face);
            CHECK(legacy_found==wrapped_found,
                  "legacy iterator wrapper matches NULL-overlay completion");
            if (!legacy_found || !wrapped_found) break;
            CHECK(memcmp(&legacy_face,&wrapped_face,sizeof(legacy_face))==0,
                  "legacy iterator wrapper equals NULL-overlay face");
        }
    }
    CHECK(native_course_wall_column_face(
              &asset,7,1,6,&legacy_face)==
              native_course_wall_column_face_with_overlay(
                  &asset,NULL,7,1,6,&wrapped_face) &&
              memcmp(&legacy_face,&wrapped_face,sizeof(legacy_face))==0,
          "legacy wall-column wrapper equals NULL-overlay API");
    CHECK(native_course_face_from_ref(
              &asset,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},&legacy_face)==
          native_course_face_from_ref_with_overlay(
              &asset,NULL,(NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
              &wrapped_face) && memcmp(&legacy_face,&wrapped_face,
                                      sizeof(legacy_face))==0,
          "legacy face wrapper equals NULL-overlay API");
    {
        bool legacy_found = native_course_sample_top(
            &asset, (NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
            .125, .125, &legacy_sample);
        bool wrapped_found = native_course_sample_top_with_overlay(
            &asset, NULL, (NativeFaceRef){7,0,NATIVE_COURSE_FACE_TOP,0},
            .125, .125, &wrapped_sample);
        CHECK(legacy_found == wrapped_found &&
                  (!legacy_found ||
                   top_samples_equal(&legacy_sample, &wrapped_sample)),
              "legacy sample wrapper equals NULL-overlay API");
    }
    CHECK(native_course_find_support(&asset,&query,&legacy_sample)==
          native_course_find_support_with_overlay(&asset,NULL,&query,
                                                  &wrapped_sample),
          "legacy support wrapper equals NULL-overlay API");
    {
        NativeCourseVec3 p0v={.125f,.125f,-.15f},v0={0,0,1};
        NativeCourseVec3 p1v=p0v,v1=v0;
        CHECK(native_course_resolve_sphere_barriers(&asset,&p0v,&v0,.08f)==
              native_course_resolve_sphere_barriers_with_overlay(
                  &asset,NULL,&p1v,&v1,.08f) &&
              memcmp(&p0v,&p1v,sizeof(p0v))==0 &&
              memcmp(&v0,&v1,sizeof(v0))==0,
              "legacy barrier wrapper equals NULL-overlay API");
    }
}

static void test_ordered_multi_span_publish(void)
{
    enum { publisher_count=26 };
    NativeCourseDynamicRuntime runtime;
    NativeCourseDynamicSidecar sidecar={0};
    NativeCourseDynamicProgram programs[publisher_count];
    NativeCourseDynamicStatePatch states[publisher_count];
    NativeCourseDynamicWordSpan spans[publisher_count+1];
    NativeCourseDynamicStep steps[publisher_count][2];
    uint16_t values[publisher_count+1];
    NativeCourseDynamicCornerBinding binding={7,0,0,0,1,0,1,0};
    NativeCourseDynamicCornerVariant variant={25,0,0};
    uint64_t setup_generation;
    uint64_t setup_epoch;
    memset(programs,0,sizeof(programs)); memset(states,0,sizeof(states));
    memset(spans,0,sizeof(spans)); memset(steps,0,sizeof(steps));
    values[0]=100; values[1]=101;
    spans[0]=(NativeCourseDynamicWordSpan){0,1,&values[0]};
    spans[1]=(NativeCourseDynamicWordSpan){1,1,&values[1]};
    states[0]=(NativeCourseDynamicStatePatch){spans,2};
    for(size_t i=0;i<publisher_count;++i){
        if(i>0){
            values[i+1]=(uint16_t)i;
            spans[i+1]=(NativeCourseDynamicWordSpan){0,1,&values[i+1]};
            states[i]=(NativeCourseDynamicStatePatch){&spans[i+1],1};
        }
        steps[i][0]=(NativeCourseDynamicStep){
            .op=NATIVE_COURSE_DYNAMIC_HOLD,.duration_bodies=1};
        steps[i][1]=(NativeCourseDynamicStep){
            .op=NATIVE_COURSE_DYNAMIC_JUMP,.target_step=0};
        programs[i]=(NativeCourseDynamicProgram){
            .id=(uint32_t)i,.activation=NATIVE_COURSE_DYNAMIC_SETUP_OWNER,
            .flags=NATIVE_COURSE_DYNAMIC_PUBLISH_CURRENT,
            .states=&states[i],.state_count=1,
            .steps=steps[i],.step_count=2};
    }
    sidecar.asset_content_hash=asset.content_hash;
    sidecar.course_id=asset.course_id;
    sidecar.asset_version_major=asset.version_major;
    sidecar.asset_version_minor=asset.version_minor;
    sidecar.programs=programs; sidecar.program_count=publisher_count;
    sidecar.bindings=&binding; sidecar.binding_count=1;
    sidecar.variants=&variant; sidecar.variant_count=1;
    sidecar.identity=native_course_dynamic_sidecar_hash(&sidecar);
    CHECK(native_course_dynamic_validate_sidecar(&sidecar),
          "baseline plus 25 ordered publishers validate");
    native_course_dynamic_power_on(&runtime);
    CHECK(native_course_dynamic_setup(&runtime,&asset,&sidecar,
                                      (NativeCourseDynamicInput){0}),
          "multi-span ordered publisher setup");
    CHECK(runtime.words[0]==25 && runtime.words[1]==101,
          "baseline multi-span applies first and slot 25 wins overlap");
    setup_generation=runtime.generation;
    setup_epoch=runtime.geometry_epoch;
    CHECK(setup_epoch==1 && runtime.previous_geometry_epoch==setup_epoch,
          "ordered setup publishes one final geometry change");
    body(&runtime);
    CHECK(runtime.generation==setup_generation,
          "publish-current queues after this body's prior drain");
    body(&runtime);
    CHECK(runtime.generation==setup_generation+publisher_count &&
          runtime.words[0]==25 && runtime.words[1]==101 &&
          runtime.geometry_epoch==setup_epoch,
          "ordered intermediate writes with net-equal geometry do not dirty");
}

int main(void)
{
    asset.content_hash=native_course_content_hash(&asset);
    CHECK(asset.content_hash!=0,"asset semantic hash");
    test_practice(); test_beginner(); test_stream_window_boundaries();
    test_overlay(); test_geometry_epoch();
    test_hash_validation_and_legacy_wrappers();
    test_ordered_multi_span_publish();
    if(failures){fprintf(stderr,"%d dynamic test(s) failed\n",failures);return 1;}
    puts("native course dynamic tests: ok");
    return 0;
}
