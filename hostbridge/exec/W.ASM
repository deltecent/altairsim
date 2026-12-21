;-----------------------------------------------------------------------
; W.GO: copy a file from an Exec disk to the host.
;
;       W <execfile> [hostfile] [B|T]
;
; Part of the altairsim Host Bridge. Assemble it with DRI ASM:
;
;       ASM W                   -> W.HEX, which loads at 3200H
;
; Revisions:
;       1.0  2026-12-21  First version, from the CP/M W 1.4.
;
; W does all disk work with Exec's own calls: the Gfid overlay finds
; the directory entry, and the PROM's Dio reads the sectors. W does not
; change the disk. The only ports W uses are B0H and B1H.
;
; T stops at the first NUL, and each CR becomes CR LF. B copies every
; byte of every sector. With no switch, the extension of the Exec name
; selects the mode:
;
;   TX ED HF AS BS      -> T, and W says so
;   anything else       -> B
;
; A switch always wins over the extension. With no host name, the host
; file gets the Exec name, without a drive: <2>notes.TX -> notes.TX.
;-----------------------------------------------------------------------

	ORG	3200H		; where Exec loads and starts a .GO file

;---- Exec and the disk PROMs -----------------------------------------
DIO	EQU	0406H		; disk I/O. B=0 write, B=1 read. C = drive,
				; HL = sector, DE = memory, A = sectors.
				; CY = error, and DE = the error code.
ERR	EQU	040FH		; show the error in DE, and go to Exec
GOVER	EQU	0415H		; run the overlay named in the 4 bytes
				; after the CALL
CONOUT	EQU	0C24H		; A = the character. CR starts a new line.
PVEC	EQU	2D93H		; -> what Ctrl-Y runs
CMPTR	EQU	2DC7H		; -> the command line after the command
				; name. It ends in CR. Exec keeps the
				; case that was typed.

GFFIND	EQU	40H		; Gfid: find the name at HL, FDE to DE

HNMAX	EQU	64		; a host name can be a path
ENMAX	EQU	40		; an Exec name: <d>, 31, '.', 2, and CR
IDMAX	EQU	32		; room for the board's signature
CR	EQU	0DH
LF	EQU	0AH

;---- The Host Bridge (hostbridge/cpm/HB.INC has the full list) -------
HBCMD	EQU	0B0H		; OUT = command   IN = status
HBDATA	EQU	0B1H		; data, both ways

HERR	EQU	10H		; the last operation failed

CIDENT	EQU	0
CVOPENW EQU	2
CCLOSE	EQU	3
CERROR	EQU	7
CRESET	EQU	8

;=======================================================================
; MAIN
;=======================================================================
	JMP	START		; Exec's entry
	JMP	START		; Exec's re-entry

; W runs on Exec's stack. EXIT puts SP back from anywhere, and then a
; RET goes back to Exec. Ctrl-Y comes to EXIT too.
START:	LXI	H,0
	DAD	SP
	SHLD	SAVSP
	LHLD	PVEC
	SHLD	SAVPV
	LXI	H,EXIT
	SHLD	PVEC

	MVI	A,CRESET	; one byte puts the board in a known state
	OUT	HBCMD

	CALL	IDENT		; exits if there is no board
	CALL	PARSE		; the command line -> ENAME, HNAME, MODE

	LDA	ENAME
	CPI	CR
	JZ	USAGE		; no arguments

	CALL	ONE
	JMP	EXIT

EXIT:	LHLD	SAVPV		; Exec's Ctrl-Y again
	SHLD	PVEC
	LHLD	SAVSP
	SPHL
	EI			; Ctrl-Y can come with interrupts off
	RET			; back to Exec

; ERREX: show the Exec error in DE, and go to Exec.
ERREX:	LHLD	SAVPV
	SHLD	PVEC
	JMP	ERR

