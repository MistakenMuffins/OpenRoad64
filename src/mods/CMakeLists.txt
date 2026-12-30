# Reads mods and runs their Lua scripts.
set(LUA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/lua)
file(GLOB LUA_SOURCES ${LUA_DIR}/*.c)
# Built as C++, so that an error in a script is a C++ exception. As C it jumps out of our functions
# without cleaning up, which crashed the program.
set_source_files_properties(${LUA_SOURCES} PROPERTIES LANGUAGE CXX)

add_library(lua STATIC ${LUA_SOURCES})
target_include_directories(lua SYSTEM PUBLIC ${LUA_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/sol2)
target_compile_definitions(lua INTERFACE SOL_ALL_SAFETIES_ON=1 SOL_USING_CXX_LUA=1 SOL_PRINT_ERRORS=0)
if(MSVC)
    target_compile_options(lua PRIVATE /w /EHsc "/FI${CMAKE_CURRENT_SOURCE_DIR}/lua_config.hpp")
else()
    target_compile_options(lua PRIVATE -w -include ${CMAKE_CURRENT_SOURCE_DIR}/lua_config.hpp)
endif()
# Only these two have loops of their own that a script can make very long.
set_source_files_properties(${LUA_DIR}/lstrlib.c ${LUA_DIR}/ltablib.c PROPERTIES COMPILE_DEFINITIONS OR64_COUNT_STEPS)

add_library(mods STATIC lua_api.cpp lua_args.cpp lua_lights.cpp lua_pieces.cpp lua_objects.cpp lua_orders.cpp lua_people.cpp lua_play.cpp lua_police.cpp lua_riders.cpp lua_save.cpp lua_seats.cpp
    lua_sandbox.cpp lua_scripts.cpp lua_talk.cpp lua_tasks.cpp lua_things.cpp lua_vehicles.cpp lua_world.cpp mod.cpp mod_archive.cpp mod_content.cpp mod_description.cpp mod_folders.cpp mod_lang.cpp mod_saves.cpp sha256.cpp ui_api.cpp ui_drawing.cpp ui_scripts.cpp)
target_link_libraries(mods PUBLIC core game debug_tools PRIVATE assets lua)
# Lua's libraries count their steps with a function in lua_sandbox.cpp.
target_link_libraries(lua PRIVATE mods)
if(MSVC)
    target_compile_options(mods PRIVATE /W4 /utf-8 /bigobj)
endif()
