// Private small files (bt_secret.cpp): encrypted for the current user on Windows; owner-only elsewhere, also
// sealed with a key from the keychain (macOS) or keyring (Linux) if the person chose that. secret_save keeps the form the file has.
#pragma once
#include <string>

bool secret_save(const std::string& path, const std::string& text);
bool secret_load(const std::string& path, std::string& text);
bool secret_remove(const std::string& path);
bool secret_save_as(const std::string& path, const std::string& text, bool sealed);   // sealed: not on Windows
int secret_form(const std::string& path);   // 0 no such file, 1 owner-only, 2 encrypted (Windows, sealed elsewhere)
#ifndef _WIN32
bool seal_is(const std::string& data);   // bt_seal_mac.cpp, bt_seal_linux.cpp
bool seal(const std::string& text, std::string& data);
bool unseal(const std::string& data, std::string& text);
#endif
