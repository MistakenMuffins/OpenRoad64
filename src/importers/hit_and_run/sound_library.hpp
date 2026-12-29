// The game's music and speech: large files with many small ones in them, each a sound in one of two packings.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "game_disc.hpp"

class SoundLibrary {
public:
    // `file`: "music.rcf" or "dialog.rcf". This and read() throw an ImportProblem.
    SoundLibrary(GameDisc& disc, std::string file);

    // Names as in its list, but in small letters: "homer\\d_air_hom_01.rsd".
    std::vector<std::string> namesWith(const std::string& beginning) const;
    // Of speech, without reading it. 0 if it isn't there.
    float secondsOf(const std::string& name) const;
    // As a .wav file.
    std::string read(const std::string& name) const;

private:
    struct Place {
        std::uint32_t start = 0, size = 0;
    };
    [[noreturn]] void failDamaged(const std::string& what) const;

    GameDisc& m_disc;
    std::string m_file;
    std::map<std::string, Place> m_places;
};
