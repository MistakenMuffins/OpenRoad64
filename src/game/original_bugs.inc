// The original's bugs that a player can notice, each with its own switch. One line each:
//
//     ORIGINAL_BUG(name, scope, group, on by default)
//
// IN_RACE: changes the race, so the host decides for everyone (World::bugs). They are on by default,
//     and on always means: exactly like the original.
// LOOK_ONLY: changes only what one player sees or hears; everyone has their own setting.
//
// The group is the heading under which the settings show it: see BugGroup.
//
// The name in the settings and the language files follow from the constant: "rear_ground_test",
// `bugs.rear_ground_test` and `bugs.rear_ground_test.help`. Add new ones anywhere; the order doesn't
// matter to anyone, as only names are saved.

// When a bike's front end points up, nobody looks whether its rear end is in the ground: a bike that
// crashes tail first sinks in.
ORIGINAL_BUG(REAR_GROUND_TEST, IN_RACE, CRASHES, true)
// Once a bike was put back on the road, its tires can slide twice as long before they let go.
ORIGINAL_BUG(LONG_SLIDE_AFTER_RESET, IN_RACE, TIRES, true)
// When a bike hits the ground, that hardly slows it down or turns it: the friction doesn't grow with how
// hard it hits.
ORIGINAL_BUG(HITS_WITHOUT_FRICTION, IN_RACE, CRASHES, true)
// A standing bike can only be spun round to the left by a push, never to the right.
ORIGINAL_BUG(STANDING_SPIN_ONE_WAY, IN_RACE, CRASHES, true)
// On ground that tilts very much sideways a bike can lean only 56 degrees instead of 84.
ORIGINAL_BUG(STEEP_GROUND_LEAN, IN_RACE, TIRES, true)
// A wheel with a weapon in it is free again after half of the time.
ORIGINAL_BUG(JAMS_END_EARLY, IN_RACE, CRASHES, true)
// Whoever hits the end of a thick wall or of a house near its corner is pushed out sideways, and harder,
// instead of back the way he came.
ORIGINAL_BUG(WALL_ENDS_PUSH_SIDEWAYS, IN_RACE, WALLS, true)
// The edges of slanted walls are only felt once something is in them already.
ORIGINAL_BUG(LATE_TRIANGLE_EDGES, IN_RACE, WALLS, true)
// Whoever is put back on a really straight piece of road goes on at only 6.8 metres a second there, however fast
// his place in the race would let him.
ORIGINAL_BUG(SLOW_PUT_BACK_ON_STRAIGHTS, IN_RACE, RACE, true)
// A rider can be put back on the road right in front of another one who is coming.
ORIGINAL_BUG(PUT_BACK_BEFORE_OTHERS, IN_RACE, RACE, true)
// Whoever is put back on the road lands on the lowest ground at that place. On the big bridge that is the water, so nobody is
// put back there at all: after a crash you lie there until the place to go on is behind the bridge, up to a minute and more.
ORIGINAL_BUG(LONG_WAIT_ON_BRIDGE, IN_RACE, RACE, true)
// Alone against the computer's riders: those ahead of the player always wait for him or run away from him, also
// while he rides at the usual speed.
ORIGINAL_BUG(RUBBER_BAND_ALWAYS, IN_RACE, RACE, true)
// Who jams the front wheel of another bike isn't noted: if its rider crashes by that, somebody else gets the point,
// or nobody.
ORIGINAL_BUG(WHEEL_JAMS_BLAME_NOBODY, IN_RACE, RACE, true)
// Whoever is thrown at another rider and knocks him out gets the point for it, not the one who threw him.
ORIGINAL_BUG(CHAIN_POINT_TO_LAST, IN_RACE, RACE, true)
// Where everybody hits harder, as in tag, blows take more health, but don't push harder than usual.
ORIGINAL_BUG(STRONG_RACES_PUSH_AS_USUAL, IN_RACE, RACE, true)
// In deathmatch and tag the race only ends if somebody has exactly the winning score. Who gets two points at once
// can jump over it, and then it never ends.
ORIGINAL_BUG(EXACT_SCORE_ENDS_RACE, IN_RACE, RACE, true)
// The people at the finish of a ped hunt come with the first rider. If no player is near then, they are gone again before
// anybody has seen them.
ORIGINAL_BUG(FINISH_PEOPLE_COME_EARLY, IN_RACE, RACE, true)
// Now and then a police car is among the ordinary traffic that only drives along and is after nobody.
ORIGINAL_BUG(POLICE_CARS_JUST_DRIVE, IN_RACE, RACE, true)
// The hot dog truck never drives: each time it is its turn an ambulance comes instead, so there are twice as many of those.
ORIGINAL_BUG(NO_HOT_DOG_TRUCK, IN_RACE, RACE, true)
// A bike that stands on a vehicle with its front end doesn't feel how high the vehicle is there.
ORIGINAL_BUG(FRONT_END_SINKS_IN_VEHICLES, IN_RACE, CRASHES, true)
// Where the road leans to one side, a bike's weight is shared wrongly between its wheels: the front
// wheel gets too much or too little of it, and so more or less grip.
ORIGINAL_BUG(FRONT_LOAD_ON_SLOPES, IN_RACE, TIRES, true)
// When the sums for a sliding bike or a burnout go wrong, what should pull it down throws it up.
ORIGINAL_BUG(STRONG_PULL_BECOMES_PUSH, IN_RACE, TIRES, true)
// When only one wheel slides sideways, it can catch at any moment, on an even road too, and throw
// the bike over. Without this only where the surface changes.
ORIGINAL_BUG(SLIDES_CATCH_ANYWHERE, IN_RACE, TIRES, true)
// A bike that stands with its front wheel held is held more firmly than its sliding tire could.
ORIGINAL_BUG(STANDING_BRAKE_TOO_STRONG, IN_RACE, TIRES, true)
// Holding the brake and giving throttle on a bike that stands makes no burnout: it has to roll first.
ORIGINAL_BUG(NO_BURNOUT_FROM_STANDING, IN_RACE, TIRES, true)
// In a burnout the springs of a leaning bike also push it forward or back.
ORIGINAL_BUG(LEANING_BURNOUT_PUSH, IN_RACE, TIRES, true)
// In a burnout with a leaning bike, one part of the front wheel's sideways force points the wrong way.
ORIGINAL_BUG(LEANING_BURNOUT_SIDE_SIGN, IN_RACE, TIRES, true)
// In a burnout another part of it is missing, so the bike swings around its front wheel differently.
ORIGINAL_BUG(BURNOUT_SIDE_FORCE, IN_RACE, TIRES, true)
// Tires far over their limit still hold as at the limit.
ORIGINAL_BUG(OVERLOADED_TIRES_HOLD, IN_RACE, TIRES, true)
// A tire that slips a little doesn't make the bike turn wider.
ORIGINAL_BUG(SLIPPING_TIRES_TURN_LESS, IN_RACE, TIRES, true)
// A tire that slips also carries less weight, so the bike sinks in and springs up more.
ORIGINAL_BUG(SLIPPING_TIRES_CARRY_LESS, IN_RACE, TIRES, true)
// On sideways slopes a slide ends at the wrong lean: too early to one side, too late to the other.
ORIGINAL_BUG(SLIDE_END_ON_SLOPES, IN_RACE, TIRES, true)
// A rider who slides over the ground slides as on asphalt, also on grass and dirt.
ORIGINAL_BUG(RIDERS_SLIDE_AS_ON_ROAD, IN_RACE, CRASHES, true)
// A rider who lies on the ground is tipped over twice as hard instead of lying still.
ORIGINAL_BUG(RIDERS_PITCH_HARDER, IN_RACE, CRASHES, true)
// Whoever falls off a leaning or turned bike starts to spin another way than the bike did.
ORIGINAL_BUG(FALLING_CHANGES_SPIN, IN_RACE, CRASHES, true)
// In a race, police cars, police bikes and the ambulance only show the first picture of their
// flashing lights.
ORIGINAL_BUG(POLICE_LIGHTS_FROZEN, LOOK_ONLY, LOOKS, false)
// In a wheelie the rider sits as if both wheels were on the road: his pose for it never shows.
ORIGINAL_BUG(WHEELIE_POSE_MISSING, LOOK_ONLY, LOOKS, true)
// Below 10 metres a second and in the air the wheels don't turn, and the springs don't move them.
ORIGINAL_BUG(SLOW_WHEELS_STAND_STILL, LOOK_ONLY, LOOKS, true)
// On many bikes, most cruisers among them, the front wheel turns and springs like the rear one, and
// the rear one like the front one.
ORIGINAL_BUG(WHEELS_SWAPPED, LOOK_ONLY, LOOKS, true)
// After the finish, a rider who rolls on without a pose of his own jumps back to an old one when he
// comes nearer to the camera or goes further away.
ORIGINAL_BUG(OLD_POSE_AFTER_FINISH, LOOK_ONLY, LOOKS, true)
// A player who is the police has a place among the racers: 7/6, if there are six and all are ahead.
ORIGINAL_BUG(POLICE_HAVE_A_PLACE, LOOK_ONLY, LOOKS, true)
// In split screen everybody's wheels turn and riders move once more for each view: with two players
// three times as fast.
ORIGINAL_BUG(FAST_WHEELS_IN_SPLIT_SCREEN, LOOK_ONLY, LOOKS, true)
// In split screen the sky is stretched, and with four views each row shares the sky of one of them. Off by default: it looks
// broken when somebody else's turn spins your sky.
ORIGINAL_BUG(SHARED_SKY_IN_SPLIT_SCREEN, LOOK_ONLY, LOOKS, false)
// The sky moves a little less than the world when the camera looks up or down.
ORIGINAL_BUG(SLOW_SKY, LOOK_ONLY, LOOKS, true)
// Sparks, dust and clods of earth that fly off all swerve to the same side instead of spreading out.
ORIGINAL_BUG(SPARKS_TO_ONE_SIDE, LOOK_ONLY, LOOKS, true)
// A rider's shadow always lies the same way, however he is turned.
ORIGINAL_BUG(RIDER_SHADOW_NOT_TURNED, LOOK_ONLY, LOOKS, true)
// Where the camera is close to the bike because of a hill and has no room to go back, it jerks up.
ORIGINAL_BUG(CAMERA_RAISED_TWICE, LOOK_ONLY, CAMERA, true)
// Putting the camera back to normal in the pause menu leaves it looking too high or too low.
ORIGINAL_BUG(CAMERA_RESET_KEEPS_TILT, LOOK_ONLY, CAMERA, true)
// Whoever leaves the pause menu with the pause button while moving the camera has no music any more, until they pause again.
ORIGINAL_BUG(NO_MUSIC_AFTER_CAMERA, LOOK_ONLY, SOUND, true)
// On a split screen everybody hears only what is near the first player. Without this also what is near the others.
ORIGINAL_BUG(ONLY_FIRST_PLAYER_HEARS, LOOK_ONLY, SOUND, true)
// A rider's body that only falls lightly always makes the same quiet thud. Without this a harder fall is louder.
ORIGINAL_BUG(LIGHT_FALLS_EQUALLY_LOUD, LOOK_ONLY, SOUND, true)
// A blow that hits a house or a fence is only heard if the rider bumps into it as well.
ORIGINAL_BUG(SILENT_BLOWS_ON_THINGS, LOOK_ONLY, SOUND, true)
