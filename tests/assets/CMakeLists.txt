# The tests that need the player's ROM are skipped unless they are told where it is.
set(OR64_TEST_ROM "" CACHE FILEPATH "Road Rash 64 (USA), to test the assets with")

add_port_test(asset_test assets mods)
add_port_test(glb_test assets game)
add_port_test(rom_test assets psapi)
target_compile_definitions(rom_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(rom_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")

# Not a test: draws all models and pictures for us to look at.
add_executable(asset_sheets asset_sheets.cpp)
target_link_libraries(asset_sheets PRIVATE assets)
if(MSVC)
    target_compile_options(asset_sheets PRIVATE /W4 /utf-8)
endif()
