#include "net/world_parts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <type_traits>

#include "game/cars/car_driver.hpp"
#include "game/cars/car_physics.hpp"
#include "game/cars/free_cars.hpp"
#include "game/race/track_path.hpp"
#include "game/race/live_changes.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/things/seats.hpp"

namespace {

// How many values each enum has.
template <typename T>
constexpr int COUNT_OF = 0;
template <> constexpr int COUNT_OF<AimKind> = AIM_KIND_COUNT;
template <> constexpr int COUNT_OF<AttackMove> = ATTACK_MOVE_COUNT;
template <> constexpr int COUNT_OF<BikeState> = 14;
template <> constexpr int COUNT_OF<CarChase> = CAR_CHASE_COUNT;
template <> constexpr int COUNT_OF<CarMove> = CAR_MOVE_COUNT;
template <> constexpr int COUNT_OF<CarTask> = CAR_TASK_COUNT;
template <> constexpr int COUNT_OF<ChaseEnd> = CHASE_END_COUNT;
template <> constexpr int COUNT_OF<ControlsFilter> = 5;
template <> constexpr int COUNT_OF<GestureUse> = GESTURE_USE_COUNT;
template <> constexpr int COUNT_OF<CueKind> = CUE_KIND_COUNT;
template <> constexpr int COUNT_OF<DriveMode> = DRIVE_MODE_COUNT + 1;
template <> constexpr int COUNT_OF<FallPose> = 5;
template <> constexpr int COUNT_OF<FrictionKind> = static_cast<int>(FRICTION_KIND_COUNT);
template <> constexpr int COUNT_OF<GameMode> = GAME_MODE_COUNT;
template <> constexpr int COUNT_OF<Gang> = GANG_COUNT;
template <> constexpr int COUNT_OF<Handling> = HANDLING_COUNT;
template <> constexpr int COUNT_OF<MindsRiders> = MINDS_RIDERS_COUNT;
template <> constexpr int COUNT_OF<PersonState> = PERSON_STATE_COUNT + 1;
template <> constexpr int COUNT_OF<PickupKind> = PICKUP_KIND_COUNT + 1;
template <> constexpr int COUNT_OF<PoliceDuty> = POLICE_DUTY_COUNT;
template <> constexpr int COUNT_OF<PowerUp> = POWER_UP_COUNT;
template <> constexpr int COUNT_OF<RaceLevel> = static_cast<int>(RACE_LEVEL_COUNT);
template <> constexpr int COUNT_OF<RacePhase> = 3;
template <> constexpr int COUNT_OF<StateOrder> = STATE_ORDER_COUNT;
template <> constexpr int COUNT_OF<RideTask> = RIDE_TASK_COUNT;
template <> constexpr int COUNT_OF<RiderControl> = RIDER_CONTROL_COUNT;
template <> constexpr int COUNT_OF<RiderState> = 2;
template <> constexpr int COUNT_OF<SeatKind> = 2;
template <> constexpr int COUNT_OF<SirenChoice> = SIREN_CHOICE_COUNT;
template <> constexpr int COUNT_OF<Surface> = SURFACE_COUNT;
template <> constexpr int COUNT_OF<TurnStage> = TURN_STAGE_COUNT;
template <> constexpr int COUNT_OF<VehicleKind> = VEHICLE_KIND_COUNT + 1;
template <> constexpr int COUNT_OF<WalkKind> = WALK_KIND_COUNT;
template <> constexpr int COUNT_OF<Weapon> = WEAPON_COUNT;
template <> constexpr int COUNT_OF<WheelState> = 4;

template <typename T, typename Wanted>
concept Is = std::same_as<std::remove_const_t<T>, Wanted>;

// --- The lists. `data` is a PartWriter or a PartReader, which goes through the members one after the other ---

template <typename Data, Is<Vec2f> T>
void listMembers(Data& data, T& vec) {
    auto& [x, y] = vec;
    data(x, y);
}
template <typename Data, Is<Vec3f> T>
void listMembers(Data& data, T& vec) {
    auto& [x, y, z] = vec;
    data(x, y, z);
}
template <typename Data, Is<Quat> T>
void listMembers(Data& data, T& quat) {
    auto& [x, y, z, w] = quat;
    data(x, y, z, w);
}
template <typename Data, Is<Axes> T>
void listMembers(Data& data, T& axes) {
    auto& [x, y, z] = axes;
    data(x, y, z);
}
template <typename Data, Is<RiderId> T>
void listMembers(Data& data, T& id) {
    auto& [index, generation] = id;
    data(index, generation);
}
template <typename Data, Is<VehicleId> T>
void listMembers(Data& data, T& id) {
    auto& [index, generation] = id;
    data(index, generation);
}
template <typename Data, Is<Random> T>
void listMembers(Data& data, T& random) {
    auto& [seed] = random;
    data(seed);
}
template <typename Data, Is<Blame> T>
void listMembers(Data& data, T& blame) {
    auto& [last_hitter, racer, time, chain] = blame;
    data(last_hitter, racer, time, chain);
}

template <typename Data, Is<Sphere> T>
void listMembers(Data& data, T& sphere) {
    auto& [middle, radius] = sphere;
    data(middle, radius);
}
template <typename Data, Is<BodyParams> T>
void listMembers(Data& data, T& params) {
    auto& [mass, radius, max_radius, inertia, inv_inertia, friction_kind, drag_scale, sphere_count, spheres] = params;
    data(mass, radius, max_radius, inertia, inv_inertia, friction_kind, drag_scale, sphere_count, spheres);
}
template <typename Data, Is<BikeParams> T>
void listMembers(Data& data, T& params) {
    auto& [max_rpm, peak_rpm, max_torque, idle_torque, redline_torque, max_braking_torque, max_braking_time, cg_height, nose_height,
           tail_height, nose_radius, tail_radius, wheelbase, rider_x, rider_height, reduction, min_gear, max_gear, gear_ratio,
           wheelie_spring, wheelie_angle, stoppie_spring, stoppie_angle, air_roll_spring, air_pitch_spring, air_yaw_spring,
           max_slide_time] = params;
    data(max_rpm, peak_rpm, max_torque, idle_torque, redline_torque, max_braking_torque, max_braking_time, cg_height, nose_height,
         tail_height, nose_radius, tail_radius, wheelbase, rider_x, rider_height, reduction, min_gear, max_gear, gear_ratio,
         wheelie_spring, wheelie_angle, stoppie_spring, stoppie_angle, air_roll_spring, air_pitch_spring, air_yaw_spring,
         max_slide_time);
}
template <typename Data, Is<BikeTuning> T>
void listMembers(Data& data, T& tuning) {
    auto& [bike, body, extra_health, air_gravity_scale, is_cruiser, gang] = tuning;
    data(bike, body, extra_health, air_gravity_scale, is_cruiser, gang);
}
template <typename Data, Is<Friction> T>
void listMembers(Data& data, T& friction) {
    auto& [grip, slide] = friction;
    data(grip, slide);
}
template <typename Data, Is<SurfaceTuning> T>
void listMembers(Data& data, T& tuning) {
    auto& [friction, roll_drag, height, bounce] = tuning;
    data(friction, roll_drag, height, bounce);
}
template <typename Data, Is<LevelTuning> T>
void listMembers(Data& data, T& tuning) {
    auto& [bike_health, lean_spring_scale, lean_spring_air, slide_time_scale, extra_slip_angle, tire, grip, top_speed, rubber_band_gap, first_weapon] = tuning;
    data(bike_health, lean_spring_scale, lean_spring_air, slide_time_scale, extra_slip_angle, tire, grip, top_speed, rubber_band_gap, first_weapon);
}
template <typename Data, Is<AttackMoveTuning> T>
void listMembers(Data& data, T& move) {
    auto& [speed, windup_end, hold_time, next_from, hit_start, hit_end, tap, can_hold, reach, angle_start, angle_end, radius, jams_wheel,
           hits_rider, stuns, blinds] = move;
    data(speed, windup_end, hold_time, next_from, hit_start, hit_end, tap, can_hold, reach, angle_start, angle_end, radius, jams_wheel,
         hits_rider, stuns, blinds);
}
template <typename Data, Is<WeaponTuning> T>
void listMembers(Data& data, T& weapon) {
    auto& [push, damage] = weapon;
    data(push, damage);
}
template <typename Data, Is<RideTuning> T>
void listMembers(Data& data, T& tuning) {
    auto& [gravity, air_gravity, drag, drag_sq, friction, surfaces, levels, attack_moves, weapons] = tuning;
    data(gravity, air_gravity, drag, drag_sq, friction, surfaces, levels, attack_moves, weapons);
}

template <typename Data, Is<Body> T>
void listMembers(Data& data, T& body) {
    auto& [params, at_rest, no_rest, pos, vel, speed, accel, euler, axes, quat, ang_vel, ang_mom, pos_next, vel_next, speed_next,
           ang_vel_next, euler_next, axes_next, quat_next, force, torque, impulse, ang_impulse, step, spheres_ready, spheres_now,
           spheres_next] = body;
    data(params, at_rest, no_rest, pos, vel, speed, accel, euler, axes, quat, ang_vel, ang_mom, pos_next, vel_next, speed_next,
         ang_vel_next, euler_next, axes_next, quat_next, force, torque, impulse, ang_impulse, step, spheres_ready, spheres_now,
         spheres_next);
}
template <typename Data, Is<GroundTriangle> T>
void listMembers(Data& data, T& triangle) {
    auto& [cell, corners] = triangle;
    data(cell, corners);
}
template <typename Data, Is<GroundFind> T>
void listMembers(Data& data, T& find) {
    auto& [triangle, normal, surface] = find;
    data(triangle, normal, surface);
}
template <typename Data, Is<GroundPoint> T>
void listMembers(Data& data, T& point) {
    auto& [x, y, z, searched_cell, now, before, color] = point;
    data(x, y, z, searched_cell, now, before, color);
}
template <typename Data, Is<BikeWheel> T>
void listMembers(Data& data, T& wheel) {
    auto& [is_front, radius, hit_radius, moment, max_sin_slip_angle, slide_friction, grip_friction, state, new_state, omega, theta,
           torque, prev_pos, pos, pos_next, arm, arm_next, vel, vel_next, speed_next, force, normal_axis, side_axis, sliding_fract,
           slide_timer, slide_side_drag, grip_side_drag, jam_timer, jammed] = wheel;
    data(is_front, radius, hit_radius, moment, max_sin_slip_angle, slide_friction, grip_friction, state, new_state, omega, theta,
         torque, prev_pos, pos, pos_next, arm, arm_next, vel, vel_next, speed_next, force, normal_axis, side_axis, sliding_fract,
         slide_timer, slide_side_drag, grip_side_drag, jam_timer, jammed);
}
template <typename Data, Is<RiderValues> T>
void listMembers(Data& data, T& values) {
    auto& [grip, power, top_speed, gravity, damage_taken, damage_dealt] = values;
    data(grip, power, top_speed, gravity, damage_taken, damage_dealt);
}
template <typename Data, Is<Bike> T>
void listMembers(Data& data, T& bike) {
    auto& [racer, values, params, speed_scale, gravity_scale, air_gravity_scale, grip, blame, forward_axis, normal_axis, side_axis, level_side,
           wheel_force, state, new_state, body, wheel, gear, rpm, desired_rpm, avg_rpm, engine_off, start_timer, brake_timer, auto_shift,
           desired_roll, safe_angle, safe_center, max_turn_angle, turn_angle, lean_spring_fract, drag_factor, terrain_pitch, bank_angle,
           sin_bank_angle, cos_bank_angle, sin_slip_angle, cos_slip_angle, obj, depth, prev_surface, on_top, top, vehicle_under, off_world, water_depth,
           front_arm, rear_arm, front_pos, rear_pos, front_reach, rear_reach, rear_dx, rear_dz, rear_ground_z, front_sus_travel,
           rear_sus_travel, wheelie_timer, crash_timer, crash_anim_timer, airborne_timer, ground_timer, slide_timer, extend_crash,
           tumbling, rider_on, on_side, hit_hard, hop_step, spin_angles, health, max_health, speed_factor, odometer, weapon_count, speedometer,
           anim_lean, slide_anim, stick_pitch, draw_pos, draw_rear_pos] = bike;
    data(racer, values, params, speed_scale, gravity_scale, air_gravity_scale, grip, blame, forward_axis, normal_axis, side_axis, level_side,
         wheel_force, state, new_state, body, wheel, gear, rpm, desired_rpm, avg_rpm, engine_off, start_timer, brake_timer, auto_shift,
         desired_roll, safe_angle, safe_center, max_turn_angle, turn_angle, lean_spring_fract, drag_factor, terrain_pitch, bank_angle,
         sin_bank_angle, cos_bank_angle, sin_slip_angle, cos_slip_angle, obj, depth, prev_surface, on_top, top, vehicle_under, off_world, water_depth,
         front_arm, rear_arm, front_pos, rear_pos, front_reach, rear_reach, rear_dx, rear_dz, rear_ground_z, front_sus_travel,
         rear_sus_travel, wheelie_timer, crash_timer, crash_anim_timer, airborne_timer, ground_timer, slide_timer, extend_crash,
         tumbling, rider_on, on_side, hit_hard, hop_step, spin_angles, health, max_health, speed_factor, odometer, weapon_count, speedometer,
         anim_lean, slide_anim, stick_pitch, draw_pos, draw_rear_pos);
}
template <typename Data, Is<RiderAttack> T>
void listMembers(Data& data, T& attack) {
    auto& [move, timing, weapon, selected, button, damage, push, side, attacking, can_attack, blow_released, blow_live, blow_done, has_hit,
           timer, time, anim_time, hold_from, combo_window, shows_weapon, body, is_placed, direction, blow_speed, power_up,
           power_up_time] = attack;
    data(move, timing, weapon, selected, button, damage, push, side, attacking, can_attack, blow_released, blow_live, blow_done, has_hit,
         timer, time, anim_time, hold_from, combo_window, shows_weapon, body, is_placed, direction, blow_speed, power_up,
         power_up_time);
}
template <typename Data, Is<RiderBody> T>
void listMembers(Data& data, T& rider) {
    auto& [racer, seat, blame, state, new_state, body, ground_normal, depth, obj, off_world, max_health, health, on_bike, launch_me, lying,
           fall_pose, daze_timer, blind_time, stun_time, nearest, nearest_distance, next_nearest, next_nearest_distance, attack, draw_pos] = rider;
    data(racer, seat, blame, state, new_state, body, ground_normal, depth, obj, off_world, max_health, health, on_bike, launch_me, lying,
         fall_pose, daze_timer, blind_time, stun_time, nearest, nearest_distance, next_nearest, next_nearest_distance, attack, draw_pos);
}

template <typename Data, Is<RacerInfo> T>
void listMembers(Data& data, T& info) {
    auto& [node, t, node_length, node_dist, lap, has_reached_path, off_track, off_track_ridden, off_track_gain, skipped, is_cheater, nearest, ahead, behind,
           nearest_gap, ahead_gap, behind_gap, racing, is_cop, busted, wrecked, finished, cop_finished, is_it, race_time] = info;
    data(node, t, node_length, node_dist, lap, has_reached_path, off_track, off_track_ridden, off_track_gain, skipped, is_cheater, nearest, ahead, behind,
         nearest_gap, ahead_gap, behind_gap, racing, is_cop, busted, wrecked, finished, cop_finished, is_it, race_time);
}
template <typename Data, Is<PoliceState> T>
void listMembers(Data& data, T& police) {
    auto& [chase_time, siren_time, is_siren_on, duty, chased, last_end, patrols, patrols_backward, patrol_speed, siren, is_called, call_dist] = police;
    data(chase_time, siren_time, is_siren_on, duty, chased, last_end, patrols, patrols_backward, patrol_speed, siren, is_called, call_dist);
}
template <typename Data, Is<PathPos> T>
void listMembers(Data& data, T& path) {
    auto& [off_since, off_ridden, seg, t, offset, normal, node, road_offset, normal_ahead, at_end, way_angle] = path;
    data(off_since, off_ridden, seg, t, offset, normal, node, road_offset, normal_ahead, at_end, way_angle);
}
template <typename Data, Is<RiderCharacter> T>
void listMembers(Data& data, T& character) {
    auto& [profile, drive, fight, pace] = character;
    data(profile, drive, fight, pace);
}
template <typename Data, Is<CpuDecision> T>
void listMembers(Data& data, T& decision) {
    auto& [other, wants_hit, next_time] = decision;
    data(other, wants_hit, next_time);
}
template <typename Data, Is<CpuWants> T>
void listMembers(Data& data, T& wants) {
    auto& [is_known, offset, throttle, buttons] = wants;
    data(is_known, offset, throttle, buttons);
}
template <typename Data, Is<CpuState> T>
void listMembers(Data& data, T& cpu) {
    auto& [is_ready, number, smooth_speed, smooth_accel, stuck_checks, start_offset, cruise_offset, cruise_time, easy_radius,
           steer_stiffness, wanted_offset, wanted_lean, slip_time, left_edge, left_shoulder, right_edge, right_shoulder, next_obstacle,
           lead_player, main_target, near_target, target_time, decisions, next_attack, attack_time, taunt_time, win_taunt_time,
           held_buttons, flip_buttons, wants] = cpu;
    data(is_ready, number, smooth_speed, smooth_accel, stuck_checks, start_offset, cruise_offset, cruise_time, easy_radius,
         steer_stiffness, wanted_offset, wanted_lean, slip_time, left_edge, left_shoulder, right_edge, right_shoulder, next_obstacle,
         lead_player, main_target, near_target, target_time, decisions, next_attack, attack_time, taunt_time, win_taunt_time,
         held_buttons, flip_buttons, wants);
}
template <typename Data, Is<ObjectId> T>
void listMembers(Data& data, T& id) {
    auto& [index, generation] = id;
    data(index, generation);
}
template <typename Data, Is<PersonId> T>
void listMembers(Data& data, T& id) {
    data(id.index, id.generation);
}
template <typename Data, Is<Aim> T>
void listMembers(Data& data, T& aim) {
    auto& [kind, rider, person, vehicle, place] = aim;
    data(kind, rider, person, vehicle, place);
}
template <typename Data, Is<TaskState> T>
void listMembers(Data& data, T& state) {
    auto& [speed, is_done, aim_node, aim_t, goes_straight, has_no_way, has_own_way, turn, turn_side, turn_time, stuck_time, rounds_back, next_task, next_aim, next_distance,
           next_speed] = state;
    data(speed, is_done, aim_node, aim_t, goes_straight, has_no_way, has_own_way, turn, turn_side, turn_time, stuck_time, rounds_back, next_task, next_aim, next_distance,
         next_speed);
}
template <typename Data, Is<RiderOrders> T>
void listMembers(Data& data, T& orders) {
    auto& [has_offset, offset, dodges, speed, most_speed, has_target, target, held, pressed, press_until, kept_off, task, aim, distance, is_backward, task_step,
           task_state, has_controls, steer, pitch, throttle, buttons] = orders;
    data(has_offset, offset, dodges, speed, most_speed, has_target, target, held, pressed, press_until, kept_off, task, aim, distance, is_backward, task_step,
         task_state, has_controls, steer, pitch, throttle, buttons);
}
template <typename Data, Is<RiderFigure> T>
void listMembers(Data& data, T& figure) {
    auto& [is_woman, skin] = figure;
    data(is_woman, skin);
}
template <typename Data, Is<Deed> T>
void listMembers(Data& data, T& deed) {
    auto& [victim, bumped, attacked, hit, knocked_out, ever_bumped, ever_attacked, ever_hit, knockouts] = deed;
    data(victim, bumped, attacked, hit, knocked_out, ever_bumped, ever_attacked, ever_hit, knockouts);
}
template <typename Data, Is<GangDeed> T>
void listMembers(Data& data, T& deed) {
    auto& [attacked, hit, knocked_out, ever_attacked, ever_hit, knockouts] = deed;
    data(attacked, hit, knocked_out, ever_attacked, ever_hit, knockouts);
}
template <typename Data, Is<Deeds> T>
void listMembers(Data& data, T& deeds) {
    auto& [riders, gangs] = deeds;
    data(riders, gangs);
}
template <typename Data, Is<Gesture> T>
void listMembers(Data& data, T& gesture) {
    auto& [kind, start_step, use] = gesture;
    data(kind, start_step, use);
}
template <typename Data, Is<JoinPlace> T>
void listMembers(Data& data, T& place) {
    auto& [is_set, pos, heading, speed] = place;
    data(is_set, pos, heading, speed);
}
template <typename Data, Is<LightRules> T>
void listMembers(Data& data, T& rules) {
    auto& [has_rule, on] = rules;
    data(has_rule, on);
}
template <typename Data, Is<HeldSticks> T>
void listMembers(Data& data, T& held) {
    auto& [steer, pitch, throttle] = held;
    data(steer, pitch, throttle);
}
template <typename Data, Is<Seat> T>
void listMembers(Data& data, T& seat) {
    auto& [vehicle, object, drives, is_players, camera_distance, camera_height, leaves, way_out] = seat;
    data(vehicle, object, drives, is_players, camera_distance, camera_height, leaves, way_out);
}
template <typename Data, Is<Rider> T>
void listMembers(Data& data, T& rider) {
    auto& [name, bike, figure, model, voice, attachments, gesture, has_lights, lights, hidden_pieces, control, player, finish_step, place, finish_pose, is_out, score, score_place, people_hit, rivals_downed, police_knocked_out, order, is_active, machine, body, buttons_before, mod_buttons, mod_buttons_before, held,
           controls_filter, info, police, path, gang, first_weapon, first_weapons, deeds, random, character, cpu, orders, is_beside_race, join_place, wish, seat] = rider;
    data(name, bike, figure, model, voice, attachments, gesture, has_lights, lights, hidden_pieces, control, player, finish_step, place, finish_pose, is_out, score, score_place, people_hit, rivals_downed, police_knocked_out, order, is_active, machine, body, buttons_before, mod_buttons, mod_buttons_before, held,
         controls_filter, info, police, path, gang, first_weapon, first_weapons, deeds, random, character, cpu, orders, is_beside_race, join_place, wish, seat);
}

template <typename Data, Is<TrackPos> T>
void listMembers(Data& data, T& place) {
    auto& [rider, dist] = place;
    data(rider, dist);
}
template <typename Data, Is<VehicleModel> T>
void listMembers(Data& data, T& model) {
    auto& [object_kind, kind, height, width, length, speed_scale] = model;
    data(object_kind, kind, height, width, length, speed_scale);
}
template <typename Data, Is<AddedVehicle> T>
void listMembers(Data& data, T& vehicle) {
    auto& [model, like, mass, front, foot] = vehicle;
    data(model, like, mass, front, foot);
}
template <typename Data, Is<CarControls> T>
void listMembers(Data& data, T& controls) {
    auto& [steer, throttle, brake, reverses, has_handbrake] = controls;
    data(steer, throttle, brake, reverses, has_handbrake);
}
template <typename Data, Is<CarOrders> T>
void listMembers(Data& data, T& orders) {
    auto& [has_offset, offset, speed, most_speed, minds_others, minds_riders, task, aim, distance, task_step, has_controls, controls, has_driver] = orders;
    data(has_offset, offset, speed, most_speed, minds_others, minds_riders, task, aim, distance, task_step, has_controls, controls, has_driver);
}
template <typename Data, Is<CarValues> T>
void listMembers(Data& data, T& values) {
    auto& [grip, steering, power, braking, top_speed] = values;
    data(grip, steering, power, braking, top_speed);
}
template <typename Data, Is<CarMotion> T>
void listMembers(Data& data, T& motion) {
    auto& [controls, steer_angle, needs_ground, wheels_down, slide, air_seconds, still_seconds, helpless_seconds, righting, was_righted] = motion;
    data(controls, steer_angle, needs_ground, wheels_down, slide, air_seconds, still_seconds, helpless_seconds, righting, was_righted);
}
template <typename Data, Is<CarWay> T>
void listMembers(Data& data, T& way) {
    auto& [is_done, curve, t, is_against, next_ends, aim_curve, aim_t, aim_road, has_no_way, goes_straight, move, move_time, move_side, turn_time, stuck_time, wait_time,
           free_time, tries, road_curve, road_t, road_height, next_task, next_aim, next_distance] = way;
    data(is_done, curve, t, is_against, next_ends, aim_curve, aim_t, aim_road, has_no_way, goes_straight, move, move_time, move_side, turn_time, stuck_time, wait_time,
         free_time, tries, road_curve, road_t, road_height, next_task, next_aim, next_distance);
}
template <typename Data, Is<CarBeside> T>
void listMembers(Data& data, T& beside) {
    auto& [is_at_road, is_on_road, height, along_speed, side_speed, half_length, half_width] = beside;
    data(is_at_road, is_on_road, height, along_speed, side_speed, half_length, half_width);
}
template <typename Data, Is<CarDuty> T>
void listMembers(Data& data, T& duty) {
    auto& [is_chasing, goes_back, waited] = duty;
    data(is_chasing, goes_back, waited);
}
template <typename Data, Is<CarState> T>
void listMembers(Data& data, T& state) {
    auto& [motion, way, beside, duty] = state;
    data(motion, way, beside, duty);
}
template <typename Data, Is<CarSignals> T>
void listMembers(Data& data, T& signals) {
    auto& [siren, honk_until, is_engine_silent] = signals;
    data(siren, honk_until, is_engine_silent);
}
template <typename Data, Is<Vehicle> T>
void listMembers(Data& data, T& vehicle) {
    auto& [object_kind, kind, added, number, is_driving, off_world, is_kept, lights, dir, offset, lane_side, node, t, node_length, node_dist, dist, order,
           wheelbase, height, width, length, mass, mode, new_mode, speed_scale, target_speed, accel, chase_time, chase, chased, last_end, body, obj, ground_normal, level_side,
           pass_dist_sq, orders, values, is_free, is_roaming, state, signals] = vehicle;
    data(object_kind, kind, added, number, is_driving, off_world, is_kept, lights, dir, offset, lane_side, node, t, node_length, node_dist, dist, order,
         wheelbase, height, width, length, mass, mode, new_mode, speed_scale, target_speed, accel, chase_time, chase, chased, last_end, body, obj, ground_normal, level_side,
         pass_dist_sq, orders, values, is_free, is_roaming, state, signals);
}
template <typename Data, Is<Person> T>
void listMembers(Data& data, T& person) {
    auto& [number, skin, state, new_state, walk_kind, walk_timer, stand_timer, state_time, anim_time, is_kept, off_world, health, height, body,
           depth, obj, gesture] = person;
    data(number, skin, state, new_state, walk_kind, walk_timer, stand_timer, state_time, anim_time, is_kept, off_world, health, height, body,
         depth, obj, gesture);
}
template <typename Data, Is<SpawnPlan> T>
void listMembers(Data& data, T& plan) {
    auto& [step, next] = plan;
    data(step, next);
}
template <typename Data, Is<PickupPlace> T>
void listMembers(Data& data, T& pickup) {
    auto& [kind, position] = pickup;
    data(kind, position);
}
template <typename Data, Is<RaceState> T>
void listMembers(Data& data, T& race) {
    auto& [phase, is_set_up, ends_phase, clock, time, is_over, over_time, last_finish_time, order, front, leader, mean_player, best_score,
           everybodys_power, pickups, obstacles, most_pickups, pickup_plan, police_plan, people_plan, vehicle_plan, vehicle_random, people_spawned, has_finish_people,
           traffic, vehicles_spawned, objects_spawned, police_car_share, can_put_back] = race;
    data(phase, is_set_up, ends_phase, clock, time, is_over, over_time, last_finish_time, order, front, leader, mean_player, best_score,
         everybodys_power, pickups, obstacles, most_pickups, pickup_plan, police_plan, people_plan, vehicle_plan, vehicle_random, people_spawned, has_finish_people,
         traffic, vehicles_spawned, objects_spawned, police_car_share, can_put_back);
}
template <typename Data, Is<PoliceRules> T>
void listMembers(Data& data, T& police) {
    auto& [most_riders, per_km, ahead, back_after, chase_seconds, most_cars, car_share, car_chase_seconds, car_speed] = police;
    data(most_riders, per_km, ahead, back_after, chase_seconds, most_cars, car_share, car_chase_seconds, car_speed);
}
template <typename Data, Is<RaceRules> T>
void listMembers(Data& data, T& rules) {
    auto& [mode, level, catches_up, steps_per_second, handling, has_n64_jumps, wheelie_steps, everybodys_power, has_own_randoms,
           computer_riders, vehicles_per_km, people_per_km, police, traffic_minds_riders, has_bananas, is_big_game,
           goes_on_without_players, has_planned_vehicles, sun_height, day_minutes, weather, weather_minutes, weather_seed] = rules;
    data(mode, level, catches_up, steps_per_second, handling, has_n64_jumps, wheelie_steps, everybodys_power, has_own_randoms,
         computer_riders.count, computer_riders.skill, computer_riders.aggression, vehicles_per_km, people_per_km, police, traffic_minds_riders, has_bananas, is_big_game,
         goes_on_without_players, has_planned_vehicles, sun_height, day_minutes, weather, weather_minutes, weather_seed);
}
template <typename Data, Is<PlacedObject> T>
void listMembers(Data& data, T& object) {
    auto& [kind, position, rotation] = object;
    data(kind, position, rotation);
}
template <typename Data, Is<Weather> T>
void listMembers(Data& data, T& weather) {
    auto& [rain, snow, fog, fog_clouds, clouds, darkness, wind, lightning, wet_road, heat] = weather;
    data(rain, snow, fog, fog_clouds, clouds, darkness, wind, lightning, wet_road, heat);
}
template <typename Data, Is<Sky> T>
void listMembers(Data& data, T& sky) {
    auto& [weather, sun_height, day_minutes, sun_rises, weather_minutes, weather_seed] = sky;
    data(weather, sun_height, day_minutes, sun_rises, weather_minutes, weather_seed);
}
template <typename Data, Is<RoadLights> T>
void listMembers(Data& data, T& lights) {
    auto& [vehicles, street_lamps, windows] = lights;
    data(vehicles, street_lamps, windows);
}
template <typename Data, Is<Signals::OfThing> T>
void listMembers(Data& data, T& signals) {
    auto& [thing, rules] = signals;
    data(thing, rules);
}
template <typename Data, Is<Signals> T>
void listMembers(Data& data, T& signals) {
    auto& [on, of_things] = signals;
    data(on, of_things);
}
template <typename Data, Is<Cue> T>
void listMembers(Data& data, T& cue) {
    auto& [number, kind, what, rider, vehicle, object, has_place, place, volume, pitch, range, size, heading, on_rear, on_front, lasts, start_step] = cue;
    data(number, kind, what, rider, vehicle, object, has_place, place, volume, pitch, range, size, heading, on_rear, on_front, lasts, start_step);
}
template <typename Data, Is<StoppedCue> T>
void listMembers(Data& data, T& stopped) {
    auto& [number, step] = stopped;
    data(number, step);
}
template <typename Data, Is<Cues> T>
void listMembers(Data& data, T& cues) {
    auto& [last_number, all, stopped, song] = cues;
    data(last_number, all, stopped, song);
}
template <typename Data, Is<MovingObject> T>
void listMembers(Data& data, T& object) {
    auto& [kind, number, scale, is_solid, is_loose, gravity, needs_ground, taken_thing, lights, pos, pos_next, turn, turn_next, vel, spin, still_seconds, animation, animation_step, animation_start, animation_speed, animation_stays,
           skin, rider, hidden_pieces, pieces_middle, pieces_size] = object;
    data(kind, number, scale, is_solid, is_loose, gravity, needs_ground, taken_thing, lights, pos, pos_next, turn, turn_next, vel, spin, still_seconds, animation, animation_step, animation_start, animation_speed,
         animation_stays, skin, rider, hidden_pieces, pieces_middle, pieces_size);
}
// The part RACE. Riders, vehicles, people, objects, signals, cues and shared values are parts of their own; the content is the same on every PC, and a
// request and the scripts' zones are only for the host.
template <typename Data, Is<World> T>
void listMembers(Data& data, T& world) {
    auto& [content, track, rules, bugs, is_running, step, phase_seconds, phase_steps, time_speed, riders, vehicles, people, race, placed_objects, objects, taken_things, sky, road_lights, signals, cues, shared_values,
           request, script_zones, random] = world;
    data(track, rules, bugs, is_running, step, phase_seconds, phase_steps, time_speed, race, sky, road_lights, random);
}

template <typename Data, Is<PathNode> T>
void listMembers(Data& data, T& node) {
    auto& [type, lanes, flags, left_width, right_width, left_shoulder, right_shoulder, pos] = node;
    data(type, lanes, flags, left_width, right_width, left_shoulder, right_shoulder, pos);
}
template <typename Data, Is<Bezier2> T>
void listMembers(Data& data, T& curve) {
    auto& [a, b, c] = curve;
    data(a, b, c);
}
template <typename Data, Is<PathSeg> T>
void listMembers(Data& data, T& seg) {
    auto& [curve, t_min, t_max, bend_t, radius, mid, normal, slope_cos, bank_sin] = seg;
    data(curve, t_min, t_max, bend_t, radius, mid, normal, slope_cos, bank_sin);
}

template <typename Data, Is<RoadLevel> T>
void listMembers(Data& data, T& level) {
    auto& [height, gap] = level;
    data(height, gap);
}

template <typename Data, Is<Obstacle> T>
void listMembers(Data& data, T& obstacle) {
    auto& [pos, radius, dist] = obstacle;
    data(pos, radius, dist);
}
template <typename Data, Is<DriveStyle> T>
void listMembers(Data& data, T& style) {
    auto& [steer_stiffness, max_error, grip_bonus, slide_bonus, corner_grip, brake_grip, front_slip_limit, rear_slip_limit, edge_margin,
           dodge_stiffness, gap_stiffness, ignored_traffic] = style;
    data(steer_stiffness, max_error, grip_bonus, slide_bonus, corner_grip, brake_grip, front_slip_limit, rear_slip_limit, edge_margin,
         dodge_stiffness, gap_stiffness, ignored_traffic);
}
template <typename Data, Is<FightStyle> T>
void listMembers(Data& data, T& style) {
    auto& [target_time, decide_delay_min, decide_delay_max, attack_delay_min, attack_delay_max, main_chance, main_range, main_side, near_chance,
           near_range, near_side, close_range, close_in, behind_chance, usual_chance, own_gang_chance, rival_gang_chance, second_gang_chance,
           second_rival_chance, solo_chance, solo_rival_chance, police_chance, no_gang_chance, player_chance, computer_chance, bumped_grudge,
           attacked_grudge, hit_grudge, knocked_out_grudge, ever_bumped_grudge, ever_attacked_grudge, ever_hit_grudge, knockouts_grudge,
           gang_attacked_grudge, gang_hit_grudge, gang_knocked_out_grudge, gang_ever_attacked_grudge, gang_ever_hit_grudge, gang_knockouts_grudge,
           react_delay, special_progress, special_chance, win_taunt_chance, taunt_delay, taunt_chance, taunt_gap] = style;
    data(target_time, decide_delay_min, decide_delay_max, attack_delay_min, attack_delay_max, main_chance, main_range, main_side, near_chance,
         near_range, near_side, close_range, close_in, behind_chance, usual_chance, own_gang_chance, rival_gang_chance, second_gang_chance,
         second_rival_chance, solo_chance, solo_rival_chance, police_chance, no_gang_chance, player_chance, computer_chance, bumped_grudge,
         attacked_grudge, hit_grudge, knocked_out_grudge, ever_bumped_grudge, ever_attacked_grudge, ever_hit_grudge, knockouts_grudge,
         gang_attacked_grudge, gang_hit_grudge, gang_knocked_out_grudge, gang_ever_attacked_grudge, gang_ever_hit_grudge, gang_knockouts_grudge,
         react_delay, special_progress, special_chance, win_taunt_chance, taunt_delay, taunt_chance, taunt_gap);
}
template <typename Data, Is<PaceStyle> T>
void listMembers(Data& data, T& style) {
    auto& [ahead_throttle, ahead_throttle_range, ahead_throttle_gap, ahead_speed, ahead_speed_range, ahead_speed_gap, rubber_band_scale,
           throttle, pack_length_min, pack_length_max, pack_places] = style;
    data(ahead_throttle, ahead_throttle_range, ahead_throttle_gap, ahead_speed, ahead_speed_range, ahead_speed_gap, rubber_band_scale,
         throttle, pack_length_min, pack_length_max, pack_places);
}
// Without the names and the level: checksumOf(Content) adds the level.
template <typename Data, Is<RiderProfile> T>
void listMembers(Data& data, T& profile) {
    auto& [names, level, gang, bike, skin, weapon, drive, fight, pace] = profile;
    data(gang, bike, skin, weapon, drive, fight, pace);
}

template <typename Data, Is<RiderModel> T>
void listMembers(Data& data, T& model) {
    auto& [sport, cruiser] = model;
    data(sport, cruiser);
}
template <typename Data, Is<RiderVoice> T>
void listMembers(Data& data, T& voice) {
    auto& [light, hard, knocked_out] = voice;
    data(light, hard, knocked_out);
}
template <typename Data, Is<AttachmentKind> T>
void listMembers(Data& data, T& kind) {
    auto& [model, on, place, position, turn, scale, for_everybody, skin, animation] = kind;
    data(model, on, place, position, turn, scale, for_everybody, skin, animation);
}
template <typename Data, Is<GestureKind> T>
void listMembers(Data& data, T& kind) {
    auto& [animation, on_cruiser, seconds, end] = kind;
    data(animation, on_cruiser, seconds, end);
}
template <typename Data, Is<GestureMember> T>
void listMembers(Data& data, T& member) {
    auto& [gesture, weight, min_speed, max_speed, on_sport, on_cruiser] = member;
    data(gesture, weight, min_speed, max_speed, on_sport, on_cruiser);
}
template <typename Data, Is<PlaceChange> T>
void listMembers(Data& data, T& change) {
    auto& [model, place, from, position, turn] = change;
    data(model, place, from, position, turn);
}
template <typename Data, Is<LightColor> T>
void listMembers(Data& data, T& color) {
    auto& [red, green, blue] = color;
    data(red, green, blue);
}
template <typename Data, Is<ObjectLight> T>
void listMembers(Data& data, T& lamp) {
    auto& [kind, position, glow, turn, color, halo, way, reach, angle, blink_seconds, intensity, bone] = lamp;
    data(kind, position, glow, turn, color, halo, way, reach, angle, blink_seconds, intensity, bone);
}

// --- Writing and reading ---

class PartWriter {
public:
    template <typename... Members>
    void operator()(const Members&... members) {
        (write(members), ...);
    }
    const Bytes& bytes() const { return m_out.bytes(); }

private:
    template <typename T>
    void write(const T& value) {
        if constexpr (std::is_same_v<T, float>) {
            m_out.writeF32(value);
        } else if constexpr (std::is_same_v<T, bool> || std::is_enum_v<T> || std::is_same_v<T, std::uint8_t> || std::is_same_v<T, std::int8_t>) {
            static_assert(sizeof(T) == 1);
            m_out.writeU8(static_cast<std::uint8_t>(value));
        } else if constexpr (std::is_same_v<T, std::uint16_t>) {
            m_out.writeU16(value);
        } else if constexpr (std::is_integral_v<T>) {
            static_assert(sizeof(T) == 4);
            m_out.writeU32(static_cast<std::uint32_t>(value));
        } else {
            listMembers(*this, value);
        }
    }
    template <typename T, std::size_t COUNT>
    void write(const std::array<T, COUNT>& values) {
        writeEach(values);
    }
    template <typename T, typename Enum, std::size_t COUNT>
    void write(const EnumArray<T, Enum, COUNT>& values) {
        writeEach(values);
    }
    template <typename T>
    void write(const std::vector<T>& values) {
        m_out.writeU32(static_cast<std::uint32_t>(values.size()));
        writeEach(values);
    }
    void write(const std::string& text) { m_out.writeText(text); }
    void write(const TextId& id) { m_out.writeText(id.text()); }
    void write(const RideButtons& buttons) { m_out.writeU16(buttons.bits()); }
    void write(const ModButtons& buttons) {
        m_out.writeVar(static_cast<std::uint32_t>(buttons.bytes().size()));
        m_out.writeBytes(buttons.bytes());
    }
    void write(const OriginalBugs& bugs) { m_out.writeU64(bugs.bits()); }
    template <typename List>
    void writeEach(const List& values) {
        for (const auto& value : values) {
            write(value);
        }
    }

