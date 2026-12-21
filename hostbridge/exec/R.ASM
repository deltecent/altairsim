;-----------------------------------------------------------------------
; R.GO: copy a file from the host to an Exec disk.
;
;       R <hostfile> [execfile]
;       R <hostfile> <d>                e.g.  R notes.txt <2>
;       R <pattern> [<d>]               e.g.  R *.TX     R SRC/*.AS <2>
;
; <d> alone, such as <2>, is a drive: the file gets its name from the
; host name, on that drive. Without it the file goes to drive 1.
;
; Part of the altairsim Host Bridge. Assemble it with DRI ASM:
;
;       ASM R                   -> R.HEX, which loads at 3200H
;
; Revisions:
;       1.0  2026-12-21  First version, from the CP/M R 1.3.
;
; R does all disk work with Exec's own calls: the Gfid overlay finds
; and makes the directory entry, and the PROM's Dio writes the sectors.
; Exec keeps the directory, its checksum and its free space. The only
; ports R uses are B0H and B1H. The Gfid calls follow PCGET 1.1 by
; Mike Douglas (deramp.com, PolyMorphic, PCGET and PCPUT (System-88)).
;
; An Exec file is one run of whole 256-byte sectors. R reads the whole
; host file into memory, then writes it with one Dio call. The file
; must fit in memory, from the end of R to F7FFH: about 47K.
;
; The extension sets the kind of file:
;   TX ED HF AS BS   text. A host line ends in LF or CR LF; on Exec it
;                    ends in CR. A ^Z ends the file. A NUL ends the
;                    text on Exec and fills the last sector.
;   GO               a program: load and start address 3200H
;   OV               an overlay: 2000H      PS  a printer driver: 3000H
;   any other        the bytes as they are, addresses 0
; A file that is already on the disk keeps its addresses, and it is
; written in its old place. The new file must not be bigger.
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
GFNEW	EQU	01H		; Gfid: enter the FDE at HL as a new file
GFREPL	EQU	81H		; Gfid: replace the FDE at HL
ENOTF	EQU	0300H		; Gfid: no such file
EDIO	EQU	0101H		; Dio: a sector past the end of the disk
EFULL	EQU	0505H		; Exec: no room on the disk

MAXRAM	EQU	0F800H		; R uses no memory from here up
HNMAX	EQU	64		; a host name can be a path
ENMAX	EQU	40		; an Exec name: <d<, 31, '.', 2, and CR
IDMAX	EQU	32		; room for the board's signature
CPMEOF	EQU	1AH		; ^Z
CR	EQU	0DH
LF	EQU	0AH

;---- The Host Bridge (hostbridge/cpm/HB.INC has the full list) -------
HBCMD	EQU	0B0H		; OUT = command   IN = status
HBDATA	EQU	0B1H		; data, both ways

DAV	EQU	02H		; a byte is waiting
HEOF	EQU	08H		; the stream has no more data
HERR	EQU	10H		; the last operation failed

CIDENT	EQU	0
CVOPENR EQU	1
CDIRF	EQU	4
CDIRN	EQU	5
CERROR	EQU	7
CRESET	EQU	8

;=======================================================================
; MAIN
;=======================================================================
	JMP	START		; Exec's entry
	JMP	START		; Exec's re-entry

; R runs on Exec's stack. EXIT puts SP back from anywhere, and then a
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
	CALL	SIZRAM		; LASTPG = the last page R can use
	CALL	PARSE		; the command line -> HNAME, ENAME

	LDA	HNAME
	ORA	A
	JZ	USAGE		; no arguments

	CALL	HASWLD		; a * or ? in the host name?
	ORA	A
	JNZ	MANY		; yes: walk the host directory
	CALL	ONE		; no: one file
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

;-----------------------------------------------------------------------
; MANY: a wildcard. Copy each host file that matches.
;
; DIR_FIRST and DIR_NEXT keep their place across an OPEN_READ, so R
; copies each match as the board lists it.
;-----------------------------------------------------------------------
MANY:	LDA	EGIVEN
	ORA	A
	JNZ	EWILD		; a wildcard takes no Exec name

	MVI	A,CDIRF
	OUT	HBCMD
	LXI	H,HNAME		; the pattern
	CALL	SENDZ

MANY1:	IN	HBCMD
	ANI	HERR
	JNZ	MANYE		; a bad pattern or a bad folder

	IN	HBCMD
	ANI	HEOF
	JNZ	EXIT		; no more names

	LXI	H,HNAME		; the match replaces the pattern. The
	MVI	B,HNMAX		; board keeps the pattern.
	CALL	RECVZ

	CALL	ISDIR		; a folder ends in '/'
	JZ	MANY2		; and is not copied

	CALL	ONE

MANY2:	MVI	A,CDIRN
	OUT	HBCMD
	JMP	MANY1

MANYE:	CALL	REPERR
	JMP	EXIT

;=======================================================================
; ONE: copy the host file named in HNAME to the Exec disk.
;
; It runs once for one file, and once for each match of a wildcard. An
; error that R finds returns. An error from Exec goes to Exec.
;=======================================================================
ONE:	LDA	EGIVEN		; the Exec name: the one typed, or one
	ORA	A		; made from the host name
	CNZ	ECOPY
	LDA	EGIVEN
	ORA	A
	JNZ	ONE1
	CALL	MKNAME
	RC			; no Exec name can be made

; R opens the host file before it changes the disk. If the host file
; is not there, the Exec file of that name stays as it was.
ONE1:	MVI	A,CVOPENR
	OUT	HBCMD
	LXI	H,HNAME
	CALL	SENDZ
	IN	HBCMD
	ANI	HERR
	JNZ	REPERR		; no such host file, outside the sandbox, ...

	CALL	FOPEN		; find or start the directory entry
	CALL	GETTYP		; text or binary, and the addresses
	CALL	SAYXFR		; "R: notes.txt -> notes.TX"
	CALL	READ		; the host file -> BUF. CY = too big.
	RC
	CALL	WRITE		; BUF -> the disk
	RC
	CALL	FCLOSE		; the directory entry
	JMP	SAYSEC		; "  text, 3 sectors, 712 bytes"

;-----------------------------------------------------------------------
; FOPEN: look up ENAME with Gfid. It fills FDE: for a new file, with
; the first free sector and 0 sectors.
;
; GFCMD is GFREPL if the file is there, GFNEW if it is not.
;-----------------------------------------------------------------------
FOPEN:	MVI	A,GFREPL
	STA	GFCMD

	LXI	H,ENAME
	LXI	D,FDE
	MVI	A,GFFIND
	CALL	GOVER
	DB	'Gfid'
	JNC	FOCOPY		; the file is there

	MOV	A,D		; not found is the one error that is not
	CPI	ENOTF/256	; an error
	JNZ	ERREX
	MOV	A,E
	CPI	ENOTF AND 0FFH
	JNZ	ERREX
	MVI	A,GFNEW
	STA	GFCMD

; Copy the extension, the sector, the count and the two addresses from
; the FDE. FDE+1 has the length of the name in its low 5 bits.
FOCOPY: LXI	H,FDE+1
	MOV	A,M
	ANI	1FH
	INX	H
	MOV	E,A
	MVI	D,0
	DAD	D		; HL -> the extension in the FDE
	SHLD	EXTPTR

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
; GETTYP: set TXTF from the extension. A new file gets its load and
; start address from the table too. A file that is there keeps them.
;-----------------------------------------------------------------------
GETTYP: XRA	A
	STA	TXTF
	LHLD	NUMSEC
	MOV	A,H
	ORA	L
	JNZ	GT1		; there already: keep its addresses
	LXI	H,0
	SHLD	LDADDR
	SHLD	STADDR

GT1:	LDA	FNEXT		; the extension, folded to upper case
	CALL	UPCASE
	MOV	E,A
	LDA	FNEXT+1
	CALL	UPCASE
	MOV	D,A
	LXI	H,EXTTBL

GT2:	MOV	A,M
	ORA	A
	RZ			; not in the table: binary, addresses 0
	CMP	E
	JNZ	GT3
	INX	H
	MOV	A,M
	DCX	H
	CMP	D
	JZ	GT4
GT3:	INX	H		; the next entry: 2 + 1 + 2 bytes
	INX	H
	INX	H
	INX	H
	INX	H
	JMP	GT2

GT4:	INX	H
	INX	H
	MOV	A,M		; the text flag
	STA	TXTF
	INX	H
	MOV	E,M
	INX	H
	MOV	D,M		; DE = the address
	LHLD	NUMSEC
	MOV	A,H
	ORA	L
	RNZ			; there already: keep its addresses
	XCHG
	SHLD	LDADDR
	SHLD	STADDR
	RET

;-----------------------------------------------------------------------
; READ: the host stream -> BUF, then the end of the last sector.
;
; Text: CR and LF become one CR, a lone LF becomes CR, and a ^Z or a
; NUL ends the file. A NUL goes on the end. Binary: the bytes as they
; are. The rest of the last sector is zeros. NEWSEC = the sectors.
; CY = the file does not fit in memory.
;-----------------------------------------------------------------------
READ:	LXI	H,0
	SHLD	BYTES		; the host bytes, for the report
	XRA	A
	STA	LASTCR
	LXI	H,BUF

RD1:	IN	HBCMD
	ANI	DAV
	JZ	RDEND		; no more data
	IN	HBDATA
	MOV	B,A
	XCHG
	LHLD	BYTES
	INX	H
	SHLD	BYTES
	XCHG
	LDA	TXTF
	ORA	A
	MOV	A,B
	JZ	RDPUT		; binary: every byte

	CPI	CPMEOF		; text: a ^Z or a NUL ends it
	JZ	RDEND
	ORA	A
	JZ	RDEND
	CPI	LF
	JNZ	RD2
	LDA	LASTCR		; the LF of a CR LF: drop it
	ORA	A
	MVI	A,0
	STA	LASTCR
	JNZ	RD1
	MVI	B,CR		; a lone LF ends a line too
	JMP	RD3
RD2:	CPI	CR
	MVI	A,0
	JNZ	RD2A
	INR	A
RD2A:	STA	LASTCR		; 1 after a CR, else 0
RD3:	MOV	A,B

RDPUT:	CALL	PUTBUF
	RC
	JMP	RD1

RDEND:	LDA	TXTF		; text ends in a NUL
	ORA	A
	JZ	RDE1
	XRA	A
	CALL	PUTBUF
	RC

RDE1:	MOV	A,L		; zeros to the end of the sector
	ORA	A
	JZ	RDE3
RDE2:	MVI	M,0
	INR	L
	JNZ	RDE2
	INR	H

RDE3:	MOV	A,H		; the sectors, = the pages used
	SUI	BUF/256
	JNZ	RDE4
	MVI	A,1		; an empty binary file: one zero sector,
	MVI	M,0		; because Dio reads a count of 0 as 256
	MVI	L,1
RDE3A:	MVI	M,0
	INR	L
	JNZ	RDE3A
RDE4:	STA	NEWSEC
	ORA	A		; clear CY
	RET

; PUTBUF: store A at HL and step HL. CY = no room. A is lost.
PUTBUF: MOV	B,A
	LDA	LASTPG
	CMP	H
	JC	EBIG		; HL is past the last page
	MOV	M,B
	INX	H
	ORA	A
	RET

;-----------------------------------------------------------------------
; WRITE: BUF -> the disk, at the FDE's sector, with one Dio call.
;
; A file that is there is written in its old place, so it must not be
; bigger than it was.
;-----------------------------------------------------------------------
WRITE:	LHLD	NUMSEC
	MOV	A,H
	ORA	L
	JZ	WR1		; a new file
	MOV	A,H
	ORA	A
	JNZ	WR1		; more than 255 sectors before: it fits
	LDA	NEWSEC
	CMP	L
	JZ	WR1
	JNC	EREPL		; bigger than the old file

WR1:	LDA	FDE		; the drive is in the low 4 bits
	ANI	0FH
	MOV	C,A
	LXI	D,BUF
	LHLD	DSKADR
	LDA	NEWSEC
	MVI	B,0		; write
	CALL	DIO
	RNC

	MOV	A,D		; 0101 here means the disk has no room
	CPI	EDIO/256
	JNZ	ERREX
	MOV	A,E
	CPI	EDIO AND 0FFH
	JNZ	ERREX
	LXI	D,EFULL
	JMP	ERREX

;-----------------------------------------------------------------------
; FCLOSE: put the new count and the addresses in the FDE, and give it
; to Gfid. The flag byte keeps the length of the name and gets the
; "new" bit, 20H, as PCGET does.
;-----------------------------------------------------------------------
FCLOSE: LDA	NEWSEC
	MOV	L,A
	MVI	H,0
	SHLD	NUMSEC

	LDA	FDE+1
	ANI	1FH
	ORI	20H
	STA	FDE+1

	LHLD	EXTPTR		; NUMSEC..STADDR -> the FDE
	LXI	D,NUMSEC-FNEXT
	DAD	D
	LXI	D,NUMSEC
	MVI	B,6
FC1:	LDAX	D
	MOV	M,A
	INX	H
	INX	D
	DCR	B
	JNZ	FC1

	LXI	H,FDE
	LDA	GFCMD
	CALL	GOVER
	DB	'Gfid'
	JC	ERREX
	RET

;=======================================================================
; THE EXEC NAME
;=======================================================================

;-----------------------------------------------------------------------
; ECOPY: the Exec name as typed -> ENAME, ended with CR. It can have a
; drive, as <2>NAME.TX. Gfid checks it.
;-----------------------------------------------------------------------
ECOPY:	LHLD	EPTR
	LXI	D,ENAME
	MVI	B,ENMAX-1
EC1:	MOV	A,M
	CPI	' '
	JZ	EC2
	CPI	CR
	JZ	EC2
	STAX	D
	INX	H
	INX	D
	DCR	B
	JNZ	EC1
EC2:	MVI	A,CR
	STAX	D
	RET

;-----------------------------------------------------------------------
; MKNAME: make ENAME from the last part of HNAME.
;
; SRC/notes.txt -> notes.TX. The name keeps its case; Exec's names
; can have both cases, and Gfid matches the case. The extension is the
; text after the last '.', folded to upper case and cut to 2. A space,
; a control character, '<', '.' and a byte of 7FH or more are dropped.
; The name is cut to 31. CY = no name is left: R says so.
;-----------------------------------------------------------------------
MKNAME: CALL	BASENM		; HL -> the last part
	SHLD	BASEP
	LXI	D,0		; DE -> the last '.', or 0
MK1:	MOV	A,M
	ORA	A
	JZ	MK2
	CPI	'.'
	JNZ	MK1A
	MOV	D,H
	MOV	E,L
MK1A:	INX	H
	JMP	MK1
MK2:	XCHG
	SHLD	DOTP		; 0 if there is no '.'

	LHLD	BASEP		; the name, up to the last '.'
	LXI	D,ENAME
	LDA	EDRV		; a drive first, if one was typed
	ORA	A
	JZ	MK2B
	STAX	D
	INX	D
	LDA	EDRV+1
	STAX	D
	INX	D
	LDA	EDRV+2
	STAX	D
	INX	D
MK2B:	XCHG
	SHLD	NAMST		; where the name starts in ENAME
	XCHG
	MVI	B,31
MK3:	CALL	ATDOT		; Z at the last '.' or the end
	JZ	MK4
	MOV	A,M
	INX	H
	CALL	LEGAL
	JC	MK3		; dropped
	STAX	D
	INX	D
	DCR	B
	JNZ	MK3
MK4:	LDA	NAMST		; is the name empty?
	CMP	E
	JNZ	MK5
	LDA	NAMST+1
	CMP	D
	JZ	ENONAM

MK5:	LHLD	DOTP		; the extension, if there is a '.'
	MOV	A,H
	ORA	L
	JZ	MK9
	INX	H		; the character after the '.'
	MVI	B,2
	MVI	C,0		; the characters put in
MK6:	MOV	A,M
	ORA	A
	JZ	MK8
	INX	H
	CALL	LEGAL
	JC	MK6
	CALL	UPCASE
	PUSH	PSW
	MOV	A,C
	ORA	A
	JNZ	MK7
	MVI	A,'.'		; the '.' goes in before the first one
	STAX	D
	INX	D
MK7:	POP	PSW
	STAX	D
	INX	D
	INR	C
	DCR	B
	JNZ	MK6
MK8:
MK9:	MVI	A,CR
	STAX	D
	ORA	A		; clear CY
	RET

; ATDOT: Z if HL is at the end of the string or at the last '.'.
ATDOT:	MOV	A,M
	ORA	A
	RZ
	PUSH	D
	XCHG
	LHLD	DOTP
	MOV	A,H
	CMP	D
	JNZ	AD1
	MOV	A,L
	CMP	E
AD1:	XCHG
	POP	D
	RET

; LEGAL: CY if the character in A does not go into an Exec name.
LEGAL:	CPI	21H		; a space, or below
	RC
	CPI	7FH		; DEL, or bit 7 set
	CMC
	RC
	CPI	'<'		; the drive mark: <2<
	STC
	RZ
	CPI	'.'		; only the one before the extension
	STC
	RZ
	ORA	A
	RET

;-----------------------------------------------------------------------
; BASENM: HL = the last part of the path in HNAME.
;-----------------------------------------------------------------------
BASENM: LXI	H,HNAME
	LXI	B,HNAME		; BC = the start of the last part so far
BN1:	MOV	A,M
	ORA	A
	JZ	BN9
	CPI	'/'
	JZ	BN2
	CPI	5CH		; backslash. The board accepts both
	JZ	BN2		; separators on every host.
	INX	H
	JMP	BN1
BN2:	INX	H		; the character after the separator
	MOV	B,H
	MOV	C,L
	JMP	BN1
BN9:	MOV	H,B
	MOV	L,C
	RET

;-----------------------------------------------------------------------
; HASWLD: A=1 if HNAME has a * or a ?, else A=0.
;-----------------------------------------------------------------------
HASWLD: LXI	H,HNAME
HW1:	MOV	A,M
	ORA	A
	RZ
	CPI	'*'
	JZ	HWYES
	CPI	'?'
	JZ	HWYES
	INX	H
	JMP	HW1
HWYES:	MVI	A,1
	RET

;-----------------------------------------------------------------------
; ISDIR: Z if HNAME ends in '/'. The board marks a folder that way.
;-----------------------------------------------------------------------
ISDIR:	LXI	H,HNAME
	MOV	A,M
	ORA	A
	JNZ	IS1
	INR	A		; empty name: not a folder (NZ)
	RET
IS1:	MOV	A,M
	ORA	A
	JZ	IS2
	INX	H
	JMP	IS1
IS2:	DCX	H		; the last character
	MOV	A,M
	CPI	'/'
	RET

; UPCASE: fold a lower case letter in A to upper case.
UPCASE: CPI	'a'
	RC
	CPI	'z'+1
	RNC
	SUI	'a'-'A'
	RET

;=======================================================================
; MEMORY
;=======================================================================

;-----------------------------------------------------------------------
; SIZRAM: LASTPG = the last page of RAM that R can use for BUF. It
; stops at the first page that does not keep a write, or at MAXRAM.
;-----------------------------------------------------------------------
SIZRAM: LXI	H,BUF
SZ1:	MOV	A,M
	INR	M
	CMP	M
	MOV	M,A
	JZ	SZ2		; it did not change: no RAM here
	INR	H
	MOV	A,H
	CPI	MAXRAM/256
	JNZ	SZ1
SZ2:	DCR	H
	MOV	A,H
	STA	LASTPG
	RET

;=======================================================================
; THE HOST BRIDGE
;=======================================================================

;-----------------------------------------------------------------------
; IDENT: check that the board is there before anything else.
;
; An IN from a port that no board decodes reads 0FFH, and 0FFH has DAV
; set. Without this check, R would fill the file with 0FFH bytes.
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

;-----------------------------------------------------------------------
; PARSE: the first word -> HNAME. EPTR -> the second word, if there is
; one, and EGIVEN = 1. A second word that is only a drive, as <2>, goes
; to EDRV instead, and EGIVEN stays 0.
;-----------------------------------------------------------------------
PARSE:	XRA	A
	STA	EGIVEN
	STA	EDRV
	LHLD	CMPTR
	CALL	SKIPSP
	LXI	D,HNAME
	MVI	B,HNMAX
PA1:	MOV	A,M
	CPI	CR
	JZ	PA2
	CPI	' '
	JZ	PA2
	DCR	B
	JZ	EWORD		; R does not cut a host name: a cut name
	STAX	D		; can name a different file
	INX	H
	INX	D
	JMP	PA1
PA2:	XRA	A
	STAX	D
	CALL	SKIPSP
	MOV	A,M
	CPI	CR
	RZ			; no second word
	SHLD	EPTR

	CPI	'<'		; <d> and then the end of the word?
	JNZ	PA3
	INX	H
	INX	H
	MOV	A,M
	CPI	'>'
	JNZ	PA3
	INX	H
	MOV	A,M
	CPI	' '
	JZ	PA2A
	CPI	CR
	JNZ	PA3
PA2A:	LHLD	EPTR		; yes: only a drive
	LXI	D,EDRV
	MVI	B,3
PA2B:	MOV	A,M
	STAX	D
	INX	H
	INX	D
	DCR	B
	JNZ	PA2B
	RET

PA3:	MVI	A,1		; an Exec name
	STA	EGIVEN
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

; "R: SRC/notes.txt -> notes.TX"
SAYXFR: LXI	H,MPFX
	CALL	PSTR
	LXI	H,HNAME
	CALL	PSTR
	LXI	H,MARROW
	CALL	PSTR
	CALL	PENAME
	JMP	NEWLN

; "   text, 3 sectors, 712 bytes"
SAYSEC: LXI	H,MTEXT
	LDA	TXTF
	ORA	A
	JNZ	SS1
	LXI	H,MBIN
SS1:	CALL	PSTR
	LDA	NEWSEC
	MOV	L,A
	MVI	H,0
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
	CALL	PSTR
	JMP	EXIT

EWILD:	LXI	H,MEWILD
	CALL	PSTR
	JMP	EXIT

EWORD:	LXI	H,MEWORD
	CALL	PSTR
	JMP	EXIT

; These come from inside ONE. They print, and return with CY set, so a
; wildcard goes on to the next file.
ENONAM: LXI	H,MENONM
	JMP	ESAY
EBIG:	LXI	H,MEBIG
	JMP	ESAY
EREPL:	LXI	H,MEREPL
ESAY:	CALL	PSTR
	STC
	RET

;=======================================================================
; DATA
;=======================================================================
IDWANT: DB	'ALTAIRSIM HOSTBRIDGE',0

; The extensions R knows: 2 letters, 1 if text, the load and start
; address. From PCGET 1.1.
EXTTBL: DB	'OV',0
	DW	2000H		; an overlay
	DB	'GO',0
	DW	3200H		; a program
	DB	'TX',1
	DW	0		; text
	DB	'ED',1
	DW	0		; editor definitions
	DB	'PS',0
	DW	3000H		; a printer driver
	DB	'HF',1
	DW	0		; a help file
	DB	'AS',1
	DW	0		; assembler source
	DB	'BS',1
	DW	0		; a BASIC program
	DB	0

MNOHB:	DB	'R: no hostbridge board at port B0H.',CR
	DB	'Add a hostbridge board to the machine, or set its port'
	DB	' to B0.',CR,0

MUSAGE: DB	'R -- copy a file from the host to Exec.  (1.0)',CR,CR
	DB	'   R <hostfile> [execfile | <d>]',CR
	DB	'   R <pattern> [<d>]',CR,CR
	DB	'   R notes.txt          host notes.txt -> notes.TX',CR
	DB	'   R FOO.GO <2>BAR.GO   to drive 2, under another name',CR
	DB	'   R SRC/FOO.AS         out of a folder of hostdir',CR
	DB	'   R notes.txt <2>      to drive 2, as notes.TX',CR
	DB	'   R *.TX [<2>]         every match',CR,CR
	DB	'TX ED HF AS BS are text: LF becomes CR. HDIR lists the'
	DB	' host.',CR,0

MPFX:	DB	'R: ',0
MARROW: DB	' -> ',0
MTEXT:	DB	'   text, ',0
MBIN:	DB	'   binary, ',0
MSECS:	DB	' sectors, ',0
MBYTES: DB	' bytes',CR,0
MERR:	DB	'R: ',0

MEWILD: DB	'R: a wildcard copies each file under its own name.',CR
	DB	'   Give no second name.',CR,0
MEWORD: DB	'R: a name is too long.',CR,0
MENONM: DB	'R: no Exec name can be made from that name. Give one.'
	DB	CR,0
MEBIG:	DB	'R: the file is too big for memory.',CR,0
MEREPL: DB	'R: the file on the disk is smaller. DELETE it, then R'
	DB	' again.',CR,0

;---- variables --------------------------------------------------------
SAVSP:	DS	2		; Exec's SP at the start
SAVPV:	DS	2		; Exec's Ctrl-Y vector
LASTPG: DS	1		; the last page BUF can use
EGIVEN: DS	1		; 1 if an Exec name was typed
EDRV:	DS	3		; a drive alone, as <2>, or 0
NAMST:	DS	2		; -> where the name starts in ENAME
EPTR:	DS	2		; -> it, on the command line
BASEP:	DS	2		; -> the last part of HNAME
DOTP:	DS	2		; -> its last '.', or 0
TXTF:	DS	1		; 1 for a text file
LASTCR: DS	1		; 1 if the last byte was a CR
BYTES:	DS	2		; the bytes from the host
NEWSEC: DS	1		; the sectors to write
GFCMD:	DS	1		; GFNEW or GFREPL
EXTPTR: DS	2		; -> the extension in FDE

; The fields from the FDE, in the FDE's order. Keep the order.
FNEXT:	DS	2		; the extension
DSKADR: DS	2		; the first sector
NUMSEC: DS	2		; the sectors
LDADDR: DS	2		; the load address
STADDR: DS	2		; the start address

FDE:	DS	44		; the FDE from Gfid
HNAME:	DS	HNMAX+1		; the host name, the pattern, or a match
ENAME:	DS	ENMAX		; the Exec name, ended with CR
IDBUF:	DS	IDMAX+1
NUMBUF: DS	6
NUMEND: DS	1		; PRDEC ends here

; BUF goes from the next page to LASTPG. The file is read into it.
	ORG	($+0FFH) AND 0FF00H
BUF	EQU	$

	END
