#include "assets.hpp"

#include <chrono>
#include <format>
#include <initializer_list>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "debug/log.hpp"
#include "rider_tables.hpp"
#include "model_pieces.hpp"

namespace {

// --- Where things are in the ROM ---

// The large files, by their start in the ROM.
constexpr std::int64_t RIDER_ANIMS_FILE = 0x162A00;
constexpr std::int64_t DECALS_FILE = 0x18B280;
constexpr std::int64_t ROADS_FILE = 0xAA4C0;
constexpr std::int64_t TRACKS_FILE = 0xB67C0;
constexpr std::int64_t WORLD_FILE = 0x18D380;
constexpr std::int64_t SKINS_FILE = 0xF6C440;
constexpr std::int64_t SPEEDOMETER_FILE = 0x101C300;
constexpr std::int64_t MODELS_FILE = 0x101D440;
constexpr std::int64_t SCENERY_FILE = 0x1265C40;
constexpr std::int64_t WEAPON_ANIMS_FILE = 0x12F77C0;
constexpr std::int64_t WEAPONS_FILE = 0x12FA240;
constexpr std::int64_t OBJECT_KINDS_FILE = 0x1303200;
constexpr std::int64_t PICKUPS_FILE = 0x1304DC0;
constexpr std::int64_t SPRITE_BANK = 0x1E08690;
constexpr std::int64_t SPRITE_DATA = 0x1E0A7B0;
constexpr std::int64_t SPRITE_DATA_END = 0x1F662B0;

// Medium, small, and the three sheets of the large one.
constexpr std::int64_t FONT_FILES[] = {0x1017080, 0x1018100, 0x1019180, 0x101A200, 0x101B280};
constexpr std::int64_t FONT_TEXTURE = 0x40;  // in each of them

// The bikes in the races, each in a file with three levels of detail: 10 sport bikes, 5 of the
// police, 3 special ones, 11 cruisers. Each file goes up to the next one.
constexpr std::int64_t BIKE_FILES[] = {
    0xB7900,  0xBCDC0,  0xC21C0,  0xC72C0,  0xCCA40,  0xD1B40,  0xD6FC0,  0xDC640,  0xE18C0,  0xE8240,
    0xEF140,  0xF5680,  0xFD2C0,  0x104F00, 0x10CFC0,
    0x1156C0, 0x11AF80, 0x122580,
    0x12A540, 0x12F980, 0x134E00, 0x13A2C0, 0x13F940, 0x1448C0, 0x149880, 0x14E8C0, 0x153740, 0x1586C0, 0x15D280,
    0x162A00,
};

// The numbers in asset_names.inc: the models of MODELS_FILE and the textures of WORLD_FILE have
// their original ones, from 0. The others start here.
constexpr int BIKES = 1000;
constexpr int BODIES = 1100;
constexpr int WEAPONS = 1200;
constexpr int DECALS = 1300;
constexpr int SPEEDOMETER = 1400;

constexpr int SKIN_TEXTURES = 1000;
constexpr int FONT_TEXTURES = 1300;
constexpr int MODEL_TEXTURES = 2000;  // in the order that the models bring them along

constexpr int WEAPON_ANIMS = 1000;

constexpr int MENU_RIDER_FIRST = 364;  // in MODELS_FILE
constexpr int MENU_RIDER_LAST = 369;
constexpr int PICTURES_PER_SKIN = 4;  // the last one is never used

// --- Lists of files (FileEntry in the decomp's bundle.h) ---

struct FileEntry {
    static constexpr std::int64_t SIZE = 12;

    std::int64_t start = 0;
    std::int64_t size = 0;

