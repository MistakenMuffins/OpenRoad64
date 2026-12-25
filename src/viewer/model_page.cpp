#include "model_page.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

#include "core/lang.hpp"
#include "menu/menu_style.hpp"

namespace {

// The kinds that the page can show. For another one, such as sounds: add it here, and to draw() and
// drawFacts() what there is to see of it.
struct KindChoice {
    AssetKind kind;
    const char* label_key;
};
constexpr KindChoice KINDS[] = {
    {AssetKind::MODEL, "viewer.kind.models"},
    {AssetKind::TEXTURE, "viewer.kind.textures"},
    {AssetKind::SPRITE, "viewer.kind.sprites"},
    {AssetKind::ANIM, "viewer.kind.animations"},
};
constexpr int KIND_COUNT = static_cast<int>(std::size(KINDS));

constexpr SDL_FColor PLAIN = {96 / 255.0f, 112 / 255.0f, 136 / 255.0f, 1};
constexpr float LIST_LINE = 12;
constexpr float LIST_GAP = 6;
constexpr float FACTS_HEIGHT = 104;  // above the model
constexpr int FAR_STEP = 10;
constexpr const char* DIGITS = "0123456789";
constexpr const char* NAME_LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
constexpr const char* SEARCH_LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_ .-";

int kindPlace(AssetKind kind) {
    return static_cast<int>(std::ranges::find(KINDS, kind, &KindChoice::kind) - std::begin(KINDS));
}

const char* markKey(NameMark mark) {
    switch (mark) {
        case NameMark::SURE: return "viewer.mark.sure";
        case NameMark::LIKELY: return "viewer.mark.likely";
        case NameMark::GUESS: return "viewer.mark.guess";
        case NameMark::UNKNOWN: break;
    }
    return "viewer.mark.unknown";
}

int listLines(float rows_end, float page_height) {
    return std::max(static_cast<int>((page_height - rows_end - LIST_GAP - 4) / LIST_LINE), 1);
}

}  // namespace

ModelPage::ModelPage(ViewerShared& shared) : ViewerPage(shared), m_preview(shared.drawing) { applyFilter(); }

// --- What is shown ---

const ListedAsset* ModelPage::shown() const {
    return m_found.empty() ? nullptr : m_shared.names.find(m_filter.kind, m_found[m_place]);
}

const Model* ModelPage::shownModel() const {
    const ListedAsset* const asset = shown();
    const bool has_model = asset != nullptr && (asset->kind == AssetKind::MODEL || asset->kind == AssetKind::ANIM);
    return has_model ? m_shared.drawing.assets.models.find(baseId(shownModelNumber())) : nullptr;
}

// Of a list with models or animations.
ModelNumber ModelPage::shownModelNumber() const {
    const ListedAsset& asset = *shown();
    return asset.kind == AssetKind::ANIM ? RiderPreview::figureFor(static_cast<AnimNumber>(asset.number)) : static_cast<ModelNumber>(asset.number);
}

AnimNumber ModelPage::shownAnimation() const {
    const ListedAsset& asset = *shown();
    return asset.kind == AssetKind::ANIM ? static_cast<AnimNumber>(asset.number) : m_preview.animationOf(shownModelNumber());
}

bool ModelPage::isPerson(const Model& model) const {
    return std::ranges::any_of(model.levels, [](const DetailLevel& level) {
        return std::ranges::any_of(level.parts, [](const ModelPart& part) { return part.skin != SkinPicture::NONE; });
    });
}

void ModelPage::step(int count) {
    if (!m_found.empty()) {
        const int size = shownCount();
        m_place = ((m_place + count) % size + size) % size;
        m_level = Instance::BY_DISTANCE;
        m_camera = OrbitCamera();
        m_preview.restart();
    }
}

void ModelPage::show(AssetKind kind, int number) {
    if (kind != m_filter.kind) {
        m_filter.kind = kind;
        applyFilter();
    }
    const auto found = std::ranges::lower_bound(m_found, number);
    m_place = std::clamp(static_cast<int>(found - m_found.begin()), 0, std::max(shownCount() - 1, 0));
    step(0);
}

