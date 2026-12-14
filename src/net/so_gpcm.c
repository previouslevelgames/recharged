#include "so_gpcm.h"

#include <stdio.h>
#include <string.h>

#include "so_convert.h"
#include "so_state.h"

// A message is `\key\value\...\final\`. The ones this layer reads are far
// shorter; a longer one only passes.
enum { MESSAGE_MAX = 1024 };
static const char kFinal[] = "\\final\\";
enum { FINAL_LENGTH = sizeof(kFinal) - 1 };

// One direction of the connection: the message under way.
struct message
{
    char text[MESSAGE_MAX + 1];
    int length;
    int matched; // how much of kFinal its end is
    bool cut; // longer than the text
};

enum state
{
    STATE_NONE, // not logged in, or the game is to see what happens
    STATE_IN, // logged in, the connection is there
    STATE_WAITING, // away, the next try is at `next_try`
    STATE_CONNECTING,
    STATE_GREETING, // waiting for `\lc\1\`
    STATE_RESUMING, // asked, waiting for the answer
    STATE_REFUSED, // the server has no such login any longer
};

static struct
{
    enum state state;
    struct sockaddr_in server;
    char profile_id[16];
    char ticket[64];
    struct message in, out;
    // The game's last `\status\`, and whether it is playing (2): DWC says so
    // from the match's start to its end.
    char status[MESSAGE_MAX + 1];
    bool playing;
    // While away: since when, the new connection, its next step's limit.
    long long away_since;
    long long next_try;
    long long limit;
    so_sys_socket connection;
    struct message answer;
    bool refusal_logged;
} gpcm = { .connection = SO_SYS_INVALID_SOCKET };

atomic_int so_gpcm_socket = -1;

static u16 gpcm_port = 29900;
static int retry_ms = 2000;
static int give_up_ms = 30000;
// A try that gets no answer for this long is given up.
enum { ANSWER_MS = 5000 };

void so_gpcm_test_setup(u16 port, int retry, int give_up)
{
    gpcm_port = port;
    retry_ms = retry;
    give_up_ms = give_up;
}

static long long now_ms(void)
{
    return so_sys_now_ns() / 1000000;
}

static void message_clear(struct message* message)
{
    message->length = 0;
    message->matched = 0;
    message->cut = false;
}

// Whether the message is complete with this character.
static bool message_add(struct message* message, char c)
{
    if (message->length < MESSAGE_MAX)
        message->text[message->length++] = c;
    else
        message->cut = true;
    message->text[message->length] = '\0';
    // kFinal begins and ends with the only backslashes in it.
    message->matched = c == kFinal[message->matched] ? message->matched + 1 : c == '\\' ? 1 : 0;
    return message->matched == FINAL_LENGTH;
}

static bool message_is(const struct message* message, const char* begin)
{
    return strncmp(message->text, begin, strlen(begin)) == 0;
}

// Copies the value of `key`; false without it, or when it does not fit.
static bool message_value(const struct message* message, const char* key, char* value, size_t size)
{
    const size_t key_length = strlen(key);
    for (const char* at = message->text; *at == '\\';)
    {
        const char* name = at + 1;
        const char* name_end = strchr(name, '\\');
        const char* value_end = name_end != NULL ? strchr(name_end + 1, '\\') : NULL;
        if (value_end == NULL)
            return false;
        const size_t length = (size_t)(value_end - name_end - 1);
        if ((size_t)(name_end - name) == key_length && memcmp(name, key, key_length) == 0)
        {
            if (length == 0 || length >= size)
                return false;
            memcpy(value, name_end + 1, length);
            value[length] = '\0';
            return true;
        }
        at = value_end;
    }
    return false;
}

static void close_connection(void)
{
    if (gpcm.connection != SO_SYS_INVALID_SOCKET)
        so_sys_close(gpcm.connection);
    gpcm.connection = SO_SYS_INVALID_SOCKET;
}

void so_gpcm_forget_locked(int s)
{
    if (!so_gpcm_is(s))
        return;
    close_connection();
    gpcm.state = STATE_NONE;
    atomic_store(&so_gpcm_socket, -1);
}

