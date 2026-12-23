#pragma once

#include <memory>
#include <string>

#include "core/mtp.hpp"

namespace ltnx {

// Takes the console's USB port for "Connect to PC". Null, with a reason for the user, if it cannot.
std::unique_ptr<mtp::Pipe> openUsbPort(std::string& error);

}  // namespace ltnx