// Stays on the same one if it is still there.
void ModelPage::applyFilter() {
    const int number = m_found.empty() ? 0 : m_found[m_place];
    m_found.clear();
    for (const ListedAsset* const asset : m_shared.names.find(m_filter)) {
        m_found.push_back(asset->number);
    }
    std::ranges::sort(m_found);
    m_place = 0;
    show(m_filter.kind, number);
}

// --- The menu ---

std::vector<ViewerRow> ModelPage::rows() {
    const ListedAsset* const asset = shown();
    const Model* const model = shownModel();
    const int kind = kindPlace(m_filter.kind);
    const auto change_kind = [this, kind](int direction) {
        m_filter.kind = KINDS[(kind + direction + KIND_COUNT) % KIND_COUNT].kind;
        m_found.clear();
        applyFilter();
    };
    const auto change_names = [this](int) {
        m_filter.only_unsure = !m_filter.only_unsure;
        applyFilter();
    };
    std::vector<ViewerRow> rows = {
        {langText("viewer.models.kind"), langText(KINDS[kind].label_key), change_kind},
        {langText("viewer.models.names"), langText(m_filter.only_unsure ? "viewer.models.names.unsure" : "viewer.models.names.all"), change_names},
        {langText("viewer.models.search"), m_filter.text, [this](int) { startSearch(); }, false},
        {langText("viewer.models.number"), asset != nullptr ? std::to_string(asset->number) : "", [this](int) { startNumber(""); }, false},
        {langText("viewer.models.shown"),
         langText("viewer.models.place", {{"place", std::to_string(m_found.empty() ? 0 : m_place + 1)}, {"count", std::to_string(m_found.size())}}),
         [this](int direction) { step(direction); }},
    };

    ViewerRow level = {langText("viewer.models.detail"), "-", {}};
    ViewerRow skin = {langText("viewer.models.skin"), "-", {}};
    if (model != nullptr) {
        const int count = static_cast<int>(model->levels.size());
        level.value = m_level == Instance::BY_DISTANCE ? langText("viewer.models.detail.by_distance") : std::to_string(m_level + 1);
        // BY_DISTANCE is -1, so the choices go from there.
        level.change = [this, count](int direction) { m_level = (m_level + 1 + direction + count + 1) % (count + 1) - 1; };
        if (isPerson(*model)) {
            skin.value = std::to_string(m_skin + 1);
            skin.change = [this](int direction) { m_skin = (m_skin + direction + SKIN_COUNT) % SKIN_COUNT; };
        }
    }
    rows.push_back(std::move(level));
    rows.push_back(std::move(skin));

    addPreviewRows(rows);

    ViewerRow rename = {langText("viewer.models.rename"), "", {}, false};
    ViewerRow confirm = {langText("viewer.models.confirm"), "", {}, false};
    ViewerRow undo = {langText("viewer.models.undo"), "", {}, false};
    if (asset != nullptr) {
        rename.change = [this](int) { startRename(); };
        if (asset->mark != NameMark::SURE) {
            confirm.change = [this](int) { confirmName(); };
        }
    }
    if (m_shared.names.canUndo()) {
        undo.change = [this](int) { undoName(); };
    }
    rows.push_back(std::move(rename));
    rows.push_back(std::move(confirm));
    rows.push_back(std::move(undo));
    return rows;
}

