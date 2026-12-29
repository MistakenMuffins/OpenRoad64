# The game's own code. It knows nothing about windows, sound or networks.
add_library(game STATIC
    attachments.cpp
    cues.cpp
    gestures.cpp
    cars/beside_road.cpp
    cars/car_blocks.cpp
    cars/car_body.cpp
    cars/car_driver.cpp
    cars/car_others.cpp
    cars/car_road.cpp
    cars/car_route.cpp
    cars/car_steering.cpp
    cars/car_stuck.cpp
    cars/car_tasks.cpp
    cars/car_turn.cpp
    cars/car_physics.cpp
    cars/car_solids.cpp
    cars/car_signals.cpp
    cars/car_tires.cpp
    cars/car_tuning.cpp
    cars/car_upright.cpp
    cars/car_wheels.cpp
    cars/free_cars.cpp
    cars/room_ahead.cpp
    cars/vehicle_hits.cpp
    core/angles.cpp
    core/quat.cpp
    core/vec.cpp
    object_lights.cpp
    things/moving_object.cpp
    original_bugs.cpp
    people/people.cpp
    people/spawn.cpp
    physics/attack.cpp
    physics/bike.cpp
    physics/bike_step.cpp
    physics/bike_controls.cpp
    physics/bike_contacts.cpp
    physics/body.cpp
    physics/collide.cpp
    physics/collisions.cpp
    physics/draft.cpp
    physics/forces.cpp
    physics/ground.cpp
    physics/handling.cpp
    physics/hits.cpp
    physics/lying.cpp
    physics/rider_step.cpp
    physics/static_things.cpp
    physics/weapons.cpp
    physics/wheel_forces.cpp
    race/bezier2.cpp
    race/grudges.cpp
    race/live_changes.cpp
    race/near_cells.cpp
    race/patrol.cpp
    race/pickups.cpp
    race/police.cpp
    race/police_watch.cpp
    race/put_back.cpp
    race/race.cpp
    race/race_content.cpp
    race/race_step.cpp
    race/racer_info.cpp
    race/road_blocks.cpp
    race/road_map.cpp
    race/road_place.cpp
    race/roads.cpp
    race/score.cpp
    race/approach.cpp
    race/start_rows.cpp
    race/track_path.cpp
    race/track_turns.cpp
    riders/cpu_attack.cpp
    riders/cpu_drive.cpp
    riders/cpu_rider.cpp
    riders/lane.cpp
    riders/ordered_target.cpp
    riders/orders.cpp
    riders/pace.cpp
    riders/pick.cpp
    riders/tasks.cpp
    riders/way.cpp
    riders/way_drive.cpp
    riders/way_turn.cpp
    riders/clear_line.cpp
    things/loose_object.cpp
    things/motion.cpp
    things/object_hits.cpp
    things/object_shape.cpp
    things/taken_things.cpp
    traffic/police_cars.cpp
    traffic/spawn.cpp
    traffic/traffic.cpp
    world.cpp
    zones.cpp)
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
