#pragma once
#include <string>

namespace jaura {
enum class Trust { Internal, Checking, Secure, Insecure, Invalid, Mixed, Unavailable };
struct ErrorPage { const char* heading; const char* advice; bool certificate; };
// Chromium network error codes; HTTP statuses are deliberately separate.
inline ErrorPage network_error(int code) {
    switch (code) {
        case -105: return {"Server not found", "Check the domain spelling and DNS connection. A DNS failure does not prove that a domain registration expired.", false};
        case -106: return {"You're offline", "Check Wi-Fi or Ethernet and try again.", false};
        case -7: case -118: return {"Connection timed out", "The server took too long to respond. Try again in a moment.", false};
        case -102: return {"Connection refused", "The server is not accepting connections.", false};
        case -101: case -100: case -103: case -104: return {"Connection interrupted", "Check the connection and try again.", false};
        case -310: return {"Too many redirects", "The site is redirecting in a loop.", false};
        case -200: return {"Certificate name mismatch", "The certificate does not match this domain. Do not enter sensitive information.", true};
        case -201: return {"Certificate date invalid", "The certificate may have expired or is not yet valid. Check your system clock.", true};
        case -202: return {"Certificate authority not trusted", "Jaura could not verify the certificate issuer.", true};
        case -206: return {"Certificate revoked", "The certificate has been revoked. Do not continue.", true};
        case -107: case -113: return {"Secure connection failed", "The server could not establish a supported TLS connection.", true};
        default:
            if (code <= -200 && code >= -299) return {"Certificate not valid", "Jaura could not verify the server identity. Do not continue.", true};
            return {"This page could not be loaded", "Check the address and your connection, then try again.", false};
    }
}
}
