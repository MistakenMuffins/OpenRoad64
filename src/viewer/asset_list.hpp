// The names of the original's assets, to look through and to change. The one list is
// src/assets/asset_names.inc: a change is written there, and into every other source that uses the
// name. Without the port's sources, new names go into a text file beside the program instead.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "assets/asset_names.hpp"

// How sure we are that a name is right.
enum class NameMark {
    SURE,
    LIKELY,
    GUESS,
    UNKNOWN,  // without the sources: the marks are only there
};

struct ListedAsset {
    AssetKind kind = AssetKind::MODEL;
    int number = 0;
    std::string name;           // "MODEL_BLIMP"
    std::string original_name;  // as AssetName::original_name
    NameMark mark = NameMark::SURE;
};

// What the user wants to see of the list.
struct AssetFilter {
    AssetKind kind = AssetKind::MODEL;
    bool only_unsure = false;  // only likely ones and guesses
    std::string text;          // parts of the name or the original name, with spaces between; case doesn't matter
};
bool matches(const ListedAsset& asset, const AssetFilter& filter);

// "MODEL_", which every name of that kind starts with.
std::string_view namePrefix(AssetKind kind);

// Reads one line of asset_names.inc. Nothing if it isn't one with an asset.
std::optional<ListedAsset> readListLine(std::string_view line);

// Replaces a whole word wherever it stands. Returns how many there were.
int replaceWord(std::string& text, std::string_view word, std::string_view with);

struct NameChange {
    std::string problem_key;  // for langText(), with {detail}; empty if it worked
    std::string detail;       // a file's name
    int places = 0;           // changed in other sources than the list
    int files = 0;            // that these are in
};

class AssetList {
public:
    // `source_folder` is the port's own folder; if there is no list in it, `names_file` is used.
    AssetList(std::filesystem::path source_folder, std::filesystem::path names_file);

    const std::vector<ListedAsset>& all() const { return m_assets; }
    // Null if there is no such number.
    const ListedAsset* find(AssetKind kind, int number) const;
    std::vector<const ListedAsset*> find(const AssetFilter& filter) const;
    bool hasSources() const { return m_has_sources; }

    // Why this can't be the asset's name, as a key for langText(). Empty if it can.
    std::string nameProblem(const ListedAsset& asset, std::string_view new_name) const;

    // All of these write the files at once, or change nothing at all.
    NameChange rename(AssetKind kind, int number, const std::string& new_name);
    NameChange confirm(AssetKind kind, int number);  // the name is right: takes the mark away
    NameChange undo();                               // the last change
    bool canUndo() const { return m_last.has_value(); }

private:
    struct Change {
        ListedAsset before;
        ListedAsset after;
        std::string line_before;  // in the list; empty if it wasn't in the names file
        std::string line_after;
    };
    ListedAsset* findToChange(AssetKind kind, int number);
    void readNames(std::string_view text);
    NameChange apply(const Change& change);
    NameChange applyToSources(const Change& change) const;
    NameChange applyToNamesFile(const Change& change) const;

    std::filesystem::path m_source_folder;
    std::filesystem::path m_names_file;
    bool m_has_sources = false;
    std::vector<ListedAsset> m_assets;
    std::optional<Change> m_last;
};
