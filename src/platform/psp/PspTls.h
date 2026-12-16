// SPDX-License-Identifier: GPL-2.0-or-later
//
// Secure connections (TLS 1.2, mbedTLS), over another connection: the server
// must prove it is `host`, by a certificate from an authority in TlsRoots.h.
//
#pragma once

#include "../Platform.h"

#include <memory>
#include <string>

namespace psp {

// `inner` made secure: the greeting goes on as it is used (receive and send:
// 0 until it is through, -1 if the server is not who it should be). Null if
// it cannot be set up.
std::unique_ptr<platform::StreamSocket> makeSecure(std::unique_ptr<platform::StreamSocket> inner,
                                                   const std::string& host);

} // namespace psp