    ByteWriter m_out;
};

class PartReader {
public:
    explicit PartReader(const Bytes& part) : m_in(part) {}

    template <typename... Members>
    void operator()(Members&... members) {
        (read(members), ...);
    }
    bool isFinished() const { return m_makes_sense && m_in.isFinished(); }

private:
    template <typename T>
    void read(T& value) {
        if constexpr (std::is_same_v<T, float>) {
            value = m_in.readF32();
        } else if constexpr (std::is_same_v<T, bool>) {
            value = readBelow(2) != 0;
        } else if constexpr (std::is_enum_v<T>) {
            static_assert(COUNT_OF<T> > 0, "COUNT_OF needs a line for this enum");
            value = static_cast<T>(readBelow(COUNT_OF<T>));
        } else if constexpr (std::is_same_v<T, std::uint8_t>) {
            value = m_in.readU8();
        } else if constexpr (std::is_same_v<T, std::int8_t>) {
            value = static_cast<std::int8_t>(m_in.readU8());
        } else if constexpr (std::is_same_v<T, std::uint16_t>) {
            value = m_in.readU16();
        } else if constexpr (std::is_integral_v<T>) {
            static_assert(sizeof(T) == 4);
            value = static_cast<T>(m_in.readU32());
        } else {
            listMembers(*this, value);
        }
    }
    template <typename T, std::size_t COUNT>
    void read(std::array<T, COUNT>& values) {
        readEach(values);
    }
    template <typename T, typename Enum, std::size_t COUNT>
    void read(EnumArray<T, Enum, COUNT>& values) {
        readEach(values);
    }
    template <typename T>
    void read(std::vector<T>& values) {
        const std::uint32_t count = m_in.readU32();
        values.clear();
        if (count > m_in.left()) {  // each takes a byte at least
            m_makes_sense = false;
            return;
        }
        values.resize(count);
        readEach(values);
    }
    void read(std::string& text) { text = m_in.readText(MAX_RIDER_NAME); }
    void read(TextId& id) {
        const std::string text = m_in.readText(2 * MAX_NAME_LENGTH + 1);
        const std::optional<TextId> parsed = TextId::parse(text);
        m_makes_sense = m_makes_sense && (parsed || text.empty());
        id = parsed.value_or(TextId());
    }
    void read(RideButtons& buttons) { buttons = RideButtons::fromBits(m_in.readU16()); }
    void read(ModButtons& buttons) { buttons = ModButtons::fromBytes(m_in.readBytes(m_in.readVar())); }
    void read(OriginalBugs& bugs) { bugs = OriginalBugs::fromBits(m_in.readU64(), BugScope::IN_RACE); }
    template <typename List>
    void readEach(List& values) {
        for (auto& value : values) {
            read(value);
        }
    }
    std::uint8_t readBelow(int count) {
        const std::uint8_t value = m_in.readU8();
        if (value >= count) {
            m_makes_sense = false;
            return 0;
        }
        return value;
    }

