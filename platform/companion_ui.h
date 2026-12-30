// The companion server's embedded Web App (P4a-UI), in its own translation
// unit so platform/companion.cpp stays small and quick to compile. No game
// art is embedded: every texture, icon, portrait and map slice is fetched
// at runtime from /api/asset, decoded from the player's own IWD2 install.
#pragma once

#include <string>

namespace platform::companion {

// The embedded Web App: one HTML page, plain JS, no external dependency.
const std::string& WebAppHtml();

}
