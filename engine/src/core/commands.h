// Commands every build has. Later modules add theirs the same way: register_<module>_commands.
#pragma once
#include <string>

#include "core/dispatcher.h"

namespace phx {
void register_core_commands(Dispatcher &d, const std::string &data_dir);
}
