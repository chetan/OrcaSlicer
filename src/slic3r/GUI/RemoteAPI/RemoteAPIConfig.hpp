// src/slic3r/GUI/RemoteAPI/RemoteAPIConfig.hpp
#ifndef slic3r_RemoteAPIConfig_hpp_
#define slic3r_RemoteAPIConfig_hpp_

#include <string>

namespace Slic3r { namespace GUI { namespace RemoteAPI {

// Persisted in AppConfig (main-thread only: load()/save() must run on the GUI thread).
struct Config
{
    bool        enabled  { false };
    int         port     { 13130 };
    bool        bind_lan { false };
    bool        notify   { true };  // toast in-app when the API changes state
    std::string token;

    static Config      load();
    void               save() const;
    // 128 random bits from OpenSSL, encoded as hex. Empty if the generator fails.
    static std::string generate_token();
};

// The server as it runs now, for the Preferences page's status line (M5). GUI thread. Defined with the controller.
struct ServerStatus
{
    bool listening    { false }; // bound and serving
    bool start_failed { false }; // the last start could not bind its port
    int  port         { 0 };     // the port it listens on (or last tried)
    bool bind_lan     { false };
};
ServerStatus server_status();

}}} // namespace

#endif
