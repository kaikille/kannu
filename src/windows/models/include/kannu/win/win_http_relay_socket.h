#pragma once

#include "kannu/win/relay_socket.h"

namespace kannu::win {

// WebSockets of WinHTTP, which ships with Windows. It checks the certificate of a wss:// relay
// and goes through the proxy Windows is set to.
RelaySocketFactory winHttpRelaySockets();

}  // namespace kannu::win
