// Compares every line of layout.inc with the decomp's headers. Only compiled, never run: for a 32-bit
// processor, whose structs look like the console's.
#include "common.h"
#include "ai/racer.h"
#include "audio/sound.h"
#include "physics/bike.h"
#include "gfx/model.h"
#include "race/event.h"
#include "race/race.h"
#include "world/link.h"
#include "world/obj.h"
#include "world/particle.h"
#include "world/road.h"
#include "world/scenery.h"

typedef Vec3f VEC3;
typedef Vec4f QUAT;

#define SAME_TYPE(struct_name, type, member) \
    _Static_assert(__builtin_types_compatible_p(type, __typeof__(((struct_name*)0)->member)), "wrong type: " #struct_name "." #member);
#define CHECK_f32(s, m) SAME_TYPE(s, f32, m)
#define CHECK_s32(s, m) SAME_TYPE(s, s32, m)
#define CHECK_u32(s, m) SAME_TYPE(s, u32, m)
#define CHECK_s16(s, m) SAME_TYPE(s, s16, m)
#define CHECK_u16(s, m) SAME_TYPE(s, u16, m)
#define CHECK_u8(s, m) SAME_TYPE(s, u8, m)
#define CHECK_VEC3(s, m) SAME_TYPE(s, VEC3, m)
#define CHECK_QUAT(s, m) SAME_TYPE(s, QUAT, m)
#define CHECK_POINTER(s, m) _Static_assert(sizeof(*((s*)0)->m) != 0, "not a pointer: " #s "." #m);
#define CHECK_PART(s, m)

#define STRUCT(name, size) _Static_assert(sizeof(name) == size, "wrong size: " #name);
#define MEMBER(struct_name, type, member, offset) \
    _Static_assert(__builtin_offsetof(struct_name, member) == offset, "wrong offset: " #struct_name "." #member); \
    CHECK_##type(struct_name, member)
#include "layout.inc"
