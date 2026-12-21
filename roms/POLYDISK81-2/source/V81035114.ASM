;==============================================================
;PolyMorphic Systems System 88 disk root PROM, version 8.1
;PROM 035114, CPU board ROM 2 socket, 0400H-07FFH
;
;This source was made by disassembling the PROM. The bytes are
;from v81035114.BIN in the "PROMs Ver 8.1" folder on deramp.com.
;It assembles with PolyMorphic's MACRO-88 to the same bytes.
;
;Labels and comments come from two earlier sources where the
;code is the same:
;  The 7.5 disk PROM disassembly by Martin Eberhard, 2016.
;  PROMS82.ASM, Mike Douglas's reconstruction of the 8.2 PROMs,
;  2018.
;Code that is new in 8.1 has new labels and comments.
;
;8.1 has no single density controller code. DIO goes through
;WH9 to the double density driver in PROM 035115. Cold start
;boots from 5.25" drive 1, or from 8" drive 4.
;
;The 7.5 disk PROMs were written by R. T. Martin.
;==============================================================

DIRSCS	EQU	4		;number of directory sectors
CTRLI	EQU	09H		;Control-I
CR	EQU	0DH		;Carriage Return
CTRLW	EQU	17H		;Control-W
KBD	EQU	18H		;Keyboard input port
CTRLY	EQU	19H		;Control-Y
EERR	EQU	40H		;(35)Error code to process
IORET	EQU	0064H		;in PROM 035113
CURSOR	EQU	7FH		;Polymorphic cursor character
DEL	EQU	7FH		;Delete
EIC	EQU	80H		;(36)Exec in control
VERS	EQU	81H		;(Page 34) Firmware version number
SAVE	EQU	011AH		;in PROM 035113
DEOUT	EQU	03D1H		;in PROM 035113
PROM3	EQU	0800H		;in PROM 035115
ERRCSM	EQU	084EH		;in PROM 035115
ERLOOK	EQU	0850H		;in PROM 035115
CKDR	EQU	0856H		;in PROM 035115
DIO	EQU	087AH		;in PROM 035115
CMPHD	EQU	0B81H		;in PROM 035115
POS	EQU	0C0EH		;CURSOR POSITION FOR DSPLY
SRA5	EQU	0C18H		;VI3: KBD INT.
SCEND	EQU	0C1EH		;(98)Video end address
WH0	EQU	0C20H		;CONSOLE IN: INITED TO CALL SYS. KBD
WH1	EQU	0C24H		;CONSOLE OUT: INITED TO CALL DSPLY
WH9	EQU	0C44H		;DIO (DISK I/O) WORMHOLE
STACK	EQU	1000H		;(85)local stack address
OVRLY	EQU	2000H		;(86)2K System Overlay Area
OVENT	EQU	2004H		;(86)Overlay entry point
SBUF1	EQU	2800H		;(87)Directory area
DIRCSM	EQU	SBUF1		;(15)Directory checksum
CBUF	EQU	2C00H		;(63)Command sector buffer
CMND	EQU	2D40H		;(96)64-byte command buffer
KBIP	EQU	2D82H		;(67)kbd input buffer 'put' pointer
KBIG	EQU	2D84H		;(67)kbd input buffer 'get' pointer
KBEX	EQU	2D86H		;(70)addr of kbd postprocessing routine
CMDF	EQU	2D88H		;(32)nz means reading from a command file
CMDD	EQU	2D89H		;(64)Unit number for active command file
CMDP	EQU	2D8AH		;(64)Command file pointer
CMDA	EQU	2D8CH		;(65)Next sector disk address
CMDN	EQU	2D8EH		;(65)remaining sectors in command file
DONT	EQU	2D90H		;(79)nz disables interrupt chrs
SBRK	EQU	2D91H		;(76)^Y Flag
SYSRES	EQU	2D92H		;(88,93)Drive # of the system drive
PVEC	EQU	2D93H		;(76)Address of ^Y processor
UVEC	EQU	2D95H		;(77)Address of user-chr processor
UBRK	EQU	2D97H		;(77)user-chr flag
SCHR	EQU	2D98H		;(78)Front panel mode chr
UCHR	EQU	2D99H		;(78)User-chr
ERROR	EQU	2D9AH		;(104)Error code
LERR	EQU	2D9CH		;(104)Previous error code
NFDIR	EQU	2DA0H		;(94)Drive # of directory in SBUF1
NFCK	EQU	2DA1H		;(94)SBUF1 directory checksum
FDEFDA	EQU	2DA7H		;(95)MUNG1 used for FDE disk address
FDEDNS	EQU	2DA9H		;(95)MUNG2 used for FDE sector count
FDELA	EQU	2DABH		;(95)MUNG3 used for FDE File Load Address
FDESA	EQU	2DADH		;(95)MUNG4 used for FDE start address
OVNM	EQU	2DB6H		;(72)Byte count for OVNAME
OVNAME	EQU	2DB7H		;6-byte overlay name buffer (including OV)
OVHL	EQU	2DBDH		;(72)Save hl for overlay
OVDE	EQU	2DBFH		;(72)Save de for overlay
OVBC	EQU	2DC1H		;(72)Save bc for overlay
OVPSW	EQU	2DC3H		;(72)Save psw for overlay
EFLG1	EQU	2DC9H		;(102)Exec flags

	ORG	0400H
	IDNT	0400H,0400H

