; All displays at once: they count from 0 to 9 (level meter: P8 cap left)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV AL, 80H          ; ports A, B, C = output
     OUT 1EH, AL          ; 8255 (CS1): dot matrix
     OUT 1FH, AL          ; 8255 (CS2): 7-segment, LEDs, D/A converter
     MOV SI, OFFSET SETUP ; LCD: 4 commands and the two lines of text
     CALL LCD
     MOV DI, 0            ; the number, 0 to 9
NEXT:
     MOV AL, CS:DIGIT[DI]
     OUT 19H, AL          ; 7-segment: the number (0 = segment on)
     MOV AX, DI
     OR  AL, 0F0H         ; bits 4-7 = 1: stepping motor without current
     OUT 1BH, AL          ; LEDs: the number in binary (1 = LED on)
     MOV AL, CS:VOLT[DI]
     OUT 1DH, AL          ; D/A converter: the level meter shows as many lights
     MOV DX, 115          ; 115 pictures on the dot matrix = about 1 second
FRAME:
     XOR SI, SI           ; start from column 1
     MOV AH, 1            ; AH = column select
COL: MOV AL, 0
     OUT 1CH, AL          ; all columns off while the rows change
     MOV AL, CS:RED[SI]
     OUT 18H, AL          ; red rows of this column (0 = LED on)
     MOV AL, CS:GREEN[SI]
     OUT 1AH, AL          ; green rows of this column
     MOV AL, AH
     OUT 1CH, AL          ; switch this column on
     MOV CX, 300          ; short delay for each column
T1:  LOOP T1
     INC SI
     SHL AH, 1            ; next column
     JNZ COL
     DEC DX
     JNZ FRAME
     INC DI               ; next number
     CMP DI, 10
     JNE NEXT
     MOV DI, 0
     JMP NEXT

LCD: MOV BL, CS:[SI]      ; next byte: a command or a letter, 0 = end
     CMP BL, 0
     JE  LEND
BUSY: IN AL, 02H          ; 02H = status, bit 7 = 1: still busy
     TEST AL, 80H
     JNZ BUSY
     MOV AL, BL
     CMP SI, OFFSET LINE1
     JB  CMD              ; the bytes before LINE1 are commands
     CMP AL, 0C0H
     JE  CMD              ; 0C0H = go to line 2
     OUT 04H, AL          ; 04H = letter
     JMP LNEXT
CMD: OUT 00H, AL          ; 00H = command
LNEXT: INC SI
     JMP LCD
LEND: RET

SETUP DB 38H, 0CH, 06H, 01H           ; 2 lines, display on, move right, clear
LINE1 DB 'MDA-8086 KIT    ', 0C0H, 'ALL DISPLAYS ON', 0
DIGIT DB 0C0H, 0F9H, 0A4H, 0B0H, 99H, 92H, 82H, 0F8H, 80H, 90H
VOLT  DB 0, 4, 6, 8, 12, 16, 23, 32, 45, 64
RED   DB 01H, 6DH, 01H, 0FFH, 0FFH, 0FFH, 0FFH, 0FFH     ; 8 in red
GREEN DB 0FFH, 0FFH, 0FFH, 0FFH, 01H, 6DH, 61H, 0FFH     ; 6 in green
END
