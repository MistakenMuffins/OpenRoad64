// Names for the places of the original's members, from layout.inc: at::Bike::rpm has the offset and the
// type of Bike.rpm, at::Bike::SIZE is the size of a whole Bike.
#pragma once

#include "cpu.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"

// Stands for a type that we only ever use as an address: the original's pointers, and structs and arrays.
struct Pointer {};
struct Part {};

template <typename Stored>
struct Member {
    u32 offset;
    const char* name;
};

#define TYPE_f32 f32
#define TYPE_s32 s32
#define TYPE_u32 u32
#define TYPE_s16 s16
#define TYPE_u16 u16
#define TYPE_u8 u8
#define TYPE_VEC3 Vec3f
#define TYPE_QUAT Quat
#define TYPE_POINTER Pointer
#define TYPE_PART Part
#define STRUCT(struct_name, size)      \
    namespace at::struct_name {        \
    inline constexpr u32 SIZE = size;  \
    }
#define MEMBER(struct_name, type, member, offset)                      \
    namespace at::struct_name {                                        \
    inline constexpr ::Member<TYPE_##type> member{offset, #member};    \
    }
#include "layout.inc"
#undef STRUCT
#undef MEMBER
#undef TYPE_f32
#undef TYPE_s32
#undef TYPE_u32
#undef TYPE_s16
#undef TYPE_u16
#undef TYPE_u8
#undef TYPE_VEC3
#undef TYPE_QUAT
#undef TYPE_POINTER
#undef TYPE_PART
