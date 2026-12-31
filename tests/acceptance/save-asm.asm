; The program that acceptance-save-asm saves as source and assembles again. It is only
; traced, never run. It has each documented 8080 opcode once or more, and the cases that
; are easy to write wrong: see tests/acceptance/save-asm.cmake.
;
; The trace needs two entries: START, and RESUME, which only the PCHL goes to.
	ORG	4000H
BDOS	EQU	0005H
BUFFER	EQU	0C800H
START:	CALL	PRINT
	DB	'It''s 50% off; pay $5! [ok]',0DH,0AH,0
RESUME:	JMP	OPS
; PRINT takes its text from after the CALL, and returns to the byte after the 0.
PRINT:	POP	H
PRINT1:	MOV	A,M
	INX	H
	ORA	A
	JNZ	PRINT1
	PCHL
; An LXI value that is also the address of a label must stay a number.
OPS:	LXI	B,TABLE
	LXI	D,0CC00H
	LXI	H,START
	LXI	SP,0100H
; Direct addresses: in the DB part, inside an instruction, and outside the program.
	STA	COUNT
	LDA	COUNT
	SHLD	PATCH+1
	LHLD	BUFFER
PATCH:	LXI	H,0
; Two ways to read the same bytes: LXI B,0AF3EH, and MVI A,0AFH from its second byte.
	JNZ	OVER+1
OVER:	LXI	B,0AF3EH
; Registers, pairs and single bytes.
	MOV	B,B
	MOV	B,C
	MOV	B,D
	MOV	B,E
	MOV	B,H
	MOV	B,L
	MOV	B,M
	MOV	B,A
	MOV	C,B
	MOV	C,C
	MOV	C,D
	MOV	C,E
	MOV	C,H
	MOV	C,L
	MOV	C,M
	MOV	C,A
	MOV	D,B
	MOV	D,C
	MOV	D,D
	MOV	D,E
	MOV	D,H
	MOV	D,L
	MOV	D,M
	MOV	D,A
	MOV	E,B
	MOV	E,C
	MOV	E,D
	MOV	E,E
	MOV	E,H
	MOV	E,L
	MOV	E,M
	MOV	E,A
	MOV	H,B
	MOV	H,C
	MOV	H,D
	MOV	H,E
	MOV	H,H
	MOV	H,L
	MOV	H,M
	MOV	H,A
	MOV	L,B
	MOV	L,C
	MOV	L,D
	MOV	L,E
	MOV	L,H
	MOV	L,L
	MOV	L,M
	MOV	L,A
	MOV	M,B
	MOV	M,C
	MOV	M,D
	MOV	M,E
	MOV	M,H
	MOV	M,L
	MOV	M,A
	MOV	A,B
	MOV	A,C
	MOV	A,D
	MOV	A,E
	MOV	A,H
	MOV	A,L
	MOV	A,M
	MOV	A,A
	MVI	B,0F0H
	INR	B
	DCR	B
	MVI	C,0F0H
	INR	C
	DCR	C
	MVI	D,0F0H
	INR	D
	DCR	D
	MVI	E,0F0H
	INR	E
	DCR	E
	MVI	H,0F0H
	INR	H
	DCR	H
	MVI	L,0F0H
	INR	L
	DCR	L
	MVI	M,0F0H
	INR	M
	DCR	M
	MVI	A,0F0H
	INR	A
	DCR	A
	ADD	B
	ADD	C
	ADD	D
	ADD	E
	ADD	H
	ADD	L
	ADD	M
	ADD	A
	ADC	B
	ADC	C
	ADC	D
	ADC	E
	ADC	H
	ADC	L
	ADC	M
	ADC	A
	SUB	B
	SUB	C
	SUB	D
	SUB	E
	SUB	H
	SUB	L
	SUB	M
	SUB	A
	SBB	B
	SBB	C
	SBB	D
	SBB	E
	SBB	H
	SBB	L
	SBB	M
	SBB	A
	ANA	B
	ANA	C
	ANA	D
	ANA	E
	ANA	H
	ANA	L
	ANA	M
	ANA	A
	XRA	B
	XRA	C
	XRA	D
	XRA	E
	XRA	H
	XRA	L
	XRA	M
	XRA	A
	ORA	B
	ORA	C
	ORA	D
	ORA	E
	ORA	H
	ORA	L
	ORA	M
	ORA	A
	CMP	B
	CMP	C
	CMP	D
	CMP	E
	CMP	H
	CMP	L
	CMP	M
	CMP	A
	ADI	0A5H
	ACI	0A5H
	SUI	0A5H
	SBI	0A5H
	ANI	0A5H
	XRI	0A5H
	ORI	0A5H
	CPI	0A5H
	IN	0A5H
	OUT	0A5H
	INX	B
	DCX	B
	DAD	B
	INX	D
	DCX	D
	DAD	D
	INX	H
	DCX	H
	DAD	H
	INX	SP
	DCX	SP
	DAD	SP
	PUSH	B
	POP	B
	PUSH	D
	POP	D
	PUSH	H
	POP	H
	PUSH	PSW
	POP	PSW
	STAX	B
	LDAX	B
	STAX	D
	LDAX	D
	NOP
	RLC
	RRC
	RAL
	RAR
	DAA
	CMA
	STC
	CMC
	XCHG
	XTHL
	SPHL
	EI
	DI
; Conditional forms. Each path that ends is reached by one of the jumps.
	CNZ	SUBR
	RNZ
	CZ	SUBR
	RZ
	CNC	SUBR
	RNC
	CC	SUBR
	RC
	CPO	SUBR
	RPO
	CPE	SUBR
	RPE
	CP	SUBR
	RP
	CM	BDOS
	RM
	JNZ	SUBR
	JZ	STOP
	JNC	ODD
	JC	START
	JPO	SUBR
	JPE	BDOS
	JP	SUBR
	JM	SUBR
	RST	0
	RST	1
	RST	2
	RST	3
	RST	4
	RST	5
	RST	6
	RST	7
	JMP	0
; Two names for one address.
DONE:	DS	0
STOP:	HLT
SUBR:	RET
; 08H is not a documented opcode, so it stays a DB although a jump goes to it.
ODD:	DB	08H
TABLE:	DW	START,SUBR,BDOS
	DB	0C3H,0CDH,0FFH,'abc',27H,'abcd',1AH,'!'
	DB	'A text with more than 40 characters, so that it needs '
	DB	'more than one line.'
COUNT:	DB	0C3H,00H
	END
