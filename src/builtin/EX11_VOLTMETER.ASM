; A/D converter: the LCD shows the voltage of the knob VR2 (0.00 - 4.98 V)
; On the board: P6 caps to AD/CS, DIP2 switch 4 = ON, then turn VR2
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV BL, 38H          ; LCD: 8 bits, 2 lines
     CALL COMMAND
     MOV BL, 0CH          ; display on, cursor off
     CALL COMMAND
     MOV BL, 01H          ; clear
     CALL COMMAND
NEXT:
     OUT 18H, AL          ; any write: start the A/D converter
     MOV CX, 100          ; it needs about 0.1 ms
W1:  LOOP W1
     IN  AL, 18H          ; 0-255 = 0 - 5 V
     MOV AH, 0
     MOV BX, 500
     MUL BX               ; DX:AX = code x 500
     MOV BX, 256
     DIV BX               ; AX = voltage in 1/100 volt
     MOV DL, 100
     DIV DL               ; AL = volts, AH = the two digits behind the point
     MOV DH, AH
     MOV BL, 80H          ; LCD line 1, column 1
     CALL COMMAND
     MOV BL, AL
     ADD BL, 30H          ; number -> letter
     CALL LETTER
     MOV BL, '.'
     CALL LETTER
     MOV AL, DH
     MOV AH, 0
     MOV DL, 10
     DIV DL               ; AL = tenths, AH = hundredths
     MOV DH, AH
     MOV BL, AL
     ADD BL, 30H
     CALL LETTER
     MOV BL, DH
     ADD BL, 30H
     CALL LETTER
     MOV BL, ' '
     CALL LETTER
     MOV BL, 'V'
     CALL LETTER
     MOV CX, 30000        ; about 10 times a second
W2:  LOOP W2
     JMP NEXT

COMMAND:                  ; BL = command (AL stays as it is)
     CALL BUSY
     XCHG AL, BL
     OUT 00H, AL
     XCHG AL, BL
     RET
LETTER:                   ; BL = letter
     CALL BUSY
     XCHG AL, BL
     OUT 04H, AL
     XCHG AL, BL
     RET
BUSY:
     PUSH AX
B1:  IN  AL, 02H          ; bit 7 = 1: the LCD is busy
     TEST AL, 80H
     JNZ B1
     POP AX
     RET
END
