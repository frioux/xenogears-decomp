#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battling/vblank.h"

// Packet word stores, as include/system/font.h's setXY0Fast / setUV0Fast family.
#define Misc6SetXY0(p, _x0, _y0) *(u32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define Misc6SetXY1(p, _x1, _y1) *(u32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define Misc6SetXY2(p, _x2, _y2) *(u32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define Misc6SetXY3(p, _x3, _y3) *(u32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define Misc6SetUV0(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define Misc6SetUV1(p, _u1, _v1) *(u16*)&(p)->u1 = (_u1) | ((_v1) << 0x8)
#define Misc6SetUV2(p, _u2, _v2) *(u16*)&(p)->u2 = (_u2) | ((_v2) << 0x8)
#define Misc6SetUV3(p, _u3, _v3) *(u16*)&(p)->u3 = (_u3) | ((_v3) << 0x8)
#define Misc6SetRGBC(p, _r0, _g0, _b0, _code) \
    *(u32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// GPU primitive code of the 4-vertex textured flat quad this file emits.
#define BATTLE_FT4_CODE 0x2C

// GPU primitive code of the flat-shaded line quad g_BattleLineQuads holds.
#define BATTLE_LINE_F2_CODE 0x40

// Line quads g_BattleLineQuads holds: the queue BattleQueueLineQuad fills and stops at.
#define BATTLE_LINE_QUAD_MAX 100

// Entries of the 0xC-byte sprite-slot table and of the 0xA-byte sprite-entry table
// (same define as battling/main/misc5.c).
#define BATTLE_SPRITE_SLOT_MAX 540
#define BATTLE_SPRITE_ENTRY_MAX 255

// Rows and columns of the square sprite-rect table BattleInitSpriteRectTable fills.
#define BATTLE_SPRITE_RECT_GRID 7

// POLY_FT4 slots of each g_BattleTextPrimBuffers buffer.
#define BATTLE_TEXT_PRIM_MAX 100

// Pen advance of one text line, and a colour channel's full intensity.
#define BATTLE_TEXT_LINE_HEIGHT 20
#define BATTLE_TEXT_COLOR_MAX 255

// .sdata/.bss of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern u8 g_BattleSpriteTimer;
extern u8 g_BattleTextRed;
extern u8 g_BattleTextGreen;
extern u8 g_BattleTextBlue;
extern u8 g_BattleTextSpriteEntry0;
extern u8 g_BattleTextSpriteEntry1;
extern s32 g_BattleTextEntryCursor;
extern s32 g_BattleTextScale;
extern s16 g_BattleTextCursorX;
extern s16 g_BattleTextCursorY;
extern u8 g_BattleActor0DustStepTimer;
extern u8 g_BattleActor1DustStepTimer;
extern u8 g_BattleTextSprite0Prim[];
extern s32 g_BattleFrameCounter;

u32 BattleDrawTextGlyph(s32 c);
u8* BattleGetFontGlyph(s32 c);
s32 BattleGetTextWidth(u8* pText);
extern s32 g_BattleTextPrimCount;

void BattlePlaySoundEffectById(s32 soundId);
void BattleAppendExtraQueueEntry(void);

extern POLY_FT4* g_BattleTextPrimBuffers[];
extern u16 g_BattleTextTpage;
extern u16 g_BattleTextClut;

// The battle's TIM archive header, as far as the text loader reads it.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ u_long* fontTim;
    /* 0x40 */ u8 unk40[0x24];
    /* 0x64 */ u_long* timedSpriteTim;
} BattleTextArchive;

// 0x1C-byte draw record: a DR_TPAGE followed by the SPRT BattleDrawTimedSpritePrims queues.
typedef struct {
    /* 0x00 */ DR_TPAGE tpage;
    /* 0x08 */ SPRT sprt;
} BattleDrawRecord; // Size: 0x1C

extern BattleDrawRecord g_BattleTextSpriteRecords[];

// 0x20-byte entry of the g_BattleFighterActionRows table; BattleBuildFighterList reads only the s16 at 0x4.
typedef struct {
    /* 0x00 */ u8 unk0[4];
    /* 0x04 */ s16 requiredProgress; // entry is queued once g_GameState.fieldScriptMemory[0] reaches it
    /* 0x06 */ u8 unk6[0x1A];
} BattleFilterEntry; // Size: 0x20

// 0xC-byte record of one fighter; BattleBuildFighterList queues their addresses into g_BattleEntries.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
} BattleFighterRecord; // Size: 0xC

extern BattleFilterEntry* g_BattleFighterActionRows;
extern BattleFighterRecord g_BattleFighterRecords[];
extern s32** g_BattleEntries;
extern s32 g_BattleEntryCount;

// 0xC-byte entry of the slot table BattleInitSpriteBuffers (main/misc5) allocates
// at g_BattleParticleSlots; this file only clears the head of an entry.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y; // clamped with a signed compare by the particle drawer
    /* 0x4 */ u16 z;
    /* 0x6 */ s16 life; // 0 marks an unused entry; counts down every frame
    /* 0x8 */ s8 vx; // per-frame step added to x
    /* 0x9 */ s8 vz; // per-frame step added to z
    /* 0xA */ u16 vy; // added to y every frame and itself gains 2: gravity
} BattleSpriteSlot; // Size: 0xC

// 0xA-byte entry of the table BattleInitSpriteEntryBuffers (main/misc5) allocates at g_BattleSpriteEntries.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ s8 life; // 0 marks a free entry
    /* 0x7 */ s8 vy; // added to y every frame: gravity
    /* 0x8 */ u16 groundY; // the y the entry falls back to
} BattleSpriteEntry; // Size: 0xA

extern BattleSpriteSlot* g_BattleParticleSlots;
extern BattleSpriteEntry* g_BattleSpriteEntries;

// The first 0x10 bytes are a flat-shaded LINE_F2: the tag word (its low 24 bits
// are the OT link, so only the length byte is a field of its own), the r/g/b word
// and the two projected XY words.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r;
    /* 0x05 */ u8 g;
    /* 0x06 */ u8 b;
    /* 0x07 */ u8 code;
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ SVECTOR v0;
    /* 0x18 */ SVECTOR v1;
} BattleQuad; // Size: 0x20

