#include "platform/match_replay_stream.h"

#include <cstring>

namespace mscharged::replay
{
inline namespace MSCHARGED_REPLAY_CODEC
{
namespace
{
// A packet's flags, in the order its parts follow the flag byte.
constexpr std::uint8_t kFrame = 0x01;      // u32 frame: not the one after the machine's last
constexpr std::uint8_t kRemap = 0x02;      // u16 remap angle: changed
constexpr std::uint8_t kCheckpoint = 0x04; // u32 checksum, u32 seed
constexpr std::uint8_t kEvents = 0x08;     // u8 count; each: u8 size, its bytes
constexpr std::uint8_t kData = 0x10;       // u16 size; its bytes
constexpr std::uint8_t kRecords = 0x20;    // per player: 3-byte mask of the 17 bytes changed, those bytes
constexpr std::uint8_t kKnownFlags = 0x3F;
constexpr std::uint8_t kLeftUnknown = 0xFF;
// The setup's `online` byte, which every version reads as "not 0". A live
// stream's start has Setup::left in its upper bits instead of in a byte at the
// setup's end: its size never changes (StreamWriter::StartBytes).
constexpr std::uint8_t kOnline = 0x01;
constexpr std::uint8_t kOnlineLeftKnown = 0x02;
constexpr int kOnlineLeftShift = 2;
// Then Setup::party_leaders, which a set numbered by party always has (0: not
// numbered by party).
constexpr int kOnlineLeadersShift = 4;
constexpr std::uint8_t kAllLeaders = 0x0F;
static_assert(kLeftAll << kOnlineLeftShift < 1 << kOnlineLeadersShift && kAllLeaders << kOnlineLeadersShift <= 0xFF,
              "Setup::left and Setup::party_leaders fit into the `online` byte");
constexpr int kRecordBytes = kRecordSize + 1; // the record and its connection state

void Put8(Bytes& out, std::uint8_t value) { out.push_back(value); }
void Put16(Bytes& out, std::uint16_t value)
{
    out.push_back(std::uint8_t(value));
    out.push_back(std::uint8_t(value >> 8));
}
void Put32(Bytes& out, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8) out.push_back(std::uint8_t(value >> shift));
}

void PutFloat(Bytes& out, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    Put32(out, bits);
}

// A name: its length (at most kMaxNameBytes - 1) and its bytes.
void PutName(Bytes& out, const char (&name)[kMaxNameBytes])
{
    std::size_t length = 0;
    while (length < kMaxNameBytes - 1 && name[length]) ++length;
    Put8(out, std::uint8_t(length));
    out.insert(out.end(), name, name + length);
}

// The stats block (version 1): the names, the field, the first frame, each
// player's counts that are not 0 (how many, then stat and count each), the
// events, then (later replays, with a side of two players) the partners, as
// the names. A reader stops where it knows no more: the block's size says
// where it ends.
void PutStats(Bytes& out, const MatchStats& s)
{
    Put8(out, 1);
    for (int side = 0; side < 2; ++side)
    {
        Put8(out, s.name_kinds[side]);
        PutName(out, s.names[side]);
    }
    for (const float value : s.field) PutFloat(out, value);
    Put32(out, s.first_frame);
    for (const auto& side : s.counts)
        for (const auto& player : side)
        {
            std::uint8_t kept = 0;
            for (const auto count : player) kept += count ? 1 : 0;
            Put8(out, kept);
            for (int stat = 0; stat < kStatKinds; ++stat)
                if (player[stat])
                {
                    Put8(out, std::uint8_t(stat));
                    Put32(out, player[stat]);
                }
        }
    const unsigned events = s.event_count < kMaxStatEvents ? s.event_count : kMaxStatEvents;
    Put16(out, std::uint16_t(events));
    for (unsigned n = 0; n < events; ++n)
    {
        const StatEvent& e = s.events[n];
        Put32(out, e.frame);
        PutFloat(out, e.clock);
        Put8(out, e.stat);
        Put8(out, e.side);
        Put8(out, std::uint8_t(e.player));
        Put8(out, std::uint8_t(e.other));
        Put16(out, std::uint16_t(e.kind));
        Put8(out, e.count);
        Put8(out, e.flags);
        PutFloat(out, e.x);
        PutFloat(out, e.y);
    }
    if (s.partner_kinds[0] == kNameNone && s.partner_kinds[1] == kNameNone) return;
    for (int side = 0; side < 2; ++side)
    {
        Put8(out, s.partner_kinds[side]);
        PutName(out, s.partners[side]);
    }
}

// `live`: a live stream's start, whose size stays as 1.2.8's.
void PutSetup(Bytes& out, const Setup& s, bool live)
{
    const auto i32 = [&](std::int32_t value) { Put32(out, std::uint32_t(value)); };
    i32(s.stadium);
    i32(s.home_team);
    for (const auto value : s.home_sidekicks) i32(value);
    i32(s.away_team);
    for (const auto value : s.away_sidekicks) i32(value);
    i32(s.skill);
    i32(s.win_by);
    i32(s.game_time);
    i32(s.game_goals);
    i32(s.best_series);
    for (const auto value : s.playing_sides) Put16(out, std::uint16_t(value));
    for (const auto value : s.settings) i32(value);
    for (const auto value : s.settings_flags) Put8(out, value);
    for (const auto value : s.cheats) i32(value);
    i32(s.mode);
    Put8(out, s.training);
    for (const auto value : s.difficulty) i32(value);
    Put32(out, s.tweaks);
    i32(s.training_item);
    i32(s.training_item_count);
    Put8(out, s.training_item_giant);
    i32(s.training_away_fielders);
    Put8(out, s.training_away_goalie);
    i32(s.training_away_skill);
    Put8(out, s.training_play_away);
    Put8(out, s.training_skip_goal);
    Put32(out, s.seed);
    i32(s.local_machine);
    i32(s.machine_count);
    for (const auto value : s.player_counts) i32(value);
    Put32(out, s.steps);
    for (const auto value : s.score) i32(value);
    // Network matches (later replays): read only when the setup has them.
    std::uint8_t online = s.online ? kOnline : 0;
    if (live && online && s.left >= 0)
        online |= std::uint8_t(kOnlineLeftKnown | (s.left & kLeftAll) << kOnlineLeftShift);
    if (live && online && s.party_numbers)
        online |= std::uint8_t((s.party_leaders & kAllLeaders) << kOnlineLeadersShift);
    Put8(out, online);
    Put32(out, s.set_tweaks);
    Put32(out, s.sim_profile);
    Put32(out, std::uint32_t(std::uint64_t(s.series)));
    Put32(out, std::uint32_t(std::uint64_t(s.series) >> 32));
    i32(s.series_game);
    const unsigned skips = s.skip_count < kMaxSkips ? s.skip_count : kMaxSkips;
    Put16(out, std::uint16_t(skips));
    for (unsigned n = 0; n < skips; ++n)
    {
        Put16(out, s.skips[n].section);
        Put16(out, s.skips[n].after);
    }
    Put8(out, s.resumes);
    for (const auto value : s.start_score) i32(value);
    PutFloat(out, s.start_seconds);
    // The stats, in a block of their own (its size first, 0 before the game
    // counted them: a live stream's start, which both sides send alike).
    Bytes stats;
    if (s.stats.kept) PutStats(stats, s.stats);
    Put32(out, std::uint32_t(stats.size()));
    out.insert(out.end(), stats.begin(), stats.end());
    // The series' games won when the match began (-1 not known).
    Put8(out, std::uint8_t(s.series_won[0]));
    Put8(out, std::uint8_t(s.series_won[1]));
    // A file's only, like all that will come after it (a live start has them in
    // its `online` byte): what the set's games before it left in the match (0xFF
    // not known), then the players' numbers by party (0: the game's own).
    if (live) return;
    Put8(out, s.left < 0 ? kLeftUnknown : std::uint8_t(s.left));
    Put8(out, s.party_numbers);
    Put8(out, s.party_leaders);
}

// Reads from a bounded buffer; a read past its end fails and stays failed.
struct Cursor
{
    const std::uint8_t* data;
    std::size_t size;
    std::size_t at = 0;
    bool failed = false;

    bool Need(std::size_t count)
    {
        if (failed || size - at < count) failed = true;
        return !failed;
    }
    std::uint8_t Get8() { return Need(1) ? data[at++] : 0; }
    std::uint16_t Get16()
    {
        if (!Need(2)) return 0;
        const std::uint16_t value = std::uint16_t(data[at] | (data[at + 1] << 8));
        at += 2;
        return value;
    }
    std::uint32_t Get32()
    {
        if (!Need(4)) return 0;
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) value |= std::uint32_t(data[at + i]) << (8 * i);
        at += 4;
        return value;
    }
};

float GetFloat(Cursor& in)
{
    const std::uint32_t bits = in.Get32();
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

void GetName(Cursor& in, char (&name)[kMaxNameBytes])
{
    const unsigned length = in.Get8();
    if (length >= unsigned(kMaxNameBytes) || !in.Need(length))
    {
        in.failed = true;
        return;
    }
    std::memcpy(name, in.data + in.at, length);
    name[length] = 0;
    in.at += length;
}

// The stats block; false (and no stats) when it is damaged or of a later
// version.
bool GetStats(Cursor& in, MatchStats& s)
{
    s = MatchStats{};
    if (in.Get8() != 1) return false;
    for (int side = 0; side < 2; ++side)
    {
        s.name_kinds[side] = in.Get8();
        GetName(in, s.names[side]);
    }
    for (float& value : s.field) value = GetFloat(in);
    s.first_frame = in.Get32();
    for (auto& side : s.counts)
        for (auto& player : side)
        {
            const unsigned kept = in.Get8();
            for (unsigned n = 0; n < kept && !in.failed; ++n)
            {
                const unsigned stat = in.Get8();
                const std::uint32_t count = in.Get32();
                if (stat >= unsigned(kStatKinds)) return false;
                player[stat] = count;
            }
        }
    const unsigned events = in.Get16();
    if (events > unsigned(kMaxStatEvents)) return false;
    for (unsigned n = 0; n < events && !in.failed; ++n)
    {
        StatEvent& e = s.events[n];
        e.frame = in.Get32();
        e.clock = GetFloat(in);
        e.stat = in.Get8();
        e.side = in.Get8();
        e.player = std::int8_t(in.Get8());
        e.other = std::int8_t(in.Get8());
        e.kind = std::int16_t(in.Get16());
        e.count = in.Get8();
        e.flags = in.Get8();
        e.x = GetFloat(in);
        e.y = GetFloat(in);
        if (e.side > 1 || e.player < -1 || e.player > 4) return false;
    }
    if (in.failed) return false;
    s.event_count = std::uint16_t(events);
    s.kept = 1;
    // A block from before the partners ends here: none. Damaged partners are
    // left out, the stats kept.
    if (in.at == in.size) return true;
    for (int side = 0; side < 2 && !in.failed; ++side)
    {
        s.partner_kinds[side] = in.Get8();
        GetName(in, s.partners[side]);
    }
    if (in.failed)
        for (int side = 0; side < 2; ++side)
        {
            s.partner_kinds[side] = kNameNone;
            s.partners[side][0] = 0;
        }
    return true;
}

void GetSetup(Cursor& in, Setup& s)
{
    // What an older setup does not have keeps its default.
    s = Setup{};
    const auto i32 = [&] { return std::int32_t(in.Get32()); };
    s.stadium = i32();
    s.home_team = i32();
    for (auto& value : s.home_sidekicks) value = i32();
    s.away_team = i32();
    for (auto& value : s.away_sidekicks) value = i32();
    s.skill = i32();
    s.win_by = i32();
    s.game_time = i32();
    s.game_goals = i32();
    s.best_series = i32();
    for (auto& value : s.playing_sides) value = std::int16_t(in.Get16());
    for (auto& value : s.settings) value = i32();
    for (auto& value : s.settings_flags) value = in.Get8();
    for (auto& value : s.cheats) value = i32();
    s.mode = i32();
    s.training = in.Get8();
    for (auto& value : s.difficulty) value = i32();
    s.tweaks = in.Get32();
    s.training_item = i32();
    s.training_item_count = i32();
    s.training_item_giant = in.Get8();
    s.training_away_fielders = i32();
    s.training_away_goalie = in.Get8();
    s.training_away_skill = i32();
    s.training_play_away = in.Get8();
    s.training_skip_goal = in.Get8();
    s.seed = in.Get32();
    s.local_machine = i32();
    s.machine_count = i32();
    for (auto& value : s.player_counts) value = i32();
    s.steps = in.Get32();
    for (auto& value : s.score) value = i32();
    // A replay from before network matches stops here: an offline match.
    if (in.failed || in.at == in.size) return;
    const std::uint8_t online = in.Get8();
    s.online = online ? 1 : 0;
    if (online & kOnlineLeftKnown) s.left = std::int16_t((online >> kOnlineLeftShift) & kLeftAll);
    s.party_leaders = std::uint8_t(online >> kOnlineLeadersShift);
    s.party_numbers = s.party_leaders ? 1 : 0;
    s.set_tweaks = in.Get32();
    s.sim_profile = in.Get32();
    const std::uint64_t low = in.Get32();
    s.series = std::int64_t(low | std::uint64_t(in.Get32()) << 32);
    s.series_game = i32();
    // A replay from before skips were kept stops here: none.
    if (in.failed || in.at == in.size) return;
    const unsigned skips = in.Get16();
    for (unsigned n = 0; n < skips && !in.failed; ++n)
    {
        Setup::Skip skip;
        skip.section = in.Get16();
        skip.after = in.Get16();
        if (n < unsigned(kMaxSkips) && !in.failed) s.skips[s.skip_count++] = skip;
    }
    // A replay from before resumed games stops here: from the start.
    if (in.failed || in.at == in.size) return;
    s.resumes = in.Get8();
    for (auto& value : s.start_score) value = i32();
    s.start_seconds = GetFloat(in);
    // A replay without stats (before them, or a live stream's start before
    // the series standing) stops here. Damaged stats are left out: the match
    // still plays. An empty block: no stats.
    if (in.failed || in.at == in.size) return;
    const std::uint32_t size = in.Get32();
    if (in.failed || size > in.size - in.at) return;
    Cursor block{in.data + in.at, size};
    if (size && !GetStats(block, s.stats)) s.stats = MatchStats{};
    in.at += size;
    // A replay from before the series standing stops here: not known.
    if (in.failed || in.size - in.at < 2) return;
    for (auto& won : s.series_won)
    {
        won = std::int8_t(in.Get8());
        if (won < -1 || won > 9) won = -1;
    }
    // A replay from before what the set's games left stops here: not known,
    // but for a live stream's start, which said it above.
    if (in.failed || in.at == in.size) return;
    const std::uint8_t left = in.Get8();
    s.left = left == kLeftUnknown ? std::int16_t(-1) : std::int16_t(left & kLeftAll);
    // A replay from before the numbers by party stops here: the game's own.
    if (in.failed || in.size - in.at < 2) return;
    s.party_numbers = in.Get8();
    s.party_leaders = in.Get8();
    if (s.party_numbers != 1 || s.party_leaders > kAllLeaders) s.party_numbers = s.party_leaders = 0;
}

bool ValidCounts(const Setup& s)
{
    if (s.machine_count < 1 || s.machine_count > kMaxMachines) return false;
    if (s.local_machine < 0 || s.local_machine >= s.machine_count) return false;
    for (int machine = 0; machine < kMaxMachines; ++machine)
    {
        const int players = s.player_counts[machine];
        if (players < 0 || players > kMaxPlayers || (machine >= s.machine_count && players != 0)) return false;
    }
    return true;
}

// The stream's start: version, setup size, setup. On success `at` is the
// first step's byte.
bool ParseStart(Cursor& in, Setup& setup, std::string& error)
{
    const std::uint32_t version = in.Get32();
    const std::uint32_t setup_size = in.Get32();
    if (in.failed)
    {
        error = "The replay is too short.";
        return false;
    }
    if (version != kStreamVersion)
    {
        error = "The replay's format (" + std::to_string(version) + ") is not one this build reads.";
        return false;
    }
    if (!in.Need(setup_size))
    {
        error = "The replay is too short.";
        return false;
    }
    Cursor part{in.data + in.at, setup_size};
    GetSetup(part, setup);
    if (part.failed)
    {
        error = "The replay's setup is too short.";
        return false;
    }
    in.at += setup_size;
    if (!ValidCounts(setup))
    {
        error = "The replay's machines or players are out of range.";
        return false;
    }
    return true;
}
} // namespace

bool StreamWriter::Begin(const Setup& setup)
{
    Clear();
    if (!ValidCounts(setup)) return false;
    setup_ = setup;
    setup_.steps = 0;
    active_ = true;
    return true;
}

void StreamWriter::Clear()
{
    active_ = broken_ = pending_ = false;
    setup_ = Setup{};
    steps_.clear();
    body_.clear();
    records_bytes_.clear();
    std::memset(expected_frame_, 0, sizeof expected_frame_);
    std::memset(frame_known_, 0, sizeof frame_known_);
    std::memset(remap_, 0, sizeof remap_);
    std::memset(previous_, 0, sizeof previous_);
}

void StreamWriter::Header(int machine, std::uint16_t remap, std::uint32_t checksum, std::uint32_t frame,
                          std::uint32_t seed, unsigned events, unsigned data_size)
{
    if (!active_) return;
    Flush();
    if (!active_) return;
    if (machine < 0 || machine >= setup_.machine_count || events > unsigned(kMaxEvents)
        || data_size > unsigned(kMaxDataSize))
    {
        broken_ = true;
        active_ = false;
        return;
    }
    pending_ = true;
    machine_ = machine;
    records_ = 0;
    events_expected_ = events;
    events_written_ = 0;
    data_expected_ = data_size;
    data_written_ = false;
    changed_ = false;
    flags_ = 0;
    body_.clear();
    records_bytes_.clear();
    if (!frame_known_[machine] || frame != expected_frame_[machine])
    {
        flags_ |= kFrame;
        Put32(body_, frame);
    }
    frame_known_[machine] = true;
    expected_frame_[machine] = frame + 1;
    if (remap != remap_[machine])
    {
        flags_ |= kRemap;
        Put16(body_, remap);
        remap_[machine] = remap;
    }
    if (frame % kCheckpointSteps == 0)
    {
        flags_ |= kCheckpoint;
        Put32(body_, checksum);
        Put32(body_, seed);
    }
    if (events)
    {
        flags_ |= kEvents;
        Put8(body_, std::uint8_t(events));
    }
    if (data_size)
    {
        flags_ |= kData;
        Put16(body_, std::uint16_t(data_size));
    }
}

void StreamWriter::Event(const std::uint8_t* data, unsigned size)
{
    if (!active_) return;
    if (!pending_ || events_written_ >= events_expected_ || size > unsigned(kMaxEventSize) || (size && !data))
    {
        broken_ = true;
        active_ = false;
        return;
    }
    Put8(body_, std::uint8_t(size));
    body_.insert(body_.end(), data, data + size);
    ++events_written_;
}

void StreamWriter::Data(const std::uint8_t* data, unsigned size)
{
    if (!active_ || size == 0) return;
    if (!pending_ || data_written_ || events_written_ != events_expected_ || size != data_expected_ || !data)
    {
        broken_ = true;
        active_ = false;
        return;
    }
    body_.insert(body_.end(), data, data + size);
    data_written_ = true;
}

void StreamWriter::Record(int machine, int player, const std::uint8_t* record, std::uint8_t connected)
{
    if (!active_) return;
    if (!pending_ || machine != machine_ || player != records_ || player >= setup_.player_counts[machine] || !record
        || events_written_ != events_expected_ || data_written_ != (data_expected_ != 0))
    {
        broken_ = true;
        active_ = false;
        return;
    }
    std::uint8_t* previous = previous_[machine * kMaxPlayers + player];
    std::uint32_t mask = 0;
    std::uint8_t changes[kRecordBytes];
    int count = 0;
    for (int i = 0; i < kRecordBytes; ++i)
    {
        const std::uint8_t value = i < kRecordSize ? record[i] : connected;
        if (value != previous[i])
        {
            mask |= 1u << i;
            changes[count++] = value;
            previous[i] = value;
        }
    }
    Put8(records_bytes_, std::uint8_t(mask));
    Put8(records_bytes_, std::uint8_t(mask >> 8));
    Put8(records_bytes_, std::uint8_t(mask >> 16));
    records_bytes_.insert(records_bytes_.end(), changes, changes + count);
    changed_ = changed_ || mask != 0;
    ++records_;
}

void StreamWriter::Flush()
{
    if (!pending_) return;
    pending_ = false;
    if (records_ != setup_.player_counts[machine_] || events_written_ != events_expected_
        || data_written_ != (data_expected_ != 0))
    {
        // A packet the game left unfinished: the stream keeps what came before.
        broken_ = true;
        active_ = false;
        return;
    }
    if (changed_) flags_ |= kRecords;
    Put8(steps_, flags_);
    steps_.insert(steps_.end(), body_.begin(), body_.end());
    if (changed_) steps_.insert(steps_.end(), records_bytes_.begin(), records_bytes_.end());
    if (machine_ == 0) ++setup_.steps;
}

void StreamWriter::StartBytes(Bytes& out, bool live) const
{
    Bytes setup;
    Setup start = setup_;
    if (live)
    {
        start.steps = 0;
        start.skip_count = 0;
        start.stats.kept = 0;
    }
    PutSetup(setup, start, live);
    Put32(out, kStreamVersion);
    Put32(out, std::uint32_t(setup.size()));
    out.insert(out.end(), setup.begin(), setup.end());
}

Bytes StreamWriter::Finish()
{
    Flush();
    Bytes setup;
    PutSetup(setup, setup_, false);
    Bytes out;
    out.reserve(8 + setup.size() + steps_.size());
    Put32(out, kStreamVersion);
    Put32(out, std::uint32_t(setup.size()));
    out.insert(out.end(), setup.begin(), setup.end());
    out.insert(out.end(), steps_.begin(), steps_.end());
    Clear();
    return out;
}

bool ReadSetup(const std::uint8_t* data, std::size_t size, Setup& setup, std::string& error)
{
    Cursor in{data, data ? size : 0};
    return ParseStart(in, setup, error);
}

void SidePlayers(const Setup& setup, int side, int& players, int& computers)
{
    players = computers = 0;
    for (int machine = 0; machine < setup.machine_count && machine < kMaxMachines; ++machine)
    {
        bool on = false;
        for (int channel = 0; channel < setup.player_counts[machine] && channel < kMaxPlayers; ++channel)
            if (setup.playing_sides[machine * kMaxPlayers + channel] == side)
            {
                ++players;
                on = true;
            }
        computers += on ? 1 : 0;
    }
}

namespace
{
// A side's name the stats keep (online), not empty.
bool Named(const MatchStats& stats, int side)
{
    return stats.name_kinds[side] != kNameNone && stats.names[side][0];
}
bool Network(const Setup& setup) { return setup.online || setup.machine_count > 1; }
} // namespace

int NameKind(const Setup& setup, int side)
{
    const MatchStats& stats = setup.stats;
    if (!stats.kept || side < 0 || side > 1) return kNameNone;
    if (Named(stats, side)) return stats.name_kinds[side];
    int players = 0, computers = 0;
    SidePlayers(setup, side, players, computers);
    return Network(setup) && players == 0 && Named(stats, 1 - side) ? kNameCpu : kNameNone;
}

int PartnerKind(const Setup& setup, int side)
{
    const MatchStats& stats = setup.stats;
    if (!stats.kept || side < 0 || side > 1) return kNameNone;
    if (stats.partner_kinds[side] != kNameNone && stats.partners[side][0]) return stats.partner_kinds[side];
    int players = 0, computers = 0;
    SidePlayers(setup, side, players, computers);
    return Network(setup) && Named(stats, side) && players == 2 && computers == 1 ? kNameGuest : kNameNone;
}

int PartyPlayerNumber(const Setup& setup, int machine, int channel)
{
    if (setup.party_numbers != 1 || machine < 0 || machine >= setup.machine_count || machine >= kMaxMachines
        || channel < 0 || channel >= setup.player_counts[machine] || setup.player_counts[machine] > 2)
        return -1;
    // A party's players are on one side; the sides by network player
    // (machine * 4 + player), the recording machine's own first.
    const int own = setup.playing_sides[setup.local_machine * kMaxPlayers];
    const int side = setup.playing_sides[machine * kMaxPlayers];
    if ((own != 0 && own != 1) || (side != 0 && side != 1)) return -1;
    const int first = side == own ? 0 : 2;
    if (setup.player_counts[machine] == 2) return first + channel;
    return (setup.party_leaders >> machine & 1) ? first : first + 1;
}

bool StreamReader::Open(const std::uint8_t* data, std::size_t size, std::string& error)
{
    *this = StreamReader{};
    Cursor in{data, data ? size : 0};
    if (!ParseStart(in, setup_, error))
    {
        error_ = error;
        return false;
    }
    data_ = data;
    size_ = size;
    at_ = in.at;
    return true;
}

bool StreamReader::SkipStep()
{
    std::uint8_t scratch[kMaxDataSize > kRecordSize ? kMaxDataSize : kRecordSize];
    for (int machine = 0; machine < setup_.machine_count; ++machine)
    {
        PacketHeader header;
        if (!Header(machine, header)) return false;
        for (unsigned event = 0; event < header.events; ++event)
        {
            unsigned size = 0;
            if (!Event(scratch, size)) return false;
        }
        if (!Data(scratch, header.data_size)) return false;
        std::uint8_t connected = 0;
        for (int player = 0; player < setup_.player_counts[machine]; ++player)
            if (!Record(machine, player, scratch, connected)) return false;
    }
    return true;
}

int StreamReader::StepsAhead(int most) const
{
    if (!data_ || !error_.empty() || events_left_ || data_left_ || records_left_) return 0;
    StreamReader probe = *this;
    int steps = 0;
    while (steps < most && probe.SkipStep()) ++steps;
    return steps;
}

int StreamReader::SkipWholeSteps(int most)
{
    // Counted on a copy first: a step that has not arrived whole would break
    // this reader halfway through it.
    const int steps = StepsAhead(most);
    for (int step = 0; step < steps; ++step) SkipStep();
    return steps;
}

bool StreamReader::Need(std::size_t count)
{
    if (!error_.empty()) return false;
    if (size_ - at_ < count)
    {
        error_ = "The replay ends in the middle of a step.";
        return false;
    }
    return true;
}

bool StreamReader::Header(int machine, PacketHeader& header)
{
    if (!error_.empty() || !data_) return false;
    if (events_left_ || data_left_ || records_left_)
    {
        error_ = "The game read a replay step out of order.";
        return false;
    }
    if (at_ == size_) return false; // the end
    if (machine < 0 || machine >= setup_.machine_count)
    {
        error_ = "The game asked the replay for a machine it does not have.";
        return false;
    }
    Cursor in{data_, size_, at_};
    const std::uint8_t flags = in.Get8();
    if (flags & ~kKnownFlags)
    {
        error_ = "The replay has a step this build cannot read.";
        return false;
    }
    header = PacketHeader{};
    if (flags & kFrame) header.frame = in.Get32();
    else if (!frame_known_[machine])
    {
        error_ = "The replay's first step has no frame.";
        return false;
    }
    else header.frame = expected_frame_[machine];
    if (flags & kRemap) remap_[machine] = in.Get16();
    header.remap = remap_[machine];
    if (flags & kCheckpoint)
    {
        header.checkpoint = true;
        header.checksum = in.Get32();
        header.seed = in.Get32();
    }
    if (flags & kEvents)
    {
        header.events = in.Get8();
        if (!header.events)
        {
            error_ = "The replay has a step with an empty event list.";
            return false;
        }
    }
    if (flags & kData)
    {
        header.data_size = in.Get16();
        if (!header.data_size || header.data_size > unsigned(kMaxDataSize))
        {
            error_ = "The replay has a step with network data out of range.";
            return false;
        }
    }
    if (in.failed)
    {
        error_ = "The replay ends in the middle of a step.";
        return false;
    }
    at_ = in.at;
    frame_known_[machine] = true;
    expected_frame_[machine] = header.frame + 1;
    events_left_ = header.events;
    data_left_ = header.data_size;
    records_left_ = unsigned(setup_.player_counts[machine]);
    records_changed_ = (flags & kRecords) != 0;
    machine_ = machine;
    next_player_ = 0;
    if (machine == 0) ++step_;
    return true;
}

bool StreamReader::Event(std::uint8_t* data, unsigned& size)
{
    if (!error_.empty()) return false;
    if (!events_left_)
    {
        error_ = "The game read more events than the replay step has.";
        return false;
    }
    if (!Need(1)) return false;
    size = data_[at_];
    if (size > unsigned(kMaxEventSize))
    {
        error_ = "The replay has an event larger than the game's.";
        return false;
    }
    if (!Need(1 + std::size_t(size))) return false;
    if (size) std::memcpy(data, data_ + at_ + 1, size);
    at_ += 1 + size;
    --events_left_;
    return true;
}

bool StreamReader::Data(std::uint8_t* data, unsigned size)
{
    if (!error_.empty()) return false;
    if (size == 0 && data_left_ == 0) return true;
    if (events_left_ || size != data_left_)
    {
        error_ = "The game read network data the replay step does not have.";
        return false;
    }
    if (!Need(size)) return false;
    std::memcpy(data, data_ + at_, size);
    at_ += size;
    data_left_ = 0;
    return true;
}

bool StreamReader::Record(int machine, int player, std::uint8_t* record, std::uint8_t& connected)
{
    if (!error_.empty()) return false;
    if (machine != machine_ || player != next_player_ || !records_left_ || events_left_ || data_left_)
    {
        error_ = "The game read a replay player out of order.";
        return false;
    }
    std::uint8_t* previous = previous_[machine * kMaxPlayers + player];
    if (records_changed_)
    {
        if (!Need(3)) return false;
        const std::uint32_t mask = std::uint32_t(data_[at_]) | (std::uint32_t(data_[at_ + 1]) << 8)
            | (std::uint32_t(data_[at_ + 2]) << 16);
        if (mask >> kRecordBytes)
        {
            error_ = "The replay has a player record this build cannot read.";
            return false;
        }
        at_ += 3;
        for (int i = 0; i < kRecordBytes; ++i)
            if (mask & (1u << i))
            {
                if (!Need(1)) return false;
                previous[i] = data_[at_++];
            }
    }
    std::memcpy(record, previous, kRecordSize);
    connected = previous[kRecordSize];
    --records_left_;
    ++next_player_;
    return true;
}
} // inline namespace MSCHARGED_REPLAY_CODEC
} // namespace mscharged::replay
