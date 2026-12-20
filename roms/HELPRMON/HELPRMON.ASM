;-------------------------------------------------------------------------
;  HELPRMON.ASM - 1K ROM "helper" monitor for Polymorphic computers
; 
;     This monitor is based on the 2.0C monitor from Vector Graphic.
;     The original version has been updated to perform console I/O 
;     through the Poly's "wormholes" and serial I/O for hex file 
;     transfer through the serial port (printer port).
;
;     The primary purpose of this monitor is to provide additional
;     functionality for the 4.0 Monitor ROM that came with the Poly-88.
;     This includes a memory test, commands to load Intel hex files
;     and to load Polymorphic cassette tape image files through the
;     serial (printer) port.
;
;     In a Poly-88, put this PROM in the 2nd socket at address 400h.
;     It will automatically be detected and handed control by the 4.0
;     Polymorphic monitor ROM upon power up or reset.
;
;     In a Poly-8813, a typical location for this PROM might be in high
;     memory at a location that does not conflict with the video board
;     or a floppy controller. 
;
;  Version     Date	Author
;  -------  ----------	--------------------------------------------------
;    1.0    12/17/2017  Mike Douglas  (Original)
;
;    1.1    12/30/2017  Mike Douglas
;			Enable serial interrupts only when the Hex Load
;			command is requested. Disable serial interrupts
;			after the receive is complete. NOTE: v1.2 changed
;			this to restore the Poly-88 ROM serial ISR instead
;			of disabling serial interrupts.
;
;    1.2    11/20/2026  Mike Douglas
;		      - Allow this code to be the 2nd PROM on the CPU board
;			at 400h.
;		      - The BOOT command (jump to zero) changed to return
;			to the Poly ROM so the computer comes up ready to load
;			from cassette as if this PROM was not present.
;		      - Change the "L" command to load cassette files through
;			the serial (printer) port at 2400 baud. The user inter-
;			face for the load operation is identical to the Poly
;			ROM user interface used to load from cassette after
;			power on or reset. "P" and "B" options function the
;			same as each other because the serial data is already
;			demodulated.
;		      - The JUMP command is now the same as GOTO instead of
;			jumping to Exec (0403h).
;		      - Reformat output from the DUMP command so it does not
;			wrap at the edge of the screen.
;--------------------------------------------------------------------------
;
;	All commands immediately echo a full command name as soon as the 
;	first command letter is typed (e.g., typing "M" immediately
;	displays "MOVE"). This makes it easier to identify commands 
;	without a list of commands present.
;
;	The command processor inserts the space you see between commands
;	and parameters - you do not type them. Once the last character
;	of command (or optional parameters) is entered, the command
;	executes. You do not have to press RETURN.
;
;	The ESC key is pressed to abort input or commands.
;
;	SSSS = start address, or address in general
;	FFFF = finish (end) address
;	CCCC = count (number of bytes)
;       DDDD = destination address
;	DD = byte value
;	PP = I/O port address
;
;  Command Summary:
;
;	B cold boot machine without jumping to this PROM
;	C SSSS FFFF CCCC compare blocks
;	D SSSS FFFF dump in hex and ASCII
;	E SSSS FFFF DDDD exchange block
;	F SSSS FFFF DD DD find two byte sequence
;	G SSSS go to and execute
;	H load Intel hex file
;	I PP input from I/O port
;	J SSSS go to and execute
;	K SSSS FFFF DD fill with "K"onstant
;	L load cassette tape image file through printer port at 2400 baud
;	M SSSS FFFF DDDD move block
;	N non destructive memory test (size RAM)
;	O PP DD output to port
;	P LLLL program memory
;	Q SSSS FFFF compute checksum
;	R non destructive memory test (size RAM)
;	S SSSS FFFF DD search for single byte sequence
;	T SSSS FFFF test memory
;
;-------------------------------------------------------------------------
;
; Memory location equates

	org	0400h		;ROM location
SPTR	equ	0FFEh		;preserve Poly ROM return address at FFFE-FF
				;this is Poly system stack on CPU board
