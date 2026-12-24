; Interrupt: every press of the button IR2 counts one up on the 7-segment (8259)
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     CLI
     XOR AX, AX
     MOV ES, AX           ; the interrupt vectors are at 0000:0000
     MOV WORD PTR ES:[42H*4], OFFSET BUTTON
     MOV WORD PTR ES:[42H*4+2], CS
     MOV AL, 80H
     OUT 1FH, AL          ; 8255 (CS2): ports A, B, C = output
     MOV AL, 13H
     OUT 10H, AL          ; 8259 ICW1: edge, one 8259, ICW4 follows
     MOV AL, 40H
     OUT 12H, AL          ; ICW2: IR0 = INT 40H, so IR2 = INT 42H
     MOV AL, 01H
     OUT 12H, AL          ; ICW4: 8086
     MOV AL, 11111011B
     OUT 12H, AL          ; mask: only IR2 is allowed
     XOR SI, SI           ; SI = count
     CALL SHOW
     STI
HERE: JMP HERE            ; nothing to do: the interrupt does the work

BUTTON:
     INC SI
     CMP SI, 10
     JB  B1
     XOR SI, SI           ; after 9 comes 0
B1:  CALL SHOW
     MOV AL, 20H
     OUT 10H, AL          ; end of interrupt
     IRET
SHOW:
     MOV AL, CS:DIGIT[SI]
     OUT 19H, AL          ; port A -> 7-segment (0 = segment on)
     RET

DIGIT DB 0C0H, 0F9H, 0A4H, 0B0H, 99H   ; 0-4 (bits: dp g f e d c b a)
      DB 92H, 82H, 0F8H, 80H, 90H      ; 5-9
END
