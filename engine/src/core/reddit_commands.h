// Reddit's commands (docs/protocol.md): account, signin_start, signin_stop, me, listing, post,
// more, sub_about, user_about, route, vote, save, hide, subscribe, comment, edit, delete, submit,
// compose, read.
#pragma once
#include <memory>
#include <string>

#include "core/dispatcher.h"

namespace phx {

// Registers the commands. The returned owner keeps the module's state (the account, the setup
// page); main() drops it after Dispatcher::run() returns, which stops and joins its threads.
std::shared_ptr<void> register_reddit_commands(Dispatcher &d, const std::string &data_dir);

}  // namespace phx
