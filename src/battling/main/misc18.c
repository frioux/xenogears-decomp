#include "common.h"
#include "battling/actor.h"
#include "battling/option.h"

// battle actor.h is not includable in this overlay, so the constants these
// bodies share with the other battle units are spelled here again.
// Half and three-quarter turn of the 12-bit angle space; BATTLE_ANGLE_HALF_TURN is
// spelled the same in battling/misc17.c, battle/misc3.c and battle/misc4.c.
#define BATTLE_ANGLE_HALF_TURN 0x800
#define BATTLE_ANGLE_THREE_QUARTER_TURN 0xC00
// The gauge's full value. An actor's break threshold is this minus its
// breakThresholdOffset, and the points within BATTLE_BREAK_PROXIMITY_RANGE above
// that threshold are the proximity BattleGetActorBreakProximity reports as 1.
#define BATTLE_GAUGE_FULL 0x1000
#define BATTLE_BREAK_PROXIMITY_RANGE 0x200
// The offset between the map's centre and the field coordinates. Both position
// tests shift the point by it before asking which side of the centre it is on
// (battling/misc9.c names the same value BATTLE_SPOKE_RADIUS, misc10 stores it as
// the scene origin).
#define BATTLE_SCENE_ORIGIN_OFFSET 0x3F80
// State 2 takes its action once the AI's target distance (BattleVectorDistance of the
// two positions, battling/misc2.c) reaches this.
#define BATTLE_AI_TARGET_DISTANCE_MIN 1201

// The message ids an action queues, indexed by action; 0 means none.
typedef struct {
    /* 0x0 */ u8 messages[3];
} BattleActionMessages; // Size: 0x3

extern s32 BattleActorCanAddGaugePoints(BattleActor* p, s32 arg1);
extern void BattleActorTryBackstep(BattleActor* p);
extern void BattleQueueMessage(BattleActor* p, s32 arg1);
extern u8 g_BattleRubberBandEnabled;
extern u32 BattleGetGridCellAtPosition(VECTOR* p);
extern void BattleRollWorkActionFlags(BattleWork* pWork);
extern s32 BattleRollActorFlag8000(BattleActor* pActor, s32 arg1);
extern s32 g_BattleActorDistance2D;
extern s32 BattleTryUpdateFacingFromPosition(BattleActor* pActor, BattleWork* pWork);
extern s32 BattleQueueActionMessages(BattleActor* pActor, BattleWork* pWork);
extern void BattleResetMessageQueue(BattleActor* p);
extern BattleWork g_BattleWorkSlots;
extern BattleWork g_BattleWorkSlotPlayer2;
extern BattleActionMessages g_BattleActionMessages[];
extern u8 g_BattleIsEventBattle;
extern void BattleUpdateWorkState0(BattleActor* pActor, BattleWork* pWork);
extern void BattleUpdateWorkState1(BattleActor* pActor, BattleWork* pWork);
extern void BattleUpdateWorkState3(BattleActor* pActor, BattleWork* pWork);
extern void BattleUpdateWorkState2(BattleActor* pActor, BattleWork* pWork);
extern void BattleUpdateActorApproach(BattleActor* p, s32 arg1, s32 arg2);
extern s32 BattleIsGaugeAboveFraction(BattleActor* p, s32 arg1);
extern s32 g_BattleAiTargetDistance;


s32 BattleCheckActorBelowBreakThreshold(BattleActor* pActor, s32 checkGaugeLimit) {
    if (checkGaugeLimit != 0) {
        return BattleActorCanAddGaugePoints(pActor, pActor->breakThresholdOffset);
    }
    return pActor->gaugePoints < BATTLE_GAUGE_FULL - pActor->breakThresholdOffset;
}

s32 BattleGetActorBreakThreshold(BattleActor* pActor, BattleWork* pWork) {
    return BATTLE_GAUGE_FULL - pActor->breakThresholdOffset;
}