    FileEntry(RomBytes rom, std::int64_t list, int number) {
        const std::int64_t entry = list + number * SIZE;
        RomReader reader(rom, entry);
        start = entry + reader.s32();
        size = reader.s32();
    }
};

// Reads one number of a header.
std::uint16_t u16At(RomBytes rom, std::int64_t offset) { return RomReader(rom, offset).u16(); }
std::int32_t s32At(RomBytes rom, std::int64_t offset) { return RomReader(rom, offset).s32(); }

// Files with single objects: the count, then the list.
struct ObjectList {
    static constexpr std::int64_t COUNT = 0xC;
    static constexpr std::int64_t ENTRIES = 0x40;
};
// Files with animations.
struct AnimList {
    static constexpr std::int64_t COUNT = 0xC;
    static constexpr std::int64_t ENTRIES = 0x10;
};
// A bike's file: the distances up to which each level is shown, their count, then the list.
struct LevelList {
    static constexpr std::int64_t COUNT = 0x1C;
    static constexpr std::int64_t ENTRIES = 0x40;
};
struct SkinsHeader {
    static constexpr std::int64_t TEXTURE_COUNT = 0xC;
    static constexpr std::int64_t ENTRIES = 0x10;  // first the textures, then the bodies
};
struct WorldHeader {
    static constexpr std::int64_t CELL_SIZE = 0x10;
    static constexpr std::int64_t TEXTURE_COUNT = 0x14;
    static constexpr std::int64_t WIDTH = 0x17;
    static constexpr std::int64_t ENTRIES = 0x18;  // first the textures, then the cells
};
// For each cell the offset of its scenery from here, or 0.
constexpr std::int64_t SCENERY_LIST = 0x10;
// What a model starts with: where its tree is, in bytes for bikes, else in units of 8.
constexpr std::int64_t MODEL_TREE = 0xE;

constexpr int MAX_COUNT = 10'000;  // of anything; more means damaged data

int checkCount(int count) {
    if (count < 0 || count > MAX_COUNT) {
        throw DamagedData(std::format("a list of {} things", count));
    }
    return count;
}

// --- The conversion ---

class Converter {
public:
    explicit Converter(RomBytes rom) : m_rom(rom) {}

    Assets convert() {
        convertGround();
        convertSkins();
        convertFonts();
        convertPlainModels(MODELS_FILE, 0);
        convertBikes();
        convertBodies();
        convertPlainModels(WEAPONS_FILE, WEAPONS);
        convertPlainModels(DECALS_FILE, DECALS);
        convertPlainModels(SPEEDOMETER_FILE, SPEEDOMETER);
        convertSprites();
        convertFontGlyphs();
        convertWorld();
        convertTracks();
        convertAnimations(RIDER_ANIMS_FILE, 0, RIDER_BONE_COUNT);
        convertAnimations(WEAPON_ANIMS_FILE, WEAPON_ANIMS, WEAPON_BONE_COUNT);
        findAllJoints();
        convertTunings();
        for (const auto& [id, model] : m_assets.models) {
            m_assets.model_boxes.emplace(id, ModelBox{model.lowest, model.highest});
            m_assets.model_pieces.emplace(id, findPieces(model.levels.front()).all);
        }
        addOtherKinds();
        return std::move(m_assets);
    }

private:
    // So that scripts can put every model of the game into a race. As large as it is at rest.
    void addOtherKinds() {
        std::vector<ObjectKind>& kinds = m_assets.world.object_kinds;
        std::set<TextId> known;
        std::ranges::transform(kinds, std::inserter(known, known.end()), &ObjectKind::model);
        const auto centimetres = [](float metres) { return std::max(static_cast<int>(std::lround(metres * 100)), 1); };
        for (const auto& [id, box] : m_assets.model_boxes) {
            if (known.contains(id)) {
                continue;
            }
            const Vec3f &low = box.lowest, &high = box.highest;
            ObjectKind& kind = kinds.emplace_back();
            kind.model = id;
            kind.is_box = kind.only_moves = true;
            kind.width_cm = centimetres(high.x - low.x);
            kind.depth_cm = centimetres(high.y - low.y);
            kind.height_cm = centimetres(high.z - low.z);
            kind.box_foot = {(low.x + high.x) / 2, (low.y + high.y) / 2, low.z};
        }
    }

    // Runs `convert_it`; if the data is damaged, that one thing is left out.
    template <typename Function>
    void attempt(std::string_view what, Function convert_it) {
        try {
            convert_it();
        } catch (const DamagedData& error) {
            m_assets.left_out++;
            LOG_ERROR("assets", "{} in the ROM is damaged and left out: {}", what, error.what());
        }
    }

    void convertGround() {
        attempt("the list of the ground's textures", [this] {
            const int count = u16At(m_rom, WORLD_FILE + WorldHeader::TEXTURE_COUNT);
            convertTextures(WORLD_FILE + WorldHeader::ENTRIES, checkCount(count), 0);
        });
    }

