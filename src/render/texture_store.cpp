#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>

#include "assets/blinking_pictures.hpp"
#include "debug/check.hpp"
#include "stores.hpp"

namespace {

constexpr std::uint32_t FIRST_CAPACITY = 1024;

std::uint32_t mipCount(std::uint32_t width, std::uint32_t height) {
    std::uint32_t count = 1;
    while ((width >> count) > 0 || (height >> count) > 0) {
        count++;
    }
    return count;
}

// How much of a picture is there, if an alpha times `gain` of at least a half counts.
float coveredPart(const std::uint8_t* pixels, std::uint32_t count, float gain) {
    std::uint32_t covered = 0;
    for (std::uint32_t i = 0; i < count; i++) {
        covered += static_cast<float>(pixels[i * 4 + 3]) * gain >= 127.5f ? 1 : 0;
    }
    return static_cast<float>(covered) / static_cast<float>(count);
}

// Halves a picture. Colours count by their alpha, so that the colour of what isn't there doesn't show.
void halve(const std::uint8_t* from, std::uint32_t from_width, std::uint32_t from_height, std::uint8_t* to, std::uint32_t width,
           std::uint32_t height) {
    for (std::uint32_t y = 0; y < height; y++) {
        const std::uint32_t first_y = y * from_height / height;
        const std::uint32_t end_y = std::max(first_y + 1, ((y + 1) * from_height + height - 1) / height);
        for (std::uint32_t x = 0; x < width; x++) {
            const std::uint32_t first_x = x * from_width / width;
            const std::uint32_t end_x = std::max(first_x + 1, ((x + 1) * from_width + width - 1) / width);
            std::uint32_t color[3] = {};
            std::uint32_t plain[3] = {};
            std::uint32_t alpha = 0;
            const std::uint32_t count = (end_x - first_x) * (end_y - first_y);
            for (std::uint32_t py = first_y; py < end_y; py++) {
                for (std::uint32_t px = first_x; px < end_x; px++) {
                    const std::uint8_t* const pixel = from + (std::size_t(py) * from_width + px) * 4;
                    for (int i = 0; i < 3; i++) {
                        color[i] += pixel[i] * pixel[3];
                        plain[i] += pixel[i];
                    }
                    alpha += pixel[3];
                }
            }
            std::uint8_t* const pixel = to + (std::size_t(y) * width + x) * 4;
            for (int i = 0; i < 3; i++) {
                pixel[i] = static_cast<std::uint8_t>(alpha > 0 ? (color[i] + alpha / 2) / alpha : (plain[i] + count / 2) / count);
            }
            pixel[3] = static_cast<std::uint8_t>((alpha + count / 2) / count);
        }
    }
}

// The texture and its smaller versions: all frames in full size, then all in half size, and so on.
std::vector<std::byte> withMips(const Texture& texture, std::uint32_t mips) {
    const auto frames = static_cast<std::uint32_t>(texture.frame_count);
    std::vector<std::vector<std::uint8_t>> levels = {texture.pixels};
    std::uint32_t width = texture.width;
    std::uint32_t height = texture.height;
    for (std::uint32_t mip = 1; mip < mips; mip++) {
        const std::uint32_t half_width = std::max(width / 2, 1u);
        const std::uint32_t half_height = std::max(height / 2, 1u);
        const std::size_t bytes = std::size_t(4) * half_width * half_height;
        std::vector<std::uint8_t> level(bytes * frames);
        for (std::uint32_t frame = 0; frame < frames; frame++) {
            halve(levels.back().data() + std::size_t(4) * width * height * frame, width, height, level.data() + bytes * frame, half_width,
                  half_height);
        }
        levels.push_back(std::move(level));
        width = half_width;
        height = half_height;
    }
    if (texture.draw_mode == DrawMode::CUT_OUT) {
        // Fences and leaves would get thinner with the distance and vanish: keep the part that is there.
        for (std::uint32_t frame = 0; frame < frames; frame++) {
            const std::uint32_t full_count = std::uint32_t(texture.width) * texture.height;
            const float wanted = coveredPart(texture.pixels.data() + texture.frameBytes() * frame, full_count, 1);
            for (std::size_t mip = 1; mip < levels.size(); mip++) {
                const auto count = static_cast<std::uint32_t>(levels[mip].size() / 4 / frames);
                std::uint8_t* const pixels = levels[mip].data() + std::size_t(4) * count * frame;
                float low = 0;
                float high = 8;
                for (int step = 0; step < 10; step++) {
                    const float gain = (low + high) / 2;
                    (coveredPart(pixels, count, gain) < wanted ? low : high) = gain;
                }
                for (std::uint32_t i = 0; i < count; i++) {
                    pixels[i * 4 + 3] = static_cast<std::uint8_t>(std::min(static_cast<float>(pixels[i * 4 + 3]) * high, 255.0f));
                }
            }
        }
    }
    std::vector<std::byte> all;
    for (const std::vector<std::uint8_t>& level : levels) {
        const std::span<const std::byte> bytes = std::as_bytes(std::span(level));
        all.insert(all.end(), bytes.begin(), bytes.end());
    }
    return all;
}

}  // namespace

