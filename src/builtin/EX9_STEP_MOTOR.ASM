; Stepping motor (P10): one turn to the right, one turn to the left, again and again
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV AL, 80H
     OUT 1FH, AL          ; 8255 (CS2): ports A, B, C = output
     MOV AL, 0FFH
     OUT 19H, AL          ; 7-segment off
     XOR SI, SI           ; SI = which of the 4 coils
L1:  MOV BX, 1            ; +1 = right
     CALL TURN
     MOV BX, -1           ; -1 = left
     CALL TURN
     JMP L1

TURN:
     MOV DX, 200          ; 200 steps of 1.8 degrees = 360 degrees
T1:  ADD SI, BX
     AND SI, 3
     MOV AL, CS:COIL[SI]
     OUT 1BH, AL          ; port B, bits 4-7 -> coils (0 = current on)
     MOV CX, 1500         ; about 5 ms for one step
T2:  LOOP T2
     DEC DX
     JNZ T1
     MOV CX, 0FFFFH       ; a short stop
T3:  LOOP T3
     RET

COIL DB 01110000B, 10110000B, 11010000B, 11100000B
END
