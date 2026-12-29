#include "cars.hpp"

#include <algorithm>
#include <limits>

#include "scene.hpp"

using namespace p3d;

namespace {

const std::string FOLDER = "art/cars/", ENDING = ".p3d";
constexpr std::size_t MOST_MATERIALS = 16;  // of an ordinary model

}  // namespace

std::vector<std::string> carNames(const GameDisc& disc) {
    std::vector<std::string> names;
    for (const std::string& file : disc.filesIn(FOLDER)) {
        const std::string name = file.substr(FOLDER.size(), file.rfind('.') - FOLDER.size());
        // What they share, and the burnt wreck.
        if (file.ends_with(ENDING) && name != "common" && name != "huska") {
            names.push_back(name);
        }
    }
    return names;
}

std::optional<std::string> readCar(GameDisc& disc, const std::string& name) {
    const File file(disc.read(FOLDER + name + ENDING));
    const auto composite = std::ranges::find(file.chunks(), COMPOSITE, &Chunk::kind);
    if (composite == file.chunks().end()) {
        return std::nullopt;
    }
    std::vector<PlacedMesh> meshes = meshesOf(*composite, file.chunks());
    Vec3f low = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()}, high = RR_vec3Negate(low);
    for (const PlacedMesh& mesh : meshes) {
        for (const MeshPart& part : readMesh(*mesh.mesh)) {
            for (const Corner& corner : part.corners) {
                const Vec3f place = mesh.place.place(corner.place);
                low = {std::min(low.x, place.x), std::min(low.y, place.y), std::min(low.z, place.z)};
                high = {std::max(high.x, place.x), std::max(high.y, place.y), std::max(high.z, place.z)};
            }
        }
    }
    SceneLooks looks;
    looks.add(file, 0);
    GlbWriter glb(false);
    for (PlacedMesh& mesh : meshes) {
        std::array<float, 4>& move = mesh.place.rows[3];
        move[0] -= (low.x + high.x) / 2;
        move[1] -= low.y;
        move[2] -= (low.z + high.z) / 2;
        addMesh(glb, looks, 0, *mesh.mesh, mesh.place);
    }
    return glb.empty() || glb.materialCount() > MOST_MATERIALS ? std::nullopt : std::optional(glb.write(name));
}