RCVFLAG	equ	SPTR-34h	;serial receive flag
RCVBYTE	equ	SPTR-35h	;serial receive data

; Poly PROM equates

CLEAR	equ	0392h		;clear screen
TAPE	equ	0214h		;PROM cold boot past 2nd PROM test
LCFLD	equ	03A1h		;input char, force upper case
NAMER	equ	02CFh		;get tape file name to load
CONIN	equ	0C20h		;console input wormhole 0
CONOUT	equ	0C24h		;console output wormhole 1
SRA4	equ	0C16h		;serial port interrupt jump vector
KBUFF	equ	0C0Ch		;keyboard buffer and flag (Poly-88)
KBIP	equ	2D82h		;keyboard insert pointer (System-88)
KBIG	equ	2D84h		;keyboard remove pointer (System-88)
SETUP	equ	02ADh		;setup 8251 from table	
IORET	equ	0064h		;exit from interrupt
USRTSR	equ	0054h		;original USART ISR in Poly-88

; Poly serial port equates

SIODR	equ	00h		;8251 data register
SIOCR	equ	01h		;8251 control register
SIORDA	equ	02h		;8251 received data mask
BRGVAL	equ	1Bh		;2400 baud on printer port

; Misc equates

CR	equ	13		;ASCII carriage return
LF	equ	10		;ASCII line feed
CTRLX	equ	24		;ASCII control-x (clears current line)
ESC	equ	27		;ASCII ESCAPE

;---------------------------------------------------------
;  monit - monitor entry point
;---------------------------------------------------------
monit	lxi	sp,SPTR

	call	SETUP		;setup 8251 from following table 
	db	01Fh		;device 1 (printer port), 9600 baud
	db	0AAh		;fake sync character
	db	040h		;reset gets us to mode level
	db	04Eh		;mode async, 8N1, 16x
	db	000h		;command: idle, also end of table

	sta	rcvFlag		;zero means no data present
	ei			;allow console I/O
	call	CLEAR
	call	dspMsg		;display welcome banner
	db	CR,CR,'POLYMON 1.','2'+80h

; start - command processing loop

start	lxi	sp,SPTR		;re-init stack pointer
	lxi	h,start		;RET's go back to start
	push	h

	call	crlf		;display '*' prompt after CR/LF
	mvi	a,'*'
	call	ptcn

	call	getCon		;read command from keyboard
	ani	05FH		;lower case to upper case
	cpi	'B'
	rc			;too small
	cpi	'U'
	rnc			;too large

	lxi	h,cmdTbl+100h-2*'B'	;'B' indexes to start of cmdtbl
	add	a		;2 bytes per entry
	add	l
	mov	l,a

	mov	e,m		;e=lsb of jump address
	inx	h
	mov	d,m		;d=high byte of jump address
	xchg
	pchl			;away we go

; Command Table

cmdTbl	dw	doboot		;B jump to address zero
	dw	compr		;C SSSS FFFF CCCC compare blocks
	dw	disp		;D SSSS FFFF dump in hex
	dw	exchg		;E SSSS FFFF DDDD exchange block
	dw	srch2		;F SSSS FFFF DD DD two byte search
	dw	exec		;G SSSS go to and execute
	dw	hexLoad		;H P load Intel hex file from port
	dw	pinpt		;I PP input from I/O port
	dw	exec		;J jump to Exec warm start entry
	dw	fill		;K SSSS FFFF DD fill RAM with "k"onstant
	dw	ldTape		;L load Byte tape format through printer port 2400 baud
	dw	moveb		;M SSSS FFFF DDDD move block
	dw	ndmt		;N non destructive memory test (RAM size)
	dw	poutp		;O PP DD output to port
	dw	pgm		;P LLLL program memory
	dw	chksum		;Q SSSS FFFF compute checksum
	dw	ndmt		;R RAM top (same as N)
	dw	srch1		;S SSSS FFFF DD search for single byte
	dw	tmem		;T SSSS FFFF test memory

