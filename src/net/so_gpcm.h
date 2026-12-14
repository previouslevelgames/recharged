#ifndef CHARGED_NET_SO_GPCM_H
#define CHARGED_NET_SO_GPCM_H

// A WFC login that outlives its connection.
//
// The game keeps one TCP connection to the server it is logged in to (GPCM,
// port 29900) and ends online play, a match under way included, as soon as
// that connection breaks off: the server was updated, or a router forgot the
// connection. The two games of a match do not need it. So this layer hides the
// break from the game: to GameSpy's GP the connection is there and quiet. It
// connects again and shows the server the ticket the login got (`\resume\`,
// docs/login.md of recharged-wfc-srv), and the game goes on with its login.
//
// While the connection is there everything passes unchanged; the layer only
// reads along. When the game cannot come back (a server that does not know
// `\resume\`, a newer login, 30 seconds without the server outside a match),
// it sees the break, as it would have without the layer. A match under way is
// left alone until it is over.
//
// The functions ending in _locked expect so_backend_lock() to be held.

#include <stdatomic.h>

#include "so_sys.h"

// The socket of the login, -1 without one.
extern atomic_int so_gpcm_socket;

static inline bool so_gpcm_is(int s)
{
    return s >= 0 && atomic_load_explicit(&so_gpcm_socket, memory_order_relaxed) == s;
}

// SOConnect on the stream socket s: a login begins when it goes to GPCM.
void so_gpcm_connect_locked(int s, const struct sockaddr_in* to);
// The game shut s down or closed it.
void so_gpcm_forget_locked(int s);

// Before each send, receive and poll: goes on with coming back. While it is
// true the connection is away, and the game's call finds nothing to do
// (SO_EAGAIN). `data` is what the game would send, or NULL.
bool so_gpcm_away_locked(int s, const void* data, int length);
// After a send or a receive: `result` is what it returned (0 the end of the
// stream, below that an SO error). Returns what the game gets.
int so_gpcm_sent_locked(int s, const void* data, int result);
int so_gpcm_received_locked(int s, const void* data, int result);

// For tests: the port that is GPCM's, and the times above in milliseconds.
void so_gpcm_test_setup(u16 port, int retry_ms, int give_up_ms);

#endif // CHARGED_NET_SO_GPCM_H