std::uint32_t packColor(const Rgba& color) {
    const auto byte = [](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(color.red) | byte(color.green) << 8 | byte(color.blue) << 16 | byte(color.alpha) << 24;
}

TextureStore::TextureStore(Gpu& gpu, Uploader& uploader)
    : m_gpu(gpu), m_uploader(uploader),
      m_list(gpu, uploader, "texture list", sizeof(GpuTexture), FIRST_CAPACITY, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT),
      m_set_list(gpu, uploader, "texture sets", sizeof(std::uint32_t), FIRST_CAPACITY, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
    const VkDescriptorSetLayoutBinding bindings[2] = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLER, SAMPLER_COUNT, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, m_gpu.max_textures, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    const VkDescriptorBindingFlags flags[2] = {
        0,
        VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT |
            VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT,
    };
    const VkDescriptorSetLayoutBindingFlagsCreateInfo flags_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
        .bindingCount = 2,
        .pBindingFlags = flags,
    };
    const VkDescriptorSetLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext = &flags_info,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
        .bindingCount = 2,
        .pBindings = bindings,
    };
    require(m_gpu.vk.CreateDescriptorSetLayout(m_gpu.device, &info, nullptr, &m_layout), "CreateDescriptorSetLayout");
    makeSamplers();
    makeDescriptors(FIRST_CAPACITY);

    Texture white;
    white.width = white.height = 1;
    white.pixels = {255, 255, 255, 255};
    const TextureId id = add(white, "no texture");
    CHECK(numberOf(id) == NO_TEXTURE, "the white pixel must be the first texture");
}

TextureStore::~TextureStore() {
    for (const auto [id, entry] : m_textures) {
        m_gpu.destroy(entry.image);
    }
    for (const VkSampler sampler : m_samplers) {
        m_gpu.vk.DestroySampler(m_gpu.device, sampler, nullptr);
    }
    m_gpu.vk.DestroyDescriptorPool(m_gpu.device, m_pool, nullptr);
    m_gpu.vk.DestroyDescriptorSetLayout(m_gpu.device, m_layout, nullptr);
}

void TextureStore::makeSamplers() {
    // The shaders count on this order: 1 is smooth, 2 repeats, 4 has smaller versions.
    for (int i = 0; i < SAMPLER_COUNT; i++) {
        const bool is_smooth = (i & 1) != 0;
        const bool has_mips = (i & 4) != 0;
        const float anisotropy = std::min(static_cast<float>(m_anisotropy), m_gpu.properties.limits.maxSamplerAnisotropy);
        const VkSamplerAddressMode edges = (i & 2) != 0 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        const VkSamplerCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter = is_smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
            .minFilter = is_smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
            .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU = edges,
            .addressModeV = edges,
            .addressModeW = edges,
            .anisotropyEnable = is_smooth && has_mips && anisotropy > 1,
            .maxAnisotropy = std::max(anisotropy, 1.0f),
            .maxLod = has_mips ? VK_LOD_CLAMP_NONE : 0,
        };
        require(m_gpu.vk.CreateSampler(m_gpu.device, &info, nullptr, &m_samplers[i]), "CreateSampler");
        m_gpu.setName(VK_OBJECT_TYPE_SAMPLER, m_samplers[i], "sampler " + std::to_string(i));
    }
}

