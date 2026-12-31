#pragma once

// The HD texture pack the WFC server offers on the launcher's Extras page
// (docs/profiles.md there, "Texture pack"): asked for when the page opens,
// downloaded in the background from its author's own link, checked against the
// size and SHA-256 the server names, and put into the texture packs folder or
// wherever the player wants the file. The launcher polls Snapshot() every
// frame. MSCHARGED_TEXTURE_PACK_DOWNLOAD (CMakeLists.txt) leaves it out.

#include "platform/http_client.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace mscharged::launcher
{
struct TexturePackOffer
{
    std::string name;      // "HD textures"
    std::string author;
    std::string author_page; // their channel or website; empty for none
    std::string file_name; // "R4Q.zip": a plain file name (SafePackFileName)
    std::string url;       // the file
    std::string page;      // for a browser, when the launcher can't get the file
    std::string sha256;    // 64 lowercase hex digits
    std::uint64_t bytes = 0;
};

// The server's answer, {"pack": null} or {"pack": {...}}: the pack, or none.
// `readable` (when given) says whether the answer had that shape.
std::optional<TexturePackOffer> ParseTexturePackOffer(std::string_view body, bool* readable = nullptr);
// A .zip file's name without a folder, which every system takes.
bool SafePackFileName(std::string_view name);

class TexturePackDownload
{
public:
    enum class Goal
    {
        Install, // into the texture packs folder
        Save,    // the file alone, for the player to install
    };
    enum class State { None, Downloading, Checking, Done, Failed };

    struct Status
    {
        State state = State::None;
        Goal goal = Goal::Install;
        bool stopping = false;            // Cancel was pressed
        std::uint64_t received = 0, total = 0;
        double speed = 0.0;               // bytes a second; 0 until known
        std::filesystem::path file;       // Done: where it is
        std::string error;                // Failed
        bool browser_may_help = false;    // Failed: the page may still give the file
    };

    using Log = std::function<void(const std::string& line)>;
    // The two requests (HttpGet, HttpStream; a test answers for the servers).
    using Get = std::function<platform::HttpResponse(const platform::HttpRequest& request)>;
    using Stream = std::function<long(const platform::HttpRequest& request, const platform::HttpSink& sink)>;

    explicit TexturePackDownload(Log log = {}, Get get = {}, Stream stream = {});
    // Stops; what came so far stays, and the next Start goes on from there.
    ~TexturePackDownload();
    TexturePackDownload(const TexturePackDownload&) = delete;
    TexturePackDownload& operator=(const TexturePackDownload&) = delete;

    // Asks `server` (as ProfileServerAddress returns it) for its pack, unless
    // it is known or asked for already.
    void Ask(const std::string& server);
    bool Asking() const;
    std::optional<TexturePackOffer> Offer() const;

    // Downloads the offer into `folder` (made when missing), unless a download runs.
    void Start(Goal goal, const std::filesystem::path& folder);
    // Stops the download and removes what came.
    void Cancel();
    // A result (Done, Failed) was seen.
    void Forget();
    bool Busy() const;
    Status Snapshot() const;
    // What an earlier download of the offer left in `folder`, in bytes.
    std::uint64_t Partial(Goal goal, const std::filesystem::path& folder) const;

    // How long a download waits after its connection failed.
    std::chrono::milliseconds retry_wait{2000};

    // Development captures: a made-up pack and state without network ("offer",
    // "downloading", "checking", "refused", "installed", "saved").
    void Preview(std::string_view state);

private:
    static std::uint64_t Partial(Goal goal, const std::filesystem::path& folder, const TexturePackOffer& offer);
    void RunAsk(const std::string& server);
    void Run(const TexturePackOffer& offer, Goal goal, const std::filesystem::path& folder);
    // One request for what `partial` lacks of the file; `have` counts it.
    void Receive(const TexturePackOffer& offer, const std::filesystem::path& partial, std::uint64_t& have);
    void Received(std::uint64_t have);
    void WaitToRetry() const;
    void Set(const std::function<void(Status&)>& change);

    const Log log_;
    const Get get_;
    const Stream stream_;
    mutable std::mutex mutex_;
    std::optional<TexturePackOffer> offer_;
    Status status_;
    bool asked_ = false, asking_ = false; // asked_: the server's answer is known, or on its way
    // Where the speed is measured from (only the download's thread, once it runs).
    std::chrono::steady_clock::time_point speed_since_;
    std::uint64_t speed_from_ = 0;
    std::atomic<bool> discard_{false}; // the player cancelled: nothing stays
    std::shared_ptr<platform::HttpCancel> ask_cancel_, cancel_;
    std::thread ask_thread_, thread_;
};
} // namespace mscharged::launcher