;--------------------------------------------------------------------------
; ldTape (L) - load Byte format tape file through the printer serial
;   port at 2400 baud.
;--------------------------------------------------------------------------
ldTape	lxi	h,USRTSR	;restore serial interrupt server
	shld	SRA4		;  to the Poly ROM
	call	CLEAR		;clear screen (in Poly ROM)
	call	LCFLD		;get a B or P (in Poly ROM)
	mov	c,a		;save the char for later echo
	call	setup		;setup the 8251 (in Poly ROM)
	db	BRGVAL		;select printer board, 2400 baud
	db	0AAh		;dummy SINCH in case USART expects one
	db	040h		;gets us to MODE level
	db	0CEh		;MODE: async, 8N1, 16x clock
	db	000h		;idle command
	jmp	NAMER		;get file name, load "tape" (in Poly ROM)

;--------------------------------------------------------------------------
; exec (G) - execute the program at the address
;--------------------------------------------------------------------------
exec	call	dspMsg
	db	'GOT','O'+80h

	call	ahex		;read address from keyboard
	xchg
	pchl

;--------------------------------------------------------------------------
; doBoot (B) - cold boot machine as if this PROM wasn't present
;--------------------------------------------------------------------------
doBoot	pop	h		;get rid of local return address
	ret			;return to Poly ROM

;--------------------------------------------------------------------------
; chksum (Q) - compute checksum
;--------------------------------------------------------------------------
chksum	call	dspMsg
	db	'CSU','M'+80h

	call	tahex
	mvi	b,0		;start checksum = 0

csloop	mov	a,m		;get data from memory
	add	b		;add to checksum
	mov	b,a
	call	bmp
	jnz	csloop		;repeat loop

	mov	a,b		;a=checksum
	jmp	pt2		;print checksum and exit

;--------------------------------------------------------------------------
; tmem (T) - memory test routine
;--------------------------------------------------------------------------
tmem	call	dspMsg
	db	'TES','T'+80h

	call	tahex		;read addresses
	lxi	b,05A5Ah	;init b,c

cycl	mvi	a,'.'		;display '.' before each cycle
	call	ptcn
	call	rndm
	push	b		;keep all registers
	push	h
	push	d

tlop	mov	a,h		;on stack page?
	cpi	(SPTR shr 8)-1	;compare to msb of stack
	jz	skipWr		;in stack, skip write
	call	rndm
	mov	m,b		;write in memory
skipWr	call	bmp
	jnz	tlop		;repeat loop

	pop	d		
	pop	h		;restore original
	pop	b		;values
	push	h
	push	d

rlop	mov	a,h		;on stack page?
	cpi	(SPTR shr 8)-1	;compare to msb of stack
	jz	skipRd		;in stack, skip the read
	call	rndm		;generate new sequence
	mov	a,m		;read memory
	cmp	b		;compare memory
	cnz	err		;call error routine
skipRd	call	bmp
	jnz	rlop

	pop	d
	pop	h
	call	pause
	jmp	cycl

; rndm - this routine generates random numbers

rndm	mov	a,b		;look at b
	ani	0B4h		;mask bits
	ana	a		;clear carry
	jpe	peve		;jump if even
	stc
peve	mov	a,c		;look at c
	ral			;rotate carry in
	mov	c,a		;restore c
	mov	a,b		;look at b
	ral			;rotate carry in
	mov	b,a		;restore b
	ret			;return with new b,c

;--------------------------------------------------------------------------
; disp (D) - display memory contents
;--------------------------------------------------------------------------
disp	call	dspMsg
	db	'DUM','P'+80h

	call	tahex		;read addresses

dmpLine	push	h		;save address at start of line
	mvi	c,16		;16 locations per line
	call	ptad		;print current address

; dump line in hex

dmpHex	mov	a,m		;a=byte to display
	call	pt2		;display it
	mov	a,c		;put a space every two bytes
	rrc
	cc	spce
	inx	h	
	dcr	c		;decrement line byte count
	jnz	dmpHex		;loop until 16 bytes done

; dump line in ASCII

	pop	h		;hl->start of line
	mvi	c,16		;16 locations per line

dmpAsc	mov	a,m		;a=byte to display
	cpi	7Fh		;test if >= 7Fh
	jnc	dspDot		;non printable, show '.'

	cpi	' '		;displayable character?
	jnc	dspAsc		;yes, go display it

