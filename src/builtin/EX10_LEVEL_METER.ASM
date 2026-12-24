; D/A converter: the voltage rises step by step, the level meter shows it (P8 cap: left)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV AL, 80H
     OUT 1FH, AL          ; 8255 (CS2): ports A, B, C = output
     MOV AL, 0FFH
     OUT 19H, AL          ; 7-segment off
     MOV AL, 0F0H
     OUT 1BH, AL          ; LEDs off
L1:  MOV BL, 0
L2:  MOV AL, BL
     OUT 1DH, AL          ; port C -> D/A converter: volts = 5 x AL / 256
     MOV CX, 9000         ; about 30 ms
D1:  LOOP D1
     INC BL
     CMP BL, 80           ; 80 = 1.56 V: all 10 LEDs are on
     JNE L2
     JMP L1
END
