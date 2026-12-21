;==============================================================
;SD2DD: copy a System 88 disk from the single density drive 1
;to the 5.25" double density drive 1.
;
;It runs under the version 7.5 disk PROMs, with a single
;density controller and a 5.25" double density controller in
;the same machine. It reads the 350 sectors of the single
;density disk with the PROM's DIO, and writes them to sectors
;0-349 of the double density disk. It writes zeros to sectors
;350-1399. It reads back each group of sectors that it writes,
;and compares them with what it wrote.
;
;The double density disk must be formatted. SD2DD does not
;format it.
;
;Start it at 3200H. At the end it prints a message and goes
;back to Exec. An error goes to Exec as an error code:
;  0101-01FF from the double density controller
;  0107      no double density controller
;  0108      bad checksum in a page from the controller
;  other     from the single density DIO
;A sector that reads back different prints its group's first
;sector number.
;
;The double density routines follow DIO5 in the version 8.1
;PROM 035115. It assembles with DRI ASM and with MACRO-88.
;==============================================================

;Version 7.5 PROM entry points
DEOUT	EQU	03D1H		;print DE in hex on the screen
WARM	EQU	0403H		;warm start: back to Exec
DIO	EQU	0406H		;do disk I/O
MSG	EQU	040CH		;print the string at HL, 0 at the end
ERR	EQU	040FH		;report the error code in DE
DONT	EQU	2D90H		;not zero: no interrupt characters

;5.25" double density controller control area
D5ADDR	EQU	1C00H		;first sector, or disk size
D5UNIT	EQU	1C02H		;drive, 1-3
D5PAGS	EQU	1C03H		;number of pages (sectors)
D5STAT	EQU	1C04H		;command, state or error
D5PSW	EQU	1C05H		;0 = PAGE0, not 0 = PAGE1
PAGE0	EQU	1CFEH		;256 data bytes and a checksum
PAGE1	EQU	1DFFH		;256 data bytes and a checksum

;Controller states
WORKNG	EQU	0CFH		;command taken, next page can go
WSTART	EQU	0F8H		;begin a write
RSTART	EQU	0F9H		;begin a read
PWRITE	EQU	0FBH		;write this page
PREAD	EQU	0FCH		;read the next page
BOOTNG	EQU	0FDH		;controller self test
ERRACK	EQU	0FEH		;host saw the error

SDSECS	EQU	350		;sectors on a single density disk
DDSECS	EQU	1400		;sectors on a double density disk
GROUP	EQU	25		;sectors moved at one time
GRPLEN	EQU	GROUP*256	;bytes in one group
CR	EQU	0DH

	ORG	3200H

START:	LXI	SP,STACK
	LXI	H,HELLO
	CALL	MSG
	CALL	DDRDY		;is the controller ready?
	JC	FAIL
	LXI	H,0		;first sector
	SHLD	LSN

;Get the next group: from the single density disk, or zeros
NEXT:	LHLD	LSN
	LXI	D,-SDSECS	;past the single density disk?
	DAD	D
	JC	ZERO		;y: zeros
	LHLD	LSN		;disk address
	LXI	D,BUF		;memory address
	LXI	B,0101H		;read, unit 1
	MVI	A,GROUP
	CALL	DIO
	JC	FAIL
	JMP	COPY
ZERO:	LXI	H,BUF
	LXI	B,GRPLEN
ZERO1:	MVI	M,0
	INX	H
	DCX	B
	MOV	A,B
	ORA	C
	JNZ	ZERO1

;Write the group, read it back and compare
COPY:	LHLD	LSN
	LXI	D,BUF
	CALL	DDWR
	JC	FAIL
	LHLD	LSN
	LXI	D,BACK
	CALL	DDRD
	JC	FAIL
	LXI	H,BUF
	LXI	D,BACK
	LXI	B,GRPLEN