;-------------------------------------------------------
;System 88 Jump Table
;System 88 Programmers Guide page numbers in parenthesis
;-------------------------------------------------------
VCOLD:	JMP	COLD		;(115)Initialization
	JMP	WARM		;(115)Warm Start
VDIO:	JMP	WH9		;(122)Do Disk IO, through WH9
	RET			;(121)Halt disk: nothing to do in 8.1
	DB	0,0
	JMP	MSG		;(116)Print 0-terminated string
	JMP	ERR		;(130)Error
	JMP	OVRTO		;(131)Invoke overlay, remember prior overlay
	JMP	GOVER		;(131)Invoke overlay
	JMP	RTN		;(133)Return from overlay
	JMP	KILLI		;(117)Kill type-ahead, abort all commands
	JMP	FLUSH		;(117)Flush type-ahead
	JMP	LOOK		;(26,134)Examine disk file
	JMP	RUNR		;(137)Load disk file into memory
	JMP	R1WE		;(139)Read an input line from the user
	JMP	FOLD		;(118)Convert lowercase to uppercase
	JMP	FLIP		;(118)Swap lowercase and uppercase
	JMP	RLGC		;(121)Get input line from user
	JMP	CKDR		;(11,119)Calculate directory checksum
	JMP	IEXEC		;(140)Load and run Exec overlay

VERLOC:	DB	VERS		;(80)Version number

;===External Subroutine=======================
;Cold-Start Initialization (115)
;=============================================
COLD:	DI
	LXI	SP,STACK	;set up stack

	LXI	H,2000H		;HL->start of system RAM to clear
	MVI	A,2FH		;clear up to 2F00h

CLRRAM:	MVI	M,0		;zero RAM
	INX	H
	CMP	H
	JNZ	CLRRAM		;clear until 2F00h reached
	LXI	H,IORET		;user-chr and ^Y processors do nothing
	SHLD	UVEC		;Address of user-chr processor
	SHLD	PVEC		;Address of ^Y processor
	LXI	H,KBDGET	;console input is the keyboard
	SHLD	WH0+1		;..through WH0
	LXI	H,KBDPPR	;no kbd postprocessing
	SHLD	KBEX		;addr of kbd postprocessing routine

	CALL	FLUSH		;Flush type-ahead buffer
	MVI	A,1AH		;^Z is the front panel mode chr
	STA	SCHR		;Front panel mode chr

	LXI	H,181CH		;mask most of screen
	SHLD	SCEND		;Video end address
	MVI	A,0CH		;form feed: clear the screen
	CALL	WH1		;Print a on console screen
	MVI	A,0CDH		;make WH9 a CALL DIO, RET
	STA	WH9		;CALL opcode
	MVI	A,0C9H		;RET opcode
	STA	WH9+3
	LXI	H,DIO		;disk I/O routine
	SHLD	WH9+1		;address of the CALL