    ByteReader m_in;
    bool m_makes_sense = true;
};

template <typename T>
Bytes bytesOf(const T& thing) {
    PartWriter writer;
    writer(thing);
    return writer.bytes();
}

// A rider, a vehicle or a person with their ID.
template <typename T>
Bytes entryPart(Id<T> id, const T& entry) {
    PartWriter writer;
    writer(id.generation, entry);
    return writer.bytes();
}
template <typename T>
Bytes entryPart(const SlotList<T>& list, std::uint32_t slot) {
    const Id<T> id = list.idAt(slot);
    return id ? entryPart(id, *list.find(id)) : Bytes{};
}

Bytes valuePart(const SharedValue& value) {
    ByteWriter writer;
    writer.writeU8(static_cast<std::uint8_t>(value.index()));
    if (const bool* const flag = std::get_if<bool>(&value)) {
        writer.writeU8(*flag);
    } else if (const double* const number = std::get_if<double>(&value)) {
        writer.writeF64(*number);
    } else {
        const std::string& text = std::get<std::string>(value);
        writer.writeBytes({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    }
    return writer.bytes();
}

std::optional<SharedValue> readValue(const Bytes& part) {
    ByteReader reader(part);
    SharedValue value;
    switch (reader.readU8()) {
        case 0: value = reader.readU8() != 0; break;
        case 1: value = reader.readF64(); break;
        case 2: {
            const auto text = reader.readRest();
            if (text.size() > MAX_SHARED_TEXT) {
                return std::nullopt;
            }
            value = std::string(text.begin(), text.end());
            break;
        }
        default: return std::nullopt;
    }
    return reader.isFinished() ? std::optional(value) : std::nullopt;
}

bool setRider(World& world, std::uint32_t slot, const Bytes& part) {
    if (slot >= MAX_RIDER_SLOT) {
        return false;
    }
    if (part.empty()) {
        world.riders.remove(world.riders.idAt(slot));
        return true;
    }
    std::uint32_t generation = 0;
    Rider rider;
    PartReader reader(part);
    reader(generation, rider);
    const RiderId id = {slot, generation};
    if (!reader.isFinished() || !id || !(rider.machine.racer == id) || !(rider.body.racer == id)) {
        return false;
    }
    world.riders.put(id, std::move(rider));
    return true;
}

// A vehicle or a person.
template <typename T>
bool setEntry(SlotList<T>& list, std::uint32_t slot, const Bytes& part) {
    if (slot >= MAX_ON_ROAD) {
        return false;
    }
    if (part.empty()) {
        list.remove(list.idAt(slot));
        return true;
    }
    std::uint32_t generation = 0;
    T entry;
    PartReader reader(part);
    reader(generation, entry);
    if (!reader.isFinished() || generation == 0) {
        return false;
    }
    list.put({slot, generation}, entry);
    return true;
}

// --- Checking ---

bool isFound(const GroundTriangle& triangle, const WorldMap& map) {
    if (!triangle) {
        return true;
    }
    const auto cell = static_cast<std::size_t>(triangle.cell);
    return triangle.cell >= 0 && cell < map.cells.size() &&
           std::ranges::all_of(triangle.corners, [&](std::uint32_t corner) { return corner < map.cells[cell].ground_corners.size(); });
}

bool isWithin(int value, int least, int most) { return value >= least && value <= most; }

// Kinds that this PC knows, and each only once.
bool areWhole(std::span<const TextId> attachments, const Content& content) {
    return attachments.size() <= MAX_ATTACHMENTS && std::ranges::all_of(attachments, [&](const TextId& kind) {
        return content.attachments.kinds.find(kind) != nullptr && std::ranges::count(attachments, kind) == 1;
    });
}

bool isWhole(const PoliceState& police) {
    return police.patrol_speed >= 0 && police.patrol_speed <= FASTEST_ORDER && std::abs(police.call_dist) <= FARTHEST_ORDER;
}

bool isWhole(const RiderValues& values) {
    return std::ranges::all_of(RIDER_VALUES, [&](const RiderValueRange& range) { return values.*range.member >= range.least && values.*range.member <= range.most; });
}

bool isWhole(const JoinPlace& place) {
    const auto is_near = [](float number) { return std::abs(number) <= FARTHEST_ORDER; };
    return is_near(place.pos.x) && is_near(place.pos.y) && is_near(place.pos.z) && std::isfinite(place.heading) && place.speed >= 0 && place.speed <= FASTEST_ORDER;
}

bool isWhole(const LightRules& rules) { return (rules.has_rule & ~ALL_LIGHTS) == 0 && (rules.on & ~rules.has_rule) == 0; }

bool isWhole(const Gesture& gesture, const Content& content) { return gesture.kind.empty() || content.gestures.kinds.find(gesture.kind) != nullptr; }

bool isWhole(const Rider& rider, const World& world, const TrackPath& path, const WorldMap& map) {
    constexpr int MOST_LAPS = 100000;
    constexpr int MOST_SKINS = 67;
    const Bike& bike = rider.machine;
    const auto has_ground = [&](const GroundPoint& point) { return isFound(point.now.triangle, map) && isFound(point.before.triangle, map); };
    const auto is_node = [&](int node) { return isWithin(node, 0, std::max(path.lastCurve(), 0)) && node % 2 == 0; };
    const auto has_spheres = [](const Body& body) { return isWithin(body.params.sphere_count, 0, BodyParams::MAX_SPHERES); };
    return world.content.bikes.find(rider.bike) != nullptr && areWhole(rider.attachments, world.content) && isWhole(rider.lights) &&
           (rider.model.empty() || world.content.rider_models.find(rider.model) != nullptr) &&
           (rider.voice.empty() || world.content.rider_voices.find(rider.voice) != nullptr) &&
           isWhole(rider.gesture, world.content) && std::ranges::all_of(bike.obj, has_ground) &&
           std::ranges::all_of(rider.body.obj, has_ground) && has_spheres(bike.body) && has_spheres(rider.body.body) && has_spheres(rider.body.attack.body) &&
           isWithin(bike.params.min_gear, 0, BikeParams::GEAR_COUNT - 1) && isWithin(bike.params.max_gear, 0, BikeParams::GEAR_COUNT - 1) &&
           isWithin(bike.gear, 0, BikeParams::GEAR_COUNT - 1) && isWithin(bike.hop_step, 0, 3) && isWithin(bike.slide_anim, 0, 1) &&
           is_node(rider.info.node) && is_node(rider.path.node) && isWithin(rider.path.seg, 0, std::max(path.segCount() - 1, 0)) &&
           isWithin(rider.info.lap, -1, MOST_LAPS) && isWithin(rider.finish_pose, -1, 5) && isWithin(rider.figure.skin, 0, MOST_SKINS) &&
           isWithin(rider.order, 0, std::max(static_cast<int>(world.race.order.size()) - 1, 0)) &&
           rider.cpu.next_obstacle <= world.race.obstacles.size() && rider.cpu.number >= 0 && isWhole(rider.orders) && isWhole(rider.police) && isWhole(bike.values) && isWhole(rider.join_place) && isWhole(rider.seat) && isWhole(rider.seat.way_out) &&
           (rider.orders.task_state.aim_node == -1 || is_node(rider.orders.task_state.aim_node));
}

bool isWhole(const Vehicle& vehicle, const World& world, const TrackPath& path, const WorldMap& map) {
    constexpr float LARGEST = MOST_VEHICLE_SIZE;  // a car as high as a mountain would be thrown out of the world
    const auto is_size = [](float metres) { return metres >= 0 && metres <= LARGEST; };
    const auto has_ground = [&](const GroundPoint& point) { return isFound(point.now.triangle, map) && isFound(point.before.triangle, map); };
    return is_size(vehicle.wheelbase) && is_size(vehicle.height) && is_size(vehicle.width) && is_size(vehicle.length) && isWithin(vehicle.object_kind, 0, static_cast<int>(map.object_kinds.size()) - 1) && vehicle.kind >= VehicleKind::CAR &&
           isWithin(vehicle.added, -1, static_cast<int>(world.content.added_vehicles.size()) - 1) && vehicle.mass >= 0 && vehicle.mass <= MOST_VEHICLE_MASS &&
           isWithin(vehicle.node, 0, std::max(path.lastCurve(), 0)) && vehicle.node % 2 == 0 && vehicle.number >= 0 && vehicle.wheelbase > 0.1f &&
           vehicle.body.params.sphere_count == 0 && std::ranges::all_of(vehicle.obj, has_ground) && isWhole(vehicle.lights) && isWhole(vehicle.orders) && isWhole(vehicle.values) && isWhole(vehicle.state) &&
           isWhole(vehicle.state.way, world) && (!vehicle.is_free || isWholeBody(vehicle));
}

bool isWhole(const Person& person, const World& world, const WorldMap& map) {
    const auto has_ground = [&](const GroundPoint& point) { return isFound(point.now.triangle, map) && isFound(point.before.triangle, map); };
    return person.number >= 0 && isWhole(person.gesture, world.content) && isPersonSkin(person.skin) &&
           person.state >= PersonState::STANDING && person.new_state >= PersonState::STANDING &&
           isWithin(person.body.params.sphere_count, 0, BodyParams::MAX_SPHERES) && std::ranges::all_of(person.obj, has_ground);
}

// The car's speed also counts how long the way is that the vehicles look ahead.
bool isWhole(const PoliceRules& police) {
    return std::ranges::all_of(POLICE_COUNTS, [&](const auto& rule) { return isWithin(police.*rule.member, 0, rule.most); }) &&
           std::ranges::all_of(POLICE_NUMBERS, [&](const auto& rule) { return police.*rule.member >= 0 && police.*rule.member <= rule.most; });
}

// Each thing once and in the order of their numbers, which whoever looks for one counts on.
bool isWhole(const Signals& signals) {
    const auto has_rules = [](const Signals::OfThing& each) { return isWhole(each.rules) && !(each.rules == LightRules()); };
    return (signals.on & ~ALL_SIGNALS) == 0 && std::ranges::all_of(signals.of_things, has_rules) &&
           std::ranges::adjacent_find(signals.of_things, std::ranges::greater_equal(), &Signals::OfThing::thing) == signals.of_things.end();
}

// In the order of their numbers, as findCue() needs them.
bool isWhole(const Cues& cues) {
    const auto is_fine = [&](const Cue& cue) {
        const auto numbers = {cue.place.x, cue.place.y, cue.place.z, cue.volume, cue.pitch, cue.range, cue.size, cue.heading};
        return cue.number != 0 && cue.number <= cues.last_number && std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); });
    };
    const auto is_later = [](const Cue& a, const Cue& b) { return a.number >= b.number; };
    return cues.all.size() <= MOST_CUES && cues.stopped.size() <= MOST_CUES && std::ranges::all_of(cues.all, is_fine) && std::ranges::adjacent_find(cues.all, is_later) == cues.all.end();
}

