#include "launcher/retro_service.h"

#include <exception>
#include <utility>

namespace mscharged::launcher
{
namespace
{
struct DiscError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};
}

RetroService::RetroService(std::filesystem::path account, const std::string& version, platform::RetroSend send)
    : file_(std::move(account)), user_agent_(platform::RetroUserAgent(version)), send_(std::move(send)),
      account_(platform::LoadRetroAccount(file_))
{
    if (account_) status_.user = account_->user;
}

RetroService::~RetroService()
{
    Cancel(sign_in_cancel_);
    Cancel(list_cancel_);
}

void RetroService::Cancel(std::shared_ptr<platform::HttpCancel>& cancel)
{
    if (cancel) cancel->Cancel();
    cancel.reset();
}

const RetroService::Status& RetroService::Poll()
{
    try {
        if (auto account = sign_in_.Take()) {
            account_ = std::move(*account);
            status_.user = account_->user;
            shown_.reset();
            platform::SaveRetroAccount(file_, *account_);
        }
    } catch (...) {
        Fail(std::current_exception(), true);
    }
    try {
        if (auto game = list_.Take()) status_.game = std::move(*game);
    } catch (...) {
        Fail(std::current_exception(), false);
    }
    status_.signing_in = sign_in_.Busy();
    status_.loading = list_.Busy();
    return status_;
}

void RetroService::Fail(const std::exception_ptr& error, bool signing_in)
{
    try {
        std::rethrow_exception(error);
    } catch (const platform::RetroError& failure) {
        status_.words = failure.what();
        switch (failure.Which()) {
        case platform::RetroError::Kind::Network: status_.trouble = Trouble::Network; break;
        case platform::RetroError::Kind::Refused: status_.trouble = Trouble::Refused; break;
        case platform::RetroError::Kind::SignIn:
            status_.trouble = signing_in ? Trouble::Password : Trouble::Again;
            if (!signing_in) {
                platform::ForgetRetroAccount(file_);
                account_.reset();
                status_.user.clear();
                status_.game.reset();
            }
            break;
        }
    } catch (const DiscError& failure) {
        status_.trouble = Trouble::Disc;
        status_.words = failure.what();
    } catch (const std::exception& failure) {
        status_.trouble = Trouble::File;
        status_.words = failure.what();
    }
}

void RetroService::SignIn(const std::string& user, std::string password)
{
    if (sign_in_.Busy()) return;
    status_.trouble = Trouble::None;
    sign_in_cancel_ = std::make_shared<platform::HttpCancel>();
    sign_in_.Start([user, password = std::move(password), agent = user_agent_, send = send_, cancel = sign_in_cancel_] {
        return platform::SignInRetro(user, password, agent, send, cancel);
    });
}

void RetroService::SignOut()
{
    Cancel(list_cancel_);
    list_.Drop();
    platform::ForgetRetroAccount(file_);
    account_.reset();
    shown_.reset();
    status_ = {};
}

void RetroService::Show(const std::filesystem::path& disc)
{
    if (!account_ || disc.empty() || shown_ == disc) return;
    if (shown_ || status_.trouble != Trouble::File) status_.trouble = Trouble::None;
    if (shown_) status_.game.reset();
    shown_ = disc;
    Cancel(list_cancel_);
    list_cancel_ = std::make_shared<platform::HttpCancel>();
    list_.Start([disc, account = *account_, agent = user_agent_, send = send_, cancel = list_cancel_] {
        std::string hash;
        try {
            hash = platform::RetroDiscHash(disc);
        } catch (const std::exception& error) {
            throw DiscError(error.what());
        }
        return platform::FetchRetroGame(account, hash, agent, send, cancel);
    });
}
}
