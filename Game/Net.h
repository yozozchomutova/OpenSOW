// Net.h - client side of multiplayer: lobby + in-game orders (ENet / UDP, messages in NetProtocol.h).
// Non-blocking: Net::Poll() runs every frame (RunStateHandler).
#pragma once
#include "NetProtocol.h"
#include <string>
#include <vector>

namespace Net {

enum State { OFFLINE, CONNECTING, LOBBY };

struct ChatLine { std::string text; bool system; int team = -1; };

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
uint32_t LevelRev();                // changes whenever the host picks a level
bool LevelSynced();                 // server holds the level file
bool CanStart();                    // synced, host has it, all other players ready
uint8_t MyStatus();                 // NetProto::LevelStatus
const std::vector<ChatLine>& Chat();

// Requests (host-only ones are ignored by the server for others)
void SendChat(const std::string& text);
void AddBot(int team);
void Kick(uint32_t memberId);
void SetLevel(const std::string& levelName);
void SwitchTeam();
void UploadLevel(const std::vector<uint8_t>& file);    // host: "sync"
void SetReady(bool ready);
void StartGame();

// Level download: progress 0..1, -1 when nothing is downloading
float DownloadProgress();
// Finished download (once); call ConfirmLevel(rev) after it is saved
bool PopDownloadedLevel(std::vector<uint8_t>& file, uint32_t& rev);
void ConfirmLevel(uint32_t rev);
// Host started the game (once)
bool PopStart(uint32_t& rev);

// ---- in game ----
// Orders of one player, or (update not empty) a state update from the server
struct OrderBatch { uint8_t player = 0; std::vector<NetProto::Order> orders; std::vector<uint8_t> update; };
struct Cursor { uint32_t memberId; int x, y; };     // world pixels

void SetInGame(bool on);            // set by the lobby when the level starts
bool InGame();                      // connected and playing
int MyTeam();
bool TeamHasHuman(int team);
const NetProto::Member* FindMember(uint32_t id);

void SendOrders(const std::vector<NetProto::Order>& orders);
bool PopOrders(OrderBatch& batch);  // in server order
void SendCursor(int x, int y);
const std::vector<Cursor>& Cursors();
bool PopGameChat(ChatLine& line);   // chat received during the game
void RequestSnapshot();              // full game state, answered with a snapshot
bool PopSnapshot(std::vector<uint8_t>& data, uint32_t& tick);   // newest server game state

} // namespace Net
