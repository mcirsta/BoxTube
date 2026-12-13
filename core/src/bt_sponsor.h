// SponsorBlock lookups (bt_sponsor.cpp), for bt_sponsor_segments.
#pragma once
#include "bt_net.h"
#include <string>

// One line per stretch, by start: "start\tend\tcategory\taction\tvideoDuration\n". false with err on failure;
// true with empty text when none are known. categories: comma-separated names.
bool sponsorLookup(Net& net, const std::string& videoId, const std::string& categories, std::string& text, std::string& err);
