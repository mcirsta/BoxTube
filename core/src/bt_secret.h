// Private small files (bt_secret.cpp): encrypted for the current user on Windows, owner-only elsewhere.
#pragma once
#include <string>

bool secret_save(const std::string& path, const std::string& text);
bool secret_load(const std::string& path, std::string& text);
bool secret_remove(const std::string& path);
