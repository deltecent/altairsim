; TONE.ASM - a picture and a tone, for the test of tools/record.cpp.
;
; The EDA Color Video & Sound board is at port 80. The program is silent for
; about a quarter of a second, then channel A plays a steady tone of about
; 440 Hz. The screen is blank, and its color changes when the tone starts.

PSGA	EQU	80H		;sound: register number
PSGD	EQU	81H		;sound: data
VDPC	EQU	83H		;video: registers

	ORG	100H

	LXI	SP,8000H
	MVI	A,0F4H		;dark blue
	CALL	COLOR
	LXI	B,20833		;24 T-states each: 0.25 seconds at 2 MHz
WAIT:	DCX	B
	MOV	A,B
	ORA	C
	JNZ	WAIT

	MVI	A,0F8H		;red
	CALL	COLOR
	LXI	H,TABLE
NEXT:	MOV	A,M
	CPI	0FFH
	JZ	DONE
	OUT	PSGA
	INX	H
	MOV	A,M
	OUT	PSGD
	INX	H
	JMP	NEXT
DONE:	JMP	DONE

; Write A to video register 7, the color of a blank screen.
COLOR:	OUT	VDPC
	MVI	A,87H
	OUT	VDPC
	RET

TABLE:	DB	0,254		;channel A period, 1789772 / (16 * 254)
	DB	1,0
	DB	7,0FEH		;tone on channel A only
	DB	8,0FH		;channel A at full level
	DB	0FFH

	END
