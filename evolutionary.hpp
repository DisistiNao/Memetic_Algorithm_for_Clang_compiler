#include "json.hpp"
#include "flagsgenerator.hpp"
#pragma once

using json = nlohmann::json;

void load_flags();
std::tuple<std::vector<Item>, double> runEvolutionaryProgramming(const std::string& file, int max_generations_without_improvement = 30);
std::tuple<double, double, double> testOptimizations(const std::string& file);