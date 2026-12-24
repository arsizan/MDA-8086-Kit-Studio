; Speaker: the keys 0-7 play the notes C D E F G A B C (SPEAKER switch = ON)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
NEXT:
     IN  AL, 01H          ; keypad: bit 7 = 0 when a key was pressed
     TEST AL, 80H
     JNZ NEXT
     AND AL, 1FH          ; bits 0-4 = code of the key
     OUT 01H, AL          ; any write: ready for the next key
     CMP AL, 7
     JA  NEXT             ; only the keys 0-7
     MOV AH, 0
     SHL AX, 1            ; the tables have words
     MOV SI, AX
     MOV BX, CS:NOTE_T[SI]  ; delay for half a wave
     MOV DX, CS:WAVES[SI]   ; how many half waves (0.3 second)
     MOV AL, 0
WAVE:
     XOR AL, 1            ; bit 0 up and down: the speaker moves
     OUT 11H, AL          ; 11H = speaker (LED2 shows it too)
     MOV CX, BX
W1:  LOOP W1
     DEC DX
     JNZ WAVE
     MOV AL, 0
     OUT 11H, AL          ; quiet
     JMP NEXT

NOTE_T DW 275, 245, 218, 206, 183, 163, 145, 137
WAVES  DW 314, 352, 396, 419, 470, 528, 593, 628
END