// Always the same rows, as the others are: what can't be used now has no choices.
void ModelPage::addPreviewRows(std::vector<ViewerRow>& rows) {
    ViewerRow animation = {langText("viewer.models.animation"), "-", {}};
    ViewerRow plays = {langText("viewer.models.animation.plays"), "-", {}};
    ViewerRow frame = {langText("viewer.models.animation.time"), "-", {}};
    ViewerRow speed = {langText("viewer.models.animation.speed"), "-", {}};
    ViewerRow mirrored = {langText("viewer.models.animation.mirrored"), "-", {}};
    ViewerRow bike = {langText("viewer.models.bike"), "-", {}};
    if (shownModel() != nullptr) {
        const ModelNumber figure = shownModelNumber();
        const bool is_list = shown()->kind == AssetKind::ANIM;
        const auto name = [this](AssetKind kind, int number) {
            const ListedAsset* const asset = m_shared.names.find(kind, number);
            return asset == nullptr ? std::to_string(number) : asset->name.substr(namePrefix(kind).size());
        };
        const AnimNumber current = shownAnimation();
        if (is_list || RiderPreview::hasAnimations(figure)) {
            animation.value = current == RiderPreview::NO_ANIMATION ? langText("viewer.models.none") : name(AssetKind::ANIM, current);
            animation.change = [this, is_list, figure](int direction) { is_list ? step(direction) : m_preview.changeAnimation(figure, direction); };
        }
        if (current != RiderPreview::NO_ANIMATION) {
            plays.value = langText(m_preview.plays ? "viewer.models.yes" : "viewer.models.no");
            plays.change = [this](int) { m_preview.plays = !m_preview.plays; };
            frame.value = langText("viewer.models.animation.seconds", {{"now", std::format("{:.2f}", m_preview.seconds(current))},
                                                                       {"all", std::format("{:.2f}", m_preview.length(current))}});
            frame.change = [this, current](int direction) { m_preview.step(current, direction); };
            speed.value = std::format("{:g} x", m_preview.speed());
            speed.change = [this](int direction) { m_preview.changeSpeed(direction); };
            mirrored.value = langText(m_preview.is_mirrored ? "viewer.models.yes" : "viewer.models.no");
            mirrored.change = [this](int) { m_preview.is_mirrored = !m_preview.is_mirrored; };
        }
        if (RiderPreview::canRide(figure)) {
            const ModelNumber ridden = m_preview.bike();
            bike.value = ridden == RiderPreview::NO_BIKE ? langText("viewer.models.none") : name(AssetKind::MODEL, ridden);
            bike.change = [this](int direction) { m_preview.changeBike(direction); };
        }
    }
    for (ViewerRow* const row : {&animation, &plays, &frame, &speed, &mirrored, &bike}) {
        rows.push_back(std::move(*row));
    }
}

std::string ModelPage::help(InputDevice device) const {
    switch (device) {
        case InputDevice::MOUSE: return langText("viewer.models.help.mouse");
        case InputDevice::KEYBOARD: return langText("viewer.models.help.keyboard");
        case InputDevice::GAMEPAD: break;
    }
    return langText("viewer.models.help.gamepad");
}

void ModelPage::startSearch() {
    typing = TextEntry({langText("viewer.models.search.title"), m_filter.text, SEARCH_LETTERS,
                        [this](const std::string& text) {
                            m_filter.text = text;
                            applyFilter();
                            return m_found.empty() ? langText("viewer.models.nothing_found") : "";
                        },
                        [](const std::string&) {}});
}

void ModelPage::startNumber(const std::string& first_digit) {
    const auto read = [](const std::string& text) {
        int number = -1;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        return error == std::errc() ? number : -1;
    };
    typing = TextEntry({langText("viewer.models.number.title"), "", DIGITS,
                        [this, read](const std::string& text) {
                            return m_shared.names.find(m_filter.kind, read(text)) == nullptr ? langText("viewer.models.no_number") : "";
                        },
                        [this, read](const std::string& text) {
                            const int number = read(text);
                            if (std::ranges::find(m_found, number) == m_found.end()) {
                                // The filter hides it, but it was asked for.
                                m_filter = {m_filter.kind, false, ""};
                                applyFilter();
                            }
                            show(m_filter.kind, number);
                        }});
    if (!first_digit.empty()) {
        typing->type(first_digit);
    }
}

// --- Names ---

