if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)  # found by the importers, but only known in their folder
endif()
foreach(name glb_writer_test import_job_test)
    add_port_test(${name} importers assets core)
endforeach()
# Not a test: runs an importer without the program. import_game FILE MODS_FOLDER
add_executable(import_game import_game.cpp)
target_link_libraries(import_game PRIVATE importers)
foreach(name glb_writer_test import_job_test import_game)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:${name}>)
endforeach()
