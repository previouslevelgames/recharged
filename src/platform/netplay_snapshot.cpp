// The network numbers of the performance overlay (LAT, DLY, RB) and how long
// the other machines have been silent, read for the host after a game frame,
// with the question before an online match (connection_answer.cpp).
// Read only: the game is unchanged.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The netplay snapshot belongs to the isolated original game module
#endif
#include "platform/netplay_snapshot.h"

#include "platform/connection_answer.h"
#include "platform/queue_match.h"
#include "platform/rollback_state.h"

#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/NetworkDebug.h"
#include "NL/nlTime.h"
#include "NL/plat/TransportConnection.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
bool RankedFlow()
{
    GameSceneManager* scenes = GameSceneManager::Instance();
    if (!scenes) return false;
    if (scenes->IsOnStack(SCENE_ONLINE_MATCHMAKING_DRAFT) || scenes->IsOnStack(SCENE_ONLINE_CONNECTION_QUALITY))
        return true;
    const GameInfoManager* game = nlSingleton<GameInfoManager>::Instance();
    return game && game->IsOnline()
        && (scenes->IsOnStack(SCENE_CHOOSE_CAPTAINS_DOMINATION) || scenes->IsOnStack(SCENE_CHOOSE_SIDEKICKS_DOMINATION));
}
} // namespace

extern "C" __attribute__((visibility("default"))) bool charged_netplay_snapshot(ChargedNetplaySnapshot* snapshot,
                                                                                unsigned size)
{
    if (!snapshot || size != sizeof(ChargedNetplaySnapshot)) return false;
    ChargedNetplaySnapshot s{};
    s.round_trip_ms = -1;
    s.silence_limit_ms = s_nExpireKeepAliveMS;
    // A network session is one with a connection to another machine: the
    // game's reliable transport pings each (LAN and online alike), and the
    // slowest is what a match waits for. Only its first mConnectionCount
    // slots hold connections; the game never clears the others.
    if (NetworkSessionBase* session = g_pNetworkSessionBase)
        if (NetworkSocket* socket = session->GetDirectSocket(); socket && socket->mReliableSocket.mInitialized)
        {
            ReliableSocket& transport = socket->mReliableSocket;
            const int count = std::clamp(transport.mConnectionCount, 0, static_cast<int>(std::size(transport.mConnections)));
            for (int n = 0; n < count; ++n)
                if (TransportConnection* connection = transport.mConnections[n]; connection && !connection->IsClosed())
                {
                    s.network = 1;
                    s.round_trip_ms = std::max(s.round_trip_ms, connection->mRoundTripTimeMS);
                    // As TransportConnection::CheckTimeouts measures it, which
                    // closes a connected connection over it.
                    if (connection->GetState() == TransportConnection::STATE_6)
                        s.silence_ms = std::max(s.silence_ms, static_cast<int>(nlGetTimeDifference(
                            connection->mKeepAliveReceiveTime, nlGetTime())));
                }
        }
    int delay = 0, predicted = 0;
    if (mscharged::rollback::OverlayNumbers(delay, predicted))
    {
        s.rollback = 1;
        s.input_delay_ms = static_cast<int>(std::lround(delay * g_fFixedUpdateTick * 1000.0f));
        s.predicted_steps = predicted;
    }
    mscharged::rollback::SnapshotCounts(s);
    s.questions = mscharged::connection_answer::Questions();
    s.searches_on = mscharged::connection_answer::SearchesOn();
    s.ranked_flow = RankedFlow() ? 1 : 0;
    s.queue_failures = mscharged::queue_match::Failures();
    s.queue_failure = mscharged::queue_match::Failure();
    *snapshot = s;
    return true;
}
