// Match replays: the compact stream round trip (what the game's recorder hands
// over comes back the same, in the same order), damaged streams and files are
// refused without reading past their end, and the .msc file's packing, names
// and pruning.
#include "platform/live_ring.h"
#include "platform/match_replay_file.h"
#include "platform/match_replay_stream.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mscharged::replay;

namespace
{
int sChecks = 0;
void Require(bool condition, const std::string& message)
{
    ++sChecks;
    if (!condition) throw std::runtime_error(message);
}

// One machine's packet of one step, as the recorder sees it.
struct Packet
{
    int machine = 0;
    std::uint16_t remap = 0;
    std::uint32_t checksum = 0, frame = 0, seed = 0;
    std::vector<std::vector<std::uint8_t>> events;
    std::vector<std::uint8_t> data;
    std::vector<std::array<std::uint8_t, 16>> records;
    std::vector<std::uint8_t> connected;
};

Setup MakeSetup(int machines, int players)
{
    Setup setup;
    setup.stadium = 13;
    setup.home_team = 2;
    setup.away_team = 7;
    setup.home_sidekicks[0] = 1;
    setup.away_sidekicks[2] = 3;
    setup.playing_sides[0] = 0;
    setup.playing_sides[1] = 1;
    for (int pad = 2; pad < 16; ++pad) setup.playing_sides[pad] = -1;
    setup.settings[0] = 4;
    setup.settings_flags[3] = 1;
    setup.cheats[1] = 2;
    setup.mode = 0;
    setup.training = 1;
    setup.difficulty[0] = 7;
    setup.difficulty[1] = 4;
    setup.tweaks = 0x1234;
    setup.training_item = 9;
    setup.seed = 0xC0FFEE11;
    setup.machine_count = machines;
    for (int machine = 0; machine < machines; ++machine) setup.player_counts[machine] = players;
    setup.score[0] = 3;
    setup.score[1] = 2;
    return setup;
}

// A match whose inputs mostly stay the same, as real ones do: the sticks
// move now and then, buttons go down and up, an event every few seconds.
std::vector<Packet> MakeMatch(const Setup& setup, int steps, std::uint32_t first_frame, unsigned seed)
{
    std::mt19937 random(seed);
    std::vector<Packet> packets;
    std::array<std::array<std::uint8_t, 16>, 16> current{};
    std::array<std::uint16_t, 4> remap{};
    for (int step = 0; step < steps; ++step)
        for (int machine = 0; machine < setup.machine_count; ++machine)
        {
            Packet packet;
            packet.machine = machine;
            packet.frame = first_frame + std::uint32_t(step) + (step > steps / 2 ? 7 : 0); // one jump
            packet.checksum = random();
            packet.seed = random();
            if (random() % 200 == 0) remap[machine] = std::uint16_t(random());
            packet.remap = remap[machine];
            if (random() % 100 == 0)
                for (unsigned n = 1 + random() % 3; n > 0; --n)
                {
                    std::vector<std::uint8_t> event(random() % 33);
                    for (auto& byte : event) byte = std::uint8_t(random());
                    packet.events.push_back(event);
                }
            if (setup.machine_count > 1 && random() % 50 == 0)
            {
                packet.data.resize(1 + random() % 300);
                for (auto& byte : packet.data) byte = std::uint8_t(random());
            }
            for (int player = 0; player < setup.player_counts[machine]; ++player)
            {
                auto& record = current[std::size_t(machine * 4 + player)];
                if (random() % 10 == 0) record[std::size_t(random() % 16)] = std::uint8_t(random());
                packet.records.push_back(record);
                packet.connected.push_back(std::uint8_t(random() % 300 == 0 ? 2 : 1));
            }
            packets.push_back(packet);
        }
    return packets;
}

Bytes Record(const Setup& setup, const std::vector<Packet>& packets)
{
    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes the setup");
    for (const auto& packet : packets)
    {
        writer.Header(packet.machine, packet.remap, packet.checksum, packet.frame, packet.seed,
                      unsigned(packet.events.size()), unsigned(packet.data.size()));
        for (const auto& event : packet.events) writer.Event(event.data(), unsigned(event.size()));
        writer.Data(packet.data.data(), unsigned(packet.data.size()));
        for (std::size_t player = 0; player < packet.records.size(); ++player)
            writer.Record(packet.machine, int(player), packet.records[player].data(), packet.connected[player]);
    }
    Require(!writer.Broken(), "the writer took every packet");
    return writer.Finish();
}

// A resumed game's start at the setup's end: whether it resumes, the goals of
// both sides and the clock's seconds.
constexpr std::size_t kResumeFields = 1 + 4 + 4 + 4;
// After it, a setup without stats has their empty block (its size, 0), then
// the series' games won when the match began, then what the series' games
// before it left in the match, then whether a party set's players are numbered
// by party and which computers' first players lead.
constexpr std::size_t kPartyFields = 2;
constexpr std::size_t kLeftFields = 1 + kPartyFields;
constexpr std::size_t kSeriesFields = 2 + kLeftFields;
constexpr std::size_t kTailFields = 4 + kSeriesFields;

// The stream as an older build wrote it: its setup without its last `count`
// bytes.
Bytes WithoutSetupEnd(const Bytes& stream, std::size_t count)
{
    Bytes older(stream.begin(), stream.end());
    const std::uint32_t setup_size = std::uint32_t(older[4]) | std::uint32_t(older[5]) << 8
        | std::uint32_t(older[6]) << 16 | std::uint32_t(older[7]) << 24;
    older.erase(older.begin() + 8 + setup_size - count, older.begin() + 8 + setup_size);
    const std::uint32_t shorter = setup_size - std::uint32_t(count);
    for (int byte = 0; byte < 4; ++byte) older[4 + byte] = std::uint8_t(shorter >> (8 * byte));
    return older;
}

// Plays the stream back the way the game reads it and compares.
void Replay(const Bytes& stream, const Setup& setup, const std::vector<Packet>& packets)
{
    StreamReader reader;
    std::string error;
    Require(reader.Open(stream.data(), stream.size(), error), "the reader opens the stream: " + error);
    const Setup& read = reader.GetSetup();
    Require(read.stadium == setup.stadium && read.home_team == setup.home_team && read.away_team == setup.away_team,
            "the teams and stadium come back");
    Require(std::memcmp(read.playing_sides, setup.playing_sides, sizeof setup.playing_sides) == 0,
            "the playing sides come back");
    Require(read.seed == setup.seed && read.tweaks == setup.tweaks && read.training == setup.training
                && read.training_item == setup.training_item && read.difficulty[1] == setup.difficulty[1]
                && read.cheats[1] == setup.cheats[1] && read.settings_flags[3] == 1 && read.score[0] == 3,
            "the setup's other fields come back");
    Require(read.steps * std::uint32_t(setup.machine_count) == packets.size(), "the step count is the packets'");
    for (const auto& packet : packets)
    {
        PacketHeader header;
        Require(reader.Header(packet.machine, header), "a packet's header: " + reader.Error());
        Require(header.frame == packet.frame, "the frame comes back");
        Require(header.remap == packet.remap, "the remap angle comes back");
        Require(header.checkpoint == (packet.frame % kCheckpointSteps == 0), "checkpoints every 25 frames");
        if (header.checkpoint)
            Require(header.checksum == packet.checksum && header.seed == packet.seed, "a checkpoint's values");
        Require(header.events == packet.events.size() && header.data_size == packet.data.size(),
                "the event and data counts come back");
        for (const auto& event : packet.events)
        {
            std::uint8_t data[kMaxEventSize];
            unsigned size = 0;
            Require(reader.Event(data, size), "an event");
            Require(size == event.size() && (!size || std::memcmp(data, event.data(), size) == 0), "the event's bytes");
        }
        std::uint8_t data[kMaxDataSize];
        Require(reader.Data(data, unsigned(packet.data.size())), "the network data");
        Require(packet.data.empty() || std::memcmp(data, packet.data.data(), packet.data.size()) == 0,
                "the network data's bytes");
        for (std::size_t player = 0; player < packet.records.size(); ++player)
        {
            std::uint8_t record[16];
            std::uint8_t connected = 0;
            Require(reader.Record(packet.machine, int(player), record, connected), "a record");
            Require(std::memcmp(record, packet.records[player].data(), 16) == 0
                        && connected == packet.connected[player],
                    "the record and its state come back");
        }
    }
    PacketHeader end;
    Require(!reader.Header(0, end) && reader.Error().empty(), "the stream ends cleanly");
}

void RoundTrips()
{
    const Setup offline = MakeSetup(1, 4);
    const auto match = MakeMatch(offline, 9000, 0, 1);
    const Bytes stream = Record(offline, match);
    Replay(stream, offline, match);
    // A three-minute match of four players: a few bytes a step before zlib.
    std::printf("offline 9000 steps: %zu bytes\n", stream.size());
    Require(stream.size() < 9000 * 12, "the stream stays compact");

    const Setup online = MakeSetup(2, 2);
    const auto networked = MakeMatch(online, 3000, 120, 2);
    Replay(Record(online, networked), online, networked);

    // No players at all (a machine of CPU teams), and a frame that starts late.
    Setup empty = MakeSetup(1, 0);
    const auto quiet = MakeMatch(empty, 100, 33, 3);
    Replay(Record(empty, quiet), empty, quiet);

    // The setup alone, without the steps.
    Setup setup;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), setup, error) && setup.steps == 9000, "ReadSetup");
}

