#pragma once
#include "kage.h"
#include <string>
#include <vector>

// Empty if not set
std::string getConfig(const std::string& name);
// Separated by commas
std::vector<std::string> getConfigList(const std::string& name);
// All games are unless GAMES is set
bool isHosted(Game game);