dspDot	mvi	a,'.'		;display '.' instead

dspAsc	call	ptcn		;display the character
	call	bmp		;increment hl, possibly de
	dcr	c		;decrement line byte count
	jnz	dmpAsc		;loop until 16 bytes done

	call	bmp		;done?
	rz			;yes
	dcx	h		;undo extra bump of hl
	jmp	dmpLine		;do another line	

;--------------------------------------------------------------------------
; pgm (P) - program memory
;--------------------------------------------------------------------------
pgm	call	dspMsg
	db	'PG','M'+80h

	call	ahex		;read address
	xchg
	call	crlf
		
pglp	mov	a,m		;read memory
	call	pt2		;print 2 digits
	mvi	a,'-'		;load dash
	call	ptcn		;print dash

crig	call	rdcn		;get user input
	cpi	' '		;space
	jz	con2		;skip if space
	cpi	CR		;skip if CR
	jnz	con1
	call	crlf		;print CR,LF
	jmp	crig		;back for more

con1	xchg			;HL->DE
	lxi	h,0		;get 16 bit zero
	mvi	c,2		;count 2 digits
	call	ahexNr		;convert to hex (no read)
	mov	m,e
con2	inx	h
	jmp	pglp

;--------------------------------------------------------------------------
; fill (K) - fill memory with a constant
;--------------------------------------------------------------------------
fill	call	dspMsg
	db	'FIL','L'+80h

	call	tahex		;read addresses
	push	h		;start addr on stack
	mvi	c,2		;reading 2 digits
	call	ahe0		;input fill byte
	xchg			;byte to write from e to l
	xthl			;hl=start addr, stack=fill byte
	pop	b		;c=fill byte from stack
		
zloop	mov	m,c		;write into memory
	call	bmp		;compare address, increment h
	rz
	jmp	zloop

;--------------------------------------------------------------------------
; moveb (M) - move a block of memory
; exchg (E) - exhange block of memory
;--------------------------------------------------------------------------
moveb	call	dspMsg
	db	'MOV','E'+80h
	xra	a		;a=0 means "move" command
	jmp	doMove

exchg	call	dspMsg
	db	'EXC','H'+80h
				;a returned <> 0 means "exchange" command
		
doMove	mov	b,a		;save move/exchange flag in b
	call	tahex		;read addresses
	push	h
	call	ahex
	xchg
	xthl			;HL->start, DE->end, stack has dest

mloop	mov	c,m		;c=byte from source
	xthl			;hl->destination

	mov	a,b		;move or exchange?
	ora	a
	jz	nexch		;0 means move only

	mov	a,m		;a=from destination
	xthl			;hl->source
	mov	m,a		;move destination to source
	xthl			;hl->destination

nexch	mov	m,c		;move source to destination
	inx	h		;increment destination
	xthl			;hl->source
	call	bmp		;increment source and compare to end
	jnz	mloop

	pop	h		;remove temp pointer from stack
	ret			;and exit

;--------------------------------------------------------------------------
; ndmt (N or R) - non destructive memory test (size RAM)
;--------------------------------------------------------------------------
ndmt	call	dspMsg
	db	'RAMTO','P'+80h

	lxi	h,0BFFh		;RAM starts at C00h

ndlop	inx	h
	mov	a,m		;read from address in hl
	mov	b,a		;save original value in b
	cma			;form and write inverted value
	mov	m,a
	cmp	m		;read and compare
	mov	m,b		;restore original value
	jz	ndlop		;keep going if still RAM

	jmp	err		;display end of RAM

;--------------------------------------------------------------------------
; compr (C) - compare two blocks of memory
;--------------------------------------------------------------------------
compr	call	dspMsg
	db	'COM','P'+80h

	call	tahex		;read addresses
	push	h		;source start on stack
	call	ahex
	xchg			;de=source end, hl=compare start

vmlop	mov	a,m		;a=compare byte
	inx	h
	xthl			;hl->source byte
	cmp	m		;same?
	mov	b,m		;b=source byte
	cnz	err		;display the error
	call	bmp		;increment pointers
	xthl			;hl->compare byte
	jnz	vmlop

	pop	h		;remove temp pointer from stack
	ret			;and exit

