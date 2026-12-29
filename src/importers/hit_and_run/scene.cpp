#include "scene.hpp"

#include <algorithm>
#include <cctype>

#include "importers/pictures.hpp"

using namespace p3d;

namespace {

// With small letters, and without what programs trip over.
std::string plainName(const std::string& name) {
    std::string plain;
    for (const char c : name.substr(0, name.rfind('.'))) {
        const auto letter = static_cast<unsigned char>(c);
        plain.push_back(std::isalnum(letter) ? static_cast<char>(std::tolower(letter)) : '_');
    }
    return plain;
}

// The first and largest picture of a texture. Empty if there is none that can be read.
std::string pngOf(const Chunk& texture) {
    const Chunk* const picture = texture.find(TEXTURE_PICTURE);
    const Chunk* const data = picture != nullptr ? picture->find(TEXTURE_DATA) : nullptr;
    if (data == nullptr) {
        return "";
    }
    Reader reader(data->data);
    const Bytes file = reader.take(reader.u32());
    if (file.size() > 4 && file[0] == 0x89 && file[1] == 'P') {
        return {file.begin(), file.end()};
    }
    const std::optional<Picture> read = readDds(file);
    return read ? writePng(*read) : "";
}

}  // namespace

std::string SceneLooks::nameFor(const std::string& picture, const std::string& png) {
    const std::string plain = plainName(picture);
    for (int number = 1;; number++) {
        const std::string name = number == 1 ? plain : plain + "_" + std::to_string(number);
        const auto [known, is_new] = m_names.try_emplace(name, png);
        if (is_new || known->second == png) {
            return name;
        }
    }
}

void SceneLooks::add(const File& file, std::size_t file_number) {
    for (const Chunk& chunk : file.chunks()) {
        if (chunk.kind == TEXTURE) {
            Reader reader(chunk.data);
            const std::string name = reader.name();
            if (std::string png = pngOf(chunk); !png.empty() && !m_pictures[name].contains(file_number)) {
                m_pictures[name][file_number] = {nameFor(name, png), png};
            }
        } else if (chunk.kind == SHADER) {
            Reader reader(chunk.data);
            const std::string name = reader.name();
            Shader shader;
            for (const Chunk& entry : chunk.parts) {
                Reader values(entry.data);
                if (entry.kind != SHADER_TEXTURE && entry.kind != SHADER_NUMBER) {
                    continue;
                }
                const Bytes letters = values.take(4);
                const std::string key(letters.begin(), std::ranges::find(letters, 0));
                if (entry.kind == SHADER_TEXTURE) {
                    if (key == "TEX") {
                        shader.picture = values.name();
                    }
                } else if (key == "BLMD") {
                    shader.blending = values.u32();
                } else if (key == "ATST") {
                    shader.cuts_out = values.u32();
                } else if (key == "2SID") {
                    shader.has_back = values.u32();
                }
            }
            m_shaders[name][file_number] = shader;
        }
    }
}

template <typename T>
const T* SceneLooks::findIn(const ByFile<T>& all, const std::string& name, std::size_t file_number) {
    const auto named = all.find(name);
    if (named == all.end() || named->second.empty()) {
        return nullptr;
    }
    const auto own = named->second.find(file_number);
    return own != named->second.end() ? &own->second : &named->second.begin()->second;
}

std::optional<GlbMaterial> SceneLooks::materialOf(const std::string& name, std::size_t file_number, GlbWriter& glb) const {
    const Shader* const shader = findIn(m_shaders, name, file_number);
    if (shader == nullptr) {
        return GlbMaterial{plainName(name), "", GlbAlpha::SOLID, false};
    }
    if (shader->blending > 1) {
        return std::nullopt;
    }
    GlbMaterial material;
    material.alpha = shader->blending == 1 ? GlbAlpha::SEE_THROUGH : shader->cuts_out != 0 ? GlbAlpha::CUT_OUT : GlbAlpha::SOLID;
    material.has_back = shader->has_back != 0;
    if (const Look* const look = findIn(m_pictures, shader->picture, file_number)) {
        material.picture = look->name;
        if (!glb.hasPicture(look->name)) {
            glb.addPicture(look->name, look->png);
        }
    }
    material.name = material.picture.empty() ? plainName(name) : material.picture;
    return material;
}

void addMesh(GlbWriter& glb, const SceneLooks& looks, std::size_t file_number, const Chunk& mesh, const Matrix& place) {
    const bool is_turned = !place.isMirrored();  // see above: of the two mirrorings only one is left
    for (const MeshPart& part : readMesh(mesh)) {
        const std::optional<GlbMaterial> material = part.triangles.empty() ? std::nullopt : looks.materialOf(part.shader, file_number, glb);
        if (!material) {
            continue;
        }
        const auto cornerOf = [&](std::uint32_t number) {
            const Corner& corner = part.corners[number];
            return GlbCorner{toGlb(place.place(corner.place)), corner.u, 1 - corner.v, corner.color};
        };
        for (const auto& [a, b, c] : part.triangles) {
            glb.addTriangle(*material, {cornerOf(a), cornerOf(is_turned ? c : b), cornerOf(is_turned ? b : c)});
        }
    }
}

std::vector<PlacedMesh> meshesOf(const Chunk& composite, const std::vector<Chunk>& chunks) {
    Reader names(composite.data);
    names.name();
    const std::string skeleton = names.name();
    std::vector<Matrix> joints;
    std::map<std::string, const Chunk*> meshes;
    for (const Chunk& chunk : chunks) {
        if (chunk.kind == MESH || chunk.kind == SKIN) {
            meshes.emplace(Reader(chunk.data).name(), &chunk);
        } else if (chunk.kind == SKELETON && joints.empty() && Reader(chunk.data).name() == skeleton) {
            for (const Chunk& joint : chunk.parts) {
                if (joint.kind != JOINT || joint.data.size() < 64) {
                    continue;
                }
                Reader reader(joint.data);
                reader.name();
                const std::uint32_t parent = reader.u32();
                Reader end(joint.data.last(64));
                const Matrix own = readMatrix(end);
                joints.push_back(parent < joints.size() ? own.then(joints[parent]) : own);
            }
        }
    }
    std::vector<PlacedMesh> placed;
    for (const Chunk& list : composite.parts) {
        for (const Chunk& entry : list.parts) {
            Reader reader(entry.data);
            const auto mesh = meshes.find(reader.name());
            if (mesh == meshes.end()) {
                continue;  // it only shines
            }
            // A skin is already where it belongs.
            const std::uint32_t joint = mesh->second->kind == MESH && reader.left() >= 8 ? (reader.u32(), reader.u32()) : 0xFFFFFFFF;
            placed.push_back({mesh->second, joint < joints.size() ? joints[joint] : Matrix()});
        }
    }
    return placed;
}
