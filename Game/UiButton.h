// UiButton.h – the 0x60-byte sprite button used by the menu screens
// (CObject-derived,).
#pragma once
#include "SowCommon.h"
#include "Sprites.h"

void MoveTowards(int* x, int* y, int tx, int ty, int speed);

class CSowButton
{
public:
    CSowButton();

    void MoveTo(int tx, int ty, int speed) { m_tx = tx; m_ty = ty; m_speed = speed; }
    bool AtTarget() const { return m_x == m_tx && m_y == m_ty; }
    void Init(int x, int y);                        // position (and target) = (x, y)
    void SetFrames(SowFrame normal, SowFrame hover = NULL, SowFrame pressed = NULL);
    void SetRectFromFrame(SowFrame f, int shrinkY = 0);   // inlined in the screens' Init
    void Press(int ticks);                          // start the press flash + click sound
    bool HitTest(int mx, int my);                   // also plays hover / leave sounds
    void Update();                                  // press timer, movement
    void Draw(WORD* bits, int pitch);
    bool IsActive() const { return !(m_outside == 1 && m_pressTimer == 0); }   // hovered or pressed

    DWORD    m_vtbl;          // +0x00
    int      m_x, m_y;        // +0x04 / +0x08  position (draw origin)
    int      m_tx, m_ty;      // +0x0C / +0x10  move target
    int      m_speed;         // +0x14
    RECT     m_rc;            // +0x18 .. +0x24 hit box relative to (m_x, m_y)
    SowFrame m_fNormal;       // +0x28
    SowFrame m_fHover;        // +0x2C
    SowFrame m_fPressed;      // +0x30
    SowFrame m_fOverlay;      // +0x34  drawn on top while pressed
    int      m_pressTimer;    // +0x38  ticks left of the "pressed" look
    int      m_drawMode;      // +0x3C  0 = DrawSprite, 1, 2
    int      m_outside;       // +0x40  1 = mouse is outside
    bool     m_disabled;      // +0x4C
    bool     m_hidden;        // +0x4D
    int      m_sndLeave;      // +0x50  sound slot or -1
    int      m_sndEnter;      // +0x54
    int      m_sndClick;      // +0x58
    bool     m_fromRight;     // +0x5C  x is relative to the right screen edge
    bool     m_fromBottom;    // +0x5D  y is relative to the bottom screen edge
};