void ModelPage::startRename() {
    const ListedAsset* const asset = shown();
    if (asset == nullptr) {
        return;
    }
    const AssetKind kind = asset->kind;
    const int number = asset->number;
    typing = TextEntry({langText("viewer.models.rename.title"), asset->name, NAME_LETTERS,
                        [this, kind, number](const std::string& text) {
                            const ListedAsset* const now = m_shared.names.find(kind, number);
                            const std::string problem = now != nullptr ? m_shared.names.nameProblem(*now, text) : "";
                            return problem.empty() ? "" : langText(problem, {{"prefix", namePrefix(kind)}});
                        },
                        [this, kind, number](const std::string& text) {
                            tellChange(m_shared.names.rename(kind, number, text), "viewer.name.renamed");
                        }});
}

void ModelPage::confirmName() {
    if (const ListedAsset* const asset = shown()) {
        tellChange(m_shared.names.confirm(asset->kind, asset->number), "viewer.name.confirmed");
    }
}

void ModelPage::undoName() { tellChange(m_shared.names.undo(), "viewer.name.undone"); }

void ModelPage::tellChange(const NameChange& change, const char* done_key) {
    if (!change.problem_key.empty()) {
        message = langText(change.problem_key, {{"detail", change.detail}});
        return;
    }
    message = langText(done_key);
    if (!m_shared.names.hasSources()) {
        message += " " + langText("viewer.name.in_own_file");
    } else if (change.places > 0) {
        message += " " + langText("viewer.name.places", {{"places", std::to_string(change.places)}, {"files", std::to_string(change.files)}});
    }
    applyFilter();
}

// --- Input ---

bool ModelPage::pressKey(const SDL_KeyboardEvent& key) {
    const bool has_ctrl = (key.mod & SDL_KMOD_CTRL) != 0;
    switch (key.key) {
        case SDLK_PAGEUP: step(-FAR_STEP); return true;
        case SDLK_PAGEDOWN: step(FAR_STEP); return true;
        case SDLK_HOME: step(-m_place); return true;
        case SDLK_END: step(shownCount() - 1 - m_place); return true;
        case SDLK_F2: startRename(); return true;
        case SDLK_F3: startSearch(); return true;
        case SDLK_F4: confirmName(); return true;
        case SDLK_SPACE: m_preview.plays = !m_preview.plays; return true;
        case SDLK_COMMA:
        case SDLK_PERIOD:
            if (shownModel() != nullptr && shownAnimation() != RiderPreview::NO_ANIMATION) {
                m_preview.step(shownAnimation(), key.key == SDLK_COMMA ? -1 : 1);
            }
            return true;
        case SDLK_F: if (has_ctrl) { startSearch(); } return has_ctrl;
        case SDLK_Z: if (has_ctrl) { undoName(); } return has_ctrl;
        default: break;
    }
    if (key.key >= SDLK_0 && key.key <= SDLK_9) {
        startNumber(std::string(1, static_cast<char>('0' + (key.key - SDLK_0))));
        return true;
    }
    return false;
}

bool ModelPage::pressButton(SDL_GamepadButton button) {
    if (button == SDL_GAMEPAD_BUTTON_NORTH) {
        startSearch();
    }
    return button == SDL_GAMEPAD_BUTTON_NORTH;
}

void ModelPage::update(float seconds, const CameraPush& push, bool moves) {
    m_camera.update(seconds, push, moves);
    if (shownModel() != nullptr) {
        m_preview.update(shownAnimation(), seconds);
    }
}

void ModelPage::drag(float across, float down, bool moves) {
    constexpr float TURN = 4;  // radians for the height of the page
    if (moves) {
        m_camera.moveBy(across, -down);
    } else {
        m_camera.turnBy(-across * TURN, down * TURN);
    }
}

void ModelPage::wheel(float steps) { m_camera.zoomBy(steps); }

SDL_FRect ModelPage::listRect(int line, float rows_end) {
    return {0, rows_end + LIST_GAP + static_cast<float>(line) * LIST_LINE, PANEL_WIDTH, LIST_LINE};
}

// The one that is shown stays in the middle, except near the ends.
int ModelPage::listStart(int lines) const { return std::clamp(m_place - lines / 2, 0, std::max(shownCount() - lines, 0)); }