;Find the system drive. Read sector 0 of 5.25" drive 1. If
;there is no 5.25" controller, use 8" drive 4. If drive 1
;is not ready, try drive 4.
	MVI	A,01H		;try 5.25" drive 1 first
	STA	SYSRES		;Drive # of the system drive
	MVI	B,01H		;read
	MOV	C,A		;drive 1
	LXI	H,0		;disk address 0
	LXI	D,0		;memory address 0
	CALL	VDIO		;read A=1 sector
	JNC	WARM		;it worked: boot from drive 1
	LXI	H,0107H		;no 5.25" controller?
	CALL	CMPHD		;compare with the error code
	JZ	BOOT4		;y: boot from 8" drive 4
	LXI	H,0106H		;drive 1 not ready?
	CALL	CMPHD
	JNZ	WARM		;n: other error, boot from drive 1 anyway
	MVI	C,04H		;y: try 8" drive 4
	MVI	B,01H
	LXI	H,0
	LXI	D,0
	CALL	VDIO
	JNC	BOOT4		;it worked: boot from drive 4
	LXI	H,0107H		;no 8" controller?
	CALL	CMPHD
	JZ	WARM		;y: boot from drive 1
BOOT4:	MVI	A,04H		;the system drive is drive 4
	STA	SYSRES		;Drive # of the system drive

;===External Subroutine=======================
;Warm Start (115)
;=============================================
WARM:	LXI	SP,STACK	;Fix stack

	CALL	GOVER		;Invoke overlay
	DB	'Exec'
	JMP	WARM
IEXEC:	CALL	OVRTO
	DB	'Exec'
	JMP	IORET		;restore regs, EI, ret

;===External Subroutine=======================
; Report Error (130)
; On Entry:
;   de = error code
; Exits via WARM
;=============================================
ERR:	CALL	KILLI		;Kill type-ahead and abort command
	LXI	H,EFLG1		;Exec flag bits
	MOV	A,M
	ANI	EERR		;Any pending error codes to process?
	JNZ	PERR		;Y: print error message
	MOV	A,M		;Clear error codes bit
	ORI	EERR		;Set error code bit
	MOV	M,A
	XCHG			;get error code
	SHLD	ERROR		;Stash error code
	JMP	WARM		;Warm start
;
; Print error message with address

PERR:	XCHG
	SHLD	LERR		;Previous error code

	LXI	H,ERRMSG	;Error message
	CALL	MSG
	LHLD	ERROR		;Get error code
	XCHG			;error address into de
	CALL	DEOUT		;Print de in hex on screen
	LXI	H,ERRMS2
	CALL	MSG
HANG:	EI			;hang with interrupts on
	JMP	HANG
ERRMSG:	DB	CR,'(Error ',0	;this goes before the address
ERRMS2:	DB	')',0		;this goes after the address
FLUSH:	DI			;Flush type-ahead buffer
	PUSH	H
	JMP	FLUSH1

;===External Subroutine=======================
;Kill type-ahead and abort commands (117)
;=============================================
KILLI:	LDA	CMDF		;See if command files active
	ORA	A
	JZ	FLUSH		;n: just Flush type-ahead

	XRA	A		;no longer active
	STA	CMDF

	PUSH	H
	LXI	H,CAMSG		;Command abort message
	CALL	MSG
	DI
