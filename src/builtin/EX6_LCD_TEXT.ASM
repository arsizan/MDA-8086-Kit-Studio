; LCD 16 x 2: writes two lines of text (waits while the LCD is busy)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV BL, 38H          ; 8 bits, 2 lines, 5 x 7 dots
     CALL COMMAND
     MOV BL, 0CH          ; display on, cursor off
     CALL COMMAND
     MOV BL, 06H          ; move right after each letter
     CALL COMMAND
     MOV BL, 01H          ; clear the display
     CALL COMMAND
     MOV BL, 80H          ; line 1, column 1
     CALL COMMAND
     MOV SI, OFFSET LINE1
     CALL WRITE
     MOV BL, 0C0H         ; line 2, column 1
     CALL COMMAND
     MOV SI, OFFSET LINE2
     CALL WRITE
HERE: JMP HERE

COMMAND:                  ; BL = command for the LCD
     CALL BUSY
     MOV AL, BL
     OUT 00H, AL          ; 00H = command
     RET
WRITE:                    ; text at SI, 0 = end
     MOV BL, CS:[SI]
     CMP BL, 0
     JE  WEND
     CALL BUSY
     MOV AL, BL
     OUT 04H, AL          ; 04H = letter
     INC SI
     JMP WRITE
WEND: RET
BUSY:
     IN  AL, 02H          ; 02H = status, bit 7 = 1: still busy
     TEST AL, 80H
     JNZ BUSY
     RET

LINE1 DB 'HELLO MDA-8086 !', 0
LINE2 DB 'LCD: 16 X 2 TEXT', 0
END