void ModelPage::pointInMenu(SDL_FPoint mouse, float rows_end, float page_height) {
    const int lines = listLines(rows_end, page_height);
    m_pointed = -1;
    m_list_start = listStart(lines);
    for (int line = 0; line < lines && m_list_start + line < shownCount(); line++) {
        if (isIn(listRect(line, rows_end), mouse)) {
            m_pointed = line;
        }
    }
}

void ModelPage::clickInMenu() {
    if (m_pointed >= 0 && m_list_start + m_pointed < shownCount()) {
        step(m_list_start + m_pointed - m_place);
    }
}

// --- Drawing ---

void ModelPage::draw(PageCanvas& canvas, float rows_end) {
    drawList(canvas, rows_end);
    const ListedAsset* const asset = shown();
    if (asset == nullptr) {
        addBox(canvas.overlay, canvas.area, PLAIN);
        m_shared.text.addCentered(canvas.overlay, m_shared.text.large, langText("viewer.models.nothing_found"), canvas.area, CREAM);
        return;
    }
    const TextId id = baseId(asset->kind, asset->number);
    addBox(canvas.overlay, {canvas.area.x, 0, canvas.area.w, FACTS_HEIGHT}, PLAIN);
    const SDL_FRect place = {canvas.area.x, FACTS_HEIGHT, canvas.area.w, canvas.area.h - FACTS_HEIGHT - canvas.help_height};
    if (const Model* const model = shownModel()) {
        addBox(canvas.overlay, {place.x, place.y + place.h, place.w, canvas.help_height}, PLAIN);
        drawModel(canvas, *model, place);
    } else if (asset->kind == AssetKind::SPRITE) {
        drawTexture(canvas, m_shared.drawing.assets.sprites.find(id), m_shared.drawing.uploaded.sprite(id), place);
    } else {
        drawTexture(canvas, m_shared.drawing.assets.textures.find(id), m_shared.drawing.uploaded.texture(id), place);
    }
    drawFacts(canvas);
}

void ModelPage::drawModel(PageCanvas& canvas, const Model& model, const SDL_FRect& place) {
    m_preview.fillScene(m_scene, shownModelNumber(), shownAnimation(), m_skin, m_level);
    m_scene.fog.is_on = false;
    m_scene.background.horizon = m_scene.background.above = {PLAIN.r, PLAIN.g, PLAIN.b, 1};
    m_scene.seconds = m_shared.seconds;
    View view;
    view.scene = &m_scene;
    const Model* const bike = m_preview.bikeUnder(shownModelNumber());
    view.camera = m_camera.look(bike != nullptr ? *bike : model);
    placeView(view, place, canvas.size);
    canvas.views.push_back(view);
}

void ModelPage::drawTexture(PageCanvas& canvas, const Texture* texture, TextureId id, const SDL_FRect& place) {
    addBox(canvas.overlay, canvas.area, PLAIN);
    if (texture == nullptr || !id) {
        return;
    }
    const auto width = static_cast<float>(texture->width);
    const auto height = static_cast<float>(texture->height);
    const float scale = std::min(place.w * 0.8f / width, place.h * 0.8f / height) * m_camera.zoom;
    // moveBy() counts in sizes of a model.
    const float moved = place.h / 1.2f * m_camera.zoom;
    OverlayPicture picture;
    picture.texture = id;
    picture.width = width * scale;
    picture.height = height * scale;
    picture.x = place.x + place.w / 2 - picture.width / 2 + m_camera.across * moved;
    picture.y = place.y + place.h / 2 - picture.height / 2 - m_camera.up * moved;
    canvas.overlay.clipTo(place.x, place.y, place.w, place.h);
    canvas.overlay.add(picture);
    canvas.overlay.clipToAll();
}