void so_gpcm_connect_locked(int s, const struct sockaddr_in* to)
{
    so_gpcm_forget_locked(s);
    if (ntohs(to->sin_port) != gpcm_port)
        return;
    // GP has one connection at a time; the newest is the login's.
    so_gpcm_forget_locked(atomic_load(&so_gpcm_socket));
    memset(&gpcm, 0, sizeof(gpcm));
    gpcm.connection = SO_SYS_INVALID_SOCKET;
    gpcm.server = *to;
    atomic_store(&so_gpcm_socket, s);
}

// Only a game that is logged in can come back, and only where a message
// ended: GP would take the next one for the rest of the one it has.
static bool lost(int s)
{
    if (gpcm.state != STATE_IN || gpcm.in.length != 0 || gpcm.out.cut || !so_backend_undisturbed_locked(s))
        return false;
    gpcm.state = STATE_WAITING;
    gpcm.away_since = now_ms();
    gpcm.next_try = gpcm.away_since;
    gpcm.refusal_logged = false;
    fprintf(stderr, "WFC: the connection to the server broke off%s; coming back to the login\n",
        gpcm.playing ? " during a match, which goes on" : "");
    return true;
}

// What the game says of itself in `message`, complete.
static void told(const struct message* message)
{
    char status[8];
    if (message_is(message, "\\status\\"))
        gpcm.playing = message_value(message, "status", status, sizeof(status)) && strcmp(status, "2") == 0;
}

int so_gpcm_sent_locked(int s, const void* data, int result)
{
    if (!so_gpcm_is(s))
        return result;
    if (result < 0)
        return result != SO_EAGAIN && lost(s) ? SO_EAGAIN : result;
    for (const char* c = data; c < (const char*)data + result; c++)
    {
        if (!message_add(&gpcm.out, *c))
            continue;
        told(&gpcm.out);
        if (message_is(&gpcm.out, "\\status\\"))
            memcpy(gpcm.status, gpcm.out.cut ? "" : gpcm.out.text, gpcm.out.cut ? 1 : (size_t)gpcm.out.length + 1);
        // The game leaves: the server closes the connection.
        else if (message_is(&gpcm.out, "\\logout\\"))
            gpcm.state = STATE_NONE;
        message_clear(&gpcm.out);
    }
    return result;
}

int so_gpcm_received_locked(int s, const void* data, int result)
{
    if (!so_gpcm_is(s))
        return result;
    if (result <= 0)
        return result != SO_EAGAIN && lost(s) ? SO_EAGAIN : result;
    for (const char* c = data; c < (const char*)data + result; c++)
    {
        if (!message_add(&gpcm.in, *c))
            continue;
        if (message_is(&gpcm.in, "\\lc\\2\\")
            && message_value(&gpcm.in, "profileid", gpcm.profile_id, sizeof(gpcm.profile_id))
            && message_value(&gpcm.in, "lt", gpcm.ticket, sizeof(gpcm.ticket)))
        {
            gpcm.state = STATE_IN;
            so_backend_keepalive_locked(s);
        }
        // The server ends the login (another one took the profile over, a
        // ban): the game hears why.
        else if (message_is(&gpcm.in, "\\error\\"))
            gpcm.state = STATE_NONE;
        message_clear(&gpcm.in);
    }
    return result;
}

static void try_later(void)
{
    close_connection();
    gpcm.state = STATE_WAITING;
    gpcm.next_try = now_ms() + retry_ms;
}

static bool send_all(const char* text, int length)
{
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    // A few hundred bytes on a new connection always fit its buffer.
    return length == 0 || send(gpcm.connection, text, (so_sys_len)length, flags) == length;
}

// Reads the next message into `answer`, no byte of what follows it: 1 once it
// is complete, 0 until then, -1 when the connection broke off.
static int read_answer(void)
{
    for (;;)
    {
        char c;
        const int got = (int)recv(gpcm.connection, &c, 1, 0);
        if (got == 1)
        {
            if (message_add(&gpcm.answer, c))
                return 1;
            continue;
        }
        return got < 0 && so_error_from_native(so_sys_last_error()) == SO_EAGAIN ? 0 : -1;
    }
}