// Each vehicle is in the order once, at the place that it knows.
bool isTrafficWhole(const World& world, const TrackPath& path, const WorldMap& map) {
    const std::vector<VehicleId>& order = world.race.traffic;
    if (order.size() != world.vehicles.size()) {
        return false;
    }
    for (std::size_t i = 0; i < order.size(); i++) {
        const Vehicle* const vehicle = world.vehicles.find(order[i]);
        if (vehicle == nullptr || vehicle->order != static_cast<int>(i) || !isWhole(*vehicle, world, path, map)) {
            return false;
        }
    }
    return true;
}

}  // namespace

// --- Parts ---

WorldParts partsOf(const World& world) {
    WorldParts parts;
    parts[{PartKind::RACE}] = bytesOf(world);
    parts[{PartKind::OBJECTS}] = bytesOf(world.placed_objects);
    parts[{PartKind::SIGNALS}] = bytesOf(world.signals);
    parts[{PartKind::CUES}] = bytesOf(world.cues);
    parts[{PartKind::TAKEN_THINGS}] = bytesOf(world.taken_things);
    for (const auto [id, rider] : world.riders) {
        parts[{PartKind::RIDER, id.index}] = entryPart(id, rider);
    }
    for (const auto [id, vehicle] : world.vehicles) {
        parts[{PartKind::VEHICLE, id.index}] = entryPart(id, vehicle);
    }
    for (const auto [id, person] : world.people) {
        parts[{PartKind::PERSON, id.index}] = entryPart(id, person);
    }
    for (const auto [id, object] : world.objects) {
        parts[{PartKind::OBJECT, id.index}] = entryPart(id, object);
    }
    for (const auto& [name, value] : world.shared_values) {
        parts[{PartKind::VALUE, 0, name}] = valuePart(value);
    }
    return parts;
}