// A network match's fields come back; a replay written before them (its
// setup ends at the score) reads as an offline match, as before.
void NetworkFields()
{
    Setup online = MakeSetup(2, 1);
    online.online = 1;
    online.set_tweaks = 0x80;
    online.sim_profile = 3;
    online.series = 1'795'000'123'456LL;
    online.series_game = 2;
    const auto match = MakeMatch(online, 200, 1, 5);
    const Bytes stream = Record(online, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error), "a network match's setup reads: " + error);
    Require(read.online == 1 && read.set_tweaks == 0x80 && read.sim_profile == 3
                && read.series == 1'795'000'123'456LL && read.series_game == 2,
            "a network match's fields come back");
    Replay(stream, online, match);

    // The same stream as an older build wrote it: the setup without the
    // network fields and what came after them (the count of skips, none, and
    // a resumed game's start).
    constexpr std::size_t kNetworkFields = 1 + 4 + 4 + 8 + 4 + 2 + kResumeFields + kTailFields;
    const Bytes older = WithoutSetupEnd(stream, kNetworkFields);
    Setup old;
    Require(ReadSetup(older.data(), older.size(), old, error), "an older replay's setup reads: " + error);
    Require(old.online == 0 && old.set_tweaks == 0 && old.sim_profile == 0 && old.series == 0
                && old.series_game == 0 && old.seed == online.seed && old.score[1] == online.score[1],
            "an older replay is an offline match with its own fields");
    StreamReader reader;
    Require(reader.Open(older.data(), older.size(), error), "an older replay opens: " + error);
}

// The parts of cutscenes skipped come back with the setup; a live stream's
// start names none (they go beside it, as they happen); a replay from before
// them has none.
void CutsceneSkips()
{
    Setup setup = MakeSetup(2, 1);
    setup.online = 1;
    setup.series_game = 2;
    setup.skip_count = 3;
    setup.skips[0] = {0, 150};
    setup.skips[1] = {2, 0};
    setup.skips[2] = {7, 65535};
    const auto match = MakeMatch(setup, 120, 1, 13);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error), "a setup with skips reads: " + error);
    Require(read.skip_count == 3 && read.skips[0].section == 0 && read.skips[0].after == 150
                && read.skips[1].section == 2 && read.skips[1].after == 0 && read.skips[2].section == 7
                && read.skips[2].after == 65535 && read.series_game == 2,
            "the parts skipped come back, after the fields before them");
    Replay(stream, setup, match);

    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes a setup with skips");
    Bytes start;
    writer.StartBytes(start, true);
    Setup live;
    Require(ReadSetup(start.data(), start.size(), live, error) && live.skip_count == 0 && live.series_game == 2,
            "a live stream's start names no skips");

    // No more than kMaxSkips are kept.
    Setup many = setup;
    many.skip_count = std::uint16_t(kMaxSkips + 5);
    for (int n = 0; n < kMaxSkips; ++n) many.skips[n] = {std::uint16_t(n), std::uint16_t(n * 3)};
    const Bytes full = Record(many, MakeMatch(many, 30, 1, 2));
    Require(ReadSetup(full.data(), full.size(), read, error) && read.skip_count == kMaxSkips
                && read.skips[kMaxSkips - 1].section == kMaxSkips - 1,
            "at most kMaxSkips are kept");

    // A replay from before skips: its setup ends at the network fields.
    setup.skip_count = 0;
    const Bytes none = Record(setup, match);
    const Bytes older = WithoutSetupEnd(none, 2 + kResumeFields + kTailFields);
    Require(ReadSetup(older.data(), older.size(), read, error) && read.skip_count == 0 && read.series_game == 2,
            "a replay from before skips has none: " + error);
    Replay(older, setup, match);
}

