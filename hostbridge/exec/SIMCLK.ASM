;-----------------------------------------------------------------------
; SIMCLK.GO: show or set the processor clock rate, under PolyMorphic
; Exec.
;
;	SIMCLK			show the rate
;	SIMCLK 1843200		run the processor at 1.8432 MHz
;	SIMCLK 0		run the processor flat out
;
; Part of the altairsim Host Bridge. Assemble it with DRI ASM:
;
;	ASM SIMCLK		-> SIMCLK.HEX, which loads at 3200H
;
; Revisions:
;	1.0  2026-12-21  First version, from the CP/M SIMCLK 1.0.
;
; The rate is in Hz, as decimal digits. The CPU board checks the range,
; as it does for SET cpu0 CLOCK_HZ=n at the monitor. SIMCLK prints the
; board's own error text when the CPU board refuses the rate.
;
; The version 7.5 disk PROMs time the disk with the processor, so the
; single density disk works only at 1843200 Hz and flat out.
;
; SIMCLK uses the console and ports B0H and B1H only.
;-----------------------------------------------------------------------

	ORG	3200H		; where Exec loads and starts a .GO file

;---- Exec and the disk PROMs -----------------------------------------
CONOUT	EQU	0C24H		; A = the character. CR starts a new line.
CMPTR	EQU	2DC7H		; -> the command line after the command
				; name. It ends in CR.

IDMAX	EQU	32		; room for the board's signature
RTMAX	EQU	20		; room for a rate in decimal
CR	EQU	0DH

;---- The Host Bridge (hostbridge/cpm/HB.INC has the full list) -------
HBCMD	EQU	0B0H		; OUT = command   IN = status
HBDATA	EQU	0B1H		; data, both ways

RDY	EQU	01H		; clear while the machine applies a rate
HERR	EQU	10H		; the last operation failed

CIDENT	EQU	0
CERROR	EQU	7
CRESET	EQU	8
CSETCK	EQU	0AH		; then the rate in Hz and a NUL
CGETCK	EQU	0BH		; -> the rate as decimal text and a NUL

;=======================================================================
; MAIN
;=======================================================================
	JMP	START		; Exec's entry
	JMP	START		; Exec's re-entry

; SIMCLK runs on Exec's stack. EXIT puts SP back from anywhere, and then
; a RET goes back to Exec.
START:	LXI	H,0
	DAD	SP
	SHLD	SAVSP

	MVI	A,CRESET	; one byte puts the board in a known
	OUT	HBCMD		; state

	CALL	IDENT		; exits if there is no board

	LHLD	CMPTR
SK1:	MOV	A,M		; skip the spaces
	CPI	' '
	JNZ	SK2
	INX	H
	JMP	SK1
SK2:	CPI	CR
	JZ	SHOWRT		; no argument: show the rate

;---- set the rate -----------------------------------------------------
; The digits go to the board as they are on the command line. The board
; checks them, so SIMCLK has no buffer to overflow.
	MVI	A,CSETCK
	OUT	HBCMD
SET1:	MOV	A,M
	CPI	' '
	JZ	SET2		; the end of the word
	CPI	CR
	JZ	SET2
	OUT	HBDATA
	INX	H
	JMP	SET1
SET2:	XRA	A
	OUT	HBDATA		; the NUL commits the request

; Wait for RDY. The machine applies the rate within a few thousand
; instructions. Send no command before RDY is set: any command drops a
; request that the machine has not applied yet.
SET3:	IN	HBCMD
	ANI	RDY
	JZ	SET3

	IN	HBCMD
	ANI	HERR
	JZ	SHOWRT		; the rate is set
	CALL	REPERR		; bad digits, or the CPU board refused it
	JMP	EXIT

;---- show the rate ----------------------------------------------------
SHOWRT: MVI	A,CGETCK
	OUT	HBCMD
	IN	HBCMD
	ANI	HERR
	JZ	SHW1
	CALL	REPERR		; an older altairsim: no such command
	JMP	EXIT

SHW1:	LXI	H,RATE
	MVI	B,RTMAX
	CALL	RECVZ

	LXI	H,MPFX
	CALL	PSTR

	LXI	H,RATE		; "0" is flat out
	MOV	A,M
	CPI	'0'
	JNZ	SHW2
	INX	H
	MOV	A,M
	ORA	A
	JNZ	SHW2
	LXI	H,MFLAT
	CALL	PSTR
	JMP	EXIT

SHW2:	LXI	H,RATE
	CALL	PSTR
	LXI	H,MHZ
	CALL	PSTR
				; fall into EXIT

EXIT:	LHLD	SAVSP
	SPHL
	RET			; back to Exec

;=======================================================================
; THE HOST BRIDGE
;=======================================================================

;-----------------------------------------------------------------------
; IDENT: check that the board is there before anything else.
;
; An IN from a port that no board decodes reads 0FFH, and 0FFH has RDY
; and HERR set. Without this check, SIMCLK would print a host error.
;-----------------------------------------------------------------------
IDENT:	MVI	A,CIDENT
	OUT	HBCMD

	LXI	H,IDBUF
	MVI	B,IDMAX
ID1:	IN	HBDATA
	MOV	M,A
	ORA	A
	JZ	ID2		; the terminator
	INX	H
	DCR	B
	JNZ	ID1
	MVI	M,0		; no terminator: 0FFH, so no board

ID2:	LXI	H,IDBUF
	LXI	D,IDWANT
ID3:	LDAX	D
	ORA	A
	RZ			; all of IDWANT matched
	CMP	M
	JNZ	IDBAD
	INX	H
	INX	D
	JMP	ID3

IDBAD:	LXI	H,MNOHB
	CALL	PSTR
	JMP	EXIT

; RECVZ: read a string from the data port into HL. B = the room.
RECVZ:	IN	HBDATA
	MOV	M,A
	ORA	A
	RZ
	INX	H
	DCR	B
	JNZ	RECVZ
	MVI	M,0		; no room left: cut the string here
	RET

; REPERR: print the board's error message, in the host's words.
REPERR: MVI	A,CERROR
	OUT	HBCMD
	IN	HBDATA		; the code byte: skip it
	LXI	H,MPFX
	CALL	PSTR
RPE1:	IN	HBDATA		; then the text, one character at a time
	ORA	A
	JZ	RPE2
	CALL	PUTCH
	JMP	RPE1
RPE2:	MVI	A,CR
	JMP	PUTCH

;=======================================================================
; THE CONSOLE
;=======================================================================

; PUTCH: print the character in A. Every register is kept.
PUTCH:	PUSH	PSW
	PUSH	B
	PUSH	D
	PUSH	H
	CALL	CONOUT
	POP	H
	POP	D
	POP	B
	POP	PSW
	RET

; PSTR: print the string at HL, up to its NUL.
PSTR:	MOV	A,M
	ORA	A
	RZ
	CALL	PUTCH
	INX	H
	JMP	PSTR

;=======================================================================
; DATA
;=======================================================================
IDWANT: DB	'ALTAIRSIM HOSTBRIDGE',0

MNOHB:	DB	'SIMCLK: no hostbridge board at port B0H.',CR
	DB	'Add a hostbridge board to the machine, or set its port'
	DB	' to B0.',CR,0

MPFX:	DB	'SIMCLK: ',0
MFLAT:	DB	'flat out',CR,0
MHZ:	DB	' Hz',CR,0

;---- variables --------------------------------------------------------
SAVSP:	DS	2		; Exec's SP at the start
RATE:	DS	RTMAX+1		; the rate from the board, as text
IDBUF:	DS	IDMAX+1

	END