// An 8-byte, byte-aligned chunk: assigning one copies 8 bytes with lwl/lwr.
typedef struct {
    u8 bytes[8];
} Bytes8;

extern BattleQuad g_BattleLineQuads[BATTLE_LINE_QUAD_MAX];
extern s32 g_BattleLineQuadQueueCount;
extern s32 g_BattleLineQuadDrawCount;

// 0x14-byte sprite record of the 7x7 table BattleInitSpriteRectTable allocates at g_BattleSpriteRects.
// The head is the pair of RECTs BattleLoadSelectionTextures (main/misc7) LoadImages
// out of the sprite archive: the CLUT rect, then the image rect.
typedef struct {
    /* 0x00 */ s16 clutX;
    /* 0x02 */ s16 clutY;
    /* 0x04 */ u16 clutW;
    /* 0x06 */ u16 clutH;
    /* 0x08 */ s16 texX;
    /* 0x0A */ s16 texY;
    /* 0x0C */ u16 texW;
    /* 0x0E */ u16 texH;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u16 unk12;
} BattleSprite; // Size: 0x14

extern BattleSprite* g_BattleSpriteRects;
extern void* g_BattleRootOrderingTable;

// Vertex staged in the GTE scratch block. The components are subtracted as
// unsigned halves, which is how the original loads them (lhu).
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad;
} BattleStageVertex; // Size: 0x8

// GTE scratch block at 0x1F800000: the three g_BattleViewOrigin words every
// drawer subtracts, the pair BattleDrawLineQuads stages for its RTPT, and the SZ
// read-back slot BattleDrawParticleSlots reads at 0xB0.
typedef struct {
    /* 0x00 */ s32 viewX;
    /* 0x04 */ s32 viewY;
    /* 0x08 */ s32 viewZ;
    /* 0x0C */ s32 unk0C;
    /* 0x10 */ BattleStageVertex vec;
    /* 0x18 */ BattleStageVertex v0;
    /* 0x20 */ BattleStageVertex v1;
    /* 0x28 */ u8 unk28[0x88];
    /* 0xB0 */ s32 otz;
} BattleGteScratch; // Size: 0xB4

// 0x10-byte 2D primitive the particle renderer links three at a time; only the
// tag word and the projected XY at 0x8 are written here.
typedef struct {
    u32 tag; // 0x0
    u32 colorCode; // 0x4
    u32 xy; // 0x8
    u32 wh; // 0xC
} BattleParticleQuad; // Size: 0x10

extern BattleParticleQuad* g_BattleSpritePrimBuffers[];