// A tournament set's game that went on from one that broke off: its start
// (goals and clock) comes back, in a live stream's start too; a replay from
// before it starts from 0-0.
void ResumedGames()
{
    Setup setup = MakeSetup(2, 1);
    setup.online = 1;
    setup.series_game = 3;
    setup.skip_count = 1;
    setup.skips[0] = {4, 20};
    setup.resumes = 1;
    setup.start_score[0] = 2;
    setup.start_score[1] = 1;
    setup.start_seconds = 140.5f;
    const auto match = MakeMatch(setup, 90, 1, 21);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error), "a resumed game's setup reads: " + error);
    Require(read.resumes == 1 && read.start_score[0] == 2 && read.start_score[1] == 1
                && read.start_seconds == 140.5f && read.skip_count == 1 && read.skips[0].after == 20,
            "a resumed game's start comes back, after the skips");
    Replay(stream, setup, match);

    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes a resumed game's setup");
    Bytes start;
    writer.StartBytes(start, true);
    Setup live;
    Require(ReadSetup(start.data(), start.size(), live, error) && live.resumes == 1 && live.start_score[0] == 2
                && live.start_seconds == 140.5f && live.skip_count == 0,
            "a live stream's start says where the game started");

    const Bytes older = WithoutSetupEnd(stream, kResumeFields + kTailFields);
    Require(ReadSetup(older.data(), older.size(), read, error) && read.resumes == 0 && read.start_score[0] == 0
                && read.start_seconds == 0.0f && read.skip_count == 1,
            "a replay from before resumed games starts from 0-0: " + error);
}

// A match's stats (tweak patch 0085): the totals, names, field and moments
// come back; a live stream's start and a replay from before them have none;
// a damaged or later stats block is left out while the match still plays.
MatchStats MakeStats()
{
    MatchStats stats;
    stats.kept = 1;
    std::strcpy(stats.names[0], "Anosch");
    std::strcpy(stats.names[1], "Zo\xC3\xAB");
    stats.name_kinds[0] = kNameProfile;
    stats.name_kinds[1] = kNameMii;
    for (int n = 0; n < 5; ++n) stats.field[n] = 10.0f + float(n);
    stats.first_frame = 120;
    stats.counts[0][0][5] = 2;      // regular goals
    stats.counts[0][3][18] = 7;     // hits
    stats.counts[1][4][22] = 12345; // possession, hundredths
    stats.counts[1][0][38] = 1;
    stats.event_count = 3;
    stats.events[0] = {130, 2.5f, 11, 0, 0, 2, 0, 1, 0, 0.0f, 0.0f};
    stats.events[1] = {200, -1.0f, 25, 1, 3, 4, 0, 3, 0, -4.5f, 7.25f};
    stats.events[2] = {250, 61.0f, 11, 1, -1, -1, 6, 2, kOwnGoal, 0.0f, 0.0f};
    return stats;
}

void Stats()
{
    Setup setup = MakeSetup(1, 2);
    setup.stats = MakeStats();
    const auto match = MakeMatch(setup, 60, 120, 31);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error) && read.stats.kept, "the stats read: " + error);
    const MatchStats& stats = read.stats;
    Require(std::string(stats.names[0]) == "Anosch" && std::string(stats.names[1]) == "Zo\xC3\xAB"
                && stats.name_kinds[0] == kNameProfile && stats.name_kinds[1] == kNameMii,
            "the names come back");
    Require(stats.field[0] == 10.0f && stats.field[4] == 14.0f && stats.first_frame == 120, "the field comes back");
    Require(std::memcmp(stats.counts, setup.stats.counts, sizeof stats.counts) == 0, "the totals come back");
    Require(stats.event_count == 3, "the moments come back");
    for (int n = 0; n < 3; ++n)
    {
        const StatEvent& a = stats.events[n];
        const StatEvent& b = setup.stats.events[n];
        Require(a.frame == b.frame && a.clock == b.clock && a.stat == b.stat && a.side == b.side
                    && a.player == b.player && a.other == b.other && a.kind == b.kind && a.count == b.count
                    && a.flags == b.flags && a.x == b.x && a.y == b.y,
                "moment " + std::to_string(n) + " comes back");
    }
    Replay(stream, setup, match);

    // A live stream's start: no stats, the same bytes as a setup without them.
    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes a setup with stats");
    Bytes start, plain_start;
    writer.StartBytes(start, true);
    Setup plain = setup;
    plain.stats = MatchStats{};
    StreamWriter plain_writer;
    Require(plain_writer.Begin(plain), "the writer takes a setup without stats");
    plain_writer.StartBytes(plain_start, true);
    Require(start == plain_start, "a live stream's start has no stats");

    // Before stats: the setup ends at the resumed game's start.
    const Bytes none = Record(plain, match);
    Require(ReadSetup(none.data(), none.size(), read, error) && !read.stats.kept,
            "a replay without stats reads none: " + error);
    Replay(none, plain, match);
    const std::size_t block_at = 8 + (std::size_t(none[4]) | std::size_t(none[5]) << 8) - kTailFields;

    // A stats block of a later version, and one that claims too many
    // moments: left out, the rest reads.
    Bytes later(stream);
    later[block_at + 4] = 2;
    Require(ReadSetup(later.data(), later.size(), read, error) && !read.stats.kept && read.resumes == setup.resumes,
            "stats of a later version are left out: " + error);
    Replay(later, setup, match);
    Bytes many(stream);
    const std::size_t block_size = std::size_t(many[block_at]) | std::size_t(many[block_at + 1]) << 8;
    const std::size_t count_at = block_at + 4 + block_size - 2 - 3 * 24;
    Require(many[count_at] == 3 && many[count_at + 1] == 0, "the moment count sits before the moments");
    many[count_at] = 0xFF;
    many[count_at + 1] = 0xFF;
    Require(ReadSetup(many.data(), many.size(), read, error) && !read.stats.kept,
            "too many moments are refused: " + error);
    // A block longer than the setup: the stats are left out.
    Bytes cut(stream);
    cut[block_at] = 0xFF;
    cut[block_at + 1] = 0xFF;
    Require(ReadSetup(cut.data(), cut.size(), read, error) && !read.stats.kept, "a cut stats block reads none");

    // The file's header: the names and that the stream has stats.
    FileInfo info;
    info.build = "1.2.0";
    info.game_id = "R4QE01";
    Summarize(setup, info);
    Require(info.stats && info.names[0] == "Anosch" && info.name_kinds[1] == kNameMii, "the summary has the names");
    const auto file = EncodeFile(info, stream.data(), stream.size());
    FileInfo back;
    Require(DecodeFileInfo(file.data(), file.size(), back, error), "the named file reads: " + error);
    Require(back.stats && back.names[0] == "Anosch" && back.names[1] == "Zo\xC3\xAB"
                && back.name_kinds[0] == kNameProfile && back.name_kinds[1] == kNameMii && back.score[0] == 3,
            "the file's header has the names");
    FileInfo unnamed;
    Summarize(plain, unnamed);
    const auto plain_file = EncodeFile(unnamed, none.data(), none.size());
    Require(DecodeFileInfo(plain_file.data(), plain_file.size(), back, error) && !back.stats && back.names[0].empty(),
            "a file without stats has no names: " + error);
}

