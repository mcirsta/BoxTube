// Web sign-in through the person's own Chromium browser (the default one if it is Chrome, Edge, Brave or Vivaldi): an empty profile of its own, Google's sign-in page, the DevTools
// protocol over pipes (no network port) afterwards. Blocks until the person closes the window, or 20 minutes.
#pragma once
#include <functional>
#include <string>

// cookiesJson: Chrome's Storage.getCookies answer ({"id":..,"result":{"cookies":[...]}}); userAgent: Chrome's own.
// The profile directory is removed afterwards.
bool chrome_signin(const std::string& profileDir, const std::string& startUrl, const std::function<void(const std::string&)>& progress,
                   std::string& cookiesJson, std::string& userAgent, std::string& err);

#ifdef __APPLE__
// From another thread, for the sign-ins started until now: true, the person says they are signed in, so close the window
// and read the session; false, give up.
void chrome_signin_end(bool read);
// The window is closed and the session is being read.
bool chrome_signin_reading();
#endif