;=======================================================================
; ONE: copy the Exec file named in ENAME to the host.
;=======================================================================
; Find the Exec file before the host file is opened. OPEN_WRITE
; truncates a host file, so a name that is not on the disk must fail
; first. Gfid's "not found" goes to Exec as an Exec error.
ONE:	LXI	H,ENAME
	LXI	D,FDE
	MVI	A,GFFIND
	CALL	GOVER
	DB	'Gfid'
	JC	ERREX

	CALL	FOCOPY		; the fields of the FDE
	CALL	PICKMD		; B or T

	LDA	HNAME
	ORA	A
	CZ	FDE2HN		; no host name: use the Exec name

	MVI	A,CVOPENW
	OUT	HBCMD
	LXI	H,HNAME
	CALL	SENDZ		; the NUL commits the command
	IN	HBCMD
	ANI	HERR
	JNZ	REPERR		; read-only board, outside the sandbox, ...

	CALL	SAYXFR		; "W: notes.TX -> notes.TX (text)"
	CALL	COPY
	RC			; CY = it failed and printed why

; The board holds the file in memory and writes it to the host at
; CLOSE. A write that is not closed is discarded.
	MVI	A,CCLOSE
	OUT	HBCMD
	IN	HBCMD
	ANI	HERR
	JNZ	REPERR		; the host disk is full or read-only

	JMP	SAYSEC		; "   3 sectors, 712 bytes"

;-----------------------------------------------------------------------
; FOCOPY: copy the extension, the sector, the count and the two
; addresses from the FDE. FDE+1 has the length of the name in its low
; 5 bits.
;-----------------------------------------------------------------------
FOCOPY: LXI	H,FDE+1
	MOV	A,M
	ANI	1FH
	INX	H
	MOV	E,A
	MVI	D,0
	DAD	D		; HL -> the extension in the FDE

	LXI	D,FNEXT		; FNEXT..STADDR are in the FDE's order
	MVI	B,10
FO1:	MOV	A,M
	STAX	D
	INX	H
	INX	D
	DCR	B
	JNZ	FO1
	RET

;-----------------------------------------------------------------------
; FDE2HN: HNAME = the name and the extension in the FDE, as
; "NAME.EX" with a NUL. The drive is not part of it.
;-----------------------------------------------------------------------
FDE2HN: LXI	H,FDE+1
	MOV	A,M
	ANI	1FH
	MOV	B,A		; the length of the name
	INX	H
	LXI	D,HNAME
FH1:	MOV	A,B
	ORA	A
	JZ	FH2
	MOV	A,M
	STAX	D
	INX	H
	INX	D
	DCR	B
	JMP	FH1
FH2:	MVI	A,'.'
	STAX	D
	INX	D
	LDA	FNEXT
	STAX	D
	INX	D
	LDA	FNEXT+1
	STAX	D
	INX	D
	XRA	A
	STAX	D
	RET

;-----------------------------------------------------------------------
; PICKMD: set XMODE, the mode for the file.
;
; A switch decides. With no switch, W looks for the extension in
; EXTTBL. On the list is T, and AUTO is set so SAYXFR says so. Off the
; list is B.
;-----------------------------------------------------------------------
PICKMD: XRA	A
	STA	AUTO
	LDA	MODE
	ORA	A
	JZ	PM1
	STA	XMODE		; the switch
	RET

PM1:	MVI	A,'B'
	STA	XMODE
	LDA	FNEXT		; the extension, folded to upper case
	CALL	UPCASE
	MOV	E,A
	LDA	FNEXT+1
	CALL	UPCASE
	MOV	D,A
	LXI	H,EXTTBL
PM2:	MOV	A,M
	ORA	A
	RZ			; not on the list: B
	CMP	E
	JNZ	PM3
	INX	H
	MOV	A,M
	DCX	H
	CMP	D
	JZ	PM4
PM3:	INX	H
	INX	H
	JMP	PM2
PM4:	MVI	A,'T'
	STA	XMODE
	MVI	A,1
	STA	AUTO
	RET

;-----------------------------------------------------------------------
; COPY: the sectors of the file -> the host, one sector at a time.
; Returns CY on failure.
;
; There is no wait for TBE. The board stores the file in memory, so it
; always takes the next byte.
;-----------------------------------------------------------------------
COPY:	LXI	H,0
	SHLD	BYTES		; the bytes sent, for the report
	SHLD	SECS		; the sectors read

CP0:	LHLD	SECS		; all of them read?
	XCHG
	LHLD	NUMSEC
	MOV	A,H
	CMP	D
	JNZ	CP0A
	MOV	A,L
	CMP	E
	JZ	CPEND