FLUSH1:	LXI	H,KBDINT
	SHLD	SRA5		;Address of keyboard interrupt routine

	LXI	H,CMND-1
	SHLD	KBIP		;kbd input buffer 'put' pointer
	SHLD	KBIG		;kbd input buffer 'get' pointer
	POP	H

; Fall into KBDPPR to save one byte

;-----------------------------------------
;Default keyboard post-processing routine
;-----------------------------------------
KBDPPR:	RET
CAMSG:	DB	CR,'(Cmdf abort)',0

;----------------------------
;Command abort message string
;----------------------------

;===External Subroutine=======================
; Print 0-terminated string (116)
; On Entry:
;   hl=string address
;=============================================
MSG:	MOV	A,M		;Get string byte
	ORA	A		;Termination?
	RZ			;y: done

	CALL	WH1		;Print a on console screen
	INX	H		;Next
	JMP	MSG

;===External Subroutine========================
;Read an input line from the user (139)
; On Entry:
;   hl = user buffer address
;   de = address of 0-terminated prompt string
;    c = max number of characters
;    b = 0: echo terminating chr
;      = 1: don't echo terminating chr
; On Exit:
;   hl points to last chr in buffer
;   b = length of line read
;==============================================
R1WE:	PUSH	D		;prompt string address
	PUSH	H		;buffer address
	PUSH	B		;chr max and echo control

	XCHG
	CALL	MSG		;print prompt string
	XCHG

	MVI	B,0		;echo terminating character

; Fall into RLGC

;===External Subroutine=======================
;Get input line from the user (121)
; On Entry:
;   hl = user buffer address
;   de = address of 0-terminated prompt string
;    c = max number of characters
;    b = 0: echo terminating chr
;      = 1: don't echo terminating chr
;   de,hl,bc are already pushed onto the stack
;=============================================
RLGC:	CALL	WH0		;Get a character from the user

	CPI	DEL		;delete?
	JZ	DODEL		;y: back up

	CPI	18H		;Clear line?
	JZ	CLRLIN		;Y: Go clear it

	CPI	CTRLW		;control-W?
	JZ	DELNAM		;Delete an entire alphanumeric name

	MOV	M,A		;enqueue character
	INX	H		;bump buffer pointer
	INR	B		;bump character count
	CPI	CR		;end of input?
	JZ	LINEND

	CALL	WH1		;Print a on console screen
	CPI	CTRLI		;control-I?
	JNZ	RLGC1		;n: ordinary chr

;process ^I

	PUSH	H
	LHLD	POS		;Current cursor position
	DCX	H		;back it up
	MVI	M,'?'
	POP	H

RLGC1:	MOV	A,B		;character count
	CMP	C		;max characters already?
	JNZ	RLGC		;n: continue getting user input

;Fall into LINEND

LINEND:	MOV	E,B		;character count
	POP	B
	MOV	A,B		;echo terminating character?
	ORA	A
	DCX	H		;back up and get
	MOV	A,M		;..terminating character		~
	CZ	WH1		;Print it if we should

	MOV	B,E		;character count
	XTHL			;save buffer end, get buffer start

;Fall into HDRET

; Restore hl and de, and return with ints enabled

HDRET:	EI
	POP	H		;hl=buffer end
	POP	D		;restore de
	RET			;done with input

; handle delete character and carry on
DODEL:	CALL	DELETE		;Delete chr and backup
	JMP	RLGC

;---Subroutine------------
; Delete from input buffer
; and back up the cursor
;-------------------------
DELETE:	MOV	A,B		;character count
	ORA	A		;anything to delete?
	RZ			;n: done

	DCR	B		;one less chr
	DCX	H		;backup
	MOV	A,M		;what was there?
	CPI	9		;can back up over ^I
	JZ	BACKUP

	CPI	' '		;any other control character?
	RC			;y: can't back over it

BACKUP:	PUSH	H