;--------------------------------------------------------------------------
; srch1 (S) - search for one byte
; srch2 (F) - search for two bytes
;--------------------------------------------------------------------------
srch1	call	dspMsg
	db	'FIND','1'+80h
	xra	a		;zero flag means one byte search
	jmp	doSrch

srch2	call	dspMsg
	db	'FIND','2'+80h
				;a returned <> 0 means two byte search

doSrch	push	psw		;save 1/2 byte flag on stack
	call	tahex

	push	h		;save h, getting 1st byte to find
	mvi	c,2		;reading 2 hex digits
	call	ahe0		;
	xchg			;h=code, d=f
	mov	b,l		;put code in b
	pop	h		;restore h

	pop	psw		;a=one/two byte flag
	ora	a		;zero true if one byte search
	push	psw
	jz	cont

	push	h		;save h, getting 2nd byte to find
	mvi	c,2
	call	ahe0
	xchg
	mov	c,l
	pop	h

cont	mov	a,m		;read memory
	cmp	b		;compare to code
	jnz	skp		;skip if no compare

	pop	psw		;a=one/two byte flag
	ora	a		;zero true if one byte serach
	push	psw
	jz	obcp

	inx	h		;two byte search
	mov	a,m
	dcx	h
	cmp	c
	jnz	skp

obcp	inx	h
	mov	a,m		;read next byte
	dcx	h		;decr address
	call	err		;print data found

skp	call	bmp		;check if done
	jnz	cont		;back for more
	pop	psw		;remove flag saved on stack
	ret

;--------------------------------------------------------------------------
; poutp (O) - output data to a port
;--------------------------------------------------------------------------
poutp	call	dspMsg
	db	'OU','T'+80h

	mvi	c,2
	call	ahe0		;port number in e

	mvi	c,2
	call	ahe0		;port to l, data in e

	mov	d,l		;d=port
	lxi	h,SPTR-30h	;form OUT nn, RET in memory at h
	mvi	m,RET		;RET opcode
	dcx	h
	mov	m,d		;output port for OUT instruction
	dcx	h
	mvi	m,OUT		;OUT opcode
	mov	a,e
	pchl			;call OUT, RET

;--------------------------------------------------------------------------
; pinpt (I) - input data from a port
;--------------------------------------------------------------------------
pinpt	call	dspMsg
	db	'I','N'+80h

	mvi	c,2
	call	ahe0		;port number to e

	lxi	h,SPTR-30H	;form IN nn, RET in memory at h
	mvi	m,RET		;RET opcode
	dcx	h
	mov	m,e		;input port of IN instruction
	dcx	h
	mvi	m,IN		;IN opcode
	call	SPTR-32H
	jmp	pt2

;---------------------------------------------------------------------
; hexLoad (H) - load intel hex through serial port
;---------------------------------------------------------------------
hexload	lxi	h,serIsr	;HL->serial input ISR
	shld	SRA4		;ensure SRA4 points to our ISR

	mvi	a,26h		;A=enable receive on the UART
	out	SIOCR

	call	dspMsg
	db	'HEXLOA','D'+80h

; rcvLine - receive a hex file line

rcvLine	mvi	c,0		;clear echo character flag

wtMark	call	getChar		;read next character
	sui	':'		;record marker?
	jnz	wtMark		;no, keep looking

; Have start of new record. Save the byte count and load address.
;   The load address is echoed to the screen so the user can
;   see the file load progress.

	mov	d,a		;init checksum in D to zero

	call	inByte		;input two hex digits (byte count)
	mov	a,e		;test for zero byte count
	ora	a
	rz			;count of 0 means end

	mov	b,e		;B = byte count on line

	mvi	a,CTRLX		;clear current line on display
	call	CONOUT
	
	inr	c		;set echo flag for address bytes
	call	inByte		;get MSB of address
	mov	h,e		;H = address MSB
	call	inByte		;get LSB of address
	mov	l,e		;L = address LSB
	dcr	c		;clear echo flag

	call	inByte		;ignore/discard record type