// A set's sides of two players (2v2, co-op): each side's partner comes back
// in the stats and the file's header; a local player 2 shows as a guest, the
// CPU's side of a co-op set as the CPU; damaged partners are left out with
// the stats kept; a replay without partners keeps its old bytes.
void PartyNames()
{
    // Three computers: 0 and 1 the home party (0 leads), 2 the away leader
    // with a local player 2.
    Setup setup = MakeSetup(3, 1);
    setup.player_counts[2] = 2;
    for (int pad = 0; pad < 16; ++pad) setup.playing_sides[pad] = -1;
    setup.playing_sides[0] = 0;
    setup.playing_sides[4] = 0;
    setup.playing_sides[8] = 1;
    setup.playing_sides[9] = 1;
    setup.online = 1;
    setup.stats = MakeStats();
    std::strcpy(setup.stats.names[0], "einBirnenbaum");
    std::strcpy(setup.stats.names[1], "BKXO");
    setup.stats.name_kinds[1] = kNameProfile;
    std::strcpy(setup.stats.partners[0], "Zo\xC3\xAB");
    setup.stats.partner_kinds[0] = kNameProfile;
    const auto match = MakeMatch(setup, 40, 1, 23);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error) && read.stats.kept
                && std::string(read.stats.partners[0]) == "Zo\xC3\xAB" && read.stats.partner_kinds[0] == kNameProfile
                && read.stats.partners[1][0] == 0 && read.stats.partner_kinds[1] == kNameNone
                && read.stats.event_count == 3,
            "the partners come back after the moments: " + error);
    Replay(stream, setup, match);
    Require(PartnerKind(read, 0) == kNameProfile && PartnerKind(read, 1) == kNameGuest && NameKind(read, 1) == kNameProfile,
            "a named partner, and a guest where two shared the away computer");

    FileInfo info;
    info.build = "1.2.11";
    info.game_id = "R4QE01";
    Summarize(read, info);
    Require(info.partners[0] == "Zo\xC3\xAB" && info.partner_kinds[0] == kNameProfile && info.partners[1].empty()
                && info.partner_kinds[1] == kNameGuest,
            "the summary has the partners");
    const auto file = EncodeFile(info, stream.data(), stream.size());
    FileInfo back;
    Require(DecodeFileInfo(file.data(), file.size(), back, error) && back.names[0] == "einBirnenbaum"
                && back.names[1] == "BKXO" && back.partners[0] == "Zo\xC3\xAB" && back.partner_kinds[0] == kNameProfile
                && back.partners[1].empty() && back.partner_kinds[1] == kNameGuest,
            "the file's header has the partners: " + error);

    // Damaged partners (a name longer than the block): left out, the stats kept.
    Setup unstated = setup;
    unstated.stats = MatchStats{};
    const Bytes none = Record(unstated, match);
    const std::size_t block_at = 8 + (std::size_t(none[4]) | std::size_t(none[5]) << 8) - kTailFields;
    const std::size_t block_size = std::size_t(stream[block_at]) | std::size_t(stream[block_at + 1]) << 8;
    Bytes damaged(stream);
    damaged[block_at + 4 + block_size - 1] = 40; // away's partner: 40 bytes, none there
    Require(ReadSetup(damaged.data(), damaged.size(), read, error) && read.stats.kept && read.stats.event_count == 3
                && read.stats.partner_kinds[0] == kNameNone && read.stats.partners[0][0] == 0,
            "damaged partners are left out: " + error);

    // Without partners the block is as before them: it ends with the moments.
    Setup single = setup;
    single.stats.partner_kinds[0] = kNameNone;
    single.stats.partners[0][0] = 0;
    const Bytes plain = Record(single, match);
    Require(plain.size() + (2 + 4) + 2 == stream.size(), "a block without partners has no bytes for them");

    // Co-op: the party's two computers home, the CPU away.
    Setup coop = MakeSetup(2, 1);
    for (int pad = 0; pad < 16; ++pad) coop.playing_sides[pad] = -1;
    coop.playing_sides[0] = 0;
    coop.playing_sides[4] = 0;
    coop.online = 1;
    coop.stats = MakeStats();
    coop.stats.names[1][0] = 0;
    coop.stats.name_kinds[1] = kNameNone;
    std::strcpy(coop.stats.partners[0], "Partner");
    coop.stats.partner_kinds[0] = kNameProfile;
    FileInfo coop_info;
    Summarize(coop, coop_info);
    Require(coop_info.name_kinds[1] == kNameCpu && coop_info.names[1].empty() && coop_info.partner_kinds[1] == kNameNone
                && coop_info.names[0] == "Anosch" && coop_info.partners[0] == "Partner",
            "a co-op set: the party home, the CPU away");
    const auto coop_stream = Record(coop, MakeMatch(coop, 10, 1, 5));
    const auto coop_file = EncodeFile(coop_info, coop_stream.data(), coop_stream.size());
    Require(DecodeFileInfo(coop_file.data(), coop_file.size(), back, error) && back.name_kinds[1] == kNameCpu
                && back.names[1].empty() && back.partners[0] == "Partner",
            "the file's header says the CPU: " + error);

    // Offline, two players at the one computer have no names: no guest.
    Setup couch = MakeSetup(1, 2);
    couch.playing_sides[1] = 0;
    couch.stats = MakeStats();
    couch.stats.names[0][0] = couch.stats.names[1][0] = 0;
    couch.stats.name_kinds[0] = couch.stats.name_kinds[1] = kNameNone;
    Require(PartnerKind(couch, 0) == kNameNone && NameKind(couch, 1) == kNameNone, "an offline match has no names");

    // The longest header (a long build, four names of the most bytes) reads
    // from the header alone.
    FileInfo longest = info;
    longest.build = std::string(200, 'b');
    for (int side = 0; side < 2; ++side)
    {
        longest.names[side] = std::string(kMaxNameBytes - 1, char('m' + side));
        longest.partners[side] = std::string(kMaxNameBytes - 1, char('p' + side));
        longest.partner_kinds[side] = kNameProfile;
    }
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("recharged-party-test-" + std::to_string(std::random_device{}()));
    const fs::path path = WriteReplay(folder, "replay_long.msc", EncodeFile(longest, stream.data(), stream.size()),
                                      error);
    Require(!path.empty() && ReadReplayInfo(path, back, error) && back.partners[1] == longest.partners[1]
                && back.names[1] == longest.names[1],
            "the longest header reads alone: " + error);
    fs::remove_all(folder);
}

