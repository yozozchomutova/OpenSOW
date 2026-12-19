// ServerStubs.cpp - empty renderer, sound, video, font, UI and window for the dedicated server.
// The game logic calls these while it runs; the server has nothing to draw or play.
// A link error after a game change = a new function to stub here.
#include "../Game/SowCommon.h"
#include "../Game/SowGlobals.h"
#include "../Game/GameFrame.h"
#include "../Game/Renderer.h"
#include "../Game/Sound.h"
#include "../Game/SgvPlayer.h"
#include "../Game/LauncherDlg.h"
#include "../Game/UiWindow.h"
#include "../Game/UiButton.h"
#include "../Game/Font.h"
#include "../Game/SpriteFont.h"
#include "../Game/KeyBindings.h"
#include "../Game/LevelEditor.h"

// ---- sprite tables loaded by the menus / game window ----
SowFrame g_sprCursor[200];
SowFrame g_menuLights[50];

// ---- renderer ----
namespace Gfx {
static const std::vector<Glow> s_noGlows;
Color Rgb565(WORD c) { return { ((c >> 11) & 31) / 31.f, ((c >> 5) & 63) / 63.f, (c & 31) / 31.f, 1.f }; }
bool Ready() { return false; }
Texture* CreateTexture(const SowSurface*) { return nullptr; }
Texture* CreateTexture565(const WORD*, int, int, int) { return nullptr; }
Texture* CreateTextureBGRA(const DWORD*, int, int) { return nullptr; }
void FreeTexture(Texture*& t) { t = nullptr; }
bool IsValid(const Texture*) { return false; }
void ForgetSprites() {}
void ForgetSurface(const SowSurface*) {}
void Draw(Texture*, const RECT&, const RECT*, Color, Blend) {}
void Fill(const RECT&, Color, Blend) {}
void DrawSprite(SowFrame, int, int, Color, Blend) {}
void DrawMask(SowFrame, int, int, Color, Blend) {}
void DrawShape(SowFrame, int, int, Color, Blend) {}
void DrawSpriteScaled(SowFrame, float, float, float, Color, Blend) {}
void DrawSmoke(SowFrame, float, float, float, Color) {}
void DrawContactShadow(SowFrame, int, int, float) {}
void Line(int, int, int, int, Color, float, Blend) {}
void MaskTest(int, int) {}
void StampMask(SowFrame, int, int, int, bool) {}
void DrawImage(Texture*, const RECT&, bool, Color) {}
Shader* CreateShader(const void*, size_t, const void*, size_t) { return nullptr; }
void FreeShader(Shader*& s) { s = nullptr; }
void SetShaderParams(Shader*, const float*, int) {}
void UseShader(Shader*) {}
void DrawQuad(float, float, float, float, Color) {}
void SetShaderFrame(float, float, float) {}
void SetGlow(bool) {}
const std::vector<Glow>& Glows() { return s_noGlows; }
void SetBloom(float) {}
void LightPoint() {}
void EndWorld() {}
void DrawLight(float, float, float, float, Color) {}
void DrawShock(float, float, float, float, float) {}
void DrawHaze(float, float, float, float, float) {}
void DrawInstance(Texture*, const RECT&, const RECT&, Color, float, float) {}
void SetWorldScale(float) {}
bool ReadScene(std::vector<WORD>&, int&, int&) { return false; }
SIZE TextSize(const char*, SowFont*, int) { return { 0, 0 }; }
void TextAt(int, int, const char*, SowFont*, Color) {}
void Text(const char*, const RECT&, int, COLORREF, UINT, float, int) {}
} // namespace Gfx

// ---- fonts ----
SowFont* Font_Create(int, bool, const char*, bool) { return nullptr; }
SIZE Font_TextSize(SowFont*, const char*, int) { return { 0, 0 }; }
void Font_TextOut(SowSurface*, int, int, const char*, SowFont*, COLORREF) {}
void Font_DrawText(SowSurface*, const RECT&, const char*, SowFont*, COLORREF, UINT) {}
void DrawSpriteText(int, int, const char*, int, WORD*, int, int, int, int, int, int, bool) {}
int  SpriteTextWidth(const char*, int, int) { return 0; }
void DrawOutlinedText(int, int, const char*, WORD*, int, int, int, int, int) {}