// A new set, as an old one can't get longer. The old one goes away when no frame uses it any more.
void TextureStore::makeDescriptors(std::uint32_t capacity) {
    if (m_pool != VK_NULL_HANDLE) {
        m_gpu.retire([&gpu = m_gpu, pool = m_pool] { gpu.vk.DestroyDescriptorPool(gpu.device, pool, nullptr); });
        m_pool = VK_NULL_HANDLE;
    }
    m_capacity = std::min(capacity, m_gpu.max_textures);
    const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLER, SAMPLER_COUNT}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, m_capacity}};
    const VkDescriptorPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
        .maxSets = 1,
        .poolSizeCount = 2,
        .pPoolSizes = sizes,
    };
    require(m_gpu.vk.CreateDescriptorPool(m_gpu.device, &pool_info, nullptr, &m_pool), "CreateDescriptorPool");
    const VkDescriptorSetVariableDescriptorCountAllocateInfo count_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO,
        .descriptorSetCount = 1,
        .pDescriptorCounts = &m_capacity,
    };
    const VkDescriptorSetAllocateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .pNext = &count_info,
        .descriptorPool = m_pool,
        .descriptorSetCount = 1,
        .pSetLayouts = &m_layout,
    };
    require(m_gpu.vk.AllocateDescriptorSets(m_gpu.device, &set_info, &m_descriptors), "AllocateDescriptorSets");
    m_gpu.setName(VK_OBJECT_TYPE_DESCRIPTOR_SET, m_descriptors, "all textures");

    std::array<VkDescriptorImageInfo, SAMPLER_COUNT> sampler_infos{};
    for (int i = 0; i < SAMPLER_COUNT; i++) {
        sampler_infos[i].sampler = m_samplers[i];
    }
    const VkWriteDescriptorSet write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_descriptors,
        .dstBinding = 0,
        .descriptorCount = SAMPLER_COUNT,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
        .pImageInfo = sampler_infos.data(),
    };
    m_gpu.vk.UpdateDescriptorSets(m_gpu.device, 1, &write, 0, nullptr);
    for (std::uint32_t number = 0; number < m_views.size(); number++) {
        if (m_views[number] != VK_NULL_HANDLE) {
            writeDescriptor(number, m_views[number]);
        }
    }
}

void TextureStore::writeDescriptor(std::uint32_t number, VkImageView view) {
    const VkDescriptorImageInfo info = {VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = m_descriptors,
        .dstBinding = 1,
        .dstArrayElement = number,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        .pImageInfo = &info,
    };
    m_gpu.vk.UpdateDescriptorSets(m_gpu.device, 1, &write, 0, nullptr);
}

std::uint32_t TextureStore::addToList(const GpuTexture& info, VkImageView view) {
    const std::uint32_t number = m_list.add(std::span<const GpuTexture>(&info, 1));
    if (number >= m_gpu.max_textures) {
        m_list.remove(number, 1);
        throw VulkanError(VK_ERROR_TOO_MANY_OBJECTS, "more textures than the card can have");
    }
    if (number >= m_views.size()) {
        m_views.resize(number + 1);
    }
    m_views[number] = view;
    if (number >= m_capacity) {
        makeDescriptors(std::max(m_capacity * 2, number + 1));
    } else {
        writeDescriptor(number, view);
    }
    return number;
}

std::uint32_t TextureStore::addView(VkImageView view, std::uint32_t width, std::uint32_t height) {
    GpuTexture info = {};
    info.width = width;
    info.height = height;
    info.frame_count = 1;
    return addToList(info, view);
}

