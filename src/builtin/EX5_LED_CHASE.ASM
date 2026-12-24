; Four LEDs: one light runs LED11 (red), LED12 (green), LED13 (yellow), LED14 (red)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV AL, 80H
     OUT 1FH, AL          ; 8255 (CS2): ports A, B, C = output
     MOV AL, 0FFH
     OUT 19H, AL          ; port A: 7-segment off (0 = segment on)
L1:  MOV BL, 1            ; start with LED11
L2:  MOV AL, BL
     OR  AL, 0F0H         ; bits 4-7 = 1: no current in the stepping motor
     OUT 1BH, AL          ; port B, bits 0-3 -> LEDs (1 = LED on)
     CALL DELAY
     SHL BL, 1            ; next LED
     CMP BL, 10H
     JNE L2
     JMP L1               ; again from the first LED
DELAY:
     MOV CX, 0FFFFH       ; about 1/4 second
D1:  LOOP D1
     RET
END