static void begin_try(void)
{
    if (so_backend_open_stream(&gpcm.connection) != SO_SUCCESS)
    {
        gpcm.connection = SO_SYS_INVALID_SOCKET;
        try_later();
        return;
    }
    gpcm.limit = now_ms() + ANSWER_MS;
    if (connect(gpcm.connection, (const struct sockaddr*)&gpcm.server, sizeof(gpcm.server)) == -1
        && so_last_connect_error() != SO_EINPROGRESS)
    {
        try_later();
        return;
    }
    message_clear(&gpcm.answer);
    gpcm.state = STATE_CONNECTING;
}

// The server has the login again: the new connection is the game's. First
// the last status, which may have gone to the connection that broke off, then
// the begin of a message whose rest the game is still to send.
static void back(int s)
{
    if (!send_all(gpcm.status, (int)strlen(gpcm.status)) || !send_all(gpcm.out.text, gpcm.out.length)
        || !so_backend_replace_locked(s, gpcm.connection))
    {
        try_later();
        return;
    }
    gpcm.connection = SO_SYS_INVALID_SOCKET;
    gpcm.state = STATE_IN;
    so_backend_keepalive_locked(s);
    fprintf(stderr, "WFC: back in the login after %.1f s\n", (double)(now_ms() - gpcm.away_since) / 1000.0);
}

static void refused(void)
{
    close_connection();
    gpcm.state = STATE_REFUSED;
    if (!gpcm.refusal_logged)
        fprintf(stderr, "WFC: the server does not have the login any longer%s\n",
            gpcm.playing ? "; the match goes on without it" : "");
    gpcm.refusal_logged = true;
}

static void come_back(int s)
{
    const long long now = now_ms();
    if (gpcm.state == STATE_WAITING && now >= gpcm.next_try)
        begin_try();
    if (gpcm.state == STATE_CONNECTING)
    {
        // A socket has a peer once it is connected.
        struct sockaddr_in peer;
        socklen_t length = sizeof(peer);
        int error = 0;
        socklen_t error_length = sizeof(error);
        getsockopt(gpcm.connection, SOL_SOCKET, SO_ERROR, (char*)&error, &error_length);
        if (error != 0)
            try_later();
        else if (getpeername(gpcm.connection, (struct sockaddr*)&peer, &length) == 0)
            gpcm.state = STATE_GREETING;
    }
    if (gpcm.state == STATE_GREETING || gpcm.state == STATE_RESUMING)
    {
        int got = read_answer();
        if (got == 1 && gpcm.state == STATE_GREETING)
        {
            char request[160];
            const int length = snprintf(request, sizeof(request),
                "\\resume\\\\profileid\\%s\\lt\\%s\\id\\1\\final\\", gpcm.profile_id, gpcm.ticket);
            const bool asked = message_is(&gpcm.answer, "\\lc\\1\\") && send_all(request, length);
            message_clear(&gpcm.answer);
            gpcm.state = STATE_RESUMING;
            got = asked ? read_answer() : -1;
        }
        if (got == -1)
            try_later();
        else if (got == 1 && message_is(&gpcm.answer, "\\resume\\1\\"))
            back(s);
        else if (got == 1)
            refused();
    }
    if (gpcm.connection != SO_SYS_INVALID_SOCKET && now_ms() >= gpcm.limit)
        try_later();
}

bool so_gpcm_away_locked(int s, const void* data, int length)
{
    if (!so_gpcm_is(s) || gpcm.state == STATE_NONE || gpcm.state == STATE_IN)
        return false;
    // The match may end meanwhile: its status waits to be sent.
    struct message waiting = gpcm.out;
    for (const char* c = data; data != NULL && c < (const char*)data + length; c++)
    {
        if (!message_add(&waiting, *c))
            continue;
        told(&waiting);
        message_clear(&waiting);
    }
    come_back(s);
    if (gpcm.state == STATE_IN)
        return false;
    if (gpcm.playing || (gpcm.state != STATE_REFUSED && now_ms() - gpcm.away_since < give_up_ms))
        return true;
    // The game sees the old connection's end.
    close_connection();
    gpcm.state = STATE_NONE;
    fprintf(stderr, "WFC: not back in the login; the game goes offline\n");
    return false;
}
