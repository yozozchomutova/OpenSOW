// Net.h - client side of the multiplayer lobby (ENet / UDP, messages in NetProtocol.h).
// Non-blocking: call Net::Poll() every frame while connected.
#pragma once
#include "NetProtocol.h"
#include <string>
#include <vector>

namespace Net {

enum State { OFFLINE, CONNECTING, LOBBY };

struct ChatLine { std::string text; bool system; };

// Starts connecting; false + error when the address is bad or ENet fails
bool Connect(const std::string& host, int port, const std::string& name, std::string& error);
void Disconnect();
void Poll();

State GetState();
const std::string& LastError();     // why the last connection ended ("" = left on purpose)

// Lobby state (valid in LOBBY)
uint32_t MyId();
bool IAmHost();
const std::vector<NetProto::Member>& Members();
const std::string& Level();
const std::vector<ChatLine>& Chat();

// Requests (host-only ones are ignored by the server for others)
void SendChat(const std::string& text);
void AddBot(int team);
void Kick(uint32_t memberId);
void SetLevel(const std::string& levelName);
void SwitchTeam();

} // namespace Net