// ---- sound ----
CSoundSystem g_Sound;
bool CWave::Load(const std::string&) { return false; }
CVoice* CWave::Duplicate() { return nullptr; }
CVoice::~CVoice() {}
bool CVoice::Play(bool) { return false; }
void CVoice::Stop() {}
void CVoice::SetVolume(LONG) {}
void CVoice::SetFrequency(DWORD) {}
void CSoundStream::Close() {}
CSoundSystem::CSoundSystem() : m_bEnabled(false), m_bActive(false), m_volMusic(0), m_volVoice(0), m_volSfx(0),
    m_bMusicOn(false), m_bVoiceOn(false), m_bSfxOn(false), m_bMusicPlaying(false), m_musicRepeat(0),
    m_chan(), m_explChan(), m_slot() {}
CSoundSystem::~CSoundSystem() {}
bool CSoundSystem::Play(int, int, int, bool, bool) { return false; }
bool CSoundSystem::PlayExplosion(int, int, int, bool, bool) { return false; }
void CSoundSystem::PlayMusic(const std::string&) {}
void CSoundSystem::StopMusic() {}
void CSoundSystem::PlaySpeech(const std::string&) {}
void CSoundSystem::LoadDefaults() {}
void CSoundSystem::SetMusicVolume(int) {}
void CSoundSystem::SetVoiceVolume(int) {}
void CSoundSystem::SetSfxVolume(int) {}
void CSoundSystem::SetMusicEnabled(bool) {}
float CSoundSystem::DistanceGain(int, int) { return 0.f; }

// ---- video ----
CSgvPlayer g_Video;
CSgvPlayer::CSgvPlayer() {}
CSgvPlayer::~CSgvPlayer() {}
bool CSgvPlayer::Open(const std::string&, int, int) { return false; }
bool CSgvPlayer::Update() { return false; }
void CSgvPlayer::Close() {}
void CSgvPlayer::DrawGpu(bool) const {}

// ---- game window, launcher ----
void SetOsCursorHidden(bool) {}
CGameFrame::CGameFrame() {}
bool CGameFrame::Init() { return false; }
bool CGameFrame::Tick() { return false; }
void CGameFrame::Shutdown() {}
void CGameFrame::HandleEvent(const SDL_Event&) {}
bool CGameFrame::UpdateRenderSize() { return false; }
void CGameFrame::ApplyDisplay() {}
void CGameFrame::Present() {}
void CGameFrame::EndMenuCanvas() {}
CLauncherDlg::~CLauncherDlg() {}
int CLauncherDlg::DoModal() { return IDCANCEL; }

// ---- input ----
KeyBinding g_keyBind[NUM_ACTIONS][KEYBIND_SLOTS];
bool Action_Hit(int, const bool[256]) { return false; }
bool Action_Down(int) { return false; }
void KeyBind_Text(const KeyBinding&, char* buf, int size) { if (size > 0) buf[0] = 0; }

// ---- menu buttons ----
CSowButton::CSowButton() { memset(this, 0, sizeof *this); }
void CSowButton::Init(int x, int y) { m_x = m_tx = x; m_y = m_ty = y; }
void CSowButton::SetFrames(SowFrame, SowFrame, SowFrame) {}
void CSowButton::SetRectFromFrame(SowFrame, int) {}
void CSowButton::Press(int) {}
bool CSowButton::HitTest(int, int) { return false; }
void CSowButton::Update() {}
void CSowButton::Draw(WORD*, int) {}

// ---- UI windows, level editor ----
bool UiWindow_Char(unsigned) { return false; }
void UiWindow_NewFrame() {}
bool UiWindow_Typing() { return false; }
void CUiWindow::Run(const RECT&) {}
void CUiWindow::Space(int) {}
void CUiWindow::Heading(const char*) {}
void CUiWindow::Label(const char*, COLORREF) {}
bool CUiWindow::Button(const char*, int, bool) { return false; }
bool CUiWindow::Toggle(const char*, bool&) { return false; }
bool CUiWindow::IntField(const char*, int&, int, int, int) { return false; }
bool CUiWindow::FloatField(const char*, double&, double, double, double, int) { return false; }
bool CUiWindow::Slider(const char*, int&, int, int) { return false; }
bool CUiWindow::Color(const char*, unsigned&) { return false; }
bool CUiWindow::Choice(const char*, int&, const std::vector<std::string>&) { return false; }
EditorMapLayers g_editorLayers;
void EditorDrawColliders(const EditorMapView&, uint8_t) {}
void EditorDrawGrid(const EditorMapView&) {}
void EditorDrawUnits(const EditorMapView&) {}
void RegisterDefaultEditorWindows() {}
void CMaskEditorWindow::OnClose() {}
void CMaskEditorWindow::OnMapInput(const EditorMapView&) {}
void CMaskEditorWindow::OnMapDraw(const EditorMapView&) {}
void CMaskEditorWindow::MaskGui(MapMask&, COLORREF, bool) {}