Bytes partOf(const World& world, const PartKey& key) {
    switch (key.kind) {
        case PartKind::RACE: return bytesOf(world);
        case PartKind::OBJECTS: return bytesOf(world.placed_objects);
        case PartKind::SIGNALS: return bytesOf(world.signals);
        case PartKind::CUES: return bytesOf(world.cues);
        case PartKind::TAKEN_THINGS: return bytesOf(world.taken_things);
        case PartKind::RIDER: return entryPart(world.riders, key.slot);
        case PartKind::VEHICLE: return entryPart(world.vehicles, key.slot);
        case PartKind::PERSON: return entryPart(world.people, key.slot);
        case PartKind::OBJECT: return entryPart(world.objects, key.slot);
        case PartKind::VALUE: {
            const auto value = world.shared_values.find(key.name);
            return value != world.shared_values.end() ? valuePart(value->second) : Bytes{};
        }
    }
    return {};
}

bool setPart(World& world, const PartKey& key, const Bytes& part) {
    switch (key.kind) {
        case PartKind::RACE: {
            PartReader reader(part);
            reader(world);
            return reader.isFinished();
        }
        case PartKind::OBJECTS: {
            PartReader reader(part);
            reader(world.placed_objects);
            return reader.isFinished();
        }
        case PartKind::SIGNALS: {
            PartReader reader(part);
            reader(world.signals);
            return reader.isFinished();
        }
        case PartKind::CUES: {
            PartReader reader(part);
            reader(world.cues);
            return reader.isFinished();
        }
        case PartKind::TAKEN_THINGS: {
            PartReader reader(part);
            reader(world.taken_things);
            return reader.isFinished();
        }
        case PartKind::RIDER: return setRider(world, key.slot, part);
        case PartKind::VEHICLE: return setEntry(world.vehicles, key.slot, part);
        case PartKind::PERSON: return setEntry(world.people, key.slot, part);
        case PartKind::OBJECT: return setEntry(world.objects, key.slot, part);
        case PartKind::VALUE: {
            if (part.empty()) {
                world.shared_values.erase(key.name);
                return true;
            }
            const std::optional<SharedValue> value = readValue(part);
            if (value) {
                world.shared_values.insert_or_assign(key.name, *value);
            }
            return value.has_value();
        }
    }
    return false;
}