BUCURS:	MVI	A,CURSOR	;cursor character
	CALL	WH1		;Print cursor on console screen

	LHLD	POS		;Cursor position
	MOV	A,L		;at beginning of line?
	ANI	3FH		;64-chr lines...
	JZ	BUDONE		;y: can't back up

	DCX	H		;back cursor up
	MOV	A,M		;look at what was there
	CPI	CURSOR		;was it a cursor?
	JZ	BUCURS		;Y: replace cursor

BUDONE:	POP	H
	RET

;---Subroutine----------------
;Clear a line on the screen
; On Entry:
;    b = line character count
; On Exit:
;    b = 0
;-----------------------------
CLRLIN:	MOV	A,B		;character count
	ORA	A		;any chrs left?
	JZ	RLGC		;n: continue getting user input
	CALL	DELETE
	JMP	CLRLIN

;---Subroutine---------------------
;Delete an entire alphanumeric name
;----------------------------------
DELNAM:	CALL	DELETE		;back up one chr
	MOV	A,B		;any characters left to delete?
	ORA	A
	JZ	RLGC		;n: continue getting user input

	DCX	H		;look at new ending chr
	MOV	A,M
	INX	H
	CPI	'0'		;below 0?
	JC	RLGC		;y: continue getting user input

	CPI	'9'+1		;number
	JC	DELNAM		;y: delete it

	ANI	5FH		;Convert to uppercase
	CPI	'A'		;gap character?
	JC	RLGC		;y: continue getting user input

	CPI	'Z'+1		;Apha character?
	JC	DELNAM		;y:delete it
	JMP	RLGC

;===External Subroutine=============================
;Convert lowercase to uppercase and vice versa (118)
; On Entry:
;   a = character
; On Exit:
;   a = character with inverted case
;===================================================
FLIP:	CPI	'A'		;is it a letter?
	RC			;N: done

	CPI	'Z'+1		;Uppercase letter?
	JM	FCASE		;Y: go flip it

;===External Subroutine=============================
;Convert lowercase to uppecase (118)
; On Entry:
;   a = character
; On Exit:
;   a = uppercase character
;===================================================
FOLD:	CPI	'a'		;lowercase letter?
	RC			;N: done

	CPI	'z'+1		;beyond lowercase?
	RNC			;y: done

FCASE:	XRI	20H		;Toggle case bit
	RET

;-----------------------------------------
;Got a control-Y. Handle it unless blocked
;-----------------------------------------
PCTRLY:	LDA	EFLG1		;Exec flag bits
	ANI	EIC		;Are interrupt characters blocked?
	JNZ	IORET		;y: restore regs, EI, ret

	INR	A		;a=1
	STA	SBRK		;set ^Y Flag
	LHLD	PVEC		;Address of ^Y processor

;Fall into INTCHR

;---------------------------------------
;Handle a keyboard interrupt chr, unless
;DONT flag blocks them
; On Entry:
;   hl = address of handler
;---------------------------------------
INTCHR:	LDA	DONT		;nz disables interrupt chrs
	ORA	A		;disabled?
	JNZ	IORET		;y: restore regs and return

	CALL	KILLI		;Kill type-ahead and abort command
	PCHL			;go to int chr processor

;------------------------------------------
; Got a user-chr. Handle it unless blocked.
;------------------------------------------
DOUCHR:	LHLD	UVEC		;Address of user-chr processor
	STA	UBRK		;user-chr flag
	JMP	INTCHR
DOFP:	LXI	H,SAVE		;Front panel entry point
	JMP	INTCHR		;go to front panel mode if possible

