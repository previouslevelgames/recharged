#pragma once

#include "bootstrap/texts.h"

#include <string_view>

// The RANKED queue has no match for the player after all: in the game and in
// the launcher they are asked whether they stay in the queue. What it says,
// by the server's word on why (RankedQueueEntry::notice).
namespace mscharged::overlay
{
struct QueueQuestion
{
    const char *title, *detail;
};

inline QueueQuestion QueueQuestionFor(std::string_view notice)
{
    if (notice == "already_gone")
        return {texts::T("menus.prompt.queue_already_gone"), texts::T("menus.prompt.queue_already_gone_detail")};
    if (notice == "turned_down")
        return {texts::T("menus.prompt.queue_turned_down"), texts::T("menus.prompt.queue_turned_down_detail")};
    if (notice == "no_connection")
        return {texts::T("menus.prompt.queue_no_connection"), texts::T("menus.prompt.queue_no_connection_detail")};
    return {texts::T("menus.prompt.queue_fled"), texts::T("menus.prompt.queue_fled_detail")};
}

} // namespace mscharged::overlay