; Receive the data bytes of the record and move to memory

data	call	inByte		;read a data byte (2 hex digits)
	mov	m,e		;store in memory
	inx	h
	dcr	b
	jnz	data

; Validate checksum

	call	inByte		;read and add checksum
	jz	rcvLine		;checksum good, receive next line

	call	dspMsg		;display error message
	db	' ER','R'+80h
	ret			;done

;-----------------------------------------------------------
; inByte - read two ascii hex bytes and return binary
;    value in e. 
;-----------------------------------------------------------
inByte	call	getChar		;get a character
	call	asc2Bin		;ascii hex digit to binary
	add	a		;put in msn, zero lsn
	add	a
	add	a
	add	a
	mov	e,a		;save byte with MSN in E

; 2nd byte (LSN)

	call	getChar		;get a character
	call	asc2Bin		;ascii hex digit to binary
	add	e		;combine msn and lsn
	mov	e,a		;save in e
	add	d		;add character to checksum
	mov	d,a
	ret		

;-------------------------------------------------------------
; asc2Bin - ASCII hex digit to binary conversion. Digit
;    passed in a, returned in a. Errors ignored as checksum
;    will eventually kick this out.
;-------------------------------------------------------------
asc2Bin	sui	'0'		;'0' to 0
	cpi	10		;0-9 ?
	rc

	sui	7		;'A-F' to A-F
	ret

;-------------------------------------------------------------
; getChar - Read a character from the serial port.
;    The character is also echoed to the console port
;    if the echo flag (c) is set (non-zero)
;-------------------------------------------------------------
getChar	call	cntlc		;look for ctrl-c on console

	lda	RCVFLAG		;serial data available ?
	ora	a
	jz	getChar		;no, keep waiting

	xra	a		;set flag to zero (data taken)
	sta	RCVFLAG

	mov	a,c		;echo flag (c) set?
	ora	a
	jz	noEcho		;no echo

	lda	RCVBYTE		;A=byte received
	jmp	ptcn		;display character and exit

noEcho	lda	RCVBYTE		;A=byte received
	ret

;--------------------------------------------------------------------------
; serIsr - Serial port interrupt service routine
;--------------------------------------------------------------------------
serIsr	in	SIOCR		;A=serial status register
	ani	SIORDA		;verify data is present
	jz	IORET		;nothing there, exit (in Poly monitor)

	sta	rcvFlag
	in	SIODR		;A=byte received (no status check is done)
	sta	rcvByte

	jmp	IORET		;exit interrupt (in Poly monitor)


;********************************************************************
;
;  Type conversion, input, output subroutines
;
;********************************************************************

;------------------------------------------------------------
; tahex - read two 16 bit addresses. 1st returned in HL, 2nd in DE
;------------------------------------------------------------
tahex	call	ahex		;get first address param
				;fall into ahex to get 2nd param

;------------------------------------------------------------
; ahex - read up to 4 hex digits to binary, return in de
;------------------------------------------------------------
ahex	mvi	c,4		;count of 4 digits
ahe0	lxi	h,0		;16 bit zero
ahe1	call	rdcn		;read a byte
ahexNr	cpi	'0'
	jc	start		;below '0', abort
	cpi	':'
	cnc	alph
	dad	h
	dad	h
	dad	h
	dad	h
	sui	'0'		;ascii bias
	cpi	10		;digit 0-10
	jc	alf
	sui	7		;alpha bias
alf	add	l
	mov	l,a
	dcr	c
	jnz	ahe1		;keep reading
	xchg			;result in de
				;fall through to print a space
;------------------------------------------------------------
; spce - print a space
; ptcn - print character passed in a
;------------------------------------------------------------
spce	mvi	a,' '		;print a space

ptcn	ani	07Fh		;clear msb
	jmp	CONOUT		;jump through console out wormhole

;------------------------------------------------------------
; alph - verify valid hex digit, abort to command loop if not
;------------------------------------------------------------
alph	cpi	'A'
	jc	start
	ani	05Fh
	cpi	'G'
	jnc	start
	ret