CP0A:	LHLD	DSKADR		; the sector to read: DSKADR + SECS
	DAD	D
	LDA	FDE		; the drive is in the low 4 bits
	ANI	0FH
	MOV	C,A
	LXI	D,BUF
	MVI	A,1		; one sector
	MVI	B,1		; read
	CALL	DIO
	JC	ERREX		; a disk error goes to Exec

	LHLD	SECS
	INX	H
	SHLD	SECS

	LXI	H,BUF
CP1:	MOV	A,M
	MOV	C,A		; keep the byte: LDA changes A
	LDA	XMODE
	CPI	'T'
	MOV	A,C
	JNZ	CP3		; B: send every byte
	ORA	A
	JZ	CPEND		; T: the first NUL ends the file
	CPI	CR
	JNZ	CP3
	OUT	HBDATA		; T: a CR becomes CR LF
	CALL	INCBYT
	MVI	A,LF
CP3:	OUT	HBDATA
	CALL	INCBYT
	INR	L
	JNZ	CP1		; BUF is one page

; Check HERR once for each sector. While it streams, a write fails only
; at the board's 8 MB limit, so one IN for each sector finds it soon.
	IN	HBCMD
	ANI	HERR
	JNZ	CPERR
	JMP	CP0

CPEND:	XRA	A		; also clears CY: success
	RET

CPERR:	CALL	REPERR
	STC
	RET

; INCBYT: count one byte sent. Every register is kept.
INCBYT: PUSH	H
	LHLD	BYTES
	INX	H
	SHLD	BYTES
	POP	H
	RET

; UPCASE: fold a lower case letter in A to upper case.
UPCASE: CPI	'a'
	RC
	CPI	'z'+1
	RNC
	SUI	'a'-'A'
	RET

;=======================================================================
; THE HOST BRIDGE
;=======================================================================

;-----------------------------------------------------------------------
; IDENT: check that the board is there before anything else.
;
; An IN from a port that no board decodes reads 0FFH, and 0FFH has
; HERR set. Without this check, W would report an error that does not
; say what is wrong.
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

;-----------------------------------------------------------------------
; PARSE: get up to three words from the command line.
;
;       W notes.TX                ENAME=notes.TX
;       W notes.TX T              ENAME=notes.TX           MODE=T
;       W notes.TX out.txt        ENAME=notes.TX HNAME=out.txt
;       W <2>FOO.AS SRC/FOO.ASM T a folder of hostdir, and the switch
;
; A lone B or T (or b or t) as the second word is the switch. Write a
; host file named T as ./T.
;
; ENAME ends in CR, as Gfid wants it. HNAME and TOK3 end in NUL.
;-----------------------------------------------------------------------
PARSE:	XRA	A
	STA	HNAME
	STA	TOK3
	STA	MODE

	LHLD	CMPTR
	CALL	SKIPSP
	LXI	D,ENAME		; the Exec name
	MVI	B,ENMAX-1
	CALL	TOKEN
	MVI	A,CR		; TOKEN ended it with a NUL. Gfid wants CR.
	DCX	D
	STAX	D

	CALL	SKIPSP
	LXI	D,HNAME		; the host name or the switch
	MVI	B,HNMAX
	CALL	TOKEN

	CALL	SKIPSP
	LXI	D,TOK3		; the switch
	MVI	B,2
	CALL	TOKEN

	LDA	TOK3
	ORA	A
	JZ	PA2		; two words or fewer
	LXI	H,TOK3		; three words: the host name, the switch
	JMP	SETMOD

PA2:	LDA	HNAME+1		; one character in the second word?
	ORA	A
	RNZ			; no: a host name
	LDA	HNAME
	CALL	UPCASE
	CPI	'B'
	JZ	PA3
	CPI	'T'
	RNZ			; a host name of one other character
PA3:	LXI	H,HNAME		; the switch: HNAME is empty again
	CALL	SETMOD
	XRA	A
	STA	HNAME
	RET

SETMOD: MOV	A,M
	CALL	UPCASE
	CPI	'B'
	JZ	SM1
	CPI	'T'
	JNZ	EBADSW
SM1:	STA	MODE
	INX	H		; a switch is one character
	MOV	A,M
	ORA	A
	JNZ	EBADSW
	RET

; TOKEN: copy one word from (HL) to (DE), and end it with a NUL. DE
; points after the NUL. B = the room, without the NUL. A word that does
; not fit is an error: a cut name can name a different file.
TOKEN:	MOV	A,M
	CPI	CR
	JZ	TK2
	CPI	' '
	JZ	TK2
	DCR	B
	JM	EWORD
	STAX	D
	INX	H
	INX	D
	JMP	TOKEN
