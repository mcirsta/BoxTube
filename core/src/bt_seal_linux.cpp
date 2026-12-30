// Sealing the sign-in files with a key kept in the person's keyring (bt_secret.cpp): AES-256-GCM, a random key made at the
// first use. The keyring is whatever answers as org.freedesktop.secrets: KWallet, GNOME Keyring, KeePassXC. It may ask the
// person to unlock it. The files have the form of bt_seal_mac.cpp's.
#include "bt_secret.h"
#include <libsecret/secret.h>
#include <mutex>
#include <openssl/evp.h>
#include <openssl/rand.h>

static const std::string MAGIC = "BTSEAL1\n";
static const size_t KEY = 32, IV = 12, TAG = 16;
static const SecretSchema SCHEMA = {"io.github.mcirsta.boxtube", SECRET_SCHEMA_NONE, {{"purpose", SECRET_SCHEMA_ATTRIBUTE_STRING}}, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};

static std::string randomBytes(size_t n) { std::string s(n, '\0'); return RAND_bytes((unsigned char*)&s[0], (int)n) == 1 ? s : ""; }
static std::string toHex(const std::string& s) { std::string o; for (const unsigned char c : s) { o += "0123456789abcdef"[c >> 4]; o += "0123456789abcdef"[c & 15]; } return o; }
static std::string fromHex(const char* h) {
  std::string o;
  const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
  for (; h[0] && h[1]; h += 2) { const int a = digit(h[0]), b = digit(h[1]); if (a < 0 || b < 0) return ""; o += char(a << 4 | b); }
  return *h ? "" : o;
}

// The key; made if there is none and make is set. "" if there is no keyring, or the person does not unlock it (then a file
// already sealed is not asked about again until the next start; choosing the keyring anew does ask).
static std::string theKey(bool make) {
  static std::mutex mu; static std::string key; static bool refused = false;
  std::lock_guard<std::mutex> l(mu);
  if (!key.empty() || (refused && !make)) return key;
  GError* e = nullptr;
  gchar* got = secret_password_lookup_sync(&SCHEMA, nullptr, &e, "purpose", "sign-in key", nullptr);
  if (e) { g_error_free(e); refused = true; return ""; }
  if (got) {
    const std::string k = fromHex(got);
    secret_password_free(got);
    if (k.size() == KEY) key = k; else refused = true;
    return key;
  }
  // None. Not where one is only locked: a new one in its place would leave the files of the old one closed for good.
  GList* there = secret_password_search_sync(&SCHEMA, SECRET_SEARCH_ALL, nullptr, &e, "purpose", "sign-in key", nullptr);
  const bool locked = there != nullptr || e;
  g_list_free_full(there, g_object_unref); g_clear_error(&e);
  if (!make || locked) { refused = true; return ""; }
  const std::string fresh = randomBytes(KEY);
  if (fresh.size() != KEY) return "";
  if (secret_password_store_sync(&SCHEMA, SECRET_COLLECTION_DEFAULT, "BoxTube sign-in", toHex(fresh).c_str(), nullptr, &e, "purpose", "sign-in key", nullptr) && !e) key = fresh;
  g_clear_error(&e);
  return key;
}

// One go through the cipher; in: the text, or the sealed text with its tag at the end.
static bool cipher(bool sealing, const std::string& key, const std::string& iv, const std::string& in, std::string& out) {
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  if (!c) return false;
  const size_t n = sealing ? in.size() : in.size() - TAG;
  std::string o(n + TAG, '\0'); int a = 0, b = 0, skipped = 0;
  const auto* from = (const unsigned char*)in.data(); auto* to = (unsigned char*)&o[0];
  bool ok = EVP_CipherInit_ex(c, EVP_aes_256_gcm(), nullptr, (const unsigned char*)key.data(), (const unsigned char*)iv.data(), sealing) == 1   // (its IV is 12 bytes)
         && EVP_CipherUpdate(c, nullptr, &skipped, (const unsigned char*)MAGIC.data(), (int)MAGIC.size()) == 1
         && EVP_CipherUpdate(c, to, &a, from, (int)n) == 1
         && (sealing || EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, (int)TAG, const_cast<unsigned char*>(from + n)) == 1)
         && EVP_CipherFinal_ex(c, to + a, &b) == 1
         && (!sealing || EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, (int)TAG, to + n) == 1);
  EVP_CIPHER_CTX_free(c);
  if (!ok || size_t(a + b) != n) return false;
  if (!sealing) o.resize(n);
  out = o;
  return true;
}

bool seal_is(const std::string& data) { return data.compare(0, MAGIC.size(), MAGIC) == 0; }

bool seal(const std::string& text, std::string& data) {
  const std::string key = theKey(true), iv = randomBytes(IV);
  std::string out;
  if (key.empty() || iv.empty() || !cipher(true, key, iv, text, out)) return false;
  data = MAGIC + iv + out;
  return true;
}

bool unseal(const std::string& data, std::string& text) {
  if (data.size() < MAGIC.size() + IV + TAG) return false;
  const std::string key = theKey(false);
  return !key.empty() && cipher(false, key, data.substr(MAGIC.size(), IV), data.substr(MAGIC.size() + IV), text);
}