;===ISR===============================
;Keyboard Interrupt Service Routine
; All registers already saved on stack
;=====================================
KBDINT:	IN	KBD		;Get keyboard chr
	ORA	A		;Anything there?
	JZ	IORET		;n: restore regs, EI, ret

	CPI	CTRLY		;Control-Y?
	JZ	PCTRLY

	MOV	B,A
	LDA	SCHR		;Is this the front panel mode chr?
	CMP	B
	JZ	DOFP		;y: go to front panel if possible

	LDA	UCHR		;user-chr
	CMP	B
	JZ	DOUCHR

	LHLD	KBIP		;kbd input buffer 'put' pointer
	MOV	M,B		;enqueue character
	DCR	L		;bump pointer
	MVI	A,0FFH		;check for wrap the dumb way
	CMP	L
	JNZ	KBWRAP		;need to wrap around?
	MVI	L,3FH		;wrap to top

KBWRAP:	LDA	KBIG		;kbd input buffer 'get' pointer
	CMP	L		;0648  bd		=
	JZ	IORET		;restore regs and return

	SHLD	KBIP		;kbd input buffer 'put' pointer
	JMP	IORET		;restore regs and return

;-----------------------------------------
;Wait for interrupt before looking for
;more keyboard or command file characters.
;(If reading form a command file instead
;of the keyboard, then the disk controller
;will interrupt us here.)
;-----------------------------------------
CMDWAT:	POP	H		;chuck return address?
	EI			;ints will wake us up
	HLT			;go to sleep

;------------------------------------------
;Get keyboard character
; Hangs until a kbd chr arrives
; Exits through kbd post processing routine
; On Exit:
;   next kbd chr is in a
;------------------------------------------
KBDGET:	LDA	CMDF		;Reading from a command file?
	ORA	A		;nz means command file
	JNZ	GETCFC		;y: deal with it

	DI
	PUSH	H
	LHLD	KBIG		;kbd input buffer 'get' pointer
	LDA	KBIP		;kbd input buffer 'put' pointer
	CMP	L		;any keyboard chrs waiting?
	JZ	CMDWAT		;n: go wait for one

	MOV	A,M		;get the next kbd chr
	PUSH	PSW		;temp save
	DCR	L		;pump kbd queue pointer
	MVI	A,0FFH		;check for wrap-around
	CMP	L		;..the dumb way
	JNZ	KGWRAP

	MVI	L,3FH		;wrap around

KGWRAP:	SHLD	KBIG		;kbd input buffer 'get' pointer
	POP	PSW		;recover kbd chr
	EI
	LHLD	KBEX		;addr of kbd postprocessing routine
	XTHL			;go post-process the kbd chr
	RET

;-------------------------------------
;Get command file character
;Read from disk into CBUF as necessary
;On Exit:
;   a = chr
;   CMDF = 0 if end of file reached
;-------------------------------------
GETCFC:	PUSH	H

NXTCFC:	LHLD	CMDP		;Command file pointer
	MVI	A,(CBUF/256)+1	;end of sector?
	CMP	H
	JZ	NXTCFS		;Y: next command file sector

	MOV	A,M		;get chr from command file
	INX	H		;bump the command file pointer
	SHLD	CMDP		;and put it back
	ORA	A		;end-of-line marker?
	JZ	NXTCFC		;y: next command file character

	POP	H
	RET			;got a character

;Get another command file sector, if any are left

NXTCFS:	LHLD	CMDN		;remaining sectors in command file
	MOV	A,H		;done yet?
	ORA	A
	JNZ	CMDSEC		;dumb compare
	ORA	L
	JNZ	CMDSEC

	STA	CMDF		;a=0: End of command file
	JMP	CMDWAT		;Wait for another kbd chr

;Read a command-file sector into CBUF

CMDSEC:	DCX	H		;one fewer command file sectors
	SHLD	CMDN		;remaining sectors in command file

	LXI	H,CBUF		;Command sector buffer
	SHLD	CMDP		;Command file pointer

	PUSH	D
	XCHG

	LHLD	CMDA		;Next sector disk address
	INX	H		;bump it
	SHLD	CMDA		;..and put it back
	DCX	H		;unbump

	PUSH	B

	MVI	B,1		;Read command
	LDA	CMDD		;Drive number for active command file
	MOV	C,A		;Unit number
	MVI	A,1		;read 1 sector
	CALL	VDIO		;call DIO through vector

	POP	B
	JC	ERR		;error if carry set
	POP	D
	JMP	CMDWAT

