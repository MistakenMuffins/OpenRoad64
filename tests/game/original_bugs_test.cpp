// The switches of the original's bugs: their names, their defaults and the way they are sent.
#include "game/original_bugs.hpp"

#include "../check_test.hpp"
#include "game/world.hpp"

int main() {
    expect(settingName(OriginalBug::REAR_GROUND_TEST) == "rear_ground_test", "the name in the settings");
    bool all_are_found = true;
    bool scopes_are_apart = true;
    const OriginalBugs in_race = OriginalBugs::defaults(BugScope::IN_RACE);
    const OriginalBugs look_only = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
        all_are_found = all_are_found && findBug(settingName(info.bug)) == info.bug;
        const bool is_in_race = info.scope == BugScope::IN_RACE;
        scopes_are_apart = scopes_are_apart && in_race.has(info.bug) == is_in_race && (!is_in_race || !look_only.has(info.bug));
    }
    expect(all_are_found, "every bug is found by its name");
    expect(!findBug("no_such_bug") && !findBug(""), "and nothing by another");
    expect(scopes_are_apart, "all bugs that change the race are on, and only those are in its set");
    expect(!look_only.has(OriginalBug::POLICE_LIGHTS_FROZEN), "the police lights blink");
    expect(World().bugs == in_race, "a new race is like the original");

    OriginalBugs chosen = in_race;
    chosen.set(OriginalBug::REAR_GROUND_TEST, false);
    expect(chosen != in_race && !chosen.has(OriginalBug::REAR_GROUND_TEST) && chosen.has(OriginalBug::LONG_SLIDE_AFTER_RESET), "each is switched alone");
    expect(OriginalBugs::fromBits(chosen.bits(), BugScope::IN_RACE) == chosen, "bits bring the same set to another PC");
    expect(OriginalBugs::fromBits(~0ull, BugScope::IN_RACE) == in_race, "bits that mean nothing here are dropped");
    return finishTest("original_bugs_test");
}