s32 BattleGetActorBreakProximity(BattleActor* pActor) {
    s32 points;
    s32 threshold;

    points = pActor->gaugePoints;
    threshold = pActor->pWork->breakThreshold;
    return (threshold - BATTLE_BREAK_PROXIMITY_RANGE < points) ? !(threshold < points) : 2;
}

// retail spells each limit as (x * k) << 6 >> 4; folding it to x * (4 * k) is 2 insns shorter
s32 BattleRollActorActionChance(BattleActor* pActor, s32 unused) {
    BattleWork* pWork;

    pWork = pActor->pWork;
    if ((rand() & 0xFF) < ((pWork->actionChance0 * 5) << 6) >> 4) {
        if (BattleCheckActorBelowBreakThreshold(pActor, 0) != 0) {
            goto tail;
        }
        if (BattleIsGaugeAboveFraction(pActor, 0xC0) != 0) {
            goto tail;
        }
        if ((rand() & 0xFF) < ((pWork->actionChance3 * 3) << 6) >> 4) {
            goto tail;
        }
        if (BattleIsGaugeAboveFraction(pActor, 0x80) == 0) {
            return 0;
        }
        if (pActor->pTarget->gaugeValue < pActor->gaugeValue) {
            goto tail;
        }
        return 0;
    }
    if ((rand() & 0xFF) >= ((pWork->actionChance3 * 5) << 6) >> 4) {
        return 0;
    }
tail:
    if ((rand() & 0xFF) < pWork->actionChance2) {
        if (pActor->pTarget->state == 4) {
            return 0;
        }
        if (BattleIsGaugeAboveFraction(pActor->pTarget, 0x20) != 0) {
            return 1;
        }
        if (pActor->pTarget->gaugeValue < pActor->gaugeValue) {
            return 0;
        }
    }
    return 1;
}
s32 BattleRollActorFlag8000(BattleActor* pActor, s32 checkDistance) {
    BattleWork* pWork;

    pWork = pActor->pWork;
    if (checkDistance != 0) {
        if ((rand() & 0xFF) < pWork->actionChance0) {
            if (g_BattleActorDistance2D < 0x600) {
                return 0;
            }
        }
    }
    if (BattleGetActorBreakProximity(pActor) != 0) {
        return 1;
    }
    return ((rand() & 0xFF) < pWork->actionChance3);
}

