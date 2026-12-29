// What the importers write is what the game reads.
#include <cmath>
#include <vector>

#include "../check_test.hpp"
#include "assets/glb.hpp"
#include "importers/glb_writer.hpp"
#include "importers/pictures.hpp"

namespace {

// 4 x 4 pixels, half of them red and half green.
std::vector<std::uint8_t> smallDds() {
    std::vector<std::uint8_t> file(128 + 8);
    std::copy_n("DDS ", 4, file.begin());
    file[12] = file[16] = 4;
    std::copy_n("DXT1", 4, file.begin() + 84);
    const std::uint8_t block[] = {0x00, 0xF8, 0xE0, 0x07, 0x00, 0x00, 0x55, 0x55};
    std::copy_n(block, 8, file.begin() + 128);
    return file;
}

}  // namespace

int main() {
    const std::optional<Picture> picture = readDds(smallDds());
    expect(picture && picture->width == 4 && picture->rgba[0] == 255 && picture->rgba[1] == 0 && picture->rgba[4 * 12 + 1] == 255, "a DDS picture is read");
    std::vector<std::uint8_t> cut = smallDds();
    cut.pop_back();
    expect(!readDds(cut), "one that ends too early isn't");
    const std::string png = picture ? writePng(*picture) : "";
    const std::optional<Picture> again = readPng({reinterpret_cast<const std::uint8_t*>(png.data()), png.size()});
    expect(again && again->rgba == picture->rgba, "as a PNG it stays the same");

    GlbWriter writer(true);
    writer.addPicture("half", png);
    const GlbCorner a = {{0, 0, 0}, 0, 0, {128, 64, 255, 255}}, b = {{2, 0, 0}, 1, 0, {}}, c = {{2, 0, 3}, 1, 1, {}}, d = {{0, 0, 3}, 0, 1, {}};
    const GlbMaterial road = {"road", "half", GlbAlpha::CUT_OUT, false};
    writer.addTriangle(road, {a, b, c});
    writer.addTriangle(road, {a, c, d});
    writer.addTriangle(road, {a, a, d});
    writer.addTriangle({"wall", "", GlbAlpha::SOLID, false}, {a, b, d});
    expect(writer.triangleCount() == 3 && writer.materialCount() == 2, "a triangle without an area is left out");

    std::string problem;
    const std::string file = writer.write("test");
    const std::optional<GlbModel> model = checkGlb(file, problem, {}, GROUND_LIMITS);
    expect(model.has_value(), problem.empty() ? "the game reads the file" : problem.c_str());
    if (model) {
        const DetailLevel& level = model->model.levels.front();
        expect(level.vertices.size() == 7 && level.indices.size() == 9, "the same corner is only there once");
        expect(model->materials == std::vector<std::string>{"road", "wall"}, "the materials keep their names");
        expect(std::abs(model->colors[0] - 128) <= 1 && std::abs(model->colors[1] - 64) <= 1, "the colors are as they were");
        const Vec3f& place = level.vertices[2].position;
        expect(place.x == 3 && place.y == 2 && place.z == 0, "its places are x ahead, y to the left, z up");
    }
    return finishTest("glb_writer_test");
}