void TextureStore::removeView(std::uint32_t number) {
    m_list.remove(number, 1);
    // A model that still names it gets the white pixel, until something new has this number.
    m_gpu.retire([this, number] {
        m_views[number] = m_views[NO_TEXTURE];
        writeDescriptor(number, m_views[number]);
    });
}

TextureId TextureStore::add(const Texture& texture, std::string_view name) {
    const auto largest = static_cast<int>(m_gpu.properties.limits.maxImageDimension2D);
    const auto most_frames = static_cast<int>(m_gpu.properties.limits.maxImageArrayLayers);
    if (texture.width < 1 || texture.height < 1 || texture.width > largest || texture.height > largest || texture.frame_count < 1 ||
        texture.frame_count > most_frames || texture.pixels.size() != texture.frameBytes() * texture.frame_count) {
        LOG_ERROR("render", "texture {} can't be used: {}x{}, {} pictures, {} bytes", name, texture.width, texture.height,
                  texture.frame_count, texture.pixels.size());
        return {};
    }
    const std::optional<Texture> with_dark = texture.frame_count < most_frames ? withDarkFrame(texture) : std::nullopt;
    ImageInfo info;
    info.width = texture.width;
    info.height = texture.height;
    info.mips = mipCount(info.width, info.height);
    info.layers = with_dark ? with_dark->frame_count : texture.frame_count;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    RenderTexture entry;
    entry.draw_mode = texture.draw_mode;
    entry.image = m_gpu.createImage(info, "texture " + std::string(name));
    try {
        m_uploader.fillImage(entry.image, withMips(with_dark ? *with_dark : texture, info.mips));
        GpuTexture listed = {};
        listed.width = info.width;
        listed.height = info.height;
        listed.frame_count = static_cast<std::uint32_t>(texture.frame_count);
        listed.dark_frame = with_dark ? static_cast<std::uint32_t>(texture.frame_count) : 0;
        listed.frame_ms = static_cast<std::uint32_t>(std::max(std::lround(texture.frame_seconds * 1000), 1l));
        listed.flags = texture.repeats ? TEXTURE_REPEATS : 0;
        entry.number = addToList(listed, entry.image.view);
    } catch (...) {
        m_gpu.retire([&gpu = m_gpu, image = entry.image] { gpu.destroy(image); });
        throw;
    }
    return m_textures.add(entry);
}

void TextureStore::remove(TextureId id) {
    if (const RenderTexture* const texture = m_textures.find(id)) {
        removeView(texture->number);
        m_gpu.retire([&gpu = m_gpu, image = texture->image] { gpu.destroy(image); });
        m_textures.remove(id);
    }
}

std::uint32_t TextureStore::numberOf(TextureId id) const {
    const RenderTexture* const texture = m_textures.find(id);
    return texture != nullptr ? texture->number : NO_TEXTURE;
}

DrawMode TextureStore::drawModeOf(TextureId id) const {
    const RenderTexture* const texture = m_textures.find(id);
    return texture != nullptr ? texture->draw_mode : DrawMode::SOLID;
}

TextureSetId TextureStore::addSet(std::span<const TextureId> textures) {
    std::vector<std::uint32_t> numbers;
    for (const TextureId id : textures) {
        numbers.push_back(numberOf(id));
    }
    RenderTextureSet set;
    set.count = static_cast<std::uint32_t>(numbers.size());
    set.first = m_set_list.add(std::span<const std::uint32_t>(numbers));
    return m_sets.add(set);
}

void TextureStore::removeSet(TextureSetId id) {
    if (const RenderTextureSet* const set = m_sets.find(id)) {
        m_set_list.remove(set->first, set->count);
        m_sets.remove(id);
    }
}

void TextureStore::setAnisotropy(int anisotropy) {
    if (anisotropy == m_anisotropy) {
        return;
    }
    m_anisotropy = anisotropy;
    m_gpu.retire([&gpu = m_gpu, samplers = m_samplers] {
        for (const VkSampler sampler : samplers) {
            gpu.vk.DestroySampler(gpu.device, sampler, nullptr);
        }
    });
    makeSamplers();
    makeDescriptors(m_capacity);
}
