// Reddit's commands (docs/protocol.md): account, signin_start, signin_stop, me, listing, post,
// more, sub_about, user_about, route, vote, save, hide, subscribe, comment, edit, delete, submit,
// compose, read.
#pragma once
#include <memory>
#include <string>

#include "core/dispatcher.h"
#include "reddit/session.h"

namespace phx {

// The Session's Config: the data folder, the version and Reddit's hosts (PHX_REDDIT_WWW and
// PHX_REDDIT_OAUTH replace them). Without on_account.
reddit::Config reddit_config(const std::string &data_dir);

// Registers the commands. The returned owner keeps the module's state (the account, the setup
// page); main() drops it after Dispatcher::run() returns, which stops and joins its threads.
std::shared_ptr<void> register_reddit_commands(Dispatcher &d, const std::string &data_dir);

}  // namespace phx
