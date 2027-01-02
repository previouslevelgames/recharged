#include "platform/console_device.h"

#include <switch.h>

#include <cstring>
#include <vector>

namespace mscharged::platform
{
std::string ConsoleUserName()
{
    // (Application: a title the Homebrew Menu took over; else the album's applet.)
    if (R_FAILED(accountInitialize(AccountServiceType_Application))
        && R_FAILED(accountInitialize(AccountServiceType_System)))
        return {};
    std::string name;
    AccountUid user{};
    if (R_FAILED(accountGetPreselectedUser(&user)) || !accountUidIsValid(&user))
        if (R_FAILED(accountGetLastOpenedUser(&user))) user = {};
    AccountProfile profile;
    if (accountUidIsValid(&user) && R_SUCCEEDED(accountGetProfile(&profile, user)))
    {
        AccountProfileBase base{};
        if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base)))
        {
            name.assign(base.nickname, strnlen(base.nickname, sizeof base.nickname));
        }
        accountProfileClose(&profile);
    }
    accountExit();
    return name;
}

bool TypeOnConsole(const char* title, std::string& text, std::size_t max)
{
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, title);
    swkbdConfigSetInitialText(&keyboard, text.c_str());
    swkbdConfigSetInitialCursorPos(&keyboard, 1); // after the text
    swkbdConfigSetStringLenMax(&keyboard, u32(max));
    swkbdConfigSetReturnButtonFlag(&keyboard, 0); // one line
    std::vector<char> typed(max * 4 + 1, '\0');
    const Result shown = swkbdShow(&keyboard, typed.data(), typed.size());
    swkbdClose(&keyboard);
    if (R_FAILED(shown)) return false;
    typed.back() = '\0';
    text = typed.data();
    return true;
}
} // namespace mscharged::platform
