// Every function that scripts have, used right and wrong; broken mods; the console; the example mod;
// and what a step costs.
#include "game/people/spawn.hpp"
#include "script_helper.hpp"
#include "../attachments_mod.hpp"
#include "../moving_glb.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <set>
#include <thread>

#include "game/core/angles.hpp"
#include "game/cues.hpp"
#include "game/traffic/spawn.hpp"
#include "game/things/seats.hpp"
#include "mods/mod_lang.hpp"
#include "mods/mod_saves.hpp"

namespace {

SharedValue sharedValue(const TestRace& race, const char* name) {
    const auto found = race.world.shared_values.find(*TextId::parse(name));
    return found != race.world.shared_values.end() ? found->second : SharedValue("(nothing)");
}

void testRace() {
    std::puts("race:");
    expectInRace("local r = race.addRider({ name = 'Bo', bike = 'base:starter', control = RiderControl.PLAYER })"
                 "assert(r.name() == 'Bo' and r.bike() == 'base:starter' and #race.riders() == 3 and race.riders()[3] == r)", "");
    expectInRace("assert(race.addRider({ name = 'Bo' }).bike() == 'base:starter')", "");
    expectInRace("for i = 1, 500 do race.addRider({ name = 'Rider ' .. i }) end assert(#race.riders() == 502)", "");
    expectInRace("assert(race.track() == 'base:track_1' and race.isRunning() == true and race.step() == 0 and race.stepsPerSecond() == 25)", "");
    expectInRace("race.addRider()", "race.addRider takes 1 value, got 0");
    expectInRace("race.addRider('Bo')", "race.addRider needs its options as { name = value }, got 'Bo'");
    expectInRace("race.addRider({})", "race.addRider: name needs a text, got nil");
    expectInRace("race.addRider({ nmae = 'Bo' })", "race.addRider has no option 'nmae'");
    expectInRace("race.addRider({ 'Bo' })", "race.addRider has no option 'number 1'");
    expectInRace("race.addRider({ name = 'Bo', bike = 'base:startre' })", "there is no bike 'base:startre'");
    expectInRace("race.addRider({ name = 'Bo', bike = 'starter' })", "a bike's ID such as 'my_mod:name', got 'starter'");
    expectInRace("race.addRider({ name = 'Bo', control = Gang.COPS })", "race.addRider: control needs a RiderControl, got 'Gang.COPS'");
    expectInRace("race.addRider({ name = 'a\\nb' })", "one line");
    expectInRace("race.addRider({ name = ('x'):rep(65) })", "1 to 64 bytes");
    expectInRace("race.addRidder({ name = 'Bo' })", "race has no 'addRidder'");
    expectInRace("race.change('base:track_9')", "there is no track 'base:track_9'");
    expectInRace("race.change(7)", "race.change needs a track's ID, got number 7");
    expectInRace("race.exit(1)", "race.exit takes 0 values, got 1");
    expectInRace("race:exit()", "");  // the colon works too

    TestRace race("events.onStep(function() race.change('base:track_7') end)");
    race.scripts->onStep(race.world);
    expect(race.world.request && race.world.request->change_to == TextId::parse("base:track_7") && race.world.track.text() == "base:track_1",
           "race.change waits for the end of the step");
    expect(applyRaceRequest(race.world) && race.world.track.text() == "base:track_7", "then the race changes");
    TestRace leaving("events.onStep(function() race.exit() end)");
    leaving.scripts->onStep(leaving.world);
    expect(applyRaceRequest(leaving.world) && !leaving.world.is_running, "race.exit");
}

void testRider() {
    std::puts("riders:");
    TestRace race("events.onHit(function(attacker, victim)\n"
                  "  assert(attacker.name() == 'Axle' and victim.name() == 'Crank')\n"
                  "  victim.addDamage(20) victim:addDamage(20) attacker.addScore(50) attacker.addScore(-20)\n"
                  "  assert(victim.health() == 60 and victim:health() == 60 and attacker.score() == 30 and attacker.place() == nil)\n"
                  "  assert(victim.isInRace() and attacker ~= victim and tostring(victim) == 'rider Crank')\n"
                  "end)\n"
                  "events.onFinish(function(rider) shared.place = rider.place() end)");
    race.scripts->onHit(race.world, race.axle, race.crank);
    expect(race.health(race.crank) == 60 && race.world.riders.find(race.axle)->score == 30 && g_log.empty(), "addDamage, health, addScore, score");
    race.world.riders.find(race.axle)->place = 2;
    race.scripts->onFinish(race.world, race.axle);
    expect(sharedValue(race, "test_mod:place") == SharedValue(2.0), "place, and onFinish");

    const std::string rider = "local r = race.riders()[1] ";
    expectInRace(rider + "assert(r.weapon() == Weapon.HANDS and next(r.weapons()) == nil) assert(r.giveWeapon(Weapon.CHAIN) and r.giveWeapon(Weapon.CHAIN))"
                         "assert(r.weapon() == Weapon.CHAIN and r.weapons()[Weapon.CHAIN] == 2 and r.takeWeapon(Weapon.CHAIN) and r.takeWeapon(Weapon.CHAIN))"
                         "assert(r.weapon() == Weapon.HANDS and not r.takeWeapon(Weapon.CHAIN) and not r.selectWeapon(Weapon.CHAIN) and r.selectWeapon(Weapon.HANDS))", "");
    expectInRace(rider + "for i = 1, 4 do assert(r.giveWeapon(Weapon.BANANA)) end assert(not r.giveWeapon(Weapon.BANANA))", "");
    expectInRace(rider + "r.giveWeapon(Weapon.HANDS)", "rider.giveWeapon needs something to carry, not Weapon.HANDS");
    expectInRace(rider + "r.takeWeapon('chain')", "rider.takeWeapon needs a Weapon, got 'chain'");
    expectInRace(rider + "r.givePowerUp(PowerUp.QUAD_DAMAGE, 5) local kind, left = r.powerUp() assert(kind == PowerUp.QUAD_DAMAGE and left == 5)"
                         "r.givePowerUp(PowerUp.NONE, 5) kind, left = r.powerUp() assert(kind == PowerUp.NONE and left == 0)", "");
    expectInRace(rider + "r.setBodyHealth(1e9) assert(r.bodyHealth() == r.maxBodyHealth()) assert(not r.isAttacking() and not r.isStunned() and not r.isBlinded() and not r.isIt())"
                         "local x, y, z = r.position() assert(x and y and z and r.gang() == Gang.UNKNOWN)", "");
    expectInRace("race.addPickup(Pickup.REPAIR, 1, 2, 3) local p = race.pickups()[1] assert(p.kind == Pickup.REPAIR and p.x == 1 and p.y == 2 and p.z == 3)"
                 "race.clearPickups() assert(#race.pickups() == 0) race.setEverybodysPower(PowerUp.DOUBLE_DAMAGE) assert(race.everybodysPower() == PowerUp.DOUBLE_DAMAGE)", "");
    expectInRace("race.addPickup(Pickup.REPAIR, 1, 2)", "race.addPickup takes 4 values, got 3");
    expectInRace("race.addPickup(Weapon.CHAIN, 1, 2, 3)", "race.addPickup needs a Pickup, got 'Weapon.CHAIN'");
    TestRace fight("events.onBlow(function(blow)\n"
                   "  assert(blow.kind == RideEvent.BLOW and blow.rider.name() == 'Crank' and blow.other.name() == 'Axle' and blow.weapon == Weapon.CHAIN)\n"
                   "  shared.blow = blow.move .. ' ' .. blow.strength .. ' ' .. blow.x .. tostring(blow.knocks_out)\n"
                   "end)\n"
                   "events.onPickup(function(event) shared.found = event.rider.name() .. ' ' .. event.pickup end)");
    fight.scripts->onBlow(fight.world, {.kind = RideEventKind::BLOW, .rider = fight.crank, .other = fight.axle, .place = {7, 0, 0}, .strength = 25,
                                        .weapon = Weapon::CHAIN, .move = AttackMove::CHAIN_BACK, .knocks_out = true});
    fight.scripts->onPickup(fight.world, {.kind = RideEventKind::PICKED_UP, .rider = fight.axle, .pickup = PickupKind::TAZER});
    expect(sharedValue(fight, "test_mod:blow") == SharedValue(std::string("AttackMove.CHAIN_BACK 25.0 7.0true")), "onBlow");
    expect(sharedValue(fight, "test_mod:found") == SharedValue(std::string("Axle Pickup.TAZER")), "onPickup");
    TestRace striker("events.onStep(function() local a = race.riders()[1].attack()\n"
                     "  shared.blow = a and a.side .. ' ' .. a.weapon .. ' ' .. a.move .. ' ' .. tostring(a.shows_weapon) or 'none' end)");
    const auto expectBlow = [&](bool attacking, float side, Weapon weapon, AttackMove move, bool shows_weapon, const char* wanted) {
        RiderAttack& attack = (*striker.world.riders.begin()).value.body.attack;
        attack.attacking = attacking;
        attack.side = side;
        attack.weapon = weapon;
        attack.move = move;
        attack.shows_weapon = shows_weapon;
        striker.scripts->onStep(striker.world);
        expect(sharedValue(striker, "test_mod:blow") == SharedValue(std::string(wanted)), wanted);
    };
    expectBlow(false, 1, Weapon::TAZER, AttackMove::TAZER, false, "none");
    expectBlow(true, 1, Weapon::TAZER, AttackMove::TAZER, true, "left Weapon.TAZER AttackMove.TAZER true");
    expectBlow(true, -1, Weapon::HANDS, AttackMove::KICK, false, "right Weapon.HANDS AttackMove.KICK false");
    TestRace zones("events.onZoneEnter(function(event) shared.entered = event.zone .. ' ' .. event.rider.name() end)\n"
                   "events.onZoneLeave(function(event) shared.left = event.zone .. ' ' .. event.rider.name() end)");
    const Zone crossing = {*TextId::parse("other_mod:cow_crossing"), {}, 10, 6};
    zones.scripts->onZone(zones.world, crossing, {0, zones.axle, true});
    zones.scripts->onZone(zones.world, crossing, {0, zones.crank, false});
    expect(sharedValue(zones, "test_mod:entered") == SharedValue(std::string("other_mod:cow_crossing Axle")) &&
               sharedValue(zones, "test_mod:left") == SharedValue(std::string("other_mod:cow_crossing Crank")), "onZoneEnter and onZoneLeave");
    expectInRace(rider + "r.setHealth(30) assert(r.health() == 30) r.setHealth(1000) assert(r.health() == 100)", "");
    expectInRace(rider + "r.addDamage(1e300)", "rider.addDamage needs a number, got number 1e+300");
    expectInRace(rider + "r.addDamage(0/0)", "rider.addDamage needs a number");
    expectInRace(rider + "r.addDamage('lots')", "rider.addDamage needs a number, got 'lots'");
    expectInRace(rider + "r.addDamage()", "rider.addDamage takes 1 value, got 0");
    expectInRace(rider + "r:addDamage()", "rider.addDamage takes 1 value, got 0");
    expectInRace(rider + "r.addDamgae(5)", "a rider has no 'addDamgae'");
    expectInRace(rider + "r.addScore(-5) assert(r.score() == 0) r.addScore(1e12) assert(r.score() == 4294967295)", "");

    TestRace left("events.onRaceStart(function() kept = race.riders()[2] end)\n"
                  "events.onStep(function() shared.in_race = kept.isInRace() shared.text = tostring(kept) kept.addDamage(1) end)");
    left.world.riders.remove(left.crank);
    left.scripts->onStep(left.world);
    expect(sharedValue(left, "test_mod:in_race") == SharedValue(false), "isInRace after leaving");
    expect(sharedValue(left, "test_mod:text") == SharedValue("a rider who left"), "tostring after leaving");
    expect(countLogged("rider.addDamage: this rider is no longer in the race") == 1, "a rider who left gives a clear error");
    TestRace nobody("events.onHit(function(attacker, victim) assert(attacker == nil and victim) end)");
    nobody.scripts->onHit(nobody.world, {}, nobody.crank);
    expect(g_log.empty(), "a hit by nobody");
}

// That they do it is for tasks_test, on real tracks.
void testTasks() {
    std::puts("tasks:");
    const std::string both = "local all = race.riders() local r, aim = all[1], all[2] ";
    const auto expectOfComputers = [&](const std::string& code, const std::string& wanted) {
        TestRace race("events.onStep(function() " + both + code + " end)");
        for (auto [id, rider] : race.world.riders) {
            rider.control = RiderControl::COMPUTER;
        }
        race.scripts->onStep(race.world);
        std::string log;
        for (const std::string& line : g_log) {
            log += line;
        }
        expectText(race.error + log, wanted, code.substr(0, 110).c_str());
        return race.world;
    };
    expectOfComputers("local task, whom, is_done = r.task() assert(task == RideTask.NONE and whom == nil and is_done == false and not r.isBackward())", "");
    expectOfComputers("r.chase(aim) local task, whom = r.task() assert(task == RideTask.CHASE and whom == aim) r.endTask() assert(r.task() == RideTask.NONE)", "");
    expectOfComputers("r.goTo({ x = 1, y = 2, z = 3 }) local task, place = r.task() assert(task == RideTask.GO_TO and place.x == 1 and place.y == 2 and place.z == 3)", "");
    expectOfComputers("r.patrol({ backward = true }) assert(r.isBackward() and r.task() == RideTask.PATROL) r.turnRound() assert(not r.isBackward() and r.task() == RideTask.TURN_ROUND)"
                      "r.turnRound() assert(not r.isBackward()) r.endTask() assert(not r.isBackward())", "");
    const World world = expectOfComputers("r.follow(aim, { distance = 20 }) aim.patrol({ speed = 12 })", "");
    const RiderOrders& follows = (*world.riders.begin()).value.orders;
    expect(follows.task == RideTask::FOLLOW && follows.distance == 20 && follows.aim.kind == AimKind::RIDER, "the distance arrives");
    bool has_speed = false;
    for (const auto [id, rider] : world.riders) {
        has_speed = has_speed || rider.orders.task_state.speed == 12;
    }
    expect(has_speed, "and the speed");
    expectOfComputers("r.overtake(aim) assert(r.task() == RideTask.OVERTAKE) r.flee(aim, { distance = 500 }) assert(r.task() == RideTask.FLEE) r.stop() assert(r.task() == RideTask.STOP)", "");
    expectOfComputers("r:chase(r)", "rider.chase: Axle can't be their own target");
    expectOfComputers("r:follow(aim) assert(r.task() == RideTask.FOLLOW)", "");
    expectOfComputers("r.chase()", "rider.chase takes 1 value, got 0");
    expectOfComputers("r.chase('Crank')", "rider.chase needs a rider, a person, a vehicle or a place like { x = 1, y = 2, z = 3 }, got 'Crank'");
    expectOfComputers("r.follow(aim, { distanec = 5 })", "rider.follow has no option 'distanec'");
    expectOfComputers("r.follow(aim, { distance = -5 })", "rider.follow: distance must be more than 0");
    expectOfComputers("r.patrol({ speed = 1e9 })", "rider.patrol: speed must be at most");
    expectOfComputers("r.patrol({ backward = 1 })", "rider.patrol: backward needs true or false, got number 1");
    expectInRace(both + "r.stop()", "rider.stop is only for riders of the computer: Axle is a player");

    TestRace back("events.onStep(function() local r = race.riders()[1] r.setOrders({ offset = 2 }) r.setTarget(false) r.clearOrders() end)");
    RiderOrders& orders = back.world.riders.find(back.axle)->orders;
    orders.task = RideTask::PATROL;
    orders.is_backward = true;
    orders.task_state.has_own_way = true;
    orders.task_state.rounds_back = 1;
    back.scripts->onStep(back.world);
    expect(orders.task == RideTask::NONE && !orders.is_backward && !orders.has_offset && !orders.has_target && orders.task_state.has_own_way && orders.task_state.rounds_back == 1,
           "without orders whoever rides against the race still finds the way back to it");
}

// Two taxis and a police car, of which the second taxi stands beside the first. What they do then is for free_cars_test.
void testVehicles() {
    std::puts("vehicles:");
    const auto runInRace = [](const std::string& code, World* after = nullptr) {
        TestRace race("events.onStep(function() local all, riders = race.vehicles(), race.riders() local car, other, cop = all[1], all[2], all[3] " + code + "\nend)");
        World& world = race.world;
        auto things = std::make_shared<RoadThings>();
        things->placed_models = {*TextId::parse("base:model_car_taxi"), *TextId::parse("base:model_car_police")};
        world.content.things = things;
        world.content.vehicles = {{.object_kind = 0}, {.object_kind = 1, .kind = VehicleKind::POLICE_CAR}};
        for (const int model : {0, 0, 1}) {
            addVehicleAt(world, model, {10.0f * static_cast<float>(world.vehicles.size()), 0, 0}, 0);
        }
        race.scripts->onStep(world);
        std::string log;
        for (const std::string& line : g_log) {
            log += line;
        }
        if (after != nullptr) {
            *after = world;
        }
        return race.error + log;
    };
    const auto expectOf = [&](const std::string& code, const std::string& wanted) { expectText(runInRace(code), wanted, code.substr(0, 110).c_str()); };
    expectOf("assert(car.model() == 'base:model_car_taxi' and car.heading() == 0 and not car.isFree() and car.task() == CarTask.NONE)", "");
    expectOf("car.takeOver() assert(car.isFree() and car.task() == CarTask.DRIVE) car:giveBack() assert(car.isFree() and car.task() == CarTask.REJOIN)", "");
    expectOf("car.setControls({ throttle = 1 }) car.giveBack() assert(car.orders().controls == nil and car.task() == CarTask.REJOIN) car.takeOver() assert(car.task() == CarTask.DRIVE)", "");
    expectOf("car.takeOver() car.giveBack() car.setControls({ throttle = 1 }) car.setControls(nil) assert(car.task() == CarTask.DRIVE) car.chase(other) car.takeOver() assert(car.task() == CarTask.CHASE)", "");
    World world;
    expectText(runInRace("car.setOrders({ offset = -3, speed = 20, most_speed = 30, minds_others = false }) assert(not car.isFree()) local o = car.orders()"
                         "assert(o.offset == -3 and o.speed == 20 and o.most_speed == 30 and o.minds_others == false and o.controls == nil) car.setOrders({ speed = false })"
                         "assert(car.orders().speed == nil and car.orders().offset == -3)", &world), "", "orders for one of the traffic");
    const CarOrders& orders = (*world.vehicles.begin()).value.orders;
    expect(orders.has_offset && orders.offset == -3 && orders.speed == 0 && orders.most_speed == 30 && !orders.minds_others, "the World has them");
    expectOf("car.setOrders({ offset = 1 }) car.clearOrders() assert(car.orders().offset == nil and not car.isFree()) car.chase(other) car.clearOrders() assert(car.isFree() and car.task() == CarTask.DRIVE)", "");
    expectOf("car.setOrders({ ofset = 1 })", "vehicle.setOrders has no option 'ofset'");
    expectOf("car.setOrders({ speed = -1 })", "vehicle.setOrders: speed must be from");
    expectOf("car.setOrders({ speed = 0/0 })", "vehicle.setOrders: speed");
    expectOf("car.setOrders({ minds_others = 1 })", "vehicle.setOrders: minds_others needs true or false, got number 1");
    expectOf("car.setOrders()", "vehicle.setOrders takes 1 value, got 0");

    expectOf("car.chase(riders[1]) local task, whom, is_done = car.task() assert(car.isFree() and task == CarTask.CHASE and whom == riders[1] and is_done == false)", "");
    expectOf("car:follow(other, { distance = 30 }) assert(car.task() == CarTask.FOLLOW) car.flee(riders[2]) assert(car.task() == CarTask.FLEE) car.drive() assert(car.task() == CarTask.DRIVE)"
             "car.turnRound() assert(car.task() == CarTask.TURN_ROUND) car.stop() assert(car.task() == CarTask.STOP) car.endTask() assert(car.isFree() and car.task() == CarTask.NONE)", "");
    expectOf("car.goTo({ x = 1, y = 2, z = 3 }) local task, place = car.task() assert(task == CarTask.GO_TO and place.x == 1 and place.y == 2 and place.z == 3)", "");
    expectOf("car.goTo(race.addPerson({ x = 5, y = 5 })) assert(car.task() == CarTask.GO_TO) other.endTask() assert(not other.isFree())", "");
    expectOf("car:chase(car)", "vehicle.chase: a vehicle can't be its own target");
    expectOf("car.chase()", "vehicle.chase takes 1 value, got 0");
    expectOf("car.chase('Axle')", "vehicle.chase needs a rider, a person, a vehicle or a place");
    expectOf("car.chase(other, { distance = 3 })", "vehicle.chase takes 1 value, got 2");
    expectOf("car.follow(other, { distance = 0 })", "vehicle.follow: distance must be more than 0");
    expectOf("car.follow(other, { distance = 1e9 })", "vehicle.follow: distance must be at most");
    expectOf("car.drive(5)", "vehicle.drive takes 0 values, got 1");
    expect(runInRace("pcall(car.chase, car) assert(not car.isFree())").empty(), "a mistake takes nothing over");

    expectText(runInRace("car.setControls({ steer = -0.5, throttle = 1, reverse = true, handbrake = true }) local c = car.orders().controls assert(car.isFree() and c.steer == -0.5 and c.throttle == 1 and"
                         " c.brake == 0 and c.reverse and c.handbrake) other.setControls(nil) assert(not other.isFree())", &world), "", "controls");
    const Vehicle& driven = (*world.vehicles.begin()).value;
    expect(driven.orders.has_controls && driven.orders.controls.steer == -0.5f && driven.orders.controls.reverses && driven.orders.controls.has_handbrake, "the World has them");
    expectOf("car.setControls({ throttle = 1 }) car.setControls(nil) assert(car.orders().controls == nil and car.isFree())", "");
    expectOf("car.setControls({ steer = 2 })", "vehicle.setControls: steer must be from -1 to 1, got 2");
    expectOf("car.setControls({ brakes = 1 })", "vehicle.setControls has no option 'brakes'");
    expectOf("car.setControls()", "vehicle.setControls takes 1 value, got 0");

    expectOf("car.honk() assert(car.isHonking()) car.honk(0) assert(not car.isHonking()) car:honk(3) assert(car.isHonking() and not car.isFree())", "");
    expectOf("car.honk(-1)", "vehicle.honk needs from 0 to 1e+05 seconds, got -1");
    expectOf("car.honk('loud')", "vehicle.honk needs a number of seconds, got 'loud'");
    expectOf("assert(cop.isPolice() and not cop.hasSiren()) cop.setSiren(true) assert(cop.hasSiren()) cop.setSiren(false) cop.chase(riders[1]) assert(not cop.hasSiren()) cop.setSiren(nil) assert(cop.hasSiren())", "");
    expectOf("assert(race.vehicleLights() and race.streetLights() and race.windowLights() and car.hasLights()) race.setVehicleLights(false)\n"
             "car.setLights(true) assert(car.hasLights() and not cop.hasLights()) race.setVehicleLights(true) car.setLights(false) assert(cop.hasLights() and not car.hasLights())\n"
             "car.setLights(true, LightKind.TAIL) assert(car.hasLights(LightKind.TAIL) and not car.hasLights(LightKind.HEAD)) car.setLights(nil) assert(car.hasLights(LightKind.HEAD))", "");
    expectOf("car.setSiren(true)", "vehicle.setSiren only works for police cars and ambulances");
    expectOf("cop.setSiren('on')", "vehicle.setSiren needs true, false or nil, got 'on'");
    expectOf("cop.setSiren()", "vehicle.setSiren takes 1 value, got 0");

    expectOf("local near = race.vehiclesNear({ x = 11, y = 0 }, 15) assert(#near == 3 and near[1] == other and near[2] == cop and near[3] == car) assert(#race.vehiclesNear(car, 12) == 1)", "");
    expectOf("race.vehiclesNear(car, -1)", "race.vehiclesNear must be from 0 to");
    expectOf("race.vehiclesNear(car)", "race.vehiclesNear takes 2 values, got 1");
    expectOf("local models = race.vehicleModels() assert(#models == 2 and models[2] == 'base:model_car_police')", "");
    expectOf("local new = race.addVehicle({ model = 'base:model_car_police', x = 5, y = 6, z = 7, heading = -90 }) local x, y, z = new.position() assert(#race.vehicles() == 4 and x == 5 and y == 6 and z == 7)"
             "assert(new.isFree() and new.isPolice() and new.task() == CarTask.NONE and math.abs(new.heading() - 270) < 0.1)", "");
    expectOf("local new = race.addVehicle({ model = 'base:model_car_taxi', distance = 50, oncoming = true }) assert(not new.isFree() and new.isOncoming())", "");
    expectOf("assert(race.addVehicle({ model = 'base:model_car_taxi', distance = 1e6 }) == nil and #race.vehicles() == 3)", "");
    expectOf("race.addVehicle({ x = 5, y = 6 })", "race.addVehicle: model needs a model's ID, got nil");
    expectOf("race.addVehicle({ model = 'base:model_cow', x = 5, y = 6 })", "race.addVehicle: model: there is no vehicle 'base:model_cow'");
    expectOf("race.addVehicle({ model = 'base:model_car_taxi', x = 5 })", "race.addVehicle: y needs a number, got nil");
    expectOf("race.addVehicle({ model = 'base:model_car_taxi', x = 5, distance = 3 })", "race.addVehicle: either `distance` or `x`, not both");
    expectOf("race.addVehicle({ model = 'base:model_car_taxi', x = 5, y = 1, oncoming = true })", "race.addVehicle: oncoming goes with `distance`");
    expectOf("for i = 1, 1e6 do race.addVehicle({ model = 'base:model_car_taxi', x = 5, y = 6 }) end", "ran too long");
    expectOf("race.removeVehicle(car) assert(#race.vehicles() == 2 and not car.isInRace()) car.honk()", "vehicle.honk: this vehicle is no longer in the race");
    expectOf("race.removeVehicle(riders[1])", "race.removeVehicle needs a vehicle, got");
    expectOf("assert(riders[1].nearestVehicle({ ahead = 0 }) == nil)", "");
    expectOf("riders[1].nearestVehicle({ behind = 5 })", "rider.nearestVehicle has no option 'behind'");
    expectOf("riders[1].nearestVehicle({ ahead = -5 })", "rider.nearestVehicle: ahead must be from 0 to");
    expectText(runInRace("sound.play('base:sound_cow_1', { vehicle = car, loop = true }) effects.play('base:effect_sparks', { vehicle = other, position = { z = 1 } })", &world), "", "sounds and effects of a vehicle");
    expect(world.cues.all.size() == 2 && world.cues.all[0].vehicle == (*world.vehicles.begin()).id, "move with it");
    world.vehicles.remove(world.cues.all[0].vehicle);
    stepCues(world);
    expect(world.cues.all.size() == 1, "and end when it leaves");
    expectOf("sound.play('base:sound_cow_1', { vehicle = riders[1] })", "sound.play: vehicle needs a vehicle, got");

    TestRace hits("events.onVehicleHit(function(event) shared.told = string.format('%s %s %s %s %.0f %.0f', event.kind, event.rider and event.rider.name(), event.vehicle.kind(), event.other_vehicle ~= nil, event.strength, event.x) end)");
    const VehicleId car = hits.world.vehicles.add({}), other = hits.world.vehicles.add({});
    hits.scripts->onVehicleHit(hits.world, {.vehicle = car, .rider = hits.axle, .strength = 500, .place = {7, 8, 9}});
    expect(sharedValue(hits, "test_mod:told") == SharedValue(std::string("RideEvent.HIT_VEHICLE Axle VehicleKind.CAR false 500 7")), "onVehicleHit");
    hits.scripts->onVehicleHit(hits.world, {.vehicle = car, .other_vehicle = other, .strength = 20});
    expect(sharedValue(hits, "test_mod:told") == SharedValue(std::string("RideEvent.HIT_VEHICLE nil VehicleKind.CAR true 20 0")), "by another vehicle");
}

void testSky() {
    std::puts("sky and enums:");
    expectInRace("sky.changeSun({ height = 10 }) assert(sky.sunHeight() == 10)", "");
    expectInRace("sky.setWeather({ rain = 1, fog = 0.5 }) sky.setWeather({ rain = 0.25 }) local w = sky.weather() assert(w.rain == 0.25 and w.fog == 0.5 and w.snow == 0)", "");
    expectInRace("sky.changeSun({ height = -5, rises = true }) sky.setDayLength(6) assert(sky.dayLength() == 6)", "");
    expectInRace("sky.setDayLength(-1)", "sky.setDayLength must be from 0 to 1440 minutes");
    expectInRace("sky.changeSun({ hight = 10 })", "sky.changeSun has no option 'hight'");
    expectInRace("sky.changeSun({})", "sky.changeSun: height needs a number of degrees, got nil");
    expectInRace("sky.changeSun({ height = 91 })", "from -90 to 90");
    expectInRace("sky.changeSun(10)", "got number 10");
    expectInRace("log(Gang.CPOS)", "Gang has no 'CPOS'");
    expectInRace("race.setTimeSpeed(0.25) assert(race.timeSpeed() == 0.25)", "");
    expectInRace("race.setTimeSpeed(0)", "race.setTimeSpeed must be from 0.05 to 4");
    expectInRace("sky.setWeather({ rian = 1 })", "sky.setWeather has no option 'rian'");
    expectInRace("sky.setWeather({ rain = 1.5 })", "sky.setWeather: rain must be from 0 to 1");
    expectInRace("sky.setWeather({ rain = 0/0 })", "sky.setWeather: rain");
    expectInRace("sky.setWeather({ rain = RiderControl.PLAYER })", "sky.setWeather: rain needs a number from 0 to 1, got 'RiderControl.PLAYER'");
    expectInRace("sky.setWeather(1)", "sky.setWeather needs its options as { name = value }, got number 1");
    expectInRace("sky.setWeather()", "sky.setWeather takes 1 value, got 0");
    expectInRace("sky.setWaether({})", "sky has no 'setWaether'");
    TestRace race("events.onRaceStart(function() sky.setWeather({ snow = 1 }) sky.changeSun({ height = -5 }) end)");
    expect(race.world.sky == Sky{{.snow = 1}, -5}, "the World has it");
}

void testCues() {
    std::puts("sounds, music, effects:");
    expectInRace("sound.play('base:sound_cow_1')", "");
    expectInRace("sound.play('base:crash_sounds', { at = { x = 1, y = 2 }, volume = 0.5, pitch = -3, range = 50 })", "");
    expectInRace("sound.play('notice')", "sound.play needs an ID");
    expectInRace("sound.play('base:sound_cwo')", "there is no sound");
    expectInRace("sound.play('base:song_1')", "there is no sound");
    expectInRace("music.play('base:sound_cow_1')", "there is no song");
    expectInRace("sound.play('base:sound_cow_1', { volume = 2 })", "sound.play: volume must be from 0 to 1");
    expectInRace("sound.play('base:sound_cow_1', { rider = 3 })", "sound.play: rider needs a rider, got number 3");
    expectInRace("sound.play('base:sound_cow_1', { rider = race.riders()[1], at = {} })", "only one of `at`, `rider`, `vehicle` and `object`");
    expectInRace("sound.play('base:sound_cow_1', { lop = true })", "sound.play has no option 'lop'");
    expectInRace("effects.play('base:effect_sparks', {})", "effects.play needs a place");
    expectInRace("effects.play('base:effect_sparks', { at = {}, position = {} })", "goes with `rider`");
    expectInRace("effects.play('base:sound_cow_1', { at = {} })", "there is no effect");
    {
        TestRace race("");
        expectText(runScriptLine(*race.scripts, race.world, "sound.play('base:sound_cow_1', { at = race.riders()[1] }) sound.play('base:sound_cow_1', { at = race.addPerson({ x = 50, y = 60 }) })"), "",
                   "a rider or a person as the place");
        const std::vector<Cue>& cues = race.world.cues.all;
        const std::string first = runScriptLine(*race.scripts, race.world, "(race.riders()[1].position())");
        expect(cues.size() == 2 && std::abs(cues[0].place.x - std::stof(first)) < 0.01f && cues[1].place.x == 50 && cues[1].place.y == 60, "then it is where that one is");
    }
    expectInRace("music.next()", "only works in ui.lua");
    expectInRace("marks.add({ x = 1, y = 2, heading = 90, size = 2, front = true }) marks.stop(marks.start({ rider = race.riders()[1], front = false }))", "");
    expectInRace("marks.add({ x = 1 })", "marks.add: y needs a number, got nil");
    expectInRace("marks.add({ x = 0/0, y = 1 })", "marks.add: x");
    expectInRace("marks.start({ front = true })", "marks.start needs rider = rider or vehicle = vehicle");
    expectInRace("marks.start({ rider = 3 })", "marks.start: rider needs a rider, got number 3");
    Cues many;
    for (std::size_t i = 0; i < MOST_CUES; i++) {
        addCue(many, {}, 0);
    }
    expect(many.all.size() == MOST_CUES && addCue(many, {}, 0) == 0, "there can't be any number of them");
    Mod mod = makeMod("horns", "events.onRaceStart(function() local r = race.riders()[1]\n"
                               "local one = sound.play('horns:sound_horn', { rider = r, loop = true }) sound.play('horns:all') sound.stop(sound.play('horns:sound_horn'))\n"
                               "sound.setVolume(one, 0.25) music.play('horns:song_a') effects.play('horns:effect_b', { rider = r, position = { z = 1 }, size = 2 }) end)");
    mod.files["sounds/sound_horn.ogg"] = mod.files["songs/song_a.ogg"] = "OggS";
    mod.files["effects/effect_b.json"] = "{}";
    mod.sound_groups["horns:all"] = {{"horns:sound_horn"}};
    TestRace race({mod});
    expectText(race.error, "", "a mod's own ones");
    const Cues& cues = race.world.cues;
    expect(cues.all.size() == 3 && cues.last_number == 4 && cues.stopped.size() == 1 && cues.song.text() == "horns:song_a", "the World has them");
    expect(cues.all.size() == 3 && cues.all[0].rider == race.axle && cues.all[0].lasts && cues.all[0].volume == 0.25f && cues.all[2].size == 2 && cues.all[2].place.z == 1, "with all that was wanted");
    for (int i = 0; i < 200; i++) {
        race.world.step++;
        stepCues(race.world);
    }
    expect(cues.all.size() == 1 && cues.stopped.empty(), "those that don't last are forgotten");
    race.world.riders.remove(race.axle);
    stepCues(race.world);
    expect(cues.all.empty(), "and the others go with their rider");
    expect(startRace(race.world, race.world.track) && race.world.cues.last_number == 0 && race.world.cues.song.empty(), "a new race begins without any");
}

void testSignals() {
    std::puts("signals:");
    std::vector<Mod> mods = {makeMod("test_mod", R"(
        events.onRaceStart(function()
            assert(#race.things("base:model_a") == 0)
        end)
        events.onStep(function()
            local lights = race.things("base:model_light")
            assert(#lights == 2 and lights[2].x == 5 and math.abs(lights[2].heading - 270) < 0.01)
            race.setSignal(LightKind.RED, true)
            race.setSignal(LightKind.RED, false, lights[2])
            race.setSignal(LightKind.GREEN, true, lights[2])
            assert(race.signal(LightKind.RED) and race.signal(LightKind.RED, lights[1]) and not race.signal(LightKind.RED, lights[2]))
            assert(race.signal(LightKind.GREEN, lights[2]) and not race.signal(LightKind.GREEN))
            if race.step() == 1 then race.setSignal(LightKind.RED, true) assert(race.signal(LightKind.RED, lights[2])) end
        end))")};
    TestRace race(mods);
    const auto things = std::make_shared<RoadThings>();
    const TextId light = *TextId::parse("base:model_light"), tree = *TextId::parse("base:model_tree");
    things->standing = {{light, 0, {}, {}}, {tree, 0, {}, {}}, {light, 0, {5, 0, 0}, RR_quatFromAxisAngle({0, 0, 1}, -PI / 2)}};
    things->placed_models.assign(256, tree);
    race.world.content.things = things;
    race.scripts->onStep(race.world);
    expect(g_log.empty(), g_log.empty() ? "things and their switches" : g_log[0].c_str());
    expect(race.world.signals.rulesOf(0).lit(race.world.signals.on) == lightBit(LightKind::RED) && race.world.signals.rulesOf(2).lit(race.world.signals.on) == lightBit(LightKind::GREEN), "the World has them");
    race.world.step = 1;
    race.scripts->onStep(race.world);
    expect(g_log.empty() && race.world.signals.rulesOf(2).lit(race.world.signals.on) == (lightBit(LightKind::RED) | lightBit(LightKind::GREEN)), "a switch for all is for single ones too");
    expect(startRace(race.world, race.world.track) && race.world.signals.on == 0 && race.world.signals.of_things.empty(), "a new race begins without any");
    const auto expectLights = [&](const std::string& script, const char* what) {
        TestRace each({makeMod("test_mod", "events.onRaceStart(function() " + script + " end)")});
        expectText(each.error, "", what);
        each.world.content.things = things;
        g_log.clear();
        each.scripts->onRaceStart(each.world);
        expect(g_log.empty(), g_log.empty() ? what : g_log[0].c_str());
    };
    expectLights(R"(
        local one, other = race.things("base:model_light")[1], race.things("base:model_light")[2]
        race.setStreetLights(true)
        race.setThingLights(one, false)
        assert(not race.thingLights(one) and race.thingLights(other) and race.thingLights(other, LightKind.STREET))
        race.setThingLights(one, true, LightKind.GLOW)
        assert(race.thingLights(one) and race.thingLights(one, LightKind.GLOW) and not race.thingLights(one, LightKind.STREET))
        race.setThingLights(one, true, LightKind.RED)
        assert(race.signal(LightKind.RED, one) and not race.signal(LightKind.RED, other))
        race.setThingLights(one, nil) race.setThingLights(one, nil, LightKind.RED)
        assert(race.thingLights(one, LightKind.STREET) and not race.signal(LightKind.RED, one)))", "single things beside the roads");
    const auto expectPlaces = [&](const std::string& script, const char* what) {
        const auto lit = std::make_shared<RoadThings>(*things);
        lit->standing[2].scale = {2, 2, 2};
        lit->placed_models[0] = light;  // for the one that becomes an object
        TestRace each({makeMod("test_mod", "content.addLight('base:starter', LightKind.TAIL, { position = { x = -1, z = 0.5 } }) events.onRaceStart(function() " + script + " end)")});
        expectText(each.error, "", what);
        each.world.content.things = lit;
        each.world.content.model_lights = std::make_shared<const ObjectLights>(ObjectLights{{light, {{.kind = LightKind::STREET, .position = {2, 0, 5}}, {.kind = LightKind::GLOW, .position = {0, 0, 6}, .glow = 3, .color = {0, 255, 0}}}}});
        g_log.clear();
        each.scripts->onRaceStart(each.world);
        expect(g_log.empty(), g_log.empty() ? what : g_log[0].c_str());
    };
    expectPlaces(R"(
        local function isAt(it, x, y, z) return math.abs(it.x - x) < 0.001 and math.abs(it.y - y) < 0.001 and math.abs(it.z - z) < 0.001 end
        local posts = race.things("base:model_light")
        local lights = race.lightsOfThing(posts[1])
        assert(#lights == 2 and lights[1].kind == LightKind.STREET and isAt(lights[1], 2, 0, 5) and lights[1].on and lights[1].direction.z == -1)
        assert(lights[2].kind == LightKind.GLOW and lights[2].glow == 3 and lights[2].color.green == 1 and lights[2].color.red == 0 and lights[2].direction == nil)
        assert(lights[2].intensity == 0 and lights[1].reach == nil)
        assert(isAt(race.lightsOfThing(posts[2])[1], 5, -4, 10), "turned to the right and twice as large")
        assert(#race.lightsOfThing(race.things("base:model_tree")[1]) == 0)

        local near = race.lightsNear({ x = 5, y = -4, z = 10 }, 7)
        assert(near[1].distance < 0.001 and near[1].thing.number == posts[2].number)
        for i = 2, #near do assert(near[i].distance >= near[i - 1].distance and near[i].distance <= 7) end
        assert(#race.lightsNear({ x = 500, y = 0, z = 0 }, 10) == 0)

        race.setThingLights(posts[1], false)
        assert(not race.lightsOfThing(posts[1])[1].on and race.lightsOfThing(posts[2])[1].on)
        local object = race.takeThing(posts[1])
        assert(#race.lightsOfThing(posts[1]) == 0 and isAt(object.lights()[1], 2, 0, 5), "it goes on as an object")
        object.setPosition(100, 0, 0)
        assert(isAt(object.lights()[1], 102, 0, 5) and race.lightsNear(object, 5.5)[1].object == object)

        local rider = race.riders()[1]
        local lamps = rider.lights()
        assert(#lamps == 1 and lamps[1].kind == LightKind.TAIL and lamps[1].on and lamps[1].direction.z < 0)
        rider.setLights(false)
        assert(not rider.lights()[1].on))", "scripts can ask where the lights are");
    const auto expectPieces = [&](const std::string& script, const char* what) {
        TestRace each({makeMod("test_mod", "events.onRaceStart(function() " + script + " end)")});
        expectText(each.error, "", what);
        const auto with_light = std::make_shared<RoadThings>(*things);
        with_light->placed_models.push_back(light);
        each.world.content.things = with_light;
        const std::vector<ThingPiece> pieces = {{{-1, -0.5f, 0}, {1, 0.5f, 2}}, {{-1.5f, -0.1f, 0}, {-0.9f, 0.1f, 0.6f}, true}, {{0.9f, 0, 0}, {1.5f, 0, 0.6f}, true}};
        std::map<TextId, std::vector<ThingPiece>> known = {{*TextId::parse("base:model_light"), pieces}};
        known[*modelOfBike((*each.world.riders.begin()).value.bike)] = pieces;
        each.world.content.model_pieces = std::make_shared<const std::map<TextId, std::vector<ThingPiece>>>(std::move(known));
        g_log.clear();
        each.scripts->onRaceStart(each.world);
        expect(g_log.empty(), g_log.empty() ? what : g_log[0].c_str());
    };
    expectPieces(R"(
        local function isNear(a, b) return math.abs(a - b) < 0.001 end
        local function fails(run, ...) return not pcall(run, ...) end
        local whole = race.addObject({ model = "base:model_light", x = 10, y = 20, z = 5, heading = 90, scale = 2 })
        local pieces = whole.pieces()
        assert(#pieces == 3 and pieces[1].model == "base:model_light" and not pieces[1].wheel and pieces[2].wheel and not pieces[2].hidden)
        assert(isNear(pieces[2].x, 10) and isNear(pieces[2].y, 20 - 2.4) and isNear(pieces[2].z, 5.6), "turned and twice as large")
        assert(isNear(pieces[2].length, 1.2) and isNear(pieces[2].width, 0.4) and isNear(pieces[2].height, 1.2) and isNear(pieces[2].heading, 90))
        whole.setHiddenPieces({ 2, 3 })
        assert(whole.pieces()[2].hidden and whole.pieces()[3].hidden and not whole.pieces()[1].hidden)
        whole.setHiddenPieces(nil)
        assert(not whole.pieces()[2].hidden)
        assert(fails(whole.setHiddenPieces, { 4 }) and fails(whole.setHiddenPieces, { 1.5 }) and fails(whole.setHiddenPieces, 2) and fails(whole.setHiddenPieces, { "a" }))

        local wheel = race.addObject({ model = "base:model_light", pieces = { 2 }, x = pieces[2].x, y = pieces[2].y, z = pieces[2].z, scale = 2 })
        wheel.setRotation(pieces[2].heading, pieces[2].pitch, pieces[2].roll)
        local again = wheel.pieces()
        for number = 1, 3 do
            assert(isNear(again[number].x, pieces[number].x) and isNear(again[number].y, pieces[number].y) and isNear(again[number].z, pieces[number].z), "it is where it was")
        end
        assert(again[1].hidden and not again[2].hidden and again[3].hidden)
        assert(fails(race.addObject, { model = "base:model_light", x = 0, y = 0, pieces = {} }) and fails(race.addObject, { model = "base:model_tree", x = 0, y = 0, pieces = { 1 } }))
        assert(#race.addObject({ model = "base:model_tree", x = 0, y = 0 }).pieces() == 0)

        local rider = race.riders()[1]
        assert(#rider.pieces() == 3)
        rider.setHiddenPieces({ 3 })
        assert(rider.pieces()[3].hidden and not rider.pieces()[1].hidden and rider.pieces()[3].wheel))", "scripts can take pieces off bikes and objects");
    expectLights(R"(
        local it = race.addObject({ model = "base:model_tree", x = 0, y = 0, z = 0 })
        race.setStreetLights(false) assert(not it.hasLights())
        race.setStreetLights(true) assert(it.hasLights())
        it.setLights(false) assert(not it.hasLights())
        it.setLights(nil) assert(it.hasLights()))", "objects");
    expectLights(R"(
        local r = race.riders()[1]
        assert(r.hasLights()) r.setLights(false) assert(not r.hasLights())
        r.setLights(true) assert(r.hasLights() and r.hasLights(LightKind.TAIL) and not r.hasLights(LightKind.RED))
        r.setLights(false, LightKind.TAIL) assert(r.hasLights() and not r.hasLights(LightKind.TAIL))
        race.setSignal(LightKind.RED, true) assert(r.hasLights(LightKind.RED))
        race.setSignal(LightKind.RED, false)
        r.setLights(true) assert(r.hasLights(LightKind.TAIL))
        r.setLights(false) r.setLights(nil) assert(r.hasLights()))", "and bikes");
    expectInRace("race.riders()[1].setLights('on')", "needs true, false or nil");
    expectInRace("race.riders()[1].setLights(true, 'red')", "LightKind");
    expectInRace("race.setThingLights({ number = 1 })", "takes");
    expectInRace("race.setSignal(LightKind.HEAD, true)", "is for signals such as LightKind.RED");
    expectInRace("race.setSignal(LightKind.RED, true, 5)", "needs a thing from race.things, got number 5");
    expectInRace("race.setSignal(LightKind.RED, true, { number = 5 })", "there is no thing with the number 5");
    expectInRace("race.setSignal(LightKind.RED)", "race.setSignal takes 2 values, got 1");
}

void testContent() {
    std::puts("content:");
    TestRace race("content.addBike('test_mod:chopper', { name_key = 'test.chopper', like = 'base:starter', mass = 560, max_torque = 40 })\n"
                  "content.addTrack('test_mod:loop', { name_key = 'test.loop', like = 'base:track_7' })\n"
                  "content.changeBike('base:starter', { max_rpm = content.bike('base:starter').max_rpm * 2 })\n"
                  "content.changeTrack('base:track_1', { name_key = 'new' })\n"
                  "assert(content.track('base:track_1').length > 3000 and content.track('base:track_1').name_key == 'new' and #content.bikes() == 2 and content.tracks()[3] == 'test_mod:loop')");
    const BikeKind* const chopper = race.world.content.bikes.find(*TextId::parse("test_mod:chopper"));
    const BikeKind* const starter = race.world.content.bikes.find(*TextId::parse("base:starter"));
    expectText(race.error, "", "loads");
    expect(chopper != nullptr && chopper->name_key == "test.chopper" && chopper->tuning.body.mass == 560 && chopper->tuning.bike.max_torque == 40 &&
               chopper->looks_like.text() == "base:starter", "addBike");
    const BikeTuning& first = madeUpContent().bikes[0].value.tuning;
    expect(chopper != nullptr && chopper->tuning.bike.idle_torque == first.bike.idle_torque / 2 && chopper->tuning.body.inertia.x == first.body.inertia.x * 2 &&
               chopper->tuning.bike.wheelbase == first.bike.wheelbase, "what belongs to those changes too, and the rest is the other bike's");
    expect(starter != nullptr && starter->tuning.bike.max_rpm == first.bike.max_rpm * 2 && starter->tuning.body.mass == first.body.mass && starter->name_key == "bike", "changeBike changes only what it is given");
    const TrackKind* const loop = race.world.content.tracks.find(*TextId::parse("test_mod:loop"));
    expect(loop != nullptr && loop->path != nullptr, "addTrack");
    expectWhileLoading("content.addBike('other:x', { name_key = 'x' })", "must begin with this mod's own, 'test_mod:'");
    expectWhileLoading("content.addBike('x', { name_key = 'x' })", "content.addBike needs an ID such as 'my_mod:name', got 'x'");
    expectWhileLoading("content.addBike('test_mod:X', { name_key = 'x' })", "got 'test_mod:X'");
    expectWhileLoading("content.addBike('test_mod:x', {})", "content.addBike: name_key needs a text, got nil");
    expectWhileLoading("content.addBike('test_mod:x', { name_key = 'x', topspeed = 5 })", "has no option 'topspeed'");
    expectWhileLoading("content.addBike('test_mod:x', { name_key = 'x', mass = 0 })", "mass must be more than 0");
    expectWhileLoading("content.addTrack('test_mod:x', { name_key = 'x', like = 'base:nowhere' })", "there is no 'base:nowhere'");
    expectWhileLoading("for i = 1, 2 do content.addBike('test_mod:x', { name_key = 'x' }) end", "'test_mod:x' is there already");
    expectWhileLoading("content.changeBike('other:x', { mass = 5 })", "there is no 'other:x'");
    expectWhileLoading("content.bike('base:x')", "there is no 'base:x'");
    expectWhileLoading("for i = 1, 5000 do content.addBike('test_mod:b' .. i, { name_key = 'x' }) end assert(#content.bikes() == 5001)", "");

    const std::string add = "content.addLight('base:starter', LightKind.BLINKER, { position = { x = 1 }, ";
    const TestRace lit(add + "halo = 3 })" + add + "glow = 0 })" + add + "glow = 0, halo = 1 })" + add + "glow = 2 })");
    expectText(lit.error, "", "lights load");
    std::vector<float> halos;
    for (const auto& [id, lights] : lit.world.content.object_lights) {
        std::ranges::transform(lights, std::back_inserter(halos), &ObjectLight::halo);
    }
    expect(halos == std::vector<float>{3, 0, 1, 1}, "addLight with a halo of its own, or the usual one if it glows");
    expectWhileLoading(add + "halo = 7 })", "should be from 0 to 6");
    const std::string spot = "content.addLight('base:starter', LightKind.SPOT, { position = { x = 1 }, ";
    const TestRace shining(spot + "direction = { z = -2 }, reach = 40, angle = 12, intensity = 5 })");
    expectText(shining.error, "", "a spotlight loads");
    for (const auto& [id, lights] : shining.world.content.object_lights) {
        expect(lights.size() == 1 && lights[0].way.z == -1 && lights[0].reach == 40 && lights[0].angle == 12 && lights[0].intensity == 5, "and knows where it shines");
    }
    expectWhileLoading(spot + "direction = { x = 0 } })", "can't be 0 in all three");
    expectWhileLoading(spot + "reach = 4000 })", "should be from 1 to 100");
    expectWhileLoading(spot + "intensity = 21 })", "should be from 0 to 20");
}

void testAnimations() {
    std::puts("animations:");
    const std::string fist = movingGlb({{"torso", -1, {}, 0}, {"right_upper_arm", 0, {}, 0}}, "right_upper_arm");
    const std::string box = movingGlb({{"box", -1, {}, 1}}, "box");
    const auto race = [&](const std::string& script) {
        return TestRace(std::vector<Mod>{makeMod("test_mod", script, {{"anims/anim_fist.glb", fist}, {"anims/anim_box.glb", box}})});
    };
    const std::string add = "content.addAnimation('test_mod:fist', { animation = 'test_mod:anim_fist' })\n";
    TestRace good = race(add + "content.addAnimation('test_mod:slow', { animation = 'test_mod:anim_fist', cruiser = 'test_mod:anim_fist' })\n"
                               "content.addToGroup('base:rider_taunts', 'test_mod:fist', { weight = 1000 })\n"
                               "content.addToGroup('test_mod:joy', 'test_mod:slow', { seat = SeatKind.CRUISER, min_speed = 900 })\n"
                               "assert(#content.animations() == 2)\n"
                               "events.onRaceStart(function()\n"
                               "  local axle, crank = race.riders()[1], race.riders()[2]\n"
                               "  assert(axle.animation() == nil and axle.playAnimation('test_mod:fist') and axle.animation() == 'test_mod:fist')\n"
                               "  assert(not crank.playFrom('test_mod:joy') and crank.playFrom('base:rider_taunts') and crank.animation() == 'test_mod:fist')\n"
                               "  crank.stopAnimation()\n"
                               "  assert(crank.animation() == nil)\n"
                               "end)");
    expectText(good.error, "", "loads");
    expect(g_log.empty(), g_log.empty() ? "the functions of riders" : g_log[0].c_str());
    Rider& axle = *good.world.riders.find(good.axle);
    expect(axle.gesture.kind.text() == "test_mod:fist" && good.world.content.gestures.kinds.find(axle.gesture.kind)->seconds == 1, "he makes it");
    good.world.step += 24;
    stepGestures(good.world);
    expect(!axle.gesture.kind.empty(), "for a second");
    good.world.step += 1;
    stepGestures(good.world);
    expect(axle.gesture.kind.empty(), "and no longer");
    startGesture(good.world, axle, *TextId::parse("test_mod:fist"));
    axle.body.stun_time = 1;
    stepGestures(good.world);
    expect(axle.gesture.kind.empty(), "a stunned rider makes none");

    TestRace on_foot = race(add + "events.onRaceStart(function()\n"
                                  "  local bo = race.addPerson({ x = 1, y = 1 })\n"
                                  "  assert(bo.animation() == nil and bo.playAnimation('test_mod:fist') and bo.animation() == 'test_mod:fist')\n"
                                  "  bo.stopAnimation()\n"
                                  "  assert(bo.animation() == nil and bo.playAnimation('test_mod:fist'))\n"
                                  "end)");
    expectText(on_foot.error, "", "people on foot too");
    expect(g_log.empty(), g_log.empty() ? "their functions" : g_log[0].c_str());
    Person& bo = *on_foot.world.people.find(on_foot.world.people.idAt(0));
    on_foot.world.step += 24;
    stepGestures(on_foot.world);
    expect(!bo.gesture.kind.empty(), "also for a second");
    on_foot.world.step += 1;
    stepGestures(on_foot.world);
    expect(bo.gesture.kind.empty(), "and no longer either");
    startGesture(on_foot.world, bo, *TextId::parse("test_mod:fist"));
    bo.state = PersonState::DOWN;
    stepGestures(on_foot.world);
    expect(bo.gesture.kind.empty(), "whoever lies there makes none");

    const auto expectWrong = [&](const std::string& script, const std::string& wanted) { expectText(race(script).error, wanted, script.substr(0, 110).c_str()); };
    expectWrong("content.addAnimation('test_mod:x', { animation = 'test_mod:anim_none' })",
                "test_mod/main.lua:1: content.addAnimation: animation: there is no file anims/anim_none.glb or .json in test_mod");
    expectWrong("content.addToGroup('base:nothing', 'test_mod:fist')", "test_mod/main.lua:1: content.addToGroup: the game has no group 'base:nothing'");
    expectWrong("content.addToGroup('base:rider_taunts', 'test_mod:fist')", "test_mod/main.lua:1: content.addToGroup: there is no animation 'test_mod:fist'");
    expect(!race("content.addAnimation('test_mod:x', { animation = 'test_mod:anim_box' })").error.empty(), "a file without his bones is refused");
}

void testAttachments() {
    std::puts("attachments:");
    const std::string hat = attachments_mod::hat();
    const auto race = [&](const std::string& script) {
        return TestRace(std::vector<Mod>{makeMod("test_mod", script, {{"models/model_hat.glb", hat}, {"models/model_bad.glb", hat.substr(0, 500)}})});
    };
    const std::string add = "content.addAttachment('test_mod:hat', { model = 'test_mod:model_hat', on = AttachTo.RIDER, place = 'head', position = { z = 0.1 }, turn = { x = 90 }, scale = 1.5 })\n"
                            "content.addAttachment('test_mod:plate', { model = 'base:model_weapon_chain', on = AttachTo.BIKE, place = 'plate', for_everybody = true })\n";
    TestRace good = race(add + "content.setPlace('base:model_bike_dumoto_500', 'flag', { from = 'plate', position = { z = 0.3 } })\n"
                               "content.addAttachment('test_mod:flag', { model = 'test_mod:model_hat', on = AttachTo.BIKE, place = 'flag' })\n"
                               "assert(#content.attachments() == 3 and content.attachments()[1] == 'test_mod:hat')\n"
                               "local hat = content.attachment('test_mod:hat')\n"
                               "assert(hat.model == 'test_mod:model_hat' and hat.on == AttachTo.RIDER and hat.place == 'head' and hat.scale == 1.5 and not hat.for_everybody)\n"
                               "events.onRaceStart(function()\n"
                               "  local axle, crank = race.riders()[1], race.riders()[2]\n"
                               "  assert(#axle.attachments() == 1 and axle.attachments()[1] == 'test_mod:plate')\n"
                               "  assert(axle.attach('test_mod:hat') and axle.attach('test_mod:hat') and #axle.attachments() == 2)\n"
                               "  assert(crank.detach('test_mod:plate') and not crank.detach('test_mod:plate') and #crank.attachments() == 0)\n"
                               "end)");
    expectText(good.error, "", "loads");
    expect(g_log.empty() && good.world.riders.find(good.axle)->attachments.size() == 2 && good.world.riders.find(good.crank)->attachments.empty(), "attach, detach and attachments");
    const AttachmentKind* const kind = good.world.content.attachments.kinds.find(*TextId::parse("test_mod:hat"));
    expect(kind != nullptr && kind->position.z == 0.1f && kind->position.x == 0 && kind->turn.x == 90 && good.world.content.attachments.places.size() == 1, "addAttachment and setPlace");

    const auto expectWrong = [&](const std::string& script, const std::string& wanted) { expectText(race(script).error, wanted, script.substr(0, 110).c_str()); };
    const auto with = [](const std::string& options) { return "content.addAttachment('test_mod:x', { " + options + " })"; };
    const std::string usual = "model = 'test_mod:model_hat', on = AttachTo.RIDER, place = 'head'";
    expectWrong(with(usual), "");
    expectWrong("content.addAttachment('other:x', { " + usual + " })", "must begin with this mod's own, 'test_mod:'");
    expectWrong(with(usual) + with(usual), "'test_mod:x' is there already");
    expectWrong(with("on = AttachTo.RIDER, place = 'head'"), "content.addAttachment: model needs a model's ID");
    expectWrong(with("model = 'test_mod:model_hut', on = AttachTo.RIDER, place = 'head'"), "there is no file models/model_hut.glb in test_mod");
    expectWrong(with("model = 'base:model_hut', on = AttachTo.RIDER, place = 'head'"), "the game has no model 'base:model_hut'");
    expectWrong(with("model = 'test_mod:model_bad', on = AttachTo.RIDER, place = 'head'"), "test_mod/models/model_bad.glb: the file is damaged or cut off");
    expectWrong("\n\n" + with("model = 'test_mod:model_bad', on = AttachTo.RIDER, place = 'head'"), "test_mod/main.lua:3:");
    expectWrong(with("model = 'test_mod:model_hat', place = 'head'"), "on needs a AttachTo, got nil");
    expectWrong(with("model = 'test_mod:model_hat', on = AttachTo.RIDER"), "place needs the name of a place, got nil");
    expectWrong(with("model = 'test_mod:model_hat', on = AttachTo.BIKE, place = 'head'"), "there is no place 'head' on a bike: plate, front,");
    expectWrong(with(usual + ", position = { w = 1 }"), "has no option 'w'");
    expectWrong(with(usual + ", position = { x = 11 }"), "x must be from -10 to 10");
    expectWrong(with(usual + ", position = 5"), "position needs its options as { name = value }, got number 5");
    expectWrong(with(usual + ", scale = 0"), "scale must be from 0.01 to 100");
    expectWrong(with(usual + ", for_everybody = 1"), "for_everybody needs true or false");
    expectWrong(with(usual + ", bone = 7"), "has no option 'bone'");
    expectWrong("for i = 1, 17 do content.addAttachment('test_mod:x' .. i, { for_everybody = true, " + usual + " }) end", "there are 16 such things already");
    expectWrong("content.setPlace('base:model_blimp', 'plate', {})", "'base:model_blimp' is no model of a bike or rider");
    expectWrong("content.setPlace('base:model_rider_sport_man', 'Horn', {})", "small letters");
    expectWrong("content.setPlace('base:model_rider_sport_man', 'horn', {})", "there is no place 'horn' on a rider: head,");
    expectWrong("content.setPlace('base:model_rider_sport_man', 'horn', { from = 'head', turn = { y = 400 } })", "y must be from -360 to 360");
    expectWrong("content.attachment('test_mod:x')", "there is no 'test_mod:x'");

    const auto expectWrongInRace = [&](const std::string& script, const std::string& wanted) {
        const TestRace tried = race(add + "events.onRaceStart(function() local r = race.riders()[1] " + script + " end)");
        expectText(tried.error + (g_log.empty() ? "" : g_log[0]), wanted, script.c_str());
    };
    expectWrongInRace("r.attach('test_mod:wig')", "rider.attach: there is no attachment 'test_mod:wig'");
    expectWrongInRace("r.detach(5)", "rider.detach needs an attachment's ID");
    expectWrongInRace("r.attachments(5)", "rider.attachments takes 0 values, got 1");
    expectWrongInRace("content.addAttachment('test_mod:late', {})", "only works while the mod loads");
    const TestRace full = race("for i = 1, 17 do content.addAttachment('test_mod:x' .. i, { " + usual + " }) end\n"
                               "events.onRaceStart(function() local r = race.riders()[1] for i = 1, 16 do assert(r.attach('test_mod:x' .. i)) end"
                               " assert(not r.attach('test_mod:x17') and r.attach('test_mod:x3') and #r.attachments() == 16) end)");
    expect(full.error.empty() && g_log.empty(), "nobody has more than 16");
}

void testRiderModels() {
    std::puts("a model for one rider:");
    const std::string hat = attachments_mod::hat();
    const auto race = [&](const std::string& script) { return TestRace(std::vector<Mod>{makeMod("test_mod", script, {{"models/model_hat.glb", hat}})}); };
    const std::string add = "content.addRiderModel('test_mod:clown', { sport = 'test_mod:model_hat' })\n";
    TestRace good = race(add + "content.addRiderModel('test_mod:both', { sport = 'test_mod:model_hat', cruiser = 'base:model_rider_cruiser_man' })\n"
                               "assert(#content.riderModels() == 2 and content.riderModels()[1] == 'test_mod:clown')\n"
                               "events.onRaceStart(function()\n"
                               "  local axle, crank = race.riders()[1], race.riders()[2]\n"
                               "  assert(axle.model() == nil)\n"
                               "  axle.setModel('test_mod:clown') crank.setModel('test_mod:both') crank.setModel(nil)\n"
                               "  assert(axle.model() == 'test_mod:clown' and crank.model() == nil)\n"
                               "end)");
    expectText(good.error, "", "loads");
    expect(g_log.empty() && good.world.riders.find(good.axle)->model.text() == "test_mod:clown" && good.world.riders.find(good.crank)->model.empty(), "setModel and model");

    const auto expectWrong = [&](const std::string& script, const std::string& wanted) { expectText(race(script).error, wanted, script.substr(0, 110).c_str()); };
    expectWrong("content.addRiderModel('other:x', { sport = 'test_mod:model_hat' })", "must begin with this mod's own, 'test_mod:'");
    expectWrong(add + add, "'test_mod:clown' is there already");
    expectWrong("content.addRiderModel('test_mod:x', { cruiser = 'test_mod:model_hat' })", "sport");
    expectWrong("content.addRiderModel('test_mod:x', { sport = 'test_mod:model_hut' })", "there is no file models/model_hut.glb in test_mod");
    expectWrong("content.addRiderModel('test_mod:x', { sport = 'test_mod:model_hat', side = 'test_mod:model_hat' })", "has no option 'side'");
    const auto expectWrongInRace = [&](const std::string& script, const std::string& wanted) {
        const TestRace tried = race(add + "events.onRaceStart(function() local r = race.riders()[1] " + script + " end)");
        expectText(tried.error + (g_log.empty() ? "" : g_log[0]), wanted, script.c_str());
    };
    expectWrongInRace("r.setModel('test_mod:nobody')", "'test_mod:nobody'");
    expectWrongInRace("content.addRiderModel('test_mod:late', {})", "only works while the mod loads");
}

void testVoices() {
    std::puts("a voice for one rider:");
    const auto race = [&](const std::string& script) {
        Mod mod = makeMod("test_mod", script, {});
        mod.sound_groups = {{"test_mod:cries", {{"base:sound_cow_1", 1}}}};
        return TestRace(std::vector<Mod>{mod});
    };
    const std::string add = "content.addVoice('test_mod:cow', { light = 'test_mod:cries', hard = 'base:sport_woman_hard_cries' })\n";
    TestRace good = race(add + "assert(#content.voices() == 1)\n"
                               "events.onRaceStart(function()\n"
                               "  local axle, crank = race.riders()[1], race.riders()[2]\n"
                               "  assert(axle.voice() == nil)\n"
                               "  axle.setVoice('test_mod:cow') crank.setVoice('test_mod:cow') crank.setVoice(nil)\n"
                               "  assert(axle.voice() == 'test_mod:cow' and crank.voice() == nil)\n"
                               "end)");
    expectText(good.error, "", "loads");
    const RiderVoice* const voice = good.world.content.rider_voices.find(*TextId::parse("test_mod:cow"));
    expect(g_log.empty() && good.world.riders.find(good.axle)->voice.text() == "test_mod:cow" && voice != nullptr && voice->light.text() == "test_mod:cries" && voice->knocked_out.empty(),
           "addVoice and setVoice");
    const auto expectWrong = [&](const std::string& script, const std::string& wanted) { expectText(race(script).error, wanted, script.substr(0, 110).c_str()); };
    expectWrong(add + add, "'test_mod:cow' is there already");
    expectWrong("content.addVoice('test_mod:x', { light = 'test_mod:nothing' })", "there is no group of sounds 'test_mod:nothing'");
    expectWrong("content.addVoice('test_mod:x', { light = 'base:sound_cow_1' })", "there is no group of sounds 'base:sound_cow_1'");
    expectWrong("content.addVoice('test_mod:x', { loud = 'test_mod:cries' })", "has no option 'loud'");
    const TestRace tried = race(add + "events.onRaceStart(function() race.riders()[1].setVoice('test_mod:nobody') end)");
    expectText(tried.error + (g_log.empty() ? "" : g_log[0]), "no mod has added a voice 'test_mod:nobody'", "an unknown voice");
}

void testRiderCharacters() {
    std::puts("Who somebody is:");
    TestRace race("content.addPaceStyle('test_mod:slow', { like = 'base:pace_0', throttle = 0.25 })\n"
                  "content.addDriveStyle('test_mod:careful', { like = 'base:drive_1', edge_margin = 3 })\n"
                  "content.changeDriveStyle('base:drive_0', { corner_grip = 0.5 })\n"
                  "content.addRider('test_mod:bo', { like = 'base:rider_0', name = 'Bo', gang = Gang.RUMBLERS, level = RaceLevel.LEVEL_3, pace_style = 'test_mod:slow' })\n"
                  "assert(content.paceStyle('test_mod:slow').throttle == 0.25 and content.driveStyle('base:drive_0').corner_grip == 0.5)\n"
                  "local bo = content.rider('test_mod:bo')\n"
                  "assert(bo.name == 'Bo' and bo.second_name == 'Bo' and bo.gang == Gang.RUMBLERS and bo.level == RaceLevel.LEVEL_3 and bo.drive_style == content.rider('base:rider_0').drive_style)\n"
                  "assert(#content.riders() == 5 and #content.paceStyles() == 3 and #content.driveStyles() == 3)");
    expectText(race.error, "", "riders and styles of a mod load");
    const RiderTables& tables = race.world.content.riders;
    expect(tables.drive_styles.find(*TextId::parse("test_mod:careful")) != nullptr && tables.drive_styles.find(*TextId::parse("test_mod:careful"))->edge_margin == 3, "addDriveStyle");
    expectWhileLoading("content.addRider('test_mod:x', {})", "name needs a text");
    expectWhileLoading("content.addRider('test_mod:x', { name = 'x', pace_style = 'base:x' })", "pace_style: there is no 'base:x'");
    expectWhileLoading("content.addPaceStyle('test_mod:x', { ahead_speed_range = 0 })", "must be from 0.01 to");
    expectWhileLoading("content.addPaceStyle('test_mod:x', { pack_length_min = 50, pack_length_max = 20 })", "less than pack_length_min");
    expectWhileLoading("content.addDriveStyle('test_mod:x', { stiffness = 1 })", "has no option 'stiffness'");
    expectInRace("local r = race.addRider({ profile = 'base:rider_1' }) assert(r.name() == content.rider('base:rider_1').name and r.profile() == 'base:rider_1' and "
                 "r.gang() == content.rider('base:rider_1').gang and r.styles().pace == content.rider('base:rider_1').pace_style)", "");
    expectInRace("race.addRider({ profile = 'base:x' })", "there is no rider 'base:x'");
    expectInRace("local r = race.riders()[1] assert(r.profile() == nil) r.setProfile('base:rider_0') r.setStyles({ pace = 'base:pace_1' }) "
                 "assert(r.profile() == 'base:rider_0' and r.styles().pace == 'base:pace_1' and r.styles().drive == content.rider('base:rider_0').drive_style)", "");
    expectInRace("race.riders()[1].setStyles({ pace = 'base:x' })", "there is no 'base:x'");
    expectInRace("local r = race.riders()[1] r.setControl(RiderControl.COMPUTER) assert(r.control() == RiderControl.COMPUTER) r.setControl(RiderControl.PLAYER)", "");
    expectInRace("race.riders()[1].setControl(1)", "needs a RiderControl, got number 1");
}

void testOrders() {
    std::puts("What riders are told to do:");
    expectInRace(R"(local r = race.riders()[1]
        local o = r.orders()
        assert(o.dodges and not o.offset and not o.speed and not o.most_speed and not o.controls and #o.hold + #o.never + #o.pressed == 0)
        r.setOrders({ offset = -2.5, dodges = false, speed = 20, hold = { RideButton.WHEELIE } })
        r.setOrders({ most_speed = 30, never = { RideButton.KICK, RideButton.PUNCH } })
        o = r.orders()
        assert(o.offset == -2.5 and not o.dodges and o.speed == 20 and o.most_speed == 30 and o.hold[1] == RideButton.WHEELIE and #o.never == 2)
        r.setOrders({ offset = false, dodges = true, speed = false, hold = false })
        o = r.orders()
        assert(not o.offset and o.dodges and not o.speed and o.most_speed == 30 and #o.hold == 0 and #o.never == 2)
        r.clearOrders()
        assert(not r.orders().most_speed and #r.orders().never == 0))", "");
    expectInRace(R"(local r = race.riders()[1]
        r.press(RideButton.KICK) r.press(RideButton.WHEELIE, 2)
        assert(#r.orders().pressed == 2)
        r.press(RideButton.PUNCH, 0.001)  -- however short, it is a press
        assert(#r.orders().pressed == 3)
        r.press(RideButton.PUNCH, 0)
        r.press(RideButton.WHEELIE, 0)
        assert(#r.orders().pressed == 1 and r.orders().pressed[1] == RideButton.KICK))", "");
    expectInRace(R"(local r = race.riders()[1]
        r.setControls({ steer = -0.5, pitch = 1, throttle = 1, buttons = { RideButton.BRAKE } })
        local c = r.orders().controls
        assert(c.steer == -0.5 and c.pitch == 1 and c.throttle == 1 and c.buttons[1] == RideButton.BRAKE)
        r.setControls({ steer = 0.02 })
        c = r.orders().controls
        assert(c.steer > 0 and c.pitch == 0 and c.throttle == 0 and #c.buttons == 0)
        r.setControls(nil)
        assert(not r.orders().controls and r.wants() == nil))", "");
    expectInRace("local r = race.riders()[1] pcall(r.setOrders, { speed = 5, offset = 'x' }) assert(not r.orders().speed)", "");  // all or nothing
    expectInRace("race.riders()[1].setOrders({ sped = 5 })", "has no option 'sped'");
    expectInRace("race.riders()[1].setOrders({ speed = 0 })", "speed must be from 0.1 to 500");
    expectInRace("race.riders()[1].setOrders({ offset = 0 / 0 })", "offset needs a number");
    expectInRace("race.riders()[1].setOrders({ hold = RideButton.KICK })", "hold needs a list such as");
    expectInRace("race.riders()[1].setOrders({ never = { 'KICK' } })", "needs a RideButton");
    expectInRace("race.riders()[1].press(5)", "rider.press needs a RideButton");
    expectInRace("race.riders()[1].press(RideButton.KICK, -1)", "seconds, got -1");
    expectInRace("race.riders()[1].press(RideButton.KICK, 1, 2)", "rider.press takes");
    expectInRace("race.riders()[1].setControls({ steer = 2 })", "steer must be from -1 to 1");
    expectInRace("race.riders()[1].setControls()", "rider.setControls takes 1 value");
}

void testFightStyles() {
    std::puts("How somebody fights:");
    TestRace race("content.addFightStyle('test_mod:calm', { like = content.fightStyles()[1], main_chance = 0, near_chance = 0.25 })\n"
                  "content.addRider('test_mod:bo', { like = 'base:rider_0', name = 'Bo', fight_style = 'test_mod:calm' })\n"
                  "local all = content.fightStyles()\n"
                  "content.changeFightStyle(all[1], { taunt_gap = 7 })\n"
                  "assert(all[#all] == 'test_mod:calm' and content.fightStyle('test_mod:calm').main_chance == 0 and content.fightStyle(all[1]).taunt_gap == 7)\n"
                  "assert(content.rider('test_mod:bo').fight_style == 'test_mod:calm')");
    expectText(race.error, "", "fight styles of a mod load");
    expectWhileLoading("content.addFightStyle('test_mod:x', { main_range = -1 })", "must be from 0 to");
    expectWhileLoading("content.addFightStyle('test_mod:x', { anger = 1 })", "has no option 'anger'");
}

void testMoments() {
    std::puts("Each at its time:");
    expectInRace("content.addBike('test_mod:x', { name_key = 'x' })", "only works while the mod loads");
    expectInRace("content.changeTrack('base:track_1', { name_key = 'y' })", "only works while the mod loads");
    expectInRace("events.onStep(function() end)", "only works while the mod loads");
    for (const char* call : {"race.addRider({ name = 'x' })", "race.riders()", "race.track()", "race.step()", "race.stepsPerSecond()", "race.change('base:track_1')",
                             "race.exit()", "sky.changeSun({ height = 1 })", "sky.weather()", "random.int(5)", "random.float(5)",
                             "shared.x = 1", "local x = shared.x"}) {
        expectWhileLoading(call, "only works during a race");
    }
    expectWhileLoading("assert(race.isRunning() == false)", "");
    Mod visual = makeMod("looks", "events.onStep(function() local r = race.riders()[1].name() sky.setWeather({ rain = 1 }) end)");
    visual.info.kind = ModKind::VISUAL;
    TestRace race(std::vector<Mod>{visual});
    race.scripts->onStep(race.world);
    expect(countLogged("sky.setWeather changes the race, and looks is a visual mod") == 1 && race.world.sky.weather == Weather{},
           "a visual mod can look but not change");
    visual.files["main.lua"] = "content.addBike('looks:x', { name_key = 'x' })";
    expectText(TestRace(std::vector<Mod>{visual}).error, "looks is a visual mod", "nor add bikes");
}

void testPeople() {
    const std::string bo = "local bo = race.addPerson({ x = 5, y = 7, z = 1, look = 3, heading = 90 }) ";
    const std::string rider = "local rider, other = race.riders()[2], race.riders()[1] ";
    expectInRace(bo + "local x, y, z = bo.position() assert(x == 5 and y == 7 and z >= 1 and #race.people() == 1 and race.people()[1] == bo)", "");
    expectInRace(bo + "assert(bo.look() == 3 and bo.isUpright() and bo:isInRace() and bo.speed() == 0 and bo.health() > 0) bo.setLook(21) assert(bo.look() == 21)", "");
    expectInRace(bo + "bo.stand() assert(bo.state() == PersonState.STANDING) bo.walk({ heading = 45 }) assert(bo.state() == PersonState.WALKING) bo.walk({ runs = true }) bo.stand(2)", "");
    expectInRace(bo + "bo.knockDown() assert(bo.state() == PersonState.DOWN and bo.health() == 0 and not bo.isUpright()) bo.knockDown({ x = 5, z = 3 })", "");
    expectInRace(bo + "bo.remove() assert(not bo.isInRace() and #race.people() == 0) bo.speed()", "person.speed: this person is no longer in the race");
    expectInRace(bo + "local al = race.addPerson({ x = 9, y = 7, stays = true }) local near = race.peopleNear({ x = 10, y = 7, z = 0 }, 10) assert(#near == 2 and near[1] == al and near[2] == bo) "
                      "assert(#race.peopleNear(al, 10) == 1 and #race.peopleNear({ x = 500, y = 0, z = 0 }, 10) == 0)", "");
    expectInRace("race.addPerson({ x = 5 })", "race.addPerson: y needs a number, got nil");
    expectInRace("race.addPerson({ x = 5, y = 0 / 0 })", "y needs a number");
    expectInRace("race.addPerson({ x = 5, y = 1e9 })", "must be from");
    expectInRace("race.addPerson({ x = 5, y = 5, walks = true, stays = true })", "only one of `walks`, `runs` and `stays`");
    expectInRace("race.peopleNear(5, 10)", "race.peopleNear");
    expectWhileLoading("race.addPerson({ x = 5, y = 5 })", "race.addPerson");

    expectInRace(rider + "local who, is_mods = rider.target() assert(who == nil and is_mods == false and rider.ownTarget() == nil) "
                         "rider.setTarget(other) who, is_mods = rider.target() assert(who == other and is_mods) rider:setTarget(false) assert(rider.target() == false) "
                         "rider:setTarget(nil) who, is_mods = rider.target() assert(who == nil and not is_mods)", "");
    expectInRace(bo + rider + "rider.setTarget(bo) assert(rider.target() == bo) rider.setTarget({ x = 1, y = 2, z = 3 }) assert(rider.target().y == 2)", "");
    expectInRace(rider + "rider.setTarget(rider)", "rider.setTarget takes 1 value, got 0");  // as with a colon
    expectInRace(rider + "rider:setTarget(rider)", "nobody can go for themselves");
    expectInRace(rider + "rider.setTarget()", "rider.setTarget takes 1 value, got 0");
    expectInRace(rider + "rider.setTarget(5)", "rider.setTarget");
    expectInRace(bo + rider + "bo.remove() rider.setTarget(bo)", "rider.setTarget");
    expectInRace(rider + "rider.nearestPerson({ ahead = -1 })", "must be from 0");
    expectInRace("for look = 1, 26 do local p = race.addPerson({ x = 0, y = 0, look = look }) assert(p.look() == look) p.setLook(27 - look) assert(p.look() == 27 - look) end", "");
    expectInRace("race.addPerson({ x = 0, y = 0, look = 27 })", "must be a whole number from 1 to 26");

    // A visual mod only looks.
    Mod visual = makeMod("looks", "events.onStep(function() local r = race.riders()[2] assert(r.target() == nil and #race.people() == 1) race.people()[1].remove() end) "
                                  "events.onPersonHit(function() race.riders()[2].setTarget(false) end)");
    visual.info.kind = ModKind::VISUAL;
    TestRace looks(std::vector<Mod>{visual});
    const PersonId watched = addPerson(looks.world, {}, 0, FIRST_PERSON_SKIN);
    looks.scripts->onStep(looks.world);
    looks.scripts->onPersonHit(looks.world, {.kind = RideEventKind::PERSON_RUN_OVER, .rider = looks.axle, .person = watched});
    expect(countLogged("person.remove changes the race, and looks is a visual mod") == 1 && countLogged("rider.setTarget changes the race, and looks is a visual mod") == 1 &&
               looks.world.people.size() == 1 && !looks.world.riders.find(looks.crank)->orders.has_target,
           "a visual mod can look at people but not change them");

    TestRace race("events.onRaceStart(function() race.addPerson({ x = 1, y = 1 }) end) events.onPersonHit(function(event) log('hit', event.kind, event.rider and event.rider.name(), event.person.look(), event.strength) end)");
    const PersonId person = race.world.people.idAt(0);
    race.scripts->onPersonHit(race.world, {.kind = RideEventKind::PERSON_RUN_OVER, .rider = race.axle, .person = person, .strength = 4});
    race.scripts->onPersonHit(race.world, {.kind = RideEventKind::PERSON_HIT_BY_VEHICLE, .person = person});
    expect(countLogged("hit RideEvent.PERSON_RUN_OVER Axle 1 4") == 1 && countLogged("hit RideEvent.PERSON_HIT_BY_VEHICLE nil 1 0") == 1, "events.onPersonHit");
}

void testShared() {
    std::puts("shared:");
    TestRace race({makeMod("one", "events.onRaceStart(function() shared.a = 2 shared.b = 'text' shared.c = true shared.d = 5 shared.d = nil end)"),
                   makeMod("two", "events.onRaceStart(function() assert(shared.a == nil and shared['one:a'] == 2 and shared['one:b'] == 'text' and shared['one:c'] == true)\n"
                                  "shared.a = shared['one:a'] + 1 shared['two:e'] = Gang.COPS end)")});
    expectText(g_log.empty() ? "" : g_log[0], "", "reading each other's");
    expect(sharedValue(race, "one:a") == SharedValue(2.0) && sharedValue(race, "one:b") == SharedValue("text") &&
               sharedValue(race, "one:c") == SharedValue(true) && sharedValue(race, "two:a") == SharedValue(3.0) &&
               sharedValue(race, "two:e") == SharedValue("Gang.COPS") && race.world.shared_values.size() == 5, "stored as mod:name, nil removes");
    expectInRace("shared['base:x'] = 1", "belongs to another mod");
    expectInRace("shared.Laps = 1", "shared needs a name of small letters");
    expectInRace("shared[1] = 1", "shared needs a name, got number 1");
    expectInRace("shared.x = {}", "shared.x can be true, false, a number, a text or nil, got table");
    expectInRace("shared.x = 1/0", "shared.x can be");
    expectInRace("shared.x = ('x'):rep(16385)", "16384 bytes");
    expectInRace("shared.x = '\\0'", "plain text");
}

void testRest() {
    std::puts("random, log, langText, require:");
    TestRace race("events.onStep(function() for i = 1, 1000 do local n = random.int(6) assert(n >= 1 and n <= 6 and math.type(n) == 'integer') seen = seen or {} seen[n] = true\n"
                  "local f = random.float(2.5) assert(f >= 0 and f <= 2.5) end assert(#seen == 6) end)");
    const std::uint32_t seed = race.world.random.seed;
    race.scripts->onStep(race.world);
    expect(g_log.empty() && race.world.random.seed != seed, "random.int and random.float come from the World");
    expectInRace("assert(random.int(1) == 1)", "");
    expectInRace("random.int(0)", "random.int needs a whole number from 1");
    expectInRace("random.int(2.5)", "random.int needs a whole number from 1");
    expectInRace("random.int()", "random.int takes 1 value, got 0");
    expectInRace("random.float('x')", "random.float needs the largest number, got 'x'");

    TestRace logging("log('laps', 3, nil, true, {}, Gang.COPS)");
    expect(countLogged("test_mod: laps 3 nil true table Gang.COPS") == 1, "log");
    TestRace long_line("log(('x'):rep(100000))");
    expect(g_log.size() == 1 && g_log[0].size() < 5000, "a long line is cut");

    std::vector<std::string> problems;
    addModLanguages({makeMod("words", "", {{"lang/en.json", "{ \"words.place\": \"Place {place} of {count}\" }"}})}, problems);
    expectWhileLoading("assert(langText('words.place', { place = 3, count = 14 }) == 'Place 3 of 14')", "");
    expectWhileLoading("assert(langText('words.unknown') == 'words.unknown')", "");
    expectWhileLoading("langText()", "langText takes a key");
    expectWhileLoading("langText(5)", "langText needs a key, got number 5");
    expectWhileLoading("langText('words.place', 5)", "got number 5");
    expectWhileLoading("langText('x', { a=1, b=1, c=1, d=1, e=1, f=1, g=1, h=1, i=1 })", "at most 8");
    std::thread([] { expectInRace("langText('words.place')", "every player has their own language"); }).join();

    TestRace files({makeMod("parts", "local a = require('ai/chase') assert(a.speed == 5 and require('ai/chase') == a and require('plain') == true and from_plain == 1)",
                            {{"ai/chase.lua", "return { speed = 5 }"}, {"plain.lua", "\xEF\xBB\xBF" "from_plain = (from_plain or 0) + 1"}})});
    expectText(files.error, "", "require");
    TestRace loop({makeMod("parts", "require('a')", {{"a.lua", "require('b')"}, {"b.lua", "require('a')"}})});
    expectText(loop.error, "parts/b.lua:1: require: 'a' needs itself", "files in a circle");
    TestRace wrong({makeMod("parts", "require('a')", {{"a.lua", "\n\nx = = 1"}})});
    expectText(wrong.error, "parts/a.lua:3: unexpected symbol", "a mistake in a second file");
    TestRace again({makeMod("parts", "local _, first = pcall(require, 'a') local _, second = pcall(require, 'a') assert(first == second and first:find('oops'))",
                            {{"a.lua", "oops()"}})});
    expectText(again.error, "", "the same error the second time");
    expectWhileLoading("require('nothing')", "test_mod has no file 'nothing.lua'");
}

void testBroken() {
    std::puts("Broken mods:");
    expectWhileLoading("\n\nlocal x = = 5", "test_mod/main.lua:3: unexpected symbol");
    expectWhileLoading("\nlocal bike\nbike.speed = 5", "test_mod/main.lua:3: attempt to index a nil value (local 'bike')");
    expectWhileLoading("\nrace.addRider({ name = 'x' })", "test_mod/main.lua:2: race.addRider only works");
    expectWhileLoading("content.addBiek()", "test_mod/main.lua:1: content has no 'addBiek'");
    expectWhileLoading("addBike()", "global 'addBike'");
    expectWhileLoading("error({})", "test_mod/main.lua:1: error() with a table");
    expectWhileLoading("while true do end", "test_mod/main.lua:1: ran too long");
    expectWhileLoading("local t = {} for i = 1, 1e9 do t[i] = ('x'):rep(10000) .. i end", "test_mod/main.lua:1: not enough memory");
    expectWhileLoading("events.onHit()", "events.onHit takes 1 value, got 0");
    expectWhileLoading("events.onHit(5)", "events.onHit needs a function, got number 5");
    expectWhileLoading("events.onHitt(print)", "events has no 'onHitt'");

    World world;
    world.content = madeUpContent();
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string error;
    expect(!scripts->load({makeMod("good", "content.addBike('good:x', { name_key = 'x' })"), makeMod("bad", "oops()")}, world, error) &&
               contains(error, "bad/main.lua:1:") && world.content.bikes.size() == 2, "a broken mod: nothing of any stays");
    scripts->onStep(world);
    expect(scripts->load({makeMod("good", "content.addBike('good:x', { name_key = 'x' })")}, world, error) && world.content.bikes.size() == 3,
           "the same scripts can load again");

    TestRace race({makeMod("a_bad", "local function inner() local x = nil; x.y = 1 end\nevents.onStep(function() inner() end)"),
                   makeMod("b_good", "events.onStep(function() shared.steps = (shared.steps or 0) + 1 end)")});
    for (int i = 0; i < 1000; i++) {
        race.scripts->onStep(race.world);
    }
    expect(sharedValue(race, "b_good:steps") == SharedValue(1000.0), "an error in one mod doesn't stop the next");
    expect(g_log.size() == 10 && countLogged("(failed here 512 times)") == 1, "1000 errors are 10 lines in the log");
    expect(contains(g_log[0], "a_bad/main.lua:1: attempt to index a nil value (local 'x')") && contains(g_log[0], "stack traceback") &&
               contains(g_log[0], "a_bad/main.lua:2: in function"), "with the calls that led to it");
    std::printf("      in the log:\n%s\n", g_log[0].c_str());
}

#if OR64_DEV_TOOLS
void testConsole() {
    std::puts("The console:");
    TestRace race("counter = 5 events.onStep(function() shared.laps = 1 end)");
    const auto type = [&race](const std::string& line, const std::string& wanted) {
        expectText(runScriptLine(*race.scripts, race.world, line), wanted, ("> " + line).c_str());
    };
    type("race.track()", "base:track_1");
    type("axle = race.riders()[1]", "");
    type("axle.addDamage(30)", "");
    type("axle.health()", "70");
    type("axle.setHealth(80) return axle.health()", "80");
    type("race.riders()", "{ rider Axle, rider Crank }");
    type("content.bike('base:starter')", "mass = 280.0");
    type("race.addRider({ name = 'Typed' })", "rider Typed");
    type("race.addRider(", "console:1:");
    type("race.addRidder()", "console:1: race has no 'addRidder'");
    type("sky.setWeather({ snow = 1 })", "");
    type("sky.weather().snow", "1");
    type("counter", "nil");  // a mod's own globals aren't the console's
    type("shared['test_mod:laps'] = 7", "");
    type("shared['test_mod:laps']", "7");
    type("shared.laps = 7", "a name such as 'my_mod:laps'");
    type("content.addBike('console:x', { name_key = 'x' })", "only works while the mod loads");
    type("while true do end", "ran too long");
    type("while true do end", "ran too long");
    type("while true do end", "ran too long");
    type("1 + 1, 'two'", "2  two");
    type("setmetatable({}, { __tostring = function() error('no') end })", "no");
    type("setmetatable({}, { __tostring = function() while true do end end })", "ran too long");
    type("events.onStep(function() shared['test_mod:typed'] = true end)", "");
    race.scripts->onStep(race.world);
    expect(sharedValue(race, "test_mod:typed") == SharedValue(true), "an event added by hand");
    type("race.change('base:track_7')", "");
    expect(applyRaceRequest(race.world), "the race changes after the line");
    type("race.track()", "base:track_7");
    type("axle.health()", "no longer in the race");
    type("race.exit()", "");
    expect(applyRaceRequest(race.world), "and ends");
    type("race.isRunning()", "false");
    World world;
    expectText(runScriptLine(*makeLuaScripts(), world, "1"), "no mods are loaded", "a line before anything is loaded");
}

// The time stops for whoever has finished or is out, not for police and riders beside the race, who never race.
void testRiderTime() {
    TestRace race("");
    race.world.race.phase = RacePhase::RACING;
    race.world.race.time = 12;
    Rider& rider = *race.world.riders.find(race.axle);
    rider.info.racing = false;
    expectText(runScriptLine(*race.scripts, race.world, "race.riders()[1].time()"), "12", "it runs on for one who doesn't race");
    rider.info.finished = true;
    rider.info.race_time = 1050;
    expectText(runScriptLine(*race.scripts, race.world, "race.riders()[1].time()"), "10.5", "and stops at the finish");
}

// Every function in the guide's table is there, and the other way round.
void testGuide() {
    std::ifstream file(OR64_MODDING_GUIDE);
    const std::string guide(std::istreambuf_iterator<char>(file), {});
    TestRace race("");
    race.world.vehicles.put({0, 1}, Vehicle{});
    race.world.content.things = std::make_shared<const RoadThings>(RoadThings{{}, {*TextId::parse("my_mod:cow")}});
    // The first example of "Mods that work together" as it is printed.
    const std::size_t example = guide.find("    local waiting, arrives");
    TestRace taxi(guide.substr(example, guide.find("\n\n", example) - example));
    std::set<std::string> listed;
    // What only ui.lua has is in a chapter of its own; ui_test looks at that.
    const std::size_t chapter = guide.find("## Every function");
    const std::size_t chapter_end = guide.find("\n## ", chapter);
    for (std::size_t at = guide.find("\n| `", chapter); at < chapter_end; at = guide.find("\n| `", at + 1)) {
        std::string name = guide.substr(at + 4, guide.find_first_of("(` =", at + 4) - at - 4);
        listed.insert(name);
        const std::string code = name.starts_with("rider.") ? "race.riders()[1]" + name.substr(5) : name.starts_with("person.") ? "race.addPerson({ x = 0, y = 0 })" + name.substr(6) : name.starts_with("vehicle.") ? "race.vehicles()[1]" + name.substr(7) : name.starts_with("object.") ? "race.addObject({ model = 'my_mod:cow', x = 0, y = 0 })" + name.substr(6) : name;
        if (name.starts_with("shared.")) {
            continue;
        }
        const std::string type = runScriptLine(*race.scripts, race.world, "type(" + code + ")");
        if (type != "function") {
            expectText(type, "function", name.c_str());
        }
    }
    std::printf("      %d names in the guide's table\n", static_cast<int>(listed.size()));
    // Every list of functions in the code: ORDER_RIDER_FUNCTIONS has a rider's, PERSON_FUNCTIONS a person's, all others modules'.
    for (const char* file : {"api", "objects", "orders", "people", "play", "police", "riders", "save", "tasks", "vehicles", "world"}) {
        std::ifstream source(std::format("{}/../src/mods/lua_{}.cpp", OR64_MODS_DIR, file));
        const std::string code(std::istreambuf_iterator<char>(source), {});
        expect(!code.empty(), "the code of the functions is there");
        constexpr std::string_view LIST = "_FUNCTIONS[] = {";
        for (std::size_t list = code.find(LIST); list != std::string::npos; list = code.find(LIST, list + 1)) {
            const std::string_view kind = std::string_view(code).substr(0, list);
            const std::string owner = kind.ends_with("RIDER") ? "rider." : kind.ends_with("PERSON") ? "person." : kind.ends_with("VEHICLE") ? "vehicle." : kind.ends_with("OBJECT") ? "object." : "";
            const std::size_t end = code.find("\n};", list);
            for (std::size_t at = code.find("{\"", list); at < end; at = code.find("{\"", at + 1)) {
                std::string name = code.substr(at + 2, code.find('"', at + 2) - at - 2);
                if (owner.empty()) {
                    const std::size_t second = code.find('"', at + name.size() + 3) + 1;
                    name += (name.empty() ? "" : ".") + code.substr(second, code.find('"', second) - second);
                }
                if (!listed.contains(owner + name)) {
                    expect(false, ("missing in the guide: " + owner + name).c_str());
                }
            }
        }
    }
    expect(listed.size() > 30, "docs/modding.md lists every function");

    // The guide's own script, as it is printed there but for the bike.
    const std::size_t start = guide.find("    content.addBike(");
    std::string script = guide.substr(start, guide.find("`main.lua` itself") - start);
    const std::string game_bike = "base:bike_dumoto_500";  // the test has another
    script.replace(script.find(game_bike), game_bike.size(), "base:starter");
    TestRace printed({makeMod("my_mod", script)});
    printed.scripts->onHit(printed.world, printed.axle, printed.crank);
    expectText(printed.error, "", "the guide's script loads");
    expect(printed.world.riders.size() == 3 && printed.health(printed.crank) == 95 && printed.world.sky.weather == Weather{.rain = 1} &&
               countLogged("Axle hit Crank") == 1, "and does what it says");
}
#endif

void testRiderValues() {
    std::puts("Values of riders, and riders beside the race:");
    const std::string first = "local rider = race.riders()[1] ";
    expectInRace(first + "rider.setValues({ grip = 0.5, damage_taken = 0 }) rider.setValues({ power = 2 }) local v = rider.values()\n"
                         "assert(v.grip == 0.5 and v.damage_taken == 0 and v.power == 2 and v.gravity == 1)", "");
    expectInRace(first + "rider.setValues({ grip = 0 })", "rider.setValues: grip must be from 0.05 to 10, got 0");
    expectInRace(first + "rider.setValues({ gravity = 0/0 })", "gravity");
    expectInRace(first + "rider.setValues({ damage_dealt = -1 })", "rider.setValues: damage_dealt must be from 0 to 1000, got -1");
    expectInRace(first + "rider.setValues({ nitro = 2 })", "rider.setValues has no option 'nitro'");
    expectInRace(first + "rider.setValues({ power = 'much' })", "rider.setValues: power needs a number, got 'much'");
    expectInRace(first + "rider.setValues()", "rider.setValues takes 1 value, got 0");
    expectInRace("race.addRider({ name = 'Bo', x = 1 })", "race.addRider: y");
    expectInRace("race.addRider({ name = 'Bo', heading = 1 })", "race.addRider: heading goes with `x` and `y`");
    expectInRace("race.addRider({ name = 'Bo', x = 1, y = 1, speed = 101 })", "race.addRider: speed must be from 0 to 100, got 101");
    expectInRace("race.addRider({ name = 'Bo', x = 1, y = 1/0 })", "race.addRider: y");
    expectInRace("race.addRider({ name = 'Bo', in_race = 1 })", "race.addRider: in_race needs true or false, got number 1");
    expectInRace("local bo = race.addRider({ name = 'Bo', in_race = false }) assert(bo.isBesideRace()) race.removeRider(bo) assert(not bo.isInRace())", "");
    expectInRace("race.removeRider(race.riders()[1])", "race.removeRider: Axle is a player, who can't be removed");
    expectInRace("race.removeRider('Crank')", "race.removeRider");
    expectInRace(first + "assert(not rider.finish() and not rider.bust() and not rider.putBack())", "");  // it hasn't begun
}

std::string fileText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void testSaving() {
    std::puts("What a mod saves:");
    const std::filesystem::path folder = "script_test_saves";
    std::filesystem::remove_all(folder);
    useModSaveFolder(folder);
    expectInRace("assert(save.get('wins') == nil and #save.keys() == 0)\n"
                 "save.set('wins', { Axle = 3, list = { 1, 2.5, 'three', { deep = true } }, none = {} }) save.set('flag', false) save.set('gone', 1) save.set('gone', nil)", "");
    expect(std::filesystem::exists(folder / "mod_test_mod.json"), "there is a file when the race is over");
    useModSaveFolder(folder);  // as when the program starts again
    expectInRace("local wins = save.get('wins') assert(wins.Axle == 3 and math.type(wins.Axle) == 'integer' and #wins.list == 4 and wins.list[2] == 2.5 and wins.list[4].deep and next(wins.none) == nil)\n"
                 "assert(save.get('flag') == false and save.get('gone') == nil and table.concat(save.keys(), ' ') == 'flag wins')\n"
                 "wins.Axle = 4 assert(save.get('wins').Axle == 3)", "");
    {
        const TestRace other(std::vector<Mod>{makeMod("other_mod", "events.onRaceStart(function() assert(save.get('flag') == nil) end)")});
        expect(g_log.empty(), "another mod doesn't see it");
    }
    expectInRace("save.set('../x', 1) assert(save.get('../x') == 1)", "");
    expect(!std::filesystem::exists(folder / "../x"), "a name is only a name, never a file");
    expectInRace("save.set('rider', race.riders()[1])", "save.set can't keep");
    expectInRace("save.set('f', function() end)", "save.set can keep true, false, numbers, texts and tables of these, got");
    expectInRace("save.set('n', 0/0)", "save.set can keep");
    expectInRace("save.set('t', { 1, nil, 3 })", "a table has either names or the numbers 1, 2, 3 ... without a gap");
    expectInRace("save.set('t', { 1, x = 2 })", "a table has either names or the numbers");
    expectInRace("local t = {} t.t = t save.set('t', t)", "save.set: at most 8 tables in one another");
    expectInRace("save.set('', 1)", "save.set: a name has 1 to 100 bytes of plain text");
    expectInRace("save.set(5, 1)", "save.set needs a name, got number 5");
    expectInRace("save.set('big', string.rep('x', 200000)) save.set('big2', string.rep('x', 100000))", "save.set: a mod can save 256 KB altogether");
    expectInRace("save.set('big', nil) assert(save.get('big2') == nil)", "");
    expectInRace("save.set('bytes', '\\255')", "bytes of plain text");
    expectWhileLoading("save.get('flag')", "save.get only works in an event");

    for (const char* const broken : {"{ \"flag\": tr", "[1, 2]", ""}) {
        useModSaveFolder(folder);
        std::ofstream(folder / "mod_test_mod.json", std::ios::binary) << broken;
        expectInRace("assert(save.get('flag') == nil) save.set('flag', 5)", "");
        expect(fileText(folder / "mod_test_mod.damaged.json") == broken && fileText(folder / "mod_test_mod.json").find('5') != std::string::npos,
               "a broken file is put aside, and a new one begins");
    }
    useModSaveFolder({});
    std::filesystem::remove_all(folder);
}

void testSameTwice() {
    std::puts("The same start gives the same race:");
    const std::string script = "local names = {} for i = 1, 50 do names['key' .. i] = i end\n"
                               "events.onStep(function()\n"
                               "  local riders = race.riders()\n"
                               "  if #riders < 60 then race.addRider({ name = 'R' .. random.int(1000) }) end\n"
                               "  for name, i in pairs(names) do riders[random.int(#riders)].addDamage(random.float(i / 100)) end\n"
                               "  table.sort(riders, function(a, b) return a.health() < b.health() end)\n"
                               "  riders[1].setHealth(100) shared.lowest = riders[2].name()\n"
                               "end)";
    const auto run = [&script] {
        TestRace race(script);
        for (int i = 0; i < 500; i++) {
            race.scripts->onStep(race.world);
        }
        std::string result = std::to_string(race.world.random.seed) + std::get<std::string>(sharedValue(race, "test_mod:lowest"));
        for (const auto [id, rider] : race.world.riders) {
            result += rider.name + std::to_string(healthOf(rider));
        }
        return result;
    };
    const std::string first = run();
    expect(first == run() && first == run() && g_log.empty(), "500 steps, three times");
}

void testExample() {
    std::puts("The example mod:");
    std::vector<std::string> problems;
    const std::vector<Mod> mods = orderMods(readMods(OR64_MODS_DIR, problems), problems);
    World world;
    world.content = madeUpContent();
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string error;
    forgetLog();
    expect(scripts->load(mods, world, error) && error.empty(), "loads with the base mod");
    expect(startRace(world, LONG_TRACK), "a race");
    const RiderId axle = addRider(world, "Axle", SPORT_BIKE, RiderControl::PLAYER);
    world.riders.find(axle)->machine.max_health = world.riders.find(axle)->machine.health = 100;
    scripts->onRaceStart(world);
    expect(world.riders.size() == 2, "it adds its rider");
    const RiderId knuckles = world.riders.idAt(1);
    expect(world.riders.find(knuckles)->bike.text() == "example_fast_fists:brawler", "on its bike");
    for (int i = 0; i < 3; i++) {
        scripts->onHit(world, knuckles, axle);
    }
    expect(healthOf(*world.riders.find(axle)) == 94 && world.riders.find(knuckles)->score == 30, "every hit is harder: 0 + 2 + 4");
    expect(world.shared_values[*TextId::parse("example_fast_fists:most_hits")] == SharedValue(3.0), "and shares the most hits");
    expect(countLogged("Knuckles leads with 3 hits") == 1 && g_log.size() == 3, "and logs it");
}

void measure() {
    std::puts("What a step costs, with 10 mods and 200 riders:");
    const auto time = [](const char* what, const std::string& script) {
        std::vector<Mod> mods;
        for (int i = 0; i < 10; i++) {
            mods.push_back(makeMod("mod_" + std::to_string(i), script));
        }
        TestRace race(mods);
        while (race.world.riders.size() < 200) {
            addRider(race.world, "Rider", *TextId::parse("base:starter"), RiderControl::COMPUTER);
        }
        constexpr int STEPS = 600;
        double slowest = 0;
        double all = 0;
        for (int i = 0; i < STEPS; i++) {
            const auto start = std::chrono::steady_clock::now();
            race.scripts->onStep(race.world);
            const double step = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            all += step;
            slowest = i > 0 ? std::max(slowest, step) : 0;
        }
        std::printf("      %-46s %7.1f us, slowest %7.1f us\n", what, all / STEPS, slowest);
        if (!g_log.empty()) {
            expect(false, g_log[0].c_str());
        }
    };
    time("an empty onStep", "events.onStep(function() end)");
    time("one shared value", "events.onStep(function() shared.steps = race.step() end)");
    time("each looks at every rider's health", "events.onStep(function() for _, r in ipairs(race.riders()) do local h = r.health() end end)");
    time("each looks at and hurts every rider", "events.onStep(function() for _, r in ipairs(race.riders()) do if r.health() > 0 then r.addDamage(0.001) end end end)");
}

}  // namespace

int main() {
    startTest();
    testRace();
    testRider();
    testTasks();
    testVehicles();
    testSky();
    testCues();
    testSignals();
    testContent();
    testAnimations();
    testAttachments();
    testRiderModels();
    testVoices();
    testRiderCharacters();
    testOrders();
    testFightStyles();
    testMoments();
    testPeople();
    testShared();
    testRest();
    testBroken();
#if OR64_DEV_TOOLS
    testConsole();
    testRiderTime();
    testGuide();
#endif
    testRiderValues();
    testSaving();
    testSameTwice();
    testExample();
    measure();
    return finishTest("script_test");
}
