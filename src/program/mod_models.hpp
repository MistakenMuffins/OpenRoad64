// The models that a race's mods bring along, on the graphics card for as long as this is there: for the mods of this PC
// and for those that a host has sent.
#pragma once

#include <span>

#include "game/attachments.hpp"
#include "mods/mod.hpp"
#include "render/asset_upload.hpp"
#include "render/renderer.hpp"

class ModModels {
public:
    // Those that attachments need. What can't be used is left out, and the log says why. The renderer has to stay.
    ModModels(Renderer& renderer, std::span<const Mod> mods, const Attachments& attachments);
    ~ModModels();
    ModModels(const ModModels&) = delete;
    ModModels& operator=(const ModModels&) = delete;

    const ExtraModels& models() const { return m_models; }

private:
    void add(const TextId& id, std::span<const Mod> mods);

    Renderer& m_renderer;
    ExtraModels m_models;
    std::vector<TextureId> m_textures;
    std::size_t m_bytes = 0;
};