// The series' games won when the match began (a set's game 2 or 3): they
// come back, in a live stream's start too, and after stats; a replay from
// before them does not know them, and the rest of it reads as before.
void SeriesStanding()
{
    Setup setup = MakeSetup(2, 1);
    setup.online = 1;
    setup.series_game = 3;
    setup.series_won[0] = 1;
    setup.series_won[1] = 1;
    const auto match = MakeMatch(setup, 60, 1, 41);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error) && read.series_won[0] == 1
                && read.series_won[1] == 1 && !read.stats.kept,
            "the series standing comes back: " + error);
    Replay(stream, setup, match);

    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes a setup with a series standing");
    Bytes start;
    writer.StartBytes(start, true);
    Setup live;
    Require(ReadSetup(start.data(), start.size(), live, error) && live.series_won[0] == 1 && live.series_won[1] == 1,
            "a live stream's start says how the series stood");

    Setup counted = setup;
    counted.stats = MakeStats();
    counted.series_won[0] = 0;
    counted.series_won[1] = 2;
    const Bytes with_stats = Record(counted, match);
    Require(ReadSetup(with_stats.data(), with_stats.size(), read, error) && read.stats.kept
                && read.stats.event_count == 3 && read.series_won[0] == 0 && read.series_won[1] == 2,
            "the series standing comes after the stats: " + error);

    Setup unknown = setup;
    unknown.series_won[0] = unknown.series_won[1] = -1;
    const Bytes none = Record(unknown, match);
    Require(ReadSetup(none.data(), none.size(), read, error) && read.series_won[0] == -1 && read.series_won[1] == -1,
            "a standing not known stays so");

    // Before the standing: a setup that ends at its stats (an empty block),
    // and one that ends at a resumed game's start (a live stream's, before
    // the empty block).
    const Bytes older = WithoutSetupEnd(stream, kSeriesFields);
    Require(ReadSetup(older.data(), older.size(), read, error) && read.series_won[0] == -1
                && read.series_won[1] == -1 && read.series_game == 3,
            "a replay from before it does not know it: " + error);
    Replay(older, setup, match);
    const Bytes oldest = WithoutSetupEnd(stream, kTailFields);
    Require(ReadSetup(oldest.data(), oldest.size(), read, error) && read.series_won[0] == -1 && !read.stats.kept,
            "nor one from before the empty stats block: " + error);
    const Bytes older_stats = WithoutSetupEnd(with_stats, kSeriesFields);
    Require(ReadSetup(older_stats.data(), older_stats.size(), read, error) && read.stats.kept
                && read.series_won[0] == -1,
            "a replay with stats from before it keeps its stats: " + error);

    // A standing out of range is not known.
    Bytes wild(stream);
    const std::size_t setup_end = 8 + (std::size_t(wild[4]) | std::size_t(wild[5]) << 8);
    wild[setup_end - kSeriesFields] = 50;
    Require(ReadSetup(wild.data(), wild.size(), read, error) && read.series_won[0] == -1 && read.series_won[1] == 1,
            "a standing out of range is not known");
}

// What the set's games before left in the match: it comes back, in a live
// stream's start too; a replay from before it does not know, and the rest of
// it reads as before.
void LeftFromTheSet()
{
    Setup setup = MakeSetup(2, 1);
    setup.online = 1;
    setup.series_game = 2;
    setup.series_won[0] = 1;
    setup.series_won[1] = 0;
    const auto match = MakeMatch(setup, 60, 1, 41);
    Setup read;
    std::string error;
    for (const int left : {-1, 0, kLeftChomp, kLeftGoalLine, kLeftAll})
    {
        setup.left = std::int16_t(left);
        const Bytes stream = Record(setup, match);
        Require(ReadSetup(stream.data(), stream.size(), read, error) && read.left == left,
                "what the set left comes back: " + error);
        Replay(stream, setup, match);
        StreamWriter writer;
        Require(writer.Begin(setup), "the writer takes a setup with something left");
        Bytes start;
        writer.StartBytes(start, true);
        Require(ReadSetup(start.data(), start.size(), read, error) && read.left == left,
                "a live stream's start says what the set left");

        const Bytes older = WithoutSetupEnd(stream, kLeftFields);
        Require(ReadSetup(older.data(), older.size(), read, error) && read.left == -1 && read.series_won[0] == 1
                    && read.series_won[1] == 0,
                "a replay from before it does not know it: " + error);
        Replay(older, setup, match);
    }
    // What this build does not know is nothing of what it does.
    Bytes wild = Record(setup, match);
    wild[8 + (std::size_t(wild[4]) | std::size_t(wild[5]) << 8) - kLeftFields] = 0x10 | kLeftChomp;
    Require(ReadSetup(wild.data(), wild.size(), read, error) && read.left == kLeftChomp,
            "something a later build knows is left out");
}

// Both players send a match's live stream and the server puts their bytes
// together by offset, each from whoever sends it first: whatever versions the
// two run, the steps must stand at the same place. A start of another size
// than 1.2.8's freezes the picture of everyone who watches a match between it
// and a later version.
void LiveStartSize()
{
    constexpr std::size_t kLiveStart = 254;
    Setup setup = MakeSetup(2, 1);
    setup.online = 1;
    setup.series_game = 2;
    const auto match = MakeMatch(setup, 60, 1, 41);
    const auto live = [&](int left, int machine, bool counted, int leaders = 0) {
        Setup own = setup;
        own.left = std::int16_t(left);
        own.party_numbers = leaders ? 1 : 0;
        own.party_leaders = std::uint8_t(leaders);
        own.local_machine = machine;
        if (counted) own.stats = MakeStats();
        own.skip_count = counted ? 3 : 0;
        StreamWriter writer;
        Require(writer.Begin(own), "the writer takes a player's setup");
        Bytes bytes;
        writer.StartBytes(bytes, true);
        Require(bytes.size() == kLiveStart,
                "a live stream's start keeps its size: " + std::to_string(bytes.size()) + " bytes");
        const Bytes file = Record(own, match);
        const std::size_t steps = 8 + (std::size_t(file[4]) | std::size_t(file[5]) << 8);
        bytes.insert(bytes.end(), file.begin() + std::ptrdiff_t(steps), file.end());
        return bytes;
    };
    // A party set's has its leaders beside what the set left, as long as any.
    Setup party;
    std::string why;
    const Bytes numbered = live(kLeftAll, 0, false, 0b1001);
    Require(ReadSetup(numbered.data(), numbered.size(), party, why) && party.online == 1 && party.left == kLeftAll
                && party.party_numbers == 1 && party.party_leaders == 0b1001,
            "a party set's live start says its leaders and what the set left: " + why);
    // One that does not know what the set left (an older version), one that does.
    const Bytes home = live(-1, 0, false), away = live(kLeftAll, 1, true);
    Require(home.size() == away.size(), "both players' live streams are as long");
    Bytes merged;
    for (bool turn = false; merged.size() < home.size(); turn = !turn)
    {
        const Bytes& from = turn ? away : home;
        const std::size_t end = std::min(from.size(), merged.size() + 300);
        merged.insert(merged.end(), from.begin() + std::ptrdiff_t(merged.size()), from.begin() + std::ptrdiff_t(end));
    }
    Require(std::equal(merged.begin() + kLiveStart, merged.end(), home.begin() + kLiveStart, home.end()),
            "the bytes put together are either player's steps");
    StreamReader reader;
    std::string error;
    Require(reader.Open(merged.data(), merged.size(), error) && reader.GetSetup().online == 1
                && reader.SkipWholeSteps(1000) == 60 && reader.StepsAhead(1) == 0,
            "every step of them can be watched: " + error);
}