;------------------------------------------------------------
; crlf - print CR/LF (Poly does LF with CR)
;------------------------------------------------------------
crlf	mvi	a,CR
	jmp	ptcn

;------------------------------------------------------------
; err - display the address in hl followed by the value
;    in b, then the value in a.
;------------------------------------------------------------
err	push	psw		;save A
	call	ptad		;print address
	mov	a,b		;print B
	call	pt2
	call	spce
	pop	psw		;print A
pt2	push	psw
	call	binh
	pop	psw
	jmp	binl

;------------------------------------------------------------
; ptad - display the address in h
;------------------------------------------------------------
ptad	call	crlf		;print cr,lf
	call	pause
	mov	a,h		;print
	call	pt2		;ascii
	mov	a,l		;codes
	call	pt2		;for
	call	spce		;address
	ret

;------------------------------------------------------------
; binh - print MSN of byte passed in A
; binl - print LSN of byte passed in A
;------------------------------------------------------------
binh	rar
	rar
	rar
	rar
binl	ani	0Fh		;low 4 bits
	adi	'0'		;ascii bias
	cpi	03Ah		;digit 0-9
	jc	ptcn
	adi	7		;digit A-F
	jmp	ptcn

;------------------------------------------------------------
; dspMsg - display in-line message. String terminated by byte
;      with msbit set.
;------------------------------------------------------------
dspMsg	pop	h		;hl->string to display

dspLoop	mov	a,m		;a=next character to display
	call	ptcn		;display character
	ora	m		;MSB set? (last byte)
	inx	h		;point to next character
	jp	dspLoop		;no, keep looping

	call	spce		;display a trailing space
	pchl			;return past the string

;------------------------------------------------------------
; rdcn - read from console to A with echo to screen
; getCon - read from console to A without echo
;------------------------------------------------------------
rdcn	call	getCon		;get character from console
	cpi	ESC		;ESC confuses smart terminals
	rz			;    so don't echo escape
	jmp	ptcn		;echo onto printer

getCon	call	CONIN		;call console input  wormhole
	ani	07Fh		;strip off msb
	ret

;------------------------------------------------------------
; pause - pause/resume with spacebar. Also look for a ctrl-c
;    or ESC to abort.
;------------------------------------------------------------
pause	call	cntlc		;look for abort or other character
	cpi	' '
	rnz			;return if not space or abort

ploop	call	cntlc		;loop here until space or abort pressed
	cpi	' '
	jnz	ploop
	ret

;------------------------------------------------------------
; cntlc - see if a character has been typed. If not, return
;   zero true. If ctrl-c or ESC typed, abort and return to 
;   the command loop. Otherwise, return the character typed.
;------------------------------------------------------------
cntlc	lda	CONIN+2		;msb of keyboard input routine
	ora	a		;if zero, running without disk PROMs
	jnz	kbdQue		;using keyboard queue & pointers

kBuffIn	lda	KBUFF		;is a character queued?
	ora	a
	jz	haveChr		;yes
	
	xra	a		;return zero = nothing typed
	ret

kbdQue	push	h		;preserve HL

	di			;protect next two instructions
	lhld	KBIP		;HL=keyboard insert pointer
	lda	KBIG		;A=lsb of keyboard remove pointer
	ei

	sub	l		;pointers different?
	pop	h		;restore HL
	rz			;nothing there, return zero
				;else, fall into have character

haveChr	call	getCon		;get the typed character
	cpi	ESC		;or ESC (4.x style)
	jz	start
	ret

;------------------------------------------------------------
; bmp - compare address and increment h. Return zero true
;   if hl=de. Once hl=de, then de is incremented each time
;   so the comparison remains true for subsequent calls.
;------------------------------------------------------------
bmp	mov	a,e		;compare lsb's of hl,de
	sub	l
	jnz	goon		;not equal

	mov	a,d		;compare msb's of hl,de
	sbb	h		;gives zero true if equal

goon	inx	h		;increment hl
	rnz			;exit if hl <> de yet

	inx	d		;increase de as well so it will
	ret			;    still be equal next time

	end

