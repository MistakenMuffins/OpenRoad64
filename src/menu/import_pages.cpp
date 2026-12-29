#include "import_pages.hpp"

#include <utility>

#include "core/lang.hpp"
#include "game_ui.hpp"

namespace {

std::filesystem::path pathOf(const std::string& utf8) { return std::u8string(utf8.begin(), utf8.end()); }

}  // namespace

std::vector<MenuRow> ImportPages::rows() {
    std::vector<MenuRow> rows = {{RowKind::HEADING, langText("import.heading"), "", "", {}}};
    for (const Importer& importer : allImporters()) {
        MenuRow row = {RowKind::ACTION, importer.name, "", langText(importer.help_key), [this, &importer](int) { use(importer); }};
        row.key = importer.mods.front();
        if (m_job != nullptr && &m_job->importer() == &importer) {
            row.value = langText("import.percent", {{"n", std::to_string(static_cast<int>(m_job->part() * 100))}});
            row.help = langText("import.running");
        } else if (m_job != nullptr) {
            row.kind = RowKind::UNUSABLE;
            row.help = langText("import.another_runs");
        } else {
            const bool is_there = isImported(importer, m_ui.folder() / "mods");
            row.value = is_there ? langText("import.is_there") : "";
            if (m_last == &importer) {
                row.help = langText(m_result_key) + (is_there ? "" : "\n" + row.help);
            } else if (is_there) {
                row.help = langText("import.again") + "\n" + row.help;
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void ImportPages::use(const Importer& importer) {
    if (m_job != nullptr) {
        m_job->cancel();
    } else {
        askForFile(importer);
    }
}

void ImportPages::start(const Importer& importer, const std::string& file) {
    m_last = nullptr;
    m_job = std::make_unique<ImportJob>(importer, pathOf(file), m_ui.folder() / "mods");
}

void ImportPages::update() {
    if (m_answer != nullptr) {
        const std::scoped_lock lock(m_answer->mutex);
        if (m_answer->is_there) {
            if (m_answer->has_failed) {
                m_last = m_asked;
                m_result_key = "import.picker_failed";
            } else if (!m_answer->file.empty()) {
                start(*m_asked, m_answer->file);
            }
            m_asked = nullptr;
        }
    }
    if (m_asked == nullptr) {
        m_answer = nullptr;
    }
    if (m_job != nullptr && m_job->isOver()) {
        m_last = &m_job->importer();
        m_result_key = m_job->problemKey().empty() ? "import.done" : m_job->problemKey();
        const bool has_new_mods = m_job->problemKey().empty();
        m_job = nullptr;
        if (has_new_mods) {
            m_ui.takeNewMods();
        }
    }
}

// --- The system's dialog ---

namespace {

// The names have to stay until the dialog has answered.
struct Dialog {
    std::shared_ptr<void> answer;
    std::string kind, all_files;
    SDL_DialogFileFilter filters[2];
};

}  // namespace

void ImportPages::askForFile(const Importer& importer) {
    if (m_answer != nullptr) {
        return;  // it is open already
    }
    m_asked = &importer;
    m_answer = std::make_shared<Answer>();
    Dialog* const dialog = new Dialog{m_answer, langText(importer.file_kind_key), langText("rom.picker.all_files"), {}};  // onChosen() deletes it
    dialog->filters[0] = {dialog->kind.c_str(), importer.file_endings};
    dialog->filters[1] = {dialog->all_files.c_str(), "*"};
    SDL_ShowOpenFileDialog(onChosen, dialog, m_window, dialog->filters, 2, nullptr, false);
}

void SDLCALL ImportPages::onChosen(void* data, const char* const* files, int) {
    const std::unique_ptr<Dialog> dialog(static_cast<Dialog*>(data));
    Answer& answer = *static_cast<Answer*>(dialog->answer.get());
    const std::scoped_lock lock(answer.mutex);
    answer.is_there = true;
    answer.has_failed = files == nullptr;
    answer.file = files != nullptr && files[0] != nullptr ? files[0] : "";
}