// A party set's player numbers come back, as each computer saw them: its own
// party 1 and 2, the other 3 and 4, a party's leader first.
void PartyNumbers()
{
    // Three computers: 0 (one player, side 1, not a leader), 1 (two players,
    // side 0), 2 (one player, side 1, the leader of 0 and 2's party).
    Setup setup = MakeSetup(3, 1);
    setup.player_counts[1] = 2;
    for (int pad = 0; pad < 16; ++pad) setup.playing_sides[pad] = -1;
    setup.playing_sides[0] = 1;
    setup.playing_sides[4] = 0;
    setup.playing_sides[5] = 0;
    setup.playing_sides[8] = 1;
    setup.online = 1;
    setup.party_numbers = 1;
    setup.party_leaders = 0b110;
    setup.local_machine = 1;
    const auto match = MakeMatch(setup, 120, 1, 17);
    const Bytes stream = Record(setup, match);
    Setup read;
    std::string error;
    Require(ReadSetup(stream.data(), stream.size(), read, error) && read.party_numbers == 1
                && read.party_leaders == 0b110,
            "the party numbers come back: " + error);
    Replay(stream, setup, match);
    Require(PartyPlayerNumber(read, 1, 0) == 0 && PartyPlayerNumber(read, 1, 1) == 1
                && PartyPlayerNumber(read, 2, 0) == 2 && PartyPlayerNumber(read, 0, 0) == 3,
            "computer 1 numbers its own two players 1 and 2, the other party's leader 3");
    read.local_machine = 2;
    Require(PartyPlayerNumber(read, 2, 0) == 0 && PartyPlayerNumber(read, 0, 0) == 1
                && PartyPlayerNumber(read, 1, 0) == 2 && PartyPlayerNumber(read, 1, 1) == 3,
            "computer 2 numbers its party 1 and 2, the other computer's players 3 and 4");
    Require(PartyPlayerNumber(read, 3, 0) == -1 && PartyPlayerNumber(read, 0, 1) == -1
                && PartyPlayerNumber(read, -1, 0) == -1,
            "no number for a computer or a player not in the match");

    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes a numbered party set");
    Bytes start;
    writer.StartBytes(start, true);
    Setup live;
    Require(ReadSetup(start.data(), start.size(), live, error) && live.party_numbers == 1
                && live.party_leaders == 0b110,
            "a live stream's start carries the party numbers");

    // Four computers, one player each: 0 and 3 lead, 0 and 1 on side 0.
    Setup four = MakeSetup(4, 1);
    for (int pad = 0; pad < 16; ++pad) four.playing_sides[pad] = -1;
    four.playing_sides[0] = 0;
    four.playing_sides[4] = 0;
    four.playing_sides[8] = 1;
    four.playing_sides[12] = 1;
    four.party_numbers = 1;
    four.party_leaders = 0b1001;
    four.local_machine = 1;
    Require(PartyPlayerNumber(four, 0, 0) == 0 && PartyPlayerNumber(four, 1, 0) == 1
                && PartyPlayerNumber(four, 3, 0) == 2 && PartyPlayerNumber(four, 2, 0) == 3,
            "four computers: each party's leader first");

    // A computer whose two players are one party (co-op against one player).
    Setup coop = MakeSetup(2, 1);
    coop.player_counts[0] = 2;
    for (int pad = 0; pad < 16; ++pad) coop.playing_sides[pad] = -1;
    coop.playing_sides[0] = 1;
    coop.playing_sides[1] = 1;
    coop.playing_sides[4] = 0;
    coop.party_numbers = 1;
    coop.party_leaders = 0b11;
    coop.local_machine = 1;
    Require(PartyPlayerNumber(coop, 1, 0) == 0 && PartyPlayerNumber(coop, 0, 0) == 2
                && PartyPlayerNumber(coop, 0, 1) == 3,
            "co-op: the other computer's players 3 and 4");

    // Not numbered: a 1v1 set, a replay from before the numbers, bad values.
    Setup plain = setup;
    plain.party_numbers = 0;
    plain.party_leaders = 0;
    const Bytes one = Record(plain, match);
    Require(ReadSetup(one.data(), one.size(), read, error) && read.party_numbers == 0
                && PartyPlayerNumber(read, 1, 0) == -1,
            "a set without a party keeps the game's numbers");
    const Bytes older = WithoutSetupEnd(stream, kPartyFields);
    Require(ReadSetup(older.data(), older.size(), read, error) && read.party_numbers == 0
                && read.party_leaders == 0 && PartyPlayerNumber(read, 1, 0) == -1,
            "a replay from before the numbers keeps the game's: " + error);
    Replay(older, setup, match);
    Bytes wild(stream);
    const std::size_t setup_end = 8 + (std::size_t(wild[4]) | std::size_t(wild[5]) << 8);
    wild[setup_end - 2] = 7;
    Require(ReadSetup(wild.data(), wild.size(), read, error) && read.party_numbers == 0 && read.party_leaders == 0,
            "a numbering value not known is dropped");
    wild = stream;
    wild[setup_end - 1] = 0x30;
    Require(ReadSetup(wild.data(), wild.size(), read, error) && read.party_numbers == 0 && read.party_leaders == 0,
            "leaders past four computers are dropped");
}