SAME:	LDAX	D
	CMP	M
	JNZ	DIFF
	INX	H
	INX	D
	DCX	B
	MOV	A,B
	ORA	C
	JNZ	SAME
	LXI	H,DOT		;one dot for each group
	CALL	MSG
	LHLD	LSN		;next group
	LXI	D,GROUP
	DAD	D
	SHLD	LSN
	LXI	D,-DDSECS	;all done?
	DAD	D
	JNC	NEXT		;n: next group
	LXI	H,OK
	CALL	MSG
	JMP	WARM

DIFF:	LXI	H,BAD
	CALL	MSG
	LHLD	LSN
	XCHG
	CALL	DEOUT
	LXI	H,CRMSG
	CALL	MSG
	JMP	WARM

FAIL:	XRA	A		;interrupt characters on again
	STA	DONT
	JMP	ERR		;DE = error code

;--------------------------------------------------------------
;DDRDY: wait for the controller to finish its self test.
;Carry and DE = error code if it is not there or not ready.
;--------------------------------------------------------------
DDRDY:	LXI	B,0FFFFH	;time limit for the self test
DDRDY1:	LDA	D5STAT
	ORA	A		;DONE?
	RZ			;y: ready
	CPI	0FFH		;FFH: empty memory
	JZ	NOCONT
	CPI	BOOTNG		;self test?
	JNZ	AERR		;n: an error from before
	DCX	B
	MOV	A,B
	ORA	C
	JNZ	DDRDY1
NOCONT:	LXI	D,0107H		;0107: no controller
	STC
	RET

;--------------------------------------------------------------
;DDSET: pass disk address HL and GROUP pages of unit 1 to the
;controller. DE = memory address.
;--------------------------------------------------------------
DDSET:	SHLD	D5ADDR
	MVI	A,1
	STA	D5UNIT
	MVI	A,GROUP
	STA	D5PAGS
	STA	LEFT
	MVI	A,0FFH		;no interrupt characters
	STA	DONT
	XRA	A		;the double buffer always
	STA	D5PSW		;..starts with PAGE0
	RET

;--------------------------------------------------------------
;DDWR: write GROUP pages from memory DE to the disk at HL.
;Carry and DE = error code on an error.
;--------------------------------------------------------------
DDWR:	CALL	DDSET
	LXI	H,D5STAT
	MVI	M,WSTART	;send DiskAdd, Unit, Pages
DDWR0:	MOV	A,M
	CPI	WSTART		;wait for the answer
	JZ	DDWR0
	ORA	A		;it must be DONE
	JNZ	AERR
	CALL	FILL		;fill the first page
	LXI	H,D5STAT
	MVI	M,PWRITE	;send the first page
DDWR1:	LXI	H,LEFT		;are we done?
	DCR	M
	JZ	DDWR4		;y: wait out the last page
	CALL	DDWR2		;wait for WORKING
	RC
	LXI	H,D5PSW		;we own PageSwitch now,
	MOV	A,M
	CMA			;..so toggle it
	MOV	M,A
	CALL	FILL		;fill that page
	LXI	H,D5STAT
	MVI	M,PWRITE	;send that page
	JMP	DDWR1
DDWR4:	LDA	D5STAT		;wait for DONE after the last page
	CPI	PWRITE
	JZ	DDWR4
	CPI	WORKNG
	JZ	DDWR4
	ORA	A
	JNZ	AERR		;we must get DONE
	STA	DONT
	RET
DDWR2:	LDA	D5STAT		;wait for the page to be taken
	CPI	PWRITE
	JZ	DDWR2
	CPI	WORKNG
	RZ			;WORKING or DONE are good
	ORA	A
	RZ
	JMP	AERR

;Move the next page from DE to the PageSwitch buffer, with its
;checksum.
FILL:	LDA	D5PSW		;which page buffer?
	ORA	A
	LXI	H,PAGE1
	JNZ	FILL1
	LXI	H,PAGE0
FILL1:	XCHG
	CALL	MOVE		;move [HL] to [DE], B = sum
	XCHG
	MOV	A,B		;the checksum is the complement
	CMA
	MOV	M,A		;..of the sum
	RET

