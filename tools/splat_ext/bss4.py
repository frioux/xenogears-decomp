#!/usr/bin/env python3

# `type: bss4`: a bss segment that starts where the data ends, on any word boundary.
#
# splat writes `.<name>_bss (NOLOAD) :` with no address, and ld then aligns that output section
# to the alignment of its inputs, which gas sets to 16 for .bss; SUBALIGN does not lower it. The
# original bss starts are only word aligned, so the address is spelled as `.`, the location
# counter: the bss still follows the data when the data grows.

from __future__ import annotations

from splat.segtypes.common.bss import CommonSegBss
from splat.segtypes.linker_entry import LinkerWriter


def _begin_segment(self, segment, seg_name, noload, is_first):
    follows_data = (
        noload
        and not is_first
        and any(isinstance(s, PSXSegBss4) for s in segment.subsegments)
    )
    if not follows_data:
        return _original_begin_segment(self, segment, seg_name, noload, is_first)

    writeln = self._writeln

    def with_address(line):
        writeln(line.replace(" (NOLOAD)", " . (NOLOAD)"))

    self._writeln = with_address
    try:
        _original_begin_segment(self, segment, seg_name, noload, is_first)
    finally:
        self._writeln = writeln


class PSXSegBss4(CommonSegBss):
    pass


# splat executes this file once per segment that names the type
_original_begin_segment = getattr(
    LinkerWriter._begin_segment, "_bss4_original", LinkerWriter._begin_segment
)
_begin_segment._bss4_original = _original_begin_segment
LinkerWriter._begin_segment = _begin_segment