// A network match's live stream: written as it is played (its start as the
// match begins, then each whole step), read while it still arrives.
void LiveStreams()
{
    const Setup setup = MakeSetup(2, 1);
    const auto packets = MakeMatch(setup, 1200, 1000, 41);
    StreamWriter writer;
    Require(writer.Begin(setup), "the writer takes the setup");
    Bytes start;
    writer.StartBytes(start);
    std::vector<std::size_t> boundaries{0}; // the steps' bytes after each whole step
    for (std::size_t at = 0; at < packets.size(); at += 2)
    {
        for (std::size_t machine = 0; machine < 2; ++machine)
        {
            const Packet& packet = packets[at + machine];
            writer.Header(packet.machine, packet.remap, packet.checksum, packet.frame, packet.seed,
                          unsigned(packet.events.size()), unsigned(packet.data.size()));
            for (const auto& event : packet.events) writer.Event(event.data(), unsigned(event.size()));
            writer.Data(packet.data.data(), unsigned(packet.data.size()));
            for (std::size_t player = 0; player < packet.records.size(); ++player)
                writer.Record(packet.machine, int(player), packet.records[player].data(), packet.connected[player]);
        }
        writer.Settle();
        Require(writer.StepBytes().size() >= boundaries.back(), "the steps only grow");
        boundaries.push_back(writer.StepBytes().size());
    }
    Bytes live = start;
    live.insert(live.end(), writer.StepBytes().begin(), writer.StepBytes().end());
    const Bytes finished = writer.Finish();
    Setup final_setup;
    std::string error;
    Require(ReadSetup(finished.data(), finished.size(), final_setup, error) && final_setup.steps == 1200,
            "the finished stream counts its steps");
    const std::size_t final_start = finished.size() - (boundaries.back());
    Require(std::equal(finished.begin() + std::ptrdiff_t(final_start), finished.end(), live.begin() + std::ptrdiff_t(start.size()),
                       live.end()),
            "the live stream's steps are the finished stream's");
    Setup live_setup;
    Require(ReadSetup(live.data(), live.size(), live_setup, error) && live_setup.steps == 0
                && live_setup.stadium == setup.stadium,
            "the live stream starts with the setup as the match began");

    // Read while it arrives, in pieces cut anywhere: never into a step that
    // has not arrived whole.
    std::mt19937 random(7);
    StreamReader reader;
    std::size_t have = start.size() + 1 + random() % 40;
    Require(reader.Open(live.data(), have, error), "the start opens the live stream: " + error);
    // A reader of its own keeps count of the whole steps that have arrived,
    // moving on in portions of any size, never into a step halfway.
    StreamReader arrived;
    Require(arrived.Open(live.data(), have, error) && arrived.Position() == start.size(), "a second reader opens it");
    std::size_t read_steps = 0;
    std::size_t packet = 0;
    while (read_steps < 1200)
    {
        const int ahead = reader.StepsAhead(5000);
        std::size_t whole = 0;
        while (whole + read_steps < 1200 && start.size() + boundaries[read_steps + whole + 1] <= have) ++whole;
        Require(std::size_t(ahead) == whole, "the steps ahead are those that arrived whole");
        arrived.Grow(have);
        while (arrived.SkipWholeSteps(1 + int(random() % 50)) > 0) {}
        Require(arrived.Step() == read_steps + whole && arrived.Error().empty()
                    && arrived.Position() == start.size() + boundaries[arrived.Step()],
                "the other reader counts the steps that arrived whole");
        for (int step = 0; step < ahead; ++step)
            for (int machine = 0; machine < 2; ++machine, ++packet)
            {
                PacketHeader header;
                Require(reader.Header(machine, header) && header.frame == packets[packet].frame,
                        "a live step reads: " + reader.Error());
                std::uint8_t data[300];
                unsigned size = 0;
                for (std::size_t event = 0; event < header.events; ++event) Require(reader.Event(data, size), "an event");
                Require(reader.Data(data, header.data_size), "the network data");
                std::uint8_t record[16], connected = 0;
                Require(reader.Record(machine, 0, record, connected)
                            && std::memcmp(record, packets[packet].records[0].data(), 16) == 0,
                        "the record");
            }
        read_steps += std::size_t(ahead);
        Require(reader.Error().empty(), "no step was read before it arrived");
        if (have == live.size()) break;
        have = std::min(live.size(), have + 1 + random() % 300);
        reader.Grow(have);
    }
    Require(read_steps == 1200 && reader.StepsAhead(1) == 0, "the whole live stream reads");

    // The ring the module hands it over in.
    LiveRing<1024> ring;
    std::uint8_t payload[600];
    for (std::size_t n = 0; n < sizeof payload; ++n) payload[n] = std::uint8_t(n * 7);
    std::vector<std::uint8_t> out(4096);
    std::uint32_t sent = 0, received = 0;
    for (int round = 0; round < 200; ++round)
    {
        const std::uint32_t size = std::uint32_t(random() % 400);
        if (ring.Put(kLiveData, sent, payload, size)) ++sent;
        else Require(sent > received, "only a ring holding messages refuses one");
        if (random() % 2)
        {
            const std::size_t capacity = kLiveHeaderSize + std::size_t(random() % 700);
            const std::size_t taken = ring.Take(out.data(), capacity);
            Require(taken <= capacity, "Take stays in its buffer");
            std::size_t at = 0;
            LiveMessage message;
            while (NextLiveMessage(out.data(), taken, at, message))
            {
                Require(message.kind == kLiveData && message.stream == received++, "messages come in order");
                Require(std::memcmp(message.data, payload, message.size) == 0, "a message's bytes come back");
            }
            Require(at == taken, "Take copies whole messages only");
        }
    }
    Require(!ring.Put(kLiveData, 0, payload, std::uint32_t(kLiveMostData + 1)), "a message over the most is refused");
}

void Refusals()
{
    const Setup setup = MakeSetup(1, 2);
    const auto match = MakeMatch(setup, 400, 0, 4);
    const Bytes stream = Record(setup, match);
    std::string error;
    StreamReader reader;
    // Every cut ends the reader without reading past the end.
    for (std::size_t cut = 0; cut < stream.size(); cut += 7)
    {
        if (!reader.Open(stream.data(), cut, error)) continue;
        PacketHeader header;
        std::uint8_t record[16], data[kMaxDataSize], connected;
        unsigned size;
        while (reader.Header(0, header))
        {
            for (unsigned event = 0; event < header.events; ++event) reader.Event(data, size);
            reader.Data(data, header.data_size);
            for (int player = 0; player < 2; ++player) reader.Record(0, player, record, connected);
        }
    }
    Require(true, "cut streams stop");
    // Damaged bytes anywhere: refused or read to an end, never past it.
    std::mt19937 random(5);
    for (int trial = 0; trial < 2000; ++trial)
    {
        Bytes damaged = stream;
        for (int n = 0; n < 4; ++n) damaged[random() % damaged.size()] = std::uint8_t(random());
        if (!reader.Open(damaged.data(), damaged.size(), error)) continue;
        PacketHeader header;
        std::uint8_t record[16], data[kMaxDataSize], connected;
        unsigned size;
        while (reader.Header(0, header))
        {
            for (unsigned event = 0; event < header.events; ++event) reader.Event(data, size);
            reader.Data(data, header.data_size);
            for (int player = 0; player < 2; ++player) reader.Record(0, player, record, connected);
        }
    }
    Require(true, "damaged streams stop");
    // Out of order reads are errors.
    Require(reader.Open(stream.data(), stream.size(), error), "reopen");
    std::uint8_t record[16], connected;
    Require(!reader.Record(0, 0, record, connected) && !reader.Error().empty(), "a record before its header");
    // An unknown version is refused with a reason.
    Bytes future = stream;
    future[0] = 99;
    Require(!reader.Open(future.data(), future.size(), error) && !error.empty(), "a newer stream version");
    // The writer refuses counts out of range and packets out of order.
    StreamWriter writer;
    Setup wrong = setup;
    wrong.machine_count = 5;
    Require(!writer.Begin(wrong), "five machines");
    Require(writer.Begin(setup), "begin");
    const std::uint8_t bytes[16] = {};
    writer.Header(0, 0, 0, 0, 0, 0, 0);
    writer.Record(0, 1, bytes, 1); // player 0 missing
    Require(writer.Broken(), "a record out of order breaks the stream");
    Setup kept;
    const Bytes partial = writer.Finish();
    Require(ReadSetup(partial.data(), partial.size(), kept, error) && kept.steps == 0, "what came before is kept");
}

