#pragma once

#include "overlay/qr_code.h"

#include <memory>
#include <optional>
#include <string>

// The player's profile made in the game (ACCOUNT), where no launcher does it:
// a console. The host (runtime/console_profile) fills the model and does what
// the player chose.
namespace mscharged::overlay
{
struct ConsoleProfileModel
{
    bool available = false; // this build makes profiles in the game (else the launcher does)
    enum class Stage
    {
        Connecting, // asking the server
        NoAnswer,   // it doesn't answer: asked again on its own
        Make,       // signed out: a name and a face, or Discord
        Scan,       // Discord: the code to scan with a phone
        Choice,     // the Discord account has a profile of its own: into it?
        Account,    // signed in
        Restart,    // signed in to a profile whose Mii comes with the next start
    };
    Stage stage = Stage::Connecting;
    bool locked = false;     // a match or a set is under way: nothing changes now
    std::string name;        // as it would go online (Make), or the profile's
    std::string face;        // its picture's key (PageModel::image)
    std::string error;       // why the last try failed
    std::string note;        // about the name: free, taken...
    std::string blocked;     // why no profile can be made like this; empty: it can
    bool continuing = false; // the save's Mii plays for a profile already, which goes on
    bool working = false;
    bool changed = false;    // the game's own screens have the new name and face from the next start
    bool discord_offered = false;
    std::string discord_name; // the connected account, empty without one
    // Scan: what the phone opens, as a code and as text, and the short code
    // both screens show.
    std::shared_ptr<const QrCode> qr;
    std::string url, code;
    std::string other; // Choice: the Discord account's profile
};

struct ConsoleProfileAction
{
    std::optional<std::string> name; // Make: as typed so far; Account: the profile's new one
    bool face = false;               // another face
    bool create = false;             // make the profile
    bool discord = false;            // sign in with Discord, or connect it
    bool stop = false;               // the code isn't scanned after all
    std::optional<bool> merge;       // Choice: into the Discord account's profile, or not
    bool sign_out = false;
    bool Any() const { return name || face || create || discord || stop || merge || sign_out; }
};
} // namespace mscharged::overlay
