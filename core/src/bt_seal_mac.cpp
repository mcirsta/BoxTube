// Sealing the sign-in files with a key kept in the login keychain (bt_secret.cpp): AES-256-GCM, a random key made at
// the first use. macOS lets the program that made the key read it without asking; for another one, also a newer
// BoxTube (it is signed ad hoc), it asks the person.
#include "bt_secret.h"
#include <Security/Security.h>
#include <mutex>
#include <psa/crypto.h>

#ifndef BT_KEYCHAIN_SERVICE
#define BT_KEYCHAIN_SERVICE "BoxTube sign-in"
#endif
static const std::string MAGIC = "BTSEAL1\n";
static const size_t KEY = 32, IV = 12, TAG = 16;

static std::string randomBytes(size_t n) { std::string s(n, '\0'); return SecRandomCopyBytes(kSecRandomDefault, n, &s[0]) == errSecSuccess ? s : ""; }

// The key; made if there is none and make is set. "" if the person refuses (then not asked again until the next start).
static std::string theKey(bool make) {
  static std::mutex mu; static std::string key; static bool refused = false;
  std::lock_guard<std::mutex> l(mu);
  if (!key.empty() || refused) return key;
  const void* k[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData};
  const void* v[] = {kSecClassGenericPassword, CFSTR(BT_KEYCHAIN_SERVICE), CFSTR("key"), kCFBooleanTrue};
  CFDictionaryRef q = CFDictionaryCreate(nullptr, k, v, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFTypeRef found = nullptr;
  const OSStatus st = SecItemCopyMatching(q, &found);
  CFRelease(q);
  if (st == errSecSuccess && found) {
    CFDataRef d = (CFDataRef)found;
    if (CFDataGetLength(d) == (CFIndex)KEY) key.assign((const char*)CFDataGetBytePtr(d), KEY);
    CFRelease(found);
  } else if (st == errSecItemNotFound && make) {
    const std::string fresh = randomBytes(KEY);
    CFDataRef d = CFDataCreate(nullptr, (const UInt8*)fresh.data(), (CFIndex)fresh.size());
    const void* ak[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecAttrLabel, kSecValueData};
    const void* av[] = {kSecClassGenericPassword, CFSTR(BT_KEYCHAIN_SERVICE), CFSTR("key"), CFSTR(BT_KEYCHAIN_SERVICE), d};
    CFDictionaryRef add = CFDictionaryCreate(nullptr, ak, av, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (fresh.size() == KEY && SecItemAdd(add, nullptr) == errSecSuccess) key = fresh;
    CFRelease(add); CFRelease(d);
  } else if (st != errSecItemNotFound) refused = true;
  return key;
}

static psa_key_id_t import(const std::string& key, psa_key_usage_t use) {
  psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&a, use); psa_set_key_algorithm(&a, PSA_ALG_GCM); psa_set_key_type(&a, PSA_KEY_TYPE_AES); psa_set_key_bits(&a, KEY * 8);
  psa_key_id_t id = 0;
  if (psa_crypto_init() != PSA_SUCCESS || psa_import_key(&a, (const uint8_t*)key.data(), key.size(), &id) != PSA_SUCCESS) return 0;
  return id;
}

bool seal_is(const std::string& data) { return data.compare(0, MAGIC.size(), MAGIC) == 0; }

bool seal(const std::string& text, std::string& data) {
  const std::string key = theKey(true), iv = randomBytes(IV);
  if (key.empty() || iv.empty()) return false;
  const psa_key_id_t id = import(key, PSA_KEY_USAGE_ENCRYPT);
  if (!id) return false;
  std::string out(text.size() + TAG, '\0'); size_t n = 0;
  const psa_status_t st = psa_aead_encrypt(id, PSA_ALG_GCM, (const uint8_t*)iv.data(), IV, (const uint8_t*)MAGIC.data(), MAGIC.size(),
                                           (const uint8_t*)text.data(), text.size(), (uint8_t*)&out[0], out.size(), &n);
  psa_destroy_key(id);
  if (st != PSA_SUCCESS || n != out.size()) return false;
  data = MAGIC + iv + out;
  return true;
}

bool unseal(const std::string& data, std::string& text) {
  if (data.size() < MAGIC.size() + IV + TAG) return false;
  const std::string key = theKey(false);
  if (key.empty()) return false;
  const psa_key_id_t id = import(key, PSA_KEY_USAGE_DECRYPT);
  if (!id) return false;
  const uint8_t* p = (const uint8_t*)data.data() + MAGIC.size();
  const size_t len = data.size() - MAGIC.size() - IV;
  std::string out(len, '\0'); size_t n = 0;
  const psa_status_t st = psa_aead_decrypt(id, PSA_ALG_GCM, p, IV, (const uint8_t*)MAGIC.data(), MAGIC.size(), p + IV, len, (uint8_t*)&out[0], out.size(), &n);
  psa_destroy_key(id);
  if (st != PSA_SUCCESS) return false;
  out.resize(n); text = out;
  return true;
}