;--------------------------------------------------------------
;DDRD: read GROUP pages from the disk at HL to memory DE.
;Carry and DE = error code on an error.
;--------------------------------------------------------------
DDRD:	CALL	DDSET
	LXI	H,D5STAT
	MVI	M,RSTART	;send DiskAdd, Unit, Pages
DDRD0:	MOV	A,M
	CPI	RSTART		;wait for the answer
	JZ	DDRD0
	ORA	A
	JNZ	AERR		;it must be DONE
	MVI	M,PREAD		;read the first page
	CALL	DDRD2		;wait for the page
	RC
DDRD1:	LXI	H,D5PSW		;toggle PageSwitch
	MOV	A,M
	CMA
	MOV	M,A
	LXI	H,LEFT		;only one page left?
	DCR	M
	JZ	DDRD4		;y: go get it
	MVI	A,PREAD		;start the next read
	STA	D5STAT
	CALL	DDRD2		;wait for WORKING
	RC
	CALL	EMPTY		;move a middle page
	RC
	JMP	DDRD1
DDRD4:	LDA	D5STAT		;wait for DONE for the last page
	CPI	PREAD
	JZ	DDRD4
	CPI	WORKNG
	JZ	DDRD4
	ORA	A
	JNZ	AERR		;we must get DONE
	STA	DONT
	JMP	EMPTY		;move the last page
DDRD2:	LDA	D5STAT		;wait for the page
	CPI	PREAD
	JZ	DDRD2
	CPI	WORKNG
	RZ
	ORA	A
	JNZ	AERR
	RET

;Move a page from the buffer that the controller filled before
;to DE, and check its checksum.
EMPTY:	LDA	D5PSW		;which page buffer?
	ORA	A
	LXI	H,PAGE1
	JZ	EMPTY1		;opposite sense due to read-ahead
	LXI	H,PAGE0
EMPTY1:	CALL	MOVE		;move [HL] to [DE], B = sum
	MOV	A,M		;NOT checksum from the buffer
	CMA
	CMP	B		;must equal the sum of the data
	RZ			;good: carry clear
	LXI	D,0108H		;0108: checksum error
	STC
	RET

;--------------------------------------------------------------
;MOVE: move 256 bytes from [HL] to [DE]. B = 8-bit sum of the
;bytes. HL and DE point past the bytes on exit.
;--------------------------------------------------------------
MOVE:	MVI	B,0		;sum
	MVI	C,0		;256 bytes
MOVE1:	MOV	A,M
	STAX	D
	ADD	B
	MOV	B,A
	INX	H
	INX	D
	DCR	C
	JNZ	MOVE1
	RET

;--------------------------------------------------------------
;AERR: get an error acknowledge from the controller.
;On entry A = error code. On exit DE = 01xx and carry set.
;--------------------------------------------------------------
AERR:	MOV	E,A		;E = error code
	MVI	D,01H		;D = 01
	LXI	H,D5STAT	;controller state
	LXI	B,0FFFFH	;time limit
AERR1:	MOV	A,M		;controller state
	ORA	A		;back to DONE?
	STC			;carry: error
	RZ			;y: return the error
	CPI	0D0H		;controller owns the byte?
	JNC	AERR2		;y: do not touch it
	MVI	M,ERRACK	;n: acknowledge the error
AERR2:	DCX	B		;until the time is up
	MOV	A,B
	ORA	C
	JNZ	AERR1
	STC
	RET

HELLO:	DB	'SD2DD: single density drive 1 to double density drive 1'
	DB	CR,0
DOT:	DB	'.',0
OK:	DB	CR,'Done: 1400 sectors written and checked',CR,0
BAD:	DB	CR,'Read back is not the same in the group at sector ',0
CRMSG:	DB	CR,0

LSN:	DS	2		;first sector of the group
LEFT:	DS	1		;pages left to move
	DS	64		;stack
STACK:
BUF:	DS	GRPLEN		;the group to write
BACK:	DS	GRPLEN		;the group read back

	END	START