;---Subroutine----------------------------
;Save all registers in fixed RAM locations
; Trashes all regs
;-----------------------------------------
SAVALL:	DI
	SHLD	OVHL

	XCHG
	SHLD	OVDE

	PUSH	B
	PUSH	PSW
	POP	H
	SHLD	OVPSW

	POP	H
	SHLD	OVBC
	RET

;===External Subroutine=========================
;Invoke overlay, remembering prior overlay (131)
;===============================================
OVRTO:	CALL	SAVALL		;Save all registers

	POP	D		;our return address
	LXI	H,4		;New return address is just
	DAD	D		;..past 4-byte overlay name
	PUSH	H

	LHLD	OVRLY		;1st 2 bytes of overlay name
	PUSH	H
	LHLD	OVRLY+2		;2nd 2 bytes of overlay name
	PUSH	H
	LXI	H,RTN		;create return address for overlay
	PUSH	H

;Fall into DOVRLY

;--------------
;Invoke Overlay
;--------------
DOVRLY:	LXI	H,OVENT		;Overlay entry point
	PUSH	H

;Copy requested overlay name into the overlay name buffer

	LXI	H,OVNAME	;Overlay name buffer
	MVI	C,4		;overlay names are 4 bytes

CPYOLN:	LDAX	D		;requested overlay name
	MOV	M,A		;overlay name buffer
	INX	D
	INX	H
	DCR	C
	JNZ	CPYOLN

;Fall into FNDOVL

;---------------------
;Find an overlay file
;---------------------
FNDOVL:	LXI	H,EFLG1		;Exec flag bits
	MOV	A,M
	ORI	EIC		;dumb way
	XRI	EIC		;..to clear exec-in-control bit
	MOV	M,A

;Hunt for requested overlay on disk

	LXI	H,OVRLY		;Current file name
	LXI	D,OVNAME	;Overlay name buffer
	MVI	C,4		;4-byte overlay names

NHUNT:	LDAX	D		;compare requested name byte
	CMP	M		;..to file name byte
	JNZ	GETNAM		;mismatch: go get the next file name
	INX	D
	INX	H
	DCR	C		;All bytes checked?
	JNZ	NHUNT		;n: check another

;Fall into RSTRAL to restore all registers

;---Subroutine------------
; Restore saved regsisters
;-------------------------
RSTRAL:	LHLD	OVDE		;recover saved de
	XCHG			;and put it back
	LHLD	OVPSW		;recover saved psw
	PUSH	H		;on the stack for a sec
	LHLD	OVBC		;recover saved bc
	PUSH	H		;also on the stack
	LHLD	OVHL		;recover saved hl
	POP	B		;restore bc
	POP	PSW		;restore psw
	RET

;---Subroutine--------------------
;Read a 4-byte file name from disk
;---------------------------------
; Set up file control block

GETNAM:	LXI	H,'O'+'V'*256	;'OV' extension
	SHLD	OVNAME+4
	LXI	H,OVNM		;Overlay name
	MVI	M,4		;Read just 4 bytes
	LDA	SYSRES		;Drive # of the system drive
	CALL	RUNR		;Load disk file into memory
	JNC	RSTRAL

	MOV	A,E		;A=lsb of error code
	STA	2000H		;Store at 2000h (not sure why)
	JMP	ERR		;Report the error
RUNR:	PUSH	PSW
	CALL	LOOK
	POP	B		;drive number into b
	RC			;done if error

	PUSH	B		;save drive number
	LDAX	D		;FDE flag byte
	ANI	1FH		;get name length
	ADI	3		;plus the extension plus flags
	MVI	H,0		;16-bit add
	MOV	L,A
	DAD	D		;hl= address of pointer to FDA
				;(starting disk address)
	LXI	D,FDEFDA	;Start of MUNG scratch area

