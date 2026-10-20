; Frank Wille's ptplayer (third_party/ptplayer, public domain) as the engine builds it:
; OSCOMPAT=1 (audio.device channels, ciab.resource timers), NULL_IS_CLEARED=1 (idle loops
; on the zero word at $0, so a freed sound effect is never looped on). Also exports the
; song position for the sound test (src/probe/soundtest.c).
	xdef	_mt_SongPos
	xdef	_mt_PatternPos
	xdef	_mt_chan_status
_mt_SongPos	equ	mt_data+mt_SongPos
_mt_PatternPos	equ	mt_data+mt_PatternPos
_mt_chan_status	equ	mt_data+mt_chan1

	include	"ptplayer.asm"
