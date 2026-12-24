; Keypad: the LCD shows the code of the key that is pressed (0 = 00, GO = 12 ...)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV BL, 38H          ; LCD: 8 bits, 2 lines
     CALL COMMAND
     MOV BL, 0CH          ; display on, cursor off
     CALL COMMAND
     MOV BL, 01H          ; clear
     CALL COMMAND
     MOV SI, OFFSET LINE1
WRITE:
     MOV BL, CS:[SI]
     CMP BL, 0
     JE  NEXT
     CALL LETTER
     INC SI
     JMP WRITE
NEXT:
     IN  AL, 01H          ; keypad: bit 7 = 0 when a key was pressed
     TEST AL, 80H
     JNZ NEXT
     AND AL, 1FH          ; bits 0-4 = code of the key
     MOV DL, AL
     OUT 01H, AL          ; any write: ready for the next key
     MOV BL, 0C7H         ; LCD line 2, column 8
     CALL COMMAND
     MOV BL, DL
     MOV CL, 4
     SHR BL, CL           ; first hex digit
     CALL DIGIT
     MOV BL, DL
     AND BL, 0FH          ; second hex digit
     CALL DIGIT
     JMP NEXT

DIGIT:                    ; BL = 0-15 -> '0'-'9', 'A'-'F'
     ADD BL, 30H
     CMP BL, 39H
     JBE LETTER
     ADD BL, 7
LETTER:                   ; BL = letter
     CALL BUSY
     MOV AL, BL
     OUT 04H, AL
     RET
COMMAND:                  ; BL = command
     CALL BUSY
     MOV AL, BL
     OUT 00H, AL
     RET
BUSY:
     IN  AL, 02H          ; bit 7 = 1: the LCD is busy
     TEST AL, 80H
     JNZ BUSY
     RET

LINE1 DB 'CODE OF THE KEY:', 0
END
