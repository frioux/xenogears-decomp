"""The field script VM's instructions. Generated from src/field by
tools/scripts/gen_field_opcodes.py; do not edit."""

# (handler, spec), by opcode byte
OPCODES = (
    # 0x00 FieldScriptVMHandlerEndScript
    ('FieldScriptVMHandlerEndScript',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x01 FieldScriptVMHandlerJmp
    ('FieldScriptVMHandlerJmp',
     {'length': 3, 'flow': 'jump', 'target': 1, 'operands': {}, 'writes': []}),
    # 0x02 FieldScriptVMHandlerConditionalJmp
    ('FieldScriptVMHandlerConditionalJmp',
     {'length': 8, 'flow': 'branch', 'target': 6, 'operands': {1: ('cond_a', 5), 3: ('cond_b', 5), 5: ('cond', None)}, 'writes': []}),
    # 0x03 FieldScriptVMHandlerOpenTextBoxMode2
    ('FieldScriptVMHandlerOpenTextBoxMode2',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': []}),
    # 0x04 FieldScriptVMHandlerStopAndRetargetQueuedScripts
    ('FieldScriptVMHandlerStopAndRetargetQueuedScripts',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x05 FieldScriptVMHandlerCallScriptShort
    ('FieldScriptVMHandlerCallScriptShort',
     {'length': 3, 'flow': 'call', 'target': 1, 'operands': {}, 'writes': []}),
    # 0x06 FieldScriptVMHandlerCallScript
    ('FieldScriptVMHandlerCallScript',
     {'length': 5, 'flow': 'call', 'target': 1, 'operands': {}, 'writes': []}),
    # 0x07 FieldScriptVMHandlerStartActorScript
    ('FieldScriptVMHandlerStartActorScript',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('u8', None)}, 'writes': []}),
    # 0x08 FieldScriptVMHandlerStartActorScriptAndWaitForStart
    ('FieldScriptVMHandlerStartActorScriptAndWaitForStart',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('u8', None)}, 'writes': []}),
    # 0x09 FieldScriptVMHandlerStartActorScriptAndWaitForEnd
    ('FieldScriptVMHandlerStartActorScriptAndWaitForEnd',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('u8', None)}, 'writes': []}),
    # 0x0A FieldScriptHandleTriggerZone2D
    ('FieldScriptHandleTriggerZone2D',
     {'length': 4, 'flow': 'call', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x0B FieldScriptVMHandlerSetActorModelFromSpriteIndex
    ('FieldScriptVMHandlerSetActorModelFromSpriteIndex',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x0C FieldScriptVMHandlerPlayerControlLoop
    ('FieldScriptVMHandlerPlayerControlLoop',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x0D FieldScriptVMHandlerReturn
    ('FieldScriptVMHandlerReturn',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x0E FieldScriptVMAdvanceIpReturnAlt
    ('FieldScriptVMAdvanceIpReturnAlt',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x0F FieldScriptVMAdvanceIpReturn
    ('FieldScriptVMAdvanceIpReturn',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x10 FieldScriptVMHandlerMoveActorAtSpeedUnbounded
    ('FieldScriptVMHandlerMoveActorAtSpeedUnbounded',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {0: 9}), 'operands': {1: ('u8', None), 2: ('flag', (8, 128)), 4: ('flag', (8, 64)), 6: ('flag', (8, 32)), 8: ('u8', None)}, 'writes': []}),
    # 0x11 FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount
    ('FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount',
     {'length': 4, 'flow': 'next', 'variant': (1, 255, {0: 9}), 'operands': {1: ('u8', None), 2: ('flag', (8, 128)), 4: ('flag', (8, 64)), 6: ('flag', (8, 32)), 8: ('u8', None)}, 'writes': []}),
    # 0x12 FieldScriptVMHandlerChangeMapWithFade
    ('FieldScriptVMHandlerChangeMapWithFade',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0x13 FieldScriptVMHandlerNop
    ('FieldScriptVMHandlerNop',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x14 FieldScriptVMHandlerUnlockPlayerControl
    ('FieldScriptVMHandlerUnlockPlayerControl',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x15 FieldScriptVMHandlerLockPlayerControl
    ('FieldScriptVMHandlerLockPlayerControl',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x16 FieldScriptVMHandlerSetActorModelFromPartySlot
    ('FieldScriptVMHandlerSetActorModelFromPartySlot',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x17 FieldScriptVMHandlerSetActorZone2D
    ('FieldScriptVMHandlerSetActorZone2D',
     {'length': 18, 'flow': 'next', 'operands': {1: ('flag', (17, 128)), 3: ('flag', (17, 64)), 5: ('flag', (17, 32)), 7: ('flag', (17, 16)), 9: ('flag', (17, 8)), 11: ('flag', (17, 4)), 13: ('flag', (17, 2)), 15: ('flag', (17, 1)), 17: ('u8', None)}, 'writes': []}),
    # 0x18 FieldScriptVMHandlerSetActorCollisionSize
    ('FieldScriptVMHandlerSetActorCollisionSize',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('u8', None), 4: ('u8', None)}, 'writes': []}),
    # 0x19 FieldScriptVMHandlerMoveActorToIndirectPosition
    ('FieldScriptVMHandlerMoveActorToIndirectPosition',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (5, 128)), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0x1A FieldScriptVMHandlerSnapActorToWalkmesh
    ('FieldScriptVMHandlerSnapActorToWalkmesh',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x1B FieldScriptVMHandlerMoveActorToIndirectPositionWithWalkmesh
    ('FieldScriptVMHandlerMoveActorToIndirectPositionWithWalkmesh',
     {'length': 7, 'flow': 'next', 'operands': {1: ('flag', (6, 128)), 3: ('flag', (6, 64)), 5: ('u8', None), 6: ('u8', None)}, 'writes': []}),
    # 0x1C FieldScriptVMHandlerSetActorYFromArgument
    ('FieldScriptVMHandlerSetActorYFromArgument',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x1D FieldScriptVMHandlerMoveActorToPosition
    ('FieldScriptVMHandlerMoveActorToPosition',
     {'length': 7, 'flow': 'next', 'operands': {1: ('s16', None), 3: ('s16', None), 5: ('s16', None)}, 'writes': []}),
    # 0x1E FieldScriptVMHandlerClearActorYOverride
    ('FieldScriptVMHandlerClearActorYOverride',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x1F FieldScriptVMHandlerSetActorFlagsFromArgument
    ('FieldScriptVMHandlerSetActorFlagsFromArgument',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x20 FieldScriptVMHandlerSetScriptFlagsFromArgument
    ('FieldScriptVMHandlerSetScriptFlagsFromArgument',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x21 FieldScriptVMHandlerSetActorMoveSpeed
    ('FieldScriptVMHandlerSetActorMoveSpeed',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x22 FieldScriptVMHandlerShowActor
    ('FieldScriptVMHandlerShowActor',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x23 FieldScriptVMHandlerHideActor
    ('FieldScriptVMHandlerHideActor',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x24 FieldScriptVMHandlerShowActorById
    ('FieldScriptVMHandlerShowActorById',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x25 FieldScriptVMHandlerHideActorById
    ('FieldScriptVMHandlerHideActorById',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x26 FieldScriptVMHandlerSleep
    ('FieldScriptVMHandlerSleep',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x27 FieldScriptVMHandlerDisableActorAndResetMotion
    ('FieldScriptVMHandlerDisableActorAndResetMotion',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x28 FieldScriptVMHandlerEnableActorVM
    ('FieldScriptVMHandlerEnableActorVM',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x29 FieldScriptVMHandlerDisableAndHideActor
    ('FieldScriptVMHandlerDisableAndHideActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x2A FieldScriptVMHandlerDisableDialogActivation
    ('FieldScriptVMHandlerDisableDialogActivation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x2B FieldScriptVMHandlerEnableDialogActivation
    ('FieldScriptVMHandlerEnableDialogActivation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x2C FieldScriptVMHandlerPlayAnimation
    ('FieldScriptVMHandlerPlayAnimation',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x2D FieldScriptVMHandlerGetActorPosition
    ('FieldScriptVMHandlerGetActorPosition',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('raw', None), 4: ('raw', None), 6: ('raw', None)}, 'writes': [('operand', 2), ('operand', 4), ('operand', 6)]}),
    # 0x2E FieldScriptVMHandlerGetActorDirection
    ('FieldScriptVMHandlerGetActorDirection',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x2F FieldScriptVMWriteCurCharacterID
    ('FieldScriptVMWriteCurCharacterID',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x30 FieldScriptVMWritePartyLeaderCharacterID
    ('FieldScriptVMWritePartyLeaderCharacterID',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x31 FieldScriptCheckControllerInputMaskPressed
    ('FieldScriptCheckControllerInputMaskPressed',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x32 FieldScriptCheckControllerInputMaskLatched
    ('FieldScriptCheckControllerInputMaskLatched',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x33 FieldScriptClearLatchedButtons
    ('FieldScriptClearLatchedButtons',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x34 FieldScriptWriteInventoryItemQuantity
    ('FieldScriptWriteInventoryItemQuantity',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('raw', None)}, 'writes': [('operand', 3)]}),
    # 0x35 FieldScriptVMHandlerVariableAssign
    ('FieldScriptVMHandlerVariableAssign',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x36 FieldScriptVMHandlerVariableSetTrue
    ('FieldScriptVMHandlerVariableSetTrue',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x37 FieldScriptVMHandlerVariableSetFalse
    ('FieldScriptVMHandlerVariableSetFalse',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x38 FieldScriptVMHandlerVariableAdd
    ('FieldScriptVMHandlerVariableAdd',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x39 FieldScriptVMHandlerVariableSub
    ('FieldScriptVMHandlerVariableSub',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x3A FieldScriptVMHandlerVariableSetBit
    ('FieldScriptVMHandlerVariableSetBit',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x3B FieldScriptVMHandlerVariableUnsetBit
    ('FieldScriptVMHandlerVariableUnsetBit',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x3C FieldScriptVMHandlerIncVariable
    ('FieldScriptVMHandlerIncVariable',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x3D FieldScriptVMHandlerDecVariable
    ('FieldScriptVMHandlerDecVariable',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x3E FieldScriptVMHandlerVariableAND
    ('FieldScriptVMHandlerVariableAND',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x3F FieldScriptVMHandlerVariableOR
    ('FieldScriptVMHandlerVariableOR',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x40 FieldScriptVMHandlerVariableXOR
    ('FieldScriptVMHandlerVariableXOR',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x41 FieldScriptVMHandlerLShiftVariable
    ('FieldScriptVMHandlerLShiftVariable',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('arg', None)}, 'writes': [('operand', 1)]}),
    # 0x42 FieldScriptVMHandlerRShiftVariable
    ('FieldScriptVMHandlerRShiftVariable',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('arg', None)}, 'writes': [('operand', 1)]}),
    # 0x43 FieldScriptVMHandlerRandVariable
    ('FieldScriptVMHandlerRandVariable',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x44 FieldScriptVMHandlerWalkInDirection
    ('FieldScriptVMHandlerWalkInDirection',
     {'length': 5, 'flow': 'next', 'operands': {1: ('actor', None), 3: ('flag', (5, 64))}, 'writes': []}),
    # 0x45 FieldScriptVMHandlerMoveInDirection
    ('FieldScriptVMHandlerMoveInDirection',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('arg', None), 6: ('flag', (5, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x46 FieldScriptVMHandlerSetActorPositionOffsetFromRotation
    ('FieldScriptVMHandlerSetActorPositionOffsetFromRotation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x47 FieldScriptVMHandlerMapTransitionOffset
    ('FieldScriptVMHandlerMapTransitionOffset',
     {'length': 6, 'flow': 'next', 'operands': {2: ('arg', None), 4: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0x48 FieldScriptVMHandlerCopyScriptByte
    ('FieldScriptVMHandlerCopyScriptByte',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('arg', None)}, 'writes': [('operand', 3)]}),
    # 0x49 FieldScriptVMHandlerCopyScriptShort
    ('FieldScriptVMHandlerCopyScriptShort',
     {'length': 8, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('arg', None), 7: ('u8', None)}, 'writes': [('operand', 3)]}),
    # 0x4A FieldScriptVMHandlerWalkToPositionUnbounded
    ('FieldScriptVMHandlerWalkToPositionUnbounded',
     {'length': 6, 'flow': 'next', 'operands': {1: ('actor', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0x4B FieldScriptVMHandlerWalkToPosition
    ('FieldScriptVMHandlerWalkToPosition',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 3: ('flag', (5, 64)), 5: ('u8', None), 6: ('arg', None)}, 'writes': []}),
    # 0x4C FieldScriptVMHandlerContinueMovementUnbounded
    ('FieldScriptVMHandlerContinueMovementUnbounded',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('u8', None), 6: ('flag', (5, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x4D FieldScriptVMHandlerContinueMovement
    ('FieldScriptVMHandlerContinueMovement',
     {'length': 10, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('u8', None), 6: ('flag', (5, 32)), 7: ('u8', None), 8: ('arg', None)}, 'writes': []}),
    # 0x4E FieldScriptVMHandlerWalkByOffsetUnbounded
    ('FieldScriptVMHandlerWalkByOffsetUnbounded',
     {'length': 6, 'flow': 'next', 'operands': {1: ('actor', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0x4F FieldScriptVMHandlerWalkByOffset
    ('FieldScriptVMHandlerWalkByOffset',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 3: ('flag', (5, 64)), 5: ('u8', None), 6: ('arg', None)}, 'writes': []}),
    # 0x50 FieldScriptVMHandlerMoveByOffsetUnbounded
    ('FieldScriptVMHandlerMoveByOffsetUnbounded',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('u8', None), 6: ('flag', (5, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x51 FieldScriptVMHandlerMoveByOffset
    ('FieldScriptVMHandlerMoveByOffset',
     {'length': 10, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('u8', None), 6: ('flag', (5, 32)), 7: ('u8', None), 8: ('arg', None)}, 'writes': []}),
    # 0x52 FieldScriptVMHandlerWalkToActorUnbounded
    ('FieldScriptVMHandlerWalkToActorUnbounded',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x53 FieldScriptVMHandlerWalkToActor
    ('FieldScriptVMHandlerWalkToActor',
     {'length': 4, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('arg', None), 3: ('flag', (5, 64))}, 'writes': []}),
    # 0x54 FieldScriptVMHandlerMoveToActorUnbounded
    ('FieldScriptVMHandlerMoveToActorUnbounded',
     {'length': 5, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None)}, 'writes': []}),
    # 0x55 FieldScriptVMHandlerMoveToActor
    ('FieldScriptVMHandlerMoveToActor',
     {'length': 7, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (4, 128)), 3: ('flag', (5, 64)), 4: ('u8', None), 5: ('arg', None), 6: ('flag', (5, 32))}, 'writes': []}),
    # 0x56 FieldScriptVMHandlerChangeToWorldMap
    ('FieldScriptVMHandlerChangeToWorldMap',
     {'length': 10, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None)}, 'writes': []}),
    # 0x57 FieldScriptVMHandlerJumpActor
    ('FieldScriptVMHandlerJumpActor',
     {'length': 11, 'flow': 'next', 'variant': (1, 3, {3: 2}), 'operands': {1: ('u8', None), 2: ('flag', (10, 128)), 4: ('flag', (10, 64)), 6: ('flag', (10, 32)), 8: ('flag', (10, 16)), 10: ('u8', None)}, 'writes': []}),
    # 0x58 FieldScriptVMHandlerSetCurrentActorRotation
    ('FieldScriptVMHandlerSetCurrentActorRotation',
     {'length': 4, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('u8', None)}, 'writes': []}),
    # 0x59 FieldScriptVMHandlerWanderWithStops
    ('FieldScriptVMHandlerWanderWithStops',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x5A FieldScriptVMHandlerResetActorMovement
    ('FieldScriptVMHandlerResetActorMovement',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x5B FieldResetCurrentActorMovement
    ('FieldResetCurrentActorMovement',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x5C FieldScriptVMHandlerSetUpPartyGearActor
    ('FieldScriptVMHandlerSetUpPartyGearActor',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x5D FieldScriptPlayAnimationAndClearFlag16
    ('FieldScriptPlayAnimationAndClearFlag16',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x5E FieldScriptClearAnimationOverrideIfFlag16
    ('FieldScriptClearAnimationOverrideIfFlag16',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x5F FieldScriptSetCurActorRotationFromTable
    ('FieldScriptSetCurActorRotationFromTable',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x60 FieldScriptResetCameraTargetMovement
    ('FieldScriptResetCameraTargetMovement',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x61 FieldScriptSetCameraTargetMovementFrom
    ('FieldScriptSetCameraTargetMovementFrom',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x62 FieldScriptSetCameraTargetMovementDestToActor
    ('FieldScriptSetCameraTargetMovementDestToActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x63 FieldScriptSetCameraTargetMovementDest
    ('FieldScriptSetCameraTargetMovementDest',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x64 FieldScriptResetCameraPosMovement
    ('FieldScriptResetCameraPosMovement',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x65 FieldScriptSetCameraPosMovementFrom
    ('FieldScriptSetCameraPosMovementFrom',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x66 FieldScriptSetCameraPosMovementDestToActor
    ('FieldScriptSetCameraPosMovementDestToActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x67 FieldScriptSetActorDirection
    ('FieldScriptSetActorDirection',
     {'length': 4, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('arg', None)}, 'writes': []}),
    # 0x68 FieldScriptSetActorDirectionRelativeToCamera
    ('FieldScriptSetActorDirectionRelativeToCamera',
     {'length': 4, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('arg', None)}, 'writes': []}),
    # 0x69 FieldScriptVMHandlerSetCurActorRotation
    ('FieldScriptVMHandlerSetCurActorRotation',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x6A FieldScriptSetCurActorDirectionRelativeToCamera
    ('FieldScriptSetCurActorDirectionRelativeToCamera',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x6B FieldScriptRotateActorClockwise
    ('FieldScriptRotateActorClockwise',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x6C FieldScriptRotateActorCounterClockwise
    ('FieldScriptRotateActorCounterClockwise',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x6D FieldScriptCos
    ('FieldScriptCos',
     {'length': 8, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x6E FieldScriptSin
    ('FieldScriptSin',
     {'length': 8, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x6F FieldScriptSetCurActorRotationTowardActor
    ('FieldScriptSetCurActorRotationTowardActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0x70 FieldScriptSetCurActorRotationTowardPartySlot
    ('FieldScriptSetCurActorRotationTowardPartySlot',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x71 FieldScriptVMHandlerStartBattle
    ('FieldScriptVMHandlerStartBattle',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x72 FieldScriptLoadWdsBankMuted
    ('FieldScriptLoadWdsBankMuted',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x73 FieldScriptConfigureDefaultParticleBank
    ('FieldScriptConfigureDefaultParticleBank',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {1: 8}), 'operands': {1: ('u8', None), 2: ('arg', None), 4: ('arg', None), 6: ('arg', None)}, 'writes': []}),
    # 0x74 FieldScriptPlaySoundOnPair3
    ('FieldScriptPlaySoundOnPair3',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x75 FieldScriptLoadWdsBank
    ('FieldScriptLoadWdsBank',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x76 FieldScriptVMUnlockCameraRotation
    ('FieldScriptVMUnlockCameraRotation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x77 FieldScriptVMLockCameraRotation
    ('FieldScriptVMLockCameraRotation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x78 FieldScriptVMHandlerWaitForFileLoad
    ('FieldScriptVMHandlerWaitForFileLoad',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('raw', None)}, 'writes': []}),
    # 0x79 FieldScriptVMHandlerRestoreHp
    ('FieldScriptVMHandlerRestoreHp',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x7A FieldScriptVMHandlerRestoreMp
    ('FieldScriptVMHandlerRestoreMp',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x7B FieldScriptVMHandlerDecreasePartyHp
    ('FieldScriptVMHandlerDecreasePartyHp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x7C FieldScriptVMHandlerIncreasePartyMp
    ('FieldScriptVMHandlerIncreasePartyMp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x7D FieldScriptVMHandlerDecreasePartyMp
    ('FieldScriptVMHandlerDecreasePartyMp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x7E FieldScriptVMHandlerIncreasePartyMp2
    ('FieldScriptVMHandlerIncreasePartyMp2',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x7F FieldScriptVMHandlerSetControlAngle
    ('FieldScriptVMHandlerSetControlAngle',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x80 FieldScriptVMHandlerSetWalkmeshMaterialByte
    ('FieldScriptVMHandlerSetWalkmeshMaterialByte',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('arg', None)}, 'writes': []}),
    # 0x81 FieldScriptVMHandlerOrWalkmeshMaterialByte
    ('FieldScriptVMHandlerOrWalkmeshMaterialByte',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('arg', None)}, 'writes': []}),
    # 0x82 FieldScriptVMHandlerWriteWalkmeshMaterialByte
    ('FieldScriptVMHandlerWriteWalkmeshMaterialByte',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('raw', None)}, 'writes': [('operand', 3)]}),
    # 0x83 FieldScriptVMHandlerAndWalkmeshMaterialByte
    ('FieldScriptVMHandlerAndWalkmeshMaterialByte',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('arg', None)}, 'writes': []}),
    # 0x84 FieldScriptCheckScenarioFlagsLessThan
    ('FieldScriptCheckScenarioFlagsLessThan',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x85 FieldScriptCheckScenarioFlagsGreaterThan
    ('FieldScriptCheckScenarioFlagsGreaterThan',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x86 FieldScriptCheckScenarioFlagsEqual
    ('FieldScriptCheckScenarioFlagsEqual',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x87 FieldScriptSetScenarioFlags
    ('FieldScriptSetScenarioFlags',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': [('var', 0)]}),
    # 0x88 FieldScriptGetScenarioFlags
    ('FieldScriptGetScenarioFlags',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x89 FieldScriptCheckActorDistance
    ('FieldScriptCheckActorDistance',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('actor', None), 2: ('arg', None)}, 'writes': []}),
    # 0x8A FieldScriptCheckActorOnScreen
    ('FieldScriptCheckActorOnScreen',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {}, 'writes': []}),
    # 0x8B FieldScriptJumpUnlessInventoryHasItem
    ('FieldScriptJumpUnlessInventoryHasItem',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x8C FieldScriptAddInventoryItem
    ('FieldScriptAddInventoryItem',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x8D FieldScriptRemoveInventoryItem
    ('FieldScriptRemoveInventoryItem',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x8E FieldScriptCheckGoldAmount
    ('FieldScriptCheckGoldAmount',
     {'length': 7, 'flow': 'branch', 'target': 5, 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('u8', None), 4: ('u8', None)}, 'writes': []}),
    # 0x8F FieldScriptIncreaseGold
    ('FieldScriptIncreaseGold',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x90 FieldScriptDecreaseGold
    ('FieldScriptDecreaseGold',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x91 FieldScriptCheckPartyMember
    ('FieldScriptCheckPartyMember',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x92 FieldScriptVMHandlerResetScriptSlots
    ('FieldScriptVMHandlerResetScriptSlots',
     {'length': 1, 'flow': 'end', 'operands': {}, 'writes': []}),
    # 0x93 FieldScriptVMHandlerAllocateActorModelSlot
    ('FieldScriptVMHandlerAllocateActorModelSlot',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x94 FieldScriptVMHandlerSetTimer
    ('FieldScriptVMHandlerSetTimer',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': [('var', 10)]}),
    # 0x95 FieldScriptVMHandlerSetTimerFlags
    ('FieldScriptVMHandlerSetTimerFlags',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x96 FieldScriptVMHandlerStopTimer
    ('FieldScriptVMHandlerStopTimer',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x97 FieldScriptSetAutoRotateDirections
    ('FieldScriptSetAutoRotateDirections',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x98 FieldScriptVMHandlerChangeMap
    ('FieldScriptVMHandlerChangeMap',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0x99 FieldScriptEnterScriptedCamera
    ('FieldScriptEnterScriptedCamera',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x9A FieldScriptExitScriptedCamera
    ('FieldScriptExitScriptedCamera',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x9B FieldScriptSetCameraInterpolationStep
    ('FieldScriptSetCameraInterpolationStep',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x9C FieldScriptVMHandlerWaitForTextBoxClose
    ('FieldScriptVMHandlerWaitForTextBoxClose',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': [('var', 20)]}),
    # 0x9D FieldScriptSetSceneScaleInterpolation
    ('FieldScriptSetSceneScaleInterpolation',
     {'length': 4, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('u8', None)}, 'writes': []}),
    # 0x9E FieldScriptSaveCameraState
    ('FieldScriptSaveCameraState',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x9F FieldScriptRestoreCameraState
    ('FieldScriptRestoreCameraState',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xA0 FieldScriptSetSceneProjection
    ('FieldScriptSetSceneProjection',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xA1 FieldScriptSetBlockedDirections
    ('FieldScriptSetBlockedDirections',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xA2 FieldScriptVMWaitWhileSceneFlagSet
    ('FieldScriptVMWaitWhileSceneFlagSet',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xA3 FieldScriptSetCameraPosMovementDest
    ('FieldScriptSetCameraPosMovementDest',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0xA4 FieldScriptSetSceneDIPInterpolation
    ('FieldScriptSetSceneDIPInterpolation',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0xA5 FieldScriptWriteCameraDirection
    ('FieldScriptWriteCameraDirection',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0xA6 FieldScriptVMHandlerSkipInstructions
    ('FieldScriptVMHandlerSkipInstructions',
     {'length': 3, 'flow': 'switch', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xA7 FieldScriptVMHandlerUpdatePlayerControl
    ('FieldScriptVMHandlerUpdatePlayerControl',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xA8 FieldScriptVMHandlerMulVariableWithRand
    ('FieldScriptVMHandlerMulVariableWithRand',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('arg', None)}, 'writes': [('operand', 1)]}),
    # 0xA9 FieldScriptVMHandlerSetTextBoxChoiceLines
    ('FieldScriptVMHandlerSetTextBoxChoiceLines',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xAA FieldScriptSetCurActorRotationFromTableRelativeToCamera
    ('FieldScriptSetCurActorRotationFromTableRelativeToCamera',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xAB FieldScriptResetCameraMovements
    ('FieldScriptResetCameraMovements',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xAC FieldScriptStartCameraMovement
    ('FieldScriptStartCameraMovement',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None)}, 'writes': []}),
    # 0xAD FieldScriptWriteCameraTweenTarget
    ('FieldScriptWriteCameraTweenTarget',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xAE FieldScriptWriteCameraTweenPosition
    ('FieldScriptWriteCameraTweenPosition',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xAF FieldScriptWriteOrSetCameraAngleY
    ('FieldScriptWriteOrSetCameraAngleY',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xB0 FieldScriptWriteOrSetCameraDIP
    ('FieldScriptWriteOrSetCameraDIP',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xB1 FieldScriptWriteOrSetCameraDistance
    ('FieldScriptWriteOrSetCameraDistance',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xB2 FieldScriptVMWaitWhileSceneFlagSet2
    ('FieldScriptVMWaitWhileSceneFlagSet2',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xB3 FieldScriptFadeIn
    ('FieldScriptFadeIn',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xB4 FieldScriptFadeOut
    ('FieldScriptFadeOut',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xB5 FieldScriptSetSceneAngleInterpolation
    ('FieldScriptSetSceneAngleInterpolation',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xB6 FieldScriptSetSceneScreenZInterpolation
    ('FieldScriptSetSceneScreenZInterpolation',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xB7 FieldScriptVMDisableCameraFloorClamp
    ('FieldScriptVMDisableCameraFloorClamp',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xB8 FieldScriptVMEnableCameraFloorClamp
    ('FieldScriptVMEnableCameraFloorClamp',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xB9 FieldScriptJumpUnlessCharacterFlag
    ('FieldScriptJumpUnlessCharacterFlag',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xBA FieldScriptSetCharacterFlag
    ('FieldScriptSetCharacterFlag',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xBB FieldScriptClearCharacterFlag
    ('FieldScriptClearCharacterFlag',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xBC FieldScriptVMHandlerSetActorModelFromSpriteIndex0
    ('FieldScriptVMHandlerSetActorModelFromSpriteIndex0',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xBD FieldScriptVMHandlerAddCurrentActorRotX
    ('FieldScriptVMHandlerAddCurrentActorRotX',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xBE FieldScriptVMHandlerSubCurrentActorRotX
    ('FieldScriptVMHandlerSubCurrentActorRotX',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xBF FieldScriptVMHandlerAddCurrentActorRotY
    ('FieldScriptVMHandlerAddCurrentActorRotY',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC0 FieldScriptVMHandlerSubCurrentActorRotY
    ('FieldScriptVMHandlerSubCurrentActorRotY',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC1 FieldScriptVMHandlerAddCurrentActorRotZ
    ('FieldScriptVMHandlerAddCurrentActorRotZ',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC2 FieldScriptVMHandlerSubCurrentActorRotZ
    ('FieldScriptVMHandlerSubCurrentActorRotZ',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC3 FieldScriptVMHandlerStopVM
    ('FieldScriptVMHandlerStopVM',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xC4 FieldScriptVMHandlerStepActorRotationOn
    ('FieldScriptVMHandlerStepActorRotationOn',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xC5 FieldScriptVMHandlerStepActorRotationOff
    ('FieldScriptVMHandlerStepActorRotationOff',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xC6 FieldScriptVMHandlerExtendInstructionLimit
    ('FieldScriptVMHandlerExtendInstructionLimit',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xC7 FieldScriptVMStartSceneAngleRotation
    ('FieldScriptVMStartSceneAngleRotation',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC8 FieldScriptVMStartSceneAngleRotation2
    ('FieldScriptVMStartSceneAngleRotation2',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC9 FieldScriptCheckTriggerZone2D
    ('FieldScriptCheckTriggerZone2D',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xCA FieldScriptAtan2
    ('FieldScriptAtan2',
     {'length': 8, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xCB FieldScriptCheckTriggerZone
    ('FieldScriptCheckTriggerZone',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xCC FieldScriptHandleTriggerZone
    ('FieldScriptHandleTriggerZone',
     {'length': 4, 'flow': 'call', 'target': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xCD FieldScriptVMHandlerDisableTouchActivation
    ('FieldScriptVMHandlerDisableTouchActivation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xCE FieldScriptVMHandlerEnableTouchActivation
    ('FieldScriptVMHandlerEnableTouchActivation',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xCF FieldScriptVMHandlerSetTextBoxLayoutFromBytes
    ('FieldScriptVMHandlerSetTextBoxLayoutFromBytes',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None), 3: ('u8', None), 4: ('u8', None)}, 'writes': []}),
    # 0xD0 FieldScriptVMHandlerSetTextBoxLayoutFromArguments
    ('FieldScriptVMHandlerSetTextBoxLayoutFromArguments',
     {'length': 11, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None)}, 'writes': []}),
    # 0xD1 FieldScriptVMHandlerNoOp
    ('FieldScriptVMHandlerNoOp',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0xD2 FieldScriptVMHandlerOpenTextBoxMode0
    ('FieldScriptVMHandlerOpenTextBoxMode0',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': []}),
    # 0xD3 FieldScriptVMHandlerOpenTextBoxMode1
    ('FieldScriptVMHandlerOpenTextBoxMode1',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': []}),
    # 0xD4 FieldScriptVMHandlerOpenTextBoxForActor
    ('FieldScriptVMHandlerOpenTextBoxForActor',
     {'length': 5, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('raw', None), 4: ('u8', None)}, 'writes': []}),
    # 0xD5 FieldScriptVMHandlerSetControllerBtnMask
    ('FieldScriptVMHandlerSetControllerBtnMask',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0xD6 FieldScriptVMHandlerSetFrameDelayAndTextScale
    ('FieldScriptVMHandlerSetFrameDelayAndTextScale',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xD7 FieldScriptVMHandlerSetActorModelRotationX
    ('FieldScriptVMHandlerSetActorModelRotationX',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xD8 FieldScriptVMHandlerSetActorModelRotationY
    ('FieldScriptVMHandlerSetActorModelRotationY',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xD9 FieldScriptVMHandlerSetActorModelRotationZ
    ('FieldScriptVMHandlerSetActorModelRotationZ',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xDA FieldScriptVMHandlerCreateLineScroll
    ('FieldScriptVMHandlerCreateLineScroll',
     {'length': 17, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None), 7: ('raw', None), 9: ('raw', None), 11: ('raw', None), 13: ('raw', None), 15: ('raw', None)}, 'writes': []}),
    # 0xDB FieldScriptVMHandlerSetActorScriptWorkWord
    ('FieldScriptVMHandlerSetActorScriptWorkWord',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xDC FieldScriptVMHandlerSwapVariables
    ('FieldScriptVMHandlerSwapVariables',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None)}, 'writes': [('operand', 3), ('operand', 1)]}),
    # 0xDD FieldScriptVMHandlerSetActorSpriteClip
    ('FieldScriptVMHandlerSetActorSpriteClip',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (5, 128)), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0xDE FieldScriptVMHandlerVariableMul
    ('FieldScriptVMHandlerVariableMul',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xDF FieldScriptVMHandlerVariableDiv
    ('FieldScriptVMHandlerVariableDiv',
     {'length': 6, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xE0 FieldScriptVMHandlerSetActorSpriteClipByIndex
    ('FieldScriptVMHandlerSetActorSpriteClipByIndex',
     {'length': 7, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('flag', (6, 128)), 4: ('flag', (6, 64)), 6: ('u8', None)}, 'writes': []}),
    # 0xE1 FieldScriptVMHandlerDrawImage
    ('FieldScriptVMHandlerDrawImage',
     {'length': 14, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None)}, 'writes': []}),
    # 0xE2 FieldScriptCheckControllerInputExactPressed
    ('FieldScriptCheckControllerInputExactPressed',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0xE3 FieldScriptCheckControllerInputExactLatched
    ('FieldScriptCheckControllerInputExactLatched',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0xE4 FieldScriptVMHandlerEmpty
    ('FieldScriptVMHandlerEmpty',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0xE5 FieldScriptVMHandlerSetFog
    ('FieldScriptVMHandlerSetFog',
     {'length': 17, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None), 13: ('arg', None), 15: ('arg', None)}, 'writes': []}),
    # 0xE6 FieldScriptVMHandlerSetScrollLimits
    ('FieldScriptVMHandlerSetScrollLimits',
     {'length': 9, 'flow': 'next', 'operands': {1: ('s16', None), 3: ('s16', None), 5: ('s16', None), 7: ('s16', None)}, 'writes': []}),
    # 0xE7 FieldScriptVMHandlerSetClearColor
    ('FieldScriptVMHandlerSetClearColor',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xE8 FieldScriptVMHandlerStepActorMoveOn
    ('FieldScriptVMHandlerStepActorMoveOn',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xE9 FieldScriptVMHandlerStepActorMoveOff
    ('FieldScriptVMHandlerStepActorMoveOff',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xEA FieldScriptVMHandlerMapTransition
    ('FieldScriptVMHandlerMapTransition',
     {'length': 6, 'flow': 'next', 'operands': {2: ('arg', None), 4: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0xEB FieldScriptWriteRotatedCirclePointFromArgs
    ('FieldScriptWriteRotatedCirclePointFromArgs',
     {'length': 20, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None), 14: ('raw', None), 16: ('raw', None), 18: ('raw', None)}, 'writes': [('operand', 14), ('operand', 16), ('operand', 18)]}),
    # 0xEC FieldScriptWriteRotatedCirclePointFromMovement
    ('FieldScriptWriteRotatedCirclePointFromMovement',
     {'length': 15, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('flag', (8, 128)), 4: ('flag', (8, 64)), 6: ('flag', (8, 32)), 8: ('u8', None), 9: ('raw', None), 11: ('raw', None), 13: ('raw', None)}, 'writes': [('operand', 9), ('operand', 11), ('operand', 13)]}),
    # 0xED FieldScriptWriteCameraMovementParameter
    ('FieldScriptWriteCameraMovementParameter',
     {'length': 8, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('raw', None), 4: ('raw', None), 6: ('raw', None)}, 'writes': [('operand', 2), ('operand', 4), ('operand', 6)]}),
    # 0xEE FieldScriptCopyCameraMovementParameter
    ('FieldScriptCopyCameraMovementParameter',
     {'length': 3, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('u8', None)}, 'writes': []}),
    # 0xEF FieldScriptWaitForCameraMovement
    ('FieldScriptWaitForCameraMovement',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xF0 FieldScriptWriteCameraDistanceDipAndAngle
    ('FieldScriptWriteCameraDistanceDipAndAngle',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xF1 FieldScriptSetFadeParameters
    ('FieldScriptSetFadeParameters',
     {'length': 11, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None)}, 'writes': []}),
    # 0xF2 FieldScriptStartCameraShake
    ('FieldScriptStartCameraShake',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0xF3 FieldScriptWriteCameraMovementDestAnglesAndDistance
    ('FieldScriptWriteCameraMovementDestAnglesAndDistance',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xF4 FieldScriptVMHandlerCloseTextBoxOrClearDialogParams
    ('FieldScriptVMHandlerCloseTextBoxOrClearDialogParams',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xF5 FieldScriptVMHandlerOpenTextBoxMode3
    ('FieldScriptVMHandlerOpenTextBoxMode3',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': []}),
    # 0xF6 FieldScriptSetActorMovementFlag
    ('FieldScriptSetActorMovementFlag',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xF7 FieldScriptSetRandomEncounterParams
    ('FieldScriptSetRandomEncounterParams',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xF8 FieldScriptModifyActorFlags
    ('FieldScriptModifyActorFlags',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('raw', None)}, 'writes': []}),
    # 0xF9 FieldScriptSetParentActor
    ('FieldScriptSetParentActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0xFA FieldScriptVMHandlerRotateActor
    ('FieldScriptVMHandlerRotateActor',
     {'length': 5, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('actor', None), 3: ('arg', None)}, 'writes': []}),
    # 0xFB FieldScriptJumpUnlessVariableBitSet
    ('FieldScriptJumpUnlessVariableBitSet',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0xFC FieldScriptVMHandlerOpenTextBoxWithActorFace
    ('FieldScriptVMHandlerOpenTextBoxWithActorFace',
     {'length': 5, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('raw', None), 4: ('u8', None)}, 'writes': []}),
    # 0xFD FieldScriptVMHandlerNop
    ('FieldScriptVMHandlerNop',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xFE FieldScriptVM2Run
    ('FieldScriptVM2Run',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xFF FieldScriptVMHandlerNop
    ('FieldScriptVMHandlerNop',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
)

# (handler, spec), by the byte after 0xFE; lengths and offsets count from it
OPCODES_FE = (
    # 0x00 FieldScriptNoOpHandler
    ('FieldScriptNoOpHandler',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x01 FieldScriptVMHandlerWander
    ('FieldScriptVMHandlerWander',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x02 FieldScriptCheckActorOnScreenWithMargin
    ('FieldScriptCheckActorOnScreenWithMargin',
     {'length': 4, 'flow': 'branch', 'target': 2, 'operands': {}, 'writes': []}),
    # 0x03 FieldScriptSetActorScaleUniform
    ('FieldScriptSetActorScaleUniform',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x04 FieldScriptSetSpriteMotionScale
    ('FieldScriptSetSpriteMotionScale',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x05 FieldScriptCheckActorWalkmeshId
    ('FieldScriptCheckActorWalkmeshId',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('actor', None), 2: ('arg', None)}, 'writes': []}),
    # 0x06 FieldScriptCheckActorWalkmeshMaterial
    ('FieldScriptCheckActorWalkmeshMaterial',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('actor', None), 2: ('arg', None)}, 'writes': []}),
    # 0x07 FieldScriptSetActorUpdateWhenOffscreen
    ('FieldScriptSetActorUpdateWhenOffscreen',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x08 FieldScriptSetActorScale
    ('FieldScriptSetActorScale',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0x09 FieldScriptSetActorHidden
    ('FieldScriptSetActorHidden',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x0A FieldScriptSetVariableBit
    ('FieldScriptSetVariableBit',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('bitvar', 1)]}),
    # 0x0B FieldScriptClearVariableBit
    ('FieldScriptClearVariableBit',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('bitvar', 1)]}),
    # 0x0C FieldScriptSetRotationVectorPair
    ('FieldScriptSetRotationVectorPair',
     {'length': 13, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None), 7: ('raw', None), 9: ('raw', None), 11: ('raw', None)}, 'writes': []}),
    # 0x0D FieldScriptSetActorFaceId
    ('FieldScriptSetActorFaceId',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x0E FieldScriptFadeAudioVolume
    ('FieldScriptFadeAudioVolume',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x0F FieldScriptFadeAudioNote
    ('FieldScriptFadeAudioNote',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (5, 128)), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0x10 FieldScriptFadeAudioTempoScale
    ('FieldScriptFadeAudioTempoScale',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x11 FieldScriptFadeAudioPan
    ('FieldScriptFadeAudioPan',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (5, 128)), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': []}),
    # 0x12 FieldScriptSetAudioMuteFlags
    ('FieldScriptSetAudioMuteFlags',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x13 FieldScriptSetActorSoundParams0
    ('FieldScriptSetActorSoundParams0',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x14 FieldScriptSetActorSoundParams80
    ('FieldScriptSetActorSoundParams80',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x15 FieldScriptVMHandlerSetActorModelFromSpriteIndexWithClut
    ('FieldScriptVMHandlerSetActorModelFromSpriteIndexWithClut',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x16 FieldScriptFreeScriptArgs
    ('FieldScriptFreeScriptArgs',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x17 FieldScriptSetActorRotationTowardActor
    ('FieldScriptSetActorRotationTowardActor',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('actor', None)}, 'writes': []}),
    # 0x18 FieldScriptAddPartyMemberShort
    ('FieldScriptAddPartyMemberShort',
     {'length': 2, 'flow': 'skip', 'skip': 2, 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x19 FieldScriptRemovePartyMemberSlot
    ('FieldScriptRemovePartyMemberSlot',
     {'length': 2, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x1A FieldScriptFinishPartyModelLoad
    ('FieldScriptFinishPartyModelLoad',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x1B FieldScriptScrollModelTextureUVs
    ('FieldScriptScrollModelTextureUVs',
     {'length': 5, 'flow': 'next', 'operands': {1: ('s16', None), 3: ('s16', None)}, 'writes': []}),
    # 0x1C FieldScriptVMHandlerTeleportActor
    ('FieldScriptVMHandlerTeleportActor',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x1D FieldScriptVMHandlerSetScreenShakeSteps
    ('FieldScriptVMHandlerSetScreenShakeSteps',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x1E FieldScriptVMHandlerReloadSceneMapData
    ('FieldScriptVMHandlerReloadSceneMapData',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x1F FieldScriptVMHandlerPartyMemberBoardGear
    ('FieldScriptVMHandlerPartyMemberBoardGear',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x20 FieldScriptVMHandlerPartyMemberLeaveGear
    ('FieldScriptVMHandlerPartyMemberLeaveGear',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x21 FieldScriptVMHandlerSetActorModelFromPartyMember
    ('FieldScriptVMHandlerSetActorModelFromPartyMember',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x22 FieldScriptWriteSceneScreenZ
    ('FieldScriptWriteSceneScreenZ',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x23 FieldScriptVMMovePartyToTargets
    ('FieldScriptVMMovePartyToTargets',
     {'length': 20, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None), 14: ('arg', None), 16: ('arg', None), 18: ('arg', None)}, 'writes': []}),
    # 0x24 FieldScriptVMMovePartyToLeader
    ('FieldScriptVMMovePartyToLeader',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x25 FieldScriptSetCameraAtFollowTargetY
    ('FieldScriptSetCameraAtFollowTargetY',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x26 FieldScriptInitializeDistortion
    ('FieldScriptInitializeDistortion',
     {'length': 15, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None), 13: ('arg', None)}, 'writes': []}),
    # 0x27 FieldScriptHandleDistortion
    ('FieldScriptHandleDistortion',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {0: 4}), 'operands': {1: ('u8', None), 2: ('arg', None)}, 'writes': []}),
    # 0x28 FieldScriptWriteCurrentActorScriptFlags1
    ('FieldScriptWriteCurrentActorScriptFlags1',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x29 FieldScriptWriteCurrentActorScriptFlags2
    ('FieldScriptWriteCurrentActorScriptFlags2',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x2A FieldScriptWriteCurrentActorFlags1
    ('FieldScriptWriteCurrentActorFlags1',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x2B FieldScriptWriteCurrentActorFlags2
    ('FieldScriptWriteCurrentActorFlags2',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x2C FieldScriptWriteActorScriptFlags1
    ('FieldScriptWriteActorScriptFlags1',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': [('operand', 1)]}),
    # 0x2D FieldScriptWriteActorScriptFlags2
    ('FieldScriptWriteActorScriptFlags2',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': [('operand', 1)]}),
    # 0x2E FieldScriptWriteActorFlags3
    ('FieldScriptWriteActorFlags3',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': [('operand', 1)]}),
    # 0x2F FieldScriptWriteActorFlags4
    ('FieldScriptWriteActorFlags4',
     {'length': 3, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': [('operand', 1)]}),
    # 0x30 FieldScriptJumpIfCurrentActorScriptFlags1
    ('FieldScriptJumpIfCurrentActorScriptFlags1',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x31 FieldScriptJumpIfCurrentActorScriptFlags2
    ('FieldScriptJumpIfCurrentActorScriptFlags2',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x32 FieldScriptJumpIfCurrentActorFlags1
    ('FieldScriptJumpIfCurrentActorFlags1',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x33 FieldScriptJumpIfCurrentActorFlags2
    ('FieldScriptJumpIfCurrentActorFlags2',
     {'length': 5, 'flow': 'branch', 'target': 3, 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x34 FieldScriptJumpIfActorScriptFlags1
    ('FieldScriptJumpIfActorScriptFlags1',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('raw', None), 3: ('actor', None)}, 'writes': []}),
    # 0x35 FieldScriptJumpIfActorScriptFlags2
    ('FieldScriptJumpIfActorScriptFlags2',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('raw', None), 3: ('actor', None)}, 'writes': []}),
    # 0x36 FieldScriptJumpIfActorFlags1
    ('FieldScriptJumpIfActorFlags1',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('raw', None), 3: ('actor', None)}, 'writes': []}),
    # 0x37 FieldScriptJumpIfActorFlags2
    ('FieldScriptJumpIfActorFlags2',
     {'length': 6, 'flow': 'branch', 'target': 4, 'operands': {1: ('raw', None), 3: ('actor', None)}, 'writes': []}),
    # 0x38 FieldScriptWriteActorDistance
    ('FieldScriptWriteActorDistance',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('actor', None), 4: ('actor', None)}, 'writes': [('operand', 1)]}),
    # 0x39 FieldScriptSetPolarVectorScale
    ('FieldScriptSetPolarVectorScale',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x3A FieldScriptSetPartyFrMaskBit
    ('FieldScriptSetPartyFrMaskBit',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x3B FieldScriptClearPartyFrMaskBit
    ('FieldScriptClearPartyFrMaskBit',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x3C FieldScriptSetGearModelAnimation
    ('FieldScriptSetGearModelAnimation',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x3D FieldScriptSetLightDirection
    ('FieldScriptSetLightDirection',
     {'length': 10, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None)}, 'writes': []}),
    # 0x3E FieldScriptSetLightColor
    ('FieldScriptSetLightColor',
     {'length': 10, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None)}, 'writes': []}),
    # 0x3F FieldScriptSetBackgroundColor
    ('FieldScriptSetBackgroundColor',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0x40 FieldScriptVMHandlerWriteLineScrollByte
    ('FieldScriptVMHandlerWriteLineScrollByte',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('raw', None)}, 'writes': []}),
    # 0x41 FieldScriptPartyMemberRideGear
    ('FieldScriptPartyMemberRideGear',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x42 FieldScriptPartyMemberDisembarkGear
    ('FieldScriptPartyMemberDisembarkGear',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x43 FieldScriptVMForcePlayerWalk
    ('FieldScriptVMForcePlayerWalk',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x44 FieldScriptVMResetPartyMovement
    ('FieldScriptVMResetPartyMovement',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x45 FieldScriptSetDefaultAnimationId
    ('FieldScriptSetDefaultAnimationId',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x46 FieldScriptSetActorModelDrivenMotion
    ('FieldScriptSetActorModelDrivenMotion',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x47 FieldScriptSetGearUpdateAngle
    ('FieldScriptSetGearUpdateAngle',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x48 FieldScriptSetCameraRotation
    ('FieldScriptSetCameraRotation',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x49 FieldScriptClearParentActor
    ('FieldScriptClearParentActor',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x4A FieldScriptLoadSpecialAnimArchive
    ('FieldScriptLoadSpecialAnimArchive',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x4B FieldScriptLoadSpecialAnimFile
    ('FieldScriptLoadSpecialAnimFile',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x4C FieldScriptSetInvertedAnimationIdAndClearFlag
    ('FieldScriptSetInvertedAnimationIdAndClearFlag',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x4D FieldScriptSetInvertedAnimationId
    ('FieldScriptSetInvertedAnimationId',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x4E FieldScriptFreeSpecialAnimFile
    ('FieldScriptFreeSpecialAnimFile',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x4F FieldScriptVMEnableMenu
    ('FieldScriptVMEnableMenu',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x50 FieldScriptVMDisableMenu
    ('FieldScriptVMDisableMenu',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x51 FieldScriptEnableCompass
    ('FieldScriptEnableCompass',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x52 FieldScriptDisableCompass
    ('FieldScriptDisableCompass',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x53 FieldScriptVMUnlockPlayerUi
    ('FieldScriptVMUnlockPlayerUi',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x54 FieldScriptVMLockPlayerUi
    ('FieldScriptVMLockPlayerUi',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x55 FieldScriptVMHandlerRequestMainMenu
    ('FieldScriptVMHandlerRequestMainMenu',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x56 FieldScriptVMHandlerRequestMemberChange
    ('FieldScriptVMHandlerRequestMemberChange',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x57 FieldScriptVMHandlerRequestLoadGameMenu
    ('FieldScriptVMHandlerRequestLoadGameMenu',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x58 FieldScriptVMHandlerRequestNameEntry
    ('FieldScriptVMHandlerRequestNameEntry',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x59 FieldScriptVMHandlerOpenShop
    ('FieldScriptVMHandlerOpenShop',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x5A FieldScriptVMHandlerRequestGearShop
    ('FieldScriptVMHandlerRequestGearShop',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x5B FieldScriptSetActorUpdateAngle
    ('FieldScriptSetActorUpdateAngle',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x5C FieldScriptVMHandlerUpdateActorModelSlot
    ('FieldScriptVMHandlerUpdateActorModelSlot',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {2: 4}), 'operands': {1: ('u8', None), 2: ('arg', None)}, 'writes': []}),
    # 0x5D FieldScriptPlaySoundOnPair3WithLevels
    ('FieldScriptPlaySoundOnPair3WithLevels',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0x5E FieldScriptSetSpriteBlendMode
    ('FieldScriptSetSpriteBlendMode',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x5F FieldScriptSetCurrentActorColors
    ('FieldScriptSetCurrentActorColors',
     {'length': 8, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None), 4: ('arg', None), 6: ('arg', None)}, 'writes': []}),
    # 0x60 FieldScriptStartStream
    ('FieldScriptStartStream',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0x61 FieldScriptWaitForStreamReady
    ('FieldScriptWaitForStreamReady',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x62 FieldScriptSetSoundElementVolume
    ('FieldScriptSetSoundElementVolume',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x63 FieldScriptSetSoundElementPan
    ('FieldScriptSetSoundElementPan',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x64 FieldScriptWaitSoundElementStopped
    ('FieldScriptWaitSoundElementStopped',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x65 FieldScriptPlaySoundOnPair
    ('FieldScriptPlaySoundOnPair',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x66 FieldScriptPlaySoundOnPairWithLevels
    ('FieldScriptPlaySoundOnPairWithLevels',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0x67 FieldScriptStartStepStream
    ('FieldScriptStartStepStream',
     {'length': 19, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None), 13: ('arg', None), 15: ('arg', None), 17: ('arg', None)}, 'writes': []}),
    # 0x68 FieldScriptVMHandlerWalkPlayerToPosition
    ('FieldScriptVMHandlerWalkPlayerToPosition',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (5, 128)), 3: ('flag', (5, 64)), 5: ('u8', None)}, 'writes': [('var', 2)]}),
    # 0x69 FieldScriptWriteCharacterWeight
    ('FieldScriptWriteCharacterWeight',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('arg', None)}, 'writes': [('operand', 1)]}),
    # 0x6A FieldScriptSetOtIndex
    ('FieldScriptSetOtIndex',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x6B FieldScriptSetCharacterWeight
    ('FieldScriptSetCharacterWeight',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x6C FieldScriptClearControllerFlag
    ('FieldScriptClearControllerFlag',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x6D FieldScriptInitializeCameraFromScene
    ('FieldScriptInitializeCameraFromScene',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x6E FieldScriptSetSceneAngleY
    ('FieldScriptSetSceneAngleY',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0x6F FieldScriptSetRotationVector
    ('FieldScriptSetRotationVector',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x70 FieldScriptSetScreenShakeMode
    ('FieldScriptSetScreenShakeMode',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x71 FieldScriptVMHandlerWriteActorRotation
    ('FieldScriptVMHandlerWriteActorRotation',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x72 FieldScriptVMHandlerWriteInterpolatedAngle
    ('FieldScriptVMHandlerWriteInterpolatedAngle',
     {'length': 10, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x73 FieldScriptVMHandlerWriteDistance2D
    ('FieldScriptVMHandlerWriteDistance2D',
     {'length': 12, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (11, 64)), 5: ('flag', (11, 32)), 7: ('flag', (11, 16)), 9: ('flag', (11, 8)), 11: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x74 FieldScriptVMHandlerDebugPrintVariable
    ('FieldScriptVMHandlerDebugPrintVariable',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': []}),
    # 0x75 FieldScriptVMHandlerWriteActorRotationByIndex
    ('FieldScriptVMHandlerWriteActorRotationByIndex',
     {'length': 4, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('raw', None)}, 'writes': [('operand', 2)]}),
    # 0x76 FieldScriptVMHandlerWriteDistance3D
    ('FieldScriptVMHandlerWriteDistance3D',
     {'length': 16, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('flag', (15, 64)), 5: ('flag', (15, 32)), 7: ('flag', (15, 32)), 9: ('flag', (15, 16)), 11: ('flag', (15, 8)), 13: ('flag', (15, 8)), 15: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0x77 FieldScriptScreenImageHandler
    ('FieldScriptScreenImageHandler',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {1: 11}), 'operands': {1: ('u8', None), 4: ('flag', (10, 64)), 5: ('flag', (13, 128)), 6: ('flag', (10, 32)), 8: ('flag', (10, 16)), 10: ('u8', None)}, 'writes': []}),
    # 0x78 FieldScriptNoOpHandler3
    ('FieldScriptNoOpHandler3',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x79 FieldScriptNoOpHandler2
    ('FieldScriptNoOpHandler2',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7A FieldScriptNoOpHandler1
    ('FieldScriptNoOpHandler1',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7B FieldScriptNoOpHandler8
    ('FieldScriptNoOpHandler8',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7C FieldScriptNoOpHandler5
    ('FieldScriptNoOpHandler5',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7D FieldScriptNoOpHandler6
    ('FieldScriptNoOpHandler6',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7E FieldScriptNoOpHandler7
    ('FieldScriptNoOpHandler7',
     {'length': 1, 'flow': 'stall', 'operands': {}, 'writes': []}),
    # 0x7F FieldScriptWaitForTransitionBusyFlag
    ('FieldScriptWaitForTransitionBusyFlag',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x80 FieldScriptSetPanoramaImage
    ('FieldScriptSetPanoramaImage',
     {'length': 15, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None), 7: ('raw', None), 9: ('raw', None), 11: ('raw', None), 13: ('raw', None)}, 'writes': []}),
    # 0x81 FieldScriptSetPanoramaHorizon
    ('FieldScriptSetPanoramaHorizon',
     {'length': 8, 'flow': 'next', 'operands': {1: ('flag', (7, 128)), 3: ('flag', (7, 64)), 5: ('flag', (7, 32)), 7: ('u8', None)}, 'writes': []}),
    # 0x82 FieldScriptSetPanoramaColors
    ('FieldScriptSetPanoramaColors',
     {'length': 25, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None), 13: ('arg', None), 15: ('arg', None), 17: ('arg', None), 19: ('arg', None), 21: ('arg', None), 23: ('arg', None)}, 'writes': []}),
    # 0x83 FieldScriptVMHandlerChangeGameState
    ('FieldScriptVMHandlerChangeGameState',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x84 FieldScriptVMHandlerStartBattleWithResumeMap
    ('FieldScriptVMHandlerStartBattleWithResumeMap',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0x85 FieldScriptWriteStreamFramePosition
    ('FieldScriptWriteStreamFramePosition',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x86 FieldScriptSetSuppressPanorama
    ('FieldScriptSetSuppressPanorama',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x87 FieldScriptVMHandlerWaitForFieldRequest
    ('FieldScriptVMHandlerWaitForFieldRequest',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x88 FieldScriptSetDistanceLightColor
    ('FieldScriptSetDistanceLightColor',
     {'length': 18, 'flow': 'next', 'operands': {1: ('flag', (17, 128)), 3: ('flag', (17, 64)), 5: ('flag', (17, 32)), 7: ('flag', (17, 16)), 9: ('flag', (17, 8)), 11: ('flag', (17, 4)), 13: ('flag', (17, 2)), 15: ('flag', (17, 1)), 17: ('u8', None)}, 'writes': []}),
    # 0x89 FieldScriptSetDistanceLightPosition
    ('FieldScriptSetDistanceLightPosition',
     {'length': 11, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None), 10: ('actor', None)}, 'writes': []}),
    # 0x8A FieldScriptSetSoundProximitySource
    ('FieldScriptSetSoundProximitySource',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x8B FieldScriptWritePartySlotOfActor
    ('FieldScriptWritePartySlotOfActor',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0x8C FieldScriptSetSoundElementVolumeFade
    ('FieldScriptSetSoundElementVolumeFade',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0x8D FieldScriptSetSoundElementMask
    ('FieldScriptSetSoundElementMask',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x8E FieldScriptSetScreenScroll
    ('FieldScriptSetScreenScroll',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0x8F FieldScriptInitializeParticleSystemByActorIndex
    ('FieldScriptInitializeParticleSystemByActorIndex',
     {'length': 8, 'flow': 'next', 'operands': {1: ('actor', None), 2: ('arg', None), 4: ('arg', None), 6: ('arg', None)}, 'writes': []}),
    # 0x90 FieldScriptInitializeParticleBank
    ('FieldScriptInitializeParticleBank',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0x91 FieldScriptSetParticleBankPosition
    ('FieldScriptSetParticleBankPosition',
     {'length': 14, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None)}, 'writes': []}),
    # 0x92 FieldScriptSetParticleBankPhysics
    ('FieldScriptSetParticleBankPhysics',
     {'length': 14, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None)}, 'writes': []}),
    # 0x93 FieldScriptSetParticleBankParameters
    ('FieldScriptSetParticleBankParameters',
     {'length': 11, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None)}, 'writes': []}),
    # 0x94 FieldScriptSetParticleBankScale
    ('FieldScriptSetParticleBankScale',
     {'length': 10, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64)), 5: ('flag', (9, 32)), 7: ('flag', (9, 16)), 9: ('u8', None)}, 'writes': []}),
    # 0x95 FieldScriptSetParticleBankColor
    ('FieldScriptSetParticleBankColor',
     {'length': 14, 'flow': 'next', 'operands': {1: ('flag', (13, 128)), 3: ('flag', (13, 64)), 5: ('flag', (13, 32)), 7: ('flag', (13, 16)), 9: ('flag', (13, 8)), 11: ('flag', (13, 4)), 13: ('u8', None)}, 'writes': []}),
    # 0x96 FieldScriptParticlesInitialize
    ('FieldScriptParticlesInitialize',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0x97 FieldScriptStopParticleActor
    ('FieldScriptStopParticleActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x98 FieldScriptSetSoundMaxDistance
    ('FieldScriptSetSoundMaxDistance',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x99 FieldScriptSetMainMenuMode
    ('FieldScriptSetMainMenuMode',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0x9A FieldScriptSetActorColors
    ('FieldScriptSetActorColors',
     {'length': 9, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('actor', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0x9B FieldScriptStartFade1
    ('FieldScriptStartFade1',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x9C FieldScriptStartFade2
    ('FieldScriptStartFade2',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x9D FieldScriptStartFade3
    ('FieldScriptStartFade3',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0x9E FieldScriptSetClipDimensions
    ('FieldScriptSetClipDimensions',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0x9F FieldScriptSetCharacterLocked
    ('FieldScriptSetCharacterLocked',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None)}, 'writes': []}),
    # 0xA0 FieldScriptStartStreamWithSeds
    ('FieldScriptStartStreamWithSeds',
     {'length': 12, 'flow': 'next', 'operands': {1: ('flag', (11, 128)), 3: ('flag', (11, 64)), 5: ('flag', (11, 32)), 7: ('flag', (11, 16)), 9: ('flag', (11, 8)), 11: ('u8', None)}, 'writes': []}),
    # 0xA1 FieldScriptSetCharacterGear
    ('FieldScriptSetCharacterGear',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xA2 FieldScriptWaitForWdsBankLoad
    ('FieldScriptWaitForWdsBankLoad',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xA3 FieldScriptStoreOrRestoreScreenImage
    ('FieldScriptStoreOrRestoreScreenImage',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xA4 FieldScriptRestoreAllGearHpAndFuel
    ('FieldScriptRestoreAllGearHpAndFuel',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xA5 FieldScriptSetParticleBankMotion
    ('FieldScriptSetParticleBankMotion',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xA6 FieldScriptSetActorTexPosition
    ('FieldScriptSetActorTexPosition',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xA7 FieldScriptSetActorTexPositionPair
    ('FieldScriptSetActorTexPositionPair',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0xA8 FieldScriptWriteCurCameraTarget
    ('FieldScriptWriteCurCameraTarget',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xA9 FieldScriptWriteCurCameraPosition
    ('FieldScriptWriteCurCameraPosition',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5)]}),
    # 0xAA FieldScriptSetPlayerActorIndexMirror
    ('FieldScriptSetPlayerActorIndexMirror',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0xAB FieldScriptVMHandlerIncreasePartyGearHp
    ('FieldScriptVMHandlerIncreasePartyGearHp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0xAC FieldScriptVMHandlerDecreasePartyGearHp
    ('FieldScriptVMHandlerDecreasePartyGearHp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0xAD FieldScriptVMHandlerWritePartyMemberHp
    ('FieldScriptVMHandlerWritePartyMemberHp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xAE FieldScriptSetJumpButtonAction
    ('FieldScriptSetJumpButtonAction',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None)}, 'writes': []}),
    # 0xAF FieldScriptTransformPointByGearModelMatrix
    ('FieldScriptTransformPointByGearModelMatrix',
     {'length': 18, 'flow': 'next', 'operands': {1: ('flag', (11, 128)), 3: ('flag', (11, 64)), 5: ('flag', (11, 32)), 7: ('flag', (11, 16)), 9: ('flag', (11, 8)), 11: ('u8', None), 12: ('raw', None), 14: ('raw', None), 16: ('raw', None)}, 'writes': [('operand', 12), ('operand', 14), ('operand', 16)]}),
    # 0xB0 FieldScriptLoadWdsSoundFile
    ('FieldScriptLoadWdsSoundFile',
     {'length': 6, 'flow': 'next', 'variant': (1, 255, {1: 2}), 'operands': {1: ('u8', None), 2: ('arg', None), 4: ('arg', None)}, 'writes': []}),
    # 0xB1 FieldScriptInitSpriteSheet
    ('FieldScriptInitSpriteSheet',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xB2 FieldScriptVMHandlerSetPartyMemberHp
    ('FieldScriptVMHandlerSetPartyMemberHp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None), 3: ('u8', None)}, 'writes': []}),
    # 0xB3 FieldScriptVMHandlerSetPartyMemberMp
    ('FieldScriptVMHandlerSetPartyMemberMp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None), 3: ('u8', None)}, 'writes': []}),
    # 0xB4 FieldScriptVMHandlerWritePartyMemberMp
    ('FieldScriptVMHandlerWritePartyMemberMp',
     {'length': 4, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('u8', None)}, 'writes': [('operand', 1)]}),
    # 0xB5 FieldScriptVMHandlerAbortWalk
    ('FieldScriptVMHandlerAbortWalk',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xB6 FieldScriptSetPlayerActor
    ('FieldScriptSetPlayerActor',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0xB7 FieldScriptSetGearToggleBlockedOverride
    ('FieldScriptSetGearToggleBlockedOverride',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xB8 FieldScriptSetSoundEffectBank
    ('FieldScriptSetSoundEffectBank',
     {'length': 4, 'flow': 'next', 'operands': {1: ('u8', None), 2: ('arg', None)}, 'writes': []}),
    # 0xB9 FieldScriptWriteWorldMapScriptPosition
    ('FieldScriptWriteWorldMapScriptPosition',
     {'length': 9, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('raw', None), 7: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3), ('operand', 5), ('operand', 7)]}),
    # 0xBA FieldScriptSetWorldMapScriptPosition
    ('FieldScriptSetWorldMapScriptPosition',
     {'length': 10, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 9: ('u8', None)}, 'writes': []}),
    # 0xBB FieldScriptWriteWorldMapState
    ('FieldScriptWriteWorldMapState',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0xBC FieldScriptSetWorldMapState
    ('FieldScriptSetWorldMapState',
     {'length': 4, 'flow': 'next', 'operands': {1: ('flag', (3, 128)), 3: ('u8', None)}, 'writes': []}),
    # 0xBD FieldScriptSetParticleBankRangeMode
    ('FieldScriptSetParticleBankRangeMode',
     {'length': 7, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xBE FieldScriptEnableTextRender
    ('FieldScriptEnableTextRender',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xBF FieldScriptStartBattling
    ('FieldScriptStartBattling',
     {'length': 13, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None)}, 'writes': []}),
    # 0xC0 FieldScriptWriteBattleResultCode
    ('FieldScriptWriteBattleResultCode',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0xC1 FieldScriptWritePartySpriteAnimSignal
    ('FieldScriptWritePartySpriteAnimSignal',
     {'length': 7, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None), 5: ('arg', None)}, 'writes': [('operand', 1), ('operand', 3)]}),
    # 0xC2 FieldScriptInitializeParticleSystem
    ('FieldScriptInitializeParticleSystem',
     {'length': 9, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None)}, 'writes': []}),
    # 0xC3 FieldScriptVMHandlerHideActorSpriteAndShadow
    ('FieldScriptVMHandlerHideActorSpriteAndShadow',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xC4 FieldScriptVMHandlerHideActorSpriteAndShadowById
    ('FieldScriptVMHandlerHideActorSpriteAndShadowById',
     {'length': 2, 'flow': 'next', 'operands': {1: ('actor', None)}, 'writes': []}),
    # 0xC5 FieldScriptAttachActorToGearJoint
    ('FieldScriptAttachActorToGearJoint',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xC6 FieldScriptAddPartyMember
    ('FieldScriptAddPartyMember',
     {'length': 3, 'flow': 'skip', 'skip': 2, 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xC7 FieldScriptWriteCharacterGearId
    ('FieldScriptWriteCharacterGearId',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('raw', None)}, 'writes': [('operand', 3)]}),
    # 0xC8 FieldScriptSetParticleBankDirections0
    ('FieldScriptSetParticleBankDirections0',
     {'length': 18, 'flow': 'next', 'operands': {1: ('flag', (17, 128)), 3: ('flag', (17, 64)), 5: ('flag', (17, 32)), 7: ('flag', (17, 16)), 9: ('flag', (17, 8)), 11: ('flag', (17, 4)), 13: ('flag', (17, 2)), 15: ('flag', (17, 1)), 17: ('u8', None)}, 'writes': []}),
    # 0xC9 FieldScriptSetParticleBankDirections4
    ('FieldScriptSetParticleBankDirections4',
     {'length': 18, 'flow': 'next', 'operands': {1: ('flag', (17, 128)), 3: ('flag', (17, 64)), 5: ('flag', (17, 32)), 7: ('flag', (17, 16)), 9: ('flag', (17, 8)), 11: ('flag', (17, 4)), 13: ('flag', (17, 2)), 15: ('flag', (17, 1)), 17: ('u8', None)}, 'writes': []}),
    # 0xCA FieldScriptVMHandlerReleaseActorModel
    ('FieldScriptVMHandlerReleaseActorModel',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xCB FieldScriptVMHandlerStepStream
    ('FieldScriptVMHandlerStepStream',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xCC FieldScriptVMHandlerWaitWhileFieldModeSet
    ('FieldScriptVMHandlerWaitWhileFieldModeSet',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xCD FieldScriptVMHandlerStoreDiscNumber
    ('FieldScriptVMHandlerStoreDiscNumber',
     {'length': 3, 'flow': 'next', 'operands': {1: ('raw', None)}, 'writes': [('operand', 1)]}),
    # 0xCE FieldScriptVMHandlerSetGearObjectCapacity
    ('FieldScriptVMHandlerSetGearObjectCapacity',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xCF FieldScriptVMHandlerRequestMemberChangeWithMap
    ('FieldScriptVMHandlerRequestMemberChangeWithMap',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': [('var', 2)]}),
    # 0xD0 FieldScriptCopyCharacter
    ('FieldScriptCopyCharacter',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xD1 FieldScriptUnlockHyperMode
    ('FieldScriptUnlockHyperMode',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xD2 FieldScriptNoOp3
    ('FieldScriptNoOp3',
     {'length': 3, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xD3 FieldScriptWriteScaledU16Pair
    ('FieldScriptWriteScaledU16Pair',
     {'length': 17, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None), 5: ('arg', None), 7: ('arg', None), 9: ('arg', None), 11: ('arg', None), 13: ('raw', None), 15: ('raw', None)}, 'writes': [('operand', 13), ('operand', 15)]}),
    # 0xD4 FieldScriptHandleSpriteOperations
    ('FieldScriptHandleSpriteOperations',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {1: 10, 3: 10}), 'operands': {1: ('u8', None), 2: ('arg', None), 4: ('arg', None), 6: ('arg', None), 8: ('arg', None)}, 'writes': []}),
    # 0xD5 FieldScriptWriteWaypointModelPosition
    ('FieldScriptWriteWaypointModelPosition',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3)]}),
    # 0xD6 FieldScriptWriteDriftModelPosition
    ('FieldScriptWriteDriftModelPosition',
     {'length': 5, 'flow': 'next', 'operands': {1: ('raw', None), 3: ('raw', None)}, 'writes': [('operand', 1), ('operand', 3)]}),
    # 0xD7 FieldScriptSetDriftModelPosition
    ('FieldScriptSetDriftModelPosition',
     {'length': 6, 'flow': 'next', 'operands': {1: ('flag', (9, 128)), 3: ('flag', (9, 64))}, 'writes': []}),
    # 0xD8 FieldScriptSetFogDisabled
    ('FieldScriptSetFogDisabled',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xD9 FieldScriptSetAlternatePadAngles
    ('FieldScriptSetAlternatePadAngles',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xDA FieldScriptVMHandlerRequestDiscChange
    ('FieldScriptVMHandlerRequestDiscChange',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
    # 0xDB FieldScriptVMHandlerRestoreCharacterHpAndMp
    ('FieldScriptVMHandlerRestoreCharacterHpAndMp',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xDC FieldScriptSetActorModelSpriteRow
    ('FieldScriptSetActorModelSpriteRow',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xDD FieldScriptRunPaletteFade
    ('FieldScriptRunPaletteFade',
     {'length': 2, 'flow': 'next', 'variant': (1, 255, {0: 6, 1: 6}), 'operands': {1: ('u8', None), 2: ('arg', None), 4: ('arg', None)}, 'writes': []}),
    # 0xDE FieldScriptSetCharacterStatusFlags
    ('FieldScriptSetCharacterStatusFlags',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xDF FieldScriptSetScreenMode
    ('FieldScriptSetScreenMode',
     {'length': 3, 'flow': 'next', 'operands': {1: ('arg', None)}, 'writes': []}),
    # 0xE0 FieldScriptSetPauseDisabled
    ('FieldScriptSetPauseDisabled',
     {'length': 2, 'flow': 'next', 'operands': {1: ('u8', None)}, 'writes': []}),
    # 0xE1 FieldScriptCopyGear
    ('FieldScriptCopyGear',
     {'length': 5, 'flow': 'next', 'operands': {1: ('arg', None), 3: ('arg', None)}, 'writes': []}),
    # 0xE2 FieldScriptSoftReset
    ('FieldScriptSoftReset',
     {'length': 1, 'flow': 'next', 'operands': {}, 'writes': []}),
)
