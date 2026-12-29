// Small files that must stay private (the signed-in account's tokens). Windows: encrypted for the current user with
// DPAPI (CryptProtectData), so a copy of the file is useless elsewhere. Elsewhere: a file only its owner can read;
// on macOS sealed as well if the person chose the keychain (bt_seal_mac.cpp).
#include "bt_secret.h"
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#else
#include <sys/stat.h>
#endif

static bool readAll(const std::string& path, std::string& out) {
  FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
  char buf[4096]; size_t n; out.clear();
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  fclose(f); return true;
}
static bool writeAll(const std::string& path, const std::string& data) {
  const std::string tmp = path + ".tmp";
  FILE* f = fopen(tmp.c_str(), "wb"); if (!f) return false;
#ifndef _WIN32
  chmod(tmp.c_str(), 0600);
#endif
  const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  if (fclose(f) != 0 || !ok) { remove(tmp.c_str()); return false; }
  remove(path.c_str());
  return rename(tmp.c_str(), path.c_str()) == 0;
}

bool secret_save(const std::string& path, const std::string& text) {
#ifdef _WIN32
  DATA_BLOB in{(DWORD)text.size(), (BYTE*)text.data()}, out{};
  if (!CryptProtectData(&in, L"BoxTube account", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
  const std::string enc((const char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return writeAll(path, enc);
#else
  return secret_save_as(path, text, secret_form(path) == 2);
#endif
}

bool secret_save_as(const std::string& path, const std::string& text, bool sealed) {
#ifdef _WIN32
  (void)sealed;
  return secret_save(path, text);
#elif defined(__APPLE__)
  std::string data;
  if (!sealed) return writeAll(path, text);
  return seal(text, data) && writeAll(path, data);
#else
  (void)sealed;
  return writeAll(path, text);
#endif
}

int secret_form(const std::string& path) {
  std::string raw;
  if (!readAll(path, raw) || raw.empty()) return 0;
#ifdef _WIN32
  return 2;
#elif defined(__APPLE__)
  return seal_is(raw) ? 2 : 1;
#else
  return 1;
#endif
}

bool secret_load(const std::string& path, std::string& text) {
  std::string raw;
  if (!readAll(path, raw) || raw.empty()) return false;
#ifdef _WIN32
  DATA_BLOB in{(DWORD)raw.size(), (BYTE*)raw.data()}, out{};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
  text.assign((const char*)out.pbData, out.cbData);
  SecureZeroMemory(out.pbData, out.cbData);
  LocalFree(out.pbData);
#else
#ifdef __APPLE__
  if (seal_is(raw)) return unseal(raw, text);
#endif
  text = raw;
#endif
  return true;
}

bool secret_remove(const std::string& path) { return remove(path.c_str()) == 0; }