void Files()
{
    const Setup setup = MakeSetup(1, 4);
    const Bytes stream = Record(setup, MakeMatch(setup, 9000, 0, 6));
    FileInfo info;
    info.build = "1.2.0+gabcdef";
    info.game_id = "R4QP01";
    info.revision = 2;
    info.created = 1795302000;
    Setup finished = setup;
    finished.steps = 9000;
    finished.home_team = 4;
    finished.away_team = 11;
    finished.stadium = 7;
    finished.score[0] = 3;
    finished.score[1] = 1;
    finished.training = 1;
    Summarize(finished, info);
    const auto file = EncodeFile(info, stream.data(), stream.size());
    std::printf("offline 9000 steps packed: %zu bytes\n", file.size());
    FileInfo read;
    std::vector<std::uint8_t> unpacked;
    std::string error;
    Require(DecodeFile(file.data(), file.size(), read, unpacked, error), "the file decodes: " + error);
    Require(read.build == info.build && read.game_id == "R4QP01" && read.revision == 2 && read.created == info.created,
            "the file's header comes back");
    Require(unpacked.size() == stream.size() && std::memcmp(unpacked.data(), stream.data(), stream.size()) == 0,
            "the stream comes back");
    Require(read.steps == 9000 && read.home_team == 4 && read.away_team == 11 && read.stadium == 7
                && read.score[0] == 3 && read.score[1] == 1 && read.training,
            "the match's summary comes back");
    Require(MatchLength(9000) == "3:00" && MatchLength(49) == "0:00" && MatchLength(50 * 61) == "1:01"
                && MatchLength(50 * 3600) == "60:00",
            "a match's length");
    Require(!DecodeFileInfo(file.data(), 40, read, error) && !error.empty(), "a cut header is refused");
    // A header without the summary (shorter), and one with more than this
    // build knows (longer): both read, the unknown bytes skipped.
    {
        const std::size_t header = std::size_t(file[10]) | (std::size_t(file[11]) << 8);
        const std::size_t summary_at = 12 + header - 15;
        std::vector<std::uint8_t> shorter(file);
        shorter.erase(shorter.begin() + std::ptrdiff_t(summary_at), shorter.begin() + std::ptrdiff_t(summary_at + 15));
        shorter[10] = std::uint8_t(header - 15);
        FileInfo plain;
        Require(DecodeFile(shorter.data(), shorter.size(), plain, unpacked, error) && plain.steps == 0
                    && plain.home_team == -1 && !plain.training && unpacked.size() == stream.size(),
                "a header without the summary reads: " + error);
        std::vector<std::uint8_t> longer(file);
        longer.insert(longer.begin() + std::ptrdiff_t(12 + header), {1, 2, 3, 4, 5});
        longer[10] = std::uint8_t(header + 5);
        FileInfo more;
        Require(DecodeFile(longer.data(), longer.size(), more, unpacked, error) && more.score[0] == 3
                    && unpacked.size() == stream.size(),
                "a longer header reads: " + error);
    }
    for (std::size_t cut = 0; cut < file.size(); cut += 101)
        Require(!DecodeFile(file.data(), cut, read, unpacked, error), "a cut file is refused");
    std::vector<std::uint8_t> other(file);
    other[0] = 'X';
    Require(!DecodeFile(other.data(), other.size(), read, unpacked, error), "not a replay");
    std::vector<std::uint8_t> damaged(file);
    damaged[damaged.size() / 2] ^= 0x55;
    Require(!DecodeFile(damaged.data(), damaged.size(), read, unpacked, error), "damaged packed data");

    Require(ReplayFileName(info.created).rfind("replay_", 0) == 0
                && ReplayFileName(info.created).size() == std::string("replay_20261122-000000.msc").size(),
            "the file name");

    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("recharged-replay-test-" + std::to_string(std::random_device{}()));
    fs::remove_all(folder);
    for (int n = 0; n < 5; ++n)
    {
        const auto path = WriteReplay(folder, "replay_2026010" + std::to_string(n) + "-120000.msc", file, error);
        Require(!path.empty(), "a replay is written: " + error);
    }
    const auto again = WriteReplay(folder, "replay_20260104-120000.msc", file, error);
    Require(again.filename() == "replay_20260104-120000-2.msc", "a name in use gets a number");
    std::vector<std::uint8_t> bytes;
    Require(ReadReplayFile(again, bytes, error) && bytes == file, "the written file reads back");
    Require(PruneReplays(folder, 3) == 3, "the oldest three of six go");
    Require(!fs::exists(folder / "replay_20260100-120000.msc") && fs::exists(folder / "replay_20260104-120000.msc"),
            "the newest stay");
    Require(PruneReplays(folder, 0) == 0, "keep 0 keeps all");
    FileInfo header;
    Require(ReadReplayInfo(again, header, error) && header.game_id == "R4QP01" && header.score[0] == 3
                && header.steps == 9000,
            "a file's header alone reads: " + error);
    // Listings: the newest first, any .msc in any case; something else is no replay.
    std::ofstream(folder / "Final.MSC", std::ios::binary) << "not a replay";
    std::ofstream(folder / "notes.txt", std::ios::binary) << "notes";
    fs::last_write_time(folder / "Final.MSC", fs::last_write_time(again) + std::chrono::hours(1));
    std::size_t total = 0;
    const auto listed = ListReplays(folder, 2, &total);
    Require(total == 4 && listed.size() == 2, "the folder's replays are listed");
    Require(listed[0].path.filename() == "Final.MSC" && !listed[0].error.empty(), "a broken replay lists its error");
    Require(listed[1].error.empty() && listed[1].info.steps == 9000, "a replay lists its summary");
    Require(IsReplayFile("a/b.msc") && IsReplayFile("B.MsC") && !IsReplayFile("b.msc.txt") && !IsReplayFile("msc"),
            "replay files by their extension");
    Require(ListReplays(folder / "missing", 5, &total).empty() && total == 0, "a missing folder lists none");
    fs::remove_all(folder);
}
} // namespace

int main()
{
    try
    {
        RoundTrips();
        NetworkFields();
        CutsceneSkips();
        ResumedGames();
        Stats();
        PartyNames();
        SeriesStanding();
        LeftFromTheSet();
        LiveStartSize();
        PartyNumbers();
        LiveStreams();
        Refusals();
        Files();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "match replay test failed: %s\n", error.what());
        return 1;
    }
    std::printf("match replays: %d checks passed\n", sChecks);
    return 0;
}
