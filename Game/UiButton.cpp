// UiButton.cpp – sprite button (see UiButton.h)
#include "UiButton.h"
#include "SowGlobals.h"
#include "Sound.h"

static void PlaySlot(int slot) { if (slot >= 0) g_Sound.Play(slot); }   // returns at once for -1

CSowButton::CSowButton()
{
    m_vtbl = 0;
    m_x = m_y = m_tx = m_ty = -500;
    m_speed = 0;
    SetRectEmpty(&m_rc);
    m_fNormal = m_fHover = m_fPressed = m_fOverlay = NULL;
    m_pressTimer = 0;
    m_drawMode = 0;
    m_outside = 1;
    m_disabled = m_hidden = false;
    m_sndLeave = m_sndEnter = m_sndClick = -1;
    m_fromRight = m_fromBottom = false;
}

void CSowButton::Init(int x, int y)
{
    m_x = m_tx = x;
    m_y = m_ty = y;
    m_speed = 0;
}

void CSowButton::SetFrames(SowFrame normal, SowFrame hover, SowFrame pressed)
{
    m_fNormal  = normal;
    m_fHover   = hover   ? hover   : normal;
    m_fPressed = pressed ? pressed : normal;
}

// The screens compute the hit box from the frame header: {-hotX, -hotY, w+1-hotX, h+1-hotY}
void CSowButton::SetRectFromFrame(SowFrame f, int shrinkY)
{
    const SowFrameHeader* h = (const SowFrameHeader*)f;
    int l = f ? -h->hotX : 0, t = f ? -h->hotY : 0;
    int r = f ? (short)(h->w + 1) + l : 0, b = f ? (short)(h->h + 1) + t : 0;
    SetRect(&m_rc, l, t + shrinkY, r, b - shrinkY);
}

void CSowButton::Press(int ticks)
{
    m_pressTimer = ticks;
    PlaySlot(m_sndClick);
}

bool CSowButton::HitTest(int mx, int my)
{
    if (m_disabled) { m_outside = 1; return false; }
    if (m_fromRight)  mx -= g_screenW;
    if (m_fromBottom) my -= g_screenH;
    if (mx > m_x + m_rc.left && mx < m_x + m_rc.right &&
        my > m_y + m_rc.top  && my < m_y + m_rc.bottom)
    {
        if (m_outside && m_pressTimer == 0) PlaySlot(m_sndEnter);
        m_outside = 0;
        return true;
    }
    if (m_outside != 1 && m_pressTimer == 0) PlaySlot(m_sndLeave);
    m_outside = 1;
    return false;
}

// move (*x, *y) towards (tx, ty) by up to `speed` steps along the major
// axis; the Bresenham error term restarts on every call
void MoveTowards(int* px, int* py, int tx, int ty, int speed)
{
    int x = *px, y = *py;
    int dx = tx - x, dy = ty - y;
    int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax > ay) {
        int d = 2 * ay - ax;
        for (;;) {
            if (x == tx) break;
            x += sx;
            if (d < 0) d += 2 * ay;
            else { y += sy; d += 2 * (ay - ax); }
            if (--speed <= 0) break;
        }
    } else {
        int d = 2 * ax - ay;
        for (;;) {
            if (y == ty) break;
            y += sy;
            if (d < 0) d += 2 * ax;
            else { x += sx; d += 2 * (ax - ay); }
            if (--speed <= 0) break;
        }
    }
    *px = x; *py = y;
}

void CSowButton::Update()
{
    for (int i = 0; i < g_ticks; ++i) {
        if (m_pressTimer > 0) --m_pressTimer;
        if (m_x != m_tx || m_y != m_ty) {
            if (m_speed > 0) MoveTowards(&m_x, &m_y, m_tx, m_ty, m_speed);
            else { m_x = m_tx; m_y = m_ty; }
        }
    }
}

void CSowButton::Draw(WORD* bits, int pitch)
{
    if (m_hidden) return;
    // screen position; the scroll offset is added because the
    // blitters subtract it – buttons stay in place over a scrolled level
    int x = m_x + (m_fromRight ? g_screenW : 0) + g_scrollX;
    int y = m_y + (m_fromBottom ? g_screenH : 0) + g_scrollY;
    // draw mode: 0 plain, 1 additive, 2 half additive
    auto blit = [&](SowFrame f) {
        if (m_drawMode == 1)      DrawSpriteAdd(x, y, false, f, bits, pitch);
        else if (m_drawMode == 2) DrawSpriteHalfAdd(x, y, f, bits, pitch);
        else                      DrawSprite(x, y, false, f, bits, pitch);
    };
    if (m_fPressed && m_pressTimer > 0) {
        blit(m_fPressed);
        // the overlay (ikonyaura on the in-game panel) is always additive
        if (m_fOverlay) DrawSpriteAdd(x, y, false, m_fOverlay, bits, pitch);
    }
    else if (m_fHover && m_outside == 0)
        blit(m_fHover);
    else if (m_fNormal)
        blit(m_fNormal);
    // NOT from the disassembly (no hover branch was found for +0x34), but the
    // original game shows the ikonyaura overlay (added, black = transparent)
    // over a panel icon while the cursor is on it
    if (m_fOverlay && m_outside == 0 && !(m_fPressed && m_pressTimer > 0))
        DrawSpriteAdd(x, y, false, m_fOverlay, bits, pitch);
    // else: the original draws the hit box as a yellow rectangle
}
