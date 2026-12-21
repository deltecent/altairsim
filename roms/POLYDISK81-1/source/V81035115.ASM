;==============================================================
;PolyMorphic Systems System 88 disk root PROM, version 8.1
;PROM 035115, CPU board ROM 1 socket, 0800H-0BFFH
;
;This source was made by disassembling the PROM. The bytes are
;from v81035115.BIN in the "PROMs Ver 8.1" folder on deramp.com.
;It assembles with PolyMorphic's MACRO-88 to the same bytes.
;
;Labels and comments come from three earlier sources:
;  The 7.5 disk PROM disassembly by Martin Eberhard, 2016.
;  PROMS82.ASM, Mike Douglas's reconstruction of the 8.2 PROMs,
;  2018, for the 8" controller code.
;  PolyMorphic's own disk driver, doesio (1979-81), for the
;  names in the 5.25" controller code.
;
;DIO drives two double density controllers:
;  drives 1-3: the 5.25" controller, control area 1C00H-1EFFH
;  drives 4-7: the 8" controller, control area 1FE0H-1FEFH
;             and data area 1000H-17FFH
;==============================================================

DIRSCS	EQU	4		;number of directory sectors
WORKNG	EQU	0CFH		;5.25" status: command taken, next page can go
WSTART	EQU	0F8H		;5.25" status: begin a write
RSTART	EQU	0F9H		;5.25" status: begin a read
PSIZE	EQU	0FAH		;5.25" status: measure the disk
PWRITE	EQU	0FBH		;5.25" status: write this page
PREAD	EQU	0FCH		;5.25" status: read the next page
BOOTNG	EQU	0FDH		;5.25" status: controller self test
ERRACK	EQU	0FEH		;5.25" status: host saw the error
MSSIZE	EQU	77*32		;sectors on one side of an 8" disk
DDMEM	EQU	0C49H		;memory address of a 5.25" transfer
DDLEFT	EQU	0C4BH		;pages of a 5.25" transfer left to move
DDCMD	EQU	0C4CH		;Dio command of a 5.25" transfer
DDBUFF	EQU	1000H		;8" controller: data area
D5ADDR	EQU	1C00H		;5.25" controller: first sector, or disk size
D5UNIT	EQU	1C02H		;5.25" controller: drive, 1-3
D5PAGS	EQU	1C03H		;5.25" controller: number of pages (sectors)
D5STAT	EQU	1C04H		;5.25" controller: command, state or error
D5PSW	EQU	1C05H		;5.25" controller: 0 = PAGE0, not 0 = PAGE1
PAGE0	EQU	1CFEH		;5.25": 256 data bytes and a checksum
PAGE1	EQU	1DFFH		;5.25": 256 data bytes and a checksum
DISKADD	EQU	1FE0H		;8" controller: first sector (disk address)
MEMADD	EQU	1FE2H		;8" controller: address in the data area
UNIT	EQU	1FE4H		;8" controller: drive, 4-7
SECTS	EQU	1FE5H		;8" controller: number of sectors, 1-8
COMMAND	EQU	1FE6H		;8" controller: command
STATUS	EQU	1FE7H		;8": FFH = start or busy, else result
DTYPE	EQU	1FEEH		;8" controller: 40H = one side, 00H = two sides
DDTEST	EQU	1FEFH		;8": free byte, used to find the board
SBUF1	EQU	2800H		;(87)Directory area
FDELST	EQU	280FH		;(15)Start of FDE list
DONT	EQU	2D90H		;(79)nz disables interrupt chrs

	ORG	0800H
	IDNT	0800H,0800H

PROM3:	LXI	D,FDELST	;Start of FDE list in directory

;Hunt through directory for our desired file
; On Entry:
;   de = pointer to FDE list

FHUNT:	POP	PSW		;Unit number
	POP	H		;get lookup block address
	PUSH	H		;..and put it back
	PUSH	PSW		;save unit number

	LDAX	D		;Get FDE flag byte
	ORA	A		;Empty entry = end of list?
	JZ	NOFILE		;y: error, file not found
	JP	NOTDEL

;Skip deleted entry

	ANI	1FH		;get length of file name alone
	MOV	B,A		;b=name length
	JMP	FDESKP

NOTDEL:	ANI	1FH		;length of file name
	MOV	B,A		;b=file name length
	MOV	A,M		;file name length from lookup block
	ANI	1FH		;just the length
	CMP	B		;same length?
	JZ	CMPNAM		;y: go check the name

