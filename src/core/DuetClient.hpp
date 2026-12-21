// SlicerStudio - Duet 3 6HC (RepRapFirmware 3 / SBC mode) HTTP client: connect, upload, print, status
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <memory>
#include <string>
#include <utility>

namespace ss {

// Talks to a Duet board over the RepRapFirmware HTTP API.
// Endpoints used: /rr_connect, /rr_gcode, /rr_reply, /rr_upload, /rr_model.
class DuetClient {
public:
    explicit DuetClient(const std::string& host, int port = 80);
    ~DuetClient();
    DuetClient(const DuetClient&) = delete;
    DuetClient& operator=(const DuetClient&) = delete;

    const std::string& baseUrl() const { return baseUrl_; }

    // Turns "192.168.1.50", "http://duet.local", "duet:8080" into a base URL without a trailing slash.
    static std::string normalizeHost(const std::string& host, int port = 80);

    // Starts a session (/rr_connect). The password is optional.
    std::pair<bool, std::string> connect(const std::string& password = "");
    // Sends one G-code command (/rr_gcode) and returns the reply (/rr_reply).
    std::pair<bool, std::string> sendGcode(const std::string& gcode);
    // Tests the connection with M115 (firmware information).
    std::pair<bool, std::string> test(const std::string& password = "");
    // Uploads a local G-code file to a folder on the Duet (default 0:/gcodes).
    std::pair<bool, std::string> upload(const std::string& localFile, const std::string& remoteDir = "0:/gcodes");
    // Uploads a G-code file and starts it with M32.
    std::pair<bool, std::string> uploadAndPrint(const std::string& localFile, const std::string& remoteDir = "0:/gcodes");
    // Reads the print state (idle / printing / paused, ...) from the object model.
    std::pair<bool, std::string> getStatus();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string baseUrl_;
};

} // namespace ss
