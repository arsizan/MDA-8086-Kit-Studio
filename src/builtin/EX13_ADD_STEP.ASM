; For Step (F8, or the key STP): adds two numbers and watches registers, flags and memory
.MODEL SMALL
.CODE
     ORG 1000H            ; the kit starts the program at 0000:1000
     MOV AX, 1234H        ; first number
     MOV BX, 0EDCCH       ; second number
     ADD AX, BX           ; 1234H + EDCCH = 1 0000H: AX = 0, flags Z and C = 1
     MOV CX, 5
     SUB CX, 7            ; 5 - 7: CX = FFFEH, flags S and C = 1
     MOV AL, 7FH
     ADD AL, 1            ; 127 + 1 = 128: too big for a signed byte, flag O = 1
     MOV DI, 2000H
     MOV [DI], AX         ; to memory: 0000:2000 (kit: AD 0000:2000)
     PUSH CX              ; onto the stack: SP goes down by 2
     POP DX               ; and back: DX = CX
     INT 3                ; back to the kit's monitor (R shows the registers)
END