;Skip to next entry

FDESKP:	MOV	A,B		;file name length
	ADI	0BH		;plus the subsequent bytes
	MVI	H,0		;16-bit add
	MOV	L,A
	DAD	D
	XCHG			;next FDE addess into de
	JMP	FHUNT		;try the next FDE

;Compare the file name
; On Entry:
;    a=file name length
;   de points to the FDE's flag byte

CMPNAM:	MOV	C,A		;c counts chrs
	POP	PSW		;the drive number also has
	PUSH	PSW		;..the extension-check bit
	PUSH	D		;remember beginning of FDE
	ANI	80H		;bit 7 is extension-check bit
	JNZ	NOEXTC		;Check the extension too?

	INR	C		;2 more bytes to check
	INR	C		;since extensions are 2 bytes

NOEXTC:	INX	H		;next lookup block name byte
	INX	D		;next FDE name byte
	LDAX	D		;get FDE name byte
	CMP	M		;compare to lookup block name byte
	JNZ	NOMTCH		;nomatch: stop looking
	DCR	C
	JNZ	NOEXTC

;Matching name found

	POP	D		;begining of FDE
	POP	PSW		;unit number
	POP	H		;lookup block address
	ORA	A		;clear carry for success
	RET			;exit subroutine

;Name does not match. Try the next one

NOMTCH:	POP	D		;recover beginnig of FDE
	JMP	FDESKP		;and go skip over this FDE
NOFILE:	MVI	E,00H		;e=0: no error code (not found)
	JMP	ERLOOK

;-----------------------------------------
;Checksum error in directory during Look:
;Directory destroyed (207)
; Error code  = 03FFh
;-----------------------------------------
ERRCSM:	MVI	E,0FFH		;FF error code means checksum error

;------------------------
; Exec Error Exit (207)
; e = error code low byte
;------------------------
ERLOOK:	MVI	D,03H		;Look error code high byte
	POP	PSW
	POP	H
	STC			;Carry indicates error
	RET

;===External Subroutine======================
; Calculate directory checksum (119)
; On Entry:
;    4 directory sectors are in SBUF1
; On Exit:
;   a=checksum
;============================================
CKDR:	PUSH	H
	PUSH	D
	LXI	H,SBUF1+1	;Skip checksum byte
	XRA	A		;initial checksum

CKDLUP:	ADD	M		;add next byte to checksum
	INX	H		;next address
	MOV	D,A		;temp save checksum
	MOV	A,H		;checked all bytes?
	CPI	(SBUF1/256)+DIRSCS	;buffer ends at end of page
	MOV	A,D		;restore checksum
	JNZ	CKDLUP		;n: loop for more

	POP	D
	POP	H
	RET
	DB	0FBH,0C5H,0F5H,06H,8FH,05H,0C2H,6EH
	DB	08H,3DH,0C2H,6CH,08H,0F1H,0C1H