void BattleRollWorkActionFlags(BattleWork* pWork) {
    pWork->flags.bits.actionChance0Roll = (rand() & 0xFF) < pWork->actionChance0;
    pWork->flags.bits.actionChance1Roll = (rand() & 0xFF) < pWork->actionChance1;
    pWork->flags.bits.attackRoll = rand() & 1;
    pWork->flags.bits.actionChance2Roll = (rand() & 0xFF) < pWork->actionChance2;
    pWork->flags.bits.unk2C_8 = ((rand() & 0xFF) < pWork->actionChance0) && ((rand() % 10) < 3);
    pWork->flags.bits.random = rand();
    pWork->savedHitsTaken = pWork->pOwner->hitsTaken;
}
void BattleQueueMessages4Then3(BattleActor* pActor) {
    if ((pActor->pTarget->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000) {
        if ((rand() & 3) != 0) {
            return;
        }
    }
    if (g_BattleRubberBandEnabled != 0) {
        BattleActorTryBackstep(pActor);
        BattleQueueMessage(pActor, 4);
        BattleQueueMessage(pActor, 3);
        return;
    }
    if ((pActor->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) != 0x20000000) {
        BattleQueueMessage(pActor, 3);
        return;
    }
    BattleQueueMessage(pActor, 4);
    BattleQueueMessage(pActor, 3);
}s32 BattleCheckPositionPastMapCenter(VECTOR* pPos) {
    VECTOR pos;

    pos = *pPos;
    pos.vx -= BATTLE_SCENE_ORIGIN_OFFSET;
    pos.vz -= BATTLE_SCENE_ORIGIN_OFFSET;
    if (pos.vx > 0 && pos.vz > 0) {
        return 1;
    }
    return ((BattleGetGridCellAtPosition(pPos) & 0x3000000) ^ 0x1000000) < 1;
}extern long ratan2(long y, long x);
extern s32 g_BattleFacingAngle;

s32 BattleSetFacingFromPosition(VECTOR* pPos, BattleWork* pWork) {
    VECTOR pos;
    s32 angle;
    s16 d;
    u8 ticks;

    pos = *pPos;
    pos.vx -= BATTLE_SCENE_ORIGIN_OFFSET;
    pos.vz -= BATTLE_SCENE_ORIGIN_OFFSET;
    angle = ratan2(pos.vx, pos.vz);
    pWork->targetAngle =
        (((angle & 0xFFF) >= 0x201) ? BATTLE_ANGLE_HALF_TURN : BATTLE_ANGLE_THREE_QUARTER_TURN) - g_BattleFacingAngle;
    pWork->maxDistance = 0xFF;
    return 0;
}
// The middle distance arm returns no value: retail's taken edge hands back the
// comparison's own 1 from $v0, and a `return 1;` there costs an instruction retail
// does not have. The body runs to the end of the if, so its false path falls into
// the epilogue with $v0 still holding the callee's 0.
s32 BattleTryUpdateFacingFromPosition(BattleActor* pActor, BattleWork* pWork) {
    s32 distance;

    if (g_BattleIsEventBattle == 0) {
        return 0;
    }
    if ((pActor->flags & BATTLE_ACTOR_FLAG_PLAYER2) == 0) {
        return 0;
    }
    if (BattleCheckPositionPastMapCenter(&pActor->position) != 0) {
        BattleSetFacingFromPosition(&pActor->position, pWork);
        return 1;
    }
    if (BattleCheckPositionPastMapCenter(&pActor->pTarget->position) != 0) {
        distance = pActor->pTarget->nearestEffectDistance;
        if (distance < 0x800) {
            pActor->flags |= 0x8000;
            pWork->setFlag8000 = 1;
            pWork->maxDistance = 0xFF;
            pWork->targetAngle = BATTLE_ANGLE_HALF_TURN;
            pActor->targetAngle = BATTLE_ANGLE_HALF_TURN;
            return 1;
        }
        if (distance < 0x1001) {
            return;
        }
        pActor->flags &= 0xFFFF7FFF;
        pWork->setFlag8000 = 0;
        pWork->maxDistance = 0;
        pActor->targetAngle = BATTLE_ANGLE_HALF_TURN;
        return 1;
    }
}

void BattleSetActorFlag2AndClearQueue(BattleActor* pActor, BattleWork* pWork) {
    u8 difficulty;

    difficulty = pWork->difficulty;
    if (difficulty >= 2) {
        pActor->flags |= 2;
        BattleResetMessageQueue(pActor);
        return;
    }
    if (difficulty != 0) {
        if (!(pWork->flags.bits.random & 1)) {
            return;
        }
    } else if (pWork->flags.bits.random % 6 != 0) {
        return;
    }
    pActor->flags |= 2;
    BattleResetMessageQueue(pActor);
}

void BattleEnterWorkState0(BattleActor* pActor) {
    BattleWork* pWork;

    pWork = pActor->pWork;
    pWork->phase = 0;
    pWork->state = 0;
    pWork->delay = (2 - pWork->difficulty) * 30 + 0x5A;
    BattleRollWorkActionFlags(pWork);
}
void BattleUpdateWorkState0(BattleActor* pActor, BattleWork* pWork) {
    s32 distance;

    pWork->maxDistance = 0;
    pWork->setFlag8000 = 0;
    pWork->targetAngle = 0;
    if (BattleTryUpdateFacingFromPosition(pActor, pWork) != 0) {
        return;
    }
    if (g_BattleActorDistance2D < 0x200) {
        if (pWork->flags.bits.attackRoll != 0) {
            BattleEnterWorkState1(pActor);
        } else if (pWork->difficulty != 0) {
            BattleEnterWorkState2(pActor, 1);
        }
        if (pActor->pTarget->actionPhase == 2) {
            BattleSetActorFlag2AndClearQueue(pActor, pWork);
        }
        if (pActor->hitsTaken + 2 < pWork->savedHitsTaken) {
            BattleEnterWorkState1(pActor);
        }
    }
    distance = pActor->pTarget->nearestEffectDistance;
    if (distance < 0x400) {
        BattleEnterWorkState2(pActor, 3);
        pWork->setFlag8000 = 1;
    }
    switch (pWork->phase) {
    case 0:
        if (--pWork->delay < 0) {
            pWork->phase++;
        }
        if (pActor->pTarget->state != 0) {
            break;
        }
        if (pWork->flags.bits.attackRoll != 0) {
            if (BattleRollActorActionChance(pActor, 0) != 0) {
                BattleQueueMessages4Then3(pActor);
            }
            BattleEnterWorkState3(pActor, 0);
        }
        break;
    case 1:
        if (BattleCheckActorBelowBreakThreshold(pActor, 0) != 0) {
            BattleEnterWorkState3(pActor, 0);
        }
        break;
    }
}
void BattleQueueRandomMessages(BattleActor* pActor) {
    s32 count;
    s32 roll;

    roll = rand() % 10;
    count = 1;
    if (roll >= 2) {
        count = 2;
    }
    if (roll >= 5) {
        count++;
    }
    for (; count != 0; count--) {
        BattleQueueMessage(pActor, (rand() & 1) + 1);
    }
}

void BattleQueueMessagesAndSetScaledDelay(BattleActor* pActor, BattleWork* pWork) {
    int one;

    if (pActor->pTarget->state == 4) {
        if ((pWork->flags.flags & 0xA00) == 0x200) {
            BattleQueueMessages4Then3(pActor);
            pWork->delay = 3;
        }
    } else {
        one = 1;
        BattleQueueRandomMessages(pActor);
        pWork->delay = (2 - pWork->difficulty) * 20 + (rand() % 20 + one);
    }
    BattleRollWorkActionFlags(pWork);
}
s32 BattleQueueActionMessages(BattleActor* pActor, BattleWork* pWork) {
    s32 choice;
    s32 i;
    s32 one;

    choice = pActor->flaggedActionCount;
    if (choice == 0) {
        return 1;
    }
    choice = rand() % choice;
    for (i = 0; i < BATTLE_ACTION_SLOT_COUNT; i++) {
        if (pActor->pActionRow->actionPercents[i] == 0) {
            continue;
        }
        if (pActor->pActions[i].flags == 0) {
            continue;
        }
        if (choice == 0) {
            if (g_BattleActionMessages[i].messages[0] != 0) {
                BattleQueueMessage(pActor, g_BattleActionMessages[i].messages[0]);
            }
            if (g_BattleActionMessages[i].messages[1] != 0) {
                BattleQueueMessage(pActor, g_BattleActionMessages[i].messages[1]);
            }
            if (g_BattleActionMessages[i].messages[2] != 0) {
                BattleQueueMessage(pActor, g_BattleActionMessages[i].messages[2]);
            }
            break;
        }
        choice--;
    }
    one = 1;
    pWork->delay = (2 - pWork->difficulty) * 20 + (rand() % 20 + one);
    BattleRollWorkActionFlags(pWork);
    return 0;
}

void BattleEnterWorkState1(BattleActor* pActor) {
    BattleWork* pWork;
    u8 difficulty;

    pWork = pActor->pWork;
    pWork->state = 1;
    BattleQueueMessagesAndSetScaledDelay(pActor, pWork);
    difficulty = pWork->difficulty;
    if (difficulty >= 2) {
        pWork->ticks = rand() % 8 + 1;
    } else if (difficulty != 0) {
        pWork->ticks = rand() % 6 + 1;
    } else {
        pWork->ticks = rand() % 4 + 1;
    }
    pWork->maxDistance = 0;
    pWork->setFlag8000 = 0;
    BattleRollWorkActionFlags(pWork);
}

s32 BattleDecideActorAction(BattleActor* pActor, BattleWork* pWork) {
    if (pActor->flaggedActionCount != 0) {
        if ((rand() & 1) == 0) {
            return 1;
        }
        if ((rand() & 1) != 0 && BattleRollActorActionChance(pActor, 0) != 0) {
            BattleQueueMessages4Then3(pActor);
            return 0;
        }
        if (g_BattleActorDistance2D < 0x1001) {
            BattleQueueActionMessages(pActor, pWork);
            return 0;
        }
        return 1;
    }
    if (BattleRollActorActionChance(pActor, 0) != 0) {
        BattleQueueMessages4Then3(pActor);
        return 0;
    }
    return 1;
}
void BattleUpdateWorkState1(BattleActor* pActor, BattleWork* pWork) {
    u8 ticks;

    if (BattleTryUpdateFacingFromPosition(pActor, pWork) != 0) {
        return;
    }
    if (pActor->actionPhase != 2 && pActor->pTarget->actionPhase == 2) {
        BattleSetActorFlag2AndClearQueue(pActor, pWork);
    }
    if (pActor->pTarget->nearestEffectDistance > 0x200 && pActor->pTarget->nearestEffectDistance < 0x600 && pWork->difficulty != 0) {
        BattleSetActorFlag2AndClearQueue(pActor, pWork);
    }
    if (--pWork->delay > 0) {
        return;
    }
    if (g_BattleActorDistance2D >= 0x301) {
        switch (rand() % 10) {
        case 0:
            if ((rand() & 0xFF) < pWork->actionChance1) {
                break;
            }
            BattleEnterWorkState2(pActor, 0);
            break;
        case 2:
            if (pActor->flaggedActionCount != 0) {
                BattleQueueActionMessages(pActor, pWork);
                break;
            }
            /* fall through */
        case 1:
            BattleEnterWorkState0(pActor);
            break;
        case 3:
        case 4:
        case 5:
            if (BattleDecideActorAction(pActor, pWork) != 0) {
                BattleEnterWorkState0(pActor);
            }
            break;
        case 6:
        case 7:
        case 8:
        case 9:
            BattleEnterWorkState3(pActor, 0);
            break;
        }
    }
    ticks = pWork->ticks;
    pWork->ticks = ticks + 0xFF;
    if (ticks != 0) {
        BattleQueueMessagesAndSetScaledDelay(pActor, pWork);
    } else {
        BattleEnterWorkState2(pActor, rand() & 1);
    }
}
void BattleEnterWorkState3(BattleActor* pActor, s32 unused) {
    BattleWork* pWork;
    s32 roll;
    s16 d;
    u8 ticks;

    pWork = pActor->pWork;
    pWork->state = 3;
    roll = rand();
    pWork->ticks = roll % 4 + 1;
    pWork->delay = 0;
    BattleRollWorkActionFlags(pWork);
    pWork->setFlag8000 = BattleRollActorFlag8000(pActor, 1);
    pWork->flags.bytes.effectReactCount = 0;
}
void BattleUpdateWorkState3(BattleActor* pActor, BattleWork* pWork) {
    s16 angle;
    s32 distance;
    s32 roll;
    s16 delay;
    u8 ticks;

    if (BattleCheckPositionPastMapCenter(&pActor->pTarget->position) != 0 && g_BattleIsEventBattle != 0 &&
        (pActor->flags & BATTLE_ACTOR_FLAG_PLAYER2) != 0) {
        BattleEnterWorkState0(pActor);
        return;
    }
    if (pActor->pTarget->pNearestEffect->mode == 1) {
        distance = pActor->pTarget->nearestEffectDistance;
        if (distance < 0x500 && pWork->difficulty != 0) {
            pWork->setFlag8000 = 1;
            angle = -0x400;
            if (pWork->flags.bits.attackRoll != 0) {
                angle = 0x400;
            }
            pWork->targetAngle = angle;
            if (pWork->difficulty >= 2 && (rand() & 0xFF) < pWork->actionChance1 &&
                BattleRollActorActionChance(pActor, 0) != 0 && pWork->flags.bits.attackRoll != 0) {
                if ((rand() & 3) == 0) {
                    BattleQueueMessage(pActor, 4);
                }
                BattleQueueMessages4Then3(pActor);
                pWork->flags.bytes.effectReactCount = 0;
            }
            pWork->flags.bytes.effectReactCount++;
        }
    }
    if (g_BattleActorDistance2D < 0x180) {
        if ((rand() & 3) == 0) {
            BattleQueueMessage(pActor, 4);
        }
        BattleEnterWorkState1(pActor);
    }
    if (BattleGetActorBreakProximity(pActor) == 0) {
        pWork->setFlag8000 = 0;
    }
    if (pWork->delay < 0) {
        pWork->targetAngle = rand() % 1536 - 0x300;
        roll = rand();
        if (pWork->flags.flags & 0x400) {
            delay = roll % 120 + 10;
        } else {
            delay = roll % 100 + 10;
        }
        ticks = pWork->ticks;
        pWork->delay = delay;
        pWork->maxDistance = 0xFF;
        if (ticks != 0) {
            pWork->ticks = ticks - 1;
        } else {
            if ((rand() & 3) == 0) {
                BattleQueueMessage(pActor, 4);
            }
            if (BattleDecideActorAction(pActor, pWork) != 0) {
                BattleEnterWorkState0(pActor);
            }
            pWork->ticks = rand() % 4 + 1;
        }
    }
    pWork->delay--;
}
void BattleEnterWorkState2(BattleActor* pActor, s32 unused) {
    BattleWork* pWork;

    pWork = pActor->pWork;
    pWork->state = 2;
    if (rand() % 3 == 0) {
        BattleActorTryBackstep(pActor);
    }
    pWork->actionDistance = rand() % 1536 + 0x100;
    pWork->delay = 0;
    pWork->ticks = rand() % 5 + 3;
    BattleRollWorkActionFlags(pWork);
    pWork->setFlag8000 = BattleRollActorFlag8000(pActor, 0);
    pWork->flags.bytes.effectReactCount = 0;
}
void BattleUpdateWorkState2(BattleActor* pActor, BattleWork* pWork) {
    s16 angle;
    s32 distance;
    s32 roll;
    s16 delay;
    u8 ticks;

    if (BattleTryUpdateFacingFromPosition(pActor, pWork) != 0) {
        return;
    }
    if (pActor->pTarget->pNearestEffect->mode == 1) {
        distance = pActor->pTarget->nearestEffectDistance;
        if (distance < 0x500 && pWork->difficulty != 0) {
            pWork->setFlag8000 = 1;
            angle = -0x400;
            if (pWork->flags.bits.attackRoll != 0) {
                angle = 0x400;
            }
            pWork->targetAngle = angle;
            if (pWork->difficulty >= 2 && BattleRollActorActionChance(pActor, 0) != 0 &&
                pWork->flags.bits.attackRoll != 0) {
                if ((rand() & 3) == 0) {
                    BattleQueueMessage(pActor, 4);
                }
                BattleQueueMessages4Then3(pActor);
                pWork->flags.bytes.effectReactCount = 0;
            }
            pWork->flags.bytes.effectReactCount++;
        }
    }
    if (BattleGetActorBreakProximity(pActor) == 0) {
        pWork->setFlag8000 = 0;
    }
    if (g_BattleActorDistance2D > pWork->actionDistance ||
        (g_BattleRubberBandEnabled != 0 && g_BattleAiTargetDistance >= BATTLE_AI_TARGET_DISTANCE_MIN)) {
        if (g_BattleRubberBandEnabled != 0) {
            BattleQueueMessage(pActor, 4);
        }
        BattleQueueActionMessages(pActor, pWork);
        BattleEnterWorkState0(pActor);
    }
    if (pWork->delay < 0 || pWork->maxDistance == 0) {
        pWork->targetAngle = rand() % 1536 + 0x500;
        roll = rand();
        if (pWork->flags.flags & 0x400) {
            delay = roll % 40 + 10;
        } else {
            delay = roll % 60 + 10;
        }
        /* the tick count has to be read before the delay is stored: cc1 keeps
           that order, and the store lands in the delay compute otherwise */
        ticks = pWork->ticks;
        pWork->delay = delay;
        pWork->maxDistance = 0xFF;
        if (ticks != 0) {
            pWork->ticks = ticks - 1;
        } else {
            if (BattleRollActorActionChance(pActor, 0) != 0) {
                BattleQueueMessage(pActor, 4);
                BattleQueueMessages4Then3(pActor);
            }
            pWork->ticks = rand() % 5 + 3;
        }
    }
    pWork->delay--;
}
void BattleLoadWorkActionChances(BattleActor* pActor) {
    BattleActionRow* pActionRow;
    BattleWork* pWork;

    pActionRow = pActor->pActionRow;
    pWork = pActor->pWork;
    pWork->actionChance0 = pActionRow->actionChances[0];
    pWork->actionChance1 = pActionRow->actionChances[1];
    pWork->actionChance2 = pActionRow->actionChances[2];
    pWork->actionChance3 = pActionRow->actionChances[3];
}

void BattleInitActorWork(BattleActor* pActor) {
    BattleWork* pWork;

    pWork = &g_BattleWorkSlots;
    if ((pActor->flags & BATTLE_ACTOR_FLAG_PLAYER2) != 0) {
        pWork = &g_BattleWorkSlotPlayer2;
    }
    pActor->pWork = pWork;
    pWork->unk6 = 0x10;
    pWork->pOwner = pActor;
    pWork->delay = 0;
    pWork->unk7 = 0xA;
    pWork->targetAngle = 0;
    pWork->maxDistance = 0;
    pWork->state = 0;
    pWork->ticks = 0;
    pActor->distance = 0;
    pWork->breakThreshold = BattleGetActorBreakThreshold(pActor, pWork);
    pWork->difficulty = g_BattleOptionBytes.difficultyLevel;
    BattleLoadWorkActionChances(pActor);
    switch (rand() % 3) {
    case 0:
        BattleEnterWorkState0(pActor);
        break;
    case 1:
        BattleEnterWorkState1(pActor);
        break;
    case 2:
        BattleEnterWorkState2(pActor, 0);
        break;
    case 3:
        BattleEnterWorkState3(pActor, 0);
        break;
    }
    BattleResetMessageQueue(pActor);
}

void BattleDispatchWorkState(BattleActor* pActor) {
    BattleWork* pWork;

    if ((pActor->flags & 0x40) != 0) {
        pWork = pActor->pWork;
        pWork->difficulty = g_BattleOptionBytes.difficultyLevel;
        switch (pWork->state) {
        case 0:
            BattleUpdateWorkState0(pActor, pWork);
            break;
        case 1:
            BattleUpdateWorkState1(pActor, pWork);
            break;
        case 2:
            BattleUpdateWorkState2(pActor, pWork);
            break;
        case 3:
            BattleUpdateWorkState3(pActor, pWork);
            break;
        }
        if (pWork->setFlag8000 != 0) {
            pActor->flags |= 0x8000;
        }
        if ((pWork->flags.flags & 0x2000) != 0) {
            pActor->flags |= 2;
        }
        BattleUpdateActorApproach(pActor, pWork->targetAngle, pWork->maxDistance);
    }
}
