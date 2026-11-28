#pragma once

#include <string>

namespace echo::license {

    // Where the "Buy a Code" button sends people. Change this to your own store / Discord / link.
    inline constexpr char const* kBuyUrl = "https://example.com/echobot-premium";

    // True when a valid premium code has been redeemed on this install.
    bool isPremium();
    // Checks `code` and, if valid, stores it. Returns true on success.
    bool redeem(std::string const& code);
    // Normalizes user input (trim, upper-case).
    std::string normalize(std::string const& code);

}
