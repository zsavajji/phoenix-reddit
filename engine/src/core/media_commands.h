// The media module's commands (docs/protocol.md): thumbs, media, media_cancel, cache.
#pragma once
#include <memory>
#include <string>

#include "core/dispatcher.h"

namespace phx {

// Registers the commands and starts the module's threads. The returned owner keeps the module's
// state; main() drops it after Dispatcher::run() returns, which stops and joins those threads.
std::shared_ptr<void> register_media_commands(Dispatcher &d, const std::string &data_dir);

}  // namespace phx