;===External Subroutine=======================
;Perform Disk IO (122)
;On Entry:
; de = memory address
; hl = disk address
; b = disk command:
;    0 = write
;    1 = read
;    2 = initialize disk (8" controller only)
;    3 = cache read (read)
;    4 = run the code at 1000H (8" controller only)
;    5 = size
; c = unit number (1-3 = 5.25", 4-7 = 8")
; a = number of sectors
;On Exit:
; hl = disk size if b=5
; de = error code, if carry set
; carry set if error
;=============================================
	DB	0F3H
	RET

;===External Subroutine======================
;Perform Disk IO (122)
;On Entry:
; de = memory address
; hl = disk address
; b = disk command:
;    0 = write
;    1 = read
;    2 = initialize disk (DD controller only)
;    5 = size
; c = unit number (1-7)
; a = number of sectors
;On Exit:
;  e = error code
; hl = disk size if b=5
; de = error code, if carry set
; carry set if error
;============================================
DIO:	PUSH	PSW		;save number of sectors
	MOV	A,C		;A=drive number
	CPI	4		;drives 4-7 are 8" drives
	JC	DIO5		;drives 1-3 are 5.25" drives
	PUSH	B		;save command and unit
	LXI	B,0D6D8H	;time limit for the 8" board
MSWAIT:	LDA	STATUS		;is the controller ready?
	ORA	A
	JZ	MSREDY		;y: go
	CPI	0FFH		;busy?
	JNZ	POPER2		;n: an error code, return it
	MVI	A,06H		;wait a short time
MSDLY:	DCR	A
	JNZ	MSDLY
	DCX	B
	MOV	A,B
	ORA	C
	JNZ	MSWAIT		;try again until the time is up
	POP	B		;time is up: no 8" controller
	LXI	D,0107H		;0107: no controller
	POP	PSW
	STC
	RET			;error return
MSREDY:	POP	B		;command and unit
	MOV	A,C		;drive number
	STA	UNIT
	MOV	A,B		;I/O command
	STA	COMMAND
	CPI	02H		;INITIALIZE COMMAND?
	JZ	DOCMD		;YES, GO EXECUTE A COMMAND
	CPI	04H		;EXECUTE 1000H BUFFER COMMAND?
	JZ	DOCMD		;YES, GO EXECUTE A COMMAND
	CPI	05H		;DISK SIZE COMMAND?
	JZ	DDSKSZ		;YES, DO DISK SIZE
	SHLD	DISKADD		;SET DISK ADDRESS
	POP	PSW		;A=NUMBER OF SECTORS TO TRANSFER
	PUSH	PSW
	ORA	A		;ZERO SECTORS SPECIFIED?
	MVI	A,01H		;BAD DIO PARAMETER ERROR
	JZ	POPERR		;EXIT WITH ERROR
	POP	PSW		;A=NUMBER OF SECTORS TO TRANSFER

;TRANSFER IN BLOCKS OF 8 SECTORS UNTIL ALL SECTORS TRANSFERRED
XFERLP:	CPI	09H		;MORE THAN 8 SECTORS LEFT TO TRANSFER?
	JNC	XFER8		;YES, SO TRANSFER A BLOCK OF 8 SECTORS
	CALL	DOXFER		;DO DISK TRANSFER OF 1-8 SECTORS
	JNZ	DIOERR		;EXIT IF ERROR
	ORA	A		;ELSE CLEAR CARRY FOR NO ERROR
	RET
XFER8:	SUI	08H		;SUBTRACT ANOTHER 8 SECTORS FROM TOTAL
	PUSH	PSW		;SAVE COUNT OF SECTORS LEFT ON STACK
	MVI	A,08H		;TRANSFERRING 8 SECTORS
	CALL	DOXFER		;DO THE DISK TRANSFER
	JNZ	POPERR		;EXIT IF ERROR
	LXI	B,8		;INCREMENT DISKADD BY 8 SECTORS
	LHLD	DISKADD
	DAD	B
	SHLD	DISKADD
	POP	PSW		;A=NUMBER OF SECTORS LEFT
	JMP	XFERLP		;REPEAT UNTIL ALL SECTORS DONE

;EXECUTE A COMMAND (NO DATA TRANSFER)
DOCMD:	CALL	EXWAIT		;EXECUTE CMD AND WAIT FOR COMPLETION
	JNZ	POPERR		;EXIT IF ERROR
	POP	PSW		;CLEAN UP STACK
	STC			;CLEAR CARRY FOR NO ERROR (STC, CMC)
	CMC
	RET

;EXECUTE A DATA TRANSFER OPERATION
DOXFER:	STA	SECTS		;SPECIFY NUMBER OF SECTORS TO TRANSFER
	MOV	B,A		;B=SECTORS
	XRA	A
	MOV	C,A		;BC=256*SECTORS
	LDA	COMMAND		;READ OR WRITE?
	CPI	03H		;cache read?
	JZ	DSKRD		;y: read
	CPI	01H		;read?
	JNZ	DSKWRT		;n: write
DSKRD:	CALL	EXWAIT		;EXECUTE READ AND WAIT FOR COMPLETION
	RNZ			;EXIT IF READ FAILED
	LXI	H,DDBUFF	;HL->DD CONTROLLER TRANSFER BUFFER
	JMP	CMOVE		;MOVE TO THE USER BUFFER, RETURN
DSKWRT:	XCHG			;HL->USER BUFFER
	LXI	D,DDBUFF	;DE->DD CONTROLLER TRANSFER BUFFER
	CALL	CMOVE		;MOVE FROM USER BUFFER TO DDBUFF
	XCHG			;DE->NEXT BYTE IN USER BUFFER

;EXECUTE DISK I/O: VERIFY CONTROLLER IS READY, SET TRANSFER ADDRESS,
;START TRANSFER, WAIT FOR I/O TO COMPLETE.
EXWAIT:	LXI	H,STATUS	;HL->DD FDC STATUS
	MOV	A,M		;A=STATUS FROM DD FDC
	ORA	A
	JNZ	DIOEXS		;NOT READY, EXIT WITH STATUS
	PUSH	H		;SET TRANSFER BUFFER TO 1000H
	LXI	H,DDBUFF
	SHLD	MEMADD
	POP	H
	MVI	A,0FFH		;DON'T ALLOW CTRL-Z TO INTERRUPT
	STA	DONT
	MOV	M,A		;SET STATUS TO 0FFH START I/O
WAITDD:	MVI	A,40H		;A=INNER LOOP COUNT
WTLOOP:	EI			;interrupts on while we wait
	DCR	A
	JNZ	WTLOOP
	MOV	A,M		;WAIT FOR DD READY FLAG <> FF
	CPI	0FFH
	JZ	WAITDD		;KEEP WAITING
	PUSH	PSW		;SAVE STATUS FROM CONTROLLER

	XRA	A		;ALLOW CTRL-Z TO INTERRUPT
	STA	DONT		;0 enables interrupt chrs
	POP	PSW		;RESTORE STATUS VALUE
	ORA	A		;TEST FOR ZERO STATUS
DIOEXS:	MVI	M,00H		;controller is idle again
	RET
POPER2:	POP	B		;CLEAN UP STACK
POPERR:	POP	H
DIOERR:	MOV	E,A		;E=LSB OF ERROR CODE
	MVI	D,01H		;D=MSB OF ERROR CODE
	STC			;FLAG ERROR BY SETTING CARRY
	RET

;8" disk size: read one sector at the address DDTEST, which no
;disk has. The board selects the drive and sets DTYPE.
DDSKSZ:	POP	H		;toss number of sectors
	MVI	A,01H		;READ one sector
	STA	SECTS
	STA	COMMAND
	LXI	H,DDTEST	;disk address the cache cannot hold:
	SHLD	DISKADD		;..the board selects the drive only
	CALL	EXWAIT		;errors do not matter here
	LDA	DTYPE		;one side or two?
	ANI	40H
	LXI	H,MSSIZE	;one side
	RNZ			;return size in HL, carry clear
	DAD	H		;two sides: double it
	RET

;=============================================
;5.25" double density controller (1C00H-1EFFH)
;The names follow PolyMorphic's own driver (DDDio in doesio).
;=============================================
DIO5:	PUSH	B		;save command and unit
	LXI	B,0FFFFH	;time limit for the self test
D5WAIT:	LDA	D5STAT		;controller state
	ORA	A
	JZ	D5OK		;DONE: go
	CPI	BOOTNG		;self test?
	JZ	D5BOOT		;y: wait it out
	CPI	0FFH		;FFH: empty memory
	JZ	D5NONE		;no controller
	PUSH	D
	PUSH	H
	CALL	AERR		;get an error acknowledge
	POP	H
	MOV	A,B		;did AERR time out?
	ORA	C
	JNZ	D5OK1		;n: the controller is ready
	POP	H		;error code stays in DE
	POP	B
	POP	PSW
	STC
	RET
D5BOOT:	DCX	B		;wait BC times
	MOV	A,B
	ORA	C
	JNZ	D5WAIT
D5NONE:	POP	B
	POP	PSW
NOCONT:	LXI	D,0107H		;0107: controller does not exist
	STC
	RET
D5OK1:	POP	D
D5OK:	POP	B
	POP	PSW
	STA	D5PAGS		;number of pages
	LDA	D5STAT		;is the board there?
	INR	A		;FFH is what no memory reads
	JZ	NOCONT
	XCHG			;save memory address
	SHLD	DDMEM
	LXI	H,D5ADDR	;pass disk address to controller
	MOV	M,E
	INX	H
	MOV	M,D
	MOV	A,B		;save Dio command
	STA	DDCMD
	MOV	A,C		;pass drive number to controller
	STA	D5UNIT
	MVI	A,0FFH		;disable interrupt chrs
	STA	DONT
	EI
	CALL	D5CMD
	MVI	A,00H		;enable interrupt chrs
	STA	DONT
	RET

;Do the Dio command
D5CMD:	LDA	DDCMD		;Dio command
	ORA	A
	JZ	D5WR		;0: write
	DCR	A
	JZ	D5RD		;1: read
	DCR	A
	DCR	A
	JZ	D5RD		;3: cache read, same as read
	DCR	A
	DCR	A
	JZ	D5SIZE		;5: disk size
	LXI	D,0101H		;0101: bad parameters
	STC
	RET

;Write one or more pages onto the disk
D5WR:	LHLD	DDMEM		;DE is the moving memory pointer
	XCHG
	LDA	D5PAGS		;pages to move
	STA	DDLEFT
	ORA	A
	RZ			;zero pages is easy
	XRA	A		;the double buffer always
	STA	D5PSW		;..starts with PAGE0
	LXI	H,D5STAT
	MVI	M,WSTART	;send DiskAdd, Unit, Pages
D5WR0:	MOV	A,M
	NOP
	NOP
	CPI	WSTART		;wait for the answer
	JZ	D5WR0
	ORA	A		;it must be DONE
	JNZ	AERR		;n: error
	CALL	D5WR3		;fill the first page
	LXI	H,D5STAT
	MVI	M,PWRITE	;send the first page
D5WR1:	EI
	LXI	H,DDLEFT	;are we done?
	DCR	M
	JZ	D5WR4		;y: wait out the last page
	CALL	D5WR2		;wait for WORKING
	RC
	LXI	H,D5PSW		;we own PageSwitch now,
	MOV	A,M
	CMA			;..so toggle it
	MOV	M,A
	CALL	D5WR3		;fill that page
	LXI	H,D5STAT
	MVI	M,PWRITE	;send that page
	JMP	D5WR1
D5WR4:	LDA	D5STAT		;wait for DONE after the last page
	NOP
	NOP
	CPI	PWRITE
	JZ	D5WR4
	CPI	WORKNG
	JZ	D5WR4
	ORA	A
	JNZ	AERR		;we must get DONE
	RET

;Move the next page to the PageSwitch buffer, with its checksum
D5WR3:	LDA	D5PSW		;which page buffer?
	ORA	A
	LXI	H,PAGE1
	JNZ	D5WR31
	LXI	H,PAGE0
D5WR31:	LXI	B,256		;one page = 256 bytes + checksum
	XCHG
	CALL	CMOVE		;move [HL] to [DE], B = sum
	XCHG
	MOV	A,B		;the checksum is the complement
	CMA
	MOV	M,A		;..of the sum
	RET

;Wait for the last page to be taken
D5WR2:	LDA	D5STAT		;wait for the page to be taken
	NOP
	NOP
	CPI	PWRITE
	JZ	D5WR2
	CPI	WORKNG
	RZ			;WORKING or DONE are good
	ORA	A
	RZ
	JMP	AERR		;an error

;Read one or more pages from the disk
D5RD:	LHLD	DDMEM
	XCHG
	LDA	D5PAGS
	STA	DDLEFT
	ORA	A
	RZ
	XRA	A
	STA	D5PSW
	LXI	H,D5STAT
	MVI	M,RSTART	;send DiskAdd, Unit, Pages
D5RD0:	MOV	A,M
	NOP
	NOP
	CPI	RSTART		;wait for the answer
	JZ	D5RD0
	ORA	A
	JNZ	AERR		;it must be DONE
	MVI	M,PREAD		;read the first page
	CALL	D5RD2		;wait for the page
	RC
D5RD1:	EI
	LXI	H,D5PSW		;toggle PageSwitch
	MOV	A,M
	CMA
	MOV	M,A
	LXI	H,DDLEFT	;only one page left?
	DCR	M
	JZ	D5RD4		;y: go get it
	MVI	A,PREAD		;start the next read
	STA	D5STAT
	CALL	D5RD2		;wait for WORKING
	RC
	CALL	D5RD3		;move a middle page
	RC
	JMP	D5RD1
D5RD4:	LDA	D5STAT		;wait for DONE for the last page
	NOP
	NOP
	CPI	PREAD
	JZ	D5RD4
	CPI	WORKNG
	JZ	D5RD4
	ORA	A
	JNZ	AERR		;we must get DONE

;Move a page from the buffer that the Z80 filled before
D5RD3:	LDA	D5PSW		;which page buffer?
	ORA	A
	LXI	H,PAGE1
	JZ	D5RD31		;opposite sense due to read-ahead
	LXI	H,PAGE0
D5RD31:	LXI	B,256		;one page
	CALL	CMOVE		;move [HL] to [DE], B = sum
	MOV	A,M		;NOT checksum from the buffer
	CMA
	CMP	B		;must equal checksum of data
	RZ			;good: carry clear
	LXI	D,0108H		;0108: internal checksum error
	STC
	RET
D5RD2:	LDA	D5STAT		;wait for the page
	NOP
	NOP
	CPI	PREAD
	JZ	D5RD2
	CPI	WORKNG
	RZ
	ORA	A
	JNZ	AERR
	RET

;Disk size: the size comes back in HL
D5SIZE:	LXI	H,D5STAT
	MVI	A,PSIZE		;measure the disk
	MOV	M,A
D5SZ1:	CMP	M		;wait until the state changes
	XTHL			;a short delay
	XTHL
	JZ	D5SZ1
	MOV	A,M
	ORA	A
	JNZ	AERR
	LXI	H,D5ADDR	;the size is in D5ADDR
	MOV	E,M		;look up routine address
	INX	H
	MOV	D,M		;both bytes
	XCHG			;into hl
	RET

;AERR: get an error acknowledge from the Z80.
;On entry A = error code. On exit DE = 01xx, carry set,
;BC = 0 if the controller did not answer in time.
AERR:	MOV	E,A		;E = error code
	MVI	D,01H		;D = 01
	LXI	H,D5STAT	;controller state
	LXI	B,0FFFFH	;time limit
AERR1:	MOV	A,M		;controller state
	ORA	A		;back to DONE?
	STC			;carry: error
	RZ			;y: return the error
	CPI	0D0H		;Z80 owns the byte?
	JNC	AERR2		;y: do not touch it
	MVI	M,ERRACK	;n: acknowledge the error
AERR2:	NOP			;a short delay
	NOP
	NOP
	DCX	B		;until the time is up
	MOV	A,B
	ORA	C
	JNZ	AERR1
	STC
	RET

;CMOVE: move BC bytes from [HL] to [DE]. B = 8-bit sum of the
;bytes on exit. It moves 4 bytes in each loop for speed.
CMOVE:	MOV	A,C		;bytes left after the groups of 4
	ANI	03H
	PUSH	PSW
	ORA	A		;BC = BC/4
	MOV	A,B
	RAR
	MOV	B,A
	MOV	A,C
	RAR
	MOV	C,A
	ORA	A
	MOV	A,B
	RAR
	MOV	B,A
	PUSH	PSW
	MOV	A,C
	RAR
	MOV	C,A
	MVI	B,00H		;B = 0: the sum
	ORA	A		;any groups of 4 below 256?
	JZ	CMOVE1
	CALL	CMOVE4		;n: move C groups of 4 first
CMOVE1:	POP	PSW		;256 more groups of 4?
	ORA	A
	JZ	CMOVE2
	DCR	A
	PUSH	PSW
	CALL	CMOVE4
	JMP	CMOVE1
CMOVE2:	POP	PSW		;bytes left over
	MOV	C,A
	MOV	A,C
	ORA	A
	RZ
CMOVE3:	MOV	A,M		;move one byte
	STAX	D
	ADD	B		;and add it to the sum
	MOV	B,A
	INX	H
	INX	D
	DCR	C
	JNZ	CMOVE3
	RET
CMOVE4:	MOV	A,M		;move 4 bytes
	STAX	D
	ADD	B
	MOV	B,A
	INX	H
	INX	D
	MOV	A,M
	STAX	D
	ADD	B
	MOV	B,A
	INX	H
	INX	D
	MOV	A,M
	STAX	D
	ADD	B
	MOV	B,A
	INX	H
	INX	D
	MOV	A,M
	STAX	D
	ADD	B
	MOV	B,A
	INX	H
	INX	D
	DCR	C
	JNZ	CMOVE4
	RET

;CMPHD: Z set if HL = DE
CMPHD:	MOV	A,H		;compare HL with DE
	CMP	D
	RNZ
	MOV	A,L
	CMP	E
	RET
;------------------
;End of actual code
;------------------
	DS	109		;not used, zeros
	DB	' R T Martin'	;signature
	DB	25H		;makes the sum of the PROM FFH

	END