    void convertSkins() {
        attempt("the list of skins", [this] {
            const int count = u16At(m_rom, SKINS_FILE + SkinsHeader::TEXTURE_COUNT);
            if (count != SKIN_COUNT * PICTURES_PER_SKIN) {
                throw DamagedData(std::format("{} textures", count));
            }
            convertTextures(SKINS_FILE + SkinsHeader::ENTRIES, count, SKIN_TEXTURES);
        });
    }

    void convertTextures(std::int64_t list, int count, int first_number) {
        for (int i = 0; i < count; i++) {
            const TextId id = baseId(AssetKind::TEXTURE, first_number + i);
            attempt(id.text(), [&] {
                const FileEntry entry(m_rom, list, i);
                m_assets.textures.add(id, convertTexture(romPart(m_rom, entry.start, entry.size), 0));
            });
        }
    }

    void convertFonts() {
        int number = FONT_TEXTURES;
        for (const std::int64_t file : FONT_FILES) {
            const TextId id = baseId(AssetKind::TEXTURE, number++);
            attempt(id.text(), [&] {
                Texture texture = convertTexture(m_rom, file + FONT_TEXTURE, RowOrder::TOP_DOWN);
                texture.repeats = false;
                m_assets.textures.add(id, std::move(texture));
            });
        }
    }

    // Files with one level of detail for each model.
    void convertPlainModels(std::int64_t file, int first_number) {
        attempt("a list of models", [&] {
            const int count = checkCount(s32At(m_rom, file + ObjectList::COUNT));
            for (int i = 0; i < count; i++) {
                const bool is_menu_rider = file == MODELS_FILE && i >= MENU_RIDER_FIRST && i <= MENU_RIDER_LAST;
                addModel(first_number + i, [&](Model& model) {
                    const FileEntry entry(m_rom, file + ObjectList::ENTRIES, i);
                    const RomBytes bytes = romPart(m_rom, entry.start, entry.size);
                    addLevel(model, bytes, u16At(bytes, MODEL_TREE) * 8, is_menu_rider ? TextureSource::MENU_RIDER : TextureSource::OWN);
                });
            }
        });
    }

    void convertBikes() {
        for (int i = 0; i + 1 < static_cast<int>(std::size(BIKE_FILES)); i++) {
            addModel(BIKES + i, [&](Model& model) {
                const RomBytes file = romPart(m_rom, BIKE_FILES[i], BIKE_FILES[i + 1] - BIKE_FILES[i]);
                const int count = checkCount(s32At(file, LevelList::COUNT));
                for (int level = 0; level < count; level++) {
                    const FileEntry entry(file, LevelList::ENTRIES, level);
                    addLevel(model, file, entry.start + u16At(file, entry.start + MODEL_TREE), TextureSource::OWN);
                }
            });
        }
    }

    // The bodies of people, each a file of its own. The numbers of their models are those of their
    // first levels. Of the pedestrians, the file has a second copy of the best level that isn't used.
    void convertBodies() {
        struct Level {
            int file;
            TextureSource source;
        };
        const auto add = [this](int number, std::initializer_list<Level> levels) {
            addModel(BODIES + number, [&](Model& model) {
                const int textures = u16At(m_rom, SKINS_FILE + SkinsHeader::TEXTURE_COUNT);
                for (const Level& level : levels) {
                    const FileEntry entry(m_rom, SKINS_FILE + SkinsHeader::ENTRIES, textures + level.file);
                    addLevel(model, romPart(m_rom, entry.start, entry.size), 0, level.source);
                }
            });
        };
        for (const int rider : {0, 3, 6, 9}) {
            add(rider, {{rider, TextureSource::RIDER_NEAR}, {rider + 1, TextureSource::RIDER_FAR}, {rider + 2, TextureSource::RIDER_FAR}});
        }
        for (const int walker : {12, 15}) {
            add(walker, {{walker, TextureSource::WALKER_NEAR}, {walker + 2, TextureSource::WALKER_FAR}});
        }
    }

    template <typename Function>
    void addModel(int number, Function add_levels) {
        const TextId id = baseId(AssetKind::MODEL, number);
        attempt(id.text(), [&] {
            Model model;
            add_levels(model);
            if (model.levels.empty() || model.levels.front().indices.empty()) {
                return;  // two numbers of the original have no model
            }
            measureModel(model);
            m_assets.models.add(id, std::move(model));
        });
    }