bool isWhole(const World& world, const WorldMap& map) {
    constexpr int SLOWEST_RATE = 17, FASTEST_RATE = 60;
    if (!isWithin(world.rules.steps_per_second, SLOWEST_RATE, FASTEST_RATE) || !isWithin(world.rules.wheelie_steps, 0, FASTEST_RATE)) {
        return false;
    }
    for (const float per_km : {world.rules.vehicles_per_km, world.rules.people_per_km, world.rules.police.per_km}) {
        if (!(per_km >= 0 && per_km <= MAX_PER_KM)) {
            return false;
        }
    }
    if (!(world.time_speed >= SLOWEST_TIME && world.time_speed <= FASTEST_TIME)) {
        return false;
    }
    const auto isDay = [](float minutes) { return minutes >= 0 && minutes <= LONGEST_DAY; };
    if (!(std::abs(world.rules.sun_height) <= 90) || !isDay(world.rules.day_minutes) || !isDay(world.sky.day_minutes) || !isDay(world.rules.weather_minutes) ||
        !isDay(world.sky.weather_minutes)) {
        return false;
    }
    if (const float aggression = world.rules.computer_riders.aggression; !(aggression >= 0 && aggression <= FIERCEST)) {
        return false;
    }
    if (!isWhole(world.rules.police)) {
        return false;
    }
    if (!isWhole(world.cues) || !isWhole(world.signals) || !isWhole(world.rules.weather) || !isWhole(world.sky.weather)) {
        return false;
    }
    if (!world.is_running) {
        return true;
    }
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path) {
        return false;
    }
    const RaceState& race = world.race;
    const int last = std::max(static_cast<int>(race.order.size()) - 1, 0);
    for (const auto [id, rider] : world.riders) {
        if (!isWhole(rider, world, *track->path, map)) {
            return false;
        }
    }
    // From these come the IDs of the next ones, and a generation of 0 would be nobody.
    constexpr int MOST_SPAWNED = 1 << 30;
    if (!isWithin(race.vehicles_spawned, 0, MOST_SPAWNED) || !isWithin(race.people_spawned, 0, MOST_SPAWNED) || !isWithin(race.objects_spawned, 0, MOST_SPAWNED)) {
        return false;
    }
    // Going backwards, a plan would never be done (RR_eventRepeat).
    for (const SpawnPlan& plan : {race.pickup_plan, race.people_plan, race.vehicle_plan, race.police_plan}) {
        if (!(plan.step >= 0)) {
            return false;
        }
    }
    for (const auto [id, person] : world.people) {
        if (!isWhole(person, world, map)) {
            return false;
        }
    }
    for (const auto [id, object] : world.objects) {
        if (!isWhole(object, map) || !isWhole(object.lights)) {
            return false;
        }
    }
    // Each once and in order, which whoever looks for one counts on.
    const std::vector<std::uint32_t>& taken = world.taken_things;
    if (std::ranges::adjacent_find(taken, std::ranges::greater_equal()) != taken.end() || (!taken.empty() && (!world.content.things || taken.back() >= world.content.things->standing.size()))) {
        return false;
    }
    // A rider may be gone from the World before he is out of the order, or be there before he is in it: the next step sees
    // to that.
    return isTrafficWhole(world, *track->path, map) && isWithin(race.front, 0, last) && isWithin(race.leader, 0, last) &&
           std::ranges::all_of(race.pickups, [](const PickupPlace& pickup) { return pickup.kind >= PickupKind::DOUBLE_DAMAGE; }) &&
           std::ranges::all_of(race.obstacles, [&](const Obstacle& obstacle) { return obstacle.dist >= 0 && obstacle.dist <= track->path->path_length * 2 && std::isfinite(obstacle.radius); }) &&
           std::ranges::all_of(world.placed_objects, [&](const PlacedObject& object) { return isWithin(object.kind, 0, static_cast<int>(map.object_kinds.size()) - 1); });
}