// Projects the live particles three at a time with RTPT and links one screen
// prim per particle into the OT by its projected Z.
void BattleDrawParticleSlots(u32* pOt) {
    BattleGteScratch* pScratch;
    BattleParticleQuad* pQuad;
    s32* pOtz;
    BattleSpriteSlot* pParticle;
    u32* pLink;
    u32 link;
    u32 value;
    s32 viewX;
    s32 viewY;
    s32 viewZ;
    s32 loadedCount;
    s32 i;

    pScratch = (BattleGteScratch*)0x1F800000;
    viewX = pScratch->viewX;
    viewY = pScratch->viewY;
    viewZ = pScratch->viewZ;
    pParticle = g_BattleParticleSlots;
    pQuad = (BattleParticleQuad*)g_BattleSpritePrimBuffers[g_BattleDrawBufferIndex];
    loadedCount = 0;
    for (i = 0; i < 0x218; i++, pParticle++) {
        if (pParticle->life == 0) {
            continue;
        }
        pParticle->x += pParticle->vx;
        pParticle->z += pParticle->vz;
        pScratch->vec.vx = pParticle->x - viewX;
        pScratch->vec.vy = pParticle->y - viewY;
        pScratch->vec.vz = pParticle->z - viewZ;
        if (loadedCount == 0) {
            gte_ldv0(&pScratch->vec);
            loadedCount = 1;
        } else if (loadedCount == 1) {
            gte_ldv1(&pScratch->vec);
            loadedCount = 2;
        } else {
            pOtz = (s32*)0x1F8000B0;
            gte_ldv2(&pScratch->vec);
            gte_rtpt();
            loadedCount = 0;
            gte_stsxy3(&pQuad[0].xy, &pQuad[1].xy, &pQuad[2].xy);
            gte_stsz1(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            value = (u32)&pQuad[0];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x03000000;
            *(u32*)value = link;
            gte_stsz2(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            value = (u32)&pQuad[1];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x03000000;
            *(u32*)value = link;
            gte_stsz(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            value = (u32)&pQuad[2];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x03000000;
            *(u32*)value = link;
            pQuad += 3;
        }
        pParticle->y += pParticle->vy;
        pParticle->vy += 2;
        value = pParticle->y;
        if ((s16)value > 0x10) {
            pParticle->y = 0x10;
        }
        pParticle->life--;
    }
}

void BattleClearSpriteTables(void) {
    s32 i;

    for (i = 0; i < BATTLE_SPRITE_SLOT_MAX; i++) {
        g_BattleParticleSlots[i].life = 0;
        g_BattleParticleSlots[i].z = 0;
        g_BattleParticleSlots[i].y = 0;
        g_BattleParticleSlots[i].x = 0;
    }
    g_BattleActor0DustStepTimer = 0;
    g_BattleActor1DustStepTimer = 0;
    for (i = 0; i < BATTLE_SPRITE_ENTRY_MAX; i++) {
        g_BattleSpriteEntries[i].life = 0;
        g_BattleSpriteEntries[i].z = 0;
        g_BattleSpriteEntries[i].y = 0;
        g_BattleSpriteEntries[i].x = 0;
    }
}

void BattleResetLineQuadQueue(void) {
    BattleQuad* pQuad = g_BattleLineQuads;
    s32 i;

    for (i = 0; i < BATTLE_LINE_QUAD_MAX; i++) {
        pQuad[i].len = 3;
        pQuad[i].code = BATTLE_LINE_F2_CODE;
    }
    g_BattleLineQuadQueueCount = 0;
    g_BattleLineQuadDrawCount = 0;
}

void BattleQueueLineQuad(s32* pPos, s32* pPos2, u8* pColor) {
    BattleQuad* pQuad;

    if (g_BattleLineQuadQueueCount < BATTLE_LINE_QUAD_MAX) {
        pQuad = &g_BattleLineQuads[g_BattleLineQuadQueueCount];
        pQuad->v0.vx = pPos[0];
        pQuad->v0.vy = pPos[1];
        pQuad->v0.vz = pPos[2];
        pQuad->v1.vx = pPos2[0];
        pQuad->v1.vy = pPos2[1];
        pQuad->v1.vz = pPos2[2];
        pQuad->r = pColor[0];
        pQuad->g = pColor[1];
        pQuad->b = pColor[2];
        g_BattleLineQuadQueueCount++;
    }
}

void BattleDrawLineQuads(u32* pOt) {
    BattleGteScratch* pScratch;
    BattleQuad* pQuad;
    u32* pLink;
    u32* pTag;
    u32 link;
    u32 viewX;
    u32 viewY;
    u32 viewZ;
    s32 sz;
    s32 i;

    pScratch = (BattleGteScratch*)0x1F800000;
    pQuad = g_BattleLineQuads;
    viewX = pScratch->viewX;
    viewY = pScratch->viewY;
    viewZ = pScratch->viewZ;
    i = 0;
    while (i < g_BattleLineQuadDrawCount) {
        *(Bytes8*)&pScratch->v0 = *(Bytes8*)&pQuad->v0;
        *(Bytes8*)&pScratch->v1 = *(Bytes8*)&pQuad->v1;
        pScratch->v0.vx -= viewX;
        pScratch->v0.vy -= viewY;
        pScratch->v0.vz -= viewZ;
        pScratch->v1.vx -= viewX;
        pScratch->v1.vy -= viewY;
        pScratch->v1.vz -= viewZ;
        gte_ldv01(&pScratch->v0, &pScratch->v1);
        gte_rtpt();
        gte_stsxy01(&pQuad->x, &pQuad->y);
        gte_stsz2(&sz);
        pLink = (u32*)(((sz >> 4) << 2) + (u32)pOt);
        link = *pLink;
        pTag = (u32*)((u32)pQuad & 0xFFFFFF);
        *pLink = (u32)pTag;
        *pTag = link | 0x03000000;
        i++;
        pQuad++;
    }
}

void BattleSetSpriteTimer(s32 frames) {
    if (g_BattleSpriteTimer == 0 && frames == 0xA) {
        BattlePlaySoundEffectById(0x24);
    }
    g_BattleSpriteTimer = frames;
}

void BattleDrawTimedSpritePrims(void* pOt) {
    if (g_BattleSpriteTimer != 0) {
        if (g_BattleFrameCounter & 2) {
            AddPrim(pOt, &g_BattleTextSprite0Prim[g_BattleDrawBufferIndex * 0x1C]);
            AddPrim(pOt, &g_BattleTextSprite0Prim[g_BattleDrawBufferIndex * 0x1C - 8]);
        }
        g_BattleSpriteTimer--;
    }
}

s32 BattleGetTextPrimCount(void) {
    return g_BattleTextPrimCount;
}

void BattleLoadTextTimImages(BattleTextArchive* pArchive) {
    TIM_IMAGE tim;
    RECT pad; // unused: reproduces the original's 8-byte frame slot
    BattleDrawRecord* pRec;
    s16* pClut;
    s32 texX;
    s32 i;

    g_BattleTextPrimBuffers[0] = HeapAlloc(0xFA0, 0);
    g_BattleTextPrimBuffers[1] = HeapAlloc(0xFA0, 0);
    for (i = 0; i < BATTLE_TEXT_PRIM_MAX; i++) {
        setlen(&g_BattleTextPrimBuffers[0][i], 0);
        setlen(&g_BattleTextPrimBuffers[1][i], 0);
    }
    OpenTIM(pArchive->fontTim);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[2] = -0x6F9D;
    pClut[0] = 0;
    pClut[3] = -1;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    g_BattleTextClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleTextTpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    g_BattleTextPrimCount = 0;
    OpenTIM(pArchive->timedSpriteTim);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[0] = 0;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pRec = g_BattleTextSpriteRecords;
    setlen(&pRec->sprt, 4);
    pRec->sprt.code = 0x65;
    SetDrawTPage(&pRec->tpage, 0, 0, GetTPage(0, 1, tim.prect->x, tim.prect->y));
    pRec->sprt.clut = GetClut(tim.crect->x, tim.crect->y);
    pRec->sprt.x0 = 0x40;
    pRec->sprt.y0 = 0xBE;
    pRec->sprt.w = 0xC4;
    pRec->sprt.h = 0xD;
    texX = tim.prect->x;
    pRec->sprt.u0 = texX << 2;
    pRec->sprt.v0 = tim.prect->y;
    g_BattleTextSpriteRecords[1] = *pRec;
}


void BattleSetTextCursor(s16 x, s16 y) {
    g_BattleTextCursorX = x;
    g_BattleTextCursorY = y;
}

// 4-byte entry of the g_BattleFontGlyphs font table: the glyph's texel origin and the
// cell size the glyph quad is stretched over.
typedef struct {
    /* 0x0 */ u8 u;
    /* 0x1 */ u8 v;
    /* 0x2 */ u8 w;
    /* 0x3 */ u8 h;
} BattleFontGlyph; // Size: 0x4

extern BattleFontGlyph g_BattleFontGlyphs[];

// Maps a character of the fixed-font charset onto its glyph record: digits to
// 0-9, letters to 10-35, and the handful of punctuation marks the battle text
// uses onto the symbol glyphs at the end of the table. NULL for anything else.
u8* BattleGetFontGlyph(s32 c) {
    if (c >= '0' && c <= '9') {
        c = c - '0';
    } else if (c >= 'A' && c <= 'Z') {
        c = c - 'A' + 10;
    } else {
        switch (c) {
        case '!':
            c = 0x24;
            break;
        case ':':
            c = 0x25;
            break;
        case '-':
            c = 0x26;
            break;
        case '/':
            c = 0x27;
            break;
        case '#':
            c = 0x28;
            break;
        case ' ':
            c = 0x29;
            break;
        case '\'':
            c = 0x2A;
            break;
        default:
            return NULL;
        }
    }
    return (u8*)&g_BattleFontGlyphs[c];
}

void BattleSetTextScale(s32 scale) {
    g_BattleTextScale = scale;
}

// No path returns a value, but the original's return type is not void: with a
// void return gcc leaves v0 dead at the epilogue and steals the 0x28 compare's
// `li` into the `beqz a3` delay slot, making the body one instruction short.
u32 BattleDrawTextGlyph(s32 c) {
    s32 count = g_BattleTextPrimCount;
    POLY_FT4* pPkt;
    u8* pGlyph;
    s16 x;
    s16 y;
    s32 scaledWidth;

    if (count >= 101) {
        return;
    }
    pPkt = g_BattleTextPrimBuffers[g_BattleDrawBufferIndex];
    pPkt += count;
    pGlyph = BattleGetFontGlyph(c);
    if (pGlyph == NULL) {
        return;
    }
    if (c != '(') {
        c = pGlyph[2] | 3;
        y = g_BattleTextCursorY;
        x = g_BattleTextCursorX;
        Misc6SetXY0(pPkt, x, y);
        scaledWidth = (c * g_BattleTextScale) >> 8;
        Misc6SetXY1(pPkt, x + scaledWidth, y);
        Misc6SetXY2(pPkt, x, y + pGlyph[3]);
        Misc6SetXY3(pPkt, x + scaledWidth, y + pGlyph[3]);
        Misc6SetUV0(pPkt, pGlyph[0], pGlyph[1]);
        Misc6SetUV1(pPkt, pGlyph[0] + c, pGlyph[1]);
        Misc6SetUV2(pPkt, pGlyph[0], pGlyph[1] + (pGlyph[3] + 1));
        Misc6SetUV3(pPkt, pGlyph[0] + c, pGlyph[1] + (pGlyph[3] + 1));
        pPkt->tpage = g_BattleTextTpage;
        pPkt->clut = g_BattleTextClut;
        setlen(pPkt, 9);
        Misc6SetRGBC(pPkt, g_BattleTextRed, g_BattleTextGreen, g_BattleTextBlue, BATTLE_FT4_CODE);
        g_BattleTextPrimCount++;
    }
    g_BattleTextCursorX = (u16)g_BattleTextCursorX + 2 + ((pGlyph[2] * g_BattleTextScale) >> 8);
}





s32 BattleGetTextWidth(u8* pText) {
    s32 width = 0;

    while (*pText != 0) {
        u8* pGlyph = BattleGetFontGlyph(*pText);

        pText++;
        width += 2 + ((pGlyph[2] * g_BattleTextScale) >> 8);
    }
    return width;
}

void BattleDrawTextLeft(u8* pText) {
    s32 startX = g_BattleTextCursorX;

    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = startX;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleDrawTextCentered(u8* pText) {
    s32 startX = g_BattleTextCursorX;

    g_BattleTextCursorX -= BattleGetTextWidth(pText) / 2;
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = startX;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleDrawTextRight(u8* pText) {
    s32 startX = g_BattleTextCursorX;

    g_BattleTextCursorX -= BattleGetTextWidth(pText);
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = startX;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleDrawTextRightOffset(u8* pText, s32 offsetX) {
    s32 tmp[2]; // unused: reproduces the original's 8-byte frame slot
    s32 startX = g_BattleTextCursorX;

    g_BattleTextCursorX = startX - offsetX;
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = startX;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleSetTextColor(s32 highlighted) {
    s32 white = BATTLE_TEXT_COLOR_MAX;

    if (highlighted != 0) {
        g_BattleTextGreen = BATTLE_TEXT_COLOR_MAX;
        g_BattleTextBlue = 0;
        g_BattleTextRed = g_SpuChannelMask * 20;
    } else {
        g_BattleTextRed = white;
        g_BattleTextGreen = white;
        g_BattleTextBlue = white;
    }
}


// best 87.66% / 124 bytes / 31 insns needs a VOLATILE (or __asm__-alias) read of g_SpuChannelMask, and 124 is not
// retail's 128, so it cannot link; THIS clean body is 76.72% / 100 bytes / 25 insns (re-measured this round).
//    Retail reads g_SpuChannelMask TWICE (lui/lw v1 then lui/lw a0, adjacent), derives red from the first and green
//    from the second, redoes the whole sll/addu/sll x20 chain for each, and BOTH loads sit above the `sb blue`.
//    gcc 2.7.2 CSEs the load AND the multiply when the two statements name one object, so this body needs two
//    source-level names for the one address: `volatile` gives 87.66% but pins the second load at its own statement
//    (a volatile load may not move), and the round-471 `extern s32 g_SpuChannelMaskAlt __asm__("g_SpuChannelMask")`
//    alias gives the same 124 / 31 - so neither closes the 4-byte gap. config/symbol_addrs.slus_006.64.txt has
//    only g_SpuChannelMask there and a duplicate entry stops splat. The two-volatile-casts lever (misc8) does not
//    apply: it pins a RELOAD BELOW a store, and retail here has both loads ABOVE the store.
//    Everything else is retail and order-insensitive: store order blue/red/green, the 0xFF local giving li+subu
//    where a literal 0xFF gives `nor` (72.66%), the else arm's single ori in the beqz delay slot.
// best 96.88% / 124 bytes / 31 insns (retail 128 / 32, so it cannot link). WHAT GOT THE HEAD EXACT, measured this round:
//    the two reads of g_SpuChannelMask need MIXED access, not two volatiles: `channelMask = *(volatile s32*)&g_SpuChannelMask;`
//    as the first statement (that is retail's first load, pinned there) and a PLAIN `g_SpuChannelMask` read for green, which
//    gcc then hoists above the `sb blue` so the two loads come out adjacent in retail's v1-then-a0 order. plain/plain is
//    76.72% (one load, one mul chain: both CSEd); volatile/volatile pins the second load at its own statement (87.66%,
//    measured before with an __asm__ alias too - the alias makes the same symbol_ref, so it cannot defeat the CSE either);
//    a QI local in the ELSE arm separates the arms' constants and gives retail's 128 bytes / 32 insns but 93.59%, because
//    reorg then hoists the IF arm's materialisation into the delay slot and leaves the else arm's in its block (the mirror
//    of retail). Store order blue/red/green and the arm order are insensitive. THE MISSING INSTRUCTION is a THIRD 0xFF materialisation: retail has li v0 in the branch delay slot for the ELSE arm, a separate li v0 for sb blue inside the if arm, and li v1 as the subtraction base; ours shares one constant across the arms so the delay-slot li also serves the if arm's store. The two arms each owned a 0xFF object in the original, which no single-source-constant body reproduces: gcc merges a literal 0xFF with a white local for a QI store.
// best 96.88% / 124 bytes / 31 insns, four spellings re-measured this round (retail is 128 / 32, so it cannot link).
//    NAMED RESIDUAL: ONE MISSING `li v0,0xff`, and it is a count of SOURCE OBJECTS, not a spelling. Retail has
//    THREE 0xFF materialisations - the else arm's in the beqz delay slot (v0), blue's own inside the if arm right
//    before `sb v0,blue` (v0), and the subtraction base (v1, at the subu) - while ours has TWO: the entry local
//    `white`'s ori (stolen into the delay slot by reorg) serves BOTH the else arm and the blue store, and white is
//    then reloaded into v1 as the subu base. Nothing clobbers v0 between the branch and the blue store, so retail's
//    blue li cannot be a reload of the delay-slot value: the original had a second 0xFF object in the if arm, and
//    gcc folds a literal 0xFF into the white local's live register for a QI store (cse), which is why it merges.
//    Measured this round on the same body, everything else kept exact:
//       blue literal 0xFF and both subtractions literal: 75.47% / 124 / 31 - cc1 narrows `0xFF - x` for a u8 store
//         to `nor v0,zero,v0` and sinks the plain mask load below the volatile one;
//       blue literal 0xFF, subtractions `white - ...`: 87.66% / 124 / 31 - the blue li does land at retail's
//         position but takes v1, and the subu base's copy then REUSES that v1 (still that one li short); the plain
//         mask read is also hoisted above the volatile one, so the two loads are no longer adjacent;
//       `u8 white = 0xFF;` at entry with blue = white: 83.59% / 120 / 30;
//       blue literal 0xFF plus an SI intermediate for each colour (`color = 0xFF - channelMask * 20;` then
//         `g_BattleTextRed = color;`, the SI step defeating the `nor` fold): 87.19% / 124 / 31 - and this is the
//         closest shape measured: retail's `li v0,0xff` at the blue store DOES appear, and the only remaining
//         insertion is the subu base, which then reuses the else arm's constant (the allocator hands it $a1,
//         which nothing clobbers) instead of retail's separate `li v1,0xff` (retail's else constant sits in $v0
//         and the if path's blue store plus sll chain destroy it, forcing the reload). So the last 4 bytes are
//         the register the ELSE arm's 0xFF gets: $v0 (with a paid reload) in retail, $a1 (reused) here.
//    Earlier rounds, insensitive (do not re-spend): store order blue/red/green, arm order, declaration order,
//    `volatile` or an `__asm__` alias on the second mask read (pins the load below the store), plain/plain (76.72,
//    one load, one mul chain), and a QI local in the ELSE arm (retail's 128 / 32 but 93.59, because reorg then
//    steals the IF arm's li into the delay slot - the mirror of retail). The mixed spelling (volatile first read
//    pinned at its statement, plain second read free to hoist above the blue store) is the only shape that makes
//    the two mask loads adjacent in retail's v1-then-a0 order, so it stays.
// round 641: re-measured 96.88% / 124 bytes / 31 insns (retail 128 / 32); the note is current, five bodies
//    scored, no new best. NEW THIS ROUND, and it changes the shape family: retail's missing li is the BLUE STORE's
//    own constant, and an empty `do { } while (0);` between the blue store and the red statement (the block-boundary
//    lever) DOES buy it - the if arm's literal then materialises in v0, retail's register, 87.19% with the blue li
//    present (the 0xFF literal alone, no barrier, leaves the two blocks' constants merged into the delay-slot li).
//    What wins the li and loses the rest: with the barrier the else arm's 0xFF pseudo is dead in the if arm, so
//    global_alloc parks it in $a1 and BOTH subu's reuse it (`subu v0,a1,v0`, no base reload), and the second mask
//    load no longer hoists above the blue store - 31 insns again. Splitting the subtraction into an SI intermediate
//    (`color = 0xFF - x;`) on top of the barrier gives the identical 87.19 / 124 / 31.
//    So the 3-li layout needs the else pseudo's register to be v0 (which the chain then destroys, forcing the base
//    reload) AND the blue literal to reload into v0 as well - reachable only when BOTH the 96.88 body's live-across
//    pseudo and the barrier's separated constants hold at once, which no single-source spelling measured here does.
//    NAMED RESIDUAL (unchanged): ONE missing li v0,0xff before the blue store; everything else, including the
//    8-byte frame, both mask loads in v1/a0, the chain in v0 and the base in v1, is retail's.
// round 662: re-measured 96.88% / 124 bytes / 31 insns on this body; three more spellings, no new best.
//    NEW FACT: cse merges the two arms' 0xFF across the if/else, so a three-li body needs the arms' constants to differ
//    in MODE.  A QI (u8) local in the else arm DOES buy retail's 128 / 32 but lands the MIRROR of retail - the if arm's
//    white li is hoisted into the beqz delay slot and the else arm keeps its own li in its block (93.59%).
//    (a) u8 blue in the if arm + u8 white in the else + a separate s32 intermediate per colour (that is what keeps
//        BOTH mask loads; one shared color local lets gcc CSE the second load away): 96.88 / 124 / 31 - the two QI
//        constants merge, blue's li still missing.
//    (b) blue literal 0xFF + s32 intermediates + u8 white in the else: 87.66 / 124 / 31 - blue's li appears but in
//        $a0, the second mask load is CSEd away, both subu's reuse the else's constant.
//    So retail's three lis need the if arm's blue constant to sit AFTER the two loads (or reorg hoists it out) AND to
//    differ in mode from the else's - but 255 has only QI/HI/SI and the subu forces SI, so with plain constants one
//    pair always merges.  Unexplored: a reorg COPY (an insn left in both the delay slot and its block).
// round 671: re-measured 96.88 / 124 / 31 (retail 128 / 32). NOT A PRESET QUESTION, screened on this exact body:
//    gcc-2.7.2-cdk 96.88, -O3 96.88, gcc-2.6.0 96.88 - all three identical to Default, so the missing li is not a
//    compiler-version or scheduling artefact.
//    NEW: giving blue its own 255 object costs the LOAD ADJACENCY that the 96.88 body buys.  `u8 blue = 0xFF;` in the
//    if arm (white stays SI at entry) -> 87.66 / 124 / 31: blue's li DOES appear (retail's position, but $v1), and in
//    the same compile the plain second read of g_SpuChannelMask stops hoisting above `sb blue` - it sinks below the
//    first sll/addu/sll chain into the green statement.  So the two adjacent loads at the top exist ONLY in the body
//    where `white` is the single 255 object, which is precisely the body whose blue use cse serves from it.  The two
//    facts are one fact: retail needed blue's 255 to be a different object AND the loads adjacent, and cc1 will not
//    give both.  (Same measurement for the 87.66 family already in the note above: the load hoist is the first thing
//    lost.)  No new best; residual unchanged: ONE missing `li v0,0xff` before `sb v0,g_BattleTextBlue`.
// round 693: re-measured 96.88 / 124 / 31, then 5 spellings and one 4-minute permuter run (base 101 -> best 10).
//    NEW AND DECISIVE - THE MISSING li IS NOT REACHABLE WITHOUT WRONG CODE.  The permuter's winning edit splits the
//    single 255 into two source pseudos (`offWhite = white;` at the arm top, else stores = offWhite), which puts the
//    third li at retail's position: 99.69% / 128 bytes / 32 insns with only the DELAY SLOT left (ours `li v1`, retail
//    `li v0`).  Re-assigning which pseudo the else stores use gives 98.12 / 128 / 32 with the delay slot a `nop` and
//    only TWO lis.  Both of those objects are MISPATCHES: the else block reads `$v0` while nothing on the taken path
//    defines it (objdump: `beqz a0,+0x60` / `nop` / ... / `sb v0,red`) - cc1's cse treats the constant as available
//    across the branch, which is only sound in retail's stream because retail's li SITS IN THE DELAY SLOT and defines
//    it for both paths.  So the 3-li arrangement appears in our cc1 exactly when the else path is broken; the honest
//    bodies are all 2-li and 124 bytes.  Do not port a permuter candidate here without disassembling the else block.
//    Also measured this round, reverted: literals in the else arm (its own QI 0xFF object) = 93.59 / 128 / 32, the
//    mirrored li placement the round-662 note predicts; arms INVERTED (`if (highlighted == 0)` with the literal arm as the
//    then block) = 14.53 / 128 / 32, branch polarity and both blocks swap; `(u8)white` for the blue store = 96.88 /
//    124 / 31, cse folds the cast back to the SI constant.
void BattleSetMarkedTextColor(s32 highlighted) {
    s32 white = BATTLE_TEXT_COLOR_MAX;

    if (highlighted != 0) {
        u_short blue;

        blue = BATTLE_TEXT_COLOR_MAX;
        g_BattleTextBlue = blue;
        g_BattleTextRed = white - g_SpuChannelMask * 20;
        g_BattleTextGreen = white - g_SpuChannelMask * 20;
    } else {
        g_BattleTextRed = white;
        g_BattleTextGreen = white;
        g_BattleTextBlue = white;
    }
}

// Builds the queue of records the current story progress allows; filterByProgress 0 takes them all.
void BattleBuildFighterList(s32 filterByProgress) {
    s32 i;
    s32 progress;
    BattleFighterRecord* pRecord;

    progress = g_GameState.fieldScriptMemory[0];
    g_BattleEntries = HeapAlloc(0xC4, 1);
    g_BattleEntryCount = 0;
    for (i = 0; i < 0x31; i++) {
        pRecord = &g_BattleFighterRecords[i];
        if (filterByProgress == 0 || g_BattleFighterActionRows[i].requiredProgress <= progress) {
            g_BattleEntries[g_BattleEntryCount++] = (s32*)pRecord;
        }
    }
    if (filterByProgress != 0) {
        BattleAppendExtraQueueEntry();
    }
}

void BattleInitSpriteRectTable(void) {
    s32 tmp[12]; // unused: reproduces the original's 0x48 frame
    BattleSprite* pSprite;
    s32 clutY;
    s32 row;
    s32 col;
    s16 texX;
    s16 texY;

    g_BattleSpriteRects = HeapAlloc(0x3D4, 0);
    pSprite = g_BattleSpriteRects;
    clutY = 0x1FF;
    for (row = 0; row < BATTLE_SPRITE_RECT_GRID; row++) {
        texX = 0x1A0 + row * 0x20;
        for (col = 0; col < BATTLE_SPRITE_RECT_GRID; col++) {
            texY = col * 0x40;
            pSprite->clutX = 0x200;
            pSprite->clutY = clutY--;
            pSprite->clutW = 0x80;
            pSprite->clutH = 1;
            pSprite->texX = texX;
            pSprite->texY = texY;
            pSprite->texW = 0x1E;
            pSprite->texH = 0x40;
            pSprite++;
        }
    }
}

void BattleDrawEntrySpriteQuad(s32 entryIndex, POLY_FT4* pPkt, s32 side, s32 x, s32 shade) {
    BattleSprite* pSprite;
    s32 grow;
    s32 xRight;
    s32 yBottom;
    s32 entryCount;
    s32 u;
    s32 x0;
    s32 y0;
    s32 x1;
    s32 y1;

    if (side != 0) {
        x = x + 0xD3;
    } else {
        x = x + 0x33;
    }
    entryCount = g_BattleEntryCount;
    if (entryIndex > entryCount - 1) {
        entryIndex -= entryCount;
    }
    if (entryIndex < 0) {
        entryIndex += entryCount;
    }
    entryIndex = *g_BattleEntries[entryIndex];
    pSprite = &g_BattleSpriteRects[entryIndex];
    if (shade == 0x40) {
        setlen(pPkt, 9);
        pPkt->code = 0x2D;
        Misc6SetXY0(pPkt, x, 0x30);
        Misc6SetXY1(pPkt, x + 0x3C, 0x30);
        Misc6SetXY2(pPkt, x, 0x70);
        Misc6SetXY3(pPkt, x + 0x3C, 0x70);
    } else {
        shade = shade + 0x40;
        setlen(pPkt, 9);
        Misc6SetRGBC(pPkt, shade, shade, shade, BATTLE_FT4_CODE);
        shade = shade - 0x40;
        shade = shade >> 4;
        x0 = x + 4 - shade;
        y0 = 0x34 - shade;
        Misc6SetXY0(pPkt, x0, y0);
        xRight = x0 + 0x34;
        grow = shade * 2;
        x1 = xRight + grow;
        Misc6SetXY1(pPkt, x1, y0);
        yBottom = y0 + 0x38;
        y1 = yBottom + grow;
        Misc6SetXY2(pPkt, x0, y1);
        Misc6SetXY3(pPkt, x1, y1);
    }
    u = pSprite->texX * 2;
    Misc6SetUV0(pPkt, u, pSprite->texY);
    Misc6SetUV1(pPkt, u + 0x3B, pSprite->texY);
    Misc6SetUV2(pPkt, u, pSprite->texY + 0x3F);
    Misc6SetUV3(pPkt, u + 0x3B, pSprite->texY + 0x3F);
    pPkt->clut = GetClut(pSprite->clutX, pSprite->clutY);
    pPkt->tpage = GetTPage(1, 0, pSprite->texX & 0xFF80, pSprite->texY);
    AddPrim(g_BattleRootOrderingTable, pPkt);
}








// 4-s16 set of cursor-arrow part offsets, indexed by the sign of the cursor's
// step: entry 0 for a leftward step, entry 1 for a rightward one.
typedef struct {
    /* 0x0 */ s16 indexDelta0;
    /* 0x2 */ s16 indexDelta1;
    /* 0x4 */ s16 indexDelta2;
    /* 0x6 */ s16 xOffset;
} BattleCursorOffset; // Size: 0x8

extern BattleCursorOffset g_BattleCursorArrowOffsets[];
extern POLY_FT4 g_BattleFighterSelectPrims[];
extern u8 g_StrBattleVersus[];
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursor1Offset;
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;

void BattleDrawEntrySpriteQuad(s32 entryIndex, POLY_FT4* pPkt, s32 side, s32 x, s32 shade);
s32 BattleTestSlotBit(s32 slot);

// Slides the two cursors (36 pixels, decaying to 0) after an index change, then draws each
// cursor's entry sprite, its arrow parts and the two entries' names.
void BattleDrawFighterSelection(void) {
    POLY_FT4* pPkt;
    s32 tmp[8]; // unused: reproduces the original's 0x20 of stack locals
    s32 delta;
    s32 stepSign;

    pPkt = &g_BattleFighterSelectPrims[g_BattleDrawBufferIndex * 10];

    delta = g_BattlePrevCursorIndex0 - g_BattleCursorIndex0;
    if (delta != 0) {
        if (__builtin_abs(delta) >= 4) {
            delta = -delta;
        }
        if (delta <= 0) {
            g_BattleCursor0Step = 0x24;
        } else {
            g_BattleCursor0Step = -0x24;
        }
        g_BattleCursor0Offset = g_BattleCursor0Step = g_BattleCursor0Step;
    }
    delta = g_BattlePrevCursorIndex1 - g_BattleCursorIndex1;
    if (delta != 0) {
        if (__builtin_abs(delta) >= 4) {
            delta = -delta;
        }
        if (delta <= 0) {
            g_BattleCursor1Step = 0x24;
        } else {
            g_BattleCursor1Step = -0x24;
        }
        g_BattleCursor1Offset = g_BattleCursor1Step = g_BattleCursor1Step;
    }

    if (g_BattleCursor0Step != 0) {
        if (g_BattleCursor0Step > 0) {
            g_BattleCursor0Step -= 2;
        } else {
            g_BattleCursor0Step += 2;
        }
    }
    if (g_BattleCursor0Offset != 0) {
        if (g_BattleCursor0Offset > 0) {
            g_BattleCursor0Offset -= 4;
        } else {
            g_BattleCursor0Offset += 4;
        }
    }
    if (g_BattleCursor1Step != 0) {
        if (g_BattleCursor1Step > 0) {
            g_BattleCursor1Step -= 2;
        } else {
            g_BattleCursor1Step += 2;
        }
    }
    if (g_BattleCursor1Offset != 0) {
        if (g_BattleCursor1Offset > 0) {
            g_BattleCursor1Offset -= 4;
        } else {
            g_BattleCursor1Offset += 4;
        }
    }

    stepSign = g_BattleCursor0Step >= 0;
    g_BattlePrevCursorIndex0 = g_BattleCursorIndex0;
    g_BattlePrevCursorIndex1 = g_BattleCursorIndex1;
    BattleDrawEntrySpriteQuad(g_BattleCursorIndex0, pPkt++, 0,
                              g_BattleCursor0Offset, (0x24 - __builtin_abs(g_BattleCursor0Offset)) * 64 / 0x24);
    if ((g_BattleSlotConfirmFlags & 1) == 0) {
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[stepSign].indexDelta0, pPkt++, 0,
                                  g_BattleCursorArrowOffsets[stepSign].xOffset + g_BattleCursor0Step, __builtin_abs(g_BattleCursor0Step) * 64 / 0x24);
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[stepSign].indexDelta1, pPkt++, 0,
                                  -0x24, 0);
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[stepSign].indexDelta2, pPkt++, 0,
                                  0x24, 0);
    }

    stepSign = g_BattleCursor1Step >= 0;
    BattleDrawEntrySpriteQuad(g_BattleCursorIndex1, pPkt++, 1,
                              g_BattleCursor1Offset, (0x24 - __builtin_abs(g_BattleCursor1Offset)) * 64 / 0x24);
    if ((g_BattleSlotConfirmFlags & 2) == 0) {
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[stepSign].indexDelta0, pPkt++, 1,
                                  g_BattleCursorArrowOffsets[stepSign].xOffset + g_BattleCursor1Step, __builtin_abs(g_BattleCursor1Step) * 64 / 0x24);
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[stepSign].indexDelta1, pPkt++, 1,
                                  -0x24, 0);
        BattleDrawEntrySpriteQuad(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[stepSign].indexDelta2, pPkt, 1, 0x24, 0);
    }

    BattleSetTextCursor(0xA0, 0x78);
    BattleDrawTextCentered(g_StrBattleVersus);
    BattleSetTextCursor(0x50, 0x78);
    if (BattleTestSlotBit(g_BattleEntries[g_BattleCursorIndex0][0]) != 0) {
        BattleSetMarkedTextColor(g_BattleSlot0TextColor);
    } else {
        BattleSetTextColor(g_BattleSlot0TextColor);
    }
    BattleDrawTextCentered((u8*)g_BattleEntries[g_BattleCursorIndex0][2]);
    BattleSetTextCursor(0xF0, 0x78);
    if (BattleTestSlotBit(g_BattleEntries[g_BattleCursorIndex1][0]) != 0) {
        BattleSetMarkedTextColor(g_BattleSlot1TextColor);
    } else {
        BattleSetTextColor(g_BattleSlot1TextColor);
    }
    BattleDrawTextCentered((u8*)g_BattleEntries[g_BattleCursorIndex1][2]);
    BattleSetTextColor(0);
}












// PARKED 86.78% / 1500 bytes / 375 insns - EXACTLY retail's size (round 545, Default).
//   Round 545 progress: the old 86.07/1496 body re-read each cursor's offset global twice (once
//   for the abs, once as arg3) and rematerialised BOTH constants, so its frame was 0x48 with three
//   saved regs.  Giving the shade range a source local (`s32 range = 0x24;` before the first shade
//   block, used in the two `range - step` subtractions, divisor still the literal) buys retail's
//   `ori s3,zero,0x24`, the s3 save/restore and therefore retail's 0x50 frame and 1500 bytes with
//   375 insns, and the whole prologue now matches.  Placing that assignment at the top of the
//   function instead of at the first use is 86.75 and puts `li s3,0x24` in the prologue (retail
//   sets it at the use).
//   Still open, in order of size:
//   1. THE ALIAS TRAP (+4 per cursor block = +8): each decay block ends
//      `sw Step / lw Step / sw Step / sw Offset`; ours is `sw / sw` because cse forwards the store
//      to the load.  Measured unreachable by spelling in round 536 (a second name at the address
//      does give the four instructions but is not shippable C).  Retail's load re-forms the address
//      into v0 (`lui v0,%hi` / `lw 0(v0)`) while its stores go through $at, so in RTL the store was
//      `(mem (symbol_ref))` and the load went through a pseudo holding the address - i.e. the read
//      was written through a pointer.  Not tried: `s32 *pStep = &g_BattleCursor0Step;` live across
//      the store (a pointer local makes the two MEMs unequal, which is the only shape that stops
//      the forward), but +8 would put the body 7 over, so it cannot be the whole answer.
//   2. THE DECAY BLOCK delta/abs SHAPE (+2, both blocks): retail is
//      `subu v1,a1,v1 / bgez v1,L / move v0,v1 / negu v0,v0 / L: slti v0,v0,4 / bnez` and
//      `bgtz v1,L(delay li v0,-0x24) / li v0,0x24`; ours gets delta in a1 (`subu a1,a1,v1` then
//      `move v1,a1`), negates that copy in place so reorg duplicates the `slti` into the bgez delay
//      slot, and gets the inverted polarity `blez a1,L(delay li v1,0x24) / li v1,-36`.  Round 536
//      measured `step = delta; if (step < 0) step = -step;`, the if/else and the ternary all
//      identical at the old body; the different allocation above may make them differ now.
//   3. the s2 magic (0x38E38E39) is materialised once by retail (3 insns: two `lui` from reorg plus
//      one `ori`) and twice by us; it follows the same register pressure as (1).
//   Round 633: un-parked and re-measured 86.78% / 1500 / 375 (the note is current). Four scored runs,
//   no new best - the only spelling knobs left in (2) are ties: `step = delta; if (step < 0) step = -step;`
//   and `if (delta < 0) step = -step;` both give the identical 254-line stream, so the decay block's
//   delta-in-$a1 / step-in-$v1 hand-out is a global_alloc choice, not a statement shape. New this round:
//   dividing the two shade expressions by the `range` local instead of the literal 0x24 (the realistic
//   form) is 82.30% / 1428 bytes / 357 insns - cc1 stops folding the 0x38E38E39 magic and emits a
//   different, SHORTER expansion, so the literal divisor stays. Next lead is unchanged: the alias
//   read-back of (1) is the only residual with a known +8, and it needs a pointer live across the store.
//   Proved earlier and still true: the second call of each cursor block passes shade =
//   (abs(step) << 6) / 0x24 (NOT the 0x24 - abs form of the first call); the offset table must be
//   indexed at the use (g_BattleCursorArrowOffsets[sign].indexDeltaN); g_BattleCursorArrowOffsets is two 8-byte s16 quads
//   {1,-1,2,36} / {-1,-2,1,-36} indexed by `g_BattleCursorNStep >= 0`; the function takes no
//   parameters; the six decay blocks, the 3rd/4th calls and the HUD tail are exact.





void BattleClearTextSpriteEntries(void) {
    g_BattleTextSpriteEntry1 = 0;
    g_BattleTextSpriteEntry0 = 0;
    g_BattleTextEntryCursor = 0;
}
