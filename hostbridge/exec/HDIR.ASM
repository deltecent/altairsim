;-----------------------------------------------------------------------
; HDIR.GO: list the host directory, under PolyMorphic Exec.
;
;       HDIR                    everything in hostdir
;       HDIR *.TX               only what matches
;       HDIR SRC/               a subdirectory of hostdir
;
; Part of the altairsim Host Bridge. Assemble it with DRI ASM:
;
;       ASM HDIR                -> HDIR.HEX, which loads at 3200H
;
; Revisions:
;       1.0  2026-12-21  First version, from the CP/M HDIR 1.2.
;
; HDIR prints each host name as it is on the host, in its own case and
; at its full length.
;
; HDIR uses the console and ports B0H and B1H only. It uses no disk
; call.
;-----------------------------------------------------------------------

	ORG	3200H		; where Exec loads and starts a .GO file

;---- Exec and the disk PROMs -----------------------------------------
CONOUT	EQU	0C24H		; A = the character. CR starts a new line.
CMPTR	EQU	2DC7H		; -> the command line after the command
				; name. It ends in CR. Exec keeps the
				; case that was typed.

HNMAX	EQU	64		; a host name can be a path
IDMAX	EQU	32		; room for the board's signature
SZMAX	EQU	20		; a size in decimal (a uint64 is 20 digits)
DTMAX	EQU	12		; room for a date ("MM/DD/YY")
SIZEW	EQU	8		; the width of the size column
CR	EQU	0DH

;---- The Host Bridge (hostbridge/cpm/HB.INC has the full list) -------
HBCMD	EQU	0B0H		; OUT = command   IN = status
HBDATA	EQU	0B1H		; data, both ways

HEOF	EQU	08H		; the stream has no more data
HERR	EQU	10H		; the last operation failed

CIDENT	EQU	0
CDIRN	EQU	5
CERROR	EQU	7
CRESET	EQU	8
CDIRL	EQU	9		; each entry is three strings: the name,
				; the size and the date

;=======================================================================
; MAIN
;=======================================================================
	JMP	START		; Exec's entry
	JMP	START		; Exec's re-entry

; HDIR runs on Exec's stack. An exit from inside a call puts SP back
; first, and then a RET goes back to Exec.
START:	LXI	H,0
	DAD	SP
	SHLD	SAVSP

	MVI	A,CRESET	; one byte puts the board in a known
	OUT	HBCMD		; state

	CALL	IDENT		; exits if there is no board
	CALL	PARSE		; the command line -> PAT. The board
				; reads an empty pattern as `*`.

	LXI	H,0		; a 16-bit count: a host directory can
	SHLD	COUNT		; hold more than 255 files

	MVI	A,CDIRL
	OUT	HBCMD
	LXI	H,PAT
	CALL	SENDZ		; the NUL commits the command

;---- the listing loop -------------------------------------------------
DIR1:	IN	HBCMD
	ANI	HERR
	JNZ	DIRBAD		; a bad pattern, or no such hostdir

	IN	HBCMD
	ANI	HEOF
	JNZ	DIRE		; no more names. With no matches at all,
				; HDIR comes here on the first pass.

	LXI	H,NAME
	MVI	B,HNMAX
	CALL	RECVZ
	LXI	H,SIZE
	MVI	B,SZMAX
	CALL	RECVZ
	LXI	H,DATE
	MVI	B,DTMAX
	CALL	RECVZ

	CALL	SHOW		; one line: <size>  <date>  <name>

	LHLD	COUNT
	INX	H
	SHLD	COUNT

	MVI	A,CDIRN
	OUT	HBCMD
	JMP	DIR1

;---- the count --------------------------------------------------------
DIRE:	LHLD	COUNT
	MOV	A,H
	ORA	L
	JZ	DIRNON

	LHLD	COUNT
	CALL	PRDEC
	LXI	H,MFILES
	CALL	PSTR
	JMP	EXIT

DIRNON: LXI	H,MNONE
	CALL	PSTR
	JMP	EXIT

DIRBAD: CALL	REPERR
				; fall into EXIT

EXIT:	LHLD	SAVSP
	SPHL
	RET			; back to Exec

;-----------------------------------------------------------------------
; SHOW: print one entry as a line:  <size>  <date>  <name>
;
;       1792  12/21/26  R.GO
;      <DIR>  12/20/26  SRC/
;
; The screen has 64 columns. A long name goes on to the next line.
;-----------------------------------------------------------------------
SHOW:	LXI	H,SIZE
	MVI	C,SIZEW
	CALL	RJUST
	CALL	SPC2		; two spaces between the columns
	LXI	H,DATE
	CALL	PSTR
	CALL	SPC2
	LXI	H,NAME
	CALL	PSTR
	JMP	NEWLN		; tail call: end the line