// --- Checksums and changes ---

namespace {

// FNV-1a, but of four bytes at once.
class Checksum {
public:
    void add(std::uint32_t number) { m_sum = (m_sum ^ number) * 1099511628211u; }
    void add(std::span<const std::uint8_t> bytes) {
        add(static_cast<std::uint32_t>(bytes.size()));
        ByteReader reader(bytes);
        while (reader.left() >= 4) {
            add(reader.readU32());
        }
        while (reader.left() > 0) {
            add(reader.readU8());
        }
    }
    std::uint32_t sum() const { return static_cast<std::uint32_t>(m_sum ^ m_sum >> 32); }

private:
    std::uint64_t m_sum = 14695981039346656037u;
};

std::span<const std::uint8_t> asBytes(const std::string& text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

}  // namespace

std::uint32_t checksumOf(const WorldParts& parts) {
    Checksum checksum;
    for (const auto& [key, part] : parts) {
        if (key.kind != PartKind::VALUE) {
            checksum.add(static_cast<std::uint32_t>(key.kind));
            checksum.add(key.slot);
            checksum.add(part);
        }
    }
    return checksum.sum();
}

std::uint32_t checksumOf(const Content& content) {
    Checksum checksum;
    if (content.added_world != 0) {  // without one it is as it always was, so older replays go on working
        checksum.add(content.added_world);
    }
    for (const auto& [name, value] : content.mod_options) {
        checksum.add(asBytes(name.text()));
        checksum.add(valuePart(value));
    }
    for (const TextId& name : content.mod_inputs) {
        checksum.add(asBytes(name.text()));
    }
    checksum.add(bytesOf(content.ride_tuning));
    checksum.add(bytesOf(content.vehicles));
    for (const auto& [id, vehicle] : content.added_vehicles) {
        checksum.add(asBytes(id.text()));
        checksum.add(bytesOf(vehicle));
    }
    for (const auto& [id, bike] : content.bikes) {
        checksum.add(asBytes(id.text()));
        checksum.add(bytesOf(bike.tuning));
    }
    for (const auto& [id, track] : content.tracks) {
        checksum.add(asBytes(id.text()));
        if (track.path) {
            checksum.add(bytesOf(track.path->nodes));
            checksum.add(bytesOf(track.path->segs));
            checksum.add(bytesOf(track.path->road_levels));
            checksum.add(bytesOf(track.path->is_bridge));
            checksum.add(bytesOf(track.path->found_obstacles));
        }
    }
    const auto add_all = [&](const auto& list) {
        for (const auto& [id, value] : list) {
            checksum.add(asBytes(id.text()));
            checksum.add(bytesOf(value));
        }
    };
    add_all(content.riders.profiles);
    for (const auto& [id, profile] : content.riders.profiles) {
        checksum.add(profile.level ? static_cast<std::uint32_t>(*profile.level) + 1 : 0);
    }
    add_all(content.riders.drive_styles);
    add_all(content.riders.fight_styles);
    add_all(content.riders.pace_styles);
    add_all(content.attachments.kinds);
    checksum.add(bytesOf(content.attachments.places));
    add_all(content.gestures.kinds);
    add_all(content.rider_models);
    add_all(content.rider_voices);
    for (const auto& [group, members] : content.gestures.groups) {
        checksum.add(asBytes(group.text()));
        checksum.add(bytesOf(members));
    }
    for (const auto& [bike, lamps] : content.object_lights) {
        checksum.add(asBytes(bike.text()));
        checksum.add(bytesOf(lamps));
    }
    for (const TextId& id : content.ignore_light) {
        checksum.add(asBytes(id.text()));
    }
    return checksum.sum();
}

// The new length, then by turns how many bytes stay the same and how many don't, and those: combined with the old ones by
// "exclusive or". What is beyond the old part counts as 0 before.
Bytes packChange(const Bytes& before, const Bytes& after) {
    constexpr std::size_t WORTH_A_BREAK = 3;  // same bytes in a row; fewer are cheaper sent along
    const auto old = [&](std::size_t i) { return i < before.size() ? before[i] : std::uint8_t{0}; };
    ByteWriter change;
    change.writeVar(static_cast<std::uint32_t>(after.size()));
    for (std::size_t at = 0; at < after.size();) {
        const std::size_t same_from = at;
        while (at < after.size() && after[at] == old(at)) {
            at++;
        }
        const std::size_t other_from = at;
        std::size_t end = at;  // behind the last one that differs
        while (at < after.size() && at - end < WORTH_A_BREAK) {
            at++;
            if (after[at - 1] != old(at - 1)) {
                end = at;
            }
        }
        at = end;
        change.writeVar(static_cast<std::uint32_t>(other_from - same_from));
        change.writeVar(static_cast<std::uint32_t>(end - other_from));
        for (std::size_t i = other_from; i < end; i++) {
            change.writeU8(after[i] ^ old(i));
        }
    }
    return change.bytes();
}

std::optional<Bytes> applyChange(const Bytes& before, std::span<const std::uint8_t> change) {
    ByteReader reader(change);
    const std::size_t size = reader.readVar();
    if (!reader.isOk() || size > MAX_PART) {
        return std::nullopt;
    }
    Bytes after = before;
    after.resize(size);
    for (std::size_t at = 0; at < size;) {
        const std::size_t same = reader.readVar();
        const std::size_t others = reader.readVar();
        if (!reader.isOk() || same > size - at || others > size - at - same || same + others == 0) {
            return std::nullopt;
        }
        at += same;
        for (const std::uint8_t bits : reader.readBytes(others)) {
            after[at++] ^= bits;
        }
        if (!reader.isOk()) {
            return std::nullopt;
        }
    }
    return reader.isFinished() ? std::optional(std::move(after)) : std::nullopt;
}
