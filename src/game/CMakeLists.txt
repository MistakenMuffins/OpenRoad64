# The game's own code. It knows nothing about windows, sound or networks.
add_library(game STATIC stand_in_ride.cpp world.cpp)
target_link_libraries(game PUBLIC core)
if(MSVC)
    target_compile_options(game PRIVATE /W4 /utf-8)
endif()
# Never a multiplication and an addition in one: it rounds once instead of twice, so results would
# differ from the original and between PCs. MSVC's own compiler doesn't do it unless asked.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND MSVC)
    target_compile_options(game PUBLIC /clang:-ffp-contract=off)
elseif(NOT MSVC)
    target_compile_options(game PUBLIC -ffp-contract=off)
endif()