;Copy 8 bytes from the disk FDE header to scratch area:
;  FDA (Starting disk address)
;  DNS (File sector count)
;  LA  (File load address)
;  SA  (File start address)
;
; hl = address of these FDE bytes
; de = FDEFDA (scratch area) destination

	MVI	C,8

COPHDR:	MOV	A,M
	STAX	D
	INX	H
	INX	D
	DCR	C
	JNZ	COPHDR

	LHLD	FDELA		;File load address
	MOV	A,H		;is load address 0?
	ORA	L
	JNZ	DREAD		;Go read file

;------------------------------------------
;Exec Error exit: can't run file (203)
;(the file load at 0 would overwrite PROMs)
;------------------------------------------
	LXI	D,0201H		;Exec Error code
	POP	PSW		;unit number
	STC			;Carry to indicate error
	RET

;-----------------------------
;Read File
; On Entry:
;   de = memory address
;   FDEFDA = disk address
;   FDEDNS = sector count
;   top-of-stack = unit number
; On Exit:
;   hl = start address
;-----------------------------
DREAD:	POP	PSW		;Unit number and extension flag
	ANI	7		;Get just the unit number

	XCHG			;memory address to de
	LHLD	FDESA		;FDE Start Address
	PUSH	H		;remember start address
	MOV	C,A		;Unit number to c
	LHLD	FDEFDA		;disk address
	MVI	B,1		;Read command
	LDA	FDEDNS		;Sector count
	CALL	VDIO		;Enter DIO through vector

	POP	H		;start address
	RET

;===External Subroutine======================
;Invoke overlay (46)
;============================================
GOVER:	CALL	SAVALL		;Save all registers
	POP	D		;address of overlay
	LXI	H,4		;Entry point is 4 bytes in
	DAD	D
	PUSH	H		;put entry point on stack
	JMP	DOVRLY		;Invoke overlay
RTN:	CALL	SAVALL

	POP	H		;Restore overlay name
	SHLD	OVNAME+2	;2nd 2 characters
	POP	H
	SHLD	OVNAME		;1st 2 characters
	JMP	FNDOVL		;Go find an overlay

;===External Subroutine=============================
;Examine disk file (134)
; On Entry:
;   hl = address of lookup block
;        (1 byte name length, followed by file name)
;   a = unit number (1-15)
;       msb set means don't check extension
; On Exit:
;   de = FDE directory address
;   de = error code, if carry is set
; hl unchanged
;===================================================
LOOK:	PUSH	H		;Lookup block address
	PUSH	PSW		;drive number & flag
	ANI	7		;just the unit number
	MOV	C,A		;..in c
	LDA	NFDIR		;Drive # of directory in SBUF1
	CMP	C		;Same drive?
	JZ	LOOKSM		;y: go there

;new drive: invalidate the old one, and read the new directory

	LXI	H,0		;invalidate drive
	XRA	A
	STA	NFDIR		;Unit # of directory in SBUF1
	LXI	D,SBUF1		;Directory area
	MVI	B,1		;Read command

	MVI	A,DIRSCS	;Read all directory sectors
	CALL	VDIO		;Do disk I/O
	JC	ERLOOK

LOOKSM:	XRA	A		;no longer active
	STA	NFDIR		;Unit # of directory in SBUF1
	CALL	CKDR		;Calculate directory checksum in a

	LXI	H,DIRCSM	;Directory checksum
	CMP	M		;Checksum matches?
	JNZ	ERRCSM		;N: Error exit

	STA	NFCK		;SBUF1 directory checksum
	POP	PSW		;recover unit number
	PUSH	PSW		;..and put it back
	ANI	7		;strip off extension flag
	STA	NFDIR		;Drive # of directory in SBUF1
	JMP	PROM3
	DB	0		;not used
	DB	0AFH		;makes the sum of the PROM FFH

	END
