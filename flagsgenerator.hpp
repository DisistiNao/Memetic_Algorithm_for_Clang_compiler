#include "json.hpp"
#pragma once

using json = nlohmann::json;

struct Item {
    bool isString = true;
    std::string value;
    std::string name;
    std::vector<Item> children;
};

Item parseItem(const json &j);

std::vector<Item> generateRandomFlags(const std::vector<Item> &items);

std::string itemsToFlagString(const std::vector<Item> &list);

Item random_item(const std::vector<Item>& FLAGS);