;-----------------------------------------------------------------------
; RJUST: print the string at HL right-justified in C columns.
;-----------------------------------------------------------------------
RJUST:	PUSH	H
	CALL	STRLEN		; B = the length
	POP	H
	MOV	A,C
	SUB	B		; A = the number of spaces
	JC	PSTR		; wider than the field: no spaces
	JZ	PSTR
	MOV	B,A
RJ1:	MVI	A,' '
	CALL	PUTCH		; PUTCH keeps every register
	DCR	B
	JNZ	RJ1
	JMP	PSTR		; tail call: the string

SPC2:	MVI	A,' '
	CALL	PUTCH
	JMP	PUTCH		; tail call: A is still a space

; STRLEN: B = the length of the string at HL.
STRLEN: MVI	B,0
SL1:	MOV	A,M
	ORA	A
	RZ
	INR	B
	INX	H
	JMP	SL1

;=======================================================================
; THE HOST BRIDGE
;=======================================================================

;-----------------------------------------------------------------------
; IDENT: check that the board is there before anything else.
;
; An IN from a port that no board decodes reads 0FFH, and 0FFH has HEOF
; and HERR set. Without this check, HDIR would print a host error or an
; empty listing.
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

; SENDZ: send the string at HL to the data port, with its NUL.
SENDZ:	MOV	A,M
	OUT	HBDATA
	ORA	A
	RZ
	INX	H
	JMP	SENDZ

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
	LXI	H,MERR
	CALL	PSTR
RPE1:	IN	HBDATA		; then the text, one character at a time
	ORA	A
	JZ	NEWLN
	CALL	PUTCH
	JMP	RPE1

;=======================================================================
; THE COMMAND LINE
;=======================================================================

; PARSE: the first word of the command line -> PAT.
PARSE:	LHLD	CMPTR
PA1:	MOV	A,M		; skip the spaces
	CPI	' '
	JNZ	PA2
	INX	H
	JMP	PA1
PA2:	LXI	D,PAT
	MVI	C,HNMAX
PA3:	MOV	A,M
	CPI	CR
	JZ	PA4
	CPI	' '
	JZ	PA4
	DCR	C
	JZ	PA4		; no more room: cut the word
	STAX	D
	INX	H
	INX	D
	JMP	PA3
PA4:	XRA	A
	STAX	D
	RET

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

NEWLN:	MVI	A,CR
	JMP	PUTCH

; PSTR: print the string at HL, up to its NUL.
PSTR:	MOV	A,M
	ORA	A
	RZ
	CALL	PUTCH
	INX	H
	JMP	PSTR

; PRDEC: print HL in decimal.
PRDEC:	LXI	D,NUMEND
	XRA	A
	STAX	D
PD1:	DCX	D
	CALL	DIV10		; HL = HL/10, A = the remainder
	ADI	'0'
	STAX	D
	MOV	A,H
	ORA	L
	JNZ	PD1
	XCHG
	JMP	PSTR		; HL points at the first digit

; DIV10: HL = HL/10, A = the remainder, by repeated subtraction.
DIV10:	PUSH	B
	LXI	B,0
DV1:	MOV	A,H
	ORA	A
	JNZ	DV2
	MOV	A,L
	CPI	10
	JC	DV3
DV2:	MOV	A,L
	SUI	10
	MOV	L,A
	MOV	A,H
	SBI	0
	MOV	H,A
	INX	B
	JMP	DV1
DV3:	MOV	A,L		; the remainder, before L changes
	MOV	H,B
	MOV	L,C
	POP	B
	RET

;=======================================================================
; DATA
;=======================================================================
IDWANT: DB	'ALTAIRSIM HOSTBRIDGE',0

MNOHB:	DB	'HDIR: no hostbridge board at port B0H.',CR
	DB	'Add a hostbridge board to the machine, or set its port'
	DB	' to B0.',CR,0

MERR:	DB	'HDIR: ',0
MFILES: DB	' files.',CR,0
MNONE:	DB	'HDIR: nothing matches.',CR,0

;---- variables --------------------------------------------------------
SAVSP:	DS	2		; Exec's SP at the start
PAT:	DS	HNMAX+1		; the pattern as typed. Empty = everything.
NAME:	DS	HNMAX+1		; the name from the board. +1: RECVZ can
				; write its NUL one byte past the count.
SIZE:	DS	SZMAX+1		; its size as decimal text, or "<DIR>"
DATE:	DS	DTMAX+1		; its date, MM/DD/YY
IDBUF:	DS	IDMAX+1
COUNT:	DS	2		; the names printed
NUMBUF: DS	6
NUMEND: DS	1		; PRDEC ends here

	END