    void addLevel(Model& model, RomBytes file, std::int64_t tree, TextureSource source) {
        const TextureTaker take = [&](Texture texture) {
            // The menus' riders are drawn with a skin, so the pictures in their files aren't needed.
            return source == TextureSource::MENU_RIDER ? TextId() : shareTexture(std::move(texture));
        };
        model.levels.push_back(convertModel(file, tree, source, take));
    }

    // Many models bring the same texture along, such as all cars their wheels. It is kept once.
    TextId shareTexture(Texture texture) {
        const std::string_view pixels(reinterpret_cast<const char*>(texture.pixels.data()), texture.pixels.size());
        const std::size_t hash = std::hash<std::string_view>()(pixels);
        const auto [first, last] = m_shared.equal_range(hash);
        for (auto known = first; known != last; ++known) {
            if (*m_assets.textures.find(known->second) == texture) {
                return known->second;
            }
        }
        const TextId id = baseId(AssetKind::TEXTURE, MODEL_TEXTURES + m_model_textures++);
        m_shared.emplace(hash, id);
        m_assets.textures.add(id, std::move(texture));
        return id;
    }

    void convertSprites() {
        attempt("the list of sprites", [this] {
            const RomBytes bank = romPart(m_rom, SPRITE_BANK, SPRITE_DATA - SPRITE_BANK);
            const RomBytes data = romPart(m_rom, SPRITE_DATA, SPRITE_DATA_END - SPRITE_DATA);
            const int count = checkCount(static_cast<int>(countSprites(bank)));
            for (int i = 0; i < count; i++) {
                const TextId id = baseId(AssetKind::SPRITE, i);
                attempt(id.text(), [&] {
                    if (Texture sprite = convertSprite(bank, data, i); !sprite.pixels.empty()) {
                        m_assets.sprites.add(id, std::move(sprite));
                    }
                });
            }
        });
    }

    void convertFontGlyphs() {
        for (const auto& [name, font] : {std::pair(FONT_SMALL, RomFont::SMALL), {FONT_MEDIUM, RomFont::MEDIUM}, {FONT_LARGE, RomFont::LARGE}}) {
            const TextId id = baseId(name);
            attempt(id.text(), [&] { m_assets.fonts.add(id, convertFont(m_rom, font)); });
        }
    }

    void convertWorld() {
        WorldMap& world = m_assets.world;
        attempt("the list of what stands beside the roads", [&] { world.object_kinds = convertObjectKinds(romPart(m_rom, OBJECT_KINDS_FILE)); });
        attempt("the roads", [&] { world.roads = convertRoads(romPart(m_rom, ROADS_FILE)); });
        attempt("the places of things to pick up", [&] { world.pickup_places = convertPickupPlaces(romPart(m_rom, PICKUPS_FILE)); });
        attempt("the world", [&] {
            const int texture_count = checkCount(u16At(m_rom, WORLD_FILE + WorldHeader::TEXTURE_COUNT));
            world.cell_size = u16At(m_rom, WORLD_FILE + WorldHeader::CELL_SIZE);
            const int width = RomReader(m_rom, WORLD_FILE + WorldHeader::WIDTH).u8();
            if (width == 0 || world.cell_size == 0) {
                throw DamagedData("it has no size");
            }
            world.width = width;
            world.cells.resize(std::size_t(width) * width);
            const GroundTextures textures = [this](int number) { return m_assets.textures.find(baseId(AssetKind::TEXTURE, number)); };
            for (int i = 0; i < width * width; i++) {
                attempt(std::format("cell {} of the world", i), [&] { convertWorldCell(world, texture_count, i, textures); });
            }
            findAreas(world);
            joinNormals(world);
        });
    }

    void convertWorldCell(WorldMap& world, int texture_count, int number, const GroundTextures& textures) {
        const std::int64_t list = WORLD_FILE + WorldHeader::ENTRIES;
        const FileEntry entry(m_rom, list, texture_count + number);
        if (entry.start == list + (texture_count + number) * FileEntry::SIZE) {
            return;  // an offset of 0: there is nothing
        }
        WorldCell& cell = world.cells[number];
        cell = convertCell(romPart(m_rom, entry.start, entry.size), textures);

        const std::int64_t scenery = SCENERY_FILE + SCENERY_LIST + number * std::int64_t(4);
        if (const std::int32_t offset = s32At(m_rom, scenery); offset != 0) {
            addScenery(cell, romPart(m_rom, scenery + offset), world.object_kinds);
        }
    }

