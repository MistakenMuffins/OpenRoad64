#pragma once
#include <string>

// Reads every lang/<code>.json in the folder. A broken file is left out and the log says what is
// wrong with it; the player gets the returned line. Empty if all is well.
std::string loadLanguages(const std::string& folder);

// Changes every word at once, also those of the crash message. English if there is no such language.
void useLanguage(const std::string& code);
