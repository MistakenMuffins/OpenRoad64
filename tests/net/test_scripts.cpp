#include "test_scripts.hpp"

#include <sstream>

namespace {

class TestScripts : public RaceScripts {
public:
    explicit TestScripts(std::shared_ptr<ScriptPlan> plan) : m_plan(std::move(plan)) {}

    bool load(const std::vector<Mod>& mods, World& world, std::string& error) override {
        for (const Mod& mod : mods) {
            const auto rules = mod.files.find("rules.txt");
            std::istringstream lines(rules != mod.files.end() ? rules->second : "");
            std::string line;
            while (std::getline(lines, line)) {
                std::istringstream words(line);
                std::string kind, name;
                float torque = 0;
                words >> kind >> name >> torque;
                if (kind == "broken") {
                    error = mod.info.id + ": rules.txt: broken";
                    return false;
                }
                if (kind == "bike") {
                    BikeKind bike = world.content.bikes[0].value;
                    bike.name_key = name;
                    bike.tuning.bike.max_torque = torque;
                    world.content.bikes.add(textId(name), bike);
                } else if (kind == "track") {
                    world.content.tracks.add(textId(name), {name, world.content.tracks[0].value.path});
                }
            }
        }
        return true;
    }
    void onRaceStart(World&) override { m_plan->race_starts++; }
    void onStep(World& world) override {
        if (m_plan->on_step) {
            m_plan->on_step(world);
        }
    }
    void onHit(World& world, RiderId attacker, RiderId victim) override {
        m_plan->hits++;
        if (m_plan->on_hit) {
            m_plan->on_hit(world, attacker, victim);
        }
    }
    void onBlow(World&, const RideEvent&) override { m_plan->blows++; }
    void onPickup(World&, const RideEvent&) override { m_plan->pickups++; }
    void onPersonHit(World&, const RideEvent&) override { m_plan->people_hit++; }
    void onFinish(World&, RiderId) override { m_plan->finishes++; }
    void onZone(World&, const Zone&, const ZoneEvent&) override {}

private:
    std::shared_ptr<ScriptPlan> m_plan;
};

}  // namespace

TextId textId(const std::string& text) {
    return TextId::parse(text).value();
}

Mod testMod(const std::string& id, std::uint32_t version, const std::string& rules, ModKind kind) {
    Mod mod;
    mod.info.id = id;
    mod.info.version = version;
    mod.info.kind = kind;
    mod.name = id;
    mod.files["rules.txt"] = rules;
    return unpackMod(packMod(mod)).value();  // which works out size and hash
}

Mod baseMod() {
    return testMod("base", 1, "");
}

std::string filler(std::size_t bytes) {
    Random random{7};
    std::string text;
    text.reserve(bytes);
    while (text.size() < bytes) {
        text += static_cast<char>('a' + RR_randI(random, 26));
    }
    return text;
}

MakeScripts makeTestScripts(std::shared_ptr<ScriptPlan> plan) {
    return [plan = std::move(plan)] { return std::make_unique<TestScripts>(plan); };
}