    void convertTracks() {
        attempt("the list of tracks", [this] {
            const RomBytes list = romPart(m_rom, TRACKS_FILE);
            const int count = checkCount(countTracks(list));
            for (int i = 0; i < count; i++) {
                const TextId id = baseId(AssetKind::TRACK, i);
                attempt(id.text(), [&] { m_assets.tracks.add(id, convertTrack(list, i)); });
            }
        });
    }

    void convertAnimations(std::int64_t file, int first_number, int max_bones) {
        attempt("a list of animations", [&] {
            const int count = checkCount(s32At(m_rom, file + AnimList::COUNT));
            for (int i = 0; i < count; i++) {
                const TextId id = baseId(AssetKind::ANIM, first_number + i);
                attempt(id.text(), [&] {
                    const FileEntry entry(m_rom, file + AnimList::ENTRIES, i);
                    m_assets.animations.add(id, convertAnimation(romPart(m_rom, entry.start, entry.size), max_bones));
                });
            }
        });
    }

    void findAllJoints() {
        for (const auto& [kind, body] : {std::pair{FigureKind::SPORT, MODEL_RIDER_SPORT_MAN}, {FigureKind::CRUISER, MODEL_RIDER_CRUISER_MAN}, {FigureKind::FOOT, MODEL_PEDESTRIAN}}) {
            if (const Model* const model = m_assets.models.find(baseId(body))) {
                m_assets.joints[static_cast<std::size_t>(kind)] = findJoints(kind, *model, m_assets.animations);
            }
        }
    }

    void convertTunings() {
        attempt("the tuning of all bikes", [&] { m_assets.ride_tuning = convertRideTuning(m_rom); });
        attempt("the computer's riders", [&] { m_assets.riders = convertRiderTables(m_rom); });
        attempt("the credits", [&] { m_assets.credits = convertCredits(m_rom); });
        for (int kind = 0; kind < BIKE_KIND_COUNT; kind++) {
            const TextId id = bikeId(kind);
            if (!id.empty()) {
                attempt(id.text(), [&] { m_assets.bike_tunings.add(id, convertBikeTuning(m_rom, kind)); });
                attempt(id.text(), [&] { m_assets.bike_stats.add(id, convertBikeStats(m_rom, kind)); });
            }
        }
    }

    RomBytes m_rom;
    Assets m_assets;
    std::unordered_multimap<std::size_t, TextId> m_shared;  // the models' textures by their pixels
    int m_model_textures = 0;
};

}  // namespace

Assets convertAssets(RomBytes rom) {
    return Converter(rom).convert();
}

std::optional<Assets> loadAssets(std::vector<std::uint8_t> rom_file) {
    using Clock = std::chrono::steady_clock;
    const auto milliseconds = [](Clock::duration time) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(time).count();
    };
    const Clock::time_point start = Clock::now();
    const std::optional<Rom> rom = Rom::check(std::move(rom_file));
    if (!rom) {
        LOG_ERROR("assets", "this isn't the ROM of Road Rash 64 (USA)");
        return std::nullopt;
    }
    const Clock::time_point checked = Clock::now();
    Assets assets = convertAssets(rom->bytes());
    LOG_INFO("assets", "{} models, {} textures, {} sprites, {} tracks and {} animations from the ROM: {} ms to check it, {} ms to convert",
             assets.models.size(), assets.textures.size(), assets.sprites.size(), assets.tracks.size(), assets.animations.size(), milliseconds(checked - start),
             milliseconds(Clock::now() - checked));
    return assets;
}

TextId skinTexture(int skin, SkinPicture picture) {
    if (skin < 0 || skin >= SKIN_COUNT || picture == SkinPicture::NONE) {
        return {};
    }
    return baseId(AssetKind::TEXTURE, SKIN_TEXTURES + skin * PICTURES_PER_SKIN + static_cast<int>(picture) - static_cast<int>(SkinPicture::HEAD));
}