void ModelPage::drawFacts(PageCanvas& canvas) {
    const ListedAsset& asset = *shown();
    const ViewerText& text = m_shared.text;
    const float x = canvas.area.x + 8;
    const float width = canvas.area.w - 16;
    float y = 6;
    text.add(canvas.overlay, text.large, asset.name, x, y, CREAM, width);
    y += text.large.line_height + 2;
    const auto line = [&](const std::string& what) {
        text.add(canvas.overlay, text.small, what, x, y, CREAM, width);
        y += LINE_HEIGHT;
    };
    line(langText("viewer.facts.number", {{"number", std::to_string(asset.number)}, {"mark", langText(markKey(asset.mark))}}));
    if (!asset.original_name.empty()) {
        line(langText("viewer.facts.original_name", {{"name", asset.original_name}}));
    }
    const TextId id = baseId(asset.kind, asset.number);
    if (asset.kind == AssetKind::ANIM) {
        const Animation* const animation = m_shared.drawing.assets.animations.find(id);
        if (animation == nullptr) {
            line(langText("viewer.facts.not_there"));
            return;
        }
        std::size_t keys = 0;
        for (const BoneTrack& track : animation->tracks) {
            keys += track.rotations.size() + track.positions.size();
        }
        line(langText("viewer.facts.animation", {{"bones", std::to_string(animation->tracks.size())}, {"keys", std::to_string(keys)}}));
        return;
    }
    if (const Model* const model = shownModel()) {
        std::string triangles;
        for (const DetailLevel& level : model->levels) {
            triangles += (triangles.empty() ? "" : ", ") + std::to_string(level.indices.size() / 3);
        }
        line(langText("viewer.facts.triangles", {{"count", triangles}}));
        const auto metres = [](float low, float high) { return std::format("{:.2f}", high - low); };
        line(langText("viewer.facts.size", {{"width", metres(model->lowest.x, model->highest.x)},
                                            {"length", metres(model->lowest.y, model->highest.y)},
                                            {"height", metres(model->lowest.z, model->highest.z)}}));
        if (m_level == Instance::BY_DISTANCE) {
            const Vec3d eye = m_camera.look(*model).eye;
            line(langText("viewer.facts.distance", {{"metres", std::format("{:.1f}", std::sqrt(eye.x * eye.x + eye.y * eye.y + eye.z * eye.z))}}));
        }
        if (isPerson(*model)) {
            // Its pictures have the skin's name, which is in the list with the textures.
            const std::string skin = skinTexture(m_skin, SkinPicture::HEAD).text();
            line(langText("viewer.facts.skin", {{"name", skin.substr(skin.find(':') + 1)}}));
        }
        return;
    }
    const Assets& assets = m_shared.drawing.assets;
    const Texture* const texture = asset.kind == AssetKind::SPRITE ? assets.sprites.find(id) : assets.textures.find(id);
    if (texture == nullptr) {
        line(langText("viewer.facts.not_there"));
        return;
    }
    line(langText("viewer.facts.pixels", {{"width", std::to_string(texture->width)}, {"height", std::to_string(texture->height)}}));
    if (texture->frame_count > 1) {
        line(langText("viewer.facts.pictures", {{"count", std::to_string(texture->frame_count)}}));
    }
}

void ModelPage::drawList(PageCanvas& canvas, float rows_end) {
    const int lines = listLines(rows_end, canvas.size.y);
    const int start = listStart(lines);
    const bool shows_pointed = canvas.device == InputDevice::MOUSE;
    for (int line = 0; line < lines && start + line < shownCount(); line++) {
        const SDL_FRect rect = listRect(line, rows_end);
        const bool is_shown = start + line == m_place;
        if (is_shown || (shows_pointed && line == m_pointed)) {
            addBox(canvas.overlay, rect, {RED.r, RED.g, RED.b, is_shown ? 0.5f : 0.24f});
        }
        const ListedAsset* const asset = m_shared.names.find(m_filter.kind, m_found[start + line]);
        const bool is_unsure = asset->mark == NameMark::LIKELY || asset->mark == NameMark::GUESS;
        const std::string name = std::format("{} {}{}", asset->number, std::string_view(asset->name).substr(namePrefix(asset->kind).size()), is_unsure ? " ?" : "");
        m_shared.text.add(canvas.overlay, m_shared.text.small, name, rect.x + 8, rect.y, is_shown ? CREAM : DIM, rect.w - 14);
    }
}