TK2:	XRA	A
	STAX	D
	INX	D
	RET

SKIPSP: MOV	A,M
	CPI	' '
	RNZ
	INX	H
	JMP	SKIPSP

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

; PENAME: print ENAME, up to its CR.
PENAME: LXI	H,ENAME
PE1:	MOV	A,M
	CPI	CR
	RZ
	CALL	PUTCH
	INX	H
	JMP	PE1

; "W: notes.TX -> notes.TX (text)"
SAYXFR: LXI	H,MPFX
	CALL	PSTR
	CALL	PENAME
	LXI	H,MARROW
	CALL	PSTR
	LXI	H,HNAME
	CALL	PSTR
	LDA	AUTO
	ORA	A
	JZ	NEWLN
	LXI	H,MAUTO
	JMP	PSTR

; "   3 sectors, 712 bytes"
SAYSEC: LXI	H,MINDNT
	CALL	PSTR
	LHLD	SECS
	CALL	PRDEC
	LXI	H,MSECS
	CALL	PSTR
	LHLD	BYTES
	CALL	PRDEC
	LXI	H,MBYTES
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
; ERRORS
;=======================================================================
USAGE:	LXI	H,MUSAGE
	JMP	EPRT
EBADSW: LXI	H,MEBADS
	JMP	EPRT
EWORD:	LXI	H,MEWORD
EPRT:	CALL	PSTR
	JMP	EXIT

;=======================================================================
; DATA
;=======================================================================
IDWANT: DB	'ALTAIRSIM HOSTBRIDGE',0

; The text extensions, from PCPUT 1.1.
EXTTBL: DB	'TX','ED','HF','AS','BS',0

MNOHB:	DB	'W: no hostbridge board at port B0H.',CR
	DB	'Add a hostbridge board to the machine, or set its port'
	DB	' to B0.',CR,0

MUSAGE: DB	'W -- copy a file from Exec to the host.  (1.0)',CR,CR
	DB	'   W <execfile> [hostfile] [B|T]',CR,CR
	DB	'   W notes.TX           -> host notes.TX',CR
	DB	'   W <2>FOO.GO foo.bin  from drive 2, another name',CR
	DB	'   W FOO.AS SRC/FOO.ASM into a folder of hostdir',CR
	DB	'   W FOO.XX T           as text',CR,CR
	DB	'T stops at the NUL and makes CR into CR LF. B copies'
	DB	' every byte.',CR
	DB	'TX ED HF AS BS are T, the rest B. HDIR lists the host.'
	DB	CR,0

MPFX:	DB	'W: ',0
MARROW: DB	' -> ',0
MAUTO:	DB	' (text)',CR,0
MINDNT: DB	'   ',0
MSECS:	DB	' sectors, ',0
MBYTES: DB	' bytes',CR,0
MERR:	DB	'W: ',0
MEBADS: DB	'W: the switch is B or T.',CR,0
MEWORD: DB	'W: a name is too long.',CR,0

;---- variables --------------------------------------------------------
SAVSP:	DS	2		; Exec's SP at the start
SAVPV:	DS	2		; Exec's Ctrl-Y vector
MODE:	DS	1		; the switch, B or T, or 0
XMODE:	DS	1		; the mode in force, B or T
AUTO:	DS	1		; 1 if the extension chose T
BYTES:	DS	2		; the bytes sent to the host
SECS:	DS	2		; the sectors read

; The fields from the FDE, in the FDE's order. Keep the order.
FNEXT:	DS	2		; the extension
DSKADR: DS	2		; the first sector
NUMSEC: DS	2		; the sectors
LDADDR: DS	2		; the load address
STADDR: DS	2		; the start address

FDE:	DS	44		; the FDE from Gfid
ENAME:	DS	ENMAX		; the Exec name, ended with CR
HNAME:	DS	HNMAX+1		; the host name
TOK3:	DS	3		; the third word
IDBUF:	DS	IDMAX+1
NUMBUF: DS	6
NUMEND: DS	1		; PRDEC ends here

; BUF is one page, for one sector. COPY steps through it with L only.
	ORG	($+0FFH) AND 0FF00H
BUF:	DS	256

	END
